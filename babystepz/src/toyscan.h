#pragma once

#define TS_NAME_MAX      128
#define TS_MAX_CTORS     128
#define TS_MAX_TOYS      512
#define TS_MAX_PER_TOY   16
#define TS_CTOR_SPAN     0x1000

enum ToyStatus { TOY_OK = 0, TOY_UNREADABLE = 1, TOY_NOT_PE = 2, TOY_BAD_PE = 3 };

struct ToyScanCtor { char name[TS_NAME_MAX]; int concept; };

struct ToyScanToy {
	char          file[64];
	int           status;
	int           own[TS_MAX_PER_TOY];
	unsigned      nOwn;
	int           inherited[TS_MAX_PER_TOY];
	unsigned      nInherited;
	unsigned      nOpaque;
	unsigned      nOrdinal;
	bool          overflow;
};

struct ToyScanStats {
	unsigned engineExports, engineCtors, engineAmbiguous, engineSpare;
	unsigned toys, toysDropped, ok, unreadable, notPe, badPe;
	unsigned carriers;
	unsigned opaqueToys, ordinalToys;
	unsigned distinct;
};

typedef void (*ToyScanLog)(const char *fmt, ...);

void toyscan_reset(void);

bool toyscan_engine(const unsigned char *exe, unsigned size, char *why, unsigned cap, ToyScanLog log);

void toyscan_add_toy(const char *file, const unsigned char *img, unsigned size, ToyScanLog log);
void toyscan_add_unreadable(const char *file, ToyScanLog log);

bool toyscan_files(const char *exePath, const char *toyzDir, char *why, unsigned cap, ToyScanLog log);

unsigned toyscan_concepts(int *out, unsigned cap);

unsigned toyscan_toy_count(void);
const ToyScanToy *toyscan_toy(unsigned i);
unsigned toyscan_ctor_count(void);
const ToyScanCtor *toyscan_ctor(unsigned i);
void toyscan_stats(ToyScanStats *out);
