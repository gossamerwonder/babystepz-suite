#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "dressroom.h"
#include "dressroom_pins.h"
#include "bytepatch.h"

#define NCALLS ((unsigned)(sizeof(DRESS_CALLS) / sizeof(DRESS_CALLS[0])))
#define SAY_MOST 24u

typedef void *(__fastcall *FnGetArea)(void *oberon, void *, const char *name);

enum { NOT = 0, BY_CLASS, BY_MARK };

static DressRoomEnv    g_env;
static BytePatch       g_p[NCALLS];
static unsigned char   g_stock[NCALLS][5];
static bool            g_on;
static DressRoomCounts g_n;
static struct { void *room; const void *table; int why; } g_last;
static unsigned        g_said;

static bool refuse(char *why, unsigned cap, const char *text)
{
	if (why && cap) { _snprintf(why, cap - 1, "%s", text); why[cap - 1] = 0; }
	return false;
}

static bool readable(const void *p, size_t n)
{
	MEMORY_BASIC_INFORMATION m; const char *a = (const char *)p, *end = a + n;
	if (!p) return false;
	while (a < end) {
		if (!VirtualQuery(a, &m, sizeof(m)) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
		a = (const char *)m.BaseAddress + m.RegionSize;
	}
	return true;
}

static bool class_is(const void *const *table, const char *name)
{
	const unsigned n = (unsigned)strlen(name) + 1;
	const unsigned char *col = readable(table - 1, sizeof(void *)) ? (const unsigned char *)table[-1] : NULL;
	const unsigned char *td = readable(col, DRESS_RTTI_COL_TD + 4) ? *(const unsigned char *const *)(col + DRESS_RTTI_COL_TD) : NULL;
	return readable(td, DRESS_RTTI_TD_NAME + n) && memcmp(td + DRESS_RTTI_TD_NAME, name, n) == 0;
}

static void name_of(const void *room, char *out, unsigned cap)
{
	const char *s = (const char *)room + DRESS_OFF_NAME; unsigned i = 0;
	if (readable(s, cap)) for (; i + 1 < cap && s[i]; i++) out[i] = s[i];
	out[i] = 0;
	if (!i) { out[0] = '?'; out[1] = 0; }
}

static int dressing_room(void *room)
{
	int why = NOT; char nm[64];
	if (!g_env.rooms) return NOT;
	__try {
		const void *const *table = *(const void *const *const *)room;
		if (g_last.room == room && g_last.table == (const void *)table) return g_last.why;
		if (class_is(table, DRESS_CLASS)) why = BY_CLASS;
		else if (g_env.says_so) { const HMODULE m = g_env.module_of((const void *)table); if (m && g_env.says_so(m)) why = BY_MARK; }
		g_last.room = room; g_last.table = (const void *)table; g_last.why = why;
		if (g_said < SAY_MOST) {
			g_said++; name_of(room, nm, sizeof(nm));
			g_env.log("dressing rooms: \"%s\" %s", nm,
			          why == BY_CLASS ? "is a dressing room: it is a room of the Clothes Closet's class" :
			          why == BY_MARK ? "is a dressing room: its Babystepz mark says so" :
			          "is no dressing room: it is not of the Clothes Closet's class and no mark says so; a click on a baby there does not reach her clothes");
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { why = NOT; }
	return why;
}

static void *room_called(void *oberon, const char *name) { return ((FnGetArea)g_env.at(VA_Dress_GetArea))(oberon, NULL, name); }
static void *here_of(void *oberon) { return *(void **)((char *)oberon + DRESS_OFF_HERE); }

static void *__fastcall put_on(void *oberon, void *, const char *name)
{
	void *a = room_called(oberon, name), *here = here_of(oberon);
	if (!here || a == here) { g_n.onStock++; return a; }
	if (g_env.anyRoom) {
		if (!g_n.onAnywhere++) g_env.log("dressing rooms: a garment was dropped on someone outside the Clothes Closet for the first time in this run; it is put on as it would be there");
		return here;
	}
	if (dressing_room(here)) { g_n.onRoom++; return here; }
	g_n.onNo++;
	return a;
}
static void *__fastcall take_off(void *oberon, void *, const char *name)
{
	void *a = room_called(oberon, name), *here = here_of(oberon);
	if (!here || a == here) { g_n.offStock++; return a; }
	switch (dressing_room(here)) {
	case BY_CLASS: g_n.offClass++; return here;
	case BY_MARK:  g_n.offMark++; return here;
	}
	g_n.offNo++;
	return a;
}

static void call_bytes(unsigned char *out, const unsigned char *at, const void *to) { int d = (int)((const unsigned char *)to - (at + 5)); out[0] = 0xE8; memcpy(out + 1, &d, 4); }
static bool wanted(const DressRoomEnv &e, int kind) { return kind == DRESS_PUT_ON ? e.anyRoom || e.rooms : e.rooms; }

bool dressroom_install(const DressRoomEnv &env, char *why, unsigned cap)
{
	unsigned i; char w[300];
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.at || !env.module_of || !env.log) return refuse(why, cap, "something it needs was not given");
	if (!env.anyRoom && !env.rooms) return refuse(why, cap, "neither part was asked for");
	g_env = env; memset(g_p, 0, sizeof(g_p)); memset(&g_n, 0, sizeof(g_n)); memset(&g_last, 0, sizeof(g_last)); g_said = 0;
	for (i = 0; i < NCALLS; i++) {
		if (!wanted(env, DRESS_CALLS[i].kind)) continue;
		g_p[i].at = env.at(DRESS_CALLS[i].va); g_p[i].len = 5; g_p[i].stock = g_stock[i];
		call_bytes(g_stock[i], g_p[i].at, env.at(VA_Dress_GetArea));
		call_bytes(g_p[i].wanted, g_p[i].at, DRESS_CALLS[i].kind == DRESS_PUT_ON ? (const void *)&put_on : (const void *)&take_off);
		if (bytepatch_install(g_p[i], w, sizeof(w))) continue;
		if (why && cap) { _snprintf(why, cap - 1, "%08X (%s): %s", DRESS_CALLS[i].va, DRESS_CALLS[i].what, w); why[cap - 1] = 0; }
		while (i-- > 0) if (g_p[i].installed) bytepatch_remove(g_p[i]);
		return false;
	}
	return g_on = true;
}

bool dressroom_holds(char *why, unsigned cap)
{
	if (!g_on) return refuse(why, cap, "not installed");
	for (unsigned i = 0; i < NCALLS; i++) if (g_p[i].installed && !bytepatch_holds(g_p[i], why, cap)) return false;
	return true;
}

void dressroom_remove(void)
{
	for (unsigned i = NCALLS; i-- > 0; ) if (g_p[i].installed) bytepatch_remove(g_p[i]);
	g_on = false;
}

void dressroom_counts(DressRoomCounts *out) { *out = g_n; }
void dressroom_forget(void *room) { if (g_last.room == room) memset(&g_last, 0, sizeof(g_last)); }
