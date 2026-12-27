#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "scroll.h"

#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif

#define AT(p, off, T) (*(T *)((unsigned char *)(p) + (off)))
#define MAX_FAULTS 20u

static ScrollEnv   g_env;
static bool        g_on = false;
static HWND        g_hwnd = NULL;
static WNDPROC     g_prev = NULL;
static int         g_picW, g_picH;
static int         g_sceneW, g_sceneH;
static const void *g_area;
static bool        g_cropped;
static int         g_crop[4];
static int         g_clientW, g_clientH;
static int         g_x, g_y;
static int         g_needW, g_needH;
static int         g_rect[4];
static unsigned    g_depth, g_faults, g_sends;
static bool        g_wasBig, g_wasCropped;
static ScrollStats g_st;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a; va_start(a, fmt); _vsnprintf(why, cap - 1, fmt, a); why[cap - 1] = 0; va_end(a);
	return false;
}

int scroll_world(int client, int scene) { return scene > client ? scene : client; }

int scroll_clamp(int pos, int client, int scene)
{
	int most = scroll_world(client, scene) - client;
	if (pos > most) pos = most;
	return pos < 0 ? 0 : pos;
}

int scroll_move(int pos, int code, int track, int client, int scene, int line)
{
	int page = client > 3 * line ? client - line : client;
	switch (code) {
	case SB_LINEUP:        pos -= line; break;
	case SB_LINEDOWN:      pos += line; break;
	case SB_PAGEUP:        pos -= page; break;
	case SB_PAGEDOWN:      pos += page; break;
	case SB_THUMBTRACK:
	case SB_THUMBPOSITION: pos = track; break;
	case SB_TOP:           pos = 0; break;
	case SB_BOTTOM:        pos = scroll_world(client, scene); break;
	default:               break;
	}
	return scroll_clamp(pos, client, scene);
}

void scroll_stage_rect(const int s[4], int needW, int needH, int out[4])
{
	out[0] = s[0] < 0 ? s[0] : 0;
	out[1] = s[1] < 0 ? s[1] : 0;
	out[2] = s[2] > needW ? s[2] : needW;
	out[3] = s[3] > needH ? s[3] : needH;
}

void scroll_bars_for(int fullW, int fullH, int sceneW, int sceneH, int barW, int barH, bool *across, bool *down)
{
	bool a = sceneW > fullW, d = sceneH > fullH;
	if (a && !d) d = sceneH > fullH - barH;
	if (d && !a) a = sceneW > fullW - barW;
	*across = a; *down = d;
}

static char *shl(void) { return *g_env.shl; }
static HWND main_window(void) { char *s = shl(); return s ? AT(s, g_env.offMainWnd, HWND) : NULL; }
static bool ours_to_draw(void) { char *s = shl(); return s && AT(s, g_env.offMainWnd, HWND) && AT(s, g_env.offDrawWnd, HWND) == AT(s, g_env.offMainWnd, HWND); }

static int *__cdecl stage_rect(void)
{
	scroll_stage_rect(&AT(shl(), g_env.offScreen, int), g_needW, g_needH, g_rect);
	return g_rect;
}

bool scroll_is_playscene(const void *area, const char *type)
{
	__try {
		const unsigned char *vt, *col, *chd; const unsigned char *const *list; unsigned n;
		if (!area || !type || !(vt = *(const unsigned char *const *)area)) return false;
		col = ((const unsigned char *const *)vt)[-1];
		if (!col || AT(col, 0, unsigned) != 0 || !(chd = AT(col, 16, const unsigned char *))) return false;
		n = AT(chd, 8, unsigned); list = AT(chd, 12, const unsigned char *const *);
		if (!list || n > 64) return false;
		for (unsigned i = 0; i < n; i++) {
			const unsigned char *bcd = list[i], *td = bcd ? AT(bcd, 0, const unsigned char *) : NULL;
			if (td && strcmp((const char *)td + 8, type) == 0) return true;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {}
	return false;
}

bool scroll_crop_of(const void *area, int out[4])
{
	__try {
		if (!g_on || !area || !g_env.cropOf || !scroll_is_playscene(area, g_env.sceneType)) return false;
		return g_env.cropOf(area, out);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void scroll_view_of(const void *area, int *x, int *y)
{
	int c[4];
	*x = *y = 0;
	if (scroll_crop_of(area, c)) { *x = c[0]; *y = c[1]; }
}

typedef void (__fastcall *FnRoomClip)(void *area, void *, int w, int h);
typedef void (__fastcall *FnRoomProps)(void *area, void *);
static void __fastcall room_clip(void *area, void *, int w, int h)
{
	int c[4]; char *s; void **vt = *(void ***)area;
	((FnRoomClip)vt[g_env.slotClip])(area, NULL, w, h);
	__try {
		if (!(s = shl()) || !scroll_crop_of(area, c)) return;
		AT(s, g_env.offView, int) = c[0]; AT(s, g_env.offView + 4, int) = c[1];
		((FnRoomProps)vt[g_env.slotProps])(area, NULL);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {}
}

static bool port_size(void *port, int *w, int *h)
{
	if (!port) return false;
	*w = AT(port, g_env.offPortW, int); *h = AT(port, g_env.offPortH, int);
	return true;
}

static bool picture_size(int *w, int *h)
{
	typedef const int *(__fastcall *FnBounds)(void *port, void *, int *out);
	void *stage = *g_env.stage, *tile; int r[4]; const int *b;
	if (!stage || !(tile = AT(stage, g_env.offStageTile, void *))) return false;
	b = ((FnBounds)(*(void ***)tile)[g_env.slotBounds])(tile, NULL, r);
	if (!b) return false;
	*w = b[2] - b[0]; *h = b[3] - b[1];
	return *w > 0 && *h > 0;
}

static void apply_origin(void)
{
	char *s = shl(); void *sp = *g_env.screenPort;
	AT(s, g_env.offOrigin, int) = -g_x; AT(s, g_env.offOrigin + 4, int) = -g_y;
	if (sp) { AT(sp, g_env.offPortOrigin, int) = -g_x; AT(sp, g_env.offPortOrigin + 4, int) = -g_y; }
}

static void set_bar(HWND h, int bar, bool show, int client, int scene, int pos)
{
	SCROLLINFO si; memset(&si, 0, sizeof(si));
	si.cbSize = sizeof(si); si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
	if (show) { si.nMax = scene - 1; si.nPage = (UINT)client; si.nPos = pos; }
	SetScrollInfo(h, bar, &si, TRUE);
}

static bool has(HWND h, LONG style) { return (GetWindowLongA(h, GWL_STYLE) & style) != 0; }

static LPARAM fit(HWND h, int cw, int ch)
{
	RECT rc; const int bw = GetSystemMetrics(SM_CXVSCROLL), bh = GetSystemMetrics(SM_CYHSCROLL);
	int fw = cw + (has(h, WS_VSCROLL) ? bw : 0), fh = ch + (has(h, WS_HSCROLL) ? bh : 0), ww, wh; bool across, down;
	scroll_bars_for(fw, fh, g_sceneW, g_sceneH, bw, bh, &across, &down);
	cw = fw - (down ? bw : 0); ch = fh - (across ? bh : 0);
	set_bar(h, SB_HORZ, across, cw, g_sceneW, g_x);
	set_bar(h, SB_VERT, down, ch, g_sceneH, g_y);
	if (GetClientRect(h, &rc)) { cw = rc.right; ch = rc.bottom; }
	g_clientW = cw; g_clientH = ch;
	g_x = scroll_clamp(g_x, cw, g_sceneW); g_y = scroll_clamp(g_y, ch, g_sceneH);
	if (across) SetScrollPos(h, SB_HORZ, g_x, TRUE);
	if (down) SetScrollPos(h, SB_VERT, g_y, TRUE);
	apply_origin();
	g_st.clientW = cw; g_st.clientH = ch; g_st.x = g_x; g_st.y = g_y;
	ww = scroll_world(cw, g_sceneW); wh = scroll_world(ch, g_sceneH);
	if (g_cropped) { if (ww > g_crop[2]) ww = g_crop[2]; if (wh > g_crop[3]) wh = g_crop[3]; }
	return MAKELPARAM(ww, wh);
}

static void scroll_to(HWND h, int x, int y)
{
	x = scroll_clamp(x, g_clientW, g_sceneW); y = scroll_clamp(y, g_clientH, g_sceneH);
	if (x == g_x && y == g_y) return;
	g_x = x; g_y = y; g_st.x = x; g_st.y = y; g_st.moves++;
	SetScrollPos(h, SB_HORZ, x, TRUE); SetScrollPos(h, SB_VERT, y, TRUE);
	apply_origin();
	InvalidateRect(h, NULL, FALSE);
}

static bool grip_on(HWND h) { return has(h, WS_HSCROLL) && has(h, WS_VSCROLL) && has(h, WS_THICKFRAME) && !IsZoomed(h) && !IsIconic(h); }

static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	WNDPROC prev = g_prev;
	if (g_on && h == g_hwnd && ours_to_draw()) {
		switch (m) {
		case WM_SIZE:
			if (w != SIZE_MINIMIZED && g_depth < 4) {
				LRESULT r; g_depth++;
				l = fit(h, LOWORD(l), HIWORD(l));
				r = CallWindowProcA(prev, h, m, w, l);
				g_depth--;
				return r;
			}
			break;
		case WM_HSCROLL:
		case WM_VSCROLL:
			if (!l) {
				bool across = m == WM_HSCROLL; SCROLLINFO si; int track;
				memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_TRACKPOS;
				track = GetScrollInfo(h, across ? SB_HORZ : SB_VERT, &si) ? si.nTrackPos : 0;
				if (across) scroll_to(h, scroll_move(g_x, LOWORD(w), track, g_clientW, g_sceneW, g_env.line), g_y);
				else        scroll_to(h, g_x, scroll_move(g_y, LOWORD(w), track, g_clientH, g_sceneH, g_env.line));
				return 0;
			}
			break;
		case WM_MOUSEWHEEL:
		case WM_MOUSEHWHEEL:
			if (g_sceneW > g_clientW || g_sceneH > g_clientH) {
				int notches = (short)HIWORD(w), step = 3 * g_env.line * notches / WHEEL_DELTA;
				bool across = m == WM_MOUSEHWHEEL || (LOWORD(w) & MK_SHIFT) || g_sceneH <= g_clientH;
				if (m == WM_MOUSEHWHEEL) scroll_to(h, g_x + step, g_y);
				else if (across) scroll_to(h, g_x - step, g_y);
				else scroll_to(h, g_x, g_y - step);
				return 0;
			}
			break;
		case WM_NCHITTEST: {
			LRESULT r = CallWindowProcA(prev, h, m, w, l);
			return r == HTGROWBOX && grip_on(h) ? HTBOTTOMRIGHT : r;
		}
		}
	}
	return CallWindowProcA(prev, h, m, w, l);
}

static bool subclass(HWND h)
{
	WNDPROC p;
	if (g_hwnd == h && g_prev) return true;
	p = (WNDPROC)SetWindowLongPtrA(h, GWLP_WNDPROC, (LONG_PTR)main_proc);
	if (!p) { g_env.log("scroll bars: the game window could not be taken over (%lu)", GetLastError()); return false; }
	g_prev = p; g_hwnd = h; g_st.subclassed = true;
	g_env.log("scroll bars: watching the game window");
	return true;
}

static void grow_stage(void)
{
	void *stage = *g_env.stage; int sw = 0, sh = 0, dw = 0, dh = 0; bool save, draw;
	if (!stage) return;
	save = port_size(AT(stage, g_env.offStageSave, void *), &sw, &sh);
	draw = port_size(AT(stage, g_env.offStageDraw, void *), &dw, &dh);
	if (g_picW > g_needW) g_needW = g_picW;
	if (g_picH > g_needH) g_needH = g_picH;
	if ((!save || (sw >= g_picW && sh >= g_picH)) && (!draw || (dw >= g_picW && dh >= g_picH))) return;
	g_env.log("scroll bars: the room picture holds %dx%d and the playscene is %dx%d: the stage is made again", save ? sw : dw, save ? sh : dh, g_picW, g_picH);
	g_env.redoStage(stage, NULL);
	g_st.grows++;
}

void scroll_tick(void)
{
	HWND h; int w = 0, ht = 0, c[4] = { 0, 0, 0, 0 }, vx, vy; RECT rc; bool big, cropped, moved, sized, stays; void *area; char *s;
	if (!g_on || g_faults >= MAX_FAULTS) return;
	__try {
		if (!(h = main_window()) || !ours_to_draw() || !subclass(h) || !(s = shl())) return;
		if (!picture_size(&w, &ht)) w = ht = 0;
		area = g_env.areaNow ? g_env.areaNow() : NULL;
		stays = area && area == g_area; g_area = area;
		cropped = scroll_crop_of(area, c);
		scroll_view_of(area, &vx, &vy);
		moved = AT(s, g_env.offView, int) != vx || AT(s, g_env.offView + 4, int) != vy;
		if (w == g_picW && ht == g_picH && cropped == g_cropped && (!cropped || memcmp(c, g_crop, sizeof(c)) == 0)) {
			if (!moved) { g_sends = 0; return; }
			if (++g_sends > 3) {
				if (g_sends == 4) g_env.log("scroll bars: the room's view offset is (%d,%d), its crop says (%d,%d), and a WM_SIZE did not change it: set as it is",
				                            AT(s, g_env.offView, int), AT(s, g_env.offView + 4, int), vx, vy);
				AT(s, g_env.offView, int) = vx; AT(s, g_env.offView + 4, int) = vy;
				return;
			}
		} else g_sends = 0;
		sized = stays && w == g_picW && ht == g_picH && (cropped != g_cropped || (cropped && (c[2] != g_crop[2] || c[3] != g_crop[3])));
		g_picW = w; g_picH = ht; g_cropped = cropped; memcpy(g_crop, c, sizeof(c));
		g_sceneW = cropped ? 0 : w; g_sceneH = cropped ? 0 : ht; g_st.sceneW = w; g_st.sceneH = ht; g_st.scenes++;
		g_x = 0; g_y = g_env.startAtBottom ? ht : 0;
		if (!GetClientRect(h, &rc)) return;
		if (has(h, WS_VSCROLL)) rc.right += GetSystemMetrics(SM_CXVSCROLL);
		if (has(h, WS_HSCROLL)) rc.bottom += GetSystemMetrics(SM_CYHSCROLL);
		big = !cropped && (w > rc.right || ht > rc.bottom);
		if (!big && !cropped && !g_wasBig && !g_wasCropped && !moved) {
			g_clientW = rc.right; g_clientH = rc.bottom; g_x = g_y = 0; g_st.clientW = g_clientW; g_st.clientH = g_clientH; g_st.x = g_st.y = 0;
			return;
		}
		if (cropped) {
			grow_stage(); g_st.crops++;
			g_env.log("scroll bars: a playscene of %dx%d cropped to %dx%d at (%d,%d): no bars, the room is the crop", w, ht, c[2], c[3], c[0], c[1]);
		} else if (big) {
			grow_stage();
			g_env.log("scroll bars: a playscene of %dx%d in a window of %dx%d: the world is the playscene's, scrolled to its %s", w, ht, rc.right, rc.bottom, g_env.startAtBottom ? "bottom" : "top");
		} else g_env.log("scroll bars: a playscene of %dx%d fits the window: no bars, the game's own way", w, ht);
		g_wasBig = big; g_wasCropped = cropped;
		if (sized && g_env.refit) { g_st.refits++; g_env.refit(area, cropped); }
		if (GetClientRect(h, &rc)) SendMessageA(h, WM_SIZE, SIZE_RESTORED, MAKELPARAM(rc.right, rc.bottom));
		if (*g_env.stage) AT(*g_env.stage, g_env.offStageRedo, unsigned char) = 1;
		InvalidateRect(h, NULL, FALSE);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		if (++g_faults == 1) g_env.log("scroll bars: an exception while looking at the playscene; trying again");
		if (g_faults == MAX_FAULTS) g_env.log("scroll bars: %u exceptions: this part does nothing more this session", MAX_FAULTS);
	}
}

static void remove_patches(void) { bytepatch_remove(g_env.clip); bytepatch_remove(g_env.tileY); bytepatch_remove(g_env.tileX); bytepatch_remove(g_env.stageRect); }

bool scroll_install(const ScrollEnv &env, char *why, unsigned cap)
{
	int rel;
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.shl || !env.stage || !env.screenPort || !env.redoStage || !env.log) return refuse(why, cap, "a cell or a function is missing");
	if (!env.offMainWnd || !env.offDrawWnd || !env.offScreen || !env.offOrigin || !env.offView || !env.offStageSave || !env.offStageDraw || !env.offStageRedo || !env.offPortW ||
	    !env.offPortH || env.slotBounds > 64 || env.line <= 0) return refuse(why, cap, "an offset is missing or out of its range");
	if (!env.sceneType || !env.slotClip || !env.slotProps || env.slotClip > 300 || env.slotProps > 300) return refuse(why, cap, "the playscene's type or a room's slot is missing");
	if (!env.stageRect.at || env.stageRect.len != 10 || !env.tileX.at || env.tileX.len != 6 || !env.tileY.at || env.tileY.len != 6 || !env.clip.at || env.clip.len != 6)
		return refuse(why, cap, "a site has the wrong length");
	g_env = env; memset(&g_st, 0, sizeof(g_st)); g_needW = g_needH = 0; g_picW = g_picH = g_sceneW = g_sceneH = 0; g_x = g_y = 0; g_faults = g_sends = 0;
	g_area = NULL; g_wasBig = g_wasCropped = g_cropped = false; memset(g_crop, 0, sizeof(g_crop));
	BytePatch &s = g_env.stageRect;
	memset(s.wanted, 0x90, s.len); rel = (int)((const unsigned char *)(void *)stage_rect - (s.at + 5)); s.wanted[0] = 0xE8; memcpy(s.wanted + 1, &rel, 4); s.installed = false;
	memset(g_env.tileX.wanted, 0x90, 6); g_env.tileX.installed = false;
	memset(g_env.tileY.wanted, 0x90, 6); g_env.tileY.installed = false;
	BytePatch &k = g_env.clip;
	rel = (int)((const unsigned char *)(void *)room_clip - (k.at + 5)); k.wanted[0] = 0xE8; memcpy(k.wanted + 1, &rel, 4); k.wanted[5] = 0x90; k.installed = false;
	if (!bytepatch_install(g_env.stageRect, why, cap)) return false;
	if (!bytepatch_install(g_env.tileX, why, cap) || !bytepatch_install(g_env.tileY, why, cap) || !bytepatch_install(g_env.clip, why, cap)) { remove_patches(); return false; }
	return g_on = true;
}

bool scroll_holds(char *why, unsigned cap)
{
	if (!g_on) return refuse(why, cap, "not installed");
	return bytepatch_holds(g_env.stageRect, why, cap) && bytepatch_holds(g_env.tileX, why, cap) && bytepatch_holds(g_env.tileY, why, cap) && bytepatch_holds(g_env.clip, why, cap);
}

void scroll_stats(ScrollStats *out) { *out = g_st; }

void scroll_remove(void)
{
	if (!g_on) return;
	if (g_hwnd && g_prev && IsWindow(g_hwnd) && GetWindowLongPtrA(g_hwnd, GWLP_WNDPROC) == (LONG_PTR)main_proc) SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, (LONG_PTR)g_prev);
	if (shl()) { g_x = g_y = 0; apply_origin(); AT(shl(), g_env.offView, int) = 0; AT(shl(), g_env.offView + 4, int) = 0; }
	remove_patches();
	g_hwnd = NULL; g_prev = NULL; g_on = false;
}
