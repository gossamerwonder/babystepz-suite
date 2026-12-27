#pragma once

enum { DROP_GUTTER = 24, DROP_ROWS_MAX = 100, TRACK_TICKS_MAX = 60 };
static const char *const DROP_CLS = "SkinzDrop";

enum { SC_NONE, SC_LESS, SC_PAGELESS, SC_THUMB, SC_PAGEMORE, SC_MORE };
static HWND g_scHeldBar = NULL;
static int g_scHeldPart = SC_NONE;

struct ScBar {
	RECT r{};
	bool vert = false, thumb = false, offLess = false, offMore = false;
	int btn = 0, t0 = 0, t1 = 0;
	int hot = SC_NONE, held = SC_NONE;
	RECT part(int a, int b) const { return vert ? RECT{r.left, r.top + a, r.right, r.top + b} : RECT{r.left + a, r.top, r.left + b, r.bottom}; }
	int len() const { return vert ? r.bottom - r.top : r.right - r.left; }
	int hit(POINT p) const
	{
		if (!PtInRect(&r, p)) return SC_NONE;
		const int at = vert ? p.y - r.top : p.x - r.left;
		if (at < btn) return SC_LESS;
		if (at >= len() - btn) return SC_MORE;
		return !thumb ? SC_NONE : at < t0 ? SC_PAGELESS : at < t1 ? SC_THUMB : SC_PAGEMORE;
	}
};

static bool sc_read(HWND h, LONG obj, bool vert, POINT cur, bool mouseHere, ScBar &b)
{
	SCROLLBARINFO i{}; i.cbSize = sizeof(i);
	if (!GetScrollBarInfo(h, obj, &i) || (i.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN))) return false;
	b.r = i.rcScrollBar; b.vert = vert;
	if (b.r.right <= b.r.left || b.r.bottom <= b.r.top) return false;
	b.btn = std::max(0, std::min((int)i.dxyLineButton, b.len() / 2));
	const bool off = obj == OBJID_CLIENT && !IsWindowEnabled(h);
	b.offLess = off || (i.rgstate[0] & STATE_SYSTEM_UNAVAILABLE) || (i.rgstate[1] & STATE_SYSTEM_UNAVAILABLE);
	b.offMore = off || (i.rgstate[0] & STATE_SYSTEM_UNAVAILABLE) || (i.rgstate[5] & STATE_SYSTEM_UNAVAILABLE);
	b.t0 = std::max(b.btn, (int)i.xyThumbTop); b.t1 = std::min(b.len() - b.btn, (int)i.xyThumbBottom);
	b.thumb = b.t1 > b.t0 && !(b.offLess && b.offMore);

	const bool down = GetCapture() == h && GetKeyState(VK_LBUTTON) < 0;
	if (!down) { if (g_scHeldBar == h) { g_scHeldBar = NULL; g_scHeldPart = SC_NONE; } }
	else {
		SCROLLINFO si{}; si.cbSize = sizeof(si); si.fMask = SIF_ALL;
		const bool info = GetScrollInfo(h, obj == OBJID_CLIENT ? SB_CTL : vert ? SB_VERT : SB_HORZ, &si) != FALSE;
		if (g_scHeldBar != h) { g_scHeldBar = h; g_scHeldPart = b.hit(cur); }
		if (info && b.thumb && si.nTrackPos != si.nPos && si.nTrackPos != 0) g_scHeldPart = SC_THUMB;
		if (info && b.thumb && g_scHeldPart == SC_THUMB) {
			const int size = i.xyThumbBottom - i.xyThumbTop, room = b.len() - 2 * b.btn - size;
			const int last = si.nMax - (si.nPage > 0 ? (int)si.nPage - 1 : 0), range = last - si.nMin;
			if (room > 0 && range > 0) { b.t0 = b.btn + MulDiv(std::max(0, std::min(range, si.nTrackPos - si.nMin)), room, range); b.t1 = b.t0 + size; }
		}
		b.held = g_scHeldPart;
	}
	b.hot = b.held ? b.held : mouseHere ? b.hit(cur) : SC_NONE;
	return true;
}

template <class Add> static void sc_elements(const ScBar &b, const std::string &id, bool focus, Add add)
{
	const std::string v = b.vert ? " vert" : "";
	auto st = [&](int part, bool off) { return std::string(off ? " disabled" : b.held == part ? " pressed" : b.hot == part ? " hover" : ""); };
	add(id, "g-scroll" + v + (b.offLess && b.offMore ? " disabled" : ""), b.r, std::string("<div class=\"g-groove\"></div>"));
	if (b.btn > 0) {
		add(id + "-a", std::string("g-sarrow ") + (b.vert ? "up" : "left") + st(SC_LESS, b.offLess), b.part(0, b.btn), std::string());
		add(id + "-b", std::string("g-sarrow ") + (b.vert ? "down" : "right") + st(SC_MORE, b.offMore), b.part(b.len() - b.btn, b.len()), std::string());
	}
	if (b.thumb) add(id + "-t", "g-thumb" + v + st(SC_THUMB, false) + (focus ? " focus" : ""), b.part(b.t0, b.t1), std::string());
}

static void ctl_scroll(GWalk &w, HWND c, LONG style, const std::string &id)
{
	ScBar b;
	if (!sc_read(c, OBJID_CLIENT, (style & SBS_VERT) != 0, w.cur, w.g.hover == c, b)) return;
	sc_elements(b, id, w.focus == c,
	            [&](const std::string &i, const std::string &cls, const RECT &r, const std::string &inner) { walk_add(w, w.fg, i, cls, r, inner); });
}

static void ctl_track(GWalk &w, HWND c, LONG style, const std::string &id, const std::string &st)
{
	const bool vert = (style & TBS_VERT) != 0;
	RECT ch{}, th{};
	SendMessageW(c, TBM_GETCHANNELRECT, 0, (LPARAM)&ch); SendMessageW(c, TBM_GETTHUMBRECT, 0, (LPARAM)&th);
	if (vert) ch = RECT{ch.top, ch.left, ch.bottom, ch.right};
	const bool thumb = !(style & TBS_NOTHUMB) && th.right > th.left && th.bottom > th.top;
	const std::string v = vert ? " vert" : "";
	auto at = [&](RECT r) { MapWindowPoints(c, NULL, (POINT *)&r, 2); return r; };
	if (ch.right > ch.left && ch.bottom > ch.top) walk_add(w, w.fg, id, "g-channel" + v + st, at(ch), std::string());
	if (!(style & TBS_NOTICKS) && thumb && ch.right > ch.left && ch.bottom > ch.top) {
		const int half = (vert ? th.bottom - th.top : th.right - th.left) / 2, n = (int)SendMessageW(c, TBM_GETNUMTICS, 0, 0);
		std::vector<int> x;
		if (n >= 2) { x.push_back((vert ? ch.top : ch.left) + half); x.push_back((vert ? ch.bottom : ch.right) - half - 1); }
		for (int i = 0; i < n - 2 && n <= TRACK_TICKS_MAX; i++) { const int p = (int)SendMessageW(c, TBM_GETTICPOS, (WPARAM)i, 0); if (p >= 0) x.push_back(p); }
		const bool before = (style & (TBS_TOP | TBS_BOTH)) != 0, after = !(style & TBS_TOP) || (style & TBS_BOTH);
		for (int side = 0; side < 2; side++) {
			if (side ? !after : !before) continue;
			const int e = side ? (vert ? th.right : th.bottom) + 1 : (vert ? th.left : th.top) - 5;
			const RECT r = vert ? RECT{e, ch.top, e + 4, ch.bottom} : RECT{ch.left, e, ch.right, e + 4};
			std::string in;
			for (int p : x) in += vert ? sfmt("<div class=\"g-tick\" style=\"left:0dp;top:%lddp;width:4dp;height:1dp;\"></div>", p - ch.top)
			                           : sfmt("<div class=\"g-tick\" style=\"left:%lddp;top:0dp;width:1dp;height:4dp;\"></div>", p - ch.left);
			walk_add(w, w.fg, id + (side ? "-k" : "-j"), "g-ticks" + st, at(r), in);
		}
	}
	if (thumb) {
		const RECT r = at(th);
		const bool held = GetCapture() == c, hot = w.g.hover == c && PtInRect(&r, w.cur);
		walk_add(w, w.fg, id + "-t", "g-thumb" + v + (st.find("disabled") != std::string::npos ? " disabled" : held ? " pressed" : hot ? " hover" : "") +
		         (w.focus == c ? " focus" : ""), r, std::string());
	}
}

struct GDrop {
	HWND list = NULL, combo = NULL, dlg = NULL, ov = NULL;
	MSurf s; POINT org{0, 0}; bool shown = false, stock = false;
	float font = 11.f; double born = 0;
};
static std::map<HWND, GDrop *> g_drops;
static HWINEVENTHOOK g_dropHook[2] = {NULL, NULL};
static unsigned g_dropSeq = 0, g_dropCount = 0;

static std::string list_text(HWND list, int i)
{
	const LRESULT n = SendMessageW(list, LB_GETTEXTLEN, (WPARAM)i, 0);
	if (n <= 0 || n > 4000) return std::string();
	std::wstring t((size_t)n + 2, L'\0');
	const LRESULT got = SendMessageW(list, LB_GETTEXT, (WPARAM)i, (LPARAM)&t[0]);
	return got > 0 ? utf8_of(t.c_str(), (int)wcsnlen(t.c_str(), (size_t)got)) : std::string();
}

static bool drop_tick(GDrop &d)
{
	if (!IsWindow(d.list) || !IsWindowVisible(d.list)) {
		if (d.shown) { ShowWindow(d.ov, SW_HIDE); d.shown = false; }
		return true;
	}
	RECT wr, cr; GetWindowRect(d.list, &wr); GetClientRect(d.list, &cr); MapWindowPoints(d.list, NULL, (POINT *)&cr, 2);
	if (wr.right <= wr.left || wr.bottom <= wr.top) return true;
	const POINT org{wr.left - DROP_GUTTER, wr.top - DROP_GUTTER};
	const int W = wr.right - wr.left + 2 * DROP_GUTTER, H = wr.bottom - wr.top + 2 * DROP_GUTTER;
	std::vector<GEl> els;
	auto add = [&](const std::string &id, const std::string &cls, const RECT &scr, const std::string &inner, const std::string &extra = std::string()) {
		GEl e; e.id = id; e.cls = cls; e.inner = inner; e.r = scr; OffsetRect(&e.r, -org.x, -org.y); e.style = box_style(e.r, 0, 0) + extra;
		els.push_back(std::move(e));
	};
	add("l-box", "g-list", wr, std::string());
	const int n = (int)SendMessageW(d.list, LB_GETCOUNT, 0, 0), top = (int)SendMessageW(d.list, LB_GETTOPINDEX, 0, 0), sel = (int)SendMessageW(d.list, LB_GETCURSEL, 0, 0);
	for (int i = std::max(top, 0), row = 0; i < n && row < DROP_ROWS_MAX; i++, row++) {
		RECT r;
		if (SendMessageW(d.list, LB_GETITEMRECT, (WPARAM)i, (LPARAM)&r) == LB_ERR) return false;
		MapWindowPoints(d.list, NULL, (POINT *)&r, 2);
		if (r.top >= cr.bottom) break;
		if (!IntersectRect(&r, &r, &cr)) continue;
		const std::string t = list_text(d.list, i);
		add(sfmt("r%d", row), i == sel ? "g-li hover" : "g-li", r, "<span>" + glass_rml_text(t, false, false) + "</span>", fit_style(t, r.right - r.left - 14, 0, d.font, false, false));
	}
	POINT cur{-100000, -100000}; GetCursorPos(&cur);
	ScBar b;
	if (sc_read(d.list, OBJID_VSCROLL, true, cur, WindowFromPoint(cur) == d.list, b)) sc_elements(b, "l-sb", false, add);
	bool drew = false;
	if (!msurf_draw(d.s, current_skin(), W, H, d.font, "g-drop", els, &drew)) return false;
	if (drew && flag_file("_DumpGlass")) msurf_dump(d.s, "SkinzDrop", "g-drop", d.font, true);
	if (!drew && d.shown && org.x == d.org.x && org.y == d.org.y) return true;
	d.org = org;
	SIZE size{W, H}; POINT src{0, 0}; BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	if (!UpdateLayeredWindow(d.ov, NULL, &d.org, &size, d.s.dc, &src, 0, &bf, ULW_ALPHA)) { logf("[drop] UpdateLayeredWindow failed (%lu)", GetLastError()); return false; }
	if (!d.shown) { ShowWindow(d.ov, SW_SHOWNOACTIVATE); d.shown = true; }
	return true;
}

static bool drop_tick_guarded(GDrop *d)
{
	bool ok = false; const bool was = g_glassBusy;
	g_glassBusy = true;
	__try { ok = drop_tick(*d); }
	__except (glass_filter(GetExceptionInformation())) { ok = false; }
	g_glassBusy = was;
	return ok;
}

static void drop_close(GDrop *d)
{
	if (d->ov) { HWND ov = d->ov; d->ov = NULL; SetWindowLongPtrA(ov, GWLP_USERDATA, 0); KillTimer(ov, 1); if (IsWindow(ov)) DestroyWindow(ov); }
	if (d->shown && g_dropCount <= 20) logf("[drop] list closed: %u renders (%u partial), first %.1f ms, avg %.1f, longest %.1f", d->s.renders, d->s.partial, d->s.msFirst,
	                                        d->s.renders ? d->s.ms / d->s.renders : 0.0, d->s.msMax);
	d->shown = false;
	msurf_free(d->s); d->s = MSurf();
}

static void drop_stock(GDrop *d, const char *why)
{
	logf("[drop] %s: this list is stock from now on", why);
	drop_close(d); d->stock = true;
	if (IsWindow(d->list)) glass_unlayer(d->list);
}

static LRESULT CALLBACK drop_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	SkScope t(SK_GLASS);
	GDrop *d = (GDrop *)GetWindowLongPtrA(h, GWLP_USERDATA);
	switch (m) {
	case WM_TIMER:
		if (!d || w != 1 || g_glassBusy) return 0;
		if (!IsWindowVisible(d->list)) drop_close(d);
		else if (!drop_tick_guarded(d)) drop_stock(d, "drawing it failed");
		return 0;
	case WM_NCHITTEST: return HTTRANSPARENT;
	case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
	case WM_DESTROY: if (d) { SetWindowLongPtrA(h, GWLP_USERDATA, 0); d->ov = NULL; d->shown = false; } return 0;
	}
	return DefWindowProcA(h, m, w, l);
}

static void drop_open(GDrop *d)
{
	if (d->ov || d->stock) return;
	static bool registered = false;
	if (!registered) {
		WNDCLASSA wc{}; wc.lpfnWndProc = drop_wndproc; wc.hInstance = g_selfMod; wc.lpszClassName = DROP_CLS;
		registered = RegisterClassA(&wc) != 0;
	}
	d->s.name = sfmt("drop-%u", ++g_dropSeq); d->born = glass_ms();
	d->ov = registered ? CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, DROP_CLS, "", WS_POPUP,
	                                     0, 0, 1, 1, d->dlg, NULL, g_selfMod, NULL) : NULL;
	if (!d->ov) { drop_stock(d, "no window for its skin"); return; }
	DWORD corner = 1  , border = 0xFFFFFFFE  ;
	DwmSetWindowAttribute(d->ov, 33, &corner, sizeof(corner));
	DwmSetWindowAttribute(d->ov, 34, &border, sizeof(border));
	SetWindowLongPtrA(d->ov, GWLP_USERDATA, (LONG_PTR)d);
	g_dropCount++;
	if (!drop_tick_guarded(d)) { drop_stock(d, "drawing it failed"); return; }
	SetTimer(d->ov, 1, GLASS_TICK_MS, NULL);
	if (g_dropCount <= 20) logf("[drop] list of %d items, %dx%d px: skin '%s' on screen %.1f ms after Windows showed it", (int)SendMessageW(d->list, LB_GETCOUNT, 0, 0),
	                            d->s.W - 2 * DROP_GUTTER, d->s.H - 2 * DROP_GUTTER, d->s.skin.c_str(), glass_ms() - d->born);
}

static GDrop *drop_adopt(HWND dlg, HWND combo, HWND list, float font)
{
	auto it = g_drops.find(list);
	if (it != g_drops.end()) { it->second->font = font; return it->second; }
	GDrop *d = new GDrop; d->list = list; d->combo = combo; d->dlg = dlg; d->font = font;
	g_drops[list] = d;
	const LONG_PTR ex = GetWindowLongPtrA(list, GWL_EXSTYLE);
	if (!g_dropHook[0]) d->stock = true;
	else if (ex & WS_EX_LAYERED) { d->stock = true; logf("[drop] a list its maker already layered stays stock"); }
	else {
		SetWindowLongPtrA(list, GWL_EXSTYLE, ex | WS_EX_LAYERED);
		if (!SetLayeredWindowAttributes(list, 0, 1, LWA_ALPHA)) {
			logf("[drop] a list stays stock: SetLayeredWindowAttributes failed (%lu)", GetLastError());
			SetWindowLongPtrA(list, GWL_EXSTYLE, ex); d->stock = true;
		}
	}
	return d;
}

static void ctl_release(HWND dlg)
{
	for (auto it = g_drops.begin(); it != g_drops.end();) {
		GDrop *d = it->second;
		if (d->dlg != dlg) { ++it; continue; }
		it = g_drops.erase(it);
		drop_close(d);
		if (!d->stock && IsWindow(d->list)) glass_unlayer(d->list);
		delete d;
	}
}

static void ctl_combo(GWalk &w, HWND c, LONG style, const RECT &r, const std::string &id, std::string st)
{
	COMBOBOXINFO ci{}; ci.cbSize = sizeof(ci);
	if (!GetComboBoxInfo(c, &ci)) { glass_pic(w, r, "", c); return; }
	const bool typed = (style & 3) == CBS_DROPDOWN, owner = (style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) != 0;
	const bool open = SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0) != 0;
	RECT item = ci.rcItem, btn = ci.rcButton;
	MapWindowPoints(c, NULL, (POINT *)&item, 2); MapWindowPoints(c, NULL, (POINT *)&btn, 2);
	const bool hot = w.g.hover == c || (w.g.hover && GetParent(w.g.hover) == c);
	if (hot) st += " hover";
	if (typed && w.focus && w.focus == ci.hwndItem) st += " focus";
	std::string inner;
	if (!typed && !owner) {
		const int sel = (int)SendMessageW(c, CB_GETCURSEL, 0, 0);
		std::string t;
		const LRESULT n = sel < 0 ? 0 : SendMessageW(c, CB_GETLBTEXTLEN, (WPARAM)sel, 0);
		if (n > 0 && n <= 4000) {
			std::wstring b((size_t)n + 2, L'\0');
			const LRESULT got = SendMessageW(c, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)&b[0]);
			if (got > 0) t = utf8_of(b.c_str(), (int)wcsnlen(b.c_str(), (size_t)got));
		}
		inner = sfmt("<div class=\"g-ctext\" style=\"left:%lddp;width:%lddp;%s\"><span>", item.left - r.left, item.right - item.left,
		             fit_style(t, item.right - item.left - 8, 0, w.font, false, false).c_str()) + glass_rml_text(t, false, false) + "</span></div>";
	}
	walk_add(w, w.fg, id, "g-combo" + std::string(open ? " open" : "") + st, r, inner);
	if (!(ci.stateButton & STATE_SYSTEM_INVISIBLE) && btn.right > btn.left && btn.bottom > btn.top)
		walk_add(w, w.fg, id + "-b", "g-carrow" + std::string((ci.stateButton & STATE_SYSTEM_PRESSED) || open ? " pressed" : "") + st, btn, std::string());
	if (typed || owner) {
		RECT in = item;
		if (typed && ci.hwndItem && GetClientRect(ci.hwndItem, &in)) MapWindowPoints(ci.hwndItem, NULL, (POINT *)&in, 2);
		if (in.right > in.left && in.bottom > in.top) glass_pic(w, in, " g-edit-text", c);
	}
	if (owner) {
		if (w.g.picClasses["owner-drawn ComboBox"]++ == 0) logf("[drop] '%s': an owner-drawn box keeps its own items and its stock list", w.g.title.c_str());
	} else if (ci.hwndList) {
		GDrop *d = drop_adopt(w.g.dlg, c, ci.hwndList, w.font);
		if (open && !d->ov && IsWindowVisible(d->list)) drop_open(d);
	}
}

static void drop_event_impl(DWORD ev, HWND h)
{
	auto it = g_drops.find(h);
	if (it == g_drops.end()) return;
	GDrop *d = it->second;
	switch (ev) {
	case EVENT_OBJECT_SHOW: drop_open(d); break;
	case EVENT_OBJECT_HIDE: drop_close(d); break;
	case EVENT_OBJECT_DESTROY: g_drops.erase(it); drop_close(d); delete d; break;
	case EVENT_OBJECT_FOCUS: case EVENT_OBJECT_SELECTION:
		if (d->ov && !drop_tick_guarded(d)) drop_stock(d, "drawing it failed");
	}
}

static void drop_event_guarded(DWORD ev, HWND h)
{
	__try { drop_event_impl(ev, h); }
	__except (glass_filter(GetExceptionInformation())) {}
}

static void CALLBACK drop_event(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG, DWORD, DWORD)
{
	if (!h || g_drops.empty() || GetCurrentThreadId() != g_uiThread) return;
	SkScope t(SK_EVENT);
	if (ev <= EVENT_OBJECT_HIDE && obj != OBJID_WINDOW) return;
	if (g_glassBusy && ev != EVENT_OBJECT_DESTROY) return;
	drop_event_guarded(ev, h);
}

static void ctl_start(void)
{
	if (!g_glassOn || g_dropHook[0]) return;
	g_ctlSkin = !flag_file("_NoCtlSkin");
	if (!g_ctlSkin) { logf("[drop] off (flag _NoCtlSkin): sliders and drop-down boxes are shown as they draw themselves"); return; }
	g_dropHook[0] = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, g_selfMod, drop_event, GetCurrentProcessId(), 0, WINEVENT_INCONTEXT);
	g_dropHook[1] = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_SELECTION, g_selfMod, drop_event, GetCurrentProcessId(), 0, WINEVENT_INCONTEXT);
	if (!g_dropHook[0]) logf("[drop] no hook (%lu): the lists of drop-down boxes stay stock", GetLastError());
}

static void ctl_stop(void)
{
	for (HWINEVENTHOOK &k : g_dropHook) if (k) { UnhookWinEvent(k); k = NULL; }
	while (!g_drops.empty()) ctl_release(g_drops.begin()->second->dlg);
	if (g_dropCount) logf("[drop] %u lists opened in this run", g_dropCount);
}
