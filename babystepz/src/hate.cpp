#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "conceptclass.h"
#include "favstore.h"
#include "hate.h"

static HateEnv   g_env;
static bool      g_on;
static HateStats g_st;
static unsigned  g_logged;

typedef unsigned (__fastcall *StockFn)(void *self, void *edx, int concept);

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static unsigned rd32(const unsigned char *p) { unsigned v; memcpy(&v, p, 4); return v; }
static bool fits(unsigned len, unsigned at, unsigned n) { return at <= len && n <= len - at; }

static bool range_cmp(const unsigned char *b, unsigned len, unsigned at, unsigned char jcc, unsigned target, int *imm)
{
	int rel;
	if (!fits(len, at, 10)) return false;
	if (b[at] != 0x83 || b[at + 1] != 0x7D || b[at + 2] != 0x08 || b[at + 4] != 0x0F || b[at + 5] != jcc) return false;
	rel = (int)rd32(b + at + 6);
	if ((unsigned)((int)(at + 10) + rel) != target) return false;
	if (b[at + 3] > 0x7F) return false;
	*imm = (int)b[at + 3];
	return true;
}

static bool load_disp(const unsigned char *b, unsigned len, unsigned at, unsigned *disp)
{
	if (!fits(len, at, 6) || b[at] != 0x8B || (b[at + 1] & 0xC0) != 0x80) return false;
	*disp = rd32(b + at + 2);
	return true;
}

static bool fav_cmp(const unsigned char *b, unsigned len, unsigned at, unsigned *disp)
{
	if (!fits(len, at, 8) || b[at] != 0x83 || (b[at + 1] & 0xF8) != 0xB8 || b[at + 6] != 0xFF || b[at + 7] != 0x74) return false;
	*disp = rd32(b + at + 2);
	return true;
}

bool hate_read(const unsigned char *b, unsigned len, const HateOffsets &o, HateFacts *f, char *why, unsigned cap)
{
	static const unsigned char zeroEp[6] = { 0x8B, 0xE5, 0x5D, 0xC2, 0x04, 0x00 };
	HateFacts t; unsigned d, i;
	if (!b || !f) return refuse(why, cap, "no body to read");
	if (o.nInfos < 1 || o.nInfos > 8) return refuse(why, cap, "the pinned body lists %u loads of the block pointer", o.nInfos);
	memset(&t, 0, sizeof(t));
	if (!range_cmp(b, len, o.toyLo, 0x8C, o.foodLo, &t.toyLo)) return refuse(why, cap, "the toy range's first concept (cmp [ebp+8], imm8 / jl to the food test) is not at +0x%X", o.toyLo);
	if (!range_cmp(b, len, o.toyHi, 0x8F, o.foodLo, &t.toyHi)) return refuse(why, cap, "the toy range's last concept (cmp [ebp+8], imm8 / jg to the food test) is not at +0x%X", o.toyHi);
	if (!range_cmp(b, len, o.foodLo, 0x8C, o.zero, &t.foodLo)) return refuse(why, cap, "the food range's first concept (cmp [ebp+8], imm8 / jl to the zero answer) is not at +0x%X", o.foodLo);
	if (!range_cmp(b, len, o.foodHi, 0x8F, o.zero, &t.foodHi)) return refuse(why, cap, "the food range's last concept (cmp [ebp+8], imm8 / jg to the zero answer) is not at +0x%X", o.foodHi);
	if (t.toyLo <= 0 || t.toyHi <= t.toyLo || t.toyHi + 1 != t.foodLo || t.foodHi <= t.foodLo)
		return refuse(why, cap, "the ranges %d..%d and %d..%d are not two adjacent concept ranges", t.toyLo, t.toyHi, t.foodLo, t.foodHi);
	if (!load_disp(b, len, o.infos[0], &t.infoDisp)) return refuse(why, cap, "the block pointer load (mov reg,[reg+disp32]) is not at +0x%X", o.infos[0]);
	for (i = 1; i < o.nInfos; i++)
		if (!load_disp(b, len, o.infos[i], &d) || d != t.infoDisp) return refuse(why, cap, "the block pointer is not loaded the same way at +0x%X", o.infos[i]);
	if (!fav_cmp(b, len, o.toyFavCmp, &t.toyFavDisp)) return refuse(why, cap, "the toy favorite's test against -1 (cmp [reg+disp32], -1 / je) is not at +0x%X", o.toyFavCmp);
	if (!load_disp(b, len, o.toyFav, &d) || d != t.toyFavDisp) return refuse(why, cap, "the toy favorite is not loaded again with the same displacement at +0x%X", o.toyFav);
	if (!fav_cmp(b, len, o.foodFavCmp, &t.foodFavDisp)) return refuse(why, cap, "the food favorite's test against -1 (cmp [reg+disp32], -1 / je) is not at +0x%X", o.foodFavCmp);
	if (!load_disp(b, len, o.foodFav, &d) || d != t.foodFavDisp) return refuse(why, cap, "the food favorite is not loaded again with the same displacement at +0x%X", o.foodFav);
	if (!load_disp(b, len, o.toyCount, &t.toyCountDisp) || !load_disp(b, len, o.toyList, &t.toyListDisp)) return refuse(why, cap, "the hated-toy list's length or pointer load is not where it should be (+0x%X, +0x%X)", o.toyCount, o.toyList);
	if (!load_disp(b, len, o.foodCount, &t.foodCountDisp) || !load_disp(b, len, o.foodList, &t.foodListDisp)) return refuse(why, cap, "the hated-food list's length or pointer load is not where it should be (+0x%X, +0x%X)", o.foodCount, o.foodList);
	if (t.toyCountDisp != t.toyListDisp + 4 || t.foodCountDisp != t.foodListDisp + 4) return refuse(why, cap, "a hated list's length is not next to its pointer (toys +0x%X / +0x%X, foods +0x%X / +0x%X)", t.toyListDisp, t.toyCountDisp, t.foodListDisp, t.foodCountDisp);
	if (t.infoDisp < 0x100 || t.toyFavDisp < 0x1000 || t.foodFavDisp < 0x1000 || t.toyFavDisp == t.foodFavDisp || t.toyListDisp == t.foodListDisp || t.toyListDisp < 0x1000 || t.foodListDisp < 0x1000 ||
	    t.toyFavDisp > 0x1000000 || t.foodFavDisp > 0x1000000 || t.toyListDisp > 0x1000000 || t.foodListDisp > 0x1000000)
		return refuse(why, cap, "the block offsets (favorites 0x%X / 0x%X, lists 0x%X / 0x%X) are not what they should be", t.toyFavDisp, t.foodFavDisp, t.toyListDisp, t.foodListDisp);
	if (!fits(len, o.zero, 2) || b[o.zero] != 0x32 || b[o.zero + 1] != 0xC0) return refuse(why, cap, "the zero answer (xor al,al) is not at +0x%X", o.zero);
	if (o.ret != o.zero + 5 || o.ret + 3 != len || memcmp(b + o.zero + 2, zeroEp, 6) != 0) return refuse(why, cap, "the function does not end `mov esp,ebp / pop ebp / ret 4` right after the zero answer (ret at +0x%X, %u bytes)", o.ret, len);
	*f = t;
	return true;
}

bool hate_install(const HateEnv &env, char *why, unsigned cap)
{
	int foods[CC_TABLE_MAX];
	const HateFacts &f = env.f;
	g_on = false;
	if (!env.stock || !env.flavorHate) return refuse(why, cap, "the stock function and the flavor verdict are both needed");
	if (f.infoDisp == 0 || f.foodFavDisp == 0 || f.foodListDisp == 0 || f.foodCountDisp != f.foodListDisp + 4) return refuse(why, cap, "the facts read from the body are not usable");
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed");
	if (!concept_range_is(CC_TOY, f.toyLo, f.toyHi)) return refuse(why, cap, "the classifier does not agree that the engine's range %d..%d is all toy concepts", f.toyLo, f.toyHi);
	if (!concept_range_is(CC_FOOD_KIND, f.foodLo, f.foodHi)) return refuse(why, cap, "the classifier does not agree that the engine's range %d..%d is all food kinds", f.foodLo, f.foodHi);
	if (concept_foods(foods, CC_TABLE_MAX) <= (unsigned)(f.foodHi - f.foodLo + 1)) return refuse(why, cap, "no flavor concept is switched on, and no food of ours is carried by an installed toy, so the stock hate test already answers everything the design asks of it: there is nothing to replace");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); g_logged = 0;
	g_on = true;
	return true;
}

void hate_reset(void)
{
	g_on = false; memset(&g_env, 0, sizeof(g_env)); memset(&g_st, 0, sizeof(g_st)); g_logged = 0;
}
HateStats hate_stats(void) { return g_st; }

static bool extra_listed(void *self, int list, int c)
{
	int ex[FS_MAX_ENTRIES], n, i;
	if (!fs_live()) return false;
	n = fs_extras(self, list, ex, FS_MAX_ENTRIES);
	for (i = 0; i < n; i++) if (ex[i] == c || (list == FS_HATE_FOOD && concept_food_upgrade(ex[i]) == c)) return true;
	return false;
}

static int real_fav(void *self, const char *blk, int which)
{
	const HateFacts &f = g_env.f;
	return fs_live() ? fs_favorite(self, which) : *(const int *)(blk + (which == FS_TOY ? f.toyFavDisp : f.foodFavDisp));
}

static bool on_hated_foods(void *self, const char *blk, int c)
{
	const HateFacts &f = g_env.f;
	int n = *(const int *)(blk + f.foodCountDisp), i; const int *list = *(const int *const *)(blk + f.foodListDisp);
	for (i = 0; i < n; i++) if (list[i] == c || concept_food_upgrade(list[i]) == c) return true;
	return extra_listed(self, FS_HATE_FOOD, c);
}

static bool decide(void *self, int c, unsigned *answer)
{
	const HateFacts &f = g_env.f;
	char *blk;
	if (concept_is_pair(c)) {
		int fi = concept_pair_flavor(c), taste = 0, v; bool listed;
		g_st.pairAsked++;
		blk = *(char **)((char *)self + f.infoDisp);
		listed = on_hated_foods(self, blk, c);
		v = g_env.flavorHate(self, fi, &taste);
		*answer = (v == 1 || listed) ? 1u : 0u;
		if (*answer) g_st.pairHated++;
		if (listed) g_st.pairListed++;
		if (g_env.log && g_logged < HATE_MAX_LOGGED) {
			g_logged++;
			g_env.log("flavor hate: baby %p, pair concept %d (flavor %d in format %d): %s%s", self, c, fi, concept_pair_format(c),
			          listed ? "hated (on her hated-food list)" : v == 1 ? "hated (her taste for the flavor)" : "not hated", g_logged == HATE_MAX_LOGGED ? " (further answers are counted but not logged)" : "");
		}
		return true;
	}
	if (concept_is_flavor(c)) {
		int fi = concept_flavor_index(c), taste = 0, v, fav; const char *what; char tail[48];
		g_st.flavorAsked++;
		v = g_env.flavorHate(self, fi, &taste);
		*answer = v == 1 ? 1u : 0u;
		if (v == 1) g_st.flavorHated++; else if (v == 0) g_st.flavorKept++; else g_st.flavorUnknown++;
		blk = *(char **)((char *)self + f.infoDisp);
		if (blk) { fav = real_fav(self, blk, FS_FOOD); if (fav == c) g_st.flavorFavorites++; }
		what = v == 1 ? "hated" : v == 0 ? "not hated" : "not hated (her taste is not known)";
		if (g_env.log && g_logged < HATE_MAX_LOGGED) {
			g_logged++;
			if (v >= 0) _snprintf(tail, sizeof(tail), ", her taste is %d", taste); else tail[0] = 0;
			tail[sizeof(tail) - 1] = 0;
			g_env.log("flavor hate: baby %p, flavor concept %d (flavor %d): %s%s%s", self, c, fi, what, tail, g_logged == HATE_MAX_LOGGED ? " (further answers are counted but not logged)" : "");
		}
		return true;
	}
	if (concept_is_food_kind(c) && (c < f.foodLo || c > f.foodHi)) {
		int fav, n, i; const int *list; bool hated;
		blk = *(char **)((char *)self + f.infoDisp);
		fav = real_fav(self, blk, FS_FOOD);
		hated = fav != -1 && fav != c && !concept_is_flavor(fav) && !concept_is_pair(fav);
		n = *(int *)(blk + f.foodCountDisp);
		list = *(const int **)(blk + f.foodListDisp);
		for (i = 0; !hated && i < n; i++) if (c == list[i]) hated = true;
		if (!hated && extra_listed(self, FS_HATE_FOOD, c)) hated = true;
		*answer = hated ? 1u : 0u;
		g_st.ourKindAsked++; if (hated) g_st.ourKindHated++;
		return true;
	}
	if (c >= f.foodLo && c <= f.foodHi) {
		int fav, n, i; const int *list; bool hated = false;
		blk = *(char **)((char *)self + f.infoDisp);
		fav = real_fav(self, blk, FS_FOOD);
		if (concept_is_flavor(fav) || concept_is_pair(fav)) {
			n = *(int *)(blk + f.foodCountDisp);
			list = *(const int **)(blk + f.foodListDisp);
			for (i = 0; i < n; i++) if (c == list[i]) { hated = true; break; }
			if (!hated && concept_pairs_on() && on_hated_foods(self, blk, concept_food_upgrade(c))) hated = true;
			*answer = hated ? 1u : 0u;
			g_st.kindListOnly++; if (!hated) g_st.kindSpared++;
			if (g_env.log && g_logged < HATE_MAX_LOGGED) {
				g_logged++;
				g_env.log("flavor hate: baby %p, food kind %d: her favorite food is the flavor concept %d, so only her hated list counts: %s%s", self, c, fav, hated ? "hated" : "not hated (stock: hated)",
				          g_logged == HATE_MAX_LOGGED ? " (further answers are counted but not logged)" : "");
			}
			return true;
		}
		if (fav != -1 && fav != *(int *)(blk + f.foodFavDisp)) {
			n = *(int *)(blk + f.foodCountDisp);
			list = *(const int **)(blk + f.foodListDisp);
			hated = fav != c;
			for (i = 0; !hated && i < n; i++) if (c == list[i]) hated = true;
			if (!hated && concept_pairs_on() && on_hated_foods(self, blk, concept_food_upgrade(c))) hated = true;
			*answer = hated ? 1u : 0u; g_st.kindStandIn++;
			return true;
		}
	}
	if (c >= f.toyLo && c <= f.toyHi && fs_live()) {
		int fav, n, i; const int *list; bool hated;
		blk = *(char **)((char *)self + f.infoDisp);
		fav = real_fav(self, blk, FS_TOY);
		if (fav != -1 && fav != *(int *)(blk + f.toyFavDisp)) {
			n = *(int *)(blk + f.toyCountDisp);
			list = *(const int **)(blk + f.toyListDisp);
			hated = fav != c;
			for (i = 0; !hated && i < n; i++) if (c == list[i]) hated = true;
			*answer = hated ? 1u : 0u; g_st.toyStandIn++;
			return true;
		}
	}
	return false;
}

static unsigned __fastcall wrapper(void *self, void *edx, int concept)
{
	unsigned answer = 0; bool done = false, faulted = false;
	if (g_on && self) {
		g_st.asked++;
		__try { done = decide(self, concept, &answer); }
		__except (EXCEPTION_EXECUTE_HANDLER) { done = false; faulted = true; g_st.fallbacks++; }
		if (done) return answer;
		if (!faulted) g_st.stockAnswered++;
	}
	if (!g_env.stock) return 0;
	return ((StockFn)g_env.stock)(self, edx, concept);
}

void *hate_wrapper(void) { return (void *)wrapper; }
