#pragma once
#include "json.h"

static const wchar_t *const COLORS[] = { L"black", L"gray", L"white", L"red", L"orange", L"yellow", L"green", L"blue", L"purple", L"pink", L"tan", L"brown" };
static const wchar_t *const KINDS[] = { L"Clothes", L"Toyz", L"Area" };
static const wchar_t *const ENDS[] = { L".clo", L".toy", L".env" };
static const wchar_t *const ROOMS[] = { L"Attic", L"Back Yard", L"Clothes Closet", L"Family Room", L"Kitchen", L"Nursery", L"Playroom" };
static const size_t MAX_CATS = 8, CAT_LEN = 47;
struct Shelf { int kind; DWORD bit; const wchar_t *name; };
static const Shelf SHELVES[] = { { 0, 0x2000, L"Tops" }, { 0, 0x100000, L"Bottoms" }, { 0, 0x200000, L"Socks" }, { 0, 0x800000, L"Diapers" }, { 0, 0x400000, L"Everything else" },
	{ 1, 0x1000, L"Playroom" }, { 1, 0x8000, L"Kitchen" }, { 1, 0x4000, L"Medicine cabinet" }, { 1, 0x10000, L"Bookshelf" }, { 1, 0x20000, L"Records" }, { 1, 0x40000, L"Attic" } };

struct BadFile { std::wstring why; };
static const wchar_t NOT_OURS[] = L"it is not a Babyz file";

static const wchar_t *room_of(int number) { return number >= 5000 && number <= 5006 ? ROOMS[number - 5000] : nullptr; }

static bool blank(wchar_t c)
{
	return (c >= 9 && c <= 13) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
	       c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
static wchar_t letter(wchar_t c) { return c; }
static wchar_t letter(char c) { return (unsigned char)c; }
template <class S> static S trimmed(const S &s, bool left = true)
{
	size_t a = 0, b = s.size();
	while (left && a < b && blank(letter(s[a]))) a++;
	while (b > a && blank(letter(s[b - 1]))) b--;
	return s.substr(a, b - a);
}
static std::string trimmed_of(const std::string &s, const char *these)
{
	size_t a = s.find_first_not_of(these);
	return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(these) - a + 1);
}
static std::string lower_bytes(std::string s)
{
	for (char &c : s) { unsigned char u = (unsigned char)c; if ((u >= 'A' && u <= 'Z') || (u >= 0xC0 && u <= 0xDE && u != 0xD7)) c = (char)(u + 32); }
	return s;
}
static std::wstring from_ansi(const std::string &s)
{
	std::wstring w = wide(s, 1252);
	for (wchar_t &c : w) if (c >= 0x80 && c < 0xA0) c = 0xFFFD;
	return w;
}
static bool to_ansi(const std::wstring &w, std::string &out)
{
	BOOL lost = FALSE; bool ok = true;
	int n = WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
	out.assign(n, 0);
	if (n) WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, w.c_str(), (int)w.size(), &out[0], n, NULL, &lost);
	for (wchar_t c : w) ok &= c < 0x80 || c >= 0xA0;
	return ok && !lost;
}

struct Name {
	int id; std::wstring text;
	bool operator==(const Name &o) const { return id == o.id && text == o.text; }
	bool operator<(const Name &o) const { return text != o.text ? text < o.text : id < o.id; }
	LPCWSTR win() const { return text.empty() ? MAKEINTRESOURCEW(id) : text.c_str(); }
};
static Name named(const wchar_t *t) { return { 0, t }; }
static Name numbered(int n) { return { n, L"" }; }

class Resources {
	typedef unsigned long long Big;
	struct Entry { Name kind, name; Big at; DWORD size; WORD lang; };
	struct Section { DWORD size, va, raw, at; };
	std::string d; std::vector<Section> sections; std::vector<Entry> list; Big base = 0; int seen = 0;

	template <class T> T num(Big at) const { T v; if (at + sizeof(T) > d.size()) throw BadFile{ NOT_OURS }; memcpy(&v, d.data() + at, sizeof(T)); return v; }
	Big offset(DWORD v) const
	{
		for (const auto &s : sections) if (s.va <= v && v < (Big)s.va + std::max(s.size, s.raw)) return (Big)v - s.va + s.at;
		throw BadFile{ L"its resources are damaged" };
	}
	template <class F> void entries(Big at, F each)
	{
		int n = num<WORD>(base + at + 12) + num<WORD>(base + at + 14);
		for (int i = 0; i < n; i++) {
			DWORD name = num<DWORD>(base + at + 16 + 8 * (Big)i), to = num<DWORD>(base + at + 20 + 8 * (Big)i); Name k = numbered((int)name);
			if (++seen > 100000) throw BadFile{ NOT_OURS };
			if (name & 0x80000000) {
				Big p = base + (name & 0x7FFFFFFF); WORD len = num<WORD>(p); std::wstring w(len, 0);
				if (p + 2 + 2 * len > d.size()) throw BadFile{ NOT_OURS };
				memcpy(&w[0], d.data() + p + 2, 2 * len);
				if (len) LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, w.c_str(), len, &w[0], len, NULL, NULL, 0);
				k = { 0, w };
			}
			each(k, to);
		}
	}
	const Entry *find(const Name &kind, const Name &name) const { for (const auto &e : list) if (e.name == name && e.kind == kind) return &e; return nullptr; }
public:
	explicit Resources(const std::wstring &path)
	{
		if (!read_file(path, d, 512 << 20)) throw DiskError();
		if (d.empty()) throw BadFile{ L"the file is empty" };
		Big pe = num<DWORD>(60);
		if (d.compare(0, 2, "MZ") != 0 || pe + 4 > d.size() || d.compare((size_t)pe, 4, std::string("PE\0\0", 4)) != 0) throw BadFile{ NOT_OURS };
		WORD n = num<WORD>(pe + 6), opt = num<WORD>(pe + 20);
		if (num<WORD>(pe + 24) != 0x10B) throw BadFile{ L"it is not a 32-bit file" };
		DWORD rva = num<DWORD>(pe + 24 + 96 + 16);
		for (int i = 0; i < n; i++) sections.push_back(num<Section>(pe + 24 + opt + 40 * i + 8));
		if (!rva) return;
		base = offset(rva);
		entries(0, [&](const Name &kind, DWORD a) { entries(a & 0x7FFFFFFF, [&](const Name &name, DWORD b) { entries(b & 0x7FFFFFFF, [&](const Name &lang, DWORD c) {
			Big at = offset(num<DWORD>(base + c)); DWORD size = num<DWORD>(base + c + 4);
			if (!find(kind, name)) list.push_back({ kind, name, at, size, (WORD)lang.id });
		}); }); });
	}
	std::vector<Name> names(const wchar_t *kind) const { std::vector<Name> v; for (const auto &e : list) if (e.kind.text == kind) v.push_back(e.name); return v; }
	bool has(const Name &kind, const Name &name) const { return find(kind, name) != nullptr; }
	DWORD size(const Name &kind, const Name &name) const { auto e = find(kind, name); return e ? e->size : 0; }
	WORD lang(const Name &kind, const Name &name) const { auto e = find(kind, name); return e ? e->lang : 0; }
	std::string get(const Name &kind, const Name &name) const { auto e = find(kind, name); return e && e->at < d.size() ? d.substr((size_t)e->at, e->size) : ""; }
	size_t place(const Name &kind, const Name &name) const { auto e = find(kind, name); return e ? (size_t)e->at : 0; }
	std::map<std::pair<Name, Name>, std::string> all() const { std::map<std::pair<Name, Name>, std::string> m; for (const auto &e : list) m[{ e.kind, e.name }] = get(e.kind, e.name); return m; }
	std::wstring text(int number) const
	{
		std::string b = get(numbered(6), numbered(number / 16 + 1)); size_t i = 0; WORD n;
		for (int k = 0; i + 2 <= b.size(); k++, i += 2 + 2 * (size_t)n) {
			memcpy(&n, &b[i], 2);
			if (k != number % 16) continue;
			size_t len = std::min<size_t>(n, (b.size() - i - 2) / 2); std::wstring w(len, 0); auto edge = [](wchar_t c) { return c == L'\n' || c == L'\r' || c == 0 || c == L' '; };
			if (len) memcpy(&w[0], &b[i + 2], 2 * len);
			while (!w.empty() && edge(w.back())) w.pop_back();
			while (!w.empty() && edge(w.front())) w.erase(0, 1);
			return w;
		}
		return L"";
	}
};

struct Line { size_t a, b; std::string said; bool comment; };
static std::vector<Line> tag_lines(const std::string &t)
{
	std::vector<Line> out;
	for (size_t a = 0; a < t.size();) {
		size_t end = std::min(t.find_first_of("\r\n", a), t.size()), b = end;
		if (end < t.size()) b += t[end] == '\r' && end + 1 < t.size() && t[end + 1] == '\n' ? 2 : 1;
		std::string bare = t.substr(a, end - a), said = bare.substr(0, std::min(bare.find(';'), bare.find("//")));
		out.push_back({ a, b, trimmed_of(said, " \t"), said != bare });
		a = b;
	}
	return out;
}
static int tag_section(const std::string &line)
{
	size_t end = line.find(']');
	std::string s = end == std::string::npos ? "" : lower_bytes(trimmed(line.substr(1, end - 1)));
	return s == "colors" ? 1 : s == "category" ? 2 : 0;
}

static void read_tags(const std::string &whole, Strs &colors, std::vector<std::string> &cats)
{
	std::string text = whole.substr(0, whole.find('\0')); int sec = 0; bool began = false;
	colors.clear(); cats.clear();
	for (const auto &l : tag_lines(text)) {
		if (l.said.empty()) { if (began && !l.comment) sec = 0; continue; }
		if (l.said[0] == '[') { sec = tag_section(l.said); began = false; continue; }
		if (!sec || l.said[0] == '#') continue;
		began = true;
		std::string w;
		for (char c : (sec == 1 ? lower_bytes(l.said) : l.said) + ",") {
			if (c != ',' && !(sec == 1 && (c == ' ' || c == '\t'))) { w += c; continue; }
			if (sec == 1) {
				std::wstring name = wide(w == "grey" ? "gray" : w, 1252);
				for (auto k : COLORS) if (name == k && std::find(colors.begin(), colors.end(), name) == colors.end()) colors.push_back(name);
			}
			else {
				std::string one; bool have = false;
				for (char x : w) if (x != ' ' && x != '\t') one += x; else if (one.empty() || one.back() != ' ') one += ' ';
				one = trimmed(trimmed(one).substr(0, CAT_LEN), false);
				for (const auto &o : cats) have |= lower_bytes(o) == lower_bytes(one);
				if (!one.empty() && !have && cats.size() < MAX_CATS) cats.push_back(one);
			}
			w.clear();
		}
	}
}

static std::string write_tags(const std::string &whole, const Strs &colors, const std::vector<std::string> &cats)
{
	std::string body = whole.substr(0, whole.find('\0')), out; int sec = 0; bool began = false;
	for (const auto &l : tag_lines(body)) {
		if (l.said.empty()) { if (sec && began && !l.comment) sec = 0; }
		else if (l.said[0] == '[') { sec = tag_section(l.said); began = false; }
		else if (sec && l.said[0] != '#') began = true;
		if (!sec || (!l.said.empty() && l.said[0] == '#')) out += body.substr(l.a, l.b - l.a);
	}
	if (colors.empty() && cats.empty()) return out;
	out = out.substr(0, out.find_last_not_of("\r\n\t ") + 1) + "\r\n";
	if (!colors.empty()) { out += "\r\n[Colors]\r\n"; for (const auto &c : colors) out += utf8(c) + "\r\n"; }
	if (!cats.empty()) { out += "\r\n[Category]\r\n"; for (const auto &c : cats) out += c + "\r\n"; }
	return out;
}

static Name clothing_text(const Resources &r)
{
	auto n = r.names(L"CLZ");
	if (n.size() != 1) throw BadFile{ n.empty() ? L"it has no clothing text" : L"it has more than one clothing text" };
	return n[0];
}

static void put_resource(const std::wstring &path, const Name &kind, const Name &name, WORD lang, const std::string &data)
{
	auto before = Resources(path).all();
	HANDLE h = BeginUpdateResourceW(lp(path).c_str(), FALSE);
	bool ok = h && UpdateResourceW(h, kind.win(), name.win(), lang, (void *)data.data(), (DWORD)data.size());
	if (!h || !EndUpdateResourceW(h, !ok) || !ok) throw DiskError();
	before[{ kind, name }] = data;
	if (Resources(path).all() != before) throw BadFile{ L"it did not come out right" };
}

static void put_numbers(const std::wstring &path, const std::map<int, int> &now)
{
	std::string d, rec; size_t at; bool any = false;
	{ Resources r(path); rec = r.get(numbered(10), numbered(1003)); at = r.place(numbered(10), numbered(1003)); }
	if (!read_file(path, d, 512 << 20)) throw DiskError();
	for (size_t i = 68; i + 6 < rec.size(); i += 72) {
		WORD n; memcpy(&n, &rec[i], 2); auto to = now.find(n);
		if (to == now.end()) continue;
		n = (WORD)to->second; memcpy(&d[at + i], &n, 2); any = true;
	}
	if (!any) throw BadFile{ L"it did not come out right" };
	HANDLE f = CreateFileW(lp(path).c_str(), GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL); DWORD n = 0;
	if (f == INVALID_HANDLE_VALUE) throw DiskError();
	bool ok = WriteFile(f, d.data(), (DWORD)d.size(), &n, NULL) && n == d.size();
	CloseHandle(f);
	if (!ok) throw DiskError();
}

struct Film { int w = 0, h = 0, row = 0; std::string px; };
static Film film(const Resources &r, const Name &name)
{
	std::string head = r.get(named(L"FLH"), name), px = r.get(named(L"FLM"), name); WORD b[4]; DWORD at; Film f;
	if (head.size() < 28 || px.empty()) return f;
	memcpy(b, &head[12], 8); memcpy(&at, &head[20], 4);
	int w = b[2] - b[0], h = b[3] - b[1], row = (w + 3) & ~3;
	if (w < 1 || h < 1 || at + (unsigned long long)row * h > px.size()) return f;
	f.w = w; f.h = h; f.row = row; f.px = px.substr(at, (size_t)row * h);
	return f;
}
static bool shelf_film(const Resources &r, Name &out)
{
	auto n = r.names(L"FLH");
	for (const auto &x : n) if (x.text.size() >= 5 && x.text.compare(x.text.size() - 5, 5, L"_AWAY") == 0) { out = x; return true; }
	if (!n.empty()) out = n[0];
	return !n.empty();
}
static bool room_bmp(const Resources &r, Name &out)
{
	bool any = false; DWORD most = 0;
	for (const auto &x : r.names(L"BMP")) if (x.text != L"PALETTE") {
		DWORD s = r.size(named(L"BMP"), x);
		if (!any || s > most || (s == most && out < x)) { out = x; most = s; any = true; }
	}
	return any;
}

static std::string menu_key(const std::wstring &path)
{
	Name n = numbered(0); unsigned long long h = 0xCBF29CE484222325ull; char out[17]; std::string b;
	try { Resources r(path); if (room_bmp(r, n)) b = r.get(named(L"BMP"), n); }
	catch (DiskError) { return ""; }
	catch (const BadFile &) { return ""; }
	if (b.empty()) return "";
	for (unsigned char c : b) { h ^= c; h *= 0x100000001B3ull; }
	sprintf_s(out, "%016llx", h);
	return out;
}
static bool room_size(const std::wstring &path, int &w, int &h)
{
	Name n = numbered(0); std::string b; int ww, hh;
	try { Resources r(path); if (room_bmp(r, n)) b = r.get(named(L"BMP"), n); }
	catch (DiskError) { return false; }
	catch (const BadFile &) { return false; }
	if (b.size() < 26 || b[0] != 'B' || b[1] != 'M') return false;
	memcpy(&ww, &b[18], 4); memcpy(&hh, &b[22], 4);
	if (ww <= 0 || !hh) return false;
	w = ww; h = hh < 0 ? -hh : hh;
	return true;
}
static std::string base64(const std::string &b)
{
	static const char *const A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string o;
	for (size_t i = 0; i < b.size(); i += 3) {
		const unsigned v = (unsigned char)b[i] << 16 | (i + 1 < b.size() ? (unsigned char)b[i + 1] << 8 : 0) | (i + 2 < b.size() ? (unsigned char)b[i + 2] : 0);
		o += A[v >> 18 & 63]; o += A[v >> 12 & 63]; o += i + 1 < b.size() ? A[v >> 6 & 63] : '='; o += i + 2 < b.size() ? A[v & 63] : '=';
	}
	return o;
}
static bool unbase64(const std::string &s, std::string &out)
{
	unsigned v = 0; int bits = 0; size_t pad = 0; out.clear();
	if (s.size() % 4) return false;
	for (size_t i = 0; i < s.size(); i++) {
		const char c = s[i]; int d;
		if (c == '=') { if (i + 2 < s.size() || ++pad > 2) return false; continue; }
		if (pad) return false;
		d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
		if (d < 0) return false;
		v = v << 6 | (unsigned)d; bits += 6;
		if (bits >= 8) { bits -= 8; out += (char)(v >> bits & 255); }
	}
	return true;
}

static std::string bmp_palette(const std::string &b, const std::string &rest = "")
{
	WORD bits; DWORD head, n; std::string t;
	if (b.size() < 54) return "";
	memcpy(&bits, &b[28], 2); memcpy(&head, &b[14], 4); memcpy(&n, &b[46], 4);
	if (bits != 8) return "";
	if (!n || n > 256) n = 256;
	for (unsigned long long at = 14ull + head, i = 0; i < n; i++, at += 4) for (int k = 2; k >= 0; k--) if (at + k < b.size()) t += b[(size_t)at + k];
	if (t.size() < rest.size()) t += rest.substr(t.size());
	return t.size() == 768 ? t : "";
}
static std::string game_palette(const std::wstring &exe)
{
	std::string p = bmp_palette(Resources(exe).get(named(L"BMP"), named(L"PALETTE")));
	return p.empty() ? p : std::string(3, '\0') + p.substr(3, 762) + std::string(3, '\xff');
}

static std::string png(const Film &f, const std::string &palette)
{
	static DWORD table[256];
	if (!table[255]) for (DWORD i = 0; i < 256; i++) { DWORD c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >> 1) : c >> 1; table[i] = c; }
	auto big = [](DWORD v) { return std::string{ (char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v }; };
	auto chunk = [&](const char *kind, const std::string &d) {
		std::string s = kind + d; DWORD c = 0xFFFFFFFF;
		for (char x : s) c = table[(c ^ (unsigned char)x) & 255] ^ (c >> 8);
		return big((DWORD)d.size()) + s + big(~c);
	};
	std::string raw, z = "\x78\x01"; DWORD a = 1, b = 0;
	for (int y = f.h - 1; y >= 0; y--) { raw += '\0'; raw += f.px.substr((size_t)y * f.row, f.w); }
	for (char x : raw) { a = (a + (unsigned char)x) % 65521; b = (b + a) % 65521; }
	for (size_t i = 0; i < raw.size(); i += 65535) {
		WORD n = (WORD)std::min<size_t>(65535, raw.size() - i), no = (WORD)~n;
		z += (char)(i + n == raw.size()); z.append((char *)&n, 2); z.append((char *)&no, 2); z += raw.substr(i, n);
	}
	return "\x89PNG\r\n\x1a\n" + chunk("IHDR", big(f.w) + big(f.h) + std::string("\x08\x03\0\0\0", 5)) + chunk("PLTE", palette) +
	       chunk("tRNS", std::string(0xFD, '\xff') + std::string(1, '\0')) + chunk("IDAT", z + big(b << 16 | a)) + chunk("IEND", "");
}

static std::string picture(const std::wstring &path, const std::string &palette, const wchar_t *&type)
{
	Resources r(path); std::string own = bmp_palette(r.get(named(L"BMP"), named(L"PALETTE")), palette); Name n = numbered(0);
	if (ends_with(path, L".env")) {
		std::string b = room_bmp(r, n) ? r.get(named(L"BMP"), n) : "";
		if (!own.empty() && !bmp_palette(b, palette).empty()) {
			DWORD head, many; memcpy(&head, &b[14], 4); memcpy(&many, &b[46], 4);
			if (!many || many > 256) many = 256;
			for (DWORD i = 0; i < many; i++) for (int k = 0; k < 4; k++) { size_t at = 14 + (size_t)head + 4 * i + k; if (at < b.size()) b[at] = k < 3 ? own[3 * i + 2 - k] : 0; }
		}
		type = L"image/bmp";
		return b;
	}
	type = L"image/png";
	Film f; if (shelf_film(r, n)) f = film(r, n);
	return f.w ? png(f, own.empty() ? palette : own) : "";
}

static const char *const KNOB[] = {
	"...........??xxxxxx.........", "........?xxxxxxxxxxxxx......", "......?xxxxxxxxxxxxxxxx.....", ".....?xxoxxxxbbbxxxxxxxxx...",
	"....?xboxxbbbbbbbbxxxxxxxx..", "....xboxxbbbbbbbbbbxxxxxxx..", "...xxooxbbbbbbbbbbbxxxxxbxx.", "...xoobxbbbbbbbbbbbbxxxxbxx.",
	"..?xooxxbbbbbbbbbbbbxxxxxoxx", "..?xooxxbbbbbbbbbbbbxxxxxoxx", "..?xxbxxbbbbbbbbbbbbxxxxxobx", "...?xxxx?bbbbbbbbbbxxxxxxo?x",
	"....??xxxxbbbbbbb?xxxxxxboox", "......?xxxxxxx?xxxxxxxxxoo?x", ".......xxxxxxxxxxxxxxxxxoobx", ".......?xxxxxxxxxxxxxxxoooxx",
	"........xxxxxxxxxxxxxxooobxx", ".........xxxxxxxxxxxxooooxx.", "..........?xxxxxxxxxooooxx..", "...........??xxxbooooooxxx..",
	".............xxoooooobxxx...", "............xxooooobxxx.....", "............xoooooxxxx......" };
static const int KNOB_W = 28, KNOB_H = 23, WIRE_H = 31;
static const int WIRE[][4] = {
	{ -42, -21, 11, 20 }, { 11, 19, 0, 0 }, { 11, 20, 0, 0 }, { 10, 22, 0, 0 }, { 8, 23, 0, 0 }, { 7, 25, 0, 0 },
	{ 6, 26, 0, 0 }, { 4, 28, 0, 0 }, { 3, 29, 0, 0 }, { 2, 14, 18, 30 }, { 1, 12, 19, 31 }, { -1, 11, 20, 33 },
	{ -2, 10, 22, 34 }, { -3, 8, 23, 35 }, { -4, 7, 24, 37 }, { -6, 6, 26, 38 }, { -7, 5, 27, 40 }, { -8, 3, 28, 42 },
	{ -9, 2, 30, 43 }, { -10, 1, 31, 45 }, { -12, 1, 32, 48 }, { -12, 1, 32, 48 }, { -12, 1, 32, 48 }, { -12, 1, 32, 48 },
	{ -12, 48, 0, 0 }, { -12, 48, 0, 0 }, { -12, 48, 0, 0 }, { -12, 48, 0, 0 }, { -12, 48, 0, 0 }, { -12, 48, 0, 0 },
	{ -12, 48, 0, 0 } };

static int down(int a, int b) { return a / b - (a % b && (a < 0) != (b < 0)); }
static const wchar_t *color_name(int r, int g, int b)
{
	int hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b)), c = hi - lo;
	if (hi < 60) return L"black";
	if (lo >= 205 && c <= 40) return L"white";
	if (c <= 26 || c * 100 < hi * 16) return hi < 75 ? L"black" : lo < 205 ? L"gray" : L"white";
	int h = hi == r ? (down((g - b) * 60, c) + 360) % 360 : hi == g ? down((b - r) * 60, c) + 120 : down((r - g) * 60, c) + 240, pale = c * 100 / hi;
	if (h >= 345 || h < 12) return pale >= 62 ? L"red" : lo >= 100 && hi >= 180 ? L"pink" : hi < 150 ? L"brown" : L"red";
	if (h < 46) return pale < 48 ? (hi >= 165 ? L"tan" : L"brown") : hi < 215 ? L"brown" : h < 40 ? L"orange" : L"yellow";
	if (h < 70) return hi < 170 ? (h < 52 ? L"brown" : L"green") : pale < (h < 50 ? 42 : 30) ? L"tan" : L"yellow";
	if (h < 172) return L"green";
	if (h < 248) return h >= 236 && pale < 50 && hi >= 180 ? L"purple" : L"blue";
	if (h < 285) return L"purple";
	if (h < 318) return hi >= 225 ? L"pink" : L"purple";
	return hi >= 140 ? L"pink" : L"purple";
}

static int hanger(int w, int h, const std::string &kinds, int &left, int &top)
{
	auto kind = [&](int x, int y) { return x >= 0 && x < w && y >= 0 && y < h ? kinds[(size_t)y * w + x] : '.'; };
	int most = -1, seen = 0, right = 0;
	for (int t = -1; t <= 1; t++) for (int l = w / 2 - 20; l < w / 2 - 10; l++) {
		int n = 0;
		for (int y = 0; y < KNOB_H; y++) for (int x = 0; x < KNOB_W; x++) n += (KNOB[y][x] == '.') == (kind(x + l, y + t) == '.');
		if (n > most || (n == most && (l > left || (l == left && t > top)))) { most = n; left = l; top = t; }
	}
	if (most * 100 < KNOB_W * KNOB_H * 92) return 0;
	for (int y = 0; y < KNOB_H; y++) for (int x = 0; x < KNOB_W; x++) {
		char c = KNOB[y][x];
		if (c != '.' && c != '?' && x + left >= 0 && x + left < w && y + top >= 0 && y + top < h) { seen++; right += c == kind(x + left, y + top); }
	}
	return right * 100 >= seen * 80 ? 1 : -1;
}

static Strs main_colors(const Film &f, const std::string &palette)
{
	const wchar_t *names[256]; char kind[256]; bool grey[256]; int w = f.w, h = f.h, left = 0, top = 0, count[12] = {}, line[12] = {}, every = 0, lines = 0; std::string px, kinds;
	for (int i = 0; i < 256; i++) {
		int r = (BYTE)palette[3 * i], g = (BYTE)palette[3 * i + 1], b = (BYTE)palette[3 * i + 2], hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b));
		names[i] = color_name(r, g, b); grey[i] = hi - lo <= 45;
		kind[i] = i == 0xFD ? '.' : hi < 110 ? 'x' : lo >= 140 && grey[i] ? 'o' : 'b';
	}
	for (int y = h - 1; y >= 0; y--) px += f.px.substr((size_t)y * f.row, w);
	for (char p : px) kinds += kind[(BYTE)p];
	std::vector<char> skip(px.size(), 0); int at = hanger(w, h, kinds, left, top);
	if (at < 0) return {};
	if (at) for (int y = 0; y < KNOB_H + WIRE_H; y++) for (int x = 0; x < w; x++) {
		int a = x - left, yy = y + top; bool knob = y < KNOB_H; const int *s = WIRE[knob ? 0 : y - KNOB_H];
		if (yy < 0 || yy >= h) continue;
		size_t i = (size_t)yy * w + x;
		if (knob ? a >= 0 && a < KNOB_W : ((a >= s[0] && a < s[1]) || (a >= s[2] && a < s[3])) && grey[(BYTE)px[i]]) skip[i] = 1;
	}
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		size_t i = (size_t)y * w + x;
		if ((BYTE)px[i] == 0xFD || skip[i]) continue;
		bool edge = kinds[i] == 'x' && (!x || x == w - 1 || !y || y == h - 1 || kinds[i - 1] == '.' || kinds[i + 1] == '.' || kinds[i - w] == '.' || kinds[i + w] == '.');
		for (int k = 0; k < 12; k++) (edge ? line : count)[k] += names[(BYTE)px[i]] == std::wstring(COLORS[k]);
		(edge ? lines : every)++;
	}
	if (lines * 100 >= (lines + every) * 59) { for (int k = 0; k < 12; k++) count[k] += line[k]; every += lines; }
	int one = 0, two = -1;
	for (int k = 1; k < 12; k++) if (count[k] > count[one]) one = k;
	for (int k = 0; k < 12; k++) if (k != one && (two < 0 || count[k] > count[two])) two = k;
	if (count[one] * 2 <= every) return {};
	return count[two] * 5 >= every ? Strs{ COLORS[one], COLORS[two] } : Strs{ COLORS[one] };
}

struct Info {
	bool addon = false, autoNight = false; int number = 0, w = 0, h = 0; bool counted = false; std::vector<int> more;
	std::wstring bad, name, shown, cls, untaggable; Strs shelf, colors, cats, looks; bool looked = false;
	Strs seasons; std::wstring normal; bool seasonsRead = false;
};

static bool same_ascii(const std::string &a, const std::string &b)
{
	if (a.size() != b.size()) return false;
	for (size_t i = 0; i < a.size(); i++) { unsigned char x = a[i], y = b[i]; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return false; }
	return true;
}
static bool scene_mark(std::string d, Strs &seasons, std::wstring &normal)
{
	std::vector<std::vector<std::string>> rows; std::vector<std::string> own; const std::string *k = nullptr; bool said = false;
	seasons.clear(); normal.clear();
	if (d.size() > 0x40000) return false;
	while (!d.empty() && !d.back()) d.pop_back();
	if (d.compare(0, 3, "\xEF\xBB\xBF") == 0) d.erase(0, 3);
	if (d.find('\0') != std::string::npos) return false;
	for (size_t at = 0; at <= d.size(); ) {
		size_t e = d.find('\n', at); if (e == std::string::npos) e = d.size();
		std::string s = d.substr(at, e - at); at = e + 1;
		while (!s.empty() && (s.back() == '\r' || s.back() == '\t' || s.back() == ' ')) s.pop_back();
		if (s.empty()) continue;
		std::vector<std::string> w;
		for (size_t a = 0; ; ) {
			size_t tab = s.find('\t', a); std::string c = s.substr(a, tab == std::string::npos ? std::string::npos : tab - a);
			size_t x = c.find_first_not_of(' '), y = c.find_last_not_of(' ');
			w.push_back(x == std::string::npos ? "" : c.substr(x, y - x + 1));
			if (tab == std::string::npos) break;
			a = tab + 1;
		}
		rows.push_back(w);
	}
	if (rows.empty() || rows[0][0] != "BABYSTEPZ_SCENE" || rows[0].size() != 2 || rows[0][1] != "1") return false;
	for (size_t i = 1; i < rows.size(); i++) {
		const auto &w = rows[i]; bool twice = false;
		if (!same_ascii(w[0], "season") || w.size() != 3 || w[1].empty() || w[1] == "*") continue;
		for (const auto &x : own) twice |= same_ascii(x, w[1]);
		if (!twice) own.push_back(w[1]);
	}
	for (size_t i = 1; i < rows.size() && !said; i++) if (same_ascii(rows[i][0], "normal") && rows[i].size() == 2) {
		said = true;
		for (const auto &x : own) if (!k && same_ascii(x, rows[i][1])) k = &x;
	}
	if (own.empty()) return true;
	for (const auto &x : own) seasons.push_back(from_ansi(x));
	normal = from_ansi(k ? *k : own[0]);
	return true;
}

static Info look_inside(const std::wstring &path, int kind, const std::string &palette = "")
{
	Resources r(path); std::string rec = r.get(numbered(10), numbered(1003)); Info o, addon; Name n = numbered(0); WORD number; DWORD flags; Film f;
	addon.addon = true;
	if (rec.size() < 76) return addon;
	memcpy(&number, &rec[68], 2); memcpy(&flags, &rec[72], 4);
	o.number = number; o.shown = r.text(1000); o.name = r.text(1001);
	if (o.name.empty()) o.name = o.shown;
	for (size_t i = 4; i < 36 && rec[i]; i++) o.cls += letter(rec[i]);
	if (kind == 1) { o.counted = true; for (size_t i = 140; i + 5 < rec.size(); i += 72) { memcpy(&number, &rec[i], 2); o.more.push_back(number); } }
	if (kind == 2) {
		const bool mark = scene_mark(r.get(named(L"TXT"), named(L"BABYSTEPZ_SCENE")), o.seasons, o.normal);
		o.autoNight = r.has(named(L"TXT"), named(L"BABYSTEPZ_DAYNIGHT")) || mark; o.seasonsRead = true;
		return room_bmp(r, n) ? o : addon;
	}
	for (const auto &s : SHELVES) if (s.kind == kind && flags & s.bit) o.shelf.push_back(s.name);
	if (shelf_film(r, n)) f = film(r, n);
	if (!f.w) return kind == 1 ? addon : o;
	o.w = f.w; o.h = f.h;
	if (kind == 0 && !palette.empty()) { std::string own = bmp_palette(r.get(named(L"BMP"), named(L"PALETTE")), palette); o.looks = main_colors(f, own.empty() ? palette : own); o.looked = true; }
	if (kind == 0) try {
		std::vector<std::string> cats;
		read_tags(r.get(named(L"CLZ"), clothing_text(r)), o.colors, cats);
		for (const auto &c : cats) o.cats.push_back(from_ansi(c));
	} catch (const BadFile &e) { o.untaggable = e.why; }
	return o;
}
