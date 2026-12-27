#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "conceptclass.h"
#include "favstore.h"
#include "satisfy.h"

static SatEnv   g_env;
static bool     g_on;
static SatStats g_st;
static unsigned g_logged;
static void    *g_last;

typedef unsigned (__fastcall *BoolFn)(void *self, void *edx, int arg);
typedef unsigned (__fastcall *SpriteFn)(void *self, void *edx, void *sprite);
typedef void    *(__fastcall *FindFn)(void *self, void *edx, int want);
typedef int      (__fastcall *ConceptFn)(void *sprite, void *edx);

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void say(const char *fmt, ...)
{
	char msg[300]; va_list ap;
	if (!g_env.log || g_logged >= SAT_MAX_LOGGED) return;
	g_logged++;
	va_start(ap, fmt); _vsnprintf(msg, sizeof(msg) - 1, fmt, ap); va_end(ap);
	msg[sizeof(msg) - 1] = 0;
	g_env.log("flavor match: %s%s", msg, g_logged == SAT_MAX_LOGGED ? " (further answers are counted but not logged)" : "");
}

bool sat_install(const SatEnv &env, char *why, unsigned cap)
{
	const SatFacts &f = env.f;
	g_on = false;
	if (!env.stock387 || !env.stock378 || !env.stock627 || !env.stock634) return refuse(why, cap, "all four stock functions are needed");
	if (!env.flavorOf || !env.sprites) return refuse(why, cap, "the flavor reader and the room's sprite list are both needed");
	if (f.conceptDisp == 0 || f.conceptVslot == 0 || f.wantDisp == 0 || f.stageDisp == 0 || f.cryDisp == 0 || f.infoDisp == 0 || f.favFoodDisp == 0 || f.foodListDisp == 0 || f.foodCountDisp != f.foodListDisp + 4)
		return refuse(why, cap, "the facts read from the bodies are not usable");
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed");
	if (concept_of_flavor_index(0) < 0) return refuse(why, cap, "no flavor concept is switched on, so the stock functions already answer everything the design asks of them: there is nothing to wrap");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); g_logged = 0; g_last = NULL;
	g_on = true;
	return true;
}

void sat_reset(void)
{
	g_on = false; memset(&g_env, 0, sizeof(g_env)); memset(&g_st, 0, sizeof(g_st)); g_logged = 0; g_last = NULL;
}
SatStats sat_stats(void) { return g_st; }

bool sat_getter_code(unsigned char *out, unsigned cap, unsigned conceptDisp)
{
	unsigned a = (unsigned)(size_t)&g_last;
	if (!out || cap < SAT_CODE_LEN || conceptDisp == 0) return false;
	memset(out, 0xCC, SAT_CODE_LEN);
	out[0] = 0x89; out[1] = 0x0D; memcpy(out + 2, &a, 4);
	out[6] = 0x8B; out[7] = 0x81; memcpy(out + 8, &conceptDisp, 4);
	out[12] = 0xC3;
	return true;
}
void **sat_receiver_cell(void) { return &g_last; }

static int sprite_concept(void *sprite)
{
	void **vt = *(void ***)sprite;
	return ((ConceptFn)vt[g_env.f.conceptVslot])(sprite, 0);
}

static bool food_want(int w)
{
	return concept_is_flavor(w) || concept_is_pair(w) || (concept_pairs_on() && concept_is_food_kind(w));
}

static int receiver_says(void *last, int want, int arg)
{
	if (!last || *(int *)((char *)last + g_env.f.conceptDisp) != arg) return -1;
	return concept_food_satisfies(want, arg, g_env.flavorOf(last, arg)) ? 1 : 0;
}

static unsigned __fastcall w387(void *self, void *edx, int arg)
{
	void *last = g_last;
	unsigned r;
	if (!g_env.stock387) return 0;
	r = ((BoolFn)g_env.stock387)(self, edx, arg);
	if (!g_on || !self || ((r & 0xFF) != 0 && !concept_pairs_on())) return r;
	__try {
		int want = *(int *)((char *)self + g_env.f.wantDisp), v;
		if (food_want(want) && concept_is_food_kind(arg)) {
			g_st.wantAsked++;
			v = receiver_says(last, want, arg);
			if (v == 1) { g_st.wantYes++; if ((r & 0xFF) == 0) say("baby %p: a food that is what she wants (concept %d) is what she wants (food kind %d)", self, want, arg); return 1; }
			if (v < 0) g_st.wantNoReceiver++; else g_st.wantOtherFlavor++;
			if (v == 0 && (r & 0xFF) != 0) { g_st.wantVetoed++; say("baby %p: food kind %d is her want's kind (%d) but not its flavor in its format: not what she wants", self, arg, want); return 0; }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	return r;
}

static unsigned __fastcall w378(void *self, void *edx, int arg)
{
	void *last = g_last;
	unsigned r;
	if (!g_env.stock378) return 0;
	r = ((BoolFn)g_env.stock378)(self, edx, arg);
	if (!g_on || !self || ((r & 0xFF) != 0 && !concept_pairs_on())) return r;
	__try {
		int stage = *(int *)((char *)self + g_env.f.stageDisp), cry = *(int *)((char *)self + g_env.f.cryDisp), v;
		if (stage != -1 && food_want(cry) && concept_is_food_kind(arg)) {
			g_st.cryAsked++;
			v = receiver_says(last, cry, arg);
			if (v == 1) { g_st.cryYes++; if ((r & 0xFF) == 0) say("baby %p: a food that is what she is crying about (concept %d) is what she cries for (food kind %d)", self, cry, arg); return 1; }
			if (v < 0) g_st.cryNoReceiver++; else g_st.cryOtherFlavor++;
			if (v == 0 && (r & 0xFF) != 0) { g_st.cryVetoed++; return 0; }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	return r;
}

static int favored(void *baby, void *sprite)
{
	const SatFacts &f = g_env.f;
	int c = sprite_concept(sprite), fi, fav, n, i; char *blk; const int *list;
	if (!concept_is_food_kind(c)) return -1;
	fi = g_env.flavorOf(sprite, c);
	if (fi < 0) return -1;
	blk = *(char **)((char *)baby + f.infoDisp);
	if (!blk) return -1;
	g_st.favAsked++;
	fav = fs_live() ? fs_favorite(baby, FS_FOOD) : *(int *)(blk + f.favFoodDisp);
	if (food_want(fav) && concept_food_satisfies(fav, c, fi)) { g_st.favYes++; say("baby %p: a food of flavor %d (concept %d) is her favorite food (it is food kind %d)", baby, fi, fav, c); return 1; }
	n = *(int *)(blk + f.foodCountDisp);
	list = *(const int **)(blk + f.foodListDisp);
	for (i = 0; i < n; i++)
		if (food_want(list[i]) && concept_food_satisfies(list[i], c, fi)) { g_st.favYes++; say("baby %p: a food of flavor %d (concept %d) is on her favorite foods (it is food kind %d)", baby, fi, list[i], c); return 1; }
	if (fs_live()) {
		int ex[FS_MAX_ENTRIES], m = fs_extras(baby, FS_FAV_FOOD, ex, FS_MAX_ENTRIES);
		for (i = 0; i < m; i++)
			if (food_want(ex[i]) && concept_food_satisfies(ex[i], c, fi)) { g_st.favYes++; say("baby %p: a food of flavor %d (concept %d) is on her favorite foods (her block; it is food kind %d)", baby, fi, ex[i], c); return 1; }
	}
	return 0;
}

static unsigned __fastcall w627(void *self, void *edx, void *sprite)
{
	unsigned r; int v;
	if (!g_env.stock627) return 0;
	r = ((SpriteFn)g_env.stock627)(self, edx, sprite);
	if (!g_on || !self || !sprite) return r;
	if ((r & 0xFF) != 0 && !concept_pairs_on()) return r;
	__try {
		v = favored(self, sprite);
		if (v == 1) return 1;
		if (v == 0 && (r & 0xFF) != 0) { g_st.favVetoed++; return 0; }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	return r;
}

static void lend(int want, void **lent, int *saved, unsigned *pn, unsigned *pHidden)
{
	void *spr[SAT_MAX_LENT]; unsigned n, i; int c; bool ok;
	n = g_env.sprites(spr, SAT_MAX_LENT);
	if (n > SAT_MAX_LENT) n = SAT_MAX_LENT;
	for (i = 0; i < n; i++) {
		if (!spr[i]) continue;
		c = sprite_concept(spr[i]);
		if (!concept_is_food_kind(c)) continue;
		ok = concept_food_satisfies(want, c, g_env.flavorOf(spr[i], c));
		if (!ok && c != want) continue;
		lent[*pn] = spr[i];
		saved[*pn] = *(int *)((char *)spr[i] + g_env.f.conceptDisp);
		*(int *)((char *)spr[i] + g_env.f.conceptDisp) = ok ? want : -1;
		(*pn)++;
		if (!ok) (*pHidden)++;
	}
}

static void put_back(void **lent, const int *saved, unsigned n)
{
	unsigned i;
	for (i = n; i > 0; i--) {
		__try { *(int *)((char *)lent[i - 1] + g_env.f.conceptDisp) = saved[i - 1]; }
		__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	}
}

static void *__fastcall w634(void *self, void *edx, int want)
{
	void *lent[SAT_MAX_LENT]; int saved[SAT_MAX_LENT]; unsigned n = 0, hidden = 0; void *r = NULL;
	if (!g_env.stock634) return NULL;
	if (!g_on || !food_want(want)) return ((FindFn)g_env.stock634)(self, edx, want);
	g_st.findAsked++;
	__try { lend(want, lent, saved, &n, &hidden); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	g_st.findLent += n - hidden; g_st.findHidden += hidden;
	if (n == hidden) g_st.findNone++;
	__try { r = ((FindFn)g_env.stock634)(self, edx, want); }
	__finally { put_back(lent, saved, n); }
	if (r) g_st.findHit++;
	{ char what[80];
	  if (concept_is_flavor(want)) _snprintf(what, sizeof(what), "the flavor concept %d (flavor %d)", want, concept_flavor_index(want));
	  else if (concept_is_pair(want)) _snprintf(what, sizeof(what), "the pair concept %d (flavor %d in format %d)", want, concept_pair_flavor(want), concept_pair_format(want));
	  else _snprintf(what, sizeof(what), "the held-over food kind %d (read as the pair %d)", want, concept_food_upgrade(want));
	  what[sizeof(what) - 1] = 0;
	  say("baby %p looks for %s: %u food(s) of it in the room are lent it%s, the find %s", self, what, n - hidden, hidden ? " (and the foods of that kind that are not it, hidden)" : "", r ? "found one" : "found none"); }
	return r;
}

void *sat_wrapper_387(void) { return (void *)w387; }
void *sat_wrapper_378(void) { return (void *)w378; }
void *sat_wrapper_627(void) { return (void *)w627; }
void *sat_wrapper_634(void) { return (void *)w634; }
