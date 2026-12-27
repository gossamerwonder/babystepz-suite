#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "learn.h"
#include "conceptclass.h"

static LearnEnv   g_env;
static LearnStats g_st;
static bool       g_installed;
static bool       g_learnOn, g_forgetOn;
static SlotPatch  g_patch[2];
static unsigned   g_npatch;
static void      *g_origBio;

typedef void  (__fastcall *FnReinforce)(void *pers, void *edx, const void *tok, unsigned positive, unsigned small_);
typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef void  (__fastcall *FnThisArg)(void *self, void *edx, void *arg);
typedef const void *(__cdecl *FnGetGoal)(int index);
typedef unsigned (__fastcall *FnBool)(const void *self, void *edx);
typedef void  (__fastcall *FnBio)(void *self, void *edx);

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

static void *vcall0(void *obj, unsigned slot)
{
	return ((FnThis)(*(void ***)obj)[slot])(obj, 0);
}

static void label(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s)                                         { _snprintf(out, cap, "none");   out[cap - 1] = 0; return; }
	if (g_env.emptyCell  && s == *g_env.emptyCell)  { _snprintf(out, cap, "empty");  out[cap - 1] = 0; return; }
	if (g_env.cursorCell && s == *g_env.cursorCell) { _snprintf(out, cap, "cursor"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + OFF_Sprite_GUID;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static bool is_real(const void *s)
{
	return s && !(g_env.emptyCell && s == *g_env.emptyCell) && !(g_env.cursorCell && s == *g_env.cursorCell);
}

static void reinforce(void *pers, const void *tok, unsigned pos, unsigned sm)
{
	((FnReinforce)g_env.fnReinforce)(pers, 0, tok, pos, sm);
}

static void link_assign(char *link, void *s)
{
	if (AT(link, OFF_Link_Target, void *) == s) return;
	if (AT(link, OFF_Link_Next, char *) != link) ((FnThis)g_env.fnDetach)(link, 0);
	AT(link, OFF_Link_Target, void *) = s;
	if (s) {
		char *vb = (char *)s + OFF_Sprite_LinkVbptr;
		void *head = vb + AT(AT(vb, 0, char *), 4, int);
		((FnThisArg)(*(void ***)link)[VSLOT_Link_AttachTo])(link, 0, head);
	}
}

static void reinforce_held(void *pers, void *held, unsigned pos, unsigned sm)
{
	__declspec(align(8)) unsigned char buf[0x200];
	static_assert(GOALTOKEN_SIZE <= sizeof(buf), "a GoalToken must fit the buffer");
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		link_assign((char *)buf + OFF_Token_Link1, held);
		reinforce(pers, buf, pos, sm);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
}

bool learn_with_link(void *s, void (*fn)(void *ctx, const void *link), void *ctx)
{
	__declspec(align(8)) unsigned char buf[0x200];
	if (!g_installed || !s || !fn || !g_env.fnTokenCtor || !g_env.fnTokenDtor || !g_env.fnDetach) return false;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		link_assign((char *)buf + OFF_Token_Link1, s);
		fn(ctx, buf + OFF_Token_Link1);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	return true;
}

bool learn_link_assign(void *link, void *s)
{
	if (!g_installed || !link || !g_env.fnDetach) return false;
	link_assign((char *)link, s);
	return true;
}

bool learn_teach(void *baby, int goal, void *s1, void *s2, unsigned positive, unsigned small_)
{
	void *pers; __declspec(align(8)) unsigned char buf[0x200];
	if (!g_installed || !g_learnOn || !baby || !g_env.fnTokenCtor || !g_env.fnTokenDtor || !g_env.fnReinforce) return false;
	if (g_env.isInfant && g_env.isInfant(baby)) { g_st.infantSkipped++; return false; }
	pers = vcall0(baby, g_env.vslotGetPersonality);
	if (!pers) return false;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		if (goal >= 0) AT(buf, OFF_Token_Int, int) = goal;
		link_assign((char *)buf + OFF_Token_Link1, s1);
		link_assign((char *)buf + OFF_Token_Link2, s2);
		reinforce(pers, buf, positive ? 1u : 0u, small_ ? 1u : 0u);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	return true;
}

static void label_sprite(void *s, char *out, unsigned cap)
{
	const unsigned char *g; unsigned i;
	if (!is_real(s)) { label(s, out, cap); return; }
	g = (const unsigned char *)s + OFF_Sprite_GUID;
	for (i = 0; i < 16 && !g[i]; i++) {}
	if (i < 16) { label(s, out, cap); return; }
	_snprintf(out, cap, "cls:%d", (int)(short)(unsigned short)(UINT_PTR)vcall0(s, VSLOT_GetClassID));
	out[cap - 1] = 0;
}

static void reinforce_pair(void *pers, int goal, void *s1, void *s2, unsigned pos, unsigned sm)
{
	__declspec(align(8)) unsigned char buf[0x200];
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, OFF_Token_Int, int) = goal;
		link_assign((char *)buf + OFF_Token_Link1, s1);
		link_assign((char *)buf + OFF_Token_Link2, s2);
		reinforce(pers, buf, pos, sm);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
}

enum HostWhat { H_NONE, H_OFF, H_NOT_RUNNING, H_ROOM, H_SMALL, H_NOT_NAMED, H_ITSELF, H_PLAN_DONE,
                H_ABOUT, H_TARGET, H_HELD_UP, H_HELD };
static const char *const HOSTWHAT[] = { "none", "off", "not_running_goal", "room", "small", "goal_not_host", "host",
                                        "host_plan_done", "plan_sprite", "target", "held_up", "held" };
struct HostDiag { bool read; void *plan, *target, *heldUp; };

static bool live_in(const void *s, const void *host, const void *self) { return is_real(s) && s != host && s != self; }

static void *in_host_subject(void *self, const void *tok, unsigned sm, void **host, HostWhat *what, HostDiag *d, LearnStats *st)
{
	void *gm, *active, *plan, *s1, *s2, *held, *target, *heldUp;
	*host = NULL; *what = H_OFF; d->read = false; d->plan = d->target = d->heldUp = NULL;
	if (!g_env.inHost) return NULL;
	*what = H_NOT_RUNNING;
	gm = AT(self, g_env.offGoalManager, void *);
	if (!gm) return NULL;
	active = vcall0(gm, g_env.vslotGetActiveGoal);
	if (active != tok) return NULL;
	*what = H_ROOM;
	if (((FnThis)g_env.fnInHostArea)(self, 0)) return NULL;
	*host = ((FnThis)g_env.fnInHostAlpo)(self, 0);
	if (!*host) return NULL;
	if (sm) { *what = H_SMALL; st->hostSmall++; return NULL; }
	s1 = AT(tok, OFF_Token_Sprite1, void *); s2 = AT(tok, OFF_Token_Sprite2, void *);
	if (s1 != *host && s2 != *host) { *what = H_NOT_NAMED; st->hostNotNamed++; return NULL; }
	plan   = AT(tok, OFF_Token_PlanSprite1, void *);
	target = AT(self, g_env.offStateTarget, void *);
	heldUp = AT(self, g_env.offHeldUp, void *);
	held   = vcall0(self, g_env.vslotGetControlSprite);
	d->read = true; d->plan = plan; d->target = target; d->heldUp = heldUp;
	if (live_in(plan, *host, self) && (plan == target || plan == heldUp || plan == held)) {
		*what = H_ABOUT; st->hostAbout++; return plan;
	}
	if (g_env.planTargetTrusted >= 0 && AT(tok, OFF_Token_PlanId, int) == g_env.planTargetTrusted && live_in(target, *host, self)) {
		*what = H_TARGET; st->hostTarget++; return target;
	}
	if (live_in(heldUp, *host, self)) { *what = H_HELD_UP; st->hostHeldUp++; return heldUp; }
	if (live_in(held, *host, self))   { *what = H_HELD;    st->hostHeld++;   return held; }
	if (live_in(plan, *host, self)) { *what = H_PLAN_DONE; st->hostPlanDone++; }
	else                            { *what = H_ITSELF;    st->hostItself++; }
	return NULL;
}

enum OfferWhat { OF_NONE, OF_OFF, OF_HELD_UP, OF_HELD, OF_NOTHING };
static const char *const OFFERWHAT[] = { "none", "off", "held_up", "held", "nothing" };

static bool names_nothing(const void *s) { return !s || (g_env.emptyCell && s == *g_env.emptyCell); }

static void *offered_subject(void *self, const void *tok, unsigned sm, OfferWhat *what, LearnStats *st)
{
	void *gm, *heldUp, *held;
	*what = OF_OFF;
	if (!g_env.offered) return NULL;
	*what = OF_NONE;
	if (sm) return NULL;
	if (!names_nothing(AT(tok, OFF_Token_Sprite1, void *)) || !names_nothing(AT(tok, OFF_Token_Sprite2, void *))) return NULL;
	gm = AT(self, g_env.offGoalManager, void *);
	if (!gm || vcall0(gm, g_env.vslotGetActiveGoal) != tok) return NULL;
	heldUp = AT(self, g_env.offHeldUp, void *);
	if (is_real(heldUp) && heldUp != self) { *what = OF_HELD_UP; st->offeredHeldUp++; return heldUp; }
	held = vcall0(self, g_env.vslotGetControlSprite);
	if (is_real(held) && held != self)     { *what = OF_HELD;    st->offeredHeld++;   return held; }
	*what = OF_NOTHING; st->offeredNothing++;
	return NULL;
}

enum FedWhat { F_NO, F_STATE, F_BETWEEN };
static const char *const FEDWHAT[] = { "no", "state", "between_bites" };

static int concept_of(void *s) { return (int)(INT_PTR)vcall0(s, g_env.vslotConcept); }
static bool is_food(int c)     { return concept_is_food_kind(c); }

static void *fed_subject(void *self, const void *tok, unsigned sm, FedWhat *what, int *state, int *concept)
{
	void *gm, *target, *plan, *heldUp, *held; unsigned i; int c;
	*what = F_NO; *state = -1; *concept = -1;
	if (!g_env.food || sm) return NULL;
	gm = AT(self, g_env.offGoalManager, void *);
	if (!gm || vcall0(gm, g_env.vslotGetActiveGoal) != tok) return NULL;
	*state = AT(self, g_env.offCurrentState, int);
	target = AT(self, g_env.offStateTarget, void *);
	for (i = 0; i < g_env.nEatStates && *state != g_env.eatStates[i]; i++) {}
	if (i < g_env.nEatStates && is_real(target) && target != self && is_food(c = concept_of(target))) {
		*what = F_STATE; *concept = c; return target;
	}
	if (g_env.planBetweenBites < 0 || AT(tok, OFF_Token_PlanId, int) != g_env.planBetweenBites) return NULL;
	plan = AT(tok, OFF_Token_PlanSprite1, void *);
	if (!is_real(plan) || plan == self) return NULL;
	heldUp = AT(self, g_env.offHeldUp, void *);
	held   = vcall0(self, g_env.vslotGetControlSprite);
	if (plan != target && plan != heldUp && plan != held) return NULL;
	if (!is_food(c = concept_of(plan))) return NULL;
	*what = F_BETWEEN; *concept = c; return plan;
}

enum Outcome { O_REINFORCED, O_NOT_TRAINABLE, O_NO_GOAL, O_CURSOR, O_NO_PERSONALITY, O_FED };
static const char *const OUTCOME[] = { "reinforced", "not_trainable", "no_goal", "cursor_skipped", "no_personality", "fed" };

static void learn_inner(void *self, const void *tok, unsigned pos, unsigned sm)
{
	void *pers, *held, *plan, *s1, *s2, *host = NULL, *about = NULL; int goal; bool trainable = true; Outcome o = O_REINFORCED;
	HostWhat hostWhat = H_NONE; OfferWhat offWhat = OF_NONE; HostDiag diag = { false, NULL, NULL, NULL };
	const char *heldWhat = "none"; char me[40], h[40], hl[40], ab[40], dp[40], dt[40], du[40], fd[40], vs[16], is[16], tail[512]; int n;
	void *food = NULL; FedWhat fedWhat = F_NO; int state = -1, concept = -1, value = 0, inborn = 0; bool hasInborn = false, recorded = false;

	pers = vcall0(self, g_env.vslotGetPersonality);
	if (!pers) {
		g_st.noPersonality++;
		if (g_env.note) { label(self, me, sizeof(me)); g_env.note("learned,%s,goal=%d,outcome=%s", me, AT(tok, OFF_Token_Int, int), OUTCOME[O_NO_PERSONALITY]); }
		return;
	}

	goal = AT(tok, OFF_Token_Int, int);
	if (g_env.food) {
		__try { food = fed_subject(self, tok, sm, &fedWhat, &state, &concept); }
		__except (EXCEPTION_EXECUTE_HANDLER) {
			unsigned code = GetExceptionCode();
			g_env.food = false; g_st.foodFaults++; food = NULL; fedWhat = F_NO;
			if (g_env.log) g_env.log("learn food from feeding: exception 0x%08X reading her state, its target or the running goal; this part is OFF for the rest of this session (learning carries on, as before it: food from rows)", code);
			if (g_env.note) g_env.note("fault,,piece=learn_food,code=%08X,note=learn food from feeding off for this session", code);
		}
	}
	if (food) {
		o = O_FED; trainable = false;
		if (fedWhat == F_STATE) g_st.fedState++; else g_st.fedBetweenBites++;
		recorded = g_env.onFed(self, pers, food, concept, pos, fedWhat == F_STATE, &value, &inborn, &hasInborn);
		if (!recorded) g_st.fedNotRecorded++;
	} else if (goal != -1) {
		const void *g = ((FnGetGoal)g_env.fnGetGoal)(goal);
		if (!g)                                                  { trainable = false; o = O_NO_GOAL;       g_st.noGoal++; }
		else if (!(((FnBool)g_env.fnGetTrainable)(g, 0) & 0xFF)) { trainable = false; o = O_NOT_TRAINABLE; g_st.notTrainable++; }
	}
	if (trainable) {
		s1 = AT(tok, OFF_Token_Sprite1, void *); s2 = AT(tok, OFF_Token_Sprite2, void *);
		__try { about = in_host_subject(self, tok, sm, &host, &hostWhat, &diag, &g_st); }
		__except (EXCEPTION_EXECUTE_HANDLER) {
			unsigned code = GetExceptionCode();
			g_env.inHost = false; g_st.hostFaults++; about = host = NULL; hostWhat = H_OFF; diag.read = false;
			if (g_env.log) g_env.log("learn in a host: exception 0x%08X reading the running goal or the host; this part is OFF for the rest of this session (learning carries on, about the host as before)", code);
			if (g_env.note) g_env.note("fault,,piece=learn_in_host,code=%08X,note=learn in a host off for this session", code);
		}
		if (about) { if (s1 == host) s1 = about; if (s2 == host) s2 = about; }
		else {
			__try { about = offered_subject(self, tok, sm, &offWhat, &g_st); }
			__except (EXCEPTION_EXECUTE_HANDLER) {
				unsigned code = GetExceptionCode();
				g_env.offered = false; g_st.offeredFaults++; about = NULL; offWhat = OF_OFF;
				if (g_env.log) g_env.log("learn what is offered: exception 0x%08X reading the running goal or what is offered; this part is OFF for the rest of this session (learning carries on, as before)", code);
				if (g_env.note) g_env.note("fault,,piece=learn_offered,code=%08X,note=learn what is offered off for this session", code);
			}
			if (about) s1 = about;
		}
		if (g_env.skipCursor && g_env.cursorCell && *g_env.cursorCell &&
		    (s1 == *g_env.cursorCell || s2 == *g_env.cursorCell)) {
			o = O_CURSOR; g_st.cursorSkipped++;
			if (is_real(s1) || is_real(s2)) g_st.cursorBeside++;
		} else {
			unsigned passes = g_env.passes ? g_env.passes(self, s1, s2, pos) : 1, pass;
			if (passes > 3) passes = 1;
			for (pass = 0; pass < passes; pass++) {
				if (about) reinforce_pair(pers, goal, s1, s2, pos, sm);
				else       reinforce(pers, tok, pos, sm);
			}
			if (passes) {
				g_st.reinforced++;
				if (g_env.onReinforce) g_env.onReinforce(self, s1, s2, pos, sm, "learned");
			}
		}
	}

	held = vcall0(self, g_env.vslotGetControlSprite);
	plan = AT(tok, OFF_Token_PlanSprite1, void *);
	if (held) {
		if (held == plan)                                              { heldWhat = "plan_sprite"; g_st.heldIsPlanSprite++; }
		else if (about && held == about)                               { heldWhat = "subject";     g_st.heldIsSubject++; }
		else if (food && held == food)                                 { heldWhat = "food";        g_st.heldIsFood++; }
		else if (g_env.skipCursor && g_env.cursorCell && held == *g_env.cursorCell) { heldWhat = "cursor_skipped"; g_st.cursorSkipped++; }
		else if (g_env.skipHeld)                                       { heldWhat = "held_off"; g_st.heldOff++; }
		else {
			reinforce_held(pers, held, pos, sm); g_st.held++; heldWhat = NULL;
			if (g_env.onReinforce) g_env.onReinforce(self, held, NULL, pos, sm, "held");
		}
	}
	if (g_env.note) {
		label(self, me, sizeof(me));
		if (!heldWhat) label(held, h, sizeof(h));
		if (about) label_sprite(about, ab, sizeof(ab));
		tail[0] = 0; n = 0;
		if (!(hostWhat == H_NONE || hostWhat == H_OFF || hostWhat == H_NOT_RUNNING || hostWhat == H_ROOM)) {
			label_sprite(host, hl, sizeof(hl));
			n += _snprintf(tail + n, sizeof(tail) - n, ",host=%s,in_host=%s%s%s", hl, HOSTWHAT[hostWhat],
			               about && offWhat == OF_NONE ? ",about=" : "", about && offWhat == OF_NONE ? ab : "");
			if (diag.read && n >= 0 && n < (int)sizeof(tail)) {
				label_sprite(diag.plan, dp, sizeof(dp)); label_sprite(diag.target, dt, sizeof(dt)); label_sprite(diag.heldUp, du, sizeof(du));
				n += _snprintf(tail + n, sizeof(tail) - n, ",plan=%s,target=%s,held_up=%s", dp, dt, du);
			}
		}
		if ((offWhat == OF_HELD_UP || offWhat == OF_HELD || offWhat == OF_NOTHING) && n >= 0 && n < (int)sizeof(tail))
			n += _snprintf(tail + n, sizeof(tail) - n, ",offered=%s%s%s", OFFERWHAT[offWhat], about ? ",about=" : "", about ? ab : "");
		if (food && n >= 0 && n < (int)sizeof(tail)) {
			label_sprite(food, fd, sizeof(fd));
			if (recorded) _snprintf(vs, sizeof(vs), "%d", value); else _snprintf(vs, sizeof(vs), "none");
			if (recorded && hasInborn) _snprintf(is, sizeof(is), "%d", inborn); else _snprintf(is, sizeof(is), "none");
			vs[sizeof(vs) - 1] = is[sizeof(is) - 1] = 0;
			n += _snprintf(tail + n, sizeof(tail) - n, ",fed=%s,state=%d,food=%d,value=%s,inborn=%s,about=%s", FEDWHAT[fedWhat], state, concept, vs, is, fd);
		}
		tail[sizeof(tail) - 1] = 0;
		g_env.note("learned,%s,goal=%d,positive=%u,small=%u,outcome=%s,held=%s%s",
		           me, goal, pos, sm, OUTCOME[o], heldWhat ? heldWhat : h, tail);
	}
}

static void __fastcall learn_body(void *self, void *, void *tok, unsigned positive, unsigned small_, unsigned  )
{
	unsigned code = 0;
	g_st.calls++;
	if (!g_learnOn) return;
	if (g_env.isInfant && g_env.isInfant(self)) { g_st.infantSkipped++; return; }
	__try { learn_inner(self, tok, positive & 0xFF ? 1u : 0u, small_ & 0xFF ? 1u : 0u); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_learnOn = false; g_st.faults++;
		if (g_env.log) g_env.log("learning: exception 0x%08X in LearnByReinforcement; learning is OFF for the rest of this session (the slot now does what stock Babyz did: nothing)", code);
		if (g_env.note) g_env.note("fault,,piece=learning,code=%08X,note=learning off for this session", code);
	}
}

bool learn_pick(void *self, const void *tok, bool wantFed, bool wantHost, bool wantOffered, LearnPick *out)
{
	LearnStats scratch; FedWhat fw = F_NO; HostWhat hw = H_OFF; HostDiag d; OfferWhat ow = OF_OFF; int state = -1, concept = -1; void *s;
	memset(out, 0, sizeof(*out));
	out->concept = -1; out->state = -1; out->fedWhat = "off"; out->hostWhat = HOSTWHAT[H_OFF]; out->offeredWhat = OFFERWHAT[OF_OFF];
	if (!g_installed || !self || !tok) return false;
	memset(&scratch, 0, sizeof(scratch));
	if (wantFed && g_env.food) {
		s = fed_subject(self, tok, 0, &fw, &state, &concept);
		out->fedWhat = FEDWHAT[fw]; out->state = state;
		if (s) { out->food = s; out->concept = concept; out->viaState = fw == F_STATE; }
	}
	if (wantHost && g_env.inHost) {
		out->hostAbout = in_host_subject(self, tok, 0, &out->host, &hw, &d, &scratch);
		out->hostWhat = HOSTWHAT[hw];
	}
	if (wantOffered && g_env.offered) {
		out->offered = offered_subject(self, tok, 0, &ow, &scratch);
		out->offeredWhat = OFFERWHAT[ow];
	}
	return true;
}

struct PersRec { void *pers; unsigned intervals; unsigned lastUse; };
static PersRec  g_pers[64];
static unsigned g_persClock;

static PersRec *pers_rec(void *pers, bool *fresh)
{
	unsigned i, oldest = 0;
	*fresh = false;
	for (i = 0; i < 64; i++) if (g_pers[i].pers == pers) { g_pers[i].lastUse = ++g_persClock; return &g_pers[i]; }
	for (i = 1; i < 64; i++) if (g_pers[i].lastUse < g_pers[oldest].lastUse) oldest = i;
	g_pers[oldest].pers = pers; g_pers[oldest].intervals = 0; g_pers[oldest].lastUse = ++g_persClock;
	*fresh = true;
	return &g_pers[oldest];
}

static bool read_intelligence(void *pers, int *out)
{
	__declspec(align(8)) unsigned char dv[0x40]; char *attitudes, *values;
	static_assert(DATAVALUE_SIZE <= sizeof(dv), "a DataValue must fit the buffer");
	attitudes = (char *)((FnThis)g_env.fnGetGoalAttitudes)(pers, 0);
	if (!attitudes) return false;
	values = AT(attitudes, OFF_GoalDescriptor_Values, char *);
	if (!values) return false;
	((FnThisArg)g_env.fnDvCopy)(dv, 0, values + TRAIT_Intelligence * DATAVALUE_SIZE);
	__try {
		((FnThis)g_env.fnDvUpdate)(dv, 0);
		*out = AT(dv, OFF_DataValue_Base, int) + AT(dv, OFF_DataValue_Offset, int);
	}
	__finally { ((FnThis)g_env.fnDvDtor)(dv, 0); }
	return true;
}

static void forget_inner(void *self)
{
	void *pers; char *matrix; int *cells; int n, i, neg = 0, faded = 0, strongFaded = 0;
	unsigned now, last0, interval; bool fresh, due; PersRec *r; char me[40];

	pers = vcall0(self, g_env.vslotGetPersonality);
	if (!pers) return;
	r = pers_rec(pers, &fresh);
	now = g_env.now();
	interval = AT(pers, OFF_Pers_Interval, unsigned);

	if (interval == 0) {
		int intel; double v; unsigned iv;
		if (!read_intelligence(pers, &intel)) {
			if (fresh) {
				g_st.noAttitudes++;
				if (g_env.log) g_env.log("forgetting: a baby's Personality has no goal attitudes, so no Intelligence and no interval; it does not forget");
			}
			return;
		}
		v  = (intel + 10) * g_env.forgetScale + 0.5;
		iv = v < 1.0 ? 1u : v > 1e9 ? 1000000000u : (unsigned)v;
		AT(pers, OFF_Pers_Interval, unsigned) = iv;
		AT(pers, OFF_Pers_LastRelax, unsigned) = now;
		r->intervals = 0;
		g_st.inits++;
		if (g_env.note) { label(self, me, sizeof(me)); g_env.note("interval,%s,intelligence=%d,forget_scale=%g,interval_s=%u", me, intel, g_env.forgetScale, iv); }
		return;
	} else if (fresh && g_env.log) {
		label(self, me, sizeof(me));
		g_env.log("forgetting: baby %s already has a relax interval of %u s; left as it is (Memoryz set it before its 64-entry table dropped this baby, or a toy copied a Personality)", me, interval);
	}

	matrix = (char *)((FnThis)g_env.fnGetMatrix)(pers, 0);
	if (!matrix) return;

	last0 = AT(pers, OFF_Pers_LastRelax, unsigned);
	due = (int)(now - last0) >= (int)interval;
	if (due) {
		cells = AT(matrix, OFF_Matrix_Cells, int *); n = AT(matrix, OFF_Matrix_CellCount, int);
		for (i = 0; i < n; i++) if (cells[i] < 0) neg++;
	}

	((FnThis)g_env.fnRelax)(pers, 0);

	if (AT(pers, OFF_Pers_LastRelax, unsigned) == last0) return;
	g_st.relaxes++;
	g_st.dislikesEased += neg;
	r->intervals++;

	if (g_env.likeFade && g_env.likeFadeRatio) {
		bool ord = r->intervals % g_env.likeFadeRatio == 0;
		bool str = g_env.strongLikeRatio && r->intervals % (g_env.likeFadeRatio * g_env.strongLikeRatio) == 0;
		if (ord || str) {
			cells = AT(matrix, OFF_Matrix_Cells, int *); n = AT(matrix, OFF_Matrix_CellCount, int);
			for (i = 0; i < n; i++) {
				if (cells[i] <= 0) continue;
				if (cells[i] < g_env.strongLine) { if (ord) { cells[i]--; faded++; } }
				else if (str)                    { cells[i]--; strongFaded++; }
			}
			g_st.likesFaded += faded; g_st.strongLikesFaded += strongFaded;
		}
	}
	if (g_env.note) {
		label(self, me, sizeof(me));
		g_env.note("relax,%s,interval_no=%u,interval_s=%u,dislikes_eased=%d,likes_faded=%d,strong_likes_faded=%d",
		           me, r->intervals, interval, neg, faded, strongFaded);
	}
	if (g_env.onInterval) g_env.onInterval(self, r->intervals);
}

static void __fastcall forget_wrapper(void *self, void *)
{
	unsigned code = 0;
	((FnBio)g_origBio)(self, 0);
	g_st.bioCalls++;
	if (g_forgetOn) {
		__try { forget_inner(self); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
			g_forgetOn = false; g_st.forgetFaults++;
			if (g_env.log) g_env.log("forgetting: exception 0x%08X after HandleBiorhythms; forgetting and like-fade are OFF for the rest of this session (the game's own HandleBiorhythms still runs)", code);
			if (g_env.note) g_env.note("fault,,piece=forgetting,code=%08X,note=forgetting off for this session", code);
		}
	}
	if (g_env.onTick) g_env.onTick(self);
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool learn_install(const LearnEnv &env, char *why, unsigned cap)
{
	PatchResult r;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.learning && !env.forgetting) return refuse(why, cap, "neither learning nor forgetting is switched on");
	if (!env.vtable || !env.nslots || !env.now) return refuse(why, cap, "no vtable or no clock");
	if (!env.fnRelax && env.forgetting) return refuse(why, cap, "forgetting: RelaxAssociations not resolved");
	if (env.learning && (!env.fnReinforce || !env.fnTokenCtor || !env.fnTokenDtor || !env.fnDetach ||
	                     !env.fnGetGoal || !env.fnGetTrainable || !env.nowLearn))
		return refuse(why, cap, "learning: an engine function was not resolved");
	if (env.forgetting && (!env.fnGetMatrix || !env.fnGetGoalAttitudes || !env.fnDvCopy || !env.fnDvUpdate ||
	                       !env.fnDvDtor || !env.nowBiorhythms))
		return refuse(why, cap, "forgetting: an engine function was not resolved");
	if (env.learning && env.inHost && (!env.offGoalManager || !env.vslotGetActiveGoal || !env.fnInHostArea || !env.fnInHostAlpo ||
	                                   !env.offStateTarget || !env.offHeldUp))
		return refuse(why, cap, "learn in a host: the GoalManager offset, its slot, a host getter or a baby offset was not given");
	if (env.learning && env.offered && (!env.offGoalManager || !env.vslotGetActiveGoal || !env.offHeldUp || !env.emptyCell))
		return refuse(why, cap, "learn what is offered: the GoalManager offset, its slot, the held-up offset or the empty sprite was not given");
	if (env.learning && env.food && (!env.offGoalManager || !env.vslotGetActiveGoal || !env.offStateTarget || !env.offHeldUp ||
	                                 !env.offCurrentState || !env.vslotConcept || !env.onFed || !env.nEatStates ||
	                                 env.nEatStates > sizeof(env.eatStates) / sizeof(env.eatStates[0]) || env.foodFirst > env.foodLast))
		return refuse(why, cap, "learn food from feeding: the GoalManager offset, its slot, a baby offset, the eating states, the concept slot, the food range or the food memory was not given");
	if (env.learning && env.food && !concept_class_ready()) return refuse(why, cap, "learn food from feeding: the concept classifier is not installed (conceptclass.h)");
	if (env.learning && env.food && !concept_range_is(CC_FOOD_KIND, env.foodFirst, env.foodLast)) return refuse(why, cap, "learn food from feeding: the concept classifier does not agree that the food range is all food kinds");
	if (env.forgetting && !(env.forgetScale > 0.0 && env.forgetScale <= 1000.0))
		return refuse(why, cap, "forget_scale must be more than 0 and at most 1000");
	if (env.likeFade && env.forgetting && (env.likeFadeRatio < 1 || env.strongLikeRatio < 1 || env.strongLine < 1))
		return refuse(why, cap, "like_fade_ratio and strong_like_ratio must be at least 1");

	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_pers, 0, sizeof(g_pers)); g_persClock = 0;
	memset(g_patch, 0, sizeof(g_patch)); g_npatch = 0; g_origBio = NULL;
	if (env.learning) {
		SlotPatch &p = g_patch[g_npatch++];
		p.name = "LearnByReinforcement (learning)"; p.slot = env.slotLearn; p.expect = env.nowLearn; p.replacement = (void *)learn_body;
	}
	if (env.forgetting) {
		SlotPatch &p = g_patch[g_npatch++];
		p.name = "HandleBiorhythms (forgetting)"; p.slot = env.slotBiorhythms; p.expect = env.nowBiorhythms;
		p.replacement = (void *)forget_wrapper; p.savedOrig = &g_origBio;
	}
	g_learnOn = env.learning; g_forgetOn = env.forgetting;
	r = patch_slots_install(env.vtable, env.nslots, g_patch, g_npatch, why, cap);
	if (r != PATCH_OK) { g_npatch = 0; g_learnOn = g_forgetOn = false; return false; }
	g_installed = true;
	return true;
}

void *learn_slot_value(unsigned slot)
{
	unsigned i;
	if (!g_installed) return NULL;
	for (i = 0; i < g_npatch; i++) if (g_patch[i].slot == slot) return g_patch[i].replacement;
	return NULL;
}

bool learn_holds(LearnAbove above, char *why, unsigned cap)
{
	unsigned i; void *cur;
	if (!g_installed) return refuse(why, cap, "not installed");
	if (patch_slots_hold(g_env.vtable, g_env.nslots, g_patch, g_npatch, why, cap)) return true;
	for (i = 0; i < g_npatch; i++) {
		if (g_patch[i].slot >= g_env.nslots) return false;
		cur = g_env.vtable[g_patch[i].slot];
		if (cur == g_patch[i].replacement) continue;
		if (above && above(g_patch[i].slot, cur) == g_patch[i].replacement) continue;
		if (why && cap) {
			_snprintf(why, cap, "slot %u (%s) holds %p, ours is %p%s", g_patch[i].slot, g_patch[i].name, cur,
			          g_patch[i].replacement, above ? ", and it is not a Memoryz hook that calls ours" : "");
			why[cap - 1] = 0;
		}
		return false;
	}
	if (why && cap) why[0] = 0;
	return true;
}

void learn_state(bool *learningLive, bool *forgettingLive)
{
	if (learningLive)   *learningLive   = g_installed && g_learnOn;
	if (forgettingLive) *forgettingLive = g_installed && g_forgetOn;
}

void learn_stats(LearnStats *out) { *out = g_st; }

void learn_remove(void)
{
	if (g_installed) patch_slots_remove(g_env.vtable, g_env.nslots, g_patch, g_npatch);
	g_installed = false; g_learnOn = g_forgetOn = false; g_npatch = 0; g_origBio = NULL;
	memset(&g_st, 0, sizeof(g_st)); memset(g_pers, 0, sizeof(g_pers));
}
