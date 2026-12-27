#pragma once
#include <windows.h>

struct MissingToysEnv {
	unsigned char *(*at)(unsigned va);
	void          (*log)(const char *fmt, ...);
};

bool missingtoys_install(const MissingToysEnv &env, char *why, unsigned cap);
bool missingtoys_holds(char *why, unsigned cap);
void missingtoys_remove(void);
bool missingtoys_room(HMODULE file);
void missingtoys_counts(unsigned *skipped, unsigned *kitchens);
