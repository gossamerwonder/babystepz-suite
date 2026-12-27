#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "patch.h"
#include "nature.h"

typedef int  (__fastcall *FnFilter)(void *self, void *edx, void *chr, unsigned ctx, unsigned ev,
                                    unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8);
typedef void (__fastcall *FnTug)(void *self, void *edx);

static NatureEnv      g_env;
static NatureStats    g_st;
static bool           g_installed = false;
static bool           g_goalsOn = false, g_shapeOn = false, g_tugOn = false, g_messOn = false, g_unstickOn = false, g_hairOn = false, g_tugSlot = false;
static bool           g_saidFlag, g_saidHair, g_saidKept; static unsigned g_saidWhy;
static void          *g_origPetBall = NULL;
static SlotPatch      g_petBallPatch;
static void          *g_origThrow = NULL, *g_origHoard = NULL, *g_origTug = NULL;
static SlotPatch      g_throwPatch, g_hoardPatch, g_tugPatch;

static unsigned char *g_stubPage = NULL;
static unsigned       g_stubLenA = 0, g_stubLenB = 0;
static unsigned char  g_stubCopy[256];
static unsigned char  g_jumpA[16], g_jumpB[16];

#define NAT_BABIES 32u
struct ShapeSeen { const void *self; unsigned char guid[16]; bool used; bool applied; };
struct TugSeen   { const void *self; unsigned char guid[16]; bool used; int swallowed; bool pressed, kept; unsigned why; };
static ShapeSeen g_shape[NAT_BABIES];
static TugSeen   g_tugs[NAT_BABIES];
static unsigned  g_evict;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int rdiv(int a, int b) { return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b); }

static int curve(int trait, int low, int high)
{
	trait = clampi(trait, 0, 100);
	if (trait <= 50) return low + rdiv((100 - low) * trait, 50);
	return 100 + rdiv((high - 100) * (trait - 50), 50);
}

int nature_goal_pct(int naughtiness) { return curve(naughtiness, g_env.goalLowPct, g_env.goalHighPct); }
int nature_roll_pct(int messiness)   { return curve(messiness, g_env.messLowPct, g_env.messHighPct); }

int nature_scale_roll(int n, int messiness)
{
	int pct = nature_roll_pct(messiness);
	if (n <= 0 || pct == 100) return n;
	return clampi(rdiv(n * pct, 100), 0, 100);
}

void nature_thresholds(int metabolism, int *upper, int *lower)
{
	int m = clampi(metabolism, 0, 100) - 50;
	*upper = g_env.upperStock + rdiv(m * g_env.upperSpan * g_env.shapePct, 5000);
	*lower = g_env.lowerStock + rdiv(m * g_env.lowerSpan * g_env.shapePct, 5000);
}

int nature_fatness(int v, int upper, int lower)
{
	if (v > upper) return 50 + (int)((double)(v - upper) / (double)(100 - upper) * 50.0);
	if (v < lower) return 50 - (int)((double)(lower - v) / (double)lower * 50.0);
	return 50;
}

int nature_tug_ticks(int independence, int naughtiness)
{
	int i = independence < 0 ? 50 : independence, n = naughtiness < 0 ? 50 : naughtiness;
	int hold = 100 + rdiv(((clampi(i, 0, 100) - 50) + (clampi(n, 0, 100) - 50)) * g_env.tugPct, 100);
	return clampi(rdiv(g_env.tugStock * hold, 100), 2, 30);
}

static void fault(void)
{
	if (g_st.faults++ == 0 && g_env.log)
		g_env.log("trait readers: a read faulted (first time; counted from here on); the game's own function still ran");
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static bool same_baby(const void *self, const unsigned char *guid, const void *s, const unsigned char *g)
{
	if (self != s) return false;
	return !g_env.offGuid || !memcmp(guid, g, 16);
}

template <class T> static T *seen_get(T *tab, const void *baby)
{
	unsigned i; unsigned char g[16] = { 0 };
	if (g_env.offGuid) { __try { memcpy(g, (const char *)baby + g_env.offGuid, 16); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); } }
	for (i = 0; i < NAT_BABIES; i++)
		if (tab[i].used && same_baby(tab[i].self, tab[i].guid, baby, g)) return &tab[i];
	for (i = 0; i < NAT_BABIES; i++) if (!tab[i].used) break;
	if (i == NAT_BABIES) i = g_evict++ % NAT_BABIES;
	memset(&tab[i], 0, sizeof(tab[i]));
	tab[i].used = true; tab[i].self = baby; memcpy(tab[i].guid, g, 16);
	g_st.babies++;
	return &tab[i];
}

static int filter_common(void *orig, void *self, void *chr, unsigned ctx, unsigned ev,
                         unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8)
{
	int r = ((FnFilter)orig)(self, 0, chr, ctx, ev, a3, a4, a5, a6, a7, a8);
	g_st.filterCalls++;
	if (r > 0 && g_goalsOn && chr) {
		int n = -1, pct, out;
		g_st.filterWeights++;
		__try { n = g_env.trait(chr, NAT_NAUGHTINESS); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
		if (n >= 0) {
			pct = nature_goal_pct(n);
			if (pct != 100) {
				out = (int)(((long long)r * pct + 50) / 100);
				if (out < 1) out = 1;
				g_st.weightBefore += r; g_st.weightAfter += out;
				if (out != r) { g_st.filterMoved++; if (out > r) g_st.filterUp++; else g_st.filterDown++; }
				r = out;
			}
		}
	}
	return r;
}

static int __fastcall hk_throw(void *self, void *edx, void *chr, unsigned ctx, unsigned ev,
                               unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8)
{ (void)edx; return filter_common(g_origThrow, self, chr, ctx, ev, a3, a4, a5, a6, a7, a8); }

static int __fastcall hk_hoard(void *self, void *edx, void *chr, unsigned ctx, unsigned ev,
                               unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8)
{ (void)edx; return filter_common(g_origHoard, self, chr, ctx, ev, a3, a4, a5, a6, a7, a8); }

static void shape_look(void *baby)
{
	int m = -1, v = -1, up, lo, f, cur = 0; bool stock; ShapeSeen *s;
	g_st.shapeLooks++;
	m = g_env.trait(baby, NAT_METABOLISM);
	if (m < 0) { g_st.shapeNoRead++; return; }
	v = g_env.bio(baby, g_env.fatBio);
	if (v < 0) { g_st.shapeNoRead++; return; }
	s = seen_get(g_shape, baby);
	nature_thresholds(m, &up, &lo);
	stock = up == g_env.upperStock && lo == g_env.lowerStock;
	if (stock && !s->applied) return;
	f = nature_fatness(v, up, lo);
	if (!g_env.fatRead(baby, &cur)) { g_st.shapeNoRead++; return; }
	if (cur != f) {
		if (g_env.fatWrite(baby, f)) {
			if (stock) g_st.shapeRestores++;
			else { g_st.shapeOverrides++; if (!s->applied && g_env.note) g_env.note("nature_shape,,first_override=1,metabolism=%d,upper=%d,lower=%d,fatness_bio=%d,game_set=%d,now=%d", m, up, lo, v, cur, f); }
			if (!stock) s->applied = true;
		}
	}
	if (stock) s->applied = false;
}

void nature_tick(void *baby)
{
	if (!g_shapeOn || !baby) return;
	__try { shape_look(baby); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

typedef int   (__fastcall *PetBallFn)(void *self, void *edx);
typedef int   (__fastcall *UBallFn)(void *self, void *edx, int ball);
typedef int   (__fastcall *GoalOfFn)(void *gm, void *edx, void **tok, int id, void *s1, void *s2, int priority, int type);

static const struct { unsigned off; const char *what; } TICKLE_FLAGS[] = {
	{ 0x51E1u, "she is being helped to stand or walk (+51E1h)" }, { 0x51E2u, "she is held up on her feet (+51E2h)" }, { 0x51E0u, "she was playing music (+51E0h)" },
	{ 0x5364u, "a tickle of another kind goes on (+5364h)" },     { 0x536Cu, "a tickle for a crying baby goes on (+536Ch)" }, { 0x51E5u, "she took something from the hand, or was helped to stand, and the game never cleared its flag (+51E5h)" },
};
#define TICKLE_NFLAGS (sizeof(TICKLE_FLAGS) / sizeof(TICKLE_FLAGS[0]))
enum { TW_PULLED = 1u << 8, TW_GOALS = 1u << 9, TW_PRIORITY = 1u << 10, TW_SUCKLE = 1u << 11, TW_HAND = 1u << 12, TW_NONE = 1u << 13 };

static unsigned tickle_why(char *b)
{
	unsigned w = 0, i; char *gm = *(char **)(b + g_env.offGm); void *tok = NULL;
	for (i = 0; i < TICKLE_NFLAGS; i++) if (b[TICKLE_FLAGS[i].off]) w |= 1u << i;
	if (!gm || !gm[g_env.offGmOn]) w |= TW_GOALS;
	if (gm) { ((GoalOfFn)(*(void ***)gm)[g_env.gmSlotGoalOf])(gm, 0, &tok, -1, NULL, NULL, g_env.tickleLine, -1); if (tok) w |= TW_PRIORITY; }
	if (*g_env.grabCell) w |= TW_HAND;
	else if (*(const int *)(b + g_env.offState) == g_env.stateSuckle) w |= TW_SUCKLE;
	return w;
}

static void tickle_refused(char *b, TugSeen *s)
{
	char t[700]; unsigned w = s->why ? s->why : (unsigned)TW_NONE, i; int k = 0;
	g_st.pressRefused++; t[0] = 0;
	for (i = 0; i < TICKLE_NFLAGS; i++) if (w & (1u << i)) k += _snprintf(t + k, sizeof(t) - 1 - k, "; %s", TICKLE_FLAGS[i].what);
	if (w & TW_PULLED)   k += _snprintf(t + k, sizeof(t) - 1 - k, "; the press was in the box of the toy she holds, so the game pulls the toy");
	if (w & TW_GOALS)    k += _snprintf(t + k, sizeof(t) - 1 - k, "; her goals are stopped");
	if (w & TW_PRIORITY) k += _snprintf(t + k, sizeof(t) - 1 - k, "; a goal of hers has priority %d or more", g_env.tickleLine);
	if (w & TW_SUCKLE)   k += _snprintf(t + k, sizeof(t) - 1 - k, "; she is at a bottle held out to her");
	if (w & TW_HAND)     k += _snprintf(t + k, sizeof(t) - 1 - k, "; the cursor holds something");
	if (w & TW_NONE)     k += _snprintf(t + k, sizeof(t) - 1 - k, "; none of the game's own tests was against it as the button went down");
	t[sizeof(t) - 1] = 0;
	if (g_env.note) g_env.note("tickle_refused,,why=0x%X,state=%d", w, *(const int *)(b + g_env.offState));
	if ((g_saidWhy & w) == w) return;
	g_saidWhy |= w;
	if (g_env.log) g_env.log("trait readers: a press on a baby did not become a tickle%s (said once a run for each reason; counted after)", t);
}

static void tickle_tick(char *b)
{
	char *shl = *(char **)g_env.shlCell; void **vt = *(void ***)b; TugSeen *s;
	if (!shl) return;
	s = seen_get(g_tugs, b);
	if (b[g_env.offFlag] && !shl[g_env.offPressed]) {
		b[g_env.offFlag] = 0;
		if (s->kept) s->kept = false;
		else {
			g_st.unstuck++;
			if (!g_saidFlag) { g_saidFlag = true; if (g_env.log) g_env.log("trait readers: a baby who took something from the hand (or was helped to stand) can be tickled again: the game sets a flag then (+%Xh) and never clears it (tickle_unstick; said once a run; counted after)", g_env.offFlag); }
		}
	}
	if (s->pressed) {
		s->pressed = false;
		if (((PetBallFn)vt[g_env.slotAmTickled])(b, 0) & 0xFF) g_st.pressTickled++;
		else {
			if (*(const int *)(b + g_env.offTugCount) > 0) s->why |= TW_PULLED;
			tickle_refused(b, s);
		}
	}
	if (!shl[g_env.offPressed] || shl[g_env.offPressedBefore]) return;
	if (((PetBallFn)vt[g_env.slotPetBall])(b, 0) == ((UBallFn)vt[g_env.slotUBall])(b, 0, 0)) return;
	if (g_env.keepPress && g_env.keepPress(b)) {
		if (!b[g_env.offFlag]) { b[g_env.offFlag] = 1; s->kept = true; }
		g_st.pressKept++;
		if (g_env.note) g_env.note("tickle_kept,,why=shift held and she lies,state=%d", *(const int *)(b + g_env.offState));
		if (!g_saidKept) { g_saidKept = true; if (g_env.log) g_env.log("trait readers: a press with shift held on a baby past infancy who lies does not tickle her, so that a double click can roll her over (lie_down_any_age, infant_flip; said once a run; counted after)"); }
		return;
	}
	g_st.presses++;
	s->pressed = true; s->why = tickle_why(b);
}

static int hair_ask(char *b, int none)
{
	static int keep[1024]; char *x = *(char **)(b + g_env.offXBallz), *l, *c; int *on, n, i, any = 0, r = none;
	l = x ? *(char **)(x + g_env.offLnz) : NULL; c = l ? *(char **)(l + g_env.offCounts) : NULL;
	n = c ? *(const int *)(c + g_env.offAdded) : 0;
	if (n <= 0 || n > g_env.addedMax) return none;
	on = (int *)(x + g_env.offAddedOn);
	for (i = 0; i < n; i++) { keep[i] = on[i]; if (on[i] > 0) any++; }
	if (!any) return none;
	for (i = 0; i < n; i++) if (on[i] > 0) on[i] = 0;
	__try { r = ((PetBallFn)g_origPetBall)(b, 0); }
	__finally { for (i = 0; i < n; i++) on[i] = keep[i]; }
	return r;
}
static int __fastcall hk_petball(void *self, void *edx)
{
	int r = ((PetBallFn)g_origPetBall)(self, 0), none, q; char *shl;
	if (!g_hairOn || !self) return r;
	__try {
		shl = *(char **)g_env.shlCell;
		if (!shl || !shl[g_env.offPressed] || *g_env.grabCell) return r;
		none = ((UBallFn)(*(void ***)self)[g_env.slotUBall])(self, 0, 0);
		if (r != none) return r;
		q = hair_ask((char *)self, none);
		if (q != none) {
			r = q; g_st.hairs++;
			if (!g_saidHair) { g_saidHair = true; if (g_env.log) g_env.log("trait readers: a press on a baby's hair counts for the ball of hers behind it (ball %d; the game counts her %d own balls only; tickle_hair; said once a run; counted after)", q, 120); }
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return r;
}

static void __fastcall hk_tug(void *self, void *edx)
{
	int i = -1, n = -1, t = g_env.tugStock, c0 = -1, c1 = -1; int *cnt = NULL; TugSeen *s = NULL;
	int lowered = 0, raised = 0;
	g_st.tugCalls++;
	if (g_unstickOn && self) {
		__try { tickle_tick((char *)self); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	if (g_tugOn && self) {
		__try {
			cnt = (int *)((char *)self + g_env.offTugCount);
			c0 = *cnt;
			if (c0 > 0) {
				i = g_env.trait(self, NAT_INDEPENDENCE); n = g_env.trait(self, NAT_NAUGHTINESS);
				t = nature_tug_ticks(i, n);
				s = seen_get(g_tugs, self);
				g_st.tugActive++;
				if (t > g_env.tugStock && c0 == g_env.tugStock - 1 && s->swallowed < t - g_env.tugStock) { *cnt = c0 - 1; lowered = 1; }
				else if (t < g_env.tugStock && c0 == t - 1 && c0 < g_env.tugStock - 1)                     { *cnt = g_env.tugStock - 1; raised = 1; }
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); cnt = NULL; lowered = raised = 0; }
	}
	((FnTug)g_origTug)(self, 0);
	if (cnt && (lowered || raised || s)) {
		__try {
			c1 = *cnt;
			if (lowered) {
				if (c1 == g_env.tugStock - 1) { s->swallowed++; g_st.tugHeld++; }
				else if (c1 == c0 - 1) *cnt = c0;
			} else if (raised) {
				if (c1 == g_env.tugStock - 1) *cnt = c0;
				else if (c1 >= g_env.tugStock) g_st.tugEarly++;
			}
			if (s && (c1 == 0 || c1 >= g_env.tugStock)) { if (c1 >= g_env.tugStock) g_st.tugReleased++; s->swallowed = 0; }
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
}

static int __cdecl scale_a(int n, void *baby)
{
	int m = -1, r = n;
	g_st.rollsA++;
	if (g_messOn && baby) {
		__try { m = g_env.trait(baby, NAT_MESSINESS); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
		if (m >= 0) { r = nature_scale_roll(n, m); g_st.rollSumBefore += n; g_st.rollSumAfter += r; if (r != n) g_st.rollsMoved++; }
	}
	return r;
}

static int __cdecl scale_b(int n, void *baby)
{
	int m = -1, r = n;
	g_st.rollsB++;
	if (g_messOn && baby) {
		__try { m = g_env.trait(baby, NAT_MESSINESS); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
		if (m >= 0) { r = nature_scale_roll(n, m); g_st.rollSumBefore += n; g_st.rollSumAfter += r; if (r != n) g_st.rollsMoved++; }
	}
	return r;
}

static unsigned put32(unsigned char *p, unsigned v) { memcpy(p, &v, 4); return 4; }

static unsigned build_stub(unsigned char *out, int valDisp, int thisDisp, const void *fn, const unsigned char *resume)
{
	unsigned n = 0;
	out[n++] = 0x9C;
	out[n++] = 0x50;
	out[n++] = 0x51;
	out[n++] = 0x8B; out[n++] = 0x85; n += put32(out + n, (unsigned)thisDisp);
	out[n++] = 0x50;
	out[n++] = 0xFF; out[n++] = 0xB5; n += put32(out + n, (unsigned)valDisp);
	out[n++] = 0xB8; n += put32(out + n, (unsigned)(UINT_PTR)fn);
	out[n++] = 0xFF; out[n++] = 0xD0;
	out[n++] = 0x83; out[n++] = 0xC4; out[n++] = 0x08;
	out[n++] = 0x8B; out[n++] = 0xD0;
	out[n++] = 0x59;
	out[n++] = 0x58;
	out[n++] = 0x9D;
	out[n++] = 0x52;
	out[n++] = 0xE9; n += put32(out + n, (unsigned)(resume - (out + n + 4)));
	return n;
}

static bool write_code(unsigned char *at, const unsigned char *bytes, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, bytes, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return true;
}

static bool site_shape_ok(const unsigned char *b, unsigned len, int disp)
{
	return len == 7 && b[0] == 0x8B && b[1] == 0x95 && b[6] == 0x52 && memcmp(b + 2, &disp, 4) == 0;
}

static void clear_all(void)
{
	memset(g_shape, 0, sizeof(g_shape)); memset(g_tugs, 0, sizeof(g_tugs)); g_evict = 0; g_saidFlag = g_saidHair = g_saidKept = false; g_saidWhy = 0;
}

bool nature_install(const NatureEnv &env, char *why, unsigned cap)
{
	SlotPatch sp; PatchResult pr; bool throwDone = false, hoardDone = false, tugDone = false; char w[200];
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.goals && !env.shape && !env.tug && !env.mess && !env.unstick && !env.hair) return refuse(why, cap, "all five parts are switched off: nothing to install");
	if (!env.trait) return refuse(why, cap, "incomplete environment: no way to read a trait");
	if (env.goalLowPct < 1 || env.goalHighPct < 100 || env.goalLowPct > 100 || env.goalHighPct > 1000)
		return refuse(why, cap, "the goal weight range %d..%d%% must hold 1 <= low <= 100 <= high <= 1000", env.goalLowPct, env.goalHighPct);
	if (env.messLowPct < 0 || env.messHighPct < 100 || env.messLowPct > 100 || env.messHighPct > 1000)
		return refuse(why, cap, "the roll range %d..%d%% must hold 0 <= low <= 100 <= high <= 1000", env.messLowPct, env.messHighPct);
	if (env.tugPct < 0 || env.tugPct > 100) return refuse(why, cap, "the tug span %d%% must be 0..100", env.tugPct);
	if (env.shapePct < 0 || env.shapePct > 200) return refuse(why, cap, "the shape span %d%% must be 0..200", env.shapePct);
	if (env.goals) {
		if (!env.throwVtable || !env.throwStock || !env.hoardVtable || !env.hoardStock || env.slotFilter >= env.throwSlots || env.slotFilter >= env.hoardSlots)
			return refuse(why, cap, "incomplete environment: a goal's table, its stock Filter or its slot is missing");
	}
	if (env.shape) {
		if (!env.bio || !env.fatRead || !env.fatWrite) return refuse(why, cap, "incomplete environment: the biorhythm or the fatness access is missing");
		if (env.upperStock < 1 || env.upperStock > 98 || env.lowerStock < 1 || env.lowerStock > env.upperStock)
			return refuse(why, cap, "the stock thresholds %d and %d are not 1 <= lower <= upper <= 98", env.upperStock, env.lowerStock);
		if (env.upperSpan < 0 || env.lowerSpan < 0 || env.upperStock + (env.upperSpan * env.shapePct + 99) / 100 > 98 || env.lowerStock - (env.lowerSpan * env.shapePct + 99) / 100 < 1)
			return refuse(why, cap, "the threshold spans %d and %d at a shape span of %d%% would put a threshold outside 1..98", env.upperSpan, env.lowerSpan, env.shapePct);
	}
	if (env.unstick || env.hair) {
		if (!env.shlCell || !env.offPressed || !env.offPressedBefore || !env.grabCell || !env.slotUBall || !env.slotPetBall)
			return refuse(why, cap, "incomplete environment: the press or the calls of the lost tickles are missing");
	}
	if (env.unstick && (!env.offFlag || !env.offGm || !env.offGmOn || !env.offState || env.tickleLine < 1 || !env.slotAmTickled))
		return refuse(why, cap, "incomplete environment: the tickle's flag or the tests the game makes are missing");
	if (env.hair && (!env.babyVtable || env.slotPetBall >= env.babySlots || !env.stockPetBall || !env.offXBallz || !env.offLnz || !env.offCounts || !env.offAdded || !env.offAddedOn || env.addedMax < 1 || env.addedMax > 1024))
		return refuse(why, cap, "incomplete environment: WhichBallBeingPet or where her added balls are is missing");
	if (env.tug || env.unstick) {
		if (!env.babyVtable || !env.stockTug || env.slotTug >= env.babySlots || !env.offTugCount || env.tugStock < 4 || env.tugStock > 20)
			return refuse(why, cap, "incomplete environment: BabySprite's table, the tug's stock body, its slot or the counter is missing");
	}
	if (env.mess) {
		if (!env.siteA || !env.siteB || !env.stockA || !env.stockB || env.siteLen != 7) return refuse(why, cap, "incomplete environment: a roll site or its stock bytes is missing");
		if (!site_shape_ok(env.stockA, env.siteLen, env.dispA) || !site_shape_ok(env.stockB, env.siteLen, env.dispB))
			return refuse(why, cap, "a roll site's stock bytes are not `mov edx,[ebp+disp] / push edx` with the pinned frame slot");
		if (env.dispA >= 0 || env.dispB >= 0 || env.dispThis >= 0 || env.dispA == env.dispB) return refuse(why, cap, "the roll sites' frame slots must be locals (negative) and different");
		__try {
			if (memcmp(env.siteA, env.stockA, env.siteLen) || memcmp(env.siteB, env.stockB, env.siteLen))
				return refuse(why, cap, "a roll site does not hold the stock bytes: something else has changed it, so Memoryz leaves it alone");
		} __except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "a roll site cannot be read"); }
	}

	g_env = env; memset(&g_st, 0, sizeof(g_st)); clear_all();
	g_origThrow = g_origHoard = g_origTug = NULL;
	g_goalsOn = g_shapeOn = g_tugOn = g_messOn = g_unstickOn = g_hairOn = g_tugSlot = false;

	if (env.goals) {
		memset(&sp, 0, sizeof(sp));
		sp.name = "BabyGoalThrowSpriteAtSprite::Filter"; sp.slot = env.slotFilter; sp.expect = env.throwStock; sp.replacement = (void *)hk_throw; sp.savedOrig = &g_origThrow;
		g_throwPatch = sp;
		sp.name = "BabyGoalHoardSprites::Filter"; sp.expect = env.hoardStock; sp.replacement = (void *)hk_hoard; sp.savedOrig = &g_origHoard;
		g_hoardPatch = sp;
		g_goalsOn = true;
		pr = patch_slots_install(env.throwVtable, env.throwSlots, &g_throwPatch, 1, w, sizeof(w));
		if (pr != PATCH_OK) { g_goalsOn = false; return refuse(why, cap, "%s", w); }
		throwDone = true;
		pr = patch_slots_install(env.hoardVtable, env.hoardSlots, &g_hoardPatch, 1, w, sizeof(w));
		if (pr != PATCH_OK) {
			g_goalsOn = false; patch_slots_remove(env.throwVtable, env.throwSlots, &g_throwPatch, 1);
			return refuse(why, cap, "%s", w);
		}
		hoardDone = true;
	}
	if (env.tug || env.unstick) {
		memset(&sp, 0, sizeof(sp));
		sp.name = "BabySprite::HandleUserTugging"; sp.slot = env.slotTug; sp.expect = env.stockTug; sp.replacement = (void *)hk_tug; sp.savedOrig = &g_origTug;
		g_tugPatch = sp;
		g_tugOn = env.tug; g_unstickOn = env.unstick; g_tugSlot = true;
		pr = patch_slots_install(env.babyVtable, env.babySlots, &g_tugPatch, 1, w, sizeof(w));
		if (pr != PATCH_OK) {
			g_tugOn = g_unstickOn = g_tugSlot = false;
			if (hoardDone) patch_slots_remove(env.hoardVtable, env.hoardSlots, &g_hoardPatch, 1);
			if (throwDone) patch_slots_remove(env.throwVtable, env.throwSlots, &g_throwPatch, 1);
			g_goalsOn = false;
			return refuse(why, cap, "%s", w);
		}
		tugDone = true;
	}
	if (env.hair) {
		memset(&sp, 0, sizeof(sp));
		sp.name = "BabySprite::WhichBallBeingPet"; sp.slot = env.slotPetBall; sp.expect = env.stockPetBall; sp.replacement = (void *)hk_petball; sp.savedOrig = &g_origPetBall;
		g_petBallPatch = sp; g_hairOn = true;
		pr = patch_slots_install(env.babyVtable, env.babySlots, &g_petBallPatch, 1, w, sizeof(w));
		if (pr != PATCH_OK) {
			g_hairOn = false;
			if (tugDone) patch_slots_remove(env.babyVtable, env.babySlots, &g_tugPatch, 1);
			if (hoardDone) patch_slots_remove(env.hoardVtable, env.hoardSlots, &g_hoardPatch, 1);
			if (throwDone) patch_slots_remove(env.throwVtable, env.throwSlots, &g_throwPatch, 1);
			g_goalsOn = g_tugOn = g_unstickOn = g_tugSlot = false;
			return refuse(why, cap, "%s", w);
		}
	}
	if (env.mess) {
		DWORD old; unsigned char built[160]; bool ok = true;
		g_stubPage = (unsigned char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		if (!g_stubPage) ok = false;
		if (ok) {
			g_stubLenA = build_stub(g_stubPage, env.dispA, env.dispThis, (const void *)scale_a, env.siteA + env.siteLen);
			g_stubLenB = build_stub(g_stubPage + 128, env.dispB, env.dispThis, (const void *)scale_b, env.siteB + env.siteLen);
			memcpy(g_stubCopy, g_stubPage, g_stubLenA); memcpy(g_stubCopy + 128, g_stubPage + 128, g_stubLenB);
			if (!VirtualProtect(g_stubPage, 4096, PAGE_EXECUTE_READ, &old)) ok = false;
		}
		if (ok) {
			FlushInstructionCache(GetCurrentProcess(), g_stubPage, 256);
			memset(g_jumpA, 0x90, sizeof(g_jumpA)); memset(g_jumpB, 0x90, sizeof(g_jumpB));
			g_jumpA[0] = 0xE9; put32(g_jumpA + 1, (unsigned)(g_stubPage - (env.siteA + 5)));
			g_jumpB[0] = 0xE9; put32(g_jumpB + 1, (unsigned)(g_stubPage + 128 - (env.siteB + 5)));
			(void)built;
			g_messOn = true;
			if (!write_code(env.siteA, g_jumpA, env.siteLen)) ok = false;
			else if (!write_code(env.siteB, g_jumpB, env.siteLen)) { write_code(env.siteA, env.stockA, env.siteLen); ok = false; }
		}
		if (!ok) {
			g_messOn = false;
			if (g_stubPage) { VirtualFree(g_stubPage, 0, MEM_RELEASE); g_stubPage = NULL; }
			if (tugDone) patch_slots_remove(env.babyVtable, env.babySlots, &g_tugPatch, 1);
			if (hoardDone) patch_slots_remove(env.hoardVtable, env.hoardSlots, &g_hoardPatch, 1);
			if (throwDone) patch_slots_remove(env.throwVtable, env.throwSlots, &g_throwPatch, 1);
			if (g_hairOn) { patch_slots_remove(env.babyVtable, env.babySlots, &g_petBallPatch, 1); g_hairOn = false; }
			g_goalsOn = g_tugOn = g_unstickOn = g_tugSlot = false;
			return refuse(why, cap, "could not write the roll stubs or jumps (%lu)", GetLastError());
		}
	}
	g_shapeOn = env.shape;
	g_installed = true;
	return true;
}

bool nature_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "the trait readers are not installed");
	if (g_goalsOn) {
		if (!patch_slots_hold(g_env.throwVtable, g_env.throwSlots, &g_throwPatch, 1, why, cap)) return false;
		if (!patch_slots_hold(g_env.hoardVtable, g_env.hoardSlots, &g_hoardPatch, 1, why, cap)) return false;
	}
	if (g_hairOn && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, &g_petBallPatch, 1, why, cap)) return false;
	if (g_tugSlot && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, &g_tugPatch, 1, why, cap)) return false;
	if (g_messOn) {
		__try {
			if (memcmp(g_env.siteA, g_jumpA, g_env.siteLen) || memcmp(g_env.siteB, g_jumpB, g_env.siteLen))
				return refuse(why, cap, "a roll site no longer holds Memoryz's jump: something else has written it");
			if (memcmp(g_stubPage, g_stubCopy, g_stubLenA) || memcmp(g_stubPage + 128, g_stubCopy + 128, g_stubLenB))
				return refuse(why, cap, "Memoryz's roll stub has changed");
		} __except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "a roll site or its stub cannot be read"); }
	}
	return true;
}

void nature_stats(NatureStats *out) { *out = g_st; }

void nature_summary(char *out, unsigned cap)
{
	int k;
	if (!out || !cap) return;
	k = _snprintf(out, cap - 1,
	    "goals %s: %u Filter calls, %u gave a weight, %u moved (%u up, %u down; weights %lld -> %lld); "
	    "shape %s: %u looks, %u overrides, %u restores, %u unreadable; "
	    "tug %s: %u calls, %u while pulled, %u extra ticks held, %u released early (%u releases seen); "
	    "rolls %s: %u (bring up) + %u (throw), %u moved (sum %lld -> %lld); "
	    "lost tickles %s%s: flag cleared %u times, %u presses on hair, %u presses on a baby, %u tickled her, %u did not, %u kept for a roll; %u faults",
	    g_goalsOn ? "ON" : "off", g_st.filterCalls, g_st.filterWeights, g_st.filterMoved, g_st.filterUp, g_st.filterDown, g_st.weightBefore, g_st.weightAfter,
	    g_shapeOn ? "ON" : "off", g_st.shapeLooks, g_st.shapeOverrides, g_st.shapeRestores, g_st.shapeNoRead,
	    g_tugOn ? "ON" : "off", g_st.tugCalls, g_st.tugActive, g_st.tugHeld, g_st.tugEarly, g_st.tugReleased,
	    g_messOn ? "ON" : "off", g_st.rollsA, g_st.rollsB, g_st.rollsMoved, g_st.rollSumBefore, g_st.rollSumAfter,
	    g_unstickOn ? "flag ON" : "flag off", g_hairOn ? ", hair ON" : ", hair off", g_st.unstuck, g_st.hairs, g_st.presses, g_st.pressTickled, g_st.pressRefused, g_st.pressKept, g_st.faults);
	if (k < 0) k = (int)cap - 1;
	out[k] = 0;
}

void nature_remove(void)
{
	if (g_installed) {
		if (g_goalsOn) {
			patch_slots_remove(g_env.throwVtable, g_env.throwSlots, &g_throwPatch, 1);
			patch_slots_remove(g_env.hoardVtable, g_env.hoardSlots, &g_hoardPatch, 1);
		}
		if (g_hairOn) patch_slots_remove(g_env.babyVtable, g_env.babySlots, &g_petBallPatch, 1);
		if (g_tugSlot) patch_slots_remove(g_env.babyVtable, g_env.babySlots, &g_tugPatch, 1);
		if (g_messOn) {
			__try {
				if (!memcmp(g_env.siteA, g_jumpA, g_env.siteLen)) write_code(g_env.siteA, g_env.stockA, g_env.siteLen);
				if (!memcmp(g_env.siteB, g_jumpB, g_env.siteLen)) write_code(g_env.siteB, g_env.stockB, g_env.siteLen);
			} __except (EXCEPTION_EXECUTE_HANDLER) {}
			if (g_stubPage) { VirtualFree(g_stubPage, 0, MEM_RELEASE); g_stubPage = NULL; }
		}
	}
	g_installed = false; g_goalsOn = g_shapeOn = g_tugOn = g_messOn = g_unstickOn = g_hairOn = g_tugSlot = false;
	memset(&g_st, 0, sizeof(g_st)); clear_all();
}
