#pragma once
#define NOMINMAX
#include <windows.h>
#include "scenemark.h"

struct NightSceneEnv {
	unsigned char *(*at)(unsigned va);
	const char *gameDir;
	bool (*palettes)(void);
	void (*arriving)(void *area);
	void (*log)(const char *fmt, ...);
	unsigned offAreaPath;
	bool others;
	int (*season)(const SceneMark &m, const char *file, std::string *why);
	int (*weather)(void);
};

bool nightscene_install(const NightSceneEnv &env, char *why, unsigned cap);
void nightscene_remove(void);

bool nightscene_room(void *area);

#define NIGHTSCENE_SHOWN 1
#define NIGHTSCENE_NIGHT 2
int nightscene_show(void *area, const char *file, bool dark, bool other);

bool nightscene_own_night(void *area);

void nightscene_tend(void);
void nightscene_forget(void *area);
