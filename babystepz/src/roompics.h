#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>

#define ROOMPICS_W 220
#define ROOMPICS_H 44
#define ROOMPICS_DIR "\\Resource\\Planner\\Menu\\"

std::string roompics_key(const std::string &envPath);

HBITMAP roompics_strip(const char *gameDir, const std::string &envPath, unsigned tint, int pct, std::string *why);

HBITMAP roompics_dib(int w, int h, const DWORD *px);
