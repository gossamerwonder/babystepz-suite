#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

#define BARMENU_ID_PLANNER      0xB001u
#define BARMENU_ID_OPTIONS      0xB002u
#define BARMENU_ID_TOYZ         0xB003u
#define BARMENU_ID_CLOTHES      0xB004u
#define BARMENU_ID_PLAYPEN      0xB005u
#define BARMENU_ID_CYCLE        0xB006u
#define BARMENU_ID_SWITCH       0xB007u
#define BARMENU_ID_CALENDAR     0xB008u
#define BARMENU_ID_NO_SEASONS   0xB009u
#define BARMENU_ID_WEATHER      0xB00Au
#define BARMENU_ID_DEBUG_OPTIONS 0xB00Bu
#define BARMENU_ID_ROOM         0xB100u
#define BARMENU_ID_SEASON       0xB300u
#define BARMENU_MAX             0x100u
#define BARMENU_INLINE_ROOMS    25
#define BARMENU_PIC_SPACER      38
#define BARMENU_PIC_ROW         44
#define BARMENU_ROW             22
#define BARMENU_SEP_ROW         9

struct BarMenuEnv {
	HWND        (*mainWindow)(void);
	const char   *iniPath, *gameDir;
	bool        (*planner)(bool open);
	void        (*options)(void);
	void        (*debugOptions)(void);
	void        (*tidyToyz)(void), (*tidyClothes)(void);
	void        (*rooms)(std::vector<std::string> *);
	std::string (*roomFile)(const char *room);
	std::string (*roomNow)(void);
	void        (*go)(const char *room);
	int         (*nightNow)(void);
	void        (*nightSwitch)(bool night);
	void        (*nightChanged)(void);
	bool        (*seasonNow)(void);
	void        (*closetFill)(HMENU);
	bool        (*closetCommand)(UINT id);
	const char   *closetCaption;
	bool        (*pictures)(void);
	HBITMAP     (*roomPicture)(const char *room);
	void        (*log)(const char *fmt, ...);
};
void barmenu_init(const BarMenuEnv &e);

void barmenu_settings(const RECT &button);
void barmenu_house(const RECT &button);
bool barmenu_same_button(const RECT &button);

HMENU barmenu_make_settings(void);
HMENU barmenu_make_house(void);
bool  barmenu_command(UINT id);
void  barmenu_done(void);
int   barmenu_pictures_shown(void);
