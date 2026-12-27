#include "camera.h"
#include <commdlg.h>
#include <intrin.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include "images.h"

static CamEnv g_e;
static bool g_on = false;
static CamChoice g_c = { 0, false, false };
static bool g_cleared = false;
static char g_pattern[40] = "%s\\BabyPix\\babyz%d.bmp", g_framePattern[40] = "%s\\BabyPix\\babyz%d.bmp", g_framePhoto[MAX_PATH] = "";
static unsigned char *g_tramp = NULL, *g_mine[5];
static const char *const EXT[3] = { ".bmp", ".gif", ".png" };
static const char *const PLACE[5] = { "a photo's background", "a photo's file", "a photo's name", "the pattern of its name", "the window to save it" };

typedef void (__fastcall *FnFill)(void *port, void *edx, const int *rect, int colour);
typedef int  (__cdecl *FnWrite)(const char *path, void *mem);
typedef bool (__fastcall *FnName)(void *self, void *edx, char *out);
typedef BOOL (WINAPI *FnDialog)(OPENFILENAMEA *o);
static FnWrite g_write = NULL;
static FnDialog g_dialog = NULL;

static bool fill_clear(void *port, const int *r)
{
	DIBSECTION d; const int ox = *(const int *)((const char *)port + g_e.portOrigin), oy = *(const int *)((const char *)port + g_e.portOrigin + 4);
	int x0 = r[0] + ox, y0 = r[1] + oy, x1 = r[2] + ox, y1 = r[3] + oy, y, h;
	if (GetObjectA(*(HBITMAP *)((char *)port + g_e.portBitmap), sizeof(d), &d) != sizeof(d) || d.dsBm.bmBitsPixel != 8 || !d.dsBm.bmBits) return false;
	h = abs(d.dsBmih.biHeight); x0 = std::max(x0, 0); y0 = std::max(y0, 0); x1 = std::min(x1, (int)d.dsBm.bmWidth); y1 = std::min(y1, h);
	if (x1 <= x0 || y1 <= y0) return false;
	GdiFlush();
	for (y = y0; y < y1; y++) memset((BYTE *)d.dsBm.bmBits + (size_t)(d.dsBmih.biHeight > 0 ? h - 1 - y : y) * d.dsBm.bmWidthBytes + x0, CAM_CLEAR_COLOUR, (size_t)(x1 - x0));
	return true;
}
static void __fastcall cam_fill(void *port, void *, const int *rect, int colour)
{
	((FnFill)(*(void ***)port)[6])(port, 0, rect, colour);
	if (!g_c.clear) return;
	__try { if (fill_clear(port, rect)) g_cleared = true; else g_e.log("petza port: camera: the photo's background could not be cleared; it stays filled"); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_e.log("petza port: camera: exception 0x%08X clearing a photo's background", GetExceptionCode()); }
}

static std::wstring wide(const char *s) { wchar_t w[MAX_PATH + 8]; return MultiByteToWideChar(CP_ACP, 0, s, -1, w, MAX_PATH + 8) ? w : L""; }
static int kind_of(const char *path) { size_t n = strlen(path); for (int i = 1; i < 3; i++) if (n > 4 && _stricmp(path + n - 4, EXT[i]) == 0) return i; return 0; }
static bool write_one(const char *path, void *mem, int format)
{
	char why[200] = ""; const void *dib; bool ok;
	if (format == 0 && !g_cleared) return g_write(path, mem) != 0;
	dib = GlobalLock(mem);
	if (!dib) { g_e.log("petza port: camera: the picture's memory cannot be read"); return false; }
	ok = pi_write_dib(wide(path).c_str(), dib, (PiFormat)format, g_cleared ? CAM_CLEAR_COLOUR : -1, why, sizeof(why));
	GlobalUnlock(mem);
	if (!ok) g_e.log("petza port: camera: %s: %s", path, why);
	return ok || (format == 0 && g_write(path, mem) != 0);
}
static int save_photo(const char *path, void *mem)
{
	int f = kind_of(path); bool ok = mem && write_one(path, mem, f); size_t n = strlen(path);
	if (ok && f == 0 && g_c.format != 0 && n > 4 && n < MAX_PATH && (strstr(path, "Baby Book") || _stricmp(path, g_framePhoto) == 0)) {
		char b[MAX_PATH]; strcpy_s(b, path); strcpy_s(b + n - 4, 5, EXT[g_c.format]);
		if (!write_one(b, mem, g_c.format)) g_e.log("petza port: camera: %s is there; its %s beside it is not", path, EXT[g_c.format] + 1);
	}
	g_framePhoto[0] = 0;
	return ok ? 1 : 0;
}
static int __cdecl cam_save(const char *path, void *mem)
{
	__try { return save_photo(path, mem); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_e.log("petza port: camera: exception 0x%08X writing a photo", GetExceptionCode()); return 0; }
}

static bool before(const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; }
static bool alike(const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) == 0; }
std::string camera_name(std::vector<std::string> names, const SYSTEMTIME &t, int format, size_t most)
{
	std::string n; char w[32];
	for (std::string &s : names) { std::string k; for (char c : s) if ((unsigned char)c >= 32 && !strchr("\\/:*?\"<>|", c)) k += c; s = k; }
	std::sort(names.begin(), names.end(), before); names.erase(std::unique(names.begin(), names.end(), alike), names.end());
	for (const std::string &s : names) if (!s.empty()) n += (n.empty() ? "" : "_") + s;
	if (n.empty()) n = "babyz";
	_snprintf(w, 32, "-%02d%02d%02d%02d%02d%02d%03d%s", t.wYear % 100, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, EXT[format]); w[31] = 0;
	if (n.size() + strlen(w) > most) n.resize(most > strlen(w) ? most - strlen(w) : 0);
	return n + w;
}
static bool new_name(char *out, int format)
{
	std::vector<std::string> who; SYSTEMTIME t; std::string d = std::string(g_e.gameDir) + "\\BabyPix", p;
	CreateDirectoryA(d.c_str(), NULL);
	g_e.who(who); GetLocalTime(&t);
	p = d + "\\" + camera_name(who, t, format, 250 > d.size() + 30 ? 250 - d.size() : 30);
	if (p.size() >= 256) return false;
	strcpy_s(out, 256, p.c_str());
	return true;
}
static bool __fastcall cam_name(void *self, void *, char *out)
{
	const bool frame = _ReturnAddress() == g_e.frameBack; int format = frame ? 0 : g_c.format; bool ok = false;
	__try { if (g_c.newNames) ok = new_name(out, format); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_e.log("petza port: camera: exception 0x%08X making a photo's name: the game makes it", GetExceptionCode()); ok = false; }
	if (!ok) {
		char keep[40]; memcpy(keep, g_pattern, 40);
		if (frame) memcpy(g_pattern, g_framePattern, 40);
		ok = ((FnName)g_tramp)(self, 0, out);
		memcpy(g_pattern, keep, 40);
	}
	if (frame && ok) strcpy_s(g_framePhoto, out); else g_framePhoto[0] = 0;
	return ok;
}

static BOOL save_window(OPENFILENAMEA *o)
{
	static const int INDEX[3] = { 2, 1, 3 }; static const int KIND[4] = { 0, 1, 0, 2 }; char *dot, *slash; BOOL r;
	o->lpstrFilter = "GIF Image\0*.gif\0Windows Bitmap\0*.bmp\0PNG Image\0*.png\0"; o->nFilterIndex = INDEX[g_c.format]; o->lpstrDefExt = EXT[g_c.format] + 1;
	slash = strrchr(o->lpstrFile, '\\'); dot = strrchr(o->lpstrFile, '.');
	if (dot && (!slash || dot > slash)) *dot = 0;
	r = g_dialog(o);
	if (!r) return r;
	slash = strrchr(o->lpstrFile, '\\'); dot = strrchr(o->lpstrFile, '.');
	if ((!dot || (slash && dot < slash)) && o->nFilterIndex >= 1 && o->nFilterIndex <= 3 && strlen(o->lpstrFile) + 5 <= o->nMaxFile) strcat(o->lpstrFile, EXT[KIND[o->nFilterIndex]]);
	return r;
}
static BOOL WINAPI cam_dialog(OPENFILENAMEA *o)
{
	__try { return save_window(o); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_e.log("petza port: camera: exception 0x%08X in the window to save a photo", GetExceptionCode()); return FALSE; }
}

static const CamSite *site(int i) { const CamSite *s[5] = { &g_e.fill, &g_e.save, &g_e.name, &g_e.pattern, &g_e.dialog }; return s[i]; }
static bool put(unsigned char *at, const unsigned char *b, unsigned n)
{
	DWORD old, t;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, b, n); VirtualProtect(at, n, old, &t); FlushInstructionCache(GetCurrentProcess(), at, n);
	return memcmp(at, b, n) == 0;
}
static void call_at(unsigned char *code, const unsigned char *at, const void *to, unsigned char op) { int rel = (int)((const char *)to - (const char *)at - 5); code[0] = op; memcpy(code + 1, &rel, 4); }
static bool no(char *why, unsigned cap, const char *what, unsigned va) { _snprintf(why, cap, "%s (%08X)", what, va); why[cap - 1] = 0; return false; }

bool camera_install(const CamEnv &env, char *why, unsigned cap)
{
	static unsigned char mine[5][32]; int i, rel; unsigned char *t; const void *pat = g_pattern;
	if (g_on) return true;
	if (!env.gameDir || !env.who || !env.log) return no(why, cap, "something it needs is missing", 0);
	g_e = env;
	for (i = 0; i < 5; i++) {
		const CamSite *s = site(i); bool same = false;
		if (!s->at || !s->stock || s->len < 5 || s->len > 32) return no(why, cap, "a place is missing", s->va);
		__try { same = memcmp(s->at, s->stock, s->len) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { same = false; }
		if (!same) return no(why, cap, "something else changed the camera's code", s->va);
		memcpy(mine[i], s->stock, s->len); g_mine[i] = mine[i];
	}
	if (env.fillOff + 5 > env.fill.len || env.nameSteal < 5 || env.nameSteal > env.name.len) return no(why, cap, "the camera's places do not fit", env.fill.va);
	memcpy(&rel, env.save.at + 1, 4); g_write = (FnWrite)(env.save.at + 5 + rel);
	memcpy(&rel, env.dialog.at + 1, 4); g_dialog = (FnDialog)(env.dialog.at + 5 + rel);
	if (!g_tramp && (g_tramp = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) == NULL) return no(why, cap, "no memory", 0);
	memcpy(g_tramp, env.name.stock, env.nameSteal); t = g_tramp + env.nameSteal; call_at(t, t, env.name.at + env.nameSteal, 0xE9);
	call_at(mine[0] + env.fillOff, env.fill.at + env.fillOff, (const void *)&cam_fill, 0xE8);
	call_at(mine[1], env.save.at, (const void *)&cam_save, 0xE8);
	call_at(mine[2], env.name.at, (const void *)&cam_name, 0xE9); memset(mine[2] + 5, 0x90, env.nameSteal - 5);
	memcpy(mine[3] + 1, &pat, 4);
	call_at(mine[4], env.dialog.at, (const void *)&cam_dialog, 0xE8);
	for (i = 0; i < 5; i++) if (!put(site(i)->at, mine[i], site(i)->len)) {
		for (; i >= 0; i--) put(site(i)->at, site(i)->stock, site(i)->len);
		return no(why, cap, "a place could not be written; all are as they were", 0);
	}
	g_on = true;
	return true;
}
bool camera_on(void) { return g_on; }
void camera_set(const CamChoice &c)
{
	g_c = c; if (g_c.format < 0 || g_c.format > 2) g_c.format = 0;
	strcpy_s(g_pattern, "%s\\BabyPix\\babyz%d"); strcat_s(g_pattern, EXT[g_c.format]);
}
CamChoice camera_get(void) { return g_c; }
bool camera_verify(void)
{
	bool all = true;
	for (int i = 0; g_on && i < 5; i++) {
		bool ok = false; const CamSite *s = site(i);
		__try { ok = memcmp(s->at, g_mine[i], s->len) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
		g_e.log("  %s  camera: %-27s %08X: %s", ok ? "ok  " : "FAIL", PLACE[i], s->va, ok ? "Babystepz's" : "something else's");
		if (!ok) all = false;
	}
	return all;
}
void camera_stop(void)
{
	for (int i = 0; g_on && i < 5; i++) put(site(i)->at, site(i)->stock, site(i)->len);
	g_on = g_cleared = false; g_framePhoto[0] = 0; CamChoice c = { 0, false, false }; camera_set(c);
}
