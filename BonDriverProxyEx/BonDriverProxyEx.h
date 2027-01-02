#ifndef __BONDRIVER_PROXYEX_H__
#define __BONDRIVER_PROXYEX_H__

#include <winsock2.h>
#include <ws2tcpip.h>
#include <tchar.h>
#include <process.h>
#include <list>
#include <queue>
#include <unordered_map>
#include <atomic>
#include <typeinfo>
#include <iostream>
#include <string>
#include <algorithm>
#include "Common.h"
#include "IBonDriver3.h"
#include <map>
#include <vector>
#include <cstdarg>
#include "Routing.h"
#include "IniCheck.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <memory>
#include "TsmfBond.h"
#ifdef USE_B25_DECODER_DLL
#include "B25Decoder/IB25Decoder.h"
#include "B25Decoder/B25DecoderAdapter.h"
#else
#include "Cas/CasDecoder.h"
#endif // USE_B25_DECODER_DLL
#ifdef USE_B61_DECODER_DLL
#include "B61Decoder/IB61Decoder.h"
#include "B61Decoder/B61DecoderAdapter.h"
#endif // USE_B61_DECODER_DLL

#if defined(_WIN32)
#define HAVE_UI
#ifdef BUILD_AS_SERVICE
#undef HAVE_UI
#endif
#endif

#if _DEBUG
#define _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#define new new(_NORMAL_BLOCK, __FILE__, __LINE__)
#endif

#define WAIT_TIME	10	// GetTsStream()の後で、dwRemainが0だった場合に待つ時間(ms)

////////////////////////////////////////////////////////////////////////////////

#define MAX_HOSTS	8	// listen()できるソケットの最大数
static char g_Host[512];
static char g_Port[256];	// "," separated
#define MAX_LISTEN	64	// addresses x ports
static char g_DriverDir[MAX_PATH + 16];
static size_t g_PacketFifoSize;
static DWORD g_TsPacketBufSize;
static DWORD g_OpenTunerRetDelay;
static BOOL g_SandBoxedRelease;
static BOOL g_DisableUnloadBonDriver;
static DWORD g_ProcessPriority;		// 不要だと思うけど保持しておく
static int g_ThreadPriorityTsReader;
static int g_ThreadPrioritySender;
static EXECUTION_STATE g_ThreadExecutionState;

#include "BdpPacket.h"

#define MAX_DRIVERS	64		// ドライバのグループ数とグループ内の数の両方
static char **g_ppDriver[MAX_DRIVERS];

/**
 * BonDriverDLLごとのステータス情報を管理する構造体
 */
struct stDriver {
	char *strBonDriver;
	HMODULE hModule;
	BOOL bUsed;
	FILETIME ftLoad;
	BOOL bFailed; // ロードに失敗したかどうか
	DWORD dwLastAttempt; // ロードに失敗した時刻を記録（GetTickCount）
	int nRetryCount; // 再試行回数
	int loadCount; // ロード回数
	int bonNumber; // BonDriverの番号(0,1,...)
};
static std::unordered_map<char *, std::vector<stDriver> > DriversMap;


////////////////////////////////////////////////////////////////////////////////

// [PUBLISH] (see RoutingServer.inl)
struct stPublish {
	std::string name;
	unsigned kinds;
};
static std::vector<stPublish> g_Publish;
static std::map<char *, route::Group> g_GroupInfo;
static std::map<std::string, std::shared_ptr<const route::Table> > g_TableCache;
static char g_IniPath[MAX_PATH + 16];
static char g_RouteLogPath[MAX_PATH + 32];
static void RouteLog(const char *fmt, ...);

////////////////////////////////////////////////////////////////////////////////

class cProxyServerEx;
struct stTsReaderArg {
	IBonDriver *pIBon;
	std::atomic<BOOL> StopTsRead;
	std::atomic<BOOL> ChannelChanged;
	DWORD pos;
	std::list<cProxyServerEx *> TsReceiversList;
	std::list<cProxyServerEx *> WaitExclusivePrivList;
	cCriticalSection TsLock;
#ifdef USE_B25_DECODER_DLL
	B25DecoderAdapter b25;
#else
	cCasDecoder b25;
#endif // USE_B25_DECODER_DLL
	BOOL bB25Enable;
#ifdef USE_B61_DECODER_DLL
	B61DecoderAdapter b61;
	BOOL bB61Enable;
#endif // USE_B61_DECODER_DLL
	std::atomic<float> fLastSignalLevel;	// 最新の信号値 (TsReader が 1 秒ごとに更新)
	std::atomic<float> fRxMbps;			// 受信レート (Mbps、1 秒窓)
	std::atomic<DWORD> dwRxBytesWindow;		// 1 秒窓の受信バイト数
	std::atomic<DWORD> dwDiscardCount;		// デコード後に破棄した回数
	stTsReaderArg()
		: pIBon(NULL)
		, StopTsRead(FALSE)
		, ChannelChanged(TRUE)
		, pos(0)
		, TsReceiversList()
		, WaitExclusivePrivList()
		, TsLock()
		, b25()
		, bB25Enable(FALSE)
#ifdef USE_B61_DECODER_DLL
		, b61()
		, bB61Enable(FALSE)
#endif // USE_B61_DECODER_DLL
		, fLastSignalLevel(0)
		, fRxMbps(0)
		, dwRxBytesWindow(0)
		, dwDiscardCount(0)
	{
	};

	BOOL IsB25Enabled()
	{
#ifdef USE_B25_DECODER_DLL
		return bB25Enable && b25.is_loaded();
#else
		return bB25Enable;
#endif // USE_B25_DECODER_DLL
	};
#ifdef USE_B61_DECODER_DLL
	BOOL IsB61Enabled()
	{
		return bB61Enable && b61.is_loaded();
	};
#endif // USE_B61_DECODER_DLL
};

class cProxyServerEx {
#ifdef HAVE_UI
public:
#endif
	SOCKET m_s;
	DWORD m_dwSpace;
	DWORD m_dwChannel;
	char *m_pDriversMapKey;
	int m_iDriverNo;
	BYTE m_bChannelLock;
	char *m_strBonDriver;
	LPCTSTR m_channelName;
	stTsReaderArg *m_pTsReaderArg;
	std::atomic<DWORD> dwSendDrop;		// send() 失敗で破棄したパケット数
#ifdef HAVE_UI
private:
#endif
	int m_iDriverUseOrder;
	IBonDriver *m_pIBon;
	IBonDriver2 *m_pIBon2;
	IBonDriver3 *m_pIBon3;
	HMODULE m_hModule;
	cEvent m_Error;
	BOOL m_bTunerOpen;
	HANDLE m_hTsRead;
	bool m_bInternal;
	cCriticalSection *m_pGroupLock;	// lock of the selected group (GROUP_LOCK=1)	// session of a bonded carrier: no socket, driven through the FIFOs
	class cBondDriver;	// BondServer.inl
	IBonDriver *CreateBondDriver();
	cPacketFifo m_fifoSend;
	cPacketFifo m_fifoRecv;

	DWORD Process();
	int ReceiverHelper(char *pDst, DWORD left);
	static DWORD WINAPI Receiver(LPVOID pv);
	void makePacket(enumCommand eCmd, BOOL b);
	void makePacket(enumCommand eCmd, DWORD dw);
	void makePacket(enumCommand eCmd, LPCTSTR str);
	void makePacket(enumCommand eCmd, BYTE *pSrc, DWORD dwSize, float fSignalLevel);
	static DWORD WINAPI Sender(LPVOID pv);
	static DWORD WINAPI TsReader(LPVOID pv);
	void StopTsReceive();

	BOOL SelectBonDriver(LPCSTR p, BYTE bChannelLock);
	IBonDriver *CreateBonDriver();
	static void FreeUnusedDrivers(const cCriticalSection *pGroupLock);
	void StopTsReaderThread();

	// publish names
	enum RouteResult { ROUTE_OK, ROUTE_NO_CHANNEL, ROUTE_NO_TUNER, ROUTE_LOCKED };
	std::shared_ptr<const route::Table> m_pRouteTable;	// NULL unless a publish name was selected
	static const stPublish *FindPublish(const char *name);
	static const route::Group *GroupInfo(char *key);
	static std::shared_ptr<const route::Table> RouteTable(const stPublish &publish);
	void DetachTuner();
	int ScoreCandidate(const route::Candidate &c, BYTE bChannelLock);
	RouteResult RouteChannel(DWORD &space, DWORD &channel, BYTE bChannelLock);

	// IBonDriver
	const BOOL OpenTuner(void);
	void CloseTuner(void);
	void PurgeTsStream(void);
	void Release(void);

	// IBonDriver2
	LPCTSTR EnumTuningSpace(const DWORD dwSpace);
	LPCTSTR EnumChannelName(const DWORD dwSpace, const DWORD dwChannel);
	const BOOL SetChannel(const DWORD dwSpace, const DWORD dwChannel);

	// IBonDriver3
	const DWORD GetTotalDeviceNum(void);
	const DWORD GetActiveDeviceNum(void);
	const BOOL SetLnbPower(const BOOL bEnable);

public:
	cProxyServerEx();
	~cProxyServerEx();
	void setSocket(SOCKET s){ m_s = s; }
	static DWORD WINAPI Reception(LPVOID pv);
};

static std::list<cProxyServerEx *> g_InstanceList;
static cCriticalSection g_Lock;

// [OPTION] GROUP_LOCK=1 (default): commands are serialized per tuner group, and g_Lock is released
// while a BonDriver is being called, so that a slow tuner delays only its own group.
// Lock order: group lock, then g_Lock, then stTsReaderArg::TsLock.
static bool g_GroupLock;
// The caller holds g_Lock exactly once (and the lock of its group).
struct cUnlockGlobal
{
	cUnlockGlobal() { if (g_GroupLock) g_Lock.Leave(); }
	~cUnlockGlobal() { if (g_GroupLock) g_Lock.Enter(); }
};
// TsReader holds TsLock while it calls the driver, so do not keep g_Lock while waiting for it.
static void EnterTsLock(cCriticalSection &lock)
{
	cUnlockGlobal unlocked;
	lock.Enter();
}
// Counts destructors still running: they release g_Lock, and shutdown has to wait for them.
static std::atomic<int> g_Destructing{0};
struct cDestructing
{
	cDestructing() { ++g_Destructing; }
	~cDestructing() { --g_Destructing; }
};
// Holds the lock of a tuner group, if there is one.
struct cGroupLock
{
	cCriticalSection *m_p;
	explicit cGroupLock(cCriticalSection *p) : m_p(p) { if (m_p) m_p->Enter(); }
	~cGroupLock() { if (m_p) m_p->Leave(); }
};
static cEvent g_ShutdownEvent(TRUE, FALSE);
#if defined(HAVE_UI) || defined(BUILD_AS_SERVICE)
static HANDLE g_hListenThread;
#endif

#endif	// __BONDRIVER_PROXYEX_H__
