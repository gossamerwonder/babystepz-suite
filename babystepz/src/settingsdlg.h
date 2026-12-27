#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>

#define BSSET_TITLE "Babystepz Settings"

struct GoEngine;

struct SettingsWall {
	int     (*scan)(void);
	int     (*current)(void);
	void    (*label)(int i, char *out, unsigned cap);
	HBITMAP (*bitmap)(int i);
	bool    (*set)(int i);
	void    (*release)(void);
};

struct PzState;
struct BzApi;
struct SettingsPetza {
	bool (*read)(PzState &s, std::string &log);
	bool (*apply)(const PzState &was, const PzState &now, std::string &log, std::string &err);
	bool (*defaultSpeed)(int *speed, std::string &log, std::string &err);
	bool (*reset)(std::string &log, std::string &err);
};

struct SettingsDlgOpts {
	HINSTANCE   module;
	HWND        owner;
	const char *iniPath;
	void      (*log)(const char *fmt, ...);
	int       (*box)(HWND parent, const char *text, UINT flags);
	const GoEngine *game;
	const char *gameDir;
	bool        foreign;
	int         startPage;
	int (__cdecl *skinPreview)(const char *skin, int w, int h, unsigned *bgra, int strideBytes);
	bool        night;
	bool        splats;
	int       (*applyNow)(const char *key, long long value, char *why, unsigned cap);
	const SettingsWall *wall;
	const SettingsPetza *petza;
	bool       *planner;
	const BzApi *brightz;
	bool      (*barBuiltin)(const char *file, std::string *bytes);
	const SYSTEMTIME *now;
	int         hours;
};

int settingsdlg_run(const SettingsDlgOpts &o, char *why, unsigned cap);

HWND settingsdlg_create(const SettingsDlgOpts &o, char *why, unsigned cap);

HWND settingsdlg_window(void);

int  settingsdlg_debug_run(const SettingsDlgOpts &o, char *why, unsigned cap);
HWND settingsdlg_debug_create(const SettingsDlgOpts &o, char *why, unsigned cap);
HWND settingsdlg_debug_window(void);
