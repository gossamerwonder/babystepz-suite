#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "traitslnz.h"

static TraitsLnzEnv   g_env;
static TraitsLnzStats g_st;
static bool           g_installed = false;
static bool           g_on = false;
static void          *g_target = NULL;
static unsigned char  g_stock[5], g_call[5];

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void __cdecl after(void *linez, void *os)
{
	const char *text; unsigned len = 0, code = 0;
	g_st.calls++;
	if (!g_on) return;
	__try {
		g_st.asked++;
		text = g_env.sectionFor(linez, &len);
		if (!text || !len) return;
		if (g_env.write(os, text, len)) {
			g_st.appended++;
			if (g_st.appended <= 10 && g_env.log) g_env.log("traits: the [Personality Traits] section (%u bytes) was written into the text of Linez %p", len, linez);
		}
		else {
			g_st.writeFails++;
			if (g_env.log) g_env.log("traits: the cache stream refused the [Personality Traits] section (%u bytes); the stream's state was cleared so the game's own NUL byte still lands", len);
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_on = false; g_st.faults++;
		if (g_env.log) g_env.log("traits: exception 0x%08X appending to a Linez's text; the section is OFF for the rest of this session (the site still makes the engine's own call)", code);
	}
}

__declspec(naked) static void stub(void)
{
	__asm {
		push ecx
		push dword ptr [esp + 8]
		call dword ptr [g_target]
		pop  ecx
		push dword ptr [esp + 4]
		push ecx
		call after
		add  esp, 8
		ret  4
	}
}

void *traitslnz_stub_address(void) { return (void *)stub; }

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

bool traitslnz_install(const TraitsLnzEnv &env, char *why, unsigned cap)
{
	unsigned char want[5]; char got[16]; unsigned i;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.site || !env.streamOut || !env.sectionFor || !env.write) return refuse(why, cap, "the site, Linez::StreamOut, the section text or the stream writer is missing");
	rel_call(want, env.site, env.streamOut);
	__try {
		if (memcmp(env.site, want, 5)) {
			for (i = 0; i < 5; i++) _snprintf(got + 3 * i, 4, "%02X ", env.site[i]);
			got[14] = 0;
			return refuse(why, cap, "the site holds %s, not the stock call to Linez::StreamOut: something else has changed it, so Memoryz leaves it alone", got);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the site cannot be read"); }
	g_env = env;
	memset(&g_st, 0, sizeof(g_st));
	g_target = env.streamOut;
	memcpy(g_stock, want, 5);
	rel_call(g_call, env.site, (const void *)stub);
	g_on = true;
	if (!write_code(env.site, g_call, 5)) { g_on = false; return refuse(why, cap, "could not write the call (%lu)", GetLastError()); }
	g_installed = true;
	return true;
}

bool traitslnz_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "the call site is not installed");
	__try { if (memcmp(g_env.site, g_call, 5)) return refuse(why, cap, "the site no longer holds Memoryz's call: something else has written it"); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the site cannot be read"); }
	return true;
}

bool traitslnz_live(void) { return g_installed && g_on; }
void traitslnz_stats(TraitsLnzStats *out) { *out = g_st; }

bool traitslnz_remove(void)
{
	if (!g_installed) return false;
	if (memcmp(g_env.site, g_call, 5)) return false;
	if (!write_code(g_env.site, g_stock, 5)) return false;
	g_installed = false; g_on = false;
	memset(&g_st, 0, sizeof(g_st));
	return true;
}
