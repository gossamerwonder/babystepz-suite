#pragma once
#include "walkmain.h"

struct WalkPackEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slotPush;
	unsigned    slotStage;
	unsigned    slotStopLayer;
	void       *stockPush;
	const void *locoRet;
	void       *loadFn;
	const void *libs;
	const char *packBase;
	const unsigned char *scpMagic;
	unsigned    scpMagicLen;
	const int  *flavors;
	unsigned    nFlavors;
	int         stage;
	int         skill;
	int         firstId;
	unsigned    offKnownCount;
	unsigned    offDlCount;
	unsigned    offHasDl;
	unsigned    offGuid;
	unsigned    offShift;
	const void *spinRet;
	const int  *spinFlavors;
	unsigned    nSpinFlavors;
	unsigned    turnChain, turnChainMs;
	unsigned    offHeading, offAim, offDiff, offSubstate, offReach;
	unsigned    slotRect;
	unsigned    turnLog;
	unsigned  (*nowMs)(void);
	unsigned    steerBand, slotAim, slotQueue, offFrameSelf, offFrameTarget, steerSkipSub, steerLog, steerFaultMax;
	unsigned    offFrameDist, steerNearPct, steerRestMs;
	unsigned    crawlNearPct;
	unsigned    slotKeep;
	void       *stockKeep;
	bool        mainSet;
	WalkMainEnv mainEnv;
	bool      (*allowed)(void);
	void      (*log)(const char *fmt, ...);
};

struct WalkPackStats {
	unsigned pushes;
	unsigned fromExecute;
	unsigned flavorPushes;
	unsigned walkingOff;
	unsigned belowStage;
	unsigned swapped;
	unsigned swappedBy[8];
	unsigned loads;
	unsigned loadsOk;
	unsigned loadsFailed;
	unsigned reloads;
	unsigned foreign;
	unsigned failedPasses;
	unsigned faults;
	unsigned babies;
	unsigned fromSpin;
	unsigned spinPushes;
	unsigned turnSwapped;
	unsigned turnPassed;
	unsigned turnBy[4];
	unsigned turnLeashed;
	unsigned turnChainMax;
	unsigned turnClosed;
	unsigned turnDone;
	unsigned turnShort;
	unsigned turnWorse;
	unsigned turnStale;
	int      turnMoveMax;
	unsigned steerWeighed;
	unsigned steerStraight;
	unsigned steerTurned;
	unsigned steerNoFrame;
	unsigned steerNoTarget;
	unsigned steerSkipSub;
	unsigned steerFaults;
	unsigned steerClosed;
	unsigned steerOnBearing;
	unsigned steerNearer;
	unsigned steerWorse;
	unsigned steerStale;
	unsigned steerNear;
	unsigned steerNoDist;
	unsigned steerRested;
	unsigned steerRests;
	int      steerDiffMax;
	unsigned crawlKept;
	unsigned crawlEpisodes;
	unsigned crawlKeptSpins;
	unsigned crawlNoFrame;
	unsigned crawlNoDist;
	unsigned crawlFaults;
	unsigned keepAsked;
	unsigned keepKept;
	unsigned keepStock;
	unsigned mainPuts;
	unsigned mainOk;
	unsigned mainAgain;
	unsigned mainRefused;
	unsigned mainNotNow;
	unsigned apiCalls;
	unsigned apiAnswered;
	unsigned apiNotBaby;
};

typedef bool (*WalkPackGet)(const char *fileName, const unsigned char **data, unsigned *size);
void walkpack_set_source(WalkPackGet get);

bool walkpack_check_files(const char *packBase, const unsigned char *magic, unsigned magicLen,
                          unsigned *nScripts, char *why, unsigned whyCap);

struct WalkPackLayout {
	unsigned nWalk;
	unsigned nTurn;
	char     turnNote[240];
};
bool walkpack_scan_scripts(const char *packBase, const unsigned char *magic, unsigned magicLen, int firstId, unsigned n,
                           WalkPackLayout *out, char *why, unsigned whyCap);

bool walkpack_install(const WalkPackEnv &env, char *why, unsigned whyCap);

unsigned walkpack_walk_scripts(void);

bool walkpack_holds(char *why, unsigned whyCap);

bool walkpack_turn_active(void);

bool walkpack_steer_active(void);

bool walkpack_crawl_active(void);

bool walkpack_keep_active(void);

bool walkpack_main_active(void);

int  walkpack_api_count(void);
bool walkpack_turn_twins(void);
int  walkpack_api_script(void *baby, int k, bool turn);
int  walkpack_api_walks(void *baby);
int  walkpack_on_feet(const void *baby);

void walkpack_stats(WalkPackStats *s);

void walkpack_summary(char *out, unsigned cap);

void walkpack_census(char *out, unsigned cap);

void walkpack_remove(void);
