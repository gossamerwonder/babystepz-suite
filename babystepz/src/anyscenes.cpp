#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <string.h>
#include "anyscenes.h"
#include "anyscenes_pins.h"
#include "bytepatch.h"

#define NCALLS  ((unsigned)(sizeof(ANY_CALLS) / sizeof(ANY_CALLS[0])))
#define NPATCH  (NCALLS + 2u)
#define MAXROOMS 512u

typedef void *(__fastcall *FnGetArea)(void *oberon, void *, const char *name);
typedef void  (__fastcall *FnInit)(void *room, void *);

static AnyScenesEnv  g_env;
static BytePatch     g_p[NPATCH];
static unsigned char g_stock[NPATCH][6];
static bool          g_on;
static unsigned      g_playpen, g_stayed, g_self, g_stand;
static struct { HMODULE m; void *room; } g_rooms[MAXROOMS];
static unsigned      g_nRooms;

static bool refuse(char *why, unsigned cap, const char *text)
{
	if (why && cap) { _snprintf(why, cap - 1, "%s", text); why[cap - 1] = 0; }
	return false;
}

HMODULE anyscenes_module_of(const void *p)
{
	HMODULE m = NULL;
	return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &m) ? m : NULL;
}

static void *room_called(void *oberon, const char *name) { return ((FnGetArea)g_env.at(VA_Any_GetArea))(oberon, NULL, name); }

static void *stand_in(void *oberon, const char *name)
{
	static char t[4096]; DWORD n = 0; char *line, *next, *a, *b; void *r = NULL;
	if (!g_env.rooms || !name) return NULL;
	HANDLE h = CreateFileA(g_env.rooms, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return NULL;
	if (!ReadFile(h, t, sizeof(t) - 1, &n, NULL)) n = 0;
	CloseHandle(h); t[n] = 0;
	for (line = t; line && *line && !r; line = next) {
		if ((next = strchr(line, '\n')) != NULL) *next++ = 0;
		line[strcspn(line, "\r")] = 0;
		if ((a = strchr(line, '\t')) == NULL) continue;
		*a++ = 0;
		if (strcmp(line, name)) continue;
		if ((b = strchr(a, '\t')) != NULL) *b++ = 0;
		if (*a) r = room_called(oberon, a);
		if (!r && b && *b) r = room_called(oberon, b);
		if (r && g_stand++ < 8) g_env.log("any playscenes: \"%.60s\" stands in for \"%.60s\"", a, name);
	}
	return r;
}
static void *room_or_stand_in(void *oberon, const char *name) { void *a = stand_in(oberon, name); return a ? a : room_called(oberon, name); }

static void *__fastcall start_in(void *oberon, void *, const char *name)
{
	void *a = room_or_stand_in(oberon, name);
	if (a) return a;
	if (g_playpen++ < 8) g_env.log("any playscenes: the game wants to start in \"%.60s\", which isn't there: it goes to the Playpen", name);
	return room_called(oberon, "Playpen");
}
static void *__fastcall go_to(void *oberon, void *, const char *name)
{
	void *a = room_or_stand_in(oberon, name);
	if (a) return a;
	if (g_stayed++ < 8) g_env.log("any playscenes: asked to go to \"%.60s\", which isn't there: staying here", name);
	return *(void **)g_env.at(VA_Any_GoingTo);
}

static void *of_module(HMODULE m)
{
	unsigned i;
	for (i = g_nRooms; m && i-- > 0; ) {
		if (g_rooms[i].m != m) continue;
		__try { if (g_env.module_of(*(void **)g_rooms[i].room) == m) return g_rooms[i].room; }
		__except (EXCEPTION_EXECUTE_HANDLER) { }
	}
	return NULL;
}
static void *__fastcall for_playscene(void *oberon, void *, const char *name)
{
	const void *from = _ReturnAddress(); void *a = room_called(oberon, name);
	if (a || (a = of_module(g_env.module_of(from))) == NULL) return a;
	if (g_self++ < 8) g_env.log("any playscenes: a playscene asks for \"%.60s\", which isn't there: it gets itself", name);
	return a;
}

static void point_import(HMODULE m)
{
	__try {
		const unsigned char *b = (const unsigned char *)m;
		const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew);
		const IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		const IMAGE_IMPORT_DESCRIPTOR *d; void **cell; DWORD old, tmp;
		if (!dir.VirtualAddress) return;
		for (d = (const IMAGE_IMPORT_DESCRIPTOR *)(b + dir.VirtualAddress); d->Name; d++)
			for (cell = (void **)(b + d->FirstThunk); *cell; cell++) {
				if (*cell != (void *)g_env.at(VA_Any_GetArea) || !VirtualProtect(cell, sizeof(*cell), PAGE_READWRITE, &old)) continue;
				*cell = (void *)&for_playscene;
				VirtualProtect(cell, sizeof(*cell), old, &tmp);
			}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { }
}
static void __fastcall room_init(void *room, void *)
{
	void **table = *(void ***)room; HMODULE m = g_env.module_of(table); unsigned i;
	if (m && m != g_env.module_of(g_env.at(VA_Any_GetArea))) {
		for (i = 0; i < g_nRooms && g_rooms[i].room != room && g_rooms[i].m != m; i++) { }
		if (i < MAXROOMS) { g_rooms[i].m = m; g_rooms[i].room = room; if (i == g_nRooms) g_nRooms++; }
		point_import(m);
		if (g_env.room) g_env.room(room);
	}
	((FnInit)table[ANY_INIT_SLOT])(room, NULL);
}

void anyscenes_forget(void *room)
{
	unsigned i;
	for (i = 0; i < g_nRooms; )
		if (g_rooms[i].room == room) { memmove(&g_rooms[i], &g_rooms[i + 1], (g_nRooms - i - 1) * sizeof(g_rooms[0])); g_nRooms--; }
		else i++;
}

static void call_bytes(unsigned char *out, const unsigned char *at, const void *to) { int d = (int)((const unsigned char *)to - (at + 5)); out[0] = 0xE8; memcpy(out + 1, &d, 4); }

bool anyscenes_install(const AnyScenesEnv &env, char *why, unsigned cap)
{
	unsigned i; char w[300];
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.at || !env.module_of || !env.log) return refuse(why, cap, "something it needs was not given");
	g_env = env; memset(g_p, 0, sizeof(g_p)); g_nRooms = 0; g_playpen = g_stayed = g_self = g_stand = 0;
	for (i = 0; i < NCALLS; i++) {
		g_p[i].at = env.at(ANY_CALLS[i].va); g_p[i].len = 5;
		call_bytes(g_stock[i], g_p[i].at, env.at(VA_Any_GetArea));
		call_bytes(g_p[i].wanted, g_p[i].at, ANY_CALLS[i].stay ? (const void *)&go_to : (const void *)&start_in);
	}
	g_p[NCALLS].at = env.at(VA_Any_RoomInit); g_p[NCALLS].len = 6;
	memcpy(g_stock[NCALLS], EXPECT_Any_RoomInit, 6);
	call_bytes(g_p[NCALLS].wanted, g_p[NCALLS].at, (const void *)&room_init); g_p[NCALLS].wanted[5] = 0x90;
	g_p[NCALLS + 1].at = env.at(VA_Any_Missing); g_p[NCALLS + 1].len = 2;
	g_p[NCALLS + 1].wanted[0] = 0xEB; g_p[NCALLS + 1].wanted[1] = EXPECT_Any_Missing[1];
	memcpy(g_stock[NCALLS + 1], EXPECT_Any_Missing, 2);
	for (i = 0; i < NPATCH; i++) {
		g_p[i].stock = g_stock[i];
		if (bytepatch_install(g_p[i], w, sizeof(w))) continue;
		if (why && cap) { _snprintf(why, cap - 1, "%08X: %s", i < NCALLS ? ANY_CALLS[i].va : i == NCALLS ? VA_Any_RoomInit : VA_Any_Missing, w); why[cap - 1] = 0; }
		while (i-- > 0) bytepatch_remove(g_p[i]);
		return false;
	}
	return g_on = true;
}

bool anyscenes_holds(char *why, unsigned cap)
{
	if (!g_on) return refuse(why, cap, "not installed");
	for (unsigned i = 0; i < NPATCH; i++) if (!bytepatch_holds(g_p[i], why, cap)) return false;
	return true;
}

void anyscenes_remove(void)
{
	for (unsigned i = NPATCH; i-- > 0; ) if (g_p[i].installed) bytepatch_remove(g_p[i]);
	g_on = false;
}

void anyscenes_counts(unsigned *p, unsigned *s, unsigned *i, unsigned *r) { *p = g_playpen; *s = g_stayed; *i = g_self; *r = g_stand; }
