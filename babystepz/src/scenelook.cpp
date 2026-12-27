#include "scenelook.h"
#include "seasons.h"
#include "settingscore.h"
#include <stdio.h>
#include <string.h>

struct Choice { std::string file, house, scene; };
static SceneLookEnv        g_e;
static std::vector<Season> g_seasons;
static std::vector<Choice> g_choices;
static std::string         g_picked;
static bool                g_ready, g_none;
static FILETIME            g_stamp[3];

static std::string planner(const char *name) { return std::string(g_e.gameDir ? g_e.gameDir : "") + "\\Resource\\Planner\\" + name; }
static FILETIME written(const std::string &path)
{
	WIN32_FILE_ATTRIBUTE_DATA d; FILETIME none = { 0, 0 };
	return GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &d) ? d.ftLastWriteTime : none;
}
static std::string value(const char *key) { char b[200] = ""; if (g_e.iniPath) GetPrivateProfileStringA("memoryz", key, "", b, sizeof(b), g_e.iniPath); return b; }

static void read_choices(std::string *log)
{
	std::string t; char b[4096]; size_t n; FILE *f = fopen(planner("sceneseasons.txt").c_str(), "rb");
	g_choices.clear();
	if (!f) return;
	while ((n = fread(b, 1, sizeof(b), f)) > 0) t.append(b, n);
	fclose(f);
	for (size_t i = 0; i < t.size();) {
		size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size();
		std::string l = t.substr(i, e - i); i = e + 1;
		if (!l.empty() && l[l.size() - 1] == '\r') l.erase(l.size() - 1);
		if (l.empty()) continue;
		const size_t p = l.find('\t'), q = p == std::string::npos ? p : l.find('\t', p + 1), r = q == std::string::npos ? q : l.find('\t', q + 1);
		const Choice c = { l.substr(0, p), q == std::string::npos ? "" : l.substr(p + 1, q - p - 1), q == std::string::npos ? "" : l.substr(q + 1, r == std::string::npos ? r : r - q - 1) };
		if (c.file.empty() || c.house.empty() || c.scene.empty()) *log += "sceneseasons.txt: this line says nothing Babystepz knows, left out: " + l + "\n"; else g_choices.push_back(c);
	}
}
static void read_again(bool must)
{
	const FILETIME now[3] = { written(g_e.iniPath ? g_e.iniPath : ""), written(planner("seasons.txt")), written(planner("sceneseasons.txt")) }; std::string log;
	if (!must && !memcmp(now, g_stamp, sizeof(now))) return;
	memcpy(g_stamp, now, sizeof(now));
	g_none = sc_parse_int(value("no_seasons")) != 0; g_picked = value("season");
	seasons_read(g_e.gameDir, &g_seasons, &log); read_choices(&log);
	for (size_t i = 0; i < log.size();) { const size_t e = log.find('\n', i); g_e.log("scene pictures: %s", log.substr(i, e == std::string::npos ? e : e - i).c_str()); if (e == std::string::npos) break; i = e + 1; }
}

int scenelook_default(const SceneMark &m)
{
	const int summer = scenemark_season(m, "Summer");
	return m.seasons.empty() ? -1 : summer >= 0 ? summer : m.normal;
}

void scenelook_init(const SceneLookEnv &e) { g_e = e; g_ready = true; read_again(true); }

int scenelook_season(const SceneMark &m, const char *file, std::string *why)
{
	std::string t = "no season"; int at = scenelook_default(m);
	if (m.seasons.empty()) { if (why) *why = "the same all year"; return -1; }
	if (!g_ready) return at;
	read_again(false);
	if (g_none) t = "seasons are switched off";
	else {
		SYSTEMTIME now; int s = seasons_find(g_seasons, g_picked);
		if (g_picked.empty() || s < 0) { g_e.clock(&now); s = seasons_by_date(g_seasons, now.wMonth, now.wDay); }
		if (s >= 0) {
			const std::string &house = g_seasons[(size_t)s].name; int k = -1; bool chosen = false;
			for (size_t i = 0; i < g_choices.size() && k < 0; i++) if (file && !_stricmp(g_choices[i].file.c_str(), file) && !_stricmp(g_choices[i].house.c_str(), house.c_str())) k = scenemark_season(m, g_choices[i].scene);
			chosen = k >= 0;
			t = house + (chosen ? ", as chosen" : ", not chosen for");
			if (chosen) at = k;
		}
	}
	if (why) *why = t;
	return at;
}
