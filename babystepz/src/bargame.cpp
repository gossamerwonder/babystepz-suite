#include "bargame.h"
#include "babybar_pins.h"
#include "memoryz_addrs.h"
#include <algorithm>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static BarGameEnv g_e;
static bool  g_away;
static void *g_put;

static bool no(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}
static bool may(unsigned part) { return g_e.at && (g_e.parts & part); }
template <class T> static T *at(unsigned va) { return (T *)g_e.at(va); }

typedef void  (__fastcall *FnVoid)(void *self, void *);
typedef void *(__fastcall *FnArea)(void *self, void *, const char *name);
typedef void  (__fastcall *FnButton)(void *self, void *, const bool &on);
typedef void *(__fastcall *FnToHost)(void *self, void *, void *sprite, void *host, int where);
typedef void  (__fastcall *FnGoTo)(void *menu, void *, int id);
typedef void  (__fastcall *FnFind)(void *self, void *, const char *folder, const char *what, int deep);
typedef void  (__fastcall *FnFound)(void *self, void *, int nr, char *out);

void bargame_init(const BarGameEnv &e) { g_e = e; g_away = false; g_put = NULL; }

static void *area(const char *name) { return at<void>(VA_Bar_GetArea) ? ((FnArea)at<void>(VA_Bar_GetArea))(at<void>(VA_Bar_Oberon), 0, name) : NULL; }
static void *game_bar(void) { return *at<void *>(VA_Bar_Cell); }

#define STOCK_BYTE 0x55
#define RET_BYTE   0xC3

static bool write_byte(unsigned char b)
{
	unsigned char *p = at<unsigned char>(VA_Bar_Move); DWORD old;
	if (!VirtualProtect(p, 1, PAGE_EXECUTE_READWRITE, &old)) return false;
	*p = b;
	VirtualProtect(p, 1, old, &old);
	FlushInstructionCache(GetCurrentProcess(), p, 1);
	return *p == b;
}

static bool put_away(void)
{
	__try {
		void *bar = game_bar(), *limbo;
		if (!bar || bar == g_put) return true;
		if ((limbo = area("Limbo")) == NULL) return true;
		if (*at<void *>(VA_Bar_NavCell)) ((FnVoid)at<void>(VA_Bar_HideNav))(bar, 0);
		((FnToHost)at<void>(VA_Bar_MoveToHost))(at<void>(VA_Bar_Oberon), 0, bar, limbo, -1);
		g_put = bar;
		g_e.log("baby bar: the game's own bar is put away (the sprite is in the area Limbo)");
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool bring_back(void)
{
	__try {
		if (g_put && g_put == game_bar()) ((FnVoid)at<void>(VA_Bar_Move))(at<void>(VA_Bar_Oberon), 0);
		g_put = NULL;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_put = NULL; return false; }
}

bool bargame_hide(bool away, char *why, unsigned cap)
{
	unsigned char have;
	if (!may(BARGAME_BAR)) return no(why, cap, "the game's code for its bar was not as expected");
	if (away == g_away) return true;
	have = *at<unsigned char>(VA_Bar_Move);
	if (have != (away ? STOCK_BYTE : RET_BYTE)) return no(why, cap, "the first byte of MoveBBar_X1 is %02X: something else changed it", have);
	if (!write_byte(away ? RET_BYTE : STOCK_BYTE)) return no(why, cap, "MoveBBar_X1 could not be written");
	g_away = away;
	if (away ? put_away() : bring_back()) return true;
	if (away) { write_byte(STOCK_BYTE); g_away = false; }
	return no(why, cap, "the game's bar could not be moved");
}

void bargame_tick(void)
{
	char why[160];
	if (g_away && !put_away()) { g_e.log("baby bar: exception while the game's own bar was put away; it is left alone"); bargame_hide(false, why, sizeof(why)); }
}

bool bargame_holds(char *why, unsigned cap)
{
	if (!may(BARGAME_BAR)) return true;
	if (*at<unsigned char>(VA_Bar_Move) != (g_away ? RET_BYTE : STOCK_BYTE)) return no(why, cap, "MoveBBar_X1 starts with %02X, not %02X", *at<unsigned char>(VA_Bar_Move), g_away ? RET_BYTE : STOCK_BYTE);
	if (memcmp(at<unsigned char>(VA_Bar_Move) + 1, EXPECT_BarPin_Move + 1, sizeof(EXPECT_BarPin_Move) - 1) != 0) return no(why, cap, "the rest of MoveBBar_X1 is not stock");
	return true;
}

static bool press(unsigned va)
{
	__try { const bool on = true; void *bar = game_bar(); if (!bar) return false; ((FnButton)at<void>(va))(bar, 0, on); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool bargame_photo(char *why, unsigned cap)
{
	HWND w = g_e.mainWindow ? g_e.mainWindow() : NULL;
	if (!may(BARGAME_PHOTO)) return no(why, cap, "the game's camera was not as expected");
	if (w && IsWindowVisible(w) && GetForegroundWindow() != w) SetForegroundWindow(w);
	return press(VA_Bar_Pic) || no(why, cap, "the game's camera did not answer");
}

static BarMic mic_now(void)
{
	__try {
		const unsigned char *v = *at<unsigned char *>(VA_Bar_VoiceCell);
		return !v || v[OFF_Bar_VoiceFailed] ? BARMIC_NONE : v[OFF_Bar_VoiceMicOn] ? BARMIC_ON : BARMIC_OFF;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return BARMIC_NONE; }
}
BarMic bargame_mic(void) { return may(BARGAME_MIC) ? mic_now() : BARMIC_NONE; }

bool bargame_mic_press(char *why, unsigned cap)
{
	if (bargame_mic() == BARMIC_NONE) return no(why, cap, "ViaVoice isn't installed");
	return press(VA_Bar_Mic) || no(why, cap, "the game's microphone did not answer");
}

static bool room_at(int i, char *out, unsigned cap)
{
	out[0] = 0;
	__try {
		const char *d = *at<const char *>(VA_Bar_RoomData), *n, *f; size_t len;
		if (!d || i >= *at<int>(VA_Bar_RoomCount)) return false;
		n = d + (unsigned)i * BAR_ROOM_STRIDE + OFF_Bar_RoomName; f = d + (unsigned)i * BAR_ROOM_STRIDE + OFF_Bar_RoomPath;
		if (strnlen(n, cap) >= cap || area(n) == NULL) return true;
		len = strnlen(f, MAX_PATH);
		if (len < 5 || len == MAX_PATH || _stricmp(f + len - 4, ".env") != 0) return true;
		if (g_e.leaves && g_e.leaves(f)) return true;
		strcpy(out, n);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return false; }
}

void bargame_rooms(std::vector<std::string> *names)
{
	char n[0x100];
	names->clear();
	if (!may(BARGAME_ROOMS)) return;
	for (int i = 0; room_at(i, n, sizeof(n)); i++) if (n[0] && _stricmp(n, BARGAME_PLAYPEN) != 0) names->push_back(n);
}

static void path_of(const char *name, char *out, unsigned cap)
{
	out[0] = 0;
	__try {
		const char *d = *at<const char *>(VA_Bar_RoomData), *r; size_t len; const int n = d ? *at<int>(VA_Bar_RoomCount) : 0;
		for (int i = 0; i < n; i++) {
			r = d + (unsigned)i * BAR_ROOM_STRIDE;
			if (strnlen(r + OFF_Bar_RoomName, 0x100) == 0x100 || _stricmp(r + OFF_Bar_RoomName, name) != 0) continue;
			len = strnlen(r + OFF_Bar_RoomPath, MAX_PATH);
			if (len < cap && len < MAX_PATH) { memcpy(out, r + OFF_Bar_RoomPath, len); out[len] = 0; }
			return;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}
std::string bargame_room_file(const char *name)
{
	char p[MAX_PATH + 1]; const char *b;
	if (!name || !*name || !may(BARGAME_ROOMS)) return "";
	path_of(name, p, sizeof(p));
	b = strrchr(p, '\\'); if (!b) b = strrchr(p, '/');
	return b ? b + 1 : p;
}

static void now_name(char *out, unsigned cap)
{
	out[0] = 0;
	__try {
		const char *a = *(const char **)(at<char>(VA_Bar_Oberon) + OFF_Oberon_Here);
		if (a && strnlen(a + OFF_Bar_AreaName, cap) < cap) strcpy(out, a + OFF_Bar_AreaName);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}
std::string bargame_room_now(void) { char n[0x100] = ""; if (may(BARGAME_ROOMS)) now_name(n, sizeof(n)); return n; }
void *bargame_area(const char *name)
{
	if (!name || !*name || !may(BARGAME_ROOMS)) return NULL;
	__try { return area(name); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return NULL; }
}

static int go(const char *name)
{
	int r = 0; HMENU m = NULL;
	__try {
		struct { char lead[OFF_Bar_GoToMenu]; HMENU menu; char tail[16]; } fake;
		if (area(name) && (m = CreatePopupMenu()) != NULL && AppendMenuA(m, MF_STRING, 1, name)) {
			memset(&fake, 0, sizeof(fake)); fake.menu = m;
			((FnGoTo)at<void>(VA_Bar_GoTo))(&fake, 0, 1);
			r = 1;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
	if (m) DestroyMenu(m);
	return r;
}

bool bargame_go(const char *name, char *why, unsigned cap)
{
	int r;
	if (!may(BARGAME_ROOMS)) return no(why, cap, "the game's rooms were not as expected");
	r = go(name);
	if (r > 0) { g_e.log("baby bar: to %s", name); return true; }
	return no(why, cap, r == 0 ? "there is no room called %s" : "the game could not go to %s", name);
}

static std::string grandmas(void) { return std::string(g_e.gameDir ? g_e.gameDir : "") + "\\Grandma's House\\"; }

static bool without_kind(std::string *n)
{
	if (n->size() < 6 || _stricmp(n->c_str() + n->size() - 5, ".baby") != 0) return false;
	n->resize(n->size() - 5);
	return true;
}

void bargame_at_grandmas(std::vector<std::string> *names)
{
	WIN32_FIND_DATAA d; HANDLE h = FindFirstFileA((grandmas() + "*.baby").c_str(), &d);
	names->clear();
	if (h == INVALID_HANDLE_VALUE) return;
	do { std::string n = d.cFileName; if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && without_kind(&n)) names->push_back(n); } while (FindNextFileA(h, &d));
	FindClose(h);
	std::sort(names->begin(), names->end(), [](const std::string &a, const std::string &b) { return lstrcmpiA(a.c_str(), b.c_str()) < 0; });
}

static int number_of(const char *folder, const char *file)
{
	int nr = -1;
	__try {
		__declspec(align(8)) char f[BAR_FIND_SIZE + 0x40]; char got[0x400]; int i, n;
		memset(f, 0, sizeof(f));
		((FnVoid)at<void>(VA_Bar_FindCtor))(f, 0);
		((FnFind)at<void>(VA_Bar_Find))(f, 0, folder, "*.baby", 0);
		n = *(const int *)(f + OFF_Bar_FindCount);
		for (i = 0; i < n && nr < 0; i++) {
			got[0] = 0;
			((FnFound)at<void>(VA_Bar_FindGet))(f, 0, i, got);
			if (_stricmp(got, file) == 0) nr = i;
		}
		((FnVoid)at<void>(VA_Bar_FindDtor))(f, 0);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { nr = -2; }
	return nr;
}
static bool bring(int nr)
{
	__try { ((void (__cdecl *)(int))at<void>(VA_Bar_BringHome))(nr); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool bargame_bring_home(const char *name, char *why, unsigned cap)
{
	const std::string file = std::string(name) + ".baby"; int nr;
	if (!may(BARGAME_HOME)) return no(why, cap, "the game's way from Grandma's House was not as expected");
	nr = number_of(grandmas().c_str(), file.c_str());
	if (nr == -1) return no(why, cap, "%s isn't at Grandma's House any more", name);
	if (nr < 0 || !bring(nr)) return no(why, cap, "the game could not bring %s home", name);
	if (GetFileAttributesA((grandmas() + file).c_str()) != INVALID_FILE_ATTRIBUTES) { if (why && cap) why[0] = 0; g_e.log("baby bar: the game did not bring %s home (it said why)", name); return false; }
	g_e.log("baby bar: %s comes home from Grandma's House (number %d)", name, nr);
	return true;
}
