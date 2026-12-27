#pragma once
#define NOMINMAX
#include <windows.h>

#define PHOTODLG_SAVE      1
#define PHOTODLG_CANCEL    2
#define PHOTODLG_HELP      9
#define PHOTODLG_ANOTHER   1052
#define PHOTODLG_OTHER     1053
#define PHOTODLG_ALL       1054
#define PHOTODLG_BOOK      1213
#define PHOTODLG_FRAME     1214

bool photodlg_start(void (*log)(const char *fmt, ...), char *why, unsigned cap);
void photodlg_stop(void);
int  photodlg_arrange(HWND dlg);
