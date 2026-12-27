#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "nurture.h"
#include "patch.h"

typedef int (__fastcall *FnFilter)(void *self, void *edx, void *chr, unsigned ctx, unsigned ev,
                                   unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8);
typedef int (__fastcall *FnAdj)(void *self, void *edx, int adj);

#define ADJ_KIND        2
#define ADJ_SIZE        8
#define ADJ_EDIBLE      12
#define ADJ_SOFT        23
#define ADJ_COMFORTING  29
#define KIND_MOVING     12
#define SOFT_COMFORT    50
#define SOFT_SOFT       75
#define MAX_FAULTS      3
#define NOTE_CAP        60

static NurtureEnv   g_env;
static NurtureStats g_st;
static bool         g_installed, g_learnOn, g_playOn, g_testOn;
static SlotPatch    g_patch;
static void        *g_origFilter;
static unsigned     g_learnNotes, g_playNotes;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static void fault(const char *where)
{
	g_st.faults++;
	if (g_st.faults >= MAX_FAULTS) {
		g_testOn = g_learnOn = g_playOn = false;
		if (g_env.log) g_env.log("nurturing (dolls): %u faults (the last in %s); the doll test, A1 and A2 are OFF for the rest of this session (A2's slot answers as stock)", g_st.faults, where);
	}
}

int nurture_play_pct(int n, int gain, int cut)
{
	if (n < 0 || n > 100 || n == 50) return 100;
	if (n > 50) return 100 + (n - 50) * gain / 50;
	return 100 - (50 - n) * cut / 50;
}
int nurture_learn_extra_pct(int n, int pct) { return (n > 50 && n <= 100) ? (n - 50) * pct / 50 : 0; }
int nurture_learn_drop_pct(int n, int pct)  { return (n >= 0 && n < 50) ? (50 - n) * pct / 50 : 0; }

static bool has_ci(const char *s, const char *w)
{
	size_t n = strlen(w), i, j;
	if (!s) return false;
	for (i = 0; s[i]; i++) {
		for (j = 0; j < n && s[i + j]; j++) {
			char a = s[i + j], b = w[j];
			if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
			if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
			if (a != b) break;
		}
		if (j == n) return true;
	}
	return false;
}

static bool nu_readable(const void *p, size_t len)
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

static const void *resolve(const void *fn)
{
	const unsigned char *p = (const unsigned char *)fn;
	if (!nu_readable(p, 6)) return fn;
	if (p[0] == 0xFF && p[1] == 0x25) { const void *const *cell = *(const void *const *const *)(p + 2); if (nu_readable(cell, sizeof(void *))) return *cell; }
	return fn;
}

static void class_name(void **vt, char *out, unsigned cap)
{
	unsigned i = 0;
	out[0] = 0;
	const unsigned char *col = nu_readable(vt - 1, sizeof(void *)) ? (const unsigned char *)vt[-1] : NULL;
	const unsigned char *td = col && nu_readable(col + 12, sizeof(void *)) ? *(const unsigned char *const *)(col + 12) : NULL;
	const char *nm = td && nu_readable(td + 8, 4) ? (const char *)(td + 8) : NULL;
	if (nm && nm[0] == '.' && nm[1] == '?' && nm[2] == 'A') {
		nm += 4;
		while (nm[i] && !(nm[i] == '@' && nm[i + 1] == '@') && i + 1 < cap) { out[i] = nm[i]; i++; }
		out[i] = 0;
	}
}

static int adj(void *s, int a) { return ((FnAdj)(*(void ***)s)[g_env.vslotGetAdj])(s, 0, a); }

static int doll_inner(void *s, bool size100Ok, const char **why)
{
	void **vt = *(void ***)s; char cls[96]; const char *cname = NULL; int concept, k, comf, soft;
	const char *leg = NULL;
	if (!vt) { *why = "no_table"; return 0; }
	for (k = 0; k < (int)g_env.ndoll && !leg; k++)
		if (resolve(vt[g_env.dollSlots[k]]) == g_env.dollFns[k]) leg = "class";
	concept = *(int *)((char *)s + g_env.offConcept);
	if (concept >= 0 && g_env.conceptName) cname = g_env.conceptName(concept);
	if (!leg && cname && (has_ci(cname, "doll") || has_ci(cname, "bear") || has_ci(cname, "plush"))) leg = "concept";
	if (!leg) {
		comf = adj(s, ADJ_COMFORTING); soft = adj(s, ADJ_SOFT);
		if (comf >= SOFT_COMFORT && soft >= SOFT_SOFT) leg = "soft";
	}
	if (!leg) { *why = "no_leg"; return 0; }
	class_name(vt, cls, sizeof(cls));
	if (has_ci(cls, "blanket") || (cname && has_ci(cname, "blanket"))) { g_st.exBlanket++; *why = "blanket"; return 0; }
	if (adj(s, ADJ_EDIBLE) > 0)          { g_st.exEdible++;  *why = "edible"; return 0; }
	if (adj(s, ADJ_KIND) == KIND_MOVING) { g_st.exMoving++;  *why = "moving"; return 0; }
	if (!size100Ok && adj(s, ADJ_SIZE) == 100) { g_st.exSize100++; *why = "size100"; return 0; }
	if (leg[0] == 'c' && leg[1] == 'l') g_st.byClass++; else if (leg[0] == 'c') g_st.byConcept++; else g_st.bySoft++;
	*why = leg;
	return 1;
}

int nurture_is_doll(void *s, bool size100Ok, const char **why)
{
	const char *w = "off"; int r = -1;
	if (g_testOn && s) {
		g_st.dollAsks++;
		__try { r = doll_inner(s, size100Ok, &w); if (r > 0) g_st.dollYes++; }
		__except (EXCEPTION_EXECUTE_HANDLER) { r = -1; w = "fault"; g_st.dollFaults++; fault("the doll test"); }
	}
	if (why) *why = w;
	return r;
}

unsigned nurture_learn_passes(void *baby, void *s1, void *s2, unsigned positive, unsigned p)
{
	int n = -1, d1 = 0, d2 = 0, chance; unsigned r = p, roll; const char *w1 = "", *w2 = "", *move = NULL;
	if (!g_learnOn || !baby) return p;
	g_st.learnAsks++;
	__try { n = g_env.nurturing(baby); } __except (EXCEPTION_EXECUTE_HANDLER) { fault("A1's Nurturing read"); return p; }
	if (n < 0 || n > 100) { g_st.learnNoRead++; return p; }
	if (n == 50) { g_st.learnAt50++; return p; }
	if (s1) d1 = nurture_is_doll(s1, g_env.learnSize100, &w1);
	if (d1 <= 0 && s2 && s2 != s1) d2 = nurture_is_doll(s2, g_env.learnSize100, &w2);
	if (d1 <= 0 && d2 <= 0) { g_st.learnNotDoll++; return p; }
	if (p == 0) { g_st.learnSkippedKept++; return 0; }
	roll = g_env.random() % 100u;
	if (positive) {
		if (n > 50 && roll < (unsigned)(chance = nurture_learn_extra_pct(n, g_env.learnPct))) { r = p + 1; g_st.learnExtra++; move = "extra"; }
		else if (n < 50 && roll < (unsigned)(chance = nurture_learn_drop_pct(n, g_env.learnCutPct))) { r = 0; g_st.learnDropped++; move = "dropped"; }
	} else if (n < 50 && roll < (unsigned)(chance = nurture_learn_drop_pct(n, g_env.scoldExtraPct))) { r = p + 1; g_st.learnScoldExtra++; move = "scold_extra"; }
	if (r > 3) r = 3;
	if (move && g_env.note && (g_learnNotes < NOTE_CAP || (g_learnNotes % 100) == 0)) {
		g_env.note("nurture_doll_lesson,,nurturing=%d,positive=%u,passes_before=%u,passes_after=%u,move=%s,why=%s", n, positive ? 1u : 0u, p, r, move, d1 > 0 ? w1 : w2);
	}
	if (move) g_learnNotes++;
	return r;
}

static int play_scale(void *chr, unsigned *args, int w)
{
	int n = -1, pct, out, d; void *target; const char *why = "";
	n = g_env.nurturing(chr);
	if (n < 0 || n > 100) { g_st.filterNoRead++; return w; }
	if (n == 50) { g_st.filterAt50++; return w; }
	target = *(void **)((char *)(UINT_PTR)args[g_env.targetArg] + g_env.handleSprite);
	if (!target) { g_st.filterNotDoll++; return w; }
	d = nurture_is_doll(target, false, &why);
	if (d <= 0) { g_st.filterNotDoll++; return w; }
	pct = nurture_play_pct(n, g_env.playGain, g_env.playCut);
	out = (int)(((long long)w * pct + 50) / 100);
	if (out < 1) out = 1;
	g_st.weightBefore += w; g_st.weightAfter += out;
	if (out > w) g_st.filterUp++; else if (out < w) g_st.filterDown++;
	if (g_env.note && (g_playNotes < NOTE_CAP || (g_playNotes % 100) == 0))
		g_env.note("nurture_doll_play,,nurturing=%d,weight_before=%d,weight_after=%d,pct=%d,why=%s", n, w, out, pct, why);
	g_playNotes++;
	return out;
}

static int __fastcall hk_filter(void *self, void *edx, void *chr, unsigned ctx, unsigned ev,
                                unsigned a3, unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8)
{
	int w = ((FnFilter)g_origFilter)(self, 0, chr, ctx, ev, a3, a4, a5, a6, a7, a8);
	unsigned args[9];
	(void)edx;
	g_st.filterCalls++;
	if (w <= 0 || !g_playOn || !chr) return w;
	g_st.filterPositive++;
	args[0] = (unsigned)(UINT_PTR)chr; args[1] = ctx; args[2] = ev; args[3] = a3; args[4] = a4; args[5] = a5; args[6] = a6; args[7] = a7; args[8] = a8;
	__try { w = play_scale(chr, args, w); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("A2's Filter wrapper"); }
	return w;
}

bool nurture_install(const NurtureEnv &env, char *why, unsigned cap)
{
	PatchResult pr; char w[200]; unsigned k;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.learn && !env.play) return refuse(why, cap, "both parts (nurture_doll_learn, nurture_doll_play) are switched off: nothing to install");
	if (!env.nurturing || !env.random || !env.log) return refuse(why, cap, "incomplete environment: no way to read Nurturing, no random source or no log");
	if (!env.ndoll || env.ndoll > 8 || !env.vslotGetAdj || !env.offConcept) return refuse(why, cap, "incomplete environment: the doll test's class functions, GetAdjValue's slot or the concept field is missing");
	for (k = 0; k < env.ndoll; k++) if (!env.dollFns[k] || !env.dollSlots[k]) return refuse(why, cap, "incomplete environment: Sprite_Doll's function %u is missing", k);
	if (env.learnPct < 0 || env.learnPct > 100 || env.learnCutPct < 0 || env.learnCutPct > 100 || env.scoldExtraPct < 0 || env.scoldExtraPct > 100)
		return refuse(why, cap, "A1's chances (%d, %d, %d) must each be 0..100", env.learnPct, env.learnCutPct, env.scoldExtraPct);
	if (env.playGain < 0 || env.playGain > 400 || env.playCut < 0 || env.playCut > 99)
		return refuse(why, cap, "A2's gain %d%% must be 0..400 and its cut %d%% 0..99 (a doll's weight never reaches 0)", env.playGain, env.playCut);
	if (env.play && (!env.playVtable || !env.stockFilter || env.slotFilter >= env.playSlots || env.targetArg > 8 || !env.handleSprite))
		return refuse(why, cap, "incomplete environment: PlayWithSprite's table, its stock Filter, its slot or the target argument is missing");

	g_env = env; memset(&g_st, 0, sizeof(g_st)); g_learnNotes = g_playNotes = 0;
	g_origFilter = NULL; g_testOn = true; g_learnOn = env.learn; g_playOn = false;
	if (env.play) {
		memset(&g_patch, 0, sizeof(g_patch));
		g_patch.name = "BabyGoalPlayWithSprite::Filter"; g_patch.slot = env.slotFilter; g_patch.expect = env.stockFilter;
		g_patch.replacement = (void *)hk_filter; g_patch.savedOrig = &g_origFilter;
		g_playOn = true;
		pr = patch_slots_install(env.playVtable, env.playSlots, &g_patch, 1, w, sizeof(w));
		if (pr != PATCH_OK) { g_playOn = g_learnOn = g_testOn = false; return refuse(why, cap, "%s", w); }
	}
	g_installed = true;
	return true;
}

bool nurture_holds(char *why, unsigned cap)
{
	if (!g_installed) return refuse(why, cap, "not installed");
	if (!g_env.play || !g_playOn) return true;
	return patch_slots_hold(g_env.playVtable, g_env.playSlots, &g_patch, 1, why, cap);
}

bool nurture_learn_live(void) { return g_installed && g_learnOn; }
bool nurture_play_live(void)  { return g_installed && g_playOn; }
void nurture_stats(NurtureStats *out) { *out = g_st; }

void nurture_remove(void)
{
	if (g_installed && g_env.play && g_origFilter) patch_slots_remove(g_env.playVtable, g_env.playSlots, &g_patch, 1);
	g_installed = g_learnOn = g_playOn = g_testOn = false; g_origFilter = NULL;
	memset(&g_st, 0, sizeof(g_st));
}
