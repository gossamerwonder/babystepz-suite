#pragma once
#include "tastestore.h"

#define MH_SLOTS        10
#define MH_BLOCK_BYTES  24
#define MH_ALLELES      2
#define MH_FIRST_ALLELE 8
#define MH_FORMAT       1
#define MH_HASH_AT      20

enum MhState { MH_ABSENT = 0, MH_PRESENT, MH_DAMAGED };

struct MoodHistBlock {
	unsigned char n;
	unsigned char head;
	signed char   slot[MH_SLOTS];
};

void    mh_encode(const MoodHistBlock &b, unsigned char out[MH_BLOCK_BYTES]);
MhState mh_decode(const unsigned char in[MH_BLOCK_BYTES], MoodHistBlock *out);
int     mh_push(MoodHistBlock *b, int mood);
int     mh_sum(const MoodHistBlock &b);
int     mh_newest(const MoodHistBlock &b);
int     mh_temper_points(const MoodHistBlock &b, int pct);
double  mh_warm_value(const MoodHistBlock &b, int pct);

struct MoodHistEnv {
	unsigned   offGuid;
	unsigned   windowSecs;
	unsigned   sampleSecs;
	int        temperPct;
	int        warmPct;

	TaSpan   (*spanRead)(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
	bool     (*spanWrite)(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);
	bool     (*moodNow)(void *baby, int *mood);
	bool     (*setTemper)(void *baby, int points);
	bool     (*warm)(void *baby, double emotional);
	unsigned (*now)(void);
	void     (*log)(const char *fmt, ...);
	void     (*note)(const char *fmt, ...);
};

struct MoodHistStats {
	unsigned ticks;
	unsigned babies;
	unsigned present, fresh;
	unsigned other;
	unsigned unready;
	unsigned samples;
	unsigned noMood;
	unsigned opened, closed;
	unsigned writes, writeBad;
	unsigned tempers, warmStarts;
	unsigned faults;
};

bool moodhist_install(const MoodHistEnv &env, char *why, unsigned whyCap);

void moodhist_tick(void *baby);

bool moodhist_live(void);
void moodhist_stats(MoodHistStats *out);
void moodhist_summary(char *out, unsigned cap);
void moodhist_remove(void);
