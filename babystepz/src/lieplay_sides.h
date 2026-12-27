#pragma once
#include <string.h>
#include "lieplay.h"
#include "lieplay_pins.h"
#include "infantstay_pins.h"

static void lieplay_run(int run[2], unsigned first, unsigned last) { run[0] = (int)first; run[1] = (int)last; }
static void lieplay_sides(LiePlaySide sides[2])
{
	LiePlaySide &b = sides[0], &t = sides[1]; LiePlayGrip *g; int h;
	memset(sides, 0, 2 * sizeof(sides[0]));
	lieplay_run(b.calm, LPL_BACK_CALM_FIRST, LPL_BACK_CALM_LAST);
	lieplay_run(b.up, STAY_LIE_BACK_UP_FIRST, STAY_LIE_BACK_UP_LAST); lieplay_run(b.down, STAY_LIE_BACK_DOWN_FIRST, STAY_LIE_BACK_DOWN_LAST);
	lieplay_run(b.enter[0], LPL_BACK_ENTER_FIRST, LPL_BACK_ENTER_LAST); lieplay_run(b.leave[0], LPL_BACK_LEAVE_FIRST, LPL_BACK_LEAVE_LAST);
	lieplay_run(b.enter[1], LPL_LEFT_ENTER_FIRST, LPL_LEFT_ENTER_LAST); lieplay_run(b.leave[1], LPL_LEFT_LEAVE_FIRST, LPL_LEFT_LEAVE_LAST);
	lieplay_run(b.shake, LPL_BACK_SHAKE_FIRST, LPL_BACK_SHAKE_LAST);
	lieplay_run(b.swing[0], LPL_BACK_SWING_FIRST, LPL_BACK_SWING_LAST); lieplay_run(b.still[0], LPL_BACK_STILL_FIRST, LPL_BACK_STILL_LAST);
	lieplay_run(b.swing[1], LPL_LEFT_SWING_FIRST, LPL_LEFT_SWING_LAST); lieplay_run(b.still[1], LPL_LEFT_STILL_FIRST, LPL_LEFT_STILL_LAST);
	lieplay_run(b.look[1], LPL_LEFT_HOLD_FIRST, LPL_LEFT_HOLD_LAST);
	lieplay_run(b.over, LPL_BACK_SWING_FIRST, LPL_BACK_SWING_LAST); lieplay_run(b.pass, LPL_BACK_PASS_FIRST, LPL_BACK_PASS_LAST);
	lieplay_run(b.mouth[0], LPL_BACK_MOUTH_FIRST, LPL_BACK_MOUTH_LAST); b.mouthAt[0] = LPL_BACK_MOUTH_AT;
	b.layAt[0] = -1;
	b.layAt[1] = LPL_BACK_LEFT_OUT; lieplay_run(b.layRun[1], LPL_BACK_LEFT_FIRST, LPL_BACK_LEFT_LAST); b.layHub[1] = true;
	g = &b.grip[b.nGrips++]; g->floor = g->hand = g->rest = true; lieplay_run(g->out[0], LPL_BACK_ENTER_FIRST, LPL_BACK_ENTER_LAST);
	g = &b.grip[b.nGrips++]; g->left = g->hand = true;  lieplay_run(g->out[0], LPL_BACK_ENTER_FIRST, LPL_BACK_ENTER_LAST);
	lieplay_run(g->in[0], LPL_BACK_LEAVE_FIRST, LPL_BACK_LEAVE_LAST);
	g = &b.grip[b.nGrips++]; g->left = g->floor = g->hand = true; lieplay_run(g->out[0], LPL_BACK_LEFT_FIRST, LPL_BACK_LEFT_OUT);
	lieplay_run(g->in[0], LPL_BACK_LEFT_OUT + 1, LPL_BACK_LEFT_LAST);
	g = &b.grip[b.nGrips++]; g->left = g->hand = g->rest = true; lieplay_run(g->out[0], LPL_LEFT_ENTER_FIRST, LPL_LEFT_ENTER_LAST);
	lieplay_run(t.calm, LPL_TUMMY_CALM_FIRST, LPL_TUMMY_CALM_LAST);
	lieplay_run(t.up, STAY_LIE_TUMMY_UP_FIRST, STAY_LIE_TUMMY_UP_LAST); lieplay_run(t.down, STAY_LIE_TUMMY_DOWN_FIRST, STAY_LIE_TUMMY_DOWN_LAST);
	for (h = 0; h < 2; h++) {
		lieplay_run(t.enter[h], LPL_TUMMY_ENTER_FIRST, LPL_TUMMY_ENTER_LAST); lieplay_run(t.leave[h], LPL_TUMMY_LEAVE_FIRST, LPL_TUMMY_LEAVE_LAST);
		lieplay_run(t.look[h], LPL_TUMMY_LOOK_FIRST, LPL_TUMMY_LOOK_LAST); lieplay_run(t.mouth[h], LPL_TUMMY_SLIDE_FIRST, LPL_TUMMY_SLIDE_LAST); lieplay_run(t.layRun[h], LPL_TUMMY_SLIDE_FIRST, LPL_TUMMY_SLIDE_LAST);
	}
	lieplay_run(t.shake, LPL_TUMMY_SLIDE_FIRST, LPL_TUMMY_SLIDE_LAST);
	lieplay_run(t.over, LPL_TUMMY_SLIDE_FIRST, LPL_TUMMY_SLIDE_LAST); lieplay_run(t.pass, LPL_TUMMY_PASS_FIRST, LPL_TUMMY_PASS_LAST);
	t.mouthAt[0] = LPL_TUMMY_RIGHT_MOUTH; t.mouthAt[1] = LPL_TUMMY_LEFT_MOUTH; t.layAt[0] = LPL_TUMMY_RIGHT_OUT; t.layAt[1] = LPL_TUMMY_LEFT_OUT;
	lieplay_run(t.lift[0], LPL_TUMMY_LIFT_R_FIRST, LPL_TUMMY_LIFT_R_LAST); lieplay_run(t.lift[1], LPL_TUMMY_LIFT_L_FIRST, LPL_TUMMY_LIFT_L_LAST);
	g = &t.grip[t.nGrips++]; g->left = g->floor = g->hand = g->rest = true; lieplay_run(g->out[0], LPL_TUMMY_ENTER_FIRST, LPL_TUMMY_ENTER_LAST); lieplay_run(g->out[1], LPL_TUMMY_SLIDE_FIRST, LPL_TUMMY_LEFT_OUT);
	lieplay_run(g->in[0], LPL_TUMMY_LEFT_OUT + 1, LPL_TUMMY_SLIDE_LAST);
	g = &t.grip[t.nGrips++]; g->floor = g->hand = g->rest = true; lieplay_run(g->out[0], LPL_TUMMY_ENTER_FIRST, LPL_TUMMY_ENTER_LAST); lieplay_run(g->out[1], LPL_TUMMY_SLIDE_FIRST, LPL_TUMMY_RIGHT_OUT);
	lieplay_run(g->in[0], LPL_TUMMY_RIGHT_OUT + 1, LPL_TUMMY_SLIDE_LAST);
	g = &t.grip[t.nGrips++]; g->left = g->hand = true; lieplay_run(g->out[0], LPL_TUMMY_LIFT_L_FIRST, LPL_TUMMY_LIFT_L_UP); lieplay_run(g->in[0], LPL_TUMMY_LIFT_L_UP + 1, LPL_TUMMY_LIFT_L_LAST);
	g = &t.grip[t.nGrips++]; g->hand = true; lieplay_run(g->out[0], LPL_TUMMY_LIFT_R_FIRST, LPL_TUMMY_LIFT_R_UP); lieplay_run(g->in[0], LPL_TUMMY_LIFT_R_UP + 1, LPL_TUMMY_LIFT_R_LAST);
}
