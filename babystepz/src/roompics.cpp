#include "roompics.h"
#include "barlayout.h"
#include <map>
#include <stdio.h>
#include <string.h>

struct BmpName { int id; std::string text; };
static bool later(const BmpName &a, const BmpName &b) { return a.text != b.text ? a.text > b.text : a.id > b.id; }

struct Pick { HMODULE m; BmpName best; DWORD size; bool any; };
static BOOL CALLBACK one_bmp(HMODULE m, LPCSTR, LPSTR name, LONG_PTR lp)
{
	Pick *p = (Pick *)lp; BmpName n; HRSRC r; DWORD s;
	if (IS_INTRESOURCE(name)) { n.id = (int)(ULONG_PTR)name; }
	else { n.id = 0; n.text = name; for (char &c : n.text) c = (char)toupper((unsigned char)c); }
	if (n.text == "PALETTE" || (r = FindResourceA(m, name, "BMP")) == NULL) return TRUE;
	s = SizeofResource(m, r);
	if (!p->any || s > p->size || (s == p->size && later(n, p->best))) { p->best = n; p->size = s; p->any = true; }
	return TRUE;
}

static std::string key_of_file(const std::string &path)
{
	HMODULE m = LoadLibraryExA(path.c_str(), NULL, LOAD_LIBRARY_AS_DATAFILE); Pick p; HRSRC r; HGLOBAL g; const unsigned char *b; DWORD n;
	unsigned long long h = 0xCBF29CE484222325ull; char out[17];
	if (!m) return "";
	p.m = m; p.size = 0; p.any = false; p.best.id = 0;
	EnumResourceNamesA(m, "BMP", one_bmp, (LONG_PTR)&p);
	if (!p.any || (r = FindResourceA(m, p.best.text.empty() ? MAKEINTRESOURCEA(p.best.id) : p.best.text.c_str(), "BMP")) == NULL ||
	    (g = LoadResource(m, r)) == NULL || (b = (const unsigned char *)LockResource(g)) == NULL) { FreeLibrary(m); return ""; }
	n = SizeofResource(m, r);
	for (DWORD i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; }
	FreeLibrary(m);
	sprintf_s(out, "%016llx", h);
	return out;
}

struct Known { ULONGLONG size, time; std::string key; };
std::string roompics_key(const std::string &envPath)
{
	static std::map<std::string, Known> known;
	WIN32_FILE_ATTRIBUTE_DATA a; Known k; std::string low = envPath;
	if (envPath.empty() || !GetFileAttributesExA(envPath.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return "";
	for (char &c : low) c = (char)tolower((unsigned char)c);
	k.size = (ULONGLONG)a.nFileSizeHigh << 32 | a.nFileSizeLow; k.time = (ULONGLONG)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
	auto it = known.find(low);
	if (it != known.end() && it->second.size == k.size && it->second.time == k.time) return it->second.key;
	k.key = key_of_file(envPath);
	if (known.size() > 500) known.clear();
	known[low] = k;
	return k.key;
}

HBITMAP roompics_dib(int w, int h, const DWORD *px)
{
	BITMAPINFO bi; void *bits = NULL; HBITMAP b;
	if (w <= 0 || h <= 0) return NULL;
	memset(&bi, 0, sizeof(bi)); bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
	b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (b && bits) { if (px) memcpy(bits, px, (size_t)w * h * 4); else memset(bits, 0, (size_t)w * h * 4); GdiFlush(); }
	return b;
}

static bool read_all(const std::string &path, std::string *out)
{
	HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL); DWORD n = 0, got = 0;
	out->clear();
	if (f == INVALID_HANDLE_VALUE) return false;
	n = GetFileSize(f, NULL);
	if (n != INVALID_FILE_SIZE && n > 0 && n < (16u << 20)) { out->resize(n); if (!ReadFile(f, &(*out)[0], n, &got, NULL) || got != n) out->clear(); }
	CloseHandle(f);
	return !out->empty();
}

HBITMAP roompics_strip(const char *gameDir, const std::string &envPath, unsigned tint, int pct, std::string *why)
{
	const std::string key = roompics_key(envPath), file = std::string(gameDir ? gameDir : "") + ROOMPICS_DIR + key + ".png"; std::string bytes; BarImage im;
	if (key.empty()) { *why = envPath + " has no background picture (or is not there)"; return NULL; }
	if (GetFileAttributesA(file.c_str()) == INVALID_FILE_ATTRIBUTES) { *why = "no menu picture was cut for it in the Planner (" + key + ".png)"; return NULL; }
	if (!read_all(file, &bytes) || !bar_image(bytes, &im)) { *why = file + " is not a picture that can be used"; return NULL; }
	if (pct > 0 && tint) {
		const int p = pct > 100 ? 100 : pct, m[3] = { 255 - (255 - (int)(tint >> 16 & 255)) * p / 100, 255 - (255 - (int)(tint >> 8 & 255)) * p / 100, 255 - (255 - (int)(tint & 255)) * p / 100 };
		for (DWORD &c : im.px) c = (c & 0xFF000000u) | (unsigned)((int)(c >> 16 & 255) * m[0] / 255) << 16 | (unsigned)((int)(c >> 8 & 255) * m[1] / 255) << 8 | (unsigned)((int)(c & 255) * m[2] / 255);
	}
	HBITMAP b = roompics_dib(im.w, im.h, im.px.data());
	if (!b) *why = "no bitmap could be made for it";
	return b;
}
