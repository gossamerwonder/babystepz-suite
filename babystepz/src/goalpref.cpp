#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "goalpref.h"

static GoalPrefEnv     g_env;
static bool            g_installed;
static unsigned char  *g_stub;
static unsigned        g_stubLen;
static unsigned char   g_stubCopy[128];
static unsigned char   g_jump[16];
static unsigned char   g_stock[16];
static volatile unsigned g_ctr[5];
enum { C_CALLS, C_BELOW, C_ABOVE, C_SUMLO, C_SUMHI };
static volatile bool     g_termOn;
static volatile unsigned g_tc[3];
enum { T_CALLS, T_MOVED, T_FAULTS };
static volatile long long g_termSum;
static volatile bool     g_likeOn;
static volatile unsigned g_lc[3];
enum { L_CALLS, L_MOVED, L_FAULTS };
static volatile long long g_likeSum;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static unsigned put32(unsigned char *p, unsigned v) { memcpy(p, &v, 4); return 4; }
static unsigned addr(volatile unsigned *p) { return (unsigned)(UINT_PTR)p; }

static unsigned build_stub(unsigned char *out, signed char d8, int low, int high, const unsigned char *resume)
{
	unsigned n = 0;
	unsigned char db = (unsigned char)d8;
	out[n++] = 0xFF; out[n++] = 0x05; n += put32(out + n, addr(&g_ctr[C_CALLS]));
	out[n++] = 0x50;
	out[n++] = 0x8B; out[n++] = 0x45; out[n++] = db;
	out[n++] = 0x01; out[n++] = 0x05; n += put32(out + n, addr(&g_ctr[C_SUMLO]));
	out[n++] = 0x83; out[n++] = 0x15; n += put32(out + n, addr(&g_ctr[C_SUMHI])); out[n++] = 0x00;
	out[n++] = 0x58;
	out[n++] = 0x83; out[n++] = 0x7D; out[n++] = db; out[n++] = (unsigned char)(signed char)low;
	out[n++] = 0x7D; out[n++] = 13;
	out[n++] = 0xC7; out[n++] = 0x45; out[n++] = db; n += put32(out + n, (unsigned)low);
	out[n++] = 0xFF; out[n++] = 0x05; n += put32(out + n, addr(&g_ctr[C_BELOW]));
	out[n++] = 0x83; out[n++] = 0x7D; out[n++] = db; out[n++] = (unsigned char)(signed char)high;
	out[n++] = 0x7E; out[n++] = 13;
	out[n++] = 0xC7; out[n++] = 0x45; out[n++] = db; n += put32(out + n, (unsigned)high);
	out[n++] = 0xFF; out[n++] = 0x05; n += put32(out + n, addr(&g_ctr[C_ABOVE]));
	out[n++] = 0xE9; n += put32(out + n, (unsigned)(resume - (out + n + 4)));
	return n;
}

static void weigh_core(void *mgr, void *goal, int index, int *slot, void *s1, void *s2, bool withSprites)
{
	int raw = *slot, v, t = 0, l = 0; unsigned code = 0; unsigned long long s;
	g_ctr[C_CALLS]++;
	s = ((unsigned long long)g_ctr[C_SUMHI] << 32 | g_ctr[C_SUMLO]) + (unsigned)raw;
	g_ctr[C_SUMLO] = (unsigned)s; g_ctr[C_SUMHI] = (unsigned)(s >> 32);
	v = g_env.restore ? raw : 50;
	if (g_termOn) {
		__try { t = g_env.term(mgr, goal, index); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
			t = 0; g_termOn = false; g_tc[T_FAULTS]++;
			if (g_env.log) g_env.log("goal choice: exception 0x%08X in the mood term; the mood bias is OFF for the rest of this session (each goal is weighed as without M7)", code);
		}
		g_tc[T_CALLS]++;
		if (t) { g_tc[T_MOVED]++; g_termSum += t; }
	}
	if (withSprites && g_likeOn) {
		__try { l = g_env.like(mgr, goal, index, s1, s2); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
			l = 0; g_likeOn = false; g_lc[L_FAULTS]++;
			if (g_env.log) g_env.log("goal choice: exception 0x%08X in the liked-sprite pull; the pull is OFF for the rest of this session (each goal is weighed as without it)", code);
		}
		g_lc[L_CALLS]++;
		if (l) { g_lc[L_MOVED]++; g_likeSum += l; }
	}
	v += t + l;
	if (g_env.restore) {
		if (v < g_env.low)  { v = g_env.low;  g_ctr[C_BELOW]++; }
		if (v > g_env.high) { v = g_env.high; g_ctr[C_ABOVE]++; }
	} else {
		if (v < 0) v = 0;
		if (v > 100) v = 100;
	}
	*slot = v;
}

static void __cdecl weigh(void *mgr, void *goal, int index, int *slot)
{
	weigh_core(mgr, goal, index, slot, NULL, NULL, false);
}

static void __cdecl weigh_like(void *mgr, void *goal, int index, int *slot, void *s1, void *s2)
{
	weigh_core(mgr, goal, index, slot, s1, s2, true);
}

static unsigned put8op(unsigned char *p, unsigned char a, unsigned char b, int disp) { p[0] = a; p[1] = b; memcpy(p + 2, &disp, 4); return 6; }

static unsigned build_cstub(unsigned char *out, int att, int mgr, int goal, int index, int sp1, int sp2, const unsigned char *resume)
{
	unsigned n = 0; bool like = sp1 && sp2;
	out[n++] = 0x9C;
	out[n++] = 0x60;
	if (like) {
		n += put8op(out + n, 0xFF, 0xB5, sp2);
		n += put8op(out + n, 0xFF, 0xB5, sp1);
	}
	n += put8op(out + n, 0x8D, 0x85, att);
	out[n++] = 0x50;
	n += put8op(out + n, 0xFF, 0xB5, index);
	n += put8op(out + n, 0xFF, 0xB5, goal);
	n += put8op(out + n, 0xFF, 0xB5, mgr);
	out[n++] = 0xE8; n += put32(out + n, (unsigned)((unsigned char *)(like ? (void *)&weigh_like : (void *)&weigh) - (out + n + 4)));
	out[n++] = 0x83; out[n++] = 0xC4; out[n++] = like ? 0x18 : 0x10;
	out[n++] = 0x61;
	out[n++] = 0x9D;
	out[n++] = 0xE9; n += put32(out + n, (unsigned)(resume - (out + n + 4)));
	return n;
}

static bool write_code(unsigned char *at, const unsigned char *bytes, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, bytes, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return true;
}

bool goalpref_install(const GoalPrefEnv &env, char *why, unsigned cap)
{
	unsigned char built[128]; unsigned n, i; DWORD old; char got[3 * 16 + 1];
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.site || !env.stock || !env.resume) return refuse(why, cap, "the site, its stock bytes or the resume point is missing");
	if (env.siteLen < 5 || env.siteLen > sizeof(g_stock)) return refuse(why, cap, "the site is %u bytes; a jump needs 5, and M6 knows only the 7-byte store", env.siteLen);
	if (env.resume != env.site + env.siteLen) return refuse(why, cap, "the resume point is not the instruction right after the store");
	if (env.siteLen != 7 || env.stock[0] != 0xC7 || env.stock[1] != 0x45 || env.stock[3] != 0x32 || env.stock[4] || env.stock[5] || env.stock[6])
		return refuse(why, cap, "the stock bytes are not mov dword ptr [ebp+d8], 32h");
	if ((signed char)env.stock[2] >= 0) return refuse(why, cap, "the store's frame offset is not a local (negative) slot");
	if (!(0 <= env.low && env.low <= 50 && 50 <= env.high && env.high <= 100))
		return refuse(why, cap, "goal_attitude_clamp %d,%d: it must hold 50 and stay within 0..100 (0 <= low <= 50 <= high <= 100)", env.low, env.high);
	if (!env.restore && !env.term && !env.like) return refuse(why, cap, "neither M6 (restore), a term (M7) nor a pull (liked sprites): nothing to write");
	if (env.term || env.like) {
		int att = (signed char)env.stock[2];
		if (env.offManager >= 0 || env.offGoal >= 0 || env.offIndex >= 0)
			return refuse(why, cap, "a frame offset for the term is not a local (negative) slot: manager %d, goal %d, index %d", env.offManager, env.offGoal, env.offIndex);
		if (env.offManager == att || env.offGoal == att || env.offIndex == att || env.offManager == env.offGoal || env.offManager == env.offIndex || env.offGoal == env.offIndex)
			return refuse(why, cap, "the term's frame offsets overlap each other or the attitude slot (%d): manager %d, goal %d, index %d", att, env.offManager, env.offGoal, env.offIndex);
		if (env.like) {
			int o[5] = { att, env.offManager, env.offGoal, env.offIndex, 0 }, k;
			if (env.offSprite1 >= 0 || env.offSprite2 >= 0)
				return refuse(why, cap, "a frame offset for the pull's sprites is not a local (negative) slot: sprite1 %d, sprite2 %d", env.offSprite1, env.offSprite2);
			if (env.offSprite1 == env.offSprite2)
				return refuse(why, cap, "the pull's two sprite offsets are the same slot (%d)", env.offSprite1);
			for (k = 0; k < 4; k++)
				if (env.offSprite1 == o[k] || env.offSprite2 == o[k])
					return refuse(why, cap, "a sprite offset (%d, %d) overlaps the attitude, manager, goal or index slot (%d, %d, %d, %d)", env.offSprite1, env.offSprite2, o[0], o[1], o[2], o[3]);
		}
	}
	__try {
		if (memcmp(env.site, env.stock, env.siteLen)) {
			for (i = 0; i < env.siteLen; i++) _snprintf(got + 3 * i, 4, "%02X ", env.site[i]);
			got[3 * env.siteLen - 1] = 0;
			return refuse(why, cap, "the store holds %s, not the stock bytes: something else has changed it, so Memoryz leaves it alone", got);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the site cannot be read"); }

	g_env = env;
	memset((void *)g_ctr, 0, sizeof(g_ctr));
	memset((void *)g_tc, 0, sizeof(g_tc)); g_termSum = 0; g_termOn = false;
	memset((void *)g_lc, 0, sizeof(g_lc)); g_likeSum = 0; g_likeOn = false;
	g_stub = (unsigned char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!g_stub) return refuse(why, cap, "no memory for the stub (%lu)", GetLastError());
	if (env.term || env.like) {
		int s1 = env.like ? env.offSprite1 : 0, s2 = env.like ? env.offSprite2 : 0;
		n = build_cstub(built, (signed char)env.stock[2], env.offManager, env.offGoal, env.offIndex, s1, s2, env.resume);
		if (n > sizeof(g_stubCopy)) { VirtualFree(g_stub, 0, MEM_RELEASE); g_stub = NULL; return refuse(why, cap, "the stub is too long"); }
		n = build_cstub(g_stub, (signed char)env.stock[2], env.offManager, env.offGoal, env.offIndex, s1, s2, env.resume);
	} else {
		n = build_stub(built, (signed char)env.stock[2], env.low, env.high, env.resume);
		if (n > sizeof(g_stubCopy)) { VirtualFree(g_stub, 0, MEM_RELEASE); g_stub = NULL; return refuse(why, cap, "the stub is too long"); }
		n = build_stub(g_stub, (signed char)env.stock[2], env.low, env.high, env.resume);
	}
	memcpy(g_stubCopy, g_stub, n); g_stubLen = n;
	if (!VirtualProtect(g_stub, 4096, PAGE_EXECUTE_READ, &old)) {
		VirtualFree(g_stub, 0, MEM_RELEASE); g_stub = NULL;
		return refuse(why, cap, "could not make the stub executable (%lu)", GetLastError());
	}
	FlushInstructionCache(GetCurrentProcess(), g_stub, n);
	memcpy(g_stock, env.stock, env.siteLen);
	g_jump[0] = 0xE9; put32(g_jump + 1, (unsigned)(g_stub - (env.site + 5)));
	for (i = 5; i < env.siteLen; i++) g_jump[i] = 0x90;
	g_termOn = env.term != NULL;
	g_likeOn = env.like != NULL;
	if (!write_code(env.site, g_jump, env.siteLen)) {
		g_termOn = false; g_likeOn = false;
		VirtualFree(g_stub, 0, MEM_RELEASE); g_stub = NULL;
		return refuse(why, cap, "could not write the jump (%lu)", GetLastError());
	}
	g_installed = true;
	return true;
}

bool goalpref_term_live(void) { return g_installed && g_env.term && g_termOn; }
bool goalpref_like_live(void) { return g_installed && g_env.like && g_likeOn; }
void goalpref_like_off(void) { g_likeOn = false; }

bool goalpref_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "the store is not installed (neither M6 nor M7 wrote it)");
	__try {
		if (memcmp(g_env.site, g_jump, g_env.siteLen)) return refuse(why, cap, "the store no longer holds Memoryz's jump: something else has written it");
		if (memcmp(g_stub, g_stubCopy, g_stubLen))      return refuse(why, cap, "Memoryz's stub has changed");
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the site or the stub cannot be read"); }
	return true;
}

void goalpref_stats(GoalPrefStats *out)
{
	out->calls = g_ctr[C_CALLS]; out->below = g_ctr[C_BELOW]; out->above = g_ctr[C_ABOVE];
	out->attitudeSum = ((unsigned long long)g_ctr[C_SUMHI] << 32) | g_ctr[C_SUMLO];
	out->termCalls = g_tc[T_CALLS]; out->termMoved = g_tc[T_MOVED]; out->termFaults = g_tc[T_FAULTS];
	out->termSum = g_termSum;
	out->likeCalls = g_lc[L_CALLS]; out->likeMoved = g_lc[L_MOVED]; out->likeFaults = g_lc[L_FAULTS];
	out->likeSum = g_likeSum;
}

const unsigned char *goalpref_stub(unsigned *len)
{
	if (len) *len = g_installed ? g_stubLen : 0;
	return g_installed ? g_stub : NULL;
}

bool goalpref_remove(void)
{
	if (!g_installed) return false;
	if (memcmp(g_env.site, g_jump, g_env.siteLen)) return false;
	if (!write_code(g_env.site, g_stock, g_env.siteLen)) return false;
	VirtualFree(g_stub, 0, MEM_RELEASE);
	g_stub = NULL; g_stubLen = 0; g_installed = false; g_termOn = false; g_likeOn = false;
	return true;
}
