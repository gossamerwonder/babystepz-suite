#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include "brightz_night.h"

struct NightOther { std::string file; bool tint; };
struct NightRules {
	bool off;
	int  dayStart, nightStart;
	bool sceneOnly;
	struct { int hue, pct; } in, out;
	std::vector<std::string> day;
	std::vector<NightOther> other;
	int  forced = -1;
};

void night_read_rules(const char *iniPath, const char *gameDir, NightRules *r, std::string *log);

struct NightLook {
	int scene, rest; unsigned tint;
	bool operator==(const NightLook &o) const { return scene == o.scene && rest == o.rest && tint == o.tint; }
};

bool night_there(const NightRules &r, int minute, const char *file, bool indoor, const char **why);
NightLook night_look(const NightRules &r, int minute, const char *file, bool indoor, const char **why, bool drawn = false);
const NightOther *night_other(const NightRules &r, const char *file);

struct NightEnv {
	void      **herePtr;
	unsigned    offAreaPath;
	const char *iniPath, *gameDir;
	bool      (*indoor)(void *area);
	BrightzSetNightTint_t (*brightz)(void);
	int       (*show)(void *area, const char *file, bool dark, bool other);
	bool      (*ownNight)(void *area);
	void      (*tend)(void);
	void      (*clock)(SYSTEMTIME *);
	void      (*log)(const char *fmt, ...);
};
void night_init(const NightEnv &e);
void night_tick(unsigned nowMs);
void night_arrive(void *area);
void night_refresh(void);

int  night_now(void);
void night_switch(bool night);
bool night_switched(void);

struct NightMenuLook { std::string path, file; bool other = false; unsigned tint = 0; int pct = 0; };
bool night_menu_look(void *area, NightMenuLook *out);
