#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <intrin.h>
#include "selffeed.h"

typedef int      (__fastcall *FnGetAdj)(void *self, void *edx, int adj);
typedef void    *(__fastcall *FnGrab)(void *self, void *edx);
typedef void     (__fastcall *FnClear)(void *self, void *edx);
typedef int      (__fastcall *FnConcept)(void *self, void *edx);
typedef int      (__fastcall *FnStage)(void *self, void *edx, int skill);
typedef int      (__fastcall *FnTreat)(void *self, void *edx, void *sprite);
typedef int      (__fastcall *FnDetach)(void *self, void *edx, int a, int b);
typedef int      (__fastcall *FnDelete)(void *self, void *edx, int flag);
typedef void    *(__fastcall *FnHolding)(void *self, void *edx, void *sprite);
typedef int      (__fastcall *FnDist)(void *self, void *edx, void *sprite, int ball);
typedef int      (__fastcall *FnBio)(void *self, void *edx, void *sprite, int which);
typedef unsigned (__fastcall *FnBool)(void *self, void *edx);
typedef unsigned (__fastcall *FnFav)(void *self, void *edx, void *sprite);
typedef void     (__fastcall *FnSetFood)(void *self, void *edx, void *textures, int size, int flavor, int concept);
typedef void     (__fastcall *FnTorso)(void *self, void *edx, int on, void *target, int rate);
typedef void     (__fastcall *FnLookAt)(void *self, void *edx, void *sprite, int flag);
typedef void     (__fastcall *FnVoid0)(void *self, void *edx);
typedef void     (__fastcall *FnToyPut)(void *self, void *edx, void *chrz);

extern "C" {
int __fastcall selffeed_eval_adj(void *target, int adj, const void *ra);
int __fastcall selffeed_eval_treat(void *baby, void *sprite);
int __fastcall selffeed_eval_detach(void *baby, int a, int b, const void *ra, const void *frame);
int __fastcall selffeed_eval_delete(void *target, int flag);
int __fastcall selffeed_eval_gate(char *ebp);
int __fastcall selffeed_eval_dist(void *baby, void *target, int ball);
int __fastcall selffeed_eval_lift(void *baby, int script);
}

static SelfFeedEnv   g_env;
static SelfFeedStats g_st;
static bool          g_installed = false, g_on = false;
static SelfFeedSite *g_sites[SF_MAXSITES];
static unsigned char g_new[SF_MAXSITES][16];
static unsigned      g_nsites = 0;
static unsigned      g_logged = 0;
static bool          g_forceSet = false;
static unsigned      g_forceFrom = 0, g_forceUntil = 0;
static unsigned      g_cenLogged = 0, g_cenReadLogged = 0, g_cenTreatLogged = 0, g_cenHeldLogged = 0;
static unsigned      g_cenGateLogged = 0, g_cenDistLogged = 0, g_gateSig = 0, g_distSig = 0;
#define SF_CEN_GATE_CAP   12
#define SF_CEN_DIST_CAP   30
#define SF_CEN_LOG_CAP    40
#define SF_CEN_READ_CAP   12
#define SF_CEN_TREAT_CAP  12
#define SF_CEN_HELD_CAP   6
#define SF_CEN_MS         5000u
#define SF_CEN_BABIES     16
struct CenRec { void *baby; unsigned last; unsigned sig; bool spoon; };
static CenRec        g_cen[SF_CEN_BABIES];
static unsigned      g_cenN = 0;
static void         *g_gateResume = 0;

#define SF_TOOFAR 0x7FFF

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void **vt_of(void *obj) { return *(void ***)obj; }

static void fault(void)
{
	if (g_st.faults++ == 0 && g_env.log)
		g_env.log("self feed: a read faulted (first time; counted from here on); the engine's own function still ran");
}

static void hexbytes(const unsigned char *b, unsigned n, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0;
	for (i = 0; i < n && o + 3 < cap; i++) { out[o++] = D[b[i] >> 4]; out[o++] = D[b[i] & 15]; }
	out[o] = 0;
}

static const unsigned char *ra_of(const SelfFeedSite &s) { return s.at + (s.len == 6 ? 0 : s.ecxLen) + 5; }

static int adj_of(void *spr, int adj) { return ((FnGetAdj)vt_of(spr)[g_env.slotGetAdj])(spr, 0, adj); }

static bool is_baby(void *p) { return p && *(void **)p == (void *)g_env.babyVtable; }

static bool stage_at(void *baby, int stage)
{
	if (stage > 1 && g_env.isInfant && g_env.isInfant(baby)) return false;
	return ((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.skill) >= stage;
}
static bool stage_ok(void *baby) { return stage_at(baby, g_env.minStage); }

static bool sf_readable(const void *p, size_t len)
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

static void *resolve_slot(void *fn)
{
	void *out = fn;
	if (!sf_readable(fn, 6)) return out;
	__try {
		const unsigned char *p = (const unsigned char *)fn;
		if (p[0] == 0xFF && p[1] == 0x25) { void *const *cell = *(void *const *const *)(p + 2); if (sf_readable(cell, sizeof(void *))) out = *cell; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { out = fn; }
	return out;
}
static bool slot_is(void *fn, void *stock) { return stock && fn && (fn == stock || resolve_slot(fn) == stock); }

static bool is_spoon(void *spr)
{
	if (g_env.stockSetFood && g_env.stockClearFood) {
		void **vt = vt_of(spr);
		return slot_is(vt[g_env.slotSetFood], g_env.stockSetFood) && slot_is(vt[g_env.slotClearFood], g_env.stockClearFood);
	}
	return adj_of(spr, g_env.kindAdj) == g_env.kindSpoon;
}
static bool loaded_spoon(void *spr)
{
	return is_spoon(spr) && adj_of(spr, g_env.edibleAdj) == g_env.edibleLoaded;
}

static void *grabber_of(void *spr) { return ((FnGrab)vt_of(spr)[g_env.slotGrabbing])(spr, 0); }

static void *holding_of(void *baby) { return ((FnHolding)vt_of(baby)[g_env.slotHolding])(baby, 0, baby); }

static int food_drive(void *baby) { return ((FnBio)vt_of(baby)[g_env.slotBio])(baby, 0, baby, g_env.driveFood); }
static bool is_hungry(void *baby) { return food_drive(baby) < g_env.hungryBelow; }
static bool is_favorite(void *baby, void *spr) { return (((FnFav)vt_of(baby)[g_env.slotFavorite])(baby, 0, spr) & 0xFF) != 0; }

static void say(const char *what, void *baby, void *spoon)
{
	char me[40] = "?"; int concept = -1, flavor = -1;
	__try {
		if (baby) hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me));
		if (spoon) { flavor = adj_of(spoon, g_env.flavorAdj); if (g_env.conceptSlot) concept = ((FnConcept)vt_of(spoon)[g_env.conceptSlot])(spoon, 0); }
	} __except (EXCEPTION_EXECUTE_HANDLER) { }
	if (g_env.note) g_env.note("self_feed,%s,flavor=%d,concept=%d,%s", me, flavor, concept, what);
	if (g_env.log && g_logged < 24) { g_logged++; g_env.log("self feed: baby %s: %s (flavor %d, word concept %d)", me, what, flavor, concept); }
}

static bool forced(void)
{
	if (!g_forceSet || !g_env.now) return false;
	return (unsigned)(g_env.now() - g_forceFrom) < (unsigned)(g_forceUntil - g_forceFrom);
}

static bool rule_on(void)
{
	if (!g_env.hungerRule) return false;
	if (forced()) { g_st.forcedUses++; return false; }
	return true;
}

static int stage_val(void *baby) { return ((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.skill); }

static void cen_line(void *baby, unsigned *count, unsigned limit, const char *fmt, ...)
{
	char me[40] = "?", text[480], flat[480]; va_list ap; unsigned i;
	if (*count >= limit) return;
	(*count)++;
	va_start(ap, fmt); _vsnprintf(text, sizeof(text) - 1, fmt, ap); va_end(ap); text[sizeof(text) - 1] = 0;
	__try { if (baby) hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me)); } __except (EXCEPTION_EXECUTE_HANDLER) { }
	memcpy(flat, text, sizeof(flat));
	for (i = 0; flat[i]; i++) if (flat[i] == ',') flat[i] = ';';
	if (g_env.note) g_env.note("self_feed_census,%s,%s", me, flat);
	if (g_env.log) g_env.log("self feed census: baby %s: %s", me, text);
}

static void holder_text(void *g, void *me, char *out, unsigned cap)
{
	if (!g) _snprintf(out, cap, "nobody (GetGrabbing is 0)");
	else if (g == me) _snprintf(out, cap, "her");
	else if (is_baby(g)) _snprintf(out, cap, "another baby");
	else _snprintf(out, cap, "something that is not a baby (its table at %08X)", (unsigned)(size_t)vt_of(g));
	out[cap - 1] = 0;
}

static void census_read(const char *site, void *target)
{
	int kind = adj_of(target, g_env.kindAdj);
	if (kind != g_env.kindSpoon) {
		g_st.readNotSpoon++;
		if (!g_env.census) return;
		cen_line(0, &g_cenReadLogged, SF_CEN_READ_CAP, "the %s read Edible %d of a thing that is not a spoon (Toyz kind %d, a spoon is %d): left alone", site, g_env.edibleLoaded, kind, g_env.kindSpoon);
	} else {
		char h[120]; void *g = grabber_of(target);
		if (!g) g_st.readLying++; else g_st.readHeldOther++;
		if (!g_env.census) return;
		holder_text(g, 0, h, sizeof(h));
		cen_line(0, &g_cenReadLogged, SF_CEN_READ_CAP, "the %s read a loaded spoon (Edible %d) held by %s: left alone (only a spoon a baby holds is taken)", site, g_env.edibleLoaded, h);
	}
}

static void census_treat(void *baby, void *spoon, void *g)
{
	char h[120];
	if (!g_env.census || g_cenTreatLogged >= SF_CEN_TREAT_CAP) return;
	holder_text(g, baby, h, sizeof(h));
	cen_line(baby, &g_cenTreatLogged, SF_CEN_TREAT_CAP, "the Eat goal's treat test was asked of a loaded spoon held by %s; her grasp stage %d (self-feeding from %d), food drive %d (hungry below %d), favorite %d",
		h, stage_val(baby), g_env.minStage, g_env.slotBio ? food_drive(baby) : -1, g_env.hungryBelow, g_env.slotFavorite ? (is_favorite(baby, spoon) ? 1 : 0) : -1);
}

extern "C" int __fastcall selffeed_eval_adj(void *target, int adj, const void *ra)
{
	int v = ((FnGetAdj)vt_of(target)[g_env.slotGetAdj])(target, 0, adj);
	bool plan, state, chair;
	if (!g_on || adj != g_env.edibleAdj || v != g_env.edibleLoaded) return v;
	plan  = ra == (const void *)ra_of(g_env.planAdj);
	state = ra == (const void *)ra_of(g_env.stateAdj);
	chair = g_env.chair && ra == (const void *)ra_of(g_env.chairAdj);
	if (!plan && !state && !chair) return v;
	g_st.readLoaded[plan ? 0 : (state ? 1 : 2)]++;
	__try {
		void *b;
		if (is_spoon(target) && (b = grabber_of(target)) != 0 && is_baby(b)) {
			if (!stage_ok(b)) { g_st.stageRefused++; return v; }
			if (chair && rule_on() && !is_hungry(b) && !is_favorite(b, target)) { g_st.chairNotWanted++; return v; }
			if (plan) { g_st.adjPlan++; say("the eat plan takes the loaded spoon she holds for food (Edible 99 read as 100)", b, target); }
			else if (chair) { g_st.adjChair++; say("the high chair's own eating takes the loaded spoon she holds for food (Edible 99 read as 100)", b, target); }
			else g_st.adjState++;
			return g_env.edibleTreat;
		}
		census_read(plan ? "eat plan" : (state ? "eat state" : "high chair"), target);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return v;
}

extern "C" int __fastcall selffeed_eval_treat(void *baby, void *sprite)
{
	int r = ((FnTreat)vt_of(baby)[g_env.slotTreat])(baby, 0, sprite);
	if (r || !g_on || !g_env.treat || !sprite) return r;
	g_st.treatAsked++;
	__try {
		if (loaded_spoon(sprite)) {
			void *g = grabber_of(sprite);
			g_st.treatSpoon++;
			if (!g) g_st.treatSpoonLying++; else if (g == baby) g_st.treatSpoonHeld++; else g_st.treatSpoonOther++;
			census_treat(baby, sprite, g);
			if (g == 0 || g == baby) {
				if (!stage_ok(baby)) { g_st.stageRefused++; return r; }
				if (rule_on() && !is_favorite(baby, sprite)) { g_st.notFavorite++; return r; }
				g_st.treat++;
				say(g ? "the Eat goal counts the loaded spoon she holds as a treat" : "the Eat goal counts a loaded spoon as a treat", baby, sprite);
				return 1;
			}
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return r;
}

static unsigned g_relRows, g_relSiteRa, g_rectRows;
static bool keep_bottle(void *baby, const unsigned char *frame);
static bool drop_keep(void *baby, int a, int b, const unsigned char *frame, bool abortPath);

extern "C" int __fastcall selffeed_eval_detach(void *baby, int a, int b, const void *ra, const void *frame)
{
	if (g_on) {
		__try {
			if (ra == (const void *)ra_of(g_env.detach)) {
				void *t = *(void **)((char *)baby + g_env.offStateTarget);
				if (t && loaded_spoon(t) && grabber_of(t) == baby && stage_ok(baby)) {
					g_st.detachKept++;
					say("she ate from the spoon and keeps holding it", baby, t);
					return 0;
				}
			} else if (g_env.chair && ra == (const void *)ra_of(g_env.chairDetach)) {
				void *h = holding_of(baby);
				if (h && *(unsigned *)((char *)baby + g_env.offScript) == g_env.chairEatScript && loaded_spoon(h) && grabber_of(h) == baby && stage_ok(baby)) {
					g_st.chairDetachKept++;
					say("she ate from the spoon in the high chair and keeps holding it", baby, h);
					return 0;
				}
			} else if (g_env.bottleKeep && ra == (const void *)ra_of(g_env.bottlePlanDetach)) {
				if (keep_bottle(baby, (const unsigned char *)frame)) return 0;
			} else if (g_env.bottleKeepDrop && (ra == (const void *)ra_of(g_env.dropCue3Detach) || ra == (const void *)ra_of(g_env.dropAbortDetach))) {
				if (drop_keep(baby, a, b, (const unsigned char *)frame, ra == (const void *)ra_of(g_env.dropAbortDetach))) return 0;
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	{
		int r; g_relSiteRa = (unsigned)(size_t)ra;
		r = ((FnDetach)vt_of(baby)[g_env.slotDetach])(baby, 0, a, b);
		g_relSiteRa = 0;
		return r;
	}
}

extern "C" int __fastcall selffeed_eval_delete(void *target, int flag)
{
	if (g_on && (flag & 0xFF)) {
		__try {
			void *g;
			if (loaded_spoon(target) && (g = grabber_of(target)) != 0 && is_baby(g) && stage_ok(g)) {
				((FnClear)vt_of(target)[g_env.slotClearFood])(target, 0);
				g_st.deleteCleared++;
				say("the spoon is emptied instead of deleted", g, target);
				return flag & 0xFF;
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
		g_st.deleteStock++;
	}
	return ((FnDelete)vt_of(target)[g_env.slotDelete])(target, 0, flag);
}

static bool container_class(void *t)
{
	if (g_env.stockContIs) return slot_is(vt_of(t)[g_env.slotContIs], g_env.stockContIs);
	return adj_of(t, g_env.kindAdj) == g_env.kindContainer;
}
static bool container_with_food(void *t)
{
	int used, max;
	if (!container_class(t)) return false;
	if (!g_env.stockContIs && (((FnBool)vt_of(t)[g_env.slotContIs])(t, 0) & 0xFF) == 0) return false;
	used = *(int *)((char *)t + g_env.offContUsed); max = *(int *)((char *)t + g_env.offContMax);
	return max - used > 0;
}

static bool spoon_is_loaded(void *spoon) { return (((FnBool)vt_of(spoon)[g_env.slotGetFood])(spoon, 0) & 0xFF) != 0; }

static bool baby_full(void *baby) { return food_drive(baby) >= g_env.dipFullAt; }

static bool favorite_on_tray(void *baby, void *chair)
{
	unsigned i;
	if (!chair) return false;
	for (i = 0; i < 3; i++) {
		void *p = *(void **)((char *)chair + g_env.offTray[i]);
		if (p && container_with_food(p) && is_favorite(baby, p)) return true;
	}
	return false;
}

static void tray_text(void *baby, void *p, char *out, unsigned cap)
{
	if (!p) _snprintf(out, cap, "empty");
	else _snprintf(out, cap, "%08X Toyz kind %d, food container %d, servings %d, favorite %d", (unsigned)(size_t)p, adj_of(p, g_env.kindAdj), container_class(p) ? 1 : 0, container_with_food(p) ? 1 : 0,
	               g_env.slotFavorite ? (is_favorite(baby, p) ? 1 : 0) : -1);
	out[cap - 1] = 0;
}

static void census_gate(void *baby, void *chair, void *spoon)
{
	char t[3][150]; unsigned i, sig = 0;
	if (!g_env.census || g_cenGateLogged >= SF_CEN_GATE_CAP) return;
	for (i = 0; i < 3; i++) {
		void *p = chair ? *(void **)((char *)chair + g_env.offTray[i]) : NULL;
		tray_text(baby, p, t[i], sizeof(t[i]));
		sig = sig * 31u + (unsigned)(size_t)p;
	}
	sig = sig * 31u + (unsigned)(size_t)spoon + (is_hungry(baby) ? 1u : 0u);
	if (sig == g_gateSig && g_cenGateLogged) return;
	g_gateSig = sig;
	cen_line(baby, &g_cenGateLogged, SF_CEN_GATE_CAP, "the dip gate was lifted for her empty spoon (grasp stage %d, food drive %d, hungry below %d); the chair at %08X has on its tray: [0] %s; [1] %s; [2] %s",
	         stage_val(baby), food_drive(baby), g_env.hungryBelow, (unsigned)(size_t)chair, t[0], t[1], t[2]);
}

static void census_dist(void *baby, void *target, int d, const char *what)
{
	if (!g_env.census || g_cenDistLogged >= SF_CEN_DIST_CAP) return;
	__try {
		void *held = holding_of(baby); unsigned sig;
		if (!held || !is_spoon(held) || !stage_at(baby, g_env.dipStage)) return;
		sig = ((unsigned)(size_t)target * 31u + (unsigned)(size_t)what) * 31u + (unsigned)(d > 0x32);
		if (sig == g_distSig && g_cenDistLogged) return;
		g_distSig = sig;
		cen_line(baby, &g_cenDistLogged, SF_CEN_DIST_CAP, "the blob distance (GetDistanceFromSpriteToBall) was asked while she holds a spoon (%s; hers by GetGrabbing: %d): the engine's answer %d for a thing at %08X "
		         "(Toyz kind %d, food container %d, servings %d, favorite %d); %s",
		         spoon_is_loaded(held) ? "loaded" : "empty", grabber_of(held) == baby ? 1 : 0, d, (unsigned)(size_t)target, adj_of(target, g_env.kindAdj), container_class(target) ? 1 : 0,
		         container_with_food(target) ? 1 : 0, g_env.slotFavorite ? (is_favorite(baby, target) ? 1 : 0) : -1, what);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

extern "C" int __fastcall selffeed_eval_gate(char *ebp)
{
	void *held = *(void **)(ebp + g_env.gateHeldEbp);
	if (!held && g_on && g_env.traySpoon) {
		__try {
			void *baby = *(void **)(ebp + g_env.gateBabyEbp), *s = *(void **)(ebp + g_env.gateChairEbp), *sp = 0; bool food = false; unsigned i;
			if (baby && s && is_baby(baby) && *(void **)((char *)baby + g_env.offHeldUp) == 0 && stage_at(baby, g_env.dipStage) && (forced() || is_hungry(baby))) {
				for (i = 0; i < 3; i++) {
					void *p = *(void **)((char *)s + g_env.offTray[i]);
					if (!p) continue;
					if (is_spoon(p)) { if (!sp || spoon_is_loaded(p)) sp = p; } else if (container_with_food(p)) food = true;
				}
				if (sp && (food || spoon_is_loaded(sp))) {
					((FnStage)g_env.fnLinkSet)((char *)baby + g_env.offTargetLink, 0, (int)(size_t)sp);
					if (g_st.traySpoons++ == 0) say("hungry in the high chair: she reaches for the spoon on her tray", baby, sp);
				}
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	if (!held) return 0;
	if (!g_on || !g_env.dip) return 1;
	__try {
		void *baby = *(void **)(ebp + g_env.gateBabyEbp);
		g_st.gateHeld++;
		if (baby && is_baby(baby) && is_spoon(held)) { g_st.gateSpoon++; if (!spoon_is_loaded(held) && grabber_of(held) == baby) g_st.gateOwnEmpty++; }
		if (baby && is_baby(baby) && is_spoon(held) && !spoon_is_loaded(held) && grabber_of(held) == baby && stage_at(baby, g_env.dipStage) &&
		    *(void **)((char *)baby + g_env.offHeldUp) == 0) {
			if (baby_full(baby)) { g_st.gateFull++; return 1; }
			if (rule_on() && !is_hungry(baby) && !favorite_on_tray(baby, *(void **)(ebp + g_env.gateChairEbp))) { g_st.gateNotWanted++; return 1; }
			if (g_st.gateLifted++ == 0) say("a baby of the dip stage holds an empty spoon in the high chair: the tray pick runs as if her hands were free", baby, held);
			census_gate(baby, *(void **)(ebp + g_env.gateChairEbp), held);
			return 0;
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return 1;
}

static void dip_load(void *spoon, void *container)
{
	int size = *(int *)((char *)container + g_env.offTexInt);
	int flavor = adj_of(container, g_env.flavorAdj);
	int concept = ((FnConcept)vt_of(container)[g_env.conceptSlot])(container, 0);
	((FnSetFood)vt_of(spoon)[g_env.slotSetFood])(spoon, 0, (char *)container + g_env.offTex, size, flavor, concept);
	((FnClear)vt_of(container)[g_env.slotContGrab])(container, 0);
}

static void swallow_first(void *baby)
{
	void *m;
	if (!g_env.swallow || !(m = *(void **)((char *)baby + g_env.offMouth))) return;
	((FnTreat)vt_of(baby)[g_env.slotSwallow])(baby, 0, m);
	((FnTreat)vt_of(baby)[g_env.slotChewing])(baby, 0, 0);
	g_st.swallows++;
}

extern "C" int __fastcall selffeed_eval_dist(void *baby, void *target, int ball)
{
	int d = ((FnDist)vt_of(baby)[g_env.slotDist])(baby, 0, target, ball);
	if (!g_on || !g_env.dip || !target) return d;
	if (d > 0x32) { census_dist(baby, target, d, "farther than the blob's 50 px: left to the engine (no blob, nothing dropped)"); return d; }
	__try {
		void *held = holding_of(baby);
		if (held && is_spoon(held) && grabber_of(held) == baby && stage_at(baby, g_env.dipStage) && container_class(target)) {
			if (!spoon_is_loaded(held) && container_with_food(target)) {
				if (rule_on() && (baby_full(baby) || !(is_hungry(baby) || is_favorite(baby, target)))) { g_st.dipDeclined++; census_dist(baby, target, d, "declined (full, or neither hungry nor a favorite): answered too far, nothing loaded"); return SF_TOOFAR; }
				swallow_first(baby); dip_load(held, target);
				g_st.dips++;
				say("she dipped her spoon into the food: the spoon is loaded", baby, held);
				census_dist(baby, target, d, "dipped: the spoon was loaded from it and the answer is too far (no blob)");
			} else { g_st.blobHeld++; census_dist(baby, target, d, "the spoon is already loaded or the container has no servings: answered too far, no blob"); }
			return SF_TOOFAR;
		}
		census_dist(baby, target, d, "left to the engine: not a food container, or the spoon is not hers, or she is below the dip stage");
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return d;
}

#define SF_SITS 16
static void *g_sit[SF_SITS];
typedef const int *(__fastcall *FnPoint)(void *self, void *edx, int *out);
typedef const int *(__fastcall *FnBallPoint)(void *self, void *edx, int *out, int ball);
typedef void (__fastcall *FnDockZ)(void *self, void *edx, void *of, int mode);
struct Dock { void *baby, *bowl; int x, y, aim; bool placed; unsigned seen; };
static Dock g_dock[SF_SITS];
#define DOCK_AWAY_MS 1500u
#define DOCK_MOVED   30

static bool still_there(void *s)
{
	const char *vec = (const char *)g_env.fastList; void **data = *(void **const *)vec; int i, n = *(const int *)(vec + 4);
	for (i = 0; data && i < n; i++) if (data[i] == s) return true;
	return false;
}

static Dock *dock_of(void *baby) { unsigned i; for (i = 0; i < SF_SITS; i++) if (g_dock[i].baby == baby) return &g_dock[i]; return 0; }

static void dock_end(Dock *d)
{
	Dock was = *d; int *step, *to;
	memset(d, 0, sizeof(*d));
	if (!was.placed) return;
	g_st.dockEnds++;
	step = (int *)((char *)was.baby + g_env.offSlideStep); to = (int *)((char *)was.baby + g_env.offSlideTo);
	if (*step >= 0 && to[0] == was.x && to[1] == was.y - g_env.dockUp) *step = -1;
	if (still_there(was.bowl) && *(void **)((char *)was.bowl + g_env.offZTarget) == was.baby) ((FnDockZ)g_env.fnZFix)(was.bowl, 0, 0, -1);
}

static void dock_place(void *baby)
{
	Dock *d = g_env.dock ? dock_of(baby) : 0; int b[2], me[2], ball, *to, *from; const int *p;
	if (!d || d->placed) return;
	if (!still_there(d->bowl)) { memset(d, 0, sizeof(*d)); return; }
	p = ((FnPoint)vt_of(d->bowl)[g_env.slotDrawPoint])(d->bowl, 0, b); d->x = p[0]; d->y = p[1];
	ball = ((FnStage)vt_of(baby)[g_env.slotDockBall])(baby, 0, g_env.dockBall);
	p = ((FnBallPoint)vt_of(baby)[g_env.slotBallPoint])(baby, 0, me, ball);
	to = (int *)((char *)baby + g_env.offSlideTo); from = (int *)((char *)baby + g_env.offSlideFrom);
	from[0] = p[0]; from[1] = p[1]; to[0] = d->x; to[1] = d->y - g_env.dockUp;
	*(int *)((char *)baby + g_env.offSlideBall) = ball;
	*(double *)((char *)baby + g_env.offSlidePart) = 0.0;
	*(int *)((char *)baby + g_env.offSlideSteps) = g_env.dockSteps;
	*(int *)((char *)baby + g_env.offSlideStep) = 0;
	((FnStage)g_env.fnDrift)((char *)baby + g_env.offFudger, 0, 0);
	d->seen = g_env.dockNow(); d->aim = (int)(d->seen % (unsigned)(2 * g_env.dockSpread + 1)) - g_env.dockSpread; d->placed = true;
	if (g_st.docks++ == 0) say("she docks at the bowl: the game's own slide and turn to the front", baby, d->bowl);
}

static void dock_tick(void *baby)
{
	Dock *d; int b[2], st; const int *p;
	if (!g_installed || !g_on || !g_env.dock || !baby) return;
	__try {
		if (!(d = dock_of(baby)) || !d->placed) return;
		st = *(int *)((char *)baby + g_env.offStateNow);
		if (st == g_env.stateHeld || !still_there(d->bowl)) { dock_end(d); return; }
		p = ((FnPoint)vt_of(d->bowl)[g_env.slotDrawPoint])(d->bowl, 0, b);
		if (p[0] - d->x > DOCK_MOVED || d->x - p[0] > DOCK_MOVED || p[1] - d->y > DOCK_MOVED || d->y - p[1] > DOCK_MOVED) { dock_end(d); return; }
		if (st != g_env.stateEat) { if (g_env.dockNow() - d->seen > DOCK_AWAY_MS) dock_end(d); return; }
		d->seen = g_env.dockNow();
		((FnDockZ)g_env.fnZFix)(d->bowl, 0, baby, g_env.dockZFix);
		*((unsigned char *)d->bowl + g_env.offZNow) = 1; *(int *)((char *)d->bowl + g_env.offStill) = g_env.dockStill;
		*((unsigned char *)baby + g_env.offNoAim) = 0;
		((FnStage)g_env.fnAim)((char *)baby + g_env.offFudger, 0, d->aim); ((FnStage)g_env.fnAimRate)((char *)baby + g_env.offFudger, 0, g_env.dockAimRate);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); if ((d = dock_of(baby)) != 0) memset(d, 0, sizeof(*d)); }
}

extern "C" int __fastcall selffeed_eval_lift(void *baby, int script)
{
	int use = script, chews = 0, ret; unsigned i;
	if (g_on && g_env.sit && script == g_env.floorBite) {
		__try {
			for (i = 0; i < SF_SITS && g_sit[i] != baby; i++) { }
			if (i < SF_SITS && is_baby(baby)) {
				void *held = holding_of(baby);
				if (held && is_spoon(held)) {
					int pose = *(const int *)((const char *)baby + g_env.offNextPose);
					if (pose != g_env.sitPose && (pose < g_env.sitFirst || pose > g_env.sitLast)) ((FnStage)g_env.fnToPose)(baby, 0, g_env.sitPose);
					use = (int)g_env.chairEatScript;
					dock_place(baby);
					if (g_env.dock && dock_of(baby)) chews = g_env.chewTimes;
					if (g_st.sitBites++ == 0) say("she sits down at the bowl to eat: the high chair's bite instead of the kneeling one", baby, held);
				}
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); use = script; chews = 0; }
	}
	ret = ((FnStage)vt_of(baby)[g_env.slotPushScript])(baby, 0, use);
	while (chews-- > 0) ((FnStage)vt_of(baby)[g_env.slotPushScript])(baby, 0, g_env.chewScript);
	return ret;
}

__declspec(naked) static void stub_lift(void)
{
	__asm {
		mov  edx, [esp + 4]
		call selffeed_eval_lift
		ret  4
	}
}
__declspec(naked) static void stub_adj(void)
{
	__asm {
		mov  edx, [esp + 4]
		push dword ptr [esp]
		call selffeed_eval_adj
		ret  4
	}
}

__declspec(naked) static void stub_treat(void)
{
	__asm {
		mov  edx, [esp + 4]
		call selffeed_eval_treat
		ret  4
	}
}

__declspec(naked) static void stub_detach(void)
{
	__asm {
		mov  edx, [esp + 4]
		push ebp
		push dword ptr [esp + 4]
		push dword ptr [esp + 16]
		call selffeed_eval_detach
		ret  8
	}
}

__declspec(naked) static void stub_delete(void)
{
	__asm {
		mov  edx, [esp + 4]
		call selffeed_eval_delete
		ret  4
	}
}

__declspec(naked) static void stub_gate(void)
{
	__asm {
		mov  ecx, ebp
		call selffeed_eval_gate
		test eax, eax
		jnz  taken
		ret
	taken:
		add  esp, 4
		jmp  dword ptr [g_gateResume]
	}
}

__declspec(naked) static void stub_dist(void)
{
	__asm {
		mov  edx, [esp + 4]
		push dword ptr [esp + 8]
		call selffeed_eval_dist
		ret  8
	}
}

void *selffeed_stub_adj(void)    { return (void *)stub_adj; }
void *selffeed_stub_treat(void)  { return (void *)stub_treat; }
void *selffeed_stub_detach(void) { return (void *)stub_detach; }
void *selffeed_stub_delete(void) { return (void *)stub_delete; }
void *selffeed_stub_gate(void)   { return (void *)stub_gate; }
void *selffeed_stub_dist(void)   { return (void *)stub_dist; }

#define SF_BMARKS 8
#define SF_DETACH_ALL    (-1)
#define SF_DETACH_FLAGS  0x29A
#define SF_BOTTLE_LOG    16
struct BMark { void *baby, *bottle; unsigned until; bool said, aimSaid, pointsSaid, overSaid, keepSaid; unsigned keepWhy; unsigned mouthCalls; unsigned markedAt; unsigned dropWhy; bool dropSaid; unsigned probeCalls; int heldPrev; unsigned detCalls; unsigned rectCalls; bool frontSet, frontSaid; unsigned attCalls; unsigned tugCalls; bool stackSet, stackSaid, notHeldSaid; bool reachSaid;
              bool fromHand; int how; unsigned lastBeat, missed; };
static void stack_clear(BMark *m, void *bottle, void *baby);
static void front_clear(BMark *m, void *bottle, void *baby);
static BMark    g_bm[SF_BMARKS];
static unsigned g_bottleLogged = 0;

static BMark *bm_find(void *baby)
{
	unsigned i, now;
	if (!baby || !g_env.now) return 0;
	now = g_env.now();
	for (i = 0; i < SF_BMARKS; i++) {
		if (g_bm[i].baby != baby || !g_bm[i].bottle) continue;
		if (g_bm[i].fromHand || (int)(g_bm[i].until - now) > 0) return &g_bm[i];
		stack_clear(&g_bm[i], g_bm[i].bottle, g_bm[i].baby);
		g_bm[i].baby = 0; g_bm[i].bottle = 0;
	}
	return 0;
}
static bool bm_is(void *baby, void *sprite) { BMark *m = bm_find(baby); return m && m->bottle == sprite; }

static bool is_bottle(void *spr)
{
	void **vt;
	if (!g_env.stockMilkAttach || !g_env.stockMilkHold || !spr) return false;
	vt = vt_of(spr);
	return slot_is(vt[g_env.slotMilkAttach], g_env.stockMilkAttach) && slot_is(vt[g_env.slotMilkHold], g_env.stockMilkHold);
}

static void bottle_say(const char *what, void *baby, void *bottle)
{
	char me[40] = "?";
	__try { if (baby) hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me)); } __except (EXCEPTION_EXECUTE_HANDLER) { }
	if (g_env.note) g_env.note("self_feed_bottle,%s,bottle=%p,%s", me, bottle, what);
	if (g_env.log && g_bottleLogged < SF_BOTTLE_LOG) { g_bottleLogged++; g_env.log("self feed bottle: baby %s: %s", me, what); }
}

static void bm_fill(BMark *at, void *baby, void *bottle, unsigned until, unsigned now)
{
	if (at->baby && at->stackSet) stack_clear(at, at->bottle, at->baby);
	at->baby = baby; at->bottle = bottle; at->until = until; at->said = false; at->aimSaid = false; at->pointsSaid = false; at->overSaid = false; at->keepSaid = false; at->keepWhy = 0; at->mouthCalls = 0; at->probeCalls = 0; at->markedAt = now; at->dropWhy = 0; at->dropSaid = false;
	at->heldPrev = -1; at->detCalls = 0; at->rectCalls = 0; at->frontSet = false; at->frontSaid = false; at->attCalls = 0; at->tugCalls = 0; at->stackSet = false; at->stackSaid = false; at->notHeldSaid = false; at->reachSaid = false;
	at->fromHand = false; at->how = 0; at->lastBeat = now; at->missed = 0;
}

static BMark *bm_room(unsigned now)
{
	unsigned i;
	for (i = 0; i < SF_BMARKS; i++) if (!g_bm[i].baby || (int)(g_bm[i].until - now) <= 0) return &g_bm[i];
	return 0;
}

#define SF_HWITS          16
#define SF_HAND_MISSED    3u
#define SF_HAND_STALE_MS  600000u
#define SF_HOW_RELEASE    1
#define SF_HOW_OFFER      2
enum { HE_BACK = 1, HE_LOST = 2 };
struct HWit { void *baby, *bottle; unsigned seenAt; int offerWhy; };
static HWit g_hw[SF_HWITS];
typedef void  (__fastcall *FnAttach)(void *self, void *edx, void *sprite, int ball, int a3, int a4, int a5, int a6, int a7, int a8);
typedef void *(__fastcall *FnSetPtr)(void *self, void *edx, void *v);
typedef int   (__fastcall *FnGetInt)(void *self, void *edx);
typedef void  (__fastcall *FnNeutral)(void *self, void *edx, int type);
static const char *const HW_NAME[SF_HW_N] = { "stale", "target", "not_bottle", "mouth", "stage", "full", "not_hungry", "held", "far", "marked", "other_mark", "no_room", "tugger", "attach_noop", "fault" };
const char *selffeed_hand_why_name(int why) { return (why >= 0 && why < SF_HW_N) ? HW_NAME[why] : "?"; }
static bool cursor_holds(void *baby, void *bottle);

static bool bm_other(void *baby, void *sprite, unsigned now)
{
	unsigned i;
	for (i = 0; i < SF_BMARKS; i++)
		if (g_bm[i].bottle == sprite && g_bm[i].baby && g_bm[i].baby != baby && (g_bm[i].fromHand || (int)(g_bm[i].until - now) > 0)) return true;
	return false;
}

static HWit *wit_of(void *baby, bool make)
{
	unsigned i; HWit *w = 0;
	for (i = 0; i < SF_HWITS; i++) if (g_hw[i].baby == baby) return &g_hw[i];
	if (!make) return 0;
	for (i = 0; i < SF_HWITS && !w; i++) if (!g_hw[i].baby) w = &g_hw[i];
	for (i = 0; i < SF_HWITS && !w; i++) if (!g_hw[i].bottle) w = &g_hw[i];
	if (!w) { w = &g_hw[0]; for (i = 1; i < SF_HWITS; i++) if ((int)(g_hw[i].seenAt - w->seenAt) < 0) w = &g_hw[i]; }
	w->baby = baby; w->bottle = 0; w->seenAt = 0; w->offerWhy = -1;
	return w;
}

static void hand_witness(void *baby, void *sprite)
{
	HWit *w = wit_of(baby, true);
	w->bottle = sprite; w->seenAt = g_env.now(); g_st.handWitness++;
}

static void hand_row(void *baby, void *bottle, int how, const char *outcome, const char *fmt, ...)
{
	char me[40] = "?", rest[400]; va_list ap;
	if (!g_env.note) return;
	__try { if (baby) hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me)); } __except (EXCEPTION_EXECUTE_HANDLER) { }
	va_start(ap, fmt); _vsnprintf(rest, sizeof(rest) - 1, fmt, ap); va_end(ap); rest[sizeof(rest) - 1] = 0;
	g_env.note("self_feed_handover,%s,bottle=%p,how=%s,outcome=%s%s%s", me, bottle, how == SF_HOW_OFFER ? "offer" : "release", outcome, rest[0] ? "," : "", rest);
}

static void hand_beat(BMark *m)
{
	unsigned now = g_env.now(), gap = now - m->lastBeat;
	if (gap > g_st.handGapMaxMs) g_st.handGapMaxMs = gap;
	m->lastBeat = now; m->missed = 0; m->until = now + SF_HAND_STALE_MS;
}

static void hand_end(BMark *m, int what, void *baby, void *bottle)
{
	int how = m->how;
	__try { stack_clear(m, bottle, baby); front_clear(m, bottle, baby); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	m->baby = 0; m->bottle = 0; m->fromHand = false;
	if (what == HE_BACK) g_st.handBack++; else g_st.handLost++;
	hand_row(baby, bottle, how, what == HE_BACK ? "back" : "lost", "");
	bottle_say(what == HE_BACK ? "hand-over: the cursor took her bottle back: the engine's own answers from here (a release takes it again)"
	                           : "hand-over: she no longer holds her bottle and the cursor does not either: her mark is cleared", baby, bottle);
}

static void hand_aim_back(void *baby)
{
	void *cur = 0;
	__try { cur = *g_env.cursorCell; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); return; }
	((FnTorso)vt_of(baby)[g_env.slotTorsoTrack])(baby, 0, g_env.aimOn, cur, g_env.aimRate);
	((FnLookAt)vt_of(baby)[g_env.slotLookAt])(baby, 0, cur, g_env.lookFlag);
	g_st.handAimBack++;
}

static bool mouth_would_place(void *sprite)
{
	void **vt = vt_of(sprite);
	if (!slot_is(vt[g_env.slotAlignHeld], g_env.stockAlignHeld) || !slot_is(vt[g_env.slotPutMouth], g_env.stockPutMouth)) return false;
	if (*((const unsigned char *)sprite + g_env.offAlignPoints)) return g_env.bottleTug && slot_is(vt[g_env.slotTug], g_env.stockTug);
	return true;
}

static bool hand_attach(void *baby, void *sprite, const int *tail, int *ball, int *ball2)
{
	*ball = ((FnStage)vt_of(baby)[g_env.slotMapBall])(baby, 0, g_env.handUBall);
	((FnAttach)vt_of(baby)[g_env.slotAttach])(baby, 0, sprite, *ball, tail[0], tail[1], tail[2], tail[3], tail[4], tail[5]);
	if (holding_of(baby) == sprite && *(const int *)((const char *)sprite + g_env.offTwoHands) > 0) {
		const int *t2 = g_env.tailDrop;
		*ball2 = ((FnStage)vt_of(baby)[g_env.slotMapBall])(baby, 0, g_env.handUBallTwo);
		((FnAttach)vt_of(baby)[g_env.slotAttach])(baby, 0, sprite, *ball2, t2[0], t2[1], t2[2], t2[3], t2[4], t2[5]);
		g_st.handSecond++;
	}
	return grabber_of(sprite) == baby;
}

static int hand_gates(void *baby, void *sprite, BMark **at, int *drive, int *stage, unsigned now)
{
	if (*(void **)((char *)baby + g_env.offStateTarget) != sprite) return SF_HW_TARGET;
	if (!is_bottle(sprite)) return SF_HW_CLASS;
	if (!mouth_would_place(sprite)) return SF_HW_MOUTH;
	*stage = ((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.handSkill);
	if (*stage < g_env.handStage) return SF_HW_STAGE;
	if (g_env.holdGrasp > 0 && !stage_at(baby, g_env.holdGrasp)) return SF_HW_STAGE;
	*drive = ((FnBio)vt_of(baby)[g_env.slotBio])(baby, 0, baby, g_env.fullDrive);
	if (*drive > g_env.fullAbove) return SF_HW_FULL;
	if (grabber_of(sprite)) return SF_HW_HELD;
	if (bm_find(baby)) return SF_HW_MARKED;
	if (bm_other(baby, sprite, now)) return SF_HW_OTHER;
	if (g_env.handTugger) { void *tug = ((FnGrab)g_env.fnGetTugging)(sprite, 0); if (tug && tug != baby) return SF_HW_TUGGER; }
	if (!(*at = bm_room(now))) return SF_HW_ROOM;
	return -1;
}

static bool hand_try(void *baby, void *sprite)
{
	HWit *w = wit_of(baby, false); BMark *at = 0; void *tugBefore = 0, *tugAfter = 0, *grab = 0;
	int why = -1, modeBefore = -1, modeAfter = -1, ball = -1, ball2 = -1, drive = -1, stage = -1; unsigned now, age; bool taken = false;
	if (!w || !w->bottle || w->bottle != sprite) return false;
	now = g_env.now(); age = now - w->seenAt;
	w->bottle = 0;
	if (age > g_env.handWitnessMs) why = SF_HW_STALE;
	__try {
		if (why < 0) why = hand_gates(baby, sprite, &at, &drive, &stage, now);
		if (why < 0) {
			taken = hand_attach(baby, sprite, g_env.tailDrop, &ball, &ball2);
			if (!taken) { why = SF_HW_NOOP; grab = grabber_of(sprite); }
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); why = SF_HW_FAULT; taken = false; }
	if (!taken) {
		char t[220];
		g_st.handRefused[why]++;
		hand_row(baby, sprite, SF_HOW_RELEASE, "refused", "why=%s,seen_age_ms=%u,drive=%d,stage=%d,grabbing=%p", HW_NAME[why], age, drive, stage, grab);
		_snprintf(t, sizeof(t) - 1, "hand-over: the cursor let go of her bottle and she did not take it (%s): the engine's own answer, the drink ends as stock", HW_NAME[why]); t[sizeof(t) - 1] = 0;
		bottle_say(t, baby, sprite);
		return false;
	}
	if (g_env.handTugger) {
		__try {
			tugBefore = ((FnGrab)g_env.fnGetTugging)(sprite, 0);
			if (!tugBefore) { ((FnSetPtr)g_env.fnSetTugging)(sprite, 0, baby); g_st.handTuggerWrites++; }
			modeBefore = ((FnGetInt)g_env.fnGetMode)(sprite, 0);
			if (modeBefore != g_env.modeSuckle) { ((FnStage)g_env.fnSetMode)(sprite, 0, g_env.modeSuckle); g_st.handModeWrites++; }
			tugAfter = ((FnGrab)g_env.fnGetTugging)(sprite, 0); modeAfter = ((FnGetInt)g_env.fnGetMode)(sprite, 0);
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	bm_fill(at, baby, sprite, now + SF_HAND_STALE_MS, now);
	at->fromHand = true; at->how = SF_HOW_RELEASE;
	g_st.handTakes++;
	if (g_env.bottleLook) {
		((FnVoid0)vt_of(baby)[g_env.slotTorsoFwd])(baby, 0);
		((FnVoid0)vt_of(baby)[g_env.slotLookFwd])(baby, 0);
		g_st.handAimNeutral++;
	}
	hand_row(baby, sprite, SF_HOW_RELEASE, "take", "seen_age_ms=%u,ball=%d,ball2=%d,drive=%d,stage=%d,tugger_before=%p,tugger_after=%p,mode_before=%d,mode_after=%d",
	         age, ball, ball2, drive, stage, tugBefore, tugAfter, modeBefore, modeAfter);
	bottle_say("hand-over: the cursor let go of her bottle and she goes on holding it (the engine's AttachSprite, as its pick-up makes it); her own drink goes on with it", baby, sprite);
	return true;
}

static int offer_gates(void *baby, void *sprite, BMark **at, int *dist, int *drive, int *stage, unsigned now)
{
	void *cur;
	if (!is_bottle(sprite)) return SF_HW_CLASS;
	if (!mouth_would_place(sprite)) return SF_HW_MOUTH;
	*stage = ((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.handSkill);
	if (*stage < g_env.handStage) return SF_HW_STAGE;
	if (g_env.holdGrasp > 0 && !stage_at(baby, g_env.holdGrasp)) return SF_HW_STAGE;
	*drive = food_drive(baby);
	if (*drive >= g_env.hungryBelow) { if (!forced()) return SF_HW_HUNGRY; g_st.forcedUses++; }
	cur = g_env.cursorCell ? *g_env.cursorCell : 0;
	if (!cur || grabber_of(sprite) != cur) return SF_HW_HELD;
	*dist = ((FnTreat)vt_of(sprite)[g_env.slotToyDist])(sprite, 0, baby);
	if (*dist >= g_env.offerNear) return SF_HW_FAR;
	if (bm_find(baby)) return SF_HW_MARKED;
	if (bm_other(baby, sprite, now)) return SF_HW_OTHER;
	if (!(*at = bm_room(now))) return SF_HW_ROOM;
	return -1;
}

static void offer_try(void *baby, void *sprite)
{
	HWit *w; BMark *at = 0; void *grab = 0, *xc = 0; int why = -1, ball = -1, ball2 = -1, dist = -1, drive = -1, stage = -1; unsigned now = g_env.now(); bool taken = false;
	__try {
		why = offer_gates(baby, sprite, &at, &dist, &drive, &stage, now);
		if (why < 0) {
			taken = hand_attach(baby, sprite, g_env.tailOffer, &ball, &ball2) && !cursor_holds(baby, sprite);
			if (!taken) { why = SF_HW_NOOP; grab = grabber_of(sprite); }
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); why = SF_HW_FAULT; taken = false; }
	w = wit_of(baby, true);
	if (!taken) {
		g_st.offerRefused[why]++;
		if (w->offerWhy != why) { w->offerWhy = why; hand_row(baby, sprite, SF_HOW_OFFER, "refused", "why=%s,dist=%d,drive=%d,stage=%d,grabbing=%p", HW_NAME[why], dist, drive, stage, grab); }
		return;
	}
	w->offerWhy = -1;
	bm_fill(at, baby, sprite, now + SF_HAND_STALE_MS, now);
	at->fromHand = true; at->how = SF_HOW_OFFER;
	g_st.offerTakes++;
	__try { xc = *g_env.cellTheirCursor; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); xc = 0; }
	if (xc) { ((FnNeutral)g_env.fnCursorNeutral)(xc, 0, g_env.cursorNeutralType); g_st.handCursorNeutral++; }
	hand_row(baby, sprite, SF_HOW_OFFER, "take", "dist=%d,ball=%d,ball2=%d,drive=%d,stage=%d,cursor_neutral=%d", dist, ball, ball2, drive, stage, xc ? 1 : 0);
	bottle_say("hand-over: she took the bottle the cursor held to her mouth (the engine's AttachSprite, as its take from the cursor makes it); her own drink starts with it", baby, sprite);
}

static void hand_reap(void *baby)
{
	unsigned i, now, gap, missed;
	if (!g_installed || !g_on || !g_env.bottle || (!g_env.handover && !g_env.handOffer) || !baby || !g_env.now) return;
	now = g_env.now();
	for (i = 0; i < SF_BMARKS; i++) {
		BMark *m = &g_bm[i]; void *bottle; int how; bool let;
		if (m->baby != baby || !m->bottle || !m->fromHand) continue;
		missed = ++m->missed; gap = now - m->lastBeat;
		if (missed < SF_HAND_MISSED || gap < g_env.handLeaseMs) continue;
		bottle = m->bottle; how = m->how;
		let = selffeed_bottle_release(baby, bottle);
		selffeed_bottle_clear(baby);
		if (let) g_st.handLetGo++; else g_st.handGone++;
		hand_row(baby, bottle, how, let ? "letgo" : "gone", "gap_ms=%u,missed=%u", gap, missed);
		bottle_say(let ? "hand-over: her drink is over (no suckle tick for the lease): the bottle she held is let go"
		               : "hand-over: her drink is over and the bottle is no longer hers: her mark is dropped, nothing is let go", baby, bottle);
	}
}

static void *g_handFed; static unsigned g_handFedAt;
#define SF_HANDFED_MS 500u

extern "C" int __fastcall selffeed_eval_bheld(void *baby, void *sprite, const void *ra)
{
	int r = ((FnTreat)vt_of(baby)[g_env.slotHeldCursor])(baby, 0, sprite);
	bool stateSite;
	if (!g_on || !g_env.bottle || !sprite) return r;
	stateSite = ra == (const void *)ra_of(g_env.bottleHeldState);
	if (r & 0xFF) {
		if (stateSite) { if (g_env.now) { g_handFed = baby; g_handFedAt = g_env.now(); } if (g_env.handover) hand_witness(baby, sprite); }
		else if (g_env.handOffer && ra == (const void *)ra_of(g_env.bottleHeldPlan)) offer_try(baby, sprite);
		return r;
	}
	__try {
		BMark *m = bm_find(baby);
		if (m && m->bottle == sprite) {
			if (m->fromHand) {
				if (grabber_of(sprite) != baby) { hand_end(m, HE_LOST, baby, sprite); return r; }
				hand_beat(m);
			}
			if (g_env.bottleHeldOnly && grabber_of(sprite) != baby) {
				g_st.bottleNotHeld++;
				if (!m->notHeldSaid) { m->notHeldSaid = true; bottle_say("she does not hold her bottle: the suckle plan's question is left to the engine (no), so there is no drink from a bottle beside her", baby, sprite); }
				return r;
			}
			if (ra == (const void *)ra_of(g_env.bottleHeldPlan)) g_st.bottleHeldPlan++; else g_st.bottleHeldState++;
			if (!m->said) { m->said = true; bottle_say("the stock suckle plan asked whether the cursor holds her bottle: answered yes for her", baby, sprite); }
			return 1;
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); return r; }
	if (stateSite && g_env.handover && hand_try(baby, sprite)) return 1;
	return r;
}

extern "C" int __fastcall selffeed_eval_bdist(void *sprite, void *baby)
{
	int r = ((FnTreat)vt_of(sprite)[g_env.slotToyDist])(sprite, 0, baby);
	if (!g_on || !g_env.bottle || !baby) return r;
	__try { if (bm_is(baby, sprite) && !cursor_holds(baby, sprite)) { if (r >= 20) g_st.bottleDistPlan++; return 0; } } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return r;
}

static bool own_drink(void *baby)
{
	BMark *m = bm_find(baby);
	return m && grabber_of(m->bottle) == baby;
}

#define SF_STATE_SUCKLE 46
extern "C" int __fastcall selffeed_eval_bother(void *baby, void *other)
{
	int r = ((FnTreat)vt_of(baby)[g_env.slotBabyState])(baby, 0, other);
	if (!g_on || !g_env.bottle) return r;
	__try {
		bool own = own_drink(baby);
		if (!own && g_handFed && g_handFed != baby && g_env.now && g_env.now() - g_handFedAt < SF_HANDFED_MS) return SF_STATE_SUCKLE;
		if (r == SF_STATE_SUCKLE && (own || own_drink(other))) { g_st.bottleTogether++; return 0; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return r;
}

#define SF_MOUTH_NEAR   3
#define SF_MOUTH_ROWS   8
#define SF_MOUTH_EVERY  60

static bool cursor_holds(void *baby, void *bottle) { return (((FnTreat)vt_of(baby)[g_env.slotHeldCursor])(baby, 0, bottle) & 0xFF) != 0; }

static BMark *state_mark(void *baby)
{
	BMark *m = 0;
	if (!g_on || !g_env.bottle || !baby) return 0;
	__try {
		m = bm_find(baby);
		if (m) { void *t = *(void **)((char *)baby + g_env.offStateTarget); if (!t || t != m->bottle) m = 0; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); m = 0; }
	return m;
}

#define SF_TUG_ROWS  10
#define SF_TUG_EVERY 30
#define SF_TUG_MAX   400
typedef void (__fastcall *FnTug)(void *toy, void *edx);
typedef const int *(__fastcall *FnTugRect)(void *self, void *edx);
static unsigned g_tugRows;

#define SF_FLAGS_BYTES 0x20
#define SF_POSE_LEN    100
#define SF_POSE_MIN    12
#define SF_POSE_MAX    400
#define SF_BALL_ROWS   8
#define SF_BALL_COUNT  0x40
typedef void *(__fastcall *FnBallPt)(void *ballSet, void *edx, int *out, void *pos, const int *rect, int ball);
typedef void (__fastcall *FnAlign)(void *toy, void *edx, int *pt1, int *pt2, const void *flags);
static void *g_alignFor;
struct PoseInfo { bool valid, fallback; int hands; int cursor[2], mouth[2], ha[2], hb[2], aim[2]; };
static PoseInfo g_pose;
static unsigned g_ballRows;

static int pose_round(double v) { return (int)(v >= 0 ? v + 0.5 : v - 0.5); }

static void pose_aim(const int mouth[2], bool aOk, const int a[2], bool bOk, const int b[2], int aim[2], bool *fallback)
{
	int hx = 0, hy = 0; bool have = true;
	if (aOk && bOk) { hx = (a[0] + b[0]) / 2; hy = (a[1] + b[1]) / 2; }
	else if (aOk)   { hx = a[0]; hy = a[1]; }
	else if (bOk)   { hx = b[0]; hy = b[1]; }
	else have = false;
	if (have) {
		double dx = (double)hx - mouth[0], dy = (double)hy - mouth[1], d = sqrt(dx * dx + dy * dy);
		if (d >= SF_POSE_MIN && d <= SF_POSE_MAX) {
			aim[0] = mouth[0] + pose_round(dx * SF_POSE_LEN / d);
			aim[1] = mouth[1] + pose_round(dy * SF_POSE_LEN / d);
			*fallback = false;
			return;
		}
	}
	aim[0] = mouth[0]; aim[1] = mouth[1] + SF_POSE_LEN;
	*fallback = true;
}

static bool ball_point(void *baby, int ball, int out[2])
{
	int tmp[2] = { 0, 0 };
	__try {
		void *set = *(void **)((char *)baby + g_env.offBallSet);
		const int *rc = ((FnTugRect)vt_of(baby)[g_env.slotGetRect])(baby, 0);
		if (!set || !rc) return false;
		((FnBallPt)g_env.stockBallPt)(set, 0, tmp, (char *)baby + g_env.offBallPos, rc, ball);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); g_st.poseFaults++; return false; }
	if (tmp[0] < -20000 || tmp[0] > 20000 || tmp[1] < -20000 || tmp[1] > 20000) return false;
	out[0] = tmp[0]; out[1] = tmp[1];
	return true;
}

extern "C" void __fastcall selffeed_eval_balign(void *toy, void *unused, int *pt1, int *pt2, const unsigned char *flags)
{
	FnAlign real = (FnAlign)vt_of(toy)[g_env.slotAlign];
	if (g_on && g_env.bottlePose && toy && toy == g_alignFor && pt1 && pt2 && flags) {
		unsigned char f[SF_FLAGS_BYTES]; PoseInfo pi; void *baby = 0; bool ok = false, aOk, bOk;
		memset(&pi, 0, sizeof(pi));
		__try {
			baby = *(void **)((char *)toy + g_env.offTugger);
			pi.cursor[0] = pt2[0]; pi.cursor[1] = pt2[1]; pi.mouth[0] = pt1[0]; pi.mouth[1] = pt1[1];
			memcpy(f, flags, sizeof(f));
			ok = baby != 0;
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); g_st.poseFaults++; }
		if (ok) {
			f[0] = 0; f[1] = 0;
			aOk = ball_point(baby, g_env.handBallA, pi.ha); bOk = ball_point(baby, g_env.handBallB, pi.hb);
			pi.hands = (aOk ? 1 : 0) | (bOk ? 2 : 0);
			pose_aim(pi.mouth, aOk, pi.ha, bOk, pi.hb, pi.aim, &pi.fallback);
			pi.valid = true; g_pose = pi;
			g_st.poseRan++;
			if (pi.fallback) g_st.poseFallback++; else if (pi.hands != 3) g_st.poseOneHand++;
			real(toy, 0, pt1, pi.aim, f);
			return;
		}
	}
	real(toy, 0, pt1, pt2, flags);
}

static void ball_map_row(void *baby, void *bottle, unsigned tick, const char *me)
{
	char list[1300]; unsigned at = 0; int i, p[2];
	if (!g_env.note || g_ballRows >= SF_BALL_ROWS) return;
	g_ballRows++;
	list[0] = 0;
	for (i = 0; i < SF_BALL_COUNT; i++) {
		int w = ball_point(baby, i, p) ? _snprintf(list + at, sizeof(list) - at - 1, ",b%02X=%d:%d", i, p[0], p[1]) : _snprintf(list + at, sizeof(list) - at - 1, ",b%02X=-", i);
		if (w < 0) break;
		at += (unsigned)w;
	}
	list[at < sizeof(list) ? at : sizeof(list) - 1] = 0;
	g_env.note("self_feed_bottle_balls,%s,bottle=%p,tick=%u%s", me, bottle, tick, list);
}
static void bottle_tug(void *bottle, void *baby, BMark *m)
{
	void *cursor = 0, *tugger = 0, *saved = 0; bool swapped = false, ran = false, rects = false; int before = -1, after = -1, rb[4] = { 0, 0, 0, 0 }, ra[4] = { 0, 0, 0, 0 }, rh[4] = { 0, 0, 0, 0 }, extra = 0; unsigned n;
	__try {
		void **vt = vt_of(bottle);
		cursor = g_env.cursorCell ? *g_env.cursorCell : 0;
		tugger = *(void **)((char *)bottle + g_env.offTugger);
		if (!cursor) { g_st.tugNoCursor++; return; }
		if (tugger != baby) { g_st.tugNoTarget++; return; }
		if (!slot_is(vt[g_env.slotTug], g_env.stockTug)) { g_st.tugNotStock++; return; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); return; }
	__try {
		void **vt = vt_of(bottle);
		before = ((FnTreat)vt[g_env.slotToyDist])(bottle, 0, baby);
		if (g_env.slotGetRect) {
			const int *pb = ((FnTugRect)vt[g_env.slotGetRect])(bottle, 0), *ph = ((FnTugRect)vt_of(baby)[g_env.slotGetRect])(baby, 0);
			if (pb && ph) { memcpy(rb, pb, sizeof(rb)); memcpy(rh, ph, sizeof(rh)); rects = true; }
		}
		saved = *(void **)((char *)bottle + g_env.offGrabber);
		swapped = true;
		*(void **)((char *)bottle + g_env.offGrabber) = cursor;
		memset(&g_pose, 0, sizeof(g_pose));
		if (g_env.bottlePose) { if (slot_is(vt[g_env.slotAlign], g_env.stockAlign)) g_alignFor = bottle; else g_st.poseNotStock++; }
		((FnTug)g_env.stockTug)(bottle, 0);
		ran = true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); g_st.tugFaults++; }
	g_alignFor = 0;
	if (swapped) { __try { *(void **)((char *)bottle + g_env.offGrabber) = saved; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); } }
	if (!ran) return;
	__try {
		void **vt = vt_of(bottle);
		after = ((FnTreat)vt[g_env.slotToyDist])(bottle, 0, baby);
		if (g_env.offExtra) extra = *(int *)((char *)bottle + g_env.offExtra);
		if (rects && g_env.slotGetRect) { const int *pa = ((FnTugRect)vt[g_env.slotGetRect])(bottle, 0); if (pa) memcpy(ra, pa, sizeof(ra)); else rects = false; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	n = m->tugCalls++;
	g_st.tugRan++;
	if (before > g_st.tugBeforeMax) g_st.tugBeforeMax = before;
	if (after > g_st.tugAfterMax) g_st.tugAfterMax = after;
	if (n == 0) {
		char what[220];
		_snprintf(what, sizeof(what) - 1, "her own drink: the engine's own tug (RunUpdateTugging's cursor branch) is run for her bottle every tick of the suckle state (first tug: %d px from her mouth before, %d after)", before, after); what[sizeof(what) - 1] = 0;
		bottle_say(what, baby, bottle);
	}
	if (g_env.note && g_tugRows < SF_TUG_MAX && (n < SF_TUG_ROWS || n % SF_TUG_EVERY == 0)) {
		char me[40] = "?";
		__try { hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me)); } __except (EXCEPTION_EXECUTE_HANDLER) { }
		g_tugRows++;
		g_env.note("self_feed_bottle_tug,%s,bottle=%p,tick=%u,toy_mouth_before=%d,toy_mouth_after=%d,bottle_rect_before=%d:%d:%d:%d,bottle_rect_after=%d:%d:%d:%d,baby_rect=%d:%d:%d:%d,pose=%d,fallback=%d,hands=%d,cursor=%d:%d,mouth=%d:%d,hand_a=%d:%d,hand_b=%d:%d,aim=%d:%d,extra=%d",
		           me, bottle, n + 1, before, after, rb[0], rb[1], rb[2], rb[3], rects ? ra[0] : 0, rects ? ra[1] : 0, rects ? ra[2] : 0, rects ? ra[3] : 0, rh[0], rh[1], rh[2], rh[3],
		           g_pose.valid ? 1 : 0, g_pose.fallback ? 1 : 0, g_pose.hands, g_pose.cursor[0], g_pose.cursor[1], g_pose.mouth[0], g_pose.mouth[1], g_pose.ha[0], g_pose.ha[1], g_pose.hb[0], g_pose.hb[1], g_pose.aim[0], g_pose.aim[1], extra);
		if (g_env.bottlePose && (n == 0 || n == 60)) ball_map_row(baby, bottle, n + 1, me);
	}
}

static void bottle_to_mouth(void *bottle, void *baby)
{
	bool hers = false, points = false, stockTable = false; BMark *m = 0; int before, after; unsigned n;
	__try {
		void **vt = vt_of(bottle);
		m = bm_find(baby);
		hers = grabber_of(bottle) == baby;
		points = *((const unsigned char *)bottle + g_env.offAlignPoints) != 0;
		stockTable = slot_is(vt[g_env.slotAlignHeld], g_env.stockAlignHeld) && slot_is(vt[g_env.slotPutMouth], g_env.stockPutMouth);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); return; }
	if (!m || m->bottle != bottle) return;
	if (!hers) { g_st.mouthNotHers++; return; }
	if (!stockTable) {
		g_st.mouthOverridden++;
		if (!m->overSaid) { m->overSaid = true; bottle_say("her own drink: this bottle's table does not reach the engine's own AlignHeldToyToChrz and PutToyInMouth, so it is left where it is", baby, bottle); }
		return;
	}
	if (points && g_env.bottleTug) {
		if (cursor_holds(baby, bottle)) { g_st.mouthCursor++; return; }
		bottle_tug(bottle, baby, m);
		return;
	}
	if (points) {
		g_st.mouthPoints++;
		if (!m->pointsSaid) { m->pointsSaid = true; bottle_say("her own drink: this bottle's align-to-points byte is set, so the engine's mouth route is another one: left where it is", baby, bottle); }
		return;
	}
	if (cursor_holds(baby, bottle)) { g_st.mouthCursor++; return; }
	before = ((FnTreat)vt_of(bottle)[g_env.slotToyDist])(bottle, 0, baby);
	((FnToyPut)vt_of(bottle)[g_env.slotAlignHeld])(bottle, 0, baby);
	((FnToyPut)vt_of(bottle)[g_env.slotPutMouth])(bottle, 0, baby);
	after = ((FnTreat)vt_of(bottle)[g_env.slotToyDist])(bottle, 0, baby);
	n = m->mouthCalls++;
	g_st.mouthAligned++;
	if (before > g_st.mouthBeforeMax) g_st.mouthBeforeMax = before;
	if (after > g_st.mouthAfterMax) g_st.mouthAfterMax = after;
	if (n > 0 && before > SF_MOUTH_NEAR) g_st.mouthDrift++;
	if (n == 0) {
		char what[160];
		_snprintf(what, sizeof(what) - 1, "her own drink: her bottle is put at her mouth every tick of the suckle state (first put: %d px from her mouth before, %d after)", before, after); what[sizeof(what) - 1] = 0;
		bottle_say(what, baby, bottle);
	}
	if (g_env.note && (n < SF_MOUTH_ROWS || n % SF_MOUTH_EVERY == 0)) {
		char me[40] = "?";
		__try { hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me)); } __except (EXCEPTION_EXECUTE_HANDLER) { }
		g_env.note("self_feed_bottle_mouth,%s,bottle=%p,tick=%u,before=%d,after=%d", me, bottle, n + 1, before, after);
	}
}

#define SF_KEEPWHY_TARGET  1u
#define SF_KEEPWHY_CLASS   2u
#define SF_KEEPWHY_HERS    4u
#define SF_KEEPWHY_STAGE   8u
static unsigned g_planReached = 0;
static void keep_refused(BMark *m, unsigned bit, void *baby, void *bottle, const char *fmt, ...)
{
	char why[300], what[420]; va_list ap;
	if (m->keepWhy & bit) return;
	m->keepWhy |= bit;
	va_start(ap, fmt); _vsnprintf(why, sizeof(why) - 1, fmt, ap); va_end(ap); why[sizeof(why) - 1] = 0;
	_snprintf(what, sizeof(what) - 1, "her own drink: the suckle plan's first step let go of what she holds, as stock: %s", why); what[sizeof(what) - 1] = 0;
	bottle_say(what, baby, bottle);
}

static bool keep_bottle(void *baby, const unsigned char *frame)
{
	BMark *m = bm_find(baby); void *token, *target, *bottle; int stage;
	if (!m) {
		g_st.planNoMark++;
		if (g_planReached < 3) { g_planReached++; bottle_say("her own drink: the suckle plan's first step was reached for a baby with no mark of hers (the cursor feeds her, or a drink she did not start): the engine's own drop runs", baby, 0); }
		return false;
	}
	bottle = m->bottle;
	token = *(void **)(frame + g_env.planTokenEbp);
	target = token ? *(void **)((const char *)token + g_env.planTargetOff) : 0;
	if (target != bottle) { g_st.planOtherTarget++; keep_refused(m, SF_KEEPWHY_TARGET, baby, bottle, "the plan was given %p, her marked bottle is %p (token %p)", target, bottle, token); return false; }
	if (!is_bottle(bottle)) { g_st.planNotBottle++; keep_refused(m, SF_KEEPWHY_CLASS, baby, bottle, "the marked sprite is not of the bottle class (its table %08X)", (unsigned)(size_t)vt_of(bottle)); return false; }
	{
		void *holder = grabber_of(bottle);
		if (holder != baby) { g_st.planNotHers++; keep_refused(m, SF_KEEPWHY_HERS, baby, bottle, "GetGrabbing of the bottle says %p, the baby is %p", holder, baby); return false; }
	}
	stage = ((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.keepSkill);
	if (stage < g_env.keepStage) { g_st.planStage++; keep_refused(m, SF_KEEPWHY_STAGE, baby, bottle, "her stage in skill %d is %d, the keep needs %d", g_env.keepSkill, stage, g_env.keepStage); return false; }
	if (g_env.slotHolding && holding_of(baby) != bottle) g_st.planHeldDiffers++;
	g_st.planKept++;
	if (!m->keepSaid) { m->keepSaid = true; bottle_say("her own drink: the suckle plan's first step does not let go of her bottle (it is her own, in her hands, and she is at the self-feeding stage); anything else she holds is still let go", baby, bottle); }
	return true;
}

#define SF_DROPWHY_OTHER  1u
#define SF_DROPWHY_CLASS  2u
#define SF_DROPWHY_HERS   4u
#define SF_DROPWHY_STAGE  8u
#define SF_DROPWHY_LATE   16u
#define SF_DROPWHY_TARGET 32u
static void drop_refused(BMark *m, unsigned bit, void *baby, void *bottle, const char *fmt, ...)
{
	char why[300], what[420]; va_list ap;
	if (m->dropWhy & bit) return;
	m->dropWhy |= bit;
	va_start(ap, fmt); _vsnprintf(why, sizeof(why) - 1, fmt, ap); va_end(ap); why[sizeof(why) - 1] = 0;
	_snprintf(what, sizeof(what) - 1, "her own drink: the game's drop animation let go of what she holds, as stock: %s", why); what[sizeof(what) - 1] = 0;
	bottle_say(what, baby, bottle);
}

static bool drop_keep(void *baby, int a, int b, const unsigned char *frame, bool abortPath)
{
	BMark *m; void *thing, *bottle; int stage; unsigned age; const char *where = abortPath ? "abort path" : "cue 3";
	if (a != SF_DETACH_ALL || b != SF_DETACH_FLAGS) return false;
	m = bm_find(baby);
	if (!m) { g_st.dropNoMark++; return false; }
	bottle = m->bottle;
	thing = *(void **)(frame + (abortPath ? g_env.dropCtrlAbortEbp : g_env.dropCtrlCue3Ebp));
	if (thing != bottle) { g_st.dropOther++; drop_refused(m, SF_DROPWHY_OTHER, baby, bottle, "(%s) it let go of %p, her marked bottle is %p", where, thing, bottle); return false; }
	if (!is_bottle(bottle)) { g_st.dropNotBottle++; drop_refused(m, SF_DROPWHY_CLASS, baby, bottle, "(%s) the marked sprite is not of the bottle class (its table %08X)", where, (unsigned)(size_t)vt_of(bottle)); return false; }
	{
		void *holder = grabber_of(bottle);
		if (holder != baby) { g_st.dropNotHers++; drop_refused(m, SF_DROPWHY_HERS, baby, bottle, "(%s) GetGrabbing of the bottle says %p, the baby is %p", where, holder, baby); return false; }
	}
	stage = ((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.keepSkill);
	if (stage < g_env.keepStage) { g_st.dropStage++; drop_refused(m, SF_DROPWHY_STAGE, baby, bottle, "(%s) her stage in skill %d is %d, the keep needs %d", where, g_env.keepSkill, stage, g_env.keepStage); return false; }
	age = g_env.now() - m->markedAt;
	if (age > g_env.keepDropMs) { g_st.dropLate++; drop_refused(m, SF_DROPWHY_LATE, baby, bottle, "(%s) the mark is %u ms old, the keep lasts %u ms", where, age, g_env.keepDropMs); return false; }
	{
		void *target = *(void **)((char *)baby + g_env.offDropTarget);
		if (target) { g_st.dropTarget++; drop_refused(m, SF_DROPWHY_TARGET, baby, bottle, "(%s) it drops the bottle onto %p", where, target); return false; }
	}
	g_st.dropKept++;
	if (!m->dropSaid) { m->dropSaid = true; bottle_say("her own drink: the game's drop animation does not let go of her bottle (it is her own, in her hands, she started the drink a moment ago and is at the self-feeding stage); anything else she holds is still let go", baby, bottle); }
	return true;
}

#define SF_PROBE_ROWS   12
#define SF_PROBE_EVERY  30
#define SF_PROBE_MAX    600
static unsigned g_probeRows;
static void bottle_probe(void *bottle, void *baby, int handPx)
{
	BMark *m = 0; unsigned n; int toy = -1; bool hers = false; char me[40] = "?";
	if (!g_env.note) return;
	__try {
		m = bm_find(baby);
		if (!m || m->bottle != bottle) return;
		n = m->probeCalls++;
		if (g_probeRows >= SF_PROBE_MAX || (n >= SF_PROBE_ROWS && n % SF_PROBE_EVERY)) return;
		toy = ((FnTreat)vt_of(bottle)[g_env.slotToyDist])(bottle, 0, baby);
		hers = grabber_of(bottle) == baby;
		hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me));
		g_probeRows++;
		g_env.note("self_feed_bottle_probe,%s,bottle=%p,tick=%u,hand_mouth_px=%d,toy_mouth_px=%d,held_by_her=%d", me, bottle, n + 1, handPx, toy, hers ? 1 : 0);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

#define SF_REL_ROWS 240
static void rel_row(const char *kind, void *baby, BMark *m, void *bottle, int before, int after, void *holder, unsigned ra, unsigned siteRa, int a, int b, int handPx, int toyPx)
{
	char me[40] = "?"; unsigned script = 0, since = 0;
	if (!g_env.note || g_relRows >= SF_REL_ROWS) return;
	g_relRows++;
	hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me));
	if (g_env.offScript) script = *(unsigned *)((char *)baby + g_env.offScript);
	if (m && g_env.now) since = g_env.now() - m->markedAt;
	g_env.note("self_feed_bottle_release,%s,bottle=%p,kind=%s,ra=%08X,site_ra=%08X,a=%d,b=%d,held_before=%d,held_after=%d,holder=%p,script=%u,since_mark_ms=%u,detach_calls=%u,hand_mouth_px=%d,toy_mouth_px=%d",
	           me, bottle, kind, ra, siteRa, a, b, before, after, holder, script, since, m ? m->detCalls : 0u, handPx, toyPx);
}

static int __fastcall detach_probe_wrapper(void *baby, void *edx, int a, int b)
{
	unsigned ra = (unsigned)(size_t)_ReturnAddress(), site = g_relSiteRa;
	BMark *m = 0; void *bottle = 0; int before = -1, r;
	if (g_on && g_env.releaseProbe && baby) {
		__try {
			m = bm_find(baby);
			if (m) { bottle = m->bottle; m->detCalls++; before = (grabber_of(bottle) == baby) ? 1 : 0; }
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); m = 0; }
	}
	r = g_env.stockDetach ? ((FnDetach)g_env.stockDetach)(baby, edx, a, b) : 0;
	if (m) {
		__try {
			void *holder = grabber_of(bottle); int after = (holder == baby) ? 1 : 0;
			g_st.relDetach++; if (before == 1 && !after) g_st.relTook++;
			rel_row("detach", baby, bm_find(baby), bottle, before, after, holder, ra, site, a, b, -1, -1);
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	return r;
}

typedef bool (__fastcall *FnReached)(void *baby, void *edx, void *target, int flag);
static bool g_reachOff = false;
static SelfFeedReachWatch g_reachWatch = 0;
void selffeed_set_reach_watch(SelfFeedReachWatch cb) { g_reachWatch = cb; }
static bool __fastcall reached_wrapper(void *baby, void *edx, void *target, int flag)
{
	bool stock;
	if (g_on && g_env.bottleReached && !g_reachOff && baby && target) {
		bool yes = false;
		__try {
			BMark *m = bm_find(baby);
			if (m && m->bottle == target && grabber_of(target) == baby) {
				yes = true;
				g_st.reachYes++;
				if (!m->reachSaid) { m->reachSaid = true; bottle_say("reached: her bottle is in her own hands, so a walk to it ends where she is (slot 429 answered yes; the engine would have aimed at the spot she picked it up)", baby, target); }
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); yes = false; }
		if (yes) { if (g_reachWatch) g_reachWatch(baby, target, flag, true, true); return true; }
	}
	if (g_on && g_env.bottleOfferReached && g_env.bottleReached && g_env.offerNear > 0 && !g_reachOff && baby && target) {
		bool yes = false;
		__try {
			int d;
			if (is_bottle(target) && mouth_would_place(target) && cursor_holds(baby, target) && food_drive(baby) < g_env.hungryBelow) {
				d = ((FnTreat)vt_of(target)[g_env.slotToyDist])(target, 0, baby);
				yes = d >= 0 && d < g_env.offerNear;
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); yes = false; }
		if (yes) { g_st.reachOffer++; if (g_reachWatch) g_reachWatch(baby, target, flag, true, true); return true; }
	}
	g_st.reachStock++;
	if (!g_env.stockReached) return false;
	stock = ((FnReached)g_env.stockReached)(baby, edx, target, flag);
	if (g_reachWatch) g_reachWatch(baby, target, flag, stock, false);
	return stock;
}

static void bottle_flip(void *bottle, void *baby, int handPx)
{
	BMark *m; int held, toy; void *holder;
	if (!g_env.releaseProbe || !g_env.note) return;
	__try {
		m = bm_find(baby);
		if (!m || m->bottle != bottle) return;
		holder = grabber_of(bottle); held = (holder == baby) ? 1 : 0;
		if (m->heldPrev == held) return;
		toy = ((FnTreat)vt_of(bottle)[g_env.slotToyDist])(bottle, 0, baby);
		g_st.relFlips++;
		rel_row("flip", baby, m, bottle, m->heldPrev, held, holder, 0, 0, 0, 0, handPx, toy);
		m->heldPrev = held;
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

#define SF_RECT_EVERY  6
#define SF_RECT_MAX    1500
typedef const int *(__fastcall *FnRect)(void *self, void *edx);
static int rect_gap_px(const int *a, const int *b)
{
	int g = 0, d;
	d = a[0] - b[2]; if (d > g) g = d;
	d = b[0] - a[2]; if (d > g) g = d;
	d = a[1] - b[3]; if (d > g) g = d;
	d = b[1] - a[3]; if (d > g) g = d;
	return g;
}
static void bottle_rect(void *bottle, void *baby, int handPx)
{
	BMark *m; unsigned n; int br[4], ar[4]; const int *pb, *pa; char me[40] = "?";
	if (!g_env.slotGetRect || !g_env.note) return;
	__try {
		m = bm_find(baby);
		if (!m || m->bottle != bottle) return;
		n = m->rectCalls++;
		if (g_rectRows >= SF_RECT_MAX || n % SF_RECT_EVERY) return;
		pb = ((FnRect)vt_of(bottle)[g_env.slotGetRect])(bottle, 0);
		pa = ((FnRect)vt_of(baby)[g_env.slotGetRect])(baby, 0);
		if (!pb || !pa) return;
		memcpy(br, pb, sizeof(br)); memcpy(ar, pa, sizeof(ar));
		hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me));
		g_rectRows++;
		g_env.note("self_feed_bottle_rect,%s,bottle=%p,tick=%u,hand_mouth_px=%d,held_by_her=%d,bottle_rect=%d:%d:%d:%d,baby_rect=%d:%d:%d:%d,gap_px=%d",
		           me, bottle, n + 1, handPx, grabber_of(bottle) == baby ? 1 : 0, br[0], br[1], br[2], br[3], ar[0], ar[1], ar[2], ar[3], rect_gap_px(br, ar));
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

#define SF_ATT_FIRST 3
#define SF_ATT_EVERY 90
#define SF_ATT_MAX   60
#define SF_ATT_WORDS 12
static void bottle_attach(void *bottle, void *baby)
{
	BMark *m; unsigned n; char me[40] = "?", raw[SF_ATT_WORDS * 9 + 4]; int i, ball;
	if (!g_env.attachProbe || !g_env.note || !g_env.offInnerHost) return;
	__try {
		const char *b = (const char *)baby, *t = (const char *)bottle; unsigned hostBottle, hostHer, inner;
		m = bm_find(baby);
		if (!m || m->bottle != bottle) return;
		n = m->attCalls++;
		if (g_st.attachRows >= SF_ATT_MAX || (n >= SF_ATT_FIRST && n % SF_ATT_EVERY)) return;
		ball = *(const int *)(b + g_env.offAttBall);
		hostBottle = *(const unsigned *)(t + g_env.offInHost); hostHer = *(const unsigned *)(b + g_env.offInHost); inner = (unsigned)(size_t)(b + g_env.offInnerHost);
		raw[0] = 0;
		if (ball >= 0 && ball < 96 && g_env.offBalls && g_env.ballStride) {
			const unsigned *w = (const unsigned *)(b + g_env.offBalls + (unsigned)ball * g_env.ballStride); unsigned o = 0;
			for (i = 0; i < SF_ATT_WORDS; i++) o += (unsigned)_snprintf(raw + o, sizeof(raw) - o, i ? ":%08X" : "%08X", w[i]);
		}
		hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me));
		g_st.attachRows++;
		g_env.note("self_feed_bottle_attach,%s,bottle=%p,tick=%u,in_her_inner_host=%d,bottle_host=%08X,her_inner_host=%08X,her_own_host=%08X,attach_ball=%d,attach_point=%d,attach_mode=%d,bottle_znum=%d,bottle_zbias=%d,ball_words=%s",
				   me, bottle, n + 1, hostBottle == inner ? 1 : 0, hostBottle, inner, hostHer, ball, *(const int *)(b + g_env.offAttPoint), *(const int *)(b + g_env.offAttMode),
				   *(const int *)(t + g_env.offZNum), *(const int *)(t + g_env.offZBias), raw);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

typedef void (__fastcall *FnZFix)(void *self, void *edx, void *target, int mode);
typedef int  (__fastcall *FnZNow)(void *self, void *edx, int on);
static void front_clear(BMark *m, void *bottle, void *baby)
{
	if (!m || !m->frontSet || !g_env.setZFix) return;
	m->frontSet = false;
	((FnZFix)g_env.setZFix)(bottle, 0, 0, g_env.zFixFront);
	g_st.frontCleared++;
	bottle_say("her bottle's draw order is the game's own again", baby, bottle);
}
static void bottle_front(void *bottle, void *baby)
{
	BMark *m;
	if (!g_env.bottleFront || !g_env.setZFix || !g_env.setZNow) return;
	__try {
		m = bm_find(baby);
		if (!m || m->bottle != bottle) return;
		if (grabber_of(bottle) != baby) { front_clear(m, bottle, baby); return; }
		((FnZFix)g_env.setZFix)(bottle, 0, baby, g_env.zFixFront);
		((FnZNow)g_env.setZNow)(bottle, 0, 1);
		m->frontSet = true; g_st.frontTicks++;
		if (!m->frontSaid) { m->frontSaid = true; bottle_say("her own drink: her bottle is drawn in front of her while she holds it (SetZFix against her, mode 3 \"stay in front\", then SetZNow, each tick)", baby, bottle); }
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

typedef void (__fastcall *FnStackSet)(void *ballset, void *edx, void *pos, void *sprite, unsigned mode, int ball);
static bool stack_slot(void *baby, void **sprite)
{
	char *list = *(char **)((char *)baby + g_env.offBallPos + g_env.offStackList);
	if (!list) return false;
	*sprite = *(void **)(list + g_env.offStackGlobal);
	return true;
}
static bool stack_call(void *baby, void *sprite)
{
	void *set = *(void **)((char *)baby + g_env.offBallSet);
	if (!set) return false;
	((FnStackSet)g_env.stockSetStack)(set, 0, (char *)baby + g_env.offBallPos, sprite, g_env.stackMode, 0);
	return true;
}
static void stack_clear(BMark *m, void *bottle, void *baby)
{
	void *cur = 0;
	if (!m || !m->stackSet || !g_env.stockSetStack || !baby) return;
	m->stackSet = false;
	__try {
		if (stack_slot(baby, &cur) && cur == bottle && stack_call(baby, 0)) {
			g_st.stackCleared++;
			bottle_say("her bottle is out of her ball state's global stacked slot again", baby, bottle);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}
static void bottle_stack(void *bottle, void *baby)
{
	BMark *m; void *cur = 0;
	if (!g_env.bottleStack || !g_env.stockSetStack) return;
	__try {
		m = bm_find(baby);
		if (!m || m->bottle != bottle) return;
		if (grabber_of(bottle) != baby) { stack_clear(m, bottle, baby); return; }
		if (!stack_slot(baby, &cur)) { g_st.stackNoList++; return; }
		if (cur == bottle) { g_st.stackHeld++; return; }
		if (cur) { g_st.stackBusy++; return; }
		if (!stack_call(baby, bottle)) { g_st.stackNoList++; return; }
		m->stackSet = true; g_st.stackSets++;
		if (!m->stackSaid) { m->stackSaid = true; bottle_say("her own drink: her bottle is also put in her ball state's global stacked slot (EStackMode 1: drawn before her first and before her last drawable ball), so it is seen after her body while she holds it", baby, bottle); }
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

extern "C" int __fastcall selffeed_eval_bhand(void *sprite, void *baby)
{
	int r = ((FnTreat)vt_of(sprite)[g_env.slotHandDist])(sprite, 0, baby);
	bool mine = false, taken = false; int end = 0;
	if (!g_on || !g_env.bottle || !baby) return r;
	__try {
		BMark *m = bm_find(baby);
		mine = m && m->bottle == sprite;
		if (mine && m->fromHand) {
			if (cursor_holds(baby, sprite)) end = HE_BACK;
			else if (grabber_of(sprite) != baby) end = HE_LOST;
			else hand_beat(m);
			if (end) { hand_end(m, end, baby, sprite); mine = false; }
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); mine = false; }
	if (end == HE_BACK && g_env.bottleLook) hand_aim_back(baby);
	if (!mine) return r;
	taken = cursor_holds(baby, sprite);
	if (r > 100) g_st.bottleHandState++;
	bottle_probe(sprite, baby, r);
	bottle_flip(sprite, baby, r);
	bottle_rect(sprite, baby, r);
	bottle_attach(sprite, baby);
	bottle_front(sprite, baby);
	bottle_stack(sprite, baby);
	if (g_env.bottleMouth) bottle_to_mouth(sprite, baby);
	if (taken) { g_st.bottleTaken++; return r; }
	return 0;
}

extern "C" void __fastcall selffeed_eval_btorso(void *baby, void *unused, int on, void *target, int rate)
{
	BMark *m = g_env.bottleLook ? state_mark(baby) : 0;
	if (m && !cursor_holds(baby, m->bottle)) {
		g_st.aimTorso++;
		if (!m->aimSaid) { m->aimSaid = true; bottle_say("her own drink: the suckle state's aim at the cursor (torso, eyes) is replaced by the engine's own forward: she does not watch the cursor", baby, m->bottle); }
		((FnVoid0)vt_of(baby)[g_env.slotTorsoFwd])(baby, 0);
		return;
	}
	if (m) g_st.aimCursor++;
	if (g_env.drinksLying && g_env.drinksLying(baby)) {
		if (!g_st.aimLying++) bottle_say("she drinks lying: her torso is not turned to the hand (said once a run; counted after)", baby, 0);
		((FnVoid0)vt_of(baby)[g_env.slotTorsoFwd])(baby, 0);
		return;
	}
	((FnTorso)vt_of(baby)[g_env.slotTorsoTrack])(baby, 0, on, target, rate);
}

extern "C" void __fastcall selffeed_eval_blook(void *baby, void *unused, void *sprite, int flag)
{
	BMark *m = g_env.bottleLook ? state_mark(baby) : 0;
	if (m && !cursor_holds(baby, m->bottle)) {
		g_st.aimLook++;
		((FnVoid0)vt_of(baby)[g_env.slotLookFwd])(baby, 0);
		return;
	}
	((FnLookAt)vt_of(baby)[g_env.slotLookAt])(baby, 0, sprite, flag);
}

__declspec(naked) static void stub_bheld(void)
{
	__asm {
		mov  edx, [esp + 4]
		push dword ptr [esp]
		call selffeed_eval_bheld
		ret  4
	}
}

__declspec(naked) static void stub_bdist(void)
{
	__asm {
		mov  edx, [esp + 4]
		call selffeed_eval_bdist
		ret  4
	}
}
__declspec(naked) static void stub_bother(void)
{
	__asm {
		mov  edx, [esp + 4]
		call selffeed_eval_bother
		ret  4
	}
}
__declspec(naked) static void stub_bhand(void)
{
	__asm {
		mov  edx, [esp + 4]
		call selffeed_eval_bhand
		ret  4
	}
}

void *selffeed_stub_bheld(void) { return (void *)stub_bheld; }
void *selffeed_stub_bdist(void) { return (void *)stub_bdist; }
__declspec(naked) static void stub_btorso(void)
{
	__asm {
		push dword ptr [esp + 12]
		push dword ptr [esp + 12]
		push dword ptr [esp + 12]
		xor  edx, edx
		call selffeed_eval_btorso
		ret  12
	}
}
__declspec(naked) static void stub_blook(void)
{
	__asm {
		push dword ptr [esp + 8]
		push dword ptr [esp + 8]
		xor  edx, edx
		call selffeed_eval_blook
		ret  8
	}
}

void *selffeed_stub_bhand(void) { return (void *)stub_bhand; }
__declspec(naked) static void stub_balign(void)
{
	__asm {
		push dword ptr [esp + 12]
		push dword ptr [esp + 12]
		push dword ptr [esp + 12]
		xor  edx, edx
		call selffeed_eval_balign
		ret  12
	}
}
void *selffeed_stub_balign(void) { return (void *)stub_balign; }
void *selffeed_stub_btorso(void) { return (void *)stub_btorso; }
void *selffeed_stub_blook(void) { return (void *)stub_blook; }

static bool write_code(unsigned char *at, const unsigned char *bytes, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, bytes, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return true;
}

static void build(const SelfFeedSite &s, const void *stub, unsigned char *out)
{
	unsigned at = 0, rel;
	if (s.len != 6) { memcpy(out, s.stock + s.ecxOff, s.ecxLen); at = s.ecxLen; }
	rel = (unsigned)((const unsigned char *)stub - (s.at + at + 5));
	out[at] = 0xE8; memcpy(out + at + 1, &rel, 4); at += 5;
	while (at < s.len) out[at++] = 0x90;
}

static bool site_ok(const SelfFeedSite &s, const char *what, char *why, unsigned cap)
{
	if (!s.at || !s.stock) return refuse(why, cap, "the %s site is missing", what);
	if (s.len != 6 && s.len != 8 && s.len != 11) return refuse(why, cap, "the %s site is %u bytes (6, 8 and 11 are the shapes that are written)", what, s.len);
	if (s.jcc && (s.len != 6 || s.stock[0] != 0x0F || s.stock[1] != 0x85))
		return refuse(why, cap, "the %s site's stock bytes are not a `jne rel32` (%u bytes, first %02X %02X)", what, s.len, s.stock[0], s.stock[1]);
	if (!s.jcc && s.len == 6 && s.stock[0] != 0xFF) return refuse(why, cap, "the %s site's stock bytes are not a `call [reg+disp32]` (first byte %02X)", what, s.stock[0]);
	if (s.len != 6) {
		if (s.ecxLen != 3 && s.ecxLen != 6) return refuse(why, cap, "the %s site's kept `mov ecx` is %u bytes (3 and 6 are the two shapes)", what, s.ecxLen);
		if (s.ecxOff + s.ecxLen > s.len) return refuse(why, cap, "the %s site's kept `mov ecx` (%u bytes at %u) does not fit its %u bytes", what, s.ecxLen, s.ecxOff, s.len);
		if (s.ecxLen + 5 > s.len) return refuse(why, cap, "the %s site's kept `mov ecx` (%u bytes) and the call leave no room in %u bytes", what, s.ecxLen, s.len);
		if (s.stock[s.ecxOff] != 0x8B || ((s.stock[s.ecxOff + 1] >> 3) & 7) != 1)
			return refuse(why, cap, "the %s site's kept bytes %02X %02X are not a `mov ecx, r/m32`", what, s.stock[s.ecxOff], s.stock[s.ecxOff + 1]);
	}
	__try {
		if (memcmp(s.at, s.stock, s.len)) {
			char got[64]; unsigned i;
			for (i = 0; i < s.len; i++) _snprintf(got + 3 * i, 4, "%02X ", s.at[i]);
			got[3 * s.len - 1] = 0;
			return refuse(why, cap, "the %s site holds %s, not the stock bytes: something else has changed it, so Memoryz leaves it alone", what, got);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the %s site cannot be read", what); }
	return true;
}

#define SF_DP_SITES     8
#define SF_DP_FIRST     90
#define SF_DP_EVERY     40
#define SF_DP_MAX       2500
#define SF_DP_SUM       240
#define SF_DP_DUMP      3
#define SF_DP_OFF_OUTLINE_A 0x105u
#define SF_DP_OFF_OUTLINE_B 0x106u
#define SF_DP_OFF_MODE  0xD900u
static unsigned char *g_dpAt[SF_DP_SITES];
static int            g_dpKind[SF_DP_SITES];
static unsigned char  g_dpStock[SF_DP_SITES][5], g_dpNew[SF_DP_SITES][5];
static unsigned       g_dpN;
static void          *g_dpTarget1, *g_dpTarget2;
static void          *g_dpLastBottle;
static unsigned       g_dpCalls[SF_DP_SITES + 1][2];
static unsigned       g_dpMarked, g_dpSprite, g_dpBottle, g_dpToy, g_dpRows, g_dpToyRows, g_dpSeen, g_dpToySeen, g_dpDump;

static BMark *dp_mark_of_pos(const void *pos)
{
	unsigned i;
	for (i = 0; i < SF_BMARKS; i++)
		if (g_bm[i].baby && g_bm[i].bottle && (const char *)g_bm[i].baby + g_env.offBallPos == (const char *)pos) return &g_bm[i];
	return 0;
}

static unsigned dp_site_of(const void *ra)
{
	unsigned i;
	for (i = 0; i < g_dpN; i++) if ((const void *)(g_dpAt[i] + 5) == ra) return i;
	return SF_DP_SITES;
}

static void dp_row_draw(BMark *m, const unsigned *frame, void *ballz, unsigned site, int isb, unsigned n)
{
	char me[40] = "?", toy[330]; int rr[4] = { 0, 0, 0, 0 }, sr[4] = { 0, 0, 0, 0 }; const int *p; void *glob = 0;
	const unsigned char *pos = (const unsigned char *)frame[1]; void *spr = (void *)frame[2]; unsigned o = 0, k;
	toy[0] = 0;
	hexbytes((const unsigned char *)m->baby + g_env.offGuid, 16, me, sizeof(me));
	if (frame[4]) memcpy(rr, (const void *)frame[4], sizeof(rr));
	if (g_env.offStackList && g_env.offStackGlobal) stack_slot(m->baby, &glob);
	if (isb && g_env.slotGetRect) { p = ((FnRect)vt_of(spr)[g_env.slotGetRect])(spr, 0); if (p) memcpy(sr, p, sizeof(sr)); }
	if (isb && g_dpDump < SF_DP_DUMP) {
		const unsigned *w = (const unsigned *)((const char *)spr + g_env.offBallPos);
		g_dpDump++;
		o += _snprintf(toy + o, sizeof(toy) - o, ",toy_ballz=%p,toy_state=", *(void **)((const char *)spr + g_env.offBallSet));
		for (k = 0; k < 16 && o + 10 < sizeof(toy); k++) o += _snprintf(toy + o, sizeof(toy) - o, "%s%08X", k ? ":" : "", w[k]);
		toy[sizeof(toy) - 1] = 0;
	}
	g_dpRows++;
	g_env.note("self_feed_bottle_draw,%s,bottle=%p,n=%u,site=%u,ra=%08X,estack=%u,sprite=%p,is_bottle=%d,rect=%d:%d:%d:%d,port=%p,ballz=%p,mode=%u,outline=%02X:%02X,global=%p,sprite_rect=%d:%d:%d:%d%s",
	           me, m->bottle, n, site, frame[0], frame[3], spr, isb, rr[0], rr[1], rr[2], rr[3], (void *)frame[5], ballz, *(const unsigned *)((const char *)ballz + SF_DP_OFF_MODE),
	           pos[SF_DP_OFF_OUTLINE_A], pos[SF_DP_OFF_OUTLINE_B], glob, sr[0], sr[1], sr[2], sr[3], toy);
}

static void dp_row_sum(BMark *m)
{
	char me[40] = "?", s[320]; unsigned i, o = 0;
	hexbytes((const unsigned char *)m->baby + g_env.offGuid, 16, me, sizeof(me));
	s[0] = 0;
	for (i = 0; i <= SF_DP_SITES && o + 24 < sizeof(s); i++)
		if (g_dpCalls[i][0] || g_dpCalls[i][1]) o += _snprintf(s + o, sizeof(s) - o, ",%s%u=%u/%u", i == SF_DP_SITES ? "other" : "s", i == SF_DP_SITES ? 0 : i, g_dpCalls[i][0], g_dpCalls[i][1]);
	s[sizeof(s) - 1] = 0;
	g_env.note("self_feed_bottle_drawsum,%s,bottle=%p,marked_calls=%u,sprite_calls=%u,bottle_calls=%u,toy_draws=%u%s", me, m->bottle, g_dpMarked, g_dpSprite, g_dpBottle, g_dpToy, s);
}

extern "C" void __cdecl selffeed_dp_note1(const unsigned *frame, void *ballz)
{
	BMark *m; unsigned site, n; int isb;
	if (!g_dpN || !g_env.drawProbe || !g_env.note || !g_env.offBallPos) return;
	__try {
		m = dp_mark_of_pos((const void *)frame[1]);
		if (!m) return;
		if (m->bottle != g_dpLastBottle) { g_dpLastBottle = m->bottle; g_dpSeen = 0; g_dpToySeen = 0; g_dpDump = 0; }
		site = dp_site_of((const void *)frame[0]);
		isb = ((void *)frame[2] == m->bottle) ? 1 : 0;
		g_dpMarked++; g_dpCalls[site][isb]++;
		if (frame[2]) {
			g_dpSprite++; if (isb) g_dpBottle++;
			n = ++g_dpSeen;
			if (g_dpRows < SF_DP_MAX && (n <= SF_DP_FIRST || n % SF_DP_EVERY == 0)) dp_row_draw(m, frame, ballz, site, isb, n);
		}
		if (g_dpMarked % SF_DP_SUM == 0) dp_row_sum(m);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

extern "C" void __cdecl selffeed_dp_note2(const unsigned *frame, void *ballz)
{
	unsigned i, n; char me[40] = "?"; int rr[4] = { 0, 0, 0, 0 }; const char *toy;
	if (!g_dpN || !g_env.drawProbe || !g_env.note || !g_env.offBallPos) return;
	__try {
		toy = (const char *)frame[3] - g_env.offBallPos;
		for (i = 0; i < SF_BMARKS; i++) if (g_bm[i].baby && g_bm[i].bottle == (const void *)toy) break;
		if (i == SF_BMARKS) return;
		g_dpToy++; n = ++g_dpToySeen;
		if (g_dpToyRows >= SF_DP_MAX || !(n <= SF_DP_FIRST || n % SF_DP_EVERY == 0)) return;
		hexbytes((const unsigned char *)g_bm[i].baby + g_env.offGuid, 16, me, sizeof(me));
		if (frame[2]) memcpy(rr, (const void *)frame[2], sizeof(rr));
		g_dpToyRows++;
		g_env.note("self_feed_bottle_toydraw,%s,bottle=%p,n=%u,ra=%08X,port=%p,rect=%d:%d:%d:%d,ballz=%p,toy_ballz=%p", me, (const void *)toy, n, frame[0], (void *)frame[1], rr[0], rr[1], rr[2], rr[3], ballz,
		           *(void **)(toy + g_env.offBallSet));
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

typedef void (__fastcall *FnDrawStk)(void *self, void *edx, void *port, unsigned estack);
#define SF_OVER_FIRST  3
#define SF_OVER_EVERY  120
#define SF_OVER_MAX    300
#define SF_OVER_ESTACK 2u
static unsigned g_overSeen, g_overRows;

typedef int            (__fastcall *FnPortInt)(void *self, void *edx);
typedef unsigned char *(__fastcall *FnPortBits)(void *self, void *edx);
typedef void           (__fastcall *FnPortOut)(void *self, void *edx, int *out);
typedef void           (__fastcall *FnPortFill)(void *self, void *edx, const int *rect, unsigned colorref);
#define SF_MK_W      96
#define SF_MK_H      96
#define SF_MK_FIRST  8
#define SF_MK_EVERY  20
#define SF_MK_MAX    60
#define SF_MK_BAR    3
#define SF_MK_COLOR_FRAME  0x00FF00FFu
#define SF_MK_COLOR_MOUTH  0x0000FFFFu
struct MkPort { unsigned char *bits; int rowBytes, depth, bpp, ox, oy, w, h; };
static unsigned char g_mkPre[4][SF_MK_W * SF_MK_H * 4];
static unsigned      g_mkSeen, g_mkRows, g_mkFill;
static bool mk_port(void *port, MkPort *o)
{
	int pt[2] = { 0, 0 }, rc[4] = { 0, 0, 0, 0 };
	memset(o, 0, sizeof(*o));
	o->bits = ((FnPortBits)g_env.fnGetBits)(port, 0);
	o->rowBytes = ((FnPortInt)g_env.fnGetRowBytes)(port, 0);
	o->depth = ((FnPortInt)g_env.fnGetDepth)(port, 0);
	((FnPortOut)g_env.fnGetOrigin)(port, 0, pt);
	((FnPortOut)g_env.fnGetBounds)(port, 0, rc);
	o->ox = pt[0]; o->oy = pt[1]; o->w = rc[2] - rc[0]; o->h = rc[3] - rc[1];
	o->bpp = o->depth >= 8 ? o->depth / 8 : o->depth;
	if (!(o->bits && o->rowBytes > 0 && o->bpp >= 1 && o->bpp <= 4 && o->w > 0 && o->h > 0 && o->w * o->bpp <= o->rowBytes)) { o->bits = 0; return false; }
	return true;
}
static void mk_read(const MkPort *pt, int v, const int *rect, unsigned char *dst)
{
	int x, y, w = rect[2] - rect[0], h = rect[3] - rect[1];
	if (w > SF_MK_W) w = SF_MK_W; if (h > SF_MK_H) h = SF_MK_H; if (w < 0) w = 0; if (h < 0) h = 0;
	memset(dst, 0, (size_t)SF_MK_W * SF_MK_H * 4);
	for (y = 0; y < h; y++) {
		int py = rect[1] + y + ((v & 1) ? pt->oy : 0), row = (v & 2) ? pt->h - 1 - py : py;
		if (row < 0 || row >= pt->h) continue;
		for (x = 0; x < w; x++) {
			int px = rect[0] + x + ((v & 1) ? pt->ox : 0);
			if (px < 0 || px >= pt->w) continue;
			memcpy(dst + ((size_t)y * SF_MK_W + x) * 4, pt->bits + (size_t)row * pt->rowBytes + (size_t)px * pt->bpp, (size_t)pt->bpp);
		}
	}
}
static void mk_fill(void *port, int l, int t, int r, int b, unsigned color)
{
	int rc[4]; rc[0] = l; rc[1] = t; rc[2] = r; rc[3] = b;
	((FnPortFill)g_env.fnFillRect)(port, 0, rc, color);
	g_mkFill++;
}
static unsigned char mk_pat(int x, int y) { return (((x >> 2) + (y >> 2)) & 1) ? 0x00 : 0xFF; }
static unsigned mk_poke(const MkPort *pt, const int *rect)
{
	int x, y, w = rect[2] - rect[0], h = rect[3] - rect[1]; unsigned n = 0;
	if (!pt->bits) return 0;
	if (w > 400) w = 400;
	if (h > 400) h = 400;
	for (y = 0; y < h; y++) {
		int py = rect[1] + y + pt->oy, row = pt->h - 1 - py;
		if (row < 0 || row >= pt->h) continue;
		for (x = 0; x < w; x++) {
			int px = rect[0] + x + pt->ox;
			if (px < 0 || px >= pt->w) continue;
			memset(pt->bits + (size_t)row * pt->rowBytes + (size_t)px * pt->bpp, mk_pat(x, y), (size_t)pt->bpp);
			n++;
		}
	}
	return n;
}
static unsigned mk_foot(const MkPort *pt, const int *rect)
{
	int x, y, b, w = rect[2] - rect[0], h = rect[3] - rect[1]; unsigned n = 0;
	if (!pt->bits) return 0;
	if (w > 400) w = 400;
	if (h > 400) h = 400;
	for (y = 0; y < h; y++) {
		int py = rect[1] + y + pt->oy, row = pt->h - 1 - py;
		if (row < 0 || row >= pt->h) continue;
		for (x = 0; x < w; x++) {
			int px = rect[0] + x + pt->ox; const unsigned char *q; bool same = true;
			if (px < 0 || px >= pt->w) continue;
			q = pt->bits + (size_t)row * pt->rowBytes + (size_t)px * pt->bpp;
			for (b = 0; b < pt->bpp; b++) if (q[b] != mk_pat(x, y)) same = false;
			if (!same) n++;
		}
	}
	return n;
}
static bool mk_before(void *port, void *spr, int rect[4], MkPort *pt)
{
	const int *p; int v;
	if (!g_env.markerProbe || !g_env.slotGetRect) return false;
	p = ((FnRect)vt_of(spr)[g_env.slotGetRect])(spr, 0);
	if (!p) return false;
	memcpy(rect, p, 4 * sizeof(int));
	if (!mk_port(port, pt)) return false;
	for (v = 0; v < 4; v++) mk_read(pt, v, rect, g_mkPre[v]);
	return true;
}
static void mk_diff(const MkPort *pt, const int *rect, unsigned diff[4])
{
	static unsigned char post[SF_MK_W * SF_MK_H * 4]; int v;
	for (v = 0; v < 4; v++) {
		size_t i, len = (size_t)SF_MK_W * SF_MK_H * 4;
		mk_read(pt, v, rect, post);
		diff[v] = 0;
		for (i = 0; i < len; i++) if (post[i] != g_mkPre[v][i]) diff[v]++;
	}
}
static void mk_after(BMark *m, void *port, void *spr, const int rect[4], const MkPort *pt, bool sample, bool snap, const unsigned diff[4], unsigned patched, unsigned foot)
{
	unsigned n = g_mkSeen++, mouthPx = 0; char me[40] = "?"; void *screen = 0; int flag = -1;
	if (pt->bits && g_pose.valid) { int mr[4]; mr[0] = g_pose.mouth[0] - 8; mr[1] = g_pose.mouth[1] - 8; mr[2] = g_pose.mouth[0] + 8; mr[3] = g_pose.mouth[1] + 8; mouthPx = mk_poke(pt, mr); }
	if (g_env.cellScreenPort) screen = *g_env.cellScreenPort;
	flag = *((const unsigned char *)port + 4);
	if (sample && g_env.note && g_mkRows < SF_MK_MAX) {
		hexbytes((const unsigned char *)m->baby + g_env.offGuid, 16, me, sizeof(me));
		g_mkRows++;
		g_env.note("self_feed_bottle_pixels,%s,bottle=%p,n=%u,port=%p,screen_port=%p,same=%d,flag4=%d,snap=%d,depth=%d,rowbytes=%d,bits=%p,origin=%d:%d,size=%d:%d,topdown=%d,rect=%d:%d:%d:%d,diff=%u:%u:%u:%u,mouth=%d:%d,mouth_valid=%d,patched=%u,foot=%u,area=%d,mouthpx=%u",
		           me, spr, n + 1, port, screen, port == screen ? 1 : 0, flag, snap ? 1 : 0, snap ? pt->depth : 0, snap ? pt->rowBytes : 0, snap ? (void *)pt->bits : (void *)0, snap ? pt->ox : 0, snap ? pt->oy : 0, snap ? pt->w : 0, snap ? pt->h : 0,
		           g_env.fnIsTopDown ? (int)(((int (__cdecl *)(void))g_env.fnIsTopDown)() & 0xFF) : -1, rect[0], rect[1], rect[2], rect[3], diff[0], diff[1], diff[2], diff[3], g_pose.mouth[0], g_pose.mouth[1], g_pose.valid ? 1 : 0, patched, foot, (rect[2] - rect[0]) * (rect[3] - rect[1]), mouthPx);
	}
	mk_fill(port, rect[0], rect[1], rect[2], rect[1] + SF_MK_BAR, SF_MK_COLOR_FRAME);
	mk_fill(port, rect[0], rect[3] - SF_MK_BAR, rect[2], rect[3], SF_MK_COLOR_FRAME);
	mk_fill(port, rect[0], rect[1], rect[0] + SF_MK_BAR, rect[3], SF_MK_COLOR_FRAME);
	mk_fill(port, rect[2] - SF_MK_BAR, rect[1], rect[2], rect[3], SF_MK_COLOR_FRAME);
	if (g_pose.valid) mk_fill(port, g_pose.mouth[0] - 8, g_pose.mouth[1] - 8, g_pose.mouth[0] + 8, g_pose.mouth[1] + 8, SF_MK_COLOR_MOUTH);
}

static unsigned g_overToySeen;
static void over_toy(const unsigned *frame)
{
	void *baby = (char *)frame[1] - g_env.offBallPos, *toy = g_env.overToy ? g_env.overToy(baby) : 0;
	if (!toy || grabber_of(toy) != baby) return;
	((FnDrawStk)vt_of(toy)[g_env.slotDrawStacked])(toy, 0, (void *)frame[5], SF_OVER_ESTACK);
	g_st.overToys++;
	if (g_env.note && g_overRows < SF_OVER_MAX && (g_overToySeen < SF_OVER_FIRST || g_overToySeen % SF_OVER_EVERY == 0)) {
		char me[40] = "?";
		hexbytes((const unsigned char *)baby + g_env.offGuid, 16, me, sizeof(me));
		g_overRows++;
		g_env.note("held_toy_over,%s,toy=%p,n=%u", me, toy, g_overToySeen + 1);
	}
	g_overToySeen++;
}

extern "C" void __cdecl selffeed_dp_over(const unsigned *frame, void *ballz)
{
	BMark *m; void *spr; int rect[4] = { 0, 0, 0, 0 }; MkPort pt; bool snap = false, sample = false; (void)ballz;
	memset(&pt, 0, sizeof(pt));
	if (!g_dpN || !g_env.bottleOver || !g_env.slotDrawStacked || frame[2]) return;
	__try {
		m = dp_mark_of_pos((const void *)frame[1]);
		if (!m || !m->stackSet || !g_env.now || (int)(m->until - g_env.now()) <= 0) { over_toy(frame); return; }
		spr = m->bottle;
		if (grabber_of(spr) != m->baby) { g_st.overNotHeld++; return; }
		sample = g_env.markerProbe && g_mkRows < SF_MK_MAX && (g_mkSeen < SF_MK_FIRST || g_mkSeen % SF_MK_EVERY == 0);
		if (sample) { __try { snap = mk_before((void *)frame[5], spr, rect, &pt); } __except (EXCEPTION_EXECUTE_HANDLER) { snap = false; g_st.overFaults++; fault(); } }
		((FnDrawStk)vt_of(spr)[g_env.slotDrawStacked])(spr, 0, (void *)frame[5], SF_OVER_ESTACK);
		g_st.overDraws++;
		if (g_env.markerProbe && g_env.slotGetRect) {
			__try {
				unsigned diff[4] = { 0, 0, 0, 0 }, patched = 0, foot = 0; bool portOk = snap;
				if (!snap) { const int *p = ((FnRect)vt_of(spr)[g_env.slotGetRect])(spr, 0); if (p) memcpy(rect, p, sizeof(rect)); else rect[0] = rect[1] = rect[2] = rect[3] = 0; }
				if (rect[2] > rect[0] && rect[3] > rect[1]) {
					if (snap) mk_diff(&pt, rect, diff); else portOk = mk_port((void *)frame[5], &pt);
					if (portOk) {
						patched = mk_poke(&pt, rect);
						((FnDrawStk)vt_of(spr)[g_env.slotDrawStacked])(spr, 0, (void *)frame[5], SF_OVER_ESTACK);
						foot = mk_foot(&pt, rect);
					}
					mk_after(m, (void *)frame[5], spr, rect, &pt, sample, snap, diff, patched, foot);
				}
			} __except (EXCEPTION_EXECUTE_HANDLER) { g_st.overFaults++; fault(); }
		}
		if (g_env.note && g_overRows < SF_OVER_MAX && (g_overSeen < SF_OVER_FIRST || g_overSeen % SF_OVER_EVERY == 0)) {
			char me[40] = "?";
			hexbytes((const unsigned char *)m->baby + g_env.offGuid, 16, me, sizeof(me));
			g_overRows++;
			g_env.note("self_feed_bottle_over,%s,bottle=%p,n=%u,port=%p,rect=%d:%d:%d:%d", me, spr, g_overSeen + 1, (void *)frame[5],
			           frame[4] ? ((const int *)frame[4])[0] : 0, frame[4] ? ((const int *)frame[4])[1] : 0, frame[4] ? ((const int *)frame[4])[2] : 0, frame[4] ? ((const int *)frame[4])[3] : 0);
		}
		g_overSeen++;
	} __except (EXCEPTION_EXECUTE_HANDLER) { g_st.overFaults++; fault(); }
}

__declspec(naked) static void stub_dp1(void)
{
	__asm {
		pushfd
		pushad
		lea  eax, [esp + 36]
		push ecx
		push eax
		call selffeed_dp_note1
		add  esp, 8
		popad
		popfd
		jmp  dword ptr [g_dpTarget1]
	}
}
__declspec(naked) static void stub_dp2(void)
{
	__asm {
		pushfd
		pushad
		lea  eax, [esp + 36]
		push ecx
		push eax
		call selffeed_dp_note2
		add  esp, 8
		popad
		popfd
		jmp  dword ptr [g_dpTarget2]
	}
}
__declspec(naked) static void stub_dp3(void)
{
	__asm {
		push ebp
		mov  ebp, esp
		push ecx
		lea  eax, [ebp + 4]
		push dword ptr [ebp - 4]
		push eax
		call selffeed_dp_note1
		add  esp, 8
		push dword ptr [ebp + 18h]
		push dword ptr [ebp + 14h]
		push dword ptr [ebp + 10h]
		push dword ptr [ebp + 0Ch]
		push dword ptr [ebp + 8]
		mov  ecx, [ebp - 4]
		call dword ptr [g_dpTarget1]
		push eax
		lea  edx, [ebp + 4]
		push dword ptr [ebp - 4]
		push edx
		call selffeed_dp_over
		add  esp, 8
		pop  eax
		mov  esp, ebp
		pop  ebp
		ret  14h
	}
}
void *selffeed_stub_dp1(void) { return (void *)stub_dp1; }
void *selffeed_stub_dp2(void) { return (void *)stub_dp2; }
void *selffeed_stub_dp3(void) { return (void *)stub_dp3; }
bool selffeed_over_live(void) { unsigned i; if (!g_installed || !g_on || !g_env.bottleOver) return false; for (i = 0; i < g_dpN; i++) if (g_dpKind[i] == 3) return true; return false; }
void selffeed_over_disable(void) { g_env.bottleOver = false; }
bool selffeed_over_wanted(void) { return g_installed && g_on && g_env.bottleOver; }
bool selffeed_marker_on(void) { return g_installed && g_on && g_env.bottleOver && g_env.markerProbe; }

void selffeed_drawprobe_remove(void)
{
	unsigned i;
	for (i = 0; i < g_dpN; i++)
		if (!memcmp(g_dpAt[i], g_dpNew[i], 5)) write_code(g_dpAt[i], g_dpStock[i], 5);
	g_dpN = 0; g_dpTarget1 = g_dpTarget2 = 0; g_dpLastBottle = 0; g_overSeen = g_overRows = g_overToySeen = 0; g_mkSeen = g_mkRows = g_mkFill = 0;
	memset(g_dpCalls, 0, sizeof(g_dpCalls)); memset(g_dpKind, 0, sizeof(g_dpKind));
	g_dpMarked = g_dpSprite = g_dpBottle = g_dpToy = g_dpRows = g_dpToyRows = g_dpSeen = g_dpToySeen = g_dpDump = 0;
}

void selffeed_drawprobe_stats(unsigned *marked, unsigned *sprite, unsigned *bottle, unsigned *toy, unsigned *rows)
{
	if (marked) *marked = g_dpMarked;
	if (sprite) *sprite = g_dpSprite;
	if (bottle) *bottle = g_dpBottle;
	if (toy) *toy = g_dpToy;
	if (rows) *rows = g_dpRows + g_dpToyRows;
}

bool selffeed_drawprobe_install(const SelfFeedDrawSite *sites, unsigned n, char *why, unsigned cap)
{
	unsigned i, j; void *t1 = 0, *t2 = 0; unsigned char cur[5]; int rel;
	if (g_dpN) return refuse(why, cap, "the draw probe is already installed");
	if (!sites || !n || n > SF_DP_SITES) return refuse(why, cap, "%u sites given (1 to %u are written)", n, (unsigned)SF_DP_SITES);
	if (!g_env.drawProbe && !g_env.bottleOver) return refuse(why, cap, "neither the draw probe's rows nor the bottle drawn over her body is on");
	if (!g_installed || !g_on || !g_env.bottle || !g_env.note || !g_env.now || !g_env.offBallPos || !g_env.offBallSet || !g_env.offGuid)
		return refuse(why, cap, "the bottle part of self-feeding is not live, or the trace, the clock, the GUID offset or the ball-set offsets are missing");
	for (i = 0; i < n; i++) {
		unsigned char *at = (unsigned char *)sites[i].at; void **tp;
		if (!at || !sites[i].target || (sites[i].kind < 1 || sites[i].kind > 3)) return refuse(why, cap, "draw site %u is not given in full", i);
		tp = sites[i].kind == 2 ? &t2 : &t1;
		if (*tp && *tp != sites[i].target) return refuse(why, cap, "draw site %u does not call the function the other kind-%d sites call", i, sites[i].kind == 2 ? 2 : 1);
		*tp = sites[i].target;
		__try { memcpy(cur, at, 5); } __except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "draw site %u (%p) cannot be read", i, at); }
		if (cur[0] != 0xE8) return refuse(why, cap, "draw site %u (%p) holds %02X %02X %02X %02X %02X, not a `call rel32`: something else has changed it, so Memoryz leaves it alone", i, at, cur[0], cur[1], cur[2], cur[3], cur[4]);
		memcpy(&rel, cur + 1, 4);
		if (at + 5 + rel != (unsigned char *)sites[i].target) return refuse(why, cap, "draw site %u (%p) calls %p, not %p", i, at, at + 5 + rel, sites[i].target);
		memcpy(g_dpStock[i], cur, 5);
		g_dpNew[i][0] = 0xE8;
		rel = (int)((const unsigned char *)(sites[i].kind == 1 ? (void *)stub_dp1 : sites[i].kind == 2 ? (void *)stub_dp2 : (void *)stub_dp3) - (at + 5));
		memcpy(g_dpNew[i] + 1, &rel, 4);
	}
	g_dpTarget1 = t1; g_dpTarget2 = t2;
	for (i = 0; i < n; i++) { g_dpAt[i] = (unsigned char *)sites[i].at; g_dpKind[i] = sites[i].kind; }
	g_dpN = n;
	for (i = 0; i < n; i++) {
		if (write_code(g_dpAt[i], g_dpNew[i], 5) && !memcmp(g_dpAt[i], g_dpNew[i], 5)) continue;
		for (j = 0; j <= i; j++) if (!memcmp(g_dpAt[j], g_dpNew[j], 5)) write_code(g_dpAt[j], g_dpStock[j], 5);
		g_dpN = 0; g_dpTarget1 = g_dpTarget2 = 0;
		return refuse(why, cap, "draw site %u (%p) would not take the stub (the write or the read-back failed); the ones written were put back", i, g_dpAt[i]);
	}
	memset(g_dpCalls, 0, sizeof(g_dpCalls)); g_overSeen = g_overRows = 0;
	g_dpMarked = g_dpSprite = g_dpBottle = g_dpToy = g_dpRows = g_dpToyRows = g_dpSeen = g_dpToySeen = g_dpDump = 0; g_dpLastBottle = 0;
	return true;
}

bool selffeed_install(const SelfFeedEnv &env, char *why, unsigned cap)
{
	unsigned i; const void *stubs[SF_MAXSITES]; unsigned char stock[SF_MAXSITES][16];
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.eat && !env.treat && !env.bottle) return refuse(why, cap, "neither part nor the bottle is on");
	if (!env.babyVtable || !env.log) return refuse(why, cap, "no BabySprite table or no log");
	if (!env.slotGetAdj || !env.slotGrabbing || !env.slotClearFood || !env.slotGetStage || !env.slotTreat || !env.slotDetach || !env.slotDelete)
		return refuse(why, cap, "a vtable slot number is missing");
	if (!env.offStateTarget || !env.offGuid) return refuse(why, cap, "an offset is missing");
	if (env.skill < 0 || env.skill > 3 || env.minStage < 0 || env.minStage > 9) return refuse(why, cap, "skill %d or stage %d is not one the game has", env.skill, env.minStage);
	if (env.treat && !env.eat) return refuse(why, cap, "the treat part needs the eat part (a baby who counts a spoon as food must be able to eat it)");
	if (env.chair && !env.eat) return refuse(why, cap, "the chair part needs the eat part (the high chair's own eating is the same eating)");
	if (env.dip) {
		if (!env.eat) return refuse(why, cap, "the dip part needs the eat part (a spoon she loads must be one she can eat)");
		if (env.dipStage < env.minStage || env.dipStage > 9) return refuse(why, cap, "dip stage %d is below the eat stage %d or not a stage (a spoon she loads must be one she can eat)", env.dipStage, env.minStage);
		if (!env.slotHolding || !env.slotDist || !env.slotBio || !env.slotContIs || !env.slotContGrab || !env.slotSetFood || !env.slotGetFood || !env.conceptSlot)
			return refuse(why, cap, "a vtable slot number the dip needs is missing");
		if (!env.offScript || !env.offHeldUp || !env.offContUsed || !env.offContMax || !env.offTex || !env.offTexInt) return refuse(why, cap, "an offset the dip needs is missing");
		if (env.gateHeldEbp >= 0 || env.gateBabyEbp >= 0) return refuse(why, cap, "the gate's frame offsets (%d, %d) are not locals", env.gateHeldEbp, env.gateBabyEbp);
		if (env.kindContainer <= 0 || env.flavorAdj < 0) return refuse(why, cap, "a kind or adjective the dip needs is missing");
	}
	if (env.hungerRule && (env.treat || env.chair || env.dip)) {
		if (!env.slotFavorite || !env.slotBio) return refuse(why, cap, "a vtable slot number the hungry-or-favorite rule needs is missing");
		if (env.hungryBelow <= 0 || env.hungryBelow > 100) return refuse(why, cap, "hungry-below %d is not a drive", env.hungryBelow);
		if (env.dip && (env.gateChairEbp >= 0 || !env.offTray[0] || !env.offTray[1] || !env.offTray[2])) return refuse(why, cap, "the tray offsets or the chair's frame local the rule needs for the dip are missing");
	}
	if (env.census && (!env.now || !env.slotHolding || !env.offGuid)) return refuse(why, cap, "the census needs a clock, the holding slot and the GUID offset");
	if ((env.stockClearFood != 0) != (env.stockSetFood != 0)) return refuse(why, cap, "the class test of a spoon needs both the engine's ClearFood and SetFood (one was given)");
	if ((env.stockClearFood || env.stockSetFood) && (!env.slotSetFood || !env.slotClearFood)) return refuse(why, cap, "the class test of a spoon needs the ClearFood and SetFood slot numbers");
	if (env.stockContIs && !env.slotContIs) return refuse(why, cap, "the class test of a food container needs its slot number");
	if (env.trip) {
		if (!env.slotGetStage || !env.slotBio || !env.slotContIs || !env.slotContGrab || !env.slotSetFood || !env.slotGetFood || !env.conceptSlot || !env.slotGrabbing || !env.slotClearFood)
			return refuse(why, cap, "a vtable slot number the trip needs is missing");
		if (!env.offContUsed || !env.offContMax || !env.offTex || !env.offTexInt || env.flavorAdj < 0) return refuse(why, cap, "an offset the trip needs is missing");
		if (env.tripGraspStage < 0 || env.tripGraspStage > 9 || env.tripWalkStage < 0 || env.tripWalkStage > 9 || env.tripSkillWalk < 0 || env.tripSkillWalk > 3 || env.tripSkillWalk == env.skill)
			return refuse(why, cap, "the trip's stages (grasp %d, walking %d) or its walking skill %d are not ones the game has", env.tripGraspStage, env.tripWalkStage, env.tripSkillWalk);
		if (env.hungryBelow <= 0 || env.hungryBelow > 100) return refuse(why, cap, "the trip needs hungry-below (%d) to be a drive", env.hungryBelow);
		if (env.kindContainer <= 0 && !env.stockContIs) return refuse(why, cap, "the trip needs the engine's container test or the container's Toyz kind");
	}
	if (env.bottle) {
		if (!env.now) return refuse(why, cap, "the bottle needs the clock (a mark runs out)");
		if (!env.slotHeldCursor || !env.slotToyDist || !env.slotHandDist || !env.slotMilkAttach || !env.slotMilkHold || !env.slotGrabbing || !env.slotBio || !env.slotDetach)
			return refuse(why, cap, "a vtable slot number the bottle needs is missing");
		if (!env.stockMilkAttach || !env.stockMilkHold) return refuse(why, cap, "the bottle's class test needs the engine's Sprite_Milk::GetFreeBallToAttachTo and GetHoldPoint");
		if (env.hungryBelow <= 0 || env.hungryBelow > 100) return refuse(why, cap, "the bottle needs hungry-below (%d) to be a drive", env.hungryBelow);
		if (!env.slotBabyState) return refuse(why, cap, "the bottle needs the slot of a baby's current state");
		if (!site_ok(env.bottleOther, "suckle plan: another baby suckles", why, cap) || !site_ok(env.bottleHeldPlan, "suckle plan: held by the cursor", why, cap) || !site_ok(env.bottleDistPlan, "suckle plan: toy distance to the mouth", why, cap) ||
		    !site_ok(env.bottleHandState, "suckle state: hand distance to the mouth", why, cap) || !site_ok(env.bottleHeldState, "suckle state: held by the cursor", why, cap)) return false;
	}
	if ((env.bottleLook || env.bottleMouth || env.bottleKeep || env.bottleKeepDrop) && !env.bottle) return refuse(why, cap, "her own drink needs the bottle");
	if (env.bottleKeep) {
		if (!env.slotGrabbing || !env.slotGetStage || !env.slotDetach || !env.stockMilkAttach || !env.stockMilkHold) return refuse(why, cap, "a slot or the class test keeping her bottle needs is missing");
		if (env.keepSkill < 0 || env.keepSkill > 3 || env.keepStage < 0 || env.keepStage > 9) return refuse(why, cap, "the keep's skill %d or stage %d is not one the game has", env.keepSkill, env.keepStage);
		if (env.planTokenEbp < 8 || env.planTokenEbp > 0x7F || (env.planTokenEbp & 3) || !env.planTargetOff || env.planTargetOff > 0xFFF || (env.planTargetOff & 3))
			return refuse(why, cap, "the plan frame's token (ebp+%X) or the sprite's offset (%X) is not an argument slot and a field", env.planTokenEbp, env.planTargetOff);
		if (!site_ok(env.bottlePlanDetach, "suckle plan: step 0 DetachSprites", why, cap)) return false;
	}
	if (env.bottleKeepDrop) {
		if (!env.bottleKeep) return refuse(why, cap, "keeping her bottle through the drop animation is the keep's own rule: it needs the keep");
		if (env.dropCtrlCue3Ebp >= 0 || env.dropCtrlAbortEbp >= 0 || (env.dropCtrlCue3Ebp & 3) || (env.dropCtrlAbortEbp & 3) || env.dropCtrlCue3Ebp < -0x200 || env.dropCtrlAbortEbp < -0x200)
			return refuse(why, cap, "the drop state's control sprite locals (ebp%d, ebp%d) are not word-aligned locals", env.dropCtrlCue3Ebp, env.dropCtrlAbortEbp);
		if (!env.offDropTarget || env.offDropTarget > 0xFFFF || (env.offDropTarget & 3)) return refuse(why, cap, "the drop target's offset (%X) is not a field", env.offDropTarget);
		if (!env.keepDropMs || env.keepDropMs > 600000u) return refuse(why, cap, "the drop keep's time after the mark (%u ms) is 0 or over ten minutes", env.keepDropMs);
		if (!site_ok(env.dropCue3Detach, "drop animation: cue 3 DetachSprites", why, cap) || !site_ok(env.dropAbortDetach, "drop animation: abort path DetachSprites", why, cap)) return false;
	}
	if (env.bottleLook) {
		if (!env.slotTorsoTrack || !env.slotLookAt || !env.slotTorsoFwd || !env.slotLookFwd || !env.slotHeldCursor || !env.offStateTarget)
			return refuse(why, cap, "a vtable slot number her own drink's look needs is missing");
		if (!site_ok(env.bottleTorso, "suckle state: torso aim at the cursor", why, cap) || !site_ok(env.bottleLookAt, "suckle state: look at the cursor", why, cap)) return false;
	}
	if (env.bottleMouth && (!env.slotAlignHeld || !env.slotPutMouth || !env.slotToyDist || !env.slotGrabbing || !env.slotHeldCursor || !env.offAlignPoints))
		return refuse(why, cap, "a vtable slot number or offset her own drink's mouth part needs is missing");
	if (env.bottleMouth && (!env.stockAlignHeld || !env.stockPutMouth))
		return refuse(why, cap, "her own drink's mouth part needs the engine's own AlignHeldToyToChrz and PutToyInMouth to know a stock table by");
	if (env.bottlePose && (!env.bottleTug || !env.stockAlign || !env.stockBallPt || !env.slotAlign || !env.slotGetRect || !env.offBallSet || !env.offBallPos || env.handBallA < 0 || env.handBallB < 0))
		return refuse(why, cap, "her bottle's pose needs the tug, the engine's AlignToPoints and point-from-ball helper, the aligner's slot, the rectangle slot, her ball-set offsets and her two hand balls");
	if (env.bottlePose && !site_ok(env.bottleAlign, "tug: the aligner call", why, cap)) return false;
	if (env.bottleTug && (!env.bottleMouth || !env.stockTug || !env.cursorCell || !env.slotTug || !env.offGrabber || !env.offTugger || !env.slotToyDist))
		return refuse(why, cap, "her own drink's tug needs the mouth part, the engine's own RunUpdateTugging, the cursor cell, its slot and the two toy offsets");
	if (env.handover || env.handOffer) {
		if (!env.bottle || !env.bottleMouth) return refuse(why, cap, "the hand-over needs the bottle and her own drink's mouth part (a bottle she takes must be put at her mouth)");
		if (!env.slotAttach || !env.slotMapBall || !env.slotHolding || !env.slotGrabbing || !env.slotGetStage || !env.slotBio || !env.slotHeldCursor || !env.slotToyDist || !env.offStateTarget || !env.offTwoHands || env.offTwoHands > 0xFFFF)
			return refuse(why, cap, "a vtable slot number or offset the hand-over needs is missing");
		if (env.handUBall < 0 || env.handUBall > 0x7F || env.handUBallTwo < 0 || env.handUBallTwo > 0x7F || env.handUBall == env.handUBallTwo) return refuse(why, cap, "the hand-over's two UBalls (%d, %d) are not two of the engine's", env.handUBall, env.handUBallTwo);
		if (env.holdGrasp < 0 || env.holdGrasp > 9) return refuse(why, cap, "the hand-over's grasp stage %d is not one the game has", env.holdGrasp);
		if (env.handSkill < 0 || env.handSkill > 3 || env.handStage < 0 || env.handStage > 9) return refuse(why, cap, "the hand-over's skill %d or stage %d is not one the game has", env.handSkill, env.handStage);
		if (env.handLeaseMs < 500 || env.handLeaseMs > 10000) return refuse(why, cap, "the hand-over's lease (%u ms) is not 500..10000", env.handLeaseMs);
		if (env.bottleLook && (!env.cursorCell || !env.slotTorsoTrack || !env.slotLookAt || !env.slotTorsoFwd || !env.slotLookFwd)) return refuse(why, cap, "the hand-over's aims need the cursor cell and the four aim slots");
	}
	if (env.handover) {
		if (env.handWitnessMs < 100 || env.handWitnessMs > 10000) return refuse(why, cap, "the hand-over's witness age (%u ms) is not 100..10000", env.handWitnessMs);
		if (env.fullDrive < 0 || env.fullDrive > 8 || env.fullAbove < 1 || env.fullAbove > 100) return refuse(why, cap, "the hand-over's full line (drive %d above %d) is not the state's", env.fullDrive, env.fullAbove);
		if (env.handTugger && (!env.fnGetTugging || !env.fnSetTugging || !env.fnGetMode || !env.fnSetMode || env.modeSuckle <= 0)) return refuse(why, cap, "the hand-over's tugger needs ToySprite3D's four accessors and the suckle mode");
	}
	if (env.handOffer) {
		if (!env.cursorCell || !env.fnCursorNeutral || !env.cellTheirCursor || env.offerNear <= 0 || env.hungryBelow <= 0 || env.hungryBelow > 100) return refuse(why, cap, "taking the bottle from the cursor needs the cursor cell, XCursor's neutral and its cell, the plan's mouth line and hungry-below");
	}
	if (env.sit) {
		if (!env.eat || !env.slotPushScript || !env.offNextPose || !env.fnToPose || !env.slotHolding || !env.chairEatScript || env.floorBite <= 0 || env.sitPose <= 0 || env.sitLast < env.sitFirst) return refuse(why, cap, "sitting down to eat needs the spoon, PushScript's slot, her pose and the two bites");
		if (!site_ok(env.lift, "eat state: the bite's script", why, cap)) return false;
	}
	if (env.dock && (!env.sit || !env.fastList || !env.dockNow || !env.fnDrift || !env.fnAim || !env.fnAimRate || !env.fnZFix || !env.slotDrawPoint || !env.slotBallPoint || !env.slotDockBall || !env.offStateNow || !env.offFudger || !env.offNoAim ||
	                 !env.offSlideTo || !env.offSlideBall || !env.offSlideFrom || !env.offSlideStep || !env.offSlideSteps || !env.offSlidePart || !env.offZNow || !env.offZTarget || !env.offStill || env.dockSteps <= 0 || env.dockSpread < 0 ||
	                 env.stateEat <= 0 || env.stateHeld <= 0 || env.stateEat == env.stateHeld || env.chewTimes < 0 || env.chewTimes > 10 || (env.chewTimes && env.chewScript <= 0)))
		return refuse(why, cap, "docking at the bowl needs the sitting bite, the room's list, the clock, the slide and the turn");
	if (env.swallow && (!env.trip || !env.slotSwallow || !env.slotChewing || !env.offMouth)) return refuse(why, cap, "swallowing first needs the trip, the game's two calls and what she chews");
	if (env.traySpoon && (!env.dip || !env.fnLinkSet || !env.offTargetLink || !env.slotBio || !env.offTray[0] || !env.offTray[1] || !env.offTray[2] || !env.gateChairEbp)) return refuse(why, cap, "the spoon on the tray needs the dip, the tray and the link's setter");
	if (env.chair && !env.chairEatScript) return refuse(why, cap, "the chair's eat script is missing");
	if (env.chair && (!env.slotHolding || !env.offScript)) return refuse(why, cap, "a slot or offset the chair part needs is missing");
	if (env.eat) {
		if (!site_ok(env.planAdj, "plan Edible read", why, cap) || !site_ok(env.stateAdj, "state Edible read", why, cap) ||
		    !site_ok(env.detach, "state DetachSprites", why, cap) || !site_ok(env.del, "state SetShouldIBeDeleted", why, cap)) return false;
	}
	if (env.treat && !site_ok(env.treatCall, "Eat goal treat test", why, cap)) return false;
	if (env.chair) {
		if (!site_ok(env.chairAdj, "high chair Edible read", why, cap) || !site_ok(env.chairDetach, "high chair DetachSprites", why, cap) ||
		    !site_ok(env.chairDel, "high chair SetShouldIBeDeleted", why, cap)) return false;
	}
	if (env.dip) {
		if (!site_ok(env.dipGate, "high chair tray-pick gate", why, cap) || !site_ok(env.dipDist, "blob distance gate", why, cap)) return false;
	}
	g_env = env;
	if (!g_env.bottle || !g_env.slotGrabbing) g_env.bottleHeldOnly = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_sites, 0, sizeof(g_sites)); g_nsites = 0; g_logged = 0;
	g_forceSet = false; g_cenLogged = g_cenReadLogged = g_cenTreatLogged = g_cenHeldLogged = 0; g_cenGateLogged = g_cenDistLogged = g_gateSig = g_distSig = 0; g_cenN = 0; memset(g_cen, 0, sizeof(g_cen));
	g_gateResume = 0;
	memset(g_sit, 0, sizeof(g_sit)); memset(g_dock, 0, sizeof(g_dock)); memset(g_bm, 0, sizeof(g_bm)); memset(g_hw, 0, sizeof(g_hw)); g_bottleLogged = 0; g_planReached = 0; g_relRows = 0; g_relSiteRa = 0; g_rectRows = 0; g_tugRows = 0; g_ballRows = 0; g_alignFor = 0; memset(&g_pose, 0, sizeof(g_pose));
	if (g_env.releaseProbe && (!g_env.bottle || !g_env.stockDetach || !g_env.note || !g_env.slotGrabbing || !g_env.now)) g_env.releaseProbe = false;
	if (g_env.bottleReached && (!g_env.bottle || !g_env.stockReached || !g_env.slotGrabbing || !g_env.now)) g_env.bottleReached = false;
	g_reachOff = false;
	if (g_env.bottleStack && (!g_env.bottle || !g_env.stockSetStack || !g_env.slotGrabbing || !g_env.offBallSet || !g_env.offBallPos || !g_env.offStackList || !g_env.offStackGlobal || !g_env.stackMode)) g_env.bottleStack = false;
	if (g_env.bottleOver && (!g_env.bottleStack || !g_env.slotDrawStacked || !g_env.slotGrabbing || !g_env.offBallPos || !g_env.now)) g_env.bottleOver = false;
	if (g_env.markerProbe && (!g_env.bottleOver || !g_env.slotGetRect || !g_env.fnFillRect || !g_env.fnGetBits || !g_env.fnGetRowBytes || !g_env.fnGetDepth || !g_env.fnGetOrigin || !g_env.fnGetBounds)) g_env.markerProbe = false;
	if (g_env.bottleFront && (!g_env.bottle || !g_env.setZFix || !g_env.setZNow || !g_env.slotGrabbing || !g_env.zFixFront)) g_env.bottleFront = false;
	if (g_env.dip) {
		int rel; memcpy(&rel, g_env.dipGate.stock + 2, 4);
		g_gateResume = (void *)(g_env.dipGate.at + 6 + rel);
	}
	if (g_env.eat) {
		g_sites[g_nsites] = &g_env.planAdj;  stubs[g_nsites++] = (const void *)stub_adj;
		g_sites[g_nsites] = &g_env.stateAdj; stubs[g_nsites++] = (const void *)stub_adj;
		g_sites[g_nsites] = &g_env.detach;   stubs[g_nsites++] = (const void *)stub_detach;
		g_sites[g_nsites] = &g_env.del;      stubs[g_nsites++] = (const void *)stub_delete;
	}
	if (g_env.sit) { g_sites[g_nsites] = &g_env.lift; stubs[g_nsites++] = (const void *)stub_lift; }
	if (g_env.treat) { g_sites[g_nsites] = &g_env.treatCall; stubs[g_nsites++] = (const void *)stub_treat; }
	if (g_env.chair) {
		g_sites[g_nsites] = &g_env.chairAdj;    stubs[g_nsites++] = (const void *)stub_adj;
		g_sites[g_nsites] = &g_env.chairDetach; stubs[g_nsites++] = (const void *)stub_detach;
		g_sites[g_nsites] = &g_env.chairDel;    stubs[g_nsites++] = (const void *)stub_delete;
	}
	if (g_env.dip) {
		g_sites[g_nsites] = &g_env.dipGate; stubs[g_nsites++] = (const void *)stub_gate;
		g_sites[g_nsites] = &g_env.dipDist; stubs[g_nsites++] = (const void *)stub_dist;
	}
	if (g_env.bottle) {
		g_sites[g_nsites] = &g_env.bottleHeldPlan;  stubs[g_nsites++] = (const void *)stub_bheld;
		g_sites[g_nsites] = &g_env.bottleDistPlan;  stubs[g_nsites++] = (const void *)stub_bdist;
		g_sites[g_nsites] = &g_env.bottleOther;     stubs[g_nsites++] = (const void *)stub_bother;
		g_sites[g_nsites] = &g_env.bottleHandState; stubs[g_nsites++] = (const void *)stub_bhand;
		g_sites[g_nsites] = &g_env.bottleHeldState; stubs[g_nsites++] = (const void *)stub_bheld;
		if (g_env.bottleLook) {
			g_sites[g_nsites] = &g_env.bottleTorso;  stubs[g_nsites++] = (const void *)stub_btorso;
			g_sites[g_nsites] = &g_env.bottleLookAt; stubs[g_nsites++] = (const void *)stub_blook;
		}
		if (g_env.bottlePose) { g_sites[g_nsites] = &g_env.bottleAlign; stubs[g_nsites++] = (const void *)stub_balign; }
		if (g_env.bottleKeep) { g_sites[g_nsites] = &g_env.bottlePlanDetach; stubs[g_nsites++] = (const void *)stub_detach; }
		if (g_env.bottleKeepDrop) {
			g_sites[g_nsites] = &g_env.dropCue3Detach;  stubs[g_nsites++] = (const void *)stub_detach;
			g_sites[g_nsites] = &g_env.dropAbortDetach; stubs[g_nsites++] = (const void *)stub_detach;
		}
	}
	g_on = true;
	for (i = 0; i < g_nsites; i++) {
		memcpy(stock[i], g_sites[i]->stock, g_sites[i]->len);
		build(*g_sites[i], stubs[i], g_new[i]);
		if (!write_code(g_sites[i]->at, g_new[i], g_sites[i]->len)) {
			unsigned j, total = g_nsites; DWORD err = GetLastError();
			for (j = 0; j < i; j++) write_code(g_sites[j]->at, stock[j], g_sites[j]->len);
			g_on = false; g_nsites = 0;
			return refuse(why, cap, "could not write site %u of %u (%lu); the ones before it were put back", i + 1, total, err);
		}
	}
	g_installed = true;
	return true;
}

bool selffeed_holds(char *why, unsigned cap)
{
	unsigned i;
	if (!g_installed) return refuse(why, cap, "self feed is not installed");
	for (i = 0; i < g_nsites; i++) {
		__try { if (memcmp(g_sites[i]->at, g_new[i], g_sites[i]->len)) return refuse(why, cap, "the site at %p no longer holds Memoryz's call: something else has written it", g_sites[i]->at); }
		__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the site at %p cannot be read", g_sites[i]->at); }
	}
	return true;
}

bool selffeed_live(void) { return g_installed && g_on; }
void selffeed_stats(SelfFeedStats *out) { *out = g_st; }

void selffeed_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap, "self feed %s (spoon eat %s from stage %d, treat %s, high chair %s, dip %s from stage %d): the eat plan took a loaded spoon for food %u time(s), the state %u, the chair %u; the Eat goal's treat test said yes %u; "
	          "kept the spoon in her hand %u (chair %u), emptied it instead of deleting %u (%u other deletes forwarded); %u below the stage; "
	          "dip: the tray pick ran for an empty spoon on %u frame(s) (%u frames held back: full), spoon loaded %u, blob suppressed with nothing loaded %u; "
	          "hungry-or-favorite %s: left alone because she was neither: treat %u, chair %u, tray pick %u frame(s), dip %u; "
	          "bottle %s: %u bottle(s) marked for a baby, the engine's 'held by the cursor' answered yes for her %u time(s) at the plan and %u at the state, her mouth distance answered 0 %u (plan) and %u (state), %u let go; %u faults",
	          g_installed && g_on ? "ON" : "off", g_env.eat ? "on" : "off", g_env.minStage, g_env.treat ? "on" : "off", g_env.chair ? "on" : "off", g_env.dip ? "on" : "off", g_env.dipStage,
	          g_st.adjPlan, g_st.adjState, g_st.adjChair, g_st.treat, g_st.detachKept, g_st.chairDetachKept, g_st.deleteCleared, g_st.deleteStock, g_st.stageRefused,
	          g_st.gateLifted, g_st.gateFull, g_st.dips, g_st.blobHeld,
	          g_env.hungerRule ? "on" : "off", g_st.notFavorite, g_st.chairNotWanted, g_st.gateNotWanted, g_st.dipDeclined,
	          g_env.bottle ? "on" : "off", g_st.bottleMarks, g_st.bottleHeldPlan, g_st.bottleHeldState, g_st.bottleDistPlan, g_st.bottleHandState, g_st.bottleReleased, g_st.faults);
	out[cap - 1] = 0;
}

void selffeed_own_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap, "her own drink: look %s, mouth %s: the state's aim at the cursor replaced %u time(s) for the torso and %u for head and eyes (%u left to the engine because the cursor held the bottle), %u time(s) kept straight as she drank lying; "
	          "her bottle put at her mouth %u time(s) (%u px from her mouth at most before a put, %u at most after; %u times it was more than %d away at the next tick, i.e. something moved it back); "
	          "not put: not held by her %u, align-to-points byte set %u, held by the cursor %u, table not the engine's %u; "
	          "kept in her hands (the suckle plan's first step): %s, kept %u time(s) (the engine named something else she holds %u times); let go as stock: no mark %u, the plan was given another sprite %u, not a bottle %u, not in her hands %u, below the stage %u; "
          "kept through the game's drop animation: %s, kept %u time(s); let go as stock: no mark %u, another thing %u, not a bottle %u, not in her hands %u, below the stage %u, too long after the mark %u, onto a target %u",
	          g_env.bottleLook ? "on" : "off", g_env.bottleMouth ? "on" : "off", g_st.aimTorso, g_st.aimLook, g_st.aimCursor, g_st.aimLying,
	          g_st.mouthAligned, (unsigned)g_st.mouthBeforeMax, (unsigned)g_st.mouthAfterMax, g_st.mouthDrift, SF_MOUTH_NEAR,
	          g_st.mouthNotHers, g_st.mouthPoints, g_st.mouthCursor, g_st.mouthOverridden,
	          g_env.bottleKeep ? "on" : "off", g_st.planKept, g_st.planHeldDiffers, g_st.planNoMark, g_st.planOtherTarget, g_st.planNotBottle, g_st.planNotHers, g_st.planStage,
	          g_env.bottleKeepDrop ? "on" : "off", g_st.dropKept, g_st.dropNoMark, g_st.dropOther, g_st.dropNotBottle, g_st.dropNotHers, g_st.dropStage, g_st.dropLate, g_st.dropTarget);
	out[cap - 1] = 0;
}

void selffeed_handover_summary(char *out, unsigned cap)
{
	char ra[400], rb[400]; unsigned i, na = 0, nb = 0;
	if (!cap) return;
	ra[0] = rb[0] = 0;
	for (i = 0; i < SF_HW_N; i++) {
		if (g_st.handRefused[i])  { int w = _snprintf(ra + na, sizeof(ra) - na - 1, "%s%s %u", na ? ", " : "", HW_NAME[i], g_st.handRefused[i]);  if (w > 0) na += (unsigned)w; }
		if (g_st.offerRefused[i]) { int w = _snprintf(rb + nb, sizeof(rb) - nb - 1, "%s%s %u", nb ? ", " : "", HW_NAME[i], g_st.offerRefused[i]); if (w > 0) nb += (unsigned)w; }
		if (na >= sizeof(ra) - 1) na = sizeof(ra) - 1;
		if (nb >= sizeof(rb) - 1) nb = sizeof(rb) - 1;
	}
	ra[sizeof(ra) - 1] = rb[sizeof(rb) - 1] = 0;
	_snprintf(out, cap, "her hand-over: after a release %s, from the cursor %s: the cursor let go and she took it %u time(s) (releases seen and not taken: %s); she took it from the cursor %u time(s) (plan questions not taken: %s); "
	          "second hand %u, tugger set %u, attach mode set %u, aimed forward %u, the cursor's neutral %u; the cursor took it back %u (aimed at it again %u), she lost it %u; her drink ended and it was let go %u, no longer hers %u; "
	          "the longest gap between two suckle ticks %u ms (lease %u ms)",
	          g_env.handover ? "ON" : "off", g_env.handOffer ? "ON" : "off", g_st.handTakes, na ? ra : "none", g_st.offerTakes, nb ? rb : "none",
	          g_st.handSecond, g_st.handTuggerWrites, g_st.handModeWrites, g_st.handAimNeutral, g_st.handCursorNeutral, g_st.handBack, g_st.handAimBack, g_st.handLost, g_st.handLetGo, g_st.handGone,
	          g_st.handGapMaxMs, g_env.handLeaseMs);
	out[cap - 1] = 0;
}

void selffeed_census_summary(char *out, unsigned cap)
{
	if (!cap) return;
	_snprintf(out, cap, "self feed census %s: reads of a loaded thing at the plan %u, state %u, chair %u (not taken: not a spoon %u, a spoon nobody holds %u, a spoon held by a non-baby %u); "
			"the Eat goal's treat test (engine said no) %u times, of a loaded spoon %u (lying %u, hers %u, someone else's %u); the tray pick saw her hold something %u time(s), a spoon %u, her own empty spoon %u; "
			"babies looked at %u time(s): holding anything %u, a spoon %u (loaded %u; GetGrabbing was her %u, was not her %u); rule waived by the test force %u time(s)",
			g_env.census ? "ON" : "off", g_st.readLoaded[0], g_st.readLoaded[1], g_st.readLoaded[2], g_st.readNotSpoon, g_st.readLying, g_st.readHeldOther,
			g_st.treatAsked, g_st.treatSpoon, g_st.treatSpoonLying, g_st.treatSpoonHeld, g_st.treatSpoonOther, g_st.gateHeld, g_st.gateSpoon, g_st.gateOwnEmpty,
			g_st.cenLooks, g_st.cenHolding, g_st.cenSpoon, g_st.cenLoaded, g_st.cenGrabIsHer, g_st.cenGrabNotHer, g_st.forcedUses);
	out[cap - 1] = 0;
}

void selffeed_tick(void *baby)
{
	CenRec *r = 0; unsigned i, now, sig = 0; bool first = false;
	dock_tick(baby);
	hand_reap(baby);
	if (!g_installed || !g_on || !g_env.census || !g_env.now || !baby) return;
	now = g_env.now();
	for (i = 0; i < g_cenN; i++) if (g_cen[i].baby == baby) { r = &g_cen[i]; break; }
	if (!r) { if (g_cenN >= SF_CEN_BABIES) return; r = &g_cen[g_cenN++]; r->baby = baby; r->last = 0; r->sig = 0; first = true; }
	if (!first && now - r->last < SF_CEN_MS) return;
	r->last = now ? now : 1u;
	__try {
		void *h = holding_of(baby);
		g_st.cenLooks++;
		if (first) cen_line(baby, &g_cenLogged, SF_CEN_LOG_CAP, "first look: grasp stage %d (self-feeding from %d), food drive %d (hungry below %d)", stage_val(baby), g_env.minStage, g_env.slotBio ? food_drive(baby) : -1, g_env.hungryBelow);
		if (!h) { if (r->spoon) cen_line(baby, &g_cenLogged, SF_CEN_LOG_CAP, "she put the spoon down (she holds nothing now)"); r->spoon = false; r->sig = 1; return; }
		{
			int kind = adj_of(h, g_env.kindAdj), edible = adj_of(h, g_env.edibleAdj); void *g = grabber_of(h); char t[120];
			bool spoon = is_spoon(h), loaded = spoon && edible == g_env.edibleLoaded;
			g_st.cenHolding++;
			if (spoon) { g_st.cenSpoon++; if (loaded) g_st.cenLoaded++; if (g == baby) g_st.cenGrabIsHer++; else g_st.cenGrabNotHer++; }
			sig = 0x10000000u ^ (unsigned)(size_t)h ^ ((unsigned)kind << 20) ^ ((unsigned)(edible & 0xFF) << 12) ^ (g == baby ? 0x1u : 0u) ^ (g ? 0x2u : 0u);
			if (sig == r->sig) return;
			r->sig = sig; r->spoon = spoon;
			holder_text(g, baby, t, sizeof(t));
			if (spoon)
				cen_line(baby, &g_cenLogged, SF_CEN_LOG_CAP, "she holds a %s spoon (Toyz kind %d, Edible %d); GetGrabbing of it says %s; her grasp stage %d (self-feeding from %d), food drive %d (hungry below %d), favorite %d",
					loaded ? "LOADED" : "empty", kind, edible, t, stage_val(baby), g_env.minStage, g_env.slotBio ? food_drive(baby) : -1, g_env.hungryBelow, g_env.slotFavorite ? (is_favorite(baby, h) ? 1 : 0) : -1);
			else
				cen_line(baby, &g_cenHeldLogged, SF_CEN_HELD_CAP, "she holds something that is not a spoon (Toyz kind %d, Edible %d); GetGrabbing of it says %s", kind, edible, t);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

int selffeed_kind_of(void *s)
{
	if (!g_installed || !g_on || !s) return SFT_NONE;
	__try {
		if (g_env.bottle && is_bottle(s)) return SFT_BOTTLE;
		if (!g_env.trip) return SFT_NONE;
		if (is_spoon(s)) return spoon_is_loaded(s) ? SFT_SPOON_LOADED : SFT_SPOON_EMPTY;
		if (container_with_food(s)) return SFT_BOWL;
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return SFT_NONE;
}

bool selffeed_is_food_thing(void *s)
{
	if (!g_installed || !s) return false;
	__try { return is_spoon(s) || container_class(s) || is_bottle(s); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_unheld(void *s)
{
	if (!g_installed || !g_on || (!g_env.trip && !g_env.bottle) || !s) return false;
	__try { return grabber_of(s) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_trip_ok(void *baby)
{
	if (!g_installed || !g_on || !g_env.trip || !baby) return false;
	__try {
		if (!is_baby(baby)) return false;
		if (((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.skill) < g_env.tripGraspStage) return false;
		if (((FnStage)vt_of(baby)[g_env.slotGetStage])(baby, 0, g_env.tripSkillWalk) < g_env.tripWalkStage) return false;
		if (forced()) { g_st.forcedUses++; return true; }
		return food_drive(baby) < g_env.hungryBelow;
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_dip_into(void *baby, void *spoon, void *bowl)
{
	if (!g_installed || !g_on || !g_env.trip || !baby || !spoon || !bowl) return false;
	__try {
		if (!is_baby(baby) || !is_spoon(spoon) || spoon_is_loaded(spoon) || grabber_of(spoon) != baby || !container_with_food(bowl) || baby_full(baby)) { g_st.tripDipRefused++; return false; }
		swallow_first(baby); dip_load(spoon, bowl);
		g_st.tripDips++;
		say("she took a spoon to a bowl of food and dipped it: the spoon is loaded", baby, spoon);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_spoon_ok(void *baby)
{
	if (!g_installed || !g_on || !g_env.trip || !g_env.slotBio || !baby) return false;
	__try {
		if (!is_baby(baby) || !stage_at(baby, g_env.dipStage)) return false;
		if (forced()) { g_st.forcedUses++; return true; }
		return is_hungry(baby);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_spoon_offered(void *spoon)
{
	if (!g_installed || !g_on || !g_env.trip || !g_env.handOffer || !spoon) return false;
	__try { void *cur = g_env.cursorCell ? *g_env.cursorCell : 0; return cur && is_spoon(spoon) && !spoon_is_loaded(spoon) && grabber_of(spoon) == cur; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_spoon_take(void *baby, void *spoon)
{
	int ball = -1, ball2 = -1; void *xc = 0; bool taken = false;
	if (!baby || !selffeed_spoon_offered(spoon)) return false;
	__try { taken = is_baby(baby) && hand_attach(baby, spoon, g_env.tailOffer, &ball, &ball2); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); taken = false; }
	if (!taken) { g_st.spoonRefused++; return false; }
	g_st.spoonTakes++;
	__try { xc = *g_env.cellTheirCursor; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); xc = 0; }
	if (xc) { ((FnNeutral)g_env.fnCursorNeutral)(xc, 0, g_env.cursorNeutralType); g_st.handCursorNeutral++; }
	say("she took the spoon held out to her", baby, spoon);
	return true;
}

void *selffeed_chair_bowl(void *baby, void **seat)
{
	unsigned i;
	*seat = 0;
	if (!g_installed || !g_on || !g_env.dip || !g_env.offSeat || !baby) return 0;
	__try {
		void *s = *(void **)((char *)baby + g_env.offSeat);
		if (!s || adj_of(s, g_env.kindAdj) != g_env.kindHighChair) return 0;
		*seat = s;
		for (i = 0; i < 3; i++) { void *p = *(void **)((char *)s + g_env.offTray[i]); if (p && container_with_food(p)) return p; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return 0;
}

void selffeed_sit(void *baby, bool on)
{
	unsigned i, at = SF_SITS;
	for (i = 0; i < SF_SITS; i++) { if (g_sit[i] == baby) g_sit[i] = 0; if (!g_sit[i] && at == SF_SITS) at = i; }
	if (on && baby && at < SF_SITS) g_sit[at] = baby;
}

void selffeed_dock(void *baby, void *bowl)
{
	Dock *d; unsigned i, now;
	if (!g_installed || !g_on || !g_env.dock || !baby) return;
	__try {
		d = dock_of(baby);
		if (d && d->bowl == bowl) return;
		if (d) dock_end(d);
		if (!bowl) return;
		now = g_env.dockNow();
		for (i = 0; i < SF_SITS && g_dock[i].baby && now - g_dock[i].seen < 60000u; i++) { }
		if (i == SF_SITS) return;
		memset(&g_dock[i], 0, sizeof(g_dock[i])); g_dock[i].baby = baby; g_dock[i].bowl = bowl; g_dock[i].seen = now;
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

bool selffeed_let_go(void *baby)
{
	if (!g_installed || !g_on || !g_env.slotDetach || !baby) return false;
	__try { ((FnDetach)vt_of(baby)[g_env.slotDetach])(baby, 0, -1, 0x29A); g_st.letGo++; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_bottle_ok(void *baby)
{
	if (!g_installed || !g_on || !g_env.bottle || !baby) return false;
	__try {
		if (!is_baby(baby)) return false;
		if (forced()) { g_st.forcedUses++; return true; }
		return food_drive(baby) < g_env.hungryBelow;
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_bottle_mark(void *baby, void *bottle, unsigned untilMs)
{
	unsigned i, now; BMark *at = 0;
	if (!g_installed || !g_on || !g_env.bottle || !baby || !bottle) return false;
	now = g_env.now();
	for (i = 0; i < SF_BMARKS && !at; i++) if (g_bm[i].baby == baby) at = &g_bm[i];
	if (!at) at = bm_room(now);
	if (!at) return false;
	bm_fill(at, baby, bottle, untilMs, now);
	g_st.bottleMarks++;
	bottle_say("marked: the stock suckle plan will be answered for this bottle", baby, bottle);
	return true;
}

void selffeed_bottle_clear(void *baby)
{
	unsigned i;
	for (i = 0; i < SF_BMARKS; i++) if (g_bm[i].baby == baby) {
		__try { stack_clear(&g_bm[i], g_bm[i].bottle, baby); front_clear(&g_bm[i], g_bm[i].bottle, baby); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
		g_bm[i].baby = 0; g_bm[i].bottle = 0;
	}
}

bool selffeed_bottle_marked(void *baby, void *bottle)
{
	if (!g_installed || !g_on || !g_env.bottle) return false;
	return bm_is(baby, bottle);
}

bool selffeed_bottle_handed(void *baby, void *bottle)
{
	BMark *m;
	if (!g_installed || !g_on || !g_env.bottle || !baby || !bottle) return false;
	m = bm_find(baby);
	return m && m->bottle == bottle && m->fromHand;
}

int selffeed_bottle_offered(void *baby, void *bottle)
{
	int d = -1;
	if (!g_installed || !g_on || !g_env.bottle || !baby || !bottle) return -1;
	__try {
		if (is_baby(baby) && is_bottle(bottle) && mouth_would_place(bottle) && cursor_holds(baby, bottle)) d = ((FnTreat)vt_of(bottle)[g_env.slotToyDist])(bottle, 0, baby);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); d = -1; }
	return d;
}

bool selffeed_bottle_release(void *baby, void *bottle)
{
	if (!g_installed || !g_on || !g_env.bottle || !baby || !bottle) return false;
	__try {
		if (is_bottle(bottle) && grabber_of(bottle) == baby) {
			{ BMark *sm = bm_find(baby); if (sm && sm->bottle == bottle) stack_clear(sm, bottle, baby); }
			if (g_env.bottleFront) { BMark *fm = bm_find(baby); if (fm && fm->bottle == bottle) front_clear(fm, bottle, baby); }
			g_relSiteRa = 1;
			((FnDetach)vt_of(baby)[g_env.slotDetach])(baby, 0, SF_DETACH_ALL, SF_DETACH_FLAGS);
			g_relSiteRa = 0;
			g_st.bottleReleased++;
			bottle_say("she is done: the bottle she held is let go", baby, bottle);
			return true;
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return false;
}

bool selffeed_front_live(void) { return g_installed && g_on && g_env.bottleFront; }
bool selffeed_stack_live(void) { return g_installed && g_on && g_env.bottleStack && g_env.stockSetStack != 0; }
void selffeed_stack_disable(void) { g_env.bottleStack = false; g_env.stockSetStack = 0; }
void selffeed_front_disable(void) { g_env.bottleFront = false; }
bool selffeed_probe_ready(void) { return g_installed && g_on && g_env.bottle && g_env.releaseProbe && g_env.stockDetach != 0; }
void *selffeed_probe_detach_wrapper(void) { return (void *)detach_probe_wrapper; }
bool selffeed_reached_ready(void) { return g_installed && g_on && g_env.bottle && g_env.bottleReached && !g_reachOff; }
void *selffeed_reached_wrapper(void) { return (void *)reached_wrapper; }
void selffeed_reached_disable(void) { g_reachOff = true; }

bool selffeed_force(unsigned untilMs, unsigned nowMs)
{
	if (!g_installed || !g_on || !g_env.now) return false;
	g_forceFrom = nowMs; g_forceUntil = untilMs; g_forceSet = true;
	if (g_env.log) g_env.log("self feed: TEST FORCE on -- the hungry-or-favorite rule is waived for %u ms (the eat plan and state still take only a spoon a baby holds)", (unsigned)(untilMs - nowMs));
	return true;
}

bool selffeed_forced(void) { return g_installed && g_on && forced(); }

bool selffeed_remove(void)
{
	unsigned i; bool all = true;
	if (!g_installed) return false;
	if (g_env.dock) { __try { for (i = 0; i < SF_SITS; i++) if (g_dock[i].baby) dock_end(&g_dock[i]); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
	selffeed_drawprobe_remove();
	for (i = 0; i < g_nsites; i++) {
		if (memcmp(g_sites[i]->at, g_new[i], g_sites[i]->len)) { all = false; continue; }
		if (!write_code(g_sites[i]->at, g_sites[i]->stock, g_sites[i]->len)) all = false;
	}
	g_installed = false; g_on = false; g_nsites = 0; g_forceSet = false; g_cenN = 0; memset(g_bm, 0, sizeof(g_bm)); memset(g_hw, 0, sizeof(g_hw));
	memset(g_sites, 0, sizeof(g_sites));
	memset(&g_st, 0, sizeof(g_st));
	return all;
}
