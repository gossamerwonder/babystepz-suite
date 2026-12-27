#pragma once

struct SuckleProbeEnv {
	unsigned offGoalManager, offGoals, offGoalCount, tokSize, offTokGoal, offTokPriority, offTokStatus, offTokPlan, offPlanState, offPlanStep;
	unsigned offPlanSprite, offPlanRuns, offPose;
	int      poseNeed, mouthPx, runsAsk;
	unsigned offState, offGuid, offLocoTarget, offLocoReach;
	unsigned slotGrabbing, slotMouth, slotGetRect, slotBio;
	int      driveFood;
	void   **cursorCell;
	void   **emptyCell;
	void   **herePtr;
	const void *fastList;
	void    *fnInHostArea;
	int    (*goalSuckle)(void);
	bool   (*isBottle)(void *s);
	const char *(*goalName)(int goal);
	unsigned (*nowMs)(void);
	void   (*note)(const char *fmt, ...);
	void   (*log)(const char *fmt, ...);
	void   (*describe)(const void *s, char *out, unsigned cap);
	unsigned heartbeatMs;
	int      offerPx;
	unsigned rowsEpisode, rowsSession;
	unsigned scanMs;
};

struct SuckleProbeStats {
	unsigned episodes;
	unsigned drank;
	unsigned ended;
	unsigned offers;
	unsigned offersToGoal;
	unsigned rows, capped;
	unsigned reachYes, reachNo;
	unsigned faults;
};

bool suckleprobe_install(const SuckleProbeEnv &env, char *why, unsigned whyCap);
bool suckleprobe_live(void);

void suckleprobe_tick(void *baby);

void suckleprobe_reach(void *baby, void *target, int flag, bool answer, bool ours);

void suckleprobe_stats(SuckleProbeStats *s);
void suckleprobe_summary(char *out, unsigned cap);
void suckleprobe_remove(void);
