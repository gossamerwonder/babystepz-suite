#include "barmenus.h"
#include "roompics.h"
#include "seasons.h"
#include <algorithm>
#include "settingscore.h"
#include <stdio.h>
#include <string.h>

static BarMenuEnv               g_e;
static std::vector<std::string> g_rooms;
static std::vector<Season>      g_seasons;
static std::vector<HBITMAP>     g_pics;
static int                      g_picLines;

void barmenu_init(const BarMenuEnv &e) { g_e = e; }

static std::string shown(const std::string &s) { std::string o; for (char c : s) { o += c; if (c == '&') o += c; } return o; }
static void add(HMENU m, UINT id, const std::string &text, bool tick = false, bool on = true) { AppendMenuA(m, MF_STRING | (tick ? MF_CHECKED : 0) | (on ? 0 : MF_GRAYED), id, text.c_str()); }
static void line(HMENU m) { const int n = GetMenuItemCount(m); if (n > 0 && !(GetMenuState(m, n - 1, MF_BYPOSITION) & MF_SEPARATOR && !GetSubMenu(m, n - 1))) AppendMenuA(m, MF_SEPARATOR, 0, NULL); }
static void sub(HMENU m, HMENU s, const std::string &text, bool on = true) { AppendMenuA(m, MF_POPUP | (on ? 0 : MF_GRAYED), (UINT_PTR)s, text.c_str()); }

static std::string value(const char *key) { char b[200] = ""; GetPrivateProfileStringA("memoryz", key, "", b, sizeof(b), g_e.iniPath); return b; }
static bool yes(const char *key) { return sc_parse_int(value(key)) != 0; }
static bool keep(const char *key, const std::string &v)
{
	if (WritePrivateProfileStringA("memoryz", key, v.c_str(), g_e.iniPath)) return true;
	g_e.log("baby bar: %s could not be saved in %s (error %lu)", key, g_e.iniPath, GetLastError());
	return false;
}

HMENU barmenu_make_settings(void)
{
	HMENU m = CreatePopupMenu();
	if (g_e.planner) add(m, BARMENU_ID_PLANNER, "Planner...", false, g_e.planner(false));
	if (g_e.options) add(m, BARMENU_ID_OPTIONS, "Options...");
	if (g_e.debugOptions) add(m, BARMENU_ID_DEBUG_OPTIONS, "Debug Options...");
	line(m);
	if (g_e.tidyToyz) add(m, BARMENU_ID_TOYZ, "Clean Up Toyz");
	if (g_e.tidyClothes) add(m, BARMENU_ID_CLOTHES, "Clean up loose clothes");
	return m;
}

static bool follows(void) { return g_e.seasonNow && g_e.planner && g_e.planner(false); }
static HMENU season_menu(void)
{
	HMENU m = CreatePopupMenu(); SYSTEMTIME t; std::string log, text = "By the calendar"; const std::string want = value("season"); const bool none = yes("no_seasons"); int now;
	seasons_read(g_e.gameDir, &g_seasons, &log);
	GetLocalTime(&t); now = seasons_by_date(g_seasons, t.wMonth, t.wDay);
	if (now >= 0) text += " (" + shown(g_seasons[(size_t)now].name) + ")";
	add(m, BARMENU_ID_CALENDAR, text, !none && seasons_find(g_seasons, want) < 0);
	line(m);
	for (size_t i = 0; i < g_seasons.size() && i < BARMENU_MAX; i++) add(m, BARMENU_ID_SEASON + (UINT)i, shown(g_seasons[i].name), !none && seasons_find(g_seasons, want) == (int)i, sc_name_ok(g_seasons[i].name));
	line(m);
	add(m, BARMENU_ID_NO_SEASONS, "No seasons", none);
	if (!follows()) { line(m); add(m, 0, "Changes the next time Babyz starts", false, false); }
	return m;
}

void barmenu_done(void) { for (HBITMAP b : g_pics) DeleteObject(b); g_pics.clear(); g_picLines = 0; }
int  barmenu_pictures_shown(void) { return g_picLines; }

static int screen_height(void)
{
	HWND w = g_e.mainWindow ? g_e.mainWindow() : NULL; MONITORINFO mi; RECT r;
	mi.cbSize = sizeof(mi);
	if (w && GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return mi.rcWork.bottom - mi.rcWork.top;
	return SystemParametersInfoA(SPI_GETWORKAREA, 0, &r, 0) ? r.bottom - r.top : 0;
}

static void pictures(HMENU m, int n)
{
	MENUITEMINFOA mi; HBITMAP spacer; int tall = 6, i, all = GetMenuItemCount(m), have = 0;
	barmenu_done();
	if (!g_e.pictures || !g_e.pictures() || n <= 0) return;
	for (i = 0; i < all; i++) tall += i < n ? BARMENU_PIC_ROW : (GetMenuState(m, i, MF_BYPOSITION) & MF_SEPARATOR) && !GetSubMenu(m, i) ? BARMENU_SEP_ROW : BARMENU_ROW;
	if (tall > screen_height()) { if (g_e.log) g_e.log("baby bar: the house menu's playscenes are plain lines: as picture lines it would be %d px tall, more than the screen", tall); return; }
	if ((spacer = roompics_dib(1, BARMENU_PIC_SPACER, NULL)) == NULL) return;
	g_pics.push_back(spacer);
	for (i = 0; i < n; i++) {
		memset(&mi, 0, sizeof(mi)); mi.cbSize = sizeof(mi); mi.fMask = MIIM_BITMAP | MIIM_DATA; mi.hbmpItem = spacer;
		if (i > 0 && g_e.roomPicture && (size_t)(i - 1) < g_rooms.size() && (mi.dwItemData = (ULONG_PTR)g_e.roomPicture(g_rooms[(size_t)i - 1].c_str())) != 0) { g_pics.push_back((HBITMAP)mi.dwItemData); have++; }
		SetMenuItemInfoA(m, (UINT)i, TRUE, &mi);
	}
	g_picLines = n;
	if (g_e.log) g_e.log("baby bar: the house menu has %d picture lines, %d of them with a picture of its own", n, have);
}

static void in_order(std::vector<std::string> *rooms)
{
	std::vector<std::string> want; std::vector<std::pair<size_t, size_t>> rank; std::vector<std::string> out; std::string text, one; FILE *f; char b[4096]; size_t n;
	if (!g_e.roomFile || !g_e.gameDir || rooms->size() < 2) return;
	if ((f = fopen((std::string(g_e.gameDir) + "\\Resource\\Planner\\menuorder.txt").c_str(), "rb")) == NULL) return;
	while ((n = fread(b, 1, sizeof(b), f)) > 0 && text.size() < (1u << 20)) text.append(b, n);
	fclose(f);
	for (char c : text) { if (c == '\r' || c == '\n') { if (!one.empty()) want.push_back(one); one.clear(); } else one += c; }
	if (!one.empty()) want.push_back(one);
	if (want.empty()) return;
	for (size_t i = 0; i < rooms->size(); i++) {
		const std::string file = g_e.roomFile((*rooms)[i].c_str()); size_t r = want.size();
		for (size_t k = 0; k < want.size() && !file.empty(); k++) if (_stricmp(want[k].c_str(), file.c_str()) == 0) { r = k; break; }
		rank.push_back(std::make_pair(r, i));
	}
	std::stable_sort(rank.begin(), rank.end());
	for (const auto &x : rank) out.push_back((*rooms)[x.second]);
	rooms->swap(out);
}

HMENU barmenu_make_house(void)
{
	HMENU m = CreatePopupMenu(), list = m, s; const std::string now = g_e.roomNow ? g_e.roomNow() : ""; const int night = g_e.nightNow ? g_e.nightNow() : -1;
	g_rooms.clear(); if (g_e.rooms) g_e.rooms(&g_rooms);
	in_order(&g_rooms);
	add(m, BARMENU_ID_PLAYPEN, "Playpen", now == "Playpen", g_e.rooms != NULL);
	if (g_rooms.size() > BARMENU_INLINE_ROOMS) { list = CreatePopupMenu(); sub(m, list, "Playscenes"); }
	for (size_t i = 0; i < g_rooms.size() && i < BARMENU_MAX; i++) add(list, BARMENU_ID_ROOM + (UINT)i, shown(g_rooms[i]), now == g_rooms[i]);
	line(m);
	add(m, BARMENU_ID_CYCLE, night < 0 ? "Day and night cycle (needs Brightz)" : "Day and night cycle", night >= 0 && !yes("no_day_night"), night >= 0);
	add(m, BARMENU_ID_SWITCH, night == 1 ? "Switch to day now" : "Switch to night now", false, night >= 0);
	sub(m, season_menu(), "Season");
	if (g_e.closetFill) { line(m); s = CreatePopupMenu(); g_e.closetFill(s); sub(m, s, g_e.closetCaption); }
	if (g_e.planner) { line(m); add(m, BARMENU_ID_PLANNER, "Planner...", false, g_e.planner(false)); }
	if (list == m) pictures(m, 1 + (int)std::min(g_rooms.size(), (size_t)BARMENU_MAX));
	return m;
}

static const char *when(void) { return follows() ? "now" : "from the next start"; }
static void season_now(void) { if (follows()) g_e.seasonNow(); }

bool barmenu_command(UINT id)
{
	switch (id) {
	case BARMENU_ID_PLANNER:    if (g_e.planner) g_e.planner(true); return true;
	case BARMENU_ID_OPTIONS:    if (g_e.options) g_e.options(); return true;
	case BARMENU_ID_DEBUG_OPTIONS: if (g_e.debugOptions) g_e.debugOptions(); return true;
	case BARMENU_ID_TOYZ:       if (g_e.tidyToyz) g_e.tidyToyz(); return true;
	case BARMENU_ID_CLOTHES:    if (g_e.tidyClothes) g_e.tidyClothes(); return true;
	case BARMENU_ID_PLAYPEN:    if (g_e.go) g_e.go("Playpen"); return true;
	case BARMENU_ID_CYCLE:      { const bool off = !yes("no_day_night"); if (keep("no_day_night", off ? "1" : "0")) g_e.log("baby bar: the day and night cycle is %s", off ? "off" : "on"); if (g_e.nightChanged) g_e.nightChanged(); return true; }
	case BARMENU_ID_SWITCH:     if (g_e.nightSwitch && g_e.nightNow && g_e.nightNow() >= 0) g_e.nightSwitch(g_e.nightNow() != 1); return true;
	case BARMENU_ID_CALENDAR:   if (keep("season", "") && keep("no_seasons", "0")) { g_e.log("baby bar: the season is the calendar's, %s", when()); season_now(); } return true;
	case BARMENU_ID_NO_SEASONS: if (keep("no_seasons", yes("no_seasons") ? "0" : "1")) { g_e.log("baby bar: seasons are %s, %s", yes("no_seasons") ? "off" : "on", when()); season_now(); } return true;
	}
	if (id >= BARMENU_ID_ROOM && id - BARMENU_ID_ROOM < g_rooms.size()) { const std::string r = g_rooms[id - BARMENU_ID_ROOM]; if (g_e.go) g_e.go(r.c_str()); return true; }
	if (id >= BARMENU_ID_SEASON && id - BARMENU_ID_SEASON < g_seasons.size()) {
		const std::string n = g_seasons[id - BARMENU_ID_SEASON].name;
		if (keep("season", n) && keep("no_seasons", "0")) { g_e.log("baby bar: the season is %s, %s", n.c_str(), when()); season_now(); }
		return true;
	}
	return g_e.closetCommand && g_e.closetCommand(id);
}

bool barmenu_same_button(const RECT &b)
{
	MSG q; POINT p;
	if (!PeekMessageA(&q, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE)) return false;
	p.x = (short)LOWORD(q.lParam); p.y = (short)HIWORD(q.lParam); ClientToScreen(q.hwnd, &p);
	return PtInRect(&b, p) && PeekMessageA(&q, q.hwnd, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE);
}

static void show(HMENU m, const RECT &b)
{
	HWND w = g_e.mainWindow(); TPMPARAMS p = { sizeof(p), b }; UINT id;
	if (w) {
		SetForegroundWindow(w);
		id = (UINT)TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL, b.left, b.bottom + 2, w, &p);
		if (!id) barmenu_same_button(b);
		PostMessageA(w, WM_NULL, 0, 0);
	} else id = 0;
	DestroyMenu(m);
	barmenu_done();
	if (id) barmenu_command(id);
}
void barmenu_settings(const RECT &b) { show(barmenu_make_settings(), b); }
void barmenu_house(const RECT &b)    { show(barmenu_make_house(), b); }
