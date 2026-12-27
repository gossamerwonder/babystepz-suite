#include "conflicts.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static CfEnv    g_e;
static UINT_PTR g_timer = 0;
static bool     g_on = false, g_seen = false, g_done = false;
static DWORD    g_seenAt = 0;

void conflicts_scan(const CfEnv &e, CfFound &f)
{
	memset(&f, 0, sizeof(f));
	__try { f.petzaRuns = e.petzaRuns && e.petzaRuns(f.petza, sizeof(f.petza)); } __except (EXCEPTION_EXECUTE_HANDLER) { f.petzaRuns = false; }
}

static void add(char *out, unsigned cap, const char *fmt, ...)
{
	size_t n = strlen(out); va_list ap;
	if (n + 1 >= cap) return;
	va_start(ap, fmt); _vsnprintf(out + n, cap - n - 1, fmt, ap); va_end(ap);
	out[cap - 1] = 0;
}

void conflicts_text(const CfEnv &e, const CfFound &f, char *out, unsigned cap)
{
	out[0] = 0;
	if (f.petzaRuns)
		add(out, cap, "PetzA is running (%s). Babystepz does PetzA's work itself and normally keeps PetzA from starting, but the game came to this file before it came to !Babystepz.toy.\n\n"
		    "Close Babyz and give the file its old name back, PetzA.toy, or move it out of\n      %s\\Resource\\Toyz", f.petza, e.gameDir);
}

static void log_found(const CfFound &f, const char *when)
{
	if (g_e.log && f.petzaRuns) g_e.log("other mods (%s): PetzA: RUNNING, from %s", when, f.petza);
}

static void show(HWND w, const char *text) { if (g_e.show) g_e.show(w, text); else MessageBoxA(w, text, "Babystepz", MB_OK | MB_ICONWARNING); }

int conflicts_try(DWORD now)
{
	CfFound f; static char text[3000]; HWND w; bool ready = false;
	if (!g_on || g_done) return 1;
	w = g_e.findMain();
	if (!w || !IsWindow(w)) return 0;
	if (!g_seen) {
		__try { ready = g_e.ready(); } __except (EXCEPTION_EXECUTE_HANDLER) { ready = false; }
		if (ready) { g_seen = true; g_seenAt = now; }
		return 0;
	}
	if (now - g_seenAt < g_e.delayMs) return 0;
	g_done = true;
	if (g_timer) { KillTimer(NULL, g_timer); g_timer = 0; }
	conflicts_scan(g_e, f);
	if (f.petzaRuns) {
		log_found(f, "the player is told");
		conflicts_text(g_e, f, text, sizeof(text));
		show(w, text);
	}
	return 1;
}
static void CALLBACK tick(HWND, UINT, UINT_PTR, DWORD) { conflicts_try(GetTickCount()); }

void conflicts_start(const CfEnv &e)
{
	CfFound f;
	if (g_on) return;
	g_e = e; if (!g_e.delayMs) g_e.delayMs = 3500;
	g_on = true; g_seen = g_done = false;
	conflicts_scan(g_e, f);
	log_found(f, "at load");
	if (g_e.quiet) { g_done = true; return; }
	g_timer = SetTimer(NULL, 0, 250, tick);
}

void conflicts_stop(void) { if (g_timer) { KillTimer(NULL, g_timer); g_timer = 0; } g_on = false; }
