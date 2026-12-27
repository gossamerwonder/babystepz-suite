#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "trace.h"

#pragma intrinsic(_ReturnAddress)

static TraceEnv   g_env;
static HANDLE     g_csv = INVALID_HANDLE_VALUE;
static void      *g_orig[TH_COUNT];
static SlotPatch  g_patch[TH_COUNT];
static bool       g_installed = false;
static unsigned   g_calls[TH_COUNT], g_faults[TH_COUNT];
const char *const TRACE_HOOK_NAME[TH_COUNT] = {
	"LearnByReinforcement", "DispatchEmotions", "SetWhenLastInteractedWithOtherBaby",
	"SetRelationshipValueToOtherBaby", "EventBaby",
	"ReactToVoiceInterpretation", "HandleRewarded", "HandleDisciplined", "HandleBiorhythms" };
#define HOOK_NAME TRACE_HOOK_NAME

typedef void (__fastcall *FnLearn)(void *self, void *edx, void *token, unsigned positive, unsigned small_, unsigned fourth);
typedef void (__fastcall *FnTok)(void *self, void *edx, void *token);
typedef void (__fastcall *FnPtrInt)(void *self, void *edx, void *p, unsigned v);
typedef void (__fastcall *FnInt)(void *self, void *edx, unsigned v);
typedef void (__fastcall *FnReward)(void *self, void *edx, void *a, void *b, unsigned small_, unsigned fourth);
typedef void (__fastcall *FnDiscipline)(void *self, void *edx, void *a, void *b, unsigned small_);
typedef void (__fastcall *FnVoid)(void *self, void *edx);

static void csv(const char *fmt, ...)
{
	char body[1500], line[1600]; va_list ap; int n; SYSTEMTIME st; DWORD wr;
	if (g_csv == INVALID_HANDLE_VALUE) return;
	va_start(ap, fmt); n = _vsnprintf(body, sizeof(body) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(body) - 1; body[n] = 0;
	GetLocalTime(&st);
	n = _snprintf(line, sizeof(line) - 1, "%lu,%02d:%02d:%02d,%s\r\n", GetTickCount(), st.wHour, st.wMinute, st.wSecond, body);
	if (n < 0) n = sizeof(line) - 1;
	WriteFile(g_csv, line, (DWORD)n, &wr, NULL);
}

static void hexbytes(const void *p, unsigned n, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; const unsigned char *b = (const unsigned char *)p; unsigned i, o = 0;
	for (i = 0; i < n && o + 3 < cap; i++) { out[o++] = D[b[i] >> 4]; out[o++] = D[b[i] & 15]; }
	out[o] = 0;
}

static unsigned rebased(const void *p)
{
	const unsigned char *b = (const unsigned char *)p;
	if (g_env.preferredBase && g_env.moduleBase && b >= g_env.moduleBase && b < g_env.moduleBase + g_env.moduleSize)
		return (unsigned)(b - g_env.moduleBase) + g_env.preferredBase;
	return (unsigned)(UINT_PTR)p;
}

static unsigned vcall0(const void *obj, unsigned slot)
{
	typedef unsigned (__fastcall *F)(const void *self, void *edx);
	return ((F)(*(void ***)obj)[slot])(obj, 0);
}

static bool tr_mem(const void *p, size_t len, bool exec)
{
	MEMORY_BASIC_INFORMATION mbi; const char *start = (const char *)p, *end = start + len;
	if (!p || end < start) return false;
	while (start < end) {
		if (!VirtualQuery(start, &mbi, sizeof(mbi))) return false;
		if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
		if (exec && !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
		start = (const char *)mbi.BaseAddress + mbi.RegionSize;
	}
	return true;
}

static bool tr_callable(const void *obj, unsigned slot)
{
	void *const *vt;
	if (!tr_mem(obj, sizeof(void *), false)) return false;
	vt = *(void *const *const *)obj;
	if (!tr_mem(vt + slot, sizeof(void *), false)) return false;
	return tr_mem(vt[slot], 1, true);
}

static bool tr_listed(const void *s)
{
	const char *vec = (const char *)g_env.spriteList; void *const *data; int n, i;
	if (!vec) return true;
	if (!tr_mem(vec, 2 * sizeof(void *), false)) return false;
	data = *(void *const *const *)vec; n = *(const int *)(vec + sizeof(void *));
	if (!data || n <= 0 || n > 0x100000 || !tr_mem(data, (size_t)n * sizeof(void *), false)) return false;
	for (i = 0; i < n; i++) if (data[i] == s) return true;
	return false;
}

static void describe(const void *s, char *out, unsigned cap)
{
	char g[40];
	if (!s) { _snprintf(out, cap, "null"); return; }
	if (g_env.emptySpriteCell && s == *g_env.emptySpriteCell) { _snprintf(out, cap, "empty"); return; }
	if (!tr_listed(s)) { _snprintf(out, cap, "gone %08X", (unsigned)(UINT_PTR)s); out[cap - 1] = 0; return; }
	if (!tr_mem((const char *)s + OFF_Sprite_GUID, 16, false) || !tr_callable(s, VSLOT_GetClassID) || !tr_callable(s, VSLOT_IsBaby)) {
		_snprintf(out, cap, "unreadable %08X", (unsigned)(UINT_PTR)s); out[cap - 1] = 0; return;
	}
	hexbytes((const char *)s + OFF_Sprite_GUID, 16, g, sizeof(g));
	_snprintf(out, cap, "vt:%08X cls:%d baby:%u guid:%s", rebased(*(void **)s),
	          (int)(short)vcall0(s, VSLOT_GetClassID), vcall0(s, VSLOT_IsBaby) & 0xff, g);
	out[cap - 1] = 0;
}

static void self_guid(const void *self, char *out, unsigned cap)
{
	hexbytes((const char *)self + OFF_Sprite_GUID, 16, out, cap);
}

#define TOKEN_INT(t)  (*(int *)((char *)(t) + OFF_Token_Int))
#define TOKEN_S1(t)   (*(void **)((char *)(t) + OFF_Token_Sprite1))
#define TOKEN_S2(t)   (*(void **)((char *)(t) + OFF_Token_Sprite2))

static void tr_learn(void *self, void *tok, unsigned pos, unsigned sm, unsigned fourth, void *ra)
{
	char me[40], a[120], b[120], raw[2 * 0x30 + 4];
	self_guid(self, me, sizeof(me));
	describe(TOKEN_S1(tok), a, sizeof(a)); describe(TOKEN_S2(tok), b, sizeof(b));
	hexbytes(tok, 0x30, raw, sizeof(raw));
	csv("learn,%s,goal=%d,positive=%u,small=%u,fourth=%u,caller=%08X,s1=[%s],s2=[%s],raw=%s",
	    me, TOKEN_INT(tok), pos & 0xff, sm & 0xff, fourth & 0xff, rebased(ra), a, b, raw);
}

struct Seen { const void *self, *tok; int id, type, life; };
static Seen g_seen[256]; static unsigned g_seenNext;

static bool emotion_is_new(const void *self, const void *tok, int id, int type, int life)
{
	unsigned i;
	for (i = 0; i < 256; i++) {
		Seen &s = g_seen[i];
		if (s.self != self || s.tok != tok) continue;
		bool fresh = s.id != id || s.type != type || life > s.life;
		s.id = id; s.type = type; s.life = life;
		return fresh;
	}
	Seen &n = g_seen[g_seenNext++ & 255];
	n.self = self; n.tok = tok; n.id = id; n.type = type; n.life = life;
	return true;
}

static void running_goal(const void *self, char *out, unsigned cap)
{
	char a[120], b[120]; const void *gm, *tok;
	gm  = *(const void *const *)((const char *)self + OFF_Baby_GoalManager);
	tok = gm ? (const void *)(UINT_PTR)vcall0(gm, VSLOT_GoalManager_GetActiveGoalToken) : NULL;
	if (!tok) { _snprintf(out, cap, ",goal=none"); out[cap - 1] = 0; return; }
	describe(TOKEN_S1(tok), a, sizeof(a)); describe(TOKEN_S2(tok), b, sizeof(b));
	_snprintf(out, cap, ",goal=%d,gs1=[%s],gs2=[%s]", TOKEN_INT(tok), a, b); out[cap - 1] = 0;
}

static void tr_emotion(void *self, void *tok)
{
	char me[40], a[120], b[120], g[280]; char *t = (char *)tok;
	int type = TOKEN_INT(tok), id = *(int *)(t + OFF_Emotion_Id), life = *(int *)(t + OFF_Emotion_Lifetime);
	if (!emotion_is_new(self, tok, id, type, life)) return;
	self_guid(self, me, sizeof(me));
	describe(TOKEN_S1(tok), a, sizeof(a)); describe(TOKEN_S2(tok), b, sizeof(b));
	running_goal(self, g, sizeof(g));
	csv("emotion,%s,type=%d,id=%d,priority=%d,strength=%d,lifetime=%d,decay=%d,flag=%u,s1=[%s],s2=[%s]%s",
	    me, type, id, *(int *)(t + OFF_Emotion_Priority), *(int *)(t + OFF_Emotion_Strength), life,
	    *(int *)(t + OFF_Emotion_DecayType), (unsigned)*(unsigned char *)(t + OFF_Emotion_Flag), a, b, g);
}

static void tr_interact(void *self, void *other, unsigned when, void *ra)
{
	char me[40], o[120];
	self_guid(self, me, sizeof(me)); describe(other, o, sizeof(o));
	csv("interact,%s,caller=%08X,when=%u,other=[%s]", me, rebased(ra), when, o);
}

static void tr_setrel(void *self, void *other, int value, void *ra)
{
	char me[40], o[120];
	self_guid(self, me, sizeof(me)); describe(other, o, sizeof(o));
	csv("setrel,%s,caller=%08X,value=%d,other=[%s]", me, rebased(ra), value, o);
}

struct EbCount { const void *self, *s1, *s2; int event; unsigned n; char me[40], a[120], b[120]; };
static EbCount  g_eb[256];
static unsigned g_ebUsed, g_ebOverflow;
static DWORD    g_ebSince;

static void tr_eventbaby(void *self, void *tok)
{
	const void *s1 = TOKEN_S1(tok), *s2 = TOKEN_S2(tok); int ev = TOKEN_INT(tok); unsigned i;
	for (i = 0; i < g_ebUsed; i++) {
		EbCount &c = g_eb[i];
		if (c.self == self && c.event == ev && c.s1 == s1 && c.s2 == s2) { c.n++; return; }
	}
	if (g_ebUsed == sizeof(g_eb) / sizeof(g_eb[0])) { g_ebOverflow++; return; }
	EbCount &c = g_eb[g_ebUsed];
	self_guid(self, c.me, sizeof(c.me));
	describe(s1, c.a, sizeof(c.a)); describe(s2, c.b, sizeof(c.b));
	c.self = self; c.s1 = s1; c.s2 = s2; c.event = ev; c.n = 1;
	g_ebUsed++;
}

#define GT_GAP_MS    2000u
#define GT_BABIES    16u
#define GT_CELLS     512u
struct GtBaby { unsigned char guid[16]; char me[40]; DWORD last; int goal; };
struct GtCell { unsigned baby; int goal; unsigned ms; };
static GtBaby   g_gtBaby[GT_BABIES];
static unsigned g_gtBabies, g_gtLostBabies;
static GtCell   g_gt[GT_CELLS];
static unsigned g_gtUsed, g_gtLostMs;

static DWORD clock_ms(void) { return g_env.now ? (DWORD)g_env.now() : GetTickCount(); }

static int running_goal_id(const void *self)
{
	const void *gm, *tok;
	gm  = *(const void *const *)((const char *)self + OFF_Baby_GoalManager);
	tok = gm ? (const void *)(UINT_PTR)vcall0(gm, VSLOT_GoalManager_GetActiveGoalToken) : NULL;
	return tok ? TOKEN_INT(tok) : -1;
}

static void tr_goal_time(const void *self)
{
	const unsigned char *guid = (const unsigned char *)self + OFF_Sprite_GUID;
	DWORD now = clock_ms(), dt; unsigned b, i;
	for (b = 0; b < g_gtBabies; b++) if (!memcmp(g_gtBaby[b].guid, guid, 16)) break;
	if (b == g_gtBabies) {
		if (b == GT_BABIES) { g_gtLostBabies++; return; }
		GtBaby &n = g_gtBaby[b];
		memcpy(n.guid, guid, 16); self_guid(self, n.me, sizeof(n.me));
		n.last = now; n.goal = running_goal_id(self);
		g_gtBabies++;
		return;
	}
	GtBaby &x = g_gtBaby[b];
	dt = now - x.last;
	if (dt && dt <= GT_GAP_MS) {
		for (i = 0; i < g_gtUsed; i++) if (g_gt[i].baby == b && g_gt[i].goal == x.goal) break;
		if (i < g_gtUsed) g_gt[i].ms += dt;
		else if (g_gtUsed < GT_CELLS) { g_gt[i].baby = b; g_gt[i].goal = x.goal; g_gt[i].ms = dt; g_gtUsed++; }
		else g_gtLostMs += dt;
	}
	x.last = now; x.goal = running_goal_id(self);
}

static void tr_voice(void *self, int concept, void *ra)
{
	char me[40];
	self_guid(self, me, sizeof(me));
	csv("voice,%s,concept=%d,caller=%08X", me, concept, rebased(ra));
}

static void tr_reward(void *self, void *a, void *b, unsigned sm, unsigned fourth, void *ra)
{
	char me[40], x[120], y[120];
	self_guid(self, me, sizeof(me)); describe(a, x, sizeof(x)); describe(b, y, sizeof(y));
	csv("reward,%s,small=%u,fourth=%u,caller=%08X,s1=[%s],s2=[%s]", me, sm & 0xff, fourth & 0xff, rebased(ra), x, y);
}

static void tr_discipline(void *self, void *a, void *b, unsigned sm, void *ra)
{
	char me[40], x[120], y[120];
	self_guid(self, me, sizeof(me)); describe(a, x, sizeof(x)); describe(b, y, sizeof(y));
	csv("discipline,%s,small=%u,caller=%08X,s1=[%s],s2=[%s]", me, sm & 0xff, rebased(ra), x, y);
}

static void fault(TraceHook h)
{
	if (g_faults[h]++ == 0) {
		csv("fault,,hook=%s,note=a read faulted; the game's own function was still called", HOOK_NAME[h]);
		if (g_env.log) g_env.log("trace: a read faulted in the %s hook (first time; counted from here on)", HOOK_NAME[h]);
	}
}

static void __fastcall hk_learn(void *self, void *, void *tok, unsigned pos, unsigned sm, unsigned fourth)
{
	void *ra = _ReturnAddress();
	g_calls[TH_LEARN]++;
	__try { tr_learn(self, tok, pos, sm, fourth, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_LEARN); }
	((FnLearn)g_orig[TH_LEARN])(self, 0, tok, pos, sm, fourth);
}

static void __fastcall hk_emotion(void *self, void *, void *tok)
{
	g_calls[TH_EMOTION]++;
	__try { tr_emotion(self, tok); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_EMOTION); }
	((FnTok)g_orig[TH_EMOTION])(self, 0, tok);
}

static void *g_interactRa;

static void __fastcall hk_interact(void *self, void *, void *other, unsigned when)
{
	void *ra = _ReturnAddress(), *prev = g_interactRa;
	g_calls[TH_INTERACT]++;
	__try { tr_interact(self, other, when, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_INTERACT); }
	g_interactRa = ra;
	((FnPtrInt)g_orig[TH_INTERACT])(self, 0, other, when);
	g_interactRa = prev;
}

static void __fastcall hk_setrel(void *self, void *, void *other, unsigned value)
{
	void *ra = _ReturnAddress();
	g_calls[TH_SETREL]++;
	__try { tr_setrel(self, other, (int)value, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_SETREL); }
	((FnPtrInt)g_orig[TH_SETREL])(self, 0, other, value);
}

static void __fastcall hk_eventbaby(void *self, void *, void *tok, unsigned arg)
{
	g_calls[TH_EVENTBABY]++;
	__try { tr_eventbaby(self, tok); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_EVENTBABY); }
	((FnPtrInt)g_orig[TH_EVENTBABY])(self, 0, tok, arg);
	if (g_env.countFlushMs && GetTickCount() - g_ebSince >= g_env.countFlushMs) trace_flush_counts();
}

static void __fastcall hk_bio(void *self, void *)
{
	g_calls[TH_BIO]++;
	__try { tr_goal_time(self); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_BIO); }
	((FnVoid)g_orig[TH_BIO])(self, 0);
	if (g_env.countFlushMs && GetTickCount() - g_ebSince >= g_env.countFlushMs) trace_flush_counts();
}

static void __fastcall hk_voice(void *self, void *, unsigned concept)
{
	void *ra = _ReturnAddress();
	g_calls[TH_VOICE]++;
	__try { tr_voice(self, (int)concept, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_VOICE); }
	((FnInt)g_orig[TH_VOICE])(self, 0, concept);
}

static void __fastcall hk_reward(void *self, void *, void *a, void *b, unsigned sm, unsigned fourth)
{
	void *ra = _ReturnAddress();
	g_calls[TH_REWARD]++;
	__try { tr_reward(self, a, b, sm, fourth, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_REWARD); }
	((FnReward)g_orig[TH_REWARD])(self, 0, a, b, sm, fourth);
}

static void __fastcall hk_discipline(void *self, void *, void *a, void *b, unsigned sm)
{
	void *ra = _ReturnAddress();
	g_calls[TH_DISCIPLINE]++;
	__try { tr_discipline(self, a, b, sm, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(TH_DISCIPLINE); }
	((FnDiscipline)g_orig[TH_DISCIPLINE])(self, 0, a, b, sm);
}

static void *const HOOK_FN[TH_COUNT] = { (void *)hk_learn, (void *)hk_emotion, (void *)hk_interact, (void *)hk_setrel, (void *)hk_eventbaby,
                                         (void *)hk_voice, (void *)hk_reward, (void *)hk_discipline, (void *)hk_bio };

bool trace_install(const TraceEnv &env, char *why, unsigned cap)
{
	unsigned i; PatchResult r; LARGE_INTEGER size;
	if (g_installed) { if (why && cap) _snprintf(why, cap, "already installed"); return false; }
	g_env = env;
	for (i = 0; i < TH_COUNT; i++) {
		g_patch[i].name = HOOK_NAME[i]; g_patch[i].slot = env.slot[i];
		g_patch[i].expect = env.stock[i]; g_patch[i].replacement = HOOK_FN[i]; g_patch[i].savedOrig = &g_orig[i];
		g_calls[i] = g_faults[i] = 0;
	}
	memset(g_seen, 0, sizeof(g_seen)); g_seenNext = 0;
	g_ebUsed = g_ebOverflow = 0; g_ebSince = GetTickCount();
	g_gtBabies = g_gtLostBabies = g_gtUsed = g_gtLostMs = 0;
	g_csv = CreateFileA(env.csvPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (g_csv == INVALID_HANDLE_VALUE) { if (why && cap) _snprintf(why, cap, "cannot open %s (%lu)", env.csvPath, GetLastError()); return false; }
	if (GetFileSizeEx(g_csv, &size) && size.QuadPart == 0) {
		static const char head[] = "tick_ms,clock,kind,baby_guid,details...\r\n"; DWORD wr;
		WriteFile(g_csv, head, sizeof(head) - 1, &wr, NULL);
	}
	r = patch_slots_install(env.vtable, env.nslots, g_patch, TH_COUNT, why, cap);
	if (r != PATCH_OK) { CloseHandle(g_csv); g_csv = INVALID_HANDLE_VALUE; return false; }
	g_installed = true;
	csv("session,,note=trace installed; every line below is an observation and the game's own function ran unchanged");
	return true;
}

bool trace_holds(char *why, unsigned cap)
{
	if (!g_installed) { if (why && cap) _snprintf(why, cap, "not installed"); return false; }
	return patch_slots_hold(g_env.vtable, g_env.nslots, g_patch, TH_COUNT, why, cap);
}

void *trace_passes_to(unsigned slot, const void *current)
{
	unsigned i;
	if (!g_installed) return NULL;
	for (i = 0; i < TH_COUNT; i++)
		if (g_patch[i].slot == slot && current == HOOK_FN[i]) return g_orig[i];
	return NULL;
}

void *trace_caller(unsigned slot)
{
	if (!g_installed || slot != g_patch[TH_INTERACT].slot) return NULL;
	return g_interactRa;
}

void trace_stats(unsigned calls[TH_COUNT], unsigned faults[TH_COUNT])
{
	unsigned i;
	for (i = 0; i < TH_COUNT; i++) { calls[i] = g_calls[i]; faults[i] = g_faults[i]; }
}

void trace_note(const char *fmt, ...)
{
	char body[1400]; va_list ap; int n;
	if (!g_installed) return;
	va_start(ap, fmt); n = _vsnprintf(body, sizeof(body) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(body) - 1; body[n] = 0;
	csv("%s", body);
}

void trace_describe(const void *s, char *out, unsigned cap)
{
	if (!cap) return;
	if (g_installed) { describe(s, out, cap); return; }
	if (!s) { _snprintf(out, cap, "null"); out[cap - 1] = 0; return; }
	if (!tr_mem((const char *)s + OFF_Sprite_GUID, 16, false)) { _snprintf(out, cap, "unreadable %08X", (unsigned)(UINT_PTR)s); out[cap - 1] = 0; return; }
	hexbytes((const char *)s + OFF_Sprite_GUID, 16, out, cap);
}

void trace_flush_counts(void)
{
	unsigned i, secs;
	if (!g_installed) return;
	secs = (GetTickCount() - g_ebSince) / 1000;
	for (i = 0; i < g_ebUsed; i++)
		csv("eventbaby_counts,%s,event=%d,calls=%u,window_s=%u,s1=[%s],s2=[%s]",
		    g_eb[i].me, g_eb[i].event, g_eb[i].n, secs, g_eb[i].a, g_eb[i].b);
	if (g_ebOverflow) csv("eventbaby_counts,,overflow=%u,window_s=%u,note=calls past the 256 kinds counted", g_ebOverflow, secs);
	g_ebUsed = g_ebOverflow = 0; g_ebSince = GetTickCount();
	for (i = 0; i < g_gtUsed; i++)
		csv("goal_time,%s,goal=%d,ms=%u,window_s=%u,clock=421", g_gtBaby[g_gt[i].baby].me, g_gt[i].goal, g_gt[i].ms, secs);
	if (g_gtLostMs || g_gtLostBabies)
		csv("goal_time,,lost_ms=%u,lost_baby_calls=%u,window_s=%u,note=past the %u cells or %u babies counted", g_gtLostMs, g_gtLostBabies, secs, GT_CELLS, GT_BABIES);
	g_gtUsed = g_gtLostMs = g_gtLostBabies = 0;
}

void trace_remove(void)
{
	if (!g_installed) return;
	trace_flush_counts();
	patch_slots_remove(g_env.vtable, g_env.nslots, g_patch, TH_COUNT);
	if (g_csv != INVALID_HANDLE_VALUE) { CloseHandle(g_csv); g_csv = INVALID_HANDLE_VALUE; }
	g_installed = false; g_interactRa = NULL;
}
