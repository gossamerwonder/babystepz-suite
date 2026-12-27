#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "flavor.h"
#include "conceptclass.h"

#define MAX_BORN     16
#define BORN_SECS    180
#define MAX_FAULTS   3
#define MAX_NOTED    64
#define MAX_CONCEPTS FL_MAX_FOOD_CONCEPTS
#define MAX_MAPPED   64
#define CACHE_SECS   1
#define STALE_SECS   5
#define LOG_LESSONS  30
#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

const FlavorDef FL_TABLE[FL_NFLAVORS] = {
	{ "cookie/sweet", 1 },  { "apples", 3 },   { "vegetables", 4 },  { "milk", 5 },    { "peas", 6 },
	{ "bananas", 7 },       { "oranges", 14 }, { "meat (pork/beef)", 15 }, { "meat (chicken/poultry)", 16 },
	{ "oatmeal", 18 },      { "carrots", 24 }, { "bread", 25 },      { "chocolate", 26 }, { "vanilla", 28 },
	{ "carb", 29 },         { "tomato", 30 },  { "dairy-cheese", 31 },
};
#define FL_MILK_VALUE 5

static FlavorEnv   g_env;
static bool        g_live = false;
static FlavorStats g_st;
static int         g_cf[MAX_CONCEPTS];
static struct Born { void *baby; unsigned t0; } g_born[MAX_BORN];
static unsigned    g_nborn = 0;
static unsigned char g_noted[MAX_NOTED][16];
static unsigned    g_nnoted = 0;
static unsigned    g_logged = 0;
#define MAX_CHECKED  64
static unsigned char g_checked[MAX_CHECKED][16];
static unsigned    g_nchecked = 0, g_checkNext = 0;
static struct Mapped { void *pers, *baby; unsigned lastSeen, seenAt; bool cached, ours; unsigned readAt; TasteBlock block; } g_map[MAX_MAPPED];
static unsigned    g_mapClock = 0;

static const char HEXD[] = "0123456789abcdef";
static void hex16(const unsigned char *g, char *out)
{
	unsigned i;
	for (i = 0; i < 16; i++) { out[2 * i] = HEXD[g[i] >> 4]; out[2 * i + 1] = HEXD[g[i] & 15]; }
	out[32] = 0;
}

static void logf_(const char *fmt, ...)
{
	char buf[500]; va_list ap;
	if (!g_env.log) return;
	va_start(ap, fmt); _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap); buf[sizeof(buf) - 1] = 0;
	g_env.log("%s", buf);
}

int flavor_index(int adj7)
{
	int i;
	for (i = 0; i < FL_NFLAVORS; i++) if (FL_TABLE[i].value == adj7) return i;
	return -1;
}

static int clamp100(int v) { return v > 100 ? 100 : v < -100 ? -100 : v; }

void flavor_roll(unsigned (*random)(void), int likePct, int hatePct, TasteBlock *b)
{
	int i, v, r;
	memset(b, 0, sizeof(*b));
	b->kind = TS_KIND_REAL; b->count = FL_NFLAVORS; b->tableVersion = FL_TABLE_VERSION;
	for (i = 0; i < FL_NFLAVORS; i++) {
		r = (int)(random() % 100u);
		if (r < likePct)                  v = 60 + (int)(random() % 41u);
		else if (r < likePct + hatePct)   v = -(60 + (int)(random() % 41u));
		else                              v = -25 + (int)(random() % 51u);
		if (FL_TABLE[i].value == FL_MILK_VALUE && v < 0) v = 0;
		b->inborn[i] = (signed char)v;
	}
}

static void fresh(TasteBlock *b)
{
	memset(b, 0, sizeof(*b));
	b->kind = TS_KIND_REAL; b->count = FL_NFLAVORS; b->tableVersion = FL_TABLE_VERSION;
}

static TaResult read_ours(void *baby, TasteBlock *tb)
{
	TaResult r = g_env.readBlock(baby, tb);
	if (r == TA_REAL && (tb->count != FL_NFLAVORS || tb->tableVersion != FL_TABLE_VERSION)) r = TA_OTHER;
	return r;
}

static void left_alone(void *baby, const char *why)
{
	unsigned i; unsigned char g[16]; char gh[33];
	g_st.leftAlone++;
	memcpy(g, (char *)baby + g_env.offGuid, 16);
	for (i = 0; i < g_nnoted; i++) if (!memcmp(g_noted[i], g, 16)) return;
	if (g_nnoted < MAX_NOTED) memcpy(g_noted[g_nnoted++], g, 16);
	hex16(g, gh);
	logf_("flavor: baby %s: her taste block is not ours to change (%s); left alone", gh, why);
}

static int slot_of(int concept) { int s = concept_food_slot(concept); return s < MAX_CONCEPTS ? s : -1; }
static bool in_range(int concept) { return slot_of(concept) >= 0; }
static void fault(unsigned code, const char *where);

static int get_flavor(void *sprite, int concept)
{
	int v, f;
	if (sprite && g_env.adj7 && g_env.adj7(sprite, &v)) {
		f = flavor_index(v);
		if (f >= 0) { if (in_range(concept)) g_cf[slot_of(concept)] = f; return f; }
	}
	if (!in_range(concept)) return -1;
	f = g_cf[slot_of(concept)];
	if (f >= 0) return f;
	if (!g_env.byConcept) return -1;
	f = g_env.conceptFlavor[slot_of(concept)];
	if (f >= 0) g_st.byConceptUsed++;
	return f;
}

int flavor_of(void *sprite, int concept) { return g_live ? get_flavor(sprite, concept) : -1; }

static Mapped *map_find_baby(void *baby)
{
	unsigned i;
	for (i = 0; i < MAX_MAPPED; i++) if (g_map[i].baby == baby) return &g_map[i];
	return NULL;
}

static void cache_drop(void *baby)
{
	Mapped *m = map_find_baby(baby);
	if (m) m->cached = false;
}

static void map_baby(void *baby)
{
	void *pers; unsigned i, oldest = 0; Mapped *m;
	pers = g_env.personality ? g_env.personality(baby) : NULL;
	if (!pers) return;
	g_mapClock++;
	m = map_find_baby(baby);
	if (m && m->pers == pers) { m->lastSeen = g_mapClock; m->seenAt = g_env.now(); return; }
	for (i = 0; i < MAX_MAPPED && !m; i++) if (g_map[i].pers == pers) m = &g_map[i];
	if (!m) {
		for (i = 1; i < MAX_MAPPED; i++) if (g_map[i].lastSeen < g_map[oldest].lastSeen) oldest = i;
		m = &g_map[oldest];
	}
	memset(m, 0, sizeof(*m));
	m->pers = pers; m->baby = baby; m->lastSeen = g_mapClock; m->seenAt = g_env.now();
	g_st.babiesMapped++;
}

static int draw_inner(void *pers, void *sprite)
{
	unsigned i, t; int concept = -1, f, taste; Mapped *m = NULL; TasteBlock tb;
	if (!g_env.concept(sprite, &concept) || !in_range(concept)) { g_st.drawNotFood++; return 0; }
	f = get_flavor(sprite, concept);
	if (f < 0) { g_st.drawNoFlavor++; return 0; }
	for (i = 0; i < MAX_MAPPED; i++) if (g_map[i].pers == pers && g_map[i].baby) { m = &g_map[i]; break; }
	t = g_env.now();
	if (!m || t - m->seenAt > STALE_SECS) { g_st.drawNoBaby++; return 0; }
	if (!m->cached || t - m->readAt >= CACHE_SECS) {
		g_st.blockReads++;
		m->ours = read_ours(m->baby, &tb) == TA_REAL;
		if (m->ours) m->block = tb;
		m->cached = true; m->readAt = t;
	}
	if (!m->ours) { g_st.drawNoBlock++; return 0; }
	taste = clamp100(m->block.inborn[f] + m->block.learned[f]);
	taste = taste * g_env.drawPct / 100;
	if (taste) g_st.drawAdded++;
	return taste;
}

int flavor_draw_add(void *pers, void *sprite)
{
	unsigned code = 0; int r = 0;
	if (!g_live || !g_env.draw || !pers || !sprite) return 0;
	g_st.drawAsked++;
	__try { r = draw_inner(pers, sprite); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_draw_add"); r = 0; }
	return r;
}

static int share(int step)
{
	int a = step < 0 ? -step : step, d;
	if (!a) return 0;
	d = (a * g_env.sharePct + 99) / 100;
	return step < 0 ? -d : d;
}

static int born_find(void *baby)
{
	unsigned i;
	for (i = 0; i < g_nborn; i++) if (g_born[i].baby == baby) return (int)i;
	return -1;
}

static void born_drop(int i) { g_born[i] = g_born[--g_nborn]; }

static void settle_born(void *baby)
{
	int i = born_find(baby); TasteBlock tb, b; TaResult r; unsigned t; char gh[33]; unsigned char g[16];
	if (i < 0) return;
	t = g_env.now();
	r = read_ours(baby, &tb);
	if (r == TA_UNREADY) {
		if (t - g_born[i].t0 > BORN_SECS) { g_st.bornDropped++; born_drop(i); logf_("flavor: a new baby never had a genome within %d s; no inborn taste rolled", BORN_SECS); }
		return;
	}
	if (r == TA_NONE) {
		memcpy(g, (char *)baby + g_env.offGuid, 16); hex16(g, gh);
		flavor_roll(g_env.random, g_env.likePct, g_env.hatePct, &b);
		cache_drop(baby);
		if (g_env.writeBlock(baby, &b)) {
			unsigned n = 0; int k, likes = 0, hates = 0;
			g_st.rolled++;
			for (k = 0; k < FL_NFLAVORS; k++) { if (b.inborn[k] >= 60) likes++; else if (b.inborn[k] <= -60) hates++; n++; }
			logf_("flavor: new baby %s given her inborn tastes: %d strong likes, %d strong dislikes of %u flavors (the rest mild); written to her genome, her phenotype untouched", gh, likes, hates, n);
			if (g_env.note) g_env.note("flavor_born,%s,likes=%d,hates=%d", gh, likes, hates);
		} else {
			g_st.writeFails++; g_st.bornDropped++;
			logf_("flavor: new baby %s: the taste block would not write; no inborn taste", gh);
		}
		born_drop(i);
		return;
	}
	g_st.bornDropped++; born_drop(i);
	if (r == TA_REAL) logf_("flavor: a new baby already carries a taste block; left as it is");
	else left_alone(baby, r == TA_OTHER ? "a test, damaged or foreign block, or another table's" : "her genome has not the pinned shape");
}

static void fault(unsigned code, const char *where)
{
	g_st.faults++;
	logf_("flavor: exception 0x%08X in %s%s", code, where, g_st.faults >= MAX_FAULTS ? "; flavor is OFF for the rest of this session" : "");
	if (g_env.note) g_env.note("fault,,piece=flavor,code=%08X,note=%s", code, where);
	if (g_st.faults >= MAX_FAULTS) g_live = false;
}

void flavor_born(void *baby)
{
	unsigned code = 0, t; int i;
	if (!g_live || !g_env.learn || !baby) return;
	__try {
		t = g_env.now();
		g_st.marked++;
		i = born_find(baby);
		if (i >= 0) { g_born[i].t0 = t; return; }
		for (i = 0; i < (int)g_nborn; ) { if (t - g_born[i].t0 > 2 * BORN_SECS) born_drop(i); else i++; }
		if (g_nborn >= MAX_BORN) born_drop(0);
		g_born[g_nborn].baby = baby; g_born[g_nborn].t0 = t; g_nborn++;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_born"); }
}

static void check_older(void *baby)
{
	TasteBlock tb, b; TaResult r; unsigned char g[16]; char gh[33]; unsigned i; int k, likes = 0, hates = 0; bool hadBlock;
	if (born_find(baby) >= 0) return;
	memcpy(g, (char *)baby + g_env.offGuid, 16);
	for (i = 0; i < g_nchecked; i++) if (!memcmp(g_checked[i], g, 16)) return;
	r = read_ours(baby, &tb);
	if (r == TA_UNREADY) return;
	memcpy(g_checked[g_nchecked < MAX_CHECKED ? g_nchecked++ : (g_checkNext++ % MAX_CHECKED)], g, 16);
	g_st.olderChecked++;
	if (r == TA_REAL) { for (k = 0; k < FL_NFLAVORS && tb.inborn[k] == 0; k++) {} if (k < FL_NFLAVORS) return; }
	else if (r != TA_NONE) return;
	hadBlock = r == TA_REAL;
	flavor_roll(g_env.random, g_env.likePct, g_env.hatePct, &b);
	if (hadBlock) memcpy(b.learned, tb.learned, sizeof(b.learned));
	hex16(g, gh);
	cache_drop(baby);
	if (!g_env.writeBlock(baby, &b)) { g_st.writeFails++; logf_("flavor: baby %s (not new): the taste block would not write; no inborn taste", gh); return; }
	g_st.olderRolled++;
	for (k = 0; k < FL_NFLAVORS; k++) { if (b.inborn[k] >= 60) likes++; else if (b.inborn[k] <= -60) hates++; }
	logf_("flavor: baby %s (not new) had no inborn tastes%s: given them once, %d strong likes, %d strong dislikes of %d flavors (the rest mild)%s; written to her genome, her phenotype untouched",
	      gh, hadBlock ? " (her block's were all 0)" : " (no taste block)", likes, hates, FL_NFLAVORS, hadBlock ? ", what she learned kept" : "");
	if (g_env.note) g_env.note("flavor_older,%s,likes=%d,hates=%d,had_block=%d", gh, likes, hates, hadBlock ? 1 : 0);
}

void flavor_tick(void *baby)
{
	unsigned code = 0;
	if (!g_live || !baby) return;
	if (!g_nborn && !g_env.draw && !(g_env.rollOlder && g_env.learn)) return;
	__try {
		if (g_env.draw) map_baby(baby);
		if (g_nborn) settle_born(baby);
		if (g_env.rollOlder && g_env.learn) check_older(baby);
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_tick"); }
}

static void fed_inner(void *baby, void *sprite, int concept, int step, const char *why)
{
	TasteBlock tb, b; TaResult r; int f, delta, old, nv; bool made = false; char gh[33]; unsigned char g[16];
	if (!in_range(concept)) { g_st.notFood++; return; }
	settle_born(baby);
	f = get_flavor(sprite, concept);
	if (f < 0) { g_st.noFlavor++; return; }
	delta = share(step);
	if (!delta) return;
	r = read_ours(baby, &tb);
	if (r == TA_NONE)       { fresh(&b); made = true; }
	else if (r == TA_REAL)  b = tb;
	else if (r == TA_UNREADY) { g_st.unready++; return; }
	else { left_alone(baby, r == TA_OTHER ? "a test, damaged or foreign block, or another table's" : "her genome has not the pinned shape"); return; }
	old = b.learned[f];
	nv = clamp100(old + delta);
	if (nv == old) { g_st.atLimit++; return; }
	b.learned[f] = (signed char)nv;
	memcpy(g, (char *)baby + g_env.offGuid, 16); hex16(g, gh);
	cache_drop(baby);
	if (!g_env.writeBlock(baby, &b)) { g_st.writeFails++; logf_("flavor: baby %s: the taste block would not write; the lesson is lost", gh); return; }
	g_st.learned++;
	if (made) {
		g_st.blocksMade++;
		logf_("flavor: baby %s had no taste block (she is not new): given one, every inborn taste neutral (0), to learn from now on; written to her genome, her phenotype untouched", gh);
	}
	if (g_env.note) g_env.note("flavor_learn,%s,flavor=%s,from=%s,step=%d,delta=%d,learned=%d,inborn=%d", gh, FL_TABLE[f].name, why ? why : "fed", step, delta, nv, b.inborn[f]);
	if (g_logged < LOG_LESSONS) {
		g_logged++;
		logf_("flavor: baby %s learned %s %+d (%s) to %d; her inborn taste for it is %d%s", gh, FL_TABLE[f].name, delta, why ? why : "fed", nv, b.inborn[f],
		      g_logged == LOG_LESSONS ? "  [the log stops listing lessons here; the trace has every one]" : "");
	}
}

void flavor_fed(void *baby, void *sprite, int concept, int step, const char *why)
{
	unsigned code = 0;
	if (!g_live || !g_env.learn || !baby) return;
	g_st.fed++;
	__try { fed_inner(baby, sprite, concept, step, why); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_fed"); }
}

static int appeal_inner(void *baby, void *sprite, int concept, int value)
{
	TasteBlock tb; int f, v;
	f = get_flavor(sprite, concept);
	if (f < 0) return value;
	if (read_ours(baby, &tb) != TA_REAL) return value;
	v = clamp100(value + tb.inborn[f] + tb.learned[f]);
	if (v != value) g_st.appealMoved++;
	return v;
}

int flavor_appeal(void *baby, void *sprite, int concept, int value)
{
	unsigned code = 0; int r = value;
	if (!g_live || !g_env.lists || !baby) return value;
	g_st.appealCalls++;
	__try { r = appeal_inner(baby, sprite, concept, value); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_appeal"); r = value; }
	return r;
}

bool flavor_taste(void *baby, void *sprite, int concept, int *taste)
{
	unsigned code = 0; bool ok = false; TasteBlock tb; int f;
	if (!g_live || !baby || !taste) return false;
	__try {
		f = get_flavor(sprite, concept);
		if (f >= 0 && read_ours(baby, &tb) == TA_REAL) { *taste = clamp100(tb.inborn[f] + tb.learned[f]); ok = true; }
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_taste"); ok = false; }
	return ok;
}

int flavor_hate(void *baby, int f, int *taste)
{
	unsigned code = 0; int r = -1; TasteBlock tb;
	if (!g_live || !baby || f < 0 || f >= FL_NFLAVORS) return -1;
	__try {
		if (read_ours(baby, &tb) == TA_REAL) {
			int t = clamp100(tb.inborn[f] + tb.learned[f]);
			if (taste) *taste = t;
			r = (FL_TABLE[f].value != FL_MILK_VALUE && t < -g_env.strongLine) ? 1 : 0;
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_hate"); r = -1; }
	return r;
}

static void interval_inner(void *baby, unsigned intervalNo)
{
	TasteBlock b; int i, eased = 0, faded = 0, strong = 0; bool changed = false;
	bool ord = g_env.likeFade && g_env.likeFadeRatio && intervalNo % g_env.likeFadeRatio == 0;
	bool str = g_env.likeFade && g_env.likeFadeRatio && g_env.strongLikeRatio && intervalNo % (g_env.likeFadeRatio * g_env.strongLikeRatio) == 0;
	if (read_ours(baby, &b) != TA_REAL) return;
	for (i = 0; i < FL_NFLAVORS; i++) {
		int v = b.learned[i];
		if (v < 0)                              { b.learned[i] = (signed char)(v + 1); eased++; }
		else if (v > 0 && v < g_env.strongLine) { if (!ord) continue; b.learned[i] = (signed char)(v - 1); faded++; }
		else if (v >= g_env.strongLine)         { if (!str) continue; b.learned[i] = (signed char)(v - 1); strong++; }
		else continue;
		changed = true;
	}
	if (!changed) return;
	cache_drop(baby);
	if (!g_env.writeBlock(baby, &b)) { g_st.writeFails++; return; }
	g_st.relaxedBabies++; g_st.eased += eased; g_st.faded += faded; g_st.strongFaded += strong;
}

void flavor_interval(void *baby, unsigned intervalNo)
{
	unsigned code = 0;
	if (!g_live || !g_env.learn || !g_env.relax || !baby) return;
	g_st.intervals++;
	__try { interval_inner(baby, intervalNo); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code, "flavor_interval"); }
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool flavor_install(const FlavorEnv &env, char *why, unsigned cap)
{
	int i, j; static const int taken[] = { 0, 2, 8, 9, 10, 12, 13, 27 };
	if (g_live) return refuse(why, cap, "already installed");
	if (!env.learn && !env.lists && !env.draw) return refuse(why, cap, "learn_flavor, flavor_lists and flavor_draw are all off");
	if (!env.readBlock || !env.writeBlock || !env.adj7 || !env.now || !env.random) return refuse(why, cap, "an engine function or the clock or the dice is missing");
	if (env.foodLast < env.foodFirst || env.foodLast - env.foodFirst + 1 > MAX_CONCEPTS) return refuse(why, cap, "the food concept range is empty or wider than the table holds");
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed (conceptclass.h): it says which concepts are foods");
	if (!concept_range_is(CC_FOOD_KIND, env.foodFirst, env.foodLast)) return refuse(why, cap, "the concept classifier does not agree that the food range is all food kinds");
	if (concept_food_slot(env.foodFirst) != 0) return refuse(why, cap, "the food range does not start at the classifier's first food kind");
	if (env.sharePct < 1 || env.sharePct > 100) return refuse(why, cap, "flavor_share_pct is outside 1..100");
	if (env.likePct < 0 || env.hatePct < 0 || env.likePct + env.hatePct > 100) return refuse(why, cap, "flavor_like_pct and flavor_hate_pct must not be negative or add to more than 100");
	if (env.strongLine < 1) return refuse(why, cap, "the strong line is under 1");
	if (env.draw && (env.drawPct < 1 || env.drawPct > 100)) return refuse(why, cap, "flavor_draw_pct is outside 1..100");
	if (env.draw && (!env.concept || !env.personality)) return refuse(why, cap, "the draw needs the sprite's word concept and the baby's Personality");
	if (env.byConcept) {
		int k, any = 0;
		for (k = 0; k < MAX_CONCEPTS; k++) {
			if (env.conceptFlavor[k] < -1 || env.conceptFlavor[k] >= FL_NFLAVORS) return refuse(why, cap, "a food concept's flavor is not a row of the flavor table");
			if (env.conceptFlavor[k] >= 0) any = 1;
		}
		if (!any) return refuse(why, cap, "flavor_by_concept is on, but no food concept has a flavor");
	}
	for (i = 0; i < FL_NFLAVORS; i++) {
		for (j = 0; j < i; j++) if (FL_TABLE[j].value == FL_TABLE[i].value) return refuse(why, cap, "the flavor table holds one adjective value twice");
		for (j = 0; j < (int)(sizeof(taken) / sizeof(taken[0])); j++) if (FL_TABLE[i].value == taken[j]) return refuse(why, cap, "the flavor table uses an adjective-7 value the engine already uses for something else");
		if (FL_TABLE[i].value < 0 || FL_TABLE[i].value > 31) return refuse(why, cap, "a flavor value is outside 0..31 (a taste gene holds 32 states)");
	}
	g_env = env;
	memset(&g_st, 0, sizeof(g_st));
	for (i = 0; i < MAX_CONCEPTS; i++) g_cf[i] = -1;
	g_nborn = 0; g_nnoted = 0; g_logged = 0; g_nchecked = 0; g_checkNext = 0;
	memset(g_map, 0, sizeof(g_map)); g_mapClock = 0;
	g_live = true;
	return true;
}

bool flavor_live(void) { return g_live; }
void flavor_stats(FlavorStats *out) { *out = g_st; }

void flavor_remove(void)
{
	g_live = false; g_nborn = 0; g_nnoted = 0; g_logged = 0; g_nchecked = 0; g_checkNext = 0;
	memset(g_map, 0, sizeof(g_map)); g_mapClock = 0;
	memset(&g_st, 0, sizeof(g_st));
	memset(&g_env, 0, sizeof(g_env));
}

void flavor_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap - 1, "flavor: %u new babies marked, %u given inborn tastes (%u dropped); %u feedings seen, %u moved a flavor (%u had no flavor of ours, %u gave an existing baby her block, %u at the limit); "
	          "appeal asked %u times, moved %u; %u flavors taken from a food's concept; draw asked %u times (%u not a food, %u no flavor, %u no baby yet, %u no block, %u added; %u block reads, %u babies mapped); "
	          "relax %u intervals (%u babies, %u eased, %u faded, %u strong faded); left alone %u, genome not ready %u, write failures %u, faults %u",
	          g_st.marked, g_st.rolled, g_st.bornDropped, g_st.fed, g_st.learned, g_st.noFlavor, g_st.blocksMade, g_st.atLimit,
	          g_st.appealCalls, g_st.appealMoved, g_st.byConceptUsed, g_st.drawAsked, g_st.drawNotFood, g_st.drawNoFlavor, g_st.drawNoBaby, g_st.drawNoBlock, g_st.drawAdded,
	          g_st.blockReads, g_st.babiesMapped,
	          g_st.intervals, g_st.relaxedBabies, g_st.eased, g_st.faded, g_st.strongFaded,
	          g_st.leftAlone, g_st.unready, g_st.writeFails, g_st.faults);
	out[cap - 1] = 0;
}
