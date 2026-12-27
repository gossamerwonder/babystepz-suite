#pragma once
#define NOMINMAX
#include <windows.h>

struct BoardEnv {
	void      **voiceRecCell;
	unsigned    offCurrPhrase;
	void       *dictionary;
	unsigned    offConceptCount;
	unsigned    offWordCount;
	void       *fnWordForString;
	void       *fnConceptForWord;
	const char *goodWord, *badWord;
	int         goodConcept, badConcept;
	void      (*log)(const char *fmt, ...);
	void      (*note)(const char *fmt, ...);

	int         soundWord, soundConcept;

	void       *spriteList;
	unsigned    offListData, offListCount;
	unsigned    vslotIsBaby;
	unsigned    vslotBehindDoor;
	unsigned    vslotAdoptedIndex;
	unsigned    offName, nameLen;
	void       *adoptedList;
	unsigned    adoptedStride;
	unsigned    offAdoptedName;
	void       *focus;
	unsigned    offFocusCharacter;
	void       *fnSetFocus;
	int         nameWordBase;
	int         myNameConcept;

	void       *fnReact;
	int         reactConcept;
};

enum BoardBind {
	BOARD_BOUND = 0,
	BOARD_NOT_READY,
	BOARD_REFUSED
};

BoardBind board_bind(const BoardEnv &env, char *why, unsigned whyCap);

enum BoardFace { FACE_GOOD = 0, FACE_BAD = 1 };

struct BoardSaid {
	int  heard, unknown, dropped;
	int  named;
	int  sounds;
	bool refused;
	char heardText[120];
	char unknownText[120];
	char refusedWhy[120];
};

bool board_say_face(BoardFace f, const char *why);

struct BoardWink { int babies, reacted, faulted; bool refused; char refusedWhy[120]; };
bool board_wink(BoardWink *out);
void board_say(const char *text, BoardSaid *out);
bool board_pump(DWORD nowMs);
unsigned board_pending(void);

struct BoardStats { unsigned said, written, unknown, dropped, keyNo, keyGood, names, sounds, refused, focusSet, winks, winkBabies, winkFaults, keyHot; };
void board_stats(BoardStats *s);

bool board_watch_focus(void);
bool board_focus_name(char *buf, unsigned cap);

struct BoardHotkey {
	int         vk;
	void      (*fn)(void);
	const char *what;
};
#define BOARD_MAX_HOTKEYS 12
enum { BOARD_BACK = -1, BOARD_SMILE = 0, BOARD_FROWN = 1, BOARD_BOX = 2, BOARD_WINK = 3, BOARD_BUTTON = 16 };
struct BoardView {
	int         flash;
	int         over, down;
	bool        typing, caret;
	const char *text;
	const char *status;
	const char *talkingTo;
};
struct BoardPlate {
	void (*size)(int *w, int *h);
	int  (*hit)(int x, int y);
	void (*paint)(HWND h, const BoardView &v);
	void (*press)(int button);
	bool (*tick)(HWND h, const BoardView &v);
	const char *keyX, *keyY;
	POINT start;
};
struct BoardUiOpts {
	const BoardPlate *plate;
	HWND        owner;
	bool        show;
	int         noKey;
	int         goodKey;
	bool        wink;
	const char *iniPath;
	unsigned    pumpMs;
	BoardHotkey hot[BOARD_MAX_HOTKEYS];
};
bool board_ui_open(const BoardUiOpts &o, char *why, unsigned whyCap);
void board_ui_close(void);
HWND board_ui_hwnd(void);
bool board_ui_typing(void);
const char *board_ui_text(void);
bool board_ui_point(int part, POINT *pt);
void board_ui_size(int *w, int *h);
const char *board_ui_status(void);
void board_ui_refresh(void);
void board_ui_say(const char *s);
void board_ui_render(HDC dc);

void board_reset(void);
