// Dummy BonDriver for the Linux end-to-end test.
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
#include <cstring>
#include <dlfcn.h>
#include <string>

namespace {
std::string selfName() {
    Dl_info info;
    if (!dladdr((void *)&selfName, &info) || !info.dli_fname) return "";
    std::string s = info.dli_fname;
    return s.substr(s.find_last_of('/') + 1);
}
char modelOf() { std::string s = selfName(); return s.size() > 6 && (s[5] == 'T' || s[5] == 'M' || s[5] == 'F') ? s[5] : 0; }

class DummyBonDriver : public IBonDriver3 {
public:
    DummyBonDriver() : opened_(false), space_(0x7fffffff), channel_(0x7fffffff) {}
    const BOOL OpenTuner() override { if (modelOf() == 'F') return FALSE; opened_ = true; return TRUE; }
    void CloseTuner() override { opened_ = false; }
    const BOOL SetChannel(const BYTE) override { return TRUE; }
    const float GetSignalLevel() override { return 42.0f; }
    const DWORD WaitTsStream(const DWORD = 0) override { return WAIT_OBJECT_0; }
    const DWORD GetReadyCount() override { return 1; }
    const BOOL GetTsStream(BYTE *pDst, DWORD *pdwSize, DWORD *pdwRemain) override {
        BYTE *src = nullptr;
        if (!GetTsStream(&src, pdwSize, pdwRemain)) return FALSE;
        if (*pdwSize) std::memcpy(pDst, src, *pdwSize);
        return TRUE;
    }
    const BOOL GetTsStream(BYTE **ppDst, DWORD *pdwSize, DWORD *pdwRemain) override {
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
    void Release() override { delete this; }
    LPCTSTR GetTunerName() override { return u"DummyBonDriver"; }
    const BOOL IsTunerOpening() override { return opened_; }
    LPCTSTR EnumTuningSpace(const DWORD dwSpace) override {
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
        space_ = dwSpace; channel_ = dwChannel; counter_ = 0; return TRUE;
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
};
} // namespace

extern "C" IBonDriver *CreateBonDriver() { return new DummyBonDriver(); }
