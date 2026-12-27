#pragma once

#define ENC_MAX_EAT_STATES 8
#define ENC_MAX_CONCEPTS   64

enum EncounterVia { EV_FED = 0, EV_HELD_UP, EV_GOAL, EV_COUNT };

struct EncounterEnv {
	unsigned    vslotIsBaby;
	unsigned    vslotConcept;
	unsigned    vslotGetPersonality;
	unsigned    vslotGetActiveGoal;
	unsigned    offPetzInfo;
	unsigned    offHatedToys;
	unsigned    offHatedFoods;
	int         listMax;
	void       *fnIsAfraidOf;
	void       *fnGetMatrix;
	void       *fnGetAssociation;
	bool      (*withLink)(void *s, void (*fn)(void *ctx, const void *link), void *ctx);
	void      **emptyCell, **cursorCell;
	unsigned    offGuid;
	unsigned    offGoalManager;
	unsigned    offTokGoal;
	unsigned    offTokSprite1, offTokSprite2;
	unsigned    offCurrentState;
	int         eatStates[ENC_MAX_EAT_STATES];
	unsigned    nEatStates;
	unsigned    offStateTarget;
	unsigned    offHeldUp;
	int         toyFirst, toyLast, foodFirst, foodLast;
	int         fearLine;
	int         fearFull;
	unsigned    gap;

	bool        likedToys, likedFoods, flavorHates, classThings;
	void       *fnIsAttractedTo;
	unsigned    vslotClassId;
	const void *(__cdecl *getGoal)(int);
	unsigned    offGoalIndex, offGoalName;
	int       (*group)(const char *name);
	int         likeLine, likeFull;
	unsigned    likeRetry;
	bool      (*foodValue)(void *baby, int concept, int *value);
	bool      (*taste)(void *baby, void *sprite, int concept, int *taste);
	bool      (*onLiked)(void *baby, double fraction, double *amount);

	bool      (*onDisliked)(void *baby, double fraction, bool least, double *amount);
	unsigned  (*now)(void);
	void      (*describe)(const void *s, char *out, unsigned cap);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct EncounterStats {
	unsigned ticks;
	unsigned starts[EV_COUNT];
	unsigned notThing;
	unsigned neither;
	unsigned hated, feared;
	unsigned rateLimited;
	unsigned dropped;
	unsigned notMoved;
	unsigned noPersonality;
	unsigned noLink;
	unsigned noMatrix;
	unsigned badList;
	unsigned babies;
	unsigned evicted;
	unsigned classThings;
	unsigned flavorDisliked;
	unsigned playTicks;
	unsigned toyNotAsked;
	unsigned toyNotLiked;
	unsigned toyLiked;
	unsigned toyNotMoved;
	unsigned foodLiked;
	unsigned foodNotLiked;
	unsigned foodRateLimited;
	unsigned foodNotMoved;
	unsigned faults;
};

bool encounter_install(const EncounterEnv &env, char *why, unsigned whyCap);

bool encounter_affinity(void *baby, void *sprite, double *aff);

void encounter_tick(void *baby);

bool encounter_live(void);

void encounter_stats(EncounterStats *out);

void encounter_remove(void);
