#pragma once

struct HandoffEnv {
	void   **planVtable;  unsigned planSlots, planSlotExecute;   void *stockPlanExecute;
	void   **stateVtable; unsigned stateSlots, stateSlotExecute; void *stockStateExecute;
	unsigned offGoalManager, offGoals, offGoalCount, goalStride;
	unsigned offTokGoal, offTokStatus, offTokPriority, offTokPlan, offTokPlanId, offTokLink1, offTokLink2, offTokA, offTokB, offTokC;
	int      statusDelete;
	unsigned offPlanState, offPlanStep, offPlanSprite1, offPlanSprite2;
	unsigned gmSlotUpdatePlan, gmSlotPlanSuccess, gmSlotPlanFail, gmSlotGoToStep;
	void    *fnAddGoal, *fnTokenCtor, *fnTokenDtor;
	bool   (*linkAssign)(void *link, void *sprite);
	int      goalPlay, goalBook, kindBook, playPriority;
	int      stepWalk, stepPutDown, stepAfter, stepNext;
	unsigned offLocoNear; int stockNear;
	unsigned vsReach, vsDetach, vsAttach, vsMapFromUBall, vsGetBallPoint, vsGetDrawRect, vsResetStack, vsPushScript, vsTorso, vsGetGrabbing, vsGetAdj,
	         vsConcept, vsComforting, vsCryAbout, vsGotCry, vsWants, vsGotWant;
	int      adjKind;
	unsigned offState; int reachState;
	unsigned offTarget, offScript, offTakeFrame, offPullScript, offHoldCount, offAim, offFrame, offTorsoRate, offTorsoLink, offCryStage;
	int      crawlScript, torsoRate, ubHand, ubHold, resetType, resetArg, detachWhich, detachHow;
	unsigned offFudgers, fudgerSize; int fudgeA, fudgeB; void *fnSetAim;
	void   **cursorCell, **emptyCell;
	unsigned offGuid;
	bool   (*isBaby)(void *s);
	bool   (*handOk)(void *giver, void *recv, void *toy, int *priority, const char **why);
	bool   (*stillThere)(void *s);
	int    (*resolveIds)(int *goal, int *plan, char *why, unsigned cap);
	unsigned (*nowMs)(void);
	void   (*log)(const char *fmt, ...);
	void   (*note)(const char *fmt, ...);
	void   (*describe)(const void *s, char *out, unsigned cap);
	int      nearPx;
	int      reachPx;
	int      farPx;
	unsigned stretchMs;
	unsigned giveUpMs;
	unsigned snatchMs;
};

struct HandoffStats {
	unsigned brings, nearer;
	unsigned refused, started, goalRefused;
	unsigned taken, reached, stretched;
	unsigned takeFailed, gaveUp, friendLeft, toyGone, lost;
	unsigned plays, gotCry, gotWant, turned, faults;
	unsigned raised;
	unsigned snatches, snatched, snatchRefused, snatchFailed;
};

bool handoff_install(const HandoffEnv &env, char *why, unsigned cap);
bool handoff_holds(char *why, unsigned cap);
bool handoff_live(void);
int  handoff_take_goal(void);
void handoff_tick(void *baby);
void handoff_off(const char *why);
void handoff_stats(HandoffStats *out);
bool handoff_play_with(void *baby, void *toy);
bool handoff_snatch(void *thief, void *victim, void *toy, const char **why);
int  handoff_snatch_poll(void *thief, bool *armBack);
void handoff_snatch_end(void *thief);
void handoff_summary(char *out, unsigned cap);
void *handoff_goal_exec(void);
void *handoff_plan_exec(void);
void handoff_remove(void);

int handoff_gap(const int point[2], const int rect[4]);
