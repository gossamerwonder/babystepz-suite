#pragma once

struct VoiceHostEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slotPush;
	void       *stockPush;
	void       *inHostArea;
	void       *inHostAlpo;
	int         firstEvent;
	int         lastEvent;
	const int  *babyEvents;
	unsigned    nBabyEvents;
	bool      (*babyEventOk)(const void *baby);
	unsigned  (*now)(void);
	void      **voiceRecCell;
	void      **herePtr;
	bool        noStandIn;
	void      (*note)(const char *fmt, ...);
	void      (*log)(const char *fmt, ...);
};

struct VoiceHostStats {
	unsigned voiceCalls;
	unsigned inRoom;
	unsigned noHost;
	unsigned letThrough;
	unsigned refused;
	unsigned babyCalls;
	unsigned babyNotOk;
	unsigned babyLetThrough;
	unsigned babyRefused;
	unsigned babyLinesQuiet;
	unsigned faults;
	unsigned callFaults;
	unsigned droppedRoom;
	unsigned droppedHosted;
	unsigned hereMatch;
	unsigned hereOff;
};

bool voicehost_install(const VoiceHostEnv &env, char *why, unsigned whyCap);

bool voicehost_holds(char *why, unsigned whyCap);

void voicehost_stats(VoiceHostStats *s);

void voicehost_remove(void);
