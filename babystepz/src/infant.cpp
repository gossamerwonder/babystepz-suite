#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "infant.h"
#include "patch.h"

typedef void (__fastcall *FnAdvance)(void *self, void *edx);
typedef int  (__fastcall *FnGet)(void *self, void *edx, int skill);
typedef void (__fastcall *FnSet)(void *self, void *edx, int skill, int stage);

static InfantEnv   g_env;
static bool        g_on;
static SlotPatch   g_patch[1];
static InfantStats g_st;

static bool read_age(void *baby, int *age)
{
	__try {
		char *info = *(char **)((char *)baby + g_env.offInfo);
		if (!info) return false;
		*age = *(int *)(info + g_env.offAge);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool write_age(void *baby, int age)
{
	__try {
		char *info = *(char **)((char *)baby + g_env.offInfo);
		if (!info) return false;
		*(int *)(info + g_env.offAge) = age;
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool get_stage(void *baby, int skill, int *stage)
{
	__try {
		*stage = ((FnGet)(*(void ***)baby)[g_env.slotGetStage])(baby, 0, skill);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void put_back(void *baby, int skill, int stage)
{
	int now = -1;
	__try { ((FnSet)(*(void ***)baby)[g_env.slotSetStage])(baby, 0, skill, stage); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; return; }
	if (!get_stage(baby, skill, &now) || now != stage) g_st.setFailed++;
}

static void name_of(void *baby, char *out, unsigned cap)
{
	unsigned i; const unsigned char *g = (const unsigned char *)baby + g_env.offGuid;
	_snprintf_s(out, cap, _TRUNCATE, "?");
	if (cap < 33) return;
	__try { for (i = 0; i < 16; i++) _snprintf_s(out + 2 * i, cap - 2 * i, _TRUNCATE, "%02X", g[i]); }
	__except (EXCEPTION_EXECUTE_HANDLER) { _snprintf_s(out, cap, _TRUNCATE, "?"); }
}

static void run_stock(void *baby)
{
	((FnAdvance)g_env.stockAdvance)(baby, 0);
}

static void __fastcall advance_hook(void *baby, void *)
{
	int age = 0, left, walk = 0, speech = 0, grasp = 0, w2 = 0, s2 = 0, g2 = 0; char me[40];
	g_st.calls++;
	if (!g_on || !g_env.on) { g_st.plainCalls++; run_stock(baby); return; }
	if (!read_age(baby, &age) || !get_stage(baby, g_env.skillWalk, &walk) || !get_stage(baby, g_env.skillSpeech, &speech) || !get_stage(baby, g_env.skillGrasp, &grasp)) {
		g_st.faults++; g_st.plainCalls++; run_stock(baby); return;
	}
	if (walk == 0 && g_env.isInfant(baby)) {
		g_st.infantCalls++;
		run_stock(baby);
		if (!get_stage(baby, g_env.skillWalk, &w2) || !get_stage(baby, g_env.skillSpeech, &s2) || !get_stage(baby, g_env.skillGrasp, &g2)) { g_st.faults++; return; }
		if (w2 != walk)   { put_back(baby, g_env.skillWalk, walk);     g_st.walkHeld++; }
		if (s2 != speech) { put_back(baby, g_env.skillSpeech, speech); g_st.speechHeld++; }
		if (g2 != grasp)  { put_back(baby, g_env.skillGrasp, grasp);   g_st.graspHeld++; }
		name_of(baby, me, sizeof(me));
		if (g_env.log) g_env.log("infant stage: baby %s, day %d of play, an infant: the day's step took locomotion %d->%d, speech %d->%d, grasp %d->%d; all put back (she grows by practising)", me, age, walk, w2, speech, s2, grasp, g2);
		if (g_env.note) g_env.note("infant_step,%s,age=%d,walk=%d>%d,speech=%d>%d,grasp=%d>%d", me, age, walk, w2, speech, s2, grasp, g2);
		return;
	}
	left = walk == 0 || (walk == 1 && g_env.fullCrawl) ? g_env.leftAge(baby) : -1;
	if (left <= 0 || left >= age) { g_st.plainCalls++; run_stock(baby); return; }
	if (walk == 0) g_st.shiftedCalls++; else g_st.crawlCalls++;
	if (!write_age(baby, age - left)) { g_st.faults++; run_stock(baby); return; }
	__try { run_stock(baby); }
	__finally { if (!write_age(baby, age)) g_st.faults++; }
	if (get_stage(baby, g_env.skillWalk, &w2) && get_stage(baby, g_env.skillSpeech, &s2) && get_stage(baby, g_env.skillGrasp, &g2)) {
		if (walk == 0) g_st.shiftedSteps += (w2 != walk) + (s2 != speech) + (g2 != grasp);
		else g_st.crawlSteps += (w2 != walk) + (s2 != speech) + (g2 != grasp);
		name_of(baby, me, sizeof(me));
		if (g_env.log) g_env.log("infant stage: baby %s, an infant until day %d of play and %s now (day %d): the day's step ran as if it were day %d; locomotion %d->%d, speech %d->%d, grasp %d->%d",
		                         me, left, walk == 0 ? "belly-crawling" : "crawling", age, age - left, walk, w2, speech, s2, grasp, g2);
		if (g_env.note) g_env.note("infant_after_step,%s,age=%d,shown_age=%d,walk=%d>%d,speech=%d>%d,grasp=%d>%d", me, age, age - left, walk, w2, speech, s2, grasp, g2);
	}
}

bool infant_install(const InfantEnv &env, char *why, unsigned whyCap)
{
	PatchResult r;
	if (g_on) { _snprintf_s(why, whyCap, _TRUNCATE, "already installed"); return false; }
	if (!env.babyVtable || !env.stockAdvance || env.slotAdvance >= env.babySlots || env.slotGetStage >= env.babySlots || env.slotSetStage >= env.babySlots) {
		_snprintf_s(why, whyCap, _TRUNCATE, "the environment is incomplete (table, stock function or a slot out of range)"); return false;
	}
	if (!env.isInfant || !env.leftAge) { _snprintf_s(why, whyCap, _TRUNCATE, "her skills were not given"); return false; }
	g_env = env;
	memset(&g_st, 0, sizeof(g_st));
	memset(g_patch, 0, sizeof(g_patch));
	g_patch[0].name = "BabySprite::AdvanceDevelopment"; g_patch[0].slot = env.slotAdvance; g_patch[0].expect = env.stockAdvance;
	g_patch[0].replacement = (void *)advance_hook;
	r = patch_slots_install(env.babyVtable, env.babySlots, g_patch, 1, why, whyCap);
	if (r != PATCH_OK) { memset(g_patch, 0, sizeof(g_patch)); return false; }
	g_on = true;
	return true;
}

bool infant_holds(char *why, unsigned whyCap)
{
	if (!g_on) { _snprintf_s(why, whyCap, _TRUNCATE, "not installed"); return false; }
	return patch_slots_hold(g_env.babyVtable, g_env.babySlots, g_patch, 1, why, whyCap);
}

bool infant_of(void *baby) { return g_on && g_env.on && baby && g_env.isInfant(baby); }

void *infant_slot_value(unsigned slot)
{
	return g_on ? patch_replacement_for(g_patch, 1, slot) : NULL;
}

void infant_stats(InfantStats *s) { *s = g_st; }

void infant_summary(char *out, unsigned cap)
{
	_snprintf_s(out, cap, _TRUNCATE,
	            "infant stage: %u daily steps seen; %u for infants (put back: locomotion %u, speech %u, grasp %u); "
	            "%u for belly-crawlers who were infants, counted from the day they left infancy (%u stage changes); %u for crawlers (%s) the same way (%u stage changes); "
	            "%u plain; %u put-backs read back wrong; %u faults",
	            g_st.calls, g_st.infantCalls, g_st.walkHeld, g_st.speechHeld, g_st.graspHeld,
	            g_st.shiftedCalls, g_st.shiftedSteps, g_st.crawlCalls, g_env.fullCrawl ? "the full crawl ON" : "the full crawl off", g_st.crawlSteps,
	            g_st.plainCalls, g_st.setFailed, g_st.faults);
}

void infant_remove(void)
{
	if (g_on) patch_slots_remove(g_env.babyVtable, g_env.babySlots, g_patch, 1);
	memset(g_patch, 0, sizeof(g_patch));
	memset(&g_st, 0, sizeof(g_st));
	g_on = false;
}
