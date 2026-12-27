#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

enum SceneWeather { SW_SUNNY, SW_CLOUDY, SW_RAIN, SW_THUNDER, SW_SNOW, SW_BLIZZARD, SW_COUNT };
enum HouseWeather { HW_SUNNY, HW_CLOUDY, HW_WET, HW_STORM };

struct SceneSeason { std::string name; bool snow; };
struct SceneLook { int season; bool night; int weather; };
struct SceneLine {
	std::string strip;
	int season, night, weather;
	std::string picture;
	int line;
};
struct SceneMark {
	std::vector<SceneSeason> seasons;
	int normal = -1;
	bool falls = false;
	bool dressingRoom = false;
	std::vector<SceneLine> backdrops, animations;
};

bool scenemark_parse(const char *text, size_t n, SceneMark *m, std::string *log);

bool scenemark_read(HMODULE file, const unsigned char *gameColors, SceneMark *m, std::string *log);
bool scenemark_has(HMODULE file);
bool scenemark_dressing_room(HMODULE file);

int scenemark_season(const SceneMark &m, const std::string &name);
int scenemark_weather(const SceneMark &m, int season, int house);
const char *scenemark_weather_name(int weather);
bool scenemark_has_night(const SceneMark &m);

std::string scenemark_backdrop(const SceneMark &m, const SceneLook &look, bool *drawn = NULL);
std::vector<std::string> scenemark_strips(const SceneMark &m);
bool scenemark_strip(const SceneMark &m, const std::string &strip, const SceneLook &look, std::string *picture, bool *none);
