#define NOMINMAX
#include <windows.h>
#include "settingscore.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <stdarg.h>

static const char SECTION[] = "memoryz";

const ScSetting SC_SETTINGS[] = {
	{ "stage_progression",        SC_BOOL,  { 1, 0 } },
	{ "walk_stage_gate",          SC_BOOL,  { 1, 0 } },
	{ "walk_rate_4_6",            SC_PCT,   { 100, 0 } },
	{ "walk_rate_7",              SC_PCT,   { 100, 0 } },
	{ "walk_rate_8",              SC_PCT,   { 100, 0 } },
	{ "walk_rate_9",              SC_PCT,   { 0, 0 } },
	{ "walk_stage_step",          SC_BOOL,  { 1, 0 } },
	{ "walk_step_unheld",         SC_PCT,   { 10, 0 } },
	{ "walk_step_held",           SC_PCT,   { 3, 0 } },
	{ "walk_step7_unheld",        SC_PCT,   { 6, 0 } },
	{ "walk_step7_held",          SC_PCT,   { 1, 0 } },
	{ "walk_step8_unheld",        SC_PCT,   { 4, 0 } },
	{ "walk_step8_held",          SC_PCT,   { 0, 0 } },
	{ "walk_stage_help",          SC_BOOL,  { 1, 0 } },
	{ "walk_stock_rise_pct",      SC_PCT,   { 25, 0 } },
	{ "walk_pack",                SC_BOOL,  { 1, 0 } },
	{ "learning",                 SC_BOOL,  { 1, 0 } },
	{ "goal_preference",          SC_BOOL,  { 1, 0 } },
	{ "goal_attitude_clamp",      SC_CLAMP, { 25, 75 } },
	{ "emotion_goal_delete",      SC_BOOL,  { 1, 0 } },
	{ "voice_in_host",            SC_BOOL,  { 1, 0 } },
	{ "voice_here_only",          SC_BOOL,  { 1, 0 } },
	{ "fetch",                    SC_BOOL,  { 1, 0 } },
	{ "fetch_containers",         SC_BOOL,  { 1, 0 } },
	{ "fetch_chest",              SC_BOOL,  { 1, 0 } },
	{ "fetch_closets",            SC_BOOL,  { 1, 0 } },
	{ "fetch_food",               SC_BOOL,  { 1, 0 } },
	{ "fetch_food_hungry_only",   SC_BOOL,  { 1, 0 } },
	{ "fetch_chance",             SC_PCT,   { 12, 0 } },
	{ "trace",                    SC_BOOL,  { 1, 0 } },
	{ "petza_no_poop",            SC_BOOL,  { 1, 0 } },
	{ "petza_diaper_reads_clean", SC_BOOL,  { 1, 0 } },
	{ "no_butterfly",             SC_BOOL,  { 0, 0 } },
	{ "no_bunny",                 SC_BOOL,  { 0, 0 } },
	{ "no_seasons",               SC_BOOL,  { 0, 0 } },
	{ "season",                   SC_NAME,  { 0, 0 } },
	{ "no_day_night",             SC_BOOL,  { 0, 0 } },
	{ "day_start",                SC_TIME,  { 360, 0 } },
	{ "night_start",              SC_TIME,  { 1140, 0 } },
	{ "night_scene_only",         SC_BOOL,  { 0, 0 } },
	{ "night_in_hue",             SC_HUE,   { 227, 0 } },
	{ "night_in_pct",             SC_PCT,   { 100, 0 } },
	{ "night_out_hue",            SC_HUE,   { 227, 0 } },
	{ "night_out_pct",            SC_PCT,   { 100, 0 } },
	{ "no_weather",               SC_BOOL,  { 0, 0 } },
	{ "dirt",                     SC_BOOL,  { 1, 0 } },
	{ "baby_bar",                 SC_BOOL,  { 1, 0 } },
	{ "infant_phase",             SC_BOOL,  { 1, 0 } },
	{ "walk_day_cap",             SC_BOOL,  { 1, 0 } },
	{ "infant_full_crawl",        SC_BOOL,  { 1, 0 } },
	{ "infant_stay",              SC_BOOL,  { 1, 0 } },
	{ "infant_milk_only",         SC_BOOL,  { 1, 0 } },
	{ "infant_people",            SC_BOOL,  { 1, 0 } },
	{ "infant_voices",            SC_BOOL,  { 1, 0 } },
	{ "infant_no_learning",       SC_BOOL,  { 1, 0 } },
	{ "infant_baby_talk",         SC_BOOL,  { 1, 0 } },
	{ "infant_touch_drop",        SC_BOOL,  { 1, 0 } },
	{ "infant_toy_joy",           SC_BOOL,  { 1, 0 } },
	{ "infant_rocking",           SC_BOOL,  { 1, 0 } },
	{ "infant_small_toys",        SC_BOOL,  { 1, 0 } },
	{ "infant_lying",             SC_BOOL,  { 1, 0 } },
	{ "infant_read_to",           SC_BOOL,  { 1, 0 } },
	{ "infant_practice",          SC_INT,   { 12, 0 },  1, 200 },
	{ "infant_entry_wait_s",      SC_INT,   { 20, 0 },  1, 600 },
	{ "infant_no_bottle_trips",   SC_BOOL,  { 1, 0 } },
	{ "infant_hunger_cry",        SC_BOOL,  { 1, 0 } },
	{ "infant_hunger_check_s",    SC_INT,   { 15, 0 },  1, 600 },
	{ "infant_talk_gap_s",        SC_INT,   { 20, 0 },  1, 3600 },
	{ "infant_rock_gap_s",        SC_INT,   { 10, 0 },  1, 3600 },
	{ "infant_small_size",        SC_INT,   { 50, 0 },  0, 99 },
	{ "infant_lie_flat",          SC_BOOL,  { 1, 0 } },
	{ "infant_lie_rest_s",        SC_INT,   { 3, 0 },   0, 600 },
	{ "infant_stretch_gap_s",     SC_INT,   { 20, 0 },  0, 3600 },
	{ "infant_read_gap_s",        SC_INT,   { 5, 0 },   1, 3600 },
	{ "infant_sit",               SC_BOOL,  { 1, 0 } },
	{ "infant_seats",             SC_BOOL,  { 1, 0 } },
	{ "infant_no_crawl",          SC_BOOL,  { 1, 0 } },
	{ "belly_crawl_idles",        SC_BOOL,  { 1, 0 } },
	{ "infant_flip",              SC_BOOL,  { 1, 0 } },
	{ "infant_play",              SC_BOOL,  { 1, 0 } },
	{ "infant_play_s",            SC_INT,   { 18, 0 },  3, 600 },
	{ "infant_play_gap_s",        SC_INT,   { 15, 0 },  0, 3600 },
	{ "infant_reach_px",          SC_INT,   { 40, 0 },  1, 200 },
	{ "infant_no_food_throw",     SC_BOOL,  { 1, 0 } },
	{ "infant_fuss_up",           SC_BOOL,  { 1, 0 } },
	{ "infant_fuss_after_s",      SC_INT,   { 60, 0 }, 5, 3600 },
	{ "infant_roll",              SC_BOOL,  { 1, 0 } },
	{ "infant_roll_gap_s",        SC_INT,   { 45, 0 },  1, 3600 },
	{ "lie_down_any_age",         SC_BOOL,  { 1, 0 } },
	{ "lie_down_s",               SC_INT,   { 60, 0 },  5, 3600 },
	{ "tickle_unstick",           SC_BOOL,  { 1, 0 } },
	{ "tickle_hair",              SC_BOOL,  { 1, 0 } },
	{ "infant_sit_up",            SC_BOOL,  { 1, 0 } },
	{ "infant_lie_play",          SC_BOOL,  { 1, 0 } },
	{ "lie_down_play",            SC_BOOL,  { 1, 0 } },
	{ "lie_down_on_back",         SC_BOOL,  { 1, 0 } },
	{ "lie_down_straight",        SC_BOOL,  { 1, 0 } },
	{ "lie_head_up",              SC_BOOL,  { 1, 0 } },
	{ "lie_down_crawl_off",       SC_BOOL,  { 1, 0 } },
	{ "belly_crawl_learn",        SC_BOOL,  { 1, 0 } },
	{ "goal_skills",              SC_BOOL,  { 1, 0 } },
	{ "infant_kneel_photo",       SC_BOOL,  { 1, 0 } },
	{ "infant_kneel_photo_s",     SC_INT,   { 60, 0 },  1, 3600 },
	{ "lie_down_keep_toy",        SC_INT,   { 50, 0 },  0, 100 },
	{ "food_splats",              SC_BOOL,  { 1, 0 } },
};
const int SC_COUNT = (int)(sizeof(SC_SETTINGS) / sizeof(SC_SETTINGS[0]));

const char *const SC_PACE_KEYS[SC_PACE_COUNT] = {
	"walk_rate_4_6", "walk_rate_7", "walk_rate_8", "walk_rate_9",
	"walk_step_unheld", "walk_step_held", "walk_step7_unheld", "walk_step7_held",
	"walk_step8_unheld", "walk_step8_held", "walk_stock_rise_pct",
};

const ScPreset SC_PRESETS[SC_PRESET_COUNT] = {
	{ "Before the beta", "What Babystepz used when the ini said nothing, before the beta: stage 7 and 8 babies practise half and a quarter of the time they are offered.",
	  { 100, 50, 25, 0, 30, 10, 20, 2, 15, 0, 100 } },
	{ "Slower",          "The beta's own numbers (what Babystepz uses when the ini says nothing): she practises every time, but each practice is a much smaller chance to rise, and a quarter of the game's own rises are kept.",
	  { 100, 100, 100, 0, 10, 3, 6, 1, 4, 0, 25 } },
	{ "Slow",            "Slower again: stage 7 and 8 babies practise only half and a quarter of the time they are offered, and a tenth of the game's own rises are kept.",
	  { 100, 50, 25, 0, 6, 2, 4, 1, 2, 0, 10 } },
	{ "Test (fast)",     "What was running: she practises every time she is offered, and each practice is a good chance to rise.",
	  { 100, 100, 100, 0, 30, 10, 20, 2, 15, 0, 100 } },
};

const ScSpeed SC_INFANT_SPEEDS[SC_INFANT_SPEED_COUNT] = {
	{ "Fast",   "she needs 6 tries for each skill, about half an hour on the floor in all.", 6 },
	{ "Normal", "she needs 12 tries for each skill, about an hour on the floor in all (what Babystepz uses when the ini says nothing).", 12 },
	{ "Slow",   "she needs 24 tries for each skill, about two hours on the floor in all.", 24 },
};

int sc_index(const char *key)
{
	int i;
	if (!key) return -1;
	for (i = 0; i < SC_COUNT; i++) if (strcmp(SC_SETTINGS[i].key, key) == 0) return i;
	return -1;
}

bool sc_is_walk_key(const char *key) { return key && strncmp(key, "walk_", 5) == 0; }

std::vector<ScValue> sc_defaults(void)
{
	std::vector<ScValue> v((size_t)SC_COUNT);
	for (int i = 0; i < SC_COUNT; i++) v[(size_t)i] = SC_SETTINGS[i].def;
	return v;
}

bool sc_minutes_to_rise(long long ratePct, long long risePct, double *minutes)
{
	double offers;
	if (ratePct <= 0 || risePct <= 0) return false;
	offers = (100.0 / (double)ratePct) * (100.0 / (double)risePct);
	if (minutes) *minutes = offers / SC_OFFERS_PER_HOUR * 60.0;
	return true;
}

static std::string fmt(const char *f, ...)
{
	char b[1024]; va_list ap; int n;
	va_start(ap, f); n = _vsnprintf(b, sizeof(b) - 1, f, ap); va_end(ap);
	if (n < 0) n = (int)sizeof(b) - 1;
	b[n] = 0;
	return std::string(b);
}

static long long py_round(double x) { return (long long)nearbyint(x); }

std::string sc_fmt_minutes(bool never, double m)
{
	double h;
	if (never) return "never";
	if (m < 1) return "under a minute";
	if (m < 90) return fmt("about %lld min", py_round(m));
	h = m / 60.0;
	return h < 10 ? fmt("about %.1f h", h) : fmt("about %lld h", py_round(h));
}

static bool is_space(unsigned char c) { return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1C && c <= 0x1F); }
static bool is_digit(unsigned char c) { return c >= '0' && c <= '9'; }

static std::string strip(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && is_space((unsigned char)s[a])) a++;
	while (b > a && is_space((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}

static std::string lower(const std::string &s)
{
	std::string o(s);
	for (size_t i = 0; i < o.size(); i++) if (o[i] >= 'A' && o[i] <= 'Z') o[i] = (char)(o[i] - 'A' + 'a');
	return o;
}

static bool read_digits(const std::string &s, size_t *i, bool neg, long long *out)
{
	size_t j = *i; long long v = 0; bool sat = false;
	if (j >= s.size() || !is_digit((unsigned char)s[j])) return false;
	for (; j < s.size() && is_digit((unsigned char)s[j]); j++) {
		int d = s[j] - '0';
		if (!sat && v > (LLONG_MAX - d) / 10) sat = true;
		if (!sat) v = v * 10 + d;
	}
	*out = sat ? (neg ? LLONG_MIN : LLONG_MAX) : (neg ? -v : v);
	*i = j;
	return true;
}

static bool lead_int(const std::string &s, size_t *i, long long *out)
{
	size_t j = *i; bool neg = false;
	while (j < s.size() && is_space((unsigned char)s[j])) j++;
	if (j < s.size() && s[j] == '-') { neg = true; j++; }
	if (!read_digits(s, &j, neg, out)) return false;
	*i = j;
	return true;
}

long long sc_parse_int(const std::string &text)
{
	size_t i = 0; long long v;
	return lead_int(text, &i, &v) ? v : 0;
}

bool sc_parse_clamp(const std::string &t, ScValue *out)
{
	size_t i = 0; long long lo, hi;
	if (!lead_int(t, &i, &lo)) return false;
	while (i < t.size() && is_space((unsigned char)t[i])) i++;
	if (i >= t.size() || t[i] != ',') return false;
	i++;
	if (!lead_int(t, &i, &hi)) return false;
	while (i < t.size() && is_space((unsigned char)t[i])) i++;
	if (i != t.size()) return false;
	if (out) *out = sc_v(lo, hi);
	return true;
}

bool sc_parse_time(const std::string &text, bool needHalf, long long *out)
{
	std::string s = lower(strip(text)), half; size_t i = 0, j; long long h, m = 0;
	if (!read_digits(s, &i, false, &h) || i > 2) return false;
	if (i < s.size() && s[i] == ':') {
		j = ++i;
		if (!read_digits(s, &i, false, &m) || i - j != 2 || m > 59) return false;
	}
	for (; i < s.size(); i++) if (s[i] != '.' && !is_space((unsigned char)s[i])) half += s[i];
	if (half == "am" || half == "a" || half == "pm" || half == "p") {
		if (h < 1 || h > 12) return false;
		h = h % 12 + (half[0] == 'p' ? 12 : 0);
	} else if (!half.empty() || h > 23 || (needHalf && h >= 1 && h <= 12)) return false;
	if (out) *out = h * 60 + m;
	return true;
}

std::string sc_format_time(long long t, bool half)
{
	const long long h = t / 60, m = t % 60;
	if (half) return fmt("%lld:%02lld %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
	return fmt("%lld:%02lld", h, m);
}

static std::string ini_name(const std::string &text)
{
	std::string s = strip(text);
	if (s.size() >= 2 && (s[0] == '"' || s[0] == '\'') && s[s.size() - 1] == s[0]) s = s.substr(1, s.size() - 2);
	return s;
}

bool sc_name_ok(const std::string &name)
{
	for (size_t i = 0; i < name.size(); i++) if ((unsigned char)name[i] < ' ') return false;
	return name.size() <= SC_NAME_MAX && ini_name(name) == name;
}

ScValue sc_parse_value(ScKind kind, const std::string &text, ScValue def)
{
	ScValue c; long long t;
	if (kind == SC_BOOL) return sc_v(sc_parse_int(text) != 0 ? 1 : 0);
	if (kind == SC_PCT || kind == SC_HUE || kind == SC_INT) return sc_v(sc_parse_int(text));
	if (kind == SC_TIME) return sc_parse_time(text, false, &t) ? sc_v(t) : def;
	if (kind == SC_NAME) return sc_s(ini_name(text));
	return sc_parse_clamp(text, &c) ? c : def;
}

unsigned sc_night_color(long long hue)
{
	const int lo = 112, hi = 186, h = (int)((hue % 360 + 360) % 360), step = ((hi - lo) * (h % 60) + 30) / 60, up = lo + step, down = hi - step;
	const int c[6][3] = { { hi, up, lo }, { down, hi, lo }, { lo, hi, up }, { lo, down, hi }, { up, lo, hi }, { hi, lo, down } }, *p = c[h / 60];
	return (unsigned)(p[0] << 16 | p[1] << 8 | p[2]);
}

std::string sc_format_value(ScKind kind, ScValue v)
{
	if (kind == SC_CLAMP) return fmt("%lld,%lld", v.a, v.b);
	if (kind == SC_TIME)  return sc_format_time(v.a, false);
	if (kind == SC_NAME)  return v.s;
	return fmt("%lld", v.a);
}

bool sc_parse_box(const char *text, long long *out)
{
	std::string s = strip(text ? text : "");
	size_t i = 0; bool neg = false; long long v;
	if (i < s.size() && (s[i] == '+' || s[i] == '-')) { neg = s[i] == '-'; i++; }
	if (!read_digits(s, &i, neg, &v) || i != s.size()) return false;
	if (out) *out = v;
	return true;
}

std::vector<ScEntry> sc_entries(const std::vector<ScValue> &values)
{
	std::vector<ScEntry> e;
	for (int i = 0; i < SC_COUNT && (size_t)i < values.size(); i++) { ScEntry x; x.key = SC_SETTINGS[i].key; x.v = values[(size_t)i]; e.push_back(x); }
	return e;
}

std::vector<std::string> sc_validate(const std::vector<ScEntry> &values)
{
	std::vector<std::string> bad; const ScValue *day = NULL, *night = NULL; bool still = false;
	for (size_t n = 0; n < values.size(); n++) {
		const char *k = values[n].key.c_str(); ScValue v = values[n].v; int i = sc_index(k);
		if (i < 0) bad.push_back(fmt("%s is not a setting this window knows", k));
		else if (SC_SETTINGS[i].kind == SC_PCT && !(0 <= v.a && v.a <= 100)) bad.push_back(fmt("%s must be between 0 and 100 (it is %lld)", k, v.a));
		else if (SC_SETTINGS[i].kind == SC_HUE && !(0 <= v.a && v.a < 360)) bad.push_back(fmt("%s must be between 0 and 359 (it is %lld)", k, v.a));
		else if (SC_SETTINGS[i].kind == SC_INT && !(SC_SETTINGS[i].lo <= v.a && v.a <= SC_SETTINGS[i].hi))
			bad.push_back(fmt("%s must be between %lld and %lld (it is %lld)", k, SC_SETTINGS[i].lo, SC_SETTINGS[i].hi, v.a));
		else if (SC_SETTINGS[i].kind == SC_BOOL && !(v.a == 0 || v.a == 1)) bad.push_back(fmt("%s must be on or off", k));
		else if (SC_SETTINGS[i].kind == SC_CLAMP && !(0 <= v.a && v.a <= 50 && 50 <= v.b && v.b <= 100))
			bad.push_back(fmt("%s: the low number must be 0 to 50 and the high number 50 to 100 (it is %lld,%lld)", k, v.a, v.b));
		else if (SC_SETTINGS[i].kind == SC_TIME && !(0 <= v.a && v.a < 24 * 60)) bad.push_back(fmt("%s must be a time of day", k));
		else if (SC_SETTINGS[i].kind == SC_NAME && !sc_name_ok(v.s)) bad.push_back(fmt("%s: the file cannot hold that name", k));
		if (strcmp(k, "day_start") == 0) day = &values[n].v;
		if (strcmp(k, "night_start") == 0) night = &values[n].v;
		if (strcmp(k, "no_day_night") == 0) still = v.a != 0;
	}
	if (day && night && !still && day->a == night->a) bad.push_back("Day and night start at the same time. Change one of the two, or tick \"Disable day and night\"");
	return bad;
}

static bool ends_nl(const std::string &l) { return !l.empty() && l[l.size() - 1] == '\n'; }

static bool is_header(const std::string &s) { return !s.empty() && s[0] == '[' && s[s.size() - 1] == ']' && s.size() >= 2; }
static bool header_is_ours(const std::string &s) { return lower(strip(s.substr(1, s.size() - 2))) == SECTION; }

void ScIni::load_bytes(const std::string &bytes)
{
	size_t i = 0, start = 0, crlf = 0, lf = 0;
	raw = bytes; lines.clear(); added.clear();
	while (i < raw.size()) {
		char c = raw[i];
		if (c == '\n' || c == '\r') {
			size_t end = (c == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') ? i + 2 : i + 1;
			lines.push_back(raw.substr(start, end - start));
			start = i = end;
			continue;
		}
		i++;
	}
	if (start < raw.size()) lines.push_back(raw.substr(start));
	for (size_t n = 0; n < lines.size(); n++) {
		const std::string &l = lines[n];
		if (l.size() >= 2 && l.compare(l.size() - 2, 2, "\r\n") == 0) crlf++;
		else if (ends_nl(l)) lf++;
	}
	nl = crlf >= lf ? "\r\n" : "\n";
}

static std::string last_error_text(DWORD e)
{
	char b[300]; DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, b, sizeof(b), NULL);
	while (n && (b[n - 1] == '\r' || b[n - 1] == '\n' || b[n - 1] == ' ' || b[n - 1] == '.')) n--;
	b[n] = 0;
	return n ? fmt("%s (error %lu)", b, (unsigned long)e) : fmt("error %lu", (unsigned long)e);
}

bool ScIni::load(const char *p, std::string *why)
{
	HANDLE h; LARGE_INTEGER sz; std::string bytes; DWORD got = 0;
	path = p ? p : "";
	h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) { if (why) *why = last_error_text(GetLastError()); return false; }
	if (!GetFileSizeEx(h, &sz)) { DWORD e = GetLastError(); CloseHandle(h); if (why) *why = last_error_text(e); return false; }
	if (sz.QuadPart > 64 * 1024 * 1024) { CloseHandle(h); if (why) *why = "the file is larger than 64 MB, which no memoryz.ini is"; return false; }
	bytes.resize((size_t)sz.QuadPart);
	if (sz.QuadPart && (!ReadFile(h, &bytes[0], (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart)) {
		DWORD e = GetLastError(); CloseHandle(h); if (why) *why = last_error_text(e); return false;
	}
	CloseHandle(h);
	load_bytes(bytes);
	return true;
}

struct KeyLine { size_t i; std::string k, v; };
static std::vector<KeyLine> walk(const std::vector<std::string> &lines)
{
	std::vector<KeyLine> out; bool inside = false;
	for (size_t i = 0; i < lines.size(); i++) {
		std::string s = strip(lines[i]); size_t eq;
		if (is_header(s)) { inside = header_is_ours(s); continue; }
		if (!inside || s.empty() || s[0] == ';' || (eq = s.find('=')) == std::string::npos) continue;
		KeyLine kl; kl.i = i; kl.k = strip(s.substr(0, eq)); kl.v = strip(s.substr(eq + 1));
		out.push_back(kl);
	}
	return out;
}

bool ScIni::has_section(void) const
{
	for (size_t i = 0; i < lines.size(); i++) if (lower(strip(lines[i])) == "[memoryz]") return true;
	return false;
}

bool ScIni::get(const char *key, std::string *value) const
{
	std::vector<KeyLine> kl = walk(lines); std::string want = lower(key ? key : "");
	for (size_t n = 0; n < kl.size(); n++) if (lower(kl[n].k) == want) { if (value) *value = kl[n].v; return true; }
	return false;
}

std::vector<ScValue> ScIni::effective(void) const
{
	std::vector<ScValue> out((size_t)SC_COUNT);
	for (int i = 0; i < SC_COUNT; i++) {
		std::string t;
		out[(size_t)i] = get(SC_SETTINGS[i].key, &t) ? sc_parse_value(SC_SETTINGS[i].kind, t, SC_SETTINGS[i].def) : SC_SETTINGS[i].def;
	}
	return out;
}

std::vector<bool> ScIni::present(void) const
{
	std::vector<bool> out((size_t)SC_COUNT);
	for (int i = 0; i < SC_COUNT; i++) out[(size_t)i] = get(SC_SETTINGS[i].key, NULL);
	return out;
}

void ScIni::set(const char *key, const std::string &text)
{
	std::vector<KeyLine> kl = walk(lines); std::string want = lower(key); bool hit = false;
	for (size_t n = 0; n < kl.size(); n++) {
		std::string &line = lines[kl[n].i]; size_t body, eq, p;
		if (lower(kl[n].k) != want) continue;
		body = line.size();
		while (body > 0 && (line[body - 1] == '\r' || line[body - 1] == '\n')) body--;
		eq = line.find('=');
		p = eq + 1;
		while (p < body && is_space((unsigned char)line[p])) p++;
		line = line.substr(0, p) + text + line.substr(body);
		hit = true;
	}
	if (!hit) {
		std::vector<std::pair<std::string, std::string> > keep;
		for (size_t n = 0; n < added.size(); n++) if (added[n].first != key) keep.push_back(added[n]);
		keep.push_back(std::make_pair(std::string(key), text));
		added = keep;
	}
}

static std::string today(void)
{
	SYSTEMTIME t; GetLocalTime(&t);
	return fmt("%04u-%02u-%02u", t.wYear, t.wMonth, t.wDay);
}

std::string ScIni::render(const char *stamp) const
{
	std::vector<std::string> out(lines);
	std::string s;
	if (!added.empty()) {
		std::vector<std::string> block;
		block.push_back(fmt("; Added by the Babystepz settings window on %s:", stamp ? stamp : today().c_str()));
		for (size_t n = 0; n < added.size(); n++) block.push_back(added[n].first + "=" + added[n].second);
		if (!has_section()) {
			if (!out.empty() && !ends_nl(out.back())) out.back() += nl;
			out.push_back(nl);
			out.push_back(std::string("[") + SECTION + "]" + nl);
			for (size_t n = 0; n < block.size(); n++) out.push_back(block[n] + nl);
		} else {
			size_t end = 0; bool inside = false, found = false;
			for (size_t i = 0; i < out.size(); i++) {
				std::string t = strip(out[i]);
				if (is_header(t)) {
					if (inside) break;
					inside = header_is_ours(t);
				}
				if (inside && !t.empty()) { end = i; found = true; }
			}
			if (found) {
				std::vector<std::string> ins;
				if (!ends_nl(out[end])) out[end] += nl;
				ins.push_back(nl);
				for (size_t n = 0; n < block.size(); n++) ins.push_back(block[n] + nl);
				out.insert(out.begin() + (long)(end + 1), ins.begin(), ins.end());
			}
		}
	}
	for (size_t i = 0; i < out.size(); i++) s += out[i];
	return s;
}

bool ScIni::changed(const char *stamp) const { return render(stamp) != raw; }

static bool exists(const std::string &p) { return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

int ScIni::save(const char *stamp, const struct _SYSTEMTIME *now, std::string *backup, std::string *why)
{
	std::string data = render(stamp), bk, base, tmp; SYSTEMTIME t; int n = 1; HANDLE h; DWORD put = 0;
	if (data == raw) return 0;
	if (now) t = *(const SYSTEMTIME *)now; else GetLocalTime(&t);
	base = path + fmt(".before-settings-window-%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
	bk = base;
	while (exists(bk)) { n++; bk = base + fmt("-%d", n); }
	if (!CopyFileA(path.c_str(), bk.c_str(), TRUE)) { if (why) *why = "could not copy the old file to " + bk + ": " + last_error_text(GetLastError()); return -1; }
	tmp = path + ".tmp-settings-window";
	h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) { if (why) *why = "could not write " + tmp + ": " + last_error_text(GetLastError()); return -1; }
	if ((!data.empty() && (!WriteFile(h, data.data(), (DWORD)data.size(), &put, NULL) || put != (DWORD)data.size())) || !FlushFileBuffers(h)) {
		DWORD e = GetLastError(); CloseHandle(h); DeleteFileA(tmp.c_str());
		if (why) *why = "could not write " + tmp + ": " + last_error_text(e);
		return -1;
	}
	CloseHandle(h);
	if (!MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		DWORD e = GetLastError(); DeleteFileA(tmp.c_str());
		if (why) *why = "could not replace " + path + ": " + last_error_text(e);
		return -1;
	}
	load_bytes(data);
	if (backup) *backup = bk;
	return 1;
}

bool sc_apply_values(ScIni &ini, const std::vector<ScEntry> &values, std::vector<std::string> *changedKeys, std::string *err)
{
	std::vector<std::string> bad = sc_validate(values); std::vector<ScValue> now;
	if (changedKeys) changedKeys->clear();
	if (!bad.empty()) {
		if (err) { err->clear(); for (size_t n = 0; n < bad.size(); n++) { if (n) *err += "; "; *err += bad[n]; } }
		return false;
	}
	now = ini.effective();
	for (size_t n = 0; n < values.size(); n++) {
		int i = sc_index(values[n].key.c_str());
		if (now[(size_t)i] != values[n].v) {
			ini.set(values[n].key.c_str(), sc_format_value(SC_SETTINGS[i].kind, values[n].v));
			if (changedKeys) changedKeys->push_back(values[n].key);
		}
	}
	return true;
}
