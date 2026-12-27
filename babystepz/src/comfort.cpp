#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "comfort.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void       *(__fastcall *FnThis)(void *self, void *edx);
typedef int         (__fastcall *FnInt0)(void *self, void *edx);
typedef int         (__fastcall *FnInt1)(void *self, void *edx, int a);
typedef void        (__fastcall *FnVoid1)(void *self, void *edx, int a);
typedef bool        (__fastcall *FnBool0)(void *self, void *edx);
typedef bool        (__fastcall *FnBoolP)(void *self, void *edx, void *a);
typedef void        (__fastcall *FnAdd)(void *gm, void *edx, const void *tok);
typedef int         (__fastcall *FnAddEmo)(void *em, void *edx, const void *tok);
typedef const int  *(__fastcall *FnRect)(void *self, void *edx);

#define MAX_REC      16
#define MAX_COOL     32
#define MAX_CAND     8
#define CAP_MAX      64
#define MAX_FAULTS   3
#define NOTE_CAP     400
#define FORCE_RETRY_MS 1000u
#define HAND_KEEP_MS 20000u
#define ACCEPT_WAIT_MS 5000u
#define TOKBUF       0x200
#define PRI_NEED     99

#define ADJ_KIND        2
#define ADJ_SIZE        8
#define ADJ_EDIBLE      12
#define ADJ_COMFORTING  29
#define KIND_FLYING     5
#define KIND_MOVING     12

enum { TK_NONE, TK_COMFORT, TK_GIFT, TK_VISIT, TK_SELF };
static const char *const TRIP[] = { "none", "comfort", "gift", "visit", "self" };
enum { NG_NOREAD, NG_STAGE, NG_AREA, NG_HOST, NG_HELD, NG_ASLEEP, NG_HANDS, NG_TRIP, NG_BUSY, NG_GAP, NG_COUNT };
static const char *const NGATE[] = { "no_nurturing", "stage", "area", "in_host", "held", "asleep", "hands_full", "trip_queued", "busy", "gap" };
enum { PICK_COMFORT, PICK_FAVORITE };

struct Rec {
	bool     used;
	void    *baby;
	unsigned char guid[16];
	unsigned lru;
	unsigned lastLook, lastTry;
	int      trip;
	void    *recv, *toy;
	unsigned tripAt;
	bool     delivered, needyTrip;
	bool     inSpell;
	int      spellToys;
	bool     acceptDue;
	void    *acceptToy, *acceptGiver;
	unsigned acceptAt;
	unsigned sadAt;
	void    *handRecv;
	bool     handCry, handDis;
	unsigned handAt;
	unsigned forceLook;
};
struct Cool { void *giver, *recv; unsigned until; };
struct Cand { void *s; int w, raw; bool cry; };

static ComfortEnv   g_env;
static ComfortStats g_st;
static bool         g_installed, g_live;
static Rec          g_rec[MAX_REC];
static Cool         g_cool[MAX_COOL];
static unsigned     g_lru, g_notes, g_forceAt;
static bool         g_forcePending;
static char         g_forceWhy[200];
static unsigned char g_freeCache[256];

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void fault(const char *where, unsigned code)
{
	g_st.faults++;
	if (g_env.log) g_env.log("nurturing (comfort): exception 0x%08X in %s (%u so far)", code, where, g_st.faults);
	if (g_env.note) g_env.note("fault,,piece=comfort,where=%s,code=%08X", where, code);
	if (g_st.faults >= MAX_FAULTS && g_live) {
		g_live = false;
		if (g_env.log) g_env.log("nurturing (comfort): %u faults; the Bring's ending, the starters, the visit, the sad eyes and self-comfort are OFF for the rest of this session (no goal of the game's is touched)", g_st.faults);
	}
}

static bool note_ok(void) { g_notes++; return g_env.note && (g_notes <= NOTE_CAP || (g_notes % 50) == 0); }

static void who(void *s, char *out, unsigned cap)
{
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	if (g_env.describe) { g_env.describe(s, out, cap); return; }
	_snprintf(out, cap, "%p", s); out[cap - 1] = 0;
}

int comfort_rate(const int rate[CF_RATE_POINTS], int n)
{
	int i, f;
	if (n < 0 || n > 100) return rate[2];
	i = n / 25; if (i >= CF_RATE_POINTS - 1) return rate[CF_RATE_POINTS - 1];
	f = n - i * 25;
	return rate[i] + (rate[i + 1] - rate[i]) * f / 25;
}

int comfort_like_weight(const int likePct[CF_LIKE_POINTS], int liking)
{
	static const int at[CF_LIKE_POINTS] = { 26, 50, 75, 100 };
	int i;
	if (liking < 0) liking = 50;
	if (liking > 100) liking = 100;
	if (liking < at[0]) return 0;
	for (i = 0; i < CF_LIKE_POINTS - 1; i++)
		if (liking <= at[i + 1]) return likePct[i] + (likePct[i + 1] - likePct[i]) * (liking - at[i]) / (at[i + 1] - at[i]);
	return likePct[CF_LIKE_POINTS - 1];
}

int comfort_goal_factor(int attitude, int floorPct)
{
	int pct;
	if (attitude < 0) return 100;
	if (attitude > 100) attitude = 100;
	pct = attitude * 2;
	return pct < floorPct ? floorPct : pct;
}

int comfort_gift_chance(int n, int rate75, int rate100, int checkS)
{
	long long perHour;
	if (n <= 50 || n > 100 || checkS <= 0) return 0;
	if (n <= 75) perHour = (long long)rate75 * (n - 50) / 25;
	else         perHour = rate75 + (long long)(rate100 - rate75) * (n - 75) / 25;
	return (int)((perHour * checkS + 18) / 36);
}

int comfort_giver_happy(int n, bool scaled)
{
	int v;
	if (!scaled || n < 0 || n > 100) return 50;
	v = 50 + (n - 50) / 2;
	return v > 75 ? 75 : (v < 1 ? 1 : v);
}

static void *empty_sprite(void) { return g_env.emptyCell ? *g_env.emptyCell : NULL; }
static bool  is_real(const void *s) { return s && !(g_env.emptyCell && s == *g_env.emptyCell) && !(g_env.cursorCell && s == *g_env.cursorCell); }

static bool on_list(const void *s)
{
	const char *vec = (const char *)g_env.fastList; void **data; int n, i;
	if (!s || !vec) return false;
	data = *(void ***)vec; n = *(const int *)(vec + 4);
	if (!data || n <= 0 || n > 4096) return false;
	for (i = 0; i < n; i++) if (data[i] == s) return true;
	return false;
}

static void *here_area(void)   { return g_env.herePtr ? *g_env.herePtr : NULL; }
static bool  in_view(void *s)  { void *h = here_area(); return h && ((FnThis)g_env.fnInHostArea)(s, 0) == h; }
static bool  hosted(void *s)   { return ((FnThis)g_env.fnInHostAlpo)(s, 0) != NULL; }
static bool  lifted(void *b)   { return AT(b, g_env.offHeldByHand, unsigned char) != 0 || AT(b, g_env.offState, int) == g_env.stateHeld; }
static bool  asleep(void *b)   { return ((FnBool0)(*(void ***)b)[g_env.vslotAsleep])(b, 0); }
static void *holding(void *b)  { void *h = AT(b, g_env.offShift, void *); return is_real(h) ? h : NULL; }
static int   stage(void *b)    { return ((FnInt1)(*(void ***)b)[g_env.vslotStage])(b, 0, (int)g_env.skillWalk); }
static int   adj(void *s, int a) { return ((FnInt1)(*(void ***)s)[g_env.vslotGetAdj])(s, 0, a); }
static bool  crying(void *b)   { return AT(b, g_env.offCryStage, int) != -1; }
static bool  favorite(void *b, void *s) { return ((FnBoolP)(*(void ***)b)[g_env.vslotFavorite])(b, 0, s); }
static void *grabber(void *s)  { return ((FnThis)(*(void ***)s)[g_env.vslotGrabbing])(s, 0); }

static bool needy(void *b)
{
	MoodParts mp;
	if (!g_env.moodOf) return false;
	memset(&mp, 0, sizeof(mp));
	return g_env.moodOf(b, false, &mp) && mp.needy;
}
static bool distressed(void *b, bool *cry) { *cry = crying(b); return *cry || needy(b); }

static void rect_copy(void *s, int out[4]) { const int *r = ((FnRect)(*(void ***)s)[g_env.vslotGetRect])(s, 0); memcpy(out, r, sizeof(int) * 4); }
static int rect_gap(const int *a, const int *b)
{
	int g = 0, d;
	d = a[0] - b[2]; if (d > g) g = d;
	d = b[0] - a[2]; if (d > g) g = d;
	d = a[1] - b[3]; if (d > g) g = d;
	d = b[1] - a[3]; if (d > g) g = d;
	return g;
}
static long long dist2(const int *a, const int *b)
{
	long long dx = ((long long)a[0] + a[2]) / 2 - ((long long)b[0] + b[2]) / 2, dy = ((long long)a[1] + a[3]) / 2 - ((long long)b[1] + b[3]) / 2;
	return dx * dx + dy * dy;
}

static Rec *rec_of(void *baby, bool create)
{
	int i, freeAt = -1, oldest = 0; const unsigned char *g = (const unsigned char *)baby + g_env.offGuid;
	for (i = 0; i < MAX_REC; i++) {
		if (!g_rec[i].used) { if (freeAt < 0) freeAt = i; continue; }
		if (g_rec[i].baby == baby) {
			if (memcmp(g_rec[i].guid, g, 16)) { memset(&g_rec[i], 0, sizeof(Rec)); g_rec[i].used = true; g_rec[i].baby = baby; memcpy(g_rec[i].guid, g, 16); }
			g_rec[i].lru = ++g_lru;
			return &g_rec[i];
		}
		if (g_rec[i].lru < g_rec[oldest].lru) oldest = i;
	}
	if (!create) return NULL;
	i = freeAt >= 0 ? freeAt : oldest;
	memset(&g_rec[i], 0, sizeof(Rec));
	g_rec[i].used = true; g_rec[i].baby = baby; memcpy(g_rec[i].guid, g, 16); g_rec[i].lru = ++g_lru;
	return &g_rec[i];
}

static bool claimed(void *recv, void *byOther)
{
	int i;
	for (i = 0; i < MAX_REC; i++)
		if (g_rec[i].used && g_rec[i].baby != byOther && g_rec[i].trip != TK_NONE && g_rec[i].trip != TK_SELF && g_rec[i].recv == recv) return true;
	return false;
}

static bool cool_ok(void *giver, void *recv, unsigned now)
{
	int i;
	for (i = 0; i < MAX_COOL; i++)
		if (g_cool[i].giver == giver && g_cool[i].recv == recv && (int)(g_cool[i].until - now) > 0) return false;
	return true;
}
static void cool_set(void *giver, void *recv, unsigned now, int secs)
{
	int i, at = -1;
	for (i = 0; i < MAX_COOL; i++) if (g_cool[i].giver == giver && g_cool[i].recv == recv) { at = i; break; }
	if (at < 0) for (i = 0; i < MAX_COOL; i++) if (!g_cool[i].giver || (int)(g_cool[i].until - now) <= 0) { at = i; break; }
	if (at < 0) { at = 0; for (i = 1; i < MAX_COOL; i++) if ((int)(g_cool[i].until - g_cool[at].until) < 0) at = i; }
	g_cool[at].giver = giver; g_cool[at].recv = recv; g_cool[at].until = now + (unsigned)secs * 1000u;
}

static char *queue_of(void *baby, void **gmOut, int *cap)
{
	void *gm = AT(baby, g_env.offGoalManager, void *); char *q; int c;
	*cap = 0; if (gmOut) *gmOut = gm;
	if (!gm) return NULL;
	q = AT(gm, g_env.offGoals, char *); c = AT(gm, g_env.offGoalCount, int);
	if (!q || c < 1) return NULL;
	*cap = c > CAP_MAX ? CAP_MAX : c;
	return q;
}
static char *place(char *q, int i) { return q + (unsigned)i * g_env.tokSize; }
static int   goal_of(const char *t) { return AT(t, g_env.offTokGoal, int); }

static char *find_tok(void *baby, int goal, void *s1, void *s2)
{
	char *q, *t; int cap, i, g;
	q = queue_of(baby, NULL, &cap);
	for (i = 0; q && i < cap; i++) {
		t = place(q, i); g = goal_of(t);
		if (g == -1) break;
		if (g != goal) continue;
		if (s1 && AT(t, g_env.offTokSprite1, void *) != s1) continue;
		if (s2 && AT(t, g_env.offTokSprite2, void *) != s2) continue;
		return t;
	}
	return NULL;
}

static bool has_fetch_trip(void *baby)
{
	char *q; int cap, i;
	q = queue_of(baby, NULL, &cap);
	for (i = 0; q && i < cap; i++) {
		if (goal_of(place(q, i)) == -1) break;
		if (AT(place(q, i), g_env.offTokMark, int) == g_env.fetchMark) return true;
	}
	return false;
}

static void head_of(void *baby, int *hg, int *hp)
{
	char *q; int cap;
	*hg = -1; *hp = 0;
	q = queue_of(baby, NULL, &cap);
	if (q && goal_of(q) != -1) { *hg = goal_of(q); *hp = AT(q, g_env.offTokPriority, int); }
}

static bool name_in_list(const char *name, const char *list)
{
	unsigned n = (unsigned)strlen(name); const char *p = list;
	if (!n) return false;
	while (*p) {
		const char *e = p; unsigned len;
		while (*e && *e != ',') e++;
		len = (unsigned)(e - p);
		while (len && (*p == ' ' || *p == '\t')) { p++; len--; }
		while (len && (p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
		if (len == n && _strnicmp(p, name, n) == 0) return true;
		p = *e ? e + 1 : e;
	}
	return false;
}
static bool names_mode(void) { return g_env.goalName != NULL && g_env.freeGoals != NULL; }
static bool goal_is_free(int g)
{
	const char *n; bool f;
	if (!names_mode() || g < 0) return false;
	if (g < (int)sizeof(g_freeCache) && g_freeCache[g]) return g_freeCache[g] == 1;
	n = g_env.goalName(g); f = n && name_in_list(n, g_env.freeGoals);
	if (g < (int)sizeof(g_freeCache)) g_freeCache[g] = f ? 1 : 2;
	return f;
}
static bool head_blocks(int hg, int hp)
{
	if (hg == -1) return false;
	if (hp >= g_env.busyPriority) return true;
	if (names_mode()) return !goal_is_free(hg);
	return false;
}
static int raised_priority(int base, int hg, int hp)
{
	int p = base, top = g_env.busyPriority > base ? g_env.busyPriority : base;
	if (hg != -1 && goal_is_free(hg) && hp >= p) p = hp + 1;
	return p > top ? top : p;
}

static bool key_in_front(bool forced) { return forced && g_env.forcePriority > 0; }
static bool trip_blocked(bool forced, int hg, int hp) { return key_in_front(forced) ? hg != -1 && hp > g_env.forcePriority : head_blocks(hg, hp); }
static int  trip_priority(bool forced, int hg, int hp) { return key_in_front(forced) ? g_env.forcePriority : raised_priority(g_env.tripPriority, hg, hp); }

static bool add_goal(void *baby, int goal, int pri, void *s1, void *s2, int a, int b, int c)
{
	__declspec(align(8)) unsigned char buf[TOKBUF];
	void *gm = NULL; int cap; bool linked = false, in = false;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = goal;
		AT(buf, g_env.offTokPriority, int) = pri;
		AT(buf, g_env.offTokA, int) = a; AT(buf, g_env.offTokB, int) = b; AT(buf, g_env.offTokC, int) = c;
		linked = g_env.linkAssign((char *)buf + g_env.offTokLink1, s1 ? s1 : empty_sprite()) &&
		         g_env.linkAssign((char *)buf + g_env.offTokLink2, s2 ? s2 : empty_sprite());
		if (linked) {
			queue_of(baby, &gm, &cap);
			if (gm) ((FnAdd)g_env.fnAddGoal)(gm, 0, buf);
			in = find_tok(baby, goal, s1, s2) != NULL;
		}
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	return in;
}

static bool happy(void *b, int strength)
{
	__declspec(align(8)) unsigned char buf[TOKBUF];
	void *em; bool done = false;
	if (strength <= 0) return false;
	if (strength > 75) strength = 75;
	em = AT(b, g_env.offEmotions, void *);
	if (!em) { g_st.happyFailed++; return false; }
	((FnThis)g_env.fnEmoCtor)(buf, 0);
	__try {
		AT(buf, g_env.offEmoType, int) = g_env.happyType;
		if (g_env.linkAssign((char *)buf + g_env.offEmoLink1, empty_sprite()) && g_env.linkAssign((char *)buf + g_env.offEmoLink2, empty_sprite())) {
			AT(buf, g_env.offEmoPriority, int) = g_env.happyPriority;
			AT(buf, g_env.offEmoStrength, int) = strength;
			AT(buf, g_env.offEmoLifetime, int) = g_env.happyLifetime;
			AT(buf, g_env.offEmoDecay, int) = g_env.happyDecay;
			AT(buf, g_env.offEmoFlag, unsigned char) = (unsigned char)g_env.happyFlag;
			((FnAddEmo)(*(void ***)em)[g_env.emSlotAdd])(em, 0, buf);
			done = true;
		}
	}
	__finally { ((FnThis)g_env.fnEmoDtor)(buf, 0); }
	if (done) g_st.happy++; else g_st.happyFailed++;
	return done;
}

static void soothe(void *b, int n)    { if (n > 0) { ((FnVoid1)(*(void ***)b)[g_env.vslotSoothe])(b, 0, n); g_st.soothed++; } }
static void eyes_sad(void *b)         { ((FnVoid1)(*(void ***)b)[g_env.vslotEyesSad])(b, 0, g_env.sadEyesW); g_st.eyesSad++; }
static void eyes_normal(void *b)      { int t = ((FnInt0)(*(void ***)b)[g_env.vslotTired])(b, 0); ((FnVoid1)(*(void ***)b)[g_env.vslotEyesNormal])(b, 0, t); g_st.eyesRestored++; }

static int step_like(void *learner, void *target, int step, const char *why)
{
	int raw = -1; bool dis = false, gr = false;
	if (step <= 0 || !g_env.stepBy) return 0;
	if (g_env.pairView && g_env.pairView(learner, target, &raw, &dis, &gr) && raw >= 0 && raw <= 50) step = step * g_env.lowLikeMult / 100;
	if (g_env.stepBy(learner, target, step, why)) { g_st.steps++; return step; }
	return 0;
}

static bool at_peace(void *giver, void *recv, int *rawAB)
{
	int raw = -1; bool dis = false, gr = false;
	if (!g_env.pairView(giver, recv, &raw, &dis, &gr)) { if (rawAB) *rawAB = -1; return true; }
	if (rawAB) *rawAB = raw;
	return !dis && !gr;
}

static void *pick_toy(void *recv, void *from, int mode, bool nearRule, bool *atHand, int *tierOut)
{
	const char *vec = (const char *)g_env.fastList; void **data; int n, i, want = -1, recvRect[4], fromRect[4], r[4];
	void *best = NULL; int bestTier = 0, bestComf = -1000, bestDoll = 0; long long bestD = 0;
	*atHand = false; if (tierOut) *tierOut = 0;
	if (!vec) return NULL;
	data = *(void ***)vec; n = *(const int *)(vec + 4);
	if (!data || n <= 0 || n > 4096) return NULL;
	if (mode == PICK_COMFORT && crying(recv)) want = AT(recv, g_env.offCryConcept, int);
	rect_copy(recv, recvRect); rect_copy(from, fromRect);
	for (i = 0; i < n; i++) {
		void *s = data[i]; int tier = 0, comf, kind, doll = 0; long long d;
		if (!is_real(s) || s == recv || s == from || g_env.isBaby(s)) continue;
		if (!in_view(s) || hosted(s) || is_real(grabber(s))) continue;
		if (adj(s, ADJ_SIZE) >= 100 || adj(s, ADJ_EDIBLE) > 0) continue;
		kind = adj(s, ADJ_KIND);
		if (kind == KIND_MOVING || kind == KIND_FLYING) continue;
		comf = adj(s, ADJ_COMFORTING);
		if (mode == PICK_COMFORT && want >= 0 && AT(s, g_env.offConcept, int) == want) tier = 3;
		else if (favorite(recv, s)) tier = 2;
		else if (mode == PICK_COMFORT && comf >= g_env.comfortMin) tier = 1;
		if (!tier) continue;
		rect_copy(s, r);
		if (nearRule && rect_gap(r, recvRect) <= g_env.reachPx) { *atHand = true; return NULL; }
		if (g_env.isDoll) doll = g_env.isDoll(s) > 0 ? 1 : 0;
		d = dist2(r, fromRect);
		if (best && (tier < bestTier || (tier == bestTier && (comf < bestComf || (comf == bestComf && (doll < bestDoll || (doll == bestDoll && d >= bestD))))))) continue;
		best = s; bestTier = tier; bestComf = comf; bestDoll = doll; bestD = d;
	}
	if (tierOut) *tierOut = bestTier;
	return best;
}

static void *bring_toy(void *giver)
{
	char *q; int cap; void *s;
	q = queue_of(giver, NULL, &cap);
	if (q && goal_of(q) == g_env.goalBring) {
		s = AT(q, g_env.offPlanSprite1, void *); if (is_real(s)) return s;
		s = AT(q, g_env.offTokSprite1, void *);  if (is_real(s)) return s;
	}
	return holding(giver);
}

static void close_trip(void *baby, Rec *r, unsigned now, bool ok, const char *why)
{
	char me[96], to[96];
	if (r->trip == TK_NONE) return;
	if (r->trip != TK_SELF) cool_set(baby, r->recv, now, ok ? g_env.pairCooldownS : g_env.pairFailS);
	if (ok) g_st.delivered++; else g_st.failed++;
	if (note_ok()) { who(baby, me, sizeof(me)); who(r->recv, to, sizeof(to)); g_env.note("comfort_end,%s,kind=%s,to=[%s],secs=%u,outcome=%s", me, TRIP[r->trip], to, (now - r->tripAt) / 1000u, why); }
	r->trip = TK_NONE; r->recv = r->toy = NULL; r->delivered = r->needyTrip = false;
}

static bool open_trip(void *baby, Rec *r, unsigned now, int kind, void *recv, void *toy, int pri, int chance, bool forced, int hg, int hp)
{
	bool in; char me[96], to[96], ty[96]; Rec *rr;
	r->trip = kind; r->recv = recv; r->toy = toy; r->tripAt = now; r->delivered = false; r->lastTry = now;
	r->needyTrip = kind == TK_COMFORT && !crying(recv);
	if (kind == TK_VISIT)     in = add_goal(baby, g_env.goalFace, pri, NULL, recv, g_env.visitScript, g_env.visitB, -1);
	else if (kind == TK_SELF) in = add_goal(baby, g_env.goalPlay, pri, toy, NULL, 1, -1, -1);
	else                      in = add_goal(baby, g_env.goalBring, pri, toy, recv, -1, -1, -1);
	if (in) {
		if (kind == TK_COMFORT) g_st.tripsComfort++; else if (kind == TK_GIFT) g_st.tripsGift++; else if (kind == TK_VISIT) g_st.tripsVisit++; else g_st.tripsSelf++;
		if (r->needyTrip && (rr = rec_of(recv, true)) != NULL) { rr->inSpell = true; rr->spellToys++; }
	}
	else g_st.tripsRefused++;
	if (note_ok()) {
		who(baby, me, sizeof(me)); who(recv, to, sizeof(to)); who(toy, ty, sizeof(ty));
		g_env.note("comfort_trip,%s,kind=%s,to=[%s],toy=[%s],priority=%d,head_goal=%d,head_priority=%d,chance=%d,forced=%d,outcome=%s",
		           me, TRIP[kind], to, ty, pri, hg, hp, chance, forced ? 1 : 0, in ? "added" : "refused_by_game");
	}
	if (!in) {
		if (kind != TK_SELF) cool_set(baby, recv, now, g_env.pairFailS);
		r->trip = TK_NONE; r->recv = r->toy = NULL; r->needyTrip = false;
	}
	return in;
}

static void carry_first(void *baby, Rec *r)
{
	char *q, me[96], ty[96]; int cap, was; void *h;
	q = queue_of(baby, NULL, &cap);
	if (!q || goal_of(q) != g_env.goalBring || AT(q, g_env.offTokSprite2, void *) != r->recv) return;
	was = AT(q, g_env.offTokPriority, int); h = holding(baby);
	if (was >= g_env.carryPriority || !h || (r->toy && h != r->toy)) return;
	AT(q, g_env.offTokPriority, int) = g_env.carryPriority;
	g_st.carries++;
	if (note_ok()) { who(baby, me, sizeof(me)); who(h, ty, sizeof(ty)); g_env.note("comfort_carry,%s,toy=[%s],priority_was=%d,priority=%d", me, ty, was, g_env.carryPriority); }
}

static void follow_trip(void *baby, Rec *r, unsigned now)
{
	char *t;
	if (r->trip == TK_NONE) return;
	if (!on_list(r->recv) || (r->toy && !on_list(r->toy))) { close_trip(baby, r, now, false, "gone"); return; }
	if (r->trip == TK_SELF) {
		if (holding(baby) == r->toy) {
			if (crying(baby)) soothe(baby, g_env.selfSoothe);
			g_st.selfHad++;
			close_trip(baby, r, now, true, "in_her_hands");
			return;
		}
		t = find_tok(baby, g_env.goalPlay, r->toy, NULL);
	}
	else t = find_tok(baby, r->trip == TK_VISIT ? g_env.goalFace : g_env.goalBring, NULL, r->recv);
	if (t) {
		if ((int)(now - r->tripAt) >= g_env.giveUpS * 1000) {
			AT(t, g_env.offTokStatus, int) = (int)g_env.statusDelete;
			g_st.givenUp++;
			close_trip(baby, r, now, false, "given_up");
		}
		else carry_first(baby, r);
		return;
	}
	close_trip(baby, r, now, r->delivered, r->delivered ? "delivered" : "ended_without_delivery");
}

static bool recv_ok(void *giver, void *s, unsigned now, bool forced, bool distressOnly, Cand *c)
{
	bool cry, dis; int raw = -1; Rec *rr;
	if (!in_view(s) || hosted(s) || lifted(s) || asleep(s) || holding(s)) return false;
	dis = distressed(s, &cry);
	if (distressOnly != dis) return false;
	if (claimed(s, giver)) return false;
	if (!forced && !cool_ok(giver, s, now)) return false;
	if (!at_peace(giver, s, &raw)) return false;
	if (distressOnly && !cry && (rr = rec_of(s, false)) != NULL && rr->inSpell && rr->spellToys >= g_env.needyMax) return false;
	c->s = s; c->raw = raw; c->cry = cry; c->w = comfort_like_weight(g_env.likePct, raw);
	return c->w > 0 || forced;
}

static int collect(void *giver, unsigned now, bool forced, bool distressOnly, Cand *out, int max)
{
	const char *vec = (const char *)g_env.fastList; void **data; int n, i, k = 0, j; Cand c, t;
	data = *(void ***)vec; n = *(const int *)(vec + 4);
	if (!data || n <= 0 || n > 4096) return 0;
	for (i = 0; i < n && k < max; i++) {
		void *s = data[i];
		if (!is_real(s) || s == giver || !g_env.isBaby(s)) continue;
		if (recv_ok(giver, s, now, forced, distressOnly, &c)) out[k++] = c;
	}
	for (i = 1; i < k; i++) for (j = i; j > 0 && out[j].w > out[j - 1].w; j--) { t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
	g_st.candidates += (unsigned)k;
	return k;
}

static int goal_factor(void *giver)
{
	return comfort_goal_factor(g_env.goalAttitude ? g_env.goalAttitude(giver, g_env.goalBring) : -1, g_env.goalPrefFloor);
}

static bool nurturer_ok(void *b, Rec *r, unsigned now, bool forced, int *n, int *hg, int *hp, int *why)
{
	*why = NG_NOREAD; *n = g_env.nurturing(b);
	if (*n < 0 || *n > 100) return false;
	*why = NG_STAGE;  if (stage(b) < g_env.minStage) return false;
	*why = NG_AREA;   if (!in_view(b)) return false;
	*why = NG_HOST;   if (hosted(b)) return false;
	*why = NG_HELD;   if (lifted(b)) return false;
	*why = NG_ASLEEP; if (asleep(b)) return false;
	*why = NG_HANDS;  if (holding(b)) return false;
	*why = NG_TRIP;   if (r->trip != TK_NONE || find_tok(b, g_env.goalBring, NULL, NULL) || has_fetch_trip(b)) return false;
	head_of(b, hg, hp);
	*why = NG_BUSY;   if (trip_blocked(forced, *hg, *hp)) return false;
	*why = NG_GAP;    if (!forced && r->lastTry && (int)(now - r->lastTry) < g_env.gapS * 1000) return false;
	return true;
}

static long long roll_chance(int rate, int w, int share, int factor) { return (long long)rate * w / 100 * share / 100 * factor / 100; }

static bool distress_look(void *giver, Rec *r, unsigned now, int n, int hg, int hp, bool forced)
{
	Cand c[MAX_CAND]; int k, i, rate, factor, tier = 0; long long chance; bool atHand = false; void *toy;
	k = collect(giver, now, forced, true, c, MAX_CAND);
	if (!k) return false;
	rate = comfort_rate(g_env.rate, n); factor = goal_factor(giver);
	for (i = 0; i < k; i++) {
		chance = roll_chance(rate, c[i].w, c[i].cry ? 100 : g_env.needyShare, factor);
		g_st.rolled++;
		if (!forced && (long long)(g_env.random() % 10000u) >= chance) continue;
		g_st.rollsWon++;
		toy = g_env.comfort ? pick_toy(c[i].s, giver, PICK_COMFORT, true, &atHand, &tier) : NULL;
		if (atHand) continue;
		if (toy) { open_trip(giver, r, now, TK_COMFORT, c[i].s, toy, trip_priority(forced, hg, hp), (int)chance, forced, hg, hp); return true; }
		g_st.noToy++;
		if (g_env.isInfant && g_env.isInfant(c[i].s)) { g_st.infantNoVisit++; r->lastTry = now; return true; }
		if (g_env.visit && (forced || (int)(g_env.random() % 100u) < g_env.visitPct))
			open_trip(giver, r, now, TK_VISIT, c[i].s, NULL, trip_priority(forced, hg, hp), (int)chance, forced, hg, hp);
		else r->lastTry = now;
		return true;
	}
	return true;
}

static void gift_look(void *giver, Rec *r, unsigned now, int n, int hg, int hp, bool forced)
{
	Cand c[MAX_CAND]; int k, i, sum = 0, pick, base; long long chance; bool atHand = false; void *toy = NULL;
	k = collect(giver, now, forced, false, c, MAX_CAND);
	if (!k) { if (!forced || !g_forceWhy[0]) g_st.giftNoTarget++; return; }
	for (i = 0; i < k; i++) sum += c[i].w > 0 ? c[i].w : 1;
	pick = (int)(g_env.random() % (unsigned)sum);
	for (i = 0; i < k - 1; i++) { pick -= c[i].w > 0 ? c[i].w : 1; if (pick < 0) break; }
	base = comfort_gift_chance(n, g_env.calmRate75, g_env.calmRate100, g_env.checkS);
	chance = (long long)base * c[i].w / 100 * goal_factor(giver) / 100;
	g_st.rolled++;
	if (!forced && (long long)(g_env.random() % 10000u) >= chance) return;
	g_st.rollsWon++;
	if (g_env.calmGift) toy = pick_toy(c[i].s, giver, PICK_FAVORITE, false, &atHand, NULL);
	open_trip(giver, r, now, TK_GIFT, c[i].s, toy, trip_priority(forced, hg, hp), (int)chance, forced, hg, hp);
}

static void self_look(void *b, Rec *r, unsigned now, bool cry)
{
	int hg, hp, chance, tier = 0, pri; bool atHand = false; void *toy;
	if (r->trip != TK_NONE) return;
	if (r->lastTry && (int)(now - r->lastTry) < g_env.gapS * 1000) return;
	if (stage(b) < g_env.minStage || !in_view(b) || hosted(b) || lifted(b) || asleep(b) || holding(b)) return;
	if (find_tok(b, g_env.goalPlay, NULL, NULL) || has_fetch_trip(b)) return;
	head_of(b, &hg, &hp);
	pri = g_env.acceptPriority > g_env.busyPriority ? g_env.busyPriority : g_env.acceptPriority;
	if (hg != -1 && hp >= g_env.busyPriority) return;
	chance = g_env.selfPct * (cry ? 100 : g_env.needyShare) / 100;
	g_st.rolled++;
	if ((int)(g_env.random() % 10000u) >= chance) return;
	g_st.rollsWon++;
	toy = pick_toy(b, b, PICK_COMFORT, false, &atHand, &tier);
	r->lastTry = now;
	if (!toy) { g_st.noToy++; return; }
	open_trip(b, r, now, TK_SELF, b, toy, pri, chance, false, hg, hp);
}

static int  take_priority(void) { return g_env.takePriority ? g_env.takePriority : g_env.acceptPriority > g_env.busyPriority ? g_env.busyPriority : g_env.acceptPriority; }
static bool is_cry_goal(int g) { const char *n = g_env.goalName ? g_env.goalName(g) : NULL; return n && !strcmp(n, "cry"); }
static bool is_seek_goal(int g) { const char *n = g_env.goalName ? g_env.goalName(g) : NULL; return n && !strcmp(n, "wantAndSeekSprite"); }
static bool yields_to_a_hand(int g) { return is_cry_goal(g) || (g_env.seekYields && is_seek_goal(g)); }
static void accept_due(void *b, Rec *r, unsigned now)
{
	void *toy = r->acceptToy, *by; bool in = false; int pri, cap, hg, hp; char me[96], ty[96], *t, *q; const char *say;
	if (!toy || !on_list(toy)) { r->acceptDue = false; r->acceptToy = r->acceptGiver = NULL; g_st.acceptsRefused++; return; }
	by = grabber(toy);
	if (is_real(by) && by == r->acceptGiver && (int)(now - r->acceptAt) < (int)ACCEPT_WAIT_MS) return;
	r->acceptDue = false; r->acceptToy = r->acceptGiver = NULL;
	if (g_env.isInfant && g_env.isInfant(b)) { g_st.infantNoTake++; return; }
	if (by == b || holding(b) == toy) { g_st.acceptsHeld++; return; }
	if (!in_view(toy) || hosted(toy) || is_real(by) || holding(b) || asleep(b)) { g_st.acceptsRefused++; return; }
	pri = take_priority();
	head_of(b, &hg, &hp);
	if (pri == PRI_NEED && hp == PRI_NEED && !is_cry_goal(hg)) pri--;
	q = queue_of(b, NULL, &cap); t = find_tok(b, g_env.goalPlay, toy, NULL);
	if (t && AT(t, g_env.offTokPriority, int) >= pri) return;
	if (t && t == q && AT(t, g_env.offTokStatus, int) != (int)g_env.statusDelete) { AT(t, g_env.offTokPriority, int) = pri; g_st.acceptsRaised++; say = "raised"; }
	else {
		in = add_goal(b, g_env.goalPlay, pri, toy, NULL, 1, -1, -1);
		if (in) g_st.accepts++; else g_st.acceptsRefused++;
		say = in ? "added" : "refused_by_game";
	}
	if (note_ok()) { who(b, me, sizeof(me)); who(toy, ty, sizeof(ty)); g_env.note("comfort_accept,%s,toy=[%s],priority=%d,outcome=%s", me, ty, pri, say); }
}

static void force_why(void *giver, unsigned now, char *out, unsigned cap)
{
	const char *vec = (const char *)g_env.fastList, *w; void **data = *(void ***)vec; int i, n = *(const int *)(vec + 4), raw = -1; unsigned o = 0; bool cry; char nm[96]; Cand c;
	out[0] = 0;
	for (i = 0; data && i < n && n <= 4096 && o + 4 < cap; i++) {
		void *s = data[i];
		if (!is_real(s) || s == giver || !g_env.isBaby(s)) continue;
		if (!in_view(s)) w = "is in another room";
		else if (lifted(s)) w = "is held in the player's hand";
		else if (hosted(s)) w = "sits in something (a chair, a crib)";
		else if (asleep(s)) w = "is asleep";
		else if (holding(s)) w = "her hands are full";
		else if (!at_peace(giver, s, &raw)) w = "is somebody she dislikes or keeps a grudge against";
		else if (claimed(s, giver)) w = "another baby is on her way to her";
		else w = recv_ok(giver, s, now, true, distressed(s, &cry), &c) ? "has comfort within her reach already, or the game took no goal" : "has had enough toys for now";
		who(s, nm, sizeof(nm));
		_snprintf(out + o, cap - o - 1, "%s%s %s", o ? "; " : "", nm, w); out[cap - 1] = 0; o = (unsigned)strlen(out);
	}
	if (!o) { _snprintf(out, cap - 1, "there is no other baby"); out[cap - 1] = 0; }
}

static void tick_inner(void *b, unsigned now)
{
	Rec *r = rec_of(b, true); bool cry, dis, forced = false; int n, hg, hp, why;
	follow_trip(b, r, now);
	if (r->acceptDue) accept_due(b, r, now);
	if (r->sadAt && (int)(now - r->sadAt) >= g_env.sadEyesS * 1000) {
		r->sadAt = 0;
		if (!asleep(b) && !crying(b)) eyes_normal(b);
	}
	dis = distressed(b, &cry);
	if (!dis) { r->inSpell = false; r->spellToys = 0; }
	if (g_forcePending && (int)(now - g_forceAt) >= g_env.forceWaitS * 1000) {
		g_forcePending = false; g_st.forceLapsed++;
		if (g_env.log && g_forceWhy[0]) g_env.log("nurturing (comfort): the comfort key gave up after %d s: a baby could go, but there was nobody to give to (%s)", g_env.forceWaitS, g_forceWhy);
		else if (g_env.log) g_env.log("nurturing (comfort): the comfort key's forced look found no baby who could go in %d s (every baby failed a gate: asleep, held, busy, hands full, not in the viewed area, or a trip of hers is queued)", g_env.forceWaitS);
	}
	if (g_forcePending && !dis) {
		if (r->forceLook && now - r->forceLook < FORCE_RETRY_MS) return;
		r->forceLook = now ? now : 1; forced = true;
	}
	if (!forced && r->lastLook && (int)(now - r->lastLook) < g_env.checkS * 1000) return;
	r->lastLook = now;
	g_st.looks++;
	if (dis) { if (g_env.self) self_look(b, r, now, cry); return; }
	if (!g_env.comfort && !g_env.calmStart && !g_env.visit) return;
	if (!nurturer_ok(b, r, now, forced, &n, &hg, &hp, &why)) { g_st.nurturerGate[why]++; return; }
	if (!((g_env.comfort || g_env.visit) && distress_look(b, r, now, n, hg, hp, forced)) && g_env.calmStart && (n > 50 || forced)) gift_look(b, r, now, n, hg, hp, forced);
	if (!forced) return;
	if (r->trip != TK_NONE) { g_forcePending = false; g_st.forced++; return; }
	if (g_forceWhy[0]) return;
	force_why(b, now, g_forceWhy, sizeof(g_forceWhy)); g_st.forceWaited++;
	if (g_env.log) g_env.log("nurturing (comfort): the comfort key waits: she has nobody to give to yet (%s); up to %d s", g_forceWhy, g_env.forceWaitS);
	if (note_ok()) { char me[96]; who(b, me, sizeof(me)); g_env.note("comfort_key,%s,outcome=waiting,why=[%s],wait_s=%d", me, g_forceWhy, g_env.forceWaitS); }
}

void comfort_tick(void *baby)
{
	unsigned code = 0;
	if (!g_live || !baby) return;
	g_st.ticks++;
	__try { tick_inner(baby, g_env.nowMs()); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a baby's tick", code); }
}

void comfort_force(void)
{
	if (!g_live) { if (g_env.log && g_installed) g_env.log("nurturing (comfort): the comfort key does nothing: the part is off after a fault"); return; }
	int i;
	g_forcePending = true; g_forceAt = g_env.nowMs(); g_forceWhy[0] = 0;
	for (i = 0; i < MAX_REC; i++) g_rec[i].forceLook = 0;
	if (g_env.log) g_env.log("nurturing (comfort): comfort key: the next baby who can go and has somebody to give to (in %d s) comforts a baby in distress at 100%%, or, with nobody in distress, gives a calm gift at 100%%", g_env.forceWaitS);
}

static void bring_stamp(void *giver, void *recv, unsigned now)
{
	bool cry, cryNow, dis; int n, hr, hg, s1 = 0, s2 = 0; void *toy; Rec *rg, *rr; char me[96], to[96], ty[96];
	g_st.bringStamps++;
	rg = rec_of(giver, true);
	if (rg->trip != TK_NONE && rg->trip != TK_VISIT && rg->trip != TK_SELF && rg->recv == recv) rg->delivered = true;
	if (!at_peace(giver, recv, NULL)) { g_st.bringDisliked++; return; }
	dis = distressed(recv, &cry); cryNow = cry;
	if (rg->handRecv == recv && now - rg->handAt <= HAND_KEEP_MS) { cry = cry || rg->handCry; dis = dis || rg->handDis; }
	rg->handRecv = NULL;
	toy = rg->toy && rg->recv == recv && on_list(rg->toy) ? rg->toy : bring_toy(giver);
	n = g_env.nurturing(giver);
	hr = hg = 0;
	if (g_env.ending) {
		hr = dis ? g_env.happyDistress : g_env.happyRecipient;
		hg = comfort_giver_happy(n, g_env.happyGiverScaled);
		happy(recv, hr); happy(giver, hg);
		g_st.bringEnded++;
	}
	if (dis && g_env.comfort) {
		g_st.bringDistress++;
		s1 = step_like(recv, giver, g_env.stepRecipient + (cry ? g_env.stepRecipientCry : 0), "comforted_by");
		s2 = step_like(giver, recv, g_env.stepGiver, "comforted");
		if (g_env.lesson && g_env.teach && g_env.teach(recv, -1, giver, NULL, 1, 0)) g_st.lessons++;
		if (g_env.selfLesson && g_env.teach && g_env.teach(giver, g_env.goalBring, is_real(toy) ? toy : NULL, recv, 1, 0)) g_st.lessons++;
		if (cryNow) soothe(recv, g_env.soothe);
		if (g_env.nudgeNurturing && g_env.nurtureStep && g_env.nudgeNurturing(giver, g_env.nurtureStep)) g_st.nurtureSteps++;
		if (g_env.sadEyes) { eyes_sad(giver); rg->sadAt = now ? now : 1; }
	}
	if (g_env.accept && (g_env.acceptAll || (g_env.comfort && cry)) && is_real(toy) && (rr = rec_of(recv, true)) != NULL) { rr->acceptDue = true; rr->acceptToy = toy; rr->acceptGiver = giver; rr->acceptAt = now; }
	if (note_ok()) {
		who(giver, me, sizeof(me)); who(recv, to, sizeof(to)); who(toy, ty, sizeof(ty));
		g_env.note("comfort_stamp,%s,plan=bring,to=[%s],toy=[%s],distress=%d,crying=%d,nurturing=%d,happy_to=%d,happy_giver=%d,step_to=%d,step_giver=%d,ours=%d",
		           me, to, ty, dis ? 1 : 0, cry ? 1 : 0, n, hr, hg, s1, s2, rg->delivered ? 1 : 0);
	}
}

static bool hand_ok_inner(void *giver, void *recv, void *toy, int *priority, const char **why)
{
	int hg, hp, pri; bool cry, dis, infant = false; Rec *rg;
	if (!on_list(recv) || !on_list(toy) || !g_env.isBaby(giver) || !g_env.isBaby(recv) || giver == recv) { *why = "gone"; return false; }
	if (g_env.isInfant && g_env.isInfant(recv)) {
		if (!g_env.infantSmall) { g_st.infantNoTake++; *why = "an infant takes nothing from a friend's hand (infant_small_toys is off)"; return false; }
		if (g_env.infantHolds && !g_env.infantHolds(recv)) { g_st.infantNoTake++; *why = "her hand holds no toy yet (an infant whose grasp is under 2)"; return false; }
		if (adj(toy, ADJ_SIZE) > g_env.infantSmallMax) { g_st.infantNoTake++; g_st.infantTooBig++; *why = "too big for an infant: she takes only a small toy from a friend (infant_small_size)"; return false; }
		infant = true;
	}
	dis = distressed(recv, &cry);
	if (!g_env.accept || !(g_env.acceptAll || cry)) { *why = "comfort_accept is off for her"; return false; }
	if (!in_view(recv) || !in_view(giver)) { *why = "not in the viewed room"; return false; }
	if (lifted(recv) || lifted(giver)) { *why = "one of them is in the player's hand"; return false; }
	if (hosted(recv) || hosted(giver)) { *why = "one of them sits in something"; return false; }
	if (asleep(recv)) { *why = "her friend is asleep"; return false; }
	if (holding(recv)) { *why = "her friend's hands are full"; return false; }
	if (adj(toy, ADJ_SIZE) >= 100) { *why = "no baby can be handed a toy of Size 100"; return false; }
	if (adj(toy, ADJ_EDIBLE) > 0) { *why = "it is something to eat"; return false; }
	if (!at_peace(giver, recv, NULL)) { *why = "she dislikes her friend or keeps a grudge against her"; return false; }
	pri = take_priority();
	head_of(recv, &hg, &hp);
	if (hg != -1 && (pri < hp || (pri == hp && (pri < 98 || !yields_to_a_hand(hg))))) {
		static char busy[120]; const char *n = g_env.goalName ? g_env.goalName(hg) : NULL;
		_snprintf(busy, sizeof(busy) - 1, "her friend is on something that comes first (%s at %d)", n ? n : "a goal", hp); busy[sizeof(busy) - 1] = 0;
		*why = busy; return false;
	}
	*priority = pri;
	if (infant) g_st.infantHanded++;
	if ((rg = rec_of(giver, true)) != NULL) { rg->handRecv = recv; rg->handCry = cry; rg->handDis = dis; rg->handAt = g_env.nowMs(); }
	return true;
}
bool comfort_hand_ok(void *giver, void *recv, void *toy, int *priority, const char **why)
{
	unsigned code = 0;
	*why = "comfort is off";
	if (!g_live) return false;
	__try { return hand_ok_inner(giver, recv, toy, priority, why); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a hand-off's question", code); *why = "a fault"; return false; }
}
bool comfort_still_there(void *s) { return g_live && s && on_list(s); }

static void face_stamp(void *giver, void *recv, unsigned now)
{
	bool cry; int n, hg = 0, s1 = 0, s2 = 0; Rec *rg; char me[96], to[96];
	g_st.faceStamps++;
	rg = rec_of(giver, false);
	if (!rg || rg->trip != TK_VISIT || rg->recv != recv || rg->delivered) return;
	rg->delivered = true;
	if (!at_peace(giver, recv, NULL)) { g_st.bringDisliked++; return; }
	cry = crying(recv);
	n = g_env.nurturing(giver);
	happy(recv, g_env.visitHappy);
	hg = comfort_giver_happy(n, g_env.happyGiverScaled); happy(giver, hg);
	s1 = step_like(recv, giver, g_env.visitStep + (cry ? g_env.visitStepCry : 0), "visited_by");
	s2 = step_like(giver, recv, g_env.visitStep, "visited");
	if (g_env.lesson && g_env.teach && g_env.teach(recv, -1, giver, NULL, 1, 1)) g_st.lessons++;
	if (g_env.selfLesson && g_env.teach && g_env.teach(giver, g_env.goalFace, NULL, recv, 1, 1)) g_st.lessons++;
	if (cry) soothe(recv, g_env.visitSoothe);
	if (g_env.nudgeNurturing && g_env.visitNurture && g_env.nudgeNurturing(giver, g_env.visitNurture)) g_st.nurtureSteps++;
	if (g_env.sadEyes) { eyes_sad(giver); rg->sadAt = now ? now : 1; }
	g_st.visitsEnded++;
	if (note_ok()) {
		who(giver, me, sizeof(me)); who(recv, to, sizeof(to));
		g_env.note("comfort_stamp,%s,plan=visit,to=[%s],crying=%d,nurturing=%d,happy_to=%d,happy_giver=%d,step_to=%d,step_giver=%d", me, to, cry ? 1 : 0, n, g_env.visitHappy, hg, s1, s2);
	}
}

void comfort_on_stamp(void *self, void *other, int plan)
{
	unsigned code = 0;
	if (!g_live || !self || !other || self == other) return;
	__try {
		if (!g_env.isBaby(self) || !g_env.isBaby(other)) return;
		if (plan == 0) bring_stamp(self, other, g_env.nowMs());
		else if (plan == 1 && g_env.visit) face_stamp(self, other, g_env.nowMs());
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(plan == 0 ? "a Bring's stamp" : "a face-to-face's stamp", code); }
}

bool comfort_install(const ComfortEnv &env, char *why, unsigned cap)
{
	int k;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.ending && !env.calmStart && !env.comfort && !env.visit && !env.self)
		return refuse(why, cap, "every part (bring_ending, bring_nurture_start, comfort, comfort_visit, comfort_self) is switched off: nothing to install");
	if (!env.nurturing || !env.random || !env.nowMs || !env.log || !env.isBaby || !env.pairView || !env.stepBy || !env.linkAssign)
		return refuse(why, cap, "incomplete environment: Nurturing, the random source, the clock, the log, the baby test or M4's pair view, step or link assignment is missing");
	if (!env.fnTokenCtor || !env.fnTokenDtor || !env.fnAddGoal || !env.fnEmoCtor || !env.fnEmoDtor || !env.fastList || !env.herePtr || !env.fnInHostArea || !env.fnInHostAlpo || !env.emptyCell)
		return refuse(why, cap, "incomplete environment: the token or emotion functions, AddGoal, the sprite list, the viewed area or the empty sprite is missing");
	if (env.tokSize == 0 || env.tokSize > TOKBUF || env.emoSize == 0 || env.emoSize > TOKBUF)
		return refuse(why, cap, "a GoalToken (0x%X) or an EmotionToken (0x%X) does not fit the 0x%X-byte buffer", env.tokSize, env.emoSize, TOKBUF);
	if (env.checkS < 1 || env.checkS > 600 || env.gapS < 0 || env.pairCooldownS < 0 || env.pairFailS < 0 || env.giveUpS < 5 || env.sadEyesS < 1)
		return refuse(why, cap, "a time is out of range (comfort_check_s %d: 1..600; comfort_give_up_s %d: 5 or more; comfort_sad_eyes_s %d: 1 or more; none below 0)", env.checkS, env.giveUpS, env.sadEyesS);
	for (k = 0; k < CF_RATE_POINTS; k++) if (env.rate[k] < 0 || env.rate[k] > 10000) return refuse(why, cap, "comfort_rate point %d is %d: 0..10000 (hundredths of a percent per look)", k, env.rate[k]);
	for (k = 0; k < CF_LIKE_POINTS; k++) if (env.likePct[k] < 0 || env.likePct[k] > 400) return refuse(why, cap, "comfort_like_pts point %d is %d%%: 0..400", k, env.likePct[k]);
	if (env.infantSmall && (env.infantSmallMax < 0 || env.infantSmallMax > 99))
		return refuse(why, cap, "infant_small_size is %d: 0..99 (a toy of Size 100 is never handed to any baby)", env.infantSmallMax);
	if (env.happyRecipient < 0 || env.happyRecipient > 75 || env.happyDistress < 0 || env.happyDistress > 75 || env.visitHappy < 0 || env.visitHappy > 75)
		return refuse(why, cap, "a Happy strength is above 75 (bring_happy_recipient %d, comfort_happy_recipient_distress %d, comfort_visit_happy %d): over 75 Memoryz's E1 deletes goals naming the sprites", env.happyRecipient, env.happyDistress, env.visitHappy);
	if (env.needyShare < 0 || env.needyShare > 100 || env.visitPct < 0 || env.visitPct > 100 || env.goalPrefFloor < 0 || env.goalPrefFloor > 100 || env.lowLikeMult < 0 || env.lowLikeMult > 400)
		return refuse(why, cap, "a percentage is out of range (comfort_needy_share %d, comfort_visit_pct %d, comfort_goal_pref_floor %d: 0..100; comfort_low_like_mult %d: 0..400)", env.needyShare, env.visitPct, env.goalPrefFloor, env.lowLikeMult);
	if (env.calmRate75 < 0 || env.calmRate100 < 0 || env.calmRate75 > 10000 || env.calmRate100 > 10000 || env.selfPct < 0 || env.selfPct > 10000)
		return refuse(why, cap, "a rate is out of range (bring_nurture_rate_n75 %d, _n100 %d: 0..10000 hundredths of a gift per hour; comfort_self_pct %d: 0..10000)", env.calmRate75, env.calmRate100, env.selfPct);
	if (env.tripPriority < 1 || env.tripPriority > env.busyPriority || env.acceptPriority < 1 || env.busyPriority < 2 || env.busyPriority > 97)
		return refuse(why, cap, "a priority is out of range (comfort_priority %d: 1..the busy line %d; comfort_accept_priority %d: 1 or more; the busy line 2..97)", env.tripPriority, env.busyPriority, env.acceptPriority);
	if (env.takePriority < 0 || env.takePriority > 99)
		return refuse(why, cap, "comfort_take_priority %d is out of range: 1..99 (100 is the game's own forced situations), or 0 (as comfort_accept_priority)", env.takePriority);
	if (env.forceWaitS < 1 || env.forceWaitS > 600) return refuse(why, cap, "comfort_force_wait_s %d is out of range: 1..600", env.forceWaitS);
	if (env.forcePriority != 0 && (env.forcePriority < env.busyPriority || env.forcePriority > 99))
		return refuse(why, cap, "comfort_force_priority %d is out of range: 0 (the key stops at the busy line) or from the busy line (%d) to 99 (AddGoal puts a goal of 98 or more in front of its equals)", env.forcePriority, env.busyPriority);
	if (env.carryPriority != 0 && (env.carryPriority < 100 || env.carryPriority > 1000))
		return refuse(why, cap, "comfort_carry_priority %d is out of range: 0 (a Bring is not raised while she carries) or 100..1000 (below 100 AddGoal still makes her throw or drop the toy)", env.carryPriority);
	if (env.sadEyesW < 0 || env.sadEyesW > 100) return refuse(why, cap, "comfort_sad_eyes_w %d: 0..100", env.sadEyesW);
	g_env = env; memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); memset(g_cool, 0, sizeof(g_cool)); memset(g_freeCache, 0, sizeof(g_freeCache));
	g_lru = g_notes = g_forceAt = 0; g_forcePending = false; g_forceWhy[0] = 0;
	g_installed = g_live = true;
	return true;
}

bool comfort_live(void) { return g_installed && g_live; }
void comfort_stats(ComfortStats *out) { *out = g_st; }

void comfort_remove(void)
{
	g_installed = g_live = false; g_forcePending = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); memset(g_cool, 0, sizeof(g_cool));
}
const char *comfort_gate_name(unsigned i) { return i < NG_COUNT ? NGATE[i] : NULL; }
