#pragma once
#include "barlayout.h"
#include "board.h"

struct BabyBarEnv {
	const char *gameDir;
	bool     (*builtin)(const char *file, std::string *bytes);
	BarBase  (*state)(BarButton b);
	void     (*act)(BarButton b);
	bool     (*tip)(BarButton b, char *out, unsigned cap);
	void     (*tick)(void);
	void     (*log)(const char *fmt, ...);
};
bool babybar_init(const BabyBarEnv &e, char *why, unsigned cap);
const BoardPlate *babybar_plate(void);
void babybar_closed(void);
bool babybar_button_rect(HWND bar, BarButton b, RECT *screen);
const char *babybar_from(void);

const BarLayout &babybar_layout(void);
const BarImage &babybar_painted(void);
const char *babybar_bubble(void);
