#pragma once

enum Critter { CRITTER_BUTTERFLY = 0, CRITTER_BUNNY = 1, CRITTER_COUNT = 2 };

struct CrittersEnv {
	unsigned char *dllNew;
	unsigned char *oberon;
	void         (*log)(const char *fmt, ...);
};

void critters_init(const CrittersEnv &env);

bool critters_disable(Critter c, bool off, char *why, unsigned cap);
bool critters_disabled(Critter c);

int critters_sweep(int *held);

bool critters_installed(void);
bool critters_holds(char *why, unsigned cap);
unsigned critters_refused(Critter c);

extern "C" int __cdecl critters_decide(const unsigned char *ret, int type, const char *path, int index);
void critters_reset(void);
