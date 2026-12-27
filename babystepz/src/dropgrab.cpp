#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "dropgrab.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define DG_WATCH      32u
#define DG_MAX_FAULTS 5u

typedef void *(__fastcall *FnSet)(void *sprite, void *, void *by, void *from);

struct Watch { void *baby, *by; unsigned since; bool seen, inHands, done; };

static DropGrabEnv   g_env;
static DropGrabStats g_st;
static Watch         g_watch[DG_WATCH];
static bool          g_installed = false, g_on = false;
static unsigned      g_rows = 0, g_next = 0;

static bool refuse(char *why, unsigned cap, const char *text)
{
	if (why && cap) { _snprintf(why, cap - 1, "%s", text); why[cap - 1] = 0; }
	return false;
}

static bool is_baby(void *s) { return *(const void **)s == g_env.babyTable; }
static bool is_real(void *s) { return s && !(g_env.emptyCell && s == *g_env.emptyCell); }

static Watch *watch_of(void *baby)
{
	unsigned i;
	for (i = 0; i < DG_WATCH; i++) if (g_watch[i].baby == baby) return &g_watch[i];
	return NULL;
}

static void row(void *baby, void *by, const char *what, unsigned ms)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; char guid[33], who[200]; int i;
	if (!g_env.note || g_rows >= g_env.rowsMax) return;
	g_rows++;
	for (i = 0; i < 16; i++) _snprintf(guid + 2 * i, 3, "%02x", g[i]);
	guid[32] = 0;
	if (g_env.describe) g_env.describe(by, who, sizeof(who)); else strcpy(who, "?");
	g_env.note("baby_grab,%s,by=[%s],ms=%u,outcome=%s", guid, who, ms, what);
}

static void tick_inner(void *baby)
{
	void *by = AT(baby, g_env.offGrabber, void *); Watch *w = watch_of(baby); unsigned now; int addY;
	if (!is_real(by) || !is_baby(by)) { if (w) w->baby = NULL; return; }
	now = g_env.nowMs();
	if (!w) { w = &g_watch[g_next++ % DG_WATCH]; w->baby = NULL; }
	if (w->baby != baby || w->by != by) { w->baby = baby; w->by = by; w->seen = w->inHands = w->done = false; }
	if (AT(by, g_env.offHeld, void *) == baby || AT(by, g_env.offControl, void *) == baby) {
		w->seen = false;
		if (!w->inHands) { w->inHands = true; g_st.inHands++; row(baby, by, "in_her_hands", 0); }
		return;
	}
	if (!w->seen) { w->seen = true; w->since = now; g_st.marked++; return; }
	if (w->done || now - w->since < g_env.waitMs) return;
	w->done = true;
	addY = AT(baby, g_env.offAddY, int);
	((FnSet)(*(void ***)baby)[g_env.slotSetGrabbing])(baby, 0, NULL, NULL);
	AT(baby, g_env.offAddY, int) = addY;
	if (AT(baby, g_env.offGrabber, void *) == NULL) {
		g_st.cleared++;
		if (g_env.log && g_st.cleared == 1) g_env.log("a baby let go of by a baby: her mark was still on after %u ms, and is taken off, so she can be picked up again", now - w->since);
		row(baby, by, "set_free", now - w->since);
		w->baby = NULL;
	} else { g_st.failed++; row(baby, by, "still_marked", now - w->since); }
}

void dropgrab_tick(void *baby)
{
	if (!g_on || !baby) return;
	g_st.ticks++;
	__try { tick_inner(baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_st.faults++;
		if (g_env.log && g_st.faults == 1) g_env.log("a baby let go of by a baby: exception 0x%08X while reading who holds her: nothing is changed", GetExceptionCode());
		if (g_st.faults >= DG_MAX_FAULTS) { g_on = false; if (g_env.log) g_env.log("a baby let go of by a baby: OFF for this session after %u faults", g_st.faults); }
	}
}

bool dropgrab_wanted(const unsigned char *stock, unsigned len, unsigned planOff, unsigned controlOff, unsigned char *out)
{
	if (!stock || !out || len != DG_PATCH_LEN || planOff == controlOff || stock[0] != 0x8B || stock[1] != 0x88 || memcmp(stock + 2, &planOff, 4)) return false;
	memcpy(out, stock, 2);
	memcpy(out + 2, &controlOff, 4);
	return true;
}

bool dropgrab_install(const DropGrabEnv &env, char *why, unsigned cap)
{
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.babyTable || !env.slotSetGrabbing) return refuse(why, cap, "the babies' table or the slot of SetGrabbing is missing");
	if (env.offGrabber <= 0 || env.offControl <= 0 || env.offHeld <= 0 || env.offAddY <= 0 || env.offGuid <= 0) return refuse(why, cap, "an offset is missing");
	if (!env.nowMs) return refuse(why, cap, "there is no clock");
	g_env = env;
	if (!g_env.waitMs) g_env.waitMs = DG_WAIT_MS;
	if (!g_env.rowsMax) g_env.rowsMax = 60;
	memset(&g_st, 0, sizeof(g_st)); memset(g_watch, 0, sizeof(g_watch)); g_rows = 0; g_next = 0;
	g_installed = g_on = true;
	return true;
}

void dropgrab_remove(void) { g_installed = g_on = false; }
void dropgrab_disable(void) { g_on = false; }
bool dropgrab_live(void) { return g_on; }
void dropgrab_stats(DropGrabStats *out) { *out = g_st; }

void dropgrab_summary(char *out, unsigned cap)
{
	if (!out || !cap) return;
	_snprintf(out, cap - 1, "babies left marked by a baby who had let go %u: set free %u, would not come off %u; babies really in a baby's hands %u; faults %u",
	          g_st.marked, g_st.cleared, g_st.failed, g_st.inHands, g_st.faults);
	out[cap - 1] = 0;
}
