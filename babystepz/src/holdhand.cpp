#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "holdhand.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define HH_BABIES 64u

typedef int *(__fastcall *FnHold)(void *self, void *edx, int *out);
typedef const void *(__fastcall *FnOffset)(void *self, void *edx, int *out, void *state, const void *rect, int ball);
typedef const void *(__fastcall *FnRect)(void *self, void *edx);
typedef void (__fastcall *FnSet)(void *fudger, void *edx, int v);

static HoldHandEnv   g_env;
static HoldHandStats g_st;
static bool          g_installed = false, g_on = false;
static unsigned      g_rows = 0;
static struct { void *baby, *held; } g_run[HH_BABIES];
static unsigned      g_evict = 0;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

bool holdhand_parked(int frame)
{
	unsigned i;
	for (i = 0; i < g_env.nParked; i++) {
		if (frame < g_env.parked[i][0]) return false;
		if (frame <= g_env.parked[i][1]) return true;
	}
	return false;
}

static bool run_begins(void *baby, void *held)
{
	unsigned i, at = HH_BABIES;
	for (i = 0; i < HH_BABIES; i++) {
		if (g_run[i].baby == baby) { if (g_run[i].held == held) return false; at = i; break; }
		if (!g_run[i].baby && at == HH_BABIES) at = i;
	}
	if (at == HH_BABIES) { at = g_evict; g_evict = (g_evict + 1) % HH_BABIES; }
	g_run[at].baby = baby; g_run[at].held = held;
	return true;
}

static void run_ends(void *baby)
{
	unsigned i;
	for (i = 0; i < HH_BABIES; i++) if (g_run[i].baby == baby) { g_run[i].held = NULL; return; }
}

static void tell(void *baby, void *held, int ball, int frame, const int *from, const int *to)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; char guid[33], toy[200]; int i;
	if (!g_env.note || g_rows >= g_env.rowsMax) return;
	g_rows++;
	for (i = 0; i < 16; i++) _snprintf(guid + 2 * i, 3, "%02x", g[i]);
	guid[32] = 0;
	if (g_env.describe) g_env.describe(held, toy, sizeof(toy)); else _snprintf(toy, sizeof(toy), "%p", held);
	toy[sizeof(toy) - 1] = 0;
	g_env.note("held_toy_hand,%s,toy=[%s],ball=%d,frame=%d,state=%d,parked_at=%d/%d,hand_at=%d/%d", guid, toy, ball, frame, AT(baby, g_env.offState, int), from[0], from[1], to[0], to[1]);
}

static void point_toy(void *baby, void *held)
{
	int roll = 0; unsigned i;
	if (!g_env.point || !g_env.point(baby, held, &roll)) return;
	for (i = 0; i < g_env.nTurns; i++) {
		int v = i ? 0 : roll;
		((FnSet)g_env.setNow)((char *)held + g_env.offFudgers + (unsigned)g_env.turns[i][0] * g_env.fudgerSize, 0, v); AT(held, g_env.turns[i][1], int) = v;
	}
	g_st.pointed++;
}

static bool keep_in_hand(void *baby, int *pt)
{
	void *held = AT(baby, g_env.offHeld, void *), *set = AT(baby, g_env.offBallSet, void *); int *state = (int *)((char *)baby + g_env.offBallPos);
	const void *rect; int own[2] = { 0, 0 }, hand[2] = { 0, 0 }, dx, dy, ball = AT(baby, g_env.offBall, int);
	if (!held || (g_env.emptyCell && held == *g_env.emptyCell)) { g_st.notHeld++; run_ends(baby); return false; }
	if ((ball != g_env.holdBall && ball != g_env.holdBall2) || !set) { g_st.otherBall++; g_st.lastOther = ball; run_ends(baby); return false; }
	if (AT(baby, g_env.offState, int) == g_env.stateDrink) { g_st.drink++; run_ends(baby); return false; }
	point_toy(baby, held);
	if (g_env.between) {
		int from[2] = { 0, 0 }, glide = 0, left = g_env.between(baby, held, from, &glide), i;
		if (left >= 0 && (left > 0 || glide > 0)) {
			rect = ((FnRect)(*(void ***)baby)[g_env.slotRect])(baby, 0);
			((FnOffset)g_env.ballOffset)(set, 0, own, state, rect, ball);
			if (own[0] != pt[0] || own[1] != pt[1]) { g_st.otherPoint++; run_ends(baby); return false; }
			if (holdhand_parked(*state)) { ((FnOffset)g_env.ballOffset)(set, 0, hand, state, rect, g_env.handBall); pt[0] = hand[0]; pt[1] = hand[1]; }
			((FnOffset)g_env.ballOffset)(set, 0, hand, state, rect, g_env.leftBall);
			for (i = 0; i < 2; i++) { int at = pt[i] + (hand[i] - pt[i]) * left / 256; pt[i] = at + (from[i] - at) * glide / 256; }
			g_st.between++; run_ends(baby);
			return true;
		}
	}
	if (!holdhand_parked(*state)) { g_st.placed++; run_ends(baby); return false; }
	rect = ((FnRect)(*(void ***)baby)[g_env.slotRect])(baby, 0);
	((FnOffset)g_env.ballOffset)(set, 0, own, state, rect, ball);
	if (own[0] != pt[0] || own[1] != pt[1]) { g_st.otherPoint++; run_ends(baby); return false; }
	((FnOffset)g_env.ballOffset)(set, 0, hand, state, rect, g_env.handBall);
	dx = hand[0] - pt[0]; dy = hand[1] - pt[1];
	if (dx < 0) dx = -dx;
	if (dy < 0) dy = -dy;
	if (dy > dx) dx = dy;
	if (dx > g_st.maxPx) g_st.maxPx = dx;
	g_st.moved++;
	if (run_begins(baby, held)) { g_st.runs++; tell(baby, held, ball, *state, own, hand); }
	pt[0] = hand[0]; pt[1] = hand[1];
	return true;
}

static void fault(unsigned code)
{
	g_st.faults++;
	if (g_env.log && g_st.faults == 1) g_env.log("held toy in her hand: exception 0x%08X while reading where her hand is: the game's own place is kept", code);
	if (g_st.faults >= HH_MAX_FAULTS) { g_on = false; if (g_env.log) g_env.log("held toy in her hand: OFF for this session after %u faults", g_st.faults); }
}

static int *__fastcall hold_wrapper(void *baby, void *, int *out)
{
	int *p = ((FnHold)g_env.stockHoldPoint)(baby, 0, out);
	if (!g_on || !p) return p;
	g_st.calls++;
	__try { keep_in_hand(baby, p); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault(GetExceptionCode()); }
	return p;
}

static void align_inner(void *state, int *out)
{
	void *baby = (char *)state - g_env.offBallPos;
	if (*(const void **)baby != g_env.babyTable) { g_st.alignOther++; return; }
	g_st.calls++; g_st.alignCalls++;
	if (keep_in_hand(baby, out)) g_st.alignMoved++;
}

static const void *__fastcall align_wrapper(void *set, void *, int *out, void *state, const void *rect, int ball)
{
	const void *r = ((FnOffset)g_env.ballOffset)(set, 0, out, state, rect, ball);
	if (!g_on) return r;
	__try { align_inner(state, out); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault(GetExceptionCode()); }
	return r;
}

void *holdhand_wrapper(void) { return (void *)hold_wrapper; }
void *holdhand_align(void) { return (void *)align_wrapper; }

bool holdhand_install(const HoldHandEnv &env, char *why, unsigned cap)
{
	unsigned i;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.stockHoldPoint || !env.ballOffset) return refuse(why, cap, "the engine's hold point or ball place is missing");
	if (!env.offHeld || !env.offBall || !env.offBallSet || !env.offBallPos || !env.offState || !env.offGuid) return refuse(why, cap, "a field of the baby's is missing");
	if (env.holdBall < 0 || env.holdBall2 < 0 || env.handBall < 0 || env.holdBall == env.handBall || env.holdBall2 == env.handBall || env.holdBall == env.holdBall2)
		return refuse(why, cap, "the hold balls (%d, %d) and the hand ball (%d) are not three balls", env.holdBall, env.holdBall2, env.handBall);
	if (env.between && (env.leftBall <= 0 || env.leftBall == env.handBall || env.leftBall == env.holdBall || env.leftBall == env.holdBall2)) return refuse(why, cap, "her left palm's ball (%d) is not a fourth one", env.leftBall);
	if (env.point && (!env.setNow || !env.offFudgers || !env.fudgerSize || !env.turns || !env.nTurns)) return refuse(why, cap, "which way a held toy points: the toy's fudgers were not given");
	if (!env.babyTable) return refuse(why, cap, "the babies' table is missing");
	if (!env.parked || !env.nParked) return refuse(why, cap, "there is no list of parked frames");
	for (i = 0; i < env.nParked; i++)
		if (env.parked[i][0] > env.parked[i][1] || env.parked[i][0] < 0 || (i && env.parked[i][0] <= env.parked[i - 1][1]))
			return refuse(why, cap, "the parked frames are not rising ranges (range %u: %d..%d)", i, env.parked[i][0], env.parked[i][1]);
	g_env = env;
	if (!g_env.rowsMax) g_env.rowsMax = 200;
	memset(&g_st, 0, sizeof(g_st)); g_st.lastOther = -1; memset(g_run, 0, sizeof(g_run)); g_evict = 0; g_rows = 0;
	g_installed = g_on = true;
	return true;
}

void holdhand_disable(void) { g_on = false; }
void holdhand_remove(void) { g_on = g_installed = false; }
bool holdhand_live(void) { return g_on; }
void holdhand_stats(HoldHandStats *out) { if (out) *out = g_st; }

void holdhand_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap, "hold points asked %u: kept in her hand %u (%u runs, at most %d px from the parked spot), placed by the frame %u, an infant's play %u, rolled to be seen from the side %u, drinking %u, nothing held %u, held at another ball %u (the last: %d), answered another way %u; of them asked by a toy held in both hands %u, kept in her hand %u (for no baby: %u); faults %u",
	          g_st.calls, g_st.moved, g_st.runs, g_st.maxPx, g_st.placed, g_st.between, g_st.pointed, g_st.drink, g_st.notHeld, g_st.otherBall, g_st.lastOther, g_st.otherPoint, g_st.alignCalls, g_st.alignMoved, g_st.alignOther, g_st.faults);
	out[cap - 1] = 0;
}
