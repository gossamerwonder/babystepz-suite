#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "walkstage.h"

#pragma intrinsic(_ReturnAddress)

typedef int  (__fastcall *FnFilter)(void *self, void *edx, void *chr, unsigned ctx, unsigned ev,
                                    unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8);
typedef void (__fastcall *FnExec)(void *self, void *edx, void *chr, int enter, int exit);
typedef int  (__fastcall *FnGet)(void *self, void *edx, int skill);
typedef void (__fastcall *FnSet)(void *self, void *edx, int skill, int stage);
typedef int  (__fastcall *FnHelp)(void *self, void *edx);

static WalkStageEnv    g_env;
static void           *g_origFilter = NULL, *g_origExec = NULL, *g_origHelp = NULL;
static SlotPatch       g_gatePatch, g_stepPatch, g_helpPatch;
static bool            g_gateOn = false, g_execOn = false, g_helpOn = false;
static WalkStageStats  g_st;

#define WS_BABIES 16u
struct Seen {
	const void   *self;
	unsigned char guid[16];
	bool          used;
	int           stage;
	bool          heldSeen;
	bool          lowered;
	unsigned      loweredLogged;
};
static Seen g_seen[WS_BABIES];

#define WS_DAYS 32u
struct DayRec {
	bool          used;
	unsigned char guid[16];
	int           spentOn;
	int           spentTo;
};
static DayRec g_days[WS_DAYS];

static unsigned       g_execDepth = 0;
static const void    *g_outerChr = NULL;
static int            g_outerBefore = -1;

static unsigned       g_riseNo = 0;
static const void    *g_riseOf = NULL;

static void fault(void)
{
	if (g_st.faults++ == 0 && g_env.log)
		g_env.log("walk stage: a read faulted (first time; counted from here on); the game's own function still ran");
}

static void hexbytes(const unsigned char *b, unsigned n, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0;
	for (i = 0; i < n && o + 3 < cap; i++) { out[o++] = D[b[i] >> 4]; out[o++] = D[b[i] & 15]; }
	out[o] = 0;
}

#define WS_STOCK_FIRST 7
#define WS_STOCK_LAST  8

static unsigned idx(int stage) { return stage < 0 ? 0u : stage > 9 ? 9u : (unsigned)stage; }

static int stage_of(void *chr)
{
	return ((FnGet)(*(void ***)chr)[g_env.slotGetStage])(chr, 0, g_env.skill);
}

static bool roll(int pct)
{
	if (pct >= 100) return true;
	if (pct <= 0)   return false;
	return (int)(g_env.random() % 100u) < pct;
}

static int rate_for(int stage)
{
	if (stage <= g_env.stepFrom) return g_env.rateLow;
	if (stage == 7) return g_env.rate7;
	if (stage == 8) return g_env.rate8;
	return g_env.rate9;
}

static Seen *track(void *chr)
{
	unsigned i, free_ = WS_BABIES; const unsigned char *guid = (const unsigned char *)chr + g_env.offGuid;
	for (i = 0; i < WS_BABIES; i++) {
		if (g_seen[i].used && g_seen[i].self == chr) {
			if (!memcmp(g_seen[i].guid, guid, 16)) return &g_seen[i];
			g_seen[i].used = false;
		}
		if (!g_seen[i].used && free_ == WS_BABIES) free_ = i;
	}
	if (free_ == WS_BABIES) return NULL;
	memset(&g_seen[free_], 0, sizeof(g_seen[free_]));
	g_seen[free_].used = true; g_seen[free_].self = chr; memcpy(g_seen[free_].guid, guid, 16); g_seen[free_].stage = -1;
	g_st.babies++;
	return &g_seen[free_];
}

static int age_of(void *chr)
{
	const unsigned char *info = *(const unsigned char * const *)((const unsigned char *)chr + g_env.offInfo);
	if (!info) return -1;
	return *(const int *)(info + g_env.offAge);
}

static DayRec *day_rec(void *chr, int age)
{
	unsigned i, free_ = WS_DAYS; const unsigned char *guid = (const unsigned char *)chr + g_env.offGuid; char me[40];
	for (i = 0; i < WS_DAYS; i++) {
		if (g_days[i].used && !memcmp(g_days[i].guid, guid, 16)) return &g_days[i];
		if (!g_days[i].used && free_ == WS_DAYS) free_ = i;
	}
	if (free_ == WS_DAYS) { g_st.capNoRoom++; return NULL; }
	g_days[free_].used = true; memcpy(g_days[free_].guid, guid, 16); g_days[free_].spentOn = age; g_days[free_].spentTo = -1;
	g_st.dayFirstSeen++;
	hexbytes(guid, 16, me, sizeof(me));
	if (g_env.note) g_env.note("walk_stage_day,%s,day=%d,first_seen=1", me, age);
	if (g_env.log && g_st.dayFirstSeen <= 12 && stage_of(chr) >= g_env.stepFrom)
		g_env.log("walk stage: baby %s first seen on day %d of play: her next stage up waits for day %d (the game counts a new day ten minutes into a day's "
		          "play; nothing saved says whether she went up earlier on this one, e.g. before the game was started again)", me, age, age + 1);
	return &g_days[free_];
}

static bool day_open(void *chr, int to, int *ageOut)
{
	int age = age_of(chr); DayRec *r;
	if (ageOut) *ageOut = age;
	if (age < 0) { g_st.capUnread++; return false; }
	r = day_rec(chr, age);
	if (!r) return false;
	return r->spentOn != age || (r->spentTo >= 0 && r->spentTo == to);
}

static void day_spend(void *chr, int from, int to, const char *rule)
{
	int age = age_of(chr); DayRec *r; char me[40];
	if (age < 0) { g_st.capUnread++; return; }
	r = day_rec(chr, age);
	if (!r || (r->spentOn == age && r->spentTo == to)) return;
	r->spentOn = age; r->spentTo = to;
	g_st.daySpent++;
	hexbytes(r->guid, 16, me, sizeof(me));
	if (g_env.note) g_env.note("walk_stage_day,%s,day=%d,from=%d,to=%d,rule=%s", me, age, from, to, rule);
	if (g_env.log) g_env.log("walk stage: baby %s went up %d -> %d on day %d of play (%s): her next stage up waits for day %d", me, from, to, age, rule, age + 1);
}

void walkstage_tick(void *baby)
{
	if (!g_execOn || !g_env.dayCap || !baby) return;
	__try { int age = age_of(baby); if (age >= 0) day_rec(baby, age); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

static void see(void *chr, int stage, bool ours, const char *rule)
{
	Seen *s = track(chr); char me[40];
	if (!s) return;
	hexbytes(s->guid, 16, me, sizeof(me));
	if (s->stage < 0) {
		s->stage = stage;
		if (g_env.log) g_env.log("walk stage: baby %s first seen at stage %d (%s)", me, stage, rule);
		return;
	}
	if (s->stage != stage) {
		int was = s->stage;
		s->stage = stage;
		if (!ours) g_st.stockRises++;
		if (g_env.log) g_env.log("walk stage: baby %s: stage %d -> %d (%s)", me, was, stage, rule);
		if (g_env.note) g_env.note("walk_stage,%s,from=%d,to=%d,rule=%s", me, was, stage, rule);
		if (g_env.dayCap && stage > was && g_execDepth == 0) day_spend(chr, was, stage, ours ? "Babystepz's climb" : "a rise of the game's own, or an edit");
	}
}

static void gate(void *chr, int *r)
{
	int stage = stage_of(chr), pct; unsigned i = idx(stage);
	see(chr, stage, false, "seen at goal 38");
	g_st.filterPassed++;
	pct = rate_for(stage);
	if (roll(pct)) { g_st.passedBy[i]++; return; }
	g_st.refusedBy[i]++;
	*r = 0;
}

static int __fastcall hk_filter(void *self, void *edx, void *chr, unsigned ctx, unsigned ev,
                                unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8)
{
	int r;
	(void)edx;
	g_st.filterCalls++;
	r = ((FnFilter)g_origFilter)(self, 0, chr, ctx, ev, a3, a4, a5, a6, a7, a8);
	if (r != 0 && chr && (int)ctx == g_env.ctxSpontaneous) {
		__try { gate(chr, &r); }
		__except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	return r;
}

static int *eff_of(void *chr) { return (int *)((unsigned char *)chr + g_env.offEffStage); }

static void put_back(Seen *s, void *chr, int stage)
{
	if (*eff_of(chr) == g_env.helpAs) *eff_of(chr) = stage;
	s->lowered = false; g_st.restored++;
}

static void after_help(void *chr)
{
	Seen *s = track(chr); int stage; bool held; char me[40];
	if (!s) return;
	g_st.helpCalls++;
	held = *((const unsigned char *)chr + g_env.offHeld) != 0;
	if (held) s->heldSeen = true;
	if (!g_env.help) return;
	stage = stage_of(chr);
	if (stage != g_env.helpStage) return;
	if (held) {
		if (*eff_of(chr) != stage) return;
		*eff_of(chr) = g_env.helpAs; s->lowered = true; g_st.lowered++;
		hexbytes(s->guid, 16, me, sizeof(me));
		if (g_env.note) g_env.note("walk_stage_help,%s,stage=%d,held=1,effective=%d->%d", me, stage, stage, g_env.helpAs);
		if (g_env.log && s->loweredLogged++ < 3)
			g_env.log("walk stage: baby %s at stage %d is held by a hand: her first steps wait for no hand, so this session she acts as stage %d until it lets go", me, stage, g_env.helpAs);
	} else if (s->lowered) {
		put_back(s, chr, stage);
		hexbytes(s->guid, 16, me, sizeof(me));
		if (g_env.note) g_env.note("walk_stage_help,%s,stage=%d,held=0,effective=%d->%d", me, stage, g_env.helpAs, stage);
	}
}

static int __fastcall hk_help(void *self, void *edx)
{
	const void *ra = _ReturnAddress();
	int r;
	(void)edx;
	r = ((FnHelp)g_origHelp)(self, 0);
	if (self && ra == g_env.helpReturn) {
		__try { after_help(self); }
		__except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	return r;
}

static void on_begin(void *chr)
{
	Seen *s = track(chr);
	if (!s) return;
	s->heldSeen = false; s->lowered = false;
	see(chr, stage_of(chr), false, "seen at the start of a walk session");
}

static void after_exit(void *chr, int stage, int flagHeld)
{
	Seen *s = track(chr); bool held = flagHeld != 0 || (s && s->heldSeen); int pct;
	g_st.exitsBy[idx(stage)]++;
	if (held) g_st.heldSessions++;
	if (s) { s->heldSeen = false; if (s->lowered) put_back(s, chr, stage); }
	see(chr, stage, false, "seen at the end of a walk session");
	if (!g_env.step) return;
	if (stage < g_env.stepFrom || stage > 8) return;
	if (g_env.dayCap) {
		bool pending = g_execDepth > 0 && g_outerChr == chr && g_outerBefore >= 0 && g_outerBefore != stage;
		int age = -1;
		if (pending || !day_open(chr, stage + 1, &age)) {
			char me[40];
			g_st.capHeld++; g_st.capHeldBy[stage]++; if (pending) g_st.capPending++;
			hexbytes((const unsigned char *)chr + g_env.offGuid, 16, me, sizeof(me));
			if (g_env.note) g_env.note("walk_stage_day_cap,%s,stage=%d,day=%d,rule=W2,why=%s", me, stage, age, pending ? "the_game_raised_her_in_this_call" : "day_spent");
			return;
		}
	}
	g_st.rolls++; g_st.rollsBy[stage]++;
	pct = held ? g_env.stepHeld[stage] : g_env.stepUnheld[stage];
	if (!roll(pct)) return;
	((FnSet)(*(void ***)chr)[g_env.slotSetStage])(chr, 0, g_env.skill, stage + 1);
	if (stage_of(chr) != stage + 1) { g_st.setFailed++; return; }
	g_st.rises++; g_st.risesBy[stage]++;
	g_riseNo++; g_riseOf = chr;
	{
		char rule[96];
		_snprintf(rule, sizeof(rule), "W2: a walk session ended, %s", held ? "a hand held her" : "no hand");
		rule[sizeof(rule) - 1] = 0;
		see(chr, stage + 1, true, rule);
		if (g_env.dayCap) day_spend(chr, stage, stage + 1, "Babystepz's climb");
	}
}

static void stock_brake(void *chr, int before, bool oursInside)
{
	int after, age = -1; bool undo; char me[40]; Seen *s;
	if (oursInside) return;
	if (before < WS_STOCK_FIRST || before > WS_STOCK_LAST) {
		if (g_env.dayCap && before >= 0 && (after = stage_of(chr)) > before) day_spend(chr, before, after, "a rise inside the walk state, not the game's stumble rise");
		return;
	}
	after = stage_of(chr);
	if (after != before + 1) {
		if (g_env.dayCap && after > before) day_spend(chr, before, after, "a rise of more than one inside the walk state");
		return;
	}
	g_st.stockSeen++;
	s = track(chr);
	hexbytes(s ? s->guid : (const unsigned char *)chr + g_env.offGuid, 16, me, sizeof(me));
	if (g_env.dayCap && !day_open(chr, after, &age)) {
		((FnSet)(*(void ***)chr)[g_env.slotSetStage])(chr, 0, g_env.skill, before);
		if (stage_of(chr) != before) {
			g_st.setFailed++;
			if (g_env.log && g_st.setFailed <= 3) g_env.log("walk stage: baby %s: the game's own rise %d -> %d could NOT be put back (the stage reads %d after the write); it stands", me, before, after, stage_of(chr));
			if (g_env.note) g_env.note("walk_stage_stock,%s,from=%d,to=%d,undo_pct=%d,result=could_not_undo_day_spent", me, before, after, g_env.stockUndoPct);
			see(chr, stage_of(chr), false, "the game's own rise, which could not be put back");
			return;
		}
		g_st.capUndone++;
		if (g_env.note) g_env.note("walk_stage_stock,%s,from=%d,to=%d,undo_pct=%d,result=undone_day_spent,day=%d", me, before, after, g_env.stockUndoPct, age);
		if (g_env.log && g_st.capUndone <= 3)
			g_env.log("walk stage: baby %s: the game's own rise %d -> %d was put back: day %d of play is spent (one stage a day); she stays at stage %d", me, before, after, age, before);
		if (s) s->stage = before;
		return;
	}
	undo = roll(g_env.stockUndoPct);
	if (!undo) {
		g_st.stockKept++;
		if (g_env.note) g_env.note("walk_stage_stock,%s,from=%d,to=%d,undo_pct=%d,result=kept", me, before, after, g_env.stockUndoPct);
		if (g_env.log && g_st.stockKept <= 3)
			g_env.log("walk stage: baby %s: the game's own rise %d -> %d is KEPT (the brake puts back %d%% of them)", me, before, after, g_env.stockUndoPct);
		see(chr, after, false, "the game's own rise, kept by the brake");
		if (g_env.dayCap) day_spend(chr, before, after, "the game's own rise, kept by the brake");
		return;
	}
	((FnSet)(*(void ***)chr)[g_env.slotSetStage])(chr, 0, g_env.skill, before);
	if (stage_of(chr) != before) {
		g_st.setFailed++;
		if (g_env.log && g_st.setFailed <= 3) g_env.log("walk stage: baby %s: the game's own rise %d -> %d could NOT be put back (the stage reads %d after the write); it stands", me, before, after, stage_of(chr));
		if (g_env.note) g_env.note("walk_stage_stock,%s,from=%d,to=%d,undo_pct=%d,result=could_not_undo", me, before, after, g_env.stockUndoPct);
		see(chr, stage_of(chr), false, "the game's own rise, the brake could not put it back");
		return;
	}
	g_st.stockUndone++;
	if (g_env.note) g_env.note("walk_stage_stock,%s,from=%d,to=%d,undo_pct=%d,result=undone", me, before, after, g_env.stockUndoPct);
	if (g_env.log && g_st.stockUndone <= 3)
		g_env.log("walk stage: baby %s: the game's own rise %d -> %d was put back (the brake puts back %d%% of them); she stays at stage %d", me, before, after, g_env.stockUndoPct, before);
}

static void __fastcall hk_exec(void *self, void *edx, void *chr, int enter, int exit)
{
	int stage = -1, held = 0, before = -1; bool end = (exit & 0xFF) != 0, begin = (enter & 0xFF) != 0, brake = g_env.stockUndoPct > 0 || g_env.dayCap;
	unsigned riseNo = g_riseNo; bool outer = g_execDepth == 0;
	(void)edx;
	g_st.execCalls++;
	if (end && chr) g_st.exits++;
	if (chr && (end || brake)) {
		__try { before = stage_of(chr); if (end) held = *((const unsigned char *)chr + g_env.offHeld) != 0; }
		__except (EXCEPTION_EXECUTE_HANDLER) { fault(); before = -1; }
	}
	if (end) stage = before;
	if (outer) { g_outerChr = chr; g_outerBefore = before; }
	g_execDepth++;
	((FnExec)g_origExec)(self, 0, chr, enter, exit);
	g_execDepth--;
	if (outer) { g_outerChr = NULL; g_outerBefore = -1; }
	if (brake && chr && before >= 0) {
		__try { stock_brake(chr, before, g_riseNo != riseNo && g_riseOf == chr); }
		__except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	if (begin && chr) {
		__try { on_begin(chr); }
		__except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	if (end && chr && stage >= 0) {
		__try { after_exit(chr, stage, held); }
		__except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static bool pct_ok(int p) { return p >= 0 && p <= 100; }

bool walkstage_install(const WalkStageEnv &env, char *why, unsigned cap)
{
	PatchResult r; int st;
	bool brake = env.stockUndoPct > 0, execNeeded = env.step || env.help || brake || env.dayCap;
	if (g_gateOn || g_execOn || g_helpOn) return refuse(why, cap, "already installed");
	if (env.stockUndoPct < 0 || env.stockUndoPct > 100) return refuse(why, cap, "the stock-rise brake's percentage %d is not from 0 to 100", env.stockUndoPct);
	if (!env.gate && !env.step && !env.help && !brake && !env.dayCap) return refuse(why, cap, "none of the five parts is on (the gate, the climb, the unassisted first steps, the stock-rise brake, one stage a day)");
	if (env.dayCap && (!env.offInfo || !env.offAge)) return refuse(why, cap, "one stage a day needs the offsets of her PetzInfo and of her age in it");
	if (!env.random || !env.log) return refuse(why, cap, "no random source or no log");
	if (!env.slotGetStage || !env.slotSetStage || env.skill < 0 || env.skill > 3) return refuse(why, cap, "the stage slots or the skill (%d) are not set", env.skill);
	if (!env.offGuid) return refuse(why, cap, "no GUID offset");
	if (env.gate) {
		if (!env.goalVtable || !env.stockFilter || env.slotFilter >= env.goalSlots) return refuse(why, cap, "incomplete environment: Filter's table, its stock body or its slot is missing");
		if (!pct_ok(env.rateLow) || !pct_ok(env.rate7) || !pct_ok(env.rate8) || !pct_ok(env.rate9)) return refuse(why, cap, "a pick rate is not a percentage from 0 to 100 (%d, %d, %d, %d)", env.rateLow, env.rate7, env.rate8, env.rate9);
		if (env.minStage < 0 || env.minStage > 9) return refuse(why, cap, "the stock lower bound %d is not a stage", env.minStage);
	}
	if (execNeeded) {
		if (!env.stateVtable || !env.stockExec || env.slotExec >= env.stateSlots) return refuse(why, cap, "incomplete environment: the walk state's table, its stock Execute or its slot is missing");
		if (!env.offHeld) return refuse(why, cap, "no hand-flag offset");
	}
	if (env.step) {
		if (env.stepFrom < 1 || env.stepFrom > 8) return refuse(why, cap, "the climb's starting stage %d must be 1 to 8 (it writes stage + 1, and a stage is at most 9)", env.stepFrom);
		for (st = env.stepFrom; st <= 8; st++)
			if (!pct_ok(env.stepUnheld[st]) || !pct_ok(env.stepHeld[st]))
				return refuse(why, cap, "a climb chance for stage %d is not a percentage from 0 to 100 (%d unheld, %d held)", st, env.stepUnheld[st], env.stepHeld[st]);
	}
	if (env.help) {
		if (!env.babyVtable || !env.stockHelp || env.slotHelp >= env.babySlots) return refuse(why, cap, "incomplete environment: the baby's table, the stock HandleBeingHelpedToStand or its slot is missing");
		if (!env.helpReturn) return refuse(why, cap, "no return address for the walk state's call of HandleBeingHelpedToStand (without it the hook could not tell the walk state's call from any other)");
		if (!env.offEffStage) return refuse(why, cap, "no offset for the session's effective stage");
		if (env.helpStage < 1 || env.helpStage > 9 || env.helpAs < 0 || env.helpAs >= env.helpStage) return refuse(why, cap, "W6's stages are wrong: she acts as %d while a hand holds a stage-%d baby (the first must be lower than the second)", env.helpAs, env.helpStage);
	}
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_seen, 0, sizeof(g_seen)); memset(g_days, 0, sizeof(g_days));
	g_execDepth = 0; g_outerChr = NULL; g_outerBefore = -1;
	g_origFilter = g_origExec = g_origHelp = NULL;
	if (env.gate) {
		g_gatePatch.name = "BabyGoalTryToStandAndWalk::Filter"; g_gatePatch.slot = env.slotFilter; g_gatePatch.expect = env.stockFilter;
		g_gatePatch.replacement = (void *)hk_filter; g_gatePatch.savedOrig = &g_origFilter;
		r = patch_slots_install(env.goalVtable, env.goalSlots, &g_gatePatch, 1, why, cap);
		if (r != PATCH_OK) return false;
		g_gateOn = true;
	}
	if (execNeeded) {
		g_stepPatch.name = "BabyStateTryToWalk::Execute"; g_stepPatch.slot = env.slotExec; g_stepPatch.expect = env.stockExec;
		g_stepPatch.replacement = (void *)hk_exec; g_stepPatch.savedOrig = &g_origExec;
		r = patch_slots_install(env.stateVtable, env.stateSlots, &g_stepPatch, 1, why, cap);
		if (r != PATCH_OK) {
			if (g_gateOn) { patch_slots_remove(env.goalVtable, env.goalSlots, &g_gatePatch, 1); g_gateOn = false; }
			return false;
		}
		g_execOn = true;
	}
	if (env.help) {
		g_helpPatch.name = "BabySprite::HandleBeingHelpedToStand"; g_helpPatch.slot = env.slotHelp; g_helpPatch.expect = env.stockHelp;
		g_helpPatch.replacement = (void *)hk_help; g_helpPatch.savedOrig = &g_origHelp;
		r = patch_slots_install(env.babyVtable, env.babySlots, &g_helpPatch, 1, why, cap);
		if (r != PATCH_OK) {
			if (g_execOn) { patch_slots_remove(env.stateVtable, env.stateSlots, &g_stepPatch, 1); g_execOn = false; }
			if (g_gateOn) { patch_slots_remove(env.goalVtable, env.goalSlots, &g_gatePatch, 1); g_gateOn = false; }
			return false;
		}
		g_helpOn = true;
	}
	return true;
}

bool walkstage_holds(char *why, unsigned cap)
{
	if (!g_gateOn && !g_execOn && !g_helpOn) return refuse(why, cap, "not installed");
	if (g_gateOn && !patch_slots_hold(g_env.goalVtable, g_env.goalSlots, &g_gatePatch, 1, why, cap)) return false;
	if (g_execOn && !patch_slots_hold(g_env.stateVtable, g_env.stateSlots, &g_stepPatch, 1, why, cap)) return false;
	if (g_helpOn && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, &g_helpPatch, 1, why, cap)) return false;
	return true;
}

void walkstage_stats(WalkStageStats *s) { *s = g_st; }

void walkstage_summary(char *out, unsigned cap)
{
	unsigned o = 0, s; int k;
	if (!cap) return;
	out[0] = 0;
	k = _snprintf(out, cap, "gate %s: %u Filter calls, %u passed by the game in context %d;", g_gateOn ? "ON" : "off", g_st.filterCalls, g_st.filterPassed, g_env.ctxSpontaneous);
	if (k < 0) { out[cap - 1] = 0; return; }
	o = (unsigned)k;
	for (s = 0; s < 10 && o < cap; s++) {
		if (!g_st.passedBy[s] && !g_st.refusedBy[s]) continue;
		k = _snprintf(out + o, cap - o, " stage %u kept %u / refused %u;", s, g_st.passedBy[s], g_st.refusedBy[s]);
		if (k < 0 || (unsigned)k >= cap - o) { out[cap - 1] = 0; return; }
		o += (unsigned)k;
	}
	k = _snprintf(out + o, cap - o, " step %s: %u walk sessions ended (%u at stage %d, %u with a hand seen), %u rolls, %u rises (6 to 7: %u of %u, 7 to 8: %u of %u, 8 to 9: %u of %u), %u write(s) not read back; %u stage change(s) the game made;"
	                                " first steps unassisted %s: %u hand check(s) in the walk state, %u time(s) a stage-8 baby was lowered to stage %d, %u put back; %u babies; %u faults",
	              g_execOn && g_env.step ? "ON" : "off", g_st.exits, g_st.exitsBy[idx(g_env.stepFrom)], g_env.stepFrom, g_st.heldSessions, g_st.rolls, g_st.rises,
	              g_st.risesBy[6], g_st.rollsBy[6], g_st.risesBy[7], g_st.rollsBy[7], g_st.risesBy[8], g_st.rollsBy[8], g_st.setFailed, g_st.stockRises,
	              g_helpOn ? "ON" : "off", g_st.helpCalls, g_st.lowered, g_env.helpAs, g_st.restored, g_st.babies, g_st.faults);
	out[cap - 1] = 0;
	if (k > 0 && (unsigned)k < cap - o) {
		o += (unsigned)k;
		k = _snprintf(out + o, cap - o, "; stock-rise brake %s (%d%% of the game's own rises put back): %u seen, %u kept, %u put back",
		              g_execOn && g_env.stockUndoPct > 0 ? "ON" : "off", g_env.stockUndoPct, g_st.stockSeen, g_st.stockKept, g_st.stockUndone);
		out[cap - 1] = 0;
		if (k > 0 && (unsigned)k < cap - o) {
			o += (unsigned)k;
			_snprintf(out + o, cap - o, "; one stage a day %s: %u babies first seen (their day counted as spent), %u days spent by a rise, %u climb rolls not made (%u of them the game had just raised her), %u of the game's rises put back, %u ages unread, %u without room",
			          g_execOn && g_env.dayCap ? "ON" : "off", g_st.dayFirstSeen, g_st.daySpent, g_st.capHeld, g_st.capPending, g_st.capUndone, g_st.capUnread, g_st.capNoRoom);
			out[cap - 1] = 0;
		}
	}
}

void walkstage_remove(void)
{
	if (g_gateOn) patch_slots_remove(g_env.goalVtable, g_env.goalSlots, &g_gatePatch, 1);
	if (g_execOn) patch_slots_remove(g_env.stateVtable, g_env.stateSlots, &g_stepPatch, 1);
	if (g_helpOn) patch_slots_remove(g_env.babyVtable, g_env.babySlots, &g_helpPatch, 1);
	g_gateOn = g_execOn = g_helpOn = false;
	memset(g_seen, 0, sizeof(g_seen)); memset(g_days, 0, sizeof(g_days));
	g_execDepth = 0; g_outerChr = NULL; g_outerBefore = -1;
}
