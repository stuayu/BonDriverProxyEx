#ifndef __DROPLOG_H__
#define __DROPLOG_H__

// Counts TS data silently discarded by the queues / reader and appends one
// summary line per event to "<module file name>.drop.log" next to the
// executable or DLL that contains this code.
//
// - Output is rate limited per site: at most one write every 10 seconds
//   (the first event of a site is written immediately).
// - Nothing is touched on the normal path: all work happens only when a drop occurs.
// - The module is found from this code's own address, so a DLL gets its own log file.
// - Include after <winsock2.h> (this header pulls in <windows.h>).

#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <cstdio>

enum enumDropSite {
	eDropSrvSendFifo = 0,	// inc/BdpPacket.h cPacketFifo::Push (TS dropped while full)
	eDropCliRecvFifo,		// BonDriver_Proxy/inc/BdpPacket.h cPacketFifo::Push (TS dropped while full)
	eDropCliTsQueue,		// BonDriver_Proxy.h cTSFifo::Push (oldest TS dropped while full)
	eDropSrvTsOversize,		// BonDriverProxyEx.cpp TsReader (read larger than MaxPacketSize, discarded)
	eDropSiteCount
};

struct stDropLogState {
	std::atomic<unsigned long long> count[eDropSiteCount];
	std::atomic<unsigned long long> bytes[eDropSiteCount];
	std::atomic<unsigned long long> lastTick[eDropSiteCount];	// GetTickCount64() of last write, 0 = never
	std::mutex fileLock;
};

inline stDropLogState &DropLogState()
{
	static stDropLogState s;	// zero-initialized static storage
	return s;
}

inline const char *DropLogSiteName(int site)
{
	static const char *const names[eDropSiteCount] = {
		"srv.fifo.ts_drop",
		"cli.fifo.ts_drop",
		"cli.tsqueue.oldest_drop",
		"srv.tsreader.oversize_drop",
	};
	return names[site];
}

// Full path of "<module file>.drop.log" for the module that contains this function.
inline std::wstring DropLogFilePath()
{
	HMODULE hMod = NULL;
	if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCWSTR>(&DropLogFilePath), &hMod))
		return std::wstring();
	std::wstring path;
	DWORD size = MAX_PATH;
	for (;;)
	{
		path.assign(size, L'\0');
		DWORD n = ::GetModuleFileNameW(hMod, &path[0], size);
		if (n == 0)
			return std::wstring();
		if (n < size)	// not truncated
		{
			path.resize(n);
			break;
		}
		size *= 2;
	}
	return path + L".drop.log";
}

// Appends one line. Called only from DropLogRecord, at most once per 10 seconds per site.
inline void DropLogWrite(int site, unsigned long long count, unsigned long long bytes)
{
	stDropLogState &s = DropLogState();
	std::lock_guard<std::mutex> lock(s.fileLock);
	std::wstring path = DropLogFilePath();
	if (path.empty())
		return;
	HANDLE h = ::CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return;
	SYSTEMTIME st;
	::GetLocalTime(&st);
	char line[256];
	int n = std::snprintf(line, sizeof(line),
		"%04u-%02u-%02u %02u:%02u:%02u %s count=%llu bytes=%llu\r\n",
		(unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay,
		(unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond,
		DropLogSiteName(site), count, bytes);
	if (n > 0)
	{
		DWORD written = 0;
		DWORD len = (DWORD)((size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1);
		::WriteFile(h, line, len, &written, NULL);
	}
	::CloseHandle(h);
}

// Records one discarded TS data of 'bytes' bytes.
inline void DropLogRecord(int site, size_t bytes)
{
	if (site < 0 || site >= (int)eDropSiteCount)
		return;
	stDropLogState &s = DropLogState();
	s.count[site].fetch_add(1);
	s.bytes[site].fetch_add((unsigned long long)bytes);

	const ULONGLONG now = ::GetTickCount64();
	ULONGLONG last = s.lastTick[site].load();
	if (last != 0 && now - last < 10000)
		return;
	if (!s.lastTick[site].compare_exchange_strong(last, now))
		return;	// another thread is writing for this site
	DropLogWrite(site, s.count[site].load(), s.bytes[site].load());
}

#endif	// __DROPLOG_H__
