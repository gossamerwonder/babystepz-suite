#pragma once

struct MotionProbeEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slotPop;
	unsigned    slotGetRect;
	void       *stockPop;
	const void *locoRet;
	void      **shlCell;
	const unsigned char *moduleBase;
	unsigned    moduleSize;
	unsigned    preferredBase;
	const char *csvPath;
	unsigned    maxLines;
	unsigned  (*now)(void);
	void      (*note)(const char *fmt, ...);
	void      (*log)(const char *fmt, ...);
};

struct MotionProbeStats {
	unsigned calls;
	unsigned locoCalls;
	unsigned gated;
	unsigned lines;
	unsigned written;
	unsigned episodes;
	unsigned popMoved;
	unsigned outMoved;
	unsigned capped;
	unsigned faults;
	unsigned scripts;
};

bool motionprobe_install(const MotionProbeEnv &env, char *why, unsigned whyCap);

bool motionprobe_holds(char *why, unsigned whyCap);

void motionprobe_stats(MotionProbeStats *s);

void motionprobe_summary(char *out, unsigned cap);

void motionprobe_flush(void);

void motionprobe_remove(void);
