#pragma once
#include <windows.h>

void babybook_attach(HMODULE self);
void babybook_start(void);
void planner_attach(HMODULE self);
void planner_start(void);
bool planner_leaves(const char *path);
void planner_season_changed(void);

extern "C" __declspec(dllexport) void __cdecl BabyBookWindow_Open(void);
extern "C" __declspec(dllexport) void __cdecl PlannerWindow_Open(void);
