#pragma once

#define LIELOOK_TILT       16
#define LIELOOK_PLAY_UP    6
#define LIELOOK_TUMMY      44
#define LIELOOK_TUMMY_MOST 60
#define LIELOOK_BACK       52
#define LIELOOK_BACK_LOW   24
#define LIELOOK_BACK_HIGH  72
#define LIELOOK_BACK_YAW   20

struct LieLookEnv {
	int         (*lies)(void *baby);
	bool        (*playing)(void *baby);
	int         (*carriedSide)(void *baby);
	void        **vtable; unsigned slots, slotUpdate; void *stockUpdate;
	unsigned      vsAsleep, offState, offGuid; int stateDropped, stateHandsIn;
	unsigned      offFrame, offHeading, offYaw, offTilt, offHeadOff, offDropHeading, offCarryHeading, offNoAim;
	unsigned      offYawAim, offYawMode, offYawLow, offYawHigh, offTiltAim, offTiltMode, offTiltLow, offTiltHigh; int aiming;
	const int   (*runs)[3]; unsigned nRuns;
	const int    *face;
	const int   (*playRuns)[3]; unsigned nPlayRuns; const signed char (*playFace)[2];
	unsigned    (*now)(void);
	int         (__cdecl *rand2)(int lo, int hi);
	void        (*log)(const char *fmt, ...);
	void        (*note)(const char *fmt, ...);
};

struct LieLookStats {
	unsigned updates;
	unsigned taken;
	unsigned given;
	unsigned glances, droops;
	unsigned looked;
	unsigned lays;
	unsigned rolls;
	unsigned turns;
	unsigned quick;
	unsigned carries;
	unsigned plays, playUpdates;
	unsigned swings;
	unsigned faults;
};

bool lielook_install(const LieLookEnv &env, char *why, unsigned cap);
void lielook_remove(void);
bool lielook_live(void);
bool lielook_holds(char *why, unsigned cap);
void *lielook_slot_value(unsigned slot);

int  lielook_head_up(void *baby);

void lielook_after(void *baby);

void lielook_stats(LieLookStats *out);
void lielook_summary(char *out, unsigned cap);
