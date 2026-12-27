#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "patch.h"
#include "dirt.h"

#pragma intrinsic(_ReturnAddress)

typedef void        (__fastcall *FnOne)(void *self, void *edx, void *arg);
typedef int         (__fastcall *FnInt0)(void *self, void *edx);
typedef int         (__fastcall *FnInt1)(void *self, void *edx, int a);
typedef void       *(__fastcall *FnPtr0)(void *self, void *edx);
typedef void       *(__fastcall *FnPtr1)(void *self, void *edx, void *a);
typedef const int  *(__fastcall *FnRect)(void *self, void *edx);
typedef int         (__fastcall *FnGetBio)(void *self, void *edx, void *s, int which);
typedef void        (__fastcall *FnSetBio)(void *self, void *edx, void *s, int which, int value);
typedef void        (__fastcall *FnCry)(void *self, void *edx, int stage, int concept);
typedef void        (__fastcall *FnSoothe)(void *self, void *edx, int by);

struct Rec {
	void         *baby;
	unsigned char guid[16];
	bool          used;
	unsigned      lastMs;
	unsigned      dirtySinceMs;
	int           lastRaw;
	unsigned      accDiaper, accOutdoor, accScrub, sickMs;
	unsigned long long accAround;
	unsigned      lastFightMs;
	unsigned      fightSeq;
	void         *lastHit;
	void         *lastBlob;
	bool          grabSeen;
	int           grabX, grabY;
	bool          cryOurs;
	unsigned      cryWaitMs;
	bool          crySeen;
};

struct Src { void *area; int x, y; char kind; bool fresh; };

static DirtEnv   g_env;
static DirtStats g_st;
static bool      g_installed = false, g_on = false, g_enabled = true;
static bool      g_chewOn = false, g_bathOn = false, g_unhookOn = false;
static void     *g_origChew = NULL, *g_origBath = NULL;
static SlotPatch g_slots[2];
static unsigned  g_nslots = 0;
static BytePatch g_patch[DIRT_MAX_UNHOOK];
static unsigned  g_npatch = 0;
static Rec       g_rec[DIRT_MAX_BABIES];
static unsigned  g_evict = 0;
static Src       g_src[DIRT_MAX_SOURCES];
static unsigned  g_nsrc = 0;
static void     *g_prevStain[DIRT_MAX_SOURCES];
static unsigned  g_nprevStain = 0;
static void     *g_prevArea[16];
static unsigned  g_nprevArea = 0;
static unsigned  g_censusSeq = 0, g_censusMs = 0;
static bool      g_faultLogged = false;

static const char *SOURCE_NAMES[DS_N] = { "diaper", "eat", "fight", "outdoor", "around", "bath", "change", "scrub" };

const char *dirt_source_name(int s) { return s >= 0 && s < DS_N ? SOURCE_NAMES[s] : "?"; }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned clock_ms(void) { return g_env.now ? g_env.now() : (unsigned)GetTickCount(); }
static void **vt_of(void *s) { return *(void ***)s; }

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void fault(const char *where)
{
	g_st.faults++;
	if (!g_faultLogged && g_env.log) { g_env.log("dirtiness: a fault in %s (counted; after %u the tick stops for the session)", where, DIRT_MAX_FAULTS); g_faultLogged = true; }
	if (g_st.faults >= DIRT_MAX_FAULTS && g_on) {
		g_on = false;
		if (g_env.log) g_env.log("dirtiness: %u faults: the tick and the bite and bath counts are off for the rest of the session (the game's own functions still run)", g_st.faults);
	}
}

static void label(void *baby, char *out, unsigned cap)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid;
	_snprintf(out, cap, "%02X%02X%02X%02X", g[0], g[1], g[2], g[3]);
	out[cap - 1] = 0;
}

static Rec *rec(void *baby, bool make)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid;
	unsigned i, freeAt = DIRT_MAX_BABIES;
	for (i = 0; i < DIRT_MAX_BABIES; i++) {
		if (!g_rec[i].used) { if (freeAt == DIRT_MAX_BABIES) freeAt = i; continue; }
		if (g_rec[i].baby == baby) {
			if (memcmp(g_rec[i].guid, g, 16) == 0) return &g_rec[i];
			g_rec[i].used = false;
			if (freeAt == DIRT_MAX_BABIES) freeAt = i;
		}
	}
	if (!make) return NULL;
	if (freeAt == DIRT_MAX_BABIES) { freeAt = g_evict; g_evict = (g_evict + 1) % DIRT_MAX_BABIES; }
	memset(&g_rec[freeAt], 0, sizeof(Rec));
	g_rec[freeAt].used = true; g_rec[freeAt].baby = baby; memcpy(g_rec[freeAt].guid, g, 16); g_rec[freeAt].lastRaw = -1;
	g_st.babies++;
	return &g_rec[freeAt];
}

static int get_bio(void *baby, int which) { return ((FnGetBio)vt_of(baby)[g_env.slotGetBio])(baby, 0, baby, which); }
static void set_bio(void *baby, int which, int v) { ((FnSetBio)vt_of(baby)[g_env.slotSetBio])(baby, 0, baby, which, v); }
static int diaper_seen(void *s) { return ((FnInt0)vt_of(s)[g_env.slotDiaper])(s, 0); }
static int diaper_raw(void *baby) { return ((FnInt0)g_env.diaperRaw)(baby, 0); }
static int kind_of(void *s) { return ((FnInt1)vt_of(s)[g_env.slotAdj])(s, 0, g_env.adjKind); }
static bool asleep(void *baby) { return (((FnInt0)vt_of(baby)[g_env.slotAsleep])(baby, 0) & 0xFF) != 0; }
static void *holding(void *baby) { return ((FnPtr1)vt_of(baby)[g_env.slotHolding])(baby, 0, baby); }
static void *area_of(void *s) { return ((FnPtr0)g_env.fnInHostArea)(s, 0); }
static void *inside_of(void *s) { return ((FnPtr0)g_env.fnInHostAlpo)(s, 0); }
static bool indoor(void *area) { return (((FnInt0)vt_of(area)[g_env.areaSlotIndoor])(area, 0) & 0xFF) != 0; }
static const int *rect_of(void *s) { return ((FnRect)vt_of(s)[g_env.slotRect])(s, 0); }
static void center_of(void *s, int *x, int *y) { const int *r = rect_of(s); *x = (r[0] + r[2]) / 2; *y = (r[1] + r[3]) / 2; }

static int  cry_stage(void *baby) { return *(int *)((char *)baby + g_env.offCryStage); }

static bool near_px(int ax, int ay, int bx, int by, int px)
{
	long long dx = ax - bx, dy = ay - by;
	return dx * dx + dy * dy <= (long long)px * px;
}

static void move(void *baby, int source, int delta)
{
	int before, after;
	if (!delta) return;
	before = get_bio(baby, g_env.bioDirt);
	after = clampi(before + delta, 0, 100);
	if (after != before) set_bio(baby, g_env.bioDirt, after);
	g_st.events[source]++; g_st.amount[source] += after - before;
	if (g_env.note) {
		char me[16];
		label(baby, me, sizeof(me));
		g_env.note("dirt,%s,source=%s,asked=%d,before=%d,after=%d", me, SOURCE_NAMES[source], delta, before, after);
	}
}

static void per(void *baby, int source, unsigned *acc, unsigned dt, unsigned perMs, int amount)
{
	*acc += dt;
	while (*acc >= perMs) { *acc -= perMs; move(baby, source, amount); }
}

static void fight_hit(void *baby, Rec *r, unsigned now, const char *by)
{
	bool counted = !r->lastFightMs || (unsigned)(now - r->lastFightMs) >= (unsigned)g_env.fightGapS * 1000u;
	if (g_env.note) { char me[16]; label(baby, me, sizeof(me)); g_env.note("dirt_hit,%s,by=%s,counted=%d", me, by, counted ? 1 : 0); }
	if (!counted) return;
	r->lastFightMs = now ? now : 1;
	move(baby, DS_FIGHT, g_env.fightPerHit);
}

static int route_of(const void *ret)
{
	unsigned i;
	for (i = 0; i < g_env.nRoutes; i++) if (g_env.routes[i].ret == ret) return (int)i;
	return -1;
}

static void bite(void *baby, void *blob, const void *ret)
{
	int r = route_of(ret), kind = -1;
	void *src = NULL;
	Rec *rc;
	if (r >= 0 && g_env.routes[r].how == DIRT_ROUTE_NONE) return;
	if (!blob) return;
	if (!(*(void ***)baby == g_env.babyVtable)) return;
	rc = rec(baby, true);
	if (!rc) return;
	g_st.bites++;
	if (rc->lastBlob == blob) { g_st.bitesRepeat++; return; }
	rc->lastBlob = blob;
	if (r < 0) { g_st.bitesNoRoute++; src = holding(baby); }
	else if (g_env.routes[r].how == DIRT_ROUTE_FIELD) src = *(void **)((char *)baby + g_env.routes[r].off);
	else src = holding(baby);
	if (src) kind = kind_of(src); else g_st.bitesNoSource++;
	if (kind == g_env.kindCookie || kind == g_env.kindBottle || kind == g_env.kindJuice) {
		g_st.bitesClean++;
		if (g_env.note) { char me[16]; label(baby, me, sizeof(me)); g_env.note("dirt_bite,%s,route=%s,kind=%d,messy=0", me, r >= 0 ? g_env.routes[r].name : "unknown", kind); }
		return;
	}
	g_st.bitesMessy++;
	if (g_env.note) { char me[16]; label(baby, me, sizeof(me)); g_env.note("dirt_bite,%s,route=%s,kind=%d,messy=1", me, r >= 0 ? g_env.routes[r].name : "unknown", kind); }
	move(baby, DS_EAT, g_env.eatPerBite);
}

void dirt_bite(void *baby, void *blob, const void *ret)
{
	if (!g_on || !g_enabled || !g_env.eat || !baby) return;
	__try { bite(baby, blob, ret); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("the bite"); }
}

static void __fastcall chew_wrapper(void *self, void *edx, void *blob)
{
	const void *ret = _ReturnAddress();
	(void)edx;
	dirt_bite(self, blob, ret);
	((FnOne)g_origChew)(self, 0, blob);
}

void dirt_bath(void *baby)
{
	if (!g_on || !g_enabled || !g_env.bath || !baby) return;
	__try {
		if (*(void ***)baby == g_env.babyVtable) { g_st.baths++; move(baby, DS_BATH, -g_env.bathAmount); }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("the bath"); }
}

static void tell_washed(void *baby, int how, unsigned ms)
{
	if (!g_on || !g_env.washed || !baby) return;
	__try { if (*(void ***)baby == g_env.babyVtable) g_env.washed(baby, how, ms); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("telling the food splats of a wash"); }
}

static void __fastcall bath_wrapper(void *self, void *edx, void *tub)
{
	(void)edx;
	((FnOne)g_origBath)(self, 0, tub);
	dirt_bath(self);
	tell_washed(self, DS_BATH, 0);
}

static bool seen_area(void *a, void **set, unsigned n) { unsigned i; for (i = 0; i < n; i++) if (set[i] == a) return true; return false; }

static void census_body(void)
{
	const char *vec = (const char *)g_env.fastList;
	void **data, *areas[16], *stains[DIRT_MAX_SOURCES];
	unsigned nareas = 0, nstains = 0, i;
	int n;
	g_nsrc = 0;
	g_censusSeq++; g_st.censuses++;
	data = *(void ***)(vec + 0); n = *(int *)(vec + 4);
	if (!data || n <= 0) { g_nprevStain = 0; g_nprevArea = 0; return; }
	for (i = 0; i < (unsigned)n; i++) {
		void *s = data[i], *vt, *a;
		char k = 0;
		if (!s) continue;
		vt = *(void **)s;
		if (vt == (void *)g_env.babyVtable) {
			a = area_of(s);
			if (a && !seen_area(a, areas, nareas) && nareas < 16) areas[nareas++] = a;
			continue;
		} else if (vt == g_env.stainVt) {
			k = 'S'; g_st.stains++;
		} else if (vt == g_env.diaperVt) {
			if (*((unsigned char *)s - g_env.diaperSpriteAt + g_env.offDiaperDirty)) { k = 'D'; g_st.looseDirty++; }
		}
		if (!k) continue;
		if (inside_of(s)) continue;
		a = area_of(s);
		if (!a) continue;
		if (g_nsrc >= DIRT_MAX_SOURCES) { g_st.sourcesDropped++; continue; }
		g_src[g_nsrc].area = a; g_src[g_nsrc].kind = k; g_src[g_nsrc].fresh = false;
		center_of(s, &g_src[g_nsrc].x, &g_src[g_nsrc].y);
		if (k == 'S') {
			unsigned j; bool old = false;
			if (nstains < DIRT_MAX_SOURCES) stains[nstains++] = s;
			for (j = 0; j < g_nprevStain; j++) if (g_prevStain[j] == s) { old = true; break; }
			if (!old && seen_area(a, g_prevArea, g_nprevArea)) { g_src[g_nsrc].fresh = true; g_st.newStains++; }
		}
		g_nsrc++;
	}
	memcpy(g_prevStain, stains, nstains * sizeof(void *)); g_nprevStain = nstains;
	memcpy(g_prevArea, areas, nareas * sizeof(void *)); g_nprevArea = nareas;
}

void dirt_census(void)
{
	if (!g_on) return;
	__try { census_body(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_nsrc = 0; fault("the census"); }
	g_censusMs = clock_ms();
}

unsigned dirt_cry_hungry_ms(unsigned r)
{
	static const unsigned q[DIRT_CRY_DECILES] = DIRT_CRY_HUNGRY_S;
	unsigned i, f;
	if (r > 9999u) r = 9999u;
	i = r / 1000u; f = r % 1000u;
	return q[i] * 1000u + (q[i + 1] - q[i]) * f;
}

static void cry_wait(Rec *r, unsigned dt)
{
	if (g_env.cryGapS) { r->cryWaitMs = (unsigned)g_env.cryGapS * 1000u; return; }
	if (!r->crySeen) { r->crySeen = true; r->cryWaitMs = dirt_cry_hungry_ms((g_env.random ? g_env.random() : (unsigned)rand()) % 10000u); dt = 0; }
	r->cryWaitMs = r->cryWaitMs > dt + DIRT_CRY_RETRY_MS ? r->cryWaitMs - dt : DIRT_CRY_RETRY_MS;
}

static void cry_tick(void *baby, Rec *r, unsigned dt)
{
	int d = get_bio(baby, g_env.bioDirt), stage = cry_stage(baby);
	if (stage == -1) r->cryOurs = r->crySeen = false;
	if (d < g_env.cryFrom) {
		if (r->cryOurs) {
			((FnSoothe)vt_of(baby)[g_env.slotSoothe])(baby, 0, g_env.sootheBy);
			r->cryOurs = false;
			g_st.crySoothed++;
			if (g_env.log) { char me[16]; label(baby, me, sizeof(me)); g_env.log("dirtiness: baby %s is soothed: dirtiness %d, under %d (dirt_cry_from)", me, d, g_env.cryFrom); }
		}
		r->cryWaitMs = 0; r->crySeen = false;
		return;
	}
	if (stage != -1) { cry_wait(r, dt); return; }
	if (r->cryWaitMs > dt) { r->cryWaitMs -= dt; return; }
	if (!dt || asleep(baby) || *(int *)((char *)baby + g_env.offState) == g_env.stateDrink) return;
	((FnCry)vt_of(baby)[g_env.slotCry])(baby, 0, g_env.cryStage, g_env.cryConcept);
	if (cry_stage(baby) == -1) { g_st.cryRefused++; r->cryWaitMs = DIRT_CRY_RETRY_MS; return; }
	r->cryOurs = true; cry_wait(r, 0);
	g_st.cries++;
	if (g_env.log) { char me[16]; label(baby, me, sizeof(me)); g_env.log("dirtiness: baby %s cries: dirtiness %d (dirt_cry_from %d)", me, d, g_env.cryFrom); }
	if (g_env.note) { char me[16]; label(baby, me, sizeof(me)); g_env.note("dirt_cry,%s,dirtiness=%d", me, d); }
}

static void tick(void *baby, Rec *r, unsigned now)
{
	unsigned dt = r->lastMs ? now - r->lastMs : 0;
	void *area = NULL;
	int raw, seen, bx = 0, by = 0;
	bool haveCenter = false;
	r->lastMs = now ? now : 1;
	if (dt > DIRT_MAX_DT_MS) dt = 0;
	g_st.ticks++;

	if (g_env.change || g_env.diaper) {
		raw = diaper_raw(baby);
		if (g_env.change && r->lastRaw == 1 && raw != 1) { g_st.changes++; move(baby, DS_CHANGE, -g_env.changeAmount); }
		r->lastRaw = raw;
	}
	if (g_env.diaper) {
		seen = diaper_seen(baby);
		if (seen == 1) {
			if (!r->dirtySinceMs) r->dirtySinceMs = now ? now : 1;
			if ((unsigned)(now - r->dirtySinceMs) >= (unsigned)g_env.diaperAfterS * 1000u && dt) {
				g_st.diaperMs += dt;
				per(baby, DS_DIAPER, &r->accDiaper, dt, 60000u, g_env.diaperPerMin);
			}
		} else { r->dirtySinceMs = 0; r->accDiaper = 0; }
	}

	if (g_env.fight) {
		void *hit = *(void **)((char *)baby + g_env.offHitBy);
		if (hit && hit != r->lastHit && kind_of(hit) == g_env.kindBlob) { g_st.blobHits++; fight_hit(baby, r, now, "blob"); }
		r->lastHit = hit;
	}

	if (g_env.outdoor || g_env.around || g_env.fight) area = area_of(baby);

	if (g_env.outdoor && dt && area && !indoor(area) && !asleep(baby)) {
		g_st.outdoorMs += dt;
		per(baby, DS_OUTDOOR, &r->accOutdoor, dt, 60000u, g_env.outdoorPerMin);
	}

	if ((g_env.around || g_env.fight) && area && g_nsrc) {
		unsigned i, count = 0;
		center_of(baby, &bx, &by); haveCenter = true;
		for (i = 0; i < g_nsrc; i++) {
			const Src *s = &g_src[i];
			if (s->area != area) continue;
			if (g_env.fight && s->fresh && r->fightSeq != g_censusSeq && near_px(s->x, s->y, bx, by, g_env.fightPx)) {
				g_st.fightsSeen++;
				fight_hit(baby, r, now, "splat");
			}
			if (g_env.around && near_px(s->x, s->y, bx, by, g_env.nearPx)) count++;
		}
		r->fightSeq = g_censusSeq;
		if (count > (unsigned)g_env.aroundCap) count = (unsigned)g_env.aroundCap;
		if (g_env.around && dt && count) {
			r->accAround += (unsigned long long)dt * count;
			while (r->accAround >= 60000ull) { r->accAround -= 60000ull; move(baby, DS_AROUND, g_env.aroundPerMin); }
		}
	}

	if (g_env.scrub || g_env.washed) {
		void *grab = g_env.userGrabCell ? *g_env.userGrabCell : NULL;
		bool over = false;
		if (grab && grab != baby) {
			int k = kind_of(grab);
			if (k == g_env.kindRag || k == g_env.kindTowel || k == g_env.kindSponge) {
				const int *g = rect_of(grab), *b = rect_of(baby);
				if (g[0] < b[2] && g[1] < b[3] && g[2] > b[0] && g[3] > b[1]) {
					int gx = (g[0] + g[2]) / 2, gy = (g[1] + g[3]) / 2;
					over = true;
					if (r->grabSeen && dt && !near_px(gx, gy, r->grabX, r->grabY, g_env.scrubMovePx - 1)) {
						if (g_env.scrub) { g_st.scrubMs += dt; per(baby, DS_SCRUB, &r->accScrub, dt, 1000u, -g_env.scrubPerS); }
						tell_washed(baby, DS_SCRUB, dt);
					}
					r->grabX = gx; r->grabY = gy;
				}
			}
		}
		r->grabSeen = over;
	}

	if (g_env.sickness && dt) {
		r->sickMs += dt;
		if (r->sickMs >= (unsigned)g_env.sickIntervalS * 1000u) {
			int d = get_bio(baby, g_env.bioDirt);
			r->sickMs = 0;
			if (d > g_env.sickFrom && get_bio(baby, g_env.bioFever) == 0) {
				unsigned chance = (unsigned)((d - g_env.sickFrom) * g_env.sickMaxPct * 100 / (100 - g_env.sickFrom));
				unsigned roll = (g_env.random ? g_env.random() : (unsigned)rand()) % 10000u;
				void *info = *(void **)((char *)baby + g_env.offPetzInfo);
				g_st.rolls++;
				if (roll < chance && info) {
					set_bio(baby, g_env.bioFever, 1);
					*((unsigned char *)info + g_env.offSickByte) = 1;
					g_st.fevers++;
					if (g_env.log) { char me[16]; label(baby, me, sizeof(me)); g_env.log("dirtiness: baby %s caught a fever (dirtiness %d, chance %u.%02u%% a roll)", me, d, chance / 100, chance % 100); }
					if (g_env.note) { char me[16]; label(baby, me, sizeof(me)); g_env.note("dirt_fever,%s,dirtiness=%d,chance_hundredths=%u,roll=%u", me, d, chance, roll); }
				}
			}
		}
	}
	if (g_env.cry) cry_tick(baby, r, dt);
	(void)haveCenter;
}

bool dirt_enabled(void) { return g_enabled; }

void dirt_enable(bool on)
{
	if (on == g_enabled) return;
	g_enabled = on;
	if (on) { memset(g_rec, 0, sizeof(g_rec)); g_nsrc = 0; g_nprevStain = 0; g_nprevArea = 0; g_censusSeq = 0; }
}

static void hush(void *baby)
{
	Rec *r = rec(baby, false);
	if (!r || !r->cryOurs) return;
	r->cryOurs = false;
	if (cry_stage(baby) != -1) { ((FnSoothe)vt_of(baby)[g_env.slotSoothe])(baby, 0, g_env.sootheBy); g_st.crySoothed++; }
}

void dirt_tick(void *baby)
{
	unsigned now;
	Rec *r;
	if (!g_on || !baby) return;
	now = clock_ms();
	__try {
		if (*(void ***)baby != g_env.babyVtable) return;
		if (!g_enabled) { hush(baby); return; }
		if ((g_env.around || g_env.fight) && (!g_censusSeq || (unsigned)(now - g_censusMs) >= (unsigned)g_env.censusS * 1000u)) { census_body(); g_censusMs = now; }
		r = rec(baby, true);
		if (r) tick(baby, r, now);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("the tick"); }
}

static bool check_numbers(const DirtEnv &e, char *why, unsigned cap)
{
	struct { const char *name; int v, lo, hi; } n[] = {
		{ "dirt_diaper_after_s", e.diaperAfterS, 0, 3600 }, { "dirt_diaper_per_min", e.diaperPerMin, 0, 100 }, { "dirt_eat_per_bite", e.eatPerBite, 0, 100 },
		{ "dirt_fight_per_hit", e.fightPerHit, 0, 100 }, { "dirt_fight_gap_s", e.fightGapS, 0, 3600 }, { "dirt_fight_px", e.fightPx, 1, 2000 },
		{ "dirt_outdoor_per_min", e.outdoorPerMin, 0, 100 }, { "dirt_around_per_min", e.aroundPerMin, 0, 100 }, { "dirt_around_cap", e.aroundCap, 1, 20 },
		{ "dirt_near_px", e.nearPx, 1, 2000 }, { "clean_bath_amount", e.bathAmount, 0, 100 }, { "clean_change_amount", e.changeAmount, 0, 100 },
		{ "clean_scrub_per_s", e.scrubPerS, 0, 100 }, { "clean_scrub_move_px", e.scrubMovePx, 1, 200 }, { "dirt_sick_from", e.sickFrom, 0, 99 },
		{ "dirt_sick_max_pct", e.sickMaxPct, 0, 100 }, { "dirt_sick_interval_s", e.sickIntervalS, 1, 86400 }, { "dirt_census_s", e.censusS, 1, 600 },
		{ "dirt_cry_from", e.cryFrom, 1, 100 }, { "dirt_cry_gap_s", e.cryGapS, 0, 3600 },
	};
	unsigned i;
	for (i = 0; i < sizeof(n) / sizeof(n[0]); i++)
		if (n[i].v < n[i].lo || n[i].v > n[i].hi) return refuse(why, cap, "%s=%d: it must be %d..%d", n[i].name, n[i].v, n[i].lo, n[i].hi);
	if (e.cryGapS > 0 && e.cryGapS < 5) return refuse(why, cap, "dirt_cry_gap_s=%d: it must be 0 (as a hungry baby's cries) or 5..3600", e.cryGapS);
	return true;
}

bool dirt_install(const DirtEnv &env, char *why, unsigned cap)
{
	unsigned i;
	char w[300];
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.babyVtable || !env.babySlots || !env.fnInHostArea || !env.fnInHostAlpo || !env.diaperRaw || !env.offGuid || !env.offPetzInfo)
		return refuse(why, cap, "the engine's addresses are not all there");
	if (env.slotRect >= env.babySlots || env.slotDiaper >= env.babySlots || env.slotAdj >= env.babySlots || env.slotAsleep >= env.babySlots ||
	    env.slotHolding >= env.babySlots || env.slotChew >= env.babySlots || env.slotBath >= env.babySlots || env.slotGetBio >= env.babySlots || env.slotSetBio >= env.babySlots)
		return refuse(why, cap, "a slot is past the baby's table");
	if (env.bioDirt < 0 || env.bioDirt > 8 || env.bioFever < 0 || env.bioFever > 8) return refuse(why, cap, "a biorhythm is not 0..8");
	if ((env.around || env.fight) && (!env.fastList || !env.stainVt || !env.diaperVt)) return refuse(why, cap, "the census (dirt_around, dirt_fight) has no sprite list or class tables");
	if (env.fight && !env.offHitBy) return refuse(why, cap, "the direct hit (dirt_fight) has no field");
	if (env.scrub && !env.userGrabCell) return refuse(why, cap, "the scrub (clean_scrub) has no hand's grab");
	if (env.nRoutes > DIRT_MAX_ROUTES || env.nUnhook > DIRT_MAX_UNHOOK) return refuse(why, cap, "too many routes or patches");
	if (env.eat && (!env.stockChew || !env.nRoutes)) return refuse(why, cap, "the bite (dirt_eat) has no SetChewingSprite or no routes");
	if (env.bath && !env.stockBath) return refuse(why, cap, "the bath (clean_bath) has no Bathtub1");
	if (env.cry && (!env.slotCry || env.slotCry >= env.babySlots || !env.slotSoothe || env.slotSoothe >= env.babySlots || !env.offCryStage || !env.offState))
		return refuse(why, cap, "the cry (dirt_cry) has no SetCryingStage, IncrementSoothed, cry stage or state");
	if (env.unhookNeglect && env.nUnhook != DIRT_MAX_UNHOOK) return refuse(why, cap, "dirt_unhook_neglect needs all four patches, %u given", env.nUnhook);
	if (!check_numbers(env, why, cap)) return false;

	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_evict = 0;
	g_nsrc = 0; g_nprevStain = 0; g_nprevArea = 0; g_censusSeq = 0; g_censusMs = 0; g_faultLogged = false;

	g_npatch = 0;
	if (env.unhookNeglect) {
		for (i = 0; i < env.nUnhook; i++) {
			g_patch[i] = env.unhook[i]; g_patch[i].installed = false;
			if (!bytepatch_install(g_patch[i], w, sizeof(w))) {
				unsigned failed = i;
				while (i--) bytepatch_remove(g_patch[i]);
				g_npatch = 0;
				return refuse(why, cap, "the unhook, patch %u of %u: %s", failed + 1, env.nUnhook, w);
			}
			g_npatch = i + 1;
		}
	}
	g_nslots = 0; g_origChew = g_origBath = NULL;
	if (env.eat) { SlotPatch p = { "SetChewingSprite", env.slotChew, env.stockChew, (void *)chew_wrapper, &g_origChew }; g_slots[g_nslots++] = p; }
	if (env.bath) { SlotPatch p = { "Bathtub1", env.slotBath, env.stockBath, (void *)bath_wrapper, &g_origBath }; g_slots[g_nslots++] = p; }
	if (g_nslots) {
		PatchResult pr = patch_slots_install(env.babyVtable, env.babySlots, g_slots, g_nslots, w, sizeof(w));
		if (pr != PATCH_OK) {
			for (i = g_npatch; i--; ) bytepatch_remove(g_patch[i]);
			g_npatch = 0; g_nslots = 0;
			return refuse(why, cap, "the slots: %s", w);
		}
	}
	g_chewOn = env.eat; g_bathOn = env.bath; g_unhookOn = env.unhookNeglect;
	g_installed = true; g_on = true;
	return true;
}

bool dirt_holds(char *why, unsigned cap)
{
	unsigned i;
	char w[300];
	if (!g_installed) return refuse(why, cap, "not installed");
	for (i = 0; i < g_npatch; i++)
		if (!bytepatch_holds(g_patch[i], w, sizeof(w))) return refuse(why, cap, "the unhook, patch %u: %s", i + 1, w);
	if (g_nslots && !patch_slots_hold(g_env.babyVtable, g_env.babySlots, g_slots, g_nslots, w, sizeof(w))) return refuse(why, cap, "the slots: %s", w);
	return true;
}

void dirt_remove(void)
{
	unsigned i;
	if (g_nslots) patch_slots_remove(g_env.babyVtable, g_env.babySlots, g_slots, g_nslots);
	for (i = g_npatch; i--; ) bytepatch_remove(g_patch[i]);
	g_nslots = 0; g_npatch = 0;
	g_installed = g_on = false; g_chewOn = g_bathOn = g_unhookOn = false;
	memset(g_rec, 0, sizeof(g_rec)); g_nsrc = 0; g_nprevStain = 0; g_nprevArea = 0; g_censusSeq = 0;
}

void *dirt_replacement_for(unsigned slot) { return g_installed ? patch_replacement_for(g_slots, g_nslots, slot) : NULL; }

bool dirt_live(void) { return g_on; }
void dirt_stats(DirtStats *out) { if (out) *out = g_st; }

void dirt_summary(char *out, unsigned cap)
{
	_snprintf(out, cap,
	          "babies %u, ticks %u, faults %u; diaper +%lld (%u), eat +%lld (%u; bites %u: %u messy, %u clean, %u repeated, %u by an unknown route, %u with no source), "
	          "fight +%lld (%u; hit by a thrown blob %u, fresh splats near a baby %u), outdoor +%lld (%u), around +%lld (%u; censuses %u: splats %u, new %u, loose dirty diapers %u, dropped %u), "
	          "bath %lld (%u), change %lld (%u), scrub %lld (%u; %u ms); fever rolls %u, fevers %u; cries %u (not taken %u, soothed when clean %u)",
	          g_st.babies, g_st.ticks, g_st.faults,
	          g_st.amount[DS_DIAPER], g_st.events[DS_DIAPER], g_st.amount[DS_EAT], g_st.events[DS_EAT], g_st.bites, g_st.bitesMessy, g_st.bitesClean, g_st.bitesRepeat, g_st.bitesNoRoute, g_st.bitesNoSource,
	          g_st.amount[DS_FIGHT], g_st.events[DS_FIGHT], g_st.blobHits, g_st.fightsSeen, g_st.amount[DS_OUTDOOR], g_st.events[DS_OUTDOOR],
	          g_st.amount[DS_AROUND], g_st.events[DS_AROUND], g_st.censuses, g_st.stains, g_st.newStains, g_st.looseDirty, g_st.sourcesDropped,
	          g_st.amount[DS_BATH], g_st.events[DS_BATH], g_st.amount[DS_CHANGE], g_st.events[DS_CHANGE], g_st.amount[DS_SCRUB], g_st.events[DS_SCRUB], g_st.scrubMs,
	          g_st.rolls, g_st.fevers, g_st.cries, g_st.cryRefused, g_st.crySoothed);
	out[cap - 1] = 0;
}
