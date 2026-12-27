#pragma once

#define LIEDOWN_DEFAULT_S 60
#define LIEDOWN_PRIORITY  99
#define LIEDOWN_SCRIPTS   8u

struct LieDownEnv {
	bool               (*isInfant)(void *baby);
	bool                 layBack;
	int                  landSit, landLie;
	int                (*headUp)(void *baby);
	void               **emptyCell;
	unsigned             offState, offAction, offGuid;
	int                  stateHeld, stateLanding, stateHandsIn;
	unsigned             vsAsleep, vsPlayScript;
	int                (*resolveIds)(int *goal, int *plan, char *why, unsigned cap);
	unsigned             offGoalManager, offGoals, offGoalCount, tokSize;
	unsigned             offTokGoal, offTokPriority, offTokStatus, offTokPlanId, offTokLink1, offTokLink2, offTokA, offTokB, offTokC;
	unsigned             statusDelete;
	void                *fnTokenCtor, *fnTokenDtor, *fnAddGoal;
	bool               (*linkAssign)(void *link, void *sprite);
	unsigned             offPlanState, offPlanStep, gmSlotPlanSuccess, gmSlotPlanFail;
	int                  priority;
	const int           *idles[2]; unsigned nIdles[2];
	int                  breath[2], stir[2], roll[2];
	bool               (*lyingPlay)(void *baby, int side, int at);
	void               (*lyingStop)(void *baby);
	bool               (*lyingKept)(void *baby);
	unsigned             stayMs;
	bool                 crawlOff;
	int                  crawl, belly;
	unsigned             vsAbleCrawl;
	unsigned           (*now)(void);
	int                (__cdecl *rand2)(int lo, int hi);
	void               (*log)(const char *fmt, ...);
	void               (*note)(const char *fmt, ...);
};

struct LieDownStats {
	unsigned asked;
	unsigned asleep;
	unsigned late;
	unsigned straight;
	unsigned keptDown;
	unsigned added;
	unsigned refused;
	unsigned downs;
	unsigned rolls[2];
	unsigned rollsBusy;
	unsigned scripts;
	unsigned done;
	unsigned lifted;
	unsigned cut;
	unsigned plays;
	unsigned offs;
	unsigned kept;
	unsigned faults;
};

bool liedown_install(const LieDownEnv &env, char *why, unsigned cap);
void liedown_remove(void);
bool liedown_live(void);

void liedown_tick(void *baby);

void liedown_put_down(void *baby, bool floor, bool shift);
int  liedown_land(void *baby, int id);
int  liedown_lies(void *baby);
bool liedown_laid(void *baby);
int  liedown_turn(void *baby);
bool liedown_settles(void *baby);

void *liedown_goal_exec(void);
void *liedown_plan_exec(void);

void liedown_stats(LieDownStats *out);
void liedown_summary(char *out, unsigned cap);
