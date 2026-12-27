#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "adjheal.h"

#define MAX_WIN    512
#define MAX_KNOWN  32
#define MAX_LOGGED 100

static AdjHealEnv    g_env;
static bool          g_installed;
static unsigned      g_slotOff;
static AdjHealWriter g_writer;
static AdjHealStats  g_st;
static const void   *g_known[MAX_KNOWN];
static unsigned      g_nknown;
static unsigned      g_logged;
static unsigned char g_skipMap[AH_MAX_ADJ];

typedef void (__fastcall *FnExtra)(void *self, void *edx, int fresh, void *host);

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void say(const char *fmt, ...)
{
	char buf[700]; va_list ap;
	if (!g_env.log) return;
	if (g_logged >= MAX_LOGGED) return;
	g_logged++;
	va_start(ap, fmt); _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap); buf[sizeof(buf) - 1] = 0;
	g_env.log("%s%s", buf, g_logged == MAX_LOGGED ? " (further adjective-heal lines are counted but not logged)" : "");
}

static bool is_pristine(const unsigned char *toy)
{
	unsigned i;
	for (i = 0; i < g_env.adjCount; i++) {
		if (g_skipMap[i]) continue;
		if (*(const int *)(toy + g_env.adjBase + 4u * i) != -1) return false;
	}
	return true;
}

static bool is_known(const void *vt)
{
	unsigned i;
	for (i = 0; i < g_nknown; i++) if (g_known[i] == vt) return true;
	return false;
}

static void remember(const void *vt)
{
	if (g_nknown < MAX_KNOWN) g_known[g_nknown++] = vt;
}

static void module_of(const void *addr, char *out, unsigned cap)
{
	HMODULE h = NULL; char path[MAX_PATH]; const char *b; unsigned n;
	if (!cap) return;
	out[0] = 0;
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &h) && h) {
		n = GetModuleFileNameA(h, path, sizeof(path));
		if (n && n < sizeof(path)) {
			b = strrchr(path, '\\');
			b = b ? b + 1 : path;
			_snprintf(out, cap, "%s", b);
			out[cap - 1] = 0;
			return;
		}
	}
	_snprintf(out, cap, "(class table at %p)", addr);
	out[cap - 1] = 0;
}

static int adj(const unsigned char *toy, unsigned i) { return *(const int *)(toy + g_env.adjBase + 4u * i); }

static void heal_one(void *toy, unsigned flagword)
{
	const unsigned char *t = (const unsigned char *)toy;
	const void *vt; FnExtra fn; char who[96];
	g_st.seen++;
	if ((flagword & 0xFFu) != 0) { g_st.fresh++; return; }
	g_st.loaded++;
	if (!is_pristine(t)) return;
	g_st.pristine++;
	vt = *(const void *const *)t;
	module_of(vt, who, sizeof(who));
	if (is_known(vt)) { g_st.known++; return; }
	fn = (FnExtra)((void *const *)vt)[g_env.slotExtra];
	__try { fn(toy, 0, 1, NULL); }
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_st.faults++; remember(vt);
		say("adjective heal: a toy of %s loaded with every adjective unset (Friction %d, Size %d); running its own init, as the engine does for a new toy, FAULTED (contained); that class is not asked again this run",
		    who, adj(t, g_env.adjFriction), adj(t, g_env.adjSize));
		return;
	}
	if (is_pristine(t)) {
		g_st.noEffect++; remember(vt);
		say("adjective heal: a toy of %s loaded with every adjective unset; running its own init, as the engine does for a new toy, set none: nothing to heal, and that class is not asked again this run", who);
		return;
	}
	g_st.healed++;
	say("adjective heal: a toy of %s loaded with every adjective unset; ran its own init as the engine does for a new toy, "
	    "InitToy(true, no host): now Friction %d, Size %d, Mass %d, Bounce %d. The next save keeps them.",
	    who, adj(t, g_env.adjFriction), adj(t, g_env.adjSize), adj(t, g_env.adjMass), adj(t, g_env.adjBounce));
}

static void __cdecl adjheal_after(void *toy, unsigned flagword)
{
	__try { heal_one(toy, flagword); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}

static __declspec(naked) void heal_stub(void)
{
	__asm {
		push  ebp
		mov   ebp, esp
		push  esi
		mov   esi, ecx
		mov   eax, dword ptr [esi]
		mov   edx, g_slotOff
		push  dword ptr [ebp+0Ch]
		push  dword ptr [ebp+8]
		call  dword ptr [eax+edx]
		push  dword ptr [ebp+8]
		push  esi
		call  adjheal_after
		add   esp, 8
		pop   esi
		pop   ebp
		ret   8
	}
}

static void patch_bytes(unsigned char out[AH_REPLACED_LEN], const unsigned char *site)
{
	int rel = (int)((const unsigned char *)heal_stub - (site + 5));
	out[0] = 0xE8;
	memcpy(out + 1, &rel, 4);
	out[5] = 0x90;
}

int adjheal_real_write(unsigned char *at, const unsigned char *bytes, unsigned n)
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
	return g_writer ? g_writer(at, bytes, n) : adjheal_real_write(at, bytes, n);
}

void adjheal_set_writer(AdjHealWriter w) { g_writer = w; }
void adjheal_internals(const void **stub) { if (stub) *stub = (const void *)heal_stub; }
AdjHealStats adjheal_stats(void) { return g_st; }

void adjheal_reset(void)
{
	memset(&g_st, 0, sizeof(g_st));
	memset(g_known, 0, sizeof(g_known)); g_nknown = 0;
	g_logged = 0;
}

static bool read_mem(const unsigned char *at, unsigned char *out, unsigned n)
{
	__try { memcpy(out, at, n); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

enum Shape {
	SHAPE_UNREADABLE,
	SHAPE_STOCK,
	SHAPE_HEALING,
	SHAPE_OTHER
};

static Shape classify(const AdjHealEnv &e, unsigned *at)
{
	unsigned char live[MAX_WIN], patch[AH_REPLACED_LEN];
	unsigned i; bool sixStock = true, sixPatch = true;
	if (e.winLen > sizeof(live) || !read_mem(e.win, live, e.winLen)) return SHAPE_UNREADABLE;
	patch_bytes(patch, e.win + e.siteOff);
	for (i = 0; i < e.winLen; i++) {
		if (i >= e.siteOff && i < e.siteOff + AH_REPLACED_LEN) {
			if (live[i] != e.stock[i]) sixStock = false;
			if (live[i] != patch[i - e.siteOff]) sixPatch = false;
			continue;
		}
		if (live[i] != e.stock[i]) { *at = i; return SHAPE_OTHER; }
	}
	if (sixStock) return SHAPE_STOCK;
	if (sixPatch) return SHAPE_HEALING;
	*at = e.siteOff;
	for (i = e.siteOff; i < e.siteOff + AH_REPLACED_LEN; i++) if (live[i] != e.stock[i] && live[i] != patch[i - e.siteOff]) { *at = i; break; }
	return SHAPE_OTHER;
}

bool adjheal_install(const AdjHealEnv &env, char *why, unsigned cap)
{
	unsigned at = 0, i; Shape s; unsigned char patch[AH_REPLACED_LEN], now[AH_REPLACED_LEN], *site; unsigned disp;
	if (why && cap) why[0] = 0;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.win || !env.stock || !env.winLen) return refuse(why, cap, "the function, its stock bytes or their length is missing");
	if (env.winLen > MAX_WIN) return refuse(why, cap, "the %u-byte function is longer than the %u bytes this checks", env.winLen, (unsigned)MAX_WIN);
	if (env.siteOff + AH_REPLACED_LEN > env.winLen) return refuse(why, cap, "the six bytes' offset %u is outside the %u-byte function", env.siteOff, env.winLen);
	if (!env.adjCount || env.adjCount > AH_MAX_ADJ) return refuse(why, cap, "the adjective count %u is not between 1 and %u", env.adjCount, (unsigned)AH_MAX_ADJ);
	if (env.nskip > AH_MAX_SKIP || (env.nskip && !env.skip)) return refuse(why, cap, "the list of adjectives the constructors set is missing or longer than %u", (unsigned)AH_MAX_SKIP);
	for (i = 0; i < env.nskip; i++) if (env.skip[i] >= env.adjCount) return refuse(why, cap, "adjective %u in the constructors' list is outside the %u adjectives", (unsigned)env.skip[i], env.adjCount);
	memcpy(&disp, env.stock + env.siteOff + 2, 4);
	if (env.stock[env.siteOff] != 0xFF || env.stock[env.siteOff + 1] != 0x90 || disp != 4u * env.slotExtra)
		return refuse(why, cap, "the stock six bytes are not `call [eax+%X]` for slot %u (found %02X %02X, displacement %X)", 4u * env.slotExtra, env.slotExtra, env.stock[env.siteOff], env.stock[env.siteOff + 1], disp);
	s = classify(env, &at);
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the function cannot be read");
	if (s == SHAPE_HEALING) return refuse(why, cap, "the six bytes already hold this heal's call and the rest is stock: nothing to write, and Babystepz does not own it");
	if (s == SHAPE_OTHER) {
		if (at >= env.siteOff && at < env.siteOff + AH_REPLACED_LEN) {
			unsigned char six[AH_REPLACED_LEN];
			if (!read_mem(env.win + env.siteOff, six, AH_REPLACED_LEN)) return refuse(why, cap, "the function cannot be read");
			return refuse(why, cap, "the six bytes are not stock (%02X %02X %02X %02X %02X %02X): something else has changed them, so the heal leaves them alone", six[0], six[1], six[2], six[3], six[4], six[5]);
		}
		return refuse(why, cap, "the function differs from the stock bytes at offset %u (found %02X, expected %02X): something else has changed it, or this is not the game Babystepz was derived from, so the heal leaves it alone",
		              at, env.win[at], env.stock[at]);
	}

	g_env = env;
	memset(g_skipMap, 0, sizeof(g_skipMap));
	for (i = 0; i < env.nskip; i++) g_skipMap[env.skip[i]] = 1;
	g_slotOff = 4u * env.slotExtra;
	adjheal_reset();
	site = env.win + env.siteOff;
	patch_bytes(patch, site);
	if (!do_write(site, patch, AH_REPLACED_LEN)) return refuse(why, cap, "could not write the bytes (%lu)", GetLastError());
	if (!read_mem(site, now, AH_REPLACED_LEN) || memcmp(now, patch, AH_REPLACED_LEN) != 0) {
		do_write(site, env.stock + env.siteOff, AH_REPLACED_LEN);
		return refuse(why, cap, "the bytes read back different after writing; the stock bytes were put back");
	}
	g_installed = true;
	return true;
}

bool adjheal_holds(char *why, unsigned cap)
{
	unsigned at = 0; Shape s;
	if (why && cap) why[0] = 0;
	if (!g_installed) return refuse(why, cap, "the heal is not installed");
	s = classify(g_env, &at);
	if (s == SHAPE_HEALING) return true;
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the function cannot be read");
	if (s == SHAPE_STOCK) return refuse(why, cap, "the six bytes hold the stock bytes again: something else has put them back");
	return refuse(why, cap, "the function has changed at offset %u (found %02X; stock %02X%s)", at, g_env.win[at], g_env.stock[at],
	              (at >= g_env.siteOff && at < g_env.siteOff + AH_REPLACED_LEN) ? ", and the heal's call is not there either" : "");
}

bool adjheal_remove(void)
{
	if (!adjheal_holds(NULL, 0)) return false;
	if (!do_write(g_env.win + g_env.siteOff, g_env.stock + g_env.siteOff, AH_REPLACED_LEN)) return false;
	g_installed = false;
	return true;
}
