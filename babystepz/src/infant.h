#pragma once

struct InfantEnv {
	bool        on;
	bool      (*isInfant)(void *baby);
	int       (*leftAge)(void *baby);
	bool        fullCrawl;
	void      **babyVtable;
	unsigned    babySlots;
	unsigned    slotAdvance;
	void       *stockAdvance;
	unsigned    slotGetStage;
	unsigned    slotSetStage;
	unsigned    offInfo;
	unsigned    offAge;
	int         skillWalk, skillSpeech, skillGrasp;
	unsigned    offGuid;
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct InfantStats {
	unsigned calls;
	unsigned infantCalls;
	unsigned walkHeld, speechHeld;
	unsigned graspHeld;
	unsigned shiftedCalls;
	unsigned shiftedSteps;
	unsigned crawlCalls;
	unsigned crawlSteps;
	unsigned plainCalls;
	unsigned setFailed;
	unsigned faults;
};

bool infant_install(const InfantEnv &env, char *why, unsigned whyCap);

bool infant_holds(char *why, unsigned whyCap);

bool infant_of(void *baby);

void *infant_slot_value(unsigned slot);

void infant_stats(InfantStats *s);

void infant_summary(char *out, unsigned cap);

void infant_remove(void);
