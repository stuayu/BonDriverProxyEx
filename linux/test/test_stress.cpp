// Random connect / tune / disconnect from several clients at once.
// Run in a directory holding Client0..5.so + ini (see run_stress_test.py).
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include <dlfcn.h>
#include <windows.h>
#include <IBonDriver3.h>

namespace {

typedef IBonDriver *(*Create)();
std::atomic<int> tunes{0}, refused{0}, streams{0}, connects{0};

void worker(Create create, int seed, int iterations) {
    std::mt19937 rng(seed);
    auto pick = [&rng](int n) { return (int)(rng() % n); };
    for (int i = 0; i < iterations; ++i) {
        IBonDriver3 *d = dynamic_cast<IBonDriver3 *>(create());
        if (!d) continue;
        ++connects;
        if (pick(10) != 0 && d->OpenTuner()) {
            const int n = 1 + pick(6);
            for (int k = 0; k < n; ++k) {
                d->EnumTuningSpace(pick(3));
                d->EnumChannelName(pick(3), pick(3));
                if (d->SetChannel(pick(8) == 0 ? 7 : pick(2), pick(8) == 0 ? 9 : pick(2))) ++tunes;
                else ++refused;
                if (pick(3) == 0) d->PurgeTsStream();
                if (pick(2) == 0 && d->WaitTsStream(100) == WAIT_OBJECT_0) {
                    BYTE *p = nullptr;
                    DWORD size = 0, remain = 0;
                    if (d->GetTsStream(&p, &size, &remain) && size) ++streams;
                }
                if (pick(6) == 0) { d->CloseTuner(); if (!d->OpenTuner()) break; }
            }
            if (pick(2) == 0) d->CloseTuner();
        }
        d->Release();
    }
}

} // namespace

int main(int argc, char **argv) {
    const int clients = 6;
    const int iterations = argc > 1 ? std::atoi(argv[1]) : 60;
    const int seed = argc > 2 ? std::atoi(argv[2]) : 1;
    std::vector<Create> creators;
    for (int i = 0; i < clients; ++i) {
        std::string path = "./Client" + std::to_string(i) + ".so";
        void *h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!h) { std::printf("FAIL: dlopen %s\n", dlerror()); return 1; }
        creators.push_back((Create)dlsym(h, "CreateBonDriver"));
    }
    std::vector<std::thread> threads;
    for (int i = 0; i < clients; ++i) threads.emplace_back(worker, creators[i], seed * 100 + i, iterations);
    for (auto &t : threads) t.join();
    std::printf("connections %d, tunes %d, refused %d, stream reads %d\n",
                connects.load(), tunes.load(), refused.load(), streams.load());

    // Everything is disconnected: both tuners must be usable again.
    std::this_thread::sleep_for(std::chrono::seconds(2));
    IBonDriver3 *a = dynamic_cast<IBonDriver3 *>(creators[0]());   // publish ALL
    // without [PUBLISH] (see run_stress_test.py) the second one has to use the other group
    const bool noPublish = std::getenv("NO_PUBLISH") != nullptr;
    IBonDriver3 *b = dynamic_cast<IBonDriver3 *>(creators[noPublish ? 2 : 1]());
    if (!a || !b || !a->OpenTuner() || !b->OpenTuner() || !a->SetChannel(0, noPublish ? 1 : 0) || !b->SetChannel(0, 1)) {
        std::printf("FAIL: server unusable after the load\n");
        return 1;
    }
    bool dedicated = false, other = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ((!dedicated || !other) && std::chrono::steady_clock::now() < deadline) {
        for (IBonDriver3 *d : {a, b}) {
            if (d->WaitTsStream(100) != WAIT_OBJECT_0) continue;
            BYTE *p = nullptr;
            DWORD size = 0, remain = 0;
            if (!d->GetTsStream(&p, &size, &remain) || size < 188) continue;
            const BYTE *last = p + (size / 188 - 1) * 188;
            if (d == (noPublish ? b : a) && last[8] == 'T' && last[7] == 1) dedicated = true;   // ETV on the terrestrial tuner
            if (d == (noPublish ? a : b) && last[8] == 'M' && last[7] == 1) other = true;       // NHK on the multi tuner
        }
    }
    a->Release();
    b->Release();
    if (!dedicated || !other) {
        std::printf("FAIL: tuners were not freed (dedicated %d, multi %d)\n", dedicated, other);
        return 1;
    }
    std::printf("stress test passed\n");
    return 0;
}
