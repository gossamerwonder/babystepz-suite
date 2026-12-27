#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include "aggro.h"
#include "patch.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef void  (__fastcall *FnPtr)(void *self, void *edx, void *a);
typedef void  (__fastcall *FnI)(void *self, void *edx, int a);
typedef void  (__fastcall *FnII)(void *self, void *edx, int a, int b);
typedef void  (__fastcall *FnPI)(void *self, void *edx, void *a, int b);
typedef int   (__fastcall *FnRetI)(void *self, void *edx, int a);
typedef int   (__fastcall *FnRetP)(void *self, void *edx, void *a);
typedef unsigned char (__fastcall *FnPop)(void *self, void *edx, int *flags);
typedef unsigned char (__fastcall *FnCued)(void *self, void *edx, int cue);
typedef int  *(__fastcall *FnBallPt)(void *self, void *edx, int *ret, int ball);
typedef const int *(__fastcall *FnRect)(void *self, void *edx);
typedef double *(__fastcall *FnVel)(void *self, void *edx, double *ret, int x, int y);
typedef int   (__fastcall *FnStrength)(void *self, void *edx, int positive, int small_);
typedef void  (__fastcall *FnReinforce)(void *self, void *edx, const void *tok, unsigned positive, unsigned small_);
typedef int   (__fastcall *FnTokArg)(void *self, void *edx, const void *tok);
typedef void  (__fastcall *FnDiscipline)(void *self, void *edx, void *a, void *b, unsigned small_);
typedef int   (__cdecl *FnNorm)(int angle);
typedef void  (__cdecl *FnProj)(int *pt, int angle, long dist);
typedef int   (__fastcall *FnRet)(void *self, void *edx);
typedef void  (__fastcall *FnPlanExec)(void *self, void *edx, void *chr, void *ptok);

#define MAX_REC   24u
#define MAX_INC   16u
#define MAX_HIST  64u
#define MAX_BABY  32u
#define MAX_FAULTS 3u

enum { ROLE_NONE = 0, ROLE_SWING = 1, ROLE_FALL = 2 };

static const char *const KIND[AK_GOALS] = { "hit", "trip", "steal", "fall" };

struct Rec {
	bool          used;
	void         *baby;
	unsigned char guid[16];
	unsigned      nextCheck;
	unsigned      lastAct;
	bool          open, forced;
	int           kind, inc;
	void         *victim;
	unsigned char vguid[16];
	unsigned      openedAt;
	int           walkBest;
	unsigned      walkProgressAt, walkProbeNext;
	bool          walkNearSeen;
	bool          chaseMark, handWait, beside;
	int           chaseX, chaseY, swingTries;
	unsigned      nearAt;
	bool          landed;
	void         *toy;
	bool          taken, anySide;
	unsigned      takenAt; int picks;
	bool          snatching, noSnatch;
	int           snatchTries;
	void         *stolen;
	unsigned      stolenAt;
	int           role;
	bool          swingDone, swingHit;
	unsigned      swingAt, pops;
	bool          fallOpen, fallPushed, fallDone, fallProbe;
	void         *fallBy;
	unsigned      fallQueuedAt, fallAt;
	int           fallStage, fallScript;
	bool          upset, upsetSad;
	int           upsetKind;
	unsigned char fallByGuid[16];
	bool          tantrumWant, tantrumOn;
	unsigned      tantrumAt; int tantrumN;
	unsigned      fallDoneAt;
	int           fallNeutral0;
	int           tripStartGap;
	int           touch, touchBest;
	bool          called;
	int           call, callX, callY;
	unsigned      walkAt;
	int           keyWhy;
	unsigned      probeAt, probeNext;
	int           probeN, probeRect[4];
	int           faceId, faceType, faceLife0, faceLastLife;
	unsigned      faceAt, faceUntil, faceSeenAt;
	int           faceStrength;
	void         *faceBy; unsigned char faceByGuid[16];
	int           faceKind;
};

enum { CALL_NONE, CALL_WALK, CALL_FALL };

struct Inc {
	bool          used, running, landed;
	void         *agg, *vic;
	unsigned char ag[16], vg[16];
	int           kind;
	unsigned      at, scolds;
};

struct Hist { bool used; unsigned char ag[16], vg[16]; unsigned at; };

static AggroEnv      g_env;
static AggroScoldEnv g_sEnv;
static AggroStats    g_st;
static bool          g_installed, g_live, g_sInstalled, g_sLive;
static Rec           g_rec[MAX_REC];
static Inc           g_inc[MAX_INC];
static Hist          g_hist[MAX_HIST];
static unsigned      g_histNext, g_incNext;
static int           g_forceAgain;
static int           g_force = -1;
static unsigned      g_keyLines;
static int           g_goal[AK_GOALS] = { -1, -1, -1, -1 }, g_plan[AK_GOALS] = { -1, -1, -1, -1 };
static bool          g_idsTried, g_anyKind;
static unsigned      g_faults;
static unsigned      g_probeLeft;
static SlotPatch     g_carrier[1], g_scold[1];
static void        **g_carrierVt;
static unsigned      g_carrierSlots;
static void         *g_carrierStock, *g_scoldOrig;

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (!why || !cap) return;
	va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap);
	why[cap - 1] = 0;
}

static void guid_hex(const void *s, char *out, unsigned cap)
{
	const unsigned char *g; unsigned i, o = 0;
	if (!s || cap < 9) { if (cap) out[0] = 0; return; }
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 4 && o + 2 < cap; i++) o += (unsigned)_snprintf(out + o, cap - o, "%02X", g[i]);
	out[cap - 1] = 0;
}

static void desc(const void *s, char *out, unsigned cap)
{
	if (g_env.describe) g_env.describe(s, out, cap);
	else guid_hex(s, out, cap);
}

static bool same_guid(const void *s, const unsigned char *g) { return s && !memcmp((const char *)s + g_env.offGuid, g, 16); }

static unsigned rnd(void) { return g_env.rnd ? (g_env.rnd() & 0x7FFF) : 0u; }

static void ids_reset(void) { unsigned k; for (k = 0; k < AK_GOALS; k++) g_goal[k] = g_plan[k] = -1; g_idsTried = g_anyKind = false; }

static void fault(const char *where, unsigned code)
{
	g_st.faults++; g_faults++;
	if (g_env.log) g_env.log("aggro: exception 0x%08X in %s%s", code, where, g_faults >= MAX_FAULTS ? "; the part is switched off for this session (the game goes on as stock)" : "");
	if (g_faults >= MAX_FAULTS) g_live = false;
}

static Rec *rec_of(void *baby, bool create)
{
	unsigned i; Rec *freeR = NULL;
	if (!baby) return NULL;
	for (i = 0; i < MAX_REC; i++) {
		Rec &r = g_rec[i];
		if (r.used && r.baby == baby) {
			if (same_guid(baby, r.guid)) return &r;
			memset(&r, 0, sizeof(r));
			if (!freeR) freeR = &r;
			continue;
		}
		if (!r.used && !freeR) freeR = &r;
	}
	if (!create || !freeR) return NULL;
	memset(freeR, 0, sizeof(*freeR));
	freeR->used = true; freeR->baby = baby; freeR->inc = -1;
	memcpy(freeR->guid, (const char *)baby + g_env.offGuid, 16);
	return freeR;
}

double aggro_rate_per_hour(int n, const int pts[5])
{
	int seg; double t;
	if (n <= 0) return pts[0] / 100.0;
	if (n >= 100) return pts[4] / 100.0;
	seg = n / 25; t = (n - seg * 25) / 25.0;
	return (pts[seg] + (pts[seg + 1] - pts[seg]) * t) / 100.0;
}

double aggro_hate_factor(int liking, int theirs, const AggroEnv &e)
{
	double f;
	if (!e.hate || liking < 0) return 1.0;
	if (liking >= 50) f = 1.0;
	else if (liking > e.dislikeLine) f = 1.0 + (e.hateMultDislike - 1.0) * (50 - liking) / (double)(50 - e.dislikeLine);
	else if (liking > e.hateLine) f = e.hateMultDislike + (e.hateMultHate - e.hateMultDislike) * (e.dislikeLine - liking) / (double)(e.dislikeLine - e.hateLine);
	else f = e.hateMultHate;
	if (theirs >= 0 && theirs <= e.dislikeLine) f *= e.hateMultMutualPct / 100.0;
	return f;
}

double aggro_trip_factor(int kind, int naughtiness, int liking, bool dislikes, const AggroEnv &e)
{
	if (kind != AK_TRIP || !e.tripFeelings) return 1.0;
	if (dislikes || (liking >= 0 && liking <= e.dislikeLine)) return 1.0;
	if (liking < e.likeLine && naughtiness >= e.tripNaughtyLine) return 1.0;
	return e.tripRarePct / 100.0;
}

double aggro_victim_weight(int liking)
{
	if (liking < 0) return 1.0;
	if (liking <= 25) return 3.0;
	if (liking <= 50) return 3.0 - 2.0 * (liking - 25) / 25.0;
	if (liking >= 100) return 0.5;
	return 1.0 - 0.5 * (liking - 50) / 50.0;
}

bool aggro_call_point(const int ra[4], const int rv[4], const int area[4], int reach, int *x, int *y)
{
	int cx = (rv[0] + rv[2]) / 2, side[2] = { area[0] + reach, area[2] - reach }, far_ = reach * 3 / 2;
	int k = aggro_rects_meet(ra, rv) ? side[1] - cx > cx - side[0] : ra[0] + ra[2] > rv[0] + rv[2];
	if (abs(side[k] - cx) < far_) k = 1 - k;
	if (abs(side[k] - cx) < far_) return false;
	*x = side[k]; *y = (rv[1] + rv[3]) / 2;
	return true;
}

bool aggro_is_sad(int liking, int nurturing, bool needy, const AggroEnv &e, int *reasons)
{
	int n = 0;
	if (liking > e.friendLine) n++;
	if (nurturing >= e.nurtureLine) n++;
	if (needy) n++;
	if (reasons) *reasons = n;
	return n > 0;
}

int aggro_cry_pct(int kind, int reasons, const AggroEnv &e)
{
	int p;
	if (kind < 0 || kind >= AK_KINDS || reasons <= 0) return 0;
	p = e.cryPct[kind] + e.cryPerReason * (reasons - 1);
	if (p > e.cryMax) p = e.cryMax;
	if (p < 0) p = 0;
	return p;
}

int aggro_liking_delta(int kind, int priorActs, bool mad, int liking, const AggroEnv &e)
{
	int s;
	if (kind < 0 || kind >= AK_KINDS) return 0;
	s = e.stepPts[kind];
	if (kind == AK_TRIP && e.tripFlat) return -s;
	if (priorActs == 1) s = s * 3 / 2;
	else if (priorActs >= 2) s = s * 2;
	if (mad && liking >= 0 && liking - e.dislikeLine > s) s = liking - e.dislikeLine;
	return -s;
}

int aggro_pick_kind(unsigned possible, const int weight[AK_KINDS], unsigned roll)
{
	int k, total = 0, r;
	for (k = 0; k < AK_KINDS; k++) if ((possible >> k) & 1u && weight[k] > 0) total += weight[k];
	if (total <= 0) return -1;
	r = (int)(roll % (unsigned)total);
	for (k = 0; k < AK_KINDS; k++) {
		if (!((possible >> k) & 1u) || weight[k] <= 0) continue;
		if (r < weight[k]) return k;
		r -= weight[k];
	}
	return -1;
}

int aggro_fall_script(int stage, unsigned roll, const AggroEnv &e)
{
	return stage >= e.fallSplitStage ? e.fall4[roll % 4u] : e.fall3[roll % 3u];
}

bool aggro_rects_meet(const int a[4], const int b[4]) { return a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3]; }

int aggro_rect_gap(const int a[4], const int b[4])
{
	int dx = b[0] - a[2] > a[0] - b[2] ? b[0] - a[2] : a[0] - b[2], dy = b[1] - a[3] > a[1] - b[3] ? b[1] - a[3] : a[1] - b[3];
	if (dx < 0) dx = 0;
	if (dy < 0) dy = 0;
	return (int)(sqrt((double)dx * dx + (double)dy * dy) + 0.5);
}

double aggro_pref_factor(int attitude, const AggroEnv &e)
{
	double f;
	if (!e.goalPref || attitude < 0) return 1.0;
	if (attitude < e.prefLo) attitude = e.prefLo;
	if (attitude > e.prefHi) attitude = e.prefHi;
	f = (attitude - 50) / 50.0 + 1.0;
	if (f < e.prefFloorPct / 100.0) f = e.prefFloorPct / 100.0;
	return f;
}

static bool inc_live(const Inc &c, unsigned now, unsigned windowMs) { return c.used && (c.running || (unsigned)(now - c.at) <= windowMs); }

AggroRoute aggro_route_for(void *baby, unsigned now, unsigned windowMs)
{
	unsigned i; bool any = false;
	for (i = 0; i < MAX_INC; i++) {
		const Inc &c = g_inc[i];
		if (!inc_live(c, now, windowMs)) continue;
		any = true;
		if (c.agg == baby && same_guid(baby, c.ag)) return AR_AGGRESSOR;
	}
	return any ? AR_SWALLOW : AR_STOCK;
}

static int inc_open(void *agg, void *vic, int kind, unsigned now)
{
	unsigned k = g_incNext++ % MAX_INC; Inc &c = g_inc[k];
	memset(&c, 0, sizeof(c));
	c.used = true; c.running = true; c.agg = agg; c.vic = vic; c.kind = kind; c.at = now;
	memcpy(c.ag, (const char *)agg + g_env.offGuid, 16); memcpy(c.vg, (const char *)vic + g_env.offGuid, 16);
	return (int)k;
}

static void hist_add(void *agg, void *vic, unsigned now)
{
	Hist &h = g_hist[g_histNext++ % MAX_HIST];
	h.used = true; h.at = now;
	memcpy(h.ag, (const char *)agg + g_env.offGuid, 16); memcpy(h.vg, (const char *)vic + g_env.offGuid, 16);
}

static int hist_count(void *agg, void *vic, unsigned now, unsigned ms, bool both)
{
	unsigned i; int n = 0;
	for (i = 0; i < MAX_HIST; i++) {
		const Hist &h = g_hist[i];
		if (!h.used || (unsigned)(now - h.at) > ms) continue;
		if (same_guid(agg, h.ag) && same_guid(vic, h.vg)) n++;
		else if (both && same_guid(vic, h.ag) && same_guid(agg, h.vg)) n++;
	}
	return n;
}

static void *gm_of(void *baby) { return AT(baby, g_env.offGoalManager, void *); }
static void gm_call(void *baby, unsigned slot) { void *gm = gm_of(baby); if (gm) ((FnThis)(*(void ***)gm)[slot])(gm, 0); }
static void plan_fail(void *baby)    { gm_call(baby, g_env.gmSlotPlanFail); }
static void plan_success(void *baby) { gm_call(baby, g_env.gmSlotPlanSuccess); }
static void *vslot(void *o, unsigned s) { return (*(void ***)o)[s]; }

static char *queue_of(void *baby, int *cap)
{
	void *gm = gm_of(baby);
	if (!gm) return NULL;
	*cap = AT(gm, g_env.offGoalCount, int);
	return AT(gm, g_env.offGoals, char *);
}

static int kind_of_goal(int g)
{
	int k;
	if (g < 0) return -1;
	for (k = 0; k < AK_GOALS; k++) if (g == g_goal[k]) return k;
	return -1;
}
static bool is_ours(int g) { int k = kind_of_goal(g); return k >= 0 && k < AK_KINDS; }

static char *token_of_plan(void *baby, char *ptok, int *kind)
{
	char *q, *tok; int cap; unsigned off;
	*kind = -1;
	q = queue_of(baby, &cap);
	tok = ptok - g_env.offTokPlan;
	if (!q || tok < q || cap <= 0) return NULL;
	off = (unsigned)(tok - q);
	if (off % g_env.goalStride || off / g_env.goalStride >= (unsigned)cap) return NULL;
	if (AT(tok, g_env.offTokMark, int) != g_env.mark || (*kind = kind_of_goal(AT(tok, g_env.offTokGoal, int))) < 0) { *kind = -1; return NULL; }
	return tok;
}

static int find_tok(void *baby, int which)
{
	char *q; int cap, i;
	q = queue_of(baby, &cap);
	if (!q) return -1;
	for (i = 0; i < cap && i < 64; i++) {
		char *t = q + (unsigned)i * g_env.goalStride; int g = AT(t, g_env.offTokGoal, int);
		if (AT(t, g_env.offTokMark, int) != g_env.mark) continue;
		if (which < 0 ? is_ours(g) : (g >= 0 && g == g_goal[which])) return i;
	}
	return -1;
}

static bool victim_there(void *v, const unsigned char *g)
{
	void *list[MAX_BABY]; unsigned n, i; bool in = false;
	if (!v || !g_env.babies) return false;
	n = g_env.babies(list, MAX_BABY);
	for (i = 0; i < n; i++) if (list[i] == v) in = true;
	return in && same_guid(v, g);
}

static bool victim_ok(void *v, const unsigned char *g, const char **why)
{
	*why = "gone";
	if (!victim_there(v, g)) return false;
	*why = NULL;
	if (g_env.freeOf && !g_env.freeOf(v, why)) return false;
	return true;
}

static void rect_of(void *s, int out[4])
{
	const int *r = ((FnRect)vslot(s, g_env.vsGetDrawRect))(s, 0);
	out[0] = r[0]; out[1] = r[1]; out[2] = r[2]; out[3] = r[3];
}

static int gap_of(void *a, void *b)
{
	const int *ra = ((FnRect)vslot(a, g_env.vsGetDrawRect))(a, 0), *rb = ((FnRect)vslot(b, g_env.vsGetDrawRect))(b, 0);
	double dx, dy;
	if (!ra || !rb) return -1;
	dx = (ra[0] + ra[2]) / 2.0 - (rb[0] + rb[2]) / 2.0; dy = (ra[1] + ra[3]) / 2.0 - (rb[1] + rb[3]) / 2.0;
	return (int)(sqrt(dx * dx + dy * dy) + 0.5);
}

static int edge_gap_of(void *a, void *b)
{
	const int *ra = ((FnRect)vslot(a, g_env.vsGetDrawRect))(a, 0), *rb = ((FnRect)vslot(b, g_env.vsGetDrawRect))(b, 0);
	return ra && rb ? aggro_rect_gap(ra, rb) : -1;
}

static int limb_gap_of(void *self, void *vic)
{
	int own[8][2], p[2], n = 0, i, k; double best = -1.0;
	for (i = 0; i < 6; i++) if (g_env.ballAt(self, g_env.legBalls[i], own[n])) n++;
	if (g_env.onFeet(self) != 1) for (i = 0; i < 2; i++) if (g_env.ballAt(self, g_env.handBalls[i], own[n])) n++;
	for (k = 0; k < 6; k++) {
		if (!g_env.ballAt(vic, g_env.legBalls[k], p)) continue;
		for (i = 0; i < n; i++) {
			double dx = own[i][0] - p[0], dy = own[i][1] - p[1], d = dx * dx + dy * dy;
			if (best < 0.0 || d < best) best = d;
		}
	}
	return best < 0.0 ? -1 : (int)(sqrt(best) + 0.5);
}

static int cur_neutral(void *baby) { return g_env.fnCurNeutral ? ((FnRet)g_env.fnCurNeutral)(baby, 0) : -1; }

static int raise_emotion(void *baby, int type, void *cause, int strength, int priority, int life)
{
	__declspec(align(8)) unsigned char buf[0x80];
	void *em = AT(baby, g_env.offEmotionManager, void *); int id = -2;
	if (!em || !g_env.fnEmotionCtor || !g_env.fnEmotionDtor) return -2;
	((FnThis)g_env.fnEmotionCtor)(buf, 0);
	__try {
		AT(buf, g_env.offEmoType, int) = type;
		g_env.linkAssign(buf + g_env.offEmoLink1, cause ? cause : (g_env.emptyCell ? *g_env.emptyCell : NULL));
		if (g_env.emptyCell) g_env.linkAssign(buf + g_env.offEmoLink2, *g_env.emptyCell);
		AT(buf, g_env.offEmoPriority, int) = priority;
		AT(buf, g_env.offEmoStrength, int) = strength;
		AT(buf, g_env.offEmoLife, int) = life;
		AT(buf, g_env.offEmoDecay, int) = g_env.emoDecay;
		id = ((FnTokArg)vslot(em, g_env.emSlotAdd))(em, 0, buf);
	}
	__finally { ((FnThis)g_env.fnEmotionDtor)(buf, 0); }
	return id;
}

static char *face_token(void *baby, int id, int type)
{
	void *em = AT(baby, g_env.offEmotionManager, void *); char *arr, *t; unsigned i; int ty;
	if (!em || !(arr = AT(em, g_env.offEmTokens, char *))) return NULL;
	for (i = 0; i < g_env.emTokensMax; i++) {
		t = arr + i * g_env.emTokenSize;
		if ((ty = AT(t, g_env.offEmoType, int)) == -1) break;
		if (ty == type && AT(t, g_env.offEmoId, int) == id && AT(t, g_env.offEmoPriority, int) == g_env.victimPriority && AT(t, g_env.offEmoDecay, int) == g_env.emoDecay) return t;
	}
	return NULL;
}

static void face_end(void *baby, Rec *r, unsigned now, const char *how)
{
	char vg[12]; char *t = face_token(baby, r->faceId, r->faceType); int life = t ? AT(t, g_env.offEmoLife, int) : -1;
	unsigned held = now - r->faceAt; double rate = 0.0;
	guid_hex(baby, vg, sizeof(vg));
	if (t && how[0] == 'h') {
		if (held) rate = (r->faceLife0 - life) * 1000.0 / held;
		if (life > 1) AT(t, g_env.offEmoLife, int) = 1;
		g_st.faceHeld++;
		if (g_env.log) g_env.log("aggro: victim %s's %s face held after %u ms (%u ms set): it had drained %d of its %d ticks, %.1f a second; it ends at her next update",
		                         vg, r->faceType == g_env.emoSad ? "Sad" : "Angry", held, r->faceUntil - r->faceAt, r->faceLife0 - life, r->faceLife0, rate);
		if (g_env.note) g_env.note("aggro_face_end,%s,type=%d,id=%d,outcome=held,held_ms=%u,set_ms=%u,life0=%d,life=%d,ticks_per_s=%.1f", vg, r->faceType, r->faceId, held, r->faceUntil - r->faceAt, r->faceLife0, life, rate);
	} else {
		bool over = how[0] == 'r';
		if (over) g_st.faceReplaced++; else g_st.faceEarly++;
		if (r->faceSeenAt && r->faceSeenAt != r->faceAt) rate = (r->faceLife0 - r->faceLastLife) * 1000.0 / (r->faceSeenAt - r->faceAt);
		if (g_env.log) g_env.log("aggro: victim %s's %s face %s, %u ms into its %u ms (last seen at %u ms with %d of its %d ticks left, %.1f a second)%s",
		                         vg, r->faceType == g_env.emoSad ? "Sad" : "Angry", over ? "is replaced by a newer one" : "went EARLY", held, r->faceUntil - r->faceAt, r->faceSeenAt - r->faceAt, r->faceLastLife, r->faceLife0, rate,
		                         over ? "" : ": its lifetime ran out first (aggro_victim_face_life_per_s), or the game took it");
		if (g_env.note) g_env.note("aggro_face_end,%s,type=%d,id=%d,outcome=%s,held_ms=%u,set_ms=%u,life0=%d,life=%d,seen_ms=%u,ticks_per_s=%.1f", vg, r->faceType, r->faceId, over ? "replaced" : "early", held, r->faceUntil - r->faceAt, r->faceLife0, r->faceLastLife, r->faceSeenAt - r->faceAt, rate);
	}
	r->faceUntil = 0;
}

static char *face_put_back(void *baby, Rec *r)
{
	void *em = AT(baby, g_env.offEmotionManager, void *), *list[MAX_BABY], *by = NULL; char *first, *t; int id, type, over, pri; unsigned n, i;
	if (!em || !(first = AT(em, g_env.offEmTokens, char *))) return NULL;
	type = AT(first, g_env.offEmoType, int); pri = AT(first, g_env.offEmoPriority, int); over = AT(first, g_env.offEmoId, int);
	if (pri <= g_env.victimPriority || over <= r->faceId) return NULL;
	n = g_env.babies ? g_env.babies(list, MAX_BABY) : 0;
	for (i = 0; i < n; i++) if (list[i] == r->faceBy && same_guid(r->faceBy, r->faceByGuid)) by = r->faceBy;
	id = raise_emotion(baby, r->faceType, by, r->faceStrength, g_env.victimPriority, r->faceLastLife);
	if (!(t = face_token(baby, id, r->faceType))) return NULL;
	AT(t, g_env.offEmoId, int) = r->faceId;
	g_st.faceKept++;
	{
		char vg[12]; guid_hex(baby, vg, sizeof(vg));
		if (g_env.log) g_env.log("aggro: victim %s's %s face (id %d) was written over by a stronger emotion (type %d, id %d, priority %d): put back behind it, with the %d ticks it had",
		                         vg, r->faceType == g_env.emoSad ? "Sad" : "Angry", r->faceId, type, over, pri, r->faceLastLife);
		if (g_env.note) g_env.note("aggro_face_kept,%s,type=%d,id=%d,over_type=%d,over_id=%d,over_priority=%d,life=%d", vg, r->faceType, r->faceId, type, over, pri, r->faceLastLife);
	}
	return t;
}

static void face_check(void *baby, Rec *r, unsigned now)
{
	char *t = face_token(baby, r->faceId, r->faceType);
	if (!t) t = face_put_back(baby, r);
	if ((int)(now - r->faceUntil) >= 0) { face_end(baby, r, now, "held"); return; }
	if (!t) { face_end(baby, r, now, "early"); return; }
	r->faceLastLife = AT(t, g_env.offEmoLife, int); r->faceSeenAt = now;
}

static void teach_about(void *pers, void *about, int n)
{
	__declspec(align(8)) unsigned char buf[0x200];
	int i;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		g_env.linkAssign(buf + g_env.offTokLink1, about);
		g_env.linkAssign(buf + g_env.offTokLink2, about);
		for (i = 0; i < n; i++) ((FnReinforce)g_env.fnReinforce)(pers, 0, buf, 0, 0);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
}

static void teach_goal(void *pers, int goal)
{
	__declspec(align(8)) unsigned char buf[0x200];
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = goal;
		((FnReinforce)g_env.fnReinforce)(pers, 0, buf, 0, 0);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
}

static int attitude_of(void *baby, int goal)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *pers; int a = -1;
	if (!g_env.fnAttitude || goal < 0) return -1;
	pers = ((FnThis)vslot(baby, g_env.vsGetPersonality))(baby, 0);
	if (!pers) return -1;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = goal;
		a = ((FnTokArg)g_env.fnAttitude)(pers, 0, buf);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	return a;
}

static void face_now(void *vic, const char *kind)
{
	char *tab, *e; int i, was[2] = { -1, -1 }, is[2] = { -1, -1 }, n = 0;
	((FnThis)vslot(vic, g_env.vsFaceRun))(vic, 0);
	tab = AT(vic, g_env.offLayers, char *);
	if (!tab) return;
	for (i = g_env.layerFirst; i <= g_env.layerLast; i++) {
		int now, want, k = i - g_env.layerFirst;
		e = tab + i * g_env.layerSize; now = AT(e, g_env.offLayerNow, int); want = AT(e, g_env.offLayerWant, int);
		if (k < 2) { was[k] = now; is[k] = want; }
		if (now == want || now == -1 || want == -1) continue;
		((FnI)vslot(vic, g_env.vsLayerReset))(vic, 0, AT(e, g_env.offLayerNo, int));
		AT(e, g_env.offLayerNow, int) = want; n++;
	}
	if (n) { ((FnThis)vslot(vic, g_env.vsLayerRun))(vic, 0); g_st.facesNow++; }
	if (g_env.note) { char vg[12]; guid_hex(vic, vg, sizeof(vg)); g_env.note("aggro_face_now,%s,kind=%s,cut=%d,mouth=0x%X->0x%X,brows=0x%X->0x%X", vg, kind, n, was[0], is[0], was[1], is[1]); }
}

static bool react(void *vic, void *agg, int kind, unsigned now, int prior, int cryStage, int concept)
{
	int liking = -1, nurt = -1, reasons = 0, strength, before = -1, after = -1, delta = 0, cryP = 0, lesson = 0, stepSize = 0, vid = -2, life0 = 0;
	bool dislikes = false, needy = false, sad, cried = false, grudgeNow = false, moved = false, emoOk = false, naughtyOk = false, moodOk = false;
	double moodTaken = 0.0;
	unsigned code = 0, holdMs = 0; char vg[12], ag[12], face[80]; Rec *vr;
	__try {
		if (g_env.likingOf) g_env.likingOf(vic, agg, &liking, &dislikes);
		if (g_env.trait) nurt = g_env.trait(vic, g_env.traitNurture);
		if (g_env.needy) needy = g_env.needy(vic);
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the victim's reads", code); return false; }
	sad = aggro_is_sad(liking, nurt, needy, g_env, &reasons);
	strength = g_env.sadStrength[kind] + (liking > g_env.friendLine ? g_env.friendBonus : 0);
	holdMs = g_env.victimFaceMinMs + (unsigned)(rnd() % ((g_env.victimFaceMaxMs - g_env.victimFaceMinMs) / 1000u + 1u)) * 1000u;
	life0 = (int)(((double)holdMs * g_env.victimFaceLifePerS + 999.0) / 1000.0);
	if (life0 < 1) life0 = 1;
	if (sad && g_env.cry) {
		cryP = aggro_cry_pct(kind, reasons, g_env);
		if ((int)(rnd() % 100u) < cryP) {
			__try { ((FnII)vslot(vic, g_env.vsSetCrying))(vic, 0, cryStage, concept); cried = true; g_st.cries++; }
			__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the victim's cry", code); }
		}
	}
	__try { vid = raise_emotion(vic, sad ? g_env.emoSad : g_env.emoAngry, agg, strength, g_env.victimPriority, life0); emoOk = vid >= 0; }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { g_st.emotionFaults++; fault("the victim's emotion", code); }
	if (vid == -1) g_st.faceRefused++;
	if (emoOk && g_env.vsFaceRun) {
		__try { face_now(vic, KIND[kind]); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the victim's face at once", code); }
	}
	vr = emoOk ? rec_of(vic, true) : NULL;
	if (vr) {
		__try { if (vr->faceUntil && vr->faceId != vid) face_end(vic, vr, now, "replaced"); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { vr->faceUntil = 0; fault("the victim's older face", code); }
		vr->faceId = vid; vr->faceType = sad ? g_env.emoSad : g_env.emoAngry; vr->faceStrength = strength;
		vr->faceBy = agg; memcpy(vr->faceByGuid, (const char *)agg + g_env.offGuid, 16);
		vr->faceKind = kind;
		__try {
			char *t = face_token(vic, vid, vr->faceType);
			if (t) { life0 = AT(t, g_env.offEmoLife, int); vr->faceStrength = AT(t, g_env.offEmoStrength, int); }
		}
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the victim's new face", code); }
		vr->faceLife0 = life0; vr->faceLastLife = life0;
		vr->faceAt = vr->faceSeenAt = now; vr->faceUntil = now + holdMs; if (!vr->faceUntil) vr->faceUntil = 1;
		g_st.faceHolds++;
	}
	if (emoOk && vr) _snprintf(face, sizeof(face), "raised, id %d, held %u ms, lifetime %d", vid, holdMs, life0);
	else if (emoOk) _snprintf(face, sizeof(face), "raised, id %d, NOT held (no record free): it lives its %d ticks", vid, life0);
	else _snprintf(face, sizeof(face), vid == -1 ? "REFUSED by AddEmotion" : "NOT raised");
	face[sizeof(face) - 1] = 0;
	if (sad) g_st.sad++; else g_st.mad++;
	if (g_env.victimMood && g_env.moodHit && g_env.victimMoodPct > 0) {
		__try { moodOk = g_env.moodHit(vic, g_env.victimMoodPct / 100.0, &moodTaken); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the victim's mood", code); }
		if (moodOk) g_st.moodDrops++;
	}
	__try {
		int nlife = (g_env.emoLifeMin + (int)(rnd() % (unsigned)(g_env.emoLifeMax - g_env.emoLifeMin + 1))) * g_env.emoLifeUnit;
		naughtyOk = raise_emotion(agg, g_env.emoNaughty, NULL, g_env.naughtyStrength, g_env.emoPriority, nlife) >= 0; if (naughtyOk) g_st.naughtyTokens++;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { g_st.emotionFaults++; fault("the aggressor's Naughty token", code); }
	if (g_env.grudge && g_env.likingMove && liking >= 0) {
		delta = aggro_liking_delta(kind, prior, !sad, liking, g_env);
		__try { moved = g_env.likingMove(vic, agg, delta, kind == AK_HIT ? "aggro_hit" : kind == AK_TRIP ? "aggro_trip" : "aggro_steal", &before, &after, &grudgeNow); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the liking step", code); }
		if (moved) { g_st.likingMoves++; if (grudgeNow) g_st.grudges++; }
	}
	if (g_env.guiltStep && g_env.likingMove) {
		int gb = -1, ga = -1; bool gd = false;
		__try { (void)g_env.likingMove(agg, vic, g_env.guiltStep, "aggro_guilt", &gb, &ga, &gd); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the aggressor's guilt step", code); }
	}
	if (g_env.victimLesson && g_env.fnReinforce && g_env.fnStrength) {
		__try {
			void *pers = ((FnThis)vslot(vic, g_env.vsGetPersonality))(vic, 0);
			if (pers) {
				int want = g_env.lessonPts[kind] < 0 ? -g_env.lessonPts[kind] : g_env.lessonPts[kind];
				stepSize = ((FnStrength)g_env.fnStrength)(pers, 0, 0, 0);
				if (stepSize < 0) stepSize = -stepSize;
				if (stepSize < 1) stepSize = 1;
				lesson = (want + stepSize) / (2 * stepSize);
				if (lesson < 1) lesson = 1;
				if (lesson > 10) lesson = 10;
				teach_about(pers, agg, lesson);
				g_st.victimLessons++;
				if (kind == AK_TRIP && g_env.tripFlat) g_st.tripSettled++;
				else if (g_env.socialReinforced) g_env.socialReinforced(vic, agg, g_env.emptyCell ? *g_env.emptyCell : NULL, 0, 0, "aggro_victim");
			}
		}
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the victim's lesson", code); }
	}
	guid_hex(vic, vg, sizeof(vg)); guid_hex(agg, ag, sizeof(ag));
	if (g_env.log) g_env.log("aggro: %s landed: victim %s (liking of the aggressor %d, nurturing %d, needy %d) is %s (%d reasons, emotion %s, strength %d, priority %d)%s; "
	                         "her mood %s (%.1f); liking %d -> %d (step %d, %d earlier acts in the window)%s; victim lesson %d call(s) of 2 x %d; aggressor %s Naughty token %s",
	                         KIND[kind], vg, liking, nurt, needy ? 1 : 0, sad ? "SAD" : "MAD", reasons, face, strength, g_env.victimPriority,
	                         sad ? (cried ? ", and cries" : (g_env.cry ? ", no cry this time" : ", crying off")) : "",
	                         moodOk ? "drops" : (g_env.victimMood ? "NOT moved (M7 off or no step)" : "untouched (aggro_victim_mood 0)"), -moodTaken,
	                         before, after, delta, prior, grudgeNow ? ", a grudge now" : "", lesson, stepSize, ag, naughtyOk ? "raised" : "NOT raised");
	if (g_env.note) g_env.note("aggro_react,%s,aggressor=%s,kind=%s,liking=%d,nurturing=%d,needy=%d,mood=%s,reasons=%d,strength=%d,priority=%d,face_id=%d,hold_ms=%u,life0=%d,mood_drop=%.1f,cry_pct=%d,cried=%d,cry_concept=%d,before=%d,after=%d,grudge=%d,lesson_calls=%d,step_size=%d",
	                           vg, ag, KIND[kind], liking, nurt, needy ? 1 : 0, sad ? "sad" : "mad", reasons, strength, g_env.victimPriority, vid, vr ? holdMs : 0u, life0, moodOk ? moodTaken : 0.0, cryP, cried ? 1 : 0, concept, before, after, grudgeNow ? 1 : 0, lesson, stepSize);
	return sad;
}

bool aggro_liking_settled(void *baby, void *other, unsigned positive, const char *source)
{
	Rec *r; char vg[12], ag[12];
	if (!g_env.tripFlat || positive || !baby || !other || !source || strcmp(source, "emotion")) return false;
	r = rec_of(baby, false);
	if (!r || !r->faceUntil || r->faceKind != AK_TRIP || r->faceBy != other || !same_guid(other, r->faceByGuid)) return false;
	g_st.tripSettled++;
	if (g_env.note) { guid_hex(baby, vg, sizeof(vg)); guid_hex(other, ag, sizeof(ag)); g_env.note("aggro_trip_settled,%s,aggressor=%s,why=emotion", vg, ag); }
	return true;
}

static int  over_head(int pri, int headPri);
static int  add_goal(void *baby, int goal, int pri, int which);
static void upset_open(void *vic, void *agg, int kind, bool sad, bool probe, unsigned now)
{
	Rec *vr; int hg = -1, hp = 0, at, pri; unsigned code = 0; char vg[12], ag[12];
	if (!g_env.upsetMs || g_goal[AK_FALL] < 0 || g_plan[AK_FALL] < 0) return;
	vr = rec_of(vic, true);
	if (!vr || vr->fallOpen) return;
	__try {
		if (g_env.headGoal) g_env.headGoal(vic, &hg, &hp);
		pri = over_head(g_env.upsetPriority, hp);
		vr->fallOpen = true; vr->fallDone = false; vr->fallPushed = false; vr->fallBy = agg; memcpy(vr->fallByGuid, (const char *)agg + g_env.offGuid, 16);
		vr->fallQueuedAt = now; vr->fallAt = 0; vr->fallScript = -1; vr->fallProbe = probe; vr->call = CALL_NONE;
		vr->upset = true; vr->upsetSad = sad; vr->upsetKind = kind; vr->tantrumWant = vr->tantrumOn = false;
		at = add_goal(vic, g_goal[AK_FALL], pri, AK_FALL);
		if (at) { vr->fallOpen = false; g_st.upsetRefused++; }
		else g_st.upsets++;
		guid_hex(vic, vg, sizeof(vg)); guid_hex(agg, ag, sizeof(ag));
		if (g_env.note) g_env.note("aggro_upset,%s,by=%s,kind=%s,sad=%d,place=%d,priority=%d,head_goal=%d,head_priority=%d,pose=%d", vg, ag, KIND[kind], sad ? 1 : 0, at, pri, hg, hp, cur_neutral(vic));
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { vr->fallOpen = false; fault("the victim's upset", code); }
}

static int prior_acts(void *agg, void *vic, const Rec *r) { return r->inc >= 0 ? hist_count(agg, vic, g_env.now(), g_env.repeatWindowMs, false) - 1 : 0; }

static void probe_row(const char *what, void *agg, void *vic, const char *fmt, ...)
{
	char line[400], ag[12], vg[12]; va_list ap;
	if (!g_env.note && !g_env.log) return;
	va_start(ap, fmt); _vsnprintf(line, sizeof(line), fmt, ap); va_end(ap); line[sizeof(line) - 1] = 0;
	guid_hex(agg, ag, sizeof(ag)); guid_hex(vic, vg, sizeof(vg));
	if (g_env.note) g_env.note("aggro_probe,%s,what=%s,victim=%s,%s", ag, what, vg, line);
	if (g_env.log) g_env.log("aggro probe: %s (aggressor %s, victim %s): %s", what, ag, vg, line);
	g_st.probeRows++;
}

static void swing_cue(void *self, Rec *r)
{
	int ball, pt[2], rc[4], speed, size, rot, angle, v[2] = { 0, 0 }; bool in, roll; double ret[4], sp0 = 0, an0 = 0, sp1 = 0, an1 = 0;
	void *vic = r->victim; bool probe = r->forced || g_probeLeft > 0;
	int *p;
	g_st.swingCues++;
	ball = ((FnRetI)vslot(self, g_env.vsMapFromUBall))(self, 0, g_env.uball);
	p = ((FnBallPt)vslot(self, g_env.vsGetBallPoint))(self, 0, pt, ball);
	if (p != pt) { pt[0] = p[0]; pt[1] = p[1]; }
	rect_of(vic, rc);
	rc[0] -= g_env.boxX; rc[2] += g_env.boxX; rc[1] -= g_env.boxY; rc[3] += g_env.boxY;
	in = pt[0] >= rc[0] && pt[0] < rc[2] && pt[1] >= rc[1] && pt[1] < rc[3];
	roll = in && (int)(rnd() % 100u) < (r->forced ? g_env.keyHitPct : g_env.hitPct);
	if (probe) probe_row("cue", self, vic, "ball=%d,point=%d/%d,box=%d/%d/%d/%d,in_box=%d,roll=%d", ball, pt[0], pt[1], rc[0], rc[1], rc[2], rc[3], in ? 1 : 0, roll ? 1 : 0);
	if (!roll) { g_st.misses++; return; }
	r->swingHit = true; r->landed = true; g_st.hits++;
	if (g_env.knockback) {
		rot = ((FnRetP)vslot(self, g_env.vsGetRotation))(self, 0, self);
		angle = ((FnNorm)g_env.fnNormalizeAngle)(rot - (int)(rnd() % (unsigned)(g_env.jitter > 0 ? g_env.jitter : 1)));
		size = ((FnRetI)vslot(vic, g_env.vsGetAdj))(vic, 0, g_env.adjSize);
		speed = g_env.speedBase - size / 2;
		((FnProj)g_env.fnProjectPoint)(v, angle, speed);
		if (probe && g_env.offVelSpeed) { sp0 = AT(vic, g_env.offVelSpeed, double); an0 = AT(vic, g_env.offVelAngle, double); }
		((FnVel)vslot(vic, g_env.vsSetVelocity))(vic, 0, ret, v[0], v[1]);
		if (probe && g_env.offVelSpeed) { sp1 = AT(vic, g_env.offVelSpeed, double); an1 = AT(vic, g_env.offVelAngle, double); }
		if (probe) {
			int vr[4]; rect_of(vic, vr);
			probe_row("push", self, vic, "rotation=%d,angle=%d,size=%d,speed=%d,velocity=%d/%d,stored_speed=%.2f->%.2f,stored_angle=%.3f->%.3f,victim_rect=%d/%d/%d/%d",
			          rot, angle, size, speed, v[0], v[1], sp0, sp1, an0, an1, vr[0], vr[1], vr[2], vr[3]);
			{ Rec *vrc = rec_of(vic, true); if (vrc) { vrc->probeAt = g_env.now(); vrc->probeNext = vrc->probeAt + 250u; vrc->probeN = 0; memcpy(vrc->probeRect, vr, sizeof(vr)); } }
		}
	}
	if (r->inc >= 0 && (unsigned)r->inc < MAX_INC) g_inc[r->inc].landed = true;
	if (g_probeLeft > 0 && !r->forced) g_probeLeft--;
	{
		unsigned now = g_env.now(); bool sad = react(vic, self, r->kind, now, prior_acts(self, vic, r), g_env.cryStage, g_env.cryConcept);
		upset_open(vic, self, r->kind, sad, r->forced || g_probeLeft > 0, now);
	}
}

static void swing_exec(void *self, Rec *r, bool enter, bool second)
{
	int f = 0; unsigned char popped;
	if (enter) ((FnI)vslot(self, g_env.vsPushScript))(self, 0, g_env.scriptA);
	if (second) return;
	popped = ((FnPop)vslot(self, g_env.vsPopScript))(self, 0, &f);
	r->pops++;
	if (r->forced && r->pops <= 3) probe_row("pop", self, r->victim, "enter=%d,popped=%u,flags=%d,pops=%u", enter ? 1 : 0, (unsigned)popped, f, r->pops);
	if (popped) return;
	if (!r->swingDone && !r->swingHit && ((FnCued)g_env.fnIsCued)(self, 0, g_env.cue)) {
		const char *why = NULL;
		if (victim_ok(r->victim, r->vguid, &why)) swing_cue(self, r);
		else if (r->forced) probe_row("cue", self, r->victim, "victim_not_there=%s", why ? why : "gone");
	}
	if (f & 1) {
		if (!r->swingDone) {
			r->swingDone = true;
			if (r->forced) probe_row("script_end", self, r->victim, "hit=%d,ms=%u", r->swingHit ? 1 : 0, g_env.now() - r->swingAt);
		}
		((FnI)vslot(self, g_env.vsPushScript))(self, 0, (int)(rnd() % 100u) < 50 ? g_env.scriptB : g_env.scriptA);
		((FnPop)vslot(self, g_env.vsPopScript))(self, 0, &f);
	}
}

static void skid(void *self, Rec *r, bool probe)
{
	int rot, angle, size, speed, v[2] = { 0, 0 }; double ret[4];
	rot = ((FnRetP)vslot(self, g_env.vsGetRotation))(self, 0, self);
	angle = ((FnNorm)g_env.fnNormalizeAngle)(rot);
	size = ((FnRetI)vslot(self, g_env.vsGetAdj))(self, 0, g_env.adjSize);
	speed = g_env.speedBase - size / 2;
	((FnProj)g_env.fnProjectPoint)(v, angle, speed);
	((FnVel)vslot(self, g_env.vsSetVelocity))(self, 0, ret, v[0], v[1]);
	g_st.skids++;
	if (probe) probe_row("skid", r->fallBy, self, "rotation=%d,angle=%d,size=%d,speed=%d,velocity=%d/%d", rot, angle, size, speed, v[0], v[1]);
}

static void tantrum_next(void *self, Rec *r)
{
	if (!r->tantrumOn) { r->tantrumOn = true; r->tantrumAt = g_env.now(); r->tantrumN = 0; g_st.tantrums++; }
	r->tantrumWant = false;
	((FnI)vslot(self, g_env.vsPushScript))(self, 0, rnd() & 1 ? g_env.tantrumB : g_env.tantrumA);
}

static void upset_wail(void *self, Rec *r)
{
	if (r->upsetSad && g_env.upsetVoice) { ((FnII)vslot(self, g_env.vsVocalize))(self, 0, g_env.voiceType, g_env.voiceDrama); g_st.upsetVoices++; }
}

static void upset_begin(void *self, Rec *r)
{
	const char *why = NULL;
	r->fallPushed = true; r->fallNeutral0 = cur_neutral(self);
	r->fallScript = g_env.upsetScript > 0 && r->fallNeutral0 == g_env.poseStand ? g_env.upsetScript : -1;
	if (r->fallScript > 0) { ((FnI)vslot(self, g_env.vsPushScript))(self, 0, r->fallScript); g_st.upsetStaggers++; }
	else if (g_env.tantrumA > 0) tantrum_next(self, r);
	else { r->fallDone = true; r->fallDoneAt = g_env.now(); }
	upset_wail(self, r);
	if (r->fallProbe) probe_row("upset", victim_ok(r->fallBy, r->fallByGuid, &why) ? r->fallBy : NULL, self, "act=%s,sad=%d,script=%d,pose=%d", KIND[r->upsetKind], r->upsetSad ? 1 : 0, r->fallScript, r->fallNeutral0);
}

static void fall_exec(void *self, Rec *r, bool enter, bool second)
{
	int f = 0; unsigned char popped;
	if (enter && !r->fallPushed && r->upset) upset_begin(self, r);
	else if (enter && !r->fallPushed) {
		r->fallScript = g_env.fallHard > 0 ? g_env.fallHard : aggro_fall_script(r->fallStage, rnd(), g_env);
		r->fallNeutral0 = cur_neutral(self);
		((FnI)vslot(self, g_env.vsPushScript))(self, 0, r->fallScript);
		r->fallPushed = true;
		if (r->fallProbe) probe_row("fall", r->fallBy, self, "stage=%d,script=0x%X,hard=%d,skid=%d,neutral_before=%d", r->fallStage, (unsigned)r->fallScript,
		                            g_env.fallHard > 0 ? 1 : 0, g_env.tripSkid ? 1 : 0, r->fallNeutral0);
		if (g_env.tripSkid) skid(self, r, r->fallProbe);
	}
	else if (r->tantrumWant && !second) { tantrum_next(self, r); upset_wail(self, r); return; }
	if (second || r->fallDone || !r->fallPushed) return;
	popped = ((FnPop)vslot(self, g_env.vsPopScript))(self, 0, &f);
	r->pops++;
	if (popped) return;
	if ((f & 1) && r->tantrumOn) {
		unsigned ms = g_env.now() - r->tantrumAt;
		if (++r->tantrumN < g_env.tantrumMin || ms < g_env.upsetMs) { tantrum_next(self, r); return; }
		r->fallDone = true; r->fallDoneAt = g_env.now();
		if (r->fallProbe) probe_row("tantrum_end", NULL, self, "n=%d,ms=%u,neutral_after=%d", r->tantrumN, ms, cur_neutral(self));
		return;
	}
	if (f & 1) {
		int n1 = cur_neutral(self); unsigned ms = g_env.now() - r->fallAt;
		if (r->upset && g_env.tantrumA > 0) {
			if (r->fallProbe) probe_row("upset_end", NULL, self, "script=0x%X,ms=%u,neutral_before=%d,neutral_after=%d", (unsigned)r->fallScript, ms, r->fallNeutral0, n1);
			g_st.fallEnds++; tantrum_next(self, r); return;
		}
		r->fallDone = true; r->fallDoneAt = g_env.now(); g_st.fallEnds++;
		if (r->fallProbe && r->upset) probe_row("upset_end", NULL, self, "script=0x%X,ms=%u,neutral_before=%d,neutral_after=%d", (unsigned)r->fallScript, ms, r->fallNeutral0, n1);
		else if (r->fallProbe) {
			char vg[12]; guid_hex(self, vg, sizeof(vg));
			probe_row("fall_end", r->fallBy, self, "script=0x%X,ms=%u,pops=%u,neutral_before=%d,neutral_after=%d,lie_ms=%u", (unsigned)r->fallScript, ms, r->pops,
			          r->fallNeutral0, n1, g_env.fallLieMs);
			if (g_env.log) g_env.log("aggro: %s's fall (script 0x%X) ended after %u ms: her neutral pose went from %d to %d%s; she lies there %u ms before she gets up",
			                         vg, (unsigned)r->fallScript, ms, r->fallNeutral0, n1, n1 == r->fallNeutral0 ? " (UNCHANGED: the script did not move her pose)" : "", g_env.fallLieMs);
		}
	}
}

static void __fastcall carrier_exec(void *self, void *edx, void *chr, unsigned enter, unsigned second)
{
	Rec *r; unsigned code = 0;
	g_st.carrierCalls++;
	if (!g_live || !chr) return;
	__try {
		r = rec_of(chr, false);
		if (!r || r->role == ROLE_NONE) { g_st.carrierNoRecord++; return; }
		if (r->role == ROLE_SWING) swing_exec(chr, r, (enter & 0xFF) != 0, (second & 0xFF) != 0);
		else if (r->role == ROLE_FALL) fall_exec(chr, r, (enter & 0xFF) != 0, (second & 0xFF) != 0);
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the carrier state", code); }
}

static void close_act(Rec *r, const char *outcome)
{
	char ag[12], vg[12];
	if (!r->open) return;
	if (r->inc >= 0 && (unsigned)r->inc < MAX_INC) { g_inc[r->inc].running = false; }
	if (r->snatching) { r->snatching = false; g_env.snatchEnd(r->baby); }
	guid_hex(r->baby, ag, sizeof(ag)); guid_hex(r->victim, vg, sizeof(vg));
	if (g_env.note) g_env.note("aggro_end,%s,victim=%s,kind=%s,outcome=%s,landed=%d,ms=%u,swings=%d", ag, vg, KIND[r->kind], outcome, r->landed ? 1 : 0, g_env.now() - r->openedAt, r->swingTries);
	if (g_env.log) g_env.log("aggro: %s by %s on %s ended: %s (%s, %u ms)", KIND[r->kind], ag, vg, outcome, r->landed ? "landed" : "did not land", g_env.now() - r->openedAt);
	r->open = false;
}

#define REWALK_MS 500u
static void walk_start(void *self, Rec *r)
{
	((FnThis)vslot(self, g_env.vsResetLoco))(self, 0);
	AT(self, g_env.offLocoMode, int) = g_env.locoMode;
	AT(self, g_env.offLocoNear, int) = r->kind == AK_TRIP ? g_env.tripNearPx : AT(self, g_env.offReach, int) * 2 / 3;
	((FnPtr)vslot(self, g_env.vsLocoToSprite))(self, 0, r->victim);
	g_st.plansStarted++;
}

static void swing_start(void *self, Rec *r)
{
	r->swingTries++;
	r->role = ROLE_SWING; r->swingDone = false; r->swingHit = false; r->swingAt = g_env.now(); r->pops = 0;
	((FnII)vslot(self, g_env.vsResetStack))(self, 0, g_env.resetType, g_env.resetArg);
	((FnI)g_env.fnNewState)(self, 0, g_env.carrierState);
	g_st.swings++; g_st.walksDone++;
}

static void chase_moved(Rec *r, int gap, unsigned now)
{
	int rc[4], x, y, dx, dy;
	if (!g_env.chaseMovePx || r->kind == AK_TRIP || gap < 0) return;
	rect_of(r->victim, rc);
	x = (rc[0] + rc[2]) / 2; y = (rc[1] + rc[3]) / 2;
	dx = x - r->chaseX; dy = y - r->chaseY;
	if (r->chaseMark && dx * dx + dy * dy < g_env.chaseMovePx * g_env.chaseMovePx) return;
	if (r->chaseMark) { r->walkBest = gap; r->walkProgressAt = now; g_st.chaseMoves++; }
	r->chaseMark = true; r->chaseX = x; r->chaseY = y;
}

static bool near_victim(void *self, void *vic)
{
	const int *ra = ((FnRect)vslot(self, g_env.vsGetDrawRect))(self, 0), *rv = ((FnRect)vslot(vic, g_env.vsGetDrawRect))(vic, 0);
	return ra && rv && aggro_rects_meet(ra, rv);
}

static bool walk_given_up(void *self, Rec *r, unsigned now)
{
	int gap = gap_of(self, r->victim); const char *why = NULL; char ag[12], vg[12]; bool isNear = g_env.walkNearHolds && near_victim(self, r->victim);
	chase_moved(r, gap, now);
	if (gap >= 0 && (r->walkBest < 0 || gap <= r->walkBest - g_env.walkProgressPx)) { r->walkBest = gap; r->walkProgressAt = now; }
	else if (isNear) { r->walkProgressAt = now; if (!r->walkNearSeen) { r->walkNearSeen = true; g_st.walkNear++; } }
	if ((r->forced || g_probeLeft > 0) && (int)(now - r->walkProbeNext) >= 0) {
		char touch[64]; touch[0] = 0;
		if (r->kind == AK_TRIP) _snprintf(touch, sizeof(touch) - 1, ",touch=%d,touch_best=%d", r->touch, r->touchBest);
		else _snprintf(touch, sizeof(touch) - 1, ",r=%d,margin=%d,hdg=%d", AT(self, g_env.offLocoNear, int), AT(self, g_env.offLocoMode, int), ((FnRetP)vslot(self, g_env.vsGetRotation))(self, 0, self));
		touch[sizeof(touch) - 1] = 0;
		probe_row("walk", self, r->victim, "ms=%u,gap=%d,best=%d,since_progress_ms=%u,near=%d%s", now - r->openedAt, gap, r->walkBest, now - r->walkProgressAt, isNear ? 1 : 0, touch);
		r->walkProbeNext = now + 1000u;
	}
	if (g_env.walkStallMs && (unsigned)(now - r->walkProgressAt) > g_env.walkStallMs) { why = "stalled"; g_st.walkStalls++; }
	else if ((unsigned)(now - r->openedAt) > g_env.walkGiveUpMs) { why = "too long"; g_st.walkCaps++; }
	if (!why) return false;
	g_st.walkGiveUps++;
	guid_hex(self, ag, sizeof(ag)); guid_hex(r->victim, vg, sizeof(vg));
	if (g_env.log) {
		if (why[0] == 's') g_env.log("aggro: %s by %s on %s: the walk is given up: the gap (%d px now, %d px at best) has not shrunk by %d px in %u ms", KIND[r->kind], ag, vg, gap, r->walkBest, g_env.walkProgressPx, now - r->walkProgressAt);
		else g_env.log("aggro: %s by %s on %s: the walk is given up after %u ms in all (aggro_walk_give_up_s), still closing in (gap %d px)", KIND[r->kind], ag, vg, now - r->openedAt, gap);
	}
	if (g_env.note) g_env.note("aggro_walk_end,%s,victim=%s,kind=%s,why=%s,gap=%d,best=%d,since_progress_ms=%u,ms=%u", ag, vg, KIND[r->kind], why, gap, r->walkBest, now - r->walkProgressAt, now - r->openedAt);
	plan_fail(self);
	return true;
}

static int over_head(int pri, int headPri) { return headPri >= pri ? headPri + 1 : pri; }

static int add_goal(void *baby, int goal, int pri, int which)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *gm = gm_of(baby); int at = -1;
	if (!gm || goal < 0) return -1;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = goal;
		AT(buf, g_env.offTokPriority, int) = pri;
		AT(buf, g_env.offTokMark, int) = g_env.mark;
		((FnPtr)g_env.stockAddGoal)(gm, 0, buf);
		at = find_tok(baby, which);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	return at;
}

static bool plan_tail(void *self, char *ptok, int step)
{
	if ((step & 3) == 2) {
		void *gm = gm_of(self);
		AT(ptok, g_env.offPlanState, int) = 5;
		if (gm) ((FnPtr)vslot(gm, g_env.gmSlotUpdatePlan))(gm, 0, ptok);
		return true;
	}
	if ((step & 3) == 3) { plan_fail(self); return true; }
	return false;
}

static void hit_near(void *self, Rec *r, unsigned now)
{
	int own = AT(self, g_env.offReach, int) * 2 / 3, gap, margin; unsigned t;
	if (!g_env.hitArrivePx) return;
	gap = gap_of(self, r->victim);
	if (gap < 0 || gap > own) { r->beside = false; AT(self, g_env.offLocoNear, int) = own; AT(self, g_env.offLocoMode, int) = g_env.locoMode; return; }
	if (!r->beside) { r->beside = true; r->nearAt = now; }
	t = now - r->nearAt;
	if (gap > g_env.hitClosePx && t < g_env.hitNearMs) return;
	margin = t < g_env.hitNearMs ? g_env.locoMode : t < 2 * g_env.hitNearMs ? 0x40 : 0x80;
	if (margin == 0x80 && AT(self, g_env.offLocoMode, int) != 0x80) g_st.hitWide++;
	AT(self, g_env.offLocoNear, int) = g_env.hitArrivePx; AT(self, g_env.offLocoMode, int) = margin;
	if (!r->anySide) { r->anySide = true; g_st.hitNear++; }
}

static void hit_walk(void *self, Rec *r, char *ptok, unsigned now, const char *why, bool failed)
{
	char ag[12], vg[12]; int gap = gap_of(self, r->victim);
	guid_hex(self, ag, sizeof(ag)); guid_hex(r->victim, vg, sizeof(vg));
	g_st.chases++;
	if (g_env.log) g_env.log("aggro: hit by %s on %s: %s; after her again (gap %d px, %d of %d swings)", ag, vg, why, gap, r->swingTries, g_env.hitTries);
	if (g_env.note) g_env.note("aggro_chase,%s,victim=%s,why=%s,gap=%d,swings=%d,ms=%u", ag, vg, why, gap, r->swingTries, now - r->openedAt);
	if (!failed) r->walkBest = -1;
	r->role = ROLE_NONE; r->beside = false; r->handWait = false; r->walkAt = now;
	AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = 1;
	walk_start(self, r);
}

static void hit_over(void *self, Rec *r, char *ptok, unsigned now)
{
	if (r->swingHit || r->swingTries >= g_env.hitTries || (unsigned)(now - r->openedAt) > g_env.walkGiveUpMs) { plan_success(self); return; }
	hit_walk(self, r, ptok, now, "missed", false);
}

static void hit_plan(void *self, Rec *r, char *ptok)
{
	int step, before4; const char *why = NULL; unsigned now = g_env.now(); bool hand = g_env.inHand && victim_there(r->victim, r->vguid) && g_env.inHand(r->victim);
	if (!hand && !victim_ok(r->victim, r->vguid, &why)) {
		if (g_env.log) g_env.log("aggro: hit ended before the swing: the victim is %s", why ? why : "gone");
		plan_fail(self); return;
	}
	if (AT(ptok, g_env.offPlanState, int) == 0) AT(ptok, g_env.offPlanState, int) = 1;
	step = AT(ptok, g_env.offPlanStep, int);
	before4 = AT(ptok, 4, int);
	if (hand) { r->walkProgressAt = now; r->beside = false; if (!r->handWait) { r->handWait = true; g_st.chaseCarried++; } }
	switch (step) {
	case 0: r->walkAt = now; walk_start(self, r); break;
	case 1: if (!hand) { hit_near(self, r, now); r->handWait = false; } break;
	case 2: case 3:
		if (!hand && step == 2 && (!r->handWait || gap_of(self, r->victim) <= AT(self, g_env.offReach, int) * 2 / 3)) break;
		if (!hand && step == 3 && g_env.hitTries < 2) break;
		AT(ptok, g_env.offPlanState, int) = 1;
		if (walk_given_up(self, r, now) || hand || (unsigned)(now - r->walkAt) < REWALK_MS) return;
		hit_walk(self, r, ptok, now, step == 3 ? "walk_failed" : "put_down_elsewhere", step == 3);
		return;
	case 4:
		if (hand) { hit_walk(self, r, ptok, now, "lifted", false); return; }
		swing_start(self, r); break;
	case 5:
		if (r->swingDone) { hit_over(self, r, ptok, now); return; }
		if ((unsigned)(now - r->swingAt) > g_env.swingGiveUpMs) { g_st.swingTimeouts++; hit_over(self, r, ptok, now); return; }
		break;
	default:
		if (step >= 6) { hit_over(self, r, ptok, now); return; }
		break;
	}
	if (AT(ptok, 4, int) != before4) return;
	if ((step & 3) == 1 && step < 4 && walk_given_up(self, r, now)) return;
	(void)plan_tail(self, ptok, step);
}

static int trip_try(void *self, Rec *r, bool arrived)
{
	int ra[4], rv[4], feet, vstage = -1, at = -1, hg = -1, hp = 0, pri, touch; bool meet, called; void *vic = r->victim; Rec *vr; unsigned now = g_env.now(); char ag[12], vg[12];
	rect_of(self, ra); rect_of(vic, rv);
	r->touch = touch = limb_gap_of(self, vic);
	if (touch >= 0 && (r->touchBest < 0 || touch < r->touchBest)) r->touchBest = touch;
	meet = touch >= 0 && touch <= g_env.tripTouchPx;
	feet = meet && g_env.onFeet ? g_env.onFeet(vic) : 0;
	if (meet && g_env.stage) vstage = g_env.stage(vic);
	if (!meet || feet != 1) {
		if (arrived && (r->forced || g_probeLeft > 0))
			probe_row("trip_arrived", self, vic, "meet=%d,touch=%d,on_feet=%d,stage=%d,aggressor_rect=%d/%d/%d/%d,victim_rect=%d/%d/%d/%d", meet ? 1 : 0, touch, feet, vstage, ra[0], ra[1], ra[2], ra[3], rv[0], rv[1], rv[2], rv[3]);
		if (meet && arrived) g_st.tripNotOnFeet++;
		return 0;
	}
	vr = rec_of(vic, true);
	if (!vr) return 0;
	called = vr->fallOpen && vr->call == CALL_WALK && vr->fallBy == self;
	if (vr->fallOpen && !called) return 0;
	if (called && (at = find_tok(vic, AK_FALL)) < 0) return 0;
	if (g_env.headGoal) g_env.headGoal(vic, &hg, &hp);
	pri = over_head(g_env.fallPriority, hp);
	vr->upset = false; vr->tantrumWant = vr->tantrumOn = false; memcpy(vr->fallByGuid, (const char *)self + g_env.offGuid, 16);
	vr->fallOpen = true; vr->fallDone = false; vr->fallPushed = false; vr->fallBy = self; vr->fallQueuedAt = now; vr->fallAt = 0; vr->fallStage = vstage; vr->fallScript = -1;
	vr->fallProbe = r->forced || g_probeLeft > 0;
	if (called) vr->call = at ? CALL_NONE : CALL_FALL;
	else at = add_goal(vic, g_goal[AK_FALL], pri, AK_FALL);
	guid_hex(self, ag, sizeof(ag)); guid_hex(vic, vg, sizeof(vg));
	if (at < 0) {
		vr->fallOpen = false; g_st.fallRefused++;
		if (g_env.log) g_env.log("aggro: trip by %s on %s: she was at her legs with her on her feet, but the game would not queue her fall goal (priority %d); no trip", ag, vg, pri);
		return 0;
	}
	if (at > 0) {
		vr->fallOpen = false; g_st.fallLate++;
		if (g_env.log) g_env.log("aggro: trip by %s on %s: her fall goal went in at place %d, behind another goal: it would play late, so there is no trip (the fall plan fails at its first step)", ag, vg, at);
		if (g_env.note) g_env.note("aggro_trip_late,%s,victim=%s,fall_place=%d", ag, vg, at);
		return -1;
	}
	g_st.fallsQueued++; g_st.trips++;
	if (r->called) g_st.callsLanded++;
	r->landed = true;
	if (r->inc >= 0 && (unsigned)r->inc < MAX_INC) g_inc[r->inc].landed = true;
	if (vr->fallProbe) probe_row("trip", self, vic, "arrived=%d,stage=%d,fall_place=%d,start_gap=%d,walk_ms=%u,touch=%d,aggressor_rect=%d/%d/%d/%d,victim_rect=%d/%d/%d/%d", arrived ? 1 : 0, vstage, at,
	                             r->tripStartGap, now - r->openedAt, touch, ra[0], ra[1], ra[2], ra[3], rv[0], rv[1], rv[2], rv[3]);
	if (g_probeLeft > 0 && !r->forced) g_probeLeft--;
	vr->upsetSad = react(vic, self, AK_TRIP, now, prior_acts(self, vic, r), g_env.cryStage, g_env.cryConcept);
	return 1;
}

static void trip_plan(void *self, Rec *r, char *ptok)
{
	int step, before4, t; bool calling = false, up; const char *why = NULL; unsigned now = g_env.now();
	if (!victim_ok(r->victim, r->vguid, &why)) {
		if (g_env.log) g_env.log("aggro: trip ended before it landed: the victim is %s", why ? why : "gone");
		plan_fail(self); return;
	}
	if (AT(ptok, g_env.offPlanState, int) == 0) AT(ptok, g_env.offPlanState, int) = 1;
	step = AT(ptok, g_env.offPlanStep, int);
	before4 = AT(ptok, 4, int);
	if (step == 0) {
		if (r->tripStartGap < 0) r->tripStartGap = edge_gap_of(self, r->victim);
		if (!r->called && r->tripStartGap < g_env.tripMinGapPx) {
			char ag[12], vg[12]; g_st.tripStartTouch++;
			guid_hex(self, ag, sizeof(ag)); guid_hex(r->victim, vg, sizeof(vg));
			if (g_env.log) g_env.log("aggro: trip by %s on %s: they are %d px apart as her walk would begin (aggro_trip_min_gap_px %d): no walk up to her, so no trip", ag, vg, r->tripStartGap, g_env.tripMinGapPx);
			plan_fail(self); return;
		}
		r->walkAt = now; walk_start(self, r); return;
	}
	if (step == 1 || step == 2) {
		if (r->called) {
			Rec *vr = rec_of(r->victim, false);
			calling = vr && vr->fallOpen && vr->call == CALL_WALK && vr->fallBy == self;
			if (!calling) { plan_fail(self); return; }
			r->walkProgressAt = now;
		}
		up = g_env.onFeet(r->victim) == 1;
		t = trip_try(self, r, step == 2 && !calling && !up);
		if (t > 0) { plan_success(self); return; }
		if (t < 0) { plan_fail(self); return; }
		if (step == 2 && (calling || up)) {
			AT(ptok, g_env.offPlanState, int) = 1;
			if (walk_given_up(self, r, now)) return;
			if ((up || !near_victim(self, r->victim)) && (unsigned)(now - r->walkAt) >= REWALK_MS) {
				AT(ptok, g_env.offPlanStep, int) = 1; r->walkAt = now; walk_start(self, r);
			}
			return;
		}
		if (step == 2) {
			char ag[12], vg[12]; g_st.tripMisses++;
			guid_hex(self, ag, sizeof(ag)); guid_hex(r->victim, vg, sizeof(vg));
			if (g_env.log) g_env.log("aggro: trip by %s on %s missed: she arrived and the victim is not on her feet", ag, vg);
			plan_fail(self); return;
		}
		if (AT(ptok, 4, int) != before4) return;
		(void)walk_given_up(self, r, now);
		return;
	}
	if (step >= 4) { plan_success(self); return; }
	(void)plan_tail(self, ptok, step);
}

static void fall_begin(void *self, Rec *r, unsigned now)
{
	r->role = ROLE_FALL; r->fallPushed = false; r->fallAt = now; r->pops = 0;
	((FnII)vslot(self, g_env.vsResetStack))(self, 0, g_env.resetType, g_env.resetArg);
	((FnI)g_env.fnNewState)(self, 0, g_env.carrierState);
	g_st.falls++;
}

static void call_plan(void *self, Rec *r, char *ptok, int step, unsigned now)
{
	const char *why = NULL; unsigned i; bool open = false; int best = -1;
	if (r->call == CALL_FALL) {
		r->call = CALL_NONE; fall_begin(self, r, now);
		AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = 1;
		return;
	}
	for (i = 0; i < MAX_REC; i++) if (g_rec[i].used && g_rec[i].baby == r->fallBy && g_rec[i].open && g_rec[i].called && g_rec[i].victim == self) { open = true; best = g_rec[i].touchBest; }
	if (!open) why = "the tripper's act is over";
	else if ((unsigned)(now - r->fallQueuedAt) > g_env.callMaxMs) why = "nobody tripped her in aggro_trip_call_s";
	else if ((step & 3) == 3) why = "her walk failed";
	if (why) {
		char vg[12]; guid_hex(self, vg, sizeof(vg)); g_st.callsEnded++;
		if (g_env.log) g_env.log("aggro: %s's call ends after %u ms without a trip: %s (her pose is %d: %son her feet; the tripper came within %d px of her legs, -1 unknown)", vg, now - r->fallQueuedAt, why, cur_neutral(self), g_env.onFeet(self) == 1 ? "" : "not ", best);
		if (g_env.note) g_env.note("aggro_call_end,%s,why=%s,ms=%u,step=%d,pose=%d,touch_best=%d", vg, why, now - r->fallQueuedAt, step, cur_neutral(self), best);
		plan_fail(self); return;
	}
	if (step == 0) {
		((FnThis)vslot(self, g_env.vsResetLoco))(self, 0);
		((FnII)vslot(self, g_env.vsLocoToPoint))(self, 0, r->callX, r->callY);
	} else AT(ptok, g_env.offPlanState, int) = 1;
}

static bool fall_then_upset(Rec *r)
{
	if (r->upset || r->tantrumOn || !g_env.tripUpset) return false;
	r->fallDone = false; r->tantrumWant = true; g_st.tantrumTrips++;
	return true;
}

#define UPSET_LATE_MS 3000u
static void fall_plan(void *self, Rec *r, char *ptok)
{
	int step; unsigned now = g_env.now();
	if (!r->fallOpen) { g_st.ownerless++; plan_fail(self); return; }
	if (AT(ptok, g_env.offPlanState, int) == 0) AT(ptok, g_env.offPlanState, int) = 1;
	step = AT(ptok, g_env.offPlanStep, int);
	if (r->call != CALL_NONE) { call_plan(self, r, ptok, step, now); return; }
	if (step == 0) {
		if (r->fallDone || r->tantrumWant || r->tantrumOn) { plan_success(self); return; }
		if (r->upset && (r->fallPushed || (unsigned)(now - r->fallQueuedAt) > UPSET_LATE_MS)) {
			if (!r->fallPushed) g_st.upsetLate++;
			plan_success(self); return;
		}
		fall_begin(self, r, now);
		return;
	}
	if (step == 1) {
		const char *why = NULL;
		if ((r->upset || r->tantrumOn) && victim_ok(r->fallBy, r->fallByGuid, &why)) ((FnPI)vslot(self, g_env.vsLookAt))(self, 0, r->fallBy, 0);
		if (r->fallDone) {
			if (!r->tantrumOn && (unsigned)(now - r->fallDoneAt) < (r->upset ? g_env.upsetMs : g_env.fallLieMs)) return;
			if (g_env.fallLieMs && !r->upset && !r->tantrumOn) g_st.fallLies++;
			if (fall_then_upset(r)) return;
			plan_success(self); return;
		}
		if (!r->tantrumWant && (unsigned)(now - (r->tantrumOn ? r->tantrumAt : r->fallAt)) > g_env.fallGiveUpMs) { g_st.fallTimeouts++; plan_success(self); return; }
		return;
	}
	if (step >= 4) { plan_success(self); return; }
	(void)plan_tail(self, ptok, step);
}

#define STEAL_PICK_MS 20000u
#define STEAL_PICKS   2
static void steal_near(void *self, Rec *r)
{
	int own = AT(self, g_env.offReach, int) * 2 / 3, gap;
	if (!g_env.stealArrivePx) return;
	gap = gap_of(self, r->victim);
	if (gap < 0 || gap > own) { AT(self, g_env.offLocoNear, int) = own; return; }
	AT(self, g_env.offLocoNear, int) = g_env.stealArrivePx;
	if (!r->anySide) { r->anySide = true; g_st.stealNear++; }
}

static void steal_again(Rec *r)
{
	if (!r->forced || g_force >= 0 || g_forceAgain <= 0) return;
	g_forceAgain--; g_force = AK_STEAL; g_keyLines = 0;
	if (g_env.log) g_env.log("aggro: the steal key waits for the next toy in a baby's hands (%d more after that)", g_forceAgain);
}

static void steal_landed(void *self, Rec *r, unsigned now, int concept, const char *how)
{
	void *gm = gm_of(r->victim); bool sad;
	r->taken = true; r->landed = true; r->takenAt = now; g_st.steals++;
	if (r->inc >= 0 && (unsigned)r->inc < MAX_INC) g_inc[r->inc].landed = true;
	if (g_env.endPlay && gm) { ((FnPI)vslot(gm, g_env.gmSlotDeleteWith))(gm, 0, r->toy, 0); g_st.endPlays++; }
	if (r->forced || g_probeLeft > 0) probe_row("steal", self, r->victim, "how=%s,concept=%d,detach=%d/0x%X,gap=%d,reaches=%d", how, concept, g_env.detachWhich, (unsigned)g_env.detachHow, gap_of(self, r->victim), r->snatchTries);
	sad = react(r->victim, self, AK_STEAL, now, prior_acts(self, r->victim, r), g_env.stealCryStage, concept);
	upset_open(r->victim, self, AK_STEAL, sad, r->forced || g_probeLeft > 0, now);
	if (g_probeLeft > 0 && !r->forced) g_probeLeft--;
}

static void steal_first(char *ptok)
{
	char *tok = ptok - g_env.offTokPlan;
	if (AT(tok, g_env.offTokPriority, int) < 100) AT(tok, g_env.offTokPriority, int) = 100;
}

enum { SN_WAIT, SN_GRAB };
#define SNATCH_TRIES 2
static int steal_snatch(void *self, Rec *r, char *ptok, int step, unsigned now, const char *ag, const char *vg)
{
	bool back = false, reaching = step == g_env.grabStep || step == g_env.grabStep + 1; const char *why = NULL; int got = g_env.snatchPoll(self, &back), gap;
	if (got == 1 && !r->taken) { g_st.snatched++; steal_landed(self, r, now, ((FnRet)vslot(r->toy, g_env.vsConcept))(r->toy, 0), "snatched"); }
	if (r->taken) {
		if (got == 1 && reaching && !back) return SN_WAIT;
		r->snatching = false; g_env.snatchEnd(self);
		if (got == 1) { r->stolen = r->toy; r->stolenAt = now; g_st.stealKept++; } else g_st.stealDropped++;
		if (g_env.log) g_env.log("aggro: steal by %s from %s: she took it out of her hand and she %s it", ag, vg, got == 1 ? "has" : "has LOST");
		if (got == 1) plan_success(self); else plan_fail(self);
		return SN_WAIT;
	}
	if (got == 0 && reaching) return SN_WAIT;
	r->snatching = false; g_env.snatchEnd(self);
	if (!victim_ok(r->victim, r->vguid, &why) || g_env.stealable(r->victim) != r->toy) {
		g_st.stealGone++;
		if (g_env.log) g_env.log("aggro: steal by %s from %s ended while she reached for it: %s", ag, vg, why ? why : "she no longer holds that toy");
		steal_again(r); plan_fail(self); return SN_WAIT;
	}
	gap = gap_of(self, r->victim);
	if (step < g_env.grabStep || (gap > g_env.snatchAgainPx && r->snatchTries < SNATCH_TRIES)) {
		g_st.snatchAgain++;
		if (g_env.log) g_env.log("aggro: steal by %s from %s: the reach did not get it (%d px apart): she goes up to her once more", ag, vg, gap);
		AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = 0; r->walkBest = -1; walk_start(self, r);
		return SN_WAIT;
	}
	r->noSnatch = true; g_st.snatchNone++;
	if (g_env.log) g_env.log("aggro: steal by %s from %s: the reach did not get it (%d px apart): she makes her let go of it instead", ag, vg, gap);
	return SN_GRAB;
}

static bool steal_plan(void *self, Rec *r, char *ptok)
{
	int step, before4; const char *why = NULL; unsigned now = g_env.now(); char ag[12], vg[12];
	step = AT(ptok, g_env.offPlanStep, int);
	guid_hex(self, ag, sizeof(ag)); guid_hex(r->victim, vg, sizeof(vg));
	if (r->snatching) {
		if (steal_snatch(self, r, ptok, step, now, ag, vg) == SN_WAIT) return false;
		step = g_env.grabStep; AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = step;
	}
	if (step >= g_env.rewardStep) {
		void *held = g_env.heldThing ? g_env.heldThing(self) : NULL;
		if (r->taken && held && held == r->toy) { r->stolen = r->toy; r->stolenAt = now; g_st.stealKept++; }
		else g_st.stealDropped++;
		if (g_env.log) g_env.log("aggro: steal by %s from %s: the grab is over and she %s the toy (the stock plan's reward step is not run)", ag, vg, r->stolen ? "holds" : "does NOT hold");
		plan_success(self); return false;
	}
	if (r->taken) {
		if ((unsigned)(now - r->takenAt) > STEAL_PICK_MS) {
			if (g_env.log) g_env.log("aggro: steal by %s: the toy is not in her hands %u s after the take (step %d); it stays where it is", ag, STEAL_PICK_MS / 1000u, step);
			plan_fail(self); return false;
		}
		if ((step & 3) == 3 && r->picks < STEAL_PICKS) { r->picks++; g_st.stealRetries++; AT(ptok, g_env.offPlanState, int) = 1; AT(ptok, g_env.offPlanStep, int) = 0; }
		return true;
	}
	if (step > g_env.grabStep) return true;
	if (step == g_env.grabStep) {
		if (!victim_ok(r->victim, r->vguid, &why)) {
			if (g_env.log) g_env.log("aggro: steal by %s ended at the grab: the victim is %s", ag, why ? why : "gone");
			plan_fail(self); return false;
		}
		if (!g_env.stealable || g_env.stealable(r->victim) != r->toy) {
			g_st.stealGone++;
			if (g_env.log) g_env.log("aggro: steal by %s from %s ended at the grab: she no longer holds that toy", ag, vg);
			steal_again(r); plan_fail(self); return false;
		}
		if (g_env.snatchStart && !r->noSnatch) {
			steal_first(ptok);
			if (g_env.snatchStart(self, r->victim, r->toy, &why)) {
				r->snatching = true; r->snatchTries++; g_st.snatches++;
				if (AT(ptok, g_env.offPlanState, int) == 0) AT(ptok, g_env.offPlanState, int) = 1;
				if (g_env.log) g_env.log("aggro: steal by %s from %s: she reaches for the toy in her hand", ag, vg);
				return false;
			}
			r->noSnatch = true; g_st.snatchNone++;
			if (g_env.log) g_env.log("aggro: steal by %s from %s: she cannot reach for it (%s): she makes her let go of it instead", ag, vg, why ? why : "no reason given");
		}
		{
			void *toy = r->toy; int concept = ((FnRet)vslot(toy, g_env.vsConcept))(toy, 0);
			((FnII)vslot(r->victim, g_env.vsDetach))(r->victim, 0, g_env.detachWhich, g_env.detachHow);
			if (!g_env.linkAssign(ptok + g_env.offTokLink1, toy)) { if (g_env.log) g_env.log("aggro: steal by %s: the toy could not go into the plan's link; the plan fails (the toy is on the floor)", ag); plan_fail(self); return false; }
			{
				steal_first(ptok);
				(void)g_env.linkAssign(ptok - g_env.offTokPlan + g_env.offTokLink1, toy);
				AT(ptok, g_env.offPlanStep, int) = 0;
			}
			steal_landed(self, r, now, concept, "let_go");
		}
		g_st.stealGrabs++;
		return true;
	}
	if (!victim_ok(r->victim, r->vguid, &why)) {
		if (g_env.log) g_env.log("aggro: steal by %s ended before the grab: the victim is %s", ag, why ? why : "gone");
		plan_fail(self); return false;
	}
	if (!g_env.stealable || g_env.stealable(r->victim) != r->toy) {
		g_st.stealGone++;
		if (g_env.log) g_env.log("aggro: steal by %s from %s ended on the way: she no longer holds that toy", ag, vg);
		steal_again(r); plan_fail(self); return false;
	}
	if (AT(ptok, g_env.offPlanState, int) == 0) AT(ptok, g_env.offPlanState, int) = 1;
	before4 = AT(ptok, 4, int);
	if (step == 0) { walk_start(self, r); return false; }
	if (AT(ptok, 4, int) != before4) return false;
	if ((step & 3) == 1) steal_near(self, r);
	if ((step & 3) == 1 && walk_given_up(self, r, now)) return false;
	(void)plan_tail(self, ptok, step);
	return false;
}

static bool plan_inner(void *self, char *ptok)
{
	Rec *r = rec_of(self, false); int kind = -1; char *tok = token_of_plan(self, ptok, &kind);
	if (!tok || !r) { g_st.ownerless++; plan_fail(self); return false; }
	if (kind == AK_FALL) { fall_plan(self, r, ptok); return false; }
	if (!r->open || r->kind != kind) { g_st.ownerless++; plan_fail(self); return false; }
	if (kind == AK_HIT) { hit_plan(self, r, ptok); return false; }
	if (kind == AK_TRIP) { trip_plan(self, r, ptok); return false; }
	return steal_plan(self, r, ptok);
}

static void __fastcall plan_exec(void *self, void *edx, void *chr, void *ptok)
{
	unsigned code = 0; bool stock = false;
	if (!chr || !ptok) return;
	if (!g_live) { __try { plan_fail(chr); } __except (EXCEPTION_EXECUTE_HANDLER) { } return; }
	__try { stock = plan_inner(chr, (char *)ptok); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { stock = false; fault("a naughtiness plan", code); __try { plan_fail(chr); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
	if (stock) ((FnPlanExec)g_env.pickUpExecute)(self, edx, chr, ptok);
}

static void __fastcall goal_exec(void *self, void *edx, void *chr, void *tok)
{
	unsigned code = 0;
	if (!tok) return;
	__try {
		int st = AT(tok, g_env.offTokStatus, int), kind = kind_of_goal(AT(tok, g_env.offTokGoal, int));
		if (st == 0) { if (kind >= 0) AT(tok, g_env.offTokPlanId, int) = g_plan[kind]; }
		else if (st == 3 || st == 4) {
			Rec *r = chr ? rec_of(chr, false) : NULL;
			if (r && AT(tok, g_env.offTokMark, int) == g_env.mark) {
				if (kind == AK_FALL) {
					if (r->fallOpen && g_env.note) { char vg[12]; guid_hex(chr, vg, sizeof(vg)); g_env.note("%s,%s,outcome=%s,script_ended=%d,ms=%u", r->upset ? "aggro_upset_end" : "aggro_fall_end", vg, st == 3 ? "done" : "failed", r->fallDone ? 1 : 0, r->fallAt ? g_env.now() - r->fallAt : 0u); }
					r->fallOpen = false; r->call = CALL_NONE;
				} else if (r->open) {
					bool keeps = kind == AK_STEAL && st == 3 && r->taken && r->stolen && g_env.playWith && g_env.heldThing(chr) == r->stolen;
					close_act(r, st == 3 ? "done" : "failed");
					if (keeps && g_env.playWith(chr, r->stolen)) g_st.stealPlays++;
				}
			}
			AT(tok, g_env.offTokStatus, int) = g_env.statusDelete;
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a naughtiness goal's status test", code); }
}

void *aggro_goal_exec(void) { return (void *)goal_exec; }
void *aggro_plan_exec(void) { return (void *)plan_exec; }

static bool start(void *baby, Rec *r, void *vic, int kind, bool forced, int headPri, unsigned now, void *toy, bool called)
{
	void *gm = gm_of(baby); int pri, at = -1; char ag[12], vg[12], vd[96];
	if (!gm) return false;
	pri = over_head(forced ? g_env.forcePriority : g_env.priority, headPri);
	r->open = true; r->forced = forced; r->kind = kind; r->victim = vic; r->openedAt = now; r->role = ROLE_NONE; r->swingDone = r->swingHit = false;
	r->walkBest = -1; r->walkProgressAt = r->walkProbeNext = now; r->walkNearSeen = false;
	r->chaseMark = r->handWait = false; r->swingTries = 0; r->beside = false;
	r->landed = false; r->toy = toy; r->taken = r->anySide = r->snatching = r->noSnatch = false; r->takenAt = 0; r->picks = 0; r->snatchTries = 0; r->tripStartGap = -1; r->touch = r->touchBest = -1; r->called = called;
	memcpy(r->vguid, (const char *)vic + g_env.offGuid, 16);
	r->inc = inc_open(baby, vic, kind, now);
	hist_add(baby, vic, now);
	r->lastAct = now;
	at = add_goal(baby, g_goal[kind], pri, kind);
	g_st.started[kind]++;
	guid_hex(baby, ag, sizeof(ag)); guid_hex(vic, vg, sizeof(vg)); desc(vic, vd, sizeof(vd));
	if (at < 0 && r->open) {
		g_st.addRefused++;
		r->open = false; if (r->inc >= 0) g_inc[r->inc].used = false;
		if (g_env.log) g_env.log("aggro: %s by %s on %s REFUSED by the game (no goal of ours in her queue after the add; priority %d)", KIND[kind], ag, vg, pri);
		return false;
	}
	g_st.added++;
	if (forced) g_st.forced++;
	if (g_env.log) g_env.log("aggro: %s by %s on %s [%s] queued at place %d, priority %d%s", KIND[kind], ag, vg, vd, at, pri, forced ? " (forced: a test key)" : "");
	if (g_env.note) g_env.note("aggro_start,%s,victim=%s,kind=%s,place=%d,priority=%d,forced=%d", ag, vg, KIND[kind], at, pri, forced ? 1 : 0);
	return true;
}

static void probe_sample(void *baby, Rec *r, unsigned now)
{
	int rc[4];
	if (!r->probeAt || now < r->probeNext) return;
	rect_of(baby, rc);
	probe_row("victim_after", NULL, baby, "ms=%u,rect=%d/%d/%d/%d,moved=%d/%d,stored_speed=%.2f", now - r->probeAt, rc[0], rc[1], rc[2], rc[3],
	          (rc[0] + rc[2]) / 2 - (r->probeRect[0] + r->probeRect[2]) / 2, (rc[1] + rc[3]) / 2 - (r->probeRect[1] + r->probeRect[3]) / 2,
	          g_env.offVelSpeed ? AT(baby, g_env.offVelSpeed, double) : 0.0);
	r->probeN++;
	r->probeNext = now + (r->probeN < 2 ? 250u : 500u);
	if (r->probeN >= 5) r->probeAt = 0;
}

static bool kind_live(int k)
{
	if (k < 0 || k >= AK_KINDS || !g_env.on[k] || g_goal[k] < 0 || g_plan[k] < 0) return false;
	return k != AK_TRIP || (g_goal[AK_FALL] >= 0 && g_plan[AK_FALL] >= 0);
}

static bool can_call(void *tripper, void *o, int *x, int *y)
{
	int ra[4], rv[4], area[4]; Rec *vr = rec_of(o, false);
	if (!g_env.callMaxMs || !g_env.walks || g_env.walks(o) != 1 || g_env.stage(o) < g_env.tripMinStage) return false;
	if ((vr && vr->fallOpen) || AT(o, g_env.offCryStage, int) != -1) return false;
	if (!g_env.playArea || !g_env.playArea(area)) return false;
	rect_of(tripper, ra); rect_of(o, rv);
	return aggro_call_point(ra, rv, area, AT(o, g_env.offReach, int), x, y);
}

static bool call_open(void *tripper, void *vic, int x, int y, unsigned now)
{
	Rec *vr = rec_of(vic, true);
	if (!vr) return false;
	vr->upset = false; vr->tantrumWant = vr->tantrumOn = false;
	vr->fallOpen = true; vr->fallDone = false; vr->fallPushed = false; vr->fallProbe = true; vr->fallBy = tripper; vr->fallQueuedAt = now; vr->fallAt = 0; vr->fallScript = -1;
	vr->call = CALL_WALK; vr->callX = x; vr->callY = y;
	return true;
}

static void call_close(void *vic) { Rec *vr = rec_of(vic, false); if (vr) { vr->fallOpen = false; vr->call = CALL_NONE; } }

static void call_go(void *tripper, void *vic, int x, int y)
{
	int hg = -1, hp = 0, at, pri; char ag[12], vg[12];
	if (g_env.headGoal) g_env.headGoal(vic, &hg, &hp);
	pri = over_head(g_env.callPriority, hp);
	g_st.calls++;
	at = add_goal(vic, g_goal[AK_FALL], pri, AK_FALL);
	guid_hex(tripper, ag, sizeof(ag)); guid_hex(vic, vg, sizeof(vg));
	if (g_env.log) g_env.log("aggro: the trip key calls %s: she gets up and walks to (%d, %d), %s is to trip her on the way (her goal went in at place %d, priority %d, over goal %d at %d; pose %d, %d px apart)",
	                         vg, x, y, ag, at, pri, hg, hp, cur_neutral(vic), edge_gap_of(tripper, vic));
	if (g_env.note) g_env.note("aggro_call,%s,by=%s,x=%d,y=%d,place=%d,priority=%d,head_goal=%d,head_priority=%d,pose=%d,gap=%d", vg, ag, x, y, at, pri, hg, hp, cur_neutral(vic), edge_gap_of(tripper, vic));
	if (at) { g_st.callsEnded++; call_close(vic); }
}

#define KEY_LINES 24u
enum { KW_FALLING = 1, KW_NOT_FREE, KW_HANDS, KW_STAGE, KW_CRYING, KW_OURS, KW_NOBODY };
static void key_wait(void *baby, Rec *r, int forced, int code, const char *why, int hg, int hp)
{
	char ag[12];
	if (forced < 0 || r->keyWhy == code || g_keyLines >= KEY_LINES) return;
	r->keyWhy = code; g_keyLines++; g_st.keyWaits++;
	guid_hex(baby, ag, sizeof(ag));
	if (g_env.log) g_env.log("aggro: the %s key waits: not %s: %s (her goal %d at priority %d, pose %d)", KIND[forced], ag, why, hg, hp, cur_neutral(baby));
	if (g_env.note) g_env.note("aggro_key_wait,%s,kind=%s,code=%d,head_goal=%d,head_priority=%d,pose=%d", ag, KIND[forced], code, hg, hp, cur_neutral(baby));
}

static const char *victim_no(void *o, int forced, const char *notFree, bool close)
{
	Rec *vr = rec_of(o, false);
	if (notFree) return notFree;
	if (forced == AK_STEAL) return "holds no toy to steal";
	if (g_env.stage(o) < g_env.tripMinStage) return "too young to walk";
	if (vr && vr->fallOpen) return "already falling";
	if (AT(o, g_env.offCryStage, int) != -1) return "crying";
	if (!g_env.callMaxMs) return close ? "too near to walk up to" : "not on her feet";
	if (!g_env.walks || g_env.walks(o) != 1) return close ? "too near to walk up to, and the walk pack does not walk her" : "not on her feet, and the walk pack does not walk her";
	return close ? "too near to walk up to, and no room to send her walking" : "not on her feet, and no room to send her walking";
}

static bool resolve(void)
{
	char why[300]; int k;
	if (g_idsTried) return g_anyKind;
	g_idsTried = true;
	for (k = 0; k < AK_GOALS; k++) {
		bool want = k == AK_FALL ? g_env.on[AK_TRIP] || g_env.upsetMs : g_env.on[k];
		if (!want) continue;
		why[0] = 0;
		if (!g_env.resolveIds || g_env.resolveIds(k, &g_goal[k], &g_plan[k], why, sizeof(why)) != 0 || g_goal[k] < 0 || g_plan[k] < 0) {
			g_goal[k] = g_plan[k] = -1;
			if (g_env.log) g_env.log("aggro: the %s goal and plan could not be registered (%s): %s is OFF for this session", KIND[k], why[0] ? why : "no registration", k == AK_FALL ? "the trip" : KIND[k]);
		}
	}
	for (k = 0; k < AK_KINDS; k++) if (kind_live(k)) g_anyKind = true;
	if (!g_anyKind) { g_live = false; if (g_env.log) g_env.log("aggro: no naughtiness goal is registered: the part is OFF for this session; nothing else changes"); }
	return g_anyKind;
}

static unsigned kinds_on(void *o, void **toy)
{
	unsigned m = 0; Rec *vr;
	*toy = NULL;
	if (g_env.isInfant && g_env.isInfant(o)) { g_st.infantSpared++; return 0; }
	if (kind_live(AK_HIT)) m |= 1u << AK_HIT;
	if (kind_live(AK_TRIP) && g_env.stage(o) >= g_env.tripMinStage && g_env.onFeet(o) == 1) {
		vr = rec_of(o, false);
		if (!vr || !vr->fallOpen) m |= 1u << AK_TRIP;
	}
	if (kind_live(AK_STEAL) && (*toy = g_env.stealable(o)) != NULL) m |= 1u << AK_STEAL;
	return m;
}

static void hold_check(void *baby, Rec *r, unsigned now)
{
	void *held = g_env.heldThing ? g_env.heldThing(baby) : NULL; char ag[12];
	if (held != r->stolen) {
		g_st.holdLetGo++;
		guid_hex(baby, ag, sizeof(ag));
		if (g_env.log) g_env.log("aggro: %s no longer holds the toy she stole (%u s after the steal)", ag, (now - r->stolenAt) / 1000u);
		r->stolen = NULL;
		return;
	}
	if ((unsigned)(now - r->stolenAt) < g_env.stealHoldMaxMs) return;
	r->stolen = NULL;
	((FnII)vslot(baby, g_env.vsDetach))(baby, 0, g_env.detachWhich, g_env.detachHow);
	g_st.holdReleases++;
	guid_hex(baby, ag, sizeof(ag));
	if (g_env.log) g_env.log("aggro: %s still held the toy she stole after %u s (steal_hold_max_s): she lets go of it", ag, g_env.stealHoldMaxMs / 1000u);
	if (g_env.note) g_env.note("aggro_hold_release,%s,s=%u", ag, g_env.stealHoldMaxMs / 1000u);
}

static void tick_inner(void *baby)
{
	void *list[MAX_BABY], *cand[MAX_BABY], *toys[MAX_BABY]; unsigned masks[MAX_BABY]; double w[MAX_BABY], total = 0, pick, p; unsigned n, i, nc = 0, now = g_env.now();
	int hg = -1, hp = 0, kind, forced = g_force, naught, liking, theirs, v, cx[MAX_BABY], cy[MAX_BABY]; bool dl, close, called[MAX_BABY]; const char *why = NULL; Rec *r;
	char others[200]; unsigned no = 0, waits = 0;
	if (!resolve()) return;
	r = rec_of(baby, true);
	if (!r) return;
	if (r->probeAt) probe_sample(baby, r, now);
	if (r->faceUntil) {
		unsigned code = 0;
		__try { face_check(baby, r, now); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { r->faceUntil = 0; fault("the victim's face hold", code); }
	}
	if (r->stolen) hold_check(baby, r, now);
	if (r->fallOpen && find_tok(baby, AK_FALL) < 0 && (unsigned)(now - r->fallQueuedAt) > 2000u) {
		if (r->call != CALL_NONE) {
			char vg[12]; guid_hex(baby, vg, sizeof(vg)); g_st.callsEnded++;
			if (g_env.log) g_env.log("aggro: %s's call ends: her goal is gone from her queue", vg);
		}
		r->fallOpen = false; r->call = CALL_NONE;
	}
	if (r->open) {
		if (find_tok(baby, r->kind) < 0 && (unsigned)(now - r->openedAt) > 2000u) close_act(r, "goal_gone");
		return;
	}
	if (forced < 0 && (int)(now - r->nextCheck) < 0) return;
	if (forced < 0) r->nextCheck = now + g_env.checkMs;
	g_st.checks++;
	if (forced >= 0 && !kind_live(forced)) {
		g_force = -1; g_st.kindOff[forced]++;
		if (g_env.log) {
			if (!g_env.on[forced]) g_env.log("aggro: the %s key: %s is switched off (aggro_%s=0)", KIND[forced], KIND[forced], KIND[forced]);
			else g_env.log("aggro: the %s key: %s is not registered this session (see the line above that says why)", KIND[forced], KIND[forced]);
		}
		return;
	}
	if (g_env.headGoal) g_env.headGoal(baby, &hg, &hp);
	if (r->fallOpen) { g_st.gated++; key_wait(baby, r, forced, KW_FALLING, "she is falling", hg, hp); return; }
	if (g_env.freeOf && !g_env.freeOf(baby, &why)) { g_st.gated++; key_wait(baby, r, forced, KW_NOT_FREE, why, hg, hp); return; }
	if (g_env.holding && g_env.holding(baby)) { g_st.gated++; key_wait(baby, r, forced, KW_HANDS, "her hands are full", hg, hp); return; }
	if (g_env.stage && g_env.stage(baby) < g_env.minStage) { g_st.gated++; key_wait(baby, r, forced, KW_STAGE, "she is too young", hg, hp); return; }
	if (AT(baby, g_env.offCryStage, int) != -1) { g_st.gated++; key_wait(baby, r, forced, KW_CRYING, "she is crying", hg, hp); return; }
	if (forced < 0 && g_env.needy && g_env.needy(baby)) { g_st.gated++; return; }
	if (kind_of_goal(hg) >= 0) { g_st.gated++; key_wait(baby, r, forced, KW_OURS, "she is already at it", hg, hp); return; }
	if (forced < 0 && hp >= g_env.busyPriority) { g_st.gated++; return; }
	if (forced < 0 && r->lastAct && (unsigned)(now - r->lastAct) < g_env.gapMs) { g_st.gated++; return; }
	n = g_env.babies ? g_env.babies(list, MAX_BABY) : 0;
	for (i = 0; i < n && nc < MAX_BABY; i++) {
		void *o = list[i], *toy = NULL; unsigned m;
		if (!o || o == baby) continue;
		why = NULL; close = false; called[nc] = false; m = 0;
		if (g_env.freeOf && !g_env.freeOf(o, &why)) { if (forced < 0) continue; }
		else {
			if (forced < 0 && hist_count(baby, o, now, g_env.pairCooldownMs, true) > 0) continue;
			m = kinds_on(o, &toy);
			if (((m >> AK_TRIP) & 1u) && edge_gap_of(baby, o) < g_env.tripMinGapPx) { m &= ~(1u << AK_TRIP); g_st.tripTooClose++; close = true; }
			if (forced == AK_TRIP && can_call(baby, o, &cx[nc], &cy[nc])) { m |= 1u << AK_TRIP; called[nc] = true; }
		}
		if (forced >= 0 && !((m >> forced) & 1u)) {
			const char *vn = victim_no(o, forced, why, close); char vg[12]; const char *c;
			guid_hex(o, vg, sizeof(vg));
			for (c = vn; *c; c++) waits = waits * 31u + (unsigned char)*c;
			_snprintf(others + no, sizeof(others) - no, "; %s: %s", vg, vn); others[sizeof(others) - 1] = 0; no = (unsigned)strlen(others);
			continue;
		}
		if (forced < 0 && aggro_pick_kind(m, g_env.kindWeight, 0) < 0) continue;
		liking = -1; dl = false;
		if (g_env.likingOf) g_env.likingOf(baby, o, &liking, &dl);
		cand[nc] = o; masks[nc] = m; toys[nc] = toy; w[nc] = aggro_victim_weight(liking); total += w[nc]; nc++;
	}
	if (!nc) {
		char all[240];
		g_st.noVictim++;
		_snprintf(all, sizeof(all), "nobody to do it to%s", no ? others : "; she is the only baby here"); all[sizeof(all) - 1] = 0;
		key_wait(baby, r, forced, KW_NOBODY + (int)(waits & 0xFFFFFFu) * 8, all, hg, hp);
		return;
	}
	pick = (rnd() / 32768.0) * total;
	for (i = 0; i + 1 < nc && pick >= w[i]; i++) pick -= w[i];
	v = (int)i;
	kind = forced >= 0 ? forced : aggro_pick_kind(masks[v], g_env.kindWeight, rnd());
	if (kind < 0) { g_st.noVictim++; return; }
	if (forced < 0) {
		bool dislikes = false; double f;
		liking = theirs = -1;
		naught = g_env.trait ? g_env.trait(baby, g_env.traitNaughty) : -1;
		if (naught < 0) naught = 50;
		if (g_env.likingOf) { g_env.likingOf(baby, cand[v], &liking, &dislikes); g_env.likingOf(cand[v], baby, &theirs, &dl); }
		p = aggro_rate_per_hour(naught, g_env.ratePts) * (g_env.checkMs / 3600000.0) * aggro_hate_factor(liking, theirs, g_env);
		if (g_env.goalPref) {
			int a = -1; unsigned code = 0;
			__try { a = attitude_of(baby, g_goal[kind]); }
			__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
				g_env.goalPref = false;
				if (g_env.log) g_env.log("aggro: exception 0x%08X asking her attitude to the %s goal: aggro_goal_pref is off for this session (the chance goes on without it)", code, KIND[kind]);
			}
			p *= aggro_pref_factor(a, g_env);
		}
		g_st.rolls++;
		if (rnd() / 32768.0 >= p) return;
		f = aggro_trip_factor(kind, naught, liking, dislikes, g_env);
		if (f < 1.0 && rnd() / 32768.0 >= f) {
			char ag[12], vg[12];
			g_st.tripSpared++;
			guid_hex(baby, ag, sizeof(ag)); guid_hex(cand[v], vg, sizeof(vg));
			if (g_env.note) g_env.note("aggro_spared,%s,victim=%s,kind=%s,liking=%d,dislikes=%d,naughtiness=%d", ag, vg, KIND[kind], liking, dislikes ? 1 : 0, naught);
			return;
		}
	}
	g_st.attempts++;
	if (forced >= 0) g_force = -1;
	if (called[v] && !call_open(baby, cand[v], cx[v], cy[v], now)) return;
	if (!start(baby, r, cand[v], kind, forced >= 0, hp, now, kind == AK_STEAL ? toys[v] : NULL, called[v])) { if (called[v]) call_close(cand[v]); }
	else if (called[v]) call_go(baby, cand[v], cx[v], cy[v]);
}

void aggro_tick(void *baby)
{
	unsigned code = 0;
	if (!g_live || !baby) return;
	__try { tick_inner(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the sampler", code); }
}

void aggro_force(int kind)
{
	static const char *const VERB[AK_KINDS] = { "hits", "trips", "robs" };
	static const char *const WHO[AK_KINDS] = { "another free baby in the room", "another free baby (walking stage %d or more; one the walk pack walks is sent walking first, another must be walking already)", "another free baby holding a toy" };
	char who[200]; unsigned i;
	if (kind < 0 || kind >= AK_KINDS) return;
	g_force = kind; g_forceAgain = kind == AK_STEAL ? 2 : 0; g_keyLines = 0;
	for (i = 0; i < MAX_REC; i++) g_rec[i].keyWhy = 0;
	_snprintf(who, sizeof(who), WHO[kind], g_env.tripMinStage); who[sizeof(who) - 1] = 0;
	if (g_env.log) g_env.log("aggro: the %s key: the next baby who can (stage %d or more, free, hands empty) %s %s, whatever her Naughtiness; until there is one it waits, and says why", KIND[kind], g_env.minStage, VERB[kind], who);
}

bool aggro_kind_live(int kind)
{
	if (!g_installed || !g_live || kind < 0 || kind >= AK_KINDS || !g_env.on[kind]) return false;
	return !g_idsTried || kind_live(kind);
}

static int live_inc_of(void *baby, unsigned now)
{
	unsigned i;
	for (i = 0; i < MAX_INC; i++) if (inc_live(g_inc[i], now, g_sEnv.windowMs) && g_inc[i].agg == baby && same_guid(baby, g_inc[i].ag)) return (int)i;
	return -1;
}

static void aggressor_lessons(void *baby, unsigned now)
{
	int k = live_inc_of(baby, now), hg = -1, hp = 0, goal; void *pers; bool nudged = false, taught = false, running; char ag[12];
	if (k < 0) return;
	g_inc[k].scolds++;
	goal = g_inc[k].kind >= 0 && g_inc[k].kind < AK_KINDS ? g_goal[g_inc[k].kind] : -1;
	if (g_env.nudge && g_sEnv.naughtyStepHundredths > 0) { nudged = g_env.nudge(baby, g_env.traitNaughty, -g_sEnv.naughtyStepHundredths); if (nudged) g_st.nudges++; }
	if (g_env.headGoal) g_env.headGoal(baby, &hg, &hp);
	running = goal >= 0 && hg == goal;
	if (g_sEnv.goalLesson && !running && goal >= 0 && g_env.fnReinforce) {
		pers = ((FnThis)vslot(baby, g_env.vsGetPersonality))(baby, 0);
		if (pers) { teach_goal(pers, goal); taught = true; g_st.goalLessons++; }
	}
	guid_hex(baby, ag, sizeof(ag));
	if (g_env.note) g_env.note("aggro_scold,%s,route=aggressor,kind=%s,scolds=%u,naughty_nudged=%d,goal_lesson=%s", ag, KIND[g_inc[k].kind], g_inc[k].scolds, nudged ? 1 : 0, taught ? "ours" : running ? "stock_running" : "none");
}

static void __fastcall scold_hook(void *self, void *edx, void *a, void *b, unsigned small_)
{
	AggroRoute route = AR_STOCK; unsigned code = 0, now = 0;
	g_st.scolds++;
	if (g_sLive && self) {
		__try { now = g_env.now ? g_env.now() : 0; route = aggro_route_for(self, now, g_sEnv.windowMs); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { route = AR_STOCK; g_sLive = false; if (g_env.log) g_env.log("aggro: exception 0x%08X in the scold router: it is off for this session; every scold reaches everyone, as in stock", code); }
	}
	if (route == AR_SWALLOW) {
		char g[12]; g_st.scoldSwallowed++;
		__try { guid_hex(self, g, sizeof(g)); if (g_env.note) g_env.note("aggro_scold,%s,route=swallowed", g); } __except (EXCEPTION_EXECUTE_HANDLER) { }
		return;
	}
	((FnDiscipline)g_scoldOrig)(self, 0, a, b, small_);
	if (route == AR_AGGRESSOR) {
		g_st.scoldAggressor++;
		__try { aggressor_lessons(self, now); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { if (g_env.log) g_env.log("aggro: exception 0x%08X in the aggressor's scold lessons (the stock scold ran)", code); }
	} else g_st.scoldStock++;
}

bool aggro_install(const AggroEnv &env, void **carrierVt, unsigned carrierSlots, unsigned carrierSlot, void *carrierStock, char *why, unsigned cap)
{
	PatchResult pr; unsigned k;
	if (g_installed) { say(why, cap, "already installed"); return false; }
	if (!env.stockAddGoal || !env.fnTokenCtor || !env.fnTokenDtor || !env.linkAssign || !env.fnNewState || !env.fnIsCued || !env.fnNormalizeAngle ||
	    !env.fnProjectPoint || !env.now || !env.rnd || !env.babies || !env.resolveIds || !env.fnEmotionCtor || !env.fnEmotionDtor) {
		say(why, cap, "incomplete environment (an engine function or a world question is missing)"); return false;
	}
	if (!env.goalStride || env.goalStride > 0x400u || env.offTokPlan + env.offPlanStep + 4 > env.goalStride || env.checkMs < 1000u || env.emoLifeMax < env.emoLifeMin ||
	    env.victimFaceMinMs < 1000u || env.victimFaceMaxMs < env.victimFaceMinMs || env.victimFaceMaxMs > 600000u || env.victimFaceLifePerS < 1 || env.victimFaceLifePerS > 1000 ||
	    !env.offEmTokens || env.emTokenSize < env.offEmoId + 4u || env.emTokenSize < env.offEmoLife + 4u || env.emTokensMax < 1u || env.emTokensMax > 64u ||
	    env.victimPriority < 1 || env.victimPriority > 99 || env.walkProgressPx < 1 || env.hitTries < 1 || env.chaseMovePx < 0 || env.keyHitPct < 1 || (env.hitArrivePx && (env.hitArrivePx <= 100 || env.hitClosePx < 0)) || env.victimMoodPct < 0 || env.victimMoodPct > 100) {
		say(why, cap, "a layout or a number is out of range"); return false;
	}
	for (k = 0; k < AK_KINDS; k++) if (env.cryPct[k] < 0 || env.cryPct[k] > 100) { say(why, cap, "aggro_cry_%s is not 0..100", KIND[k]); return false; }
	if (env.on[AK_TRIP] && (!env.onFeet || !env.stage || env.fallSplitStage < 1 || env.fallGiveUpMs < 1000u || env.fall3[0] <= 0 || env.fall4[3] <= 0)) {
		say(why, cap, "the trip is on, but its world questions (on her feet, her stage) or its fall scripts are not given"); return false;
	}
	if (env.on[AK_TRIP] && (env.tripMinGapPx < 1 || env.tripMinGapPx > 2000 || env.fallHard < 0 || env.fallLieMs > 10000u || !env.headGoal)) {
		say(why, cap, "the trip is on, but its start gap (1..2000 px), its fall script, its lie (0..10000 ms) or the head-goal question is not right"); return false;
	}
	if (env.on[AK_TRIP] && (!env.ballAt || env.tripTouchPx < 1 || env.tripTouchPx > 300 || env.tripNearPx < 1 || env.tripNearPx > 300)) {
		say(why, cap, "the trip is on, but where a limb is drawn is not given, or its touch or its arrival distance (1..300 px each) is out of range"); return false;
	}
	if (env.on[AK_TRIP] && env.callMaxMs && (!env.walks || !env.playArea || !env.vsLocoToPoint || env.callPriority < 1)) {
		say(why, cap, "the trip key's call (aggro_trip_call_s) is on, but whom the walk pack walks, the play area, the walk to a point or its priority is not given"); return false;
	}
	if (env.on[AK_STEAL] && (!env.stealable || !env.heldThing || !env.pickUpExecute || !env.vsDetach || !env.vsConcept || env.grabStep <= 0 || env.rewardStep <= env.grabStep)) {
		say(why, cap, "the steal is on, but its world questions (the toy she holds) or the stock grab are not given"); return false;
	}
	if (env.on[AK_STEAL] && env.stealArrivePx && (env.stealArrivePx <= 100 || env.stealArrivePx > 400)) {
		say(why, cap, "steal_any_side: the distance it arrives at must be over 100 (the game shrinks a smaller one by the way she faces) and at most 400"); return false;
	}
	if (env.on[AK_STEAL] && ((env.snatchStart && (!env.snatchPoll || !env.snatchEnd || env.snatchAgainPx < 1)) || (env.endPlay && !env.gmSlotDeleteWith))) {
		say(why, cap, "the steal's snatch or its end of the victim's play is on, but one of its calls is not given"); return false;
	}
	if (env.upsetMs && (env.upsetMs > 10000u || env.upsetPriority < 1 || !env.headGoal || !env.vsLookAt || env.fallGiveUpMs < 1000u || (env.upsetVoice && !env.vsVocalize) || (env.upsetScript > 0 && env.poseStand <= 0))) {
		say(why, cap, "the victim's upset (aggro_upset_ms, at most 10000) is on, but one of its calls or its stumble's pose is not given"); return false;
	}
	if (env.vsFaceRun && (!env.vsLayerReset || !env.vsLayerRun || !env.offLayers || env.layerSize < 16 || env.layerFirst < 0 || env.layerLast < env.layerFirst)) {
		say(why, cap, "the victim's face at once (aggro_face_now) is on, but one of its calls or places is not given"); return false;
	}
	if (env.tripUpset && env.on[AK_TRIP] && (!env.upsetMs || env.tantrumA <= 0)) { say(why, cap, "a tripped baby's upset (aggro_trip_upset) is on, but the upset or its tantrum is off"); return false; }
	if (env.tantrumA > 0 && (env.tantrumB <= 0 || env.tantrumMin < 1)) { say(why, cap, "the upset's tantrum (aggro_upset_tantrum) is on, but one of its numbers is not given"); return false; }
	if (!carrierVt || carrierSlot >= carrierSlots || !carrierStock) { say(why, cap, "the carrier state's table is not given"); return false; }
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); memset(g_inc, 0, sizeof(g_inc)); memset(g_hist, 0, sizeof(g_hist));
	g_histNext = g_incNext = 0; g_force = -1; ids_reset(); g_faults = 0; g_probeLeft = env.probeRows > 0 ? (unsigned)env.probeRows : 0u;
	g_carrier[0].name = "state 50 (BabyStateTripAndSkid) Execute: the carrier"; g_carrier[0].slot = carrierSlot; g_carrier[0].expect = carrierStock;
	g_carrier[0].replacement = (void *)carrier_exec; g_carrier[0].savedOrig = NULL;
	pr = patch_slots_install(carrierVt, carrierSlots, g_carrier, 1, why, cap);
	if (pr != PATCH_OK) return false;
	g_carrierVt = carrierVt; g_carrierSlots = carrierSlots; g_carrierStock = carrierStock;
	g_installed = g_live = true;
	return true;
}

bool aggro_scold_install(const AggroScoldEnv &env, char *why, unsigned cap)
{
	PatchResult pr;
	if (g_sInstalled) { say(why, cap, "already installed"); return false; }
	if (!env.vtable || env.slot >= env.nslots || !env.now568 || env.windowMs < 1000u) { say(why, cap, "incomplete environment"); return false; }
	g_sEnv = env;
	g_scold[0].name = "HandleDisciplined (the scold router)"; g_scold[0].slot = env.slot; g_scold[0].expect = env.now568;
	g_scold[0].replacement = (void *)scold_hook; g_scold[0].savedOrig = &g_scoldOrig;
	pr = patch_slots_install(env.vtable, env.nslots, g_scold, 1, why, cap);
	if (pr != PATCH_OK) return false;
	g_sInstalled = g_sLive = true;
	return true;
}

bool aggro_live(void) { return g_installed && g_live; }
bool aggro_scold_live(void) { return g_sInstalled && g_sLive; }

bool aggro_holds(char *why, unsigned cap)
{
	if (!g_installed) { say(why, cap, "not installed"); return false; }
	return patch_slots_hold(g_carrierVt, g_carrierSlots, g_carrier, 1, why, cap);
}

bool aggro_scold_holds(void *(*above)(unsigned slot, const void *current), char *why, unsigned cap)
{
	void *cur;
	if (!g_sInstalled) { say(why, cap, "not installed"); return false; }
	cur = g_sEnv.vtable[g_sEnv.slot];
	if (cur == (void *)scold_hook) return true;
	if (above && above(g_sEnv.slot, cur) == (void *)scold_hook) return true;
	say(why, cap, "slot %u holds %p, neither the router %p nor a hook of ours that passes to it", g_sEnv.slot, cur, (void *)scold_hook);
	return false;
}

void *aggro_scold_slot_value(unsigned slot) { return g_sInstalled && slot == g_sEnv.slot ? (void *)scold_hook : NULL; }

void aggro_stats(AggroStats *out) { *out = g_st; }

void aggro_summary(char *out, unsigned cap)
{
	_snprintf(out, cap, "checks %u, rolls %u, gated %u, no victim %u, attempts %u (forced %u), queued %u (hit %u, trip %u, steal %u), refused %u; walks %u (given up %u: stalled %u, too long %u; near held %u), swings %u, cues %u, hits %u, "
	          "after her again %u, beside her from any side %u (facing well off %u), she had moved %u, the hand had her %u, misses %u, swing timeouts %u, ownerless %u; trips %u (missed %u, not on her feet %u; spared for her feelings %u; too close to start %u, touching at the walk's start %u, fall late %u; called %u, tripped so %u, ended untripped %u; key waits told %u), falls queued %u (refused %u), played %u, ended %u, lay %u, timed out %u, skids %u; "
	          "steals %u (toy gone first %u; near enough from any side %u; reached for %u, taken out of her hand %u, gone up to her again %u, made to let go instead %u; her play ended %u), grabs %u, pick-ups started over %u, kept %u, played with %u, not kept %u, let go %u, released at the limit %u; upset shown %u (staggered %u, wailed %u, not first %u, too late %u; tantrums %u, after a trip %u; faces at once %u); sad %u, mad %u, faces held %u (to the end %u, early %u, replaced %u, put back %u; refused %u), mood drops %u, cries %u, liking moves %u (grudges %u), victim lessons %u, Naughty tokens %u; "
	          "scolds %u (stock %u, aggressor %u, swallowed %u), goal lessons %u, nudges %u; carrier calls %u (no record %u); faults %u",
	          g_st.checks, g_st.rolls, g_st.gated, g_st.noVictim, g_st.attempts, g_st.forced, g_st.added, g_st.started[AK_HIT], g_st.started[AK_TRIP], g_st.started[AK_STEAL], g_st.addRefused,
	          g_st.plansStarted, g_st.walkGiveUps, g_st.walkStalls, g_st.walkCaps, g_st.walkNear, g_st.swings, g_st.swingCues, g_st.hits, g_st.chases, g_st.hitNear, g_st.hitWide, g_st.chaseMoves, g_st.chaseCarried, g_st.misses, g_st.swingTimeouts, g_st.ownerless,
	          g_st.trips, g_st.tripMisses, g_st.tripNotOnFeet, g_st.tripSpared, g_st.tripTooClose, g_st.tripStartTouch, g_st.fallLate, g_st.calls, g_st.callsLanded, g_st.callsEnded, g_st.keyWaits,
	          g_st.fallsQueued, g_st.fallRefused, g_st.falls, g_st.fallEnds, g_st.fallLies, g_st.fallTimeouts, g_st.skids,
	          g_st.steals, g_st.stealGone, g_st.stealNear, g_st.snatches, g_st.snatched, g_st.snatchAgain, g_st.snatchNone, g_st.endPlays, g_st.stealGrabs, g_st.stealRetries, g_st.stealKept, g_st.stealPlays, g_st.stealDropped, g_st.holdLetGo, g_st.holdReleases,
	          g_st.upsets, g_st.upsetStaggers, g_st.upsetVoices, g_st.upsetRefused, g_st.upsetLate, g_st.tantrums, g_st.tantrumTrips, g_st.facesNow,
	          g_st.sad, g_st.mad, g_st.faceHolds, g_st.faceHeld, g_st.faceEarly, g_st.faceReplaced, g_st.faceKept, g_st.faceRefused, g_st.moodDrops, g_st.cries, g_st.likingMoves, g_st.grudges,
	          g_st.victimLessons, g_st.naughtyTokens, g_st.scolds, g_st.scoldStock, g_st.scoldAggressor, g_st.scoldSwallowed, g_st.goalLessons, g_st.nudges,
	          g_st.carrierCalls, g_st.carrierNoRecord, g_st.faults);
	if (cap) out[cap - 1] = 0;
}

void aggro_remove(void)
{
	if (g_installed && g_carrierVt) patch_slots_remove(g_carrierVt, g_carrierSlots, g_carrier, 1);
	if (g_sInstalled && g_sEnv.vtable) patch_slots_remove(g_sEnv.vtable, g_sEnv.nslots, g_scold, 1);
	g_installed = g_live = g_sInstalled = g_sLive = false;
	memset(g_rec, 0, sizeof(g_rec)); memset(g_inc, 0, sizeof(g_inc)); memset(g_hist, 0, sizeof(g_hist));
	g_force = -1; ids_reset(); g_faults = 0; g_scoldOrig = NULL;
}
