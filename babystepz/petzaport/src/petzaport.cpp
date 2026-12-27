#include "petzaport.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>

static const char *const CLOSET_KEY[3] = { "normal", "faster", "fastest" };
static const int CLOSET_NEXT[3] = { 8, 4, 0 }, CLOSET_FIRST[3] = { 8, 4, 4 };

struct Site { PpSiteDef d; unsigned char ours[PP_WINDOW_MAX], petza[PP_WINDOW_MAX]; bool hasPetza; };

static PpEnv    g_e;
static Site     g_s[PPS_COUNT];
static bool     g_ready = false;
static UINT_PTR g_timer = 0;
static DWORD    g_sceneSeen = 0;
static bool     g_seen = false, g_lateDone = false, g_loadDone = false;
static unsigned g_speedSet = 0;
typedef UINT_PTR (WINAPI *FnSetTimer)(HWND, UINT_PTR, UINT, TIMERPROC);
static FnSetTimer    g_realSetTimer = NULL;
static unsigned      g_startMs = 0;
static volatile LONG g_started = 0;
static bool          g_startOk = false;
static HMENU    g_pop = NULL, g_mScenes = NULL, g_mBabies = NULL;
static char     g_sceneNames[PP_SCENES_MAX][PP_SCENE_NAME];
static int      g_nScenes = 0;
static PpBaby   g_babies[PP_BABIES_MAX];
static int      g_nBabies = 0;
static volatile LONG g_left = 0, g_notOwner = 0;
typedef BOOL (WINAPI *FnClose)(HANDLE);
static FnClose  g_close = NULL;
static CRITICAL_SECTION *g_cs = NULL;

static void lg(const char *fmt, ...)
{
	char buf[900]; va_list ap; int n;
	if (!g_e.log) return;
	va_start(ap, fmt); n = _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(buf) - 1;
	buf[n] = 0;
	g_e.log("%s", buf);
}
static bool no(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

extern "C" BOOL __stdcall pp_sound_close(HANDLE h)
{
	BOOL r = g_close(h); DWORD e = GetLastError();
	if (g_cs && g_cs->OwningThread == (HANDLE)(ULONG_PTR)GetCurrentThreadId()) { LeaveCriticalSection(g_cs); InterlockedIncrement(&g_left); }
	else InterlockedIncrement(&g_notOwner);
	SetLastError(e);
	return r;
}
void pp_sound_counts(long *left, long *notOwner) { if (left) *left = g_left; if (notOwner) *notOwner = g_notOwner; }

const char *pp_state_name(PpState s)
{
	switch (s) { case PP_STOCK: return "stock"; case PP_OURS: return "Babystepz's"; case PP_PETZAS: return "PetzA's"; case PP_OTHER: return "something else's"; default: return "unreadable"; }
}

static const char *whose(PpSiteId id, PpState s)
{
	return s == PP_OURS && !g_s[id].hasPetza && id != PPS_SOUND && id != PPS_CD ? "changed (Babystepz's bytes, which are PetzA's too)" : pp_state_name(s);
}

static bool same(const unsigned char *a, const unsigned char *b, unsigned n) { return memcmp(a, b, n) == 0; }

#define PETZA_HOOK 18u
static bool petzas_hook(const unsigned char *p, unsigned va)
{
	static const unsigned char head[7] = { 0x8B, 0x04, 0x24, 0x89, 0x0C, 0x24, 0x68 };
	return same(p, head, 7) && same(p + 7, (const unsigned char *)&va, 4) && p[11] == 0x50 && p[12] == 0x68 && p[17] == 0xC3;
}

static PpState state_raw(PpSiteId id)
{
	const Site &s = g_s[id]; const unsigned char *p = s.d.at;
	__try {
		if (same(p, s.d.stock, s.d.len)) return PP_STOCK;
		if (same(p, s.ours, s.d.len)) return PP_OURS;
		if (s.hasPetza && same(p, s.petza, s.d.len)) return PP_PETZAS;
		if (id == PPS_SOUND) {
			unsigned o = g_e.soundCallOff;
			if (p[o] == 0xE8 && same(p, s.d.stock, o) && same(p + o + 6, s.d.stock + o + 6, s.d.len - o - 6)) return PP_PETZAS;
		}
		if (id == PPS_CD && petzas_hook(p, s.d.va) && same(p + PETZA_HOOK, s.d.stock + PETZA_HOOK, s.d.len - PETZA_HOOK)) return PP_PETZAS;
		return PP_OTHER;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return PP_UNREADABLE; }
}
PpState pp_state(PpSiteId s) { return g_ready && (unsigned)s < PPS_COUNT ? state_raw(s) : PP_UNREADABLE; }

static bool put(unsigned char *at, const unsigned char *want, unsigned len)
{
	unsigned a = 0, b = len; DWORD old, tmp;
	while (a < len && at[a] == want[a]) a++;
	if (a == len) return true;
	while (b > a && at[b - 1] == want[b - 1]) b--;
	if (!VirtualProtect(at + a, b - a < 8 ? 8 : b - a, PAGE_EXECUTE_READWRITE, &old)) return false;
	if (b - a <= 8) {
		LONG64 now, nxt;
		do { memcpy(&now, at + a, 8); nxt = now; memcpy(&nxt, want + a, b - a); }
		while (InterlockedCompareExchange64((volatile LONG64 *)(at + a), nxt, now) != now);
	} else memcpy(at + a, want + a, b - a);
	VirtualProtect(at + a, b - a < 8 ? 8 : b - a, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at + a, b - a);
	return true;
}

bool pp_set(PpSiteId id, bool on, char *why, unsigned cap)
{
	PpState now = pp_state(id), want = on ? PP_OURS : PP_STOCK; unsigned char before[PP_WINDOW_MAX]; Site &s = g_s[id];
	if (!g_ready) return no(why, cap, "the PetzA port is not set up");
	if (now == want) return true;
	if (now == PP_UNREADABLE) return no(why, cap, "%s (%08X) cannot be read", s.d.name, s.d.va);
	if (now == PP_OTHER) return no(why, cap, "%s (%08X) holds neither the game's bytes, Babystepz's nor PetzA's: something else changed it, so it is left alone", s.d.name, s.d.va);
	__try {
		memcpy(before, s.d.at, s.d.len);
		if (!put(s.d.at, on ? s.ours : s.d.stock, s.d.len)) return no(why, cap, "%s (%08X) could not be written (%lu)", s.d.name, s.d.va, GetLastError());
		if (state_raw(id) != want) { put(s.d.at, before, s.d.len); return no(why, cap, "%s (%08X) does not read back as written; it was put back", s.d.name, s.d.va); }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return no(why, cap, "%s (%08X): exception 0x%08X", s.d.name, s.d.va, GetExceptionCode()); }
	return true;
}

static void fill_wanted(void)
{
	unsigned i; Site *s;
	for (i = 0; i < PPS_COUNT; i++) {
		s = &g_s[i]; s->d = g_e.site[i]; s->hasPetza = true;
		memcpy(s->ours, s->d.stock, s->d.len); memcpy(s->petza, s->d.stock, s->d.len);
	}
	s = &g_s[PPS_SOUND]; s->hasPetza = false;
	{
		unsigned char *c = s->ours + g_e.soundCallOff; int rel = (int)((char *)&pp_sound_close - (char *)(s->d.at + g_e.soundCallOff + 5));
		c[0] = 0xE8; memcpy(c + 1, &rel, 4); c[5] = 0x90;
	}
	g_s[PPS_CAP_DIALOG].ours[6] = PP_CAP_BABIES; g_s[PPS_CAP_DIALOG].hasPetza = false;
	g_s[PPS_CAP_TRIM].ours[6] = PP_CAP_BABIES;   g_s[PPS_CAP_TRIM].hasPetza = false;
	s = &g_s[PPS_SCENES];
	{ int rel = (int)s->d.len - 5; s->ours[0] = 0xE9; memcpy(s->ours + 1, &rel, 4); }
	memset(s->petza, 0x90, s->d.len);
	g_s[PPS_NAV_DRAW].ours[0] = 0xC2; g_s[PPS_NAV_DRAW].ours[1] = 0x10; g_s[PPS_NAV_DRAW].ours[2] = 0x00;
	g_s[PPS_NAV_DRAW].petza[0] = 0xC3;
	g_s[PPS_NAV_UPDATE].ours[0] = 0xC3; g_s[PPS_NAV_UPDATE].hasPetza = false;
	g_s[PPS_NAV_CLICKS].ours[0] = 0xC3; g_s[PPS_NAV_CLICKS].hasPetza = false;
	g_s[PPS_WALK].ours[0] = g_s[PPS_WALK].ours[1] = 0x90; g_s[PPS_WALK].hasPetza = false;
	g_s[PPS_CD].ours[0] = 0xB0; g_s[PPS_CD].ours[1] = 0x01; g_s[PPS_CD].ours[2] = 0xC3; g_s[PPS_CD].hasPetza = false;
}

bool petzaport_init(const PpEnv &env, char *why, unsigned cap)
{
	static const unsigned minLen[PPS_COUNT] = { 10, 7, 7, 8, 3, 3, 3, 2, PETZA_HOOK };
	unsigned i;
	if (g_ready) return no(why, cap, "already set up");
	for (i = 0; i < PPS_COUNT; i++)
		if (!env.site[i].at || !env.site[i].stock || !env.site[i].name || env.site[i].len < minLen[i] || env.site[i].len > PP_WINDOW_MAX)
			return no(why, cap, "place %u is missing or has a length out of range (%u)", i, env.site[i].len);
	if (env.soundCallOff + 6 > env.site[PPS_SOUND].len) return no(why, cap, "the sound call lies outside its window");
	if (!env.soundCs || !env.closeHandleCell || !*env.closeHandleCell) return no(why, cap, "the sound critical section or CloseHandle is missing");
	if (!env.closetNext || !env.closetFirst || !env.closetStock || env.closetOff + 4 != env.closetLen) return no(why, cap, "the closet's two counters are missing");
	if (!env.findMain || !env.sceneNow || !env.sceneGo || !env.setSpeed || !env.redraw || !env.petzaHere || !env.save || !env.warn) return no(why, cap, "a callback is missing");
	g_e = env; if (!g_e.lateMs) g_e.lateMs = 2000;
	g_cs = env.soundCs; g_close = (FnClose)*env.closeHandleCell;
	fill_wanted();
	g_ready = true; g_seen = false; g_lateDone = false; g_loadDone = false; g_speedSet = 0; g_pop = g_mScenes = g_mBabies = NULL; g_nScenes = g_nBabies = 0;
	g_realSetTimer = NULL; g_startMs = 0; g_started = 0; g_startOk = false;
	return true;
}

struct Fix { PpSiteId id; bool PpEnv::*on; const char *key, *what; };
static const Fix FIXES[] = {
	{ PPS_SOUND,      &PpEnv::sound,  "sound_lockup_fix",     "a streamed sound that ends lets go of the sound lock, so the next sounds do not wait for ever" },
	{ PPS_CAP_DIALOG, &PpEnv::caps,   "unlimited_babies",     "the Get Babyz from Grandma's House dialog opens with 3 or more babies out (up to 32)" },
	{ PPS_CAP_TRIM,   &PpEnv::caps,   "unlimited_babies",     "more than 3 adopted babies stay out when the game starts (up to 32)" },
	{ PPS_SCENES,     &PpEnv::scenes, "extra_playscenes_fix", "the navigation bar no longer builds its list of playscenes it does not know" },
	{ PPS_CD,         &PpEnv::cd,     "start_without_cd",     "the game no longer asks for the Babyz CD, which it did at every 20th start" },
};
#define NFIX (sizeof(FIXES) / sizeof(FIXES[0]))

int petzaport_fixes(void)
{
	unsigned i; int live = 0; char why[400];
	if (!g_ready) return 0;
	for (i = 0; i < NFIX; i++) {
		const Fix &f = FIXES[i]; const Site &s = g_s[f.id]; PpState st = pp_state(f.id);
		if (!(g_e.*f.on)) { lg("petza port: %s: switched off (%s=0); %08X is %s", f.what, f.key, s.d.va, whose(f.id, st)); continue; }
		if (st == PP_PETZAS) { lg("petza port: %s: already in place at %08X (PetzA's); nothing is written", f.what, s.d.va); live++; continue; }
		if (st == PP_OURS)   { lg("petza port: %s: %08X is already %s; nothing is written", f.what, s.d.va, whose(f.id, st)); live++; continue; }
		if (!pp_set(f.id, true, why, sizeof(why))) { lg("petza port: %s: REFUSED, nothing is written: %s", f.what, why); continue; }
		lg("petza port: ON -- %s (%08X; %s=0 leaves it as it was)", f.what, s.d.va, f.key);
		live++;
	}
	return live;
}

static bool closet_read(const unsigned char *at, int *v)
{
	__try {
		if (memcmp(at, g_e.closetStock, g_e.closetOff) != 0) return false;
		memcpy(v, at + g_e.closetOff, 4);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

PpCloset pp_closet(int *next, int *first)
{
	int n = -1, f = -1, i;
	if (next) *next = -1;
	if (first) *first = -1;
	if (!g_ready || !closet_read(g_e.closetNext, &n) || !closet_read(g_e.closetFirst, &f)) return PP_CLOSET_ODD;
	if (next) *next = n;
	if (first) *first = f;
	for (i = 0; i < 3; i++) if (n == CLOSET_NEXT[i] && f == CLOSET_FIRST[i]) return (PpCloset)i;
	if (n == 0 && f == 0) return PP_CLOSET_FASTEST;
	return PP_CLOSET_ODD;
}

bool pp_closet_set(PpCloset c, char *why, unsigned cap)
{
	unsigned char w[16]; int n, f, v;
	if (!g_ready) return no(why, cap, "the PetzA port is not set up");
	if ((unsigned)c > PP_CLOSET_FASTEST) return no(why, cap, "not a closet speed (%d)", (int)c);
	if (g_e.closetLen > sizeof(w)) return no(why, cap, "the closet's window is too long");
	if (!closet_read(g_e.closetNext, &n) || !closet_read(g_e.closetFirst, &f)) return no(why, cap, "the closet arrows' code is not the game's: something else changed it, so it is left alone");
	if (n < 0 || n > 1000 || f < 0 || f > 1000) return no(why, cap, "the closet arrows wait %d and %d frames now, which is nobody's number known here; left alone", n, f);
	memcpy(w, g_e.closetStock, g_e.closetLen);
	v = CLOSET_NEXT[c];  memcpy(w + g_e.closetOff, &v, 4); if (!put(g_e.closetNext, w, g_e.closetLen)) return no(why, cap, "the write failed (%lu)", GetLastError());
	v = CLOSET_FIRST[c]; memcpy(w + g_e.closetOff, &v, 4); if (!put(g_e.closetFirst, w, g_e.closetLen)) return no(why, cap, "the write failed (%lu)", GetLastError());
	if (pp_closet(NULL, NULL) != c) return no(why, cap, "the closet's speed does not read back as written");
	return true;
}

static const PpSiteId NAV[3] = { PPS_NAV_DRAW, PPS_NAV_UPDATE, PPS_NAV_CLICKS };
static bool nav_hidden(void) { PpState s = pp_state(PPS_NAV_DRAW); return s == PP_OURS || s == PP_PETZAS; }
static bool nav_set(bool hide, char *why, unsigned cap, bool redraw)
{
	int i, k; PpState was[3];
	for (i = 0; i < 3; i++) was[i] = pp_state(NAV[i]);
	for (i = 0; i < 3; i++) if (!pp_set(NAV[i], hide, why, cap)) {
		for (k = 0; k < i; k++) pp_set(NAV[k], was[k] != PP_STOCK, NULL, 0);
		return false;
	}
	if (!redraw) return true;
	__try { g_e.redraw(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("petza port: exception 0x%08X redrawing the room after the navigation bar was %s", GetExceptionCode(), hide ? "hidden" : "shown"); }
	return true;
}

static bool speed_set(unsigned ms, char *why, unsigned cap)
{
	bool ok = false;
	__try { ok = g_e.setSpeed(ms, why, cap); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return no(why, cap, "exception 0x%08X", GetExceptionCode()); }
	if (ok) g_speedSet = ms;
	return ok;
}

static bool scene_now(char *name, unsigned cap)
{
	name[0] = 0;
	__try { return g_e.sceneNow(name, cap) && name[0]; }
	__except (EXCEPTION_EXECUTE_HANDLER) { name[0] = 0; return false; }
}

static bool cell_ours(void)
{
	__try { return g_e.setTimerCell && *g_e.setTimerCell == (void *)&pp_frame_timer; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool cell_put(void *v)
{
	DWORD old, tmp; void **c = g_e.setTimerCell;
	if (!VirtualProtect(c, sizeof(*c), PAGE_EXECUTE_READWRITE, &old)) return false;
	InterlockedExchangePointer(c, v);
	VirtualProtect(c, sizeof(*c), old, &tmp);
	return true;
}
static void cell_back(void) { if (cell_ours()) cell_put((void *)g_realSetTimer); }

static bool frame_take(unsigned ms, char *why, unsigned cap)
{
	void *now = NULL;
	if (!g_e.setTimerCell || !g_e.frameTimerId) return no(why, cap, "SetTimer's import cell is not known here");
	__try { now = *g_e.setTimerCell; } __except (EXCEPTION_EXECUTE_HANDLER) { return no(why, cap, "SetTimer's import cell cannot be read"); }
	if (!now) return no(why, cap, "SetTimer's import cell is empty");
	if (now != (void *)&pp_frame_timer) g_realSetTimer = (FnSetTimer)now;
	g_startMs = ms;
	if (!cell_put((void *)&pp_frame_timer) || !cell_ours()) { g_startMs = 0; return no(why, cap, "SetTimer's import cell could not be written (%lu)", GetLastError()); }
	return true;
}

extern "C" UINT_PTR __stdcall pp_frame_timer(HWND w, UINT_PTR id, UINT ms, TIMERPROC fn)
{
	FnSetTimer real = g_realSetTimer; UINT_PTR r; UINT asked = ms;
	if (id != g_e.frameTimerId || InterlockedExchange(&g_started, 1) != 0) return real(w, id, ms, fn);
	cell_back();
	if (g_startMs) ms = g_startMs;
	r = real(w, id, ms, fn);
	if (r && ms == g_startMs) { g_startOk = true; g_speedSet = ms; lg("petza port: game speed: the game's frame timer starts at %u ms, the saved choice (the game asked for %u); SetTimer's import cell is SetTimer's again", ms, asked); }
	else if (!r && ms != asked) { r = real(w, id, asked, fn); lg("petza port: game speed: the game's frame timer could not start at %u ms, so it starts at %u as the game asked (%s); the speed is set a little after the first playscene shows", ms, asked, r ? "it did" : "and that failed too"); }
	return r;
}

static void apply_choices(bool atLoad)
{
	char why[400]; int n = -1, f = -1; PpCloset c = pp_closet(&n, &f);
	if (g_e.closet >= 0) {
		if (c == (PpCloset)g_e.closet) lg("petza port: closet arrows: %s already (a step every %d frames, %d after the click)", CLOSET_KEY[c], n, f);
		else if (pp_closet_set((PpCloset)g_e.closet, why, sizeof(why))) lg("petza port: closet arrows: %s (a step every %d frames, %d after the click; it was %d and %d)", CLOSET_KEY[g_e.closet], CLOSET_NEXT[g_e.closet], CLOSET_FIRST[g_e.closet], n, f);
		else lg("petza port: closet arrows: REFUSED, left as they are: %s", why);
	} else if (c == PP_CLOSET_NORMAL) {
		if (pp_closet_set(PP_CLOSET_FASTER, why, sizeof(why))) lg("petza port: closet arrows: faster, the default (a step every %d frames, stock 8; closet_speed=normal puts it back)", CLOSET_NEXT[PP_CLOSET_FASTER]);
		else lg("petza port: closet arrows: REFUSED, left as they are: %s", why);
	} else lg("petza port: closet arrows: PetzA's own speed is set (%d and %d frames) and closet_speed=default, so it stays", n, f);

	if (g_e.speedMs) {
		if (atLoad) {
			if (frame_take(g_e.speedMs, why, sizeof(why))) lg("petza port: game speed: the game's frame timer is to start at %u ms (stock %d): SetTimer's import cell goes to Babystepz until PetzApp::Run starts that timer", g_e.speedMs, PP_SPEED_STOCK);
			else lg("petza port: game speed: REFUSED at load, so it is set a little after the first playscene shows: %s", why);
		}
		else if (speed_set(g_e.speedMs, why, sizeof(why))) lg("petza port: game speed: the frame timer runs every %u ms (stock %d)", g_e.speedMs, PP_SPEED_STOCK);
		else lg("petza port: game speed: REFUSED: %s", why);
	}
	if (g_e.hideNav) {
		if (nav_set(true, why, sizeof(why), !atLoad)) lg("petza port: the navigation bar is hidden (hide_nav_bar=1)");
		else lg("petza port: the navigation bar: REFUSED, it stays: %s", why);
	}
	if (g_e.stopWalk) {
		if (pp_set(PPS_WALK, true, why, sizeof(why))) lg("petza port: no baby stands up to walk (stop_walking=1)");
		else lg("petza port: stop walking: REFUSED: %s", why);
	}
}

void petzaport_choices_at_load(void)
{
	if (!g_ready || g_loadDone) return;
	g_loadDone = true;
	apply_choices(true);
}

static void late_pass(void)
{
	char why[400];
	if (g_e.petzaHere()) { lg("petza port: PetzA runs and has applied its own saved choices on the game's first frame: the ones kept here are applied again, so they stand"); apply_choices(false); return; }
	if (!g_e.speedMs || g_startOk) return;
	if (speed_set(g_e.speedMs, why, sizeof(why))) lg("petza port: game speed: the frame timer runs every %u ms (stock %d), set only now: the game started it %s", g_e.speedMs, PP_SPEED_STOCK, g_started ? "at another speed" : "without Babystepz");
	else lg("petza port: game speed: REFUSED: %s", why);
}

int petzaport_late_try(DWORD now)
{
	char name[PP_SCENE_NAME]; HWND w;
	if (!g_ready) return 0;
	if (g_lateDone) return 1;
	w = g_e.findMain();
	if (!w || !IsWindow(w)) return 0;
	if (!g_seen) { if (scene_now(name, sizeof(name))) { g_seen = true; g_sceneSeen = now; } return 0; }
	if (now - g_sceneSeen < g_e.lateMs) return 0;
	g_lateDone = true;
	if (g_timer) { KillTimer(NULL, g_timer); g_timer = 0; }
	late_pass();
	return 1;
}
static void CALLBACK late_tick(HWND, UINT, UINT_PTR, DWORD)
{
	__try { petzaport_late_try(GetTickCount()); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_lateDone = true; if (g_timer) { KillTimer(NULL, g_timer); g_timer = 0; } lg("petza port: exception 0x%08X in the late pass of the saved choices; the rest of it is not done", GetExceptionCode()); }
}
void petzaport_arm(void) { if (g_ready && !g_lateDone && !g_timer) g_timer = SetTimer(NULL, 0, 250, late_tick); }

static void item(HMENU m, UINT id, const char *text)
{
	char t[2 * PP_SCENE_NAME]; int a, b = 0;
	for (a = 0; text[a] && b < (int)sizeof(t) - 2; a++) { if (text[a] == '&') t[b++] = '&'; t[b++] = text[a]; }
	t[b] = 0;
	AppendMenuA(m, MF_STRING, id, t);
}
static void empty(HMENU m) { while (GetMenuItemCount(m) > 0) if (!DeleteMenu(m, 0, MF_BYPOSITION)) break; }

static void fill_scenes(void)
{
	char pat[MAX_PATH + 16]; WIN32_FIND_DATAA fd; HANDLE h; int n = 0;
	empty(g_mScenes); g_nScenes = 0;
	_snprintf(pat, sizeof(pat) - 1, "%s\\*.env", g_e.areaDir); pat[sizeof(pat) - 1] = 0;
	h = FindFirstFileA(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		size_t k = strlen(fd.cFileName);
		if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || k < 5 || k - 4 >= PP_SCENE_NAME || _stricmp(fd.cFileName + k - 4, ".env") != 0) continue;
		fd.cFileName[k - 4] = 0;
		strcpy_s(g_sceneNames[n], fd.cFileName); item(g_mScenes, PP_ID_SCENE + n, g_sceneNames[n]); n++;
	} while (n < (int)PP_SCENES_MAX && FindNextFileA(h, &fd));
	FindClose(h);
	g_nScenes = n;
}

static void fill_babies(void)
{
	int i, n = 0;
	empty(g_mBabies); g_nBabies = 0;
	__try { n = g_e.babies(g_babies, PP_BABIES_MAX); } __except (EXCEPTION_EXECUTE_HANDLER) { n = 0; }
	for (i = 0; i < n; i++) {
		HMENU one = CreatePopupMenu(); char t[2 * sizeof(g_babies[0].name)]; int a, b = 0;
		if (!one) break;
		AppendMenuA(one, MF_STRING, PP_ID_BABY + i, "Brain sliders...");
		g_babies[i].name[sizeof(g_babies[i].name) - 1] = 0;
		for (a = 0; g_babies[i].name[a]; a++) { if (g_babies[i].name[a] == '&') t[b++] = '&'; t[b++] = g_babies[i].name[a]; }
		t[b] = 0;
		AppendMenuA(g_mBabies, MF_POPUP | MF_STRING, (UINT_PTR)one, t);
	}
	g_nBabies = i;
}

static int pos_of(HMENU m, HMENU sub) { int i, n = GetMenuItemCount(m); for (i = 0; i < n; i++) if (sub && GetSubMenu(m, i) == sub) return i; return -1; }
static bool ends_in_line(HMENU m)
{
	MENUITEMINFOA mi; int n = GetMenuItemCount(m);
	memset(&mi, 0, sizeof(mi)); mi.cbSize = sizeof(mi); mi.fMask = MIIM_FTYPE;
	return n > 0 && GetMenuItemInfoA(m, (UINT)(n - 1), TRUE, &mi) && (mi.fType & MFT_SEPARATOR);
}
static void line(HMENU m) { if (GetMenuItemCount(m) > 0 && !ends_in_line(m)) AppendMenuA(m, MF_SEPARATOR, 0, NULL); }

void petzaport_menu_join(HMENU popup)
{
	if (!g_ready || !popup || !IsMenu(popup)) return;
	if (popup == g_pop && GetMenuState(popup, PP_ID_ABOUT, MF_BYCOMMAND) != (UINT)-1) return;
	g_pop = popup; g_mScenes = g_mBabies = NULL;
	if (g_e.menuSliders && g_e.babies && g_e.babySliders && (g_mBabies = CreatePopupMenu()) != NULL) { fill_babies(); AppendMenuA(popup, MF_POPUP | MF_STRING, (UINT_PTR)g_mBabies, "Babies"); }
	line(popup);
	if (g_e.menuScenes && (g_mScenes = CreatePopupMenu()) != NULL) { fill_scenes(); AppendMenuA(popup, MF_POPUP | MF_STRING, (UINT_PTR)g_mScenes, "Playscenes"); }
	if (g_e.menuSliders && g_e.sliders) AppendMenuA(popup, MF_STRING, PP_ID_SLIDERS, "Global brain sliders...");
	if (g_e.menuSpeed && g_e.window) AppendMenuA(popup, MF_STRING, PP_ID_SPEED, "Set game speed...");
	line(popup);
	if (g_e.menuSettings && g_e.window) AppendMenuA(popup, MF_STRING, PP_ID_SETTINGS, "Settings...");
	if (g_e.menuProfiles && g_e.window) AppendMenuA(popup, MF_STRING, PP_ID_PROFILES, "Manage profiles...");
	line(popup);
	if (g_e.window) { AppendMenuA(popup, MF_STRING, PP_ID_HELP, "Help"); AppendMenuA(popup, MF_STRING, PP_ID_ABOUT, "About PetzA..."); }
	if (ends_in_line(popup)) DeleteMenu(popup, (UINT)(GetMenuItemCount(popup) - 1), MF_BYPOSITION);
	lg("petza port: the PetzA menu is made (%d playscenes, %d babies now)", g_nScenes, g_nBabies);
}

void petzaport_menu_popup(HMENU opening)
{
	if (!g_ready || !opening || !g_pop || pos_of(g_pop, opening) < 0) return;
	if (opening == g_mScenes) fill_scenes();
	else if (opening == g_mBabies) fill_babies();
}

static void failed(const char *what, const char *why)
{
	char t[700];
	lg("petza port: %s: REFUSED: %s", what, why);
	_snprintf(t, sizeof(t) - 1, "%s did not work:\n\n%s", what, why); t[sizeof(t) - 1] = 0;
	g_e.warn(t);
}

static int speed_now(void) { return g_speedSet ? (int)g_speedSet : g_e.petzaHere() ? -1 : PP_SPEED_STOCK; }

static int diapers_now(void)
{
	if (!g_e.diapers) return -1;
	__try { return g_e.diapers(-1); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

int petzaport_get(PpChoice c)
{
	if (!g_ready) return -1;
	switch (c) {
	case PPC_NAVBAR:  return g_e.setNav ? (nav_hidden() ? 1 : 0) : -1;
	case PPC_WALK:    return g_e.setWalk ? (pp_state(PPS_WALK) == PP_OURS ? 1 : 0) : -1;
	case PPC_CLOSET:  return g_e.setCloset ? (int)pp_closet(NULL, NULL) : -1;
	case PPC_SPEED:   return g_e.menuSpeed ? speed_now() : -1;
	case PPC_DIAPERS: return diapers_now();
	default:          return -1;
	}
}

bool petzaport_choose(PpChoice c, int value, char *why, unsigned cap)
{
	char v[16];
	if (!g_ready) return no(why, cap, "the PetzA port is not set up");
	if (c == PPC_NAVBAR && g_e.setNav) {
		if (!nav_set(value != 0, why, cap, true)) return false;
		g_e.save("hide_nav_bar", value ? "1" : "0");
		lg("petza port: the navigation bar is %s now", value ? "hidden" : "shown");
	} else if (c == PPC_WALK && g_e.setWalk) {
		if (!pp_set(PPS_WALK, value != 0, why, cap)) return false;
		g_e.save("stop_walking", value ? "1" : "0");
		lg("petza port: babies %s", value ? "no longer stand up to walk" : "may stand up and walk again");
	} else if (c == PPC_CLOSET && g_e.setCloset) {
		if (!pp_closet_set((PpCloset)value, why, cap)) return false;
		g_e.save("closet_speed", CLOSET_KEY[value]);
		lg("petza port: closet arrows: %s (a step every %d frames, %d after the click)", CLOSET_KEY[value], CLOSET_NEXT[value], CLOSET_FIRST[value]);
	} else if (c == PPC_SPEED && g_e.menuSpeed) {
		if (value < PP_SPEED_MIN || value > PP_SPEED_MAX) return no(why, cap, "%d is not between %d and %d", value, PP_SPEED_MIN, PP_SPEED_MAX);
		if (!speed_set((unsigned)value, why, cap)) return false;
		_snprintf(v, sizeof(v) - 1, "%d", value); v[sizeof(v) - 1] = 0;
		g_e.save("game_speed_ms", v);
		lg("petza port: game speed: the frame timer runs every %d ms (stock %d)", value, PP_SPEED_STOCK);
	} else if (c == PPC_DIAPERS && g_e.diapers) {
		int r = -1;
		__try { r = g_e.diapers(value ? 1 : 0); } __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
		if (r != (value ? 1 : 0)) return no(why, cap, "the choice could not be saved");
		lg("petza port: diapers %s", value ? "can't be soiled now" : "get dirty again");
	} else return no(why, cap, "that is switched off in petzaport.ini, or this Babyz.exe is not the one it was made for");
	return true;
}

bool petzaport_command(UINT id)
{
	char why[400]; why[0] = 0;
	if (!g_ready) return false;
	if (id == PP_ID_SLIDERS && g_e.menuSliders && g_e.sliders) { if (!g_e.sliders(why, sizeof(why))) failed("Opening the brain sliders", why); }
	else if (id >= PP_ID_BABY && id <= PP_ID_BABY_LAST && g_e.menuSliders && g_e.babySliders) {
		int k = (int)(id - PP_ID_BABY);
		if (k < g_nBabies && !g_e.babySliders(g_babies[k].id, why, sizeof(why))) failed("Opening the brain sliders", why);
	}
	else if (id == PP_ID_SPEED && g_e.menuSpeed && g_e.window) g_e.window(PPW_SPEED);
	else if (id == PP_ID_SETTINGS && g_e.menuSettings && g_e.window) g_e.window(PPW_SETTINGS);
	else if (id == PP_ID_PROFILES && g_e.menuProfiles && g_e.window) g_e.window(PPW_PROFILES);
	else if (id == PP_ID_HELP && g_e.window) g_e.window(PPW_HELP);
	else if (id == PP_ID_ABOUT && g_e.window) g_e.window(PPW_ABOUT);
	else if (id >= PP_ID_SCENE && id <= PP_ID_SCENE_LAST && g_e.menuScenes) {
		int k = (int)(id - PP_ID_SCENE), r = 0; char w[300];
		if (k >= g_nScenes) return true;
		__try { r = g_e.sceneGo(g_sceneNames[k]) ? 1 : 0; }
		__except (EXCEPTION_EXECUTE_HANDLER) { lg("petza port: exception 0x%08X going to \"%s\"", GetExceptionCode(), g_sceneNames[k]); r = -1; }
		if (r == 1) { lg("petza port: going to the playscene \"%s\"", g_sceneNames[k]); return true; }
		if (r == 0) {
			lg("petza port: the game has no playscene \"%s\" loaded", g_sceneNames[k]);
			_snprintf(w, sizeof(w) - 1, "Sorry, the playscene (%s) hasn't been loaded by Babyz, there must be a problem with it.", g_sceneNames[k]); w[sizeof(w) - 1] = 0;
			g_e.warn(w);
		}
	} else return false;
	return true;
}

bool petzaport_verify(void)
{
	unsigned i; bool ok = true; int n, f; PpCloset c;
	if (!g_ready) return false;
	for (i = 0; i < PPS_COUNT; i++) {
		PpState st = pp_state((PpSiteId)i); bool fix = false, bad = st == PP_OTHER || st == PP_UNREADABLE; unsigned k;
		for (k = 0; k < NFIX; k++) if (FIXES[k].id == (PpSiteId)i && g_e.*(FIXES[k].on)) fix = true;
		if (fix && st == PP_STOCK) bad = true;
		g_e.log("  %s  %-34s %08X: %s", bad ? "FAIL" : "ok  ", g_s[i].d.name, g_s[i].d.va, whose((PpSiteId)i, st));
		if (bad) ok = false;
	}
	c = pp_closet(&n, &f);
	g_e.log("  %s  %-34s %d and %d frames (stock %u and %u)%s", n < 0 || f < 0 ? "FAIL" : "ok  ", "closet arrows", n, f, g_e.closetFrames, g_e.closetFrames, c == PP_CLOSET_ODD ? ", not one of PetzA's three" : "");
	if (n < 0 || f < 0) ok = false;
	if (g_e.speedMs && g_loadDone) {
		bool mine = cell_ours(), bad = true; const char *s;
		if (g_startOk)       { bad = mine; s = mine ? "started at the saved speed, but SetTimer's import cell is still Babystepz's" : "started at the saved speed; SetTimer's import cell is SetTimer's again"; }
		else if (g_started)    s = "started at another speed than the saved one: the late pass sets it";
		else if (mine)       { bad = false; s = "not started yet: SetTimer's import cell goes to Babystepz until PetzApp::Run starts it"; }
		else if (!g_startMs)   s = "SetTimer's import cell could not be taken at load: the late pass sets the speed";
		else                   s = "something else changed SetTimer's import cell before PetzApp::Run started the timer: the late pass sets the speed";
		g_e.log("  %s  %-34s %s", bad ? "FAIL" : "ok  ", "the game's frame timer", s);
		if (bad) ok = false;
	}
	return ok;
}

void petzaport_stop(void)
{
	int i;
	if (g_timer) { KillTimer(NULL, g_timer); g_timer = 0; }
	if (g_ready) {
		cell_back();
		for (i = 0; i < PPS_COUNT; i++) if (pp_state((PpSiteId)i) == PP_OURS) pp_set((PpSiteId)i, false, NULL, 0);
		if (pp_closet(NULL, NULL) != PP_CLOSET_ODD) pp_closet_set(PP_CLOSET_NORMAL, NULL, 0);
	}
	g_ready = false; g_pop = g_mScenes = g_mBabies = NULL; g_left = g_notOwner = 0;
}
