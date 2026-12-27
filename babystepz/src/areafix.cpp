#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "areafix.h"

static AreaFixEnv   g_env;
static bool         g_have;
static bool         g_inst[AREAFIX_MAX_SITES];
static bool         g_active[AREAFIX_KINDS];
static AreaFixStats g_st;

static const char *const KIND_NAME[AREAFIX_KINDS] = { "crib", "slide" };

static void say(const char *fmt, ...)
{
	char buf[700]; va_list ap;
	if (!g_env.log) return;
	va_start(ap, fmt); _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap); buf[sizeof(buf) - 1] = 0;
	g_env.log("%s", buf);
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void append(char *buf, unsigned cap, unsigned *used, const char *fmt, ...)
{
	va_list ap; int n;
	if (!cap || *used + 1 >= cap) return;
	va_start(ap, fmt); n = _vsnprintf(buf + *used, cap - *used - 1, fmt, ap); va_end(ap);
	*used = n < 0 ? cap - 1 : *used + (unsigned)n;
	buf[*used] = 0;
}

static bool readable(const void *p, size_t len)
{
	MEMORY_BASIC_INFORMATION mbi; const char *start = (const char *)p, *end = start + len;
	if (!p) return false;
	while (start < end) {
		if (!VirtualQuery(start, &mbi, sizeof(mbi))) return false;
		if (mbi.State != MEM_COMMIT) return false;
		if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
		start = (const char *)mbi.BaseAddress + mbi.RegionSize;
	}
	return true;
}

static const void *follow_thunks(const void *p)
{
	int hop;
	for (hop = 0; hop < 4; hop++) {
		const unsigned char *b = (const unsigned char *)p;
		if (!readable(b, 6)) return p;
		if (b[0] == 0xFF && b[1] == 0x25) {
			const void *const *slot = *(const void *const *const *)(b + 2);
			if (!readable(slot, sizeof(void *))) return p;
			p = *slot;
		} else if (b[0] == 0xE9) {
			p = b + 5 + *(const int *)(b + 1);
		} else return p;
	}
	return p;
}

static const void *draw_target(const void *obj, const void **vptrOut)
{
	const unsigned char *vptr;
	if (vptrOut) *vptrOut = NULL;
	if (!readable(obj, sizeof(void *))) return NULL;
	vptr = *(const unsigned char *const *)obj;
	if (vptrOut) *vptrOut = vptr;
	if (!readable(vptr, g_env.vtOffDraw + sizeof(void *))) return NULL;
	return follow_thunks(*(const void *const *)(vptr + g_env.vtOffDraw));
}

static bool is_crib(const void *obj, const char **how)
{
	const void *vptr = NULL, *draw;
	*how = NULL;
	draw = draw_target(obj, &vptr);
	if (!vptr) return false;
	if (vptr == g_env.cribVtable) { *how = "its vtable is Sprite_Crib's own"; return true; }
	if (draw && draw == g_env.cribDraw) { *how = "its Draw slot reaches Sprite_Crib::Draw"; return true; }
	if (readable(obj, g_env.offCribHostVtable + sizeof(void *)) &&
	    *(const void *const *)((const unsigned char *)obj + g_env.offCribHostVtable) == g_env.cribHostVtable) {
		*how = "its Host vtable is Sprite_Crib's";
		return true;
	}
	return false;
}

static bool is_slide(const void *obj, const char **how)
{
	const void *draw; unsigned n;
	*how = NULL;
	draw = draw_target(obj, NULL);
	if (!draw || draw != g_env.slideDraw) return false;
	n = (unsigned)strlen(g_env.slideName) + 1;
	if (!readable((const unsigned char *)obj + g_env.offSlideName, n)) return false;
	if (memcmp((const unsigned char *)obj + g_env.offSlideName, g_env.slideName, n) != 0) return false;
	*how = "its Draw slot reaches Sprite_Dumb_Alpo::Draw and its name is the slide's";
	return true;
}

enum Verdict { V_NAMED = 0, V_FIXED, V_LEFT };
static const char *const VERDICT_NAME[3] = { "named", "fixed", "left" };

#define SEEN_MAX 24
struct Seen { char name[64]; int verdict; };
static Seen     g_seen[AREAFIX_KINDS][SEEN_MAX];
static unsigned g_nSeen[AREAFIX_KINDS];

static bool first_sighting(int kind, const char *name, int verdict)
{
	unsigned i; char copy[64];
	_snprintf(copy, sizeof(copy) - 1, "%s", name); copy[sizeof(copy) - 1] = 0;
	for (i = 0; i < g_nSeen[kind]; i++) if (g_seen[kind][i].verdict == verdict && strcmp(g_seen[kind][i].name, copy) == 0) return false;
	if (g_nSeen[kind] >= SEEN_MAX) return false;
	memcpy(g_seen[kind][g_nSeen[kind]].name, copy, sizeof(copy));
	g_seen[kind][g_nSeen[kind]].verdict = verdict;
	g_nSeen[kind]++;
	return true;
}

static void log_left(int kind, const char *areaName, const void *obj)
{
	const void *vptr = NULL, *draw = NULL;
	if (readable(obj, sizeof(void *))) draw = draw_target(obj, &vptr);
	say("[%s] \"%s\" holds no %s at Area+0x%X -- left stock (candidate %p, its vtable %p, its Draw slot reaches %p; wanted %s)",
	    KIND_NAME[kind], areaName, kind == AREAFIX_CRIB ? "Sprite_Crib" : "slide", g_env.offSprite, obj, vptr, draw,
	    kind == AREAFIX_CRIB ? "a crib" : "Sprite_Dumb_Alpo::Draw and the name Dino");
}

static int decide(int kind, const char *literal, const char *areaName)
{
	int stock; const unsigned char *area; const void *obj = NULL; const char *how = NULL; bool ok;
	g_st.asked[kind]++;
	__try { stock = strcmp(literal, areaName); }
	__except (EXCEPTION_EXECUTE_HANDLER) {
		if (++g_st.faults[kind] == 1)
			say("[%s] the game asked about an area name that cannot be read (%p; the area cast came back null?): the engine's own test would have faulted, answered 'not equal'", KIND_NAME[kind], areaName);
		return 1;
	}
	if (stock == 0) {
		g_st.named[kind]++;
		if (first_sighting(kind, areaName, V_NAMED))
			say("[%s] \"%s\" is the stock name -- the engine's own test already passes here", KIND_NAME[kind], areaName);
		return 0;
	}
	if (!g_active[kind]) return stock;
	__try {
		area = (const unsigned char *)areaName - g_env.offAreaName;
		if (!readable(area + g_env.offSprite, sizeof(void *))) { g_st.left[kind]++; return stock; }
		obj = *(const void *const *)(area + g_env.offSprite);
		ok = kind == AREAFIX_CRIB ? is_crib(obj, &how) : is_slide(obj, &how);
		if (!ok) {
			g_st.left[kind]++;
			if (first_sighting(kind, areaName, V_LEFT)) log_left(kind, areaName, obj);
			return stock;
		}
		g_st.fixed[kind]++;
		if (first_sighting(kind, areaName, V_FIXED))
			say("[%s] \"%s\" has the %s at %p (%s) -- a baby %s now draws behind it", KIND_NAME[kind], areaName,
			    kind == AREAFIX_CRIB ? "crib" : "slide", obj, how, kind == AREAFIX_CRIB ? "in it" : "on it");
		return 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		if (++g_st.faults[kind] == 1) say("[%s] exception 0x%08X deciding an area -- left stock", KIND_NAME[kind], GetExceptionCode());
		return stock;
	}
}

static int __cdecl shim_crib(const char *literal, const char *areaName)  { return decide(AREAFIX_CRIB, literal, areaName); }
static int __cdecl shim_slide(const char *literal, const char *areaName) { return decide(AREAFIX_SLIDE, literal, areaName); }

static void *shim_of(int kind) { return kind == AREAFIX_CRIB ? (void *)shim_crib : (void *)shim_slide; }

static int rel_for(const AreaFixSite &s)
{
	return (int)((unsigned char *)shim_of(s.kind) - (s.window + s.callOff + 5));
}

static bool write_rel(unsigned char *at, int rel)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, &rel, 4);
	VirtualProtect(at, 4, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, 4);
	return true;
}

static bool check_site(const AreaFixEnv &env, const AreaFixSite &s, char *why, unsigned cap)
{
	unsigned i, at = 0; unsigned litAddr; int rel; const unsigned char *target; bool differs = false; unsigned char got = 0;
	if (!s.window || !s.stock || !s.literal || !s.literalText) return refuse(why, cap, "the window, its stock bytes or its literal is missing");
	if (s.kind < 0 || s.kind >= AREAFIX_KINDS) return refuse(why, cap, "kind %d is not a kind", s.kind);
	if (s.callOff + 5 > s.windowLen || s.litOff + 4 > s.windowLen) return refuse(why, cap, "the call (offset %u) or the push's operand (offset %u) lies outside the %u-byte window", s.callOff, s.litOff, s.windowLen);
	__try {
		for (i = 0; i < s.windowLen; i++) if (s.window[i] != s.stock[i]) { differs = true; at = i; got = s.window[i]; break; }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the window cannot be read"); }
	if (differs) {
		if (at > s.callOff && at < s.callOff + 5) {
			const unsigned char *to;
			memcpy(&rel, s.window + s.callOff + 1, 4);
			to = s.window + s.callOff + 5 + rel;
			return refuse(why, cap, "the call at offset %u goes to %p, not to the strcmp thunk %p: something else has retargeted it, so this site is left to it", s.callOff, to, env.strcmpThunk);
		}
		return refuse(why, cap, "the window differs from the stock bytes at offset %u (found %02X, expected %02X): something else has changed it, or this is not the game Memoryz was derived from", at, got, s.stock[at]);
	}
	memcpy(&litAddr, s.window + s.litOff, 4);
	if (litAddr != (unsigned)(UINT_PTR)s.literal) return refuse(why, cap, "the push names %08X, not the string at %p", litAddr, s.literal);
	__try { if (strcmp(s.literal, s.literalText) != 0) return refuse(why, cap, "the string it names reads \"%s\", not \"%s\"", s.literal, s.literalText); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the string it names cannot be read"); }
	memcpy(&rel, s.window + s.callOff + 1, 4);
	target = s.window + s.callOff + 5 + rel;
	if (target != (const unsigned char *)env.strcmpThunk) return refuse(why, cap, "the call goes to %p, expected the strcmp thunk at %p", target, env.strcmpThunk);
	return true;
}

unsigned areafix_install(const AreaFixEnv &env, char *why, unsigned cap)
{
	unsigned i, n = 0; char one[400], all[1000]; unsigned used = 0;
	AreaFixEnv saved; int rel;
	if (why && cap) why[0] = 0;
	all[0] = 0;
	if (g_have) { refuse(why, cap, "already installed"); return 0; }
	if (!env.strcmpThunk || !env.cribDraw || !env.slideDraw || !env.slideName || !env.nSites || env.nSites > AREAFIX_MAX_SITES) {
		refuse(why, cap, "the environment is incomplete (strcmp thunk, draw routines, slide name or site list)");
		return 0;
	}
	saved = g_env;
	g_env = env;
	for (i = 0; i < env.nSites; i++) {
		const AreaFixSite &s = env.sites[i];
		if (s.kind < 0 || s.kind >= AREAFIX_KINDS || !(env.wantMask & (1u << s.kind))) continue;
		if (!check_site(env, s, one, sizeof(one))) {
			append(all, sizeof(all), &used, "%s%s: %s", used ? "; " : "", s.label ? s.label : "site", one);
			say("areafix: %s REFUSED, nothing written there: %s", s.label ? s.label : "site", one);
			continue;
		}
		rel = rel_for(s);
		g_active[s.kind] = true;
		if (!write_rel(s.window + s.callOff + 1, rel)) {
			say("areafix: %s: the write failed (%lu), nothing changed there", s.label ? s.label : "site", GetLastError());
			continue;
		}
		{
			int now = 0; bool same = false;
			__try { memcpy(&now, s.window + s.callOff + 1, 4); same = now == rel; }
			__except (EXCEPTION_EXECUTE_HANDLER) { }
			if (!same) {
				int stockRel; memcpy(&stockRel, s.stock + s.callOff + 1, 4);
				write_rel(s.window + s.callOff + 1, stockRel);
				say("areafix: %s: the displacement reads back as %08X after writing %08X; the stock one was put back", s.label ? s.label : "site", (unsigned)now, (unsigned)rel);
				continue;
			}
		}
		g_inst[i] = true; g_st.sites[s.kind]++; n++;
		say("areafix: %s written: call %p -> %p (shim for the %s)", s.label ? s.label : "site", env.strcmpThunk, shim_of(s.kind), KIND_NAME[s.kind]);
	}
	if (n) g_have = true;
	else { g_env = saved; g_active[0] = g_active[1] = false; }
	for (i = 0; i < AREAFIX_KINDS; i++) if (!g_st.sites[i]) g_active[i] = false;
	if (why && cap) _snprintf(why, cap - 1, "%s", all), why[cap - 1] = 0;
	return n;
}

static bool site_holds(unsigned i, char *why, unsigned cap)
{
	const AreaFixSite &s = g_env.sites[i]; unsigned j; int rel = rel_for(s); unsigned char want[4];
	memcpy(want, &rel, 4);
	__try {
		for (j = 0; j < s.windowLen; j++) {
			unsigned char e = (j > s.callOff && j < s.callOff + 5) ? want[j - s.callOff - 1] : s.stock[j];
			if (s.window[j] != e)
				return refuse(why, cap, "%s: the window has changed at offset %u (found %02X, expected %02X%s)", s.label ? s.label : "site", j, s.window[j], e,
				              (j > s.callOff && j < s.callOff + 5) ? ": the displacement is no longer Memoryz's shim" : "");
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "%s: the window cannot be read", s.label ? s.label : "site"); }
	return true;
}

bool areafix_holds(char *why, unsigned cap)
{
	unsigned i; bool any = false;
	if (why && cap) why[0] = 0;
	if (!g_have) return refuse(why, cap, "no site is installed");
	for (i = 0; i < g_env.nSites; i++) {
		if (!g_inst[i]) continue;
		any = true;
		if (!site_holds(i, why, cap)) return false;
	}
	if (!any) return refuse(why, cap, "no site is installed");
	return true;
}

bool areafix_site_installed(unsigned i) { return i < AREAFIX_MAX_SITES && g_inst[i]; }

unsigned areafix_kinds_mask(void)
{
	unsigned i, m = 0;
	for (i = 0; i < g_env.nSites; i++) if (g_inst[i]) m |= 1u << g_env.sites[i].kind;
	return m;
}

bool areafix_remove(void)
{
	unsigned i; bool all = true;
	if (!g_have) return false;
	if (!areafix_holds(NULL, 0)) return false;
	for (i = 0; i < g_env.nSites; i++) {
		const AreaFixSite &s = g_env.sites[i]; int rel;
		if (!g_inst[i]) continue;
		memcpy(&rel, s.stock + s.callOff + 1, 4);
		if (!write_rel(s.window + s.callOff + 1, rel)) { all = false; continue; }
		g_inst[i] = false;
	}
	for (i = 0; i < g_env.nSites; i++) if (g_inst[i]) all = false;
	if (all) { g_have = false; g_active[0] = g_active[1] = false; memset(g_st.sites, 0, sizeof(g_st.sites)); }
	return all;
}

void areafix_stats(AreaFixStats *out) { *out = g_st; }

void areafix_forget(void)
{
	unsigned s[AREAFIX_KINDS];
	memcpy(s, g_st.sites, sizeof(s));
	memset(&g_st, 0, sizeof(g_st));
	memcpy(g_st.sites, s, sizeof(s));
	memset(g_nSeen, 0, sizeof(g_nSeen));
}

void areafix_summary(char *out, unsigned cap)
{
	unsigned k, i, used = 0;
	if (!cap) return;
	out[0] = 0;
	for (k = 0; k < AREAFIX_KINDS; k++) {
		append(out, cap, &used, "%s%s: %u site%s, asked %u (named %u, fixed %u, left %u, faults %u)", k ? "; " : "", KIND_NAME[k],
		       g_st.sites[k], g_st.sites[k] == 1 ? "" : "s", g_st.asked[k], g_st.named[k], g_st.fixed[k], g_st.left[k], g_st.faults[k]);
		for (i = 0; i < g_nSeen[k]; i++)
			append(out, cap, &used, "%s\"%s\"=%s", i ? ", " : " [", g_seen[k][i].name, VERDICT_NAME[g_seen[k][i].verdict]);
		if (g_nSeen[k]) append(out, cap, &used, "]");
	}
}
