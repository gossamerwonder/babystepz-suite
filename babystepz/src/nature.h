#pragma once

#define NAT_INDEPENDENCE  2
#define NAT_NAUGHTINESS   3
#define NAT_MESSINESS     7
#define NAT_METABOLISM    9

struct NatureEnv {
	bool        goals, shape, tug, mess;
	bool        unstick, hair;

	int       (*trait)(void *baby, int t);

	void      **throwVtable;  unsigned throwSlots;  void *throwStock;
	void      **hoardVtable;  unsigned hoardSlots;  void *hoardStock;
	unsigned    slotFilter;
	int         goalLowPct, goalHighPct;

	void      **babyVtable;   unsigned babySlots;
	unsigned    slotTug;      void *stockTug;
	unsigned    offTugCount;
	int         tugStock;
	int         tugPct;
	unsigned    offGuid;

	void      **shlCell;      unsigned offPressed, offPressedBefore;
	unsigned    slotPetBall;  void *stockPetBall;
	unsigned    slotUBall, slotAmTickled;
	unsigned    offFlag;
	unsigned    offXBallz, offLnz, offCounts, offAdded, offAddedOn;     int addedMax;
	void      **grabCell;
	unsigned    offGm, offGmOn, gmSlotGoalOf;    int tickleLine;
	unsigned    offState;     int stateSuckle;
	bool      (*keepPress)(void *baby);

	int       (*bio)(void *baby, int index);
	bool      (*fatRead)(void *baby, int *f);
	bool      (*fatWrite)(void *baby, int f);
	int         fatBio;
	int         upperStock, lowerStock;
	int         upperSpan, lowerSpan;
	int         shapePct;

	unsigned char       *siteA, *siteB;
	const unsigned char *stockA, *stockB;
	unsigned             siteLen;
	int         dispA, dispB;
	int         dispThis;
	int         messLowPct, messHighPct;

	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct NatureStats {
	  unsigned filterCalls, filterWeights, filterMoved, filterUp, filterDown;
	         long long weightBefore, weightAfter;
	  unsigned shapeLooks, shapeOverrides, shapeRestores, shapeFirst, shapeNoRead;
	  unsigned tugCalls, tugActive, tugHeld, tugEarly, tugReleased;
	  unsigned rollsA, rollsB, rollsMoved;
	         long long rollSumBefore, rollSumAfter;
	  unsigned presses, pressTickled, pressRefused, pressKept, unstuck, hairs;
	unsigned faults;
	unsigned babies;
};

bool nature_install(const NatureEnv &env, char *why, unsigned whyCap);

bool nature_holds(char *why, unsigned whyCap);

void nature_tick(void *baby);

void nature_stats(NatureStats *out);
void nature_summary(char *out, unsigned cap);

int  nature_goal_pct(int naughtiness);
int  nature_roll_pct(int messiness);
int  nature_scale_roll(int n, int messiness);
void nature_thresholds(int metabolism, int *upper, int *lower);
int  nature_fatness(int v, int upper, int lower);
int  nature_tug_ticks(int independence, int naughtiness);

void nature_remove(void);
