#pragma once
#include "bytepatch.h"
#include "tastestore.h"

#define SPLAT_MAX_BABIES 48
#define SPLAT_MAX_EACH   16
#define SPLAT_SHAPES     3
#define SPLAT_FIRST      (TS_SPARE + 3u)
#define SPLAT_ALLELES    1u
#define SPLAT_BLOCK      (SPLAT_ALLELES * TS_BYTES_PER_ALLELE)
#define SPLAT_KEEP       3
#define SPLAT_OLD_ALLELES 8u
#define SPLAT_OLD_BLOCK  (SPLAT_OLD_ALLELES * TS_BYTES_PER_ALLELE)

struct SplatSaved { int ball, colour; signed char dir[3]; };
bool splat_rec_pack(const SplatSaved *s, int n, unsigned char out[SPLAT_BLOCK]);
int  splat_rec_unpack(const unsigned char in[SPLAT_BLOCK], SplatSaved out[SPLAT_KEEP]);
int  splat_rec_unpack_old(const unsigned char in[SPLAT_OLD_BLOCK], SplatSaved *out, int cap);
void splat_dir_round(signed char dir[3]);

struct SplatEnv {
	BytePatch   site[3];
	void       *fnHit;
	void       *fnDrawPaint;
	void       *fnCartesian;
	void       *fnRotate;
	void       *fnPaintCtor;
	void       *fnBlockCtor;
	void      **babyVtable;
	const unsigned char *ballOk;  unsigned nBalls;
	int         shapes;
	void     *(*texture)(int shape);
	int         reach[SPLAT_SHAPES];
	int       (*chance)(int n);

	bool      (*allowed)(void);
	const unsigned char *art[SPLAT_SHAPES];  unsigned artSide;
	bool        tones;
	bool      (*paletteGame)(unsigned char *table);
	bool      (*paletteBlob)(const unsigned char *game, unsigned char *table);
	bool      (*paletteBaby)(void *baby, const unsigned char *game, unsigned char *table);
	void       *fnIsClothing;
	void       *fnSetRemap;

	int         size;
	int         max;
	bool        bath, scrub;
	int         scrubS;
	int         lastS;
	bool        save;

	unsigned    offGuid;
	TaSpan    (*spanRead)(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
	bool      (*spanWrite)(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);
	bool      (*access)(void);

	unsigned  (*now)(void);
	void      (*log)(const char *fmt, ...);
};

struct SplatStats { unsigned hits, splats, missed, refused, replaced, draws, washed, scrubbed, expired, faults, loaded, writes, writeBad, memOnly, moved, recoloured, plain, noBrightz, shape[SPLAT_SHAPES]; };

bool splat_install(const SplatEnv &env, char *why, unsigned whyCap);
bool splat_holds(char *why, unsigned whyCap);
void splat_show(bool on);
void splat_tick(void *baby);
void splat_washed(void *baby, int how, unsigned ms);
int  splat_count(void *baby);
int  splat_shown(void *baby, int ball, int colour);
int  splat_shape(void *baby, int i);
void splat_stats(SplatStats *out);
bool splat_live(void);
void splat_remove(void);
