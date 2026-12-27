#pragma once

struct HateOffsets {
	unsigned toyLo, toyHi, foodLo, foodHi;
	unsigned toyFavCmp, toyFav, toyCount, toyList;
	unsigned foodFavCmp, foodFav, foodCount, foodList;
	unsigned zero, ret;
	unsigned infos[8]; unsigned nInfos;
};

struct HateFacts {
	int      toyLo, toyHi, foodLo, foodHi;
	unsigned infoDisp;
	unsigned toyFavDisp, foodFavDisp;
	unsigned toyListDisp, toyCountDisp;
	unsigned foodListDisp, foodCountDisp;
};

bool hate_read(const unsigned char *body, unsigned len, const HateOffsets &o, HateFacts *f, char *why, unsigned whyCap);

typedef int (*HateFlavorFn)(void *baby, int flavorIndex, int *taste);

struct HateEnv {
	HateFacts    f;
	void        *stock;
	HateFlavorFn flavorHate;
	void       (*log)(const char *fmt, ...);
};

bool hate_install(const HateEnv &env, char *why, unsigned whyCap);

void *hate_wrapper(void);

struct HateStats {
	unsigned asked;
	unsigned stockAnswered;
	unsigned flavorAsked;
	unsigned flavorHated;
	unsigned flavorKept;
	unsigned flavorUnknown;
	unsigned flavorFavorites;
	unsigned kindListOnly;
	unsigned kindSpared;
	unsigned kindStandIn;
	unsigned toyStandIn;
	unsigned ourKindAsked;
	unsigned ourKindHated;
	unsigned fallbacks;
	unsigned pairAsked;
	unsigned pairHated;
	unsigned pairListed;
};
HateStats hate_stats(void);

void hate_reset(void);
#define HATE_MAX_LOGGED 60
