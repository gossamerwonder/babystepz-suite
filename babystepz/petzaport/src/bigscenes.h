#pragma once
#define NOMINMAX
#include <windows.h>

enum BsSiteId {
	BSS_WIDTH,
	BSS_HEIGHT,
	BSS_MOVE,
	BSS_COUNT
};
struct BsSite { const char *name; unsigned char *at; const unsigned char *stock; unsigned len, va; };

struct BsEnv {
	BsSite site[BSS_COUNT];
	int thisDisp;
	int stockW, stockH;
	unsigned mapOff; const void *mapVtable;
	unsigned mapRows, mapCols, mapScale;
	char *const *stage; unsigned stagePort, portW, portH;
	unsigned slotMax, slotMove, slotOrigin, slotLoadLoc;
	int *loc; const char *locName;
	HWND (*window)(void);
	bool (*sceneName)(char *name, unsigned cap);
	void (*log)(const char *fmt, ...);
	bool (*crop)(const void *area, int out[4]);
	void (*view)(const void *area);
	bool startStock;
};

bool bigscenes_install(const BsEnv &env, char *why, unsigned cap);
bool bigscenes_refit(void *area, bool whole);
bool bigscenes_verify(void);
void bigscenes_stop(void);

bool bs_fit(RECT &r, int prevW, int prevH, int maxW, int maxH, bool exact, const RECT &work);
void bs_start(RECT &r, int stockW, int stockH, int maxW, int maxH, const RECT &work);

#define BS_SIZE_MAX 8192
