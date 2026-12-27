#include <commctrl.h>
#include <set>

enum { GLASS_GUTTER = 48, GLASS_DMG_MARGIN = 14, GLASS_TICK_MS = 33, GLASS_PIC_EVERY = 3, GLASS_SKIN_EVERY = 30, GLASS_NOTE_EVERY = 60 };
static const char *const GLASS_CLS = "SkinzGlass";
static HWINEVENTHOOK g_glassHook[2] = {NULL, NULL};
static DWORD g_uiThread = 0;
static bool g_glassOn = false, g_glassBusy = false;
static unsigned g_glassSeq = 0;
static SoftRender *g_rr = NULL;
static const void *g_rrLast = NULL;

#ifndef WM_GETTITLEBARINFOEX
#define WM_GETTITLEBARINFOEX 0x033F
#endif

static bool skin_ok(const std::string &s)
{
	if (s.empty() || s.front() == ' ' || s.back() == ' ') return false;
	for (char c : s) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_')) return false;
	const DWORD a = GetFileAttributesA((std::string(g_resDir) + "\\" + s + "\\skin.rcss").c_str());
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string default_skin(void)
{
	std::string best;
	if (skin_ok("milk")) return "milk";
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((std::string(g_resDir) + "\\*").c_str(), &fd);
	if (h != INVALID_HANDLE_VALUE) {
		do { if (skin_ok(fd.cFileName) && (best.empty() || _stricmp(fd.cFileName, best.c_str()) < 0)) best = fd.cFileName; } while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	return best.empty() ? "milk" : best;
}

static std::string skin_head(const std::string &skin)
{
	return "<rml><head><link type=\"text/rcss\" href=\"glass.rcss\"/><link type=\"text/rcss\" href=\"" + skin + "/skin.rcss\"/></head>";
}

static std::string current_skin(void)
{
	std::string s = slurp(std::string(g_resDir) + "\\skin.txt");
	while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
	size_t a = s.find_first_not_of(" \t"); s = a == std::string::npos ? std::string() : s.substr(a);
	return skin_ok(s) ? s : default_skin();
}

static std::string utf8_of(const wchar_t *w, int n)
{
	if (n <= 0) return std::string();
	int m = WideCharToMultiByte(CP_UTF8, 0, w, n, NULL, 0, NULL, NULL);
	std::string s((size_t)(m > 0 ? m : 0), '\0');
	if (m > 0) WideCharToMultiByte(CP_UTF8, 0, w, n, &s[0], m, NULL, NULL);
	return s;
}

static std::string glass_wtext(HWND h)
{
	static wchar_t b[4096];
	int n = GetWindowTextW(h, b, 4096);
	return utf8_of(b, n);
}

static void esc_to(std::string &o, const std::string &s, size_t i, size_t n)
{
	for (size_t k = i; k < i + n && k < s.size(); k++) {
		char c = s[k];
		if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '"') o += "&quot;"; else o += c;
	}
}

static size_t u8len(unsigned char c) { return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; }

static std::string glass_rml_text(const std::string &t, bool prefix, bool showAccel)
{
	std::string o;
	for (size_t i = 0; i < t.size();) {
		char c = t[i];
		if (prefix && c == '&') {
			if (i + 1 < t.size() && t[i + 1] == '&') { o += "&amp;"; i += 2; continue; }
			if (i + 1 < t.size()) {
				size_t n = u8len((unsigned char)t[i + 1]);
				if (showAccel) o += "<span class=\"g-mn\">";
				esc_to(o, t, i + 1, n);
				if (showAccel) o += "</span>";
				i += 1 + n; continue;
			}
			i++; continue;
		}
		if (c == '\r') { i++; continue; }
		if (c == '\n') { o += "<br/>"; i++; continue; }
		if (c == '\t') { o += ' '; i++; continue; }
		esc_to(o, t, i, 1); i++;
	}
	return o;
}

enum GK { GK_BUTTON, GK_CHECK, GK_RADIO, GK_GROUP, GK_TEXT, GK_FRAME, GK_RULE, GK_EDIT, GK_TABS, GK_PAGE, GK_SCROLL, GK_TRACK, GK_COMBO, GK_PIC };

static bool g_ctlSkin = true;
static GK glass_kind(const std::string &rc, LONG s)
{
	const char *c = rc.c_str();
	if (!_stricmp(c, "Button")) {
		const bool image = (s & (BS_BITMAP | BS_ICON)) != 0;
		switch (s & 0xF) {
		case BS_PUSHBUTTON: case BS_DEFPUSHBUTTON: return image ? GK_PIC : GK_BUTTON;
		case BS_CHECKBOX: case BS_AUTOCHECKBOX: case BS_3STATE: case BS_AUTO3STATE: return image ? GK_PIC : (s & BS_PUSHLIKE) ? GK_BUTTON : GK_CHECK;
		case BS_RADIOBUTTON: case BS_AUTORADIOBUTTON: return image ? GK_PIC : (s & BS_PUSHLIKE) ? GK_BUTTON : GK_RADIO;
		case BS_GROUPBOX: return GK_GROUP;
		}
		return GK_PIC;
	}
	if (!_stricmp(c, "Static")) {
		switch (s & SS_TYPEMASK) {
		case SS_LEFT: case SS_CENTER: case SS_RIGHT: case SS_SIMPLE: case SS_LEFTNOWORDWRAP: return GK_TEXT;
		case SS_BLACKFRAME: case SS_GRAYFRAME: case SS_WHITEFRAME: case SS_ETCHEDFRAME: return GK_FRAME;
		case SS_ETCHEDHORZ: case SS_ETCHEDVERT: return GK_RULE;
		}
		return GK_PIC;
	}
	if (!_stricmp(c, "Edit")) return GK_EDIT;
	if (!_stricmp(c, "SysTabControl32")) return GK_TABS;
	if (!_stricmp(c, "#32770")) return GK_PAGE;
	if (!g_ctlSkin) return GK_PIC;
	if (!_stricmp(c, "ScrollBar")) return (s & (SBS_SIZEBOX | SBS_SIZEGRIP)) ? GK_PIC : GK_SCROLL;
	if (!_stricmp(c, TRACKBAR_CLASSA)) return GK_TRACK;
	if (!_stricmp(c, "ComboBox")) return (s & 3) == CBS_SIMPLE ? GK_PIC : GK_COMBO;
	return GK_PIC;
}

struct GPic {
	RECT dst; RECT src;
	bool own = false;
	unsigned bg = ~0u;
	std::vector<RECT> holes;
};

struct GGeo { RECT win{}, cli{}; int W = 0, H = 0; POINT org{}; };

struct GEl { std::string id, cls, style, inner; RECT r{}; };
static std::string gel_rml(const GEl &e) { return "<div id=\"" + e.id + "\" class=\"" + e.cls + "\" style=\"" + e.style + "\">" + e.inner + "</div>"; }

struct GBuild {
	std::string frame, head, dlgCls, dlgStyle, cliOpen;
	GEl tb, cl; bool hasTb = false, hasCl = false;
	std::vector<GEl> kids;
	std::vector<GPic> pics;
};

struct Glass {
	HWND dlg = NULL, ov = NULL;
	std::string name, skin, title;
	GBuild cur;
	std::string why;
	Rml::Context *ctx = NULL;
	Rml::ElementDocument *doc = NULL;
	int W = 0, H = 0; POINT org{};
	HDC memDC = NULL; HBITMAP dib = NULL; unsigned *bits = NULL; int dibW = 0, dibH = 0;
	std::vector<unsigned> base;
	std::vector<GPic> pics;
	std::vector<unsigned> picPx;
	HDC capDC = NULL; HBITMAP capBmp = NULL; unsigned *capBits = NULL; int capW = 0, capH = 0;
	unsigned ticks = 0, renders = 0, presents = 0, loads = 0, partial = 0, idle = 0;
	double renderMs = 0, idleMs = 0, idleMax = 0;
	double born = 0;
	double tBuild = 0, tApply = 0, tCap = 0, tPres = 0; unsigned nCap = 0, nPres = 0;
	bool shown = false, noCloseLogged = false;
	HWND hover = NULL;
	std::map<HWND, bool> note;
	std::map<HWND, unsigned> bg;
	bool ownLogged = false;
	std::map<std::string, int> picClasses;
};
static std::map<HWND, Glass *> g_glass;

enum GPartId { GP_TITLE, GP_HOVER, GP_FONT, GP_LOOK, GP_TEXT, GP_STATE, GP_NOTE, GP_FIT, GP_TABS, GP_EDIT, GP_PARTS, GP_CONTROL,
               GP_BAR, GP_BUILD, GP_SKIN, GP_APPLY, GP_RENDER, GP_CAPTURE, GP_PRESENT, GP_TICK, GP_N };
static const char *const g_gpName[GP_N] = {
	"dialog title and place", "cursor, focus and keyboard cues", "dialog font", "finding the controls", "control texts",
	"check states", "note colours (WM_CTLCOLORSTATIC)", "text fitting", "tab controls", "edit areas", "sliders and drop-down boxes", "RML for the controls",
	"title bar", "rest of the read", "skin.txt", "changing the document", "drawing", "copying pictures", "showing",
	"rest of the tick"};
static const char *const g_gkName[] = {"button", "check box", "radio button", "group box", "text", "frame", "rule", "edit",
                                       "tab control", "page", "scroll bar", "track bar", "drop-down box", "picture"};
struct GpAcc { LONGLONG t[GP_N]; unsigned n[GP_N]; unsigned ticks, fitMiss; };
struct GpWorst { double ms = 0; LONGLONG t[GP_N] = {}; std::string where; };
struct GpCtl { double ms = 0; std::string what; int part = -1; };
static GpAcc g_gpNow, g_gpAll;
static GpWorst g_gpTickNow, g_gpTickAll;
static GpCtl g_gpCtlNow, g_gpCtlAll;
static int g_gpCur = -1;
static LARGE_INTEGER g_gpMark;
static LONGLONG g_gpTick0[GP_N];
static LARGE_INTEGER g_gpTickStart;

struct GPart {
	int p = -1, prev = -1;
	explicit GPart(int part)
	{
		if (!g_timingOn) return;
		LARGE_INTEGER t; QueryPerformanceCounter(&t);
		if (g_gpCur >= 0) g_gpNow.t[g_gpCur] += t.QuadPart - g_gpMark.QuadPart;
		prev = g_gpCur; p = part; g_gpCur = part; g_gpMark = t; g_gpNow.n[part]++;
	}
	void end()
	{
		if (p < 0) return;
		LARGE_INTEGER t; QueryPerformanceCounter(&t);
		if (g_gpCur >= 0) g_gpNow.t[g_gpCur] += t.QuadPart - g_gpMark.QuadPart;
		g_gpCur = prev; g_gpMark = t; p = -1;
	}
	~GPart() { end(); }
	GPart(const GPart &) = delete;
	GPart &operator=(const GPart &) = delete;
};

static void gp_now(LONGLONG *t)
{
	memcpy(t, g_gpNow.t, sizeof(g_gpNow.t));
	if (g_gpCur >= 0) { LARGE_INTEGER q; QueryPerformanceCounter(&q); t[g_gpCur] += q.QuadPart - g_gpMark.QuadPart; }
}

static int gp_biggest(const LONGLONG *d)
{
	int b = -1;
	for (int i = 0; i < GP_N; i++) if (d[i] > 0 && (b < 0 || d[i] > d[b])) b = i;
	return b;
}

struct GpCtlScope {
	GPart part;
	bool on;
	HWND h; GK k; const std::string &cls;
	LARGE_INTEGER t0;
	LONGLONG snap[GP_N];
	GpCtlScope(HWND c, GK kind, const std::string &rc) : part(GP_CONTROL), on(g_timingOn && kind != GK_PAGE), h(c), k(kind), cls(rc)
	{
		if (!on) return;
		memcpy(snap, g_gpNow.t, sizeof(snap));
		QueryPerformanceCounter(&t0);
	}
	~GpCtlScope()
	{
		if (!on) return;
		LARGE_INTEGER t; QueryPerformanceCounter(&t);
		const double ms = (t.QuadPart - t0.QuadPart) * 1000.0 / (double)g_skFreq.QuadPart;
		if (ms <= g_gpCtlNow.ms) return;
		LONGLONG d[GP_N]; gp_now(d);
		for (int i = 0; i < GP_N; i++) d[i] -= snap[i];
		wchar_t b[48] = L"";
		GetWindowTextW(h, b, 48);
		const int n = (int)wcsnlen(b, 47);
		g_gpCtlNow.ms = ms; g_gpCtlNow.part = gp_biggest(d);
		g_gpCtlNow.what = sfmt("%s, class %s, id %d, \"%s%s\"", g_gkName[k], cls.c_str(), GetDlgCtrlID(h), utf8_of(b, n).c_str(),
		                       n == 47 ? "..." : "");
		QueryPerformanceCounter(&g_gpMark);
	}
	GpCtlScope(const GpCtlScope &) = delete;
	GpCtlScope &operator=(const GpCtlScope &) = delete;
};

static void gp_tick_begin(void)
{
	if (!g_timingOn) return;
	g_gpNow.ticks++;
	memcpy(g_gpTick0, g_gpNow.t, sizeof(g_gpTick0));
	QueryPerformanceCounter(&g_gpTickStart);
}

static void gp_tick_end(const Glass &g)
{
	g_gpCur = -1;
	if (!g_timingOn) return;
	LARGE_INTEGER t; QueryPerformanceCounter(&t);
	const double ms = (t.QuadPart - g_gpTickStart.QuadPart) * 1000.0 / (double)g_skFreq.QuadPart;
	if (ms <= g_gpTickNow.ms) return;
	g_gpTickNow.ms = ms;
	for (int i = 0; i < GP_N; i++) g_gpTickNow.t[i] = g_gpNow.t[i] - g_gpTick0[i];
	g_gpTickNow.where = g.title;
}

static void gp_lines(const char *what, double secs, const GpAcc &a, const GpWorst &w, const GpCtl &c)
{
	const double f = (double)g_skFreq.QuadPart / 1000.0;
	LONGLONG tot = 0, read = 0;
	for (int i = 0; i < GP_N; i++) { tot += a.t[i]; if (i <= GP_BUILD) read += a.t[i]; }
	if (!a.ticks && !tot) return;
	std::string parts;
	for (int i = 0; i < GP_N; i++) {
		if (!a.n[i] && !a.t[i]) continue;
		parts += sfmt("%s%s %.1f ms x%u", parts.empty() ? "" : ", ", g_gpName[i], a.t[i] / f, a.n[i]);
		if (i == GP_FIT) parts += sfmt(" (%u measured)", a.fitMiss);
	}
	const unsigned ticks = a.ticks ? a.ticks : 1;
	logf("[timing] glass, %s %.1f s: %u ticks, %.1f ms (%.2f ms a tick); reading the dialogs %.1f ms (%.2f ms a tick) -- %s",
	     what, secs, a.ticks, tot / f, tot / f / ticks, read / f, read / f / ticks, parts.c_str());
	if (w.ms > 0) {
		LONGLONG d[GP_N]; memcpy(d, w.t, sizeof(d));
		std::string top;
		for (int k = 0; k < 4; k++) {
			const int b = gp_biggest(d);
			if (b < 0) break;
			top += sfmt("%s%s %.1f ms", top.empty() ? "" : ", ", g_gpName[b], d[b] / f);
			d[b] = 0;
		}
		logf("[timing] glass, %s %.1f s: longest tick %.1f ms, on '%s' -- %s", what, secs, w.ms, w.where.c_str(), top.c_str());
	}
	if (c.ms > 0)
		logf("[timing] glass, %s %.1f s: slowest control %.2f ms: %s; most of it %s", what, secs, c.ms, c.what.c_str(),
		     c.part >= 0 ? g_gpName[c.part] : "-");
}

static void glass_timing_more(const char *what, double secs, bool whole)
{
	if (whole) { gp_lines(what, secs, g_gpAll, g_gpTickAll, g_gpCtlAll); return; }
	gp_lines(what, secs, g_gpNow, g_gpTickNow, g_gpCtlNow);
	for (int i = 0; i < GP_N; i++) { g_gpAll.t[i] += g_gpNow.t[i]; g_gpAll.n[i] += g_gpNow.n[i]; g_gpNow.t[i] = 0; g_gpNow.n[i] = 0; }
	g_gpAll.ticks += g_gpNow.ticks; g_gpAll.fitMiss += g_gpNow.fitMiss; g_gpNow.ticks = g_gpNow.fitMiss = 0;
	if (g_gpTickNow.ms > g_gpTickAll.ms) g_gpTickAll = g_gpTickNow;
	if (g_gpCtlNow.ms > g_gpCtlAll.ms) g_gpCtlAll = g_gpCtlNow;
	g_gpTickNow = GpWorst(); g_gpCtlNow = GpCtl();
}

static double glass_ms(void)
{
	static LARGE_INTEGER f{};
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	LARGE_INTEGER t; QueryPerformanceCounter(&t);
	return double(t.QuadPart) * 1000.0 / double(f.QuadPart);
}
static std::map<std::string, int> g_glassStock;

static void glass_geo(HWND dlg, GGeo &g)
{
	GetWindowRect(dlg, &g.win);
	POINT c0{0, 0}; ClientToScreen(dlg, &c0);
	RECT cr; GetClientRect(dlg, &cr);
	g.cli = RECT{c0.x, c0.y, c0.x + cr.right, c0.y + cr.bottom};
	g.org = POINT{g.win.left - GLASS_GUTTER, g.win.top - GLASS_GUTTER};
	g.W = g.win.right - g.win.left + 2 * GLASS_GUTTER;
	g.H = g.win.bottom - g.win.top + 2 * GLASS_GUTTER;
}

static std::string box_style(const RECT &r, LONG ox, LONG oy)
{
	return sfmt("left:%lddp;top:%lddp;width:%lddp;height:%lddp;", r.left - ox, r.top - oy, r.right - r.left, r.bottom - r.top);
}

static bool glass_note(Glass &g, HWND c)
{
	auto it = g.note.find(c);
	if (it != g.note.end()) return it->second;
	GPart gp(GP_NOTE);
	bool note = false;
	HDC dc = CreateCompatibleDC(NULL);
	if (dc) {
		const COLORREF def = GetSysColor(COLOR_WINDOWTEXT);
		SetTextColor(dc, def);
		SendMessageW(GetParent(c), WM_CTLCOLORSTATIC, (WPARAM)dc, (LPARAM)c);
		const COLORREF t = GetTextColor(dc);
		note = t != def && t != GetSysColor(COLOR_BTNTEXT);
		DeleteDC(dc);
	}
	g.note[c] = note;
	return note;
}

static HDC g_fitDC = NULL;
static std::map<int, HFONT> g_fitFonts;
static std::map<std::string, float> g_fitCache;

static std::string plain_text(const std::string &t, bool prefix)
{
	if (!prefix) return t;
	std::string o;
	for (size_t i = 0; i < t.size(); i++) {
		if (t[i] == '&') { if (i + 1 < t.size() && t[i + 1] == '&') { o += '&'; i++; } continue; }
		o += t[i];
	}
	return o;
}

static float glass_fit(const std::string &text, int w, int h, float font, bool bold, bool wrap)
{
	if (text.empty() || w <= 0) return font;
	GPart gp(GP_FIT);
	const std::string key = sfmt("%d|%d|%.1f|%d|%d|", w, h, font, bold ? 1 : 0, wrap ? 1 : 0) + text;
	auto it = g_fitCache.find(key);
	if (it != g_fitCache.end()) return it->second;
	if (g_timingOn) g_gpNow.fitMiss++;
	if (!g_fitDC) g_fitDC = CreateCompatibleDC(NULL);
	const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), NULL, 0);
	std::wstring wt((size_t)std::max(n, 0), L'\0');
	if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &wt[0], n);
	const int top = (int)(font + 0.5f), low = std::max(6, (int)(font * 0.7f + 0.5f));
	float fit = font;
	for (int px = top; px >= low; px--) {
		HFONT &f = g_fitFonts[px * 2 + (bold ? 1 : 0)];
		if (!f) f = CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
		                        ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
		if (!f || !g_fitDC) break;
		SelectObject(g_fitDC, f);
		TEXTMETRICW tm{}; GetTextMetricsW(g_fitDC, &tm);
		RECT rc{0, 0, w, 0};
		DrawTextW(g_fitDC, wt.c_str(), (int)wt.size(), &rc, DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS | (wrap ? DT_WORDBREAK : DT_SINGLELINE));
		const int lines = wrap && tm.tmHeight > 0 ? std::max(1, (int)((rc.bottom + tm.tmHeight / 2) / tm.tmHeight)) : 1;
		fit = (float)px;
		if (rc.right <= w && (h <= 0 || lines * 1.15f * px <= h + 1)) break;
	}
	if (fit >= top) fit = font;
	if (g_fitCache.size() > 4000) g_fitCache.clear();
	return g_fitCache[key] = fit;
}

static std::string fit_style(const std::string &text, int w, int h, float font, bool bold, bool wrap)
{
	const float f = glass_fit(text, w, h, font, bold, wrap);
	return f < font ? sfmt("font-size:%.1fdp;", f) : std::string();
}

struct GWalk {
	Glass &g; const GGeo &geo;
	std::vector<GEl> tabs, bg, fg;
	std::vector<GPic> &pics;
	bool showAccel, showFocus;
	HWND focus;
	POINT cur;
	float font;
};

static void walk_add(GWalk &w, std::vector<GEl> &to, const std::string &id, const std::string &cls, const RECT &scr, const std::string &inner,
                     const std::string &extra = std::string())
{
	GEl e;
	e.id = id; e.cls = cls; e.inner = inner;
	e.style = box_style(scr, w.geo.cli.left, w.geo.cli.top) + extra;
	e.r = RECT{scr.left - w.geo.org.x, scr.top - w.geo.org.y, scr.right - w.geo.org.x, scr.bottom - w.geo.org.y};
	to.push_back(std::move(e));
}

static void glass_pic(GWalk &w, const RECT &scr, const char *cls, HWND c)
{
	GPic p;
	p.dst = RECT{scr.left - w.geo.org.x, scr.top - w.geo.org.y, scr.right - w.geo.org.x, scr.bottom - w.geo.org.y};
	p.src = RECT{scr.left - w.geo.win.left, scr.top - w.geo.win.top, scr.right - w.geo.win.left, scr.bottom - w.geo.win.top};
	w.pics.push_back(p);
	walk_add(w, w.fg, sfmt("p%X", (unsigned)(UINT_PTR)c), std::string("g-pic") + cls, scr, std::string());
}

static unsigned dialog_bg(Glass &g, HWND d)
{
	auto it = g.bg.find(d);
	if (it != g.bg.end()) return it->second;
	GPart gp(GP_NOTE);
	unsigned bg = ~0u;
	HDC dc = CreateCompatibleDC(NULL);
	if (dc) {
		HBRUSH b = (HBRUSH)SendMessageW(d, WM_CTLCOLORDLG, (WPARAM)dc, (LPARAM)d);
		LOGBRUSH lb{};
		if (b && GetObjectW(b, sizeof(lb), &lb) && lb.lbStyle == BS_SOLID) bg = (unsigned)GetRValue(lb.lbColor) << 16 | (unsigned)GetGValue(lb.lbColor) << 8 | GetBValue(lb.lbColor);
		DeleteDC(dc);
	}
	g.bg[d] = bg;
	return bg;
}

static bool rect_in(const RECT &a, const RECT &b) { return a.left >= b.left && a.top >= b.top && a.right <= b.right && a.bottom <= b.bottom; }

static void glass_own(GWalk &w, HWND parent, std::vector<RECT> &own, const std::vector<RECT> &solid, const std::vector<RECT> &groups)
{
	if (own.empty()) return;
	RECT cli; GetClientRect(parent, &cli); MapWindowPoints(parent, NULL, (POINT *)&cli, 2);
	for (RECT &r : own) if (!IntersectRect(&r, &r, &cli)) SetRectEmpty(&r);
	for (size_t i = 0; i < own.size(); i++) {
		const RECT &r = own[i];
		bool skip = IsRectEmpty(&r) != FALSE;
		for (size_t j = 0; j < own.size() && !skip; j++)
			skip = j != i && rect_in(r, own[j]) && (!EqualRect(&r, &own[j]) || j < i);
		for (size_t j = 0; j < solid.size() && !skip; j++) skip = rect_in(r, solid[j]);
		if (skip) continue;
		GPic p;
		p.dst = RECT{r.left - w.geo.org.x, r.top - w.geo.org.y, r.right - w.geo.org.x, r.bottom - w.geo.org.y};
		p.src = RECT{r.left - w.geo.win.left, r.top - w.geo.win.top, r.right - w.geo.win.left, r.bottom - w.geo.win.top};
		p.own = true; p.bg = dialog_bg(w.g, parent);
		for (RECT h : solid) if (IntersectRect(&h, &h, &r)) { OffsetRect(&h, -w.geo.win.left, -w.geo.win.top); p.holes.push_back(h); }
		for (RECT h : groups) if (!rect_in(r, h) && IntersectRect(&h, &h, &r)) { OffsetRect(&h, -w.geo.win.left, -w.geo.win.top); p.holes.push_back(h); }
		w.pics.push_back(std::move(p));
	}
}

static std::string gp_text(HWND c) { GPart gp(GP_TEXT); return glass_wtext(c); }

static void ctl_scroll(GWalk &w, HWND c, LONG style, const std::string &id);
static void ctl_track(GWalk &w, HWND c, LONG style, const std::string &id, const std::string &st);
static void ctl_combo(GWalk &w, HWND c, LONG style, const RECT &r, const std::string &id, std::string st);
static void ctl_release(HWND dlg);

static void glass_walk(GWalk &w, HWND parent, int depth)
{
	std::vector<RECT> own, solid, groups;
	HWND top = GetWindow(parent, GW_CHILD);
	for (HWND c = top ? GetWindow(top, GW_HWNDLAST) : NULL; c; c = GetWindow(c, GW_HWNDPREV)) {
		RECT r{}; std::string rc; LONG s = 0; GK k = GK_PIC; bool enabled = true;
		{
			GPart gp(GP_LOOK);
			const bool vis = IsWindowVisible(c) != FALSE;
			GetWindowRect(c, &r);
			if (r.right <= r.left || r.bottom <= r.top) continue;
			rc = real_class(c);
			if (!vis && _stricmp(rc.c_str(), "Static")) continue;
			s = (LONG)GetWindowLongPtrA(c, GWL_STYLE);
			k = glass_kind(rc, s);
			if (!vis) { if (k == GK_FRAME || k == GK_PIC) own.push_back(r); continue; }
			enabled = IsWindowEnabled(c) != FALSE;
			if (k == GK_FRAME) {
				RECT in; GetClientRect(c, &in); MapWindowPoints(c, NULL, (POINT *)&in, 2);
				const int line = (s & SS_TYPEMASK) == SS_ETCHEDFRAME ? 2 : 1;
				InflateRect(&in, -line, -line);
				if (in.right > in.left && in.bottom > in.top) own.push_back(in);
			} else (k == GK_GROUP ? groups : solid).push_back(r);
		}
		GpCtlScope cs(c, k, rc);
		const std::string id = sfmt("w%X", (unsigned)(UINT_PTR)c);
		std::string st;
		if (!enabled) st += " disabled";
		if (w.g.hover == c && (k == GK_BUTTON || k == GK_CHECK || k == GK_RADIO || k == GK_EDIT)) st += " hover";
		if (w.focus == c && w.showFocus && k != GK_TABS) st += " focus";
		switch (k) {
		case GK_BUTTON: case GK_CHECK: case GK_RADIO: {
			LRESULT bs = 0, chk = 0;
			{ GPart gp(GP_STATE); bs = SendMessageW(c, BM_GETSTATE, 0, 0); chk = SendMessageW(c, BM_GETCHECK, 0, 0); }
			if (bs & BST_PUSHED) st += " pressed";
			if (k != GK_BUTTON || (s & BS_PUSHLIKE)) st += chk == BST_CHECKED ? " on" : chk == BST_INDETERMINATE ? " mixed" : "";
			const std::string raw = gp_text(c), t = glass_rml_text(raw, true, w.showAccel), pt = plain_text(raw, true);
			const LONG rw = r.right - r.left, rh = r.bottom - r.top;
			if (k == GK_BUTTON)
				walk_add(w, w.fg, id, std::string("g-btn") + ((s & 0xF) == BS_DEFPUSHBUTTON ? " primary" : "") + st, r, "<span>" + t + "</span>",
				         fit_style(pt, rw - 12, rh, w.font, true, false));
			else
				walk_add(w, w.fg, id, (k == GK_CHECK ? "g-check" : "g-radio") + st, r,
				         "<div class=\"g-box\"><div class=\"g-dot\"></div></div><div class=\"g-label\">" + t + "</div>",
				         fit_style(pt, rw - 18, rh, w.font, false, (s & BS_MULTILINE) != 0));
			break;
		}
		case GK_GROUP: {
			const std::string raw = gp_text(c), t = glass_rml_text(raw, true, w.showAccel);
			walk_add(w, w.bg, id, "g-group" + st, r, "<div class=\"g-gframe\"></div>" + (t.empty() ? std::string() : "<div class=\"g-legend\">" + t + "</div>"),
			         fit_style(plain_text(raw, true), r.right - r.left - 30, 0, w.font, true, false));
			break;
		}
		case GK_TEXT: {
			const std::string raw = gp_text(c);
			if (raw.empty()) break;
			const int a = s & SS_TYPEMASK;
			std::string cls = a == SS_CENTER ? " center" : a == SS_RIGHT ? " right" : "";
			const bool nowrap = a == SS_SIMPLE || a == SS_LEFTNOWORDWRAP || (s & (SS_ENDELLIPSIS | SS_PATHELLIPSIS | SS_WORDELLIPSIS));
			const bool note = glass_note(w.g, c);
			if (nowrap) cls += " nowrap";
			if (note) cls += " note";
			walk_add(w, w.fg, id, "g-text" + cls + st, r, glass_rml_text(raw, !(s & SS_NOPREFIX), w.showAccel),
			         fit_style(plain_text(raw, !(s & SS_NOPREFIX)), r.right - r.left, r.bottom - r.top, w.font, note, !nowrap));
			break;
		}
		case GK_FRAME: walk_add(w, w.fg, id, "g-frame" + st, r, std::string()); break;
		case GK_RULE:  walk_add(w, w.fg, id, "g-rule" + st, r, std::string()); break;
		case GK_EDIT: {
			if (s & ES_READONLY) st += " readonly";
			walk_add(w, w.fg, id, "g-edit" + st, r, std::string());
			RECT cr;
			{ GPart gp(GP_EDIT); GetClientRect(c, &cr); MapWindowPoints(c, NULL, (POINT *)&cr, 2); }
			if (cr.right > cr.left && cr.bottom > cr.top) glass_pic(w, cr, " g-edit-text", c);
			break;
		}
		case GK_TABS: {
			GPart gp(GP_TABS);
			const int n = (int)SendMessageW(c, TCM_GETITEMCOUNT, 0, 0), sel = (int)SendMessageW(c, TCM_GETCURSEL, 0, 0);
			int hot = -1;
			if (w.g.hover == c) {
				TCHITTESTINFO hi{}; hi.pt = w.cur; ScreenToClient(c, &hi.pt);
				hot = (int)SendMessageW(c, TCM_HITTEST, 0, (LPARAM)&hi);
			}
			RECT disp; GetClientRect(c, &disp); SendMessageW(c, TCM_ADJUSTRECT, FALSE, (LPARAM)&disp); MapWindowPoints(c, NULL, (POINT *)&disp, 2);
			walk_add(w, w.tabs, id, "g-tabpanel" + st, disp, std::string());
			for (int i = 0; i < n && i < 64; i++) {
				RECT ir{}; if (!SendMessageW(c, TCM_GETITEMRECT, (WPARAM)i, (LPARAM)&ir)) continue;
				MapWindowPoints(c, NULL, (POINT *)&ir, 2);
				wchar_t tb[256] = L""; TCITEMW ti{}; ti.mask = TCIF_TEXT; ti.pszText = tb; ti.cchTextMax = 256;
				SendMessageW(c, TCM_GETITEMW, (WPARAM)i, (LPARAM)&ti);
				std::string tc = i == sel ? " sel" : "";
				if (i == hot) tc += " hover";
				if (i == sel && w.focus == c && w.showFocus) tc += " focus";
				const std::string raw = utf8_of(tb, (int)wcslen(tb));
				walk_add(w, w.tabs, sfmt("%s-%d", id.c_str(), i), "g-tab" + tc + st, ir, "<span>" + glass_rml_text(raw, true, w.showAccel) + "</span>",
				         fit_style(plain_text(raw, true), ir.right - ir.left - 6, 0, w.font, true, false));
			}
			break;
		}
		case GK_PAGE: if (depth < 6) glass_walk(w, c, depth + 1); break;
		case GK_SCROLL: { GPart gp(GP_PARTS); ctl_scroll(w, c, s, id); break; }
		case GK_TRACK:  { GPart gp(GP_PARTS); ctl_track(w, c, s, id, st); break; }
		case GK_COMBO:  { GPart gp(GP_PARTS); ctl_combo(w, c, s, r, id, st); break; }
		case GK_PIC: {
			if (_stricmp(rc.c_str(), "Static") && _stricmp(rc.c_str(), "Button") && w.g.picClasses[rc]++ == 0)
				logf("[glass] '%s': controls of class '%s' are shown as they draw themselves (no skin element for them yet)", w.g.title.c_str(), rc.c_str());
			glass_pic(w, r, "", c);
			break;
		}
		}
	}
	glass_own(w, parent, own, solid, groups);
}

static void glass_build(Glass &g, const GGeo &geo, GBuild &b)
{
	GPart gpBuild(GP_BUILD);
	const HWND d = g.dlg;
	GPart gpHover(GP_HOVER);
	const LRESULT ui = SendMessageW(d, WM_QUERYUISTATE, 0, 0);
	POINT cur{-100000, -100000}; GetCursorPos(&cur);
	const bool inWin = PtInRect(&geo.win, cur) != 0;
	HWND hv = inWin ? WindowFromPoint(cur) : NULL;
	g.hover = (hv && hv != d && GetAncestor(hv, GA_ROOT) == d) ? hv : NULL;
	const HWND focus = GetFocus();
	gpHover.end();

	float font = 11.f;
	{
		GPart gp(GP_FONT);
		HFONT f = (HFONT)SendMessageW(d, WM_GETFONT, 0, 0);
		LOGFONTW lf{};
		if (f && GetObjectW(f, sizeof(lf), &lf) && lf.lfHeight) font = lf.lfHeight < 0 ? (float)-lf.lfHeight : lf.lfHeight * 0.8f;
	}
	GWalk w{g, geo, {}, {}, {}, b.pics, !(ui & UISF_HIDEACCEL), !(ui & UISF_HIDEFOCUS), focus, cur, font};
	glass_walk(w, d, 0);
	b.kids = std::move(w.tabs);
	for (GEl &e : w.bg) b.kids.push_back(std::move(e));
	for (GEl &e : w.fg) b.kids.push_back(std::move(e));
	const LONG style = (LONG)GetWindowLongPtrA(d, GWL_STYLE);
	const RECT &win = geo.win, &cli = geo.cli;
	b.head = skin_head(g.skin);
	b.head += sfmt("<body style=\"width:%ddp;height:%ddp;font-size:%.1fdp;\">", geo.W, geo.H, font);
	GPart gpBar(GP_BAR);
	b.dlgCls = std::string("dialog g-dialog") + (GetActiveWindow() == d ? "" : " inactive");
	b.dlgStyle = sfmt("left:%ddp;top:%ddp;width:%lddp;height:%lddp;", GLASS_GUTTER, GLASS_GUTTER, win.right - win.left, win.bottom - win.top);
	b.hasTb = b.hasCl = false;
	if ((style & WS_CAPTION) == WS_CAPTION && cli.top > win.top) {
		b.hasTb = true;
		b.tb.id = "g-tb"; b.tb.cls = "g-titlebar";
		b.tb.style = sfmt("height:%lddp;", cli.top - win.top) + fit_style(g.title, win.right - win.left - 2 * (cli.top - win.top) - 40, 0, font, true, false);
		b.tb.inner = "<div class=\"g-title\">" + glass_rml_text(g.title, false, false) + "</div>";
		b.tb.r = RECT{win.left - geo.org.x, win.top - geo.org.y, win.right - geo.org.x, cli.top - geo.org.y};
		TITLEBARINFOEX ti{}; ti.cbSize = sizeof(ti);
		SendMessageW(d, WM_GETTITLEBARINFOEX, 0, (LPARAM)&ti);
		RECT cb = ti.rgrect[5];
		if (!(ti.rgstate[5] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) && cb.right > cb.left && cb.bottom > cb.top &&
		    cb.left >= win.left && cb.right <= win.right && cb.top >= win.top && (cb.top + cb.bottom) / 2 < cli.top) {
			cb.bottom = std::min(cb.bottom, cli.top);
			const bool hot = PtInRect(&cb, cur) != 0 && (!hv || hv == d);
			b.hasCl = true;
			b.cl.id = "g-cl";
			b.cl.cls = std::string("g-close") + (hot ? " hover" : "") + ((ti.rgstate[5] & STATE_SYSTEM_UNAVAILABLE) ? " disabled" : "");
			const LONG side = std::max(8L, std::min(cb.right - cb.left, cb.bottom - cb.top) - 2), cx = (cb.left + cb.right) / 2, cy = (cb.top + cb.bottom) / 2;
			const RECT sq{cx - side / 2, cy - side / 2, cx - side / 2 + side, cy - side / 2 + side};
			b.cl.style = box_style(sq, win.left, win.top) + sfmt("font-size:%.1fdp;", side * 0.6f);
			b.cl.inner = "<span>&#x2716;</span>";
			b.cl.r = RECT{cb.left - geo.org.x, cb.top - geo.org.y, cb.right - geo.org.x, cb.bottom - geo.org.y};
		}
	}
	if (!b.hasCl && !g.noCloseLogged && (style & (WS_CAPTION | WS_SYSMENU)) == (WS_CAPTION | WS_SYSMENU)) {
		g.noCloseLogged = true;
		TITLEBARINFOEX ti{}; ti.cbSize = sizeof(ti);
		SendMessageW(d, WM_GETTITLEBARINFOEX, 0, (LPARAM)&ti);
		const RECT cb = ti.rgrect[5];
		logf("[glass] '%s': no close box drawn: button 5 state 0x%lX at %ld,%ld..%ld,%ld; window %ld,%ld..%ld,%ld, caption bottom %ld",
		     g.title.c_str(), ti.rgstate[5], cb.left, cb.top, cb.right, cb.bottom, win.left, win.top, win.right, win.bottom, cli.top);
	}
	gpBar.end();
	b.cliOpen = sfmt("<div id=\"g-cli\" class=\"g-client\" style=\"%s\">", box_style(cli, win.left, win.top).c_str());
	b.frame = b.head + b.dlgStyle + (b.hasTb ? "|tb" : "") + (b.hasCl ? "|cl" : "") + b.cliOpen;
}

static std::string glass_rml(const GBuild &b)
{
	std::string o = b.head + "<div id=\"g-dlg\" class=\"" + b.dlgCls + "\" style=\"" + b.dlgStyle + "\">";
	if (b.hasTb) o += gel_rml(b.tb);
	if (b.hasCl) o += gel_rml(b.cl);
	o += b.cliOpen;
	for (const GEl &e : b.kids) o += gel_rml(e);
	return o + "</div><div class=\"g-outline\"></div></div></body></rml>";
}

static void rect_add(RECT &u, const RECT &r)
{
	if (r.right <= r.left || r.bottom <= r.top) return;
	if (u.right <= u.left || u.bottom <= u.top) { u = r; return; }
	UnionRect(&u, &u, &r);
}

static bool glass_apply(Glass &g, const GBuild &b, std::vector<RECT> &dmg)
{
	if (!g.doc || b.frame != g.cur.frame) return false;
	g.why.clear();
	auto upd = [&](const GEl &o, const GEl &n) -> bool {
		if (o.cls == n.cls && o.style == n.style && o.inner == n.inner) return true;
		Rml::Element *e = g.doc->GetElementById(n.id);
		if (!e) return false;
		if (g.why.size() < 300) g.why += " " + n.id + (o.cls != n.cls ? " class '" + o.cls + "'->'" + n.cls + "'" : "") + (o.style != n.style ? " style" : "") + (o.inner != n.inner ? " text" : "");
		if (o.style != n.style) e->SetAttribute("style", n.style);
		if (o.cls != n.cls) e->SetClassNames(n.cls);
		if (o.inner != n.inner) e->SetInnerRML(n.inner);
		RECT u = o.r; rect_add(u, n.r); dmg.push_back(u);
		return true;
	};
	if (b.dlgCls != g.cur.dlgCls) {
		Rml::Element *e = g.doc->GetElementById("g-dlg");
		if (!e) return false;
		e->SetClassNames(b.dlgCls);
		dmg.push_back(b.hasTb ? b.tb.r : RECT{0, 0, g.W, g.H});
		g.why += " dialog '" + g.cur.dlgCls + "'->'" + b.dlgCls + "'";
	}
	if (b.hasTb && !upd(g.cur.tb, b.tb)) return false;
	if (b.hasCl && !upd(g.cur.cl, b.cl)) return false;
	bool same = b.kids.size() == g.cur.kids.size();
	for (size_t i = 0; same && i < b.kids.size(); i++) same = b.kids[i].id == g.cur.kids[i].id;
	if (same) {
		for (size_t i = 0; i < b.kids.size(); i++) if (!upd(g.cur.kids[i], b.kids[i])) return false;
		return true;
	}
	Rml::Element *cli = g.doc->GetElementById("g-cli");
	if (!cli) return false;
	std::string inner;
	for (const GEl &e : b.kids) inner += gel_rml(e);
	cli->SetInnerRML(inner);
	g.why += sfmt(" controls %u->%u", (unsigned)g.cur.kids.size(), (unsigned)b.kids.size());
	RECT u{0, 0, 0, 0};
	for (const GEl &e : g.cur.kids) rect_add(u, e.r);
	for (const GEl &e : b.kids) rect_add(u, e.r);
	dmg.push_back(u);
	return true;
}

static bool glass_dib(HDC &dc, HBITMAP &bmp, unsigned *&px, int &cw, int &ch, int w, int h)
{
	if (px && cw == w && ch == h) return true;
	if (bmp) { DeleteObject(bmp); bmp = NULL; px = NULL; }
	if (!dc) dc = CreateCompatibleDC(NULL);
	BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
	bmp = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0) : NULL;
	if (!bmp || !px) { logf("[glass] CreateDIBSection %dx%d failed (%lu)", w, h, GetLastError()); px = NULL; cw = ch = 0; return false; }
	SelectObject(dc, bmp); cw = w; ch = h;
	return true;
}

static void rml_frame(Rml::Context *ctx, int w, int h, std::vector<unsigned> &dst, const void *owner, const std::vector<RECT> *dmg = NULL)
{
	const int CW = w * SS, CH = h * SS;
	if (!g_rr) g_rr = new SoftRender(CW, CH);
	else if (g_rr->Base().w != CW || g_rr->Base().h != CH) { g_rr->Resize(CW, CH); dmg = NULL; }
	if (!owner || g_rrLast != owner || dst.size() != (size_t)w * h) dmg = NULL;
	const RECT all{0, 0, w, h};
	std::vector<RECT> rs;
	if (dmg) { for (RECT d : *dmg) if (IntersectRect(&d, &d, &all)) rs.push_back(d); if (rs.empty()) return; }
	else rs.push_back(all);
	{ Prof::T _t("update"); ctx->Update(); }
	for (const RECT &d : rs) {
		const Rml::Rectanglei dr = Rml::Rectanglei::FromCorners({(int)d.left * SS, (int)d.top * SS}, {(int)d.right * SS, (int)d.bottom * SS});
		g_rr->SetDamage(dmg ? &dr : nullptr);
		{ Prof::T _t("clear"); g_rr->Clear(); }
		{ Prof::T _t("render"); ctx->Render(); }
	}
	g_rr->SetDamage(nullptr);
	g_rrLast = owner;
	Prof::T _t("downsample");
	const Image &src = g_rr->Base();
	dst.resize((size_t)w * h);
	for (const RECT &d : rs)
		for (LONG y = d.top; y < d.bottom; y++) for (LONG x = d.left; x < d.right; x++) {
			unsigned r = 0, gg = 0, b = 0, a = 0;
			for (int j = 0; j < SS; j++) { const Px *p = &src.p[(size_t)(y * SS + j) * src.w + x * SS]; for (int i = 0; i < SS; i++) { r += p[i].r; gg += p[i].g; b += p[i].b; a += p[i].a; } }
			const unsigned n = SS * SS;
			dst[(size_t)y * w + x] = ((a / n) << 24) | ((r / n) << 16) | ((gg / n) << 8) | (b / n);
		}
}

static std::string dmg_text(const std::vector<RECT> &d)
{
	std::string t = sfmt("damage %u rect(s):", (unsigned)d.size());
	for (size_t i = 0; i < d.size() && i < 4; i++) t += sfmt(" %ldx%ld at %ld,%ld", d[i].right - d[i].left, d[i].bottom - d[i].top, d[i].left, d[i].top);
	return t;
}

static bool glass_render(Glass &g, bool reload, const std::vector<RECT> *dmg)
{
	if (!rml_up()) return false;
	LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
	const Rml::Vector2i dim(g.W * SS, g.H * SS);
	if (!g.ctx) {
		if (!g_rr) g_rr = new SoftRender(dim.x, dim.y);
		g.ctx = Rml::CreateContext(g.name, dim, g_rr);
		if (!g.ctx) { logf("[glass] CreateContext failed"); return false; }
		g.ctx->SetDensityIndependentPixelRatio((float)SS);
	} else if (g.ctx->GetDimensions() != dim) g.ctx->SetDimensions(dim);
	Prof::Reset();
	if (reload || !g.doc) {
		if (g.doc) { g.doc->Close(); g.doc = NULL; g.ctx->Update(); }
		g.doc = g.ctx->LoadDocumentFromMemory(glass_rml(g.cur), "glass.rml");
		if (!g.doc) { logf("[glass] '%s': the RML did not load (skin '%s')", g.title.c_str(), g.skin.c_str()); return false; }
		g.doc->Show();
		dmg = NULL;
		g.loads++;
	}
	LARGE_INTEGER l; QueryPerformanceCounter(&l);
	rml_frame(g.ctx, g.W, g.H, g.base, &g, dmg);
	QueryPerformanceCounter(&b);
	const double ms = double(b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart;
	g.renders++; g.renderMs += ms;
	if (dmg) g.partial++;
	if (flag_file("_DumpGlass")) {
		std::string t;
		for (int i = 0; i < Prof::cnt(); i++) if (Prof::tab()[i].calls) t += sfmt(" %s %.1f/%ld", Prof::tab()[i].n, Prof::tab()[i].ms, Prof::tab()[i].calls);
		logf("[glass] prof #%u: %.1f ms, %s (%s); load %.1f ms;%s", g.renders, ms,
		     reload ? "document loaded" : dmg ? dmg_text(*dmg).c_str() : "all of it",
		     reload ? "" : g.why.c_str(), double(l.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart, t.c_str());
	}
	if (g.renders == 1 || g.renders == 20 || g.renders == 200)
		logf("[glass] '%s': render #%u, %.1f ms (%.1f avg, %u of them partial), %dx%d px, skin '%s'", g.title.c_str(), g.renders, ms, g.renderMs / g.renders,
		     g.partial, g.W, g.H, g.skin.c_str());
	return true;
}

enum : unsigned { KEY_253 = 0xFF00FF };
static void key_cut(unsigned *px, LONG w, LONG h)
{
	static const int nb[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
	const size_t n = (size_t)w * h;
	size_t i = 0;
	while (i < n && (px[i] & 0xFFFFFFu) != KEY_253) i++;
	if (i == n) return;
	auto at = [&](LONG x, LONG y) -> unsigned { return x >= 0 && y >= 0 && x < w && y < h ? px[(size_t)y * w + x] : 0u; };
	auto rim = [&](LONG x, LONG y) {
		const unsigned v = at(x, y);
		if ((v & 0xFF00u) || !(v & 0xFF0000u) || !(v & 0xFFu) || (v & 0xFFFFFFu) == KEY_253) return false;
		for (const auto &d : nb) if ((at(x + d[0], y + d[1]) & 0xFFFFFFu) == KEY_253) return true;
		return false;
	};
	std::vector<std::pair<size_t, unsigned>> fix;
	for (LONG y = 0; y < h; y++) for (LONG x = 0; x < w; x++) {
		if (!rim(x, y)) continue;
		unsigned own = 0;
		for (const auto &d : nb) {
			const unsigned v = at(x + d[0], y + d[1]);
			if (v && (v & 0xFFFFFFu) != KEY_253 && !rim(x + d[0], y + d[1])) { own = v; break; }
		}
		fix.push_back({(size_t)y * w + x, own});
	}
	for (const auto &f : fix) px[f.first] = f.second;
	for (; i < n; i++) if ((px[i] & 0xFFFFFFu) == KEY_253) px[i] = 0;
}

static void own_cut(Glass &g, const GPic &p, unsigned *px)
{
	const LONG w = p.src.right - p.src.left, h = p.src.bottom - p.src.top;
	for (const RECT &o : p.holes) for (LONG y = o.top; y < o.bottom; y++) memset(px + (size_t)(y - p.src.top) * w + (o.left - p.src.left), 0, (size_t)(o.right - o.left) * 4);
	RECT b{w, h, 0, 0};
	for (LONG y = 0; y < h; y++) for (LONG x = 0; x < w; x++) {
		const unsigned v = px[(size_t)y * w + x];
		if (!v || (v & 0xFFFFFFu) == p.bg) continue;
		b.left = std::min(b.left, x); b.right = std::max(b.right, x + 1); b.top = std::min(b.top, y); b.bottom = std::max(b.bottom, y + 1);
	}
	const bool any = b.right > b.left;
	for (LONG y = 0; y < h; y++) for (LONG x = 0; x < w; x++)
		if (!any || y < b.top || y >= b.bottom || x < b.left || x >= b.right) px[(size_t)y * w + x] = 0;
	if (any) key_cut(px, w, h);
	if (any && !g.ownLogged) {
		g.ownLogged = true;
		logf("[glass] '%s': shows a picture the dialog paints itself, %ldx%ld px in a place of %ldx%ld", g.title.c_str(), b.right - b.left, b.bottom - b.top, w, h);
	}
}

static bool glass_capture(Glass &g)
{
	if (g.pics.empty()) { const bool had = !g.picPx.empty(); g.picPx.clear(); return had; }
	RECT wr; GetWindowRect(g.dlg, &wr);
	const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
	if (ww <= 0 || wh <= 0 || !glass_dib(g.capDC, g.capBmp, g.capBits, g.capW, g.capH, ww, wh)) return false;
	HDC wdc = GetWindowDC(g.dlg);
	if (!wdc) return false;
	for (const GPic &p : g.pics) {
		RECT s = p.src; RECT all{0, 0, ww, wh};
		if (IntersectRect(&s, &s, &all)) BitBlt(g.capDC, s.left, s.top, s.right - s.left, s.bottom - s.top, wdc, s.left, s.top, SRCCOPY);
	}
	ReleaseDC(g.dlg, wdc);
	GdiFlush();
	std::vector<unsigned> px;
	for (const GPic &p : g.pics) {
		const size_t first = px.size();
		for (LONG y = p.src.top; y < p.src.bottom; y++) for (LONG x = p.src.left; x < p.src.right; x++)
			px.push_back((x >= 0 && y >= 0 && x < ww && y < wh) ? (g.capBits[(size_t)y * ww + x] | 0xFF000000u) : 0u);
		if (p.own && px.size() > first) own_cut(g, p, &px[first]);
	}
	const bool changed = px != g.picPx;
	g.picPx.swap(px);
	return changed;
}

static bool png_write(const std::string &path, const unsigned *bits, int w, int h)
{
	std::vector<unsigned> px((size_t)w * h);
	for (size_t i = 0; i < px.size(); i++) {
		unsigned s = bits[i], al = s >> 24, inv = 255 - al;
		unsigned r = ((s >> 16) & 255) + inv, g = ((s >> 8) & 255) + inv, b = (s & 255) + inv;
		px[i] = 0xFF000000u | (std::min(r, 255u) << 16) | (std::min(g, 255u) << 8) | std::min(b, 255u);
	}
	std::wstring wp(path.begin(), path.end());
	IWICImagingFactory *f = wic_factory(); if (!f) return false;
	IWICStream *st = NULL; IWICBitmapEncoder *enc = NULL; IWICBitmapFrameEncode *fr = NULL; bool ok = false;
	if (SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(wp.c_str(), GENERIC_WRITE)) &&
	    SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, NULL, &enc)) && SUCCEEDED(enc->Initialize(st, WICBitmapEncoderNoCache)) &&
	    SUCCEEDED(enc->CreateNewFrame(&fr, NULL)) && SUCCEEDED(fr->Initialize(NULL)) && SUCCEEDED(fr->SetSize(w, h))) {
		WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
		ok = SUCCEEDED(fr->SetPixelFormat(&fmt)) && IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA) &&
		     SUCCEEDED(fr->WritePixels(h, w * 4, (UINT)(px.size() * 4), (BYTE *)px.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
	}
	if (fr) fr->Release(); if (enc) enc->Release(); if (st) st->Release(); f->Release();
	return ok;
}

static void glass_present(Glass &g)
{
	if (!glass_dib(g.memDC, g.dib, g.bits, g.dibW, g.dibH, g.W, g.H)) return;
	if (g.base.size() == (size_t)g.W * g.H) memcpy(g.bits, g.base.data(), g.base.size() * 4);
	else memset(g.bits, 0, (size_t)g.W * g.H * 4);
	size_t k = 0;
	for (const GPic &p : g.pics) {
		const LONG pw = p.src.right - p.src.left, ph = p.src.bottom - p.src.top;
		for (LONG y = 0; y < ph; y++) for (LONG x = 0; x < pw; x++, k++) {
			const LONG dx = p.dst.left + x, dy = p.dst.top + y;
			if (k < g.picPx.size() && g.picPx[k] && dx >= 0 && dy >= 0 && dx < g.W && dy < g.H) g.bits[(size_t)dy * g.W + dx] = g.picPx[k];
		}
	}
	SIZE size{g.W, g.H}; POINT src0{0, 0}, at = g.org;
	BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	if (!UpdateLayeredWindow(g.ov, NULL, &at, &size, g.memDC, &src0, 0, &bf, ULW_ALPHA) && g.presents < 3)
		logf("[glass] UpdateLayeredWindow failed (%lu)", GetLastError());
	g.presents++;
	if (flag_file("_DumpGlass")) {
		const std::string dir = std::string(g_gameDir) + "\\";
		png_write(dir + "SkinzGlass.png", g.bits, g.W, g.H);
		HANDLE fh = CreateFileA((dir + "SkinzGlass.rml").c_str(), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
		const std::string rml = glass_rml(g.cur);
		if (fh != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(fh, rml.data(), (DWORD)rml.size(), &wr, NULL); CloseHandle(fh); }
		for (const GPic &p : g.pics)
			logf(p.own ? "[glass] painted at %ld %ld %ld %ld" : "[glass] pic at %ld %ld %ld %ld", p.dst.left, p.dst.top, p.dst.right - p.dst.left, p.dst.bottom - p.dst.top);
		float worst = 0; std::string worstId; int n = 0;
		for (const GEl &e : g.cur.kids) {
			Rml::Element *el = g.doc ? g.doc->GetElementById(e.id) : NULL;
			if (!el) continue;
			const Rml::Vector2f at = el->GetAbsoluteOffset(Rml::BoxArea::Border), sz = el->GetBox().GetSize(Rml::BoxArea::Border);
			const float d = std::max({std::fabs(at.x / SS - e.r.left), std::fabs(at.y / SS - e.r.top),
			                          std::fabs((at.x + sz.x) / SS - e.r.right), std::fabs((at.y + sz.y) / SS - e.r.bottom)});
			n++;
			if (d > worst) { worst = d; worstId = e.id; }
		}
		logf("[glass] align: %d elements, worst %.2f px off (%s)", n, worst, worstId.empty() ? "-" : worstId.c_str());
	}
}

static bool glass_tick(Glass &g)
{
	GPart gpTick(GP_TICK);
	g.ticks++;
	if (!IsWindow(g.dlg)) return true;
	if (!IsWindowVisible(g.dlg) || IsIconic(g.dlg)) {
		if (g.shown) { ShowWindow(g.ov, SW_HIDE); g.shown = false; }
		return true;
	}
	if (g.ticks % GLASS_SKIN_EVERY == 0) {
		GPart gp(GP_SKIN);
		const std::string s = current_skin();
		if (s != g.skin) { logf("[glass] '%s': skin '%s' -> '%s'", g.title.c_str(), g.skin.c_str(), s.c_str()); g.skin = s; }
	}
	if (g.ticks % GLASS_NOTE_EVERY == 0) { g.note.clear(); g.bg.clear(); }
	double t = glass_ms();
	GGeo geo;
	{ GPart gp(GP_TITLE); g.title = glass_wtext(g.dlg); glass_geo(g.dlg, geo); }
	GBuild nb; glass_build(g, geo, nb);
	{ const double n = glass_ms(); g.tBuild += n - t; t = n; }
	const bool sized = geo.W != g.W || geo.H != g.H, moved = geo.org.x != g.org.x || geo.org.y != g.org.y;
	g.W = geo.W; g.H = geo.H; g.org = geo.org;
	std::vector<RECT> dmg;
	GPart gpApply(GP_APPLY);
	const bool reload = sized || !g.doc || !glass_apply(g, nb, dmg);
	gpApply.end();
	{ const double n = glass_ms(); g.tApply += n - t; t = n; }
	std::vector<GPic> pics; pics.swap(nb.pics);
	g.cur = std::move(nb);
	const bool redo = reload || !dmg.empty();
	if (redo) {
		for (RECT &r : dmg) InflateRect(&r, GLASS_DMG_MARGIN, GLASS_DMG_MARGIN);
		for (bool again = true; again;) {
			again = false;
			for (size_t i = 0; i < dmg.size() && !again; i++)
				for (size_t j = i + 1; j < dmg.size() && !again; j++) {
					RECT x;
					if (IntersectRect(&x, &dmg[i], &dmg[j])) { UnionRect(&dmg[i], &dmg[i], &dmg[j]); dmg.erase(dmg.begin() + j); again = true; }
				}
		}
		if (dmg.size() > 6) { RECT u = dmg[0]; for (const RECT &r : dmg) UnionRect(&u, &u, &r); dmg.assign(1, u); }
		double area = 0;
		for (const RECT &r : dmg) area += double(r.right - r.left) * double(r.bottom - r.top);
		const bool big = area > 0.6 * g.W * g.H;
		GPart gp(GP_RENDER);
		if (!glass_render(g, reload, reload || big ? NULL : &dmg)) return false;
	}
	bool picsMoved = pics.size() != g.pics.size();
	for (size_t i = 0; !picsMoved && i < pics.size(); i++)
		picsMoved = !EqualRect(&pics[i].dst, &g.pics[i].dst) || !EqualRect(&pics[i].src, &g.pics[i].src);
	g.pics.swap(pics);
	t = glass_ms();
	const bool capture = redo || picsMoved || g.ticks % GLASS_PIC_EVERY == 0;
	GPart gpCap(GP_CAPTURE);
	const bool copied = capture && glass_capture(g);
	gpCap.end();
	if (capture) { const double n = glass_ms(); g.tCap += n - t; g.nCap++; t = n; }
	if (redo || picsMoved || copied || moved || !g.shown) { GPart gp(GP_PRESENT); glass_present(g); g.tPres += glass_ms() - t; g.nPres++; }
	if (!g.shown) {
		ShowWindow(g.ov, SW_SHOWNOACTIVATE); g.shown = true;
		if (g.presents == 1) logf("[glass] '%s': skin on screen %.0f ms after the dialog showed", g.title.c_str(), glass_ms() - g.born);
	}
	return true;
}

static int glass_filter(EXCEPTION_POINTERS *ep)
{
	void *addr = ep->ExceptionRecord->ExceptionAddress;
	MEMORY_BASIC_INFORMATION mbi{}; char mod[MAX_PATH] = "?";
	if (VirtualQuery(addr, &mbi, sizeof(mbi)) && mbi.AllocationBase) GetModuleFileNameA((HMODULE)mbi.AllocationBase, mod, sizeof(mod));
	const char *base = strrchr(mod, '\\'); base = base ? base + 1 : mod;
	logf("[glass] EXCEPTION 0x%08X at 0x%08X = %s+0x%X", ep->ExceptionRecord->ExceptionCode, (unsigned)(UINT_PTR)addr, base,
	     (unsigned)((UINT_PTR)addr - (UINT_PTR)mbi.AllocationBase));
	return EXCEPTION_EXECUTE_HANDLER;
}

static bool glass_tick_guarded(Glass *g)
{
	bool ok = false;
	const unsigned r0 = g->renders;
	const double t0 = glass_ms();
	g_glassBusy = true;
	gp_tick_begin();
	__try { ok = glass_tick(*g); }
	__except (glass_filter(GetExceptionInformation())) { ok = false; }
	gp_tick_end(*g);
	g_glassBusy = false;
	if (ok && g->renders == r0) {
		const double ms = glass_ms() - t0;
		g->idle++; g->idleMs += ms; if (ms > g->idleMax) g->idleMax = ms;
	}
	return ok;
}

static void glass_unlayer(HWND d)
{
	SetLayeredWindowAttributes(d, 0, 255, LWA_ALPHA);
	SetWindowLongPtrA(d, GWL_EXSTYLE, GetWindowLongPtrA(d, GWL_EXSTYLE) & ~(LONG_PTR)WS_EX_LAYERED);
	RedrawWindow(d, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static void glass_free(Glass *g)
{
	ctl_release(g->dlg);
	if (g->ov) KillTimer(g->ov, 1);
	if (g->ctx) { Rml::RemoveContext(g->name); g->ctx = NULL; g->doc = NULL; }
	if (g->dib) DeleteObject(g->dib);
	if (g->memDC) DeleteDC(g->memDC);
	if (g->capBmp) DeleteObject(g->capBmp);
	if (g->capDC) DeleteDC(g->capDC);
	logf("[glass] off '%s' after %u renders (%.1f ms avg; %u partial, %u document loads), %u presents; %u idle ticks, %.2f ms avg, %.1f ms max",
	     g->title.c_str(), g->renders, g->renders ? g->renderMs / g->renders : 0.0, g->partial, g->loads, g->presents,
	     g->idle, g->idle ? g->idleMs / g->idle : 0.0, g->idleMax);
	if (g->ticks) logf("[glass] '%s': per tick: build %.2f ms, apply %.2f ms; capture %.2f ms x %u, present %.2f ms x %u", g->title.c_str(),
	                   g->tBuild / g->ticks, g->tApply / g->ticks, g->nCap ? g->tCap / g->nCap : 0.0, g->nCap, g->nPres ? g->tPres / g->nPres : 0.0, g->nPres);
	if (g_rrLast == g) g_rrLast = NULL;
	g_glass.erase(g->dlg);
	delete g;
}

static std::set<HWND> g_glassRefused;

static std::set<HWND> g_glassPre;
static UINT_PTR g_glassSweep = 0;

static bool glass_pre_ours(HWND d)
{
	if (!g_glassPre.count(d) || !(GetWindowLongPtrA(d, GWL_EXSTYLE) & WS_EX_LAYERED)) return false;
	COLORREF key = 0; BYTE a = 0; DWORD fl = 0;
	return GetLayeredWindowAttributes(d, &key, &a, &fl) && fl == LWA_ALPHA && a == 1;
}

static void glass_fail(Glass *g, const char *why)
{
	logf("[glass] '%s': %s -- the dialog is shown stock from now on", g->title.c_str(), why);
	g_glassRefused.insert(g->dlg);
	if (IsWindow(g->dlg)) glass_unlayer(g->dlg);
	if (g->ov && IsWindow(g->ov)) DestroyWindow(g->ov);
	else glass_free(g);
}

static LRESULT CALLBACK glass_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	SkScope t(SK_GLASS);
	Glass *g = (Glass *)GetWindowLongPtrA(h, GWLP_USERDATA);
	switch (m) {
	case WM_TIMER:
		if (w == 2) KillTimer(h, 2);
		if (g && (w == 1 || w == 2) && !g_glassBusy && !glass_tick_guarded(g)) glass_fail(g, "drawing failed (see above)");
		return 0;
	case WM_NCHITTEST: return HTTRANSPARENT;
	case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
	case WM_DESTROY:
		if (g) { SetWindowLongPtrA(h, GWLP_USERDATA, 0); glass_free(g); }
		return 0;
	}
	return DefWindowProcA(h, m, w, l);
}

static bool has_descendant_class(HWND h, const char *const *names, int depth)
{
	for (HWND c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
		char cls[64] = ""; GetClassNameA(c, cls, sizeof(cls));
		for (const char *const *n = names; *n; n++) if (!_stricmp(cls, *n)) return true;
		if (depth < 8 && has_descendant_class(c, names, depth + 1)) return true;
	}
	return false;
}

static std::string glass_refuse(HWND d)
{
	static const char *const shell[] = {"DirectUIHWND", "SHELLDLL_DefView", "DUIViewWndClassName", NULL};
	if (g_glassRefused.count(d)) return "given up on earlier";
	if (own_dialog(d)) return "Skinz's own";
	if ((GetWindowLongPtrA(d, GWL_EXSTYLE) & WS_EX_LAYERED) && !glass_pre_ours(d)) return "already layered by whoever made it";
	if (!GetWindow(d, GW_CHILD)) return "no controls";
	if (has_descendant_class(d, shell, 0)) return "a Windows file dialog";
	return std::string();
}

static void glass_attach(HWND d)
{
	if (g_glass.count(d)) return;
	char cls[16] = ""; GetClassNameA(d, cls, sizeof(cls));
	if (strcmp(cls, "#32770") || (GetWindowLongPtrA(d, GWL_STYLE) & WS_CHILD)) return;
	const std::string title = glass_wtext(d), why = glass_refuse(d);
	const HMODULE m = (HMODULE)GetWindowLongPtrA(d, GWLP_HINSTANCE);
	const bool pre = glass_pre_ours(d);
	g_glassPre.erase(d);
	if (!why.empty()) {
		if (pre) glass_unlayer(d);
		if (g_glassStock[title + "|" + why]++ == 0) logf("[glass] left stock: '%s' (module %s): %s", title.c_str(), mod_name(m).c_str(), why.c_str());
		return;
	}
	static bool registered = false;
	if (!registered) {
		WNDCLASSA wc{}; wc.lpfnWndProc = glass_wndproc; wc.hInstance = g_selfMod; wc.lpszClassName = GLASS_CLS;
		registered = RegisterClassA(&wc) != 0;
		if (!registered) { logf("[glass] RegisterClass failed (%lu)", GetLastError()); if (pre) glass_unlayer(d); return; }
	}
	const LONG_PTR ex = GetWindowLongPtrA(d, GWL_EXSTYLE) & ~(LONG_PTR)(pre ? WS_EX_LAYERED : 0);
	SetWindowLongPtrA(d, GWL_EXSTYLE, ex | WS_EX_LAYERED);
	if (!SetLayeredWindowAttributes(d, 0, 1, LWA_ALPHA)) {
		logf("[glass] left stock: '%s': SetLayeredWindowAttributes failed (%lu)", title.c_str(), GetLastError());
		if (pre) glass_unlayer(d); else SetWindowLongPtrA(d, GWL_EXSTYLE, ex);
		g_glassRefused.insert(d);
		return;
	}
	Glass *g = new Glass;
	g->dlg = d; g->title = title; g->skin = current_skin(); g->name = sfmt("glass-%u", ++g_glassSeq);
	g->ov = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, GLASS_CLS, "", WS_POPUP,
	                        0, 0, 1, 1, d, NULL, g_selfMod, NULL);
	if (!g->ov) {
		logf("[glass] left stock: '%s': CreateWindowEx failed (%lu)", title.c_str(), GetLastError());
		delete g; g_glassRefused.insert(d); glass_unlayer(d);
		return;
	}
	DWORD corner = 1  , border = 0xFFFFFFFE  ;
	DwmSetWindowAttribute(g->ov, 33  , &corner, sizeof(corner));
	DwmSetWindowAttribute(g->ov, 34  , &border, sizeof(border));
	SetWindowLongPtrA(g->ov, GWLP_USERDATA, (LONG_PTR)g);
	g_glass[d] = g;
	g->born = glass_ms();
	SetTimer(g->ov, 1, GLASS_TICK_MS, NULL);
	SetTimer(g->ov, 2, USER_TIMER_MINIMUM, NULL);
	int n = 0; for (HWND c = GetWindow(d, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) n++;
	logf("[glass] on '%s' (module %s, %d child windows, skin '%s'), overlay 0x%08X", title.c_str(), mod_name(m).c_str(), n, g->skin.c_str(), (unsigned)(UINT_PTR)g->ov);
}

static void glass_attach_guarded(HWND d)
{
	__try { glass_attach(d); }
	__except (glass_filter(GetExceptionInformation())) {}
}

static void CALLBACK glass_sweep(HWND, UINT, UINT_PTR, DWORD)
{
	SkScope t(SK_TIMER);
	if (g_glassBusy) return;
	const std::set<HWND> pre = g_glassPre;
	for (HWND d : pre) {
		if (!IsWindow(d)) { g_glassPre.erase(d); continue; }
		if (!IsWindowVisible(d)) continue;
		logf("[glass] dialog 0x%08X showed without glass seeing it: taken now", (unsigned)(UINT_PTR)d);
		glass_attach_guarded(d);
		if (g_glassPre.count(d)) { g_glassPre.erase(d); glass_unlayer(d); }
	}
	if (g_glassPre.empty() && g_glassSweep) { KillTimer(NULL, g_glassSweep); g_glassSweep = 0; }
}

static void glass_prelayer(HWND d)
{
	char cls[16] = ""; GetClassNameA(d, cls, sizeof(cls));
	if (strcmp(cls, "#32770") || (GetWindowLongPtrA(d, GWL_STYLE) & WS_CHILD) || IsWindowVisible(d)) return;
	const LONG_PTR ex = GetWindowLongPtrA(d, GWL_EXSTYLE);
	if (ex & WS_EX_LAYERED) return;
	SetWindowLongPtrA(d, GWL_EXSTYLE, ex | WS_EX_LAYERED);
	if (!SetLayeredWindowAttributes(d, 0, 1, LWA_ALPHA)) { SetWindowLongPtrA(d, GWL_EXSTYLE, ex); return; }
	g_glassPre.insert(d);
	if (!g_glassSweep) g_glassSweep = SetTimer(NULL, 0, 250, glass_sweep);
}

static void glass_event_impl(DWORD ev, HWND h)
{
	if (ev == EVENT_OBJECT_CREATE) { glass_prelayer(h); return; }
	if (ev == EVENT_OBJECT_SHOW) {
		if (!(GetWindowLongPtrA(h, GWL_STYLE) & WS_CHILD)) glass_attach(h);
		return;
	}
	if (ev == EVENT_OBJECT_DESTROY) { g_glassRefused.erase(h); g_glassPre.erase(h); return; }
	auto it = g_glass.find(h);
	if (it == g_glass.end()) return;
	Glass *g = it->second;
	if (ev == EVENT_OBJECT_HIDE) { if (g->shown) { ShowWindow(g->ov, SW_HIDE); g->shown = false; } return; }
	if (ev == EVENT_OBJECT_LOCATIONCHANGE && g->shown) {
		GGeo geo; glass_geo(h, geo);
		if (geo.W == g->W && geo.H == g->H && (geo.org.x != g->org.x || geo.org.y != g->org.y)) {
			SetWindowPos(g->ov, NULL, geo.org.x, geo.org.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
			g->org = geo.org;
		}
	}
}

static void glass_event_guarded(DWORD ev, HWND h)
{
	__try { glass_event_impl(ev, h); }
	__except (glass_filter(GetExceptionInformation())) {}
}

static void CALLBACK glass_event(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG child, DWORD, DWORD)
{
	SkScope t(SK_EVENT);
	if (!h || obj != OBJID_WINDOW || child != CHILDID_SELF || GetCurrentThreadId() != g_uiThread) return;
	if (g_glassBusy) {
		if (ev == EVENT_OBJECT_SHOW && g_glassPre.count(h)) { g_glassPre.erase(h); glass_unlayer(h); }
		return;
	}
	glass_event_guarded(ev, h);
}

static void glass_start(HWND game)
{
	g_uiThread = GetWindowThreadProcessId(game, NULL);
	if (g_glassOn) return;
	if (flag_file("_NoGlass")) { logf("[glass] off (flag _NoGlass): every dialog stays stock"); return; }
	g_timingMore = glass_timing_more;
	if (!g_selfMod) g_selfMod = mod_of((const void *)&glass_start);
	g_glassHook[0] = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, g_selfMod, glass_event, GetCurrentProcessId(), 0, WINEVENT_INCONTEXT);
	g_glassHook[1] = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, g_selfMod, glass_event, GetCurrentProcessId(), 0, WINEVENT_INCONTEXT);
	g_glassOn = g_glassHook[0] != NULL;
	logf("[glass] %s: every dialog shown on the UI thread (%lu) is skinned; hooks %s/%s",
	     g_glassOn ? "on" : "FAILED", g_uiThread, g_glassHook[0] ? "create+destroy+show+hide" : "NONE", g_glassHook[1] ? "move" : "NONE");
}

static void glass_stop(void)
{
	for (int i = 0; i < 2; i++) if (g_glassHook[i]) { UnhookWinEvent(g_glassHook[i]); g_glassHook[i] = NULL; }
	for (HWND d : g_glassPre) if (IsWindow(d)) glass_unlayer(d);
	g_glassPre.clear();
	if (g_glassSweep) { KillTimer(NULL, g_glassSweep); g_glassSweep = 0; }
	g_glassOn = false;
}

enum { PV_BIG_W = 340, PV_BIG_H = 260, PV_SIDE = 42, PV_TOP = 48, PV_BOTTOM = 32, PV_BACK = 0x8FAE9A };

static std::string pv_at(const char *cls, int x, int y, int w, int h, const std::string &inner)
{
	return sfmt("<div class=\"%s\" style=\"left:%ddp;top:%ddp;width:%ddp;height:%ddp;\">", cls, x, y, w, h) + inner + "</div>";
}

static std::string preview_dialog(const std::string &title, int w, int h)
{
	const int W = w - 2 * PV_SIDE, H = h - PV_TOP - PV_BOTTOM, cw = W - 16, ch = H - 39;
	const int tw = cw - 12, th = ch - 47, gy = 38, gh = 8 + th - 8 - gy, gw = (tw - 26) / 2, x1 = 14, x2 = x1 + gw + 10, iw = gw - 20, by = ch - 33;
	const std::string box = "<div class=\"g-box\"><div class=\"g-dot\"></div></div><div class=\"g-label\">";
	std::string o = sfmt("<div class=\"dialog g-dialog\" style=\"left:%ddp;top:%ddp;width:%ddp;height:%ddp;\">", PV_SIDE, PV_TOP, W, H);
	o += "<div class=\"g-titlebar\" style=\"height:31dp;font-size:12dp;\"><div class=\"g-title\">" + title + "</div></div>";
	o += sfmt("<div class=\"g-close\" style=\"left:%ddp;top:4dp;width:23dp;height:23dp;font-size:13.8dp;\"><span>&#x2716;</span></div>", W - 32);
	o += sfmt("<div class=\"g-client\" style=\"left:8dp;top:31dp;width:%ddp;height:%ddp;\">", cw, ch);
	o += pv_at("g-tabs", 6, 8, tw, th, pv_at("g-tabpanel", 0, 22, tw, th - 22, "") + pv_at("g-tab sel", 2, 0, 62, 22, "<span>Babyz</span>")
	           + pv_at("g-tab", 66, 2, 62, 20, "<span>Toyz</span>") + pv_at("g-tab", 130, 2, 62, 20, "<span>Clothes</span>"));
	o += pv_at("g-group", x1, gy, gw, gh, "<div class=\"g-gframe\"></div><div class=\"g-legend\">Nap time</div>");
	o += pv_at("g-check on", x1 + 11, gy + 17, iw, 17, box + "Sing a lullaby</div>");
	o += pv_at("g-check", x1 + 11, gy + 36, iw, 17, box + "Leave a light on</div>");
	o += pv_at("g-radio on", x1 + 11, gy + 57, iw, 17, box + "In the crib</div>");
	o += pv_at("g-radio", x1 + 11, gy + 76, iw, 17, box + "On a blanket</div>");
	o += pv_at("g-group", x2, gy, gw, gh, "<div class=\"g-gframe\"></div><div class=\"g-legend\">Favorite toy</div>");
	o += pv_at("g-combo", x2 + 10, gy + 18, iw, 21, sfmt("<div class=\"g-ctext\" style=\"left:3dp;width:%ddp;\"><span>Rocking horse</span></div>"
	           "<div class=\"g-carrow\" style=\"left:%ddp;top:2dp;width:16dp;height:15dp;\"></div>", iw - 26, iw - 19));
	o += pv_at("g-text", x2 + 10, gy + 47, iw, 15, "A line of text");
	o += pv_at("g-scroll", x2 + 10, gy + 70, iw, 18, sfmt("<div class=\"g-groove\"></div><div class=\"g-sarrow left\" style=\"left:0dp;top:0dp;width:18dp;height:18dp;\"></div>"
	           "<div class=\"g-sarrow right\" style=\"left:%ddp;top:0dp;width:18dp;height:18dp;\"></div><div class=\"g-thumb\" style=\"left:%ddp;top:1dp;width:26dp;height:16dp;\"></div>",
	           iw - 18, iw * 2 / 5));
	o += pv_at("g-text", 10, by + 5, cw - 180, 15, "Text on the window");
	o += pv_at("g-btn primary", cw - 160, by, 72, 25, "<span>OK</span>") + pv_at("g-btn", cw - 80, by, 72, 25, "<span>Cancel</span>");
	return o + "</div><div class=\"g-outline\"></div></div></body></rml>";
}

static int preview_impl(const char *skinArg, int w, int h, unsigned *out, int stride)
{
	if (!out || w < 32 || h < 32 || w > 1024 || h > 1024 || stride < w * 4) { logf("[preview] refused: buffer %p, %dx%d, stride %d", out, w, h, stride); return 0; }
	if (!g_uiThread || GetCurrentThreadId() != g_uiThread) { logf("[preview] refused: called from thread %lu, not the UI thread %lu", GetCurrentThreadId(), g_uiThread); return 0; }
	if (g_glassBusy) { logf("[preview] refused: called while Skinz is drawing"); return 0; }
	const std::string skin = (skinArg && *skinArg) ? std::string(skinArg) : current_skin();
	if (!skin_ok(skin)) { logf("[preview] refused: no skin '%s'", skin.c_str()); return 0; }
	if (!rml_up()) return 0;
	LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
	const bool big = w >= PV_BIG_W && h >= PV_BIG_H;
	const int T = std::max(16, std::min(28, h / 5)), F = big ? 11 : std::max(9, std::min(14, h / 9)), pad = std::max(6, w / 24);
	const int rowH = F + 8, btnW = std::max(48, w / 3), btnH = F + 10;
	const unsigned back = big ? (unsigned)PV_BACK : 0xFFFFFFu;
	std::string rml = skin_head(skin);
	rml += sfmt("<body style=\"width:%ddp;height:%ddp;font-size:%ddp;\">", w, h, F);
	if (big) rml += preview_dialog(glass_rml_text(skin, false, false), w, h);
	else {
	rml += sfmt("<div class=\"dialog g-dialog g-sample\" style=\"left:0dp;top:0dp;width:%ddp;height:%ddp;\">", w, h);
	rml += sfmt("<div class=\"g-titlebar\" style=\"height:%ddp;\"><div class=\"g-title\">%s</div></div>", T, glass_rml_text(skin, false, false).c_str());
	rml += sfmt("<div class=\"g-client\" style=\"left:0dp;top:%ddp;width:%ddp;height:%ddp;\">", T, w, h - T);
	rml += sfmt("<div class=\"g-check on\" style=\"left:%ddp;top:%ddp;width:%ddp;height:%ddp;\"><div class=\"g-box\"><div class=\"g-dot\"></div></div><div class=\"g-label\">Ticked</div></div>",
	            pad, pad, w - 2 * pad, rowH);
	rml += sfmt("<div class=\"g-text nowrap\" style=\"left:%ddp;top:%ddp;width:%ddp;height:%ddp;\">A line of text</div>", pad, pad + rowH + 2, w - 2 * pad, rowH);
	rml += sfmt("<div class=\"g-btn\" style=\"left:%ddp;top:%ddp;width:%ddp;height:%ddp;\"><span>Button</span></div>", pad, h - T - pad - btnH, btnW, btnH);
	rml += "</div><div class=\"g-outline\"></div></div></body></rml>";
	}
	Rml::Context *ctx = Rml::CreateContext("skinz-preview", Rml::Vector2i(w * SS, h * SS), g_rr ? g_rr : (g_rr = new SoftRender(w * SS, h * SS)));
	if (!ctx) { logf("[preview] CreateContext failed"); return 0; }
	ctx->SetDensityIndependentPixelRatio((float)SS);
	std::vector<unsigned> px;
	Rml::ElementDocument *doc = ctx->LoadDocumentFromMemory(rml, "preview.rml");
	if (doc) { doc->Show(); rml_frame(ctx, w, h, px, NULL); }
	Rml::RemoveContext("skinz-preview");
	if (!doc || px.size() != (size_t)w * h) { logf("[preview] skin '%s': the sample did not load", skin.c_str()); return 0; }
	for (int y = 0; y < h; y++) {
		unsigned *row = (unsigned *)((BYTE *)out + (size_t)y * stride);
		for (int x = 0; x < w; x++) {
			const unsigned s = px[(size_t)y * w + x], inv = 255 - (s >> 24);
			unsigned v = 0;
			for (int c = 0; c < 24; c += 8) v |= std::min(((s >> c) & 255) + ((back >> c & 255) * inv + 127) / 255, 255u) << c;
			row[x] = 0xFF000000u | v;
		}
	}
	QueryPerformanceCounter(&b);
	logf("[preview] skin '%s' %dx%d: drawn in %.1f ms", skin.c_str(), w, h, double(b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
	return 1;
}

static int preview_guarded(const char *skin, int w, int h, unsigned *bgra, int strideBytes)
{
	__try { return preview_impl(skin, w, h, bgra, strideBytes); }
	__except (glass_filter(GetExceptionInformation())) { return 0; }
}

extern "C" __declspec(dllexport) int __cdecl Skinz_PreviewSkin(const char *skin, int w, int h, unsigned *bgra, int strideBytes)
{
	SkScope t(SK_PREVIEW);
	return preview_guarded(skin, w, h, bgra, strideBytes);
}
