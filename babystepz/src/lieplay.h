#pragma once

#define LIEPLAY_DEFAULT_KEEP 50
#define LIEPLAY_GRIPS 4
#define LIEPLAY_RUNS  2

struct LiePlayGrip {
	bool left, floor, hand;
	bool rest;
	int  out[LIEPLAY_RUNS][2], in[LIEPLAY_RUNS][2];
};
struct LiePlaySide {
	LiePlayGrip grip[LIEPLAY_GRIPS]; unsigned nGrips;
	int calm[2];
	int enter[2][2], leave[2][2];
	int up[2], down[2];
	int shake[2];
	int swing[2][2], still[2][2];
	int look[2][2];
	int over[2], pass[2];
	int mouth[2][2], mouthAt[2];
	int lift[2][2];
	int layAt[2], layRun[2][2]; bool layHub[2];
};

struct LiePlayEnv {
	bool infants, older;
	int  (*side)(void *baby);
	int  (*wait)(void *baby);
	void (*done)(void *baby);
	bool (*holds)(void *baby);
	bool (*reaches)(void *baby);
	void (*touched)(void *baby);
	bool (*fumbles)(void *baby);
	int  (*happy)(void *baby, void *cause);
	bool (*isSmall)(void *toy);
	bool (*never)(void *sprite);
	bool (*inView)(void *baby);
	const int *handBad; unsigned nHandBad;
	int  adjKind, adjSize, adjEdible;
	void **emptyCell, **cursorCell, **grabCell;
	const void *fastList;
	void *fnInHostArea, *fnInHostAlpo;
	bool (*handAt)(void *baby, int heading, int frame, int ball, int out[2]);
	int  palm[2];
	int  reachPx;
	unsigned offHeldByHand, offCryStage, offHeld, offGuid, offHeading;
	unsigned vsAsleep, vsMapFromUBall, vsPlayScript, vsAttach, vsDetach, vsGetRect, vsGetGrabbing, vsGetAdj, vsSound;
	int  soundUsed, scriptUnder, ubHold, detachWhich, detachHow;
	void *fnAim, *fnAimRate; unsigned offFudger, offNoAim; int aimRate;
	unsigned offPressUsed; void **cellTheirCursor; void *fnCursorNeutral; int cursorNeutral;
	int  (*resolveIds)(int *goal, int *plan, char *why, unsigned cap);
	unsigned offGoalManager, offGoals, offGoalCount, tokSize;
	unsigned offTokGoal, offTokStatus, offTokPriority, offTokPlan, offTokPlanId, offTokLink1, offTokLink2, offTokA, offTokB, offTokC; int statusDelete;
	void *fnTokenCtor, *fnTokenDtor, *fnAddGoal;
	unsigned offPlanState, offPlanStep, offPlanSprite, gmSlotPlanSuccess, gmSlotPlanFail;
	bool (*linkAssign)(void *link, void *sprite);
	unsigned searchCtxMask; int weight, priority, holdPriority;
	const LiePlaySide *sides;
	unsigned playMs, gapMs;
	int      keepPct;
	unsigned (*now)(void);
	int  (__cdecl *rand2)(int lo, int hi);
	void (*log)(const char *fmt, ...);
	void (*note)(const char *fmt, ...);
	void (*describe)(const void *sprite, char *out, unsigned cap);
};

struct LiePlayStats {
	unsigned searches, offers;
	unsigned heldOut, notAdded;
	unsigned plays[2];
	unsigned turns, reaches, grabs, touches, bats, taps, missed, gone, cut, stopped, done;
	unsigned shakes, passes, mouths, looks, lifts, sounds;
	unsigned keeps, keptLong;
	unsigned overs;
	unsigned presses;
	unsigned frames, blends, faults;
};

struct InfantPlayBlend;

bool lieplay_install(const LiePlayEnv &env, char *why, unsigned cap);
void lieplay_remove(void);
bool lieplay_live(void);
void lieplay_tick(void *baby);
void *lieplay_goal_exec(void);
void *lieplay_plan_exec(void);
void *lieplay_goal_filter(void);
int  lieplay_goal(void);

bool lieplay_older(void *baby, int side, int at);
bool lieplay_kept(void *baby);

bool lieplay_playing(void *baby);
void lieplay_stop(void *baby);
int  lieplay_frame(void *baby, int frame);
bool lieplay_blend(void *baby, void *held, InfantPlayBlend *out);
bool lieplay_point(void *baby, void *held, int *roll);
void *lieplay_over(void *maybeBaby);
void lieplay_stats(LiePlayStats *out);
void lieplay_summary(char *out, unsigned cap);
