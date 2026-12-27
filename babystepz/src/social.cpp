#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <string.h>
#include "patch.h"
#include "social.h"

#pragma intrinsic(_ReturnAddress)

static SocialEnv   g_env;
static SocialStats g_st;
static bool        g_installed;
static bool        g_readsOn, g_meetOn, g_learnOn, g_driftOn;
static bool        g_affOn, g_grudgeOn;
static bool        g_throwTimeOn, g_turnOn, g_restartOn;
static bool        g_inTurn;
static bool        g_moodOn;
static bool        g_moodLikeOn;
static bool        g_followOn, g_eyesOn, g_partnerOn;
static SlotPatch   g_patch[4];
static unsigned    g_npatch;
static void       *g_origStamp, *g_origLocomote, *g_origPartner;
static void       *g_noticed;
static SocialStampCb g_stampCb;
static void stamp_cb_fault(unsigned code);

typedef int   (__fastcall *FnGet)(void *self, void *edx, void *other);
typedef void  (__fastcall *FnSet)(void *self, void *edx, void *other, unsigned value);
typedef void  (__fastcall *FnStamp)(void *self, void *edx, void *other, unsigned when);
typedef void *(__fastcall *FnThis)(void *self, void *edx);
typedef unsigned (__fastcall *FnBool)(void *self, void *edx);
typedef int   (__fastcall *FnStrength)(void *pers, void *edx, unsigned positive, unsigned small_);
typedef unsigned (__fastcall *FnAffGet)(void *pers, void *edx, const void *guid, AffDesc *d);
typedef void  (__fastcall *FnAffPut)(void *pers, void *edx, const void *guid, const AffDesc *d);
typedef unsigned (__fastcall *FnLinkCall)(void *pers, void *edx, const void *link);
typedef int   (__cdecl *FnRand2)(int lo, int hi);
typedef int   (__fastcall *FnAdj)(void *s, void *edx, int adj);
typedef void  (__fastcall *FnSearch)(void *gm, void *edx, int context, int event, void *s1, void *s2, unsigned flag);
typedef void  (__fastcall *FnSpriteArg)(void *self, void *edx, void *s);
typedef void  (__fastcall *FnIntArg)(void *self, void *edx, int n);
typedef int   (__fastcall *FnInt0)(void *self, void *edx);
typedef void *(__fastcall *FnPartner)(void *self, void *edx);
typedef unsigned (__fastcall *FnBoolSprite)(void *self, void *edx, void *s);
typedef void  (__fastcall *FnRelation)(void *self, void *edx, void *s, void *answer, unsigned b);

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define THROWS_MAX 4096

static const char *const PLAN_NAME[SP_COUNT] = { "bring", "face", "throw" };

static void guid_hex(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + g_env.offGuid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static void name_other(const void *s, char *out, unsigned cap)
{
	if (g_env.describe) g_env.describe(s, out, cap); else guid_hex(s, out, cap);
}

static bool is_baby(void *s)
{
	if (!s) return false;
	if (g_env.emptyCell && s == *g_env.emptyCell) return false;
	if (g_env.cursorCell && s == *g_env.cursorCell) return false;
	return (((FnBool)(*(void ***)s)[g_env.vslotIsBaby])(s, 0) & 0xFF) != 0;
}

static int raw_get(void *self, void *other)
{
	return ((FnGet)g_env.nowGet)(self, 0, other);
}

static void *personality_of(void *baby)
{
	return ((FnThis)(*(void ***)baby)[g_env.vslotGetPersonality])(baby, 0);
}

int social_affinity_type(int r, bool sameChrz)
{
	if (sameChrz) return r <= AFF_SAME_NEUTRAL_TO ? AFF_NEUTRAL : r <= AFF_SAME_BUDDY_TO ? AFF_BUDDY : AFF_ENEMY;
	return r <= AFF_DIFF_NEUTRAL_TO ? AFF_NEUTRAL : r <= AFF_DIFF_BUDDY_TO ? AFF_BUDDY : AFF_ENEMY;
}

static const char *const AFF_NAME[AFF_TYPES] = { "enemy", "neutral", "buddy" };
static const char *aff_name(int t) { return t >= 0 && t < AFF_TYPES ? AFF_NAME[t] : "odd"; }

static const void *guid_of(const void *s) { return (const char *)s + g_env.offGuid; }

struct LinkCall { void *fn, *pers; unsigned result; };
static void call_with_link(void *ctx, const void *link)
{
	LinkCall *c = (LinkCall *)ctx;
	c->result = ((FnLinkCall)c->fn)(c->pers, 0, link) & 0xFF;
}
static bool link_call(void *fn, void *pers, void *other, unsigned *result)
{
	LinkCall c; c.fn = fn; c.pers = pers; c.result = 0;
	if (!g_env.withLink(other, call_with_link, &c)) return false;
	if (result) *result = c.result;
	return true;
}

static unsigned g_noLinkLogged;
static void follow_known(void *self, void *other, int raw, const char *why);

static void no_link(void)
{
	g_st.noLink++;
	if (!g_noLinkLogged++ && g_env.log)
		g_env.log("baby affinity: no link could be built to call DoIKnowOfSprite or LearnAboutSprite (M1 is not installed), so no row is rolled (logged once; affinity_learn_about=0 rolls rows without them)");
}

static int aff_row_guid(void *pers, const void *guid, AffDesc *perm, AffDesc *temp)
{
	char *m = (char *)((FnThis)g_env.fnGetMatrix)(pers, 0), *rows, *r; int n, k;
	if (!m) return -1;
	rows = AT(m, g_env.offAffRows, char *); n = AT(m, g_env.offAffRowCount, int);
	if (n <= 0) return -1;
	if (!rows || n > 65536) {
		if (g_st.oddRows++ == 0 && g_env.log) g_env.log("baby affinity: a matrix's affinity rows read %d at %p, which does not look like a table; treated as no row (logged once)", n, rows);
		return -1;
	}
	for (k = 0; k < n; k++) {
		r = rows + k * g_env.affRowSize;
		if (memcmp(r, guid, 16)) continue;
		if (perm) *perm = AT(r, g_env.offAffRowPerm, AffDesc);
		if (temp) *temp = AT(r, g_env.offAffRowTemp, AffDesc);
		return AT(r, g_env.offAffRowFlag, unsigned char) ? 1 : 0;
	}
	return -1;
}

static int aff_row(void *pers, const void *other, AffDesc *perm, AffDesc *temp)
{
	return aff_row_guid(pers, guid_of(other), perm, temp);
}

static int aff_fresh(void *self, void *pers, void *other, const char *why)
{
	AffDesc d, perm, temp; int r = 0, mine = 0, theirs = 0, flag; char me[40], o[120];
	d.type = AFF_NEUTRAL; d.modifier = 0; perm = d; temp = d;
	if (other != self) {
		r      = ((FnRand2)g_env.fnRand2)(AFF_ROLL_LO, AFF_ROLL_HI);
		mine   = ((FnAdj)(*(void ***)self)[g_env.vslotGetAdjValue])(self, 0, AFF_ADJ_CHRZ);
		theirs = ((FnAdj)(*(void ***)other)[g_env.vslotGetAdjValue])(other, 0, AFF_ADJ_CHRZ);
		d.type = social_affinity_type(r, mine == theirs);
	}
	if (g_env.affinityLearnAbout && !link_call(g_env.fnLearnAbout, pers, other, NULL)) { no_link(); return -1; }
	flag = aff_row(pers, other, &perm, &temp);
	if (flag > 0) {
		((FnAffPut)g_env.fnResetAffinity)(pers, 0, guid_of(other), &temp);
		((FnAffPut)g_env.fnSetAffinity)(pers, 0, guid_of(other), &d);
		((FnAffPut)g_env.fnSetTempAffinity)(pers, 0, guid_of(other), &temp);
		g_st.keptTemporary++;
	} else
		((FnAffPut)g_env.fnSetAffinity)(pers, 0, guid_of(other), &d);
	g_st.rolled[d.type]++;
	if (g_env.note) {
		guid_hex(self, me, sizeof(me)); name_other(other, o, sizeof(o));
		g_env.note("affinity_row,%s,other=[%s],why=%s,roll=%d,chrz=%d/%d,type=%s,learned=%d,was=%s,temporary_kept=%s",
		           me, o, why, r, mine, theirs, aff_name(d.type), g_env.affinityLearnAbout ? 1 : 0,
		           flag < 0 ? "no_row" : aff_name(perm.type), flag > 0 ? aff_name(temp.type) : "none");
	}
	return d.type;
}

static void aff_meet(void *self, void *other)
{
	void *pers; unsigned knows = 1; AffDesc d;
	g_st.affStamps++;
	if (other == self || !is_baby(other)) { g_st.affNotBaby++; return; }
	pers = personality_of(self);
	if (!pers) { g_st.affNoPersonality++; return; }
	if (g_env.affinityLearnAbout) {
		if (!link_call(g_env.fnDoIKnow, pers, other, &knows)) { no_link(); return; }
		if (!knows) { g_st.affUnknown++; if (aff_fresh(self, pers, other, "not_known") >= 0) follow_known(self, other, raw_get(self, other), "rolled"); }
	}
	d.type = AFF_NEUTRAL; d.modifier = 0;
	if (!(((FnAffGet)g_env.fnGetAffinity)(pers, 0, guid_of(other), &d) & 0xFF)) {
		g_st.affNoRow++;
		if (aff_fresh(self, pers, other, "no_row") >= 0) follow_known(self, other, raw_get(self, other), "rolled");
		return;
	}
	if (knows) g_st.affHasRow++;
}

static void aff_fault(unsigned code)
{
	g_affOn = false; g_st.affFaults++;
	if (g_env.log) g_env.log("baby affinity: exception 0x%08X after a FaceToFace stamp; affinity rows are OFF for the rest of this session (rows already written stay)", code);
	if (g_env.note) g_env.note("fault,,piece=affinity_rows,code=%08X,note=no more rows are rolled this session", code);
}

static const AffDesc GRUDGE = { AFF_ENEMY, 0 };
enum GrudgeOp { GR_FLAG, GR_SET, GR_CLEAR };

static void note_grudge(void *self, void *other, const char *why, const char *outcome, int permType)
{
	char me[40], o[120];
	if (!g_env.note) return;
	guid_hex(self, me, sizeof(me)); name_other(other, o, sizeof(o));
	g_env.note("grudge,%s,other=[%s],why=%s,outcome=%s,permanent=%s", me, o, why, outcome, permType < 0 ? "no_row" : aff_name(permType));
}

static int grudge_body(GrudgeOp op, void *self, void *other, const char *why)
{
	void *pers = personality_of(self); AffDesc perm, temp; int flag;
	if (!pers) { g_st.grudgeNoPersonality++; return -1; }
	perm.type = -1; perm.modifier = 0; temp.type = -1; temp.modifier = 0;
	flag = aff_row(pers, other, &perm, &temp);
	switch (op) {
	case GR_FLAG:
		if (flag > 0 && temp.type != AFF_ENEMY) {
			g_st.grudgeNotEnemy++;
			if (!g_followOn) {
				((FnAffPut)g_env.fnResetAffinity)(pers, 0, guid_of(other), &temp);
				g_st.grudgeNotEnemyCleared++;
				note_grudge(self, other, why, "cleared_not_enemy", perm.type);
			}
			return 0;
		}
		return flag;
	case GR_SET:
		if (flag > 0 && temp.type == AFF_ENEMY) return 1;
		if (flag < 0) {
			if (aff_fresh(self, pers, other, "grudge") < 0) { g_st.grudgeNoRow++; note_grudge(self, other, why, "no_row", -1); return -1; }
			g_st.grudgeRowRolled++;
			aff_row(pers, other, &perm, NULL);
		}
		((FnAffPut)g_env.fnSetTempAffinity)(pers, 0, guid_of(other), &GRUDGE);
		g_st.grudgeSet++;
		note_grudge(self, other, why, "set", perm.type);
		return 1;
	case GR_CLEAR:
		if (flag <= 0) return flag;
		((FnAffPut)g_env.fnResetAffinity)(pers, 0, guid_of(other), &GRUDGE);
		g_st.grudgeCleared++;
		note_grudge(self, other, why, "cleared", perm.type);
		return 0;
	}
	return -1;
}

static int grudge(GrudgeOp op, void *self, void *other, const char *why)
{
	int out = -1; unsigned code = 0;
	if (!g_grudgeOn) return -1;
	__try { out = grudge_body(op, self, other, why); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_grudgeOn = false; g_st.grudgeFaults++; out = -1;
		if (g_env.log) g_env.log("baby affinity: exception 0x%08X keeping a grudge; the grudge in the save is OFF for the rest of this session (dislikes work as M4.1 built them)", code);
		if (g_env.note) g_env.note("fault,,piece=grudge_in_save,code=%08X,note=grudges are not kept in the save this session", code);
	}
	return out;
}

struct Pair { unsigned char me[16], other[16]; unsigned lastUse; unsigned char used, dislikes, waitNoted; };
static Pair     g_pair[512];
static unsigned g_pairClock;

static Pair *pair_of(const void *self, const void *other, bool *fresh)
{
	const unsigned char *a = (const unsigned char *)self + g_env.offGuid, *b = (const unsigned char *)other + g_env.offGuid;
	unsigned i, oldest = 0;
	*fresh = false;
	for (i = 0; i < sizeof(g_pair) / sizeof(g_pair[0]); i++) {
		Pair &p = g_pair[i];
		if (p.used && *(const unsigned *)p.me == *(const unsigned *)a && !memcmp(p.me, a, 16) && !memcmp(p.other, b, 16)) {
			p.lastUse = ++g_pairClock;
			return &p;
		}
	}
	for (i = 0; i < sizeof(g_pair) / sizeof(g_pair[0]); i++) {
		if (!g_pair[i].used) { oldest = i; break; }
		if (g_pair[i].lastUse < g_pair[oldest].lastUse) oldest = i;
	}
	if (g_pair[oldest].used) g_st.evicted++;
	Pair &p = g_pair[oldest];
	memcpy(p.me, a, 16); memcpy(p.other, b, 16);
	p.used = 1; p.dislikes = 0; p.waitNoted = 0; p.lastUse = ++g_pairClock;
	*fresh = true;
	return &p;
}

static void note_state(void *self, void *other, int raw, bool dislikes, const char *why)
{
	char me[40], o[120];
	if (!g_env.note) return;
	guid_hex(self, me, sizeof(me)); name_other(other, o, sizeof(o));
	g_env.note("liking_state,%s,other=[%s],stored=%d,now=%s,why=%s", me, o, raw, dislikes ? "dislikes" : "likes", why);
}

static int followed_type(int raw, bool dislikes)
{
	return dislikes ? AFF_ENEMY : raw >= g_env.strongLine ? AFF_BUDDY : AFF_NEUTRAL;
}

static void follow_fault(unsigned code)
{
	g_followOn = false; g_st.followFaults++;
	if (g_env.log) g_env.log("baby affinity: exception 0x%08X bringing a row's type up to date; the type following the liking (M4.11 (a)) is OFF for the rest of this session (types already written stay)", code);
	if (g_env.note) g_env.note("fault,,piece=affinity_follows_liking,code=%08X,note=row types stop following the liking this session", code);
}

static void guid_hex_raw(const void *guid, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g = (const unsigned char *)guid;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static void follow_body(void *self, void *other, int raw, bool dislikes, const char *why)
{
	void *pers; AffDesc perm, temp, d; int flag, want; char me[40], o[120];
	pers = personality_of(self);
	if (!pers) { g_st.followNoPersonality++; return; }
	perm.type = temp.type = -1; perm.modifier = temp.modifier = 0;
	flag = aff_row(pers, other, &perm, &temp);
	if (flag < 0) { g_st.followNoRow++; return; }
	want = followed_type(raw, dislikes);
	if (flag > 0 && temp.type == want) { g_st.followSame++; return; }
	d.type = want; d.modifier = 0;
	((FnAffPut)g_env.fnSetTempAffinity)(pers, 0, guid_of(other), &d);
	g_st.followWritten[want]++;
	if (g_env.note) {
		guid_hex(self, me, sizeof(me)); name_other(other, o, sizeof(o));
		g_env.note("affinity_type,%s,other=[%s],why=%s,liking=%d,type=%s,was=%s,permanent=%s", me, o, why, raw, aff_name(want),
		           flag > 0 ? aff_name(temp.type) : "unset", aff_name(perm.type));
	}
}

static void follow(void *self, void *other, int raw, bool dislikes, const char *why)
{
	unsigned code = 0;
	if (!g_followOn) return;
	__try { follow_body(self, other, raw, dislikes, why); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { follow_fault(code); }
}

static Pair *find_pair(const void *self, const void *other)
{
	const unsigned char *a = (const unsigned char *)self + g_env.offGuid, *b = (const unsigned char *)other + g_env.offGuid;
	unsigned i;
	for (i = 0; i < sizeof(g_pair) / sizeof(g_pair[0]); i++) {
		Pair &p = g_pair[i];
		if (p.used && !memcmp(p.me, a, 16) && !memcmp(p.other, b, 16)) return &p;
	}
	return NULL;
}

static void follow_known(void *self, void *other, int raw, const char *why)
{
	Pair *p;
	if (!g_followOn || !g_readsOn || raw < 0) return;
	p = find_pair(self, other);
	if (!p) { g_st.followUnread++; return; }
	follow(self, other, raw, p->dislikes != 0, why);
}

static void drift_follow_body(void *baby, const void *guid, int raw)
{
	void *pers; AffDesc temp, d; int flag; char me[40], o[40];
	pers = personality_of(baby);
	if (!pers) { g_st.followNoPersonality++; return; }
	temp.type = -1; temp.modifier = 0;
	flag = aff_row_guid(pers, guid, NULL, &temp);
	if (flag < 0) { g_st.followNoRow++; return; }
	if (flag == 0 || temp.type != AFF_BUDDY) { g_st.followSame++; return; }
	d.type = AFF_NEUTRAL; d.modifier = 0;
	((FnAffPut)g_env.fnSetTempAffinity)(pers, 0, guid, &d);
	g_st.followWritten[AFF_NEUTRAL]++; g_st.followDrift++;
	if (g_env.note) {
		guid_hex(baby, me, sizeof(me)); guid_hex_raw(guid, o, sizeof(o));
		g_env.note("affinity_type,%s,other=[%s],why=drift,liking=%d,type=neutral,was=buddy,permanent=-", me, o, raw);
	}
}

static void drift_follow(void *baby, const void *guid, int raw)
{
	unsigned code = 0;
	if (!g_followOn) return;
	__try { drift_follow_body(baby, guid, raw); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { follow_fault(code); }
}

static int answer(void *self, void *other, int raw)
{
	bool fresh; Pair *p = pair_of(self, other, &fresh); int flag; const char *why = NULL;
	if (fresh) {
		flag = grudge(GR_FLAG, self, other, "first_read");
		if (flag > 0 && raw >= g_env.dislikeRelease) {
			p->dislikes = 0; g_st.grudgeReleasedAtLoad++;
			note_state(self, other, raw, false, "first_read_grudge_released");
			if (!g_followOn) grudge(GR_CLEAR, self, other, "first_read_at_release");
			why = "first_read_grudge_released";
		} else if (flag > 0) {
			p->dislikes = 1; g_st.grudgeAtLoad++;
			note_state(self, other, raw, true, "first_read_grudge");
			why = "first_read_grudge";
		} else {
			p->dislikes = raw <= g_env.dislikeLine;
			note_state(self, other, raw, p->dislikes != 0, "first_read");
			if (p->dislikes) grudge(GR_SET, self, other, "first_read");
			why = "first_read";
		}
		g_st.firstReads++;
		if (p->dislikes) g_st.firstDislikes++;
	} else if (p->dislikes && raw >= g_env.dislikeRelease) {
		p->dislikes = 0; g_st.toLike++;
		note_state(self, other, raw, false, "rose_to_release");
		if (!g_followOn) grudge(GR_CLEAR, self, other, "rose_to_release");
		why = "rose_to_release";
	} else if (!p->dislikes && raw <= g_env.dislikeLine) {
		p->dislikes = 1; g_st.toDislike++;
		note_state(self, other, raw, true, "fell_to_line");
		grudge(GR_SET, self, other, "fell_to_line");
		why = "fell_to_line";
	}
	if (why) follow(self, other, raw, p->dislikes != 0, why);
	if (p->dislikes) { if (raw > 0) g_st.answeredZero++; return 0; }
	return raw;
}

static void read_fault(unsigned code)
{
	g_readsOn = false; g_st.readFaults++;
	if (g_env.log) g_env.log("baby liking: exception 0x%08X answering a relationship read; the reads part is OFF for the rest of this session (slot 471 now answers the stored value, as stock)", code);
	if (g_env.note) g_env.note("fault,,piece=liking_reads,code=%08X,note=reads answer the stored value for this session", code);
}

static void turn_hook(void *a, void *b);

static int __fastcall get_hook(void *self, void *, void *other)
{
	int raw = raw_get(self, other), out = raw; unsigned code = 0; void *ra = _ReturnAddress(), *above;
	g_st.reads++;
	if (!g_readsOn) return raw;
	if (raw < 0) { g_st.neverMet++; return raw; }
	__try { out = answer(self, other, raw); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { read_fault(code); out = raw; }
	if (out == 0 && g_readsOn && (g_turnOn || g_restartOn)) {
		if (g_env.callerAbove && (above = g_env.callerAbove(g_env.slotGet)) != NULL) ra = above;
		if (ra == g_env.genReturn) turn_hook(self, other);
	}
	return out;
}

static bool game_dislikes(void *self, void *other, int raw)
{
	return g_readsOn ? answer(self, other, raw) == 0 : raw == 0;
}

static void step(void *learner, void *target, unsigned positive, unsigned small_, const char *why, bool fromMeeting)
{
	int raw, s, nv; void *pers; char me[40], o[120]; const char *out;
	if (g_env.isInfant && (g_env.isInfant(learner) || g_env.isInfant(target))) { g_st.infantPairs++; return; }
	raw = raw_get(learner, target);
	if (raw < 0)        { g_st.notMet++; out = "not_met";        s = 0; nv = raw; goto note; }
	if (raw > 100)      { g_st.odd++;    out = "odd_value";      s = 0; nv = raw; goto note; }
	pers = ((FnThis)(*(void ***)learner)[g_env.vslotGetPersonality])(learner, 0);
	if (!pers)          { g_st.noPersonality++; out = "no_personality"; s = 0; nv = raw; goto note; }
	s  = ((FnStrength)g_env.fnStrength)(pers, 0, positive, small_) * g_env.stepScale;
	nv = raw + s;
	if (nv < 0) nv = 0; else if (nv > 100) nv = 100;
	if (fromMeeting) g_st.meetSteps++; else g_st.learnSteps++;
	if (nv == raw) { g_st.atLimit++; out = "at_limit"; goto note; }
	((FnSet)(*(void ***)learner)[g_env.slotSet])(learner, 0, target, (unsigned)nv);
	if (nv > raw) g_st.up++; else g_st.down++;
	out = "moved";
note:
	if (g_env.note) {
		guid_hex(learner, me, sizeof(me)); name_other(target, o, sizeof(o));
		g_env.note("liking,%s,other=[%s],why=%s,positive=%u,small=%u,before=%d,after=%d,step=%d,outcome=%s",
		           me, o, why, positive, small_, raw, nv, s, out);
	}
	if (out[0] == 'm') follow_known(learner, target, nv, "step");
}

struct Enc { unsigned char me[16], other[16]; int plan; unsigned last, lastUse; unsigned char used; };
static Enc      g_enc[256];
static unsigned g_encClock;

static Enc *enc_of(const void *self, const void *other, int plan, bool *fresh)
{
	const unsigned char *a = (const unsigned char *)self + g_env.offGuid, *b = (const unsigned char *)other + g_env.offGuid;
	unsigned i, oldest = 0;
	*fresh = false;
	for (i = 0; i < sizeof(g_enc) / sizeof(g_enc[0]); i++) {
		Enc &e = g_enc[i];
		if (e.used && e.plan == plan && !memcmp(e.me, a, 16) && !memcmp(e.other, b, 16)) { e.lastUse = ++g_encClock; return &e; }
	}
	for (i = 0; i < sizeof(g_enc) / sizeof(g_enc[0]); i++) {
		if (!g_enc[i].used) { oldest = i; break; }
		if (g_enc[i].lastUse < g_enc[oldest].lastUse) oldest = i;
	}
	Enc &e = g_enc[oldest];
	memcpy(e.me, a, 16); memcpy(e.other, b, 16);
	e.plan = plan; e.used = 1; e.last = 0; e.lastUse = ++g_encClock;
	*fresh = true;
	return &e;
}

static void *g_unknownRa[8];
static unsigned g_unknownLogged;

static void unknown_caller(void *self, void *ra)
{
	unsigned i; char me[40];
	g_st.unknownCaller++;
	for (i = 0; i < g_unknownLogged; i++) if (g_unknownRa[i] == ra) return;
	if (g_unknownLogged < sizeof(g_unknownRa) / sizeof(g_unknownRa[0])) g_unknownRa[g_unknownLogged++] = ra;
	if (g_env.log) g_env.log("baby liking: a slot-474 stamp returned to %p, which is none of the three plans' calls; no step (tools\\check_relationship_calls.py found only three in the exe, so something else is calling the slot)", ra);
	if (g_env.note) { guid_hex(self, me, sizeof(me)); g_env.note("liking_meeting,%s,plan=unknown,caller=%p,outcome=unknown_caller", me, ra); }
}

static void meet(void *self, void *other, void *ra)
{
	int plan = -1, i, raw; bool fresh; Enc *e; unsigned now; char me[40], o[120];
	for (i = 0; i < SP_COUNT; i++) if (ra == g_env.planReturn[i]) plan = i;
	if (plan < 0) { unknown_caller(self, ra); return; }
	g_st.byPlan[plan]++;
	if (!g_env.plan[plan]) { g_st.planOff++; return; }
	if (other == self || !is_baby(other)) { g_st.notBaby++; return; }
	now = g_env.now();
	e = enc_of(self, other, plan, &fresh);
	if (!fresh && now - e->last <= g_env.encounterGap) { e->last = now; g_st.debounced++; return; }
	e->last = now;
	g_st.encounters[plan]++;
	if (g_env.note) {
		guid_hex(self, me, sizeof(me)); name_other(other, o, sizeof(o));
		g_env.note("liking_meeting,%s,plan=%s,other=[%s],outcome=encounter", me, PLAN_NAME[plan], o);
	}
	switch (plan) {
	case SP_BRING:
		step(self, other, 1, 1, "brought_a_thing_to", true);
		step(other, self, 1, 0, "was_brought_a_thing_by", true);
		break;
	case SP_THROW:
		step(other, self, 0, 0, "was_thrown_at_by", true);
		break;
	case SP_FACE:
		raw = raw_get(self, other);
		if (raw < 0) { g_st.notMet++; break; }
		if (!game_dislikes(self, other, raw)) {
			step(self, other, 1, 1, "met_friendly", true);
			step(other, self, 1, 1, "was_met_friendly_by", true);
		} else
			step(other, self, 0, 1, "was_met_unfriendly_by", true);
		break;
	}
}

static void meet_fault(unsigned code)
{
	g_meetOn = false; g_st.meetFaults++;
	if (g_env.log) g_env.log("baby liking: exception 0x%08X after an interaction stamp; the meetings part is OFF for the rest of this session (slot 474 still stamps, as stock)", code);
	if (g_env.note) g_env.note("fault,,piece=liking_meetings,code=%08X,note=meetings off for this session", code);
}

#define ENC_MOOD SP_COUNT

static void mood_side(void *who, void *whom, unsigned now, const char *plan)
{
	int raw; bool fresh; Enc *e; double frac, amount = 0.0; const char *out; char me[40], o[120];
	g_st.moodSides++;
	raw = raw_get(who, whom);
	if (raw < 0) { g_st.moodNotMet++; return; }
	if (!game_dislikes(who, whom, raw)) { g_st.moodLikes++; return; }
	e = enc_of(who, whom, ENC_MOOD, &fresh);
	if (!fresh && now - e->last <= g_env.encounterGap) { e->last = now; g_st.moodDebounced++; return; }
	e->last = now;
	frac = raw >= g_env.dislikeLine ? 0.0 : (double)(g_env.dislikeLine - raw) / g_env.dislikeLine;
	if (g_env.onDisliked(who, frac, true, &amount)) { g_st.moodDropped++; out = "dropped"; }
	else                                            { g_st.moodNotMoved++; out = "mood_off"; }
	if (g_env.note) {
		guid_hex(who, me, sizeof(me)); name_other(whom, o, sizeof(o));
		g_env.note("mood_dislike,%s,what=baby,other=[%s],via=%s,liking=%d,fraction=%.3f,amount=%.2f,outcome=%s",
		           me, o, plan, raw, frac, amount, out);
	}
}

static void mood_meet(void *self, void *other, void *ra)
{
	int plan = -1, i; unsigned now;
	for (i = 0; i < SP_COUNT; i++) if (ra == g_env.planReturn[i]) plan = i;
	if (plan < 0 || other == self || !is_baby(other)) { g_st.moodNotPlan++; return; }
	now = g_env.now();
	mood_side(self, other, now, PLAN_NAME[plan]);
	mood_side(other, self, now, PLAN_NAME[plan]);
}

static void mood_fault(unsigned code)
{
	g_moodOn = false; g_st.moodFaults++;
	if (g_env.log) g_env.log("baby liking: exception 0x%08X in the mood from disliked babies; that part is OFF for the rest of this session (slot 474 still stamps, as stock)", code);
	if (g_env.note) g_env.note("fault,,piece=mood_from_disliked_babies,code=%08X,note=disliked babies no longer move the mood this session", code);
}

#define ENC_MOOD_LIKE (SP_COUNT + 1)

static void like_side(void *who, void *whom, unsigned now, const char *plan)
{
	int raw; bool fresh; Enc *e; double frac, amount = 0.0; const char *out; char me[40], o[120];
	g_st.likeSides++;
	raw = raw_get(who, whom);
	if (raw < 0) { g_st.likeNotMet++; return; }
	if (raw < g_env.likeLine || game_dislikes(who, whom, raw)) { g_st.likeBelow++; return; }
	frac = g_env.likeLine >= 100 ? 1.0 : (double)(raw - g_env.likeLine) / (100 - g_env.likeLine);
	if (frac > 1.0) frac = 1.0;
	if (!(frac > 0.0)) { g_st.likeAtLine++; return; }
	e = enc_of(who, whom, ENC_MOOD_LIKE, &fresh);
	if (!fresh && now - e->last <= g_env.encounterGap) { e->last = now; g_st.likeDebounced++; return; }
	e->last = now;
	if (g_env.onLiked(who, frac, &amount)) { g_st.likeRaised++; out = "raised"; }
	else                                   { g_st.likeNotMoved++; out = "mood_off"; }
	if (g_env.note) {
		guid_hex(who, me, sizeof(me)); name_other(whom, o, sizeof(o));
		g_env.note("mood_like,%s,what=baby,other=[%s],via=%s,liking=%d,fraction=%.3f,amount=%.2f,outcome=%s",
		           me, o, plan, raw, frac, amount, out);
	}
}

static void like_meet(void *self, void *other, void *ra)
{
	int plan = -1, i; unsigned now;
	for (i = 0; i < SP_COUNT; i++) if (ra == g_env.planReturn[i]) plan = i;
	if (plan < 0 || other == self || !is_baby(other)) return;
	now = g_env.now();
	like_side(self, other, now, PLAN_NAME[plan]);
	like_side(other, self, now, PLAN_NAME[plan]);
}

static void like_fault(unsigned code)
{
	g_moodLikeOn = false; g_st.likeFaults++;
	if (g_env.log) g_env.log("baby liking: exception 0x%08X in the mood from liked babies; that part is OFF for the rest of this session (slot 474 still stamps, as stock)", code);
	if (g_env.note) g_env.note("fault,,piece=mood_from_liked_babies,code=%08X,note=liked babies no longer move the mood this session", code);
}

enum { TT_NO_TIME, TT_NOT_BABY, TT_NO_TABLE, TT_EMPTY, TT_OTHER_GUID, TT_TIME_SET, TT_REASONS };
static const char *const TT_WHY[TT_REASONS] = {
	"no_time", "not_a_baby", "no_table", "empty_table", "last_record_names_another", "time_already_set" };
static unsigned g_ttLogged;

static void throw_time(void *self, void *other, unsigned when)
{
	void *pi; char *recs, *rec; int n, why; char me[40], o[120];
	g_st.throwStamps++;
	if (!when)                                                  why = TT_NO_TIME;
	else if (other == self || !is_baby(other))                  why = TT_NOT_BABY;
	else if ((pi = AT(self, g_env.offPetzInfo, void *)) == NULL) why = TT_NO_TABLE;
	else {
		recs = AT(pi, g_env.offThrows, char *); n = AT(pi, g_env.offThrowCount, int);
		if (!recs || n <= 0 || n > THROWS_MAX) why = TT_EMPTY;
		else {
			rec = recs + (unsigned)(n - 1) * g_env.recordSize;
			if (memcmp(rec, (const char *)other + g_env.offGuid, 16)) why = TT_OTHER_GUID;
			else if (AT(rec, g_env.offThrowTime, unsigned))           why = TT_TIME_SET;
			else {
				AT(rec, g_env.offThrowTime, unsigned) = when;
				g_st.throwTimeSet++;
				if (g_env.note) {
					guid_hex(self, me, sizeof(me)); name_other(other, o, sizeof(o));
					g_env.note("throw_time,%s,other=[%s],time=%u,records=%d,outcome=set", me, o, when, n);
				}
				return;
			}
		}
	}
	g_st.throwTimeRefused++;
	if (g_ttLogged & (1u << why)) return;
	g_ttLogged |= 1u << why;
	if (g_env.log) g_env.log("baby liking: a throw's time was not written (%s): nothing is written in this case; logged once a session per reason", TT_WHY[why]);
	if (g_env.note) { guid_hex(self, me, sizeof(me)); g_env.note("throw_time,%s,outcome=refused,why=%s", me, TT_WHY[why]); }
}

static void throw_time_fault(unsigned code)
{
	g_throwTimeOn = g_turnOn = g_restartOn = false; g_st.throwTimeFaults++;
	if (g_env.log) g_env.log("baby liking: exception 0x%08X writing a throw's time; the throw's time (M4.12 part 1) is OFF for the rest of this session, and so are the turn and the restart (parts 2 and 3), which need it", code);
	if (g_env.note) g_env.note("fault,,piece=throw_time,code=%08X,note=throw records keep the stock 0 this session; the turn and the restart are off too", code);
}

int social_age_minutes(unsigned now, unsigned t)
{
	return (int)(((double)(long)now - (double)(long)t) / 60.0);
}

static bool newest_throw(void *x, void *y, unsigned *t)
{
	void *pi = AT(x, g_env.offPetzInfo, void *); char *recs; int n, i; const char *g = (const char *)y + g_env.offGuid;
	if (!pi) return false;
	recs = AT(pi, g_env.offThrows, char *); n = AT(pi, g_env.offThrowCount, int);
	if (!recs || n <= 0 || n > THROWS_MAX) return false;
	for (i = n - 1; i >= 0; i--) {
		const char *rec = recs + (unsigned)i * g_env.recordSize;
		if (!memcmp(rec, g, 16)) { *t = AT(rec, g_env.offThrowTime, unsigned); return true; }
	}
	return false;
}

static void note_turn(void *a, void *b, int mine, int theirs, const char *outcome)
{
	char me[40], o[120];
	if (!g_env.note) return;
	guid_hex(a, me, sizeof(me)); name_other(b, o, sizeof(o));
	g_env.note("throw_turn,%s,other=[%s],mine=%d,theirs=%d,outcome=%s", me, o, mine, theirs, outcome);
}

static bool request(void *a, void *b, int mine, int theirs, const char *outcome)
{
	void *gm = AT(a, g_env.offGoalManager, void *); FnSearch search;
	if (!gm) { g_st.turnNoManager++; note_turn(a, b, mine, theirs, "no_goal_manager"); return false; }
	search = (FnSearch)(*(void ***)gm)[g_env.gmSlotSearch];
	note_turn(a, b, mine, theirs, outcome);
	search(gm, 0, g_env.searchContext, g_env.searchEvent, *g_env.emptyCell, b, 0);
	return true;
}

static void turn(void *a, void *b)
{
	unsigned now, tMine = 0, tTheirs = 0; bool hasMine, hasTheirs, fresh; int mine, theirs, rawBA; Pair *p;
	g_st.turnReads++;
	now = g_env.wallNow();
	hasMine   = newest_throw(a, b, &tMine);
	hasTheirs = newest_throw(b, a, &tTheirs);
	mine   = hasMine   ? social_age_minutes(now, tMine)   : -1;
	theirs = hasTheirs ? social_age_minutes(now, tTheirs) : -1;
	if (mine == -1 || (theirs != -1 && mine > theirs && theirs > g_env.stockWait)) { g_st.turnStockGoes++; return; }
	rawBA = raw_get(b, a);
	if (rawBA >= 0 && game_dislikes(b, a, rawBA)) {
		if (!(hasTheirs && tMine == 0 && tTheirs == 0)) { g_st.turnMutual++; return; }
		if (!g_restartOn) { g_st.turnPartOff++; return; }
		if (request(a, b, mine, theirs, "restart")) g_st.turnRestart++;
		return;
	}
	if (theirs != -1) {
		if (mine > theirs) g_st.turnStockWaits++;
		else               g_st.turnS2++;
		return;
	}
	if (!g_turnOn) { g_st.turnPartOff++; return; }
	if (mine >= g_env.throwTurnMin) { if (request(a, b, mine, theirs, "requested")) g_st.turnRequested++; return; }
	g_st.turnWaiting++;
	p = pair_of(a, b, &fresh);
	if (!p->waitNoted) { p->waitNoted = 1; note_turn(a, b, mine, theirs, "waiting"); }
}

static void turn_fault(unsigned code)
{
	g_turnOn = g_restartOn = false; g_st.turnFaults++;
	if (g_env.log) g_env.log("baby liking: exception 0x%08X at the throw's turn; the turn and the restart (M4.12 parts 2 and 3) are OFF for the rest of this session (GenerateNewGoal's own rule goes on)", code);
	if (g_env.note) g_env.note("fault,,piece=throw_turn,code=%08X,note=the turn and the restart are off this session", code);
}

static void turn_hook(void *a, void *b)
{
	unsigned code = 0;
	if (g_inTurn) { g_st.turnNested++; return; }
	g_inTurn = true;
	__try { turn(a, b); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { turn_fault(code); }
	g_inTurn = false;
}

static void __fastcall stamp_hook(void *self, void *, void *other, unsigned when)
{
	void *ra = _ReturnAddress(), *above; unsigned code = 0; bool inf;
	((FnStamp)g_origStamp)(self, 0, other, when);
	g_st.stamps++;
	if (!g_meetOn && !g_affOn && !g_throwTimeOn && !g_moodOn && !g_moodLikeOn && !g_stampCb) return;
	if (g_env.callerAbove && (above = g_env.callerAbove(g_env.slotStamp)) != NULL) ra = above;
	inf = g_env.isInfant && (g_env.isInfant(self) || (other && g_env.isInfant(other)));
	if (inf) g_st.infantPairs++;
	if (!inf && g_throwTimeOn && ra == g_env.planReturn[SP_THROW]) {
		__try { throw_time(self, other, when); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { throw_time_fault(code); }
	}
	if (!inf && g_affOn && ra == g_env.planReturn[SP_FACE]) {
		__try { aff_meet(self, other); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { aff_fault(code); }
	}
	if (!inf && g_meetOn) {
		__try { meet(self, other, ra); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { meet_fault(code); }
	}
	if (!inf && g_moodOn) {
		__try { mood_meet(self, other, ra); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { mood_fault(code); }
	}
	if (!inf && g_moodLikeOn) {
		__try { like_meet(self, other, ra); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { like_fault(code); }
	}
	if (g_stampCb && (ra == g_env.planReturn[SP_BRING] || ra == g_env.planReturn[SP_FACE])) {
		__try { g_stampCb(self, other, ra == g_env.planReturn[SP_BRING] ? SP_BRING : SP_FACE); }
		__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { stamp_cb_fault(code); }
	}
}

void social_reinforced(void *baby, void *s1, void *s2, unsigned positive, unsigned small_, const char *source)
{
	void *in[2]; unsigned i, code = 0;
	g_st.learnCalls++;
	if (!g_learnOn) return;
	if (source && !strcmp(source, "emotion_from_goal")) { g_st.fromGoalSkipped++; return; }
	in[0] = s1; in[1] = s2;
	__try {
		for (i = 0; i < 2; i++) {
			void *s = in[i];
			if (!s || s == baby || (i == 1 && s == s1)) continue;
			if (!is_baby(s)) continue;
			step(baby, s, positive ? 1u : 0u, small_ ? 1u : 0u, source ? source : "learned", false);
		}
	}
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_learnOn = false; g_st.learnFaults++;
		if (g_env.log) g_env.log("baby liking: exception 0x%08X after a reinforcement; the learning part is OFF for the rest of this session (learning itself carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=liking_learning,code=%08X,note=learning no longer moves likings this session", code);
	}
}

static void drift(void *baby, unsigned n)
{
	bool heal = n % g_env.healRatio == 0, fade = n % g_env.fadeRatio == 0, sfade = n % g_env.strongFadeRatio == 0;
	char *pi, *recs; int count, k, healed = 0, faded = 0, sfaded = 0, odd = 0; char me[40];
	if (!heal && !fade && !sfade) return;
	pi = AT(baby, g_env.offPetzInfo, char *);
	if (!pi) { g_st.noPetzInfo++; return; }
	recs = AT(pi, g_env.offRecords, char *); count = AT(pi, g_env.offRecordCount, int);
	if (count <= 0) return;
	if (!recs || count > 4096) {
		if (g_st.driftOdd++ == 0 && g_env.log) g_env.log("baby liking: a baby's relationship table has %d records at %p, which does not look like one; drift skips it (logged once)", count, recs);
		return;
	}
	for (k = 0; k < count; k++) {
		int *v = (int *)(recs + k * g_env.recordSize + g_env.offValue);
		if (*v < 0 || *v > 100) { odd++; continue; }
		if (*v < 50) { if (heal) { (*v)++; healed++; } }
		else if (*v >= g_env.strongLine) {
			if (sfade) {
				(*v)--; sfaded++;
				if (*v < g_env.strongLine) drift_follow(baby, recs + k * g_env.recordSize + g_env.offRecordGuid, *v);
			}
		}
		else if (*v > 50) { if (fade) { (*v)--; faded++; } }
	}
	g_st.healed += healed; g_st.faded += faded; g_st.strongFaded += sfaded; g_st.odd += odd;
	if (g_env.note && (healed || faded || sfaded)) {
		guid_hex(baby, me, sizeof(me));
		g_env.note("liking_drift,%s,interval_no=%u,records=%d,healed=%d,faded=%d,strong_faded=%d,odd=%d", me, n, count, healed, faded, sfaded, odd);
	}
}

void social_interval(void *baby, unsigned intervalNo)
{
	unsigned code = 0;
	g_st.intervals++;
	if (!g_driftOn || !baby || !intervalNo) return;
	__try { drift(baby, intervalNo); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_driftOn = false; g_st.driftFaults++;
		if (g_env.log) g_env.log("baby liking: exception 0x%08X in the drift; the drift part is OFF for the rest of this session (forgetting carries on)", code);
		if (g_env.note) g_env.note("fault,,piece=liking_drift,code=%08X,note=likings stop drifting this session", code);
	}
}

static void eyes_fault(unsigned code)
{
	g_eyesOn = false; g_st.eyesFaults++;
	if (g_env.log) g_env.log("baby affinity: exception 0x%08X making mean eyes; mean eyes (M4.11) are OFF for the rest of this session (face-to-faces set off as stock)", code);
	if (g_env.note) g_env.note("fault,,piece=liking_mean_eyes,code=%08X,note=no more mean eyes this session", code);
}

static void eyes_body(void *self, void *other)
{
	void *pers; AffDesc d; int tired; char me[40], o[120];
	g_st.eyesCalls++;
	if (other == self || !is_baby(other)) { g_st.eyesNotBaby++; return; }
	pers = personality_of(self);
	if (!pers) { g_st.eyesNoPersonality++; return; }
	d.type = AFF_NEUTRAL; d.modifier = 0;
	if (!(((FnAffGet)g_env.fnGetAffinity)(pers, 0, guid_of(other), &d) & 0xFF)) { g_st.eyesNoRow++; return; }
	if (d.type != AFF_ENEMY) { g_st.eyesNotEnemy++; return; }
	tired = ((FnInt0)(*(void ***)self)[g_env.vslotTiredLevel])(self, 0);
	((FnIntArg)(*(void ***)self)[g_env.vslotEyesMean])(self, 0, tired);
	g_st.eyesMean++;
	if (g_env.note) {
		guid_hex(self, me, sizeof(me)); name_other(other, o, sizeof(o));
		g_env.note("mean_eyes,%s,other=[%s],tired=%d", me, o, tired);
	}
}

static void __fastcall locomote_hook(void *self, void *, void *other)
{
	void *ra = _ReturnAddress(), *above; unsigned code = 0;
	if (g_eyesOn) {
		if (g_env.callerAbove && (above = g_env.callerAbove(g_env.slotLocomote)) != NULL) ra = above;
		if (ra == g_env.faceSetOffReturn) {
			__try { eyes_body(self, other); }
			__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { eyes_fault(code); }
		}
	}
	((FnSpriteArg)g_origLocomote)(self, 0, other);
}

int social_partner_pool(bool useLiking, int liking, bool dislikes, int type, int strongLine)
{
	if (type == AFF_ENEMY) return -1;
	if (!useLiking) return type == AFF_BUDDY ? PP_LIKED : PP_NEUTRAL;
	if (liking < 0) return PP_NEUTRAL;
	if (dislikes) return -1;
	return liking >= strongLine ? PP_LIKED : PP_NEUTRAL;
}

static int partner_total(const int share[PP_POOLS], const bool have[PP_POOLS])
{
	int k, total = 0;
	for (k = 0; k < PP_POOLS; k++) if (have[k]) total += share[k];
	return total;
}

int social_partner_roll(const int share[PP_POOLS], const bool have[PP_POOLS], unsigned r)
{
	int k, x, total = partner_total(share, have);
	if (total <= 0) return -1;
	x = (int)(r % (unsigned)total);
	for (k = 0; k < PP_POOLS; k++) {
		if (!have[k]) continue;
		if (x < share[k]) return k;
		x -= share[k];
	}
	return -1;
}

static const char *const POOL_NAME[PP_POOLS] = { "hand", "neutral", "liked" };
#define PARTNER_MAX 32
static unsigned g_partnerOddLogged;

static void partner_fault(unsigned code)
{
	g_partnerOn = false; g_st.partnerFaults++;
	if (g_env.log) g_env.log("baby affinity: exception 0x%08X choosing a play partner; the play partner (M4.11) is OFF for the rest of this session (Bring goes to the baby the game noticed, as stock)", code);
	if (g_env.note) g_env.note("fault,,piece=bring_play_partner,code=%08X,note=Bring is stock this session", code);
}

static bool partner_dislikes(void *self, void *other, int raw)
{
	bool out = false; unsigned code = 0;
	if (!g_readsOn || raw < 0) return false;
	__try { out = answer(self, other, raw) == 0; }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { read_fault(code); out = false; }
	return out;
}

static void name_partner(void *s, char *out, unsigned cap)
{
	if (!s) { _snprintf(out, cap, "none"); out[cap - 1] = 0; }
	else if (g_env.cursorCell && s == *g_env.cursorCell) { _snprintf(out, cap, "hand"); out[cap - 1] = 0; }
	else name_other(s, out, cap);
}

static void *pick_body(void *self)
{
	void *pool[PP_POOLS][PARTNER_MAX], *hand, *chosen = NULL, **items; int n[PP_POOLS] = { 0, 0, 0 };
	bool have[PP_POOLS]; int count, k, kind, raw, type, roll, total, draw = -1, out = 0, skipped = 0;
	unsigned char rel[64]; unsigned r; char me[40], no[120], ch[120];
	g_st.partnerAsked++;
	hand = g_env.cursorCell ? *g_env.cursorCell : NULL;
	if (hand && g_env.emptyCell && hand == *g_env.emptyCell) hand = NULL;
	if (hand && (((FnBoolSprite)(*(void ***)self)[g_env.vslotFeelOK])(self, 0, hand) & 0xFF)) pool[PP_HAND][n[PP_HAND]++] = hand;
	items = AT(g_env.fastList, g_env.offListData, void **); count = AT(g_env.fastList, g_env.offListCount, int);
	if (count < 0 || count > 4096 || (count && !items)) {
		g_st.partnerOddList++;
		if (!g_partnerOddLogged++ && g_env.log) g_env.log("baby affinity: Oberon's sprite list reads %d at %p, which does not look like one; no baby is weighed as a play partner (logged once)", count, items);
		count = 0;
	}
	for (k = 0; k < count; k++) {
		void *b = items[k];
		if (!b || b == self || !is_baby(b)) continue;
		if ((((FnBool)(*(void ***)b)[g_env.vslotBehindDoor])(b, 0) & 0xFF)) { g_st.partnerDoor++; continue; }
		if ((((FnBool)(*(void ***)b)[g_env.vslotDependent])(b, 0) & 0xFF)) { g_st.partnerDependent++; continue; }
		if (!(((FnBoolSprite)(*(void ***)self)[g_env.vslotFeelOK])(self, 0, b) & 0xFF)) { g_st.partnerNotOK++; continue; }
		memset(rel, 0, sizeof(rel));
		((FnRelation)(*(void ***)self)[g_env.vslotRelationship])(self, 0, b, rel, 0);
		type = AT(rel, g_env.offRelType, int);
		raw = raw_get(self, b);
		{
			bool dis = partner_dislikes(self, b, raw);
			kind = social_partner_pool(g_readsOn, raw, dis, type, g_env.strongLine);
		}
		if (kind < 0) { g_st.partnerEnemies++; out++; continue; }
		if (n[kind] < PARTNER_MAX) pool[kind][n[kind]++] = b; else skipped++;
	}
	for (k = 0; k < PP_POOLS; k++) have[k] = n[k] > 0;
	r = g_env.random();
	total = partner_total(g_env.partnerShare, have);
	if (total > 0) draw = (int)(r % (unsigned)total);
	roll = social_partner_roll(g_env.partnerShare, have, r);
	if (roll >= 0) { chosen = pool[roll][g_env.random() % (unsigned)n[roll]]; g_st.partnerChose[roll]++; }
	else g_st.partnerNone++;
	if (g_env.note) {
		guid_hex(self, me, sizeof(me)); name_partner(g_noticed, no, sizeof(no)); name_partner(chosen, ch, sizeof(ch));
		g_env.note("play_partner,%s,noticed=[%s],hand=%d,neutral=%d,liked=%d,left_out=%d,over_max=%d,draw=%d/%d,pool=%s,chose=[%s]",
		           me, no, n[PP_HAND], n[PP_NEUTRAL], n[PP_LIKED], out, skipped, draw, total, roll >= 0 ? POOL_NAME[roll] : "none", ch);
	}
	return chosen;
}

static void *__fastcall partner_hook(void *self, void *)
{
	void *out = NULL; unsigned code = 0;
	if (!g_partnerOn) return ((FnPartner)g_origPartner)(self, 0);
	__try { out = pick_body(self); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { partner_fault(code); out = NULL; }
	return out;
}

static unsigned g_bringNoLinkLogged;

static bool bring_body(void *baby, void *token)
{
	void *noticed, *partner, *link; const char *outcome; bool drop = false; char me[40], no[120], pa[120];
	noticed = AT(token, g_env.offTokenSprite2, void *);
	g_noticed = noticed;
	partner = ((FnPartner)(*(void ***)baby)[g_env.slotPartner])(baby, 0);
	g_noticed = NULL;
	if (!g_partnerOn) return false;
	if (!partner) { g_st.bringDropped++; outcome = "dropped"; drop = true; }
	else if (partner == noticed) { g_st.bringSame++; outcome = "same"; }
	else {
		link = (char *)token + g_env.offTokenLink2;
		if (!g_env.assignLink(link, partner)) {
			g_st.bringNoLink++; outcome = "no_link";
			if (!g_bringNoLinkLogged++ && g_env.log) g_env.log("baby affinity: Bring's target could not be set (M1 is not installed, so there is no link assignment); Bring goes to the baby the game noticed (logged once)");
		} else { g_st.bringSwapped++; outcome = "swapped"; }
	}
	if (g_env.note) {
		guid_hex(baby, me, sizeof(me)); name_partner(noticed, no, sizeof(no)); name_partner(partner, pa, sizeof(pa));
		g_env.note("bring_partner,%s,noticed=[%s],partner=[%s],outcome=%s", me, no, pa, outcome);
	}
	return drop;
}

bool social_bring_add(void *baby, void *token)
{
	bool drop = false; unsigned code = 0;
	if (!g_installed || !g_partnerOn || !baby || !token) return false;
	g_st.bringAdds++;
	__try { drop = bring_body(baby, token); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { g_noticed = NULL; partner_fault(code); drop = false; }
	return drop;
}

void social_partner_off(void) { g_partnerOn = false; }

void social_m411_state(bool *follow_, bool *eyes, bool *partner)
{
	if (follow_) *follow_ = g_installed && g_followOn;
	if (eyes)    *eyes    = g_installed && g_eyesOn;
	if (partner) *partner = g_installed && g_partnerOn;
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

bool social_install(const SocialEnv &env, char *why, unsigned cap)
{
	PatchResult r; unsigned i; bool anyPlan = false, aff = env.affinityRows, gr = env.grudgeInSave;
	bool tt = env.throwTime, tu = env.throwTurn, rs = env.throwRestart, mo = env.moodFromBabies, ml = env.moodFromLiked;
	bool fo = env.followLiking, ey = env.meanEyes, pp = env.playPartner;
	if (g_installed) return refuse(why, cap, "already installed");
	for (i = 0; i < SP_COUNT; i++) anyPlan = anyPlan || env.plan[i];
	if (!env.reads && !(env.meetings && anyPlan) && !env.fromLearning && !env.drift && !aff && !gr && !tt && !mo && !ml && !fo && !ey && !pp)
		return refuse(why, cap, "no part is switched on");
	if (fo && (!env.reads || !aff || !gr)) return refuse(why, cap, "affinity_follows_liking (M4.11 (a)) needs the reads part, affinity rows and the grudge in the save");
	if (fo && (!env.offPetzInfo || !env.offRecords || !env.offRecordCount || !env.recordSize || env.offRecordGuid + 16 > env.recordSize))
		return refuse(why, cap, "affinity_follows_liking: the relationship record's GUID offset is missing");
	if (ey && (!env.fnGetAffinity || env.slotLocomote >= env.nslots || !env.slotLocomote || !env.nowLocomote || !env.faceSetOffReturn || !env.vslotEyesMean || !env.vslotTiredLevel))
		return refuse(why, cap, "liking_mean_eyes: GetAffinity, slot 507's stock function, FaceToFace's return address or a called slot is missing");
	if (pp && (env.slotPartner >= env.nslots || !env.slotPartner || !env.nowPartner || !env.vslotFeelOK || !env.vslotRelationship || !env.vslotDependent || !env.vslotBehindDoor))
		return refuse(why, cap, "bring_play_partner: slot 642's stock function or a called slot is missing");
	if (pp && (!env.relSize || env.relSize > 64 || env.offRelType + 4 > env.relSize || !env.fastList || !env.cursorCell || !env.emptyCell ||
	           !env.offTokenSprite2 || !env.offTokenLink2 || !env.assignLink || !env.random))
		return refuse(why, cap, "bring_play_partner: GetSpriteRelationship's answer, the sprite list, the hand, the token's second link, the link assignment or the random source is missing");
	if (pp) {
		int sum = 0;
		for (i = 0; i < PP_POOLS; i++) { if (env.partnerShare[i] < 0 || env.partnerShare[i] > 100) return refuse(why, cap, "partner_hand_pct, partner_neutral_pct and partner_liked_pct must each be from 0 to 100"); sum += env.partnerShare[i]; }
		if (sum != 100) return refuse(why, cap, "partner_hand_pct + partner_neutral_pct + partner_liked_pct must add up to 100");
	}
	if ((env.drift || fo || pp) && !(env.strongLine > 50 && env.strongLine <= 100)) return refuse(why, cap, "strong_liking_line must be more than 50 and at most 100");
	if (mo && (!env.onDisliked || !env.nowStamp || !env.planReturn[SP_BRING] || !env.planReturn[SP_FACE] || !env.planReturn[SP_THROW]))
		return refuse(why, cap, "the mood from disliked babies: M7's mood_disliked, the stamp's stock function or a plan's return address is missing");
	if (ml && (!env.onLiked || !env.nowStamp || !env.planReturn[SP_BRING] || !env.planReturn[SP_FACE] || !env.planReturn[SP_THROW]))
		return refuse(why, cap, "the mood from liked babies: M7's mood_liked, the stamp's stock function or a plan's return address is missing");
	if (ml && !(env.likeLine > env.dislikeRelease && env.likeLine <= 100))
		return refuse(why, cap, "the mood from liked babies: mood_like_line must be above the dislike release and at most 100");
	if ((tu || rs) && (!tt || !env.reads)) return refuse(why, cap, "the throw's turn and restart (M4.12 parts 2 and 3) need the throw's time (part 1) and the reads part");
	if (tt && (!env.nowStamp || !env.planReturn[SP_THROW] || !env.offPetzInfo || !env.offThrows || !env.offThrowCount || env.recordSize < 16 || env.offThrowTime < 16 || env.offThrowTime + 4 > env.recordSize))
		return refuse(why, cap, "the throw's time: the stamp's stock function, the throw plan's return address or the throw table's layout is missing");
	if ((tu || rs) && (!env.genReturn || !env.offGoalManager || !env.gmSlotSearch || !env.wallNow || !env.emptyCell))
		return refuse(why, cap, "the throw's turn: GenerateNewGoal's return address, the GoalManager, SearchAndAddGoal's slot, the wall clock or g_EmptySprite is missing");
	if (tu && !(env.throwTurnMin >= 1 && env.throwTurnMin <= 1440)) return refuse(why, cap, "throw_turn_min must be a whole number of minutes from 1 to 1440");
	if (gr && !env.reads) return refuse(why, cap, "grudge_in_save: the grudge lives in the reads' dislike state, and the reads part is off");
	if ((aff || gr) && (!env.fnGetAffinity || !env.fnSetAffinity || !env.fnSetTempAffinity || !env.fnResetAffinity || !env.fnGetMatrix || !env.fnRand2 || !env.vslotGetAdjValue))
		return refuse(why, cap, "affinity: a Personality affinity call, GetMatrix, rand2 or GetAdjValue's slot is missing");
	if ((aff || gr) && (!env.affRowSize || !env.offAffRowCount || env.offAffRowPerm + 8 > env.affRowSize || env.offAffRowTemp + 8 > env.affRowSize || env.offAffRowFlag >= env.affRowSize || env.affRowSize < 16))
		return refuse(why, cap, "affinity: the row layout is missing");
	if ((aff || gr) && env.affinityLearnAbout && (!env.fnDoIKnow || !env.fnLearnAbout || !env.withLink))
		return refuse(why, cap, "affinity: DoIKnowOfSprite, LearnAboutSprite or the link builder is missing (affinity_learn_about=0 does without them)");
	if (aff && (!env.nowStamp || !env.planReturn[SP_FACE])) return refuse(why, cap, "affinity rows: the stamp's stock function or FaceToFace's return address is missing");
	if (!env.vtable || !env.nslots || !env.now) return refuse(why, cap, "no vtable or no clock");
	if (!env.nowGet || !env.offGuid || !env.vslotIsBaby || !env.vslotGetPersonality) return refuse(why, cap, "the getter, the GUID offset or a called slot is missing");
	if (env.slotGet >= env.nslots || env.slotSet >= env.nslots || env.slotStamp >= env.nslots) return refuse(why, cap, "a relationship slot is past the table");
	if ((env.meetings || env.fromLearning) && !env.fnStrength) return refuse(why, cap, "CalcReinforcementStrength not resolved");
	if (env.meetings && anyPlan && !env.nowStamp) return refuse(why, cap, "meetings: the stamp's stock function is missing");
	if (env.meetings) for (i = 0; i < SP_COUNT; i++) if (env.plan[i] && !env.planReturn[i]) return refuse(why, cap, "meetings: a plan's return address is missing");
	if (env.drift && (!env.offPetzInfo || !env.offRecords || !env.offRecordCount || !env.recordSize || env.offValue + 4 > env.recordSize))
		return refuse(why, cap, "drift: the relationship table's layout is missing");
	if (!(env.dislikeLine >= 0 && env.dislikeLine < env.dislikeRelease && env.dislikeRelease <= 100))
		return refuse(why, cap, "dislike_line and dislike_release must satisfy 0 <= line < release <= 100");
	if (env.stepScale < 1 || env.stepScale > 100) return refuse(why, cap, "relationship_step_scale must be a whole number from 1 to 100");
	if (env.drift && (env.healRatio < 1 || env.fadeRatio < 1 || env.strongFadeRatio < 1))
		return refuse(why, cap, "grudge_heal_ratio, liking_fade_ratio and strong_liking_fade_ratio must each be at least 1");

	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_pair, 0, sizeof(g_pair)); memset(g_enc, 0, sizeof(g_enc));
	g_pairClock = g_encClock = 0; g_unknownLogged = 0; g_noLinkLogged = 0; g_ttLogged = 0; g_inTurn = false;
	g_partnerOddLogged = 0; g_bringNoLinkLogged = 0; g_noticed = NULL;
	memset(g_patch, 0, sizeof(g_patch)); g_npatch = 0; g_origStamp = g_origLocomote = g_origPartner = NULL;
	if (env.reads) {
		SlotPatch &p = g_patch[g_npatch++];
		p.name = "GetRelationshipValueToOtherBaby (liking reads, the throw's turn)"; p.slot = env.slotGet; p.expect = env.nowGet; p.replacement = (void *)get_hook;
	}
	if ((env.meetings && anyPlan) || aff || tt || mo || ml) {
		SlotPatch &p = g_patch[g_npatch++];
		p.name = "SetWhenLastInteractedWithOtherBaby (liking meetings, affinity rows, the throw's time, the mood)"; p.slot = env.slotStamp; p.expect = env.nowStamp;
		p.replacement = (void *)stamp_hook; p.savedOrig = &g_origStamp;
	}
	if (ey) {
		SlotPatch &p = g_patch[g_npatch++];
		p.name = "LocomoteToSprite1 (mean eyes)"; p.slot = env.slotLocomote; p.expect = env.nowLocomote;
		p.replacement = (void *)locomote_hook; p.savedOrig = &g_origLocomote;
	}
	if (pp) {
		SlotPatch &p = g_patch[g_npatch++];
		p.name = "FindPlayPartner (the play partner)"; p.slot = env.slotPartner; p.expect = env.nowPartner;
		p.replacement = (void *)partner_hook; p.savedOrig = &g_origPartner;
	}
	g_readsOn = env.reads; g_meetOn = env.meetings && anyPlan; g_learnOn = env.fromLearning; g_driftOn = env.drift;
	g_affOn = aff; g_grudgeOn = gr;
	g_throwTimeOn = tt; g_turnOn = tu; g_restartOn = rs; g_moodOn = mo; g_moodLikeOn = ml;
	g_followOn = fo; g_eyesOn = ey; g_partnerOn = pp;
	if (g_npatch) {
		r = patch_slots_install(env.vtable, env.nslots, g_patch, g_npatch, why, cap);
		if (r != PATCH_OK) {
			g_npatch = 0; g_readsOn = g_meetOn = g_learnOn = g_driftOn = g_affOn = g_grudgeOn = false;
			g_throwTimeOn = g_turnOn = g_restartOn = g_moodOn = g_moodLikeOn = false;
			g_followOn = g_eyesOn = g_partnerOn = false;
			return false;
		}
	}
	g_installed = true;
	return true;
}

void *social_slot_value(unsigned slot)
{
	unsigned i;
	if (!g_installed) return NULL;
	for (i = 0; i < g_npatch; i++) if (g_patch[i].slot == slot) return g_patch[i].replacement;
	return NULL;
}

bool social_holds(SocialAbove above, char *why, unsigned cap)
{
	unsigned i; void *cur;
	if (!g_installed) return refuse(why, cap, "not installed");
	if (!g_npatch || patch_slots_hold(g_env.vtable, g_env.nslots, g_patch, g_npatch, why, cap)) { if (why && cap) why[0] = 0; return true; }
	for (i = 0; i < g_npatch; i++) {
		if (g_patch[i].slot >= g_env.nslots) return false;
		cur = g_env.vtable[g_patch[i].slot];
		if (cur == g_patch[i].replacement) continue;
		if (above && above(g_patch[i].slot, cur) == g_patch[i].replacement) continue;
		if (why && cap) {
			_snprintf(why, cap, "slot %u (%s) holds %p, ours is %p%s", g_patch[i].slot, g_patch[i].name, cur,
			          g_patch[i].replacement, above ? ", and it is not a Memoryz hook that calls ours" : "");
			why[cap - 1] = 0;
		}
		return false;
	}
	if (why && cap) why[0] = 0;
	return true;
}

void social_state(bool *reads, bool *meetings, bool *fromLearning, bool *drift_)
{
	if (reads)        *reads        = g_installed && g_readsOn;
	if (meetings)     *meetings     = g_installed && g_meetOn;
	if (fromLearning) *fromLearning = g_installed && g_learnOn;
	if (drift_)       *drift_       = g_installed && g_driftOn;
}

void social_affinity_state(bool *rows, bool *grudge_)
{
	if (rows)    *rows    = g_installed && g_affOn;
	if (grudge_) *grudge_ = g_installed && g_grudgeOn;
}

void social_throw_state(bool *throwTime, bool *turn_, bool *restart)
{
	if (throwTime) *throwTime = g_installed && g_throwTimeOn;
	if (turn_)     *turn_     = g_installed && g_turnOn;
	if (restart)   *restart   = g_installed && g_restartOn;
}

bool social_mood_live(void) { return g_installed && g_moodOn; }
bool social_mood_like_live(void) { return g_installed && g_moodLikeOn; }

bool social_affinity_for_pull(void *baby, void *other, double *aff)
{
	int raw; double v = 0.0; Pair *p; bool dislikes;
	if (!g_installed || !baby || !other || !aff || baby == other) return false;
	raw = raw_get(baby, other);
	if (raw < 0 || raw > 100) { *aff = 0.0; return true; }
	if (!g_readsOn) dislikes = raw == 0;
	else if ((p = find_pair(baby, other)) != NULL) dislikes = p->dislikes != 0;
	else dislikes = raw <= g_env.dislikeLine;
	if (dislikes) {
		v = SOCIAL_DISLIKE_BASE;
		if (g_env.dislikeLine > 0 && raw < g_env.dislikeLine) v += (1.0 - SOCIAL_DISLIKE_BASE) * (g_env.dislikeLine - raw) / g_env.dislikeLine;
		if (v > 1.0) v = 1.0;
		*aff = -v;
		return true;
	}
	if (g_env.likeLine > 0 && raw >= g_env.likeLine) {
		v = g_env.likeLine >= 100 ? 1.0 : (double)(raw - g_env.likeLine) / (100 - g_env.likeLine);
		if (v > 1.0) v = 1.0;
	}
	*aff = v;
	return true;
}

bool social_liking_of(void *baby, void *other, int *raw, bool *dislikes)
{
	int r; Pair *p;
	if (!g_installed || !baby || !other || baby == other || !raw) return false;
	r = raw_get(baby, other);
	*raw = r;
	if (dislikes) {
		if (r < 0 || r > 100) *dislikes = false;
		else if (!g_readsOn) *dislikes = r == 0;
		else if ((p = find_pair(baby, other)) != NULL) *dislikes = p->dislikes != 0;
		else *dislikes = r <= g_env.dislikeLine;
	}
	return true;
}

static void move_answer(void *baby, void *other, int nv, bool *dislikes)
{
	unsigned code = 0;
	__try { (void)answer(baby, other, nv); Pair *p = find_pair(baby, other); if (p && dislikes) *dislikes = p->dislikes != 0; }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { read_fault(code); }
}

bool social_liking_move(void *baby, void *other, int delta, const char *why, int *before, int *after, bool *dislikes)
{
	int raw, nv; char me[40], o[120];
	if (before) *before = -1;
	if (after) *after = -1;
	if (dislikes) *dislikes = false;
	if (!g_installed || !baby || !other || baby == other) return false;
	if (g_env.isInfant && (g_env.isInfant(baby) || g_env.isInfant(other))) { g_st.infantPairs++; return false; }
	raw = raw_get(baby, other);
	if (before) *before = raw;
	if (raw < 0 || raw > 100) return false;
	nv = raw + delta;
	if (nv < 0) nv = 0; else if (nv > 100) nv = 100;
	if (nv != raw) ((FnSet)(*(void ***)baby)[g_env.slotSet])(baby, 0, other, (unsigned)nv);
	if (after) *after = nv;
	if (dislikes) *dislikes = g_readsOn ? false : nv == 0;
	if (g_readsOn) move_answer(baby, other, nv, dislikes);
	if (g_env.note) {
		guid_hex(baby, me, sizeof(me)); name_other(other, o, sizeof(o));
		g_env.note("liking,%s,other=[%s],why=%s,positive=%u,small=0,before=%d,after=%d,step=%d,outcome=%s",
		           me, o, why ? why : "aggro", delta > 0 ? 1u : 0u, raw, nv, nv - raw, nv == raw ? "at_limit" : "moved");
	}
	return true;
}

void social_stats(SocialStats *out) { *out = g_st; }

void social_remove(void)
{
	if (g_installed && g_npatch) patch_slots_remove(g_env.vtable, g_env.nslots, g_patch, g_npatch);
	g_installed = false; g_readsOn = g_meetOn = g_learnOn = g_driftOn = g_affOn = g_grudgeOn = false; g_npatch = 0;
	g_origStamp = g_origLocomote = g_origPartner = NULL; g_noticed = NULL; g_stampCb = NULL;
	g_throwTimeOn = g_turnOn = g_restartOn = g_moodOn = g_moodLikeOn = false; g_inTurn = false;
	g_followOn = g_eyesOn = g_partnerOn = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_pair, 0, sizeof(g_pair)); memset(g_enc, 0, sizeof(g_enc));
	g_unknownLogged = 0; g_noLinkLogged = 0; g_ttLogged = 0; g_partnerOddLogged = 0; g_bringNoLinkLogged = 0;
}

static void stamp_cb_fault(unsigned code)
{
	g_stampCb = NULL;
	if (g_env.log) g_env.log("baby liking: exception 0x%08X in the nurturing look at a Bring's or a face-to-face's stamp; that look is OFF for the rest of this session (M4's own steps go on)", code);
	if (g_env.note) g_env.note("fault,,piece=nurture_stamp,code=%08X,note=the Bring ending and the visit's effects are off this session", code);
}

void social_set_stamp_cb(SocialStampCb cb) { g_stampCb = cb; }
bool social_stamp_live(void) { return g_installed && g_origStamp != NULL; }
bool social_is_baby(void *s) { return g_installed && is_baby(s); }

bool social_pair_view(void *self, void *other, int *raw, bool *dislikes, bool *grudgeOut)
{
	Pair *p; AffDesc perm, temp; void *pers; int flag;
	if (!g_installed || !self || !other || self == other || !raw || !dislikes || !grudgeOut) return false;
	*raw = raw_get(self, other); *dislikes = false; *grudgeOut = false;
	if (*raw >= 0 && *raw <= 100) {
		if (!g_readsOn) *dislikes = *raw == 0;
		else if ((p = find_pair(self, other)) != NULL) *dislikes = p->dislikes != 0;
		else *dislikes = *raw <= g_env.dislikeLine;
	}
	if (g_grudgeOn && (pers = personality_of(self)) != NULL) {
		perm.type = -1; perm.modifier = 0; temp.type = -1; temp.modifier = 0;
		flag = aff_row(pers, other, &perm, &temp);
		*grudgeOut = flag > 0 && temp.type == AFF_ENEMY;
	}
	return true;
}

bool social_step_by(void *learner, void *target, int delta, const char *why)
{
	int raw, nv; char me[40], o[120]; const char *out;
	if (!g_installed || !learner || !target || learner == target) return false;
	if (g_env.isInfant && (g_env.isInfant(learner) || g_env.isInfant(target))) { g_st.infantPairs++; return false; }
	raw = raw_get(learner, target);
	if (raw < 0 || raw > 100) return false;
	nv = raw + delta;
	if (nv < 0) nv = 0; else if (nv > 100) nv = 100;
	if (nv != raw) { ((FnSet)(*(void ***)learner)[g_env.slotSet])(learner, 0, target, (unsigned)nv); out = "moved"; if (nv > raw) g_st.up++; else g_st.down++; }
	else { out = "at_limit"; g_st.atLimit++; }
	if (g_env.note) {
		guid_hex(learner, me, sizeof(me)); name_other(target, o, sizeof(o));
		g_env.note("liking,%s,other=[%s],why=%s,positive=%u,small=0,before=%d,after=%d,step=%d,outcome=%s", me, o, why ? why : "nurture", delta > 0 ? 1u : 0u, raw, nv, delta, out);
	}
	if (nv != raw) follow_known(learner, target, nv, "step");
	return true;
}
