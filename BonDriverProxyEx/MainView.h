// 情報ウィンドウ(接続中クライアントの一覧)
// BonDriverProxyEx.cpp から HAVE_UI の場合のみ include する
// ListView の代わりに、GDI + GDI+ で描画する独自のビューを使う
#pragma once

// Debug版の new マクロは GDI+ のヘッダー/クラスと衝突するので、このファイル内では外す
#pragma push_macro("new")
#undef new

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#pragma comment(lib, "gdiplus.lib")

namespace MainView {

// min/max マクロ(GDI+ が必要とする)があるので std::min/std::max は使わない
static inline int MaxI(int a, int b) { return a > b ? a : b; }
static inline int MinI(int a, int b) { return a < b ? a : b; }

// ---------------------------------------------------------------------------
// 状態
// ---------------------------------------------------------------------------
static const UINT_PTR TIMER_ID = 1;
static const wchar_t *VIEW_CLASS_NAME = L"BonDriverProxyEx_MainView";

static HWND s_hParent = NULL;	// 情報ウィンドウ本体
static HWND s_hView = NULL;		// 自前のビュー(子ウィンドウ)
static HINSTANCE s_hInstance = NULL;
static BOOL s_classRegistered = FALSE;

static ULONG_PTR s_gdiplusToken = 0;
static BOOL s_gdiplusReady = FALSE;

static wchar_t s_faceName[LF_FACESIZE] = { 0 };
static BOOL s_faceNameValid = FALSE;

// フォントキャッシュ(キー = スケール済み高さ x 太さ)。Destroy() で解放する
struct FontKey {
	int height;
	int weight;
	bool operator<(const FontKey &o) const
	{
		return height < o.height || (height == o.height && weight < o.weight);
	}
};
static std::map<FontKey, HFONT> s_fonts;

// ---------------------------------------------------------------------------
// 色(96 DPI の論理値ではなく、COLORREF のためスケール不要)
// ---------------------------------------------------------------------------
static const COLORREF COL_BG = RGB(0xF3, 0xF3, 0xF3);
static const COLORREF COL_TEXT = RGB(0x1B, 0x1B, 0x1B);
static const COLORREF COL_SECONDARY = RGB(0x5C, 0x5C, 0x5C);
static const COLORREF COL_CARD_BORDER = RGB(0xE5, 0xE5, 0xE5);
static const COLORREF COL_SEPARATOR = RGB(0xF0, 0xF0, 0xF0);
static const COLORREF COL_HOVER = RGB(0xEE, 0xF5, 0xFD);
static const COLORREF COL_WHITE = RGB(0xFF, 0xFF, 0xFF);
static const COLORREF COL_DRIVER = RGB(0x44, 0x44, 0x44);
static const COLORREF COL_PILL_BG = RGB(0xFD, 0xE7, 0xC3);
static const COLORREF COL_PILL_TEXT = RGB(0x6B, 0x3D, 0x00);

static int Scale(HWND hWnd, int value)
{
	if (hWnd == NULL || !::IsWindow(hWnd))
		return value;
	HDC hDc = ::GetDC(hWnd);
	if (hDc == NULL)
		return value;
	const int dpi = ::GetDeviceCaps(hDc, LOGPIXELSX);
	::ReleaseDC(hWnd, hDc);
	return ::MulDiv(value, dpi, 96);
}
static int ScaleView(int value)
{
	return Scale(s_hView != NULL ? s_hView : s_hParent, value);
}

// ---------------------------------------------------------------------------
// データ
// ---------------------------------------------------------------------------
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

// ロック中にコピーしておく値
struct Client {
	SOCKET s;
	std::wstring group, channel, driver;
	DWORD dwSpace, dwChannel;
	BYTE bChannelLock;
	bool hasStream;				// TsReader が動いているか
	float fSignal;				// 最新の信号値
	float fRxMbps;				// 受信レート (Mbps)
	DWORD dwSendDrop;			// send() 失敗で破棄したパケット数
	DWORD dwDiscard;			// デコード後に破棄した回数
};

// 表示用の行。ロックの外で作る
struct RowData {
	std::wstring host;		// ホスト名(1行目)
	std::wstring address;	// アドレス:ポート(2行目)
	std::wstring group;
	std::wstring channel;	// 未選局なら L"(未選局)" を入れる
	std::wstring spaceCh;	// 未選局なら L"-"
	std::wstring driver;	// 拡張子・ディレクトリを除いたファイル名
	bool tuned;
	bool exclusive;			// 優先度 0xff
	int priority;			// exclusive のときは使わない
	std::wstring signal;	// "%.1f dB" または "-"
	std::wstring rxMbps;	// "%.2f Mbps" または "-"
	DWORD sendDrop;			// 送信ドロップ数
	DWORD discard;			// 内部破棄回数
	bool operator==(const RowData &o) const
	{
		return host == o.host && address == o.address && group == o.group &&
			channel == o.channel && spaceCh == o.spaceCh && driver == o.driver &&
			tuned == o.tuned && exclusive == o.exclusive && priority == o.priority &&
			signal == o.signal && rxMbps == o.rxMbps &&
			sendDrop == o.sendDrop && discard == o.discard;
	}
};

// BonDriver のファイル名だけを取り出す(ディレクトリと .dll は除く)
static std::wstring DriverBaseName(const std::wstring &driver)
{
	if (driver.empty())
		return L"-";
	size_t pos = driver.find_last_of(L"\\/");
	std::wstring base = (pos == std::wstring::npos) ? driver : driver.substr(pos + 1);
	size_t dot = base.find_last_of(L'.');
	if (dot != std::wstring::npos)
	{
		if (::_wcsicmp(base.c_str() + dot, L".dll") == 0)
			base = base.substr(0, dot);
	}
	// 列見出しが BonDriver なので、共通の接頭辞は省く
	if (base.size() > 10 && ::_wcsnicmp(base.c_str(), L"BonDriver_", 10) == 0)
		base = base.substr(10);
	return base.empty() ? L"-" : base;
}

static std::vector<RowData> Collect(int &tunerUsed, int &tunerTotal)
{
	std::vector<Client> clients;
	tunerUsed = 0;
	tunerTotal = 0;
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
		c.hasStream = (pInstance->m_pTsReaderArg != NULL);
		c.fSignal = 0; c.fRxMbps = 0; c.dwSendDrop = pInstance->dwSendDrop; c.dwDiscard = 0;
		if (c.hasStream) {
			c.fSignal = pInstance->m_pTsReaderArg->fLastSignalLevel;
			c.fRxMbps = pInstance->m_pTsReaderArg->fRxMbps;
			c.dwDiscard = pInstance->m_pTsReaderArg->dwDiscardCount;
		}
		clients.push_back(c);
	}
	for (auto &kv : DriversMap)
	{
		for (auto &drv : kv.second)
		{
			tunerTotal++;
			if (drv.bUsed)
				tunerUsed++;
		}
	}
	g_Lock.Leave();

	std::vector<RowData> rows;
	for (const Client &c : clients)
	{
		RowData r;
		GetPeer(c.s, r.host, r.address);
		r.group = c.group.empty() ? L"-" : c.group;
		// SetChannel()前はINT_MAX
		r.tuned = (c.dwChannel != 0x7fffffff);
		r.channel = !r.tuned ? L"(未選局)" : c.channel;
		r.spaceCh = !r.tuned ? L"-" : std::to_wstring(c.dwSpace) + L" / " + std::to_wstring(c.dwChannel);
		r.exclusive = (c.bChannelLock == 0xff);
		r.priority = static_cast<int>(c.bChannelLock);
		r.driver = DriverBaseName(c.driver);
		if (c.hasStream) {
			wchar_t numbuf[64];
			::_snwprintf_s(numbuf, _countof(numbuf), _TRUNCATE, L"%.1f dB", c.fSignal);
			r.signal = numbuf;
			::_snwprintf_s(numbuf, _countof(numbuf), _TRUNCATE, L"%.2f Mbps", c.fRxMbps);
			r.rxMbps = numbuf;
		} else {
			r.signal = L"-";
			r.rxMbps = L"-";
		}
		r.sendDrop = c.dwSendDrop;
		r.discard = c.dwDiscard;
		rows.push_back(r);
	}
	return rows;
}

// 表示中のデータ(Refresh() で変化があった時だけ差し替える)
static std::vector<RowData> s_rows;
static int s_tunerUsed = 0;
static int s_tunerTotal = 0;
static int s_scrollPos = 0;	// ピクセル単位のスクロール位置(行エリア内)
static int s_hoverRow = -1;	// ホバー中の行インデックス(-1 = なし)

// ---------------------------------------------------------------------------
// フォント
// ---------------------------------------------------------------------------
static HFONT MakeFont(int scaledHeight, int weight)
{
	if (scaledHeight <= 0)
		scaledHeight = 1;
	FontKey key;
	key.height = scaledHeight;
	key.weight = weight;
	std::map<FontKey, HFONT>::iterator it = s_fonts.find(key);
	if (it != s_fonts.end())
		return it->second;
	LOGFONTW lf = {};
	lf.lfHeight = -scaledHeight;
	lf.lfWeight = weight;
	lf.lfCharSet = DEFAULT_CHARSET;
	lf.lfQuality = CLEARTYPE_QUALITY;
	lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
	if (s_faceNameValid && s_faceName[0] != L'\0')
		::lstrcpynW(lf.lfFaceName, s_faceName, LF_FACESIZE);
	else
		::lstrcpynW(lf.lfFaceName, L"Tahoma", LF_FACESIZE);
	HFONT hFont = ::CreateFontIndirectW(&lf);
	if (hFont != NULL)
		s_fonts[key] = hFont;
	return hFont;
}
static HFONT FontPx(int px, int weight) { return MakeFont(ScaleView(px), weight); }

static SIZE MeasureText(HDC hDc, HFONT hFont, const std::wstring &text)
{
	SIZE sz = { 0, 0 };
	if (hDc == NULL || hFont == NULL || text.empty())
		return sz;
	HFONT old = static_cast<HFONT>(::SelectObject(hDc, hFont));
	::GetTextExtentPoint32W(hDc, text.c_str(), static_cast<int>(text.size()), &sz);
	::SelectObject(hDc, old);
	return sz;
}

static void DrawSingleLine(HDC hDc, HFONT hFont, COLORREF color, const std::wstring &text, const RECT &rc, UINT align)
{
	if (hDc == NULL || hFont == NULL || text.empty())
		return;
	HFONT old = static_cast<HFONT>(::SelectObject(hDc, hFont));
	::SetTextColor(hDc, color);
	::SetBkMode(hDc, TRANSPARENT);
	RECT r = rc;
	::DrawTextW(hDc, text.c_str(), -1, &r,
		DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | align);
	::SelectObject(hDc, old);
}

// ---------------------------------------------------------------------------
// レイアウト
// ---------------------------------------------------------------------------
static const wchar_t *COLUMN_TITLES[] = {
	L"クライアント", L"グループ", L"チャンネル", L"Space / Ch", L"優先度", L"BonDriver",
	L"信号", L"受信Mbps", L"送信ドロップ", L"破棄",
};
static const double COLUMN_WEIGHTS[] = { 1.5, 0.6, 1.5, 0.7, 0.5, 2.2, 0.6, 0.7, 0.7, 0.5 };
static const int COLUMN_COUNT = sizeof(COLUMN_TITLES) / sizeof(COLUMN_TITLES[0]);
static const double COLUMN_WEIGHT_SUM = 9.5;

struct Layout {
	RECT client = { 0, 0, 0, 0 };
	RECT headerBlock = { 0, 0, 0, 0 };	// タイトル/サブタイトル/統計カード
	RECT tableCard = { 0, 0, 0, 0 };	// テーブルを持つ白カード
	RECT tableHeader = { 0, 0, 0, 0 };	// テーブル内のヘッダー行
	RECT rowsArea = { 0, 0, 0, 0 };		// スクロールする行エリア
	int pad = 0;						// 左右パディング(スケール済み)
	int tablePad = 0;					// テーブルカードの水平パディング
	int rowHeight = 0;
	int colX[COLUMN_COUNT] = {};
	int colW[COLUMN_COUNT] = {};
};

static void ComputeLayout(const RECT &client, Layout &out)
{
	out = Layout();
	out.client = client;
	if (client.right <= client.left || client.bottom <= client.top)
		return;
	const int pad = ScaleView(24);
	const int topPad = ScaleView(12);
	const int gapHeaderTable = ScaleView(16);
	const int bottomPad = ScaleView(12);
	out.pad = pad;
	out.tablePad = ScaleView(16);
	out.rowHeight = ScaleView(58);

	// ヘッダーブロック: タイトル(24px)+サブタイトル(13px) と統計カードの高さの大きい方
	const int titleH = ScaleView(32);
	const int subH = ScaleView(20);
	const int headerTextH = titleH + ScaleView(4) + subH;
	// カード高さは描画時に実測するが、ここでは下限として見積もる。
	// (統計カードの実測高さは Paint 内で再計算され、カードが入りすぎないよう
	//  テーブルの位置はこの見積りから決める)
	const int cardEstimateH = ScaleView(8) * 2 + ScaleView(18) + ScaleView(4) + ScaleView(28);
	const int headerH = MaxI(headerTextH, cardEstimateH);
	out.headerBlock = { client.left + pad, client.top + topPad,
						client.right - pad, client.top + topPad + headerH };

	// テーブルカード
	const int tableTop = out.headerBlock.bottom + gapHeaderTable;
	const int tableBottom = client.bottom - bottomPad;
	if (tableBottom > tableTop)
	{
		out.tableCard = { client.left + pad, tableTop, client.right - pad, tableBottom };
		const int tableHeaderH = ScaleView(36);
		out.tableHeader = out.tableCard;
		out.tableHeader.bottom = MinI(out.tableCard.bottom, out.tableCard.top + tableHeaderH);
		out.rowsArea = out.tableCard;
		out.rowsArea.top = out.tableHeader.bottom;
		out.rowsArea.left += 1;
		out.rowsArea.right -= 1;
		out.rowsArea.bottom -= 1;
	}
	// 列幅: パディングと列間隔(8px)を除いた幅を重みで配分する
	RECT inner = out.tableCard;
	inner.left += out.tablePad;
	inner.right -= out.tablePad;
	const int gap = ScaleView(8);
	const int avail = (inner.right - inner.left) - gap * (COLUMN_COUNT - 1);
	if (avail > 0)
	{
		int used = 0;
		for (int i = 0; i < COLUMN_COUNT; i++)
		{
			int w = 0;
			if (i < COLUMN_COUNT - 1)
			{
				w = static_cast<int>(static_cast<double>(avail) * COLUMN_WEIGHTS[i] / COLUMN_WEIGHT_SUM);
				if (w < 1)
					w = 1;
			}
			else
			{
				w = avail - used;	// 残りを最後の列に寄せ、合計をぴったりにする
				if (w < 1)
					w = 1;
			}
			out.colX[i] = inner.left + used + (i > 0 ? gap : 0);
			out.colW[i] = w;
			used += w + gap;
		}
	}
	else
	{
		for (int i = 0; i < COLUMN_COUNT; i++)
		{
			out.colX[i] = inner.left;
			out.colW[i] = 0;
		}
	}
}

static int RowsContentHeight(const Layout &lay)
{
	return static_cast<int>(s_rows.size()) * lay.rowHeight;
}

// ---------------------------------------------------------------------------
// GDI+ 描画ヘルパー
// ---------------------------------------------------------------------------
static Gdiplus::Color ColorFromCOLORREF(COLORREF c)
{
	return Gdiplus::Color(GetRValue(c), GetGValue(c), GetBValue(c));
}

static Gdiplus::GraphicsPath *MakeRoundRectPath(const RECT &rc, int radius)
{
	if (radius < 0)
		radius = 0;
	Gdiplus::GraphicsPath *path = new Gdiplus::GraphicsPath();
	const float x = static_cast<float>(rc.left);
	const float y = static_cast<float>(rc.top);
	const float w = static_cast<float>(rc.right - rc.left);
	const float h = static_cast<float>(rc.bottom - rc.top);
	if (w <= 0.0f || h <= 0.0f)
		return path;
	if (radius == 0)
	{
		path->AddRectangle(Gdiplus::RectF(x, y, w, h));
		return path;
	}
	const float d = static_cast<float>(radius * 2);
	path->AddArc(x, y, d, d, 180.0f, 90.0f);
	path->AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
	path->AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
	path->AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
	path->CloseFigure();
	return path;
}

// 角丸カード(白地+1pxボーダー)。GDI+ が使えない場合は長方形で描く
static void DrawCardGdi(HDC hDc, const RECT &rc, COLORREF fill, COLORREF border);

static void DrawCard(HDC hDc, Gdiplus::Graphics *graphics, const RECT &rc, int radius, COLORREF fill, COLORREF border)
{
	if (rc.right <= rc.left || rc.bottom <= rc.top)
		return;
	if (graphics != NULL)
	{
		Gdiplus::GraphicsPath *path = MakeRoundRectPath(rc, radius);
		{
			Gdiplus::SolidBrush brush(ColorFromCOLORREF(fill));
			graphics->FillPath(&brush, path);
		}
		{
			Gdiplus::Pen pen(ColorFromCOLORREF(border), 1.0f);
			graphics->DrawPath(&pen, path);
		}
		delete path;
		graphics->Flush(Gdiplus::FlushIntentionSync);
	}
	else
		DrawCardGdi(hDc, rc, fill, border);
}
static void DrawCardGdi(HDC hDc, const RECT &rc, COLORREF fill, COLORREF border)
{
	if (rc.right <= rc.left || rc.bottom <= rc.top)
		return;
	HBRUSH brush = ::CreateSolidBrush(fill);
	::FillRect(hDc, &rc, brush);
	::DeleteObject(brush);
	HPEN pen = ::CreatePen(PS_SOLID, 1, border);
	HPEN oldPen = static_cast<HPEN>(::SelectObject(hDc, pen));
	::MoveToEx(hDc, rc.right - 1, rc.top, NULL);
	::LineTo(hDc, rc.left, rc.top);
	::LineTo(hDc, rc.left, rc.bottom - 1);
	::LineTo(hDc, rc.right - 1, rc.bottom - 1);
	::LineTo(hDc, rc.right - 1, rc.top);
	::SelectObject(hDc, oldPen);
	::DeleteObject(pen);
}

// ---------------------------------------------------------------------------
// スクロール
// ---------------------------------------------------------------------------
static int ClampScroll(const Layout &lay, int pos)
{
	const int maxPos = MaxI(0, RowsContentHeight(lay) - (lay.rowsArea.bottom - lay.rowsArea.top));
	return MaxI(0, MinI(pos, maxPos));
}

static void UpdateScrollInfo()
{
	if (s_hView == NULL || !::IsWindow(s_hView))
		return;
	RECT client = { 0, 0, 0, 0 };
	::GetClientRect(s_hView, &client);
	Layout lay;
	ComputeLayout(client, lay);
	if (lay.rowsArea.bottom <= lay.rowsArea.top || lay.rowHeight <= 0)
	{
		s_scrollPos = 0;
		return;
	}
	s_scrollPos = ClampScroll(lay, s_scrollPos);
	SCROLLINFO si = {};
	si.cbSize = sizeof(si);
	si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
	si.nMin = 0;
	si.nMax = MaxI(0, RowsContentHeight(lay) - 1);
	si.nPage = lay.rowsArea.bottom - lay.rowsArea.top;
	si.nPos = s_scrollPos;
	::SetScrollInfo(s_hView, SB_VERT, &si, TRUE);
}

static void ScrollTo(int newPos)
{
	if (s_hView == NULL || !::IsWindow(s_hView))
		return;
	RECT client = { 0, 0, 0, 0 };
	::GetClientRect(s_hView, &client);
	Layout lay;
	ComputeLayout(client, lay);
	if (lay.rowsArea.bottom <= lay.rowsArea.top || lay.rowHeight <= 0)
		return;
	newPos = ClampScroll(lay, newPos);
	if (newPos == s_scrollPos)
		return;
	s_scrollPos = newPos;
	SCROLLINFO si = {};
	si.cbSize = sizeof(si);
	si.fMask = SIF_POS;
	si.nPos = s_scrollPos;
	::SetScrollInfo(s_hView, SB_VERT, &si, TRUE);
	::InvalidateRect(s_hView, NULL, FALSE);
}

// ---------------------------------------------------------------------------
// 描画
// ---------------------------------------------------------------------------
static void PaintView(HWND hWnd, HDC hDc)
{
	RECT client = { 0, 0, 0, 0 };
	::GetClientRect(hWnd, &client);
	if (client.right <= client.left || client.bottom <= client.top)
		return;

	Layout lay;
	ComputeLayout(client, lay);

	// 2重バッファ
	HDC memDc = ::CreateCompatibleDC(hDc);
	HBITMAP memBmp = NULL;
	HBITMAP oldBmp = NULL;
	if (memDc != NULL)
	{
		memBmp = ::CreateCompatibleBitmap(hDc, client.right - client.left, client.bottom - client.top);
		if (memBmp != NULL)
			oldBmp = static_cast<HBITMAP>(::SelectObject(memDc, memBmp));
	}

	HDC drawDc = (memDc != NULL && memBmp != NULL) ? memDc : hDc;
	{
		HBRUSH bg = ::CreateSolidBrush(COL_BG);
		::FillRect(drawDc, &client, bg);
		::DeleteObject(bg);
	}

	Gdiplus::Graphics *graphics = NULL;
	if (s_gdiplusReady && memDc != NULL && memBmp != NULL)
	{
		graphics = new Gdiplus::Graphics(memDc);
		graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		graphics->SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
	}

	// ---- ヘッダー(タイトル/サブタイトル) ----
	const int titleLeft = lay.headerBlock.left;
	const int titleTop = lay.headerBlock.top;
	RECT titleRect = { titleLeft, titleTop, lay.headerBlock.right, titleTop + ScaleView(32) };
	DrawSingleLine(drawDc, FontPx(24, FW_BOLD), COL_TEXT, L"接続中のクライアント", titleRect, DT_LEFT);
	RECT subRect = { titleLeft, titleTop + ScaleView(32) + ScaleView(4),
					 lay.headerBlock.right, titleTop + ScaleView(32) + ScaleView(4) + ScaleView(20) };
	std::wstring subText = L"ポート " + Widen(g_Port) + L" で待ち受け中";
	DrawSingleLine(drawDc, FontPx(13, FW_NORMAL), COL_SECONDARY, subText, subRect, DT_LEFT);

	// ---- 統計カード(右寄せ) ----
	{
		const int cardPadH = ScaleView(20);
		const int cardPadV = ScaleView(8);
		const int labelGap = ScaleView(4);
		const int radius = ScaleView(8);
		HFONT labelFont = FontPx(12, FW_NORMAL);
		HFONT valueFont = FontPx(22, FW_BOLD);

		struct StatCard { std::wstring label; std::wstring value; RECT rect; };
		StatCard cards[2];
		cards[0].label = L"接続";
		cards[0].value = std::to_wstring(static_cast<long long>(s_rows.size()));
		cards[1].label = L"使用中チューナー";
		cards[1].value = std::to_wstring(static_cast<long long>(s_tunerUsed)) + L" / " +
						 std::to_wstring(static_cast<long long>(s_tunerTotal));
		const int cardHeight = cardPadV * 2 + ScaleView(18) + labelGap + ScaleView(28);
		const int cardTop = lay.headerBlock.top;
		int x = lay.headerBlock.right;
		for (int i = 1; i >= 0; i--)
		{
			SIZE lw = MeasureText(drawDc, labelFont, cards[i].label);
			SIZE vw = MeasureText(drawDc, valueFont, cards[i].value);
			int w = MaxI(lw.cx, vw.cx) + cardPadH * 2;
			if (w < 1)
				w = 1;
			x -= w;
			cards[i].rect = { x, cardTop, x + w, cardTop + cardHeight };
			x -= ScaleView(8);	// カード間の間隔
		}
		for (int i = 0; i < 2; i++)
		{
			RECT rc = cards[i].rect;
			if (graphics != NULL)
				DrawCard(drawDc, graphics, rc, radius, COL_WHITE, COL_CARD_BORDER);
			else
				DrawCardGdi(drawDc, rc, COL_WHITE, COL_CARD_BORDER);
			int ty = rc.top + cardPadV;
			RECT labelRect = { rc.left + cardPadH, ty, rc.right - cardPadH, ty + ScaleView(18) };
			DrawSingleLine(drawDc, labelFont, COL_SECONDARY, cards[i].label, labelRect, DT_LEFT);
			ty += ScaleView(18) + labelGap;
			RECT valueRect = { rc.left + cardPadH, ty, rc.right - cardPadH, ty + ScaleView(28) };
			DrawSingleLine(drawDc, valueFont, COL_TEXT, cards[i].value, valueRect, DT_LEFT);
		}
	}

	// ---- テーブルカード ----
	if (lay.tableCard.right > lay.tableCard.left && lay.tableCard.bottom > lay.tableCard.top)
	{
		if (graphics != NULL)
			DrawCard(drawDc, graphics, lay.tableCard, ScaleView(8), COL_WHITE, COL_CARD_BORDER);
		else
			DrawCardGdi(drawDc, lay.tableCard, COL_WHITE, COL_CARD_BORDER);

		// ヘッダー行
		HFONT headerFont = FontPx(12, FW_NORMAL);
		for (int i = 0; i < COLUMN_COUNT; i++)
		{
			if (lay.colW[i] <= 0)
				continue;
			RECT rc = { lay.colX[i], lay.tableHeader.top, lay.colX[i] + lay.colW[i], lay.tableHeader.bottom };
						DrawSingleLine(drawDc, headerFont, COL_SECONDARY, COLUMN_TITLES[i], rc, DT_LEFT);
		}
		// ヘッダー下の区切り線
		if (lay.tableHeader.bottom > lay.tableHeader.top)
		{
			HPEN pen = ::CreatePen(PS_SOLID, 1, COL_CARD_BORDER);
			HPEN oldPen = static_cast<HPEN>(::SelectObject(drawDc, pen));
			::MoveToEx(drawDc, lay.tableCard.left, lay.tableHeader.bottom - 1, NULL);
			::LineTo(drawDc, lay.tableCard.right - 1, lay.tableHeader.bottom - 1);
			::SelectObject(drawDc, oldPen);
			::DeleteObject(pen);
		}

		// ---- 行 ----
		if (lay.rowsArea.bottom > lay.rowsArea.top && lay.rowHeight > 0)
		{
			if (s_rows.empty())
			{
				RECT rc = lay.rowsArea;
				DrawSingleLine(drawDc, FontPx(13, FW_NORMAL), COL_SECONDARY,
					L"接続中のクライアントはありません", rc, DT_CENTER);
			}
			else
			{
				HRGN clip = ::CreateRectRgn(lay.rowsArea.left, lay.rowsArea.top,
											lay.rowsArea.right, lay.rowsArea.bottom);
				if (clip != NULL)
					::SelectClipRgn(drawDc, clip);
				const int firstIndex = s_scrollPos / lay.rowHeight;
				int rowTop = lay.rowsArea.top - (s_scrollPos % lay.rowHeight);
				for (int idx = firstIndex; idx < static_cast<int>(s_rows.size()) && rowTop < lay.rowsArea.bottom; idx++, rowTop += lay.rowHeight)
				{
					const RowData &row = s_rows[idx];
					if (rowTop + lay.rowHeight <= lay.rowsArea.top)
						continue;
					// ホバー背景
					if (idx == s_hoverRow)
					{
						RECT hover = { lay.tableCard.left, rowTop, lay.tableCard.right, rowTop + lay.rowHeight };
						HBRUSH brush = ::CreateSolidBrush(COL_HOVER);
						::FillRect(drawDc, &hover, brush);
						::DeleteObject(brush);
					}
					// 区切り線(行の下端)
					HPEN pen = ::CreatePen(PS_SOLID, 1, COL_SEPARATOR);
					HPEN oldPen = static_cast<HPEN>(::SelectObject(drawDc, pen));
					::MoveToEx(drawDc, lay.tableCard.left, rowTop + lay.rowHeight - 1, NULL);
					::LineTo(drawDc, lay.tableCard.right - 1, rowTop + lay.rowHeight - 1);
					::SelectObject(drawDc, oldPen);
					::DeleteObject(pen);

					// クライアント: ホスト名(14px medium) over アドレス:ポート(12px)
					{
						const int line1H = ScaleView(20);
						const int line2H = ScaleView(16);
						const int totalH = line1H + line2H;
						const int cellTop = rowTop + MaxI(0, (lay.rowHeight - totalH) / 2);
						RECT r1 = { lay.colX[0], cellTop, lay.colX[0] + lay.colW[0], cellTop + line1H };
						DrawSingleLine(drawDc, FontPx(14, FW_SEMIBOLD), COL_TEXT, row.host, r1, DT_LEFT);
						RECT r2 = { lay.colX[0], cellTop + line1H, lay.colX[0] + lay.colW[0], cellTop + totalH };
						DrawSingleLine(drawDc, FontPx(12, FW_NORMAL), COL_SECONDARY, row.address, r2, DT_LEFT);
					}
					// グループ
					if (lay.colW[1] > 0)
					{
						RECT rc = { lay.colX[1], rowTop, lay.colX[1] + lay.colW[1], rowTop + lay.rowHeight };
						DrawSingleLine(drawDc, FontPx(14, FW_NORMAL), COL_TEXT, row.group, rc, DT_LEFT);
					}
					// チャンネル
					if (lay.colW[2] > 0)
					{
						RECT rc = { lay.colX[2], rowTop, lay.colX[2] + lay.colW[2], rowTop + lay.rowHeight };
						if (row.tuned)
							DrawSingleLine(drawDc, FontPx(14, FW_BOLD), COL_TEXT, row.channel, rc, DT_LEFT);
						else
							DrawSingleLine(drawDc, FontPx(14, FW_NORMAL), COL_SECONDARY, row.channel, rc, DT_LEFT);
					}
					// Space / Ch
					if (lay.colW[3] > 0)
					{
						RECT rc = { lay.colX[3], rowTop, lay.colX[3] + lay.colW[3], rowTop + lay.rowHeight };
						DrawSingleLine(drawDc, FontPx(14, FW_NORMAL),
							row.tuned ? COL_TEXT : COL_SECONDARY, row.spaceCh, rc, DT_LEFT);
					}
					// 優先度: 数値 or 「排他」ピル
					if (lay.colW[4] > 0)
					{
						if (row.exclusive)
						{
							HFONT pillFont = FontPx(12, FW_BOLD);
							SIZE ts = MeasureText(drawDc, pillFont, L"排他");
							const int pillH = ScaleView(22);
							const int pillW = ts.cx + ScaleView(16);
							RECT pill = { lay.colX[4],
										  rowTop + MaxI(0, (lay.rowHeight - pillH) / 2),
										  lay.colX[4] + pillW, rowTop + MaxI(0, (lay.rowHeight - pillH) / 2) + pillH };
							if (graphics != NULL)
							{
								Gdiplus::GraphicsPath *path = MakeRoundRectPath(pill, pillH / 2);
								Gdiplus::SolidBrush brush(ColorFromCOLORREF(COL_PILL_BG));
								graphics->FillPath(&brush, path);
								delete path;
								graphics->Flush(Gdiplus::FlushIntentionSync);
							}
							else
							{
								HBRUSH brush = ::CreateSolidBrush(COL_PILL_BG);
								::FillRect(drawDc, &pill, brush);
								::DeleteObject(brush);
							}
							DrawSingleLine(drawDc, pillFont, COL_PILL_TEXT, L"排他", pill, DT_CENTER);
						}
						else
						{
							RECT rc = { lay.colX[4], rowTop, lay.colX[4] + lay.colW[4], rowTop + lay.rowHeight };
							DrawSingleLine(drawDc, FontPx(14, FW_NORMAL), COL_TEXT,
								std::to_wstring(row.priority), rc, DT_LEFT);
						}
					}
					// BonDriver(ファイル名のみ、13px、#444444)
					if (lay.colW[5] > 0)
					{
						RECT rc = { lay.colX[5], rowTop, lay.colX[5] + lay.colW[5], rowTop + lay.rowHeight };
						DrawSingleLine(drawDc, FontPx(13, FW_NORMAL), COL_DRIVER, row.driver, rc, DT_LEFT);
					}
					// 監視値: 信号 / 受信Mbps / 送信ドロップ / 破棄
					{
						static const std::wstring *const cells[4] = { &row.signal, &row.rxMbps,
							nullptr, nullptr };
						for (int ci = 0; ci < 4; ci++)
						{
							if (lay.colW[6 + ci] <= 0)
								continue;
							RECT rc = { lay.colX[6 + ci], rowTop, lay.colX[6 + ci] + lay.colW[6 + ci], rowTop + lay.rowHeight };
							if (ci < 2)
								DrawSingleLine(drawDc, FontPx(13, FW_NORMAL), COL_TEXT, *cells[ci], rc, DT_LEFT);
							else if (ci == 2)
								DrawSingleLine(drawDc, FontPx(13, FW_NORMAL), COL_TEXT, std::to_wstring(row.sendDrop), rc, DT_LEFT);
							else
								DrawSingleLine(drawDc, FontPx(13, FW_NORMAL), COL_TEXT, std::to_wstring(row.discard), rc, DT_LEFT);
						}
					}
				}
				if (clip != NULL)
				{
					::SelectClipRgn(drawDc, NULL);
					::DeleteObject(clip);
				}
			}
		}
	}

	if (graphics != NULL)
		delete graphics;
	if (memDc != NULL && memBmp != NULL)
	{
		::BitBlt(hDc, 0, 0, client.right - client.left, client.bottom - client.top, memDc, 0, 0, SRCCOPY);
		::SelectObject(memDc, oldBmp);
		::DeleteObject(memBmp);
		::DeleteDC(memDc);
	}
	else if (memDc != NULL)
		::DeleteDC(memDc);
}

// ---------------------------------------------------------------------------
// ビューのウィンドウプロシージャ
// ---------------------------------------------------------------------------
static LRESULT CALLBACK ViewWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		if (::BeginPaint(hWnd, &ps))
		{
			PaintView(hWnd, ps.hdc);
			::EndPaint(hWnd, &ps);
		}
		return 0;
	}
	case WM_SIZE:
		if (wParam != SIZE_MINIMIZED)
		{
			UpdateScrollInfo();
			::InvalidateRect(hWnd, NULL, FALSE);
		}
		return 0;
	case WM_VSCROLL:
	{
		RECT client = { 0, 0, 0, 0 };
		::GetClientRect(hWnd, &client);
		Layout lay;
		ComputeLayout(client, lay);
		if (lay.rowsArea.bottom <= lay.rowsArea.top || lay.rowHeight <= 0)
			break;
		const int viewportH = lay.rowsArea.bottom - lay.rowsArea.top;
		int newPos = s_scrollPos;
		switch (LOWORD(wParam))
		{
		case SB_LINEUP: newPos -= lay.rowHeight; break;
		case SB_LINEDOWN: newPos += lay.rowHeight; break;
		case SB_PAGEUP: newPos -= viewportH; break;
		case SB_PAGEDOWN: newPos += viewportH; break;
		case SB_THUMBTRACK:
		case SB_THUMBPOSITION:
		{
			SCROLLINFO si = {};
			si.cbSize = sizeof(si);
			si.fMask = SIF_TRACKPOS;
			if (::GetScrollInfo(hWnd, SB_VERT, &si))
				newPos = si.nTrackPos;
			break;
		}
		case SB_TOP: newPos = 0; break;
		case SB_BOTTOM: newPos = RowsContentHeight(lay); break;
		default: break;
		}
		ScrollTo(newPos);
		return 0;
	}
	case WM_MOUSEWHEEL:
	{
		RECT client = { 0, 0, 0, 0 };
		::GetClientRect(hWnd, &client);
		Layout lay;
		ComputeLayout(client, lay);
		if (lay.rowsArea.bottom <= lay.rowsArea.top || lay.rowHeight <= 0)
			break;
		const int delta = static_cast<short>(HIWORD(wParam));
		// 1 ノッチ(120)あたり 3 行分ずらす
		const int pixels = static_cast<int>(std::round(
			-(static_cast<double>(delta) / static_cast<double>(WHEEL_DELTA)) * 3.0 * lay.rowHeight));
		ScrollTo(s_scrollPos + pixels);
		return 0;
	}
	case WM_LBUTTONDOWN:
		::SetFocus(hWnd);
		return 0;
	case WM_MOUSEMOVE:
	{
		const int mx = static_cast<short>(LOWORD(lParam));
		const int my = static_cast<short>(HIWORD(lParam));
		// 次の WM_MOUSELEAVE を受け取る準備をする
		TRACKMOUSEEVENT tme = {};
		tme.cbSize = sizeof(tme);
		tme.dwFlags = TME_LEAVE;
		tme.hwndTrack = hWnd;
		::TrackMouseEvent(&tme);
		RECT client = { 0, 0, 0, 0 };
		::GetClientRect(hWnd, &client);
		Layout lay;
		ComputeLayout(client, lay);
		int hover = -1;
		if (lay.rowsArea.bottom > lay.rowsArea.top && lay.rowHeight > 0 &&
			my >= lay.rowsArea.top && my < lay.rowsArea.bottom)
		{
			hover = (s_scrollPos + (my - lay.rowsArea.top)) / lay.rowHeight;
			if (hover >= static_cast<int>(s_rows.size()))
				hover = -1;
		}
		if (hover != s_hoverRow)
		{
			s_hoverRow = hover;
			::InvalidateRect(hWnd, NULL, FALSE);
		}
		return 0;
	}
	case WM_MOUSELEAVE:
		if (s_hoverRow != -1)
		{
			s_hoverRow = -1;
			::InvalidateRect(hWnd, NULL, FALSE);
		}
		return 0;
	default:
		break;
	}
	return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// 公開インターフェース(BonDriverProxyEx.cpp の WndProc から呼ばれる)
// ---------------------------------------------------------------------------
static void Refresh(HWND hWnd);

static void Create(HWND hWnd, HINSTANCE hInstance)
{
	s_hParent = hWnd;
	s_hInstance = hInstance;

	// システムの UI フォントを使う
	NONCLIENTMETRICSW ncm = {};
	ncm.cbSize = sizeof(ncm);
	if (::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0) && ncm.lfMessageFont.lfFaceName[0] != L'\0')
	{
		::lstrcpynW(s_faceName, ncm.lfMessageFont.lfFaceName, LF_FACESIZE);
		s_faceNameValid = TRUE;
	}

	Gdiplus::GdiplusStartupInput startupInput;
	if (Gdiplus::GdiplusStartup(&s_gdiplusToken, &startupInput, NULL) == Gdiplus::Ok)
		s_gdiplusReady = TRUE;

	if (!s_classRegistered)
	{
		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof(wc);
		wc.style = 0;
		wc.lpfnWndProc = ViewWndProc;
		wc.hInstance = hInstance;
		wc.hCursor = ::LoadCursorW(NULL, IDC_ARROW);
		wc.hbrBackground = NULL;
		wc.lpszClassName = VIEW_CLASS_NAME;
		if (::RegisterClassExW(&wc) != 0)
			s_classRegistered = TRUE;
	}

	if (s_classRegistered && s_hView == NULL)
	{
		s_hView = ::CreateWindowExW(0, VIEW_CLASS_NAME, L"",
			WS_CHILD | WS_VISIBLE | WS_VSCROLL, 0, 0, 0, 0, hWnd, NULL, hInstance, NULL);
	}
	if (s_hView != NULL)
	{
		RECT parentRect = { 0, 0, 0, 0 };
		::GetClientRect(hWnd, &parentRect);
		::MoveWindow(s_hView, 0, 0, parentRect.right - parentRect.left, parentRect.bottom - parentRect.top, TRUE);
	}

	// 初期ウィンドウサイズ(論理ピクセル)
	::SetWindowPos(hWnd, NULL, 0, 0, Scale(hWnd, 1000), Scale(hWnd, 600),
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	::SetTimer(hWnd, TIMER_ID, 1000, NULL);
	Refresh(hWnd);
}

static void Destroy(HWND hWnd)
{
	::KillTimer(hWnd, TIMER_ID);
	if (s_hView != NULL && ::IsWindow(s_hView))
		::DestroyWindow(s_hView);
	s_hView = NULL;
	s_hParent = NULL;
	s_rows.clear();
	s_scrollPos = 0;
	s_hoverRow = -1;
	for (auto &kv : s_fonts)
		::DeleteObject(kv.second);
	s_fonts.clear();
	if (s_classRegistered)
	{
		::UnregisterClassW(VIEW_CLASS_NAME, s_hInstance);
		s_classRegistered = FALSE;
	}
	if (s_gdiplusReady)
	{
		Gdiplus::GdiplusShutdown(s_gdiplusToken);
		s_gdiplusReady = FALSE;
		s_gdiplusToken = 0;
	}
}

// 1秒ごとの WM_TIMER / WM_PAINT から呼ばれる。データが変わった時だけ再描画する
static void Refresh(HWND hWnd)
{
	if (s_hView == NULL || !::IsWindow(s_hView) || !::IsWindowVisible(hWnd))
		return;
	int tunerUsed = 0;
	int tunerTotal = 0;
	std::vector<RowData> rows = Collect(tunerUsed, tunerTotal);

	std::wstring title = std::wstring(g_szAppName) + L" - 接続 " +
		std::to_wstring(static_cast<long long>(rows.size())) + L" 件";
	wchar_t current[MAX_PATH + 32] = { 0 };
	::GetWindowTextW(hWnd, current, MAX_PATH + 32);
	if (title != current)
		::SetWindowTextW(hWnd, title.c_str());

	bool changed = (tunerUsed != s_tunerUsed) || (tunerTotal != s_tunerTotal) ||
		(rows.size() != s_rows.size());
	if (!changed)
	{
		for (size_t i = 0; i < rows.size(); i++)
		{
			if (!(rows[i] == s_rows[i]))
			{
				changed = true;
				break;
			}
		}
	}
	if (!changed)
		return;
	s_rows = rows;
	s_tunerUsed = tunerUsed;
	s_tunerTotal = tunerTotal;
	if (s_hoverRow >= static_cast<int>(s_rows.size()))
		s_hoverRow = -1;
	UpdateScrollInfo();	// 行が減った場合にスクロール位置をクランプする
	::InvalidateRect(s_hView, NULL, FALSE);
}

static void Resize(int cx, int cy)
{
	if (s_hView != NULL && ::IsWindow(s_hView))
	{
		::MoveWindow(s_hView, 0, 0, cx, cy, TRUE);
		UpdateScrollInfo();
	}
}

// 旧 ListView 用。不要になったが WndProc から呼ばれるので残す
static BOOL OnNotify(LPARAM /*lParam*/)
{
	return FALSE;
}

}	// namespace MainView

#pragma pop_macro("new")
