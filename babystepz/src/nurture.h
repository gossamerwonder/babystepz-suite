#pragma once

struct NurtureEnv {
	bool         learn;
	bool         play;
	int          learnPct;
	int          learnCutPct;
	int          scoldExtraPct;
	bool         learnSize100;
	int          playGain;
	int          playCut;

	void       **playVtable;
	unsigned     playSlots;
	unsigned     slotFilter;
	void        *stockFilter;
	unsigned     targetArg;
	unsigned     handleSprite;

	const void  *dollFns[8];
	unsigned     dollSlots[8];
	unsigned     ndoll;
	unsigned     vslotGetAdj;
	unsigned     offConcept;
	const char *(*conceptName)(int concept);

	int        (*nurturing)(void *baby);
	unsigned   (*random)(void);
	void       (*log)(const char *fmt, ...);
	void       (*note)(const char *fmt, ...);
};

struct NurtureStats {
	unsigned dollAsks, dollYes, dollFaults;
	unsigned byClass, byConcept, bySoft;
	unsigned exSize100, exEdible, exMoving, exBlanket;
	unsigned learnAsks, learnAt50, learnNoRead, learnNotDoll, learnSkippedKept;
	unsigned learnExtra, learnDropped, learnScoldExtra;
	unsigned filterCalls, filterPositive, filterAt50, filterNoRead, filterNotDoll, filterUp, filterDown;
	long long weightBefore, weightAfter;
	unsigned faults;
};

bool nurture_install(const NurtureEnv &env, char *why, unsigned whyCap);

bool nurture_holds(char *why, unsigned whyCap);
bool nurture_learn_live(void);
bool nurture_play_live(void);

int nurture_is_doll(void *sprite, bool size100Ok, const char **why);

unsigned nurture_learn_passes(void *baby, void *s1, void *s2, unsigned positive, unsigned stockPasses);

int nurture_play_pct(int n, int gain, int cut);
int nurture_learn_extra_pct(int n, int pct);
int nurture_learn_drop_pct(int n, int pct);

void nurture_stats(NurtureStats *out);
void nurture_remove(void);
