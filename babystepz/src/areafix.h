#pragma once

enum { AREAFIX_CRIB = 0, AREAFIX_SLIDE = 1, AREAFIX_KINDS = 2 };
#define AREAFIX_MAX_SITES 8

struct AreaFixSite {
	const char          *label;
	int                  kind;
	unsigned char       *window;
	const unsigned char *stock;
	unsigned             windowLen;
	unsigned             callOff;
	unsigned             litOff;
	const char          *literal;
	const char          *literalText;
};

struct AreaFixEnv {
	AreaFixSite   sites[AREAFIX_MAX_SITES];
	unsigned      nSites;
	unsigned      wantMask;
	const void   *strcmpThunk;

	const void   *cribVtable;
	const void   *cribDraw;
	const void   *cribHostVtable;
	const void   *slideDraw;
	const char   *slideName;
	unsigned      offAreaName;
	unsigned      offSprite;
	unsigned      offCribHostVtable;
	unsigned      offSlideName;
	unsigned      vtOffDraw;

	void        (*log)(const char *fmt, ...);
};

struct AreaFixStats {
	unsigned sites[AREAFIX_KINDS];
	unsigned asked[AREAFIX_KINDS];
	unsigned named[AREAFIX_KINDS];
	unsigned fixed[AREAFIX_KINDS];
	unsigned left[AREAFIX_KINDS];
	unsigned faults[AREAFIX_KINDS];
};

unsigned areafix_install(const AreaFixEnv &env, char *why, unsigned whyCap);

bool areafix_holds(char *why, unsigned whyCap);

bool     areafix_site_installed(unsigned i);
unsigned areafix_kinds_mask(void);

bool areafix_remove(void);

void areafix_stats(AreaFixStats *out);
void areafix_forget(void);
void areafix_summary(char *out, unsigned cap);
