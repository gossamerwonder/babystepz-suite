#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "encounter.h"
#include "favstore.h"
#include "conceptclass.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void    *(__fastcall *FnThis)(void *self, void *edx);
typedef unsigned (__fastcall *FnBool)(void *self, void *edx);
typedef int      (__fastcall *FnInt)(void *self, void *edx);
typedef unsigned (__fastcall *FnBoolLink)(void *pers, void *edx, const void *link);
typedef int      (__fastcall *FnAssoc)(void *matrix, void *edx, const void *link, void *stamp);

static EncounterEnv   g_env;
static EncounterStats g_st;
static bool           g_installed, g_on;
static int            g_base;

static const char *const VIA[EV_COUNT] = { "fed", "held_up", "goal" };

#define CONTACTS 4
#define CLASS_SLOTS 8
struct ClassSlot { int cls; unsigned at; unsigned char used; };
struct BabyRec {
	void         *self;
	unsigned char guid[16];
	void         *prev[CONTACTS];
	unsigned      nprev;
	unsigned      last[ENC_MAX_CONCEPTS];
	unsigned char counted[ENC_MAX_CONCEPTS];
	unsigned      likedLast[ENC_MAX_CONCEPTS];
	unsigned char likedCounted[ENC_MAX_CONCEPTS];
	ClassSlot     feared[CLASS_SLOTS], played[CLASS_SLOTS];
	unsigned      nextFeared, nextPlayed;
	unsigned      lastUse;
};
#define RECS 32
static BabyRec  g_rec[RECS];
static unsigned g_clock;

static void *vcall0(void *obj, unsigned slot) { return ((FnThis)(*(void ***)obj)[slot])(obj, 0); }

static bool is_real(const void *s)
{
	return s && !(g_env.emptyCell && s == *g_env.emptyCell) && !(g_env.cursorCell && s == *g_env.cursorCell);
}

static void label(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static BabyRec *rec_of(void *self, bool create)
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
			i = oldest; g_st.evicted++;
		}
	}
	memset(&g_rec[i], 0, sizeof(BabyRec));
	g_rec[i].self = self; memcpy(g_rec[i].guid, g, 16); g_rec[i].lastUse = ++g_clock;
	g_st.babies++;
	return &g_rec[i];
}

static void add(void *self, void *s, int via, void **c, int *v, unsigned *n)
{
	unsigned i;
	if (!is_real(s) || s == self || *n >= CONTACTS) return;
	for (i = 0; i < *n; i++) if (c[i] == s) return;
	c[*n] = s; v[*n] = via; (*n)++;
}

static unsigned contacts(void *self, void **c, int *v)
{
	unsigned n = 0, k; int state; void *gm; char *tok;
	state = AT(self, g_env.offCurrentState, int);
	for (k = 0; k < g_env.nEatStates; k++) if (state == g_env.eatStates[k]) break;
	if (k < g_env.nEatStates) add(self, AT(self, g_env.offStateTarget, void *), EV_FED, c, v, &n);
	add(self, AT(self, g_env.offHeldUp, void *), EV_HELD_UP, c, v, &n);
	gm = AT(self, g_env.offGoalManager, void *);
	tok = gm ? (char *)vcall0(gm, g_env.vslotGetActiveGoal) : NULL;
	if (tok && AT(tok, g_env.offTokGoal, int) != -1) {
		add(self, AT(tok, g_env.offTokSprite1, void *), EV_GOAL, c, v, &n);
		add(self, AT(tok, g_env.offTokSprite2, void *), EV_GOAL, c, v, &n);
	}
	return n;
}

struct FearCtx { void *pers; bool afraid, read, noMatrix; int assoc; };

static void fear_with_link(void *ctx, const void *link)
{
	FearCtx *f = (FearCtx *)ctx; void *matrix; unsigned stamp[4];
	f->afraid = (((FnBoolLink)g_env.fnIsAfraidOf)(f->pers, 0, link) & 0xFF) != 0;
	if (!f->afraid) return;
	matrix = ((FnThis)g_env.fnGetMatrix)(f->pers, 0);
	if (!matrix) { f->noMatrix = true; return; }
	memset(stamp, 0, sizeof(stamp));
	f->assoc = ((FnAssoc)g_env.fnGetAssociation)(matrix, 0, link, stamp);
	f->read = true;
}

struct LikeCtx { void *pers; bool attracted, read, noMatrix; int assoc; };

static void like_with_link(void *ctx, const void *link)
{
	LikeCtx *f = (LikeCtx *)ctx; void *matrix; unsigned stamp[4];
	f->attracted = (((FnBoolLink)g_env.fnIsAttractedTo)(f->pers, 0, link) & 0xFF) != 0;
	if (!f->attracted) return;
	matrix = ((FnThis)g_env.fnGetMatrix)(f->pers, 0);
	if (!matrix) { f->noMatrix = true; return; }
	memset(stamp, 0, sizeof(stamp));
	f->assoc = ((FnAssoc)g_env.fnGetAssociation)(matrix, 0, link, stamp);
	f->read = true;
}

static double like_fraction(int v)
{
	double x;
	if (!(v > g_env.likeLine) || g_env.likeFull <= g_env.likeLine) return 0.0;
	x = (double)(v - g_env.likeLine) / (double)(g_env.likeFull - g_env.likeLine);
	return x > 1.0 ? 1.0 : x;
}

static double flavor_dislike_fraction(int taste)
{
	double x;
	if (!(taste < g_env.fearLine)) return 0.0;
	x = (double)(g_env.fearLine - taste) / (double)(g_env.fearLine - g_env.fearFull);
	return x > 1.0 ? 1.0 : x;
}

static int class_of(void *s)
{
	if (!g_env.vslotClassId) return -1;
	return (short)(((FnInt)(*(void ***)s)[g_env.vslotClassId])(s, 0) & 0xFFFF);
}

static ClassSlot *class_slot(ClassSlot *t, unsigned *next, int cls, bool *fresh)
{
	unsigned i;
	for (i = 0; i < CLASS_SLOTS; i++) if (t[i].used && t[i].cls == cls) { *fresh = false; return &t[i]; }
	for (i = 0; i < CLASS_SLOTS; i++) if (!t[i].used) break;
	if (i == CLASS_SLOTS) { i = *next % CLASS_SLOTS; (*next)++; }
	t[i].cls = cls; t[i].at = 0; t[i].used = 1; *fresh = true;
	return &t[i];
}

#define GROUP_IDS 512
static signed char g_group[GROUP_IDS];
static bool is_play_goal(int id)
{
	const void *goal; const char *name; bool play;
	if (!g_env.getGoal || !g_env.group || id < 0) return false;
	if (id < GROUP_IDS && g_group[id]) return g_group[id] == 1;
	goal = g_env.getGoal(id);
	name = goal && AT(goal, g_env.offGoalIndex, int) == id ? AT(goal, g_env.offGoalName, const char *) : NULL;
	if (!name) return false;
	play = g_env.group(name) == 1;
	if (id < GROUP_IDS) g_group[id] = play ? 1 : 2;
	return play;
}

static bool in_range(int concept)
{
	if (concept < g_base || concept - g_base >= ENC_MAX_CONCEPTS) return false;
	return concept_is_toy(concept) || concept_is_food_kind(concept);
}

static bool hated_list_has(void *self, int concept, bool *bad)
{
	char *pi = AT(self, g_env.offPetzInfo, char *); const int *list; int n, i; unsigned off;
	*bad = false;
	if (!pi) { *bad = true; return false; }
	off = concept_is_food(concept) ? g_env.offHatedFoods : g_env.offHatedToys;
	list = AT(pi, off, const int *);
	n = AT(pi, off + 4, int);
	if (n < 0 || n > g_env.listMax || (n > 0 && !list)) { *bad = true; return false; }
	for (i = 0; i < n; i++) if (list[i] == concept) return true;
	if (fs_live()) {
		int l = concept_is_food(concept) ? FS_HATE_FOOD : FS_HATE_TOY;
		if (fs_extra_has(self, l, concept) || (l == FS_HATE_FOOD && concept_food_upgrade(concept) != concept && fs_extra_has(self, l, concept_food_upgrade(concept)))) return true;
	}
	return false;
}

static bool on_hated_list(void *self, int concept)
{
	bool bad, r = hated_list_has(self, concept, &bad);
	if (bad) g_st.badList++;
	return r;
}

static void liked_food(void *self, BabyRec *r, void *s, int concept, unsigned now)
{
	int idx = concept - g_base, v, t; double fk = 0.0, ft = 0.0, frac, amount = 0.0; const char *out; char me[40], o[120];
	if (!g_env.likedFoods || !g_env.onLiked || !concept_is_food_kind(concept)) return;
	if (g_env.foodValue && g_env.foodValue(self, concept, &v)) fk = like_fraction(v);
	if (g_env.taste && g_env.taste(self, s, concept, &t))       ft = like_fraction(t);
	frac = fk > ft ? fk : ft;
	if (!(frac > 0.0)) { g_st.foodNotLiked++; return; }
	if (r->likedCounted[idx] && now - r->likedLast[idx] < g_env.gap) { g_st.foodRateLimited++; out = "rate_limited"; }
	else {
		r->likedCounted[idx] = 1; r->likedLast[idx] = now;
		if (g_env.onLiked(self, frac, &amount)) { g_st.foodLiked++; out = "raised"; }
		else                                    { g_st.foodNotMoved++; out = "mood_off"; }
	}
	if (g_env.note) {
		label(self, me, sizeof(me));
		if (g_env.describe) g_env.describe(s, o, sizeof(o)); else label(s, o, sizeof(o));
		g_env.note("mood_like,%s,what=food,other=[%s],via=fed,concept=%d,kind_fraction=%.3f,flavor_fraction=%.3f,fraction=%.3f,amount=%.2f,outcome=%s",
		           me, o, concept, fk, ft, frac, amount, out);
	}
}

static void start(void *self, BabyRec *r, void *s, int via, unsigned now)
{
	int concept, idx = 0, cls = -1, taste = 0; bool hated = false, kinded, fresh = true, rate; FearCtx f; double frac = 0.0, ff, fd = 0.0, amount = 0.0;
	const char *out; ClassSlot *cs = NULL; char me[40], o[120], assoc[16];
	g_st.starts[via]++;
	if ((((FnBool)(*(void ***)s)[g_env.vslotIsBaby])(s, 0) & 0xFF) != 0) { g_st.notThing++; return; }
	concept = ((FnInt)(*(void ***)s)[g_env.vslotConcept])(s, 0);
	kinded = in_range(concept);
	if (!kinded && (!g_env.classThings || concept_is_food(concept) || concept_is_format(concept))) { g_st.notThing++; return; }
	if (kinded) hated = on_hated_list(self, concept);
	else { g_st.classThings++; cls = class_of(s); }
	memset(&f, 0, sizeof(f));
	f.pers = vcall0(self, g_env.vslotGetPersonality);
	if (!f.pers) g_st.noPersonality++;
	else if (!g_env.withLink(s, fear_with_link, &f)) g_st.noLink++;
	else if (f.noMatrix) g_st.noMatrix++;
	if (hated) { g_st.hated++; frac = 1.0; }
	if (f.afraid && f.read) {
		g_st.feared++;
		ff = (double)(g_env.fearLine - f.assoc) / (double)(g_env.fearLine - g_env.fearFull);
		if (ff > 1.0) ff = 1.0; else if (ff < 0.0) ff = 0.0;
		if (ff > frac) frac = ff;
	}
	if (kinded && g_env.flavorHates && g_env.taste && concept_is_food_kind(concept) && g_env.taste(self, s, concept, &taste)) {
		fd = flavor_dislike_fraction(taste);
		if (fd > 0.0) { g_st.flavorDisliked++; if (fd > frac) frac = fd; }
	}
	if (!(frac > 0.0)) {
		g_st.neither++;
		if (kinded && via == EV_FED) liked_food(self, r, s, concept, now);
		return;
	}
	if (kinded) {
		idx = concept - g_base;
		rate = r->counted[idx] && now - r->last[idx] < g_env.gap;
		if (!rate) { r->counted[idx] = 1; r->last[idx] = now; }
	} else {
		cs = class_slot(r->feared, &r->nextFeared, cls, &fresh);
		rate = !fresh && now - cs->at < g_env.gap;
		if (!rate) cs->at = now;
	}
	if (rate) { g_st.rateLimited++; out = "rate_limited"; }
	else if (g_env.onDisliked(self, frac, false, &amount)) { g_st.dropped++; out = "dropped"; }
	else                                                   { g_st.notMoved++; out = "mood_off"; }
	if (g_env.note) {
		label(self, me, sizeof(me));
		if (g_env.describe) g_env.describe(s, o, sizeof(o)); else label(s, o, sizeof(o));
		if (f.read) _snprintf(assoc, sizeof(assoc), "%d", f.assoc); else _snprintf(assoc, sizeof(assoc), "-");
		assoc[sizeof(assoc) - 1] = 0;
		g_env.note("mood_dislike,%s,what=thing,other=[%s],via=%s,concept=%d,hated=%d,feared=%d,association=%s,fraction=%.3f,amount=%.2f,outcome=%s,class=%d,flavor_fraction=%.3f",
		           me, o, VIA[via], concept, hated ? 1 : 0, f.afraid ? 1 : 0, assoc, frac, amount, out, cls, fd);
	}
}

static void play_tick(void *self, BabyRec *r, unsigned now)
{
	void *gm, *tok, *s = NULL, *c; int id, k, cls; bool fresh; ClassSlot *slot; LikeCtx f; double frac, amount = 0.0; const char *out;
	char me[40], o[120];
	gm = AT(self, g_env.offGoalManager, void *);
	tok = gm ? vcall0(gm, g_env.vslotGetActiveGoal) : NULL;
	if (!tok) return;
	id = AT(tok, g_env.offTokGoal, int);
	if (id == -1 || !is_play_goal(id)) return;
	for (k = 0; k < 2 && !s; k++) {
		c = AT(tok, k ? g_env.offTokSprite2 : g_env.offTokSprite1, void *);
		if (!is_real(c) || c == self) continue;
		if ((((FnBool)(*(void ***)c)[g_env.vslotIsBaby])(c, 0) & 0xFF) != 0) continue;
		if (concept_is_food_kind(((FnInt)(*(void ***)c)[g_env.vslotConcept])(c, 0))) continue;
		s = c;
	}
	if (!s) return;
	g_st.playTicks++;
	cls = class_of(s);
	slot = class_slot(r->played, &r->nextPlayed, cls, &fresh);
	if (!fresh && now < slot->at) { g_st.toyNotAsked++; return; }
	memset(&f, 0, sizeof(f));
	f.pers = vcall0(self, g_env.vslotGetPersonality);
	frac = 0.0;
	if (f.pers && g_env.withLink(s, like_with_link, &f) && f.attracted && f.read) frac = like_fraction(f.assoc);
	if (!(frac > 0.0)) { g_st.toyNotLiked++; slot->at = now + g_env.likeRetry; return; }
	slot->at = now + g_env.gap;
	if (g_env.onLiked(self, frac, &amount)) { g_st.toyLiked++; out = "raised"; }
	else                                    { g_st.toyNotMoved++; out = "mood_off"; }
	if (g_env.note) {
		label(self, me, sizeof(me));
		if (g_env.describe) g_env.describe(s, o, sizeof(o)); else label(s, o, sizeof(o));
		g_env.note("mood_like,%s,what=toy,other=[%s],via=goal,class=%d,association=%d,fraction=%.3f,amount=%.2f,outcome=%s",
		           me, o, cls, f.assoc, frac, amount, out);
	}
}

struct AffCtx { void *pers; bool afraid, attracted, read, noMatrix; int assoc; };

static void affinity_with_link(void *ctx, const void *link)
{
	AffCtx *f = (AffCtx *)ctx; void *matrix; unsigned stamp[4];
	f->afraid = (((FnBoolLink)g_env.fnIsAfraidOf)(f->pers, 0, link) & 0xFF) != 0;
	f->attracted = (((FnBoolLink)g_env.fnIsAttractedTo)(f->pers, 0, link) & 0xFF) != 0;
	if (!f->afraid && !f->attracted) return;
	matrix = ((FnThis)g_env.fnGetMatrix)(f->pers, 0);
	if (!matrix) { f->noMatrix = true; return; }
	memset(stamp, 0, sizeof(stamp));
	f->assoc = ((FnAssoc)g_env.fnGetAssociation)(matrix, 0, link, stamp);
	f->read = true;
}

bool encounter_affinity(void *self, void *s, double *aff)
{
	AffCtx f; double pos = 0.0, neg = 0.0, ff; int concept; bool bad;
	if (!g_installed || !self || !s || !aff || !g_env.fnIsAttractedTo || !g_env.likeFull) return false;
	memset(&f, 0, sizeof(f));
	f.pers = vcall0(self, g_env.vslotGetPersonality);
	if (!f.pers) return false;
	if (!g_env.withLink(s, affinity_with_link, &f)) return false;
	concept = ((FnInt)(*(void ***)s)[g_env.vslotConcept])(s, 0);
	if (in_range(concept) && hated_list_has(self, concept, &bad)) neg = 1.0;
	if (f.afraid && f.read) {
		ff = (double)(g_env.fearLine - f.assoc) / (double)(g_env.fearLine - g_env.fearFull);
		if (ff > 1.0) ff = 1.0; else if (ff < 0.0) ff = 0.0;
		if (ff > neg) neg = ff;
	}
	if (f.attracted && f.read) pos = like_fraction(f.assoc);
	*aff = pos - neg;
	return true;
}

static void tick(void *self)
{
	void *c[CONTACTS]; int v[CONTACTS]; unsigned n, i, j, now; BabyRec *r;
	n = contacts(self, c, v);
	r = rec_of(self, n > 0);
	if (!r) return;
	now = g_env.now();
	for (i = 0; i < n; i++) {
		for (j = 0; j < r->nprev; j++) if (r->prev[j] == c[i]) break;
		if (j == r->nprev) start(self, r, c[i], v[i], now);
	}
	for (i = 0; i < n; i++) r->prev[i] = c[i];
	r->nprev = n;
	if (g_env.likedToys && g_env.onLiked) play_tick(self, r, now);
}

void encounter_tick(void *baby)
{
	unsigned code = 0;
	if (!g_on || !baby) return;
	g_st.ticks++;
	__try { tick(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_on = false; g_st.faults++;
		if (g_env.log) g_env.log("encounters (hated things): exception 0x%08X in a baby's update; the part is OFF for the rest of this session (the game's own update and forgetting carry on)", code);
		if (g_env.note) g_env.note("fault,,piece=mood_from_hated_things,code=%08X,note=hated things no longer move the mood this session", code);
	}
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool encounter_install(const EncounterEnv &env, char *why, unsigned cap)
{
	int lo, hi;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.vslotIsBaby || !env.vslotConcept || !env.vslotGetPersonality || !env.vslotGetActiveGoal)
		return refuse(why, cap, "a called slot is missing");
	if (!env.offPetzInfo || !env.offHatedToys || !env.offHatedFoods || env.offHatedToys == env.offHatedFoods)
		return refuse(why, cap, "the hated lists' offsets are missing");
	if (env.listMax < 1 || env.listMax > 4096) return refuse(why, cap, "the hated lists' count cap must be from 1 to 4096");
	if (!env.fnIsAfraidOf || !env.fnGetMatrix || !env.fnGetAssociation || !env.withLink)
		return refuse(why, cap, "IsAfraidOf, GetMatrix, GetAssociation or the link builder is missing");
	if (!env.offGuid || !env.offGoalManager || !env.offTokGoal || !env.offTokSprite1 || !env.offTokSprite2 ||
	    !env.offCurrentState || !env.offStateTarget || !env.offHeldUp)
		return refuse(why, cap, "a layout offset is missing");
	if (env.nEatStates < 1 || env.nEatStates > ENC_MAX_EAT_STATES) return refuse(why, cap, "no eating states, or too many");
	if (env.toyFirst > env.toyLast || env.foodFirst > env.foodLast || env.toyFirst < 0 || env.foodFirst < 0)
		return refuse(why, cap, "the toy and food concept ranges are not ranges");
	lo = env.toyFirst < env.foodFirst ? env.toyFirst : env.foodFirst;
	hi = env.toyLast > env.foodLast ? env.toyLast : env.foodLast;
	if (hi - lo + 1 > ENC_MAX_CONCEPTS) return refuse(why, cap, "the toy and food concepts span more than the table holds");
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed (conceptclass.h): it says which concepts are toys and which are foods");
	if (!concept_range_is(CC_TOY, env.toyFirst, env.toyLast) || !concept_range_is(CC_FOOD_KIND, env.foodFirst, env.foodLast))
		return refuse(why, cap, "the concept classifier does not agree that the toy range is all toys and the food range all food kinds");
	if (!(env.fearLine < 0 && env.fearFull < env.fearLine)) return refuse(why, cap, "the fear lines must be fearFull < fearLine < 0");
	if (env.gap > 3600) return refuse(why, cap, "the gap must be at most 3600 seconds");
	if (!env.onDisliked || !env.now) return refuse(why, cap, "no mood or no clock");
	if ((env.likedToys || env.likedFoods) && !env.onLiked) return refuse(why, cap, "the liked half needs M7's mood_liked");
	if ((env.likedToys || env.likedFoods) && !(env.likeLine >= 0 && env.likeFull > env.likeLine && env.likeFull <= 100))
		return refuse(why, cap, "the liked half's lines must be 0 <= likeLine < likeFull <= 100");
	if (env.likedToys && (!env.fnIsAttractedTo || !env.vslotClassId || !env.getGoal || !env.group || !env.offGoalIndex || !env.offGoalName))
		return refuse(why, cap, "liked toys need IsAttractedTo, GetClassID, the goal registry, its layout and the play-goal list");
	if (env.likedToys && env.likeRetry > 3600) return refuse(why, cap, "the liked-toy retry must be at most 3600 seconds");
	if (env.likedFoods && !env.foodValue && !env.taste) return refuse(why, cap, "liked foods need the food memory or the taste for flavors");
	if (env.flavorHates && !env.taste) return refuse(why, cap, "disliked flavors need the taste for flavors");
	if (env.classThings && !env.vslotClassId) return refuse(why, cap, "class things need GetClassID");
	g_env = env;
	g_base = lo;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); memset(g_group, 0, sizeof(g_group)); g_clock = 0;
	g_installed = g_on = true;
	return true;
}

bool encounter_live(void) { return g_installed && g_on; }

void encounter_stats(EncounterStats *out) { *out = g_st; }

void encounter_remove(void)
{
	g_installed = g_on = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); memset(g_group, 0, sizeof(g_group)); g_clock = 0;
}
