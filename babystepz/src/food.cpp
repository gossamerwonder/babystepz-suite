#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "food.h"
#include "conceptclass.h"

#define MAX_FOODS 1024
#define MAX_SEEN  256
#define MAX_OTHER 16

struct Food { unsigned char baby[16]; int concept, value, inborn; unsigned char hasInborn, legacy; };

static FoodEnv   g_env;
static FoodStats g_st;
static bool      g_installed, g_on;
static Food      g_food[MAX_FOODS];
static unsigned  g_n;
static bool      g_fullLogged, g_writeLogged, g_accessLogged;
static unsigned char g_seen[MAX_SEEN][16];  static unsigned g_nseen;
static unsigned char g_other[MAX_OTHER][16]; static unsigned g_nother;

typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef unsigned (__fastcall *FnBool)(void *self, void *edx);
typedef unsigned (__fastcall *FnIsPet)(void *self, void *edx, void *sprite);
typedef int   (__fastcall *FnStrength)(void *pers, void *edx, unsigned positive, unsigned small_);
typedef void *(__fastcall *FnSdCtor)(void *sd, void *edx, const void *link);
typedef int   (__fastcall *FnSimilarity)(const void *self, void *edx, const void *other);

static void hex16(const unsigned char *g, char *out)
{
	static const char D[] = "0123456789abcdef"; unsigned i;
	for (i = 0; i < 16; i++) { out[2 * i] = D[g[i] >> 4]; out[2 * i + 1] = D[g[i] & 15]; }
	out[32] = 0;
}

static const unsigned char *guid_of(const void *s) { return (const unsigned char *)s + g_env.offGuid; }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static unsigned get16(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
static void put32(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static unsigned get32(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }

static_assert(FD_FOODS == FD_STOCK_FOODS + 2 && FD_OURS_AT + 2 == FD_OURS2_AT && FD_OURS2_AT + 2 == FD_HASH_AT, "the block holds the engine's nine foods and two of ours, the two in the four bytes before the hash");
static unsigned value_at(unsigned i)  { return i < FD_STOCK_FOODS ? 10 + i : i == FD_STOCK_FOODS ? FD_OURS_AT : FD_OURS2_AT; }
static unsigned inborn_at(unsigned i) { return i < FD_STOCK_FOODS ? 10 + FD_STOCK_FOODS + i : i == FD_STOCK_FOODS ? FD_OURS_AT + 1 : FD_OURS2_AT + 1; }

void fd_encode(const FoodBlock &b, unsigned char out[FD_BLOCK_BYTES])
{
	unsigned i, present = b.present & ((1u << FD_FOODS) - 1), known = b.inbornKnown & present;
	memset(out, 0, FD_BLOCK_BYTES);
	out[0] = 'M'; out[1] = 'z'; out[2] = 'F'; out[3] = 'd';
	out[4] = present >> (FD_STOCK_FOODS + 1) ? FD_FORMAT_OURS2 : present >> FD_STOCK_FOODS ? FD_FORMAT_OURS : FD_FORMAT;
	put16(out + 6, present); put16(out + 8, known);
	for (i = 0; i < FD_FOODS; i++) {
		if (present >> i & 1) out[value_at(i)]  = (unsigned char)(signed char)clampi(b.value[i], -100, 100);
		if (known >> i & 1)   out[inborn_at(i)] = (unsigned char)(signed char)clampi(b.inborn[i], -100, 100);
	}
	put32(out + FD_HASH_AT, ts_fnv32(out, FD_HASH_AT));
}

FdState fd_decode(const unsigned char in[FD_BLOCK_BYTES], FoodBlock *out)
{
	unsigned i, present, known, foods; FoodBlock b;
	if (in[0] != 'M' || in[1] != 'z' || in[2] != 'F' || in[3] != 'd') return FD_ABSENT;
	if ((in[4] != FD_FORMAT && in[4] != FD_FORMAT_OURS && in[4] != FD_FORMAT_OURS2) || in[5]) return FD_DAMAGED;
	foods = in[4] == FD_FORMAT ? FD_STOCK_FOODS : in[4] == FD_FORMAT_OURS ? FD_STOCK_FOODS + 1 : FD_FOODS;
	present = get16(in + 6); known = get16(in + 8);
	if (present >> foods || (known & ~present)) return FD_DAMAGED;
	if (in[4] == FD_FORMAT_OURS && !(present >> FD_STOCK_FOODS)) return FD_DAMAGED;
	if (in[4] == FD_FORMAT_OURS2 && !(present >> (FD_STOCK_FOODS + 1))) return FD_DAMAGED;
	for (i = in[4] == FD_FORMAT ? FD_OURS_AT : in[4] == FD_FORMAT_OURS ? FD_OURS2_AT : FD_HASH_AT; i < FD_HASH_AT; i++) if (in[i]) return FD_DAMAGED;
	if (get32(in + FD_HASH_AT) != ts_fnv32(in, FD_HASH_AT)) return FD_DAMAGED;
	memset(&b, 0, sizeof(b));
	b.present = (unsigned short)present; b.inbornKnown = (unsigned short)known;
	for (i = 0; i < foods; i++) {
		int v = (signed char)in[value_at(i)], w = (signed char)in[inborn_at(i)];
		if (v < -100 || v > 100 || w < -100 || w > 100) return FD_DAMAGED;
		if (!(present >> i & 1) && v) return FD_DAMAGED;
		if (!(known >> i & 1) && w) return FD_DAMAGED;
		b.value[i] = (signed char)v; b.inborn[i] = (signed char)w;
	}
	*out = b;
	return FD_PRESENT;
}

static Food *find(const unsigned char *baby, int concept)
{
	unsigned i;
	for (i = 0; i < g_n; i++) if (g_food[i].concept == concept && !memcmp(g_food[i].baby, baby, 16)) return &g_food[i];
	return NULL;
}

static Food *add(const unsigned char *baby, int concept)
{
	Food *f;
	if (g_n >= MAX_FOODS) return NULL;
	f = &g_food[g_n++];
	memset(f, 0, sizeof(*f));
	memcpy(f->baby, baby, 16); f->concept = concept;
	return f;
}

static void del(Food *f)
{
	unsigned i = (unsigned)(f - g_food);
	if (i >= g_n) return;
	g_food[i] = g_food[--g_n];
	memset(&g_food[g_n], 0, sizeof(g_food[0]));
}

static int food_at(int concept)
{
	if (concept >= g_env.foodFirst && concept <= g_env.foodLast) return concept - g_env.foodFirst;
	if (g_env.ourFood && concept == g_env.ourFood) return FD_STOCK_FOODS;
	if (g_env.ourFood2 && concept == g_env.ourFood2) return FD_STOCK_FOODS + 1;
	return -1;
}
static int food_of(int idx)     { return idx < FD_STOCK_FOODS ? g_env.foodFirst + idx : idx == FD_STOCK_FOODS ? g_env.ourFood : g_env.ourFood2; }
static bool in_food_range(int concept) { return food_at(concept) >= 0; }

static void gather(const unsigned char *g, FoodBlock *b)
{
	unsigned i;
	memset(b, 0, sizeof(*b));
	for (i = 0; i < g_n; i++) {
		const Food &f = g_food[i]; int idx = food_at(f.concept);
		if (memcmp(f.baby, g, 16) || idx < 0) continue;
		b->present |= (unsigned short)(1u << idx);
		b->value[idx] = (signed char)clampi(f.value, -100, 100);
		if (f.hasInborn) { b->inbornKnown |= (unsigned short)(1u << idx); b->inborn[idx] = (signed char)clampi(f.inborn, -100, 100); }
	}
}

static void scatter(const unsigned char *g, const FoodBlock &b)
{
	int idx;
	for (idx = 0; idx < FD_FOODS; idx++) {
		int concept = food_of(idx); Food *f = concept ? find(g, concept) : NULL;
		if (!concept) continue;
		if (b.present >> idx & 1) {
			if (!f) f = add(g, concept);
			if (!f) {
				g_st.full++;
				if (!g_fullLogged && g_env.log) { g_fullLogged = true; g_env.log("food memory: full (%u values); a new baby or food is not recorded this session (logged once)", (unsigned)MAX_FOODS); }
				continue;
			}
			f->value = b.value[idx]; f->legacy = 0;
			f->hasInborn = (b.inbornKnown >> idx & 1) ? 1 : 0;
			f->inborn = f->hasInborn ? b.inborn[idx] : 0;
		} else if (f) del(f);
	}
}

static unsigned rows_legacy(const unsigned char *g)
{
	unsigned i, n = 0;
	for (i = 0; i < g_n; i++) if (g_food[i].legacy && !memcmp(g_food[i].baby, g, 16)) n++;
	return n;
}

static unsigned legacy_babies(void)
{
	unsigned i, j, n = 0;
	for (i = 0; i < g_n; i++) {
		bool first = g_food[i].legacy != 0;
		for (j = 0; first && j < i; j++) if (g_food[j].legacy && !memcmp(g_food[j].baby, g_food[i].baby, 16)) first = false;
		if (first) n++;
	}
	return n;
}

enum Sy { SY_OK = 0, SY_UNREADY, SY_NOTUSABLE };

static Sy left_alone(const unsigned char *g, const char *why)
{
	unsigned i; char me[33];
	for (i = 0; i < g_nother; i++) if (!memcmp(g_other[i], g, 16)) return SY_NOTUSABLE;
	if (g_nother >= MAX_OTHER) return SY_NOTUSABLE;
	memcpy(g_other[g_nother++], g, 16);
	g_st.other++;
	if (g_env.log) {
		hex16(g, me);
		g_env.log("food memory: baby %s left alone: alleles %d..%d of her looks chromosome %s; they are never overwritten, and she learns no food memory this session (logged once for her)",
		          me, FD_FIRST_ALLELE, FD_FIRST_ALLELE + FD_ALLELES - 1, why);
	}
	return SY_NOTUSABLE;
}

static Sy sync_baby(void *baby)
{
	unsigned char cur[FD_BLOCK_BYTES]; bool fl = false; TaSpan r; FoodBlock b; FdState s; const unsigned char *g = guid_of(baby);
	memset(cur, 0, sizeof(cur));
	r = g_env.spanRead(baby, FD_FIRST_ALLELE, FD_ALLELES, cur, &fl);
	if (r == SPAN_UNREADY) { g_st.unready++; return SY_UNREADY; }
	if (r == SPAN_FAIL) {
		g_st.noAccess++;
		if (!g_accessLogged && g_env.log) { g_accessLogged = true; g_env.log("food memory: a baby's genome could not be read (the genome access is off, or her genome is not the shape the pins describe); nothing is kept for her (logged once)"); }
		return SY_NOTUSABLE;
	}
	if (r == SPAN_STOCK) return SY_OK;
	if (!fl) return left_alone(g, "hold changed flags: somebody else's data");
	s = fd_decode(cur, &b);
	if (s != FD_PRESENT) return left_alone(g, s == FD_DAMAGED ? "hold a food block that does not check out (format, masks, padding, hash or a value)" : "hold neither stock values nor a Memoryz food block: somebody else's data");
	scatter(g, b);
	g_st.fromGenome++;
	return SY_OK;
}

static void write_failed(const unsigned char *g, const char *why)
{
	char me[33];
	g_st.writeFails++;
	if (!g_writeLogged && g_env.log) {
		g_writeLogged = true; hex16(g, me);
		g_env.log("food memory: could not write baby %s's block (%s); what was learned since stays in memory for this session only (logged once)", me, why);
	}
}

static void persist(void *baby)
{
	const unsigned char *g = guid_of(baby); unsigned char cur[FD_BLOCK_BYTES], enc[FD_BLOCK_BYTES]; bool fl = false; TaSpan r;
	FoodBlock b, old; unsigned moved, before = 0, i; char me[33];
	memset(cur, 0, sizeof(cur));
	gather(g, &b);
	r = g_env.spanRead(baby, FD_FIRST_ALLELE, FD_ALLELES, cur, &fl);
	if (r == SPAN_STOCK) { if (!b.present) return; }
	else if (r == SPAN_DATA) { if (!fl || fd_decode(cur, &old) != FD_PRESENT) { write_failed(g, "her alleles hold somebody else's data or a block that does not check out"); return; } }
	else { write_failed(g, r == SPAN_UNREADY ? "her genome is not there yet" : "her genome could not be read"); return; }
	fd_encode(b, enc);
	if (r == SPAN_DATA && !memcmp(cur, enc, FD_BLOCK_BYTES)) return;
	moved = rows_legacy(g);
	if (moved) before = legacy_babies();
	if (!g_env.spanWrite(baby, FD_FIRST_ALLELE, FD_ALLELES, cur, enc)) { write_failed(g, "her alleles changed under us, or the write did not read back"); return; }
	g_st.writes++;
	if (!moved) return;
	for (i = 0; i < g_n; i++) if (!memcmp(g_food[i].baby, g, 16)) g_food[i].legacy = 0;
	g_st.migrated++; g_st.migratedValues += moved;
	if (g_env.log) {
		hex16(g, me);
		g_env.log("food memory: baby %s: %u food values from the old food_memory.txt moved into her genome (alleles %d..%d); the game keeps them with her save from now on",
		          me, moved, FD_FIRST_ALLELE, FD_FIRST_ALLELE + FD_ALLELES - 1);
		if (before == 1) g_env.log("food memory: every baby in the old food_memory.txt now has her values in her genome; once the game has saved them (it does on exit) the file can be deleted");
	}
}

static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static bool parse(char *s)
{
	unsigned char g[16]; char *p, *end; long concept, value, inborn = 0; bool has = false; unsigned i; Food *f;
	for (i = 0; i < 16; i++) {
		int hi = hexval(s[2 * i]), lo = hexval(s[2 * i + 1]);
		if (hi < 0 || lo < 0) return false;
		g[i] = (unsigned char)(hi << 4 | lo);
	}
	p = s + 32;
	if (*p != ' ') return false;
	concept = strtol(p + 1, &end, 10);
	if (end == p + 1 || *end != ' ' || !concept_is_food_kind(concept) || !in_food_range((int)concept)) return false;
	p = end + 1;
	value = strtol(p, &end, 10);
	if (end == p || *end != ' ' || value < -100 || value > 100) return false;
	p = end + 1;
	if (*p == '-' && (p[1] == 0 || p[1] == ' ' || p[1] == '\t')) p++;
	else {
		inborn = strtol(p, &end, 10);
		if (end == p || inborn < -1000 || inborn > 1000) return false;
		has = true; p = end;
	}
	while (*p == ' ' || *p == '\t') p++;
	if (*p) return false;
	if (find(g, (int)concept)) return true;
	f = add(g, (int)concept);
	if (!f) return false;
	f->value = (int)value; f->inborn = clampi((int)inborn, -100, 100); f->hasInborn = has ? 1 : 0; f->legacy = 1;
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
			g_env.log("food memory: the old file %s could not be opened (%lu); its values, if any, are not moved into the babies' genomes", g_env.legacyPath, err);
		return;
	}
	size = GetFileSize(h, NULL);
	if (size == INVALID_FILE_SIZE || size > 4u << 20) { CloseHandle(h); if (g_env.log) g_env.log("food memory: the old file %s is not a file under 4 MB; ignored", g_env.legacyPath); return; }
	buf = (char *)HeapAlloc(GetProcessHeap(), 0, size + 1);
	if (!buf) { CloseHandle(h); return; }
	if (size && (!ReadFile(h, buf, size, &rd, NULL) || rd != size)) {
		err = GetLastError(); CloseHandle(h); HeapFree(GetProcessHeap(), 0, buf);
		if (g_env.log) g_env.log("food memory: the old file %s could not be read (%lu); ignored", g_env.legacyPath, err);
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
		if (parse(line)) g_st.loaded++; else g_st.badLines++;
	}
	HeapFree(GetProcessHeap(), 0, buf);
	if (g_st.loaded && g_env.log)
		g_env.log("food memory: the old file %s holds %u values for %u babies (%u lines not understood); each baby's are written into her genome the first time she is seen with none there, "
		          "and the file is never written again", g_env.legacyPath, g_st.loaded, legacy_babies(), g_st.badLines);
}

struct InbornCtx { void *pers; int value; bool ok; };

static void inborn_fn(void *ctx, const void *link)
{
	__declspec(align(8)) unsigned char sd[0x40];
	InbornCtx *c = (InbornCtx *)ctx; const void *att;
	((FnSdCtor)g_env.fnSdCtor)(sd, 0, link);
	__try {
		att = ((FnThis)g_env.fnGetSpriteAttitudes)(c->pers, 0);
		if (att) { c->value = ((FnSimilarity)g_env.fnSimilarity)(att, 0, sd); c->ok = true; }
	}
	__finally { ((FnThis)g_env.fnSdDtor)(sd, 0); }
}

static bool read_inborn(void *pers, void *sprite, int *out)
{
	InbornCtx c;
	if (!sprite || (g_env.emptyCell && sprite == *g_env.emptyCell) ||
	    (((FnIsPet)(*(void ***)sprite)[g_env.vslotIsPet])(sprite, 0, sprite) & 0xFF) ||
	    (((FnBool)(*(void ***)sprite)[g_env.vslotIsBaby])(sprite, 0) & 0xFF)) {
		g_st.inbornNeutral++; *out = g_env.neutral; return true;
	}
	c.pers = pers; c.value = 0; c.ok = false;
	if (!g_env.withLink(sprite, inborn_fn, &c) || !c.ok) return false;
	*out = c.value;
	return true;
}

static bool fed_inner(void *baby, void *pers, void *sprite, int concept, unsigned positive, unsigned small_, bool emotion,
                      bool readInborn, int *value, int *inborn, bool *hasInborn)
{
	const unsigned char *g = guid_of(baby); Food *f; int step, v, x = 0; bool readNow, got = false; char me[33]; Sy sy;
	if (!concept_is_food_kind(concept) || !in_food_range(concept)) { g_st.notFood++; return false; }
	sy = sync_baby(baby);
	if (sy != SY_OK) { g_st.noStore++; return false; }
	f = find(g, concept);
	if (!f && g_n >= MAX_FOODS) {
		g_st.full++;
		if (!g_fullLogged && g_env.log) { g_fullLogged = true; g_env.log("food memory: full (%u values); a new baby or food is not recorded this session (logged once)", (unsigned)MAX_FOODS); }
		return false;
	}
	readNow = readInborn || !f || !f->hasInborn;
	if (readNow) got = read_inborn(pers, sprite, &x);
	step = ((FnStrength)g_env.fnStrength)(pers, 0, positive ? 1u : 0u, small_ ? 1u : 0u);
	if (!f) f = add(g, concept);
	v = f->value + step;
	if (v > 100) v = 100;
	if (v < -100) v = -100;
	if (v == f->value) g_st.atLimit++;
	f->value = v;
	g_st.fed++;
	if (positive) g_st.likes++; else g_st.dislikes++;
	if (emotion) { g_st.emotions++; if (small_) g_st.emotionsSmall++; }
	if (g_env.onStep) g_env.onStep(baby, sprite, concept, step, emotion ? "emotion" : "fed");
	if (got) { f->inborn = clampi(x, -100, 100); f->hasInborn = 1; g_st.inbornRead++; }
	else if (f->hasInborn) g_st.inbornKept++;
	else g_st.inbornNone++;
	persist(baby);
	*value = f->value; *inborn = f->inborn; *hasInborn = f->hasInborn != 0;
	if (g_env.note) {
		hex16(g, me);
		if (f->hasInborn) g_env.note("food,%s,food=%d,step=%d,value=%d,inborn=%d,from=%s", me, concept, step, f->value, f->inborn, emotion ? "emotion" : "fed");
		else              g_env.note("food,%s,food=%d,step=%d,value=%d,inborn=none,from=%s", me, concept, step, f->value, emotion ? "emotion" : "fed");
	}
	if (g_env.onChanged) g_env.onChanged(baby, sprite, concept, f->value, f->inborn, f->hasInborn != 0, "fed");
	return true;
}

static bool fed_guarded(void *baby, void *pers, void *sprite, int concept, unsigned positive, unsigned small_, bool emotion,
                        bool readInborn, int *value, int *inborn, bool *hasInborn)
{
	unsigned code = 0; bool ok = false;
	if (!g_installed || !g_on || !baby || !pers || !sprite) { g_st.off++; return false; }
	__try { ok = fed_inner(baby, pers, sprite, concept, positive, small_, emotion, readInborn, value, inborn, hasInborn); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_on = false; g_st.fedFaults++; ok = false;
		if (g_env.log) g_env.log("food memory: exception 0x%08X recording a feeding; the food memory is OFF for the rest of this session (feeding then teaches nothing; learning carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=food_memory,code=%08X,note=the food memory is off for this session", code);
	}
	return ok;
}

bool food_fed(void *baby, void *pers, void *sprite, int concept, unsigned positive, bool readInborn,
              int *value, int *inborn, bool *hasInborn)
{
	return fed_guarded(baby, pers, sprite, concept, positive, 0u, false, readInborn, value, inborn, hasInborn);
}

bool food_felt(void *baby, void *pers, void *sprite, int concept, unsigned positive, unsigned small_, bool readInborn,
               int *value, int *inborn, bool *hasInborn)
{
	return fed_guarded(baby, pers, sprite, concept, positive, small_, true, readInborn, value, inborn, hasInborn);
}

static void relax_inner(void *baby, unsigned intervalNo)
{
	const unsigned char *g = guid_of(baby); unsigned i; int eased = 0, faded = 0, strong = 0; char me[33];
	bool ord = g_env.likeFade && g_env.likeFadeRatio && intervalNo % g_env.likeFadeRatio == 0;
	bool str = g_env.likeFade && g_env.likeFadeRatio && g_env.strongLikeRatio && intervalNo % (g_env.likeFadeRatio * g_env.strongLikeRatio) == 0;
	bool changed = false;
	if (sync_baby(baby) != SY_OK) { g_st.noStore++; return; }
	for (i = 0; i < g_n; i++) {
		Food &f = g_food[i];
		if (memcmp(f.baby, g, 16)) continue;
		if (f.value < 0)                                    { f.value++; eased++; }
		else if (f.value > 0 && f.value < g_env.strongLine) { if (!ord) continue; f.value--; faded++; }
		else if (f.value >= g_env.strongLine)               { if (!str) continue; f.value--; strong++; }
		else continue;
		changed = true;
	}
	if (!changed) return;
	g_st.eased += eased; g_st.faded += faded; g_st.strongFaded += strong;
	persist(baby);
	if (g_env.note) { hex16(g, me); g_env.note("food_relax,%s,interval_no=%u,eased=%d,faded=%d,strong_faded=%d", me, intervalNo, eased, faded, strong); }
	if (g_env.onChanged)
		for (i = 0; i < g_n; i++)
			if (!memcmp(g_food[i].baby, g, 16))
				g_env.onChanged(baby, NULL, g_food[i].concept, g_food[i].value, g_food[i].inborn, g_food[i].hasInborn != 0, "relaxed");
}

void food_interval(void *baby, unsigned intervalNo)
{
	unsigned code = 0;
	g_st.intervals++;
	if (!g_installed || !g_on || !g_env.relax || !baby || !intervalNo) return;
	__try { relax_inner(baby, intervalNo); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_on = false; g_st.relaxFaults++;
		if (g_env.log) g_env.log("food memory: exception 0x%08X relaxing a baby's food values; the food memory is OFF for the rest of this session (forgetting carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=food_relax,code=%08X,note=the food memory is off for this session", code);
	}
}

static bool seen_before(const unsigned char *g)
{
	unsigned i;
	for (i = 0; i < g_nseen; i++) if (!memcmp(g_seen[i], g, 16)) return true;
	return false;
}

static void tick_inner(void *baby)
{
	const unsigned char *g = guid_of(baby); Sy sy;
	if (seen_before(g)) return;
	sy = sync_baby(baby);
	if (sy == SY_UNREADY) return;
	if (g_nseen < MAX_SEEN) memcpy(g_seen[g_nseen++], g, 16);
	if (sy == SY_OK && rows_legacy(g)) persist(baby);
}

void food_tick(void *baby)
{
	unsigned code = 0;
	if (!g_installed || !g_on || !baby) return;
	__try { tick_inner(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_on = false; g_st.tickFaults++;
		if (g_env.log) g_env.log("food memory: exception 0x%08X reading a baby's genome; the food memory is OFF for the rest of this session (learning carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=food_memory,code=%08X,note=the food memory is off for this session", code);
	}
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool food_install(const FoodEnv &env, char *why, unsigned cap)
{
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.fnStrength || !env.fnSdCtor || !env.fnSdDtor || !env.fnGetSpriteAttitudes || !env.fnSimilarity || !env.withLink)
		return refuse(why, cap, "an engine function (CalcReinforcementStrength, the SpriteDescriptor constructor or destructor, GetSpriteAttitudes, Similarity) or the link builder is missing");
	if (!env.sdSize || env.sdSize > 0x40) return refuse(why, cap, "a SpriteDescriptor must be 1 to 0x40 bytes");
	if (!env.vslotIsBaby || !env.vslotIsPet || !env.offGuid) return refuse(why, cap, "a called slot or the GUID offset is missing");
	if (!env.spanRead || !env.spanWrite) return refuse(why, cap, "the genome access (tastestore.h's span read and write) is missing: the food memory lives in the baby's genome");
	if (!(env.foodFirst <= env.foodLast)) return refuse(why, cap, "the food range is empty");
	if (env.foodLast - env.foodFirst + 1 != FD_STOCK_FOODS) return refuse(why, cap, "the food range is not nine concepts: the genome block holds nine foods");
	if (env.ourFood && (env.ourFood <= env.foodLast || env.ourFood > 255)) return refuse(why, cap, "the food kind of ours is not above the engine's foods");
	if (env.ourFood2 && (env.ourFood2 <= env.foodLast || env.ourFood2 > 255)) return refuse(why, cap, "the second food kind of ours is not above the engine's foods");
	if (env.ourFood2 && env.ourFood2 == env.ourFood) return refuse(why, cap, "the two food kinds of ours are the same concept: each has a place of its own in the block");
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed (conceptclass.h): it says which concepts are foods");
	if (!concept_range_is(CC_FOOD_KIND, env.foodFirst, env.foodLast)) return refuse(why, cap, "the concept classifier does not agree that the food range is all food kinds");
	if (env.relax && env.likeFade && (env.likeFadeRatio < 1 || env.strongLikeRatio < 1 || env.strongLine < 1))
		return refuse(why, cap, "like_fade_ratio, strong_like_ratio and the strong line must be at least 1");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_food, 0, sizeof(g_food)); g_n = 0;
	memset(g_seen, 0, sizeof(g_seen)); g_nseen = 0; memset(g_other, 0, sizeof(g_other)); g_nother = 0;
	g_fullLogged = g_writeLogged = g_accessLogged = false;
	legacy_load();
	g_installed = g_on = true;
	return true;
}

bool food_live(void) { return g_installed && g_on; }

void food_stats(FoodStats *out) { *out = g_st; }

unsigned food_count(void) { return g_n; }

bool food_get(const unsigned char *guid, int concept, int *value, int *inborn, bool *hasInborn)
{
	Food *f = find(guid, concept);
	if (!f) return false;
	*value = f->value; *inborn = f->inborn; *hasInborn = f->hasInborn != 0;
	return true;
}

void food_remove(void)
{
	g_installed = g_on = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_food, 0, sizeof(g_food)); g_n = 0;
	memset(g_seen, 0, sizeof(g_seen)); g_nseen = 0; memset(g_other, 0, sizeof(g_other)); g_nother = 0;
}
