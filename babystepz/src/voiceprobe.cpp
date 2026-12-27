#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "voiceprobe.h"

enum { VP_EVENTS = 0, VP_HEARD, VP_COUNT };

static VoiceProbeEnv   g_env;
static void           *g_orig[VP_COUNT];
static SlotPatch       g_patch[VP_COUNT];
static bool            g_installed = false;
static VoiceProbeStats g_st;

typedef void (__fastcall *Fn0)(void *self, void *edx);

#define VP_BABIES      16u
#define VP_RECENT_MS   10000u
#define VP_LIST        4u
#define VP_MAX_HISTORY 256u

struct VpBaby {
	const void *self;
	char        me[40];
	DWORD       seen;
	unsigned    calls, filed;
	unsigned    heardSig[3];
	unsigned    heardRepeats;
};
static VpBaby g_baby[VP_BABIES];
static bool   g_wordOpen;
static int    g_word, g_wordFrame;

static DWORD clock_ms(void) { return g_env.now ? (DWORD)g_env.now() : GetTickCount(); }

static void hexbytes(const void *p, unsigned n, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; const unsigned char *b = (const unsigned char *)p; unsigned i, o = 0;
	for (i = 0; i < n && o + 3 < cap; i++) { out[o++] = D[b[i] >> 4]; out[o++] = D[b[i] & 15]; }
	out[o] = 0;
}

static void fault(void)
{
	if (g_st.faults++ == 0 && g_env.log)
		g_env.log("voice probe: a read faulted (first time; counted from here on); the game's own function still ran");
}

static unsigned vcall0(const void *obj, unsigned slot)
{
	typedef unsigned (__fastcall *F)(const void *self, void *edx);
	return ((F)(*(void ***)obj)[slot])(obj, 0);
}

static int running_goal_id(const void *self)
{
	const void *gm, *tok;
	gm  = *(const void *const *)((const char *)self + OFF_Baby_GoalManager);
	tok = gm ? (const void *)(UINT_PTR)vcall0(gm, VSLOT_GoalManager_GetActiveGoalToken) : NULL;
	return tok ? *(const int *)((const char *)tok + OFF_Token_Int) : -1;
}

#define VP_GOAL_FAULTED (-2)
static int safe_goal(const void *self)
{
	__try { return running_goal_id(self); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault(); return VP_GOAL_FAULTED; }
}

static void word_now(int *w, int *f)
{
	const char *vr = (const char *)*g_env.voiceRecCell, *shl = (const char *)*g_env.shlCell;
	*w = vr  ? *(const int *)(vr + OFF_VoiceRec_CurrPhrase) : -1;
	*f = shl ? *(const int *)(shl + OFF_Shl_Frame) : 0;
}

static const unsigned char *history(const void *self, unsigned *count)
{
	const char *h = (const char *)self + OFF_Baby_PhraseHistory;
	*count = *(const unsigned *)(h + OFF_PhraseHistory_Count);
	return *(const unsigned char *const *)h;
}

static int entry_word(const unsigned char *d, unsigned i)  { return *(const int *)(d + i * PHRASE_ENTRY_SIZE + OFF_Phrase_Word); }
static int entry_frame(const unsigned char *d, unsigned i) { return *(const int *)(d + i * PHRASE_ENTRY_SIZE + OFF_Phrase_Frame); }
static bool entry_handled(const unsigned char *d, unsigned i) { return d[i * PHRASE_ENTRY_SIZE + OFF_Phrase_Handled] != 0; }

static VpBaby *baby_of(const void *self, DWORD now)
{
	unsigned i, pick = 0;
	for (i = 0; i < VP_BABIES; i++) if (g_baby[i].self == self) { g_baby[i].seen = now; return &g_baby[i]; }
	for (i = 0; i < VP_BABIES; i++) {
		if (!g_baby[i].self) { pick = i; break; }
		if (now - g_baby[i].seen > now - g_baby[pick].seen) pick = i;
	}
	VpBaby &b = g_baby[pick];
	memset(&b, 0, sizeof(b));
	b.self = self; b.seen = now;
	return &b;
}

static void name_baby(VpBaby *b)
{
	hexbytes((const char *)b->self + OFF_Sprite_GUID, 16, b->me, sizeof(b->me));
}

static void write_frame_line(DWORD now)
{
	char list[VP_BABIES * 64 + 8]; unsigned i, n = 0, missed = 0; int o = 0, k;
	list[0] = 0;
	g_wordOpen = false;
	for (i = 0; i < VP_BABIES; i++) {
		VpBaby &b = g_baby[i];
		if (!b.self || (!b.calls && now - b.seen > VP_RECENT_MS)) continue;
		if (!b.me[0]) name_baby(&b);
		k = _snprintf(list + o, sizeof(list) - o, "%s%s:%u:%u", n ? "/" : "", b.me, b.calls, b.filed);
		if (k < 0 || k >= (int)sizeof(list) - o) { list[o] = 0; break; }
		o += k; n++;
		if (!b.calls) { missed++; g_st.babyMissedWord++; }
		else if (!b.filed) g_st.babyFiledNothing++;
	}
	g_env.note("voice_frame,,word=%d,frame=%d,babies=%u,missed=%u,each=%s", g_word, g_wordFrame, n, missed, n ? list : "none");
}

struct EventsBefore { VpBaby *b; int w, f, goal; unsigned count, g4788, g46b8, g4744; };

static void events_before(const void *self, EventsBefore &x)
{
	const char *s = (const char *)self; DWORD now = clock_ms(); unsigned i;
	word_now(&x.w, &x.f);
	if (g_wordOpen && x.f != g_wordFrame) write_frame_line(now);
	if (x.w != -1 && !g_wordOpen) {
		g_wordOpen = true; g_word = x.w; g_wordFrame = x.f; g_st.words++;
		for (i = 0; i < VP_BABIES; i++) g_baby[i].calls = g_baby[i].filed = 0;
	}
	x.b = baby_of(self, now);
	history(self, &x.count);
	x.g4788 = *(const unsigned *)(s + OFF_Baby_VoiceGate4788);
	x.g46b8 = *(const unsigned char *)(s + OFF_Baby_VoiceGate46B8);
	x.g4744 = *(const unsigned char *)(s + OFF_Baby_VoiceGate4744);
	x.goal  = safe_goal(self);
}

static void events_after(const void *self, const EventsBefore &x)
{
	char words[VP_LIST * 14 + 16]; unsigned c1, n, i; int o = 0, k; const unsigned char *d;
	d = history(self, &c1);
	n = c1 > x.count ? c1 - x.count : 0;
	if (x.w == -1 && !n) return;
	words[0] = 0;
	for (i = 0; i < n && i < VP_LIST; i++) {
		k = _snprintf(words + o, sizeof(words) - o, "%s%d", i ? " " : "", entry_word(d, i));
		if (k < 0) break;
		o += k;
	}
	if (n > VP_LIST) _snprintf(words + o, sizeof(words) - o, " +%u", n - VP_LIST);
	words[sizeof(words) - 1] = 0;
	if (x.w != -1) {
		g_st.eventsInWord++; g_st.filed += n;
		if (x.g4788 || x.g46b8 || x.g4744) g_st.gatedInWord++;
		if (g_wordOpen && x.f == g_wordFrame) { x.b->calls++; x.b->filed += n; }
	} else g_st.filedNoWord += n;
	name_baby(x.b);
	g_env.note("voice_events,%s,frame=%d,word_out=%d,filed=%u,filed_words=%s,history_before=%u,history=%u,goal=%d,gate4788=%u,gate46b8=%u,gate4744=%u",
	           x.b->me, x.f, x.w, n, n ? words : "none", x.count, c1, x.goal, x.g4788, x.g46b8, x.g4744);
}

static void __fastcall hk_events(void *self, void *)
{
	EventsBefore x; bool ok = false;
	g_st.eventsCalls++;
	memset(&x, 0, sizeof(x));
	__try { events_before(self, x); ok = true; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	((Fn0)g_orig[VP_EVENTS])(self, 0);
	if (!ok) return;
	__try { events_after(self, x); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

struct HeardBefore { VpBaby *b; unsigned count, unhandled, listening, oldestFrame; int f, goal; char ent[VP_LIST * 26 + 16]; };

static void heard_before(const void *self, HeardBefore &x)
{
	const unsigned char *d; unsigned i, n; int o = 0, k, w;
	d = history(self, &x.count);
	n = x.count < VP_MAX_HISTORY ? x.count : VP_MAX_HISTORY;
	for (i = n; i-- > 0; ) {
		if (entry_handled(d, i)) continue;
		if (!x.unhandled) x.oldestFrame = (unsigned)entry_frame(d, i);
		if (x.unhandled < VP_LIST) {
			k = _snprintf(x.ent + o, sizeof(x.ent) - o, "%s%d@%d", x.unhandled ? " " : "", entry_word(d, i), entry_frame(d, i));
			if (k > 0) o += k;
		}
		x.unhandled++;
	}
	x.ent[sizeof(x.ent) - 1] = 0;
	if (!x.unhandled) return;
	x.listening = vcall0(self, g_env.slotListening) & 0xff;
	x.goal = safe_goal(self);
	word_now(&w, &x.f);
	x.b = baby_of(self, clock_ms());
}

static void heard_after(const void *self, const HeardBefore &x)
{
	const unsigned char *d; unsigned c1, i, n, after = 0; int reacted;
	reacted = *(const int *)((const char *)self + OFF_Baby_HeardConcept);
	d = history(self, &c1);
	n = c1 < VP_MAX_HISTORY ? c1 : VP_MAX_HISTORY;
	for (i = 0; i < n; i++) if (!entry_handled(d, i)) after++;
	VpBaby *b = x.b;
	if (reacted == -1 && b->heardSig[0] == x.count && b->heardSig[1] == x.unhandled && b->heardSig[2] == x.oldestFrame) {
		b->heardRepeats++;
		return;
	}
	b->heardSig[0] = x.count; b->heardSig[1] = x.unhandled; b->heardSig[2] = x.oldestFrame;
	g_st.heardLines++;
	if (x.listening) g_st.listening++;
	if (reacted != -1) g_st.reacted++;
	name_baby(b);
	g_env.note("voice_heard,%s,frame=%d,unhandled=%u,entries=%s,listening=%u,reacted=%d,unhandled_after=%u,history=%u,goal=%d,repeats=%u",
	           b->me, x.f, x.unhandled, x.ent, x.listening, reacted, after, c1, x.goal, b->heardRepeats);
	b->heardRepeats = 0;
}

static void __fastcall hk_heard(void *self, void *)
{
	HeardBefore x; bool ok = false;
	g_st.heardCalls++;
	memset(&x, 0, sizeof(x));
	__try { heard_before(self, x); ok = true; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	((Fn0)g_orig[VP_HEARD])(self, 0);
	if (!ok || !x.unhandled) return;
	__try { heard_after(self, x); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

bool voiceprobe_install(const VoiceProbeEnv &env, char *why, unsigned cap)
{
	PatchResult r;
	if (g_installed) { if (why && cap) _snprintf(why, cap, "already installed"); return false; }
	if (!env.vtable || !env.voiceRecCell || !env.shlCell || !env.note) {
		if (why && cap) _snprintf(why, cap, "the environment is incomplete (vtable, VoiceRec, g_ShlGlobals or the trace's line writer missing)");
		return false;
	}
	if (env.slotListening >= env.nslots) { if (why && cap) _snprintf(why, cap, "InCustomListeningContext's slot %u is past the table (%u)", env.slotListening, env.nslots); return false; }
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_baby, 0, sizeof(g_baby));
	g_wordOpen = false; g_word = -1; g_wordFrame = 0;
	g_patch[VP_EVENTS].name = "HandleEvents";           g_patch[VP_EVENTS].slot = env.slotEvents;
	g_patch[VP_EVENTS].expect = env.stockEvents;        g_patch[VP_EVENTS].replacement = (void *)hk_events; g_patch[VP_EVENTS].savedOrig = &g_orig[VP_EVENTS];
	g_patch[VP_HEARD].name = "HandleVoiceRecognition";  g_patch[VP_HEARD].slot = env.slotHeard;
	g_patch[VP_HEARD].expect = env.stockHeard;          g_patch[VP_HEARD].replacement = (void *)hk_heard;   g_patch[VP_HEARD].savedOrig = &g_orig[VP_HEARD];
	r = patch_slots_install(env.vtable, env.nslots, g_patch, VP_COUNT, why, cap);
	if (r != PATCH_OK) return false;
	g_installed = true;
	g_env.note("voice_probe,,note=installed on slots %u (HandleEvents) and %u (HandleVoiceRecognition); observe only", env.slotEvents, env.slotHeard);
	return true;
}

bool voiceprobe_holds(char *why, unsigned cap)
{
	if (!g_installed) { if (why && cap) _snprintf(why, cap, "not installed"); return false; }
	return patch_slots_hold(g_env.vtable, g_env.nslots, g_patch, VP_COUNT, why, cap);
}

void voiceprobe_stats(VoiceProbeStats *s) { *s = g_st; }

void voiceprobe_flush(void)
{
	if (!g_installed || !g_wordOpen) return;
	__try { write_frame_line(clock_ms()); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

void voiceprobe_remove(void)
{
	if (!g_installed) return;
	patch_slots_remove(g_env.vtable, g_env.nslots, g_patch, VP_COUNT);
	g_installed = false; g_wordOpen = false;
}
