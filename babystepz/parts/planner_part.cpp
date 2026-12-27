#define BABYSTEPZ_PART
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <bcrypt.h>
#include <process.h>
#include <stdio.h>
#include <stdarg.h>
#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <wrl.h>
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
namespace planner {
#include "../Planner-web/window/src/plannerwindow.cpp"
}

void planner_attach(HMODULE self) { planner::attach(self); }
void planner_start(void) { planner::boot(); }
bool planner_leaves(const char *path) { return planner::room_leaves(path); }
void planner_season_changed(void) { planner::season_changed(); }
