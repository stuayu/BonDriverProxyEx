// Client side of the routing test. Run in a directory holding ClientA..E.so + ini.
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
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

bool is(const char16_t *s, const char16_t *want) { return s && std::u16string(s) == want; }

// Wait until the stream comes from driver `model` on (space, channel). Data queued
// before a channel change may still arrive first.
bool receives(IBonDriver3 *d, char model, int space, int channel) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    int good = 0;
    d->PurgeTsStream();
    while (std::chrono::steady_clock::now() < deadline) {
        if (d->WaitTsStream(200) != WAIT_OBJECT_0) continue;
        BYTE *p = nullptr;
        DWORD size = 0, remain = 0;
        if (!d->GetTsStream(&p, &size, &remain) || size < 188) continue;
        const BYTE *last = p + (size / 188 - 1) * 188;
        if (last[8] == model && last[6] == space && last[7] == channel) {
            if (++good >= 20) return true;
        } else
            good = 0;
    }
    return false;
}

// "test_route hold": keep receiving until killed
int hold() {
    IBonDriver3 *d = load('A');
    if (!d || !d->OpenTuner() || !d->SetChannel(0, 0)) return 1;
    std::printf("ready\n");
    for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
}

} // namespace

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) return hold();
    IBonDriver3 *a = load('A'), *b = load('B'), *c = load('C'), *d = load('D'), *e = load('E');
    if (!a || !b || !c || !d) { std::printf("FAIL: load\n"); return 1; }

    // terrestrial only publish name: one space, channel list of the first group (Multi)
    CHECK(a->OpenTuner());
    CHECK(is(a->EnumTuningSpace(0), u"\u5730\u30c7\u30b8"));
    const char16_t *s1 = a->EnumTuningSpace(1);
    CHECK(!s1 || !*s1);
    CHECK(is(a->EnumChannelName(0, 0), u"ETV"));
    CHECK(is(a->EnumChannelName(0, 1), u"NHK"));

    // NHK (virtual 0/1) goes to the terrestrial tuner, where it is channel 0
    CHECK(a->SetChannel(0, 1));
    CHECK(receives(a, 'T', 0, 0));

    // same station through another publish name shares that tuner
    CHECK(b->OpenTuner());
    CHECK(is(b->EnumTuningSpace(1), u"BS"));
    CHECK(b->SetChannel(0, 1));
    CHECK(receives(b, 'T', 0, 0));

    // another terrestrial station: the dedicated tuner is busy, use the multi tuner
    CHECK(c->OpenTuner());
    CHECK(c->SetChannel(0, 0));
    CHECK(receives(c, 'M', 0, 0));
    CHECK(receives(a, 'T', 0, 0));

    // a channel that does not exist is refused without dropping the connection
    CHECK(!c->SetChannel(0, 9));
    CHECK(c->SetChannel(0, 0));
    CHECK(receives(c, 'M', 0, 0));

    // BS after the multi tuner is free again
    c->CloseTuner();
    CHECK(d->OpenTuner());
    CHECK(d->SetChannel(1, 0));
    CHECK(receives(d, 'M', 1, 0));
    CHECK(receives(b, 'T', 0, 0));

    // a client moves: B leaves the shared terrestrial channel for ETV; A keeps NHK
    CHECK(b->SetChannel(1, 1));        // BS3: takes over the multi tuner (same priority)
    CHECK(receives(b, 'M', 1, 1));
    CHECK(receives(a, 'T', 0, 0));

    // publish name without a capable tuner cannot be opened
    CHECK(e == nullptr);

    // reopen after CloseTuner
    CHECK(c->OpenTuner());
    CHECK(c->SetChannel(0, 1));        // NHK is still on the terrestrial tuner
    CHECK(receives(c, 'T', 0, 0));

    // priority 255 on both tuners: a newcomer must not move either of them
    {
        d->Release(); c->Release(); b->Release(); a->Release();
        std::this_thread::sleep_for(std::chrono::seconds(1));
        IBonDriver3 *x = load('H'), *y = load('I'), *z = load('D');   // H, I: CHANNEL_LOCK=255
        CHECK(x && y && z);
        if (x && y && z) {
            CHECK(x->OpenTuner() && x->SetChannel(0, 1));      // NHK on the terrestrial tuner
            CHECK(receives(x, 'T', 0, 0));
            CHECK(y->OpenTuner() && y->SetChannel(1, 0));      // BS1 on the multi tuner
            CHECK(receives(y, 'M', 1, 0));
            CHECK(z->OpenTuner());
            z->SetChannel(1, 1);                               // BS3: everything is locked
            CHECK(receives(x, 'T', 0, 0));
            CHECK(receives(y, 'M', 1, 0));
            z->Release(); y->Release(); x->Release();
        }
        a = b = c = d = nullptr;
    }
    // disconnect everybody: the server must free the tuners of the closed connections
    std::this_thread::sleep_for(std::chrono::seconds(1));
    IBonDriver3 *f = load('B');        // publish name ALL, never released: exiting must not crash or hang
    CHECK(f != nullptr);
    if (f) {
        CHECK(f->OpenTuner());
        CHECK(f->SetChannel(0, 0));    // ETV: the dedicated tuner is free again
        CHECK(receives(f, 'T', 0, 1));
    }
    std::printf(failures ? "%d checks FAILED\n" : "routing checks passed\n", failures);
    return failures ? 1 : 0;
}
