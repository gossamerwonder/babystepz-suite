#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

enum {
	PZ_HIDE_NAV = 0, PZ_NO_DIAPERS, PZ_STOP_WALKING, PZ_IRISES, PZ_NAME_TAGS, PZ_BRAIN_TOP, PZ_PHOTO_NAMES, PZ_TRANSPARENT, PZ_BOXES
};
extern const char *const PZ_BOX_CAPTIONS[PZ_BOXES];
enum { PZ_CAMERA = 0, PZ_CLOSET, PZ_COMBOS };
extern const char *const PZ_COMBO_FIRST[PZ_COMBOS];

struct PzBox   { bool found = false, enabled = false, on = false; };
struct PzCombo { bool found = false, enabled = false; int sel = -1; std::vector<std::string> items; };
struct PzState {
	bool menu = false;
	bool settings = false;
	PzBox box[PZ_BOXES];
	PzCombo combo[PZ_COMBOS];
	bool resetFound = false;
	bool speedFound = false; int speed = 0;
	bool profilesFound = false, profiles = false;
	std::string why;
};

bool pz_read(HWND game, PzState &s, std::string &log);
bool pz_apply(HWND game, const PzState &was, const PzState &now, std::string &log, std::string &err);
bool pz_reset_warnings(HWND game, std::string &log, std::string &err);
bool pz_default_speed(HWND game, int *speed, std::string &log, std::string &err);

UINT foreign_menu_id(HMENU bar, const char *item, const char *const *alsoHas, HMENU *popup);

struct Puppet {
	const char *item;
	const char *const *alsoHas;
	const char *cls;
	void (*act)(HWND w, void *ctx);
	void *ctx;
	std::string *timing = nullptr;
};
int puppet_run(HWND game, const Puppet &p, char *why, unsigned cap);

struct PuppetCtl { HWND h; std::string cls, text; bool enabled; };
std::vector<PuppetCtl> puppet_controls(HWND w);
void puppet_click(HWND ctl);
void puppet_select(HWND combo, int index);
