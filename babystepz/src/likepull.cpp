#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "likepull.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef unsigned (__fastcall *FnIsBaby)(void *self, void *edx);

static LikePullEnv   g_env;
static LikePullStats g_st;
static bool          g_installed, g_on;
static char          g_names[LP_MAX_NAMES][LP_NAME_LEN];
static unsigned      g_nNames;

struct GoalClass { const char *name; int entry; bool known; };
static GoalClass g_cls[128];
static unsigned  g_mismatchLogged;
static unsigned  g_noted;
static unsigned  g_lastNoteMs;
static bool      g_everNoted;
#define NOTE_BUDGET   40u
#define NOTE_EVERY_MS 15000u

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static int round_half_away(double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); }

static bool letters_only(const char *s)
{
	if (!*s) return false;
	for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'))) return false;
	return true;
}

static const char *const NEVER[]   = { "eat", "sleep", "poop", "bathtub", "changingTable", "highchair", "inCrib" };
static const char *const READS[]   = { "playBlocks", "playMusic", "playWithSprite", "suckleSprite", "talkAboutSprite" };

static bool parse_list(const char *list, char *why, unsigned cap)
{
	const char *p = list ? list : "", *e; char item[LP_NAME_LEN]; unsigned n, k;
	g_nNames = 0;
	for (;;) {
		while (*p == ' ' || *p == '\t') p++;
		if (!*p) break;
		e = p; while (*e && *e != ',') e++;
		n = (unsigned)(e - p);
		while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
		if (n) {
			if (n >= LP_NAME_LEN) return refuse(why, cap, "like_pull_goals: a name is %u characters; at most %d", n, LP_NAME_LEN - 1);
			memcpy(item, p, n); item[n] = 0;
			if (!letters_only(item)) return refuse(why, cap, "like_pull_goals: \"%s\" is not a goal name (letters only, as the engine names its goals: babble, chaseSprite, ...)", item);
			for (k = 0; k < sizeof(NEVER) / sizeof(NEVER[0]); k++)
				if (!_stricmp(item, NEVER[k])) return refuse(why, cap, "like_pull_goals names \"%s\": eat, sleep, poop and the care goals (bathtub, changingTable, highchair, inCrib) are never touched", item);
			for (k = 0; k < sizeof(READS) / sizeof(READS[0]); k++)
				if (!_stricmp(item, READS[k])) return refuse(why, cap, "like_pull_goals names \"%s\": that goal's Filter already scores a sprite by her attitude to it (MatchAttitude), a second term would count it twice", item);
			for (k = 0; k < g_nNames; k++)
				if (!strcmp(g_names[k], item)) return refuse(why, cap, "like_pull_goals names \"%s\" twice", item);
			if (g_nNames >= LP_MAX_NAMES) return refuse(why, cap, "like_pull_goals: more than %d names", LP_MAX_NAMES);
			strcpy(g_names[g_nNames++], item);
		}
		if (!*e) break;
		p = e + 1;
	}
	if (!g_nNames) return refuse(why, cap, "like_pull_goals names no goal");
	return true;
}

static int find_name(const char *name)
{
	unsigned k;
	for (k = 0; k < g_nNames; k++) if (!strcmp(g_names[k], name)) return (int)k;
	return -1;
}

static int classify(void *goal, int index)
{
	int gi = AT(goal, g_env.offGoalIndex, int), entry;
	const char *name = AT(goal, g_env.offGoalName, const char *);
	char buf[LP_NAME_LEN];
	if (gi != index) {
		g_st.indexMismatch++;
		if (g_env.log && g_mismatchLogged++ < 3)
			g_env.log("liked-sprite pull: a goal at loop index %d says its registry index is %d; that goal gets no pull (each such goal is counted)", index, gi);
		return -2;
	}
	if (index < 0 || index >= (int)(sizeof(g_cls) / sizeof(g_cls[0]))) return -1;
	GoalClass &c = g_cls[index];
	if (c.known && c.name == name) return c.entry;
	c.known = true; c.name = name; c.entry = -1;
	if (!name) return -1;
	strncpy(buf, name, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
	entry = find_name(buf);
	c.entry = entry;
	if (g_env.note) g_env.note("likepull_goal,,index=%d,name=%s,listed=%d", index, buf, entry >= 0 ? 1 : 0);
	return entry;
}

static bool is_real(const void *s, const void *owner)
{
	return s && s != owner && !(g_env.emptyCell && s == *g_env.emptyCell) && !(g_env.cursorCell && s == *g_env.cursorCell);
}

static void label(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static void summary_note(unsigned now)
{
	if (!g_env.note) return;
	if (g_everNoted && (unsigned)(now - g_lastNoteMs) < NOTE_EVERY_MS) return;
	g_everNoted = true; g_lastNoteMs = now;
	g_env.note("likepull,,asked=%u,listed=%u,no_target=%u,thing_targets=%u,baby_targets=%u,switched_off=%u,unreadable=%u,no_feeling=%u,pulled=%u,pushed=%u,sum=%lld,not_listed=%u",
	           g_st.asked, g_st.listed, g_st.noTarget, g_st.thingTargets, g_st.babyTargets, g_st.switchedOff, g_st.unreadable, g_st.noFeeling, g_st.pulled, g_st.pushed, g_st.sum, g_st.notListed);
}

static int term_inner(void *mgr, void *goal, int index, void *s1, void *s2)
{
	void *owner, *target = NULL; int entry, t, k; double aff = 0.0; bool baby, ok; LikePullGoal *gs; unsigned now;
	if (!goal) { g_st.noGoal++; return 0; }
	owner = AT(mgr, g_env.offOwner, void *);
	if (!owner) { g_st.noOwner++; return 0; }
	if (!(((FnIsBaby)(*(void ***)owner)[g_env.vslotIsBaby])(owner, 0) & 0xFF)) { g_st.notBaby++; return 0; }
	if (AT(owner, g_env.offBabyGoalManager, void *) != mgr) { g_st.ownerMismatch++; return 0; }
	entry = classify(goal, index);
	if (entry == -2) return 0;
	if (entry < 0) { g_st.notListed++; return 0; }
	g_st.listed++;
	gs = &g_st.goal[entry];
	gs->asked++;
	for (k = 0; k < 2 && !target; k++) {
		void *c = k ? s2 : s1;
		if (is_real(c, owner)) target = c;
	}
	if (!target) { g_st.noTarget++; return 0; }
	gs->withTarget++;
	baby = (((FnIsBaby)(*(void ***)target)[g_env.vslotIsBaby])(target, 0) & 0xFF) != 0;
	if (baby) {
		g_st.babyTargets++;
		if (!g_env.babies) { g_st.switchedOff++; return 0; }
		ok = g_env.babyAffinity && g_env.babyAffinity(owner, target, &aff);
	} else {
		g_st.thingTargets++;
		if (!g_env.things) { g_st.switchedOff++; return 0; }
		ok = g_env.thingAffinity && g_env.thingAffinity(owner, target, &aff);
	}
	if (!ok) { g_st.unreadable++; return 0; }
	if (aff > 1.0) aff = 1.0; else if (aff < -1.0) aff = -1.0;
	t = round_half_away(aff * g_env.maxPull);
	if (!t) { g_st.noFeeling++; return 0; }
	if (t > 0) g_st.pulled++; else g_st.pushed++;
	if (g_st.pulled + g_st.pushed == 1) g_st.largest = g_st.smallest = t;
	if (t > g_st.largest) g_st.largest = t;
	if (t < g_st.smallest) g_st.smallest = t;
	g_st.sum += t; gs->moved++; gs->sum += t;
	now = g_env.nowMs ? g_env.nowMs() : 0;
	if (g_env.note && g_noted < NOTE_BUDGET) {
		char me[40], o[40];
		g_noted++;
		label(owner, me, sizeof(me)); label(target, o, sizeof(o));
		g_env.note("likepull_term,%s,goal=%s,other=[%s],kind=%s,affinity=%.3f,term=%d", me, g_names[entry], o, baby ? "baby" : "thing", aff, t);
	}
	summary_note(now);
	return t;
}

static void fault(unsigned code)
{
	g_on = false; g_st.faults++;
	if (g_env.log) g_env.log("liked-sprite pull: exception 0x%08X; the pull is OFF for the rest of this session (each goal is weighed as without it)", code);
	if (g_env.note) g_env.note("fault,,piece=like_pull,code=%08X,note=the liked-sprite pull no longer moves goals this session", code);
}

int likepull_goal_term(void *goalManager, void *goal, int index, void *s1, void *s2)
{
	unsigned code = 0; int t = 0;
	if (!g_on) return 0;
	g_st.asked++;
	__try { t = term_inner(goalManager, goal, index, s1, s2); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { fault(code); t = 0; }
	return t;
}

bool likepull_install(const LikePullEnv &env, char *why, unsigned cap)
{
	unsigned k;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.vslotIsBaby || !env.offOwner || !env.offBabyGoalManager || !env.offGoalName || !env.offGoalIndex || !env.offGuid)
		return refuse(why, cap, "a layout offset or slot is missing");
	if (env.maxPull < 1 || env.maxPull > 40) return refuse(why, cap, "like_pull_max=%d must be from 1 to 40 attitude points", env.maxPull);
	if (!env.things && !env.babies) return refuse(why, cap, "like_pull_things and like_pull_babies are both off: nothing to pull toward");
	if (env.things && !env.thingAffinity) return refuse(why, cap, "the pull for toys and foods needs the encounters' tests (encounter_affinity)");
	if (env.babies && !env.babyAffinity) return refuse(why, cap, "the pull for babies needs baby liking's stored liking (social_affinity_for_pull)");
	if (!parse_list(env.goals, why, cap)) return false;
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_cls, 0, sizeof(g_cls));
	g_mismatchLogged = 0; g_noted = 0; g_lastNoteMs = 0; g_everNoted = false;
	for (k = 0; k < g_nNames; k++) { strcpy(g_st.goal[k].name, g_names[k]); }
	g_st.nGoals = g_nNames;
	g_installed = g_on = true;
	return true;
}

bool likepull_live(void) { return g_installed && g_on; }

void likepull_stats(LikePullStats *out) { *out = g_st; }

void likepull_remove(void)
{
	g_installed = g_on = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_cls, 0, sizeof(g_cls)); memset(g_names, 0, sizeof(g_names)); g_nNames = 0;
	g_noted = 0; g_lastNoteMs = 0; g_everNoted = false; g_mismatchLogged = 0;
}
