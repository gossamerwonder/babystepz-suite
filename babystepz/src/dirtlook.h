#pragma once
#include "bytepatch.h"

#define DL_MAX_BABIES 24
#define DL_MAX_BALLS  138

struct DirtLookEnv {
	BytePatch   site[3];
	void       *fnTexInfo;
	void       *fnFill;
	void       *fnLine;
	void       *fnIsClothing;
	void       *fnSetRemap, *fnTexOffset;
	const void *textureVt;
	void      **babyVtable;
	unsigned    slotGetBio;  int bioDirt;
	const unsigned char *const *noTextures;  unsigned offNoTextures;
	unsigned    offBabyBallz, offHolder, offLinez, offBallTextures, offTexList, offTexCount, offTexName, offTexRamp;
	const unsigned char *ballStage;  unsigned nBalls;

	int         from[3];
	bool        onClothes;
	const char *textureName;
	void     *(*ownArt)(void *baby);
	void     *(*builtIn)(void);

	unsigned  (*now)(void);
	void      (*log)(const char *fmt, ...);
};

struct DirtLookStats { unsigned babies, dirty, circles, lines, clothes, faults; int worst; };

bool dirtlook_install(const DirtLookEnv &env, char *why, unsigned whyCap);
bool dirtlook_holds(char *why, unsigned whyCap);
void dirtlook_show(bool on);
void dirtlook_tick(void *baby);
int  dirtlook_stage_of(int dirtiness);
void dirtlook_stats(DirtLookStats *out);
bool dirtlook_live(void);
void dirtlook_remove(void);
