#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lists.h"
#include "conceptclass.h"
#include "favstore.h"

#define MAX_ENTRIES   2048
#define MAX_CLASSES   16
#define MAX_SEEN      256
#define MAX_OTHER     16

struct Entry { unsigned char baby[16]; int concept; unsigned char used, kind, nclass, fed, legacy; short cls[MAX_CLASSES]; };

static ListsEnv   g_env;
static ListsStats g_st;
static bool       g_installed;
static bool       g_addOn, g_fadeOn;
static bool       g_foodOn;
static Entry      g_rec[MAX_ENTRIES];
static unsigned   g_nrec;
static bool       g_oddLogged, g_fullLogged, g_writeLogged, g_accessLogged;
static unsigned char g_seen[MAX_SEEN][16];   static unsigned g_nseen;
static unsigned char g_other[MAX_OTHER][16]; static unsigned g_nother;

typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef unsigned (__fastcall *FnBool)(void *self, void *edx);
typedef unsigned (__fastcall *FnIsPet)(void *self, void *edx, void *sprite);
typedef unsigned (__fastcall *FnAsk)(void *pers, void *edx, const void *link);
typedef void *(__fastcall *FnSidCtor)(void *sid, void *edx, const void *guid, unsigned cls);
typedef int   (__fastcall *FnLookUp)(void *matrix, void *edx, const void *sid);
typedef void *(__fastcall *FnReserve)(void *vec, void *edx, int newCapacity);

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

static const char *const KIND[LK_COUNT] = { "fav_toy", "fav_food", "hate_toy", "hate_food" };
static const unsigned char ZERO_GUID[16] = { 0 };

static bool is_fav(int k)  { return k == LK_FAV_TOY || k == LK_FAV_FOOD; }
static bool is_food(int k) { return k == LK_FAV_FOOD || k == LK_HATE_FOOD; }
static int  opposite(int k) { return k == LK_FAV_TOY ? LK_HATE_TOY : k == LK_HATE_TOY ? LK_FAV_TOY : k == LK_FAV_FOOD ? LK_HATE_FOOD : LK_FAV_FOOD; }

static void hex16(const unsigned char *g, char *out)
{
	static const char D[] = "0123456789abcdef"; unsigned i;
	for (i = 0; i < 16; i++) { out[2 * i] = D[g[i] >> 4]; out[2 * i + 1] = D[g[i] & 15]; }
	out[32] = 0;
}

static const unsigned char *guid_of(const void *s) { return (const unsigned char *)s + g_env.offGuid; }

static Entry *rec_find(const unsigned char *baby, int kind, int concept)
{
	unsigned i;
	for (i = 0; i < g_nrec; i++)
		if (g_rec[i].kind == kind && g_rec[i].concept == concept && !memcmp(g_rec[i].baby, baby, 16)) return &g_rec[i];
	return NULL;
}

static unsigned baby_bytes(const unsigned char *baby)
{
	unsigned i, n = 0;
	for (i = 0; i < g_nrec; i++)
		if (!memcmp(g_rec[i].baby, baby, 16)) n += 2 + (g_rec[i].fed ? 0u : 2u * g_rec[i].nclass);
	return n;
}

static bool rec_room(const unsigned char *baby, unsigned bytes) { return baby_bytes(baby) + bytes <= LL_ENTRY_BYTES; }

static Entry *rec_alloc(const unsigned char *baby, int kind, int concept, unsigned bytes)
{
	Entry *e;
	if (g_nrec >= MAX_ENTRIES || !rec_room(baby, bytes)) return NULL;
	e = &g_rec[g_nrec++];
	memset(e, 0, sizeof(*e));
	memcpy(e->baby, baby, 16); e->kind = (unsigned char)kind; e->concept = concept; e->used = 1;
	return e;
}

static Entry *rec_new(const unsigned char *baby, int kind, int concept, short cls)
{
	Entry *e = rec_alloc(baby, kind, concept, 4);
	if (e) { e->cls[0] = cls; e->nclass = 1; }
	return e;
}

static Entry *rec_new_fed(const unsigned char *baby, int kind, int concept)
{
	Entry *e = rec_alloc(baby, kind, concept, 2);
	if (e) e->fed = 1;
	return e;
}

static bool rec_has_class(const Entry *e, short cls)
{
	unsigned i;
	for (i = 0; i < e->nclass; i++) if (e->cls[i] == cls) return true;
	return false;
}

static bool rec_add_class(Entry *e, short cls)
{
	if (rec_has_class(e, cls) || e->nclass >= MAX_CLASSES || !rec_room(e->baby, 2)) return false;
	e->cls[e->nclass++] = cls;
	return true;
}

static void rec_delete(Entry *e)
{
	unsigned i = (unsigned)(e - g_rec);
	if (i >= g_nrec) return;
	g_rec[i] = g_rec[--g_nrec];
	memset(&g_rec[g_nrec], 0, sizeof(g_rec[0]));
}

static unsigned rows_legacy(const unsigned char *g)
{
	unsigned i, n = 0;
	for (i = 0; i < g_nrec; i++) if (g_rec[i].legacy && !memcmp(g_rec[i].baby, g, 16)) n++;
	return n;
}

static unsigned legacy_babies(void)
{
	unsigned i, j, n = 0;
	for (i = 0; i < g_nrec; i++) {
		bool first = g_rec[i].legacy != 0;
		for (j = 0; first && j < i; j++) if (g_rec[j].legacy && !memcmp(g_rec[j].baby, g_rec[i].baby, 16)) first = false;
		if (first) n++;
	}
	return n;
}

enum Sy { SY_OK = 0, SY_UNREADY, SY_NOTUSABLE };

static bool concept_ok(int kind, int concept)
{
	return is_food(kind) ? (concept >= g_env.foodFirst && concept <= g_env.foodLast) || (g_env.ourFoodFirst > 0 && concept >= g_env.ourFoodFirst && concept <= g_env.ourFoodLast)
	                       || concept_is_pair(concept)
	                     : concept >= g_env.toyFirst && concept <= g_env.toyLast;
}

static Sy left_alone(const unsigned char *g, const char *why)
{
	unsigned i; char me[33];
	for (i = 0; i < g_nother; i++) if (!memcmp(g_other[i], g, 16)) return SY_NOTUSABLE;
	if (g_nother >= MAX_OTHER) return SY_NOTUSABLE;
	memcpy(g_other[g_nother++], g, 16);
	g_st.other++;
	if (g_env.log) {
		hex16(g, me);
		g_env.log("learned lists: baby %s left alone: alleles %d..%d of her looks chromosome %s; they are never overwritten, and M5 adds and drops nothing for her this session (logged once for her)",
		          me, LL_FIRST_ALLELE, LL_FIRST_ALLELE + LL_ALLELES - 1, why);
	}
	return SY_NOTUSABLE;
}

static void gather(const unsigned char *g, LlEntry *out, unsigned *n)
{
	unsigned i, j;
	*n = 0;
	for (i = 0; i < g_nrec && *n < LL_MAX_ENTRIES; i++) {
		const Entry &e = g_rec[i]; LlEntry &o = out[*n];
		if (memcmp(e.baby, g, 16) || e.kind >= LK_COUNT || e.concept < 1 || e.concept > 255) continue;
		memset(&o, 0, sizeof(o));
		o.kind = e.kind; o.fed = e.fed; o.concept = (unsigned char)e.concept; o.nclass = e.fed ? 0 : e.nclass;
		for (j = 0; j < o.nclass; j++) o.cls[j] = e.cls[j];
		(*n)++;
	}
}

static void scatter(const unsigned char *g, const LlEntry *in, unsigned n)
{
	unsigned i, j;
	for (i = 0; i < g_nrec; ) { if (!memcmp(g_rec[i].baby, g, 16)) rec_delete(&g_rec[i]); else i++; }
	for (i = 0; i < n; i++) {
		Entry *e = in[i].fed ? rec_new_fed(g, in[i].kind, in[i].concept) : rec_new(g, in[i].kind, in[i].concept, in[i].cls[0]);
		if (!e) { g_st.recordFull++; continue; }
		for (j = 1; j < in[i].nclass; j++) rec_add_class(e, in[i].cls[j]);
	}
}

static bool block_in_range(const LlEntry *e, unsigned n)
{
	unsigned i;
	for (i = 0; i < n; i++) if (!concept_ok(e[i].kind, e[i].concept)) return false;
	return true;
}

static Sy sync_baby(void *baby)
{
	unsigned char cur[LL_BLOCK_BYTES]; bool fl = false; TaSpan r; LlEntry ents[LL_MAX_ENTRIES]; unsigned n = 0; LlState s; const unsigned char *g = guid_of(baby);
	memset(cur, 0, sizeof(cur));
	r = g_env.spanRead(baby, LL_FIRST_ALLELE, LL_ALLELES, cur, &fl);
	if (r == SPAN_UNREADY) { g_st.unready++; return SY_UNREADY; }
	if (r == SPAN_FAIL) {
		g_st.noAccess++;
		if (!g_accessLogged && g_env.log) { g_accessLogged = true; g_env.log("learned lists: a baby's genome could not be read (the genome access is off, or her genome is not the shape the pins describe); nothing is recorded for her (logged once)"); }
		return SY_NOTUSABLE;
	}
	if (r == SPAN_STOCK) return SY_OK;
	if (!fl) return left_alone(g, "hold changed flags: somebody else's data");
	s = ll_decode(cur, ents, LL_MAX_ENTRIES, &n);
	if (s != LL_PRESENT) return left_alone(g, s == LL_DAMAGED ? "hold a lists block that does not check out (format, counts, padding, hash or an entry)" : "hold neither stock values nor a Memoryz lists block: somebody else's data");
	if (!block_in_range(ents, n)) return left_alone(g, "hold a lists block with a concept outside the toy and food ranges this build knows");
	scatter(g, ents, n);
	g_st.fromGenome++;
	return SY_OK;
}

static void write_failed(const unsigned char *g, const char *why)
{
	char me[33];
	g_st.writeFails++;
	if (!g_writeLogged && g_env.log) {
		g_writeLogged = true; hex16(g, me);
		g_env.log("learned lists: could not write baby %s's block (%s); the lists in the game are right, but until her record is written, an entry added since will not be dropped after a restart (logged once)", me, why);
	}
}

static void rec_persist(void *baby)
{
	const unsigned char *g = guid_of(baby); unsigned char cur[LL_BLOCK_BYTES], enc[LL_BLOCK_BYTES]; bool fl = false; TaSpan r;
	LlEntry mine[LL_MAX_ENTRIES], old[LL_MAX_ENTRIES]; unsigned n = 0, oldn = 0, moved, before = 0, i; char me[33];
	memset(cur, 0, sizeof(cur));
	gather(g, mine, &n);
	r = g_env.spanRead(baby, LL_FIRST_ALLELE, LL_ALLELES, cur, &fl);
	if (r == SPAN_STOCK) { if (!n) return; }
	else if (r == SPAN_DATA) { if (!fl || ll_decode(cur, old, LL_MAX_ENTRIES, &oldn) != LL_PRESENT) { write_failed(g, "her alleles hold somebody else's data or a block that does not check out"); return; } }
	else { write_failed(g, r == SPAN_UNREADY ? "her genome is not there yet" : "her genome could not be read"); return; }
	if (!ll_encode(mine, n, enc)) { write_failed(g, "her entries do not fit the block"); return; }
	if (r == SPAN_DATA && !memcmp(cur, enc, LL_BLOCK_BYTES)) return;
	moved = rows_legacy(g);
	if (moved) before = legacy_babies();
	if (!g_env.spanWrite(baby, LL_FIRST_ALLELE, LL_ALLELES, cur, enc)) { write_failed(g, "her alleles changed under us, or the write did not read back"); return; }
	g_st.writes++;
	if (!moved) return;
	for (i = 0; i < g_nrec; i++) if (!memcmp(g_rec[i].baby, g, 16)) g_rec[i].legacy = 0;
	g_st.migrated++; g_st.migratedEntries += moved;
	if (g_env.log) {
		hex16(g, me);
		g_env.log("learned lists: baby %s: %u entries from the old learned_lists.txt moved into her genome (alleles %d..%d); the game keeps them with her save from now on",
		          me, moved, LL_FIRST_ALLELE, LL_FIRST_ALLELE + LL_ALLELES - 1);
		if (before == 1) g_env.log("learned lists: every baby in the old learned_lists.txt now has her entries in her genome; once the game has saved them (it does on exit) the file can be deleted");
	}
}

static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static bool rec_parse(char *s)
{
	unsigned char g[16]; int k, kind = -1, concept; char *p, *end; long v; short cls[MAX_CLASSES]; unsigned n = 0, i; Entry *e;
	for (i = 0; i < 16; i++) {
		int hi = hexval(s[2 * i]), lo = hexval(s[2 * i + 1]);
		if (hi < 0 || lo < 0) return false;
		g[i] = (unsigned char)(hi << 4 | lo);
	}
	p = s + 32;
	if (*p != ' ') return false;
	p++;
	for (k = 0; k < LK_COUNT; k++) {
		size_t L = strlen(KIND[k]);
		if (!strncmp(p, KIND[k], L) && p[L] == ' ') { kind = k; p += L + 1; break; }
	}
	if (kind < 0) return false;
	v = strtol(p, &end, 10);
	if (end == p || *end != ' ') return false;
	concept = (int)v; p = end + 1;
	if (!concept_ok(kind, concept)) return false;
	if (!strncmp(p, "fed", 3)) {
		p += 3;
		while (*p == ' ' || *p == '\t') p++;
		if (*p || !is_food(kind)) return false;
		if (rec_find(g, kind, concept)) return true;
		e = rec_new_fed(g, kind, concept);
		if (!e) return false;
		e->legacy = 1;
		return true;
	}
	for (;;) {
		v = strtol(p, &end, 10);
		if (end == p || v < -32768 || v > 32767 || n >= MAX_CLASSES) return false;
		cls[n++] = (short)v; p = end;
		if (*p == ',') { p++; continue; }
		break;
	}
	while (*p == ' ' || *p == '\t') p++;
	if (*p) return false;
	if (rec_find(g, kind, concept)) return true;
	e = rec_new(g, kind, concept, cls[0]);
	if (!e) return false;
	e->legacy = 1;
	for (i = 1; i < n; i++) rec_add_class(e, cls[i]);
	return true;
}

static void legacy_load(void)
{
	HANDLE h; DWORD size, rd = 0, err; char *buf, *line, *next;
	if (!g_env.legacyPath) return;
	h = CreateFileA(g_env.legacyPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) {
		err = GetLastError();
		if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND && g_env.log)
			g_env.log("learned lists: the old file %s could not be opened (%lu); its entries, if any, are not moved into the babies' genomes", g_env.legacyPath, err);
		return;
	}
	size = GetFileSize(h, NULL);
	if (size == INVALID_FILE_SIZE || size > 4u << 20) { CloseHandle(h); if (g_env.log) g_env.log("learned lists: the old file %s is not a file under 4 MB; ignored", g_env.legacyPath); return; }
	buf = (char *)HeapAlloc(GetProcessHeap(), 0, size + 1);
	if (!buf) { CloseHandle(h); return; }
	if (size && (!ReadFile(h, buf, size, &rd, NULL) || rd != size)) {
		err = GetLastError(); CloseHandle(h); HeapFree(GetProcessHeap(), 0, buf);
		if (g_env.log) g_env.log("learned lists: the old file %s could not be read (%lu); ignored", g_env.legacyPath, err);
		return;
	}
	CloseHandle(h);
	buf[rd] = 0;
	for (line = buf; line && *line; line = next) {
		char *e;
		next = strchr(line, '\n');
		if (next) *next++ = 0;
		for (e = line + strlen(line); e > line && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'); ) *--e = 0;
		if (!*line || *line == '#') continue;
		if (rec_parse(line)) g_st.loaded++; else g_st.badLines++;
	}
	HeapFree(GetProcessHeap(), 0, buf);
	if (g_st.loaded && g_env.log)
		g_env.log("learned lists: the old file %s holds %u entries for %u babies (%u lines not understood); each baby's are written into her genome the first time she is seen with none there, "
		          "and the file is never written again", g_env.legacyPath, g_st.loaded, legacy_babies(), g_st.badLines);
}

static void put32(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static unsigned get32(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }

unsigned ll_entry_bytes(const LlEntry &e) { return 2 + (e.fed ? 0u : 2u * e.nclass); }

static bool ll_valid(const LlEntry &e)
{
	if (e.kind >= LK_COUNT || !e.concept) return false;
	if (e.fed) return (e.kind == LK_FAV_FOOD || e.kind == LK_HATE_FOOD) && e.nclass == 0;
	return e.nclass >= 1 && e.nclass <= LL_MAX_CLASSES;
}

bool ll_encode(const LlEntry *e, unsigned n, unsigned char out[LL_BLOCK_BYTES])
{
	unsigned char b[LL_BLOCK_BYTES]; unsigned i, j, at = LL_HEAD_BYTES;
	if (n > LL_MAX_ENTRIES) return false;
	for (i = 0; i < n; i++) {
		if (!ll_valid(e[i])) return false;
		for (j = 0; j < i; j++) if (e[j].kind == e[i].kind && e[j].concept == e[i].concept) return false;
		if (at + ll_entry_bytes(e[i]) > LL_HEAD_BYTES + LL_ENTRY_BYTES) return false;
		at += ll_entry_bytes(e[i]);
	}
	memset(b, 0, sizeof(b));
	b[0] = 'M'; b[1] = 'z'; b[2] = 'L'; b[3] = 's'; b[4] = LL_FORMAT; b[5] = (unsigned char)n; b[6] = (unsigned char)(at - LL_HEAD_BYTES);
	at = LL_HEAD_BYTES;
	for (i = 0; i < n; i++) {
		b[at++] = (unsigned char)(e[i].kind | (e[i].fed ? 4u : 0u) | (e[i].fed ? 0u : (unsigned)(e[i].nclass - 1) << 3));
		b[at++] = e[i].concept;
		if (!e[i].fed) for (j = 0; j < e[i].nclass; j++) { b[at++] = (unsigned char)(unsigned short)e[i].cls[j]; b[at++] = (unsigned char)((unsigned short)e[i].cls[j] >> 8); }
	}
	put32(b + LL_HASH_AT, ts_fnv32(b, LL_HASH_AT));
	memcpy(out, b, sizeof(b));
	return true;
}

LlState ll_decode(const unsigned char in[LL_BLOCK_BYTES], LlEntry *out, unsigned cap, unsigned *n)
{
	unsigned i, j, at = LL_HEAD_BYTES, count, used;
	if (in[0] != 'M' || in[1] != 'z' || in[2] != 'L' || in[3] != 's') return LL_ABSENT;
	if (in[4] != LL_FORMAT || in[7]) return LL_DAMAGED;
	count = in[5]; used = in[6];
	if (count > LL_MAX_ENTRIES || count > cap || used > LL_ENTRY_BYTES) return LL_DAMAGED;
	if (get32(in + LL_HASH_AT) != ts_fnv32(in, LL_HASH_AT)) return LL_DAMAGED;
	for (i = 0; i < count; i++) {
		unsigned b0, nc; LlEntry &o = out[i];
		if (at + 2 > LL_HEAD_BYTES + used) return LL_DAMAGED;
		b0 = in[at++];
		if (b0 & 0x80) return LL_DAMAGED;
		memset(&o, 0, sizeof(o));
		o.kind = (unsigned char)(b0 & 3); o.fed = (unsigned char)((b0 >> 2) & 1); nc = (b0 >> 3) & 15;
		o.concept = in[at++];
		if (o.fed) { if (nc) return LL_DAMAGED; o.nclass = 0; }
		else {
			o.nclass = (unsigned char)(nc + 1);
			if (at + 2 * o.nclass > LL_HEAD_BYTES + used) return LL_DAMAGED;
			for (j = 0; j < o.nclass; j++) { o.cls[j] = (short)(unsigned short)((unsigned)in[at] | (unsigned)in[at + 1] << 8); at += 2; }
		}
		if (!ll_valid(o)) return LL_DAMAGED;
		for (j = 0; j < i; j++) if (out[j].kind == o.kind && out[j].concept == o.concept) return LL_DAMAGED;
	}
	if (at != LL_HEAD_BYTES + used) return LL_DAMAGED;
	for (i = at; i < LL_HASH_AT; i++) if (in[i]) return LL_DAMAGED;
	*n = count;
	return LL_PRESENT;
}

static bool vec_ok(const char *v)
{
	const int *d = AT(v, g_env.offData, const int *); int n = AT(v, g_env.offCount, int), cap = AT(v, g_env.offCapacity, int);
	return n >= 0 && n <= 4096 && cap >= n && cap <= 1 << 20 && (cap == 0 || d != NULL);
}

static bool vec_has(const char *v, int c)
{
	const int *d = AT(v, g_env.offData, const int *); int n = AT(v, g_env.offCount, int), i;
	for (i = 0; i < n; i++) if (d[i] == c) return true;
	return false;
}

static void vec_push(char *v, int c)
{
	int n = AT(v, g_env.offCount, int), cap = AT(v, g_env.offCapacity, int);
	if (n + 1 > cap) {
		int grow = 2 * cap < 1 ? 1 : 2 * cap;
		((FnReserve)g_env.fnReserve)(v, 0, n + 1 > grow ? n + 1 : grow);
	}
	AT(v, g_env.offData, int *)[n] = c;
	AT(v, g_env.offCount, int) = n + 1;
}

static int vec_remove_all(char *v, int c)
{
	int *d = AT(v, g_env.offData, int *); int n = AT(v, g_env.offCount, int), i, o = 0;
	for (i = 0; i < n; i++) if (d[i] != c) d[o++] = d[i];
	AT(v, g_env.offCount, int) = o;
	return n - o;
}

static char *list_of(char *pi, int kind) { return pi + g_env.offList[kind]; }

static bool off_list(int kind, int c) { return fs_live() && !fs_stock(kind, c); }
static int list_form(int kind, int c)
{
	int k;
	if (!fs_live() || !is_food(kind) || !concept_is_pair(c)) return c;
	k = fs_standin(FS_FOOD, c);
	return k != -1 && concept_food_upgrade(k) == c ? k : c;
}
static bool l_has(void *baby, const char *v, int kind, int c) { return off_list(kind, c) ? fs_extra_has(baby, kind, c) : vec_has(v, c); }
static bool l_push(void *baby, char *v, int kind, int c) { if (off_list(kind, c)) return fs_extra_add(baby, kind, c); vec_push(v, c); return true; }
static int  l_remove_all(void *baby, char *v, int kind, int c) { return off_list(kind, c) ? (fs_extra_drop(baby, kind, c) ? 1 : 0) : vec_remove_all(v, c); }

static bool list_usable(char *v, int kind, const unsigned char *baby)
{
	char g[33];
	if (vec_ok(v)) return true;
	g_st.oddList++;
	if (!g_oddLogged && g_env.log) {
		g_oddLogged = true; hex16(baby, g);
		g_env.log("learned lists: baby %s's %s list does not look like one (count %d, capacity %d, data %p); M5 leaves it alone (logged once)",
		          g, KIND[kind], AT(v, g_env.offCount, int), AT(v, g_env.offCapacity, int), AT(v, g_env.offData, void *));
	}
	return false;
}

static int row_value(void *matrix, short cls, bool *hasRow)
{
	__declspec(align(8)) unsigned char sid[32];
	int row, nkeys, n, i, sum = 0; char *key; const int *cells, *vals;
	*hasRow = false;
	((FnSidCtor)g_env.fnSpriteIdCtor)(sid, 0, ZERO_GUID, (unsigned)(unsigned short)cls);
	row = ((FnLookUp)g_env.fnLookUpKey)(matrix, 0, sid);
	if (row < 0) return 0;
	nkeys = AT(matrix, g_env.offMatrixKeyCount, int);
	if (row >= nkeys) { g_st.oddRow++; return 0; }
	key = AT(matrix, g_env.offMatrixKeys, char *) + (unsigned)row * g_env.keySize;
	cells = AT(key, g_env.offKeyCells, const int *); n = AT(key, g_env.offKeyCellCount, int);
	if (n <= 0 || !cells) { g_st.oddRow++; return 0; }
	vals = AT(matrix, g_env.offMatrixValues, const int *);
	for (i = 0; i < n; i++) sum += vals[cells[i]];
	*hasRow = true;
	return sum / n;
}

static void recheck(void *baby, char *pi, void *matrix, int only, const char *why)
{
	const unsigned char *g = guid_of(baby); unsigned i = 0, j; char me[33], vals[120], cls[120];
	bool changed = false;
	while (i < g_nrec) {
		Entry &e = g_rec[i];
		char *v; bool drop = true; int val; bool hasRow; unsigned o = 0, oc = 0;
		if (memcmp(e.baby, g, 16) || (only != -1 && !rec_has_class(&e, (short)only))) { i++; continue; }
		v = list_of(pi, e.kind);
		if (!vec_ok(v)) { i++; continue; }
		if (!l_has(baby, v, e.kind, e.concept)) {
			g_st.stale++;
			if (g_env.note) { hex16(g, me); g_env.note("list,%s,list=%s,concept=%d,outcome=stale,note=recorded but not on the list (not saved or an older save): record line removed", me, KIND[e.kind], e.concept); }
			rec_delete(&e); changed = true;
			continue;
		}
		if (e.fed || (g_env.foodFromFeeding && is_food(e.kind))) { i++; continue; }
		g_st.checks++;
		for (j = 0; j < e.nclass; j++) {
			val = row_value(matrix, e.cls[j], &hasRow);
			if (is_fav(e.kind) ? val > 0 : val < 0) drop = false;
			if (o + 24 < sizeof(vals)) o += (unsigned)_snprintf(vals + o, sizeof(vals) - o, "%s%d%s", j ? ";" : "", val, hasRow ? "" : "(none)");
			if (oc + 8 < sizeof(cls)) oc += (unsigned)_snprintf(cls + oc, sizeof(cls) - oc, "%s%d", j ? ";" : "", e.cls[j]);
		}
		if (!drop) { i++; continue; }
		l_remove_all(baby, v, e.kind, e.concept);
		g_st.dropped[e.kind]++;
		if (g_env.note) {
			hex16(g, me);
			g_env.note("list,%s,list=%s,concept=%d,classes=%s,values=%s,why=%s,outcome=dropped", me, KIND[e.kind], e.concept, cls, vals, why);
		}
		rec_delete(&e); changed = true;
	}
	if (changed) rec_persist(baby);
}

struct Ask { void *pers; bool attracted, afraid; };

static void ask_fn(void *ctx, const void *link)
{
	Ask *a = (Ask *)ctx;
	a->attracted = (((FnAsk)g_env.fnIsAttractedTo)(a->pers, 0, link) & 0xFF) != 0;
	a->afraid    = (((FnAsk)g_env.fnIsAfraidOf)(a->pers, 0, link) & 0xFF) != 0;
}

static void note_list(void *baby, void *s, int kind, int concept, short cls, const char *source, const char *outcome)
{
	char me[33], d[160];
	if (!g_env.note) return;
	hex16(guid_of(baby), me);
	if (g_env.describe) g_env.describe(s, d, sizeof(d)); else { d[0] = 0; }
	g_env.note("list,%s,sprite=[%s],list=%s,concept=%d,class=%d,source=%s,outcome=%s", me, d, KIND[kind], concept, cls, source, outcome);
}

static bool add(void *baby, char *pi, void *s, int kind, int concept, short cls, const char *source)
{
	const unsigned char *g = guid_of(baby); char *v = list_of(pi, kind); Entry *e;
	if (!list_usable(v, kind, g)) return false;
	concept = list_form(kind, concept);
	e = rec_find(g, kind, concept);
	if (l_has(baby, v, kind, concept)) {
		if (!e) { g_st.alreadyNotOurs++; note_list(baby, s, kind, concept, cls, source, "already_listed_not_by_memoryz"); return false; }
		if (!rec_add_class(e, cls)) return false;
		g_st.classAdded++; note_list(baby, s, kind, concept, cls, source, "class_recorded");
		return true;
	}
	if (e) rec_delete(e);
	e = rec_new(g, kind, concept, cls);
	if (!e) {
		g_st.recordFull++;
		if (!g_fullLogged && g_env.log) { g_fullLogged = true; g_env.log("learned lists: no room to record another entry (her genome block holds %u bytes of entries, about 24 of one class each, and the table %u in all); that entry is not added to her list (logged once)", (unsigned)LL_ENTRY_BYTES, (unsigned)MAX_ENTRIES); }
		return false;
	}
	if (!l_push(baby, v, kind, concept)) { rec_delete(e); g_st.recordFull++; return false; }
	g_st.added[kind]++;
	note_list(baby, s, kind, concept, cls, source, "added");
	return true;
}

static bool take_off(void *baby, char *pi, void *s, int kind, int concept, short cls, const char *source, bool stockToo)
{
	const unsigned char *g = guid_of(baby); char *v = list_of(pi, kind); Entry *e;
	if (!list_usable(v, kind, g)) return false;
	concept = list_form(kind, concept);
	e = rec_find(g, kind, concept);
	if (e) {
		bool was = l_remove_all(baby, v, kind, concept) > 0;
		rec_delete(e);
		if (was) { g_st.movedOff++; note_list(baby, s, kind, concept, cls, source, "taken_off_by_the_other_list"); }
		else g_st.stale++;
		return true;
	}
	if (stockToo && l_has(baby, v, kind, concept)) {
		l_remove_all(baby, v, kind, concept);
		g_st.stockOverridden++; note_list(baby, s, kind, concept, cls, source, "birth_hate_taken_off_by_a_favorite");
		return true;
	}
	return false;
}

static bool never_hated(int concept)
{
	return concept == g_env.neverHatedFood || (concept_is_pair(concept) && concept_pair_flavor(concept) == concept_kind_flavor(g_env.neverHatedFood));
}

static void consider(void *baby, void *s, const char *source)
{
	int concept, kindFav, kindHate; short cls; void *pers, *matrix; char *pi; Ask a; bool changed = false, food;
	if (!s || s == baby || (g_env.emptyCell && s == *g_env.emptyCell) || (g_env.cursorCell && s == *g_env.cursorCell) ||
	    (((FnBool)(*(void ***)s)[g_env.vslotIsBaby])(s, 0) & 0xFF) ||
	    (((FnIsPet)(*(void ***)s)[g_env.vslotIsPet])(s, 0, s) & 0xFF)) { g_st.notListable++; return; }
	concept = (int)(INT_PTR)((FnThis)(*(void ***)s)[g_env.vslotConcept])(s, 0);
	if (concept_is_toy(concept))       { kindFav = LK_FAV_TOY;  kindHate = LK_HATE_TOY;  food = false; }
	else if (concept_is_food_kind(concept)) { kindFav = LK_FAV_FOOD; kindHate = LK_HATE_FOOD; food = true; concept = concept_food_upgrade(concept); }
	else { g_st.outOfRange++; return; }
	cls = (short)(unsigned short)(UINT_PTR)((FnThis)(*(void ***)s)[g_env.vslotClassId])(s, 0);
	pers = ((FnThis)(*(void ***)baby)[g_env.vslotGetPersonality])(baby, 0);
	if (!pers) { g_st.noPersonality++; return; }
	pi = AT(baby, g_env.offPetzInfo, char *);
	if (!pi) { g_st.noPetzInfo++; return; }
	if (sync_baby(baby) != SY_OK) { g_st.noStore++; return; }
	a.pers = pers; a.attracted = a.afraid = false;
	if (food && g_env.foodFromFeeding) {
		g_st.foodFromPlay++;
	} else {
		if (!g_env.withLink(s, ask_fn, &a)) { g_st.noLink++; return; }
		g_st.tested++;
	}
	if (food && g_env.foodFromFeeding) {
	} else if (a.attracted) {
		g_st.attracted++;
		if (!g_env.favorites) g_st.favoritesOff++;
		else {
			changed = add(baby, pi, s, kindFav, concept, cls, source);
			changed = take_off(baby, pi, s, kindHate, concept, cls, source, food && g_env.overridesStock) || changed;
		}
	} else if (a.afraid) {
		g_st.afraid++;
		if (!g_env.hates) g_st.hatesOff++;
		else if (food && never_hated(concept)) { g_st.milkGuard++; note_list(baby, s, kindHate, concept, cls, source, "never_milk"); }
		else {
			changed = add(baby, pi, s, kindHate, concept, cls, source);
			changed = take_off(baby, pi, s, kindFav, concept, cls, source, false) || changed;
		}
	} else g_st.neither++;
	if (changed) rec_persist(baby);
	if (g_fadeOn) {
		matrix = ((FnThis)g_env.fnGetMatrix)(pers, 0);
		if (matrix) recheck(baby, pi, matrix, cls, "reinforced");
	}
}

void lists_reinforced(void *baby, void *s1, void *s2, unsigned, unsigned, const char *source)
{
	unsigned code = 0;
	g_st.calls++;
	if (!g_installed || !g_addOn || !baby) return;
	__try {
		if (s1) consider(baby, s1, source ? source : "learned");
		if (s2 && s2 != s1) consider(baby, s2, source ? source : "learned");
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_addOn = false; g_st.learnFaults++;
		if (g_env.log) g_env.log("learned lists: exception 0x%08X after a reinforcement; adding to the lists is OFF for the rest of this session (learning itself carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=lists_add,code=%08X,note=nothing is added to the lists this session", code);
	}
}

void lists_interval(void *baby, unsigned intervalNo)
{
	unsigned code = 0; void *pers, *matrix; char *pi;
	g_st.intervals++;
	if (!g_installed || !g_fadeOn || !baby || !intervalNo) return;
	__try {
		if (sync_baby(baby) != SY_OK) { g_st.noStore++; return; }
		pers = ((FnThis)(*(void ***)baby)[g_env.vslotGetPersonality])(baby, 0);
		pi = AT(baby, g_env.offPetzInfo, char *);
		if (pers && pi && (matrix = ((FnThis)g_env.fnGetMatrix)(pers, 0)) != NULL) recheck(baby, pi, matrix, -1, "relaxed");
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_fadeOn = false; g_st.fadeFaults++;
		if (g_env.log) g_env.log("learned lists: exception 0x%08X checking the lists; dropping at the fade line is OFF for the rest of this session (forgetting carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=lists_fade,code=%08X,note=list entries are not dropped this session", code);
	}
}

static const int FOODKIND[2] = { LK_FAV_FOOD, LK_HATE_FOOD };

static void note_food(void *baby, int kind, int concept, int value, int inborn, bool hasInborn, const char *why, const char *outcome)
{
	char me[33], ib[16];
	if (!g_env.note) return;
	hex16(guid_of(baby), me);
	if (hasInborn) _snprintf(ib, sizeof(ib), "%d", inborn); else _snprintf(ib, sizeof(ib), "none");
	ib[sizeof(ib) - 1] = 0;
	g_env.note("list,%s,list=%s,concept=%d,value=%d,inborn=%s,source=%s,outcome=%s", me, KIND[kind], concept, value, ib, why, outcome);
}

static bool add_fed(void *baby, char *pi, int kind, int concept, int value, int inborn, const char *why, bool fed)
{
	const unsigned char *g = guid_of(baby); char *v = list_of(pi, kind); Entry *e;
	concept = list_form(kind, concept);
	e = rec_find(g, kind, concept);
	if (l_has(baby, v, kind, concept)) {
		if (e && e->fed) return false;
		if (fed) {
			g_st.fedAlready++;
			note_food(baby, kind, concept, value, inborn, true, why, e ? "already_listed_by_memoryz_from_rows" : "already_listed_not_by_memoryz");
		}
		return false;
	}
	if (e) rec_delete(e);
	e = rec_new_fed(g, kind, concept);
	if (!e) {
		g_st.recordFull++;
		if (!g_fullLogged && g_env.log) { g_fullLogged = true; g_env.log("learned lists: no room to record another entry (her genome block holds %u bytes of entries, about 24 of one class each, and the table %u in all); that entry is not added to her list (logged once)", (unsigned)LL_ENTRY_BYTES, (unsigned)MAX_ENTRIES); }
		return false;
	}
	if (!l_push(baby, v, kind, concept)) { rec_delete(e); g_st.recordFull++; return false; }
	g_st.fedAdded[kind == LK_FAV_FOOD ? 0 : 1]++;
	note_food(baby, kind, concept, value, inborn, true, why, "added");
	return true;
}

static void food_inner(void *baby, void *s, int concept, int value, int inborn, bool hasInborn, const char *why)
{
	const unsigned char *g = guid_of(baby); char *pi; Entry *e; unsigned i; bool changed = false;
	bool fed = !strcmp(why, "fed"), fav = value > g_env.likeLine, hate = value < -g_env.likeLine;
	if (!concept_is_food(concept)) return;
	if (!(fs_live() && fs_stock(LK_FAV_FOOD, concept))) concept = concept_food_upgrade(concept);
	pi = AT(baby, g_env.offPetzInfo, char *);
	if (!pi) { g_st.noPetzInfo++; return; }
	if (sync_baby(baby) != SY_OK) { g_st.noStore++; return; }
	if (!list_usable(list_of(pi, LK_FAV_FOOD), LK_FAV_FOOD, g) || !list_usable(list_of(pi, LK_HATE_FOOD), LK_HATE_FOOD, g)) return;

	for (i = 0; i < 2; i++) {
		int k = FOODKIND[i]; char *v = list_of(pi, k);
		e = rec_find(g, k, concept);
		if (!e || !e->fed) continue;
		if (!l_has(baby, v, k, concept)) {
			g_st.fedStale++; note_food(baby, k, concept, value, inborn, hasInborn, why, "stale");
			rec_delete(e); changed = true; continue;
		}
		if (!g_fadeOn || (k == LK_FAV_FOOD ? value > 0 : value < 0)) continue;
		l_remove_all(baby, v, k, concept);
		g_st.fedDropped[i]++; note_food(baby, k, concept, value, inborn, hasInborn, why, "dropped");
		rec_delete(e); changed = true;
	}

	if (g_addOn && (fav || hate)) {
		if (!hasInborn) {
			if (fed) { g_st.foodNoInborn++; note_food(baby, fav ? LK_FAV_FOOD : LK_HATE_FOOD, concept, value, inborn, false, why, "no_inborn_left_as_is"); }
		} else if (fav && inborn + value > g_env.attitudeLine) {
			if (!g_env.favorites) g_st.favoritesOff++;
			else {
				changed = add_fed(baby, pi, LK_FAV_FOOD, concept, value, inborn, why, fed) || changed;
				changed = take_off(baby, pi, s, LK_HATE_FOOD, concept, -1, why, g_env.overridesStock) || changed;
			}
		} else if (hate && inborn + value < g_env.attitudeLine) {
			if (!g_env.hates) g_st.hatesOff++;
			else if (never_hated(concept)) {
				if (fed) { g_st.foodMilkGuard++; note_food(baby, LK_HATE_FOOD, concept, value, inborn, true, why, "never_milk"); }
			} else {
				changed = add_fed(baby, pi, LK_HATE_FOOD, concept, value, inborn, why, fed) || changed;
				changed = take_off(baby, pi, s, LK_FAV_FOOD, concept, -1, why, false) || changed;
			}
		}
	}
	if (changed) rec_persist(baby);
}

void lists_food(void *baby, void *sprite, int concept, int value, int inborn, bool hasInborn, const char *why)
{
	unsigned code = 0;
	g_st.foodCalls++;
	if (!g_installed || !g_foodOn || !baby || (!g_addOn && !g_fadeOn)) return;
	__try { food_inner(baby, sprite, concept, value, inborn, hasInborn, why ? why : "fed"); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_foodOn = false; g_st.foodFaults++;
		if (g_env.log) g_env.log("learned lists: exception 0x%08X listing a food from the food memory; food lists from feeding are OFF for the rest of this session (the food memory and learning carry on)", code);
		if (g_env.note) g_env.note("fault,,piece=lists_food,code=%08X,note=no food is listed or dropped from feeding this session", code);
	}
}

bool lists_food_live(void) { return g_installed && g_foodOn && (g_addOn || g_fadeOn); }

static bool convert_kinds(void *baby, const unsigned char *g)
{
	char *pi = AT(baby, g_env.offPetzInfo, char *); unsigned i, k; bool recChanged = false;
	if (!concept_pairs_on() || !pi || fs_live()) return false;
	for (k = 0; k < 2; k++) {
		int kind = k ? LK_HATE_FOOD : LK_FAV_FOOD; char *v = list_of(pi, kind); int *d, n, j, o = 0;
		if (!vec_ok(v)) continue;
		d = AT(v, g_env.offData, int *); n = AT(v, g_env.offCount, int);
		for (j = 0; j < n; j++) {
			int c = d[j], up = concept_food_upgrade(c), m; bool dup = false;
			if (up != c) {
				g_st.kindsConverted++;
				if (kind == LK_HATE_FOOD && never_hated(up)) { g_st.kindsDropped++; continue; }
			}
			for (m = 0; m < o; m++) if (d[m] == up) dup = true;
			if (dup) continue;
			d[o++] = up;
		}
		AT(v, g_env.offCount, int) = o;
	}
	for (i = 0; i < g_nrec; ) {
		Entry *e = &g_rec[i]; int up;
		if (memcmp(e->baby, g, 16) || !is_food(e->kind) || (up = concept_food_upgrade(e->concept)) == e->concept) { i++; continue; }
		recChanged = true;
		if (rec_find(g, e->kind, up) || (e->kind == LK_HATE_FOOD && never_hated(up))) { rec_delete(e); continue; }
		e->concept = up; i++;
	}
	return recChanged;
}

static void tick_inner(void *baby)
{
	const unsigned char *g = guid_of(baby); Sy sy; unsigned i; bool conv;
	for (i = 0; i < g_nseen; i++) if (!memcmp(g_seen[i], g, 16)) return;
	sy = sync_baby(baby);
	if (sy == SY_UNREADY) return;
	if (g_nseen < MAX_SEEN) memcpy(g_seen[g_nseen++], g, 16);
	conv = sy == SY_OK && convert_kinds(baby, g);
	if (sy == SY_OK && (rows_legacy(g) || conv)) rec_persist(baby);
}

void lists_tick(void *baby)
{
	unsigned code = 0;
	if (!g_installed || !baby) return;
	__try { tick_inner(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_addOn = g_fadeOn = g_foodOn = false; g_st.tickFaults++;
		if (g_env.log) g_env.log("learned lists: exception 0x%08X reading a baby's genome; adding to and dropping from the lists are OFF for the rest of this session (learning itself carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=lists_tick,code=%08X,note=nothing is added to or dropped from the lists this session", code);
	}
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool lists_install(const ListsEnv &env, char *why, unsigned cap)
{
	unsigned k;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.favorites && !env.hates && !env.fade) return refuse(why, cap, "no part is switched on");
	if (!env.fnIsAttractedTo || !env.fnIsAfraidOf || !env.fnGetMatrix || !env.fnSpriteIdCtor || !env.fnLookUpKey || !env.fnReserve || !env.withLink)
		return refuse(why, cap, "an engine function (IsAttractedTo, IsAfraidOf, GetMatrix, SpriteIdentifier, LookUpSpriteKey, the reserve routine) or the link builder is missing");
	if (!env.vslotIsBaby || !env.vslotIsPet || !env.vslotConcept || !env.vslotClassId || !env.vslotGetPersonality)
		return refuse(why, cap, "a called slot is missing");
	if (!env.offGuid || !env.offPetzInfo || !env.keySize || !env.offMatrixValues || !env.spriteIdSize || env.spriteIdSize > 32)
		return refuse(why, cap, "a layout is missing");
	if (!env.spanRead || !env.spanWrite) return refuse(why, cap, "the genome access (tastestore.h's span read and write) is missing: the record lives in the baby's genome");
	if (env.toyFirst < 1 || env.toyLast > 255 || env.foodFirst < 1 || env.foodLast > 255) return refuse(why, cap, "a concept range does not fit the one byte the genome block gives a concept");
	for (k = 0; k < LK_COUNT; k++) if (!env.offList[k]) return refuse(why, cap, "a list's offset is missing");
	if (!(env.toyFirst <= env.toyLast && env.foodFirst <= env.foodLast && (env.toyLast < env.foodFirst || env.foodLast < env.toyFirst)))
		return refuse(why, cap, "the toy and food ranges are empty or overlap");
	if (env.ourFoodFirst && (env.ourFoodFirst <= env.foodLast || env.ourFoodFirst <= env.toyLast || env.ourFoodLast < env.ourFoodFirst || env.ourFoodLast > 255)) return refuse(why, cap, "the food kinds of ours are not a range above the engine's toys and foods");
	if (env.neverHatedFood < env.foodFirst || env.neverHatedFood > env.foodLast) return refuse(why, cap, "the never-hated food is not a food");
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed (conceptclass.h): it says which concepts are toys and which are foods");
	if (!concept_range_is(CC_TOY, env.toyFirst, env.toyLast) || !concept_range_is(CC_FOOD_KIND, env.foodFirst, env.foodLast))
		return refuse(why, cap, "the concept classifier does not agree that the toy range is all toys and the food range all food kinds");
	if (env.foodFromFeeding && (env.likeLine < 1 || env.attitudeLine < 1 || env.attitudeLine > 99))
		return refuse(why, cap, "food from feeding: the like line must be at least 1 and the attitude line 1 to 99");

	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_nrec = 0;
	g_oddLogged = g_fullLogged = g_writeLogged = g_accessLogged = false;
	memset(g_seen, 0, sizeof(g_seen)); g_nseen = 0; memset(g_other, 0, sizeof(g_other)); g_nother = 0;
	legacy_load();
	g_addOn = env.favorites || env.hates; g_fadeOn = env.fade; g_foodOn = env.foodFromFeeding;
	g_installed = true;
	return true;
}

void lists_state(bool *adding, bool *fading)
{
	if (adding) *adding = g_installed && g_addOn;
	if (fading) *fading = g_installed && g_fadeOn;
}

void lists_stats(ListsStats *out) { *out = g_st; }

unsigned lists_record_count(void) { return g_nrec; }

void lists_remove(void)
{
	g_installed = false; g_addOn = g_fadeOn = g_foodOn = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_nrec = 0;
	memset(g_seen, 0, sizeof(g_seen)); g_nseen = 0; memset(g_other, 0, sizeof(g_other)); g_nother = 0;
}
