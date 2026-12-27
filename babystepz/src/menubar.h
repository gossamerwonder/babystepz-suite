#pragma once
#define NOMINMAX
#include <windows.h>

#define MENUBAR_EXIT        20003u
#define MENUBAR_SAVER_NOW   20001u
#define MENUBAR_GENERAL     20010u
#define MENUBAR_SAVER       20012u
#define MENUBAR_CLEANUP     20014u
#define MENUBAR_HELP_ABOUT  20024u
#define MENUBAR_BOOK        20060u
#define MENUBAR_VOICE       20063u
#define MENUBAR_RENAME_0    22000u
#define MENUBAR_SEND_0      24000u
#define MENUBAR_GET_0       26000u
#define MENUBAR_DEBUG_GOALS 46001u

#define MENUBAR_BABY        "&Baby"
#define MENUBAR_OURS_FIRST  0xA600u
#define MENUBAR_OURS_LAST   0xA62Fu

struct MenubarItems {
	HMENU       sliders;
	const char *slidersText;
	const char *sendAll, *globalSliders, *undress, *adopt;
	bool        rename;
	const char *tidy, *speed, *petza, *planner, *settings;
	HMENU       sort;
	const char *sortText;
	bool        petzaTick;
	bool        debugGoals;
	const char *debugOptions;
	UINT        idSendAll, idGlobalSliders, idUndress, idAdopt, idTidy, idSpeed, idPetza, idPlanner, idSettings, idDebugOptions;
};

int   menubar_check(HMENU bar, const MenubarItems &it, char *why, unsigned cap);

HMENU menubar_baby(void);
HMENU menubar_options(void);
void  menubar_forget(void);
