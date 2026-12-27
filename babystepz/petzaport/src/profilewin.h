#pragma once
#define NOMINMAX
#include <windows.h>
#include <vector>
#include "profiles.h"

struct PwEnv {
	HINSTANCE inst;
	HWND (*owner)(void);
	ProfileStore *store;
	bool (*enabled)(void);
	bool (*setEnabled)(bool on, char *why, unsigned cap);
	void (*help)(HWND from, int context);
	void (*icons)(std::vector<PiImage> &list);
	void (*log)(const char *fmt, ...);
};
bool profilewin_init(const PwEnv &env);
void profilewin_manage(void);
int  profilewin_choose(void);

std::wstring profilewin_line(const ProfileStore &s, int i, bool current);
void profilewin_icons(std::vector<PiImage> &list);
