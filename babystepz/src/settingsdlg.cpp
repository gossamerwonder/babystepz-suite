#include "settingsdlg.h"
#include "settingsdlg_ids.h"
#include "settingscore.h"
#include "gameopts.h"
#include "gameopts_pins.h"
#include "foreignset.h"
#include "foreignset_pins.h"
#include "brightzset.h"
#include "seasons.h"
#include "barpacks.h"
#include <commctrl.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <string>
#include <vector>
#include <map>

struct Dlg {
	SettingsDlgOpts o;
	std::string     path;
	bool            modal;
	HWND            h, tabs, page[BSSET_PAGE_COUNT], held[BSSET_PAGE_COUNT];
	ScIni           ini;
	bool            haveIni, loading, dirty;
	bool            creating;
	std::string     masterNote, emotionsNote;
	bool            haveGo;  GoState go;  int chestPick;
	SkinState       skin;    int skinPick;
	std::string     skinShown = "\x01";
	bool            skinBroken = false, skinNoneSaid = false;
	std::vector<std::string> bars;  std::string bar;  int barPick = 0;
	std::string     barShown = "\x01";
	int             wallN = 0, wallCur = -1, wallPick = -1;
	unsigned        tint[2] = { 0, 0 };
	int             wallShown = -2;
	bool            havePz, pzPort;  PzState pz;
	std::vector<BzSetting> bz;
	int             bzIris = -1;
	std::vector<Season> seasons;  std::string season;
	bool            half;
	std::vector<ScValue> kept;
	std::map<int, std::string> notes;
};
static Dlg *g_dlg = NULL;

static void lg(Dlg *d, const char *f, ...)
{
	char b[1200]; va_list ap; int n;
	if (!d->o.log) return;
	va_start(ap, f); n = _vsnprintf(b, sizeof(b) - 1, f, ap); va_end(ap);
	if (n < 0) n = (int)sizeof(b) - 1;
	b[n] = 0;
	d->o.log("%s", b);
}

static std::string fmt(const char *f, ...)
{
	char b[1600]; va_list ap; int n;
	va_start(ap, f); n = _vsnprintf(b, sizeof(b) - 1, f, ap); va_end(ap);
	if (n < 0) n = (int)sizeof(b) - 1;
	b[n] = 0;
	return std::string(b);
}

static int box(Dlg *d, const std::string &text, UINT flags)
{
	if (d->o.box) return d->o.box(d->h, text.c_str(), flags);
	return MessageBoxA(d->h, text.c_str(), BSSET_TITLE, flags);
}

static HWND item(Dlg *d, int id)
{
	HWND w = GetDlgItem(d->h, id);
	for (int i = 0; !w && i < BSSET_PAGE_COUNT; i++) if (d->page[i]) w = GetDlgItem(d->page[i], id);
	return w;
}

static std::string text_of(HWND w)
{
	char b[2048]; int n;
	if (!w) return "";
	n = GetWindowTextA(w, b, sizeof(b));
	return std::string(b, n > 0 ? (size_t)n : 0);
}

static void set_text(HWND w, const std::string &t) { if (w && text_of(w) != t) SetWindowTextA(w, t.c_str()); }
static void set_text(Dlg *d, int id, const std::string &t) { set_text(item(d, id), t); }

static int ctl_for(int i) { return BSSET_SET_ID0 + i; }

static bool is_slider(HWND w) { char b[32] = ""; return w && GetClassNameA(w, b, sizeof(b)) && _stricmp(b, TRACKBAR_CLASSA) == 0; }

static void set_values(Dlg *d, const std::vector<ScValue> &v);
static void changed(Dlg *d);
static void show_seasons(Dlg *d);

static void set_values(Dlg *d, const std::vector<ScValue> &v)
{
	d->loading = true; d->kept = v;
	for (int i = 0; i < SC_COUNT; i++) {
		HWND w = item(d, ctl_for(i));
		if (!w) continue;
		if (SC_SETTINGS[i].kind == SC_BOOL) SendMessageA(w, BM_SETCHECK, v[(size_t)i].a ? BST_CHECKED : BST_UNCHECKED, 0);
		else if (is_slider(w)) SendMessageA(w, TBM_SETPOS, TRUE, (LPARAM)v[(size_t)i].a);
		else if (SC_SETTINGS[i].kind == SC_PCT || SC_SETTINGS[i].kind == SC_INT) set_text(w, fmt("%lld", v[(size_t)i].a));
		else if (SC_SETTINGS[i].kind == SC_TIME) set_text(w, sc_format_time(v[(size_t)i].a, d->half));
		else if (SC_SETTINGS[i].kind == SC_NAME) d->season = v[(size_t)i].s;
		else { set_text(w, fmt("%lld", v[(size_t)i].a)); set_text(d, IDC_CLAMP_HIGH, fmt("%lld", v[(size_t)i].b)); }
	}
	d->loading = false;
	changed(d);
}

static bool collect(Dlg *d, std::vector<ScValue> *v, std::string *bad)
{
	v->assign((size_t)SC_COUNT, sc_v(0));
	for (int i = 0; i < SC_COUNT; i++) {
		HWND w = item(d, ctl_for(i)); long long a = 0, b = 0;
		if (!w) { (*v)[(size_t)i] = d->kept.size() == (size_t)SC_COUNT ? d->kept[(size_t)i] : SC_SETTINGS[i].def; continue; }
		if (SC_SETTINGS[i].kind == SC_BOOL) { (*v)[(size_t)i] = sc_v(SendMessageA(w, BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0); continue; }
		if (SC_SETTINGS[i].kind == SC_NAME) { (*v)[(size_t)i] = sc_s(d->season); continue; }
		if (is_slider(w)) { (*v)[(size_t)i] = sc_v(SendMessageA(w, TBM_GETPOS, 0, 0)); continue; }
		if (SC_SETTINGS[i].kind == SC_TIME) {
			if (!sc_parse_time(text_of(w), d->half, &a)) {
				if (!IsWindowEnabled(w)) a = d->ini.effective()[(size_t)i].a;
				else {
					if (bad) *bad = fmt("\"%s starts at\" needs a time%s, such as %s", strcmp(SC_SETTINGS[i].key, "day_start") == 0 ? "Day" : "Night",
					                    d->half ? " with AM or PM" : "", sc_format_time(SC_SETTINGS[i].def.a, d->half).c_str());
					return false;
				}
			}
			(*v)[(size_t)i] = sc_v(a);
			continue;
		}
		if (!sc_parse_box(text_of(w).c_str(), &a) || (SC_SETTINGS[i].kind == SC_CLAMP && !sc_parse_box(text_of(item(d, IDC_CLAMP_HIGH)).c_str(), &b))) {
			if (bad) *bad = std::string(SC_SETTINGS[i].key) + " needs a whole number";
			return false;
		}
		(*v)[(size_t)i] = sc_v(a, b);
	}
	return true;
}

static int idx(const char *key) { return sc_index(key); }

static std::string status(Dlg *d) { return text_of(item(d, IDC_STATUS)); }
static void set_status(Dlg *d, const std::string &s) { set_text(d, IDC_STATUS, s); }

static const int GO_IDS[BSSET_GO_BOXES] = { IDC_GO_BOX0, IDC_GO_BOX1, IDC_GO_BOX2, IDC_GO_BOX3, IDC_GO_BOX4 };
static const int PZ_IDS[PZ_BOXES] = { IDC_PZ_BOX0, IDC_PZ_BOX1, IDC_PZ_BOX2, IDC_PZ_BOX3, IDC_PZ_BOX4, IDC_PZ_BOX5, IDC_PZ_BOX6, IDC_PZ_BOX7 };
static const int PZ_RADIO[PZ_COMBOS][3] = { { IDC_PZ_CAM0, IDC_PZ_CAM1, IDC_PZ_CAM2 }, { IDC_PZ_CLOSET0, IDC_PZ_CLOSET1, IDC_PZ_CLOSET2 } };
static const int NOTE_IDS[] = { IDC_GO_OFF_NOTE, IDC_CHEST_OFF_NOTE, IDC_SKIN_OFF_NOTE, IDC_SKIN_NOTE, IDC_SKIN_PV_NOTE, IDC_BAR_PV_NOTE, IDC_WALL_NOTE, IDC_PZ_OFF_NOTE, IDC_BZ_OFF_NOTE, IDC_ST_TINT_NOTE };

static bool checked(Dlg *d, int id) { return SendMessageA(item(d, id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void set_check(Dlg *d, int id, bool on) { SendMessageA(item(d, id), BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
static void enable(Dlg *d, int id, bool on) { EnableWindow(item(d, id), on ? TRUE : FALSE); }
static void show_note(Dlg *d, int id, bool on) { set_text(d, id, on ? d->notes[id] : std::string()); }

static int radio(Dlg *d, const int *ids, int n)
{
	for (int i = 0; i < n; i++) if (checked(d, ids[i])) return i;
	return -1;
}

static bool read_pz(Dlg *d, std::string &log)
{
	d->pzPort = d->o.petza && d->o.petza->read(d->pz, log);
	return (d->pzPort || pz_read(d->o.owner, d->pz, log)) && d->pz.settings;
}

static void read_bz(Dlg *d)
{
	std::string log, why;
	d->bz.clear();
	if (d->o.brightz && !bz_read(*d->o.brightz, d->bz, log, why)) lg(d, "settings dialog: no Brightz tab: %s", why.c_str());
	if (!log.empty()) lg(d, "settings dialog: %s", log.c_str());
	if (d->bz.size() > BSSET_BZ_SLOTS) {
		lg(d, "settings dialog: Brightz has %d settings, the tab shows the first %d", (int)d->bz.size(), BSSET_BZ_SLOTS);
		d->bz.resize(BSSET_BZ_SLOTS);
	}
	d->bzIris = bz_find(d->bz, BZS_TEXTURED_IRISES);
}

static bool iris_is_brightz(Dlg *d) { return d->havePz && !d->pz.box[PZ_IRISES].found && d->bzIris >= 0; }

static const struct { const char *hue, *pct; int text, patch; } TINTS[2] = {
	{ "night_in_hue",  "night_in_pct",  IDC_ST_IN_PCT,  IDC_ST_IN_COLOR },
	{ "night_out_hue", "night_out_pct", IDC_ST_OUT_PCT, IDC_ST_OUT_COLOR },
};
static void set_picture(Dlg *d, int picId, HBITMAP b);
static SIZE picture_size(Dlg *d, int picId);
static void show_tint(Dlg *d, int which, unsigned color, int pct)
{
	int c[3]; for (int k = 0; k < 3; k++) c[k] = 255 + ((int)(color >> (16 - 8 * k) & 0xFF) - 255) * pct / 100;
	const unsigned now = 0xFF000000u | (unsigned)(c[0] << 16 | c[1] << 8 | c[2]);
	if (d->tint[which] == now) return;
	BITMAPINFO bi; memset(&bi, 0, sizeof(bi)); unsigned *bits = NULL; const SIZE s = picture_size(d, TINTS[which].patch);
	if (s.cx <= 0 || s.cy <= 0) return;
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = s.cx; bi.bmiHeader.biHeight = -s.cy; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
	HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
	if (!b) return;
	for (int i = 0; i < s.cx * s.cy; i++) bits[i] = now;
	set_picture(d, TINTS[which].patch, b); d->tint[which] = now;
}

static void show_seasons(Dlg *d)
{
	const bool off = checked(d, ctl_for(idx("no_seasons"))), still = checked(d, ctl_for(idx("no_day_night")));
	const bool tint = d->o.night;
	SYSTEMTIME t; std::string today, note, now; long long day = 0, night = 0;
	if (d->o.now) t = *d->o.now; else GetLocalTime(&t);
	const int cal = seasons_by_date(d->seasons, t.wMonth, t.wDay), pick = d->season.empty() ? -1 : seasons_find(d->seasons, d->season), on = pick >= 0 ? pick : cal;
	today = cal >= 0 ? "Today that is " + d->seasons[(size_t)cal].name + " (" + seasons_dates(d->seasons[(size_t)cal]) + ")." : std::string("No season covers today.");
	if (off) note = "Seasons are off, so this has no effect.";
	else if (pick >= 0) note = d->seasons[(size_t)pick].name + " stays on until you choose another one here, whatever the date.";
	else if (!d->season.empty()) note = "\"" + d->season + "\" is not one of your seasons any more, so the calendar decides. " + today;
	else if (d->seasons.empty()) note = "The Planner has no seasons yet. Make them there, on its Plans page.";
	else note = "The calendar decides. " + today;
	now = off || on < 0 ? std::string("no season") : d->seasons[(size_t)on].name;
	if (still) now += ", and always day.";
	else if (!sc_parse_time(text_of(item(d, ctl_for(idx("day_start")))), d->half, &day) || !sc_parse_time(text_of(item(d, ctl_for(idx("night_start")))), d->half, &night))
		now += ", and one of the two times is not a time yet.";
	else now += seasons_is_day(t.wHour * 60 + t.wMinute, (int)day, (int)night) ? ", day." : ", night.";
	set_text(d, ctl_for(idx("season")), d->season.empty() ? std::string("By the calendar") : d->season);
	set_text(d, IDC_ST_SEASON, note);
	set_text(d, IDC_ST_NOW, "With these settings it is now: " + now);
	enable(d, IDC_SEASON_PREV, !off && !d->seasons.empty()); enable(d, IDC_SEASON_NEXT, !off && !d->seasons.empty());
	enable(d, ctl_for(idx("day_start")), !still); enable(d, ctl_for(idx("night_start")), !still); enable(d, ctl_for(idx("night_scene_only")), !still && tint);
	for (int i = 0; i < 2; i++) {
		const HWND hue = item(d, ctl_for(idx(TINTS[i].hue))), pct = item(d, ctl_for(idx(TINTS[i].pct)));
		const int p = (int)SendMessageA(pct, TBM_GETPOS, 0, 0);
		EnableWindow(hue, !still && tint); EnableWindow(pct, !still && tint);
		set_text(d, TINTS[i].text, p ? fmt("%d%%", p) : std::string("0% (no tint)"));
		show_tint(d, i, sc_night_color(SendMessageA(hue, TBM_GETPOS, 0, 0)), p);
	}
}

static void read_bars(Dlg *d)
{
	d->bars.clear(); d->bar.clear(); d->barPick = -1; d->barShown = "\x01";
	if (!d->o.gameDir || !d->o.barBuiltin) return;
	d->bars = barpack_list(d->o.gameDir); d->bars.insert(d->bars.begin(), { "", BARPACK_OWN });
	d->bar = barpack_named(d->o.gameDir, BARPACK_FILE, NULL);
	for (size_t i = 0; i < d->bars.size(); i++) if (_stricmp(d->bars[i].c_str(), d->bar.c_str()) == 0) d->barPick = (int)i;
}

static void read_others(Dlg *d)
{
	char why[300] = "";
	d->haveGo = d->o.game && go_read(*d->o.game, d->go, why, sizeof(why));
	if (d->o.game && !d->haveGo) lg(d, "settings dialog: the game's General Options could not be read: %s", why);
	d->chestPick = d->haveGo ? d->go.pick : -1;
	d->skin = d->o.gameDir ? skin_read(d->o.gameDir) : SkinState();
	d->skinPick = -1;
	for (size_t i = 0; i < d->skin.skins.size(); i++) if (_stricmp(d->skin.skins[i].c_str(), d->skin.current.c_str()) == 0) d->skinPick = (int)i;
	read_bars(d);
	d->wallN = d->o.wall ? d->o.wall->scan() : 0;
	if (d->wallN < 0) d->wallN = 0;
	if (d->o.wall && d->wallN == 0) lg(d, "settings dialog: no playpen wallpaper list (Babystepz's wallpaper part refused it, or there was no memory)");
	d->wallCur = d->wallN > 0 ? d->o.wall->current() : -1;
	if (d->wallN > 0 && (d->wallCur < 0 || d->wallCur >= d->wallN)) d->wallCur = 0;
	d->wallPick = d->wallCur;
	d->wallShown = -2;
	d->havePz = d->pzPort = false;
	d->pz = PzState();
	if (d->o.foreign && d->o.owner) {
		std::string log;
		d->havePz = read_pz(d, log);
		if (!log.empty()) lg(d, "settings dialog: %s", log.c_str());
		if (!d->pz.why.empty()) lg(d, "settings dialog: PetzA: %s", d->pz.why.c_str());
	}
	read_bz(d);
	{ std::string log; seasons_read(d->o.gameDir, &d->seasons, &log); if (!log.empty()) lg(d, "settings dialog: %s", log.c_str()); }
}

static void place_picture(Dlg *d, int frameId, int picId)
{
	HWND fr = item(d, frameId), pic = item(d, picId);
	if (!fr || !pic) return;
	RECT r; GetWindowRect(fr, &r); MapWindowPoints(NULL, GetParent(pic), (POINT *)&r, 2);
	InflateRect(&r, -GO_PREVIEW_INSET, -GO_PREVIEW_INSET);
	SetWindowPos(pic, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void set_picture(Dlg *d, int picId, HBITMAP b)
{
	HWND pic = item(d, picId);
	if (!pic) { if (b) DeleteObject(b); return; }
	HBITMAP old = (HBITMAP)SendMessageA(pic, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)b);
	if (old && old != b) DeleteObject(old);
}

static SIZE picture_size(Dlg *d, int picId)
{
	RECT cr = {0, 0, 0, 0}; HWND pic = item(d, picId);
	if (pic) GetClientRect(pic, &cr);
	SIZE s = {cr.right, cr.bottom};
	return s;
}

static void set_chest_picture(Dlg *d, const std::string &name)
{
	SIZE s = picture_size(d, IDC_CHEST_PICTURE);
	HBITMAP b = NULL; char why[400] = "";
	if (!go_chest_picture(d->o.gameDir, name, s.cx, s.cy, &b, why, sizeof(why)) && !name.empty())
		lg(d, "settings dialog: the toy chest preview of %s: %s", name.c_str(), why);
	set_picture(d, IDC_CHEST_PICTURE, b);
}

static int skin_preview_call(int (__cdecl *fn)(const char *, int, int, unsigned *, int), const char *skin, int w, int h, unsigned *px, DWORD *code)
{
	__try { return fn(skin, w, h, px, w * 4); }
	__except (EXCEPTION_EXECUTE_HANDLER) { *code = GetExceptionCode(); return -1; }
}

static void set_skin_picture(Dlg *d, const std::string &name)
{
	if (name == d->skinShown) return;
	d->skinShown = name;
	SIZE s = picture_size(d, IDC_SKIN_PICTURE);
	if (s.cx <= 0 || s.cy <= 0) return;
	BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = s.cx; bi.bmiHeader.biHeight = -s.cy;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24; bi.bmiHeader.biCompression = BI_RGB;
	BYTE *bits = NULL;
	HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
	if (!b) { lg(d, "settings dialog: no bitmap for the skin preview (%ldx%ld)", s.cx, s.cy); return; }
	const int stride = (int)((s.cx * 3 + 3) & ~3);
	memset(bits, 0xFF, (size_t)stride * s.cy);
	bool drawn = false;
	if (!name.empty() && d->o.skinPreview && !d->skinBroken) {
		std::vector<unsigned> px((size_t)s.cx * s.cy, 0);
		DWORD code = 0;
		int r = skin_preview_call(d->o.skinPreview, name.c_str(), s.cx, s.cy, px.data(), &code);
		if (r == 1) {
			for (int y = 0; y < s.cy; y++) for (int x = 0; x < s.cx; x++) {
				unsigned c = px[(size_t)y * s.cx + x]; BYTE *q = bits + (size_t)y * stride + x * 3;
				q[0] = (BYTE)c; q[1] = (BYTE)(c >> 8); q[2] = (BYTE)(c >> 16);
			}
			drawn = true;
		} else if (r < 0) { d->skinBroken = true; lg(d, "settings dialog: Skinz's preview faulted (exception 0x%08lX) on %s; no more previews this time", code, name.c_str()); }
		else lg(d, "settings dialog: Skinz drew no preview of %s (Skinz_PreviewSkin said no; Skinz's log may say why)", name.c_str());
	} else if (!name.empty() && !d->o.skinPreview && !d->skinNoneSaid) {
		d->skinNoneSaid = true;
		lg(d, "settings dialog: no skin preview: this Skinz has no Skinz_PreviewSkin (or settings_skin_preview=0)");
	}
	set_picture(d, IDC_SKIN_PICTURE, b);
	show_note(d, IDC_SKIN_PV_NOTE, !name.empty() && !drawn);
}

static void set_wall_picture(Dlg *d)
{
	const int i = d->wallN > 0 ? d->wallPick : -1;
	if (i == d->wallShown) return;
	d->wallShown = i;
	SIZE s = picture_size(d, IDC_WALL_PICTURE);
	if (s.cx <= 0 || s.cy <= 0) return;
	BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = s.cx; bi.bmiHeader.biHeight = -s.cy;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24; bi.bmiHeader.biCompression = BI_RGB;
	BYTE *bits = NULL;
	HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
	if (!b) { lg(d, "settings dialog: no bitmap for the wallpaper preview (%ldx%ld)", s.cx, s.cy); return; }
	memset(bits, 0xFF, (size_t)((s.cx * 3 + 3) & ~3) * s.cy);
	HBITMAP src = i >= 0 ? d->o.wall->bitmap(i) : NULL;
	BITMAP bm; memset(&bm, 0, sizeof(bm));
	if (i >= 0 && !src) lg(d, "settings dialog: the wallpaper preview of entry %d: its picture could not be loaded", i + 1);
	if (src && GetObjectA(src, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight != 0) {
		HDC dd = CreateCompatibleDC(NULL), sd = CreateCompatibleDC(NULL);
		HGDIOBJ od = SelectObject(dd, b), os = SelectObject(sd, src);
		const int w = bm.bmWidth, h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
		for (int y = 0; y < s.cy; y += h)
			for (int x = 0; x < s.cx; x += w)
				BitBlt(dd, x, y, s.cx - x < w ? s.cx - x : w, s.cy - y < h ? s.cy - y : h, sd, 0, 0, SRCCOPY);
		GdiFlush();
		SelectObject(sd, os); SelectObject(dd, od); DeleteDC(sd); DeleteDC(dd);
	}
	if (src) DeleteObject(src);
	set_picture(d, IDC_WALL_PICTURE, b);
}

static bool set_bar_picture(Dlg *d, const std::string &name)
{
	const SIZE s = picture_size(d, IDC_BAR_PICTURE); BarLayout l; BarImage im; BarState st[BAR_BUTTONS]; std::string from, log, bad, why;
	BITMAPINFO bi; void *bits = NULL; HBITMAP b;
	bool have = false;
	if (s.cx <= 0 || s.cy <= 0) return true;
	if (d->o.barBuiltin) {
		have = !name.empty() && barpack_load(d->o.gameDir, name, d->o.barBuiltin, &l, &from, NULL, &log, &bad);
		if (!bad.empty()) lg(d, "settings dialog: the baby bar %s cannot be used: %s", from.c_str(), bad.c_str());
		if (!log.empty()) lg(d, "settings dialog: the baby bar %s:\n%s", from.c_str(), log.c_str());
		log.clear();
		if (!have && !(have = barpack_own(d->o.barBuiltin, &l, &log, &why))) lg(d, "settings dialog: no preview of the baby bar: %s", why.c_str());
	}
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = s.cx; bi.bmiHeader.biHeight = -s.cy;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
	b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (!b) { lg(d, "settings dialog: no bitmap for the baby bar's preview (%ldx%ld)", s.cx, s.cy); return bad.empty(); }
	for (LONG i = 0; i < s.cx * s.cy; i++) ((DWORD *)bits)[i] = 0xFFFFFF;
	if (have) {
		for (int i = 0; i < BAR_BUTTONS; i++) { st[i].base = i == BAR_MIC ? BARBASE_ON : BARBASE_NORMAL; st[i].press = BARPRESS_NONE; }
		bar_compose(l, st, &im); im = bar_fit(im, s.cx, s.cy);
		const int x0 = (s.cx - im.w) / 2, y0 = (s.cy - im.h) / 2;
		for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
			const DWORD p = im.at(x, y), w = 255 - (p >> 24); DWORD q = 0;
			for (int c = 0; c < 24; c += 8) { const DWORD v = (p >> c & 255) + w; q |= (v > 255 ? 255 : v) << c; }
			((DWORD *)bits)[(y0 + y) * s.cx + x0 + x] = q;
		}
	}
	set_picture(d, IDC_BAR_PICTURE, b);
	return bad.empty();
}

static void drop_pictures(Dlg *d)
{
	set_picture(d, IDC_BAR_PICTURE, NULL);
	set_picture(d, IDC_CHEST_PICTURE, NULL);
	set_picture(d, IDC_SKIN_PICTURE, NULL);
	set_picture(d, IDC_WALL_PICTURE, NULL);
	for (int i = 0; i < 2; i++) { set_picture(d, TINTS[i].patch, NULL); d->tint[i] = 0; }
}

static void show_chest(Dlg *d)
{
	const std::vector<std::string> &c = d->go.chests;
	bool ok = d->haveGo && d->go.full && !c.empty();
	std::string shown;
	if (!d->haveGo) { set_text(d, IDC_CHEST_NAME, ""); set_text(d, IDC_CHEST_COUNT, ""); }
	else if (d->chestPick >= 0 && d->chestPick < (int)c.size()) {
		shown = c[(size_t)d->chestPick];
		set_text(d, IDC_CHEST_NAME, go_chest_label(shown));
		set_text(d, IDC_CHEST_COUNT, fmt("%d of %d", d->chestPick + 1, (int)c.size()));
	} else {
		shown = d->go.inUseName;
		set_text(d, IDC_CHEST_NAME, go_chest_label(shown));
		set_text(d, IDC_CHEST_COUNT, fmt("not in the list of %d", (int)c.size()));
	}
	set_chest_picture(d, shown);
	enable(d, IDC_CHEST_PREV, ok); enable(d, IDC_CHEST_NEXT, ok);
	show_note(d, IDC_CHEST_OFF_NOTE, !d->haveGo);
}

static void show_wall(Dlg *d)
{
	const bool ok = d->wallN > 0;
	if (!ok) { set_text(d, IDC_WALL_NAME, ""); set_text(d, IDC_WALL_COUNT, ""); }
	else {
		char b[300] = ""; d->o.wall->label(d->wallPick, b, sizeof(b));
		set_text(d, IDC_WALL_NAME, b);
		set_text(d, IDC_WALL_COUNT, fmt("%d of %d", d->wallPick + 1, d->wallN));
	}
	set_wall_picture(d);
	enable(d, IDC_WALL_PREV, ok); enable(d, IDC_WALL_NEXT, ok);
	show_note(d, IDC_WALL_NOTE, !ok);
}

static void show_bar(Dlg *d)
{
	const bool ok = !d->bars.empty(); const int n = (int)d->bars.size();
	const std::string is = d->barPick >= 0 ? d->bars[(size_t)d->barPick] : d->bar;
	const std::string whose = is == BARPACK_OWN ? "" : !is.empty() ? is : d->skinPick >= 0 ? d->skin.skins[(size_t)d->skinPick] : ok ? barpack_named(d->o.gameDir, "skin.txt", NULL) : "";
	set_text(d, IDC_BAR_NAME, !ok ? "" : is.empty() ? "Same as the skin" : is == BARPACK_OWN ? "Comes with Babystepz" : is);
	set_text(d, IDC_BAR_COUNT, !ok ? std::string() : d->barPick >= 0 ? fmt("%d of %d", d->barPick + 1, n) : fmt("not in the list of %d", n));
	enable(d, IDC_BAR_PREV, ok); enable(d, IDC_BAR_NEXT, ok);
	if (whose == d->barShown) return;
	d->barShown = whose;
	show_note(d, IDC_BAR_PV_NOTE, !set_bar_picture(d, whose));
}

static void show_skin(Dlg *d)
{
	bool ok = d->skin.present && !d->skin.skins.empty();
	std::string shown = !d->skin.present ? std::string() : d->skinPick >= 0 ? d->skin.skins[(size_t)d->skinPick] : d->skin.current;
	set_text(d, IDC_SKIN_NAME, shown);
	enable(d, IDC_SKIN_PREV, ok); enable(d, IDC_SKIN_NEXT, ok);
	show_note(d, IDC_SKIN_OFF_NOTE, !ok); show_note(d, IDC_SKIN_NOTE, ok);
	set_skin_picture(d, shown);
	show_bar(d);
}

static std::string plain_caption(const std::string &s) { std::string t; for (char c : s) { if (c == '&') t += c; t += c; } return t; }

static void show_brightz(Dlg *d)
{
	HWND page = d->page[BSSET_PAGE_BRIGHTZ]; RECT pr, first, gap = {0, 0, 0, 5}; int y;
	GetClientRect(page, &pr); MapDialogRect(page, &gap);
	GetWindowRect(item(d, IDC_BZ_BOX0), &first); MapWindowPoints(NULL, page, (POINT *)&first, 2);
	y = first.top;
	for (int i = 0; i < BSSET_BZ_SLOTS; i++) {
		HWND box = item(d, IDC_BZ_BOX0 + i), help = item(d, IDC_BZ_HELP0 + i); bool used = i < (int)d->bz.size();
		RECT b, h, need; HDC dc; HGDIOBJ old;
		if (used) {
			GetWindowRect(box, &b); MapWindowPoints(NULL, page, (POINT *)&b, 2);
			GetWindowRect(help, &h); MapWindowPoints(NULL, page, (POINT *)&h, 2);
			SetRect(&need, 0, 0, h.right - h.left, 0);
			dc = GetDC(help); old = SelectObject(dc, (HFONT)SendMessageA(help, WM_GETFONT, 0, 0));
			DrawTextA(dc, d->bz[(size_t)i].help.c_str(), -1, &need, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
			SelectObject(dc, old); ReleaseDC(help, dc);
			if (y + (b.bottom - b.top) + need.bottom > pr.bottom) {
				lg(d, "settings dialog: no room on the Brightz tab for \"%s\"", d->bz[(size_t)i].label.c_str());
				y = pr.bottom; used = false;
			} else {
				SetWindowPos(box, NULL, b.left, y, b.right - b.left, b.bottom - b.top, SWP_NOZORDER | SWP_NOACTIVATE); y += b.bottom - b.top;
				SetWindowPos(help, NULL, h.left, y, h.right - h.left, need.bottom, SWP_NOZORDER | SWP_NOACTIVATE); y += need.bottom + gap.bottom;
			}
		}
		set_text(box, used ? plain_caption(d->bz[(size_t)i].label) : std::string()); set_text(help, used ? d->bz[(size_t)i].help : std::string());
		set_check(d, IDC_BZ_BOX0 + i, i < (int)d->bz.size() && d->bz[(size_t)i].on);
		EnableWindow(box, used && d->bz[(size_t)i].enabled);
		ShowWindow(box, used ? SW_SHOWNA : SW_HIDE); ShowWindow(help, used ? SW_SHOWNA : SW_HIDE);
	}
	show_note(d, IDC_BZ_OFF_NOTE, d->bz.empty());
}

static void show_others(Dlg *d)
{
	for (int i = 0; i < BSSET_GO_BOXES; i++) { set_check(d, GO_IDS[i], d->haveGo && d->go.box[i]); enable(d, GO_IDS[i], d->haveGo); }
	enable(d, IDC_GO_RESET, d->haveGo);
	enable(d, IDC_PLANNER, d->o.planner != NULL);
	show_note(d, IDC_GO_OFF_NOTE, !d->haveGo);
	show_note(d, IDC_ST_TINT_NOTE, !d->o.night);
	if (!d->o.splats) set_text(d, ctl_for(idx("food_splats")), "Food splats (only with Brightz)");
	show_chest(d);
	show_wall(d);
	show_skin(d);
	for (int i = 0; i < PZ_BOXES; i++) {
		PzBox b = d->pz.box[i];
		if (i == PZ_IRISES && iris_is_brightz(d)) { const BzSetting &s = d->bz[(size_t)d->bzIris]; b.found = true; b.on = s.on; b.enabled = s.enabled; }
		set_check(d, PZ_IDS[i], d->havePz && b.found && b.on);
		enable(d, PZ_IDS[i], d->havePz && b.found && b.enabled);
	}
	for (int k = 0; k < PZ_COMBOS; k++) {
		const PzCombo &c = d->pz.combo[k];
		for (int i = 0; i < 3; i++) {
			set_check(d, PZ_RADIO[k][i], d->havePz && c.found && c.sel == i);
			enable(d, PZ_RADIO[k][i], d->havePz && c.found && c.enabled && i < (int)c.items.size());
		}
	}
	set_text(d, IDC_PZ_SPEED, d->havePz && d->pz.speedFound ? fmt("%d", d->pz.speed) : std::string());
	enable(d, IDC_PZ_SPEED, d->havePz && d->pz.speedFound); enable(d, IDC_PZ_SPEED_DEFAULT, d->havePz && d->pz.speedFound);
	set_check(d, IDC_PZ_PROFILES, d->havePz && d->pz.profilesFound && d->pz.profiles);
	enable(d, IDC_PZ_PROFILES, d->havePz && d->pz.profilesFound);
	enable(d, IDC_PZ_RESET, d->havePz && d->pz.resetFound);
	show_note(d, IDC_PZ_OFF_NOTE, !d->havePz);
	if (d->pzPort) set_text(d, IDC_PZ_NOTE, "PetzA's settings, done by Babystepz: PetzA itself is not run. When you press Save, each change takes effect at once. "
	                                        "The PetzA menu's Settings... has the same settings, as in PetzA. Name tags are greyed out in PetzA too: they are not for Babyz.");
	if (d->pzPort && d->bzIris < 0) set_text(d, IDC_PZ_OFF_NOTE, "Textured irises are Brightz's to draw, and there is no Brightz here that gives its settings, so that box is greyed out "
	                                                             "too (the Brightz tab says more).");
	show_brightz(d);
}

static GoState go_now(Dlg *d)
{
	GoState n = d->go;
	for (int i = 0; i < BSSET_GO_BOXES; i++) n.box[i] = checked(d, GO_IDS[i]);
	n.pick = d->chestPick;
	return n;
}
static PzState pz_now(Dlg *d, std::string *bad)
{
	PzState n = d->pz; long long sp = 0;
	for (int i = 0; i < PZ_BOXES; i++) if (n.box[i].found) n.box[i].on = checked(d, PZ_IDS[i]);
	for (int k = 0; k < PZ_COMBOS; k++) if (n.combo[k].found) { int r = radio(d, PZ_RADIO[k], 3); if (r >= 0) n.combo[k].sel = r; }
	if (n.speedFound) {
		std::string t = text_of(item(d, IDC_PZ_SPEED));
		if (t == fmt("%d", d->pz.speed)) n.speed = d->pz.speed;
		else if (sc_parse_box(t.c_str(), &sp) && sp >= FS_PZ_SPEED_MIN && sp <= FS_PZ_SPEED_MAX) n.speed = (int)sp;
		else { n.speed = -1; if (bad && bad->empty()) *bad = fmt("PetzA's game speed needs a whole number from %d to %d", FS_PZ_SPEED_MIN, FS_PZ_SPEED_MAX); }
	}
	if (n.profilesFound) n.profiles = checked(d, IDC_PZ_PROFILES);
	return n;
}

static std::vector<BzSetting> bz_now(Dlg *d)
{
	std::vector<BzSetting> n = d->bz;
	for (size_t i = 0; i < n.size(); i++) n[i].on = checked(d, IDC_BZ_BOX0 + (int)i);
	return n;
}

static void same_irises(Dlg *d, int clicked)
{
	const int here = IDC_PZ_BOX0 + PZ_IRISES, there = d->bzIris >= 0 ? IDC_BZ_BOX0 + d->bzIris : 0;
	const int other = !there ? 0 : clicked == here ? there : clicked == there ? here : 0;
	if (other && IsWindowEnabled(item(d, other))) set_check(d, other, checked(d, clicked));
}

static bool go_differs(Dlg *d)
{
	if (!d->haveGo) return false;
	GoState n = go_now(d);
	for (int i = 0; i < BSSET_GO_BOXES; i++) if (n.box[i] != d->go.box[i]) return true;
	return n.pick != d->go.pick;
}
static bool skin_differs(Dlg *d) { return d->skin.present && d->skinPick >= 0 && d->skin.skins[(size_t)d->skinPick] != d->skin.current; }
static bool pz_differs(Dlg *d)
{
	if (!d->havePz) return false;
	std::string bad; PzState n = pz_now(d, &bad);
	if (!bad.empty()) return true;
	for (int i = 0; i < PZ_BOXES; i++) if (n.box[i].on != d->pz.box[i].on) return true;
	for (int k = 0; k < PZ_COMBOS; k++) if (n.combo[k].sel != d->pz.combo[k].sel) return true;
	return n.speed != d->pz.speed || n.profiles != d->pz.profiles;
}
static bool bar_differs(Dlg *d) { return d->barPick >= 0 && _stricmp(d->bars[(size_t)d->barPick].c_str(), d->bar.c_str()) != 0; }
static bool wall_differs(Dlg *d) { return d->wallN > 0 && d->wallPick != d->wallCur; }
static bool bz_differs(Dlg *d) { return bz_now(d) != d->bz; }
static bool others_dirty(Dlg *d) { return go_differs(d) || wall_differs(d) || skin_differs(d) || bar_differs(d) || pz_differs(d) || bz_differs(d); }

static void apply_others(Dlg *d, std::vector<std::string> *done, std::string *err)
{
	char why[300];
	if (go_differs(d)) {
		GoState n = go_now(d); std::string log; why[0] = 0;
		bool chest = n.pick != d->go.pick;
		if (go_apply(*d->o.game, d->go, n, log, why, sizeof(why))) { done->push_back("the game's options"); if (chest) done->push_back("the toy chest"); }
		else *err += std::string("The game's options: ") + why + "\n";
		if (!log.empty()) lg(d, "settings dialog: %s", log.c_str());
		d->haveGo = go_read(*d->o.game, d->go, why, sizeof(why));
		d->chestPick = d->haveGo ? d->go.pick : -1;
	}
	if (wall_differs(d)) {
		char b[300] = ""; d->o.wall->label(d->wallPick, b, sizeof(b));
		if (d->o.wall->set(d->wallPick)) { done->push_back("the playpen wallpaper"); lg(d, "settings dialog: playpen wallpaper %s (entry %d of %d)", b, d->wallPick + 1, d->wallN); }
		else { *err += std::string("The playpen wallpaper: ") + b + " was not written (Babystepz's log says why).\n"; lg(d, "settings dialog: the playpen wallpaper %s was not written", b); }
		d->wallCur = d->o.wall->current();
		if (d->wallCur < 0 || d->wallCur >= d->wallN) d->wallCur = 0;
		d->wallPick = d->wallCur;
	}
	if (skin_differs(d)) {
		const std::string &name = d->skin.skins[(size_t)d->skinPick]; why[0] = 0;
		if (skin_write(d->o.gameDir, name, why, sizeof(why))) { done->push_back("the skin"); lg(d, "settings dialog: skin %s (was %s)", name.c_str(), d->skin.current.c_str()); }
		else *err += std::string("The skin: ") + why + "\n";
		d->skin = skin_read(d->o.gameDir);
	}
	if (bar_differs(d)) {
		const std::string name = d->bars[(size_t)d->barPick]; why[0] = 0;
		if (barpack_choose(d->o.gameDir, name, why, sizeof(why))) { done->push_back("the baby bar"); lg(d, "settings dialog: the baby bar is %s", name.empty() ? "the skin's" : name.c_str()); }
		else *err += std::string("The baby bar: ") + why + "\n";
		read_bars(d);
	}
	if (pz_differs(d)) {
		std::string log, e, rlog; PzState n = pz_now(d, NULL);
		if (d->pzPort ? d->o.petza->apply(d->pz, n, log, e) : pz_apply(d->o.owner, d->pz, n, log, e)) done->push_back("PetzA's settings");
		if (!log.empty()) lg(d, "settings dialog: %s", log.c_str());
		if (!e.empty()) { lg(d, "settings dialog: refused: %s", e.c_str()); *err += e; }
		d->havePz = read_pz(d, rlog);
		if (!rlog.empty()) lg(d, "settings dialog: read again after saving: %s", rlog.c_str());
	}
	if (bz_differs(d)) {
		std::string log, e;
		if (bz_apply(*d->o.brightz, d->bz, bz_now(d), log, e)) done->push_back("Brightz's settings");
		if (!log.empty()) lg(d, "settings dialog: %s", log.c_str());
		if (!e.empty()) { lg(d, "settings dialog: refused: %s", e.c_str()); *err += e; }
		read_bz(d);
	}
	d->loading = true; show_others(d); d->loading = false;
}

static void act_now(Dlg *d, int id)
{
	char why[300] = ""; std::string log, err;
	if (id == IDC_GO_RESET && d->haveGo) {
		if (go_reset_warnings(*d->o.game, why, sizeof(why))) { set_status(d, "All the game's warnings and confirmations are on again."); lg(d, "settings dialog: the game's warnings reset"); }
		else box(d, std::string("The game's warnings could not be reset:\n\n") + why, MB_OK | MB_ICONERROR);
	} else if (id == IDC_PZ_RESET && d->havePz) {
		if (d->pzPort ? d->o.petza->reset(log, err) : pz_reset_warnings(d->o.owner, log, err)) set_status(d, "PetzA's hidden warning messages are reset.");
		else box(d, "PetzA's hidden warning messages could not be reset:\n\n" + err, MB_OK | MB_ICONERROR);
	} else if (id == IDC_PZ_SPEED_DEFAULT && d->havePz) {
		int sp = 0;
		if (d->pzPort ? d->o.petza->defaultSpeed(&sp, log, err) : pz_default_speed(d->o.owner, &sp, log, err)) {
			d->pz.speed = sp;
			d->loading = true; set_text(d, IDC_PZ_SPEED, fmt("%d", sp)); d->loading = false;
			set_status(d, fmt("PetzA's game speed is back to its default, %d.", sp));
		} else box(d, "PetzA's default game speed could not be set:\n\n" + err, MB_OK | MB_ICONERROR);
	}
	if (!log.empty()) lg(d, "settings dialog: %s", log.c_str());
}

static void step_picker(Dlg *d, int id)
{
	if (id == IDC_CHEST_PREV || id == IDC_CHEST_NEXT) {
		int n = (int)d->go.chests.size();
		if (!d->haveGo || n == 0) return;
		d->chestPick = d->chestPick < 0 ? 0 : (d->chestPick + (id == IDC_CHEST_NEXT ? 1 : n - 1)) % n;
		show_chest(d);
	} else if (id == IDC_WALL_PREV || id == IDC_WALL_NEXT) {
		const int n = d->wallN;
		if (n <= 0) return;
		d->wallPick = (d->wallPick + (id == IDC_WALL_NEXT ? 1 : n - 1)) % n;
		show_wall(d);
	} else if (id == IDC_SEASON_PREV || id == IDC_SEASON_NEXT) {
		const int n = (int)d->seasons.size() + 1;
		int at = d->season.empty() ? 0 : seasons_find(d->seasons, d->season) + 1;
		at = (at + (id == IDC_SEASON_NEXT ? 1 : n - 1)) % n;
		d->season = at ? d->seasons[(size_t)at - 1].name : std::string();
	} else if (id == IDC_BAR_PREV || id == IDC_BAR_NEXT) {
		const int n = (int)d->bars.size();
		if (n == 0) return;
		d->barPick = d->barPick < 0 ? 0 : (d->barPick + (id == IDC_BAR_NEXT ? 1 : n - 1)) % n;
		show_bar(d);
	} else {
		int n = (int)d->skin.skins.size();
		if (n == 0) return;
		d->skinPick = d->skinPick < 0 ? 0 : (d->skinPick + (id == IDC_SKIN_NEXT ? 1 : n - 1)) % n;
		show_skin(d);
	}
}

static void changed(Dlg *d)
{
	static const struct { const char *rate, *unheld; int wait; } rows[3] = {
		{ "walk_rate_4_6", "walk_step_unheld", IDC_WAIT_6 }, { "walk_rate_7", "walk_step7_unheld", IDC_WAIT_7 }, { "walk_rate_8", "walk_step8_unheld", IDC_WAIT_8 } };
	std::vector<ScValue> v; bool ok; std::string pre, inf;
	const char *from = item(d, ctl_for(idx("infant_practice"))) ? "" : " from memoryz.ini";
	if (d->loading) return;
	show_seasons(d);
	if (!d->haveIni) { d->dirty = others_dirty(d); EnableWindow(item(d, IDC_SAVE), d->dirty ? TRUE : FALSE); return; }
	{
		static const int walk[BSSET_WALK_COUNT] = BSSET_WALK_IDS;
		const bool stages = checked(d, ctl_for(idx("stage_progression")));
		for (int i = 0; i < BSSET_WALK_COUNT; i++) enable(d, walk[i], stages);
	}
	enable(d, ctl_for(idx("food_splats")), d->o.splats && checked(d, ctl_for(idx("dirt"))));
	ok = collect(d, &v, NULL);
	for (int r = 0; r < 3; r++) {
		long long rate, rise; double m = 0;
		if (!item(d, rows[r].wait)) continue;
		if (sc_parse_box(text_of(item(d, ctl_for(idx(rows[r].rate)))).c_str(), &rate) && sc_parse_box(text_of(item(d, ctl_for(idx(rows[r].unheld)))).c_str(), &rise)) {
			bool soon = sc_minutes_to_rise(rate, rise, &m);
			set_text(d, rows[r].wait, sc_fmt_minutes(!soon, m));
		} else set_text(d, rows[r].wait, "");
	}
	pre = fmt("Custom numbers%s (they match none of the speeds).", from);
	if (ok) {
		const long long tries = v[(size_t)idx("infant_practice")].a;
		for (int p = 0; p < BSSET_PRESETS; p++) {
			bool all = true;
			for (int k = 0; k < SC_PACE_COUNT; k++) if (v[(size_t)idx(SC_PACE_KEYS[k])] != sc_v(SC_PRESETS[p].v[k])) all = false;
			if (all) pre = fmt("%s: %s", SC_PRESETS[p].name, SC_PRESETS[p].text);
		}
		inf = fmt("A speed of your own%s: she needs %lld tries for each skill.", from, tries);
		for (int p = 0; p < SC_INFANT_SPEED_COUNT; p++) if (tries == SC_INFANT_SPEEDS[p].tries) inf = fmt("%s: %s", SC_INFANT_SPEEDS[p].name, SC_INFANT_SPEEDS[p].text);
		set_text(d, IDC_INF_SPEED_TEXT, inf);
		set_text(d, IDC_PRESET_TEXT, pre);
	}
	set_text(d, IDC_MASTER_NOTE, ok && v[(size_t)idx("stage_progression")].a == 0 ? d->masterNote : "");
	d->dirty = !ok || v != d->ini.effective() || others_dirty(d);
	EnableWindow(item(d, IDC_SAVE), d->dirty);
	if (d->dirty && ok && status(d).compare(0, 9, "Not saved") != 0) set_status(d, "Not saved yet.");
}

static bool load(Dlg *d)
{
	ScIni fresh; std::string why, em;
	if (!fresh.load(d->path.c_str(), &why)) {
		lg(d, "settings dialog: could not read %s: %s", d->path.c_str(), why.c_str());
		box(d, fmt("Could not read %s\n\n%s", d->path.c_str(), why.c_str()), MB_OK | MB_ICONERROR);
		if (!d->haveIni) set_status(d, "Could not read the file, so nothing can be saved. Revert reads it again.");
		return false;
	}
	d->ini = fresh; d->haveIni = true;
	set_text(d, IDC_PATH, d->path);
	SetWindowTextA(d->h, (std::string(BSSET_TITLE) + " - " + d->path).c_str());
	set_values(d, d->ini.effective());
	set_text(d, IDC_EMOTIONS_NOTE, d->ini.get("emotions", &em) && sc_parse_int(em) == 0 ? d->emotionsNote : "");
	set_status(d, "Loaded. Babystepz's own settings are used the next time the game starts.");
	changed(d);
	return true;
}

static std::vector<ScEntry> to_write(Dlg *d, const std::vector<ScValue> &v)
{
	const std::vector<ScEntry> all = sc_entries(v); const std::vector<ScValue> was = d->ini.effective(); std::vector<ScEntry> out;
	for (size_t i = 0; i < all.size(); i++) if (item(d, ctl_for((int)i)) || v[i] != was[i]) out.push_back(all[i]);
	return out;
}

static void save(Dlg *d)
{
	std::vector<ScValue> v; std::vector<std::string> keys, done; std::string bad, err, backup, why, ini, other, refused; ScIni fresh; int r = 0;
	if (d->haveIni && !collect(d, &v, &bad)) { box(d, bad, MB_OK | MB_ICONERROR); return; }
	if (d->havePz) pz_now(d, &other);
	if (!other.empty()) { box(d, other, MB_OK | MB_ICONERROR); return; }
	if (d->haveIni) {
		if (!fresh.load(d->path.c_str(), &why)) { box(d, "Could not write the file:\n\n" + why, MB_OK | MB_ICONERROR); return; }
		if (!sc_apply_values(fresh, to_write(d, v), &keys, &err)) { box(d, err, MB_OK | MB_ICONERROR); return; }
		r = fresh.save(NULL, NULL, &backup, &why);
		if (r < 0) { lg(d, "settings dialog: save failed: %s", why.c_str()); box(d, "Could not write the file:\n\n" + why, MB_OK | MB_ICONERROR); return; }
		{ ScIni again; std::string w2; if (again.load(d->path.c_str(), &w2)) d->ini = again; else d->ini = fresh; }
		if (r > 0) {
			std::string list, name = backup.substr(backup.find_last_of("\\/") + 1); int n = (int)keys.size(), live = 0;
			for (int i = 0; i < n; i++) {
				const std::string &k = keys[(size_t)i]; char now[300] = "";
				int u = d->o.applyNow ? d->o.applyNow(k.c_str(), v[(size_t)idx(k.c_str())].a, now, sizeof(now)) : 0;
				if (u > 0) live++;
				else if (u < 0) {
					refused += "\"" + text_of(item(d, ctl_for(idx(k.c_str())))) + "\" is saved, but it could not be used right away: " + now + ". Babystepz tries again when the game starts.\n";
					lg(d, "settings dialog: %s is saved but could not be used right away: %s", k.c_str(), now);
				}
				list += (i ? ", " : "") + k + (u > 0 ? " (in use now)" : "");
			}
			if (live > 0 && live < n) ini = fmt("Saved %d settings (%d in use now; restart the game for the rest). The old file is kept as %s.", n, live, name.c_str());
			else ini = fmt("Saved %d setting%s. The old file is kept as %s. %s", n, n == 1 ? "" : "s", name.c_str(), live == 0 ? "Restart the game to use them." : n == 1 ? "It is in use now." : "They are in use now.");
			lg(d, "settings dialog: saved %d setting(s) to %s (%s); the old file is kept as %s; used from the next start unless it says otherwise", n, d->path.c_str(), list.c_str(), backup.c_str());
		}
	}
	apply_others(d, &done, &refused);
	std::string now;
	for (size_t i = 0; i < done.size(); i++) now += (i == 0 ? "" : i + 1 == done.size() ? " and " : ", ") + done[i];
	if (!now.empty()) now = "Changed now: " + now + ".";
	if (r == 0 && now.empty()) set_status(d, refused.empty() ? "Nothing to save: the file already says this." : "Nothing was changed.");
	else set_status(d, ini + (ini.empty() || now.empty() ? "" : " ") + now);
	if (!refused.empty()) box(d, "Some changes were not made:\n\n" + refused, MB_OK | MB_ICONWARNING);
	changed(d);
}

static void revert(Dlg *d)
{
	read_others(d);
	d->loading = true; show_others(d); d->loading = false;
	if (load(d)) set_status(d, "Back to what the file and the game say.");
	else changed(d);
}

static bool speed_from(Dlg *d, std::vector<ScValue> *cur)
{
	if (!d->haveIni) return false;
	if (!collect(d, cur, NULL)) *cur = d->ini.effective();
	return true;
}
static void speed_chosen(Dlg *d, const std::vector<ScValue> &cur) { set_values(d, cur); set_status(d, "Speed chosen. Nothing is saved until you press Save."); }

static void apply_preset(Dlg *d, int p)
{
	std::vector<ScValue> cur;
	if (!speed_from(d, &cur)) return;
	for (int k = 0; k < SC_PACE_COUNT; k++) cur[(size_t)idx(SC_PACE_KEYS[k])] = sc_v(SC_PRESETS[p].v[k]);
	speed_chosen(d, cur);
}
static void apply_infant_speed(Dlg *d, int p)
{
	std::vector<ScValue> cur;
	if (!speed_from(d, &cur)) return;
	cur[(size_t)idx("infant_practice")] = sc_v(SC_INFANT_SPEEDS[p].tries);
	speed_chosen(d, cur);
}

static bool ok_to_leave(Dlg *d)
{
	int a;
	if (!d->dirty) return true;
	a = box(d, "There are changes that are not saved. Save them first?", MB_YESNOCANCEL | MB_ICONQUESTION);
	if (a == IDCANCEL) return false;
	if (a == IDYES) { save(d); return !d->dirty; }
	return true;
}

static void close_dlg(Dlg *d)
{
	if (!ok_to_leave(d)) return;
	lg(d, "settings dialog: closed");
	if (d->modal) EndDialog(d->h, 1); else DestroyWindow(d->h);
}

static void move_by(HWND parent, HWND w, int dx, int dy, int dw)
{
	RECT r; GetWindowRect(w, &r); MapWindowPoints(NULL, parent, (POINT *)&r, 2);
	SetWindowPos(w, NULL, r.left + dx, r.top + dy, r.right - r.left + dw, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

static int sibling_index(int i) { int n = 0; for (int j = 0; j < i; j++) if (BSSET_PAGE_PARENT[j] == BSSET_PAGE_PARENT[i]) n++; return n; }
static HWND tabs_for(Dlg *d, int parent) { return parent < 0 ? d->tabs : d->held[parent]; }

static void show_kids(Dlg *d, int parent, int sel)
{
	for (int i = 0; i < BSSET_PAGE_COUNT; i++) if (BSSET_PAGE_PARENT[i] == parent && d->page[i]) ShowWindow(d->page[i], sibling_index(i) == sel ? SW_SHOW : SW_HIDE);
}
static void show_page(Dlg *d, int sel) { show_kids(d, -1, sel); }

static void layout_held(Dlg *d, int hi)
{
	const HWND host = d->page[hi], t = d->held[hi]; RECT tr, disp, pr; int pw = 0, ph = 0, dx, dy; char title[80] = "";
	for (int i = 0; i < BSSET_PAGE_COUNT; i++) if (BSSET_PAGE_PARENT[i] == hi) { GetWindowRect(d->page[i], &pr); if (pr.right - pr.left > pw) pw = pr.right - pr.left; if (pr.bottom - pr.top > ph) ph = pr.bottom - pr.top; }
	GetWindowRect(t, &tr); MapWindowPoints(NULL, host, (POINT *)&tr, 2);
	disp = tr; TabCtrl_AdjustRect(t, FALSE, &disp);
	dx = pw - (disp.right - disp.left); if (dx < 0) dx = 0;
	dy = ph - (disp.bottom - disp.top); if (dy < 0) dy = 0;
	if (dx || dy) {
		SetWindowPos(t, NULL, 0, 0, tr.right - tr.left + dx, tr.bottom - tr.top + dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		GetWindowRect(host, &pr);
		SetWindowPos(host, NULL, 0, 0, pr.right - pr.left + dx, pr.bottom - pr.top + dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		GetWindowRect(t, &tr); MapWindowPoints(NULL, host, (POINT *)&tr, 2);
		disp = tr; TabCtrl_AdjustRect(t, FALSE, &disp);
		GetWindowTextA(host, title, sizeof(title));
		lg(d, "settings dialog: the %s tab's own tabs needed %d x %d more pixels; that page grew by that", title, dx, dy);
	}
	for (int i = 0; i < BSSET_PAGE_COUNT; i++) if (BSSET_PAGE_PARENT[i] == hi)
		SetWindowPos(d->page[i], t, disp.left, disp.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
	for (int i = 0; i < BSSET_PAGE_COUNT; i++) if (BSSET_PAGE_PARENT[i] == hi && d->held[i])
		SetWindowPos(d->page[i], GetWindow(t, GW_HWNDPREV), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void layout(Dlg *d)
{
	RECT tr, disp, pr; int pw = 0, ph = 0, dx, dy;
	for (int i = BSSET_PAGE_COUNT - 1; i >= 0; i--) if (d->held[i]) layout_held(d, i);
	for (int i = 0; i < BSSET_TAB_COUNT; i++) { GetWindowRect(d->page[i], &pr); if (pr.right - pr.left > pw) pw = pr.right - pr.left; if (pr.bottom - pr.top > ph) ph = pr.bottom - pr.top; }
	GetWindowRect(d->tabs, &tr); MapWindowPoints(NULL, d->h, (POINT *)&tr, 2);
	disp = tr; TabCtrl_AdjustRect(d->tabs, FALSE, &disp);
	dx = pw - (disp.right - disp.left); if (dx < 0) dx = 0;
	dy = ph - (disp.bottom - disp.top); if (dy < 0) dy = 0;
	if (dx || dy) {
		RECT wr; static const int footer[] = { IDC_SAVE, IDC_REVERT };
		SetWindowPos(d->tabs, NULL, 0, 0, tr.right - tr.left + dx, tr.bottom - tr.top + dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		for (int i = 0; i < 2; i++) move_by(d->h, item(d, footer[i]), 0, dy, 0);
		move_by(d->h, item(d, IDC_STATUS), 0, dy, dx);
		move_by(d->h, item(d, IDCANCEL), dx, dy, 0);
		move_by(d->h, item(d, IDC_PATH), 0, 0, dx);
		move_by(d->h, item(d, IDC_RUNNING), 0, 0, dx);
		GetWindowRect(d->h, &wr);
		SetWindowPos(d->h, NULL, 0, 0, wr.right - wr.left + dx, wr.bottom - wr.top + dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		GetWindowRect(d->tabs, &tr); MapWindowPoints(NULL, d->h, (POINT *)&tr, 2);
		disp = tr; TabCtrl_AdjustRect(d->tabs, FALSE, &disp);
		lg(d, "settings dialog: the tab headers needed %d x %d more pixels; the dialog grew by that", dx, dy);
	}
	for (int i = 0; i < BSSET_TAB_COUNT; i++)
		SetWindowPos(d->page[i], d->tabs, disp.left, disp.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
	for (int i = 0; i < BSSET_TAB_COUNT; i++) if (d->held[i])
		SetWindowPos(d->page[i], GetWindow(d->tabs, GW_HWNDPREV), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void tidy_time(Dlg *d, int id)
{
	long long t;
	if ((id == ctl_for(idx("day_start")) || id == ctl_for(idx("night_start"))) && sc_parse_time(text_of(item(d, id)), d->half, &t)) set_text(d, id, sc_format_time(t, d->half));
}

static INT_PTR command(Dlg *d, WORD id, WORD code)
{
	if ((id >= BSSET_SET_ID0 && id < BSSET_SET_ID0 + BSSET_SET_COUNT) || (id >= IDC_GO_BOX0 && id <= IDC_GO_BOX4) ||
	    (id >= IDC_PZ_BOX0 && id <= IDC_PZ_PROFILES && id != IDC_PZ_SPEED_DEFAULT) ||
	    (id >= IDC_BZ_BOX0 && id < IDC_BZ_BOX0 + BSSET_BZ_SLOTS)) {
		if (code == BN_CLICKED) same_irises(d, id);
		if (code == EN_KILLFOCUS) tidy_time(d, id);
		if (code == BN_CLICKED || code == EN_CHANGE) changed(d);
		return TRUE;
	}
	switch (id) {
	case IDC_CLAMP_HIGH: if (code == EN_CHANGE) changed(d); return TRUE;
	case IDC_SAVE:       if (code == BN_CLICKED) save(d); return TRUE;
	case IDC_REVERT:     if (code == BN_CLICKED) revert(d); return TRUE;
	case IDCANCEL:       if (code == BN_CLICKED) close_dlg(d); return TRUE;
	case IDOK:           return TRUE;
	case IDC_PRESET0: case IDC_PRESET1: case IDC_PRESET2: case IDC_PRESET3:
		if (code == BN_CLICKED) apply_preset(d, id - IDC_PRESET0);
		return TRUE;
	case IDC_INF_SPEED0: case IDC_INF_SPEED1: case IDC_INF_SPEED2:
		if (code == BN_CLICKED) apply_infant_speed(d, id - IDC_INF_SPEED0);
		return TRUE;
	case IDC_GO_RESET: case IDC_PZ_RESET: case IDC_PZ_SPEED_DEFAULT:
		if (code == BN_CLICKED) { act_now(d, id); changed(d); }
		return TRUE;
	case IDC_SEASON_PREV: case IDC_SEASON_NEXT:
	case IDC_CHEST_PREV: case IDC_CHEST_NEXT: case IDC_SKIN_PREV: case IDC_SKIN_NEXT: case IDC_WALL_PREV: case IDC_WALL_NEXT: case IDC_BAR_PREV: case IDC_BAR_NEXT:
		if (code == BN_CLICKED) { step_picker(d, id); changed(d); }
		return TRUE;
	case IDC_PLANNER:
		if (code == BN_CLICKED && d->o.planner && ok_to_leave(d)) {
			lg(d, "settings dialog: closed, to open the Planner");
			*d->o.planner = true;
			if (d->modal) EndDialog(d->h, 1); else DestroyWindow(d->h);
		}
		return TRUE;
	case IDC_CLAMP_GENTLE: case IDC_CLAMP_PETZ3:
		if (code == BN_CLICKED) {
			set_text(item(d, ctl_for(idx("goal_attitude_clamp"))), id == IDC_CLAMP_GENTLE ? "25" : "0");
			set_text(d, IDC_CLAMP_HIGH, id == IDC_CLAMP_GENTLE ? "75" : "100");
		}
		return TRUE;
	}
	return FALSE;
}

static INT_PTR color(HWND ctl, HDC dc)
{
	int id = GetDlgCtrlID(ctl);
	if (id != IDC_MASTER_NOTE && id != IDC_EMOTIONS_NOTE && id != IDC_GO_OFF_NOTE && id != IDC_CHEST_OFF_NOTE && id != IDC_SKIN_OFF_NOTE && id != IDC_BAR_PV_NOTE &&
	    id != IDC_PZ_OFF_NOTE && id != IDC_BZ_OFF_NOTE && id != IDC_ST_TINT_NOTE) return FALSE;
	SetTextColor(dc, RGB(0x8A, 0x1F, 0x11));
	SetBkMode(dc, TRANSPARENT);
	return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);
}

static INT_PTR CALLBACK page_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	Dlg *d = (Dlg *)GetWindowLongPtrA(h, GWLP_USERDATA);
	if (m == WM_INITDIALOG) { SetWindowLongPtrA(h, GWLP_USERDATA, l); return FALSE; }
	if (!d) return FALSE;
	if (m == WM_COMMAND) return command(d, LOWORD(w), HIWORD(w));
	if (m == WM_CTLCOLORSTATIC) return color((HWND)l, (HDC)w);
	if (m == WM_HSCROLL && is_slider((HWND)l)) { changed(d); return TRUE; }
	if (m == WM_NOTIFY && ((NMHDR *)l)->code == TCN_SELCHANGE)
		for (int i = 0; i < BSSET_PAGE_COUNT; i++) if (d->held[i] && d->held[i] == ((NMHDR *)l)->hwndFrom) { show_kids(d, i, TabCtrl_GetCurSel(d->held[i])); return TRUE; }
	return FALSE;
}

static void long_texts(Dlg *d, HWND parent)
{
	static char buf[4100];
	for (HWND w = GetWindow(parent, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
		int id = GetDlgCtrlID(w);
		if (id > 0 && LoadStringA(d->o.module, (UINT)(BSSET_STR0 + id), buf, sizeof(buf)) > 0) SetWindowTextA(w, buf);
	}
}

static bool init(Dlg *d, HWND h)
{
	d->h = h; d->tabs = GetDlgItem(h, IDC_TABS);
	for (int i = 0; i < BSSET_PAGE_COUNT; i++) {
		TCITEMA ti; char title[80]; const int up = BSSET_PAGE_PARENT[i];
		if (up >= i || (up >= 0 && !d->held[up])) { lg(d, "settings dialog: page %d lies in page %d, which has no tabs of its own before it", i, up); return false; }
		d->page[i] = CreateDialogParamA(d->o.module, MAKEINTRESOURCEA(BSSET_PAGES[i]), up < 0 ? h : d->page[up], page_proc, (LPARAM)d);
		if (!d->page[i]) { lg(d, "settings dialog: page %d (template %d) would not open (%lu)", i, BSSET_PAGES[i], GetLastError()); return false; }
		if (BSSET_PAGE_TABS[i] && !(d->held[i] = GetDlgItem(d->page[i], BSSET_PAGE_TABS[i]))) { lg(d, "settings dialog: page %d has no tab control %d", i, BSSET_PAGE_TABS[i]); return false; }
		long_texts(d, d->page[i]);
		GetWindowTextA(d->page[i], title, sizeof(title));
		memset(&ti, 0, sizeof(ti)); ti.mask = TCIF_TEXT; ti.pszText = title;
		SendMessageA(tabs_for(d, up), TCM_INSERTITEMA, (WPARAM)sibling_index(i), (LPARAM)&ti);
	}
	d->masterNote = text_of(item(d, IDC_MASTER_NOTE));
	d->emotionsNote = text_of(item(d, IDC_EMOTIONS_NOTE));
	set_text(d, IDC_MASTER_NOTE, ""); set_text(d, IDC_EMOTIONS_NOTE, "");
	for (int i = 0; i < 2; i++) {
		const HWND hue = item(d, ctl_for(idx(TINTS[i].hue))), pct = item(d, ctl_for(idx(TINTS[i].pct)));
		SendMessageA(hue, TBM_SETRANGE, FALSE, MAKELPARAM(0, 359)); SendMessageA(hue, TBM_SETPAGESIZE, 0, 30);
		SendMessageA(pct, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100)); SendMessageA(pct, TBM_SETPAGESIZE, 0, 10);
	}
	for (int id : NOTE_IDS) d->notes[id] = text_of(item(d, id));
	place_picture(d, IDC_CHEST_FRAME, IDC_CHEST_PICTURE);
	place_picture(d, IDC_SKIN_FRAME, IDC_SKIN_PICTURE);
	place_picture(d, IDC_WALL_FRAME, IDC_WALL_PICTURE);
	place_picture(d, IDC_BAR_FRAME, IDC_BAR_PICTURE);
	show_note(d, IDC_SKIN_PV_NOTE, false); show_note(d, IDC_BAR_PV_NOTE, false);
	d->loading = true; show_others(d); d->loading = false;
	set_text(d, IDC_PATH, d->path);
	EnableWindow(item(d, IDC_SAVE), FALSE);
	layout(d);
	{
		const int at = d->o.startPage >= 0 && d->o.startPage < BSSET_PAGE_COUNT ? d->o.startPage : 0;
		for (int i = 0; i < BSSET_PAGE_COUNT; i++) if (d->held[i]) { TabCtrl_SetCurSel(d->held[i], 0); show_kids(d, i, 0); }
		for (int i = at; i >= 0; i = BSSET_PAGE_PARENT[i]) { TabCtrl_SetCurSel(tabs_for(d, BSSET_PAGE_PARENT[i]), sibling_index(i)); show_kids(d, BSSET_PAGE_PARENT[i], sibling_index(i)); }
	}
	lg(d, "settings dialog: opened on %s", d->path.c_str());
	load(d);
	return true;
}

static INT_PTR CALLBACK dlg_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	Dlg *d = (Dlg *)GetWindowLongPtrA(h, GWLP_USERDATA);
	switch (m) {
	case WM_INITDIALOG:
		d = (Dlg *)l; SetWindowLongPtrA(h, GWLP_USERDATA, l); g_dlg = d;
		if (!init(d, h)) { if (d->modal) EndDialog(h, -1); else DestroyWindow(h); }
		return TRUE;
	case WM_COMMAND:
		return d ? command(d, LOWORD(w), HIWORD(w)) : FALSE;
	case WM_CLOSE:
		if (d) close_dlg(d);
		return TRUE;
	case WM_NOTIFY:
		if (d && ((NMHDR *)l)->idFrom == IDC_TABS && ((NMHDR *)l)->code == TCN_SELCHANGE) { show_page(d, TabCtrl_GetCurSel(d->tabs)); return TRUE; }
		return FALSE;
	case WM_CTLCOLORSTATIC:
		return color((HWND)l, (HDC)w);
	case WM_DESTROY:
		if (d) { drop_pictures(d); if (d->o.wall) d->o.wall->release(); }
		return FALSE;
	case WM_NCDESTROY:
		if (d) {
			if (g_dlg == d) g_dlg = NULL;
			SetWindowLongPtrA(h, GWLP_USERDATA, 0);
			if (!d->modal && !d->creating) delete d;
		}
		return FALSE;
	}
	return FALSE;
}

static bool tabs_registered(char *why, unsigned cap)
{
	typedef BOOL (WINAPI *FnInit)(const INITCOMMONCONTROLSEX *);
	static bool done = false;
	HMODULE cc; FnInit init; INITCOMMONCONTROLSEX ic;
	if (done) return true;
	cc = LoadLibraryA("comctl32.dll");
	init = cc ? (FnInit)GetProcAddress(cc, "InitCommonControlsEx") : NULL;
	ic.dwSize = sizeof(ic); ic.dwICC = ICC_TAB_CLASSES | ICC_BAR_CLASSES;
	if (!init || !init(&ic)) { if (why) _snprintf(why, cap - 1, "the tab control and the slider could not be registered (comctl32 %s, error %lu)", cc ? "loaded" : "not loaded", GetLastError()); return false; }
	done = true;
	return true;
}

static Dlg *make(const SettingsDlgOpts &o, bool modal)
{
	Dlg *d = new Dlg();
	d->o = o; d->path = o.iniPath ? o.iniPath : ""; d->modal = modal;
	d->h = d->tabs = NULL; memset(d->page, 0, sizeof(d->page)); memset(d->held, 0, sizeof(d->held));
	d->haveIni = d->loading = d->dirty = d->creating = false;
	d->haveGo = d->havePz = false; d->chestPick = d->skinPick = -1;
	{ char b[8] = ""; d->half = o.hours ? o.hours == 12 : GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_ITIME, b, sizeof(b)) > 0 && b[0] == '0'; }
	read_others(d);
	return d;
}

int settingsdlg_run(const SettingsDlgOpts &o, char *why, unsigned cap)
{
	INT_PTR r; Dlg *d;
	if (why && cap) why[0] = 0;
	if (g_dlg && IsWindow(g_dlg->h)) {
		if (IsIconic(g_dlg->h)) ShowWindow(g_dlg->h, SW_RESTORE);
		SetForegroundWindow(g_dlg->h);
		return 0;
	}
	if (!tabs_registered(why, cap)) return -1;
	d = make(o, true);
	r = DialogBoxParamA(o.module, MAKEINTRESOURCEA(IDD_BSSET), o.owner, dlg_proc, (LPARAM)d);
	if (g_dlg == d) g_dlg = NULL;
	delete d;
	if (r == -1 || r == 0) {
		if (why && cap) { _snprintf(why, cap - 1, "the dialog would not open (DialogBoxParam returned %d, error %lu)", (int)r, GetLastError()); why[cap - 1] = 0; }
		return -1;
	}
	return 1;
}

HWND settingsdlg_create(const SettingsDlgOpts &o, char *why, unsigned cap)
{
	Dlg *d; HWND h;
	if (why && cap) why[0] = 0;
	if (g_dlg && IsWindow(g_dlg->h)) { if (why) _snprintf(why, cap - 1, "already open"); return NULL; }
	if (!tabs_registered(why, cap)) return NULL;
	d = make(o, false);
	d->creating = true;
	h = CreateDialogParamA(o.module, MAKEINTRESOURCEA(IDD_BSSET), o.owner, dlg_proc, (LPARAM)d);
	d->creating = false;
	if (!h || !IsWindow(h)) {
		if (why && cap) { _snprintf(why, cap - 1, "the dialog would not open (error %lu)", GetLastError()); why[cap - 1] = 0; }
		if (g_dlg == d) g_dlg = NULL;
		delete d;
		return NULL;
	}
	ShowWindow(h, SW_SHOW);
	return h;
}

HWND settingsdlg_window(void) { return g_dlg ? g_dlg->h : NULL; }
