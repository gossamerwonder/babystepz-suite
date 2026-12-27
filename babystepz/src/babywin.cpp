#include "babywin.h"
#include "barlayout.h"
#include <algorithm>
#include <map>
#include <stdio.h>
#include <string.h>

#define PHOTO_W 46
#define PHOTO_H 56
#define ROW_H   (PHOTO_H + 8)
#define TIMER   1
#define EVERY   1000u

static BabyWinEnv g_e;
static HWND       g_w;
static HHOOK      g_hook;
static RECT       g_rattle;
static std::vector<BabyWinBaby> g_here;
static std::vector<std::string> g_away, g_found;
struct Little { ULONGLONG when; HBITMAP bmp; };
static std::map<std::string, Little> g_little;

std::string babywin_profile(const char *gameDir, const char *name)
{
	static const char *const KINDS[] = { ".png", ".bmp", ".jpg", ".jpeg", ".gif" };
	if (!name[0] || strpbrk(name, "\\/:*?\"<>|")) return "";
	for (const char *k : KINDS) { const std::string p = std::string(gameDir) + "\\BabyPix\\.profiles\\" + name + k; const DWORD a = GetFileAttributesA(p.c_str()); if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) return p; }
	return "";
}

static bool slurp(const std::string &p, std::string *out)
{
	FILE *f = fopen(p.c_str(), "rb"); char b[8192]; size_t n;
	out->clear();
	if (!f) return false;
	while ((n = fread(b, 1, sizeof(b), f)) > 0 && out->size() < 32u << 20) out->append(b, n);
	fclose(f);
	return true;
}

static HBITMAP little_from(const std::string &path)
{
	std::string bytes; BarImage im; BITMAPINFO bi; void *bits = NULL; HBITMAP h;
	if (!slurp(path, &bytes) || !bar_image(bytes, &im)) return NULL;
	im = bar_fit(im, PHOTO_W, PHOTO_H);
	memset(&bi, 0, sizeof(bi)); bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = im.w; bi.bmiHeader.biHeight = -im.h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
	if ((h = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0)) == NULL) return NULL;
	for (size_t i = 0; i < im.px.size(); i++) {
		const DWORD p = im.px[i], w = 255 - (p >> 24); DWORD q = 0;
		for (int c = 0; c < 24; c += 8) q |= std::min<DWORD>(255, (p >> c & 255) + w) << c;
		((DWORD *)bits)[i] = q;
	}
	return h;
}

static HBITMAP little(const std::string &name)
{
	const std::string p = babywin_profile(g_e.gameDir, name.c_str()); WIN32_FILE_ATTRIBUTE_DATA d; Little &l = g_little[name];
	const ULONGLONG when = !p.empty() && GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &d) ? ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime) + 1 : 0;
	if (when != l.when) { if (l.bmp) DeleteObject(l.bmp); l.bmp = when ? little_from(p) : NULL; l.when = when; }
	return l.bmp;
}
static void forget_little(void) { for (auto &l : g_little) if (l.second.bmp) DeleteObject(l.second.bmp); g_little.clear(); }

static std::string text_of(int id) { char b[200] = ""; GetDlgItemTextA(g_w, id, b, sizeof(b)); return b; }
static void say(const std::string &s) { if (g_w && text_of(BABYWIN_SAYS) != s) SetDlgItemTextA(g_w, BABYWIN_SAYS, s.c_str()); }

bool babywin_matches(const std::string &name, const std::string &find)
{
	size_t a = find.find_first_not_of(' '), b = find.find_last_not_of(' ');
	if (a == std::string::npos) return true;
	const std::string f = find.substr(a, b - a + 1);
	for (size_t i = 0; i + f.size() <= name.size(); i++) if (CompareStringA(LOCALE_USER_DEFAULT, NORM_IGNORECASE, name.c_str() + i, (int)f.size(), f.c_str(), (int)f.size()) == CSTR_EQUAL) return true;
	return false;
}

static int picked(int list) { return (int)SendDlgItemMessageA(g_w, list, LB_GETCURSEL, 0, 0); }
static void fill(int list, const std::vector<std::string> &rows, const std::string &keep)
{
	HWND l = GetDlgItem(g_w, list); int at = -1; const int top = (int)SendMessageA(l, LB_GETTOPINDEX, 0, 0);
	SendMessageA(l, WM_SETREDRAW, FALSE, 0);
	SendMessageA(l, LB_RESETCONTENT, 0, 0);
	for (size_t i = 0; i < rows.size(); i++) { SendMessageA(l, LB_ADDSTRING, 0, (LPARAM)rows[i].c_str()); if (at < 0 && rows[i] == keep) at = (int)i; }
	SendMessageA(l, LB_SETTOPINDEX, top, 0);
	if (at >= 0) SendMessageA(l, LB_SETCURSEL, at, 0);
	SendMessageA(l, WM_SETREDRAW, TRUE, 0);
	InvalidateRect(l, NULL, TRUE);
}

static void buttons(void)
{
	const bool one = picked(BABYWIN_ROOM) >= 0, any = !g_here.empty();
	EnableWindow(GetDlgItem(g_w, BABYWIN_SLIDERS), one && g_e.sliders); EnableWindow(GetDlgItem(g_w, BABYWIN_UNDRESS), one && g_e.undress); EnableWindow(GetDlgItem(g_w, BABYWIN_SEND), one && g_e.send);
	EnableWindow(GetDlgItem(g_w, BABYWIN_UNDRESSALL), any && g_e.undressAll); EnableWindow(GetDlgItem(g_w, BABYWIN_SENDALL), g_e.sendAll != NULL);
	EnableWindow(GetDlgItem(g_w, BABYWIN_BOOK), g_e.openBook != NULL);
	EnableWindow(GetDlgItem(g_w, BABYWIN_BRING), picked(BABYWIN_GRANDMAS) >= 0 && g_e.bringHome);
}

static void find_again(void)
{
	const int p = picked(BABYWIN_GRANDMAS); const std::string was = p >= 0 && p < (int)g_found.size() ? g_found[(size_t)p] : "", f = text_of(BABYWIN_FIND);
	g_found.clear();
	for (const std::string &n : g_away) if (babywin_matches(n, f)) g_found.push_back(n);
	fill(BABYWIN_GRANDMAS, g_found, was);
	if (picked(BABYWIN_GRANDMAS) < 0 && !g_found.empty() && f.find_first_not_of(' ') != std::string::npos) SendDlgItemMessageA(g_w, BABYWIN_GRANDMAS, LB_SETCURSEL, 0, 0);
	say(g_away.empty() ? "Nobody is at Grandma's House." : g_found.empty() ? "Nobody at Grandma's House is called that." : "");
	buttons();
}

static bool look(void)
{
	std::vector<BabyWinBaby> here; std::vector<std::string> away, rows; std::string was; const int p = picked(BABYWIN_ROOM); bool other = false;
	if (g_e.here(&here) && here != g_here) {
		if (p >= 0 && p < (int)g_here.size()) was = g_here[(size_t)p].name;
		g_here = here; for (const BabyWinBaby &b : g_here) rows.push_back(b.name);
		fill(BABYWIN_ROOM, rows, was); other = true;
	}
	g_e.atGrandmas(&away);
	if (away != g_away) { g_away = away; find_again(); other = true; }
	return other;
}
void babywin_refresh(void) { if (g_w && look()) buttons(); }

static void draw_row(const DRAWITEMSTRUCT *d)
{
	char name[200] = ""; RECT r = d->rcItem, t; const bool on = (d->itemState & ODS_SELECTED) != 0; HBITMAP b; BITMAP m; HDC mem; HGDIOBJ old;
	if (d->itemID == (UINT)-1) return;
	if (SendMessageA(d->hwndItem, LB_GETTEXTLEN, d->itemID, 0) >= (int)sizeof(name)) return;
	SendMessageA(d->hwndItem, LB_GETTEXT, d->itemID, (LPARAM)name);
	FillRect(d->hDC, &r, GetSysColorBrush(on ? COLOR_HIGHLIGHT : COLOR_WINDOW));
	const int x = r.left + 4, y = r.top + 4;
	if ((b = little(name)) != NULL) {
		GetObjectA(b, sizeof(m), &m); mem = CreateCompatibleDC(d->hDC); old = SelectObject(mem, b);
		BitBlt(d->hDC, x + (PHOTO_W - m.bmWidth) / 2, y + (PHOTO_H - abs(m.bmHeight)) / 2, m.bmWidth, abs(m.bmHeight), mem, 0, 0, SRCCOPY);
		SelectObject(mem, old); DeleteDC(mem);
	} else {
		const int s = 38, cx = x + (PHOTO_W - s) / 2, cy = y + (PHOTO_H - s) / 2; RECT c = { cx, cy, cx + s, cy + s };
		HBRUSH f = CreateSolidBrush(RGB(247, 207, 222)); HPEN pen = CreatePen(PS_SOLID, 1, RGB(206, 140, 168)); HFONT big = CreateFontA(-20, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, "Tahoma");
		HGDIOBJ ob = SelectObject(d->hDC, f), op = SelectObject(d->hDC, pen), of = SelectObject(d->hDC, big);
		Ellipse(d->hDC, c.left, c.top, c.right, c.bottom);
		SetBkMode(d->hDC, TRANSPARENT); SetTextColor(d->hDC, RGB(150, 78, 110));
		char letter[2] = { name[0], 0 }; CharUpperA(letter); DrawTextA(d->hDC, letter, 1, &c, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		SelectObject(d->hDC, ob); SelectObject(d->hDC, op); SelectObject(d->hDC, of); DeleteObject(f); DeleteObject(pen); DeleteObject(big);
	}
	t = r; t.left = x + PHOTO_W + 8; t.right -= 4;
	SetBkMode(d->hDC, TRANSPARENT); SetTextColor(d->hDC, GetSysColor(on ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
	DrawTextA(d->hDC, name, -1, &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
	if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) DrawFocusRect(d->hDC, &r);
}

static void one_baby(bool (*what)(int, char *, unsigned), const char *did)
{
	char why[200] = ""; const int p = picked(BABYWIN_ROOM);
	if (!what || p < 0 || p >= (int)g_here.size()) return;
	const BabyWinBaby b = g_here[(size_t)p]; const bool ok = what(b.id, why, sizeof(why)); char s[300];
	if (!g_w) return;
	if (ok) _snprintf(s, sizeof(s), did, b.name.c_str()); else _snprintf(s, sizeof(s), "%s: %s", b.name.c_str(), why);
	s[sizeof(s) - 1] = 0; babywin_refresh(); say(s);
}

static void bring(void)
{
	char why[200] = ""; const int p = picked(BABYWIN_GRANDMAS);
	if (!g_e.bringHome || p < 0 || p >= (int)g_found.size()) return;
	const std::string n = g_found[(size_t)p]; const bool ok = g_e.bringHome(n.c_str(), why, sizeof(why));
	if (!g_w) return;
	if (ok) SetDlgItemTextA(g_w, BABYWIN_FIND, "");
	babywin_refresh();
	say(ok ? n + " is coming home." : why[0] ? why : n + " is still at Grandma's House.");
}

static void go(void) { if (g_w) PostMessageA(g_w, WM_COMMAND, IDCANCEL, 0); }

static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	switch (m) {
	case WM_INITDIALOG:
		g_w = h;
		SendDlgItemMessageA(h, BABYWIN_ROOM, LB_SETITEMHEIGHT, 0, ROW_H); SendDlgItemMessageA(h, BABYWIN_GRANDMAS, LB_SETITEMHEIGHT, 0, ROW_H);
		g_here.clear(); g_away.clear(); g_found.clear();
		look(); find_again();
		SetTimer(h, TIMER, EVERY, NULL);
		return TRUE;
	case WM_MEASUREITEM: ((MEASUREITEMSTRUCT *)l)->itemHeight = ROW_H; return TRUE;
	case WM_DRAWITEM:    draw_row((const DRAWITEMSTRUCT *)l); return TRUE;
	case WM_TIMER:       babywin_refresh(); return TRUE;
	case WM_ACTIVATE:    if (LOWORD(w) == WA_INACTIVE) go(); return FALSE;
	case WM_COMMAND:
		if (LOWORD(w) != IDCANCEL && (HWND)l && HIWORD(w) == BN_CLICKED && LOWORD(w) != BABYWIN_FIND && g_e.mainWindow && g_e.mainWindow() && !IsWindowEnabled(g_e.mainWindow())) { MessageBeep(MB_OK); return TRUE; }
		switch (LOWORD(w)) {
		case BABYWIN_ROOM:       if (HIWORD(w) == LBN_SELCHANGE) { buttons(); say(""); } else if (HIWORD(w) == LBN_DBLCLK) one_baby(g_e.sliders, "%s's brain sliders are open."); return TRUE;
		case BABYWIN_GRANDMAS:   if (HIWORD(w) == LBN_SELCHANGE) { buttons(); say(""); } else if (HIWORD(w) == LBN_DBLCLK) bring(); return TRUE;
		case BABYWIN_FIND:       if (HIWORD(w) == EN_CHANGE) find_again(); return TRUE;
		case BABYWIN_SLIDERS:    one_baby(g_e.sliders, "%s's brain sliders are open."); return TRUE;
		case BABYWIN_UNDRESS:    one_baby(g_e.undress, "%s's clothes are off."); return TRUE;
		case BABYWIN_SEND:       one_baby(g_e.send, "%s is on the way to Grandma's House."); return TRUE;
		case BABYWIN_UNDRESSALL: if (g_e.undressAll) g_e.undressAll(); return TRUE;
		case BABYWIN_SENDALL:    if (g_e.sendAll) g_e.sendAll(); if (g_w) babywin_refresh(); return TRUE;
		case BABYWIN_BRING:      bring(); return TRUE;
		case BABYWIN_BOOK:       if (g_e.openBook) { DestroyWindow(h); g_e.openBook(); } return TRUE;
		case IDCANCEL:           DestroyWindow(h); return TRUE;
		}
		break;
	case WM_DESTROY:
		KillTimer(h, TIMER);
		if (g_hook) { UnhookWindowsHookEx(g_hook); g_hook = NULL; }
		g_w = NULL; forget_little();
		return TRUE;
	}
	return FALSE;
}

static bool pressed(UINT m) { return m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_MBUTTONDOWN || m == WM_NCLBUTTONDOWN || m == WM_NCRBUTTONDOWN || m == WM_NCMBUTTONDOWN; }
static LRESULT CALLBACK messages(int code, WPARAM w, LPARAM l)
{
	MSG *m = (MSG *)l;
	if (code == HC_ACTION && w == PM_REMOVE && g_w && m->message >= WM_KEYFIRST && m->message <= WM_KEYLAST && (m->hwnd == g_w || IsChild(g_w, m->hwnd))) {
		MSG copy = *m;
		m->message = WM_NULL; m->wParam = 0; m->lParam = 0;
		IsDialogMessageA(g_w, &copy);
	} else if (code == HC_ACTION && w == PM_REMOVE && g_w && pressed(m->message) && m->hwnd != g_w && !IsChild(g_w, m->hwnd)) {
		POINT p = { (short)LOWORD(m->lParam), (short)HIWORD(m->lParam) };
		if (m->message < WM_NCMOUSEMOVE || m->message > WM_NCMBUTTONDBLCLK) ClientToScreen(m->hwnd, &p);
		if (m->message == WM_LBUTTONDOWN && PtInRect(&g_rattle, p)) { m->message = WM_NULL; m->wParam = 0; m->lParam = 0; }
		go();
	}
	return CallNextHookEx(NULL, code, w, l);
}

struct Tmpl {
	std::vector<WORD> v; int top = 0;
	void w(int n) { v.push_back((WORD)n); }
	void d(DWORD n) { w(LOWORD(n)); w(HIWORD(n)); }
	void s(const char *t) { do v.push_back((WORD)(unsigned char)*t); while (*t++); }
	void item(const char *cls, const char *text, int id, DWORD style, int x, int y, int cx, int cy, DWORD ex = 0)
	{
		if (v.size() & 1) w(0);
		d(style | WS_CHILD | WS_VISIBLE); d(ex); w(x); w(top + y); w(cx); w(cy); w(id); s(cls); s(text); w(0); v[8 / 2]++;
	}
};

bool babywin_open(const BabyWinEnv &e, const RECT *beside, char *why, unsigned cap)
{
	enum { W = 320, TOP = 7, H = 232 + TOP, LW = 148, B = 14 };
	Tmpl t; HWND main = e.mainWindow ? e.mainWindow() : NULL; HWND h; RECT r, c; MONITORINFO mi;
	if (g_w) { babywin_close(); return true; }
	g_e = e; SetRectEmpty(&g_rattle); if (beside) g_rattle = *beside;
	t.d(WS_POPUP | WS_DLGFRAME | DS_SETFONT | DS_3DLOOK); t.d(WS_EX_TOPMOST | WS_EX_TOOLWINDOW); t.w(0); t.w(0); t.w(0); t.w(W); t.w(H); t.w(0); t.w(0); t.s("Babyz"); t.w(8); t.s("MS Shell Dlg");
	t.top = TOP;
	const DWORD list = WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT, push = BS_PUSHBUTTON | WS_TABSTOP;
	t.item("STATIC", "In this room", -1, SS_LEFT, 8, 8, LW, 8);
	t.item("LISTBOX", "", BABYWIN_ROOM, list, 8, 20, LW, 122, WS_EX_CLIENTEDGE);
	t.item("BUTTON", "&Brain sliders", BABYWIN_SLIDERS, push, 8, 148, 72, B);
	t.item("BUTTON", "&Clothes off", BABYWIN_UNDRESS, push, 84, 148, 72, B);
	t.item("BUTTON", "To &Grandma's House", BABYWIN_SEND, push, 8, 166, LW, B);
	t.item("BUTTON", "Clothes off &all", BABYWIN_UNDRESSALL, push, 8, 184, 60, B);
	t.item("BUTTON", "&Send all to Grandma...", BABYWIN_SENDALL, push, 72, 184, 84, B);
	t.item("STATIC", "At Grandma's House", -1, SS_LEFT, 164, 8, LW, 8);
	t.item("STATIC", "&Find:", -1, SS_LEFT, 164, 22, 20, 8);
	t.item("EDIT", "", BABYWIN_FIND, WS_TABSTOP | ES_AUTOHSCROLL, 186, 20, 126, 12, WS_EX_CLIENTEDGE);
	t.item("LISTBOX", "", BABYWIN_GRANDMAS, list, 164, 36, LW, 142, WS_EX_CLIENTEDGE);
	t.item("BUTTON", "Bring &home", BABYWIN_BRING, BS_DEFPUSHBUTTON | WS_TABSTOP, 164, 184, LW, B);
	t.item("BUTTON", "Open Baby Boo&k", BABYWIN_BOOK, push, 8, 202, W - 16, B);
	t.item("STATIC", "", BABYWIN_SAYS, SS_LEFT | SS_NOPREFIX, 8, 220, W - 16, 10);
	h = CreateDialogIndirectParamA(e.inst, (LPCDLGTEMPLATEA)t.v.data(), main, proc, 0);
	if (!h) { if (cap) { _snprintf(why, cap, "the babyz popup could not be made (error %lu)", GetLastError()); why[cap - 1] = 0; } g_w = NULL; return false; }
	g_hook = SetWindowsHookExA(WH_GETMESSAGE, messages, NULL, GetCurrentThreadId());
	GetWindowRect(h, &r); memset(&mi, 0, sizeof(mi)); mi.cbSize = sizeof(mi);
	if (beside) c = *beside; else if (main) GetWindowRect(main, &c); else SetRect(&c, 0, 0, 200, 200);
	GetMonitorInfoA(MonitorFromRect(&c, MONITOR_DEFAULTTONEAREST), &mi);
	const int w = r.right - r.left, ht = r.bottom - r.top, x = beside ? c.left : (c.left + c.right - w) / 2, y = !beside ? (c.top + c.bottom - ht) / 2 : c.bottom + 2 + ht <= mi.rcWork.bottom || c.top - 2 - ht < mi.rcWork.top ? c.bottom + 2 : c.top - 2 - ht;
	SetWindowPos(h, NULL, (int)std::max(mi.rcWork.left, std::min((LONG)x, mi.rcWork.right - w)), (int)std::max(mi.rcWork.top, std::min((LONG)y, mi.rcWork.bottom - ht)), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	if (!main || IsWindowVisible(main)) { ShowWindow(h, SW_SHOW); SetForegroundWindow(h); SetFocus(GetDlgItem(h, BABYWIN_FIND)); }
	return true;
}

void babywin_close(void) { if (g_w) DestroyWindow(g_w); }
HWND babywin_hwnd(void) { return g_w; }
