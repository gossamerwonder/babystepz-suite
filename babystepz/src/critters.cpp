#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "critters.h"
#include "bytepatch.h"
#include "critters_pins.h"
#include "memoryz_addrs.h"

#define MAX_SNAP 1024

static CrittersEnv g_env;
static bool        g_off[CRITTER_COUNT];
static unsigned    g_refused[CRITTER_COUNT];
static bool        g_strangerLogged[CRITTER_COUNT];
static BytePatch   g_p;
static void       *g_cont;

static const char *const NAMES[CRITTER_COUNT] = { "butterfly", "bunny" };

static void lg(const char *fmt, ...)
{
	char b[700]; va_list ap; int n;
	if (!g_env.log) return;
	va_start(ap, fmt); n = _vsnprintf(b, sizeof(b) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(b) - 1;
	b[n] = 0;
	g_env.log("%s", b);
}

static bool refuse(char *why, unsigned cap, const char *text)
{
	if (why && cap) { _snprintf(why, cap - 1, "%s", text); why[cap - 1] = 0; }
	return false;
}

static bool call_is(const unsigned char *ret, unsigned retOff, const unsigned char *want, const unsigned char *mask, unsigned len)
{
	const unsigned char *p = ret - retOff; unsigned i;
	for (i = 0; i < len; i++) if (mask[i] && p[i] != want[i]) return false;
	return true;
}

static bool file_is(const char *path, const char *file)
{
	const char *a = strrchr(path, '\\'), *b = strrchr(path, '/');
	if (b > a) a = b;
	return _stricmp(a ? a + 1 : path, file) == 0;
}

static int not_made(Critter c)
{
	if (g_refused[c]++ == 0) lg("critters: the first %s of this run was asked for and not made (it is switched off)", NAMES[c]);
	return 1;
}

static void stranger(Critter c, const unsigned char *ret)
{
	if (g_strangerLogged[c]) return;
	g_strangerLogged[c] = true;
	lg("critters: a %s was asked for by code this part does not know (it returns to %p), so it was made although it is switched off; said once a run", NAMES[c], (const void *)ret);
}

static int decide(const unsigned char *ret, int type, const char *path, int index)
{
	if (type != (int)CRIT_LOAD_TYPE || !path) return 0;
	if (g_off[CRITTER_BUTTERFLY] && index == (int)CRIT_BUTTERFLY_INDEX) {
		if (call_is(ret, CRIT_BUTTERFLYCALL_RET, EXPECT_Critters_ButterflyCall, MASK_Critters_ButterflyCall, sizeof(EXPECT_Critters_ButterflyCall))) return not_made(CRITTER_BUTTERFLY);
		if (file_is(path, CRIT_FILE_BUTTERFLY)) stranger(CRITTER_BUTTERFLY, ret);
	}
	if (g_off[CRITTER_BUNNY] && file_is(path, CRIT_FILE_BUNNY)) {
		if (call_is(ret, CRIT_BUNNYCALL_RET, EXPECT_Critters_BunnyCall, MASK_Critters_BunnyCall, sizeof(EXPECT_Critters_BunnyCall))) return not_made(CRITTER_BUNNY);
		stranger(CRITTER_BUNNY, ret);
	}
	return 0;
}

extern "C" int __cdecl critters_decide(const unsigned char *ret, int type, const char *path, int index)
{
	int r = 0;
	__try { r = decide(ret, type, path, index); }
	__except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
	return r;
}

__declspec(naked) static void dllnew_stub(void)
{
	__asm {
		mov   eax, dword ptr [esp]
		push  dword ptr [esp + 0x0C]
		push  dword ptr [esp + 0x0C]
		push  dword ptr [esp + 0x0C]
		push  eax
		call  critters_decide
		add   esp, 0x10
		test  eax, eax
		jne   none
		push  ebp
		mov   ebp, esp
		sub   esp, 0x3C
		jmp   dword ptr [g_cont]
	none:
		xor   eax, eax
		ret
	}
}

void critters_init(const CrittersEnv &env) { g_env = env; }
bool critters_disabled(Critter c) { return g_off[c]; }
bool critters_installed(void) { return g_p.installed; }
bool critters_holds(char *why, unsigned cap) { return bytepatch_holds(g_p, why, cap); }
unsigned critters_refused(Critter c) { return g_refused[c]; }

static bool jump_in(char *why, unsigned cap)
{
	int rel; unsigned i;
	if (g_p.installed) return bytepatch_holds(g_p, why, cap);
	if (!g_env.dllNew) return refuse(why, cap, "the game's DLLNew was not given");
	memset(&g_p, 0, sizeof(g_p));
	g_p.at = g_env.dllNew; g_p.stock = EXPECT_Critters_DllNew; g_p.len = sizeof(EXPECT_Critters_DllNew);
	memcpy(g_p.wanted, EXPECT_Critters_DllNew, g_p.len);
	rel = (int)((const unsigned char *)(const void *)dllnew_stub - (g_env.dllNew + 5));
	g_p.wanted[0] = 0xE9;
	memcpy(g_p.wanted + 1, &rel, 4);
	for (i = 5; i < CRIT_DLLNEW_SITE_LEN; i++) g_p.wanted[i] = 0x90;
	g_cont = g_env.dllNew + CRIT_DLLNEW_SITE_LEN;
	return bytepatch_install(g_p, why, cap);
}

bool critters_disable(Critter c, bool off, char *why, unsigned cap)
{
	if (off && !jump_in(why, cap)) return false;
	g_off[c] = off;
	if (!g_off[CRITTER_BUTTERFLY] && !g_off[CRITTER_BUNNY] && g_p.installed && !bytepatch_remove(g_p))
		lg("critters: both animals may come again, but the jump could not be taken out (something else changed DLLNew's head); it lets every call through");
	return true;
}

typedef void *(__fastcall *SlotP)(void *self, void *edx);
typedef unsigned (__fastcall *SlotB)(void *self, void *edx, unsigned on);

static bool readable(const void *p, unsigned n)
{
	MEMORY_BASIC_INFORMATION m;
	if (!p || !VirtualQuery(p, &m, sizeof(m)) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
	return (const unsigned char *)p + n <= (const unsigned char *)m.BaseAddress + m.RegionSize;
}

static bool class_is(void **vt, const char *name)
{
	unsigned n = (unsigned)strlen(name) + 1;
	const unsigned char *col = readable(vt - 1, sizeof(void *)) ? (const unsigned char *)vt[-1] : NULL;
	const unsigned char *td = readable(col, OFF_RTTI_COL_TypeDescriptor + 4) ? *(const unsigned char *const *)(col + OFF_RTTI_COL_TypeDescriptor) : NULL;
	return readable(td, OFF_RTTI_TD_Name + n) && memcmp(td + OFF_RTTI_TD_Name, name, n) == 0;
}

int critters_sweep(int *held)
{
	void *snap[MAX_SNAP]; int n = 0, i, gone = 0, kept = 0;
	if (held) *held = 0;
	if (!g_env.oberon || (!g_off[CRITTER_BUTTERFLY] && !g_off[CRITTER_BUNNY])) return 0;
	__try {
		void **data = *(void ***)(g_env.oberon + OFF_Oberon_FastList + OFF_PfVector_Data);
		int cnt = *(const int *)(g_env.oberon + OFF_Oberon_FastList + OFF_PfVector_Count);
		if (data) for (i = 0; i < cnt && n < MAX_SNAP; i++) snap[n++] = data[i];
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("critters: the game's sprite list cannot be read, so an animal that is already out stays until it leaves by itself"); return 0; }
	for (i = 0; i < n; i++) {
		__try {
			void **vt; Critter c;
			if (!readable(snap[i], sizeof(void *))) continue;
			vt = *(void ***)snap[i];
			if (g_off[CRITTER_BUTTERFLY] && class_is(vt, CRIT_CLASS_BUTTERFLY)) c = CRITTER_BUTTERFLY;
			else if (g_off[CRITTER_BUNNY] && class_is(vt, CRIT_CLASS_BUNNY)) c = CRITTER_BUNNY;
			else continue;
			if (((SlotP)vt[CRIT_SLOT_GRABBING])(snap[i], 0)) { kept++; lg("critters: a %s is being held; it is left alone", NAMES[c]); continue; }
			((SlotB)vt[CRIT_SLOT_DELETE])(snap[i], 0, 1);
			gone++;
			lg("critters: a %s that was already out is sent away", NAMES[c]);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { lg("critters: exception 0x%08X on one sprite; skipped", GetExceptionCode()); }
	}
	if (held) *held = kept;
	return gone;
}

void critters_reset(void)
{
	if (g_p.installed) bytepatch_remove(g_p);
	memset(&g_p, 0, sizeof(g_p)); memset(&g_env, 0, sizeof(g_env));
	memset(g_off, 0, sizeof(g_off)); memset(g_refused, 0, sizeof(g_refused)); memset(g_strangerLogged, 0, sizeof(g_strangerLogged));
	g_cont = NULL;
}
