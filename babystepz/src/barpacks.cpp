#include "barpacks.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>

static const char *const PICTURES[] = { "babybar.png", "babybar.bmp", "babybar.gif", "babybar.jpg", "babybar.jpeg" };

ULONGLONG barpack_written(const std::string &p)
{
	WIN32_FILE_ATTRIBUTE_DATA d;
	return GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &d) ? ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime) + 1 : 0;
}
static void saw(BarSeen *seen, const std::string &p) { if (seen) seen->push_back({ p, barpack_written(p) }); }
static bool is(const std::string &p, bool folder) { const DWORD a = GetFileAttributesA(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && ((a & FILE_ATTRIBUTE_DIRECTORY) != 0) == folder; }
static bool slurp(const std::string &p, std::string *out)
{
	FILE *f = fopen(p.c_str(), "rb"); char b[8192]; size_t n;
	out->clear();
	if (!f) return false;
	while ((n = fread(b, 1, sizeof(b), f)) > 0 && out->size() < 16u << 20) out->append(b, n);
	fclose(f);
	return true;
}
static bool before(const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; }

std::string barpack_skinz(const char *gameDir) { return std::string(gameDir ? gameDir : "") + "\\Resource\\Skinz\\"; }

static std::vector<std::string> folders_in(const std::string &dir)
{
	std::vector<std::string> v; WIN32_FIND_DATAA f; HANDLE h = FindFirstFileA((dir + "*").c_str(), &f);
	if (h == INVALID_HANDLE_VALUE) return v;
	do if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && f.cFileName[0] != '.' && !strchr(f.cFileName, '?')) v.push_back(f.cFileName);
	while (FindNextFileA(h, &f));
	FindClose(h);
	std::sort(v.begin(), v.end(), before);
	return v;
}
static std::string content(const std::string &dir)
{
	if (is(dir + "babybar.txt", false)) return "babybar.txt";
	for (const char *p : PICTURES) if (is(dir + p, false)) return p;
	return "";
}

std::vector<std::string> barpack_list(const char *gameDir)
{
	const std::string s = barpack_skinz(gameDir); std::vector<std::string> v;
	for (const std::string &a : folders_in(s)) {
		if (!content(s + a + "\\").empty()) v.push_back(a);
		for (const std::string &b : folders_in(s + a + "\\")) if (!content(s + a + "\\" + b + "\\").empty()) v.push_back(a + "\\" + b);
	}
	std::sort(v.begin(), v.end(), before);
	return v;
}

std::string barpack_named(const char *gameDir, const char *file, BarSeen *seen)
{
	const std::string p = barpack_skinz(gameDir) + file; std::string t; size_t a, b;
	saw(seen, p);
	if (!slurp(p, &t)) return "";
	if (t.compare(0, 3, "\xEF\xBB\xBF") == 0) t.erase(0, 3);
	a = t.find_first_not_of(" \t\r\n"); if (a == std::string::npos) return "";
	b = t.find_first_of("\r\n", a); t = t.substr(a, b == std::string::npos ? b : b - a);
	std::replace(t.begin(), t.end(), '/', '\\');
	while (!t.empty() && strchr(" \t\\", t.back())) t.pop_back();
	return t.find("..") != std::string::npos || t.find_first_of(":*?\"<>|") != std::string::npos || (!t.empty() && t[0] == '\\') ? "" : t;
}

bool barpack_choose(const char *gameDir, const std::string &name, char *why, unsigned cap)
{
	const std::string s = barpack_skinz(gameDir), p = s + BARPACK_FILE, body = name.empty() ? "" : name + "\r\n"; DWORD n = 0; HANDLE h;
	if (_stricmp(barpack_named(gameDir, BARPACK_FILE, NULL).c_str(), name.c_str()) == 0) return true;
	CreateDirectoryA((std::string(gameDir ? gameDir : "") + "\\Resource\\Skinz").c_str(), NULL);
	h = CreateFileA(p.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	const bool ok = h != INVALID_HANDLE_VALUE && WriteFile(h, body.data(), (DWORD)body.size(), &n, NULL) && n == body.size();
	if (!ok && cap) { _snprintf(why, cap, "could not write %s (error %lu)", p.c_str(), GetLastError()); why[cap - 1] = 0; }
	if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
	return ok;
}

struct Beside { std::string folder, picture; BarBuiltin own; BarSeen *seen; };
static bool open_beside(void *ctx, const char *file, std::string *bytes)
{
	const Beside &b = *(const Beside *)ctx; const std::string p = b.folder + file;
	saw(b.seen, p);
	return slurp(p, bytes);
}
static bool open_own(void *ctx, const char *file, std::string *bytes) { return ((const Beside *)ctx)->own(file, bytes); }
static bool open_picture(void *ctx, const char *file, std::string *bytes) { return !_stricmp(file, PICTURES[0]) ? slurp(((const Beside *)ctx)->folder + ((const Beside *)ctx)->picture, bytes) : open_own(ctx, file, bytes); }

bool barpack_own(BarBuiltin own, BarLayout *out, std::string *log, std::string *why)
{
	Beside b = { "", "", own, NULL }; std::string text;
	if (!own || !own("babybar.txt", &text)) { *why = "it isn't in the toy"; return false; }
	return bar_layout_read(text, open_own, &b, out, log, why);
}

bool barpack_load(const char *gameDir, const std::string &name, BarBuiltin own, BarLayout *out, std::string *from, BarSeen *seen, std::string *log, std::string *why)
{
	Beside b = { barpack_skinz(gameDir) + name + "\\", "", own, seen }; std::string text, file; BarLayout l, usual;
	why->clear();
	if (name.empty()) return false;
	saw(seen, b.folder.substr(0, b.folder.size() - 1));
	file = content(b.folder);
	if (file.empty()) for (const std::string &d : folders_in(b.folder)) {
		saw(seen, b.folder + d);
		if ((file = content(b.folder + d + "\\")) != "") { b.folder += d + "\\"; break; }
	}
	if (file.empty()) return false;
	*from = b.folder + file;
	if (file == "babybar.txt") {
		if (!open_beside(&b, file.c_str(), &text)) { *why = "it can't be opened"; return false; }
		if (!bar_layout_read(text, open_beside, &b, &l, log, why)) return false;
	} else {
		saw(seen, b.folder + file); b.picture = file;
		if (!barpack_own(own, &usual, log, why) || !own("babybar.txt", &text) || !bar_layout_read(text, open_picture, &b, &l, log, why)) return false;
		if (l.bar.w != usual.bar.w || l.bar.h != usual.bar.h) {
			*why = "the picture is " + std::to_string(l.bar.w) + " x " + std::to_string(l.bar.h) + " pixels; without a babybar.txt it has to be " + std::to_string(usual.bar.w) + " x " + std::to_string(usual.bar.h);
			return false;
		}
	}
	*out = l;
	return true;
}
