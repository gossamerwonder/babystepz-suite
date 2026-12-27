#pragma once
#include <map>
#include <string>
#include <vector>
#include <algorithm>

static char g_censusPath[MAX_PATH];
static bool g_censusOn = false;
static HWINEVENTHOOK g_censusHook[2];
static HMODULE g_selfMod = NULL;
static DWORD g_censusThread = 0;
static DWORD g_censusTls = TLS_OUT_OF_INDEXES;
static CRITICAL_SECTION g_censusCs;

static void clogf(const char *fmt, ...)
{
	va_list ap; va_start(ap, fmt); vlog_to(g_censusPath, fmt, ap); va_end(ap);
}

static std::string sfmt(const char *fmt, ...)
{
	char b[1024]; va_list ap; va_start(ap, fmt); int n = _vsnprintf(b, sizeof(b) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(b) - 1; b[n] = 0; return b;
}

static std::string quoted(const char *s, size_t cap = 60)
{
	std::string o = "\"";
	for (size_t i = 0; s && s[i] && i < cap; i++) {
		char c = s[i];
		if (c == '\r') continue;
		if (c == '\n') o += "\\n"; else if (c == '\t') o += "\\t"; else if (c == '"') o += "\\\""; else o += c;
	}
	if (s && strlen(s) > cap) o += "...";
	return o + "\"";
}

static std::string win_text(HWND h, size_t cap = 60)
{
	char t[512] = ""; WCHAR w[512] = L"";
	if (InternalGetWindowText(h, w, 511) > 0) WideCharToMultiByte(CP_ACP, 0, w, -1, t, sizeof(t), NULL, NULL);
	return quoted(t, cap);
}

static std::string base_name(const char *path)
{
	const char *b = strrchr(path, '\\'); return b ? b + 1 : path;
}

static std::string mod_name(HMODULE m)
{
	if (!m) return "(none)";
	if ((UINT_PTR)m & 3) return sfmt("datafile-handle 0x%08X", (unsigned)(UINT_PTR)m);
	char p[MAX_PATH]; DWORD n = GetModuleFileNameA(m, p, sizeof(p));
	if (!n) return sfmt("module@0x%08X", (unsigned)(UINT_PTR)m);
	return base_name(p);
}

static HMODULE mod_of(const void *a)
{
	HMODULE m = NULL;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m);
	return m;
}

struct ExportSym { DWORD rva; const char *name; };
static std::map<HMODULE, std::vector<ExportSym>> g_exports;

static const std::vector<ExportSym> &exports_of(HMODULE m)
{
	auto it = g_exports.find(m);
	if (it != g_exports.end()) return it->second;
	std::vector<ExportSym> &v = g_exports[m];
	BYTE *b = (BYTE *)m;
	IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)b;
	if (!region_readable(b, sizeof(*dos)) || dos->e_magic != IMAGE_DOS_SIGNATURE) return v;
	IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(b + dos->e_lfanew);
	if (!region_readable(nt, sizeof(*nt)) || nt->Signature != IMAGE_NT_SIGNATURE) return v;
	IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
	if (!dd.VirtualAddress || !dd.Size) return v;
	IMAGE_EXPORT_DIRECTORY *ed = (IMAGE_EXPORT_DIRECTORY *)(b + dd.VirtualAddress);
	if (!region_readable(ed, sizeof(*ed))) return v;
	DWORD *funcs = (DWORD *)(b + ed->AddressOfFunctions), *names = (DWORD *)(b + ed->AddressOfNames);
	WORD *ords = (WORD *)(b + ed->AddressOfNameOrdinals);
	if (!region_readable(funcs, ed->NumberOfFunctions * 4) || !region_readable(names, ed->NumberOfNames * 4) || !region_readable(ords, ed->NumberOfNames * 2)) return v;
	for (DWORD i = 0; i < ed->NumberOfNames; i++) {
		if (ords[i] >= ed->NumberOfFunctions) continue;
		DWORD rva = funcs[ords[i]];
		if (rva >= dd.VirtualAddress && rva < dd.VirtualAddress + dd.Size) continue;
		v.push_back({rva, (const char *)(b + names[i])});
	}
	std::sort(v.begin(), v.end(), [](const ExportSym &a, const ExportSym &c) { return a.rva < c.rva; });
	return v;
}

static std::string name_addr(const void *a)
{
	HMODULE m = mod_of(a);
	if (!m) return sfmt("0x%08X", (unsigned)(UINT_PTR)a);
	DWORD rva = (DWORD)((const BYTE *)a - (const BYTE *)m);
	std::string s = sfmt("%s+0x%X", mod_name(m).c_str(), rva);
	const std::vector<ExportSym> &v = exports_of(m);
	if (!v.empty()) {
		auto it = std::upper_bound(v.begin(), v.end(), rva, [](DWORD r, const ExportSym &e) { return r < e.rva; });
		if (it != v.begin()) {
			--it;
			if (rva - it->rva < 0x4000 && region_readable(it->name, 1)) {
				std::string n(it->name); if (n.size() > 90) n = n.substr(0, 90) + "...";
				s += sfmt(" %s+0x%X", n.c_str(), rva - it->rva);
			}
		}
	}
	return s;
}

static std::map<HMODULE, bool> g_sysMod;
static bool system_module(HMODULE m)
{
	if (!m || m == g_selfMod) return true;
	auto it = g_sysMod.find(m);
	if (it != g_sysMod.end()) return it->second;
	char win[MAX_PATH] = "", p[MAX_PATH] = "";
	UINT wn = GetSystemWindowsDirectoryA(win, sizeof(win));
	bool sys = wn && GetModuleFileNameA(m, p, sizeof(p)) && _strnicmp(p, win, wn) == 0 && (p[wn] == '\\' || win[wn - 1] == '\\');
	return g_sysMod[m] = sys;
}

static bool after_call(const BYTE *ra)
{
	if (!region_readable(ra - 7, 7)) return false;
	if (ra[-5] == 0xE8) return true;
	if (ra[-6] == 0xFF && (ra[-5] & 0x38) == 0x10) return true;
	if (ra[-2] == 0xFF && (ra[-1] & 0x38) == 0x10) return true;
	if (ra[-3] == 0xFF && (ra[-2] & 0x38) == 0x10) return true;
	if (ra[-4] == 0xFF && (ra[-3] & 0x38) == 0x10) return true;
	if (ra[-7] == 0xFF && (ra[-6] & 0x38) == 0x10) return true;
	return false;
}

static std::string callers(int maxHits = 6)
{
	NT_TIB *tib = (NT_TIB *)NtCurrentTeb();
	DWORD here = 0;
	const DWORD *p = &here, *top = (const DWORD *)tib->StackBase;
	const DWORD *stop = std::min(top, p + 8192);
	std::string out; int hits = 0;
	for (; p < stop && hits < maxHits; p++) {
		DWORD v = *p;
		if (v < 0x10000) continue;
		MEMORY_BASIC_INFORMATION mbi;
		if (!VirtualQuery((void *)(UINT_PTR)v, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || mbi.Type != MEM_IMAGE) continue;
		if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) continue;
		HMODULE m = (HMODULE)mbi.AllocationBase;
		if (system_module(m) || !after_call((const BYTE *)(UINT_PTR)v)) continue;
		if (!out.empty()) out += " <- ";
		out += name_addr((const void *)(UINT_PTR)v);
		hits++;
	}
	return out.empty() ? "(no non-system caller found on the stack)" : out;
}

struct TItem { DWORD id; std::string cls; };

static const char *atom_class(WORD a)
{
	switch (a) { case 0x80: return "Button"; case 0x81: return "Edit"; case 0x82: return "Static";
	             case 0x83: return "ListBox"; case 0x84: return "ScrollBar"; case 0x85: return "ComboBox"; }
	return "?";
}

static bool parse_template(const BYTE *b, DWORD size, std::vector<TItem> &items)
{
	const BYTE *e = b + size, *p = b;
	auto need = [&](size_t n) { return p + n <= e; };
	auto u16 = [&]() -> WORD { WORD v; memcpy(&v, p, 2); p += 2; return v; };
	auto u32 = [&]() -> DWORD { DWORD v; memcpy(&v, p, 4); p += 4; return v; };
	auto skip_sz = [&]() -> bool { while (need(2)) { if (u16() == 0) return true; } return false; };
	auto sz_or_ord = [&](std::string *out) -> bool {
		if (!need(2)) return false;
		WORD c; memcpy(&c, p, 2);
		if (c == 0) { p += 2; return true; }
		if (c == 0xFFFF) { if (!need(4)) return false; p += 2; WORD a = u16(); if (out) *out = atom_class(a); return true; }
		std::string s; while (need(2)) { WORD w = u16(); if (!w) { if (out) *out = s; return true; } s += (char)(w < 128 ? w : '?'); }
		return false;
	};
	if (!need(4)) return false;
	bool ex = ((const WORD *)b)[0] == 1 && ((const WORD *)b)[1] == 0xFFFF;
	DWORD style; WORD n;
	if (ex) { if (!need(26)) return false; p += 8; p += 4; style = u32(); n = u16(); p += 8; }
	else    { if (!need(18)) return false; style = u32(); p += 4; n = u16(); p += 8; }
	if (!sz_or_ord(NULL) || !sz_or_ord(NULL) || !skip_sz()) return false;
	if (style & DS_SETFONT) { if (!need(ex ? 6 : 2)) return false; p += ex ? 6 : 2; if (!skip_sz()) return false; }
	for (WORD i = 0; i < n; i++) {
		p = b + (((p - b) + 3) & ~3);
		TItem it;
		if (ex) { if (!need(24)) return false; p += 12; p += 8; it.id = u32(); }
		else    { if (!need(18)) return false; p += 8; p += 8; it.id = u16(); }
		if (!sz_or_ord(&it.cls) || !sz_or_ord(NULL) || !need(2)) return false;
		WORD extra = u16(); if (!need(extra)) return false; p += extra;
		items.push_back(it);
	}
	return true;
}

struct TplHit { std::string name; size_t matched = 0, total = 0; };
struct TplScan { std::vector<std::pair<DWORD, std::string>> live; TplHit best; int templates = 0; };

static BOOL CALLBACK enum_dlg(HMODULE m, LPCSTR, LPSTR name, LONG_PTR lp)
{
	TplScan *sc = (TplScan *)lp;
	HRSRC r = FindResourceA(m, name, RT_DIALOG);
	HGLOBAL g = r ? LoadResource(m, r) : NULL;
	const BYTE *b = g ? (const BYTE *)LockResource(g) : NULL;
	DWORD sz = r ? SizeofResource(m, r) : 0;
	std::vector<TItem> items;
	if (!b || !parse_template(b, sz, items)) return TRUE;
	sc->templates++;
	std::vector<bool> used(sc->live.size(), false);
	size_t matched = 0;
	for (const TItem &it : items)
		for (size_t j = 0; j < sc->live.size(); j++)
			if (!used[j] && (WORD)sc->live[j].first == (WORD)it.id && _stricmp(sc->live[j].second.c_str(), it.cls.c_str()) == 0) { used[j] = true; matched++; break; }
	size_t diff = items.size() > sc->live.size() ? items.size() - sc->live.size() : sc->live.size() - items.size();
	size_t bdiff = sc->best.total > sc->live.size() ? sc->best.total - sc->live.size() : sc->live.size() - sc->best.total;
	if (sc->best.name.empty() || matched > sc->best.matched || (matched == sc->best.matched && diff < bdiff)) {
		sc->best.name = IS_INTRESOURCE(name) ? sfmt("%u", (unsigned)(UINT_PTR)name) : std::string("\"") + name + "\"";
		sc->best.matched = matched; sc->best.total = items.size();
	}
	return TRUE;
}

static std::string real_class(HWND h)
{
	char c[64] = ""; RealGetWindowClassA(h, c, sizeof(c)); return c;
}

static std::string template_match(HWND dlg)
{
	HMODULE m = (HMODULE)GetWindowLongPtrA(dlg, GWLP_HINSTANCE);
	if (!((UINT_PTR)m & 3) && system_module(m)) return sfmt("built by %s (a system dialog such as a message box; not matched)", mod_name(m).c_str());
	TplScan sc;
	for (HWND c = GetWindow(dlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) sc.live.push_back({(DWORD)GetDlgCtrlID(c), real_class(c)});
	EnumResourceNamesA(m, RT_DIALOG, enum_dlg, (LONG_PTR)&sc);
	if (!sc.templates) return sfmt("no RT_DIALOG in %s (in-memory template, or not a resource dialog)", mod_name(m).c_str());
	bool exact = sc.best.matched == sc.best.total && sc.best.total == sc.live.size();
	if (exact) return sfmt("%s RT_DIALOG %s (exact, %u controls)", mod_name(m).c_str(), sc.best.name.c_str(), (unsigned)sc.best.total);
	if (!sc.best.matched) return sfmt("no RT_DIALOG of %s matches (%d templates looked at)", mod_name(m).c_str(), sc.templates);
	return sfmt("closest %s RT_DIALOG %s: %u of its %u controls, %u live", mod_name(m).c_str(), sc.best.name.c_str(),
	            (unsigned)sc.best.matched, (unsigned)sc.best.total, (unsigned)sc.live.size());
}

static std::string kind_of(HWND h, const std::string &rc)
{
	LONG s = (LONG)GetWindowLongPtrA(h, GWL_STYLE);
	if (!_stricmp(rc.c_str(), "Button")) {
		static const char *const k[] = {"push", "default push", "checkbox", "auto checkbox", "radio", "3-state", "auto 3-state",
			"group box", "user button", "auto radio", "push box", "OWNER-DRAW", "split", "default split", "command link", "default command link"};
		return k[s & 0xF];
	}
	if (!_stricmp(rc.c_str(), "Static")) {
		switch (s & 0x1F) {
		case 0: return "text"; case 1: return "text centred"; case 2: return "text right"; case 3: return "ICON";
		case 4: case 5: case 6: return "filled rect"; case 7: case 8: case 9: return "FRAME";
		case 0xB: return "text simple"; case 0xC: return "text no-wrap"; case 0xD: return "OWNER-DRAW"; case 0xE: return "BITMAP";
		case 0xF: return "METAFILE"; case 0x10: case 0x11: case 0x12: return "etched";
		}
		return sfmt("static 0x%X", s & 0x1F);
	}
	if (!_stricmp(rc.c_str(), "Edit")) return (s & ES_MULTILINE) ? "multi-line" : (s & ES_PASSWORD) ? "password" : "single-line";
	if (!_stricmp(rc.c_str(), "ListBox")) return (s & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) ? "OWNER-DRAW" : "list";
	if (!_stricmp(rc.c_str(), "ComboBox")) return (s & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) ? "OWNER-DRAW" : ((s & 3) == CBS_DROPDOWNLIST ? "drop list" : "combo");
	return "";
}

static void dump_children(HWND top, HWND parent, int depth, int &lines)
{
	for (HWND c = GetWindow(parent, GW_CHILD); c && lines < 120; c = GetWindow(c, GW_HWNDNEXT)) {
		char cls[64] = ""; GetClassNameA(c, cls, sizeof(cls));
		std::string rc = real_class(c), k = kind_of(c, rc);
		RECT r; GetWindowRect(c, &r); MapWindowPoints(NULL, top, (POINT *)&r, 2);
		std::string clsd = _stricmp(cls, rc.c_str()) ? sfmt("%s (real %s)", cls, rc.c_str()) : std::string(cls);
		clogf("    %*s%6d %-24s %-14s %s%s (%ld,%ld %ldx%ld) style 0x%08lX", depth * 2, "", GetDlgCtrlID(c), clsd.c_str(), k.c_str(),
		      win_text(c).c_str(), IsWindowVisible(c) ? "" : " [hidden]", r.left, r.top, r.right - r.left, r.bottom - r.top,
		      (unsigned long)GetWindowLongPtrA(c, GWL_STYLE));
		lines++;
		if (depth < 4) dump_children(top, c, depth + 1, lines);
	}
}

static int count_children(HWND h) { int n = 0; for (HWND c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) n++; return n; }

static std::string thread_tag(void)
{
	DWORD t = GetCurrentThreadId();
	return t == g_censusThread ? std::string("UI thread") : sfmt("thread %lu", t);
}

struct WinRec {
	std::string label;
	DWORD tCreate = 0;
	bool shown = false;
	bool dialog = false;
	std::string pendingLine, pendingSig;
};
static std::map<HWND, WinRec> g_wins;
static std::map<std::string, int> g_seen;
static std::vector<std::string> g_seenOrder;
static std::string g_lastBar;

static int seen(const std::string &sig)
{
	int n = ++g_seen[sig]; if (n == 1) g_seenOrder.push_back(sig); return n;
}

static bool is_top_level(HWND h)
{
	return !(GetWindowLongPtrA(h, GWL_STYLE) & WS_CHILD);
}

static bool skip_window(HWND h)
{
	char cls[64] = ""; GetClassNameA(h, cls, sizeof(cls));
	return !strcmp(cls, "SkinzGlass")
	    || !strcmp(cls, "#32768");
}

static HMODULE dlg_proc_module(HWND h)
{
	LONG_PTR p = GetWindowLongPtrA(h, DWLP_DLGPROC);
	HMODULE m = p ? mod_of((const void *)p) : NULL;
	if (!m) { p = GetWindowLongPtrW(h, DWLP_DLGPROC); m = p ? mod_of((const void *)p) : NULL; }
	return m;
}

static bool own_dialog(HWND h) { return g_selfMod && dlg_proc_module(h) == g_selfMod; }

static std::string owner_desc(HWND h)
{
	HWND o = GetWindow(h, GW_OWNER);
	if (!o) return "no owner";
	char cls[64] = ""; GetClassNameA(o, cls, sizeof(cls));
	return sfmt("owner 0x%08X '%s'", (unsigned)(UINT_PTR)o, cls);
}

static void log_create(const std::string &sig, const std::string &line, const std::string &again)
{
	int n = seen(sig);
	if (n == 1) clogf("%s", line.c_str());
	else if (n <= 3 || n % 50 == 0) clogf("[win] create again (#%d): %s", n, again.c_str());
}

static void flush_create(HWND h, WinRec &w)
{
	if (w.pendingLine.empty()) return;
	HMODULE pm = dlg_proc_module(h);
	std::string proc = pm ? mod_name(pm) : std::string("(not in a module)");
	std::string line = w.pendingLine;
	size_t at = line.find("\n      from:");
	line.insert(at == std::string::npos ? line.size() : at, ", procedure in " + proc);
	log_create(w.pendingSig, line, w.label + ", procedure in " + proc);
	w.pendingLine.clear();
}

static void on_create(HWND h)
{
	if (!is_top_level(h) || skip_window(h)) return;
	char cls[64] = ""; GetClassNameA(h, cls, sizeof(cls));
	HMODULE m = (HMODULE)GetWindowLongPtrA(h, GWLP_HINSTANCE);
	std::string who = callers();
	WinRec &w = g_wins[h];
	w.tCreate = GetTickCount(); w.shown = false;
	w.dialog = !strcmp(cls, "#32770");
	w.label = sfmt("class '%s' title %s, module %s", cls, win_text(h).c_str(), mod_name(m).c_str());
	std::string sig = sfmt("create|%s|%s|%s", cls, mod_name(m).c_str(), who.substr(0, who.find(" <- ")).c_str());
	std::string line = sfmt("[win] create 0x%08X %s, %s, %s\n      from: %s", (unsigned)(UINT_PTR)h, w.label.c_str(),
	                        thread_tag().c_str(), owner_desc(h).c_str(), who.c_str());
	if (w.dialog) { w.pendingLine = line; w.pendingSig = sig; return; }
	log_create(sig, line, w.label);
}

static void on_show(HWND h)
{
	if (!is_top_level(h) || skip_window(h)) return;
	auto it = g_wins.find(h);
	if (it == g_wins.end()) { on_create(h); it = g_wins.find(h); if (it == g_wins.end()) return; }
	if (it->second.shown) return;
	if (it->second.dialog && own_dialog(h)) { g_wins.erase(it); return; }
	flush_create(h, it->second);
	it->second.shown = true;
	char cls[64] = ""; GetClassNameA(h, cls, sizeof(cls));
	HMODULE m = (HMODULE)GetWindowLongPtrA(h, GWLP_HINSTANCE);
	bool dialog = it->second.dialog;
	std::string tpl = dialog ? template_match(h) : std::string();
	RECT r; GetWindowRect(h, &r);
	it->second.label = sfmt("'%s' %s", cls, win_text(h).c_str());
	std::string sig = sfmt("show|%s|%s|%s|%s|%d", cls, mod_name(m).c_str(), win_text(h, 40).c_str(), tpl.c_str(), count_children(h));
	int n = seen(sig);
	if (n > 1) { clogf("[win] shown again (#%d): %s, module %s%s%s", n, it->second.label.c_str(), mod_name(m).c_str(), dialog ? ", " : "", tpl.c_str()); return; }
	clogf("[win] SHOWN 0x%08X %s %ldx%ld, module %s, %s, %s, style 0x%08lX ex 0x%08lX", (unsigned)(UINT_PTR)h, it->second.label.c_str(),
	      r.right - r.left, r.bottom - r.top, mod_name(m).c_str(), thread_tag().c_str(), owner_desc(h).c_str(),
	      (unsigned long)GetWindowLongPtrA(h, GWL_STYLE), (unsigned long)GetWindowLongPtrA(h, GWL_EXSTYLE));
	if (dialog) clogf("      template: %s", tpl.c_str());
	clogf("      shown from: %s", callers().c_str());
	int lines = 0; dump_children(h, h, 0, lines);
	if (!lines) clogf("      (no child windows)");
	if (lines >= 120) clogf("      (child list capped at 120)");
}

static void on_destroy(HWND h)
{
	auto it = g_wins.find(h);
	if (it == g_wins.end()) return;
	WinRec &w = it->second;
	if (w.shown) clogf("[win] closed %s after %.1f s", w.label.c_str(), (GetTickCount() - w.tCreate) / 1000.0);
	else if (w.dialog && !own_dialog(h)) {
		flush_create(h, w);
		clogf("[win] destroyed without ever showing (%.1f s): %s", (GetTickCount() - w.tCreate) / 1000.0, w.label.c_str());
	}
	g_wins.erase(it);
}

static std::string menu_items(HMENU m, std::string *sig, int indent)
{
	std::string out;
	int n = GetMenuItemCount(m);
	if (sig) *sig += sfmt("%d:", n);
	for (int i = 0; i < n && i < 80; i++) {
		char text[256] = "";
		MENUITEMINFOA mi{}; mi.cbSize = sizeof(mi);
		mi.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_BITMAP | MIIM_CHECKMARKS;
		mi.dwTypeData = text; mi.cch = sizeof(text) - 1;
		if (!GetMenuItemInfoA(m, (UINT)i, TRUE, &mi)) { out += sfmt("\n%*s(item %d unreadable)", indent, "", i); continue; }
		if (sig) *sig += mi.hSubMenu ? std::string("sub,") : sfmt("%u,", mi.wID);
		std::string line;
		if (mi.fType & MFT_SEPARATOR) line = "----";
		else {
			line = mi.hSubMenu ? sfmt("  sub %s", quoted(text, 50).c_str()) : sfmt("%5u %s", mi.wID, quoted(text, 50).c_str());
			if (mi.fType & MFT_OWNERDRAW) line += " [OWNER-DRAW]";
			if (mi.fType & MFT_BITMAP) line += " [bitmap item]";
			if (mi.fType & MFT_RADIOCHECK) line += " [radio]";
			if (mi.fType & (MFT_MENUBREAK | MFT_MENUBARBREAK)) line += " [column break]";
			if (mi.fType & MFT_RIGHTJUSTIFY) line += " [right]";
			if (mi.fState & MFS_DISABLED) line += " [disabled]";
			if (mi.fState & MFS_CHECKED) line += " [checked]";
			if (mi.fState & MFS_DEFAULT) line += " [default]";
			if (mi.hbmpItem) line += (UINT_PTR)mi.hbmpItem < 16 ? sfmt(" [system bitmap %u]", (unsigned)(UINT_PTR)mi.hbmpItem) : std::string(" [item bitmap]");
			if (mi.hbmpChecked || mi.hbmpUnchecked) line += " [check bitmaps]";
			if (mi.hSubMenu) line += sfmt(" -> submenu of %d", GetMenuItemCount(mi.hSubMenu));
		}
		out += sfmt("\n%*s%s", indent, "", line.c_str());
	}
	return out;
}

static void on_popup_start(HWND hwnd)
{
	HMENU m = (HMENU)SendMessageA(hwnd, 0x01E1  , 0, 0);
	GUITHREADINFO gti{}; gti.cbSize = sizeof(gti); GetGUIThreadInfo(GetCurrentThreadId(), &gti);
	char ocls[64] = ""; if (gti.hwndMenuOwner) GetClassNameA(gti.hwndMenuOwner, ocls, sizeof(ocls));
	HMODULE om = gti.hwndMenuOwner ? (HMODULE)GetWindowLongPtrA(gti.hwndMenuOwner, GWLP_HINSTANCE) : NULL;
	const char *mode = (gti.flags & GUI_SYSTEMMENUMODE) ? "system menu" : (gti.flags & GUI_POPUPMENUMODE) ? "popup (TrackPopupMenu)" : "menu bar";
	if (!m) { clogf("[menu] popup 0x%08X: MN_GETHMENU gave no menu (%s, owner '%s')", (unsigned)(UINT_PTR)hwnd, mode, ocls); return; }
	std::string sig = "menu|";
	std::string items = menu_items(m, &sig, 8);
	int n = seen(sig);
	RECT r; GetWindowRect(hwnd, &r);
	if (n > 1) { clogf("[menu] popup again (#%d): %d items, %s, owner '%s' (module %s)", n, GetMenuItemCount(m), mode, ocls, mod_name(om).c_str()); return; }
	clogf("[menu] POPUP 0x%08X hmenu 0x%08X %ldx%ld, %s, owner 0x%08X '%s' (module %s), %s\n      from: %s%s",
	      (unsigned)(UINT_PTR)hwnd, (unsigned)(UINT_PTR)m, r.right - r.left, r.bottom - r.top, mode,
	      (unsigned)(UINT_PTR)gti.hwndMenuOwner, ocls, mod_name(om).c_str(), thread_tag().c_str(), callers().c_str(), items.c_str());
}

static void log_menu_bar(HWND w, const char *why)
{
	HMENU bar = w ? GetMenu(w) : NULL;
	if (!bar || !IsMenu(bar)) return;
	std::string sig = "bar|";
	std::string items = menu_items(bar, &sig, 8);
	if (sig == g_lastBar) return;
	g_lastBar = sig;
	char cls[64] = ""; GetClassNameA(w, cls, sizeof(cls));
	clogf("[menu] BAR of 0x%08X '%s' (%s): %d items%s", (unsigned)(UINT_PTR)w, cls, why, GetMenuItemCount(bar), items.c_str());
}

static void census_event_impl(DWORD ev, HWND h, LONG obj, LONG child)
{
	switch (ev) {
	case EVENT_OBJECT_CREATE:  if (obj == OBJID_WINDOW && child == CHILDID_SELF) on_create(h); break;
	case EVENT_OBJECT_SHOW:    if (obj == OBJID_WINDOW && child == CHILDID_SELF) on_show(h); break;
	case EVENT_OBJECT_DESTROY: if (obj == OBJID_WINDOW && child == CHILDID_SELF) on_destroy(h); break;
	case EVENT_SYSTEM_MENUPOPUPSTART: on_popup_start(h); break;
	case EVENT_SYSTEM_MENUSTART: log_menu_bar(h, "menu bar entered"); break;
	}
}

static int census_filter(EXCEPTION_POINTERS *ep)
{
	void *a = ep->ExceptionRecord->ExceptionAddress; HMODULE m = mod_of(a);
	logf("[census] EXCEPTION 0x%08X at %s+0x%X -- event ignored", ep->ExceptionRecord->ExceptionCode, m ? mod_name(m).c_str() : "?",
	     (unsigned)((UINT_PTR)a - (UINT_PTR)m));
	return EXCEPTION_EXECUTE_HANDLER;
}

static void census_event_guarded(DWORD ev, HWND h, LONG obj, LONG child)
{
	__try { census_event_impl(ev, h, obj, child); }
	__except (census_filter(GetExceptionInformation())) {}
}

static void CALLBACK census_proc(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG child, DWORD, DWORD)
{
	if (!h || !g_censusOn) return;
	if ((UINT_PTR)TlsGetValue(g_censusTls)) return;
	TlsSetValue(g_censusTls, (void *)1);
	EnterCriticalSection(&g_censusCs);
	census_event_guarded(ev, h, obj, child);
	LeaveCriticalSection(&g_censusCs);
	TlsSetValue(g_censusTls, (void *)0);
}

static void census_start(void)
{
	if (g_censusOn || !flag_file("_Census")) return;
	_snprintf(g_censusPath, sizeof(g_censusPath) - 1, "%s\\SkinzCensus.txt", g_gameDir);
	g_selfMod = mod_of((const void *)&census_start);
	g_censusThread = GetCurrentThreadId();
	g_censusTls = TlsAlloc();
	InitializeCriticalSection(&g_censusCs);
	g_censusOn = true;
	clogf("");
	clogf("=== Skinz census -- built " __DATE__ " " __TIME__ " -- %s, UI thread %lu ===", g_isBabyz ? "inside Babyz" : "test host", g_censusThread);
	g_censusHook[0] = SetWinEventHook(EVENT_SYSTEM_MENUSTART, EVENT_SYSTEM_MENUPOPUPSTART, g_selfMod, census_proc, GetCurrentProcessId(), 0, WINEVENT_INCONTEXT);
	g_censusHook[1] = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, g_selfMod, census_proc, GetCurrentProcessId(), 0, WINEVENT_INCONTEXT);
	clogf("[census] hooks: menus %s, windows %s (err %lu)", g_censusHook[0] ? "on" : "FAILED", g_censusHook[1] ? "on" : "FAILED", GetLastError());
	logf("[census] on (flag _Census): logging every window and menu to SkinzCensus.txt");
	if (!g_censusHook[0] && !g_censusHook[1]) g_censusOn = false;
}

static void census_game_window(HWND hw)
{
	if (!g_censusOn) return;
	EnterCriticalSection(&g_censusCs);
	__try { log_menu_bar(hw, "game window found"); } __except (census_filter(GetExceptionInformation())) {}
	LeaveCriticalSection(&g_censusCs);
}

static void census_summary(void)
{
	if (!g_censusOn) return;
	EnterCriticalSection(&g_censusCs);
	clogf("[census] summary -- %u distinct things, times seen:", (unsigned)g_seenOrder.size());
	for (const std::string &s : g_seenOrder) clogf("    %4d  %s", g_seen[s], s.c_str());
	LeaveCriticalSection(&g_censusCs);
}
