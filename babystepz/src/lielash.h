#pragma once
#include "bytepatch.h"
#include "lielash_pins.h"

struct LieLashEnv {
	BytePatch   site[LASH_SITES];
	void       *dir, *eyeball, *lashes, *fill;
	void      **babyVtable;
	unsigned    offState;
	void      (*log)(const char *fmt, ...);
};

struct LieLashStats { unsigned eyes, others, lashes, covers, faults; };

bool lielash_install(const LieLashEnv &env, char *why, unsigned cap);
bool lielash_holds(char *why, unsigned cap);
bool lielash_live(void);
void lielash_remove(void);
void lielash_stats(LieLashStats *out);
bool lielash_back(int frame);
int  lielash_lean(const int *down, const int *right);
int  lielash_turn(const int *down, const int *right);
