#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "infantplay.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define RECS        16
#define MAX_FAULTS  3
#define STATEBUF    0x200
#define STALE_MS    1500u
#define FRESH_MS    500u
#define TURN_MS     3000u
#define TURN_NEAR   6
#define SLACK_PX    12
#define LAY_MS      4000u
#define BACK_MS     5000u
#define GLIDE_TICKS 4
#define LOOK_AGAIN_MS 2000u
#define RETRY_MS    3000u

typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef bool  (__fastcall *FnBool0)(void *self, void *edx);
typedef int   (__fastcall *FnInt1)(void *self, void *edx, int a);
typedef void  (__fastcall *FnVoid0)(void *self, void *edx);
typedef void  (__fastcall *FnVoid1)(void *self, void *edx, int a);
typedef void  (__fastcall *FnVoid2)(void *self, void *edx, int a, int b);
typedef void  (__fastcall *FnCopy)(void *self, void *edx, const void *src);
typedef const char *(__fastcall *FnCoords)(void *ballz, void *edx, void *state);
typedef const int *(__fastcall *FnRect)(void *self, void *edx);
typedef void  (__fastcall *FnPlay)(void *self, void *edx, int script, void *a, void *b);
typedef void  (__fastcall *FnHead)(void *self, void *edx, int on, void *sprite, int mode, int rate, int flag);
typedef void  (__fastcall *FnAttach)(void *self, void *edx, void *toy, int ball, int a, int b, int c, void *d, int e, int f);

enum { P_NONE, P_TURN, P_PICK, P_HOLD, P_LAY, P_BACK };
static const char *const PHASE[] = { "none", "turn", "pick", "hold", "lay", "back" };
enum { M_NONE, M_SHAKE_A, M_SHAKE_B, M_LOWER, M_LOOK, M_MOUTH, M_NIBBLE_OUT, M_NIBBLE_IN, M_MOUTH_BACK, M_RAISE, M_TURN_IN, M_TURN_BACK, M_TURN_OUT };
enum { TURN = 6 };
enum { NIBBLE = 4 };

struct Rec {
	void    *baby, *toy, *last;
	int      phase;
	unsigned t0, lastRun, holdEnd, lastEnd, lastLook; bool ended;
	int      aim; bool aimOn; unsigned char aimWas;
	bool     slipped;
	bool     grabbed, over, laid;
	int      saw;
	int      move, a, b, pos, dir, restFrame, pose;
	int      shakes, looks, mouths, nibbles;
	bool     passing, leftHand; int left;
	int      layPos;
	bool     sound, headOn, headWant;
	int      glide, from[2];
	unsigned used;
};

static InfantPlayEnv   g_env;
static InfantPlayStats g_st;
static Rec             g_rec[RECS];
static unsigned        g_clock;
static bool            g_installed, g_on, g_idsTried;
static int             g_goal = -1, g_plan = -1;
static bool            g_saidOffer, g_saidGrab, g_saidGiven, g_saidTaken, g_saidPass, g_saidMouth, g_saidDone, g_saidMissed, g_saidSlip;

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
static int   heading_of(void *b)              { return AT(b, g_env.offBallState + g_env.offBsHeading, int); }
static int   norm(int h)                      { return ((h + 128) & 255) - 128; }
static int   apart(int a, int b)              { int d = norm(a - b); return d < 0 ? -d : d; }
static void  gm_call(void *b, unsigned s)     { void *gm = AT(b, g_env.offGoalManager, void *); if (gm) ((FnVoid0)vslot(gm, s))(gm, 0); }
static int   roll(int lo, int hi)             { int r = g_env.rand2(lo, hi); return r < lo || r > hi ? lo : r; }

static bool on_list(const void *s)
{
	void **data = *(void ***)g_env.fastList; int n = *(const int *)((const char *)g_env.fastList + 4), i;
	if (!s || !data || n <= 0 || n > 4096) return false;
	for (i = 0; i < n; i++) if (data[i] == s) return true;
	return false;
}

static void who(const void *baby, char *out, unsigned cap)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; unsigned i;
	out[0] = 0;
	for (i = 0; i < 16 && 2 * i + 3 <= cap; i++) _snprintf(out + 2 * i, 3, "%02x", g[i]);
	out[cap - 1] = 0;
}
static void toy_text(const void *toy, char *out, unsigned cap)
{
	out[0] = 0;
	if (!toy) strcpy(out, "none");
	else if (g_env.describe) g_env.describe(toy, out, cap);
	else _snprintf(out, cap - 1, "%p", toy);
	out[cap - 1] = 0;
}
static void row(const Rec *r, const char *what, const char *why)
{
	char me[40], t[160];
	if (!g_env.note) return;
	who(r->baby, me, sizeof(me)); toy_text(r->toy && on_list(r->toy) ? r->toy : NULL, t, sizeof(t));
	g_env.note("infant_play,%s,what=%s,toy=[%s],why=%s,phase=%s,ms=%u,heading=%d", me, what, t, why, PHASE[r->phase], g_env.now() - r->t0, heading_of(r->baby));
}
static void say(bool *once, void *baby, void *toy, const char *text)
{
	char me[40], t[160];
	if (*once || !g_env.log) return;
	*once = true; who(baby, me, sizeof(me)); toy_text(toy, t, sizeof(t));
	g_env.log("infant play: the infant baby %s %s [%s] (said once a run; counted after)", me, text, t);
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
static bool fresh(const Rec *r) { return r->phase != P_NONE && g_env.now() - r->lastRun <= FRESH_MS; }

static bool playable(void *s)
{
	int kind, size; unsigned i;
	if (!is_real(s) || g_env.isBaby(s)) return false;
	size = adj(s, g_env.adjSize); kind = adj(s, g_env.adjKind);
	if (size <= 0 || size > g_env.maxSize || kind <= 0 || adj(s, g_env.adjEdible) > 0) return false;
	for (i = 0; i < g_env.nBadKinds; i++) if (kind == g_env.badKinds[i]) return false;
	return !(g_env.isDoll && g_env.isDoll(s) > 0);
}

struct Hands { int n, heading[INFANTPLAY_HEADINGS], turn[INFANTPLAY_HEADINGS], at[INFANTPLAY_HEADINGS][2]; };

static bool ball_at(void *b, int heading, int frame, int which, int out[2])
{
	__declspec(align(8)) unsigned char st[STATEBUF]; char *mine = (char *)b + g_env.offBallState; const int *r = rect_of(b), *bounds = (const int *)(mine + g_env.offBsBounds);
	void *ballz = AT(b, g_env.offBallz, void *); const char *fr, *ball; bool ok = false;
	if (!r || !ballz) return false;
	memset(st, 0, sizeof(st));
	((FnCopy)g_env.fnStateCopy)(st, 0, mine);
	__try {
		AT(st, g_env.offBsFrame, int) = frame; AT(st, g_env.offBsHeading, int) = heading;
		fr = ((FnCoords)g_env.fnCoords)(ballz, 0, st);
		if (fr && (ball = AT(fr, g_env.offFrBalls, const char *)) != NULL) {
			ball += (unsigned)which * g_env.ballStride;
			out[0] = r[0] - bounds[0] + *(const short *)ball; out[1] = r[1] - bounds[1] + *(const short *)(ball + 2);
			ok = true;
		}
	}
	__finally { ((FnVoid0)g_env.fnStateDtor)(st, 0); }
	return ok;
}
static bool hand_at(void *b, int heading, int out[2]) { return ball_at(b, heading, g_env.pickFrame, g_env.handBall, out); }

static void hands_round(void *b, Hands *h)
{
	int k, half = INFANTPLAY_HEADINGS / 2, now = heading_of(b);
	h->n = 0;
	for (k = -half; k <= half; k++) {
		int turn = k * (64 / half), at = norm(now + turn);
		if (!hand_at(b, at, h->at[h->n])) continue;
		h->heading[h->n] = at; h->turn[h->n] = turn < 0 ? -turn : turn; h->n++;
	}
}

static int gap_to(const int p[2], const int *r)
{
	double dx = p[0] < r[0] ? r[0] - p[0] : p[0] > r[2] ? p[0] - r[2] : 0, dy = p[1] < r[1] ? r[1] - p[1] : p[1] > r[3] ? p[1] - r[3] : 0;
	return (int)(sqrt(dx * dx + dy * dy) + 0.5);
}

static int reach_cost(const Hands *h, const int *r, int *heading)
{
	int i, best = -1;
	for (i = 0; i < h->n; i++) {
		int g = gap_to(h->at[i], r), c = g + h->turn[i] / 4;
		if (g > g_env.reachPx || (best >= 0 && c >= best)) continue;
		best = c; *heading = h->heading[i];
	}
	return best;
}

static bool loose(void *b, void *s)
{
	void *area = ((FnThis)g_env.fnInHostArea)(b, 0);
	return area && ((FnThis)g_env.fnInHostArea)(s, 0) == area && !((FnThis)g_env.fnInHostAlpo)(s, 0) && !grabber(s);
}
static bool under_hand(void *b, void *toy)
{
	int at[2] = { 0, 0 };
	return hand_at(b, heading_of(b), at) && gap_to(at, rect_of(toy)) <= g_env.reachPx + SLACK_PX;
}

static void *pick_toy(Rec *r)
{
	void *b = r->baby, **data = *(void ***)g_env.fastList, *best = NULL; int n = *(const int *)((const char *)g_env.fastList + 4), i, bestCost = 0, seen = 0; Hands h; bool have = false;
	if (!data || n <= 0 || n > 4096) return NULL;
	for (i = 0; i < n; i++) {
		void *s = data[i]; int cost, at = 0;
		if (s == b || !playable(s) || !loose(b, s)) continue;
		if (!have) { hands_round(b, &h); have = true; }
		seen++;
		cost = reach_cost(&h, rect_of(s), &at);
		if (cost < 0) continue;
		if (s == r->last) cost += 1000;
		if (!best || cost < bestCost) { best = s; bestCost = cost; }
	}
	if (!best && seen) g_st.outOfReach++;
	return best;
}

static void seg(Rec *r, int move, const int run[2], bool back) { r->move = move; r->a = run[back ? 1 : 0]; r->b = run[back ? 0 : 1]; r->dir = r->b < r->a ? -1 : 1; r->pos = 0; }

static void start_frames(Rec *r, unsigned now)
{
	int spread = (int)(g_env.playMs / 3);
	r->move = M_NONE; r->pose = 45; r->restFrame = g_env.shakeA[0]; r->shakes = r->looks = r->mouths = 0; r->over = r->laid = false; r->layPos = 0;
	r->passing = r->leftHand = false; r->left = 0;
	r->holdEnd = now + g_env.playMs + (unsigned)roll(0, 2 * spread) - (unsigned)spread;
}

static bool choose(Rec *r, unsigned now)
{
	bool late = (int)(now - r->holdEnd) >= 0; int n;
	if (r->pose == 45) {
		if (!r->leftHand && late) { r->over = true; return false; }
		n = roll(0, 99);
		if (!r->leftHand && r->shakes > 0 && (r->shakes >= 3 || n < 50)) { seg(r, M_LOWER, g_env.lower, false); return true; }
		if (r->leftHand || roll(0, 99) < 50) { seg(r, M_SHAKE_B, g_env.shakeB, false); r->passing = r->leftHand || roll(0, 99) < 70; }
		else seg(r, M_SHAKE_A, g_env.shakeA, false);
		g_st.shakes++;
		return true;
	}
	n = roll(0, 99);
	if (!late && (r->looks == 0 || (r->looks < 2 && n < 35))) { seg(r, M_LOOK, g_env.look, false); r->looks++; r->headWant = true; g_st.looks++; return true; }
	if (!late && r->mouths == 0 && n < 85) { seg(r, M_MOUTH, g_env.mouth, false); r->mouths++; r->headWant = false; g_st.mouths++; say(&g_saidMouth, r->baby, r->toy, "puts in her mouth"); return true; }
	seg(r, M_RAISE, g_env.raise, false); r->shakes = r->looks = r->mouths = 0; r->headWant = true;
	return true;
}

static void seg_end(Rec *r, int f)
{
	int was = r->move, bite[2];
	r->move = M_NONE; r->restFrame = f;
	if (was == M_SHAKE_A || was == M_SHAKE_B) {
		r->shakes++; r->pose = 45;
		if (was == M_SHAKE_B && r->passing) { r->passing = false; r->leftHand = !r->leftHand; r->left = r->leftHand ? 256 : 0; g_st.passes++; say(&g_saidPass, r->baby, r->toy, "passes from one hand to the other"); }
	}
	else if (was == M_MOUTH || was == M_NIBBLE_IN || was == M_NIBBLE_OUT) {
		bite[1] = g_env.mouth[1]; bite[0] = bite[1] - NIBBLE;
		if (was == M_MOUTH) r->nibbles = roll(1, 3);
		if (was == M_NIBBLE_OUT) { r->nibbles--; seg(r, M_NIBBLE_IN, bite, false); }
		else if (r->nibbles > 0) seg(r, M_NIBBLE_OUT, bite, true);
		else seg(r, M_MOUTH_BACK, g_env.mouth, true);
		r->pos = 1;
	}
	else if (was == M_LOOK || was == M_TURN_IN || was == M_TURN_BACK) {
		int turn[2] = { g_env.mouth[0], g_env.mouth[0] + TURN }, half[2] = { turn[1] - NIBBLE, turn[1] };
		if (was == M_LOOK) { r->nibbles = 1; r->headWant = false; seg(r, M_TURN_IN, turn, false); return; }
		if (was == M_TURN_BACK) seg(r, M_TURN_IN, half, false);
		else if (r->nibbles > 0) { r->nibbles--; seg(r, M_TURN_BACK, half, true); }
		else seg(r, M_TURN_OUT, turn, true);
		r->pos = 1;
	}
	else if (was == M_RAISE) r->pose = 45;
	else r->pose = 44;
}

static int hold_frame(Rec *r)
{
	unsigned now = g_env.now(); int f;
	if (r->move == M_NONE && !choose(r, now)) return r->restFrame;
	f = r->a + r->dir * r->pos;
	if (r->move == M_SHAKE_B && r->passing && f >= g_env.passFirst) {
		int n = g_env.passLast - g_env.passFirst + 1, k = f - g_env.passFirst + 1, w = k >= n ? 256 : 256 * k / n;
		r->left = r->leftHand ? 256 - w : w;
	}
	if ((r->move == M_SHAKE_A && f == g_env.shakeSoundA) || (r->move == M_SHAKE_B && f == g_env.shakeSoundB)) r->sound = true;
	if (f != r->b) r->pos++; else seg_end(r, f);
	return f;
}

static int play_frame(void *baby, int action, int frame)
{
	Rec *r = rec_of(baby, false); int f, want; bool between, mine;
	if (!r || !fresh(r) || r->phase < P_HOLD) return frame;
	want = r->phase == P_BACK ? g_env.scriptBack : g_env.scriptHold; between = action < 0;
	if (!between) r->saw = action == g_env.scriptHold || action == g_env.scriptBack ? action : 0;
	mine = r->saw == want;
	if (mine && r->phase == P_HOLD) f = hold_frame(r);
	else if (mine && r->phase == P_LAY) {
		f = g_env.upLast - r->layPos;
		if (f > g_env.downLast) r->layPos++; else { f = g_env.downLast; r->laid = true; }
	}
	else if (mine) {
		f = g_env.downLast - r->layPos;
		if (f > g_env.downFirst) r->layPos++; else f = g_env.downFirst;
	}
	else if (r->phase == P_BACK && r->saw == g_env.scriptHold) f = g_env.downLast;
	else return frame;
	g_st.frames++;
	return f;
}

static void set_aim(Rec *r)
{
	if (!r->aimOn) return;
	AT(r->baby, g_env.offNoAim, unsigned char) = 0;
	((FnVoid1)g_env.fnAim)((char *)r->baby + g_env.offFudger, 0, r->aim); ((FnVoid1)g_env.fnAimRate)((char *)r->baby + g_env.offFudger, 0, g_env.aimRate);
}
static void head(Rec *r, bool on)
{
	if (r->headOn == on) return;
	r->headOn = on;
	((FnHead)vslot(r->baby, g_env.vsHeadTrack))(r->baby, 0, on ? 1 : 0, r->toy, 0, AT(r->baby, g_env.offHeadRate, int), 0);
}

static void close_rec(Rec *r, const char *what, const char *why)
{
	if (r->phase == P_NONE) return;
	row(r, what, why);
	if (r->aimOn) { AT(r->baby, g_env.offNoAim, unsigned char) = r->aimWas; r->aimOn = false; }
	if (r->headOn && on_list(r->toy)) head(r, false);
	r->headOn = r->headWant = r->grabbed = r->sound = false; r->phase = P_NONE; r->left = r->glide = r->saw = 0; r->last = r->toy; r->toy = NULL; r->ended = true; r->lastEnd = g_env.now();
}

static void play(Rec *r, char *ptok, int script)
{
	((FnPlay)vslot(r->baby, g_env.vsPlayScript))(r->baby, 0, script, r->toy, *g_env.emptyCell);
	AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = 0;
}
static void phase(Rec *r, char *ptok, int p, int script) { r->phase = p; r->t0 = g_env.now(); r->layPos = 0; play(r, ptok, script); }
static void fail(Rec *r, const char *why, unsigned *count) { (*count)++; close_rec(r, "ended", why); gm_call(r->baby, g_env.gmSlotPlanFail); }

static void keep_first(char *ptok)
{
	int *pri = &AT(ptok - g_env.offTokPlan, g_env.offTokPriority, int);
	if (*pri < g_env.holdPriority) *pri = g_env.holdPriority;
}

static void begin_hold(Rec *r, char *ptok) { start_frames(r, g_env.now()); r->headWant = true; phase(r, ptok, P_HOLD, g_env.scriptHold); }

static void begin(Rec *r, char *ptok, void *toy)
{
	Hands h; int at = 0;
	if (r->phase != P_NONE) { g_st.cut++; close_rec(r, "cut", "something else came in between"); }
	g_st.plans++;
	r->toy = toy; r->t0 = g_env.now(); r->phase = P_TURN; r->grabbed = r->slipped = false; r->glide = r->left = 0;
	if (!is_real(toy) || !on_list(toy) || !playable(toy)) { fail(r, "the toy is gone", &g_st.gone); return; }
	if (!g_env.sits(r->baby)) { fail(r, "she does not sit any more", &g_st.gone); return; }
	if (grabber(toy) == r->baby) { row(r, "start", "in her hand"); keep_first(ptok); begin_hold(r, ptok); return; }
	if (holding(r->baby) || !loose(r->baby, toy)) { fail(r, "somebody has it, or her hands are full", &g_st.gone); return; }
	hands_round(r->baby, &h);
	if (reach_cost(&h, rect_of(toy), &at) < 0) { fail(r, "out of her reach", &g_st.missed); return; }
	row(r, "start", "within reach");
	r->aim = at; r->aimWas = AT(r->baby, g_env.offNoAim, unsigned char); r->aimOn = true; set_aim(r);
	if (apart(heading_of(r->baby), at) <= TURN_NEAR) { g_st.picks++; phase(r, ptok, P_PICK, g_env.scriptPick); }
	else { g_st.turns++; phase(r, ptok, P_TURN, g_env.scriptSit); }
}

static bool grab(Rec *r, char *ptok)
{
	const int *t = rect_of(r->toy); void *b = r->baby;
	r->from[0] = (t[0] + t[2]) / 2; r->from[1] = (t[1] + t[3]) / 2; r->glide = GLIDE_TICKS;
	((FnAttach)vslot(b, g_env.vsAttach))(b, 0, r->toy, ((FnInt1)vslot(b, g_env.vsMapFromUBall))(b, 0, g_env.ubHold), 1, 0, -1, NULL, 1, 0);
	if (grabber(r->toy) != b) { r->glide = 0; fail(r, "she could not take hold of it", &g_st.missed); return false; }
	r->grabbed = true; r->sound = true; g_st.grabs++;
	keep_first(ptok);
	if (g_env.happy) g_env.happy(b, r->toy);
	row(r, "picked_up", "her hand is down");
	say(&g_saidGrab, b, r->toy, "picks up");
	return true;
}

static void slip(Rec *r)
{
	g_st.slipped++; r->slipped = true; r->phase = P_BACK; r->t0 = g_env.now(); r->saw = 0; r->layPos = 0;
	if (g_env.happy) g_env.happy(r->baby, r->toy);
	row(r, "touched", "her hand does not hold it yet");
	say(&g_saidSlip, r->baby, r->toy, "reaches for, touches and does not hold on to");
}

static void plan_step(void *b, char *ptok)
{
	Rec *r = rec_of(b, true); void *toy = AT(ptok, g_env.offPlanSprite, void *); unsigned now = g_env.now(), ms; int sub;
	bool was = r->phase != P_NONE && r->toy == toy && now - r->lastRun <= STALE_MS;
	if (AT(ptok, g_env.offPlanState, int) == 0) { AT(ptok, g_env.offPlanState, int) = 1; was = false; }
	sub = AT(ptok, g_env.offPlanStep, int) & 3;
	r->lastRun = now;
	if (!was) { begin(r, ptok, toy); return; }
	ms = now - r->t0;
	if (!on_list(toy)) { r->headOn = false; fail(r, "the toy is gone", &g_st.gone); return; }
	set_aim(r);
	if (r->glide > 0) r->glide--;
	if (r->phase == P_TURN) {
		if (apart(heading_of(b), r->aim) <= TURN_NEAR || ms > TURN_MS) {
			if (!loose(b, toy)) { fail(r, "somebody took it while she turned", &g_st.gone); return; }
			if (!under_hand(b, toy)) { fail(r, "out of her reach once she had turned", &g_st.missed); return; }
			g_st.picks++; phase(r, ptok, P_PICK, g_env.scriptPick);
		}
		else if (sub != 1) play(r, ptok, g_env.scriptSit);
		return;
	}
	if (r->phase == P_PICK && !r->grabbed) {
		int f = AT(b, g_env.offFrame, int);
		if (AT(b, g_env.offAction, int) == g_env.scriptPick && f >= g_env.downLast && f <= g_env.upLast) {
			if (!loose(b, toy)) { fail(r, "somebody took it first", &g_st.gone); return; }
			if (!under_hand(b, toy)) { say(&g_saidMissed, b, toy, "reached down, but it was not there any more:"); fail(r, "it was not under her hand", &g_st.missed); return; }
			if (g_env.holds && !g_env.holds(b)) { slip(r); return; }
			if (!grab(r, ptok)) return;
		}
		else if (sub != 1) { fail(r, "her pick-up ended without it", &g_st.missed); return; }
		else return;
	}
	if (r->phase != P_BACK && (grabber(toy) != b || holding(b) != toy)) { fail(r, "it is not in her hand any more", &g_st.gone); return; }
	if (r->sound) { r->sound = false; g_st.sounds++; ((FnVoid2)vslot(toy, g_env.vsSound))(toy, 0, g_env.soundUsed, -1); }
	if (r->phase == P_PICK) { if (sub != 1) begin_hold(r, ptok); return; }
	if (r->phase == P_HOLD) {
		if (r->over || ms > 2 * g_env.playMs + 10000u) { head(r, false); r->left = 0; phase(r, ptok, P_LAY, g_env.scriptHold); return; }
		head(r, r->headWant);
		if (sub != 1) play(r, ptok, g_env.scriptHold);
		return;
	}
	if (r->phase == P_LAY) {
		if (r->laid || ms > LAY_MS) {
			((FnVoid2)vslot(b, g_env.vsDetach))(b, 0, g_env.detachWhich, g_env.detachHow);
			r->grabbed = false;
			row(r, "put_down", r->laid ? "her hand is down" : "it took too long");
			phase(r, ptok, P_BACK, g_env.scriptBack);
		}
		else if (sub != 1) play(r, ptok, g_env.scriptHold);
		return;
	}
	if (sub != 1 || ms > BACK_MS) {
		if (r->slipped) { close_rec(r, "done", "she touched it"); gm_call(b, g_env.gmSlotPlanSuccess); return; }
		g_st.done++; say(&g_saidDone, b, toy, "has played with, and put down again,");
		close_rec(r, "done", "she put it down again");
		gm_call(b, g_env.gmSlotPlanSuccess);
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
	if (g_env.log) g_env.log("infant play: exception 0x%08X in %s (%u so far): the play ends", code, where, g_st.faults);
	if (g_st.faults >= MAX_FAULTS && g_on) { g_on = false; let_all_go(); if (g_env.log) g_env.log("infant play: OFF for the rest of this session (three faults): an infant plays with nothing, her hands touch and drop"); }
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

static int offer(void *b, int *out38, void *linkA)
{
	Rec *r; unsigned now; void *toy;
	if (!g_env.sits(b)) return 0;
	r = rec_of(b, true); now = g_env.now();
	g_st.searches++;
	if (r->phase != P_NONE && now - r->lastRun <= STALE_MS) return 0;
	if (AT(b, g_env.offHeldByHand, unsigned char) || AT(b, g_env.offState, int) == g_env.stateHeld || AT(b, g_env.offCryStage, int) != -1 || ((FnBool0)vslot(b, g_env.vsAsleep))(b, 0)) return 0;
	if (r->lastLook && now - r->lastLook < LOOK_AGAIN_MS) return 0;
	r->lastLook = now ? now : 1;
	toy = holding(b);
	if (toy) { if (!playable(toy) || grabber(toy) != b || (r->ended && now - r->lastEnd < RETRY_MS)) return 0; }
	else { if ((r->ended && now - r->lastEnd < g_env.gapMs) || (g_env.reaches && !g_env.reaches(b))) return 0; toy = pick_toy(r); if (!toy) return 0; }
	if (!g_env.linkAssign(linkA, toy)) return 0;
	*out38 = g_env.priority;
	g_st.offers++;
	say(&g_saidOffer, b, toy, "may play (the game's goal search is offered it) with");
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

void *infantplay_goal_exec(void)   { return (void *)goal_exec; }
void *infantplay_plan_exec(void)   { return (void *)plan_exec; }
void *infantplay_goal_filter(void) { return (void *)goal_filter; }
int   infantplay_goal(void)        { return g_on ? g_goal : -1; }

bool infantplay_playable(void *toy)
{
	if (!g_installed || !toy) return false;
	__try { return playable(toy); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; return false; }
}

bool infantplay_ball_at(void *baby, int heading, int frame, int ball, int out[2])
{
	if (!g_installed || !baby || frame < 0 || ball < 0 || !out) return false;
	__try { return ball_at(baby, heading, frame, ball, out); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; return false; }
}

bool infantplay_takes(void *baby, void *toy)
{
	bool yes = false;
	if (!g_on || g_goal < 0 || !baby || !toy) return false;
	__try {
		yes = g_env.sits(baby) && playable(toy);
		if (yes) { g_st.taken++; say(&g_saidTaken, baby, toy, "may take out of your hand"); }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; yes = false; }
	return yes;
}

bool infantplay_instead(void *baby, void *token)
{
	bool yes = false;
	if (!g_on || g_goal < 0 || !baby || !token) return false;
	__try {
		void *toy = AT(token, g_env.offTokSprite, void *);
		if (AT(token, g_env.offTokGoal, int) == g_env.playGoal && is_real(toy) && g_env.sits(baby) && playable(toy) && grabber(toy) == baby) {
			AT(token, g_env.offTokGoal, int) = g_goal;
			g_st.given++; yes = true;
			say(&g_saidGiven, baby, toy, "plays sitting (in place of the game's playWithSprite) with what she was given:");
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; yes = false; }
	return yes;
}

int infantplay_frame(void *baby, int action, int frame)
{
	unsigned code = 0; int f = frame;
	if (!g_on || !baby) return frame;
	__try { f = play_frame(baby, action, frame); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("her frames", code, baby); f = frame; }
	return f;
}

bool infantplay_blend(void *baby, void *held, InfantPlayBlend *out)
{
	Rec *r;
	if (!g_on || !baby || !held || !out) return false;
	r = rec_of(baby, false);
	if (!r || r->toy != held || !fresh(r) || (!r->left && !r->glide)) return false;
	out->left = r->left; out->glide = 256 * r->glide / (GLIDE_TICKS + 1); out->from[0] = r->from[0]; out->from[1] = r->from[1];
	g_st.blends++;
	return true;
}

void infantplay_tick(void *baby)
{
	Rec *r; unsigned code = 0; char why[300] = "";
	if (!g_on || !baby) return;
	if (!g_idsTried) {
		g_idsTried = true;
		if (g_env.resolveIds(&g_goal, &g_plan, why, sizeof(why)) != 0 || g_goal < 0 || g_plan < 0) {
			g_goal = g_plan = -1; g_on = false;
			if (g_env.log) g_env.log("infant play: OFF for this session: %s", why[0] ? why : "its goal could not be registered");
			return;
		}
	}
	__try {
		r = rec_of(baby, false);
		if (r && r->phase != P_NONE && g_env.now() - r->lastRun > STALE_MS) { g_st.cut++; close_rec(r, "cut", "she does something else now"); }
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the tick", code, baby); }
}

static bool run_ok(const int r[2]) { return r[0] > 0 && r[1] > r[0]; }

bool infantplay_install(const InfantPlayEnv &env, char *why, unsigned cap)
{
	const int *runs[6] = { env.shakeA, env.shakeB, env.lower, env.look, env.mouth, env.raise }; int i;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.sits || !env.isBaby || !env.emptyCell || !env.cursorCell || !env.fastList || !env.fnInHostArea || !env.fnInHostAlpo || !env.resolveIds || !env.linkAssign || !env.now || !env.rand2)
		return refuse(why, cap, "a question, a list or a function was not given");
	if (!env.offState || !env.offHeldByHand || !env.offCryStage || !env.offFrame || !env.offAction || !env.offHeld || !env.offGuid || !env.vsAsleep || !env.vsMapFromUBall || !env.vsPlayScript || !env.vsAttach || !env.vsDetach || !env.vsHeadTrack || !env.offHeadRate)
		return refuse(why, cap, "a field or a slot of the baby's was not given");
	if (!env.vsGetRect || !env.vsGetGrabbing || !env.vsGetAdj || !env.vsSound || env.maxSize <= 0 || env.maxSize > 100 || !env.badKinds || !env.nBadKinds) return refuse(why, cap, "a toy's slots, its largest size (%d) or the kinds left out were not given", env.maxSize);
	if (!env.offGoalManager || !env.offTokPriority || !env.offTokSprite || !env.offTokPlan || !env.offTokPlanId || !env.offPlanState || !env.offPlanStep || !env.offPlanSprite || !env.gmSlotPlanSuccess || !env.gmSlotPlanFail)
		return refuse(why, cap, "the goal token's or the plan token's fields were not given");
	if (!env.searchCtxMask || env.weight <= 0 || env.priority <= 0 || env.holdPriority < env.priority || env.holdPriority > 99 || env.playGoal < 0) return refuse(why, cap, "the goal search's mask, the weight (%d), the priorities (%d, %d) or the game's play goal (%d)", env.weight, env.priority, env.holdPriority, env.playGoal);
	if (!env.fnStateCopy || !env.fnStateDtor || !env.fnCoords || !env.offBallz || !env.offBallState || !env.offBsHeading || !env.offBsBounds || !env.offFrBalls || env.ballStride < 4 || env.handBall <= 0 || !env.stateSize || env.stateSize > STATEBUF || env.offBsBounds + 16 > STATEBUF)
		return refuse(why, cap, "where her hand would be: her drawing state (%u bytes; room for %u) or the game's working out of it was not given", env.stateSize, (unsigned)STATEBUF);
	if (env.offFrame != env.offBallState + env.offBsFrame) return refuse(why, cap, "her frame (+%Xh) is not her drawing state's (+%Xh)", env.offFrame, env.offBallState + env.offBsFrame);
	if (!env.fnAim || !env.fnAimRate || !env.offFudger || !env.offNoAim || env.aimRate <= 0) return refuse(why, cap, "the turning was not given");
	if (env.scriptSit <= 0 || env.scriptPick <= 0 || env.scriptHold <= 0 || env.scriptBack <= 0 || env.scriptHold == env.scriptBack || env.scriptHold == env.scriptPick) return refuse(why, cap, "her scripts (%Xh, %Xh, %Xh, %Xh)", env.scriptSit, env.scriptPick, env.scriptHold, env.scriptBack);
	if (env.downFirst <= 0 || env.downLast <= env.downFirst || env.upFirst != env.downLast + 1 || env.upLast < env.upFirst || env.pickFrame != env.downLast) return refuse(why, cap, "the pick-up's frames (%Xh-%Xh, %Xh-%Xh, the hand down at %Xh)", env.downFirst, env.downLast, env.upFirst, env.upLast, env.pickFrame);
	if (env.mouth[1] - env.mouth[0] <= TURN) return refuse(why, cap, "the way to her mouth (%Xh-%Xh) is too short to nibble in", env.mouth[0], env.mouth[1]);
	for (i = 0; i < 6; i++) if (!run_ok(runs[i])) return refuse(why, cap, "the play's run %d of frames (%Xh-%Xh)", i, runs[i][0], runs[i][1]);
	if (env.passFirst < env.shakeB[0] || env.passLast < env.passFirst || env.passLast > env.shakeB[1] || env.shakeSoundA < env.shakeA[0] || env.shakeSoundA > env.shakeA[1] || env.shakeSoundB < env.shakeB[0] || env.shakeSoundB > env.shakeB[1])
		return refuse(why, cap, "the pass (%Xh-%Xh) or the shakes' sounds (%Xh, %Xh) are not inside the shakes", env.passFirst, env.passLast, env.shakeSoundA, env.shakeSoundB);
	if (env.reachPx < 1 || env.reachPx > 200 || env.playMs < 3000 || env.playMs > 600000 || env.gapMs > 3600000) return refuse(why, cap, "her reach (%d px), how long she plays (%u ms) or the pause after it (%u ms) is out of range", env.reachPx, env.playMs, env.gapMs);
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0; g_goal = g_plan = -1; g_idsTried = false;
	g_saidOffer = g_saidGrab = g_saidGiven = g_saidTaken = g_saidPass = g_saidMouth = g_saidDone = g_saidMissed = g_saidSlip = false;
	g_installed = g_on = true;
	return true;
}

void infantplay_remove(void) { if (g_installed) let_all_go(); g_installed = g_on = g_idsTried = false; g_goal = g_plan = -1; }
bool infantplay_live(void)   { return g_on; }
void infantplay_stats(InfantPlayStats *out) { if (out) *out = g_st; }

void infantplay_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap, "goal searches asked %u, a toy offered %u (one near but out of her reach %u); plays %u: turned on her bottom %u, reached down %u, picked up %u, touched without holding on %u, given to her %u (may take one out of a hand %u), put down again %u, cut short %u, missed %u, gone %u; "
	          "shakes %u, passes from hand to hand %u, looks %u, to her mouth %u, toy sounds %u; frames of the play shown %u, the toy placed between or in the left hand %u; faults %u",
	          g_st.searches, g_st.offers, g_st.outOfReach, g_st.plans, g_st.turns, g_st.picks, g_st.grabs, g_st.slipped, g_st.given, g_st.taken, g_st.done, g_st.cut, g_st.missed, g_st.gone, g_st.shakes, g_st.passes, g_st.looks, g_st.mouths, g_st.sounds, g_st.frames, g_st.blends, g_st.faults);
	out[cap - 1] = 0;
}
