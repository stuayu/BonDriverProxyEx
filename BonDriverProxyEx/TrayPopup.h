#pragma once

// Debug 版の new マクロを標準ヘッダーと衝突させない
#pragma push_macro("new")
#undef new

#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>

#pragma comment(lib, "shell32.lib")

namespace TrayPopup {

struct Row {
	std::wstring peer, driver, channel, signal, rate;
	DWORD drop, discard;
};
static HWND s_window = NULL;
static HWND s_owner = NULL;
static std::vector<Row> s_rows;
static size_t s_count = 0;
static AutoUpdate::Status s_status = {};
static int s_dpi = 96;
static int s_scroll = 0;
static bool s_dialog = false;
static const wchar_t * const CLASS_NAME = L"BonDriverProxyEx_TrayPopup";
static const UINT_PTR TIMER_ID = 1;
static RECT s_infoRect = {}, s_updateRect = {};

static int Px(int n) { return MulDiv(n, s_dpi, 96); }
static int Max(int a, int b) { return a > b ? a : b; }
static int Min(int a, int b) { return a < b ? a : b; }

// ソケットもロック中に数値アドレスへ変換し、解放後の再利用を参照しない
static void RefreshData()
{
	std::vector<Row> rows;
	g_Lock.Enter();
	for (auto p : g_InstanceList)
	{
		Row r;
		SOCKADDR_STORAGE addr = {};
		int len = sizeof(addr);
		char host[NI_MAXHOST] = {}, port[NI_MAXSERV] = {};
		if (getpeername(p->m_s, reinterpret_cast<SOCKADDR *>(&addr), &len) == 0 &&
			getnameinfo(reinterpret_cast<SOCKADDR *>(&addr), len, host, sizeof(host), port, sizeof(port), NI_NUMERICHOST | NI_NUMERICSERV) == 0)
		{
			r.peer = addr.ss_family == AF_INET6 ? L"[" + MainView::Widen(host) + L"]" : MainView::Widen(host);
			r.peer += L":" + MainView::Widen(port);
		}
		else r.peer = L"不明";
		r.driver = MainView::DriverBaseName(MainView::Widen(p->m_strBonDriver));
		r.channel = p->m_dwChannel == 0x7fffffff ? L"(未選局)" : (p->m_channelName ? p->m_channelName : L"");
		r.signal = r.rate = L"-";
		r.drop = p->dwSendDrop;
		r.discard = 0;
		if (p->m_pTsReaderArg)
		{
			wchar_t buf[64];
			_snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.1f dB", static_cast<float>(p->m_pTsReaderArg->fLastSignalLevel));
			r.signal = buf;
			_snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.2f Mbps", static_cast<float>(p->m_pTsReaderArg->fRxMbps));
			r.rate = buf;
			r.discard = p->m_pTsReaderArg->dwDiscardCount;
		}
		rows.push_back(r);
	}
	g_Lock.Leave();
	s_rows.swap(rows);
	s_count = ConnectionCount();
	s_status = AutoUpdate::GetStatus();
}

static int ListTop() { return Px(125); }
static int ListBottom(const RECT &rc) { return Max(ListTop(), static_cast<int>(rc.bottom) - Px(78)); }
static int ContentHeight()
{
	return Max(Px(38), static_cast<int>(s_rows.size()) * Px(76)) + (s_count > s_rows.size() ? Px(26) : 0);
}
static void ClampScroll(const RECT &rc)
{
	s_scroll = Max(0, Min(s_scroll, Max(0, ContentHeight() - (ListBottom(rc) - ListTop()))));
}
static void Fill(HDC dc, const RECT &r, COLORREF color)
{
	HBRUSH b = CreateSolidBrush(color);
	if (b) { FillRect(dc, &r, b); DeleteObject(b); }
}
static void Line(HDC dc, HFONT font, COLORREF color, const std::wstring &text, int left, int top, int right, int bottom)
{
	RECT r = { left, top, right, bottom };
	MainView::DrawSingleLine(dc, font, color, text, r, DT_LEFT);
}
static std::wstring UpdateText()
{
	switch (s_status.state)
	{
	case AutoUpdate::CHECKING: return L"更新を確認中";
	case AutoUpdate::LATEST: return L"最新版です";
	case AutoUpdate::AVAILABLE: return std::wstring(L"新版あり: ") + s_status.latest;
	case AutoUpdate::APPLYING: return L"更新中";
	case AutoUpdate::FAILED: return L"更新の確認または適用に失敗";
	default: return L"更新は未確認";
	}
}
static void Paint(HWND hwnd, HDC dc)
{
	RECT rc; GetClientRect(hwnd, &rc);
	int width = rc.right, height = rc.bottom;
	if (width <= 0 || height <= 0) return;
	HDC mem = CreateCompatibleDC(dc);
	HBITMAP bitmap = mem ? CreateCompatibleBitmap(dc, width, height) : NULL;
	HGDIOBJ old = bitmap ? SelectObject(mem, bitmap) : NULL;
	HDC target = old && old != HGDI_ERROR ? mem : dc;
	Fill(target, rc, MainView::COL_BG);
	RECT border = rc;
	HBRUSH frame = CreateSolidBrush(MainView::COL_CARD_BORDER);
	if (frame) { FrameRect(target, &border, frame); DeleteObject(frame); }
	HFONT normal = MainView::MakeFont(Px(13), FW_NORMAL);
	HFONT bold = MainView::MakeFont(Px(15), FW_SEMIBOLD);
	int x = Px(16), right = width - Px(16);
	std::wstring title = g_szAppName;
	title += std::wstring(L"  ") + (s_status.current[0] ? s_status.current : L"版不明");
	Line(target, bold, MainView::COL_TEXT, title, x, Px(10), right, Px(34));
	std::wstring host = MainView::Widen(g_Host);
	if (host.find(L':') != std::wstring::npos && (host.empty() || host[0] != L'[')) host = L"[" + host + L"]";
	Line(target, normal, MainView::COL_SECONDARY, L"待ち受け: " + host + L":" + MainView::Widen(g_Port), x, Px(35), right, Px(56));
	Line(target, normal, MainView::COL_TEXT, L"接続 " + std::to_wstring(static_cast<unsigned long long>(s_count)) + L" 台", x, Px(57), right, Px(78));
	Line(target, normal, MainView::COL_SECONDARY, UpdateText(), x, Px(79), right, Px(103));
	Line(target, bold, MainView::COL_TEXT, ContentHeight() > ListBottom(rc) - ListTop() ? L"接続一覧（ホイールでスクロール）" : L"接続一覧", x, Px(103), right, Px(125));
	int bottom = ListBottom(rc);
	int saved = SaveDC(target);
	if (saved) IntersectClipRect(target, x, ListTop(), right, bottom);
	int y = ListTop() - s_scroll;
	if (s_rows.empty() && s_count == 0)
		Line(target, normal, MainView::COL_SECONDARY, L"接続はありません", x, y, right, y + Px(32));
	for (const Row &r : s_rows)
	{
		RECT card = { x, y, right, y + Px(72) };
		Fill(target, card, MainView::COL_WHITE);
		Line(target, normal, MainView::COL_TEXT, r.peer, x + Px(8), y + Px(2), right - Px(8), y + Px(23));
		Line(target, normal, MainView::COL_TEXT, r.driver + L"  /  " + r.channel, x + Px(8), y + Px(24), right - Px(8), y + Px(45));
		std::wstring detail = r.signal + L"  " + r.rate + L"  送信ドロップ " + std::to_wstring(r.drop) + L"  破棄 " + std::to_wstring(r.discard);
		Line(target, normal, MainView::COL_SECONDARY, detail, x + Px(8), y + Px(46), right - Px(8), y + Px(68));
		y += Px(76);
	}
	if (s_count > s_rows.size())
		Line(target, normal, MainView::COL_SECONDARY, L"選局前の接続 " + std::to_wstring(static_cast<unsigned long long>(s_count - s_rows.size())) + L" 台", x, y, right, y + Px(24));
	if (saved) RestoreDC(target, saved);
	s_infoRect = { x, height - Px(72), right, height - Px(42) };
	s_updateRect = { x, height - Px(38), right, height - Px(8) };
	Fill(target, s_infoRect, MainView::COL_WHITE);
	Line(target, normal, MainView::COL_TEXT, L"情報ウィンドウを開く", x + Px(8), s_infoRect.top, right - Px(8), s_infoRect.bottom);
	if (s_status.state == AutoUpdate::AVAILABLE)
	{
		Fill(target, s_updateRect, MainView::COL_HOVER);
		Line(target, bold, MainView::COL_TEXT, L"更新", x + Px(8), s_updateRect.top, right - Px(8), s_updateRect.bottom);
	}
	if (target == mem) BitBlt(dc, 0, 0, width, height, mem, 0, 0, SRCCOPY);
	if (old && old != HGDI_ERROR) SelectObject(mem, old);
	if (bitmap) DeleteObject(bitmap);
	if (mem) DeleteDC(mem);
}

static void Destroy()
{
	if (s_window && IsWindow(s_window)) DestroyWindow(s_window);
	s_window = NULL;
}
static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg)
	{
	case WM_CREATE: SetTimer(hwnd, TIMER_ID, 1000, NULL); return 0;
	case WM_TIMER:
		if (wp == TIMER_ID) { RefreshData(); RECT r; GetClientRect(hwnd, &r); ClampScroll(r); InvalidateRect(hwnd, NULL, FALSE); }
		return 0;
	case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps); Paint(hwnd, dc); EndPaint(hwnd, &ps); return 0; }
	case WM_ERASEBKGND: return 1;
	case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE && !s_dialog) Destroy(); return 0;
	case WM_KEYDOWN: if (wp == VK_ESCAPE) { Destroy(); return 0; } break;
	case WM_MOUSEWHEEL:
		{ RECT r; GetClientRect(hwnd, &r); s_scroll -= GET_WHEEL_DELTA_WPARAM(wp) * Px(38) / WHEEL_DELTA; ClampScroll(r); InvalidateRect(hwnd, NULL, FALSE); }
		return 0;
	case WM_LBUTTONUP:
		{
			POINT p = { static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
			if (PtInRect(&s_infoRect, p)) { HWND owner = s_owner; Destroy(); PostMessage(owner, WM_COMMAND, MAKEWPARAM(ID_TASKTRAY_SHOW, 0), 0); }
			else if (s_status.state == AutoUpdate::AVAILABLE && PtInRect(&s_updateRect, p))
			{
				bool apply = true;
				if (ConnectionCount() != 0)
				{
					s_dialog = true;
					apply = MessageBoxW(hwnd, L"接続中のクライアントがいます。更新を実行しますか？", L"更新の確認", MB_YESNO | MB_ICONWARNING) == IDYES;
					s_dialog = false;
				}
				if (apply) { Destroy(); AutoUpdate::ApplyNow(); }
				else if (IsWindow(hwnd) && GetForegroundWindow() != hwnd) Destroy();
			}
		}
		return 0;
	case WM_DESTROY: KillTimer(hwnd, TIMER_ID); if (s_window == hwnd) s_window = NULL; return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

static void Toggle(HWND owner, HINSTANCE instance)
{
	if (s_window && IsWindow(s_window)) { Destroy(); return; }
	s_owner = owner; s_scroll = 0;
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc); wc.lpfnWndProc = WindowProc; wc.hInstance = instance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.lpszClassName = CLASS_NAME;
	if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
	NOTIFYICONIDENTIFIER id = {}; id.cbSize = sizeof(id); id.hWnd = owner; id.uID = ID_TASKTRAY;
	RECT icon = {};
	if (FAILED(Shell_NotifyIconGetRect(&id, &icon))) { POINT p; GetCursorPos(&p); icon.left = icon.right = p.x; icon.top = icon.bottom = p.y; }
	POINT center = { icon.left + (icon.right - icon.left) / 2, icon.top + (icon.bottom - icon.top) / 2 };
	HMONITOR monitor = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
	MONITORINFO mi = {}; mi.cbSize = sizeof(mi);
	if (!GetMonitorInfoW(monitor, &mi)) SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
	// 利用可能な環境では対象モニターの DPI を使う
	s_dpi = 96;
	HMODULE shcore = LoadLibraryW(L"shcore.dll");
	if (shcore)
	{
		typedef HRESULT (WINAPI *GetDpiFn)(HMONITOR, int, UINT *, UINT *);
		GetDpiFn getDpi = reinterpret_cast<GetDpiFn>(GetProcAddress(shcore, "GetDpiForMonitor"));
		UINT dx = 0, dy = 0;
		if (getDpi && SUCCEEDED(getDpi(monitor, 0, &dx, &dy)) && dx) s_dpi = static_cast<int>(dx);
		FreeLibrary(shcore);
	}
	else { HDC dc = GetDC(owner); if (dc) { s_dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(owner, dc); } }
	RefreshData();
	int workWidth = mi.rcWork.right - mi.rcWork.left, workHeight = mi.rcWork.bottom - mi.rcWork.top;
	int width = Min(Px(370), workWidth), height = Min(Px(510), workHeight);
	if (width <= 0 || height <= 0) return;
	int x = center.x - width / 2, y = icon.top - height;
	if (icon.bottom <= mi.rcWork.top) y = icon.bottom;
	else if (icon.left >= mi.rcWork.right) { x = icon.left - width; y = center.y - height / 2; }
	else if (icon.right <= mi.rcWork.left) { x = icon.right; y = center.y - height / 2; }
	x = Max(static_cast<int>(mi.rcWork.left), Min(x, static_cast<int>(mi.rcWork.right) - width));
	y = Max(static_cast<int>(mi.rcWork.top), Min(y, static_cast<int>(mi.rcWork.bottom) - height));
	s_window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, CLASS_NAME, L"", WS_POPUP, x, y, width, height, owner, NULL, instance, NULL);
	if (s_window) { ShowWindow(s_window, SW_SHOWNORMAL); SetForegroundWindow(s_window); }
}

} // namespace TrayPopup

#pragma pop_macro("new")
