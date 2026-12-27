#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "patch.h"
#include "reach.h"

#pragma intrinsic(_ReturnAddress)

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void          (__fastcall *AddGoalFn)(void *self, void *edx, const void *token);
typedef unsigned char (__fastcall *PercentFn)(const void *self, void *edx, int n);
typedef unsigned char (__fastcall *FnIsBaby)(void *self, void *);
typedef const void   *(__cdecl    *GetGoalFn)(int index);

static ReachEnv   g_env;
static ReachStats g_st;
static bool       g_installed, g_on, g_decline, g_reapproach, g_bring, g_seated;
static void      *g_origAdd, *g_origPercent;
static SlotPatch  g_gmPatch[1], g_pcPatch[1];
static int        g_lastMood;
static bool       g_lastHad;

#define BP          10000
#define NAMES       128
#define LOG_FIRST   5u

struct NameCache { const char *name; bool tried; };
static NameCache g_names[NAMES];

#define HOLDS       64
struct Hold { const void *gm, *s1, *s2; int goal; unsigned until; bool used; };
static Hold g_holds[HOLDS];

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void label(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static unsigned addr(const void *p) { return g_env.rebase ? g_env.rebase(p) : (unsigned)(UINT_PTR)p; }

static void sprite_label(const void *s, char *out, unsigned cap)
{
	if (!s || (g_env.emptyCell && s == *g_env.emptyCell)) { out[0] = '-'; out[1] = 0; return; }
	label(s, out, cap);
}

static bool hold_running(const void *gm, int goal, const void *s1, const void *s2, unsigned now)
{
	unsigned i; bool hit = false;
	for (i = 0; i < HOLDS; i++) {
		Hold &h = g_holds[i];
		if (!h.used) continue;
		if ((int)(h.until - now) <= 0) { h.used = false; continue; }
		if (h.gm == gm && h.goal == goal && h.s1 == s1 && h.s2 == s2) hit = true;
	}
	return hit;
}

static void hold_start(const void *gm, int goal, const void *s1, const void *s2, unsigned now, unsigned ms)
{
	unsigned i, k = HOLDS; int least = 0;
	for (i = 0; i < HOLDS; i++) if (!g_holds[i].used) { k = i; break; }
	if (k == HOLDS) {
		for (i = 0; i < HOLDS; i++) {
			int left = (int)(g_holds[i].until - now);
			if (k == HOLDS || left < least) { k = i; least = left; }
		}
		g_st.holdsReplaced++;
	}
	g_holds[k].gm = gm; g_holds[k].goal = goal; g_holds[k].s1 = s1; g_holds[k].s2 = s2;
	g_holds[k].until = now + ms; g_holds[k].used = true;
	g_st.holds++; g_st.holdMs += ms;
}

static unsigned hold_for(int mood)
{
	unsigned bad = mood >= 0 ? 0u : mood < -100 ? 100u : (unsigned)-mood;
	return g_env.holdMinMs + (g_env.holdMaxMs - g_env.holdMinMs) * bad / 100u;
}

static const char *goal_name(int index)
{
	const void *goal;
	if (index < 0 || index >= NAMES) {
		goal = ((GetGoalFn)g_env.getGoal)(index);
		return goal && AT(goal, g_env.offGoalIndex, int) == index ? AT(goal, g_env.offGoalName, const char *) : NULL;
	}
	if (!g_names[index].tried) {
		g_names[index].tried = true;
		goal = ((GetGoalFn)g_env.getGoal)(index);
		g_names[index].name = goal && AT(goal, g_env.offGoalIndex, int) == index ? AT(goal, g_env.offGoalName, const char *) : NULL;
	}
	return g_names[index].name;
}

static void fault(const char *where, unsigned code)
{
	g_on = false; g_st.faults++;
	if (g_env.log) g_env.log("reach: exception 0x%08X in %s; the mood's reach (declining ready-made play goals, the re-approach roll) is OFF for the rest of this session", code, where);
	if (g_env.note) g_env.note("fault,,piece=reach,code=%08X,note=reach off for this session (in %s)", code, where);
}

static bool decide_add(void *gm, const void *token, const void *ra)
{
	int pri, idx, bp = 0; unsigned i, now = 0, holdMs = 0; void *owner; const void *s1, *s2; const char *name; MoodParts mp; bool declined = false;
	g_st.adds++;
	if (ra == g_env.todoReturn) { g_st.todo++; return false; }
	pri = AT(token, g_env.offTokenPriority, int);
	if (pri != g_env.ownPriority) { g_st.otherPriority++; return false; }
	for (i = 0; i < 3; i++) if (g_env.greetReturn[i] && ra == g_env.greetReturn[i]) { g_st.greetings++; return false; }
	owner = AT(gm, g_env.offOwner, void *);
	if (!owner || !((FnIsBaby)(*(void ***)owner)[g_env.vslotIsBaby])(owner, 0) || AT(owner, g_env.offBabyGoalManager, void *) != gm) {
		g_st.notBaby++; return false;
	}
	idx = AT(token, g_env.offTokenGoal, int);
	name = goal_name(idx);
	if (!name) { g_st.unknownGoal++; return false; }
	if (g_env.group(name) != 1) { g_st.notPlay++; return false; }
	if (!g_env.live()) { g_st.noMood++; return false; }
	s1 = AT(token, g_env.offTokenSprite1, const void *); s2 = AT(token, g_env.offTokenSprite2, const void *);
	if (g_env.holdMinMs) {
		now = g_env.now();
		if (hold_running(gm, idx, s1, s2, now)) { g_st.held++; return true; }
	}
	if (!g_env.moodOf(owner, true, &mp)) { g_st.noMood++; return false; }
	g_st.asked++;
	if (mp.mood >= 0) g_st.happy++;
	else {
		g_st.unhappy++;
		bp = -mp.mood * g_env.maxShift * 2;
		if (bp > BP) bp = BP;
		declined = (int)(g_env.random() % BP) < bp;
		if (declined) {
			g_st.declined++;
			if (g_env.holdMinMs) { holdMs = hold_for(mp.mood); hold_start(gm, idx, s1, s2, now, holdMs); }
		}
	}
	if (g_env.note) {
		char me[40], a[40], b[40];
		label(owner, me, sizeof(me)); sprite_label(s1, a, sizeof(a)); sprite_label(s2, b, sizeof(b));
		g_env.note("mood_decline,%s,goal=%s,index=%d,priority=%d,mood=%d,needy=%d,chance_pct=%d.%02d,result=%s,caller=%08X,sprite1=%s,sprite2=%s,hold_ms=%u",
		           me, name, idx, pri, mp.mood, mp.needy ? 1 : 0, bp / 100, bp % 100, declined ? "declined" : "taken", addr(ra), a, b, holdMs);
	}
	if (declined && g_env.log && g_st.declined <= LOG_FIRST) {
		char me[40], hold[48];
		label(owner, me, sizeof(me));
		if (holdMs) _snprintf(hold, sizeof(hold) - 1, " and holds it for %u.%u s", holdMs / 1000, holdMs % 1000 / 100); else strcpy(hold, "");
		hold[sizeof(hold) - 1] = 0;
		g_env.log("reach: baby %s turned down %s (priority %d) at a mood of %d (a %d.%02d%% chance)%s%s", me, name, pri, mp.mood, bp / 100, bp % 100, hold,
		          g_st.declined == LOG_FIRST ? " (the first 5 are logged here; the trace has every one)" : "");
	}
	return declined;
}

static bool declines(void *gm, const void *token, const void *ra)
{
	unsigned code = 0; bool d = false;
	__try { d = decide_add(gm, token, ra); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the decline (GoalManager slot 4)", code); d = false; }
	return d;
}

static bool bring_drops(void *gm, const void *token)
{
	unsigned code = 0; void *owner = NULL; bool ok = false, d;
	g_st.bringAdds++;
	__try {
		owner = AT(gm, g_env.offOwner, void *);
		ok = owner && ((FnIsBaby)(*(void ***)owner)[g_env.vslotIsBaby])(owner, 0) && AT(owner, g_env.offBabyGoalManager, void *) == gm;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("Bring's add (GoalManager slot 4)", code); return false; }
	if (!ok) { g_st.bringNotBaby++; return false; }
	d = g_env.onBringAdd(owner, (void *)token);
	if (d) g_st.bringDropped++;
	return d;
}

static bool seated_add(void *gm, const void *token, const void *ra, bool answerSite)
{
	unsigned code = 0; void *owner = NULL; bool ok = false, d;
	__try {
		owner = AT(gm, g_env.offOwner, void *);
		ok = owner && ((FnIsBaby)(*(void ***)owner)[g_env.vslotIsBaby])(owner, 0) && AT(owner, g_env.offBabyGoalManager, void *) == gm;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a seated baby's add (GoalManager slot 4)", code); return false; }
	if (!ok) return false;
	g_st.seatedAsked++;
	d = g_env.onSeatedAdd(owner, gm, (void *)token, ra, answerSite);
	if (d) g_st.seatedHandled++;
	return d;
}

static bool answer_site(const void *ra)
{
	unsigned k;
	for (k = 0; k < 5; k++) if (ra == g_env.seatedAnswerReturn[k]) return true;
	return false;
}

static void __fastcall hk_add(void *self, void *edx, const void *token)
{
	const void *ra = _ReturnAddress();
	if (g_on && g_seated && ra == g_env.bringReturn && seated_add(self, token, ra, false)) return;
	if (g_on && g_bring && ra == g_env.bringReturn && bring_drops(self, token)) return;
	if (g_on && g_decline && declines(self, token, ra)) return;
	if (g_on && g_seated && answer_site(ra) && seated_add(self, token, ra, true)) return;
	((AddGoalFn)g_origAdd)(self, edx, token);
}

static int roll_inner(const void *self, int n)
{
	MoodParts mp; int base, bp, r; bool pass, extra;
	g_st.rolls++;
	g_lastHad = false; g_lastMood = 0;
	if (!g_env.live() || !g_env.moodOf((void *)self, true, &mp)) { g_st.rollsStock++; return -1; }
	g_lastHad = true; g_lastMood = mp.mood;
	if (mp.mood <= 0 || n <= 0 || n >= g_env.percentBase) { g_st.rollsStock++; return -1; }
	base = n * BP / g_env.percentBase;
	bp = (int)((long long)base * (5000 + mp.mood * g_env.maxShift) / 5000);
	if (bp > BP) bp = BP;
	r = (int)(g_env.random() % BP);
	pass = r < bp; extra = pass && r >= base;
	g_st.rollsRaised++; g_st.raisedBp += bp;
	if (pass) g_st.raisedPasses++;
	if (extra) g_st.extraPasses++;
	if (pass && g_env.note) {
		char me[40];
		label(self, me, sizeof(me));
		g_env.note("mood_reapproach,%s,mood=%d,needy=%d,stock_pct=%d,chance_pct=%d.%02d,made_by=memoryz,extra=%d", me, mp.mood, mp.needy ? 1 : 0, n, bp / 100, bp % 100, extra ? 1 : 0);
	}
	if (extra && g_env.log && g_st.extraPasses <= LOG_FIRST) {
		char me[40];
		label(self, me, sizeof(me));
		g_env.log("reach: baby %s goes back to another baby at a mood of %d: the roll passed at %d.%02d%% where the game's own %d%% would have failed%s",
		          me, mp.mood, bp / 100, bp % 100, n, g_st.extraPasses == LOG_FIRST ? " (the first 5 are logged here; the trace has every pass)" : "");
	}
	return pass ? 1 : 0;
}

static int roll_guarded(const void *self, int n)
{
	unsigned code = 0; int v = -1;
	__try { v = roll_inner(self, n); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the re-approach roll (BabySprite slot 229)", code); v = -1; }
	return v;
}

static void stock_pass_line(const void *self, int n)
{
	unsigned code = 0;
	if (!g_env.note) return;
	__try {
		char me[40];
		label(self, me, sizeof(me));
		if (g_lastHad) g_env.note("mood_reapproach,%s,mood=%d,stock_pct=%d,chance_pct=%d.00,made_by=game,extra=0", me, g_lastMood, n, n * 100 / g_env.percentBase);
		else           g_env.note("mood_reapproach,%s,mood=-,stock_pct=%d,chance_pct=%d.00,made_by=game,extra=0", me, n, n * 100 / g_env.percentBase);
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a re-approach line", code); }
}

static unsigned char __fastcall hk_percent(const void *self, void *edx, int n)
{
	unsigned char r; int v;
	if (_ReturnAddress() != g_env.rollReturn || !g_on || !g_reapproach) return ((PercentFn)g_origPercent)(self, edx, n);
	v = roll_guarded(self, n);
	if (v >= 0) return (unsigned char)v;
	r = ((PercentFn)g_origPercent)(self, edx, n);
	if (r) { g_st.stockPasses++; stock_pass_line(self, n); }
	return r;
}

bool reach_install(const ReachEnv &given, char *why, unsigned cap)
{
	PatchResult r; ReachEnv env = given;
	if (g_installed) return refuse(why, cap, "already installed");
	if (env.onSeatedAdd) {
		const char *bad = NULL; unsigned k;
		if (!env.gmVtable || !env.stockAddGoal || !env.bringReturn || !env.offOwner || !env.offBabyGoalManager || !env.vslotIsBaby)
			bad = "AddGoal, Bring's return address, the owner's offset or IsBaby's slot is missing";
		for (k = 0; !bad && k < 5; k++) if (!env.seatedAnswerReturn[k]) bad = "a FaceToFace site's return address is missing";
		if (bad) {
			if (env.log) env.log("mood reach: answer in place REFUSED here, the rest of reach goes on without it: %s", bad);
			env.onSeatedAdd = NULL; memset((void *)env.seatedAnswerReturn, 0, sizeof(env.seatedAnswerReturn));
			if (env.bringOnly && !env.onBringAdd) { env.gmVtable = NULL; env.bringOnly = false; }
		}
	}
	if (!env.gmVtable && !env.babyVtable)
		return refuse(why, cap, given.onSeatedAdd && !env.onSeatedAdd ? "nothing left to install: answer in place was refused (logged), and the decline, the roll and Bring's partner are not given"
		                                                               : "neither part was given (mood_decline=0 and mood_reapproach=0)");
	if (!env.moodOf || !env.group || !env.live || !env.random) return refuse(why, cap, "incomplete environment: M7's calls or the random source are missing");
	if (env.maxShift < 1 || env.maxShift > 25) return refuse(why, cap, "mood_reach_shift=%d: it must be 1..25", env.maxShift);
	if (!env.offGuid) return refuse(why, cap, "an engine offset is missing");
	if (env.bringOnly && (!env.gmVtable || (!env.onBringAdd && !env.onSeatedAdd)))
		return refuse(why, cap, "slot 4 without the decline: the GoalManager table is missing, or neither social's Bring call nor answer in place is given");
	if (env.onBringAdd && (!env.gmVtable || !env.stockAddGoal || !env.bringReturn || !env.offOwner || !env.offBabyGoalManager || !env.vslotIsBaby))
		return refuse(why, cap, "Bring's play partner: AddGoal, Bring's return address, the owner's offset or IsBaby's slot is missing");
	if (env.gmVtable && !env.bringOnly) {
		if (!env.stockAddGoal || !env.todoReturn || !env.getGoal) return refuse(why, cap, "the decline: AddGoal, its to-do-list caller or GetGoal is missing");
		if (!env.offTokenPriority || !env.offTokenGoal || !env.offGoalName || !env.offGoalIndex || !env.offOwner || !env.offBabyGoalManager || !env.vslotIsBaby)
			return refuse(why, cap, "the decline: an engine offset or slot is missing");
		if (env.ownPriority < 1 || env.ownPriority > 100) return refuse(why, cap, "the decline: the baby's own priority %d is not 1..100", env.ownPriority);
		if (!env.offTokenSprite1 || !env.offTokenSprite2 || env.offTokenSprite1 == env.offTokenSprite2)
			return refuse(why, cap, "the decline: the token's two sprite offsets are missing or the same");
		if (env.holdMinMs) {
			if (!env.now) return refuse(why, cap, "the hold: no clock");
			if (env.holdMinMs < 1000 || env.holdMaxMs < env.holdMinMs || env.holdMaxMs > 600000)
				return refuse(why, cap, "the hold: mood_hold_min_s=%u and mood_hold_max_s=%u must be 1 <= min <= max <= 600", env.holdMinMs / 1000, env.holdMaxMs / 1000);
		}
	} else if (env.holdMinMs || env.greetReturn[0] || env.greetReturn[1] || env.greetReturn[2])
		return refuse(why, cap, "the hold and the greeting exemption are parts of the decline, which is not given (mood_decline=0)");
	if (env.babyVtable) {
		if (!env.stockPercent || !env.rollReturn) return refuse(why, cap, "the roll: percentChance or EventBaby's roll site is missing");
		if (env.percentBase < 2 || env.percentBase > BP || BP % env.percentBase) return refuse(why, cap, "the roll: percentChance's base %d does not divide %d", env.percentBase, BP);
	}
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_names, 0, sizeof(g_names)); memset(g_holds, 0, sizeof(g_holds));
	g_origAdd = g_origPercent = NULL; g_lastHad = false; g_lastMood = 0;
	if (env.gmVtable) {
		g_gmPatch[0].name = "GoalManager::AddGoal"; g_gmPatch[0].slot = env.slotAddGoal;
		g_gmPatch[0].expect = env.stockAddGoal;     g_gmPatch[0].replacement = (void *)hk_add; g_gmPatch[0].savedOrig = &g_origAdd;
		r = patch_slots_install(env.gmVtable, env.gmSlots, g_gmPatch, 1, why, cap);
		if (r != PATCH_OK) return false;
	}
	if (env.babyVtable) {
		g_pcPatch[0].name = "AlpoSprite::percentChance (BabySprite's entry)"; g_pcPatch[0].slot = env.slotPercent;
		g_pcPatch[0].expect = env.stockPercent; g_pcPatch[0].replacement = (void *)hk_percent; g_pcPatch[0].savedOrig = &g_origPercent;
		r = patch_slots_install(env.babyVtable, env.babySlots, g_pcPatch, 1, why, cap);
		if (r != PATCH_OK) {
			if (env.gmVtable) patch_slots_remove(env.gmVtable, env.gmSlots, g_gmPatch, 1);
			return false;
		}
	}
	g_installed = g_on = true;
	g_decline = env.gmVtable != NULL && !env.bringOnly; g_reapproach = env.babyVtable != NULL;
	g_bring = env.gmVtable != NULL && env.onBringAdd != NULL;
	g_seated = env.gmVtable != NULL && env.onSeatedAdd != NULL;
	return true;
}

bool reach_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "not installed");
	if (g_env.gmVtable && !patch_slots_hold(g_env.gmVtable, g_env.gmSlots, g_gmPatch, 1, why, cap)) return false;
	if (g_reapproach && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, g_pcPatch, 1, why, cap)) return false;
	return true;
}

bool reach_live(bool *decline, bool *reapproach)
{
	if (decline) *decline = g_installed && g_on && g_decline;
	if (reapproach) *reapproach = g_installed && g_on && g_reapproach;
	return g_installed && g_on;
}

bool reach_bring_live(void) { return g_installed && g_on && g_bring; }
bool reach_seated_live(void) { return g_installed && g_on && g_seated; }
void *reach_saved_add(void) { return g_installed && g_env.gmVtable ? g_origAdd : NULL; }

void reach_stats(ReachStats *out) { *out = g_st; }

void reach_remove(void)
{
	if (!g_installed) return;
	if (g_env.gmVtable) patch_slots_remove(g_env.gmVtable, g_env.gmSlots, g_gmPatch, 1);
	if (g_reapproach) patch_slots_remove(g_env.babyVtable, g_env.babySlots, g_pcPatch, 1);
	g_installed = g_on = g_decline = g_reapproach = g_bring = g_seated = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_names, 0, sizeof(g_names)); memset(g_holds, 0, sizeof(g_holds));
}
