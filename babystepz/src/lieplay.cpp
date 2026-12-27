#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "lieplay.h"
#include "infantplay.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define RECS        16
#define QUEUE       14
#define TOKBUF      0x200
#define CAP_MAX     64
#define MAX_FAULTS  3
#define HEADINGS    9
#define STALE_MS    1500u
#define FRESH_MS    500u
#define WAIT_MS     8000u
#define TURN_MS     4000u
#define TURN_NEAR   6
#define RUN_MS      6000u
#define OUT_MS      2500u
#define FAR_PX      70
#define BAT_BACK    5
#define BAT_MIN     2
#define BAT_MAX     3
#define SLACK_PX    24
#define GLIDE_TICKS 4
#define LOOK_AGAIN_MS 2000u
#define HAND_AGAIN_MS 150u
#define OFFER_MS    400u
#define AGAIN_MS    4000u
#define SETTLE_MS   3000u
#define NIBBLE      3
#define SEEN_AT     12
#define KEEP_LO     6000
#define KEEP_HI     18000
#define KEEP_MAX_MS 180000u

typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef unsigned (__fastcall *FnAsk)(void *self, void *edx);
typedef int   (__fastcall *FnInt1)(void *self, void *edx, int a);
typedef void  (__fastcall *FnVoid0)(void *self, void *edx);
typedef void  (__fastcall *FnVoid1)(void *self, void *edx, int a);
typedef void  (__fastcall *FnVoid2)(void *self, void *edx, int a, int b);
typedef void  (__fastcall *FnAdd)(void *self, void *edx, const void *token);
typedef const int *(__fastcall *FnRect)(void *self, void *edx);
typedef void  (__fastcall *FnPlay)(void *self, void *edx, int script, void *a, void *b);
typedef void  (__fastcall *FnNeutral)(void *self, void *edx, int type);
typedef void  (__fastcall *FnAttach)(void *self, void *edx, void *toy, int ball, int a, int b, int c, void *d, int e, int f);

enum { P_NONE, P_WAIT, P_TURN, P_OUT, P_IN, P_PLAY, P_LAY, P_KEEP, P_END, P_DOWN };
static const char *const PHASE[] = { "none", "wait", "turn", "out", "in", "play", "lay", "keep", "end", "down" };
enum { T_PLAIN, T_SHAKE, T_SWING, T_MOUTH, T_LOOK, T_LIFT, T_OVER };
enum { NO = 0, TOUCH = 1, TAKE = 2 };
enum { ON = 1, ENDED = 2, FAILED = 3 };
static const char *const SIDE[2] = { "back", "tummy" };

struct Rec {
	void    *baby, *toy, *last;
	bool     infant; int side, phase, what;
	bool     from;
	unsigned t0, moveAt, lastRun, holdEnd, lastEnd, lastLook, lastHand, near_, since; bool ended;
	int      grip, aim; bool aimed, aimOn; unsigned char aimWas;
	bool     grabbed, stop, good;
	int      q[QUEUE][3], nq, pos, cur;
	bool     frames; int rest;
	int      outAt; unsigned wob;
	int      lastMove, moves;
	bool     leftHand, passing, sound; int left, soundAt, glide, fromAt[2];
	int      point, roll;
	bool     keep, kept; void *with; unsigned withAt;
	unsigned used;
};

static LiePlayEnv   g_env;
static LiePlayStats g_st;
static Rec          g_rec[RECS];
static unsigned     g_clock;
static bool         g_installed, g_on, g_idsTried;
static int          g_goal = -1, g_plan = -1;
static bool         g_saidReach[2][2], g_saidGrab[2], g_saidTouch, g_saidBat, g_saidDone, g_saidMissed, g_saidMouth, g_saidPass, g_saidNoGoal, g_saidKept, g_saidKeptLong;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void *vslot(const void *o, unsigned s) { return (*(void ***)o)[s]; }
static bool  is_real(const void *s)           { return s && s != *g_env.emptyCell && s != *g_env.cursorCell; }
static void *grabber(void *s)                 { void *g = ((FnThis)vslot(s, g_env.vsGetGrabbing))(s, 0); return g && g != *g_env.emptyCell ? g : NULL; }
static int   adj(void *s, int a)              { return ((FnInt1)vslot(s, g_env.vsGetAdj))(s, 0, a); }
static void *holding(void *b)                 { void *h = AT(b, g_env.offHeld, void *); return is_real(h) ? h : NULL; }
static const int *rect_of(void *s)            { return ((FnRect)vslot(s, g_env.vsGetRect))(s, 0); }
static int   heading_of(void *b)              { return AT(b, g_env.offHeading, int); }
static int   norm(int h)                      { return ((h + 128) & 255) - 128; }
static int   apart(int a, int b)              { int d = norm(a - b); return d < 0 ? -d : d; }
static void  gm_call(void *b, unsigned s)     { void *gm = AT(b, g_env.offGoalManager, void *); if (gm) ((FnVoid0)vslot(gm, s))(gm, 0); }
static int   roll(int lo, int hi)             { int r = g_env.rand2(lo, hi); return r < lo || r > hi ? lo : r; }
static bool  asleep(void *b)                  { return (((FnAsk)vslot(b, g_env.vsAsleep))(b, 0) & 0xFFu) != 0; }
static bool  some(const int run[2])           { return run[0] > 0; }

static bool on_list(const void *s)
{
	void **data = *(void ***)g_env.fastList; int n = *(const int *)((const char *)g_env.fastList + 4), i;
	if (!s || !data || n <= 0 || n > 4096) return false;
	for (i = 0; i < n; i++) if (data[i] == s) return true;
	return false;
}

static const char *who(const void *baby, char *out, unsigned cap)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; unsigned i;
	out[0] = 0;
	for (i = 0; i < 16 && 2 * i + 3 <= cap; i++) _snprintf(out + 2 * i, 3, "%02x", g[i]);
	out[cap - 1] = 0;
	return out;
}
static const char *toy_text(const void *toy, char *out, unsigned cap)
{
	out[0] = 0;
	if (!toy) strcpy(out, "none");
	else if (g_env.describe) g_env.describe(toy, out, cap);
	else _snprintf(out, cap - 1, "%p", toy);
	out[cap - 1] = 0;
	return out;
}
static void row(const Rec *r, const char *what, const char *why)
{
	char me[40], t[160];
	if (!g_env.note) return;
	g_env.note("lying_play,%s,what=%s,toy=[%s],why=%s,phase=%s,ms=%u,side=%s,hand=%s,infant=%d,held_out=%d,heading=%d", who(r->baby, me, sizeof(me)), what, toy_text(r->toy && on_list(r->toy) ? r->toy : NULL, t, sizeof(t)), why, PHASE[r->phase],
	           g_env.now() - r->t0, SIDE[r->side], r->leftHand ? "left" : "right", r->infant ? 1 : 0, r->from ? 1 : 0, heading_of(r->baby));
}
static void say(bool *once, const Rec *r, const char *text)
{
	char me[40], t[160];
	if (*once || !g_env.log) return;
	*once = true;
	g_env.log("lying play: %s %s, on her %s, %s [%s] (said once a run; counted after)", r->infant ? "the infant" : "baby", who(r->baby, me, sizeof(me)), SIDE[r->side], text, toy_text(r->toy, t, sizeof(t)));
}

static Rec *rec_of(void *baby, bool make)
{
	unsigned i, old = 0;
	for (i = 0; i < RECS; i++) if (g_rec[i].baby == baby) { g_rec[i].used = ++g_clock; return &g_rec[i]; }
	if (!make) return NULL;
	for (i = 0; i < RECS; i++) {
		if (!g_rec[i].baby) { old = i; break; }
		if (g_rec[i].used < g_rec[old].used) old = i;
	}
	memset(&g_rec[old], 0, sizeof(Rec));
	g_rec[old].baby = baby; g_rec[old].used = ++g_clock;
	return &g_rec[old];
}
static bool busy(const Rec *r)  { return r->phase != P_NONE && g_env.now() - r->lastRun <= STALE_MS; }
static bool fresh(const Rec *r) { return r->phase != P_NONE && g_env.now() - r->lastRun <= FRESH_MS; }

static int may(bool infant, void *s, bool fromHand)
{
	int kind; unsigned i;
	if (!is_real(s) || g_env.never(s)) return NO;
	if (!fromHand) return g_env.isSmall(s) ? TAKE : NO;
	kind = adj(s, g_env.adjKind);
	if (kind <= 0 || adj(s, g_env.adjEdible) > 0) return NO;
	for (i = 0; i < g_env.nHandBad; i++) if (kind == g_env.handBad[i]) return NO;
	if (infant) return g_env.isSmall(s) ? TAKE : TOUCH;
	return adj(s, g_env.adjSize) == 100 ? NO : TAKE;
}

static int gap_to(const int p[2], const int *r)
{
	double dx = p[0] < r[0] ? r[0] - p[0] : p[0] > r[2] ? p[0] - r[2] : 0, dy = p[1] < r[1] ? r[1] - p[1] : p[1] > r[3] ? p[1] - r[3] : 0;
	return (int)(sqrt(dx * dx + dy * dy) + 0.5);
}
static bool seen(int heading, bool left)
{
	const double half = 3.14159265358979 / 128.0, most = sin(SEEN_AT * half), s = sin(norm(heading) * half);
	return left ? s >= -most : s <= most;
}
static int out_at(const LiePlayGrip &g) { return some(g.out[1]) ? g.out[1][1] : g.out[0][1]; }

struct Hands { int n, grip[LIEPLAY_GRIPS * HEADINGS], heading[LIEPLAY_GRIPS * HEADINGS], turn[LIEPLAY_GRIPS * HEADINGS], at[LIEPLAY_GRIPS * HEADINGS][2]; };
static void hands_round(void *b, int side, bool fromHand, Hands *h)
{
	const LiePlaySide &s = g_env.sides[side]; unsigned g; int k, half = HEADINGS / 2, now = heading_of(b);
	h->n = 0;
	for (g = 0; g < s.nGrips; g++) {
		if (!(fromHand ? s.grip[g].hand : s.grip[g].floor)) continue;
		for (k = -half; k <= half; k++) {
			int turn = k * (64 / half);
			if (!seen(now + turn, s.grip[g].left)) continue;
			h->grip[h->n] = (int)g; h->heading[h->n] = norm(now + turn); h->turn[h->n] = turn < 0 ? -turn : turn;
			if (g_env.handAt(b, h->heading[h->n], out_at(s.grip[g]), g_env.palm[s.grip[g].left ? 1 : 0], h->at[h->n])) h->n++;
		}
	}
}
static int reach_cost(const Hands *h, const int *r, int most, int *grip, int *heading)
{
	int i, best = -1;
	for (i = 0; i < h->n; i++) {
		int g = gap_to(h->at[i], r), c = g + h->turn[i] / 4;
		if (g > most || (best >= 0 && c >= best)) continue;
		best = c; *grip = h->grip[i]; *heading = h->heading[i];
	}
	return best;
}
static bool loose(void *b, void *s)
{
	void *area = ((FnThis)g_env.fnInHostArea)(b, 0);
	return area && ((FnThis)g_env.fnInHostArea)(s, 0) == area && !((FnThis)g_env.fnInHostAlpo)(s, 0) && !grabber(s);
}
static bool in_your_hand(void *toy)       { return *g_env.grabCell == toy; }
static bool to_be_had(const Rec *r)       { return (r->from && in_your_hand(r->toy)) || loose(r->baby, r->toy); }

static void *pick_floor(Rec *r, int side)
{
	void *b = r->baby, **data = *(void ***)g_env.fastList, *best = NULL; int n = *(const int *)((const char *)g_env.fastList + 4), i, bestCost = 0, grip, heading; Hands h; bool have = false;
	if (!data || n <= 0 || n > 4096) return NULL;
	for (i = 0; i < n; i++) {
		void *s = data[i]; int cost;
		if (s == b || may(r->infant, s, false) == NO || !loose(b, s)) continue;
		if (!have) { hands_round(b, side, false, &h); have = true; }
		cost = reach_cost(&h, rect_of(s), g_env.reachPx, &grip, &heading);
		if (cost < 0) continue;
		if (s == r->last) cost += 1000;
		if (!best || cost < bestCost) { best = s; bestCost = cost; }
	}
	return best;
}

static void *held_out(Rec *r, int side, bool infant)
{
	void *b = r->baby, *toy = *g_env.grabCell; unsigned now = g_env.now(); Hands h; int grip, heading;
	if (!is_real(toy) || !on_list(toy) || holding(b) || may(infant, toy, true) == NO || (g_env.inView && !g_env.inView(b)) || (r->ended && now - r->lastEnd < AGAIN_MS)) { r->near_ = 0; return NULL; }
	if (!r->lastHand || now - r->lastHand >= HAND_AGAIN_MS) {
		r->lastHand = now ? now : 1;
		hands_round(b, side, true, &h);
		if (reach_cost(&h, rect_of(toy), g_env.reachPx + FAR_PX, &grip, &heading) < 0) r->near_ = 0;
		else if (!r->near_) r->near_ = now ? now : 1;
	}
	return r->near_ && now - r->near_ >= OFFER_MS ? toy : NULL;
}

static void run(Rec *r, int a, int b, int what)
{
	if (a <= 0 || r->nq >= QUEUE) return;
	r->q[r->nq][0] = a; r->q[r->nq][1] = b; r->q[r->nq][2] = what; r->nq++;
}
static void run(Rec *r, const int range[2], int what) { run(r, range[0], range[1], what); }

static void run_ends(Rec *r, int what)
{
	if (what != T_OVER || !r->passing) return;
	r->passing = false; r->leftHand = !r->leftHand; r->left = r->leftHand ? 256 : 0; g_st.passes++;
	say(&g_saidPass, r, "passes from one hand to the other");
}
static int next_frame(Rec *r)
{
	static const unsigned char WOB[8] = { 0, 0, 1, 2, 3, 2, 1, 0 };
	int a, b, dir, f, what, i;
	if (!r->nq) {
		if (r->phase == P_OUT && r->outAt) r->cur = r->outAt - WOB[r->wob++ & 7];
		return r->cur;
	}
	a = r->q[0][0]; b = r->q[0][1]; what = r->q[0][2]; dir = b < a ? -1 : 1; f = a + dir * r->pos;
	if (what == T_OVER && r->passing) {
		const int *p = g_env.sides[r->side].pass; int n = p[1] - p[0] + 1, k = f - p[0] + 1, w = k <= 0 ? 0 : k >= n ? 256 : 256 * k / n;
		r->left = r->leftHand ? 256 - w : w;
	}
	if (r->soundAt && f == r->soundAt) { r->sound = true; r->soundAt = 0; }
	if (f == b) {
		for (i = 1; i < r->nq; i++) memcpy(r->q[i - 1], r->q[i], sizeof(r->q[0]));
		r->nq--; r->pos = 0;
		run_ends(r, what);
	}
	else r->pos++;
	r->cur = f; g_st.frames++;
	return f;
}
static bool settled(Rec *r, unsigned ms)
{
	if (!r->nq) return true;
	if (ms <= RUN_MS) return false;
	while (r->nq) { r->nq--; run_ends(r, r->q[r->nq][2]); }
	r->pos = 0;
	return true;
}
static int  rest_of(const LiePlaySide &s, int h) { return h && s.enter[1][0] != s.enter[0][0] ? 2 : 1; }
static void to_hub(Rec *r)           { if (r->rest) run(r, g_env.sides[r->side].leave[r->rest - 1], T_PLAIN); r->rest = 0; }
static void into_play(Rec *r, int h) { const LiePlaySide &s = g_env.sides[r->side]; int to = rest_of(s, h); if (r->rest == to) return; to_hub(r); run(r, s.enter[h], T_PLAIN); r->rest = to; }

static void set_aim(Rec *r)
{
	if (!r->aimOn) return;
	AT(r->baby, g_env.offNoAim, unsigned char) = 0;
	((FnVoid1)g_env.fnAim)((char *)r->baby + g_env.offFudger, 0, r->aim); ((FnVoid1)g_env.fnAimRate)((char *)r->baby + g_env.offFudger, 0, g_env.aimRate);
}
static void phase(Rec *r, int p) { r->phase = p; r->t0 = r->moveAt = g_env.now(); }

static int over(Rec *r, bool good, const char *what, const char *why)
{
	bool frames = r->frames;
	if (r->phase == P_NONE) return good ? ENDED : FAILED;
	row(r, what, why);
	if (r->aimOn) { AT(r->baby, g_env.offNoAim, unsigned char) = r->aimWas; r->aimOn = false; }
	r->phase = P_NONE; r->last = r->toy; r->toy = NULL; r->ended = true; r->lastEnd = g_env.now(); r->near_ = 0;
	r->nq = r->pos = r->left = r->glide = r->outAt = r->soundAt = 0; r->rest = 0; r->frames = r->grabbed = r->passing = r->leftHand = r->sound = r->stop = r->aimed = r->keep = false;
	if (r->infant && frames && g_env.done) g_env.done(r->baby);
	return good ? ENDED : FAILED;
}
static int cut(Rec *r, const char *why) { g_st.cut++; return over(r, false, "cut", why); }

static int go_home(Rec *r, bool good, const char *what, const char *why)
{
	row(r, what, why);
	r->good = good; to_hub(r); phase(r, P_END);
	return ON;
}
static void let_go(Rec *r, const char *why)
{
	((FnVoid2)vslot(r->baby, g_env.vsDetach))(r->baby, 0, g_env.detachWhich, g_env.detachHow);
	r->grabbed = false; r->left = r->glide = 0;
	row(r, "put_down", why);
}

static void keep_first(char *ptok)
{
	int *pri;
	if (!ptok) return;
	pri = &AT(ptok - g_env.offTokPlan, g_env.offTokPriority, int);
	if (*pri < g_env.holdPriority) *pri = g_env.holdPriority;
}

static void press_used(void *b)
{
	void *cursor = *g_env.cellTheirCursor;
	AT(b, g_env.offPressUsed, unsigned char) = 1; g_st.presses++;
	if (cursor) ((FnNeutral)g_env.fnCursorNeutral)(cursor, 0, g_env.cursorNeutral);
}

static bool grab(Rec *r)
{
	const int *t = rect_of(r->toy); void *b = r->baby; bool yours = in_your_hand(r->toy);
	r->fromAt[0] = (t[0] + t[2]) / 2; r->fromAt[1] = (t[1] + t[3]) / 2;
	((FnAttach)vslot(b, g_env.vsAttach))(b, 0, r->toy, ((FnInt1)vslot(b, g_env.vsMapFromUBall))(b, 0, g_env.ubHold), 1, 0, -1, NULL, 1, 0);
	if (grabber(r->toy) != b) return false;
	if (yours) press_used(b);
	r->grabbed = true; r->sound = true; r->glide = GLIDE_TICKS; r->left = r->leftHand ? 256 : 0; g_st.grabs++;
	if (r->infant && g_env.happy) g_env.happy(b, r->toy);
	row(r, "took", r->from ? "out of your hand" : "from the floor");
	say(&g_saidGrab[r->from ? 1 : 0], r, r->from ? "takes out of your hand" : "takes from the floor");
	return true;
}

static void begin_play(Rec *r)
{
	int spread = (int)(g_env.playMs / 3);
	phase(r, P_PLAY); r->moves = 0; r->lastMove = T_PLAIN;
	r->holdEnd = g_env.now() + g_env.playMs + (unsigned)roll(0, 2 * spread) - (unsigned)spread;
}
static void shake(Rec *r, int h)
{
	const LiePlaySide &s = g_env.sides[r->side]; int k;
	if (some(s.still[h])) {
		run(r, s.swing[h][0], s.still[h][1], T_SHAKE);
		for (k = roll(2, 4); k > 0; k--) { run(r, s.still[h][1] - 1, s.still[h][0], T_SHAKE); run(r, s.still[h][0] + 1, s.still[h][1], T_SHAKE); }
		run(r, s.still[h][1] + 1, s.swing[h][1], T_SHAKE);
		r->soundAt = s.still[h][1]; r->lastMove = T_SHAKE; g_st.shakes++;
		return;
	}
	run(r, s.shake, T_SHAKE); r->soundAt = (s.shake[0] + s.shake[1]) / 2; r->lastMove = T_SHAKE; g_st.shakes++;
}
static void give_over(Rec *r) { into_play(r, 0); r->passing = true; run(r, g_env.sides[r->side].over, T_OVER); r->lastMove = T_OVER; }

static void choose(Rec *r, unsigned now)
{
	const LiePlaySide &s = g_env.sides[r->side]; int h = r->leftHand ? 1 : 0, n, at, k; bool other = some(s.over) && seen(heading_of(r->baby), !h);
	r->moveAt = now;
	if (other && !seen(heading_of(r->baby), h != 0)) { g_st.overs++; give_over(r); return; }
	if ((int)(now - r->holdEnd) >= 0) {
		if (!r->infant && roll(0, 99) < g_env.keepPct) {
			to_hub(r); phase(r, P_KEEP); r->keep = true;
			r->holdEnd = now + (roll(0, 1) ? (unsigned)roll(KEEP_LO, KEEP_HI) : 0u);
			row(r, "keep", r->holdEnd != now ? "she lies there with it a while yet" : "she goes with it");
			return;
		}
		if (!s.layAt[h]) { give_over(r); return; }
		if (s.layHub[h]) to_hub(r); else into_play(r, h);
		phase(r, P_LAY);
		if (s.layAt[h] > 0) run(r, s.layRun[h][0], s.layAt[h], T_PLAIN);
		return;
	}
	into_play(r, h);
	n = roll(0, 99);
	if (r->moves++ == 0 || (!s.mouthAt[h] && n < 40)) { shake(r, h); return; }
	if (s.mouthAt[h] && r->lastMove != T_MOUTH && n < 40) {
		at = s.mouthAt[h]; k = roll(1, 3);
		run(r, s.mouth[h][0], at, T_MOUTH);
		while (k-- > 0) { run(r, at - 1, at - NIBBLE, T_MOUTH); run(r, at - NIBBLE + 1, at, T_MOUTH); }
		run(r, at + 1, s.mouth[h][1], T_MOUTH);
		r->lastMove = T_MOUTH; g_st.mouths++; say(&g_saidMouth, r, "puts in her mouth");
		return;
	}
	if (some(s.look[h]) && r->lastMove != T_LOOK && n < 60) { run(r, s.look[h], T_LOOK); r->lastMove = T_LOOK; g_st.looks++; return; }
	if (some(s.lift[h]) && r->lastMove != T_LIFT && n < 80) {
		to_hub(r); run(r, s.lift[h], T_LIFT); into_play(r, h);
		r->soundAt = (s.lift[h][0] + s.lift[h][1]) / 2; r->lastMove = T_LIFT; g_st.lifts++;
		return;
	}
	if (some(s.swing[h]) && r->lastMove != T_SWING && r->lastMove != T_OVER && n < 75) {
		if (other && roll(0, 99) < 60) give_over(r);
		else { run(r, s.swing[h], T_SWING); r->lastMove = T_SWING; }
		return;
	}
	shake(r, h);
}

static void hurry(Rec *r)
{
	const LiePlaySide &s = g_env.sides[r->side]; int h = r->leftHand ? 1 : 0;
	if (r->phase != P_PLAY || r->nq < 2 || r->q[0][2] != T_MOUTH) return;
	r->nq = r->pos = 0;
	if (r->cur < s.mouthAt[h]) run(r, r->cur + 1, s.mouthAt[h], T_MOUTH);
	run(r, s.mouthAt[h] + 1, s.mouth[h][1], T_MOUTH);
}

static void begin(Rec *r, void *toy, int side, bool infant, bool fromHand, int what, unsigned now)
{
	r->toy = toy; r->side = side; r->infant = infant; r->from = fromHand; r->what = what;
	r->grip = -1; r->aimed = r->grabbed = r->stop = r->good = r->frames = r->passing = r->leftHand = r->sound = r->keep = r->kept = false; r->rest = 0; r->with = NULL;
	r->nq = r->pos = r->cur = r->left = r->glide = r->outAt = r->soundAt = 0; r->point = r->roll = 0; r->wob = 0; r->near_ = 0; r->lastRun = now;
	r->grabbed = grabber(toy) == r->baby;
	phase(r, P_WAIT); g_st.plays[infant ? 0 : 1]++;
	row(r, "start", r->grabbed ? "it is in her hand" : fromHand ? "you hold it out to her" : "it is within her reach");
}

static int machine(Rec *r, unsigned now, int at, char *ptok)
{
	const LiePlaySide &s = g_env.sides[r->side]; const LiePlayGrip *g = r->grip >= 0 ? &s.grip[r->grip] : NULL; void *b = r->baby; unsigned ms = now - r->t0; Hands h; int hand[2] = { 0, 0 }, gap, bat = 0, back, k; bool keeps;
	r->lastRun = now;
	if (r->infant && g_env.side(b) != r->side) return cut(r, "she does not lie there any more");
	if (!on_list(r->toy)) { g_st.gone++; r->grabbed = false; return over(r, false, "ended", "the toy is gone"); }
	if (r->grabbed && (grabber(r->toy) != b || holding(b) != r->toy)) { g_st.gone++; return over(r, false, "ended", "it is not in her hand any more"); }
	set_aim(r);
	if (r->glide > 0) r->glide--;
	if (r->sound) { r->sound = false; if (r->grabbed) { g_st.sounds++; ((FnVoid2)vslot(r->toy, g_env.vsSound))(r->toy, 0, g_env.soundUsed, -1); } }
	switch (r->phase) {
	case P_WAIT:
		if (r->stop) return over(r, true, "stopped", "she is to be turned over");
		if (r->infant) at = g_env.wait(b);
		if (at != 1 && at != 2) {
			if (at == 0 || ms > WAIT_MS) return over(r, false, "ended", "she does something else");
			return ON;
		}
		r->frames = true; r->cur = at == 2 ? s.up[0] : s.calm[0];
		if (at == 2) run(r, s.up, T_PLAIN);
		phase(r, P_TURN);
		return ON;
	case P_TURN:
		if (!settled(r, now - r->moveAt)) return ON;
		if (r->stop) return go_home(r, true, "stopped", "she is to be turned over");
		if (r->grabbed) { keep_first(ptok); phase(r, P_IN); return ON; }
		if (holding(b) || !to_be_had(r)) { g_st.gone++; return go_home(r, false, "ended", "somebody has it, or her hands are full"); }
		if (!r->aimed) {
			hands_round(b, r->side, r->from, &h);
			if (reach_cost(&h, rect_of(r->toy), g_env.reachPx + (r->from ? FAR_PX : 0), &r->grip, &r->aim) < 0) { r->grip = -1; g_st.missed++; return go_home(r, false, "ended", "out of her reach"); }
			r->aimed = r->aimOn = true; r->aimWas = AT(b, g_env.offNoAim, unsigned char); g = &s.grip[r->grip]; r->leftHand = g->left; set_aim(r);
			if (apart(heading_of(b), r->aim) > TURN_NEAR) g_st.turns++;
		}
		if (apart(heading_of(b), r->aim) > TURN_NEAR && ms <= TURN_MS) { run(r, s.calm[0] + 1, s.calm[0] + 3, T_PLAIN); run(r, s.calm[0] + 2, s.calm[0], T_PLAIN); r->moveAt = now; return ON; }
		run(r, g->out[0], T_PLAIN); run(r, g->out[1], T_PLAIN);
		r->outAt = out_at(*g); r->wob = 0;
		phase(r, P_OUT); g_st.reaches++;
		row(r, "reach", r->from ? "you hold it" : "it lies there");
		say(&g_saidReach[r->infant ? 0 : 1][r->from ? 1 : 0], r, r->from ? "reaches for what you hold out to her" : "reaches for a toy on the floor");
		return ON;
	case P_OUT:
		if (!settled(r, ms)) return ON;
		gap = !holding(b) && to_be_had(r) && g_env.handAt(b, heading_of(b), r->outAt, g_env.palm[g->left ? 1 : 0], hand) ? gap_to(hand, rect_of(r->toy)) : -1;
		if (gap >= 0 && gap <= g_env.reachPx + SLACK_PX) {
			keeps = r->what == TAKE && (r->infant ? g_env.holds(b) : !(g_env.fumbles && g_env.fumbles(b)));
			if (keeps && grab(r)) keep_first(ptok);
			else if (keeps) { g_st.missed++; row(r, "missed", "she could not take hold of it"); }
			else {
				g_st.touches++; r->good = true;
				if (r->infant && g_env.happy) g_env.happy(b, r->toy);
				if (r->infant && r->what != TAKE && g_env.touched) g_env.touched(b);
				row(r, "touched", r->what == TAKE ? "her hand does not hold it" : "it is too big for her");
				say(&g_saidTouch, r, "reaches for, touches and does not hold on to");
				if (r->infant) bat = roll(BAT_MIN, BAT_MAX);
			}
		}
		else if (gap >= 0 && r->from && !r->stop && ms <= OUT_MS + RUN_MS / 4) return ON;
		else {
			char text[80];
			_snprintf(text, sizeof(text), "it stayed out of her reach (%d px from her hand; %d is near enough)", gap, g_env.reachPx + SLACK_PX); text[sizeof(text) - 1] = 0;
			g_st.missed++; row(r, "missed", gap < 0 ? "it is not there any more" : text);
			say(&g_saidMissed, r, "reaches, and does not get to");
		}
		if (r->cur < r->outAt) run(r, r->cur + 1, r->outAt, T_PLAIN);
		back = r->outAt - (some(g->out[1]) ? g->out[1][0] : g->out[0][0]); if (back > BAT_BACK) back = BAT_BACK;
		if (bat && back >= 2) {
			for (k = 0; k < bat; k++) { run(r, r->outAt - 1, r->outAt - back, T_PLAIN); run(r, r->outAt - back + 1, r->outAt, T_PLAIN); }
			g_st.bats++; g_st.taps += (unsigned)bat;
			row(r, "batted", bat == 2 ? "two taps" : "three taps");
			say(&g_saidBat, r, "bats at (her hand taps it two or three times), and does not hold on to");
		}
		run(r, g->in[0], T_PLAIN); run(r, g->in[1], T_PLAIN); r->outAt = 0; r->rest = g->rest ? rest_of(s, g->left ? 1 : 0) : 0;
		phase(r, P_IN);
		return ON;
	case P_IN:
		if (!settled(r, ms)) return ON;
		if (!r->grabbed) return go_home(r, r->good, "back", r->good ? "she touched it" : "without it");
		begin_play(r);
		return ON;
	case P_PLAY:
		if (r->stop) { if (!settled(r, now - r->moveAt)) return ON; let_go(r, "she is to be turned over"); return go_home(r, true, "stopped", "she is to be turned over"); }
		if (settled(r, now - r->moveAt)) choose(r, now);
		return ON;
	case P_LAY:
		if (!settled(r, ms)) return ON;
		{
			int k = r->leftHand ? 1 : 0, layAt = s.layAt[k];
			let_go(r, "her time was up");
			if (layAt > 0) run(r, layAt + 1, s.layRun[k][1], T_PLAIN);
		}
		g_st.done++; say(&g_saidDone, r, "has played with, and put down again,");
		return go_home(r, true, "back", "she put it down");
	case P_KEEP:
		if (r->stop) { if (!settled(r, now - r->moveAt)) return ON; r->keep = false; let_go(r, "she is to be turned over"); return go_home(r, true, "stopped", "she is to be turned over"); }
		if (!settled(r, now - r->moveAt)) return ON;
		r->moveAt = now;
		if ((int)(now - r->holdEnd) < 0) { to_hub(r); run(r, s.calm[0] + 1, s.calm[1], T_PLAIN); return ON; }
		if (r->leftHand) { give_over(r); return ON; }
		return go_home(r, true, "back", "it is in her right hand: she goes with it");
	case P_END:
		if (!settled(r, ms)) return ON;
		if (r->infant) return over(r, r->good, "done", "she lies as before");
		run(r, s.down, T_PLAIN); phase(r, P_DOWN);
		return ON;
	default:
		if (!settled(r, ms)) return ON;
		if (r->keep) {
			void *toy = r->toy; int k;
			g_st.keeps++; say(&g_saidKept, r, "has played with, and keeps in her hand as she goes (lie_down_keep_toy),");
			k = over(r, r->good, "done", "she lies as before, with the toy in her hand"); r->kept = true; r->with = toy; r->withAt = now;
			return k;
		}
		return over(r, r->good, "done", "she lies as before");
	}
}

static void let_all_go(void)
{
	unsigned i;
	for (i = 0; i < RECS; i++) {
		__try { if (g_rec[i].baby && g_rec[i].aimOn && on_list(g_rec[i].baby)) AT(g_rec[i].baby, g_env.offNoAim, unsigned char) = g_rec[i].aimWas; }
		__except (EXCEPTION_EXECUTE_HANDLER) { }
	}
	memset(g_rec, 0, sizeof(g_rec));
}
static void fault(const char *where, unsigned code, void *baby)
{
	Rec *r = rec_of(baby, false);
	g_st.faults++;
	if (r) {
		__try { if (r->aimOn) AT(r->baby, g_env.offNoAim, unsigned char) = r->aimWas; }
		__except (EXCEPTION_EXECUTE_HANDLER) { }
		memset(r, 0, sizeof(*r));
	}
	if (g_env.log) g_env.log("lying play: exception 0x%08X in %s (%u so far): the play ends", code, where, g_st.faults);
	if (g_st.faults >= MAX_FAULTS && g_on) { g_on = false; let_all_go(); if (g_env.log) g_env.log("lying play: OFF for the rest of this session (three faults): a lying baby reaches for nothing"); }
}

static void plan_step(void *b, char *ptok)
{
	Rec *r = rec_of(b, true); void *toy = AT(ptok, g_env.offPlanSprite, void *); unsigned now = g_env.now(); int side, what, k; bool fromHand;
	bool was = r->infant && r->toy == toy && busy(r);
	if (AT(ptok, g_env.offPlanState, int) == 0) { AT(ptok, g_env.offPlanState, int) = 1; was = false; }
	if (!was) {
		if (r->phase != P_NONE) cut(r, "something else came in between");
		side = g_env.side(b); fromHand = is_real(toy) && in_your_hand(toy);
		what = !is_real(toy) || !on_list(toy) || side < 0 ? NO : grabber(toy) == b ? TAKE : may(true, toy, fromHand);
		if (what == NO) { g_st.gone++; gm_call(b, g_env.gmSlotPlanFail); return; }
		begin(r, toy, side, true, fromHand, what, now);
	}
	if (!was || (AT(ptok, g_env.offPlanStep, int) & 3) != 1) {
		((FnPlay)vslot(b, g_env.vsPlayScript))(b, 0, g_env.scriptUnder, *g_env.emptyCell, *g_env.emptyCell);
		AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = 0;
	}
	k = machine(r, now, 3, ptok);
	if (k != ON) gm_call(b, k == ENDED ? g_env.gmSlotPlanSuccess : g_env.gmSlotPlanFail);
}
static void __fastcall plan_exec(void *, void *, void *chr, void *ptok)
{
	unsigned code = 0;
	if (!chr || !ptok) return;
	__try {
		if (!g_on) gm_call(chr, g_env.gmSlotPlanFail);
		else plan_step(chr, (char *)ptok);
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("her plan", code, chr); __try { gm_call(chr, g_env.gmSlotPlanFail); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
}
static void __fastcall goal_exec(void *, void *, void *, void *tok)
{
	__try {
		int st;
		if (!tok) return;
		st = AT(tok, g_env.offTokStatus, int);
		if (st == 0) AT(tok, g_env.offTokPlanId, int) = g_plan;
		else if (st == 3 || st == 4) AT(tok, g_env.offTokStatus, int) = g_env.statusDelete;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}

static bool at_ease(void *b) { return !AT(b, g_env.offHeldByHand, unsigned char) && AT(b, g_env.offCryStage, int) == -1 && !asleep(b); }

static int offer(void *b, int *out38, void *linkA)
{
	Rec *r; unsigned now = g_env.now(); void *toy; int side = g_env.side(b);
	if (side < 0) return 0;
	r = rec_of(b, true); g_st.searches++;
	if (busy(r) || !at_ease(b) || (r->lastLook && now - r->lastLook < LOOK_AGAIN_MS)) return 0;
	r->lastLook = now ? now : 1; r->infant = true;
	toy = holding(b);
	if (toy) { if (!g_env.isSmall(toy) || grabber(toy) != b || (r->ended && now - r->lastEnd < AGAIN_MS)) return 0; }
	else { if ((r->ended && now - r->lastEnd < g_env.gapMs) || (g_env.reaches && !g_env.reaches(b))) return 0; toy = pick_floor(r, side); if (!toy) return 0; }
	if (!g_env.linkAssign(linkA, toy)) return 0;
	*out38 = g_env.priority; g_st.offers++;
	return g_env.weight;
}
static int __fastcall goal_filter(void *, void *, void *owner, int ctx, int, int *out38, void *linkA, void *, int *, int *, int *)
{
	unsigned code = 0; int ret = 0;
	if (!g_on || g_goal < 0 || !owner || !out38 || !linkA || ctx < 0 || ctx > 31 || !((g_env.searchCtxMask >> (unsigned)ctx) & 1u)) return 0;
	__try { ret = offer(owner, out38, linkA); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the goal search", code, owner); ret = 0; }
	return ret;
}
void *lieplay_goal_exec(void)   { return (void *)goal_exec; }
void *lieplay_plan_exec(void)   { return (void *)plan_exec; }
void *lieplay_goal_filter(void) { return (void *)goal_filter; }
int   lieplay_goal(void)        { return g_on ? g_goal : -1; }

static bool has_goal(void *baby)
{
	char *gm = AT(baby, g_env.offGoalManager, char *), *q; int c, i;
	if (!gm) return false;
	q = AT(gm, g_env.offGoals, char *); c = AT(gm, g_env.offGoalCount, int);
	if (!q || c < 1) return false;
	if (c > CAP_MAX) c = CAP_MAX;
	for (i = 0; i < c; i++, q += g_env.tokSize) if (AT(q, g_env.offTokGoal, int) == g_goal) return true;
	return false;
}
static bool add_goal(void *baby, void *toy)
{
	__declspec(align(8)) unsigned char buf[TOKBUF]; void *gm = AT(baby, g_env.offGoalManager, void *), *none = *g_env.emptyCell;
	if (!gm) return false;
	((FnVoid0)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = g_goal; AT(buf, g_env.offTokPriority, int) = g_env.holdPriority;
		AT(buf, g_env.offTokA, int) = -1; AT(buf, g_env.offTokB, int) = -1; AT(buf, g_env.offTokC, int) = -1;
		if (g_env.linkAssign((char *)buf + g_env.offTokLink1, toy) && g_env.linkAssign((char *)buf + g_env.offTokLink2, none)) ((FnAdd)g_env.fnAddGoal)(gm, 0, buf);
	}
	__finally { ((FnVoid0)g_env.fnTokenDtor)(buf, 0); }
	return has_goal(baby);
}

static bool older(void *b, int side, int at)
{
	Rec *r = rec_of(b, true); unsigned now = g_env.now(); void *toy; bool fromHand = false;
	if (r->phase != P_NONE && !r->infant && busy(r)) {
		if (r->side == side) return machine(r, now, at, NULL) == ON;
		cut(r, "she was turned over"); return false;
	}
	if (r->phase != P_NONE) cut(r, "something else came in between");
	if (!r->lastRun || now - r->lastRun > STALE_MS || r->side != side) r->since = now;
	r->lastRun = now; r->infant = false; r->side = side;
	if (!at_ease(b)) return false;
	toy = held_out(r, side, false);
	if (at <= 0) return false;
	if (toy) fromHand = true;
	else {
		if (*g_env.grabCell && r->near_) return false;
		if (now - r->since < SETTLE_MS || (r->lastLook && now - r->lastLook < LOOK_AGAIN_MS)) return false;
		r->lastLook = now ? now : 1;
		toy = holding(b);
		if (toy) { if (!g_env.isSmall(toy) || grabber(toy) != b || (r->ended && now - r->lastEnd < (toy == r->with ? g_env.gapMs : AGAIN_MS))) return false; }
		else { if (r->ended && now - r->lastEnd < g_env.gapMs) return false; toy = pick_floor(r, side); if (!toy) return false; }
	}
	begin(r, toy, side, false, fromHand, TAKE, now);
	return machine(r, now, at, NULL) == ON;
}
bool lieplay_older(void *baby, int side, int at)
{
	unsigned code = 0; bool yes = false;
	if (!g_on || !g_env.older || !baby || side < 0 || side > 1) return false;
	__try { yes = older(baby, side, at); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("an older baby's play", code, baby); yes = false; }
	return yes;
}

bool lieplay_kept(void *baby)
{
	Rec *r; bool yes;
	if (!g_on || !baby || !(r = rec_of(baby, false))) return false;
	yes = r->kept && r->phase == P_NONE; r->kept = false;
	return yes;
}

bool lieplay_playing(void *baby)
{
	Rec *r;
	if (!g_on || !baby) return false;
	r = rec_of(baby, false);
	return r && fresh(r);
}
void lieplay_stop(void *baby)
{
	Rec *r;
	if (!g_on || !baby) return;
	r = rec_of(baby, false);
	if (r && fresh(r) && !r->stop && r->phase < P_END) { r->stop = true; g_st.stopped++; hurry(r); }
}
int lieplay_frame(void *baby, int frame)
{
	unsigned code = 0; int f = frame; Rec *r;
	if (!g_on || !baby) return frame;
	__try { r = rec_of(baby, false); if (r && r->frames && fresh(r)) { f = next_frame(r); if (f <= 0) f = frame; } }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("her frames", code, baby); f = frame; }
	return f;
}
bool lieplay_blend(void *baby, void *held, InfantPlayBlend *out)
{
	Rec *r;
	if (!g_on || !baby || !held || !out) return false;
	r = rec_of(baby, false);
	if (!r || r->toy != held || !r->frames || !r->grabbed || !fresh(r)) return false;
	out->left = r->left; out->glide = 256 * r->glide / (GLIDE_TICKS + 1); out->from[0] = r->fromAt[0]; out->from[1] = r->fromAt[1];
	g_st.blends++;
	return true;
}

#define OVER_AT 72
void *lieplay_over(void *b)
{
	Rec *r; int h;
	if (!g_on || !b) return NULL;
	r = rec_of(b, false);
	if (!r || !r->toy || r->side != 1 || !r->frames || !r->grabbed || !fresh(r)) return NULL;
	h = norm(heading_of(b));
	return h <= OVER_AT && h >= -OVER_AT ? r->toy : NULL;
}

#define POINT_ROLL 80
#define POINT_TURN 8
#define POINT_STEP 10
bool lieplay_point(void *b, void *held, int *roll)
{
	Rec *r; int h, d, was;
	if (!g_on || !b || !held || !roll) return false;
	r = rec_of(b, false);
	if (!r || r->toy != held || r->side != 1 || !r->frames || !r->grabbed || !fresh(r)) return false;
	h = norm(heading_of(b)); was = r->point;
	if (h < -POINT_TURN) r->point = -1;
	else if (h > POINT_TURN) r->point = 1;
	else if (!r->point) r->point = r->leftHand ? -1 : 1;
	if (!was) r->roll = r->point * POINT_ROLL;
	d = norm(r->point * POINT_ROLL - r->roll);
	r->roll = norm(r->roll + (d > POINT_STEP ? POINT_STEP : d < -POINT_STEP ? -POINT_STEP : d));
	*roll = r->roll;
	return true;
}

static void with_toy(Rec *r)
{
	void *b = r->baby; char me[40], t[160];
	if (!on_list(r->with) || holding(b) != r->with || grabber(r->with) != b) { r->with = NULL; return; }
	if (r->phase != P_NONE || g_env.now() - r->withAt < KEEP_MAX_MS) return;
	((FnVoid2)vslot(b, g_env.vsDetach))(b, 0, g_env.detachWhich, g_env.detachHow); g_st.keptLong++;
	if (g_env.note) g_env.note("lying_play,%s,what=let_go,toy=[%s],why=she went off with it and has held it for %u s", who(b, me, sizeof(me)), toy_text(r->with, t, sizeof(t)), KEEP_MAX_MS / 1000u);
	if (!g_saidKeptLong && g_env.log) { g_saidKeptLong = true; g_env.log("lying play: baby %s still held the toy she went off with after %u s: she lets go of it [%s] (said once a run; counted after)", who(b, me, sizeof(me)), KEEP_MAX_MS / 1000u, toy_text(r->with, t, sizeof(t))); }
	r->with = NULL;
}
static void tick(void *b)
{
	Rec *r = rec_of(b, false); void *toy; int side; char me[40];
	if (r && r->phase != P_NONE && !busy(r)) cut(r, "she does something else now");
	if (r && r->with) with_toy(r);
	if (!g_env.infants || g_goal < 0 || !is_real(*g_env.grabCell)) { if (r) r->near_ = 0; return; }
	side = g_env.side(b);
	if (side < 0) return;
	r = rec_of(b, true);
	if (r->phase != P_NONE || !at_ease(b)) { r->near_ = 0; return; }
	toy = held_out(r, side, true);
	if (!toy) return;
	r->near_ = 0;
	if (has_goal(b)) return;
	r->ended = true; r->lastEnd = g_env.now();
	if (add_goal(b, toy)) { g_st.heldOut++; return; }
	g_st.notAdded++;
	if (!g_saidNoGoal) { g_saidNoGoal = true; if (g_env.log) g_env.log("lying play: the game did not take the goal for the infant %s: she does not reach for what you hold this time (said once a run; counted after)", who(b, me, sizeof(me))); }
}
void lieplay_tick(void *baby)
{
	unsigned code = 0; char why[300] = "";
	if (!g_on || !baby) return;
	if (!g_idsTried) {
		g_idsTried = true;
		if (g_env.infants && (g_env.resolveIds(&g_goal, &g_plan, why, sizeof(why)) != 0 || g_goal < 0 || g_plan < 0)) {
			g_goal = g_plan = -1;
			if (g_env.log) g_env.log("lying play: not for infants this session: %s", why[0] ? why : "its goal could not be registered");
		}
	}
	__try { tick(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the tick", code, baby); }
}

static bool ok_run(const int r[2])  { return r[0] > 0 && r[1] > r[0]; }
static bool way(const int r[2])     { return r[0] > 0 && r[1] > 0 && r[1] != r[0]; }
static bool no_run(const int r[2])  { return r[0] == 0 && r[1] == 0; }
static bool inside(int f, const int r[2]) { return f >= r[0] && f <= r[1]; }

static bool side_ok(const LiePlaySide &s, int which, char *why, unsigned cap)
{
	unsigned i; int h;
	if (!s.nGrips || s.nGrips > LIEPLAY_GRIPS) return refuse(why, cap, "her %s has %u ways of reaching", SIDE[which], s.nGrips);
	for (i = 0; i < s.nGrips; i++) {
		const LiePlayGrip &g = s.grip[i];
		if (!ok_run(g.out[0]) || (!no_run(g.out[1]) && !ok_run(g.out[1])) || (!no_run(g.in[0]) && !ok_run(g.in[0])) || (!no_run(g.in[1]) && (!ok_run(g.in[1]) || no_run(g.in[0]))) || out_at(g) - (some(g.out[1]) ? g.out[1][0] : g.out[0][0]) < 3 || (!g.floor && !g.hand))
			return refuse(why, cap, "her %s's way of reaching %u: its frames", SIDE[which], i);
	}
	if (!ok_run(s.calm) || s.calm[1] - s.calm[0] < 3 || !way(s.up) || !way(s.down) || !ok_run(s.shake)) return refuse(why, cap, "her %s's idle, her ways up or down, or the shake", SIDE[which]);
	if (!no_run(s.over) && (!ok_run(s.over) || !inside(s.pass[0], s.over) || !inside(s.pass[1], s.over) || s.pass[1] < s.pass[0])) return refuse(why, cap, "her %s's pass from hand to hand", SIDE[which]);
	for (h = 0; h < 2; h++) {
		if (!ok_run(s.enter[h]) || !ok_run(s.leave[h]) || (s.enter[1][0] == s.enter[0][0] && s.leave[1][0] != s.leave[0][0])) return refuse(why, cap, "her %s's ways in and out of her %s hand's play", SIDE[which], h ? "left" : "right");
		if ((!no_run(s.look[h]) && !ok_run(s.look[h])) || (!no_run(s.swing[h]) && !ok_run(s.swing[h]))) return refuse(why, cap, "her %s's look or swing", SIDE[which]);
		if (!no_run(s.still[h]) && (no_run(s.swing[h]) || s.still[h][1] - s.still[h][0] < 2 || s.still[h][0] <= s.swing[h][0] || s.still[h][1] >= s.swing[h][1])) return refuse(why, cap, "her %s's shake is not inside the swing", SIDE[which]);
		if (s.mouthAt[h] && (!ok_run(s.mouth[h]) || !inside(s.mouthAt[h] - NIBBLE, s.mouth[h]) || s.mouthAt[h] >= s.mouth[h][1])) return refuse(why, cap, "her %s's way to her mouth", SIDE[which]);
		if (!no_run(s.lift[h]) && !ok_run(s.lift[h])) return refuse(why, cap, "her %s's lift", SIDE[which]);
		if (s.layAt[h] < -1 || (s.layAt[h] == 0 && no_run(s.over)) || (s.layAt[h] > 0 && (!ok_run(s.layRun[h]) || !inside(s.layAt[h], s.layRun[h]) || s.layAt[h] >= s.layRun[h][1]))) return refuse(why, cap, "her %s's putting it down with her %s hand", SIDE[which], h ? "left" : "right");
	}
	if (s.layAt[0] == 0 && s.layAt[1] == 0) return refuse(why, cap, "on her %s no hand puts a toy down", SIDE[which]);
	return true;
}

bool lieplay_install(const LiePlayEnv &env, char *why, unsigned cap)
{
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.infants && !env.older) return refuse(why, cap, "it is for nobody");
	if (env.infants && (!env.side || !env.wait || !env.done || !env.holds || !env.resolveIds || !env.vsPlayScript || env.scriptUnder <= 0)) return refuse(why, cap, "what an infant is asked was not given");
	if (!env.isSmall || !env.never || (env.nHandBad && !env.handBad) || env.adjSize < 0 || !env.emptyCell || !env.cursorCell || !env.grabCell || !env.fastList || !env.fnInHostArea || !env.fnInHostAlpo || !env.handAt || !env.now || !env.rand2 || !env.linkAssign)
		return refuse(why, cap, "a question, a list or a function was not given");
	if (!env.offHeldByHand || !env.offCryStage || !env.offHeld || !env.offGuid || !env.offHeading || !env.vsAsleep || !env.vsMapFromUBall || !env.vsAttach || !env.vsDetach || !env.vsGetRect || !env.vsGetGrabbing || !env.vsGetAdj || !env.vsSound)
		return refuse(why, cap, "a field or a slot was not given");
	if (!env.fnAim || !env.fnAimRate || !env.offFudger || !env.offNoAim || env.aimRate <= 0) return refuse(why, cap, "the turning was not given");
	if (!env.offPressUsed || !env.cellTheirCursor || !env.fnCursorNeutral) return refuse(why, cap, "what uses a press up was not given");
	if (env.palm[0] <= 0 || env.palm[1] <= 0 || env.palm[0] == env.palm[1]) return refuse(why, cap, "her palms (%d, %d)", env.palm[0], env.palm[1]);
	if (!env.offGoalManager || (env.infants && (!env.offGoals || !env.offGoalCount || env.tokSize < 4 || env.tokSize > TOKBUF || !env.offTokGoal || !env.offTokPriority || !env.offTokStatus || !env.offTokPlan || !env.offTokPlanId || !env.offTokLink1 || !env.offTokLink2
	    || !env.offTokA || !env.offTokB || !env.offTokC || !env.fnTokenCtor || !env.fnTokenDtor || !env.fnAddGoal || !env.offPlanState || !env.offPlanStep || !env.offPlanSprite || !env.gmSlotPlanSuccess || !env.gmSlotPlanFail)))
		return refuse(why, cap, "the goal token, the plan token or the goal manager was not given (a token of %u bytes; room for %u)", env.tokSize, (unsigned)TOKBUF);
	if (env.infants && (!env.searchCtxMask || env.weight <= 0 || env.priority <= 0 || env.holdPriority < env.priority || env.holdPriority > 99)) return refuse(why, cap, "the goal search's mask, the weight (%d) or the priorities (%d, %d)", env.weight, env.priority, env.holdPriority);
	if (env.reachPx < 1 || env.reachPx > 200 || env.playMs < 3000 || env.playMs > 600000 || env.gapMs > 3600000 || env.keepPct < 0 || env.keepPct > 100) return refuse(why, cap, "her reach (%d px), how long she plays (%u ms), the pause after it (%u ms) or how often she keeps the toy (%d in 100) is out of range", env.reachPx, env.playMs, env.gapMs, env.keepPct);
	if (!env.sides || !side_ok(env.sides[0], 0, why, cap) || !side_ok(env.sides[1], 1, why, cap)) return env.sides ? false : refuse(why, cap, "her frames were not given");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0; g_goal = g_plan = -1; g_idsTried = false;
	memset(g_saidReach, 0, sizeof(g_saidReach)); g_saidGrab[0] = g_saidGrab[1] = g_saidTouch = g_saidBat = g_saidDone = g_saidMissed = g_saidMouth = g_saidPass = g_saidNoGoal = g_saidKept = g_saidKeptLong = false;
	g_installed = g_on = true;
	return true;
}
void lieplay_remove(void) { if (g_installed) let_all_go(); g_installed = g_on = g_idsTried = false; g_goal = g_plan = -1; }
bool lieplay_live(void)   { return g_on; }
void lieplay_stats(LiePlayStats *out) { if (out) *out = g_st; }

void lieplay_summary(char *out, unsigned cap)
{
	if (!out || !cap) return;
	_snprintf(out, cap, "infants' goal searches asked %u, a toy on the floor offered %u, a toy you held out %u (the game took no goal %u); begun by an infant %u, by an older baby %u; turned %u, reached out %u, took it %u (out of your hand %u), only touched it %u (batted at it %u, %u taps), missed %u, gone %u, "
	          "cut short %u, turned over while playing %u, played and put down %u, kept it %u (let go of it later %u); shakes %u, passes from hand to hand %u (to the hand you see %u), to her mouth %u, looks %u, lifts %u, toy sounds %u; frames shown %u, toy placed %u; faults %u",
	          g_st.searches, g_st.offers, g_st.heldOut, g_st.notAdded, g_st.plays[0], g_st.plays[1], g_st.turns, g_st.reaches, g_st.grabs, g_st.presses, g_st.touches, g_st.bats, g_st.taps, g_st.missed, g_st.gone, g_st.cut, g_st.stopped, g_st.done, g_st.keeps, g_st.keptLong, g_st.shakes, g_st.passes, g_st.overs, g_st.mouths,
	          g_st.looks, g_st.lifts, g_st.sounds, g_st.frames, g_st.blends, g_st.faults);
	out[cap - 1] = 0;
}
