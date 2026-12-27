#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "conceptclass.h"
#include "favstore.h"
#include "favpick.h"

static FavPickEnv   g_env[2];
static bool         g_on[2];
static FavPickStats g_st[2];
static unsigned     g_logged[2];

typedef void (__fastcall *StockFn)(void *self, void *edx, unsigned arg);
typedef unsigned (__fastcall *HateFn)(void *self, void *edx, int concept);

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static unsigned rd32(const unsigned char *p) { unsigned v; memcpy(&v, p, 4); return v; }

static bool is_at(const unsigned char *body, unsigned len, unsigned at, const unsigned char *pat, unsigned n)
{
	return at <= len && n <= len - at && memcmp(body + at, pat, n) == 0;
}
static bool fits(unsigned len, unsigned at, unsigned n) { return at <= len && n <= len - at; }

bool favpick_read(const unsigned char *body, unsigned len, unsigned bodyAddr, const FavPickOffsets &o, FavPickFacts *f,
                  char *why, unsigned cap)
{
	static const unsigned char loOp[3]   = { 0xC7, 0x45, 0xF0 };
	static const unsigned char hiOp[3]   = { 0x83, 0x7D, 0xF0 };
	static const unsigned char hateOp[2] = { 0xFF, 0x92 };
	static const unsigned char hateTl[8] = { 0x25, 0xFF, 0x00, 0x00, 0x00, 0x85, 0xC0, 0x75 };
	static const unsigned char rngHd[2]  = { 0x50, 0x6A };
	static const unsigned char rngTl[3]  = { 0x83, 0xC4, 0x08 };
	static const unsigned char infoOp[2] = { 0x8B, 0x82 };
	static const unsigned char favOp[2]  = { 0x89, 0x91 };
	static const unsigned char tcHd[2]   = { 0x6A, 0x00 };
	static const unsigned char tcOp[2]   = { 0xFF, 0x15 };
	static const unsigned char tcTl[3]   = { 0x83, 0xC4, 0x04 };
	static const unsigned char info2Op[2] = { 0x8B, 0x88 };
	static const unsigned char timeOp[2] = { 0x89, 0x90 };
	static const unsigned char retOp[3]  = { 0xC2, 0x04, 0x00 };
	FavPickFacts t; int rel;
	if (!body || !f) return refuse(why, cap, "no body to read");
	if (len < 16 || len > 4096) return refuse(why, cap, "the pinned body is %u bytes", len);
	memset(&t, 0, sizeof(t));
	if (!is_at(body, len, o.lo, loOp, 3) || !fits(len, o.lo, 7)) return refuse(why, cap, "the loop's first concept (mov [ebp-10h], imm32) is not at +0x%X", o.lo);
	t.lo = (int)rd32(body + o.lo + 3);
	if (!is_at(body, len, o.hi, hiOp, 3) || !fits(len, o.hi, 5) || body[o.hi + 4] != 0x7F) return refuse(why, cap, "the loop's last concept (cmp [ebp-10h], imm8 / jg) is not at +0x%X", o.hi);
	t.hi = (int)body[o.hi + 3];
	if (t.lo <= 0 || t.hi <= t.lo || t.hi > 0x7F) return refuse(why, cap, "the loop runs %d..%d, not a concept range of an imm8 compare", t.lo, t.hi);
	if (!is_at(body, len, o.hate, hateOp, 2) || !fits(len, o.hate, 6 + 8) || !is_at(body, len, o.hate + 6, hateTl, 8)) return refuse(why, cap, "the hate test (call [edx+disp32], and eax,0xff, test, jne) is not at +0x%X", o.hate);
	t.hateSlot = rd32(body + o.hate + 2);
	if (t.hateSlot % 4 || t.hateSlot / 4 < 1 || t.hateSlot / 4 > 2000) return refuse(why, cap, "the hate test's displacement 0x%X is not a table slot", t.hateSlot);
	t.hateSlot /= 4;
	if (!fits(len, o.rng, 8) || o.rng < 3 || !is_at(body, len, o.rng - 3, rngHd, 2) || body[o.rng - 1] != 0x00 || body[o.rng] != 0xE8 || !is_at(body, len, o.rng + 5, rngTl, 3))
		return refuse(why, cap, "the draw (push n-1 / push 0 / call rel32 / add esp,8) is not at +0x%X", o.rng);
	rel = (int)rd32(body + o.rng + 1);
	t.rngAddr = bodyAddr + o.rng + 5 + (unsigned)rel;
	if (!is_at(body, len, o.info, infoOp, 2) || !fits(len, o.info, 6)) return refuse(why, cap, "the block pointer load (mov eax,[edx+disp32]) is not at +0x%X", o.info);
	t.infoDisp = rd32(body + o.info + 2);
	if (!is_at(body, len, o.info2, info2Op, 2) || !fits(len, o.info2, 6) || rd32(body + o.info2 + 2) != t.infoDisp) return refuse(why, cap, "the block pointer is not loaded the same way twice (+0x%X)", o.info2);
	if (!is_at(body, len, o.fav, favOp, 2) || !fits(len, o.fav, 6)) return refuse(why, cap, "the favorite store (mov [ecx+disp32], edx) is not at +0x%X", o.fav);
	t.favDisp = rd32(body + o.fav + 2);
	if (!is_at(body, len, o.time, timeOp, 2) || !fits(len, o.time, 6)) return refuse(why, cap, "the time store (mov [eax+disp32], edx) is not at +0x%X", o.time);
	t.timeDisp = rd32(body + o.time + 2);
	if (t.timeDisp != t.favDisp + 4) return refuse(why, cap, "the time is stored at +0x%X, not next to the favorite at +0x%X", t.timeDisp, t.favDisp);
	if (t.infoDisp < 0x100 || t.favDisp < 0x1000 || t.favDisp > 0x1000000) return refuse(why, cap, "the block offsets 0x%X / 0x%X are not what they should be", t.infoDisp, t.favDisp);
	if (o.timeCall < 2 || !fits(len, o.timeCall, 9) || !is_at(body, len, o.timeCall - 2, tcHd, 2) || !is_at(body, len, o.timeCall, tcOp, 2) || !is_at(body, len, o.timeCall + 6, tcTl, 3))
		return refuse(why, cap, "time(0) (push 0 / call [slot] / add esp,4) is not at +0x%X", o.timeCall);
	t.timeSlotAddr = rd32(body + o.timeCall + 2);
	if (o.ret + 3 != len || !is_at(body, len, o.ret, retOp, 3)) return refuse(why, cap, "the function does not end `ret 4` at +0x%X", o.ret);
	if (!(o.lo < o.hi && o.hi < o.hate && o.hate < o.rng && o.rng < o.info && o.info < o.fav && o.fav < o.timeCall && o.timeCall < o.info2 && o.info2 < o.time && o.time < o.ret))
		return refuse(why, cap, "the pinned patterns are not in the order loop, hate test, draw, favorite, time, return");
	*f = t;
	return true;
}

bool favpick_install(const FavPickEnv &env, char *why, unsigned cap)
{
	int k = (int)env.kind;
	if (k != FAV_TOY && k != FAV_FOOD) return refuse(why, cap, "there is no such favorite pick (%d)", k);
	g_on[k] = false;
	if (!env.stock || !env.rng || !env.timeSlot || !*env.timeSlot) return refuse(why, cap, "the stock function, the engine's random function and its time() are all needed");
	if (env.f.lo <= 0 || env.f.hi <= env.f.lo || env.f.hateSlot == 0 || env.f.infoDisp == 0 || env.f.favDisp == 0 || env.f.timeDisp != env.f.favDisp + 4) return refuse(why, cap, "the facts read from the body are not usable");
	if (!concept_class_ready()) return refuse(why, cap, "the concept classifier is not installed");
	if (k == FAV_TOY) {
		if (!concept_gate_on()) return refuse(why, cap, "the live toy gate is off (the startup scan found nothing, or was refused), so every toy concept counts as live, which is what the stock pick does: there is nothing to replace");
		if (!concept_range_is(CC_TOY, env.f.lo, env.f.hi)) return refuse(why, cap, "the classifier does not agree that the engine's loop range %d..%d is all toy concepts", env.f.lo, env.f.hi);
	} else {
		int foods[CC_TABLE_MAX];
		if (!concept_range_is(CC_FOOD_KIND, env.f.lo, env.f.hi)) return refuse(why, cap, "the classifier does not agree that the engine's loop range %d..%d is all food kinds", env.f.lo, env.f.hi);
		if (concept_foods(foods, CC_TABLE_MAX) <= (unsigned)(env.f.hi - env.f.lo + 1)) return refuse(why, cap, "no flavor concept is switched on, and no food of ours is carried by an installed toy, so the classifier's food list is the %d kinds the stock loop walks already: there is nothing to replace", env.f.hi - env.f.lo + 1);
	}
	g_env[k] = env;
	memset(&g_st[k], 0, sizeof(g_st[k])); g_st[k].last = -1; g_logged[k] = 0;
	g_on[k] = true;
	return true;
}

void favpick_reset(void)
{
	int k;
	for (k = 0; k < 2; k++) { g_on[k] = false; memset(&g_env[k], 0, sizeof(g_env[k])); memset(&g_st[k], 0, sizeof(g_st[k])); g_st[k].last = -1; g_logged[k] = 0; }
}
FavPickStats favpick_stats(FavKind kind) { return g_st[kind == FAV_FOOD ? 1 : 0]; }

static bool keepable(int k, const FavPickFacts &f, int c)
{
	return (c >= f.lo && c <= f.hi) || (k == FAV_TOY ? concept_is_toy(c) : concept_is_food_kind(c) || concept_is_pair(c));
}

static int liked_flavor_of(int c)
{
	int f = concept_flavor_index(c);
	if (f < 0) f = concept_pair_flavor(c);
	if (f < 0) f = concept_kind_flavor(c);
	return f;
}

static bool pick(int k, void *self, unsigned arg)
{
	const FavPickEnv &e = g_env[k];
	int list[CC_TABLE_MAX + 1], all[CC_TABLE_MAX], cand[CC_TABLE_MAX + 1], chosen, cur, t;
	unsigned nLive, nAll, n, i, j, kc = 0, likedOf = 0; bool kept = false;
	void **vt = *(void ***)self; HateFn hate = (HateFn)vt[e.f.hateSlot]; char *info;
	if (k == FAV_TOY) { nLive = concept_toys(list, CC_TABLE_MAX, true); nAll = concept_toys(all, CC_TABLE_MAX, false); }
	else nLive = nAll = concept_foods(list, CC_TABLE_MAX);
	info = *(char **)((char *)self + e.f.infoDisp);
	cur = fs_live() ? fs_favorite(self, k) : *(int *)(info + e.f.favDisp);
	if (k == FAV_FOOD && concept_food_upgrade(cur) != cur) {
		g_st[k].upgraded++; cur = concept_food_upgrade(cur);
	}
	n = nLive;
	if (cur != -1 && keepable(k, e.f, cur)) {
		for (i = 0; i < n && list[i] != cur; i++) {}
		if (i == n) {
			for (i = 0; i < n && list[i] < cur; i++) {}
			for (j = n; j > i; j--) list[j] = list[j - 1];
			list[i] = cur; n++; kept = true;
		}
	}
	for (i = 0; i < n; i++)
		if ((hate(self, 0, list[i]) & 0xFFu) == 0 && (cur == -1 || cur == list[i])) cand[kc++] = list[i];
	if (k == FAV_FOOD && cur == -1 && e.taste && kc > 0 && (arg & 0xFFu) != 0) {
		unsigned nl = 0; int fi, tv;
		for (i = 0; i < kc; i++) {
			fi = liked_flavor_of(cand[i]); tv = 0;
			if (fi >= 0 && e.taste(self, fi, &tv) >= 0 && tv > e.likedMin) cand[nl++] = cand[i];
		}
		if (nl > 0) { likedOf = kc; kc = nl; g_st[k].liked++; }
		else g_st[k].likedNone++;
	}
	if ((arg & 0xFFu) != 0 && kc > 0) {
		int idx = e.rng(0, (int)kc - 1);
		if (idx < 0 || idx >= (int)kc) return false;
		chosen = cand[idx];
	} else chosen = -1;
	if (fs_live()) fs_set_favorite(self, k, chosen);
	else { info = *(char **)((char *)self + e.f.infoDisp); *(int *)(info + e.f.favDisp) = chosen; }
	t = (*e.timeSlot)(0);
	info = *(char **)((char *)self + e.f.infoDisp);
	*(int *)(info + e.f.timeDisp) = t;
	g_st[k].picks++; g_st[k].dead += nAll - nLive; g_st[k].last = chosen;
	if (kept) g_st[k].kept++;
	if (chosen >= 0) g_st[k].drawn++; else g_st[k].none++;
	if (e.log && g_logged[k] < FAVPICK_MAX_LOGGED) {
		const char *more; g_logged[k]++;
		more = g_logged[k] == FAVPICK_MAX_LOGGED ? " (further picks are counted but not logged)" : "";
		if (k == FAV_TOY)
			e.log("live toy favorite: baby %p picks %s%d from %u toy concept%s (%u live, %u not carried by any installed toy, %u hated%s)%s",
			      self, chosen >= 0 ? "toy concept " : "no toy: ", chosen, kc, kc == 1 ? "" : "s", nLive, nAll - nLive, n - kc, kept ? ", her favorite is not live and is kept" : "", more);
		else
			e.log("live food favorite: baby %p picks %s%d from %u food concept%s (%u candidates, %u hated%s)%s",
			      self, chosen >= 0 ? "food concept " : "no food: ", chosen, kc, kc == 1 ? "" : "s", n, n - (likedOf ? likedOf : kc),
			      likedOf ? ", only the flavors she likes" : "", more);
	}
	return true;
}

template <int K> static void __fastcall wrapper_k(void *self, void *edx, unsigned arg)
{
	bool done = false;
	if (g_on[K] && self) {
		__try { done = pick(K, self, arg); }
		__except (EXCEPTION_EXECUTE_HANDLER) { done = false; }
	}
	if (!done && g_env[K].stock) { g_st[K].fallbacks++; ((StockFn)g_env[K].stock)(self, edx, arg); }
}

void *favpick_wrapper(FavKind kind) { return kind == FAV_FOOD ? (void *)wrapper_k<1> : (void *)wrapper_k<0>; }
