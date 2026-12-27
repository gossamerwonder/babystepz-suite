#define BABYSTEPZ_PART
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <process.h>
#include <psapi.h>
#include <stdio.h>
#include <stdarg.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <wrl.h>
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
namespace babybook {
#include "../BabyBook-web/window/src/bookwindow.cpp"
}

void babybook_attach(HMODULE self) { babybook::attach(self); }
void babybook_start(void) { babybook::boot(); }
