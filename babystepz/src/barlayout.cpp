#include "barlayout.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")

const char *const BAR_BUTTON_NAMES[BAR_BUTTONS] = { "mic", "adopt", "photo", "settings", "house", "babies", "good", "bad", "wink" };
static const char *const PIC_KEYS[BARPIC_COUNT] = { "picture", "over", "down", "gray", "on" };
#define BAR_MAX_W 2000
#define BAR_MAX_H 1000

bool bar_image(const std::string &bytes, BarImage *out)
{
	using namespace Gdiplus; using namespace Gdiplus::DllExports;
	static ULONG_PTR token; GdiplusStartupInput in; HGLOBAL g; IStream *st = NULL; GpBitmap *b = NULL; UINT w = 0, h = 0; BitmapData d; bool ok = false;
	*out = BarImage();
	if (bytes.empty() || (!token && GdiplusStartup(&token, &in, NULL) != Ok) || (g = GlobalAlloc(GMEM_MOVEABLE, bytes.size())) == NULL) return false;
	memcpy(GlobalLock(g), bytes.data(), bytes.size()); GlobalUnlock(g);
	if (CreateStreamOnHGlobal(g, TRUE, &st) != S_OK) { GlobalFree(g); return false; }
	if (GdipCreateBitmapFromStream(st, &b) == Ok && b) {
		if (GdipGetImageWidth(b, &w) == Ok && GdipGetImageHeight(b, &h) == Ok && w && h && w <= BAR_MAX_W && h <= BAR_MAX_H) {
			Rect r(0, 0, (INT)w, (INT)h); memset(&d, 0, sizeof(d));
			if (GdipBitmapLockBits(b, &r, ImageLockModeRead, PixelFormat32bppPARGB, &d) == Ok) {
				out->w = (int)w; out->h = (int)h; out->px.resize((size_t)w * h);
				for (UINT y = 0; y < h; y++) memcpy(&out->px[(size_t)y * w], (const BYTE *)d.Scan0 + (ptrdiff_t)y * d.Stride, w * 4);
				GdipBitmapUnlockBits(b, &d); ok = true;
			}
		}
		GdipDisposeImage(b);
	}
	st->Release();
	return ok;
}

static std::string trim(const std::string &s)
{
	size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
	return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
static bool rect_of(const std::string &v, RECT *r)
{
	int x, y, w, h; char more;
	if (sscanf(v.c_str(), "%d , %d , %d , %d %c", &x, &y, &w, &h, &more) != 4 || w < 1 || h < 1 || w > BAR_MAX_W || h > BAR_MAX_H || abs(x) > BAR_MAX_W || abs(y) > BAR_MAX_H) return false;
	r->left = x; r->top = y; r->right = x + w; r->bottom = y + h;
	return true;
}
static bool color_of(const std::string &v, COLORREF *c)
{
	unsigned n; char more;
	if (v.size() != 6 || v.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos || sscanf(v.c_str(), "%x%c", &n, &more) != 1) return false;
	*c = RGB(n >> 16 & 255, n >> 8 & 255, n & 255);
	return true;
}
static bool plain_name(const std::string &v) { return !v.empty() && v.find("..") == std::string::npos && v.find_first_of(":/\\*?\"<>|") == std::string::npos; }

bool bar_layout_read(const std::string &text, BarOpen open, void *ctx, BarLayout *out, std::string *log, std::string *why)
{
	enum { NOWHERE, BAR, TEXT, BUTTON } in = NOWHERE; BarLook *b = NULL; int nr = 0; bool named = false; BarLayout l; std::string bytes;
	auto picture = [&](const std::string &v, BarImage *im) {
		if (!plain_name(v)) { *log += "\"" + v + "\" is not the name of a file beside the layout\n"; return false; }
		l.files.push_back(v);
		if (!open(ctx, v.c_str(), &bytes)) { *log += v + " isn't there\n"; return false; }
		if (!bar_image(bytes, im)) { *log += v + " is not a picture that can be used\n"; return false; }
		return true;
	};
	for (size_t i = 0; i < text.size();) {
		size_t e = text.find('\n', i); if (e == std::string::npos) e = text.size();
		const std::string line = trim(text.substr(i, e - i)); i = e + 1; nr++;
		auto unknown = [&]() { *log += "line " + std::to_string(nr) + " is left out: " + line + "\n"; };
		if (line.empty() || line[0] == ';') continue;
		if (line[0] == '[') {
			const std::string s = line.back() == ']' ? trim(line.substr(1, line.size() - 2)) : "";
			in = NOWHERE; b = NULL;
			if (!_stricmp(s.c_str(), "bar")) in = BAR;
			else if (!_stricmp(s.c_str(), "text")) in = TEXT;
			else if (!_strnicmp(s.c_str(), "button ", 7)) for (int k = 0; k < BAR_BUTTONS; k++) if (!_stricmp(trim(s.substr(7)).c_str(), BAR_BUTTON_NAMES[k])) { in = BUTTON; b = &l.b[k]; }
			if (in == NOWHERE) unknown();
			continue;
		}
		const size_t q = line.find('='); const std::string k = trim(line.substr(0, q)), v = q == std::string::npos ? "" : trim(line.substr(q + 1)); bool ok = false;
		auto is = [&](const char *name) { return _stricmp(k.c_str(), name) == 0; };
		if (in == NOWHERE || q == std::string::npos) { unknown(); continue; }
		if (in == BAR) {
			char more; int x, y;
			if (is("picture")) { picture(v, &l.bar); named = ok = true; }
			else if (is("place") && (ok = sscanf(v.c_str(), "%d , %d %c", &x, &y, &more) == 2)) { l.place.x = x; l.place.y = y; }
		} else if (in == TEXT) {
			if (is("at")) l.hasText = ok = rect_of(v, &l.text);
			else if (is("color")) ok = color_of(v, &l.color);
			else if (is("hint")) ok = color_of(v, &l.hint);
			else if (is("name")) ok = color_of(v, &l.name);
			else if (is("says")) { l.hintText = v; ok = true; }
			else if (is("font")) { const size_t c = v.rfind(','); const int px = c == std::string::npos ? 0 : atoi(v.c_str() + c + 1); if (c && px >= 6 && px <= 72) { l.font = trim(v.substr(0, c)); l.fontPx = px; ok = true; } }
		} else {
			if (is("at")) b->there = ok = rect_of(v, &b->at);
			else if (is("shape")) { b->round = _stricmp(v.c_str(), "box") != 0; ok = !b->round || !_stricmp(v.c_str(), "round"); }
			else if (is("tip")) { b->tip = v; ok = true; }
			else for (int p = 0; p < BARPIC_COUNT; p++) if (is(PIC_KEYS[p])) { if (!v.empty()) picture(v, &b->pic[p]); ok = true; }
		}
		if (!ok) unknown();
	}
	if (!named) picture("babybar.png", &l.bar);
	if (l.bar.empty()) { *why = "it has no picture of the bar"; return false; }
	*out = l;
	return true;
}

BarImage bar_fit(const BarImage &im, int maxW, int maxH)
{
	const double by = im.empty() ? 1.0 : std::min(1.0, std::min((double)maxW / im.w, (double)maxH / im.h)); BarImage o;
	if (im.empty() || by >= 1.0) return im;
	o.w = std::max(1, (int)(im.w * by)); o.h = std::max(1, (int)(im.h * by)); o.px.resize((size_t)o.w * o.h);
	for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) {
		const int x0 = x * im.w / o.w, x1 = std::max(x0 + 1, (x + 1) * im.w / o.w), y0 = y * im.h / o.h, y1 = std::max(y0 + 1, (y + 1) * im.h / o.h); unsigned s[4] = { 0, 0, 0, 0 }, n = 0;
		for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++, n++) { const DWORD p = im.at(u, v); for (int i = 0; i < 4; i++) s[i] += p >> (8 * i) & 255; }
		o.px[(size_t)y * o.w + x] = s[3] / n << 24 | s[2] / n << 16 | s[1] / n << 8 | s[0] / n;
	}
	return o;
}

static bool in_shape(const BarLook &b, int x, int y)
{
	const RECT &r = b.at;
	if (x < r.left || y < r.top || x >= r.right || y >= r.bottom) return false;
	if (!b.round) return true;
	const double w = r.right - r.left, h = r.bottom - r.top, dx = (x + 0.5 - r.left - w / 2) / (w / 2), dy = (y + 0.5 - r.top - h / 2) / (h / 2);
	return dx * dx + dy * dy <= 1.0;
}

int bar_hit(const BarLayout &l, int x, int y)
{
	for (int i = 0; i < BAR_BUTTONS; i++) if (l.b[i].there && in_shape(l.b[i], x, y)) return i;
	if (l.hasText && x >= l.text.left && x < l.text.right && y >= l.text.top && y < l.text.bottom) return BAR_TEXT;
	return l.bar.at(x, y) >> 24 ? BAR_BACK : BAR_NOTHING;
}

static DWORD mix(DWORD p, int gray, int toWhite, int keep)
{
	const int a = p >> 24; int c[3] = { (int)(p >> 16 & 255), (int)(p >> 8 & 255), (int)(p & 255) };
	const int y = (c[0] * 77 + c[1] * 151 + c[2] * 28) >> 8;
	for (int i = 0; i < 3; i++) { c[i] += (y - c[i]) * gray / 256; c[i] += (a - c[i]) * toWhite / 256; c[i] = std::min(a, c[i] * keep / 256); }
	return (DWORD)a << 24 | c[0] << 16 | c[1] << 8 | c[2];
}
static DWORD shade(DWORD p, int button, bool ownOn, BarState s)
{
	if (s.base == BARBASE_GRAY) return mix(p, 256, 118, 256);
	if (button == BAR_MIC && s.base == BARBASE_NORMAL && !ownOn) p = mix(p, 130, 0, 205);
	if (s.press == BARPRESS_OVER) p = mix(p, 0, 72, 256);
	if (s.press == BARPRESS_DOWN) p = mix(p, 0, 0, 200);
	return p;
}
static DWORD over(DWORD top, DWORD under)
{
	const unsigned ia = 255 - (top >> 24); DWORD r = 0;
	for (int i = 0; i < 32; i += 8) r |= std::min<DWORD>(255, (top >> i & 255) + ((under >> i & 255) * ia + 127) / 255) << i;
	return r;
}

void bar_compose(const BarLayout &l, const BarState st[BAR_BUTTONS], BarImage *out)
{
	*out = l.bar;
	for (int i = 0; i < BAR_BUTTONS; i++) {
		const BarLook &b = l.b[i]; BarState s = st[i]; const bool ownOn = !b.pic[BARPIC_ON].empty(); const BarImage *im = &b.pic[BARPIC_NORMAL]; bool made = true;
		const int push = s.base != BARBASE_GRAY && s.press == BARPRESS_DOWN ? 1 : 0;
		if (!b.there) continue;
		if (s.base == BARBASE_GRAY) { if (!b.pic[BARPIC_GRAY].empty()) { im = &b.pic[BARPIC_GRAY]; made = false; } }
		else if (s.base == BARBASE_ON && ownOn) { im = &b.pic[BARPIC_ON]; made = s.press != BARPRESS_NONE; }
		else if (s.base == BARBASE_NORMAL && s.press == BARPRESS_OVER && !b.pic[BARPIC_OVER].empty()) { im = &b.pic[BARPIC_OVER]; made = false; }
		else if (s.base == BARBASE_NORMAL && s.press == BARPRESS_DOWN && !b.pic[BARPIC_DOWN].empty()) { im = &b.pic[BARPIC_DOWN]; made = false; }
		if (im->empty()) {
			for (int y = std::max(0L, b.at.top); y < std::min((LONG)out->h, b.at.bottom); y++) for (int x = std::max(0L, b.at.left); x < std::min((LONG)out->w, b.at.right); x++) {
				if (!in_shape(b, x, y)) continue;
				const bool from = push && in_shape(b, x - 1, y - 1);
				out->px[(size_t)y * out->w + x] = shade(from ? l.bar.at(x - 1, y - 1) : l.bar.at(x, y), i, ownOn, s);
			}
			continue;
		}
		const int x0 = (b.at.left + b.at.right - im->w) / 2 + (made ? push : 0), y0 = (b.at.top + b.at.bottom - im->h) / 2 + (made ? push : 0);
		for (int y = std::max(0, y0); y < std::min(out->h, y0 + im->h); y++) for (int x = std::max(0, x0); x < std::min(out->w, x0 + im->w); x++) {
			DWORD p = im->at(x - x0, y - y0), &q = out->px[(size_t)y * out->w + x];
			if (made) p = shade(p, i, ownOn, s);
			q = over(p, q);
		}
	}
}
