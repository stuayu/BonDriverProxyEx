// With GROUP_LOCK=1 a slow tuner must delay only its own group.
// Run in a directory holding Slow.so / Fast.so (copies of BonDriver_Proxy.so + ini).
// usage: test_lock <expect fast group: free|blocked>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <dlfcn.h>
#include <windows.h>
#include <IBonDriver3.h>

namespace {

typedef IBonDriver *(*Create)();

Create load(const char *path) {
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) { std::printf("FAIL: dlopen %s\n", dlerror()); return nullptr; }
    return (Create)dlsym(h, "CreateBonDriver");
}

// connect, tune, read a little, disconnect
bool session(Create create) {
    IBonDriver3 *d = dynamic_cast<IBonDriver3 *>(create());
    if (!d) return false;
    bool ok = d->OpenTuner() && d->EnumChannelName(0, 0) && d->SetChannel(0, 0);
    if (ok) {
        // longer than the signal level interval of the server's reader thread
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        d->PurgeTsStream();
        ok = d->SetChannel(0, 1);
    }
    if (ok) {
        d->CloseTuner();
        // disconnecting at once would let the server drop the command
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    d->Release();
    return ok;
}

} // namespace

int main(int argc, char **argv) {
    const bool expectFree = argc < 2 || std::strcmp(argv[1], "free") == 0;
    Create slow = load("./Slow.so"), fast = load("./Fast.so");
    if (!slow || !fast) return 1;

    std::atomic<bool> done{false};
    std::thread t([&] { session(slow); done = true; });
    long long worst = 0;
    int count = 0;
    // the client does not wait for CloseTuner and Release, so keep measuring
    // while the server is still busy with them
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(9);
    while (!done || std::chrono::steady_clock::now() < until) {
        const auto start = std::chrono::steady_clock::now();
        if (!session(fast)) { std::printf("FAIL: the fast group did not work\n"); _exit(1); }
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (ms > worst) worst = ms;
        ++count;
    }
    t.join();
    std::printf("fast group: %d sessions, slowest %lld ms\n", count, worst);
    // a session takes 1.5 s by itself; the slow calls take 6 s
    if (expectFree ? worst > 4000 : worst < 4000) {
        std::printf("FAIL: the fast group was %s\n", expectFree ? "delayed by the slow one" : "not delayed (the test is not testing anything)");
        return 1;
    }
    return 0;
}
