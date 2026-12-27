#pragma once
#include "bytepatch.h"

struct LandFixEnv {
	BytePatch lying;
	BytePatch couch;
	char    **shl;
	unsigned  offView;
	void    (*log)(const char *fmt, ...);
};

struct LandFixStats { unsigned reads; };

bool landfix_install(const LandFixEnv &env, char *why, unsigned whyCap);
bool landfix_holds(char *why, unsigned whyCap);
void landfix_stats(LandFixStats *out);
void landfix_remove(void);
