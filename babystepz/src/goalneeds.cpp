#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "goalneeds.h"

static const GoalNeed TABLE[] = {
	{ "sleep",                    0, 0, 0,  2, -1 },
	{ "poop",                     0, 0, 0,  2, -1 },
	{ "cry",                      0, 0, 0,  2, -1 },
	{ "inCrib",                   0, 0, 0,  2, -1 },
	{ "changingTable",            0, 0, 0,  2, -1 },
	{ "bathtub",                  0, 0, 0,  2, -1 },
	{ "screenSaver",              0, 0, 0,  2, -1 },
	{ "emotional",                0, 0, 0,  2, -1 },
	{ "reactToSound",             0, 0, 0,  2, -1 },
	{ "reactToCursorHeldSprite",  0, 0, 0,  2, -1 },
	{ "suckleSprite",             0, 0, 0,  0, -1 },
	{ "eat",                      0, 0, 0,  0, -1 },
	{ "pause",                    0, 0, 0,  2, -1 },
	{ "idle",                     0, 0, 0,  2, -1 },
	{ "dropSprite",               0, 0, 0,  2, -1 },
	{ "enterPlayscene",           0, 0, 0,  0, -1 },
	{ "highchair",                2, 0, 0,  2,  0 },
	{ "sitOnCouch",               2, 0, 0,  2,  0 },
	{ "pictureBook",              2, 0, 0,  2,  0 },
	{ "bringSpriteToSprite",      2, 2, 0,  2, -1 },
	{ "playBlocks",               2, 2, 0,  2, -1 },
	{ "throwSpriteAtSprite",      2, 4, 0,  2, -1 },
	{ "hoardSprites",             2, 7, 0,  2, -1 },
	{ "talkAboutSprite",          2, 0, 1,  2, -1 },
	{ "tryToStandAndWalk",        4, 0, 0,  2, -1 },
	{ "babble",                   2, 0, 0,  2, -1 },
	{ "chaseSprite",              2, 0, 0,  2, -1 },
	{ "faceToFace",               2, 0, 0,  2, -1 },
	{ "foodFight",                2, 0, 0,  2, -1 },
	{ "investigateSprite",        2, 0, 0,  2, -1 },
	{ "lookAroundAtToys",         2, 0, 0,  2, -1 },
	{ "onPillow",                 2, 0, 0,  2, -1 },
	{ "playMusic",                2, 0, 0,  2, -1 },
	{ "playWithSprite",           2, 0, 0,  2, -1 },
	{ "reactToClothing",          2, 0, 0,  2, -1 },
	{ "reactToMusic",             2, 0, 0,  2, -1 },
	{ "reactToNo",                2, 0, 0,  2, -1 },
	{ "slideDownSlide",           2, 0, 0,  2, -1 },
	{ "teachingConversation",     2, 0, 0,  2, -1 },
	{ "wantAndSeekSprite",        2, 0, 0,  2, -1 },
};
static const GoalNeed OTHER = { "(not listed)", 2, 0, 0, 2, -1 };
#define NTABLE (sizeof(TABLE) / sizeof(TABLE[0]))

static GoalNeed g_now[GOALNEEDS_MAX];
static char     g_names[GOALNEEDS_MAX][GOALNEEDS_NAME];
static unsigned g_n;

const GoalNeed *goalneeds_table(unsigned *n) { if (n) *n = NTABLE; return TABLE; }

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a;
	if (why && cap) { va_start(a, fmt); _vsnprintf(why, cap, fmt, a); va_end(a); why[cap - 1] = 0; }
	g_n = 0;
	return false;
}
static bool gap(char c) { return c == ' ' || c == ',' || c == ';' || c == '\t'; }

bool goalneeds_set(const char *changes, char *why, unsigned cap)
{
	const char *p = changes; char w[96], *eq, *q, *end; unsigned i, n; long v; int k; signed char *f[4];
	for (i = 0; i < NTABLE; i++) g_now[i] = TABLE[i];
	n = NTABLE;
	while (p && *p) {
		while (gap(*p)) p++;
		if (!*p) break;
		for (k = 0; *p && !gap(*p); p++) if (k < (int)sizeof(w) - 1) w[k++] = *p;
		w[k] = 0;
		eq = strchr(w, '=');
		if (!eq || eq == w || (unsigned)(eq - w) >= GOALNEEDS_NAME) return refuse(why, cap, "\"%s\" is not name=motor/grasp/speech/trip", w);
		*eq = 0;
		for (i = 0; i < n; i++) if (_stricmp(g_now[i].name, w) == 0) break;
		if (i == n) {
			if (n >= GOALNEEDS_MAX) return refuse(why, cap, "more than %u goals", GOALNEEDS_MAX);
			strcpy(g_names[n], w); g_now[n] = OTHER; g_now[n].name = g_names[n]; n++;
		}
		f[0] = &g_now[i].motor; f[1] = &g_now[i].grasp; f[2] = &g_now[i].speech; f[3] = &g_now[i].trip;
		for (q = eq + 1, k = 0; k < 4; k++) {
			v = strtol(q, &end, 10);
			if (end == q || v < 0 || v > 9 || (*end && *end != '/')) return refuse(why, cap, "%s=%s: a stage is a number from 0 to 9", w, eq + 1);
			*f[k] = (signed char)v;
			if (!*end) break;
			q = end + 1;
		}
		if (k == 4) return refuse(why, cap, "%s=%s: at most four numbers, motor/grasp/speech/trip", w, eq + 1);
		if (g_now[i].put > g_now[i].motor) g_now[i].put = g_now[i].motor;
	}
	g_n = n;
	return true;
}

const char *goalneeds_name(unsigned i) { return g_n ? (i < g_n ? g_now[i].name : NULL) : i < NTABLE ? TABLE[i].name : NULL; }

const GoalNeed *goalneeds_for(const char *name)
{
	const GoalNeed *t = g_n ? g_now : TABLE; unsigned i, n = g_n ? g_n : (unsigned)NTABLE;
	if (name) for (i = 0; i < n; i++) if (_stricmp(t[i].name, name) == 0) return &t[i];
	return &OTHER;
}

const char *goalneeds_lacks(const GoalNeed *g, int motor, int grasp, int speech, bool put)
{
	int m = put && g->put >= 0 ? g->put : g->motor;
	if (motor >= 0 && motor < m) return "motor";
	if (grasp >= 0 && grasp < g->grasp) return "grasp";
	if (speech >= 0 && speech < g->speech) return "speech";
	return NULL;
}
