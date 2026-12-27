#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "skills.h"

typedef int  (__fastcall *FnGet)(void *self, void *edx, int skill);
typedef void (__fastcall *FnSet)(void *self, void *edx, int skill, int stage);

#define SK_BABIES      64
#define SK_RETRY_MS    1000u
#define SK_REREAD_MS   15000u
#define SK_MAX_FAILS   3

static const unsigned char MAGIC[4] = { 0x4D, 0x7A, 0x53, 0x6B };

static unsigned fnv32(const unsigned char *p, unsigned n)
{
	unsigned h = 2166136261u, i;
	for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
	return h;
}

void sk_encode(const SkillBlock &b, unsigned char out[SKILLS_BLOCK_BYTES])
{
	unsigned i, h;
	memset(out, 0, SKILLS_BLOCK_BYTES);
	memcpy(out, MAGIC, 4);
	out[4] = SKILLS_FORMAT; out[5] = b.motor; out[6] = b.grasp; out[7] = b.learnt;
	for (i = 0; i < SK_COUNTS; i++) out[8 + i] = b.count[i];
	out[14] = (unsigned char)b.leftAge; out[15] = (unsigned char)(b.leftAge >> 8); out[16] = b.flags;
	h = fnv32(out, 32);
	for (i = 0; i < 4; i++) out[32 + i] = (unsigned char)(h >> (8 * i));
}

SkState sk_decode(const unsigned char in[SKILLS_BLOCK_BYTES], SkillBlock *out)
{
	SkillBlock b; unsigned i, h;
	if (memcmp(in, MAGIC, 4) != 0) return SKB_ABSENT;
	h = (unsigned)in[32] | (unsigned)in[33] << 8 | (unsigned)in[34] << 16 | (unsigned)in[35] << 24;
	if (in[4] != SKILLS_FORMAT || h != fnv32(in, 32) || in[5] > 2 || in[6] > 3 || in[7] >= (1u << SK_CHAIN) || in[16] > 1) return SKB_DAMAGED;
	for (i = 17; i < 32; i++) if (in[i]) return SKB_DAMAGED;
	b.motor = in[5]; b.grasp = in[6]; b.learnt = in[7];
	for (i = 0; i < SK_COUNTS; i++) b.count[i] = in[8 + i];
	b.leftAge = (unsigned short)(in[14] | in[15] << 8); b.flags = in[16];
	if ((b.motor == 2) != (b.leftAge != SKILLS_NOT_LEFT)) return SKB_DAMAGED;
	*out = b;
	return SKB_PRESENT;
}

enum { S_NEW = 0,
       S_WAIT,
       S_FREE,
       S_HAVE,
       S_MEMORY };

struct Cell {
	bool          used;
	void         *self;
	unsigned char guid[16];
	int           st;
	bool          has;
	SkillBlock    b;
	unsigned char bytes[SKILLS_BLOCK_BYTES];
	unsigned      next, t;
	int           fails;
	bool          counted, memSaid;
};

static SkillsEnv   g_env;
static SkillsStats g_st;
static bool        g_live;
static unsigned    g_parts;
static Cell        g_c[SK_BABIES];
static unsigned    g_clock;

static const char *const TEXT[SK_COUNTS] = { "holding her head up", "rolling over", "sitting up", "the belly crawl", "touching", "holding a toy" };
static const char *const KEY[SK_COUNTS]  = { "head", "roll", "sit", "push", "touch", "hold" };
const char *skills_text(int what) { return what >= 0 && what < SK_COUNTS ? TEXT[what] : "?"; }

static void lg(const char *fmt, ...)
{
	char t[600]; va_list a;
	if (!g_env.log) return;
	va_start(a, fmt); _vsnprintf(t, sizeof(t), fmt, a); va_end(a); t[sizeof(t) - 1] = 0;
	g_env.log("%s", t);
}
static const char *who(const Cell *c, char out[40])
{
	const unsigned char *g = c->guid;
	_snprintf(out, 40, "%02X%02X%02X%02X-%02X%02X%02X%02X", g[3], g[2], g[1], g[0], g[5], g[4], g[7], g[6]); out[39] = 0;
	return out;
}

static int  stage(void *baby, int skill)             { return ((FnGet)(*(void ***)baby)[g_env.slotGetStage])(baby, NULL, skill); }
static void set_stage(void *baby, int skill, int s)  { ((FnSet)(*(void ***)baby)[g_env.slotSetStage])(baby, NULL, skill, s); }
static int  age_of(void *baby)
{
	const char *info = *(char **)((char *)baby + g_env.offInfo);
	return info ? *(const int *)(info + g_env.offAge) : -1;
}

static Cell *cell_for(void *baby)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; unsigned i, old = 0; Cell *c;
	for (i = 0; i < SK_BABIES; i++)
		if (g_c[i].used && g_c[i].self == baby) {
			if (!memcmp(g_c[i].guid, g, 16)) { g_c[i].t = ++g_clock; return &g_c[i]; }
			g_c[i].used = false;
		}
	for (i = 0; i < SK_BABIES; i++) {
		if (!g_c[i].used) { old = i; break; }
		if (g_c[i].t < g_c[old].t) old = i;
	}
	c = &g_c[old]; memset(c, 0, sizeof(*c));
	c->used = true; c->self = baby; memcpy(c->guid, g, 16); c->t = ++g_clock;
	g_st.babies++;
	return c;
}

static void memory_only(Cell *c, const char *why)
{
	char me[40];
	c->st = S_MEMORY; c->next = 0;
	if (c->memSaid) return;
	c->memSaid = true; g_st.memOnly++;
	lg("skills: what baby %s practises is kept for this session only, nothing is written: %s", who(c, me), why);
}

static void load(Cell *c, void *baby)
{
	unsigned char buf[SKILLS_BLOCK_BYTES]; bool flags = false; TaSpan r; SkillBlock b; SkState s;
	if (!g_env.access || !g_env.access()) { memory_only(c, "the genome access is not up"); return; }
	r = g_env.spanRead(baby, SKILLS_FIRST, SKILLS_ALLELES, buf, &flags);
	if (r == SPAN_UNREADY) { c->st = S_WAIT; c->next = g_env.now() + SK_RETRY_MS; g_st.unready++; return; }
	if (r == SPAN_FAIL) { memory_only(c, "her genome is not the shape the pins describe"); return; }
	if (r == SPAN_STOCK) { c->st = S_FREE; c->next = g_env.now() + SK_REREAD_MS; return; }
	s = flags ? sk_decode(buf, &b) : SKB_ABSENT;
	if (s != SKB_PRESENT) { memory_only(c, s == SKB_DAMAGED ? "the record in her genome does not check out" : "somebody else's data is where her record would be"); return; }
	c->b = b; c->has = true; memcpy(c->bytes, buf, sizeof(buf)); c->st = S_HAVE; c->next = g_env.now() + SK_REREAD_MS;
	if (!c->counted) { c->counted = true; g_st.records++; }
}

static bool in_chain(int what) { return what == SK_HEAD || ((g_parts >> what) & 1u) != 0; }
static bool learnt(const SkillBlock &b, int what) { return !in_chain(what) || ((b.learnt >> what) & 1u) != 0; }

static void place(Cell *c, void *baby)
{
	int age, grasp;
	if (c->has || !g_parts || (c->st != S_FREE && c->st != S_MEMORY) || stage(baby, g_env.skillMotor) != 0) return;
	age = age_of(baby);
	if (age < 0 || age > g_env.placeAge) return;
	memset(&c->b, 0, sizeof(c->b));
	if (age >= g_env.placeAge - 1 && age > 0) { c->b.learnt |= 1u << SK_HEAD; c->b.flags = 1; }
	if (age >= g_env.placeAge && age > 0) { c->b.learnt |= 1u << SK_ROLL; c->b.flags = 1; }
	grasp = stage(baby, g_env.skillGrasp);
	c->b.grasp = (unsigned char)(grasp > 0 ? 2 : 0);
	c->b.leftAge = SKILLS_NOT_LEFT;
	c->has = true;
}

static Cell *look(void *baby)
{
	Cell *c = cell_for(baby);
	if (c->st == S_NEW || (c->st == S_WAIT && (int)(g_env.now() - c->next) >= 0)) load(c, baby);
	place(c, baby);
	return c;
}

static bool save(Cell *c, void *baby)
{
	unsigned char enc[SKILLS_BLOCK_BYTES]; char me[40];
	if (!c->has || c->st == S_MEMORY || c->st == S_NEW || c->st == S_WAIT) return false;
	sk_encode(c->b, enc);
	if (g_env.spanWrite(baby, SKILLS_FIRST, SKILLS_ALLELES, c->st == S_HAVE ? c->bytes : NULL, enc)) {
		memcpy(c->bytes, enc, sizeof(enc)); c->st = S_HAVE; c->fails = 0; c->next = g_env.now() + SK_REREAD_MS; g_st.writes++;
		if (!c->counted) { c->counted = true; g_st.records++; }
		return true;
	}
	g_st.writeBad++;
	if (++c->fails >= SK_MAX_FAILS) { memory_only(c, "three writes in a row found her genome changed or would not read back"); return false; }
	lg("skills: baby %s: her genome was not what was last seen there; it is read again", who(c, me));
	c->st = S_NEW; c->has = false; g_st.reloads++;
	return false;
}

static Cell *settle(void *baby)
{
	Cell *c = look(baby); char me[40];
	if (c->st == S_FREE && c->has) {
		c->has = false; load(c, baby); place(c, baby);
		if (c->st == S_FREE && c->has && save(c, baby)) {
			g_st.placed++;
			lg("skills: baby %s is an infant from here on (the game's motor stage 0, %d days of play, nothing recorded yet): %s%s; grasp %d. What she practises is saved with her",
			   who(c, me), age_of(baby), (c->b.learnt >> SK_ROLL) & 1 ? "she holds her head up and rolls over" : (c->b.learnt >> SK_HEAD) & 1 ? "she holds her head up" : "she learns to hold her head up first",
			   c->b.flags ? " (as far as she was in the version before this one)" : "", c->b.grasp);
			if (g_env.note) g_env.note("skills_placed,%s,age=%d,learnt=%u,grasp=%d", me, age_of(baby), c->b.learnt, c->b.grasp);
		}
	}
	return c;
}

static int motor_in(void *baby)
{
	int s = stage(baby, g_env.skillMotor), age; Cell *c;
	if (s >= 4) return s;
	if (s >= 1) return 3;
	if (!g_parts) return 2;
	c = look(baby);
	if (c->has) return c->b.motor;
	if (c->st != S_WAIT) return 2;
	age = age_of(baby);
	return age >= 0 && age <= g_env.placeAge ? 0 : 2;
}
static int grasp_in(void *baby)
{
	int s = stage(baby, g_env.skillGrasp), g; Cell *c;
	if (s >= 4) return s;
	c = look(baby); g = c->has ? c->b.grasp : -1;
	if (s >= 1) return g == 3 ? 3 : 2;
	return g == 0 && motor_in(baby) < 2 ? 0 : 1;
}
static int next_in(const SkillBlock &b)
{
	int i;
	for (i = 0; i < SK_CHAIN; i++) if (!learnt(b, i)) return i;
	return -1;
}

#define GUARD(what, dflt) __try { return what; } __except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; } return dflt
int  skills_motor(void *baby)  { if (!g_live || !baby) return -1; GUARD(motor_in(baby), -1); }
int  skills_grasp(void *baby)  { if (!g_live || !baby) return -1; GUARD(grasp_in(baby), -1); }
int  skills_speech(void *baby) { if (!g_live || !baby) return -1; GUARD(stage(baby, g_env.skillSpeech), -1); }
bool skills_infant(void *baby) { int m = skills_motor(baby); return m == 0 || m == 1; }

static bool has_in(void *baby, int what) { Cell *c; if (motor_in(baby) >= 2) return true; c = look(baby); return c->has && learnt(c->b, what); }
static int  next_of(void *baby)          { Cell *c; if (motor_in(baby) >= 2) return -1; c = look(baby); return c->has ? next_in(c->b) : SK_HEAD; }
static int  tries_in(void *baby, int what) { Cell *c = look(baby); return c->has ? c->b.count[what] : 0; }
static int  chance_in(void *baby, int what)
{
	int k;
	if (has_in(baby, what)) return 100;
	if (next_of(baby) != what) return 0;
	k = tries_in(baby, what);
	return k >= g_env.tries ? 100 : 100 * k / g_env.tries;
}
bool skills_has(void *baby, int what)    { if (!g_live || !baby || what < 0 || what >= SK_CHAIN) return false; GUARD(has_in(baby, what), false); }
int  skills_next(void *baby)             { if (!g_live || !baby) return -1; GUARD(next_of(baby), -1); }
int  skills_tries(void *baby, int what)  { if (!g_live || !baby || what < 0 || what >= SK_COUNTS) return 0; GUARD(tries_in(baby, what), 0); }
int  skills_chance(void *baby, int what) { if (!g_live || !baby || what < 0 || what >= SK_CHAIN) return 0; GUARD(chance_in(baby, what), 0); }
static bool ready_in(void *baby)         { Cell *c; if (motor_in(baby) >= 2) return false; c = look(baby); return c->has && next_in(c->b) < 0; }
bool skills_ready(void *baby)            { if (!g_live || !baby) return false; GUARD(ready_in(baby), false); }
static int left_in(void *baby)           { Cell *c = look(baby); return c->has && c->b.leftAge != SKILLS_NOT_LEFT ? c->b.leftAge : -1; }
int  skills_left_age(void *baby)         { if (!g_live || !baby) return -1; GUARD(left_in(baby), -1); }

static int practise_in(void *baby, int what)
{
	Cell *c = settle(baby); SkillBlock *b = &c->b; char me[40]; int n, motor, grasp, was;
	if (!c->has || motor_in(baby) >= 2) return 0;
	if (what < SK_CHAIN) {
		if (learnt(*b, what) || next_in(*b) != what) return b->count[what];
	} else {
		grasp = grasp_in(baby);
		if (what == SK_TOUCH ? grasp >= 2 : grasp != 2) return b->count[what];
	}
	if (b->count[what] < SKILLS_MAX_COUNT) b->count[what]++;
	n = b->count[what]; g_st.tries[what]++;
	who(c, me);
	if (what < SK_CHAIN) {
		if (n >= g_env.tries) {
			b->learnt |= (unsigned char)(1u << what); g_st.learnt[what]++;
			motor = learnt(*b, SK_HEAD) && learnt(*b, SK_ROLL) && learnt(*b, SK_SIT) ? 1 : 0;
			if (motor > b->motor) b->motor = (unsigned char)motor;
			was = next_in(*b);
			lg("skills: the infant %s has learnt %s, after %d tries (motor %d now). %s%s", me, TEXT[what], n, b->motor, was >= 0 ? "Next: " : "She has learnt all an infant learns: she belly-crawls from her next move on", was >= 0 ? TEXT[was] : "");
		}
	} else if (what == SK_TOUCH) {
		was = b->grasp; grasp = n >= g_env.tries ? 2 : n >= (g_env.tries + 2) / 3 ? 1 : 0;
		if (grasp > was) {
			b->grasp = (unsigned char)grasp; g_st.graspUp++;
			if (grasp == 2 && stage(baby, g_env.skillGrasp) == 0) {
				set_stage(baby, g_env.skillGrasp, 1);
				if (stage(baby, g_env.skillGrasp) != 1) { g_st.setFailed++; b->grasp = 1; }
			}
			lg("skills: the infant %s's grasp is %d now, after %d touches: %s", me, b->grasp, n, b->grasp == 2 ? "she holds a small toy, one time in two (the game's own grasp stage is 1 from here on)" : "she reaches for toys beside her too");
		}
	} else if (n >= g_env.tries) {
		b->grasp = 3; g_st.graspUp++;
		lg("skills: the infant %s's grasp is 3 now, after taking hold %d times: a small toy slips one time in five", me, n);
	}
	if (g_env.note) g_env.note("skill_practice,%s,what=%s,n=%d,of=%d,learnt=%u,motor=%d,grasp=%d", me, KEY[what], n, g_env.tries, b->learnt, b->motor, b->grasp);
	save(c, baby);
	return n;
}
int skills_practise(void *baby, int what)
{
	if (!g_live || !g_parts || !baby || what < 0 || what >= SK_COUNTS) return 0;
	GUARD(practise_in(baby, what), 0);
}

static bool leave_in(void *baby)
{
	Cell *c = settle(baby); char me[40]; int age;
	if (!ready_in(baby)) return false;
	age = age_of(baby);
	c->b.motor = 2; c->b.leftAge = (unsigned short)(age < 0 ? 0 : age >= (int)SKILLS_NOT_LEFT ? SKILLS_NOT_LEFT - 1 : age); g_st.left++;
	lg("skills: baby %s is past infancy: she belly-crawls from here on (motor 2, on day %d of play, which is saved: the game's own days count from it)", who(c, me), age);
	if (g_env.note) g_env.note("skills_left,%s,age=%d", me, age);
	save(c, baby);
	return true;
}
bool skills_leave(void *baby) { if (!g_live || !baby) return false; GUARD(leave_in(baby), false); }

static void tick_in(void *baby)
{
	Cell *c; unsigned char was[SKILLS_BLOCK_BYTES]; SkillBlock keep; bool had;
	if (!g_parts) return;
	c = settle(baby);
	if ((c->st != S_HAVE && c->st != S_FREE) || (int)(g_env.now() - c->next) < 0) return;
	if (c->st == S_HAVE) memcpy(was, c->bytes, sizeof(was)); else memset(was, 0, sizeof(was));
	keep = c->b; had = c->has; c->has = false; load(c, baby);
	if (c->st == S_MEMORY) { c->b = keep; c->has = had; return; }
	if (c->st == S_FREE ? was[0] != 0 : c->st == S_HAVE && memcmp(was, c->bytes, sizeof(was)) != 0) g_st.reloads++;
	place(c, baby);
}
void skills_tick(void *baby)
{
	if (!g_live || !baby) return;
	__try { tick_in(baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a;
	if (why && cap) { va_start(a, fmt); _vsnprintf(why, cap, fmt, a); va_end(a); why[cap - 1] = 0; }
	return false;
}

bool skills_install(const SkillsEnv &env, char *why, unsigned cap)
{
	if (g_live) return refuse(why, cap, "already installed");
	if (env.tries < 1 || env.tries > 200) return refuse(why, cap, "infant_practice=%d is not a number of tries from 1 to 200", env.tries);
	if (env.placeAge < 1 || env.placeAge > 30) return refuse(why, cap, "the age a baby is placed by, %d, is not from 1 to 30", env.placeAge);
	if (!env.slotGetStage || !env.slotSetStage || !env.offInfo || !env.offAge || !env.offGuid || !env.now || !env.spanRead || !env.spanWrite || !env.access)
		return refuse(why, cap, "a slot, an offset, the clock or the genome access was not given");
	if (env.skillMotor == env.skillGrasp || env.skillMotor == env.skillSpeech || env.skillSpeech == env.skillGrasp) return refuse(why, cap, "two skills share a number");
	g_env = env; memset(&g_st, 0, sizeof(g_st)); memset(g_c, 0, sizeof(g_c)); g_clock = 0; g_parts = 0;
	g_live = true;
	return true;
}
void skills_parts(unsigned parts) { g_parts = g_live && parts ? (parts & ((1u << SK_CHAIN) - 1u)) | 1u << SK_HEAD : 0; }
unsigned skills_parts_now(void)   { return g_live ? g_parts : 0; }
bool skills_live(void)            { return g_live; }
void skills_stats(SkillsStats *out) { if (out) *out = g_st; }

SkillsUse skills_use(void)
{
	SkillsUse u;
	u.motor = skills_motor; u.grasp = skills_grasp; u.speech = skills_speech; u.has = skills_has; u.next = skills_next; u.tries = skills_tries;
	u.chance = skills_chance; u.practise = skills_practise; u.ready = skills_ready; u.leave = skills_leave;
	return u;
}

void skills_summary(char *out, unsigned cap)
{
	if (!out || !cap) return;
	_snprintf(out, cap, "skills: %u babies met, %u with a record, %u placed as infants by their age, %u kept in memory only; tries: head %u, roll %u, sit %u, belly crawl %u, touches %u, holds %u; learnt: head %u, roll %u, sit %u, "
	          "belly crawl %u; grasp up %u times; %u left infancy; %u writes (%u refused, %u records read anew), %u grasp stages that did not take, %u asked before the genome was there, %u faults",
	          g_st.babies, g_st.records, g_st.placed, g_st.memOnly, g_st.tries[0], g_st.tries[1], g_st.tries[2], g_st.tries[3], g_st.tries[4], g_st.tries[5], g_st.learnt[0], g_st.learnt[1], g_st.learnt[2],
	          g_st.learnt[3], g_st.graspUp, g_st.left, g_st.writes, g_st.writeBad, g_st.reloads, g_st.setFailed, g_st.unready, g_st.faults);
	out[cap - 1] = 0;
}

void skills_remove(void)
{
	g_live = false; g_parts = 0; g_clock = 0;
	memset(&g_st, 0, sizeof(g_st)); memset(g_c, 0, sizeof(g_c)); memset(&g_env, 0, sizeof(g_env));
}
