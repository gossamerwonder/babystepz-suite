#define NOMINMAX
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "moodhist.h"

#define MH_BABIES      64
#define MH_MAX_FAULTS  3
#define MH_MAX_WRITE_FAILS 3
#define MH_RETRY_SECS  5
#define MH_LOG_LOADS   12

static const unsigned char MAGIC[4] = { 0x4D, 0x7A, 0x4D, 0x64 };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int round_half_away(double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); }

static unsigned fnv32(const unsigned char *p, unsigned n)
{
	unsigned h = 2166136261u, i;
	for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
	return h;
}

void mh_encode(const MoodHistBlock &b, unsigned char out[MH_BLOCK_BYTES])
{
	unsigned i, h, n = b.n > MH_SLOTS ? MH_SLOTS : b.n;
	memset(out, 0, MH_BLOCK_BYTES);
	memcpy(out, MAGIC, 4);
	out[4] = MH_FORMAT; out[5] = (unsigned char)n; out[6] = (unsigned char)(b.head % MH_SLOTS);
	for (i = 0; i < MH_SLOTS; i++) if (n == MH_SLOTS || i < n) out[8 + i] = (unsigned char)b.slot[i];
	h = fnv32(out, MH_HASH_AT);
	out[MH_HASH_AT] = (unsigned char)h; out[MH_HASH_AT + 1] = (unsigned char)(h >> 8);
	out[MH_HASH_AT + 2] = (unsigned char)(h >> 16); out[MH_HASH_AT + 3] = (unsigned char)(h >> 24);
}

MhState mh_decode(const unsigned char in[MH_BLOCK_BYTES], MoodHistBlock *out)
{
	unsigned i, n, h, want; MoodHistBlock t;
	if (memcmp(in, MAGIC, 4) != 0) return MH_ABSENT;
	if (in[4] != MH_FORMAT) return MH_DAMAGED;
	n = in[5];
	if (n > MH_SLOTS || in[6] >= MH_SLOTS || in[7] != 0 || in[18] != 0 || in[19] != 0) return MH_DAMAGED;
	if (n < MH_SLOTS) {
		if (in[6] != n) return MH_DAMAGED;
		for (i = n; i < MH_SLOTS; i++) if (in[8 + i]) return MH_DAMAGED;
	}
	h = fnv32(in, MH_HASH_AT);
	want = (unsigned)in[MH_HASH_AT] | (unsigned)in[MH_HASH_AT + 1] << 8 | (unsigned)in[MH_HASH_AT + 2] << 16 | (unsigned)in[MH_HASH_AT + 3] << 24;
	if (h != want) return MH_DAMAGED;
	memset(&t, 0, sizeof(t));
	t.n = (unsigned char)n; t.head = in[6];
	for (i = 0; i < MH_SLOTS; i++) {
		t.slot[i] = (signed char)in[8 + i];
		if (t.slot[i] < -100 || t.slot[i] > 100) return MH_DAMAGED;
	}
	*out = t;
	return MH_PRESENT;
}

int mh_push(MoodHistBlock *b, int mood)
{
	int idx = b->head % MH_SLOTS;
	b->slot[idx] = (signed char)clampi(mood, -100, 100);
	b->head = (unsigned char)((idx + 1) % MH_SLOTS);
	if (b->n < MH_SLOTS) b->n++;
	return idx;
}

int mh_sum(const MoodHistBlock &b)
{
	unsigned i, n = b.n > MH_SLOTS ? MH_SLOTS : b.n; int s = 0;
	for (i = 0; i < n; i++) s += b.slot[i];
	return s;
}

int mh_newest(const MoodHistBlock &b)
{
	if (!b.n) return 0;
	return b.slot[(b.head + MH_SLOTS - 1) % MH_SLOTS];
}

int mh_temper_points(const MoodHistBlock &b, int pct)
{
	return clampi(round_half_away((double)mh_sum(b) / (double)MH_SLOTS * (double)pct / 100.0), -100, 100);
}

double mh_warm_value(const MoodHistBlock &b, int pct)
{
	double v;
	if (!b.n) return 0.0;
	v = (double)mh_sum(b) / (double)b.n * (double)pct / 100.0;
	return v > 100.0 ? 100.0 : v < -100.0 ? -100.0 : v;
}

enum { S_NEW = 0, S_WAIT, S_FREE, S_HAVE, S_OTHER };

struct HBaby {
	bool           used;
	void          *self;
	unsigned char  guid[16];
	int            st;
	unsigned       nextTry;
	MoodHistBlock  blk;
	unsigned char  bytes[MH_BLOCK_BYTES];
	bool           counted;
	bool           lefted;
	bool           warmed;
	int            temper;
	int            openIdx;
	unsigned       winStart;
	double         sum;
	unsigned       cnt;
	unsigned       nextSample;
	unsigned       failures;
};

static MoodHistEnv   g_env;
static MoodHistStats g_st;
static bool          g_live;
static HBaby         g_b[MH_BABIES];
static unsigned      g_logged;

static void hex_guid(const unsigned char *g, char *out)
{
	static const char D[] = "0123456789abcdef"; unsigned i;
	for (i = 0; i < 16; i++) { out[2 * i] = D[g[i] >> 4]; out[2 * i + 1] = D[g[i] & 15]; }
	out[32] = 0;
}

static void logf_(const char *fmt, ...)
{
	char buf[500]; va_list ap;
	if (!g_env.log) return;
	va_start(ap, fmt); _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap); buf[sizeof(buf) - 1] = 0;
	g_env.log("%s", buf);
}

static HBaby *baby_for(void *baby)
{
	unsigned i, freeIx = MH_BABIES; const unsigned char *g = (const unsigned char *)baby + g_env.offGuid;
	for (i = 0; i < MH_BABIES; i++) {
		if (g_b[i].used && g_b[i].self == baby) {
			if (!memcmp(g_b[i].guid, g, 16)) return &g_b[i];
			g_b[i].used = false;
		}
		if (!g_b[i].used && freeIx == MH_BABIES) freeIx = i;
	}
	if (freeIx == MH_BABIES) return NULL;
	memset(&g_b[freeIx], 0, sizeof(HBaby));
	g_b[freeIx].used = true; g_b[freeIx].self = baby; memcpy(g_b[freeIx].guid, g, 16);
	g_b[freeIx].st = S_NEW; g_b[freeIx].openIdx = -1;
	g_st.babies++;
	return &g_b[freeIx];
}

static void leave_alone(HBaby *h, const char *why)
{
	char gh[33];
	h->st = S_OTHER;
	if (!h->lefted) { h->lefted = true; g_st.other++; }
	hex_guid(h->guid, gh);
	logf_("mood history: baby %s left alone (nothing read into her mood, nothing written): %s", gh, why);
}

static void first_use(HBaby *h, void *baby)
{
	int tp; double w = 0.0; char gh[33];
	if (h->warmed) return;
	h->warmed = true;
	tp = g_env.temperPct > 0 ? mh_temper_points(h->blk, g_env.temperPct) : 0;
	h->temper = tp;
	if (tp != 0 && g_env.setTemper && g_env.setTemper(baby, tp)) g_st.tempers++;
	if (g_env.warmPct > 0 && h->blk.n > 0 && g_env.warm) {
		w = mh_warm_value(h->blk, g_env.warmPct);
		if (w != 0.0 && g_env.warm(baby, w)) g_st.warmStarts++; else w = 0.0;
	}
	hex_guid(h->guid, gh);
	if (g_env.note) g_env.note("mood_history,%s,event=load,n=%u,newest=%d,sum=%d,temper=%d,warm=%.1f", gh, (unsigned)h->blk.n, mh_newest(h->blk), mh_sum(h->blk), tp, w);
	if (g_logged < MH_LOG_LOADS) {
		g_logged++;
		if (!h->blk.n) logf_("mood history: baby %s has no history yet; it starts now%s", gh, g_logged == MH_LOG_LOADS ? "  [the log stops listing loads here; the trace has every one]" : "");
		else logf_("mood history: baby %s carries %u mood(s) (newest %d, sum %d): temperament %+d mood points, warm start %+.1f on her emotional part%s", gh,
		           (unsigned)h->blk.n, mh_newest(h->blk), mh_sum(h->blk), tp, w, g_logged == MH_LOG_LOADS ? "  [the log stops listing loads here; the trace has every one]" : "");
	}
}

static void refresh_temper(HBaby *h, void *baby)
{
	int tp = g_env.temperPct > 0 ? mh_temper_points(h->blk, g_env.temperPct) : 0;
	if (tp != h->temper) {
		h->temper = tp;
		if (g_env.setTemper && g_env.setTemper(baby, tp)) g_st.tempers++;
	}
}

static void load(HBaby *h, void *baby, unsigned t)
{
	unsigned char buf[MH_BLOCK_BYTES]; bool fl = false; TaSpan r; MoodHistBlock b; MhState ms;
	memset(buf, 0, sizeof(buf));
	r = g_env.spanRead(baby, MH_FIRST_ALLELE, MH_ALLELES, buf, &fl);
	if (r == SPAN_UNREADY) { h->st = S_WAIT; h->nextTry = t + MH_RETRY_SECS; g_st.unready++; return; }
	if (r == SPAN_FAIL)    { leave_alone(h, "her genome is not the shape the pins describe, or the genome access is off"); return; }
	if (r == SPAN_STOCK) {
		h->st = S_FREE; memset(&h->blk, 0, sizeof(h->blk));
		if (!h->counted) { h->counted = true; g_st.fresh++; }
		first_use(h, baby);
		return;
	}
	if (!fl) { leave_alone(h, "alleles 8 and 9 of her looks chromosome hold changed flags: somebody else's data"); return; }
	ms = mh_decode(buf, &b);
	if (ms == MH_PRESENT) {
		h->blk = b; memcpy(h->bytes, buf, MH_BLOCK_BYTES); h->st = S_HAVE;
		if (!h->counted) { h->counted = true; g_st.present++; }
		first_use(h, baby);
		return;
	}
	leave_alone(h, ms == MH_DAMAGED ? "a mood-history block that does not check out (format, count, head, padding, hash or a value)"
	                                : "alleles 8 and 9 hold neither stock values nor a Memoryz block: somebody else's data");
}

static bool write_slot(HBaby *h, void *baby, int value, unsigned t)
{
	MoodHistBlock nb; unsigned char enc[MH_BLOCK_BYTES]; bool opened = false, ok;
	if (h->st == S_HAVE) nb = h->blk; else memset(&nb, 0, sizeof(nb));
	if (h->openIdx < 0 || h->openIdx >= MH_SLOTS) { h->openIdx = mh_push(&nb, value); opened = true; }
	else nb.slot[h->openIdx] = (signed char)value;
	mh_encode(nb, enc);
	ok = g_env.spanWrite(baby, MH_FIRST_ALLELE, MH_ALLELES, h->st == S_HAVE ? h->bytes : NULL, enc);
	if (!ok) {
		g_st.writeBad++; h->failures++; h->st = S_NEW; h->nextTry = t + MH_RETRY_SECS; h->openIdx = -1;
		if (h->failures >= MH_MAX_WRITE_FAILS) leave_alone(h, "three writes in a row found her genome changed under us or would not read back");
		return false;
	}
	h->blk = nb; memcpy(h->bytes, enc, MH_BLOCK_BYTES); h->st = S_HAVE; h->failures = 0;
	g_st.writes++;
	if (opened) {
		g_st.opened++;
		if (g_env.note) { char gh[33]; hex_guid(h->guid, gh); g_env.note("mood_history,%s,event=open,slot=%d,value=%d,n=%u,sum=%d,temper=%d", gh, h->openIdx, value, (unsigned)nb.n, mh_sum(nb), h->temper); }
	}
	return true;
}

static void tick_inner(void *baby)
{
	HBaby *h; unsigned t; int mood = 0, value;
	h = baby_for(baby);
	if (!h || h->st == S_OTHER) return;
	t = g_env.now();
	if (h->st == S_NEW || h->st == S_WAIT) {
		if (t < h->nextTry) return;
		load(h, baby, t);
		if (h->st != S_FREE && h->st != S_HAVE) return;
	}
	if (t < h->nextSample) return;
	h->nextSample = t + g_env.sampleSecs;
	if (!g_env.moodNow(baby, &mood)) { g_st.noMood++; return; }
	if (h->cnt > 0 && t - h->winStart >= g_env.windowSecs) {
		h->openIdx = -1; h->sum = 0.0; h->cnt = 0; g_st.closed++;
		refresh_temper(h, baby);
	}
	if (h->cnt == 0) h->winStart = t;
	h->sum += clampi(mood, -100, 100); h->cnt++;
	g_st.samples++;
	value = clampi(round_half_away(h->sum / (double)h->cnt), -100, 100);
	write_slot(h, baby, value, t);
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

bool moodhist_install(const MoodHistEnv &env, char *why, unsigned cap)
{
	if (g_live) return refuse(why, cap, "already installed");
	if (!env.now || !env.spanRead || !env.spanWrite || !env.moodNow) return refuse(why, cap, "the clock, the genome access or the mood is missing");
	if (!env.offGuid) return refuse(why, cap, "the GUID offset is missing");
	if (env.windowSecs < 10 || env.windowSecs > 86400) return refuse(why, cap, "the window is %u s; it must be 10..86400 (mood_history_minutes 1..1440)", env.windowSecs);
	if (env.sampleSecs < 1 || env.sampleSecs > env.windowSecs) return refuse(why, cap, "the reading interval %u s must be 1..the window (%u s)", env.sampleSecs, env.windowSecs);
	if (env.temperPct < 0 || env.temperPct > 200) return refuse(why, cap, "mood_history_temperament=%d: it must be 0..200 (%%; 0 records the history and lets it change nothing)", env.temperPct);
	if (env.warmPct < 0 || env.warmPct > 100) return refuse(why, cap, "mood_history_warm_start=%d: it must be 0..100 (%%; 0: no warm start)", env.warmPct);
	if (env.temperPct > 0 && !env.setTemper) return refuse(why, cap, "the temperament is wanted but the mood cannot take one");
	if (env.warmPct > 0 && !env.warm) return refuse(why, cap, "the warm start is wanted but the mood cannot take one");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_b, 0, sizeof(g_b)); g_logged = 0;
	g_live = true;
	return true;
}

void moodhist_tick(void *baby)
{
	unsigned code = 0;
	if (!g_live || !baby) return;
	g_st.ticks++;
	__try { tick_inner(baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_st.faults++;
		logf_("mood history: exception 0x%08X reading or writing a baby's history%s", code, g_st.faults >= MH_MAX_FAULTS ? "; the mood history is OFF for the rest of this session" : "");
		if (g_env.note) g_env.note("fault,,piece=mood_history,code=%08X,note=%s", code, g_st.faults >= MH_MAX_FAULTS ? "off for this session" : "one baby skipped");
		if (g_st.faults >= MH_MAX_FAULTS) g_live = false;
	}
}

bool moodhist_live(void) { return g_live; }
void moodhist_stats(MoodHistStats *out) { *out = g_st; }

void moodhist_remove(void)
{
	g_live = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_b, 0, sizeof(g_b)); memset(&g_env, 0, sizeof(g_env)); g_logged = 0;
}

void moodhist_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap - 1, "mood history: %u babies (%u with a history, %u new, %u left alone, %u not ready looks); %u readings (%u without a mood), %u windows opened, %u closed; "
	          "%u writes held, %u did not; %u temperaments set, %u warm starts; %u faults",
	          g_st.babies, g_st.present, g_st.fresh, g_st.other, g_st.unready, g_st.samples, g_st.noMood, g_st.opened, g_st.closed,
	          g_st.writes, g_st.writeBad, g_st.tempers, g_st.warmStarts, g_st.faults);
	out[cap - 1] = 0;
}
