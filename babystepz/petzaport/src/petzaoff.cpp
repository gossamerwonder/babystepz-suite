#include "petzaoff.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <tlhelp32.h>

#define MIN_SIZE (400u * 1024u)

typedef void (__cdecl *FnLoadInfo)(void *list, int type, const char *path);
static PoEnv          g_e;
static bool           g_on = false;
static unsigned char *g_tramp = NULL;
static unsigned char  g_ours[16];
static int            g_skips = 0, g_olds = 0;
static char           g_last[MAX_PATH], g_lastOld[MAX_PATH];

static bool no(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}
static const char *leaf(const char *path) { const char *s = strrchr(path, '\\'); return s ? s + 1 : path; }

static bool has_petzas_windows(HMODULE m) { return FindResourceA(m, "TFRMSLIDERBRAIN", (LPCSTR)RT_RCDATA) && FindResourceA(m, "TFRMPROFILEMANAGER", (LPCSTR)RT_RCDATA); }

bool petzaoff_is_petza(const char *path)
{
	WIN32_FILE_ATTRIBUTE_DATA a; HMODULE m; bool r;
	if (!path || !GetFileAttributesExA(path, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
	if (!a.nFileSizeHigh && a.nFileSizeLow < MIN_SIZE) return false;
	m = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
	if (!m) return false;
	r = has_petzas_windows(m);
	FreeLibrary(m);
	return r;
}

bool petzaoff_running(char *file, unsigned cap)
{
	HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId()); MODULEENTRY32 m; bool r = false;
	if (s == INVALID_HANDLE_VALUE) return false;
	m.dwSize = sizeof(m);
	if (Module32First(s, &m)) do {
		if (m.modBaseSize < MIN_SIZE || !has_petzas_windows(m.hModule)) continue;
		if (file && cap) { strncpy(file, m.szModule, cap - 1); file[cap - 1] = 0; }
		r = true;
	} while (!r && Module32Next(s, &m));
	CloseHandle(s);
	return r;
}

static void full_path(const char *p, char *out, unsigned cap)
{
	if ((p[0] && p[1] == ':') || (p[0] == '\\' && p[1] == '\\')) _snprintf(out, cap - 1, "%s", p);
	else if (p[0] == '.' || p[0] == '\\') _snprintf(out, cap - 1, "%s%s", g_e.gameDir, p[0] == '.' ? p + 1 : p);
	else _snprintf(out, cap - 1, "%s\\%s", g_e.gameDir, p);
	out[cap - 1] = 0;
}
static bool ask(const char *path, bool (*is)(const char *))
{
	char full[2 * MAX_PATH];
	__try { full_path(path, full, sizeof(full)); return is(full); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

extern "C" void __cdecl po_load_info(void *list, int type, const char *path)
{
	if (g_e.older && ask(path, g_e.older)) {
		g_olds++;
		strncpy(g_lastOld, leaf(path), sizeof(g_lastOld) - 1); g_lastOld[sizeof(g_lastOld) - 1] = 0;
		g_e.log("old toys: \"%s\" is not started: !Babystepz.toy has everything that is in it. It can be deleted from Resource\\Toyz", g_lastOld);
		return;
	}
	if (!g_e.letPetza && ask(path, petzaoff_is_petza)) {
		g_skips++;
		strncpy(g_last, leaf(path), sizeof(g_last) - 1); g_last[sizeof(g_last) - 1] = 0;
		if (g_skips <= 3) g_e.log("petza override: \"%s\" is PetzA: the game goes past it (%d), as past a file that cannot be loaded; Babystepz does PetzA's work (petza_override=0 lets PetzA run)", g_last, g_skips);
		return;
	}
	((FnLoadInfo)g_tramp)(list, type, path);
}

static bool write(unsigned char *at, const unsigned char *b, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, b, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return memcmp(at, b, n) == 0;
}
static void jump(unsigned char *from, const void *to) { int rel = (int)((const char *)to - (const char *)(from + 5)); from[0] = 0xE9; memcpy(from + 1, &rel, 4); }

/* How the game meets a toy file: at the start (DownloadInfo::LoadAll) and whenever a file appears while it runs (DirSpyTask), it calls
 * XDownload::GetLoadInfoFromDLL(list, type, path) once per file. That function loads the library, and everything PetzA does begins there, in the
 * library's own start code. When a library cannot be loaded the function returns without adding anything to the list, and the game goes on to the
 * next file. This part takes over the first six bytes of that function and, for PetzA's file, returns the same way without loading it. Every other
 * file goes to the game's own code, untouched. PetzA's file is not moved, renamed or written to; with petza_override=0 the game loads it again.
 *
 * The same place serves Babystepz itself: files that it has replaced (PoEnv::older) are gone past too, also where PetzA may run (letPetza).
 *
 * It only works for a file the game comes to after !Babystepz.toy. The game goes through Resource\Toyz by name, so "PetzA (BABYZ).toy" does; a
 * PetzA renamed to come first is already running then, which petzaoff_running() tells.
 */
bool petzaoff_install(const PoEnv &env, char *why, unsigned cap)
{
	int rel; bool same = false;
	if (g_on) return no(why, cap, "already in place");
	if (!env.fn || !env.stock || !env.gameDir || !env.log || env.steal < 5 || env.steal > sizeof(g_ours) || env.steal > env.len) return no(why, cap, "what it needs was not given");
	__try { same = memcmp(env.fn, env.stock, env.len) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return no(why, cap, "GetLoadInfoFromDLL cannot be read"); }
	if (!same) return no(why, cap, "GetLoadInfoFromDLL does not begin with the game's own bytes: something else changed it");
	g_tramp = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!g_tramp) return no(why, cap, "no memory");
	memcpy(g_tramp, env.stock, env.steal);
	jump(g_tramp + env.steal, env.fn + env.steal);
	FlushInstructionCache(GetCurrentProcess(), g_tramp, env.steal + 5);
	g_e = env; g_skips = g_olds = 0; g_last[0] = g_lastOld[0] = 0;
	memset(g_ours, 0x90, sizeof(g_ours));
	g_ours[0] = 0xE9; rel = (int)((char *)&po_load_info - (char *)(env.fn + 5)); memcpy(g_ours + 1, &rel, 4);
	if (!write(env.fn, g_ours, env.steal)) { write(env.fn, env.stock, env.steal); VirtualFree(g_tramp, 0, MEM_RELEASE); g_tramp = NULL; return no(why, cap, "the write failed (%lu)", GetLastError()); }
	g_on = true;
	return true;
}

int petzaoff_skipped(char *file, unsigned cap)
{
	if (file && cap) { strncpy(file, g_last, cap - 1); file[cap - 1] = 0; }
	return g_skips;
}

int petzaoff_older(char *file, unsigned cap)
{
	if (file && cap) { strncpy(file, g_lastOld, cap - 1); file[cap - 1] = 0; }
	return g_olds;
}

static bool ours_there(void)
{
	__try { return memcmp(g_e.fn, g_ours, g_e.steal) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool petzaoff_verify(void)
{
	bool ok; char run[MAX_PATH] = "";
	if (!g_on) return false;
	ok = ours_there();
	g_e.log("  %s  PetzA's file is passed over: the game's toy loader %s; %d time(s) so far%s%s", ok ? "ok  " : "FAIL", ok ? "asks here first" : "no longer comes here: something wrote over the jump", g_skips, g_skips ? ", last " : "", g_last);
	if (g_e.older) g_e.log("  ok    old toys that !Babystepz.toy has replaced: %d not started%s%s", g_olds, g_olds ? ", last " : "", g_lastOld);
	if (!g_e.letPetza && petzaoff_running(run, sizeof(run))) { g_e.log("  FAIL  ...but a PetzA is running: %s", run); ok = false; }
	return ok;
}

void petzaoff_stop(void)
{
	if (!g_on) return;
	if (ours_there()) write(g_e.fn, g_e.stock, g_e.steal);
	if (g_tramp) { VirtualFree(g_tramp, 0, MEM_RELEASE); g_tramp = NULL; }
	g_on = false; g_skips = g_olds = 0; g_last[0] = g_lastOld[0] = 0;
}
