#define NOMINMAX
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "mood.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef unsigned char (__fastcall *FnIsBaby)(void *self, void *);
typedef int           (__fastcall *FnBio)(void *self, void *, void *s, int which);

static MoodEnv  g_env;
static bool     g_installed, g_on;
static MoodStats g_st;

enum { GC_MISMATCH = -1, GC_NONE = 0, GC_PLAY, GC_COMFORT };
static char     g_names[2][MOOD_MAX_NAMES][MOOD_NAME_LEN];
static unsigned g_nNames[2];
static bool     g_seen[2][MOOD_MAX_NAMES];

struct GoalClass { const char *name; int cls; bool known; };
static GoalClass g_cls[128];
static unsigned  g_mismatchLogged;

struct MoodRec {
	void         *self;
	unsigned char guid[16];
	double        e;
	unsigned      lastMs;
	bool          started;
	unsigned      up, down;
	unsigned      dislikes;
	unsigned      likes;
	unsigned      bodyMs;
	MoodParts     parts;
	unsigned      noteMs;
	bool          noted;
	unsigned      play, comfort;
	int           playTerm, comfortTerm;
	unsigned      lastUse;
	int           temper;
	bool          warmed;
};
#define RECS 64
static MoodRec  g_recs[RECS];
static unsigned g_recClock;

#define BODY_EVERY_MS   250u
#define NOTE_EVERY_MS 15000u

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void label(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int round_half_away(double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); }

static bool letters_only(const char *s)
{
	if (!*s) return false;
	for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'))) return false;
	return true;
}

static bool parse_list(const char *list, int which, const char *iniName, char *why, unsigned cap)
{
	const char *p = list ? list : "", *e; char item[MOOD_NAME_LEN]; unsigned n, k;
	static const char *const NEVER[] = { "eat", "sleep", "poop", "bathtub", "changingTable", "highchair", "inCrib" };
	g_nNames[which] = 0;
	for (;;) {
		while (*p == ' ' || *p == '\t') p++;
		if (!*p) break;
		e = p; while (*e && *e != ',') e++;
		n = (unsigned)(e - p);
		while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
		if (n) {
			if (n >= MOOD_NAME_LEN) return refuse(why, cap, "%s: a name is %u characters; at most %d", iniName, n, MOOD_NAME_LEN - 1);
			memcpy(item, p, n); item[n] = 0;
			if (!letters_only(item)) return refuse(why, cap, "%s: \"%s\" is not a goal name (letters only, as the engine names its goals: cry, playBlocks, ...)", iniName, item);
			for (k = 0; k < sizeof(NEVER) / sizeof(NEVER[0]); k++)
				if (!_stricmp(item, NEVER[k])) return refuse(why, cap, "%s names \"%s\": eat, sleep, poop and the care goals (bathtub, changingTable, highchair, inCrib) are never touched by the mood", iniName, item);
			for (k = 0; k < g_nNames[which]; k++)
				if (!strcmp(g_names[which][k], item)) return refuse(why, cap, "%s names \"%s\" twice", iniName, item);
			if (g_nNames[which] >= MOOD_MAX_NAMES) return refuse(why, cap, "%s: more than %d names", iniName, MOOD_MAX_NAMES);
			strcpy(g_names[which][g_nNames[which]++], item);
		}
		if (!*e) break;
		p = e + 1;
	}
	return true;
}

static int find_name(int which, const char *name)
{
	unsigned k;
	for (k = 0; k < g_nNames[which]; k++) if (!strcmp(g_names[which][k], name)) return (int)k;
	return -1;
}

static int classify(void *goal, int index)
{
	int gi = AT(goal, g_env.offGoalIndex, int), k, cls = GC_NONE;
	const char *name = AT(goal, g_env.offGoalName, const char *);
	char buf[MOOD_NAME_LEN];
	if (gi != index) {
		g_st.indexMismatch++;
		if (g_env.log && g_mismatchLogged++ < 3)
			g_env.log("mood: a goal at loop index %d says its registry index is %d; that goal gets no mood term (each such goal is counted)", index, gi);
		return GC_MISMATCH;
	}
	if (index < 0 || index >= (int)(sizeof(g_cls) / sizeof(g_cls[0]))) return GC_NONE;
	GoalClass &c = g_cls[index];
	if (c.known && c.name == name) return c.cls;
	c.known = true; c.name = name; c.cls = GC_NONE;
	if (!name) return GC_NONE;
	strncpy(buf, name, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
	if ((k = find_name(0, buf)) >= 0)      { cls = GC_PLAY;    g_seen[0][k] = true; }
	else if ((k = find_name(1, buf)) >= 0) { cls = GC_COMFORT; g_seen[1][k] = true; }
	c.cls = cls;
	if (g_env.note) g_env.note("mood_goal,,index=%d,name=%s,group=%s", index, buf, cls == GC_PLAY ? "play" : cls == GC_COMFORT ? "comfort" : "none");
	return cls;
}

static MoodRec *rec(void *self, bool create)
{
	unsigned i, oldest = 0; const unsigned char *g = (const unsigned char *)self + g_env.offGuid;
	for (i = 0; i < RECS; i++) {
		if (g_recs[i].self != self) continue;
		if (memcmp(g_recs[i].guid, g, 16)) break;
		g_recs[i].lastUse = ++g_recClock;
		return &g_recs[i];
	}
	if (!create) return NULL;
	if (i == RECS) {
		for (i = 0; i < RECS; i++) if (!g_recs[i].self) break;
		if (i == RECS) { for (i = 1; i < RECS; i++) if (g_recs[i].lastUse < g_recs[oldest].lastUse) oldest = i; i = oldest; }
	}
	memset(&g_recs[i], 0, sizeof(MoodRec));
	g_recs[i].self = self; memcpy(g_recs[i].guid, g, 16); g_recs[i].lastUse = ++g_recClock;
	g_recs[i].parts.tired = g_recs[i].parts.hunger = g_recs[i].parts.sick = -1;
	g_recs[i].parts.dirt = g_recs[i].parts.dirtiness = -1;
	g_recs[i].parts.energy = g_recs[i].parts.fullness = g_recs[i].parts.sickness = -1;
	g_st.babies++;
	return &g_recs[i];
}

static void decay(MoodRec *r, unsigned now)
{
	if (!r->started) { r->started = true; r->lastMs = now; return; }
	if (r->e != 0.0 && now != r->lastMs) {
		r->e *= pow(0.5, (double)(unsigned)(now - r->lastMs) / (g_env.halfLife * 1000.0));
		if (fabs(r->e) < 0.005) r->e = 0.0;
	}
	r->lastMs = now;
}

static void read_body(void *self, MoodParts *p)
{
	FnBio bio = (FnBio)(*(void ***)self)[g_env.vslotBiorhythm];
	int energy, full, sickness, tired, hunger, sick, worst, dirt, dirtiness, span = g_env.hungryFrom - g_env.hungryAt;
	g_st.bodyReads++;
	energy   = bio(self, 0, self, g_env.bioEnergy);
	full     = bio(self, 0, self, g_env.bioFullness);
	sickness = bio(self, 0, self, g_env.bioSickness);
	tired  = clampi(g_env.tiredScale * (g_env.tiredFrom - energy), 0, 100);
	hunger = clampi((g_env.hungryFrom - full) * 100 / span, 0, 100);
	sick   = sickness >= g_env.sickFrom ? clampi(sickness, 0, 100) : 0;
	worst  = tired > hunger ? tired : hunger;
	if (sick > worst) worst = sick;
	if (g_env.fromDirt && (!g_env.dirtOn || g_env.dirtOn())) {
		dirtiness = bio(self, 0, self, g_env.bioDirt);
		dirt = dirtiness > g_env.dirtyFrom ? clampi((dirtiness - g_env.dirtyFrom) * 100 / (100 - g_env.dirtyFrom), 0, 100) : 0;
		if (dirt > worst) worst = dirt;
	} else dirt = dirtiness = -1;
	p->energy = energy; p->fullness = full; p->sickness = sickness;
	p->tired = tired; p->hunger = hunger; p->sick = sick;
	p->dirt = dirt; p->dirtiness = dirtiness;
	p->needy = worst > 0;
	p->body = worst * g_env.bodyWeight / 100;
}

static void compute(void *self, MoodRec *r, unsigned now, bool fresh)
{
	int e;
	decay(r, now);
	r->parts.emotional = e = round_half_away(r->e);
	if (g_env.fromBody) {
		if (fresh || !r->bodyMs || (unsigned)(now - r->bodyMs) >= BODY_EVERY_MS) { read_body(self, &r->parts); r->bodyMs = now ? now : 1; }
	} else {
		r->parts.body = 0; r->parts.needy = false;
		r->parts.tired = r->parts.hunger = r->parts.sick = r->parts.energy = r->parts.fullness = r->parts.sickness = -1;
		r->parts.dirt = r->parts.dirtiness = -1;
	}
	r->parts.capped = g_env.needy && r->parts.needy && e > 0;
	if (r->parts.capped) e = 0;
	r->parts.mood = clampi(e - r->parts.body, -100, 100);
	r->parts.temper = r->temper;
	e = clampi(r->parts.mood + r->temper, -100, 100);
	if (g_env.needy && r->parts.needy && e > 0) e = 0;
	r->parts.used = e;
}

static void fault(const char *where, unsigned code)
{
	g_on = false; g_st.faults++;
	if (g_env.log) g_env.log("mood: exception 0x%08X in %s; the mood (M7) is OFF for the rest of this session (goals are weighed as without it)", code, where);
	if (g_env.note) g_env.note("fault,,piece=mood,code=%08X,note=M7 off for this session (in %s)", code, where);
}

bool mood_install(const MoodEnv &env, char *why, unsigned cap)
{
	unsigned i; bool any = false;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.nowMs) return refuse(why, cap, "no clock");
	if (!env.fromEmotions && !env.fromBody) return refuse(why, cap, "mood_from_emotions=0 and mood_from_body=0: there is nothing to make a mood from");
	if (env.gain < 1 || env.gain > 100) return refuse(why, cap, "mood_emotion_gain=%d: it must be 1..100 (%% of a token's strength)", env.gain);
	if (env.halfLife < 1 || env.halfLife > 86400) return refuse(why, cap, "mood_half_life=%u: it must be 1..86400 seconds", env.halfLife);
	if (env.bodyWeight < 0 || env.bodyWeight > 100) return refuse(why, cap, "mood_body_weight=%d: it must be 0..100 (%%)", env.bodyWeight);
	if (env.maxShift < 1 || env.maxShift > 40) return refuse(why, cap, "mood_max_shift=%d: it must be 1..40 (attitude points at a mood of 100; 30 is x0.4 .. x1.6, 40 is x0.2 .. x1.8)", env.maxShift);
	if (env.sickFrom < 1 || env.sickFrom > 100) return refuse(why, cap, "mood_sick_from=%d: it must be 1..100 (1: any sickness counts)", env.sickFrom);
	if (env.fromDirt && (env.dirtyFrom < 0 || env.dirtyFrom > 99)) return refuse(why, cap, "mood_dirty_from=%d: it must be 0..99 (0: any dirt counts)", env.dirtyFrom);
	if (env.fromDirt && (env.bioDirt < 0 || env.bioDirt > 8)) return refuse(why, cap, "the dirtiness drive %d is not a biorhythm 0..8", env.bioDirt);
	if (env.dislikeStep < 0 || env.dislikeStep > 100) return refuse(why, cap, "mood_dislike_step=%d: it must be 0..100 (0: encounters take nothing off)", env.dislikeStep);
	if (env.dislikeLeast < 0 || env.dislikeLeast > env.dislikeStep)
		return refuse(why, cap, "mood_dislike_least=%d: it must be 0..mood_dislike_step (%d)", env.dislikeLeast, env.dislikeStep);
	if (env.likeStep < 0 || env.likeStep > 100) return refuse(why, cap, "mood_like_step=%d: it must be 0..100 (0: liked things put nothing on)", env.likeStep);
	if (env.hungryFrom <= env.hungryAt) return refuse(why, cap, "the hunger lines %d and %d are not from > at", env.hungryFrom, env.hungryAt);
	if (env.tiredFrom < 1 || env.tiredScale < 1) return refuse(why, cap, "the tiredness line %d and factor %d are not both above 0", env.tiredFrom, env.tiredScale);
	if (env.bioEnergy < 0 || env.bioFullness < 0 || env.bioSickness < 0 || env.bioEnergy == env.bioFullness || env.bioEnergy == env.bioSickness || env.bioFullness == env.bioSickness)
		return refuse(why, cap, "the biorhythms %d, %d and %d (energy, fullness, sickness) are not three different drives", env.bioEnergy, env.bioFullness, env.bioSickness);
	if (!env.offOwner || !env.offBabyGoalManager || !env.offGoalName || !env.offGoalIndex || !env.offGuid || !env.vslotIsBaby || !env.vslotBiorhythm)
		return refuse(why, cap, "an engine offset or slot is missing");
	for (i = 0; i < E1_MAX_TYPES; i++) if (env.valence[i]) any = true;
	if (env.fromEmotions && !any) return refuse(why, cap, "mood_from_emotions=1 but no emotion type has a valence");
	memset(g_names, 0, sizeof(g_names)); memset(g_seen, 0, sizeof(g_seen));
	if (!parse_list(env.playGoals, 0, "mood_play_goals", why, cap)) return false;
	if (!parse_list(env.comfortGoals, 1, "mood_comfort_goals", why, cap)) return false;
	if (!g_nNames[0] && !g_nNames[1]) return refuse(why, cap, "mood_play_goals and mood_comfort_goals are both empty: no goal would be moved");
	for (i = 0; i < g_nNames[0]; i++)
		if (find_name(1, g_names[0][i]) >= 0) return refuse(why, cap, "\"%s\" is in both mood_play_goals and mood_comfort_goals", g_names[0][i]);
	g_env = env;
	g_env.playGoals = g_env.comfortGoals = NULL;
	memset(&g_st, 0, sizeof(g_st)); memset(g_recs, 0, sizeof(g_recs)); memset(g_cls, 0, sizeof(g_cls));
	g_recClock = 0; g_mismatchLogged = 0;
	g_installed = g_on = true;
	return true;
}

bool mood_live(void) { return g_installed && g_on; }

int mood_name_group(const char *name)
{
	if (!g_installed || !name) return 0;
	if (find_name(0, name) >= 0) return 1;
	if (find_name(1, name) >= 0) return -1;
	return 0;
}

void mood_remove(void)
{
	g_installed = g_on = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_recs, 0, sizeof(g_recs)); memset(g_cls, 0, sizeof(g_cls));
	memset(g_names, 0, sizeof(g_names)); memset(g_seen, 0, sizeof(g_seen)); g_nNames[0] = g_nNames[1] = 0;
}

void mood_on_emotion(void *baby, int type, int strength)
{
	unsigned code = 0;
	if (!g_on) return;
	g_st.emotions++;
	if (!g_env.fromEmotions) { g_st.emotionsOff++; return; }
	if (type < 0 || type >= E1_MAX_TYPES || !g_env.valence[type]) { g_st.noValence++; return; }
	__try {
		MoodRec *r = rec(baby, true);
		double step = (double)clampi(strength, 0, 100) * g_env.gain / 100.0;
		decay(r, g_env.nowMs());
		if (g_env.valence[type] > 0) { r->e += step; r->up++;   g_st.emotionsUp++; }
		else                         { r->e -= step; r->down++; g_st.emotionsDown++; }
		if (r->e > 100.0) r->e = 100.0;
		if (r->e < -100.0) r->e = -100.0;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("an emotion", code); }
}

bool mood_disliked(void *baby, double fraction, bool least, double *amount)
{
	unsigned code = 0; bool ok = false; double a;
	if (amount) *amount = 0.0;
	if (!g_on) return false;
	if (fraction < 0.0) fraction = 0.0; else if (fraction > 1.0) fraction = 1.0;
	a = g_env.dislikeStep * fraction;
	if (least && a < g_env.dislikeLeast) a = g_env.dislikeLeast;
	if (!(a > 0.0)) { g_st.dislikesRefused++; return false; }
	__try {
		MoodRec *r = rec(baby, true);
		decay(r, g_env.nowMs());
		r->e -= a;
		if (r->e < -100.0) r->e = -100.0;
		r->dislikes++;
		g_st.dislikes++; g_st.dislikeSum += a;
		if (least && g_env.dislikeStep * fraction < g_env.dislikeLeast) g_st.dislikesLeast++;
		if (amount) *amount = a;
		ok = true;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("an encounter", code); ok = false; }
	return ok;
}

bool mood_liked(void *baby, double fraction, double *amount)
{
	unsigned code = 0; bool ok = false; double a;
	if (amount) *amount = 0.0;
	if (!g_on) return false;
	if (fraction < 0.0) fraction = 0.0; else if (fraction > 1.0) fraction = 1.0;
	a = g_env.likeStep * fraction;
	if (!(a > 0.0)) { g_st.likesRefused++; return false; }
	__try {
		MoodRec *r = rec(baby, true);
		decay(r, g_env.nowMs());
		r->e += a;
		if (r->e > 100.0) r->e = 100.0;
		r->likes++;
		g_st.likes++; g_st.likeSum += a;
		if (amount) *amount = a;
		ok = true;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a liked thing", code); ok = false; }
	return ok;
}

static int term_inner(void *mgr, void *goal, int index)
{
	void *owner; int cls, t; unsigned now; MoodRec *r;
	if (!goal) { g_st.noGoal++; return 0; }
	owner = AT(mgr, g_env.offOwner, void *);
	if (!owner) { g_st.noOwner++; return 0; }
	if (!((FnIsBaby)(*(void ***)owner)[g_env.vslotIsBaby])(owner, 0)) { g_st.notBaby++; return 0; }
	if (AT(owner, g_env.offBabyGoalManager, void *) != mgr) { g_st.ownerMismatch++; return 0; }
	cls = classify(goal, index);
	if (cls == GC_MISMATCH) return 0;
	if (cls == GC_NONE) { g_st.untouched++; return 0; }
	now = g_env.nowMs();
	r = rec(owner, true);
	compute(owner, r, now, false);
	if (r->parts.capped) g_st.capped++;
	t = round_half_away((double)r->parts.used * g_env.maxShift / 100.0);
	if (r->temper) g_st.tempered++;
	if (cls == GC_COMFORT) { t = -t; g_st.comfort++; r->comfort++; r->comfortTerm = t; }
	else                   {          g_st.play++;    r->play++;    r->playTerm = t; }
	if (t) { g_st.moved++; g_st.termSum += t; }
	if (!g_st.measured || r->parts.mood < g_st.lowest)  g_st.lowest = r->parts.mood;
	if (!g_st.measured || r->parts.mood > g_st.highest) g_st.highest = r->parts.mood;
	g_st.measured++;
	if (g_env.note && (!r->noted || (unsigned)(now - r->noteMs) >= NOTE_EVERY_MS)) {
		char me[40];
		label(owner, me, sizeof(me));
		g_env.note("mood,%s,mood=%d,emotional=%d,body=%d,needy=%d,capped=%d,tired=%d,hunger=%d,sick=%d,energy=%d,fullness=%d,sickness=%d,"
		           "emotions_up=%u,emotions_down=%u,play_goals=%u,play_term=%d,comfort_goals=%u,comfort_term=%d,dislikes=%u,temper=%d,used=%d,likes=%u,dirt=%d,dirtiness=%d",
		           me, r->parts.mood, r->parts.emotional, r->parts.body, r->parts.needy ? 1 : 0, r->parts.capped ? 1 : 0,
		           r->parts.tired, r->parts.hunger, r->parts.sick, r->parts.energy, r->parts.fullness, r->parts.sickness,
		           r->up, r->down, r->play, r->playTerm, r->comfort, r->comfortTerm, r->dislikes, r->parts.temper, r->parts.used, r->likes, r->parts.dirt, r->parts.dirtiness);
		r->noted = true; r->noteMs = now; r->up = r->down = r->play = r->comfort = r->dislikes = r->likes = 0;
	}
	return t;
}

int mood_goal_term(void *goalManager, void *goal, int index)
{
	unsigned code = 0; int t = 0;
	if (!g_on) return 0;
	g_st.asked++;
	__try { t = term_inner(goalManager, goal, index); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("the goal term", code); t = 0; }
	return t;
}

bool mood_of(void *baby, bool create, MoodParts *out)
{
	unsigned code = 0; bool ok = false;
	if (!g_on) return false;
	__try {
		MoodRec *r = rec(baby, create);
		if (r) { compute(baby, r, g_env.nowMs(), true); *out = r->parts; ok = true; }
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a mood read", code); ok = false; }
	return ok;
}

bool mood_set_temperament(void *baby, int points)
{
	unsigned code = 0; bool ok = false;
	if (!g_on || !baby) return false;
	__try {
		MoodRec *r = rec(baby, true);
		r->temper = clampi(points, -100, 100);
		g_st.tempersSet++;
		ok = true;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a temperament", code); ok = false; }
	return ok;
}

bool mood_warm_start(void *baby, double emotional)
{
	unsigned code = 0; bool ok = false;
	if (!g_on || !baby || !g_env.fromEmotions) return false;
	__try {
		MoodRec *r = rec(baby, true);
		if (r->warmed) return false;
		r->warmed = true;
		decay(r, g_env.nowMs());
		r->e += emotional;
		if (r->e > 100.0) r->e = 100.0;
		if (r->e < -100.0) r->e = -100.0;
		g_st.warmStarts++;
		ok = true;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault("a warm start", code); ok = false; }
	return ok;
}

void mood_stats(MoodStats *out) { *out = g_st; }

void mood_unseen_names(char *out, unsigned cap)
{
	unsigned w, k, o = 0;
	if (!cap) return;
	out[0] = 0;
	for (w = 0; w < 2; w++)
		for (k = 0; k < g_nNames[w]; k++)
			if (!g_seen[w][k]) {
				int n = _snprintf(out + o, cap - o, "%s%s", o ? "," : "", g_names[w][k]);
				if (n < 0 || (unsigned)n >= cap - o) { out[cap - 1] = 0; return; }
				o += (unsigned)n;
			}
}
