#pragma once
#define NOMINMAX
#include <windows.h>

struct PetzaPortBaby { int id; void *sprite; char name[64]; };

struct PetzaPortHost {
	HMODULE        toy;
	unsigned char *exe;
	const char    *gameDir;
	const char    *iniPath;
	HWND (*mainWindow)(void);
	void (*log)(const char *fmt, ...);
	int  (*babies)(PetzaPortBaby *out, int cap);
	bool (*babySliders)(int id, char *why, unsigned cap);
	bool (*brainSliders)(char *why, unsigned cap);
	int  (*slidersOnTop)(int set);
	int  (*irises)(int set, char *why, unsigned cap);
	bool (*diaperBoxWorks)(void);
	bool (*older)(const char *path);
	bool (*sceneCrop)(const void *area, int out[4]);
	void (*sceneView)(const void *area);
	int  (*pickProfile)(void);
	void (*quit)(void);
	bool (*run)(const char *command);
	const char *petzaKey;
};

bool petzaport_install(const PetzaPortHost &host);

void petzaport_module_recrop(void *area, bool whole);

void petzaport_module_verify(const char *pass);

const char *petzaport_module_caption(void);
bool petzaport_module_has_menu(void);
void petzaport_module_join(HMENU popup);
void petzaport_module_popup(HMENU opening);
bool petzaport_module_command(UINT id);
bool petzaport_module_speed(bool open);

bool petzaport_module_photo_keys(void);

struct PetzaPortSettings {
	int hideNav, stopWalking, diapers;
	int slidersTop, photoNames, transparent, profiles;
	int closet;
	int camera;
	int speedMs;
};
#define PETZAPORT_SPEED_DEFAULT 30
bool petzaport_module_get(PetzaPortSettings *s);
bool petzaport_module_set(const PetzaPortSettings &was, const PetzaPortSettings &now, char *why, unsigned cap);

bool petzaport_module_reset_messages(char *why, unsigned cap);

const char *petzaport_drive_name(int i);

void petzaport_module_stop(void);
