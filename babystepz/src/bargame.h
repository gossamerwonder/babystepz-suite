#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

enum { BARGAME_BAR = 1, BARGAME_PHOTO = 2, BARGAME_MIC = 4, BARGAME_ROOMS = 8, BARGAME_HOME = 16 };

struct BarGameEnv {
	void      *(*at)(unsigned va);
	unsigned    parts;
	const char *gameDir;
	HWND      (*mainWindow)(void);
	void      (*log)(const char *fmt, ...);
	bool      (*leaves)(const char *path);
};
void bargame_init(const BarGameEnv &e);

bool bargame_hide(bool away, char *why, unsigned cap);
void bargame_tick(void);
bool bargame_holds(char *why, unsigned cap);

bool bargame_photo(char *why, unsigned cap);

enum BarMic { BARMIC_NONE = -1, BARMIC_OFF = 0, BARMIC_ON = 1 };
BarMic bargame_mic(void);
bool bargame_mic_press(char *why, unsigned cap);

#define BARGAME_PLAYPEN "Playpen"
void bargame_rooms(std::vector<std::string> *names);
std::string bargame_room_file(const char *name);
std::string bargame_room_now(void);
void *bargame_area(const char *name);
bool bargame_go(const char *name, char *why, unsigned cap);

void bargame_at_grandmas(std::vector<std::string> *names);
bool bargame_bring_home(const char *name, char *why, unsigned cap);
