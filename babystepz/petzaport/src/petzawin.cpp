#include "petzawin.h"
#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#include <initializer_list>
#include "petza_forms.h"
#pragma comment(lib, "shell32.lib")

static PzwEnv g_e;
static bool g_ready = false;
static HWND g_about = NULL;

bool petzawin_init(const PzwEnv &env)
{
	if (!env.inst || !env.owner || !env.get || !env.set || !env.log) return false;
	g_e = env; g_ready = true;
	pzf_log(env.log);
	return true;
}
int petzawin_box(HWND from, const wchar_t *text, const wchar_t *title, UINT flags) { return g_e.box ? g_e.box(from, text, title, flags) : MessageBoxW(from, text, title, flags); }

struct Field { int ctl; PzwSetting s; bool combo; const char *what; };
static const Field FIELDS[] = {
	{ PZSettings_chkBrainSliders,      PZS_SLIDERS_TOP, false, "Brainsliders always on top" },
	{ PZSettings_chkNameTags,          PZS_NAME_TAGS,   false, "Name tags" },
	{ PZSettings_chkHideNavigation,    PZS_HIDE_NAV,    false, "Hide Babyz navigation bar" },
	{ PZSettings_chkNoDiapers,         PZS_DIAPERS,     false, "Diapers can't be soiled" },
	{ PZSettings_chkStopWalking,       PZS_WALK,        false, "Stop Babyz walking" },
	{ PZSettings_chkTexturedIrises,    PZS_IRISES,      false, "Enable textured irises" },
	{ PZSettings_chkClosetSpeed,       PZS_CLOSET,      true,  "Closet speed" },
	{ PZSettings_cmbCameraFormat,      PZS_CAMERA,      true,  "Camera picture format" },
	{ PZSettings_chkUsePhotoNameFormat, PZS_PHOTO_NAMES, false, "New photo name format" },
	{ PZSettings_chkTransparentPhotos, PZS_TRANSPARENT, false, "Transparent photos" },
};
#define NFIELD ((int)(sizeof(FIELDS) / sizeof(FIELDS[0])))
static int g_was[NFIELD];

static int shown(PzfWin &w, const Field &f) { return f.combo ? pzf_picked(w, f.ctl) : pzf_checked(w, f.ctl) ? 1 : 0; }

static void settings_start(PzfWin &w)
{
	for (int k = 0; k < NFIELD; k++) {
		const Field &f = FIELDS[k]; int v = g_e.get(f.s);
		pzf_enable(w, f.ctl, v >= 0);
		if (f.combo) pzf_pick(w, f.ctl, v); else pzf_check(w, f.ctl, v > 0);
		g_was[k] = shown(w, f);
	}
	pzf_enable(w, PZSettings_Button3, g_e.resetMessages != NULL);
	pzf_enable(w, PZSettings_btnHelp, g_e.help != NULL);
}
static void settings_ok(PzfWin &w)
{
	char why[400], all[1800] = ""; wchar_t t[1900]; int bad = 0;
	for (int k = 0; k < NFIELD; k++) {
		int v = shown(w, FIELDS[k]); size_t n = strlen(all);
		if (v == g_was[k] || !IsWindowEnabled(w.ctl[FIELDS[k].ctl])) continue;
		why[0] = 0;
		if (g_e.set(FIELDS[k].s, v, why, sizeof(why))) { g_e.log("petza port: PetzA Settings: %s: %d (it was %d)", FIELDS[k].what, v, g_was[k]); continue; }
		bad++;
		g_e.log("petza port: PetzA Settings: %s: REFUSED: %s", FIELDS[k].what, why);
		_snprintf(all + n, sizeof(all) - n - 1, "%s%s: %s", n ? "\n" : "", FIELDS[k].what, why); all[sizeof(all) - 1] = 0;
	}
	if (!bad) return;
	_snwprintf(t, 1899, L"This could not be changed:\n\n%S", all); t[1899] = 0;
	petzawin_box(w.dlg, t, PZW_MENU, MB_OK | MB_ICONEXCLAMATION);
}
static void settings_press(PzfWin &w, int i)
{
	if (i == PZSettings_btnOk) settings_ok(w);
	else if (i == PZSettings_btnHelp) g_e.help(w.dlg, PZHELP_SETTINGS);
	else if (i == PZSettings_Button3) {
		char why[400] = ""; wchar_t t[500];
		if (petzawin_box(w.dlg, PZW_RESET_ASK, L"Confirm", MB_YESNOCANCEL | MB_ICONQUESTION) != IDYES) return;
		if (g_e.resetMessages(why, sizeof(why))) { g_e.log("petza port: PetzA's hidden messages are reset"); petzawin_box(w.dlg, PZW_RESET_DONE, PZW_MENU, MB_OK); return; }
		_snwprintf(t, 499, L"The messages could not be reset: %S", why); t[499] = 0;
		petzawin_box(w.dlg, t, PZW_MENU, MB_OK | MB_ICONEXCLAMATION);
	}
}
void petzawin_settings(void)
{
	static const PzfHooks H = { settings_start, settings_press, NULL, NULL };
	if (g_ready) pzf_modal(g_e.inst, PZFORM_Settings, H, g_e.owner(), NULL);
}

static void speed_start(PzfWin &w)
{
	wchar_t t[400]; int v = g_e.get(PZS_SPEED);
	_snwprintf(t, 399, PZW_SPEED_HELP, PZW_SPEED_DEFAULT); t[399] = 0;
	pzf_set_text(w, PZSpeed_lbl1, t);
	_snwprintf(t, 399, L"%d", v >= 0 ? v : PZW_SPEED_DEFAULT); pzf_set_text(w, PZSpeed_spnSpeed, t);
	for (int i : { PZSpeed_spnSpeed, PZSpeed_Button3, PZSpeed_btnApply, PZSpeed_btnOk }) pzf_enable(w, i, v >= 0);
}
static bool speed_apply(PzfWin &w)
{
	char why[400] = ""; wchar_t t[500]; int v;
	if (!pzf_number(w, PZSpeed_spnSpeed, &v)) v = PZW_SPEED_DEFAULT;
	if (g_e.set(PZS_SPEED, v, why, sizeof(why))) return true;
	_snwprintf(t, 499, L"The game's speed could not be changed: %S", why); t[499] = 0;
	petzawin_box(w.dlg, t, PZW_MENU, MB_OK | MB_ICONEXCLAMATION);
	return false;
}
static void speed_press(PzfWin &w, int i)
{
	wchar_t t[16];
	if (i == PZSpeed_btnCancel) pzf_close(w, IDCANCEL);
	else if (i == PZSpeed_btnApply) speed_apply(w);
	else if (i == PZSpeed_btnOk || i == PZSpeed_Button3) {
		if (i == PZSpeed_Button3) { _snwprintf(t, 16, L"%d", PZW_SPEED_DEFAULT); pzf_set_text(w, PZSpeed_spnSpeed, t); }
		speed_apply(w); pzf_close(w, IDOK);
	}
}
void petzawin_speed(void)
{
	static const PzfHooks H = { speed_start, speed_press, NULL, NULL };
	if (g_ready) pzf_modal(g_e.inst, PZFORM_Speed, H, g_e.owner(), NULL);
}

static void about_start(PzfWin &w)
{
	SetWindowTextW(w.dlg, PZW_MENU_ABOUT);
	pzf_set_text(w, PZAbout_Label1, L"BABYZ-" PZW_MENU L" (V" PZW_VERSION PZW_ABOUT_BY);
}
static void about_press(PzfWin &w, int i)
{
	const wchar_t *to = i == PZAbout_Label4 ? PZW_MAIL : i == PZAbout_Label6 ? PZW_WEB : NULL;
	if (i == PZAbout_Button1) { pzf_close(w, IDOK); return; }
	if (!to) return;
	if (g_e.openLink) g_e.openLink(w.dlg, to); else ShellExecuteW(w.dlg, L"open", to, NULL, NULL, SW_SHOWNORMAL);
}
static void about_gone(PzfWin &) { g_about = NULL; }
void petzawin_about(void)
{
	static const PzfHooks H = { about_start, about_press, NULL, about_gone };
	if (!g_ready) return;
	if (g_about && IsWindow(g_about)) { ShowWindow(g_about, SW_SHOWNORMAL); SetForegroundWindow(g_about); return; }
	g_about = pzf_open(g_e.inst, PZFORM_About, H, g_e.owner(), NULL);
}

void petzawin_stop(void) { if (g_about && IsWindow(g_about)) DestroyWindow(g_about); g_about = NULL; g_ready = false; }
