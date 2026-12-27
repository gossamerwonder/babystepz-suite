#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "flavordraw.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef int (__cdecl *CalcFn)(int inborn, int association);

static FlavorDrawEnv   g_env;
static FlavorDrawStats g_st;
static bool            g_installed = false;
static bool            g_on = false;
static unsigned char   g_stock[5], g_call[5];

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

int flavordraw_eval(int inborn, int association, char *frame)
{
	int r = ((CalcFn)g_env.calc)(inborn, association), add, v; unsigned code = 0;
	char *outer, *link; void *sprite, *pers;
	g_st.calls++;
	if (!g_on) return r;
	__try {
		outer = AT(frame, 0, char *);
		if (AT(outer, 4, const void *) != g_env.matchReturn) { g_st.other++; return r; }
		g_st.match++;
		link   = AT(frame, g_env.offFrameLink, char *);
		sprite = link ? AT(link, g_env.offLinkTarget, void *) : NULL;
		pers   = AT(frame, g_env.offFramePers, void *);
		if (!sprite || !pers) return r;
		add = g_env.add(pers, sprite);
		if (!add) return r;
		g_st.added++; g_st.lastAdd = add;
		v = r + add;
		if (v > 100) v = 100; else if (v < 0) v = 0;
		if (v != r) { g_st.moved++; g_st.sumMoved += v - r; }
		return v;
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_on = false; g_st.faults++;
		if (g_env.log) g_env.log("flavor draw: exception 0x%08X reading an attitude's frame; the draw is OFF for the rest of this session (the site still calls the engine's own CalcAttitudeTowardsSprite and returns its answer unchanged)", code);
		return r;
	}
}

__declspec(naked) static void stub(void)
{
	__asm {
		push ebp
		push dword ptr [esp + 0Ch]
		push dword ptr [esp + 0Ch]
		call flavordraw_eval
		add  esp, 0Ch
		ret
	}
}

void *flavordraw_stub_address(void) { return (void *)stub; }

static bool write_code(unsigned char *at, const unsigned char *bytes, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, bytes, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return true;
}

static void rel_call(unsigned char *out, const unsigned char *at, const void *target)
{
	unsigned rel = (unsigned)((const unsigned char *)target - (at + 5));
	out[0] = 0xE8; memcpy(out + 1, &rel, 4);
}

bool flavordraw_install(const FlavorDrawEnv &env, char *why, unsigned cap)
{
	unsigned char want[5]; char got[16]; unsigned i;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.site || !env.calc || !env.matchReturn || !env.add) return refuse(why, cap, "the site, CalcAttitudeTowardsSprite, MatchAttitude's return or the taste is missing");
	if (env.offFrameLink <= 0 || env.offFramePers >= 0) return refuse(why, cap, "the worker's frame offsets are not an argument (link %d) and a local (Personality %d)", env.offFrameLink, env.offFramePers);
	rel_call(want, env.site, env.calc);
	__try {
		if (memcmp(env.site, want, 5)) {
			for (i = 0; i < 5; i++) _snprintf(got + 3 * i, 4, "%02X ", env.site[i]);
			got[14] = 0;
			return refuse(why, cap, "the site holds %s, not the stock call to CalcAttitudeTowardsSprite: something else has changed it, so Memoryz leaves it alone", got);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the site cannot be read"); }
	g_env = env;
	memset(&g_st, 0, sizeof(g_st));
	memcpy(g_stock, want, 5);
	rel_call(g_call, env.site, (const void *)stub);
	g_on = true;
	if (!write_code(env.site, g_call, 5)) { g_on = false; return refuse(why, cap, "could not write the call (%lu)", GetLastError()); }
	g_installed = true;
	return true;
}

bool flavordraw_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "the draw is not installed");
	__try { if (memcmp(g_env.site, g_call, 5)) return refuse(why, cap, "the site no longer holds Memoryz's call: something else has written it"); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the site cannot be read"); }
	return true;
}

bool flavordraw_live(void) { return g_installed && g_on; }
void flavordraw_stats(FlavorDrawStats *out) { *out = g_st; }

bool flavordraw_remove(void)
{
	if (!g_installed) return false;
	if (memcmp(g_env.site, g_call, 5)) return false;
	if (!write_code(g_env.site, g_stock, 5)) return false;
	g_installed = false; g_on = false;
	memset(&g_st, 0, sizeof(g_st));
	return true;
}
