// 情報ウィンドウ(接続中クライアントの一覧)
// BonDriverProxyEx.cpp から HAVE_UI の場合のみ include する
#pragma once
#include <commctrl.h>
#include <uxtheme.h>
#include <map>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")
// ビジュアルスタイルを有効にする
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace MainView {

static const UINT_PTR TIMER_ID = 1;
static HWND s_hList = NULL;
static HFONT s_hFont = NULL;

struct Column { const wchar_t *title; int width; int align; };
static const Column COLUMNS[] = {
	{ L"クライアント", 160, LVCFMT_LEFT },
	{ L"アドレス", 150, LVCFMT_LEFT },
	{ L"グループ", 90, LVCFMT_LEFT },
	{ L"チャンネル", 170, LVCFMT_LEFT },
	{ L"Space / Ch", 85, LVCFMT_RIGHT },
	{ L"優先度", 75, LVCFMT_RIGHT },
	{ L"BonDriver", 220, LVCFMT_LEFT },
};
static const int COLUMN_COUNT = sizeof(COLUMNS) / sizeof(COLUMNS[0]);

struct Row { std::wstring cell[COLUMN_COUNT]; };

// ロック中にコピーしておく値
struct Client {
	SOCKET s;
	std::wstring group, channel, driver;
	DWORD dwSpace, dwChannel;
	BYTE bChannelLock;
};

static std::wstring Widen(const char *p)
{
	if (p == NULL)
		return std::wstring();
	int n = ::MultiByteToWideChar(CP_ACP, 0, p, -1, NULL, 0);
	if (n <= 1)
		return std::wstring();
	std::vector<wchar_t> buf(n);
	::MultiByteToWideChar(CP_ACP, 0, p, -1, &buf[0], n);
	return std::wstring(&buf[0]);
}

// 接続元のアドレスとホスト名
// 名前解決は時間がかかることがあるので、結果を保持し、g_Lockの外で呼ぶ
static void GetPeer(SOCKET s, std::wstring &host, std::wstring &address)
{
	static std::map<std::string, std::wstring> cache;
	SOCKADDR_STORAGE ss;
	int len = sizeof(ss);
	char addr[INET6_ADDRSTRLEN] = { 0 };
	char port[16] = { 0 };
	if (::getpeername(s, (SOCKADDR *)&ss, &len) != 0 ||
		::getnameinfo((SOCKADDR *)&ss, len, addr, sizeof(addr), port, sizeof(port), NI_NUMERICHOST | NI_NUMERICSERV) != 0)
	{
		host = address = L"不明";
		return;
	}

	std::map<std::string, std::wstring>::iterator it = cache.find(addr);
	if (it == cache.end())
	{
		char name[NI_MAXHOST];
		if (::getnameinfo((SOCKADDR *)&ss, len, name, sizeof(name), NULL, 0, NI_NAMEREQD) != 0)
			name[0] = '\0';
		it = cache.insert(std::make_pair(std::string(addr), Widen(name))).first;
	}
	host = it->second.empty() ? Widen(addr) : it->second;
	address = (ss.ss_family == AF_INET6) ? L"[" + Widen(addr) + L"]" : Widen(addr);
	address += L":" + Widen(port);
}

static std::vector<Row> Collect()
{
	std::vector<Client> clients;
	g_Lock.Enter();
	for (auto pInstance : g_InstanceList)
	{
		Client c;
		c.s = pInstance->m_s;
		c.group = Widen(pInstance->m_pDriversMapKey);
		c.driver = Widen(pInstance->m_strBonDriver);
		c.channel = pInstance->m_channelName ? pInstance->m_channelName : L"";
		c.dwSpace = pInstance->m_dwSpace;
		c.dwChannel = pInstance->m_dwChannel;
		c.bChannelLock = pInstance->m_bChannelLock;
		clients.push_back(c);
	}
	g_Lock.Leave();

	std::vector<Row> rows;
	for (const Client &c : clients)
	{
		Row r;
		GetPeer(c.s, r.cell[0], r.cell[1]);
		r.cell[2] = c.group.empty() ? L"-" : c.group;
		// SetChannel()前はINT_MAX
		const bool tuned = (c.dwChannel != 0x7fffffff);
		r.cell[3] = !tuned ? L"(未選局)" : c.channel;
		r.cell[4] = !tuned ? L"-" : std::to_wstring(c.dwSpace) + L" / " + std::to_wstring(c.dwChannel);
		r.cell[5] = (c.bChannelLock == 0xff) ? L"排他" : std::to_wstring(static_cast<int>(c.bChannelLock));
		r.cell[6] = c.driver.empty() ? L"-" : c.driver;
		rows.push_back(r);
	}
	return rows;
}

// 一覧を最新の状態にする。変化した所だけ書き換えてちらつきを防ぐ
static void Refresh(HWND hWnd)
{
	if (s_hList == NULL || !::IsWindowVisible(hWnd))
		return;
	std::vector<Row> rows = Collect();
	const int count = static_cast<int>(rows.size());

	while (ListView_GetItemCount(s_hList) > count)
		ListView_DeleteItem(s_hList, ListView_GetItemCount(s_hList) - 1);
	while (ListView_GetItemCount(s_hList) < count)
	{
		LVITEMW item = {};
		item.iItem = ListView_GetItemCount(s_hList);
		::SendMessageW(s_hList, LVM_INSERTITEMW, 0, (LPARAM)&item);
	}

	for (int i = 0; i < count; i++)
	{
		for (int j = 0; j < COLUMN_COUNT; j++)
		{
			wchar_t old[MAX_PATH] = { 0 };
			LVITEMW item = {};
			item.iSubItem = j;
			item.pszText = old;
			item.cchTextMax = MAX_PATH;
			::SendMessageW(s_hList, LVM_GETITEMTEXTW, i, (LPARAM)&item);
			if (rows[i].cell[j] != old)
			{
				item.pszText = const_cast<wchar_t *>(rows[i].cell[j].c_str());
				::SendMessageW(s_hList, LVM_SETITEMTEXTW, i, (LPARAM)&item);
			}
		}
	}

	std::wstring title = std::wstring(g_szAppName) + L" - 接続 " + std::to_wstring(count) + L" 件";
	wchar_t current[MAX_PATH + 32] = { 0 };
	::GetWindowTextW(hWnd, current, MAX_PATH + 32);
	if (title != current)
		::SetWindowTextW(hWnd, title.c_str());
}

static int Scale(HWND hWnd, int value)
{
	HDC hDc = ::GetDC(hWnd);
	const int dpi = ::GetDeviceCaps(hDc, LOGPIXELSX);
	::ReleaseDC(hWnd, hDc);
	return ::MulDiv(value, dpi, 96);
}

static void Create(HWND hWnd, HINSTANCE hInstance)
{
	INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES };
	::InitCommonControlsEx(&icc);

	s_hList = ::CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER,
		0, 0, 0, 0, hWnd, NULL, hInstance, NULL);
	ListView_SetExtendedListViewStyle(s_hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
	::SetWindowTheme(s_hList, L"Explorer", NULL);

	// システムのUIフォントを使う
	NONCLIENTMETRICSW ncm = {};
	ncm.cbSize = sizeof(ncm);
	if (::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
		s_hFont = ::CreateFontIndirectW(&ncm.lfMessageFont);
	if (s_hFont)
		::SendMessageW(s_hList, WM_SETFONT, (WPARAM)s_hFont, TRUE);

	for (int i = 0; i < COLUMN_COUNT; i++)
	{
		LVCOLUMNW col = {};
		col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
		col.pszText = const_cast<wchar_t *>(COLUMNS[i].title);
		col.cx = Scale(hWnd, COLUMNS[i].width);
		col.fmt = COLUMNS[i].align;
		::SendMessageW(s_hList, LVM_INSERTCOLUMNW, i, (LPARAM)&col);
	}

	::SetWindowPos(hWnd, NULL, 0, 0, Scale(hWnd, 990), Scale(hWnd, 320), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	::SetTimer(hWnd, TIMER_ID, 1000, NULL);
}

static void Destroy(HWND hWnd)
{
	::KillTimer(hWnd, TIMER_ID);
	if (s_hFont)
		::DeleteObject(s_hFont);
	s_hFont = NULL;
	s_hList = NULL;
}

static void Resize(int cx, int cy)
{
	if (s_hList)
		::MoveWindow(s_hList, 0, 0, cx, cy, TRUE);
}

// クライアントがいない場合の表示
static BOOL OnNotify(LPARAM lParam)
{
	NMHDR *hdr = reinterpret_cast<NMHDR *>(lParam);
	if (hdr->hwndFrom != s_hList || hdr->code != LVN_GETEMPTYMARKUP)
		return FALSE;
	NMLVEMPTYMARKUP *markup = reinterpret_cast<NMLVEMPTYMARKUP *>(lParam);
	markup->dwFlags = EMF_CENTERED;
	::lstrcpynW(markup->szMarkup, L"接続中のクライアントはありません", L_MAX_URL_LENGTH);
	return TRUE;
}

}	// namespace MainView
