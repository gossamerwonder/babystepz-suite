#pragma once
#include "learn.h"

#define E1_MAX_TYPES     32
#define E1_HANDLER_LEN   32
#define E1_DELETE_ABOVE  75
#define E1_ANGER_AT      90
#define E2_STRONG_ABOVE  75

struct EmotionMap {
	unsigned ntypes;
	int      slot[E1_MAX_TYPES];
	char     handler[E1_MAX_TYPES][E1_HANDLER_LEN];
	unsigned timeDateStamp, sizeOfImage;
};

bool emotion_map_parse(const char *text, EmotionMap *out, char *why, unsigned whyCap);

enum EmotionHandler { EH_HAPPY = 0, EH_SAD, EH_ANGRY, EH_COUNT };

struct EmotionEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slotDispatch;
	void       *nowDispatch;
	unsigned    slot[EH_COUNT];
	void       *now[EH_COUNT];
	EmotionMap  map;

	unsigned    offGoalManager;
	unsigned    vslotDeleteAll;
	unsigned    offGoals, offGoalCount, goalStride, offGoalId;
	unsigned    offEmotionManager;
	void       *emotionManagerVtable;
	unsigned    offIdCounter;
	void      **emptyCell;
	void      **cursorCell;

	bool        deleteGoals;

	bool        teach;
	signed char valence[E1_MAX_TYPES];
	int         strongAbove;
	bool        skipCursor;
	bool        noGoalCause;
	unsigned    vslotGetPersonality;
	unsigned    vslotGetActiveGoal;
	void       *fnReinforce;
	void       *fnTokenCtor, *fnTokenDtor;
	void       *fnDetach;
	void      (*describe)(const void *s, char *out, unsigned cap);
	void      (*onReinforce)(void *baby, void *s1, void *s2, unsigned positive, unsigned small_, const char *source);
	void      (*onFirstSeen)(void *baby, int type, int strength);

	bool        inHost, food;
	bool      (*pick)(void *baby, const void *goalTok, bool wantFed, bool wantHost, bool wantOffered, LearnPick *out);
	bool      (*onFood)(void *baby, void *pers, void *sprite, int concept, unsigned positive, unsigned small_, bool readInborn,
	                    int *value, int *inborn, bool *hasInborn);
	bool      (*isInfant)(void *baby);

	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct EmotionStats {
	unsigned dispatches;
	unsigned byType[E1_MAX_TYPES];
	unsigned faceOnly;
	unsigned unknownType;
	unsigned calls[EH_COUNT];
	unsigned firsts[EH_COUNT];
	unsigned overLine[EH_COUNT];
	unsigned deleteCalls;
	unsigned goalsDeleted;
	unsigned runningDeleted;
	unsigned deleteOff;
	unsigned noGoalManager;
	unsigned angerLine;
	unsigned noManager;
	unsigned epochs;
	unsigned evicted;
	unsigned faults;
	unsigned taught;
	unsigned taughtPos, taughtFull;
	unsigned causeToken, causeGoal;
	unsigned cursorSkipped;
	unsigned noCause;
	unsigned goalCauseOff;
	unsigned noPersonality;
	unsigned teachFaults;
	unsigned felt;
	unsigned fedGoal;
	unsigned fedToken;
	unsigned foodSteps;
	unsigned foodNotRecorded;
	unsigned hostAbout;
	unsigned hostKept;
	unsigned offered;
	unsigned offeredNothing;
	unsigned pickFaults;
	unsigned infantSkipped;
};

bool emotion_valence(const EmotionMap *map, const char *list, signed char *out, char *why, unsigned whyCap);

bool emotion_install(const EmotionEnv &env, char *why, unsigned whyCap);

void *emotion_slot_value(unsigned slot);

typedef void *(*EmotionAbove)(unsigned slot, const void *current);
bool emotion_holds(EmotionAbove above, char *why, unsigned whyCap);

bool emotion_live(void);

bool emotion_teaching(void);

void emotion_stats(EmotionStats *out);

void emotion_remove(void);
