#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <intrin.h>
#include "fetch.h"
#include "conceptclass.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void           (__fastcall *AddFn)(void *gm, void *edx, const void *token);
typedef void          *(__fastcall *FnThis)(void *self, void *edx);
typedef unsigned char  (__fastcall *FnBool)(void *self, void *edx);
typedef int            (__fastcall *FnInt1)(void *self, void *edx, int a);
typedef int            (__fastcall *FnInt0)(void *self, void *edx);
typedef int            (__fastcall *FnBio)(void *self, void *edx, void *s, int i);
typedef const int     *(__fastcall *FnGetRect)(void *self, void *edx);
typedef void          *(__fastcall *FnSetRect)(void *self, void *edx, const int *r);
typedef void           (__fastcall *FnDirty)(void *self, void *edx, const int *r, int b);
typedef void           (__fastcall *FnInit)(void *self, void *edx, int enable, void *host);
typedef void          *(__fastcall *FnMoveHere)(void *ob, void *edx, void *s, int a);
typedef void          *(__fastcall *FnMoveHost)(void *ob, void *edx, void *s, void *host, int a);
typedef void          *(__cdecl    *FnDllNew)(int load, const char *name, int dll);
typedef void          *(__cdecl    *FnRtCast)(void *p, int a, const void *src, const void *dst, int b);
typedef unsigned char  (__fastcall *FnCanInst)(void *closet, void *edx, void *rec, void *buf);
typedef void           (__fastcall *ExecFn)(void *self, void *edx, void *chr, void *tok);

static const char *const KIND[FK_COUNT] = { "chest", "closet", "box", "spoon", "bowl", "bottle" };

static FetchEnv   g_env;
static FetchStats g_st;
static bool       g_installed, g_on;
static bool       g_kindOn[FK_COUNT];
static unsigned   g_seed;
static unsigned   g_scanLines;
static bool       g_goalsChecked;
static unsigned   g_headNotes;
static unsigned   g_forceSeq, g_forceAt, g_censusSeq;
static unsigned   g_testSeq, g_testAt;
static unsigned   g_forceMask = FETCH_ALL_KINDS;
static unsigned   g_refuseDumps;
static bool g_noMarkSaid; static unsigned g_searchNotes;
static signed char g_freeCache[128];

static bool slot_is(void *fn, void *stock);
static int  fkind(void *s);
static bool ftier(void *b);
static bool fbottle_ok(void *baby);
static bool baby_hungry(void *baby);
static int  crave_of(void *baby);
static bool crave_match(void *s, int want);
#define HEAD_NOTES    400u
#define HEAD_NOTE_MS  20000u
#define CAP_MAX      64
#define MAX_CAND     24
#define MAX_ITEMS    64
#define EAT_WAIT_MS  9000u
#define BOTTLE_GRAB_TRIES 3u
#define REFUSE_DUMPS 12u
#define CENSUS_LINES 8u
#define CENSUS_PER   3u
#define SEARCH_PEND_MS 10000u
#define SEARCH_NOTES 80u
#define SCAN_LINES   6u

struct Rec {
	void         *self;
	unsigned char guid[16];
	unsigned      lastUse;
	bool          open;
	bool          ever;
	int           kind;
	bool          food;
	void         *container, *item;
	int           phase;
	int           result;
	const char   *why;
	unsigned      since, lastLook, lastEnd, lastFood, lastHeadNote;
	unsigned      lastRelease;
	unsigned      lastFeedEnd;
	void         *bottle;
	int           suckleState;
	unsigned      suckleAt, suckleQueuedAt;
	bool          suckleHeld;
	bool          pickup;
	unsigned      grabTries;
	int           closeGap;
	unsigned      closeAt, closeSince; int closeX, closeY;
	void         *spoonSeen; unsigned spoonSince, spoonChk;
	void         *dockBowl; unsigned fightAt;
	unsigned      biteAt, emptyAt; int bites; bool given, sitNow;
	unsigned      mealNext;
	void         *lastFoodC;
	unsigned      choiceAt;
	bool          shared;
	bool          letGo;
	unsigned      fumbleAt;
	unsigned      seenAt;
	unsigned      hungryAt;
	void         *offerBottle;
	unsigned      offerSince, offerChk, offerNext;
	unsigned      lastHeldNote;
	int           suckleDrive;
	void         *treat;
	unsigned      eatUntil;
	int           headGoal, headPri;
	unsigned      forceSeq;
	unsigned      testSeq, testAt;
	unsigned      probeKey, probeRows;
	int           lastPlanState, lastPlanStep, lastBabyState, lastGoalStatus, lastHolds, lastGap, lastInHost;
	bool          widened;
	int           widenWas;
	unsigned      widenAt, widenRowAt, widenRows;
	bool          horizonSet;
	unsigned char horizonWas;
	struct { bool on; void *c; int kind; bool food; void *item; unsigned at; } pend[2];
	unsigned      lastSearch[2];
	unsigned      wantAt;
	int           wantConcept;
	bool          craving;
	int           craveConcept;
	unsigned      noCryAt;
	unsigned      horizonRows;
	void         *watchItem;
	unsigned      watchSince, watchUntil, watchNext;
};
struct Cand { void *c; int kind; bool food; };
static bool closet_is_guess(void *baby, const Cand *c);
static bool sure_meal(void *baby, const Cand *c);
static bool hungry_blocks(int hg, int hp);
static bool offer_blocks(const Rec *r, int hg, int hp);
static int  drive_of(void *baby);
static void bite(void *baby, Rec *r, unsigned now, bool settle);
static bool funheld(void *s);
static int  retire_release(void *baby, void *item, int ours);
static bool in_fight(void *baby, int hg);
static void end_fight(void *baby, Rec *r, unsigned now, const char *why);
static bool feed_on(void);
static bool cand_feed(const Cand *c);
#define RECS 32
static Rec      g_rec[RECS];
static unsigned g_clock;
static int      g_craveNext = -1;
static bool     g_cryOff;

static void app(char *out, unsigned cap, unsigned *o, const char *fmt, ...);
struct FaultInfo { unsigned code, at, access, target, esp, eax, ecx, edx, esi, edi, ebx, ebp, nstack, stack[6]; };
static FaultInfo g_fi;
#define STACK_SCAN   96u
#define CODE_LO      0x00401000u
#define CODE_HI      0x00800000u

static int fault_filter(EXCEPTION_POINTERS *ep)
{
	memset(&g_fi, 0, sizeof(g_fi));
	if (!ep || !ep->ExceptionRecord) return EXCEPTION_EXECUTE_HANDLER;
	g_fi.code = (unsigned)ep->ExceptionRecord->ExceptionCode;
	g_fi.at = (unsigned)(size_t)ep->ExceptionRecord->ExceptionAddress;
	if (ep->ExceptionRecord->NumberParameters >= 2) { g_fi.access = (unsigned)ep->ExceptionRecord->ExceptionInformation[0]; g_fi.target = (unsigned)ep->ExceptionRecord->ExceptionInformation[1]; }
#ifdef _M_IX86
	if (ep->ContextRecord) {
		const CONTEXT *c = ep->ContextRecord;
		g_fi.esp = c->Esp; g_fi.eax = c->Eax; g_fi.ecx = c->Ecx; g_fi.edx = c->Edx; g_fi.esi = c->Esi; g_fi.edi = c->Edi; g_fi.ebx = c->Ebx; g_fi.ebp = c->Ebp;
		__try {
			const unsigned *sp = (const unsigned *)(size_t)c->Esp; unsigned i;
			for (i = 0; i < STACK_SCAN && g_fi.nstack < 6; i++) if (sp[i] >= CODE_LO && sp[i] < CODE_HI) g_fi.stack[g_fi.nstack++] = sp[i];
		} __except (EXCEPTION_EXECUTE_HANDLER) { }
	}
#endif
	return EXCEPTION_EXECUTE_HANDLER;
}
#define FAULT_FILTER(var) (fault_filter(GetExceptionInformation()), (var) = g_fi.code, EXCEPTION_EXECUTE_HANDLER)

static void where_is(unsigned a, char *out, unsigned cap)
{
	HMODULE h = NULL; char path[MAX_PATH]; const char *base;
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(size_t)a, &h) && h && GetModuleFileNameA(h, path, sizeof(path))) {
		base = strrchr(path, '\\'); base = base ? base + 1 : path;
		_snprintf(out, cap, "%s+0x%X", base, a - (unsigned)(size_t)h);
	} else _snprintf(out, cap, "in no module");
	out[cap - 1] = 0;
}

static void fault_text(char *out, unsigned cap)
{
	char w[96]; unsigned o = 0, i;
	if (!g_fi.code) { _snprintf(out, cap, "no details were kept"); out[cap - 1] = 0; return; }
	where_is(g_fi.at, w, sizeof(w));
	out[0] = 0;
	app(out, cap, &o, "at %08X (%s)", g_fi.at, w);
	if (g_fi.code == 0xC0000005u) app(out, cap, &o, " %s %08X", g_fi.access == 0 ? "reading" : g_fi.access == 1 ? "writing" : "executing", g_fi.target);
	app(out, cap, &o, "; eax %08X ecx %08X edx %08X ebx %08X esi %08X edi %08X ebp %08X esp %08X", g_fi.eax, g_fi.ecx, g_fi.edx, g_fi.ebx, g_fi.esi, g_fi.edi, g_fi.ebp, g_fi.esp);
	if (g_fi.nstack) { app(out, cap, &o, "; game code addresses on the stack:"); for (i = 0; i < g_fi.nstack; i++) app(out, cap, &o, " %08X", g_fi.stack[i]); }
}

static void fault(const char *where, unsigned code)
{
	char fi[480]; fault_text(fi, sizeof(fi));
	g_on = false; g_st.faults++;
	if (g_env.log) g_env.log("fetch: exception 0x%08X in %s (%s); toy and treat fetch is OFF for the rest of this session (the two classes' Execute slots end any goal of ours at once)", code, where, fi);
	if (g_env.note) g_env.note("fault,,piece=fetch,code=%08X,note=off for this session (in %s; %s)", code, where, fi);
}

#define TICK_FAULTS_MAX 3u
static unsigned g_tickFaults;

static void kind_off(int k, const char *where, unsigned code)
{
	if (!g_kindOn[k]) return;
	g_kindOn[k] = false; g_st.kindOff[k]++; g_st.faults++;
	if (g_env.log) g_env.log("fetch: exception 0x%08X in %s; fetching from a %s is OFF for the rest of this session", code, where, KIND[k]);
	if (g_env.note) g_env.note("fault,,piece=fetch_%s,code=%08X,note=off for this session (in %s)", KIND[k], code, where);
}

static void guid_hex(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static bool listed(const void *s)
{
	const char *vec = (const char *)g_env.fastList; void **data; int n, i;
	if (!vec) return true;
	data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
	if (!data || n <= 0) return false;
	for (i = 0; i < n; i++) if (data[i] == s) return true;
	return false;
}

static void describe(const void *s, char *out, unsigned cap)
{
	__try {
		if (!s || (g_env.emptyCell && s == *g_env.emptyCell)) { _snprintf(out, cap, "-"); out[cap - 1] = 0; return; }
		if (!listed(s)) { _snprintf(out, cap, "gone %08X", (unsigned)(size_t)s); out[cap - 1] = 0; return; }
		if (g_env.describe) { g_env.describe(s, out, cap); return; }
		guid_hex(s, out, cap);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { _snprintf(out, cap, "unreadable %08X", (unsigned)(size_t)s); out[cap - 1] = 0; }
}

static unsigned rnd(void)
{
	if (g_env.rnd) return g_env.rnd();
	if (!g_seed) g_seed = g_env.now ? g_env.now() | 1u : 0x9E3779B9u;
	g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5;
	return g_seed;
}

static void app(char *out, unsigned cap, unsigned *o, const char *fmt, ...)
{
	va_list ap; int n;
	if (*o + 1 >= cap) return;
	va_start(ap, fmt); n = _vsnprintf(out + *o, cap - *o - 1, fmt, ap); va_end(ap);
	if (n < 0) n = (int)(cap - *o - 1);
	*o += (unsigned)n; out[*o] = 0;
}

static const char *const GATE_TEXT[FG_COUNT] = { "stage below the minimum", "not in the viewed room", "in a chair, crib or lap", "held by the hand", "holding something", "resting after a trip" };

static Rec *rec_of(void *self, bool create)
{
	unsigned i, oldest = 0; const unsigned char *g = (const unsigned char *)self + g_env.offGuid;
	for (i = 0; i < RECS; i++) {
		if (g_rec[i].self != self) continue;
		if (memcmp(g_rec[i].guid, g, 16)) break;
		g_rec[i].lastUse = ++g_clock;
		return &g_rec[i];
	}
	if (!create) return NULL;
	if (i == RECS) {
		for (i = 0; i < RECS; i++) if (!g_rec[i].self) break;
		if (i == RECS) {
			for (i = 1; i < RECS; i++) if (g_rec[i].lastUse < g_rec[oldest].lastUse) oldest = i;
			i = oldest;
		}
	}
	memset(&g_rec[i], 0, sizeof(Rec));
	g_rec[i].self = self; memcpy(g_rec[i].guid, g, 16); g_rec[i].lastUse = ++g_clock;
	g_rec[i].craveConcept = -1;
	return &g_rec[i];
}

static int   goal_of(const char *t) { return AT(t, g_env.offTokGoal, int); }
static bool  is_ours(int g)         { return g >= 0 && (g == g_env.goalToy || g == g_env.goalFood); }
static bool  marked(const char *t)  { return AT(t, g_env.offTokMark, int) == g_env.mark && is_ours(goal_of(t)); }
static char *place(char *q, int i)  { return q + (unsigned)i * g_env.goalStride; }
static bool  is_real(const void *s) { return s && !(g_env.emptyCell && s == *g_env.emptyCell); }

static char *queue_of(void *baby, void **gmOut, int *cap)
{
	void *gm = AT(baby, g_env.offGoalManager, void *); char *q; int c;
	*cap = 0; if (gmOut) *gmOut = gm;
	if (!gm) return NULL;
	q = AT(gm, g_env.offGoals, char *); c = AT(gm, g_env.offGoalCount, int);
	if (!q || c < 2) return NULL;
	*cap = c > CAP_MAX ? CAP_MAX : c;
	return q;
}

static int find_goal(char *q, int cap, int goal, bool onlyMine)
{
	int i, g;
	for (i = 0; i < cap; i++) {
		g = goal_of(place(q, i));
		if (g == -1) break;
		if (g == goal && (!onlyMine || marked(place(q, i)))) return i;
	}
	return -1;
}

static const int *rect_of(void *s)
{
	return ((FnGetRect)(*(void ***)s)[g_env.vslotGetRect])(s, 0);
}

static int rect_gap(const int *a, const int *b)
{
	int g = 0, d;
	d = a[0] - b[2]; if (d > g) g = d;
	d = b[0] - a[2]; if (d > g) g = d;
	d = a[1] - b[3]; if (d > g) g = d;
	d = b[1] - a[3]; if (d > g) g = d;
	return g;
}

static long dist2(const int *a, const int *b)
{
	long dx = ((long)a[0] + a[2]) / 2 - ((long)b[0] + b[2]) / 2, dy = ((long)a[1] + a[3]) / 2 - ((long)b[1] + b[3]) / 2;
	return dx * dx + dy * dy;
}

static bool hosted_by(void *s, void *container)
{
	return ((FnThis)g_env.fnInHostAlpo)(s, 0) == container;
}

static int hosted_items(void *container, void **out, int max)
{
	const char *vec = (const char *)g_env.fastList; void **data = *(void ***)(vec + 0); int n = *(int *)(vec + 4), i, k = 0;
	if (!data || n <= 0) return 0;
	for (i = 0; i < n && k < max; i++) {
		void *s = data[i];
		if (!s || s == container) continue;
		if (hosted_by(s, container)) out[k++] = s;
	}
	return k;
}

struct ClosetView { int page, perPage, count; char *list; int *countdown; char *cells, *placeR; unsigned char *flags; };

static bool closet_view(void *c, ClosetView *v)
{
	v->page = AT(c, g_env.offClPage, int); v->perPage = AT(c, g_env.offClPerPage, int); v->count = AT(c, g_env.offClCount, int);
	v->list = AT(c, g_env.offClList, char *); v->countdown = AT(c, g_env.offClCountdown, int *);
	v->cells = AT(c, g_env.offClCells, char *); v->placeR = AT(c, g_env.offClPlace, char *); v->flags = AT(c, g_env.offClFlags, unsigned char *);
	if (v->perPage < 1 || v->perPage > 64 || v->page < 0 || v->page > 100000 || v->count < 0 || v->count > 1000000) return false;
	return v->list && v->countdown && v->cells && v->placeR && v->flags;
}

static bool cell_shown(const ClosetView *v, int i)
{
	int idx = v->page * v->perPage + i;
	return idx >= 0 && idx < v->count && v->countdown[i] == 0;
}

static bool closet_has_shown(void *c)
{
	ClosetView v; int i;
	if (!closet_view(c, &v)) return false;
	for (i = 0; i < v.perPage; i++) if (cell_shown(&v, i)) return true;
	return false;
}

static void *pull_closet(void *c, int i, void *baby, const char **why)
{
	ClosetView v; char *rec; int idx; void *raw, *toy = NULL; const int *r; int w, h, nr[4]; const int *P;
	int stage = 0;
	if (!closet_view(c, &v) || !cell_shown(&v, i)) { *why = "cell_not_shown"; return NULL; }
	idx = v.page * v.perPage + i; rec = v.list + (unsigned)idx * g_env.clRecSize;
	__try {
		stage = 1;
		if (!((FnCanInst)g_env.fnToyCanBeInst)(c, 0, rec, g_env.toyNameBuf)) { *why = "not_instantiable"; return NULL; }
		stage = 2;
		raw = ((FnDllNew)g_env.fnDllNew)(2, rec + g_env.offRecName, AT(rec, g_env.offRecDll, int));
		if (!raw) { *why = "dllnew_null"; return NULL; }
		stage = 3;
		toy = ((FnRtCast)g_env.fnRtCast)(raw, 0, g_env.rtSrcType, g_env.rtDstType, 0);
		if (!toy) { *why = "cast_null"; return NULL; }
		stage = 4;
		((FnInit)(*(void ***)toy)[g_env.vslotToyInit])(toy, 0, 1, NULL);
		stage = 5;
		if (g_env.toyDataDst && AT(toy, g_env.offToyData, void *))
			memcpy(g_env.toyDataDst, AT(toy, g_env.offToyData, void *), g_env.toyDataDwords * 4u);
		stage = 6;
		((FnMoveHost)g_env.fnMoveToHost)(g_env.oberon, 0, toy, (char *)c + g_env.offHostSub, -1);
		stage = 7;
		((FnMoveHere)g_env.fnMoveToHere)(g_env.oberon, 0, toy, -1);
		stage = 8;
		v.countdown[i] = g_env.countdownSet;
		v.flags[idx] = 0;
		stage = 9;
		r = rect_of(toy); w = r[2] - r[0]; h = r[3] - r[1];
		P = (const int *)(v.placeR + (unsigned)i * 16u);
		nr[0] = (P[0] + P[2]) / 2 - w / 2; nr[2] = nr[0] + w; nr[3] = P[3]; nr[1] = nr[3] - h;
		if (g_env.closetLand && baby) {
			const int *me = rect_of(baby);
			if (me) { nr[0] = (me[0] + me[2]) / 2 - w / 2; nr[2] = nr[0] + w; nr[3] = me[3]; nr[1] = nr[3] - h; }
		}
		((FnSetRect)(*(void ***)toy)[g_env.vslotSetRect])(toy, 0, nr);
		stage = 10;
		((FnDirty)(*(void ***)c)[g_env.vslotDirty])(c, 0, (const int *)(v.cells + (unsigned)i * 16u), 1);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		static char buf[40];
		_snprintf(buf, sizeof(buf), "fault_at_stage_%d", stage); buf[sizeof(buf) - 1] = 0;
		*why = buf;
		kind_off(FK_CLOSET, "the closet pull", (unsigned)GetExceptionCode());
		return toy && stage >= 7 ? toy : NULL;
	}
	return toy;
}

static void land_at_feet(void *toy, void *baby)
{
	const int *r = rect_of(toy), *me = rect_of(baby); int w, h, nr[4];
	if (!r || !me) return;
	w = r[2] - r[0]; h = r[3] - r[1];
	nr[0] = (me[0] + me[2]) / 2 - w / 2; nr[2] = nr[0] + w; nr[3] = me[3]; nr[1] = nr[3] - h;
	((FnSetRect)(*(void ***)toy)[g_env.vslotSetRect])(toy, 0, nr);
}

#define CAB_MAX 64
struct CabView { int count; char *cells, *place; void **sprites, **film; void *door; bool open; };

static bool is_cabinet_vt(void **vt)
{
	return g_env.stockCabinetClick && g_env.vslotClosetClick && vt && slot_is(vt[g_env.vslotClosetClick], g_env.stockCabinetClick);
}
static bool is_cabinet(void *c)
{
	bool b = false;
	if (!c) return false;
	__try { b = is_cabinet_vt(*(void ***)c); } __except (EXCEPTION_EXECUTE_HANDLER) { b = false; }
	return b;
}

static bool door_open(void *door)
{
	bool o = false;
	if (!door) return true;
	if (!g_env.vslotDoorState || !g_env.stockDoorState) return false;
	__try {
		void **vt = *(void ***)door; void *fn = vt ? vt[g_env.vslotDoorState] : NULL;
		if (fn && slot_is(fn, g_env.stockDoorState)) o = ((FnInt0)fn)(door, 0) == g_env.doorOpenState;
	} __except (EXCEPTION_EXECUTE_HANDLER) { o = false; }
	return o;
}

static bool cab_view(void *c, CabView *v)
{
	v->count = AT(c, g_env.offCabCount, int);
	v->sprites = AT(c, g_env.offCabSprites, void **); v->film = AT(c, g_env.offCabFilm, void **);
	v->cells = AT(c, g_env.offCabCells, char *); v->place = AT(c, g_env.offCabPlace, char *);
	v->door = AT(c, g_env.offCabDoor, void *);
	v->open = false;
	if (v->count < 1 || v->count > CAB_MAX || !v->sprites || !v->film || !v->cells || !v->place) return false;
	v->open = door_open(v->door);
	return true;
}

static void fault_cabinet(const char *where, unsigned code)
{
	g_env.cabinets = 0; g_st.faults++;
	if (g_env.log) g_env.log("fetch: exception 0x%08X %s; the kitchen cabinets are OFF for the rest of this session (a trip already on its way ends as a failed plan; nothing else is switched off)", code, where);
	if (g_env.note) g_env.note("fault,,piece=fetch_cabinet,code=%08X,note=cabinets off for this session", code);
}

static void *pull_cabinet(void *c, int i, void *sprite, void *baby, bool land, bool *landed, const char **why)
{
	CabView v; int stage = 0, d[4], k; unsigned code = 0; const int *cl, *P, *cd, *r;
	*landed = false;
	if (!sprite) { *why = "no_item"; return NULL; }
	__try {
		if (!cab_view(c, &v) || i < 0 || i >= v.count || v.sprites[i] != sprite) { *why = "cell_not_taken"; return NULL; }
		if (!v.open) { *why = "cabinet_closed"; return NULL; }
		stage = 1;
		if (g_env.toyDataDst && AT(sprite, g_env.offToyData, void *))
			memcpy(g_env.toyDataDst, AT(sprite, g_env.offToyData, void *), g_env.toyDataDwords * 4u);
		stage = 2;
		((FnMoveHost)g_env.fnMoveToHost)(g_env.oberon, 0, sprite, (char *)c + g_env.offHostSub, -1);
		stage = 3;
		((FnMoveHere)g_env.fnMoveToHere)(g_env.oberon, 0, sprite, -1);
		stage = 4;
		v.sprites[i] = NULL;
		stage = 5;
		if (land && baby) { land_at_feet(sprite, baby); *landed = true; }
		else {
			int w, h, nr[4];
			r = rect_of(sprite); P = (const int *)(v.place + (unsigned)i * 16u);
			w = r[2] - r[0]; h = r[3] - r[1];
			nr[0] = (P[0] + P[2]) / 2 - w / 2; nr[2] = nr[0] + w; nr[3] = P[3]; nr[1] = nr[3] - h;
			((FnSetRect)(*(void ***)sprite)[g_env.vslotSetRect])(sprite, 0, nr);
		}
		stage = 6;
		cl = (const int *)(v.cells + (unsigned)i * 16u); P = (const int *)(v.place + (unsigned)i * 16u); cd = rect_of(c);
		for (k = 0; k < 4; k++) d[k] = cl[k];
		if (P[0] < d[0]) d[0] = P[0];
		if (P[1] < d[1]) d[1] = P[1];
		if (P[2] > d[2]) d[2] = P[2];
		if (P[3] > d[3]) d[3] = P[3];
		if (cd) {
			if (cd[0] < d[0]) d[0] = cd[0];
			if (cd[1] < d[1]) d[1] = cd[1];
			if (cd[2] > d[2]) d[2] = cd[2];
			if (cd[3] > d[3]) d[3] = cd[3];
		}
		((FnDirty)(*(void ***)c)[g_env.vslotDirty])(c, 0, d, 1);
		stage = 7;
		v.film[i] = NULL;
	}
	__except (FAULT_FILTER(code)) {
		static char buf[40];
		_snprintf(buf, sizeof(buf), "fault_at_stage_%d", stage); buf[sizeof(buf) - 1] = 0;
		*why = buf;
		fault_cabinet("taking something out of a cabinet", code);
		return stage >= 4 ? sprite : NULL;
	}
	return sprite;
}

struct Pick { void *item; int cell; int idx; int gap; int nearest; int nearCell; bool atCloset; int foodSkipped; const char *why; };

static bool g_foodFaultSaid;
static bool is_food(void *s)
{
	bool f = false; unsigned code = 0;
	__try {
		void **vt = *(void ***)s;
		if (slot_is(vt[g_env.vslotGetNewTrea], g_env.stockGetNewTrea)) f = true;
		else if (g_env.foodThing && g_env.foodThing(s)) f = true;
	}
	__except (FAULT_FILTER(code)) {
		f = true; g_st.faults++;
		if (!g_foodFaultSaid) {
			g_foodFaultSaid = true;
			if (g_env.log) g_env.log("fetch: exception 0x%08X telling a thing in a container from food; a thing that faults is left alone (counted as food)", code);
			if (g_env.note) g_env.note("fault,,piece=fetch_food_class,code=%08X,note=things that fault are left alone", code);
		}
	}
	return f;
}

static int feed_class(void *s)
{
	int k = g_env.feedKind ? fkind(s) : 0;
	if (k >= 1 && k <= 4) return k;
	if (g_env.vslotGetNewTrea && slot_is((*(void ***)s)[g_env.vslotGetNewTrea], g_env.stockGetNewTrea)) return 5;
	return 0;
}

static bool meal_half_wanted(void *baby, int k)
{
	void *here = *g_env.herePtr; const char *vec = (const char *)g_env.fastList; void **data = *(void ***)(vec + 0); int n = *(int *)(vec + 4), i; bool spoon = false, bowl = false;
	for (i = 0; data && i < n; i++) {
		void *s = data[i]; int q; bool loose;
		if (!s || s == baby || ((FnThis)g_env.fnInHostArea)(s, 0) != here) continue;
		q = fkind(s);
		if (q < 1 || q > 3) continue;
		loose = !((FnThis)g_env.fnInHostAlpo)(s, 0) && funheld(s);
		if (loose && (q == 3) == (k == 3)) return false;
		if (q == 3) bowl = true; else spoon = true;
	}
	return k == 2 || (k == 1 ? bowl : spoon);
}

static bool class_for_her(void *baby, int k)
{
	if (k == 4) return fbottle_ok(baby);
	if (k >= 1 && k <= 3) return g_env.feedTierOk != NULL && ftier(baby) && (!g_env.spoonMeal || meal_half_wanted(baby, k));
	if (k == 5) return baby_hungry(baby);
	return false;
}

static int crave_of(void *baby)
{
	Rec *r = rec_of(baby, false);
	return (r && r->craving) ? r->craveConcept : -1;
}

static void fault_crave(unsigned code)
{
	g_env.cravingFood = 0; g_st.faults++;
	if (g_env.log) g_env.log("fetch: exception 0x%08X asking whether a sprite is the food she craves; cravings for food are OFF for the rest of this session (toy trips and the rest go on)", code);
	if (g_env.note) g_env.note("fault,,piece=fetch_craving,code=%08X,note=off for this session", code);
}

static bool crave_match(void *s, int want)
{
	bool m = false; unsigned code = 0;
	if (!g_env.cravingFood || !g_env.cravingMatch || want < 0 || !s) return false;
	__try { m = g_env.cravingMatch(s, want); }
	__except (FAULT_FILTER(code)) { fault_crave(code); m = false; }
	return m;
}

static bool food_for_her(void *baby, void *s)
{
	int want;
	if (class_for_her(baby, feed_class(s))) return true;
	want = crave_of(baby);
	return want >= 0 && crave_match(s, want);
}

static bool is_basket_like(void *s)
{
	bool b = false;
	if (!g_env.baskets || !g_env.vslotIsBasket) return false;
	__try {
		void *fn = (*(void ***)s)[g_env.vslotIsBasket];
		if (g_env.stockBasketTrue && slot_is(fn, g_env.stockBasketTrue)) b = true;
		else if (g_env.stockBasketPres && slot_is(fn, g_env.stockBasketPres)) b = ((FnBool)fn)(s, 0) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { b = false; }
	return b;
}

static bool is_food_closet(void *c)
{
	bool f = false;
	if (!g_env.closetFood || !g_env.vtKitchenCloset) return false;
	__try { f = *(void ***)c == (void **)g_env.vtKitchenCloset; } __except (EXCEPTION_EXECUTE_HANDLER) { f = false; }
	return f;
}

#define MEMO_MAX 64
struct CellMemo { void *c; int idx; int food; int kind; int want; int match; };
static CellMemo g_memo[MEMO_MAX];
static unsigned g_memoNext;
static CellMemo *memo_of(void *c, int idx)
{
	unsigned i;
	for (i = 0; i < MEMO_MAX; i++) if (g_memo[i].c == c && g_memo[i].idx == idx) return &g_memo[i];
	return NULL;
}
static void memo_learn(void *c, int idx, int food, int kind, int want = -1, int match = 0)
{
	CellMemo *m = memo_of(c, idx);
	if (!m) { m = &g_memo[g_memoNext++ % MEMO_MAX]; m->c = c; m->idx = idx; }
	m->food = food; m->kind = kind; m->want = want; m->match = match;
}
static bool memo_cell_ok(void *baby, void *c, int idx)
{
	CellMemo *m = memo_of(c, idx); int want;
	if (!m) return true;
	if (m->food != 1) return false;
	if (class_for_her(baby, m->kind)) return true;
	want = crave_of(baby);
	return want >= 0 && (m->want != want || m->match != 0);
}
static bool closet_has_food_cell(void *baby, void *c)
{
	ClosetView v; int i;
	if (!closet_view(c, &v)) return false;
	for (i = 0; i < v.perPage; i++) if (cell_shown(&v, i) && memo_cell_ok(baby, c, v.page * v.perPage + i)) return true;
	return false;
}

static bool closet_food_probe(void *baby, void *c)
{
	ClosetView v; int i, known = 0, unk = 0, usable = 0; unsigned j;
	if (!closet_view(c, &v)) return false;
	for (j = 0; j < MEMO_MAX; j++) if (g_memo[j].c == c && g_memo[j].food == 0) known++;
	for (i = 0; i < v.perPage; i++) {
		CellMemo *m;
		if (!cell_shown(&v, i)) continue;
		m = memo_of(c, v.page * v.perPage + i);
		if (!m) unk++; else if (memo_cell_ok(baby, c, v.page * v.perPage + i)) usable++;
	}
	return usable > 0 || (unk > 0 && known < g_env.closetProbeTries);
}

static bool closet_has_toy_cell(void *c)
{
	ClosetView v; int i;
	if (!g_env.closetFoodAny || !g_env.toySkipsFood) return true;
	if (!closet_view(c, &v)) return true;
	for (i = 0; i < v.perPage; i++) {
		CellMemo *m;
		if (!cell_shown(&v, i)) continue;
		m = memo_of(c, v.page * v.perPage + i);
		if (!m || m->food != 1) return true;
	}
	return false;
}

static bool item_wanted(void *baby, void *s, bool wantFood)
{
	bool f = is_food(s);
	if (wantFood) return f && food_for_her(baby, s);
	return !(f && g_env.toySkipsFood);
}

static int isqrt_l(long v)
{
	long lo = 0, hi = 46340, m;
	if (v <= 0) return 0;
	while (lo < hi) { m = (lo + hi + 1) / 2; if (m * m <= v) lo = m; else hi = m - 1; }
	return (int)lo;
}

static bool baby_rect(void *baby, int out[4])
{
	const int *r = rect_of(baby);
	if (!r) return false;
	out[0] = r[0] - g_env.reachPx; out[1] = r[1] - g_env.reachPx; out[2] = r[2] + g_env.reachPx; out[3] = r[3] + g_env.reachPx;
	return true;
}

static bool cab_scan(void *baby, void *c, bool foodWanted, int *toys, int *foods)
{
	CabView v; int i; unsigned code = 0; bool ok = false;
	*toys = *foods = 0;
	__try {
		if (cab_view(c, &v) && v.open) {
			for (i = 0; i < v.count; i++) {
				void *s = v.sprites[i];
				if (!s) continue;
				if (item_wanted(baby, s, false)) (*toys)++;
				if (foodWanted && item_wanted(baby, s, true)) (*foods)++;
			}
			ok = true;
		}
	}
	__except (FAULT_FILTER(code)) { fault_cabinet("reading what a cabinet holds", code); ok = false; }
	return ok;
}

static void cab_choose(void *baby, void *container, Pick *p, bool trusted, bool wantFood)
{
	CabView v; unsigned code = 0; int i, best = -1; long bestD = 0;
	if (!g_env.cabinets) { p->why = "cabinets_off"; return; }
	__try {
		const int *me = rect_of(baby), *cr = rect_of(container); bool atc = trusted;
		if (!cab_view(container, &v)) { p->why = "cabinet_unreadable"; return; }
		if (!v.open) { p->why = "cabinet_closed"; return; }
		if (!atc && g_env.closetNearPx > 0 && me && cr) atc = dist2(me, cr) <= (long)g_env.closetNearPx * (long)g_env.closetNearPx;
		p->atCloset = atc;
		for (i = 0; i < v.count; i++) {
			void *s = v.sprites[i]; const int *cell; int g; long d;
			if (!s) continue;
			if (!item_wanted(baby, s, wantFood)) { p->foodSkipped++; continue; }
			cell = (const int *)(v.cells + (unsigned)i * 16u);
			g = rect_gap(me, cell);
			if (p->nearest < 0 || g < p->nearest) { p->nearest = g; p->nearCell = i; }
			if (g > g_env.reachPx && !atc) continue;
			d = dist2(me, cell);
			if (best < 0 || d < bestD) { best = i; bestD = d; p->gap = g; }
		}
		if (best >= 0) { p->cell = best; p->idx = best; p->item = v.sprites[best]; p->why = NULL; }
		else if (p->foodSkipped && p->nearest < 0) p->why = wantFood ? "no_food_for_her" : "only_food_here";
	}
	__except (FAULT_FILTER(code)) { fault_cabinet("looking into a cabinet", code); p->item = NULL; p->why = "cabinet_fault"; }
}

static void choose(void *baby, int kind, void *container, Pick *p, bool trusted, bool wantFood = false)
{
	int reach[4], best = -1, i, n; long bestD = 0;
	p->item = NULL; p->cell = -1; p->idx = -1; p->gap = 0; p->nearest = -1; p->nearCell = -1; p->atCloset = false; p->foodSkipped = 0; p->why = "none_in_reach";
	if (!baby_rect(baby, reach)) { p->why = "no_rect"; return; }
	if (kind == FK_CLOSET) {
		ClosetView v; const int *me, *cr; bool atc = trusted;
		if (is_cabinet(container)) { cab_choose(baby, container, p, trusted, wantFood); return; }
		me = rect_of(baby); cr = rect_of(container);
		if (!closet_view(container, &v)) { p->why = "closet_unreadable"; return; }
		if (!wantFood && g_env.toySkipsFood && is_food_closet(container)) { p->why = "food_closet"; return; }
		if (!atc && g_env.closetNearPx > 0 && me && cr) atc = dist2(me, cr) <= (long)g_env.closetNearPx * (long)g_env.closetNearPx;
		p->atCloset = atc;
		for (i = 0; i < v.perPage; i++) {
			const int *cell; int g; long d;
			if (!cell_shown(&v, i)) continue;
			if (wantFood && !memo_cell_ok(baby, container, v.page * v.perPage + i)) { p->foodSkipped++; continue; }
			if (!wantFood && g_env.closetFoodAny && g_env.toySkipsFood) { CellMemo *m = memo_of(container, v.page * v.perPage + i); if (m && m->food == 1) { p->foodSkipped++; continue; } }
			cell = (const int *)(v.cells + (unsigned)i * 16u);
			g = rect_gap(me, cell);
			if (p->nearest < 0 || g < p->nearest) { p->nearest = g; p->nearCell = i; }
			if (g > g_env.reachPx && !atc) continue;
			d = dist2(me, cell);
			if (best < 0 || d < bestD) { best = i; bestD = d; p->gap = g; }
		}
		if (best >= 0) { p->cell = best; p->idx = v.page * v.perPage + best; p->item = container; p->why = NULL; }
		else if (p->foodSkipped && p->nearest < 0) p->why = wantFood ? "no_food_for_her" : "only_food_here";
		return;
	}
	if (kind == FK_CHEST && container == (g_env.caseCell ? *g_env.caseCell : NULL) && ((FnBool)(*(void ***)baby)[g_env.vslotShelfMin])(baby, 0)) { p->why = "shelf_closed"; return; }
	{
		void *items[MAX_ITEMS]; const int *me = rect_of(baby); void *pick = NULL;
		n = hosted_items(container, items, MAX_ITEMS);
		if (n <= 0) { p->why = "container_empty"; return; }
		for (i = 0; i < n; i++) {
			const int *tr = rect_of(kind == FK_BOX ? container : items[i]);
			int g; long d;
			if (!tr) continue;
			if (kind == FK_CHEST && !item_wanted(baby, items[i], wantFood)) { p->foodSkipped++; continue; }
			g = rect_gap(me, tr);
			if (p->nearest < 0 || g < p->nearest) p->nearest = g;
			if (g > g_env.reachPx) continue;
			d = dist2(me, tr);
			if (!pick || d < bestD) { pick = items[i]; bestD = d; p->gap = g; }
		}
		if (pick) { p->item = pick; p->why = NULL; }
		else if (p->foodSkipped && p->nearest < 0) p->why = wantFood ? "no_food_for_her" : "only_food_here";
	}
}

static void plan_fail(void *chr)
{
	void *gm = AT(chr, g_env.offGoalManager, void *);
	if (gm) ((FnThis)(*(void ***)gm)[g_env.vslotPlanFail])(gm, 0);
}

static char *queued_goal(void *chr, char *ptok, bool anyMark = false)
{
	char *q, *tok; int cap; unsigned off;
	q = queue_of(chr, NULL, &cap);
	tok = ptok - g_env.offTokPlan;
	if (!q || tok < q) return NULL;
	off = (unsigned)(tok - q);
	if (off % g_env.goalStride || off / g_env.goalStride >= (unsigned)cap) return NULL;
	return (anyMark || marked(tok)) ? tok : NULL;
}

static void plan_success(void *chr)
{
	void *gm = AT(chr, g_env.offGoalManager, void *);
	if (gm && g_env.vslotPlanSuccess) ((FnThis)(*(void ***)gm)[g_env.vslotPlanSuccess])(gm, 0);
}

static int fkind(void *s)
{
	int k = 0;
	__try { k = g_env.feedKind(s); } __except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_SPOON, "selffeed's kind_of", (unsigned)GetExceptionCode()); k = 0; }
	return k;
}
static bool funheld(void *s)
{
	bool u = false;
	__try { u = g_env.feedUnheld(s); } __except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_SPOON, "selffeed's unheld", (unsigned)GetExceptionCode()); u = false; }
	return u;
}
static bool ftier(void *b)
{
	bool t = false;
	__try { t = g_env.feedTierOk(b); } __except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_SPOON, "selffeed's trip_ok", (unsigned)GetExceptionCode()); t = false; }
	return t;
}

static bool feed_arrival(void *chr, Rec *r, char *tok, char *ptok)
{
	char me[40], c[96]; const char *why = NULL; int k = r->kind, gap = -1; bool dip = false;
	g_st.arrived[k]++;
	guid_hex(chr, me, sizeof(me)); describe(r->container, c, sizeof(c));
	__try {
		const int *a = rect_of(chr), *b = rect_of(r->container);
		gap = (a && b) ? rect_gap(a, b) : -1;
		if (gap < 0) why = "no_rect";
		else if (gap > g_env.reachPx) why = k == FK_SPOON ? "spoon_out_of_reach" : "bowl_out_of_reach";
		else if (k == FK_SPOON) {
			int sk = fkind(r->container);
			if (sk != 1 && sk != 2) why = "spoon_gone";
			else if (!funheld(r->container) || ((FnThis)g_env.fnInHostAlpo)(r->container, 0)) why = "spoon_taken";
		} else {
			if (!is_real(r->item) || AT(chr, g_env.offShift, void *) != r->item || fkind(r->item) != 1) why = "spoon_lost";
			else if (fkind(r->container) != 3) why = "bowl_gone";
			else if (!ftier(chr)) why = "not_hungry";
			else if (!g_env.feedDip(chr, r->item, r->container)) { why = "dip_refused"; g_st.dipRefused++; }
			else dip = true;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(k, "the feeding trip's arrival", (unsigned)GetExceptionCode()); plan_fail(chr); r->why = "fault"; return false; }
	if (why) {
		if (strcmp(why, "dip_refused")) g_st.feedGone++;
		r->why = why;
		if (g_env.note) g_env.note("fetch_arrive,%s,kind=%s,container=[%s],outcome=%s,gap_px=%d,reach_px=%d", me, KIND[k], c, why, gap, g_env.reachPx);
		plan_fail(chr);
		return false;
	}
	if (k == FK_SPOON) {
		r->item = r->container;
		if (g_env.note) g_env.note("fetch_arrive,%s,kind=spoon,container=[%s],outcome=grab,gap_px=%d,reach_px=%d", me, c, gap, g_env.reachPx);
		return true;
	}
	{
		char it[96]; unsigned now = g_env.now();
		g_st.dipped++; describe(r->item, it, sizeof(it));
		r->treat = r->item; r->eatUntil = now + EAT_WAIT_MS; r->lastFood = now ? now : 1u; r->dockBowl = r->container; bite(chr, r, now, true);
		if (g_env.note) g_env.note("fetch_dip,%s,spoon=[%s],bowl=[%s],gap_px=%d,outcome=loaded", me, it, c, gap);
		r->phase = 3;
		plan_success(chr);
	}
	return false;
}

static bool fbottle_ok(void *baby)
{
	bool ok = false;
	if (!g_env.bottleOk) return false;
	__try { ok = g_env.bottleOk(baby); } __except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "selffeed's bottle_ok", (unsigned)GetExceptionCode()); ok = false; }
	return ok;
}

static int drive_of(void *baby)
{
	int d = -1;
	if (!g_env.vslotBio) return -1;
	__try { d = ((FnBio)(*(void ***)baby)[g_env.vslotBio])(baby, 0, baby, g_env.bioFullness); } __except (EXCEPTION_EXECUTE_HANDLER) { d = -1; }
	return d;
}

static bool bottle_arrival(void *chr, Rec *r)
{
	char me[40], c[96]; const char *why = NULL; int gap = -1; unsigned now = g_env.now();
	g_st.arrived[FK_BOTTLE]++;
	guid_hex(chr, me, sizeof(me)); describe(r->container, c, sizeof(c));
	__try {
		const int *a = rect_of(chr), *b = rect_of(r->container);
		gap = (a && b) ? rect_gap(a, b) : -1;
		if (gap < 0) why = "no_rect";
		else if (gap > g_env.reachPx) why = "bottle_out_of_reach";
		else if (fkind(r->container) != 4) why = "bottle_gone";
		else if (!funheld(r->container) || ((FnThis)g_env.fnInHostAlpo)(r->container, 0)) why = "bottle_taken";
		else if (is_real(AT(chr, g_env.offShift, void *))) why = "hands_full";
		else if (!fbottle_ok(chr)) why = "not_hungry";
		else if (!g_env.bottlePickup && !g_env.bottleMark(chr, r->container, now + g_env.suckleWindowMs)) why = "mark_refused";
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "the bottle trip's arrival", (unsigned)GetExceptionCode()); plan_fail(chr); r->why = "fault"; return false; }
	if (why) {
		g_st.feedGone++;
		r->why = why;
		if (g_env.note) g_env.note("fetch_arrive,%s,kind=bottle,container=[%s],outcome=%s,gap_px=%d,reach_px=%d", me, c, why, gap, g_env.reachPx);
		plan_fail(chr);
		return false;
	}
	if (g_env.bottlePickup) {
		r->item = r->container; r->pickup = true; r->suckleDrive = drive_of(chr);
		if (g_env.note) g_env.note("fetch_arrive,%s,kind=bottle,container=[%s],outcome=grab,gap_px=%d,reach_px=%d,drive=%d", me, c, gap, g_env.reachPx, r->suckleDrive);
		return true;
	}
	r->bottle = r->container; r->suckleState = 1; r->suckleAt = now ? now : 1u; r->suckleDrive = drive_of(chr);
	if (g_env.note) g_env.note("fetch_arrive,%s,kind=bottle,container=[%s],outcome=marked,gap_px=%d,reach_px=%d,drive=%d", me, c, gap, g_env.reachPx, r->suckleDrive);
	r->phase = 3;
	plan_success(chr);
	return false;
}

static void fault_chest_land(unsigned code)
{
	g_env.chestLand = 0; g_st.faults++;
	if (g_env.log) g_env.log("fetch: exception 0x%08X putting the chest's toy at her feet; that landing is OFF for the rest of this session (the toy stays where it was; the trip goes on)", code);
	if (g_env.note) g_env.note("fault,,piece=fetch_chest_land,code=%08X,note=off for this session", code);
}

static void fault_closet_food_land(unsigned code)
{
	g_st.faults++;
	if (g_env.log) g_env.log("fetch: exception 0x%08X putting the food closet's thing at her feet; it stays where the pull put it (the trip goes on)", code);
	if (g_env.note) g_env.note("fault,,piece=fetch_closet_food_land,code=%08X,note=trip goes on", code);
}

static bool arrival(void *chr, Rec *r, char *tok, char *ptok)
{
	Pick p; void *item = NULL; const char *why = NULL; char me[40], c[96], it[96]; unsigned fcode = 0; bool chestLanded = false;
	int k = r->kind, usable = -1;
	bool cab = false;
	if (k == FK_SPOON || k == FK_BOWL) return feed_arrival(chr, r, tok, ptok);
	if (k == FK_BOTTLE) return bottle_arrival(chr, r);
	g_st.arrived[k]++;
	guid_hex(chr, me, sizeof(me)); describe(r->container, c, sizeof(c));
	__try { choose(chr, k, r->container, &p, k == FK_CLOSET && g_env.closetNearPx > 0, r->food); }
	__except (FAULT_FILTER(fcode)) { fault("looking for what is within reach", fcode); plan_fail(chr); r->why = "fault"; return false; }
	if (!p.item) {
		g_st.noneInReach[k]++; r->why = p.why; g_st.foodSkipped += (unsigned)p.foodSkipped;
		if (p.why && !strcmp(p.why, "cabinet_closed")) g_st.cabinetClosed++;
		if (g_env.note) g_env.note("fetch_arrive,%s,kind=%s,container=[%s],outcome=%s,nearest_gap_px=%d,reach_px=%d,food_skipped=%d,food=%d", me, KIND[k], c, p.why, p.nearest, g_env.reachPx, p.foodSkipped, r->food ? 1 : 0);
		plan_fail(chr);
		return false;
	}
	if (k == FK_CLOSET) {
		cab = is_cabinet(r->container);
		item = cab ? pull_cabinet(r->container, p.cell, p.item, chr, g_env.closetLand != 0 || r->food, &chestLanded, &why) : pull_closet(r->container, p.cell, chr, &why);
		if (!item) {
			g_st.pullFailed[k]++; r->why = why;
			if (g_env.note) g_env.note("fetch_pull,%s,kind=closet,container=[%s],cell=%d,outcome=failed,why=%s,cab=%d", me, c, p.cell, why ? why : "?", cab ? 1 : 0);
			plan_fail(chr);
			return false;
		}
		if (cab) g_st.cabinetTrips++;
		else if (r->food) {
			int fc = 0, cm = 0, cw = r->craving ? r->craveConcept : -1; bool isF = false;
			__try { isF = is_food(item); fc = isF ? feed_class(item) : 0; usable = isF && class_for_her(chr, fc) ? 1 : 0; }
			__except (FAULT_FILTER(fcode)) { fault("telling what the food closet gave", fcode); plan_fail(chr); r->why = "fault"; return false; }
			if (isF && cw >= 0) { cm = crave_match(item, cw) ? 1 : 0; if (cm) usable = 1; g_st.craveClosetTried++; if (cm) g_st.craveClosetMatched++; }
			bool wasNew = memo_of(r->container, p.idx) == NULL;
			memo_learn(r->container, p.idx, isF ? 1 : 0, fc, cw, cm);
			if (!is_food_closet(r->container)) { g_st.closetFoodTrips++; if (wasNew) g_st.closetProbed++; }
			if (!usable) g_st.foodWrong++;
			if (!g_env.closetLand) {
				__try { land_at_feet(item, chr); chestLanded = true; }
				__except (FAULT_FILTER(fcode)) { fault_closet_food_land(fcode); }
			}
		}
		else if (g_env.closetFoodAny) {
			__try {
				bool isF = is_food(item); int fc = isF ? feed_class(item) : 0;
				if (!memo_of(r->container, p.idx)) g_st.closetLearned++;
				memo_learn(r->container, p.idx, isF ? 1 : 0, fc);
			}
			__except (EXCEPTION_EXECUTE_HANDLER) { }
		}
	} else {
		__try { ((FnMoveHere)g_env.fnMoveToHere)(g_env.oberon, 0, p.item, -1); item = p.item; }
		__except (EXCEPTION_EXECUTE_HANDLER) {
			kind_off(k, "the pull", (unsigned)GetExceptionCode()); g_st.pullFailed[k]++; r->why = "fault";
			plan_fail(chr);
			return false;
		}
		if (k == FK_CHEST && (g_env.chestLand || r->food)) {
			__try { land_at_feet(item, chr); chestLanded = true; }
			__except (FAULT_FILTER(fcode)) { fault_chest_land(fcode); }
		}
		if (k == FK_CHEST && r->container != (g_env.caseCell ? *g_env.caseCell : NULL)) g_st.basketTrips++;
	}
	g_st.pulled[k]++;
	r->item = item;
	describe(item, it, sizeof(it));
	if (g_env.note) {
		int after = -1, inh = -1, cd = -1;
		__try {
			const int *a = rect_of(chr), *b = rect_of(item), *cr = k == FK_CLOSET ? rect_of(r->container) : NULL;
			after = (a && b) ? rect_gap(a, b) : -1;
			cd = (a && cr) ? isqrt_l(dist2(a, cr)) : -1;
			inh = ((FnThis)g_env.fnInHostAlpo)(item, 0) ? 1 : 0;
		} __except (EXCEPTION_EXECUTE_HANDLER) { }
		g_env.note("fetch_pull,%s,kind=%s,container=[%s],item=[%s],cell=%d,gap_px=%d,reach_px=%d,outcome=pulled,gap_after_px=%d,item_in_host=%d,closet_dist_px=%d,landed=%d,food=%d,food_skipped=%d,usable=%d,cab=%d", me, KIND[k], c, it, p.cell, p.gap, g_env.reachPx, after, inh, cd, (k == FK_CLOSET && !cab && g_env.closetLand) || chestLanded ? 1 : 0, r->food ? 1 : 0, p.foodSkipped, usable, cab ? 1 : 0);
	}
	g_st.foodSkipped += (unsigned)p.foodSkipped;
	if (r->food) {
		g_st.foodReleased++; r->phase = 3;
		plan_success(chr);
		return false;
	}
	if (!g_env.linkAssign(ptok + g_env.offTokLink1, item)) { r->why = "no_link"; plan_fail(chr); return false; }
	g_env.linkAssign(tok + g_env.offTokLink1, item);
	return true;
}

#define PROBE_ROWS_TRIP 40u
#define PROBE_ROWS_ALL  200u
static unsigned g_probeRows;

static void plan_probe(void *chr, const char *tok, const char *ptok, const char *when)
{
	Rec *r = rec_of(chr, false);
	int ps = -1, pstep = -1, bs = -1, gs = -1, gap = -1, inh = -1, holds = 0; void *held = NULL; unsigned key = 2166136261u;
	if (!r || !r->open) return;
	__try {
		if (ptok) { ps = AT(ptok, g_env.offPlanState, int); pstep = AT(ptok, g_env.offPlanStep, int); }
		if (tok) gs = AT(tok, g_env.offTokStatus, int);
		bs = AT(chr, g_env.offState, int);
		held = AT(chr, g_env.offShift, void *);
		if (is_real(held)) holds = (held == r->item || held == r->container) ? 1 : 2;
		if (is_real(r->item) && listed(r->item) && g_env.vslotGetRect) {
			const int *a = rect_of(chr), *b = rect_of(r->item);
			gap = (a && b) ? rect_gap(a, b) : -1;
			inh = ((FnThis)g_env.fnInHostAlpo)(r->item, 0) ? 1 : 0;
		}
		r->lastPlanState = ps; r->lastPlanStep = pstep; r->lastBabyState = bs; r->lastGoalStatus = gs; r->lastHolds = holds; r->lastGap = gap; r->lastInHost = inh;
		key = (key ^ (unsigned)ps) * 16777619u; key = (key ^ (unsigned)pstep) * 16777619u; key = (key ^ (unsigned)bs) * 16777619u; key = (key ^ (unsigned)holds) * 16777619u;
		key = (key ^ (unsigned)inh) * 16777619u; key = (key ^ (unsigned)gs) * 16777619u; key = (key ^ (unsigned)(gap >= 0 && gap <= g_env.reachPx)) * 16777619u;
		if (r->probeRows && key == r->probeKey) return;
		r->probeKey = key;
		if (g_env.note && r->probeRows < PROBE_ROWS_TRIP && g_probeRows < PROBE_ROWS_ALL) {
			char me[40], it[96], hd[96];
			r->probeRows++; g_probeRows++;
			guid_hex(chr, me, sizeof(me)); describe(r->item, it, sizeof(it)); describe(is_real(held) ? held : NULL, hd, sizeof(hd));
			g_env.note("fetch_plan,%s,kind=%s,phase=%d,when=%s,plan_state=%d,plan_step=%d,goal_status=%d,baby_state=%d,holds=[%s],item=[%s],item_gap_px=%d,item_in_host=%d",
			           me, KIND[r->kind], r->phase, when, ps, pstep, gs, bs, hd, it, gap, inh);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { }
}

#define WIDEN_ROWS_TRIP 30u
#define WIDEN_ROWS_ALL  150u
#define WIDEN_ROW_MS    1000u
static unsigned g_widenRows;
static bool     g_widenLive;

static bool widen_kind(int k) { return k == FK_CLOSET || k == FK_CHEST; }

static void widen_off(const char *where, unsigned code)
{
	g_st.widenFaults++;
	if (!g_widenLive) return;
	g_widenLive = false;
	if (g_env.log) g_env.log("fetch: exception 0x%08X %s; the arrival widening and its rows are OFF for the rest of this session (the trips go on as they were)", code, where);
	if (g_env.note) g_env.note("fault,,piece=fetch_widen,code=%08X,note=off for this session (%s)", code, where);
}

static void arr_text(void *chr, char *out, unsigned cap)
{
	unsigned o = 0, i; out[0] = 0;
	__try {
		for (i = 0; i < g_env.nArrFields && i < FETCH_ARR_FIELDS; i++) {
			const FetchArrField &f = g_env.arrFields[i];
			int v = f.size == 1 ? (int)AT(chr, f.off, unsigned char) : AT(chr, f.off, int);
			app(out, cap, &o, "%s%s=%d", i ? "," : "", f.name, v);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { app(out, cap, &o, "%sarr_fault=1", o ? "," : ""); }
}

static void widen_restore(void *chr, Rec *r, const char *when)
{
	int cur = 0, back = 0;
	if (!r->widened) return;
	r->widened = false;
	__try {
		cur = AT(chr, g_env.offLocoReach, int); back = cur;
		if (cur == g_env.widenR) { AT(chr, g_env.offLocoReach, int) = r->widenWas; back = r->widenWas; }
		g_st.widenRestored++;
	} __except (EXCEPTION_EXECUTE_HANDLER) { widen_off("writing R back", (unsigned)GetExceptionCode()); return; }
	if (g_env.note) {
		char me[40]; guid_hex(chr, me, sizeof(me));
		g_env.note("fetch_widen_back,%s,kind=%s,when=%s,r_was=%d,r_found=%d,r_now=%d", me, KIND[r->kind], when, r->widenWas, cur, back);
	}
}

#define CLOSE_STALL_MS 600u
#define CLOSE_MOVE_PX  8
#define CLOSE_MAX_MS   5000u
static bool close_enough(Rec *r, const int *me, const int *cell, unsigned now)
{
	int side, x, y;
	if (g_env.closetClosePx <= 0 || r->kind != FK_CLOSET || !me || !cell) return true;
	side = cell[0] > me[2] ? cell[0] - me[2] : me[0] > cell[2] ? me[0] - cell[2] : 0;
	if (side <= g_env.closetClosePx) return true;
	x = (me[0] + me[2]) / 2; y = (me[1] + me[3]) / 2;
	if (r->closeGap < 0) r->closeSince = now;
	if (r->closeGap < 0 || side <= r->closeGap - 3 || abs(x - r->closeX) >= CLOSE_MOVE_PX || abs(y - r->closeY) >= CLOSE_MOVE_PX) { r->closeGap = side; r->closeAt = now; r->closeX = x; r->closeY = y; }
	if (now - r->closeAt >= CLOSE_STALL_MS || now - r->closeSince >= CLOSE_MAX_MS) { g_st.closeStalled++; return true; }
	g_st.closeWaits++;
	return false;
}

static void widen_check(void *chr, Rec *r, int state, int step)
{
	Pick p; const int *cellR = NULL; unsigned now, fc = 0; int cur = 0, cgap = -1, cdist = -1; bool reach = false, wrote = false; char cellTxt[48] = "-", meTxt[48] = "-";
	if (!g_widenLive || !widen_kind(r->kind) || r->phase != 1 || step >= 4 || (state == 0 && step == 0)) return;
	now = g_env.now();
	if (now - r->widenAt < g_env.widenMs) return;
	r->widenAt = now ? now : 1u;
	__try {
		const int *a, *b;
		choose(chr, r->kind, r->container, &p, false, r->food);
		reach = p.item != NULL;
		a = rect_of(chr); b = rect_of(r->container);
		cgap = (a && b) ? rect_gap(a, b) : -1;
		cdist = (a && b) ? isqrt_l(dist2(a, b)) : -1;
		if (a) _snprintf(meTxt, sizeof(meTxt), "%d:%d:%d:%d", a[0], a[1], a[2], a[3]);
		if (r->kind == FK_CLOSET && p.nearCell >= 0) {
			ClosetView v; CabView cv;
			if (is_cabinet(r->container)) {
				if (cab_view(r->container, &cv) && p.nearCell < cv.count) { const int *cl = cellR = (const int *)(cv.cells + (unsigned)p.nearCell * 16u); _snprintf(cellTxt, sizeof(cellTxt), "%d:%d:%d:%d", cl[0], cl[1], cl[2], cl[3]); }
			}
			else if (closet_view(r->container, &v)) { const int *cl = cellR = (const int *)(v.cells + (unsigned)p.nearCell * 16u); _snprintf(cellTxt, sizeof(cellTxt), "%d:%d:%d:%d", cl[0], cl[1], cl[2], cl[3]); }
		}
		cur = g_env.offLocoReach ? AT(chr, g_env.offLocoReach, int) : 0;
		if (g_env.widenR > 0 && !r->widened && reach && cur > 0 && cur < g_env.widenR && close_enough(r, a, cellR, now)) {
			r->widenWas = cur; AT(chr, g_env.offLocoReach, int) = g_env.widenR; r->widened = true; wrote = true; g_st.widened++;
		}
	}
	__except (FAULT_FILTER(fc)) { widen_off("reading what she can reach", fc); return; }
	if (!g_env.note) return;
	if (!wrote && !(r->widenRows < WIDEN_ROWS_TRIP && g_widenRows < WIDEN_ROWS_ALL && now - r->widenRowAt >= WIDEN_ROW_MS)) return;
	{
		char me[40], c[96], arr[320];
		guid_hex(chr, me, sizeof(me)); describe(r->container, c, sizeof(c)); arr_text(chr, arr, sizeof(arr));
		r->widenRowAt = now ? now : 1u; r->widenRows++; g_widenRows++;
		g_env.note("%s,%s,kind=%s,container=[%s],plan=%d/%d,in_reach=%d,nearest_gap_px=%d,item_gap_px=%d,container_gap_px=%d,reach_px=%d,closet_dist_px=%d,near_px=%d,at_closet=%d,cell_rect=%s,me_rect=%s,r_was=%d,widened=%d%s%s",
		           wrote ? "fetch_widen" : "fetch_reach", me, KIND[r->kind], c, state, step, reach ? 1 : 0, p.nearest, reach ? p.gap : -1, cgap, g_env.reachPx,
		           cdist, r->kind == FK_CLOSET ? g_env.closetNearPx : 0, p.atCloset ? 1 : 0, cellTxt, meTxt,
		           r->widened ? r->widenWas : cur, r->widened ? 1 : 0, arr[0] ? "," : "", arr);
	}
}

#define HORIZON_ROWS_TRIP 6u
static bool g_horizonLive;

static void horizon_off(const char *where, unsigned code)
{
	g_st.horizonFaults++;
	if (!g_horizonLive) return;
	g_horizonLive = false;
	if (g_env.log) g_env.log("fetch: exception 0x%08X %s; the no-horizon flag is OFF for the rest of this session (the trips go on as they were)", code, where);
	if (g_env.note) g_env.note("fault,,piece=fetch_horizon,code=%08X,note=off for this session (%s)", code, where);
}

static void horizon_restore(void *chr, Rec *r, const char *when)
{
	int cur = 0, back = 0;
	if (!r->horizonSet) return;
	r->horizonSet = false;
	__try {
		cur = (int)AT(chr, g_env.offHorizon, unsigned char); back = cur;
		if (cur == 1) { AT(chr, g_env.offHorizon, unsigned char) = r->horizonWas; back = (int)r->horizonWas; }
		g_st.horizonRestored++;
	} __except (EXCEPTION_EXECUTE_HANDLER) { horizon_off("writing the no-horizon byte back", (unsigned)GetExceptionCode()); return; }
	if (g_env.note && r->horizonRows < HORIZON_ROWS_TRIP) {
		char me[40]; guid_hex(chr, me, sizeof(me)); r->horizonRows++;
		g_env.note("fetch_horizon_back,%s,kind=%s,when=%s,was=%d,found=%d,now=%d", me, KIND[r->kind], when, (int)r->horizonWas, cur, back);
	}
}

static void horizon_check(void *chr, Rec *r, int state, int step)
{
	unsigned fc = 0; bool wrote = false; int was = 0;
	if (!g_horizonLive || !widen_kind(r->kind) || r->phase != 1 || step >= 4 || (state == 0 && step == 0)) return;
	__try {
		unsigned char cur = AT(chr, g_env.offHorizon, unsigned char);
		if (cur == 0) {
			was = 0;
			if (!r->horizonSet) { r->horizonWas = cur; r->horizonSet = true; g_st.horizonSet++; wrote = true; }
			AT(chr, g_env.offHorizon, unsigned char) = 1;
		}
	}
	__except (FAULT_FILTER(fc)) { horizon_off("setting the no-horizon byte", fc); return; }
	if (wrote && g_env.note && r->horizonRows < HORIZON_ROWS_TRIP) {
		char me[40], c[96]; guid_hex(chr, me, sizeof(me)); describe(r->container, c, sizeof(c)); r->horizonRows++;
		g_env.note("fetch_horizon,%s,kind=%s,container=[%s],plan=%d/%d,was=%d,now=1", me, KIND[r->kind], c, state, step, was);
	}
}

static void open_trip(Rec *r, const Cand *c, unsigned now, void *item)
{
	r->craving = g_craveNext >= 0; r->craveConcept = g_craveNext; r->noCryAt = 0;
	r->closeGap = -1; r->closeAt = r->closeSince = 0; r->shared = false; r->open = true; r->kind = c->kind; r->food = c->food; r->container = c->c; r->item = item; r->phase = 0; r->result = 0; r->why = NULL; r->since = now; r->pickup = false; r->letGo = false; r->grabTries = 0;
	r->probeKey = 0; r->probeRows = 0; r->lastPlanState = r->lastPlanStep = r->lastBabyState = r->lastGoalStatus = r->lastHolds = r->lastGap = r->lastInHost = -1;
	r->widened = false; r->widenWas = 0; r->widenAt = r->widenRowAt = 0; r->widenRows = 0;
	r->horizonSet = false; r->horizonWas = 0; r->horizonRows = 0;
}

static bool adopt(void *chr, char *tok)
{
	Rec *r = rec_of(chr, false); int f = goal_of(tok) == g_env.goalFood ? 1 : 0, pri; unsigned now; void *link; Cand c; char me[40], cc[96];
	if (!g_env.goalSearch || !r) return false;
	if (!r->pend[f].on) { g_st.searchStale++; return false; }
	now = g_env.now();
	if ((unsigned)(now - r->pend[f].at) > SEARCH_PEND_MS) { r->pend[f].on = false; g_st.searchStale++; return false; }
	link = AT(tok, g_env.offTokSprite1, void *);
	if (link != r->pend[f].c) { r->pend[f].on = false; g_st.searchMismatch++; return false; }
	c.c = r->pend[f].c; c.kind = r->pend[f].kind; c.food = r->pend[f].food;
	open_trip(r, &c, now, r->pend[f].item);
	r->pend[0].on = r->pend[1].on = false;
	pri = AT(tok, g_env.offTokPriority, int);
	g_st.trips[c.kind]++; g_st.searchAdopted++;
	if (feed_on() && cand_feed(&c)) { g_st.feedAt++; if (r->headGoal != -1 && r->headGoal == g_env.goalEat) g_st.feedOverEat++; }
	else if (pri > g_env.priority) g_st.over++;
	if (g_env.note) {
		guid_hex(chr, me, sizeof(me)); describe(c.c, cc, sizeof(cc));
		g_env.note("fetch_trip,%s,kind=%s,container=[%s],place=-1,head_goal=%d,head_priority=%d,priority=%d,outcome=queued,food=%d,source=search", me, KIND[c.kind], cc, r->headGoal, r->headPri, pri, c.food ? 1 : 0);
	}
	return true;
}

static bool plan_marked(void *chr, char *ptok, char *tok)
{
	Rec *r = rec_of(chr, false);
	int state, step;
	if ((!r || !r->open) && !adopt(chr, tok)) { plan_fail(chr); return false; }
	if ((is_real(r->container) && !listed(r->container)) || (is_real(r->item) && !listed(r->item))) { r->why = "container_gone"; plan_fail(chr); return false; }
	if (r->phase >= 3) return false;
	state = AT(ptok, g_env.offPlanState, int); step = AT(ptok, g_env.offPlanStep, int);
	if (state == 0 && step == 0) {
		void *aim = r->phase >= 2 && is_real(r->item) ? r->item : r->container;
		if (!g_env.linkAssign(ptok + g_env.offTokLink1, aim)) { r->why = "no_link"; plan_fail(chr); return false; }
		if (r->phase < 1) r->phase = 1;
		r->widened = false;
		r->horizonSet = false;
	} else if (step == 4 && r->phase == 1) {
		widen_restore(chr, r, "grab_step");
		horizon_restore(chr, r, "grab_step");
		if (!arrival(chr, r, tok, ptok)) return false;
		r->phase = 2;
	} else {
		horizon_check(chr, r, state, step);
		widen_check(chr, r, state, step);
	}
	return true;
}

static void note_unmarked(void *chr, char *ptok)
{
	char *t = queued_goal(chr, ptok, true);
	if (!t || !is_ours(goal_of(t))) return;
	g_st.searchNoMark++;
	if (!g_noMarkSaid) {
		g_noMarkSaid = true;
		if (g_env.log) g_env.log("fetch: a goal of fetch's (%d) reached its plan without the mark (%08X, not %08X): the goal search's request token does not carry the mark where the part reads it; the goal is ended", goal_of(t), (unsigned)AT(t, g_env.offTokMark, int), (unsigned)g_env.mark);
	}
}

static void __fastcall plan_exec(void *self, void *edx, void *chr, void *ptok)
{
	if (g_on && chr && ptok) {
		char *tok = NULL; unsigned code = 0; bool mine = false;
		__try { tok = queued_goal(chr, (char *)ptok); mine = tok != NULL; if (!mine && g_env.goalSearch) note_unmarked(chr, (char *)ptok); }
		__except (FAULT_FILTER(code)) { fault("the fetch plan's marked-goal test", code); }
		if (mine) {
			bool go = false;
			__try { go = plan_marked(chr, (char *)ptok, tok); }
			__except (FAULT_FILTER(code)) { fault("the fetch plan", code); }
			if (go) { ((ExecFn)g_env.pickUpExecute)(self, edx, chr, ptok); plan_probe(chr, tok, (const char *)ptok, "after_plan"); }
			return;
		}
	}
	if (chr) { __try { plan_fail(chr); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
}

static void __fastcall goal_exec(void *self, void *edx, void *chr, void *tok)
{
	unsigned code = 0;
	if (!tok) return;
	__try {
		int st = AT(tok, g_env.offTokStatus, int);
		if (st == 0) {
			AT(tok, g_env.offTokPlanId, int) = goal_of((const char *)tok) == g_env.goalFood ? g_env.planFood : g_env.planToy;
		} else if (st == 3 || st == 4) {
			if (g_on && chr && marked((const char *)tok)) {
				Rec *r = rec_of(chr, false);
				if (r) { plan_probe(chr, (const char *)tok, (const char *)tok + g_env.offTokPlan, st == 3 ? "goal_done" : "goal_failed"); r->result = st; }
			}
			AT(tok, g_env.offTokStatus, int) = g_env.statusDelete;
		}
	}
	__except (FAULT_FILTER(code)) { fault("the fetch goal's status test", code); }
}

void *fetch_goal_exec(void) { return (void *)goal_exec; }
void *fetch_plan_exec(void) { return (void *)plan_exec; }

static bool baby_hungry(void *baby)
{
	if (!g_env.foodHungryOnly) return true;
	return ((FnBio)(*(void ***)baby)[g_env.vslotBio])(baby, 0, baby, g_env.bioFullness) < g_env.hungryBelow;
}
static bool hungry_or_crave(void *baby, const Rec *r) { return r->craving || baby_hungry(baby); }

static bool name_in_list(const char *name, const char *list)
{
	unsigned n = (unsigned)strlen(name); const char *p = list;
	if (!n) return false;
	while (*p) {
		const char *e = p; unsigned len;
		while (*e && *e != ',') e++;
		len = (unsigned)(e - p);
		while (len && (*p == ' ' || *p == '\t')) { p++; len--; }
		while (len && (p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
		if (len == n && _strnicmp(p, name, n) == 0) return true;
		p = *e ? e + 1 : e;
	}
	return false;
}

static bool names_mode(void) { return g_env.goalName != NULL && g_env.freeGoals != NULL; }

static bool goal_is_free(int g)
{
	const char *n; bool f;
	if (!names_mode() || g < 0) return false;
	if (g < (int)sizeof(g_freeCache)) {
		if (g_freeCache[g]) return g_freeCache[g] == 1;
		n = g_env.goalName(g); f = n && name_in_list(n, g_env.freeGoals);
		g_freeCache[g] = f ? 1 : 2;
		return f;
	}
	n = g_env.goalName(g);
	return n && name_in_list(n, g_env.freeGoals);
}

static bool head_blocks(int hg, int hp)
{
	if (hg == -1) return false;
	if (hp >= g_env.busyPriority) return true;
	if (names_mode()) return !goal_is_free(hg);
	return false;
}

static int raised_priority(int base, int hg, int hp)
{
	int p = base, top = g_env.busyPriority > base ? g_env.busyPriority : base;
	if (hg != -1 && goal_is_free(hg) && hp >= p) p = hp + 1;
	return p > top ? top : p;
}

static bool feed_kind(int k) { return k == FK_BOX || k == FK_SPOON || k == FK_BOWL || k == FK_BOTTLE; }
static bool cand_feed(const Cand *c) { return c->food || feed_kind(c->kind); }
static bool feed_on(void) { return g_env.feedPriority > 0; }
static int  goal_for(int k) { return feed_kind(k) ? g_env.goalFood : g_env.goalToy; }

static bool head_blocks_feed(int hg, int hp)
{
	if (!feed_on()) return head_blocks(hg, hp);
	if (hg == -1) return false;
	if (hp > g_env.feedPriority) return true;
	if (hg == g_env.goalEat) return false;
	if (names_mode()) return !goal_is_free(hg);
	return hp >= g_env.busyPriority;
}

static void head_of(void *baby, int *hg, int *hp)
{
	char *q; int cap;
	*hg = -1; *hp = 0;
	q = queue_of(baby, NULL, &cap);
	if (q && goal_of(q) != -1) { *hg = goal_of(q); *hp = AT(q, g_env.offTokPriority, int); }
}

static bool gate_ok(void *baby, int *headGoal, int *headPri, int *why, bool spoonOk = false)
{
	void *area, *here, *held;
	*headGoal = -1; *headPri = 0; *why = FG_STAGE;
	if (((FnInt1)(*(void ***)baby)[g_env.vslotGetStage])(baby, 0, g_env.skillWalk) < g_env.minStage) return false;
	*why = FG_AREA;
	if (!g_env.herePtr || !(here = *g_env.herePtr)) return false;
	area = ((FnThis)g_env.fnInHostArea)(baby, 0);
	if (area != here) return false;
	*why = FG_HOST;
	if (((FnThis)g_env.fnInHostAlpo)(baby, 0)) return false;
	*why = FG_HELD;
	if (AT(baby, g_env.offHeldByHand, unsigned char)) return false;
	if (AT(baby, g_env.offState, int) == g_env.stateHeld) return false;
	*why = FG_HOLDING;
	held = AT(baby, g_env.offShift, void *);
	if (is_real(held) && !spoonOk) return false;
	head_of(baby, headGoal, headPri);
	return true;
}

static bool walks_for_treats(void *baby)
{
	return g_env.eatWalk <= 0 || ((FnInt1)(*(void ***)baby)[g_env.vslotGetStage])(baby, 0, g_env.skillWalk) >= g_env.eatWalk;
}
static bool can_hold(void *baby, bool bottle)
{
	int need = bottle ? g_env.drinkGrasp : g_env.eatGrasp;
	if (!bottle && !walks_for_treats(baby)) return false;
	return need <= 0 || ((FnInt1)(*(void ***)baby)[g_env.vslotGetStage])(baby, 0, g_env.skillGrasp) >= need;
}

static bool old_enough_for_food(void *baby)
{
	const Rec *r = rec_of(baby, false);
	if (r && r->fumbleAt && g_env.now() - r->fumbleAt < g_env.fumbleRestMs) return false;
	if (g_env.foodMinWalk > 0 && ((FnInt1)(*(void ***)baby)[g_env.vslotGetStage])(baby, 0, g_env.skillWalk) < g_env.foodMinWalk) return false;
	if (g_env.foodMinGrasp > 0 && ((FnInt1)(*(void ***)baby)[g_env.vslotGetStage])(baby, 0, g_env.skillGrasp) < g_env.foodMinGrasp) return false;
	return true;
}

static void note_head(void *baby, Rec *r, unsigned now, int hg, int hp, bool blocks)
{
	unsigned i, k = FETCH_HEADS; const char *nm = NULL;
	for (i = 0; i < g_st.nheads; i++) if (g_st.heads[i].goal == hg && g_st.heads[i].pri == hp) { k = i; break; }
	if (k == FETCH_HEADS) {
		if (g_st.nheads < FETCH_HEADS) {
			k = g_st.nheads++;
			g_st.heads[k].goal = hg; g_st.heads[k].pri = hp; g_st.heads[k].looks = g_st.heads[k].blocked = 0;
			if (hg == -1) _snprintf(g_st.heads[k].name, sizeof(g_st.heads[k].name), "none");
			else {
				if (g_env.goalName) nm = g_env.goalName(hg);
				if (nm) _snprintf(g_st.heads[k].name, sizeof(g_st.heads[k].name), "%s", nm);
				else _snprintf(g_st.heads[k].name, sizeof(g_st.heads[k].name), "goal%d", hg);
			}
			g_st.heads[k].name[sizeof(g_st.heads[k].name) - 1] = 0;
		} else g_st.headsLost++;
	}
	if (k != FETCH_HEADS) { g_st.heads[k].looks++; if (blocks) g_st.heads[k].blocked++; }
	if (g_env.note && g_headNotes < HEAD_NOTES && (!r->lastHeadNote || now - r->lastHeadNote >= HEAD_NOTE_MS)) {
		char me[40], *q; int cap, status = -1, full = -1; void *gm = NULL;
		g_headNotes++; r->lastHeadNote = now ? now : 1u;
		guid_hex(baby, me, sizeof(me));
		q = queue_of(baby, &gm, &cap);
		if (q && hg != -1) status = AT(q, g_env.offTokStatus, int);
		if (g_env.vslotBio) full = ((FnBio)(*(void ***)baby)[g_env.vslotBio])(baby, 0, baby, g_env.bioFullness);
		g_env.note("fetch_head,%s,head_goal=%d,head_name=%s,head_priority=%d,head_status=%d,state=%d,fullness=%d,blocks=%d",
		           me, hg, hg == -1 ? "none" : (k != FETCH_HEADS ? g_st.heads[k].name : "?"), hp, status, AT(baby, g_env.offState, int), full, blocks ? 1 : 0);
	}
}

static bool ft_readable(const void *p, size_t len)
{
	MEMORY_BASIC_INFORMATION mbi; const char *start = (const char *)p, *end = start + len;
	if (!p || end < start) return false;
	while (start < end) {
		if (!VirtualQuery(start, &mbi, sizeof(mbi))) return false;
		if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
		start = (const char *)mbi.BaseAddress + mbi.RegionSize;
	}
	return true;
}
static void *resolve_slot(void *fn, bool *thunk)
{
	void *out = fn;
	if (thunk) *thunk = false;
	if (!ft_readable(fn, 6)) return out;
	__try {
		const unsigned char *p = (const unsigned char *)fn;
		if (p[0] == 0xFF && p[1] == 0x25) {
			void *const *cell = *(void *const *const *)(p + 2);
			if (ft_readable(cell, sizeof(void *))) { out = *cell; if (thunk) *thunk = true; }
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { out = fn; if (thunk) *thunk = false; }
	return out;
}
static bool slot_is(void *fn, void *stock) { return fn == stock || resolve_slot(fn, NULL) == stock; }

static void rtti_name(void **vt, char *out, unsigned cap)
{
	unsigned i = 0;
	if (!cap) return;
	out[0] = 0;
	if (cap < 2) return;
	if (vt) {
		__try {
			const unsigned char *col = ft_readable(vt - 1, sizeof(void *)) ? (const unsigned char *)vt[-1] : NULL;
			const unsigned char *td = col && ft_readable(col + 12, sizeof(void *)) ? *(const unsigned char *const *)(col + 12) : NULL;
			const char *nm = td && ft_readable(td + 8, 4) ? (const char *)(td + 8) : NULL;
			if (nm && nm[0] == '.' && nm[1] == '?' && nm[2] == 'A') {
				nm += 4;
				while (nm[i] && !(nm[i] == '@' && nm[i + 1] == '@') && i + 1 < cap) { out[i] = nm[i]; i++; }
				out[i] = 0;
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
	}
	if (!out[0]) { out[0] = '?'; out[1] = 0; }
}

static int collect(void *baby, Rec *r, unsigned now, Cand *out, int max, int *seen, bool forced)
{
	const char *vec = (const char *)g_env.fastList; void **data = *(void ***)(vec + 0); int n = *(int *)(vec + 4), i, k = 0;
	void *chest = g_env.caseCell ? *g_env.caseCell : NULL, *here = *g_env.herePtr;
	bool foodOk = g_env.onFood && g_kindOn[FK_BOX] && (forced || !r->lastFood || now - r->lastFood >= g_env.foodGapMs);
	bool hungry = foodOk && (forced || baby_hungry(baby));
	bool foodGapOk = forced || ((!r->lastFood || now - r->lastFood >= g_env.foodGapMs) && (!r->lastRelease || now - r->lastRelease >= g_env.feedGapMs));
	bool foodWanted = g_env.foodFromChest && foodGapOk, closetFoodWanted = g_env.closetFood && foodGapOk, closetAnyWanted = g_env.closetFoodAny && foodGapOk;
	void *buf[2];
	seen[0] = seen[1] = seen[2] = 0;
	if (!data || n <= 0) return 0;
	for (i = 0; i < n && k < max; i++) {
		void *s = data[i], **vt; int kind = -1; bool isFood = false, cab = false;
		if (!s || s == baby) continue;
		if (chest && s == chest) { if (g_env.onChest && g_kindOn[FK_CHEST]) kind = FK_CHEST; }
		else {
			vt = *(void ***)s;
			if (!vt) continue;
			if (slot_is(vt[g_env.vslotClosetClick], g_env.stockClosetClick)) { if (g_env.onClosets && g_kindOn[FK_CLOSET]) kind = FK_CLOSET; }
			else if (g_env.cabinets && is_cabinet_vt(vt)) { if (g_env.onClosets && g_kindOn[FK_CLOSET]) { kind = FK_CLOSET; cab = true; } }
			else if (slot_is(vt[g_env.vslotGetNewTrea], g_env.stockGetNewTrea)) { if (hungry) kind = FK_BOX; }
			else if (g_env.baskets && g_kindOn[FK_CHEST] && is_basket_like(s)) kind = FK_CHEST;
		}
		if (kind < 0) continue;
		if (((FnThis)g_env.fnInHostArea)(s, 0) != here) continue;
		seen[kind]++;
		if (kind == FK_CHEST) {
			int toys = 0, foods = 0, n2, j; void *its[MAX_ITEMS];
			if (s == chest && ((FnBool)(*(void ***)baby)[g_env.vslotShelfMin])(baby, 0)) continue;
			n2 = hosted_items(s, its, MAX_ITEMS);
			for (j = 0; j < n2; j++) {
				if (item_wanted(baby, its[j], false)) toys++;
				if (foodWanted && item_wanted(baby, its[j], true)) foods++;
			}
			if (foods > 0) isFood = true;
			else if (toys <= 0) continue;
		}
		else if (kind == FK_CLOSET && cab) {
			int toys = 0, foods = 0;
			if (!cab_scan(baby, s, foodWanted, &toys, &foods)) continue;
			if (foods > 0) isFood = true;
			else if (toys <= 0) continue;
		}
		else if (kind == FK_CLOSET) {
			if (!closet_has_shown(s)) continue;
			if (is_food_closet(s)) {
				if (closetFoodWanted && hungry_or_crave(baby, r) && closet_has_food_cell(baby, s)) isFood = true;
				else if (g_env.toySkipsFood) continue;
			}
			else if (closetAnyWanted && hungry_or_crave(baby, r) && closet_food_probe(baby, s)) isFood = true;
			if (!isFood && !closet_has_toy_cell(s)) continue;
		}
		else {
			if (hosted_items(s, buf, 1) < 1) continue;
			if (kind == FK_BOX && r->craving && !baby_hungry(baby) && !crave_match(buf[0], r->craveConcept)) continue;
		}
		out[k].c = s; out[k].kind = kind; out[k].food = isFood; k++;
	}
	return k;
}

static int force_reach(void)
{
	int f = g_env.forcePriority;
	return (f > 0 && f >= g_env.busyPriority) ? f : g_env.busyPriority - 1;
}

static int forced_priority(int base, int hg, int hp)
{
	int p = base, top = g_env.busyPriority > base ? g_env.busyPriority : base;
	if (g_env.forcePriority > top) top = g_env.forcePriority;
	if (hg != -1 && hp >= p) p = hp + 1;
	return p > top ? top : p;
}

static int trip_priority(void *baby, const Cand *c, bool forced, int hg, int hp)
{
	int kind = c->kind; bool food = c->food;
	if (feed_on() && kind == FK_BOWL && g_env.spoonMeal && g_env.hungryPriority > g_env.feedPriority && !(hg != -1 && hp >= g_env.hungryPriority)) return g_env.hungryPriority;
	if (feed_on() && (food || feed_kind(kind)) && !forced && !sure_meal(baby, c)) return raised_priority(g_env.priority, hg, hp);
	if (feed_on() && (food || feed_kind(kind)) && g_env.hungryPriority > g_env.feedPriority && !(hg != -1 && hp >= g_env.hungryPriority)) {
		int d = drive_of(baby);
		if (d >= 0 && d < g_env.hungryBelow) return g_env.hungryPriority;
	}
	if (feed_on() && (food || feed_kind(kind))) return g_env.feedPriority;
	return forced ? forced_priority(g_env.priority, hg, hp) : raised_priority(g_env.priority, hg, hp);
}

static int feeding_goal_priority(int hg, int hp)
{
	return feed_on() ? g_env.feedPriority : raised_priority(g_env.eatPriority, hg, hp);
}

static void dump_queue(void *baby, char *out, unsigned cap)
{
	unsigned o = 0; void *gm = NULL; char *q = NULL; int c = 0, i;
	if (!cap) return;
	out[0] = 0;
	__try {
		gm = AT(baby, g_env.offGoalManager, void *);
		if (!gm) { app(out, cap, &o, "no GoalManager"); return; }
		q = AT(gm, g_env.offGoals, char *); c = AT(gm, g_env.offGoalCount, int);
		app(out, cap, &o, "gm=%08X q=%08X count=%d [", (unsigned)(size_t)gm, (unsigned)(size_t)q, c);
		for (i = 0; q && i < c && i < CAP_MAX; i++) {
			char *t = place(q, i); int g = goal_of(t);
			app(out, cap, &o, "%s%d:%d:%d:%X", i ? "|" : "", g, AT(t, g_env.offTokPriority, int), AT(t, g_env.offTokStatus, int), (unsigned)AT(t, g_env.offTokMark, int));
			if (g == -1) break;
		}
		app(out, cap, &o, "]");
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { app(out, cap, &o, " (faulted while reading it)"); }
}

static int asleep_of(void *baby)
{
	if (!g_env.vslotAsleep) return -1;
	return ((FnBool)(*(void ***)baby)[g_env.vslotAsleep])(baby, 0) ? 1 : 0;
}

static bool add_trip(void *baby, Rec *r, const Cand *c, unsigned now, bool forced, void *item = NULL)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *gm = NULL; char *q; int cap, at = -1, pri = trip_priority(baby, c, forced, r->headGoal, r->headPri), gid = c->food ? g_env.goalFood : goal_for(c->kind); bool in = false, linked = false; char me[40], cc[96], before[420];
	before[0] = 0;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = gid;
		AT(buf, g_env.offTokPriority, int) = pri;
		AT(buf, g_env.offTokMark, int) = g_env.mark;
		linked = g_env.linkAssign((char *)buf + g_env.offTokLink1, c->c);
		if (linked) {
			q = queue_of(baby, &gm, &cap);
			if (g_refuseDumps < REFUSE_DUMPS) dump_queue(baby, before, sizeof(before));
			open_trip(r, c, now, item);
			if (gm) ((AddFn)g_env.stockAddGoal)(gm, 0, buf);
			q = queue_of(baby, NULL, &cap);
			at = q ? find_goal(q, cap, gid, true) : -1;
			in = at >= 0;
		}
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); if (!in) { r->open = false; r->craving = false; } }
	guid_hex(baby, me, sizeof(me)); describe(c->c, cc, sizeof(cc));
	if (!in) {
		g_st.addRefused++;
		if (g_env.note) g_env.note("fetch_trip,%s,kind=%s,container=[%s],outcome=%s", me, KIND[c->kind], cc, linked ? "refused_by_game" : "no_link");
		if (g_refuseDumps < REFUSE_DUMPS) {
			char after[420]; int any = -1, cap2 = 0, asleep; char *q2;
			g_refuseDumps++; g_st.refusalDumps++; after[0] = 0; asleep = asleep_of(baby);
			if (linked) { dump_queue(baby, after, sizeof(after)); q2 = queue_of(baby, NULL, &cap2); any = q2 ? find_goal(q2, cap2, gid, false) : -1; }
			if (g_env.log) {
				g_env.log("fetch: trip %s: baby %s, a %s %s; token goal %d priority %d mark %08X; asleep %d; her head goal %d at priority %d%s",
						  linked ? "REFUSED (the add left no goal of ours in her queue)" : "NOT ADDED (the link to the container could not be made)", me, KIND[c->kind], cc,
						  gid, pri, (unsigned)g_env.mark, asleep, r->headGoal, r->headPri, forced ? "; a forced trip" : "");
				if (linked) {
					g_env.log("fetch:   her queue BEFORE the add: %s", before);
					g_env.log("fetch:   her queue AFTER the add:  %s; a goal %d with any mark sits at place %d (-1 = none)", after, gid, any);
					g_env.log("fetch:   inside the add her plan reached phase %d (0: it did not run or only started), why: %s, the goal's last status seen: %d", r->phase, r->why ? r->why : "-", r->result);
				}
			}
			if (g_env.note) g_env.note("fetch_refused,%s,kind=%s,priority=%d,asleep=%d,forced=%d,before=%s,after=%s,any_mark_place=%d", me, KIND[c->kind], pri, asleep, forced ? 1 : 0, before, after, any);
		}
		return false;
	}
	g_st.trips[c->kind]++;
	if (g_env.hungryPriority > g_env.feedPriority && pri == g_env.hungryPriority) g_st.hungryOver99++;
	if (feed_on() && cand_feed(c)) { g_st.feedAt++; if (r->headGoal != -1 && r->headGoal == g_env.goalEat) g_st.feedOverEat++; }
	else if (pri > g_env.priority) g_st.over++;
	if (g_env.note) g_env.note("fetch_trip,%s,kind=%s,container=[%s],place=%d,head_goal=%d,head_priority=%d,priority=%d,outcome=queued,food=%d", me, KIND[c->kind], cc, at, r->headGoal, r->headPri, pri, c->food ? 1 : 0);
	return true;
}

#define FRIEND_FRESH_MS 5000u
#define SHARE_NOTES     200u
static unsigned g_shareNotes;
static bool friend_fresh(const Rec *f, const void *baby, unsigned now) { return f->self && f->self != baby && f->seenAt && now - f->seenAt <= FRIEND_FRESH_MS; }

static bool friend_has(const void *baby, const void *s, unsigned now)
{
	int i;
	if (!g_env.shareFood || !s) return false;
	for (i = 0; i < RECS; i++) {
		const Rec *f = &g_rec[i]; bool holds = false;
		if (!friend_fresh(f, baby, now)) continue;
		if ((f->suckleState && f->bottle == s) || f->treat == s) return true;
		__try { holds = AT(f->self, g_env.offShift, void *) == s; } __except (EXCEPTION_EXECUTE_HANDLER) { holds = false; }
		if (holds) return true;
	}
	return false;
}

static int friends_going(const void *baby, const void *c, unsigned now)
{
	int i, k = 0;
	if (!g_env.shareFood) return 0;
	for (i = 0; i < RECS; i++) if (friend_fresh(&g_rec[i], baby, now) && g_rec[i].open && (g_rec[i].container == c || g_rec[i].item == c)) k++;
	return k;
}

static void share_note(void *baby, void *c, const char *what)
{
	char me[40], cc[96];
	if (!g_env.note || g_shareNotes >= SHARE_NOTES) return;
	g_shareNotes++; guid_hex(baby, me, sizeof(me)); describe(c, cc, sizeof(cc));
	g_env.note("fetch_share,%s,left=[%s],why=%s", me, cc, what);
}

static int foods_in(void *baby, const Cand *c, bool able, bool bottle = false)
{
	void *its[MAX_ITEMS]; int n = 0, i, k = 0; CabView v;
	if (c->kind == FK_CHEST) n = hosted_items(c->c, its, MAX_ITEMS);
	else if (c->kind == FK_CLOSET && is_cabinet(c->c)) {
		if (!cab_view(c->c, &v) || !v.open) return 0;
		for (i = 0; i < v.count && n < MAX_ITEMS; i++) if (v.sprites[i]) its[n++] = v.sprites[i];
	}
	else return -1;
	for (i = 0; i < n; i++) if (item_wanted(baby, its[i], true) && (!able || can_hold(baby, fkind(its[i]) == 4)) && (!bottle || fkind(its[i]) == 4)) k++;
	return k;
}
static int bottles_in(void *baby, const Cand *c) { return foods_in(baby, c, false, true); }

static int treats_out(void *baby, Cand *cand, int n)
{
	int i, k;
	if (n <= 0 || walks_for_treats(baby)) return n;
	for (i = 0, k = 0; i < n; i++) {
		bool only = false;
		if (cand[i].kind == FK_BOX) only = true;
		else if (cand_feed(&cand[i]) && (cand[i].kind == FK_CHEST || cand[i].kind == FK_CLOSET)) only = bottles_in(baby, &cand[i]) == 0;
		if (only) { g_st.treatTooYoung++; continue; }
		cand[k++] = cand[i];
	}
	return k;
}

static int share_out(void *baby, Cand *cand, int n, unsigned now)
{
	int i, k, freeN = 0, going[MAX_CAND];
	if (!g_env.shareFood) return n;
	for (i = 0, k = 0; i < n; i++) {
		int g = cand_feed(&cand[i]) ? friends_going(baby, cand[i].c, now) : 0, foods = g ? foods_in(baby, &cand[i], false) : -1;
		if (g && foods >= 0 && foods <= g) { g_st.shareBox++; share_note(baby, cand[i].c, "only_enough_for_a_friend"); continue; }
		if (cand_feed(&cand[i]) && !g) freeN++;
		going[k] = g; cand[k++] = cand[i];
	}
	n = k;
	if (!freeN) return n;
	for (i = 0, k = 0; i < n; i++) {
		if (going[i]) { g_st.shareBox++; share_note(baby, cand[i].c, "a_friend_is_going"); continue; }
		cand[k++] = cand[i];
	}
	return k;
}

static bool sure_meal(void *baby, const Cand *c)
{
	if (!g_env.hungrySure) return true;
	switch (c->kind) {
	case FK_BOTTLE: return can_hold(baby, true);
	case FK_BOX:    return can_hold(baby, false);
	case FK_CHEST:
	case FK_CLOSET: {
		int n = foods_in(baby, c, true);
		if (n >= 0) return n > 0;
		return !closet_is_guess(baby, c) && can_hold(baby, false);
	}
	default: return true;
	}
}

static bool bottle_cand(void *baby, Cand *out)
{
	void *here, *best = NULL; long bestD = 0; int i, n; const char *vec; void **data;
	if (!g_env.onBottle || !g_kindOn[FK_BOTTLE] || !g_env.herePtr) return false;
	if (!fbottle_ok(baby)) return false;
	__try {
		here = *g_env.herePtr;
		vec = (const char *)g_env.fastList; data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
		for (i = 0; data && i < n; i++) {
			void *s = data[i]; const int *a, *b; long d;
			if (!s || s == baby) continue;
			if (((FnThis)g_env.fnInHostArea)(s, 0) != here) continue;
			if (fkind(s) != 4) continue;
			if (((FnThis)g_env.fnInHostAlpo)(s, 0)) continue;
			if (!funheld(s)) continue;
			if (g_env.shareFood) {
				unsigned now = g_env.now();
				if (friend_has(baby, s, now) || friends_going(baby, s, now)) { g_st.shareBottle++; share_note(baby, s, "a_friends_bottle"); continue; }
			}
			a = rect_of(baby); b = rect_of(s); d = (a && b) ? dist2(a, b) : 0x7FFFFFFF;
			if (!best || d < bestD) { best = s; bestD = d; }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "the bottle look", (unsigned)GetExceptionCode()); return false; }
	if (!best) { g_st.bottleNone++; return false; }
	out->c = best; out->kind = FK_BOTTLE; out->food = false;
	return true;
}

enum { FM_TICK = 0, FM_SEARCH = 1, FM_LEG = 2, FM_HUNGRY = 3, FM_MEAL = 4 };

static bool release_head(void *baby, void *item, int hg)
{
	char *q; int cap;
	if (hg < 0 || (hg != g_env.goalThrow && hg != g_env.goalDrop) || !g_env.offTokSprite1) return false;
	q = queue_of(baby, NULL, &cap);
	return q && AT(place(q, 0), g_env.offTokSprite1, void *) == item;
}

static bool pick_feed(void *baby, Rec *r, unsigned now, Cand *out, void **itemOut, int mode)
{
	void *held = NULL, *here, *spoonE = NULL, *spoonL = NULL, *bowl = NULL; long dE = 0, dL = 0, dB = 0; int hg = -1, hp = 0, why = 0, i, n = 0; bool inHand = false; Cand c; c.food = false; c.c = NULL; c.kind = FK_SPOON;
	const char *vec; void **data;
	*itemOut = NULL;
	if (!g_env.onFeed || !g_kindOn[FK_SPOON] || !g_kindOn[FK_BOWL]) return false;
	if (mode < FM_HUNGRY && r->lastFeedEnd && now - r->lastFeedEnd < g_env.feedGapMs) return false;
	if (g_env.spoonMeal && asleep_of(baby) == 1) return false;
	if (!ftier(baby)) return false;
	g_st.feedLooks++;
	__try {
		held = AT(baby, g_env.offShift, void *);
		if (is_real(held)) {
			if (fkind(held) != 1) { g_st.feedGated++; return false; }
			if (mode == FM_SEARCH || mode == FM_HUNGRY) return false;
			inHand = true;
		}
		if (!inHand && (mode == FM_LEG || mode == FM_MEAL)) return false;
		if (!gate_ok(baby, &hg, &hp, &why, inHand)) { g_st.feedGated++; return false; }
		r->headGoal = hg; r->headPri = hp;
		if (mode == FM_MEAL ? hg != -1 && (hp > g_env.feedPriority || (!release_head(baby, held, hg) && hungry_blocks(hg, hp))) : mode != FM_HUNGRY && head_blocks_feed(hg, hp)) { g_st.feedBusy++; return false; }
		if (feed_on() && head_blocks(hg, hp)) g_st.feedPast++;
		here = *g_env.herePtr;
		vec = (const char *)g_env.fastList; data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
		for (i = 0; data && i < n; i++) {
			void *s = data[i]; int k; const int *a, *b; long d;
			if (!s || s == baby || s == held) continue;
			if (((FnThis)g_env.fnInHostArea)(s, 0) != here) continue;
				k = fkind(s);
			if (!k || k == 4) continue;
				if (((FnThis)g_env.fnInHostAlpo)(s, 0)) continue;
			a = rect_of(baby); b = rect_of(s); d = (a && b) ? dist2(a, b) : 0x7FFFFFFF;
			if (k == 3) { if (!bowl || d < dB) { bowl = s; dB = d; } }
			else if (!inHand && funheld(s) && !friends_going(baby, s, now)) {
				if (k == 1) { if (!spoonE || d < dE) { spoonE = s; dE = d; } }
				else        { if (!spoonL || d < dL) { spoonL = s; dL = d; } }
			}
		}
		if (inHand) {
			if (!bowl) { g_st.feedNoBowl++; return false; }
			c.c = bowl; c.kind = FK_BOWL;
		} else {
			if (spoonL) { c.c = spoonL; c.kind = FK_SPOON; }
			else if (spoonE) {
				if (!bowl) { g_st.feedNoBowl++; return false; }
				c.c = spoonE; c.kind = FK_SPOON;
			} else { g_st.feedNoSpoon++; return false; }
			if (mode < FM_HUNGRY && (rnd() & 1u)) { g_st.feedFlip++; return false; }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_SPOON, "the feeding trip's look", (unsigned)GetExceptionCode()); return false; }
	*out = c; *itemOut = c.kind == FK_BOWL ? held : NULL;
	return true;
}

static bool feed_look(void *baby, Rec *r, unsigned now, int mode = FM_TICK)
{
	Cand c; void *item = NULL;
	if (!pick_feed(baby, r, now, &c, &item, mode)) return false;
	return add_trip(baby, r, &c, now, false, item);
}

#define MEAL_LOOK_MS 250u
#define MEAL_REST_MS 2000u
static bool spoon_leg(void *baby, Rec *r, unsigned now)
{
	Cand c; void *item = NULL, *held; int retired;
	if (!g_env.spoonMeal || !feed_on() || r->open || r->treat) return false;
	if (r->mealNext && (int)(now - r->mealNext) < 0) return false;
	held = AT(baby, g_env.offShift, void *);
	if (!is_real(held) || fkind(held) != 1) return false;
	r->mealNext = (now + MEAL_LOOK_MS) | 1u;
	if (r->ever && r->result == 4 && r->kind == FK_BOWL && now - r->lastEnd < g_env.hungryFailMs) return false;
	if (!pick_feed(baby, r, now, &c, &item, FM_MEAL)) return false;
	if (!add_trip(baby, r, &c, now, false, item)) { r->mealNext = (now + MEAL_REST_MS) | 1u; return false; }
	retired = retire_release(baby, held, goal_for(FK_BOWL));
	g_st.mealLegs++; if (retired) g_st.mealSaved++;
	if (g_env.note) { char me[40]; guid_hex(baby, me, sizeof(me)); g_env.note("fetch_meal,%s,outcome=bowl_at_once,head_goal=%d,head_priority=%d,retired=%d,drive=%d", me, r->headGoal, r->headPri, retired, drive_of(baby)); }
	return true;
}

static void feed_leg(void *baby, Rec *r, unsigned now)
{
	void *held = NULL;
	__try { held = AT(baby, g_env.offShift, void *); if (!is_real(held) || fkind(held) != 1) return; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return; }
	feed_look(baby, r, now, FM_LEG);
}

enum { WANT_TOY = 1, WANT_FOOD = 2, WANT_ALL = 3 };
static bool pick_look(void *baby, Rec *r, unsigned now, int want, Cand *pick)
{
	Cand cand[MAX_CAND]; int n, seen[3], hg, hp, why = 0, i, k; char me[40]; bool blocksGen, blocksFeed;
	g_st.looks++;
	if (r->ever && now - r->lastEnd < g_env.gapMs) { g_st.gated++; g_st.gateWhy[FG_GAP]++; return false; }
	if (!gate_ok(baby, &hg, &hp, &why)) { g_st.gated++; g_st.gateWhy[why]++; return false; }
	r->headGoal = hg; r->headPri = hp;
	blocksGen = head_blocks(hg, hp);
	blocksFeed = feed_on() ? head_blocks_feed(hg, hp) : blocksGen;
	note_head(baby, r, now, hg, hp, blocksGen && blocksFeed);
	if (blocksGen && blocksFeed) { g_st.busy++; return false; }
	if ((int)(rnd() % 100u) >= g_env.chancePct) { g_st.chanceMissed++; return false; }
	n = collect(baby, r, now, cand, MAX_CAND, seen, false);
	if (n < MAX_CAND && !(r->lastFeedEnd && now - r->lastFeedEnd < g_env.feedGapMs) && bottle_cand(baby, &cand[n])) n++;
	for (i = 0, k = 0; i < n; i++) if (cand_feed(&cand[i])) k++;
	if (k && !old_enough_for_food(baby)) { g_st.foodTooYoung++; for (i = 0, k = 0; i < n; i++) if (!cand_feed(&cand[i])) cand[k++] = cand[i]; n = k; }
	n = treats_out(baby, cand, n);
	for (i = 0, k = 0; i < n; i++) if (cand[i].kind == FK_BOTTLE) k = 1;
	if (k) { for (i = 0, k = 0; i < n; i++) if (!cand[i].food) cand[k++] = cand[i]; n = k; }
	if (want != WANT_ALL) { for (i = 0, k = 0; i < n; i++) if (cand_feed(&cand[i]) ? (want & WANT_FOOD) != 0 : (want & WANT_TOY) != 0) cand[k++] = cand[i]; n = k; }
	if (g_scanLines < SCAN_LINES && g_env.note) {
		g_scanLines++; guid_hex(baby, me, sizeof(me));
		g_env.note("fetch_look,%s,chest_seen=%d,closets_seen=%d,boxes_seen=%d,usable=%d,head_goal=%d,head_priority=%d", me, seen[0], seen[1], seen[2], n, hg, hp);
	}
	n = share_out(baby, cand, n, now);
	if (blocksGen) {
		for (i = 0, k = 0; i < n; i++) if (cand_feed(&cand[i]) && sure_meal(baby, &cand[i])) cand[k++] = cand[i];
		n = k;
		if (n <= 0) { g_st.busy++; return false; }
		g_st.feedPast++;
	}
	if (n <= 0) { g_st.noContainer++; return false; }
	*pick = cand[rnd() % (unsigned)n];
	return true;
}

static void look(void *baby, Rec *r, unsigned now)
{
	Cand c;
	if (pick_look(baby, r, now, g_env.wantHandoff ? WANT_FOOD : WANT_ALL, &c)) add_trip(baby, r, &c, now, false);
}

#define WANT_PEND_MS 3000u
#define WANT_TEST_MS 120000u
enum { WT_NONE = 0, WT_TOY = 1, WT_FOOD = 2 };
static int want_class(int want)
{
	switch (concept_class(want)) {
	case CC_TOY:         return concept_toy_live(want) ? WT_TOY : WT_NONE;
	case CC_FOOD_KIND:
	case CC_FOOD_FLAVOR:
	case CC_FOOD_PAIR:   return WT_FOOD;
	default:             return WT_NONE;
	}
}

static int want_cands(void *baby, Rec *r, unsigned now, int want, bool crave, Cand *cand)
{
	int n, seen[3], i, k; bool wasC = r->craving; int wasW = r->craveConcept;
	if (crave) { r->craving = true; r->craveConcept = want; }
	n = share_out(baby, cand, collect(baby, r, now, cand, MAX_CAND, seen, crave), now);
	r->craving = wasC; r->craveConcept = wasW;
	for (i = 0, k = 0; i < n; i++) if (cand_feed(&cand[i]) == crave) cand[k++] = cand[i];
	return k;
}

static int want_scan(void *baby, Rec *r, unsigned now, int want, bool count, bool test, Cand *cand, int *hgOut, int *hpOut)
{
	int hg, hp, why = 0, n; bool crave = want_class(want) == WT_FOOD;
	if (r->ever && now - r->lastEnd < g_env.gapMs) { if (!test) { if (count) g_st.wantGap++; return 0; } if (count) g_st.testGapSkipped++; }
	if (crave && !test && !old_enough_for_food(baby)) { if (count) g_st.foodTooYoung++; return 0; }
	if (!gate_ok(baby, &hg, &hp, &why)) { if (count) g_st.wantGated++; return 0; }
	r->headGoal = hg; r->headPri = hp;
	if (hg == -1 || hg != g_env.goalWant) { if (count) g_st.wantNotHead++; return 0; }
	n = want_cands(baby, r, now, want, crave, cand);
	if (crave && !test) n = treats_out(baby, cand, n);
	if (n <= 0 && count) { g_st.wantNone++; if (crave) g_st.craveNone++; }
	*hgOut = hg; *hpOut = hp;
	return n;
}

static bool want_look(void *baby, Rec *r, unsigned now)
{
	Cand cand[MAX_CAND], pick; int n, hg = -1, hp = 0, cls = want_class(r->wantConcept); char me[40], cc[96]; bool test = r->testAt && (unsigned)(now - r->testAt) < WANT_TEST_MS, crave = cls == WT_FOOD, ok;
	if (cls == WT_NONE || (crave && !g_env.cravingFood)) { g_st.wantNoTrip++; return false; }
	n = want_scan(baby, r, now, r->wantConcept, true, test, cand, &hg, &hp);
	if (n <= 0) return false;
	pick = cand[rnd() % (unsigned)n];
	guid_hex(baby, me, sizeof(me)); describe(pick.c, cc, sizeof(cc));
	if (g_env.note) g_env.note("fetch_want,%s,want=%d,kind=%s,container=[%s],head_goal=%d,head_priority=%d,test=%d,crave=%d", me, r->wantConcept, KIND[pick.kind], cc, hg, hp, test ? 1 : 0, crave ? 1 : 0);
	r->lastLook = now ? now : 1u;
	if (crave) g_craveNext = r->wantConcept;
	ok = add_trip(baby, r, &pick, now, true);
	g_craveNext = -1;
	if (!ok) return false;
	g_st.wantQueued++; if (crave) g_st.craveQueued++;
	r->testAt = 0;
	return true;
}

static bool crave_can_fetch(void *baby, Rec *r, unsigned now, int want)
{
	Cand cand[MAX_CAND]; int hg, hp; bool test = r->testAt && (unsigned)(now - r->testAt) < WANT_TEST_MS;
	if (r->open) return false;
	return want_scan(baby, r, now, want, false, test, cand, &hg, &hp) > 0;
}

typedef void *(__fastcall *FindFn)(void *self, void *edx, int want);
static void *__fastcall find_wrapper(void *self, void *edx, int want)
{
	void *ret = ((FindFn)g_env.stockFind)(self, edx, want);
	unsigned ra = (unsigned)(size_t)_ReturnAddress();
	if (!g_on || !g_env.wantHandoff || !self || ra < g_env.wantFrom || ra >= g_env.wantTo) return ret;
	if (ret) { g_st.wantHit++; return ret; }
	__try {
		Rec *r = rec_of(self, true); unsigned now = g_env.now(); int cls = want_class(want);
		g_st.wantMiss++;
		if (cls == WT_FOOD && !g_env.cravingFood) { g_st.wantFood++; return ret; }
		if (cls == WT_NONE) { g_st.wantNoTrip++; return ret; }
		r->wantAt = now ? now : 1u; r->wantConcept = want;
		if (cls == WT_FOOD) {
			g_st.wantCrave++; g_st.wantFood++;
			r->noCryAt = crave_can_fetch(self, r, now, want) ? (now ? now : 1u) : 0u;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
	return ret;
}

#define CRY_HOLD_MS 1500u
typedef void (__fastcall *CryFn)(void *self, void *edx, int stage, int concept);
static void __fastcall cry_wrapper(void *self, void *edx, int stage, int concept)
{
	unsigned ra = (unsigned)(size_t)_ReturnAddress(); bool hold = false;
	if (g_on && g_env.cravingFood && !g_cryOff && self && ra >= g_env.wantFrom && ra < g_env.wantTo) {
		__try {
			Rec *r = rec_of(self, false);
			if (r && r->noCryAt) {
				unsigned at = r->noCryAt, now = g_env.now();
				r->noCryAt = 0;
				if ((unsigned)(now - at) <= CRY_HOLD_MS && r->wantConcept == concept) hold = true;
			}
			if (hold) g_st.cryHeld++; else g_st.cryPassed++;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; hold = false; }
	}
	if (!hold) ((CryFn)g_env.stockCry)(self, edx, stage, concept);
}

void *fetch_cry_wrapper(void) { return (void *)cry_wrapper; }
void fetch_cry_off(void) { g_cryOff = true; }

void *fetch_find_wrapper(void) { return (void *)find_wrapper; }

typedef void (__fastcall *SimFn)(void *self, void *edx, void *sprite, int ball, int *frame, int *dist);
static void __fastcall attach_wrapper(void *self, void *edx, void *sprite, int ball, int *frame, int *dist)
{
	((SimFn)g_env.stockAttachSim)(self, edx, sprite, ball, frame, dist);
	if (!g_on || !g_env.grabHelp || !self || !sprite || !frame || !dist) return;
	__try {
		Rec *r = rec_of(self, false); const int *a, *b; int gap, f = *frame, d = *dist; bool help; char me[40], tt[96];
		if (!r || !r->open || r->item != sprite) return;
		g_st.grabAsked++;
		a = rect_of(self); b = rect_of(sprite); gap = (a && b) ? rect_gap(a, b) : -1;
		help = (f == -1 || d > g_env.grabHandPx) && gap >= 0 && gap <= g_env.reachPx;
		if (help) { if (f == -1) *frame = 0; *dist = 0; g_st.grabHelped++; }
		else if (f == -1 || d > g_env.grabHandPx) g_st.grabFar++;
		if (g_env.note) { guid_hex(self, me, sizeof(me)); describe(sprite, tt, sizeof(tt)); g_env.note("fetch_grab,%s,kind=%s,item=[%s],hand_px=%d,frame=%d,gap_px=%d,outcome=%s", me, KIND[r->kind], tt, f == -1 ? -1 : d, f, gap, help ? "helped" : (f == -1 || d > g_env.grabHandPx) ? "too_far" : "near"); }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; }
}
void *fetch_attach_wrapper(void) { return (void *)attach_wrapper; }
void fetch_handoff_off(void) { g_env.wantHandoff = 0; g_env.cravingFood = 0; }

static const char *head_name(int g, char *buf, unsigned cap)
{
	const char *nm;
	if (g == -1) return "none";
	nm = g_env.goalName ? g_env.goalName(g) : NULL;
	if (nm) return nm;
	_snprintf(buf, cap, "goal%d", g); buf[cap - 1] = 0;
	return buf;
}

static void force_say(void *baby, const char *fmt, ...)
{
	char me[40], msg[360]; va_list ap; int n;
	guid_hex(baby, me, sizeof(me));
	va_start(ap, fmt); n = _vsnprintf(msg, sizeof(msg) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = (int)sizeof(msg) - 1;
	msg[n] = 0;
	if (g_env.log) g_env.log("fetch force: baby %s: %s", me, msg);
	if (g_env.note) g_env.note("fetch_force,%s,%s", me, msg);
}

static void census(void)
{
	const char *vec = (const char *)g_env.fastList; void **data = NULL; int n = 0, i, inRoom = 0, loose = 0, hosted = 0, chests = 0, closets = 0, boxes = 0, cabinets = 0;
	void *chest = g_env.caseCell ? *g_env.caseCell : NULL, *here = g_env.herePtr ? *g_env.herePtr : NULL;
	char text[CENSUS_LINES][220]; unsigned used[CENSUS_LINES], lines = 0, onLine = 0, k;
	for (k = 0; k < CENSUS_LINES; k++) { text[k][0] = 0; used[k] = 0; }
	__try {
		data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
		if (!data || n <= 0 || !here) { if (g_env.log) g_env.log("fetch force: room census: the sprite list is empty or no room is being viewed"); return; }
		for (i = 0; i < n; i++) {
			void *s = data[i], **vt; char kc, nm[40]; unsigned a, b; bool ta = false, tb = false;
			if (!s) continue;
			if (((FnThis)g_env.fnInHostArea)(s, 0) != here) continue;
			inRoom++;
			if (((FnThis)g_env.fnInHostAlpo)(s, 0)) { hosted++; continue; }
			loose++;
			vt = *(void ***)s;
			a = vt ? (unsigned)(size_t)resolve_slot(vt[g_env.vslotClosetClick], &ta) : 0; b = vt ? (unsigned)(size_t)resolve_slot(vt[g_env.vslotGetNewTrea], &tb) : 0;
			if (chest && s == chest) { kc = 'C'; chests++; }
			else if (vt && slot_is(vt[g_env.vslotClosetClick], g_env.stockClosetClick)) { kc = 'K'; closets++; }
			else if (is_cabinet_vt(vt)) { kc = 'A'; cabinets++; }
			else if (vt && slot_is(vt[g_env.vslotGetNewTrea], g_env.stockGetNewTrea)) { kc = 'B'; boxes++; }
			else kc = '.';
			rtti_name(vt, nm, sizeof(nm));
			if (lines < CENSUS_LINES) {
				app(text[lines], sizeof(text[lines]), &used[lines], "%s%c %s s%u %s%08X s%u %s%08X", onLine ? " | " : "", kc, nm, g_env.vslotClosetClick, ta ? "t" : "", a, g_env.vslotGetNewTrea, tb ? "t" : "", b);
				if (++onLine >= CENSUS_PER) { onLine = 0; lines++; }
			}
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { if (g_env.log) g_env.log("fetch force: room census faulted after %d sprites", inRoom); return; }
	if (onLine && lines < CENSUS_LINES) lines++;
	if (g_env.log) {
		g_env.log("fetch force: room census: %d sprites in the list, %d in the viewed room (%d loose, %d inside another sprite): the toy chest %d, closets %d, kitchen cabinets %d, food boxes %d; a loose sprite is listed as K closet, A cabinet, B box, C chest or . other, with its class name (from the table's RTTI) and the two slots that tell them apart (t = a thunk followed to the engine's function; stock closet click %08X, stock box GetNewTrea %08X, stock cabinet click %08X)",
				  n, inRoom, loose, hosted, chests, closets, cabinets, boxes, (unsigned)(size_t)g_env.stockClosetClick, (unsigned)(size_t)g_env.stockGetNewTrea, (unsigned)(size_t)g_env.stockCabinetClick);
		for (k = 0; k < lines; k++) g_env.log("fetch force:   %s", text[k]);
		if (loose > (int)(CENSUS_LINES * CENSUS_PER)) g_env.log("fetch force:   (%d more loose sprites not listed)", loose - (int)(CENSUS_LINES * CENSUS_PER));
	}
}

static void mask_names(char *out, unsigned cap)
{
	unsigned o = 0, k; bool any = false;
	if (!cap) return;
	out[0] = 0;
	for (k = 0; k < (unsigned)FK_COUNT; k++)
		if (g_forceMask & FETCH_KIND_BIT(k)) { app(out, cap, &o, "%s%s", any ? " or " : "", KIND[k]); any = true; }
}

static void force_look(void *baby, Rec *r, unsigned now)
{
	Cand cand[MAX_CAND]; int n, seen[3], hg, hp, why = 0, pri, i, k; char cc[96], hn[24], cn[40], kinds[40]; const Cand *pick; bool genBlocked, feedBlocked, masked = g_forceMask != FETCH_ALL_KINDS;
	kinds[0] = 0;
	g_st.forcedLooks++;
	r->lastLook = now ? now : 1u;
	if (g_censusSeq != g_forceSeq) { g_censusSeq = g_forceSeq; census(); }
	if (!gate_ok(baby, &hg, &hp, &why)) { force_say(baby, "not sent: %s", GATE_TEXT[why]); return; }
	r->headGoal = hg; r->headPri = hp;
	genBlocked = hg != -1 && hp > force_reach();
	feedBlocked = feed_on() ? (hg != -1 && hp > g_env.feedPriority) : genBlocked;
	if (hg != -1 && hp >= g_env.busyPriority && !genBlocked && asleep_of(baby) == 1) {
		force_say(baby, "not sent: she is asleep (her head goal %s at priority %d is inside the force key's reach, %d)", head_name(hg, hn, sizeof(hn)), hp, force_reach());
		return;
	}
	if (genBlocked && feedBlocked) {
		if (feed_on()) force_say(baby, "not sent: her head goal %s at priority %d cannot be put behind (the busy line is %d; the feeding line is %d); the key goes in front of heads up to %d", head_name(hg, hn, sizeof(hn)), hp, g_env.busyPriority, g_env.feedPriority, force_reach());
		else force_say(baby, "not sent: her head goal %s at priority %d cannot be put behind (the busy line is %d); the key goes in front of heads up to %d", head_name(hg, hn, sizeof(hn)), hp, g_env.busyPriority, force_reach());
		return;
	}
	n = share_out(baby, cand, collect(baby, r, now, cand, MAX_CAND, seen, true), now);
	if (n < MAX_CAND && (g_forceMask & FETCH_KIND_BIT(FK_BOTTLE)) && bottle_cand(baby, &cand[n])) n++;
	for (i = 0, k = 0; i < n; i++) if (cand[i].kind == FK_BOTTLE) k = 1;
	if (k) { for (i = 0, k = 0; i < n; i++) if (!cand[i].food) cand[k++] = cand[i]; n = k; }
	if (masked) {
		mask_names(kinds, sizeof(kinds));
		for (i = 0, k = 0; i < n; i++) if (g_forceMask & FETCH_KIND_BIT(cand[i].kind)) cand[k++] = cand[i];
		n = k;
		if (n <= 0) {
			force_say(baby, "not sent: this key sends her only to the kinds [%s] and none of them can be used in her room (the chest seen %d; closets seen %d; food boxes seen %d; a closet needs a toy showing and a box something in it)", kinds, seen[0], seen[1], seen[2]);
			return;
		}
	}
	if (genBlocked) {
		for (i = 0, k = 0; i < n; i++) if (cand_feed(&cand[i])) cand[k++] = cand[i];
		n = k;
		if (n <= 0) {
			if (masked) force_say(baby, "not sent: her head goal %s at priority %d keeps the kinds [%s] off (the busy line is %d)", head_name(hg, hn, sizeof(hn)), hp, kinds, g_env.busyPriority);
			else force_say(baby, "not sent: her head goal %s at priority %d keeps the chest and the closets off (the busy line is %d) and nothing to eat can be taken in her room (food boxes seen %d; a bottle needs her hungry)", head_name(hg, hn, sizeof(hn)), hp, g_env.busyPriority, seen[2]);
			return;
		}
		g_st.feedPast++;
	}
	if (n <= 0) {
		force_say(baby, "not sent: nothing in her room can be taken (the chest seen %d; closets seen %d; food boxes seen %d; each needs something she can reach or one showing)", seen[0], seen[1], seen[2]);
		return;
	}
	pick = &cand[rnd() % (unsigned)n];
	pri = trip_priority(baby, pick, true, hg, hp);
	describe(pick->c, cc, sizeof(cc));
	cn[0] = '?'; cn[1] = 0;
	__try { rtti_name(*(void ***)pick->c, cn, sizeof(cn)); } __except (EXCEPTION_EXECUTE_HANDLER) { cn[0] = '?'; cn[1] = 0; }
	if (add_trip(baby, r, pick, now, true)) {
		g_st.forcedTrips++;
		force_say(baby, "sent to a %s %s (class %s) at priority %d over her head goal %s at %d (%d containers could have been picked)", KIND[pick->kind], cc, cn, pri, head_name(hg, hn, sizeof(hn)), hp, n);
	} else
		force_say(baby, "the trip to a %s %s was refused: the fetch: trip lines above say what her queue held", KIND[pick->kind], cc);
}

static void test_say(void *baby, const char *fmt, ...)
{
	char me[40], msg[360]; va_list ap; int n;
	guid_hex(baby, me, sizeof(me));
	va_start(ap, fmt); n = _vsnprintf(msg, sizeof(msg) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = (int)sizeof(msg) - 1;
	msg[n] = 0;
	if (g_env.log) g_env.log("fetch want test: baby %s: %s", me, msg);
	if (g_env.note) g_env.note("fetch_wanttest,%s,%s", me, msg);
}

typedef void (__fastcall *SetWantFn)(void *self, void *edx, int want, int strength);

static bool find_misses(void *baby, int concept, bool *faulted)
{
	__try { return ((FindFn)g_env.stockFind)(baby, NULL, concept) == NULL; }
	__except (EXCEPTION_EXECUTE_HANDLER) { *faulted = true; return false; }
}

static bool add_want_goal(void *baby, int pri, int *atOut)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *gm = NULL; char *q; int cap, at = -1; bool in = false;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = g_env.goalWant;
		AT(buf, g_env.offTokPriority, int) = pri;
		q = queue_of(baby, &gm, &cap);
		if (gm) ((AddFn)g_env.stockAddGoal)(gm, 0, buf);
		q = queue_of(baby, NULL, &cap);
		at = q ? find_goal(q, cap, g_env.goalWant, false) : -1;
		in = at >= 0;
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	*atOut = at;
	return in;
}

static int g_testWhat = FETCH_WANT_TOY;

static void give_want(void *baby, Rec *r, unsigned now, int hg, int hp, int concept, const char *what, const char *extra, const char *noun, const char *thing, int passed)
{
	int pri, at = -1; char hn[24];
	__try { ((SetWantFn)g_env.fnSetWant)(baby, NULL, concept, g_env.wantStrength); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; test_say(baby, "not started: the game's own want setter faulted"); return; }
	pri = force_reach();
	if (!add_want_goal(baby, pri, &at)) {
		g_st.testRefused++;
		test_say(baby, "gave her the want %d but the game's AddGoal kept no want-and-seek goal at priority %d (her head goal %s at %d; the queue is in the fetch: lines above if the refusal dump is on)", concept, pri, head_name(hg, hn, sizeof(hn)), hp);
		return;
	}
	r->testAt = now ? now : 1u; r->wantAt = 0; g_st.testStarted++;
	test_say(baby, "gave her the want %d (%s; the game's own search finds none for it in her room%s; %d %s concepts it does find %s for were passed over) at strength %d and queued want and seek at priority %d, place %d, over her head goal %s at %d: "
	               "the plan looks every tenth tick from its step 8, so a fetch_want line and a fetch_trip line should follow within a few seconds", concept, what, extra, passed, noun, thing, g_env.wantStrength, pri, at, head_name(hg, hn, sizeof(hn)), hp);
}

static void want_test_food(void *baby, Rec *r, unsigned now, int hg, int hp)
{
	int cand[CC_TABLE_MAX], span = 0, start, i, concept = -1, hit = 0, unserved = 0; unsigned nf; bool faulted = false, flavor = g_testWhat == FETCH_WANT_FLAVOR; Cand cc[MAX_CAND];
	if (!g_env.cravingFood) { g_st.testGated++; test_say(baby, "not started: cravings for food are off (fetch_craving_food=0, or the part could not start them: see the toy and treat fetch lines at load)"); return; }
	nf = concept_foods(cand, CC_TABLE_MAX);
	for (i = 0; i < (int)nf; i++) if (flavor ? concept_is_flavor(cand[i]) : concept_pairs_on() ? concept_is_pair(cand[i]) : concept_is_food_kind(cand[i])) cand[span++] = cand[i];
	if (span == 0) {
		g_st.testNoMiss++;
		test_say(baby, "not started: there is no %s concept to give her a want for%s", flavor ? "flavor" : "food-kind", flavor ? " (the flavor concepts are off: concept_flavors=0, or flavor matching did not come up)" : "");
		return;
	}
	start = (int)(rnd() % (unsigned)span);
	for (i = 0; i < span; i++) {
		int c = cand[(start + i) % span]; bool miss = find_misses(baby, c, &faulted);
		if (faulted) break;
		if (!miss) { hit++; continue; }
		if (want_cands(baby, r, now, c, true, cc) > 0) { concept = c; break; }
		unserved++;
	}
	if (faulted) { g_st.faults++; test_say(baby, "not started: the game's own search faulted"); return; }
	if (concept < 0) {
		g_st.testNoMiss++;
		test_say(baby, "not started: no %s concept she could be sent for: of the %d, %d are answered by a food in her room already (the game's own search finds one) and %d have no food in a chest, basket, closet, cabinet or food box in this room (put %s in one and press again)",
		         flavor ? "flavor" : "food-kind", span, hit, unserved, flavor ? "a food of a flavor" : "a food of one kind (a milk bottle, a jar, a cookie)");
		return;
	}
	give_want(baby, r, now, hg, hp, concept, flavor ? "a flavor" : "a food kind", " and a container in it holds a food for it", flavor ? "flavor" : "food-kind", "a food", hit + unserved);
}

static void want_test(void *baby, Rec *r, unsigned now)
{
	int hg, hp, why = 0, span, start, i, concept = -1, answered = 0, cand[CC_TABLE_MAX]; unsigned nl, nAll; char hn[24]; bool faulted = false;
	g_st.testLooks++;
	if (!gate_ok(baby, &hg, &hp, &why)) { g_st.testGated++; test_say(baby, "not started: %s", GATE_TEXT[why]); return; }
	r->headGoal = hg; r->headPri = hp;
	if (hg != -1 && hg == g_env.goalWant) { g_st.testGated++; test_say(baby, "left alone: she is already doing want and seek (priority %d)", hp); return; }
	if (hg != -1 && hp > force_reach()) {
		g_st.testGated++;
		test_say(baby, "not started: her head goal %s at priority %d cannot be put behind (the test goes in front of heads up to %d)", head_name(hg, hn, sizeof(hn)), hp, force_reach());
		return;
	}
	if (asleep_of(baby) == 1) { g_st.testGated++; test_say(baby, "not started: she is asleep"); return; }
	if (g_testWhat != FETCH_WANT_TOY) { want_test_food(baby, r, now, hg, hp); return; }
	nAll = concept_toys(cand, CC_TABLE_MAX, false);
	nl = concept_toys(cand, CC_TABLE_MAX, true);
	for (span = 0, i = 0; i < (int)nl; i++) if (cand[i] >= g_env.toyFirst && cand[i] <= g_env.toyLast) cand[span++] = cand[i];
	if (span == 0) {
		g_st.testNoMiss++;
		test_say(baby, "not started: none of the toy concepts (%d..%d) is live, so there is no toy to give her a want for (the startup scan of the installed toys found no toy that carries one)", g_env.toyFirst, g_env.toyLast);
		return;
	}
	start = (int)(rnd() % (unsigned)span);
	for (i = 0; i < span; i++) {
		int c = cand[(start + i) % span];
		if (find_misses(baby, c, &faulted)) { concept = c; break; }
		if (faulted) break;
		answered++;
	}
	if (faulted) { g_st.faults++; test_say(baby, "not started: the game's own search faulted"); return; }
	if (concept < 0) {
		g_st.testNoMiss++;
		if (concept_gate_on())
			test_say(baby, "not started: the game's own search finds a toy in her room for every toy concept (%d..%d) that an installed toy carries (%d of %u), so no toy want of hers could miss; put some toys away and press again", g_env.toyFirst, g_env.toyLast, span, nAll);
		else
			test_say(baby, "not started: the game's own search finds a toy in her room for every toy concept (%d..%d), so no toy want of hers could miss; put some toys away and press again", g_env.toyFirst, g_env.toyLast);
		return;
	}
	give_want(baby, r, now, hg, hp, concept, "a toy", "", "toy", "a toy", answered);
}

static void end_trip(void *baby, Rec *r, const char *outcome, unsigned now, bool secs)
{
	char me[40], cc[96]; int k = r->kind;
	guid_hex(baby, me, sizeof(me)); describe(r->container, cc, sizeof(cc));
	if (g_env.note) g_env.note("fetch_end,%s,kind=%s,container=[%s],outcome=%s,secs=%u,last_plan=%d/%d,goal_status=%d,baby_state=%d,holds=%d,item_gap_px=%d,item_in_host=%d", me, KIND[k], cc, outcome, secs ? (now - r->since) / 1000u : 0u,
	                           r->lastPlanState, r->lastPlanStep, r->lastGoalStatus, r->lastBabyState, r->lastHolds, r->lastGap, r->lastInHost);
	widen_restore(baby, r, "trip_end");
	horizon_restore(baby, r, "trip_end");
	r->open = false; r->craving = false; r->craveConcept = -1; r->noCryAt = 0; r->ever = true; r->lastEnd = now;
}

static void feed_end(void *baby, Rec *r, unsigned now)
{
	r->lastFeedEnd = now ? now : 1u;
	if (r->kind == FK_SPOON && r->result == 3 && is_real(r->item) && AT(baby, g_env.offShift, void *) == r->item) {
		r->lastFeedEnd = 0; r->lastLook = 0; r->mealNext = 0;
		if (fkind(r->item) == 2) { r->treat = r->item; r->eatUntil = now + EAT_WAIT_MS; r->lastFood = now ? now : 1u; }
	}
}

static void bottle_after_grab(void *baby, Rec *r, unsigned now);

static void monitor(void *baby, Rec *r, unsigned now)
{
	char *q; int cap, at; void *gm;
	q = queue_of(baby, &gm, &cap);
	at = q ? find_goal(q, cap, r->food ? g_env.goalFood : goal_for(r->kind), true) : -1;
	if (at < 0) {
		const char *out; bool crave;
		if (r->kind == FK_BOTTLE && r->pickup) { bottle_after_grab(baby, r, now); return; }
		if (r->result == 3 && r->food) out = "released";
		else if (r->result == 3) { out = r->kind == FK_BOWL ? "dipped" : r->kind == FK_BOTTLE ? "marked" : "grabbed"; g_st.grabbed[r->kind]++; }
		else if (r->result == 4) out = r->why ? r->why : "plan_failed";
		else { out = "interrupted"; g_st.interrupted++; }
		if (r->result == 3 && r->kind == FK_BOX && is_real(r->item)) { r->treat = r->item; r->eatUntil = now + EAT_WAIT_MS; r->lastFood = now; }
		if (r->kind == FK_SPOON || r->kind == FK_BOWL) feed_end(baby, r, now);
		crave = r->craving;
		end_trip(baby, r, out, now, true);
		if (r->shared) { r->shared = false; r->ever = false; r->hungryAt = 0; }
		if (r->food && r->result == 3) { if (!crave) r->ever = false; r->lastFeedEnd = 0; r->lastLook = 0; r->lastRelease = now ? now : 1u; }
		return;
	}
	if (r->kind == FK_BOTTLE && r->phase < 2 && !is_real(AT(baby, g_env.offShift, void *)) && friend_has(baby, r->container, now)) {
		void *active = ((FnThis)(*(void ***)gm)[g_env.vslotGoalMgrActive])(gm, 0);
		g_st.shareEnded++; share_note(baby, r->container, "a_friend_has_it_now");
		if (active == (void *)place(q, at)) plan_fail(baby);
		else AT(place(q, at), g_env.offTokStatus, int) = g_env.statusDelete;
		r->why = "a_friend_has_it"; r->result = 4; r->shared = true;
		return;
	}
	if (now - r->since > g_env.giveUpMs) {
		void *active = ((FnThis)(*(void ***)gm)[g_env.vslotGoalMgrActive])(gm, 0);
		g_st.gaveUp++;
		if (active == (void *)place(q, at)) plan_fail(baby);
		else AT(place(q, at), g_env.offTokStatus, int) = g_env.statusDelete;
		r->why = "gave_up"; r->result = 4;
	}
}

static int retire_release(void *baby, void *item, int ours)
{
	int cap, i, g, n = 0; char *q;
	if (!g_env.retireRelease || g_env.goalThrow < 0 || g_env.goalDrop < 0 || !g_env.offTokSprite1 || !item || ours < 0) return 0;
	q = queue_of(baby, NULL, &cap);
	if (!q || goal_of(place(q, 0)) != ours) return 0;
	for (i = 1; i < cap; i++) {
		g = goal_of(place(q, i));
		if (g == -1) break;
		if ((g == g_env.goalThrow || g == g_env.goalDrop) && AT(place(q, i), g_env.offTokSprite1, void *) == item) {
			AT(place(q, i), g_env.offTokStatus, int) = g_env.statusDelete;
			n++;
		}
	}
	g_st.retired += (unsigned)n;
	return n;
}

#define WATCH_MS        12000u
#define WATCH_EVERY_MS  1000u

static bool drop_goal(void *baby, void *bottle, int priority, int *placeOut)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *gm = NULL; bool linked = false; int cap = 0, i, g, at = -1; char *q = NULL;
	*placeOut = -1;
	if (g_env.goalDrop < 0 || !g_env.offTokSprite1 || !baby || !bottle) return false;
	if (!g_env.stockAddGoal || !g_env.fnTokenCtor || !g_env.fnTokenDtor || !g_env.linkAssign) return false;
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = g_env.goalDrop;
		AT(buf, g_env.offTokPriority, int) = priority;
		linked = g_env.linkAssign((char *)buf + g_env.offTokLink1, bottle);
		if (linked) { q = queue_of(baby, &gm, &cap); if (gm) ((AddFn)g_env.stockAddGoal)(gm, 0, buf); }
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	q = queue_of(baby, NULL, &cap);
	if (!linked || !q) return false;
	for (i = 0; i < cap; i++) {
		g = goal_of(place(q, i));
		if (g == -1) break;
		if (g == g_env.goalDrop && AT(place(q, i), g_env.offTokSprite1, void *) == bottle) { at = i; break; }
	}
	*placeOut = at;
	return at >= 0;
}

static bool put_down_goal(void *baby, void *bottle, int *placeOut)
{
	*placeOut = -1;
	return g_env.bottlePutDown && drop_goal(baby, bottle, g_env.putDownPriority, placeOut);
}

static void fumble(void *baby, Rec *r, void *item, unsigned now)
{
	int pl = -1, dup = 0; char me[40], bb[96]; bool ok = drop_goal(baby, item, 100, &pl);
	if (ok && pl == 0) dup = retire_release(baby, item, g_env.goalDrop);
	g_st.fumbled++; if (!ok) g_st.fumbleNoDrop++;
	r->fumbleAt = now ? now : 1u; r->lastFeedEnd = now ? now : 1u;
	guid_hex(baby, me, sizeof(me)); describe(item, bb, sizeof(bb));
	if (g_env.note) g_env.note("fetch_fumble,%s,item=[%s],drop_goal=%d,place=%d,retired=%d,drive=%d", me, bb, ok ? 1 : 0, pl, dup, drive_of(baby));
}

static bool land_bottle(void *baby, void *bottle)
{
	if (!g_env.vslotGetRect || !g_env.vslotSetRect) return false;
	__try { land_at_feet(bottle, baby); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void put_watch(void *baby, Rec *r, unsigned now)
{
	char me[40]; const int *b, *a;
	if ((int)(now - r->watchUntil) > 0) { r->watchItem = NULL; return; }
	if ((int)(now - r->watchNext) < 0) return;
	r->watchNext = now + WATCH_EVERY_MS;
	if (!g_env.note) return;
	__try {
		b = rect_of(r->watchItem); a = rect_of(baby);
		if (!b || !a) return;
		guid_hex(baby, me, sizeof(me));
		g_env.note("fetch_bottle_where,%s,bottle=%p,since_ms=%u,held_by_her=%d,bottle_rect=%d:%d:%d:%d,baby_rect=%d:%d:%d:%d,gap_px=%d", me, r->watchItem, (unsigned)(now - r->watchSince),
				   AT(baby, g_env.offShift, void *) == r->watchItem ? 1 : 0, b[0], b[1], b[2], b[3], a[0], a[1], a[2], a[3], rect_gap(a, b));
	} __except (EXCEPTION_EXECUTE_HANDLER) { r->watchItem = NULL; }
}

static void follow_up(void *baby, Rec *r, unsigned now)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *gm = NULL; char me[40], tt[96]; bool linked = false, over = false; int cap, hg, hp, pri, retired = 0; char *q;
	if (r->open) return;
	if ((int)(now - r->eatUntil) > 0) { g_st.eatDropped++; r->treat = NULL; return; }
	if (AT(baby, g_env.offShift, void *) != r->treat) return;
	if (!can_hold(baby, false)) { void *t = r->treat; r->treat = NULL; fumble(baby, r, t, now); return; }
	guid_hex(baby, me, sizeof(me)); describe(r->treat, tt, sizeof(tt));
	head_of(baby, &hg, &hp); pri = feeding_goal_priority(hg, hp);
	if (g_env.treatHeldPriority > pri && asleep_of(baby) != 1) { pri = g_env.treatHeldPriority; over = true; }
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = g_env.goalEat;
		AT(buf, g_env.offTokPriority, int) = pri;
		linked = g_env.linkAssign((char *)buf + g_env.offTokLink1, r->treat);
		if (linked) { q = queue_of(baby, &gm, &cap); if (gm) ((AddFn)g_env.stockAddGoal)(gm, 0, buf); }
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	if (linked) { g_st.eatQueued++; if (g_env.sitDown) { g_env.sitDown(baby, r->sitNow); if (g_env.dockAt) g_env.dockAt(baby, r->sitNow ? r->dockBowl : NULL); if (r->sitNow) g_st.hereSat++; r->sitNow = false; } if (over) g_st.heldTreatAt++; retired = retire_release(baby, r->treat, g_env.goalEat); } else g_st.eatDropped++;
	if (g_env.note) g_env.note("fetch_eat,%s,treat=[%s],priority=%d,outcome=%s,held_priority=%d,retired=%d", me, tt, pri, linked ? "queued" : "no_link", over ? 1 : 0, retired);
	r->treat = NULL;
}

#define MEAL_OVER_MS   30000u
#define CHAIR_REST_MS  700u
#define SPOON_CHK_MS   100u
static void bite(void *baby, Rec *r, unsigned now, bool settle)
{
	int d = drive_of(baby);
	if (r->biteAt && now - r->biteAt > MEAL_OVER_MS) { r->bites = 0; r->given = false; }
	if (settle) r->given = true;
	r->bites++; r->biteAt = now ? now : 1u;
	r->sitNow = g_env.spoonHere && g_env.sitDown && (r->given || r->bites > 2 || (d >= 0 && g_env.hungryBelow - d > g_env.sitNeed));
}

static void *bowl_at(void *baby, void *here)
{
	const char *vec = (const char *)g_env.fastList; void **data = *(void ***)(vec + 0), *best = NULL; int i, n = *(int *)(vec + 4), d, bd = 0; const int *a = rect_of(baby), *b;
	for (i = 0; data && a && i < n; i++) {
		void *s = data[i];
		if (!s || s == baby || fkind(s) != 3 || ((FnThis)g_env.fnInHostArea)(s, 0) != here || ((FnThis)g_env.fnInHostAlpo)(s, 0) || !(b = rect_of(s))) continue;
		d = rect_gap(a, b);
		if (d <= g_env.reachPx && (!best || d < bd)) { best = s; bd = d; }
	}
	return best;
}

static void *spoon_held_out(void *baby)
{
	const char *vec = (const char *)g_env.fastList; void **data = *(void ***)(vec + 0); int i, n = *(int *)(vec + 4); const int *a = rect_of(baby), *b;
	for (i = 0; data && a && i < n; i++) {
		if (!data[i] || data[i] == baby || fkind(data[i]) != 1 || !g_env.spoonOffered(data[i])) continue;
		b = rect_of(data[i]);
		return b && rect_gap(a, b) <= g_env.offerPx && 3 * ((b[1] + b[3]) / 2 - a[1]) <= 2 * (a[3] - a[1]) ? data[i] : NULL;
	}
	return NULL;
}

static bool in_fight(void *baby, int hg)
{
	return g_env.fightYield && g_env.goalFight >= 0 && (hg == g_env.goalFight || AT(baby, g_env.offState, int) == g_env.stateFight);
}

static void end_fight(void *baby, Rec *r, unsigned now, const char *why)
{
	int cap, i, n = 0; char *q = queue_of(baby, NULL, &cap), me[40]; void *held = AT(baby, g_env.offShift, void *);
	for (i = 0; q && i < cap && goal_of(place(q, i)) != -1; i++)
		if (goal_of(place(q, i)) == g_env.goalFight && AT(place(q, i), g_env.offTokStatus, int) != g_env.statusDelete) { AT(place(q, i), g_env.offTokStatus, int) = g_env.statusDelete; n++; }
	if (is_real(held) && fkind(held) == 0) g_env.letGo(baby);
	if (!n) return;
	r->fightAt = now ? now : 1u; g_st.fightsOver++;
	if (g_env.note) { guid_hex(baby, me, sizeof(me)); g_env.note("fetch_fight,%s,outcome=over,why=%s,drive=%d", me, why, drive_of(baby)); }
}
#define FIGHT_LEAVE_MS 2000u

static bool spoon_here(void *baby, Rec *r, unsigned now)
{
	void *held, *here, *seat = NULL, *bowl, *sp; int hg = -1, hp = 0, cap, at; bool empty, took = false, fight; char me[40], *q;
	if (!g_env.spoonHere || !feed_on() || !g_env.onFeed || !g_kindOn[FK_BOWL] || r->treat || r->suckleState || !g_env.herePtr) return false;
	held = AT(baby, g_env.offShift, void *); empty = is_real(held) && fkind(held) == 1;
	head_of(baby, &hg, &hp); fight = in_fight(baby, hg);
	if (is_real(held) && !empty && !(fight && fkind(held) == 0)) { r->spoonSeen = NULL; return false; }
	if (!empty) {
		r->emptyAt = 0;
		if (r->spoonChk && now - r->spoonChk < SPOON_CHK_MS) return false;
		r->spoonChk = now ? now : 1u;
		sp = g_env.spoonOffered ? spoon_held_out(baby) : NULL;
		if (!sp) { r->spoonSeen = NULL; return false; }
		if (r->spoonSeen != sp) { r->spoonSeen = sp; r->spoonSince = now; return false; }
		if (now - r->spoonSince < g_env.offerMs) return false;
	}
	else if (r->open) return false;
	if (g_env.fightYield && AT(baby, g_env.offState, int) == g_env.stateDock) return false;
	here = *g_env.herePtr;
	if (!here || ((FnThis)g_env.fnInHostArea)(baby, 0) != here || AT(baby, g_env.offHeldByHand, unsigned char) || AT(baby, g_env.offState, int) == g_env.stateHeld || asleep_of(baby) == 1 || !g_env.spoonOk(baby)) return false;
	bowl = g_env.chairBowl(baby, &seat);
	if (!seat) {
		if (((FnThis)g_env.fnInHostAlpo)(baby, 0)) return false;
		bowl = bowl_at(baby, here);
		if (fight && bowl && (hg == g_env.goalFight || now - r->fightAt < FIGHT_LEAVE_MS)) { end_fight(baby, r, now, empty ? "spoon_in_hand" : "spoon_held_out"); return true; }
		if (empty ? hg != -1 && (hp > g_env.feedPriority || (!release_head(baby, held, hg) && hungry_blocks(hg, hp))) : offer_blocks(r, hg, hp)) return false;
	}
	if (!bowl) return false;
	if (!empty) {
		r->spoonSeen = NULL;
		if (!g_env.spoonTake(baby, sp)) return false;
		if (r->open) {
			q = queue_of(baby, NULL, &cap); at = q ? find_goal(q, cap, goal_for(r->kind), false) : -1;
			if (at >= 0) AT(place(q, at), g_env.offTokStatus, int) = g_env.statusDelete;
			end_trip(baby, r, "given_a_spoon", now, true);
		}
		held = sp; took = true; g_st.hereGiven++; r->bites = 0; r->biteAt = 0;
	}
	if (seat && !took) {
		if (!r->emptyAt) { r->emptyAt = now ? now : 1u; return true; }
		if (now - r->emptyAt < CHAIR_REST_MS) return true;
	}
	if (!g_env.feedDip(baby, held, bowl)) { g_st.dipRefused++; return took; }
	r->emptyAt = 0; r->lastFood = now ? now : 1u; g_st.hereBites++; if (seat) g_st.hereChair++;
	r->dockBowl = seat ? NULL : bowl; bite(baby, r, now, took);
	guid_hex(baby, me, sizeof(me));
	if (g_env.note) g_env.note("fetch_bite,%s,where=%s,given=%d,bite=%d,sits=%d,drive=%d,head_goal=%d,head_priority=%d", me, seat ? "high_chair" : "floor", took ? 1 : 0, r->bites, seat || r->sitNow ? 1 : 0, drive_of(baby), hg, hp);
	if (seat) { r->sitNow = false; return true; }
	r->treat = held; r->eatUntil = now + EAT_WAIT_MS;
	follow_up(baby, r, now);
	return true;
}

#define BOTTLE_WAIT_MS   9000u
#define BOTTLE_SEEN_MS   3000u
#define BOTTLE_WATCH_MS  300000u
#define BOTTLE_LOG_CAP   30u
static unsigned g_bottleLines;

static void bottle_drop(void *baby, Rec *r, const char *why)
{
	char me[40], bb[96]; unsigned now = g_env.now();
	guid_hex(baby, me, sizeof(me)); describe(r->bottle, bb, sizeof(bb));
	if (g_env.bottleClear) g_env.bottleClear(baby);
	if (g_env.note) g_env.note("fetch_bottle,%s,bottle=[%s],outcome=%s", me, bb, why);
	if (g_env.log && g_bottleLines < BOTTLE_LOG_CAP) { g_bottleLines++; g_env.log("fetch: bottle trip: baby %s, bottle [%s]: %s", me, bb, why); }
	r->suckleState = 0; r->bottle = NULL; r->suckleHeld = false; r->letGo = false; r->lastFeedEnd = now ? now : 1u;
}

static void bottle_follow(void *baby, Rec *r, unsigned now)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *gm = NULL; char me[40], bb[96]; char *q; int cap, at, hg, hp, pri, retired = 0; bool linked = false, over = false;
	if (r->suckleState == 1) {
		if (r->open) return;
		if ((unsigned)(now - r->suckleAt) > BOTTLE_WAIT_MS) { bottle_drop(baby, r, "the trip ended but the suckle goal was not queued in time: given up"); return; }
		if (!is_real(r->bottle) || fkind(r->bottle) != 4 || !(r->suckleHeld ? AT(baby, g_env.offShift, void *) == r->bottle : funheld(r->bottle)) || !fbottle_ok(baby)) { bottle_drop(baby, r, "the bottle was taken or she is not hungry any more: not queued"); return; }
		guid_hex(baby, me, sizeof(me)); describe(r->bottle, bb, sizeof(bb));
		head_of(baby, &hg, &hp); pri = feeding_goal_priority(hg, hp);
		if (r->suckleHeld && g_env.heldPriority > pri && asleep_of(baby) != 1) { pri = g_env.heldPriority; over = true; }
		((FnThis)g_env.fnTokenCtor)(buf, 0);
		__try {
			AT(buf, g_env.offTokGoal, int) = g_env.goalSuckle;
			AT(buf, g_env.offTokPriority, int) = pri;
			linked = g_env.linkAssign((char *)buf + g_env.offTokLink1, r->bottle);
			if (linked) { q = queue_of(baby, &gm, &cap); if (gm) ((AddFn)g_env.stockAddGoal)(gm, 0, buf); }
		}
		__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
		q = queue_of(baby, NULL, &cap);
		at = (linked && q) ? find_goal(q, cap, g_env.goalSuckle, false) : -1;
		if (at < 0) { g_st.suckleRefused++; bottle_drop(baby, r, linked ? "the game's AddGoal did not keep the suckle goal" : "the suckle goal could not be linked to the bottle"); return; }
		g_st.suckleQueued++; if (over) g_st.heldAt++; r->suckleState = 2;
			if (r->suckleHeld) retired = retire_release(baby, r->bottle, g_env.goalSuckle);     r->suckleQueuedAt = now ? now : 1u;
		if (g_env.note) g_env.note("fetch_bottle,%s,bottle=[%s],outcome=suckle_queued,place=%d,head_goal=%d,head_priority=%d,priority=%d,held_priority=%d,retired=%d", me, bb, at, hg, hp, pri, over ? 1 : 0, retired);
		if (g_env.log && g_bottleLines < BOTTLE_LOG_CAP) { g_bottleLines++; g_env.log("fetch: bottle trip: baby %s, bottle [%s]: the engine's suckle goal is queued at priority %d (place %d)", me, bb, pri, at); }
		return;
	}
	if (r->suckleState < 2) return;
	q = queue_of(baby, NULL, &cap);
	at = q ? find_goal(q, cap, g_env.goalSuckle, false) : -1;
	if (at >= 0) {
		if (r->suckleState == 2) {
			g_st.suckleSeen++; r->suckleState = 3;
			guid_hex(baby, me, sizeof(me));
			if (g_env.note) g_env.note("fetch_bottle,%s,outcome=suckle_in_queue,place=%d,status=%d,drive=%d", me, at, AT(place(q, at), g_env.offTokStatus, int), drive_of(baby));
		}
		if ((unsigned)(now - r->suckleQueuedAt) > BOTTLE_WATCH_MS) { g_st.suckleLate++; bottle_drop(baby, r, "the suckle goal is still in her queue after five minutes: no longer watched"); }
		return;
	}
	{
		const char *how; char msg[420], put[260]; int after;
		if (r->suckleState == 2 && (unsigned)(now - r->suckleQueuedAt) < BOTTLE_SEEN_MS) return;
		after = drive_of(baby);
		if (r->suckleState == 3) { g_st.suckleEnded++; how = "the suckle goal ended"; } else { g_st.suckleNeverRan++; how = "the suckle goal was gone before a tick saw it"; }
		put[0] = 0;
		if ((!r->suckleHeld || r->letGo) && is_real(r->bottle)) {
			void *item = r->bottle; bool held = AT(baby, g_env.offShift, void *) == item; int pl = -1;
			if (held && g_env.bottlePutDown) {
				if (put_down_goal(baby, item, &pl)) {
					int dup = pl == 0 ? retire_release(baby, item, g_env.goalDrop) : 0;
					g_st.putDownQueued++;
					_snprintf(put, sizeof(put), "; put down: the game's own drop goal %d is queued for it at priority %d (place %d; %d duplicate throw or drop goals deleted)", g_env.goalDrop, g_env.putDownPriority, pl, dup);
				} else g_st.putDownRefused++;
			}
			if (!put[0] && g_env.bottleRelease && g_env.bottleRelease(baby, item)) {
				g_st.bottleLet++;
				if (held && g_env.bottleLand && land_bottle(baby, item)) { g_st.putDownLanded++; _snprintf(put, sizeof(put), g_env.bottlePutDown ? "; let go (the drop goal could not be queued) and stood at her feet" : "; let go and stood at her feet"); }
				else _snprintf(put, sizeof(put), "; let go");
			}
			put[sizeof(put) - 1] = 0;
			if (put[0] && held && (g_env.bottlePutDown || g_env.bottleLand)) { r->watchItem = item; r->watchSince = now; r->watchUntil = now + WATCH_MS; r->watchNext = now; }
		}
		_snprintf(msg, sizeof(msg), "%s after %u s; food drive %d at the arrival and %d now%s", how, (unsigned)(now - r->suckleQueuedAt) / 1000u, r->suckleDrive, after, put);
		msg[sizeof(msg) - 1] = 0;
		bottle_drop(baby, r, msg);
	}
}

static void bottle_after_grab(void *baby, Rec *r, unsigned now)
{
	void *bottle = r->item, *held = NULL; bool holds = false, hungry = false, floor_ok = false, again = false, sent = false; int gap = -1; const char *out, *how = NULL; char me[40], bb[96]; unsigned tries = r->grabTries;
	r->pickup = false;
	__try {
		const int *a = rect_of(baby), *b = rect_of(bottle);
		held = AT(baby, g_env.offShift, void *);
		holds = is_real(bottle) && held == bottle && fkind(bottle) == 4;
		hungry = fbottle_ok(baby);
		gap = (a && b) ? rect_gap(a, b) : -1;
		again = !holds && is_real(bottle) && fkind(bottle) == 4 && funheld(bottle) && !((FnThis)g_env.fnInHostAlpo)(bottle, 0) && !is_real(held);
		floor_ok = again && gap >= 0 && gap <= g_env.reachPx;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "the bottle trip's end", (unsigned)GetExceptionCode()); holds = false; floor_ok = false; again = false; }
	if (holds) out = "grabbed";
	else if (r->result == 4) out = r->why ? r->why : "plan_failed";
	else if (r->result == 3) out = "no_hold";
	else { out = "interrupted"; g_st.interrupted++; }
	if (r->result == 3) g_st.grabbed[FK_BOTTLE]++;
	end_trip(baby, r, out, now, true);
	guid_hex(baby, me, sizeof(me)); describe(bottle, bb, sizeof(bb));
	if (holds) {
		bool marked = false;
		if (!hungry) how = "she holds it but is no longer hungry: she keeps it, nothing queued";
		else if (!can_hold(baby, true)) { fumble(baby, r, bottle, now); how = "she took it but her grasp is below the stage that holds a bottle: she drops it"; }
		else {
			__try { marked = g_env.bottleMark(baby, bottle, now + g_env.suckleWindowMs); }
			__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "selffeed's bottle_mark (the pick-up's end)", (unsigned)GetExceptionCode()); marked = false; }
			if (!marked) how = "she holds it but selffeed would not mark it: she keeps it, nothing queued";
		}
		if (how) {
			g_st.pickKept++; r->lastFeedEnd = now ? now : 1u;
		} else {
			g_st.pickHeld++;
			r->bottle = bottle; r->suckleHeld = true; r->letGo = true; r->suckleState = 1; r->suckleAt = now ? now : 1u; r->suckleDrive = drive_of(baby);
			how = "she took the bottle in her hands: marked as the bottle in her hand, the suckle goal is queued now, and she lets it go when it ends";
		}
	} else if (r->result != 0 && g_env.bottleHeldOnly) {
		if (again && hungry && tries + 1u < BOTTLE_GRAB_TRIES) {
			Cand c; int hg = -1, hp = 0;
			c.c = bottle; c.kind = FK_BOTTLE; c.food = false;
			head_of(baby, &hg, &hp); r->headGoal = hg; r->headPri = hp;
			sent = add_trip(baby, r, &c, now, false, NULL);
		}
		if (sent) { r->grabTries = tries + 1u; g_st.pickRetried++; how = "the game's grab did not take the bottle: she goes to pick it up again (no drink until she holds it)"; }
		else {
			g_st.pickLost++; r->lastFeedEnd = now ? now : 1u;
			how = tries + 1u >= BOTTLE_GRAB_TRIES ? "the game's grab did not take the bottle three times: given up, no drink (she drinks only from a bottle she holds)"
			                                      : "the game's grab did not take the bottle and she cannot be sent for it again (gone, taken, in a box, hands full, not hungry, or the game refused the trip): no drink";
		}
	} else if (r->result != 0 && floor_ok && hungry) {
		bool marked = false;
		__try { marked = g_env.bottleMark(baby, bottle, now + g_env.suckleWindowMs); }
		__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "selffeed's bottle_mark (the pick-up's fallback)", (unsigned)GetExceptionCode()); marked = false; }
		if (marked) {
			g_st.pickFloor++;
			r->bottle = bottle; r->suckleHeld = false; r->letGo = false; r->suckleState = 1; r->suckleAt = now ? now : 1u; r->suckleDrive = drive_of(baby);
			how = "the game's grab did not take the bottle: she drinks from it where it lies, as before";
		} else { g_st.pickLost++; r->lastFeedEnd = now ? now : 1u; how = "the game's grab did not take the bottle and selffeed would not mark it: nothing queued"; }
	} else {
		g_st.pickLost++; r->lastFeedEnd = now ? now : 1u;
		how = r->result == 0 ? "the trip was cut off by another goal: nothing queued" : "the game's grab did not take the bottle and she cannot drink from it where it lies (gone, taken, out of reach, hands full or no longer hungry): nothing queued";
	}
	if (g_env.note) g_env.note("fetch_bottle,%s,bottle=[%s],outcome=pickup_%s,result=%d,gap_px=%d,drive=%d", me, bb, r->suckleState ? (r->suckleHeld ? "held" : "floor") : (holds ? "kept" : sent ? "retry" : "lost"), r->result, gap, drive_of(baby));
	if (g_env.log && g_bottleLines < BOTTLE_LOG_CAP) { g_bottleLines++; g_env.log("fetch: bottle trip: baby %s, bottle [%s]: %s", me, bb, how); }
	if (r->suckleState) bottle_follow(baby, r, now);
}

#define HELD_NOTE_MS   30000u
#define HELD_NOTES     40u
#define HELD_LOG_LINES 10u
static unsigned g_heldNotes, g_heldLogLines;

static void held_say(void *baby, Rec *r, void *bottle, unsigned now, bool forced, bool always, const char *what, int drive)
{
	char me[40], bb[96];
	guid_hex(baby, me, sizeof(me)); describe(bottle, bb, sizeof(bb));
	if (forced) { force_say(baby, "holds a bottle [%s]: %s", bb, what); return; }
	if (!always && r->lastHeldNote && now - r->lastHeldNote < HELD_NOTE_MS) return;
	r->lastHeldNote = now ? now : 1u;
	if (g_env.note && g_heldNotes < HELD_NOTES) { g_heldNotes++; g_env.note("fetch_bottle,%s,bottle=[%s],outcome=held,why=%s,drive=%d", me, bb, what, drive); }
	if (g_env.log && g_heldLogLines < HELD_LOG_LINES) { g_heldLogLines++; g_env.log("fetch: held bottle: baby %s holds [%s]: %s (food drive %d, hungry below %d)", me, bb, what, drive, g_env.hungryBelow); }
}

static bool held_look(void *baby, Rec *r, unsigned now, bool forced)
{
	void *held = NULL; int hg = -1, hp = 0, why = 0, drive = 0; char hn[24], msg[160];
	if (!g_env.onBottle || !g_env.onBottleHeld || !g_kindOn[FK_BOTTLE] || r->suckleState || r->open) return false;
	__try {
		held = AT(baby, g_env.offShift, void *);
		if (!is_real(held) || fkind(held) != 4) return false;
		if (g_env.bottleHanded && g_env.bottleHanded(baby, held)) return false;
		g_st.heldSeen++;
		drive = drive_of(baby);
		if (r->lastFeedEnd && now - r->lastFeedEnd < g_env.feedGapMs) { g_st.heldRested++; held_say(baby, r, held, now, forced, false, "not now: she is resting after her last feeding", drive); return false; }
		if (!can_hold(baby, true)) { held_say(baby, r, held, now, forced, false, "not sent: her grasp is below the stage that holds a bottle", drive); return false; }
		if (!fbottle_ok(baby)) { g_st.heldNotHungry++; held_say(baby, r, held, now, forced, false, "not sent: she is not hungry", drive); return false; }
		if (!gate_ok(baby, &hg, &hp, &why, true)) { g_st.heldGated++; _snprintf(msg, sizeof(msg), "not sent: %s", GATE_TEXT[why]); msg[sizeof(msg) - 1] = 0; held_say(baby, r, held, now, forced, false, msg, drive); return false; }
		r->headGoal = hg; r->headPri = hp;
		if (head_blocks_feed(hg, hp)) {
			g_st.heldBusy++;
			_snprintf(msg, sizeof(msg), "not sent: her head goal %s at priority %d keeps her where she is", head_name(hg, hn, sizeof(hn)), hp); msg[sizeof(msg) - 1] = 0;
			held_say(baby, r, held, now, forced, false, msg, drive);
			return false;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "the held-bottle look", (unsigned)GetExceptionCode()); return false; }
	{
		bool marked = false;
		__try { marked = g_env.bottleMark(baby, held, now + g_env.suckleWindowMs); }
		__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "selffeed's bottle_mark (the held-bottle look)", (unsigned)GetExceptionCode()); return false; }
		if (!marked) { g_st.heldMarkRefused++; held_say(baby, r, held, now, forced, false, "not sent: selffeed would not mark the bottle", drive); return false; }
	}
	g_st.heldMarked++;
	r->bottle = held; r->suckleHeld = true; r->suckleState = 1; r->suckleAt = now ? now : 1u; r->suckleDrive = drive;
	held_say(baby, r, held, now, false, true, "marked: the engine's suckle goal is queued for the bottle in her hand", drive);
	bottle_follow(baby, r, now);
	return r->suckleState != 0;
}

static bool hungry_blocks(int hg, int hp)
{
	const char *nm;
	if (hg == -1 || hg == g_env.goalEat) return false;
	if (hp > g_env.feedPriority) return true;
	if (!head_blocks_feed(hg, hp)) return false;
	nm = names_mode() ? g_env.goalName(hg) : NULL;
	return !(nm && g_env.hungryOver && name_in_list(nm, g_env.hungryOver));
}

static bool closet_is_guess(void *baby, const Cand *c)
{
	ClosetView v; int i;
	if (c->kind != FK_CLOSET || is_cabinet(c->c) || is_food_closet(c->c)) return false;
	if (!closet_view(c->c, &v)) return true;
	for (i = 0; i < v.perPage; i++) if (cell_shown(&v, i) && memo_of(c->c, v.page * v.perPage + i) && memo_cell_ok(baby, c->c, v.page * v.perPage + i)) return false;
	return true;
}

#define CHOICE_MS    5000u
#define CHOICE_NOTES 300u
static unsigned g_choiceNotes;
static void choice_note(void *baby, Rec *r, unsigned now, int known, int tries)
{
	char me[40], t[520]; unsigned o = 0, code = 0; const char *vec = (const char *)g_env.fastList; int i, k, cabs = 0;
	if (!g_env.note || g_choiceNotes >= CHOICE_NOTES || (r->choiceAt && now - r->choiceAt < CHOICE_MS)) return;
	r->choiceAt = now ? now : 1u; g_choiceNotes++; t[0] = 0;
	__try {
		void **data = *(void ***)(vec + 0); int n = *(int *)(vec + 4); void *here = *g_env.herePtr;
		for (i = 0; data && i < n && cabs < 6; i++) {
			CabView v; Cand c; int things = 0;
			if (!data[i] || !is_cabinet(data[i]) || ((FnThis)g_env.fnInHostArea)(data[i], 0) != here) continue;
			cabs++;
			if (!cab_view(data[i], &v)) { app(t, sizeof(t), &o, " cab%d[unreadable]", cabs); continue; }
			app(t, sizeof(t), &o, " cab%d[%s", cabs, v.open ? "open" : "shut");
			for (k = 0; k < v.count; k++) if (v.sprites[k]) {
				things++;
				app(t, sizeof(t), &o, " %d%s%s", feed_class(v.sprites[k]), is_food(v.sprites[k]) ? "f" : "-", item_wanted(baby, v.sprites[k], true) ? "+" : "");
			}
			c.c = data[i]; c.kind = FK_CLOSET; c.food = true;
			app(t, sizeof(t), &o, " things=%d food=%d hold=%d]", things, foods_in(baby, &c, false), foods_in(baby, &c, true));
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { code = (unsigned)GetExceptionCode(); }
	guid_hex(baby, me, sizeof(me));
	g_env.note("fetch_choice,%s,known=%d,tries=%d,cabinets=%d,fault=%08X,seen=%s", me, known, tries, cabs, code, t);
}

static bool hungry_cand(void *baby, Rec *r, unsigned now, Cand *out, bool *guess)
{
	Cand cand[MAX_CAND], gs[MAX_CAND]; int n, seen[3], i, known = 0, tries = 0;
	if (r->lastRelease && now - r->lastRelease < g_env.feedGapMs) return false;
	n = treats_out(baby, cand, collect(baby, r, now, cand, MAX_CAND, seen, true));
	for (i = 0; i < n; i++) {
		if (!cand_feed(&cand[i])) continue;
		if (r->ever && r->result == 4 && cand[i].c == r->container && now - r->lastEnd < g_env.hungryFailMs) continue;
		if (closet_is_guess(baby, &cand[i])) gs[tries++] = cand[i]; else cand[known++] = cand[i];
	}
	known = share_out(baby, cand, known, now);
	if (known > 1) {
		for (i = 0, n = 0; i < known; i++) if (cand[i].c != r->lastFoodC) cand[n++] = cand[i];
		known = n;
	}
	choice_note(baby, r, now, known, tries);
	if (known) { *out = cand[rnd() % (unsigned)known]; *guess = false; return true; }
	tries = share_out(baby, gs, tries, now);
	if (!tries) return false;
	*out = gs[rnd() % (unsigned)tries]; *guess = true;
	return true;
}

static bool hungry_look(void *baby, Rec *r, unsigned now)
{
	Cand c; int hg = -1, hp = 0, why = 0, d; bool bottle = g_env.hungryBottle && g_env.onBottle && g_kindOn[FK_BOTTLE], fetched = false, guess = false, spoon = false, fight; void *held;
	if ((!bottle && !g_env.hungryFetch) || !feed_on()) return false;
	if (r->hungryAt && now - r->hungryAt < g_env.hungryMs) return false;
	r->hungryAt = now ? now : 1u;
	if ((r->lastFeedEnd && now - r->lastFeedEnd < g_env.feedGapMs) || (r->ever && now - r->lastEnd < g_env.feedGapMs)) return false;
	d = drive_of(baby);
	head_of(baby, &hg, &hp); fight = in_fight(baby, hg); held = AT(baby, g_env.offShift, void *);
	if (bottle) bottle = !fight && fbottle_ok(baby);
	if (!bottle && (!g_env.hungryFetch || d < 0 || d >= g_env.hungryBelow)) return false;
	if (r->treat || !old_enough_for_food(baby)) return false;
	if (!gate_ok(baby, &hg, &hp, &why, fight && is_real(held) && fkind(held) == 0)) return false;
	if (asleep_of(baby) == 1) return false;
	if (!(bottle && bottle_cand(baby, &c))) {
		Cand s; void *item = NULL;
		if (!g_env.hungryFetch || d < 0 || d >= g_env.hungryBelow) return false;
		spoon = g_env.spoonMeal && pick_feed(baby, r, now, &s, &item, FM_HUNGRY) &&
		        !(r->ever && r->result == 4 && s.c == r->container && now - r->lastEnd < g_env.hungryFailMs);
		fetched = !fight && hungry_cand(baby, r, now, &c, &guess);
		if (!spoon && !fetched) return false;
		if (spoon && fetched && !guess && (rnd() & 1u)) spoon = false;
		if (spoon) { c = s; fetched = guess = false; }
	}
	if (r->testAt && hg == g_env.goalWant && (unsigned)(now - r->testAt) < WANT_TEST_MS) return false;
	g_st.hungryLooks++;
	r->headGoal = hg; r->headPri = hp;
	if (!sure_meal(baby, &c)) {
		if (head_blocks(hg, hp)) { g_st.unsureHeld++; note_head(baby, r, now, hg, hp, true); return false; }
		g_st.unsureTrips++;
	}
	if (hungry_blocks(hg, hp) && !(spoon && fight && hg == g_env.goalFight)) { g_st.hungryBusy++; note_head(baby, r, now, hg, hp, true); return false; }
	if (!add_trip(baby, r, &c, now, false)) return false;
	if (spoon && fight) { end_fight(baby, r, now, "spoon_to_get"); g_st.fightSpoons++; }
	g_st.hungryTrips++; if (spoon) g_st.mealSpoons++;
	if (fetched) { r->lastFoodC = c.c; g_st.hungryFetchTrips++; if (guess) g_st.hungryGuess++; }
	return true;
}

#define OFFER_CHECK_MS 150u
#define OFFER_AGAIN_MS 2000u
static void offer_note(void *baby, void *bottle, const char *what, int hg, int hp, int px)
{
	char me[40], bb[96];
	if (!g_env.note) return;
	guid_hex(baby, me, sizeof(me)); describe(bottle, bb, sizeof(bb));
	g_env.note("fetch_bottle,%s,bottle=[%s],outcome=offer_%s,head_goal=%d,head_priority=%d,priority=%d,mouth_px=%d,drive=%d", me, bb, what, hg, hp, g_env.heldPriority, px, drive_of(baby));
}

static bool offer_blocks(const Rec *r, int hg, int hp)
{
	const char *nm;
	if (hg == -1) return false;
	if (r->open && hp == g_env.hungryPriority && (hg == g_env.goalFood || hg == goal_for(r->kind))) return false;
	if (hp >= (g_env.heldPriority ? g_env.heldPriority : 100)) return true;
	nm = g_env.goalName ? g_env.goalName(hg) : NULL;
	return nm && (!_strnicmp(nm, "aggro", 5) || !_stricmp(nm, "enterPlayscene"));
}

static bool offer_look(void *baby, Rec *r, unsigned now)
{
	__declspec(align(8)) unsigned char buf[0x200];
	void *here, *best = NULL, *gm = NULL, *held, **data; const char *vec; char *q; int i, n, d, px = 0, hg = -1, hp = 0, cap, at; bool linked = false;
	if (!g_env.offerDrink || !g_env.bottleOffered || !g_env.onBottle || !g_kindOn[FK_BOTTLE] || !g_env.herePtr) return false;
	if (r->offerChk && now - r->offerChk < OFFER_CHECK_MS) return false;
	r->offerChk = now ? now : 1u;
	__try {
		if (!fbottle_ok(baby)) { r->offerBottle = NULL; return false; }
		here = *g_env.herePtr;
		if (!here || ((FnThis)g_env.fnInHostArea)(baby, 0) != here || ((FnThis)g_env.fnInHostAlpo)(baby, 0) || AT(baby, g_env.offHeldByHand, unsigned char) || AT(baby, g_env.offState, int) == g_env.stateHeld || asleep_of(baby) == 1) { r->offerBottle = NULL; return false; }
		head_of(baby, &hg, &hp);
		vec = (const char *)g_env.fastList; data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
		for (i = 0; data && i < n; i++) {
			void *s = data[i];
			if (!s || s == baby || fkind(s) != 4) continue;
			d = g_env.bottleOffered(baby, s);
			if (d >= 0 && d <= g_env.offerPx) { best = s; px = d; break; }
		}
		held = AT(baby, g_env.offShift, void *);
		if (hg == g_env.goalSuckle && hp < g_env.heldPriority && (q = queue_of(baby, NULL, &cap)) != NULL) {
			void *about = g_env.offTokSprite1 ? AT(q, g_env.offTokSprite1, void *) : NULL;
			void *hers = best ? best : (is_real(held) && g_env.bottleHanded && g_env.bottleHanded(baby, held)) ? held : NULL;
			if (hers && about == hers) { AT(q, g_env.offTokPriority, int) = g_env.heldPriority; g_st.offerRaised++; offer_note(baby, hers, "raised", hg, hp, px); }
			return false;
		}
		if (!best) { r->offerBottle = NULL; return false; }
		if (r->offerBottle != best) { r->offerBottle = best; r->offerSince = now; return false; }
		if (now - r->offerSince < g_env.offerMs || (r->offerNext && (int)(now - r->offerNext) < 0)) return false;
		if (hg == g_env.goalSuckle) return false;
		r->offerNext = now + OFFER_AGAIN_MS; if (!r->offerNext) r->offerNext = 1u;
		g_st.offers++;
		if (offer_blocks(r, hg, hp)) { g_st.offerBusy++; offer_note(baby, best, "busy", hg, hp, px); return false; }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { kind_off(FK_BOTTLE, "the offered-bottle look", (unsigned)GetExceptionCode()); return false; }
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		AT(buf, g_env.offTokGoal, int) = g_env.goalSuckle;
		AT(buf, g_env.offTokPriority, int) = g_env.heldPriority;
		linked = g_env.linkAssign((char *)buf + g_env.offTokLink1, best);
		if (linked) { q = queue_of(baby, &gm, &cap); if (gm) ((AddFn)g_env.stockAddGoal)(gm, 0, buf); }
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
	q = queue_of(baby, NULL, &cap);
	at = (linked && q) ? find_goal(q, cap, g_env.goalSuckle, false) : -1;
	if (at < 0) { g_st.offerRefused++; offer_note(baby, best, "refused", hg, hp, px); return false; }
	g_st.offerQueued++;
	offer_note(baby, best, "queued", hg, hp, px);
	return true;
}

static bool check_free_goals(void)
{
	char tok[48][32], miss[400], hit[400]; bool seen[48]; unsigned nt = 0, i, found = 0, mo = 0, ho = 0; int g; const char *p = g_env.freeGoals;
	memset(seen, 0, sizeof(seen)); miss[0] = hit[0] = 0;
	while (*p && nt < 48) {
		const char *e = p; unsigned len;
		while (*e && *e != ',') e++;
		len = (unsigned)(e - p);
		while (len && (*p == ' ' || *p == '\t')) { p++; len--; }
		while (len && (p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
		if (len && len < sizeof(tok[0])) { memcpy(tok[nt], p, len); tok[nt][len] = 0; nt++; }
		p = *e ? e + 1 : e;
	}
	for (g = 0; g < 128; g++) {
		const char *nm = g_env.goalName(g);
		if (!nm) continue;
		for (i = 0; i < nt; i++) if (!seen[i] && _stricmp(tok[i], nm) == 0) { seen[i] = true; found++; if (ho + 40 < sizeof(hit)) ho += _snprintf(hit + ho, sizeof(hit) - ho, "%s%s=%d", ho ? ", " : "", tok[i], g); }
	}
	for (i = 0; i < nt; i++) if (!seen[i] && mo + 40 < sizeof(miss)) mo += _snprintf(miss + mo, sizeof(miss) - mo, "%s%s", mo ? ", " : "", tok[i]);
	if (found == 0) {
		g_on = false; g_st.faults++;
		if (g_env.log) g_env.log("fetch: none of the %u names in fetch_free_goals is a goal in the game's registry; toy and treat fetch is OFF for this session (the two classes' Execute slots end any goal of ours at once). Say which goals may be interrupted, by the names the mood lines print (idle, playWithSprite, ...)", nt);
		if (g_env.note) g_env.note("fetch,,event=off,note=no name in fetch_free_goals is in the goal registry");
		return false;
	}
	if (g_env.log) g_env.log("fetch: free goals -- a head goal named there never blocks a trip (below priority %d), and a trip goes in one above it: %u of %u names are in the registry (%s)%s%s",
	                         g_env.busyPriority, found, nt, hit, miss[0] ? "; NOT in the registry: " : "", miss);
	return true;
}

static void tick_fault(void *baby, unsigned code)
{
	char fi[480], me[40]; Rec *r = NULL; const char *dropped = "no trip was open for her"; unsigned t;
	fault_text(fi, sizeof(fi));
	me[0] = 0;
	__try { guid_hex(baby, me, sizeof(me)); r = rec_of(baby, false); } __except (EXCEPTION_EXECUTE_HANDLER) { r = NULL; _snprintf(me, sizeof(me), "unreadable"); }
	me[sizeof(me) - 1] = 0;
	t = g_env.now ? g_env.now() : 1u; if (!t) t = 1u;
	g_st.faults++; g_tickFaults++;
	if (r) {
		if (r->open) dropped = "her trip was dropped";
		else if (r->suckleState || r->treat) dropped = "her bottle or treat follow-up was dropped";
		if (r->suckleState) { __try { if (g_env.bottleClear) g_env.bottleClear(baby); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
		r->open = false; r->craving = false; r->ever = true; r->lastEnd = t; r->lastFeedEnd = t; r->treat = NULL; r->bottle = NULL; r->suckleState = 0; r->suckleHeld = false; r->pickup = false; r->letGo = false; r->grabTries = 0;
	}
	if (g_tickFaults >= TICK_FAULTS_MAX) {
		g_on = false;
		if (g_env.log) g_env.log("fetch: exception 0x%08X in the tick (a look, the monitor, the treat) for baby %s (%s); %s; that was fault %u of %u: toy and treat fetch is OFF for the rest of this session (the two classes' Execute slots end any goal of ours at once)", code, me, fi, dropped, g_tickFaults, TICK_FAULTS_MAX);
		if (g_env.note) g_env.note("fault,%s,piece=fetch,code=%08X,note=off for this session (tick fault %u of %u; %s; %s)", me, code, g_tickFaults, TICK_FAULTS_MAX, dropped, fi);
	} else {
		if (g_env.log) g_env.log("fetch: exception 0x%08X in the tick (a look, the monitor, the treat) for baby %s (%s); %s; fetch GOES ON (fault %u of %u: the third switches it off)", code, me, fi, dropped, g_tickFaults, TICK_FAULTS_MAX);
		if (g_env.note) g_env.note("fault,%s,piece=fetch,code=%08X,note=tick fault %u of %u: %s; fetch goes on; %s", me, code, g_tickFaults, TICK_FAULTS_MAX, dropped, fi);
	}
}

static int search_offer(void *self, void *baby, int *out38, void *linkA, int *o2c)
{
	int id = AT(self, g_env.offGoalIndex, int), f, pri; Rec *r; unsigned now; Cand c; void *item = NULL; bool picked; char me[40], cc[96];
	if (id == g_env.goalFood) f = 1; else if (id == g_env.goalToy) f = 0; else return 0;
	if (f == 0 && g_env.wantHandoff) return 0;
	r = rec_of(baby, true); now = g_env.now(); if (!now) now = 1u;
	g_st.searchCalls++;
	if (r->open || r->suckleState >= 2) return 0;
	if (r->lastSearch[f] && (unsigned)(now - r->lastSearch[f]) < g_env.lookMs) return 0;
	r->lastSearch[f] = now;
	r->pend[f].on = false;
	if (f) picked = pick_feed(baby, r, now, &c, &item, FM_SEARCH) || pick_look(baby, r, now, WANT_FOOD, &c);
	else   picked = pick_look(baby, r, now, WANT_TOY, &c);
	if (!picked) return 0;
	pri = trip_priority(baby, &c, false, r->headGoal, r->headPri);
	if (!g_env.linkAssign(linkA, c.c)) return 0;
	r->pend[f].on = true; r->pend[f].c = c.c; r->pend[f].kind = c.kind; r->pend[f].food = c.food; r->pend[f].item = item; r->pend[f].at = now;
	*out38 = pri; *o2c = g_env.mark;
	g_st.searchOffered[f]++;
	if (g_env.note && g_searchNotes < SEARCH_NOTES) {
		g_searchNotes++; guid_hex(baby, me, sizeof(me)); describe(c.c, cc, sizeof(cc));
		g_env.note("fetch_offer,%s,goal=%s,kind=%s,container=[%s],priority=%d,weight=%d,head_goal=%d,head_priority=%d,food=%d", me, f ? "food" : "toy", KIND[c.kind], cc, pri, f ? g_env.searchFoodWeight : g_env.searchToyWeight, r->headGoal, r->headPri, c.food ? 1 : 0);
	}
	return f ? g_env.searchFoodWeight : g_env.searchToyWeight;
}

static int __fastcall goal_filter(void *self, void *edx, void *owner, int ctx, int event, int *out38, void *linkA, void *linkB, int *o10, int *o14, int *o2c)
{
	unsigned code = 0; int ret = 0;
	if (!g_on || !g_env.goalSearch || !owner || !self || !out38 || !linkA || !o2c) return 0;
	if (ctx < 0 || ctx > 31 || !((g_env.searchCtxMask >> (unsigned)ctx) & 1u)) return 0;
	__try { ret = search_offer(self, owner, out38, linkA, o2c); }
	__except (FAULT_FILTER(code)) { tick_fault(owner, code); ret = 0; }
	return ret;
}

void *fetch_goal_filter(void) { return (void *)goal_filter; }

#define GONE_LOG_CAP 10u
static unsigned g_goneLines;
static void gone_say(void *baby, const Rec *r, const char *what, const void *s)
{
	char me[40];
	g_st.gone++;
	guid_hex(baby, me, sizeof(me));
	if (g_env.note) g_env.note("fetch_gone,%s,what=%s,at=%08X,trip_open=%d,kind=%s", me, what, (unsigned)(size_t)s, r->open ? 1 : 0, KIND[r->kind]);
	if (g_env.log && g_goneLines < GONE_LOG_CAP) {
		g_goneLines++;
		g_env.log("fetch: baby %s: the %s her record named (%08X) is no longer one of the game's sprites (the game deleted it: a room change, most likely): forgotten, and nothing is asked of it", me, what, (unsigned)(size_t)s);
	}
}
static bool is_gone(const void *s) { return is_real(s) && !listed(s); }
static void gone_check(void *baby, Rec *r, unsigned now)
{
	int f; const char *out = NULL;
	if (!g_env.fastList) return;
	if (is_gone(r->treat)) { gone_say(baby, r, "treat", r->treat); r->treat = NULL; }
	if (is_gone(r->watchItem)) { gone_say(baby, r, "bottle she put down", r->watchItem); r->watchItem = NULL; }
	if (is_gone(r->spoonSeen)) { gone_say(baby, r, "spoon held out to her", r->spoonSeen); r->spoonSeen = NULL; }
	if (is_gone(r->offerBottle)) { gone_say(baby, r, "bottle held out to her", r->offerBottle); r->offerBottle = NULL; }
	if (is_gone(r->dockBowl)) { gone_say(baby, r, "bowl she sat at", r->dockBowl); r->dockBowl = NULL; }
	if (is_gone(r->lastFoodC)) r->lastFoodC = NULL;
	for (f = 0; f < 2; f++) if (r->pend[f].on && (is_gone(r->pend[f].c) || is_gone(r->pend[f].item))) r->pend[f].on = false;
	if (r->open) {
		if (is_gone(r->container)) out = "container_gone";
		else if (is_gone(r->item)) out = "item_gone";
	}
	if (out) {
		void *gm = NULL; char *q; int cap, at, kind = r->kind; bool food = r->food;
		gone_say(baby, r, out[0] == 'c' ? "container" : "item", out[0] == 'c' ? r->container : r->item);
		if (kind == FK_SPOON || kind == FK_BOWL || kind == FK_BOTTLE) r->lastFeedEnd = now ? now : 1u;
		end_trip(baby, r, out, now, true);
		if (is_gone(r->bottle)) { r->suckleState = 0; r->bottle = NULL; r->suckleHeld = false; if (g_env.bottleClear) g_env.bottleClear(baby); }
		r->container = NULL; r->item = NULL; r->pickup = false; r->letGo = false; r->grabTries = 0; r->result = 0; r->why = NULL;
		q = queue_of(baby, &gm, &cap);
		at = q ? find_goal(q, cap, food ? g_env.goalFood : goal_for(kind), true) : -1;
		if (at >= 0) {
			void *active = ((FnThis)(*(void ***)gm)[g_env.vslotGoalMgrActive])(gm, 0);
			if (active == (void *)place(q, at)) plan_fail(baby);
			else AT(place(q, at), g_env.offTokStatus, int) = g_env.statusDelete;
		}
	}
	if (r->suckleState && is_gone(r->bottle)) { gone_say(baby, r, "bottle", r->bottle); bottle_drop(baby, r, "the game deleted the bottle: given up"); }
}

void fetch_tick(void *baby)
{
	unsigned code = 0, now; Rec *r; bool forced, test;
	if (!g_on || !baby) return;
	__try {
		if (!g_goalsChecked) {
			g_goalsChecked = true;
			if (g_env.resolveGoals) {
				FetchIds ids; ids.goalToy = g_env.goalToy; ids.goalFood = g_env.goalFood; ids.planToy = g_env.planToy; ids.planFood = g_env.planFood; ids.goalEat = g_env.goalEat; ids.goalSuckle = g_env.goalSuckle; ids.goalWant = g_env.goalWant; ids.goalThrow = g_env.goalThrow; ids.goalDrop = g_env.goalDrop; ids.goalFight = -1;
				if (!g_env.resolveGoals(&ids) || ids.goalToy < 0 || ids.goalFood < 0 || ids.planToy < 0 || ids.planFood < 0 || ids.goalEat < 0 ||
				    ids.goalToy == ids.goalFood || ids.planToy == ids.planFood || ids.goalToy == ids.goalEat || ids.goalFood == ids.goalEat) {
					g_on = false; g_st.faults++;
					if (g_env.log) g_env.log("fetch: the game's goal registry would not take fetch's two goals and two plans, or has no BabyGoalEat of its own; toy and treat fetch is OFF for this session (the two classes' Execute slots end any goal of ours at once)");
					if (g_env.note) g_env.note("fetch,,event=off,note=the goal registry did not take fetch's goals and plans, or does not hold the Eat goal");
					return;
				}
				g_env.goalToy = ids.goalToy; g_env.goalFood = ids.goalFood; g_env.planToy = ids.planToy; g_env.planFood = ids.planFood; g_env.goalEat = ids.goalEat; g_env.goalWant = ids.goalWant;
				if (g_env.fightYield) {
					g_env.goalFight = ids.goalFight;
					if (ids.goalFight < 0) g_env.fightYield = 0;
					if (g_env.log) g_env.log(g_env.fightYield ? "fetch: ...and BabyGoalFoodFight is goal %d (a hungry baby old enough leaves the food fight for a spoon)" : "fetch: the game's goal registry has no BabyGoalFoodFight of its own (%d): the food fight is left as it is", ids.goalFight);
				}
				if (g_env.retireRelease || g_env.bottlePutDown) {
					if (ids.goalThrow < 0 || ids.goalDrop < 0 || ids.goalThrow == ids.goalDrop || ids.goalThrow == ids.goalEat || ids.goalDrop == ids.goalEat || ids.goalThrow == ids.goalSuckle || ids.goalDrop == ids.goalSuckle) {
						g_env.retireRelease = 0; g_env.bottlePutDown = 0;
						if (g_env.log) g_env.log("fetch: the game's goal registry has no BabyGoalThrowSpriteAtSprite or BabyGoalDropSprite of its own: retiring the game's throw and drop goals behind a held item is OFF for this session, and so is putting the bottle down with the game's own drop goal (the rest goes on)");
					} else {
						g_env.goalThrow = ids.goalThrow; g_env.goalDrop = ids.goalDrop;
						if (g_env.log) g_env.log("fetch: ...BabyGoalThrowSpriteAtSprite is goal %d and BabyGoalDropSprite goal %d (the game's own goals to get rid of a held sprite, retired when ours goes in for it)", ids.goalThrow, ids.goalDrop);
					}
				}
				if (g_env.wantHandoff && (ids.goalWant < 0 || ids.goalWant == ids.goalToy || ids.goalWant == ids.goalFood || ids.goalWant == ids.goalEat)) {
					g_env.wantHandoff = 0;
					if (g_env.log) g_env.log("fetch: the game's goal registry has no BabyGoalWantAndSeekSprite of its own: the want-and-seek handoff is OFF for this session, and the toy look goes back to the tick's (the rest goes on)");
				}
				if (g_env.log) g_env.log("fetch: the game's goal registry holds fetch's own goals %d (toy) and %d (food) with plans %d and %d, and BabyGoalEat is goal %d", ids.goalToy, ids.goalFood, ids.planToy, ids.planFood, ids.goalEat);
				if (g_env.onBottle) {
					if (ids.goalSuckle < 0 || ids.goalSuckle == ids.goalToy || ids.goalSuckle == ids.goalFood || ids.goalSuckle == ids.goalEat) {
						g_kindOn[FK_BOTTLE] = false;
						if (g_env.log) g_env.log("fetch: the game's goal registry has no BabyGoalSuckleSprite of its own: the bottle trip is OFF for this session (the rest goes on)");
					} else {
						g_env.goalSuckle = ids.goalSuckle;
						if (g_env.log) g_env.log("fetch: ...and BabyGoalSuckleSprite is goal %d (the bottle trip queues it for a bottle she is marked for)", ids.goalSuckle);
					}
				}
			}
			if (names_mode() && !check_free_goals()) return;
		}
		r = rec_of(baby, true);
		now = g_env.now();
		r->seenAt = now ? now : 1u;
		forced = r->forceSeq != g_forceSeq && (unsigned)(now - g_forceAt) < FETCH_FORCE_WINDOW_MS;
		r->forceSeq = g_forceSeq;
		test = r->testSeq != g_testSeq && (unsigned)(now - g_testAt) < FETCH_FORCE_WINDOW_MS;
		r->testSeq = g_testSeq;
		gone_check(baby, r, now);
		if (r->treat) follow_up(baby, r, now);
		if (r->watchItem) put_watch(baby, r, now);
		if (r->suckleState) {
			bottle_follow(baby, r, now);
			if (r->suckleState >= 2) { if (forced) force_say(baby, "left alone: she is drinking from a bottle"); if (test) test_say(baby, "left alone: she is drinking from a bottle"); return; }
		}
		if (offer_look(baby, r, now)) return;
		if (spoon_here(baby, r, now)) return;
		if (r->open) {
			if (forced) force_say(baby, "left alone: she is already on a trip to a %s", KIND[r->kind]);
			if (test) test_say(baby, "left alone: she is already on a trip to a %s", KIND[r->kind]);
			monitor(baby, r, now);
			if (!r->open && r->kind == FK_SPOON && !r->treat) spoon_leg(baby, r, now);
			return;
		}
		if (test && g_env.wantTest && g_env.wantHandoff) { want_test(baby, r, now); return; }
		if (forced) { if ((g_forceMask & FETCH_KIND_BIT(FK_BOTTLE)) && held_look(baby, r, now, true)) return; force_look(baby, r, now); return; }
		if (g_env.fightYield && AT(baby, g_env.offState, int) == g_env.stateDock) return;
		if (spoon_leg(baby, r, now)) return;
		if (hungry_look(baby, r, now)) return;
		if (g_env.wantHandoff && r->wantAt) {
			unsigned at = r->wantAt; r->wantAt = 0;
			if ((unsigned)(now - at) > WANT_PEND_MS) g_st.wantStale++;
			else if (want_look(baby, r, now)) return;
		}
		if (g_env.goalSearch) {
			if (r->lastLook && now - r->lastLook < g_env.lookMs) return;
			r->lastLook = now ? now : 1u;
			if (held_look(baby, r, now, false)) return;
			feed_leg(baby, r, now);
			return;
		}
		if (r->lastLook && now - r->lastLook < g_env.lookMs) return;
		r->lastLook = now ? now : 1u;
		if (held_look(baby, r, now, false)) return;
			if (feed_look(baby, r, now)) return;
		look(baby, r, now);
	}
	__except (FAULT_FILTER(code)) { tick_fault(baby, code); }
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

bool fetch_install(const FetchEnv &env, char *why, unsigned cap)
{
	int k;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.stockAddGoal || !env.fnTokenCtor || !env.fnTokenDtor || !env.linkAssign || !env.emptyCell || !env.fnInHostAlpo || !env.fnInHostArea || !env.oberon)
		return refuse(why, cap, "incomplete environment: AddGoal, GoalToken's constructor or destructor, the link assignment, g_EmptySprite, GetInHostAlpo/GetInHostArea or g_Oberon is missing");
	if (!env.fnMoveToHere || !env.fnMoveToHost || !env.fnDllNew || !env.fnRtCast || !env.rtSrcType || !env.rtDstType || !env.fnToyCanBeInst || !env.toyNameBuf || !env.caseCell || !env.fastList || !env.herePtr || !env.pickUpExecute)
		return refuse(why, cap, "incomplete environment: a move, DLLNew, the cast, its type descriptors, toy_can_be_instantiated, g_Case, the fast list, the viewed area or the pick-up plan is missing");
	if (!env.offTokPlanId || env.offTokPlanId + 4 > env.goalStride || env.offTokPlanId < env.offTokPlan)
		return refuse(why, cap, "incomplete environment: the token's plan id offset is missing or lies outside the token");
	if (!env.stockClosetClick || !env.stockGetNewTrea || !env.now)
		return refuse(why, cap, "incomplete environment: the closet or treat-box identity or the clock is missing");
	if (!env.offGoalManager || !env.offGoals || !env.offGoalCount || !env.goalStride || !env.offGuid || !env.offTokGoal || !env.offTokStatus || !env.offTokPriority ||
	    !env.offTokMark || !env.offTokLink1 || !env.offTokPlan || !env.offPlanState || !env.offPlanStep || !env.offShift || !env.offHeldByHand || !env.offHostSub || !env.offState ||
	    !env.offClPage || !env.offClPerPage || !env.offClList || !env.offClCount || !env.clRecSize || !env.offRecName || !env.offRecDll || !env.offClCells ||
	    !env.offClPlace || !env.offClCountdown || !env.offClFlags || !env.offToyData || !env.toyDataDwords)
		return refuse(why, cap, "an engine offset is missing");
	if (env.offTokPlan + env.offPlanStep + 4 > env.goalStride || env.goalStride > 0x200 || env.clRecSize > 0x4000 || env.toyDataDwords > 0x400)
		return refuse(why, cap, "an offset or size lies outside what it is read from (stride 0x%X, record 0x%X, copy %u dwords)", env.goalStride, env.clRecSize, env.toyDataDwords);
	if (env.onFeed && (!env.feedKind || !env.feedUnheld || !env.feedTierOk || !env.feedDip || !env.vslotPlanSuccess || env.feedGapMs > 600000u))
		return refuse(why, cap, "incomplete environment: the self-feeding trip needs selffeed's four questions, the PlanSuccess slot and a gap of at most ten minutes");
	if (env.spoonHere != 0 && (env.spoonHere != 1 || !env.spoonMeal || !env.spoonOk || !env.spoonTake || !env.chairBowl || env.sitNeed < 0 || env.sitNeed > 100 || env.offerPx < 1 || env.offerPx > 400 || env.offerMs > 10000u))
		return refuse(why, cap, "eating at the bowl needs the spoon meal, selffeed's four questions and the offer's reach and time");
	if (env.fightYield != 0 && (env.fightYield != 1 || !env.spoonHere || !env.letGo || env.stateDock <= 0 || env.stateFight <= 0 || env.stateDock == env.stateFight || env.stateDock == env.stateHeld || env.stateFight == env.stateHeld || (!env.resolveGoals && env.goalFight < 0)))
		return refuse(why, cap, "leaving the food fight for a spoon needs eating at the bowl, the fight's goal and the two states");
	if (env.onBottle && (!env.feedKind || !env.feedUnheld || !env.bottleOk || !env.bottleMark || !env.bottleClear || !env.bottleRelease || !env.vslotPlanSuccess || !env.suckleWindowMs ||
	                     env.suckleWindowMs > 3600000u || env.feedGapMs > 600000u || (!env.resolveGoals && (env.goalSuckle < 0 || env.goalSuckle == env.goalToy || env.goalSuckle == env.goalFood || env.goalSuckle == env.goalEat))))
		return refuse(why, cap, "incomplete environment: the bottle trip needs selffeed's kind and unheld questions, its four bottle functions, the PlanSuccess slot, a mark window of at most an hour, and a suckle goal id of its own");
	if (env.wantHandoff != 0 && (env.wantHandoff != 1 || !env.stockFind || env.wantFrom == 0 || env.wantTo <= env.wantFrom || env.wantTo - env.wantFrom > 0x10000u || env.wantFoodLo < 0 || env.wantFoodHi <= env.wantFoodLo ||
	                        (!env.resolveGoals && (env.goalWant < 0 || env.goalWant == env.goalToy || env.goalWant == env.goalFood || env.goalWant == env.goalEat))))
		return refuse(why, cap, "the want-and-seek handoff needs the stock find function, the want-and-seek plan's code range, the food range of the stock miss branch (%d..%d) and a goal id of its own", env.wantFoodLo, env.wantFoodHi);
	if (env.wantTest != 0 && (env.wantTest != 1 || !env.wantHandoff || !env.fnSetWant || !env.stockFind || env.wantStrength < 1 || env.wantStrength > 100 || env.toyFirst < 0 || env.toyLast <= env.toyFirst || env.toyLast - env.toyFirst > 63 || env.toyLast != env.wantFoodLo))
		return refuse(why, cap, "the want test needs the handoff, the engine's want setter, a strength of 1 to 100 and a toy range (%d..%d) that ends where the food range begins (%d)", env.toyFirst, env.toyLast, env.wantFoodLo);
	if (env.wantHandoff != 0 && !concept_class_ready())
		return refuse(why, cap, "the want-and-seek handoff needs the concept classifier (it says which wants are toys, foods or neither) and it is not installed");
	if (env.cravingFood != 0 && (env.cravingFood != 1 || !env.wantHandoff || !env.cravingMatch))
		return refuse(why, cap, "cravings for food need the want-and-seek handoff and the question whether a sprite is the food she craves");
	if (env.wantTest != 0 && !concept_class_ready())
		return refuse(why, cap, "the want test needs the concept classifier (it says which toy concepts are live) and it is not installed");
	if (env.mark == 0 || env.mark == -1 || env.statusDelete == 0 ||
	    (!env.resolveGoals && (env.goalToy < 0 || env.goalFood < 0 || env.planToy < 0 || env.planFood < 0 || env.goalToy == env.goalFood || env.planToy == env.planFood || env.goalToy == env.goalEat || env.goalFood == env.goalEat)))
		return refuse(why, cap, "the mark, the goal ids or the delete status do not make sense");
	if (env.reachPx < 0 || env.reachPx > 400 || env.priority < 1 || env.priority >= 98 || env.eatPriority < 1 || env.eatPriority >= 98 || env.chancePct < 0 || env.chancePct > 100 ||
	    env.busyPriority < 1 || env.busyPriority >= 98)
		return refuse(why, cap, "a number is out of range: reach %d px, priority %d, eat priority %d, busy priority %d, chance %d%% (priorities must stay below 98, where AddGoal changes its rule)", env.reachPx, env.priority, env.eatPriority, env.busyPriority, env.chancePct);
	if (env.feedPriority != 0 && (env.feedPriority < env.busyPriority || env.feedPriority > 99))
		return refuse(why, cap, "feed priority %d is out of range: 0 (off) or from the busy priority (%d) to 99 (Eat's own; AddGoal puts a goal of 98 or more in front of its equals)", env.feedPriority, env.busyPriority);
	if (env.heldPriority != 0 && (env.heldPriority < 98 || env.heldPriority > 100))
		return refuse(why, cap, "held-bottle priority %d is out of range: 0 (off) or 98 to 100 (AddGoal adds a throw or drop goal for a held sprite unless the head goal is at 100)", env.heldPriority);
	if (env.drinkGrasp < 0 || env.drinkGrasp > 9 || env.eatGrasp < 0 || env.eatGrasp > 9 || env.fumbleRestMs > 3600000u)
		return refuse(why, cap, "the grasp stage that holds a bottle (%d) or a treat (%d) is not one the game has, or the rest after a drop (%u ms) is over an hour", env.drinkGrasp, env.eatGrasp, env.fumbleRestMs);
	if (env.hungryPriority != 0 && (env.feedPriority == 0 || env.hungryPriority < env.feedPriority || env.hungryPriority > 100))
		return refuse(why, cap, "a hungry baby's trip priority %d is out of range: 0 (off) or from the feeding priority (%d, which must be on) to 100", env.hungryPriority, env.feedPriority);
	if ((env.hungrySure != 0 && env.hungrySure != 1) || (env.shareFood != 0 && env.shareFood != 1))
		return refuse(why, cap, "the sure-meal (%d) and friend's-food (%d) switches are 0 or 1", env.hungrySure, env.shareFood);
	if (env.spoonMeal != 0 && (env.spoonMeal != 1 || !env.onFeed || !env.feedPriority || env.hungryPriority < 100)) return refuse(why, cap, "the spoon meal (%d) needs the spoon trip, feeding trips and the hungry priority of 100 (%d)", env.spoonMeal, env.hungryPriority);
	if (env.closetClosePx < 0 || env.closetClosePx > 200) return refuse(why, cap, "the sideways distance to a closet's cell is out of range: %d px (0 = off, to 200)", env.closetClosePx);
	if (env.grabHelp != 0 && (env.grabHelp != 1 || !env.stockAttachSim || env.grabHandPx < 1 || env.grabHandPx > 200))
		return refuse(why, cap, "the helped reach needs the engine's hand distance function and a hand distance of 1 to 200 px (%d)", env.grabHandPx);
	if (env.eatWalk < 0 || env.eatWalk > 9)
		return refuse(why, cap, "the walking stage for food out of a box (%d) is not one the game has", env.eatWalk);
	if (env.foodMinWalk < 0 || env.foodMinWalk > 9 || env.foodMinGrasp < 0 || env.foodMinGrasp > 9 || env.skillGrasp < 0 || env.skillGrasp > 3)
		return refuse(why, cap, "the stages for a food trip of her own are not ones the game has: walking %d, grasp %d (skill %d)", env.foodMinWalk, env.foodMinGrasp, env.skillGrasp);
	if (env.hungryFetch && (env.feedPriority == 0 || env.hungryMs < 250 || env.hungryMs > 600000u || env.hungryFailMs > 600000u || !env.vslotBio))
		return refuse(why, cap, "a hungry baby's own trip to a container needs a feeding priority, her food drive, a look every 250 ms to 10 minutes (%u) and at most 10 minutes kept from a container she failed at (%u)", env.hungryMs, env.hungryFailMs);
	if (env.hungryBottle && (!env.onBottle || env.feedPriority == 0 || env.hungryMs < 250 || env.hungryMs > 600000u))
		return refuse(why, cap, "a hungry baby's own bottle trip needs the bottle trip, a feeding priority and a look every 250 ms to 10 minutes (%u)", env.hungryMs);
	if (env.offerDrink && (!env.onBottle || !env.bottleOffered || env.heldPriority == 0 || !env.offTokSprite1 || env.offerPx < 1 || env.offerPx > 400 || env.offerMs > 10000u))
		return refuse(why, cap, "the offered bottle's drink needs the bottle trip, selffeed's question, a held-bottle priority, 1 to 400 px (%d) and at most 10 s (%u ms)", env.offerPx, env.offerMs);
	if (env.treatHeldPriority != 0 && (env.treatHeldPriority < 98 || env.treatHeldPriority > 100))
		return refuse(why, cap, "held-treat priority %d is out of range: 0 (off) or 98 to 100", env.treatHeldPriority);
	if (env.retireRelease && !env.resolveGoals && (env.goalThrow < 0 || env.goalDrop < 0 || env.goalThrow == env.goalDrop))
		return refuse(why, cap, "retiring the game's throw and drop goals needs both goal ids (throw %d, drop %d)", env.goalThrow, env.goalDrop);
	if (env.bottlePutDown && !env.resolveGoals && env.goalDrop < 0)
		return refuse(why, cap, "putting the bottle down with the game's drop goal needs its goal id (%d)", env.goalDrop);
	if (env.bottleLand != 0 && env.bottleLand != 1)
		return refuse(why, cap, "the bottle's landing is %d: it is 0 or 1", env.bottleLand);
	if ((env.bottlePutDown != 0 && env.bottlePutDown != 1) || (env.bottlePutDown && (env.putDownPriority < 50 || env.putDownPriority > 100)))
		return refuse(why, cap, "the put-down is %d at priority %d: it is 0 or 1, and the priority is from 50 to 100", env.bottlePutDown, env.putDownPriority);
	if (env.forcePriority != 0 && (env.forcePriority < env.busyPriority || env.forcePriority > 99))
		return refuse(why, cap, "force priority %d is out of range: 0 (off: the force keys stop at the busy line) or from the busy priority (%d) to 99 (AddGoal puts a goal of 98 or more in front of its equals)", env.forcePriority, env.busyPriority);
	if (env.widenR != 0 && (env.widenR < 101 || env.widenR > 400 || !env.offLocoReach))
		return refuse(why, cap, "the arrival widening's R %d (offset %u) is out of range: 0 (off) or 101 to 400 (up to 100 the game shrinks R by her heading)", env.widenR, env.offLocoReach);
	if (env.horizonFlag != 0 && (env.horizonFlag != 1 || !env.offHorizon))
		return refuse(why, cap, "the no-horizon flag %d (offset %u) is out of range: 0 (off) or 1, with an offset to write", env.horizonFlag, env.offHorizon);
	if ((env.toySkipsFood != 0 && env.toySkipsFood != 1) || (env.foodFromChest != 0 && env.foodFromChest != 1))
		return refuse(why, cap, "toy skips food %d and food from the chest %d must each be 0 or 1", env.toySkipsFood, env.foodFromChest);
	if (env.foodFromChest && (!env.feedKind || !env.feedUnheld || !env.vslotPlanSuccess))
		return refuse(why, cap, "food from the chest needs selffeed's kind and unheld questions and the PlanSuccess slot");
	if ((env.baskets != 0 && env.baskets != 1) || (env.closetFood != 0 && env.closetFood != 1))
		return refuse(why, cap, "baskets %d and the food closet %d must each be 0 or 1", env.baskets, env.closetFood);
	if (env.baskets && (!env.vslotIsBasket || env.vslotIsBasket > 600u || !env.stockBasketTrue))
		return refuse(why, cap, "baskets need the IsBasketLike slot (%u) and the plain \"true\" body Sprite_Case and Sprite_Bask keep there", env.vslotIsBasket);
	if (env.closetFood && (!env.vtKitchenCloset || !env.feedKind || !env.feedUnheld || !env.vslotPlanSuccess))
		return refuse(why, cap, "the food closet needs the kitchen cupboard's table, selffeed's kind and unheld questions and the PlanSuccess slot");
	if (env.cabinets != 0 && env.cabinets != 1)
		return refuse(why, cap, "cabinets %d must be 0 or 1", env.cabinets);
	if (env.cabinets && (!env.stockCabinetClick || env.stockCabinetClick == env.stockClosetClick || !env.stockDoorState || !env.vslotDoorState || env.vslotDoorState > 600u || !env.offCabCount ||
	                     !env.offCabSprites || !env.offCabCells || !env.offCabPlace || !env.offCabFilm || !env.offCabDoor || env.offCabCount > 0x10000u || env.offCabSprites > 0x10000u ||
	                     env.offCabCells > 0x10000u || env.offCabPlace > 0x10000u || env.offCabFilm > 0x10000u || env.offCabDoor > 0x10000u || env.doorOpenState < 0 || env.doorOpenState > 16 ||
	                     !env.feedKind || !env.feedUnheld || !env.vslotPlanSuccess))
		return refuse(why, cap, "cabinets need the cabinet's own click handler (not the closet's), the door's GetState slot and body, the object's six offsets, the open state, selffeed's kind and unheld questions and the PlanSuccess slot");
	if (env.chestLand != 0 && env.chestLand != 1)
		return refuse(why, cap, "the chest landing %d is out of range (0 or 1)", env.chestLand);
	if ((env.closetNearPx != 0 && (env.closetNearPx < 60 || env.closetNearPx > 400)) || (env.closetLand != 0 && env.closetLand != 1))
		return refuse(why, cap, "the closet radii are out of range: near %d px (0 = off, else 60 to 400), land %d (0 or 1)", env.closetNearPx, env.closetLand);
	if ((env.widenR != 0 || env.nArrFields != 0) && (env.widenMs < 50 || env.widenMs > 5000 || env.nArrFields > FETCH_ARR_FIELDS))
		return refuse(why, cap, "the arrival widening's check interval (%u ms; 50 to 5000) or its field count (%u; at most %u) is out of range", env.widenMs, env.nArrFields, FETCH_ARR_FIELDS);
	{
		unsigned fi;
		for (fi = 0; fi < env.nArrFields; fi++)
			if (!env.arrFields[fi].name || (env.arrFields[fi].size != 1 && env.arrFields[fi].size != 4) || env.arrFields[fi].off > 0xFFFFu)
				return refuse(why, cap, "arrival field %u is not a name with an offset below 0x10000 and a size of 1 or 4", fi);
	}
	if ((env.goalSearch != 0 && env.goalSearch != 1) || (env.closetFoodAny != 0 && env.closetFoodAny != 1))
		return refuse(why, cap, "the goal search %d and food from any closet %d must each be 0 or 1", env.goalSearch, env.closetFoodAny);
	if (env.goalSearch && (!env.offGoalIndex || env.offGoalIndex > 0x100u || !env.offTokSprite1 || !env.searchCtxMask || env.searchToyWeight < 1 || env.searchToyWeight > 1000 || env.searchFoodWeight < 1 || env.searchFoodWeight > 1000))
		return refuse(why, cap, "the goal search needs the goal object's index offset (%u), the token's first sprite (%u), a context mask (%X) and weights from 1 to 1000 (toy %d, food %d)", env.offGoalIndex, env.offTokSprite1, env.searchCtxMask, env.searchToyWeight, env.searchFoodWeight);
	if (env.closetFoodAny && (!env.feedKind || !env.feedUnheld || !env.vslotPlanSuccess || env.closetProbeTries < 1 || env.closetProbeTries > 20))
		return refuse(why, cap, "food from any closet needs selffeed's kind and unheld questions, the PlanSuccess slot and a probe count from 1 to 20 (%d)", env.closetProbeTries);
	if ((env.goalName != NULL) != (env.freeGoals != NULL) || (env.freeGoals && !env.freeGoals[0]))
		return refuse(why, cap, "the head goal rule needs both goalName and a non-empty freeGoals list, or neither");
	g_env = env;
	g_forceSeq = g_forceAt = g_censusSeq = 0; g_forceMask = FETCH_ALL_KINDS; g_refuseDumps = 0; g_testSeq = g_testAt = 0;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0; g_seed = 0; g_scanLines = 0; g_goalsChecked = false; g_tickFaults = 0; g_headNotes = 0; g_probeRows = 0; memset(g_freeCache, 0, sizeof(g_freeCache));
	memset(g_memo, 0, sizeof(g_memo)); g_memoNext = 0; g_foodFaultSaid = false; g_noMarkSaid = false; g_searchNotes = 0;
	for (k = 0; k < FK_COUNT; k++) g_kindOn[k] = true;
	g_kindOn[FK_BOTTLE] = env.onBottle; g_bottleLines = 0; g_heldNotes = g_heldLogLines = 0;
	g_widenRows = 0; g_widenLive = env.widenR != 0 || env.nArrFields != 0;
	g_horizonLive = env.horizonFlag != 0;
	g_installed = g_on = true;
	if (g_env.note) g_env.note("fetch,,event=installed,note=the two fetch goals and plans are registered on the first tick");
	return true;
}

bool fetch_live(void) { return g_installed && g_on; }

void fetch_containers_off(FetchEnv &env) { env.onChest = false; env.onClosets = false; env.baskets = 0; }

void fetch_force_kinds(unsigned kindMask)
{
	char kinds[40];
	if (!g_installed || !g_on) return;
	g_forceMask = kindMask ? kindMask : FETCH_ALL_KINDS;
	g_forceSeq++; g_forceAt = g_env.now ? g_env.now() : 0; g_st.forceKeys++;
	if (g_forceMask == FETCH_ALL_KINDS) {
		if (g_env.log) g_env.log("fetch force: key press %u: every baby gets one forced look at her next tick (no look timer, gap or roll; a head goal up to priority %d no longer keeps her; a food box needs no hunger; her own gates still apply)",
								 g_forceSeq, force_reach());
		return;
	}
	mask_names(kinds, sizeof(kinds));
	if (g_env.log) g_env.log("fetch force: key press %u: every baby gets one forced look at her next tick, for the kinds [%s] ONLY (no look timer, gap or roll; a head goal up to priority %d no longer keeps her; her own gates still apply)",
							 g_forceSeq, kinds, force_reach());
}

void fetch_force(void) { fetch_force_kinds(FETCH_ALL_KINDS); }

void fetch_want_test(int what)
{
	if (!g_installed || !g_on) return;
	g_testSeq++; g_testAt = g_env.now ? g_env.now() : 0; g_st.testKeys++;
	g_testWhat = (what == FETCH_WANT_FLAVOR || what == FETCH_WANT_FOOD) ? what : FETCH_WANT_TOY;
	if (!g_env.wantTest || !g_env.wantHandoff) {
		if (g_env.log) g_env.log("fetch want test: key press %u: not available (%s)", g_testSeq, g_env.wantHandoff ? "the engine's want setter was not found" : "the want-and-seek handoff is off");
		return;
	}
	if (g_testWhat == FETCH_WANT_TOY) {
		if (g_env.log) g_env.log("fetch want test: key press %u: every baby gets one toy want her room cannot satisfy (a toy concept %d..%d the game's own search finds nothing for) and the game's own want-and-seek goal at her next tick; her own gates apply (stage %d or more, the viewed room, free, hands empty); a head goal up to priority %d is gone in front of; the handoff's resting gap is waived for her miss",
								 g_testSeq, g_env.toyFirst, g_env.toyLast, g_env.minStage, force_reach());
	} else if (g_env.log) {
		g_env.log("fetch want test: key press %u: every baby gets one %s want her room cannot satisfy AND that a container in her room holds a food for (%s) and the game's own want-and-seek goal at her next tick; her own gates apply (stage %d or more, the viewed room, free, hands empty); a head goal up to priority %d is gone in front of; the handoff's resting gap is waived for her miss%s",
								 g_testSeq, g_testWhat == FETCH_WANT_FLAVOR ? "flavor" : "food-kind", g_testWhat == FETCH_WANT_FLAVOR ? "a food of that flavor" : "a food of that kind", g_env.minStage, force_reach(), g_env.cravingFood ? "" : " (NOT AVAILABLE: cravings for food are off)");
	}
}

bool fetch_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "not installed");
	return g_env.registryHolds ? g_env.registryHolds(why, cap) : true;
}

void fetch_stats(FetchStats *s) { *s = g_st; }

void fetch_remove(void)
{
	if (!g_installed) return;
	g_installed = g_on = false; g_widenLive = false; g_widenRows = 0; g_horizonLive = false;
	g_forceSeq = g_forceAt = g_censusSeq = 0; g_forceMask = FETCH_ALL_KINDS; g_refuseDumps = 0; g_testSeq = g_testAt = 0;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0; g_seed = 0; g_scanLines = 0; g_goalsChecked = false; g_tickFaults = 0; g_headNotes = 0; g_probeRows = 0; memset(g_freeCache, 0, sizeof(g_freeCache));
	memset(g_memo, 0, sizeof(g_memo)); g_memoNext = 0; g_noMarkSaid = false; g_searchNotes = 0; g_craveNext = -1; g_cryOff = false; g_testWhat = FETCH_WANT_TOY;
}

static void put(char *out, unsigned cap, unsigned *o, const char *fmt, ...)
{
	char one[96]; va_list ap; int n;
	va_start(ap, fmt); n = _vsnprintf(one, sizeof(one) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = (int)sizeof(one) - 1;
	one[n] = 0;
	if (*o + (unsigned)n + 3 >= cap) return;
	memcpy(out + *o, one, (unsigned)n + 1); *o += (unsigned)n;
}

void fetch_gates_text(char *out, unsigned cap)
{
	unsigned o = 0, i; bool any = false;
	if (!cap) return;
	out[0] = 0;
	for (i = 0; i < FG_COUNT; i++) {
		if (!g_st.gateWhy[i]) continue;
		put(out, cap, &o, "%s%s %u", any ? ", " : "", GATE_TEXT[i], g_st.gateWhy[i]); any = true;
	}
	if (!any) put(out, cap, &o, "none");
}

void fetch_heads_text(char *out, unsigned cap)
{
	unsigned o = 0, i, j, order[FETCH_HEADS], n = g_st.nheads; bool any = false;
	if (!cap) return;
	out[0] = 0;
	for (i = 0; i < n; i++) order[i] = i;
	for (i = 1; i < n; i++) { unsigned k = order[i]; for (j = i; j > 0 && g_st.heads[order[j - 1]].looks < g_st.heads[k].looks; j--) order[j] = order[j - 1]; order[j] = k; }
	for (i = 0; i < n; i++) {
		unsigned k = order[i];
		put(out, cap, &o, "%s%s@%d x%u (%u blocked)", any ? ", " : "", g_st.heads[k].name, g_st.heads[k].pri, g_st.heads[k].looks, g_st.heads[k].blocked); any = true;
	}
	if (!any) put(out, cap, &o, "no look has got past her own gates yet");
	if (g_st.headsLost) put(out, cap, &o, "; %u looks not counted (histogram full)", g_st.headsLost);
}
