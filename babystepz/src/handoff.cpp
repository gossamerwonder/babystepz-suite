#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "handoff.h"
#include "patch.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void       *(__fastcall *FnThis)(void *self, void *edx);
typedef int         (__fastcall *FnInt0)(void *self, void *edx);
typedef int         (__fastcall *FnInt1)(void *self, void *edx, int a);
typedef bool        (__fastcall *FnBoolI)(void *self, void *edx, int a);
typedef bool        (__fastcall *FnBoolP)(void *self, void *edx, void *a);
typedef void        (__fastcall *FnVoid0)(void *self, void *edx);
typedef void        (__fastcall *FnVoid1)(void *self, void *edx, int a);
typedef void        (__fastcall *FnVoid2)(void *self, void *edx, int a, int b);
typedef void        (__fastcall *FnPtr)(void *self, void *edx, void *a);
typedef void        (__fastcall *FnGoTo)(void *gm, void *edx, void *ptok, int step);
typedef const int  *(__fastcall *FnRect)(void *self, void *edx);
typedef int        *(__fastcall *FnBall)(void *self, void *edx, int *out, int ball);
typedef void        (__fastcall *FnTorso)(void *self, void *edx, int on, void *target, int rate);
typedef void        (__fastcall *FnAttach)(void *self, void *edx, void *toy, int ball, int a, int b, int c, void *d, int e, int f);
typedef void        (__fastcall *FnPlanExec)(void *self, void *edx, void *chr, void *ptok);
typedef void        (__fastcall *FnStateExec)(void *self, void *edx, void *chr, unsigned first, unsigned last);

#define MAX_HAND       4
#define MAX_FAULTS     3
#define TOKBUF         0x200
#define SETTLE_TICKS   5
#define QUIET_TICKS    30u
#define IDLE_TICKS     240u
#define PULL_MS        4000u
#define STEP_MS        250u

enum { PH_FREE, PH_OFFER, PH_TAKEN, PH_DECLINED };
struct Hand {
	int      phase;
	void    *giver, *recv, *toy;
	unsigned lastMs, ms, outMs, pullMs;
	int      giverOut, recvOut;
	unsigned giverQuiet, recvQuiet, idle;
	bool     giverBack, putDown, giverDone, recvDone;
	bool     snatch;
	int      best, last;
};

static HandoffEnv   g_env;
static HandoffStats g_st;
static bool         g_installed, g_open, g_idsTried;
static int          g_goal = -1, g_plan = -1;
static Hand         g_hand[MAX_HAND];
static SlotPatch    g_planPatch, g_statePatch;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

void handoff_off(const char *why)
{
	if (!g_open) return;
	g_open = false;
	if (g_env.log) g_env.log("hand to hand: OFF for the rest of this session (%s): a toy brought to a baby is put down, as before", why);
}

static void fault(const char *where, unsigned code)
{
	int i;
	g_st.faults++;
	for (i = 0; i < MAX_HAND; i++) if (g_hand[i].phase != PH_FREE) g_hand[i].phase = PH_DECLINED;
	if (g_env.log) g_env.log("hand to hand: exception 0x%08X in %s (%u so far): the toy is put down", code, where, g_st.faults);
	if (g_st.faults >= MAX_FAULTS) handoff_off("three faults");
}

static void who(void *s, char *out, unsigned cap)
{
	out[0] = 0;
	if (!s) { strcpy(out, "none"); return; }
	if (g_env.describe) g_env.describe(s, out, cap); else _snprintf(out, cap - 1, "%p", s);
	out[cap - 1] = 0;
}

static void row(const char *what, const Hand *h, const char *why)
{
	char a[96], b[96], t[96];
	if (!g_env.note) return;
	who(h->giver, a, sizeof(a)); who(h->recv, b, sizeof(b)); who(h->toy, t, sizeof(t));
	g_env.note("handoff,%s,what=%s,to=[%s],toy=[%s],why=%s,ms=%u,arms_out_ms=%u,giver_out=%d,friend_out=%d,hand_px=%d,hand_best_px=%d",
	           a, what, b, t, why, h->ms, h->outMs, h->giverOut, h->recvOut, h->last, h->best);
}

int handoff_gap(const int p[2], const int r[4])
{
	double dx = p[0] < r[0] ? r[0] - p[0] : p[0] > r[2] ? p[0] - r[2] : 0, dy = p[1] < r[1] ? r[1] - p[1] : p[1] > r[3] ? p[1] - r[3] : 0;
	return (int)(sqrt(dx * dx + dy * dy) + 0.5);
}

static void *vslot(void *o, unsigned s) { return (*(void ***)o)[s]; }
static void *gm_of(void *b)             { return AT(b, g_env.offGoalManager, void *); }
static void  gm_call(void *b, unsigned s) { void *gm = gm_of(b); if (gm) ((FnVoid0)vslot(gm, s))(gm, 0); }
static void  go_to(void *b, void *ptok, int step) { void *gm = gm_of(b); if (gm) ((FnGoTo)vslot(gm, g_env.gmSlotGoToStep))(gm, 0, ptok, step); }
static void *grabber(void *s)           { return ((FnThis)vslot(s, g_env.vsGetGrabbing))(s, 0); }
static int   uball(void *b, int u)      { return ((FnInt1)vslot(b, g_env.vsMapFromUBall))(b, 0, u); }
static void  reach(void *b, void *s)    { ((FnPtr)vslot(b, g_env.vsReach))(b, 0, s); }
static void  torso(void *b, int on, void *s, int rate) { ((FnTorso)vslot(b, g_env.vsTorso))(b, 0, on, s, rate); }
static void  aim(void *b, int f, int a) { ((FnVoid1)g_env.fnSetAim)((char *)b + g_env.offFudgers + (unsigned)f * g_env.fudgerSize, 0, a); }
static bool  reaching(void *b)          { return AT(b, g_env.offState, int) == g_env.reachState; }

static Hand *hand_of(void *b, bool *giver)
{
	int i;
	for (i = 0; i < MAX_HAND; i++) {
		Hand *h = &g_hand[i];
		if (h->phase == PH_FREE) continue;
		if (h->giver == b) { *giver = true; return h; }
		if (h->recv == b) { *giver = false; return h; }
	}
	return NULL;
}

static Hand *free_hand(void)
{
	int i;
	for (i = 0; i < MAX_HAND; i++) if (g_hand[i].phase == PH_FREE) { memset(&g_hand[i], 0, sizeof(g_hand[i])); return &g_hand[i]; }
	return NULL;
}

static void pass_time(Hand *h)
{
	unsigned now = g_env.nowMs(), dt = now - h->lastMs;
	if (dt > STEP_MS) dt = STEP_MS;
	h->lastMs = now; h->ms += dt; h->idle = 0;
	if (h->phase == PH_TAKEN) h->pullMs += dt;
	else if ((h->snatch || h->giverOut > SETTLE_TICKS) && h->recvOut > SETTLE_TICKS) h->outMs += dt;
}

static void decline(Hand *h, const char *why, unsigned *count)
{
	if (h->phase != PH_OFFER) return;
	h->phase = PH_DECLINED; (*count)++;
	if (h->snatch) {
		row("snatch_failed", h, why);
		if (g_env.log) g_env.log("hand to hand: the thief did not get the toy after %u ms: %s (her hand came within %d px of it; her arm was out for %d ticks)", h->ms, why, h->best, h->recvOut);
		return;
	}
	row("put_down", h, why);
	if (g_env.log) g_env.log("hand to hand: the toy is put down after %u ms: %s (her friend's hand came within %d px of it; the arms were out for %d and %d ticks)", h->ms, why, h->best, h->giverOut, h->recvOut);
}

static void done_with(Hand *h) { if (h->giverDone && h->recvDone) memset(h, 0, sizeof(*h)); }

static char *our_token(void *b)
{
	void *gm = gm_of(b); char *q; int n, i;
	if (!gm || g_goal < 0) return NULL;
	q = AT(gm, g_env.offGoals, char *); n = AT(gm, g_env.offGoalCount, int);
	for (i = 0; q && i < n && i < 64; i++) { char *t = q + (unsigned)i * g_env.goalStride; if (AT(t, g_env.offTokGoal, int) == g_goal && AT(t, g_env.offTokStatus, int) != g_env.statusDelete) return t; }
	return NULL;
}

static bool add_goal(void *b, int goal, int pri, void *toy, int a)
{
	__declspec(align(8)) unsigned char buf[TOKBUF]; void *gm = gm_of(b); bool ok;
	if (!gm || goal < 0) return false;
	((FnVoid0)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = goal; AT(buf, g_env.offTokPriority, int) = pri;
		AT(buf, g_env.offTokA, int) = a; AT(buf, g_env.offTokB, int) = AT(buf, g_env.offTokC, int) = -1;
		ok = g_env.linkAssign(buf + g_env.offTokLink1, toy) && g_env.linkAssign(buf + g_env.offTokLink2, *g_env.emptyCell);
		if (ok) ((FnPtr)g_env.fnAddGoal)(gm, 0, buf);
	}
	__finally { ((FnVoid0)g_env.fnTokenDtor)(buf, 0); }
	return ok;
}

static int play_priority(void *b)
{
	void *gm = gm_of(b); char *q = gm ? AT(gm, g_env.offGoals, char *) : NULL; int n = gm ? AT(gm, g_env.offGoalCount, int) : 0, i, pri = g_env.playPriority;
	for (i = 0; q && i < n && i < 64; i++) {
		char *t = q + (unsigned)i * g_env.goalStride; int p = AT(t, g_env.offTokPriority, int);
		if (AT(t, g_env.offTokGoal, int) >= 0 && AT(t, g_env.offTokStatus, int) != g_env.statusDelete && p > pri && p < 100) pri = p;
	}
	return pri;
}

static bool play_with(void *b, void *toy)
{
	int goal = ((FnInt1)vslot(toy, g_env.vsGetAdj))(toy, 0, g_env.adjKind) == g_env.kindBook ? g_env.goalBook : g_env.goalPlay;
	return add_goal(b, goal, play_priority(b), toy, goal == g_env.goalPlay ? 1 : -1);
}

bool handoff_play_with(void *baby, void *toy)
{
	unsigned code = 0;
	if (!g_installed || !g_open || !baby || !toy) return false;
	__try { return grabber(toy) == baby && play_with(baby, toy); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("playing with a toy she took", code); return false; }
}

static void giver_first(void *b, char *ptok)
{
	void *gm = gm_of(b); char *q = gm ? AT(gm, g_env.offGoals, char *) : NULL, *t = ptok - g_env.offTokPlan;
	if (q && t == q && AT(t, g_env.offTokPriority, int) < 100) { AT(t, g_env.offTokPriority, int) = 100; g_st.raised++; }
}

static bool open_hand(void *giver, void *recv, void *toy)
{
	const char *why = NULL; int pri = 0; Hand *h = NULL; bool g; char *t, *q; void *gm;
	g_st.brings++;
	if (!g_open || g_goal < 0 || g_plan < 0) return false;
	if ((h = hand_of(giver, &g)) != NULL) {
		if (h->snatch) decline(h, "her victim puts it down for somebody", &g_st.snatchFailed);
		memset(h, 0, sizeof(*h));
	}
	if ((h = hand_of(recv, &g)) != NULL && h->recvQuiet > QUIET_TICKS) { memset(h, 0, sizeof(*h)); h = NULL; }
	if (h) why = "another baby is handing her something";
	else if (!toy || grabber(toy) != giver) why = "she does not hold the toy";
	else if (g_env.handOk(giver, recv, toy, &pri, &why)) why = NULL;
	else if (!why) why = "no";
	if (!why) {
		if ((h = free_hand()) == NULL) why = "too many at once";
	}
	if (why) {
		Hand no; memset(&no, 0, sizeof(no)); no.giver = giver; no.recv = recv; no.toy = toy; no.best = no.last = -1;
		g_st.refused++; row("not_started", &no, why);
		return false;
	}
	h->phase = PH_OFFER; h->giver = giver; h->recv = recv; h->toy = toy; h->best = h->last = -1; h->lastMs = g_env.nowMs();
	if (!add_goal(recv, g_goal, pri, toy, -1)) t = NULL; else t = our_token(recv);
	gm = gm_of(recv); q = gm ? AT(gm, g_env.offGoals, char *) : NULL;
	if (!t || t != q) {
		if (t) AT(t, g_env.offTokStatus, int) = g_env.statusDelete;
		g_st.goalRefused++; row("not_started", h, t ? "something else is in front of it" : "the game did not take the goal");
		memset(h, 0, sizeof(*h));
		return false;
	}
	g_st.started++;
	row("start", h, "both_reach");
	return true;
}

enum { PASS, OWN, AGAIN, ONWARD };
static int giver_step(void *b, char *ptok)
{
	int step = AT(ptok, g_env.offPlanStep, int); void *recv, *toy; Hand *h; bool giver = false;
	h = hand_of(b, &giver); if (h && (!giver || h->snatch)) h = NULL;
	if (step != g_env.stepPutDown && step != g_env.stepPutDown + 1) {
		if (h && (step >= g_env.stepAfter || step < g_env.stepPutDown)) { h->giverDone = true; done_with(h); }
		return PASS;
	}
	recv = AT(ptok, g_env.offPlanSprite2, void *); toy = AT(ptok, g_env.offPlanSprite1, void *);
	if (step == g_env.stepPutDown) {
		if (!recv || !g_env.isBaby(recv)) return PASS;
		if (h && h->phase == PH_DECLINED && h->toy == toy && !h->putDown) { h->putDown = true; return PASS; }
		if (!open_hand(b, recv, toy)) return PASS;
		giver_first(b, ptok);
		reach(b, recv);
		return OWN;
	}
	if (!h) {
		if (!reaching(b) || !recv || AT(b, g_env.offTarget, void *) != recv || (h = free_hand()) == NULL) return PASS;
		h->phase = PH_DECLINED; h->giver = b; h->recv = recv; h->toy = toy; h->best = h->last = -1; h->recvDone = true;
		return AGAIN;
	}
	pass_time(h); h->giverQuiet = 0; h->recvQuiet++;
	if (h->phase == PH_OFFER) {
		if (!g_env.stillThere(recv) || !g_env.stillThere(toy)) decline(h, "her friend or the toy is gone", &g_st.friendLeft);
		else if (grabber(toy) != b) { h->giverDone = true; g_st.toyGone++; row("toy_gone", h, "somebody took it"); h->phase = PH_DECLINED; gm_call(b, g_env.gmSlotPlanFail); return OWN; }
		else if (h->recvQuiet > QUIET_TICKS) decline(h, "her friend went to do something else", &g_st.friendLeft);
		else if (h->ms > g_env.giveUpMs) decline(h, "it took too long", &g_st.gaveUp);
	}
	if (h->phase == PH_DECLINED) return h->putDown ? PASS : AGAIN;
	if (h->phase == PH_TAKEN && h->pullMs > PULL_MS) return ONWARD;
	return PASS;
}

static void __fastcall hk_plan(void *self, void *edx, void *chr, void *ptok)
{
	int what = PASS, step = -1; unsigned code = 0;
	__try {
		if (chr && ptok) {
			step = AT(ptok, g_env.offPlanStep, int);
			what = giver_step(chr, (char *)ptok);
			if (what == AGAIN) go_to(chr, ptok, g_env.stepPutDown);
			else if (what == ONWARD) go_to(chr, ptok, g_env.stepNext);
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the Bring's plan", code); what = PASS; }
	if (what != PASS) return;
	((FnPlanExec)g_env.stockPlanExecute)(self, edx, chr, ptok);
	if (step != g_env.stepWalk || !g_open || !g_env.nearPx || g_goal < 0) return;
	__try {
		void *recv = AT(ptok, g_env.offPlanSprite2, void *);
		if (recv && g_env.isBaby(recv) && AT(chr, g_env.offLocoNear, int) == g_env.stockNear) { AT(chr, g_env.offLocoNear, int) = g_env.nearPx; g_st.nearer++; }
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the Bring's walk", code); }
}

static void arm_back(void *b, void *turned)
{
	((FnVoid2)vslot(b, g_env.vsResetStack))(b, 0, g_env.resetType, g_env.resetArg);
	AT(b, g_env.offScript, int) = AT(b, g_env.offPullScript, int);
	((FnVoid1)vslot(b, g_env.vsPushScript))(b, 0, AT(b, g_env.offScript, int));
	AT(b, g_env.offAim, unsigned char) = 0;
	aim(b, g_env.fudgeA, 0); aim(b, g_env.fudgeB, 0);
	torso(b, 0, turned, AT(b, g_env.offTorsoRate, int));
}

static void tell_wants(void *b, void *toy)
{
	int c = ((FnInt0)vslot(toy, g_env.vsConcept))(toy, 0);
	if (AT(b, g_env.offCryStage, int) != -1 && (((FnBoolP)vslot(b, g_env.vsComforting))(b, 0, toy) || ((FnBoolI)vslot(b, g_env.vsCryAbout))(b, 0, c))) {
		((FnVoid0)vslot(b, g_env.vsGotCry))(b, 0); g_st.gotCry++;
	}
	else if (((FnBoolI)vslot(b, g_env.vsWants))(b, 0, c)) { ((FnVoid0)vslot(b, g_env.vsGotWant))(b, 0); g_st.gotWant++; }
}

static void hand_over(Hand *h, const char *how, unsigned *count)
{
	void *g = h->giver, *f = h->recv, *toy = h->toy; char *t;
	((FnVoid2)vslot(g, g_env.vsDetach))(g, 0, g_env.detachWhich, g_env.detachHow);
	((FnAttach)vslot(f, g_env.vsAttach))(f, 0, toy, uball(f, g_env.ubHold), 1, 0, -1, NULL, 1, 0);
	if (grabber(toy) != f) { decline(h, "she could not take hold of it", &g_st.takeFailed); return; }
	h->phase = PH_TAKEN; (*count)++;
	if (!h->snatch) g_st.taken++;
	if ((t = our_token(f)) != NULL && AT(t, g_env.offTokPriority, int) < 100) AT(t, g_env.offTokPriority, int) = 100;
	arm_back(f, toy);
	tell_wants(f, toy);
	row(h->snatch ? "snatched" : "taken", h, how);
	if (h->snatch) { if (g_env.log) g_env.log("hand to hand: the thief took the toy out of her victim's hand after %u ms (%s, %d px)", h->ms, how, h->last); return; }
	if (g_env.log) g_env.log("hand to hand: her friend took the toy out of her hand after %u ms (%s, %d px)", h->ms, how, h->last);
}

static void reach_tick(void *b, Hand *h, bool giver)
{
	bool out = AT(b, g_env.offFrame, int) == AT(b, g_env.offTakeFrame, int); void *look = giver ? h->recv : h->toy;
	if (h->phase == PH_TAKEN) { if (giver && !h->giverBack) { h->giverBack = true; arm_back(b, look); } return; }
	if (h->phase != PH_OFFER || !g_env.stillThere(look)) return;
	if (out) (*(giver ? &h->giverOut : &h->recvOut))++;
	if (AT(b, g_env.offAim, unsigned char) && AT(b, g_env.offScript, int) != g_env.crawlScript && AT(b, g_env.offTorsoLink, void *) == *g_env.cursorCell) { torso(b, 1, look, g_env.torsoRate); g_st.turned++; }
	if (giver || !out || h->recvOut <= SETTLE_TICKS || !g_env.stillThere(h->giver) || grabber(h->toy) != h->giver) return;
	if (h->snatch ? h->idle > QUIET_TICKS : h->giverOut <= SETTLE_TICKS) return;
	{
		int p[2]; const int *r = ((FnRect)vslot(h->toy, g_env.vsGetDrawRect))(h->toy, 0);
		if (!r) return;
		((FnBall)vslot(b, g_env.vsGetBallPoint))(b, 0, p, uball(b, g_env.ubHand));
		h->last = handoff_gap(p, r);
		if (h->best < 0 || h->last < h->best) h->best = h->last;
		if (h->last <= g_env.reachPx) hand_over(h, "reached", h->snatch ? &g_st.snatched : &g_st.reached);
		else if (h->outMs >= g_env.stretchMs && h->last <= g_env.farPx) hand_over(h, "stretched", h->snatch ? &g_st.snatched : &g_st.stretched);
	}
}

static void __fastcall hk_state(void *self, void *edx, void *chr, unsigned first, unsigned last)
{
	Hand *h = NULL; bool giver = false; unsigned code = 0;
	__try {
		h = chr ? hand_of(chr, &giver) : NULL;
		if (h && (AT(chr, g_env.offTarget, void *) != (giver ? h->recv : h->toy) || (!giver && grabber(h->toy) != h->giver && grabber(h->toy) != chr))) h = NULL;
		if (h) AT(chr, g_env.offHoldCount, int) = 0;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { h = NULL; fault("the reach", code); }
	((FnStateExec)g_env.stockStateExecute)(self, edx, chr, first, last);
	if (!h || (last & 0xFF)) return;
	__try { reach_tick(chr, h, giver); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the hand-over", code); }
}

bool handoff_snatch(void *thief, void *victim, void *toy, const char **why)
{
	unsigned code = 0; bool g = false; Hand *h = NULL; const char *no = NULL;
	if (why) *why = "hand to hand is off";
	if (!g_installed || !g_open || !thief || !victim || !toy) return false;
	__try {
		if (hand_of(thief, &g) || hand_of(victim, &g)) no = "one of them is in another hand-over";
		else if (grabber(toy) != victim) no = "she does not hold the toy";
		else if ((h = free_hand()) == NULL) no = "too many at once";
		if (no) { g_st.snatchRefused++; if (why) *why = no; return false; }
		h->phase = PH_OFFER; h->snatch = true; h->giver = victim; h->recv = thief; h->toy = toy; h->best = h->last = -1; h->lastMs = g_env.nowMs();
		g_st.snatches++;
		reach(thief, toy);
		row("snatch_start", h, "reach");
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { if (h) memset(h, 0, sizeof(*h)); fault("the snatch", code); if (why) *why = "an exception"; return false; }
	return true;
}

int handoff_snatch_poll(void *thief, bool *armBack)
{
	unsigned code = 0; bool g = true; int got = -1; Hand *h;
	*armBack = false;
	if (!g_installed || !thief) return -1;
	__try {
		h = hand_of(thief, &g);
		if (h && !g && h->snatch) {
			pass_time(h);
			if (h->phase == PH_TAKEN) { if (grabber(h->toy) == thief) { got = 1; *armBack = h->pullMs > PULL_MS; } }
			else {
				if (h->phase == PH_OFFER) {
					if (!g_env.stillThere(h->giver) || !g_env.stillThere(h->toy)) decline(h, "her victim or the toy is gone", &g_st.snatchFailed);
					else if (grabber(h->toy) != h->giver) decline(h, "her victim no longer holds it", &g_st.snatchFailed);
					else if (h->ms > g_env.snatchMs) decline(h, "it took too long", &g_st.snatchFailed);
				}
				if (h->phase == PH_OFFER) got = 0;
			}
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { got = -1; fault("the snatch", code); }
	return got;
}

void handoff_snatch_end(void *thief)
{
	bool g = true; Hand *h = g_installed && thief ? hand_of(thief, &g) : NULL;
	if (h && !g && h->snatch) memset(h, 0, sizeof(*h));
}

static void friend_step(void *b, char *ptok)
{
	bool giver = true; Hand *h = hand_of(b, &giver); int step = AT(ptok, g_env.offPlanStep, int);
	if (h && (giver || h->snatch)) h = NULL;
	if (!h || h->phase == PH_DECLINED) { gm_call(b, g_env.gmSlotPlanFail); return; }
	if (AT(ptok, g_env.offPlanState, int) == 0) AT(ptok, g_env.offPlanState, int) = 1;
	pass_time(h); h->recvQuiet = 0; h->giverQuiet++;
	if (step == 0) { reach(b, h->toy); return; }
	if (h->phase == PH_TAKEN) {
		if (grabber(h->toy) != b) gm_call(b, g_env.gmSlotPlanFail);
		else if ((step & 3) == 2 || step > 3 || h->pullMs > PULL_MS) gm_call(b, g_env.gmSlotPlanSuccess);
		return;
	}
	if ((step & 3) != 1) { gm_call(b, g_env.gmSlotPlanFail); return; }
	if (h->giverQuiet > QUIET_TICKS) { decline(h, "the giver went to do something else", &g_st.friendLeft); gm_call(b, g_env.gmSlotPlanFail); }
}

static void __fastcall plan_exec(void *self, void *edx, void *chr, void *ptok)
{
	unsigned code = 0;
	(void)self; (void)edx;
	if (!chr || !ptok) return;
	__try { friend_step(chr, (char *)ptok); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the friend's plan", code); __try { gm_call(chr, g_env.gmSlotPlanFail); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
}

static void __fastcall goal_exec(void *self, void *edx, void *chr, void *tok)
{
	unsigned code = 0;
	(void)self; (void)edx;
	if (!tok) return;
	__try {
		int st = AT(tok, g_env.offTokStatus, int); bool giver = true; Hand *h;
		if (st == 0) { AT(tok, g_env.offTokPlanId, int) = g_plan; return; }
		if (st != 3 && st != 4) return;
		h = chr ? hand_of(chr, &giver) : NULL; if (h && (giver || h->snatch)) h = NULL;
		if (h) {
			void *toy = h->toy;
			if (st == 3 && h->phase == PH_TAKEN && grabber(toy) == chr) {
				if (play_with(chr, toy)) g_st.plays++;
			}
			else decline(h, "her friend stopped reaching for it", &g_st.friendLeft);
			h->recvDone = true; done_with(h);
		}
		AT(tok, g_env.offTokStatus, int) = g_env.statusDelete;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the friend's goal", code); }
}

void *handoff_goal_exec(void) { return (void *)goal_exec; }
void *handoff_plan_exec(void) { return (void *)plan_exec; }

void handoff_tick(void *baby)
{
	int i; char why[300];
	if (!g_installed || !baby) return;
	if (!g_idsTried) {
		g_idsTried = true; why[0] = 0;
		if (g_env.resolveIds(&g_goal, &g_plan, why, sizeof(why)) != 0 || g_goal < 0 || g_plan < 0) { g_goal = g_plan = -1; handoff_off(why[0] ? why : "its goal could not be registered"); }
	}
	for (i = 0; i < MAX_HAND; i++) {
		Hand *h = &g_hand[i];
		if (h->phase == PH_FREE || ++h->idle <= IDLE_TICKS) continue;
		if (h->phase == PH_OFFER) { g_st.lost++; row("lost", h, "neither baby is at it any more"); }
		memset(h, 0, sizeof(*h));
	}
}

bool handoff_install(const HandoffEnv &env, char *why, unsigned cap)
{
	char w[200]; PatchResult pr;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.planVtable || !env.stateVtable || !env.stockPlanExecute || !env.stockStateExecute || env.planSlotExecute >= env.planSlots || env.stateSlotExecute >= env.stateSlots)
		return refuse(why, cap, "incomplete environment: the plan's or the state's table, its Execute slot or its stock function is missing");
	if ((env.stepPutDown & 3) || (env.stepNext & 3) || env.stepNext <= env.stepAfter || env.stepAfter <= env.stepPutDown) return refuse(why, cap, "incomplete environment: the plan's steps %d, %d, %d", env.stepPutDown, env.stepAfter, env.stepNext);
	if (!env.fnAddGoal || !env.fnTokenCtor || !env.fnTokenDtor || !env.linkAssign || !env.fnSetAim || !env.cursorCell || !env.emptyCell || !env.isBaby || !env.handOk || !env.stillThere || !env.resolveIds || !env.nowMs || !env.log)
		return refuse(why, cap, "incomplete environment: a function is missing");
	if (!env.vsReach || !env.vsDetach || !env.vsAttach || !env.vsMapFromUBall || !env.vsGetBallPoint || !env.vsGetDrawRect || !env.vsResetStack || !env.vsPushScript || !env.vsTorso || !env.vsGetGrabbing || !env.vsGetAdj ||
	    !env.vsConcept || !env.vsComforting || !env.vsCryAbout || !env.vsGotCry || !env.vsWants || !env.vsGotWant)
		return refuse(why, cap, "incomplete environment: a table slot is missing");
	if (!env.offGoalManager || !env.offGoals || !env.offGoalCount || !env.goalStride || env.goalStride > TOKBUF || !env.offTarget || !env.offScript || !env.offTakeFrame || !env.offPullScript || !env.offHoldCount || !env.offAim ||
	    !env.offFrame || !env.offTorsoLink || !env.offState || !env.offLocoNear || !env.offFudgers || !env.fudgerSize)
		return refuse(why, cap, "incomplete environment: a field's place is missing");
	if (env.nearPx != 0 && (env.nearPx < 101 || env.nearPx > 200)) return refuse(why, cap, "bring_handoff_near_px %d is out of range: 101..200, or 0 (as the game: %d)", env.nearPx, env.stockNear);
	if (env.reachPx < 0 || env.farPx < env.reachPx || env.farPx > 1000) return refuse(why, cap, "bring_handoff_reach_px %d / bring_handoff_far_px %d: 0 or more, the second no smaller than the first, at most 1000", env.reachPx, env.farPx);
	if (env.stretchMs > 10000 || env.giveUpMs < 2000 || env.giveUpMs > 30000 || env.giveUpMs <= env.stretchMs) return refuse(why, cap, "bring_handoff_stretch_ms %u (0..10000) must be under bring_handoff_give_up_s %u (2..30)", env.stretchMs, env.giveUpMs / 1000u);
	g_env = env;
	if (g_env.snatchMs < 2000 || g_env.snatchMs > 30000) g_env.snatchMs = 4000;
	if (g_env.snatchMs < g_env.stretchMs + 2000) g_env.snatchMs = g_env.stretchMs + 2000;
	memset(&g_st, 0, sizeof(g_st)); memset(g_hand, 0, sizeof(g_hand)); g_goal = g_plan = -1; g_idsTried = false;
	memset(&g_planPatch, 0, sizeof(g_planPatch)); memset(&g_statePatch, 0, sizeof(g_statePatch));
	g_planPatch.name = "BabyPlanBringSpriteToSprite::Execute"; g_planPatch.slot = env.planSlotExecute; g_planPatch.expect = env.stockPlanExecute; g_planPatch.replacement = (void *)hk_plan;
	g_statePatch.name = "BabyStateReachOutForCursorHeldSprite::Execute"; g_statePatch.slot = env.stateSlotExecute; g_statePatch.expect = env.stockStateExecute; g_statePatch.replacement = (void *)hk_state;
	pr = patch_slots_install(env.stateVtable, env.stateSlots, &g_statePatch, 1, w, sizeof(w));
	if (pr != PATCH_OK) return refuse(why, cap, "the reach: %s", w);
	pr = patch_slots_install(env.planVtable, env.planSlots, &g_planPatch, 1, w, sizeof(w));
	if (pr != PATCH_OK) { patch_slots_remove(env.stateVtable, env.stateSlots, &g_statePatch, 1); return refuse(why, cap, "the Bring's plan: %s", w); }
	g_installed = g_open = true;
	return true;
}

bool handoff_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "not installed");
	return patch_slots_hold(g_env.planVtable, g_env.planSlots, &g_planPatch, 1, why, cap) && patch_slots_hold(g_env.stateVtable, g_env.stateSlots, &g_statePatch, 1, why, cap);
}

bool handoff_live(void) { return g_installed && g_open; }
int handoff_take_goal(void) { return g_installed ? g_goal : -1; }
void handoff_stats(HandoffStats *out) { *out = g_st; }
void handoff_summary(char *out, unsigned cap)
{
	_snprintf(out, cap, "put-downs for a baby %u: handed over %u (her hand at the toy %u, both arms stretched %u), put down after trying %u (too long %u, one of them left %u, she could not take it %u), not tried %u, the toy taken by somebody %u, "
	          "left over %u; walks ending nearer %u; a cry ended %u, a want %u; snatches %u (the thief had it %u, not %u, not started %u); faults %u",
	          g_st.brings, g_st.taken, g_st.reached, g_st.stretched, g_st.gaveUp + g_st.friendLeft + g_st.takeFailed, g_st.gaveUp, g_st.friendLeft, g_st.takeFailed, g_st.refused + g_st.goalRefused, g_st.toyGone, g_st.lost, g_st.nearer,
	          g_st.gotCry, g_st.gotWant, g_st.snatches, g_st.snatched, g_st.snatchFailed, g_st.snatchRefused, g_st.faults);
	out[cap - 1] = 0;
}

void handoff_remove(void)
{
	if (g_installed) { patch_slots_remove(g_env.planVtable, g_env.planSlots, &g_planPatch, 1); patch_slots_remove(g_env.stateVtable, g_env.stateSlots, &g_statePatch, 1); }
	g_installed = g_open = g_idsTried = false; g_goal = g_plan = -1;
	memset(&g_st, 0, sizeof(g_st)); memset(g_hand, 0, sizeof(g_hand));
}
