// Client side of the bonded carrier test. Run in a directory holding ClientA..D.so + ini.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include <dlfcn.h>
#include <windows.h>
#include <IBonDriver3.h>

namespace {

int failures = 0;

#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

IBonDriver3 *load(char id) {
    std::string path = std::string("./Client") + id + ".so";
    void *h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) { std::printf("dlopen: %s\n", dlerror()); return nullptr; }
    auto create = (IBonDriver *(*)())dlsym(h, "CreateBonDriver");
    return create ? dynamic_cast<IBonDriver3 *>(create()) : nullptr;
}

// Combined TLV: whole TLVs with consecutive sequence numbers. The stream is cut into
// packets at arbitrary positions, so it is buffered here.
struct TlvCheck {
    std::vector<BYTE> buf;
    uint64_t count = 0, jumps = 0, broken = 0;
    int64_t last = -1;
    void add(const BYTE *p, size_t n) {
        buf.insert(buf.end(), p, p + n);
        size_t q = 0;
        while (q + 8 <= buf.size()) {
            const size_t len = 4 + ((size_t)buf[q + 2] << 8 | buf[q + 3]);
            if (buf[q] != 0x7f || (len != 1024 && len != 824)) { ++broken; ++q; continue; }
            if (q + len > buf.size()) break;
            const uint32_t seq = (uint32_t)buf[q + 4] << 24 | buf[q + 5] << 16 | buf[q + 6] << 8 | buf[q + 7];
            if (last >= 0 && seq != (uint32_t)(last + 1)) ++jumps;
            last = seq;
            ++count;
            q += len;
        }
        buf.erase(buf.begin(), buf.begin() + q);
    }
};

// Receive until `want` TLVs arrived.
bool receive(IBonDriver3 *d, TlvCheck &t, uint64_t want, int seconds = 30) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    const uint64_t goal = t.count + want;
    while (std::chrono::steady_clock::now() < deadline && t.count < goal) {
        if (d->WaitTsStream(200) != WAIT_OBJECT_0) continue;
        BYTE *p = nullptr;
        DWORD size = 0, remain = 0;
        if (d->GetTsStream(&p, &size, &remain) && size) t.add(p, size);
    }
    return t.count >= goal;
}

// a plain client receiving carrier `channel` (TSMF passes through unchanged); the
// carrier sequence number of the TSMF header tells which channel the data is from
bool carrier(IBonDriver3 *d, int channel) {
    if (!d->OpenTuner() || !d->SetChannel(0, channel)) return false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
        d->WaitTsStream(200);
        BYTE *p = nullptr;
        DWORD size = 0, remain = 0;
        if (!d->GetTsStream(&p, &size, &remain)) continue;
        for (DWORD q = 0; q + 188 <= size; q += 188)
            if (p[q] == 0x47 && (p[q + 1] & 0x1f) == 0 && p[q + 2] == 0x2f) {
                if (p[q + 129] == channel + 1) return true;
                d->PurgeTsStream();
                break;
            }
    }
    return false;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    IBonDriver3 *a = load('A'), *b = load('B'), *c = load('C');
    if (!a || !b || !c) { std::printf("FAIL: load\n"); return 1; }

    // another client already receives the second carrier: its tuner is shared
    CHECK(carrier(c, 1));

    CHECK(a->OpenTuner());
    CHECK(a->EnumChannelName(0, 0) && std::u16string(a->EnumChannelName(0, 0)) == u"BS8K");
    CHECK(a->SetChannel(0, 0));
    TlvCheck ta;
    CHECK(receive(a, ta, 2000));
    CHECK(ta.jumps == 0 && ta.broken == 0);
    CHECK(carrier(c, 1));

    // a second viewer gets the same combined stream
    CHECK(b->OpenTuner());
    CHECK(b->SetChannel(0, 0));
    TlvCheck tb;
    CHECK(receive(b, tb, 1000));
    CHECK(receive(a, ta, 1000));
    CHECK(tb.jumps <= 1 && tb.broken <= 1);

    a->CloseTuner();
    CHECK(receive(b, tb, 1000));
    std::printf("A: %llu TLVs, %llu jumps, %llu broken / B: %llu, %llu, %llu\n",
        (unsigned long long)ta.count, (unsigned long long)ta.jumps, (unsigned long long)ta.broken,
        (unsigned long long)tb.count, (unsigned long long)tb.jumps, (unsigned long long)tb.broken);
    b->Release();
    a->Release();
    c->Release();

    // Too few tuners: somebody else keeps one of the three busy. The bonded stream
    // must wait, without retuning that tuner or its own carriers, and start later.
    std::this_thread::sleep_for(std::chrono::seconds(2));
    IBonDriver3 *d = load('D');
    CHECK(d && carrier(d, 3));
    IBonDriver3 *e = load('A');
    CHECK(e && e->OpenTuner() && e->SetChannel(0, 0));
    TlvCheck te;
    CHECK(!receive(e, te, 1, 8));
    CHECK(carrier(d, 3));
    d->Release();
    CHECK(receive(e, te, 500));
    e->Release();

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("bond checks passed\n");
    return 0;
}
