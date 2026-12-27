#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include "closetsort.h"
#include "bytepatch.h"
#include "closetsort_pins.h"

enum Mode { M_GAME, M_COLOR, M_CATEGORY, M_FIRST_COLOR, M_FIRST_CAT };

#define MAX_ITEMS     20000
#define MAX_FILE_LINES 40

struct File { bool seen, read; DWORD size; FILETIME when; ClothesTags t; };
struct Live { void *closet; std::vector<int> cur; std::vector<std::string> path; };

static ClosetSortEnv g_e;
static bool          g_on;
static Mode          g_mode = M_GAME;
static int           g_color;
static char          g_cat[CT_CAT_LEN];
static char          g_value[CT_CAT_LEN + 16] = "game";
static BytePatch     g_pLoad, g_pKill;
static void         *g_contLoad, *g_contKill;
static std::vector<Live>           g_live;
static std::map<std::string, File> g_files;
static std::vector<std::string>    g_menuCats;
static ClosetSortStats g_st;
static int           g_fileLines;

static void lg(const char *fmt, ...)
{
	char b[700]; va_list ap;
	if (!g_e.log) return;
	va_start(ap, fmt); _vsnprintf_s(b, sizeof(b), _TRUNCATE, fmt, ap); va_end(ap);
	g_e.log("%s", b);
}

static bool no(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (!why || !cap) return false;
	va_start(ap, fmt); _vsnprintf_s(why, cap, _TRUNCATE, fmt, ap); va_end(ap);
	return false;
}

static bool parse_value(const char *v, Mode *m, int *color, char *cat, unsigned cap)
{
	ClothesTags t; char b[CT_CAT_LEN + 32];
	while (*v == ' ' || *v == '\t') v++;
	if (!_stricmp(v, "game"))     { *m = M_GAME; return true; }
	if (!_stricmp(v, "color"))    { *m = M_COLOR; return true; }
	if (!_stricmp(v, "category")) { *m = M_CATEGORY; return true; }
	if (!_strnicmp(v, "color:", 6)) {
		_snprintf_s(b, sizeof(b), _TRUNCATE, "[Colors]\n%s", v + 6); closettags_parse(b, (unsigned)strlen(b), &t);
		if (t.nColors != 1 || t.badColors) return false;
		*m = M_FIRST_COLOR; *color = t.color[0]; return true;
	}
	if (!_strnicmp(v, "category:", 9)) {
		_snprintf_s(b, sizeof(b), _TRUNCATE, "[Category]\n,%s", v + 9); closettags_parse(b, (unsigned)strlen(b), &t);
		if (t.nCats != 1) return false;
		*m = M_FIRST_CAT; _snprintf_s(cat, cap, _TRUNCATE, "%s", t.cat[0]); return true;
	}
	return false;
}

static bool take_value(const char *v)
{
	Mode m; int c = 0; char cat[CT_CAT_LEN] = "";
	if (!v || !parse_value(v, &m, &c, cat, sizeof(cat))) return false;
	g_mode = m; g_color = c; memcpy(g_cat, cat, sizeof(cat));
	if (m == M_FIRST_COLOR) _snprintf_s(g_value, sizeof(g_value), _TRUNCATE, "color:%s", CT_COLOR_NAME[c]);
	else if (m == M_FIRST_CAT) _snprintf_s(g_value, sizeof(g_value), _TRUNCATE, "category:%s", cat);
	else _snprintf_s(g_value, sizeof(g_value), _TRUNCATE, "%s", m == M_COLOR ? "color" : m == M_CATEGORY ? "category" : "game");
	return true;
}

const char *closetsort_value(void) { return g_value; }

static bool is_clothing(const char *rec) { return *(const short *)rec >= CS_CLOTHING_FROM; }

static std::string rec_text(const char *rec, unsigned at, unsigned cap)
{
	const char *s = rec + at, *e = (const char *)memchr(s, 0, cap);
	return e ? std::string(s, e) : std::string();
}

static bool file_line(void) { return g_fileLines < MAX_FILE_LINES && ++g_fileLines; }

static const ClothesTags &tags_of(const char *rec)
{
	static const ClothesTags none = {};
	std::string rel = rec_text(rec, CS_REC_PATH, CS_REC_PATH_LEN), key; char full[1400], why[200] = "";
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (rel.empty() || !is_clothing(rec)) return none;
	full[0] = 0; g_e.fullPath(rel.c_str(), full);
	key = full; CharLowerBuffA(&key[0], (DWORD)key.size());
	memset(&a, 0, sizeof(a)); GetFileAttributesExA(full, GetFileExInfoStandard, &a);
	File &f = g_files[key];
	if (f.seen && f.size == a.nFileSizeLow && !CompareFileTime(&f.when, &a.ftLastWriteTime)) return f.t;
	f.seen = true; f.size = a.nFileSizeLow; f.when = a.ftLastWriteTime;
	f.read = (g_e.readTags ? g_e.readTags : closettags_read)(full, &f.t, why, sizeof(why));
	if (f.read) g_st.filesRead++; else g_st.filesUnread++;
	if (!f.read) { memset(&f.t, 0, sizeof(f.t)); if (file_line()) lg("closet sort: %s counts as having no tags: %s", rel.c_str(), why); }
	else if (f.t.badColors && file_line()) lg("closet sort: %s: %d word(s) in [Colors] are none of the twelve colors (the first is \"%s\"); left out", rel.c_str(), f.t.badColors, f.t.firstBad);
	if (f.t.catsLeftOut && file_line()) lg("closet sort: %s: only the first %d categories are used (%d more are left out)", rel.c_str(), CT_MAX_CATS, f.t.catsLeftOut);
	return f.t;
}

static int by_color(const ClothesTags &a, const ClothesTags &b)
{
	int i;
	if (!a.nColors || !b.nColors) return (a.nColors ? 0 : 1) - (b.nColors ? 0 : 1);
	for (i = 0; i < a.nColors && i < b.nColors; i++) if (a.color[i] != b.color[i]) return a.color[i] - b.color[i];
	return a.nColors - b.nColors;
}

static int by_category(const ClothesTags &a, const ClothesTags &b)
{
	int r;
	if (!a.nCats != !b.nCats) return a.nCats ? -1 : 1;
	r = a.nCats ? _stricmp(a.cat[0], b.cat[0]) : 0;
	return r ? r : by_color(a, b);
}

static int in_order(const ClothesTags &a, const ClothesTags &b)
{
	int x, y;
	switch (g_mode) {
	case M_COLOR:    return by_color(a, b);
	case M_CATEGORY: return by_category(a, b);
	case M_FIRST_COLOR:
		x = closettags_color_at(a, g_color); y = closettags_color_at(b, g_color);
		if ((x < 0) != (y < 0)) return x < 0 ? 1 : -1;
		return x != y ? x - y : by_color(a, b);
	case M_FIRST_CAT:
		x = closettags_has_cat(a, g_cat); y = closettags_has_cat(b, g_cat);
		if (x != y) return y - x;
		return x ? by_color(a, b) : by_category(a, b);
	default:         return 0;
	}
}

struct View { char *rec; void **pic; unsigned char *fresh; int n; int *wait; int nWait; };

static bool room(const void *p, unsigned n)
{
	const char *a = (const char *)p, *end = a + n; MEMORY_BASIC_INFORMATION m;
	if (!n) return true;
	if (!p || end < a) return false;
	while (a < end) {
		if (!VirtualQuery(a, &m, sizeof(m)) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || !(m.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) return false;
		a = (const char *)m.BaseAddress + m.RegionSize;
	}
	return true;
}

static bool view(void *closet, View *v, char *why, unsigned cap)
{
	char *c = (char *)closet; int nPic, nFresh;
	if (!room(c, CS_FRESH + 8)) return no(why, cap, "its memory cannot be read");
	v->rec = *(char **)(c + CS_RECS);            v->n = *(int *)(c + CS_RECS + 4);
	v->pic = *(void ***)(c + CS_PICS);           nPic = *(int *)(c + CS_PICS + 4);
	v->fresh = *(unsigned char **)(c + CS_FRESH); nFresh = *(int *)(c + CS_FRESH + 4);
	v->wait = *(int **)(c + CS_WAITS);           v->nWait = *(int *)(c + CS_WAITS + 4);
	if (v->n < 0 || v->n > MAX_ITEMS || nPic != v->n || nFresh != v->n) return no(why, cap, "it has %d items, %d pictures and %d marks", v->n, nPic, nFresh);
	if (!room(v->rec, (unsigned)v->n * CS_STRIDE) || !room(v->pic, (unsigned)v->n * 4u) || !room(v->fresh, (unsigned)v->n)) return no(why, cap, "its lists cannot be read");
	if (v->nWait < 0 || v->nWait > 4096 || !room(v->wait, (unsigned)v->nWait * 4u)) v->nWait = 0;
	return true;
}

struct ByTags {
	const std::vector<const ClothesTags *> *t;
	bool operator()(int a, int b) const { return in_order(*(*t)[a], *(*t)[b]) < 0; }
};

static bool arrange(Live &l, char *why, unsigned cap)
{
	View v; int i, n, colored = 0, sorted = 0; DWORD t0 = GetTickCount(); unsigned files = g_st.filesRead + g_st.filesUnread;
	if (!view(l.closet, &v, why, cap)) return false;
	n = v.n;
	if (n != (int)l.cur.size()) return no(why, cap, "it has %d items now and had %d when it loaded", n, (int)l.cur.size());
	std::vector<int> next(n), at(n); std::vector<const ClothesTags *> tags(n);
	for (i = 0; i < n; i++) {
		const char *r = v.rec + (unsigned)i * CS_STRIDE;
		if (rec_text(r, CS_REC_PATH, CS_REC_PATH_LEN) != l.path[l.cur[i]]) return no(why, cap, "item %d is not the one that was there", i);
		at[l.cur[i]] = i; next[i] = i;
	}
	if (g_mode != M_GAME) {
		for (i = 0; i < n; i++) {
			tags[i] = &tags_of(v.rec + (unsigned)at[i] * CS_STRIDE);
			if (tags[i]->nColors) colored++;
			if (tags[i]->nCats) sorted++;
		}
		ByTags less = { &tags };
		std::stable_sort(next.begin(), next.end(), less);
	}
	if (next != l.cur && n) {
		std::vector<char> rec((size_t)n * CS_STRIDE); std::vector<void *> pic(n); std::vector<unsigned char> fresh(n);
		for (i = 0; i < n; i++) {
			int from = at[next[i]];
			memcpy(&rec[(size_t)i * CS_STRIDE], v.rec + (unsigned)from * CS_STRIDE, CS_STRIDE); pic[i] = v.pic[from]; fresh[i] = v.fresh[from];
		}
		memcpy(v.rec, &rec[0], rec.size()); memcpy(v.pic, &pic[0], (size_t)n * sizeof(void *)); memcpy(v.fresh, &fresh[0], (size_t)n);
		l.cur.swap(next);
	}
	g_st.sorts++;
	if (g_mode == M_GAME) lg("closet sort: %d items in the game's order", n);
	else lg("closet sort: %d items in the order \"%s\" (%d have [Colors], %d have [Category]; %u files read, %lu ms)", n, g_value, colored, sorted,
	        g_st.filesRead + g_st.filesUnread - files, GetTickCount() - t0);
	return true;
}

typedef bool (__fastcall *DirtyRect)(void *self, void *, const void *rect, unsigned on);
typedef bool (__fastcall *DirtyAll)(void *self, void *, unsigned on);
static void first_page(void *closet)
{
	char *c = (char *)closet; void **vt = *(void ***)closet; View v; char why[8];
	*(int *)(c + CS_PAGE) = 0;
	if (view(closet, &v, why, sizeof(why)) && v.nWait) memset(v.wait, 0, (size_t)v.nWait * 4u);
	((DirtyRect)vt[CS_SLOT_DIRTY_RECT])(closet, 0, c + CS_RECT, 1);
	((DirtyAll)vt[CS_SLOT_DIRTY])(closet, 0, 1);
}

static void forget(void *closet)
{
	size_t i;
	for (i = 0; i < g_live.size(); i++) if (g_live[i].closet == closet) { g_live.erase(g_live.begin() + i); return; }
}

static void refused(const char *why)
{
	if (g_st.refused++ < 8) lg("closet sort: a closet is left as the game filled it: %s", why);
}

static void loaded(void *closet)
{
	View v; Live l; char why[200] = ""; int i; bool clothes = false;
	forget(closet);
	if (!view(closet, &v, why, sizeof(why))) { refused(why); return; }
	for (i = 0; i < v.n && !clothes; i++) clothes = is_clothing(v.rec + (unsigned)i * CS_STRIDE);
	if (!clothes) return;
	g_st.loads++;
	l.closet = closet;
	for (i = 0; i < v.n; i++) { l.cur.push_back(i); l.path.push_back(rec_text(v.rec + (unsigned)i * CS_STRIDE, CS_REC_PATH, CS_REC_PATH_LEN)); }
	g_live.push_back(l);
	if (g_mode != M_GAME && !arrange(g_live.back(), why, sizeof(why))) { refused(why); forget(closet); }
}

static void __fastcall kill_seen(void *closet)
{
	__try { forget(closet); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("closet sort: exception 0x%08X forgetting a closet", GetExceptionCode()); }
}

static void load_seen(void *closet)
{
	__try { loaded(closet); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("closet sort: exception 0x%08X; this closet is not sorted", GetExceptionCode()); kill_seen(closet); }
}

__declspec(naked) static void kill_stub(void)
{
	__asm {
		push ecx
		call kill_seen
		pop  ecx
		push ebp
		mov  ebp, esp
		sub  esp, 0x3C
		jmp  dword ptr [g_contKill]
	}
}

__declspec(naked) static void load_stock(void)
{
	__asm {
		push ebp
		mov  ebp, esp
		push -1
		jmp  dword ptr [g_contLoad]
	}
}
typedef void (__fastcall *FnLoad)(void *self, void *);

static void __fastcall load_hook(void *closet, void *)
{
	((FnLoad)(void *)load_stock)(closet, 0);
	load_seen(closet);
}

static bool jump(BytePatch *p, unsigned char *at, const unsigned char *stock, unsigned len, const void *to, char *why, unsigned cap)
{
	int rel = (int)((const unsigned char *)to - (at + 5));
	memset(p, 0, sizeof(*p));
	p->at = at; p->stock = stock; p->len = len;
	memcpy(p->wanted, stock, len);
	p->wanted[0] = 0xE9; memcpy(p->wanted + 1, &rel, 4);
	if (len > 5) memset(p->wanted + 5, 0x90, len - 5);
	return bytepatch_install(*p, why, cap);
}

bool closetsort_install(const ClosetSortEnv &e, const char *value, char *why, unsigned cap)
{
	if (g_on) return no(why, cap, "it is already on");
	if (!e.load || !e.kill || !e.downloads || !e.fullPath) return no(why, cap, "something it needs was not given");
	g_e = e;
	if (!take_value(value && *value ? value : "game")) {
		take_value("game");
		lg("closet sort: closet_sort=%s is none of game, color, category, color:<one of the twelve> or category:<a name>; the game's order is used", value);
	}
	g_contLoad = e.load + sizeof(EXPECT_CS_Load); g_contKill = e.kill + sizeof(EXPECT_CS_Kill);
	if (!jump(&g_pKill, e.kill, EXPECT_CS_Kill, sizeof(EXPECT_CS_Kill), (const void *)kill_stub, why, cap)) return false;
	if (!jump(&g_pLoad, e.load, EXPECT_CS_Load, sizeof(EXPECT_CS_Load), (const void *)load_hook, why, cap)) { bytepatch_remove(g_pKill); return false; }
	g_on = true;
	return true;
}

bool closetsort_installed(void) { return g_on; }
bool closetsort_holds(char *why, unsigned cap) { return bytepatch_holds(g_pLoad, why, cap) && bytepatch_holds(g_pKill, why, cap); }

void closetsort_remove(void)
{
	if (g_pLoad.installed) bytepatch_remove(g_pLoad);
	if (g_pKill.installed) bytepatch_remove(g_pKill);
	g_on = false; g_live.clear(); g_files.clear(); g_menuCats.clear(); g_fileLines = 0;
	memset(&g_st, 0, sizeof(g_st)); memset(&g_e, 0, sizeof(g_e)); take_value("game");
}

static void rearrange(void)
{
	size_t i; char why[200];
	for (i = 0; i < g_live.size(); ) {
		why[0] = 0;
		if (arrange(g_live[i], why, sizeof(why))) first_page(g_live[i++].closet);
		else { refused(why); g_live.erase(g_live.begin() + i); }
	}
}

bool closetsort_set(const char *value)
{
	char before[sizeof(g_value)];
	if (!g_on) return false;
	memcpy(before, g_value, sizeof(before));
	if (!take_value(value)) return false;
	if (g_e.save && strcmp(before, g_value)) g_e.save(g_value);
	lg("closet sort: the order is now \"%s\"; %d clothes closet(s) loaded", g_value, (int)g_live.size());
	__try { rearrange(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("closet sort: exception 0x%08X putting the closets in order", GetExceptionCode()); }
	return true;
}

void closetsort_stats(ClosetSortStats *s) { *s = g_st; s->live = (int)g_live.size(); }

struct NoCase { bool operator()(const std::string &a, const std::string &b) const { return _stricmp(a.c_str(), b.c_str()) < 0; } };
struct Tally { int color[CT_COLORS]; std::map<std::string, int, NoCase> cat; };

static void tally(Tally *t)
{
	const char *rec = *(const char *const *)g_e.downloads; int n = *((const int *)g_e.downloads + 1), i, k;
	memset(t->color, 0, sizeof(t->color));
	if (n <= 0 || n > MAX_ITEMS || !room(rec, (unsigned)n * CS_STRIDE)) return;
	for (i = 0; i < n; i++, rec += CS_STRIDE) {
		const ClothesTags &c = tags_of(rec);
		for (k = 0; k < c.nColors; k++) t->color[c.color[k]]++;
		for (k = 0; k < c.nCats; k++) t->cat[c.cat[k]]++;
	}
}

static void add(HMENU m, UINT id, const char *text, int count, bool checked)
{
	char b[160]; unsigned n = 0;
	for (; *text && n < 100; text++) { b[n++] = *text; if (*text == '&') b[n++] = '&'; }
	b[n] = 0;
	if (count >= 0) _snprintf_s(b + n, sizeof(b) - n, _TRUNCATE, " (%d)", count);
	AppendMenuA(m, MF_STRING | (count == 0 ? MF_GRAYED : 0), id, b);
	if (checked) CheckMenuRadioItem(m, id, id, id, MF_BYCOMMAND);
}

static void fill(HMENU m)
{
	Tally t; HMENU c, k; int i; std::map<std::string, int, NoCase>::const_iterator p;
	while (GetMenuItemCount(m) > 0) if (!DeleteMenu(m, 0, MF_BYPOSITION)) return;
	tally(&t);
	add(m, CSORT_ID_GAME, CSORT_ITEM_GAME, -1, g_mode == M_GAME);
	add(m, CSORT_ID_COLOR, CSORT_ITEM_COLOR, -1, g_mode == M_COLOR);
	add(m, CSORT_ID_CATEGORY, CSORT_ITEM_CATEGORY, -1, g_mode == M_CATEGORY);
	AppendMenuA(m, MF_SEPARATOR, 0, NULL);
	c = CreatePopupMenu(); k = CreatePopupMenu();
	if (!c || !k) { if (c) DestroyMenu(c); if (k) DestroyMenu(k); return; }
	for (i = 0; i < CT_COLORS; i++) {
		char b[16]; _snprintf_s(b, sizeof(b), _TRUNCATE, "%s", CT_COLOR_NAME[i]); b[0] = (char)(b[0] - 'a' + 'A');
		add(c, CSORT_ID_FIRST_COLOR + (UINT)i, b, t.color[i], g_mode == M_FIRST_COLOR && g_color == i);
	}
	g_menuCats.clear();
	for (p = t.cat.begin(); p != t.cat.end() && g_menuCats.size() < CSORT_MAX_MENU_CATS; ++p) {
		add(k, CSORT_ID_FIRST_CAT + (UINT)g_menuCats.size(), p->first.c_str(), p->second, g_mode == M_FIRST_CAT && !_stricmp(p->first.c_str(), g_cat));
		g_menuCats.push_back(p->first);
	}
	if (g_menuCats.empty()) AppendMenuA(k, MF_STRING | MF_GRAYED, CSORT_ID_FIRST_CAT, CSORT_NO_CATS);
	AppendMenuA(m, MF_POPUP | MF_STRING | (g_mode == M_FIRST_COLOR ? MF_CHECKED : 0), (UINT_PTR)c, CSORT_SUB_COLOR);
	AppendMenuA(m, MF_POPUP | MF_STRING | (g_mode == M_FIRST_CAT ? MF_CHECKED : 0), (UINT_PTR)k, CSORT_SUB_CAT);
}

void closetsort_menu_fill(HMENU m)
{
	if (!g_on || !m) return;
	__try { fill(m); }
	__except (EXCEPTION_EXECUTE_HANDLER) { lg("closet sort: exception 0x%08X filling the submenu", GetExceptionCode()); }
}

bool closetsort_command(UINT id)
{
	char v[sizeof(g_value)];
	if (id == CSORT_ID_GAME) return closetsort_set("game");
	if (id == CSORT_ID_COLOR) return closetsort_set("color");
	if (id == CSORT_ID_CATEGORY) return closetsort_set("category");
	if (id >= CSORT_ID_FIRST_COLOR && id < CSORT_ID_FIRST_COLOR + CT_COLORS) { _snprintf_s(v, sizeof(v), _TRUNCATE, "color:%s", CT_COLOR_NAME[id - CSORT_ID_FIRST_COLOR]); return closetsort_set(v); }
	if (id >= CSORT_ID_FIRST_CAT && id - CSORT_ID_FIRST_CAT < g_menuCats.size()) { _snprintf_s(v, sizeof(v), _TRUNCATE, "category:%s", g_menuCats[id - CSORT_ID_FIRST_CAT].c_str()); return closetsort_set(v); }
	return false;
}
