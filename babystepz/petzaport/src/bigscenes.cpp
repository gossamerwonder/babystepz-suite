#include "bigscenes.h"
#include <limits.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#define SITE_MAX 8
static BsEnv g_e;
static bool g_on = false;
static unsigned char g_ours[BSS_COUNT][SITE_MAX];
static bool g_stockOnly = false;
static const void *g_area = NULL;
static int g_picW = 0, g_picH = 0;
static int g_prevW = 0, g_prevH = 0;
static int g_goes = 0, g_moved = 0, g_faults = 0;

static bool no(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}
static int least(int a, int b) { return a < b ? a : b; }
static int most(int a, int b) { return a > b ? a : b; }

static bool can_read(const void *p, unsigned n)
{
	MEMORY_BASIC_INFORMATION m; const char *a = (const char *)p;
	if ((UINT_PTR)a < 0x10000u || ((UINT_PTR)a & 3u) || VirtualQuery(a, &m, sizeof(m)) != sizeof(m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
	return a + n <= (const char *)m.BaseAddress + m.RegionSize;
}
static const char *map_of(const void *area)
{
	__try { const char *m = *(const char *const *)((const char *)area + g_e.mapOff); return can_read(m, 4) && *(const void *const *)m == g_e.mapVtable ? m : NULL; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return NULL; }
}
static bool map_size(const void *area, int *w, int *h)
{
	const char *m = map_of(area); int rows, cols, s;
	if (!m || !can_read(m, (unsigned)most(most((int)g_e.mapRows, (int)g_e.mapCols), (int)g_e.mapScale) + 4)) return false;
	__try {
		rows = *(const int *)(m + g_e.mapRows); cols = *(const int *)(m + g_e.mapCols); s = *(const int *)(m + g_e.mapScale);
		if (s < 1 || rows < 1 || cols < 1 || s > BS_SIZE_MAX || rows > BS_SIZE_MAX / s || cols > BS_SIZE_MAX / s) return false;
		*w = cols * s; *h = rows * s;
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void scene_size(const void *area, int *w, int *h)
{
	int mw, mh, c[4];
	*w = g_e.stockW; *h = g_e.stockH;
	if (!g_stockOnly && g_e.crop && g_e.crop(area, c)) { *w = c[2]; *h = c[3]; return; }
	if (g_stockOnly || !map_size(area, &mw, &mh)) return;
	if (area == g_area && g_picW > 0) { mw = least(mw, g_picW); mh = least(mh, g_picH); }
	*w = most(*w, mw); *h = most(*h, mh);
}

extern "C" int __stdcall bs_width(const void *area)  { int w, h; scene_size(area, &w, &h); return w; }
extern "C" int __stdcall bs_height(const void *area) { int w, h; scene_size(area, &w, &h); return h; }
extern "C" int bs_this_disp = 0;
static void __declspec(naked) width_stub(void)
{
	__asm {
		push eax
		mov  ecx, bs_this_disp
		push dword ptr [ebp + ecx]
		call bs_width
		pop  ecx
		lea  ecx, [ecx + ecx]
		add  ecx, eax
		ret
	}
}
static void __declspec(naked) height_stub(void)
{
	__asm {
		push ecx
		mov  ecx, bs_this_disp
		push dword ptr [ebp + ecx]
		call bs_height
		pop  ecx
		add  ecx, eax
		ret
	}
}

typedef void (__fastcall *FnMax)(void *area, void *, long *w, long *h);
typedef void (__fastcall *FnMove)(void *area, void *, int shown);
typedef void (__fastcall *FnOrigin)(void *area, void *, long *x, long *y, long w, long h);
typedef void *(__fastcall *FnLoadLoc)(void *area, void *, const char *name, int *loc);
static void *slot(void *area, unsigned off) { return *(void **)(*(char **)area + off); }

static void max_of(void *area, int *w, int *h)
{
	long x = LONG_MAX, y = LONG_MAX;
	((FnMax)slot(area, g_e.slotMax))(area, 0, &x, &y);
	*w = (int)x; *h = (int)y;
}

void bs_start(RECT &r, int stockW, int stockH, int maxW, int maxH, const RECT &work)
{
	int w = least(least(stockW, maxW), work.right - work.left), h = least(least(stockH, maxH), work.bottom - work.top);
	LONG cx = r.left + (r.right - r.left) / 2, cy = r.top + (r.bottom - r.top) / 2;
	r.left = cx - w / 2; r.right = r.left + w; r.top = cy - h / 2; r.bottom = r.top + h;
	if (r.right > work.right) OffsetRect(&r, work.right - r.right, 0);
	if (r.bottom > work.bottom) OffsetRect(&r, 0, work.bottom - r.bottom);
	if (r.left < work.left) OffsetRect(&r, work.left - r.left, 0);
	if (r.top < work.top) OffsetRect(&r, 0, work.top - r.top);
}

static int fit_one(int cur, int prev, int max, bool exact)
{
	bool whole = prev > 0 && (exact ? cur == prev : cur >= prev);
	return whole ? max : least(cur, max);
}
static void place_one(LONG &lo, LONG &hi, int size, int workLo, int workHi)
{
	LONG at = lo + (hi - lo - size) / 2;
	at = most(least(at, workHi - size), workLo);
	lo = at; hi = at + size;
}
bool bs_fit(RECT &r, int prevW, int prevH, int maxW, int maxH, bool exact, const RECT &work)
{
	int w = fit_one(r.right - r.left, prevW, maxW, exact), h = fit_one(r.bottom - r.top, prevH, maxH, exact);
	bool dw = w != r.right - r.left, dh = h != r.bottom - r.top;
	if (dw) place_one(r.left, r.right, w, work.left, work.right);
	if (dh) place_one(r.top, r.bottom, h, work.top, work.bottom);
	return dw || dh;
}

static void monitor_of(const RECT &r, MONITORINFO &mi) { mi.cbSize = sizeof(mi); GetMonitorInfoA(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi); }

static void read_picture(void *area)
{
	const char *port = *g_e.stage ? *(const char *const *)(*g_e.stage + g_e.stagePort) : NULL;
	g_area = area;
	g_picW = port ? *(const int *)(port + g_e.portW) : 0; g_picH = port ? *(const int *)(port + g_e.portH) : 0;
}

struct Go { int maxW, maxH; bool changed; };
static void before_move(void *area, Go &g)
{
	RECT r; MONITORINFO mi; bool first = g_prevW == 0; int mw = 0, mh = 0, w, h; char name[64] = "";
	read_picture(area);
	max_of(area, &g.maxW, &g.maxH);
	if (first) {
		g_stockOnly = true; max_of(area, &g_prevW, &g_prevH); g_stockOnly = false;
		if (g.maxW > g_prevW || g.maxH > g_prevH) {
			g_e.loc[0] = g_e.loc[1] = 0; g_e.loc[2] = g.maxW; g_e.loc[3] = g.maxH;
			((FnLoadLoc)slot(area, g_e.slotLoadLoc))(area, 0, g_e.locName, g_e.loc);
		}
	}
	SetRect(&r, g_e.loc[0], g_e.loc[1], g_e.loc[2], g_e.loc[3]);
	monitor_of(r, mi);
	if (first && g_e.startStock) {
		unsigned char *shown = (unsigned char *)&g_e.loc[4];
		bs_start(r, g_prevW, g_prevH, g.maxW, g.maxH, mi.rcWork);
		g.changed = shown[0] || shown[1] || r.left != g_e.loc[0] || r.top != g_e.loc[1] || r.right != g_e.loc[2] || r.bottom != g_e.loc[3];
		if (shown[0] || shown[1]) g_e.log("playscene size: the saved window was %s: it opens as a window", shown[1] ? "maximised" : "minimised");
		shown[0] = shown[1] = 0;
	} else
		g.changed = bs_fit(r, g_prevW, g_prevH, g.maxW, g.maxH, first, mi.rcWork);
	if (g.changed) { g_e.loc[0] = r.left; g_e.loc[1] = r.top; g_e.loc[2] = r.right; g_e.loc[3] = r.bottom; g_moved++; }
	g_goes++;
	scene_size(area, &w, &h); map_size(area, &mw, &mh);
	if (g_e.sceneName && !g_e.sceneName(name, sizeof(name))) name[0] = 0;
	if (g.changed || w != g_e.stockW || h != g_e.stockH)
		g_e.log("playscene size: \"%s\" is %dx%d (picture %dx%d, surface map %dx%d); the window may be %dx%d with its frame, and is %ldx%ld at (%ld,%ld)%s",
		        name, w, h, g_picW, g_picH, mw, mh, g.maxW, g.maxH, r.right - r.left, r.bottom - r.top, r.left, r.top, g.changed ? ": made to fit" : "");
	if (mw > 0 && (mw != g_picW || mh != g_picH) && (w != g_e.stockW || h != g_e.stockH || mw < g_e.stockW || mh < g_e.stockH))
		g_e.log("playscene size: \"%s\": its picture and its surface map are not the same size: only what both cover is shown", name);
}
static void after_move(void *area, const Go &g)
{
	HWND w = g_e.window(); WINDOWPLACEMENT p; MONITORINFO mi; long x = 0, y = 0; RECT r;
	bool other = g.maxW != g_prevW || g.maxH != g_prevH;
	g_prevW = g.maxW; g_prevH = g.maxH;
	if (!other || !w) return;
	GetWindowRect(w, &r);
	if (IsIconic(w)) {
		p.length = sizeof(p);
		if (!GetWindowPlacement(w, &p)) return;
		SetRect(&r, g_e.loc[0], g_e.loc[1], g_e.loc[2], g_e.loc[3]);
		monitor_of(r, mi); OffsetRect(&r, mi.rcMonitor.left - mi.rcWork.left, mi.rcMonitor.top - mi.rcWork.top);
		p.rcNormalPosition = r; p.showCmd = SW_SHOWMINNOACTIVE;
		SetWindowPlacement(w, &p);
	} else if (IsZoomed(w)) {
		monitor_of(r, mi);
		((FnOrigin)slot(area, g_e.slotOrigin))(area, 0, &x, &y, g.maxW, g.maxH);
		SetWindowPos(w, NULL, x + mi.rcMonitor.left, y + mi.rcMonitor.top, g.maxW, g.maxH, SWP_NOZORDER | SWP_NOACTIVATE);
	}
}
static void fault(DWORD code, const char *when) { g_stockOnly = false; if (g_faults++ < 3) g_e.log("playscene size: exception 0x%08X %s the game moved its window; the window stays as the game has it", code, when); }

static bool refit(void *area, bool whole)
{
	Go g = { 0, 0, false }; RECT r; MONITORINFO mi; HWND w = g_e.window(); bool plain; char name[64] = "";
	if (!w || area != g_area || !map_of(area)) return false;
	max_of(area, &g.maxW, &g.maxH);
	plain = !IsIconic(w) && !IsZoomed(w);
	if (!plain || !GetWindowRect(w, &r)) SetRect(&r, g_e.loc[0], g_e.loc[1], g_e.loc[2], g_e.loc[3]);
	monitor_of(r, mi);
	g.changed = whole ? bs_fit(r, 1, 1, g.maxW, g.maxH, false, mi.rcWork) : bs_fit(r, g_prevW, g_prevH, g.maxW, g.maxH, false, mi.rcWork);
	if (g.changed) {
		g_e.loc[0] = r.left; g_e.loc[1] = r.top; g_e.loc[2] = r.right; g_e.loc[3] = r.bottom; g_moved++;
		if (plain) SetWindowPos(w, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	after_move(area, g);
	if (g_e.sceneName && !g_e.sceneName(name, sizeof(name))) name[0] = 0;
	g_e.log("playscene size: \"%s\" was given another crop, or none, while it is on the screen: the window may be %dx%d with its frame, and is %ldx%ld at (%ld,%ld)%s", name, g.maxW, g.maxH,
	        r.right - r.left, r.bottom - r.top, r.left, r.top, g.changed ? ": made to fit" : "");
	return g.changed;
}
bool bigscenes_refit(void *area, bool whole)
{
	if (!g_on || !area) return false;
	__try { return refit(area, whole); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(GetExceptionCode(), "while a new crop was applied, as"); return false; }
}

static void __fastcall bs_move(void *area, void *, int shown)
{
	Go g = { 0, 0, false }; bool ok = true;
	if (g_e.view) __try { g_e.view(area); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(GetExceptionCode(), "setting the view offset before"); }
	if (!map_of(area)) { ((FnMove)slot(area, g_e.slotMove))(area, 0, shown); return; }
	__try { before_move(area, g); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; fault(GetExceptionCode(), "before"); }
	((FnMove)slot(area, g_e.slotMove))(area, 0, shown);
	if (!ok) return;
	__try { after_move(area, g); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(GetExceptionCode(), "after"); }
}

static bool write(unsigned char *at, const unsigned char *b, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, b, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return memcmp(at, b, n) == 0;
}
static void call_to(unsigned id, const void *to)
{
	unsigned char *o = g_ours[id]; int rel = (int)((const char *)to - (const char *)(g_e.site[id].at + 5));
	memset(o, 0x90, SITE_MAX); o[0] = 0xE8; memcpy(o + 1, &rel, 4);
}

enum State { ST_STOCK, ST_OURS, ST_OTHER };
static State state(unsigned id)
{
	const BsSite &s = g_e.site[id];
	__try { return memcmp(s.at, s.stock, s.len) == 0 ? ST_STOCK : memcmp(s.at, g_ours[id], s.len) == 0 ? ST_OURS : ST_OTHER; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return ST_OTHER; }
}
static void put_back(void) { for (unsigned i = 0; i < BSS_COUNT; i++) if (state(i) == ST_OURS) write(g_e.site[i].at, g_e.site[i].stock, g_e.site[i].len); }

bool bigscenes_install(const BsEnv &env, char *why, unsigned cap)
{
	static const unsigned len[BSS_COUNT] = { 7, 6, 6 }; unsigned i;
	if (g_on) return no(why, cap, "already in place");
	for (i = 0; i < BSS_COUNT; i++) if (!env.site[i].at || !env.site[i].stock || env.site[i].len != len[i]) return no(why, cap, "place %u was not given, or has another length", i);
	if (!env.stage || !env.mapVtable || !env.loc || !env.locName || !env.window || !env.log || env.stockW <= 0 || env.stockH <= 0) return no(why, cap, "what it needs was not given");
	g_e = env; bs_this_disp = env.thisDisp;
	call_to(BSS_WIDTH, &width_stub); call_to(BSS_HEIGHT, &height_stub); call_to(BSS_MOVE, &bs_move);
	for (i = 0; i < BSS_COUNT; i++) {
		State s = state(i);
		if (s == ST_OTHER || s == ST_OURS) return no(why, cap, "%s (%08X) is not the game's own code: something else changed it", env.site[i].name, env.site[i].va);
	}
	g_area = NULL; g_picW = g_picH = g_prevW = g_prevH = g_goes = g_moved = g_faults = 0; g_stockOnly = false;
	for (i = 0; i < BSS_COUNT; i++) if (!write(env.site[i].at, g_ours[i], env.site[i].len)) {
		DWORD err = GetLastError();
		put_back();
		return no(why, cap, "%s (%08X) could not be written (%lu)", env.site[i].name, env.site[i].va, err);
	}
	g_on = true;
	return true;
}

bool bigscenes_verify(void)
{
	bool ok = true;
	if (!g_on) return false;
	for (unsigned i = 0; i < BSS_COUNT; i++) {
		const BsSite &s = g_e.site[i]; State st = state(i);
		g_e.log("  %s  playscene size: %s (%08X)%s", st == ST_OURS ? "ok  " : "FAIL", s.name, s.va, st == ST_OURS ? "" : st == ST_STOCK ? " is the game's own again" : " was changed by something else");
		if (st != ST_OURS) ok = false;
	}
	g_e.log("  playscenes gone to: %d, the window made to fit: %d, faults: %d", g_goes, g_moved, g_faults);
	return ok && !g_faults;
}

void bigscenes_stop(void)
{
	if (!g_on) return;
	put_back();
	g_on = false;
}
