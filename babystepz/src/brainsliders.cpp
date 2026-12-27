#include "brainsliders.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

struct BrainWin {
	HWND h;
	int  target;
	int  rows;
	int  shown[BRAIN_MAX_DRIVES];
	int  setLast[BRAIN_MAX_DRIVES];
	bool open;
	char name[BRAIN_NAME_CAP];
};

static BrainOpts g_o;
static bool      g_running = false;
static HHOOK     g_gm = NULL, g_cwp = NULL;
static UINT_PTR  g_poll = 0;
static DWORD     g_thread = 0;
static HMENU     g_sub = NULL, g_top = NULL;
static bool      g_hosted = false;
static bool      g_menuRefused = false, g_noTopLogged = false;
static bool      g_greyLogged[2];
static int       g_menuIds[BRAIN_ID_LAST - BRAIN_ID_FIRST + 1], g_menuN = 0;
static BrainWin  g_win[BRAIN_MAX_WINDOWS];

static void lg(const char *fmt, ...)
{
	char buf[800]; va_list ap; int n;
	if (!g_o.log) return;
	va_start(ap, fmt); n = _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(buf) - 1;
	buf[n] = 0;
	g_o.log("%s", buf);
}

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap; int n;
	if (!why || !cap) return;
	va_start(ap, fmt); n = _vsnprintf(why, cap - 1, fmt, ap); va_end(ap);
	if (n < 0) n = (int)cap - 1;
	why[n] = 0;
}

struct Rd { const unsigned char *b; unsigned len, p; bool bad; };

static unsigned rd16(Rd &r) { unsigned v; if (r.p + 2 > r.len) { r.bad = true; return 0; } v = r.b[r.p] | (r.b[r.p + 1] << 8); r.p += 2; return v; }
static unsigned rd32(Rd &r) { unsigned lo = rd16(r), hi = rd16(r); return lo | (hi << 16); }
static void rd_align(Rd &r) { r.p = (r.p + 3) & ~3u; if (r.p > r.len) r.bad = true; }

static void rd_sz(Rd &r, int *ord, char *out, unsigned cap)
{
	unsigned w = rd16(r), n = 0;
	if (ord) *ord = -1;
	if (out && cap) out[0] = 0;
	if (r.bad) return;
	if (w == 0xFFFF) { unsigned o = rd16(r); if (ord) *ord = (int)o; return; }
	while (w != 0 && !r.bad) {
		if (out && n + 1 < cap) out[n++] = w < 0x80 ? (char)w : '?';
		w = rd16(r);
	}
	if (out && cap) out[n < cap ? n : cap - 1] = 0;
}

static void trim_label(char *s)
{
	int n = (int)strlen(s), a = 0;
	while (n > 0 && (s[n - 1] == ':' || s[n - 1] == ' ')) s[--n] = 0;
	while (s[a] == ' ') a++;
	if (a) memmove(s, s + a, strlen(s + a) + 1);
}

int brain_dialog_labels(const void *tmpl, unsigned len, int firstBar, char (*out)[BRAIN_LABEL_CAP], int cap, char *why, unsigned whycap)
{
	struct Item { unsigned id; int cls; short x, y; char text[BRAIN_LABEL_CAP]; };
	static Item items[256];
	Rd r; unsigned style, cdit, i; int n = 0, k;
	if (!tmpl || len < 26) { say(why, whycap, "no template (%u bytes)", len); return -1; }
	r.b = (const unsigned char *)tmpl; r.len = len; r.p = 0; r.bad = false;
	if (rd16(r) != 1 || rd16(r) != 0xFFFF) { say(why, whycap, "not a DLGTEMPLATEEX"); return -1; }
	rd32(r); rd32(r); style = rd32(r); cdit = rd16(r); rd16(r); rd16(r); rd16(r); rd16(r);
	if (cdit > 256) { say(why, whycap, "%u items, more than this reads", cdit); return -1; }
	rd_sz(r, NULL, NULL, 0); rd_sz(r, NULL, NULL, 0); rd_sz(r, NULL, NULL, 0);
	if (style & DS_SETFONT) { rd16(r); rd16(r); rd16(r); rd_sz(r, NULL, NULL, 0); }
	for (i = 0; i < cdit && !r.bad; i++) {
		unsigned extra; int ord;
		rd_align(r);
		rd32(r); rd32(r); rd32(r);
		items[i].x = (short)rd16(r); items[i].y = (short)rd16(r); rd16(r); rd16(r);
		items[i].id = rd32(r);
		rd_sz(r, &ord, NULL, 0); items[i].cls = ord;
		rd_sz(r, NULL, items[i].text, sizeof(items[i].text));
		extra = rd16(r); r.p += extra;
		if (r.p > r.len) r.bad = true;
	}
	if (r.bad) { say(why, whycap, "the template ends inside item %u", i); return -1; }
	for (k = 0; k < cap; k++) {
		int bar = -1, best = -1; unsigned j;
		for (j = 0; j < cdit; j++) if (items[j].cls == 0x84 && items[j].id == (unsigned)(firstBar + k)) { bar = (int)j; break; }
		if (bar < 0) break;
		for (j = 0; j < cdit; j++) {
			int dy = items[j].y - items[bar].y;
			if (items[j].cls != 0x82 || dy < -2 || dy > 2 || items[j].x >= items[bar].x) continue;
			if (best < 0 || items[j].x > items[best].x) best = (int)j;
		}
		out[k][0] = 0;
		if (best >= 0) { strncpy(out[k], items[best].text, BRAIN_LABEL_CAP - 1); out[k][BRAIN_LABEL_CAP - 1] = 0; trim_label(out[k]); }
		n++;
	}
	if (n == 0) { say(why, whycap, "no scroll bar with id %d", firstBar); return -1; }
	return n;
}

static int list(BrainBaby *b)
{
	int n = 0;
	__try { n = g_o.listBabies ? g_o.listBabies(b, BRAIN_MAX_BABIES) : 0; }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X listing the babies", GetExceptionCode()); n = -1; }
	if (n > BRAIN_MAX_BABIES) n = BRAIN_MAX_BABIES;
	return n;
}

static int find_baby(const BrainBaby *b, int n, int id)
{
	int i;
	for (i = 0; i < n; i++) if (b[i].id == id) return i;
	return -1;
}

static int drive_count(void *sprite)
{
	int n = -1;
	__try { n = g_o.driveCount(sprite); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X reading a baby's drive count", GetExceptionCode()); n = -1; }
	return n > BRAIN_MAX_DRIVES ? BRAIN_MAX_DRIVES : n;
}

static bool get_drive(void *sprite, int i, int *v)
{
	__try { *v = g_o.getDrive(sprite, i); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X reading drive %d", GetExceptionCode(), i); return false; }
	if (*v < 0) *v = 0;
	if (*v > g_o.rangeMax) *v = g_o.rangeMax;
	return true;
}

static bool set_drive(void *sprite, int i, int v)
{
	__try { g_o.setDrive(sprite, i, v); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X setting drive %d", GetExceptionCode(), i); return false; }
	return true;
}

static void label_for(int i, char *out, unsigned cap)
{
	if (i == g_o.renameDrive && g_o.renameTo[0]) _snprintf(out, cap - 1, "%s", g_o.renameTo);
	else if (i < g_o.nLabels && g_o.labels[i][0]) _snprintf(out, cap - 1, "%s", g_o.labels[i]);
	else _snprintf(out, cap - 1, "Biorhythm %d", i);
	out[cap - 1] = 0;
}

static int named_rows(void) { int i, n = 0; for (i = 0; i < g_o.nLabels && i < BRAIN_MAX_DRIVES; i++) if (g_o.labels[i][0]) n = i + 1; return n; }

static BrainWin *win_of(HWND h)
{
	int i;
	for (i = 0; i < BRAIN_MAX_WINDOWS; i++) if (g_win[i].h && g_win[i].h == h) return &g_win[i];
	return NULL;
}

static BrainWin *win_for(int target)
{
	int i;
	for (i = 0; i < BRAIN_MAX_WINDOWS; i++) if (g_win[i].h && g_win[i].target == target) return &g_win[i];
	return NULL;
}

HWND brain_window_for(int target) { BrainWin *w = win_for(target); return w && w->open ? w->h : NULL; }

int brain_window_count(void)
{
	int i, n = 0;
	for (i = 0; i < BRAIN_MAX_WINDOWS; i++) if (g_win[i].h && g_win[i].open) n++;
	return n;
}

static void close_win(BrainWin *w, const char *why)
{
	HWND h = w->h;
	if (!h) return;
	lg("brain sliders: %s's window closed: %s", w->target == BRAIN_ALL ? "the global" : w->name, why);
	DestroyWindow(h);
}

static void show_row(BrainWin *w, int i, int v)
{
	HWND bar = GetDlgItem(w->h, BRAIN_CTL_BAR + i);
	if (!bar || GetCapture() == bar) return;
	if (w->shown[i] == v) return;
	SetScrollPos(bar, SB_CTL, v, TRUE);
	SetDlgItemInt(w->h, BRAIN_CTL_VALUE + i, (UINT)v, FALSE);
	w->shown[i] = v;
}

static void refresh(BrainWin *w)
{
	BrainBaby b[BRAIN_MAX_BABIES]; int n = list(b), i, k;
	if (n < 0) { close_win(w, "the babies could not be read"); return; }
	if (w->target != BRAIN_ALL) {
		k = find_baby(b, n, w->target);
		if (k < 0) { close_win(w, "she is not in the game any more"); return; }
		for (i = 0; i < w->rows; i++) {
			int v;
			if (!get_drive(b[k].sprite, i, &v)) { close_win(w, "her drives could not be read"); return; }
			show_row(w, i, v);
		}
		return;
	}
	for (i = 0; i < w->rows; i++) {
		HWND bar = GetDlgItem(w->h, BRAIN_CTL_BAR + i); long sum = 0; int cnt = 0;
		if ((IsWindowEnabled(bar) != 0) != (n > 0)) EnableWindow(bar, n > 0);
		for (k = 0; k < n; k++) {
			int v;
			if (drive_count(b[k].sprite) <= i) continue;
			if (!get_drive(b[k].sprite, i, &v)) { close_win(w, "a baby's drives could not be read"); return; }
			sum += v; cnt++;
		}
		if (cnt) show_row(w, i, (int)(sum / cnt));
	}
}

void brain_refresh_all(void)
{
	int i;
	for (i = 0; i < BRAIN_MAX_WINDOWS; i++) if (g_win[i].h && g_win[i].open) refresh(&g_win[i]);
}

static void apply(BrainWin *w, int i, int v, bool final)
{
	BrainBaby b[BRAIN_MAX_BABIES]; int n = list(b), k, done = 0; bool change = v != w->setLast[i]; char lab[BRAIN_LABEL_CAP];
	if (n < 0) return;
	if (!change && !final) return;
	for (k = 0; k < n; k++) {
		if (w->target != BRAIN_ALL && b[k].id != w->target) continue;
		if (drive_count(b[k].sprite) <= i) continue;
		if (change && !set_drive(b[k].sprite, i, v)) { close_win(w, "a drive could not be set"); return; }
		done++;
	}
	if (change) {
		w->setLast[i] = v;
		w->shown[i] = v;
		SetScrollPos(GetDlgItem(w->h, BRAIN_CTL_BAR + i), SB_CTL, v, TRUE);
		SetDlgItemInt(w->h, BRAIN_CTL_VALUE + i, (UINT)v, FALSE);
	}
	if (final) {
		label_for(i, lab, sizeof(lab));
		if (w->target == BRAIN_ALL) lg("brain sliders: %s set to %d for %d %s", lab, v, done, done == 1 ? "baby" : "babyz");
		else if (done) lg("brain sliders: %s's %s set to %d", w->name, lab, v);
		else lg("brain sliders: %s's %s not set: she is not in the game any more", w->name, lab);
	}
}

static int px(HWND h, int v) { HDC dc = GetDC(h); int d = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(h, dc); return MulDiv(v, d, 96); }

static bool make_rows(BrainWin *w)
{
	HWND h = w->h, c; HFONT font = (HFONT)SendMessageA(h, WM_GETFONT, 0, 0); HDC dc = GetDC(h); HGDIOBJ was = SelectObject(dc, font);
	TEXTMETRICA tm; RECT r; MONITORINFO mi; SCROLLINFO si; char lab[BRAIN_LABEL_CAP + 2]; int i, k, th, cy; HINSTANCE inst = g_o.inst;
	GetTextMetricsA(dc, &tm); SelectObject(dc, was); ReleaseDC(h, dc); th = tm.tmHeight;
	for (i = 0; i < w->rows; i++) {
		int y = px(h, i * 24 + 8);
		label_for(i, lab, BRAIN_LABEL_CAP); strcat(lab, ":");
		if (!(c = CreateWindowExA(0, "STATIC", lab, WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_NOPREFIX, px(h, 4), y, px(h, 56), th, h, (HMENU)(INT_PTR)(BRAIN_CTL_LABEL + i), inst, NULL))) return false;
		SendMessageA(c, WM_SETFONT, (WPARAM)font, 0);
		if (!(c = CreateWindowExA(0, "SCROLLBAR", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | SBS_HORZ, px(h, 60), y, px(h, 125), GetSystemMetrics(SM_CYHSCROLL), h, (HMENU)(INT_PTR)(BRAIN_CTL_BAR + i), inst, NULL))) return false;
		memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_RANGE | SIF_POS; si.nMax = g_o.rangeMax;
		SetScrollInfo(c, SB_CTL, &si, FALSE);
		if (!(c = CreateWindowExA(0, "STATIC", "0", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP, px(h, 192), y, px(h, 26), th, h, (HMENU)(INT_PTR)(BRAIN_CTL_VALUE + i), inst, NULL))) return false;
		SendMessageA(c, WM_SETFONT, (WPARAM)font, 0);
	}
	cy = px(h, (w->rows - 1) * 24 + 8) + th + px(h, 8);
	r.left = r.top = 0; r.right = px(h, 220); r.bottom = cy;
	AdjustWindowRectEx(&r, (DWORD)GetWindowLongA(h, GWL_STYLE), FALSE, (DWORD)GetWindowLongA(h, GWL_EXSTYLE));
	k = r.right - r.left; i = r.bottom - r.top;
	mi.cbSize = sizeof(mi); GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi);
	SetWindowPos(h, NULL, (mi.rcMonitor.left + mi.rcMonitor.right - k) / 2, (mi.rcMonitor.top + mi.rcMonitor.bottom - i) / 2, k, i, SWP_NOZORDER | SWP_NOACTIVATE);
	return true;
}

static INT_PTR CALLBACK win_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
	BrainWin *w;
	if (m == WM_INITDIALOG) {
		w = (BrainWin *)lp;
		w->h = h;
		if (!make_rows(w)) { lg("brain sliders: a window's rows could not be made (%lu)", GetLastError()); DestroyWindow(h); return TRUE; }
		SetTimer(h, 1, g_o.refreshMs ? g_o.refreshMs : 1000, NULL);
		return TRUE;
	}
	w = win_of(h);
	if (!w) return FALSE;
	switch (m) {
	case WM_HSCROLL: {
		int i = lp ? GetDlgCtrlID((HWND)lp) - BRAIN_CTL_BAR : -1, code = LOWORD(wp), v; SCROLLINFO si;
		if (i < 0 || i >= w->rows) return FALSE;
		v = w->shown[i];
		switch (code) {
		case SB_LINELEFT: v--; break;
		case SB_LINERIGHT: v++; break;
		case SB_PAGELEFT: v -= 15; break;
		case SB_PAGERIGHT: v += 15; break;
		case SB_THUMBTRACK: case SB_THUMBPOSITION:
			memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_TRACKPOS;
			v = GetScrollInfo((HWND)lp, SB_CTL, &si) && GetCapture() == (HWND)lp ? si.nTrackPos : (short)HIWORD(wp);
			break;
		case SB_LEFT: v = 0; break;
		case SB_RIGHT: v = g_o.rangeMax; break;
		}
		if (v < 0) v = 0;
		if (v > g_o.rangeMax) v = g_o.rangeMax;
		apply(w, i, v, code == SB_ENDSCROLL);
		return TRUE;
	}
	case WM_TIMER:
		if (wp == 1 && w->open) refresh(w);
		return TRUE;
	case WM_CLOSE:
		w->open = false; ShowWindow(h, SW_HIDE);
		return TRUE;
	case WM_DESTROY:
		KillTimer(h, 1);
		memset(w, 0, sizeof(*w));
		return TRUE;
	}
	return FALSE;
}

static void place(BrainWin *w) { SetWindowPos(w->h, g_o.onTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }

void brain_set_on_top(bool on)
{
	int i;
	if (g_o.onTop == on) return;
	g_o.onTop = on;
	for (i = 0; i < BRAIN_MAX_WINDOWS; i++) if (g_win[i].h) place(&g_win[i]);
	lg("brain sliders: the windows are %s", on ? "always on top" : "not always on top");
}
bool brain_on_top(void) { return g_o.onTop; }

static const DLGTEMPLATE *blank(WORD *buf, unsigned n)
{
	static const WCHAR FACE[] = L"MS Sans Serif"; DLGTEMPLATE *t = (DLGTEMPLATE *)buf; WORD *p;
	memset(buf, 0, n * sizeof(WORD));
	t->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_MODALFRAME; t->cx = 100; t->cy = 50;
	p = (WORD *)(t + 1) + 3; *p++ = 8; memcpy(p, FACE, sizeof(FACE));
	return t;
}

int brain_open(int target)
{
	DWORD buf[32]; BrainBaby b[BRAIN_MAX_BABIES]; int n, k = -1, rows, i, slot = -1; bool made = false;
	BrainWin *w = win_for(target); char title[BRAIN_NAME_CAP + 20];
	n = list(b);
	if (n < 0) return 0;
	if (target != BRAIN_ALL && (k = find_baby(b, n, target)) < 0) { lg("brain sliders: not opened: no baby with id %d is in the game", target); return 0; }
	if (!w) {
		for (i = 0; i < BRAIN_MAX_WINDOWS && slot < 0; i++) if (!g_win[i].h) slot = i;
		for (i = 0; i < BRAIN_MAX_WINDOWS && slot < 0; i++) if (!g_win[i].open) { DestroyWindow(g_win[i].h); slot = i; }
		if (slot < 0) { lg("brain sliders: not opened: %d windows are open already", BRAIN_MAX_WINDOWS); return 0; }
		rows = named_rows();
		if (k >= 0 && drive_count(b[k].sprite) < rows) rows = drive_count(b[k].sprite);
		if (rows <= 0) { lg("brain sliders: not opened: %s has no drives to show (count %d)", k < 0 ? "the game" : b[k].name, rows); return 0; }
		w = &g_win[slot]; memset(w, 0, sizeof(*w)); w->target = target; w->rows = rows;
		for (i = 0; i < BRAIN_MAX_DRIVES; i++) w->setLast[i] = -1;
		if (!CreateDialogIndirectParamA(g_o.inst, blank((WORD *)buf, 64), NULL, win_proc, (LPARAM)w) || !w->h) {
			lg("brain sliders: not opened: CreateDialogIndirectParam failed (%lu)", GetLastError()); memset(w, 0, sizeof(*w)); return 0;
		}
		made = true;
	}
	if (k >= 0) { strncpy(w->name, b[k].name, BRAIN_NAME_CAP - 1); _snprintf(title, sizeof(title) - 1, "%s's brain", b[k].name); }
	else _snprintf(title, sizeof(title) - 1, "%s", BRAIN_TITLE_GLOBAL);
	title[sizeof(title) - 1] = 0;
	SetWindowTextA(w->h, title);
	refresh(w);
	if (!w->h) return 0;
	w->open = true; place(w);
	ShowWindow(w->h, SW_SHOWNORMAL); SetWindowPos(w->h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	if (made) lg("brain sliders: opened \"%s\" (%d drives%s)", title, w->rows, g_o.renameDrive >= 0 && g_o.renameDrive < w->rows && g_o.renameTo[0] ? "; one renamed" : "");
	return 1;
}

static bool menu_text(HMENU m, UINT item, UINT flag, char *out, int cap)
{
	int n = GetMenuStringA(m, item, out, cap - 1, flag);
	if (n <= 0) { out[0] = 0; return false; }
	out[cap - 1] = 0;
	return true;
}

static bool find_item(HMENU m, UINT id, HMENU *holder, char *caption, int capLen, int depth)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) {
		HMENU s = GetSubMenu(m, i);
		if (s) {
			if (depth < 8 && find_item(s, id, holder, caption, capLen, depth + 1)) {
				if (*holder == s && caption[0] == 0) menu_text(m, (UINT)i, MF_BYPOSITION, caption, capLen);
				return true;
			}
			continue;
		}
		if (GetMenuItemID(m, i) == id) { *holder = m; caption[0] = 0; return true; }
	}
	return false;
}

static bool petza_off(void) { return g_o.petza && !(g_o.petzaOurs && g_o.petzaOurs()); }

static void swallow(MSG *m) { m->message = WM_NULL; m->wParam = 0; m->lParam = 0; }

bool brain_filter(MSG *m)
{
	HWND main; UINT id;
	if (!g_running || !m || m->message != WM_COMMAND || HIWORD(m->wParam) != 0 || m->lParam != 0) return false;
	main = g_o.findMain ? g_o.findMain() : NULL;
	if (!main || m->hwnd != main) return false;
	id = LOWORD(m->wParam);
	if (g_o.menu && g_sub && id == BRAIN_ID_GLOBAL) { swallow(m); brain_open(BRAIN_ALL); return true; }
	if (g_o.menu && g_sub && id >= BRAIN_ID_FIRST && id <= BRAIN_ID_LAST) {
		int k = (int)(id - BRAIN_ID_FIRST);
		swallow(m);
		if (k < g_menuN) brain_open(g_menuIds[k]);
		return true;
	}
	if (petza_off()) {
		HMENU bar = GetMenu(main), holder = NULL; char text[BRAIN_LABEL_CAP + 20], caption[BRAIN_NAME_CAP + 8];
		bool isItem, isGlobal;
		if (!bar || !find_item(bar, id, &holder, caption, sizeof(caption), 0) || !holder) return false;
		if (!menu_text(holder, id, MF_BYCOMMAND, text, sizeof(text))) return false;
		isItem = strcmp(text, g_o.petzaItem) == 0;
		isGlobal = strcmp(text, g_o.petzaGlobal) == 0;
		if (!isItem && !isGlobal) return false;
		swallow(m);
		if (isGlobal) { lg("brain sliders: PetzA's \"%s\" chosen: ours instead", text); brain_open(BRAIN_ALL); return true; }
		{
			BrainBaby b[BRAIN_MAX_BABIES]; int n = list(b), k, hits = 0;
			for (k = 0; k < n; k++) if (strcmp(b[k].name, caption) == 0) hits++;
			if (hits == 0) { lg("brain sliders: PetzA's \"%s\" under \"%s\": no baby has that name; nothing opened", text, caption); return true; }
			lg("brain sliders: PetzA's \"%s\" under \"%s\" chosen: ours instead (%d %s of that name)", text, caption, hits, hits == 1 ? "baby" : "babyz");
			for (k = 0; k < n; k++) if (strcmp(b[k].name, caption) == 0) brain_open(b[k].id);
			return true;
		}
	}
	return false;
}

static bool id_in_tree(HMENU m, UINT id, int depth)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) {
		HMENU s = GetSubMenu(m, i);
		if (s == g_sub && g_sub) continue;
		if (GetMenuItemID(m, i) == id) return true;
		if (s && depth < 8 && id_in_tree(s, id, depth + 1)) return true;
	}
	return false;
}

static HMENU find_join(HMENU bar)
{
	int i, n = GetMenuItemCount(bar);
	for (i = 0; i < n; i++) {
		char txt[80], t2[80]; int a = 0, b = 0; HMENU s = GetSubMenu(bar, i);
		if (!s || !menu_text(bar, (UINT)i, MF_BYPOSITION, txt, sizeof(txt))) continue;
		for (; txt[a]; a++) if (txt[a] != '&') t2[b++] = txt[a];
		t2[b] = 0;
		if (_stricmp(t2, BRAIN_JOIN_CAPTION) == 0) return s;
	}
	return NULL;
}

static bool holds(HMENU m, HMENU sub)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) if (GetSubMenu(m, i) == sub) return true;
	return false;
}

void brain_poll(void)
{
	HWND w; HMENU bar, top; UINT id; int n;
	if (!g_running || !g_o.menu || g_menuRefused || g_hosted) return;
	w = g_o.findMain ? g_o.findMain() : NULL;
	if (!w || !IsWindow(w) || !(bar = GetMenu(w))) return;
	if (GetWindowThreadProcessId(w, NULL) != g_thread) { g_menuRefused = true; lg("brain sliders: the submenu is not added: the game window belongs to another thread than the hooks"); return; }
	top = find_join(bar);
	if (!top) { if (!g_noTopLogged) { g_noTopLogged = true; lg("brain sliders: no \"%s\" menu to join yet (babystepz_menu=0 keeps it away); PetzA's items are not greyed, and a choice of one opens these windows", BRAIN_JOIN_CAPTION); } return; }
	if (g_sub && IsMenu(g_sub) && holds(top, g_sub)) return;
	for (id = BRAIN_ID_GLOBAL; id <= BRAIN_ID_LAST; id++)
		if (id_in_tree(bar, id, 0)) { g_menuRefused = true; lg("brain sliders: the submenu is not added: command id 0x%04X is already used by an item in the game's menu bar", id); return; }
	if (!g_sub || !IsMenu(g_sub)) g_sub = CreatePopupMenu();
	if (!g_sub) { g_menuRefused = true; lg("brain sliders: the submenu is not added: CreatePopupMenu failed"); return; }
	n = GetMenuItemCount(top);
	if (n > 0 && !(GetMenuState(top, (UINT)(n - 1), MF_BYPOSITION) & MF_SEPARATOR)) AppendMenuA(top, MF_SEPARATOR, 0, NULL);
	if (!AppendMenuA(top, MF_POPUP | MF_STRING, (UINT_PTR)g_sub, BRAIN_SUBMENU)) { g_menuRefused = true; lg("brain sliders: the submenu is not added: AppendMenu failed (%lu)", GetLastError()); return; }
	g_top = top;
	DrawMenuBar(w);
	lg("brain sliders: \"%s\" joined the \"%s\" menu (filled with the babies when it opens)", BRAIN_SUBMENU, BRAIN_JOIN_CAPTION);
}

void brain_init_popup(HMENU m)
{
	BrainBaby b[BRAIN_MAX_BABIES]; int n, k, cap = (int)(BRAIN_ID_LAST - BRAIN_ID_FIRST + 1);
	if (!g_running || !m || m != g_sub) return;
	while (GetMenuItemCount(m) > 0) DeleteMenu(m, 0, MF_BYPOSITION);
	n = list(b);
	g_menuN = 0;
	for (k = 0; k < n && k < cap; k++) {
		char t[BRAIN_NAME_CAP * 2]; int a, o = 0;
		for (a = 0; b[k].name[a] && o < (int)sizeof(t) - 2; a++) { if (b[k].name[a] == '&') t[o++] = '&'; t[o++] = b[k].name[a]; }
		t[o] = 0;
		AppendMenuA(m, MF_STRING, BRAIN_ID_FIRST + (UINT)k, t[0] ? t : "(no name)");
		g_menuIds[k] = b[k].id; g_menuN++;
	}
	if (n <= 0) AppendMenuA(m, MF_STRING | MF_GRAYED, BRAIN_ID_FIRST, "(no babyz)");
	if (g_hosted) return;
	AppendMenuA(m, MF_SEPARATOR, 0, NULL);
	AppendMenuA(m, MF_STRING, BRAIN_ID_GLOBAL, BRAIN_MENU_GLOBAL);
}

HMENU brain_submenu(void) { return g_sub; }

HMENU brain_host(HMENU top)
{
	if (!g_running || !g_o.menu || !top || !IsMenu(top)) return NULL;
	if (!g_sub || !IsMenu(g_sub)) {
		g_sub = CreatePopupMenu();
		if (!g_sub) return NULL;
		lg("brain sliders: \"%s\" is in the Baby menu (filled with the babies when it opens)", BRAIN_SUBMENU);
	}
	g_top = top; g_hosted = true;
	if (GetMenuItemCount(g_sub) == 0) brain_init_popup(g_sub);
	return g_sub;
}
static const char *where(void) { return g_hosted ? "Baby" : BRAIN_JOIN_CAPTION; }

int brain_grey_petza(HMENU m)
{
	int i, n, greyed = 0;
	if (!g_running || !petza_off() || !m || m == g_sub || m == g_top || !g_sub || !g_top) return 0;
	n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) {
		char t[BRAIN_LABEL_CAP + 20]; int k;
		if (GetSubMenu(m, i) || !menu_text(m, (UINT)i, MF_BYPOSITION, t, sizeof(t))) continue;
		k = strcmp(t, g_o.petzaItem) == 0 ? 0 : strcmp(t, g_o.petzaGlobal) == 0 ? 1 : -1;
		if (k < 0) continue;
		if (!(GetMenuState(m, (UINT)i, MF_BYPOSITION) & MF_GRAYED)) { EnableMenuItem(m, (UINT)i, MF_BYPOSITION | MF_GRAYED); greyed++; }
		if (!g_greyLogged[k]) { g_greyLogged[k] = true; lg("brain sliders: PetzA's \"%s\" is greyed: the brain sliders open from %s > %s", t, where(), BRAIN_SUBMENU); }
	}
	return greyed;
}

bool brain_petza_form(HWND h)
{
	char cls[BRAIN_LABEL_CAP + 8], cap[160];
	if (!g_running || !g_o.petza || !g_o.petzaForm[0] || !h) return false;
	if (!GetClassNameA(h, cls, sizeof(cls)) || strcmp(cls, g_o.petzaForm) != 0) return false;
	cap[0] = 0; GetWindowTextA(h, cap, sizeof(cap));
	PostMessageA(h, WM_CLOSE, 0, 0);
	lg("brain sliders: PetzA's own brain sliders window (\"%s\") was closed: they open from %s > %s", cap, where(), BRAIN_SUBMENU);
	return true;
}

static LRESULT CALLBACK gm_hook(int code, WPARAM wp, LPARAM lp)
{
	if (code == HC_ACTION && wp == PM_REMOVE && lp) {
		__try { brain_filter((MSG *)lp); }
		__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X in the message hook", GetExceptionCode()); }
	}
	return CallNextHookEx(g_gm, code, wp, lp);
}

static LRESULT CALLBACK cwp_hook(int code, WPARAM wp, LPARAM lp)
{
	if (code == HC_ACTION && lp) {
		const CWPSTRUCT *c = (const CWPSTRUCT *)lp;
		if (c->message == WM_INITMENUPOPUP && g_sub && (HMENU)c->wParam == g_sub) {
			__try { brain_init_popup(g_sub); }
			__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X filling the submenu", GetExceptionCode()); }
		} else if (c->message == WM_INITMENUPOPUP) {
			__try { brain_grey_petza((HMENU)c->wParam); }
			__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X greying PetzA's items", GetExceptionCode()); }
		} else if (c->message == WM_SHOWWINDOW && c->wParam) {
			__try { brain_petza_form(c->hwnd); }
			__except (EXCEPTION_EXECUTE_HANDLER) { lg("brain sliders: exception 0x%08X closing PetzA's window", GetExceptionCode()); }
		}
	}
	return CallNextHookEx(g_cwp, code, wp, lp);
}

static void CALLBACK poll_timer(HWND, UINT, UINT_PTR, DWORD)
{
	__try { brain_poll(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_menuRefused = true; lg("brain sliders: exception 0x%08X joining the menu; the submenu is not added", GetExceptionCode()); }
}

bool brain_running(void) { return g_running; }

bool brain_start(const BrainOpts &o, char *why, unsigned cap)
{
	if (g_running) { say(why, cap, "already running"); return false; }
	if (!o.listBabies || !o.driveCount || !o.getDrive || !o.setDrive) { say(why, cap, "the babies or their drives cannot be reached"); return false; }
	if (o.rangeMax <= 0 || o.rangeMax > 10000) { say(why, cap, "a range of 0..%d", o.rangeMax); return false; }
	if (o.nLabels <= 0) { say(why, cap, "no labels"); return false; }
	if (o.petza && (!o.petzaItem[0] || !o.petzaGlobal[0] || !o.petzaForm[0])) { say(why, cap, "PetzA's captions or its form's class are not known"); return false; }
	g_o = o; g_menuRefused = false; g_noTopLogged = false; g_sub = NULL; g_top = NULL; g_menuN = 0; g_hosted = false;
	g_greyLogged[0] = g_greyLogged[1] = false;
	memset(g_win, 0, sizeof(g_win));
	g_thread = GetCurrentThreadId();
	g_running = true;
	if (why && cap) why[0] = 0;
	if (!o.noHooks) {
		g_gm = SetWindowsHookExA(WH_GETMESSAGE, gm_hook, NULL, g_thread);
		if (!g_gm) { g_running = false; say(why, cap, "SetWindowsHookEx (WH_GETMESSAGE) failed (%lu)", GetLastError()); return false; }
		if (o.menu || o.petza) {
			g_cwp = SetWindowsHookExA(WH_CALLWNDPROC, cwp_hook, NULL, g_thread);
			if (!g_cwp) { UnhookWindowsHookEx(g_gm); g_gm = NULL; g_running = false; say(why, cap, "SetWindowsHookEx (WH_CALLWNDPROC) failed (%lu)", GetLastError()); return false; }
		}
		if (o.menu) g_poll = SetTimer(NULL, 0, o.pollMs ? o.pollMs : 1000, poll_timer);
	}
	return true;
}

void brain_stop(void)
{
	int i;
	if (g_gm) { UnhookWindowsHookEx(g_gm); g_gm = NULL; }
	if (g_cwp) { UnhookWindowsHookEx(g_cwp); g_cwp = NULL; }
	if (g_poll) { KillTimer(NULL, g_poll); g_poll = 0; }
	for (i = 0; i < BRAIN_MAX_WINDOWS; i++) if (g_win[i].h) DestroyWindow(g_win[i].h);
	if (g_top && g_sub && IsMenu(g_top)) {
		int n = GetMenuItemCount(g_top);
		for (i = n - 1; i >= 0; i--) if (GetSubMenu(g_top, i) == g_sub) { RemoveMenu(g_top, (UINT)i, MF_BYPOSITION); break; }
	}
	if (g_sub && IsMenu(g_sub)) DestroyMenu(g_sub);
	g_sub = NULL; g_top = NULL; g_running = false; g_menuN = 0; g_hosted = false;
}
