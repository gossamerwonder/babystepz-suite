#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "loadguard.h"

#define MAX_WIN 512

static LoadGuardEnv   g_env;
static bool           g_installed;
static unsigned char *g_stubContinue;
static unsigned char *g_stubSkip;
static void         (__cdecl *g_stubOnSkip)(const char *rec);
static LoadGuardWriter g_writer;

static __declspec(naked) void guard_stub(void)
{
	__asm {
		cmp   dword ptr [ebp-0x38], 0
		jne   resume
		push  dword ptr [ebp-0x34]
		call  dword ptr [g_stubOnSkip]
		add   esp, 4
		jmp   dword ptr [g_stubSkip]
	resume:
		jmp   dword ptr [g_stubContinue]
	}
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void patch_bytes(unsigned char out[LG_SITE_LEN], const unsigned char *site)
{
	int rel = (int)((const unsigned char *)guard_stub - (site + 5));
	out[0] = 0xE9;
	memcpy(out + 1, &rel, 4);
	out[5] = 0x90;
}

int loadguard_real_write(unsigned char *at, const unsigned char *bytes, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
	memcpy(at, bytes, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return 1;
}

static int do_write(unsigned char *at, const unsigned char *bytes, unsigned n)
{
	return g_writer ? g_writer(at, bytes, n) : loadguard_real_write(at, bytes, n);
}

void loadguard_set_writer(LoadGuardWriter w) { g_writer = w; }

void loadguard_internals(const void **stub, const void **continueAt, const void **skipTo)
{
	if (stub) *stub = (const void *)guard_stub;
	if (continueAt) *continueAt = g_stubContinue;
	if (skipTo) *skipTo = g_stubSkip;
}

static bool read_mem(const unsigned char *at, unsigned char *out, unsigned n)
{
	__try { memcpy(out, at, n); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

enum Shape {
	SHAPE_UNREADABLE,
	SHAPE_STOCK,
	SHAPE_GUARDED,
	SHAPE_OTHER
};

static Shape classify(const LoadGuardEnv &e, unsigned *at)
{
	unsigned char live[MAX_WIN], patch[LG_SITE_LEN];
	unsigned i; bool sixStock = true, sixPatch = true;
	if (e.winLen > sizeof(live) || !read_mem(e.win, live, e.winLen)) return SHAPE_UNREADABLE;
	patch_bytes(patch, e.win + e.siteOff);
	for (i = 0; i < e.winLen; i++) {
		if (i >= e.siteOff && i < e.siteOff + LG_SITE_LEN) {
			if (live[i] != e.stock[i]) sixStock = false;
			if (live[i] != patch[i - e.siteOff]) sixPatch = false;
			continue;
		}
		if (live[i] != e.stock[i]) { *at = i; return SHAPE_OTHER; }
	}
	if (sixStock) return SHAPE_STOCK;
	if (sixPatch) return SHAPE_GUARDED;
	*at = e.siteOff;
	for (i = e.siteOff; i < e.siteOff + LG_SITE_LEN; i++) if (live[i] != e.stock[i] && live[i] != patch[i - e.siteOff]) { *at = i; break; }
	return SHAPE_OTHER;
}

bool loadguard_install(const LoadGuardEnv &env, char *why, unsigned cap)
{
	unsigned at = 0; Shape s; unsigned char patch[LG_SITE_LEN], now[LG_SITE_LEN], *site;
	if (why && cap) why[0] = 0;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.win || !env.stock || !env.winLen) return refuse(why, cap, "the case, its stock bytes or their length is missing");
	if (!env.onSkip) return refuse(why, cap, "no logger is set for the skipped record");
	if (env.winLen > MAX_WIN) return refuse(why, cap, "the %u-byte case is longer than the %u bytes this checks", env.winLen, (unsigned)MAX_WIN);
	if (env.siteOff + LG_SITE_LEN > env.winLen) return refuse(why, cap, "the six bytes' offset %u is outside the %u-byte case", env.siteOff, env.winLen);
	if (env.skipOff >= env.winLen) return refuse(why, cap, "the skip target's offset %u is outside the %u-byte case", env.skipOff, env.winLen);
	s = classify(env, &at);
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the case cannot be read");
	if (s == SHAPE_GUARDED) return refuse(why, cap, "the six bytes already hold this guard's jump and the rest is stock: nothing to write, and Babystepz does not own it");
	if (s == SHAPE_OTHER) {
		if (at >= env.siteOff && at < env.siteOff + LG_SITE_LEN) {
			unsigned char six[LG_SITE_LEN]; bool jump;
			if (!read_mem(env.win + env.siteOff, six, LG_SITE_LEN)) return refuse(why, cap, "the case cannot be read");
			jump = six[0] == 0xE9 && six[5] == 0x90;
			return refuse(why, cap, "the six bytes are not stock (%02X %02X %02X %02X %02X %02X): something else has changed them, so the guard leaves them alone%s",
			              six[0], six[1], six[2], six[3], six[4], six[5],
			              jump ? " (a jmp rel32 / nop: this looks like loadguard.toy's very guard, which Babystepz.toy now carries; delete Resource\\Toyz\\loadguard.toy)" : "");
		}
		return refuse(why, cap, "the case differs from the stock bytes at offset %u (found %02X, expected %02X): something else has changed it, or this is not the game Babystepz was derived from, so the guard leaves it alone",
		              at, env.win[at], env.stock[at]);
	}

	g_env = env;
	site = env.win + env.siteOff;
	g_stubOnSkip   = env.onSkip;
	g_stubContinue = site + LG_SITE_LEN;
	g_stubSkip     = env.win + env.skipOff;
	patch_bytes(patch, site);
	if (!do_write(site, patch, LG_SITE_LEN)) return refuse(why, cap, "could not write the bytes (%lu)", GetLastError());
	if (!read_mem(site, now, LG_SITE_LEN) || memcmp(now, patch, LG_SITE_LEN) != 0) {
		do_write(site, env.stock + env.siteOff, LG_SITE_LEN);
		return refuse(why, cap, "the bytes read back different after writing; the stock bytes were put back");
	}
	g_installed = true;
	return true;
}

bool loadguard_holds(char *why, unsigned cap)
{
	unsigned at = 0; Shape s;
	if (why && cap) why[0] = 0;
	if (!g_installed) return refuse(why, cap, "the guard is not installed");
	s = classify(g_env, &at);
	if (s == SHAPE_GUARDED) return true;
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the case cannot be read");
	if (s == SHAPE_STOCK) return refuse(why, cap, "the six bytes hold the stock bytes again: something else has put them back");
	return refuse(why, cap, "the case has changed at offset %u (found %02X; stock %02X%s)", at, g_env.win[at], g_env.stock[at],
	              (at >= g_env.siteOff && at < g_env.siteOff + LG_SITE_LEN) ? ", and the guard's jump is not there either" : "");
}

bool loadguard_remove(void)
{
	if (!loadguard_holds(NULL, 0)) return false;
	if (!do_write(g_env.win + g_env.siteOff, g_env.stock + g_env.siteOff, LG_SITE_LEN)) return false;
	g_installed = false;
	return true;
}

void loadguard_describe(const char *rec, char *out, unsigned cap)
{
	char path[LG_REC_FIELD_LEN + 1], cls[LG_REC_FIELD_LEN + 1];
	unsigned i; bool ok;
	if (!out || !cap) return;
	path[0] = cls[0] = 0;
	ok = read_mem((const unsigned char *)rec + LG_REC_PATH_OFF, (unsigned char *)path, LG_REC_FIELD_LEN) &&
	     read_mem((const unsigned char *)rec + LG_REC_CLASS_OFF, (unsigned char *)cls, LG_REC_FIELD_LEN);
	if (!ok) { _snprintf(out, cap, "(the record at %p cannot be read)", (const void *)rec); out[cap - 1] = 0; return; }
	path[LG_REC_FIELD_LEN] = 0; cls[LG_REC_FIELD_LEN] = 0;
	for (i = 0; path[i]; i++) if ((unsigned char)path[i] < 0x20 || (unsigned char)path[i] > 0x7E) path[i] = '?';
	for (i = 0; cls[i]; i++)  if ((unsigned char)cls[i] < 0x20  || (unsigned char)cls[i] > 0x7E)  cls[i] = '?';
	_snprintf(out, cap, "'%s' (class '%s')", path, cls);
	out[cap - 1] = 0;
}
