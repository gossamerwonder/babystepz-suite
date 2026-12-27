#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

struct BarImage {
	int w = 0, h = 0; std::vector<DWORD> px;
	bool empty() const { return px.empty(); }
	DWORD at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0 : px[(size_t)y * w + x]; }
};

enum BarButton { BAR_MIC = 0, BAR_ADOPT, BAR_PHOTO, BAR_SETTINGS, BAR_HOUSE, BAR_BABIES, BAR_GOOD, BAR_BAD, BAR_WINK, BAR_BUTTONS };
enum { BAR_TEXT = BAR_BUTTONS, BAR_BACK = -1, BAR_NOTHING = -2 };
extern const char *const BAR_BUTTON_NAMES[BAR_BUTTONS];

enum BarPicture { BARPIC_NORMAL = 0, BARPIC_OVER, BARPIC_DOWN, BARPIC_GRAY, BARPIC_ON, BARPIC_COUNT };
struct BarLook {
	bool there = false, round = true;
	RECT at = { 0, 0, 0, 0 };
	std::string tip;
	BarImage pic[BARPIC_COUNT];
};
struct BarLayout {
	BarImage bar;
	POINT place = { 0, 0 };
	BarLook b[BAR_BUTTONS];
	bool hasText = false; RECT text = { 0, 0, 0, 0 };
	COLORREF color = RGB(30, 30, 30), hint = RGB(150, 150, 150), name = RGB(60, 90, 160);
	std::string font = "Tahoma", hintText = "type here"; int fontPx = 11;
	std::vector<std::string> files;
};

bool bar_image(const std::string &bytes, BarImage *out);
BarImage bar_fit(const BarImage &im, int maxW, int maxH);

typedef bool (*BarOpen)(void *ctx, const char *file, std::string *bytes);
bool bar_layout_read(const std::string &text, BarOpen open, void *ctx, BarLayout *out, std::string *log, std::string *why);

int bar_hit(const BarLayout &l, int x, int y);

enum BarBase { BARBASE_NORMAL = 0, BARBASE_GRAY, BARBASE_ON };
enum BarPress { BARPRESS_NONE = 0, BARPRESS_OVER, BARPRESS_DOWN };
struct BarState { BarBase base; BarPress press; };
void bar_compose(const BarLayout &l, const BarState st[BAR_BUTTONS], BarImage *out);
