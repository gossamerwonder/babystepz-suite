#include "babystepzmenu.h"
#include "menubar.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static BsMenuOpts   g_o;
static BsMenuState  g_state = BSMENU_OFF;
static char         g_why[300];
static UINT_PTR     g_timer = 0;
static HWND         g_owner = NULL;
static HMENU        g_bar = NULL, g_sub = NULL;
static HMENU        g_more = NULL;
static HMENU        g_part = NULL;
static WNDPROC      g_prev = NULL;
static bool         g_subclassed = false;
static bool         g_hear = false;
static DWORD        g_waitStart = 0;
static bool         g_waitLogged = false;
static bool         g_new = false;

static void lg(const char *fmt, ...)
{
	char buf[700]; va_list ap; int n;
	if (!g_o.log) return;
	va_start(ap, fmt); n = _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(buf) - 1;
	buf[n] = 0;
	g_o.log("%s", buf);
}

static void refuse(const char *why)
{
	if (g_timer) { KillTimer(NULL, g_timer); g_timer = 0; }
	_snprintf(g_why, sizeof(g_why) - 1, "%s", why); g_why[sizeof(g_why) - 1] = 0;
	g_state = BSMENU_REFUSED;
	lg("babystepz menu: REFUSED, not added: %s", g_why);
}

BsMenuState bsmenu_state(void) { return g_state; }
bool bsmenu_new_menus(void)    { return g_new && g_state == BSMENU_OPEN; }
const char *bsmenu_why(void)   { return g_state == BSMENU_REFUSED ? g_why : ""; }

static void real_warn(const char *text)
{
	MessageBoxA(g_owner && IsWindow(g_owner) ? g_owner : NULL, text, "Babystepz", MB_OK | MB_ICONINFORMATION);
}

static void warn(const char *text)
{
	if (g_o.warn) g_o.warn(text); else real_warn(text);
}

static void open_dialog(int (*open)(HWND, char *, unsigned), const char *what)
{
	char why[300], msg[500]; int r;
	if (!open) { lg("babystepz menu: %s chosen, but this build has no settings dialog", what); warn("This Babystepz has no settings dialog."); return; }
	why[0] = 0;
	r = open(g_owner, why, sizeof(why));
	if (r > 0) lg("babystepz menu: %s chosen; the settings dialog was open and is closed now", what);
	else if (r == 0) lg("babystepz menu: %s chosen; the settings dialog is already open, brought to the front", what);
	else if (r < 0) {
		lg("babystepz menu: %s chosen; the settings dialog would not open: %s", what, why);
		_snprintf(msg, sizeof(msg) - 1, "The Babystepz Settings dialog would not open:\n\n%s", why); msg[sizeof(msg) - 1] = 0;
		warn(msg);
	}
}
static void open_settings(void) { open_dialog(g_o.openSettings, "Settings..."); }

static bool shift_down(void) { return g_o.shiftDown ? g_o.shiftDown() : GetKeyState(VK_SHIFT) < 0; }

static int fault_is_ours(EXCEPTION_POINTERS *ep)
{
	HMODULE me = NULL, at = NULL;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&fault_is_ours, &me);
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)ep->ExceptionRecord->ExceptionAddress, &at);
	return me && at == me ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

static bool in_bar(HMENU bar, HMENU sub)
{
	int i, n = GetMenuItemCount(bar);
	for (i = 0; i < n; i++) if (GetSubMenu(bar, i) == sub) return true;
	return false;
}
static void more_join_into(HWND w)
{
	const char *cap = g_o.moreCaption ? g_o.moreCaption() : NULL; HMENU m;
	if (!cap) { g_o.moreJoin(g_sub); return; }
	if (g_new && g_o.petzaMenu && g_o.petzaMenu(-1) == 0) {
		int i, n = g_more && IsMenu(g_more) ? GetMenuItemCount(g_bar) : 0;
		for (i = 0; i < n; i++) if (GetSubMenu(g_bar, i) == g_more) { RemoveMenu(g_bar, (UINT)i, MF_BYPOSITION); DrawMenuBar(w); lg("babystepz menu: \"%s\" is taken out of the menu bar", cap); break; }
		return;
	}
	if (g_new && g_more && IsMenu(g_more) && !in_bar(g_bar, g_more)) {
		if (!AppendMenuA(g_bar, MF_POPUP | MF_STRING, (UINT_PTR)g_more, cap)) return;
		g_o.moreJoin(g_more); DrawMenuBar(w);
		lg("babystepz menu: \"%s\" is back in the menu bar", cap);
		return;
	}
	if (g_more && IsMenu(g_more) && in_bar(g_bar, g_more)) { g_o.moreJoin(g_more); return; }
	g_more = NULL;
	m = CreatePopupMenu();
	if (!m) return;
	g_o.moreJoin(m);
	if (GetMenuItemCount(m) <= 0 || !AppendMenuA(g_bar, MF_POPUP | MF_STRING, (UINT_PTR)m, cap)) { DestroyMenu(m); return; }
	g_more = m;
	DrawMenuBar(w);
	lg("babystepz menu: \"%s\" added to the menu bar (it now has %d items)", cap, GetMenuItemCount(g_bar));
}
static void more_join(HWND w)
{
	if (!g_o.moreJoin || !g_sub || !g_bar) return;
	__try { more_join_into(w); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("babystepz menu: exception 0x%08X while another part added its items; they are not asked for again", GetExceptionCode()); g_o.moreJoin = NULL; }
}
static bool ids_free(HMENU m, UINT lo, UINT hi, int depth)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) {
		HMENU s = GetSubMenu(m, i); UINT id = GetMenuItemID(m, i);
		if (s ? depth < 8 && !ids_free(s, lo, hi, depth + 1) : id >= lo && id <= hi) return false;
	}
	return true;
}
static HMENU part_make(HMENU bar)
{
	HMENU m;
	if (!g_o.subCaption || !g_o.subFill) return NULL;
	if (!ids_free(bar, g_o.subFirst, g_o.subLast, 0)) { lg("babystepz menu: \"%s\" is left out: an id of its own (0x%04X to 0x%04X) is already used in the game's menu bar", g_o.subCaption, g_o.subFirst, g_o.subLast); g_o.subCaption = NULL; return NULL; }
	m = CreatePopupMenu();
	if (m) AppendMenuA(m, MF_STRING | MF_GRAYED, 0, "...");
	return m;
}
static void part_join(void)
{
	HMENU m;
	if (g_new) return;
	if (!g_o.subCaption || !g_o.subFill || !g_sub || !g_bar || (g_part && IsMenu(g_part) && in_bar(g_sub, g_part))) return;
	g_part = NULL;
	m = part_make(g_bar);
	if (!m) return;
	if (!AppendMenuA(g_sub, MF_POPUP | MF_STRING, (UINT_PTR)m, g_o.subCaption)) { DestroyMenu(m); return; }
	g_part = m;
	lg("babystepz menu: \"%s\" added to it", g_o.subCaption);
}
HMENU bsmenu_submenu(void) { return g_part; }
static void part_popup(void)
{
	__try { g_o.subFill(g_part); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("babystepz menu: exception 0x%08X filling \"%s\"", GetExceptionCode(), g_o.subCaption); }
}
static bool part_command(UINT id)
{
	__try { return g_o.subCommand(id); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("babystepz menu: exception 0x%08X in the command 0x%04X", GetExceptionCode(), id); return true; }
}
static void more_popup(HMENU m)
{
	__try { g_o.morePopup(m); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("babystepz menu: exception 0x%08X while another part refreshed its items; it is not asked again", GetExceptionCode()); g_o.morePopup = NULL; }
}
static bool more_command(UINT id)
{
	__try { return g_o.moreCommand(id); }
	__except (fault_is_ours(GetExceptionInformation())) {
	 lg("babystepz menu: exception 0x%08X in another part's command 0x%04X", GetExceptionCode(), id); return true; }
}

static void say_speed(void)
{
	if (g_o.speed && g_o.speed(true)) lg("babystepz menu: \"%s\" chosen", BSMENU_ITEM_SPEED);
	else lg("babystepz menu: \"%s\" chosen, but there is no window for it now", BSMENU_ITEM_SPEED);
}
static void say_planner(void)
{
	if (g_o.planner && g_o.planner(true)) lg("babystepz menu: \"%s\" chosen", BSMENU_ITEM_PLANNER);
	else lg("babystepz menu: \"%s\" chosen, but no toy here has the Planner now", BSMENU_ITEM_PLANNER);
}
static void turn_petza(void)
{
	int now = g_o.petzaMenu ? g_o.petzaMenu(-1) : -1;
	if (now < 0) return;
	now = g_o.petzaMenu(now ? 0 : 1);
	lg("babystepz menu: the PetzA menu is %s", now == 1 ? "shown" : "hidden");
	bsmenu_try();
}
static bool open_book(void)
{
	__try { return g_o.openBook(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("babystepz menu: exception 0x%08X opening the new Baby Book; the game's own opens", GetExceptionCode()); return false; }
}
static bool arrange(HWND w, HMENU bar)
{
	MenubarItems it; char why[300]; int r; bool first = g_bar != bar || !g_sub;
	memset(&it, 0, sizeof(it));
	if (g_o.sliders && menubar_baby() && (it.sliders = g_o.sliders(menubar_baby())) != NULL) { it.slidersText = g_o.slidersText; it.globalSliders = g_o.globalText; it.idGlobalSliders = g_o.globalId; }
	if (g_o.onSendAll) it.sendAll = BSMENU_ITEM_SENDALL;
	if (g_o.onUndress) it.undress = BSMENU_ITEM_UNDRESS;
	if (g_o.onAdopt)   it.adopt = BSMENU_ITEM_ADOPT;
	if (g_o.onTidy)    it.tidy = BSMENU_ITEM_TIDY;
	if (g_o.speed && g_o.speed(false)) it.speed = BSMENU_ITEM_SPEED;
	if (g_o.planner && g_o.planner(false)) it.planner = BSMENU_ITEM_PLANNER;
	if (g_o.petzaMenu) { int v = g_o.petzaMenu(-1); if (v >= 0) { it.petza = BSMENU_ITEM_PETZA; it.petzaTick = v == 1; } }
	if (!g_part || !IsMenu(g_part)) g_part = part_make(bar);
	if (g_part) { it.sort = g_part; it.sortText = g_o.subCaption; }
	if (!g_o.openGeneral || !g_o.generalId) it.settings = BSMENU_ITEM_SETTINGS_LONG;
	it.rename = g_o.rename; it.debugGoals = g_o.debugGoals;
	if (g_o.openDebug) it.debugOptions = BSMENU_ITEM_DEBUG_OPTIONS;
	it.idSendAll = BSMENU_ID_SENDALL; it.idUndress = BSMENU_ID_UNDRESS; it.idAdopt = BSMENU_ID_ADOPT; it.idTidy = BSMENU_ID_TIDY;
	it.idSpeed = BSMENU_ID_SPEED; it.idPetza = BSMENU_ID_PETZA; it.idPlanner = BSMENU_ID_PLANNER; it.idSettings = BSMENU_ID_SETTINGS; it.idDebugOptions = BSMENU_ID_DEBUG_OPTIONS;
	r = menubar_check(bar, it, why, sizeof(why));
	if (r < 0 && g_part) { DestroyMenu(g_part); g_part = NULL; }
	if (r < 0) { lg("babystepz menu: the new menus: REFUSED, the game's menus stay as they are and the \"%s\" menu is added: %s", BSMENU_CAPTION, why); return false; }
	g_bar = bar; g_sub = menubar_options();
	if (r > 0) {
		DrawMenuBar(w);
		lg("babystepz menu: %s (the bar has %d items, Baby %d, Options %d)", first ? "the menu bar is Exit, Baby, Options, Voice Rec now" : "the menus were brought up to date",
		   GetMenuItemCount(bar), GetMenuItemCount(menubar_baby()), GetMenuItemCount(g_sub));
	}
	return true;
}

static LRESULT CALLBACK owner_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (g_hear && g_new && m == WM_COMMAND && l == 0 && LOWORD(w) == MENUBAR_BOOK && g_o.openBook && open_book()) {
		lg("babystepz menu: the new Baby Book was opened");
		return 0;
	}
	if (g_hear && m == WM_COMMAND && HIWORD(w) == 0 && l == 0) {
		UINT id = LOWORD(w);
		if (id == BSMENU_ID_SETTINGS) {
			__try { open_settings(); }
			__except (fault_is_ours(GetExceptionInformation())) { lg("babystepz menu: exception 0x%08X in the Settings... command", GetExceptionCode()); }
			return 0;
		}
		if (g_o.openDebug && id == BSMENU_ID_DEBUG_OPTIONS) {
			__try { open_dialog(g_o.openDebug, BSMENU_ITEM_DEBUG_OPTIONS); }
			__except (fault_is_ours(GetExceptionInformation())) { lg("babystepz menu: exception 0x%08X in the Debug Options... command", GetExceptionCode()); }
			return 0;
		}
		if (g_o.openGeneral && g_o.generalId && id == g_o.generalId) {
			if (shift_down()) lg("babystepz menu: Options > General Options chosen with Shift held: the game's own dialog");
			else {
				__try { open_dialog(g_o.openGeneral, "Options > General Options"); }
				__except (fault_is_ours(GetExceptionInformation())) { lg("babystepz menu: exception 0x%08X in Options > General Options", GetExceptionCode()); }
				return 0;
			}
		}
		if (id >= BSMENU_ID_ADOPT && id <= BSMENU_ID_TIDY) {
			void (*fn)(void) = id == BSMENU_ID_ADOPT ? g_o.onAdopt : id == BSMENU_ID_SENDALL ? g_o.onSendAll : id == BSMENU_ID_UNDRESS ? g_o.onUndress : g_o.onTidy;
			if (fn) {
				__try { fn(); }
				__except (EXCEPTION_EXECUTE_HANDLER) { lg("babystepz menu: exception 0x%08X in the command 0x%04X", GetExceptionCode(), id); }
				return 0;
			}
		}
		if (g_part && g_o.subCommand && id >= g_o.subFirst && id <= g_o.subLast && part_command(id)) return 0;
		if (g_new && (id == BSMENU_ID_SPEED || id == BSMENU_ID_PETZA || id == BSMENU_ID_PLANNER)) {
			__try { if (id == BSMENU_ID_SPEED) say_speed(); else if (id == BSMENU_ID_PLANNER) say_planner(); else turn_petza(); }
			__except (fault_is_ours(GetExceptionInformation())) { lg("babystepz menu: exception 0x%08X in the command 0x%04X", GetExceptionCode(), id); }
			return 0;
		}
		if (g_o.moreCommand && more_command(id)) return 0;
	}
	if (g_hear && m == WM_INITMENUPOPUP && g_part && (HMENU)w == g_part) part_popup();
	if (g_hear && m == WM_INITMENUPOPUP && HIWORD(l) == 0 && g_o.morePopup) more_popup((HMENU)w);
	if (m == WM_NCDESTROY) {
		LRESULT r = CallWindowProcA(g_prev, h, m, w, l);
		g_subclassed = false; g_owner = NULL; g_bar = NULL; g_sub = NULL; g_more = NULL; g_part = NULL; menubar_forget();
		if (g_state == BSMENU_OPEN) g_state = BSMENU_WAITING;
		return r;
	}
	return CallWindowProcA(g_prev, h, m, w, l);
}

static bool id_in_tree(HMENU m, UINT id, int depth)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) {
		HMENU s;
		if (GetMenuItemID(m, i) == id) return true;
		s = GetSubMenu(m, i);
		if (s && depth < 8 && id_in_tree(s, id, depth + 1)) return true;
	}
	return false;
}

static HMENU find_top(HMENU bar)
{
	int i, n = GetMenuItemCount(bar);
	for (i = 0; i < n; i++) {
		char txt[80], t2[80]; int a = 0, b = 0; HMENU s = GetSubMenu(bar, i);
		if (!s) continue;
		if (GetMenuStringA(bar, i, txt, sizeof(txt) - 1, MF_BYPOSITION) <= 0) continue;
		for (; txt[a]; a++) if (txt[a] != '&') t2[b++] = txt[a];
		t2[b] = 0;
		if (_stricmp(t2, BSMENU_CAPTION) == 0) return s;
	}
	return NULL;
}

struct Cmd { UINT id; const char *text; void (*fn)(void); };
#define MAX_CMDS 6

static int wanted_cmds(Cmd *out)
{
	int n = 0;
	out[n].id = BSMENU_ID_SETTINGS; out[n].text = BSMENU_ITEM_SETTINGS; out[n].fn = NULL; n++;
	if (g_o.openDebug) { out[n].id = BSMENU_ID_DEBUG_OPTIONS; out[n].text = BSMENU_ITEM_DEBUG_OPTIONS; out[n].fn = NULL; n++; }
	if (g_o.onAdopt)   { out[n].id = BSMENU_ID_ADOPT;   out[n].text = BSMENU_ITEM_ADOPT;   out[n].fn = g_o.onAdopt;   n++; }
	if (g_o.onSendAll) { out[n].id = BSMENU_ID_SENDALL; out[n].text = BSMENU_ITEM_SENDALL; out[n].fn = g_o.onSendAll; n++; }
	if (g_o.onTidy)    { out[n].id = BSMENU_ID_TIDY;    out[n].text = BSMENU_ITEM_TIDY;    out[n].fn = g_o.onTidy;    n++; }
	if (g_o.onUndress) { out[n].id = BSMENU_ID_UNDRESS; out[n].text = BSMENU_ITEM_UNDRESS; out[n].fn = g_o.onUndress; n++; }
	return n;
}

static bool all_in(HMENU sub)
{
	Cmd c[MAX_CMDS]; int i, n = wanted_cmds(c);
	for (i = 0; i < n; i++) if (GetMenuState(sub, c[i].id, MF_BYCOMMAND) == (UINT)-1) return false;
	return true;
}

static bool has_separator(HMENU m)
{
	int i, n = GetMenuItemCount(m);
	for (i = 0; i < n; i++) if (GetMenuState(m, (UINT)i, MF_BYPOSITION) & MF_SEPARATOR) return true;
	return false;
}

static bool add_to_bar(HWND w, HMENU bar)
{
	HMENU sub = find_top(bar); bool made = false; Cmd c[MAX_CMDS]; int i, n = wanted_cmds(c), added = 0;
	if (sub && all_in(sub)) { g_sub = sub; g_bar = bar; return true; }
	for (i = 0; i < n; i++) {
		if ((!sub || GetMenuState(sub, c[i].id, MF_BYCOMMAND) == (UINT)-1) && id_in_tree(bar, c[i].id, 0)) {
			char b[100]; _snprintf(b, sizeof(b) - 1, "command id 0x%04X is already used by an item in the game's menu bar", c[i].id); b[sizeof(b) - 1] = 0;
			refuse(b); return false;
		}
	}
	if (!sub) {
		sub = CreatePopupMenu(); made = true;
		if (!sub) { refuse("CreatePopupMenu failed"); return false; }
	}
	for (i = 0; i < n; i++) {
		if (GetMenuState(sub, c[i].id, MF_BYCOMMAND) != (UINT)-1) continue;
		if (c[i].fn && !has_separator(sub)) AppendMenuA(sub, MF_SEPARATOR, 0, NULL);
		if (!AppendMenuA(sub, MF_STRING, c[i].id, c[i].text)) {
			char b[80]; _snprintf(b, sizeof(b) - 1, "AppendMenu (the command) failed (%lu)", GetLastError()); b[sizeof(b) - 1] = 0;
			if (made) DestroyMenu(sub);
			refuse(b); return false;
		}
		added++;
	}
	if (made && !AppendMenuA(bar, MF_POPUP | MF_STRING, (UINT_PTR)sub, BSMENU_CAPTION)) {
		char b[80]; _snprintf(b, sizeof(b) - 1, "AppendMenu (the bar) failed (%lu)", GetLastError()); b[sizeof(b) - 1] = 0;
		DestroyMenu(sub);
		refuse(b); return false;
	}
	DrawMenuBar(w);
	g_sub = sub; g_bar = bar;
	lg("babystepz menu: %s \"%s\" in the menu bar (the bar now has %d items), %d command(s) added: \"%s\"%s",
	   made ? "added" : "joined the existing", BSMENU_CAPTION, GetMenuItemCount(bar), added, BSMENU_ITEM_SETTINGS, c[n - 1].fn ? " and the home part's commands" : "");
	return true;
}

static bool still_there(HWND w)
{
	HMENU bar = GetMenu(w);
	if (!bar || bar != g_bar) return false;
	return g_sub && IsMenu(g_sub) && all_in(g_sub) && find_top(bar) == g_sub;
}

static void CALLBACK poll(HWND, UINT, UINT_PTR, DWORD);

BsMenuState bsmenu_try(void)
{
	HWND w; HMENU bar;
	if (g_state == BSMENU_OFF || g_state == BSMENU_REFUSED) return g_state;
	w = g_o.findMain ? g_o.findMain() : NULL;
	if (!w || !IsWindow(w)) {
		if (!g_waitStart) g_waitStart = GetTickCount();
		if (!g_waitLogged && GetTickCount() - g_waitStart > 30000) { g_waitLogged = true; lg("babystepz menu: still waiting after 30 s: the game window does not exist yet"); }
		return g_state;
	}
	if (GetWindowThreadProcessId(w, NULL) != GetCurrentThreadId()) { refuse("the game window belongs to another thread than the one that loaded the toy, so its messages would not be ours to hear"); return g_state; }
	bar = GetMenu(w);
	if (!bar) return g_state;
	if (g_new && !arrange(w, bar)) { g_new = false; g_bar = NULL; g_sub = NULL; }
	if (g_new && g_state == BSMENU_OPEN && g_owner == w) { more_join(w); return g_state; }
	if (!g_new && g_state == BSMENU_OPEN && g_owner == w && still_there(w)) { part_join(); more_join(w); return g_state; }
	if (!g_new && !add_to_bar(w, bar)) return g_state;
	if (!g_subclassed || g_owner != w) {
		g_prev = (WNDPROC)SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)owner_proc);
		if (!g_prev) { char b[100]; _snprintf(b, sizeof(b) - 1, "could not subclass the game window (%lu)", GetLastError()); b[sizeof(b) - 1] = 0; refuse(b); return g_state; }
		g_subclassed = true; g_owner = w;
	}
	g_hear = true;
	part_join();
	more_join(w);
	if (g_state != BSMENU_OPEN) {
		lg("babystepz menu: open after %lu ms; choosing Settings... opens the settings dialog", g_waitStart ? GetTickCount() - g_waitStart : 0ul);
		g_state = BSMENU_OPEN;
		if (g_new) arrange(w, bar);
		if (g_timer) g_timer = SetTimer(NULL, g_timer, 1000, poll);
	}
	return g_state;
}

static void CALLBACK poll(HWND, UINT, UINT_PTR, DWORD)
{
	__try { bsmenu_try(); }
	__except (EXCEPTION_EXECUTE_HANDLER) {
		char b[80]; _snprintf(b, sizeof(b) - 1, "exception 0x%08X while adding it", GetExceptionCode()); b[sizeof(b) - 1] = 0;
		refuse(b);
	}
}

bool bsmenu_start(const BsMenuOpts &o)
{
	if (g_state != BSMENU_OFF) return false;
	g_o = o; g_why[0] = 0; g_waitStart = 0; g_waitLogged = false; g_hear = false; g_new = o.newMenus;
	g_state = BSMENU_WAITING;
	g_timer = SetTimer(NULL, 0, o.pollMs ? o.pollMs : 250, poll);
	if (!g_timer) { refuse("SetTimer failed"); return true; }
	lg("babystepz menu: waiting for the game window (thread %lu)", GetCurrentThreadId());
	return true;
}

void bsmenu_stop(void)
{
	if (g_timer) { KillTimer(NULL, g_timer); g_timer = 0; }
	g_hear = false;
	if (g_subclassed && g_owner && IsWindow(g_owner) && GetWindowLongPtrA(g_owner, GWLP_WNDPROC) == (LONG_PTR)owner_proc) {
		SetWindowLongPtrA(g_owner, GWLP_WNDPROC, (LONG_PTR)g_prev);
		g_subclassed = false;
	}
	g_state = BSMENU_OFF; g_why[0] = 0; g_owner = NULL; g_bar = NULL; g_sub = NULL; g_more = NULL; g_part = NULL; g_new = false; menubar_forget();
}
