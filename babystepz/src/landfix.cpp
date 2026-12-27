#include <windows.h>
#include <string.h>
#include <stdio.h>
#include "landfix.h"

static bool          g_on;
static LandFixEnv    g_env;
static char        **g_shl;
static unsigned      g_offView;
static volatile unsigned g_reads;

static __declspec(naked) void land_stub(void)
{
	__asm {
		mov eax, [edx + 0Ch]
		mov ecx, [edx + 10h]
		inc g_reads
		push edx
		mov edx, g_shl
		mov edx, [edx]
		test edx, edx
		jz done
		add edx, g_offView
		sub eax, [edx]
		sub ecx, [edx + 4]
	done:
		pop edx
		ret
	}
}

static bool refuse(char *why, unsigned cap, const char *what) { if (why && cap) _snprintf(why, cap - 1, "%s", what), why[cap - 1] = 0; return false; }

static void remove_patches(void) { bytepatch_remove(g_env.couch); bytepatch_remove(g_env.lying); }

static void call_of(BytePatch &p)
{
	int rel = (int)((const unsigned char *)(void *)land_stub - (p.at + 5));
	p.wanted[0] = 0xE8; memcpy(p.wanted + 1, &rel, 4); p.wanted[5] = 0x90; p.installed = false;
}

bool landfix_install(const LandFixEnv &env, char *why, unsigned cap)
{
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.shl || !env.offView || !env.log) return refuse(why, cap, "a cell or an offset is missing");
	if (!env.lying.at || env.lying.len != 6 || !env.couch.at || env.couch.len != 6) return refuse(why, cap, "a site has the wrong length");
	g_env = env; g_shl = env.shl; g_offView = env.offView; g_reads = 0;
	call_of(g_env.lying); call_of(g_env.couch);
	if (!bytepatch_install(g_env.lying, why, cap)) return false;
	if (!bytepatch_install(g_env.couch, why, cap)) { remove_patches(); return false; }
	return g_on = true;
}

bool landfix_holds(char *why, unsigned cap)
{
	if (!g_on) return refuse(why, cap, "not installed");
	return bytepatch_holds(g_env.lying, why, cap) && bytepatch_holds(g_env.couch, why, cap);
}

void landfix_stats(LandFixStats *out) { out->reads = g_reads; }

void landfix_remove(void)
{
	if (!g_on) return;
	remove_patches();
	g_on = false;
}
