#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "suckleprobe.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void       *(__fastcall *FnThis)(void *self, void *edx);
typedef int         (__fastcall *FnMouth)(void *self, void *edx, void *chr);
typedef const int  *(__fastcall *FnGetRect)(void *self, void *edx);
typedef int         (__fastcall *FnBio)(void *self, void *edx, void *s, int i);

#define SP_RECS      8u
#define SP_SEEN      8u
#define SP_STEPS_CAP 72u
#define SP_GOALS_MAX 64

enum { HK_UNKNOWN = 0, HK_CURSOR, HK_HER, HK_NONE, HK_OTHER };
static const char *const HOLDER[] = { "?", "cursor", "her", "none", "other" };

struct Ep {
	bool     open;
	unsigned start, lastRow, rows, key;
	void    *bottle;
	int      lastStatus, lastStep, lastPState, maxRuns5, fullStart, lastReach;
	char     steps[SP_STEPS_CAP];
	unsigned nsteps;
	int      minMouth;
	unsigned ticks, heldTicks, mouthTicks, poseTicks, allTicks, reachYes, reachNo;
	int      poses[SP_SEEN], states[SP_SEEN];
	unsigned nposes, nstates;
	bool     drank;
};
struct Off {
	bool     open;
	unsigned start, lastRow, rows, key;
	void    *bottle;
	int      minMouth, fullStart;
	int      heads[SP_SEEN];
	unsigned nheads;
};
struct Rec {
	void         *self;
	unsigned char guid[16];
	unsigned      lastUse;
	Ep            e;
	Off           o;
};

static SuckleProbeEnv   g_env;
static bool             g_on = false;
static Rec              g_rec[SP_RECS];
static unsigned         g_clockUse = 0, g_rowsAll = 0;
static SuckleProbeStats g_st;
static void            *g_cursorBottle = NULL;
static unsigned         g_scanAt = 0;
static bool             g_scanned = false;

static unsigned now_ms(void) { return g_env.nowMs ? g_env.nowMs() : (unsigned)GetTickCount(); }
static void   **vt_of(void *s) { return *(void ***)s; }
static bool     is_real(const void *s) { return s && !(g_env.emptyCell && s == *g_env.emptyCell); }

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
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	if (g_env.describe) { g_env.describe(s, out, cap); return; }
	_snprintf(out, cap, "%p", s); out[cap - 1] = 0;
}

static Rec *rec_of(void *self, bool create)
{
	unsigned i, oldest = 0; const unsigned char *g = (const unsigned char *)self + g_env.offGuid;
	for (i = 0; i < SP_RECS; i++) {
		if (g_rec[i].self != self) continue;
		if (memcmp(g_rec[i].guid, g, 16)) { if (!create) return NULL; break; }
		g_rec[i].lastUse = ++g_clockUse;
		return &g_rec[i];
	}
	if (!create) return NULL;
	if (i == SP_RECS) {
		for (i = 0; i < SP_RECS; i++) if (!g_rec[i].self) break;
		if (i == SP_RECS) {
			for (i = 1; i < SP_RECS; i++) if (g_rec[i].lastUse < g_rec[oldest].lastUse) oldest = i;
			i = oldest;
		}
	}
	memset(&g_rec[i], 0, sizeof(Rec));
	g_rec[i].self = self; memcpy(g_rec[i].guid, g, 16); g_rec[i].lastUse = ++g_clockUse;
	return &g_rec[i];
}

static char *queue_of(void *baby, int *cap)
{
	void *gm = AT(baby, g_env.offGoalManager, void *); char *q; int c;
	*cap = 0;
	if (!gm) return NULL;
	q = AT(gm, g_env.offGoals, char *); c = AT(gm, g_env.offGoalCount, int);
	if (!q || c < 1) return NULL;
	*cap = c > SP_GOALS_MAX ? SP_GOALS_MAX : c;
	return q;
}
static char *place_of(char *q, int i) { return q + (unsigned)i * g_env.tokSize; }
static int   goal_at(char *q, int i)   { return AT(place_of(q, i), g_env.offTokGoal, int); }

static int find_goal(char *q, int cap, int goal)
{
	int i, g;
	for (i = 0; i < cap; i++) {
		g = goal_at(q, i);
		if (g == -1) break;
		if (g == goal) return i;
	}
	return -1;
}

static const char *goal_name(int g)
{
	const char *n = (g >= 0 && g_env.goalName) ? g_env.goalName(g) : NULL;
	return n ? n : (g == -1 ? "none" : "?");
}

static int fullness(void *baby)
{
	if (!g_env.slotBio) return -1;
	return ((FnBio)vt_of(baby)[g_env.slotBio])(baby, 0, baby, g_env.driveFood);
}

static int in_room(void *baby)
{
	void *h;
	if (!g_env.herePtr || !g_env.fnInHostArea) return -1;
	h = *g_env.herePtr;
	return (h && ((FnThis)g_env.fnInHostArea)(baby, 0) == h) ? 1 : 0;
}

static int holder_kind(void *bottle, void *baby)
{
	void *g = ((FnThis)vt_of(bottle)[g_env.slotGrabbing])(bottle, 0), *cur = g_env.cursorCell ? *g_env.cursorCell : NULL;
	if (cur && g == cur) return HK_CURSOR;
	if (g == baby) return HK_HER;
	if (!is_real(g)) return HK_NONE;
	return HK_OTHER;
}
static int mouth_px(void *bottle, void *baby) { return ((FnMouth)vt_of(bottle)[g_env.slotMouth])(bottle, 0, baby); }

static int center_px(void *a, void *b)
{
	const int *ra = ((FnGetRect)vt_of(a)[g_env.slotGetRect])(a, 0), *rb = ((FnGetRect)vt_of(b)[g_env.slotGetRect])(b, 0);
	double dx, dy;
	if (!ra || !rb) return -1;
	dx = ((double)ra[0] + ra[2]) / 2 - ((double)rb[0] + rb[2]) / 2; dy = ((double)ra[1] + ra[3]) / 2 - ((double)rb[1] + rb[3]) / 2;
	return (int)sqrt(dx * dx + dy * dy);
}

static bool bottle_of(void *s) { return is_real(s) && g_env.isBottle && g_env.isBottle(s); }

static int mouth_bucket(int m) { return m < 0 ? 0 : m < g_env.mouthPx ? 1 : m < 50 ? 2 : m < 100 ? 3 : m < 200 ? 4 : 5; }

static unsigned mix(unsigned k, int v) { return (k ^ (unsigned)v) * 16777619u; }

static void seen_add(int *arr, unsigned *n, int v)
{
	unsigned i;
	for (i = 0; i < *n; i++) if (arr[i] == v) return;
	if (*n < SP_SEEN) arr[(*n)++] = v;
}
static void seen_print(const int *arr, unsigned n, bool hex, char *out, unsigned cap)
{
	unsigned i, o = 0; int w;
	out[0] = 0;
	for (i = 0; i < n && o + 12 < cap; i++) {
		w = _snprintf(out + o, cap - o, hex ? "%s0x%X" : "%s%d", i ? " " : "", arr[i]);
		if (w < 0) break;
		o += (unsigned)w;
	}
	out[cap - 1] = 0;
}

static bool may_write(unsigned *rows)
{
	if (!g_env.note) return false;
	if (*rows >= g_env.rowsEpisode || g_rowsAll >= g_env.rowsSession) { g_st.capped++; return false; }
	(*rows)++; g_rowsAll++; g_st.rows++;
	return true;
}

static void scan_cursor_bottle(unsigned now)
{
	const char *vec; void **data; int n, i; void *cur, *found = NULL;
	if (g_scanned && now - g_scanAt < g_env.scanMs) return;
	g_scanned = true; g_scanAt = now;
	g_cursorBottle = NULL;
	if (!g_env.fastList || !g_env.cursorCell || !g_env.isBottle) return;
	cur = *g_env.cursorCell;
	if (!cur) return;
	vec = (const char *)g_env.fastList; data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
	if (!data || n <= 0) return;
	if (n > 4096) n = 4096;
	for (i = 0; i < n && !found; i++) {
		void *s = data[i];
		if (!bottle_of(s)) continue;
		if (((FnThis)vt_of(s)[g_env.slotGrabbing])(s, 0) == cur) found = s;
	}
	g_cursorBottle = found;
}

static bool still_listed(const void *s)
{
	const char *vec = (const char *)g_env.fastList; void **data; int n, i;
	if (!s || !vec) return false;
	data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
	if (!data || n <= 0) return false;
	if (n > 4096) n = 4096;
	for (i = 0; i < n; i++) if (data[i] == s) return bottle_of(data[i]);
	return false;
}

static void episode_end(void *baby, Rec *r, unsigned now, int hg, int hp, int queued)
{
	char me[40], poses[100], states[100]; int full = -1;
	r->e.open = false; g_st.ended++;
	if (!g_env.note) return;
	__try { full = fullness(baby); } __except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	guid_hex(baby, me, sizeof(me));
	seen_print(r->e.poses, r->e.nposes, true, poses, sizeof(poses)); seen_print(r->e.states, r->e.nstates, false, states, sizeof(states));
	g_rowsAll++; g_st.rows++;
	g_env.note("suckle_probe_end,%s,ms=%u,drank=%d,last_status=%d,last_plan_state=%d,last_step=%d,steps=%s,max_step5_runs=%d,head_now=%d:%s:%d,suckle_queued=%d,"
	           "ticks=%u,cursor_held=%u,mouth_ok=%u,pose_ok=%u,all_three=%u,min_mouth_px=%d,poses=[%s],states=[%s],reach_yes=%u,reach_no=%u,full=%d->%d",
	           me, now - r->e.start, r->e.drank ? 1 : 0, r->e.lastStatus, r->e.lastPState, r->e.lastStep, r->e.steps, r->e.maxRuns5, hg, goal_name(hg), hp, queued,
	           r->e.ticks, r->e.heldTicks, r->e.mouthTicks, r->e.poseTicks, r->e.allTicks, r->e.minMouth, poses, states, r->e.reachYes, r->e.reachNo, r->e.fullStart, full);
}

static void steps_add(Rec *r, int step)
{
	char t[16]; int w;
	if (r->e.nsteps && r->e.lastStep == step) return;
	w = _snprintf(t, sizeof(t), r->e.nsteps ? ">%d" : "%d", step);
	if (w < 0) return;
	if (strlen(r->e.steps) + (unsigned)w + 4 >= SP_STEPS_CAP) { if (!strstr(r->e.steps, "...")) strcat(r->e.steps, "..."); return; }
	strcat(r->e.steps, t); r->e.nsteps++;
}

static void watch(void *baby, Rec *r, char *tok, int place, int hg, int hp, unsigned now)
{
	char *ptok = tok + g_env.offTokPlan;
	int status = AT(tok, g_env.offTokStatus, int), pri = AT(tok, g_env.offTokPriority, int);
	int pstate = AT(ptok, g_env.offPlanState, int), step = AT(ptok, g_env.offPlanStep, int), runs = AT(ptok, g_env.offPlanRuns, int);
	void *spr = AT(ptok, g_env.offPlanSprite, void *), *loco = AT(baby, g_env.offLocoTarget, void *);
	int state = AT(baby, g_env.offState, int), pose = AT(baby, g_env.offPose, int), walkR = AT(baby, g_env.offLocoReach, int);
	int full = fullness(baby), room = in_room(baby), holder = HK_UNKNOWN, mouth = -1, center = -1, walkTo;
	bool isB = bottle_of(spr), heldOk, mouthOk, poseOk; const char *ev = NULL; unsigned key = 2166136261u;
	if (!is_real(spr)) spr = NULL;
	if (isB) { holder = holder_kind(spr, baby); mouth = mouth_px(spr, baby); center = center_px(baby, spr); }
	walkTo = !is_real(loco) ? 0 : (spr && loco == spr) ? 1 : 2;
	if (!r->e.open) {
		memset(&r->e, 0, sizeof(r->e));
		r->e.open = true; r->e.start = now; r->e.fullStart = full; r->e.minMouth = -1; r->e.lastReach = -1; r->e.lastStep = -1;
		g_st.episodes++; ev = "start";
	}
	if (spr) r->e.bottle = spr;
	heldOk = holder == HK_CURSOR; mouthOk = mouth >= 0 && mouth < g_env.mouthPx; poseOk = pose == g_env.poseNeed;
	r->e.ticks++;
	if (heldOk) r->e.heldTicks++;
	if (mouthOk) r->e.mouthTicks++;
	if (poseOk) r->e.poseTicks++;
	if (heldOk && mouthOk && poseOk) r->e.allTicks++;
	if (mouth >= 0 && (r->e.minMouth < 0 || mouth < r->e.minMouth)) r->e.minMouth = mouth;
	seen_add(r->e.poses, &r->e.nposes, pose); seen_add(r->e.states, &r->e.nstates, state);
	steps_add(r, step);
	if (step == 5 && runs > r->e.maxRuns5) r->e.maxRuns5 = runs;
	if (step >= 8 && step < 16 && !r->e.drank) { r->e.drank = true; g_st.drank++; }
	r->e.lastStatus = status; r->e.lastStep = step; r->e.lastPState = pstate;
	key = mix(key, place == 0); key = mix(key, hg); key = mix(key, hp); key = mix(key, pstate); key = mix(key, step); key = mix(key, status); key = mix(key, state);
	key = mix(key, poseOk); key = mix(key, pose); key = mix(key, holder); key = mix(key, mouth_bucket(mouth)); key = mix(key, walkTo); key = mix(key, r->e.lastReach);
	if (!ev) {
		if (key != r->e.key) ev = "change";
		else if (now - r->e.lastRow >= g_env.heartbeatMs) ev = "beat";
	}
	r->e.key = key;
	if (!ev || !may_write(&r->e.rows)) return;
	r->e.lastRow = now;
	{
		char me[40], bt[96];
		guid_hex(baby, me, sizeof(me)); describe(spr, bt, sizeof(bt));
		g_env.note("suckle_probe,%s,ev=%s,ms=%u,goal_place=%d,goal_pri=%d,goal_status=%d,head=%d:%s:%d,plan_state=%d,step=%d,runs=%d,state=%d,pose=0x%X,pose_ok=%d,"
		           "bottle=[%s],is_bottle=%d,holder=%s,mouth_px=%d,mouth_ok=%d,walk_to=%s,walk_r=%d,center_px=%d,reached=%s,reach_yes=%u,reach_no=%u,full=%d,in_room=%d",
		           me, ev, now - r->e.start, place, pri, status, hg, goal_name(hg), hp, pstate, step, runs, state, pose, poseOk ? 1 : 0,
		           bt, isB ? 1 : 0, HOLDER[holder], mouth, mouthOk ? 1 : 0, walkTo == 0 ? "none" : walkTo == 1 ? "bottle" : "other", walkR, center,
		           r->e.lastReach < 0 ? "none" : r->e.lastReach ? "yes" : "no", r->e.reachYes, r->e.reachNo, full, room);
	}
}

static void offer_end(void *baby, Rec *r, unsigned now, const char *why)
{
	char me[40], heads[100];
	r->o.open = false;
	if (!strcmp(why, "goal")) g_st.offersToGoal++;
	if (!g_env.note) return;
	guid_hex(baby, me, sizeof(me)); seen_print(r->o.heads, r->o.nheads, false, heads, sizeof(heads));
	g_rowsAll++; g_st.rows++;
	g_env.note("suckle_probe_offer_end,%s,ms=%u,why=%s,min_mouth_px=%d,heads=[%s],full_then=%d", me, now - r->o.start, why, r->o.minMouth, heads, r->o.fullStart);
}

static void offer_look(void *baby, Rec *r, int hg, int hp, unsigned now)
{
	void *b; int mouth, room, state, pose, full; unsigned key = 2166136261u; const char *ev = NULL;
	if (g_cursorBottle && !still_listed(g_cursorBottle)) g_cursorBottle = NULL;
	b = g_cursorBottle;
	if (!b) { if (r && r->o.open) offer_end(baby, r, now, "away"); return; }
	room = in_room(baby);
	mouth = room == 0 ? -1 : mouth_px(b, baby);
	if (mouth < 0 || mouth > g_env.offerPx) { if (r && r->o.open) offer_end(baby, r, now, "away"); return; }
	if (!r) r = rec_of(baby, true);
	state = AT(baby, g_env.offState, int); pose = AT(baby, g_env.offPose, int); full = fullness(baby);
	if (!r->o.open || r->o.bottle != b) {
		if (r->o.open) offer_end(baby, r, now, "away");
		memset(&r->o, 0, sizeof(r->o));
		r->o.open = true; r->o.start = now; r->o.bottle = b; r->o.minMouth = mouth; r->o.fullStart = full;
		g_st.offers++; ev = "start";
	}
	if (mouth < r->o.minMouth) r->o.minMouth = mouth;
	seen_add(r->o.heads, &r->o.nheads, hg);
	key = mix(key, hg); key = mix(key, hp); key = mix(key, state); key = mix(key, pose == g_env.poseNeed); key = mix(key, pose); key = mix(key, mouth_bucket(mouth));
	if (!ev) {
		if (key != r->o.key) ev = "change";
		else if (now - r->o.lastRow >= g_env.heartbeatMs) ev = "beat";
	}
	r->o.key = key;
	if (!ev || !may_write(&r->o.rows)) return;
	r->o.lastRow = now;
	{
		char me[40], bt[96];
		guid_hex(baby, me, sizeof(me)); describe(b, bt, sizeof(bt));
		g_env.note("suckle_probe_offer,%s,ev=%s,ms=%u,bottle=[%s],mouth_px=%d,head=%d:%s:%d,state=%d,pose=0x%X,pose_ok=%d,full=%d,in_room=%d",
		           me, ev, now - r->o.start, bt, mouth, hg, goal_name(hg), hp, state, pose, pose == g_env.poseNeed ? 1 : 0, full, room);
	}
}

static void tick_body(void *baby, int gid, unsigned now)
{
	Rec *r = rec_of(baby, false); char *q; int cap, at, hg = -1, hp = 0;
	q = queue_of(baby, &cap);
	if (q && goal_at(q, 0) != -1) { hg = goal_at(q, 0); hp = AT(place_of(q, 0), g_env.offTokPriority, int); }
	at = q ? find_goal(q, cap, gid) : -1;
	if (at >= 0) {
		if (r && r->o.open) offer_end(baby, r, now, "goal");
		if (!r) r = rec_of(baby, true);
		watch(baby, r, place_of(q, at), at, hg, hp, now);
		return;
	}
	if (r && r->e.open) episode_end(baby, r, now, hg, hp, 0);
	scan_cursor_bottle(now);
	offer_look(baby, r, hg, hp, now);
}

void suckleprobe_tick(void *baby)
{
	int gid; unsigned now;
	if (!g_on || !baby) return;
	gid = g_env.goalSuckle();
	if (gid < 0) return;
	now = now_ms();
	__try { tick_body(baby, gid, now); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}

void suckleprobe_reach(void *baby, void *target, int flag, bool answer, bool ours)
{
	Rec *r;
	(void)flag; (void)ours;
	if (!g_on || !baby || !target) return;
	__try {
		r = rec_of(baby, false);
		if (!r || !r->e.open || r->e.bottle != target) return;
		r->e.lastReach = answer ? 1 : 0;
		if (answer) { r->e.reachYes++; g_st.reachYes++; } else { r->e.reachNo++; g_st.reachNo++; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}

static bool bad(char *why, unsigned cap, const char *what)
{
	if (why && cap) { _snprintf(why, cap, "%s", what); why[cap - 1] = 0; }
	return false;
}

bool suckleprobe_install(const SuckleProbeEnv &env, char *why, unsigned whyCap)
{
	if (!env.offGoalManager || !env.offGoals || !env.offGoalCount || !env.tokSize || !env.offTokGoal || !env.offTokPriority || !env.offTokStatus || !env.offTokPlan ||
	    !env.offPlanState || !env.offPlanStep)
		return bad(why, whyCap, "a goal-queue offset is missing");
	if (!env.offPlanSprite || !env.offPlanRuns || !env.offPose || env.poseNeed <= 0 || env.mouthPx <= 0 || env.runsAsk <= 0)
		return bad(why, whyCap, "a number of the suckle plan's (suckleprobe_pins.h) is missing");
	if (!env.offState || !env.offGuid || !env.offLocoTarget || !env.offLocoReach || !env.slotGrabbing || !env.slotMouth || !env.slotGetRect || !env.slotBio)
		return bad(why, whyCap, "a baby offset or a slot is missing");
	if (!env.goalSuckle || !env.isBottle || !env.cursorCell || !env.emptyCell)
		return bad(why, whyCap, "the suckle goal's id, the bottle test, the cursor or the empty sprite is missing");
	if (env.offTokPlan + env.offPlanStep + 4 > env.tokSize || env.offTokPlan + env.offPlanRuns + 4 > env.tokSize || env.offTokPlan + env.offPlanSprite + 4 > env.tokSize)
		return bad(why, whyCap, "the plan token's fields would be read past the goal token");
	g_env = env;
	if (!g_env.heartbeatMs) g_env.heartbeatMs = 1000;
	if (g_env.offerPx <= 0) g_env.offerPx = 150;
	if (!g_env.rowsEpisode) g_env.rowsEpisode = 240;
	if (!g_env.rowsSession) g_env.rowsSession = 6000;
	if (!g_env.scanMs) g_env.scanMs = 250;
	memset(g_rec, 0, sizeof(g_rec)); memset(&g_st, 0, sizeof(g_st));
	g_rowsAll = 0; g_clockUse = 0; g_cursorBottle = NULL; g_scanAt = 0; g_scanned = false;
	g_on = true;
	return true;
}

bool suckleprobe_live(void) { return g_on; }

void suckleprobe_stats(SuckleProbeStats *s) { if (s) *s = g_st; }

void suckleprobe_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap, "%u suckle goals seen (%u reached the drink, %u ended), %u cursor-bottle offers with no suckle goal (%u became one), slot 429 for the bottle: %u yes / %u no, "
	          "%u rows (%u kept back by the caps), %u faults",
	          g_st.episodes, g_st.drank, g_st.ended, g_st.offers, g_st.offersToGoal, g_st.reachYes, g_st.reachNo, g_st.rows, g_st.capped, g_st.faults);
	out[cap - 1] = 0;
}

void suckleprobe_remove(void)
{
	g_on = false;
	memset(g_rec, 0, sizeof(g_rec)); memset(&g_st, 0, sizeof(g_st));
	g_rowsAll = 0; g_cursorBottle = NULL; g_scanned = false;
}
