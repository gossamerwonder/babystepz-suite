#pragma once
#include "tastestore.h"

#define PT_N            10
#define PT_BLOCK_BYTES  36
#define PT_ALLELES      3
#define PT_FIRST_ALLELE 10
#define PT_FORMAT       1
#define PT_HASH_AT      32
#define PT_SECTION_NAME "[Personality Traits]"
#define PT_SECTION_MAX  400

enum PtTrait {
	PT_LIVELINESS = 0, PT_PLAYFULNESS, PT_INDEPENDENCE, PT_NAUGHTINESS, PT_NURTURING,
	PT_FINICKINESS, PT_INTELLIGENCE, PT_MESSINESS, PT_QUIRKINESS, PT_METABOLISM
};
extern const char *const PT_NAMES[PT_N];

enum PtState { PT_ABSENT = 0, PT_PRESENT, PT_DAMAGED };

struct TraitBlock {
	unsigned short emit;
	unsigned char  base[PT_N];
	unsigned char  cur[PT_N];
};

void    pt_encode(const TraitBlock &b, unsigned char out[PT_BLOCK_BYTES]);
PtState pt_decode(const unsigned char in[PT_BLOCK_BYTES], TraitBlock *out);

struct LnzTraits {
	int  v[PT_N];
	bool section;
	int  bad;
};
void     pt_parse_lnz(const char *text, LnzTraits *out);
unsigned pt_format_section(const int v[PT_N], char *out, unsigned cap);

void pt_roll(unsigned (*random)(void), const int lo[PT_N], const int hi[PT_N], int livelyFloor, int out[PT_N]);

int  pt_clamp(int trait, int base, int cur, int drift, int livelyFloor);

enum PtKind { PT_KIND_NONE = 0, PT_KIND_FOOD, PT_KIND_BABY, PT_KIND_THING };

struct TraitsEnv {
	unsigned offGuid;

	bool     newRandom;
	int      driftMax;
	int      livelyFloor;
	bool     nurture;
	int      nurturePct;
	bool     intel;     int intelPct;
	bool     metab;     int metabPct;
	int      rangeLo[PT_N], rangeHi[PT_N];

	bool     (*phenoRead)(void *baby, int out[PT_N]);
	bool     (*phenoWrite)(void *baby, int trait, int value);
	int      (*lnzText)(void *baby, const char **text);
	bool     (*lnzOwners)(void *baby, void *out[2]);
	int      (*lnzDrop)(void *baby);
	TaSpan   (*spanRead)(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
	bool     (*spanWrite)(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);
	int      (*kindOf)(void *sprite);
	bool     (*fullnessRead)(void *baby, int *v);
	bool     (*fullnessAdd)(void *baby, int delta);

	unsigned (*now)(void);
	unsigned (*random)(void);
	void     (*log)(const char *fmt, ...);
	void     (*note)(const char *fmt, ...);
};

struct TraitsStats {
	unsigned marked;
	unsigned seen;
	unsigned settledNew, settledLoaded;
	unsigned rolled;
	unsigned fromLnz;
	unsigned reseeded;
	unsigned floored;
	unsigned phenoWrites, phenoResynced;
	unsigned leftAlone;
	unsigned unready;
	unsigned blockWrites, blockBad;
	unsigned nurtureCalls, nurtureMoved, nurtureAtBand;
	unsigned passesAsked, passesExtra, passesSkipped;
	unsigned fullSamples, fullMoved;
	long long fullDelta;
	unsigned hookCalls, hookAppended;
	unsigned hookMisses;
	unsigned cacheDrops, cacheDropFails;
	unsigned faults;
};

bool traits_install(const TraitsEnv &env, char *why, unsigned whyCap);
bool traits_live(void);
void traits_born(void *baby);
void traits_tick(void *baby);
void traits_reinforced(void *baby, void *s1, void *s2, unsigned positive, unsigned small_);
unsigned traits_learn_passes(void *baby);
const char *traits_section_for(void *linez, unsigned *len);
bool traits_nudge(void *baby, int trait, int hundredths);
bool traits_values(void *baby, int base[PT_N], int cur[PT_N]);
void traits_stats(TraitsStats *out);
void traits_summary(char *out, unsigned cap);
void traits_remove(void);
