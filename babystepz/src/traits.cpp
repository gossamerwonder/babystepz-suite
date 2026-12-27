#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "traits.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

#define MAX_SEEN     64
#define MAX_BORN     16
#define MAX_FAULTS   3
#define RETRY_SECS   5
#define RESYNC_SECS  30
#define FULL_SECS    10
#define LNZ_WAIT     60
#define BORN_KEEP    300

const char *const PT_NAMES[PT_N] = {
	"liveliness", "playfulness", "independence", "naughtiness", "nurturing",
	"finickiness", "intelligence", "messiness", "quirkiness", "metabolism"
};

static const unsigned char MAGIC[4] = { 0x4D, 0x7A, 0x50, 0x74 };

static unsigned fnv32(const unsigned char *p, unsigned n)
{
	unsigned h = 2166136261u, i;
	for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
	return h;
}

void pt_encode(const TraitBlock &b, unsigned char out[PT_BLOCK_BYTES])
{
	unsigned i, h;
	memset(out, 0, PT_BLOCK_BYTES);
	memcpy(out, MAGIC, 4);
	out[4] = PT_FORMAT;
	out[6] = (unsigned char)(b.emit & 0xFF); out[7] = (unsigned char)(b.emit >> 8);
	for (i = 0; i < PT_N; i++) { out[8 + i] = b.base[i]; out[18 + i] = b.cur[i]; }
	h = fnv32(out, PT_HASH_AT);
	out[PT_HASH_AT] = (unsigned char)h; out[PT_HASH_AT + 1] = (unsigned char)(h >> 8);
	out[PT_HASH_AT + 2] = (unsigned char)(h >> 16); out[PT_HASH_AT + 3] = (unsigned char)(h >> 24);
}

PtState pt_decode(const unsigned char in[PT_BLOCK_BYTES], TraitBlock *out)
{
	unsigned i, h, want; TraitBlock t;
	if (memcmp(in, MAGIC, 4) != 0) return PT_ABSENT;
	if (in[4] != PT_FORMAT || in[5] != 0) return PT_DAMAGED;
	for (i = 28; i < PT_HASH_AT; i++) if (in[i]) return PT_DAMAGED;
	h = fnv32(in, PT_HASH_AT);
	want = (unsigned)in[PT_HASH_AT] | (unsigned)in[PT_HASH_AT + 1] << 8 | (unsigned)in[PT_HASH_AT + 2] << 16 | (unsigned)in[PT_HASH_AT + 3] << 24;
	if (h != want) return PT_DAMAGED;
	memset(&t, 0, sizeof(t));
	t.emit = (unsigned short)(in[6] | in[7] << 8);
	if (t.emit >> PT_N) return PT_DAMAGED;
	for (i = 0; i < PT_N; i++) {
		t.base[i] = in[8 + i]; t.cur[i] = in[18 + i];
		if (t.base[i] > 100 || t.cur[i] > 100) return PT_DAMAGED;
	}
	*out = t;
	return PT_PRESENT;
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static bool ieq(const char *a, const char *b, size_t n)
{
	size_t i;
	for (i = 0; i < n; i++) if (lower(a[i]) != lower(b[i])) return false;
	return true;
}

static bool parse_line(const char *s, size_t len, LnzTraits *out)
{
	size_t i = 0, nl; int t, sign = 1, val = 0, digits = 0;
	while (i < len && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z'))) i++;
	nl = i;
	if (!nl) return false;
	for (t = 0; t < PT_N; t++) if (strlen(PT_NAMES[t]) == nl && ieq(s, PT_NAMES[t], nl)) break;
	if (t == PT_N) return false;
	while (i < len && (s[i] == ' ' || s[i] == '\t')) i++;
	if (i < len && (s[i] == '=' || s[i] == ':')) { i++; while (i < len && (s[i] == ' ' || s[i] == '\t')) i++; }
	if (i < len && (s[i] == '-' || s[i] == '+')) { if (s[i] == '-') sign = -1; i++; }
	while (i < len && s[i] >= '0' && s[i] <= '9') { if (val < 100000) val = val * 10 + (s[i] - '0'); digits++; i++; }
	if (!digits) return false;
	if (i < len && s[i] != ' ' && s[i] != '\t') return false;
	val *= sign;
	out->v[t] = val < 0 ? 0 : val > 100 ? 100 : val;
	return true;
}

void pt_parse_lnz(const char *text, LnzTraits *out)
{
	const char *p = text; bool in = false; int i;
	for (i = 0; i < PT_N; i++) out->v[i] = -1;
	out->section = false; out->bad = 0;
	if (!text) return;
	while (*p) {
		const char *e = p, *s, *c, *t; size_t len;
		while (*e && *e != '\n' && *e != '\r') e++;
		s = p; while (s < e && (*s == ' ' || *s == '\t')) s++;
		c = s; while (c < e && *c != ';' && !(*c == '/' && c + 1 < e && c[1] == '/')) c++;
		t = c; while (t > s && (t[-1] == ' ' || t[-1] == '\t')) t--;
		len = (size_t)(t - s);
		if (len) {
			if (*s == '[') {
				in = len == strlen(PT_SECTION_NAME) && ieq(s, PT_SECTION_NAME, len);
				if (in) out->section = true;
			} else if (in && !parse_line(s, len, out)) out->bad++;
		}
		p = e;
		while (*p == '\r' || *p == '\n') p++;
	}
}

unsigned pt_format_section(const int v[PT_N], char *out, unsigned cap)
{
	unsigned o = 0, t; int n;
	bool any = false;
	for (t = 0; t < PT_N; t++) if (v[t] >= 0) any = true;
	if (!any || !cap) return 0;
	n = _snprintf(out, cap, "\r\n%s\r\n", PT_SECTION_NAME);
	if (n < 0 || (unsigned)n >= cap) { out[0] = 0; return 0; }
	o = (unsigned)n;
	for (t = 0; t < PT_N; t++) {
		if (v[t] < 0) continue;
		n = _snprintf(out + o, cap - o, "%s %d\r\n", PT_NAMES[t], v[t] > 100 ? 100 : v[t]);
		if (n < 0 || o + (unsigned)n >= cap) { out[0] = 0; return 0; }
		o += (unsigned)n;
	}
	out[o] = 0;
	return o;
}

void pt_roll(unsigned (*random)(void), const int lo[PT_N], const int hi[PT_N], int floorL, int out[PT_N])
{
	int t, a, b;
	for (t = 0; t < PT_N; t++) {
		if (lo[t] < 0) { out[t] = -1; continue; }
		a = lo[t] > 100 ? 100 : lo[t]; b = hi[t] > 100 ? 100 : hi[t];
		if (t == PT_LIVELINESS && a < floorL) a = floorL;
		if (b < a) b = a;
		out[t] = a + (int)(random() % (unsigned)(b - a + 1));
	}
}

int pt_clamp(int trait, int base, int cur, int drift, int floorL)
{
	int lo = base - drift, hi = base + drift;
	if (lo < 0) lo = 0;
	if (hi > 100) hi = 100;
	if (trait == PT_LIVELINESS && lo < floorL) lo = floorL;
	if (hi < lo) hi = lo;
	return cur < lo ? lo : cur > hi ? hi : cur;
}

struct Seen {
	void          *baby;
	unsigned char  guid[16];
	unsigned       next;
	unsigned       first;
	bool           settled, off, isNew;
	TraitBlock     blk;
	unsigned char  blkBytes[PT_BLOCK_BYTES];
	int            acc[PT_N];
	void          *linez[2];
	char           section[PT_SECTION_MAX];
	unsigned       sectionLen;
	int            lastFull, fullAcc;
	unsigned       nextFull;
};

static TraitsEnv   g_env;
static TraitsStats g_st;
static bool        g_live = false;
static Seen        g_seen[MAX_SEEN];
static unsigned    g_nseen = 0;
static struct { void *baby; unsigned at; } g_born[MAX_BORN];
static unsigned    g_nborn = 0;

static void logf_(const char *fmt, ...)
{
	char buf[500]; va_list ap;
	if (!g_env.log) return;
	va_start(ap, fmt); _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap); buf[sizeof(buf) - 1] = 0;
	g_env.log("%s", buf);
}

static const char HEXD[] = "0123456789abcdef";
static void hex8(const unsigned char *g, char *out)
{
	unsigned i;
	for (i = 0; i < 4; i++) { out[2 * i] = HEXD[g[i] >> 4]; out[2 * i + 1] = HEXD[g[i] & 15]; }
	out[8] = 0;
}

static int effective(int trait, int v) { return trait == PT_LIVELINESS && v < g_env.livelyFloor ? g_env.livelyFloor : v; }

static Seen *find_seen(void *baby)
{
	unsigned i;
	for (i = 0; i < g_nseen; i++) if (g_seen[i].baby == baby) return &g_seen[i];
	return NULL;
}

static bool take_born(void *baby, unsigned t)
{
	unsigned i; bool hit = false;
	for (i = 0; i < g_nborn; ) {
		if (t - g_born[i].at > BORN_KEEP) { g_born[i] = g_born[--g_nborn]; continue; }
		if (g_born[i].baby == baby) { hit = true; g_born[i] = g_born[--g_nborn]; continue; }
		i++;
	}
	return hit;
}

static void make_section(Seen *sn)
{
	int v[PT_N]; unsigned t; void *ow[2] = { NULL, NULL };
	for (t = 0; t < PT_N; t++) v[t] = (sn->blk.emit >> t) & 1 ? sn->blk.base[t] : -1;
	sn->sectionLen = pt_format_section(v, sn->section, sizeof(sn->section));
	sn->linez[0] = sn->linez[1] = NULL;
	if (sn->sectionLen && g_env.lnzOwners && g_env.lnzOwners(sn->baby, ow)) { sn->linez[0] = ow[0]; sn->linez[1] = ow[1]; }
	if (sn->sectionLen && !sn->linez[0] && !sn->linez[1]) sn->sectionLen = 0;
}

static bool store(Seen *sn, const TraitBlock &nb, const unsigned char *expect)
{
	unsigned char enc[PT_BLOCK_BYTES];
	pt_encode(nb, enc);
	if (g_env.spanWrite(sn->baby, PT_FIRST_ALLELE, PT_ALLELES, expect, enc)) {
		g_st.blockWrites++;
		sn->blk = nb; memcpy(sn->blkBytes, enc, PT_BLOCK_BYTES);
		return true;
	}
	g_st.blockBad++;
	return false;
}

static void put_pheno(Seen *sn, const int ph[PT_N])
{
	int t;
	for (t = 0; t < PT_N; t++) {
		if (ph && ph[t] == sn->blk.cur[t]) continue;
		if (g_env.phenoWrite(sn->baby, t, sn->blk.cur[t])) g_st.phenoWrites++;
	}
}

static void settle(Seen *sn, unsigned t)
{
	void *baby = sn->baby;
	int ph[PT_N], base[PT_N], cur[PT_N], rolled[PT_N], i, lr; unsigned short emit = 0;
	unsigned char raw[PT_BLOCK_BYTES]; bool flagsStock = false, haveBlock = false;
	TaSpan sp; TraitBlock b, nb; LnzTraits lz; const char *text = NULL; char gh[9]; bool changed = false, anyFromLnz = false, didRoll = false;

	sn->next = t + RETRY_SECS;
	if (!g_env.phenoRead(baby, ph)) { g_st.unready++; return; }
	sp = g_env.spanRead(baby, PT_FIRST_ALLELE, PT_ALLELES, raw, &flagsStock);
	if (sp == SPAN_UNREADY) { g_st.unready++; return; }
	hex8(sn->guid, gh);
	if (sp == SPAN_FAIL) { sn->off = true; g_st.leftAlone++; logf_("traits: baby %s left alone: her genome is not the shape the pins describe, or the access is off", gh); return; }
	if (sp == SPAN_DATA) {
		if (!flagsStock || pt_decode(raw, &b) != PT_PRESENT) {
			sn->off = true; g_st.leftAlone++;
			logf_("traits: baby %s left alone: alleles %d..%d of her looks chromosome hold something that is not a Memoryz personality block (somebody else's data, or damaged); never overwritten", gh, PT_FIRST_ALLELE, PT_FIRST_ALLELE + PT_ALLELES - 1);
			return;
		}
		haveBlock = true;
	}
	lr = g_env.lnzText(baby, &text);
	if (lr < 0) {
		if (t - sn->first < LNZ_WAIT) { g_st.unready++; return; }
		lr = 0; text = NULL;
	}
	pt_parse_lnz(lr == 1 ? text : NULL, &lz);

	if (haveBlock) { for (i = 0; i < PT_N; i++) { base[i] = b.base[i]; cur[i] = b.cur[i]; } emit = b.emit; }
	else           { for (i = 0; i < PT_N; i++) base[i] = cur[i] = ph[i] < 0 ? 0 : ph[i] > 100 ? 100 : ph[i]; }

	if (lz.section) {
		unsigned short pm = 0;
		for (i = 0; i < PT_N; i++) {
			int w;
			if (lz.v[i] < 0) continue;
			pm |= (unsigned short)(1u << i); anyFromLnz = true;
			w = effective(i, lz.v[i]);
			if (w != lz.v[i] && !haveBlock) g_st.floored++;
			if (!haveBlock || base[i] != w) {
				if (haveBlock) { g_st.reseeded++; logf_("traits: baby %s: her LNZ now says %s %d (the block held %d): the baseline and her current value are set to it", gh, PT_NAMES[i], w, base[i]); }
				base[i] = cur[i] = w;
			}
		}
		emit = pm;
	} else if (!haveBlock && sn->isNew && g_env.newRandom) {
		pt_roll(g_env.random, g_env.rangeLo, g_env.rangeHi, g_env.livelyFloor, rolled);
		for (i = 0; i < PT_N; i++) if (rolled[i] >= 0) { base[i] = cur[i] = rolled[i]; emit |= (unsigned short)(1u << i); didRoll = true; }
	}

	if (base[PT_LIVELINESS] < g_env.livelyFloor) { base[PT_LIVELINESS] = g_env.livelyFloor; g_st.floored++; }
	for (i = 0; i < PT_N; i++) {
		int c = pt_clamp(i, base[i], cur[i], g_env.driftMax, g_env.livelyFloor);
		if (c != cur[i]) { cur[i] = c; changed = true; }
	}

	memset(&nb, 0, sizeof(nb)); nb.emit = emit;
	for (i = 0; i < PT_N; i++) { nb.base[i] = (unsigned char)base[i]; nb.cur[i] = (unsigned char)cur[i]; }
	if (!haveBlock || changed || nb.emit != b.emit || memcmp(nb.base, b.base, PT_N) != 0 || memcmp(nb.cur, b.cur, PT_N) != 0) {
		if (!store(sn, nb, haveBlock ? raw : NULL)) {
			sn->off = true;
			logf_("traits: baby %s left alone: the personality block could not be written and read back", gh);
			return;
		}
	} else { sn->blk = nb; memcpy(sn->blkBytes, raw, PT_BLOCK_BYTES); }

	put_pheno(sn, ph);
	make_section(sn);
	sn->settled = true; sn->next = t + RESYNC_SECS; sn->lastFull = -1; sn->nextFull = t + FULL_SECS;
	if (haveBlock) g_st.settledLoaded++; else g_st.settledNew++;
	if (didRoll) g_st.rolled++;
	if (anyFromLnz) g_st.fromLnz++;
	logf_("traits: baby %s %s: base L%d P%d I%d N%d Nu%d F%d In%d Me%d Q%d Mt%d | now L%d P%d I%d N%d Nu%d F%d In%d Me%d Q%d Mt%d | section %s%s",
	      gh, haveBlock ? "loaded (block found)" : sn->isNew ? (didRoll ? "NEW, section rolled" : "NEW") : "first seen (no block yet)",
	      nb.base[0], nb.base[1], nb.base[2], nb.base[3], nb.base[4], nb.base[5], nb.base[6], nb.base[7], nb.base[8], nb.base[9],
	      nb.cur[0], nb.cur[1], nb.cur[2], nb.cur[3], nb.cur[4], nb.cur[5], nb.cur[6], nb.cur[7], nb.cur[8], nb.cur[9],
	      lz.section ? "read from her LNZ" : sn->sectionLen ? "will be written to her LNZ" : "none",
	      lz.bad ? " (some lines of it were not 'name number' and were ignored)" : "");
	if (g_env.note) g_env.note("traits_settle,%s,new=%d,block=%d,rolled=%d,lnz=%d,base=%d/%d/%d/%d/%d/%d/%d/%d/%d/%d,cur=%d/%d/%d/%d/%d/%d/%d/%d/%d/%d",
	                           gh, sn->isNew ? 1 : 0, haveBlock ? 1 : 0, didRoll ? 1 : 0, lz.section ? 1 : 0,
	                           nb.base[0], nb.base[1], nb.base[2], nb.base[3], nb.base[4], nb.base[5], nb.base[6], nb.base[7], nb.base[8], nb.base[9],
	                           nb.cur[0], nb.cur[1], nb.cur[2], nb.cur[3], nb.cur[4], nb.cur[5], nb.cur[6], nb.cur[7], nb.cur[8], nb.cur[9]);

	if (sn->isNew && lr == 1 && !lz.section && sn->sectionLen && g_env.lnzDrop) {
		int n = g_env.lnzDrop(baby);
		if (n > 0) {
			g_st.cacheDrops++;
			logf_("traits: baby %s: the game had already saved her (her LNZ text was cached without a section): %d cached text%s dropped, so her next save writes the text again with her section", gh, n, n == 1 ? "" : "s");
			if (g_env.note) g_env.note("traits_cache_drop,%s,dropped=%d", gh, n);
		} else if (n < 0) {
			g_st.cacheDropFails++;
			logf_("traits: baby %s: her cached LNZ text could not be dropped, so her saved text will have no [Personality Traits] section (her genome still holds her values)", gh);
			if (g_env.note) g_env.note("traits_cache_drop,%s,dropped=-1", gh);
		}
	}
}

static void resync(Seen *sn, unsigned t)
{
	int ph[PT_N], i; bool diff = false;
	sn->next = t + RESYNC_SECS;
	if (!g_env.phenoRead(sn->baby, ph)) return;
	for (i = 0; i < PT_N; i++) if (ph[i] != sn->blk.cur[i]) diff = true;
	if (diff) { g_st.phenoResynced++; put_pheno(sn, ph); }
	if (sn->blk.emit) make_section(sn);
}

static void metabolism(Seen *sn, unsigned t)
{
	int v, f100, whole, after;
	sn->nextFull = t + FULL_SECS;
	if (!g_env.fullnessRead(sn->baby, &v)) return;
	g_st.fullSamples++;
	if (sn->lastFull >= 0 && v < sn->lastFull) {
		f100 = (sn->blk.cur[PT_METABOLISM] - 50) * g_env.metabPct / 50;
		sn->fullAcc += (sn->lastFull - v) * f100 * 10;
		whole = sn->fullAcc / 1000;
		if (whole) {
			sn->fullAcc -= whole * 1000;
			if (g_env.fullnessAdd(sn->baby, -whole)) {
				g_st.fullMoved++; g_st.fullDelta -= whole;
				after = v - whole; if (after < 0) after = 0; if (after > 100) after = 100;
				v = after;
			}
		}
	}
	sn->lastFull = v;
}

static void tick_inner(void *baby)
{
	unsigned t = g_env.now(); Seen *sn = find_seen(baby); bool fresh = false;
	if (!sn) {
		if (g_nseen >= MAX_SEEN) return;
		sn = &g_seen[g_nseen++];
		memset(sn, 0, sizeof(*sn));
		sn->baby = baby; sn->first = t; sn->lastFull = -1;
		memcpy(sn->guid, (char *)baby + g_env.offGuid, 16);
		sn->isNew = take_born(baby, t);
		g_st.seen++; fresh = true;
	} else if (memcmp(sn->guid, (char *)baby + g_env.offGuid, 16) != 0) {
		void *keep = sn->baby;
		memset(sn, 0, sizeof(*sn));
		sn->baby = keep; sn->first = t; sn->lastFull = -1;
		memcpy(sn->guid, (char *)baby + g_env.offGuid, 16);
		sn->isNew = take_born(baby, t);
		g_st.seen++; fresh = true;
	}
	if (sn->off) return;
	if (!sn->settled) { if (fresh || t >= sn->next) settle(sn, t); return; }
	if (t >= sn->next) resync(sn, t);
	if (g_env.metab && t >= sn->nextFull) metabolism(sn, t);
}

static bool nudge_inner(Seen *sn, int trait, int hundredths)
{
	int scaled, whole, nv, cur; TraitBlock nb;
	if (!sn || !sn->settled || sn->off || trait < 0 || trait >= PT_N) return false;
	g_st.nurtureCalls++;
	scaled = hundredths * g_env.nurturePct / 100;
	sn->acc[trait] += scaled;
	whole = sn->acc[trait] / 100;
	if (!whole) return true;
	sn->acc[trait] -= whole * 100;
	cur = sn->blk.cur[trait];
	nv = pt_clamp(trait, sn->blk.base[trait], cur + whole, g_env.driftMax, g_env.livelyFloor);
	if (nv == cur) { sn->acc[trait] = 0; g_st.nurtureAtBand++; return true; }
	nb = sn->blk; nb.cur[trait] = (unsigned char)nv;
	if (!store(sn, nb, sn->blkBytes)) {
		char gh[9]; hex8(sn->guid, gh); sn->off = true;
		logf_("traits: baby %s: her block changed under us or could not be written; her personality is left alone from now on this session", gh);
		return false;
	}
	if (g_env.phenoWrite(sn->baby, trait, nv)) g_st.phenoWrites++;
	g_st.nurtureMoved++;
	if (g_env.note) { char gh[9]; hex8(sn->guid, gh); g_env.note("traits_nurture,%s,trait=%s,from=%d,to=%d,base=%d", gh, PT_NAMES[trait], cur, nv, sn->blk.base[trait]); }
	return true;
}

bool traits_nudge(void *baby, int trait, int hundredths)
{
	unsigned code = 0; bool ok = false;
	if (!g_live || !baby) return false;
	__try { ok = nudge_inner(find_seen(baby), trait, hundredths); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { ok = false; g_st.faults++; if (g_env.log) g_env.log("traits: exception 0x%08X nudging a trait", code); if (g_st.faults >= MAX_FAULTS) g_live = false; }
	return ok;
}

#define STEP 20

static void reinforced_inner(void *baby, void *s1, void *s2, unsigned positive, unsigned small_)
{
	Seen *sn = find_seen(baby); void *s = s1 ? s1 : s2; int kind, st = small_ ? STEP / 2 : STEP;
	if (!g_env.nurture || !sn || !sn->settled || sn->off || !s) return;
	kind = g_env.kindOf ? g_env.kindOf(s) : PT_KIND_NONE;
	switch (kind) {
	case PT_KIND_FOOD:  nudge_inner(sn, PT_FINICKINESS, positive ? -st : st); break;
	case PT_KIND_BABY:  if (positive) { nudge_inner(sn, PT_PLAYFULNESS, st / 2); nudge_inner(sn, PT_NURTURING, st); }
	                    else nudge_inner(sn, PT_INDEPENDENCE, st); break;
	case PT_KIND_THING: nudge_inner(sn, PT_PLAYFULNESS, positive ? st : -st); break;
	default: break;
	}
	if (positive) nudge_inner(sn, PT_INTELLIGENCE, st / 2);
}

void traits_reinforced(void *baby, void *s1, void *s2, unsigned positive, unsigned small_)
{
	unsigned code = 0;
	if (!g_live || !baby) return;
	__try { reinforced_inner(baby, s1, s2, positive, small_); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; if (g_env.log) g_env.log("traits: exception 0x%08X in a lesson%s", code, g_st.faults >= MAX_FAULTS ? "; the personality is OFF for the rest of this session" : ""); if (g_st.faults >= MAX_FAULTS) g_live = false; }
}

unsigned traits_learn_passes(void *baby)
{
	unsigned code = 0, r = 1;
	if (!g_live || !g_env.intel || !baby) return 1;
	__try {
		Seen *sn = find_seen(baby);
		if (sn && sn->settled && !sn->off) {
			int pct = (sn->blk.cur[PT_INTELLIGENCE] - 50) * g_env.intelPct / 50;
			unsigned roll = g_env.random() % 100u;
			g_st.passesAsked++;
			if (pct > 0 && roll < (unsigned)pct) { r = 2; g_st.passesExtra++; }
			else if (pct < 0 && roll < (unsigned)-pct) { r = 0; g_st.passesSkipped++; }
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { r = 1; g_st.faults++; if (g_st.faults >= MAX_FAULTS) g_live = false; }
	return r;
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool traits_install(const TraitsEnv &env, char *why, unsigned cap)
{
	int t;
	if (g_live) return refuse(why, cap, "already installed");
	if (!env.now || !env.random || !env.phenoRead || !env.phenoWrite || !env.lnzText || !env.spanRead || !env.spanWrite)
		return refuse(why, cap, "the phenotype, the LNZ text, the genome span, the clock or the dice are missing");
	if (env.metab && (!env.fullnessRead || !env.fullnessAdd)) return refuse(why, cap, "traits_metabolism is on and the fullness access is missing");
	if (env.driftMax < 0 || env.driftMax > 100) return refuse(why, cap, "traits_drift_max is not 0..100");
	if (env.livelyFloor < 0 || env.livelyFloor > 100) return refuse(why, cap, "traits_liveliness_floor is not 0..100");
	for (t = 0; t < PT_N; t++) if (env.rangeLo[t] >= 0 && (env.rangeLo[t] > 100 || env.rangeHi[t] < env.rangeLo[t] || env.rangeHi[t] > 100)) return refuse(why, cap, "a traits_range_ is not lo-hi inside 0..100");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st));
	g_nseen = 0; g_nborn = 0;
	g_live = true;
	return true;
}

bool traits_live(void) { return g_live; }

void traits_born(void *baby)
{
	if (!g_live || !baby) return;
	g_st.marked++;
	if (g_nborn >= MAX_BORN) g_born[0] = g_born[--g_nborn];
	g_born[g_nborn].baby = baby; g_born[g_nborn].at = g_env.now(); g_nborn++;
}

void traits_tick(void *baby)
{
	unsigned code = 0;
	if (!g_live || !baby) return;
	__try { tick_inner(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_st.faults++;
		if (g_env.log) g_env.log("traits: exception 0x%08X reading a baby%s", code, g_st.faults >= MAX_FAULTS ? "; the personality is OFF for the rest of this session" : "");
		if (g_st.faults >= MAX_FAULTS) g_live = false;
	}
}

const char *traits_section_for(void *linez, unsigned *len)
{
	unsigned i;
	g_st.hookCalls++;
	if (!g_live || !linez) return NULL;
	for (i = 0; i < g_nseen; i++) {
		Seen *sn = &g_seen[i];
		if (sn->settled && !sn->off && sn->sectionLen && (sn->linez[0] == linez || sn->linez[1] == linez)) {
			g_st.hookAppended++;
			if (len) *len = sn->sectionLen;
			return sn->section;
		}
	}
	g_st.hookMisses++;
	if (g_st.hookMisses <= 6 && g_env.log) {
		unsigned known = 0; void *l0 = NULL, *l1 = NULL;
		for (i = 0; i < g_nseen; i++)
			if (g_seen[i].settled && !g_seen[i].off && g_seen[i].sectionLen) { if (!known) { l0 = g_seen[i].linez[0]; l1 = g_seen[i].linez[1]; } known++; }
		g_env.log("traits: LNZ hook: a Linez (%p) was asked for a section and belongs to no baby with one to write (%u known%s%p / %p)",
		          linez, known, known ? "; the first one's Linez are " : "; none is settled with a section yet, ", l0, l1);
	}
	return NULL;
}

bool traits_values(void *baby, int base[PT_N], int cur[PT_N])
{
	Seen *sn = find_seen(baby); int i;
	if (!sn || !sn->settled || sn->off) return false;
	for (i = 0; i < PT_N; i++) { if (base) base[i] = sn->blk.base[i]; if (cur) cur[i] = sn->blk.cur[i]; }
	return true;
}

void traits_stats(TraitsStats *out) { *out = g_st; }

void traits_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap - 1,
	          "traits: %u babies seen (%u marked new); settled %u new + %u loaded; rolled %u, LNZ baselines %u (reseeded %u), liveliness floored %u; "
	          "phenotype writes %u (%u resynced); block writes %u (%u bad); left alone %u, not ready %u; "
	          "nurture %u lessons, %u moved a point, %u at the band; learning passes %u asked, %u extra, %u skipped; "
	          "fullness %u looks, %u moved (net %lld); LNZ hook %u calls, %u sections written, %u misses; cache drops %u (%u failed); %u faults",
	          g_st.seen, g_st.marked, g_st.settledNew, g_st.settledLoaded, g_st.rolled, g_st.fromLnz, g_st.reseeded, g_st.floored,
	          g_st.phenoWrites, g_st.phenoResynced, g_st.blockWrites, g_st.blockBad, g_st.leftAlone, g_st.unready,
	          g_st.nurtureCalls, g_st.nurtureMoved, g_st.nurtureAtBand, g_st.passesAsked, g_st.passesExtra, g_st.passesSkipped,
	          g_st.fullSamples, g_st.fullMoved, g_st.fullDelta, g_st.hookCalls, g_st.hookAppended, g_st.hookMisses, g_st.cacheDrops, g_st.cacheDropFails, g_st.faults);
	out[cap - 1] = 0;
}

void traits_remove(void)
{
	g_live = false; g_nseen = 0; g_nborn = 0;
	memset(&g_st, 0, sizeof(g_st));
}
