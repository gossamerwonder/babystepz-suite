#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "emotion.h"

static EmotionEnv   g_env;
static EmotionStats g_st;
static bool         g_installed, g_on, g_teachOn;
static SlotPatch    g_patch[1 + EH_COUNT];
static const unsigned NPATCH = 1 + EH_COUNT;

static const char *const HANDLER_NAME[EH_COUNT] = { "Happy", "Sad", "Angry" };

typedef void (__fastcall *FnTok)(void *self, void *edx, void *tok);
typedef void (__fastcall *FnDelAll)(void *gm, void *edx, void *sprite, unsigned force);
typedef void *(__fastcall *FnGet)(void *self, void *edx);
typedef void  (__fastcall *FnThis)(void *self, void *edx);
typedef void  (__fastcall *FnThisArg)(void *self, void *edx, void *arg);
typedef void  (__fastcall *FnReinforce)(void *pers, void *edx, const void *tok, unsigned positive, unsigned small_);

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

static void label(const void *s, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0; const unsigned char *g;
	if (!s)                                         { _snprintf(out, cap, "none");   out[cap - 1] = 0; return; }
	if (g_env.emptyCell  && s == *g_env.emptyCell)  { _snprintf(out, cap, "empty");  out[cap - 1] = 0; return; }
	if (g_env.cursorCell && s == *g_env.cursorCell) { _snprintf(out, cap, "cursor"); out[cap - 1] = 0; return; }
	g = (const unsigned char *)s + OFF_Sprite_GUID;
	for (i = 0; i < 16 && o + 3 < cap; i++) { out[o++] = D[g[i] >> 4]; out[o++] = D[g[i] & 15]; }
	out[o] = 0;
}

static bool map_refuse(char *why, unsigned cap, unsigned line, const char *msg)
{
	if (why && cap) {
		if (line) _snprintf(why, cap, "emotion_map.txt line %u: %s", line, msg);
		else      _snprintf(why, cap, "emotion_map.txt: %s", msg);
		why[cap - 1] = 0;
	}
	return false;
}

static bool parse_uint(const char *s, int base, unsigned *out)
{
	char *end; unsigned long v;
	if (!*s || *s == '-' || *s == '+' || *s == ' ') return false;
	v = strtoul(s, &end, base);
	if (*end) return false;
	*out = (unsigned)v;
	return true;
}

bool emotion_map_parse(const char *text, EmotionMap *out, char *why, unsigned cap)
{
	char line[1024], *f[4], *p; const char *s = text, *e; unsigned ln = 0, n, nf; bool stamp = false;
	memset(out, 0, sizeof(*out));
	if (!text) return map_refuse(why, cap, 0, "no text");
	while (*s) {
		e = strchr(s, '\n'); n = e ? (unsigned)(e - s) : (unsigned)strlen(s);
		ln++;
		if (n >= sizeof(line)) return map_refuse(why, cap, ln, "line too long");
		memcpy(line, s, n); line[n] = 0;
		s += n + (e ? 1 : 0);
		if (n && line[n - 1] == '\r') line[--n] = 0;
		if (!n) continue;
		if (line[0] == '#') {
			const char *t = strstr(line, "TimeDateStamp 0x"), *z = strstr(line, "SizeOfImage 0x");
			if (!strncmp(line, "# exe:", 6) && t && z) {
				out->timeDateStamp = strtoul(t + 14, NULL, 16);
				out->sizeOfImage   = strtoul(z + 12, NULL, 16);
				stamp = out->sizeOfImage != 0;
			}
			continue;
		}
		for (nf = 0, p = line; nf < 4; nf++) {
			f[nf] = p;
			if (nf == 3) break;
			p = strchr(p, '\t');
			if (!p) { nf++; break; }
			*p++ = 0;
		}
		if (nf < 3) return map_refuse(why, cap, ln, "a row needs type, slot and handler, tab-separated");
		{
			unsigned type, slot; const char *h = f[2]; size_t hl = strlen(h), i;
			if (!parse_uint(f[0], 10, &type)) return map_refuse(why, cap, ln, "the type is not a number");
			if (type != out->ntypes) return map_refuse(why, cap, ln, "types must run 0, 1, 2, ... each once, in order");
			if (type >= E1_MAX_TYPES) return map_refuse(why, cap, ln, "too many types");
			if (!strcmp(f[1], "-")) {
				if (strcmp(h, "-")) return map_refuse(why, cap, ln, "a face-only row (slot -) must have handler -");
				out->slot[type] = -1; out->handler[type][0] = 0;
			} else {
				if (!parse_uint(f[1], 10, &slot) || slot == 0 || slot > 4095) return map_refuse(why, cap, ln, "the slot is not a number from 1 to 4095");
				if (!strcmp(h, "-")) return map_refuse(why, cap, ln, "a row with a slot needs a handler");
				if (hl < 8 || hl >= E1_HANDLER_LEN || strncmp(h, "Emotion", 7)) return map_refuse(why, cap, ln, "the handler must be Emotion<Name>");
				for (i = 7; i < hl; i++) if (!((h[i] >= 'A' && h[i] <= 'Z') || (h[i] >= 'a' && h[i] <= 'z'))) return map_refuse(why, cap, ln, "the handler must be Emotion<letters>");
				out->slot[type] = (int)slot; memcpy(out->handler[type], h, hl + 1);
			}
			out->ntypes++;
		}
	}
	if (!stamp) return map_refuse(why, cap, 0, "no \"# exe: ... TimeDateStamp 0x... SizeOfImage 0x...\" line: not written by tools\\emotion_map.py");
	if (!out->ntypes) return map_refuse(why, cap, 0, "no rows");
	if (why && cap) why[0] = 0;
	return true;
}

struct Mark { const void *self; unsigned epoch; int id; unsigned lastUse; unsigned char handled, taught, anger, felt; };
static const unsigned MARKS = 4096, PROBE = 32;
static Mark     g_mark[4096];
static unsigned g_markClock;

struct BabyRec { const void *self; unsigned epoch, counter, lastUse; bool noManagerLogged; };
static BabyRec  g_babies[64];
static unsigned g_babyClock, g_epochClock;

static BabyRec *baby_rec(const void *self, bool *fresh)
{
	unsigned i, oldest = 0;
	*fresh = false;
	for (i = 0; i < 64; i++) if (g_babies[i].self == self) { g_babies[i].lastUse = ++g_babyClock; return &g_babies[i]; }
	for (i = 1; i < 64; i++) if (g_babies[i].lastUse < g_babies[oldest].lastUse) oldest = i;
	memset(&g_babies[oldest], 0, sizeof(BabyRec));
	g_babies[oldest].self = self; g_babies[oldest].epoch = ++g_epochClock; g_babies[oldest].lastUse = ++g_babyClock;
	*fresh = true;
	return &g_babies[oldest];
}

static unsigned epoch_of(void *self)
{
	bool fresh; BabyRec *r = baby_rec(self, &fresh); void *mgr; unsigned counter; char me[40];
	mgr = AT(self, g_env.offEmotionManager, void *);
	if (!mgr || *(void **)mgr != g_env.emotionManagerVtable) {
		g_st.noManager++;
		if (!r->noManagerLogged) {
			r->noManagerLogged = true;
			label(self, me, sizeof(me));
			if (g_env.log) g_env.log("emotions: baby %s: the object at +0x%X is not an EmotionManager (%p), so a reset of its emotion ids cannot be seen; first dispatches are still marked", me, g_env.offEmotionManager, mgr);
		}
		return r->epoch;
	}
	counter = AT(mgr, g_env.offIdCounter, unsigned);
	if (!fresh && counter < r->counter) {
		r->epoch = ++g_epochClock; g_st.epochs++;
		if (g_env.note) { label(self, me, sizeof(me)); g_env.note("emotion_epoch,%s,counter=%u,was=%u,note=the baby's emotion ids started again", me, counter, r->counter); }
	}
	r->counter = counter;
	return r->epoch;
}

static Mark *mark(void *self, int id)
{
	unsigned epoch = epoch_of(self), h, i, k, victim;
	h = (unsigned)(UINT_PTR)self * 2654435761u ^ (unsigned)id * 2246822519u ^ epoch * 3266489917u;
	victim = h & (MARKS - 1);
	for (k = 0; k < PROBE; k++) {
		Mark &m = g_mark[(h + k) & (MARKS - 1)];
		if (m.self == self && m.epoch == epoch && m.id == id) { m.lastUse = ++g_markClock; return &m; }
		if (!m.self) { victim = (h + k) & (MARKS - 1); break; }
		if (m.lastUse < g_mark[victim].lastUse) victim = (h + k) & (MARKS - 1);
	}
	i = victim;
	if (g_mark[i].self) g_st.evicted++;
	g_mark[i].self = self; g_mark[i].epoch = epoch; g_mark[i].id = id; g_mark[i].lastUse = ++g_markClock;
	g_mark[i].handled = g_mark[i].taught = g_mark[i].anger = g_mark[i].felt = 0;
	return &g_mark[i];
}

static int goal_count(void *gm, int *runId, void **runS1)
{
	char *goals = AT(gm, g_env.offGoals, char *); int cap = AT(gm, g_env.offGoalCount, int), n;
	*runId = -1; *runS1 = NULL;
	if (!goals) return 0;
	if (cap > 64) cap = 64;
	for (n = 0; n < cap; n++) if (AT(goals + n * g_env.goalStride, g_env.offGoalId, int) == -1) break;
	if (n) { *runId = AT(goals, g_env.offGoalId, int); *runS1 = AT(goals, OFF_Token_Sprite1, void *); }
	return n;
}

static void first_dispatch(void *self, char *tok, EmotionHandler which, int type, int id, int strength)
{
	char me[40], a[40], b[40]; void *s1, *s2, *gm, *rs1b, *rs1a; int before, after, runB, runA; bool runGone;
	g_st.firsts[which]++;
	if (strength <= E1_DELETE_ABOVE) {
		if (g_env.note) { label(self, me, sizeof(me)); g_env.note("emotion_first,%s,handler=%s,type=%d,id=%d,strength=%d,action=none", me, HANDLER_NAME[which], type, id, strength); }
		return;
	}
	g_st.overLine[which]++;
	s1 = AT(tok, OFF_Token_Sprite1, void *); s2 = AT(tok, OFF_Token_Sprite2, void *);
	if (g_env.note) { label(self, me, sizeof(me)); label(s1, a, sizeof(a)); label(s2, b, sizeof(b)); }
	if (!g_env.deleteGoals) {
		g_st.deleteOff++;
		if (g_env.note) g_env.note("emotion_first,%s,handler=%s,type=%d,id=%d,strength=%d,action=delete_off,s1=[%s],s2=[%s]", me, HANDLER_NAME[which], type, id, strength, a, b);
		return;
	}
	gm = AT(self, g_env.offGoalManager, void *);
	if (!gm) {
		g_st.noGoalManager++;
		if (g_env.note) g_env.note("emotion_first,%s,handler=%s,type=%d,id=%d,strength=%d,action=no_goal_manager,s1=[%s],s2=[%s]", me, HANDLER_NAME[which], type, id, strength, a, b);
		return;
	}
	before = goal_count(gm, &runB, &rs1b);
	((FnDelAll)(*(void ***)gm)[g_env.vslotDeleteAll])(gm, 0, s1, 0);
	((FnDelAll)(*(void ***)gm)[g_env.vslotDeleteAll])(gm, 0, s2, 0);
	g_st.deleteCalls += 2;
	after = goal_count(gm, &runA, &rs1a);
	if (before > after) g_st.goalsDeleted += (unsigned)(before - after);
	runGone = before > 0 && (after == 0 || runA != runB || rs1a != rs1b);
	if (runGone) g_st.runningDeleted++;
	if (g_env.note)
		g_env.note("emotion_first,%s,handler=%s,type=%d,id=%d,strength=%d,action=delete_goals,s1=[%s],s2=[%s],goals_before=%d,goals_after=%d,running_before=%d,running_after=%d,running_deleted=%d",
		           me, HANDLER_NAME[which], type, id, strength, a, b, before, after, runB, runA, runGone ? 1 : 0);
}

static void handler_inner(void *self, char *tok, EmotionHandler which)
{
	int type = AT(tok, OFF_Token_Int, int), id = AT(tok, OFF_Emotion_Id, int), strength = AT(tok, OFF_Emotion_Strength, int);
	Mark *m = mark(self, id);
	if (!m->handled) { m->handled = 1; first_dispatch(self, tok, which, type, id, strength); }
	if (which == EH_ANGRY && strength >= E1_ANGER_AT && !m->anger) {
		char me[40], a[40], b[40];
		m->anger = 1; g_st.angerLine++;
		label(self, me, sizeof(me)); label(AT(tok, OFF_Token_Sprite1, void *), a, sizeof(a)); label(AT(tok, OFF_Token_Sprite2, void *), b, sizeof(b));
		if (g_env.log && g_st.angerLine <= 10)
			g_env.log("emotions: baby %s: an anger token (id %d) reached %d; Petz 3 queued its anger goal here; Babyz's own Angry face (mean eyes from 30) already shows, so nothing is queued", me, id, strength);
		if (g_env.note)
			g_env.note("anger_line,%s,type=%d,id=%d,strength=%d,s1=[%s],s2=[%s],note=Petz 3 queued its anger goal here; the stock Angry face already shows mean eyes so nothing is queued", me, type, id, strength, a, b);
	}
}

static void switch_off(const char *piece, unsigned code)
{
	g_on = false; g_st.faults++;
	if (g_env.log) g_env.log("emotions: exception 0x%08X in %s; E1 is OFF for the rest of this session (slots 256, 545-547 now do what stock Babyz did: nothing)", code, piece);
	if (g_env.note) g_env.note("fault,,piece=emotions,code=%08X,note=E1 off for this session (in %s)", code, piece);
}

static void handler(void *self, void *tok, EmotionHandler which)
{
	unsigned code = 0;
	g_st.calls[which]++;
	if (!g_on) return;
	__try { handler_inner(self, (char *)tok, which); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { switch_off(HANDLER_NAME[which], code); }
}

static void __fastcall hk_happy(void *self, void *, void *tok) { handler(self, tok, EH_HAPPY); }
static void __fastcall hk_sad(void *self, void *, void *tok)   { handler(self, tok, EH_SAD); }
static void __fastcall hk_angry(void *self, void *, void *tok) { handler(self, tok, EH_ANGRY); }

enum { T_TAUGHT, T_CURSOR, T_NOCAUSE, T_NOPERS };
static const char *const TEACH_OUTCOME[] = { "taught", "cursor_skipped", "no_cause", "no_personality" };

static void link_assign(char *link, void *s)
{
	if (AT(link, OFF_Link_Target, void *) == s) return;
	if (AT(link, OFF_Link_Next, char *) != link) ((FnThis)g_env.fnDetach)(link, 0);
	AT(link, OFF_Link_Target, void *) = s;
	if (s) {
		char *vb = (char *)s + OFF_Sprite_LinkVbptr; void *head = vb + AT(AT(vb, 0, char *), 4, int);
		((FnThisArg)(*(void ***)link)[VSLOT_Link_AttachTo])(link, 0, head);
	}
}

static_assert(GOALTOKEN_SIZE <= 0x200, "a GoalToken fits the buffer");
static void reinforce_pair(void *pers, void *c1, void *c2, unsigned pos, unsigned sm)
{
	__declspec(align(8)) unsigned char buf[0x200];
	((FnThis)g_env.fnTokenCtor)(buf, 0);
	__try {
		link_assign((char *)buf + OFF_Token_Link1, c1);
		if (c2) link_assign((char *)buf + OFF_Token_Link2, c2);
		((FnReinforce)g_env.fnReinforce)(pers, 0, buf, pos, sm);
	}
	__finally { ((FnThis)g_env.fnTokenDtor)(buf, 0); }
}

static unsigned pick(void *self, void *a, void *b, void **c, bool *hand)
{
	void *in[2] = { a, b }, *empty = g_env.emptyCell ? *g_env.emptyCell : NULL, *cursor = g_env.cursorCell ? *g_env.cursorCell : NULL;
	unsigned i, n = 0;
	c[0] = c[1] = NULL; *hand = false;
	for (i = 0; i < 2; i++) {
		void *s = in[i];
		if (!s || s == empty || s == self) continue;
		if (cursor && s == cursor) { *hand = true; if (g_env.skipCursor) continue; }
		if (n && s == c[0]) continue;
		c[n++] = s;
	}
	return n;
}

static char *active_goal(void *self, int *goalId)
{
	void *gm = AT(self, g_env.offGoalManager, void *); char *g = NULL;
	*goalId = -1;
	if (gm) g = (char *)((FnGet)(*(void ***)gm)[g_env.vslotGetActiveGoal])(gm, 0);
	if (g) *goalId = AT(g, OFF_Token_Int, int);
	return *goalId != -1 ? g : NULL;
}

static bool pick_guarded(void *self, const void *g, bool fed, bool host, LearnPick *lp)
{
	unsigned code = 0; bool ok = false;
	__try { ok = g_env.pick(self, g, fed, host, host, lp); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_env.inHost = g_env.food = false; g_st.pickFaults++; ok = false;
		if (g_env.log) g_env.log("emotions in a host and during a feed: exception 0x%08X reading the running goal, her state or her host; both are OFF for the rest of this session (E2 carries on, its cause taken as before them)", code);
		if (g_env.note) g_env.note("fault,,piece=emotion_in_host,code=%08X,note=emotion_in_host and emotion_food off for this session; E2 carries on", code);
	}
	return ok;
}

static void swap_in(void **c, unsigned *n, void *from, void *to)
{
	unsigned i;
	for (i = 0; i < *n; i++) if (c[i] == from) c[i] = to;
	if (*n == 2 && c[0] == c[1]) { c[1] = NULL; *n = 1; }
}

static void teach(void *self, char *tok, int type)
{
	int id = AT(tok, OFF_Emotion_Id, int), strength = AT(tok, OFF_Emotion_Strength, int), goalId = -1;
	unsigned pos = g_env.valence[type] > 0 ? 1u : 0u, sm = strength > g_env.strongAbove ? 0u : 1u, n, o = T_TAUGHT;
	void *c[2], *pers; char *g = NULL, me[40], a[112], b[112], h[112], tail[400]; bool hand; const char *cause = "token";
	LearnPick lp; bool picked = false, foodStep = false, recorded = false, hasInborn = false; int value = 0, inborn = 0, tn = 0;
	const char *rule = NULL;
	Mark *m = mark(self, id);
	if (m->taught) return;
	m->taught = 1;
	memset(&lp, 0, sizeof(lp));
	n = pick(self, AT(tok, OFF_Token_Sprite1, void *), AT(tok, OFF_Token_Sprite2, void *), c, &hand);
	if (!n && hand) o = T_CURSOR;
	else if (!n && g_env.noGoalCause) { o = T_NOCAUSE; cause = "none"; g_st.goalCauseOff++; }
	else if (!n) {
		cause = "goal";
		g = active_goal(self, &goalId);
		if (g) n = pick(self, AT(g, OFF_Token_Sprite1, void *), AT(g, OFF_Token_Sprite2, void *), c, &hand);
		if (g && g_env.pick && (g_env.food || g_env.inHost) && (picked = pick_guarded(self, g, g_env.food, g_env.inHost, &lp))) {
			if (lp.food) {
				c[0] = lp.food; c[1] = NULL; n = 1; foodStep = true; rule = "fed"; g_st.fedGoal++;
			} else if (lp.hostAbout && n && (c[0] == lp.host || c[1] == lp.host)) {
				swap_in(c, &n, lp.host, lp.hostAbout); rule = "in_host"; g_st.hostAbout++;
			} else if (lp.host && n && (c[0] == lp.host || c[1] == lp.host)) {
				rule = "host"; g_st.hostKept++;
			} else if (!n && lp.offered) {
				c[0] = lp.offered; c[1] = NULL; n = 1; rule = "offered"; g_st.offered++;
			} else if (!n && !strcmp(lp.offeredWhat, "nothing")) g_st.offeredNothing++;
		}
		if (!n) {
			if (g && hand) o = T_CURSOR;
			else { o = T_NOCAUSE; cause = "none"; }
		}
	} else if (g_env.pick && g_env.food) {
		int running;
		g = active_goal(self, &running);
		if (g && (picked = pick_guarded(self, g, true, false, &lp)) && lp.food && (c[0] == lp.food || c[1] == lp.food)) {
			foodStep = true; rule = "fed"; g_st.fedToken++;
		}
	}
	if (o == T_TAUGHT) {
		pers = ((FnGet)(*(void ***)self)[g_env.vslotGetPersonality])(self, 0);
		if (!pers) o = T_NOPERS;
		else {
			reinforce_pair(pers, c[0], c[1], pos, sm);
			g_st.taught++;
			if (pos) g_st.taughtPos++;
			if (!sm) g_st.taughtFull++;
			if (cause[0] == 't') g_st.causeToken++; else g_st.causeGoal++;
			if (g_env.onReinforce) g_env.onReinforce(self, c[0], c[1], pos, sm, cause[0] == 't' ? "emotion" : "emotion_from_goal");
			if (foodStep && g_env.onFood) {
				recorded = g_env.onFood(self, pers, lp.food, lp.concept, pos, sm, lp.viaState, &value, &inborn, &hasInborn);
				if (recorded) g_st.foodSteps++; else g_st.foodNotRecorded++;
			}
		}
	}
	if (o == T_CURSOR) g_st.cursorSkipped++;
	else if (o == T_NOCAUSE) g_st.noCause++;
	else if (o == T_NOPERS) g_st.noPersonality++;
	if (g_env.note) {
		label(self, me, sizeof(me));
		if (g_env.describe) { g_env.describe(c[0], a, sizeof(a)); g_env.describe(c[1], b, sizeof(b)); }
		else                { label(c[0], a, sizeof(a)); label(c[1], b, sizeof(b)); }
		tail[0] = 0;
		if (picked) {
			if (strcmp(lp.fedWhat, "off"))
				tn += _snprintf(tail + tn, sizeof(tail) - tn, ",fed=%s,state=%d", lp.fedWhat, lp.state);
			if (lp.food && tn >= 0 && tn < (int)sizeof(tail)) {
				if (recorded) tn += _snprintf(tail + tn, sizeof(tail) - tn, ",food=%d,food_value=%d,inborn=", lp.concept, value);
				else          tn += _snprintf(tail + tn, sizeof(tail) - tn, ",food=%d,food_value=none,inborn=", lp.concept);
				if (tn >= 0 && tn < (int)sizeof(tail)) {
					if (recorded && hasInborn) tn += _snprintf(tail + tn, sizeof(tail) - tn, "%d", inborn);
					else                       tn += _snprintf(tail + tn, sizeof(tail) - tn, "none");
				}
			}
			if (lp.host && tn >= 0 && tn < (int)sizeof(tail)) {
				if (g_env.describe) g_env.describe(lp.host, h, sizeof(h)); else label(lp.host, h, sizeof(h));
				tn += _snprintf(tail + tn, sizeof(tail) - tn, ",host=[%s],in_host=%s", h, lp.hostWhat);
			}
			if (strcmp(lp.offeredWhat, "off") && strcmp(lp.offeredWhat, "none") && tn >= 0 && tn < (int)sizeof(tail))
				tn += _snprintf(tail + tn, sizeof(tail) - tn, ",offered=%s", lp.offeredWhat);
			if (tn >= 0 && tn < (int)sizeof(tail))
				tn += _snprintf(tail + tn, sizeof(tail) - tn, ",rule=%s", rule ? rule : "none");
			tail[sizeof(tail) - 1] = 0;
		}
		g_env.note("emotion_learned,%s,type=%d,handler=%s,id=%d,strength=%d,positive=%u,small=%u,cause=%s,goal=%d,c1=[%s],c2=[%s],hand=%d,outcome=%s%s",
		           me, type, g_env.map.handler[type] + 7, id, strength, pos, sm, cause, goalId, a, b, hand ? 1 : 0, TEACH_OUTCOME[o], tail);
	}
}

static void teach_guarded(void *self, char *tok, int type)
{
	unsigned code = 0;
	if (g_env.isInfant && g_env.isInfant(self)) { g_st.infantSkipped++; return; }
	__try { teach(self, tok, type); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_teachOn = false; g_st.teachFaults++;
		if (g_env.log) g_env.log("emotional memory: exception 0x%08X; E2 is OFF for the rest of this session (E1 carries on: emotions still reach their handlers)", code);
		if (g_env.note) g_env.note("fault,,piece=emotional_memory,code=%08X,note=E2 off for this session; E1 carries on", code);
	}
}

static unsigned g_unknownLogged;

static void dispatch_inner(void *self, void *tok)
{
	int type = AT(tok, OFF_Token_Int, int), slot;
	if (type < 0 || (unsigned)type >= g_env.map.ntypes) {
		g_st.unknownType++;
		if (g_env.log && g_unknownLogged++ < 5)
			g_env.log("emotions: an emotion of type %d reached DispatchEmotions; emotion_map.txt has types 0-%u, so nothing is dispatched for it", type, g_env.map.ntypes - 1);
		return;
	}
	slot = g_env.map.slot[type];
	if (slot < 0) { g_st.faceOnly++; return; }
	g_st.byType[type]++;
	if (g_env.onFirstSeen) {
		Mark *m = mark(self, AT(tok, OFF_Emotion_Id, int));
		if (!m->felt) { m->felt = 1; g_st.felt++; g_env.onFirstSeen(self, type, AT(tok, OFF_Emotion_Strength, int)); }
	}
	if (g_teachOn && g_env.valence[type]) teach_guarded(self, (char *)tok, type);
	((FnTok)(*(void ***)self)[slot])(self, 0, tok);
}

static void __fastcall hk_dispatch(void *self, void *, void *tok)
{
	unsigned code = 0;
	g_st.dispatches++;
	if (!g_on) return;
	__try { dispatch_inner(self, tok); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { switch_off("DispatchEmotions", code); }
}

static bool refuse(char *why, unsigned cap, const char *msg)
{
	if (why && cap) { _snprintf(why, cap, "%s", msg); why[cap - 1] = 0; }
	return false;
}

static const struct { const char *name; signed char sign; } VALENCE[] = {
	{ "Happy", 1 }, { "Curious", 1 }, { "Surprised", 1 }, { "Sad", -1 }, { "Angry", -1 }, { "Disgust", -1 }, { "Naughty", 0 },
};

static bool valence_into(const EmotionMap *map, const char *list, signed char *out, char *why, unsigned cap);

bool emotion_valence(const EmotionMap *map, const char *list, signed char *out, char *why, unsigned cap)
{
	signed char v[E1_MAX_TYPES];
	memset(out, 0, E1_MAX_TYPES);
	if (!valence_into(map, list, v, why, cap)) return false;
	memcpy(out, v, E1_MAX_TYPES);
	return true;
}

static bool valence_into(const EmotionMap *map, const char *list, signed char *out, char *why, unsigned cap)
{
	char item[E1_HANDLER_LEN]; const char *p = list, *e; unsigned n, k, t, named = 0; bool sent;
	memset(out, 0, E1_MAX_TYPES);
	if (!map || !list) return refuse(why, cap, "no map or no list");
	for (;;) {
		while (*p == ' ' || *p == '\t') p++;
		e = p; while (*e && *e != ',') e++;
		n = (unsigned)(e - p);
		while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
		if (n) {
			if (n >= sizeof(item) - 7) return refuse(why, cap, "a name in the list is too long");
			memcpy(item, p, n); item[n] = 0;
			for (k = 0; k < sizeof(VALENCE) / sizeof(VALENCE[0]); k++) if (!_stricmp(item, VALENCE[k].name)) break;
			if (k == sizeof(VALENCE) / sizeof(VALENCE[0])) {
				if (why && cap) { _snprintf(why, cap, "\"%s\" is not an emotion handler: the names are Happy, Sad, Angry, Disgust, Curious, Naughty, Surprised", item); why[cap - 1] = 0; }
				return false;
			}
			if (!VALENCE[k].sign) return refuse(why, cap, "Naughty has no valence (it is neither pleasant nor distress), so it cannot teach a like or a dislike");
			for (t = 0, sent = false; t < map->ntypes; t++)
				if (map->slot[t] >= 0 && !strncmp(map->handler[t], "Emotion", 7) && !strcmp(map->handler[t] + 7, VALENCE[k].name)) { out[t] = VALENCE[k].sign; sent = true; }
			if (!sent) {
				if (why && cap) { _snprintf(why, cap, "the emotion map sends no type to Emotion%s, so it could never teach", VALENCE[k].name); why[cap - 1] = 0; }
				return false;
			}
			named++;
		}
		if (!*e) break;
		p = e + 1;
	}
	if (!named) return refuse(why, cap, "the list names no handler (to switch E2 off, set emotional_memory=0)");
	if (why && cap) why[0] = 0;
	return true;
}

bool emotion_install(const EmotionEnv &env, char *why, unsigned cap)
{
	PatchResult r; unsigned t, k; bool sent[EH_COUNT] = { false, false, false };
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.vtable || !env.nslots || !env.nowDispatch) return refuse(why, cap, "no vtable, or slot 256's stock entry not given");
	for (k = 0; k < EH_COUNT; k++)
		if (!env.now[k] || env.slot[k] >= env.nslots) return refuse(why, cap, "a handler slot is out of range or its stock entry not given");
	if (env.slotDispatch >= env.nslots) return refuse(why, cap, "slot 256 is out of range");
	if (!env.map.ntypes || env.map.ntypes > E1_MAX_TYPES) return refuse(why, cap, "the emotion map has no rows");
	if (!env.goalStride || !env.emotionManagerVtable || !env.offGoalManager || !env.offEmotionManager)
		return refuse(why, cap, "a GoalManager or EmotionManager layout fact was not given");
	for (t = 0; t < env.map.ntypes; t++) {
		int s = env.map.slot[t];
		if (s < 0) continue;
		if ((unsigned)s >= env.nslots) return refuse(why, cap, "the emotion map names a slot past the table");
		if ((unsigned)s == env.slotDispatch) return refuse(why, cap, "the emotion map sends a type to DispatchEmotions itself");
		for (k = 0; k < EH_COUNT; k++) if ((unsigned)s == env.slot[k]) sent[k] = true;
	}
	for (k = 0; k < EH_COUNT; k++)
		if (!sent[k]) {
			if (why && cap) { _snprintf(why, cap, "the emotion map sends no type to slot %u (%s), so Petz 3's body there would never run", env.slot[k], HANDLER_NAME[k]); why[cap - 1] = 0; }
			return false;
		}
	if (env.teach) {
		bool any = false;
		if (!env.fnReinforce || !env.fnTokenCtor || !env.fnTokenDtor || !env.fnDetach)
			return refuse(why, cap, "E2: an engine function (ReinforceAssociation, the GoalToken constructor or destructor, XDLink::Detach) was not given");
		if (env.vslotGetPersonality >= env.nslots || !env.vslotGetActiveGoal) return refuse(why, cap, "E2: the GetPersonality or GetActiveGoalToken slot was not given");
		if (env.strongAbove < 0 || env.strongAbove > 100) return refuse(why, cap, "E2: the strong line must be from 0 to 100");
		for (t = 0; t < E1_MAX_TYPES; t++) {
			if (!env.valence[t]) continue;
			if (t >= env.map.ntypes || env.map.slot[t] < 0) return refuse(why, cap, "E2: a type with no handler has a valence, so it would never be dispatched");
			any = true;
		}
		if (!any) return refuse(why, cap, "E2: no type has a valence, so nothing would ever be taught");
	}

	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_mark, 0, sizeof(g_mark)); memset(g_babies, 0, sizeof(g_babies));
	g_markClock = g_babyClock = g_epochClock = 0; g_unknownLogged = 0;
	memset(g_patch, 0, sizeof(g_patch));
	g_patch[0].name = "DispatchEmotions (E1)"; g_patch[0].slot = env.slotDispatch;  g_patch[0].expect = env.nowDispatch;      g_patch[0].replacement = (void *)hk_dispatch;
	g_patch[1].name = "EmotionHappy (E1)";     g_patch[1].slot = env.slot[EH_HAPPY]; g_patch[1].expect = env.now[EH_HAPPY];  g_patch[1].replacement = (void *)hk_happy;
	g_patch[2].name = "EmotionSad (E1)";       g_patch[2].slot = env.slot[EH_SAD];   g_patch[2].expect = env.now[EH_SAD];    g_patch[2].replacement = (void *)hk_sad;
	g_patch[3].name = "EmotionAngry (E1)";     g_patch[3].slot = env.slot[EH_ANGRY]; g_patch[3].expect = env.now[EH_ANGRY];  g_patch[3].replacement = (void *)hk_angry;
	g_on = true; g_teachOn = env.teach;
	r = patch_slots_install(env.vtable, env.nslots, g_patch, NPATCH, why, cap);
	if (r != PATCH_OK) { g_on = g_teachOn = false; return false; }
	g_installed = true;
	return true;
}

void *emotion_slot_value(unsigned slot)
{
	unsigned i;
	if (!g_installed) return NULL;
	for (i = 0; i < NPATCH; i++) if (g_patch[i].slot == slot) return g_patch[i].replacement;
	return NULL;
}

bool emotion_holds(EmotionAbove above, char *why, unsigned cap)
{
	unsigned i; void *cur;
	if (!g_installed) return refuse(why, cap, "not installed");
	if (patch_slots_hold(g_env.vtable, g_env.nslots, g_patch, NPATCH, why, cap)) return true;
	for (i = 0; i < NPATCH; i++) {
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

bool emotion_live(void) { return g_installed && g_on; }

bool emotion_teaching(void) { return g_installed && g_on && g_teachOn; }

void emotion_stats(EmotionStats *out) { *out = g_st; }

void emotion_remove(void)
{
	if (g_installed) patch_slots_remove(g_env.vtable, g_env.nslots, g_patch, NPATCH);
	g_installed = false; g_on = false; g_teachOn = false;
	memset(&g_st, 0, sizeof(g_st)); memset(g_mark, 0, sizeof(g_mark)); memset(g_babies, 0, sizeof(g_babies));
}
