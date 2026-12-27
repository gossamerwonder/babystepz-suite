#pragma once
#include "tastestore.h"

#define FL_NFLAVORS       17
#define FL_TABLE_VERSION  1
#define FL_MAX_FOOD_CONCEPTS 16

struct FlavorDef { const char *name; int value; };
extern const FlavorDef FL_TABLE[FL_NFLAVORS];

int flavor_index(int adj7);

struct FlavorEnv {
	TaResult (*readBlock)(void *baby, TasteBlock *out);
	bool     (*writeBlock)(void *baby, const TasteBlock *b);
	bool     (*adj7)(void *sprite, int *value);
	unsigned    offGuid;
	int         foodFirst, foodLast;

	bool        learn;
	bool        lists;
	int         sharePct;
	int         likePct, hatePct;
	bool        rollOlder;
	bool        relax, likeFade;
	unsigned    likeFadeRatio, strongLikeRatio;
	int         strongLine;

	bool        byConcept;
	int         conceptFlavor[FL_MAX_FOOD_CONCEPTS];
	bool        draw;
	int         drawPct;
	bool      (*concept)(void *sprite, int *out);
	void     *(*personality)(void *baby);

	unsigned  (*now)(void);
	unsigned  (*random)(void);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct FlavorStats {
	unsigned marked;
	unsigned rolled;
	unsigned bornDropped;
	unsigned fed;
	unsigned learned;
	unsigned noFlavor;
	unsigned notFood;
	unsigned blocksMade;
	unsigned olderChecked;
	unsigned olderRolled;
	unsigned atLimit;
	unsigned leftAlone;
	unsigned unready;
	unsigned writeFails;
	unsigned appealCalls, appealMoved;
	unsigned byConceptUsed;
	unsigned drawAsked;
	unsigned drawNotFood;
	unsigned drawNoFlavor;
	unsigned drawNoBaby;
	unsigned drawNoBlock;
	unsigned drawAdded;
	unsigned blockReads;
	unsigned babiesMapped;
	unsigned intervals, relaxedBabies, eased, faded, strongFaded;
	unsigned faults;
};

bool flavor_install(const FlavorEnv &env, char *why, unsigned whyCap);
bool flavor_live(void);
void flavor_born(void *baby);
void flavor_tick(void *baby);
void flavor_fed(void *baby, void *sprite, int concept, int step, const char *why);
int  flavor_appeal(void *baby, void *sprite, int concept, int value);
int  flavor_draw_add(void *personality, void *sprite);
bool flavor_taste(void *baby, void *sprite, int concept, int *taste);
int  flavor_hate(void *baby, int flavorIndex, int *taste);
int  flavor_of(void *sprite, int concept);
void flavor_interval(void *baby, unsigned intervalNo);
void flavor_stats(FlavorStats *out);
void flavor_summary(char *out, unsigned cap);
void flavor_remove(void);

void flavor_roll(unsigned (*random)(void), int likePct, int hatePct, TasteBlock *out);
