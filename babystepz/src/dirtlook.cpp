#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "dirtlook.h"
#include "dirtlook_pins.h"

#define AT(p, off, T) (*(T *)((unsigned char *)(p) + (off)))
#define MAX_FAULTS    20u
#define REPICK_MS     2000u
#define WORN_MS       10000u

static_assert(DL_NBALLS == DL_MAX_BALLS, "dirtlook.h and dirtlook_pins.h disagree about where her hair starts");

typedef void(__fastcall *FnTexInfo)(void *ballz, void *, void *block, const void *state, const void *points, int ball);
typedef int (__fastcall *FnFill)(void *port, void *, void *block);
typedef void(__fastcall *FnLine)(void *port, void *, void *block);
typedef int (__fastcall *FnIsClothing)(void *linez, void *, int ball);
typedef void(__fastcall *FnSetRemap)(void *tex, void *, int colour);
typedef int (__fastcall *FnTexOffset)(void *tex, void *);
typedef int (__fastcall *FnGetBio)(void *self, void *, void *baby, int which);

struct Worn { void *tex; int ramp; unsigned at; bool on, now; };
struct Baby {
	void    *baby, *ballz, *tex;
	int      stage, own;
	unsigned pickedAt, usedAt;
	bool     said;
	Worn     worn[DL_MAX_BALLS];
};

static DirtLookEnv   g_env;
static bool          g_on = false, g_show = true;
static Baby          g_babies[DL_MAX_BABIES];
static DirtLookStats g_st;
static struct { Baby *b; void *ballz, *block; const void *state, *points; int ball; } g_cur;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a; va_start(a, fmt); _vsnprintf(why, cap - 1, fmt, a); why[cap - 1] = 0; va_end(a);
	return false;
}

static void fault(const char *where)
{
	if (++g_st.faults == 1) g_env.log("visible dirt: an exception while %s; that piece of dirt is skipped", where);
	if (g_st.faults == MAX_FAULTS) g_env.log("visible dirt: %u exceptions: no more dirt is drawn this session (the game's own drawing goes on)", MAX_FAULTS);
}

bool dirtlook_live(void) { return g_on && g_st.faults < MAX_FAULTS; }

void dirtlook_show(bool on) { g_show = on; }

int dirtlook_stage_of(int d) { return d >= g_env.from[2] ? 3 : d >= g_env.from[1] ? 2 : d >= g_env.from[0] ? 1 : 0; }

static void *linez_of(void *ballz)
{
	void *holder = AT(ballz, g_env.offHolder, void *), *l = holder ? AT(holder, g_env.offLinez, void *) : NULL;
	return l ? l : AT(ballz, g_env.offLinez, void *);
}

static bool named(const void *tex)
{
	const char *n = (const char *)tex + g_env.offTexName, *leaf = n; unsigned i;
	for (i = 0; i < 0x104 && n[i]; i++) if (n[i] == '\\' || n[i] == '/') leaf = n + i + 1;
	return i < 0x104 && !_stricmp(leaf, g_env.textureName);
}

static bool own_ok(void *linez, int i, void *tex)
{
	return linez && i < AT(linez, g_env.offTexCount, int) && AT(linez, g_env.offTexList, void **)[i] == tex && *(const void **)tex == g_env.textureVt;
}

static void pick(Baby *b)
{
	void *linez = linez_of(b->ballz), **list; int n, i; const char *from = "the one in !Babystepz.toy";
	b->tex = NULL; b->own = -1;
	if (linez) {
		n = AT(linez, g_env.offTexCount, int); list = AT(linez, g_env.offTexList, void **);
		for (i = 0; list && i < n && i < 1024; i++)
			if (list[i] && *(const void **)list[i] == g_env.textureVt && named(list[i])) { b->tex = list[i]; b->own = i; from = "the one in her LNZ's [Texture List]"; break; }
	}
	if (!b->tex && g_env.ownArt && (b->tex = g_env.ownArt(b->baby)) != NULL) from = "the one in her .babypic";
	if (!b->tex) b->tex = g_env.builtIn();
	if (!b->said) { b->said = true; g_env.log("visible dirt: baby %p is dirty enough to show it (stage %d); her picture is %s", b->baby, b->stage, b->tex ? from : "missing: nothing is drawn"); }
}

void dirtlook_tick(void *baby)
{
	if (!dirtlook_live() || !g_show || !baby) return;
	__try {
		void *ballz = AT(baby, g_env.offBabyBallz, void *); unsigned now = g_env.now(), i; int d, stage; Baby *b = NULL, *old = &g_babies[0];
		if (*(void ***)baby != g_env.babyVtable || !ballz) return;
		for (i = 0; i < DL_MAX_BABIES; i++) {
			if (g_babies[i].baby == baby) b = &g_babies[i];
			else if (g_babies[i].ballz == ballz) g_babies[i].baby = g_babies[i].ballz = NULL;
			if (!g_babies[i].baby || (old->baby && now - g_babies[i].usedAt > now - old->usedAt)) old = &g_babies[i];
		}
		d = ((FnGetBio)g_env.babyVtable[g_env.slotGetBio])(baby, NULL, baby, g_env.bioDirt);
		stage = dirtlook_stage_of(d);
		if (!b) {
			if (!stage) return;
			b = old; memset(b, 0, sizeof(*b)); b->baby = baby; b->own = -1; g_st.babies++;
		}
		if (b->ballz != ballz) { b->ballz = ballz; b->tex = NULL; memset(b->worn, 0, sizeof(b->worn)); }
		b->usedAt = now;
		if (d > g_st.worst) g_st.worst = d;
		if (stage != b->stage) g_env.log("visible dirt: baby %p: dirtiness %d, so step %d of 3 (it was step %d)", baby, d, stage, b->stage);
		if (!stage) b->said = false;
		else if (!b->stage || !b->tex || now - b->pickedAt >= REPICK_MS) { b->stage = stage; b->pickedAt = now; pick(b); }
		b->stage = stage;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("reading how dirty a baby is"); }
}

static Baby *baby_of(void *ballz)
{
	unsigned i;
	for (i = 0; i < DL_MAX_BABIES; i++) {
		Baby *b = &g_babies[i];
		if (b->ballz != ballz || !b->stage || !b->tex) continue;
		__try {
			if (*(void ***)b->baby != g_env.babyVtable || AT(b->baby, g_env.offBabyBallz, void *) != ballz) return NULL;
			if (b->own >= 0 && !own_ok(linez_of(ballz), b->own, b->tex)) { b->tex = NULL; return NULL; }
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { b->baby = b->ballz = NULL; return NULL; }
		return b;
	}
	return NULL;
}

static bool ball_dirty(const Baby *b, int ball)
{
	return (unsigned)ball < g_env.nBalls && g_env.ballStage[ball] && g_env.ballStage[ball] <= b->stage;
}

static bool colour_ok(int c) { return c >= DL_COLOR_FIRST && c <= DL_COLOR_LAST; }

static bool clothed(Baby *b, int ball, void *tex, int colour)
{
	Worn &w = b->worn[ball]; void *linez = linez_of(b->ballz); int ramp = colour / 10; unsigned now = g_env.now();
	if (linez && (((FnIsClothing)g_env.fnIsClothing)(linez, NULL, ball) & 0xFF)) { w.tex = tex; w.ramp = ramp; w.at = now; w.on = true; }
	else if (w.on && (w.tex != tex || w.ramp != ramp || now - w.at > WORN_MS)) w.on = false;
	return w.on;
}

static bool is_clear(const void *tex)
{
	const char *n, *leaf; unsigned i;
	if (!tex) return false;
	for (n = leaf = (const char *)tex + g_env.offTexName, i = 0; i < 0x104 && n[i]; i++) if (n[i] == '\\' || n[i] == '/') leaf = n + i + 1;
	return !_stricmp(leaf, "clear.bmp");
}

static bool no_textures(void) { const unsigned char *g = *g_env.noTextures; return g && g[g_env.offNoTextures]; }

static void __fastcall on_texinfo(void *ballz, void *, void *block, const void *state, const void *points, int ball)
{
	((FnTexInfo)g_env.fnTexInfo)(ballz, NULL, block, state, points, ball);
	g_cur.b = NULL;
	if (!dirtlook_live() || !g_show) return;
	g_cur.b = baby_of(ballz);
	g_cur.ballz = ballz; g_cur.block = block; g_cur.state = state; g_cur.points = points; g_cur.ball = ball;
}

static void dirt_ball(void *port, void *block, const unsigned char *before)
{
	unsigned char after[DL_SIZEOF_CIRCLE]; Baby *b = g_cur.b; int ball = g_cur.ball, mode; void **slot, *had; bool swapped = false, covered;
	memcpy(after, block, sizeof(after));
	__try {
		mode = AT(before, 0x1C, int);
		if (AT(before, 0, int) != 0 || mode < DL_TYPE_FIRST || no_textures()) return;
		slot = AT(g_cur.ballz, g_env.offBallTextures, void **) + ball; had = *slot;
		covered = clothed(b, ball, had, AT(before, 4, int));
		b->worn[ball].now = covered;
		if (covered && !g_env.onClothes) { g_st.clothes++; return; }
		if (!colour_ok(AT(before, 4, int)) || is_clear(had)) return;
		__try {
			memcpy(block, before, sizeof(after));
			*slot = b->tex; swapped = true;
			((FnTexInfo)g_env.fnTexInfo)(g_cur.ballz, NULL, block, g_cur.state, g_cur.points, ball);
			*slot = had; swapped = false;
			if (AT(block, 0x10, void *) == b->tex) { ((FnFill)g_env.fnFill)(port, NULL, block); g_st.circles++; }
		}
		__finally { if (swapped) *slot = had; memcpy(block, after, sizeof(after)); }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("drawing dirt on a ball"); }
}

static int __fastcall on_fill(void *port, void *, void *block)
{
	unsigned char before[DL_SIZEOF_CIRCLE]; int r; bool dirty;
	dirty = g_cur.b && g_cur.block == block && ball_dirty(g_cur.b, g_cur.ball);
	if (dirty) memcpy(before, block, sizeof(before));
	r = ((FnFill)g_env.fnFill)(port, NULL, block);
	if (dirty && (r & 0xFF)) dirt_ball(port, block, before);
	g_cur.b = NULL;
	return r;
}

static void dirt_line(void *port, unsigned char *block, const char *frame)
{
	__try {
		Baby *b; int a = *(const int *)(frame + DL_LINE_EBP_END1), z = *(const int *)(frame + DL_LINE_EBP_END2), colour = AT(block, 4, int); void *had = AT(block, 0x10, void *);
		if (!(b = baby_of(*(void *const *)(frame + DL_LINE_EBP_BALLZ))) || !ball_dirty(b, a) || !ball_dirty(b, z)) return;
		if (!colour_ok(colour) || no_textures() || is_clear(had)) return;
		if ((b->worn[a].now || b->worn[z].now) && !g_env.onClothes) return;
		((FnSetRemap)g_env.fnSetRemap)(b->tex, NULL, colour);
		AT(block, 0x10, void *) = b->tex;
		AT(block, 0x14, int) = ((FnTexOffset)g_env.fnTexOffset)(b->tex, NULL);
		AT(block, 0x18, unsigned char) = AT(b->tex, g_env.offTexRamp, int) >= 0;
		((FnLine)g_env.fnLine)(port, NULL, block);
		g_st.lines++;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("drawing dirt on a line"); }
}

static void __cdecl line_c(void *port, unsigned char *block, const char *frame)
{
	unsigned char copy[DL_SIZEOF_LINE]; bool ours = dirtlook_live() && g_show && block == (const unsigned char *)frame + DL_LINE_EBP_BLOCK;
	if (ours) memcpy(copy, block, sizeof(copy));
	((FnLine)g_env.fnLine)(port, NULL, block);
	if (ours) dirt_line(port, copy, frame);
}

static __declspec(naked) void on_line(void)
{
	__asm {
		mov  eax, [esp + 4]
		push ebp
		push eax
		push ecx
		call line_c
		add  esp, 12
		ret  4
	}
}

bool dirtlook_install(const DirtLookEnv &env, char *why, unsigned cap)
{
	const void *to[3] = { env.fnTexInfo, env.fnFill, env.fnLine }, *ours[3] = { (const void *)on_texinfo, (const void *)on_fill, (const void *)on_line }; int i, j, rel;
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.fnTexInfo || !env.fnFill || !env.fnLine || !env.fnIsClothing || !env.fnSetRemap || !env.fnTexOffset || !env.textureVt || !env.babyVtable || !env.slotGetBio || !env.noTextures ||
	    !env.ballStage || !env.textureName || !env.builtIn || !env.now || !env.log) return refuse(why, cap, "an engine function or a callback is missing");
	if (env.nBalls != DL_MAX_BALLS) return refuse(why, cap, "%u ballz with a stage, not %u", env.nBalls, DL_MAX_BALLS);
	if (env.from[0] < 1 || env.from[0] > env.from[1] || env.from[1] > env.from[2] || env.from[2] > 101)
		return refuse(why, cap, "the three steps (%d, %d, %d) must rise, from 1 to 100 (101 = never)", env.from[0], env.from[1], env.from[2]);
	for (i = 0; i < 3; i++) {
		const BytePatch &p = env.site[i];
		if (!p.at || !p.stock || p.len != 5 || p.stock[0] != 0xE8) return refuse(why, cap, "call %d is not a `call rel32`", i);
		memcpy(&rel, p.stock + 1, 4);
		if (p.at + 5 + rel != to[i]) return refuse(why, cap, "call %d (%p) reaches %p, not %p", i, p.at, p.at + 5 + rel, to[i]);
	}
	g_env = env; memset(g_babies, 0, sizeof(g_babies)); memset(&g_st, 0, sizeof(g_st)); memset(&g_cur, 0, sizeof(g_cur));
	for (i = 0; i < 3; i++) {
		BytePatch &p = g_env.site[i];
		rel = (int)((const unsigned char *)ours[i] - (p.at + 5)); p.wanted[0] = 0xE8; memcpy(p.wanted + 1, &rel, 4); p.installed = false;
		if (bytepatch_install(p, why, cap)) continue;
		for (j = i - 1; j >= 0; j--) bytepatch_remove(g_env.site[j]);
		return false;
	}
	return g_on = true;
}

bool dirtlook_holds(char *why, unsigned cap)
{
	int i;
	if (!g_on) return refuse(why, cap, "not installed");
	for (i = 0; i < 3; i++) if (!bytepatch_holds(g_env.site[i], why, cap)) return false;
	return true;
}

void dirtlook_stats(DirtLookStats *out)
{
	unsigned i;
	for (g_st.dirty = i = 0; i < DL_MAX_BABIES; i++) if (g_babies[i].baby && g_babies[i].stage) g_st.dirty++;
	*out = g_st;
}

void dirtlook_remove(void)
{
	int i;
	if (!g_on) return;
	for (i = 2; i >= 0; i--) bytepatch_remove(g_env.site[i]);
	g_on = false; memset(g_babies, 0, sizeof(g_babies)); memset(&g_cur, 0, sizeof(g_cur));
}
