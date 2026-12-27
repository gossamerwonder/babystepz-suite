#define NOMINMAX
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "lielook.h"
#include "lielook_pins.h"
#include "patch.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))
#define RECS        16
#define MAX_FAULTS  3
#define ROLL_STEP   2
#define TURN_EVERY  2
#define LAY_STEP    4
#define QUICK_STEP  6
#define SWING       40
#define NEAR_IT     4
#define GAME_YAW    18
#define GAME_TILT   8

typedef void     (__fastcall *FnUpdate)(void *self, void *edx);
typedef unsigned (__fastcall *FnAsk)(void *self, void *edx);

struct Rec {
	void    *baby;
	bool     on, back;
	double   yaw, tilt, vy, vt;
	int      side;
	int      gy, gt; unsigned nextAt;
	int      lastFrame, kind;
	bool     turning; int to; unsigned step;
	bool     laid; int lay;
	bool     quick, calm, carried;
	int      lastHeading;
	bool     inPlay; double wy, wt;
	unsigned used;
};

static LieLookEnv   g_env;
static LieLookStats g_st;
static Rec          g_rec[RECS];
static unsigned     g_clock;
static SlotPatch    g_patch[1];
static void        *g_orig;
static bool         g_installed, g_on, g_saidUp, g_saidTurn, g_saidLay, g_saidQuick, g_saidCarry, g_saidSwing, g_saidPlay;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}
static int  norm(int h)                     { return ((h + 128) & 255) - 128; }
static int  size_of(int v)                  { return v < 0 ? -v : v; }
static int  within(int v, int lo, int hi)   { return v < lo ? lo : v > hi ? hi : v; }
static int  draw(int lo, int hi)            { int r = g_env.rand2(lo, hi); return r < lo || r > hi ? lo : r; }
static bool asleep(void *b)                 { return (((FnAsk)(*(void ***)b)[g_env.vsAsleep])(b, 0) & 0xFFu) != 0; }

static const char *who(const void *baby, char *out, unsigned cap)
{
	const unsigned char *g = (const unsigned char *)baby + g_env.offGuid; unsigned i;
	out[0] = 0;
	for (i = 0; i < 16 && 2 * i + 3 <= cap; i++) _snprintf(out + 2 * i, 3, "%02x", g[i]);
	out[cap - 1] = 0;
	return out;
}
static Rec *rec_of(void *baby, bool make)
{
	unsigned i, old = 0;
	for (i = 0; i < RECS; i++) if (g_rec[i].baby == baby) { g_rec[i].used = ++g_clock; return &g_rec[i]; }
	if (!make) return NULL;
	for (i = 0; i < RECS; i++) {
		if (!g_rec[i].baby) { old = i; break; }
		if (g_rec[i].used < g_rec[old].used) old = i;
	}
	memset(&g_rec[old], 0, sizeof(Rec));
	g_rec[old].baby = baby; g_rec[old].used = ++g_clock; g_rec[old].kind = -1;
	return &g_rec[old];
}
static int kind_of(int frame)
{
	unsigned i;
	for (i = 0; i < g_env.nRuns; i++) if (frame >= g_env.runs[i][0] && frame <= g_env.runs[i][1]) return g_env.runs[i][2];
	return -1;
}

static void go(double *p, double *v, double to, double most, double gain)
{
	double d = to - *p, w = sqrt(1.4 * gain * fabs(d)), dv;
	w = w > most ? most : w > fabs(d) * 0.3 ? fabs(d) * 0.3 : w;
	w = d < 0 ? -w : w;
	*v = *v > most ? most : *v < -most ? -most : *v;
	dv = w - *v;
	*v += dv > gain ? gain : dv < -gain ? -gain : dv;
	*p += *v;
	if (fabs(to - *p) < 0.3 && fabs(*v) < 0.15) { *p = to; *v = 0; }
}
static int whole(double v) { return (int)floor(v + 0.5); }
static void write_head(Rec *r, char *b)
{
	r->yaw = r->yaw < -128 ? -128 : r->yaw > 127 ? 127 : r->yaw;
	AT(b, g_env.offYaw, int) = whole(r->yaw); AT(b, g_env.offTilt, int) = whole(r->tilt);
}

static void give_back(Rec *r, char *b)
{
	if (r->on) { r->on = false; r->back = true; g_st.given++; }
	r->turning = r->laid = false; r->kind = -1;
	if (r->inPlay) { r->inPlay = false; r->vy = r->vt = 0; }
	if (!r->back) return;
	if (AT(b, g_env.offYawMode, int) == g_env.aiming && AT(b, g_env.offTiltMode, int) == g_env.aiming) { r->back = false; return; }
	go(&r->yaw, &r->vy, 0, 1.5, 0.3); go(&r->tilt, &r->vt, 0, 1.5, 0.3); write_head(r, b);
	if (r->yaw == 0 && r->tilt == 0) r->back = false;
}

static void turn_to(char *b, int h, int to, int most)
{
	int d = norm(to - h);
	AT(b, g_env.offHeading, int) = norm(h + within(d, -most, most));
}
static void body(Rec *r, char *b, int kind, int frame)
{
	int h = norm(AT(b, g_env.offHeading, int)), to, tummy; bool ahead, seen; char me[40];
	if (kind == LOOK_LAY) {
		const bool dropped = AT(b, g_env.offState, int) == g_env.stateDropped;
		if (!dropped && !r->quick) return;
		if (!r->laid) {
			r->laid = true; r->lay = LIELOOK_BACK + draw(-6, 6); g_st.lays++;
			if (!g_saidLay) { g_saidLay = true; if (g_env.log) g_env.log("lie look: baby %s is laid on her back: she is turned side-on to you (heading %d, the field the game draws at random there; said once a run; counted after)", who(b, me, sizeof(me)), r->lay); }
		}
		if (dropped) AT(b, g_env.offDropHeading, int) = r->lay;
		turn_to(b, h, r->lay, dropped ? LAY_STEP : QUICK_STEP); r->quick = true;
		return;
	}
	r->laid = false;
	if (r->kind >= 0 && (r->kind <= LOOK_TUMMY_DOWN) != (kind <= LOOK_TUMMY_DOWN)) r->turning = false;
	if (!AT(b, g_env.offNoAim, unsigned char)) { r->turning = false; return; }
	if (kind == LOOK_ROLL_BACK || kind == LOOK_ROLL_TUMMY) {
		if (r->kind != kind) g_st.rolls++;
		ahead = r->kind != kind || frame >= r->lastFrame;
		tummy = norm((norm(h - 128) < 0 ? -LIELOOK_TUMMY : LIELOOK_TUMMY) + 128);
		to = (kind == LOOK_ROLL_BACK) == ahead ? LIELOOK_BACK : tummy;
		turn_to(b, h, to, ROLL_STEP); r->turning = r->quick = false;
		return;
	}
	seen = kind <= LOOK_TUMMY_DOWN ? size_of(h) <= LIELOOK_TUMMY_MOST : h >= LIELOOK_BACK_LOW && h <= LIELOOK_BACK_HIGH;
	to = kind <= LOOK_TUMMY_DOWN ? (h < 0 ? -LIELOOK_TUMMY : LIELOOK_TUMMY) : LIELOOK_BACK;
	if (!r->turning) {
		if (seen) { r->quick = false; return; }
		r->turning = true; r->to = to; r->step = 0; if (r->quick) g_st.quick++; else g_st.turns++;
		if (r->quick && !g_saidQuick) { g_saidQuick = true; if (g_env.log) g_env.log("lie look: baby %s was just put down with her face away from you (heading %d): she is turned to %d at once (said once a run; counted after)", who(b, me, sizeof(me)), h, to); }
		if (!r->quick && !g_saidTurn) { g_saidTurn = true; if (g_env.log) g_env.log("lie look: baby %s lies with her face away from you (heading %d): she turns slowly to %d (said once a run; counted after)", who(b, me, sizeof(me)), h, to); }
		if (g_env.note) g_env.note("lie_look,%s,what=turn,from=%d,to=%d,frame=%d,quick=%d", who(b, me, sizeof(me)), h, to, frame, r->quick ? 1 : 0);
	}
	if (size_of(norm(r->to - h)) <= NEAR_IT) { r->turning = r->quick = false; return; }
	if (r->quick) turn_to(b, h, r->to, QUICK_STEP);
	else if (++r->step % TURN_EVERY == 0) turn_to(b, h, r->to, 1);
}

static void carried(char *b)
{
	int side = g_env.carriedSide ? g_env.carriedSide(b) : -1, to; Rec *r; char me[40];
	if (side != 0 && side != 1) return;
	to = side == 1 ? norm(LIELOOK_TUMMY + 128) : LIELOOK_BACK;
	AT(b, g_env.offCarryHeading, int) = to;
	r = rec_of(b, true);
	if (r->carried) return;
	r->carried = true; g_st.carries++;
	if (!g_saidCarry) { g_saidCarry = true; if (g_env.log) g_env.log("lie look: baby %s is carried in by the hands and will lie on her %s: they hold her at %d, so that she lands with her face to you (said once a run; counted after)", who(b, me, sizeof(me)), side == 1 ? "tummy" : "back", to); }
	if (g_env.note) g_env.note("lie_look,%s,what=carry,side=%s,to=%d", who(b, me, sizeof(me)), side == 1 ? "tummy" : "back", to);
}

static bool flat(int kind) { return kind >= 0 && kind <= LOOK_BACK_DOWN; }
static void unswing(Rec *r, char *b, int kind, int frame)
{
	int h = norm(AT(b, g_env.offHeading, int)); char me[40];
	if (!flat(kind) || !flat(r->kind) || (kind <= LOOK_TUMMY_DOWN) != (r->kind <= LOOK_TUMMY_DOWN) || size_of(norm(h - r->lastHeading)) <= SWING) return;
	AT(b, g_env.offHeading, int) = r->lastHeading; g_st.swings++;
	if (!g_saidSwing) { g_saidSwing = true; if (g_env.log) g_env.log("lie look: baby %s was swung round where she lay, from %d to %d between two updates: taken back before she is drawn (said once a run; counted after)", who(b, me, sizeof(me)), r->lastHeading, h); }
	if (g_env.note) g_env.note("lie_look,%s,what=swing,from=%d,to=%d,frame=%d,was=%d", who(b, me, sizeof(me)), r->lastHeading, h, frame, r->lastFrame);
}

static void glance(Rec *r, unsigned now)
{
	int d;
	if (r->nextAt && (int)(now - r->nextAt) < 0) return;
	d = draw(0, 9);
	r->nextAt = now + (unsigned)draw(2500, 6000); if (!r->nextAt) r->nextAt = 1;
	g_st.glances++;
	r->gy = d < 4 ? 0 : (d & 1 ? 1 : -1) * draw(6, 16); r->gt = draw(-5, 4);
	if (d == 9) { r->gt = -LIELOOK_TILT - 2; g_st.droops++; }
}
static void head(Rec *r, char *b, int kind, unsigned now)
{
	int h = norm(AT(b, g_env.offHeading, int)), yl = AT(b, g_env.offYawLow, int), yh = AT(b, g_env.offYawHigh, int), lo = yl, hi = yh, tl = AT(b, g_env.offTiltLow, int), th = AT(b, g_env.offTiltHigh, int);
	int want, tilt, ay, at; bool aims;
	if (kind == LOOK_ROLL_BACK || kind == LOOK_ROLL_TUMMY) { go(&r->yaw, &r->vy, 0, 2.5, 0.4); go(&r->tilt, &r->vt, 0, 2.5, 0.4); r->side = 0; return; }
	if (kind == LOOK_LAY) kind = LOOK_BACK_UP;
	if (kind >= LOOK_BACK_UP) { lo = lo < -LIELOOK_BACK_YAW ? -LIELOOK_BACK_YAW : lo; hi = hi > LIELOOK_BACK_YAW ? LIELOOK_BACK_YAW : hi; }
	want = norm(-h - g_env.face[kind]);
	if (size_of(want) > 112 && r->side) want = r->side * 112;
	r->side = want < 0 ? -1 : want > 0 ? 1 : 0;
	want = within(want, lo, hi);
	tilt = kind == LOOK_TUMMY_UP ? LIELOOK_TILT : 0;
	ay = AT(b, g_env.offYawAim, int); at = AT(b, g_env.offTiltAim, int);
	aims = (ay || at) && AT(b, g_env.offYawMode, int) == g_env.aiming && kind != LOOK_TUMMY_DOWN;
	if (aims) {
		want = within(ay, want - GAME_YAW, want + GAME_YAW);
		tilt = kind == LOOK_TUMMY_UP ? (at > tilt - GAME_TILT ? at : tilt - GAME_TILT) : within(at, -GAME_TILT, GAME_TILT);
		r->nextAt = 0; g_st.looked++;
	} else {
		glance(r, now);
		if (kind == LOOK_TUMMY_DOWN) want += r->gy / 3;
		else { want += r->gy; tilt += kind == LOOK_TUMMY_UP ? r->gt : within(r->gt, -4, 4); }
	}
	go(&r->yaw, &r->vy, within(want, lo, hi), 1.5, 0.12);
	go(&r->tilt, &r->vt, within(tilt, tl, th), 1.0, 0.08);
	if (r->yaw < yl) r->yaw = yl; else if (r->yaw > yh) r->yaw = yh;
	if (r->tilt < tl) r->tilt = tl; else if (r->tilt > th) r->tilt = th;
}

static const signed char *play_face(int frame)
{
	unsigned i;
	for (i = 0; i < g_env.nPlayRuns; i++) if (frame >= g_env.playRuns[i][0] && frame <= g_env.playRuns[i][1]) return g_env.playFace[g_env.playRuns[i][2] + frame - g_env.playRuns[i][0]];
	return NULL;
}
static void play(Rec *r, char *b, const signed char *face, unsigned now)
{
	int h = norm(AT(b, g_env.offHeading, int)), yl = AT(b, g_env.offYawLow, int), yh = AT(b, g_env.offYawHigh, int), tl = AT(b, g_env.offTiltLow, int), th = AT(b, g_env.offTiltHigh, int), want; char me[40];
	if (!r->on) {
		if (!r->back) { r->yaw = AT(b, g_env.offYaw, int); r->tilt = AT(b, g_env.offTilt, int); }
		r->on = true; r->back = false; r->nextAt = 0; r->gy = r->gt = 0; g_st.taken++;
	}
	if (!r->inPlay) {
		r->inPlay = true; r->wy = norm(whole(r->yaw) + h + face[0]); r->wt = r->tilt + face[1]; r->vy = r->vt = 0; r->side = 0; g_st.plays++;
		if (!g_saidPlay) { g_saidPlay = true; if (g_env.log) g_env.log("lie look: baby %s plays with a toy on her tummy: her face stays with you while she does (heading %d; said once a run; counted after)", who(b, me, sizeof(me)), h); }
		if (g_env.note) g_env.note("lie_look,%s,what=play,heading=%d,face=%d", who(b, me, sizeof(me)), h, whole(r->wy));
	}
	g_st.playUpdates++;
	r->turning = r->laid = r->quick = false; r->kind = -1;
	glance(r, now);
	go(&r->wy, &r->vy, r->gy / 3, 1.5, 0.12);
	go(&r->wt, &r->vt, LIELOOK_PLAY_UP + within(r->gt, -3, 3), 1.0, 0.08);
	want = norm(whole(r->wy) - h - face[0]);
	if (size_of(want) > 112 && r->side) want = r->side * 112;
	r->side = want < 0 ? -1 : want > 0 ? 1 : 0;
	r->yaw = within(want, yl, yh); r->tilt = within(whole(r->wt) - face[1], tl, th);
	write_head(r, b);
}

static void after(char *b)
{
	Rec *r; int kind = -1, frame; bool lying, busy; char me[40];
	if (AT(b, g_env.offState, int) == g_env.stateHandsIn) carried(b);
	if (AT(b, g_env.offHeadOff, int)) return;
	r = rec_of(b, false);
	if (r && r->carried && AT(b, g_env.offState, int) != g_env.stateHandsIn) r->carried = false;
	frame = AT(b, g_env.offFrame, int);
	lying = g_env.lies(b) != 0;
	if (lying) kind = kind_of(frame);
	busy = lying && ((g_env.playing && g_env.playing(b)) || asleep(b));
	if (busy && !r) r = rec_of(b, true);
	if (r && (busy || !lying)) r->calm = busy;
	if (busy && g_env.nPlayRuns && !asleep(b)) {
		const signed char *face = play_face(frame);
		if (face) { play(r, b, face, g_env.now()); r->lastFrame = frame; r->lastHeading = norm(AT(b, g_env.offHeading, int)); return; }
	}
	if (r && r->inPlay && !busy) { r->inPlay = false; r->vy = r->vt = 0; r->nextAt = 0; r->calm = false; }
	if (kind < 0 || busy) { if (r) give_back(r, b); return; }
	if (!r) r = rec_of(b, true);
	if (!r->on) {
		if (!r->back) { r->yaw = AT(b, g_env.offYaw, int); r->tilt = AT(b, g_env.offTilt, int); r->vy = r->vt = 0; }
		r->on = true; r->back = false; r->nextAt = 0; r->gy = r->gt = 0; r->kind = -1; r->quick = !r->calm; r->calm = false; g_st.taken++;
	}
	g_st.updates++;
	unswing(r, b, kind, frame);
	body(r, b, kind, frame);
	head(r, b, kind, g_env.now());
	write_head(r, b);
	r->kind = kind; r->lastFrame = frame; r->lastHeading = norm(AT(b, g_env.offHeading, int));
	if (kind == LOOK_TUMMY_UP && !g_saidUp) {
		g_saidUp = true;
		if (g_env.log) g_env.log("lie look: baby %s lies on her tummy with her head up and her face to you (her neck's own limits: %d to %d to the side, %d to %d up and down; lie_head_up; said once a run; counted after)", who(b, me, sizeof(me)),
		                         AT(b, g_env.offYawLow, int), AT(b, g_env.offYawHigh, int), AT(b, g_env.offTiltLow, int), AT(b, g_env.offTiltHigh, int));
	}
}

void lielook_after(void *baby)
{
	unsigned code = 0;
	if (!g_on || !baby) return;
	__try { after((char *)baby); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		g_st.faults++;
		if (g_env.log) g_env.log("lie look: exception 0x%08X (%u so far)", code, g_st.faults);
		if (g_st.faults >= MAX_FAULTS) { g_on = false; memset(g_rec, 0, sizeof(g_rec)); if (g_env.log) g_env.log("lie look: OFF for the rest of this session (three faults): a lying baby's head is the game's"); }
	}
}

static void __fastcall update_slot(void *baby, void *edx)
{
	((FnUpdate)g_orig)(baby, edx);
	lielook_after(baby);
}

int lielook_head_up(void *baby)
{
	int h, k = 0;
	if (!g_on || !baby) return 0;
	__try { h = norm(AT(baby, g_env.offHeading, int)); k = h >= NEAR_IT && h <= LIELOOK_TUMMY_MOST + NEAR_IT ? 2 : 1; }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; k = 0; }
	return k;
}

bool lielook_install(const LieLookEnv &env, char *why, unsigned cap)
{
	char w[300] = ""; unsigned i;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.lies || !env.vtable || !env.slotUpdate || env.slotUpdate >= env.slots || !env.stockUpdate || !env.now || !env.rand2) return refuse(why, cap, "a question, the baby's table or a function was not given");
	if (!env.vsAsleep || !env.offState || !env.offGuid || env.stateDropped <= 0 || env.stateHandsIn <= 0 || env.stateHandsIn == env.stateDropped || !env.offCarryHeading || !env.offFrame || !env.offHeading || !env.offYaw || !env.offTilt || !env.offHeadOff || !env.offDropHeading || !env.offNoAim)
		return refuse(why, cap, "one of her fields was not given");
	if (!env.offYawAim || !env.offYawMode || !env.offYawLow || !env.offYawHigh || !env.offTiltAim || !env.offTiltMode || !env.offTiltLow || !env.offTiltHigh || env.aiming <= 0) return refuse(why, cap, "one of the fields her head is aimed with was not given");
	if (!env.runs || !env.nRuns || !env.face) return refuse(why, cap, "the frames were not given");
	for (i = 0; i < env.nRuns; i++) if (env.runs[i][0] <= 0 || env.runs[i][1] < env.runs[i][0] || env.runs[i][2] < 0 || env.runs[i][2] >= LOOK_KINDS || (i && env.runs[i][0] <= env.runs[i - 1][1])) return refuse(why, cap, "run %u of the frames is %d to %d, kind %d", i, env.runs[i][0], env.runs[i][1], env.runs[i][2]);
	if (env.nPlayRuns && (!env.playRuns || !env.playFace)) return refuse(why, cap, "the frames of her play were not given");
	g_env = env;
	memset(&g_st, 0, sizeof(g_st)); memset(g_rec, 0, sizeof(g_rec)); g_clock = 0; g_saidUp = g_saidTurn = g_saidLay = g_saidQuick = g_saidCarry = g_saidSwing = g_saidPlay = false;
	g_patch[0].name = "UpdateFudgers"; g_patch[0].slot = env.slotUpdate; g_patch[0].expect = env.stockUpdate; g_patch[0].replacement = (void *)update_slot; g_patch[0].savedOrig = &g_orig;
	if (patch_slots_install(env.vtable, env.slots, g_patch, 1, w, sizeof(w)) != PATCH_OK) { memset(g_patch, 0, sizeof(g_patch)); g_orig = NULL; return refuse(why, cap, "the baby's table: %s", w); }
	g_installed = g_on = true;
	return true;
}
void lielook_remove(void)
{
	if (g_patch[0].replacement) patch_slots_remove(g_env.vtable, g_env.slots, g_patch, 1);
	memset(g_patch, 0, sizeof(g_patch)); memset(g_rec, 0, sizeof(g_rec)); g_installed = g_on = false;
}
bool lielook_live(void) { return g_on; }
bool lielook_holds(char *why, unsigned cap) { return g_patch[0].replacement ? patch_slots_hold(g_env.vtable, g_env.slots, g_patch, 1, why, cap) : refuse(why, cap, "nothing is in the table"); }
void *lielook_slot_value(unsigned slot) { return g_patch[0].replacement ? patch_replacement_for(g_patch, 1, slot) : NULL; }
void lielook_stats(LieLookStats *out) { if (out) *out = g_st; }
void lielook_summary(char *out, unsigned cap)
{
	if (!out || !cap) return;
	_snprintf(out, cap, "lie look: %u updates with her head up and her face to you (taken over %u times, given back %u), %u of them looking at what the game had for her; %u glances, her head sank %u times; turned side-on as she was laid down %u, on in a roll %u, slowly where she lay %u, quickly as she had just been put down %u; carried in to face you %u, swings taken back %u; with you while she played on her tummy %u times, %u updates; faults %u",
	          g_st.updates, g_st.taken, g_st.given, g_st.looked, g_st.glances, g_st.droops, g_st.lays, g_st.rolls, g_st.turns, g_st.quick, g_st.carries, g_st.swings, g_st.plays, g_st.playUpdates, g_st.faults);
	out[cap - 1] = 0;
}
