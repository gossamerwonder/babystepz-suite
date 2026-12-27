#pragma once

typedef int (*GoalTermFn)(void *goalManager, void *goal, int index);

typedef int (*GoalLikeFn)(void *goalManager, void *goal, int index, void *sprite1, void *sprite2);

struct GoalPrefEnv {
	unsigned char       *site;
	const unsigned char *stock;
	unsigned             siteLen;
	const unsigned char *resume;
	int                  low, high;
	bool                 restore;
	GoalTermFn           term;
	int                  offManager, offGoal, offIndex;
	GoalLikeFn           like;
	int                  offSprite1, offSprite2;
	void               (*log)(const char *fmt, ...);
};

struct GoalPrefStats {
	unsigned calls;
	unsigned below, above;
	unsigned long long attitudeSum;
	unsigned termCalls;
	unsigned termMoved;
	long long termSum;
	unsigned termFaults;
	unsigned likeCalls;
	unsigned likeMoved;
	long long likeSum;
	unsigned likeFaults;
};

bool goalpref_install(const GoalPrefEnv &env, char *why, unsigned whyCap);

bool goalpref_term_live(void);

bool goalpref_like_live(void);

void goalpref_like_off(void);

bool goalpref_holds(char *why, unsigned whyCap);

void goalpref_stats(GoalPrefStats *out);

const unsigned char *goalpref_stub(unsigned *len);

bool goalpref_remove(void);
