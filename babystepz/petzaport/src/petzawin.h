#pragma once
#define NOMINMAX
#include <windows.h>

enum PzwSetting {
	PZS_SLIDERS_TOP = 0,
	PZS_NAME_TAGS,
	PZS_HIDE_NAV, PZS_DIAPERS, PZS_WALK, PZS_IRISES,
	PZS_CLOSET,
	PZS_CAMERA,
	PZS_PHOTO_NAMES, PZS_TRANSPARENT,
	PZS_SPEED,
	PZS_COUNT
};
#define PZW_SPEED_DEFAULT 30

struct PzwEnv {
	HINSTANCE inst;
	HWND (*owner)(void);
	int  (*get)(PzwSetting s);
	bool (*set)(PzwSetting s, int value, char *why, unsigned cap);
	void (*help)(HWND from, int context);
	bool (*resetMessages)(char *why, unsigned cap);
	void (*log)(const char *fmt, ...);
	int  (*box)(HWND from, const wchar_t *text, const wchar_t *title, UINT flags);
	void (*openLink)(HWND from, const wchar_t *where);
};
#define PZHELP_PROFILES 3
#define PZHELP_SETTINGS 4
#define PZHELP_WELCOME  5

bool petzawin_init(const PzwEnv &env);
void petzawin_settings(void);
void petzawin_speed(void);
void petzawin_about(void);
void petzawin_stop(void);
int  petzawin_box(HWND from, const wchar_t *text, const wchar_t *title, UINT flags);
