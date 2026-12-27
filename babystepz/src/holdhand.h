#pragma once

#define HH_MAX_FAULTS 8u

struct HoldHandEnv {
	void       *stockHoldPoint;
	void       *ballOffset;
	unsigned    slotRect;
	unsigned    offHeld, offBall, offBallSet, offBallPos, offState, offGuid;
	int         stateDrink;
	int         holdBall, holdBall2;
	int         handBall;
	const void *babyTable;
	const int (*parked)[2];
	unsigned    nParked;
	void      **emptyCell;
	int         leftBall;
	int       (*between)(void *baby, void *held, int from[2], int *glide);
	bool      (*point)(void *baby, void *held, int *roll);
	void       *setNow;
	unsigned    offFudgers, fudgerSize;
	const int (*turns)[2]; unsigned nTurns;
	unsigned    rowsMax;
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
	void      (*describe)(const void *s, char *out, unsigned cap);
};

struct HoldHandStats {
	unsigned calls, notHeld, otherBall, drink, placed, otherPoint, moved, runs, faults;
	unsigned alignCalls, alignMoved, alignOther;
	unsigned between;
	unsigned pointed;
	int      lastOther;
	int      maxPx;
};

bool holdhand_install(const HoldHandEnv &env, char *why, unsigned whyCap);
void holdhand_remove(void);
void holdhand_disable(void);
bool holdhand_live(void);
void *holdhand_wrapper(void);
void *holdhand_align(void);
bool holdhand_parked(int frame);
void holdhand_stats(HoldHandStats *out);
void holdhand_summary(char *out, unsigned cap);
