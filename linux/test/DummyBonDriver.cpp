// Dummy BonDriver for the Linux end-to-end test.
// A copy named DummyC*.so receives the three carriers of a multi carrier TSMF stream
// (channels C1..C3; C4 and C5 carry something else), see below.
// A copy named DummyF*.so is a broken terrestrial tuner: OpenTuner fails.
// A copy named DummyT*.so acts as a terrestrial only tuner, DummyM*.so as a multi
// tuner (terrestrial in a different channel order, plus BS). buf[8]/buf[9] tell the
// client which file produced a packet.
// Two tuning spaces, two channels each. Emits 188-byte TS packets whose
// first payload byte counts packets (per channel session, starting at 0),
// so the client test can verify contiguity across server/client queues.
#include <windows.h>
#include <IBonDriver3.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <thread>

namespace {
std::string selfName() {
    Dl_info info;
    if (!dladdr((void *)&selfName, &info) || !info.dli_fname) return "";
    std::string s = info.dli_fname;
    return s.substr(s.find_last_of('/') + 1);
}
// A copy named DummyS<phase>.so takes 6 seconds in one call only:
// o OpenTuner, s SetChannel, g GetSignalLevel, c CloseTuner, r Release, e EnumChannelName.
void slow(char phase) {
    const std::string s = selfName();
    if (s.size() > 6 && s[5] == 'S' && s[6] == phase) std::this_thread::sleep_for(std::chrono::seconds(6));
}
char modelOf() { std::string s = selfName(); return s.size() > 6 && (s[5] == 'T' || s[5] == 'M' || s[5] == 'F' || s[5] == 'C') ? s[5] : 0; }

// ---- extended TSMF carriers (model 'C') ----
// Every byte follows from the frame number, so independent tuners (and processes)
// agree. Divided TLV packets repeat in groups of 10 holding a 1024 and an 824 byte
// TLV (the second one starts in the middle of a packet); bytes 4..7 of each TLV are
// its sequence number.
uint32_t crc32Mpeg(const BYTE *d, size_t n) {
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < n; ++i) {
        crc ^= (uint32_t)d[i] << 24;
        for (int b = 0; b < 8; ++b) crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04c11db7u : crc << 1;
    }
    return crc;
}
void dividedPacket(uint64_t index, BYTE *p) {
    const uint64_t group = index / 10;
    const int k = (int)(index % 10);
    BYTE t[2][1024];
    const int len[2] = { 1024, 824 };
    for (int i = 0; i < 2; ++i) {
        const uint32_t seq = (uint32_t)(group * 2 + i);
        std::memset(t[i], (int)(seq * 37 + 11) & 0xff, len[i]);
        t[i][0] = 0x7f; t[i][1] = 0x03; t[i][2] = (BYTE)((len[i] - 4) >> 8); t[i][3] = (BYTE)(len[i] - 4);
        for (int b = 0; b < 4; ++b) t[i][4 + b] = (BYTE)(seq >> (24 - 8 * b));
    }
    p[0] = 0x47; p[1] = 0; p[2] = 0x2d;
    if (k == 0) { p[1] = 0x40; p[3] = 0; std::memcpy(p + 4, t[0], 184); }
    else if (k < 5) std::memcpy(p + 3, t[0] + 184 + (k - 1) * 185, 185);
    else if (k == 5) { p[1] = 0x40; p[3] = 100; std::memcpy(p + 4, t[0] + 924, 100); std::memcpy(p + 104, t[1], 84); }
    else std::memcpy(p + 3, t[1] + 84 + (k - 6) * 185, 185);
}
const int FRAME_MS = 12;    // 20 frames (a repeat of the phase) exceed the alignment window
void tsmfFrame(uint64_t frame, int carrier, BYTE *out) {    // 53 packets
    BYTE *h = out;
    std::memset(h, 0xff, 188);
    h[0] = 0x47; h[1] = 0; h[2] = 0x2f; h[3] = 0x10;
    h[4] = 0xfa; h[5] = 0x86; h[6] = 0xe2; h[7] = 0x80; h[8] = 0x01;
    std::memset(h + 73, 0x11, 26);
    h[124] = 0xf0; h[125] = 0x7f; h[126] = 0xfe;
    h[127] = 8; h[128] = 3; h[129] = (BYTE)(carrier + 1); h[130] = (BYTE)(0x40 | (frame % 4));
    const uint32_t crc = crc32Mpeg(h + 4, 180);
    for (int b = 0; b < 4; ++b) h[184 + b] = (BYTE)(crc >> (24 - 8 * b));
    for (int k = 0; k < 52; ++k) dividedPacket(frame * 156 + k * 3 + carrier, out + 188 * (k + 1));
}
uint64_t frameNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count() / FRAME_MS;
}

class DummyBonDriver : public IBonDriver3 {
public:
    DummyBonDriver() : opened_(false), space_(0x7fffffff), channel_(0x7fffffff) {}
    const BOOL OpenTuner() override { slow('o'); if (modelOf() == 'F') return FALSE; opened_ = true; return TRUE; }
    void CloseTuner() override { slow('c'); opened_ = false; }
    const BOOL SetChannel(const BYTE) override { return TRUE; }
    const float GetSignalLevel() override { slow('g'); return 42.0f; }
    const DWORD WaitTsStream(const DWORD = 0) override { return WAIT_OBJECT_0; }
    const DWORD GetReadyCount() override { return 1; }
    const BOOL GetTsStream(BYTE *pDst, DWORD *pdwSize, DWORD *pdwRemain) override {
        BYTE *src = nullptr;
        if (!GetTsStream(&src, pdwSize, pdwRemain)) return FALSE;
        if (*pdwSize) std::memcpy(pDst, src, *pdwSize);
        return TRUE;
    }
    const BOOL GetTsStream(BYTE **ppDst, DWORD *pdwSize, DWORD *pdwRemain) override {
        if (modelOf() == 'C') {
            const uint64_t now = frameNow();
            if (now - next_ > 100) next_ = now - 1;
            chunk_.clear();
            for (; next_ < now; ++next_) {
                chunk_.resize(chunk_.size() + 188 * 53);
                tsmfFrame(next_, (int)channel_, chunk_.data() + chunk_.size() - 188 * 53);
            }
            *ppDst = chunk_.data();
            *pdwSize = (DWORD)chunk_.size();
            *pdwRemain = 0;
            return TRUE;
        }
        static BYTE buf[188];
        std::memset(buf, 0, sizeof(buf));
        buf[0] = 0x47; buf[1] = 0x40; buf[2] = 0x11; buf[3] = 0x10;
        buf[4] = (BYTE)(counter_ & 0xff);
        buf[5] = (BYTE)((counter_ >> 8) & 0xff);
        buf[6] = (BYTE)space_; buf[7] = (BYTE)channel_;
        buf[8] = (BYTE)modelOf();
        buf[9] = (BYTE)(selfName().size() > 6 ? selfName()[6] : 0);
        ++counter_;
        *ppDst = buf;
        *pdwSize = 188;
        if (modelOf()) {    // routing/load tests: a broadcast-like data rate (500 packets per call)
            static thread_local BYTE chunk[188 * 500];
            for (int i = 0; i < 500; ++i) std::memcpy(chunk + 188 * i, buf, 188);
            *ppDst = chunk;
            *pdwSize = sizeof(chunk);
        }
        *pdwRemain = 0;
        return TRUE;
    }
    void PurgeTsStream() override {}
    void Release() override { slow('r'); delete this; }
    LPCTSTR GetTunerName() override { return u"DummyBonDriver"; }
    const BOOL IsTunerOpening() override { return opened_; }
    LPCTSTR EnumTuningSpace(const DWORD dwSpace) override {
        // *_needopen.so: nothing can be listed before OpenTuner, like BonDriver_Proxy
        if (!opened_ && selfName().find("_needopen") != std::string::npos) return nullptr;
        if (modelOf() == 'C') return dwSpace == 0 ? u"CATV" : u"";
        if (modelOf()) {
            if (dwSpace == 0) return u"\u5730\u30c7\u30b8";
            if (dwSpace == 1 && modelOf() == 'M') return u"BS";
            return u"";
        }
        if (dwSpace == 0) return u"Space0";
        if (dwSpace == 1) return u"Space1";
        return u"";
    }
    LPCTSTR EnumChannelName(const DWORD dwSpace, const DWORD dwChannel) override {
        slow('e');
        if (modelOf() == 'C') {
            static const char16_t *const names[] = { u"C1", u"C2", u"C3", u"C4", u"C5" };
            return (dwSpace == 0 && dwChannel < 5) ? names[dwChannel] : u"";
        }
        if (modelOf() == 'T' || modelOf() == 'F') {
            if (dwSpace == 0 && dwChannel == 0) return u"NHK";
            if (dwSpace == 0 && dwChannel == 1) return u"ETV";
            return u"";
        }
        if (modelOf() == 'M') {
            if (dwSpace == 0 && dwChannel == 0) return u"ETV";
            if (dwSpace == 0 && dwChannel == 1) return u"NHK";
            if (dwSpace == 1 && dwChannel == 0) return u"BS1";
            if (dwSpace == 1 && dwChannel == 1) return u"BS3";
            return u"";
        }
        if (dwSpace == 0 && dwChannel == 0) return u"Space0-Ch0";
        if (dwSpace == 0 && dwChannel == 1) return u"Space0-Ch1";
        if (dwSpace == 1 && dwChannel == 0) return u"Space1-Ch0";
        if (dwSpace == 1 && dwChannel == 1) return u"Space1-Ch1";
        return u"";
    }
    const BOOL SetChannel(const DWORD dwSpace, const DWORD dwChannel) override {
        slow('s');
        space_ = dwSpace; channel_ = dwChannel; counter_ = 0; next_ = frameNow(); return TRUE;
    }
    const DWORD GetCurSpace() override { return space_; }
    const DWORD GetCurChannel() override { return channel_; }
    const DWORD GetTotalDeviceNum() override { return 1; }
    const DWORD GetActiveDeviceNum() override { return 1; }
    const BOOL SetLnbPower(const BOOL) override { return TRUE; }
private:
    BOOL opened_;
    DWORD space_, channel_;
    DWORD counter_ = 0;
    uint64_t next_ = 0;
    std::vector<BYTE> chunk_;
};
} // namespace

// A copy named DummyH*.so answers only after 6 seconds, like a relay to a silent server.
extern "C" IBonDriver *CreateBonDriver()
{
    const std::string name = selfName();
    if (name.size() > 6 && name[5] == 'H') std::this_thread::sleep_for(std::chrono::seconds(6));
    return new DummyBonDriver();
}
