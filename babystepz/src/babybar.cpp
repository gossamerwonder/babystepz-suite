#include "babybar.h"
#include "barpacks.h"
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#pragma comment(lib, "comctl32.lib")

#define TIP_MS    450u
#define LOOK_MS   1000u
#define STATE_MS  200u

static BabyBarEnv  g_e;
static BarLayout   g_l;
static std::string g_from;
static BarSeen     g_seen;
static DWORD       g_lookAt, g_stateAt;
static BarBase     g_is[BAR_BUTTONS];
static BarImage    g_done;
static HWND        g_tip;
static std::string g_bubble;
static int         g_overWas = BOARD_BACK; static DWORD g_overSince;
static bool        g_quiet;

static bool choose(std::string *why)
{
	std::string pick, name, from, log, bad; BarLayout l;
	g_seen.clear();
	pick = barpack_named(g_e.gameDir, BARPACK_FILE, &g_seen);
	name = pick.empty() ? barpack_named(g_e.gameDir, "skin.txt", &g_seen) : pick == BARPACK_OWN ? "" : pick;
	if (!name.empty()) {
		const bool ok = barpack_load(g_e.gameDir, name, g_e.builtin, &l, &from, &g_seen, &log, &bad);
		if (!log.empty()) g_e.log("baby bar: %s:\n%s", from.c_str(), log.c_str());
		if (ok) { g_l = l; g_from = from; return true; }
		if (!bad.empty()) g_e.log("baby bar: %s cannot be used, so the toy's own is: %s", from.c_str(), bad.c_str());
		else if (!pick.empty()) g_e.log("baby bar: there is no bar in Resource\\Skinz\\%s, so the toy's own is used", name.c_str());
	}
	log.clear(); bad.clear();
	if (!barpack_own(g_e.builtin, &l, &log, &bad)) { *why = "the toy's own layout cannot be used: " + bad; return false; }
	g_l = l; g_from.clear();
	return true;
}
static bool changed(void)
{
	for (const auto &f : g_seen) if (barpack_written(f.first) != f.second) return true;
	return false;
}

static void bubble(HWND bar, const std::string &text, const RECT &at)
{
	TOOLINFOA t; RECT w;
	if (text == g_bubble && (text.empty() || g_tip)) return;
	memset(&t, 0, sizeof(t)); t.cbSize = TTTOOLINFOA_V1_SIZE; t.uFlags = TTF_TRACK | TTF_ABSOLUTE | TTF_TRANSPARENT; t.hwnd = bar; t.uId = 1;
	if (g_tip && !IsWindow(g_tip)) g_tip = NULL;
	if (!g_tip && !text.empty()) {
		INITCOMMONCONTROLSEX c = { sizeof(c), ICC_BAR_CLASSES }; InitCommonControlsEx(&c);
		g_tip = CreateWindowExA(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, bar, NULL, NULL, NULL);
		if (g_tip) { t.lpszText = (LPSTR)""; SendMessageA(g_tip, TTM_ADDTOOLA, 0, (LPARAM)&t); SendMessageA(g_tip, TTM_SETMAXTIPWIDTH, 0, 400); }
	}
	g_bubble = text;
	if (!g_tip) return;
	if (text.empty() || !IsWindowVisible(bar)) { SendMessageA(g_tip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&t); return; }
	t.lpszText = (LPSTR)text.c_str();
	SendMessageA(g_tip, TTM_UPDATETIPTEXTA, 0, (LPARAM)&t);
	GetWindowRect(bar, &w);
	SendMessageA(g_tip, TTM_TRACKPOSITION, 0, MAKELPARAM(w.left + at.left, w.top + at.bottom + 4));
	SendMessageA(g_tip, TTM_TRACKACTIVATE, TRUE, (LPARAM)&t);
}

static std::string tip_of(int b)
{
	char t[160] = "";
	if (g_e.tip && g_e.tip((BarButton)b, t, sizeof(t))) { t[sizeof(t) - 1] = 0; return t; }
	return g_l.b[b].tip;
}
static int button_of(int board)
{
	return board == BOARD_SMILE ? BAR_GOOD : board == BOARD_FROWN ? BAR_BAD : board == BOARD_WINK ? BAR_WINK : board >= BOARD_BUTTON ? board - BOARD_BUTTON : -1;
}

static void plate_size(int *w, int *h) { *w = g_l.bar.w; *h = g_l.bar.h; }
static int plate_hit(int x, int y)
{
	const int b = bar_hit(g_l, x, y);
	if (b < 0) return BOARD_BACK;
	if (b == BAR_TEXT) return BOARD_BOX;
	return b == BAR_GOOD ? BOARD_SMILE : b == BAR_BAD ? BOARD_FROWN : b == BAR_WINK ? BOARD_WINK : BOARD_BUTTON + b;
}

static void draw_text(HDC dc, const BoardView &v)
{
	RECT t = g_l.text; SIZE sz = { 0, 0 }; int len = (int)strlen(v.text), from = 0;
	HFONT f = CreateFontA(-g_l.fontPx, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, g_l.font.c_str());
	HGDIOBJ old = SelectObject(dc, f);
	InflateRect(&t, -3, 0); SetBkMode(dc, TRANSPARENT);
	const UINT how = DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX;
	if (len || v.typing) {
		while (from < len && GetTextExtentPoint32A(dc, v.text + from, len - from, &sz) && sz.cx > t.right - t.left - 2) from++;
		if (from == len) sz.cx = 0;
		SetTextColor(dc, g_l.color);
		if (from < len) DrawTextA(dc, v.text + from, len - from, &t, how);
		if (v.typing && v.caret) { HBRUSH b = CreateSolidBrush(g_l.color); const int x = t.left + sz.cx + (len ? 1 : 0); RECT c = { x, t.top + 3, x + 1, t.bottom - 3 }; FillRect(dc, &c, b); DeleteObject(b); }
	} else {
		SetTextColor(dc, v.talkingTo[0] ? g_l.name : g_l.hint);
		DrawTextA(dc, v.talkingTo[0] ? v.talkingTo : g_l.hintText.c_str(), -1, &t, how | DT_END_ELLIPSIS);
	}
	SelectObject(dc, old); DeleteObject(f);
}

static void plate_paint(HWND h, const BoardView &v)
{
	BarState st[BAR_BUTTONS]; const int over = button_of(v.over), down = button_of(v.down), flash = button_of(v.flash);
	BITMAPINFO bi; void *bits = NULL; HDC screen, dc; HBITMAP bmp; HGDIOBJ old;
	for (int i = 0; i < BAR_BUTTONS; i++) { st[i].base = g_is[i]; st[i].press = i == flash || (i == down && i == over) ? BARPRESS_DOWN : i == over && v.down == BOARD_BACK ? BARPRESS_OVER : BARPRESS_NONE; }
	bar_compose(g_l, st, &g_done);
	memset(&bi, 0, sizeof(bi)); bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = g_done.w; bi.bmiHeader.biHeight = -g_done.h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
	screen = GetDC(NULL); dc = CreateCompatibleDC(screen);
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (bmp) {
		DWORD *px = (DWORD *)bits; const size_t n = g_done.px.size();
		old = SelectObject(dc, bmp);
		memcpy(px, g_done.px.data(), n * 4);
		if (g_l.hasText) { draw_text(dc, v); GdiFlush(); for (size_t i = 0; i < n; i++) px[i] = (px[i] & 0xFFFFFFu) | (g_done.px[i] & 0xFF000000u); }
		g_done.px.assign(px, px + n);
		SIZE size = { g_done.w, g_done.h }; POINT from = { 0, 0 }; BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
		UpdateLayeredWindow(h, screen, NULL, &size, dc, &from, 0, &bf, ULW_ALPHA);
		SelectObject(dc, old); DeleteObject(bmp);
	}
	DeleteDC(dc); ReleaseDC(NULL, screen);
}

static void plate_press(int b) { if (b >= 0 && b < BAR_BUTTONS && g_is[b] != BARBASE_GRAY) { if (board_ui_hwnd()) bubble(board_ui_hwnd(), "", g_l.text); g_quiet = true; g_overWas = BOARD_BUTTON + b; g_e.act((BarButton)b); } }

static bool ask_states(void)
{
	bool other = false;
	for (int i = 0; i < BAR_BUTTONS; i++) { const BarBase is = g_l.b[i].there ? g_e.state((BarButton)i) : BARBASE_GRAY; if (is != g_is[i]) { g_is[i] = is; other = true; } }
	return other;
}

static bool plate_tick(HWND h, const BoardView &v)
{
	const DWORD now = GetTickCount(); bool again = false;
	if (now - g_stateAt >= STATE_MS) { g_stateAt = now; if (g_e.tick) g_e.tick(); again = ask_states(); }
	if (now - g_lookAt >= LOOK_MS) {
		g_lookAt = now;
		if (changed()) {
			std::string why; const BarLayout was = g_l;
			if (choose(&why)) { g_e.log("baby bar: the layout was read again: %s", babybar_from()); ask_states(); board_ui_refresh(); }
			else { g_l = was; g_e.log("baby bar: the layout was not read again: %s", why.c_str()); }
		}
	}
	if (v.over != g_overWas) g_quiet = false;
	if (v.over != g_overWas || v.down != BOARD_BACK) { g_overWas = v.over; g_overSince = now; }
	const int b = button_of(v.over);
	if (v.status[0]) bubble(h, v.status, g_l.hasText ? g_l.text : g_l.b[BAR_GOOD].at);
	else if (b >= 0 && !g_quiet && now - g_overSince >= TIP_MS) bubble(h, tip_of(b), g_l.b[b].at);
	else bubble(h, "", g_l.text);
	return again;
}

bool babybar_init(const BabyBarEnv &e, char *why, unsigned cap)
{
	std::string w;
	g_e = e; g_lookAt = g_stateAt = GetTickCount(); g_bubble.clear(); g_tip = NULL; g_overWas = BOARD_BACK; g_quiet = false;
	if (!choose(&w)) { if (cap) { strncpy(why, w.c_str(), cap - 1); why[cap - 1] = 0; } return false; }
	ask_states();
	return true;
}
const BoardPlate *babybar_plate(void)
{
	static BoardPlate p;
	p.size = plate_size; p.hit = plate_hit; p.paint = plate_paint; p.press = plate_press; p.tick = plate_tick; p.keyX = "baby_bar_x"; p.keyY = "baby_bar_y"; p.start = g_l.place;
	return &p;
}
void babybar_closed(void) { if (g_tip && IsWindow(g_tip)) DestroyWindow(g_tip); g_tip = NULL; g_bubble.clear(); }
bool babybar_button_rect(HWND bar, BarButton b, RECT *r)
{
	RECT w;
	if (!bar || !GetWindowRect(bar, &w)) return false;
	*r = g_l.b[b].at; OffsetRect(r, w.left, w.top);
	return true;
}
const char *babybar_from(void) { return g_from.empty() ? "the toy's own" : g_from.c_str(); }
const BarLayout &babybar_layout(void) { return g_l; }
const BarImage &babybar_painted(void) { return g_done; }
const char *babybar_bubble(void) { return g_bubble.c_str(); }
