#include "profilewin.h"
#include <windowsx.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <algorithm>
#include "petzawin.h"
#include "petza_forms.h"

static PwEnv g_e;
static bool g_ready = false;

bool profilewin_init(const PwEnv &env)
{
	if (!env.inst || !env.owner || !env.store || !env.enabled || !env.setEnabled || !env.log) return false;
	g_e = env; g_ready = true;
	return true;
}

#define ITEM_H      70
#define TEXT_LEFT   70
#define TEXT_RIGHT  20
#define FRAME       50
#define LIGHT_GRAY  0xBFBFBFu

struct Canvas {
	HDC dc = NULL; HBITMAP bmp = NULL; HGDIOBJ was = NULL; DWORD *px = NULL; int w = 0, h = 0;
	Canvas(HDC like, int cw, int ch) {
		BITMAPINFO b; memset(&b, 0, sizeof(b)); w = std::max(cw, 1); h = std::max(ch, 1);
		b.bmiHeader.biSize = sizeof(b.bmiHeader); b.bmiHeader.biWidth = w; b.bmiHeader.biHeight = -h; b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32;
		dc = CreateCompatibleDC(like); bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)&px, NULL, 0);
		if (bmp) { was = SelectObject(dc, bmp); SetBkMode(dc, TRANSPARENT); }
	}
	~Canvas() { if (was) SelectObject(dc, was); if (bmp) DeleteObject(bmp); if (dc) DeleteDC(dc); }
	void set(int x, int y, DWORD c) { if (x >= 0 && y >= 0 && x < w && y < h) px[(size_t)y * w + x] = c; }
	void mix(int x, int y, DWORD c, int a) {
		if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
		DWORD &d = px[(size_t)y * w + x], r = 0;
		for (int i = 0; i < 24; i += 8) r |= (DWORD)((((c >> i & 255) * a + (d >> i & 255) * (255 - a) + 127) / 255)) << i;
		d = r;
	}
	void fill(DWORD c) { std::fill(px, px + (size_t)w * h, c); }
	void shade(int x0, int x1, int top, int height, DWORD c1, DWORD c2) {
		for (int y = std::max(top, 0); y < std::min(top + height, h); y++) for (int x = std::max(x0, 0); x < std::min(x1, w); x++) { px[(size_t)y * w + x] = c1; mix(x, y, c2, (y - top) * 255 / height); }
	}
};

static double from_frame(int x, int y)
{
	const double mid = (FRAME - 1) / 2.0, half = (FRAME - 2) / 2.0 - 5.0; double dx = fabs(x + 0.5 - mid) - half, dy = fabs(y + 0.5 - mid) - half;
	double ox = std::max(dx, 0.0), oy = std::max(dy, 0.0);
	return sqrt(ox * ox + oy * oy) + std::min(std::max(dx, dy), 0.0) - 5.0;
}
static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static void framed_icon(Canvas &c, const PiImage &im, int px, int py, bool shadow)
{
	enum { R = 2, N = FRAME + 4 * R }; int x, y, k, p;
	if (shadow) {
		static double a[N][N], b[N][N];
		for (y = 0; y < N; y++) for (x = 0; x < N; x++) a[y][x] = x >= 2 * R && y >= 2 * R && x < 2 * R + FRAME && y < 2 * R + FRAME ? clamp01(0.5 - from_frame(x - 2 * R, y - 2 * R)) : 0;
		for (p = 0; p < 2; p++) {
			for (y = 0; y < N; y++) for (x = 0; x < N; x++) { b[y][x] = 0; for (k = -R; k <= R; k++) if (x + k >= 0 && x + k < N) b[y][x] += a[y][x + k] / (2 * R + 1); }
			for (y = 0; y < N; y++) for (x = 0; x < N; x++) { a[y][x] = 0; for (k = -R; k <= R; k++) if (y + k >= 0 && y + k < N) a[y][x] += b[y + k][x] / (2 * R + 1); }
		}
		for (y = 0; y < N; y++) for (x = 0; x < N; x++) c.mix(px + x - 2 * R + 2, py + y - 2 * R + 2, 0, (int)(a[y][x] * 255 + 0.5));
	}
	for (y = 0; y < FRAME; y++) for (x = 0; x < FRAME; x++) {
		double d = from_frame(x, y);
		c.mix(px + x, py + y, x < im.w && y < im.h ? im.px[(size_t)y * im.w + x] : 0xFFFFFFu, (int)(clamp01(0.5 - d) * 255 + 0.5));
		c.mix(px + x, py + y, 0, (int)(clamp01(1.0 - fabs(d)) * 200 + 0.5));
	}
}

static HFONT arial(int points, bool bold) { return CreateFontW(-MulDiv(points, 96, 72), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Arial"); }
static int wide_of(HDC dc, const std::wstring &s) { SIZE z = { 0, 0 }; GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &z); return z.cx; }
static int words(HDC dc, std::wstring t, int left, int top, int right, int bottom)
{
	SIZE z; int y = top, high;
	GetTextExtentPoint32W(dc, L" ", 1, &z); high = z.cy;
	while (!t.empty()) {
		size_t n = 1, gap = 0;
		while (n <= t.size() && wide_of(dc, t.substr(0, n)) < right - left) { if (t[n - 1] == L'-' || t[n - 1] == L' ') gap = n; n++; }
		if (n > t.size()) { TextOutW(dc, left, y, t.c_str(), (int)t.size()); t.clear(); }
		else if (y + high * 2 > bottom) {
			while (n > 1 && wide_of(dc, t.substr(0, n) + L"...") >= right - left) n--;
			t = t.substr(0, n) + L"..."; TextOutW(dc, left, y, t.c_str(), (int)t.size()); t.clear();
		} else if (!gap) {
			while (n > 1 && wide_of(dc, t.substr(0, n) + L"-") > right - left) n--;
			std::wstring l = t.substr(0, n) + L"-"; TextOutW(dc, left, y, l.c_str(), (int)l.size()); t = t.substr(n);
		} else { TextOutW(dc, left, y, t.c_str(), (int)gap - 1); t = t.substr(gap); }
		if (!t.empty()) y += high;
	}
	return y + high;
}

std::wstring profilewin_line(const ProfileStore &s, int i, bool current)
{
	std::vector<std::wstring> b = ps_babies(s, i); std::wstring t; wchar_t n[16];
	if (current && i == ps_active(s)) t = PZW_LIST_CURRENT;
	if (b.empty()) return t + PZW_LIST_NONE;
	_snwprintf(n, 16, L"%d", (int)b.size()); t += n; t += b.size() > 1 ? PZW_LIST_BABIES : PZW_LIST_BABY;
	for (size_t k = 0; k < b.size(); k++) t += (k ? L", " : L"") + b[k];
	return t;
}

struct List { int sel = -1, scroll = 0; bool current = false; std::vector<std::wstring> lines; };

static void list_read(List &l) { l.lines.clear(); for (size_t i = 0; i < g_e.store->list.size(); i++) l.lines.push_back(profilewin_line(*g_e.store, (int)i, l.current)); }
static void list_bar(HWND h, List &l)
{
	SCROLLINFO s; memset(&s, 0, sizeof(s)); s.cbSize = sizeof(s); s.fMask = SIF_ALL | SIF_DISABLENOSCROLL;
	s.nMax = std::max((int)g_e.store->list.size() * ITEM_H, ITEM_H); s.nPage = ITEM_H; s.nPos = l.scroll;
	SetScrollInfo(h, SB_VERT, &s, TRUE); l.scroll = GetScrollPos(h, SB_VERT);
}
static void list_scroll(HWND h, List &l, int to)
{
	int most = std::max((int)g_e.store->list.size() * ITEM_H, ITEM_H) - ITEM_H + 1;
	l.scroll = std::min(std::max(to, 0), most); list_bar(h, l); InvalidateRect(h, NULL, FALSE);
}
static bool list_select(HWND h, List &l, int i)
{
	int n = (int)g_e.store->list.size(); i = std::min(std::max(i, 0), n - 1);
	if (i == l.sel) return false;
	l.sel = i; InvalidateRect(h, NULL, FALSE);
	return true;
}
static void list_paint(HWND h, const List &l)
{
	PAINTSTRUCT ps; RECT r; HDC dc = BeginPaint(h, &ps); bool on = IsWindowEnabled(h) != 0; HFONT big = arial(9, true), plain = arial(8, false); HGDIOBJ was;
	GetClientRect(h, &r);
	{
		Canvas c(dc, r.right, r.bottom); const int right = r.right + GetSystemMetrics(SM_CXVSCROLL) - TEXT_RIGHT;
		if (c.px) {
			c.fill(on ? 0xFFFFFFu : 0xF0F0F0u); was = SelectObject(c.dc, big); SetTextColor(c.dc, 0);
			for (int i = 0; i < (int)g_e.store->list.size(); i++) {
				const Profile &p = g_e.store->list[i]; int top = i * ITEM_H - l.scroll, y;
				if (top >= c.h || top + ITEM_H <= 0) continue;
				GdiFlush();
				if (i == l.sel) {
					c.shade(0, c.w, top, ITEM_H, on ? 0xDCDCFFu : 0xF5F5F5u, on ? 0xB4B4FFu : 0xAFAFAFu);
					for (int x = 0; x < c.w; x++) c.set(x, top + ITEM_H - 1, LIGHT_GRAY);
				} else for (int x = 0; x < c.w; x++) c.set(x, top + ITEM_H - 1, x & 1 ? 0xFFFFFFu : LIGHT_GRAY);
				SelectObject(c.dc, big); words(c.dc, p.name, TEXT_LEFT, top + 5, right, -1000);
				SelectObject(c.dc, plain);
				y = p.description.empty() ? top + 20 : words(c.dc, p.description, TEXT_LEFT, top + 20, right, top + ITEM_H - 30);
				words(c.dc, i < (int)l.lines.size() ? l.lines[i] : L"", TEXT_LEFT, y + 2, right, top + ITEM_H - 2);
				GdiFlush();
				if (!p.icon.empty()) framed_icon(c, p.icon, 7, top + 7, i == l.sel && on);
			}
			SelectObject(c.dc, was);
			BitBlt(dc, 0, 0, r.right, r.bottom, c.dc, 0, 0, SRCCOPY);
		}
	}
	DeleteObject(big); DeleteObject(plain);
	EndPaint(h, &ps);
}
static bool list_message(List &l, HWND h, UINT m, WPARAM a, LPARAM b, LRESULT *r, bool *changed, bool *chosen)
{
	*r = 0;
	switch (m) {
	case WM_ERASEBKGND: *r = 1; return true;
	case WM_PAINT:      list_paint(h, l); return true;
	case WM_ENABLE:     InvalidateRect(h, NULL, FALSE); return true;
	case WM_SIZE:       list_bar(h, l); InvalidateRect(h, NULL, FALSE); return true;
	case WM_GETDLGCODE: *r = DLGC_WANTARROWS; return true;
	case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: SetFocus(h); *changed = list_select(h, l, (GET_Y_LPARAM(b) + l.scroll) / ITEM_H); return true;
	case WM_LBUTTONDBLCLK: *chosen = l.sel >= 0; return true;
	case WM_KEYDOWN:
		if (a != VK_DOWN && a != VK_UP) return false;
		*changed = list_select(h, l, l.sel + (a == VK_DOWN ? 1 : -1)); return true;
	case WM_MOUSEWHEEL: list_scroll(h, l, l.scroll - GET_WHEEL_DELTA_WPARAM(a) / 2); return true;
	case WM_VSCROLL: {
		SCROLLINFO s; memset(&s, 0, sizeof(s)); s.cbSize = sizeof(s); s.fMask = SIF_ALL; GetScrollInfo(h, SB_VERT, &s);
		switch (LOWORD(a)) {
		case SB_LINEUP: list_scroll(h, l, l.scroll - 5); break;
		case SB_LINEDOWN: list_scroll(h, l, l.scroll + 5); break;
		case SB_PAGEUP: list_scroll(h, l, l.scroll - 15); break;
		case SB_PAGEDOWN: list_scroll(h, l, l.scroll + 15); break;
		case SB_TOP: list_scroll(h, l, 0); break;
		case SB_BOTTOM: list_scroll(h, l, s.nMax); break;
		case SB_THUMBTRACK: case SB_THUMBPOSITION: list_scroll(h, l, s.nTrackPos); break;
		}
		return true;
	}
	}
	return false;
}
static void list_begin(PzfWin &w, int i, List &l)
{
	SetWindowLongW(w.ctl[i], GWL_STYLE, GetWindowLongW(w.ctl[i], GWL_STYLE) | WS_VSCROLL);
	SetWindowPos(w.ctl[i], NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	list_read(l); list_bar(w.ctl[i], l);
	l.sel = g_e.store->list.empty() ? -1 : std::max(ps_active(*g_e.store), 0);
}

#define CELL 62
struct Pick { std::vector<PiImage> icons; int sel = -1, scroll = 0; };

void profilewin_icons(std::vector<PiImage> &list)
{
	std::vector<PiImage> all, one; list.clear();
	for (const Profile &p : g_e.store->list) if (!p.icon.empty()) all.push_back(p.icon);
	if (g_e.icons) g_e.icons(all);
	for (size_t i = all.size(); i-- > 0;) {
		bool seen = false;
		pi_trim(all[i], 64, 64);
		for (const PiImage &k : one) if (k.w == all[i].w && k.h == all[i].h && k.px == all[i].px) seen = true;
		if (!seen && !all[i].empty()) one.push_back(all[i]);
	}
	list.assign(one.rbegin(), one.rend());
}
static int grid_cols(HWND h) { RECT r; GetClientRect(h, &r); return std::max(1, (int)r.right / CELL); }
static void grid_bar(HWND h, Pick &p)
{
	RECT r; SCROLLINFO s; int cols = grid_cols(h); GetClientRect(h, &r);
	memset(&s, 0, sizeof(s)); s.cbSize = sizeof(s); s.fMask = SIF_ALL; s.nMax = std::max(0, ((int)p.icons.size() + cols - 1) / cols * CELL - 1); s.nPage = (UINT)r.bottom; s.nPos = p.scroll;
	SetScrollInfo(h, SB_VERT, &s, TRUE); p.scroll = GetScrollPos(h, SB_VERT);
}
static void grid_paint(HWND h, const Pick &p)
{
	PAINTSTRUCT ps; RECT r; HDC dc = BeginPaint(h, &ps); int cols = grid_cols(h);
	GetClientRect(h, &r);
	{
		Canvas c(dc, r.right, r.bottom);
		if (c.px) {
			c.fill(0xFFFFFFu);
			for (int i = 0; i < (int)p.icons.size(); i++) {
				int x = i % cols * CELL, y = i / cols * CELL - p.scroll;
				if (y >= c.h || y + CELL <= 0) continue;
				if (i == p.sel) c.shade(x, x + CELL, y, CELL, 0xDCDCFFu, 0xB4B4FFu);
				framed_icon(c, p.icons[i], x + 6, y + 6, true);
			}
			BitBlt(dc, 0, 0, r.right, r.bottom, c.dc, 0, 0, SRCCOPY);
		}
	}
	EndPaint(h, &ps);
}
static void pick_start(PzfWin &w) { Pick &p = *(Pick *)w.user; profilewin_icons(p.icons); grid_bar(w.ctl[PZPickIcon_icongrid], p); }
static bool pick_view(PzfWin &w, int, HWND h, UINT m, WPARAM a, LPARAM b, LRESULT *r)
{
	Pick &p = *(Pick *)w.user; int to = p.scroll; RECT c; *r = 0; GetClientRect(h, &c);
	switch (m) {
	case WM_ERASEBKGND: *r = 1; return true;
	case WM_PAINT: grid_paint(h, p); return true;
	case WM_SIZE: grid_bar(h, p); InvalidateRect(h, NULL, FALSE); return true;
	case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
		int cols = grid_cols(h), col = GET_X_LPARAM(b) / CELL, i = (GET_Y_LPARAM(b) + p.scroll) / CELL * cols + col;
		if (col >= cols || i >= (int)p.icons.size()) return true;
		p.sel = i; InvalidateRect(h, NULL, FALSE); pzf_enable(w, PZPickIcon_btnOk, true);
		return true;
	}
	case WM_MOUSEWHEEL: to -= GET_WHEEL_DELTA_WPARAM(a) / 2; break;
	case WM_VSCROLL:
		switch (LOWORD(a)) {
		case SB_LINEUP: to -= CELL / 4; break;
		case SB_LINEDOWN: to += CELL / 4; break;
		case SB_PAGEUP: to -= c.bottom; break;
		case SB_PAGEDOWN: to += c.bottom; break;
		case SB_THUMBTRACK: case SB_THUMBPOSITION: to = (short)HIWORD(a); break;
		}
		break;
	default: return false;
	}
	p.scroll = std::max(to, 0); grid_bar(h, p); InvalidateRect(h, NULL, FALSE);
	return true;
}
static void pick_press(PzfWin &w, int i) { if (i == PZPickIcon_btnOk && ((Pick *)w.user)->sel < 0) w.stay = true; }

struct Edit { bool add = false; std::wstring name, description; PiImage icon; };

static std::wstring text_of(HWND h) { std::wstring s((size_t)GetWindowTextLengthW(h) + 1, 0); s.resize((size_t)GetWindowTextW(h, &s[0], (int)s.size())); return s; }
static void edit_start(PzfWin &w)
{
	Edit &e = *(Edit *)w.user;
	SetWindowTextW(w.dlg, e.add ? PZW_PROFILE_ADD : PZW_PROFILE_EDIT);
	if (e.add) return;
	pzf_set_text(w, PZProfileEdit_edtTitle, e.name.c_str()); pzf_set_text(w, PZProfileEdit_edtDesc, e.description.c_str());
}
static void edit_press(PzfWin &w, int i)
{
	Edit &e = *(Edit *)w.user; const wchar_t *sp = L" \t\r\n";
	if (i != PZProfileEdit_btnOk) return;
	e.name = text_of(w.ctl[PZProfileEdit_edtTitle]); e.description = text_of(w.ctl[PZProfileEdit_edtDesc]);
	if (e.name.find_first_not_of(sp) == std::wstring::npos) e.name = PZW_PROFILE_UNNAMED;
}
static bool edit_view(PzfWin &w, int, HWND h, UINT m, WPARAM, LPARAM, LRESULT *r)
{
	Edit &e = *(Edit *)w.user; *r = 0;
	if (m == WM_ERASEBKGND) { *r = 1; return true; }
	if (m == WM_PAINT) {
		PAINTSTRUCT ps; RECT c; HDC dc = BeginPaint(h, &ps); GetClientRect(h, &c);
		{
			Canvas k(dc, c.right, c.bottom);
			if (k.px) {
				DWORD f = GetSysColor(COLOR_BTNFACE); k.fill((f & 255) << 16 | (f & 0xFF00) | (f >> 16 & 255));
				if (e.icon.empty()) { HGDIOBJ was = SelectObject(k.dc, w.font); SetTextColor(k.dc, 0); TextOutW(k.dc, 4, 4, PZW_ICON_NONE, 6); SelectObject(k.dc, was); }
				else framed_icon(k, e.icon, 0, 0, true);
				BitBlt(dc, 0, 0, c.right, c.bottom, k.dc, 0, 0, SRCCOPY);
			}
		}
		EndPaint(h, &ps);
		return true;
	}
	if (m == WM_LBUTTONUP) {
		static const PzfHooks H = { pick_start, pick_press, pick_view, NULL }; Pick p; int res = pzf_modal(g_e.inst, PZFORM_PickIcon, H, w.dlg, &p);
		if (res == 1 && p.sel >= 0) e.icon = p.icons[p.sel]; else if (res == 7) e.icon = PiImage();
		InvalidateRect(h, NULL, FALSE);
		return true;
	}
	return false;
}
static bool edit_window(HWND from, Edit &e) { static const PzfHooks H = { edit_start, edit_press, edit_view, NULL }; return pzf_modal(g_e.inst, PZFORM_ProfileEdit, H, from, &e) == 1; }

static void manage_greys(PzfWin &w)
{
	const List &l = *(List *)w.user; bool on = pzf_checked(w, PZProfiles_chkEnabled);
	pzf_enable(w, PZProfiles_lstProfiles, on); pzf_enable(w, PZProfiles_Panel1, on); pzf_enable(w, PZProfiles_btnAddProfile, on); pzf_enable(w, PZProfiles_btnEdit, on && l.sel >= 0);
}
static void manage_start(PzfWin &w)
{
	List &l = *(List *)w.user; l.current = true;
	list_begin(w, PZProfiles_lstProfiles, l);
	pzf_check(w, PZProfiles_chkEnabled, g_e.enabled()); pzf_enable(w, PZProfiles_Button1, g_e.help != NULL);
	manage_greys(w);
}
static void failed(HWND from, const wchar_t *what, const char *why)
{
	std::wstring t = what; t += std::wstring(why, why + strlen(why));
	g_e.log("petza port: profiles: %ls%s", what, why);
	petzawin_box(from, t.c_str(), PZW_MENU, MB_OK | MB_ICONEXCLAMATION);
}
static void manage_edit(PzfWin &w, bool add)
{
	List &l = *(List *)w.user; Edit e; std::string why; bool ok;
	e.add = add;
	if (!add) { if (l.sel < 0) return; const Profile &p = g_e.store->list[l.sel]; e.name = p.name; e.description = p.description; e.icon = p.icon; }
	if (!edit_window(w.dlg, e)) return;
	ok = add ? ps_create(*g_e.store, e.name, e.description, e.icon, why) : ps_change(*g_e.store, l.sel, e.name, e.description, e.icon, why);
	if (!ok) failed(w.dlg, L"The profile could not be saved: ", why.c_str());
	else g_e.log("petza port: profiles: \"%ls\" was %s", e.name.c_str(), add ? "added" : "changed");
	if (l.sel < 0 && !g_e.store->list.empty()) l.sel = 0;
	list_read(l); list_bar(w.ctl[PZProfiles_lstProfiles], l); InvalidateRect(w.ctl[PZProfiles_lstProfiles], NULL, FALSE);
	manage_greys(w);
}
static void manage_press(PzfWin &w, int i)
{
	if (i == PZProfiles_chkEnabled) {
		bool on = pzf_checked(w, i); char why[300] = "";
		if (!g_e.setEnabled(on, why, sizeof(why))) { pzf_check(w, i, !on); failed(w.dlg, L"This could not be changed: ", why); }
		manage_greys(w);
	} else if (i == PZProfiles_btnAddProfile) manage_edit(w, true);
	else if (i == PZProfiles_btnEdit) manage_edit(w, false);
	else if (i == PZProfiles_Button1) g_e.help(w.dlg, PZHELP_PROFILES);
}
static bool manage_view(PzfWin &w, int, HWND h, UINT m, WPARAM a, LPARAM b, LRESULT *r)
{
	bool changed = false, chosen = false, ok = list_message(*(List *)w.user, h, m, a, b, r, &changed, &chosen);
	if (changed) manage_greys(w);
	if (chosen) manage_edit(w, false);
	return ok;
}
void profilewin_manage(void)
{
	static const PzfHooks H = { manage_start, manage_press, manage_view, NULL }; List l;
	if (g_ready) pzf_modal(g_e.inst, PZFORM_Profiles, H, g_e.owner(), &l);
}

static void choose_start(PzfWin &w)
{
	List &l = *(List *)w.user;
	list_begin(w, PZPickProfile_lstProfiles, l); pzf_enable(w, PZPickProfile_btnLoad, l.sel >= 0);
	SetWindowPos(w.dlg, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	SetForegroundWindow(w.dlg);
}
static void choose_press(PzfWin &w, int i) { if (i == PZPickProfile_btnLoad && ((List *)w.user)->sel < 0) w.stay = true; }
static bool choose_view(PzfWin &w, int, HWND h, UINT m, WPARAM a, LPARAM b, LRESULT *r)
{
	bool changed = false, chosen = false, ok = list_message(*(List *)w.user, h, m, a, b, r, &changed, &chosen);
	if (changed) pzf_enable(w, PZPickProfile_btnLoad, ((List *)w.user)->sel >= 0);
	if (chosen) pzf_close(w, 1);
	return ok;
}
int profilewin_choose(void)
{
	static const PzfHooks H = { choose_start, choose_press, choose_view, NULL }; List l; int r;
	if (!g_ready) return -1;
	r = pzf_modal(g_e.inst, PZFORM_PickProfile, H, g_e.owner(), &l);
	if (r == -1) { g_e.log("petza port: profiles: the window to choose one did not open: the babies in the game stay"); return ps_active(*g_e.store) >= 0 ? ps_active(*g_e.store) : -2; }
	return r == 1 ? l.sel : -1;
}
