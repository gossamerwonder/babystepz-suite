#pragma once
#include <string>
#include <vector>

enum ScKind { SC_BOOL = 0, SC_PCT = 1, SC_CLAMP = 2, SC_TIME = 3, SC_NAME = 4, SC_HUE = 5, SC_INT = 6 };

struct ScValue {
	long long a, b;
	std::string s;
	bool operator==(const ScValue &o) const { return a == o.a && b == o.b && s == o.s; }
	bool operator!=(const ScValue &o) const { return !(*this == o); }
};
static inline ScValue sc_v(long long a, long long b = 0) { ScValue v; v.a = a; v.b = b; return v; }
static inline ScValue sc_s(const std::string &s) { ScValue v = sc_v(0); v.s = s; return v; }

struct ScSetting { const char *key; ScKind kind; ScValue def; long long lo, hi; };
extern const ScSetting SC_SETTINGS[];
extern const int SC_COUNT;
int sc_index(const char *key);
bool sc_is_walk_key(const char *key);

#define SC_PACE_COUNT 11
extern const char *const SC_PACE_KEYS[SC_PACE_COUNT];
struct ScPreset { const char *name; const char *text; long long v[SC_PACE_COUNT]; };
#define SC_PRESET_COUNT 4
extern const ScPreset SC_PRESETS[SC_PRESET_COUNT];

struct ScSpeed { const char *name; const char *text; long long tries; };
#define SC_INFANT_SPEED_COUNT 3
extern const ScSpeed SC_INFANT_SPEEDS[SC_INFANT_SPEED_COUNT];

#define SC_OFFERS_PER_HOUR 20

std::vector<ScValue> sc_defaults(void);

bool sc_minutes_to_rise(long long ratePct, long long risePct, double *minutes);
std::string sc_fmt_minutes(bool never, double minutes);

long long   sc_parse_int(const std::string &text);
bool        sc_parse_clamp(const std::string &text, ScValue *out);
ScValue     sc_parse_value(ScKind kind, const std::string &text, ScValue def);
std::string sc_format_value(ScKind kind, ScValue v);
unsigned    sc_night_color(long long hue);

bool sc_parse_box(const char *text, long long *out);

bool        sc_parse_time(const std::string &text, bool needHalf, long long *out);
std::string sc_format_time(long long minutes, bool half);

#define SC_NAME_MAX 100
bool        sc_name_ok(const std::string &name);

struct ScEntry { std::string key; ScValue v; };
std::vector<ScEntry> sc_entries(const std::vector<ScValue> &values);

std::vector<std::string> sc_validate(const std::vector<ScEntry> &values);

class ScIni {
public:
	std::string path;
	std::string raw;
	std::vector<std::string> lines;
	std::string nl;
	std::vector<std::pair<std::string, std::string> > added;

	bool load(const char *path, std::string *why);
	void load_bytes(const std::string &bytes);

	bool has_section(void) const;
	bool get(const char *key, std::string *value) const;
	std::vector<ScValue> effective(void) const;
	std::vector<bool> present(void) const;

	void set(const char *key, const std::string &text);
	std::string render(const char *stamp) const;
	bool changed(const char *stamp) const;

	int save(const char *stamp, const struct _SYSTEMTIME *now, std::string *backup, std::string *why);
};

bool sc_apply_values(ScIni &ini, const std::vector<ScEntry> &values, std::vector<std::string> *changedKeys, std::string *err);
