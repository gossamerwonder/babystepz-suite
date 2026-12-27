#pragma once

struct SatFacts {
	unsigned conceptDisp;
	unsigned conceptVslot;
	unsigned wantDisp;
	unsigned stageDisp;
	unsigned cryDisp;
	unsigned infoDisp;
	unsigned favFoodDisp;
	unsigned foodListDisp;
	unsigned foodCountDisp;
};

typedef int      (*SatFlavorOfFn)(void *sprite, int concept);
typedef unsigned (*SatSpritesFn)(void **out, unsigned cap);

struct SatEnv {
	SatFacts      f;
	void         *stock387, *stock378, *stock627, *stock634;
	SatFlavorOfFn flavorOf;
	SatSpritesFn  sprites;
	void        (*log)(const char *fmt, ...);
};

bool sat_install(const SatEnv &env, char *why, unsigned whyCap);

void *sat_wrapper_387(void);
void *sat_wrapper_378(void);
void *sat_wrapper_627(void);
void *sat_wrapper_634(void);

#define SAT_CODE_LEN 20u
bool sat_getter_code(unsigned char *out, unsigned cap, unsigned conceptDisp);
void **sat_receiver_cell(void);

struct SatStats {
	unsigned wantAsked;
	unsigned wantYes;
	unsigned wantNoReceiver;
	unsigned wantOtherFlavor;
	unsigned cryAsked, cryYes, cryNoReceiver, cryOtherFlavor;
	unsigned favAsked;
	unsigned favYes;
	unsigned findAsked;
	unsigned findLent;
	unsigned findNone;
	unsigned findHit;
	unsigned faults;
	unsigned wantVetoed;
	unsigned cryVetoed;
	unsigned favVetoed;
	unsigned findHidden;
};
SatStats sat_stats(void);

void sat_reset(void);
#define SAT_MAX_LENT   256
#define SAT_MAX_LOGGED 60
