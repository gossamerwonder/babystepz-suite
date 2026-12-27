#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "options_pins.h"
#include "bytepatch.h"
#include "options.h"

#define OPT_NAME_MAX   (OPT_LOADBG_BUF - (sizeof(OPT_WALL_DIR) - 1) - 1)
static_assert(OPT_NAME_MAX < OPT_WALL_CAP, "a name the engine can load must fit the setting");
#define OPT_SKIP_LOGS  12u

static OptionsEnv     g_env;
static BytePatch      g_p[OPT_PART_COUNT];
static DLGPROC        g_stock;

struct Entry { char file[OPT_NAME_MAX + 1]; };
struct Picker {
	HWND     h;
	Entry   *list;
	int      count;
	int      cur;
	char     root[MAX_PATH];
	char     dir[MAX_PATH];
	char     openName[OPT_WALL_CAP];
	HWND     scroll, name, preview;
	HBITMAP  bmp;
	int      bmpFor;
};
static Picker g_pk, g_api;

static void lg(const char *fmt, ...)
{
	char buf[700]; va_list ap; int n;
	if (!g_env.log) return;
	va_start(ap, fmt); n = _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(buf) - 1;
	buf[n] = 0;
	g_env.log("%s", buf);
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static unsigned char *shl(void) { return g_env.shlCell ? *g_env.shlCell : NULL; }

static void copy_str(char *dst, const char *src, unsigned cap)
{
	unsigned i;
	for (i = 0; i + 1 < cap && src[i]; i++) dst[i] = src[i];
	dst[i] = 0;
}

int opt_scroll_pos(int cur, int count, int code, int thumb)
{
	int p = cur;
	switch (code) {
	case SB_LINELEFT:      p = cur - 1; break;
	case SB_LINERIGHT:     p = cur + 1; break;
	case SB_PAGELEFT:      p = cur - (int)OPT_PAGE; break;
	case SB_PAGERIGHT:     p = cur + (int)OPT_PAGE; break;
	case SB_THUMBPOSITION:
	case SB_THUMBTRACK:    p = thumb; break;
	case SB_LEFT:          p = 0; break;
	case SB_RIGHT:         p = count - 1; break;
	default:               p = cur; break;
	}
	if (p > count - 1) p = count - 1;
	if (p < 0) p = 0;
	return p;
}

static unsigned u16(const unsigned char *b) { return b[0] | (b[1] << 8); }
static unsigned u32(const unsigned char *b) { return b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned)b[3] << 24); }

bool opt_bmp_header_ok(const unsigned char *b, unsigned n, char *why, unsigned cap)
{
	unsigned bisz;
	if (n < 54) return refuse(why, cap, "shorter than a bitmap's headers (%u bytes)", n);
	if (b[0] != 'B' || b[1] != 'M') return refuse(why, cap, "not a bitmap (it does not start with BM)");
	bisz = u32(b + 14);
	if (bisz < 40) return refuse(why, cap, "an old OS/2 bitmap header (%u bytes)", bisz);
	if ((int)u32(b + 18) <= 0 || (int)u32(b + 22) == 0) return refuse(why, cap, "no picture (%d x %d)", (int)u32(b + 18), (int)u32(b + 22));
	if (u16(b + 26) != 1) return refuse(why, cap, "%u planes, not 1", u16(b + 26));
	if (u16(b + 28) != 8) return refuse(why, cap, "%u bits per pixel, not 8 (the playpen takes 8-bit, 256-colour bitmaps)", u16(b + 28));
	if (u32(b + 30) != 0) return refuse(why, cap, "compressed (type %u), not a plain BI_RGB bitmap", u32(b + 30));
	if (u32(b + 10) < 14 + bisz) return refuse(why, cap, "its pixels start inside its headers (%u)", u32(b + 10));
	return true;
}

static void base_units(HWND h, int *bx, int *by)
{
	RECT r = { 0, 0, 4, 8 };
	MapDialogRect(h, &r);
	*bx = r.right; *by = r.bottom;
}
static int px(int v, int bx) { return MulDiv(v, bx, 4); }
static int py(int v, int by) { return MulDiv(v, by, 8); }

static bool near1(int a, int b) { return a - b <= 1 && b - a <= 1; }

static bool child_is_at(HWND h, HWND c, int x, int y, int cx, int cy, int bx, int by)
{
	RECT r;
	if (!GetWindowRect(c, &r)) return false;
	MapWindowPoints(NULL, h, (POINT *)&r, 2);
	return near1(r.left, px(x, bx)) && near1(r.top, py(y, by)) && near1(r.right - r.left, px(cx, bx)) && near1(r.bottom - r.top, py(cy, by));
}

static bool is_button_kind(HWND c, unsigned kind)
{
	char cls[16];
	if (!GetClassNameA(c, cls, sizeof(cls)) || _stricmp(cls, "Button") != 0) return false;
	return ((unsigned)GetWindowLongA(c, GWL_STYLE) & 0xFu) == kind;
}

static HWND find_at(HWND h, unsigned id, int x, int y, int cx, int cy, int bx, int by)
{
	HWND c, found = NULL; int n = 0;
	for (c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
		if (((unsigned)GetDlgCtrlID(c) & 0xFFFFu) != (id & 0xFFFFu)) continue;
		if (!child_is_at(h, c, x, y, cx, cy, bx, by)) continue;
		found = c; n++;
	}
	return n == 1 ? found : NULL;
}

static void hide(HWND c) { ShowWindow(c, SW_HIDE); EnableWindow(c, FALSE); }

static bool hide_startup(HWND h, int bx, int by)
{
	static const int box[4] = { OPT_RECT_STARTUP_BOX }, grp[4] = { OPT_RECT_STARTUP_GROUP };
	HWND b = GetDlgItem(h, OPT_STARTUP_ID), g, mv[sizeof(OPT_MOVES) / sizeof(OPT_MOVES[0])]; char text[32]; unsigned i;
	if (!b || !is_button_kind(b, BS_AUTOCHECKBOX) || !child_is_at(h, b, box[0], box[1], box[2], box[3], bx, by)) {
		lg("options: the General Options dialog has no startup checkbox where the template puts it (id %u, an auto-checkbox at %d,%d): the dialog is left as it is", OPT_STARTUP_ID, box[0], box[1]);
		return false;
	}
	g = find_at(h, 0xFFFFu, grp[0], grp[1], grp[2], grp[3], bx, by);
	if (g && (!is_button_kind(g, BS_GROUPBOX) || !GetWindowTextA(g, text, sizeof(text)) || strcmp(text, OPT_STARTUP_GROUP_TEXT) != 0)) g = NULL;
	hide(b);
	if (!g) {
		lg("options: the startup checkbox is hidden, but its \"%s\" group was not found where the template puts it: the group stays and nothing moves", OPT_STARTUP_GROUP_TEXT);
		return false;
	}
	hide(g);
	for (i = 0; i < sizeof(OPT_MOVES) / sizeof(OPT_MOVES[0]); i++) {
		mv[i] = find_at(h, OPT_MOVES[i].id, OPT_MOVES[i].x, OPT_MOVES[i].y, OPT_MOVES[i].cx, OPT_MOVES[i].cy, bx, by);
		if (!mv[i]) {
			lg("options: the startup checkbox and its group are hidden, but control %u of the column below (id %04X at %d,%d) was not found where the template puts it: nothing moves up",
			   i, OPT_MOVES[i].id, OPT_MOVES[i].x, OPT_MOVES[i].y);
			return false;
		}
	}
	for (i = 0; i < sizeof(OPT_MOVES) / sizeof(OPT_MOVES[0]); i++)
		SetWindowPos(mv[i], NULL, px(OPT_MOVES[i].x, bx), py(OPT_MOVES[i].y - (int)OPT_MOVE_UP_DLU, by), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	return true;
}

static void resize_dialog(HWND h, int cx, int cy, int bx, int by)
{
	RECT cr, wr; int dw, dh, x, y, w, hh; HMONITOR mon; MONITORINFO mi;
	if (!GetClientRect(h, &cr) || !GetWindowRect(h, &wr)) return;
	dw = px(cx, bx) - (cr.right - cr.left);
	dh = py(cy, by) - (cr.bottom - cr.top);
	if (!dw && !dh) return;
	w = wr.right - wr.left + dw; hh = wr.bottom - wr.top + dh;
	x = wr.left - dw / 2; y = wr.top - dh / 2;
	mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
	mi.cbSize = sizeof(mi);
	if (mon && GetMonitorInfoA(mon, &mi)) {
		if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
		if (y + hh > mi.rcWork.bottom) y = mi.rcWork.bottom - hh;
		if (x < mi.rcWork.left) x = mi.rcWork.left;
		if (y < mi.rcWork.top) y = mi.rcWork.top;
	}
	SetWindowPos(h, NULL, x, y, w, hh, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void free_list(Picker &k)
{
	if (k.bmp) DeleteObject(k.bmp);
	if (k.list) HeapFree(GetProcessHeap(), 0, k.list);
	memset(&k, 0, sizeof(k));
	k.bmpFor = -1;
}

static void free_picker(void) { free_list(g_pk); }

static int cmp_entry(const void *a, const void *b) { return _stricmp(((const Entry *)a)->file, ((const Entry *)b)->file); }

static bool ends_bmp(const char *s)
{
	size_t n = strlen(s);
	return n > 4 && _stricmp(s + n - 4, ".bmp") == 0;
}

static bool read_head(const char *path, unsigned char *b, unsigned *n)
{
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL); DWORD got = 0; BOOL ok;
	if (f == INVALID_HANDLE_VALUE) return false;
	ok = ReadFile(f, b, 54, &got, NULL);
	CloseHandle(f);
	*n = got;
	return ok != FALSE;
}

static void build_list(Picker &k)
{
	char pat[MAX_PATH + 8], path[MAX_PATH + OPT_NAME_MAX + 8], why[200]; WIN32_FIND_DATAA fd; HANDLE f; unsigned char head[54]; unsigned n, skipped = 0;
	unsigned max = g_env.listMax && g_env.listMax < OPT_LIST_MAX ? g_env.listMax : OPT_LIST_MAX; bool full = false;
	k.list = (Entry *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max * sizeof(Entry));
	if (!k.list) return;
	k.count = 1;
	_snprintf(pat, sizeof(pat) - 1, "%s*.bmp", k.dir); pat[sizeof(pat) - 1] = 0;
	f = FindFirstFileA(pat, &fd);
	if (f == INVALID_HANDLE_VALUE) { lg("options: wallpaper picker: no .bmp files in %s (the list is the default alone)", k.dir); return; }
	do {
		size_t len = strlen(fd.cFileName);
		const char *bad = NULL;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		if (!ends_bmp(fd.cFileName)) continue;
		if (len > OPT_NAME_MAX || strlen(k.dir) + len >= MAX_PATH) bad = "its name is too long for the game's path buffer";
		else {
			_snprintf(path, sizeof(path) - 1, "%s%s", k.dir, fd.cFileName); path[sizeof(path) - 1] = 0;
			if (!read_head(path, head, &n)) bad = "it could not be read";
			else if (!opt_bmp_header_ok(head, n, why, sizeof(why))) bad = why;
		}
		if (bad) {
			if (skipped < OPT_SKIP_LOGS) lg("options: wallpaper picker: %s left out: %s", fd.cFileName, bad);
			skipped++;
			continue;
		}
		if ((unsigned)k.count >= max) { full = true; continue; }
		copy_str(k.list[k.count].file, fd.cFileName, sizeof(k.list[0].file));
		k.count++;
	} while (FindNextFileA(f, &fd));
	FindClose(f);
	qsort(k.list + 1, k.count - 1, sizeof(Entry), cmp_entry);
	lg("options: wallpaper picker: %d picture%s in %s%s", k.count - 1, k.count == 2 ? "" : "s", k.dir,
	   skipped ? (skipped > OPT_SKIP_LOGS ? " (more files left out than named above)" : " (the files named above were left out)") : "");
	if (full) lg("options: wallpaper picker: the list stops at %u pictures; the others are not shown", max - 1);
}

static bool scan(Picker &k)
{
	unsigned char *s = shl(); int i;
	if (!s) return false;
	copy_str(k.root, (const char *)s + OFF_Opt_Root, sizeof(k.root));
	_snprintf(k.dir, sizeof(k.dir) - 1, "%s%s", k.root, OPT_WALL_DIR); k.dir[sizeof(k.dir) - 1] = 0;
	copy_str(k.openName, (const char *)s + OFF_Opt_Wallpaper, sizeof(k.openName));
	build_list(k);
	if (!k.list) return false;
	k.cur = 0;
	for (i = 1; i < k.count; i++) if (_stricmp(k.list[i].file, k.openName) == 0) { k.cur = i; break; }
	return true;
}

static void display_name(const Picker &k, int i, char *out, unsigned cap)
{
	size_t n;
	if (i <= 0 || i >= k.count) { copy_str(out, "(Default)", cap); return; }
	copy_str(out, k.list[i].file, cap);
	n = strlen(out);
	if (n > 4 && _stricmp(out + n - 4, ".bmp") == 0) out[n - 4] = 0;
}

static void select_pick(int i)
{
	char nm[OPT_NAME_MAX + 1];
	g_pk.cur = i;
	SetScrollPos(g_pk.scroll, SB_CTL, i, TRUE);
	display_name(g_pk, i, nm, sizeof(nm));
	SetWindowTextA(g_pk.name, nm);
	InvalidateRect(g_pk.preview, NULL, FALSE);
}

static HWND make(HWND h, const char *cls, const char *text, DWORD style, const int r[4], unsigned id, HFONT font, int bx, int by)
{
	HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, px(r[0], bx), py(r[1], by), px(r[2], bx), py(r[3], by),
	                         h, (HMENU)(UINT_PTR)id, (HINSTANCE)GetWindowLongPtrA(h, GWLP_HINSTANCE), NULL);
	if (c && font) SendMessageA(c, WM_SETFONT, (WPARAM)font, FALSE);
	return c;
}

static bool build_picker(HWND h, int bx, int by)
{
	static const int rg[4] = { OPT_RECT_GROUP }, rp[4] = { OPT_RECT_PREVIEW }, rs[4] = { OPT_RECT_SCROLL }, rn[4] = { OPT_RECT_NAME }, rh[4] = { OPT_RECT_HINT };
	unsigned char *s = shl(); HFONT font; HWND grp, hint; SCROLLINFO si; char text[200]; int i;
	if (!s) { lg("options: wallpaper picker: g_ShlGlobals is not there: no picker"); return false; }
	if (GetDlgItem(h, OPT_ID_GROUP) || GetDlgItem(h, OPT_ID_PREVIEW) || GetDlgItem(h, OPT_ID_SCROLL) || GetDlgItem(h, OPT_ID_NAME) || GetDlgItem(h, OPT_ID_HINT)) {
		lg("options: wallpaper picker: the dialog already has a control with one of the picker's ids: no picker");
		return false;
	}
	free_picker();
	if (!scan(g_pk)) { lg("options: wallpaper picker: no memory for the list: no picker"); free_picker(); return false; }
	font = (HFONT)SendMessageA(h, WM_GETFONT, 0, 0);
	grp = make(h, "BUTTON", "Playpen Wallpaper", BS_GROUPBOX, rg, OPT_ID_GROUP, font, bx, by);
	g_pk.preview = make(h, "STATIC", "", SS_OWNERDRAW, rp, OPT_ID_PREVIEW, font, bx, by);
	g_pk.scroll = make(h, "SCROLLBAR", "", WS_TABSTOP | OPT_SCROLL_STYLE, rs, OPT_ID_SCROLL, font, bx, by);
	g_pk.name = make(h, "STATIC", "", SS_NOPREFIX | SS_ENDELLIPSIS | OPT_NAME_STYLE, rn, OPT_ID_NAME, font, bx, by);
	if (g_pk.count > 1) _snprintf(text, sizeof(text) - 1, "%d wallpaper%s in Resource\\Wallpaper. Add 8-bit .bmp files there for more; the Playpen tiles the picture.", g_pk.count - 1, g_pk.count == 2 ? "" : "s");
	else _snprintf(text, sizeof(text) - 1, "No wallpapers yet: put 8-bit .bmp files in the Resource\\Wallpaper folder. The Playpen tiles the picture.");
	text[sizeof(text) - 1] = 0;
	hint = make(h, "STATIC", text, SS_NOPREFIX, rh, OPT_ID_HINT, font, bx, by);
	if (!grp || !g_pk.preview || !g_pk.scroll || !g_pk.name || !hint) {
		HWND made[5] = { grp, g_pk.preview, g_pk.scroll, g_pk.name, hint };
		for (i = 0; i < 5; i++) if (made[i]) DestroyWindow(made[i]);
		lg("options: wallpaper picker: a control could not be made (error %lu): no picker", GetLastError());
		free_picker();
		return false;
	}
	memset(&si, 0, sizeof(si));
	si.cbSize = sizeof(si); si.fMask = SIF_RANGE | SIF_POS; si.nMin = 0; si.nMax = g_pk.count - 1; si.nPos = g_pk.cur;
	SetScrollInfo(g_pk.scroll, SB_CTL, &si, TRUE);
	EnableWindow(g_pk.scroll, g_pk.count > 1);
	g_pk.bmpFor = -1;
	g_pk.h = h;
	select_pick(g_pk.cur);
	lg("options: wallpaper picker: the setting reads \"%s\" (%s)", g_pk.openName, g_pk.cur ? "listed" : "not a listed picture: the default is shown");
	return true;
}

static HBITMAP load_pic(const Picker &k, int i)
{
	char path[MAX_PATH + OPT_NAME_MAX + 8]; unsigned char *s = shl();
	if (i <= 0 || i >= k.count) {
		HINSTANCE ri = s ? *(HINSTANCE *)(s + OFF_Opt_ResInst) : NULL;
		return ri ? (HBITMAP)LoadImageA(ri, MAKEINTRESOURCEA(OPT_DEFAULT_BITMAP), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION) : NULL;
	}
	_snprintf(path, sizeof(path) - 1, "%s%s", k.dir, k.list[i].file); path[sizeof(path) - 1] = 0;
	return (HBITMAP)LoadImageA(NULL, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
}

static void draw_preview(const DRAWITEMSTRUCT *d)
{
	RECT rc = d->rcItem;
	if (g_pk.bmpFor != g_pk.cur) {
		if (g_pk.bmp) DeleteObject(g_pk.bmp);
		g_pk.bmp = load_pic(g_pk, g_pk.cur);
		g_pk.bmpFor = g_pk.cur;
	}
	BITMAP bm; HDC src = NULL; HGDIOBJ old = NULL;
	memset(&bm, 0, sizeof(bm));
	if (g_pk.bmp && GetObjectA(g_pk.bmp, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight != 0 && (src = CreateCompatibleDC(d->hDC)) != NULL) {
		int w = bm.bmWidth, hgt = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight, x, y;
		old = SelectObject(src, g_pk.bmp);
		for (y = rc.top; y < rc.bottom; y += hgt)
			for (x = rc.left; x < rc.right; x += w)
				BitBlt(d->hDC, x, y, rc.right - x < w ? rc.right - x : w, rc.bottom - y < hgt ? rc.bottom - y : hgt, src, 0, 0, SRCCOPY);
		SelectObject(src, old);
		DeleteDC(src);
	} else {
		FillRect(d->hDC, &rc, GetSysColorBrush(COLOR_BTNFACE));
		SetBkMode(d->hDC, TRANSPARENT);
		DrawTextA(d->hDC, "?", 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	DrawEdge(d->hDC, &rc, BDR_SUNKENOUTER, BF_RECT);
}

static_assert(OPT_LIST_MAX <= 0xFFFFu, "the scroll message carries the thumb in 16 bits");
static void on_scroll(int code, int thumb)
{
	int p = opt_scroll_pos(g_pk.cur, g_pk.count, code, thumb);
	if (p != g_pk.cur) select_pick(p);
}

typedef void          (__fastcall *ThisVoid)(void *self, void *edx);
typedef unsigned char (__fastcall *ThisBool)(void *self, void *edx);

static bool apply_pick(const Picker &k, int pick, const char *before, bool chestChanged)
{
	unsigned char *s = shl(), *here; char name[OPT_WALL_CAP]; void **vt; bool reload, reloaded = false;
	if (!s) { lg("options: wallpaper picker: g_ShlGlobals is gone: the pick is not saved"); return false; }
	if (pick <= 0 || pick >= k.count) {
		name[0] = 0;
		if (g_env.getPetzString) g_env.getPetzString((int)OPT_DEFAULT_STRING, name, sizeof(name));
		name[sizeof(name) - 1] = 0;
		if (!name[0]) { lg("options: wallpaper picker: the game's default name (string %u) is empty: the setting is left as it was", OPT_DEFAULT_STRING); return false; }
	} else copy_str(name, k.list[pick].file, sizeof(name));
	copy_str((char *)s + OFF_Opt_Wallpaper, name, OPT_WALL_CAP);
	if (g_env.saveGlobals) ((ThisVoid)g_env.saveGlobals)(s, NULL);
	reload = chestChanged || _stricmp(name, before) != 0;
	here = g_env.hereCell ? *g_env.hereCell : NULL;
	if (reload && here) {
		vt = *(void ***)here;
		if (((ThisBool)vt[OPT_VT_USESBG / 4])(here, NULL) & 0xFF) { ((ThisVoid)vt[OPT_VT_LOADBG / 4])(here, NULL); reloaded = true; }
	}
	lg("options: wallpaper picker: the Playpen wallpaper is \"%s\"%s (saved)%s", name, pick > 0 ? "" : " (the default)",
	   reloaded ? "; the room being viewed shows a wallpaper, and it was reloaded" : reload ? "; the room being viewed shows none: the playpen loads it when she goes there" : "");
	return true;
}

static void on_init(HWND h)
{
	int bx, by; bool moved = false, picker = false;
	base_units(h, &bx, &by);
	if (g_env.hideStartup) moved = hide_startup(h, bx, by);
	if (g_env.picker) picker = build_picker(h, bx, by);
	if (moved || picker) resize_dialog(h, picker ? (int)OPT_NEW_CX : (int)OPT_DLG_CX, moved ? (int)OPT_NEW_CY : (int)OPT_DLG_CY, bx, by);
}

static INT_PTR CALLBACK opt_dlgproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	INT_PTR r;
	switch (m) {
	case WM_HSCROLL:
		if (l && GetDlgCtrlID((HWND)l) == (int)OPT_ID_SCROLL) {
			__try { if (g_pk.h == h && (HWND)l == g_pk.scroll) on_scroll(LOWORD(w), HIWORD(w)); }
			__except (EXCEPTION_EXECUTE_HANDLER) { lg("options: exception 0x%08X in the picker's scroll", GetExceptionCode()); }
			return TRUE;
		}
		break;
	case WM_DRAWITEM:
		if (w == OPT_ID_PREVIEW && g_pk.h == h) {
			__try { draw_preview((const DRAWITEMSTRUCT *)l); }
			__except (EXCEPTION_EXECUTE_HANDLER) { lg("options: exception 0x%08X drawing the picker's preview", GetExceptionCode()); }
			return TRUE;
		}
		break;
	case WM_COMMAND:
		if (LOWORD(w) == IDOK && g_pk.h == h) {
			int pick = g_pk.cur; bool changed = false;
			__try { changed = g_env.chestCur && g_env.chestOrig && *g_env.chestCur != *g_env.chestOrig; }
			__except (EXCEPTION_EXECUTE_HANDLER) { changed = true; }
			r = g_stock(h, m, w, l);
			__try { apply_pick(g_pk, pick, g_pk.openName, changed); }
			__except (EXCEPTION_EXECUTE_HANDLER) { lg("options: exception 0x%08X saving the picked wallpaper", GetExceptionCode()); }
			return r;
		}
		break;
	case WM_DESTROY:
		r = g_stock(h, m, w, l);
		if (g_pk.h == h) {
			__try { free_picker(); }
			__except (EXCEPTION_EXECUTE_HANDLER) { memset(&g_pk, 0, sizeof(g_pk)); }
		}
		return r;
	}
	r = g_stock(h, m, w, l);
	if (m == WM_INITDIALOG) {
		__try { on_init(h); }
		__except (EXCEPTION_EXECUTE_HANDLER) { lg("options: exception 0x%08X changing the General Options dialog (it may be half changed)", GetExceptionCode()); }
	}
	return r;
}

void options_init(const OptionsEnv &env)
{
	g_env = env;
	g_stock = (DLGPROC)env.stockProc;
	if (!g_pk.h) g_pk.bmpFor = -1;
}

bool options_install_dialog(char *why, unsigned cap)
{
	BytePatch &p = g_p[OPT_DIALOG_PROC]; unsigned a;
	if (p.installed) return refuse(why, cap, "already installed");
	if (!g_env.win[OPT_DIALOG_PROC]) return refuse(why, cap, "the dialog's start is not given");
	if (!g_stock) return refuse(why, cap, "the dialog's own procedure is not given");
	memset(&p, 0, sizeof(p));
	p.at = g_env.win[OPT_DIALOG_PROC]; p.stock = EXPECT_Opt_ProcCall; p.len = OPT_PROCCALL_LEN;
	memcpy(p.wanted, EXPECT_Opt_ProcCall, p.len);
	a = (unsigned)(UINT_PTR)opt_dlgproc;
	memcpy(p.wanted + OPT_PROCCALL_SITE_OFF, &a, OPT_PROCCALL_SITE_LEN);
	return bytepatch_install(p, why, cap);
}

bool options_holds(OptPart part, char *why, unsigned cap)
{
	if (part >= OPT_PART_COUNT) return refuse(why, cap, "no such part");
	return bytepatch_holds(g_p[part], why, cap);
}

bool options_installed(OptPart part) { return part < OPT_PART_COUNT && g_p[part].installed; }

bool options_remove(OptPart part)
{
	if (part >= OPT_PART_COUNT) return false;
	return bytepatch_remove(g_p[part]);
}

int options_wall_scan(void)
{
	free_list(g_api);
	if (!g_env.wallOk) return 0;
	return scan(g_api) ? g_api.count : 0;
}

const char *options_wall_file(int i) { return i >= 0 && i < g_api.count ? g_api.list[i].file : NULL; }

void options_wall_label(int i, char *out, unsigned cap) { if (out && cap) display_name(g_api, i, out, cap); }

int options_wall_current(void) { return g_api.list ? g_api.cur : -1; }

HBITMAP options_wall_bitmap(int i) { return i >= 0 && i < g_api.count ? load_pic(g_api, i) : NULL; }

bool options_wall_set(int i)
{
	unsigned char *s = shl(); char before[OPT_WALL_CAP];
	if (i < 0 || i >= g_api.count || !s) return false;
	copy_str(before, (const char *)s + OFF_Opt_Wallpaper, sizeof(before));
	if (!apply_pick(g_api, i, before, false)) return false;
	copy_str(g_api.openName, (const char *)s + OFF_Opt_Wallpaper, sizeof(g_api.openName));
	g_api.cur = i;
	return true;
}

void options_wall_free(void) { free_list(g_api); }

void *options_dlgproc(void) { return (void *)opt_dlgproc; }
int options_pick(void) { return g_pk.h ? g_pk.cur : -1; }
int options_list_count(void) { return g_pk.h ? g_pk.count : 0; }
const char *options_list_file(int i) { return g_pk.h && i >= 0 && i < g_pk.count ? g_pk.list[i].file : NULL; }

void options_reset(void)
{
	memset(g_p, 0, sizeof(g_p));
	free_picker();
	free_list(g_api);
}
