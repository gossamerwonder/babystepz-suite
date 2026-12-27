#pragma once

enum { MSG_UAHDRAWMENU = 0x0091, MSG_UAHDRAWMENUITEM = 0x0092, MSG_MN_GETHMENU = 0x01E1 };
enum { MENU_TICK_MS = 33, MENU_WATCH_MS = 1000, MENU_ICON_COL = 24, MENU_ITEMS_MAX = 200 };
struct UahMenu { HMENU menu; HDC dc; DWORD flags; };
struct UahDrawItem { DRAWITEMSTRUCT dis; UahMenu um; int pos; };

static const char *const MENU_CLS = "SkinzMenu";
static HWND g_menuGame = NULL;
static bool g_menuOn = false, g_barOff = false, g_barRepaint = false, g_menuDump = false;
static HWINEVENTHOOK g_menuHook[3] = {NULL, NULL, NULL};
static UINT_PTR g_menuWatch = 0;
static FILETIME g_menuSkinTime = {0, 0};
static std::map<std::string, int> g_menuStock;

struct MItem { std::string text, accel; UINT type = 0, state = 0; bool sub = false; HBITMAP bmp = NULL; ULONG_PTR data = 0; };

static bool menu_item(HMENU m, int i, MItem &o)
{
	wchar_t t[512] = L"";
	MENUITEMINFOW mi{}; mi.cbSize = sizeof(mi);
	mi.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_SUBMENU | MIIM_STRING | MIIM_BITMAP | MIIM_CHECKMARKS | MIIM_DATA;
	mi.dwTypeData = t; mi.cch = 511;
	if (!GetMenuItemInfoW(m, (UINT)i, TRUE, &mi)) return false;
	const std::string s = utf8_of(t, (int)wcslen(t));
	const size_t tab = s.find('\t');
	o.text = s.substr(0, tab); o.accel = tab == std::string::npos ? std::string() : s.substr(tab + 1);
	o.type = mi.fType; o.state = mi.fState; o.sub = mi.hSubMenu != NULL;
	o.bmp = mi.hbmpItem ? mi.hbmpItem : (mi.fState & MFS_CHECKED) ? mi.hbmpChecked : mi.hbmpUnchecked;
	o.data = mi.dwItemData;
	return true;
}

static bool menu_banner(const MItem &it, HBITMAP *pic)
{
	BITMAP bm{};
	*pic = NULL;
	if (!it.bmp || (UINT_PTR)it.bmp < 16 || it.bmp == (HBITMAP)-1 || !GetObjectA(it.bmp, sizeof(bm), &bm) || bm.bmWidth != 1 || abs(bm.bmHeight) < 16) return false;
	if (it.data && GetObjectType((HGDIOBJ)it.data) == OBJ_BITMAP) *pic = (HBITMAP)it.data;
	return true;
}
enum { MENU_BANNER_FONT_PCT = 150 };

static float menu_font(void)
{
	NONCLIENTMETRICSW nm{}; nm.cbSize = sizeof(nm);
	if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0)) return 12.f;
	const LONG h = nm.lfMenuFont.lfHeight;
	return h < 0 ? (float)-h : h > 0 ? h * 0.8f : 12.f;
}

struct MSurf {
	std::string name, skin, frame;
	Rml::Context *ctx = NULL;
	Rml::ElementDocument *doc = NULL;
	int W = 0, H = 0;
	std::vector<GEl> els;
	std::vector<unsigned> base;
	HDC dc = NULL; HBITMAP dib = NULL; unsigned *bits = NULL; int dw = 0, dh = 0;
	unsigned renders = 0, partial = 0; double ms = 0, msMax = 0, msFirst = 0;
};

static void msurf_free(MSurf &s)
{
	if (s.ctx) Rml::RemoveContext(s.name);
	s.ctx = NULL; s.doc = NULL;
	if (s.dib) DeleteObject(s.dib);
	if (s.dc) DeleteDC(s.dc);
	s.dib = NULL; s.dc = NULL; s.bits = NULL; s.dw = s.dh = 0;
	if (g_rrLast == &s) g_rrLast = NULL;
}

static std::string msurf_rml(const MSurf &s, const std::vector<GEl> &els, const char *cls, float font)
{
	std::string o = skin_head(s.skin);
	o += sfmt("<body style=\"width:%ddp;height:%ddp;font-size:%.1fdp;\"><div id=\"m-root\" class=\"dialog %s\" style=\"left:0dp;top:0dp;width:%ddp;height:%ddp;\">",
	          s.W, s.H, font, cls, s.W, s.H);
	for (const GEl &e : els) o += gel_rml(e);
	return o + sfmt("</div><div class=\"dialog %s-edge\" style=\"left:0dp;top:0dp;width:%ddp;height:%ddp;\"></div></body></rml>", cls, s.W, s.H);
}

static bool msurf_draw(MSurf &s, const std::string &skin, int W, int H, float font, const char *cls, std::vector<GEl> &els, bool *drew)
{
	if (drew) *drew = false;
	if (W <= 0 || H <= 0 || W > 8192 || H > 8192 || !rml_up()) return false;
	std::string frame = sfmt("%s|%d|%d|%.1f|%s|", skin.c_str(), W, H, font, cls);
	for (const GEl &e : els) frame += e.id + ",";
	const double t0 = glass_ms();
	std::vector<RECT> dmg;
	bool reload = !s.doc || frame != s.frame;
	for (size_t i = 0; !reload && i < els.size(); i++) {
		const GEl &o = s.els[i], &n = els[i];
		if (o.cls == n.cls && o.style == n.style && o.inner == n.inner) continue;
		Rml::Element *e = s.doc->GetElementById(n.id);
		if (!e) { reload = true; break; }
		if (o.style != n.style) e->SetAttribute("style", n.style);
		if (o.cls != n.cls) e->SetClassNames(n.cls);
		if (o.inner != n.inner) e->SetInnerRML(n.inner);
		RECT u = o.r; rect_add(u, n.r); InflateRect(&u, 2, 2); dmg.push_back(u);
	}
	if (!reload && dmg.empty()) return true;
	s.skin = skin; s.W = W; s.H = H; s.frame = frame;
	const Rml::Vector2i dim(W * SS, H * SS);
	if (!s.ctx) {
		if (!g_rr) g_rr = new SoftRender(dim.x, dim.y);
		s.ctx = Rml::CreateContext(s.name, dim, g_rr);
		if (!s.ctx) { logf("[menu] CreateContext failed"); return false; }
		s.ctx->SetDensityIndependentPixelRatio((float)SS);
	} else if (s.ctx->GetDimensions() != dim) s.ctx->SetDimensions(dim);
	if (reload) {
		if (s.doc) { s.doc->Close(); s.doc = NULL; s.ctx->Update(); }
		s.doc = s.ctx->LoadDocumentFromMemory(msurf_rml(s, els, cls, font), "menu.rml");
		if (!s.doc) { logf("[menu] the RML did not load (skin '%s')", skin.c_str()); s.frame.clear(); return false; }
		s.doc->Show();
	}
	s.els.swap(els);
	rml_frame(s.ctx, W, H, s.base, &s, reload ? NULL : &dmg);
	if (!glass_dib(s.dc, s.dib, s.bits, s.dw, s.dh, W, H) || s.base.size() != (size_t)W * H) return false;
	memcpy(s.bits, s.base.data(), s.base.size() * 4);
	const double ms = glass_ms() - t0;
	if (!s.renders) s.msFirst = ms;
	s.renders++; s.ms += ms; if (ms > s.msMax) s.msMax = ms;
	if (!reload) s.partial++;
	if (drew) *drew = true;
	return true;
}

static void msurf_dump(const MSurf &s, const char *file, const char *cls, float font, bool on = g_menuDump)
{
	if (!on) return;
	const std::string p = std::string(g_gameDir) + "\\" + file, rml = msurf_rml(s, s.els, cls, font);
	png_write(p + ".png", s.bits, s.W, s.H);
	HANDLE f = CreateFileA((p + ".rml").c_str(), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	if (f != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(f, rml.data(), (DWORD)rml.size(), &wr, NULL); CloseHandle(f); }
	float worst = 0; int n = 0;
	for (const GEl &e : s.els) {
		Rml::Element *el = s.doc ? s.doc->GetElementById(e.id) : NULL;
		if (!el) continue;
		const Rml::Vector2f at = el->GetAbsoluteOffset(Rml::BoxArea::Border), sz = el->GetBox().GetSize(Rml::BoxArea::Border);
		worst = std::max({worst, std::fabs(at.x / SS - e.r.left), std::fabs(at.y / SS - e.r.top),
		                  std::fabs((at.x + sz.x) / SS - e.r.right), std::fabs((at.y + sz.y) / SS - e.r.bottom)});
		n++;
	}
	logf("[menu] %s: frame %u, %dx%d, align: %d items, worst %.2f px off", file, s.renders, s.W, s.H, n, worst);
}

static MSurf g_bar;
static std::vector<UINT> g_barState;
static RECT g_barRc = {0, 0, 0, 0};

static bool bar_draw(HWND h, HDC dc, int item, UINT state)
{
	HMENU bar = GetMenu(h);
	MENUBARINFO mb{}; mb.cbSize = sizeof(mb);
	RECT wr; POINT c0{0, 0};
	if (!bar || IsIconic(h) || !GetMenuBarInfo(h, OBJID_MENU, 0, &mb) || !GetWindowRect(h, &wr) || !ClientToScreen(h, &c0)) return false;
	const int W = mb.rcBar.right - mb.rcBar.left, barH = mb.rcBar.bottom - mb.rcBar.top, line = c0.y - mb.rcBar.bottom;
	if (W <= 0 || barH <= 0) return false;
	const int H = barH + (line > 0 && line <= 2 ? line : 0), n = GetMenuItemCount(bar);
	if (n < 0 || n > MENU_ITEMS_MAX) return false;
	if ((int)g_barState.size() != n) g_barState.assign((size_t)n, ODS_NOACCEL);
	if (item >= 0 && item < n) g_barState[(size_t)item] = state;
	const float font = menu_font();
	std::vector<GEl> els;
	for (int i = 0; i < n; i++) {
		RECT r; MItem it;
		if (!GetMenuItemRect(h, bar, (UINT)i, &r) || !menu_item(bar, i, it)) return false;
		if (it.type & (MFT_OWNERDRAW | MFT_BITMAP)) return false;
		OffsetRect(&r, -mb.rcBar.left, -mb.rcBar.top);
		const UINT st = g_barState[(size_t)i];
		GEl e;
		e.id = sfmt("b%d", i); e.r = r;
		e.cls = std::string("g-bi") + ((st & ODS_SELECTED) ? " open" : (st & ODS_HOTLIGHT) ? " hover" : "") +
		        ((st & (ODS_GRAYED | ODS_DISABLED)) ? " disabled" : "") + ((st & ODS_INACTIVE) ? " away" : "");
		e.inner = "<span>" + glass_rml_text(it.text, true, !(st & ODS_NOACCEL)) + "</span>";
		e.style = box_style(r, 0, 0) + fit_style(plain_text(it.text, true), r.right - r.left - 8, 0, font, true, false);
		els.push_back(std::move(e));
	}
	bool drew = false;
	if (!msurf_draw(g_bar, current_skin(), W, H, font, "g-bar", els, &drew)) return false;
	if (drew) {
		for (size_t i = 0; i < g_bar.base.size(); i++) {
			const unsigned s = g_bar.bits[i], inv = 255 - (s >> 24);
			if (inv) g_bar.bits[i] = 0xFF000000u | ((((s >> 16) & 255) + inv) << 16) | ((((s >> 8) & 255) + inv) << 8) | ((s & 255) + inv);
		}
		msurf_dump(g_bar, "SkinzMenuBar", "g-bar", font);
		if (g_bar.renders == 1) logf("[menu] bar: %d items, %dx%d px, skin '%s', first frame %.1f ms", n, W, H, g_bar.skin.c_str(), g_bar.msFirst);
	}
	g_barRc = mb.rcBar; OffsetRect(&g_barRc, -wr.left, -wr.top);
	RECT to{0, 0, W, barH};
	if (item >= 0 && item < n) to = g_bar.els[(size_t)item].r;
	GdiFlush();
	return BitBlt(dc, g_barRc.left + to.left, g_barRc.top + to.top, to.right - to.left, to.bottom - to.top, g_bar.dc, to.left, to.top, SRCCOPY) != FALSE;
}

static bool bar_draw_guarded(HWND h, HDC dc, int item, UINT state)
{
	bool ok = false;
	g_glassBusy = true;
	__try { ok = bar_draw(h, dc, item, state); }
	__except (glass_filter(GetExceptionInformation())) { ok = false; }
	g_glassBusy = false;
	return ok;
}

static bool menubar_msg(HWND h, UINT m, LPARAM l, LRESULT *r)
{
	if ((m != MSG_UAHDRAWMENU && m != MSG_UAHDRAWMENUITEM) || !g_menuOn || g_barOff || !l) return false;
	const UahDrawItem *d = m == MSG_UAHDRAWMENUITEM ? (const UahDrawItem *)l : NULL;
	const UahMenu *u = d ? &d->um : (const UahMenu *)l;
	if (u->menu != GetMenu(h) || !u->dc || g_glassBusy) return false;
	if (!bar_draw_guarded(h, u->dc, d ? d->pos : -1, d ? d->dis.itemState : 0)) {
		logf("[menu] the bar could not be drawn: it stays stock from now on");
		g_barOff = g_barRepaint = true;
		return false;
	}
	*r = TRUE;
	return true;
}

static void menubar_line(HWND h)
{
	if (!g_menuOn || g_barOff || !g_bar.bits || !GetMenu(h) || IsIconic(h)) return;
	const int barH = g_barRc.bottom - g_barRc.top, extra = g_bar.H - barH;
	if (extra <= 0) return;
	HDC dc = GetWindowDC(h);
	if (!dc) return;
	BitBlt(dc, g_barRc.left, g_barRc.bottom, g_bar.W, extra, g_bar.dc, 0, barH, SRCCOPY);
	ReleaseDC(h, dc);
}

struct MIcon { RECT at; HBITMAP bmp; bool dim; std::string id; };
struct MPop { HWND menu = NULL, ov = NULL; HMENU m = NULL; MSurf s; std::vector<MIcon> icons; POINT org{0, 0}; bool shown = false; double born = 0; float font = 12.f;
              std::set<std::string> pics; };
static std::map<HWND, MPop *> g_pops;
static unsigned g_popSeq = 0, g_popCount = 0;

static bool menu_icon_px(HBITMAP b, Rml::Colourb ink, std::vector<unsigned> &px, int &w, int &h)
{
	BITMAP bm{};
	if (!GetObjectA(b, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0 || bm.bmWidth > 64 || abs(bm.bmHeight) > 64) return false;
	w = bm.bmWidth; h = abs(bm.bmHeight);
	px.assign((size_t)w * h, 0);
	BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
	HDC dc = GetDC(NULL);
	const int got = GetDIBits(dc, b, 0, (UINT)h, px.data(), &bi, DIB_RGB_COLORS);
	ReleaseDC(NULL, dc);
	if (got != h) return false;
	bool alpha = false;
	if (bm.bmBitsPixel == 32) for (unsigned v : px) alpha = alpha || (v >> 24);
	for (unsigned &v : px) {
		if (bm.bmBitsPixel == 1) v = (v & 0xFFFFFF) ? 0u : 0xFF000000u | (ink.red << 16) | (ink.green << 8) | ink.blue;
		else if (!alpha) v |= 0xFF000000u;
	}
	return true;
}

static std::string pop_refuse(HWND w, HMENU m)
{
	RECT wr; GetWindowRect(w, &wr);
	const int n = GetMenuItemCount(m);
	if (n <= 0) return "no items";
	if (n > MENU_ITEMS_MAX) return "too many items";
	for (int i = 0; i < n; i++) {
		MItem it; RECT r;
		if (!menu_item(m, i, it)) return "an item could not be read";
		if (it.type & MFT_OWNERDRAW) return "items its owner draws";
		if (it.type & MFT_BITMAP) return "bitmap items";
		if (it.bmp && ((UINT_PTR)it.bmp < 16 || it.bmp == (HBITMAP)-1)) return "system pictures";
		if (!GetMenuItemRect(w, m, (UINT)i, &r)) return "Windows does not say where its items are";
		if (r.left < wr.left || r.top < wr.top || r.right > wr.right || r.bottom > wr.bottom) return "too tall for the screen: it scrolls";
	}
	return std::string();
}

static bool pop_tick(MPop &p)
{
	if (!IsWindow(p.menu) || !IsWindowVisible(p.menu)) {
		if (p.shown) { ShowWindow(p.ov, SW_HIDE); p.shown = false; }
		return true;
	}
	RECT wr; GetWindowRect(p.menu, &wr);
	const int W = wr.right - wr.left, H = wr.bottom - wr.top, n = GetMenuItemCount(p.m);
	if (n <= 0 || n > MENU_ITEMS_MAX || W <= 0 || H <= 0) return false;
	std::vector<MItem> items((size_t)n);
	LONG col = MENU_ICON_COL;
	for (int i = 0; i < n; i++) {
		if (!menu_item(p.m, i, items[(size_t)i])) return false;
		BITMAP bm{};
		HBITMAP pic;
		if (menu_banner(items[(size_t)i], &pic)) continue;
		if (items[(size_t)i].bmp && GetObjectA(items[(size_t)i].bmp, sizeof(bm), &bm) && bm.bmWidth <= 64) col = std::max(col, bm.bmWidth + 8);
	}
	GUITHREADINFO gti{}; gti.cbSize = sizeof(gti); GetGUIThreadInfo(GetCurrentThreadId(), &gti);
	const bool accel = !(gti.hwndMenuOwner && (SendMessageA(gti.hwndMenuOwner, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL));
	std::vector<GEl> els; std::vector<MIcon> icons;
	for (int i = 0; i < n; i++) {
		const MItem &it = items[(size_t)i]; RECT r;
		if (!GetMenuItemRect(p.menu, p.m, (UINT)i, &r)) return false;
		OffsetRect(&r, -wr.left, -wr.top);
		GEl e; e.id = sfmt("m%d", i); e.r = r; e.style = box_style(r, 0, 0);
		if (it.type & MFT_SEPARATOR) { e.cls = "g-msep"; e.inner = "<div class=\"g-mline\"></div>"; els.push_back(std::move(e)); continue; }
		const bool dim = (it.state & MFS_DISABLED) != 0, def = (it.state & MFS_DEFAULT) != 0;
		e.cls = std::string("g-mi") + ((it.state & MFS_HILITE) ? " hover" : "") + (dim ? " disabled" : "") + (def ? " default" : "") +
		        ((it.state & MFS_CHECKED) ? (it.type & MFT_RADIOCHECK) ? " radio" : " on" : "");
		HBITMAP pic;
		if (menu_banner(it, &pic)) {
			const float f = glass_fit(plain_text(it.text, true), r.right - r.left - 40, 0, p.font * MENU_BANNER_FONT_PCT / 100.f, true, false);
			const std::string src = sfmt("skinzmenu:%s:%p", p.s.name.c_str(), (void *)pic);
			e.cls += " banner";
			e.inner = (pic ? "<div class=\"g-mpic\" style=\"decorator: image(" + src + " cover);\"></div>" : std::string()) +
			          sfmt("<div class=\"g-mlabel\" style=\"font-size:%.1fdp;\"><span class=\"g-mmark\"></span>", f) + glass_rml_text(it.text, true, accel) + "</div>";
			if (it.sub) e.inner += "<div class=\"g-marrow\"></div>";
			if (pic) p.pics.insert(src);
			els.push_back(std::move(e));
			continue;
		}
		const std::string all = plain_text(it.text, true) + (it.accel.empty() ? "" : "    " + it.accel);
		e.style += fit_style(all, r.right - r.left - col - (it.sub ? 18 : 8), 0, p.font, def, false);
		e.inner = sfmt("<div class=\"g-mmark\" style=\"width:%lddp;\"></div><div class=\"g-mtext\">", col) + glass_rml_text(it.text, true, accel) + "</div>";
		if (!it.accel.empty()) e.inner += "<div class=\"g-mkey\">" + glass_rml_text(it.accel, false, false) + "</div>";
		if (it.sub) e.inner += "<div class=\"g-marrow\"></div>";
		if (it.bmp) {
			e.cls += " pic";
			BITMAP bm{}; GetObjectA(it.bmp, sizeof(bm), &bm);
			const LONG bw = bm.bmWidth, bh = abs(bm.bmHeight), x = r.left + (col - bw) / 2, y = (r.top + r.bottom - bh) / 2;
			icons.push_back(MIcon{RECT{x, y, x + bw, y + bh}, it.bmp, dim, e.id});
		}
		els.push_back(std::move(e));
	}
	bool drew = false;
	if (!msurf_draw(p.s, current_skin(), W, H, p.font, "g-menu", els, &drew)) return false;
	bool same = icons.size() == p.icons.size();
	for (size_t i = 0; same && i < icons.size(); i++) same = icons[i].bmp == p.icons[i].bmp && EqualRect(&icons[i].at, &p.icons[i].at) && icons[i].dim == p.icons[i].dim;
	const bool moved = wr.left != p.org.x || wr.top != p.org.y;
	p.icons.swap(icons);
	if (!drew && same && !moved && p.shown) return true;
	p.org = POINT{wr.left, wr.top};
	if (!same && !drew) memcpy(p.s.bits, p.s.base.data(), p.s.base.size() * 4);
	for (const MIcon &ic : p.icons) {
		std::vector<unsigned> px; int w = 0, h = 0;
		Rml::Element *el = p.s.doc->GetElementById(ic.id);
		const Rml::Colourb ink = el ? el->GetComputedValues().color() : Rml::Colourb(0, 0, 0, 255);
		if (!menu_icon_px(ic.bmp, ink, px, w, h)) continue;
		for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
			const LONG dx = ic.at.left + x, dy = ic.at.top + y;
			if (dx < 0 || dy < 0 || dx >= W || dy >= H) continue;
			unsigned s = px[(size_t)y * w + x];
			if (ic.dim) s = ((s >> 1) & 0x7F7F7F7Fu);
			const unsigned inv = 255 - (s >> 24); unsigned &d = p.s.bits[(size_t)dy * W + dx];
			const unsigned a = (s >> 24) + (d >> 24) * inv / 255, rr = ((s >> 16) & 255) + ((d >> 16) & 255) * inv / 255,
			               g = ((s >> 8) & 255) + ((d >> 8) & 255) * inv / 255, b = (s & 255) + (d & 255) * inv / 255;
			d = (std::min(a, 255u) << 24) | (std::min(rr, 255u) << 16) | (std::min(g, 255u) << 8) | std::min(b, 255u);
		}
	}
	if (drew) msurf_dump(p.s, "SkinzMenu", "g-menu", p.font);
	SIZE size{W, H}; POINT src{0, 0}; BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	if (!UpdateLayeredWindow(p.ov, NULL, &p.org, &size, p.s.dc, &src, 0, &bf, ULW_ALPHA)) { logf("[menu] UpdateLayeredWindow failed (%lu)", GetLastError()); return false; }
	if (!p.shown) { ShowWindow(p.ov, SW_SHOWNOACTIVATE); p.shown = true; }
	return true;
}

static bool pop_tick_guarded(MPop *p)
{
	bool ok = false;
	g_glassBusy = true;
	__try { ok = pop_tick(*p); }
	__except (glass_filter(GetExceptionInformation())) { ok = false; }
	g_glassBusy = false;
	return ok;
}

static void pop_close(HWND menu)
{
	auto it = g_pops.find(menu);
	if (it == g_pops.end()) return;
	MPop *p = it->second;
	g_pops.erase(it);
	if (p->ov) { SetWindowLongPtrA(p->ov, GWLP_USERDATA, 0); KillTimer(p->ov, 1); if (IsWindow(p->ov)) DestroyWindow(p->ov); }
	if (g_popCount <= 20 || p->s.msMax > 50)
		logf("[menu] popup closed: %u renders (%u partial), first %.1f ms, avg %.1f, longest %.1f", p->s.renders, p->s.partial, p->s.msFirst,
		     p->s.renders ? p->s.ms / p->s.renders : 0.0, p->s.msMax);
	msurf_free(p->s);
	for (const std::string &src : p->pics) Rml::ReleaseTexture(src);
	delete p;
}

static LRESULT CALLBACK pop_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	SkScope t(SK_GLASS);
	MPop *p = (MPop *)GetWindowLongPtrA(h, GWLP_USERDATA);
	switch (m) {
	case WM_TIMER:
		if (p && !g_glassBusy && !pop_tick_guarded(p)) { logf("[menu] a popup could not be drawn: shown stock"); pop_close(p->menu); }
		return 0;
	case WM_NCHITTEST: return HTTRANSPARENT;
	case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
	case WM_DESTROY: if (p) { p->ov = NULL; pop_close(p->menu); } return 0;
	}
	return DefWindowProcA(h, m, w, l);
}

static void pop_open(HWND w)
{
	if (g_pops.count(w)) pop_close(w);
	HMENU m = (HMENU)SendMessageA(w, MSG_MN_GETHMENU, 0, 0);
	if (!m || !IsMenu(m)) return;
	const std::string why = pop_refuse(w, m);
	if (!why.empty()) {
		if (g_menuStock[why]++ == 0) logf("[menu] a popup of %d items is left stock: %s", GetMenuItemCount(m), why.c_str());
		return;
	}
	static bool registered = false;
	if (!registered) {
		WNDCLASSA wc{}; wc.lpfnWndProc = pop_wndproc; wc.hInstance = g_selfMod; wc.lpszClassName = MENU_CLS;
		registered = RegisterClassA(&wc) != 0;
		if (!registered) { logf("[menu] RegisterClass failed (%lu)", GetLastError()); return; }
	}
	MPop *p = new MPop;
	p->menu = w; p->m = m; p->s.name = sfmt("menu-%u", ++g_popSeq); p->born = glass_ms(); p->font = menu_font();
	p->ov = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, MENU_CLS, "", WS_POPUP,
	                        0, 0, 1, 1, w, NULL, g_selfMod, NULL);
	if (!p->ov) { logf("[menu] CreateWindowEx failed (%lu)", GetLastError()); delete p; return; }
	DWORD corner = 1  , border = 0xFFFFFFFE  ;
	DwmSetWindowAttribute(p->ov, 33, &corner, sizeof(corner));
	DwmSetWindowAttribute(p->ov, 34, &border, sizeof(border));
	SetWindowLongPtrA(p->ov, GWLP_USERDATA, (LONG_PTR)p);
	g_pops[w] = p; g_popCount++;
	if (!pop_tick_guarded(p)) { logf("[menu] a popup could not be drawn: shown stock"); pop_close(w); return; }
	SetTimer(p->ov, 1, MENU_TICK_MS, NULL);
	if (g_popCount <= 20) logf("[menu] popup of %d items, %dx%d px: skin '%s' on screen %.1f ms after Windows opened it", GetMenuItemCount(m), p->s.W, p->s.H, p->s.skin.c_str(), glass_ms() - p->born);
}

static void menu_event_impl(DWORD ev, HWND h)
{
	if (ev == EVENT_SYSTEM_MENUPOPUPSTART) { pop_open(h); return; }
	if (ev == EVENT_SYSTEM_MENUPOPUPEND || ev == EVENT_OBJECT_HIDE) { pop_close(h); return; }
	if (ev == EVENT_OBJECT_FOCUS) {
		auto it = g_pops.find(h);
		if (it != g_pops.end() && !pop_tick_guarded(it->second)) pop_close(h);
	}
}

static void menu_event_guarded(DWORD ev, HWND h)
{
	__try { menu_event_impl(ev, h); }
	__except (glass_filter(GetExceptionInformation())) { g_glassBusy = false; }
}

static void CALLBACK menu_event(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG, DWORD, DWORD)
{
	SkScope t(SK_EVENT);
	if (!h || GetCurrentThreadId() != g_uiThread) return;
	if (ev == EVENT_OBJECT_HIDE && obj != OBJID_WINDOW) return;
	if (ev != EVENT_SYSTEM_MENUPOPUPSTART && g_pops.empty()) return;
	if (g_glassBusy) return;
	menu_event_guarded(ev, h);
}

extern "C" __declspec(dllexport) int __cdecl Skinz_MenuPictures(void) { return 1; }

static bool menu_skin_time(FILETIME *t)
{
	WIN32_FILE_ATTRIBUTE_DATA a{};
	if (!GetFileAttributesExA((std::string(g_resDir) + "\\skin.txt").c_str(), GetFileExInfoStandard, &a)) return false;
	*t = a.ftLastWriteTime;
	return true;
}

static void CALLBACK menu_watch(HWND, UINT, UINT_PTR, DWORD)
{
	SkScope t(SK_TIMER);
	FILETIME now{0, 0};
	if (menu_skin_time(&now) && CompareFileTime(&now, &g_menuSkinTime)) { g_menuSkinTime = now; g_barRepaint = true; }
	if (g_barRepaint && IsWindow(g_menuGame)) { g_barRepaint = false; DrawMenuBar(g_menuGame); }
}

static void menu_start(HWND game)
{
	g_menuGame = game;
	if (flag_file("_NoMenuSkin")) { logf("[menu] skin off (flag _NoMenuSkin): the menu bar and popups stay stock"); DrawMenuBar(game); return; }
	g_uiThread = GetWindowThreadProcessId(game, NULL);
	if (!g_selfMod) g_selfMod = mod_of((const void *)&menu_start);
	g_menuDump = flag_file("_DumpMenu");
	g_bar.name = "menu-bar";
	menu_skin_time(&g_menuSkinTime);
	const DWORD pid = GetCurrentProcessId();
	g_menuHook[0] = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPEND, g_selfMod, menu_event, pid, 0, WINEVENT_INCONTEXT);
	g_menuHook[1] = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, g_selfMod, menu_event, pid, 0, WINEVENT_INCONTEXT);
	g_menuHook[2] = SetWinEventHook(EVENT_OBJECT_HIDE, EVENT_OBJECT_HIDE, g_selfMod, menu_event, pid, 0, WINEVENT_INCONTEXT);
	g_menuWatch = SetTimer(NULL, 0, MENU_WATCH_MS, menu_watch);
	g_menuOn = true;
	logf("[menu] on: the menu bar and the popups are skinned; popup hooks %s/%s/%s", g_menuHook[0] ? "open+close" : "NONE", g_menuHook[1] ? "highlight" : "NONE", g_menuHook[2] ? "hide" : "NONE");
	DrawMenuBar(game);
}

static void menu_stop(void)
{
	for (HWINEVENTHOOK &k : g_menuHook) if (k) { UnhookWinEvent(k); k = NULL; }
	if (g_menuWatch) { KillTimer(NULL, g_menuWatch); g_menuWatch = 0; }
	while (!g_pops.empty()) pop_close(g_pops.begin()->first);
	if (g_bar.renders) logf("[menu] bar: %u renders (%u partial), avg %.1f ms, longest %.1f ms; %u popups", g_bar.renders, g_bar.partial, g_bar.ms / g_bar.renders, g_bar.msMax, g_popCount);
	g_menuOn = false;
}
