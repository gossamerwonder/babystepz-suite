#pragma once

#define TS_BLOCK_BYTES   96
#define TS_ALLELES       8
#define TS_BYTES_PER_ALLELE 12
#define TS_MAX_FLAVORS   42
#define TS_TEST_FLAVORS  42
#define TS_FORMAT        3
#define TS_KIND_TEST     0xFF
#define TS_KIND_REAL     1
#define TS_HASH_AT       92

enum TsState { TS_ABSENT = 0, TS_PRESENT, TS_DAMAGED, TS_FOREIGN };

struct TasteBlock {
	unsigned char kind;
	unsigned char count;
	unsigned char tableVersion;
	signed char   inborn[TS_MAX_FLAVORS];
	signed char   learned[TS_MAX_FLAVORS];
};

void    ts_encode(const TasteBlock &b, unsigned char out[TS_BLOCK_BYTES]);
TsState ts_decode(const unsigned char in[TS_BLOCK_BYTES], TasteBlock *out);
void    ts_test_pattern(const unsigned char guid[16], TasteBlock *out);
bool    ts_same(const TasteBlock &a, const TasteBlock &b);
bool    ts_parse_guid(const char *hex, unsigned char out[16]);
unsigned ts_fnv32(const unsigned char *p, unsigned n);

#define TS_STOCK_CENTRE   (-1)
#define TS_STOCK_RANGE    0
#define TS_STOCK_MULTI    0
#define TS_STOCK_WEIGHT   100
#define TS_STOCK_WTYPE    1
#define TS_STOCK_CTYPE    0

struct TasteStoreEnv {
	unsigned    offGuid;
	unsigned    offPetzInfo;
	unsigned    offGenome;
	unsigned    offVecA, offVecB;
	unsigned    offVecSize;
	unsigned    vecCount;
	unsigned    chromIndex;
	unsigned    chromCount[3];
	unsigned    offChromData, offChromCount;
	unsigned    alleleSize;
	unsigned    offCentre, offRange, offWeight;
	unsigned    offMulti, offWtype, offCtype;

	int         test;
	bool        haveOnlyGuid;
	unsigned char onlyGuid[16];
	unsigned    checkSecs;

	bool        access;

	const char *recordPath;
	unsigned  (*now)(void);
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);
};

struct TasteStoreStats {
	unsigned ticks;
	unsigned looked;
	unsigned babies;
	unsigned absent, present, damaged, foreign;
	unsigned passed, failed;
	unsigned realLeft;
	unsigned lost;
	unsigned stamped;
	unsigned writeBackOk, writeBackBad;
	unsigned stampedBefore;
	unsigned noGenome;
	unsigned badShape;
	unsigned changed;
	unsigned recordWrites, recordFails, badLines;
	unsigned faults;
	unsigned accessReads, accessWrites, accessWriteBad, accessFaults;
	unsigned spanReads, spanWrites, spanWriteBad;
};

bool tastestore_install(const TasteStoreEnv &env, char *why, unsigned whyCap);

void tastestore_tick(void *baby);

enum TaResult {
	TA_REAL = 0,
	TA_NONE,
	TA_OTHER,
	TA_UNREADY,
	TA_FAIL
};
TaResult taste_read(void *baby, TasteBlock *out);
bool     taste_write(void *baby, const TasteBlock *b);
bool     taste_access(void);

#define TS_SPAN_MAX_ALLELES 12
#define TS_SPARE 0x100u
enum TaSpan { SPAN_STOCK = 0, SPAN_DATA, SPAN_UNREADY, SPAN_FAIL };
TaSpan genome_span_read(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock);
bool   genome_span_write(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in);

bool tastestore_live(void);
void tastestore_remove(void);
void tastestore_stats(TasteStoreStats *out);
void tastestore_summary(char *out, unsigned cap);
