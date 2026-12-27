#pragma once
#include "bytepatch.h"

#define DIRT_MAX_BABIES   64u
#define DIRT_MAX_ROUTES   8u
#define DIRT_MAX_SOURCES  128u
#define DIRT_MAX_UNHOOK   4u
#define DIRT_MAX_DT_MS    2000u
#define DIRT_MAX_FAULTS   8u
#define DIRT_CRY_RETRY_MS 5000u
#define DIRT_CRY_DECILES  11u
#define DIRT_CRY_HUNGRY_S { 6, 20, 28, 32, 45, 53, 60, 77, 124, 148, 302 }

enum DirtRouteHow { DIRT_ROUTE_NONE = 0, DIRT_ROUTE_FIELD = 1, DIRT_ROUTE_HELD = 2 };

struct DirtRoute {
	const void *ret;
	int         how;
	unsigned    off;
	const char *name;
};

enum DirtSource { DS_DIAPER, DS_EAT, DS_FIGHT, DS_OUTDOOR, DS_AROUND, DS_BATH, DS_CHANGE, DS_SCRUB, DS_N };

struct DirtEnv {
	void      **babyVtable;      unsigned babySlots;
	unsigned    slotRect, slotDiaper, slotAdj, slotAsleep, slotHolding, slotChew, slotBath, slotGetBio, slotSetBio;
	void       *stockChew, *stockBath;
	void       *diaperRaw;
	void      **userGrabCell;
	void       *fnInHostArea;
	void       *fnInHostAlpo;
	unsigned    areaSlotIndoor;
	const void *fastList;
	void       *stainVt, *diaperVt;
	unsigned    diaperSpriteAt;
	unsigned    offDiaperDirty;
	unsigned    offPetzInfo, offSickByte;
	int         bioDirt, bioFever;
	unsigned    offGuid;
	unsigned    slotCry, slotSoothe;
	unsigned    offCryStage, offState;
	int         cryStage, cryConcept, sootheBy, stateDrink;
	int         adjKind;
	int         kindRag, kindTowel, kindSponge, kindCookie, kindBottle, kindJuice, kindBlob;
	unsigned    offHitBy;
	DirtRoute   routes[DIRT_MAX_ROUTES]; unsigned nRoutes;
	BytePatch   unhook[DIRT_MAX_UNHOOK]; unsigned nUnhook;

	bool        unhookNeglect, diaper, eat, fight, outdoor, around, bath, change, scrub, sickness, cry;
	int         diaperAfterS, diaperPerMin, eatPerBite, fightPerHit, fightGapS, fightPx, outdoorPerMin;
	int         aroundPerMin, aroundCap, nearPx, bathAmount, changeAmount, scrubPerS, scrubMovePx;
	int         sickFrom, sickMaxPct, sickIntervalS, censusS;
	int         cryFrom, cryGapS;

	unsigned  (*now)(void);
	unsigned  (*random)(void);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
	void      (*washed)(void *baby, int how, unsigned ms);
};

struct DirtStats {
	unsigned babies, ticks, faults;
	unsigned events[DS_N];
	long long amount[DS_N];
	unsigned bites, bitesMessy, bitesClean, bitesRepeat, bitesNoRoute, bitesNoSource;
	unsigned baths, changes;
	unsigned censuses, stains, newStains, looseDirty, sourcesDropped;
	unsigned blobHits;
	unsigned fightsSeen;
	unsigned scrubMs, outdoorMs, diaperMs;
	unsigned rolls, fevers;
	unsigned cries, cryRefused, crySoothed;
};

unsigned dirt_cry_hungry_ms(unsigned r);

bool dirt_install(const DirtEnv &env, char *why, unsigned whyCap);

void dirt_enable(bool on);
bool dirt_enabled(void);

bool dirt_holds(char *why, unsigned whyCap);

void dirt_tick(void *baby);

void dirt_bite(void *baby, void *blob, const void *ret);
void dirt_bath(void *baby);

void dirt_census(void);

void *dirt_replacement_for(unsigned slot);

bool dirt_live(void);
void dirt_stats(DirtStats *out);
void dirt_summary(char *out, unsigned cap);
const char *dirt_source_name(int source);

void dirt_remove(void);
