#define NOMINMAX
#include "softrender.h"
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <RmlUi/Core.h>
#include <string>
#include <vector>
#include "skinz_addrs.h"
#include "softrender_wic.inl"

unsigned char *g_bzBase = NULL;

static char g_gameDir[MAX_PATH], g_logPath[MAX_PATH], g_resDir[MAX_PATH];
static LONG g_initDone = 0;
static bool g_isBabyz = false;
static bool g_skinzOff = false;

static void vlog_to(const char *path, const char *fmt, va_list ap)
{
	char buf[4096], line[4200]; int n; SYSTEMTIME st; HANDLE h; DWORD wr;
	n = _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
	if (n < 0) n = sizeof(buf) - 1; buf[n] = 0;
	GetLocalTime(&st);
	n = _snprintf(line, sizeof(line) - 1, "%02d:%02d:%02d.%03d  %s\r\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
	if (n < 0) n = 0;
	h = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return;
	SetFilePointer(h, 0, NULL, FILE_END); WriteFile(h, line, (DWORD)n, &wr, NULL); CloseHandle(h);
}

static void logf(const char *fmt, ...)
{
	va_list ap; va_start(ap, fmt); vlog_to(g_logPath, fmt, ap); va_end(ap);
}

static void init_paths(void)
{
	char exe[MAX_PATH]; char *p;
	GetModuleFileNameA(NULL, exe, sizeof(exe));
	strcpy_s(g_gameDir, exe);
	p = strrchr(g_gameDir, '\\'); if (p) *p = 0;
	_snprintf(g_logPath, sizeof(g_logPath) - 1, "%s\\SkinzLog.txt", g_gameDir);
	_snprintf(g_resDir, sizeof(g_resDir) - 1, "%s\\Resource\\Skinz", g_gameDir);
	p = strrchr(exe, '\\'); p = p ? p + 1 : exe;
	g_isBabyz = _stricmp(p, "Babyz.exe") == 0;
}

static bool flag_file(const char *name)
{
	char path[MAX_PATH]; _snprintf(path, sizeof(path) - 1, "%s\\%s", g_resDir, name);
	return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

static std::string slurp(const std::string &path)
{
	HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return std::string();
	DWORD sz = GetFileSize(h, NULL), rd = 0; std::string s(sz, '\0');
	if (sz) ReadFile(h, &s[0], sz, &rd, NULL);
	CloseHandle(h); s.resize(rd); return s;
}

static int region_readable(const void *p, size_t len)
{
	MEMORY_BASIC_INFORMATION mbi; const char *s = (const char *)p, *e = s + len;
	if (!p) return 0;
	while (s < e) {
		if (!VirtualQuery(s, &mbi, sizeof(mbi))) return 0;
		if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
		s = (const char *)mbi.BaseAddress + mbi.RegionSize;
	}
	return 1;
}

#include "census.h"
#include "timing.h"

enum { SS = 2 };

struct Sys : Rml::SystemInterface {
	LARGE_INTEGER f0, t0;
	Sys() { QueryPerformanceFrequency(&f0); QueryPerformanceCounter(&t0); }
	double GetElapsedTime() override { LARGE_INTEGER t; QueryPerformanceCounter(&t); return double(t.QuadPart - t0.QuadPart) / f0.QuadPart; }
	bool LogMessage(Rml::Log::Type t, const Rml::String &m) override
	{
		if (t <= Rml::Log::LT_WARNING) logf("[rml %s] %s", t == Rml::Log::LT_WARNING ? "warn" : "ERROR", m.c_str());
		return true;
	}
};
static Sys *g_sys = NULL;
static bool g_rmlUp = false;

struct Files : Rml::FileInterface {
	Rml::FileHandle Open(const Rml::String &path) override { return (Rml::FileHandle)fopen(rooted(path).c_str(), "rb"); }
	void Close(Rml::FileHandle f) override { fclose((FILE *)f); }
	size_t Read(void *b, size_t n, Rml::FileHandle f) override { return fread(b, 1, n, (FILE *)f); }
	bool Seek(Rml::FileHandle f, long off, int origin) override { return fseek((FILE *)f, off, origin) == 0; }
	size_t Tell(Rml::FileHandle f) override { return (size_t)ftell((FILE *)f); }
};
static Files g_files;

static bool rml_up(void)
{
	if (g_rmlUp) return true;
	g_sys = new Sys;
	Rml::SetSystemInterface(g_sys);
	g_fileRoot = g_resDir; for (char &c : g_fileRoot) if (c == '\\') c = '/';
	Rml::SetFileInterface(&g_files);
	if (!Rml::Initialise()) { logf("Rml::Initialise FAILED"); return false; }
	char win[MAX_PATH]; GetWindowsDirectoryA(win, sizeof(win));
	const char *faces[] = {"segoeui.ttf", "segoeuib.ttf", "segoeuii.ttf", "segoeuiz.ttf"};
	int ok = 0;
	for (const char *f : faces) { std::string p = std::string(win) + "\\Fonts\\" + f; ok += Rml::LoadFontFace(p) ? 1 : 0; }
	std::string sym = std::string(win) + "\\Fonts\\seguisym.ttf";
	Rml::LoadFontFace(sym, true); Rml::LoadFontFace(sym);
	std::string emj = std::string(win) + "\\Fonts\\seguiemj.ttf";
	const bool emoji = Rml::LoadFontFace(emj, true);
	logf("RmlUi %s up; %d/4 Segoe UI faces loaded; colour emoji %s", Rml::GetVersion().c_str(), ok, emoji ? "loaded" : "MISSING");
	g_rmlUp = true;
	return true;
}

#include "glass.h"
#include "menuskin.h"
#include "ctlskin.h"

enum { POLL_MS = 500, SAY_POLLS = 20 };
static const char *const NO_BABYSTEPZ = "!Babystepz.toy is not loaded: Skinz does nothing. Skinz draws Babystepz's menus and dialogs, and its skin is "
                                        "chosen in Babystepz's Settings; put !Babystepz.toy in Resource\\Toyz beside Skinz.toy.";

static bool babystepz_here(void) { return GetModuleHandleA("!Babystepz.toy") || GetModuleHandleA("Babystepz.toy"); }

static WNDPROC g_gameProc = NULL;
static int g_cmdLogs = 0;
static UINT_PTR g_pollTimer = 0;

static bool game_subclass_own(HWND h, UINT m, WPARAM w, LPARAM l, LRESULT *r)
{
	switch (m) {
	case MSG_UAHDRAWMENU: case MSG_UAHDRAWMENUITEM: return menubar_msg(h, m, l, r);
	case WM_COMMAND:
		if (g_cmdLogs < 64) { g_cmdLogs++; logf("[game] WM_COMMAND id=0x%04X (%u) notify=%u", LOWORD(w), LOWORD(w), HIWORD(w)); }
		break;
	case WM_DESTROY:
		menu_stop();
		ctl_stop();
		glass_stop();
		census_summary();
		timing_stop();
		break;
	}
	return false;
}

static LRESULT CALLBACK game_subclass(HWND h, UINT m, WPARAM w, LPARAM l)
{
	{
		SkScope t(SK_MSG);
		LRESULT r = 0;
		if (game_subclass_own(h, m, w, l, &r)) return r;
	}
	const LRESULT r = CallWindowProcA(g_gameProc, h, m, w, l);
	if (m == WM_NCPAINT || m == WM_NCACTIVATE) { SkScope t(SK_MSG); menubar_line(h); }
	return r;
}

static void attach_game_window(HWND hw, const char *how)
{
	if (g_skinzOff) return;
	char cls[64] = {0}, title[128] = {0};
	GetClassNameA(hw, cls, sizeof(cls)); GetWindowTextA(hw, title, sizeof(title));
	RECT rc; GetClientRect(hw, &rc);
	logf("[game] window 0x%08X via %s: class '%s' title '%s' client %ldx%ld", (unsigned)(UINT_PTR)hw, how, cls, title, rc.right, rc.bottom);
	g_gameProc = (WNDPROC)SetWindowLongPtrA(hw, GWLP_WNDPROC, (LONG_PTR)game_subclass);
	logf("[game] subclassed (previous wndproc 0x%08X)", (unsigned)(UINT_PTR)g_gameProc);
	timing_start(hw);
	census_game_window(hw);
	glass_start(hw);
	ctl_start();
	menu_start(hw);
}

static HWND find_game_window(void)
{
	HWND a = NULL, b = NULL;
	if (!g_isBabyz) return NULL;
	__try {
		unsigned char *shl = *(unsigned char **)BZ(VA_g_ShlGlobals);
		if (shl && region_readable(shl + OFF_Shl_hwnd, sizeof(HWND))) a = *(HWND *)(shl + OFF_Shl_hwnd);
		HDC dc = *(HDC *)BZ(VA_theirScreenDC);
		if (dc) b = WindowFromDC(dc);
	} __except (EXCEPTION_EXECUTE_HANDLER) { logf("[game] exception reading engine globals"); }
	if (a || b) logf("[game] candidates: ShlGlobals+0x7f0=0x%08X (IsWindow %d)  WindowFromDC(theirScreenDC)=0x%08X (IsWindow %d)",
	                 (unsigned)(UINT_PTR)a, a && IsWindow(a), (unsigned)(UINT_PTR)b, b && IsWindow(b));
	if (a && IsWindow(a)) return a;
	if (b && IsWindow(b)) return b;
	return NULL;
}

static void CALLBACK poll_timer(HWND, UINT, UINT_PTR id, DWORD)
{
	SkScope t(SK_TIMER);
	static int polls = 0, without = 0;
	if (!babystepz_here()) { if (++without == SAY_POLLS) logf("%s", NO_BABYSTEPZ); return; }
	HWND hw = find_game_window();
	polls++;
	if (hw) { KillTimer(NULL, id); g_pollTimer = 0; attach_game_window(hw, "engine globals"); }
	else if (polls == 1 || polls % 20 == 0) logf("[game] window not found yet (poll %d)", polls);
}

static void skinz_init(const char *trigger)
{
	if (InterlockedExchange(&g_initDone, 1) != 0) return;
	logf("");
	logf("=== Skinz -- triggered from %s (%s) ===", trigger, g_isBabyz ? "inside Babyz" : "test host");
	if (flag_file("_SkinzOff")) {
		g_skinzOff = true;
		logf("Skinz is OFF (flag _SkinzOff): no game-window subclass, no window-event hooks, no glass, no menu skin, no census");
		return;
	}
	census_start();
	if (g_isBabyz) g_pollTimer = SetTimer(NULL, 0, POLL_MS, poll_timer);
}

static void skinz_init_guarded(const char *trigger)
{
	__try { skinz_init(trigger); }
	__except (EXCEPTION_EXECUTE_HANDLER) { logf("exception 0x%08X during init (%s)", GetExceptionCode(), trigger); }
}

extern "C" {
__declspec(dllexport) int GetDLLVersion(void) { skinz_init_guarded("GetDLLVersion"); return BABYZ_DLL_VERSION; }
__declspec(dllexport) void GetLoadInfo(void) { skinz_init_guarded("GetLoadInfo"); }
__declspec(dllexport) void SkinzAttach(HWND hw) { skinz_init_guarded("SkinzAttach"); if (!babystepz_here()) logf("%s", NO_BABYSTEPZ); else if (hw && IsWindow(hw)) attach_game_window(hw, "SkinzAttach"); }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
	if (reason == DLL_PROCESS_ATTACH) {
		HMODULE pin;
		DisableThreadLibraryCalls(inst);
		init_paths();
		g_bzBase = (unsigned char *)GetModuleHandleA(NULL);
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&g_bzBase, &pin);
		logf("");
		logf("--- Skinz.toy attached --- built " __DATE__ " " __TIME__ " --- resources: %s", g_resDir);
	}
	return TRUE;
}
