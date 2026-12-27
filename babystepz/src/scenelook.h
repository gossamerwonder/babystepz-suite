#pragma once
#include "scenemark.h"

struct SceneLookEnv {
	const char *iniPath, *gameDir;
	void (*clock)(SYSTEMTIME *);
	void (*log)(const char *fmt, ...);
};
void scenelook_init(const SceneLookEnv &e);

int scenelook_season(const SceneMark &m, const char *file, std::string *why);
int scenelook_default(const SceneMark &m);
