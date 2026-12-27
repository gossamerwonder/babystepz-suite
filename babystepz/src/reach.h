#pragma once
#include "mood.h"

struct ReachEnv {
	void      **gmVtable;
	unsigned    gmSlots;
	unsigned    slotAddGoal;
	void       *stockAddGoal;
	const void *todoReturn;
	unsigned    offTokenGoal;
	unsigned    offTokenPriority;
	int         ownPriority;
	void       *getGoal;
	unsigned    offGoalName;
	unsigned    offGoalIndex;
	unsigned    offOwner;
	unsigned    offBabyGoalManager;
	unsigned    vslotIsBaby;

	unsigned    holdMinMs, holdMaxMs;
	unsigned    offTokenSprite1;
	unsigned    offTokenSprite2;
	unsigned  (*now)(void);
	void      **emptyCell;
	const void *greetReturn[3];
	bool      (*onBringAdd)(void *baby, void *token);
	const void *bringReturn;
	bool        bringOnly;
	bool      (*onSeatedAdd)(void *owner, void *gm, void *token, const void *ra, bool answerSite);
	const void *seatedAnswerReturn[5];

	void      **babyVtable;
	unsigned    babySlots;
	unsigned    slotPercent;
	void       *stockPercent;
	const void *rollReturn;
	int         percentBase;

	unsigned    offGuid;
	int         maxShift;
	bool      (*moodOf)(void *baby, bool create, MoodParts *out);
	int       (*group)(const char *name);
	bool      (*live)(void);
	unsigned  (*random)(void);
	unsigned  (*rebase)(const void *p);
	void      (*note)(const char *fmt, ...);
	void      (*log)(const char *fmt, ...);
};

struct ReachStats {
	unsigned adds;
	unsigned todo;
	unsigned otherPriority;
	unsigned greetings;
	unsigned notBaby;
	unsigned unknownGoal;
	unsigned notPlay;
	unsigned noMood;
	unsigned held;
	unsigned asked;
	unsigned happy;
	unsigned unhappy;
	unsigned declined;
	unsigned holds;
	unsigned holdsReplaced;
	long long holdMs;
	unsigned bringAdds;
	unsigned bringNotBaby;
	unsigned bringDropped;
	unsigned seatedAsked;
	unsigned seatedHandled;
	unsigned rolls;
	unsigned rollsStock;
	unsigned stockPasses;
	unsigned rollsRaised;
	unsigned raisedPasses;
	unsigned extraPasses;
	long long raisedBp;
	unsigned faults;
};

bool reach_install(const ReachEnv &env, char *why, unsigned whyCap);

bool reach_holds(char *why, unsigned whyCap);

bool reach_live(bool *decline, bool *reapproach);
bool reach_bring_live(void);
bool reach_seated_live(void);
void *reach_saved_add(void);

void reach_stats(ReachStats *out);

void reach_remove(void);
