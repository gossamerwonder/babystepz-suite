#include "photodlg.h"
#include <stdio.h>
#include <string.h>

static HHOOK g_hook = NULL;
static void (*g_log)(const char *fmt, ...) = NULL;

static HWND item(HWND dlg, int id, const char *cls)
{
	HWND h = GetDlgItem(dlg, id); char c[40];
	return h && GetClassNameA(h, c, sizeof(c)) > 0 && _stricmp(c, cls) == 0 ? h : NULL;
}
static RECT place(HWND dlg, HWND h) { RECT r; GetWindowRect(h, &r); MapWindowPoints(NULL, dlg, (POINT *)&r, 2); return r; }

int photodlg_arrange(HWND dlg)
{
	static const int LEFT[3] = { PHOTODLG_ANOTHER, PHOTODLG_OTHER, PHOTODLG_ALL }, RIGHT[3] = { PHOTODLG_SAVE, PHOTODLG_CANCEL, PHOTODLG_BOOK };
	HWND l[3], r[3], help, frame, after; RECT a, b, c; char cls[16]; int i, gap, w, x2;
	if (GetClassNameA(dlg, cls, sizeof(cls)) <= 0 || strcmp(cls, "#32770") != 0) return 0;
	for (i = 0; i < 3; i++) if (!(l[i] = item(dlg, LEFT[i], "Button")) || !(r[i] = item(dlg, RIGHT[i], "Button"))) return 0;
	if (!(help = item(dlg, PHOTODLG_HELP, "Button")) || !(frame = item(dlg, PHOTODLG_FRAME, "Button")) || !item(dlg, 1110, "Static") || !item(dlg, 1055, "Button") || !item(dlg, 1051, "Button")) return 0;
	a = place(dlg, l[0]); b = place(dlg, r[0]); c = place(dlg, r[2]);
	if (!(a.right <= b.left && b.right <= c.left)) return 0;
	gap = b.left - a.right; w = (c.right - a.left - gap) / 2; x2 = c.right - w;
	ShowWindow(help, SW_HIDE); EnableWindow(help, FALSE);
	ShowWindow(frame, SW_HIDE); EnableWindow(frame, FALSE);
	after = HWND_TOP;
	for (i = 0; i < 3; i++) {
		RECT row = place(dlg, l[i]); int h = row.bottom - row.top;
		SetWindowPos(l[i], after, row.left, row.top, w, h, SWP_NOACTIVATE);
		SetWindowPos(r[i], l[i], x2, row.top, w, h, SWP_NOACTIVATE);
		after = r[i];
	}
	return 1;
}

static LRESULT CALLBACK ret_hook(int code, WPARAM w, LPARAM l)
{
	const CWPRETSTRUCT *m = (const CWPRETSTRUCT *)l;
	if (code == HC_ACTION && m->message == WM_INITDIALOG) {
		__try {
			if (photodlg_arrange(m->hwnd) && g_log) g_log("photo dialog: two columns of buttons: Help and \"Put in new picture frame\" are hidden, \"Put in Babybook\" is in Help's place");
		} __except (EXCEPTION_EXECUTE_HANDLER) { if (g_log) g_log("photo dialog: exception 0x%08X while its buttons were arranged", GetExceptionCode()); }
	}
	return CallNextHookEx(g_hook, code, w, l);
}

bool photodlg_start(void (*log)(const char *fmt, ...), char *why, unsigned cap)
{
	if (cap) why[0] = 0;
	if (g_hook) return true;
	g_log = log;
	g_hook = SetWindowsHookExA(WH_CALLWNDPROCRET, ret_hook, NULL, GetCurrentThreadId());
	if (!g_hook && cap) { _snprintf(why, cap - 1, "SetWindowsHookEx (WH_CALLWNDPROCRET) failed (%lu)", GetLastError()); why[cap - 1] = 0; }
	return g_hook != NULL;
}
void photodlg_stop(void) { if (g_hook) UnhookWindowsHookEx(g_hook); g_hook = NULL; g_log = NULL; }
