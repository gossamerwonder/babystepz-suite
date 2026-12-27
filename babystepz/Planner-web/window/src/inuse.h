#pragma once
#include "gamecode.h"

namespace inuse {
static HWND g_ear; static SRWLOCK g_lock = SRWLOCK_INIT; static Set *g_found;
static const unsigned long WATCHES[] = { 0x7C63D8, 0x7C63DC, 0x7C63E8 }, SPRITES = 0x7C7410 + 0x40;

static bool get(void *to, unsigned long from, size_t n) { __try { memcpy(to, (const void *)from, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool same_code(const GameCode &c) { __try { return !memcmp((const void *)c.at, c.bytes, c.size); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
template <size_t N> static bool code_is(const GameCode (&l)[N]) { for (const auto &c : l) if (!same_code(c)) return false; return true; }
static int is_baby(unsigned long sprite) { __try { return (*(bool (__thiscall ***)(unsigned long))sprite)[7](sprite); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; } }

static bool watching()
{
	for (unsigned long w : WATCHES) { unsigned long on = 0; if (!get(&on, w, 4) || !on) return false; }
	return true;
}
static bool find(Set &busy)
{
	unsigned long list[2], sprite, body, clothing, worn[5];
	if (!get(list, SPRITES, sizeof(list)) || list[1] > 20000) return false;
	for (unsigned long i = 0; i < list[1]; i++) {
		char path[0x107] = "";
		if (!get(&sprite, list[0] + 4 * i, 4)) return false;
		if (!sprite) continue;
		if (!get(path, sprite + 0x3E10 + 0x202, sizeof(path) - 1)) return false;
		std::string f = strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path, end = f.size() > 4 ? f.substr(f.size() - 4) : "";
		if (!_stricmp(end.c_str(), ".clo") || !_stricmp(end.c_str(), ".toy")) busy.insert(lower((_stricmp(end.c_str(), ".clo") ? L"toyz/" : L"clothes/") + from_ansi(f)));
		int baby = is_baby(sprite);
		if (baby < 0) return false;
		if (!baby) continue;
		if (!get(&body, sprite + 0x7560, 4) || !get(&clothing, body + 0x5580, 4) || !get(worn, clothing, sizeof(worn)) || worn[1] > 200 || worn[4] > 200) return false;
		for (unsigned long k = 0; k < worn[1] + worn[4]; k++) {
			std::string piece(0xC4, 0); Set files;
			if (!get(&piece[0], (k < worn[1] ? worn[0] + 0x110 * k : worn[3] + 0x128 * (k - worn[1])) + 4, piece.size())) return false;
			clothes_in(piece, files);
			for (const auto &c : files) busy.insert(L"clothes/" + c);
		}
	}
	return true;
}
static LRESULT CALLBACK ear(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m != WM_APP) return DefWindowProcW(h, m, w, l);
	Set busy; bool ok = false;
	try { ok = find(busy); } catch (...) {}
	if (!ok) return 2;
	AcquireSRWLockExclusive(&g_lock); g_found->swap(busy); ReleaseSRWLockExclusive(&g_lock);
	return 1;
}
static bool listen(HINSTANCE self)
{
	if (!code_is(CODE_START) || !code_is(CODE_SPRITES)) return false;
	WNDCLASSW c = {}; c.lpfnWndProc = ear; c.hInstance = self; c.lpszClassName = L"PlannerAsks"; RegisterClassW(&c);
	g_found = new Set;
	g_ear = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, self, NULL);
	return g_ear != NULL;
}
static bool ask(Set &busy)
{
	DWORD_PTR said = 0;
	if (!g_ear || !watching() || !SendMessageTimeoutW(g_ear, WM_APP, 0, 0, SMTO_BLOCK, 3000, &said) || said != 1) return false;
	AcquireSRWLockShared(&g_lock); busy = *g_found; ReleaseSRWLockShared(&g_lock);
	return true;
}
}
