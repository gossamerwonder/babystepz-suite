#include "module.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "petzaport.h"
#include "petzaoff.h"
#include "bigscenes.h"
#include "petzacheck.h"
#include "conflicts.h"
#include "petzawin.h"
#include "profilewin.h"
#include "camera.h"
#include "petza_forms.h"
#include "petzaport_pins.h"

#define PREFERRED_BASE 0x00400000u
#define SECTION "petzaport"

static PetzaPortHost g_h;
static bool g_on = false, g_parts = false;
static bool g_big = false;
static bool g_gate = false;
static bool g_override = false, g_off = false;
static bool g_windows = false;
static bool g_profiles = false, g_useProfiles = false;
static ProfileStore g_store;
static int  g_petzaLoaded = -1;
static char g_ini[MAX_PATH], g_gameDir[MAX_PATH];

static unsigned char *at(unsigned va) { return g_h.exe + (va - PREFERRED_BASE); }
static bool ini_on(const char *key) { return GetPrivateProfileIntA(SECTION, key, 1, g_ini) != 0; }
static int  ini_int(const char *key, int dflt) { return (int)GetPrivateProfileIntA(SECTION, key, dflt, g_ini); }

struct Called { const char *name; unsigned va; const unsigned char *expect; unsigned len; };
static const Called CALLED[] = {
	{ "Oberon::GetArea",                                VA_Pp_GetArea,    EXPECT_Pp_GetArea,    sizeof(EXPECT_Pp_GetArea) },
	{ "the target playscene's assignment (436DA0)",     VA_Pp_SetTarget,  EXPECT_Pp_SetTarget,  sizeof(EXPECT_Pp_SetTarget) },
	{ "XStage::RedoStage",                              VA_Pp_RedoStage,  EXPECT_Pp_RedoStage,  sizeof(EXPECT_Pp_RedoStage) },
	{ "PetzApp::Run: SetTimer(window, 3EBh, 30 ms)",    VA_Pp_FrameTimer, EXPECT_Pp_FrameTimer, sizeof(EXPECT_Pp_FrameTimer) },
};
static bool called_ok(void)
{
	bool ok = true;
	for (const Called &c : CALLED) {
		int d = -1;
		__try { d = memcmp(at(c.va), c.expect, c.len) != 0; } __except (EXCEPTION_EXECUTE_HANDLER) { d = -1; }
		g_h.log("  %s %s @%08X%s", d == 0 ? "ok   " : "FAIL ", c.name, c.va, d == 0 ? "" : d < 0 ? ": not readable" : ": not the game's code as pinned");
		if (d != 0) ok = false;
	}
	return ok;
}

typedef void *(__fastcall *FnGetArea)(void *oberon, void *edx, const char *name);
typedef void  (__fastcall *FnSetTarget)(void *ptr, void *edx, void *area);
typedef void  (__fastcall *FnRedo)(void *stage, void *edx);

static bool scene_now(char *name, unsigned cap)
{
	const char *area = *(const char **)at(VA_Pp_Oberon + PP_OBERON_NOW);
	if (!area) return false;
	strncpy(name, area + PP_AREA_NAME, cap - 1); name[cap - 1] = 0;
	return true;
}
static void *area_named(const char *name) { return ((FnGetArea)at(VA_Pp_GetArea))(at(VA_Pp_Oberon), 0, name); }
static bool scene_go(const char *name)
{
	void *a = area_named(name);
	if (!a) return false;
	((FnSetTarget)at(VA_Pp_SetTarget))(at(VA_Pp_TargetPtr), 0, a);
	return true;
}
static bool set_speed(unsigned ms, char *why, unsigned cap)
{
	HWND w = g_h.mainWindow();
	if (w && SetTimer(w, PP_FRAME_TIMER, ms, NULL)) return true;
	_snprintf(why, cap - 1, "SetTimer failed (%lu)", w ? GetLastError() : 0ul); why[cap - 1] = 0;
	return false;
}
static void redraw(void)
{
	void *stage = *(void **)at(VA_Pp_StageCell);
	if (stage) ((FnRedo)at(VA_Pp_RedoStage))(stage, 0);
}
static void save(const char *key, const char *value)
{
	if (!WritePrivateProfileStringA(SECTION, key, value, g_ini)) g_h.log("petza port: %s=%s could not be saved in %s (%lu): it holds for this run only", key, value, g_ini, GetLastError());
}
static void warn(const char *text) { MessageBoxA(g_h.mainWindow(), text, "PetzA", MB_OK | MB_ICONINFORMATION); }
static bool scene_shows(void) { char n[8]; return scene_now(n, sizeof(n)) && n[0]; }

static const char *g_petzaKey = "Software\\Sherlock Software\\PetzA";

static bool petza_runs(void) { return g_petzaLoaded >= 0 ? g_petzaLoaded != 0 : petzaoff_running(NULL, 0); }

static bool petza_saved(const char *name, int *v)
{
	HKEY k; DWORD t = 0, d = 0, n = sizeof(d); bool ok;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, g_petzaKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
	ok = RegQueryValueExA(k, name, NULL, &t, (BYTE *)&d, &n) == ERROR_SUCCESS && t == REG_DWORD && n == sizeof(d);
	RegCloseKey(k);
	if (ok) *v = (int)d;
	return ok;
}
static int diapers(int set)
{
	int v = 0;
	if (!g_h.diaperBoxWorks || !g_h.diaperBoxWorks()) return -1;
	if (set >= 0) {
		HKEY k; DWORD d = set ? 1 : 0; LONG r;
		if ((r = RegCreateKeyExA(HKEY_CURRENT_USER, g_petzaKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL)) != ERROR_SUCCESS) { g_h.log("petza port: PetzA's registry key could not be opened to save the diaper box (%ld)", r); return -1; }
		r = RegSetValueExA(k, "NoDiaperChanges", 0, REG_DWORD, (const BYTE *)&d, sizeof(d));
		RegCloseKey(k);
		if (r != ERROR_SUCCESS) { g_h.log("petza port: the diaper box could not be saved (%ld)", r); return -1; }
	}
	return petza_saved("NoDiaperChanges", &v) && v ? 1 : 0;
}

static void ensure_ini(void)
{
	HRSRC r; HGLOBAL g; const void *p; DWORD n, wrote = 0; HANDLE h; char dir[MAX_PATH], *s; bool ok;
	if (GetFileAttributesA(g_ini) != INVALID_FILE_ATTRIBUTES) return;
	r = FindResourceA(g_h.toy, "petzaport", "INI"); g = r ? LoadResource(g_h.toy, r) : NULL; p = g ? LockResource(g) : NULL; n = r ? SizeofResource(g_h.toy, r) : 0;
	if (!p || !n) { g_h.log("petza port: there is no %s and none is carried inside this toy: every setting takes its built-in default", g_ini); return; }
	strcpy_s(dir, g_ini); if ((s = strrchr(dir, '\\')) != NULL) { *s = 0; CreateDirectoryA(dir, NULL); }
	h = CreateFileA(g_ini, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) { g_h.log("petza port: %s could not be made (%lu): every setting takes its built-in default", g_ini, GetLastError()); return; }
	ok = WriteFile(h, p, n, &wrote, NULL) && wrote == n;
	CloseHandle(h);
	g_h.log(ok ? "petza port: its settings file was made: %s; edit it and restart the game to change a setting" : "petza port: %s could not be written whole: a setting it lacks takes its built-in default", g_ini);
}

static bool ini_choice(const char *key, int lo, int hi, int *v)
{
	char t[40], *end; long n;
	GetPrivateProfileStringA(SECTION, key, "default", t, sizeof(t), g_ini);
	if (!t[0] || _stricmp(t, "default") == 0) return false;
	n = strtol(t, &end, 10);
	if (end == t || *end || n < lo || n > hi) { g_h.log("petza port: %s=%s in %s is neither default nor %d to %d: default is used", key, t, g_ini, lo, hi); return false; }
	*v = (int)n;
	return true;
}

static int chosen(const char *key, int lo, int hi, const char *petzas, int dflt)
{
	int v;
	if (ini_choice(key, lo, hi, &v)) return v;
	if (g_override && petza_saved(petzas, &v) && v >= lo && v <= hi) { if (v != dflt) g_h.log("petza port: %s: PetzA's saved choice (%d)", key, v); return v; }
	return dflt;
}
static void save_number(const char *key, int v) { char t[16]; _snprintf(t, sizeof(t), "%d", v); save(key, t); }

static const void *carried(const char *name, const char *type, DWORD *n)
{
	HRSRC r = FindResourceA(g_h.toy, name, type); HGLOBAL g = r ? LoadResource(g_h.toy, r) : NULL; const void *p = g ? LockResource(g) : NULL;
	*n = p ? SizeofResource(g_h.toy, r) : 0;
	return *n ? p : NULL;
}

static bool petza_installed(const char *name, char *out, DWORD cap)
{
	HKEY k; DWORD t = 0, n = cap - 1; bool ok;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, g_petzaKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
	memset(out, 0, cap);
	ok = RegQueryValueExA(k, name, NULL, &t, (BYTE *)out, &n) == ERROR_SUCCESS && t == REG_SZ && out[0];
	RegCloseKey(k);
	return ok;
}

static void help(HWND from, int context)
{
	char f[MAX_PATH], cmd[2 * MAX_PATH + 40], win[MAX_PATH]; const void *p; DWORD n, wrote = 0; HANDLE h; STARTUPINFOA si; PROCESS_INFORMATION pi; WIN32_FILE_ATTRIBUTE_DATA a;
	p = carried("PetzAHelp", "CHM", &n);
	_snprintf(f, sizeof(f) - 1, "%s\\Resource\\Memoryz", g_gameDir); f[sizeof(f) - 1] = 0; CreateDirectoryA(f, NULL);
	strcat_s(f, "\\PetzAHelp.chm");
	if (p && !(GetFileAttributesExA(f, GetFileExInfoStandard, &a) && a.nFileSizeLow == n)) {
		h = CreateFileA(f, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (h == INVALID_HANDLE_VALUE || !WriteFile(h, p, n, &wrote, NULL) || wrote != n) g_h.log("petza port: help: %s could not be written (%lu)", f, GetLastError());
		if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
	}
	GetWindowsDirectoryA(win, sizeof(win));
	_snprintf(cmd, sizeof(cmd) - 1, "\"%s\\hh.exe\" \"%s::/%s.htm\"", win, f, context == PZHELP_SETTINGS ? "Settings" : context == PZHELP_PROFILES ? "Profiles" : "WelcometoPetzA"); cmd[sizeof(cmd) - 1] = 0;
	memset(&si, 0, sizeof(si)); si.cb = sizeof(si);
	if (g_h.run ? g_h.run(cmd) : CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) != 0) {
		if (!g_h.run) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
		g_h.log("petza port: help: %s", cmd);
		return;
	}
	g_h.log("petza port: help: %s: did not start (%lu)", cmd, GetLastError());
	petzawin_box(from, L"PetzA's help could not be opened.", PZW_MENU, MB_OK | MB_ICONEXCLAMATION);
}

static void icons(std::vector<PiImage> &list)
{
	static const struct { const char *name, *type; } OURS[] = { { "AdoptCntr", "PNG" }, { "BackYard", "PNG" }, { "Beach", "PNG" }, { "FamilyRoom", "PNG" }, { "familytree", "GIF" }, { "familytree2", "BMP" }, { "Knight", "PNG" }, { "OldWest", "PNG" } };
	char d[MAX_PATH + 40], f[2 * MAX_PATH + 40]; WIN32_FIND_DATAA fd; HANDLE h; size_t had = list.size();
	if (petza_installed("InstallPath", d, MAX_PATH)) {
		strcat_s(d, "\\Profile Icons");
		_snprintf(f, sizeof(f) - 1, "%s\\*.*", d); f[sizeof(f) - 1] = 0;
		if ((h = FindFirstFileA(f, &fd)) != INVALID_HANDLE_VALUE) {
			do {
				PiImage im; wchar_t w[2 * MAX_PATH + 40];
				if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
				_snprintf(f, sizeof(f) - 1, "%s\\%s", d, fd.cFileName); f[sizeof(f) - 1] = 0;
				if (MultiByteToWideChar(CP_ACP, 0, f, -1, w, 2 * MAX_PATH + 40) && pi_load_file(w, im)) list.push_back(im);
			} while (FindNextFileA(h, &fd));
			FindClose(h);
		}
	}
	if (list.size() > had) return;
	for (auto &o : OURS) { DWORD n; const void *p = carried(o.name, o.type, &n); PiImage im; if (p && pi_load_memory(p, n, im)) list.push_back(im); }
}

static int get(PzwSetting s)
{
	CamChoice c = camera_get(); int v;
	switch (s) {
	case PZS_SLIDERS_TOP: return g_h.slidersOnTop ? g_h.slidersOnTop(-1) : -1;
	case PZS_HIDE_NAV:    return g_parts ? petzaport_get(PPC_NAVBAR) : -1;
	case PZS_DIAPERS:     return g_parts ? petzaport_get(PPC_DIAPERS) : -1;
	case PZS_WALK:        return g_parts ? petzaport_get(PPC_WALK) : -1;
	case PZS_IRISES:      return g_h.irises ? g_h.irises(-1, NULL, 0) : -1;
	case PZS_CLOSET:      v = g_parts ? petzaport_get(PPC_CLOSET) : -1; return v >= PP_CLOSET_NORMAL && v <= PP_CLOSET_FASTEST ? PP_CLOSET_FASTEST - v : -1;
	case PZS_CAMERA:      return camera_on() ? c.format : -1;
	case PZS_PHOTO_NAMES: return camera_on() ? c.newNames ? 1 : 0 : -1;
	case PZS_TRANSPARENT: return camera_on() ? c.clear ? 1 : 0 : -1;
	case PZS_SPEED:       return g_parts ? petzaport_get(PPC_SPEED) : -1;
	default:              return -1;
	}
}
static bool set(PzwSetting s, int v, char *why, unsigned cap)
{
	CamChoice c = camera_get();
	if (cap) why[0] = 0;
	if (get(s) < 0) { _snprintf(why, cap - 1, "it can not be changed now"); why[cap - 1] = 0; return false; }
	switch (s) {
	case PZS_SLIDERS_TOP: g_h.slidersOnTop(v ? 1 : 0); save_number("brain_sliders_on_top", v ? 1 : 0); return true;
	case PZS_HIDE_NAV:    return petzaport_choose(PPC_NAVBAR, v, why, cap);
	case PZS_DIAPERS:     return petzaport_choose(PPC_DIAPERS, v, why, cap);
	case PZS_WALK:        return petzaport_choose(PPC_WALK, v, why, cap);
	case PZS_IRISES:      return g_h.irises(v ? 1 : 0, why, cap) == (v ? 1 : 0);
	case PZS_CLOSET:      return petzaport_choose(PPC_CLOSET, PP_CLOSET_FASTEST - v, why, cap);
	case PZS_SPEED:       return petzaport_choose(PPC_SPEED, v, why, cap);
	case PZS_CAMERA:      c.format = v; camera_set(c); save_number("camera_format", v); return true;
	case PZS_PHOTO_NAMES: c.newNames = v != 0; camera_set(c); save_number("photo_names", v ? 1 : 0); return true;
	case PZS_TRANSPARENT: c.clear = v != 0; camera_set(c); save_number("transparent_photos", v ? 1 : 0); return true;
	default:              return false;
	}
}
bool petzaport_module_reset_messages(char *why, unsigned cap)
{
	char k[200]; LONG r;
	_snprintf(k, sizeof(k) - 1, "%s\\DisableDialogs", g_petzaKey); k[sizeof(k) - 1] = 0;
	r = RegDeleteTreeA(HKEY_CURRENT_USER, k);
	if (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) return true;
	if (cap) { _snprintf(why, cap - 1, "PetzA's list of them could not be deleted (%ld)", r); why[cap - 1] = 0; }
	return false;
}
static void window(PpWindow w)
{
	switch (w) {
	case PPW_SPEED:    petzawin_speed(); break;
	case PPW_SETTINGS: petzawin_settings(); break;
	case PPW_PROFILES: profilewin_manage(); break;
	case PPW_HELP:     help(g_h.mainWindow(), PZHELP_WELCOME); break;
	case PPW_ABOUT:    petzawin_about(); break;
	}
}
static bool profiles_used(void) { return g_useProfiles; }
static bool use_profiles(bool on, char *, unsigned) { g_useProfiles = on; save_number("use_profiles", on ? 1 : 0); g_h.log("petza port: profiles are %s from the next start on", on ? "used" : "not used"); return true; }

static void start_windows(void)
{
	PzwEnv w; PwEnv p; wchar_t root[MAX_PATH];
	memset(&w, 0, sizeof(w)); w.inst = g_h.toy; w.owner = g_h.mainWindow; w.get = get; w.set = set; w.help = help; w.resetMessages = petzaport_module_reset_messages; w.log = g_h.log;
	g_windows = petzawin_init(w);
	g_profiles = g_windows && ini_on("profiles");
	if (!g_profiles) { g_h.log("petza port: profiles: switched off (profiles=0 in %s)", g_ini); return; }
	MultiByteToWideChar(CP_ACP, 0, g_gameDir, -1, root, MAX_PATH); root[MAX_PATH - 1] = 0;
	g_store.root = root; g_store.log = g_h.log; g_store.list.clear();
	memset(&p, 0, sizeof(p)); p.inst = g_h.toy; p.owner = g_h.mainWindow; p.store = &g_store; p.enabled = profiles_used; p.setEnabled = use_profiles; p.help = help; p.icons = icons; p.log = g_h.log;
	g_profiles = profilewin_init(p);
}

static void start_profiles(void)
{
	int i; std::string why;
	if (!g_profiles) return;
	g_useProfiles = chosen("use_profiles", 0, 1, "PVBABYZ-UseProfiles", 0) != 0;
	ps_load(g_store, g_useProfiles);
	g_h.log("petza port: profiles: %d there, %s", (int)g_store.list.size(), g_useProfiles ? "used: the player picks one" : "not used (Manage profiles... in the PetzA menu)");
	if (!g_useProfiles || g_store.list.empty()) return;
	i = g_h.pickProfile ? g_h.pickProfile() : profilewin_choose();
	if (i == -1) {
		g_h.log("petza port: profiles: the player quits");
		if (g_h.quit) { g_h.quit(); return; }
		TerminateProcess(GetCurrentProcess(), 0);
	}
	if (i < 0 || i >= (int)g_store.list.size()) { g_h.log("petza port: profiles: none was picked: the family in the game stays"); return; }
	if (ps_switch(g_store, i, why)) { g_h.log("petza port: profiles: \"%ls\" is in the game", g_store.list[(size_t)i].name.c_str()); return; }
	g_h.log("petza port: profiles: REFUSED: %s", why.c_str());
	petzawin_box(NULL, PZW_PROFILE_FAIL_1 L"Adopted Babyz" PZW_PROFILE_FAIL_2, PZW_MENU, MB_OK | MB_ICONERROR);
}

static void in_photo(std::vector<std::string> &names)
{
	PetzaPortBaby b[PP_BABIES_MAX]; int i, n = g_h.babies ? g_h.babies(b, PP_BABIES_MAX) : 0; const char *dlg = *(const char *const *)at(VA_Pp_DlgCell), *shl = *(const char *const *)at(VA_Pp_ShlCell);
	bool all = dlg && *(const int *)(dlg + PP_DLG_PHOTOTYPE) == 2; const void *one = shl ? *(void *const *)(shl + PP_SHL_PHOTOBABY) : NULL;
	for (i = 0; i < n; i++) if (all || b[i].sprite == one) names.push_back(b[i].name);
	if (names.empty() && n == 1) names.push_back(b[0].name);
}
static void start_camera(void)
{
	CamEnv e; char why[300]; CamChoice c;
	if (!ini_on("camera")) { g_h.log("petza port: camera: switched off (camera=0 in %s): photos are as in the original", g_ini); return; }
	memset(&e, 0, sizeof(e));
#define CAMS(field, Name) e.field.at = at(VA_Pp_##Name); e.field.va = VA_Pp_##Name; e.field.stock = EXPECT_Pp_##Name; e.field.len = sizeof(EXPECT_Pp_##Name)
	CAMS(fill, CamFill); CAMS(save, CamSave); CAMS(name, CamName); CAMS(pattern, CamPattern); CAMS(dialog, CamDialog);
#undef CAMS
	e.fillOff = PP_CAM_FILL_OFF; e.nameSteal = PP_CAM_NAME_STEAL; e.frameBack = at(VA_Pp_CamFrameBack); e.portBitmap = PP_PORT_BITMAP; e.portOrigin = PP_PORT_ORIGIN;
	e.gameDir = g_gameDir; e.who = in_photo; e.log = g_h.log;
	if (memcmp(at(VA_Pp_FillRect), EXPECT_Pp_FillRect, sizeof(EXPECT_Pp_FillRect)) || memcmp(at(VA_Pp_WriteDIB), EXPECT_Pp_WriteDIB, sizeof(EXPECT_Pp_WriteDIB))) { g_h.log("petza port: camera: REFUSED: what it calls is not the game's code as pinned: photos are as in the original"); return; }
	if (!camera_install(e, why, sizeof(why))) { g_h.log("petza port: camera: REFUSED, nothing is written: %s. Photos are as in the original", why); return; }
	c.format = chosen("camera_format", 0, 2, "CameraFormat", 0); c.newNames = chosen("photo_names", 0, 1, "UseNewPhotoNameFormat", 0) != 0; c.clear = chosen("transparent_photos", 0, 1, "TransparentPhotos-Babyz", 0) != 0;
	camera_set(c);
	g_h.log("petza port: camera: ON -- %s files, %s names, %s", c.format == 0 ? "bitmap" : c.format == 1 ? "GIF" : "PNG", c.newNames ? "the babies'" : "the game's own", c.clear ? "a see-through background" : "the usual background");
}

static void start_override(bool moduleOn)
{
	PoEnv e; char why[300], run[MAX_PATH] = "";
	g_override = moduleOn && ini_on("petza_override");
	if (!g_override && moduleOn) g_h.log("petza override: switched off (petza_override=0 in %s): a PetzA in Resource\\Toyz runs as it always did, with its own menu", g_ini);
	if (!g_override && !g_h.older) return;
	memset(&e, 0, sizeof(e));
	e.fn = at(VA_Pp_LoadInfo); e.stock = EXPECT_Pp_LoadInfo; e.len = sizeof(EXPECT_Pp_LoadInfo); e.steal = PP_LOADINFO_STEAL; e.gameDir = g_gameDir; e.log = g_h.log; e.older = g_h.older; e.letPetza = !g_override;
	g_gate = petzaoff_install(e, why, sizeof(why)); g_off = g_gate && g_override;
	if (g_h.older) g_h.log(g_gate ? "old toys: ON -- a Babystepz.toy, Memoryz.toy, !Planner.toy or babybookwindow.toy that is still in Resource\\Toyz is not started: this toy has all of them" : "old toys: REFUSED, nothing is written: %s. One that is still in Resource\\Toyz starts beside this toy: take it out", why);
	if (!g_override) return;
	if (g_off) g_h.log("petza override: ON -- the game's toy loader (%08X) goes past PetzA's file: it may lie in Resource\\Toyz, and it never starts (petza_override=0 lets it)", VA_Pp_LoadInfo);
	else g_h.log("petza override: REFUSED, nothing is written: %s. A PetzA in Resource\\Toyz runs, with its own menu", why);
	if (petzaoff_running(run, sizeof(run))) g_h.log("petza override: too late for %s, which the game loaded before this toy: PetzA runs, and its name has to come after \"!Babystepz\"", run);
}

static void start_petzacheck(void)
{
	PcEnv e; char exe[MAX_PATH], toyz[2 * MAX_PATH], why[300]; PcResult r;
	if (g_off) { g_h.log("petza check: not needed: PetzA does not run, so nothing asks about this Babyz.exe's version"); return; }
	memset(&e, 0, sizeof(e));
	GetModuleFileNameA(NULL, exe, sizeof(exe));
	_snprintf(toyz, sizeof(toyz) - 1, "%s\\Resource\\Toyz", g_gameDir); toyz[sizeof(toyz) - 1] = 0;
	e.mode = ini_int("petza_exe_check_bypass", 1); e.exe = exe; e.toyDir = toyz; e.root = HKEY_CURRENT_USER; e.key = g_petzaKey;
	e.textMd5 = PP_TEXT_MD5; e.textSize = PP_TEXT_SIZE; e.known = PP_PETZA_MD5; e.nKnown = 2; e.log = g_h.log;
	__try { r = petzacheck_run(e, why, sizeof(why)); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_h.log("petza check: exception 0x%08X; PetzA checks the exe itself", GetExceptionCode()); return; }
	switch (r) {
	case PC_OFF:         g_h.log("petza check: switched off (petza_exe_check_bypass=0 in %s): PetzA checks the exe itself", g_ini); break;
	case PC_NO_PETZA:    g_h.log("petza check: no PetzA*.toy in %s: nothing to do", toyz); break;
	case PC_KNOWN:       g_h.log("petza check: PetzA has noted this Babyz.exe already: it starts without its \"invalid version\" window"); break;
	case PC_STOCK:       g_h.log("petza check: this Babyz.exe is one PetzA accepts by itself: nothing is written"); break;
	case PC_NOTED:       break;
	case PC_CODE_EDITED: g_h.log("petza check: this Babyz.exe's CODE is not the stock game's, so nothing is written and PetzA shows its \"invalid version\" window (its patches could land in the wrong place); petza_exe_check_bypass=2 in %s lets it start without asking", g_ini); break;
	default:             g_h.log("petza check: could not decide (%s): PetzA checks the exe itself", why); break;
	}
}

static bool petza_loaded(char *file, unsigned cap) { return petzaoff_running(file, cap); }

static void start_conflicts(void)
{
	CfEnv e;
	memset(&e, 0, sizeof(e));
	e.quiet = !ini_on("petza_notice");
	if (e.quiet) g_h.log("other mods: no messages (petza_notice=0 in %s)", g_ini);
	strcpy_s(e.gameDir, g_gameDir); e.findMain = g_h.mainWindow; e.ready = scene_shows; e.log = g_h.log;
	if (g_override) e.petzaRuns = petza_loaded;
	conflicts_start(e);
}

static HWND area_window(void)
{
	const char *g = *(const char *const *)at(VA_Pp_ShlCell); HWND w = g ? *(const HWND *)(g + PP_SHL_AREAWND) : NULL;
	return w && IsWindow(w) ? w : NULL;
}
static bool max_rest_ok(void)
{
	static const struct { unsigned va, len; } ours[] = { { VA_Pp_MaxWidth, sizeof(EXPECT_Pp_MaxWidth) }, { VA_Pp_MaxHeight, sizeof(EXPECT_Pp_MaxHeight) } };
	unsigned i, k;
	for (i = 0; i < sizeof(EXPECT_Pp_MaxWhole); i++) {
		bool in = false;
		for (k = 0; k < 2; k++) if (VA_Pp_MaxWhole + i - ours[k].va < ours[k].len) in = true;
		if (!in && at(VA_Pp_MaxWhole)[i] != EXPECT_Pp_MaxWhole[i]) { g_h.log("  FAIL  Area::GetMaxWindowSize was changed at %08X", VA_Pp_MaxWhole + i); return false; }
	}
	return true;
}
static bool start_big(void)
{
	BsEnv e; char why[300] = "Area::GetMaxWindowSize is not the game's own";
	if (!ini_on("larger_playscenes")) { g_h.log("playscene size: switched off (larger_playscenes=0 in %s): every playscene is held to 1024x768", g_ini); return false; }
	memset(&e, 0, sizeof(e));
#define BSS(id, text, Name) e.site[id].name = text; e.site[id].at = at(VA_Pp_##Name); e.site[id].va = VA_Pp_##Name; e.site[id].stock = EXPECT_Pp_##Name; e.site[id].len = sizeof(EXPECT_Pp_##Name)
	BSS(BSS_WIDTH, "GetMaxWindowSize, the width", MaxWidth);
	BSS(BSS_HEIGHT, "GetMaxWindowSize, the height", MaxHeight); BSS(BSS_MOVE, "RealGoToArea's MoveMyWindow", GoMove);
#undef BSS
	e.thisDisp = -(int)PP_MAX_THIS; e.stockW = PP_STOCK_W; e.stockH = PP_STOCK_H;
	e.mapOff = PP_AREA_MAP; e.mapVtable = at(VA_Pp_MapTable); e.mapRows = PP_MAP_ROWS; e.mapCols = PP_MAP_COLS; e.mapScale = PP_MAP_SCALE;
	e.stage = (char *const *)at(VA_Pp_StageCell); e.stagePort = PP_STAGE_PORT; e.portW = PP_PORT_W; e.portH = PP_PORT_H;
	e.slotMax = PP_SLOT_MAX; e.slotMove = PP_SLOT_MOVE; e.slotOrigin = PP_SLOT_ORIGIN; e.slotLoadLoc = PP_SLOT_LOADLOC;
	e.loc = (int *)at(VA_Pp_AreaLoc); e.locName = (const char *)at(VA_Pp_AreaLocName); e.window = area_window; e.sceneName = scene_now; e.log = g_h.log;
	e.crop = g_h.sceneCrop; e.view = g_h.sceneView; e.startStock = ini_on("start_1024x768");
	if (!max_rest_ok() || !bigscenes_install(e, why, sizeof(why))) { g_h.log("playscene size: REFUSED, nothing is written: %s. Every playscene is held to 1024x768", why); return false; }
	g_h.log("playscene size: ON -- the window may be as large as each playscene's picture and surface map (1024x768 stays 1024x768)");
	return true;
}

static int babies_now(PpBaby *out, int cap)
{
	PetzaPortBaby b[PP_BABIES_MAX]; int i, n = g_h.babies ? g_h.babies(b, cap < (int)PP_BABIES_MAX ? cap : (int)PP_BABIES_MAX) : 0;
	for (i = 0; i < n; i++) { out[i].id = b[i].id; out[i].sprite = b[i].sprite; strcpy_s(out[i].name, b[i].name); }
	return n < 0 ? 0 : n;
}
static bool start_parts(void)
{
	static PpEnv e; char why[400], v[40]; int n, live; bool petzas = !g_override;
	memset(&e, 0, sizeof(e));
	e.sound = ini_on("sound_lockup_fix"); e.caps = ini_on("unlimited_babies"); e.scenes = ini_on("extra_playscenes_fix"); e.cd = ini_on("start_without_cd");
	e.menuScenes = ini_on("playscenes_menu"); e.menuSpeed = ini_on("game_speed_menu"); e.setCloset = ini_on("closet_speed_menu");
	e.setNav = ini_on("hide_nav_menu"); e.setWalk = ini_on("stop_walking_menu");
	e.menuSliders = ini_on("sliders_menu"); e.menuSettings = ini_on("settings_menu"); e.menuProfiles = g_profiles;
	GetPrivateProfileStringA(SECTION, "closet_speed", "default", v, sizeof(v), g_ini);
	e.closet = !_stricmp(v, "normal") ? PP_CLOSET_NORMAL : !_stricmp(v, "faster") ? PP_CLOSET_FASTER : !_stricmp(v, "fastest") ? PP_CLOSET_FASTEST : -1;
	if (e.closet < 0 && _stricmp(v, "default") != 0) g_h.log("petza port: closet_speed=%s in %s is none of normal, faster, fastest, default: default is used", v, g_ini);
	if (e.closet < 0 && !petzas && petza_saved("PVBABYZClosetSpeed", &n) && (n == 0 || n == 1)) { e.closet = n == 0 ? PP_CLOSET_FASTEST : PP_CLOSET_FASTER; g_h.log("petza port: closet arrows: PetzA's saved choice (%s)", n == 0 ? "fastest" : "faster"); }
	if (ini_choice("game_speed_ms", PP_SPEED_MIN, PP_SPEED_MAX, &n)) e.speedMs = (unsigned)n;
	else if (!petzas && petza_saved("PVBABYZ-GameSpeed", &n) && n >= PP_SPEED_MIN && n <= PP_SPEED_MAX && n != PP_SPEED_STOCK) { e.speedMs = (unsigned)n; g_h.log("petza port: game speed: PetzA's saved choice (%d ms)", n); }
	if (ini_choice("hide_nav_bar", 0, 1, &n)) e.hideNav = n != 0;
	else if (!petzas && petza_saved("ShowNavigation", &n) && !n) { e.hideNav = true; g_h.log("petza port: the navigation bar: PetzA's saved choice (hidden)"); }
	if (ini_choice("stop_walking", 0, 1, &n)) e.stopWalk = n != 0;
	else if (!petzas && petza_saved("StopWalking", &n) && n) { e.stopWalk = true; g_h.log("petza port: walking: PetzA's saved choice (stopped)"); }
	if (!called_ok()) { g_h.log("petza port: what it calls is not the game's code as pinned (above): no playscenes, game speed or navigation bar; the rest goes on"); e.menuScenes = e.menuSpeed = e.setNav = e.hideNav = false; e.speedMs = 0; }
#define PPS(id, text, Name) e.site[id].name = text; e.site[id].at = at(VA_Pp_##Name); e.site[id].va = VA_Pp_##Name; e.site[id].stock = EXPECT_Pp_##Name; e.site[id].len = sizeof(EXPECT_Pp_##Name)
	PPS(PPS_SOUND, "the sound lock let go", SoundExit); PPS(PPS_CAP_DIALOG, "3 babies: Grandma's dialog", CapDialog); PPS(PPS_CAP_TRIM, "3 babies: the start", CapTrim);
	PPS(PPS_SCENES, "playscenes it does not know", Scenes); PPS(PPS_NAV_DRAW, "navigation bar: Draw", NavDraw); PPS(PPS_NAV_UPDATE, "navigation bar: RunUpdate", NavUpdate);
	PPS(PPS_NAV_CLICKS, "navigation bar: RunClicks", NavClicks); PPS(PPS_WALK, "stand up to walk", WalkFilter); PPS(PPS_CD, "the question for the Babyz CD", CdCheck);
#undef PPS
	e.closetNext = at(VA_Pp_ClosetNext); e.closetFirst = at(VA_Pp_ClosetFirst); e.closetStock = EXPECT_Pp_ClosetNext; e.closetLen = sizeof(EXPECT_Pp_ClosetNext);
	e.closetOff = PP_CLOSET_OFF; e.closetFrames = PP_CLOSET_FRAMES;
	e.soundCs = (CRITICAL_SECTION *)at(VA_Pp_SoundCs); e.closeHandleCell = (void **)at(VA_Pp_CloseHandleCell); e.soundCallOff = VA_Pp_SoundCall - VA_Pp_SoundExit;
	e.setTimerCell = (void **)at(VA_Pp_SetTimerCell); e.frameTimerId = PP_FRAME_TIMER;
	e.findMain = g_h.mainWindow; e.sceneNow = scene_now; e.sceneGo = scene_go; e.setSpeed = set_speed; e.redraw = redraw;
	e.petzaHere = petza_runs; e.save = save; e.warn = warn; e.log = g_h.log;
	if (ini_on("diapers_menu")) e.diapers = diapers;
	e.babies = babies_now; e.babySliders = g_h.babySliders; e.sliders = g_h.brainSliders;
	if (g_windows) e.window = window;
	_snprintf(e.areaDir, sizeof(e.areaDir) - 1, "%s\\Resource\\Area", g_gameDir); e.areaDir[sizeof(e.areaDir) - 1] = 0;
	if (!petzaport_init(e, why, sizeof(why))) { g_h.log("petza port: REFUSED, nothing is written: %s", why); return false; }
	live = petzaport_fixes();
	petzaport_choices_at_load();
	petzaport_arm();
	g_h.log("petza port: %d of its 5 fixes live; saved choices (closet_speed=%s, game_speed_ms=%u, hide_nav_bar=%d, stop_walking=%d) are applied at load, the speed when the game starts its frame timer%s; the menu's playscenes %s, sliders %s, game speed %s, settings %s, profiles %s; can be set: closet arrows %s, navigation bar %s, walking %s",
	        live, v, e.speedMs, e.hideNav ? 1 : 0, e.stopWalk ? 1 : 0, petzas ? ", and again 2 s after the first playscene shows if PetzA runs" : "", e.menuScenes ? "on" : "off", e.menuSliders ? "on" : "off", e.menuSpeed ? "on" : "off", e.menuSettings ? "on" : "off", e.menuProfiles ? "on" : "off",
	        e.setCloset ? "yes" : "no", e.setNav ? "yes" : "no", e.setWalk ? "yes" : "no");
	return true;
}

static void start_those(void)
{
	start_windows();
	start_profiles();
	start_camera();
}
static void start_guarded(void)
{
	__try { start_those(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_h.log("petza port: exception 0x%08X while starting PetzA's windows, profiles or camera", GetExceptionCode()); }
}

bool petzaport_install(const PetzaPortHost &host)
{
	if (g_on) return true;
	if (!host.toy || !host.exe || !host.gameDir || !host.iniPath || !host.mainWindow || !host.log) { if (host.log) host.log("petza port: the host did not give everything it needs: the module is off"); return false; }
	g_h = host;
	strcpy_s(g_ini, host.iniPath); strcpy_s(g_gameDir, host.gameDir); if (host.petzaKey) g_petzaKey = host.petzaKey;
	ensure_ini();
	if (!ini_on("petzaport")) { g_h.log("petza port: switched off as a whole (petzaport=0 in %s)", g_ini); start_override(false); return false; }
	g_on = true;
	g_petzaLoaded = -1;
	start_override(true);
	start_petzacheck();
	start_conflicts();
	__try { g_big = start_big(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_h.log("playscene size: exception 0x%08X while starting: off", GetExceptionCode()); bigscenes_stop(); g_big = false; }
	if (g_off && !petzaoff_running(NULL, 0)) start_guarded();
	__try { g_parts = start_parts(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_h.log("petza port: exception 0x%08X while starting; its menu items are off", GetExceptionCode()); g_parts = false; }
	return true;
}

void petzaport_module_recrop(void *area, bool whole) { if (g_big) bigscenes_refit(area, whole); }
void petzaport_module_verify(const char *pass)
{
	bool ok = false; long left = 0, no = 0;
	if (!g_on) return;
	g_h.log("--- verify PetzA port (%s) ---", pass);
	__try {
		ok = called_ok();
		if (g_gate) ok = petzaoff_verify() && ok;
		if (camera_on()) ok = camera_verify() && ok;
		if (g_big) { ok = max_rest_ok() && ok; ok = bigscenes_verify() && ok; }
		if (g_parts) { ok = ::petzaport_verify() && ok; pp_sound_counts(&left, &no); g_h.log("  streamed sounds that ended and let go of the sound lock: %ld (%ld without holding it)", left, no); }
	} __except (EXCEPTION_EXECUTE_HANDLER) { g_h.log("exception 0x%08X during PetzA port verify (%s)", GetExceptionCode(), pass); ok = false; }
	g_h.log("--- verdict PetzA port (%s): %s ---", pass, ok ? "ALL CHECKS PASSED" : "A CHECK FAILED");
}

const char *petzaport_module_caption(void)
{
	if (g_petzaLoaded < 0) {
		g_petzaLoaded = petzaoff_running(NULL, 0) ? 1 : 0;
		if (g_parts) g_h.log(g_petzaLoaded ? "petza port: PetzA runs: the \"PetzA\" menu is its own" : "petza port: PetzA does not run: the \"PetzA\" menu is this toy's");
		if (!g_petzaLoaded && g_h.slidersOnTop && g_h.slidersOnTop(-1) >= 0) { int v = chosen("brain_sliders_on_top", 0, 1, "BrainSlidersOnTop", -1); if (v >= 0) g_h.slidersOnTop(v); }
	}
	return g_parts && !g_petzaLoaded ? "PetzA" : NULL;
}
bool petzaport_module_has_menu(void)       { return g_parts && g_petzaLoaded == 0; }
void petzaport_module_join(HMENU popup)    { if (g_parts && g_petzaLoaded == 0) petzaport_menu_join(popup); }
void petzaport_module_popup(HMENU opening) { if (g_parts) petzaport_menu_popup(opening); }
bool petzaport_module_command(UINT id)     { return g_parts && petzaport_command(id); }
bool petzaport_module_speed(bool open)
{
	if (!g_parts || !g_windows || petza_runs() || petzaport_get(PPC_SPEED) < 0) return false;
	return !open || petzaport_command(PP_ID_SPEED);
}

bool petzaport_module_photo_keys(void) { return g_on && ini_on("petza_photo_keys") && !petza_runs(); }

static int *field(PetzaPortSettings &s, PzwSetting k)
{
	switch (k) {
	case PZS_SLIDERS_TOP: return &s.slidersTop;  case PZS_HIDE_NAV:    return &s.hideNav;    case PZS_DIAPERS: return &s.diapers;     case PZS_WALK:  return &s.stopWalking;
	case PZS_CLOSET:      return &s.closet;      case PZS_CAMERA:      return &s.camera;     case PZS_PHOTO_NAMES: return &s.photoNames;
	case PZS_TRANSPARENT: return &s.transparent; case PZS_SPEED:       return &s.speedMs;    default: return NULL;
	}
}
bool petzaport_module_get(PetzaPortSettings *s)
{
	int k, *f;
	if (!g_parts || petza_runs()) return false;
	for (k = 0; k < PZS_COUNT; k++) if ((f = field(*s, (PzwSetting)k)) != NULL) *f = get((PzwSetting)k);
	s->profiles = g_profiles ? g_useProfiles ? 1 : 0 : -1;
	return true;
}

bool petzaport_module_set(const PetzaPortSettings &was, const PetzaPortSettings &now, char *why, unsigned cap)
{
	static const struct { const char *what; PzwSetting s; } ALL[] = {
		{ "Hide the navigation bar", PZS_HIDE_NAV }, { "Stop babyz walking", PZS_WALK }, { "Diapers can't be soiled", PZS_DIAPERS }, { "Closet speed", PZS_CLOSET },
		{ "Brainsliders always on top", PZS_SLIDERS_TOP }, { "Camera picture format", PZS_CAMERA }, { "New photo name format", PZS_PHOTO_NAMES }, { "Transparent photos", PZS_TRANSPARENT },
		{ "Game speed", PZS_SPEED } };
	bool ok = true; char w[400]; size_t n; PetzaPortSettings a = was, b = now;
	if (cap) why[0] = 0;
	if (!g_parts) { strncpy(why, "the PetzA port is off", cap - 1); why[cap - 1] = 0; return false; }
	for (auto &x : ALL) {
		int v = *field(b, x.s);
		if (v == *field(a, x.s) || v < 0) continue;
		w[0] = 0;
		if (set(x.s, v, w, sizeof(w))) continue;
		ok = false; n = strlen(why);
		_snprintf(why + n, cap - n - 1, "%s%s: %s", n ? "\n" : "", x.what, w); why[cap - 1] = 0;
		g_h.log("petza port: %s: REFUSED: %s", x.what, w);
	}
	if (g_profiles && now.profiles >= 0 && now.profiles != was.profiles) use_profiles(now.profiles != 0, w, sizeof(w));
	return ok;
}

const char *petzaport_drive_name(int i)
{
	static const wchar_t *const N[9] = { PZW_BRAIN_0, PZW_BRAIN_1, PZW_BRAIN_2, PZW_BRAIN_3, PZW_BRAIN_4, PZW_BRAIN_5, PZW_BRAIN_6, PZW_BRAIN_7, PZW_BRAIN_8 };
	static char n[9][24]; int k;
	if (i < 0 || i >= 9) return NULL;
	for (k = 0; N[i][k] && k < 23; k++) n[i][k] = (char)N[i][k];
	n[i][k] = 0;
	return n[i];
}

void petzaport_module_stop(void)
{
	conflicts_stop();
	if (g_parts) petzaport_stop();
	camera_stop(); petzawin_stop(); pi_stop();
	bigscenes_stop();
	petzaoff_stop();
	g_on = g_parts = g_big = g_override = g_gate = g_off = g_windows = g_profiles = g_useProfiles = false; g_petzaLoaded = -1; g_store.list.clear();
}
