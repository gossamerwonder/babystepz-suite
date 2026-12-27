#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "missingtoys.h"
#include "missingtoys_pins.h"
#include "bytepatch.h"

#define NSITES    ((unsigned)(sizeof(MISS_SITES) / sizeof(MISS_SITES[0])))
#define STUB      64u
#define PAGE      4096u
#define MAX_ROOMS ((PAGE / STUB - NSITES) / 2)

static MissingToysEnv  g_env;
static BytePatch       g_p[NSITES];
static unsigned char  *g_page;
static unsigned        g_stubs, g_skipped, g_kitchens;
static bool            g_on;

static bool refuse(char *why, unsigned cap, const char *text)
{
	if (why && cap) { _snprintf(why, cap - 1, "%s", text); why[cap - 1] = 0; }
	return false;
}

static void __cdecl told(const char *what)
{
	if (g_skipped++ < 40) g_env.log("missing toys: left out, not installed: %s", what);
}

static void to(unsigned char *&c, const void *p) { int d = (int)((const unsigned char *)p - (c + 4)); memcpy(c, &d, 4); c += 4; }
static void raw(unsigned char *&c, const void *b, unsigned n) { memcpy(c, b, n); c += n; }

static const unsigned char *stub(const void *before, unsigned nBefore, const void *test, unsigned nTest, const void *after, const void *other, const void *on, const void *skip, const char *what)
{
	unsigned char *start, *c, *jz;
	if (!g_page || (g_stubs + 1) * STUB > PAGE) return NULL;
	start = c = g_page + g_stubs++ * STUB;
	raw(c, before, nBefore); raw(c, test, nTest);
	*c++ = 0x74; jz = c++;
	if (other) { raw(c, after, 4); *c++ = 0x0F; *c++ = 0x84; to(c, other); }
	*c++ = 0xE9; to(c, on);
	*jz = (unsigned char)(c - jz - 1);
	*c++ = 0x60; *c++ = 0x68; raw(c, &what, 4);
	*c++ = 0xE8; to(c, (const void *)&told);
	*c++ = 0x59; *c++ = 0x61; *c++ = 0xE9; to(c, skip);
	FlushInstructionCache(GetCurrentProcess(), start, STUB);
	return start;
}
static void jump_bytes(unsigned char *out, const unsigned char *at, const unsigned char *s) { int d = (int)(s - (at + 5)); out[0] = 0xE9; memcpy(out + 1, &d, 4); out[5] = 0x90; }

bool missingtoys_install(const MissingToysEnv &env, char *why, unsigned cap)
{
	unsigned i; char w[300];
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.at || !env.log) return refuse(why, cap, "something it needs was not given");
	g_env = env; g_stubs = g_skipped = g_kitchens = 0; memset(g_p, 0, sizeof(g_p));
	if (!g_page) g_page = (unsigned char *)VirtualAlloc(NULL, PAGE, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!g_page) return refuse(why, cap, "no memory for its instructions");
	for (i = 0; i < NSITES; i++) {
		const MissSite &m = MISS_SITES[i]; unsigned char test[7] = { 0x83, 0xBD };
		const unsigned char *s;
		memcpy(test + 2, &m.answer, 4); test[6] = 0;
		s = stub(m.stock, m.other ? 0 : 6, test, 7, m.stock, m.other ? env.at(m.other) : NULL, env.at(m.va + 6), env.at(m.skip), m.what);
		if (!s) return refuse(why, cap, "no room for its instructions");
		g_p[i].at = env.at(m.va); g_p[i].stock = m.stock; g_p[i].len = 6;
		jump_bytes(g_p[i].wanted, g_p[i].at, s);
	}
	for (i = 0; i < NSITES; i++) {
		if (bytepatch_install(g_p[i], w, sizeof(w))) continue;
		if (why && cap) { _snprintf(why, cap - 1, "%08X: %s", MISS_SITES[i].va, w); why[cap - 1] = 0; }
		while (i-- > 0) bytepatch_remove(g_p[i]);
		return false;
	}
	return g_on = true;
}

bool missingtoys_holds(char *why, unsigned cap)
{
	if (!g_on) return refuse(why, cap, "not installed");
	for (unsigned i = 0; i < NSITES; i++) if (!bytepatch_holds(g_p[i], why, cap)) return false;
	return true;
}

void missingtoys_remove(void)
{
	for (unsigned i = NSITES; i-- > 0; ) if (g_p[i].installed) bytepatch_remove(g_p[i]);
	g_on = false;
}

static int kitchen_code(const unsigned char *b)
{
	unsigned char want[sizeof(KITCHEN_STOCK)], have[sizeof(KITCHEN_STOCK)]; unsigned i, v; int r = 0;
	__try {
		const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew);
		if (nt->OptionalHeader.SizeOfImage < KITCHEN_RVA + sizeof(have)) return 0;
		memcpy(have, b + KITCHEN_RVA, sizeof(have)); memcpy(want, KITCHEN_STOCK, sizeof(want));
		for (i = 0; i < sizeof(KITCHEN_MOVED) / sizeof(KITCHEN_MOVED[0]); i++) {
			memcpy(&v, want + KITCHEN_MOVED[i], 4); v += (unsigned)(UINT_PTR)b - KITCHEN_BASE; memcpy(want + KITCHEN_MOVED[i], &v, 4);
		}
		if (!memcmp(have, want, sizeof(have))) return 1;
		for (i = 0; i < 2; i++) {
			const unsigned at = KITCHEN_SITES[i].rva - KITCHEN_RVA; int d; const unsigned char *s;
			memcpy(&d, have + at + 1, 4); s = b + KITCHEN_SITES[i].rva + 5 + d;
			if (have[at] == 0xE9 && g_page && s >= g_page && s < g_page + PAGE) { r++; memcpy(have + at, want + at, 6); }
		}
		return r == 2 && !memcmp(have, want, sizeof(have)) ? 2 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool missingtoys_room(HMODULE file)
{
	static const unsigned char TEST[2] = { 0x85, 0xC0 };
	unsigned char *b = (unsigned char *)file; BytePatch p[2]; char w[300]; unsigned i; int is;
	if (!g_on || !b || (is = kitchen_code(b)) == 0) return false;
	if (is == 2) return true;
	memset(p, 0, sizeof(p));
	for (i = 0; i < 2; i++) {
		const unsigned rva = KITCHEN_SITES[i].rva; const unsigned char *stock = KITCHEN_STOCK + (rva - KITCHEN_RVA), *s;
		if (g_kitchens >= MAX_ROOMS || (s = stub(stock, 6, TEST, 2, NULL, NULL, b + rva + 6, b + KITCHEN_SITES[i].skip, "the High Chair of this playscene")) == NULL) {
			g_env.log("missing toys: more kitchens than expected, this one stays as it is"); return false;
		}
		p[i].at = b + rva; p[i].stock = stock; p[i].len = 6; jump_bytes(p[i].wanted, p[i].at, s);
	}
	if (!bytepatch_install(p[0], w, sizeof(w))) { g_env.log("missing toys: a kitchen stays as it is: %s", w); return false; }
	if (!bytepatch_install(p[1], w, sizeof(w))) { bytepatch_remove(p[0]); g_env.log("missing toys: a kitchen stays as it is: %s", w); return false; }
	g_kitchens++;
	return true;
}

void missingtoys_counts(unsigned *skipped, unsigned *kitchens) { *skipped = g_skipped; *kitchens = g_kitchens; }
