#pragma once
#define NOMINMAX
#include <windows.h>

#define BSMENU_ID_SETTINGS   0xA600u
#define BSMENU_ID_ADOPT      0xA601u
#define BSMENU_ID_SENDALL    0xA602u
#define BSMENU_ID_UNDRESS    0xA603u
#define BSMENU_ID_TIDY       0xA604u
#define BSMENU_ID_SPEED      0xA605u
#define BSMENU_ID_PETZA      0xA606u
#define BSMENU_ID_PLANNER    0xA607u
#define BSMENU_ID_DEBUG_OPTIONS 0xA608u
#define BSMENU_CAPTION       "Babystepz"
#define BSMENU_ITEM_SETTINGS "Settings..."
#define BSMENU_ITEM_ADOPT    "Adopt a baby (serial code)..."
#define BSMENU_ITEM_SENDALL  "Send all babyz to Grandma's House"
#define BSMENU_ITEM_TIDY     "Clean up loose clothes in the room"
#define BSMENU_ITEM_UNDRESS  "Remove all clothing from all babyz in the room"
#define BSMENU_ITEM_SPEED    "Set game speed..."
#define BSMENU_ITEM_PETZA    "Show the PetzA menu"
#define BSMENU_ITEM_PLANNER  "Planner..."
#define BSMENU_ITEM_DEBUG_OPTIONS "Debug Options..."
#define BSMENU_ITEM_SETTINGS_LONG "Babystepz Settings..."

struct BsMenuOpts {
	HWND   (*findMain)(void);
	int   (*openSettings)(HWND owner, char *why, unsigned cap);
	int   (*openDebug)(HWND owner, char *why, unsigned cap);
	void  (*log)(const char *fmt, ...);
	void  (*warn)(const char *text);
	unsigned pollMs;
	void  (*onAdopt)(void);
	void  (*onSendAll)(void);
	void  (*onUndress)(void);
	void  (*onTidy)(void);
	int   (*openGeneral)(HWND owner, char *why, unsigned cap);
	UINT     generalId;
	bool  (*shiftDown)(void);
	const char *(*moreCaption)(void);
	void  (*moreJoin)(HMENU popup);
	void  (*morePopup)(HMENU opening);
	bool  (*moreCommand)(UINT id);
	const char *subCaption;
	void  (*subFill)(HMENU sub);
	bool  (*subCommand)(UINT id);
	UINT   subFirst, subLast;
	bool   newMenus;
	bool   rename;
	bool   debugGoals;
	bool  (*speed)(bool open);
	bool  (*planner)(bool open);
	int   (*petzaMenu)(int set);
	bool  (*openBook)(void);
	HMENU (*sliders)(HMENU baby);
	const char *slidersText, *globalText;
	UINT   globalId;
};

enum BsMenuState {
	BSMENU_OFF = 0,
	BSMENU_WAITING = 1,
	BSMENU_OPEN = 2,
	BSMENU_REFUSED = 3
};

bool bsmenu_start(const BsMenuOpts &o);

BsMenuState bsmenu_try(void);

void bsmenu_stop(void);

BsMenuState bsmenu_state(void);
HMENU bsmenu_submenu(void);
bool bsmenu_new_menus(void);
const char *bsmenu_why(void);
