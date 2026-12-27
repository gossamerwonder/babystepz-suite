#pragma once
#define NOMINMAX
#include <windows.h>

struct PoEnv {
	unsigned char       *fn;
	const unsigned char *stock; unsigned len;
	unsigned             steal;
	const char          *gameDir;
	void (*log)(const char *fmt, ...);
	bool               (*older)(const char *path);
	bool                 letPetza;
};

bool petzaoff_is_petza(const char *path);
bool petzaoff_running(char *file, unsigned cap);

bool petzaoff_install(const PoEnv &env, char *why, unsigned cap);
int  petzaoff_skipped(char *file, unsigned cap);
int  petzaoff_older(char *file, unsigned cap);
bool petzaoff_verify(void);
void petzaoff_stop(void);
