#include "gameopts.h"
#include "gameopts_pins.h"
#include <algorithm>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

const int GO_BOX_IDS[GO_BOXES] = {1021, 1016, 1033, 1018, 1017};

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	if (!why || !cap) return;
	va_list a; va_start(a, fmt); _vsnprintf_s(why, cap, _TRUNCATE, fmt, a); va_end(a);
}

static bool readable(const void *p, size_t n)
{
	if (!p) return false;
	MEMORY_BASIC_INFORMATION mbi;
	const unsigned char *a = (const unsigned char *)p, *end = a + n;
	while (a < end) {
		if (!VirtualQuery(a, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
		a = (const unsigned char *)mbi.BaseAddress + mbi.RegionSize;
	}
	return true;
}

bool go_engine_live(GoEngine &e, char *why, unsigned cap)
{
	static const struct { unsigned va; const char *bytes; const char *name; } F[] = {
		{GO_VA_set_case_instance_type, GO_BYTES_SET_CASE, "Sprite_Case::set_case_instance_type"},
		{GO_VA_SaveGlobals, GO_BYTES_SAVE_GLOBALS, "CShlGlobals::SaveGlobals"},
		{GO_VA_DME_mute, GO_BYTES_MUTE, "DirectMusicEngine::mute"},
		{GO_VA_DME_un_mute, GO_BYTES_UN_MUTE, "DirectMusicEngine::un_mute"},
	};
	for (auto &f : F) {
		if (!readable((const void *)(UINT_PTR)f.va, 16) || memcmp((const void *)(UINT_PTR)f.va, f.bytes, 16) != 0) {
			say(why, cap, "%s (0x%06X) is not the code these tabs were derived from; the General and Aesthetics tabs are off", f.name, f.va);
			return false;
		}
	}
	e.shl = (unsigned char **)(UINT_PTR)GO_VA_ShlGlobals;
	e.ssv = (unsigned char **)(UINT_PTR)GO_VA_SSvGlobals;
	e.dlg = (unsigned char **)(UINT_PTR)GO_VA_DlgGlobals;
	e.areaHere = (void **)(UINT_PTR)GO_VA_AreaHere;
	e.chestRecords = (unsigned char **)(UINT_PTR)GO_VA_ToyChestz;
	e.chestInUse = (char *)(UINT_PTR)GO_VA_ChestInUse;
	e.setCase = (void (__cdecl *)(const char *))(UINT_PTR)GO_VA_set_case_instance_type;
	e.saveGlobals = (void (__fastcall *)(void *, void *))(UINT_PTR)GO_VA_SaveGlobals;
	e.mute = (void (__fastcall *)(void *, void *))(UINT_PTR)GO_VA_DME_mute;
	e.unMute = (void (__fastcall *)(void *, void *))(UINT_PTR)GO_VA_DME_un_mute;
	return true;
}

static DWORD seh_call_str(void (__cdecl *f)(const char *), const char *s)
{
	__try { f(s); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}
static DWORD seh_call_this(void (__fastcall *f)(void *, void *), void *self)
{
	__try { f(self, NULL); return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}
static DWORD seh_area_refresh(void *area, int *asked)
{
	__try {
		void **vt = *(void ***)area;
		int want = ((int (__fastcall *)(void *, void *))vt[GO_AREA_VT_ASK / 4])(area, NULL) & 0xFF;
		*asked = want;
		if (want) ((void (__fastcall *)(void *, void *))vt[GO_AREA_VT_REFRESH / 4])(area, NULL);
		return 0;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}

static void addf(std::string &log, const char *fmt, ...)
{
	char b[400]; va_list a; va_start(a, fmt); _vsnprintf_s(b, sizeof b, _TRUNCATE, fmt, a); va_end(a);
	log += b; log += "\n";
}

static unsigned char *shl_of(const GoEngine &e)
{
	if (!readable(e.shl, sizeof(void *))) return NULL;
	unsigned char *G = *e.shl;
	return readable(G, GO_OFF_dme + 4) ? G : NULL;
}

static int box_offset(int ctl)
{
	static const int W[GO_OK_COUNT][2] = GO_OK_WRITES;
	for (auto &w : W) if (w[0] == ctl) return w[1];
	return -1;
}

bool go_read(const GoEngine &e, GoState &s, char *why, unsigned cap)
{
	s = GoState();
	unsigned char *G = shl_of(e);
	if (!G) { say(why, cap, "CShlGlobals is not readable"); return false; }
	for (int b = 0; b < GO_BOXES; b++) s.box[b] = G[box_offset(GO_BOX_IDS[b])] != 0;
	s.full = *(int *)(G + GO_OFF_full) != 0;
	if (readable(e.chestRecords, 8)) {
		unsigned char *base = e.chestRecords[0];
		int n = *(int *)(e.chestRecords + 1);
		if (n > 0 && n <= 4096 && readable(base, (size_t)n * GO_TOYCHEST_STRIDE)) {
			for (int i = 0; i < n; i++) {
				const char *nm = (const char *)(base + (size_t)i * GO_TOYCHEST_STRIDE + GO_TOYCHEST_NAME);
				size_t len = strnlen(nm, GO_TOYCHEST_STRIDE - GO_TOYCHEST_NAME);
				if (len && len < 0x100) s.chests.push_back(std::string(nm, len));
			}
		}
	}
	std::stable_sort(s.chests.begin(), s.chests.end(), [](const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
	if (readable(e.chestInUse, 1)) s.inUseName.assign(e.chestInUse, strnlen(e.chestInUse, 0x100));
	for (size_t i = 0; i < s.chests.size(); i++) if (s.chests[i] == s.inUseName) { s.inUse = (int)i; break; }
	s.pick = s.inUse;
	return true;
}

bool go_apply(const GoEngine &e, const GoState &opened, const GoState &now, std::string &log, char *why, unsigned cap)
{
	unsigned char *G = shl_of(e);
	if (!G) { say(why, cap, "CShlGlobals is not readable; nothing written"); return false; }
	static const int W[GO_OK_COUNT][2] = GO_OK_WRITES;
	for (int k = 0; k < GO_OK_COUNT; k++) {
		if (k == GO_OK_ZERO_AT) G[GO_OK_ZERO_OFF] = 0;
		int b = -1;
		for (int i = 0; i < GO_BOXES; i++) if (GO_BOX_IDS[i] == W[k][0]) b = i;
		G[W[k][1]] = b >= 0 ? (unsigned char)now.box[b] : 0;
	}
	addf(log, "General: tips %d, sounds %d, front window only %d, auto save photos %d, bubbles off %d",
	     now.box[GO_TIPS], now.box[GO_SOUNDS], now.box[GO_FRONT], now.box[GO_AUTOSAVE], now.box[GO_BUBBLES]);
	if (void *dme = *(void **)(G + GO_OFF_dme)) {
		DWORD x = seh_call_this(now.box[GO_SOUNDS] ? e.unMute : e.mute, dme);
		if (x) addf(log, "General: exception 0x%08lX in DirectMusicEngine::%s", x, now.box[GO_SOUNDS] ? "un_mute" : "mute");
		else addf(log, "General: music %s", now.box[GO_SOUNDS] ? "un-muted" : "muted");
	} else addf(log, "General: no music engine (CShlGlobals+0x%X is 0), nothing to mute", GO_OFF_dme);

	const bool chest = now.full && now.pick >= 0 && now.pick < (int)now.chests.size() && now.chests[now.pick].size() < 0x100
	                   && now.chests[now.pick] != opened.inUseName;
	if (chest) {
		const char *name = now.chests[now.pick].c_str();
		DWORD x = seh_call_str(e.setCase, name);
		if (x) addf(log, "Aesthetics: exception 0x%08lX in set_case_instance_type(\"%s\")", x, name);
		addf(log, "Aesthetics: toy chest \"%s\" (was \"%s\")", name, opened.inUseName.c_str());
	}
	DWORD x = seh_call_this(e.saveGlobals, G);
	if (x) addf(log, "General: exception 0x%08lX in CShlGlobals::SaveGlobals", x);
	else addf(log, "General: SaveGlobals");
	if (chest) {
		void *area = readable(e.areaHere, sizeof(void *)) ? *e.areaHere : NULL;
		if (!area) addf(log, "Aesthetics: no current area, chest refresh skipped");
		else {
			int asked = 0;
			DWORD y = seh_area_refresh(area, &asked);
			if (y) addf(log, "Aesthetics: exception 0x%08lX in the area's chest refresh", y);
			else addf(log, "Aesthetics: area vt+0x%X said %d%s", GO_AREA_VT_ASK, asked, asked ? ", refreshed" : "");
		}
	}
	return true;
}

bool go_reset_warnings(const GoEngine &e, char *why, unsigned cap)
{
	static const int S[] = GO_RESET_SSV, D[] = GO_RESET_DLG;
	unsigned char *ssv = readable(e.ssv, 4) ? *e.ssv : NULL, *dlg = readable(e.dlg, 4) ? *e.dlg : NULL;
	int maxS = 0, maxD = 0;
	for (int o : S) maxS = std::max(maxS, o);
	for (int o : D) maxD = std::max(maxD, o);
	if (!readable(ssv, maxS + 1) || !readable(dlg, maxD + 1)) { say(why, cap, "the warning flags are not readable; nothing changed"); return false; }
	for (int o : S) ssv[o] = 1;
	for (int o : D) dlg[o] = 1;
	return true;
}

static std::string skinz_dir(const char *gameDir) { return std::string(gameDir) + "\\Resource\\Skinz"; }

static std::string trimmed_file(const std::string &path)
{
	std::string s;
	HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return s;
	char b[512]; DWORD n = 0;
	if (ReadFile(h, b, sizeof b, &n, NULL)) s.assign(b, n);
	CloseHandle(h);
	while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
	return s;
}

static bool skin_name_ok(const std::string &s)
{
	if (s.empty() || s.front() == ' ' || s.back() == ' ') return false;
	for (char c : s) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_')) return false;
	return true;
}

SkinState skin_read(const char *gameDir)
{
	SkinState k;
	std::string dir = skinz_dir(gameDir);
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
	if (h != INVALID_HANDLE_VALUE) {
		do {
			std::string n = fd.cFileName;
			if (!skin_name_ok(n)) continue;
			DWORD a = GetFileAttributesA((dir + "\\" + n + "\\skin.rcss").c_str());
			if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) continue;
			k.skins.push_back(n);
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	k.present = !k.skins.empty();
	if (!k.present) return k;
	std::sort(k.skins.begin(), k.skins.end(), [](const std::string &x, const std::string &y) { return _stricmp(x.c_str(), y.c_str()) < 0; });
	k.current = trimmed_file(skinz_dir(gameDir) + "\\skin.txt");
	if (k.current.empty()) k.current = "milk";
	return k;
}

bool skin_write(const char *gameDir, const std::string &name, char *why, unsigned cap)
{
	std::string path = skinz_dir(gameDir) + "\\skin.txt";
	if (trimmed_file(path) == name) return true;
	HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) { say(why, cap, "could not write %s (error %lu)", path.c_str(), GetLastError()); return false; }
	std::string body = name + "\r\n";
	DWORD n = 0;
	BOOL ok = WriteFile(h, body.data(), (DWORD)body.size(), &n, NULL) && n == body.size();
	CloseHandle(h);
	if (!ok) say(why, cap, "could not write %s", path.c_str());
	return ok != FALSE;
}

std::string go_chest_label(const std::string &name)
{
	std::string s = name;
	size_t dot = s.rfind('.');
	if (dot != std::string::npos) s.resize(dot);
	for (char &c : s) c = (char)tolower((unsigned char)c);
	if (!s.empty()) s[0] = (char)toupper((unsigned char)s[0]);
	return s;
}

static RECT go_fit(RECT d, int sw, int sh)
{
	const int dw = d.right - d.left, dh = d.bottom - d.top;
	if (dw * GO_PREVIEW_FIT_SCALE / sw < dh * GO_PREVIEW_FIT_SCALE / sh) {
		int t = dw * sh / sw; t = (t - dh + 1) / 2;
		d.top -= t; d.bottom += t;
	} else {
		int t = dh * sw / sh; t = (t - dw + 1) / 2;
		d.left -= t; d.right += t;
	}
	return d;
}

bool go_chest_picture(const char *gameDir, const std::string &name, int w, int h, HBITMAP *out, char *why, unsigned cap)
{
	if (out) *out = NULL;
	if (!out || w <= 0 || h <= 0) { say(why, cap, "no room for the picture (%d x %d)", w, h); return false; }
	BITMAPINFO bi; memset(&bi, 0, sizeof bi);
	bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24; bi.bmiHeader.biCompression = BI_RGB;
	void *px = NULL;
	HDC screen = GetDC(NULL);
	HDC ddc = CreateCompatibleDC(screen);
	HBITMAP dst = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &px, NULL, 0);
	if (!ddc || !dst) {
		if (dst) DeleteObject(dst);
		if (ddc) DeleteDC(ddc);
		ReleaseDC(NULL, screen);
		say(why, cap, "could not make a %d x %d bitmap", w, h);
		return false;
	}
	HGDIOBJ oldD = SelectObject(ddc, dst);
	RECT all = {0, 0, w, h};
	FillRect(ddc, &all, (HBRUSH)GetStockObject(GO_PREVIEW_BRUSH));
	bool ok = false;
	std::string path = std::string(gameDir ? gameDir : "") + GO_CHEST_DIR + name + GO_CHEST_EXT;
	HMODULE m = name.empty() ? NULL : LoadLibraryExA(path.c_str(), NULL, GO_CHEST_LOAD_FLAGS);
	if (name.empty()) say(why, cap, "no chest to show");
	else if (!m) say(why, cap, "cannot open %s (error %lu)", path.c_str(), GetLastError());
	else {
		HRSRC r = FindResourceA(m, GO_CHEST_PICTURE_NAME, MAKEINTRESOURCEA(GO_CHEST_PICTURE_TYPE));
		HGLOBAL g = r ? LoadResource(m, r) : NULL;
		const BYTE *p = g ? (const BYTE *)LockResource(g) : NULL;
		const DWORD n = r ? SizeofResource(m, r) : 0;
		const BITMAPINFOHEADER *bh = (const BITMAPINFOHEADER *)p;
		if (!p) say(why, cap, "%s has no %s bitmap", path.c_str(), GO_CHEST_PICTURE_NAME);
		else if (n < sizeof(BITMAPINFOHEADER) || bh->biSize < sizeof(BITMAPINFOHEADER) || bh->biSize >= n)
			say(why, cap, "%s's %s is not a bitmap the stock dialog reads (%lu bytes)", path.c_str(), GO_CHEST_PICTURE_NAME, n);
		else {
			const int sw = (short)bh->biWidth, sh = (short)bh->biHeight;
			const DWORD colors = bh->biClrUsed ? bh->biClrUsed : (bh->biBitCount <= 8 ? (1u << bh->biBitCount) : 0);
			const size_t off = bh->biSize + (size_t)colors * 4;
			if (sw <= 0 || sh <= 0) say(why, cap, "%s's %s is %d x %d", path.c_str(), GO_CHEST_PICTURE_NAME, sw, sh);
			else if (off >= n) say(why, cap, "%s's %s is cut short (%lu bytes)", path.c_str(), GO_CHEST_PICTURE_NAME, n);
			else {
				HBITMAP src = CreateDIBitmap(screen, bh, CBM_INIT, p + off, (const BITMAPINFO *)bh, DIB_RGB_COLORS);
				HDC sdc = src ? CreateCompatibleDC(screen) : NULL;
				if (!src || !sdc) say(why, cap, "could not make %s's %s into a bitmap", path.c_str(), GO_CHEST_PICTURE_NAME);
				else {
					HGDIOBJ oldS = SelectObject(sdc, src);
					RECT d = go_fit(all, sw, sh);
					ok = StretchBlt(ddc, d.left, d.top, d.right - d.left, d.bottom - d.top, sdc, 0, 0, sw, sh, SRCCOPY) != FALSE;
					if (!ok) say(why, cap, "could not draw %s's %s", path.c_str(), GO_CHEST_PICTURE_NAME);
					SelectObject(sdc, oldS);
				}
				if (sdc) DeleteDC(sdc);
				if (src) DeleteObject(src);
			}
		}
		FreeLibrary(m);
	}
	GdiFlush();
	SelectObject(ddc, oldD);
	DeleteDC(ddc);
	ReleaseDC(NULL, screen);
	*out = dst;
	return ok;
}
