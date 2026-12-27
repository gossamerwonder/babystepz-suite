#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

struct GoEngine {
	unsigned char **shl;
	unsigned char **ssv;
	unsigned char **dlg;
	void         **areaHere;
	unsigned char **chestRecords;
	char          *chestInUse;
	void (__cdecl    *setCase)(const char *);
	void (__fastcall *saveGlobals)(void *self, void *edx);
	void (__fastcall *mute)(void *self, void *edx);
	void (__fastcall *unMute)(void *self, void *edx);
};

enum { GO_TIPS = 0, GO_SOUNDS, GO_FRONT, GO_AUTOSAVE, GO_BUBBLES, GO_BOXES };
extern const int GO_BOX_IDS[GO_BOXES];

struct GoState {
	bool box[GO_BOXES] = {};
	bool full = true;
	std::vector<std::string> chests;
	int inUse = -1;
	std::string inUseName;
	int pick = -1;
};

bool go_engine_live(GoEngine &e, char *why, unsigned cap);

bool go_read(const GoEngine &e, GoState &s, char *why, unsigned cap);

bool go_apply(const GoEngine &e, const GoState &opened, const GoState &now, std::string &log, char *why, unsigned cap);

bool go_reset_warnings(const GoEngine &e, char *why, unsigned cap);

struct SkinState {
	bool present = false;
	std::vector<std::string> skins;
	std::string current;
};
SkinState skin_read(const char *gameDir);
bool skin_write(const char *gameDir, const std::string &name, char *why, unsigned cap);

std::string go_chest_label(const std::string &name);
bool go_chest_picture(const char *gameDir, const std::string &name, int w, int h, HBITMAP *out, char *why, unsigned cap);
