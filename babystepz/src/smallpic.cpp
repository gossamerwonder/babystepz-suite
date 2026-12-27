#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smallpic.h"

#define AT(p, off, T) (*(T *)((unsigned char *)(p) + (off)))
#define MAX_FAULTS 20u
#define CLEAR      0xFD
#define SITE_CIRCLE 9u

struct Rect4 { int l, t, r, b; };
typedef const unsigned char *(__fastcall *FnBits)(void *tex, void *);
typedef const Rect4 *(__fastcall *FnBounds)(void *tex, void *, Rect4 *out);
typedef int (__fastcall *FnRow)(void *tex, void *);

struct Sheet {
	unsigned char obj[0x138], tiled[0x188];
	unsigned char *mem; size_t cap;
	const unsigned char *bits; int w, h;
};
static SmallPicEnv   g_env;
static bool          g_on = false;
static Sheet         g_sheet[SMALLPIC_RING];
static unsigned      g_next;
static SmallPicStats g_st;

static const unsigned char *__fastcall sheet_bits(void *obj, void *) { return ((Sheet *)obj)->bits; }
static const Rect4 *__fastcall sheet_bounds(void *obj, void *, Rect4 *out) { const Sheet *s = (const Sheet *)obj; out->l = out->t = 0; out->r = s->w; out->b = s->h; return out; }
static int  __fastcall sheet_row(void *obj, void *) { return ((Sheet *)obj)->w; }
static void __fastcall sheet_nothing(void *, void *) {}
static void *const SHEET_TABLE[5] = { (void *)sheet_nothing, (void *)sheet_bits, (void *)sheet_nothing, (void *)sheet_bounds, (void *)sheet_row };

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a; va_start(a, fmt); _vsnprintf(why, cap - 1, fmt, a); why[cap - 1] = 0; va_end(a);
	return false;
}

bool smallpic_live(void) { return g_on && g_st.faults < MAX_FAULTS; }

struct Side {
	int have, need, tile;
	int step;
	int grow, wrap;
};
static bool short_of(const Side &s, int fuzz, bool turns)
{
	return s.have < s.need + fuzz || (turns && s.tile > s.have - s.need);
}
static void plan(Side &s, bool turns, bool clear, bool repeats)
{
	s.step = repeats ? s.tile : clear ? 0 : s.have;
	s.grow = s.need > s.have ? (s.need - s.have + 1) / 2 : 0;
	if (!s.step) { s.grow += turns ? s.need : SMALLPIC_MARGIN; s.wrap = 2 * s.need; }
	else { s.grow += (turns ? s.step : 0) + SMALLPIC_MARGIN; s.wrap = s.step; }
}
static int from_where(const Side &s, int at)
{
	at -= s.grow;
	if (at >= 0 && at < s.have) return at;
	if (!s.step) return -1;
	while (at < 0) at += s.step;
	while (at >= s.have) at -= s.step;
	return at;
}

static void *fit(void *tex, int need, int fuzz, bool turns)
{
	Rect4 r; const Rect4 *b; const unsigned char *from, *tiled; unsigned char *to; Sheet *s; void **vt; Side x, y; int w, h, row, i, k, was; bool clear, rx, ry; size_t want;
	if (!tex || need <= 0) return tex;
	vt = *(void ***)tex; tiled = AT(tex, g_env.offTiled, const unsigned char *);
	b = ((FnBounds)vt[3])(tex, NULL, &r); x.have = b->r - b->l; y.have = b->b - b->t; x.need = y.need = need;
	x.tile = AT(tiled, g_env.offTileX, int); y.tile = AT(tiled, g_env.offTileY, int);
	if (x.have <= 0 || y.have <= 0 || (!short_of(x, fuzz, turns) && !short_of(y, fuzz, turns))) return tex;
	if (need > SMALLPIC_MAX || x.have > SMALLPIC_MAX || y.have > SMALLPIC_MAX) { g_st.refused++; return tex; }
	from = ((FnBits)vt[1])(tex, NULL); row = ((FnRow)vt[4])(tex, NULL);
	if (!from || row < x.have) return tex;
	clear = tiled[g_env.offClear] != 0;
	rx = x.tile > 0 && x.tile < x.have; ry = y.tile > 0 && y.tile < y.have;
	for (i = 0; i < y.have && rx; i++) rx = !memcmp(from + (size_t)i * row, from + (size_t)i * row + x.tile, x.have - x.tile);
	for (i = 0; i + y.tile < y.have && ry; i++) ry = !memcmp(from + (size_t)i * row, from + (size_t)(i + y.tile) * row, x.have);
	plan(x, turns, clear, rx); plan(y, turns, clear, ry);
	w = x.have + 2 * x.grow; h = y.have + 2 * y.grow;
	want = (size_t)w * (h + 2);
	s = &g_sheet[g_next];
	if (s->cap < want) { unsigned char *m = (unsigned char *)realloc(s->mem, want); if (!m) { g_st.refused++; return tex; } s->mem = m; s->cap = want; }
	for (i = -1; i <= h; i++) {
		to = s->mem + (size_t)(i + 1) * w; k = from_where(y, i);
		if (k < 0) { memset(to, CLEAR, w); continue; }
		if (!x.step) memset(to, CLEAR, w);
		memcpy(to + x.grow, from + (size_t)k * row, x.have);
		if (!x.step) continue;
		for (was = x.grow - 1; was >= 0; was--) to[was] = to[was + x.step];
		for (was = x.grow + x.have; was < w; was++) to[was] = to[was - x.step];
	}
	s->w = w; s->h = h; s->bits = s->mem + w;
	memset(s->obj, 0, sizeof(s->obj)); memset(s->tiled, 0, sizeof(s->tiled));
	*(void *const **)s->obj = SHEET_TABLE; AT(s->obj, g_env.offTiled, void *) = s->tiled;
	s->tiled[g_env.offClear] = clear; AT(s->tiled, g_env.offTileX, int) = x.wrap; AT(s->tiled, g_env.offTileY, int) = y.wrap;
	g_next = (g_next + 1) % SMALLPIC_RING;
	if (need > g_st.widest) g_st.widest = need;
	if (!g_st.clear && !g_st.repeated) g_env.log("small pictures: the first one: a picture of %dx%d on a ball %d wide; %s", x.have, y.have, need, clear ? "clear all round it" : "it goes on in every direction");
	(clear ? g_st.clear : g_st.repeated)++;
	return s->obj;
}

static void fault(void)
{
	if (++g_st.faults == 1) g_env.log("small pictures: an exception while looking at a texture; the game draws it its own way");
	if (g_st.faults == MAX_FAULTS) g_env.log("small pictures: %u exceptions: this part does nothing more this session", MAX_FAULTS);
}

static void __cdecl circle_c(unsigned char *frame)
{
	const unsigned char *block = AT(frame, 8, unsigned char *); void *tex = AT(block, g_env.offBlockTex, void *), *use = tex;
	if (g_st.faults < MAX_FAULTS) {
		__try {
			const int *turn = AT(block, g_env.offBlockTurn, const int *); int fuzz = AT(block, g_env.offBlockFuzz, int);
			use = fit(tex, AT(frame, 0xC, int) + fuzz, fuzz, turn && (turn[0] || turn[1]));
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { fault(); use = tex; }
	}
	AT(frame, g_env.circleLocal, void *) = use;
}

static __declspec(naked) void on_circle(void) { __asm { push ebp } __asm { call circle_c } __asm { add esp, 4 } __asm { ret } }

bool smallpic_install(const SmallPicEnv &env, char *why, unsigned cap)
{
	int rel;
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.log) return refuse(why, cap, "no log");
	if (!env.offBlockTex || !env.offBlockFuzz || !env.offBlockTurn || env.offTiled + 4 > sizeof(g_sheet[0].obj) || !env.offTiled || env.offClear >= sizeof(g_sheet[0].tiled) || env.offTileX + 4 > env.offClear ||
	    env.offTileY + 4 > env.offClear || env.circleLocal >= 0) return refuse(why, cap, "an offset is missing or out of its range");
	if (!env.site.at || !env.site.stock || env.site.len != SITE_CIRCLE) return refuse(why, cap, "the site is not %u bytes", SITE_CIRCLE);
	g_env = env; memset(&g_st, 0, sizeof(g_st));
	BytePatch &p = g_env.site;
	memset(p.wanted, 0x90, p.len); rel = (int)((const unsigned char *)(void *)on_circle - (p.at + 5)); p.wanted[0] = 0xE8; memcpy(p.wanted + 1, &rel, 4); p.installed = false;
	return g_on = bytepatch_install(p, why, cap);
}

bool smallpic_holds(char *why, unsigned cap) { return g_on ? bytepatch_holds(g_env.site, why, cap) : refuse(why, cap, "not installed"); }

void smallpic_stats(SmallPicStats *out) { *out = g_st; }

void smallpic_remove(void)
{
	int i;
	if (!g_on) return;
	bytepatch_remove(g_env.site);
	for (i = 0; i < SMALLPIC_RING; i++) { free(g_sheet[i].mem); memset(&g_sheet[i], 0, sizeof(g_sheet[i])); }
	g_on = false;
}
