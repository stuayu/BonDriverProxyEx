// Dummy BonDriver for the Linux end-to-end test.
// Two tuning spaces, two channels each. Emits 188-byte TS packets whose
// first payload byte counts packets (per channel session, starting at 0),
// so the client test can verify contiguity across server/client queues.
#include <windows.h>
#include <IBonDriver3.h>
#include <atomic>
#include <cstring>

namespace {
class DummyBonDriver : public IBonDriver3 {
public:
    DummyBonDriver() : opened_(false), space_(0x7fffffff), channel_(0x7fffffff) {}
    const BOOL OpenTuner() override { opened_ = true; return TRUE; }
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
        ++counter_;
        *ppDst = buf;
        *pdwSize = 188;
        *pdwRemain = 0;
        return TRUE;
    }
    void PurgeTsStream() override {}
    void Release() override { delete this; }
    LPCTSTR GetTunerName() override { return u"DummyBonDriver"; }
    const BOOL IsTunerOpening() override { return opened_; }
    LPCTSTR EnumTuningSpace(const DWORD dwSpace) override {
        if (dwSpace == 0) return u"Space0";
        if (dwSpace == 1) return u"Space1";
        return u"";
    }
    LPCTSTR EnumChannelName(const DWORD dwSpace, const DWORD dwChannel) override {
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
