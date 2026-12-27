#pragma once
#include <windows.h>
#include "bytepatch.h"

struct ScrollEnv {
	char       **shl;
	void       **stage;
	void       **screenPort;
	unsigned     offMainWnd;
	unsigned     offDrawWnd;
	unsigned     offScreen;
	unsigned     offOrigin;
	unsigned     offView;
	unsigned     offStageTile, offStageSave, offStageDraw, offStageRedo;
	unsigned     slotBounds;
	unsigned     offPortOrigin, offPortW, offPortH;
	BytePatch    stageRect;
	BytePatch    tileX, tileY;
	BytePatch    clip;
	const char  *sceneType;
	unsigned     slotClip, slotProps;
	void (__fastcall *redoStage)(void *stage, void *edx);
	void      *(*areaNow)(void);
	bool       (*cropOf)(const void *area, int out[4]);
	void       (*refit)(void *area, bool whole);
	int          line;
	bool         startAtBottom;
	void       (*log)(const char *fmt, ...);
};

int  scroll_world(int client, int scene);
int  scroll_clamp(int pos, int client, int scene);
int  scroll_move(int pos, int code, int track, int client, int scene, int line);
void scroll_stage_rect(const int screen[4], int needW, int needH, int out[4]);
void scroll_bars_for(int fullW, int fullH, int sceneW, int sceneH, int barW, int barH, bool *across, bool *down);

bool scroll_install(const ScrollEnv &env, char *why, unsigned whyCap);
bool scroll_holds(char *why, unsigned whyCap);
void scroll_tick(void);
void scroll_remove(void);
void scroll_view_of(const void *area, int *x, int *y);
bool scroll_is_playscene(const void *area, const char *type);
bool scroll_crop_of(const void *area, int out[4]);

struct ScrollStats { int sceneW, sceneH, clientW, clientH, x, y; unsigned scenes, grows, moves, crops, refits; bool subclassed; };
void scroll_stats(ScrollStats *out);
