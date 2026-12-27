#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

struct CamSite { unsigned char *at; unsigned va; const unsigned char *stock; unsigned len; };
struct CamEnv {
	CamSite fill, save, name, pattern, dialog;
	unsigned fillOff, nameSteal;
	void *frameBack;
	unsigned portBitmap, portOrigin;
	const char *gameDir;
	void (*who)(std::vector<std::string> &names);
	void (*log)(const char *fmt, ...);
};
struct CamChoice { int format; bool newNames, clear; };
#define CAM_CLEAR_COLOUR 253

bool camera_install(const CamEnv &env, char *why, unsigned cap);
bool camera_on(void);
void camera_set(const CamChoice &c);
CamChoice camera_get(void);
bool camera_verify(void);
void camera_stop(void);

std::string camera_name(std::vector<std::string> names, const SYSTEMTIME &t, int format, size_t most);
