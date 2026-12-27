#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "liedown.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define RECS        16
#define CAP_MAX     64
#define TOKBUF      0x200
#define MAX_FAULTS  3
#define LAND_MS     8000u
#define STALE_MS    4000u
#define AWAY_MS     1500u
#define SOON_LO     6000
#define SOON_HI     10000

typedef void (__fastcall *FnThis)(void *self, void *edx);
typedef unsigned (__fastcall *FnAsk)(void *self, void *edx);
typedef void (__fastcall *FnAdd)(void *self, void *edx, const void *token);
typedef void (__fastcall *FnPlay)(void *self, void *edx, int script, void *a, void *b);

enum { BACK = 0, TUMMY = 1 };
static const char *const SIDE[2] = { "back", "tummy" };

struct Rec {
	void    *baby;
	bool     want; unsigned wantAt;
	bool     active;
	bool     begun;
	bool     turn, rolling;
	bool     stirred;
	bool     turnSoon;
	bool     landed;
	bool     spell, down, moved; int spellSide; unsigned spellEnd;
	bool     playing;
	bool     kept;
	int      script;
	int      off;
	unsigned offAt;
	int      side, fails;
	unsigned added, lastRun, endAt;
	unsigned used;
};

static LieDownEnv   g_env;
static LieDownStats g_st;
static Rec          g_rec[RECS];
static unsigned     g_clock;
static bool         g_installed, g_on, g_idsTried;
static int          g_goal = -1, g_plan = -1;
static bool         g_saidOff, g_saidKept, g_saidDown, g_saidRoll[2], g_saidUp, g_saidRefused, g_saidAsleep, g_saidLand;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}
static void *vslot(const void *o, unsigned s) { return (*(void ***)o)[s]; }
static int   state_of(void *b)                { return AT(b, g_env.offState, int); }
static bool  asleep(void *b)                  { return (((FnAsk)vslot(b, g_env.vsAsleep))(b, 0) & 0xFFu) != 0; }
static void  gm_call(void *b, unsigned s)     { void *gm = AT(b, g_env.offGoalManager, void *); if (gm) ((FnThis)vslot(gm, s))(gm, 0); }
static int   draw(int lo, int hi)             { int r = g_env.rand2(lo, hi); return r < lo || r > hi ? lo : r; }

static const char *who(const void *baby, char *out, unsigned cap)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; unsigned i;
	out[0] = 0;
	for (i = 0; i < 16 && 2 * i + 3 <= cap; i++) _snprintf(out + 2 * i, 3, "%02x", g[i]);
	out[cap - 1] = 0;
	return out;
}
static void row(const Rec *r, const char *what, const char *why)
{
	char me[40];
	if (g_env.note) g_env.note("lie_down,%s,what=%s,side=%s,why=%s", who(r->baby, me, sizeof(me)), what, SIDE[r->side], why);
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
static void forget(Rec *r) { void *b = r->baby; unsigned u = r->used; memset(r, 0, sizeof(*r)); r->baby = b; r->used = u; }

static char *our_token(void *baby)
{
	char *gm = AT(baby, g_env.offGoalManager, char *), *q; int c, i, g;
	if (!gm || g_goal < 0) return NULL;
	q = AT(gm, g_env.offGoals, char *); c = AT(gm, g_env.offGoalCount, int);
	if (!q || c < 1) return NULL;
	if (c > CAP_MAX) c = CAP_MAX;
	for (i = 0; i < c; i++, q += g_env.tokSize) {
		g = AT(q, g_env.offTokGoal, int);
		if (g == -1) break;
		if (g == g_goal) return q;
	}
	return NULL;
}
static void drop_goal(void *baby) { char *t = our_token(baby); if (t) AT(t, g_env.offTokStatus, int) = (int)g_env.statusDelete; }

static bool add_goal(void *baby)
{
	__declspec(align(8)) unsigned char buf[TOKBUF]; void *gm = AT(baby, g_env.offGoalManager, void *), *none = *g_env.emptyCell;
	if (!gm) return false;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = g_goal; AT(buf, g_env.offTokPriority, int) = g_env.priority;
		AT(buf, g_env.offTokA, int) = -1; AT(buf, g_env.offTokB, int) = -1; AT(buf, g_env.offTokC, int) = -1;
		if (g_env.linkAssign((char *)buf + g_env.offTokLink1, none) && g_env.linkAssign((char *)buf + g_env.offTokLink2, none)) ((FnAdd)g_env.fnAddGoal)(gm, 0, buf);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	return our_token(baby) != NULL;
}

static bool ours(int script)
{
	int s; unsigned i;
	if (script > 0 && (script == g_env.crawl || script == g_env.belly)) return true;
	for (s = 0; s < 2; s++) {
		if (script == g_env.breath[s] || script == g_env.stir[s] || script == g_env.roll[s]) return true;
		for (i = 0; i < g_env.nIdles[s]; i++) if (script == g_env.idles[s][i]) return true;
	}
	return false;
}
static int each_by_itself(Rec *r)
{
	int d = draw(0, 9), s = r->side; unsigned n = g_env.nIdles[s];
	if (d < 5 || (d < 7 && r->stirred)) { r->stirred = false; return g_env.breath[s]; }
	if (d < 7) { r->stirred = true; return g_env.stir[s]; }
	r->stirred = false;
	return n < 2 || draw(0, 3) != 0 ? g_env.idles[s][0] : g_env.idles[s][1 + draw(0, (int)n - 2)];
}
static int next_script(Rec *r)
{
	int s = r->side, up = g_env.headUp ? g_env.headUp(r->baby) : 0; unsigned now = g_env.now(), n = g_env.nIdles[s];
	if (!up) { r->spell = false; return each_by_itself(r); }
	if (r->spell && r->spellSide != s) r->spell = false;
	if (!r->spell || (int)(now - r->spellEnd) >= 0) {
		bool was = r->spell && r->down;
		if (r->spell && !r->moved && n > 1 && draw(0, 1) != 0) { r->moved = true; r->stirred = false; return g_env.idles[s][1 + draw(0, (int)n - 2)]; }
		r->spell = true; r->moved = r->stirred = false; r->spellSide = s;
		r->down = s == TUMMY ? up == 2 && !was && draw(0, 3) == 0 : draw(0, 3) != 0;
		r->spellEnd = now + (unsigned)(s == TUMMY && r->down ? draw(4000, 9000) : draw(8000, 20000));
	}
	if (!r->down) return g_env.idles[s][0];
	r->stirred = !r->stirred && draw(0, 4) == 0;
	return r->stirred ? g_env.stir[s] : g_env.breath[s];
}
static void play(Rec *r, char *ptok, int script)
{
	g_st.scripts++; r->script = script;
	((FnPlay)vslot(r->baby, g_env.vsPlayScript))(r->baby, 0, script, *g_env.emptyCell, *g_env.emptyCell);
	AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = 0;
}

static bool plays(Rec *r, void *b, int sub)
{
	int s = r->side, at = 0;
	if (!g_env.lyingPlay || r->off > 0 || (r->rolling && sub == 1) || (r->turn && !r->playing)) return false;
	if (sub == 2) at = r->script == g_env.breath[s] || r->script == g_env.stir[s] ? 2 : 1;
	else if (sub == 1 && AT(b, g_env.offAction, int) == g_env.breath[s]) at = 2;
	if (!g_env.lyingPlay(b, s, at)) { r->playing = false; if (g_env.lyingKept && g_env.lyingKept(b)) r->kept = true; return false; }
	if (!r->playing) { r->playing = true; g_st.plays++; }
	return true;
}

static int  crawl_of(void *b) { return (((FnAsk)vslot(b, g_env.vsAbleCrawl))(b, 0) & 0xFFu) != 0 ? g_env.crawl : g_env.belly; }
static int  next_off(Rec *r, void *b, unsigned now)
{
	char me[40];
	if (r->off > 0) {
		if (--r->off > 0) return crawl_of(b);
		g_st.offs++;
		if (!g_saidOff) { g_saidOff = true; if (g_env.log) g_env.log("lie down: baby %s crawled off from her tummy, in the game's own crawl (script %Xh; lie_down_crawl_off; said once a run; counted after)", who(b, me, sizeof(me)), crawl_of(b)); }
		return -1;
	}
	if (!g_env.crawlOff || r->side != TUMMY) return 0;
	if (!r->offAt) { r->offAt = now + (unsigned)draw(SOON_LO, SOON_HI); return 0; }
	if ((int)(now - r->offAt) < 0) return 0;
	r->off = draw(2, 4);
	return crawl_of(b);
}

static void plan_step(void *b, char *ptok)
{
	Rec *r = rec_of(b, false); unsigned now = g_env.now(); int sub, go; char me[40];
	if (!r || !r->active) { gm_call(b, g_env.gmSlotPlanFail); return; }
	if (r->begun && now - r->lastRun > STALE_MS) {
		g_st.cut++; row(r, "up", "something else took over"); forget(r); gm_call(b, g_env.gmSlotPlanFail); return;
	}
	if (!r->begun) {
		if (r->turnSoon && r->landed) { r->turnSoon = false; r->turn = true; }
		r->begun = true; r->endAt = now + (unsigned)draw((int)(g_env.stayMs / 2), (int)(g_env.stayMs + g_env.stayMs / 2)); g_st.downs++;
		if (!g_saidDown) { g_saidDown = true; if (g_env.log) g_env.log("lie down: baby %s was put on the floor with shift held: she lies down on her %s, %s, for %u s (lie_down_any_age; said once a run; counted after)", who(b, me, sizeof(me)), SIDE[r->side], r->landed ? "straight from the hand" : "by the game's own way from sitting", (r->endAt - now) / 1000u); }
		row(r, "down", r->landed ? "laid down, straight from the hand" : "laid down");
	}
	else if (r->turnSoon) { r->turnSoon = false; r->turn = true; }
	r->lastRun = now;
	if (AT(ptok, g_env.offPlanState, int) == 0) { AT(ptok, g_env.offPlanState, int) = 1; sub = 0; }
	else sub = AT(ptok, g_env.offPlanStep, int) & 3;
	if (sub != 3 && plays(r, b, sub)) {
		r->fails = 0; r->rolling = r->stirred = false;
		if (sub != 1) play(r, ptok, g_env.breath[r->side]);
		return;
	}
	if (sub == 1 && !(r->turn && !r->rolling && ours(AT(b, g_env.offAction, int)))) { r->fails = 0; return; }
	if (sub == 3 && ++r->fails >= 5) { row(r, "up", "a lying script could not be played"); forget(r); gm_call(b, g_env.gmSlotPlanFail); return; }
	r->rolling = false;
	if (r->turn) {
		r->turn = r->kept = false; r->side = r->side == BACK ? TUMMY : BACK; r->rolling = true; r->stirred = false; r->off = 0; r->offAt = 0;
		row(r, "turning", "the roll begins");
		play(r, ptok, g_env.roll[r->side]);
		return;
	}
	if (r->kept) {
		r->kept = false; g_st.kept++;
		if (!g_saidKept) { g_saidKept = true; if (g_env.log) g_env.log("lie down: baby %s goes with the toy in her hand: she %s (lie_down_keep_toy; said once a run; counted after)", who(b, me, sizeof(me)), g_env.crawlOff && r->side == TUMMY ? "crawls off" : "gets up when she has something to do"); }
		if (!g_env.crawlOff || r->side != TUMMY) { row(r, "up", "she goes with her toy"); forget(r); gm_call(b, g_env.gmSlotPlanSuccess); return; }
		r->offAt = now ? now : 1;
	}
	if ((go = next_off(r, b, now)) != 0) {
		r->spell = false;
		if (go > 0) { play(r, ptok, go); return; }
		row(r, "up", "crawled off"); forget(r); gm_call(b, g_env.gmSlotPlanSuccess);
		return;
	}
	if ((int)(now - r->endAt) >= 0) {
		g_st.done++;
		if (!g_saidUp) { g_saidUp = true; if (g_env.log) g_env.log("lie down: baby %s has lain long enough (lie_down_s): she gets up when she has something to do (said once a run; counted after)", who(b, me, sizeof(me))); }
		row(r, "up", "her time was up"); forget(r);
		gm_call(b, g_env.gmSlotPlanSuccess);
		return;
	}
	play(r, ptok, next_script(r));
}

static void fault(const char *where, unsigned code, void *baby)
{
	Rec *r = rec_of(baby, false);
	g_st.faults++;
	if (r) forget(r);
	if (g_env.log) g_env.log("lie down: exception 0x%08X in %s (%u so far)", code, where, g_st.faults);
	if (g_st.faults >= MAX_FAULTS && g_on) { g_on = false; if (g_env.log) g_env.log("lie down: OFF for the rest of this session (three faults): shift held lays only infants down"); }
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
		else if (st == 3 || st == 4) AT(tok, g_env.offTokStatus, int) = (int)g_env.statusDelete;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}
void *liedown_goal_exec(void) { return (void *)goal_exec; }
void *liedown_plan_exec(void) { return (void *)plan_exec; }

void liedown_put_down(void *baby, bool floor, bool shift)
{
	Rec *r; unsigned code = 0;
	if (!g_on || !baby) return;
	__try {
		r = rec_of(baby, false);
		if (r && r->active) { g_st.lifted++; row(r, "up", "put down again"); drop_goal(baby); forget(r); }
		else if (r) r->want = r->landed = r->turnSoon = false;
		if (!floor || !shift || g_env.isInfant(baby)) return;
		r = rec_of(baby, true);
		r->want = true; r->wantAt = g_env.now(); r->side = g_env.layBack ? BACK : TUMMY; r->landed = false; g_st.asked++;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the put-down", code, baby); }
}

static bool keep_down(Rec *r, void *baby, int id)
{
	int st = state_of(baby); char me[40];
	if (!r || !r->landed || r->side != BACK || !(r->want || (r->active && !r->begun)) || g_env.now() - r->wantAt > LAND_MS) return false;
	if (id <= 0 || id == g_env.landLie || id == g_env.landSit || ours(id) || st == g_env.stateHeld || st == g_env.stateLanding || st == g_env.stateHandsIn || g_env.isInfant(baby) || asleep(baby)) return false;
	g_st.keptDown++;
	if (g_env.note) g_env.note("lie_down,%s,what=kept_down,side=%s,why=she lies and her goal has not begun,script=%Xh,state=%d", who(baby, me, sizeof(me)), SIDE[r->side], id, st);
	return true;
}
static int land(void *baby, int id)
{
	Rec *r; char me[40];
	if (!g_env.landLie) return id;
	r = rec_of(baby, false);
	if (id != g_env.landSit) return keep_down(r, baby, id) ? g_env.breath[BACK] : id;
	if (!r || !r->want || r->side != BACK || g_env.now() - r->wantAt > LAND_MS || g_env.isInfant(baby) || asleep(baby)) return id;
	if (!r->landed) g_st.straight++;
	r->landed = true;
	if (!g_saidLand) { g_saidLand = true; if (g_env.log) g_env.log("lie down: baby %s comes out of the hand onto her back (script %Xh instead of %Xh, which would sit her down first; lie_down_straight; said once a run; counted after)", who(baby, me, sizeof(me)), g_env.landLie, id); }
	return g_env.landLie;
}
int liedown_land(void *baby, int id)
{
	int to = id;
	if (!g_on || !baby) return id;
	__try { to = land(baby, id); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; to = id; }
	return to;
}

static int lies(void *baby)
{
	Rec *r = rec_of(baby, false);
	if (!r || !r->active || !r->begun || g_env.now() - r->lastRun > AWAY_MS || g_env.isInfant(baby)) return 0;
	return r->rolling || r->turn || r->turnSoon ? 2 : 1;
}
static bool settles(void *baby)
{
	Rec *r = rec_of(baby, false);
	return r && !g_env.isInfant(baby) && ((r->want && g_env.now() - r->wantAt <= LAND_MS) || (r->active && !r->begun));
}
bool liedown_settles(void *baby)
{
	bool yes = false;
	if (!g_on || !baby) return false;
	__try { yes = settles(baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; yes = false; }
	return yes;
}
int liedown_lies(void *baby)
{
	int k = 0;
	if (!g_on || !baby) return 0;
	__try { k = lies(baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; k = 0; }
	return k;
}
bool liedown_laid(void *baby)
{
	Rec *r; bool yes = false;
	if (!g_on || !baby) return false;
	__try { r = rec_of(baby, false); yes = (lies(baby) != 0 && r->off <= 0) || (r && r->landed && (r->want || (r->active && !r->begun)) && !g_env.isInfant(baby)); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; yes = false; }
	return yes;
}
int liedown_turn(void *baby)
{
	Rec *r; int k, to; char me[40];
	if (!g_on || !baby) return -1;
	if (!(k = liedown_lies(baby)) && liedown_settles(baby)) {
		r = rec_of(baby, false);
		if (r->turnSoon) { g_st.rollsBusy++; return -1; }
		r->turnSoon = true; to = r->side == BACK ? TUMMY : BACK; g_st.rolls[to]++;
		if (g_env.note) g_env.note("lie_down,%s,what=roll,side=%s,why=shift+right-click on her way down", who(baby, me, sizeof(me)), SIDE[to]);
		return to;
	}
	if (!k) return -1;
	if (k == 2) { g_st.rollsBusy++; return -1; }
	r = rec_of(baby, false);
	to = r->side == BACK ? TUMMY : BACK; r->turn = true;
	if (r->playing && g_env.lyingStop) g_env.lyingStop(baby);
	if ((int)(r->endAt - g_env.now()) < (int)(g_env.stayMs / 2)) r->endAt = g_env.now() + g_env.stayMs / 2;
	g_st.rolls[to]++;
	if (!g_saidRoll[to]) { g_saidRoll[to] = true; if (g_env.log) g_env.log("lie down: shift+right-click on baby %s: she rolls onto her %s, the game's own roll (script %Xh; said once a run for each side; counted after)", who(baby, me, sizeof(me)), SIDE[to], g_env.roll[to]); }
	if (g_env.note) g_env.note("lie_down,%s,what=roll,side=%s,why=shift+right-click", who(baby, me, sizeof(me)), SIDE[to]);
	return to;
}

static void tick(void *b)
{
	Rec *r = rec_of(b, false); int st; unsigned now; char me[40];
	if (!r || (!r->want && !r->active)) return;
	now = g_env.now(); st = state_of(b);
	if (r->active) {
		if (st == g_env.stateHeld) { g_st.lifted++; row(r, "up", "picked up"); drop_goal(b); forget(r); return; }
		if (now - (r->begun ? r->lastRun : r->added) > STALE_MS) { g_st.cut++; row(r, "up", r->begun ? "something else took over" : "something else came first"); drop_goal(b); forget(r); }
		return;
	}
	if (now - r->wantAt > LAND_MS || (st == g_env.stateHeld && now - r->wantAt > 500u)) { g_st.late++; r->want = r->landed = r->turnSoon = false; return; }
	if (st == g_env.stateHeld || st == g_env.stateLanding || st == g_env.stateHandsIn) return;
	r->want = false;
	if (g_env.isInfant(b)) return;
	if (asleep(b)) {
		g_st.asleep++;
		if (!g_saidAsleep) { g_saidAsleep = true; if (g_env.log) g_env.log("lie down: baby %s was put down with shift held, asleep: she sleeps on as she is (said once a run; counted after)", who(b, me, sizeof(me))); }
		return;
	}
	r->active = true; r->begun = r->turn = r->rolling = r->stirred = false; r->off = 0; r->offAt = 0; r->added = r->lastRun = now;
	if (add_goal(b)) { g_st.added++; return; }
	if (r->active) {
		g_st.refused++;
		if (!g_saidRefused) { g_saidRefused = true; if (g_env.log) g_env.log("lie down: the game did not take the goal for baby %s: she does not lie down this time (said once a run; counted after)", who(b, me, sizeof(me))); }
		forget(r);
	}
}

void liedown_tick(void *baby)
{
	unsigned code = 0; char why[300] = "";
	if (!g_on || !baby) return;
	if (!g_idsTried) {
		g_idsTried = true;
		if (g_env.resolveIds(&g_goal, &g_plan, why, sizeof(why)) != 0 || g_goal < 0 || g_plan < 0) {
			g_goal = g_plan = -1; g_on = false;
			if (g_env.log) g_env.log("lie down: OFF for this session: %s", why[0] ? why : "its goal could not be registered");
			return;
		}
	}
	__try { tick(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the tick", code, baby); }
}

bool liedown_install(const LieDownEnv &env, char *why, unsigned cap)
{
	int s; unsigned i;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.isInfant || !env.emptyCell || !env.resolveIds || !env.linkAssign || !env.now || !env.rand2) return refuse(why, cap, "a question, a list or a function was not given");
	if (!env.offState || !env.offAction || !env.offGuid || !env.vsAsleep || !env.vsPlayScript || env.stateHeld <= 0 || env.stateLanding <= 0 || env.stateHandsIn <= 0) return refuse(why, cap, "a field, a slot or a state of the baby's was not given");
	if (!env.offGoalManager || !env.offGoals || !env.offGoalCount || env.tokSize < 4 || env.tokSize > TOKBUF || !env.offTokGoal || !env.offTokPriority || !env.offTokStatus || !env.offTokPlanId || !env.offTokLink1 || !env.offTokLink2
	    || !env.offTokA || !env.offTokB || !env.offTokC || !env.fnTokenCtor || !env.fnTokenDtor || !env.fnAddGoal || !env.offPlanState || !env.offPlanStep || !env.gmSlotPlanSuccess || !env.gmSlotPlanFail)
		return refuse(why, cap, "the goal token, the plan token or the goal manager was not given (a token of %u bytes; room for %u)", env.tokSize, (unsigned)TOKBUF);
	if (env.priority < 1 || env.priority > 99) return refuse(why, cap, "the priority %d is not from 1 to 99", env.priority);
	for (s = 0; s < 2; s++) {
		if (!env.idles[s] || !env.nIdles[s] || env.nIdles[s] > LIEDOWN_SCRIPTS || env.breath[s] <= 0 || env.stir[s] <= 0 || env.roll[s] <= 0) return refuse(why, cap, "her %s's scripts were not given", SIDE[s]);
		for (i = 0; i < env.nIdles[s]; i++) if (env.idles[s][i] <= 0) return refuse(why, cap, "her %s's idle %u is script %d", SIDE[s], i, env.idles[s][i]);
	}
	if (env.landLie < 0 || env.landSit < 0 || (env.landLie && !env.landSit)) return refuse(why, cap, "the way from the hand onto her back was given without the one it stands for");
	if (env.lyingKept && !env.lyingPlay) return refuse(why, cap, "she keeps a toy she played with, but she does not play");
	if (!env.lyingPlay != !env.lyingStop) return refuse(why, cap, "she plays lying down: one of its two questions was not given");
	if (env.crawlOff && (env.crawl <= 0 || env.belly <= 0 || !env.vsAbleCrawl)) return refuse(why, cap, "she crawls off from her tummy: a crawl, or the question which one, was not given");
	if (env.stayMs < 5000u || env.stayMs > 3600000u) return refuse(why, cap, "how long she stays down (%u ms) is out of range", env.stayMs);
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0; g_goal = g_plan = -1; g_idsTried = false;
	g_saidKept = g_saidOff = g_saidDown = g_saidRoll[0] = g_saidRoll[1] = g_saidUp = g_saidRefused = g_saidAsleep = g_saidLand = false;
	g_installed = g_on = true;
	return true;
}
void liedown_remove(void) { g_installed = g_on = g_idsTried = false; g_goal = g_plan = -1; memset(g_rec, 0, sizeof(g_rec)); }
bool liedown_live(void)   { return g_on; }
void liedown_stats(LieDownStats *out) { if (out) *out = g_st; }

void liedown_summary(char *out, unsigned cap)
{
	if (!out || !cap) return;
	_snprintf(out, cap, "lie down: %u laid down with shift held (%u straight from the hand, %u scripts that would have sat her up again not played, %u asleep, %u not landed in time, %u goals added, %u not taken), %u lay down, %u scripts played, %u played with a toy lying there; rolled onto her back %u, onto her tummy %u (%u while still rolling); "
	          "got up: %u her time was up, %u crawled off, %u of all kept her toy, %u picked up, %u something else took over; faults %u",
	          g_st.asked, g_st.straight, g_st.keptDown, g_st.asleep, g_st.late, g_st.added, g_st.refused, g_st.downs, g_st.scripts, g_st.plays, g_st.rolls[BACK], g_st.rolls[TUMMY], g_st.rollsBusy, g_st.done, g_st.offs, g_st.kept, g_st.lifted, g_st.cut, g_st.faults);
	out[cap - 1] = 0;
}
