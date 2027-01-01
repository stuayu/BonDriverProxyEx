// End-to-end client check. Loads ./BonDriver_Proxy.so (its constructor reads
// BonDriver_Proxy.ini next to the .so), enumerates the dummy driver's spaces
// and channels, tunes one channel and verifies that the TS packets which
// arrive through the proxy are 188-byte aligned and carry a contiguous counter.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <dlfcn.h>
#include <windows.h>
#include <IBonDriver3.h>

namespace {

std::string narrow(const char16_t *s) {
    std::string out;
    if (!s) return out;
    for (const char16_t *p = s; *p; ++p) out.push_back(*p < 0x80 ? (char)*p : '?');
    return out;
}

int failf(const char *fmt, const char *arg = "") {
    std::printf("FAIL: ");
    std::printf(fmt, arg);
    std::printf("\n");
    return 1;
}

int run(IBonDriver3 *d3) {
    if (!d3->OpenTuner()) return failf("%s", "OpenTuner");
    std::printf("OpenTuner OK\n");

    const std::string s0 = narrow(d3->EnumTuningSpace(0));
    const std::string s1 = narrow(d3->EnumTuningSpace(1));
    const std::string c00 = narrow(d3->EnumChannelName(0, 0));
    const std::string c11 = narrow(d3->EnumChannelName(1, 1));
    std::printf("spaces: '%s' '%s' channels: '%s' '%s'\n", s0.c_str(), s1.c_str(), c00.c_str(), c11.c_str());
    if (s0 != "Space0" || s1 != "Space1") return failf("%s", "tuning space names");
    if (c00 != "Space0-Ch0" || c11 != "Space1-Ch1") return failf("%s", "channel names");

    if (!d3->SetChannel(1, 1)) return failf("%s", "SetChannel(1,1)");
    std::printf("SetChannel(1,1) OK\n");

    // Collect at least kWantPackets TS packets (within a fixed deadline).
    // Every 188-byte packet must start with the sync byte and carry the next
    // counter value; the dummy driver counts packets per channel session.
    const int kWantPackets = 200;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    int got = 0;
    bool haveExpect = false;
    unsigned expect = 0;
    while (got < kWantPackets) {
        if (std::chrono::steady_clock::now() >= deadline) return failf("%s", "timeout waiting for TS packets");
        DWORD r = d3->WaitTsStream(1000);
        if (r != WAIT_OBJECT_0) continue;
        BYTE *p = nullptr;
        DWORD size = 0, remain = 0;
        if (!d3->GetTsStream(&p, &size, &remain) || size == 0) continue;
        if (size % 188 != 0) return failf("%s", "TS chunk is not a multiple of 188 bytes");
        for (DWORD off = 0; off < size; off += 188) {
            const BYTE *pk = p + off;
            if (pk[0] != 0x47) return failf("%s", "bad TS sync byte");
            if (pk[6] != 1 || pk[7] != 1) return failf("%s", "packet from wrong space/channel");
            unsigned counter = pk[4] | (pk[5] << 8);
            if (haveExpect && counter != expect) {
                std::printf("counter %u, expected %u after %d packets\n", counter, expect, got);
                return failf("%s", "TS counter not contiguous");
            }
            haveExpect = true;
            expect = (counter + 1) & 0xffff;
            ++got;
        }
    }
    std::printf("received %d contiguous TS packets\n", got);

    d3->CloseTuner();
    return 0;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    void *h = dlopen("./BonDriver_Proxy.so", RTLD_NOW | RTLD_LOCAL);
    if (!h) return failf("dlopen BonDriver_Proxy.so: %s", dlerror());
    using CreateFn = IBonDriver *(*)();
    auto create = (CreateFn)dlsym(h, "CreateBonDriver");
    if (!create) return failf("%s", "CreateBonDriver symbol missing");
    IBonDriver *drv = create();
    if (!drv) return failf("%s", "CreateBonDriver returned NULL");
    IBonDriver3 *d3 = dynamic_cast<IBonDriver3 *>(drv);
    if (!d3) {
        drv->Release();
        return failf("%s", "driver is not IBonDriver3");
    }

    // Always release the driver (also on failure) so the proxy client's
    // threads are stopped before the process exits.
    int rc = run(d3);
    d3->Release();
    if (rc == 0) std::printf("ALL TESTS PASSED\n");
    std::fflush(stdout);
    return rc;
}
