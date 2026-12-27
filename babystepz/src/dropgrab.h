#pragma once

#define DG_WAIT_MS   500u
#define DG_PATCH_LEN 6u

struct DropGrabEnv {
	int         offGrabber;
	int         offControl, offHeld;
	int         offAddY;
	int         offGuid;
	unsigned    slotSetGrabbing;
	const void *babyTable;
	void      **emptyCell;
	unsigned    waitMs, rowsMax;
	unsigned  (*nowMs)(void);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
	void      (*describe)(const void *s, char *out, unsigned cap);
};

struct DropGrabStats {
	unsigned ticks, marked, cleared, failed, inHands, faults;
};

bool dropgrab_wanted(const unsigned char *stock, unsigned len, unsigned planOff, unsigned controlOff, unsigned char *out);

bool dropgrab_install(const DropGrabEnv &env, char *why, unsigned cap);
void dropgrab_remove(void);
void dropgrab_disable(void);
bool dropgrab_live(void);
void dropgrab_tick(void *baby);
void dropgrab_stats(DropGrabStats *out);
void dropgrab_summary(char *out, unsigned cap);
