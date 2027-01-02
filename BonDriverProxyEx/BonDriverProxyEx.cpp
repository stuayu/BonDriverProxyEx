#define _CRT_SECURE_NO_WARNINGS
#include "BonDriverProxyEx.h"
#ifdef __linux__
#define BDP_SEND_FLAGS MSG_NOSIGNAL	// a closed peer must be an error, not SIGPIPE
#else
#define BDP_SEND_FLAGS 0
#endif
#include <strsafe.h> // For StringCchPrintfW

#if _DEBUG
#define DETAILLOG	0
#define DETAILLOG2	1
#endif

#ifdef HAVE_UI
#define WM_TASKTRAY			(WM_USER + 1)
#define ID_TASKTRAY			0
#define ID_TASKTRAY_SHOW	1
#define ID_TASKTRAY_HIDE	2
#define ID_TASKTRAY_RELOAD	3
#define ID_TASKTRAY_EXIT	4
HINSTANCE g_hInstance;
HWND g_hWnd;
HMENU g_hMenu;
// accept と更新時の受付停止を同じロックで直列化する
static cCriticalSection g_AcceptLock;
static size_t g_ConnectionCount = 0;
static bool g_AcceptPaused = false;
static size_t ConnectionCount()
{
	LOCK(g_AcceptLock);
	return g_ConnectionCount;
}
static void ConnectionClosed()
{
	LOCK(g_AcceptLock);
	--g_ConnectionCount;
}
static bool UpdateFreeze(bool force)
{
	LOCK(g_AcceptLock);
	if (!force && g_ConnectionCount != 0)
		return false;
	g_AcceptPaused = true;
	return true;
}
static void UpdateUnfreeze()
{
	LOCK(g_AcceptLock);
	g_AcceptPaused = false;
}
static int g_AutoUpdateMode = 1;
static int g_UpdateCheckHours = 6;
#endif

#ifdef USE_B25_DECODER_DLL
int B25DecoderAdapter::strip        = 1;
int B25DecoderAdapter::emm_proc     = 0;
int B25DecoderAdapter::multi2_round = 4;
using B25Decoder = B25DecoderAdapter;
#endif // USE_B25_DECODER_DLL
#ifdef USE_B61_DECODER_DLL
int B61DecoderAdapter::strip = 0;
#endif // USE_B61_DECODER_DLL

static int g_b25_enable;
#ifdef USE_B61_DECODER_DLL
static int g_b61_enable;
#endif // USE_B61_DECODER_DLL
// アイコンの名前を格納するためのバッファ
char szIconName[256];
#ifdef _WIN32
wchar_t wszIconName[256];
#else
char16_t wszIconName[256];
#endif
// グローバル変数
TCHAR g_szAppName[MAX_PATH];
// 再試行スレッド用変数
static HANDLE g_hRetryThread = NULL;
static BOOL g_bRetryThreadRunning = FALSE;

static void LoadRoutingSettings(const char *szIniPath);
static void LoadBondSettings(const char *szIniPath);
static bool IsBondModule(HMODULE h);
static std::atomic<int> g_BondThreads(0);

#include "IniCheckServer.inl"
#include "CreateTimeout.inl"
static void BuildGroupLocks(const char *szIniPath);
static cCriticalSection *GroupLockFor(const char *name);

static int Init(HMODULE hModule)
{
	char szIniPath[MAX_PATH + 16] = { '\0' };
	GetModuleFileNameA(hModule, szIniPath, MAX_PATH);
	char *p = strrchr(szIniPath, '.');
#ifdef __linux__
	{
		// dladdr may return a bare, relative or absolute path: the extension is looked for after the last '/'
		char *slash = strrchr(szIniPath, '/');
		char *dot = strrchr(slash ? slash : szIniPath, '.');
		if (dot)
			strcpy(dot + 1, "ini");
		else if (strlen(szIniPath) + 4 < sizeof(szIniPath))
			strcat(szIniPath, ".ini");
		else
			return -1;
	}
#else
	if (!p)
		return -1;
	p++;
	strcpy(p, "ini");
#endif

	HANDLE hFile = CreateFileA(szIniPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile == INVALID_HANDLE_VALUE)
		return -2;
	CloseHandle(hFile);
	strcpy(g_IniPath, szIniPath);
	LoadRoutingSettings(szIniPath);
	CheckIniAtStartup(szIniPath);

	GetPrivateProfileStringA("OPTION", "ADDRESS", "127.0.0.1", g_Host, sizeof(g_Host), szIniPath);
	GetPrivateProfileStringA("OPTION", "PORT", "1192", g_Port, sizeof(g_Port), szIniPath);
#ifdef HAVE_UI
	g_AutoUpdateMode = static_cast<int>(GetPrivateProfileIntA("OPTION", "AUTO_UPDATE", 1, szIniPath));
	g_UpdateCheckHours = static_cast<int>(GetPrivateProfileIntA("OPTION", "UPDATE_CHECK_HOURS", 6, szIniPath));
#endif
	g_OpenTunerRetDelay = GetPrivateProfileIntA("OPTION", "OPENTUNER_RETURN_DELAY", 0, szIniPath);
	g_CreateTimeout = GetPrivateProfileIntA("OPTION", "CREATE_TIMEOUT", 0, szIniPath);
	if (g_CreateTimeout > 600)
		g_CreateTimeout = 600;
	g_SandBoxedRelease = GetPrivateProfileIntA("OPTION", "SANDBOXED_RELEASE", 0, szIniPath);
	g_DisableUnloadBonDriver = GetPrivateProfileIntA("OPTION", "DISABLE_UNLOAD_BONDRIVER", 0, szIniPath);
	g_b25_enable = GetPrivateProfileIntA("OPTION", "B25", 0, szIniPath);
#ifdef USE_B61_DECODER_DLL
	g_b61_enable = GetPrivateProfileIntA("OPTION", "B61", 0, szIniPath);
	if (g_b61_enable)
		B61DecoderAdapter::strip = GetPrivateProfileIntA("OPTION", "B61_STRIP", 0, szIniPath);
#endif // USE_B61_DECODER_DLL
	// INIファイルからアイコンの名前を取得
	GetPrivateProfileStringA("OPTION", "ICON", "BDPEX_ICON_DEFAULT", szIconName, sizeof(szIconName), szIniPath);
	MultiByteToWideChar(CP_ACP, 0, szIconName, -1, wszIconName, sizeof(wszIconName) / sizeof(wszIconName[0]));

	if (g_b25_enable)
	{
		B25Decoder::strip = GetPrivateProfileIntA("OPTION", "STRIP", 1, szIniPath);
		B25Decoder::emm_proc = GetPrivateProfileIntA("OPTION", "EMM", 0, szIniPath);
		{
			// 負の値だとデコードが終わらなくなる
			const int n = GetPrivateProfileIntA("OPTION", "MULTI2ROUND", 4, szIniPath);
			B25Decoder::multi2_round = (n > 0) ? n : 4;
		}
#ifndef USE_B25_DECODER_DLL
		cCasDecoder::LoadSettings(szIniPath);
#endif // USE_B25_DECODER_DLL
	}

	{
		// 負の値は巨大なサイズに化けるので、範囲外は既定値にする
		const int nFifo = GetPrivateProfileIntA("SYSTEM", "PACKET_FIFO_SIZE", 64, szIniPath);
		g_PacketFifoSize = (nFifo > 0) ? nFifo : 64;
		const int nBuf = GetPrivateProfileIntA("SYSTEM", "TSPACKET_BUFSIZE", (188 * 1024), szIniPath);
		g_TsPacketBufSize = (nBuf >= 188 && nBuf <= 64 * 1024 * 1024) ? nBuf : (188 * 1024);
	}

	char szPriority[128];
	GetPrivateProfileStringA("SYSTEM", "PROCESSPRIORITY", "NORMAL", szPriority, sizeof(szPriority), szIniPath);
	if (strcmp(szPriority, "REALTIME") == 0)
		g_ProcessPriority = REALTIME_PRIORITY_CLASS;
	else if (strcmp(szPriority, "HIGH") == 0)
		g_ProcessPriority = HIGH_PRIORITY_CLASS;
	else if (strcmp(szPriority, "ABOVE_NORMAL") == 0)
		g_ProcessPriority = ABOVE_NORMAL_PRIORITY_CLASS;
	else if (strcmp(szPriority, "BELOW_NORMAL") == 0)
		g_ProcessPriority = BELOW_NORMAL_PRIORITY_CLASS;
	else if (strcmp(szPriority, "IDLE") == 0)
		g_ProcessPriority = IDLE_PRIORITY_CLASS;
	else
		g_ProcessPriority = NORMAL_PRIORITY_CLASS;
	SetPriorityClass(GetCurrentProcess(), g_ProcessPriority);

	GetPrivateProfileStringA("SYSTEM", "THREADPRIORITY_TSREADER", "NORMAL", szPriority, sizeof(szPriority), szIniPath);
	if (strcmp(szPriority, "CRITICAL") == 0)
		g_ThreadPriorityTsReader = THREAD_PRIORITY_TIME_CRITICAL;
	else if (strcmp(szPriority, "HIGHEST") == 0)
		g_ThreadPriorityTsReader = THREAD_PRIORITY_HIGHEST;
	else if (strcmp(szPriority, "ABOVE_NORMAL") == 0)
		g_ThreadPriorityTsReader = THREAD_PRIORITY_ABOVE_NORMAL;
	else if (strcmp(szPriority, "BELOW_NORMAL") == 0)
		g_ThreadPriorityTsReader = THREAD_PRIORITY_BELOW_NORMAL;
	else if (strcmp(szPriority, "LOWEST") == 0)
		g_ThreadPriorityTsReader = THREAD_PRIORITY_LOWEST;
	else if (strcmp(szPriority, "IDLE") == 0)
		g_ThreadPriorityTsReader = THREAD_PRIORITY_IDLE;
	else
		g_ThreadPriorityTsReader = THREAD_PRIORITY_NORMAL;

	GetPrivateProfileStringA("SYSTEM", "THREADPRIORITY_SENDER", "NORMAL", szPriority, sizeof(szPriority), szIniPath);
	if (strcmp(szPriority, "CRITICAL") == 0)
		g_ThreadPrioritySender = THREAD_PRIORITY_TIME_CRITICAL;
	else if (strcmp(szPriority, "HIGHEST") == 0)
		g_ThreadPrioritySender = THREAD_PRIORITY_HIGHEST;
	else if (strcmp(szPriority, "ABOVE_NORMAL") == 0)
		g_ThreadPrioritySender = THREAD_PRIORITY_ABOVE_NORMAL;
	else if (strcmp(szPriority, "BELOW_NORMAL") == 0)
		g_ThreadPrioritySender = THREAD_PRIORITY_BELOW_NORMAL;
	else if (strcmp(szPriority, "LOWEST") == 0)
		g_ThreadPrioritySender = THREAD_PRIORITY_LOWEST;
	else if (strcmp(szPriority, "IDLE") == 0)
		g_ThreadPrioritySender = THREAD_PRIORITY_IDLE;
	else
		g_ThreadPrioritySender = THREAD_PRIORITY_NORMAL;
{
	// [OPTION]
	// BONDRIVER=PT-T
	// [BONDRIVER]
	// 00=PT-T;BonDriver_PT3-T0.dll;BonDriver_PT3-T1.dll
	// 01=PT-S;BonDriver_PT3-S0.dll;BonDriver_PT3-S1.dll
	// DIR_PATH=C:\BonDriverProxyEx\BonDriver

	int cntD, cntT = 0; // ドライバカウントの初期化
	size_t dirPathLen, bufLen = 0U; // パス長とバッファ長の初期化
	char *str, *strPath, *pos, *pp[MAX_DRIVERS + 1], **ppDriver; // 文字列ポインタの宣言
	char tag[4], buf[MAX_PATH * 4]; // タグとバッファの宣言
	char lastChr = '\0'; // 最後の文字の初期化

	// iniファイルからDIR_PATHを取得
	GetPrivateProfileStringA("BONDRIVER", "DIR_PATH", "", g_DriverDir, sizeof(g_DriverDir), szIniPath);
	dirPathLen = strlen(g_DriverDir);
	if (dirPathLen)
	{
		lastChr = g_DriverDir[dirPathLen - 1];
		if (lastChr != '\\' && lastChr != '/')
		{
			if (dirPathLen + 1 >= sizeof(g_DriverDir))
			{
				g_DriverDir[0] = '\0';
				dirPathLen = 0;
			}
			else
			{
				g_DriverDir[dirPathLen] = '\\';
				++dirPathLen;
			}
		}
	}

	// ドライバの読み込みループ
	for (int i = 0; i < MAX_DRIVERS; i++)
	{
		// タグの生成
		tag[0] = (char)('0' + (i / 10));
		tag[1] = (char)('0' + (i % 10));
		tag[2] = '\0';

		// iniファイルからドライバ情報を取得
		GetPrivateProfileStringA("BONDRIVER", tag, "", buf, sizeof(buf), szIniPath);
		if (buf[0] == '\0')
		{
			g_ppDriver[cntT] = NULL;
			break;
		}

		// ドライバ情報の解析
		// format: GroupName;BonDriver1;BonDriver2;BonDriver3...
		// e.g.  : PT-T;BonDriver_PT3-T0.dll;BonDriver_PT3-T1.dll
		bufLen = strlen(buf);
		str = new char[bufLen + 1];
		strcpy(str, buf);
		pos = pp[0] = str;
		cntD = 1;
		for (;;)
		{
			p = strchr(pos, ';');
			if (p)
			{
				*p = '\0';
				pos = pp[cntD++] = p + 1;
				if (cntD > (MAX_DRIVERS - 1))
					break;
			}
			else
				break;
		}
		if (cntD == 1)
		{
			delete[] str;
			continue;
		}
		else if (dirPathLen)
		{
			pp[cntD] = NULL;
			strPath = new char[(dirPathLen * (cntD - 1)) + bufLen + 1];
			strcpy(strPath, str);
			pp[0] = strPath;
			p = &strPath[strlen(strPath)];
			pos = pp[1];
			for (int j = 1; pos != NULL;)
			{
				++p;
				memcpy(p, g_DriverDir, dirPathLen);
				memcpy(p + dirPathLen, pos, strlen(pos) + 1);
				pp[j] = p;
				p += strlen(p);
				pos = pp[++j];
			}
			delete[] str;
		}
		ppDriver = g_ppDriver[cntT++] = new char *[cntD];
		memcpy(ppDriver, pp, sizeof(char *) * cntD);
		std::vector<stDriver> &vstDriver = DriversMap.emplace(ppDriver[0], cntD - 1).first->second;
		for (int j = 1; j < cntD; j++)
		{
			vstDriver[j - 1].strBonDriver = ppDriver[j]; // DLL文字列
			vstDriver[j - 1].hModule = NULL;
			vstDriver[j - 1].bUsed = FALSE; // 使用中かどうか(使用中: TRUE, 未使用: FALSE)
			vstDriver[j - 1].bFailed = FALSE;
			vstDriver[j - 1].dwLastAttempt = 0;
			vstDriver[j - 1].nRetryCount = 0;
			vstDriver[j - 1].loadCount = 0;
			vstDriver[j - 1].bonNumber = j - 1;
		}

	}
}


	LoadBondSettings(szIniPath);	// needs the driver groups
	BuildGroupLocks(szIniPath);

#if _DEBUG && DETAILLOG2
	for (int i = 0; i < MAX_DRIVERS; i++)
	{
		if (g_ppDriver[i] == NULL)
			break;

		_RPT2(_CRT_WARN, "Driver Group %02d: %s\n", i, g_ppDriver[i][0]);
		std::vector<stDriver> &v = DriversMap.at(g_ppDriver[i][0]);

		for (size_t j = 0; j < v.size(); j++) {
			_RPT4(_CRT_WARN, "  BonDriver: %s\n    hModule: %p\n    bUsed: %d\n    bFailed: %d\n",
				v[j].strBonDriver, v[j].hModule, v[j].bUsed, v[j].bFailed);
			_RPT4(_CRT_WARN, "    dwLastAttempt: %lu\n    nRetryCount: %d\n    loadCount: %d\n    bonNumber: %d\n",
				v[j].dwLastAttempt, v[j].nRetryCount, v[j].loadCount, v[j].bonNumber);
		}
	}
#endif


	OSVERSIONINFOEXA osvi = {};
	osvi.dwOSVersionInfoSize = sizeof(osvi);
	osvi.dwMajorVersion = 6;	// >= Vista
	if (VerifyVersionInfoA(&osvi, VER_MAJORVERSION, VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER_EQUAL)))
		g_ThreadExecutionState = ES_SYSTEM_REQUIRED | ES_CONTINUOUS | ES_AWAYMODE_REQUIRED;
	else
		g_ThreadExecutionState = ES_SYSTEM_REQUIRED | ES_CONTINUOUS;

	return 0;
}

#if defined(HAVE_UI) || defined(BUILD_AS_SERVICE)
static void ShutdownInstances()
{
	// シャットダウンイベントトリガ
	if (!g_ShutdownEvent.IsSet())
		g_ShutdownEvent.Set();

	// まず待ち受けスレッドの終了を待つ
#ifndef HAVE_UI
	g_Lock.Enter();
#endif
	if (g_hListenThread != NULL)
	{
		WaitForSingleObject(g_hListenThread, INFINITE);
		CloseHandle(g_hListenThread);
		g_hListenThread = NULL;
	}
#ifndef HAVE_UI
	g_Lock.Leave();
#endif

	// 全クライアントインスタンスの終了を待つ
	for (;;)
	{
#ifdef HAVE_UI
		// 選択前の接続とデストラクタの終了も待つ
		size_t num = ConnectionCount();
#else
		// リスト削除後にデストラクタが終わるまで待つ
		g_Lock.Enter();
		size_t num = g_InstanceList.size();
		g_Lock.Leave();
#endif
		if (num == 0 && g_BondThreads == 0 && g_Destructing == 0)
			break;
		Sleep(10);
	}

	// シャットダウンイベントクリア
	g_ShutdownEvent.Reset();
}
#endif

static void CleanUp()
{
	// ドライバのクリーンアップ処理
	for (int i = 0; i < MAX_DRIVERS; i++)
	{
		if (g_ppDriver[i] == NULL)
			break;
		// ドライバのリストを取得
		std::vector<stDriver> &v = DriversMap.at(g_ppDriver[i][0]);
		for (size_t j = 0; j < v.size(); j++)
		{
			if (v[j].hModule != NULL)
				FreeLibrary(v[j].hModule); // ロードされたモジュールを解放
		}
		delete[] g_ppDriver[i][0]; // ドライバ名のメモリを解放
		delete[] g_ppDriver[i]; // ドライバリストのメモリを解放
		g_ppDriver[i] = NULL;
	}
	DriversMap.clear(); // ドライバマップをクリア
}

cProxyServerEx::cProxyServerEx() : m_Error(TRUE, FALSE)
{
	// メンバ変数の初期化
	m_s = INVALID_SOCKET;
	m_hModule = NULL;
	m_pIBon = m_pIBon2 = m_pIBon3 = NULL;
	m_bTunerOpen = FALSE;
	m_bChannelLock = 0;
	m_hTsRead = NULL;
	m_pTsReaderArg = NULL;
	m_bInternal = false;
	m_pGroupLock = NULL;
	dwSendDrop = 0;
	m_dwSpace = m_dwChannel = 0x7fffffff; // INT_MAX
	m_pDriversMapKey = m_strBonDriver = NULL;
	m_iDriverNo = -1;
	m_iDriverUseOrder = 0;
	m_channelName = _T("");
}

cProxyServerEx::~cProxyServerEx()
{
	cDestructing destructing;	// first, so that it is destroyed last
	cGroupLock group(m_pGroupLock);
	LOCK(g_Lock); // グローバルロックを取得
	g_InstanceList.remove(this);

	// チューナのインスタンス(IBonDriver)を他のクライアントと共有しているか
	BOOL bShared = FALSE;
	for (auto pInstance : g_InstanceList)
	{
		if (m_pIBon != NULL && pInstance->m_pIBon == m_pIBon)
		{
			bShared = TRUE;
			break;
		}
	}
	if (!bShared)
	{
		if (m_hTsRead)
		{
			StopTsReaderThread();
		}

		try { Release(); } catch (...) {} // リソースの解放
	}
	else
	{
		if (m_hTsRead)
			StopTsReceive(); // TS受信を停止
	}
	// 使うクライアントがいなくなったBonDriverの枠とモジュールを解放
	FreeUnusedDrivers(m_pGroupLock);
	if (m_s != INVALID_SOCKET)
	{
		::shutdown(m_s, SD_BOTH);
		::closesocket(m_s);
	}
}

DWORD WINAPI cProxyServerEx::Reception(LPVOID pv)
{
	cProxyServerEx *pProxy = static_cast<cProxyServerEx *>(pv);

	// 内部でCOMを使用しているBonDriverに対する対策
	HRESULT hr = ::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE | COINIT_SPEED_OVER_MEMORY);

	// 接続クライアントがいる間はスリープ抑止
	EXECUTION_STATE es = ::SetThreadExecutionState(g_ThreadExecutionState);

	// プロキシサーバーの処理を実行
	DWORD ret = pProxy->Process();
	delete pProxy; // プロキシサーバーオブジェクトを削除

#ifdef HAVE_UI
	ConnectionClosed();
	// UIが有効な場合、ウィンドウを再描画
	::InvalidateRect(g_hWnd, NULL, TRUE);
#endif

	// スレッド実行状態を元に戻す
	if (es != NULL)
		::SetThreadExecutionState(es);

	// COMライブラリの初期化を解除
	if (SUCCEEDED(hr))
		::CoUninitialize();

	return ret;
}

DWORD cProxyServerEx::Process()
{
	HANDLE hThread[2] = { NULL, NULL };
	if (!m_bInternal)
	{
		hThread[0] = ::CreateThread(NULL, 0, cProxyServerEx::Sender, this, 0, NULL);
		if (hThread[0] == NULL)
			return 1;
		::SetThreadPriority(hThread[0], g_ThreadPrioritySender);

		hThread[1] = ::CreateThread(NULL, 0, cProxyServerEx::Receiver, this, 0, NULL);
	}
	if (!m_bInternal && hThread[1] == NULL)
	{
		m_Error.Set();
		::WaitForSingleObject(hThread[0], INFINITE);
		::CloseHandle(hThread[0]);
		return 2;
	}

	HANDLE h[3] = { m_Error, m_fifoRecv.GetEventHandle(), g_ShutdownEvent };
	for (;;)
	{
		DWORD dwRet = ::WaitForMultipleObjects(3, h, FALSE, INFINITE);
		switch (dwRet)
		{
		case WAIT_OBJECT_0:
			goto end;

		case WAIT_OBJECT_0 + 1:
		{
			// コマンド処理の全体をロックするので、BonDriver_Proxyをロードして自分自身に
			// 接続させるとデッドロックする
			// しかしそうしなければ困る状況と言うのは多分無いと思うので、これは仕様と言う事で
			cPacketHolder *pPh;
			m_fifoRecv.Pop(&pPh);
			// The lock of the group this connection uses; it is decided by the group name.
			cCriticalSection *pLock = m_pGroupLock;
			if (g_GroupLock && pPh->GetCommand() == eSelectBonDriver && pPh->GetBodyLength() > sizeof(char) &&
				pPh->m_pPacket->payload[pPh->GetBodyLength() - 1] == '\0')
			{
				std::string name((const char *)(pPh->m_pPacket->payload));
				const size_t colon = name.rfind(':');
				if (colon != std::string::npos && (name.compare(colon, std::string::npos, ":desc") == 0 || name.compare(colon, std::string::npos, ":asc") == 0))
					name.resize(colon);
				cCriticalSection *pSelected = GroupLockFor(name.c_str());
				if (pSelected && pSelected != pLock)
				{
					if (m_pIBon)
					{
						// moving a tuner in use to a group with another lock is not supported
						makePacket(eSelectBonDriver, FALSE);
						delete pPh;
						break;
					}
					pLock = m_pGroupLock = pSelected;
				}
			}
			cGroupLock group(pLock);
			LOCK(g_Lock);
#if _DEBUG && DETAILLOG2
			{
				char *CommandName[]={
					"eSelectBonDriver",
					"eCreateBonDriver",
					"eOpenTuner",
					"eCloseTuner",
					"eSetChannel1",
					"eGetSignalLevel",
					"eWaitTsStream",
					"eGetReadyCount",
					"eGetTsStream",
					"ePurgeTsStream",
					"eRelease",

					"eGetTunerName",
					"eIsTunerOpening",
					"eEnumTuningSpace",
					"eEnumChannelName",
					"eSetChannel2",
					"eGetCurSpace",
					"eGetCurChannel",

					"eGetTotalDeviceNum",
					"eGetActiveDeviceNum",
					"eSetLnbPower",

					"eGetClientInfo",
				};
				if (pPh->GetCommand() <= eGetClientInfo)
				{
					_RPT2(_CRT_WARN, "Recieve Command : [%s] / this[%p]\n", CommandName[pPh->GetCommand()], this);
				}
				else
				{
					_RPT2(_CRT_WARN, "Illegal Command : [%d] / this[%p]\n", (int)(pPh->GetCommand()), this);
				}
			}
#endif
			// コマンド処理(clientからの要求に応じた処理)
			switch (pPh->GetCommand())
			{
			case eSelectBonDriver:
			{
				if (pPh->GetBodyLength() <= sizeof(char) || pPh->m_pPacket->payload[pPh->GetBodyLength() - 1] != '\0')
					makePacket(eSelectBonDriver, FALSE);
				else
				{
					char *p;
					if ((p = ::strrchr((char *)(pPh->m_pPacket->payload), ':')) != NULL)
					{
						if (::strcmp(p, ":desc") == 0)	// 降順
						{
							*p = '\0';
							m_iDriverUseOrder = 1;
						}
						else if (::strcmp(p, ":asc") == 0)	// 昇順
							*p = '\0';
					}
					BOOL b;
					const stPublish *publish = (m_pIBon == NULL) ? FindPublish((LPCSTR)(pPh->m_pPacket->payload)) : NULL;
					if (publish)
					{
						m_pRouteTable = RouteTable(*publish);
						b = !m_pRouteTable->spaces.empty();
					}
					else
						b = SelectBonDriver((LPCSTR)(pPh->m_pPacket->payload), 0);
					if (b)
						g_InstanceList.push_back(this);
					makePacket(eSelectBonDriver, b);
				}
				break;
			}

			case eCreateBonDriver:
			{
				if (m_pIBon == NULL && m_pRouteTable)
					makePacket(eCreateBonDriver, TRUE);	// the tuner is chosen at SetChannel
				else if (m_pIBon == NULL)
				{
					BOOL bFind = FALSE;
					for (auto pInstance : g_InstanceList)
					{
						if (pInstance == this)
							continue;
						if (m_hModule == pInstance->m_hModule)
						{
							if (pInstance->m_pIBon != NULL)
							{
								bFind = TRUE;	// ここに来るのはかなりのレアケースのハズ
								m_pIBon = pInstance->m_pIBon;
								m_pIBon2 = pInstance->m_pIBon2;
								m_pIBon3 = pInstance->m_pIBon3;
								break;
							}
							// ここに来るのは上より更にレアケース
							// 一応リストの最後まで検索してみて、それでも見つからなかったら
							// CreateBonDriver()をやらせてみる
						}
					}
					if (!bFind)
					{
						if ((CreateBonDriver() != NULL) && (m_pIBon2 != NULL))
							makePacket(eCreateBonDriver, TRUE);
						else
						{
							makePacket(eCreateBonDriver, FALSE);
							m_Error.Set();
						}
					}
					else
						makePacket(eCreateBonDriver, TRUE);
				}
				else
					makePacket(eCreateBonDriver, TRUE);
				break;
			}

			case eOpenTuner:
			{
				if (m_pRouteTable && m_pIBon == NULL)
				{
					makePacket(eOpenTuner, TRUE);
					break;
				}
				BOOL bFind = FALSE;
				{
					for (auto pInstance : g_InstanceList)
					{
						if (pInstance == this)
							continue;
						if ((m_pIBon != NULL) && (m_pIBon == pInstance->m_pIBon))
						{
							if (pInstance->m_bTunerOpen)
							{
								bFind = TRUE;
								m_bTunerOpen = TRUE;
								break;
							}
						}
					}
				}
				if (!bFind)
					m_bTunerOpen = OpenTuner();
				makePacket(eOpenTuner, m_bTunerOpen);
				break;
			}

			case eCloseTuner:
			{
				if (m_pRouteTable)
				{
					DetachTuner();
					break;
				}
				BOOL bFind = FALSE;
				for (auto pInstance : g_InstanceList)
				{
					if (pInstance == this)
						continue;
					if ((m_pIBon != NULL) && (m_pIBon == pInstance->m_pIBon))
					{
						if (pInstance->m_bTunerOpen)
						{
							bFind = TRUE;
							break;
						}
					}
				}
				if (!bFind)
				{
					if (m_hTsRead)
					{
						StopTsReaderThread();
					}
					CloseTuner();
				}
				else
				{
					if (m_hTsRead)
						StopTsReceive();
				}
				m_bChannelLock = 0;
				m_dwSpace = m_dwChannel = 0x7fffffff;	// INT_MAX
				m_channelName = _T("");
				m_hTsRead = NULL;
				m_pTsReaderArg = NULL;
				m_bTunerOpen = FALSE;
				break;
			}

			case ePurgeTsStream:
			{
				if (m_hTsRead)
				{
					EnterTsLock(m_pTsReaderArg->TsLock);
					if (m_pTsReaderArg->TsReceiversList.size() <= 1)
					{
						PurgeTsStream();
						m_pTsReaderArg->pos = 0;
					}
#if _DEBUG && DETAILLOG2
					_RPT2(_CRT_WARN, "ePurgeTsStream : [%d] / size[%zu]\n", (m_pTsReaderArg->TsReceiversList.size() <= 1) ? 1 : 0, m_pTsReaderArg->TsReceiversList.size());
#endif
					m_pTsReaderArg->TsLock.Leave();
					makePacket(ePurgeTsStream, TRUE);
				}
				else
					makePacket(ePurgeTsStream, FALSE);
				break;
			}

			case eRelease:
				m_Error.Set();
				break;

			case eEnumTuningSpace:
			{
				if (pPh->GetBodyLength() != sizeof(DWORD))
					makePacket(eEnumTuningSpace, _T(""));
				else
				{
					const DWORD dwSpaceNo = ::ntohl(*(DWORD *)(pPh->m_pPacket->payload));
					LPCTSTR p = NULL;
					if (!m_pRouteTable)
						p = EnumTuningSpace(dwSpaceNo);
					else if (dwSpaceNo < m_pRouteTable->spaces.size())
						p = m_pRouteTable->spaces[dwSpaceNo].name.c_str();
					if (p)
						makePacket(eEnumTuningSpace, p);
					else
						makePacket(eEnumTuningSpace, _T(""));
				}
				break;
			}

			case eEnumChannelName:
			{
				if (pPh->GetBodyLength() != (sizeof(DWORD) * 2))
					makePacket(eEnumChannelName, _T(""));
				else
				{
					const DWORD dwSpaceNo = ::ntohl(*(DWORD *)(pPh->m_pPacket->payload));
					const DWORD dwChannelNo = ::ntohl(*(DWORD *)&(pPh->m_pPacket->payload[sizeof(DWORD)]));
					LPCTSTR p = NULL;
					if (!m_pRouteTable)
						p = EnumChannelName(dwSpaceNo, dwChannelNo);
					else if (const route::VChannel *vc = m_pRouteTable->find(dwSpaceNo, dwChannelNo))
						p = vc->name.c_str();
					if (p)
						makePacket(eEnumChannelName, p);
					else
						makePacket(eEnumChannelName, _T(""));
				}
				break;
			}

			case eSetChannel2:
			{
				if (pPh->GetBodyLength() != ((sizeof(DWORD) * 2) + sizeof(BYTE)))
					makePacket(eSetChannel2, (DWORD)0xff);
				else
				{
					BYTE bChannelLock = pPh->m_pPacket->payload[sizeof(DWORD) * 2];
					DWORD dwReqSpace = ::ntohl(*(DWORD *)(pPh->m_pPacket->payload));
					DWORD dwReqChannel = ::ntohl(*(DWORD *)&(pPh->m_pPacket->payload[sizeof(DWORD)]));
					if (m_pRouteTable)
					{
						const RouteResult result = RouteChannel(dwReqSpace, dwReqChannel, bChannelLock);
						if (result != ROUTE_OK)
						{
							// no such channel / no tuner: report it and keep the connection
							makePacket(eSetChannel2, (DWORD)((result == ROUTE_LOCKED) ? 0x01 : 0xff));
							break;
						}
					}
					if ((dwReqSpace == m_dwSpace) && (dwReqChannel == m_dwChannel))
					{
						// 既にリクエストされたチャンネルを選局済み
#if _DEBUG && DETAILLOG2
						_RPT2(_CRT_WARN, "** already tuned! ** : m_dwSpace[%d] / m_dwChannel[%d]\n", dwReqSpace, dwReqChannel);
#endif
						// 必ずtrueのハズだけど、一応
						if (m_hTsRead)
						{
							// このインスタンスが要求している優先度が255であった場合に
							if (bChannelLock == 0xff)
							{
								// 現在の配信リストには優先度255のインスタンスが既にいるか？
								BOOL bFind = FALSE;
								EnterTsLock(m_pTsReaderArg->TsLock);
								for (auto pReceiver : m_pTsReaderArg->TsReceiversList)
								{
									if ((pReceiver != this) && (pReceiver->m_bChannelLock == 0xff))
									{
										bFind = TRUE;
										break;
									}
								}
								m_pTsReaderArg->TsLock.Leave();
								if (bFind)
								{
									// いた場合は、このインスタンスの優先度を暫定的に254にする
									bChannelLock = 0xfe;
									// 排他権取得待ちリストにまだ自身が含まれていなければ追加
									bFind = FALSE;
									for (auto pPriv : m_pTsReaderArg->WaitExclusivePrivList)
									{
										if (pPriv == this)
										{
											bFind = TRUE;
											break;
										}
									}
									if (!bFind)
										m_pTsReaderArg->WaitExclusivePrivList.push_back(this);
#if _DEBUG && DETAILLOG2
									_RPT2(_CRT_WARN, "** exclusive tuner! ** : wait-exclusivepriv-list size[%zu] / added[%d]\n", m_pTsReaderArg->WaitExclusivePrivList.size(), bFind ? 0 : 1);
#endif
								}
							}
						}
						m_bChannelLock = bChannelLock;
						makePacket(eSetChannel2, (DWORD)0x00);
					}
					else
					{
						BOOL bSuccess;
						BOOL bLocked = FALSE;
						BOOL bShared = FALSE;
						BOOL bSetChannel = FALSE;
						cProxyServerEx *pHavePriv = NULL;
						for (auto pInstance1 : g_InstanceList)
						{
							if (pInstance1 == this)
								continue;
							// ひとまず現在のインスタンスが共有されているかどうかを確認しておく
							if ((m_pIBon != NULL) && (m_pIBon == pInstance1->m_pIBon))
								bShared = TRUE;

							// 対象BonDriver群の中でチューナをオープンしているもの
							if (m_pDriversMapKey == pInstance1->m_pDriversMapKey && pInstance1->m_pIBon != NULL && pInstance1->m_bTunerOpen)
							{
								// かつクライアントからの要求と同一チャンネルを選択しているもの
								if (pInstance1->m_dwSpace == dwReqSpace && pInstance1->m_dwChannel == dwReqChannel)
								{
									// 今クライアントがオープンしているチューナに関して
									if (m_pIBon != NULL)
									{
										BOOL bModule = FALSE;
										BOOL bIBon = FALSE;
										BOOL bTuner = FALSE;
										for (auto pInstance2 : g_InstanceList)
										{
											if (pInstance2 == this)
												continue;
											if (m_hModule == pInstance2->m_hModule)
											{
												bModule = TRUE;	// モジュール使用者有り
												if (m_pIBon == pInstance2->m_pIBon)
												{
													bIBon = TRUE;	// インスタンス使用者有り
													if (pInstance2->m_bTunerOpen)
													{
														bTuner = TRUE;	// チューナ使用者有り
														break;
													}
												}
											}
										}

										// チューナ使用者無しならクローズ
										if (!bTuner)
										{
											if (m_hTsRead)
											{
												StopTsReaderThread();
											}
											CloseTuner();
											//m_bTunerOpen = FALSE;
											// かつインスタンス使用者も無しならインスタンスリリース
											if (!bIBon)
											{
												Release();
												// m_pIBon = NULL;
											}
										}
										else	// 他にチューナ使用者有りの場合
										{
											// 現在TSストリーム配信中ならその配信対象リストから自身を削除
											if (m_hTsRead)
												StopTsReceive();
										}
									}

									// このインスタンスが要求している優先度が255であった場合に
									if (bChannelLock == 0xff)
									{
										// 切り替え先チューナに対して優先度255のインスタンスが既にいるか？
										for (auto pInstance2 : g_InstanceList)
										{
											if (pInstance2 == this)
												continue;
											if (pInstance2->m_pIBon == pInstance1->m_pIBon)
											{
												if (pInstance2->m_bChannelLock == 0xff)
												{
													// いた場合は、このインスタンスの優先度を暫定的に254にする
													// (そうしないと、優先度255のインスタンスもチャンネル変更できなくなる為)
													bChannelLock = 0xfe;
													pHavePriv = pInstance2;
													break;
												}
											}
										}
									}

									// インスタンス切り替え
									m_hModule = pInstance1->m_hModule;
									m_iDriverNo = pInstance1->m_iDriverNo;
									m_pIBon = pInstance1->m_pIBon;
									m_pIBon2 = pInstance1->m_pIBon2;
									m_pIBon3 = pInstance1->m_pIBon3;
									m_bTunerOpen = TRUE;
									m_hTsRead = pInstance1->m_hTsRead;	// この時点でもNULLの可能性はゼロではない
									m_pTsReaderArg = pInstance1->m_pTsReaderArg;
									m_strBonDriver = pInstance1->m_strBonDriver;
									m_channelName = pInstance1->m_channelName;
									if (m_hTsRead)
									{
										EnterTsLock(m_pTsReaderArg->TsLock);
										m_pTsReaderArg->TsReceiversList.push_back(this);
										m_pTsReaderArg->TsLock.Leave();
									}
#if _DEBUG && DETAILLOG2
									_RPT3(_CRT_WARN, "** found! ** : m_hModule[%p] / m_iDriverNo[%d] / m_pIBon[%p]\n", m_hModule, m_iDriverNo, m_pIBon);
									_RPT3(_CRT_WARN, "             : m_dwSpace[%d] / m_dwChannel[%d] / m_bChannelLock[%d]\n", dwReqSpace, dwReqChannel, bChannelLock);
#endif
									// このインスタンスの優先度が下げられた場合
									if (pHavePriv != NULL)
									{
										if (m_hTsRead)
										{
											// 排他権取得待ちリストにまだ自身が含まれていなければ追加
											BOOL bFind = FALSE;
											for (auto pPriv : m_pTsReaderArg->WaitExclusivePrivList)
											{
												if (pPriv == this)
												{
													bFind = TRUE;
													break;
												}
											}
											if (!bFind)
												m_pTsReaderArg->WaitExclusivePrivList.push_back(this);
#if _DEBUG && DETAILLOG2
											_RPT2(_CRT_WARN, "** exclusive tuner! ** : wait-exclusivepriv-list size[%zu] / added[%d]\n", m_pTsReaderArg->WaitExclusivePrivList.size(), bFind ? 0 : 1);
#endif
										}
										else
										{
											// この処理の意図は少し下の同じ処理のコメント参照
											pHavePriv->m_bChannelLock = 0;
											bChannelLock = 0xff;
										}
									}
									goto ok;	// これは酷い
								}
							}
						}

						// 同一チャンネルを使用中のチューナは見つからず、現在のチューナは共有されていたら
						if (bShared)
						{
							// 出来れば未使用、無理ならなるべくロックされてないチューナを選択して、
							// 一気にチューナオープン状態にまで持って行く
							if (SelectBonDriver(m_pDriversMapKey, bChannelLock))
							{
								if (m_pIBon == NULL)
								{
									// 未使用チューナがあった
									if ((CreateBonDriver() == NULL) || (m_pIBon2 == NULL))
									{
										makePacket(eSetChannel2, (DWORD)0xff);
										m_Error.Set();
										break;
									}
								}
								if (!m_bTunerOpen)
								{
									m_bTunerOpen = OpenTuner();
									if (!m_bTunerOpen)
									{
										makePacket(eSetChannel2, (DWORD)0xff);
										m_Error.Set();
										break;
									}
								}
							}
							else
							{
								makePacket(eSetChannel2, (DWORD)0xff);
								m_Error.Set();
								break;
							}

							// 使用チューナのチャンネルロック状態確認
							for (auto pInstance : g_InstanceList)
							{
								if (pInstance == this)
									continue;
								if (m_pIBon == pInstance->m_pIBon)
								{
									if (pInstance->m_bChannelLock > bChannelLock)
										bLocked = TRUE;
									else if (pInstance->m_bChannelLock == 0xff)
									{
										// 対象チューナに対して優先度255のインスタンスが既にいる状態で、このインスタンスが
										// 要求している優先度も255の場合、このインスタンスの優先度を暫定的に254にする
										// (そうしないと、優先度255のインスタンスもチャンネル変更できなくなる為)
										bChannelLock = 0xfe;
										bLocked = TRUE;
										pHavePriv = pInstance;
									}
									if (bLocked)
										break;
								}
							}
							// このインスタンスの優先度が下げられた場合
							if (pHavePriv != NULL)
							{
								if (m_hTsRead)
								{
									// 排他権取得待ちリストにまだ自身が含まれていなければ追加
									BOOL bFind = FALSE;
									for (auto pPriv : m_pTsReaderArg->WaitExclusivePrivList)
									{
										if (pPriv == this)
										{
											bFind = TRUE;
											break;
										}
									}
									if (!bFind)
										m_pTsReaderArg->WaitExclusivePrivList.push_back(this);
#if _DEBUG && DETAILLOG2
									_RPT2(_CRT_WARN, "** exclusive tuner! ** : wait-exclusivepriv-list size[%zu] / added[%d]\n", m_pTsReaderArg->WaitExclusivePrivList.size(), bFind ? 0 : 1);
#endif
								}
								else
								{
									// このインスタンスの優先度が下げられたが、排他権を持っているインスタンスへの配信が
									// 開始されていない場合は、そのインスタンスから排他権を奪う
									// こうする事が挙動として望ましいのかどうかは微妙だが、そもそもここに来るのは、
									// 当該インスタンスでのSetChannel()の失敗後、何もせずに接続だけ続けている状態であり、
									// 可能性としてはゼロではないものの、かなりのレアケースに限られるはず
									pHavePriv->m_bChannelLock = 0;
									bChannelLock = 0xff;
								}
							}
						}

#if _DEBUG && DETAILLOG2
						_RPT2(_CRT_WARN, "eSetChannel2 : bShared[%d] / bLocked[%d]\n", bShared, bLocked);
						_RPT3(_CRT_WARN, "             : dwReqSpace[%d] / dwReqChannel[%d] / m_bChannelLock[%d]\n", dwReqSpace, dwReqChannel, bChannelLock);
#endif

						// a carrier of a bonded stream never retunes a tuner somebody else is receiving
						if (m_bInternal && !bLocked)
						{
							for (auto pInstance : g_InstanceList)
								if (pInstance != this && pInstance->m_pIBon == m_pIBon && pInstance->m_dwChannel != 0x7fffffff)
									bLocked = TRUE;
						}
						if (bLocked)
						{
							// ロックされてる時は単純にロックされてる事を通知
							// この場合クライアントアプリへのSetChannel()の戻り値は成功になる
							// (おそらく致命的な問題にはならない)
							makePacket(eSetChannel2, (DWORD)0x01);
						}
						else
						{
							// このチューナの配信スレッドが既にあれば相乗りする(2本作るとTSを取り合う)
							if (m_hTsRead == NULL && m_pIBon != NULL)
							{
								for (auto pInstance : g_InstanceList)
								{
									if (pInstance != this && pInstance->m_pIBon == m_pIBon && pInstance->m_hTsRead != NULL)
									{
										m_hTsRead = pInstance->m_hTsRead;
										m_pTsReaderArg = pInstance->m_pTsReaderArg;
										EnterTsLock(m_pTsReaderArg->TsLock);
										m_pTsReaderArg->TsReceiversList.push_back(this);
										m_pTsReaderArg->TsLock.Leave();
										break;
									}
								}
							}
							if (m_hTsRead)
								EnterTsLock(m_pTsReaderArg->TsLock);
							bSuccess = SetChannel(dwReqSpace, dwReqChannel);
							if (m_hTsRead)
							{
								// 一旦ロックを外すとチャンネル変更前のデータが送信されない事を保証できなくなる為、
								// チャンネル変更前のデータの破棄とCNRの更新指示はここで行う
								if (bSuccess)
								{
									// 同一チャンネルを使用中のチューナが見つからなかった場合は、このリクエストで
									// インスタンスの切り替えが発生していたとしても、この時点ではどうせチャンネルが
									// 変更されているので、未送信バッファを破棄しても別に問題にはならないハズ
									m_pTsReaderArg->pos = 0;
									m_pTsReaderArg->ChannelChanged = TRUE;
								}
								m_pTsReaderArg->TsLock.Leave();
							}
							if (bSuccess)
							{
								bSetChannel = TRUE;
							ok:
								m_dwSpace = dwReqSpace;
								m_dwChannel = dwReqChannel;
								m_channelName = EnumChannelName(dwReqSpace, dwReqChannel);
								m_bChannelLock = bChannelLock;
								makePacket(eSetChannel2, (DWORD)0x00);
								if (m_hTsRead == NULL)
								{
									m_pTsReaderArg = new stTsReaderArg();
									m_pTsReaderArg->TsReceiversList.push_back(this);
									m_pTsReaderArg->pIBon = m_pIBon;
									const BOOL bDesiredUseB25 = static_cast<BOOL>(pPh->m_pPacket->head.m_bReserved1 & eDesireToUseB25) && !IsBondModule(m_hModule);	// TLV
									if (bDesiredUseB25 && g_b25_enable)
									{
#ifdef USE_B25_DECODER_DLL
										m_pTsReaderArg->b25.load();	// 失敗時はIsB25Enabled()がFALSEになる
#else
										m_pTsReaderArg->b25.init();
#endif // USE_B25_DECODER_DLL
									}
									m_pTsReaderArg->bB25Enable = bDesiredUseB25 && g_b25_enable;
#ifdef USE_B61_DECODER_DLL
									{
										const BOOL bDesiredUseB61 = static_cast<BOOL>(pPh->m_pPacket->head.m_bReserved1 & eDesireToUseB61);
										if (bDesiredUseB61 && g_b61_enable)
											m_pTsReaderArg->b61.load();
										m_pTsReaderArg->bB61Enable = bDesiredUseB61 && g_b61_enable;
									}
#endif // USE_B61_DECODER_DLL
									m_hTsRead = ::CreateThread(NULL, 0, cProxyServerEx::TsReader, m_pTsReaderArg, 0, NULL);
									if (m_hTsRead == NULL)
									{
										delete m_pTsReaderArg;
										m_pTsReaderArg = NULL;
										m_Error.Set();
									}
									else
										::SetThreadPriority(m_hTsRead, g_ThreadPriorityTsReader);
								}
								if (bSetChannel)
								{
									// SetChannel()が行われた場合は、同一BonDriverインスタンスを使用しているインスタンスの保持チャンネルを変更
									for (auto pInstance : g_InstanceList)
									{
										if (pInstance == this)
											continue;
										if (m_pIBon == pInstance->m_pIBon)
										{
											pInstance->m_dwSpace = dwReqSpace;
											pInstance->m_dwChannel = dwReqChannel;
											pInstance->m_channelName = m_channelName;
											// 対象インスタンスがまだ一度もSetChannel()を行っていなかった場合
											if (m_hTsRead != NULL && pInstance->m_hTsRead == NULL)
											{
												// 強制的に配信開始
												pInstance->m_bTunerOpen = TRUE;
												pInstance->m_hTsRead = m_hTsRead;
												pInstance->m_pTsReaderArg = m_pTsReaderArg;
												if (m_hTsRead)
												{
													EnterTsLock(m_pTsReaderArg->TsLock);
													m_pTsReaderArg->TsReceiversList.push_back(pInstance);
													m_pTsReaderArg->TsLock.Leave();
												}
											}
										}
									}
								}
							}
							else
							{
								if (m_pRouteTable)
									RouteLog("SetChannel failed: %s space %u channel %u", m_strBonDriver ? m_strBonDriver : "-", dwReqSpace, dwReqChannel);
								makePacket(eSetChannel2, (DWORD)0xff);
							}
						}
					}
#ifdef HAVE_UI
					::InvalidateRect(g_hWnd, NULL, TRUE);
#endif
				}
				break;
			}

			case eGetTotalDeviceNum:
				makePacket(eGetTotalDeviceNum, GetTotalDeviceNum());
				break;

			case eGetActiveDeviceNum:
				makePacket(eGetActiveDeviceNum, GetActiveDeviceNum());
				break;

			case eSetLnbPower:
			{
				if (pPh->GetBodyLength() != sizeof(BYTE))
					makePacket(eSetLnbPower, FALSE);
				else
					makePacket(eSetLnbPower, SetLnbPower((BOOL)(pPh->m_pPacket->payload[0])));
				break;
			}

			case eGetClientInfo:
			{
				union {
					SOCKADDR_STORAGE ss;
					SOCKADDR_IN si4;
					SOCKADDR_IN6 si6;
				};
				char addr[INET6_ADDRSTRLEN], buf[2048], info[4096], *p, *exinfo;
				int port, len, num = 0;
				size_t left, size;
				p = info;
				p[0] = '\0';
				left = size = sizeof(info);
				exinfo = NULL;
				for (auto pInstance : g_InstanceList)
				{
					len = sizeof(ss);
					#ifdef __linux__
					if (::getpeername(pInstance->m_s, (SOCKADDR *)&ss, (socklen_t *)&len) == 0)
#else
					if (::getpeername(pInstance->m_s, (SOCKADDR *)&ss, &len) == 0)
#endif
					{
						if (ss.ss_family == AF_INET)
						{
							// IPv4
							::inet_ntop(AF_INET, &(si4.sin_addr), addr, sizeof(addr));
							port = ::ntohs(si4.sin_port);
						}
						else
						{
							// IPv6
							::inet_ntop(AF_INET6, &(si6.sin6_addr), addr, sizeof(addr));
							port = ::ntohs(si6.sin6_port);
						}
					}
					else
					{
						::lstrcpyA(addr, "unknown host...");
						port = 0;
					}
					{
						float fSig = 0, fMbps = 0;
						DWORD dwDrop = pInstance->dwSendDrop, dwDiscard = 0;
						if (pInstance->m_pTsReaderArg) {
							fSig = pInstance->m_pTsReaderArg->fLastSignalLevel;
							fMbps = pInstance->m_pTsReaderArg->fRxMbps;
							dwDiscard = pInstance->m_pTsReaderArg->dwDiscardCount;
						}
						char sigBuf[32], mbpsBuf[32];
						::_snprintf(sigBuf, sizeof(sigBuf), "%.1f dB", fSig);
						::_snprintf(mbpsBuf, sizeof(mbpsBuf), "%.2f Mbps", fMbps);
						len = ::wsprintfA(buf, "%02d: [%s]:[%d]\r\n     [%s][%s] / space[%u] ch[%u] / Lock[%d] / Signal[%s] / Rx[%s] / SendDrop[%u] / Discard[%u]\n", num, addr, port, pInstance->m_pDriversMapKey ? pInstance->m_pDriversMapKey : "-", pInstance->m_strBonDriver ? pInstance->m_strBonDriver : "-", pInstance->m_dwSpace, pInstance->m_dwChannel, pInstance->m_bChannelLock, sigBuf, mbpsBuf, dwDrop, dwDiscard);
					}
					if ((size_t)len >= left)
					{
						left += size;
						size *= 2;
						if (exinfo != NULL)
						{
							char *bp = exinfo;
							exinfo = new char[size];
							::lstrcpyA(exinfo, bp);
							delete[] bp;
						}
						else
						{
							exinfo = new char[size];
							::lstrcpyA(exinfo, info);
						}
						p = exinfo + ::lstrlenA(exinfo);
					}
					::lstrcpyA(p, buf);
					p += len;
					left -= len;
					num++;
				}
				if (exinfo != NULL)
				{
					size = (p - exinfo) + 1;
					p = exinfo;
				}
				else
				{
					size = (p - info) + 1;
					p = info;
				}
				cPacketHolder *ph = new cPacketHolder(eGetClientInfo, size);
				::memcpy(ph->m_pPacket->payload, p, size);
				m_fifoSend.Push(ph);
				if (exinfo != NULL)
					delete[] exinfo;
				break;
			}

			default:
				break;
			}
			// 選局でチューナを移った場合、元の枠が使用中のまま残らないようにする
			if (pPh->GetCommand() == eSetChannel2)
			{
				LOCK(g_Lock);
				FreeUnusedDrivers(m_pGroupLock);
			}
			delete pPh;
			break;
		}

		case WAIT_OBJECT_0 + 2:
			// 終了要求
			// fall-through
		default:
			// 何かのエラー
			m_Error.Set();
			goto end;
		}
	}
end:
	if (!m_bInternal)
	{
		::WaitForMultipleObjects(2, hThread, TRUE, INFINITE);
		::CloseHandle(hThread[0]);
		::CloseHandle(hThread[1]);
	}
	return 0;
}

int cProxyServerEx::ReceiverHelper(char *pDst, DWORD left)
{
	int len, ret;
	fd_set rd;
	timeval tv;

	tv.tv_sec = 1;
	tv.tv_usec = 0;
	while (left > 0)
	{
#ifndef _WIN32
		tv.tv_sec = 1;
		tv.tv_usec = 0;
#endif
		if (m_Error.IsSet())
			return -1;

		FD_ZERO(&rd);
		FD_SET(m_s, &rd);
		if ((len = ::select((int)(m_s + 1), &rd, NULL, NULL, &tv)) == SOCKET_ERROR)
		{
			ret = -2;
#if _DEBUG && DETAILLOG
			_RPT1(_CRT_WARN, "ReceiverHelper: select error %d\n", WSAGetLastError());
#endif
			goto err;
		}

		if (len == 0)
			continue;

		// MSDNのrecv()のソース例とか見る限り、"SOCKET_ERROR"が負の値なのは保証されてるっぽい
		len = ::recv(m_s, pDst, (int)left, 0);
		if (len == SOCKET_ERROR || len == 0)
		{
			ret = -3;
#if _DEBUG && DETAILLOG
			_RPT2(_CRT_WARN, "ReceiverHelper: recv error %d, len %d\n", WSAGetLastError(), len);
#endif
			goto err;
		}
		if (len < 0) len = 0; // 安全策
		left -= len;
		pDst += len;
	}
	return 0;
err:
	m_Error.Set();
	::shutdown(m_s, SD_BOTH); // 即切断
	return ret;
}

DWORD WINAPI cProxyServerEx::Receiver(LPVOID pv)
{
	cProxyServerEx *pProxy = static_cast<cProxyServerEx *>(pv);
	char *p;
	DWORD left, ret;
	cPacketHolder *pPh = NULL;

	for (;;)
	{
		try
		{
			pPh = new cPacketHolder(16);
		}
		catch (...)
		{
			ret = 205;
			goto end;
		}
		left = sizeof(stPacketHead);
		p = (char *)&(pPh->m_pPacket->head);
		if (pProxy->ReceiverHelper(p, left) != 0)
		{
			ret = 201;
			goto end;
		}

		if (!pPh->IsValid() || pPh->GetBodyLength() > 1024) // 追加上限チェック
		{
			pProxy->m_Error.Set();
#if _DEBUG && DETAILLOG
			_RPT1(_CRT_WARN, "Receiver: Invalid packet\n");
#endif
			ret = 202;
			goto end;
		}

		left = pPh->GetBodyLength();
		if (left == 0)
		{
			pProxy->m_fifoRecv.Push(pPh);
			continue;
		}

		if (left > 16)
		{
			if (left > 512)
			{
				pProxy->m_Error.Set();
				ret = 203;
				goto end;
			}
			try
			{
				cPacketHolder *pTmp = new cPacketHolder(left);
				pTmp->m_pPacket->head = pPh->m_pPacket->head;
				delete pPh;
				pPh = pTmp;
			}
			catch (...)
			{
				ret = 206;
				goto end;
			}
		}

		p = (char *)(pPh->m_pPacket->payload);
		if (pProxy->ReceiverHelper(p, left) != 0)
		{
			ret = 204;
			goto end;
		}

		pProxy->m_fifoRecv.Push(pPh);
	}
end:
	if (pPh) delete pPh;
	return ret;
}

void cProxyServerEx::makePacket(enumCommand eCmd, BOOL b)
{
	cPacketHolder *p = new cPacketHolder(eCmd, sizeof(BYTE));
	p->m_pPacket->payload[0] = (BYTE)b;
	m_fifoSend.Push(p);
}

void cProxyServerEx::makePacket(enumCommand eCmd, DWORD dw)
{
	cPacketHolder *p = new cPacketHolder(eCmd, sizeof(DWORD));
	DWORD *pos = (DWORD *)(p->m_pPacket->payload);
	*pos = ::htonl(dw);
	m_fifoSend.Push(p);
}

void cProxyServerEx::makePacket(enumCommand eCmd, LPCTSTR str)
{
	register size_t size = (::_tcslen(str) + 1) * sizeof(TCHAR);
	cPacketHolder *p = new cPacketHolder(eCmd, size);
	::memcpy(p->m_pPacket->payload, str, size);
	m_fifoSend.Push(p);
}

void cProxyServerEx::makePacket(enumCommand eCmd, BYTE *pSrc, DWORD dwSize, float fSignalLevel)
{
	register size_t size = (sizeof(DWORD) * 2) + dwSize;
	cPacketHolder *p = new cPacketHolder(eCmd, size);
	union {
		DWORD dw;
		float f;
	} u;
	u.f = fSignalLevel;
	DWORD *pos = (DWORD *)(p->m_pPacket->payload);
	*pos++ = ::htonl(dwSize);
	*pos++ = ::htonl(u.dw);
	if (dwSize > 0)
		::memcpy(pos, pSrc, dwSize);
	m_fifoSend.Push(p);
}

DWORD WINAPI cProxyServerEx::Sender(LPVOID pv)
{
	cProxyServerEx *pProxy = static_cast<cProxyServerEx *>(pv);
	DWORD ret;
	HANDLE h[2] = { pProxy->m_Error, pProxy->m_fifoSend.GetEventHandle() };
	for (;;)
	{
		DWORD dwRet = ::WaitForMultipleObjects(2, h, FALSE, INFINITE);
		switch (dwRet)
		{
		case WAIT_OBJECT_0:
			ret = 101;
			goto end;

		case WAIT_OBJECT_0 + 1:
		{
			cPacketHolder *pPh;
			pProxy->m_fifoSend.Pop(&pPh);
			int left = (int)pPh->m_Size;
			char *p = (char *)(pPh->m_pPacket);
			while (left > 0)
			{
				int len = ::send(pProxy->m_s, p, left, BDP_SEND_FLAGS);
				if (len <= 0)
				{
					pProxy->dwSendDrop++;
					pProxy->m_Error.Set();
					break;
				}
				left -= len;
				p += len;
			}
			delete pPh;
			break;
		}

		default:
			// 何かのエラー
			pProxy->m_Error.Set();
			ret = 102;
			goto end;
		}
	}
end:
	return ret;
}

DWORD WINAPI cProxyServerEx::TsReader(LPVOID pv)
{
	stTsReaderArg *pArg = static_cast<stTsReaderArg *>(pv);
	IBonDriver *pIBon = pArg->pIBon;
	std::atomic<BOOL> &StopTsRead = pArg->StopTsRead;
	std::atomic<BOOL> &ChannelChanged = pArg->ChannelChanged;
	DWORD &pos = pArg->pos;
	std::list<cProxyServerEx *> &TsReceiversList = pArg->TsReceiversList;
	cCriticalSection &TsLock = pArg->TsLock;
	DWORD dwSize, dwRemain, now, before = 0;
	float fSignalLevel = 0;
	DWORD ret = 300;
	const DWORD TsPacketBufSize = g_TsPacketBufSize;
	BYTE *pBuf, *pTsBuf;
	try
	{
		pTsBuf = new BYTE[TsPacketBufSize];
	}
	catch (...)
	{
		return 301;
	}
#if _DEBUG && DETAILLOG
	DWORD Counter = 0;
#endif

	// 内部でCOMを使用しているBonDriverに対する対策
	HRESULT hr = ::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE | COINIT_SPEED_OVER_MEMORY);
	// TS読み込みループ
	while (!StopTsRead)
	{
		dwSize = dwRemain = 0;
		{
			LOCK(TsLock);
			if ((((now = ::GetTickCount()) - before) >= 1000) || ChannelChanged)
			{
				try
				{
					if (pArg->IsB25Enabled() && ChannelChanged) {
						pArg->b25.reset();
					}
#ifdef USE_B61_DECODER_DLL
					if (pArg->IsB61Enabled() && ChannelChanged) {
						pArg->b61.reset();
					}
#endif // USE_B61_DECODER_DLL
					// 0xC0000005対策でNULLチェックを追加
					if (pIBon != nullptr){
						fSignalLevel = pIBon->GetSignalLevel();
					} else {
						fSignalLevel = 0;
					}
				}
				catch (...)
				{
					fSignalLevel = 0;
				}
				pArg->fLastSignalLevel = fSignalLevel;
				// 1 秒窓の受信レートを Mbps に換算してから窓をリセット
				{
					DWORD elapsed = now - before;
					DWORD rxBytes = pArg->dwRxBytesWindow.exchange(0);
					pArg->fRxMbps = (elapsed > 0)
						? (float)((double)rxBytes * 8.0 * 1000.0 / elapsed / 1000000.0)
						: 0.0f;
				}
				before = now;
				ChannelChanged = FALSE;
			}
			try
			{
				if (!pIBon->GetTsStream(&pBuf, &dwSize, &dwRemain) || (dwSize == 0))
					goto next_locked;
				pArg->dwRxBytesWindow += dwSize;
				BYTE *pInput = pBuf;
				DWORD inputLeft = dwSize;
				while (inputLeft != 0)
				{
					const DWORD inputSize = (inputLeft < TsPacketBufSize) ? inputLeft : TsPacketBufSize;
					pBuf = pInput;
					dwSize = inputSize;
					pInput += inputSize;
					inputLeft -= inputSize;
					if (pArg->IsB25Enabled())
					{
						pArg->b25.decode(pBuf, dwSize, &pBuf, &dwSize);
						if (dwSize == 0) {
							pArg->dwDiscardCount++;
							continue;
						}
					}
#ifdef USE_B61_DECODER_DLL
					if (pArg->IsB61Enabled())
					{
						pArg->b61.decode(pBuf, dwSize, &pBuf, &dwSize);
						if (dwSize == 0) {
							pArg->dwDiscardCount++;
							continue;
						}
					}
#endif // USE_B61_DECODER_DLL
					if (dwSize <= (TsPacketBufSize - pos)) // <= に変更（==で境界）
					{
						::memcpy(&pTsBuf[pos], pBuf, dwSize);
						pos += dwSize;
						if (dwRemain == 0 && inputLeft == 0)
						{
							std::vector<cProxyServerEx *> receivers(TsReceiversList.begin(), TsReceiversList.end()); // コピーして安全イテレーション
							for (auto receiver : receivers)
								if (receiver) receiver->makePacket(eGetTsStream, pTsBuf, pos, fSignalLevel);
#if _DEBUG && DETAILLOG
							_RPT3(_CRT_WARN, "makePacket0() : %u : size[%x] / dwRemain[%d]\n", Counter++, pos, dwRemain);
#endif
							pos = 0;
						}
					}
					else
					{
						DWORD left, dwLen = TsPacketBufSize - pos;
						::memcpy(&pTsBuf[pos], pBuf, dwLen);
						std::vector<cProxyServerEx *> receivers(TsReceiversList.begin(), TsReceiversList.end());
						for (auto receiver : receivers)
							if (receiver) receiver->makePacket(eGetTsStream, pTsBuf, TsPacketBufSize, fSignalLevel);
#if _DEBUG && DETAILLOG
						_RPT3(_CRT_WARN, "makePacket1() : %u : size[%x] / dwRemain[%d]\n", Counter++, TsPacketBufSize, dwRemain);
#endif
						left = dwSize - dwLen;
						pBuf += dwLen;
						while (left >= TsPacketBufSize)
						{
							receivers = std::vector<cProxyServerEx *>(TsReceiversList.begin(), TsReceiversList.end()); // 再コピー
							for (auto receiver : receivers)
								if (receiver) receiver->makePacket(eGetTsStream, pBuf, TsPacketBufSize, fSignalLevel);
#if _DEBUG && DETAILLOG
							_RPT2(_CRT_WARN, "makePacket2() : %u : size[%x]\n", Counter++, TsPacketBufSize);
#endif
							left -= TsPacketBufSize;
							pBuf += TsPacketBufSize;
						}
						if (left != 0)
						{
							if (dwRemain == 0 && inputLeft == 0)
							{
								receivers = std::vector<cProxyServerEx *>(TsReceiversList.begin(), TsReceiversList.end());
								for (auto receiver : receivers)
									if (receiver) receiver->makePacket(eGetTsStream, pBuf, left, fSignalLevel);
#if _DEBUG && DETAILLOG
								_RPT3(_CRT_WARN, "makePacket3() : %u : size[%x] / dwRemain[%d]\n", Counter++, left, dwRemain);
#endif
								left = 0;
							}
							else
								::memcpy(pTsBuf, pBuf, left);
						}
						pos = left;
					}
				}
				if (dwRemain == 0 && pos != 0)
				{
					std::vector<cProxyServerEx *> receivers(TsReceiversList.begin(), TsReceiversList.end());
					for (auto receiver : receivers)
						if (receiver) receiver->makePacket(eGetTsStream, pTsBuf, pos, fSignalLevel);
					pos = 0;
				}
			}
			catch (...)
			{
#if _DEBUG && DETAILLOG
				_RPT0(_CRT_WARN, "TsReader: Exception in GetTsStream\n");
#endif
			}
		}
	next_locked:
		if (dwRemain == 0)
			::Sleep(WAIT_TIME);
	}
	if (SUCCEEDED(hr))
		::CoUninitialize();
	delete[] pTsBuf;
	return ret;
}

// The caller is the only user of the reader. The members are cleared first, because
// others read them under g_Lock, which is released while waiting.
void cProxyServerEx::StopTsReaderThread()
{
	stTsReaderArg *pArg = m_pTsReaderArg;
	HANDLE hThread = m_hTsRead;
	m_pTsReaderArg = NULL;
	m_hTsRead = NULL;
	pArg->StopTsRead = TRUE;
	cUnlockGlobal unlocked;
	::WaitForSingleObject(hThread, INFINITE);
	::CloseHandle(hThread);
	delete pArg;
}

void cProxyServerEx::StopTsReceive()
{
	// このメソッドは必ず、
	// 1. グローバルなインスタンスロック中
	// 2. かつ、TS受信中(m_hTsRead != NULL)
	// の2つを満たす状態で呼び出す事
	BOOL bStopReader = FALSE;
	{
		cUnlockGlobal unlocked;
		LOCK(m_pTsReaderArg->TsLock);
		std::list<cProxyServerEx *>::iterator it = m_pTsReaderArg->TsReceiversList.begin();
		while (it != m_pTsReaderArg->TsReceiversList.end())
		{
			if (*it == this)
			{
				m_pTsReaderArg->TsReceiversList.erase(it);
				break;
			}
			++it;
		}

		// このインスタンスはチャンネル排他権を持っているか？
		if (m_bChannelLock == 0xff)
		{
			// 持っていた場合は、排他権取得待ちのインスタンスは存在しているか？
			if (!m_pTsReaderArg->WaitExclusivePrivList.empty())
			{
				// 存在する場合は、リスト先頭のインスタンスに排他権を引き継ぎ、リストから削除
				cProxyServerEx *p = m_pTsReaderArg->WaitExclusivePrivList.front();
				m_pTsReaderArg->WaitExclusivePrivList.pop_front();
				p->m_bChannelLock = 0xff;
			}
		}
		else
		{
			// 持っていない場合は、排他権取得待ちリストに自身が含まれているかもしれないので削除
			m_pTsReaderArg->WaitExclusivePrivList.remove(this);
		}
		// 自分が最後の受信者だった場合は、TS配信スレッドも停止
		if (m_pTsReaderArg->TsReceiversList.empty())
		{
			m_pTsReaderArg->StopTsRead = TRUE;
			bStopReader = TRUE;
		}
	}
	// TsReaderはTsLockを取るので、ロックを解放してから終了を待つ
	if (bStopReader)
	{
		StopTsReaderThread();
	}
}

BOOL cProxyServerEx::SelectBonDriver(LPCSTR p, BYTE bChannelLock)
{
	char *pKey = NULL;
	std::vector<stDriver> *pvstDriver = NULL;
	for (auto &&pair : DriversMap)
	{
		if (::strcmp(p, pair.first) == 0)
		{
			pKey = pair.first;
			pvstDriver = &(pair.second);
			break;
		}
	}
	if (pvstDriver == NULL)
	{
		m_hModule = NULL;
		return FALSE;
	}

	// 現在時刻を取得しておく
	SYSTEMTIME stNow;
	FILETIME ftNow;
	::GetLocalTime(&stNow);
	::SystemTimeToFileTime(&stNow, &ftNow);

	// まず使われてないのを探す
	std::vector<stDriver> &vstDriver = *pvstDriver;
	int i;
	std::sort(vstDriver.begin(), vstDriver.end(),
		[] (const stDriver& a, const stDriver& b)
		{
			// 1) 使用中優先（TRUE が先頭）
			if (a.bUsed != b.bUsed)
				return a.bUsed == TRUE;

			// 2) ロード回数が少ない順
			if (a.loadCount != b.loadCount)
				return a.loadCount < b.loadCount;

			// 3) 最後の試行からの経過時間が長い順（= 降順）
			const DWORD now = ::GetTickCount();

			// dwLastAttempt == 0 は「未試行」と想定し、経過時間を最大扱いに
			const DWORD ea = (a.dwLastAttempt != 0) ? (now - a.dwLastAttempt)
													: (std::numeric_limits<DWORD>::max)();
			const DWORD eb = (b.dwLastAttempt != 0) ? (now - b.dwLastAttempt)
													: (std::numeric_limits<DWORD>::max)();
			if (ea != eb)
				return ea > eb; // 経過時間が長い方を前に

			// 最終タイブレーク：最後にロード/使用開始された時刻が古い方を前に
			return (::CompareFileTime(&a.ftLoad, &b.ftLoad) < 0);
		});

#if _DEBUG && DETAILLOG2
		for (size_t i = 0; i < vstDriver.size(); i++)
		{
			_RPT2(_CRT_WARN, "** SelectBonDriver ** : vstDriver[%zd] : strBonDriver[%s]\n", 
				i, vstDriver[i].strBonDriver);
			_RPT4(_CRT_WARN, "bUsed[%d], bonNumber[%d], dwLastAttempt[%lu], bFailed[%d]\n", 
				vstDriver[i].bUsed, vstDriver[i].bonNumber, vstDriver[i].dwLastAttempt, vstDriver[i].bFailed);
			_RPT2(_CRT_WARN, "nRetryCount[%d], loadCount[%d]\n", 
				vstDriver[i].nRetryCount, vstDriver[i].loadCount);
		}
		
#endif

	// 使用順序が0(昇順)なら先頭から、1(降順)なら末尾から探索
	if (m_iDriverUseOrder == 0)
		i = 0;
	else
		i = (int)(vstDriver.size() - 1);
	for (;;)
	{
		if (vstDriver[i].bUsed)
			goto next;
		HMODULE hModule;
		if (vstDriver[i].hModule != NULL)
			hModule = vstDriver[i].hModule;
		else
		{
			// 未使用のBonDriverが存在している場合、DLLのロードを実行
			hModule = ::LoadLibraryA(vstDriver[i].strBonDriver);
			if (hModule == NULL)
			{
				// ロードに失敗
				vstDriver[i].bFailed = TRUE;
				vstDriver[i].dwLastAttempt = GetTickCount();
				vstDriver[i].nRetryCount++;
#if _DEBUG && DETAILLOG
				_RPT2(_CRT_WARN, "Failed to load BonDriver: %s (attempt %d)\n", vstDriver[i].strBonDriver, vstDriver[i].nRetryCount);
#endif
				goto next;
			}
			vstDriver[i].hModule = hModule;
			vstDriver[i].loadCount++;
		}
		m_hModule = hModule;
		vstDriver[i].bUsed = TRUE; // 使用中に設定
		vstDriver[i].ftLoad = ftNow; // ロード(もしくは使用開始)時刻を記録
		m_pDriversMapKey = pKey; // BonDriver群のキーを記録
		m_iDriverNo = vstDriver[i].bonNumber; // 使用中のBonDriverの相対番号を記録(0,1,...)
		m_strBonDriver = vstDriver[i].strBonDriver; // 使用中のBonDriverのパスを記録

		// 各種項目再初期化の前に、現在TSストリーム配信中ならその配信対象リストから自身を削除
		if (m_hTsRead)
			StopTsReceive();

		// eSetChannel2からも呼ばれるので、各種項目再初期化
		m_pIBon = m_pIBon2 = m_pIBon3 = NULL;
		m_bTunerOpen = FALSE;
		m_hTsRead = NULL;
		m_pTsReaderArg = NULL;
		return TRUE;
	next:
		if (m_iDriverUseOrder == 0)
		{
			if (i >= (int)(vstDriver.size() - 1))
				break;
			i++;
		}
		else
		{
			if (i <= 0)
				break;
			i--;
		}
	}

	// 全部使われてたら(あるいはLoadLibrary()出来なければ)、あるインスタンスを使用している
	// クライアント群のチャンネル優先度の最大値が最も低いインスタンスを選択する
	// 同値の物が複数あった場合はBonDriverのロード時刻(もしくは使用要求時刻)が古い物を優先
	// std::sort(vstDriver.begin(), vstDriver.end(),
	// [] (const stDriver& a, const stDriver& b)
	// {
	// 	// 元の並び順位戻す
	// 	return a.bonNumber < b.bonNumber;
	// });

	cProxyServerEx *pCandidate = NULL;
	std::vector<cProxyServerEx *> vpCandidate;
	for (auto pInstance1 : g_InstanceList)
	{
		if (pInstance1 == this)
			continue;
		if (pKey == pInstance1->m_pDriversMapKey)	// この段階では文字列比較である必要は無い
		{
			// 候補リストに既に入れているなら以後のチェックは不要
			for (i = 0; i < (int)vpCandidate.size(); i++)
			{
				if (vpCandidate[i]->m_hModule == pInstance1->m_hModule)
					break;
			}
			if (i != (int)vpCandidate.size())
				continue;
			// 暫定候補
			pCandidate = pInstance1;
			// この暫定候補が使用しているインスタンスはロックされているか？
			BOOL bLocked = FALSE;
			for (auto pInstance2 : g_InstanceList)
			{
				if (pInstance2 == this)
					continue;
				if (pCandidate->m_hModule == pInstance2->m_hModule)
				{
					if ((pInstance2->m_bChannelLock > bChannelLock) || (pInstance2->m_bChannelLock == 0xff))	// ロックされてた
					{
						bLocked = TRUE;
						break;
					}
				}
			}
			if (!bLocked)	// ロックされていなければ候補リストに追加
				vpCandidate.push_back(pCandidate);
		}
	}

#if _DEBUG && DETAILLOG2
	_RPT1(_CRT_WARN, "** SelectBonDriver ** : vpCandidate.size[%zd]\n", vpCandidate.size());
#endif

	// 候補リストが空でなければ(==ロックされていないインスタンスがあったなら)
	if (vpCandidate.size() != 0)
	{
		pCandidate = vpCandidate[0];
		// 候補に選択の余地はあるか？
		if (vpCandidate.size() > 1)
		{
			// 接続クライアント群のチャンネル優先度の最大値が最も低いインスタンスを探す
			// なお若干ややこしいが、自身が排他権を持っており、かつ排他権取得待ちがいた場合も、
			// 元のインスタンスはこの時点での候補リストに含まれている
			BYTE bGroupMaxPriv, bMinPriv;
			std::vector<BYTE> vbGroupMaxPriv(vpCandidate.size());
			bMinPriv = 0xff;
			for (i = 0; i < (int)vpCandidate.size(); i++)
			{
				bGroupMaxPriv = 0;
				for (auto pInstance : g_InstanceList)
				{
					if (pInstance == this)
						continue;
					if (vpCandidate[i]->m_hModule == pInstance->m_hModule)
					{
						if (pInstance->m_bChannelLock > bGroupMaxPriv)
							bGroupMaxPriv = pInstance->m_bChannelLock;
					}
				}
				vbGroupMaxPriv[i] = bGroupMaxPriv;
				if (bMinPriv > bGroupMaxPriv)
					bMinPriv = bGroupMaxPriv;
			}
			std::vector<cProxyServerEx *> vpCandidate2;
			for (i = 0; i < (int)vpCandidate.size(); ++i)
			{
#if _DEBUG && DETAILLOG2
				_RPT2(_CRT_WARN, "                      : vbGroupMaxPriv[%d] : [%d]\n", i, vbGroupMaxPriv[i]);
#endif
				if (vbGroupMaxPriv[i] == bMinPriv)
					vpCandidate2.push_back(vpCandidate[i]);
			}
#if _DEBUG && DETAILLOG2
			_RPT1(_CRT_WARN, "                      : vpCandidate2.size[%zd]\n", vpCandidate2.size());
#endif
			// eSetChannel2からの呼び出しの場合
			if (m_pIBon)
			{
				for (i = 0; i < (int)vpCandidate2.size(); ++i)
				{
					// この時点での候補リストに現在のインスタンスが含まれていた場合は
					if (m_hModule == vpCandidate2[i]->m_hModule)
					{
						// 現在のインスタンスを継続使用
						// 「同値の物が複数あった場合はBonDriverのロード時刻(もしくは使用要求時刻)が古い物を優先」
						// が守られない事になる場合もあるが、効率優先
						vstDriver[m_iDriverNo].ftLoad = ftNow;
						return TRUE;
					}
				}
			}

			// vpCandidate2.size()が1以上なのは保証されている
			pCandidate = vpCandidate2[0];
			// インスタンス毎の最大優先度の最小値が複数インスタンスで同値であった場合
			if (vpCandidate2.size() > 1)
			{
				// BonDriverのロード時刻が一番古いのを探す
				FILETIME ft = vstDriver[vpCandidate2[0]->m_iDriverNo].ftLoad;
				for (i = 1; i < (int)vpCandidate2.size(); i++)
				{
					if (::CompareFileTime(&ft, &(vstDriver[vpCandidate2[i]->m_iDriverNo].ftLoad)) > 0)
					{
						ft = vstDriver[vpCandidate2[i]->m_iDriverNo].ftLoad;
						pCandidate = vpCandidate2[i];
					}
				}
			}
		}
		else
		{
			// eSetChannel2からの呼び出しの場合
			if (m_pIBon)
			{
				// 唯一の候補が現在のインスタンスと同じだった場合は
				if (m_hModule == pCandidate->m_hModule)
				{
					// 現在のインスタンスを継続使用
					vstDriver[m_iDriverNo].ftLoad = ftNow;
					return TRUE;
				}
			}
		}

		// eSetChannel2からの呼び出しの場合かつ現在TSストリーム配信中だったなら、
		// インスタンスが切り替わるので、現在の配信対象リストから自身を削除
		if (m_pIBon && m_hTsRead)
			StopTsReceive();
	}
	else
	{
		// eSetChannel2からの呼び出しの場合
		if (m_pIBon)
		{
			// ロックされていないインスタンスが無かったので現在のインスタンスを継続使用
			vstDriver[m_iDriverNo].ftLoad = ftNow;
			return TRUE;
		}
	}

	// NULLである事は無いハズだけど
	if (pCandidate != NULL)
	{
		m_hModule = pCandidate->m_hModule;
		m_pDriversMapKey = pCandidate->m_pDriversMapKey;
		m_iDriverNo = pCandidate->m_iDriverNo;
		m_pIBon = pCandidate->m_pIBon;	// pCandidate->m_pIBonがNULLの可能性はゼロではない
		m_pIBon2 = pCandidate->m_pIBon2;
		m_pIBon3 = pCandidate->m_pIBon3;
		m_bTunerOpen = pCandidate->m_bTunerOpen;
		m_hTsRead = pCandidate->m_hTsRead;
		m_pTsReaderArg = pCandidate->m_pTsReaderArg;
		m_dwSpace = pCandidate->m_dwSpace;
		m_dwChannel = pCandidate->m_dwChannel;
		m_channelName = pCandidate->m_channelName;
		// 使用するBonDriverのロード時刻(使用要求時刻)を現在時刻で更新
		vstDriver[m_iDriverNo].ftLoad = ftNow;
		m_strBonDriver = pCandidate->m_strBonDriver;
	}

	// 選択したインスタンスが既にTSストリーム配信中なら、その配信対象リストに自身を追加
	if (m_hTsRead)
	{
		EnterTsLock(m_pTsReaderArg->TsLock);
		m_pTsReaderArg->TsReceiversList.push_back(this);
		m_pTsReaderArg->TsLock.Leave();
	}

	return (m_hModule != NULL);
}

	IBonDriver *cProxyServerEx::CreateBonDriver()
	{
		if (IsBondModule(m_hModule))
		{
			m_pIBon = CreateBondDriver();
			m_pIBon2 = dynamic_cast<IBonDriver2 *>(m_pIBon);
			m_pIBon3 = dynamic_cast<IBonDriver3 *>(m_pIBon);
			return m_pIBon;
		}
		if (m_hModule)
		{
			IBonDriver *(*f)() = (IBonDriver *(*)())::GetProcAddress(m_hModule, "CreateBonDriver");
			if (f)
			{
				IBonDriver *created = nullptr;
				{
					const char *path = m_strBonDriver;
					cUnlockGlobal unlocked;
					created = createtimeout::Create(f, path);
				}
				m_pIBon = created;
				if (m_pIBon)
				{
					m_pIBon2 = dynamic_cast<IBonDriver2*>(m_pIBon);
					m_pIBon3 = dynamic_cast<IBonDriver3*>(m_pIBon);
					return m_pIBon;
				}
			}
			// CreateBonDriver failed, mark as failed for retry
			LOCK(g_Lock);
			std::vector<stDriver> &vstDriver = DriversMap.at(m_pDriversMapKey);
			auto drv = std::find_if(vstDriver.begin(), vstDriver.end(), [this](const stDriver &d) { return d.bonNumber == m_iDriverNo; });
			drv->bFailed = TRUE;
			drv->dwLastAttempt = GetTickCount();
			drv->nRetryCount++;
#if _DEBUG && DETAILLOG
			_RPT2(_CRT_WARN, "CreateBonDriver failed for %s (attempt %d)\n", drv->strBonDriver, drv->nRetryCount);
#endif
		}
		return NULL;
	}

const BOOL cProxyServerEx::OpenTuner(void)
{
	BOOL b = FALSE;
	IBonDriver *p = m_pIBon;
	cUnlockGlobal unlocked;
	if (p)
		b = p->OpenTuner();
	if (g_OpenTunerRetDelay != 0)
		::Sleep(g_OpenTunerRetDelay);
	return b;
}

void cProxyServerEx::CloseTuner(void)
{
	IBonDriver *p = m_pIBon;
	if (g_GroupLock)
		m_channelName = _T("");	// it points into the driver
	cUnlockGlobal unlocked;
	if (p)
		p->CloseTuner();
}

void cProxyServerEx::PurgeTsStream(void)
{
	IBonDriver *p = m_pIBon;
	cUnlockGlobal unlocked;
	if (p)
		p->PurgeTsStream();
}

// g_Lockを保持して呼ぶこと
// vstDriverはSelectBonDriver()で並べ替えられるので、添字ではなくbonNumberで照合する
void cProxyServerEx::FreeUnusedDrivers(const cCriticalSection *pGroupLock)
{
	for (auto &&pair : DriversMap)
	{
		if (g_GroupLock && GroupLockFor(pair.first) != pGroupLock)
			continue;
		for (auto &&drv : pair.second)
		{
			if (!drv.bUsed)
				continue;
			BOOL bFind = FALSE;
			for (auto pInstance : g_InstanceList)
			{
				if (pInstance->m_hModule != NULL && pInstance->m_pDriversMapKey == pair.first && pInstance->m_iDriverNo == drv.bonNumber)
				{
					bFind = TRUE;
					break;
				}
			}
			if (bFind)
				continue;
			drv.bUsed = FALSE;
			if (!g_DisableUnloadBonDriver && drv.hModule != NULL && !IsBondModule(drv.hModule))
			{
				::FreeLibrary(drv.hModule); // モジュールを解放
				drv.hModule = NULL;
			}
		}
	}
}

static void ReleaseBonDriver(IBonDriver *p)
{
#ifdef _WIN32
	if (g_SandBoxedRelease)
	{
		__try { p->Release(); }
		__except (EXCEPTION_EXECUTE_HANDLER){}
	}
	else
		p->Release();
#else
	(void)g_SandBoxedRelease;
	p->Release();
#endif
}

void cProxyServerEx::Release(void)
{
	IBonDriver *p = m_pIBon;
	if (!p)
		return;
	if (g_GroupLock)
	{
		// nobody may see the object while it is being released without g_Lock
		m_pIBon = m_pIBon2 = m_pIBon3 = NULL;
		m_channelName = _T("");
	}
	cUnlockGlobal unlocked;
	ReleaseBonDriver(p);
}

LPCTSTR cProxyServerEx::EnumTuningSpace(const DWORD dwSpace)
{
	LPCTSTR pStr = NULL;
	IBonDriver2 *p = m_pIBon2;
	cUnlockGlobal unlocked;
	if (p)
		pStr = p->EnumTuningSpace(dwSpace);
	return pStr;
}

LPCTSTR cProxyServerEx::EnumChannelName(const DWORD dwSpace, const DWORD dwChannel)
{
	LPCTSTR pStr = NULL;
	IBonDriver2 *p = m_pIBon2;
	cUnlockGlobal unlocked;
	if (p)
		pStr = p->EnumChannelName(dwSpace, dwChannel);
	return pStr;
}

const BOOL cProxyServerEx::SetChannel(const DWORD dwSpace, const DWORD dwChannel)
{
	BOOL b = FALSE;
	IBonDriver2 *p = m_pIBon2;
	cUnlockGlobal unlocked;
	if (p)
		b = p->SetChannel(dwSpace, dwChannel);
	return b;
}

const DWORD cProxyServerEx::GetTotalDeviceNum(void)
{
	DWORD d = 0;
	IBonDriver3 *p = m_pIBon3;
	cUnlockGlobal unlocked;
	if (p)
		d = p->GetTotalDeviceNum();
	return d;
}

const DWORD cProxyServerEx::GetActiveDeviceNum(void)
{
	DWORD d = 0;
	IBonDriver3 *p = m_pIBon3;
	cUnlockGlobal unlocked;
	if (p)
		d = p->GetActiveDeviceNum();
	return d;
}

const BOOL cProxyServerEx::SetLnbPower(const BOOL bEnable)
{
	BOOL b = FALSE;
	IBonDriver3 *p = m_pIBon3;
	cUnlockGlobal unlocked;
	if (p)
		b = p->SetLnbPower(bEnable);
	return b;
}

#include "RoutingServer.inl"
#include "BondServer.inl"
#include "GroupLock.inl"

#if defined(HAVE_UI) || defined(BUILD_AS_SERVICE)
struct HostInfo{
	char *host;
	char *port;
};
static DWORD WINAPI Listen(LPVOID pv)
{
	HostInfo *phi = static_cast<HostInfo *>(pv);
	char *host = phi->host;
	char *port = phi->port;
	delete phi;
#else
static int Listen(char *host, char *port)
{
#endif
	addrinfo hints, *results, *rp;
	SOCKET lsock[MAX_LISTEN], csock;
	int i, j, nhost, nsock, len;
	char *p, *hostbuf, *h[MAX_HOSTS];
	fd_set rd;
	timeval tv;

	hostbuf = new char[strlen(host) + 1];
	strcpy(hostbuf, host);
	nhost = 0;
	p = hostbuf;
	do
	{
		h[nhost++] = p;
		if ((p = strchr(p, ',')) != NULL)
		{
			char *q = p;
			while (q > h[nhost - 1] && (q[-1] == ' ' || q[-1] == '\t'))
				*--q = '\0';
			*p++ = '\0';
			while (*p == ' ' || *p == '\t')
				*p++ = '\0';
		}
		if (nhost >= MAX_HOSTS)
			break;
	} while ((p != NULL) && (*p != '\0'));

	// PORT can be a list: every address listens on every port
	std::vector<std::string> ports;
	for (const char *s = port; *s != '\0';)
	{
		const size_t n = strcspn(s, ",");
		std::string one(s, n);
		one.erase(0, one.find_first_not_of(" \t"));
		one.erase(one.find_last_not_of(" \t") + 1);
		if (!one.empty())
			ports.push_back(one);
		s += n + (s[n] == ',' ? 1 : 0);
	}
	const int nport = (int)ports.size();
	nsock = nhost * nport;
	if (nsock <= 0 || nsock > MAX_LISTEN)
	{
		delete[] hostbuf;
		return 1;
	}

	for (i = 0; i < nsock; i++)
	{
		const char *host1 = h[i / nport];
		const char *port1 = ports[i % nport].c_str();
		memset(&hints, 0, sizeof(hints));
		hints.ai_family = AF_UNSPEC;
		hints.ai_socktype = SOCK_STREAM;
		hints.ai_protocol = IPPROTO_TCP;
		hints.ai_flags = AI_PASSIVE | AI_NUMERICHOST;
		if (getaddrinfo(host1, port1, &hints, &results) != 0)
		{
			hints.ai_flags = AI_PASSIVE;
			if (getaddrinfo(host1, port1, &hints, &results) != 0)
			{
				for (j = 0; j < i; j++)
					closesocket(lsock[j]);
				delete[] hostbuf;
				return 1;
			}
		}

		for (rp = results; rp != NULL; rp = rp->ai_next)
		{
			lsock[i] = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
			if (lsock[i] == INVALID_SOCKET)
				continue;

			BOOL exclusive = TRUE;
			setsockopt(lsock[i], SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&exclusive, sizeof(exclusive));

			if (bind(lsock[i], rp->ai_addr, (int)(rp->ai_addrlen)) != SOCKET_ERROR)
				break;

			closesocket(lsock[i]);
		}
		freeaddrinfo(results);
		if (rp == NULL)
		{
			for (j = 0; j < i; j++)
				closesocket(lsock[j]);
			delete[] hostbuf;
			return 2;
		}

		if (listen(lsock[i], 4) == SOCKET_ERROR)
		{
			for (j = 0; j <= i; j++)
				closesocket(lsock[j]);
			delete[] hostbuf;
			return 3;
		}
	}
	delete[] hostbuf;

	tv.tv_sec = 1;
	tv.tv_usec = 0;
	while (!g_ShutdownEvent.IsSet())
	{
#ifndef _WIN32
		tv.tv_sec = 1;
		tv.tv_usec = 0;
#endif
		FD_ZERO(&rd);
		for (i = 0; i < nsock; i++)
			FD_SET(lsock[i], &rd);
		int maxfd = 0;
		for (int k = 0; k < nsock; k++) if ((int)lsock[k] > maxfd) maxfd = (int)lsock[k];
		if ((len = select(maxfd + 1, &rd, NULL, NULL, &tv)) == SOCKET_ERROR)
		{
			for (i = 0; i < nsock; i++)
				closesocket(lsock[i]);
			return 4;
		}
		if (len > 0)
		{
			for (i = 0; i < nsock; i++)
			{
				if (FD_ISSET(lsock[i], &rd))
				{
					len--;
#ifdef HAVE_UI
					// accept はロックの外で呼ぶ (戻らない場合に画面側を止めないため)
					g_AcceptLock.Enter();
					bool paused = g_AcceptPaused;
					g_AcceptLock.Leave();
					csock = paused ? INVALID_SOCKET : accept(lsock[i], NULL, NULL);
					if (csock != INVALID_SOCKET)
					{
						g_AcceptLock.Enter();
						paused = g_AcceptPaused;
						if (!paused)
							++g_ConnectionCount;
						g_AcceptLock.Leave();
						if (paused)
						{
							closesocket(csock);
							csock = INVALID_SOCKET;
						}
					}
					if (paused)
						Sleep(100);	// 更新の適用中は受け付けない
					if (csock != INVALID_SOCKET)
#else
					if ((csock = accept(lsock[i], NULL, NULL)) != INVALID_SOCKET)
#endif
					{
						cProxyServerEx *pProxy = new cProxyServerEx();
						pProxy->setSocket(csock);
						HANDLE hThread = CreateThread(NULL, 0, cProxyServerEx::Reception, pProxy, 0, NULL);
						if (hThread)
							CloseHandle(hThread);
						else
						{
#ifndef HAVE_UI
							closesocket(csock);
#endif
							delete pProxy;
#ifdef HAVE_UI
							ConnectionClosed();
#endif
						}
					}
				}
				if (len == 0)
					break;
			}
		}
	}

	for (i = 0; i < nsock; i++)
		closesocket(lsock[i]);
	return 0;
}

#ifndef BUILD_AS_SERVICE
#ifdef HAVE_UI
void NotifyIcon(int mode)
{
	NOTIFYICONDATA nid = {};
	nid.cbSize = sizeof(nid);
	nid.hWnd = g_hWnd;
	nid.uID = ID_TASKTRAY;
	if (mode == 0)
	{
		// ADD
		nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
		nid.uCallbackMessage = WM_TASKTRAY;
		nid.hIcon = LoadIcon(g_hInstance, wszIconName);
		StringCchPrintf(nid.szTip, _countof(nid.szTip), _T("%s 接続 %llu 台"), g_szAppName, static_cast<unsigned long long>(ConnectionCount()));
		// Explorerの準備ができていない間はERROR_TIMEOUT以外でも失敗するので、エラー内容に依らず再試行する
		for (int i = 0; i < 1000; i++)
		{
			if (Shell_NotifyIcon(NIM_ADD, &nid))
				break;	// 登録成功
			Sleep(500);	// ちょっと待ってから確認
			if (Shell_NotifyIcon(NIM_MODIFY, &nid))
				break;	// 登録成功してた
		}
	}
	else
	{
		// DEL
		nid.uFlags = 0;
		Shell_NotifyIcon(NIM_DELETE, &nid);
	}
}

// ini に問題があるときは通知を出す (詳細は <ini>.check.log)
static void NotifyIniIssues()
{
	if (g_IniIssues.empty())
		return;
	NOTIFYICONDATA nid = {};
	nid.cbSize = sizeof(nid);
	nid.hWnd = g_hWnd;
	nid.uID = ID_TASKTRAY;
	nid.uFlags = NIF_INFO;
	nid.dwInfoFlags = inicheck::hasError(g_IniIssues) ? NIIF_ERROR : NIIF_WARNING;
	StringCchPrintf(nid.szInfoTitle, _countof(nid.szInfoTitle), _T("ini の設定に問題があります (%d 件)"), static_cast<int>(g_IniIssues.size()));
	StringCchPrintf(nid.szInfo, _countof(nid.szInfo), _T("詳しくは %s.ini.check.log を見てください"), g_szAppName);
	Shell_NotifyIcon(NIM_MODIFY, &nid);
}

#include "AutoUpdate.h"
#include "MainView.h"
#include "TrayPopup.h"

#define WM_UPDATE_NOTIFY	(WM_APP + 0x51)
#define ID_UPDATE_CHECK		0x9101
#define ID_UPDATE_APPLY		0x9102
#define TIMER_TRAYTIP		0x7001

static void RefreshUpdateMenu()
{
	DeleteMenu(g_hMenu, ID_UPDATE_APPLY, MF_BYCOMMAND);
	const AutoUpdate::Status st = AutoUpdate::GetStatus();
	if (st.state == AutoUpdate::AVAILABLE)
	{
		TCHAR text[64];
		StringCchPrintf(text, _countof(text), _T("%ls に更新"), st.latest);
		InsertMenu(g_hMenu, ID_UPDATE_CHECK, MF_BYCOMMAND | MF_STRING, ID_UPDATE_APPLY, text);
	}
}

static void RefreshTrayTip()
{
	static size_t previous = static_cast<size_t>(-1);
	const size_t count = ConnectionCount();
	if (count == previous)
		return;
	NOTIFYICONDATA nid = {};
	nid.cbSize = sizeof(nid);
	nid.hWnd = g_hWnd;
	nid.uID = ID_TASKTRAY;
	nid.uFlags = NIF_TIP;
	StringCchPrintf(nid.szTip, _countof(nid.szTip), _T("%s 接続 %llu 台"), g_szAppName, static_cast<unsigned long long>(count));
	if (Shell_NotifyIcon(NIM_MODIFY, &nid))
		previous = count;
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT iMsg, WPARAM wParam, LPARAM lParam)
{
	static UINT s_iTaskbarRestart;

	switch (iMsg)
	{
	case WM_CREATE:
		s_iTaskbarRestart = RegisterWindowMessage(_T("TaskbarCreated"));
		MainView::Create(hWnd, ((LPCREATESTRUCT)lParam)->hInstance);
		SetTimer(hWnd, TIMER_TRAYTIP, 2000, NULL);
		return 0;

	case WM_DESTROY:
		MainView::Destroy(hWnd);
		PostQuitMessage(0);
		return 0;

	case WM_CLOSE:
		ModifyMenu(g_hMenu, 0, MF_BYPOSITION | MF_STRING, ID_TASKTRAY_SHOW, _T("情報ウィンドウ表示"));
		ShowWindow(hWnd, SW_HIDE);
		return 0;

	case WM_PAINT:
	{
		// 描画は一覧コントロールが行う。状態が変わった時のInvalidateRect()はここで反映する
		PAINTSTRUCT ps;
		BeginPaint(hWnd, &ps);
		EndPaint(hWnd, &ps);
		MainView::Refresh(hWnd);
		return 0;
	}

	case WM_TIMER:
		RefreshTrayTip();
		MainView::Refresh(hWnd);
		return 0;

	case WM_SIZE:
		MainView::Resize(LOWORD(lParam), HIWORD(lParam));
		return 0;

	case WM_NOTIFY:
		if (MainView::OnNotify(lParam))
			return TRUE;
		break;

	case WM_TASKTRAY:
	{
		switch (LOWORD(lParam))
		{
		case WM_LBUTTONUP:
			TrayPopup::Toggle(hWnd, g_hInstance);
			return 0;
		case WM_RBUTTONDOWN:
			TrayPopup::Destroy();
			RefreshUpdateMenu();
			POINT pt;
			GetCursorPos(&pt);
			SetForegroundWindow(hWnd);
			TrackPopupMenu(g_hMenu, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd, NULL);
			PostMessage(hWnd, WM_NULL, 0, 0);
			return 0;
		}
		break;
	}

	case WM_COMMAND:
	{
		switch (LOWORD(wParam))
		{
		case ID_UPDATE_CHECK:
			AutoUpdate::CheckNow();
			return 0;

		case ID_UPDATE_APPLY:
			if (ConnectionCount() != 0)
			{
				if (MessageBox(hWnd, _T("接続中のクライアントが存在しています。切断されますがよろしいですか？"), _T("Caution"), MB_YESNO) != IDYES)
					return 0;
			}
			AutoUpdate::ApplyNow();
			return 0;

		case ID_TASKTRAY_SHOW:
		{
			ModifyMenu(g_hMenu, 0, MF_BYPOSITION | MF_STRING, ID_TASKTRAY_HIDE, _T("情報ウィンドウ非表示"));
			ShowWindow(hWnd, SW_SHOW);
			return 0;
		}

		case ID_TASKTRAY_HIDE:
		{
			ModifyMenu(g_hMenu, 0, MF_BYPOSITION | MF_STRING, ID_TASKTRAY_SHOW, _T("情報ウィンドウ表示"));
			ShowWindow(hWnd, SW_HIDE);
			return 0;
		}

		case ID_TASKTRAY_RELOAD:
		{
			if (ConnectionCount() != 0)
			{
				if (MessageBox(hWnd, _T("接続中のクライアントが存在しています。切断されますがよろしいですか？"), _T("Caution"), MB_YESNO) != IDYES)
					return 0;
			}
			ShutdownInstances();
			CleanUp();
			if (Init(g_hInstance) != 0)
			{
				MessageBox(NULL, _T("iniファイルが見つかりません。正しく設置したのち再読み込みして下さい。"), _T("Error"), MB_OK);
				return 0;
			}
			HostInfo *phi = new HostInfo;
			phi->host = g_Host;
			phi->port = g_Port;
			g_hListenThread = CreateThread(NULL, 0, Listen, phi, 0, NULL);
			if (g_hListenThread == NULL)
			{
				delete phi;
				MessageBox(NULL, _T("待ち受けスレッドの作成に失敗しました。終了します。"), _T("Error"), MB_OK);
				PostQuitMessage(0);
			}
			else
			{
				NotifyIniIssues();
				MessageBox(hWnd, _T("再読み込みしました。"), _T("Info"), MB_OK);
			}
			return 0;
		}

		case ID_TASKTRAY_EXIT:
		{
			if (ConnectionCount() != 0)
			{
				if (MessageBox(hWnd, _T("接続中のクライアントが存在していますが、よろしいですか？"), _T("Caution"), MB_YESNO) != IDYES)
					return 0;
			}
			PostQuitMessage(0);
			return 0;
		}
		}
		break;
	}

	case WM_UPDATE_NOTIFY:
		if (wParam == 1)
		{
			// 新しいプロセスを起動済みなので終了する
			TrayPopup::Destroy();
			PostQuitMessage(0);
		}
		return 0;

	default:
		if (iMsg == s_iTaskbarRestart)
			NotifyIcon(0);
		break;
	}
	return DefWindowProc(hWnd, iMsg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE/*hPrevInstance*/, LPSTR/*lpCmdLine*/, int/*nCmdShow*/)
{
	// 高DPI環境で文字がぼやけないようにする
	SetProcessDPIAware();

	// --check [ini]: 検査だけして終わる (チューナーにもポートにも触れない)
	if (__argc >= 2 && strcmp(__argv[1], "--check") == 0)
		return RunIniCheck(__argc >= 3 ? __argv[2] : NULL);

#if _DEBUG
	// デバッグ用のログファイルを作成
	HANDLE hLogFile = CreateFile(_T("BDProxyEx_Debug.log"), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	_CrtMemState ostate, nstate, dstate;
	_CrtMemCheckpoint(&ostate);
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
	_CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
	_CrtSetReportFile(_CRT_WARN, hLogFile);
	_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
	_CrtSetReportFile(_CRT_ERROR, hLogFile);
	_RPT0(_CRT_WARN, "--- PROCESS_START ---\n");
//  int *p = new int[2];    // リーク検出テスト用
#endif

	// 初期化処理
	if (Init(hInstance) != 0)
	{
		MessageBox(NULL, _T("iniファイルが見つかりません。"), _T("Error"), MB_OK);
		return -1;
	}

	// 更新で起動されたときは、旧プロセスがポートを放すのを待つ
	AutoUpdate::WaitForPreviousProcess();

	// Winsockの初期化
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
	{
		MessageBox(NULL, _T("winsockの初期化に失敗しました。"), _T("Error"), MB_OK);
		return -2;
	}

	// ホスト情報の設定
	HostInfo *phi = new HostInfo;
	phi->host = g_Host;
	phi->port = g_Port;
	g_hListenThread = CreateThread(NULL, 0, Listen, phi, 0, NULL);
	if (g_hListenThread == NULL)
	{
		delete phi;
		MessageBox(NULL, _T("待ち受けスレッドの作成に失敗しました。"), _T("Error"), MB_OK);
		return -3;
	}
	// 更新直後に待ち受けスレッドがすぐ終わるのは失敗。前の版に戻す
	if (AutoUpdate::StartedByUpdate() && WaitForSingleObject(g_hListenThread, 3000) == WAIT_OBJECT_0)
	{
		AutoUpdate::RevertToPrevious();
		return -4;
	}

	MSG msg;
	WNDCLASSEX wndclass;

	// ウィンドウクラスの設定
	wndclass.cbSize = sizeof(wndclass);
	wndclass.style = CS_HREDRAW | CS_VREDRAW;
	wndclass.lpfnWndProc = WndProc;
	wndclass.cbClsExtra = 0;
	wndclass.cbWndExtra = 0;
	wndclass.hInstance = hInstance;

	// 実行ファイルのパスを取得
	TCHAR szFileName[MAX_PATH];
	GetModuleFileName(NULL, szFileName, MAX_PATH);

	// ファイル名部分を取得
	TCHAR* szFileNameOnly = _tcsrchr(szFileName, '\\');
	if (szFileNameOnly)
	{
		szFileNameOnly++; // バックスラッシュをスキップ

		// 拡張子を除いたファイル名を取得
		TCHAR* szExtension = _tcsrchr(szFileNameOnly, '.');
		if (szExtension)
		{
			*szExtension = '\0'; // 拡張子を削除
		}

		// グローバル変数に値をコピー
		_tcscpy_s(g_szAppName, _countof(g_szAppName), szFileNameOnly);

		// ウィンドウクラスの名前を設定
		wndclass.lpszClassName = szFileNameOnly;
		wndclass.hIcon = LoadIcon(hInstance, wszIconName);
		wndclass.hCursor = LoadCursor(NULL, IDC_ARROW);
		wndclass.hbrBackground = NULL;
		wndclass.lpszMenuName = NULL;
		wndclass.hIconSm = LoadIcon(hInstance, wszIconName);

		// ウィンドウクラスを登録
		RegisterClassEx(&wndclass);

		// ウィンドウを作成
		g_hWnd = CreateWindow(szFileNameOnly, szFileNameOnly, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, 0, 640, 320, NULL, NULL, hInstance, NULL);
	}

//  ShowWindow(g_hWnd, nCmdShow);
//  UpdateWindow(g_hWnd);

	// グローバル変数の設定
	g_hInstance = hInstance;
	g_hMenu = CreatePopupMenu();
	InsertMenu(g_hMenu, 0, MF_BYPOSITION | MF_STRING, ID_TASKTRAY_SHOW, _T("情報ウィンドウ表示"));
	InsertMenu(g_hMenu, 1, MF_BYPOSITION | MF_STRING, ID_TASKTRAY_RELOAD, _T("ini再読み込み"));
	InsertMenu(g_hMenu, 2, MF_BYPOSITION | MF_STRING, ID_TASKTRAY_EXIT, _T("終了"));
	InsertMenu(g_hMenu, ID_TASKTRAY_EXIT, MF_BYCOMMAND | MF_STRING, ID_UPDATE_CHECK, _T("更新を確認"));
	NotifyIcon(0);
	NotifyIniIssues();
	AutoUpdate::Start(g_hWnd, WM_UPDATE_NOTIFY, g_AutoUpdateMode, g_UpdateCheckHours, UpdateFreeze, UpdateUnfreeze);

	// メッセージループ
	while (GetMessage(&msg, NULL, 0, 0))
	{
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}

	// クリーンアップ処理
	AutoUpdate::Stop();
	TrayPopup::Destroy();
	ShutdownInstances();    // g_hListenThreadはこの中でCloseHandle()される
	CleanUp();              // ShutdownInstances()でDriversMapにアクセスするスレッドは無くなっているはず

	// 通知アイコンの削除
	NotifyIcon(1);
	DestroyMenu(g_hMenu);

	// Winsockのクリーンアップ
	WSACleanup();

#if _DEBUG
	// メモリリークチェック
	_CrtMemCheckpoint(&nstate);
	if (_CrtMemDifference(&dstate, &ostate, &nstate))
	{
		_CrtMemDumpStatistics(&dstate);
		_CrtMemDumpAllObjectsSince(&ostate);
	}
	_RPT0(_CRT_WARN, "--- PROCESS_END ---\n");
	CloseHandle(hLogFile);
#endif

	return (int)msg.wParam;
}
#else
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE/*hPrevInstance*/, LPSTR/*lpCmdLine*/, int/*nCmdShow*/)
{
	if (Init(hInstance) != 0)
		return -1;

	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
		return -2;

	int ret = Listen(g_Host, g_Port);

	{
		// 来ないけど一応
		LOCK(g_Lock);
		CleanUp();
	}

	WSACleanup();
	return ret;
}
#ifdef __linux__
int main(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "--check") == 0)
		return RunIniCheck(argc >= 3 ? argv[2] : NULL);
	return WinMain(NULL, NULL, NULL, 0);
}
#endif
#endif
#else
#include "ServiceMain.cpp"
#endif
