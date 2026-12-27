#include "profiles.h"
#include <stdio.h>
#include <string.h>
#include "petza_forms.h"

static const std::wstring DIR_NAME = PZW_PROFILES_DIR, FILE_NAME = PZW_PROFILE_FILE, DEFAULT_NAME = PZW_PROFILE_DEFAULT, UNNAMED = PZW_PROFILE_UNNAMED;
#define PS_MAX_NAME 20
#define PS_MAX_FILE (8u << 20)

static std::string utf8(const std::wstring &w)
{
	int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL); std::string s(n > 0 ? n : 0, 0);
	if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
	return s;
}
static std::wstring wide(const std::string &s, UINT cp)
{
	int n = MultiByteToWideChar(cp, 0, s.c_str(), (int)s.size(), NULL, 0); std::wstring w(n > 0 ? n : 0, 0);
	if (n > 0) MultiByteToWideChar(cp, 0, s.c_str(), (int)s.size(), &w[0], n);
	return w;
}
static bool is_dir(const std::wstring &p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static bool is_file(const std::wstring &p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static std::string err(const char *what) { char t[200]; _snprintf(t, 199, "%s (Windows error %lu)", what, GetLastError()); t[199] = 0; return t; }

static std::string escaped(const std::wstring &w)
{
	std::string o;
	for (char c : utf8(w)) {
		if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;";
		else if ((unsigned char)c >= 32 || c == '\t' || c == '\n' || c == '\r') o += c;
	}
	return o;
}
std::string ps_xml(const Profile &p)
{
	std::string s = "<?xml version=\"1.0\"?>\r\n<Profile><ProfileName>" + escaped(p.name) + "</ProfileName><Description>" + escaped(p.description) + "</Description>";
	if (!p.icon.empty()) s += "<Icon>" + pi_base64(pi_bmp(p.icon)) + "</Icon>";
	return s + "</Profile>\r\n";
}
static bool text_of(const std::wstring &x, size_t from, const std::wstring &tag, std::wstring &out)
{
	size_t a = from, e;
	out.clear();
	for (;; a++) {
		a = x.find(L"<" + tag, a);
		if (a == std::wstring::npos) return false;
		wchar_t c = a + tag.size() + 1 < x.size() ? x[a + tag.size() + 1] : 0;
		if (c == L'>' || c == L'/' || c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') break;
	}
	e = x.find(L'>', a);
	if (e == std::wstring::npos) return false;
	if (x[e - 1] == L'/') return true;
	for (a = e + 1; a < x.size();) {
		if (x[a] == L'<') {
			if (x.compare(a, 9, L"<![CDATA[") == 0) { e = x.find(L"]]>", a); if (e == std::wstring::npos) return false; out += x.substr(a + 9, e - a - 9); a = e + 3; continue; }
			return x.compare(a, tag.size() + 2, L"</" + tag) == 0;
		}
		if (x[a] == L'&') {
			std::wstring n; e = x.find(L';', a);
			if (e == std::wstring::npos || e - a > 10) return false;
			n = x.substr(a + 1, e - a - 1);
			if (n == L"amp") out += L'&'; else if (n == L"lt") out += L'<'; else if (n == L"gt") out += L'>'; else if (n == L"quot") out += L'"'; else if (n == L"apos") out += L'\'';
			else if (n.size() > 1 && n[0] == L'#') {
				unsigned long v = n[1] == L'x' ? wcstoul(n.c_str() + 2, NULL, 16) : wcstoul(n.c_str() + 1, NULL, 10);
				if (v > 0xFFFF && v <= 0x10FFFF) { v -= 0x10000; out += (wchar_t)(0xD800 + (v >> 10)); out += (wchar_t)(0xDC00 + (v & 0x3FF)); } else if (v && v <= 0xFFFF) out += (wchar_t)v;
			} else return false;
			a = e + 1; continue;
		}
		out += x[a++];
	}
	return false;
}
bool ps_read_xml(const std::string &b, Profile &p)
{
	std::wstring x, icon; size_t root; Profile r;
	if (b.size() >= 2 && (unsigned char)b[0] == 0xFF && (unsigned char)b[1] == 0xFE) x.assign((const wchar_t *)(b.data() + 2), (b.size() - 2) / 2);
	else {
		std::string head = b.substr(0, 120); UINT cp = CP_UTF8;
		if (head.find("indows-125") != std::string::npos || head.find("INDOWS-125") != std::string::npos) cp = CP_ACP;
		x = wide(b.compare(0, 3, "\xEF\xBB\xBF") == 0 ? b.substr(3) : b, cp);
	}
	root = x.find(L"<Profile>"); if (root == std::wstring::npos) root = x.find(L"<Profile ");
	if (root == std::wstring::npos) return false;
	root += 8;
	text_of(x, root, L"ProfileName", r.name); text_of(x, root, L"Description", r.description);
	if (text_of(x, root, L"Icon", icon) && !icon.empty()) { std::string i = pi_unbase64(utf8(icon)); if (!pi_load_memory(i.data(), i.size(), r.icon)) r.icon = PiImage(); }
	p.name = r.name; p.description = r.description; p.icon = r.icon;
	return true;
}

static bool read_file(const std::wstring &path, std::string &b)
{
	HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); DWORD n, got = 0; bool ok = false;
	if (h == INVALID_HANDLE_VALUE) return false;
	n = GetFileSize(h, NULL);
	if (n && n <= PS_MAX_FILE) { b.resize(n); ok = ReadFile(h, &b[0], n, &got, NULL) && got == n; }
	CloseHandle(h);
	return ok;
}
static bool write_file(const std::wstring &path, const std::string &b, std::string &why)
{
	std::wstring t = path + L".new"; HANDLE h = CreateFileW(t.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); DWORD n = 0; bool ok;
	if (h == INVALID_HANDLE_VALUE) { why = err("the profile's file could not be made"); return false; }
	ok = WriteFile(h, b.data(), (DWORD)b.size(), &n, NULL) && n == b.size();
	if (!ok) why = err("the profile's file could not be written");
	CloseHandle(h);
	if (ok && !MoveFileExW(t.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { why = err("the profile's file could not be replaced"); ok = false; }
	if (!ok) DeleteFileW(t.c_str());
	return ok;
}

static std::wstring dir_of(const ProfileStore &s, const Profile &p) { return s.root + L"\\" + (p.active ? s.adopted : DIR_NAME + L"\\" + p.folder); }

static std::wstring free_folder(const ProfileStore &s, const std::wstring &name)
{
	std::wstring n, base = s.root + L"\\" + DIR_NAME; size_t a, b; wchar_t t[16];
	if (!is_dir(base)) CreateDirectoryW(base.c_str(), NULL);
	for (wchar_t c : name) if (c >= 32 && !wcschr(L"\\/:*?\"<>|", c)) n += c;
	a = n.find_first_not_of(L' '); b = n.find_last_not_of(L' ');
	n = a == std::wstring::npos ? L"" : n.substr(a, b - a + 1);
	n = n.substr(0, PS_MAX_NAME);
	while (!n.empty() && (n.back() == L'.' || n.back() == L' ')) n.pop_back();
	if (n.empty()) n = UNNAMED;
	if (GetFileAttributesW((base + L"\\" + n).c_str()) == INVALID_FILE_ATTRIBUTES) return n;
	for (int i = 0; ; i++) { _snwprintf(t, 16, L"%d", i); if (GetFileAttributesW((base + L"\\" + n + t).c_str()) == INVALID_FILE_ATTRIBUTES) return n + t; }
}

void ps_load(ProfileStore &s, bool make)
{
	WIN32_FIND_DATAW fd; HANDLE h; std::string b, why; std::wstring base = s.root + L"\\" + DIR_NAME + L"\\", mine = s.root + L"\\" + s.adopted;
	s.list.clear();
	h = FindFirstFileW((base + L"*").c_str(), &fd);
	if (h != INVALID_HANDLE_VALUE) {
		do {
			Profile p; std::wstring n = fd.cFileName;
			if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n == L"." || n == L".." || !is_file(base + n + L"\\" + FILE_NAME)) continue;
			if (!read_file(base + n + L"\\" + FILE_NAME, b) || !ps_read_xml(b, p)) { if (s.log) s.log("petza port: profiles: %ls\\%ls cannot be read: that profile is not shown", n.c_str(), FILE_NAME.c_str()); continue; }
			p.folder = n; s.list.push_back(p);
		} while (FindNextFileW(h, &fd));
		FindClose(h);
	}
	if (is_file(mine + L"\\" + FILE_NAME)) {
		Profile p;
		if (read_file(mine + L"\\" + FILE_NAME, b) && ps_read_xml(b, p)) { p.active = true; p.folder = s.adopted; s.list.insert(s.list.begin(), p); }
		else if (s.log) s.log("petza port: profiles: the %ls in \"%ls\" cannot be read: the babies in the game are shown without a profile", FILE_NAME.c_str(), s.adopted.c_str());
	} else if (make) {
		Profile p; p.name = DEFAULT_NAME; p.active = true; p.folder = s.adopted;
		if (!is_dir(mine)) return;
		if (write_file(mine + L"\\" + FILE_NAME, ps_xml(p), why)) s.list.insert(s.list.begin(), p);
		else if (s.log) s.log("petza port: profiles: the babies in the game got no profile: %s", why.c_str());
	}
}
int ps_active(const ProfileStore &s) { for (size_t i = 0; i < s.list.size(); i++) if (s.list[i].active) return (int)i; return -1; }

std::vector<std::wstring> ps_babies(const ProfileStore &s, int i)
{
	std::vector<std::wstring> r; WIN32_FIND_DATAW fd; HANDLE h;
	if (i < 0 || i >= (int)s.list.size()) return r;
	h = FindFirstFileW((dir_of(s, s.list[i]) + L"\\*.baby").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return r;
	do {
		std::wstring n = fd.cFileName; size_t k = n.rfind(L'.');
		if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && k != std::wstring::npos && _wcsicmp(n.c_str() + k, L".baby") == 0) r.push_back(n.substr(0, k));
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return r;
}

bool ps_create(ProfileStore &s, const std::wstring &name, const std::wstring &description, const PiImage &icon, std::string &why)
{
	Profile p; std::wstring d;
	p.name = name; p.description = description; p.icon = icon; pi_trim(p.icon, 64, 64);
	p.folder = free_folder(s, name); d = dir_of(s, p);
	if (!CreateDirectoryW(d.c_str(), NULL)) { why = err("the profile's folder could not be made"); return false; }
	if (!write_file(d + L"\\" + FILE_NAME, ps_xml(p), why)) { RemoveDirectoryW(d.c_str()); return false; }
	s.list.push_back(p);
	return true;
}
bool ps_change(ProfileStore &s, int i, const std::wstring &name, const std::wstring &description, const PiImage &icon, std::string &why)
{
	Profile p;
	if (i < 0 || i >= (int)s.list.size()) { why = "there is no such profile"; return false; }
	p = s.list[i]; p.name = name; p.description = description; p.icon = icon; pi_trim(p.icon, 64, 64);
	if (!write_file(dir_of(s, p) + L"\\" + FILE_NAME, ps_xml(p), why)) return false;
	s.list[i] = p;
	return true;
}

bool ps_switch(ProfileStore &s, int i, std::string &why)
{
	std::wstring mine = s.root + L"\\" + s.adopted, base = s.root + L"\\" + DIR_NAME + L"\\", want, kept; int now = ps_active(s); bool left = false;
	if (i < 0 || i >= (int)s.list.size()) { why = "there is no such profile"; return false; }
	if (i == now) return true;
	want = base + s.list[i].folder;
	if (!is_dir(want)) { why = "that profile's folder is not there any more"; return false; }
	if (is_dir(mine)) {
		if (now < 0 && RemoveDirectoryW(mine.c_str())) kept.clear();
		else {
			Profile d; if (now < 0) d.name = DEFAULT_NAME;
			if (now < 0 && !write_file(mine + L"\\" + FILE_NAME, ps_xml(d), why)) return false;
			kept = free_folder(s, now < 0 ? d.name : s.list[now].name);
			if (!MoveFileExW(mine.c_str(), (base + kept).c_str(), 0)) { why = err("the babies in the game could not be moved out of its folder"); if (now < 0) DeleteFileW((mine + L"\\" + FILE_NAME).c_str()); return false; }
			left = true;
		}
	}
	if (!MoveFileExW(want.c_str(), mine.c_str(), 0)) {
		why = err("the chosen babies could not be moved into the game's folder");
		if (left && !MoveFileExW((base + kept).c_str(), mine.c_str(), 0)) why += err("; and the ones that were there could not be put back");
		else if (left && now < 0) DeleteFileW((mine + L"\\" + FILE_NAME).c_str());
		else if (!left) CreateDirectoryW(mine.c_str(), NULL);
		return false;
	}
	if (s.log) s.log("petza port: profiles: \"%ls\" is in the game now%s%ls", s.list[i].name.c_str(), left ? "; the babies that were are in PetzAProfiles\\" : "", left ? kept.c_str() : L"");
	if (now >= 0) { s.list[now].active = false; s.list[now].folder = kept; }
	else if (left) { Profile d; d.name = DEFAULT_NAME; d.folder = kept; s.list.push_back(d); }
	s.list[i].active = true; s.list[i].folder = s.adopted;
	return true;
}
