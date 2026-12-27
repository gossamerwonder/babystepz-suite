#pragma once
#include <windows.h>
#include <shlwapi.h>
#include <algorithm>
#include <string>
#include <vector>

static const wchar_t *const SECTIONS[] = { L"Baby Book", L"BabyPix" };
#define PROFILES L".profiles"
static const wchar_t *const PROFILE_KINDS[] = { L".png", L".bmp", L".jpg", L".jpeg", L".gif" };
static const wchar_t *const HOMES[] = { L"Adopted Babyz", L"Grandma's House" };

static bool hidden(const std::wstring &n) { return n.empty() || n[0] == L'.'; }

static std::wstring lp(const std::wstring &p) { return p.compare(0, 2, L"\\\\") == 0 ? L"\\\\?\\UNC" + p.substr(1) : L"\\\\?\\" + p; }

static std::wstring lower(std::wstring s)
{
	if (!s.empty()) LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, s.c_str(), (int)s.size(), &s[0], (int)s.size(), NULL, NULL, 0);
	return s;
}

static bool natural_less(const std::wstring &a0, const std::wstring &b0)
{
	std::wstring a = lower(a0), b = lower(b0);
	auto digit = [](const std::wstring &s, size_t i) { return i < s.size() && s[i] >= L'0' && s[i] <= L'9'; };
	for (size_t i = 0, j = 0;;) {
		size_t i1 = i, j1 = j;
		while (i1 < a.size() && !digit(a, i1)) i1++;
		while (j1 < b.size() && !digit(b, j1)) j1++;
		int c = a.substr(i, i1 - i).compare(b.substr(j, j1 - j));
		if (c) return c < 0;
		if (i1 == a.size() || j1 == b.size()) return i1 == a.size() && j1 < b.size();
		for (i = i1; i < a.size() && a[i] == L'0';) i++;
		for (j = j1; j < b.size() && b[j] == L'0';) j++;
		for (i1 = i; digit(a, i1);) i1++;
		for (j1 = j; digit(b, j1);) j1++;
		if (i1 - i != j1 - j) return i1 - i < j1 - j;
		c = a.substr(i, i1 - i).compare(b.substr(j, j1 - j));
		if (c) return c < 0;
		i = i1; j = j1;
	}
}

static bool ends_with(const std::wstring &s, const wchar_t *end)
{
	size_t n = wcslen(end);
	return s.size() >= n && _wcsicmp(s.c_str() + s.size() - n, end) == 0;
}

static const wchar_t *photo_kind(const std::wstring &n)
{
	if (ends_with(n, L".bmp")) return L"image/bmp";
	if (ends_with(n, L".png")) return L"image/png";
	if (ends_with(n, L".gif")) return L"image/gif";
	if (ends_with(n, L".jpg") || ends_with(n, L".jpeg")) return L"image/jpeg";
	return NULL;
}

static bool read_file(const std::wstring &path, std::string &out, DWORD most = 64 << 20)
{
	HANDLE f = CreateFileW(lp(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER size; DWORD got = 0; bool ok = false;
	if (GetFileSizeEx(f, &size)) {
		DWORD want = size.QuadPart > most ? most : (DWORD)size.QuadPart;
		out.resize(want);
		ok = want == 0 || (ReadFile(f, &out[0], want, &got, NULL) && got == want);
	}
	CloseHandle(f);
	return ok;
}

static std::string utf8(const std::wstring &w)
{
	int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
	std::string s(n, 0);
	if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
	return s;
}

static std::wstring wide(const std::string &s, UINT cp)
{
	int n = MultiByteToWideChar(cp, 0, s.c_str(), (int)s.size(), NULL, 0);
	std::wstring w(n, 0);
	if (n) MultiByteToWideChar(cp, 0, s.c_str(), (int)s.size(), &w[0], n);
	return w;
}

static std::string quoted(const std::wstring &w)
{
	std::string out = "\"";
	for (char c : utf8(w)) {
		if (c == '"' || c == '\\') { out += '\\'; out += c; }
		else if ((unsigned char)c < 0x20) { char b[8]; sprintf_s(b, "\\u%04x", c); out += b; }
		else out += c;
	}
	return out + "\"";
}

static void picture_size(const std::wstring &path, int &w, int &h)
{
	std::string b;
	w = h = 0;
	if (!read_file(path, b, 32)) return;
	const unsigned char *p = (const unsigned char *)b.data();
	if (b.size() >= 26 && p[0] == 'B' && p[1] == 'M') { memcpy(&w, p + 18, 4); memcpy(&h, p + 22, 4); w = abs(w); h = abs(h); }
	else if (b.size() >= 24 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8)) { w = p[16] << 24 | p[17] << 16 | p[18] << 8 | p[19]; h = p[20] << 24 | p[21] << 16 | p[22] << 8 | p[23]; }
	else if (b.size() >= 10 && !memcmp(p, "GIF", 3)) { w = p[6] | p[7] << 8; h = p[8] | p[9] << 8; }
}

static std::string book_pages(const std::wstring &path)
{
	std::string text, flat, out = "[";
	read_file(path, text);
	for (size_t i = 0; i < text.size(); i++) if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) flat += text[i];
	for (size_t at = 0; at < flat.size();) {
		size_t end = flat.find("@@@@@@@@\n", at);
		std::string rec = flat.substr(at, end == std::string::npos ? std::string::npos : end - at);
		at = end == std::string::npos ? flat.size() : end + 9;
		std::string name = rec.substr(0, rec.find('\n'));
		if (name.empty() || name[0] != '\xA7') continue;
		if (out.size() > 1) out += ", ";
		out += quoted(wide(name.substr(1), CP_ACP));
	}
	return out + "]";
}

static long long seconds_of(const FILETIME &t) { return (long long)(((unsigned long long)t.dwHighDateTime << 32 | t.dwLowDateTime) / 10000000) - 11644473600LL; }

struct Listing { std::string folders, photos; int nFolders = 0, nPhotos = 0; };

static void list_folder(const std::wstring &full, const std::wstring &rel, Listing &out, int depth = 0)
{
	std::vector<std::wstring> subs;
	std::string book = "null";
	WIN32_FIND_DATAW d;
	HANDLE f = FindFirstFileExW(lp(full + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
	if (f != INVALID_HANDLE_VALUE) {
		do {
			std::wstring name = d.cFileName;
			if (hidden(name)) continue;
			if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
				if (!(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) subs.push_back(name);
				continue;
			}
			if (ends_with(name, L".babybook")) {
				book = "{\"name\": " + quoted(name.substr(0, name.size() - 9)) + ", \"pages\": " + book_pages(full + L"\\" + name) + "}";
				continue;
			}
			if (!photo_kind(name)) continue;
			int w, h; char b[160];
			picture_size(full + L"\\" + name, w, h);
			unsigned long long bytes = (unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow;
			sprintf_s(b, ", \"bytes\": %llu, \"time\": %lld, \"w\": %d, \"h\": %d}", bytes, seconds_of(d.ftLastWriteTime), w, h);
			out.photos += (out.nPhotos++ ? ", {\"path\": " : "{\"path\": ") + quoted(rel + L"/" + name) + b;
		} while (FindNextFileW(f, &d));
		FindClose(f);
	}
	out.folders += (out.nFolders++ ? ", {\"path\": " : "{\"path\": ") + quoted(rel) + ", \"book\": " + book + "}";
	std::sort(subs.begin(), subs.end(), natural_less);
	if (depth < 32) for (const auto &s : subs) list_folder(full + L"\\" + s, rel + L"/" + s, out, depth + 1);
}

static std::vector<std::wstring> babies_of(const std::wstring &root)
{
	std::vector<std::wstring> out;
	for (const wchar_t *h : HOMES) {
		std::vector<std::wstring> here; WIN32_FIND_DATAW d; HANDLE f = FindFirstFileW(lp(root + L"\\" + h + L"\\*").c_str(), &d);
		if (f == INVALID_HANDLE_VALUE) continue;
		do { std::wstring n = d.cFileName; if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !hidden(n) && ends_with(n, L".baby")) here.push_back(n.substr(0, n.size() - 5)); } while (FindNextFileW(f, &d));
		FindClose(f);
		for (const auto &n : here) if (std::none_of(out.begin(), out.end(), [&](const std::wstring &o) { return lower(o) == lower(n); })) out.push_back(n);
	}
	std::sort(out.begin(), out.end(), natural_less);
	return out;
}

static std::wstring profile_path(const std::wstring &root, const std::wstring &baby, const std::wstring &kind) { return root + L"\\" + SECTIONS[1] + L"\\" + PROFILES + L"\\" + baby + kind; }

static std::string list_babies(const std::wstring &root)
{
	std::string out;
	for (const auto &n : babies_of(root)) {
		std::string photo = "null"; WIN32_FILE_ATTRIBUTE_DATA d;
		for (const wchar_t *k : PROFILE_KINDS) {
			if (!GetFileAttributesExW(lp(profile_path(root, n, k)).c_str(), GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
			photo = "[" + std::to_string((unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow) + ", " + std::to_string(seconds_of(d.ftLastWriteTime)) + "]";
			break;
		}
		out += (out.empty() ? "{\"name\": " : ", {\"name\": ") + quoted(n) + ", \"photo\": " + photo + "}";
	}
	return out;
}

static std::string list_library(const std::wstring &root, Listing &l, const std::wstring &undo = L"")
{
	std::string names;
	for (const wchar_t *s : SECTIONS) {
		names += (names.empty() ? "" : ", ") + quoted(s);
		list_folder(root + L"\\" + s, s, l);
	}
	return "{\"sections\": [" + names + "], \"folders\": [" + l.folders + "], \"photos\": [" + l.photos + "], \"babies\": [" + list_babies(root) + "], \"undo\": " + (undo.empty() ? "null" : quoted(undo)) + "}";
}

static std::wstring safe_path(const std::wstring &root, const std::wstring &rel)
{
	std::wstring out = root;
	for (size_t at = 0, n = 0; at <= rel.size(); n++) {
		size_t end = rel.find(L'/', at);
		if (end == std::wstring::npos) end = rel.size();
		std::wstring part = rel.substr(at, end - at);
		if (hidden(part) || part.back() == L'.' || part.back() == L' ' || part.find_first_of(L"\\:*?\"<>|") != std::wstring::npos) return L"";
		for (wchar_t c : part) if (c < 0x20) return L"";
		if (n == 0 && part != SECTIONS[0] && part != SECTIONS[1]) return L"";
		out += L"\\" + part;
		at = end + 1;
	}
	return out;
}

static std::wstring photo_path(const std::wstring &root, const std::wstring &rel) { return photo_kind(rel) ? safe_path(root, rel) : L""; }
