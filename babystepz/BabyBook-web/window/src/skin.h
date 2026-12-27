#pragma once
#include "store.h"

struct SkinFolder { std::wstring id, name; };
static const wchar_t *const CLASSIC = L"classic";

static std::wstring skinz_dir(const std::wstring &game) { return game + L"\\Resource\\Skinz"; }

static bool skin_id_ok(const std::wstring &s)
{
	if (s.empty() || s.front() == L' ' || s.back() == L' ' || _wcsicmp(s.c_str(), CLASSIC) == 0) return false;
	for (wchar_t c : s) if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L' ' || c == L'-' || c == L'_')) return false;
	return true;
}

static std::wstring skin_name(const std::wstring &rcss, std::wstring id)
{
	std::string css; size_t at, a, b; const size_t none = std::string::npos;
	if (read_file(rcss, css, 16384) && (at = css.find("--skin-name:")) != none && (a = css.find('"', at)) != none && (b = css.find('"', a + 1)) != none &&
	    css.find(';', at) > b && b > a + 1 && b - a <= 60) return wide(css.substr(a + 1, b - a - 1), CP_UTF8);
	bool first = true;
	for (wchar_t &c : id) { if (c == L'-' || c == L'_') c = L' '; if (first) c = towupper(c); first = c == L' '; }
	return id;
}

static std::vector<SkinFolder> skin_folders(const std::wstring &game)
{
	std::vector<SkinFolder> all; WIN32_FIND_DATAW d; std::wstring dir = skinz_dir(game) + L"\\";
	HANDLE h = FindFirstFileW(lp(dir + L"*").c_str(), &d);
	if (h == INVALID_HANDLE_VALUE) return all;
	do {
		std::wstring id = d.cFileName, rcss = dir + id + L"\\skin.rcss";
		if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && skin_id_ok(id) && exists(rcss) && !is_dir(rcss)) all.push_back({ id, skin_name(rcss, id) });
	} while (FindNextFileW(h, &d));
	FindClose(h);
	std::sort(all.begin(), all.end(), [](const SkinFolder &a, const SkinFolder &b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
	return all;
}

static std::string in_attribute(const std::string &s)
{
	std::string o;
	for (char c : s) if (c == '&') o += "&amp;"; else if (c == '"') o += "&quot;"; else if (c == '<') o += "&lt;"; else o += c;
	return o;
}

struct Skin {
	std::wstring worn, own, skinz;
	std::vector<SkinFolder> all;
	std::wstring find(const std::wstring &name) const
	{
		if (_wcsicmp(name.c_str(), CLASSIC) == 0) return CLASSIC;
		for (const SkinFolder &s : all) if (_wcsicmp(s.id.c_str(), name.c_str()) == 0) return s.id;
		return L"";
	}
	std::string json() const
	{
		std::string s = "{\"skin\": " + quoted(worn) + ", \"own\": " + quoted(own) + ", \"skinz\": " + (skinz.empty() ? "false" : "true") + ", \"skins\": [{\"id\": \"classic\", \"name\": \"Classic\"}";
		for (const SkinFolder &k : all) s += ", {\"id\": " + quoted(k.id) + ", \"name\": " + quoted(k.name) + "}";
		return s + "]}";
	}
	std::string dress(std::string page, const std::string &more = "") const
	{
		const bool folder = worn != CLASSIC; std::string at = "skins/" + utf8(worn) + "/";
		for (size_t i = 0; (i = at.find(' ', i)) != std::string::npos; i += 3) at.replace(i, 1, "%20");
		auto put = [&](const char *mark, const std::string &s) { size_t i = page.find(mark); if (i != std::string::npos) page.replace(i, strlen(mark), s); };
		auto link = [&](const char *file) { return folder ? "<link class=\"skin\" rel=\"stylesheet\" href=\"" + at + file + "\">" : std::string(); };
		put("data-skin=\"classic\"", "data-skin=" + quoted(worn) + (folder ? " class=\"dialog\"" : "") + " data-wear=\"" + in_attribute(json()) + "\"" + more);
		put("<!--skin.rcss-->", link("skin.rcss"));
		put("<!--page.css-->", link("page.css"));
		return page;
	}
};

static std::wstring one_word(const std::wstring &path)
{
	std::string s;
	if (!read_file(path, s, 512)) return L"";
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? L"" : wide(s.substr(a, b - a + 1), CP_ACP);
}

static Skin skin_now(const std::wstring &game, const wchar_t *own)
{
	Skin k; std::wstring dir = skinz_dir(game) + L"\\";
	k.all = skin_folders(game);
	if (!k.all.empty()) {
		std::wstring says = one_word(dir + L"skin.txt"), first = k.all[0].id;
		for (const SkinFolder &s : k.all) if (_wcsicmp(s.id.c_str(), first.c_str()) < 0) first = s.id;
		k.skinz = skin_id_ok(says) ? k.find(says) : L"";
		if (k.skinz.empty()) k.skinz = k.find(L"milk");
		if (k.skinz.empty()) k.skinz = first;
	}
	k.own = k.find(one_word(dir + own));
	k.worn = !k.own.empty() ? k.own : !k.skinz.empty() ? k.skinz : CLASSIC;
	return k;
}

static std::string choose_skin(const std::wstring &game, const wchar_t *own, const std::string &body, int &code)
{
	std::wstring dir = skinz_dir(game), file = dir + L"\\" + own, why;
	try {
		std::wstring asked = wide(body, CP_UTF8), name = JsonReader(asked).value()[L"skin"].str(), id = skin_now(game, own).find(name);
		if (!name.empty() && id.empty()) throw Refused{ L"There is no skin with that name." };
		if (name.empty()) { if (!DeleteFileW(file.c_str()) && GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES) throw DiskError{}; }
		else {
			CreateDirectoryW((game + L"\\Resource").c_str(), NULL); CreateDirectoryW(dir.c_str(), NULL);
			replace_file(file, utf8(id) + "\r\n");
		}
		code = 200;
		return skin_now(game, own).json();
	}
	catch (const Refused &r) { why = r.why; }
	catch (const DiskError &) { why = L"Windows wouldn't let that skin be remembered."; }
	code = 409;
	return "{\"error\": " + quoted(why) + "}";
}

static bool skin_file(const std::wstring &game, const std::wstring &p, std::string &body, const wchar_t *&type)
{
	static const struct { const wchar_t *end, *type; } KINDS[] = {
		{ L".css", L"text/css" }, { L".rcss", L"text/css" }, { L".png", L"image/png" }, { L".jpg", L"image/jpeg" }, { L".jpeg", L"image/jpeg" }, { L".gif", L"image/gif" },
		{ L".bmp", L"image/bmp" }, { L".webp", L"image/webp" }, { L".svg", L"image/svg+xml" }, { L".woff2", L"font/woff2" }, { L".ttf", L"font/ttf" } };
	size_t cut = p.find(L'/');
	if (cut == std::wstring::npos || !skin_id_ok(p.substr(0, cut))) return false;
	std::wstring full = skinz_dir(game) + L"\\" + p.substr(0, cut);
	for (size_t a = cut + 1, b; a <= p.size(); a = b + 1) {
		b = (std::min)(p.find(L'/', a), p.size());
		std::wstring part = p.substr(a, b - a);
		if (part.empty() || part[0] == L'.') return false;
		for (wchar_t c : part) if (c < 0x20 || wcschr(L"\\:*?\"<>|", c)) return false;
		full += L"\\" + part;
	}
	type = NULL;
	for (const auto &k : KINDS) if (ends_with(p, k.end)) type = k.type;
	if (!type) return false;
	if (read_file(full, body)) return true;
	body.clear();
	return _wcsicmp(p.c_str() + cut + 1, L"page.css") == 0;
}
