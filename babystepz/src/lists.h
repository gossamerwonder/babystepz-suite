#pragma once
#include "tastestore.h"

enum ListKind { LK_FAV_TOY = 0, LK_FAV_FOOD, LK_HATE_TOY, LK_HATE_FOOD, LK_COUNT };

#define LL_FIRST_ALLELE  16
#define LL_ALLELES       9
#define LL_BLOCK_BYTES   108
#define LL_HEAD_BYTES    8
#define LL_ENTRY_BYTES   96
#define LL_HASH_AT       104
#define LL_FORMAT        1
#define LL_MAX_CLASSES   16
#define LL_MAX_ENTRIES   64

struct LlEntry {
	unsigned char kind;
	unsigned char fed;
	unsigned char nclass;
	unsigned char concept;
	short         cls[LL_MAX_CLASSES];
};
enum LlState { LL_ABSENT = 0, LL_PRESENT, LL_DAMAGED };

unsigned ll_entry_bytes(const LlEntry &e);
bool     ll_encode(const LlEntry *e, unsigned n, unsigned char out[LL_BLOCK_BYTES]);
LlState  ll_decode(const unsigned char in[LL_BLOCK_BYTES], LlEntry *out, unsigned cap, unsigned *n);

struct ListsEnv {
	unsigned    vslotIsBaby;
	unsigned    vslotIsPet;
	unsigned    vslotConcept;
	unsigned    vslotClassId;
	unsigned    vslotGetPersonality;
	void       *fnIsAttractedTo;
	void       *fnIsAfraidOf;
	void       *fnGetMatrix;
	void       *fnSpriteIdCtor;
	void       *fnLookUpKey;
	void       *fnReserve;
	bool      (*withLink)(void *s, void (*fn)(void *ctx, const void *link), void *ctx);
	void      **emptyCell, **cursorCell;
	unsigned    offGuid;
	unsigned    offPetzInfo;
	unsigned    offList[LK_COUNT];
	unsigned    offData, offCount, offCapacity;
	unsigned    offMatrixKeys, offMatrixKeyCount, keySize;
	unsigned    offKeyCells, offKeyCellCount, offMatrixValues;
	unsigned    spriteIdSize;
	int         toyFirst, toyLast, foodFirst, foodLast;
	int         ourFoodFirst, ourFoodLast;
	int         neverHatedFood;

	bool        favorites;
	bool        hates;
	bool        fade;
	bool        overridesStock;
	bool        foodFromFeeding;
	int         likeLine;
	int         attitudeLine;

	TaSpan    (*spanRead)(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
	bool      (*spanWrite)(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);
	const char *legacyPath;
	void      (*describe)(const void *s, char *out, unsigned cap);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct ListsStats {
	unsigned calls;
	unsigned notListable;
	unsigned outOfRange;
	unsigned tested;
	unsigned attracted, afraid, neither;
	unsigned added[LK_COUNT];
	unsigned classAdded;
	unsigned alreadyNotOurs;
	unsigned movedOff;
	unsigned stockOverridden;
	unsigned milkGuard;
	unsigned favoritesOff, hatesOff;
	unsigned noPersonality, noPetzInfo, noLink, oddList;
	unsigned recordFull;
	unsigned intervals;
	unsigned checks;
	unsigned dropped[LK_COUNT];
	unsigned stale;
	unsigned oddRow;
	unsigned loaded, badLines;
	unsigned writes, writeFails;
	unsigned unready;
	unsigned noAccess;
	unsigned other;
	unsigned noStore;
	unsigned fromGenome;
	unsigned migrated;
	unsigned migratedEntries;
	unsigned tickFaults;
	unsigned learnFaults, fadeFaults;
	unsigned foodFromPlay;
	unsigned foodCalls;
	unsigned fedAdded[2];
	unsigned kindsConverted;
	unsigned kindsDropped;
	unsigned fedAlready;
	unsigned fedDropped[2];
	unsigned fedStale;
	unsigned foodNoInborn;
	unsigned foodMilkGuard;
	unsigned foodFaults;
};

bool lists_install(const ListsEnv &env, char *why, unsigned whyCap);

void lists_state(bool *adding, bool *fading);

void lists_stats(ListsStats *out);

unsigned lists_record_count(void);

void lists_reinforced(void *baby, void *s1, void *s2, unsigned positive, unsigned small_, const char *source);

void lists_interval(void *baby, unsigned intervalNo);

void lists_tick(void *baby);

void lists_food(void *baby, void *sprite, int concept, int value, int inborn, bool hasInborn, const char *why);

bool lists_food_live(void);

void lists_remove(void);
