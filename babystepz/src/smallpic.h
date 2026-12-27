#pragma once
#include "bytepatch.h"

#define SMALLPIC_MARGIN  32
#define SMALLPIC_RING    4
#define SMALLPIC_MAX     4096

struct SmallPicEnv {
	BytePatch site;
	unsigned  offBlockTex;
	unsigned  offBlockFuzz;
	unsigned  offBlockTurn;
	unsigned  offTiled;
	unsigned  offClear;
	unsigned  offTileX, offTileY;
	int       circleLocal;
	void    (*log)(const char *fmt, ...);
};

struct SmallPicStats { unsigned clear, repeated, refused, faults; int widest; };

bool smallpic_install(const SmallPicEnv &env, char *why, unsigned whyCap);
bool smallpic_holds(char *why, unsigned whyCap);
bool smallpic_live(void);
void smallpic_stats(SmallPicStats *out);
void smallpic_remove(void);
