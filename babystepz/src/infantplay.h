#pragma once

#define INFANTPLAY_DEFAULT_S        18
#define INFANTPLAY_DEFAULT_GAP_S    15
#define INFANTPLAY_DEFAULT_REACH_PX 40
#define INFANTPLAY_HEADINGS         9

struct InfantPlayEnv {
	bool (*sits)(void *baby);
	int  (*happy)(void *baby, void *cause);
	bool (*isBaby)(void *sprite);
	bool (*holds)(void *baby);
	bool (*reaches)(void *baby);
	int  (*isDoll)(void *sprite);
	void **emptyCell, **cursorCell;
	const void *fastList;
	void *fnInHostArea, *fnInHostAlpo;
	unsigned offState, offHeldByHand, offCryStage, offFrame, offAction, offHeld, offGuid; int stateHeld;
	unsigned vsAsleep, vsMapFromUBall, vsPlayScript, vsAttach, vsDetach, vsHeadTrack; unsigned offHeadRate;
	unsigned vsGetRect, vsGetGrabbing, vsGetAdj, vsSound;
	int adjKind, adjSize, adjEdible, maxSize; const int *badKinds; unsigned nBadKinds;
	int soundUsed;
	int (*resolveIds)(int *goal, int *plan, char *why, unsigned cap);
	unsigned offGoalManager, offTokGoal, offTokStatus, offTokPriority, offTokSprite, offTokPlan, offTokPlanId; int statusDelete;
	unsigned offPlanState, offPlanStep, offPlanSprite, gmSlotPlanSuccess, gmSlotPlanFail;
	bool (*linkAssign)(void *link, void *sprite);
	unsigned searchCtxMask; int weight, priority, holdPriority, playGoal;
	void *fnStateCopy, *fnStateDtor, *fnCoords; unsigned offBallz, offBallState, stateSize;
	unsigned offBsFrame, offBsHeading, offBsBounds, offFrBalls, ballStride;
	int handBall, pickFrame, reachPx;
	void *fnAim, *fnAimRate; unsigned offFudger, offNoAim; int aimRate;
	int scriptSit, scriptPick, scriptHold, scriptBack, ubHold, detachWhich, detachHow;
	int downFirst, downLast, upFirst, upLast;
	int shakeA[2], shakeB[2], lower[2], look[2], mouth[2], raise[2];
	int passFirst, passLast;
	int shakeSoundA, shakeSoundB;
	unsigned playMs, gapMs;
	unsigned (*now)(void);
	int (__cdecl *rand2)(int lo, int hi);
	void (*log)(const char *fmt, ...);
	void (*note)(const char *fmt, ...);
	void (*describe)(const void *sprite, char *out, unsigned cap);
};

struct InfantPlayStats {
	unsigned searches, offers, plans, turns, picks, grabs, given, taken, done, cut, outOfReach, missed, gone, slipped, shakes, passes, looks, mouths, sounds, frames, blends, faults;
};

struct InfantPlayBlend { int left, glide, from[2]; };

bool infantplay_install(const InfantPlayEnv &env, char *why, unsigned cap);
void infantplay_remove(void);
bool infantplay_live(void);
void infantplay_tick(void *baby);
void *infantplay_goal_exec(void);
void *infantplay_plan_exec(void);
void *infantplay_goal_filter(void);
int  infantplay_goal(void);
bool infantplay_playable(void *toy);
bool infantplay_ball_at(void *baby, int heading, int frame, int ball, int out[2]);
bool infantplay_takes(void *baby, void *toy);
bool infantplay_instead(void *baby, void *token);
int  infantplay_frame(void *baby, int action, int frame);
bool infantplay_blend(void *baby, void *held, InfantPlayBlend *out);
void infantplay_stats(InfantPlayStats *out);
void infantplay_summary(char *out, unsigned cap);
