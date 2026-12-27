#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "voicehost.h"

static VoiceHostEnv   g_env;
static void          *g_orig;
static SlotPatch      g_patch[1];
static bool           g_installed = false;
static VoiceHostStats g_st;

typedef void  (__fastcall *PushFn)(void *self, void *edx, int ev, void *a, void *b);
typedef void *(__fastcall *Get0)(const void *self, void *edx);

#define VH_MAX_DEPTH  8u
#define VH_LOG_FIRST  5u
#define VH_NAME       48u
#define VH_HERE_GIVEUP 24u

enum VhWhy { VH_OK = 0, VH_NOT_A_SPRITE, VH_HOST_IN_NOTHING, VH_TOO_DEEP, VH_WHY_COUNT };
static const char *const VH_WHY_TEXT[VH_WHY_COUNT] = {
	"",
	"the host is not a sprite (GetInHostAlpo is NULL)",
	"a host on the way up is in nothing",
	"no room within 8 hosts",
};
static unsigned g_whyLogged;
static bool     g_hereOff;
enum VhAct { VH_PASS = 0, VH_STAND_IN, VH_DROP };

static void hexbytes(const void *p, unsigned n, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; const unsigned char *b = (const unsigned char *)p; unsigned i, o = 0;
	for (i = 0; i < n && o + 3 < cap; i++) { out[o++] = D[b[i] >> 4]; out[o++] = D[b[i] & 15]; }
	out[o] = 0;
}

static void *in_host(const void *alpo) { return *(void *const *)((const char *)alpo + OFF_Alpo_InHost); }
static void *host_area(const void *alpo) { return ((Get0)g_env.inHostArea)(alpo, 0); }
static void *host_alpo(const void *alpo) { return ((Get0)g_env.inHostAlpo)(alpo, 0); }

static void class_name(const void *obj, char *out, unsigned cap)
{
	unsigned o = 0;
	out[0] = 0;
	__try {
		const void *const *vt = *(const void *const *const *)obj;
		const char *col = (const char *)vt[-1];
		const char *td  = *(const char *const *)(col + OFF_RTTI_COL_TypeDescriptor);
		const char *nm  = td + OFF_RTTI_TD_Name;
		if (nm[0] == '.' && nm[1] == '?' && (nm[2] == 'A') && (nm[3] == 'V' || nm[3] == 'U')) nm += 4;
		for (; *nm && *nm != '@' && o + 1 < cap; nm++) {
			char c = *nm;
			if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) break;
			out[o++] = c;
		}
		out[o] = 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { o = 0; }
	if (!o) { out[0] = '?'; out[1] = 0; }
}

static int word_out(void)
{
	const char *vr;
	if (!g_env.voiceRecCell) return -1;
	__try { vr = (const char *)*g_env.voiceRecCell; return vr ? *(const int *)(vr + OFF_VoiceRec_CurrPhrase) : -1; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static void *find_room(const void *self, VhWhy *why, void **areaOut)
{
	const void *cur = self; unsigned depth;
	*why = VH_OK;
	if (areaOut) *areaOut = NULL;
	for (depth = 0; depth < VH_MAX_DEPTH; depth++) {
		const void *alpo = host_alpo(cur), *h; void *ar;
		if (!alpo) { *why = VH_NOT_A_SPRITE; return NULL; }
		h = in_host(alpo);
		if (!h) { *why = VH_HOST_IN_NOTHING; return NULL; }
		ar = host_area(alpo);
		if (ar) { if (areaOut) *areaOut = ar; return (void *)h; }
		cur = alpo;
	}
	*why = VH_TOO_DEEP;
	return NULL;
}

static void write_line(const void *self, int ev, const void *host, const void *room, VhWhy why)
{
	char me[40], hn[VH_NAME], rn[VH_NAME];
	hexbytes((const char *)self + OFF_Sprite_GUID, 16, me, sizeof(me));
	class_name(host, hn, sizeof(hn));
	if (room) class_name(room, rn, sizeof(rn)); else { rn[0] = '-'; rn[1] = 0; }
	if (g_env.note) {
		if (why == VH_OK)
			g_env.note("voice_host,%s,event=0x%x,word=%d,host=%s,room=%s,result=let_through", me, ev, word_out(), hn, rn);
		else
			g_env.note("voice_host,%s,event=0x%x,word=%d,host=%s,room=-,result=refused,why=%s", me, ev, word_out(), hn, VH_WHY_TEXT[why]);
	}
	if (!g_env.log) return;
	if (why == VH_OK && g_st.letThrough <= VH_LOG_FIRST)
		g_env.log("voice in a host: event 0x%x for baby %s in %s let through as if in %s%s", ev, me, hn, rn,
		          g_st.letThrough == VH_LOG_FIRST ? " (the first 5 are logged here; the trace has every one)" : "");
	else if (why != VH_OK && !(g_whyLogged & (1u << why))) {
		g_whyLogged |= 1u << why;
		g_env.log("voice in a host: event 0x%x for baby %s in %s passed through unchanged: %s (each reason is logged here once)", ev, me, hn, VH_WHY_TEXT[why]);
	}
}

static bool not_here(const void *area, void **hereOut)
{
	void *here;
	*hereOut = NULL;
	if (!g_env.herePtr || g_hereOff) return false;
	here = *g_env.herePtr;
	if (!here) return false;
	*hereOut = here;
	if (area == here) { g_st.hereMatch++; return false; }
	if (g_st.droppedRoom + g_st.droppedHosted >= VH_HERE_GIVEUP && g_st.hereMatch == 0) {
		char hn[VH_NAME];
		g_hereOff = true; g_st.hereOff = 1;
		class_name(here, hn, sizeof(hn));
		if (g_env.log)
			g_env.log("voice in a host: voice_here_only TURNED ITSELF OFF for this session: %u words were dropped as 'not in the area being viewed' and not one baby was ever in the "
			          "area Oberon's here cell names (%s), so that cell is not what it was read to be; every baby hears words as before from here on", g_st.droppedRoom + g_st.droppedHosted, hn);
		if (g_env.note) g_env.note("voice_host,,note=voice_here_only turned itself off: %u drops, no baby ever in the viewed area (%s)", g_st.droppedRoom + g_st.droppedHosted, hn);
		return false;
	}
	return true;
}

static void drop_line(const void *self, int ev, const void *host, const void *area, const void *here)
{
	char me[40], hn[VH_NAME], an[VH_NAME], en[VH_NAME]; unsigned total = g_st.droppedRoom + g_st.droppedHosted;
	hexbytes((const char *)self + OFF_Sprite_GUID, 16, me, sizeof(me));
	class_name(host, hn, sizeof(hn)); class_name(area, an, sizeof(an)); class_name(here, en, sizeof(en));
	if (g_env.note)
		g_env.note("voice_host,%s,event=0x%x,word=%d,host=%s,room=%s,here=%s,result=dropped,why=her room is not the area being viewed", me, ev, word_out(), hn, an, en);
	if (g_env.log && total <= VH_LOG_FIRST)
		g_env.log("voice in a host: event 0x%x for baby %s (in %s, room %s) dropped: the area being viewed is %s%s", ev, me, hn, an, en,
		          total == VH_LOG_FIRST ? " (the first 5 are logged here; the trace has every one)" : "");
}

static VhAct prepare(const void *self, int ev, void **roomOut)
{
	void *room, *area, *roomArea = NULL, *here = NULL;
	*roomOut = NULL;
	__try {
		const void *host = in_host(self);
		VhWhy why;
		g_st.voiceCalls++;
		if (!host)            { g_st.noHost++; return VH_PASS; }
		area = host_area(self);
		if (area) {
			g_st.inRoom++;
			if (not_here(area, &here)) { g_st.droppedRoom++; drop_line(self, ev, host, area, here); return VH_DROP; }
			return VH_PASS;
		}
		if (g_env.noStandIn) return VH_PASS;
		room = find_room(self, &why, &roomArea);
		if (!room) { g_st.refused++; write_line(self, ev, host, NULL, why); return VH_PASS; }
		if (not_here(roomArea, &here)) { g_st.droppedHosted++; drop_line(self, ev, host, roomArea, here); return VH_DROP; }
		g_st.letThrough++;
		write_line(self, ev, host, room, VH_OK);
		*roomOut = room;
		return VH_STAND_IN;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		if (g_st.faults++ == 0 && g_env.log)
			g_env.log("voice in a host: a read faulted (first time; counted from here on); the game's own PushEvent still ran, unchanged");
		*roomOut = NULL;
		return VH_PASS;
	}
}

#define VH_QUIET_MS  30000u
#define VH_QUIET_N   16u
struct QuietRec { const void *self; int ev; unsigned last, quiet; };
static QuietRec g_quiet[VH_QUIET_N];
static unsigned g_quietNext;

static bool is_baby_event(int ev)
{
	unsigned k;
	for (k = 0; k < g_env.nBabyEvents; k++) if (g_env.babyEvents[k] == ev) return true;
	return false;
}

static void baby_line(const void *self, int ev, const void *host, const void *room, VhWhy why)
{
	char me[40], hn[VH_NAME], rn[VH_NAME]; unsigned k, t; QuietRec *q = NULL;
	if (!g_env.note) return;
	t = g_env.now();
	for (k = 0; k < VH_QUIET_N; k++) if (g_quiet[k].self == self && g_quiet[k].ev == ev) { q = &g_quiet[k]; break; }
	if (q && t - q->last < VH_QUIET_MS) { q->quiet++; g_st.babyLinesQuiet++; return; }
	if (!q) { q = &g_quiet[g_quietNext++ % VH_QUIET_N]; q->self = self; q->ev = ev; q->quiet = 0; }
	hexbytes((const char *)self + OFF_Sprite_GUID, 16, me, sizeof(me));
	class_name(host, hn, sizeof(hn));
	if (room) class_name(room, rn, sizeof(rn)); else { rn[0] = '-'; rn[1] = 0; }
	if (why == VH_OK) g_env.note("baby_event_host,%s,event=0x%x,host=%s,room=%s,result=let_through,not_written=%u", me, ev, hn, rn, q->quiet);
	else              g_env.note("baby_event_host,%s,event=0x%x,host=%s,room=-,result=refused,why=%s,not_written=%u", me, ev, hn, VH_WHY_TEXT[why], q->quiet);
	q->last = t; q->quiet = 0;
}

static void *prepare_baby(const void *self, int ev)
{
	void *room = NULL;
	__try {
		const void *host = in_host(self);
		VhWhy why;
		if (!host || host_area(self)) return NULL;
		g_st.babyCalls++;
		if (!g_env.babyEventOk(self)) { g_st.babyNotOk++; return NULL; }
		room = find_room(self, &why, NULL);
		if (room) g_st.babyLetThrough++; else g_st.babyRefused++;
		baby_line(self, ev, host, room, why);
		return room;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		if (g_st.faults++ == 0 && g_env.log)
			g_env.log("voice in a host: a read faulted (first time; counted from here on); the game's own PushEvent still ran, unchanged");
		return NULL;
	}
}

static int call_fault_filter(void) { g_st.callFaults++; return EXCEPTION_CONTINUE_SEARCH; }

static void __fastcall hk_push(void *self, void *edx, int ev, void *a, void *b)
{
	void **cell, *saved, *room = NULL; VhAct act = VH_PASS;
	if (ev >= g_env.firstEvent && ev <= g_env.lastEvent) act = prepare(self, ev, &room);
	else if (g_env.nBabyEvents && is_baby_event(ev)) room = prepare_baby(self, ev);
	if (act == VH_DROP) return;
	if (!room) {
		((PushFn)g_orig)(self, edx, ev, a, b);
		return;
	}
	cell  = (void **)((char *)self + OFF_Alpo_InHost);
	saved = *cell;
	__try {
		__try {
			*cell = room;
			((PushFn)g_orig)(self, edx, ev, a, b);
		}
		__finally { *cell = saved; }
	}
	__except (call_fault_filter()) { }
}

bool voicehost_install(const VoiceHostEnv &env, char *why, unsigned cap)
{
	PatchResult r;
	if (g_installed) { if (why && cap) _snprintf(why, cap, "already installed"); return false; }
	if (!env.vtable || !env.stockPush || !env.inHostArea || !env.inHostAlpo || (env.firstEvent > env.lastEvent && !env.nBabyEvents)) {
		if (why && cap) _snprintf(why, cap, "incomplete environment");
		return false;
	}
	if (env.noStandIn && !env.herePtr && env.firstEvent <= env.lastEvent) {
		if (why && cap) _snprintf(why, cap, "noStandIn without herePtr leaves nothing for the voice events to do");
		return false;
	}
	if (env.nBabyEvents && (!env.babyEvents || env.nBabyEvents > 8 || !env.babyEventOk || !env.now)) {
		if (why && cap) _snprintf(why, cap, "baby events: the list, its gate or the clock is missing (or more than 8 events)");
		return false;
	}
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); g_whyLogged = 0; g_hereOff = false; g_orig = NULL;
	memset(g_quiet, 0, sizeof(g_quiet)); g_quietNext = 0;
	g_patch[0].name = "BabySprite::PushEvent"; g_patch[0].slot = env.slotPush;
	g_patch[0].expect = env.stockPush;         g_patch[0].replacement = (void *)hk_push; g_patch[0].savedOrig = &g_orig;
	r = patch_slots_install(env.vtable, env.nslots, g_patch, 1, why, cap);
	if (r != PATCH_OK) return false;
	g_installed = true;
	if (g_env.note && env.firstEvent <= env.lastEvent)
		g_env.note("voice_host,,note=installed on slot %u (BabySprite::PushEvent); events 0x%x..0x%x reach a baby in another sprite", env.slotPush, env.firstEvent, env.lastEvent);
	if (g_env.note && env.herePtr && env.firstEvent <= env.lastEvent)
		g_env.note("voice_host,,note=voice_here_only on: a voice event to a baby whose room is not the area being viewed (the Area* at %p) is dropped%s", (void *)env.herePtr, env.noStandIn ? "; a baby in another sprite is not let through (voice_in_host=0)" : "");
	if (g_env.note && env.nBabyEvents)
		g_env.note("baby_event_host,,note=installed on slot %u; %u baby events reach a baby in another sprite when the gate allows", env.slotPush, env.nBabyEvents);
	return true;
}

bool voicehost_holds(char *why, unsigned cap)
{
	if (!g_installed) { if (why && cap) _snprintf(why, cap, "not installed"); return false; }
	return patch_slots_hold(g_env.vtable, g_env.nslots, g_patch, 1, why, cap);
}

void voicehost_stats(VoiceHostStats *s) { *s = g_st; }

void voicehost_remove(void)
{
	if (!g_installed) return;
	patch_slots_remove(g_env.vtable, g_env.nslots, g_patch, 1);
	g_installed = false;
}
