#include "night.h"
#include "nightscene.h"
#include "seasons.h"
#include "settingscore.h"
#include <stdio.h>
#include <string.h>

#define NIGHT_LOOK_MS 1000u

static std::string planner_file(const char *gameDir) { return std::string(gameDir ? gameDir : "") + "\\Resource\\Planner\\daynight.txt"; }

static long long setting(const char *iniPath, const char *key)
{
	char t[64]; const ScSetting &s = SC_SETTINGS[sc_index(key)];
	if (!iniPath || GetPrivateProfileStringA("memoryz", key, "", t, sizeof(t), iniPath) == 0) return s.def.a;
	return sc_parse_value(s.kind, t, s.def).a;
}

static int within(long long v, int top) { return v < 0 ? 0 : v > top ? top : (int)v; }

void night_read_rules(const char *iniPath, const char *gameDir, NightRules *r, std::string *log)
{
	std::string t; char buf[4096]; size_t n; FILE *f;
	r->off = setting(iniPath, "no_day_night") != 0;
	r->dayStart = (int)setting(iniPath, "day_start"); r->nightStart = (int)setting(iniPath, "night_start");
	r->sceneOnly = setting(iniPath, "night_scene_only") != 0;
	r->in.hue = within(setting(iniPath, "night_in_hue"), 359); r->in.pct = within(setting(iniPath, "night_in_pct"), 100);
	r->out.hue = within(setting(iniPath, "night_out_hue"), 359); r->out.pct = within(setting(iniPath, "night_out_pct"), 100);
	r->day.clear(); r->other.clear();
	if (!gameDir || !(f = fopen(planner_file(gameDir).c_str(), "rb"))) return;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) t.append(buf, n);
	fclose(f);
	for (size_t i = 0; i < t.size();) {
		size_t e = t.find('\n', i), a, b; if (e == std::string::npos) e = t.size();
		std::string line = t.substr(i, e - i), how, more; i = e + 1;
		if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
		if (line.empty()) continue;
		a = line.find('\t');
		if (a != std::string::npos) {
			b = line.find('\t', a + 1); how = line.substr(a + 1, b == std::string::npos ? b : b - a - 1);
			if (b != std::string::npos) more = line.substr(b + 1, line.find('\t', b + 1) == std::string::npos ? std::string::npos : line.find('\t', b + 1) - b - 1);
		}
		if (a > 0 && how == "day") r->day.push_back(line.substr(0, a));
		else if (a > 0 && how == "other") { const NightOther o = { line.substr(0, a), more == "tint" }; r->other.push_back(o); }
		else if (a == 0 || how != "auto") *log += "daynight.txt: this line says nothing Babystepz knows, left out: " + line + "\n";
	}
}

bool night_there(const NightRules &r, int minute, const char *file, bool indoor, const char **why)
{
	const char *w = indoor ? "it is night, indoors" : "it is night, outdoors"; bool night = true;
	if (r.forced >= 0) { night = r.forced != 0; w = night ? "it was switched to night by hand" : "it was switched to day by hand"; }
	else if (r.off) { night = false; w = "day and night are switched off"; }
	else if (seasons_is_day(minute, r.dayStart, r.nightStart)) { night = false; w = "it is day"; }
	else for (size_t i = 0; i < r.day.size(); i++) if (file && _stricmp(r.day[i].c_str(), file) == 0) { night = false; w = "it is always day in this playscene"; break; }
	if (why) *why = w;
	return night;
}

NightLook night_look(const NightRules &r, int minute, const char *file, bool indoor, const char **why, bool drawn)
{
	const int hue = indoor ? r.in.hue : r.out.hue, p = night_there(r, minute, file, indoor, why) ? indoor ? r.in.pct : r.out.pct : 0; NightLook l;
	l.scene = drawn ? 0 : p; l.rest = r.sceneOnly ? 0 : p; l.tint = l.scene || l.rest ? sc_night_color(hue) : 0;
	return l;
}

const NightOther *night_other(const NightRules &r, const char *file)
{
	for (size_t i = 0; file && i < r.other.size(); i++) if (_stricmp(r.other[i].file.c_str(), file) == 0) return &r.other[i];
	return NULL;
}

static NightEnv g_e; static NightRules g_r;
static bool g_ready, g_look;
static unsigned g_lastMs; static void *g_lastArea;
static FILETIME g_stamp[2];
static BrightzSetNightTint_t g_toldFn; static NightLook g_told;
static bool g_noBrightz;
static bool g_nightThen;

static FILETIME written(const std::string &path)
{
	WIN32_FILE_ATTRIBUTE_DATA d; FILETIME none = { 0, 0 };
	return GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &d) ? d.ftLastWriteTime : none;
}

static bool read_again(bool must)
{
	const FILETIME now[2] = { written(g_e.iniPath ? g_e.iniPath : ""), written(planner_file(g_e.gameDir)) }; std::string log;
	if (!must && memcmp(now, g_stamp, sizeof(now)) == 0) return false;
	memcpy(g_stamp, now, sizeof(now));
	night_read_rules(g_e.iniPath, g_e.gameDir, &g_r, &log);
	if (!log.empty()) g_e.log("night: %s", log.c_str());
	g_e.log("night: %s, day from %d:%02d, night from %d:%02d, %s, indoors %d%% of hue %d, outdoors %d%% of hue %d, always day in %u playscene(s), another playscene at night in %u", g_r.off ? "switched off (no_day_night=1)" : "on",
	        g_r.dayStart / 60, g_r.dayStart % 60, g_r.nightStart / 60, g_r.nightStart % 60,
	        g_r.sceneOnly ? "only the playscene turns to night" : "everything turns to night", g_r.in.pct, g_r.in.hue, g_r.out.pct, g_r.out.hue, (unsigned)g_r.day.size(), (unsigned)g_r.other.size());
	return true;
}

static void area_file(void *area, char *out, unsigned cap)
{
	out[0] = 0;
	if (!area) return;
	__try {
		const char *p = (const char *)area + g_e.offAreaPath, *name = p; unsigned i = 0;
		for (; i < 0x100 && p[i]; i++) if (p[i] == '\\' || p[i] == '/') name = p + i + 1;
		if (i == 0x100 || strlen(name) >= cap) return;
		strcpy(out, name);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}

static bool area_raw(void *area, char *out, unsigned cap)
{
	out[0] = 0;
	if (!area) return false;
	__try {
		const char *p = (const char *)area + g_e.offAreaPath;
		if (strnlen(p, cap) >= cap) return false;
		strcpy(out, p);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
	return out[0] != 0;
}

static void *area_now(void)
{
	__try { return g_e.herePtr ? *g_e.herePtr : NULL; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return NULL; }
}

static bool is_indoor(void *area)
{
	__try { return !area || !g_e.indoor || g_e.indoor(area); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return true; }
}

static int tell(BrightzSetNightTint_t fn, NightLook l)
{
	__try { return fn(l.scene, l.rest, l.tint); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

void night_init(const NightEnv &e)
{
	g_e = e; g_r.forced = -1; g_ready = true; g_look = true; g_lastMs = 0; g_lastArea = NULL; g_toldFn = NULL; g_told = NightLook(); g_noBrightz = false;
	read_again(true);
}

void night_refresh(void)
{
	if (!g_ready) return;
	read_again(true);
	g_look = true;
	night_tick(g_lastMs);
}

static bool clock_night(void)
{
	SYSTEMTIME t; g_e.clock(&t);
	return !g_r.off && !seasons_is_day(t.wHour * 60 + t.wMinute, g_r.dayStart, g_r.nightStart);
}
static bool own_night(void)
{
	__try { void *a = area_now(); return a && g_e.ownNight && g_e.ownNight(a); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
int night_now(void)
{
	char file[0x100];
	if (!g_ready) return -1;
	area_file(area_now(), file, sizeof(file));
	if (!g_e.brightz() && !(g_e.show && (night_other(g_r, file) || own_night()))) return -1;
	if (g_r.forced >= 0) return g_r.forced;
	if (!clock_night()) return 0;
	for (size_t i = 0; i < g_r.day.size(); i++) if (_stricmp(g_r.day[i].c_str(), file) == 0) return 0;
	return 1;
}
bool night_switched(void) { return g_ready && g_r.forced >= 0; }

bool night_menu_look(void *area, NightMenuLook *out)
{
	SYSTEMTIME t; char raw[0x104], file[0x100]; const NightOther *o; NightLook l; bool indoor; int minute;
	*out = NightMenuLook();
	if (!g_ready || !area_raw(area, raw, sizeof(raw))) return false;
	area_file(area, file, sizeof(file));
	out->path = raw; out->file = file;
	g_e.clock(&t); minute = t.wHour * 60 + t.wMinute; indoor = is_indoor(area);
	if (!night_there(g_r, minute, file, indoor, NULL)) return true;
	o = night_other(g_r, file);
	out->other = o && g_e.show;
	if (!g_e.brightz || !g_e.brightz()) return true;
	l = night_look(g_r, minute, file, indoor, NULL, out->other && !o->tint);
	out->tint = l.tint; out->pct = l.scene;
	return true;
}
void night_switch(bool night)
{
	if (!g_ready) return;
	g_r.forced = night ? 1 : 0; g_nightThen = clock_night(); g_look = true;
	g_e.log("night: switched to %s by hand, until the clock says otherwise", night ? "night" : "day");
	night_tick(g_lastMs);
}

static int show(void *area, const char *file, bool dark, bool other)
{
	__try { return g_e.show(area, file, dark, other); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_e.show = NULL; g_e.tend = NULL; g_e.log("night: exception 0x%08X while a night playscene was shown or put away; none is shown again until the next start", GetExceptionCode()); return 0; }
}

static void look(void *area)
{
	SYSTEMTIME t; char file[0x100]; const char *why; BrightzSetNightTint_t fn; const NightOther *o; NightLook l; bool indoor, drawn = false; int r, minute;
	read_again(false);
	if (g_r.forced >= 0 && clock_night() != g_nightThen) { g_r.forced = -1; g_e.log("night: the clock decides again"); }
	g_e.clock(&t); minute = t.wHour * 60 + t.wMinute;
	area_file(area, file, sizeof(file)); indoor = is_indoor(area); o = night_other(g_r, file);
	{ const bool dark = night_there(g_r, minute, file, indoor, NULL);
	  if (area && g_e.show) drawn = (show(area, file, dark, o != NULL) & NIGHTSCENE_NIGHT) != 0 && dark && !(o && o->tint); }
	fn = g_e.brightz();
	if (!fn) {
		if (!g_noBrightz) g_e.log("night: there is no Brightz here that can do this (or it is an older one), so no color changes at night");
		g_noBrightz = true; g_toldFn = NULL;
		return;
	}
	if (!area && fn == g_toldFn) return;
	l = night_look(g_r, minute, file, indoor, &why, drawn);
	if (fn == g_toldFn ? l == g_told : l == NightLook()) { g_toldFn = fn; g_told = l; return; }
	r = tell(fn, l);
	g_toldFn = fn; g_told = l; g_noBrightz = false;
	g_e.log("night: %d:%02d, %s: %s, so Brightz was told: playscene %d%%%s, the rest %d%%, color %06X%s", t.wHour, t.wMinute, file[0] ? file : "(no playscene file)", why, l.scene,
	        drawn ? " (it has its night pictures)" : "", l.rest, l.tint,
	        r > 0 ? "" : r == 0 ? "; it does not paint this screen, and keeps it for when it does" : "; ITS FUNCTION FAULTED");
}

void night_tick(unsigned nowMs)
{
	void *area;
	if (!g_ready) return;
	if (g_e.tend) g_e.tend();
	area = area_now();
	if (!g_look && area == g_lastArea && nowMs - g_lastMs < NIGHT_LOOK_MS) return;
	g_look = false; g_lastMs = nowMs; g_lastArea = area;
	look(area);
}

void night_arrive(void *area) { if (g_ready && area) look(area); }
