#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "poopgate.h"
#include "poopgate_pins.h"

static_assert(PG_ARG_BYTES == 0x24u, "the stub's `ret 24h` must pop what the Filter pops (tools\\gen_poopgate_pins.py)");

static PoopGateEnv g_env;
static void       *g_stock;
static void       *g_stockDiaper;
static bool        g_poopOn, g_diaperOn;
static int         g_box = -2;
static unsigned    g_lastPoll;
static bool        g_havePoll;
static PoopGateStats g_st;
static const char *g_regKey   = POOPGATE_REG_KEY;
static const char *g_regValue = POOPGATE_REG_VALUE;

#define POOPGATE_WIDE 10000
static unsigned clock_ms(void) { return g_env.now ? g_env.now() : (unsigned)GetTickCount(); }

int poopgate_read_registry(const char *subkey, const char *value)
{
	HKEY h; DWORD type = 0, sz; unsigned char buf[64]; LONG r;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, subkey, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS) return 0;
	memset(buf, 0, sizeof(buf));
	sz = sizeof(buf) - 1;
	r = RegQueryValueExA(h, value, NULL, &type, buf, &sz);
	RegCloseKey(h);
	if (r == ERROR_FILE_NOT_FOUND) return 0;
	if (r != ERROR_SUCCESS) return -1;
	if (type == REG_DWORD && sz == 4) { DWORD v; memcpy(&v, buf, 4); return v != 0 ? 1 : 0; }
	if (type == REG_SZ || type == REG_EXPAND_SZ) {
		char *end; long v;
		buf[sizeof(buf) - 1] = 0;
		if (!buf[0]) return -1;
		v = strtol((const char *)buf, &end, 10);
		if (*end) return -1;
		return v != 0 ? 1 : 0;
	}
	return -1;
}

static const char *jle_text(char *out, unsigned cap)
{
	unsigned b0, b1;
	if (!g_env.jle) return "not read";
	__try { b0 = g_env.jle[0]; b1 = g_env.jle[1]; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return "unreadable"; }
	if (b0 == 0x7E && b1 == 0x07) _snprintf(out, cap, "7E 07, stock: PetzA has not applied its own box this session");
	else if (b0 == 0x90 && b1 == 0x90) _snprintf(out, cap, "90 90: PetzA has applied its own box, so the game's Filter answers 0 for every baby as well");
	else _snprintf(out, cap, "%02X %02X: neither stock nor PetzA's", b0, b1);
	out[cap - 1] = 0;
	return out;
}

static void state_line(int box)
{
	char t[160];
	const char *on  = g_poopOn && g_diaperOn ? "the poop goal is out for every baby and no baby's diaper reads dirty" : g_diaperOn ? "no baby's diaper reads dirty" : "the poop goal is out for every baby";
	const char *off = g_poopOn && g_diaperOn ? "the poop goal and every diaper reading are" : g_diaperOn ? "every diaper reading is" : "the poop goal is";
	if (!g_env.log) return;
	if (box == 1) g_env.log("poop gate: PetzA's \"Diapers can't be soiled\" box is TICKED (saved setting %s\\%s = 1): %s (PetzA's own two bytes: %s)", g_regKey, g_regValue, on, jle_text(t, sizeof(t)));
	else if (box == 0) g_env.log("poop gate: PetzA's \"Diapers can't be soiled\" box is not ticked (saved setting %s\\%s is 0 or absent): %s as stock (PetzA's own two bytes: %s)", g_regKey, g_regValue, off, jle_text(t, sizeof(t)));
	else g_env.log("poop gate: PetzA's saved setting %s\\%s is not readable as a number: %s as stock until it is", g_regKey, g_regValue, off);
}

static void poll_box(void)
{
	int box;
	unsigned now = clock_ms();
	if (!g_havePoll || now - g_lastPoll >= POOPGATE_POLL_MS) {
		g_lastPoll = now; g_havePoll = true; g_st.polls++;
		box = g_env.petzaBox ? g_env.petzaBox() : poopgate_read_registry(g_regKey, g_regValue);
		if (box != g_box) { g_box = box; state_line(box); }
		g_st.box = box;
	}
}

static int __cdecl poopgate_blocked(void *baby)
{
	g_st.tests++;
	__try { poll_box(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; g_st.passed++; return 0; }
	if (g_box == 1) { g_st.closed++; return 1; }
	g_st.passed++;
	__try { if (baby && g_env.staysPut && g_env.area && g_env.staysPut(baby) && g_env.area()) { g_st.wide++; return 2; } }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	return 0;
}

typedef int (__fastcall *FilterFn)(void *self, void *edx, int, int, int, int, int, int, int, int, int);
static int __cdecl poopgate_wide(void *self, const int *a)
{
	int *r = g_env.area(), was[4], v = 0;
	memcpy(was, r, sizeof(was));
	__try {
		r[0] = was[0] - POOPGATE_WIDE; r[2] = was[2] + POOPGATE_WIDE; r[3] = was[3] + POOPGATE_WIDE;
		v = ((FilterFn)g_stock)(self, NULL, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]);
	}
	__finally { memcpy(r, was, sizeof(was)); }
	return v;
}

__declspec(naked) static void poopgate_stub(void)
{
	__asm {
		push ecx
		push dword ptr [esp + 8]
		call poopgate_blocked
		add  esp, 4
		pop  ecx
		cmp  eax, 1
		je   closed
		ja   wide
		jmp  dword ptr [g_stock]
	wide:
		lea  eax, [esp + 4]
		push eax
		push ecx
		call poopgate_wide
		add  esp, 8
		ret  24h
	closed:
		xor  eax, eax
		ret  24h
	}
}

static int __cdecl poopgate_diaper_answer(void *self)
{
	int v;
	g_st.dReads++;
	__asm {
		mov ecx, self
		call dword ptr [g_stockDiaper]
		mov v, eax
	}
	if (v != 1) return v;
	g_st.dDirty++;
	__try { poll_box(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; return v; }
	if (g_box == 1) { g_st.dHidden++; return 0; }
	return v;
}

__declspec(naked) static void poopgate_diaper_stub(void)
{
	__asm {
		push ecx
		call poopgate_diaper_answer
		add  esp, 4
		ret
	}
}

static void adopt_env(const PoopGateEnv &env)
{
	g_env = env;
	g_box = -2; g_havePoll = false; g_lastPoll = 0;
}

bool poopgate_install(const PoopGateEnv &env, char *why, unsigned whyCap)
{
	if (!env.staysPut != !env.area) { if (why && whyCap) { _snprintf(why, whyCap, "who stays put and the area: both or neither"); why[whyCap - 1] = 0; } return false; }
	if (!env.stock) { if (why && whyCap) _snprintf(why, whyCap, "the poop goal's stock Filter is not given"); if (why && whyCap) why[whyCap - 1] = 0; return false; }
	adopt_env(env); g_stock = env.stock; g_poopOn = true;
	g_st.tests = g_st.closed = g_st.wide = g_st.passed = g_st.polls = g_st.faults = 0; g_st.box = -2;
	return true;
}

bool poopgate_diaper_install(const PoopGateEnv &env, char *why, unsigned whyCap)
{
	if (!env.stockDiaper) { if (why && whyCap) _snprintf(why, whyCap, "GetDiaperStatus's stock function is not given"); if (why && whyCap) why[whyCap - 1] = 0; return false; }
	if (!g_poopOn) { adopt_env(env); g_st.polls = g_st.faults = 0; g_st.box = -2; }
	g_stockDiaper = env.stockDiaper; g_diaperOn = true;
	g_st.dReads = g_st.dDirty = g_st.dHidden = 0;
	return true;
}

void *poopgate_filter(void) { return (void *)poopgate_stub; }

void *poopgate_diaper_status(void) { return (void *)poopgate_diaper_stub; }

PoopGateStats poopgate_stats(void) { return g_st; }

void poopgate_reset(void)
{
	memset(&g_env, 0, sizeof(g_env)); g_stock = NULL; g_stockDiaper = NULL; g_poopOn = g_diaperOn = false;
	g_box = -2; g_havePoll = false; g_lastPoll = 0;
	memset(&g_st, 0, sizeof(g_st)); g_st.box = -2;
	g_regKey = POOPGATE_REG_KEY; g_regValue = POOPGATE_REG_VALUE;
}

void poopgate_set_registry(const char *subkey, const char *value)
{
	g_regKey   = subkey ? subkey : POOPGATE_REG_KEY;
	g_regValue = value  ? value  : POOPGATE_REG_VALUE;
}
