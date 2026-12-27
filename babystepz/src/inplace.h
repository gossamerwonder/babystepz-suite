#pragma once

#define IP_ANSWER_SITES 5

struct InPlaceEnv {
	void       *stockAddGoal;
	void       *fnTokenCtor;
	void       *fnTokenDtor;
	void       *fnInHostAlpo;
	bool      (*linkAssign)(void *link, void *s);
	void      **emptyCell;
	unsigned    vslotGetAdj;
	void      **planVtable;  unsigned planSlots, slotPlanExecute;  void *stockPlanExecute;
	void      **goalVtable;  unsigned goalSlots, slotGoalExecute;  void *stockGoalExecute;
	unsigned    offSeat;
	unsigned    offState;
	unsigned    offGoalManager;
	unsigned    offGoals, offGoalCount, goalStride;
	unsigned    offGuid;
	unsigned    offTokGoal, offTokStatus, offTokPriority, offTokMark, offTokDrop;
	unsigned    offTokSprite1, offTokSprite2, offTokLink1, offTokLink2, offTokPlan;
	unsigned    offPlanState, offPlanStep;
	int         seatAdj, seatKind;
	int         goalChair, goalFace, stateSeated, chairPriority, answerPriority, faceStep, mark, statusRunning, statusDelete;
	const void *answerReturn[IP_ANSWER_SITES];
	unsigned  (*now)(void);
	void      (*describe)(const void *s, char *out, unsigned cap);
	void      (*note)(const char *fmt, ...);
	void      (*log)(const char *fmt, ...);
};

enum InPlaceWhy { IPW_ANSWER_OPEN = 0, IPW_CHAIR_NOT_HEAD, IPW_BUSY, IPW_QUEUE_FULL, IPW_NO_LINK, IPW_GAME_REFUSED,
                  IPW_BRING, IPW_COUNT };

struct InPlaceStats {
	unsigned gateAsked, gateOpen;
	unsigned answerAdds;
	unsigned notSeated;
	unsigned notFace;
	unsigned answered;
	unsigned dropped[IPW_COUNT];
	unsigned linesQuiet;
	unsigned queuedBehind;
	unsigned behindMissing;
	unsigned walksSkipped;
	unsigned chairStarts;
	unsigned guardEnded, guardRepointed;
	unsigned resumed, leftChair;
	unsigned longAnswers;
	unsigned backstopAdded;
	unsigned recsEvicted;
	unsigned faults;
};

bool inplace_install(const InPlaceEnv &env, char *why, unsigned whyCap);

bool inplace_live(void);

bool inplace_events_ok(const void *baby);

bool inplace_seated_add(void *owner, void *gm, void *token, const void *ra, bool answerSite);

void inplace_tick(void *baby);

bool inplace_holds(char *why, unsigned whyCap);

void inplace_stats(InPlaceStats *s);

void inplace_remove(void);
