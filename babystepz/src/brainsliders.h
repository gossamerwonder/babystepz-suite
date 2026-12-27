#pragma once
#define NOMINMAX
#include <windows.h>

#define BRAIN_MAX_DRIVES   32
#define BRAIN_MAX_BABIES   64
#define BRAIN_MAX_WINDOWS  24
#define BRAIN_LABEL_CAP    40
#define BRAIN_NAME_CAP     64
#define BRAIN_ALL          (-1)

#define BRAIN_ID_GLOBAL    0xA60Fu
#define BRAIN_ID_FIRST     0xA610u
#define BRAIN_ID_LAST      0xA62Fu
#define BRAIN_SUBMENU      "Brain sliders"
#define BRAIN_JOIN_CAPTION "Babystepz"
#define BRAIN_MENU_GLOBAL  "Global brain sliders..."
#define BRAIN_TITLE_GLOBAL "Global brainsliders"

#define BRAIN_CTL_BAR      1000
#define BRAIN_CTL_VALUE    1100
#define BRAIN_CTL_LABEL    1200

struct BrainBaby {
	int   id;
	char  name[BRAIN_NAME_CAP];
	void *sprite;
};

struct BrainOpts {
	HINSTANCE inst;
	HWND  (*findMain)(void);
	int   (*listBabies)(BrainBaby *out, int cap);
	int   (*driveCount)(void *sprite);
	int   (*getDrive)(void *sprite, int i);
	void  (*setDrive)(void *sprite, int i, int v);
	char  labels[BRAIN_MAX_DRIVES][BRAIN_LABEL_CAP];
	int   nLabels;
	int   renameDrive;
	char  renameTo[BRAIN_LABEL_CAP];
	int   rangeMax;
	bool  onTop;
	bool  petza;
	bool  (*petzaOurs)(void);
	char  petzaItem[BRAIN_LABEL_CAP], petzaGlobal[BRAIN_LABEL_CAP];
	char  petzaForm[BRAIN_LABEL_CAP];
	bool  menu;
	void  (*log)(const char *fmt, ...);
	unsigned refreshMs;
	unsigned pollMs;
	bool  noHooks;
};

int brain_dialog_labels(const void *tmpl, unsigned len, int firstBar, char (*out)[BRAIN_LABEL_CAP], int cap, char *why, unsigned whycap);

bool brain_start(const BrainOpts &o, char *why, unsigned cap);
void brain_stop(void);
bool brain_running(void);

bool brain_filter(MSG *m);
void brain_init_popup(HMENU m);
void brain_poll(void);
int  brain_grey_petza(HMENU m);
bool brain_petza_form(HWND h);

int  brain_open(int target);
void brain_refresh_all(void);
HWND brain_window_for(int target);
int  brain_window_count(void);
void brain_set_on_top(bool on);
bool brain_on_top(void);
HMENU brain_submenu(void);
HMENU brain_host(HMENU top);
