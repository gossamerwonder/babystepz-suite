#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "conceptclass.h"

static ConceptEnv     g_env;
static bool           g_ready;
static unsigned char  g_cls[CC_TABLE_MAX];
static unsigned char  g_live[CC_TABLE_MAX];
static bool           g_gate;
static unsigned       g_liveCount;
static unsigned char  g_deadFood[CC_TABLE_MAX];
static int            g_top;
static int            g_nFormats;
static int            g_nMore;
static bool           g_foodScan;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static bool empty_range(const ConceptRange &r) { return r.lo > r.hi; }

static int kind_count(const ConceptEnv &e)
{
	return (empty_range(e.stockFoods) ? 0 : e.stockFoods.hi - e.stockFoods.lo + 1) + (empty_range(e.newFoods) ? 0 : e.newFoods.hi - e.newFoods.lo + 1);
}
static int kind_at(const ConceptEnv &e, int row)
{
	int nStock = empty_range(e.stockFoods) ? 0 : e.stockFoods.hi - e.stockFoods.lo + 1;
	return row < nStock ? e.stockFoods.lo + row : e.newFoods.lo + (row - nStock);
}
static int kind_index(const ConceptEnv &e, int kind)
{
	int nStock = empty_range(e.stockFoods) ? 0 : e.stockFoods.hi - e.stockFoods.lo + 1;
	if (!empty_range(e.stockFoods) && kind >= e.stockFoods.lo && kind <= e.stockFoods.hi) return kind - e.stockFoods.lo;
	if (!empty_range(e.newFoods) && kind >= e.newFoods.lo && kind <= e.newFoods.hi) return nStock + (kind - e.newFoods.lo);
	return -1;
}

static bool paint(unsigned char *cls, const ConceptRange &r, ConceptClass what, int *clash)
{
	int c;
	if (empty_range(r)) return true;
	for (c = r.lo; c <= r.hi; c++) {
		if (cls[c] != CC_OTHER) { *clash = c; return false; }
		cls[c] = (unsigned char)what;
	}
	return true;
}

static bool in_future(const ConceptEnv &e, const ConceptRange &r)
{
	return empty_range(r) || (r.lo >= e.futureFirst && r.hi < e.conceptCount);
}

bool concept_class_install(const ConceptEnv &env, char *why, unsigned whyCap)
{
	unsigned char cls[CC_TABLE_MAX]; int clash = -1, m; char more[96] = "";
	const int nBase = empty_range(env.formats) ? 0 : env.formats.hi - env.formats.lo + 1;
	const bool morePairs = env.pairsOn && env.moreFormatCount > 0;
	if (env.conceptCount < 1 || env.conceptCount > CC_TABLE_MAX)
		return refuse(why, whyCap, "the concept table size %d is not 1..%d", env.conceptCount, CC_TABLE_MAX);
	if (empty_range(env.stockToys) || env.stockToys.lo < 0 || env.stockToys.hi >= env.conceptCount)
		return refuse(why, whyCap, "the engine's toy range %d..%d is empty or outside the %d-concept table", env.stockToys.lo, env.stockToys.hi, env.conceptCount);
	if (empty_range(env.stockFoods) || env.stockFoods.lo < 0 || env.stockFoods.hi >= env.conceptCount)
		return refuse(why, whyCap, "the engine's food range %d..%d is empty or outside the %d-concept table", env.stockFoods.lo, env.stockFoods.hi, env.conceptCount);
	if (env.futureFirst <= env.stockToys.hi || env.futureFirst <= env.stockFoods.hi || env.futureFirst > env.conceptCount)
		return refuse(why, whyCap, "the first placeholder concept %d is not above the engine's toys (..%d) and foods (..%d) or is past the table", env.futureFirst, env.stockToys.hi, env.stockFoods.hi);
	if (!in_future(env, env.flavors) || !in_future(env, env.formats) || !in_future(env, env.newToys) || !in_future(env, env.newFoods))
		return refuse(why, whyCap, "a concept of ours (flavors %d..%d, formats %d..%d, toys %d..%d, foods %d..%d) lies outside the placeholder block %d..%d",
		              env.flavors.lo, env.flavors.hi, env.formats.lo, env.formats.hi, env.newToys.lo, env.newToys.hi, env.newFoods.lo, env.newFoods.hi, env.futureFirst, env.conceptCount - 1);
	if (empty_range(env.flavors) ? env.flavorCount != 0 : env.flavors.hi - env.flavors.lo + 1 != env.flavorCount)
		return refuse(why, whyCap, "the flavor concepts %d..%d are not as many as the flavor table's %d flavors", env.flavors.lo, env.flavors.hi, env.flavorCount);
	if (env.moreFormatCount < 0 || env.moreFormatCount > CC_MAX_MORE_FORMATS)
		return refuse(why, whyCap, "%d formats added later, not 0..%d", env.moreFormatCount, CC_MAX_MORE_FORMATS);
	if (env.moreFormatCount > 0 && nBase == 0)
		return refuse(why, whyCap, "a format added later (%d) needs the first formats switched on: its index follows theirs (formats %d..%d)", env.moreFormat[0], env.formats.lo, env.formats.hi);
	for (m = 0; m < env.moreFormatCount; m++)
		if (env.moreFormat[m] < env.futureFirst || env.moreFormat[m] >= env.conceptCount)
			return refuse(why, whyCap, "the format added later, %d, lies outside the placeholder block %d..%d", env.moreFormat[m], env.futureFirst, env.conceptCount - 1);
	if (env.pairsOn) {
		if (empty_range(env.pairs)) return refuse(why, whyCap, "the pairs are switched on but their range %d..%d is empty", env.pairs.lo, env.pairs.hi);
		int nFm = nBase, nKinds = kind_count(env), i;
		if (empty_range(env.flavors) || nFm == 0)
			return refuse(why, whyCap, "the pairs %d..%d need the flavors and the formats switched on (flavors %d..%d, formats %d..%d)", env.pairs.lo, env.pairs.hi, env.flavors.lo, env.flavors.hi, env.formats.lo, env.formats.hi);
		if (env.pairs.lo != env.conceptCount || env.pairs.hi - env.pairs.lo + 1 != env.flavorCount * nFm)
			return refuse(why, whyCap, "the pairs %d..%d are not the %d x %d numbers right past the %d-concept table", env.pairs.lo, env.pairs.hi, env.flavorCount, nFm, env.conceptCount);
		if (env.pairs.hi >= CC_TABLE_MAX)
			return refuse(why, whyCap, "the pairs end at %d, past the %d this module (and the lists record's one byte) can hold", env.pairs.hi, CC_TABLE_MAX - 1);
		if (morePairs) {
			if (env.morePairs.lo != env.pairs.hi + 1 || env.morePairs.hi - env.morePairs.lo + 1 != env.flavorCount * env.moreFormatCount)
				return refuse(why, whyCap, "the later formats' pairs %d..%d are not the %d x %d numbers appended right past the first pairs %d..%d", env.morePairs.lo, env.morePairs.hi, env.flavorCount, env.moreFormatCount, env.pairs.lo, env.pairs.hi);
			if (env.morePairs.hi >= CC_TABLE_MAX)
				return refuse(why, whyCap, "the later formats' pairs end at %d, past the %d this module (and the lists record's one byte) can hold", env.morePairs.hi, CC_TABLE_MAX - 1);
		}
		if (nKinds > CC_MAX_KINDS) return refuse(why, whyCap, "%d food kinds, more than the %d the kind tables hold", nKinds, CC_MAX_KINDS);
		nFm = nBase + env.moreFormatCount;
		for (i = 0; i < nKinds; i++) {
			if (env.kindFormat[i] < 0 || env.kindFormat[i] >= nFm)
				return refuse(why, whyCap, "food kind %d has no format (%d is not 0..%d)", kind_at(env, i), env.kindFormat[i], nFm - 1);
			if (env.kindFlavor[i] < 0 || env.kindFlavor[i] >= env.flavorCount)
				return refuse(why, whyCap, "food kind %d stands for no flavor (%d is not 0..%d)", kind_at(env, i), env.kindFlavor[i], env.flavorCount - 1);
		}
	}
	memset(cls, 0, sizeof(cls));
	if (!paint(cls, env.stockToys, CC_TOY, &clash) || !paint(cls, env.stockFoods, CC_FOOD_KIND, &clash) ||
	    !paint(cls, env.flavors, CC_FOOD_FLAVOR, &clash) || !paint(cls, env.formats, CC_FORMAT, &clash) || !paint(cls, env.newToys, CC_TOY, &clash) ||
	    !paint(cls, env.newFoods, CC_FOOD_KIND, &clash) ||
	    (env.pairsOn && !paint(cls, env.pairs, CC_FOOD_PAIR, &clash)) ||
	    (morePairs && !paint(cls, env.morePairs, CC_FOOD_PAIR, &clash)))
		return refuse(why, whyCap, "concept %d is claimed by two classes (the ranges overlap)", clash);
	for (m = 0; m < env.moreFormatCount; m++) {
		ConceptRange one; one.lo = one.hi = env.moreFormat[m];
		if (!paint(cls, one, CC_FORMAT, &clash)) return refuse(why, whyCap, "concept %d is claimed by two classes (the format added later is taken)", clash);
	}
	g_env = env; g_env.log = env.log;
	g_top = morePairs ? env.morePairs.hi + 1 : env.pairsOn ? env.pairs.hi + 1 : env.conceptCount;
	g_nFormats = nBase; g_nMore = env.moreFormatCount;
	memcpy(g_cls, cls, sizeof(g_cls));
	g_gate = false; g_liveCount = 0;
	memset(g_deadFood, 0, sizeof(g_deadFood)); g_foodScan = false;
	g_ready = true;
	if (env.moreFormatCount > 0) {
		if (morePairs) _snprintf(more, sizeof(more), "; formats added later: %d (first %d), their pairs %d..%d", env.moreFormatCount, env.moreFormat[0], env.morePairs.lo, env.morePairs.hi);
		else _snprintf(more, sizeof(more), "; formats added later: %d (first %d)", env.moreFormatCount, env.moreFormat[0]);
		more[sizeof(more) - 1] = 0;
	}
	if (env.log)
		env.log("concepts: classifier installed: toys %d..%d + %d..%d, food kinds %d..%d + %d..%d, flavors %d..%d (%d), formats %d..%d, flavor-in-format pairs %d..%d%s%s",
		        env.stockToys.lo, env.stockToys.hi, env.newToys.lo, env.newToys.hi, env.stockFoods.lo, env.stockFoods.hi, env.newFoods.lo, env.newFoods.hi, env.flavors.lo, env.flavors.hi, env.flavorCount,
		        env.formats.lo, env.formats.hi, env.pairs.lo, env.pairs.hi, !env.pairsOn ? " (off: a food kind is still a craving)" : " (on: a food craving is a flavor or a pair, never a kind)", more);
	return true;
}

bool concept_class_ready(void) { return g_ready; }

void concept_class_reset(void)
{
	memset(&g_env, 0, sizeof(g_env)); memset(g_cls, 0, sizeof(g_cls)); memset(g_live, 0, sizeof(g_live)); memset(g_deadFood, 0, sizeof(g_deadFood));
	g_ready = false; g_gate = false; g_liveCount = 0; g_top = 0; g_nFormats = 0; g_nMore = 0; g_foodScan = false;
}

ConceptClass concept_class(int c)
{
	if (!g_ready || c < 0 || c >= g_top) return CC_OTHER;
	return (ConceptClass)g_cls[c];
}

bool concept_is_toy(int c)        { return concept_class(c) == CC_TOY; }
bool concept_is_food_kind(int c)  { return concept_class(c) == CC_FOOD_KIND; }
bool concept_is_flavor(int c)     { return concept_class(c) == CC_FOOD_FLAVOR; }
bool concept_is_format(int c)     { return concept_class(c) == CC_FORMAT; }
bool concept_is_pair(int c)       { return concept_class(c) == CC_FOOD_PAIR; }
bool concept_is_food(int c)       { ConceptClass k = concept_class(c); return k == CC_FOOD_KIND || k == CC_FOOD_FLAVOR || k == CC_FOOD_PAIR; }
bool concept_craveable(int c)
{
	ConceptClass k = concept_class(c);
	return k == CC_TOY || k == CC_FOOD_FLAVOR || k == CC_FOOD_PAIR || (k == CC_FOOD_KIND && !concept_pairs_on());
}

TripClass concept_trip(int c)
{
	switch (concept_class(c)) {
	case CC_TOY:         return TRIP_TOY;
	case CC_FOOD_KIND:
	case CC_FOOD_FLAVOR:
	case CC_FOOD_PAIR:   return TRIP_FOOD;
	default:             return TRIP_NONE;
	}
}

bool concept_range_is(ConceptClass what, int first, int last)
{
	int c;
	if (!g_ready || first > last) return false;
	for (c = first; c <= last; c++) if (concept_class(c) != what) return false;
	return true;
}

int concept_food_slot(int c)
{
	int i, n = 0;
	if (!concept_is_food_kind(c)) return -1;
	for (i = 0; i < c; i++) if (g_cls[i] == CC_FOOD_KIND) n++;
	return n;
}

int concept_flavor_index(int c)
{
	if (!concept_is_flavor(c)) return -1;
	return c - g_env.flavors.lo;
}

int concept_of_flavor_index(int i)
{
	if (!g_ready || i < 0 || i >= g_env.flavorCount || empty_range(g_env.flavors)) return -1;
	return g_env.flavors.lo + i;
}

bool concept_pairs_on(void)     { return g_ready && g_env.pairsOn; }
int  concept_format_count(void) { return g_ready ? g_nFormats + g_nMore : 0; }

int concept_format_index(int c)
{
	int m;
	if (!concept_is_format(c)) return -1;
	if (!empty_range(g_env.formats) && c >= g_env.formats.lo && c <= g_env.formats.hi) return c - g_env.formats.lo;
	for (m = 0; m < g_nMore; m++) if (g_env.moreFormat[m] == c) return g_nFormats + m;
	return -1;
}

static bool more_pair(int c) { return concept_is_pair(c) && g_nMore > 0 && c >= g_env.morePairs.lo && c <= g_env.morePairs.hi; }

int concept_pair(int fi, int fm)
{
	if (!concept_pairs_on() || fi < 0 || fi >= g_env.flavorCount || fm < 0 || fm >= g_nFormats + g_nMore) return -1;
	if (fm >= g_nFormats) return g_env.morePairs.lo + g_env.flavorCount * (fm - g_nFormats) + fi;
	return g_env.pairs.lo + g_nFormats * fi + fm;
}

int concept_pair_flavor(int c)
{
	if (!concept_is_pair(c)) return -1;
	return more_pair(c) ? (c - g_env.morePairs.lo) % g_env.flavorCount : (c - g_env.pairs.lo) / g_nFormats;
}
int concept_pair_format(int c)
{
	if (!concept_is_pair(c)) return -1;
	return more_pair(c) ? g_nFormats + (c - g_env.morePairs.lo) / g_env.flavorCount : (c - g_env.pairs.lo) % g_nFormats;
}

int concept_kind_format(int kind)
{
	if (!concept_pairs_on() || !concept_is_food_kind(kind)) return -1;
	return g_env.kindFormat[kind_index(g_env, kind)];
}

int concept_kind_flavor(int kind)
{
	if (!concept_pairs_on() || !concept_is_food_kind(kind)) return -1;
	return g_env.kindFlavor[kind_index(g_env, kind)];
}

int concept_food_upgrade(int c)
{
	if (!concept_pairs_on() || !concept_is_food_kind(c)) return c;
	return concept_pair(concept_kind_flavor(c), concept_kind_format(c));
}

bool concept_food_satisfies(int want, int kind, int fi)
{
	if (!concept_is_food_kind(kind)) return false;
	if (concept_is_food_kind(want)) {
		if (!concept_pairs_on()) return want == kind;
		want = concept_food_upgrade(want);
	}
	if (concept_is_flavor(want)) return fi >= 0 && fi == concept_flavor_index(want);
	if (concept_is_pair(want))   return fi >= 0 && fi == concept_pair_flavor(want) && concept_kind_format(kind) == concept_pair_format(want);
	return false;
}

bool concept_live_set(const int *list, unsigned n, char *why, unsigned whyCap)
{
	unsigned char live[CC_TABLE_MAX]; unsigned i, count = 0;
	if (!g_ready) return refuse(why, whyCap, "the classifier is not installed");
	if (!list || n == 0) return refuse(why, whyCap, "no live toy concepts were found: the scan found nothing, so the gate stays off");
	memset(live, 0, sizeof(live));
	for (i = 0; i < n; i++) {
		if (!concept_is_toy(list[i])) return refuse(why, whyCap, "live concept %d is not a toy concept", list[i]);
		if (!live[list[i]]) { live[list[i]] = 1; count++; }
	}
	memcpy(g_live, live, sizeof(g_live)); g_liveCount = count; g_gate = true;
	return true;
}

void concept_live_all(void) { memset(g_live, 0, sizeof(g_live)); g_liveCount = 0; g_gate = false; }
bool concept_gate_on(void) { return g_gate; }

bool concept_toy_live(int c)
{
	if (!concept_is_toy(c)) return false;
	return !g_gate || g_live[c] != 0;
}

static bool our_food(int c) { return concept_is_food_kind(c) && !empty_range(g_env.newFoods) && c >= g_env.newFoods.lo && c <= g_env.newFoods.hi; }

bool concept_our_food_usable(int c)
{
	if (!our_food(c)) return false;
	return !concept_pairs_on() || concept_is_pair(concept_food_upgrade(c));
}

void concept_live_foods(const int *list, unsigned n)
{
	int c; unsigned i;
	if (!g_ready) return;
	for (c = 0; c < g_env.conceptCount; c++) g_deadFood[c] = our_food(c) ? 1 : 0;
	for (i = 0; list && i < n; i++) if (our_food(list[i])) g_deadFood[list[i]] = 0;
	g_foodScan = true;
}

static bool more_pair_served(int c)
{
	int r, n = kind_count(g_env);
	if (!g_foodScan) return false;
	for (r = 0; r < n && r < CC_MAX_KINDS; r++)
		if (!g_deadFood[kind_at(g_env, r)] && concept_pair(g_env.kindFlavor[r], g_env.kindFormat[r]) == c) return true;
	return false;
}

bool concept_food_live(int c) { return concept_is_food(c) && !g_deadFood[c] && (!more_pair(c) || more_pair_served(c)); }

unsigned concept_toys(int *out, unsigned cap, bool liveOnly)
{
	unsigned n = 0; int c;
	if (!g_ready || !out) return 0;
	for (c = 0; c < g_env.conceptCount && n < cap; c++)
		if (g_cls[c] == CC_TOY && (!liveOnly || concept_toy_live(c))) out[n++] = c;
	return n;
}

unsigned concept_live_count(void)
{
	int c; unsigned n = 0;
	if (!g_ready) return 0;
	if (g_gate) return g_liveCount;
	for (c = 0; c < g_env.conceptCount; c++) if (g_cls[c] == CC_TOY) n++;
	return n;
}

unsigned concept_foods(int *out, unsigned cap)
{
	unsigned n = 0; int c;
	if (!g_ready || !out) return 0;
	if (!concept_pairs_on())
		for (c = 0; c < g_top && n < cap; c++) if (g_cls[c] == CC_FOOD_KIND && !g_deadFood[c]) out[n++] = c;
	for (c = 0; c < g_top && n < cap; c++) if (g_cls[c] == CC_FOOD_FLAVOR) out[n++] = c;
	for (c = 0; c < g_top && n < cap; c++) if (g_cls[c] == CC_FOOD_PAIR && (!more_pair(c) || more_pair_served(c))) out[n++] = c;
	return n;
}
