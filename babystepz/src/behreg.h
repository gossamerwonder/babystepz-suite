#pragma once

struct BehregLayout {
	unsigned goalSize, goalOffTrain, goalOffName, goalOffIndex, goalOffCaller, goalOffClass;
	unsigned planSize, planOffName, planOffIndex, planOffCaller, planOffClass;
	unsigned goalSlots, goalSlotExecute, goalSlotClone;
	unsigned goalSlotFilter;
	unsigned planSlots, planSlotExecute, planSlotClone;
};

struct BehregEnv {
	BehregLayout lay;
	int          (__cdecl *registerGoal)(const void *goal, const void *library);
	int          (__cdecl *registerPlan)(const void *plan, const void *library);
	const void  *(__cdecl *getGoal)(int);
	const void  *(__cdecl *getPlan)(int);
	int          (__cdecl *goalCount)(void);
	int          (__cdecl *planCount)(void);
	void        *goalCtor;
	void        *planCtor;
	void        *goalClone;
	void        *planClone;
	void       **goalBaseVtable;
	void       **planBaseVtable;
	bool       (*readable)(const void *p, unsigned n);
	void       (*log)(const char *fmt, ...);
};

bool behreg_init(const BehregEnv &env, void *goalExecute, void *planExecute, char *why, unsigned whyCap, void *goalFilter = 0);

int behreg_goal(const char *name, int classId, unsigned callerId, bool trainable, char *why, unsigned whyCap);
int behreg_plan(const char *name, int classId, unsigned callerId, char *why, unsigned whyCap);

bool behreg_holds(char *why, unsigned whyCap);

bool behreg_env(const BehregEnv &env, char *why, unsigned whyCap);
int  behreg_class(void *goalExecute, void *planExecute, void *goalFilter, char *why, unsigned whyCap);
int  behreg_goal_in(int cls, const char *name, int classId, unsigned callerId, bool trainable, char *why, unsigned whyCap);
int  behreg_plan_in(int cls, const char *name, int classId, unsigned callerId, char *why, unsigned whyCap);
bool behreg_holds_class(int cls, char *why, unsigned whyCap);

unsigned behreg_goals(void);
unsigned behreg_plans(void);

void behreg_reset(void);
