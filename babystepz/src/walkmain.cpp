#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "walkmain.h"

#define WM_TOK_START   0x40000000u
#define WM_TOK_END     0x40000066u
#define WM_FIRST_DL    100000
#define WM_MAX_BLOCK   (64u << 20)

typedef void *(__fastcall *FnFrames)(void *self, void *edx, const char *path, const void *libs);

struct WmVec { unsigned char *p; int size, cap; };

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a;
	if (!why || !cap) return;
	va_start(a, fmt); _vsnprintf(why, cap - 1, fmt, a); va_end(a);
	why[cap - 1] = 0;
}
static unsigned rdw(const unsigned char *b, unsigned off) { unsigned v; memcpy(&v, b + off, 4); return v; }
static void rd_vec(const void *baby, unsigned off, WmVec *v)
{
	const unsigned char *b = (const unsigned char *)baby + off;
	v->p = *(unsigned char *const *)b; v->size = *(const int *)(b + 4); v->cap = *(const int *)(b + 8);
}
static void wr_vec(void *baby, unsigned off, unsigned char *p, int size, int cap)
{
	unsigned char *b = (unsigned char *)baby + off;
	*(unsigned char **)b = p; *(int *)(b + 4) = size; *(int *)(b + 8) = cap;
}

bool walkmain_parse(const unsigned char *scp, unsigned size, const unsigned char *magic, unsigned magicLen, WalkMainPack *out, char *why, unsigned cap)
{
	unsigned n, recs, dszAt, dsz, k, j;
	if (why && cap) why[0] = 0;
	if (!scp || !magic || !magicLen || !out) { say(why, cap, "walkmain_parse: no pack bytes, no SCP magic or nowhere to put it"); return false; }
	memset(out, 0, sizeof(*out));
	if (size < 2 * magicLen + 24) { say(why, cap, "the .scp is %u bytes, too short for its magic, header and count", size); return false; }
	if (memcmp(scp, magic, magicLen)) { say(why, cap, "the .scp does not start with the SCP magic"); return false; }
	if (memcmp(scp + size - magicLen, magic, magicLen)) { say(why, cap, "the .scp does not end with the SCP magic"); return false; }
	n = rdw(scp, magicLen + 16);
	if (n < 1 || n > WALKMAIN_MAX_SCRIPTS) { say(why, cap, "the .scp holds %u scripts; expected 1 to %u", n, WALKMAIN_MAX_SCRIPTS); return false; }
	recs = magicLen + 20; dszAt = recs + 32 * n;
	if (dszAt + 4 + magicLen > size) { say(why, cap, "the .scp is too short to hold its %u records", n); return false; }
	dsz = rdw(scp, dszAt);
	if (dsz < 3 || dsz > WALKMAIN_MAX_WORDS) { say(why, cap, "the .scp's script data is %u words; expected 3 to %u", dsz, WALKMAIN_MAX_WORDS); return false; }
	if (dszAt + 4 + 4 * dsz + magicLen != size) { say(why, cap, "the .scp is %u bytes but its %u records and %u words of data make %u", size, n, dsz, dszAt + 4 + 4 * dsz + magicLen); return false; }
	out->n = n; out->nWords = dsz;
	for (k = 0; k < n; k++) for (j = 0; j < 8; j++) out->rec[k][j] = rdw(scp, recs + 32 * k + 4 * j);
	for (j = 0; j < dsz; j++) out->words[j] = rdw(scp, dszAt + 4 + 4 * j);
	for (k = 0; k < n; k++) {
		unsigned v = out->rec[k][SCRIPT_REC_VARIANTS / 4], o = out->rec[k][SCRIPT_REC_OFFSET / 4];
		if (v < 1 || v > 64) { say(why, cap, "script %u of the pack has %u variants; expected 1 to 64 (the engine plays variant rand %% that)", k, v); return false; }
		for (j = 0; j < v; j++) {
			unsigned len;
			if (o >= dsz) { say(why, cap, "variant %u of script %u starts at word %u, past the pack's %u words", j, k, o, dsz); return false; }
			len = out->words[o];
			if (len < 3 || len > dsz - o) { say(why, cap, "variant %u of script %u claims %u words with %u left", j, k, len, dsz - o); return false; }
			if (out->words[o + 1] != WM_TOK_START || out->words[o + len - 1] != WM_TOK_END) { say(why, cap, "variant %u of script %u is not [len][START]...[END]", j, k); return false; }
			o += len;
		}
	}
	return true;
}

void walkmain_record(const WalkMainPack &pack, unsigned k, int base, unsigned dataWords, unsigned out[8])
{
	unsigned short mainData = 0;
	memcpy(out, pack.rec[k], SCRIPT_REC_BYTES);
	out[0] = (unsigned)(base + (int)k);
	memcpy((unsigned char *)out + SCRIPT_REC_DATASEL, &mainData, 2);
	out[SCRIPT_REC_OFFSET / 4] = dataWords + pack.rec[k][SCRIPT_REC_OFFSET / 4];
}

static bool records_ours(const unsigned char *mainp, const WalkMainPack &pack, int base, unsigned dataWords)
{
	unsigned k, r[8];
	for (k = 0; k < pack.n; k++) {
		walkmain_record(pack, k, base, dataWords, r);
		if (memcmp(mainp + SCRIPT_REC_BYTES * (unsigned)(base + (int)k), r, SCRIPT_REC_BYTES)) return false;
	}
	return true;
}

WalkMainState walkmain_check(const WalkMainEnv &env, const void *baby, const WalkMainPack &pack, const WalkMainHeld &held)
{
	const unsigned char *b = (const unsigned char *)baby; void *fdb; WmVec m; int count;
	if (!held.data || !held.frames) return WM_GONE;
	fdb = *(void *const *)(b + env.offFrameDb);
	if (!fdb || fdb != held.frameDb || *(void *const *)((const unsigned char *)fdb + env.offBreed) != held.frames) return WM_GONE;
	count = *(const int *)(b + env.offCount);
	if (count < held.base + (int)pack.n) return WM_GONE;
	if (*(void *const *)(b + env.offData) != held.data) return WM_GONE;
	rd_vec(baby, env.offMain, &m);
	if (!m.p || m.size < held.base + (int)pack.n) return WM_DISTURBED;
	return records_ours(m.p, pack, held.base, held.dataWords) ? WM_WHOLE : WM_DISTURBED;
}

struct WmStaged {
	int count, newCount, needMain, needBackup; WmVec m, k; unsigned *data, *last, W;
	unsigned char *nm, *nb; unsigned *nd, *nl;
};

static void drop_staged(const WalkMainEnv &env, WmStaged *s)
{
	__try { if (s->nd) env.release(s->nd); if (s->nl) env.release(s->nl); if (s->nm) env.release(s->nm); if (s->nb) env.release(s->nb); } __except (EXCEPTION_EXECUTE_HANDLER) {}
	s->nd = s->nl = NULL; s->nm = s->nb = NULL;
}

static WalkMainPut stage_scripts(const WalkMainEnv &env, const unsigned char *b, const WalkMainPack &pack, WmStaged *s, char *why, unsigned cap)
{
	int i; unsigned j, kk; size_t sz = (size_t)-1; bool threw = false; unsigned long code = 0;

	memset(s, 0, sizeof(*s));
	s->count = *(const int *)(b + env.offCount);
	rd_vec(b, env.offMain, &s->m); rd_vec(b, env.offBackup, &s->k);
	s->data = *(unsigned *const *)(b + env.offData); s->last = *(unsigned *const *)(b + env.offLast);
	if (s->count < 1 || s->count > WM_FIRST_DL - 1 - (int)pack.n) { say(why, cap, "her main count is %d; this appends only to a count of 1 to %d (her ids must stay below %d)", s->count, WM_FIRST_DL - 1 - (int)pack.n, WM_FIRST_DL); return WMP_REFUSED; }
	if (!s->m.p || s->m.size < s->count || s->m.cap < s->m.size || s->m.size >= WM_FIRST_DL) { say(why, cap, "her main records do not hold together (count %d, size %d, capacity %d, at %p)", s->count, s->m.size, s->m.cap, s->m.p); return WMP_REFUSED; }
	if (!s->k.p || s->k.size < s->count || s->k.cap < s->k.size || s->k.size >= WM_FIRST_DL) { say(why, cap, "her backup records do not hold together (count %d, size %d, capacity %d, at %p)", s->count, s->k.size, s->k.cap, s->k.p); return WMP_REFUSED; }
	if (!s->data || !s->last) { say(why, cap, "her script data (%p) or her per-script array (%p) is missing", s->data, s->last); return WMP_REFUSED; }
	__try { sz = env.blockSize(s->data); } __except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { threw = true; }
	if (threw) { say(why, cap, "asking the allocator for the size of her script data block raised 0x%08lX", code); return WMP_REFUSED; }
	if (sz == (size_t)-1 || sz < 4 || (sz & 3) || sz > WM_MAX_BLOCK) { say(why, cap, "the allocator says her script data block is %u bytes; expected a whole number of words (4 to %u)", (unsigned)sz, WM_MAX_BLOCK); return WMP_REFUSED; }
	s->W = (unsigned)(sz / 4);
	for (i = 0; i < s->count; i++) {
		const unsigned char *rec = s->m.p + SCRIPT_REC_BYTES * (unsigned)i; unsigned short sel; unsigned v, o;
		memcpy(&sel, rec + SCRIPT_REC_DATASEL, 2);
		if (sel) continue;
		v = rdw(rec, SCRIPT_REC_VARIANTS);
		o = rdw(rec, SCRIPT_REC_OFFSET);
		for (j = 0; j < v; j++) {
			unsigned len;
			if (o >= s->W) { say(why, cap, "her script %d (variant %u) starts at word %u, past the %u words the allocator says her data block holds: the block is not what this code expects", i, j, o, s->W); return WMP_REFUSED; }
			len = s->data[o];
			if (len < 1 || len > s->W - o) { say(why, cap, "her script %d (variant %u) claims %u words at word %u of a %u-word block: the block is not what this code expects", i, j, len, o, s->W); return WMP_REFUSED; }
			o += len;
		}
	}

	s->newCount = s->count + (int)pack.n;
	s->needMain = s->m.size > s->newCount ? s->m.size : s->newCount;
	s->needBackup = s->k.size > s->newCount ? s->k.size : s->newCount;
	__try {
		s->nd = (unsigned *)env.alloc((s->W + pack.nWords) * 4u);
		s->nl = (unsigned *)env.alloc((unsigned)s->newCount * 4u);
		if (s->needMain > s->m.cap)   s->nm = (unsigned char *)env.alloc((unsigned)s->needMain * SCRIPT_REC_BYTES);
		if (s->needBackup > s->k.cap) s->nb = (unsigned char *)env.alloc((unsigned)s->needBackup * SCRIPT_REC_BYTES);
	} __except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { threw = true; }
	if (threw || !s->nd || !s->nl || (s->needMain > s->m.cap && !s->nm) || (s->needBackup > s->k.cap && !s->nb)) {
		drop_staged(env, s);
		if (threw) say(why, cap, "the engine's allocator raised 0x%08lX (out of memory?) while making her new script blocks; nothing was changed", code);
		else       say(why, cap, "the engine's allocator returned no block while making her new script blocks; nothing was changed");
		return WMP_REFUSED;
	}

	memcpy(s->nd, s->data, (size_t)s->W * 4u);
	memcpy(s->nd + s->W, pack.words, (size_t)pack.nWords * 4u);
	memcpy(s->nl, s->last, (size_t)s->count * 4u);
	for (kk = 0; kk < pack.n; kk++) ((int *)s->nl)[s->count + (int)kk] = -1;
	if (s->nm) memcpy(s->nm, s->m.p, (size_t)s->m.size * SCRIPT_REC_BYTES);
	if (s->nb) memcpy(s->nb, s->k.p, (size_t)s->k.size * SCRIPT_REC_BYTES);
	return WMP_OK;
}

static void commit_scripts(const WalkMainEnv &env, unsigned char *b, const WalkMainPack &pack, WmStaged *s, WalkMainHeld *held)
{
	unsigned kk, r[8]; unsigned char *mp = s->nm ? s->nm : s->m.p, *kp = s->nb ? s->nb : s->k.p;
	for (kk = 0; kk < pack.n; kk++) {
		walkmain_record(pack, kk, s->count, s->W, r);
		memcpy(mp + SCRIPT_REC_BYTES * (unsigned)(s->count + (int)kk), r, SCRIPT_REC_BYTES);
		memcpy(kp + SCRIPT_REC_BYTES * (unsigned)(s->count + (int)kk), r, SCRIPT_REC_BYTES);
	}
	wr_vec(b, env.offMain, mp, s->needMain, s->nm ? s->needMain : s->m.cap);
	wr_vec(b, env.offBackup, kp, s->needBackup, s->nb ? s->needBackup : s->k.cap);
	*(unsigned **)(b + env.offData) = s->nd;
	*(unsigned **)(b + env.offLast) = s->nl;
	*(int *)(b + env.offCount) = s->newCount;
	if (s->nm) env.release(s->m.p);
	if (s->nb) env.release(s->k.p);
	env.release(s->data);
	env.release(s->last);
	held->base = s->count; held->data = s->nd; held->dataWords = s->W;
}

WalkMainPut walkmain_put(const WalkMainEnv &env, void *baby, const WalkMainPack &pack, WalkMainHeld *held, char *why, unsigned cap)
{
	unsigned char *b = (unsigned char *)baby; void *fdb, *cur, *set = NULL, *data; bool threw = false, needFrames, needScripts; unsigned long code = 0; WmStaged st;
	if (why && cap) why[0] = 0;
	if (!baby || !held || !env.alloc || !env.release || !env.blockSize || !env.framesFn || !env.path || pack.n < 1 || pack.n > WALKMAIN_MAX_SCRIPTS) {
		say(why, cap, "walkmain_put: the environment is incomplete (allocator, block size, frame loader or path missing) or the pack is empty");
		return WMP_REFUSED;
	}
	fdb = *(void **)(b + env.offFrameDb);
	if (!fdb) { say(why, cap, "she has no frame database (baby+0x%X is null)", env.offFrameDb); return WMP_REFUSED; }
	cur = *(void **)((unsigned char *)fdb + env.offBreed);
	if (cur && (fdb != held->frameDb || cur != held->frames)) {
		say(why, cap, "her frame database's breed-frames slot (+0x%X) already holds a set this code did not put there (another mod's?); nothing is loaded", env.offBreed);
		return WMP_REFUSED;
	}
	needFrames = cur == NULL;
	data = *(void **)(b + env.offData);
	needScripts = true;
	if (held->data && data == held->data && *(const int *)(b + env.offCount) >= held->base + (int)pack.n) {
		WmVec m;
		rd_vec(b, env.offMain, &m);
		if (!(m.p && m.size >= held->base + (int)pack.n && records_ours(m.p, pack, held->base, held->dataWords))) {
			say(why, cap, "her script data is the block this code put in, but her records at ids %d..%d are not the walk's just now (a toy's downloaded scripts at those ids?); left alone until they are", held->base, held->base + (int)pack.n - 1);
			return WMP_NOT_NOW;
		}
		needScripts = false;
	}
	if (needScripts) {
		WalkMainPut r = stage_scripts(env, b, pack, &st, why, cap);
		if (r != WMP_OK) return r;
	}
	if (needFrames) {
		__try { set = ((FnFrames)env.framesFn)(fdb, 0, env.path, env.libs); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { threw = true; }
		if (threw || !set) {
			if (needScripts) drop_staged(env, &st);
			if (threw) say(why, cap, "LoadAdditionalFrames raised 0x%08lX (a C++ exception is 0xE06D7363): her walk frames could not be loaded from %s; nothing was changed", code, env.path);
			else       say(why, cap, "LoadAdditionalFrames returned no frame set for %s; nothing was changed", env.path);
			return WMP_REFUSED;
		}
		*(void **)((unsigned char *)fdb + env.offBreed) = set;
		held->frameDb = fdb; held->frames = set;
	}
	if (needScripts) commit_scripts(env, b, pack, &st, held);
	return WMP_OK;
}
