#pragma once
#include <windows.h>

namespace pause {

static const WPARAM GAME_TIMER = 1003;
static volatile LONG g_open;
static HWND volatile g_window;
static bool     g_still;
static HHOOK    g_hook;
static HWND     g_game;
static UINT_PTR g_watch;
static DWORD    g_drawn;
static unsigned g_beat;

static void sounds(bool stop)
{
	typedef void (__cdecl *PauseAll)(bool);
	PauseAll f = (PauseAll)GetProcAddress(GetModuleHandleW(NULL), "?XSoundPauseAll@XSound@@SAX_N@Z");
	if (f) __try { f(stop); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static bool seen(HWND h) { return IsWindowVisible(h) && !IsIconic(h); }
static bool ours(const wchar_t *name)
{
	DWORD pid = 0; HWND h = FindWindowW(name, NULL);
	return h && GetWindowThreadProcessId(h, &pid) && pid == GetCurrentProcessId() && seen(h);
}
static bool still() { HWND w = g_window; return g_open > 0 && (!w || seen(w)); }

static void keep_above()
{
	HWND w = g_window, up = g_game;
	if (!w || !g_game || !IsWindowVisible(g_game) || IsIconic(g_game)) return;
	for (int i = 0; i < 2000 && (up = GetWindow(up, GW_HWNDPREV)) != NULL; i++) if (up == w) return;
	up = GetWindow(g_game, GW_HWNDPREV);
	SetWindowPos(w, up ? up : HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

static LRESULT CALLBACK messages(int code, WPARAM removed, LPARAM l)
{
	MSG *m = (MSG *)l;
	if (code == HC_ACTION && removed == PM_REMOVE && m->hwnd && still()) {
		if (m->message == WM_TIMER && m->wParam == GAME_TIMER && GetAncestor(m->hwnd, GA_ROOT) == m->hwnd) {
			g_game = m->hwnd;
			if (g_drawn && GetTickCount() - g_drawn > 500 && GetUpdateRect(g_game, NULL, FALSE)) g_drawn = 0;
			if (g_drawn) m->message = WM_NULL; else g_drawn = GetTickCount() | 1;
		}
		else if (m->hwnd == g_game && (m->message == WM_LBUTTONDOWN || m->message == WM_LBUTTONDBLCLK || m->message == WM_RBUTTONDOWN || m->message == WM_RBUTTONDBLCLK)) {
			m->message = WM_NULL;
			if (HWND w = g_window) SetForegroundWindow(w);
		}
	}
	return CallNextHookEx(g_hook, code, removed, l);
}

static void CALLBACK watch(HWND, UINT, UINT_PTR, DWORD)
{
	bool now = still();
	if (now && (!g_still || ++g_beat % 5 == 0)) { sounds(true); keep_above(); }
	if (!now && g_still) {
		if (!ours(L"BabyBookWindow") && !ours(L"PlannerWindow")) sounds(g_game && IsIconic(g_game));
		if (g_game) InvalidateRect(g_game, NULL, FALSE);
	}
	g_still = now;
	if (g_open > 0) return;
	KillTimer(NULL, g_watch); g_watch = 0;
	UnhookWindowsHookEx(g_hook); g_hook = NULL;
}

static void hold(const wchar_t *file)
{
	g_window = NULL;
	InterlockedExchange(&g_open, 1);
	if (g_hook || !GetPrivateProfileIntW(L"memoryz", L"window_pause", 1, file)) return;
	g_watch = SetTimer(NULL, 0, 50, watch);
	if (!g_watch) return;
	g_hook = SetWindowsHookExW(WH_GETMESSAGE, messages, NULL, GetCurrentThreadId());
	if (!g_hook) { KillTimer(NULL, g_watch); g_watch = 0; return; }
	g_drawn = GetTickCount() | 1; g_beat = 0; g_still = true;
	sounds(true);
}

static void by(HWND window) { g_window = window; }

static void let_go() { InterlockedExchange(&g_open, 0); }

}
