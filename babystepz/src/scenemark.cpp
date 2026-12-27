#include "scenemark.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define MARK_TYPE       "TXT"
#define MARK_NAME       "BABYSTEPZ_SCENE"
#define MARK_VERSION    "1"
#define MARK_MOST       0x40000u
#define NAME_MOST       49u
#define SAID_MOST       60
#define STRING_BACKDROP 1002u

static const char *const WEATHERS[SW_COUNT] = { "sunny", "cloudy", "rain", "thunder", "snow", "blizzard" };

struct Said {
	std::string *log; int n;
	void say(int line, const char *fmt, ...)
	{
		char b[600]; va_list ap;
		if (!log || n > SAID_MOST) return;
		if (n++ == SAID_MOST) { *log += "... and more\n"; return; }
		if (line) { _snprintf(b, sizeof(b) - 1, "line %d: ", line); b[sizeof(b) - 1] = 0; *log += b; }
		va_start(ap, fmt); _vsnprintf(b, sizeof(b) - 1, fmt, ap); va_end(ap); b[sizeof(b) - 1] = 0;
		*log += b; *log += "\n";
	}
};

static bool same(const std::string &a, const std::string &b) { return !_stricmp(a.c_str(), b.c_str()); }
static bool good_name(const std::string &s)
{
	if (s.empty() || s.size() > NAME_MOST) return false;
	for (size_t i = 0; i < s.size(); i++) { const char c = s[i]; if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false; }
	return true;
}
struct Row { int line; std::vector<std::string> c; };
static std::vector<Row> rows(const char *text, size_t n)
{
	std::vector<Row> r; int line = 0;
	for (size_t at = 0; at < n; ) {
		size_t end = at; while (end < n && text[end] != '\n') end++;
		std::string s(text + at, end - at); at = end + 1; line++;
		while (!s.empty() && (s[s.size() - 1] == '\r' || s[s.size() - 1] == '\t' || s[s.size() - 1] == ' ')) s.erase(s.size() - 1);
		if (s.empty()) continue;
		Row w; w.line = line;
		for (size_t a = 0; ; ) {
			const size_t tab = s.find('\t', a); std::string c = s.substr(a, tab == std::string::npos ? tab : tab - a);
			while (!c.empty() && c[0] == ' ') c.erase(0, 1);
			while (!c.empty() && c[c.size() - 1] == ' ') c.erase(c.size() - 1);
			w.c.push_back(c);
			if (tab == std::string::npos) break;
			a = tab + 1;
		}
		r.push_back(w);
	}
	return r;
}

static bool when(const SceneMark &m, const Row &w, size_t a, SceneLine *l, Said *s)
{
	const std::string &season = w.c[a], &time = w.c[a + 1], &weather = w.c[a + 2];
	l->line = w.line; l->season = l->night = l->weather = -1;
	if (season != "*" && (l->season = scenemark_season(m, season)) < 0) { s->say(w.line, "the scene has no season \"%s\"", season.c_str()); return false; }
	if (same(time, "day")) l->night = 0; else if (same(time, "night")) l->night = 1;
	else if (time != "*") { s->say(w.line, "\"%s\" is neither day nor night nor *", time.c_str()); return false; }
	for (int i = 0; i < SW_COUNT; i++) if (same(weather, WEATHERS[i])) l->weather = i;
	if (l->weather < 0 && weather != "*") { s->say(w.line, "\"%s\" is no weather", weather.c_str()); return false; }
	return true;
}
static bool covers(const SceneLine &a, const SceneLine &b)
{
	return (a.season < 0 || a.season == b.season) && (a.night < 0 || a.night == b.night) && (a.weather < 0 || a.weather == b.weather);
}
static bool can_be(const SceneMark &m, const SceneLine &l)
{
	bool rain = m.seasons.empty(), snow = false;
	for (size_t i = 0; i < m.seasons.size(); i++) if (l.season < 0 || l.season == (int)i) { if (m.seasons[i].snow) snow = true; else rain = true; }
	return l.weather < SW_RAIN || (l.weather >= SW_SNOW ? snow : rain);
}
static void drop_covered(std::vector<SceneLine> *v, Said *s)
{
	std::vector<SceneLine> good;
	for (size_t k = 0; k < v->size(); k++) {
		const SceneLine &l = (*v)[k]; size_t i = 0;
		while (i < good.size() && !(same(good[i].strip, l.strip) && covers(good[i], l))) i++;
		if (i < good.size()) s->say(l.line, "never used: line %d comes first and fits all of it", good[i].line); else good.push_back(l);
	}
	v->swap(good);
}
static void keep(const SceneMark &m, std::vector<SceneLine> *v, const SceneLine &l, Said *s)
{
	if (!can_be(m, l)) { s->say(l.line, "never used: there is no %s in that season", WEATHERS[l.weather]); return; }
	v->push_back(l);
}

static bool parse(const char *text, size_t n, SceneMark *m, Said &s)
{
	std::string normal; int normalLine = 0; bool fallsSaid = false, dressSaid = false;
	*m = SceneMark();
	if (n > MARK_MOST) { s.say(0, "the mark is too long (%u bytes)", (unsigned)n); return false; }
	while (n && !text[n - 1]) n--;
	if (n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) { text += 3; n -= 3; }
	if (memchr(text, 0, n)) { s.say(0, "the mark is not plain text (is it saved as Unicode? It has to be code page 1252)"); return false; }
	const std::vector<Row> r = rows(text, n);
	if (r.empty() || r[0].c[0] != MARK_NAME) { s.say(r.empty() ? 0 : r[0].line, "the mark does not begin with " MARK_NAME); return false; }
	if (r[0].c.size() != 2 || r[0].c[1] != MARK_VERSION) { s.say(r[0].line, "this Babystepz knows version " MARK_VERSION " of the mark, and this is \"%s\"", r[0].c.size() > 1 ? r[0].c[1].c_str() : ""); return false; }

	for (size_t i = 1; i < r.size(); i++) {
		const Row &w = r[i]; SceneSeason e;
		if (!same(w.c[0], "season")) continue;
		if (w.c.size() != 3 || w.c[1].empty() || w.c[1] == "*") { s.say(w.line, "a season is: season, its name, rain or snow"); continue; }
		if (scenemark_season(*m, w.c[1]) >= 0) { s.say(w.line, "the season \"%s\" is there twice", w.c[1].c_str()); continue; }
		if (!same(w.c[2], "rain") && !same(w.c[2], "snow")) { s.say(w.line, "\"%s\" is neither rain nor snow", w.c[2].c_str()); continue; }
		e.name = w.c[1]; e.snow = same(w.c[2], "snow"); m->seasons.push_back(e);
	}
	for (size_t i = 1; i < r.size(); i++) {
		const Row &w = r[i]; const std::string &k = w.c[0]; SceneLine l;
		if (same(k, "season")) continue;
		if (same(k, "normal")) {
			if (w.c.size() != 2 || normalLine) { s.say(w.line, normalLine ? "there is a \"normal\" line already" : "normal has one season after it"); continue; }
			normal = w.c[1]; normalLine = w.line;
		} else if (same(k, "falls")) {
			if (fallsSaid || w.c.size() != 2 || (!same(w.c[1], "all") && !same(w.c[1], "none"))) { s.say(w.line, fallsSaid ? "there is a \"falls\" line already" : "falls has all or none after it"); continue; }
			m->falls = same(w.c[1], "all"); fallsSaid = true;
		} else if (same(k, "dressing_room")) {
			if (dressSaid || w.c.size() != 2 || (!same(w.c[1], "yes") && !same(w.c[1], "no"))) { s.say(w.line, dressSaid ? "there is a \"dressing_room\" line already" : "dressing_room has yes or no after it"); continue; }
			m->dressingRoom = same(w.c[1], "yes"); dressSaid = true;
		} else if (same(k, "backdrop")) {
			if (w.c.size() != 5) { s.say(w.line, "a backdrop is: backdrop, season, day or night, weather, its bitmap"); continue; }
			if (!when(*m, w, 1, &l, &s)) continue;
			if (!good_name(w.c[4]) || same(w.c[4], "none")) { s.say(w.line, "\"%s\" is no name for a bitmap", w.c[4].c_str()); continue; }
			l.picture = w.c[4]; keep(*m, &m->backdrops, l, &s);
		} else if (same(k, "animation")) {
			if (w.c.size() != 6) { s.say(w.line, "an animation is: animation, its filmstrip, season, day or night, weather, the filmstrip to show"); continue; }
			if (!good_name(w.c[1]) || !good_name(w.c[5])) { s.say(w.line, "\"%s\" is no name for a filmstrip", (good_name(w.c[1]) ? w.c[5] : w.c[1]).c_str()); continue; }
			if (!when(*m, w, 2, &l, &s)) continue;
			l.strip = w.c[1]; l.picture = same(w.c[5], "none") ? "" : w.c[5]; keep(*m, &m->animations, l, &s);
		} else s.say(w.line, "\"%s\" is not known", k.c_str());
	}
	if (!fallsSaid) s.say(0, "there is no \"falls\" line: no rain or snow will fall in it");
	if (!m->seasons.empty()) {
		if ((m->normal = scenemark_season(*m, normal)) < 0) {
			m->normal = 0;
			if (normalLine) s.say(normalLine, "the scene has no season \"%s\"; %s is the normal one", normal.c_str(), m->seasons[0].name.c_str());
			else s.say(0, "there is no \"normal\" line; %s is the normal season", m->seasons[0].name.c_str());
		}
	} else if (normalLine) s.say(normalLine, "the scene has no seasons");
	return true;
}
bool scenemark_parse(const char *text, size_t n, SceneMark *m, std::string *log)
{
	Said s = { log, 0 };
	if (!parse(text, n, m, s)) return false;
	drop_covered(&m->backdrops, &s); drop_covered(&m->animations, &s);
	return true;
}

struct Res { const unsigned char *p; unsigned n; };
static Res res(HMODULE h, const char *name, const char *type)
{
	Res r = { NULL, 0 }; HRSRC f = FindResourceA(h, name, type); HGLOBAL g = f ? LoadResource(h, f) : NULL;
	if (g && (r.p = (const unsigned char *)LockResource(g)) != NULL) r.n = SizeofResource(h, f);
	return r;
}
static int at2(const unsigned char *p) { return *(const short *)p; }
static int at4(const unsigned char *p) { return *(const int *)p; }

struct Bmp { const unsigned char *table; unsigned colors; int w, h; };
static bool bmp(const Res &r, Bmp *b)
{
	if (!r.p || r.n < 54 || r.p[0] != 'B' || r.p[1] != 'M' || at4(r.p + 14) != 40 || at2(r.p + 28) != 8 || at4(r.p + 30) != 0) return false;
	b->colors = at4(r.p + 46) ? (unsigned)at4(r.p + 46) & 0xFFFFu : 256u; b->table = r.p + 54; b->w = at4(r.p + 18); b->h = at4(r.p + 22);
	const unsigned off = 54u + 4u * b->colors;
	return b->colors <= 256 && b->w > 0 && b->w <= 8192 && b->h && abs(b->h) <= 8192 && off <= r.n && ((unsigned)(b->w + 3) & ~3u) * (unsigned)abs(b->h) <= r.n - off;
}
static bool game_colors(const Bmp &b, const unsigned char *game)
{
	if (b.colors < 255) return false;
	for (unsigned i = 1; i < 255; i++) if (memcmp(b.table + 4 * i, game + 4 * i, 3)) return false;
	return true;
}

static int pictures(const Res &h) { const int n = h.n >= 12 ? at2(h.p + 4) : 0; return n > 0 && h.n == 12u + 40u * n ? n : 0; }
static const unsigned char *picture(const Res &h, int i) { return h.p + 12 + 40 * i; }
static unsigned picture_bytes(const unsigned char *p) { const int w = at2(p + 4) - at2(p), h = at2(p + 6) - at2(p + 2); return w > 0 && h > 0 ? ((unsigned)(w + 3) & ~3u) * (unsigned)h : 0; }
static bool inside(const unsigned char *p, const Res &pixels) { const unsigned from = (unsigned)at4(p + 36), size = picture_bytes(p); return size && from <= pixels.n && size <= pixels.n - from; }
static int group_end(const Res &h, int n, int i) { for (i++; i < n && !picture(h, i)[16]; i++) { } return i; }

static bool strip_fits(const Res &ah, const Res &ap, const Res &bh, const Res &bp, std::string *why)
{
	const int an = pictures(ah), bn = pictures(bh); char t[200];
	if (!an || !ap.p) { *why = "the plain filmstrip cannot be read"; return false; }
	if (!bn || !bp.p) { *why = "it cannot be read"; return false; }
	for (int i = 0; i < an; i++) if (!inside(picture(ah, i), ap)) { *why = "the plain filmstrip is damaged"; return false; }
	for (int i = 0; i < bn; i++) if (!inside(picture(bh, i), bp)) { *why = "it is damaged"; return false; }
	for (int a = 0; a < an; a = group_end(ah, an, a)) {
		const unsigned char *g = picture(ah, a); int b = 0;
		while (b < bn && _strnicmp((const char *)g + 16, (const char *)picture(bh, b) + 16, 12)) b = group_end(bh, bn, b);
		if (b >= bn) { _snprintf(t, sizeof(t) - 1, "it has no group \"%.12s\"", (const char *)g + 16); t[sizeof(t) - 1] = 0; *why = t; return false; }
		const int ae = group_end(ah, an, a), be = group_end(bh, bn, b), last = ae - a - 1;
		for (int k = 0; k <= last; k++) {
			const unsigned char *p = picture(ah, a + k), *q = picture(bh, b + (last ? (k * (be - b - 1) + last / 2) / last : 0));
			if (memcmp(p, q, 8)) {
				_snprintf(t, sizeof(t) - 1, "in group \"%.12s\" a picture is at %d,%d to %d,%d and the plain one at %d,%d to %d,%d", (const char *)g + 16, at2(q), at2(q + 2), at2(q + 4), at2(q + 6), at2(p), at2(p + 2), at2(p + 4), at2(p + 6));
				t[sizeof(t) - 1] = 0; *why = t; return false;
			}
		}
	}
	return true;
}

bool scenemark_has(HMODULE file) { return file && FindResourceA(file, MARK_NAME, MARK_TYPE) != NULL; }

static bool dressing(HMODULE file)
{
	const Res t = res(file, MARK_NAME, MARK_TYPE); SceneMark m; Said s = { NULL, 0 };
	return t.p && parse((const char *)t.p, t.n, &m, s) && m.dressingRoom;
}
bool scenemark_dressing_room(HMODULE file)
{
	if (!scenemark_has(file)) return false;
	__try { return dressing(file); }
	__except (EXCEPTION_EXECUTE_HANDLER) { }
	return false;
}

static bool read(HMODULE file, const unsigned char *gameColors, SceneMark *m, std::string *log)
{
	const Res t = res(file, MARK_NAME, MARK_TYPE); char plain[64] = ""; Bmp p, b; std::vector<SceneLine> good; std::string why; Said s = { log, 0 };
	if (!t.p) return false;
	if (!parse((const char *)t.p, t.n, m, s)) return false;
	if (LoadStringA(file, STRING_BACKDROP, plain, sizeof(plain)) <= 0 || !bmp(res(file, plain, "BMP"), &p)) { s.say(0, "the plain backdrop was not found (string %u names it) or is no bitmap of 256 colors", STRING_BACKDROP); m->backdrops.clear(); }
	else if (gameColors && !game_colors(p, gameColors)) s.say(0, "the plain backdrop %s has a color table of its own, and the game will change its colors", plain);
	for (size_t i = 0; i < m->backdrops.size(); i++) {
		const SceneLine &l = m->backdrops[i]; const Res r = res(file, l.picture.c_str(), "BMP");
		if (!r.p) { s.say(l.line, "there is no bitmap %s in the file", l.picture.c_str()); continue; }
		if (!bmp(r, &b)) { s.say(l.line, "%s is no bitmap of 256 colors, or is not all there", l.picture.c_str()); continue; }
		if (b.w != p.w || b.h != p.h) { s.say(l.line, "%s is %dx%d, and the plain backdrop is %dx%d", l.picture.c_str(), b.w, b.h, p.w, p.h); continue; }
		if (gameColors && !game_colors(b, gameColors)) s.say(l.line, "%s has a color table of its own, and the game will change its colors", l.picture.c_str());
		good.push_back(l);
	}
	m->backdrops.swap(good); good.clear();
	for (size_t i = 0; i < m->animations.size(); i++) {
		const SceneLine &l = m->animations[i]; const char *a = l.strip.c_str(), *c = l.picture.empty() ? a : l.picture.c_str(); const Res h = res(file, a, "FLH"), x = res(file, c, "FLH");
		if (!h.p) { s.say(l.line, "there is no filmstrip %s in the file", a); continue; }
		if (!x.p) { s.say(l.line, "there is no filmstrip %s in the file", c); continue; }
		if (!strip_fits(h, res(file, a, "FLM"), x, res(file, c, "FLM"), &why)) { s.say(l.line, "%s cannot take the place of %s: %s", c, a, why.c_str()); continue; }
		good.push_back(l);
	}
	m->animations.swap(good);
	drop_covered(&m->backdrops, &s); drop_covered(&m->animations, &s);
	return true;
}
static void nothing(SceneMark *m, std::string *log) { *m = SceneMark(); if (log) *log += "the file is damaged: reading it failed\n"; }
bool scenemark_read(HMODULE file, const unsigned char *gameColors, SceneMark *m, std::string *log)
{
	if (!scenemark_has(file)) { nothing(m, NULL); return false; }
	__try { return read(file, gameColors, m, log); }
	__except (EXCEPTION_EXECUTE_HANDLER) { }
	nothing(m, log);
	return false;
}

int scenemark_season(const SceneMark &m, const std::string &name)
{
	for (size_t i = 0; i < m.seasons.size(); i++) if (same(m.seasons[i].name, name)) return (int)i;
	return -1;
}
int scenemark_weather(const SceneMark &m, int season, int house)
{
	const bool snow = season >= 0 && season < (int)m.seasons.size() && m.seasons[season].snow;
	return house <= HW_SUNNY ? SW_SUNNY : house == HW_CLOUDY ? SW_CLOUDY : house == HW_WET ? (snow ? SW_SNOW : SW_RAIN) : (snow ? SW_BLIZZARD : SW_THUNDER);
}
const char *scenemark_weather_name(int weather) { return weather >= 0 && weather < SW_COUNT ? WEATHERS[weather] : "?"; }
bool scenemark_has_night(const SceneMark &m)
{
	for (size_t i = 0; i < m.backdrops.size(); i++) if (m.backdrops[i].night == 1) return true;
	for (size_t i = 0; i < m.animations.size(); i++) if (m.animations[i].night == 1) return true;
	return false;
}
static bool fits(const SceneLine &l, const SceneLook &k) { return (l.season < 0 || l.season == k.season) && (l.night < 0 || l.night == (k.night ? 1 : 0)) && (l.weather < 0 || l.weather == k.weather); }
std::string scenemark_backdrop(const SceneMark &m, const SceneLook &look, bool *drawn)
{
	if (drawn) *drawn = false;
	for (size_t i = 0; i < m.backdrops.size(); i++) if (fits(m.backdrops[i], look)) { if (drawn) *drawn = m.backdrops[i].night == 1; return m.backdrops[i].picture; }
	return "";
}
std::vector<std::string> scenemark_strips(const SceneMark &m)
{
	std::vector<std::string> v;
	for (size_t i = 0; i < m.animations.size(); i++) {
		bool there = false;
		for (size_t j = 0; j < v.size(); j++) there |= same(v[j], m.animations[i].strip);
		if (!there) v.push_back(m.animations[i].strip);
	}
	return v;
}
bool scenemark_strip(const SceneMark &m, const std::string &strip, const SceneLook &look, std::string *picture, bool *none)
{
	for (size_t i = 0; i < m.animations.size(); i++) {
		const SceneLine &l = m.animations[i];
		if (!same(l.strip, strip) || !fits(l, look)) continue;
		*picture = l.picture; *none = l.picture.empty();
		return true;
	}
	picture->clear(); *none = false;
	return false;
}
