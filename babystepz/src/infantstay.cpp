#include <windows.h>
#include <intrin.h>
#include <string.h>
#include <stdio.h>
#include "infantstay.h"
#include "patch.h"
#include "bytepatch.h"

static InfantStayEnv   g_env;
static bool            g_on = false;
static InfantStayStats g_stats;

static SlotPatch g_loco[1];
static BytePatch g_face[INFANTSTAY_FACES], g_drop[INFANTSTAY_DROPS], g_add, g_voice, g_disc, g_todo, g_empty, g_run;
static const void *g_runCont;
static unsigned g_runHead, g_runTokGoal;
static bool g_runSaid;
static unsigned char *g_todoCont;
static const void *g_updExit;
static unsigned g_updBelow;
static bool g_todoSaid, g_todoNoneSaid, g_emptySaid;
static unsigned char *g_addCont;
static unsigned char *g_voiceCont, *g_discCont;

typedef void (__fastcall *LocoFn)(void *self, void *edx, void *chr, int first, int last);
typedef void *(__fastcall *ActiveFn)(void *gm, void *edx);
typedef void (__fastcall *StatusFn)(void *gm, void *edx, int status);
typedef int  (__fastcall *RotFn)(void *self, void *edx, void *sprite);
typedef void (__fastcall *NewStateFn)(void *self, void *edx, int id);
typedef int  (__fastcall *AdjFn)(void *self, void *edx, int adj);
typedef unsigned (__fastcall *AvailFn)(void *self, void *edx);
typedef unsigned (__fastcall *IsBabyFn)(void *self, void *edx);
typedef unsigned (__fastcall *HeldByCursorFn)(void *self, void *edx, void *sprite);
typedef int  (__fastcall *BioFn)(void *self, void *edx, void *sprite, int which);
typedef void (__fastcall *WantFn)(void *self, void *edx, int concept, int strength);
typedef void (__fastcall *CryFn)(void *self, void *edx, int stage, int concept);

static void lg(const char *fmt, ...)
{
	char t[700]; va_list a;
	if (!g_env.log) return;
	va_start(a, fmt); _vsnprintf(t, sizeof(t), fmt, a); va_end(a); t[sizeof(t) - 1] = 0;
	g_env.log("%s", t);
}
static void nt(const char *fmt, ...)
{
	char t[700]; va_list a;
	if (!g_env.note) return;
	va_start(a, fmt); _vsnprintf(t, sizeof(t), fmt, a); va_end(a); t[sizeof(t) - 1] = 0;
	g_env.note("%s", t);
}
static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a;
	if (!why || !cap) return false;
	va_start(a, fmt); _vsnprintf(why, cap, fmt, a); va_end(a); why[cap - 1] = 0;
	return false;
}
static unsigned now_ms(void) { return g_env.now ? g_env.now() : GetTickCount(); }

static const char *who(const void *baby, char *out, unsigned cap)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid;
	_snprintf(out, cap, "baby %02X%02X%02X%02X-%02X%02X%02X%02X", g[3], g[2], g[1], g[0], g[5], g[4], g[7], g[6]);
	out[cap - 1] = 0;
	return out;
}

static const GoalNeed *g_need[INFANTSTAY_MAX_GOALS];
static int  g_real = -1;
static int  g_count = 0;
static int  g_crib = -1, g_changing = -1;
static int  g_eat = -1, g_suckle = -1;
static int  g_bring = -1;
static int  g_book = -1;
static int  g_throwGoal = -1;
static int  g_highchair = -1, g_couch = -1;
static bool g_seatGoalSaid, g_noSeatSaid, g_seatOddSaid;
static bool g_readGoalSaid, g_readTripSaid, g_noBookSaid;
static bool g_bottleWaitSaid, g_bottleFailSaid, g_hungerSaid;
static bool g_fussSaid, g_rollSaid[2], g_rollTrySaid, g_chairFoodSaid, g_chairBottleSaid;
struct HungerCell { void *baby; unsigned next; unsigned t; unsigned alone, fussNext; bool aloneOn;
                    unsigned offerNext, offerNote;
                    unsigned floorAt, floorTime, floorNeed; };
static HungerCell g_hungry[INFANTSTAY_LIE_BABIES];
static unsigned   g_hungryClock;
static bool g_eatSaid, g_suckleSaid, g_milkSaid, g_medSaid;
static bool g_entryOk = false;
static unsigned g_refusedOnce[INFANTSTAY_MAX_GOALS / 8], g_tripOnce[INFANTSTAY_MAX_GOALS / 8];
static unsigned g_lastNote[INFANTSTAY_MAX_GOALS];
static unsigned g_peopleOnce[INFANTSTAY_MAX_GOALS / 8], g_ownOnce[INFANTSTAY_MAX_GOALS / 8], g_lastPeople[INFANTSTAY_MAX_GOALS];
static bool g_bringSaid, g_praiseSaid, g_noSaid, g_scoldSaid;
static unsigned g_lastScoldNote;
#pragma intrinsic(_ReturnAddress)

static void unknown_names(int count)
{
	const char *n; unsigned k; int i; bool found;
	for (k = 0; (n = goalneeds_name(k)) != NULL; k++) {
		found = false;
		for (i = 0; i < count && !found; i++) { const char *g = g_env.goalName(i); if (g && _stricmp(g, n) == 0) found = true; }
		if (!found) { g_stats.unknownNames++; lg("infant stay: the table of what each goal needs names \"%s\", which is not a goal of the game's registry: that line is not used (goal_needs in the ini adds lines)", n); }
	}
}

static bool lists(void)
{
	int real, count, i; const char *g;
	if (!g_env.goalCount || !g_env.goalName) return false;
	real = g_env.goalCount();
	if (real <= 0) return false;
	if (real == g_real) return true;
	count = real > (int)INFANTSTAY_MAX_GOALS ? (int)INFANTSTAY_MAX_GOALS : real;
	for (i = 0; i < (int)INFANTSTAY_MAX_GOALS; i++) g_need[i] = goalneeds_for(NULL);
	g_crib = g_changing = g_eat = g_suckle = g_bring = g_book = g_highchair = g_couch = g_throwGoal = -1; g_entryOk = false;
	for (i = 0; i < count; i++) {
		g = g_env.goalName(i);
		if (!g) continue;
		g_need[i] = goalneeds_for(g);
		if (!strcmp(g, "inCrib")) g_crib = i;
		if (!strcmp(g, "changingTable")) g_changing = i;
		if (!strcmp(g, "eat")) g_eat = i;
		if (!strcmp(g, "suckleSprite")) g_suckle = i;
		if (!strcmp(g, "bringSpriteToSprite")) g_bring = i;
		if (!strcmp(g, "throwSpriteAtSprite")) g_throwGoal = i;
		if (g_env.bookGoal && !strcmp(g, g_env.bookGoal)) g_book = i;
		if (g_env.highchairGoal && !strcmp(g, g_env.highchairGoal)) g_highchair = i;
		if (g_env.couchGoal && !strcmp(g, g_env.couchGoal)) g_couch = i;
		if (i == g_env.entryGoal && !strcmp(g, "enterPlayscene")) g_entryOk = true;
	}
	unknown_names(count);
	if (!g_entryOk) lg("infant stay: goal %d of the registry is not enterPlayscene, so the room-entry door is left out: an infant comes into a room the stock way", g_env.entryGoal);
	if (g_crib < 0 || g_changing < 0) lg("infant stay: the registry has no %s goal: a drop onto that ledge lands her on the floor", g_crib < 0 ? "inCrib" : "changingTable");
	if (g_env.throwGrab && g_throwGoal < 0) lg("infant stay: the registry has no throwSpriteAtSprite goal: a throw of something that can not be grabbed is drawn as the game draws it (throw_needs_grab)");
	if (g_env.milkOnly && (g_eat < 0 || g_suckle < 0))
		lg("infant stay: the registry has no %s goal: the milk-only door cannot tell food from a drink, so the table's line for that goal decides", g_eat < 0 ? "eat" : "suckleSprite");
	if (real > count) lg("infant stay: the registry has %d goals; only the first %d are looked up in the table (the others need what a goal that is not listed needs)", real, count);
	if (g_env.seats && g_highchair >= 0 && g_highchair != g_env.chairGoalHigh) {
		if (!g_seatOddSaid) { g_seatOddSaid = true; lg("infant stay: the registry's %s goal is %d, but the chair drop adds goal %d for a high chair: an infant put in the high chair lands on the floor (infant_seats)", g_env.highchairGoal, g_highchair, g_env.chairGoalHigh); }
		g_highchair = -1;
	}
	if (g_env.seats && (g_highchair < 0 || g_couch < 0) && !g_noSeatSaid) {
		g_noSeatSaid = true;
		lg("infant stay: the registry has no usable %s goal: an infant put there lands on the floor (infant_seats)", g_highchair < 0 ? "high chair" : "couch");
	}
	if (g_env.readTo && g_book < 0 && !g_noBookSaid) {
		g_noBookSaid = true;
		lg("infant stay: the registry has no %s goal: an infant laid at a book is not read to", g_env.bookGoal ? g_env.bookGoal : "reading");
	}
	g_real = real; g_count = count;
	return true;
}

static const GoalNeed *need_of(int goal) { return goal >= 0 && goal < g_count ? g_need[goal] : goalneeds_for(NULL); }
struct Has { int motor, grasp, speech; };
static Has skills_of(void *baby) { Has h; h.motor = g_env.sk.motor(baby); h.grasp = g_env.sk.grasp(baby); h.speech = g_env.sk.speech(baby); return h; }
static const char *lacks(const Has &h, int goal, bool put) { return goalneeds_lacks(need_of(goal), h.motor, h.grasp, h.speech, put); }

bool infantstay_goal_allowed(int goal) { return lists() && goal >= 0 && goal < g_count && !goalneeds_lacks(g_need[goal], 0, 0, 0, false); }
bool infantstay_trip_allowed(int goal) { return lists() && goal >= 0 && goal < g_count && g_need[goal]->trip <= 0; }
void infantstay_reset_lists(void) { g_real = -1; }

static const char *goal_text(int goal)
{
	const char *g = (goal >= 0 && g_env.goalName) ? g_env.goalName(goal) : NULL;
	return g ? g : "?";
}
static bool first_time(unsigned *bits, int goal)
{
	unsigned i = (unsigned)goal;
	if (goal < 0 || i >= INFANTSTAY_MAX_GOALS) return false;
	if (bits[i / 32] & (1u << (i % 32))) return false;
	bits[i / 32] |= 1u << (i % 32);
	return true;
}

struct Waiter { void *baby; unsigned since; };
static Waiter g_wait[8];

static bool hands_free(void)
{
	void *h1, *h2;
	if (!g_env.hand1 || !g_env.hand2) return false;
	h1 = *g_env.hand1; h2 = *g_env.hand2;
	if (!h1 || !h2) return false;
	if (!(((AvailFn)(*(void ***)h1)[g_env.handSlotAvailable])(h1, NULL) & 0xFF)) return false;
	return (((AvailFn)(*(void ***)h2)[g_env.handSlotAvailable])(h2, NULL) & 0xFF) != 0;
}

static int entry(char *baby)
{
	unsigned t = now_ms(), i, oldest = 0; Waiter *w = NULL; char name[48];
	for (i = 0; i < sizeof(g_wait) / sizeof(g_wait[0]); i++) if (g_wait[i].baby == baby) { w = &g_wait[i]; break; }
	if (!w) {
		g_stats.entries++;
		for (i = 0; i < sizeof(g_wait) / sizeof(g_wait[0]); i++) {
			if (!g_wait[i].baby) { oldest = i; break; }
			if (t - g_wait[i].since > t - g_wait[oldest].since) oldest = i;
		}
		w = &g_wait[oldest]; w->baby = baby; w->since = t;
	}
	if (hands_free()) {
		w->baby = NULL;
		g_stats.entryCarried++;
		lg("infant stay: %s comes into the room: the hands carry her in (state %Xh, as an adopted baby comes in)", who(baby, name, sizeof(name)), (unsigned)g_env.stateHandsIn);
		nt("infant_stay_entry,%s,carried=1", who(baby, name, sizeof(name)) + 5);
		((NewStateFn)g_env.newState)(baby, NULL, g_env.stateHandsIn);
		return 1;
	}
	if (t - w->since >= g_env.entryWaitMs) {
		w->baby = NULL;
		g_stats.entryStock++;
		lg("infant stay: %s waited %u s for the hands to bring her into the room and they stayed busy: she comes in the stock way (infant_entry_wait_s)", who(baby, name, sizeof(name)), g_env.entryWaitMs / 1000);
		nt("infant_stay_entry,%s,carried=0,waited_ms=%u", who(baby, name, sizeof(name)) + 5, t - w->since);
		return 0;
	}
	g_stats.entryWaits++;
	*(int *)(baby + g_env.offEntryCountdown) = 1;
	return 1;
}

static int adj_of(char *s, int adj) { return ((AdjFn)(*(void ***)s)[g_env.slotAdjValue])(s, NULL, adj); }

static int suckle_kind(char *s, int *type, int *flavor)
{
	*type = *flavor = -1;
	if (!s) return 0;
	*type = adj_of(s, g_env.adjType);
	*flavor = adj_of(s, g_env.adjFlavor);
	if (*type == g_env.typeMedicine) return 2;
	return *type == g_env.typeMilkBottle && *flavor == g_env.flavorMilk ? 1 : 0;
}

int infantstay_suckle_kind(void *sprite)
{
	int t, f, r = 0;
	__try { r = suckle_kind((char *)sprite, &t, &f); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = 0; }
	return r;
}

static bool note_due(int goal, unsigned t)
{
	if (goal < 0 || goal >= (int)INFANTSTAY_MAX_GOALS) return false;
	if (g_lastNote[goal] && t - g_lastNote[goal] < 10000) return false;
	g_lastNote[goal] = t ? t : 1;
	return true;
}

typedef int (__fastcall *DrinkFn)(void *self, void *edx, int, int, int, int, int, int, int, int, int);
static SlotPatch g_drink[1];
static void     *g_drinkOrig, *g_calm;
static bool      g_drinkEdgeSaid, g_drinkCrySaid, g_drinkNoSaid, g_drinkYesSaid, g_drinkTellSaid;
enum { DRINK_FAR = 100000 };
static int drink_look(char *baby, char *drink, int event, int **room, bool *cry)
{
	int k, type, flavor;
	*room = NULL; *cry = false;
	if (!g_on || !baby || !drink || event != g_env.eventOffered || drink == *(char **)g_env.emptyCell || !g_env.isInfant(baby)) return 0;
	if (!(k = suckle_kind(drink, &type, &flavor))) return 0;
	*room = g_env.roomRect();
	*cry = k == 2 && *(const int *)(baby + g_env.offCryStage) != -1;
	g_stats.drinkOffers++;
	return k;
}
static void drink_told(char *baby, int kind, const int *room, bool cry, int answer)
{
	char me[48]; const int *r = (const int *)((void *(__fastcall *)(void *, void *))(*(void ***)baby)[g_env.slotRect])(baby, NULL); const char *what = kind == 2 ? "medicine" : "milk";
	bool edge = r && room && (r[0] < room[0] + g_env.drinkEdge || r[2] > room[2] - g_env.drinkEdge || r[3] > room[3] - g_env.drinkEdge);
	if (edge) g_stats.drinkEdge++;
	if (cry) g_stats.drinkCrying++;
	if (!answer) g_stats.drinkNo++; else g_stats.drinkYes++;
	nt("infant_offer_answer,%s,kind=%d,answer=%d,edge=%d,crying=%d", who(baby, me, sizeof(me)) + 5, kind, answer, edge ? 1 : 0, cry ? 1 : 0);
	if (answer && !g_drinkYesSaid) { g_drinkYesSaid = true; lg("infant stay: the infant %s is offered %s and wants it (%d; said once a run; counted after)", who(baby, me, sizeof(me)), what, answer); }
	if (edge && !g_drinkEdgeSaid) { g_drinkEdgeSaid = true; lg("infant stay: the infant %s is offered %s within %d pixels of the edge of the room, where the game gives none: for an infant that does not count (said once a run; counted after)", who(baby, me, sizeof(me)), what, g_env.drinkEdge); }
	if (cry && !g_drinkCrySaid) { g_drinkCrySaid = true; lg("infant stay: the infant %s is offered medicine while she cries for something else, when the game gives none: she may have it (said once a run; counted after)", who(baby, me, sizeof(me))); }
	if (!answer && !g_drinkNoSaid) { g_drinkNoSaid = true; lg("infant stay: the infant %s is offered %s, and the game still says no (said once a run; counted after)", who(baby, me, sizeof(me)), what); }
}
static int __fastcall drink_filter(void *self, void *edx, int baby, int context, int event, int a3, int s1, int s2, int a6, int a7, int a8)
{
	int *room = NULL, was[4] = { 0, 0, 0, 0 }, stage = -1, kind = 0, v = 0; bool cry = false;
	__try { kind = drink_look((char *)baby, s1 ? *(char **)(s1 + 0xC) : NULL, event, &room, &cry); if (kind && room) memcpy(was, room, sizeof(was)); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; kind = 0; }
	if (!kind) return ((DrinkFn)g_drinkOrig)(self, edx, baby, context, event, a3, s1, s2, a6, a7, a8);
	__try {
		if (room) { room[0] = was[0] - DRINK_FAR; room[2] = was[2] + DRINK_FAR; room[3] = was[3] + DRINK_FAR; }
		if (cry) { stage = *(int *)((char *)baby + g_env.offCryStage); *(int *)((char *)baby + g_env.offCryStage) = -1; }
		v = ((DrinkFn)g_drinkOrig)(self, edx, baby, context, event, a3, s1, s2, a6, a7, a8);
	}
	__finally {
		if (room) memcpy(room, was, sizeof(was));
		if (cry) *(int *)((char *)baby + g_env.offCryStage) = stage;
	}
	__try { drink_told((char *)baby, kind, room, cry, v); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
	return v;
}
enum { OFFER_MS = 500, OFFER_PX = 60, OFFER_NOTE_MS = 2000 };
typedef unsigned (__fastcall *AsleepFn)(void *self, void *edx);
static HungerCell *hunger_cell(void *baby);
typedef void (__fastcall *PushFn)(void *self, void *edx, int ev, void *a, void *b);
static void offer_tick(char *baby)
{
	int kind, type, flavor, goal; char *held, *gm, *tok, me[48]; const char *shl; const int *p, *r; bool at; HungerCell *h; unsigned now;
	if (!g_on || !g_drink[0].replacement || !g_env.slotPushEvent || !baby || !g_env.isInfant(baby)) return;
	held = *(char **)g_env.userGrabCell; shl = *(const char **)g_env.shlCell;
	if (!held || !shl || held == *(char **)g_env.emptyCell || *(void ***)held == *(void ***)baby) return;
	now = now_ms(); h = hunger_cell(baby);
	if (h->offerNext && (int)(now - h->offerNext) < 0) return;
	h->offerNext = now + OFFER_MS; if (!h->offerNext) h->offerNext = 1;
	if (!(kind = suckle_kind(held, &type, &flavor))) return;
	p = (const int *)(shl + g_env.offPoint); r = (const int *)((void *(__fastcall *)(void *, void *))(*(void ***)baby)[g_env.slotRect])(baby, NULL);
	if (!r) return;
	at = p[0] >= r[0] - OFFER_PX && p[0] < r[2] + OFFER_PX && p[1] >= r[1] - OFFER_PX && p[1] < r[3] + OFFER_PX;
	gm = *(char **)(baby + g_env.offBabyGm);
	tok = gm ? (char *)((ActiveFn)(*(void ***)gm)[g_env.gmSlotActive])(gm, NULL) : NULL;
	goal = tok ? *(const int *)(tok + g_env.offTokGoal) : -1;
	if (!h->offerNote || (int)(now - h->offerNote) >= 0) {
		h->offerNote = now + OFFER_NOTE_MS; if (!h->offerNote) h->offerNote = 1;
		nt("infant_offer,%s,kind=%d,at_her=%d,hand=%d/%d,her=%d/%d/%d/%d,goal=%d,state=%d,cry=%d", who(baby, me, sizeof(me)) + 5, kind, at ? 1 : 0, p[0], p[1], r[0], r[1], r[2], r[3], goal,
		   *(const int *)(baby + g_env.offBabyState), *(const int *)(baby + g_env.offCryStage));
	}
	if (!at || (goal >= 0 && lists() && goal == g_suckle) || (((AsleepFn)(*(void ***)baby)[g_env.slotAsleep])(baby, NULL) & 0xFFu)) return;
	g_stats.drinkTold++;
	if (!g_drinkTellSaid) { g_drinkTellSaid = true; lg("infant stay: the infant %s is told of the %s in your hand (the game's own event %Xh, which other babies near her keep from her; said once a run; counted after)", who(baby, me, sizeof(me)), kind == 2 ? "medicine" : "milk", (unsigned)g_env.eventOffered); }
	((PushFn)(*(void ***)baby)[g_env.slotPushEvent])(baby, NULL, g_env.eventOffered, held, *g_env.cursorCell);
}
static void calm_tick(char *baby)
{
	if (g_calm != baby) return;
	g_calm = NULL;
	if (!g_on || *(const int *)(baby + g_env.offCryStage) == -1) return;
	((void (__fastcall *)(void *, void *))(*(void ***)baby)[g_env.slotGotCry])(baby, NULL);
	g_stats.drinkCalmed++;
}

static int food(char *baby, char *token, int goal)
{
	char name[48]; int type, flavor, k; char *s; unsigned t = now_ms();
	if (goal == g_suckle) {
		s = *(char **)(token + g_env.offTokSprite);
		k = suckle_kind(s, &type, &flavor);
		if (k == 1) {
			g_stats.milkGiven++;
			if (!g_milkSaid) { g_milkSaid = true; lg("infant stay: %s is given the milk bottle (said once a run; counted after)", who(baby, name, sizeof(name))); }
			return 0;
		}
		if (k == 2) {
			g_stats.medicineGiven++;
			if (g_drink[0].replacement && *(const int *)(baby + g_env.offCryStage) != -1) g_calm = baby;
			if (!g_medSaid) { g_medSaid = true; lg("infant stay: %s is given her medicine (type %d; said once a run; counted after)", who(baby, name, sizeof(name)), type); }
			return 0;
		}
		g_stats.suckleRefused++;
		if (!g_suckleSaid) {
			g_suckleSaid = true;
			lg("infant stay: %s was not given something to suckle of type %d, flavor %d: an infant drinks only from a milk bottle (type %d, flavor %d) and takes her medicine (infant_milk_only; said once a run, counted after)",
			   who(baby, name, sizeof(name)), type, flavor, g_env.typeMilkBottle, g_env.flavorMilk);
		}
		if (note_due(goal, t)) nt("infant_stay_food,%s,goal=suckleSprite,type=%d,flavor=%d,given=0", who(baby, name, sizeof(name)) + 5, type, flavor);
		return 1;
	}
	g_stats.foodRefused++;
	if (!g_eatSaid) { g_eatSaid = true; lg("infant stay: %s was not given food (the Eat goal): an infant drinks only from a milk bottle (infant_milk_only; said once a run, counted after)", who(baby, name, sizeof(name))); }
	if (note_due(goal, t)) nt("infant_stay_food,%s,goal=eat,given=0", who(baby, name, sizeof(name)) + 5);
	return 1;
}

static bool is_baby(char *s)
{
	if (!s || s == *(char **)g_env.emptyCell || (g_env.cursorCell && s == *(char **)g_env.cursorCell)) return false;
	return (((IsBabyFn)(*(void ***)s)[g_env.slotIsBaby])(s, NULL) & 0xFFu) != 0;
}
static char *tok_sprite(char *token, int which) { return *(char **)(token + (which == 1 ? g_env.offTokSprite : g_env.offTokSprite2)); }

static char *baby_named(char *token, char *self, bool infant, int *which)
{
	int k; char *s;
	for (k = 1; k <= 2; k++) {
		s = tok_sprite(token, k);
		if (s && s != self && is_baby(s) && (!infant || g_env.isInfant(s))) { *which = k; return s; }
	}
	return NULL;
}

static bool people_due(int goal, unsigned t)
{
	if (goal < 0 || goal >= (int)INFANTSTAY_MAX_GOALS) return true;
	if (g_lastPeople[goal] && t - g_lastPeople[goal] < 10000u) return false;
	g_lastPeople[goal] = t ? t : 1u;
	return true;
}

static int people_other(char *baby, char *token, int goal)
{
	int which = 0; char *inf, me[48], her[48]; unsigned t;
	if (!(inf = baby_named(token, baby, true, &which))) return 0;
	if (!lists()) return 0;
	t = now_ms();
	if (goal == g_bring && goal >= 0 && which == 2) {
		char *s1 = tok_sprite(token, 1);
		if (!(s1 && s1 != baby && is_baby(s1) && g_env.isInfant(s1))) {
			g_stats.bringsLet++;
			if (!g_bringSaid) { g_bringSaid = true; lg("infant stay: %s may bring the infant %s a toy (Bring, the one goal another baby may have with an infant; said once a run)", who(baby, me, sizeof(me)), who(inf, her, sizeof(her))); }
			if (people_due(goal, t)) nt("infant_people_bring,%s,to=%s", who(baby, me, sizeof(me)) + 5, who(inf, her, sizeof(her)) + 5);
			return 0;
		}
	}
	g_stats.peopleRefused++;
	if (first_time(g_peopleOnce, goal))
		lg("infant stay: %s was not given the goal %s (%d): it names the infant %s (infant_people: no baby plays, greets, follows, hits or takes from an infant; said once a run per goal; counted after)",
		   who(baby, me, sizeof(me)), goal_text(goal), goal, who(inf, her, sizeof(her)));
	if (people_due(goal, t))
		nt("infant_people_refuse,%s,goal=%s,infant=%s,sprite=%d,priority=%d", who(baby, me, sizeof(me)) + 5, goal_text(goal), who(inf, her, sizeof(her)) + 5, which, *(const int *)(token + g_env.offTokPriority));
	return 1;
}

static int people_own(char *baby, char *token, int goal)
{
	int which = 0; char *other, me[48], o[48];
	if (!(other = baby_named(token, baby, false, &which))) return 0;
	g_stats.peopleOwnRefused++;
	if (first_time(g_ownOnce, goal))
		lg("infant stay: the infant %s was not given the goal %s (%d): it names another baby, %s (infant_people; said once a run per goal; counted after)",
		   who(baby, me, sizeof(me)), goal_text(goal), goal, who(other, o, sizeof(o)));
	if (people_due(goal, now_ms()))
		nt("infant_people_own,%s,goal=%s,other=%s,sprite=%d", who(baby, me, sizeof(me)) + 5, goal_text(goal), who(other, o, sizeof(o)) + 5, which);
	return 1;
}

struct WordTok { unsigned d[INFANTSTAY_WORD_BYTES / 4]; };
typedef void (__fastcall *TalkVocFn)(void *self, void *edx, void *voc, int drama);
typedef void (__fastcall *TalkConceptFn)(void *self, void *edx, int concept, int tone, int drama);
typedef void (__fastcall *TalkWordFn)(void *self, void *edx, WordTok word, int tone, int drama);
typedef unsigned (__fastcall *IsSetFn)(const void *tok, void *edx);
typedef void *(__fastcall *HostFn)(const void *self, void *edx);
typedef void (__fastcall *SootheFn)(void *self, void *edx, int by);
typedef int  (__fastcall *GiggleFn)(void *self, void *edx);
typedef void (__fastcall *VocScriptFn)(void *self, void *edx, int script, int drama);
typedef unsigned (__fastcall *AsleepFn)(void *self, void *edx);

static SlotPatch g_talk[INFANTSTAY_TALK_SLOTS];
static void *g_talkOrig[INFANTSTAY_TALK_SLOTS];
struct Heard { void *baby; unsigned t; };
static Heard g_heard[16];
static bool g_talkSaid, g_cryTalkSaid, g_noRoomSaid;

static bool voc_pending(void *baby)
{
	bool r = true;
	__try { r = (((IsSetFn)g_env.fnVocIsSet)((const char *)baby + g_env.offVocToken, NULL) & 0xFFu) != 0; }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = true; }
	return r;
}

static void *room_of(void *s)
{
	int depth; void *a;
	for (depth = 0; s && depth < 4; depth++) {
		if ((a = ((HostFn)g_env.fnInHostArea)(s, NULL)) != NULL) return a;
		s = ((HostFn)g_env.fnInHostAlpo)(s, NULL);
	}
	return NULL;
}

static bool gap_due(Heard *tab, unsigned n, void *baby, unsigned t, unsigned gap)
{
	unsigned i, k = 0;
	for (i = 0; i < n; i++)
		if (tab[i].baby == baby) {
			if (t - tab[i].t < gap) return false;
			tab[i].t = t;
			return true;
		}
	for (i = 0; i < n; i++) {
		if (!tab[i].baby) { k = i; break; }
		if (t - tab[i].t > t - tab[k].t) k = i;
	}
	tab[k].baby = baby; tab[k].t = t;
	return true;
}
static bool talk_due(void *baby, unsigned t) { return gap_due(g_heard, sizeof(g_heard) / sizeof(g_heard[0]), baby, t, g_env.talkGapMs); }

static void hear(char *speaker)
{
	char **list, *s, me[48], her[48]; int n, i; void *room; unsigned t;
	if (!(room = room_of(speaker))) {
		g_stats.talkNoRoom++;
		if (!g_noRoomSaid) { g_noRoomSaid = true; lg("infant stay: %s said something in no room (nothing holding her is in an Area): no infant hears it (said once a run; counted after)", who(speaker, me, sizeof(me))); }
		return;
	}
	list = *(char ***)((const char *)g_env.fastList + g_env.offListData);
	n = *(const int *)((const char *)g_env.fastList + g_env.offListCount);
	if (!list || n <= 0) return;
	if (n > 512) n = 512;
	t = now_ms();
	for (i = 0; i < n; i++) {
		s = list[i];
		if (!s || s == speaker || !is_baby(s) || !g_env.isInfant(s) || room_of(s) != room) continue;
		if (((AsleepFn)(*(void ***)s)[g_env.slotAsleep])(s, NULL) & 0xFFu) { g_stats.talkAsleep++; continue; }
		if (!talk_due(s, t)) { g_stats.talkTooSoon++; continue; }
		((SootheFn)(*(void ***)s)[g_env.slotSoothe])(s, NULL, g_env.sootheBy);
		((VocScriptFn)(*(void ***)s)[g_env.slotVocScript])(s, NULL, ((GiggleFn)(*(void ***)s)[g_env.slotGiggle])(s, NULL), g_env.giggleDrama);
		g_stats.talkAnswered++;
		if (!g_talkSaid) {
			g_talkSaid = true;
			lg("infant stay: the infant %s heard %s talk in her room and is answered as praise answers her: soothed (%d) and a giggle (infant_baby_talk; at most once in %u s for each infant; said once a run; counted after)",
			   who(s, her, sizeof(her)), who(speaker, me, sizeof(me)), g_env.sootheBy, g_env.talkGapMs / 1000u);
		}
		nt("infant_talk,%s,by=%s", who(s, her, sizeof(her)) + 5, who(speaker, me, sizeof(me)) + 5);
	}
}

static void talk_after(char *speaker, bool before, const void *ret)
{
	char me[48];
	if (!g_on || !g_env.babyTalk || !speaker || before || !voc_pending(speaker)) return;
	if (ret == g_env.cryWordRet) {
		g_stats.talkCries++;
		if (!g_cryTalkSaid) { g_cryTalkSaid = true; lg("infant stay: %s asked for a word crying (HandleCrying): a cry is not talk, so no infant answers it (said once a run; counted after)", who(speaker, me, sizeof(me))); }
		return;
	}
	g_stats.talkSaid++;
	hear(speaker);
}

void infantstay_talk_after(void *speaker, bool pendingBefore, const void *ret)
{
	__try { talk_after((char *)speaker, pendingBefore, ret); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

static bool pending_before(void *self) { return !g_on || !g_env.babyTalk || voc_pending(self); }

static void __fastcall talk_voc(void *self, void *edx, void *voc, int drama)
{
	bool before = pending_before(self);
	((TalkVocFn)g_talkOrig[0])(self, edx, voc, drama);
	infantstay_talk_after(self, before, _ReturnAddress());
}

static void __fastcall talk_concept(void *self, void *edx, int concept, int tone, int drama)
{
	bool before = pending_before(self);
	((TalkConceptFn)g_talkOrig[1])(self, edx, concept, tone, drama);
	infantstay_talk_after(self, before, _ReturnAddress());
}

static void __fastcall talk_word(void *self, void *edx, WordTok word, int tone, int drama)
{
	bool before = pending_before(self);
	((TalkWordFn)g_talkOrig[2])(self, edx, word, tone, drama);
	infantstay_talk_after(self, before, _ReturnAddress());
}

typedef void (__fastcall *ThisFn)(void *self, void *edx);
typedef int  (__fastcall *AddEmoFn)(void *self, void *edx, const void *token);
typedef void (__cdecl *PushEventFn)(int ev, void *a, void *b, void *c);
static SlotPatch g_fumble[1];
static void *g_fumbleOrig;
static BytePatch g_angry, g_wiggle;
static void *g_emoCtorAt;
static Heard g_rocked[16];
static bool g_touchSaid, g_joySaid, g_angrySaid, g_rockSaid, g_takeSaid;

static int give_happy(char *baby, void *cause)
{
	__declspec(align(8)) unsigned char buf[0x80];
	void *em = *(void **)(baby + g_env.offEmoMgr); int id = -2, life;
	if (!em) { g_stats.joyRefused++; return -2; }
	life = g_env.rand2(0, 99) < g_env.joyShortPct ? g_env.rand2(g_env.joyShortLo, g_env.joyShortHi) : g_env.rand2(g_env.joyLifeLo, g_env.joyLifeHi);
	((ThisFn)g_env.fnEmoCtor0)(buf, NULL);
	__try {
		*(int *)(buf + g_env.offEmoType) = g_env.emoHappy;
		g_env.linkAssign(buf + g_env.offEmoLink1, cause ? cause : *g_env.emptyCell);
		g_env.linkAssign(buf + g_env.offEmoLink2, *g_env.emptyCell);
		*(int *)(buf + g_env.offEmoPriority) = g_env.joyPriority;
		*(int *)(buf + g_env.offEmoStrength) = g_env.rand2(g_env.joyStrengthLo, g_env.joyStrengthHi);
		*(int *)(buf + g_env.offEmoLife) = life * g_env.joyLifeUnit;
		*(int *)(buf + g_env.offEmoDecay) = g_env.joyDecay;
		id = ((AddEmoFn)(*(void ***)em)[g_env.emSlotAdd])(em, NULL, buf);
	}
	__finally { ((ThisFn)g_env.fnEmoDtor)(buf, NULL); }
	if (id < 0) g_stats.joyRefused++;
	return id;
}

static bool g_youngSaid;
static bool may_hold(char *baby) { return g_env.sk.grasp(baby) >= 2; }
static int steady(int grasp)
{
	int r;
	if (grasp != 3) return -1;
	r = g_env.rand2(0, 99);
	if (r < SKILLS_STEADY_DROP_PCT) { g_stats.steadyDropped++; return 1; }
	g_stats.steadyKept++;
	return 0;
}
static void grip_practice(char *baby, int grasp, bool closes)
{
	if (grasp < 0 || grasp > 2 || (grasp == 2 && !closes)) return;
	g_env.sk.practise(baby, grasp < 2 ? SK_TOUCH : SK_HOLD); g_stats.gripPractice++;
}

static int fumble_decide(char *baby, const void *ret, char *frame)
{
	char me[48]; void *toy; int id = -3, grasp;
	if (!g_on || !baby) return -1;
	grasp = g_env.sk.grasp(baby);
	if (!g_env.isInfant(baby)) return steady(grasp);
	toy = ret == g_env.reachFumbleRet && frame ? *(void **)(frame - g_env.offReachToy) : NULL;
	if (!g_env.touchDrop) { if (toy) grip_practice(baby, grasp, true); return steady(grasp); }
	g_stats.fumbleAsked++;
	if (ret != g_env.reachFumbleRet || !frame) return 1;
	if (g_env.playTakes && toy && g_env.playTakes(baby, toy)) {
		if (grasp >= 2) { g_stats.toysLeft++; nt("infant_play_take,%s", who(baby, me, sizeof(me)) + 5); grip_practice(baby, grasp, true); return steady(grasp); }
		g_stats.tooYoung++;
		if (!g_youngSaid) { g_youngSaid = true; lg("infant stay: the infant %s's hand does not hold a toy yet (grasp %d; from 2 on it can hold a small one, and every touch is practice; said once a run; counted after)", who(baby, me, sizeof(me)), grasp); }
	}
	if (toy) grip_practice(baby, grasp, false);
	g_stats.touches++;
	if (!g_touchSaid) { g_touchSaid = true; lg("infant stay: the infant %s reached for a toy you held out, touched it and let it go (ShouldWeFumbleGrasp answers \"she drops it\" for an infant; infant_touch_drop; said once a run; counted after)", who(baby, me, sizeof(me))); }
	if (g_env.toyJoy) {
		id = give_happy(baby, toy);
		if (id >= 0) {
			g_stats.touchJoys++;
			if (!g_joySaid) { g_joySaid = true; lg("infant stay: the infant %s is happy at the toy she touched: the Happy token a baby who takes it gets (infant_toy_joy; said once a run; counted after)", who(baby, me, sizeof(me))); }
		}
	}
	nt("infant_touch,%s,joy=%d,grasp=%d", who(baby, me, sizeof(me)) + 5, id, grasp);
	return 1;
}

extern "C" int __cdecl infantstay_fumble_decide(void *baby, const void *ret, void *frame)
{
	int r = -1;
	__try { r = fumble_decide((char *)baby, ret, (char *)frame); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = -1; }
	return r;
}

__declspec(naked) static void fumble_slot(void)
{
	__asm {
		pushad
		push  ebp
		push  dword ptr [esp + 36]
		push  ecx
		call  infantstay_fumble_decide
		add   esp, 12
		mov   dword ptr [esp + 28], eax
		popad
		cmp   eax, -1
		je    stock
		ret
	stock:
		jmp   dword ptr [g_fumbleOrig]
	}
}

static int reach_type(char *frame, int type)
{
	char *baby, me[48];
	if (!g_on || !g_env.toyJoy || type != g_env.emoAngry || !frame) return type;
	baby = *(char **)(frame - g_env.offPlanBaby);
	if (!baby || !g_env.isInfant(baby)) return type;
	g_stats.reachAngryHappy++;
	if (!g_angrySaid) { g_angrySaid = true; lg("infant stay: the infant %s was held out a toy for a while and did not get it: she is happy, not cross (the reach plan's Angry token is Happy for an infant; infant_toy_joy; said once a run; counted after)", who(baby, me, sizeof(me))); }
	nt("infant_reach_happy,%s", who(baby, me, sizeof(me)) + 5);
	return g_env.emoHappy;
}

extern "C" int __cdecl infantstay_reach_type(void *frame, int type)
{
	int r = type;
	__try { r = reach_type((char *)frame, type); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = type; }
	return r;
}

__declspec(naked) static void reach_angry_stub(void)
{
	__asm {
		pushad
		push  dword ptr [esp + 36]
		push  ebp
		call  infantstay_reach_type
		add   esp, 8
		mov   dword ptr [esp + 28], eax
		popad
		mov   dword ptr [esp + 4], eax
		jmp   dword ptr [g_emoCtorAt]
	}
}

static void rocked(int ev, char *sprite, void *cursor)
{
	char me[48]; int id;
	if (!g_on || !g_env.rocking || ev != g_env.eventWiggled || !sprite || !is_baby(sprite) || !g_env.isInfant(sprite)) return;
	g_stats.rocks++;
	if (!gap_due(g_rocked, sizeof(g_rocked) / sizeof(g_rocked[0]), sprite, now_ms(), g_env.rockGapMs)) { g_stats.rockTooSoon++; return; }
	id = give_happy(sprite, cursor);
	if (id >= 0) {
		g_stats.rockJoys++;
		if (!g_rockSaid) { g_rockSaid = true; lg("infant stay: the infant %s was rocked in the hand and is happy: the Happy token a baby picked up gets (infant_rocking; at most once in %u s for each infant; said once a run; counted after)", who(sprite, me, sizeof(me)), g_env.rockGapMs / 1000u); }
	}
	nt("infant_rocked,%s,joy=%d", who(sprite, me, sizeof(me)) + 5, id);
}

void infantstay_rocked(int ev, void *sprite, void *cursor)
{
	__try { rocked(ev, (char *)sprite, cursor); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

static void __cdecl rock_push(int ev, void *a, void *b, void *c)
{
	((PushEventFn)g_env.pushEvent)(ev, a, b, c);
	infantstay_rocked(ev, a, b);
}

static SlotPatch g_act[2];

void *infantstay_slot_value(unsigned slot)
{
	void *w;
	if (!g_on) return NULL;
	if (g_talk[0].replacement && (w = patch_replacement_for(g_talk, INFANTSTAY_TALK_SLOTS, slot)) != NULL) return w;
	if (g_act[0].replacement && (w = patch_replacement_for(g_act, 2, slot)) != NULL) return w;
	return g_fumble[0].replacement ? patch_replacement_for(g_fumble, 1, slot) : NULL;
}

static int seat_of(char *baby, int id)
{
	char *p;
	if (!g_env.seats || !lists()) return 0;
	if (id == g_env.stateChairTub && g_highchair >= 0) {
		p = *(char **)(baby + g_env.offDropChair + g_env.offPtrSprite);
		if (p && ((AdjFn)(*(void ***)p)[g_env.slotAdjValue])(p, NULL, g_env.adjType) == g_env.typeHighchair) return 1;
	} else if (id == g_env.stateTableCouch && g_couch >= 0) {
		p = *(char **)(baby + g_env.offDropLedge + g_env.offPtrSprite);
		if (p && *(const int *)(p + g_env.offLedgeGoal) == g_couch) return 2;
	}
	return 0;
}

static bool seat_goal(char *baby, int goal)
{
	int state;
	if (!g_env.seats || goal < 0 || (goal != g_highchair && goal != g_couch)) return false;
	state = *(const int *)(baby + g_env.offBabyState);
	return seat_of(baby, state) == (goal == g_highchair ? 1 : 2);
}

static unsigned g_olderOnce[INFANTSTAY_MAX_GOALS / 8], g_lastOlder[INFANTSTAY_MAX_GOALS];
static int stage_named(const Has &h, const char *skill)        { return !strcmp(skill, "motor") ? h.motor : !strcmp(skill, "grasp") ? h.grasp : h.speech; }
static int needs_named(const GoalNeed *n, const char *skill)   { return !strcmp(skill, "motor") ? n->motor : !strcmp(skill, "grasp") ? n->grasp : n->speech; }

static int older_goal(char *baby, char *token, int goal)
{
	Has h; const char *no; char name[48]; int pri = *(const int *)(token + g_env.offTokPriority); unsigned t;
	if (!g_env.goalSkills || goal < 0 || pri >= INFANTSTAY_FREE_PRIORITY || !lists()) return 0;
	h = skills_of(baby);
	if (!(no = lacks(h, goal, false))) return 0;
	g_stats.olderRefused++;
	if (first_time(g_olderOnce, goal))
		lg("goal skills: %s was not given the goal %s (%d): it needs %s %d and she is at %d (goal_skills; said once a run for each goal; counted after)", who(baby, name, sizeof(name)), goal_text(goal), goal, no, needs_named(need_of(goal), no), stage_named(h, no));
	t = now_ms();
	if (goal >= (int)INFANTSTAY_MAX_GOALS || !g_lastOlder[goal] || t - g_lastOlder[goal] >= 10000u) {
		if (goal < (int)INFANTSTAY_MAX_GOALS) g_lastOlder[goal] = t ? t : 1u;
		nt("goal_skill_refuse,%s,goal=%s,lacks=%s,has=%d,needs=%d,priority=%d", who(baby, name, sizeof(name)) + 5, goal_text(goal), no, stage_named(h, no), needs_named(need_of(goal), no), pri);
	}
	return 1;
}

static int addgoal_decide(char *gm, char *token, const void *ret)
{
	char *baby; int goal; char name[48]; unsigned t; Has h; const char *no;
	if (!g_on || !gm || !token) return 0;
	baby = *(char **)(gm + g_env.offGmOwner);
	if (!baby) return 0;
	if (!g_env.isInfant(baby)) {
		goal = *(const int *)(token + g_env.offTokGoal);
		if (g_env.people && people_other(baby, token, goal)) return 1;
		return older_goal(baby, token, goal);
	}
	goal = *(const int *)(token + g_env.offTokGoal);
	g_stats.goalsAsked++;
	if (!lists()) return 0;
	if (goal == g_env.entryGoal && g_entryOk) return entry(baby);
	if (g_env.smallToys && g_env.takeGoal && goal >= 0 && goal == g_env.takeGoal()) {
		g_stats.takesLet++;
		if (!g_takeSaid) { g_takeSaid = true; lg("infant stay: the infant %s takes a small toy from a friend's hand (the hand-off's takeFromFriend goal is let through; infant_small_toys; said once a run; counted after)", who(baby, name, sizeof(name))); }
		nt("infant_take,%s", who(baby, name, sizeof(name)) + 5);
		return 0;
	}
	if (g_env.playGoal && goal >= 0) {
		int hers = g_env.playGoal();
		bool made = hers >= 0 && goal != hers && g_env.playInstead && g_env.playInstead(baby, token);
		if (made) g_stats.playsInstead++;
		if (made || (hers >= 0 && goal == hers)) {
			g_stats.playsLet++;
			nt("infant_play_goal,%s,given=%d,priority=%d", who(baby, name, sizeof(name)) + 5, made ? 1 : 0, *(const int *)(token + g_env.offTokPriority));
			return 0;
		}
	}
	if (g_env.lieGoal && goal >= 0 && goal == g_env.lieGoal()) {
		g_stats.lieGoalsLet++;
		nt("infant_lying_play_goal,%s,priority=%d", who(baby, name, sizeof(name)) + 5, *(const int *)(token + g_env.offTokPriority));
		return 0;
	}
	h = skills_of(baby);
	if (g_env.readTo && goal >= 0 && goal == g_book && *(const int *)(baby + g_env.offBabyState) == g_env.stateBook && !lacks(h, goal, true)) {
		g_stats.readGoalsLet++;
		if (!g_readGoalSaid) { g_readGoalSaid = true; lg("infant stay: the infant %s was laid at a picture book: her reading goal %s is let through (infant_read_to; on her own she goes to no book; said once a run; counted after)", who(baby, name, sizeof(name)), goal_text(goal)); }
		nt("infant_read_goal,%s", who(baby, name, sizeof(name)) + 5);
		return 0;
	}
	if (seat_goal(baby, goal) && !lacks(h, goal, true)) {
		g_stats.seatGoalsLet++;
		if (!g_seatGoalSaid) { g_seatGoalSaid = true; lg("infant stay: the infant %s was put in a seat: its goal %s is let through (infant_seats; on her own she goes to no seat; said once a run; counted after)", who(baby, name, sizeof(name)), goal_text(goal)); }
		nt("infant_seat_goal,%s,goal=%s", who(baby, name, sizeof(name)) + 5, goal_text(goal));
		return 0;
	}
	if (!(no = lacks(h, goal, false))) {
		if (g_env.people && people_own(baby, token, goal)) return 1;
		if (g_env.milkOnly && goal >= 0 && (goal == g_eat || goal == g_suckle)) return food(baby, token, goal);
		return 0;
	}
	g_stats.goalsRefused++;
	if (first_time(g_refusedOnce, goal))
		lg("infant stay: %s was not given the goal %s (%d): it needs %s %d and she is at %d (the goal table, goal_needs; said once a run; counted after)", who(baby, name, sizeof(name)), goal_text(goal), goal, no, needs_named(need_of(goal), no), stage_named(h, no));
	t = now_ms();
	if (note_due(goal, t))
		nt("infant_stay_refuse,%s,goal=%s,priority=%d,lacks=%s,has=%d,caller=%p", who(baby, name, sizeof(name)) + 5, goal_text(goal), *(const int *)(token + g_env.offTokPriority), no, stage_named(h, no), ret);
	return 1;
}

extern "C" int __cdecl infantstay_addgoal_decide(void *gm, void *token, const void *ret)
{
	int r = 0;
	__try { r = addgoal_decide((char *)gm, (char *)token, ret); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = 0; }
	return r;
}

__declspec(naked) static void addgoal_stub(void)
{
	__asm {
		pushad
		push  dword ptr [esp + 32]
		push  dword ptr [esp + 40]
		push  ecx
		call  infantstay_addgoal_decide
		add   esp, 12
		mov   dword ptr [esp + 28], eax
		popad
		test  eax, eax
		jne   no
		push  ebp
		mov   ebp, esp
		push  -1
		jmp   dword ptr [g_addCont]
	no:
		ret   4
	}
}

static int door_would_refuse(char *baby, bool infant, const Has &h, char *token, int goal)
{
	int which = 0, type, flavor, k; char *s1;
	if (!infant) {
		if (g_env.goalSkills && goal >= 0 && lacks(h, goal, false)) return 1;
		if (!g_env.people || !baby_named(token, baby, true, &which)) return 0;
		if (goal == g_bring && goal >= 0 && which == 2) {
			s1 = tok_sprite(token, 1);
			if (!(s1 && s1 != baby && is_baby(s1) && g_env.isInfant(s1))) return 0;
		}
		return 1;
	}
	if (goal == g_env.entryGoal) return 0;
	if (g_env.smallToys && g_env.takeGoal && goal >= 0 && goal == g_env.takeGoal()) return 0;
	if (g_env.playGoal && goal >= 0 && goal == g_env.playGoal()) return 0;
	if (g_env.lieGoal && goal >= 0 && goal == g_env.lieGoal()) return 0;
	if (g_env.readTo && goal >= 0 && goal == g_book && *(const int *)(baby + g_env.offBabyState) == g_env.stateBook && !lacks(h, goal, true)) return 0;
	if (seat_goal(baby, goal) && !lacks(h, goal, true)) return 0;
	if (lacks(h, goal, false)) return 1;
	if (g_env.people && baby_named(token, baby, false, &which)) return 1;
	if (g_env.milkOnly && goal >= 0 && goal == g_eat) return 1;
	if (g_env.milkOnly && goal >= 0 && goal == g_suckle) {
		k = suckle_kind(*(char **)(token + g_env.offTokSprite), &type, &flavor);
		return (k == 1 || k == 2) ? 0 : 1;
	}
	return 0;
}

struct LoopCell { const void *gm; unsigned start, n; };
static LoopCell g_loop[16];
static bool g_loopSaid, g_throwGrabSaid;

static bool loop_tripped(const char *gm)
{
	unsigned t = g_env.now(), i; LoopCell *c = NULL, *old = &g_loop[0];
	for (i = 0; i < sizeof(g_loop) / sizeof(g_loop[0]); i++) {
		if (g_loop[i].gm == gm) { c = &g_loop[i]; break; }
		if (!g_loop[i].gm || t - g_loop[i].start > t - old->start) old = &g_loop[i];
	}
	if (!c) { c = old; c->gm = gm; c->start = t; c->n = 0; }
	if (t - c->start > g_env.loopWindowMs) { c->start = t; c->n = 0; }
	c->n++;
	if (c->n <= g_env.loopMax) return false;
	if (c->n == g_env.loopMax + 1) g_stats.loopTrips++;
	return true;
}

static bool can_grab(char *sprite)
{
	typedef bool (__thiscall *GetFn)(void *);
	void **vt = *(void ***)sprite;
	return ((GetFn)vt[g_env.slotGetGrabable])(sprite);
}

static void todo_guard(char *gm, char *baby, char *arr, int n)
{
	char *req, *thing, name[48]; int i, *w, emptied = 0;
	if (g_env.loopGuard && loop_tripped(gm)) {
		for (i = 0; i < n; i++) { w = (int *)(arr + (unsigned)i * g_env.todoSize + g_env.offTodoWeight); if (*w > 0) { *w = 0; emptied++; } }
		g_stats.loopDraws++;
		if (!g_loopSaid) {
			g_loopSaid = true;
			lg("infant stay: %s's goal search drew more than %u times in %u ms -- a search that feeds itself (each goal ends at once and the "
			   "game searches again inside the same call): %d ideas of this draw set to weight 0, so "
			   "it draws nothing and the search ends (goal_loop_guard; said once a run; counted after)", who(baby, name, sizeof(name)), g_env.loopMax, g_env.loopWindowMs, emptied);
		}
		return;
	}
	if (!g_env.throwGrab || g_throwGoal < 0) return;
	for (i = 0; i < n; i++) {
		req = arr + (unsigned)i * g_env.todoSize;
		w = (int *)(req + g_env.offTodoWeight);
		if (*w <= 0 || *(const int *)(req + g_env.offTokGoal) != g_throwGoal) continue;
		thing = *(char **)(req + g_env.offTokSprite);
		if (!thing || can_grab(thing)) continue;
		*w = 0;
		g_stats.throwsUngrabbable++;
		if (!g_throwGrabSaid) {
			g_throwGrabSaid = true;
			lg("infant stay: %s's goal search had a throw of something that can not be grabbed now (a fridge magnet on an open door, say): set to "
			   "weight 0 before the game's own draw, as it would end the moment it began (throw_needs_grab; said once a run; counted after)", who(baby, name, sizeof(name)));
		}
	}
}

static void todo_weigh(char *gm)
{
	char *baby, *arr, *req, name[48]; int n, i, goal, *w, had = 0, zeroed = 0; bool infant; Has h;
	if (!g_on || !gm) return;
	baby = *(char **)(gm + g_env.offGmOwner);
	if (!baby) return;
	if (!lists()) return;
	n = *(const int *)(gm + g_env.offTodoCount);
	arr = *(char **)(gm + g_env.offTodoArr);
	if (n <= 0 || n > 4096 || !arr) return;
	todo_guard(gm, baby, arr, n);
	infant = g_env.isInfant(baby);
	if (!infant && !g_env.people && !g_env.goalSkills) return;
	h = skills_of(baby);
	for (i = 0; i < n; i++) {
		req = arr + (unsigned)i * g_env.todoSize;
		w = (int *)(req + g_env.offTodoWeight);
		if (*w <= 0) continue;
		had++;
		goal = *(const int *)(req + g_env.offTokGoal);
		if (door_would_refuse(baby, infant, h, req, goal)) { *w = 0; zeroed++; }
	}
	if (!zeroed) return;
	g_stats.todoWeighed++;
	g_stats.todoZeroed += (unsigned)zeroed;
	if (!g_todoSaid) {
		g_todoSaid = true;
		lg("infant stay: %s's goal search: %d of its %d ideas set to weight 0 before the game's own draw (the goal door would refuse them), so it draws one of the other %d (said once a run; counted after)",
		   who(baby, name, sizeof(name)), zeroed, had, had - zeroed);
	}
	if (zeroed == had) {
		g_stats.todoNone++;
		if (!g_todoNoneSaid) {
			g_todoNoneSaid = true;
			lg("infant stay: %s's goal search had nothing she may have (%d ideas, all set to weight 0): the game draws nothing and her list waits for the next search (said once a run; counted after)",
			   who(baby, name, sizeof(name)), had);
		}
	}
}

extern "C" void __cdecl infantstay_todo_weigh(void *gm)
{
	__try { todo_weigh((char *)gm); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

__declspec(naked) static void todo_stub(void)
{
	__asm {
		pushad
		pushfd
		push  ecx
		call  infantstay_todo_weigh
		add   esp, 4
		popfd
		popad
		push  ebp
		mov   ebp, esp
		push  -1
		jmp   dword ptr [g_todoCont]
	}
}

extern "C" void __cdecl infantstay_empty_kept(void *gm)
{
	char *baby, name[48];
	__try {
		g_stats.emptyKept++;
		if (!g_emptySaid && gm && (baby = *(char **)((char *)gm + g_env.offGmOwner)) != NULL) {
			g_emptySaid = true;
			lg("infant stay: %s's goal list was still empty after the game's goal search: it stays empty until the next search instead of the game running goal -1 (said once a run; counted after)",
			   who(baby, name, sizeof(name)));
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

__declspec(naked) static void empty_stub(void)
{
	__asm {
		pushad
		mov   eax, ebp
		sub   eax, dword ptr [g_updBelow]
		push  dword ptr [eax]
		call  infantstay_empty_kept
		add   esp, 4
		popad
		jmp   dword ptr [g_updExit]
	}
}

extern "C" void __cdecl infantstay_run_kept(void *gm)
{
	char *baby, name[48];
	__try {
		g_stats.emptyRunKept++;
		if (!g_runSaid && gm && (baby = *(char **)((char *)gm + g_env.offGmOwner)) != NULL) {
			g_runSaid = true;
			lg("infant stay: %s's goal list was empty when the goal the game had just run came back (it ended, and the search after it drew nothing): the game leaves it empty until its next search instead of running the plan of goal -1 (said once a run; counted after)",
			   who(baby, name, sizeof(name)));
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

__declspec(naked) static void run_stub(void)
{
	__asm {
		mov   eax, ebp
		sub   eax, dword ptr [g_updBelow]
		mov   eax, dword ptr [eax]
		mov   ecx, dword ptr [g_runHead]
		mov   edx, dword ptr [eax + ecx]
		mov   ecx, dword ptr [g_runTokGoal]
		cmp   dword ptr [edx + ecx], -1
		je    emptied
		xor   eax, eax
		jmp   dword ptr [g_runCont]
	emptied:
		pushad
		push  eax
		call  infantstay_run_kept
		add   esp, 4
		popad
		jmp   dword ptr [g_updExit]
	}
}

static bool kept(int concept)
{
	int d = concept - g_env.conceptLow;
	return d >= 0 && d < 32 && ((g_env.conceptKeep >> d) & 1u) != 0;
}

static int voice_decide(char *baby, int concept)
{
	char me[48];
	if (!g_on || !baby || !(g_env.voices || g_env.noLearning) || !g_env.isInfant(baby)) return concept;
	g_stats.voiceWords++;
	if (concept == g_env.conceptNo) {
		if (!g_env.noLearning) { g_stats.voiceKept++; return concept; }
		g_stats.noUnheard++;
		if (!g_noSaid) { g_noSaid = true; lg("infant stay: the infant %s did not hear \"no\" (concept %d): an infant does not hear it (infant_no_learning; said once a run; counted after)", who(baby, me, sizeof(me)), concept); }
		nt("infant_voice,%s,concept=%d,answer=unheard", who(baby, me, sizeof(me)) + 5, concept);
		return INFANTSTAY_VOICE_DROP;
	}
	if (!g_env.voices || kept(concept) || concept == g_env.conceptPraise) {
		g_stats.voiceKept++;
		nt("infant_voice,%s,concept=%d,answer=as_is", who(baby, me, sizeof(me)) + 5, concept);
		return concept;
	}
	g_stats.voicePraised++;
	if (!g_praiseSaid) { g_praiseSaid = true; lg("infant stay: the infant %s heard a word (concept %d) and is answered as praise (%d), the game's own answer to it: she is soothed and giggles; no command, want or word is acted on (infant_voices; said once a run; counted after)", who(baby, me, sizeof(me)), concept, g_env.conceptPraise); }
	nt("infant_voice,%s,concept=%d,answer=praise", who(baby, me, sizeof(me)) + 5, concept);
	return g_env.conceptPraise;
}

extern "C" int __cdecl infantstay_voice_decide(void *baby, int concept)
{
	int r = concept;
	__try { r = voice_decide((char *)baby, concept); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = concept; }
	return r;
}

__declspec(naked) static void voice_stub(void)
{
	__asm {
		pushad
		push  dword ptr [esp + 36]
		push  ecx
		call  infantstay_voice_decide
		add   esp, 8
		mov   dword ptr [esp + 28], eax
		popad
		cmp   eax, 0x80000000
		je    drop
		mov   dword ptr [esp + 4], eax
		push  ebp
		mov   ebp, esp
		push  -1
		jmp   dword ptr [g_voiceCont]
	drop:
		ret   4
	}
}

static int disc_decide(char *baby)
{
	char me[48]; unsigned t;
	if (!g_on || !g_env.noLearning || !baby || !g_env.isInfant(baby)) return 0;
	g_stats.scoldsUnheard++;
	if (!g_scoldSaid) { g_scoldSaid = true; lg("infant stay: the infant %s was scolded and did not hear it (HandleDisciplined does not run for an infant: no sad face, no lesson; infant_no_learning; said once a run; counted after)", who(baby, me, sizeof(me))); }
	t = now_ms();
	if (!g_lastScoldNote || t - g_lastScoldNote >= 2000u) { g_lastScoldNote = t ? t : 1u; nt("infant_scold_unheard,%s", who(baby, me, sizeof(me)) + 5); }
	return 1;
}

extern "C" int __cdecl infantstay_disc_decide(void *baby)
{
	int r = 0;
	__try { r = disc_decide((char *)baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = 0; }
	return r;
}

__declspec(naked) static void disc_stub(void)
{
	__asm {
		pushad
		push  ecx
		call  infantstay_disc_decide
		add   esp, 4
		mov   dword ptr [esp + 28], eax
		popad
		test  eax, eax
		jne   no
		push  ebp
		mov   ebp, esp
		push  -1
		jmp   dword ptr [g_discCont]
	no:
		ret   0Ch
	}
}

static bool trip_refused(char *chr)
{
	char *gm, *tok; int goal, motor; char name[48]; bool infant;
	if (!g_on || !chr) return false;
	infant = g_env.isInfant(chr);
	if (!infant && !g_env.goalSkills) return false;
	gm = *(char **)(chr + g_env.offBabyGm);
	if (!gm) return false;
	if (infant) g_stats.tripUpdates++;
	tok = (char *)((ActiveFn)(*(void ***)gm)[g_env.gmSlotActive])(gm, NULL);
	goal = tok ? *(const int *)(tok + g_env.offTokGoal) : -1;
	if (!lists()) return false;
	motor = g_env.sk.motor(chr);
	if (!infant) { if (goal < 0 || motor < 0 || motor >= need_of(goal)->trip) return false; }
	else if (g_env.noBottleTrips && goal >= 0 && goal == g_suckle) {
		char *bottle = tok_sprite(tok, 1);
		bool held = bottle && (((HeldByCursorFn)(*(void ***)chr)[g_env.slotHeldByCursor])(chr, NULL, bottle) & 0xFFu) != 0;
		if (held) {
			((StatusFn)(*(void ***)gm)[g_env.gmSlotSetStatus])(gm, NULL, g_env.planArrived);
			g_stats.bottleWaits++;
			if (!g_bottleWaitSaid) { g_bottleWaitSaid = true; lg("infant stay: %s does not crawl to the bottle the player holds: her trip to it counts as made (step status %d) and the game's own suckle plan watches it and waits for it at her mouth (infant_no_bottle_trips; said once a run; counted after)", who(chr, name, sizeof(name)), g_env.planArrived); }
		} else {
			((StatusFn)(*(void ***)gm)[g_env.gmSlotSetStatus])(gm, NULL, g_env.planFailed);
			g_stats.bottleFails++;
			if (!g_bottleFailSaid) { g_bottleFailSaid = true; lg("infant stay: %s did not set off for a bottle the cursor does not hold (lying loose, or in a hand that is not the player's): the trip failed at once (step status %d) (infant_no_bottle_trips; said once a run; counted after)", who(chr, name, sizeof(name)), g_env.planFailed); }
		}
		return true;
	}
	if (motor >= need_of(goal)->trip) return false;
	if (infant && g_env.readTo && goal >= 0 && goal == g_book) {
		((StatusFn)(*(void ***)gm)[g_env.gmSlotSetStatus])(gm, NULL, g_env.planArrived);
		g_stats.readTrips++;
		if (!g_readTripSaid) { g_readTripSaid = true; lg("infant stay: %s's trip to the book she was laid at counts as made (step status %d), so she does not crawl (infant_read_to; said once a run; counted after)", who(chr, name, sizeof(name)), g_env.planArrived); }
		return true;
	}
	((StatusFn)(*(void ***)gm)[g_env.gmSlotSetStatus])(gm, NULL, g_env.planFailed);
	g_stats.tripsFailed++;
	if (first_time(g_tripOnce, goal < 0 ? 0 : goal))
		lg("infant stay: %s did not set off for the goal %s (%d): its trips need motor %d and she is at %d, so the trip failed at once (the goal table, goal_needs; said once a run; counted after)",
		   who(chr, name, sizeof(name)), goal_text(goal), goal, need_of(goal)->trip, motor);
	return true;
}

static void __fastcall loco_execute(void *self, void *edx, void *chr, int first, int last)
{
	bool no = false;
	if (!(first & 0xFF) && !(last & 0xFF)) {
		__try { no = trip_refused((char *)chr); }
		__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; no = false; }
	}
	if (no) return;
	((LocoFn)g_env.locoStock)(self, edx, chr, first, last);
}

static HungerCell *hunger_cell(void *baby)
{
	unsigned i, old = 0;
	for (i = 0; i < INFANTSTAY_LIE_BABIES; i++) if (g_hungry[i].baby == baby) { g_hungry[i].t = ++g_hungryClock; return &g_hungry[i]; }
	for (i = 0; i < INFANTSTAY_LIE_BABIES; i++) {
		if (!g_hungry[i].baby) { old = i; break; }
		if (g_hungry[i].t < g_hungry[old].t) old = i;
	}
	memset(&g_hungry[old], 0, sizeof(g_hungry[old]));
	g_hungry[old].baby = baby; g_hungry[old].t = ++g_hungryClock;
	return &g_hungry[old];
}

static void hunger_tick(char *baby)
{
	HungerCell *h; unsigned now; int full; char *gm, *tok; char me[48];
	if (!g_on || !g_env.hungerCry || !baby || !g_env.isInfant(baby)) return;
	now = g_env.now();
	h = hunger_cell(baby);
	if (h->next && (int)(now - h->next) < 0) return;
	h->next = now + g_env.hungerCheckMs; if (!h->next) h->next = 1;
	g_stats.hungerChecks++;
	if (((AsleepFn)(*(void ***)baby)[g_env.slotAsleep])(baby, NULL) & 0xFFu) { g_stats.hungerAsleep++; return; }
	if (*(const int *)(baby + g_env.offCryStage) != -1) { g_stats.hungerCrying++; return; }
	gm = *(char **)(baby + g_env.offBabyGm);
	tok = gm ? (char *)((ActiveFn)(*(void ***)gm)[g_env.gmSlotActive])(gm, NULL) : NULL;
	if (tok && lists() && g_suckle >= 0 && *(const int *)(tok + g_env.offTokGoal) == g_suckle) { g_stats.hungerFeeding++; return; }
	full = ((BioFn)(*(void ***)baby)[g_env.slotBiorhythm])(baby, NULL, baby, g_env.bioFullness);
	if (full >= g_env.hungerHigh) return;
	if (full >= g_env.hungerLow && g_env.rand2(0, 99) >= g_env.hungerPct) { g_stats.hungerChance++; return; }
	((WantFn)(*(void ***)baby)[g_env.slotSetWant])(baby, NULL, g_env.conceptMilk, g_env.wantStrength);
	((CryFn)(*(void ***)baby)[g_env.slotSetCrying])(baby, NULL, 0, g_env.conceptMilk);
	g_stats.hungerCries++;
	if (!g_hungerSaid) { g_hungerSaid = true; lg("infant stay: the infant %s is hungry (fullness %d, the game's lines %d and %d): she cries for her milk, SetWhatICurrentlyWant(%d, %d) then SetCryingStage(0, %d), as the suckle state does; her bottle ends the cry (infant_hunger_cry; said once a run; counted after)", who(baby, me, sizeof(me)), full, g_env.hungerLow, g_env.hungerHigh, g_env.conceptMilk, g_env.wantStrength, g_env.conceptMilk); }
	nt("infant_hunger_cry,%s,fullness=%d", who(baby, me, sizeof(me)) + 5, full);
}

enum { FUSS_CHECK_MS = 15000, FUSS_ONE_IN = 4 };
static bool in_set(const int *a, unsigned n, int v);

static void fuss_tick(char *baby)
{
	HungerCell *h; unsigned now; int state, want, goal; char *gm, *tok, me[48];
	if (!g_on || !g_env.fussUp || !baby || !g_env.isInfant(baby)) return;
	now = g_env.now(); h = hunger_cell(baby); state = *(const int *)(baby + g_env.offBabyState);
	if (!h->aloneOn || state == g_env.stateHeld || state == g_env.stateHandsIn || in_set(g_env.seated, g_env.nSeated, state) || (g_env.readTo && (state == g_env.stateBook || state == g_env.stateReading))
	    || *(const int *)(baby + g_env.offCryStage) != -1 || (((AsleepFn)(*(void ***)baby)[g_env.slotAsleep])(baby, NULL) & 0xFFu)) {
		h->aloneOn = true; h->alone = now;
		return;
	}
	if (now - h->alone < g_env.fussAfterMs || (h->fussNext && (int)(now - h->fussNext) < 0)) return;
	h->fussNext = now + FUSS_CHECK_MS; if (!h->fussNext) h->fussNext = 1;
	g_stats.fussChecks++;
	want = *(const int *)(baby + g_env.offWant);
	if (want != -1 && want != g_env.conceptUp) { g_stats.fussOther++; return; }
	gm = *(char **)(baby + g_env.offBabyGm);
	tok = gm ? (char *)((ActiveFn)(*(void ***)gm)[g_env.gmSlotActive])(gm, NULL) : NULL;
	goal = tok ? *(const int *)(tok + g_env.offTokGoal) : -1;
	if (goal >= 0 && ((lists() && goal == g_suckle) || (g_env.playGoal && goal == g_env.playGoal()) || (g_env.lieGoal && goal == g_env.lieGoal()))) { g_stats.fussBusy++; h->alone = now; return; }
	if (g_env.rand2(0, FUSS_ONE_IN - 1) != 0) { g_stats.fussChance++; return; }
	((WantFn)(*(void ***)baby)[g_env.slotSetWant])(baby, NULL, g_env.conceptUp, g_env.upStrength);
	((CryFn)(*(void ***)baby)[g_env.slotSetCrying])(baby, NULL, 0, g_env.conceptUp);
	h->alone = now; g_stats.fusses++;
	if (!g_fussSaid) { g_fussSaid = true; lg("infant stay: the infant %s fusses to be picked up: nobody has had her for %u s. SetWhatICurrentlyWant(%Xh, %d) then SetCryingStage(0, %Xh); the hand answers that want itself (infant_fuss_up; said once a run; counted after)", who(baby, me, sizeof(me)), g_env.fussAfterMs / 1000u, g_env.conceptUp, g_env.upStrength, g_env.conceptUp); }
	nt("infant_fuss_up,%s,after_s=%u", who(baby, me, sizeof(me)) + 5, g_env.fussAfterMs / 1000u);
}

static void grow_tick(char *baby);
static void grow_time(char *baby);
void infantstay_tick(void *baby)
{
	__try { calm_tick((char *)baby); offer_tick((char *)baby); hunger_tick((char *)baby); fuss_tick((char *)baby); grow_tick((char *)baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

static int __fastcall face_rotation(void *self, void *edx, void *sprite)
{
	bool skip = false;
	__try { g_stats.faceAsked++; skip = g_on && g_env.isInfant(self); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; skip = false; }
	if (skip) { g_stats.faceSkipped++; return 0; }
	return ((RotFn)(*(void ***)self)[g_env.slotRotation])(self, edx, sprite);
}

static const char *drop_text(int id)
{
	if (id == g_env.stateChairTub) return "into the high chair";
	if (id == g_env.stateTableCouch) return "onto a ledge";
	return "at a toy (instrument, blocks, book, food bowl or pillow)";
}

static int drop_id(char *baby, int id)
{
	char *p; int g = -1; bool keep = false; char name[48]; const char *what = drop_text(id);
	if (!g_on || !baby || id == g_env.statePlain || !g_env.isInfant(baby)) return id;
	g_stats.drops++;
	if (seat_of(baby, id)) {
		keep = true; what = seat_of(baby, id) == 1 ? "into the high chair (she sits there)" : "on the couch (she sits there)"; g_stats.seatDrops++;
		if (id == g_env.stateTableCouch) g = *(const int *)(*(char **)(baby + g_env.offDropLedge + g_env.offPtrSprite) + g_env.offLedgeGoal);
	} else if (id == g_env.stateChairTub) {
		p = *(char **)(baby + g_env.offDropChair + g_env.offPtrSprite);
		if (p && ((AdjFn)(*(void ***)p)[g_env.slotAdjValue])(p, NULL, g_env.adjType) == g_env.typeBathtub) { keep = true; what = "into the bathtub"; }
	} else if (id == g_env.stateTableCouch) {
		lists();
		p = *(char **)(baby + g_env.offDropLedge + g_env.offPtrSprite);
		g = p ? *(const int *)(p + g_env.offLedgeGoal) : -1;
		keep = g >= 0 && (g == g_crib || g == g_changing);
	} else if (g_env.readTo && id == g_env.stateBook) {
		keep = true; what = "at a picture book (to be read to; the book is set in front of her, as stock)"; g_stats.readDrops++;
	}
	if (keep) {
		lg("infant stay: %s was put %s%s%s: kept", who(baby, name, sizeof(name)), what, g >= 0 ? " whose goal is " : "", g >= 0 ? goal_text(g) : "");
		return id;
	}
	g_stats.dropsFloored++;
	lg("infant stay: %s was put %s%s%s: she lands on the floor instead", who(baby, name, sizeof(name)), what, g >= 0 ? " whose goal is " : "", g >= 0 ? goal_text(g) : "");
	nt("infant_stay_drop,%s,state=%d,ledge_goal=%s", who(baby, name, sizeof(name)) + 5, id, g >= 0 ? goal_text(g) : "");
	return g_env.statePlain;
}

int infantstay_drop_id(void *baby, int id)
{
	int r = id;
	__try { r = drop_id((char *)baby, id); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = id; }
	return r;
}

static void grown_as_put_down(void *baby);
static void __fastcall drop_newstate(void *baby, void *edx, int id)
{
	int to;
	grown_as_put_down(baby);
	to = infantstay_drop_id(baby, id);
	infantstay_put_down(baby, to);
	((NewStateFn)g_env.newState)(baby, edx, to);
}

static BytePatch g_frame, g_dropPlain;
static unsigned  g_frameThisOff;
enum { LIE_BACK = 0, LIE_TUMMY = 1 };
enum { LIE_IDLE = 0, LIE_LIFT = 1, LIE_LAY = 2 };
struct LieCell {
	void    *baby;
	bool     lying;
	int      seat;
	int      side;
	int      endPose;
	int      kind, id, pos;
	int      segA, segB, segPos, segSide;
	int      segKind;
	int      q[4][3], nq;
	int      phase, next;
	unsigned restUntil;
	bool     stirred, again, flipWant;
	unsigned lastBig;
	bool     bigClock;
	unsigned rollAt; bool rollClock;
	unsigned sitAt; bool sitClock;
	unsigned pushAt; bool pushClock;
	bool     ahead;
	bool     dip;
	bool     half, joinSit;
	int      sitId;
	bool     calm;
	unsigned waitAt; int lastF;
	unsigned t;
};
enum { LP_HUB = 0, LP_REST = 1 };
enum { LN_DOWN = 0, LN_RUN = 1 };
enum { LS_RUN = 0, LS_REST = 1, LS_DOWN = 2, LS_UP = 3, LS_ROLL = 4, LS_FALL = 5, LS_SITTRY = 6, LS_SITBACK = 7, LS_SIT = 8, LS_PUSH = 9, LS_SLIDE = 10 };
enum { WAIT_MS = 400 };
static bool own_try(LieCell *c, char *s);
static bool own_roll(LieCell *c, char *s);
static bool own_sit(LieCell *c, char *s);
static bool own_push(LieCell *c, char *s);
static void sat_up(LieCell *c, char *s);
static LieCell  g_lie[INFANTSTAY_LIE_BABIES];
static unsigned g_lieClock;
static bool     g_lieSaid, g_liftSaid, g_laySaid, g_tummySaid, g_seatSaid, g_restSaid, g_bigSaid, g_bigWaitSaid, g_sitSaid, g_betweenSaid, g_backSaid;

static bool in_set(const int *a, unsigned n, int v)
{
	unsigned i;
	for (i = 0; i < n; i++) if (a[i] == v) return true;
	return false;
}
static int  lie_family(int pose) { return in_set(g_env.sidePoses[LIE_BACK], g_env.nSidePoses[LIE_BACK], pose) ? LIE_BACK : in_set(g_env.sidePoses[LIE_TUMMY], g_env.nSidePoses[LIE_TUMMY], pose) ? LIE_TUMMY : -1; }
static bool in_hand(int pose)    { return pose == g_env.heldPose || pose == g_env.heldAsleep; }
static const char *side_text(int side) { return side == LIE_TUMMY ? "tummy" : "back"; }

static LieCell *lie_cell(void *baby, bool make)
{
	unsigned i, old = 0;
	for (i = 0; i < INFANTSTAY_LIE_BABIES; i++) if (g_lie[i].baby == baby) { g_lie[i].t = ++g_lieClock; return &g_lie[i]; }
	if (!make) return NULL;
	for (i = 0; i < INFANTSTAY_LIE_BABIES; i++) {
		if (!g_lie[i].baby) { old = i; break; }
		if (g_lie[i].t < g_lie[old].t) old = i;
	}
	memset(&g_lie[old], 0, sizeof(g_lie[old]));
	g_lie[old].baby = baby; g_lie[old].lying = !g_env.sit; g_lie[old].side = LIE_BACK; g_lie[old].id = -1; g_lie[old].segA = -1; g_lie[old].segSide = -1; g_lie[old].endPose = -1; g_lie[old].t = ++g_lieClock;
	return &g_lie[old];
}

static void lie_restart(LieCell *c, int pose)
{
	int side = lie_family(pose);
	c->segA = -1; c->nq = 0; c->restUntil = 0; c->next = LN_DOWN; c->stirred = c->again = c->half = c->dip = false; c->lastF = 0;
	c->phase = (g_env.lieFlat && g_env.lieRestMs && side >= 0 && pose == g_env.restPose[side]) ? LP_REST : LP_HUB;
}

static void lie_seg(LieCell *c, int a, int b, int kind) { c->segA = a; c->segB = b; c->segPos = 0; c->segKind = kind; c->half = false; }
static void lie_queue(LieCell *c, int a, int b, int kind) { if (c->nq < (int)(sizeof(c->q) / sizeof(c->q[0]))) { c->q[c->nq][0] = a; c->q[c->nq][1] = b; c->q[c->nq][2] = kind; c->nq++; } }

static unsigned lie_rest_ms(void)
{
	int lo = (int)(g_env.lieRestMs / 2), hi = (int)(g_env.lieRestMs + g_env.lieRestMs / 2), r;
	if (!g_env.lieRestMs) return 0;
	r = g_env.rand2(lo, hi);
	return (unsigned)(r < lo || r > hi ? (int)g_env.lieRestMs : r);
}

static int lie_pick(LieCell *c, char *s, int side, unsigned now)
{
	const int *big = g_env.sideBig[side]; unsigned i, n = g_env.nSideRuns[side], m = 0, nbig = 0; int r; bool ok; char me[48];
	if (!c->bigClock) { c->bigClock = true; c->lastBig = now; }
	ok = !g_env.stretchGapMs || now - c->lastBig >= g_env.stretchGapMs;
	for (i = 0; i < n; i++) { if (big[i]) nbig++; if (ok || !big[i]) m++; }
	if (!m) { ok = true; m = n; }
	r = g_env.rand2(0, (int)m - 1);
	if (r < 0 || r >= (int)m) r = 0;
	for (i = 0; i < n; i++) if ((ok || !big[i]) && r-- == 0) break;
	if (i >= n) i = 0;
	g_stats.lieRuns++;
	if (!ok && nbig) {
		g_stats.bigWaits++;
		if (!g_bigWaitSaid) { g_bigWaitSaid = true; lg("infant stay: the infant %s's next idle is one of her small ones: her last big one (a stretch or the high push-up) was less than %u s ago (infant_stretch_gap_s; said once a run; counted after)", who(s, me, sizeof(me)), g_env.stretchGapMs / 1000u); }
	}
	if (big[i]) {
		c->lastBig = now; g_stats.bigRuns++;
		if (!g_bigSaid) { g_bigSaid = true; lg("infant stay: the infant %s stretches (a big idle, frames %d-%d of her %s); the next comes %u s later at the soonest (infant_stretch_gap_s; said once a run; counted after)", who(s, me, sizeof(me)), g_env.sideRuns[side][2 * i], g_env.sideRuns[side][2 * i + 1], side_text(side), g_env.stretchGapMs / 1000u); }
	}
	return (int)i;
}

static bool resting(LieCell *c, char *s, int side, unsigned now)
{
	char me[48];
	if (c->restUntil) return (int)(now - c->restUntil) < 0;
	c->restUntil = now + (c->dip ? lie_rest_ms() / 3 : lie_rest_ms()); if (!c->restUntil) c->restUntil = 1;
	g_stats.lieRests++;
	if (side == LIE_TUMMY && c->phase == LP_REST) g_stats.headDownRests++; else if (side == LIE_TUMMY) g_stats.headUpRests++;
	if (!g_restSaid) { g_restSaid = true; lg("infant stay: the infant %s rests on her %s for %u to %u s at a time, %s, breathing (infant_lie_rest_s; said once a run; counted after)", who(s, me, sizeof(me)), side_text(side), g_env.lieRestMs / 2000u, (g_env.lieRestMs + g_env.lieRestMs / 2) / 1000u, c->phase == LP_REST ? "her head down" : g_env.lieFlat ? "her head up" : "her head raised (infant_lie_flat=0)"); }
	return true;
}

static void lie_plan(LieCell *c, char *s, int side, unsigned now)
{
	const int *runs = g_env.sideRuns[side]; int k;
	if (c->calm) {
		if (c->phase == LP_REST) lie_seg(c, g_env.breathFirst[side], g_env.breathLast[side], LS_REST);
		else { k = g_env.calm[side]; lie_seg(c, runs[2 * k], runs[2 * k + 1], LS_REST); }
		return;
	}
	if (c->phase == LP_REST) {
		if (resting(c, s, side, now)) {
			c->stirred = !c->stirred && g_env.rand2(0, 3) == 0;
			if (c->stirred) { g_stats.lieStirs++; lie_seg(c, g_env.stirFirst[side], g_env.stirLast[side], LS_REST); }
			else lie_seg(c, g_env.breathFirst[side], g_env.breathLast[side], LS_REST);
			return;
		}
		c->restUntil = 0;
		if (!c->again && !c->dip && g_env.rand2(0, 1) == 0) {
			c->again = c->stirred = true; g_stats.lieStirs++;
			lie_seg(c, g_env.stirFirst[side], g_env.stirLast[side], LS_REST);
			return;
		}
		c->again = c->stirred = c->dip = false; c->phase = LP_HUB; c->next = LN_RUN; g_stats.lieUps++;
		lie_seg(c, g_env.upFirst[side], g_env.upLast[side], LS_UP);
		return;
	}
	if (c->next == LN_DOWN && g_env.lieRestMs) {
		int up = side == LIE_TUMMY && g_env.headUp ? g_env.headUp(s) : 0;
		if (up && !c->restUntil) c->dip = up == 2 && g_env.lieFlat && g_env.rand2(0, 3) == 0;
		if (g_env.lieFlat && (!up || c->dip)) {
			c->phase = LP_REST; c->restUntil = 0; g_stats.lieDowns++;
			lie_seg(c, g_env.downFirst[side], g_env.downLast[side], LS_DOWN);
			return;
		}
		if (resting(c, s, side, now)) { k = g_env.calm[side]; lie_seg(c, runs[2 * k], runs[2 * k + 1], LS_REST); return; }
		c->restUntil = 0;
	}
	k = lie_pick(c, s, side, now);
	lie_seg(c, runs[2 * k], runs[2 * k + 1], LS_RUN); c->next = LN_DOWN;
}

static int lie_idle(LieCell *c, char *s, int side)
{
	int f, i, was = c->segKind;
	if (c->segSide != side) { lie_restart(c, -1); c->segSide = side; }
	if (c->segA < 0) {
		if (c->waitAt && !c->nq && c->lastF > 0 && g_env.now() - c->waitAt <= WAIT_MS) return c->lastF;
		if (!c->nq && c->phase == LP_HUB && c->next == LN_DOWN && g_env.lieRestMs && c->restUntil && (int)(g_env.now() - c->restUntil) >= 0) { c->restUntil = 0; c->next = LN_RUN; }
		if (c->nq || own_try(c, s)) {
			lie_seg(c, c->q[0][0], c->q[0][1], c->q[0][2]);
			for (i = 1; i < c->nq; i++) memcpy(c->q[i - 1], c->q[i], sizeof(c->q[0]));
			c->nq--;
		}
		else lie_plan(c, s, side, g_env.now());
	}
	if (!c->segPos && !c->half && c->segKind != LS_FALL && c->segKind != LS_SITBACK && c->segKind != LS_SLIDE
	    && (was == LS_ROLL || was == LS_FALL || c->segKind == LS_ROLL || was == LS_SITBACK || c->segKind == LS_SITTRY || c->segKind == LS_SIT || was >= LS_PUSH || c->segKind >= LS_PUSH)) s[g_env.offAlign] = 1;
	f = c->segA <= c->segB ? c->segA + c->segPos : c->segA - c->segPos;
	c->lastF = f;
	if (c->segKind >= LS_SITTRY && !c->half) { c->half = true; return f; }
	c->half = false; c->segPos++;
	if (c->segKind == LS_REST) g_stats.framesRest++;
	if (f == c->segB) { c->segA = -1; if (c->segKind == LS_SIT) sat_up(c, s); }
	return f;
}

static void lie_turn(LieCell *c)
{
	int to = c->side == LIE_BACK ? LIE_TUMMY : LIE_BACK, from = c->side, at, n, done;
	bool up = c->phase == LP_REST;
	c->nq = 0;
	if (c->segA >= 0 && c->segPos > 0) {
		n = c->segB - c->segA; if (n < 0) n = -n;
		done = c->segPos - 1;
		at = c->segA <= c->segB ? c->segA + done : c->segA - done;
		if (c->segKind == LS_DOWN || (c->segKind != LS_UP && done < n - done)) {
			c->segB = c->segA; c->segA = at; c->segPos = 1;
			if (at == c->segB) c->segA = -1;
		}
		if (c->segKind == LS_DOWN) up = false;
	}
	else c->segA = -1;
	if (up) { lie_queue(c, g_env.upFirst[from], g_env.upLast[from], LS_UP); g_stats.lieUps++; }
	lie_queue(c, g_env.rollFirst[to], g_env.rollLast[to], LS_ROLL);
	c->side = c->segSide = to; c->phase = LP_HUB; c->next = LN_DOWN; c->restUntil = 0; c->stirred = c->again = c->flipWant = c->dip = false;
}
static bool rolling(const LieCell *c) { return c->nq > 0 || (c->segA >= 0 && c->segKind >= LS_ROLL); }

static int turnable(char *baby, const LieCell *c);
static int roll_draw(int lo, int hi) { int r = g_env.rand2(lo, hi); return r < lo || r > hi ? lo : r; }
static bool cries(const char *baby)
{
	if (*(const int *)(baby + g_env.offCryStage) == -1) return false;
	return !g_env.fussUp || *(const int *)(baby + g_env.offCryAbout) != g_env.conceptUp;
}
static bool can_try(char *s, int what) { return g_env.sk.has(s, what) || g_env.sk.next(s) == what; }
static bool own_try(LieCell *c, char *s)
{
	if (g_env.sk.next(s) == SK_PUSH) return own_push(c, s) || own_sit(c, s) || own_roll(c, s);
	return own_sit(c, s) || own_push(c, s) || own_roll(c, s);
}

static bool own_roll(LieCell *c, char *s)
{
	int from = c->side, to = from == LIE_BACK ? LIE_TUMMY : LIE_BACK, first, n, part, chance, k; unsigned now; char me[48];
	if (!g_env.ownRoll || c->phase != LP_HUB || (g_env.lieRestMs && c->next != LN_RUN) || !can_try(s, SK_ROLL)) return false;
	now = g_env.now();
	if (!c->rollClock) { c->rollClock = true; c->rollAt = now + (unsigned)roll_draw((int)g_env.rollGapMs / 2, (int)g_env.rollGapMs); return false; }
	if ((int)(now - c->rollAt) < 0 || c->flipWant || turnable(s, c) != 1 || cries(s)) return false;
	c->rollAt = now + (unsigned)roll_draw((int)g_env.rollGapMs, 2 * (int)g_env.rollGapMs);
	k = g_env.sk.tries(s, SK_ROLL); chance = g_env.sk.chance(s, SK_ROLL);
	g_env.sk.practise(s, SK_ROLL);
	if (roll_draw(0, 99) < chance) {
		lie_turn(c); g_stats.rollsOwn[to]++;
		if (!g_rollSaid[to]) { g_rollSaid[to] = true; lg("infant stay: the infant %s rolls over onto her %s by herself, after %d tries, at a chance of %d in 100 (the game's own roll, frames %d-%d; infant_roll; said once a run for each side; counted after)", who(s, me, sizeof(me)), side_text(to), k, chance, g_env.rollFirst[to], g_env.rollLast[to]); }
		nt("infant_roll,%s,side=%s,made=1,chance=%d,tries=%d", who(s, me, sizeof(me)) + 5, side_text(to), chance, k);
		return true;
	}
	first = g_env.rollFirst[to]; n = g_env.rollLast[to] - first;
	part = roll_draw(n * 35 / 100, n * 60 / 100);
	if (part < 1 || part >= n) part = n / 2;
	lie_queue(c, first, first + part, LS_ROLL); lie_queue(c, first + part - 1, first, LS_FALL);
	c->next = LN_DOWN; g_stats.rollTried++;
	if (!g_rollTrySaid) { g_rollTrySaid = true; lg("infant stay: the infant %s tries to roll over onto her %s, and falls back: %d of the roll's %d frames, there and back; each try makes the next likelier to work (infant_roll; said once a run; counted after)", who(s, me, sizeof(me)), side_text(to), part + 1, n + 1); }
	nt("infant_roll,%s,side=%s,made=0,chance=%d,tries=%d", who(s, me, sizeof(me)) + 5, side_text(to), chance, k + 1);
	return true;
}

static bool g_sitUpSaid[2], g_sitTrySaid;
static bool own_sit(LieCell *c, char *s)
{
	int side = c->side, first, back, most, part, chance, k; unsigned now; char me[48];
	if (!g_env.ownSit || c->phase != LP_HUB || (g_env.lieRestMs && c->next != LN_RUN) || !can_try(s, SK_SIT)) return false;
	now = g_env.now();
	if (!c->sitClock) { c->sitClock = true; c->sitAt = now + (unsigned)roll_draw((int)g_env.rollGapMs / 2, (int)g_env.rollGapMs); return false; }
	if ((int)(now - c->sitAt) < 0 || c->flipWant || turnable(s, c) != 1 || cries(s)) return false;
	c->sitAt = now + (unsigned)roll_draw((int)g_env.rollGapMs, 2 * (int)g_env.rollGapMs) * (g_env.sk.next(s) == SK_PUSH ? 3u : 1u);
	k = g_env.sk.tries(s, SK_SIT); first = g_env.sitFirst[side]; back = g_env.sitLast[side] < first ? -1 : 1;
	chance = g_env.sk.chance(s, SK_SIT);
	g_env.sk.practise(s, SK_SIT);
	if (roll_draw(0, 99) < chance) {
		lie_queue(c, first, g_env.sitLast[side], LS_SIT);
		nt("infant_sit_up,%s,side=%s,made=1,chance=%d,tries=%d", who(s, me, sizeof(me)) + 5, side_text(side), chance, k);
		return true;
	}
	most = (g_env.sitTry[side] - first) * back;
	part = roll_draw((most + 1) / 2, most);
	lie_queue(c, first, first + back * part, LS_SITTRY); lie_queue(c, first + back * (part - 1), first, LS_SITBACK);
	c->next = LN_DOWN; g_stats.sitTried++;
	if (!g_sitTrySaid) { g_sitTrySaid = true; lg("infant stay: the infant %s, on her %s, tries to sit up, and does not make it: %d frames of the way up, there and back; each try makes the next likelier to work (infant_sit_up; said once a run; counted after)", who(s, me, sizeof(me)), side_text(side), part); }
	nt("infant_sit_up,%s,side=%s,made=0,chance=%d,tries=%d", who(s, me, sizeof(me)) + 5, side_text(side), chance, k + 1);
	return true;
}

static bool g_pushSaid[2], g_pushTrySaid;
static bool own_push(LieCell *c, char *s)
{
	int first, n, part, chance, k; unsigned now; bool back; char me[48];
	if (!g_env.ownPush || c->side != LIE_TUMMY || c->phase != LP_HUB || (g_env.lieRestMs && c->next != LN_RUN) || !can_try(s, SK_PUSH)) return false;
	now = g_env.now();
	if (!c->pushClock) { c->pushClock = true; c->pushAt = now + (unsigned)roll_draw((int)g_env.pushGapMs / 2, (int)g_env.pushGapMs); return false; }
	if ((int)(now - c->pushAt) < 0 || c->flipWant || turnable(s, c) != 1 || cries(s)) return false;
	c->pushAt = now + (unsigned)roll_draw((int)g_env.pushGapMs, 2 * (int)g_env.pushGapMs);
	k = g_env.sk.tries(s, SK_PUSH); first = g_env.pushFirst[roll_draw(0, 1)]; n = g_env.pushRun - 1;
	chance = g_env.sk.chance(s, SK_PUSH);
	g_env.sk.practise(s, SK_PUSH);
	c->next = LN_DOWN; c->restUntil = 0;
	lie_queue(c, g_env.pushIn[0], g_env.pushIn[1], LS_PUSH);
	if (roll_draw(0, 99) < chance) {
		back = c->ahead; c->ahead = !back; g_stats.pushesOwn[back]++;
		lie_queue(c, back ? first + n : first, back ? first : first + n, LS_PUSH);
		if (!g_pushSaid[back]) { g_pushSaid[back] = true; lg("infant stay: the infant %s crawls on her belly, one length %s, after %d tries, at a chance of %d in 100 (the game's own belly crawl, frames %d-%d; belly_crawl_learn; said once a run for each way; counted after)", who(s, me, sizeof(me)), back ? "back to where she was" : "forward", k, chance, first, first + n); }
	}
	else {
		part = n * (30 + (k < 4 ? 10 * k : 40)) / 100 + roll_draw(0, 1);
		if (part < 1 || part >= n) part = n / 2;
		lie_queue(c, first, first + part, LS_PUSH); lie_queue(c, first + part - 1, first, LS_SLIDE);
		g_stats.pushTried++; back = false;
		if (!g_pushTrySaid) { g_pushTrySaid = true; lg("infant stay: the infant %s, on her tummy, pushes to crawl, and slides back: %d of the belly crawl's %d frames, there and back; each try reaches further and makes the next likelier to work (belly_crawl_learn; said once a run; counted after)", who(s, me, sizeof(me)), part + 1, n + 1); }
		nt("infant_push,%s,made=0,frames=%d,chance=%d,tries=%d", who(s, me, sizeof(me)) + 5, part + 1, chance, k + 1);
		lie_queue(c, g_env.pushOut[0], g_env.pushOut[1], LS_PUSH);
		return true;
	}
	nt("infant_push,%s,made=1,back=%d,chance=%d,tries=%d", who(s, me, sizeof(me)) + 5, back ? 1 : 0, chance, k);
	lie_queue(c, g_env.pushOut[0], g_env.pushOut[1], LS_PUSH);
	return true;
}
static void sat_up(LieCell *c, char *s)
{
	char me[48]; int side = c->side;
	c->lying = false; c->joinSit = true; g_stats.sitsOwn[side]++;
	if (!g_sitUpSaid[side]) { g_sitUpSaid[side] = true; lg("infant stay: the infant %s sat up from her %s by herself (the game's own way, frames %d to %d, each shown twice; infant_sit_up): she sits until she is laid down again (said once a run for each side; counted after)", who(s, me, sizeof(me)), side_text(side), g_env.sitFirst[side], g_env.sitLast[side]); }
}

static int lying_play_frame(char *s, int frame)
{
	int f;
	if (!g_env.lieFrame) return -1;
	f = g_env.lieFrame(s, frame);
	if (f == frame || f < 0 || f >= g_env.frames) return -1;
	g_stats.framesLiePlay++;
	return f;
}
static int older_frame(char *s, int frame)
{
	int id, f; const char *rec;
	if (!g_env.liePlaying || !g_env.liePlaying(s)) return frame;
	id = *(const int *)(s + g_env.offAction);
	if (id >= *(const int *)(s + g_env.offRecords + 4)) return frame;
	if (id >= 0) {
		rec = *(char **)(s + g_env.offRecords) + (unsigned)id * g_env.recSize;
		if (lie_family(*(const int *)(rec + g_env.offRecFrom)) < 0 || lie_family(*(const int *)(rec + g_env.offRecTo)) < 0) return frame;
	}
	f = lying_play_frame(s, frame);
	return f < 0 ? frame : f;
}

static bool g_fedLyingSaid, g_sleepSaid, g_fedDownSaid;
static bool fed_lying(char *s)
{
	LieCell *c = g_env.sit ? lie_cell(s, false) : NULL; char me[48];
	if (!c || !c->lying) return false;
	g_stats.framesFedLying++;
	if (!g_fedLyingSaid) { g_fedLyingSaid = true; lg("infant stay: the infant %s, who lies on her %s, drinks her bottle or takes her medicine lying (said once a run; counted after)", who(s, me, sizeof(me)), side_text(c->side)); }
	return true;
}
static bool has_goal(char *baby, int goal);
static void sleeps(LieCell *c, char *s, int ne)
{
	char me[48];
	if (!g_env.slotAsleep || !(((AsleepFn)(*(void ***)s)[g_env.slotAsleep])(s, NULL) & 0xFFu)) return;
	c->sitClock = false;
	if (c->lying || (c->seat && lists() && has_goal(s, c->seat == 1 ? g_highchair : g_couch))) return;
	c->lying = true; c->seat = 0; c->side = lie_family(ne); c->flipWant = c->joinSit = c->ahead = false; c->waitAt = 0;
	g_stats.sleepsLying++;
	if (!g_sleepSaid) { g_sleepSaid = true; lg("infant stay: the infant %s sat and has fallen asleep: she lies on her %s from here on and wakes there; she sits up by herself, once she has learnt to, or in your hand (said once a run; counted after)", who(s, me, sizeof(me)), side_text(c->side)); }
	nt("infant_sleep_lying,%s,side=%s", who(s, me, sizeof(me)) + 5, side_text(c->side));
}
static void fed_down(LieCell *c, char *s, int id, int ns, int ne)
{
	char me[48];
	if (c->lying || in_hand(ne) || (lie_family(ne) < 0 && c->sitId == id + 1)) return;
	if (!g_env.offGoalMgr || !lists() || !has_goal(s, g_suckle) || has_goal(s, g_changing) || (c->seat && has_goal(s, c->seat == 1 ? g_highchair : g_couch))) return;
	c->sitClock = false; c->lying = true; c->seat = 0; c->side = lie_family(ns); c->flipWant = c->joinSit = c->ahead = false; c->waitAt = 0;
	c->id = -1; c->kind = LIE_IDLE; c->endPose = ns; lie_restart(c, ns); c->segSide = c->side;
	g_stats.fedDown++;
	if (!g_fedDownSaid) { g_fedDownSaid = true; lg("infant stay: the infant %s sat, was laid down by the game and is given something to drink: she lies on her %s from here on and takes it there (said once a run; counted after)", who(s, me, sizeof(me)), side_text(c->side)); }
	nt("infant_fed_lying,%s,side=%s", who(s, me, sizeof(me)) + 5, side_text(c->side));
}

static int lie_frame(char *s, int frame)
{
	bool fed = false; int state, id, ns, ne, side, kind, first, last, f; char *rec, me[48]; LieCell *c;
	if (!g_on || !g_env.lying || !s || *(void ***)s != g_env.babyVtable || frame < 0 || frame >= g_env.frames) return frame;
	if (!g_env.isInfant(s)) return older_frame(s, frame);
	grow_time(s);
	state = *(const int *)(s + g_env.offBabyState);
	if (in_set(g_env.seated, g_env.nSeated, state) && !(fed = fed_lying(s))) {
		g_stats.framesSeated++;
		if (!g_seatSaid) { g_seatSaid = true; lg("infant stay: the infant %s sits for her bath or her feeding (BabyState %Xh): her frames are the game's own (infant_lying; said once a run; counted after)", who(s, me, sizeof(me)), state); }
		return frame;
	}
	id = *(const int *)(s + g_env.offAction);
	if (g_env.playFrame && !fed) {
		f = g_env.playFrame(s, id, frame);
		if (f != frame && f >= 0 && f < g_env.frames) { g_stats.framesPlay++; return f; }
	}
	if (id < 0 || id >= *(const int *)(s + g_env.offRecords + 4)) {
		if (id < 0 && (c = lie_cell(s, false)) != NULL && c->lying) {
			if ((f = lying_play_frame(s, frame)) >= 0) return f;
			g_stats.framesBetween++;
			if (!g_betweenSaid) { g_betweenSaid = true; lg("infant stay: the infant %s, who lies, was shown frame %d with no action playing: shown as it is (said once a run; counted after)", who(s, me, sizeof(me)), frame); }
		}
		return frame;
	}
	rec = *(char **)(s + g_env.offRecords) + (unsigned)id * g_env.recSize;
	ns = *(const int *)(rec + g_env.offRecFrom);
	ne = *(const int *)(rec + g_env.offRecTo);
	c = lie_cell(s, true);
	c->calm = fed;
	if (lie_family(ns) >= 0 && lie_family(ne) >= 0) sleeps(c, s, ne);
	if (lie_family(ns) >= 0) fed_down(c, s, id, ns, ne);
	if (!c->lying) {
		g_stats.framesSitting++; c->sitId = id + 1;
		if (c->joinSit) { c->joinSit = false; s[g_env.offAlign] = 1; }
		return frame;
	}
	if ((lie_family(ns) >= 0 || in_hand(ns)) && (lie_family(ne) >= 0 || in_hand(ne))) {
		if (lie_family(ne) >= 0 && lie_family(ne) != c->side) { c->side = lie_family(ne); g_stats.sideTurns++; }
		c->id = -1; c->kind = LIE_IDLE; c->endPose = ne; lie_restart(c, ne); c->segSide = c->side;
		return frame;
	}
	side = c->side;
	kind = in_hand(ne) ? LIE_LIFT : in_hand(ns) ? LIE_LAY : LIE_IDLE;
	first = kind == LIE_LIFT ? g_env.liftFirst[side] : kind == LIE_LAY ? g_env.layFirst[side] : 0;
	last  = kind == LIE_LIFT ? g_env.liftLast[side]  : kind == LIE_LAY ? g_env.layLast[side]  : 0;
	g_stats.framesLying++;
	if (kind != LIE_IDLE && last > 0) {
		if (c->id != id || c->kind != kind) { c->id = id; c->kind = kind; c->pos = 0; }
		else if (c->pos < last - first) c->pos++;
		lie_restart(c, -1); c->segSide = side;
		if (kind == LIE_LIFT) {
			g_stats.framesLift++;
			if (!g_liftSaid) { g_liftSaid = true; lg("infant stay: the infant %s is picked up from her %s: the game's own way into the hand from it is shown (script %Xh; infant_lying; said once a run)", who(s, me, sizeof(me)), side_text(side), id); }
		} else {
			g_stats.framesLay++;
			if (!g_laySaid) { g_laySaid = true; lg("infant stay: the infant %s is put down: the game's own way from the hand onto her %s is shown (script %Xh; infant_lying; said once a run)", who(s, me, sizeof(me)), side_text(side), id); }
		}
		return first + c->pos;
	}
	if (!fed && (f = lying_play_frame(s, frame)) >= 0) { c->id = id; c->kind = LIE_IDLE; return f; }
	if (c->flipWant) { lie_restart(c, c->id < 0 ? c->endPose : -1); lie_turn(c); side = c->side; }
	f = lie_idle(c, s, side);
	c->id = id; c->kind = LIE_IDLE;
	if (!g_lieSaid) { g_lieSaid = true; lg("infant stay: the infant %s lies on her %s: a frame of script %Xh (from pose %d to %d) is shown as one of her %s's idles (infant_lying; said once a run; counted after)", who(s, me, sizeof(me)), side_text(side), id, ns, ne, side_text(side)); }
	return f;
}

extern "C" int __cdecl infantstay_lie_frame(void *sprite, int frame)
{
	int r = frame;
	__try { r = lie_frame((char *)sprite, frame); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = frame; }
	return r;
}

extern "C" void __cdecl infantstay_frame_at(char *frame)
{
	int *word = (int *)(frame - g_env.offFrameWord);
	*word = infantstay_lie_frame(*(void **)(frame - g_env.offFrameThis), *word);
}
__declspec(naked) static void frame_stub(void)
{
	__asm {
		pushad
		push  ebp
		call  infantstay_frame_at
		add   esp, 4
		popad
		mov   ecx, ebp
		sub   ecx, dword ptr [g_frameThisOff]
		mov   ecx, dword ptr [ecx]
		ret
	}
}

static void put_down(char *baby, int id)
{
	LieCell *c; char me[48]; int side; bool shift;
	if (!g_on || !g_env.lying || !baby) return;
	shift = g_env.shiftDown && g_env.shiftDown();
	if (!g_env.isInfant(baby)) { if (g_env.downAny) g_env.downAny(baby, id == g_env.statePlain, shift); return; }
	side = shift && !g_env.layBack ? LIE_TUMMY : LIE_BACK;
	c = lie_cell(baby, true);
	c->id = -1; c->kind = LIE_LAY; c->flipWant = c->joinSit = false; c->waitAt = 0; lie_restart(c, -1);
	c->seat = seat_of(baby, id);
	c->lying = c->seat ? false : g_env.sit ? (id == g_env.statePlain && shift) : true; c->ahead = false;
	if (!c->lying) {
		g_stats.putDownsSit++;
		if (!g_sitSaid) { g_sitSaid = true; lg("infant stay: the infant %s was put down: she sits there, in the game's own frames (infant_sit; shift held as she is put on the floor lays her on her %s; said once a run; counted after)", who(baby, me, sizeof(me)), g_env.layBack ? "back" : "tummy"); }
		nt("infant_put_down,%s,side=sit", who(baby, me, sizeof(me)) + 5);
		return;
	}
	c->side = side; c->segSide = side;
	if (side == LIE_TUMMY) {
		g_stats.putDownsTummy++;
		if (!g_tummySaid) { g_tummySaid = true; lg("infant stay: the infant %s was put down with shift held: she lies on her tummy (infant_lying; said once a run; counted after)", who(baby, me, sizeof(me))); }
	} else {
		g_stats.putDownsBack++;
		if (shift && !g_backSaid) { g_backSaid = true; lg("infant stay: the infant %s was put down with shift held: she lies on her back (lie_down_on_back; shift+right-click rolls her over; said once a run; counted after)", who(baby, me, sizeof(me))); }
	}
	nt("infant_put_down,%s,side=%s", who(baby, me, sizeof(me)) + 5, side_text(side));
}

void infantstay_put_down(void *baby, int id)
{
	__try { put_down((char *)baby, id); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

int infantstay_lie_side(void *baby)
{
	LieCell *c = lie_cell(baby, false);
	return c ? (c->lying ? c->side : 2) : -1;
}

static bool has_goal(char *baby, int goal)
{
	char *gm = *(char **)(baby + g_env.offGoalMgr), *arr; int n, i;
	if (!gm || goal < 0) return false;
	arr = *(char **)(gm + g_env.offGmGoals); n = *(const int *)(gm + g_env.offGmGoalCount);
	if (!arr || n <= 0 || n > 256) return false;
	for (i = 0; i < n; i++) if (*(const int *)(arr + (unsigned)i * g_env.goalStride + g_env.offTokGoal) == goal) return true;
	return false;
}

static bool sits(char *baby)
{
	LieCell *c; int state;
	if (!g_on || !g_env.lying || !g_env.sit || !baby || *(void ***)baby != g_env.babyVtable || !g_env.isInfant(baby)) return false;
	c = lie_cell(baby, false);
	if (c && c->lying) return false;
	state = *(const int *)(baby + g_env.offBabyState);
	if (in_set(g_env.seated, g_env.nSeated, state) || state == g_env.stateChairTub || state == g_env.stateTableCouch || (g_env.readTo && (state == g_env.stateBook || state == g_env.stateReading))) return false;
	if (((HostFn)g_env.fnInHostAlpo)(baby, NULL)) return false;
	if (c && c->seat) {
		if (lists() && has_goal(baby, c->seat == 1 ? g_highchair : g_couch)) return false;
		c->seat = 0;
	}
	return true;
}

static bool on_floor(char *baby, bool *lying)
{
	LieCell *c = lie_cell(baby, false); int state = *(const int *)(baby + g_env.offBabyState);
	if (in_set(g_env.seated, g_env.nSeated, state) || state == g_env.stateChairTub || state == g_env.stateTableCouch || state == g_env.stateHandsIn || (g_env.stateHeld > 0 && state == g_env.stateHeld)
	    || (g_env.readTo && (state == g_env.stateBook || state == g_env.stateReading))) return false;
	if (g_env.fnInHostAlpo && ((HostFn)g_env.fnInHostAlpo)(baby, NULL)) return false;
	if (c && c->seat && g_env.offGoalMgr && lists() && has_goal(baby, c->seat == 1 ? g_highchair : g_couch)) return false;
	*lying = g_env.lying && c && (c->lying || c->joinSit);
	return true;
}
static bool playing(char *baby)
{
	return g_env.offGoalMgr && ((g_env.playGoal && has_goal(baby, g_env.playGoal())) || (g_env.lieGoal && has_goal(baby, g_env.lieGoal())));
}

static void leave_infancy(char *baby, const char *when)
{
	LieCell *c; unsigned i; char me[48];
	if (!g_env.sk.ready(baby) || !g_env.sk.leave(baby)) return;
	if ((c = lie_cell(baby, false)) != NULL) memset(c, 0, sizeof(*c));
	for (i = 0; i < INFANTSTAY_LIE_BABIES; i++) if (g_hungry[i].baby == baby) memset(&g_hungry[i], 0, sizeof(g_hungry[i]));
	g_stats.leftInfancy++;
	lg("infant stay: the infant %s has learnt all an infant learns and leaves infancy, %s: from here on she belly-crawls, has the goals of a belly-crawler and eats what they eat", who(baby, me, sizeof(me)), when);
	nt("infant_grown,%s,when=%s", who(baby, me, sizeof(me)) + 5, when);
}

static void grow_time(char *baby)
{
	HungerCell *h; unsigned now, dt; int what; bool lying = false;
	now = g_env.now(); h = hunger_cell(baby);
	dt = h->floorAt ? now - h->floorAt : 0; if (dt > 1000u) dt = 1000u;
	h->floorAt = now ? now : 1;
	if (!on_floor(baby, &lying) || cries(baby) || (((AsleepFn)(*(void ***)baby)[g_env.slotAsleep])(baby, NULL) & 0xFFu)) return;
	what = g_env.sk.next(baby);
	if (what < 0 || (lying && what != SK_HEAD)) return;
	h->floorTime += lying ? 2u * dt : dt;
	if (!h->floorNeed) h->floorNeed = 2u * (unsigned)roll_draw((int)g_env.rollGapMs, 2 * (int)g_env.rollGapMs);
	if (h->floorTime < h->floorNeed) return;
	h->floorTime = h->floorNeed = 0;
	g_env.sk.practise(baby, what); g_stats.floorPractice[lying ? 0 : 1]++;
}

static void grow_tick(char *baby)
{
	bool lying = false;
	if (!g_on || !baby || !g_env.isInfant(baby)) return;
	grow_time(baby);
	if (g_env.sk.next(baby) < 0 && on_floor(baby, &lying) && !lying && !cries(baby) && !playing(baby)
	    && !(((AsleepFn)(*(void ***)baby)[g_env.slotAsleep])(baby, NULL) & 0xFFu)) leave_infancy(baby, "as she sits");
}

static void grown_as_put_down(void *baby)
{
	__try { if (g_on && baby && g_env.isInfant(baby)) leave_infancy((char *)baby, "as she is put down"); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

static int lies(char *baby)
{
	LieCell *c; int state;
	if (!g_on || !g_env.lying || !baby || *(void ***)baby != g_env.babyVtable || !g_env.isInfant(baby)) return -1;
	c = lie_cell(baby, false);
	if (!c || !c->lying) return -1;
	state = *(const int *)(baby + g_env.offBabyState);
	if (in_set(g_env.seated, g_env.nSeated, state) || state == g_env.stateChairTub || state == g_env.stateTableCouch || (g_env.stateHeld > 0 && state == g_env.stateHeld) || (g_env.readTo && (state == g_env.stateBook || state == g_env.stateReading))) return -1;
	return ((HostFn)g_env.fnInHostAlpo)(baby, NULL) ? -1 : c->side;
}
int infantstay_lies(void *baby)
{
	int side = -1;
	__try { side = lies((char *)baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; side = -1; }
	return side;
}
int infantstay_lie_wait(void *baby)
{
	LieCell *c; int at; unsigned now;
	if (!g_on || !baby || !g_env.now || (c = lie_cell(baby, false)) == NULL || !c->lying) return 0;
	now = g_env.now(); c->waitAt = now ? now : 1;
	if (c->kind != LIE_IDLE || c->id < 0 || c->flipWant || c->nq || c->segSide != c->side) return 3;
	if (c->segA >= 0) {
		if (c->phase == LP_REST && c->segKind == LS_REST && c->segA == g_env.breathFirst[c->side]) { c->segA = -1; return 2; }
		if (c->segKind == LS_DOWN && c->segPos > 0) {
			at = c->segA <= c->segB ? c->segA + c->segPos - 1 : c->segA - (c->segPos - 1);
			c->segB = c->segA; c->segA = at; c->segPos = 1; c->segKind = LS_UP; c->phase = LP_HUB; c->next = LN_DOWN; c->restUntil = 0;
			if (at == c->segB) c->segA = -1;
		}
		return 3;
	}
	return c->phase == LP_REST ? 2 : 1;
}
void infantstay_lie_done(void *baby)
{
	LieCell *c = baby ? lie_cell(baby, false) : NULL;
	if (!c) return;
	lie_restart(c, -1); c->segSide = c->side; c->waitAt = 0;
}

bool infantstay_sits(void *baby)
{
	bool yes = false;
	__try { yes = sits((char *)baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; yes = false; }
	return yes;
}

int infantstay_happy(void *baby, void *cause)
{
	int id = -2;
	if (!g_on || !baby || !g_env.fnEmoCtor0) return id;
	__try { id = give_happy((char *)baby, cause); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; id = -2; }
	return id;
}

typedef void (__fastcall *ClicksFn)(void *host, void *edx);
typedef void *(__fastcall *AskFn)(void *self, void *edx);
typedef int (__fastcall *HitFn)(void *ballz, void *edx, const int *rect, void *state, const int *point);
static SlotPatch g_clicks[1];
static void     *g_clicksOrig;
static bool      g_dblUsed;
static bool      g_flipSaid[2], g_flipSitSaid, g_flipBusySaid, g_pressSaid;
enum { PRESS_MS = 700, PRESS_PX = 16, PRESS_CLICK_MS = 250 };
static struct { void *baby, *clicked; unsigned t; int at[2]; } g_press;
enum { CLICK_STOCK = 0, CLICK_HIDE = 1, CLICK_LATE = 2 };

void *infantstay_clicks_value(void) { return g_clicks[0].replacement; }

static bool click_on(char *baby, const char *shl)
{
	void **vt = *(void ***)baby; const int *r, *p = (const int *)(shl + g_env.offPoint); void *ballz;
	if (*g_env.userGrabCell || (*g_env.userStopCell && *g_env.userStopCell != (void *)baby)) return false;
	if (((AskFn)vt[g_env.slotGrabbing])(baby, NULL)) return false;
	r = (const int *)((AskFn)vt[g_env.slotRect])(baby, NULL);
	if (!r || p[0] < r[0] || p[0] >= r[2] || p[1] < r[1] || p[1] >= r[3]) return false;
	ballz = *(void **)(baby + g_env.offBallz);
	return ballz && ((HitFn)g_env.hitTest)(ballz, NULL, r, baby + g_env.offBallState, p) >= 0;
}

static int turnable(char *baby, const LieCell *c)
{
	if (c->kind == LIE_LIFT || rolling(c) || in_set(g_env.seated, g_env.nSeated, *(const int *)(baby + g_env.offBabyState))) return 0;
	if (((AsleepFn)(*(void ***)baby)[g_env.slotAsleep])(baby, NULL) & 0xFFu) return 0;
	if (c->kind == LIE_LAY) return 2;
	return c->id < 0 || (g_env.liePlaying && g_env.liePlaying(baby)) ? 2 : 1;
}

static void flip(char *baby)
{
	LieCell *c = lie_cell(baby, false); char me[48]; int to, can;
	if (!g_env.isInfant(baby)) { if (g_env.turnAny) { g_stats.flipsOlder++; g_env.turnAny(baby); } return; }
	if (!c || !c->lying) {
		g_stats.flipsSitting++;
		if (!g_flipSitSaid) { g_flipSitSaid = true; lg("infant stay: shift+right-click on the infant %s, who sits: there is nothing to turn over (put down on the floor with shift held she lies; infant_flip; said once a run; counted after)", who(baby, me, sizeof(me))); }
		return;
	}
	can = turnable(baby, c);
	if (!can) {
		g_stats.flipsBusy++;
		if (!g_flipBusySaid) { g_flipBusySaid = true; lg("infant stay: shift+right-click on the infant %s, who is asleep, in the hand, in the bath, at her bottle or still rolling: she is not turned (infant_flip; said once a run; counted after)", who(baby, me, sizeof(me))); }
		nt("infant_flip,%s,side=busy", who(baby, me, sizeof(me)) + 5);
		return;
	}
	to = c->side == LIE_BACK ? LIE_TUMMY : LIE_BACK;
	if (can == 1) lie_turn(c); else { c->flipWant = true; if (g_env.lieStop) g_env.lieStop(baby); }
	if (to == LIE_BACK) g_stats.flipsBack++; else g_stats.flipsTummy++;
	if (!g_flipSaid[to]) { g_flipSaid[to] = true; lg("infant stay: shift+right-click on the infant %s: she rolls onto her %s, the game's own roll (frames %d-%d; infant_flip; said once a run for each side; counted after)", who(baby, me, sizeof(me)), side_text(to), g_env.rollFirst[to], g_env.rollLast[to]); }
	nt("infant_flip,%s,side=%s", who(baby, me, sizeof(me)) + 5, side_text(to));
}

static bool lies_older(char *baby) { return g_env.liesAny && !g_env.isInfant(baby) && g_env.liesAny(baby) != 0; }
static bool flip_asked(char *baby) { return *(void ***)baby == g_env.babyVtable && g_env.shiftDown && g_env.shiftDown() && (g_env.isInfant(baby) || lies_older(baby)); }

static int press_before(char *host, char **shlOut)
{
	char *shl, *baby = host - g_env.offHost, me[48]; const int *p; const LieCell *c; unsigned now; int dx, dy;
	if (!g_on || !g_env.flip || !host) return CLICK_STOCK;
	shl = *(char **)g_env.shlCell; *shlOut = shl;
	if (!shl) return CLICK_STOCK;
	if (g_press.baby == baby) {
		if (!shl[g_env.offRight]) { g_press.baby = NULL; g_press.clicked = baby; return CLICK_STOCK; }
		p = (const int *)(shl + g_env.offPoint); now = g_env.now(); dx = p[0] - g_press.at[0]; dy = p[1] - g_press.at[1];
		if (now - g_press.t < PRESS_CLICK_MS || (now - g_press.t < PRESS_MS && dx <= PRESS_PX && dx >= -PRESS_PX && dy <= PRESS_PX && dy >= -PRESS_PX)) return CLICK_STOCK;
		nt("infant_flip,%s,side=lifted,held=%u,dx=%d,dy=%d", who(baby, me, sizeof(me)) + 5, now - g_press.t, dx, dy);
		g_press.baby = NULL; g_stats.pressLifts++;
		return CLICK_LATE;
	}
	if (!shl[g_env.offRight] || shl[g_env.offRight + 1] || !flip_asked(baby)) return CLICK_STOCK;
	if (!lies_older(baby)) { c = lie_cell(baby, false); if (!c || !c->lying || in_set(g_env.seated, g_env.nSeated, *(const int *)(baby + g_env.offBabyState))) return CLICK_STOCK; }
	if (!click_on(baby, shl)) return CLICK_STOCK;
	p = (const int *)(shl + g_env.offPoint);
	g_press.baby = baby; g_press.t = g_env.now(); g_press.at[0] = p[0]; g_press.at[1] = p[1]; g_stats.pressHeld++;
	if (!g_pressSaid) { g_pressSaid = true; lg("infant stay: the right button pressed with shift on %s, who lies: she is picked up only if it is held or moved; a click rolls her over (infant_flip; said once a run; counted after)", who(baby, me, sizeof(me))); }
	return CLICK_HIDE;
}

static void clicked(char *host)
{
	const char *shl; char *baby = host - g_env.offHost; bool one;
	if (!g_on || !g_env.flip || !host) return;
	shl = *(const char **)g_env.shlCell;
	if (!shl) return;
	one = g_press.clicked == baby;
	if (one) g_press.clicked = NULL;
	if (!shl[g_env.offRDouble]) g_dblUsed = false;
	else if (!one && !g_dblUsed && !shl[g_env.offRDouble + 1] && flip_asked(baby) && click_on(baby, shl)) one = g_dblUsed = true;
	if (one) flip(baby);
}

typedef void *(__fastcall *SetGrabFn)(void *self, void *edx, void *by, void *from);
static bool g_bathSaid;
static void bath_lift(char *baby)
{
	const char *shl; void **vt, *stop, *ballz; const int *r, *p; char me[48];
	if (!g_on || !g_env.flip || !g_env.stateBath || *(void ***)baby != g_env.babyVtable || *(const int *)(baby + g_env.offBabyState) != g_env.stateBath) return;
	shl = *(const char **)g_env.shlCell;
	if (!shl || !shl[g_env.offRight] || shl[g_env.offRight + 1]) return;
	vt = *(void ***)baby;
	if (((AskFn)vt[g_env.slotGrabbing])(baby, NULL)) return;
	p = (const int *)(shl + g_env.offPoint); r = (const int *)((AskFn)vt[g_env.slotRect])(baby, NULL); ballz = *(void **)(baby + g_env.offBallz);
	if (!r || !ballz || p[0] < r[0] || p[0] >= r[2] || p[1] < r[1] || p[1] >= r[3] || ((HitFn)g_env.hitTest)(ballz, NULL, r, baby + g_env.offBallState, p) < 0) return;
	stop = *g_env.userStopCell;
	if (*g_env.userGrabCell || (stop && stop != (void *)baby && *(void ***)stop == g_env.babyVtable)) { g_stats.bathBlocked++; return; }
	g_stats.bathLifts++;
	if (!g_bathSaid) {
		g_bathSaid = true;
		lg("infant stay: a right click on %s, in the bath, which the game did not answer (%s): she is picked up (said once a run; counted after)", who(baby, me, sizeof(me)),
		   stop && stop != (void *)baby ? "something in front of the tub took it" : "a helping hand is busy, or the click was off her head");
	}
	nt("bath_lift,%s,stop=%08X", who(baby, me, sizeof(me)) + 5, stop ? (unsigned)(size_t)*(void **)stop : 0u);
	((SetGrabFn)vt[g_env.slotSetGrabbing])(baby, NULL, *g_env.cursorCell, NULL);
	((NewStateFn)g_env.newState)(baby, NULL, g_env.stateHeld);
}

static void __fastcall clicks_slot(void *host, void *edx)
{
	char *shl = NULL, was; int how = CLICK_STOCK, at[2], *p;
	__try { how = press_before((char *)host, &shl); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; how = CLICK_STOCK; }
	if (how == CLICK_STOCK) ((ClicksFn)g_clicksOrig)(host, edx);
	else {
		was = shl[g_env.offRight + 1]; p = (int *)(shl + g_env.offPoint); at[0] = p[0]; at[1] = p[1];
		shl[g_env.offRight + 1] = how == CLICK_HIDE ? 1 : 0;
		if (how == CLICK_LATE) { p[0] = g_press.at[0]; p[1] = g_press.at[1]; }
		((ClicksFn)g_clicksOrig)(host, edx);
		shl[g_env.offRight + 1] = was; p[0] = at[0]; p[1] = at[1];
	}
	__try { if (host && how == CLICK_STOCK) bath_lift((char *)host - g_env.offHost); clicked((char *)host); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

typedef int (__fastcall *StageFn)(void *self, void *edx, int skill);
static BytePatch g_throw;
static bool      g_throwSaid;

static int __fastcall throw_grasp(void *baby, void *, int skill)
{
	int stage = ((StageFn)(*(void ***)baby)[g_env.slotGetStage])(baby, NULL, skill); char me[48];
	__try {
		if (g_on && stage > 3 && g_env.isInfant(baby)) {
			stage = 3; g_stats.noThrows++;
			if (!g_throwSaid) { g_throwSaid = true; lg("infant stay: the infant %s throws no food, though her grasp would let her (infant_no_food_throw; said once a run; counted after)", who(baby, me, sizeof(me))); }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
	return stage;
}

static BytePatch g_highBottle, g_highFood;

static char *chair_no(void *held, char *frame)
{
	char *baby = *(char **)(frame - g_env.highBabyBelow); int type, flavor;
	return g_on && baby && held && *(void ***)baby == g_env.babyVtable && g_env.isInfant(baby) && !suckle_kind((char *)held, &type, &flavor) ? baby : NULL;
}
static unsigned __fastcall chair_bottle(void *held, char *frame)
{
	unsigned r = ((AsleepFn)(*(void ***)held)[g_env.slotIsBottle])(held, NULL); char *baby, me[48];
	if (!(r & 0xFFu)) return r;
	__try {
		baby = chair_no(held, frame);
		if (baby) {
			r &= ~0xFFu; g_stats.chairBottle++;
			if (!g_chairBottleSaid) { g_chairBottleSaid = true; lg("infant stay: the infant %s, in the high chair, is not given the bottle you hold: it is not milk and not her medicine (infant_milk_only; said once a run; counted after)", who(baby, me, sizeof(me))); nt("infant_chair_food,%s,what=bottle,given=0", who(baby, me, sizeof(me)) + 5); }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
	return r;
}
static int __fastcall chair_food(void *held, char *frame, int adj)
{
	int r = ((AdjFn)(*(void ***)held)[g_env.slotAdjValue])(held, NULL, adj); char *baby, me[48];
	if (r < g_env.highFoodLine) return r;
	__try {
		baby = chair_no(held, frame);
		if (baby) {
			r = 0; g_stats.chairFood++;
			if (!g_chairFoodSaid) { g_chairFoodSaid = true; lg("infant stay: the infant %s, in the high chair, is not fed what you hold (a spoon, a jar or other food): an infant drinks only milk (infant_milk_only; said once a run; counted after)", who(baby, me, sizeof(me))); nt("infant_chair_food,%s,what=food,given=0", who(baby, me, sizeof(me)) + 5); }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
	return r;
}
__declspec(naked) static void chair_bottle_stub(void) { __asm { mov edx, ebp } __asm { jmp chair_bottle } }
__declspec(naked) static void chair_food_stub(void)   { __asm { mov edx, ebp } __asm { jmp chair_food } }

bool infantstay_may_hold(void *baby)
{
	bool yes = true;
	if (!g_on || !baby) return true;
	__try { yes = !g_env.isInfant(baby) || may_hold((char *)baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; yes = true; }
	return yes;
}

bool infantstay_holds_on(void *baby)
{
	bool yes = false; int grasp, st; char me[48];
	if (!g_on || !baby) return false;
	__try {
		grasp = g_env.sk.grasp(baby);
		if (g_env.isInfant(baby)) {
			grip_practice((char *)baby, grasp, true);
			if (grasp < 2) {
				g_stats.tooYoung++;
				if (!g_youngSaid) { g_youngSaid = true; lg("infant stay: the infant %s's hand does not hold a toy yet (grasp %d; from 2 on it can hold a small one, and every touch is practice; said once a run; counted after)", who(baby, me, sizeof(me)), grasp); }
				return false;
			}
		}
		st = steady(grasp);
		yes = st >= 0 ? st == 0 : !(((AsleepFn)(g_fumbleOrig ? g_fumbleOrig : (*(void ***)baby)[g_env.slotFumble]))(baby, NULL) & 0xFFu);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; yes = false; }
	return yes;
}

void infantstay_touched(void *baby)
{
	if (!g_on || !baby) return;
	__try { if (g_env.isInfant(baby)) grip_practice((char *)baby, g_env.sk.grasp(baby), false); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

bool infantstay_reaches(void *baby)
{
	bool yes = true;
	if (!g_on || !baby) return true;
	__try { yes = !g_env.isInfant(baby) || g_env.sk.grasp(baby) >= 1; }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; yes = true; }
	return yes;
}

static void __fastcall drop_plain_newstate(void *baby, void *edx, int id)
{
	grown_as_put_down(baby);
	infantstay_put_down(baby, id);
	((NewStateFn)g_env.newState)(baby, edx, id);
}

static BytePatch g_page[INFANTSTAY_PAGE_CALLS];
static Heard     g_read[16];
static bool      g_readSaid;

static void page_turned(int ev, char *book)
{
	char **list, *s, her[48]; int n, i; void *room; unsigned t;
	if (!g_on || !g_env.readTo || ev != g_env.eventPage || !book) return;
	g_stats.pageTurns++;
	room = room_of(book);
	list = *(char ***)((const char *)g_env.fastList + g_env.offListData);
	n = *(const int *)((const char *)g_env.fastList + g_env.offListCount);
	if (!list || n <= 0) return;
	if (n > 512) n = 512;
	t = now_ms();
	for (i = 0; i < n; i++) {
		s = list[i];
		if (!s || s == book || !is_baby(s) || !g_env.isInfant(s) || *(const int *)(s + g_env.offBabyState) != g_env.stateReading) continue;
		if (room && room_of(s) != room) continue;
		if (((AsleepFn)(*(void ***)s)[g_env.slotAsleep])(s, NULL) & 0xFFu) { g_stats.readAsleep++; continue; }
		if (!gap_due(g_read, sizeof(g_read) / sizeof(g_read[0]), s, t, g_env.readGapMs)) { g_stats.readTooSoon++; continue; }
		((SootheFn)(*(void ***)s)[g_env.slotSoothe])(s, NULL, g_env.sootheBy);
		((VocScriptFn)(*(void ***)s)[g_env.slotVocScript])(s, NULL, ((GiggleFn)(*(void ***)s)[g_env.slotGiggle])(s, NULL), g_env.giggleDrama);
		g_stats.readJoys++;
		if (!g_readSaid) {
			g_readSaid = true;
			lg("infant stay: the infant %s is read to: a page turned and she is answered as praise answers her, soothed (%d) and a giggle (infant_read_to; at most once in %u s for each infant; said once a run; counted after)",
			   who(s, her, sizeof(her)), g_env.sootheBy, g_env.readGapMs / 1000u);
		}
		nt("infant_read_to,%s", who(s, her, sizeof(her)) + 5);
	}
}

void infantstay_page_turned(int ev, void *book)
{
	__try { page_turned(ev, (char *)book); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

static void __cdecl page_push(int ev, void *a, void *b, void *c)
{
	((PushEventFn)g_env.pushEvent)(ev, a, b, c);
	infantstay_page_turned(ev, a);
}

typedef int      (__fastcall *ActionFn)(void *self, void *edx, int id, int variant, int flag);
typedef unsigned (__fastcall *NoArgFn)(void *self, void *edx);
enum { UP_NO, UP_PLAIN, UP_CUED };
static void *g_actOrig[2];
static unsigned char g_upKind[INFANTSTAY_MAX_SCRIPTS], g_upSaid[INFANTSTAY_MAX_SCRIPTS];
static unsigned char g_kneel[INFANTSTAY_MAX_SCRIPTS];
static unsigned g_photoAt;
static bool g_photoSeen, g_photoSaid;
static void *g_actIn;
static void *g_offIn;

static bool kneel_open(void)
{
	return g_env.kneelPhoto && g_photoSeen && now_ms() - g_photoAt < g_env.kneelMs;
}

bool infantstay_kneel_open(void) { return g_on && kneel_open(); }

static int action_use(char *baby, int id)
{
	char me[48]; int to; unsigned i; bool crawl;
	if (!g_on || !baby || g_actIn == baby) return id;
	if (g_env.landAny && !g_env.isInfant(baby) && (to = g_env.landAny(baby, id)) != id) return to;
	if (id < 0 || id >= g_env.scripts || !g_upKind[id]) return id;
	crawl = in_set(g_env.crawls, g_env.nCrawls, id);
	if (!g_env.isInfant(baby)) {
		if (!g_env.bellyIdles || (!crawl && id != g_env.foursIdle)) return id;
		if (((NoArgFn)(*(void ***)baby)[g_env.slotAbleCrawl])(baby, NULL) & 0xFF) return id;
		to = crawl ? g_env.bellyCrawl : g_env.tummyIdle;
		if (crawl) g_stats.bellyCrawls++; else g_stats.bellyIdles++;
		if (!(g_upSaid[id] & 2)) { g_upSaid[id] |= 2; lg("infant stay: %s can not crawl yet (slot %u): her script %Xh %s is played as %Xh, on her belly (belly_crawl_idles; said once a run for each script; counted after)",
			who(baby, me, sizeof(me)), g_env.slotAbleCrawl, id, crawl ? "(a crawl on all fours)" : "(all fours)", to); }
		return to;
	}
	if (!g_env.noUp) return id;
	if (g_upKind[id] == UP_CUED) {
		g_stats.upCued++;
		if (!(g_upSaid[id] & 1)) { g_upSaid[id] |= 1; lg("infant stay: the infant %s plays script %Xh, which is not a sitting one, as it is: it cues something her state may wait for (infant_no_crawl; said once a run for each script; counted after)", who(baby, me, sizeof(me)), id); }
		return id;
	}
	if (g_kneel[id] && kneel_open()) {
		g_stats.kneelsLet++;
		if (!(g_upSaid[id] & 8)) { g_upSaid[id] |= 8; lg("infant stay: the infant %s kneels for the camera: script %Xh, on her knees, is played as it is (until %u s after the last photo; infant_kneel_photo; said once a run for each script; counted after)", who(baby, me, sizeof(me)), id, g_env.kneelMs / 1000u); }
		return id;
	}
	if (crawl && g_offIn == baby) {
		g_stats.upBack++;
		if (!(g_upSaid[id] & 4)) { g_upSaid[id] |= 4; lg("infant stay: the infant %s is out of the room: the game crawls her back in, on her belly (%Xh for %Xh; infant_no_crawl; said once a run; counted after)", who(baby, me, sizeof(me)), g_env.bellyCrawl, id); }
		return g_env.bellyCrawl;
	}
	to = g_env.sitIdle;
	for (i = 0; i < g_env.nUpTwins; i++) if (g_env.upTwins[2 * i] == id) to = g_env.upTwins[2 * i + 1];
	g_stats.upSat++;
	if (crawl) g_stats.upCrawls++;
	if (!(g_upSaid[id] & 1)) { g_upSaid[id] |= 1; lg("infant stay: the infant %s stays sitting: script %Xh%s is played as %Xh (infant_no_crawl; said once a run for each script; counted after)", who(baby, me, sizeof(me)), id, crawl ? " (a crawl on all fours)" : "", to); }
	return to;
}

int infantstay_action_use(void *baby, int id)
{
	int r = id;
	__try { r = action_use((char *)baby, id); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; r = id; }
	return r;
}

static int __fastcall action_slot(void *baby, void *edx, int id, int variant, int flag)
{
	void *was = g_actIn; int r = -1, use = infantstay_action_use(baby, id);
	g_actIn = baby;
	__try { r = ((ActionFn)g_actOrig[0])(baby, edx, use, variant, flag); }
	__finally { g_actIn = was; }
	return r;
}

static unsigned __fastcall offscreen_slot(void *baby, void *edx)
{
	void *was = g_offIn; unsigned r = 0;
	g_offIn = baby;
	__try { r = ((NoArgFn)g_actOrig[1])(baby, edx); }
	__finally { g_offIn = was; }
	return r;
}

static BytePatch g_camera;

static void photo_taken(int ev)
{
	if (!g_on || !g_env.kneelPhoto || ev != g_env.eventCamera) return;
	g_stats.photos++;
	g_photoAt = now_ms(); g_photoSeen = true;
	if (!g_photoSaid) {
		g_photoSaid = true;
		lg("infant stay: a photo: for %u s after the last one an infant's scripts on her knees are played as they are (infant_kneel_photo, infant_kneel_photo_s; said once a run; counted after)", g_env.kneelMs / 1000u);
	}
	nt("infant_kneel_photo,%u", g_env.kneelMs / 1000u);
}

void infantstay_photo_taken(int ev)
{
	__try { photo_taken(ev); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_stats.faults++; }
}

static void __cdecl camera_push(int ev, void *a, void *b, void *c)
{
	((PushEventFn)g_env.pushEvent)(ev, a, b, c);
	infantstay_photo_taken(ev);
}

static void undo(void)
{
	unsigned i;
	if (g_camera.installed) bytepatch_remove(g_camera);
	memset(&g_camera, 0, sizeof(g_camera)); g_photoSeen = false;
	if (g_act[0].replacement && g_env.babyVtable) patch_slots_remove(g_env.babyVtable, g_env.babySlots, g_act, 2);
	memset(g_act, 0, sizeof(g_act)); memset(g_actOrig, 0, sizeof(g_actOrig)); g_actIn = g_offIn = NULL;
	if (g_clicks[0].replacement && g_env.hostVtable) patch_slots_remove(g_env.hostVtable, g_env.hostSlots, g_clicks, 1);
	memset(g_clicks, 0, sizeof(g_clicks)); g_clicksOrig = NULL; g_press.baby = NULL; g_dblUsed = false;
	if (g_drink[0].replacement && g_env.drinkVtable) patch_slots_remove(g_env.drinkVtable, g_env.drinkSlots, g_drink, 1);
	memset(g_drink, 0, sizeof(g_drink)); g_drinkOrig = g_calm = NULL;
	if (g_highFood.installed) bytepatch_remove(g_highFood);
	if (g_highBottle.installed) bytepatch_remove(g_highBottle);
	memset(&g_highFood, 0, sizeof(g_highFood)); memset(&g_highBottle, 0, sizeof(g_highBottle));
	if (g_throw.installed) bytepatch_remove(g_throw);
	memset(&g_throw, 0, sizeof(g_throw));
	for (i = 0; i < INFANTSTAY_PAGE_CALLS; i++) if (g_page[i].installed) bytepatch_remove(g_page[i]);
	memset(g_page, 0, sizeof(g_page));
	if (g_dropPlain.installed) bytepatch_remove(g_dropPlain);
	if (g_frame.installed) bytepatch_remove(g_frame);
	memset(&g_frame, 0, sizeof(g_frame)); memset(&g_dropPlain, 0, sizeof(g_dropPlain));
	if (g_wiggle.installed) bytepatch_remove(g_wiggle);
	if (g_angry.installed) bytepatch_remove(g_angry);
	if (g_fumble[0].replacement && g_env.babyVtable) patch_slots_remove(g_env.babyVtable, g_env.babySlots, g_fumble, 1);
	memset(g_fumble, 0, sizeof(g_fumble)); g_fumbleOrig = NULL; memset(&g_angry, 0, sizeof(g_angry)); memset(&g_wiggle, 0, sizeof(g_wiggle));
	if (g_disc.installed) bytepatch_remove(g_disc);
	if (g_voice.installed) bytepatch_remove(g_voice);
	if (g_run.installed) bytepatch_remove(g_run);
	if (g_empty.installed) bytepatch_remove(g_empty);
	if (g_todo.installed) bytepatch_remove(g_todo);
	memset(&g_empty, 0, sizeof(g_empty)); memset(&g_todo, 0, sizeof(g_todo)); memset(&g_run, 0, sizeof(g_run));
	if (g_add.installed) bytepatch_remove(g_add);
	for (i = 0; i < INFANTSTAY_DROPS; i++) if (g_drop[i].installed) bytepatch_remove(g_drop[i]);
	for (i = 0; i < INFANTSTAY_FACES; i++) if (g_face[i].installed) bytepatch_remove(g_face[i]);
	if (g_loco[0].replacement && g_env.locoVtable) patch_slots_remove(g_env.locoVtable, g_env.locoSlots, g_loco, 1);
	if (g_talk[0].replacement && g_env.babyVtable) patch_slots_remove(g_env.babyVtable, g_env.babySlots, g_talk, INFANTSTAY_TALK_SLOTS);
	memset(g_talk, 0, sizeof(g_talk)); memset(g_talkOrig, 0, sizeof(g_talkOrig));
	memset(g_loco, 0, sizeof(g_loco)); memset(g_face, 0, sizeof(g_face)); memset(g_drop, 0, sizeof(g_drop)); memset(&g_add, 0, sizeof(g_add));
	memset(&g_voice, 0, sizeof(g_voice)); memset(&g_disc, 0, sizeof(g_disc));
}

static int lie_side_of(const InfantStayEnv &e, int pose) { return in_set(e.sidePoses[0], e.nSidePoses[0], pose) ? 0 : in_set(e.sidePoses[1], e.nSidePoses[1], pose) ? 1 : -1; }

static bool call_patch(BytePatch &p, unsigned char *at, const unsigned char *stock, unsigned len, unsigned char op, const void *to, char *why, unsigned cap)
{
	int rel; unsigned i;
	memset(&p, 0, sizeof(p));
	p.at = at; p.stock = stock; p.len = len;
	rel = (int)((const unsigned char *)to - (at + 5));
	p.wanted[0] = op;
	memcpy(p.wanted + 1, &rel, 4);
	for (i = 5; i < len; i++) p.wanted[i] = 0x90;
	return bytepatch_install(p, why, cap);
}

static bool jcc_patch(BytePatch &p, unsigned char *at, const unsigned char *stock, const void *to, char *why, unsigned cap)
{
	int rel;
	memset(&p, 0, sizeof(p));
	if (!stock || stock[0] != 0x0F || (stock[1] & 0xF0) != 0x80) return refuse(why, cap, "the stock bytes are not a six-byte jcc");
	p.at = at; p.stock = stock; p.len = 6;
	rel = (int)((const unsigned char *)to - (at + 6));
	p.wanted[0] = stock[0]; p.wanted[1] = stock[1];
	memcpy(p.wanted + 2, &rel, 4);
	return bytepatch_install(p, why, cap);
}

bool infantstay_install(const InfantStayEnv &env, char *why, unsigned cap)
{
	char w[300]; unsigned i;
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.isInfant || !env.goalName || !env.goalCount) return refuse(why, cap, "the infant test or the registry's names were not given");
	if (!env.addGoal || !env.addGoalStock || env.addGoalLen != 5) return refuse(why, cap, "AddGoal's head was not given as five bytes");
	if (!env.todoHead || !env.todoHeadStock || !env.offTodoArr || !env.offTodoCount || env.todoSize < 0x3C || env.offTodoWeight + 4 > env.todoSize
	    || !env.updEmptyJe || !env.updEmptyJeStock || !env.updExit || !env.updGmBelowEbp)
		return refuse(why, cap, "her own ideas before the pick (1b): the to-do list or UpdateGoals' empty-list exit was not given");
	if (!env.updRunHead || !env.updRunHeadStock || env.updRunHeadLen < 5 || env.updRunHeadLen > BYTEPATCH_MAX || !env.updRunCont || !env.offGmHead || !env.offTokGoal)
		return refuse(why, cap, "a list emptied while a goal ran (1d): UpdateGoals' bytes after DispatchGoals, where its code goes on, or the goal tokens' place was not given");
	if (!env.locoVtable || !env.locoStock || env.locoSlotExecute >= env.locoSlots) return refuse(why, cap, "PerformLocomote's table or its Execute was not given");
	if (env.faceLen != 6) return refuse(why, cap, "the facing calls were not given as six bytes");
	for (i = 0; i < INFANTSTAY_FACES; i++) if (!env.face[i] || !env.faceStock[i]) return refuse(why, cap, "facing call %u was not given", i);
	for (i = 0; i < INFANTSTAY_DROPS; i++) if (!env.drop[i] || !env.dropStock[i]) return refuse(why, cap, "drop call %u was not given", i);
	if (!env.newState || !env.hand1 || !env.hand2) return refuse(why, cap, "NewState or the hands were not given");
	if (env.drinkVtable && (env.olderOnly || !env.milkOnly || !env.drinkStock || env.slotDrink >= env.drinkSlots || !env.roomRect || env.drinkEdge <= 0 || env.eventOffered <= 0 || !env.offCryStage
	    || !env.slotGotCry || env.slotGotCry >= env.babySlots || !env.slotRect || env.slotRect >= env.babySlots || !env.emptyCell))
		return refuse(why, cap, "a drink offered: the suckle goal's Filter, the room's rectangle, her cry or milk only was not given");
	if (env.slotPushEvent && (!env.drinkVtable || env.slotPushEvent >= env.babySlots || !env.userGrabCell || !env.cursorCell || !env.shlCell || !env.offPoint || !env.offBabyGm || !env.gmSlotActive
	    || !env.slotAsleep || env.slotAsleep >= env.babySlots || !env.offBabyState))
		return refuse(why, cap, "a drink offered: PushEvent's slot, the hand, the cursor, her goals or her state was not given");
	if (env.milkOnly && (!env.offTokSprite || !env.slotAdjValue || env.typeMilkBottle <= 0 || env.typeMedicine <= 0 || env.typeMilkBottle == env.typeMedicine))
		return refuse(why, cap, "the milk-only door's token sprite, types or flavor were not given");
	if (env.people && (!env.offTokSprite || !env.offTokSprite2 || env.offTokSprite == env.offTokSprite2 || !env.slotIsBaby || !env.emptyCell))
		return refuse(why, cap, "the people door's two token sprites, the baby test or the empty sprite were not given");
	if ((env.voices || env.noLearning) && (!env.voiceHead || !env.voiceHeadStock || env.headLen != 5 || env.voiceRet != 4 || env.conceptPraise == env.conceptNo))
		return refuse(why, cap, "ReactToVoiceInterpretation's head was not given as five bytes of a `ret 4` function, or praise and no are one concept");
	if (env.noLearning && (!env.discHead || !env.discHeadStock || env.discRet != 0xC))
		return refuse(why, cap, "HandleDisciplined's head was not given as five bytes of a `ret 0Ch` function");
	if (env.babyTalk) {
		if (!env.babyVtable || !env.slotIsBaby || !env.emptyCell || !env.fnVocIsSet || !env.offVocToken || !env.fastList || !env.fnInHostArea || !env.fnInHostAlpo
		    || !env.slotAsleep || !env.slotSoothe || !env.slotGiggle || !env.slotVocScript || !env.talkGapMs || env.sootheBy <= 0)
			return refuse(why, cap, "other babies' talk: the baby's table, the pending token, the rooms or praise's answer were not given");
		if (env.wordBytes != sizeof(WordTok)) return refuse(why, cap, "other babies' talk: the word token is %u bytes, the part passes on %u", env.wordBytes, (unsigned)sizeof(WordTok));
		for (i = 0; i < INFANTSTAY_TALK_SLOTS; i++)
			if (env.slotTalk[i] >= env.babySlots || !env.talkStock[i] || (i && env.slotTalk[i] == env.slotTalk[i - 1]))
				return refuse(why, cap, "other babies' talk: talk request %u (slot %u) was not given", i, env.slotTalk[i]);
	}
	if (!env.babyVtable || env.slotFumble >= env.babySlots || !env.fumbleStock || !env.reachFumbleRet || !env.offReachToy)
		return refuse(why, cap, "her grasp: the baby's table, slot %u (ShouldWeFumbleGrasp), its stock entry, the reach's return address or its toy was not given", env.slotFumble);
	if (!env.sk.motor || !env.sk.grasp || !env.sk.speech || !env.sk.has || !env.sk.next || !env.sk.tries || !env.sk.chance || !env.sk.practise || !env.sk.ready || !env.sk.leave)
		return refuse(why, cap, "her skills: one of their questions was not given");
	if (!env.now || !env.rand2 || !env.offCryStage || !env.offBabyState || !env.slotAsleep || env.slotAsleep >= env.babySlots || env.rollGapMs < 1000 || env.rollGapMs > 3600000)
		return refuse(why, cap, "her practice (30): the clock, the dice, her state, her crying stage or her sleep was not given, or the time between two tries (%u ms) is out of range", env.rollGapMs);
	if (env.toyJoy && (!env.reachAngry || !env.reachAngryStock || !env.emoCtor || !env.offPlanBaby || env.emoHappy == env.emoAngry))
		return refuse(why, cap, "toy joy: the reach plan's Angry call, the constructor, the plan's baby or the two types were not given");
	if (env.rocking && (!env.wiggleCall || !env.wiggleCallStock || !env.pushEvent || !env.rockGapMs || !env.slotIsBaby || !env.emptyCell))
		return refuse(why, cap, "rocking: the wiggle's event call, PushEventToAllChrz, the gap or the baby test was not given");
	if (((env.touchDrop && env.toyJoy) || env.rocking)
	    && (!env.fnEmoCtor0 || !env.fnEmoDtor || !env.linkAssign || !env.emptyCell || !env.offEmoMgr || !env.rand2 || env.joyLifeUnit <= 0 || env.joyStrengthLo > env.joyStrengthHi
	        || env.joyLifeLo > env.joyLifeHi || env.joyShortLo > env.joyShortHi || env.joyShortPct < 0 || env.joyShortPct > 100 || env.joyStrengthHi > 75 || env.joyPriority <= 0))
		return refuse(why, cap, "the Happy token: its constructor, destructor, link, manager, random source or numbers were not given (or a strength over 75, which E1 takes for a goal's end)");
	if (env.smallToys && !env.takeGoal) return refuse(why, cap, "small toys: the hand-off's goal was not given");
	if ((env.playTakes || env.playInstead || env.playGoal || env.playFrame)
	    && (!env.playTakes || !env.playInstead || !env.playGoal || !env.playFrame || !env.babyVtable || !env.fnInHostAlpo || !env.offGoalMgr || !env.offGmGoals || !env.offGmGoalCount || env.goalStride < env.offTokGoal + 4))
		return refuse(why, cap, "her play: its four questions, the baby's table, who holds her or her goal list was not given");
	if (env.lying) {
		if (!env.frameShow || !env.frameShowStock || !env.offFrameThis || !env.offFrameWord || !env.offAlign || env.offFrameThis == env.offFrameWord || !env.dropPlain || !env.dropPlainStock)
			return refuse(why, cap, "on her back or tummy: PopScript's frame code, its two frame slots or the plain drop was not given");
		if (!env.babyVtable || !env.rand2 || !env.offAction || !env.offRecords || env.recSize < env.offRecTo + 4 || !env.offRecFrom || !env.offBabyState || env.frames <= 0 || env.heldPose == env.heldAsleep)
			return refuse(why, cap, "on her back or tummy: the baby's table, the random source, the action, the records, her state, the frame count or the hand's poses were not given");
		for (i = 0; i < 2; i++) {
			unsigned r;
			if (!env.sidePoses[i] || !env.nSidePoses[i] || !env.sideRuns[i] || !env.nSideRuns[i]) return refuse(why, cap, "on her back or tummy: side %u's poses or idles were not given", i);
			for (r = 0; r < env.nSideRuns[i]; r++)
				if (env.sideRuns[i][2 * r] < 0 || env.sideRuns[i][2 * r] > env.sideRuns[i][2 * r + 1] || env.sideRuns[i][2 * r + 1] >= env.frames)
					return refuse(why, cap, "on her back or tummy: side %u's idle run %u (%d-%d) is not a run of stock frames", i, r, env.sideRuns[i][2 * r], env.sideRuns[i][2 * r + 1]);
			if (env.liftFirst[i] < 0 || env.liftFirst[i] > env.liftLast[i] || env.liftLast[i] >= env.frames || env.liftLast[i] <= 0)
				return refuse(why, cap, "on her back or tummy: side %u's way into the hand (%d-%d) is not a run of stock frames", i, env.liftFirst[i], env.liftLast[i]);
			if (!(env.layFirst[i] == 0 && env.layLast[i] == 0) && (env.layFirst[i] < 0 || env.layFirst[i] > env.layLast[i] || env.layLast[i] >= env.frames))
				return refuse(why, cap, "on her back or tummy: side %u's way from the hand (%d-%d) is not a run of stock frames", i, env.layFirst[i], env.layLast[i]);
		}
		if (!env.sideBig[0] || !env.sideBig[1] || !env.now) return refuse(why, cap, "her rests (I5r): which idles are big, or the clock, was not given");
		for (i = 0; i < 2; i++) {
			unsigned r, nsmall = 0;
			for (r = 0; r < env.nSideRuns[i]; r++) if (!env.sideBig[i][r]) nsmall++;
			if (!nsmall) return refuse(why, cap, "her rests (I5r): every idle of side %u is a big one", i);
		}
		if (env.lieRestMs > 600000u || env.stretchGapMs > 3600000u) return refuse(why, cap, "her rests (I5r): a rest of %u ms or a stretch gap of %u ms is out of range", env.lieRestMs, env.stretchGapMs);
		for (i = 0; i < 2; i++) {
			const int hub = env.sideRuns[i][0], last = env.frames - 1;
			if (env.calm[i] < 0 || (unsigned)env.calm[i] >= env.nSideRuns[i] || env.sideBig[i][env.calm[i]]) return refuse(why, cap, "her rests (I5r): the calmest idle of her %s is number %d of %u, or a big one", side_text((int)i), env.calm[i], env.nSideRuns[i]);
			if (!env.lieFlat) continue;
			if (hub <= 0 || env.restPose[i] < 0 || lie_side_of(env, env.restPose[i]) != (int)i || env.downFirst[i] <= 0 || env.downLast[i] <= env.downFirst[i] || env.downLast[i] > last
			    || env.breathFirst[i] <= 0 || env.breathLast[i] <= env.breathFirst[i] || env.breathLast[i] > last || env.stirFirst[i] <= 0 || env.stirLast[i] <= env.stirFirst[i] || env.stirLast[i] > last
			    || env.upFirst[i] <= 0 || env.upFirst[i] > last || env.upLast[i] <= 0 || env.upLast[i] > last || env.upFirst[i] == env.upLast[i])
				return refuse(why, cap, "her rests (I5r): her %s's rest (pose %d: down %d-%d, breathing %d-%d, a stir %d-%d, up %d-%d) is not runs of stock frames in a pose of that side",
				              side_text((int)i), env.restPose[i], env.downFirst[i], env.downLast[i], env.breathFirst[i], env.breathLast[i], env.stirFirst[i], env.stirLast[i], env.upFirst[i], env.upLast[i]);
		}
	}
	if (env.readTo) {
		for (i = 0; i < INFANTSTAY_PAGE_CALLS; i++) if (!env.pageCall[i] || !env.pageCallStock[i]) return refuse(why, cap, "being read to: the book's page call %u was not given", i);
		if (!env.pushEvent || !env.bookGoal || !env.offBabyState || env.stateBook == env.stateReading || env.stateBook == env.statePlain || !env.readGapMs || env.planArrived == env.planFailed)
			return refuse(why, cap, "being read to: PushEventToAllChrz, the goal's name, her state, the two states, the gap or the arrival status was not given");
		if (!env.slotIsBaby || !env.emptyCell || !env.fastList || !env.fnInHostArea || !env.fnInHostAlpo || !env.slotAsleep || !env.slotSoothe || !env.slotGiggle || !env.slotVocScript || env.sootheBy <= 0)
			return refuse(why, cap, "being read to: the rooms, the baby test or praise's answer were not given");
	}
	if (env.noBottleTrips && (!env.slotHeldByCursor || env.slotHeldByCursor >= env.babySlots || !env.offTokSprite || env.planArrived <= 0 || env.planArrived == env.planFailed))
		return refuse(why, cap, "no bottle trips (I1c): the cursor's hold, the goal's sprite or the arrival status was not given");
	if (env.seats && (!env.highchairGoal || !env.couchGoal || env.chairGoalHigh < 0 || env.typeHighchair <= 0 || !env.offBabyState || !env.offDropChair || !env.offDropLedge
	                  || !env.offLedgeGoal || env.stateChairTub == env.stateTableCouch))
		return refuse(why, cap, "the high chair and the couch (S1): the goals' names, the chair drop's goal, the high chair's type, her state or the drops' pointers were not given");
	if (env.olderOnly && (!env.lying || !env.downAny || env.sit || env.seats || env.goalSkills || env.people || env.milkOnly || env.voices || env.noLearning || env.babyTalk || env.touchDrop || env.toyJoy || env.rocking || env.smallToys
	    || env.readTo || env.noUp || env.bellyIdles || env.kneelPhoto || env.noBottleTrips || env.hungerCry || env.fussUp || env.ownRoll || env.ownSit || env.ownPush || env.throwGrasp || env.throwGrab || env.loopGuard))
		return refuse(why, cap, "older babies only (33): who is told of a put-down was not given, or something else was asked for with it");
	if (env.noUp || env.bellyIdles || env.landAny) {
		if (!env.babyVtable || !env.actionStock || !env.offscreenStock || env.slotAction >= env.babySlots || env.slotOffscreen >= env.babySlots || env.slotAbleCrawl >= env.babySlots
		    || env.slotAction == env.slotOffscreen || !env.upScripts || !env.nUpScripts || !env.crawls || !env.nCrawls || (env.nUpCued && !env.upCued) || (env.nUpTwins && !env.upTwins)
		    || env.scripts <= 0 || env.scripts > (int)INFANTSTAY_MAX_SCRIPTS)
			return refuse(why, cap, "never up on her hands and knees (S1b): the baby's slots 49, 410 and 397, their stock entries, the scripts or their count (%d) were not given", env.scripts);
		for (i = 0; i < env.nUpScripts; i++) if (env.upScripts[i] < 0 || env.upScripts[i] >= env.scripts) return refuse(why, cap, "never up on her hands and knees (S1b): script %d is not a stock one", env.upScripts[i]);
		for (i = 0; i < env.nUpCued; i++) if (env.upCued[i] < 0 || env.upCued[i] >= env.scripts || in_set(env.upScripts, env.nUpScripts, env.upCued[i])) return refuse(why, cap, "never up on her hands and knees (S1b): script %d with a cue is not a stock one, or is on both lists", env.upCued[i]);
		for (i = 0; i < env.nCrawls; i++) if (!in_set(env.upScripts, env.nUpScripts, env.crawls[i])) return refuse(why, cap, "never up on her hands and knees (S1b): the crawl %Xh is not among the up scripts", env.crawls[i]);
		if (!in_set(env.upScripts, env.nUpScripts, env.foursIdle)) return refuse(why, cap, "never up on her hands and knees (S1b): the all-fours idle %Xh is not among the up scripts", env.foursIdle);
		{
			const int into[3] = { env.sitIdle, env.tummyIdle, env.bellyCrawl };
			for (i = 0; i < 3 + env.nUpTwins; i++) {
				int t = i < 3 ? into[i] : env.upTwins[2 * (i - 3) + 1];
				if (t <= 0 || t >= env.scripts || in_set(env.upScripts, env.nUpScripts, t) || in_set(env.upCued, env.nUpCued, t))
					return refuse(why, cap, "never up on her hands and knees (S1b): script %Xh, to be played in an up one's place, is an up one itself or no stock script", t);
			}
		}
	}
	if (env.kneelPhoto) {
		if (!env.noUp) return refuse(why, cap, "kneeling for the camera (S1d) lets kneeling through never up on all fours (S1b): it needs infant_no_crawl");
		if (!env.cameraCall || !env.cameraCallStock || !env.pushEvent || env.eventCamera <= 0 || !env.now || env.kneelMs < 1000u || env.kneelMs > 3600000u || !env.kneelScripts || !env.nKneelScripts)
			return refuse(why, cap, "kneeling for the camera (S1d): the photo's event call, PushEventToAllChrz, the event, the clock or the scripts on her knees were not given, or %u ms is not 1 s to an hour", env.kneelMs);
		for (i = 0; i < env.nKneelScripts; i++) {
			const int k = env.kneelScripts[i];
			if (k < 0 || k >= env.scripts || !in_set(env.upScripts, env.nUpScripts, k) || in_set(env.crawls, env.nCrawls, k) || k == env.foursIdle)
				return refuse(why, cap, "kneeling for the camera (S1d): script %Xh is not a plain up one, or is a crawl or all fours", k);
		}
	}
	if (env.flip) {
		if (!env.lying) return refuse(why, cap, "shift+right-click (S1c) turns a lying infant: it needs infant_lying");
		if (!env.hostVtable || !env.clicksStock || env.slotClicks >= env.hostSlots || !env.offHost || !env.shlCell || !env.offDouble || !env.offPoint || !env.userGrabCell || !env.userStopCell
		    || !env.babyVtable || env.slotGrabbing >= env.babySlots || env.slotRect >= env.babySlots || !env.hitTest || !env.offBallz || !env.offBallState || !env.shiftDown)
			return refuse(why, cap, "shift+right-click (S1c): the baby's Host table, its clicks, the double click, the cursor or the hit test were not given");
		if (env.stateBath && (env.slotSetGrabbing >= env.babySlots || env.slotSetGrabbing == env.slotGrabbing || env.stateHeld <= 0 || !env.cursorCell || !env.offBabyState || !env.newState))
			return refuse(why, cap, "a right click in the bath (35): SetGrabbing, the held state, her state or the cursor was not given");
		if (!env.offRDouble || !env.offRight || env.offRDouble == env.offDouble || env.offRight == env.offRDouble || !env.slotAsleep || env.slotAsleep >= env.babySlots || !env.now)
			return refuse(why, cap, "shift+right-click (S1c): the right button, its double click, whether she sleeps or the clock was not given");
		for (i = 0; i < 2; i++) if (env.rollFirst[i] <= 0 || env.rollLast[i] <= env.rollFirst[i] || env.rollLast[i] >= env.frames)
			return refuse(why, cap, "shift+right-click (S1c): the roll onto her %s (frames %d-%d) is not a run of stock frames", side_text((int)i), env.rollFirst[i], env.rollLast[i]);
	}
	if (env.throwGrasp && (!env.throwGraspStock || !env.slotGetStage || env.slotGetStage >= env.babySlots)) return refuse(why, cap, "no food thrown: the question's stock bytes or the slot it asks were not given");
	if ((env.highBottle || env.highFood) && (!env.milkOnly || !env.highBottle || !env.highFood || !env.highBottleStock || !env.highFoodStock || !env.slotIsBottle || !env.highBabyBelow || env.highFoodLine <= 0 || !env.babyVtable))
		return refuse(why, cap, "nothing fed to her in the high chair: one of its two questions, its stock bytes, the slot, the line or where the state keeps the baby was not given, or milk only is off");
	if (env.fussUp && (!env.slotSetCrying || !env.slotSetWant || !env.slotAsleep || env.slotSetCrying >= env.babySlots || env.slotSetWant >= env.babySlots || env.slotAsleep >= env.babySlots || !env.offCryStage || !env.offCryAbout || !env.offWant || !env.offBabyState
	                   || !env.now || !env.rand2 || env.conceptUp <= 0 || env.upStrength <= 0 || env.upStrength > 100 || env.stateHeld <= 0 || env.fussAfterMs < 5000 || env.fussAfterMs > 36000000))
		return refuse(why, cap, "she fusses to be picked up: a slot, a field, the clock or the dice was not given, or the want (%Xh at %d), the held state (%Xh) or the wait (%u ms) is out of range", env.conceptUp, env.upStrength, env.stateHeld, env.fussAfterMs);
	if (env.ownRoll && (!env.lying || !env.offAlign || env.rollFirst[0] <= 0 || env.rollLast[0] < env.rollFirst[0] + 4 || env.rollLast[0] >= env.frames || env.rollFirst[1] <= 0 || env.rollLast[1] < env.rollFirst[1] + 4 || env.rollLast[1] >= env.frames))
		return refuse(why, cap, "she rolls over by herself: she is not shown lying, or the roll's frames are out of range");
	if (env.ownPush && (!env.lying || !env.offAlign || env.pushGapMs < 1000 || env.pushGapMs > 3600000
	    || env.pushRun < 8 || env.pushIn[0] <= 0 || env.pushIn[1] <= env.pushIn[0] || env.pushIn[1] >= env.frames || env.pushOut[0] <= 0 || env.pushOut[1] <= env.pushOut[0] || env.pushOut[1] >= env.frames
	    || env.pushFirst[0] <= 0 || env.pushFirst[0] + env.pushRun > env.frames || env.pushFirst[1] <= 0 || env.pushFirst[1] + env.pushRun > env.frames))
		return refuse(why, cap, "she practises the belly crawl (29): she is not shown lying, or the gap (%u ms) or one of its frames is out of range", env.pushGapMs);
	if (env.ownSit && (!env.sit || !env.lying || !env.offAlign)) return refuse(why, cap, "she sits up by herself: she is not shown lying or sitting");
	if (env.ownSit) for (i = 0; i < 2; i++) {
		int way = env.sitLast[i] < env.sitFirst[i] ? -1 : 1, all = (env.sitLast[i] - env.sitFirst[i]) * way, most = (env.sitTry[i] - env.sitFirst[i]) * way;
		if (env.sitFirst[i] <= 0 || env.sitLast[i] <= 0 || env.sitFirst[i] >= env.frames || env.sitLast[i] >= env.frames || all < 8 || most < 4 || most >= all)
			return refuse(why, cap, "she sits up by herself: from her %s, frames %d to %d, a try up to %d", side_text((int)i), env.sitFirst[i], env.sitLast[i], env.sitTry[i]);
	}
	if ((env.lieGoal || env.liePlaying || env.lieFrame || env.lieStop) && (!env.lieGoal || !env.liePlaying || !env.lieFrame || !env.lieStop || !env.lying || !env.now || !env.babyVtable || !env.fnInHostAlpo))
		return refuse(why, cap, "she plays lying down: one of its four questions, the clock or the host call was not given, or she is not shown lying");
	if (env.hungerCry) {
		if (!env.slotSetCrying || !env.slotSetWant || !env.slotBiorhythm || !env.slotAsleep || env.slotSetCrying >= env.babySlots || env.slotSetWant >= env.babySlots
		    || env.slotBiorhythm >= env.babySlots || env.slotAsleep >= env.babySlots || !env.offCryStage || !env.now || !env.rand2)
			return refuse(why, cap, "her hunger cry (I2b): a slot of the baby's table, her crying stage, the clock or the random source was not given");
		if (env.hungerLow <= 0 || env.hungerHigh < env.hungerLow || env.hungerHigh > 100 || env.hungerPct < 0 || env.hungerPct > 100 || env.conceptMilk <= 0
		    || env.hungerCheckMs < 1000 || env.hungerCheckMs > 600000)
			return refuse(why, cap, "her hunger cry (I2b): the lines (%d, %d), the chance %d, the milk %d or the check (%u ms) is out of range", env.hungerLow, env.hungerHigh, env.hungerPct, env.conceptMilk, env.hungerCheckMs);
	}
	g_env = env;
	memset(&g_stats, 0, sizeof(g_stats)); memset(g_wait, 0, sizeof(g_wait));
	memset(g_refusedOnce, 0, sizeof(g_refusedOnce)); memset(g_tripOnce, 0, sizeof(g_tripOnce)); memset(g_lastNote, 0, sizeof(g_lastNote));
	g_real = -1; g_eatSaid = g_suckleSaid = g_milkSaid = g_medSaid = false;
	memset(g_peopleOnce, 0, sizeof(g_peopleOnce)); memset(g_ownOnce, 0, sizeof(g_ownOnce)); memset(g_lastPeople, 0, sizeof(g_lastPeople));
	g_bringSaid = g_praiseSaid = g_noSaid = g_scoldSaid = false; g_lastScoldNote = 0;
	memset(g_heard, 0, sizeof(g_heard)); g_talkSaid = g_cryTalkSaid = g_noRoomSaid = false;
	memset(g_rocked, 0, sizeof(g_rocked)); g_touchSaid = g_joySaid = g_angrySaid = g_rockSaid = g_takeSaid = false;
	memset(g_lie, 0, sizeof(g_lie)); g_lieClock = 0; g_lieSaid = g_liftSaid = g_laySaid = g_tummySaid = g_seatSaid = g_restSaid = g_bigSaid = g_bigWaitSaid = g_sitSaid = false; g_frameThisOff = env.offFrameThis;
	memset(g_read, 0, sizeof(g_read)); g_readSaid = g_readGoalSaid = g_readTripSaid = g_noBookSaid = false;
	g_seatGoalSaid = g_noSeatSaid = g_seatOddSaid = false;
	g_dblUsed = g_flipSaid[0] = g_flipSaid[1] = g_flipSitSaid = g_flipBusySaid = false;
	memset(g_upKind, 0, sizeof(g_upKind)); memset(g_upSaid, 0, sizeof(g_upSaid)); g_actIn = g_offIn = NULL;
	if (env.noUp || env.bellyIdles) {
		for (i = 0; i < env.nUpScripts; i++) g_upKind[env.upScripts[i]] = UP_PLAIN;
		for (i = 0; i < env.nUpCued; i++) g_upKind[env.upCued[i]] = UP_CUED;
	}
	memset(g_kneel, 0, sizeof(g_kneel)); g_photoAt = 0; g_photoSeen = g_photoSaid = false;
	if (env.kneelPhoto) for (i = 0; i < env.nKneelScripts; i++) g_kneel[env.kneelScripts[i]] = 1;
	memset(g_hungry, 0, sizeof(g_hungry)); g_hungryClock = 0; g_bottleWaitSaid = g_bottleFailSaid = g_hungerSaid = false;
	g_sitUpSaid[0] = g_sitUpSaid[1] = g_sitTrySaid = false; g_pushSaid[0] = g_pushSaid[1] = g_pushTrySaid = false;
	g_fussSaid = g_rollSaid[0] = g_rollSaid[1] = g_rollTrySaid = g_chairFoodSaid = g_chairBottleSaid = false;

	if (!env.olderOnly) {
	g_loco[0].name = "BabyStatePerformLocomote::Execute"; g_loco[0].slot = env.locoSlotExecute; g_loco[0].expect = env.locoStock; g_loco[0].replacement = (void *)loco_execute;
	if (patch_slots_install(env.locoVtable, env.locoSlots, g_loco, 1, w, sizeof(w)) != PATCH_OK) { memset(g_loco, 0, sizeof(g_loco)); return refuse(why, cap, "her trips: %s", w); }
	for (i = 0; i < INFANTSTAY_FACES; i++)
		if (!call_patch(g_face[i], env.face[i], env.faceStock[i], env.faceLen, 0xE8, (const void *)face_rotation, w, sizeof(w))) {
			memset(&g_face[i], 0, sizeof(g_face[i])); undo();
			return refuse(why, cap, "facing you (%s): %s", env.faceName[i] ? env.faceName[i] : "?", w);
		}
	}
	for (i = 0; i < INFANTSTAY_DROPS; i++)
		if (!call_patch(g_drop[i], env.drop[i], env.dropStock[i], 5, 0xE8, (const void *)drop_newstate, w, sizeof(w))) {
			memset(&g_drop[i], 0, sizeof(g_drop[i])); undo();
			return refuse(why, cap, "where the hand drops her (state %Xh): %s", (unsigned)env.dropId[i], w);
		}
	if (!env.olderOnly) {
	g_addCont = env.addGoal + env.addGoalLen;
	if (!call_patch(g_add, env.addGoal, env.addGoalStock, env.addGoalLen, 0xE9, (const void *)addgoal_stub, w, sizeof(w))) {
		memset(&g_add, 0, sizeof(g_add)); undo();
		return refuse(why, cap, "her goals (AddGoal's head): %s", w);
	}
	g_todoCont = env.todoHead + 5;
	if (!call_patch(g_todo, env.todoHead, env.todoHeadStock, 5, 0xE9, (const void *)todo_stub, w, sizeof(w))) {
		memset(&g_todo, 0, sizeof(g_todo)); undo();
		return refuse(why, cap, "her own ideas before the pick (NewAddGoalFromToDoList's head): %s", w);
	}
	g_updExit = env.updExit; g_updBelow = env.updGmBelowEbp;
	if (!jcc_patch(g_empty, env.updEmptyJe, env.updEmptyJeStock, (const void *)empty_stub, w, sizeof(w))) {
		memset(&g_empty, 0, sizeof(g_empty)); undo();
		return refuse(why, cap, "a list the search leaves empty (UpdateGoals' je): %s", w);
	}
	g_runCont = env.updRunCont; g_runHead = env.offGmHead; g_runTokGoal = env.offTokGoal;
	if (!call_patch(g_run, env.updRunHead, env.updRunHeadStock, env.updRunHeadLen, 0xE9, (const void *)run_stub, w, sizeof(w))) {
		memset(&g_run, 0, sizeof(g_run)); undo();
		return refuse(why, cap, "a list emptied while a goal ran (UpdateGoals after DispatchGoals): %s", w);
	}
	}
	if (env.voices || env.noLearning) {
		g_voiceCont = env.voiceHead + env.headLen;
		if (!call_patch(g_voice, env.voiceHead, env.voiceHeadStock, env.headLen, 0xE9, (const void *)voice_stub, w, sizeof(w))) {
			memset(&g_voice, 0, sizeof(g_voice)); undo();
			return refuse(why, cap, "the words she hears (ReactToVoiceInterpretation's head): %s", w);
		}
	}
	if (env.noLearning) {
		g_discCont = env.discHead + env.headLen;
		if (!call_patch(g_disc, env.discHead, env.discHeadStock, env.headLen, 0xE9, (const void *)disc_stub, w, sizeof(w))) {
			memset(&g_disc, 0, sizeof(g_disc)); undo();
			return refuse(why, cap, "\"no\" (HandleDisciplined's head): %s", w);
		}
	}
	if (env.babyTalk) {
		static const char *const NAMES[INFANTSTAY_TALK_SLOTS] = { "RequestBabyVocalization (a vocalization)", "RequestBabyVocalization (a word for a concept)", "RequestBabyVocalization (a word)" };
		void *const fns[INFANTSTAY_TALK_SLOTS] = { (void *)talk_voc, (void *)talk_concept, (void *)talk_word };
		for (i = 0; i < INFANTSTAY_TALK_SLOTS; i++) {
			g_talk[i].name = NAMES[i]; g_talk[i].slot = env.slotTalk[i]; g_talk[i].expect = env.talkStock[i];
			g_talk[i].replacement = fns[i]; g_talk[i].savedOrig = &g_talkOrig[i];
		}
		if (patch_slots_install(env.babyVtable, env.babySlots, g_talk, INFANTSTAY_TALK_SLOTS, w, sizeof(w)) != PATCH_OK) {
			memset(g_talk, 0, sizeof(g_talk)); undo();
			return refuse(why, cap, "other babies' talk (the baby's table): %s", w);
		}
	}
	if (!env.olderOnly) {
		g_fumble[0].name = "ShouldWeFumbleGrasp"; g_fumble[0].slot = env.slotFumble; g_fumble[0].expect = env.fumbleStock;
		g_fumble[0].replacement = (void *)fumble_slot; g_fumble[0].savedOrig = &g_fumbleOrig;
		if (patch_slots_install(env.babyVtable, env.babySlots, g_fumble, 1, w, sizeof(w)) != PATCH_OK) {
			memset(g_fumble, 0, sizeof(g_fumble)); undo();
			return refuse(why, cap, "her grasp (the baby's slot %u): %s", env.slotFumble, w);
		}
	}
	if (env.noUp || env.bellyIdles || env.landAny) {
		g_act[0].name = "PushStoredAction"; g_act[0].slot = env.slotAction; g_act[0].expect = env.actionStock; g_act[0].replacement = (void *)action_slot; g_act[0].savedOrig = &g_actOrig[0];
		g_act[1].name = "IfOffscreenThenAnimateOnscreen"; g_act[1].slot = env.slotOffscreen; g_act[1].expect = env.offscreenStock; g_act[1].replacement = (void *)offscreen_slot; g_act[1].savedOrig = &g_actOrig[1];
		if (patch_slots_install(env.babyVtable, env.babySlots, g_act, 2, w, sizeof(w)) != PATCH_OK) {
			memset(g_act, 0, sizeof(g_act)); undo();
			return refuse(why, cap, "never up on her hands and knees (the baby's slots %u and %u): %s", env.slotAction, env.slotOffscreen, w);
		}
	}
	if (env.flip) {
		g_clicks[0].name = "RunClicks"; g_clicks[0].slot = env.slotClicks; g_clicks[0].expect = env.clicksStock; g_clicks[0].replacement = (void *)clicks_slot; g_clicks[0].savedOrig = &g_clicksOrig;
		if (patch_slots_install(env.hostVtable, env.hostSlots, g_clicks, 1, w, sizeof(w)) != PATCH_OK) {
			memset(g_clicks, 0, sizeof(g_clicks)); undo();
			return refuse(why, cap, "shift+right-click (slot %u of the baby's Host table): %s", env.slotClicks, w);
		}
	}
	if (env.drinkVtable) {
		g_drink[0].name = "BabyGoalSuckleSprite::Filter"; g_drink[0].slot = env.slotDrink; g_drink[0].expect = env.drinkStock; g_drink[0].replacement = (void *)drink_filter; g_drink[0].savedOrig = &g_drinkOrig;
		if (patch_slots_install(env.drinkVtable, env.drinkSlots, g_drink, 1, w, sizeof(w)) != PATCH_OK) {
			memset(g_drink, 0, sizeof(g_drink)); undo();
			return refuse(why, cap, "a drink offered (slot %u of the suckle goal's table): %s", env.slotDrink, w);
		}
	}
	if (env.toyJoy) {
		g_emoCtorAt = env.emoCtor;
		if (!call_patch(g_angry, env.reachAngry, env.reachAngryStock, 5, 0xE8, (const void *)reach_angry_stub, w, sizeof(w))) {
			memset(&g_angry, 0, sizeof(g_angry)); undo();
			return refuse(why, cap, "toy joy (the reach plan's Angry token): %s", w);
		}
	}
	if (env.lying) {
		if (!call_patch(g_frame, env.frameShow, env.frameShowStock, 6, 0xE8, (const void *)frame_stub, w, sizeof(w))) {
			memset(&g_frame, 0, sizeof(g_frame)); undo();
			return refuse(why, cap, "on her back or tummy (PopScript's frame code): %s", w);
		}
		if (!call_patch(g_dropPlain, env.dropPlain, env.dropPlainStock, 5, 0xE8, (const void *)drop_plain_newstate, w, sizeof(w))) {
			memset(&g_dropPlain, 0, sizeof(g_dropPlain)); undo();
			return refuse(why, cap, "on her back or tummy (the plain drop): %s", w);
		}
	}
	if (env.throwGrasp && !call_patch(g_throw, env.throwGrasp, env.throwGraspStock, 6, 0xE8, (const void *)throw_grasp, w, sizeof(w))) {
		memset(&g_throw, 0, sizeof(g_throw)); undo();
		return refuse(why, cap, "no food thrown (PossiblyVomitOrThrowFood's question of her grasp): %s", w);
	}
	if (env.highBottle && !call_patch(g_highBottle, env.highBottle, env.highBottleStock, 6, 0xE8, (const void *)chair_bottle_stub, w, sizeof(w))) {
		memset(&g_highBottle, 0, sizeof(g_highBottle)); undo();
		return refuse(why, cap, "nothing fed to her in the high chair (is it a bottle): %s", w);
	}
	if (env.highFood && !call_patch(g_highFood, env.highFood, env.highFoodStock, 6, 0xE8, (const void *)chair_food_stub, w, sizeof(w))) {
		memset(&g_highFood, 0, sizeof(g_highFood)); undo();
		return refuse(why, cap, "nothing fed to her in the high chair (is it food): %s", w);
	}
	if (env.rocking && !call_patch(g_wiggle, env.wiggleCall, env.wiggleCallStock, 5, 0xE8, (const void *)rock_push, w, sizeof(w))) {
		memset(&g_wiggle, 0, sizeof(g_wiggle)); undo();
		return refuse(why, cap, "rocking (HandleCursorWiggling's event): %s", w);
	}
	if (env.readTo) {
		for (i = 0; i < INFANTSTAY_PAGE_CALLS; i++)
			if (!call_patch(g_page[i], env.pageCall[i], env.pageCallStock[i], 5, 0xE8, (const void *)page_push, w, sizeof(w))) {
				memset(&g_page[i], 0, sizeof(g_page[i])); undo();
				return refuse(why, cap, "being read to (the book's page call %u): %s", i, w);
			}
	}
	if (env.kneelPhoto && !call_patch(g_camera, env.cameraCall, env.cameraCallStock, 5, 0xE8, (const void *)camera_push, w, sizeof(w))) {
		memset(&g_camera, 0, sizeof(g_camera)); undo();
		return refuse(why, cap, "kneeling for the camera (the photo's event call): %s", w);
	}
	g_on = env.on;
	return true;
}

bool infantstay_holds(char *why, unsigned cap)
{
	char w[300]; unsigned i;
	const bool all = !g_env.olderOnly;
	if (!(all ? g_add : g_dropPlain).installed) return refuse(why, cap, "not installed");
	if (all && !patch_slots_hold(g_env.locoVtable, g_env.locoSlots, g_loco, 1, w, sizeof(w))) return refuse(why, cap, "her trips: %s", w);
	for (i = 0; all && i < INFANTSTAY_FACES; i++) if (!bytepatch_holds(g_face[i], w, sizeof(w))) return refuse(why, cap, "facing you (%s): %s", g_env.faceName[i] ? g_env.faceName[i] : "?", w);
	for (i = 0; i < INFANTSTAY_DROPS; i++) if (!bytepatch_holds(g_drop[i], w, sizeof(w))) return refuse(why, cap, "where the hand drops her (state %Xh): %s", (unsigned)g_env.dropId[i], w);
	if (all && !bytepatch_holds(g_add, w, sizeof(w))) return refuse(why, cap, "her goals (AddGoal's head): %s", w);
	if (all && !bytepatch_holds(g_todo, w, sizeof(w))) return refuse(why, cap, "her own ideas before the pick (NewAddGoalFromToDoList's head): %s", w);
	if (all && !bytepatch_holds(g_empty, w, sizeof(w))) return refuse(why, cap, "a list the search leaves empty (UpdateGoals' je): %s", w);
	if (all && !bytepatch_holds(g_run, w, sizeof(w))) return refuse(why, cap, "a list emptied while a goal ran (UpdateGoals after DispatchGoals): %s", w);
	if ((g_env.voices || g_env.noLearning) && !bytepatch_holds(g_voice, w, sizeof(w))) return refuse(why, cap, "the words she hears (ReactToVoiceInterpretation's head): %s", w);
	if (g_env.noLearning && !bytepatch_holds(g_disc, w, sizeof(w))) return refuse(why, cap, "\"no\" (HandleDisciplined's head): %s", w);
	if (g_env.babyTalk && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, g_talk, INFANTSTAY_TALK_SLOTS, w, sizeof(w))) return refuse(why, cap, "other babies' talk: %s", w);
	if (all && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, g_fumble, 1, w, sizeof(w))) return refuse(why, cap, "her grasp: %s", w);
	if ((g_env.noUp || g_env.bellyIdles || g_env.landAny) && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, g_act, 2, w, sizeof(w))) return refuse(why, cap, "never up on her hands and knees: %s", w);
	if (g_env.flip && !patch_slots_hold(g_env.hostVtable, g_env.hostSlots, g_clicks, 1, w, sizeof(w))) return refuse(why, cap, "shift+right-click: %s", w);
	if (g_env.drinkVtable && !patch_slots_hold(g_env.drinkVtable, g_env.drinkSlots, g_drink, 1, w, sizeof(w))) return refuse(why, cap, "a drink offered: %s", w);
	if (g_env.toyJoy && !bytepatch_holds(g_angry, w, sizeof(w))) return refuse(why, cap, "toy joy (the reach plan's Angry token): %s", w);
	if (g_env.rocking && !bytepatch_holds(g_wiggle, w, sizeof(w))) return refuse(why, cap, "rocking (HandleCursorWiggling's event): %s", w);
	if (g_env.lying && !bytepatch_holds(g_frame, w, sizeof(w))) return refuse(why, cap, "on her back or tummy (PopScript's frame code): %s", w);
	if (g_env.lying && !bytepatch_holds(g_dropPlain, w, sizeof(w))) return refuse(why, cap, "on her back or tummy (the plain drop): %s", w);
	if (g_env.throwGrasp && !bytepatch_holds(g_throw, w, sizeof(w))) return refuse(why, cap, "no food thrown: %s", w);
	if (g_env.highBottle && (!bytepatch_holds(g_highBottle, w, sizeof(w)) || !bytepatch_holds(g_highFood, w, sizeof(w)))) return refuse(why, cap, "nothing fed to her in the high chair: %s", w);
	for (i = 0; g_env.readTo && i < INFANTSTAY_PAGE_CALLS; i++) if (!bytepatch_holds(g_page[i], w, sizeof(w))) return refuse(why, cap, "being read to (the book's page call %u): %s", i, w);
	if (g_env.kneelPhoto && !bytepatch_holds(g_camera, w, sizeof(w))) return refuse(why, cap, "kneeling for the camera (the photo's event call): %s", w);
	return true;
}

unsigned infantstay_byte_patches(const BytePatch **out, unsigned cap)
{
	unsigned n = 0, i;
	const BytePatch *all[14 + INFANTSTAY_PAGE_CALLS + INFANTSTAY_FACES + INFANTSTAY_DROPS];
	all[n++] = &g_add; all[n++] = &g_todo; all[n++] = &g_empty; all[n++] = &g_voice; all[n++] = &g_disc; all[n++] = &g_angry; all[n++] = &g_wiggle; all[n++] = &g_frame; all[n++] = &g_dropPlain; all[n++] = &g_throw; all[n++] = &g_highBottle; all[n++] = &g_highFood;
	all[n++] = &g_camera;
	for (i = 0; i < INFANTSTAY_PAGE_CALLS; i++) all[n++] = &g_page[i];
	for (i = 0; i < INFANTSTAY_FACES; i++) all[n++] = &g_face[i];
	for (i = 0; i < INFANTSTAY_DROPS; i++) all[n++] = &g_drop[i];
	all[n++] = &g_run;
	for (i = 0, n = 0; i < sizeof(all) / sizeof(all[0]) && n < cap; i++) if (all[i]->installed) out[n++] = all[i];
	return n;
}

void infantstay_stats(InfantStayStats *s) { if (s) *s = g_stats; }

void infantstay_summary(char *out, unsigned cap)
{
	if (!out || !cap) return;
	_snprintf(out, cap, "infant stay: %u goals asked for infants, %u not given; %u goal searches weighed, %u ideas set to 0, %u with nothing left, "
	          "%u lists left empty after a search; %u trip updates, %u trips failed; %u facing calls, %u answered \"facing you\"; "
	          "%u furniture drops, %u landed on the floor; %u room entries, %u carried in by the hands, %u waited updates, %u let in the stock way; "
	          "food%s: %u not given, %u things to suckle not given, %u milk bottles and %u medicines given (offered %u times, near an edge %u, crying %u, no %u, yes %u; told of it %u times; cries ended by medicine %u); "
	          "people%s: %u goals naming an infant not given, %u of hers naming a baby not given, %u Brings to her let through; "
	          "voices%s: %u words heard, %u answered as praise, %u as they are; \"no\"%s: %u words and %u scolds unheard; "
	          "other babies' talk%s: %u things said, %u cries, %u in no room, %u infant answers, %u asleep, %u too soon; "
	          "hands%s: %u drop answers, %u touches, %u happy at a touch; toy joy%s: %u reach tokens made happy; rocking%s: %u rocks, %u happy, %u too soon; "
	          "%u Happy tokens refused; small toys%s: %u taken from a friend; lying%s: %u frames shown lying (%u of the way into the hand, %u of the way from it), "
	          "%u frames seated (bath, feeding), %u put down on her back, %u on her tummy, %u turned by her own scripts; "
	          "sitting%s: %u put down sitting, %u frames as they are; seats%s: %u put in the high chair or on the couch, %u seat goals let through; "
	          "never up on all fours%s: %u actions played sitting (%u of them crawls), %u let through for a cue, %u crawls back into the room on her belly; "
	          "kneeling for the camera%s: %u photos, %u scripts on her knees let through; "
	          "belly-crawlers' idles%s: %u crawls on the belly, %u on the tummy for all fours; "
	          "shift+right-click%s: %u turned onto her back, %u onto her tummy, %u on one who sits, %u asleep or busy; %u right presses kept back, %u of them picked her up after all; "
	          "her rests: %u rests (%u frames shown resting, %u small shifts; on her tummy %u with her head up, %u with it down), %u ways down into one and %u up, %u frames shown with no action, %u idles, %u of them big, %u picked among the small ones; "
	          "read to%s: %u laid at a book, %u reading goals let through, %u trips to the book counted as made, %u page turns, "
	          "%u answered (soothed and a giggle), %u too soon, %u asleep; "
	          "bottle trips%s: %u counted as made (the player holds the bottle), %u failed (not held); "
	          "hunger cry%s: %u asked, %u asleep, %u already crying, %u at her bottle, %u between the lines and let be, %u cried for her milk; "
	          "her play: %u goals let through (%u made of the game's own play goal), %u toys held out left to the game's own take, %u touched and dropped (her grasp under 2), %u frames of it shown; food thrown%s: %u times stopped; "
	          "in the high chair: %u times food and %u times a bottle held out and not given; fuss to be picked up%s: %u asked, %u wanted something else, %u busy, %u let be, %u fussed; "
	          "rolling by herself%s: %u tries that fell back, %u onto her back, %u onto her tummy; sitting up by herself%s: %u tries that fell back, %u from her back, %u from her tummy, %u fell asleep sitting and lay from then on, %u frames fed lying; practising the belly crawl%s: %u pushes that slid back, %u crawls forward, %u back; "
	          "playing lying down%s: %u goals let through, %u frames of it shown (on any baby); %u shift+right-clicks on a baby past infancy; "
	          "growing: %u times a hand on a toy counted, %u and %u times time on the floor (lying, sitting); grasp 3 kept %u toys and dropped %u; %u left infancy; "
	          "goals by skills%s: %u not given to babies past infancy; throws of what can not be grabbed%s: %u not drawn; "
	          "goal searches that fed themselves%s: %u draws emptied, %u times over the limit; %u unknown names, %u faults",
	          g_stats.goalsAsked, g_stats.goalsRefused, g_stats.todoWeighed, g_stats.todoZeroed, g_stats.todoNone, g_stats.emptyKept, g_stats.tripUpdates, g_stats.tripsFailed, g_stats.faceAsked, g_stats.faceSkipped,
	          g_stats.drops, g_stats.dropsFloored, g_stats.entries, g_stats.entryCarried, g_stats.entryWaits, g_stats.entryStock,
	          g_env.milkOnly ? " (milk only)" : " (milk only off)", g_stats.foodRefused, g_stats.suckleRefused, g_stats.milkGiven, g_stats.medicineGiven, g_stats.drinkOffers, g_stats.drinkEdge, g_stats.drinkCrying, g_stats.drinkNo, g_stats.drinkYes, g_stats.drinkTold, g_stats.drinkCalmed,
	          g_env.people ? "" : " (off)", g_stats.peopleRefused, g_stats.peopleOwnRefused, g_stats.bringsLet,
	          g_env.voices ? "" : " (off)", g_stats.voiceWords, g_stats.voicePraised, g_stats.voiceKept,
	          g_env.noLearning ? "" : " (off)", g_stats.noUnheard, g_stats.scoldsUnheard,
	          g_env.babyTalk ? "" : " (off)", g_stats.talkSaid, g_stats.talkCries, g_stats.talkNoRoom, g_stats.talkAnswered, g_stats.talkAsleep, g_stats.talkTooSoon,
	          g_env.touchDrop ? "" : " (off)", g_stats.fumbleAsked, g_stats.touches, g_stats.touchJoys, g_env.toyJoy ? "" : " (off)", g_stats.reachAngryHappy,
	          g_env.rocking ? "" : " (off)", g_stats.rocks, g_stats.rockJoys, g_stats.rockTooSoon, g_stats.joyRefused, g_env.smallToys ? "" : " (off)", g_stats.takesLet,
	          g_env.lying ? "" : " (off)", g_stats.framesLying, g_stats.framesLift, g_stats.framesLay, g_stats.framesSeated, g_stats.putDownsBack, g_stats.putDownsTummy, g_stats.sideTurns,
	          g_env.sit ? "" : " (off)", g_stats.putDownsSit, g_stats.framesSitting, g_env.seats ? "" : " (off)", g_stats.seatDrops, g_stats.seatGoalsLet,
	          g_env.noUp ? "" : " (off)", g_stats.upSat, g_stats.upCrawls, g_stats.upCued, g_stats.upBack,
	          g_env.kneelPhoto ? "" : " (off)", g_stats.photos, g_stats.kneelsLet, g_env.bellyIdles ? "" : " (off)", g_stats.bellyCrawls, g_stats.bellyIdles,
	          g_env.flip ? "" : " (off)", g_stats.flipsBack, g_stats.flipsTummy, g_stats.flipsSitting, g_stats.flipsBusy, g_stats.pressHeld, g_stats.pressLifts,
	          g_stats.lieRests, g_stats.framesRest, g_stats.lieStirs, g_stats.headUpRests, g_stats.headDownRests, g_stats.lieDowns, g_stats.lieUps, g_stats.framesBetween, g_stats.lieRuns, g_stats.bigRuns, g_stats.bigWaits,
	          g_env.readTo ? "" : " (off)", g_stats.readDrops, g_stats.readGoalsLet, g_stats.readTrips, g_stats.pageTurns, g_stats.readJoys, g_stats.readTooSoon, g_stats.readAsleep,
	          g_env.noBottleTrips ? "" : " (off)", g_stats.bottleWaits, g_stats.bottleFails,
	          g_env.hungerCry ? "" : " (off)", g_stats.hungerChecks, g_stats.hungerAsleep, g_stats.hungerCrying, g_stats.hungerFeeding, g_stats.hungerChance, g_stats.hungerCries,
	          g_stats.playsLet, g_stats.playsInstead, g_stats.toysLeft, g_stats.tooYoung, g_stats.framesPlay, g_env.throwGrasp ? " (stopped)" : " (as stock)", g_stats.noThrows,
	          g_stats.chairFood, g_stats.chairBottle, g_env.fussUp ? "" : " (off)", g_stats.fussChecks, g_stats.fussOther, g_stats.fussBusy, g_stats.fussChance, g_stats.fusses,
	          g_env.ownRoll ? "" : " (off)", g_stats.rollTried, g_stats.rollsOwn[0], g_stats.rollsOwn[1], g_env.ownSit ? "" : " (off)", g_stats.sitTried, g_stats.sitsOwn[0], g_stats.sitsOwn[1], g_stats.sleepsLying, g_stats.framesFedLying, g_env.ownPush ? "" : " (off)", g_stats.pushTried, g_stats.pushesOwn[0], g_stats.pushesOwn[1],
	          g_env.lieFrame ? "" : " (off)", g_stats.lieGoalsLet, g_stats.framesLiePlay, g_stats.flipsOlder,
	          g_stats.gripPractice, g_stats.floorPractice[0], g_stats.floorPractice[1], g_stats.steadyKept, g_stats.steadyDropped, g_stats.leftInfancy, g_env.goalSkills ? "" : " (for infants only)", g_stats.olderRefused,
	          g_env.throwGrab ? "" : " (off)", g_stats.throwsUngrabbable, g_env.loopGuard ? "" : " (off)", g_stats.loopDraws, g_stats.loopTrips,
	          g_stats.unknownNames, g_stats.faults);
	out[cap - 1] = 0;
	{
		unsigned n = (unsigned)strlen(out);
		if (n + 1 < cap) { _snprintf(out + n, cap - n, "; %u lists emptied while a goal ran and left empty (no plan of goal -1 run)", g_stats.emptyRunKept); out[cap - 1] = 0; }
	}
}

void infantstay_remove(void)
{
	undo();
	g_on = false; g_real = -1;
	memset(&g_stats, 0, sizeof(g_stats)); memset(g_wait, 0, sizeof(g_wait)); memset(g_lie, 0, sizeof(g_lie)); memset(g_read, 0, sizeof(g_read)); memset(g_hungry, 0, sizeof(g_hungry));
}
