#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "favstore.h"
#include "conceptclass.h"

#define AT(p, off, T) (*(T *)((unsigned char *)(p) + (off)))
#define REREAD_MS 15000u
#define RETRY_MS  1000u
#define MAX_FAILS 3

typedef void (__fastcall *FnReserve)(void *vec, void *, int n);

enum { K_ASK = 0, K_FREE, K_HAVE, K_MEMORY };
struct Rec {
	void *baby; unsigned char guid[16]; int kept, fails; bool changed; unsigned next; unsigned char was[FS_BLOCK];
	int fav[2];
	int n[4]; unsigned char e[4][FS_MAX_ENTRIES];
};

static FsEnv   g_env;
static bool    g_on;
static Rec     g_rec[FS_MAX_BABIES];
static FsStats g_st;
static const unsigned char MAGIC[4] = { 0x4D, 0x7A, 0x46, 0x76 };

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a; va_start(a, fmt); if (why && cap) { _vsnprintf(why, cap - 1, fmt, a); why[cap - 1] = 0; } va_end(a);
	return false;
}

static unsigned fnv32(const unsigned char *p, unsigned n) { unsigned h = 2166136261u, i; for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; } return h; }

static bool stock_toy(int c)  { return c >= g_env.toyLo && c <= g_env.toyHi; }
static bool stock_food(int c) { return c >= g_env.foodLo && c <= g_env.foodHi; }
static bool is_food_list(int l) { return l == FS_FAV_FOOD || l == FS_HATE_FOOD; }
bool fs_stock(int list, int c) { return is_food_list(list) ? stock_food(c) : stock_toy(c); }

static int kind_of_flavor(int fl)
{
	int k;
	if (fl < 0) return -1;
	for (k = g_env.foodHi; k >= g_env.foodLo; k--) if (g_env.kindFlavor[k - g_env.foodLo] == fl) return k;
	return -1;
}

int fs_standin(int which, int c)
{
	int k;
	if (c == -1) return -1;
	if (which == FS_TOY) return stock_toy(c) ? c : -1;
	if (stock_food(c)) return c;
	if (concept_is_pair(c)) {
		for (k = g_env.foodHi; k >= g_env.foodLo; k--) if (concept_food_upgrade(k) == c) return k;
		return kind_of_flavor(concept_pair_flavor(c));
	}
	if (concept_is_flavor(c)) return kind_of_flavor(concept_flavor_index(c));
	return -1;
}

static char *info(void *baby) { return AT(baby, g_env.offPetzInfo, char *); }
static int  *field(void *baby, int which) { char *pi = info(baby); return pi ? (int *)(pi + g_env.favDisp[which]) : NULL; }
static char *vec(void *baby, int l) { char *pi = info(baby); return pi ? pi + g_env.listDisp[l] : NULL; }
static bool  vec_ok(const char *v) { const int *d = AT(v, g_env.offData, const int *); int n = AT(v, g_env.offCount, int), cap = AT(v, g_env.offCapacity, int); return n >= 0 && n <= 4096 && cap >= n && cap <= (1 << 20) && (cap == 0 || d); }

static Rec *find(void *baby)
{
	int i; const unsigned char *g = (const unsigned char *)baby + g_env.offGuid;
	for (i = 0; i < FS_MAX_BABIES; i++) if (g_rec[i].baby == baby) return memcmp(g_rec[i].guid, g, 16) ? NULL : &g_rec[i];
	return NULL;
}

static void forget(Rec *r) { int l; memset(r, 0, sizeof(*r)); r->fav[0] = r->fav[1] = -1; for (l = 0; l < 4; l++) r->n[l] = 0; }

static Rec *slot_for(void *baby)
{
	int i, free = -1; const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; Rec *r;
	for (i = 0; i < FS_MAX_BABIES; i++) {
		if (g_rec[i].baby == baby) { if (memcmp(g_rec[i].guid, g, 16)) { forget(&g_rec[i]); g_rec[i].baby = baby; memcpy(g_rec[i].guid, g, 16); } return &g_rec[i]; }
		if (!g_rec[i].baby && free < 0) free = i;
	}
	if (free < 0) free = (int)(g_env.now() / 16 % FS_MAX_BABIES);
	r = &g_rec[free]; forget(r); r->baby = baby; memcpy(r->guid, g, 16);
	return r;
}

static int total(const Rec *r) { return r->n[0] + r->n[1] + r->n[2] + r->n[3]; }
static bool empty(const Rec *r) { return r->fav[0] < 0 && r->fav[1] < 0 && !total(r); }

static void encode(const Rec *r, unsigned char *out)
{
	int l, i, at = 12; unsigned h;
	memset(out, 0, FS_BLOCK); memcpy(out, MAGIC, 4); out[4] = 1;
	out[5] = (unsigned char)(r->fav[FS_FOOD] > 0 ? r->fav[FS_FOOD] : 0); out[6] = (unsigned char)(r->fav[FS_TOY] > 0 ? r->fav[FS_TOY] : 0);
	for (l = 0; l < 4; l++) { out[7 + l] = (unsigned char)r->n[l]; for (i = 0; i < r->n[l]; i++) out[at++] = r->e[l][i]; }
	h = fnv32(out, FS_BLOCK - 4); memcpy(out + FS_BLOCK - 4, &h, 4);
}

static bool decode(const unsigned char *in, Rec *r)
{
	unsigned h; int l, i, at = 12, sum = 0;
	memcpy(&h, in + FS_BLOCK - 4, 4);
	if (memcmp(in, MAGIC, 4) || in[4] != 1 || in[11] || h != fnv32(in, FS_BLOCK - 4)) return false;
	for (l = 0; l < 4; l++) sum += in[7 + l];
	if (sum > FS_MAX_ENTRIES) return false;
	for (i = 12 + sum; i < (int)FS_BLOCK - 4; i++) if (in[i]) return false;
	for (i = 12; i < 12 + sum; i++) if (!in[i]) return false;
	r->fav[FS_FOOD] = in[5] ? in[5] : -1; r->fav[FS_TOY] = in[6] ? in[6] : -1;
	for (l = 0; l < 4; l++) { r->n[l] = in[7 + l]; for (i = 0; i < r->n[l]; i++) r->e[l][i] = in[at++]; }
	return true;
}

static void stock_alleles(unsigned char *out) { int i; for (i = 0; i < (int)FS_ALLELES; i++) { int *a = (int *)(out + i * TS_BYTES_PER_ALLELE); a[0] = TS_STOCK_CENTRE; a[1] = TS_STOCK_RANGE; a[2] = TS_STOCK_WEIGHT; } }

static void memory_only(Rec *r, const char *why)
{
	r->kept = K_MEMORY;
	if (g_st.memOnly++ < 5) g_env.log("favorites store: baby %p: what the game cannot hold of her favorites is kept for this session only: %s (the game's own fields stay stock-safe all the same)", r->baby, why);
}

static void save(Rec *r)
{
	unsigned char rec[FS_BLOCK];
	if (!r->changed || (r->kept != K_FREE && r->kept != K_HAVE)) return;
	if (empty(r) && r->kept == K_FREE) { r->changed = false; return; }
	if (empty(r)) stock_alleles(rec); else encode(r, rec);
	if (g_env.spanWrite(r->baby, FS_FIRST, FS_ALLELES, r->kept == K_HAVE ? r->was : NULL, rec)) {
		memcpy(r->was, rec, sizeof(rec)); r->kept = empty(r) ? K_FREE : K_HAVE; r->changed = false; r->fails = 0; r->next = g_env.now() + REREAD_MS; g_st.writes++;
		return;
	}
	g_st.writeBad++; r->next = g_env.now() + RETRY_MS;
	if (++r->fails >= MAX_FAILS) memory_only(r, "three writes in a row did not take");
}

static void take(Rec *r, const Rec *in)
{
	int l, i;
	if (r->kept == K_ASK) {
		Rec had = *r;
		r->fav[0] = had.fav[0] >= 0 ? had.fav[0] : in->fav[0]; r->fav[1] = had.fav[1] >= 0 ? had.fav[1] : in->fav[1];
		for (l = 0; l < 4; l++) {
			r->n[l] = in->n[l]; memcpy(r->e[l], in->e[l], sizeof(r->e[l]));
			for (i = 0; i < had.n[l]; i++) { int j, dup = 0; for (j = 0; j < r->n[l]; j++) dup |= r->e[l][j] == had.e[l][i]; if (!dup && total(r) < FS_MAX_ENTRIES) r->e[l][r->n[l]++] = had.e[l][i]; }
		}
		r->changed = had.changed;
	} else {
		r->fav[0] = in->fav[0]; r->fav[1] = in->fav[1];
		for (l = 0; l < 4; l++) { r->n[l] = in->n[l]; memcpy(r->e[l], in->e[l], sizeof(r->e[l])); }
		r->changed = false;
	}
	g_st.loaded++;
}

static void sync(Rec *r, bool now)
{
	unsigned char in[FS_BLOCK]; bool flags = false; TaSpan s; Rec got;
	if (r->kept == K_MEMORY || (!now && (int)(g_env.now() - r->next) < 0)) return;
	if (!g_env.save) { r->kept = K_MEMORY; return; }
	if (!g_env.access()) { memory_only(r, "the genome access is not up"); return; }
	s = g_env.spanRead(r->baby, FS_FIRST, FS_ALLELES, in, &flags);
	if (s == SPAN_UNREADY) { r->next = g_env.now() + RETRY_MS; return; }
	if (s == SPAN_FAIL) { memory_only(r, "her genome is not the shape the pins describe"); return; }
	r->next = g_env.now() + REREAD_MS;
	if (s == SPAN_STOCK) {
		if (r->kept == K_HAVE) { r->fav[0] = r->fav[1] = -1; r->n[0] = r->n[1] = r->n[2] = r->n[3] = 0; r->changed = false; }
		r->kept = K_FREE;
		return;
	}
	forget(&got);
	if (!flags || !decode(in, &got)) { memory_only(r, "something that is not a block of hers is where it would be"); return; }
	if (r->kept != K_HAVE || memcmp(in, r->was, sizeof(in))) { take(r, &got); memcpy(r->was, in, sizeof(in)); r->kept = K_HAVE; }
}

static void enforce(Rec *r)
{
	int w, l, i;
	for (w = 0; w < 2; w++) {
		int *f = field(r->baby, w), sb;
		if (!f) continue;
		if (*f != -1 && fs_standin(w, *f) != *f) {
			r->fav[w] = *f; *f = fs_standin(w, *f); r->changed = true; g_st.moved++; g_st.standins++;
			if (g_st.moved <= 8) g_env.log("favorites store: baby %p: her favorite %s %d is kept by Babystepz; the game's field holds %d (stock-safe)", r->baby, w == FS_TOY ? "toy" : "food", r->fav[w], *f);
			continue;
		}
		if (r->fav[w] >= 0 && *f != (sb = fs_standin(w, r->fav[w]))) {
			if (g_st.stale++ < 5) g_env.log("favorites store: baby %p: her favorite %s is %d in the game now, not %d's stand-in %d: the game's stands", r->baby, w == FS_TOY ? "toy" : "food", *f, r->fav[w], sb);
			r->fav[w] = -1; r->changed = true;
		}
	}
	for (l = 0; l < 4; l++) {
		char *v = vec(r->baby, l); int *d, n, o = 0;
		if (!v || !vec_ok(v)) continue;
		d = AT(v, g_env.offData, int *); n = AT(v, g_env.offCount, int);
		for (i = 0; i < n; i++) {
			int c = d[i], j, dup = 0;
			if (fs_stock(l, c)) { d[o++] = c; continue; }
			for (j = 0; j < r->n[l]; j++) dup |= r->e[l][j] == c;
			if (!dup) { if (c > 0 && c < 256 && total(r) < FS_MAX_ENTRIES) { r->e[l][r->n[l]++] = (unsigned char)c; g_st.movedEntries++; } else g_st.dropped++; }
			r->changed = true;
		}
		AT(v, g_env.offCount, int) = o;
	}
}

void fs_tick(void *baby)
{
	Rec *r;
	if (!g_on || !baby) return;
	__try {
		if (!info(baby)) return;
		r = slot_for(baby); g_st.looks++;
		sync(r, r->kept == K_ASK);
		enforce(r);
		save(r);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { if (g_st.faults++ < 3) g_env.log("favorites store: exception 0x%08X for baby %p; skipped this tick", GetExceptionCode(), baby); }
}

int fs_favorite(void *baby, int which)
{
	int *f; Rec *r;
	__try {
		if (!baby || !(f = field(baby, which))) return -1;
		r = g_on ? find(baby) : NULL;
		if (r && r->fav[which] >= 0 && *f == fs_standin(which, r->fav[which])) return r->fav[which];
		return *f;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; return -1; }
}

void fs_set_favorite(void *baby, int which, int c)
{
	int *f; Rec *r;
	__try {
		if (!baby || !(f = field(baby, which))) return;
		if (!g_on) { *f = c; return; }
		r = slot_for(baby);
		*f = fs_standin(which, c);
		r->fav[which] = (c == -1 || c == *f) ? -1 : c; r->changed = true;
		sync(r, r->kept == K_ASK); save(r);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}

int fs_extras(void *baby, int l, int *out, int cap)
{
	Rec *r = g_on ? find(baby) : NULL; int i, n = 0;
	if (!r || l < 0 || l > 3) return 0;
	for (i = 0; i < r->n[l] && n < cap; i++) out[n++] = r->e[l][i];
	return n;
}

bool fs_extra_has(void *baby, int l, int c)
{
	Rec *r = g_on ? find(baby) : NULL; int i;
	if (!r || l < 0 || l > 3) return false;
	for (i = 0; i < r->n[l]; i++) if (r->e[l][i] == c) return true;
	return false;
}

bool fs_extra_add(void *baby, int l, int c)
{
	Rec *r;
	if (!g_on || l < 0 || l > 3 || fs_stock(l, c) || c <= 0 || c > 255) return false;
	r = slot_for(baby);
	if (fs_extra_has(baby, l, c)) return true;
	if (total(r) >= FS_MAX_ENTRIES) { if (g_st.full++ < 3) g_env.log("favorites store: baby %p: her block holds %d entries already; %d is not added", baby, FS_MAX_ENTRIES, c); return false; }
	r->e[l][r->n[l]++] = (unsigned char)c; r->changed = true;
	sync(r, r->kept == K_ASK); save(r);
	return true;
}

bool fs_extra_drop(void *baby, int l, int c)
{
	Rec *r = g_on ? find(baby) : NULL; int i, o = 0;
	if (!r || l < 0 || l > 3) return false;
	for (i = 0; i < r->n[l]; i++) if (r->e[l][i] != c) r->e[l][o++] = r->e[l][i];
	if (o == r->n[l]) return false;
	r->n[l] = o; r->changed = true; save(r);
	return true;
}

void fs_swap_in(void *baby, int which, FsSwap *s)
{
	memset(s, 0, sizeof(*s));
	if (!g_on || !baby) return;
	__try {
		int *f = field(baby, which), l = which == FS_TOY ? FS_FAV_TOY : FS_FAV_FOOD, ex[FS_MAX_ENTRIES], n, i, cnt; char *v = vec(baby, l);
		if (!f || !v || !vec_ok(v)) return;
		s->baby = baby; s->which = which; s->field = *f; s->count = cnt = AT(v, g_env.offCount, int); s->on = true;
		*f = fs_favorite(baby, which);
		n = fs_extras(baby, l, ex, FS_MAX_ENTRIES);
		if (n && AT(v, g_env.offCapacity, int) < cnt + n && g_env.fnReserve) ((FnReserve)g_env.fnReserve)(v, NULL, cnt + n);
		if (n && AT(v, g_env.offCapacity, int) >= cnt + n) { int *d = AT(v, g_env.offData, int *); for (i = 0; i < n; i++) d[cnt + i] = ex[i]; AT(v, g_env.offCount, int) = cnt + n; }
		g_st.swaps++;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; if (s->on) fs_swap_out(s); }
}

void fs_swap_out(FsSwap *s)
{
	if (!s || !s->on) return;
	__try {
		int *f = field(s->baby, s->which); char *v = vec(s->baby, s->which == FS_TOY ? FS_FAV_TOY : FS_FAV_FOOD);
		if (f) *f = s->field;
		if (v) AT(v, g_env.offCount, int) = s->count;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	s->on = false;
}

bool fs_install(const FsEnv &e, char *why, unsigned cap)
{
	int k;
	g_on = false;
	if (!e.offPetzInfo || !e.favDisp[0] || !e.favDisp[1] || e.favDisp[0] == e.favDisp[1]) return refuse(why, cap, "the favorite fields are not given");
	for (k = 0; k < 4; k++) if (!e.listDisp[k]) return refuse(why, cap, "list %d is not given", k);
	if (e.offCount == e.offData || e.offCapacity == e.offData || e.offCount == e.offCapacity) return refuse(why, cap, "the list layout is not three fields");
	if (e.toyLo > e.toyHi || e.foodLo > e.foodHi || e.foodHi - e.foodLo + 1 > 16 || e.toyLo < 1 || e.foodHi > 255) return refuse(why, cap, "the stock ranges %d..%d and %d..%d are not ones this module takes", e.toyLo, e.toyHi, e.foodLo, e.foodHi);
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed");
	if (!e.now || !e.log) return refuse(why, cap, "no clock or log");
	if (e.save && (!e.spanRead || !e.spanWrite || !e.access)) return refuse(why, cap, "keeping them in her genome needs the genome access");
	g_env = e;
	memset(&g_st, 0, sizeof(g_st));
	for (k = 0; k < FS_MAX_BABIES; k++) forget(&g_rec[k]);
	g_on = true;
	return true;
}

void fs_remove(void) { g_on = false; }
bool fs_live(void) { return g_on; }
void fs_stats(FsStats *out) { *out = g_st; }
