#pragma once
#include "tastestore.h"

#define FD_FIRST_ALLELE 13
#define FD_ALLELES      3
#define FD_BLOCK_BYTES  36
#define FD_STOCK_FOODS  9
#define FD_FOODS        11
#define FD_FORMAT       1
#define FD_FORMAT_OURS  2
#define FD_FORMAT_OURS2 3
#define FD_OURS_AT      28
#define FD_OURS2_AT     30
#define FD_HASH_AT      32

enum FdState { FD_ABSENT = 0, FD_PRESENT, FD_DAMAGED };

struct FoodBlock {
	unsigned short present;
	unsigned short inbornKnown;
	signed char    value[FD_FOODS];
	signed char    inborn[FD_FOODS];
};

void    fd_encode(const FoodBlock &b, unsigned char out[FD_BLOCK_BYTES]);
FdState fd_decode(const unsigned char in[FD_BLOCK_BYTES], FoodBlock *out);

struct FoodEnv {
	void       *fnStrength;
	void       *fnSdCtor;
	void       *fnSdDtor;
	void       *fnGetSpriteAttitudes;
	void       *fnSimilarity;
	unsigned    sdSize;
	int         neutral;
	bool      (*withLink)(void *s, void (*fn)(void *ctx, const void *link), void *ctx);
	unsigned    vslotIsBaby;
	unsigned    vslotIsPet;
	void      **emptyCell;
	unsigned    offGuid;
	int         foodFirst, foodLast;
	int         ourFood;
	int         ourFood2;

	bool        relax, likeFade;
	unsigned    likeFadeRatio, strongLikeRatio;
	int         strongLine;

	TaSpan    (*spanRead)(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
	bool      (*spanWrite)(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);
	const char *legacyPath;

	void      (*onChanged)(void *baby, void *sprite, int concept, int value, int inborn, bool hasInborn, const char *why);
	void      (*onStep)(void *baby, void *sprite, int concept, int step, const char *why);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct FoodStats {
	unsigned fed;
	unsigned likes, dislikes;
	unsigned emotions;
	unsigned emotionsSmall;
	unsigned atLimit;
	unsigned inbornRead;
	unsigned inbornKept;
	unsigned inbornNone;
	unsigned inbornNeutral;
	unsigned notFood, full, off;
	unsigned intervals;
	unsigned eased, faded, strongFaded;
	unsigned loaded, badLines;
	unsigned writes, writeFails;
	unsigned fedFaults, relaxFaults;
	unsigned unready;
	unsigned noAccess;
	unsigned other;
	unsigned noStore;
	unsigned fromGenome;
	unsigned migrated;
	unsigned migratedValues;
	unsigned tickFaults;
};

bool food_install(const FoodEnv &env, char *why, unsigned whyCap);

bool food_live(void);

void food_stats(FoodStats *out);

unsigned food_count(void);

void food_tick(void *baby);

bool food_fed(void *baby, void *pers, void *sprite, int concept, unsigned positive, bool readInborn,
              int *value, int *inborn, bool *hasInborn);

bool food_felt(void *baby, void *pers, void *sprite, int concept, unsigned positive, unsigned small_, bool readInborn,
               int *value, int *inborn, bool *hasInborn);

void food_interval(void *baby, unsigned intervalNo);

bool food_get(const unsigned char *guid, int concept, int *value, int *inborn, bool *hasInborn);

void food_remove(void);
