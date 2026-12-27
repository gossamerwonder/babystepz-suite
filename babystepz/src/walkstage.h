#pragma once

struct WalkStageEnv {
	bool        gate;
	bool        step;
	bool        help;
	void      **goalVtable;
	unsigned    goalSlots, slotFilter;
	void       *stockFilter;
	void      **stateVtable;
	unsigned    stateSlots, slotExec;
	void       *stockExec;
	unsigned    slotGetStage;
	unsigned    slotSetStage;
	int         skill;
	int         ctxSpontaneous;
	unsigned    offHeld;
	unsigned    offGuid;
	int         minStage;
	int         rateLow;
	int         rate7, rate8, rate9;
	int         stepFrom;
	int         stepUnheld[10];
	int         stepHeld[10];
	int         stockUndoPct;
	bool        dayCap;
	unsigned    offInfo;
	unsigned    offAge;
	void      **babyVtable;
	unsigned    babySlots, slotHelp;
	void       *stockHelp;
	const void *helpReturn;
	unsigned    offEffStage;
	int         helpStage;
	int         helpAs;
	unsigned  (*random)(void);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct WalkStageStats {
	unsigned filterCalls;
	unsigned filterPassed;
	unsigned passedBy[10];
	unsigned refusedBy[10];
	unsigned execCalls;
	unsigned exits;
	unsigned exitsBy[10];
	unsigned rolls;
	unsigned rises;
	unsigned rollsBy[10];
	unsigned risesBy[10];
	unsigned heldSessions;
	unsigned helpCalls;
	unsigned lowered;
	unsigned restored;
	unsigned stockRises;
	unsigned stockSeen;
	unsigned stockKept;
	unsigned stockUndone;
	unsigned setFailed;
	unsigned faults;
	unsigned babies;
	unsigned dayFirstSeen;
	unsigned daySpent;
	unsigned capHeld;
	unsigned capHeldBy[10];
	unsigned capPending;
	unsigned capUndone;
	unsigned capUnread;
	unsigned capNoRoom;
};

bool walkstage_install(const WalkStageEnv &env, char *why, unsigned whyCap);

bool walkstage_holds(char *why, unsigned whyCap);

void walkstage_stats(WalkStageStats *s);

void walkstage_summary(char *out, unsigned cap);

void walkstage_tick(void *baby);

void walkstage_remove(void);
