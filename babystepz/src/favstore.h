#pragma once
#include "tastestore.h"

#define FS_FIRST        (TS_SPARE + 11u)
#define FS_ALLELES      4u
#define FS_BLOCK        (FS_ALLELES * TS_BYTES_PER_ALLELE)
#define FS_MAX_ENTRIES  32
#define FS_MAX_BABIES   48

enum { FS_TOY = 0, FS_FOOD = 1 };
enum { FS_FAV_TOY = 0, FS_FAV_FOOD = 1, FS_HATE_TOY = 2, FS_HATE_FOOD = 3 };

struct FsEnv {
	unsigned  offGuid;
	unsigned  offPetzInfo;
	unsigned  favDisp[2];
	unsigned  listDisp[4];
	unsigned  offData, offCount, offCapacity;
	int       toyLo, toyHi, foodLo, foodHi;
	int       kindFlavor[16];
	void     *fnReserve;
	bool      save;
	TaSpan  (*spanRead)(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
	bool    (*spanWrite)(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);
	bool    (*access)(void);
	unsigned (*now)(void);
	void    (*log)(const char *fmt, ...);
};

struct FsStats { unsigned looks, loaded, moved, movedEntries, standins, dropped, full, writes, writeBad, memOnly, stale, swaps, faults; };

bool fs_install(const FsEnv &env, char *why, unsigned whyCap);
void fs_remove(void);
bool fs_live(void);
void fs_tick(void *baby);

int  fs_standin(int which, int concept);
bool fs_stock(int list, int concept);

int  fs_favorite(void *baby, int which);
void fs_set_favorite(void *baby, int which, int concept);
int  fs_extras(void *baby, int list, int *out, int cap);
bool fs_extra_has(void *baby, int list, int concept);
bool fs_extra_add(void *baby, int list, int concept);
bool fs_extra_drop(void *baby, int list, int concept);

struct FsSwap { void *baby; int which, field, count; bool on; };
void fs_swap_in(void *baby, int which, FsSwap *s);
void fs_swap_out(FsSwap *s);

void fs_stats(FsStats *out);
