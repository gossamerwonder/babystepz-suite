#pragma once
#define NOMINMAX
#include <windows.h>

enum PzfKind { PZK_LABEL = 0, PZK_CHECK, PZK_BUTTON, PZK_COMBO, PZK_SPIN, PZK_EDIT, PZK_GROUP, PZK_LINE_TOP, PZK_LINE_RIGHT, PZK_PANEL, PZK_LIST, PZK_GRID, PZK_IMAGE };
#define PZF_AUTO     0x01u
#define PZF_DEFAULT  0x02u
#define PZF_CANCEL   0x04u
#define PZF_OFF      0x08u
#define PZF_BOLD     0x10u
#define PZF_LINK     0x20u
#define PZF_MAX_CTLS 24

struct PzfCtl {
	PzfKind kind; int parent;
	int x, y, w, h;
	const wchar_t *text, *items;
	int tab;
	unsigned flags; int anchors;
	int result;
	int lo, hi;
};
struct PzfForm {
	const wchar_t *caption; int cw, ch;
	bool sizeable; int minW, minH, maxW, maxH;
	const PzfCtl *ctl; int n;
};

struct PzfWin;
struct PzfHooks {
	void (*start)(PzfWin &w);
	void (*press)(PzfWin &w, int i);
	bool (*view)(PzfWin &w, int i, HWND h, UINT m, WPARAM a, LPARAM b, LRESULT *r);
	void (*gone)(PzfWin &w);
};
struct PzfWin {
	HWND dlg; const PzfForm *form; const PzfHooks *hooks; void *user;
	HWND ctl[PZF_MAX_CTLS]; HFONT font, bold, link; int dpi;
	bool loading;
	bool stay;
	bool modal;
};

int  pzf_modal(HINSTANCE inst, const PzfForm &f, const PzfHooks &h, HWND owner, void *user);
HWND pzf_open(HINSTANCE inst, const PzfForm &f, const PzfHooks &h, HWND owner, void *user);
void pzf_close(PzfWin &w, int result);

int  pzf_px(const PzfWin &w, int v);
void pzf_set_text(PzfWin &w, int i, const wchar_t *t);
void pzf_enable(PzfWin &w, int i, bool on);
void pzf_check(PzfWin &w, int i, bool on);
bool pzf_checked(PzfWin &w, int i);
void pzf_pick(PzfWin &w, int i, int item);
int  pzf_picked(PzfWin &w, int i);
bool pzf_number(PzfWin &w, int i, int *v);
int  pzf_which(const PzfWin &w, HWND h);

void pzf_log(void (*log)(const char *fmt, ...));
