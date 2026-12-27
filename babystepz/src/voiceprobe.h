#pragma once

struct VoiceProbeEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slotEvents;
	unsigned    slotHeard;
	unsigned    slotListening;
	void       *stockEvents;
	void       *stockHeard;
	void      **voiceRecCell;
	void      **shlCell;
	unsigned  (*now)(void);
	void      (*note)(const char *fmt, ...);
	void      (*log)(const char *fmt, ...);
};

struct VoiceProbeStats {
	unsigned eventsCalls;
	unsigned heardCalls;
	unsigned words;
	unsigned eventsInWord;
	unsigned filed;
	unsigned filedNoWord;
	unsigned gatedInWord;
	unsigned babyMissedWord;
	unsigned babyFiledNothing;
	unsigned heardLines;
	unsigned listening;
	unsigned reacted;
	unsigned faults;
};

bool voiceprobe_install(const VoiceProbeEnv &env, char *why, unsigned whyCap);

bool voiceprobe_holds(char *why, unsigned whyCap);

void voiceprobe_stats(VoiceProbeStats *s);

void voiceprobe_flush(void);

void voiceprobe_remove(void);
