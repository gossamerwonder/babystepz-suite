#pragma once
#define NOMINMAX
#include <windows.h>

struct CfFound {
	bool petzaRuns; char petza[MAX_PATH];
};

struct CfEnv {
	char gameDir[MAX_PATH];
	HWND (*findMain)(void);
	bool (*ready)(void);
	bool (*petzaRuns)(char *file, unsigned cap);
	void (*show)(HWND owner, const char *text);
	void (*log)(const char *fmt, ...);
	bool quiet;
	unsigned delayMs;
};

void conflicts_scan(const CfEnv &e, CfFound &f);
void conflicts_text(const CfEnv &e, const CfFound &f, char *out, unsigned cap);

void conflicts_start(const CfEnv &e);
int  conflicts_try(DWORD now);
void conflicts_stop(void);
