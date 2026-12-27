#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "bytepatch.h"
#include "runawayguard.h"

static RunawayEnv g_env;
static BytePatch  g_patch;
static bool       g_on = false, g_ours = false;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (!why || !cap) return false;
	va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0;
	return false;
}

static bool read_mem(const unsigned char *p, unsigned char *out, unsigned n)
{
	__try { memcpy(out, p, n); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static int other_change(const RunawayEnv &e, const unsigned char *live)
{
	unsigned i;
	for (i = 0; i < e.len; i++) {
		if (i == e.jlAt) continue;
		if (live[i] != e.stock[i]) return (int)i;
	}
	return -1;
}

bool runaway_install(const RunawayEnv &env, char *why, unsigned cap)
{
	unsigned char live[RUNAWAY_MAX]; int at; char w[300];
	if (why && cap) why[0] = 0;
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.fn || !env.stock || !env.len) return refuse(why, cap, "the function, its stock bytes or their length is missing");
	if (env.len > RUNAWAY_MAX) return refuse(why, cap, "the %u-byte function is longer than the %u bytes this checks", env.len, RUNAWAY_MAX);
	if (env.jlAt + 2 > env.len) return refuse(why, cap, "the jl's offset %u is outside the %u-byte function", env.jlAt, env.len);
	if (env.stock[env.jlAt] != RUNAWAY_JL) return refuse(why, cap, "the stock byte at +%Xh is %02X, not 7C (jl): the pins are not GetIsRunaway's", env.jlAt, env.stock[env.jlAt]);
	if (!read_mem(env.fn, live, env.len)) return refuse(why, cap, "GetIsRunaway cannot be read");
	if ((at = other_change(env, live)) >= 0)
		return refuse(why, cap, "byte +%Xh of GetIsRunaway is %02X, stock %02X: something else changed it; nothing is written", (unsigned)at, live[at], env.stock[at]);
	if (env.heldByOther) {
		if (live[env.jlAt] != RUNAWAY_JMP) return refuse(why, cap, "the dirtiness part was to hold the jl, but it is %02X, not EB", live[env.jlAt]);
		g_env = env; g_ours = false; g_on = true;
		return true;
	}
	if (live[env.jlAt] != RUNAWAY_JL)
		return refuse(why, cap, "the jl at +%Xh is %02X, not 7C, and no part of Babystepz wrote it: something else changed it; nothing is written", env.jlAt, live[env.jlAt]);
	memset(&g_patch, 0, sizeof(g_patch));
	g_patch.at = env.fn + env.jlAt; g_patch.stock = env.stock + env.jlAt; g_patch.wanted[0] = RUNAWAY_JMP; g_patch.len = 1;
	if (!bytepatch_install(g_patch, w, sizeof(w))) return refuse(why, cap, "%s", w);
	g_env = env; g_ours = true; g_on = true;
	return true;
}

bool runaway_holds(char *why, unsigned cap)
{
	unsigned char live[RUNAWAY_MAX]; int at; char w[300];
	if (why && cap) why[0] = 0;
	if (!g_on) return refuse(why, cap, "the guard is not installed");
	if (!read_mem(g_env.fn, live, g_env.len)) return refuse(why, cap, "GetIsRunaway cannot be read");
	if (live[g_env.jlAt] != RUNAWAY_JMP)
		return refuse(why, cap, "the jl at +%Xh is %02X again, not EB: a baby at her threshold can be moved to RunAway Petz", g_env.jlAt, live[g_env.jlAt]);
	if ((at = other_change(g_env, live)) >= 0) return refuse(why, cap, "byte +%Xh of GetIsRunaway is %02X, stock %02X", (unsigned)at, live[at], g_env.stock[at]);
	if (g_ours && !bytepatch_holds(g_patch, w, sizeof(w))) return refuse(why, cap, "%s", w);
	return true;
}

bool runaway_ours(void) { return g_on && g_ours; }

bool runaway_remove(void)
{
	if (!g_on) return false;
	if (g_ours && !bytepatch_remove(g_patch)) return false;
	g_on = false; g_ours = false;
	return true;
}
