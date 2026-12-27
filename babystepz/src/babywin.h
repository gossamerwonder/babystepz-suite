#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

struct BabyWinBaby { int id; std::string name; bool operator==(const BabyWinBaby &o) const { return id == o.id && name == o.name; } };
struct BabyWinEnv {
	HINSTANCE   inst;
	HWND      (*mainWindow)(void);
	const char *gameDir;
	bool      (*here)(std::vector<BabyWinBaby> *out);
	bool      (*sliders)(int id, char *why, unsigned cap);
	bool      (*undress)(int id, char *why, unsigned cap);
	void      (*undressAll)(void);
	bool      (*send)(int id, char *why, unsigned cap);
	void      (*sendAll)(void);
	void      (*atGrandmas)(std::vector<std::string> *out);
	bool      (*bringHome)(const char *name, char *why, unsigned cap);
	void      (*openBook)(void);
	void      (*log)(const char *fmt, ...);
};
bool babywin_open(const BabyWinEnv &e, const RECT *beside, char *why, unsigned cap);
void babywin_close(void);
HWND babywin_hwnd(void);

#define BABYWIN_ROOM      100
#define BABYWIN_SLIDERS   101
#define BABYWIN_UNDRESS   102
#define BABYWIN_SEND      103
#define BABYWIN_UNDRESSALL 104
#define BABYWIN_SENDALL   105
#define BABYWIN_BOOK      106
#define BABYWIN_FIND      110
#define BABYWIN_GRANDMAS  111
#define BABYWIN_BRING     IDOK
#define BABYWIN_SAYS      120

std::string babywin_profile(const char *gameDir, const char *name);
bool babywin_matches(const std::string &name, const std::string &find);
void babywin_refresh(void);
