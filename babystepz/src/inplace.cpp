#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "patch.h"
#include "inplace.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void  (__fastcall *AddFn)(void *gm, void *edx, const void *token);
typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef int   (__fastcall *FnAdj)(void *self, void *edx, int adj);
typedef void  (__fastcall *ExecFn)(void *self, void *edx, void *chr, void *tok);

static InPlaceEnv   g_env;
static InPlaceStats g_st;
static bool         g_installed, g_on;
static void        *g_origPlan, *g_origGoal;
static SlotPatch    g_planPatch[1], g_goalPatch[1];

static const char *const WHY[IPW_COUNT] = { "answer_open", "chair_not_head", "busy", "queue_full", "no_link", "game_refused", "bring" };
static const char *const SITE[IP_ANSWER_SITES] = { "first_sight", "13h_not_met", "13h_reapproach", "18h", "19h" };

#define QUIET_MS  30000u
#define LONG_MS   60000u
#define CAP_MAX   64
#define LOG_FIRST 5u

struct Rec {
	void         *self;
	unsigned char guid[16];
	bool          open;
	bool          longNoted;
	void         *chair, *other;
	unsigned      since;
	bool          noted[IPW_COUNT];
	unsigned      lastNote[IPW_COUNT];
	unsigned      quiet[IPW_COUNT];
	unsigned      lastUse;
};
#define RECS 32
static Rec      g_rec[RECS];
static unsigned g_clock;

static void fault(const char *where, unsigned code)
{
	g_on = false; g_st.faults++;
	if (g_env.log) g_env.log("answer in place: exception 0x%08X in %s; answering in place is OFF for the rest of this session (a baby in the high chair gets no baby events again, and every add goes to the game as before)", code, where);
	if (g_env.note) g_env.note("fault,,piece=answer_in_place,code=%08X,note=off for this session (in %s)", code, where);
}

static void guid_hex(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static void describe(const void *s, char *out, unsigned cap)
{
	if (!s || (g_env.emptyCell && s == *g_env.emptyCell)) { _snprintf(out, cap, "-"); out[cap - 1] = 0; return; }
	if (g_env.describe) { g_env.describe(s, out, cap); return; }
	guid_hex(s, out, cap);
}

static Rec *rec_of(void *self, bool create)
{
	unsigned i, oldest = 0; const unsigned char *g = (const unsigned char *)self + g_env.offGuid;
	for (i = 0; i < RECS; i++) {
		if (g_rec[i].self != self) continue;
		if (memcmp(g_rec[i].guid, g, 16)) break;
		g_rec[i].lastUse = ++g_clock;
		return &g_rec[i];
	}
	if (!create) return NULL;
	if (i == RECS) {
		for (i = 0; i < RECS; i++) if (!g_rec[i].self) break;
		if (i == RECS) {
			for (i = 1; i < RECS; i++) if (g_rec[i].lastUse < g_rec[oldest].lastUse) oldest = i;
			i = oldest; g_st.recsEvicted++;
		}
	}
	memset(&g_rec[i], 0, sizeof(Rec));
	g_rec[i].self = self; memcpy(g_rec[i].guid, g, 16); g_rec[i].lastUse = ++g_clock;
	return &g_rec[i];
}

static int   goal_of(const char *t) { return AT(t, g_env.offTokGoal, int); }
static bool  marked(const char *t)  { return AT(t, g_env.offTokMark, int) == g_env.mark; }
static char *place(char *q, int i)  { return q + (unsigned)i * g_env.goalStride; }

static char *queue_of(void *baby, void **gmOut, int *cap)
{
	void *gm = AT(baby, g_env.offGoalManager, void *); char *q; int c;
	*cap = 0; if (gmOut) *gmOut = gm;
	if (!gm) return NULL;
	q = AT(gm, g_env.offGoals, char *); c = AT(gm, g_env.offGoalCount, int);
	if (!q || c < 2) return NULL;
	*cap = c > CAP_MAX ? CAP_MAX : c;
	return q;
}

static int find(char *q, int cap, int goal, bool mustMark)
{
	int i, g;
	for (i = 0; i < cap; i++) {
		g = goal_of(place(q, i));
		if (g == -1) break;
		if (g == goal && (!mustMark || marked(place(q, i)))) return i;
	}
	return -1;
}

static void *chair_of(void *baby)
{
	void *h = ((FnThis)g_env.fnInHostAlpo)(baby, 0);
	if (!h || (g_env.emptyCell && h == *g_env.emptyCell)) return NULL;
	return ((FnAdj)(*(void ***)h)[g_env.vslotGetAdj])(h, 0, g_env.seatAdj) == g_env.seatKind ? h : NULL;
}

bool inplace_events_ok(const void *baby)
{
	unsigned code = 0; bool ok = false; char *q, *head; int cap;
	if (!g_on) return false;
	g_st.gateAsked++;
	__try {
		if (chair_of((void *)baby) && AT(baby, g_env.offState, int) == g_env.stateSeated && (q = queue_of((void *)baby, NULL, &cap)) != NULL) {
			head = place(q, 0);
			ok = goal_of(head) == g_env.goalChair || (goal_of(head) == g_env.goalFace && marked(head));
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the gate (baby events in the high chair)", code); return false; }
	if (ok) g_st.gateOpen++;
	return ok;
}

enum Act { ACT_PASS = 0, ACT_DROP, ACT_ANSWER };
struct Decision {
	Act        act;
	InPlaceWhy why;
	Rec       *rec;
	void      *chair, *other, *chairS1;
	int        site, state;
};

static void decide(void *owner, void *gm, char *tok, int site, Decision *d)
{
	char *q, *head; void *qgm; int cap;
	d->chair = chair_of(owner);
	d->other = AT(tok, g_env.offTokSprite2, void *);
	if (site < 0) {
		if (!d->chair) return;
		d->rec = rec_of(owner, true); d->act = ACT_DROP; d->why = IPW_BRING;
		return;
	}
	g_st.answerAdds++;
	if (!d->chair) { g_st.notSeated++; return; }
	if (goal_of(tok) != g_env.goalFace) { g_st.notFace++; return; }
	d->rec = rec_of(owner, true);
	d->act = ACT_DROP;
	d->state = AT(owner, g_env.offState, int);
	if (d->rec->open) { d->why = IPW_ANSWER_OPEN; return; }
	q = queue_of(owner, &qgm, &cap);
	if (!q || qgm != gm) { d->why = IPW_CHAIR_NOT_HEAD; return; }
	head = place(q, 0);
	if (goal_of(head) != g_env.goalChair || AT(head, g_env.offTokStatus, int) != g_env.statusRunning ||
	    !AT(head, g_env.offTokDrop, unsigned char) || AT(head, g_env.offTokSprite2, void *) != d->chair) { d->why = IPW_CHAIR_NOT_HEAD; return; }
	if (d->state != g_env.stateSeated) { d->why = IPW_BUSY; return; }
	if (goal_of(place(q, cap - 1)) != -1) { d->why = IPW_QUEUE_FULL; return; }
	d->chairS1 = AT(head, g_env.offTokSprite1, void *);
	d->act = ACT_ANSWER;
}

static void drop_line(void *self, Decision *d)
{
	unsigned t; Rec *r = d->rec; char me[40], o[96];
	g_st.dropped[d->why]++;
	if (!g_env.note) return;
	t = g_env.now();
	if (r && r->noted[d->why] && t - r->lastNote[d->why] < QUIET_MS) { r->quiet[d->why]++; g_st.linesQuiet++; return; }
	guid_hex(self, me, sizeof(me)); describe(d->other, o, sizeof(o));
	g_env.note("inplace_answer,%s,site=%s,other=[%s],state=%d,outcome=dropped,why=%s,not_written=%u",
	           me, d->site >= 0 ? SITE[d->site] : "bring", o, d->state, WHY[d->why], r ? r->quiet[d->why] : 0);
	if (r) { r->noted[d->why] = true; r->lastNote[d->why] = t; r->quiet[d->why] = 0; }
}

static void add_answer(void *gm, char *tok)
{
	int pri = AT(tok, g_env.offTokPriority, int), mk = AT(tok, g_env.offTokMark, int);
	__try {
		AT(tok, g_env.offTokPriority, int) = g_env.answerPriority;
		AT(tok, g_env.offTokMark, int) = g_env.mark;
		((AddFn)g_env.stockAddGoal)(gm, 0, tok);
	}
	__finally { AT(tok, g_env.offTokPriority, int) = pri; AT(tok, g_env.offTokMark, int) = mk; }
}

static int chair_place(void *owner)
{
	char *q; int cap;
	q = queue_of(owner, NULL, &cap);
	return q ? find(q, cap, g_env.goalChair, false) : -1;
}

static bool after_adds(void *owner, int *chairAt)
{
	unsigned code = 0; bool h = false; char *q, *head; int cap;
	__try {
		q = queue_of(owner, NULL, &cap);
		*chairAt = q ? find(q, cap, g_env.goalChair, false) : -1;
		if (q) {
			head = place(q, 0);
			h = goal_of(head) == g_env.goalFace && marked(head);
			if (h) AT(head, g_env.offTokPriority, int) = g_env.chairPriority;
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("reading her queue after the answer went in", code); *chairAt = -2; h = false; }
	return h;
}

static bool build_chair(unsigned char *buf, void *s1, void *chair)
{
	AT(buf, g_env.offTokGoal, int) = g_env.goalChair;
	AT(buf, g_env.offTokPriority, int) = g_env.chairPriority;
	AT(buf, g_env.offTokMark, int) = g_env.mark;
	return g_env.linkAssign(buf + g_env.offTokLink1, s1) && g_env.linkAssign(buf + g_env.offTokLink2, chair);
}

static void answer(void *owner, void *gm, char *tok, Decision *d)
{
	__declspec(align(8)) unsigned char buf[0x200];
	char me[40], o[96], c[96]; bool built = false, in = false; int chairAt = -1; Rec *r = d->rec;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		built = build_chair(buf, d->chairS1, d->chair);
		if (built) {
			add_answer(gm, tok);
			((AddFn)g_env.stockAddGoal)(gm, 0, buf);
			in = after_adds(owner, &chairAt);
		}
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	if (!built) { d->why = IPW_NO_LINK; drop_line(owner, d); return; }
	if (chairAt == -2) return;
	if (!in) { d->why = IPW_GAME_REFUSED; drop_line(owner, d); return; }
	g_st.answered++;
	r->open = true; r->longNoted = false; r->chair = d->chair; r->other = d->other; r->since = g_env.now();
	if (chairAt == 1) g_st.queuedBehind++; else g_st.behindMissing++;
	guid_hex(owner, me, sizeof(me)); describe(d->other, o, sizeof(o)); describe(d->chair, c, sizeof(c));
	if (g_env.note) {
		g_env.note("inplace_answer,%s,site=%s,other=[%s],chair=[%s],outcome=answered", me, SITE[d->site], o, c);
		if (chairAt == 1) g_env.note("inplace_highchair,%s,event=queued_behind,place=1", me);
		else g_env.note("inplace_highchair,%s,event=behind_missing,place=%d,note=the backstop adds one when the answer has gone", me, chairAt);
	}
	if (g_env.log) {
		if (g_st.answered <= LOG_FIRST)
			g_env.log("answer in place: baby %s in the high chair answered %s in place (FaceToFace from the greeting, Highchair queued behind it)%s", me, o,
			          g_st.answered == LOG_FIRST ? " (the first 5 are logged here; the trace has every one)" : "");
		if (chairAt != 1)
			g_env.log("answer in place: WARNING baby %s: Highchair is not right behind her answer (place %d); the backstop will add it when the answer has gone", me, chairAt);
	}
}

bool inplace_seated_add(void *owner, void *gm, void *token, const void *ra, bool answerSite)
{
	unsigned code = 0; Decision d; int k;
	if (!g_on) return false;
	memset(&d, 0, sizeof(d)); d.site = -1;
	if (answerSite) {
		for (k = 0; k < IP_ANSWER_SITES; k++) if (ra == g_env.answerReturn[k]) { d.site = k; break; }
		if (d.site < 0) return false;
	}
	__try { decide(owner, gm, (char *)token, d.site, &d); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("weighing a seated baby's add (GoalManager slot 4)", code); return false; }
	if (d.act == ACT_PASS) return false;
	if (d.act == ACT_DROP) { drop_line(owner, &d); return true; }
	answer(owner, gm, (char *)token, &d);
	return true;
}

static void skip_walk(void *chr, char *ptok)
{
	unsigned code = 0; char *q, *tok; int cap; unsigned off; char me[40];
	__try {
		q = queue_of(chr, NULL, &cap);
		tok = ptok - g_env.offTokPlan;
		if (!q || tok < q) return;
		off = (unsigned)(tok - q);
		if (off % g_env.goalStride || off / g_env.goalStride >= (unsigned)cap) return;
		if (!marked(tok) || goal_of(tok) != g_env.goalFace) return;
		if (AT(ptok, g_env.offPlanState, int) != 0 || AT(ptok, g_env.offPlanStep, int) != 0) return;
		AT(ptok, g_env.offPlanStep, int) = g_env.faceStep;
		g_st.walksSkipped++;
		if (g_env.note) { guid_hex(chr, me, sizeof(me)); g_env.note("inplace_face,%s,step=%d,note=the walk skipped", me, g_env.faceStep); }
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("FaceToFace's plan (its table's slot 1)", code); }
}

static void __fastcall hk_plan(void *self, void *edx, void *chr, void *ptok)
{
	if (g_on && chr && ptok) skip_walk(chr, (char *)ptok);
	((ExecFn)g_origPlan)(self, edx, chr, ptok);
}

static bool guard(void *chr, char *tok)
{
	unsigned code = 0; void *chair = NULL, *seat; bool end = false, repoint = false; char me[40], c[96]; Rec *r;
	__try {
		if (!marked(tok) || AT(tok, g_env.offTokStatus, int) != 0) return false;
		chair = chair_of(chr);
		if (!chair) { AT(tok, g_env.offTokStatus, int) = g_env.statusDelete; end = true; }
		else {
			seat = AT(tok, g_env.offTokSprite2, void *);
			repoint = seat != chair;
		}
		guid_hex(chr, me, sizeof(me));
		if (end && (r = rec_of(chr, false)) != NULL) r->open = false;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("Highchair's goal (its table's slot 1)", code); return false; }
	if (end) {
		g_st.guardEnded++;
		if (g_env.note) g_env.note("inplace_highchair,%s,event=guard_ended,note=she is in no high chair", me);
		return true;
	}
	if (repoint) {
		if (!g_env.linkAssign(tok + g_env.offTokLink2, chair)) return false;
		g_st.guardRepointed++;
		describe(chair, c, sizeof(c));
		if (g_env.note) g_env.note("inplace_highchair,%s,event=guard_repointed,chair=[%s]", me, c);
	}
	g_st.chairStarts++;
	return false;
}

static void __fastcall hk_goal(void *self, void *edx, void *chr, void *tok)
{
	if (g_on && chr && tok && guard(chr, (char *)tok)) return;
	((ExecFn)g_origGoal)(self, edx, chr, tok);
}

enum TickAct { T_NONE = 0, T_RESUMED, T_LEFT, T_BACKSTOP };

static TickAct tick_read(void *baby, Rec *r, void **gmOut, void **chairOut, void **s1Out, int *head)
{
	char *q; int cap; void *chair;
	q = queue_of(baby, gmOut, &cap);
	*head = q ? goal_of(place(q, 0)) : -1;
	if (q && find(q, cap, g_env.goalFace, true) >= 0) {
		if (!r->longNoted && g_env.now() - r->since > LONG_MS) { r->longNoted = true; g_st.longAnswers++; return T_NONE; }
		return T_NONE;
	}
	r->open = false;
	chair = chair_of(baby);
	if (!chair) return T_LEFT;
	if (q && find(q, cap, g_env.goalChair, false) >= 0) return T_RESUMED;
	if (!q || !*gmOut) return T_NONE;
	*chairOut = chair; *s1Out = g_env.emptyCell ? *g_env.emptyCell : NULL;
	return T_BACKSTOP;
}

void inplace_tick(void *baby)
{
	unsigned code = 0; Rec *r; TickAct a; void *gm = NULL, *chair = NULL, *s1 = NULL; int head = -1, at = -1; bool longNow, built = false;
	char me[40];
	__declspec(align(8)) unsigned char buf[0x200];
	if (!g_on || !baby) return;
	__try {
		r = rec_of(baby, false);
		if (!r || !r->open) return;
		longNow = !r->longNoted;
		a = tick_read(baby, r, &gm, &chair, &s1, &head);
		longNow = longNow && r->longNoted;
		guid_hex(baby, me, sizeof(me));
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the tick (closing an answer, the backstop)", code); return; }
	if (longNow && g_env.note) g_env.note("inplace_highchair,%s,event=answer_long,note=an answer open for more than 60 s (Highchair is queued behind it)", me);
	if (a == T_RESUMED) { g_st.resumed++;   if (g_env.note) g_env.note("inplace_highchair,%s,event=resumed,head=%d", me, head); return; }
	if (a == T_LEFT)    { g_st.leftChair++; if (g_env.note) g_env.note("inplace_highchair,%s,event=left_chair,head=%d", me, head); return; }
	if (a != T_BACKSTOP) return;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		built = build_chair(buf, s1, chair);
		if (built) ((AddFn)g_env.stockAddGoal)(gm, 0, buf);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	__try { at = chair_place(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the backstop's check", code); }
	g_st.backstopAdded++;
	if (g_env.note) g_env.note("inplace_highchair,%s,event=backstop_added,head_was=%d,place=%d,built=%d", me, head, at, built ? 1 : 0);
	if (g_env.log) g_env.log("answer in place: BACKSTOP baby %s was in the high chair with no answer and no Highchair queued (head goal %d); Highchair %s (place %d). Please keep this log",
	                         me, head, built ? "added" : "NOT added: a link could not be set", at);
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

bool inplace_install(const InPlaceEnv &env, char *why, unsigned cap)
{
	PatchResult r; unsigned k;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.stockAddGoal || !env.fnTokenCtor || !env.fnTokenDtor || !env.fnInHostAlpo || !env.linkAssign || !env.emptyCell || !env.vslotGetAdj)
		return refuse(why, cap, "incomplete environment: AddGoal, GoalToken's constructor or destructor, GetInHostAlpo, the link assignment, g_EmptySprite or GetAdjValue's slot is missing");
	if (!env.planVtable || !env.stockPlanExecute || env.slotPlanExecute >= env.planSlots || !env.goalVtable || !env.stockGoalExecute || env.slotGoalExecute >= env.goalSlots)
		return refuse(why, cap, "incomplete environment: a table or its Execute is missing");
	if (!env.offSeat || !env.offState || !env.offGoalManager || !env.offGoals || !env.offGoalCount || !env.goalStride || !env.offGuid ||
	    !env.offTokGoal || !env.offTokStatus || !env.offTokPriority || !env.offTokMark || !env.offTokDrop || !env.offTokSprite1 || !env.offTokSprite2 ||
	    !env.offTokLink1 || !env.offTokLink2 || !env.offTokPlan || !env.offPlanState || !env.offPlanStep)
		return refuse(why, cap, "an engine offset is missing");
	if (env.offTokPlan + env.offPlanStep + 4 > env.goalStride || env.offTokDrop >= env.goalStride || env.goalStride > 0x200)
		return refuse(why, cap, "an offset lies outside a GoalToken (stride 0x%X)", env.goalStride);
	if (env.answerPriority <= env.chairPriority || env.chairPriority < 98 || env.answerPriority > 1000)
		return refuse(why, cap, "the answer's priority %d must be above Highchair's %d (98 or more)", env.answerPriority, env.chairPriority);
	if (env.goalChair == env.goalFace || env.mark == 0 || env.mark == -1 || env.faceStep < 1 || env.statusDelete == env.statusRunning)
		return refuse(why, cap, "the goal ids, the mark, the step or the statuses do not make sense");
	for (k = 0; k < IP_ANSWER_SITES; k++) if (!env.answerReturn[k]) return refuse(why, cap, "the answer sites' return addresses are missing");
	if (!env.now) return refuse(why, cap, "no clock");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0;
	g_origPlan = g_origGoal = NULL;
	g_planPatch[0].name = "BabyPlanFaceToFace::Execute"; g_planPatch[0].slot = env.slotPlanExecute;
	g_planPatch[0].expect = env.stockPlanExecute;       g_planPatch[0].replacement = (void *)hk_plan; g_planPatch[0].savedOrig = &g_origPlan;
	g_goalPatch[0].name = "BabyGoalHighchair::Execute"; g_goalPatch[0].slot = env.slotGoalExecute;
	g_goalPatch[0].expect = env.stockGoalExecute;       g_goalPatch[0].replacement = (void *)hk_goal; g_goalPatch[0].savedOrig = &g_origGoal;
	r = patch_slots_install(env.planVtable, env.planSlots, g_planPatch, 1, why, cap);
	if (r != PATCH_OK) return false;
	r = patch_slots_install(env.goalVtable, env.goalSlots, g_goalPatch, 1, why, cap);
	if (r != PATCH_OK) { patch_slots_remove(env.planVtable, env.planSlots, g_planPatch, 1); return false; }
	g_installed = g_on = true;
	if (g_env.note) g_env.note("inplace_highchair,,event=installed,note=FaceToFace's plan and Highchair's goal wrapped");
	return true;
}

bool inplace_live(void) { return g_installed && g_on; }

bool inplace_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "not installed");
	return patch_slots_hold(g_env.planVtable, g_env.planSlots, g_planPatch, 1, why, cap) &&
	       patch_slots_hold(g_env.goalVtable, g_env.goalSlots, g_goalPatch, 1, why, cap);
}

void inplace_stats(InPlaceStats *s) { *s = g_st; }

void inplace_remove(void)
{
	if (!g_installed) return;
	patch_slots_remove(g_env.planVtable, g_env.planSlots, g_planPatch, 1);
	patch_slots_remove(g_env.goalVtable, g_env.goalSlots, g_goalPatch, 1);
	g_installed = g_on = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0;
}
