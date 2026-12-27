#include "menubar.h"
#include <stdio.h>
#include <string.h>

#define TEXT_CAP 120
#define MAX_ROWS 12

static HMENU g_bar = NULL, g_baby = NULL, g_opt = NULL;
static HMENU g_send = NULL, g_get = NULL, g_rename = NULL;
static HMENU g_sliders = NULL;
static HMENU g_sort = NULL;
static char  g_tExit[TEXT_CAP], g_tGeneral[TEXT_CAP], g_tCleanup[TEXT_CAP], g_tBook[TEXT_CAP], g_tSend[TEXT_CAP], g_tGet[TEXT_CAP], g_tRename[TEXT_CAP];

HMENU menubar_baby(void)    { return g_baby; }
HMENU menubar_options(void) { return g_opt; }
void  menubar_forget(void)  { g_bar = g_baby = g_opt = g_send = g_get = g_rename = g_sliders = g_sort = NULL; }

static bool is_line(HMENU m, int i) { UINT s = GetMenuState(m, (UINT)i, MF_BYPOSITION); return s != (UINT)-1 && !GetSubMenu(m, i) && (s & MF_SEPARATOR) != 0; }
static int  pos_of_sub(HMENU m, HMENU sub) { int i, n = GetMenuItemCount(m); for (i = 0; i < n; i++) if (GetSubMenu(m, i) == sub) return i; return -1; }
static int pos_of_id(HMENU m, UINT id)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) if (!GetSubMenu(m, i) && !is_line(m, i) && GetMenuItemID(m, i) == id) return i;
	return -1;
}
static HMENU popup_with(HMENU bar, UINT id)
{
	int i, n = GetMenuItemCount(bar);
	for (i = 0; i < n; i++) { HMENU s = GetSubMenu(bar, i); if (s && pos_of_id(s, id) >= 0) return s; }
	return NULL;
}
static HMENU sub_with(HMENU m, UINT first)
{
	int i, k, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) {
		HMENU s = GetSubMenu(m, i); int c = s ? GetMenuItemCount(s) : 0;
		for (k = 0; k < c; k++) { UINT id = GetMenuItemID(s, k); if (id >= first && id < first + 1000u) return s; }
	}
	return NULL;
}
static bool has_ours(HMENU m, int depth, UINT *which)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) {
		HMENU s = GetSubMenu(m, i); UINT id = GetMenuItemID(m, i);
		if (s) { if (depth < 8 && has_ours(s, depth + 1, which)) return true; }
		else if (id >= MENUBAR_OURS_FIRST && id <= MENUBAR_OURS_LAST) { *which = id; return true; }
	}
	return false;
}
static void text_at(HMENU m, int i, char *out) { out[0] = 0; if (i >= 0) GetMenuStringA(m, (UINT)i, out, TEXT_CAP, MF_BYPOSITION); }

static int refuse(char *why, unsigned cap, const char *fmt, unsigned id)
{
	if (why && cap) { _snprintf(why, cap - 1, fmt, id); why[cap - 1] = 0; }
	return -1;
}

struct Row { UINT id; HMENU sub; const char *text; bool tick; };

static void row(Row *r, int *n, UINT id, HMENU sub, const char *text, bool tick = false)
{
	if (*n < MAX_ROWS) { r[*n].id = id; r[*n].sub = sub; r[*n].text = text; r[*n].tick = tick; (*n)++; }
}
static void line(Row *r, int *n) { if (*n > 0 && (r[*n - 1].id || r[*n - 1].sub)) row(r, n, 0, NULL, NULL); }

typedef bool (*FnOwn)(UINT id, HMENU sub);

static bool same(HMENU m, const Row *r, int n, FnOwn own)
{
	int i, have = GetMenuItemCount(m);
	if (have < n) return false;
	for (i = 0; i < n; i++) {
		if (r[i].sub) { if (GetSubMenu(m, i) != r[i].sub) return false; }
		else if (!r[i].id) { if (!is_line(m, i)) return false; }
		else {
			if (GetSubMenu(m, i) || is_line(m, i) || GetMenuItemID(m, i) != r[i].id) return false;
			if (((GetMenuState(m, (UINT)i, MF_BYPOSITION) & MF_CHECKED) != 0) != r[i].tick) return false;
		}
	}
	for (i = n; i < have; i++) if (!is_line(m, i) && own(GetMenuItemID(m, i), GetSubMenu(m, i))) return false;
	return true;
}

static void fill(HMENU m, const Row *r, int n, FnOwn own)
{
	int i;
	for (i = GetMenuItemCount(m) - 1; i >= 0; i--) {
		HMENU s = GetSubMenu(m, i);
		if (!is_line(m, i) && own(GetMenuItemID(m, i), s)) RemoveMenu(m, (UINT)i, MF_BYPOSITION);
	}
	while (GetMenuItemCount(m) > 0 && is_line(m, 0)) DeleteMenu(m, 0, MF_BYPOSITION);
	while (GetMenuItemCount(m) > 0 && is_line(m, GetMenuItemCount(m) - 1)) DeleteMenu(m, (UINT)(GetMenuItemCount(m) - 1), MF_BYPOSITION);
	if (GetMenuItemCount(m) > 0) InsertMenuA(m, 0, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
	for (i = 0; i < n; i++) {
		if (r[i].sub)      InsertMenuA(m, (UINT)i, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)r[i].sub, r[i].text);
		else if (!r[i].id) InsertMenuA(m, (UINT)i, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
		else               InsertMenuA(m, (UINT)i, MF_BYPOSITION | MF_STRING | (r[i].tick ? MF_CHECKED : 0), r[i].id, r[i].text);
	}
}

static bool ours(UINT id) { return id >= MENUBAR_OURS_FIRST && id <= MENUBAR_OURS_LAST; }
static bool own_baby(UINT id, HMENU sub) { return sub ? sub == g_send || sub == g_get || (g_rename && sub == g_rename) || (g_sliders && sub == g_sliders) : id == MENUBAR_BOOK || ours(id); }
static bool own_opt(UINT id, HMENU sub)  { return sub ? g_sort && sub == g_sort : (id == MENUBAR_CLEANUP || id == MENUBAR_GENERAL || id == MENUBAR_SAVER || ours(id)); }

static bool in_place(HMENU bar) { return bar == g_bar && g_baby && pos_of_sub(bar, g_baby) >= 0 && pos_of_sub(bar, g_opt) >= 0; }
static void take_out(HMENU bar, HMENU sub) { int p = sub ? pos_of_sub(bar, sub) : -1; if (p >= 0) RemoveMenu(bar, (UINT)p, MF_BYPOSITION); }

static int take_over(HMENU bar, char *why, unsigned cap)
{
	HMENU file, opt, babyz, voice, help, send, get, baby; UINT id = 0;
	if (!(file = popup_with(bar, MENUBAR_EXIT)))     return refuse(why, cap, "no menu of the game's bar holds Exit (command %u)", MENUBAR_EXIT);
	if (!(opt = popup_with(bar, MENUBAR_GENERAL)))   return refuse(why, cap, "no menu of the game's bar holds General Options (command %u)", MENUBAR_GENERAL);
	if (pos_of_id(opt, MENUBAR_CLEANUP) < 0)         return refuse(why, cap, "the Options menu does not hold Clean Up Toyz (command %u)", MENUBAR_CLEANUP);
	if (!(babyz = popup_with(bar, MENUBAR_BOOK)))    return refuse(why, cap, "no menu of the game's bar holds Open Baby Book (command %u)", MENUBAR_BOOK);
	if (!(send = sub_with(babyz, MENUBAR_SEND_0)))   return refuse(why, cap, "the Babyz menu has no \"Send to Grandma's house\" (commands from %u on)", MENUBAR_SEND_0);
	if (!(get = sub_with(babyz, MENUBAR_GET_0)))     return refuse(why, cap, "the Babyz menu has no \"Get from Grandma's house\" (commands from %u on)", MENUBAR_GET_0);
	if (!(voice = popup_with(bar, MENUBAR_VOICE)))   return refuse(why, cap, "no menu of the game's bar holds the voice recognition's setup (command %u)", MENUBAR_VOICE);
	if (file == opt || file == babyz || opt == babyz || voice == file || voice == opt || voice == babyz) return refuse(why, cap, "two of the game's menus are one (command %u)", MENUBAR_EXIT);
	if (pos_of_sub(bar, opt) > pos_of_sub(bar, voice)) return refuse(why, cap, "Voice Rec comes before Options (command %u)", MENUBAR_VOICE);
	if (has_ours(bar, 0, &id))                       return refuse(why, cap, "command id 0x%04X is already used by an item in the game's menu bar", id);
	help = popup_with(bar, MENUBAR_HELP_ABOUT);

	text_at(file, pos_of_id(file, MENUBAR_EXIT), g_tExit);
	text_at(opt, pos_of_id(opt, MENUBAR_GENERAL), g_tGeneral);
	text_at(opt, pos_of_id(opt, MENUBAR_CLEANUP), g_tCleanup);
	text_at(babyz, pos_of_id(babyz, MENUBAR_BOOK), g_tBook);
	text_at(babyz, pos_of_sub(babyz, send), g_tSend);
	text_at(babyz, pos_of_sub(babyz, get), g_tGet);
	g_rename = sub_with(babyz, MENUBAR_RENAME_0);
	if (g_rename) text_at(babyz, pos_of_sub(babyz, g_rename), g_tRename);

	if (!(baby = CreatePopupMenu())) return refuse(why, cap, "the Baby menu could not be made (Windows error %u)", GetLastError());
	if (!InsertMenuA(bar, 0, MF_BYPOSITION | MF_STRING, MENUBAR_EXIT, g_tExit)) { DestroyMenu(baby); return refuse(why, cap, "Exit could not be put in the bar (Windows error %u)", GetLastError()); }
	if (!InsertMenuA(bar, 1, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)baby, MENUBAR_BABY)) {
		UINT e = GetLastError();
		RemoveMenu(bar, 0, MF_BYPOSITION); DestroyMenu(baby);
		return refuse(why, cap, "the Baby menu could not be put in the bar (Windows error %u)", e);
	}
	take_out(babyz, send); take_out(babyz, get);
	take_out(bar, file); take_out(bar, babyz); take_out(bar, help);
	{ int p = pos_of_sub(bar, opt), v;
	  if (p != 2) { char t[TEXT_CAP]; text_at(bar, p, t); RemoveMenu(bar, (UINT)p, MF_BYPOSITION); InsertMenuA(bar, 2, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)opt, t); }
	  v = pos_of_sub(bar, voice);
	  if (v != 3) { char t[TEXT_CAP]; text_at(bar, v, t); RemoveMenu(bar, (UINT)v, MF_BYPOSITION); InsertMenuA(bar, 3, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)voice, t); } }
	g_bar = bar; g_baby = baby; g_opt = opt; g_send = send; g_get = get; g_sliders = NULL; g_sort = NULL;
	return 1;
}

int menubar_check(HMENU bar, const MenubarItems &it, char *why, unsigned cap)
{
	Row r[MAX_ROWS]; int n, changed = 0, p;
	if (why && cap) why[0] = 0;
	if (!bar || !IsMenu(bar)) return refuse(why, cap, "there is no menu bar (%u)", 0);
	if (!in_place(bar)) {
		if (take_over(bar, why, cap) < 0) return -1;
		changed = 1;
	}
	n = 0;
	if (it.rename && g_rename) row(r, &n, 0, g_rename, g_tRename);
	row(r, &n, 0, g_get, g_tGet);
	row(r, &n, 0, g_send, g_tSend);
	row(r, &n, MENUBAR_BOOK, NULL, g_tBook);
	if (it.sliders) row(r, &n, 0, it.sliders, it.slidersText);
	line(r, &n);
	if (it.sendAll)       row(r, &n, it.idSendAll, NULL, it.sendAll);
	if (it.globalSliders) row(r, &n, it.idGlobalSliders, NULL, it.globalSliders);
	if (it.undress)       row(r, &n, it.idUndress, NULL, it.undress);
	if (it.adopt)         row(r, &n, it.idAdopt, NULL, it.adopt);
	if (!r[n - 1].id && !r[n - 1].sub) n--;
	if (!same(g_baby, r, n, own_baby)) { fill(g_baby, r, n, own_baby); changed = 1; }
	g_sliders = it.sliders;

	p = it.debugGoals ? -1 : pos_of_id(g_opt, MENUBAR_DEBUG_GOALS);
	if (p >= 0) {
		DeleteMenu(g_opt, (UINT)p, MF_BYPOSITION); changed = 1;
		while (GetMenuItemCount(g_opt) > 0 && is_line(g_opt, GetMenuItemCount(g_opt) - 1)) DeleteMenu(g_opt, (UINT)(GetMenuItemCount(g_opt) - 1), MF_BYPOSITION);
	}
	n = 0;
	row(r, &n, MENUBAR_CLEANUP, NULL, g_tCleanup);
	if (it.tidy)  row(r, &n, it.idTidy, NULL, it.tidy);
	if (it.sort)  row(r, &n, 0, it.sort, it.sortText);
	if (it.speed) row(r, &n, it.idSpeed, NULL, it.speed);
	if (it.petza) row(r, &n, it.idPetza, NULL, it.petza, it.petzaTick);
	line(r, &n);
	row(r, &n, MENUBAR_GENERAL, NULL, g_tGeneral);
	if (it.planner)  row(r, &n, it.idPlanner, NULL, it.planner);
	if (it.settings) row(r, &n, it.idSettings, NULL, it.settings);
	if (it.debugOptions) row(r, &n, it.idDebugOptions, NULL, it.debugOptions);
	if (!same(g_opt, r, n, own_opt)) { fill(g_opt, r, n, own_opt); changed = 1; }
	g_sort = it.sort;
	return changed;
}
