#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "tastestore.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

#define MAX_SEEN    64
#define MAX_RECORD  256
#define MAX_FAULTS  3
#define RETRY_SECS  5

static const unsigned char MAGIC[4] = { 0x4D, 0x7A, 0x54, 0x73 };

unsigned ts_fnv32(const unsigned char *p, unsigned n)
{
	unsigned h = 2166136261u, i;
	for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
	return h;
}

void ts_encode(const TasteBlock &b, unsigned char out[TS_BLOCK_BYTES])
{
	unsigned i, h; unsigned n = b.count > TS_MAX_FLAVORS ? TS_MAX_FLAVORS : b.count;
	memset(out, 0, TS_BLOCK_BYTES);
	memcpy(out, MAGIC, 4);
	out[4] = TS_FORMAT; out[5] = b.kind; out[6] = (unsigned char)n; out[7] = b.tableVersion;
	for (i = 0; i < n; i++) { out[8 + 2 * i] = (unsigned char)b.inborn[i]; out[9 + 2 * i] = (unsigned char)b.learned[i]; }
	h = ts_fnv32(out, TS_HASH_AT);
	out[TS_HASH_AT] = (unsigned char)h; out[TS_HASH_AT + 1] = (unsigned char)(h >> 8);
	out[TS_HASH_AT + 2] = (unsigned char)(h >> 16); out[TS_HASH_AT + 3] = (unsigned char)(h >> 24);
}

TsState ts_decode(const unsigned char in[TS_BLOCK_BYTES], TasteBlock *out)
{
	unsigned i, n, h, want; TasteBlock t;
	if (memcmp(in, MAGIC, 4) != 0) return TS_ABSENT;
	if (in[4] != TS_FORMAT) return TS_DAMAGED;
	if (in[5] != TS_KIND_TEST && in[5] != TS_KIND_REAL) return TS_DAMAGED;
	n = in[6];
	if (n > TS_MAX_FLAVORS) return TS_DAMAGED;
	for (i = 8 + 2 * n; i < TS_HASH_AT; i++) if (in[i]) return TS_DAMAGED;
	h = ts_fnv32(in, TS_HASH_AT);
	want = (unsigned)in[TS_HASH_AT] | (unsigned)in[TS_HASH_AT + 1] << 8 | (unsigned)in[TS_HASH_AT + 2] << 16 | (unsigned)in[TS_HASH_AT + 3] << 24;
	if (h != want) return TS_DAMAGED;
	memset(&t, 0, sizeof(t));
	t.kind = in[5]; t.count = (unsigned char)n; t.tableVersion = in[7];
	for (i = 0; i < n; i++) {
		t.inborn[i] = (signed char)in[8 + 2 * i]; t.learned[i] = (signed char)in[9 + 2 * i];
		if (t.inborn[i] < -100 || t.inborn[i] > 100 || t.learned[i] < -100 || t.learned[i] > 100) return TS_DAMAGED;
	}
	*out = t;
	return TS_PRESENT;
}

static int pattern_value(const unsigned char guid[16], char tag, unsigned i)
{
	unsigned char buf[18];
	memcpy(buf, guid, 16); buf[16] = (unsigned char)tag; buf[17] = (unsigned char)i;
	return (int)(ts_fnv32(buf, 18) % 201u) - 100;
}

void ts_test_pattern(const unsigned char guid[16], TasteBlock *out)
{
	unsigned i;
	memset(out, 0, sizeof(*out));
	out->kind = TS_KIND_TEST; out->count = TS_TEST_FLAVORS; out->tableVersion = 0;
	for (i = 0; i < TS_TEST_FLAVORS; i++) {
		out->inborn[i]  = (signed char)pattern_value(guid, 'I', i);
		out->learned[i] = (signed char)pattern_value(guid, 'L', i);
	}
}

bool ts_same(const TasteBlock &a, const TasteBlock &b)
{
	unsigned i;
	if (a.kind != b.kind || a.count != b.count || a.tableVersion != b.tableVersion) return false;
	for (i = 0; i < a.count && i < TS_MAX_FLAVORS; i++) if (a.inborn[i] != b.inborn[i] || a.learned[i] != b.learned[i]) return false;
	return true;
}

struct Seen {
	void          *baby;
	unsigned char  guid[16];
	unsigned       next;
	unsigned char  last[TS_BLOCK_BYTES];
	bool           haveLast;
	bool           shapeLogged;
};

static TasteStoreEnv   g_env;
static TasteStoreStats g_st;
static bool            g_live = false;
static bool            g_access = false;
static Seen            g_seen[MAX_SEEN];
static unsigned        g_nseen = 0;
static unsigned char   g_rec[MAX_RECORD][16];
static unsigned        g_nrec = 0;

static const char HEXD[] = "0123456789abcdef";
static void hex16(const unsigned char *g, char *out)
{
	unsigned i;
	for (i = 0; i < 16; i++) { out[2 * i] = HEXD[g[i] >> 4]; out[2 * i + 1] = HEXD[g[i] & 15]; }
	out[32] = 0;
}

static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static bool in_record(const unsigned char *g)
{
	unsigned i;
	for (i = 0; i < g_nrec; i++) if (!memcmp(g_rec[i], g, 16)) return true;
	return false;
}

bool ts_parse_guid(const char *s, unsigned char out[16])
{
	unsigned char g[16]; unsigned i;
	while (*s == ' ' || *s == '\t') s++;
	for (i = 0; i < 16; i++) {
		int hi = hexval(s[2 * i]), lo;
		if (hi < 0) return false;
		lo = hexval(s[2 * i + 1]);
		if (lo < 0) return false;
		g[i] = (unsigned char)(hi << 4 | lo);
	}
	s += 32;
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
	if (*s) return false;
	memcpy(out, g, 16);
	return true;
}

static bool parse_line(char *s)
{
	unsigned char g[16]; unsigned i;
	for (i = 0; i < 16; i++) {
		int hi = hexval(s[2 * i]), lo = hexval(s[2 * i + 1]);
		if (hi < 0 || lo < 0) return false;
		g[i] = (unsigned char)(hi << 4 | lo);
	}
	if (s[32] && s[32] != ' ') return false;
	if (in_record(g)) return true;
	if (g_nrec >= MAX_RECORD) return false;
	memcpy(g_rec[g_nrec++], g, 16);
	return true;
}

static bool load_record(char *why, unsigned cap)
{
	HANDLE h; DWORD size, rd = 0, err; char *buf, *line, *next;
	g_nrec = 0;
	if (!g_env.recordPath) return true;
	h = CreateFileA(g_env.recordPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) {
		err = GetLastError();
		if (err == ERROR_FILE_NOT_FOUND) return true;
		if (err == ERROR_PATH_NOT_FOUND) _snprintf(why, cap, "the folder for %s does not exist", g_env.recordPath);
		else _snprintf(why, cap, "cannot open %s (%lu): stamping again could overwrite a baby already stamped", g_env.recordPath, err);
		why[cap - 1] = 0;
		return false;
	}
	size = GetFileSize(h, NULL);
	if (size == INVALID_FILE_SIZE || size > (1u << 20)) { CloseHandle(h); _snprintf(why, cap, "%s is not a file under 1 MB", g_env.recordPath); why[cap - 1] = 0; return false; }
	buf = (char *)HeapAlloc(GetProcessHeap(), 0, size + 1);
	if (!buf) { CloseHandle(h); _snprintf(why, cap, "no memory to read %s", g_env.recordPath); why[cap - 1] = 0; return false; }
	if (size && (!ReadFile(h, buf, size, &rd, NULL) || rd != size)) {
		err = GetLastError(); CloseHandle(h); HeapFree(GetProcessHeap(), 0, buf);
		_snprintf(why, cap, "cannot read %s (%lu)", g_env.recordPath, err); why[cap - 1] = 0;
		return false;
	}
	CloseHandle(h);
	buf[rd] = 0;
	for (line = buf; line && *line; line = next) {
		char *e;
		next = strchr(line, '\n');
		if (next) *next++ = 0;
		for (e = line + strlen(line); e > line && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'); ) *--e = 0;
		if (!*line || *line == '#') continue;
		if (!parse_line(line)) g_st.badLines++;
	}
	HeapFree(GetProcessHeap(), 0, buf);
	return true;
}

static void append_record(const unsigned char *g, unsigned t)
{
	char line[96], gh[33]; HANDLE h; DWORD wr = 0; int o; bool ok = false;
	if (!g_env.recordPath) return;
	hex16(g, gh);
	h = CreateFileA(g_env.recordPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h != INVALID_HANDLE_VALUE) {
		static const char HEAD[] = "# Memoryz taste-storage test: the babies given a test block, one GUID and the time (seconds since 1970) per line.\r\n"
		                           "# Delete this file to let the test stamp again. Memoryz only appends.\r\n";
		if (GetFileSize(h, NULL) == 0) WriteFile(h, HEAD, sizeof(HEAD) - 1, &wr, NULL);
		SetFilePointer(h, 0, NULL, FILE_END);
		o = _snprintf(line, sizeof(line) - 1, "%s %u\r\n", gh, t);
		ok = o > 0 && WriteFile(h, line, (DWORD)o, &wr, NULL) && wr == (DWORD)o && FlushFileBuffers(h);
		CloseHandle(h);
	}
	if (ok) g_st.recordWrites++;
	else {
		g_st.recordFails++;
		if (g_env.log) g_env.log("taste store test: could not write %s (%lu); the test will stamp up to the limit again next session", g_env.recordPath, GetLastError());
	}
}

enum { RD_OK = 0, RD_NOPETZ, RD_NOGENOME, RD_SHAPE };

static int genome_ptr(void *baby, unsigned char **al, unsigned which = 1)
{
	void *pi, *g; unsigned char **data, *ch; unsigned v, c; int n;
	pi = AT(baby, g_env.offPetzInfo, void *);
	if (!pi) return RD_NOPETZ;
	g = AT(pi, g_env.offGenome, void *);
	if (!g) return RD_NOGENOME;
	for (v = 0; v < 2; v++) {
		unsigned off = v ? g_env.offVecB : g_env.offVecA;
		data = AT(g, off, unsigned char **);
		n = AT(g, off + g_env.offVecSize, int);
		if (!data || n != (int)g_env.vecCount) return RD_SHAPE;
		for (c = 0; c < g_env.vecCount; c++) {
			ch = data[c];
			if (!ch) return RD_SHAPE;
			if (AT(ch, g_env.offChromCount, int) != (int)g_env.chromCount[c]) return RD_SHAPE;
			if (v == which && c == g_env.chromIndex) {
				*al = AT(ch, g_env.offChromData, unsigned char *);
				if (!*al) return RD_SHAPE;
			}
		}
	}
	return RD_OK;
}

static const unsigned char *allele_at(const unsigned char *al, unsigned i) { return al + (size_t)i * g_env.alleleSize; }

static void read_block(const unsigned char *al, unsigned char out[TS_BLOCK_BYTES], bool *allStock, bool *flagsStock)
{
	unsigned i; bool st = true, fl = true;
	for (i = 0; i < TS_ALLELES; i++) {
		const unsigned char *a = allele_at(al, i);
		memcpy(out + TS_BYTES_PER_ALLELE * i,     a + g_env.offCentre, 4);
		memcpy(out + TS_BYTES_PER_ALLELE * i + 4, a + g_env.offRange,  4);
		memcpy(out + TS_BYTES_PER_ALLELE * i + 8, a + g_env.offWeight, 4);
		if (a[g_env.offMulti] != TS_STOCK_MULTI || a[g_env.offWtype] != TS_STOCK_WTYPE || a[g_env.offCtype] != TS_STOCK_CTYPE) fl = false;
		if (*(const int *)(a + g_env.offCentre) != TS_STOCK_CENTRE || *(const int *)(a + g_env.offRange) != TS_STOCK_RANGE ||
		    *(const int *)(a + g_env.offWeight) != TS_STOCK_WEIGHT) st = false;
	}
	*flagsStock = fl; *allStock = st && fl;
}

static void write_block(unsigned char *al, const unsigned char in[TS_BLOCK_BYTES])
{
	unsigned i;
	for (i = 0; i < TS_ALLELES; i++) {
		unsigned char *a = al + (size_t)i * g_env.alleleSize;
		memcpy(a + g_env.offCentre, in + TS_BYTES_PER_ALLELE * i,     4);
		memcpy(a + g_env.offRange,  in + TS_BYTES_PER_ALLELE * i + 4, 4);
		memcpy(a + g_env.offWeight, in + TS_BYTES_PER_ALLELE * i + 8, 4);
	}
}

static TsState classify(const unsigned char blk[TS_BLOCK_BYTES], bool allStock, bool flagsStock, TasteBlock *tb)
{
	if (allStock) return TS_ABSENT;
	if (memcmp(blk, MAGIC, 4) != 0) return TS_FOREIGN;
	if (!flagsStock) return TS_DAMAGED;
	return ts_decode(blk, tb);
}

static void logf_(const char *fmt, ...)
{
	char buf[400]; va_list ap;
	if (!g_env.log) return;
	va_start(ap, fmt); _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap); buf[sizeof(buf) - 1] = 0;
	g_env.log("%s", buf);
}

static void look(void *baby, Seen *sn, bool first)
{
	unsigned char *al = NULL, blk[TS_BLOCK_BYTES]; int rc; TasteBlock tb, want; TsState st; char gh[33]; unsigned t = g_env.now(); bool allStock, flagsStock;

	sn->next = t + (g_env.checkSecs ? g_env.checkSecs : 60);
	rc = genome_ptr(baby, &al);
	if (rc != RD_OK) {
		if (rc == RD_NOPETZ || rc == RD_NOGENOME) { g_st.noGenome++; sn->next = t + RETRY_SECS; return; }
		g_st.badShape++;
		if (!sn->shapeLogged) {
			sn->shapeLogged = true;
			hex16(sn->guid, gh);
			logf_("taste store test: baby %s left alone: her genome is not two vectors of three chromosomes of 43, 10 and 25 alleles (the pins describe that)", gh);
		}
		return;
	}
	g_st.looked++;
	read_block(al, blk, &allStock, &flagsStock);
	if (sn->haveLast && memcmp(sn->last, blk, TS_BLOCK_BYTES) != 0) {
		g_st.changed++;
		hex16(sn->guid, gh);
		logf_("taste store test: baby %s: the 96 bytes changed since the last look (not by this test)", gh);
	}
	memcpy(sn->last, blk, TS_BLOCK_BYTES); sn->haveLast = true;

	st = classify(blk, allStock, flagsStock, &tb);
	hex16(sn->guid, gh);
	if (st == TS_FOREIGN) {
		g_st.foreign++;
		if (first) logf_("taste store test: baby %s: alleles 0..7 of her looks chromosome hold neither stock values nor a Memoryz block (somebody else's data): left alone, never overwritten", gh);
		return;
	}
	if (st == TS_DAMAGED) {
		g_st.damaged++;
		if (first) logf_("taste store test: baby %s: a block with the magic but a bad format, kind, count, padding, hash, value or flag: left alone", gh);
		return;
	}
	if (st == TS_PRESENT) {
		g_st.present++;
		if (tb.kind == TS_KIND_REAL) {
			g_st.realLeft++;
			if (first) logf_("taste store test: baby %s carries a real taste block (%u flavors): left alone", gh, tb.count);
			return;
		}
		ts_test_pattern(sn->guid, &want);
		if (ts_same(tb, want)) {
			g_st.passed++;
			if (first) logf_("taste store test: baby %s PASS: the test block is there and matches its GUID's pattern%s", gh,
			                 in_record(sn->guid) ? " -- stamped in an earlier session, saved by the game, loaded again: the round trip holds"
			                                     : " (not in the record file)");
		} else {
			g_st.failed++;
			logf_("taste store test: baby %s FAIL: a test block, but not the pattern this baby's GUID gives (first byte pair %d,%d vs %d,%d)", gh,
			      tb.inborn[0], tb.learned[0], want.inborn[0], want.learned[0]);
		}
		return;
	}
	g_st.absent++;
	if (in_record(sn->guid)) {
		if (first) g_st.lost++;
		if (first) logf_("taste store test: baby %s was stamped in an earlier session but carries no block now: LOST (the game did not save it, or the baby was re-initialised)", gh);
		return;
	}
	if (g_env.haveOnlyGuid && memcmp(sn->guid, g_env.onlyGuid, 16) != 0) {
		if (first) logf_("taste store test: baby %s has no block; not stamped (taste_store_guid names another baby)", gh);
	} else if (g_env.test > 0 && (int)g_nrec < g_env.test) {
		unsigned char back[TS_BLOCK_BYTES], enc[TS_BLOCK_BYTES]; TasteBlock got; bool backOk, bAll, bFlags;
		ts_test_pattern(sn->guid, &want);
		ts_encode(want, enc);
		write_block(al, enc);
		read_block(al, back, &bAll, &bFlags);
		backOk = memcmp(back, enc, TS_BLOCK_BYTES) == 0 && bFlags && ts_decode(back, &got) == TS_PRESENT && ts_same(got, want);
		if (backOk) g_st.writeBackOk++;
		else { g_st.writeBackBad++; logf_("taste store test: baby %s: read back different bytes right after the write", gh); }
		memcpy(sn->last, back, TS_BLOCK_BYTES);
		g_st.stamped++;
		if (g_nrec < MAX_RECORD) memcpy(g_rec[g_nrec++], sn->guid, 16);
		append_record(sn->guid, t);
		logf_("taste store test: baby %s STAMPED with the test pattern (%u flavors, kind 0xFF) in alleles 0..%u of her looks chromosome (genome chromosome %u); read back %s. "
		      "Her phenotype is untouched. Save and restart, then it should say PASS; tools\\baby_loadcheck.py says beforehand whether the game will load the saved file, and tools\\baby_taste.py reads the block from it",
		      gh, (unsigned)TS_TEST_FLAVORS, (unsigned)TS_ALLELES - 1, g_env.vecCount + g_env.chromIndex, backOk ? "ok" : "WRONG");
	} else if (first) {
		logf_("taste store test: baby %s has no block; not stamped (%u of the %d allowed are stamped)", gh, g_nrec, g_env.test);
	}
}

static void tick_inner(void *baby)
{
	unsigned i, t; Seen *sn = NULL; bool first = false;
	for (i = 0; i < g_nseen; i++) if (g_seen[i].baby == baby) { sn = &g_seen[i]; break; }
	if (!sn) {
		if (g_nseen >= MAX_SEEN) return;
		sn = &g_seen[g_nseen++];
		memset(sn, 0, sizeof(*sn));
		sn->baby = baby;
		memcpy(sn->guid, (char *)baby + g_env.offGuid, 16);
		g_st.babies++;
		first = true;
	} else if (memcmp(sn->guid, (char *)baby + g_env.offGuid, 16) != 0) {
		memcpy(sn->guid, (char *)baby + g_env.offGuid, 16);
		sn->haveLast = false; sn->shapeLogged = false; g_st.babies++;
		first = true;
	} else {
		t = g_env.now();
		if (t < sn->next) return;
	}
	look(baby, sn, first);
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool tastestore_install(const TasteStoreEnv &env, char *why, unsigned cap)
{
	if (g_live || g_access) return refuse(why, cap, "already installed");
	if (env.test <= 0 && !env.access) return refuse(why, cap, "taste_store_test is 0 and no feature asked for the access");
	if (!env.now) return refuse(why, cap, "no clock");
	if (env.vecCount != 3 || env.chromIndex >= env.vecCount || env.chromCount[env.chromIndex] < TS_ALLELES) return refuse(why, cap, "the genome layout is not what the block needs (three chromosomes a vector, and the looks chromosome holds at least 8 alleles)");
	if (env.alleleSize < 0x14 || env.offCentre + 4 > env.alleleSize || env.offRange + 4 > env.alleleSize || env.offWeight + 4 > env.alleleSize ||
	    env.offMulti >= env.alleleSize || env.offWtype >= env.alleleSize || env.offCtype >= env.alleleSize) return refuse(why, cap, "a field offset is past the allele");
	if (env.offCentre == env.offRange || env.offCentre == env.offWeight || env.offRange == env.offWeight) return refuse(why, cap, "two of the three block fields share an offset");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st));
	g_nseen = 0; g_nrec = 0;
	if (env.test > 0) {
		if (!load_record(why, cap)) return false;
		g_st.stampedBefore = g_nrec;
	}
	g_live = env.test > 0;
	g_access = true;
	return true;
}

void tastestore_tick(void *baby)
{
	unsigned code = 0;
	if (!g_live || !baby) return;
	g_st.ticks++;
	__try { tick_inner(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_st.faults++;
		if (g_env.log) g_env.log("taste store test: exception 0x%08X reading a baby's genome%s", code,
		                         g_st.faults >= MAX_FAULTS ? "; the test is OFF for the rest of this session" : "");
		if (g_st.faults >= MAX_FAULTS) g_live = false;
	}
}

static TaResult read_inner(void *baby, TasteBlock *out)
{
	unsigned char *al = NULL, blk[TS_BLOCK_BYTES]; int rc; TasteBlock tb; TsState st; bool allStock, flagsStock;
	rc = genome_ptr(baby, &al);
	if (rc == RD_NOPETZ || rc == RD_NOGENOME) return TA_UNREADY;
	if (rc != RD_OK) return TA_FAIL;
	read_block(al, blk, &allStock, &flagsStock);
	st = classify(blk, allStock, flagsStock, &tb);
	if (st == TS_ABSENT) return TA_NONE;
	if (st == TS_PRESENT && tb.kind == TS_KIND_REAL) { *out = tb; return TA_REAL; }
	return TA_OTHER;
}

static bool write_inner(void *baby, const TasteBlock *b)
{
	unsigned char *al = NULL, blk[TS_BLOCK_BYTES], enc[TS_BLOCK_BYTES]; TasteBlock tb, got; TsState st; bool allStock, flagsStock, fl2, al2;
	if (genome_ptr(baby, &al) != RD_OK) return false;
	read_block(al, blk, &allStock, &flagsStock);
	st = classify(blk, allStock, flagsStock, &tb);
	if (!(st == TS_ABSENT || (st == TS_PRESENT && tb.kind == TS_KIND_REAL))) return false;
	ts_encode(*b, enc);
	write_block(al, enc);
	read_block(al, blk, &al2, &fl2);
	return memcmp(blk, enc, TS_BLOCK_BYTES) == 0 && fl2 && ts_decode(blk, &got) == TS_PRESENT && ts_same(got, *b);
}

static void access_fault(unsigned code, const char *what)
{
	g_st.accessFaults++;
	if (g_env.log) g_env.log("taste store: exception 0x%08X %s a baby's taste block%s", code, what,
	                         g_st.accessFaults >= MAX_FAULTS ? "; the taste access is OFF for the rest of this session" : "");
	if (g_st.accessFaults >= MAX_FAULTS) g_access = false;
}

TaResult taste_read(void *baby, TasteBlock *out)
{
	unsigned code = 0; TaResult r = TA_FAIL;
	if (!g_access || !baby || !out) return TA_FAIL;
	g_st.accessReads++;
	__try { r = read_inner(baby, out); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { access_fault(code, "reading"); r = TA_FAIL; }
	return r;
}

bool taste_write(void *baby, const TasteBlock *b)
{
	unsigned code = 0; bool ok = false;
	if (!g_access || !baby || !b || b->kind != TS_KIND_REAL || b->count == 0 || b->count > TS_MAX_FLAVORS) return false;
	__try { ok = write_inner(baby, b); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { access_fault(code, "writing"); ok = false; }
	if (ok) g_st.accessWrites++; else g_st.accessWriteBad++;
	return ok;
}

bool taste_access(void) { return g_access; }

static unsigned span_gamete(unsigned first) { return first >= TS_SPARE ? 0u : 1u; }
static unsigned span_allele(unsigned first) { return first >= TS_SPARE ? first - TS_SPARE : first; }
static bool span_in_range(unsigned first, unsigned n)
{
	if (n < 1 || n > TS_SPAN_MAX_ALLELES) return false;
	if (span_gamete(first) == 1 && first < TS_ALLELES) return false;
	return span_allele(first) < g_env.chromCount[g_env.chromIndex] && span_allele(first) + n <= g_env.chromCount[g_env.chromIndex];
}

static void read_span(const unsigned char *al, unsigned first, unsigned n, unsigned char *out, bool *allStock, bool *flagsStock)
{
	unsigned i; bool st = true, fl = true;
	for (i = 0; i < n; i++) {
		const unsigned char *a = allele_at(al, first + i);
		memcpy(out + TS_BYTES_PER_ALLELE * i,     a + g_env.offCentre, 4);
		memcpy(out + TS_BYTES_PER_ALLELE * i + 4, a + g_env.offRange,  4);
		memcpy(out + TS_BYTES_PER_ALLELE * i + 8, a + g_env.offWeight, 4);
		if (a[g_env.offMulti] != TS_STOCK_MULTI || a[g_env.offWtype] != TS_STOCK_WTYPE || a[g_env.offCtype] != TS_STOCK_CTYPE) fl = false;
		if (*(const int *)(a + g_env.offCentre) != TS_STOCK_CENTRE || *(const int *)(a + g_env.offRange) != TS_STOCK_RANGE ||
		    *(const int *)(a + g_env.offWeight) != TS_STOCK_WEIGHT) st = false;
	}
	*flagsStock = fl; *allStock = st && fl;
}

static TaSpan span_read_inner(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock)
{
	unsigned char *al = NULL; int rc; bool allStock;
	rc = genome_ptr(baby, &al, span_gamete(first));
	if (rc == RD_NOPETZ || rc == RD_NOGENOME) return SPAN_UNREADY;
	if (rc != RD_OK) return SPAN_FAIL;
	read_span(al, span_allele(first), n, out, &allStock, flagsStock);
	return allStock ? SPAN_STOCK : SPAN_DATA;
}

static bool span_write_inner(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in)
{
	unsigned char *al = NULL, cur[TS_BYTES_PER_ALLELE * TS_SPAN_MAX_ALLELES], back[TS_BYTES_PER_ALLELE * TS_SPAN_MAX_ALLELES]; unsigned i; bool allStock, flagsStock, al2, fl2;
	if (genome_ptr(baby, &al, span_gamete(first)) != RD_OK) return false;
	first = span_allele(first);
	read_span(al, first, n, cur, &allStock, &flagsStock);
	if (!flagsStock) return false;
	if (expect ? memcmp(cur, expect, TS_BYTES_PER_ALLELE * n) != 0 : !allStock) return false;
	for (i = 0; i < n; i++) {
		unsigned char *a = al + (size_t)(first + i) * g_env.alleleSize;
		memcpy(a + g_env.offCentre, in + TS_BYTES_PER_ALLELE * i,     4);
		memcpy(a + g_env.offRange,  in + TS_BYTES_PER_ALLELE * i + 4, 4);
		memcpy(a + g_env.offWeight, in + TS_BYTES_PER_ALLELE * i + 8, 4);
	}
	read_span(al, first, n, back, &al2, &fl2);
	return fl2 && memcmp(back, in, TS_BYTES_PER_ALLELE * n) == 0;
}

TaSpan genome_span_read(void *baby, unsigned first, unsigned n, unsigned char *out, bool *flagsStock)
{
	unsigned code = 0; TaSpan r = SPAN_FAIL; bool fl = false;
	if (flagsStock) *flagsStock = false;
	if (!g_access || !baby || !out || !span_in_range(first, n)) return SPAN_FAIL;
	g_st.spanReads++;
	__try { r = span_read_inner(baby, first, n, out, &fl); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { access_fault(code, "reading a span of"); r = SPAN_FAIL; }
	if (flagsStock) *flagsStock = fl;
	return r;
}

bool genome_span_write(void *baby, unsigned first, unsigned n, const unsigned char *expect, const unsigned char *in)
{
	unsigned code = 0; bool ok = false;
	if (!g_access || !baby || !in || !span_in_range(first, n)) return false;
	__try { ok = span_write_inner(baby, first, n, expect, in); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { access_fault(code, "writing a span of"); ok = false; }
	if (ok) g_st.spanWrites++; else g_st.spanWriteBad++;
	return ok;
}

bool tastestore_live(void) { return g_live; }

void tastestore_remove(void)
{
	g_live = false; g_access = false; g_nseen = 0; g_nrec = 0;
	memset(&g_st, 0, sizeof(g_st));
}
void tastestore_stats(TasteStoreStats *out) { *out = g_st; }

void tastestore_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap - 1, "taste store test: %u babies seen, %u looked at; blocks: %u absent (%u of them LOST after a stamp), %u test (%u PASS, %u FAIL), %u real, %u damaged, %u foreign; "
	          "stamped %u this session (%u before; write-back %u ok, %u wrong); left alone: %u not ready, %u odd shape; "
	          "%u changed under us; %u faults",
	          g_st.babies, g_st.looked, g_st.absent, g_st.lost, g_st.present, g_st.passed, g_st.failed, g_st.realLeft, g_st.damaged, g_st.foreign,
	          g_st.stamped, g_st.stampedBefore, g_st.writeBackOk, g_st.writeBackBad, g_st.noGenome, g_st.badShape,
	          g_st.changed, g_st.faults);
	out[cap - 1] = 0;
}
