#pragma once
#include <windows.h>

enum OptPart {
	OPT_DIALOG_PROC = 0,
	OPT_PART_COUNT
};

struct OptionsEnv {
	unsigned char *win[OPT_PART_COUNT];
	void          *stockProc;
	unsigned char **shlCell;
	void          *saveGlobals;
	void          (__cdecl *getPetzString)(int id, char *buf, unsigned cap);
	unsigned char **hereCell;
	const int     *chestCur, *chestOrig;
	bool           hideStartup;
	bool           picker;
	bool           wallOk;
	unsigned       listMax;
	void         (*log)(const char *fmt, ...);
};

void options_init(const OptionsEnv &env);

bool options_install_dialog(char *why, unsigned cap);

bool options_holds(OptPart part, char *why, unsigned cap);
bool options_installed(OptPart part);

bool options_remove(OptPart part);

int         options_wall_scan(void);
const char *options_wall_file(int i);
void        options_wall_label(int i, char *out, unsigned cap);
int         options_wall_current(void);
HBITMAP     options_wall_bitmap(int i);
bool        options_wall_set(int i);
void        options_wall_free(void);

void       *options_dlgproc(void);
int         options_pick(void);
int         options_list_count(void);
const char *options_list_file(int i);
void        options_reset(void);
int         opt_scroll_pos(int cur, int count, int code, int thumb);
bool        opt_bmp_header_ok(const unsigned char *b, unsigned n, char *why, unsigned cap);

#define OPT_LIST_MAX       2000u
