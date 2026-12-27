#pragma once

#define LP_MAX_NAMES 24
#define LP_NAME_LEN  48

struct LikePullEnv {
	unsigned    vslotIsBaby;
	unsigned    offOwner;
	unsigned    offBabyGoalManager;
	unsigned    offGoalName;
	unsigned    offGoalIndex;
	unsigned    offGuid;
	void      **emptyCell, **cursorCell;
	int         maxPull;
	const char *goals;
	bool        things, babies;
	bool      (*thingAffinity)(void *baby, void *sprite, double *aff);
	bool      (*babyAffinity)(void *baby, void *other, double *aff);
	unsigned  (*nowMs)(void);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct LikePullGoal {
	char     name[LP_NAME_LEN];
	unsigned asked;
	unsigned withTarget;
	unsigned moved;
	long long sum;
};

struct LikePullStats {
	unsigned asked;
	unsigned noGoal, noOwner, notBaby, ownerMismatch, indexMismatch;
	unsigned notListed;
	unsigned listed;
	unsigned noTarget;
	unsigned thingTargets, babyTargets;
	unsigned switchedOff;
	unsigned unreadable;
	unsigned noFeeling;
	unsigned pulled, pushed;
	long long sum;
	int      largest, smallest;
	unsigned faults;
	unsigned nGoals;
	LikePullGoal goal[LP_MAX_NAMES];
};

bool likepull_install(const LikePullEnv &env, char *why, unsigned whyCap);

int  likepull_goal_term(void *goalManager, void *goal, int index, void *sprite1, void *sprite2);

bool likepull_live(void);
void likepull_stats(LikePullStats *out);

void likepull_remove(void);
