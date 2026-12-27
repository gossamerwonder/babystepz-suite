#pragma once
#include "babyzfile.h"
#include <bcrypt.h>
#include <deque>
#include <memory>
#include <thread>

static const wchar_t SPARE[] = L"Taken out", BEFORE[] = L"Before Babystepz", ORIGINALS[] = L"Original Clothes", STAND_STILL[] = L"Windows wouldn't allow that, so nothing was changed. Is one of those files open in another program?";
static const wchar_t *const NEEDED[] = { L"toyz/red picture frame.toy", L"toyz/food blob.toy", L"toyz/block.toy", L"toyz/milk bottle.toy", L"toyz/veggies food bowl.toy",
	L"toyz/banana food jar.toy", L"toyz/carrot food jar.toy", L"toyz/medicine bottle.toy", L"toyz/sponge.toy", L"toyz/flowers.toy",
	L"clothes/left bubble hip pants.clo", L"clothes/bubble pants center.clo", L"clothes/right bubble hip pants.clo",
	L"area/attic.env", L"area/back yard.env", L"area/clothes closet.env", L"area/family room.env", L"area/kitchen.env", L"area/nursery.env", L"area/playroom.env" };

static const wchar_t *const BABYSTEPZ[] = { L"!babystepz.toy", L"babystepz.toy" };
static const wchar_t *const LEFT_ALONE[] = { L"!babystepz.toy", L"babystepz.toy", L"brightz.toy", L"skinz.toy", L"memoryz.toy", L"!planner.toy", L"babybookwindow.toy" };

static bool left_alone(const std::wstring &file) { for (auto n : LEFT_ALONE) if (file == n) return true; return false; }
static bool needed(const std::wstring &slot) { for (auto n : NEEDED) if (slot == n) return true; return false; }
static bool has(const Strs &v, const std::wstring &s) { return std::find(v.begin(), v.end(), s) != v.end(); }
static bool is_folder(const std::wstring &id) { return !id.empty() && id.back() == L'/'; }
static Strs split(const std::wstring &s, wchar_t by)
{
	Strs out(1);
	for (wchar_t c : s) if (c == by) out.push_back(L""); else out.back() += c;
	return out;
}
static std::wstring joined(const Strs &v, const wchar_t *with) { std::wstring out; for (size_t i = 0; i < v.size(); i++) out += (i ? with : L"") + v[i]; return out; }
static std::wstring slashes(std::wstring s) { std::replace(s.begin(), s.end(), L'/', L'\\'); return s; }
static Strs unique(const Strs &v) { Strs out; Set seen; for (const auto &s : v) if (seen.insert(s).second) out.push_back(s); return out; }
static std::wstring folder_of(const std::wstring &id)
{
	size_t at = id.find(L'/');
	if (starts(id, L"lib/")) at = id.find(L'/', at + 1);
	return id.substr(0, at + 1);
}
static std::wstring shown_name(const std::wstring &file)
{
	std::wstring s = file.substr(0, file.size() - ext_of(file).size());
	for (wchar_t &c : s) if (c >= 0xF020 && c <= 0xF027) c = L"\"*/<>?\\|"[c - 0xF020];
	return s;
}
static std::wstring random_id()
{
	unsigned char b[4]; wchar_t s[9];
	BCryptGenRandom(NULL, b, 4, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
	swprintf_s(s, L"%02x%02x%02x%02x", b[0], b[1], b[2], b[3]);
	return s;
}

static const int MONTHS[] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static int day_of(const std::wstring &md)
{
	int m = 0, d = 0, n = 0, end = 0;
	if (swscanf_s(md.c_str(), L"%2d-%2d%n", &m, &d, &end) != 2 || end != (int)md.size() || m < 1 || m > 12 || d < 1 || d > MONTHS[m - 1]) return 0;
	for (int i = 1; i < m; i++) n += MONTHS[i - 1];
	return n + d;
}
static std::wstring date_of(int day)
{
	int m = 0; wchar_t b[32];
	while (day > MONTHS[m]) day -= MONTHS[m++];
	swprintf_s(b, L"%02d-%02d", m + 1, day);
	return b;
}

static const char INI_BLANK[] = " \t\n\v\f\r\x1c\x1d\x1e\x1f";
struct Setting { size_t line; std::string key, value; };
static bool ini_head(const std::string &s, bool &inside)
{
	if (s.size() < 2 || s[0] != '[' || s.back() != ']') return false;
	inside = lower_bytes(trimmed_of(s.substr(1, s.size() - 2), INI_BLANK)) == "memoryz";
	return true;
}
static std::vector<std::string> ini_lines(const std::string &t, std::vector<Setting> &have)
{
	std::vector<std::string> lines; bool inside = false;
	for (const auto &l : tag_lines(t)) lines.push_back(t.substr(l.a, l.b - l.a));
	for (size_t n = 0; n < lines.size(); n++) {
		std::string s = trimmed_of(lines[n], INI_BLANK); size_t eq = s.find('=');
		if (ini_head(s, inside) || !inside || eq == std::string::npos || s[0] == ';') continue;
		have.push_back({ n, lower_bytes(trimmed_of(s.substr(0, eq), INI_BLANK)), trimmed_of(s.substr(eq + 1), INI_BLANK) });
	}
	return lines;
}
static std::string ini_set(const std::string &text, const std::vector<std::pair<std::string, std::string>> &values, const std::string &day)
{
	std::vector<Setting> have; auto lines = ini_lines(text, have); std::vector<std::string> add; size_t crlf = 0, lf = 0;
	for (size_t i = 0; i < text.size(); i++) if (text[i] == '\n') { lf++; crlf += i && text[i - 1] == '\r'; }
	std::string nl = 2 * crlf >= lf ? "\r\n" : "\n";
	for (const auto &v : values) {
		bool there = false;
		for (const auto &h : have) if (h.key == v.first) {
			std::string &l = lines[h.line]; size_t at = l.find('=') + 1; there = true;
			while (at < l.size() && l[at] && strchr(" \t\v\f\x1c\x1d\x1e\x1f", l[at])) at++;
			size_t end = std::min(l.find_first_of("\r\n", at), l.size());
			l = l.substr(0, at) + v.second + l.substr(end);
		}
		if (!there) add.push_back(v.first + "=" + v.second + nl);
	}
	if (!add.empty()) {
		size_t end = std::string::npos; bool inside = false;
		add.insert(add.begin(), "; Added by the Planner on " + day + ":" + nl);
		for (size_t n = 0; n < lines.size(); n++) {
			std::string s = trimmed_of(lines[n], INI_BLANK); bool was = inside;
			if (ini_head(s, inside) && was) break;
			if (inside && !s.empty()) end = n;
		}
		if (end == std::string::npos) { end = lines.size() - 1; add.insert(add.begin(), "[memoryz]" + nl); }
		if (!lines.empty()) {
			if (lines[end].find_last_of("\r\n") == std::string::npos) lines[end] += nl;
			add.insert(add.begin(), nl);
		}
		lines.insert(lines.begin() + (lines.empty() ? 0 : end + 1), add.begin(), add.end());
	}
	std::string out; for (const auto &l : lines) out += l;
	return out;
}

struct Found { std::wstring name; bool dir, link; unsigned long long size, time; };
static unsigned long long file_time(const FILETIME &t) { return (((unsigned long long)t.dwHighDateTime << 32 | t.dwLowDateTime) - 116444736000000000ull) * 100; }
static std::vector<Found> look_in(const std::wstring &dir)
{
	std::vector<Found> out; WIN32_FIND_DATAW d;
	HANDLE f = FindFirstFileExW(lp(dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
	if (f == INVALID_HANDLE_VALUE) return out;
	do if (d.cFileName[0] != L'.') out.push_back({ d.cFileName, (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0,
		(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && d.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT,
		(unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow, file_time(d.ftLastWriteTime) });
	while (FindNextFileW(f, &d));
	FindClose(f);
	return out;
}
static bool stat_of(const std::wstring &p, unsigned long long &size, unsigned long long &time)
{
	WIN32_FILE_ATTRIBUTE_DATA d;
	if (!GetFileAttributesExW(lp(p).c_str(), GetFileExInfoStandard, &d)) return false;
	size = (unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow; time = file_time(d.ftLastWriteTime);
	return true;
}
static void remove_file(const std::wstring &p) { if (exists(p)) { SetFileAttributesW(lp(p).c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(lp(p).c_str()); } }
static void remove_tree(const std::wstring &dir)
{
	std::vector<std::wstring> files, subs;
	names_in(dir, files, subs);
	for (const auto &f : files) remove_file(dir + L"\\" + f);
	for (const auto &s : subs) remove_tree(dir + L"\\" + s);
	RemoveDirectoryW(lp(dir).c_str());
}
static bool any_files(const std::wstring &dir)
{
	std::vector<std::wstring> files, subs;
	names_in(dir, files, subs);
	for (const auto &s : subs) if (files.empty() && any_files(dir + L"\\" + s)) return true;
	return !files.empty();
}
static std::string sha256(const std::wstring &p)
{
	std::string d, out(32, 0);
	if (!read_file(p, d, 512 << 20) || BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, (PUCHAR)d.data(), (ULONG)d.size(), (PUCHAR)&out[0], 32) != 0) throw DiskError();
	return out;
}

static std::string info_text(const Info &i)
{
	if (i.addon) return "{\"addon\": true}";
	if (!i.bad.empty()) return "{\"bad\": " + quoted(i.bad) + "}";
	std::string s = "{\"name\": " + quoted(i.name) + ", \"shown\": " + quoted(i.shown) + ", \"cls\": " + quoted(i.cls) + ", \"number\": " + std::to_string(i.number);
	if (i.autoNight) s += ", \"auto\": true";
	if (i.seasonsRead) s += ", \"seasons\": " + quoted_list(i.seasons) + (i.normal.empty() ? "" : ", \"normal\": " + quoted(i.normal));
	if (i.counted) { s += ", \"more\": ["; for (size_t n = 0; n < i.more.size(); n++) s += (n ? ", " : "") + std::to_string(i.more[n]); s += "]"; }
	if (!i.shelf.empty()) s += ", \"shelf\": " + quoted_list(i.shelf);
	if (i.w) s += ", \"w\": " + std::to_string(i.w) + ", \"h\": " + std::to_string(i.h);
	if (!i.colors.empty()) s += ", \"colors\": " + quoted_list(i.colors);
	if (i.looked) s += ", \"looks\": " + quoted_list(i.looks);
	if (!i.cats.empty()) s += ", \"cats\": " + quoted_list(i.cats);
	if (!i.untaggable.empty()) s += ", \"untaggable\": " + quoted(i.untaggable);
	return s + "}";
}
static Info info_of(const J &j)
{
	Info i;
	i.addon = j[L"addon"].yes(); i.bad = j[L"bad"].str(); i.name = j[L"name"].str(); i.shown = j[L"shown"].str(); i.cls = j[L"cls"].str(); i.number = (int)j[L"number"].n;
	i.counted = j[L"more"].kind == J::List; for (const auto &m : j[L"more"].items) i.more.push_back((int)m.n);
	i.autoNight = j[L"auto"].yes(); i.shelf = j[L"shelf"].strs(); i.w = (int)j[L"w"].n; i.h = (int)j[L"h"].n; i.colors = j[L"colors"].strs(); i.cats = j[L"cats"].strs(); i.untaggable = j[L"untaggable"].str(); i.looked = j[L"looks"].kind == J::List; i.looks = j[L"looks"].strs();
	i.seasonsRead = j[L"seasons"].kind == J::List; i.seasons = j[L"seasons"].strs(); i.normal = j[L"normal"].str();
	return i;
}
