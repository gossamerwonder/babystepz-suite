#pragma once

enum FavKind { FAV_TOY = 0, FAV_FOOD = 1 };

struct FavPickOffsets {
	unsigned lo, hi, hate, rng, info, fav, timeCall, info2, time, ret;
};

struct FavPickFacts {
	int      lo, hi;
	unsigned hateSlot;
	unsigned infoDisp;
	unsigned favDisp;
	unsigned timeDisp;
	unsigned rngAddr;
	unsigned timeSlotAddr;
};

bool favpick_read(const unsigned char *body, unsigned len, unsigned bodyAddr, const FavPickOffsets &o, FavPickFacts *f,
                  char *why, unsigned whyCap);

typedef int (__cdecl *FavPickRng)(int lo, int hi);
typedef int (__cdecl *FavPickTime)(int *);

struct FavPickEnv {
	FavKind      kind;
	FavPickFacts f;
	void        *stock;
	FavPickRng   rng;
	FavPickTime *timeSlot;
	void       (*log)(const char *fmt, ...);
	int        (*taste)(void *baby, int flavorIndex, int *taste);
	int          likedMin;
};

bool favpick_install(const FavPickEnv &env, char *why, unsigned whyCap);

void *favpick_wrapper(FavKind kind);

struct FavPickStats {
	unsigned picks;
	unsigned drawn;
	unsigned none;
	unsigned dead;
	unsigned kept;
	unsigned fallbacks;
	unsigned upgraded;
	unsigned liked;
	unsigned likedNone;
	int      last;
};
FavPickStats favpick_stats(FavKind kind);

void favpick_reset(void);
#define FAVPICK_MAX_LOGGED 100
