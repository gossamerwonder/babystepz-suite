#include "nightscene.h"
#include "nightscene_pins.h"
#include "waitlist.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#define CLEAR_INDEX 253u
#define NAME_BYTES  0x80u

typedef void           (__fastcall *FnArea)(void *area, void *);
typedef void          *(__fastcall *FnLock)(void *block, void *, int, int);
typedef void           (__fastcall *FnUnlock)(void *block, void *);
typedef unsigned char *(__fastcall *FnGetBits)(void *strip, void *, int frame);
typedef void           (__fastcall *FnSetDirty)(void *stage, void *, int all);
typedef void          *(__fastcall *FnFileList)(void *list, void *, HINSTANCE, HINSTANCE);

struct Res   { const unsigned char *p; unsigned n; };
struct Strip { std::string name; Res head; std::vector<unsigned char> night; unsigned tell; };
struct Put   { char *film, *block; const Strip *strip; std::vector<unsigned char> was; };
struct Shown {
	void *area = NULL;
	bool soon = false;
	bool own = false;
	std::string path, key;
	std::string bitmap;
	bool recolor = false; unsigned char to[256], whole[256];
	std::vector<Strip> strips;
	std::string kept;
};

static NightSceneEnv    g_env;
static bool             g_on, g_arriving, g_inside;
static Shown            g_s;
static std::vector<Put> g_puts;
static struct { void *area; std::vector<std::string> keys; } g_bad;
static bool is_bad(void *area, const std::string &key) { if (g_bad.area == area) for (size_t i = 0; i < g_bad.keys.size(); i++) if (g_bad.keys[i] == key) return true; return false; }
static void now_bad(void *area, const std::string &key) { if (g_bad.area != area || g_bad.keys.size() > 99) g_bad.keys.clear(); g_bad.area = area; g_bad.keys.push_back(key); }

static bool refuse(char *why, unsigned cap, const char *text) { if (why && cap) { _snprintf(why, cap - 1, "%s", text); why[cap - 1] = 0; } return false; }
static void *lock(void *block) { return ((FnLock)g_env.at(VA_Ns_Lock))(block, NULL, 0, 0); }
static void unlock(void *block) { ((FnUnlock)g_env.at(VA_Ns_Unlock))(block, NULL); }
static unsigned block_size(const char *block) { return *(const unsigned *)(block + OFF_Ns_BlockSize); }
static HMODULE module_of(const void *p)
{
	HMODULE m = NULL;
	return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &m) ? m : NULL;
}
static bool written(const std::string &path, FILETIME *t)
{
	WIN32_FILE_ATTRIBUTE_DATA d;
	if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
	*t = d.ftLastWriteTime; return true;
}

struct File { HMODULE h; explicit File(const std::string &p) : h(LoadLibraryExA(p.c_str(), NULL, LOAD_LIBRARY_AS_DATAFILE)) {} ~File() { if (h) FreeLibrary(h); } };

static Res res(HMODULE h, const char *name, const char *type)
{
	Res r = { NULL, 0 }; HRSRC f = FindResourceA(h, name, type); HGLOBAL g = f ? LoadResource(h, f) : NULL;
	if (g && (r.p = (const unsigned char *)LockResource(g)) != NULL) r.n = SizeofResource(h, f);
	return r;
}
static int at2(const unsigned char *p) { return *(const short *)p; }
static int at4(const unsigned char *p) { return *(const int *)p; }

struct Bmp { const unsigned char *px, *table; unsigned n, colors; int w, h; };
static bool bmp(const Res &r, Bmp *b)
{
	if (!r.p || r.n < 54 || r.p[0] != 'B' || r.p[1] != 'M' || at2(r.p + 28) != 8 || at4(r.p + 30) != 0) return false;
	b->colors = at4(r.p + 46) ? (unsigned)at4(r.p + 46) & 0xFFFFu : 256u; b->table = r.p + 54;
	const unsigned off = 54u + 4u * b->colors; b->w = at4(r.p + 18); b->h = at4(r.p + 22);
	if (at4(r.p + 14) != 40 || b->w <= 0 || b->w > 8192 || b->h == 0 || abs(b->h) > 8192 || off > r.n) return false;
	b->px = r.p + off; b->n = ((unsigned)(b->w + 3) & ~3u) * (unsigned)abs(b->h);
	return b->n <= r.n - off;
}
static bool backdrop(HMODULE h, char *name, unsigned cap, Bmp *b)
{
	return LoadStringA(h, NS_STRING_BACKDROP, name, (int)cap) > 0 && bmp(res(h, name, "BMP"), b);
}
static const unsigned char *colors(HMODULE h)
{
	const Res r = res(h, "PALETTE", "BMP");
	return r.p && r.n >= 54 + 0x400 && r.p[0] == 'B' && r.p[1] == 'M' && at2(r.p + 28) == 8 ? r.p + 54 : g_env.at(VA_Ns_Colors);
}
static unsigned nearest(const unsigned char *c, unsigned own, const unsigned char *day, bool whole)
{
	unsigned best = own, least = ~0u;
	for (unsigned k = 0; k < 256 && least; k++) {
		const unsigned j = (own + k) & 255u; const int b = c[0] - day[j * 4], g = c[1] - day[j * 4 + 1], r = c[2] - day[j * 4 + 2]; const unsigned d = (unsigned)(b * b + g * g + r * r);
		if (d < least && j != CLEAR_INDEX && !(whole && (j == 0 || j == 255))) { least = d; best = j; }
	}
	return best;
}
static bool match_colors(const unsigned char *night, const unsigned char *day, unsigned char *to)
{
	bool differ = false;
	for (unsigned i = 0; i < 256; i++) { to[i] = (unsigned char)(i == CLEAR_INDEX ? i : nearest(night + i * 4, i, day, false)); differ |= memcmp(night + i * 4, day + i * 4, 3) != 0; }
	return differ;
}
static bool match_backdrop(const Bmp &n, const unsigned char *night, const unsigned char *day, unsigned char *to)
{
	const unsigned char *game = g_env.at(VA_Ns_Colors), *cube = *(const unsigned char *const *)g_env.at(VA_Ns_Nearest);
	if (n.colors < 255 || n.colors > 256 || !cube) return false;
	for (unsigned i = 0; i < 256; i++) {
		const unsigned char *t = n.table + 4 * i; unsigned k = i;
		if (i == 0 || i == 255 || memcmp(t, game + 4 * i, 3)) k = i < n.colors ? cube[(unsigned)(t[0] & 0xF0) << 4 | (t[1] & 0xF0) | t[2] >> 4] : cube[0];
		to[i] = (unsigned char)nearest(night + k * 4, k, day, true);
	}
	return true;
}

static int pictures(const Res &h) { const int n = h.n >= 12 ? at2(h.p + 4) : 0; return n > 0 && h.n == 12u + 40u * n ? n : 0; }
static const unsigned char *picture(const Res &h, int i) { return h.p + 12 + 40 * i; }
static unsigned picture_bytes(const unsigned char *p) { const int w = at2(p + 4) - at2(p), h = at2(p + 6) - at2(p + 2); return w > 0 && h > 0 ? ((unsigned)(w + 3) & ~3u) * (unsigned)h : 0; }
static std::vector<std::pair<int, int> > groups(const Res &h, int n)
{
	std::vector<std::pair<int, int> > g;
	for (int i = 0; i < n; i++) if (i == 0 || picture(h, i)[16]) g.push_back(std::make_pair(i, 1)); else g.back().second++;
	return g;
}
static bool fit(const Res &dh, const Res &dp, const Res &nh, const Res &np, std::vector<unsigned char> *out)
{
	const int dn = pictures(dh), nn = pictures(nh);
	if (dh.n == nh.n && dp.n == np.n && memcmp(dh.p, nh.p, dh.n) == 0) { out->assign(np.p, np.p + np.n); return true; }
	if (!dn || !nn) return false;
	out->assign(dp.p, dp.p + dp.n);
	const std::vector<std::pair<int, int> > dg = groups(dh, dn), ng = groups(nh, nn);
	for (size_t a = 0; a < dg.size(); a++) {
		size_t b = 0;
		while (b < ng.size() && _strnicmp((const char *)picture(dh, dg[a].first) + 16, (const char *)picture(nh, ng[b].first) + 16, 12)) b++;
		if (b == ng.size()) return false;
		for (int k = 0; k < dg[a].second; k++) {
			const int last = dg[a].second - 1, m = ng[b].first + (last ? (k * (ng[b].second - 1) + last / 2) / last : 0);
			const unsigned char *d = picture(dh, dg[a].first + k), *n = picture(nh, m); const unsigned size = picture_bytes(d), from = (unsigned)at4(n + 36), to = (unsigned)at4(d + 36);
			if (!size || at2(d + 4) - at2(d) != at2(n + 4) - at2(n) || picture_bytes(n) != size || to > dp.n || size > dp.n - to || from > np.n || size > np.n - from) return false;
			memcpy(&(*out)[to], np.p + from, size);
		}
	}
	return true;
}

struct Mark { std::string key; SceneMark m; bool has; };
static Mark g_marks[2];

static const SceneMark *mark_of(Mark *k, HMODULE h, const std::string &path, const std::string &key)
{
	std::string log;
	if (!g_env.season) return NULL;
	if (k->key != key) {
		File f(h ? std::string() : path);
		k->key = key; k->has = scenemark_read(h ? h : f.h, g_env.at(VA_Ns_Colors), &k->m, &log);
		if (k->has) g_env.log("scene pictures: %s is made for Babystepz: %u season(s), %u backdrop line(s), %u animation line(s)", path.c_str(), (unsigned)k->m.seasons.size(), (unsigned)k->m.backdrops.size(), (unsigned)k->m.animations.size());
		for (size_t i = 0; i < log.size();) { size_t e = log.find('\n', i); if (e == std::string::npos) e = log.size(); g_env.log("scene pictures: %s: %s", path.c_str(), log.substr(i, e - i).c_str()); i = e + 1; }
	}
	return k->has ? &k->m : NULL;
}
static const SceneMark *own_mark(void *area, std::string *key)
{
	char p[MAX_PATH] = "", t[40]; const HMODULE m = module_of(*(void **)area);
	if (!m || m == module_of(g_env.at(VA_Ns_LoadBackground))) return NULL;
	GetModuleFileNameA(m, p, sizeof(p)); p[sizeof(p) - 1] = 0; _snprintf(t, sizeof(t) - 1, "%p|", (void *)m); t[sizeof(t) - 1] = 0;
	*key = std::string(t) + p;
	return mark_of(&g_marks[0], m, p, *key);
}

struct Want {
	std::string path, key, what;
	bool own = false, soon = false, plain = false, night = false;
	const SceneMark *mark = NULL; SceneLook look = { -1, false, SW_SUNNY };
};
static bool same(const std::string &a, const std::string &b) { return !_stricmp(a.c_str(), b.c_str()); }
static void pick(Want *w, const char *file, bool dark, const char *plainName)
{
	if (!w->mark) return;
	const SceneMark &m = *w->mark; std::string why, b; bool drawn; const std::vector<std::string> strips = scenemark_strips(m);
	w->look.season = g_env.season(m, file, &why); w->look.night = dark; w->look.weather = scenemark_weather(m, w->look.season, g_env.weather ? g_env.weather() : HW_SUNNY);
	b = scenemark_backdrop(m, w->look, &drawn); if (plainName && same(b, plainName)) b.clear();
	w->night = w->night || drawn; w->plain = plainName && b.empty(); w->key += "|" + b;
	for (size_t i = 0; i < strips.size(); i++) {
		std::string p; bool none = false;
		if (!scenemark_strip(m, strips[i], w->look, &p, &none) || (!none && same(p, strips[i]))) continue;
		w->key += "|" + strips[i] + "=" + p; w->plain = false;
	}
	w->what = std::string(w->look.season >= 0 ? m.seasons[(size_t)w->look.season].name + " (" + why + "), " : "") + (dark ? "night, " : "day, ") + scenemark_weather_name(w->look.weather);
}

struct Names { std::vector<std::string> v; };
static BOOL CALLBACK each_name(HMODULE, LPCSTR, LPSTR name, LONG_PTR p) { if (!IS_INTRESOURCE(name)) ((Names *)p)->v.push_back(name); return TRUE; }

static bool prepare(void *area, const Want &w, Shown *s, std::string *why)
{
	char t[400], dayName[50], nightName[50]; Bmp d, n; Names all; File f(w.own ? std::string() : w.path); const HMODULE day = module_of(*(void **)area), from = w.own ? day : f.h;
	const std::string picked = w.mark ? scenemark_backdrop(*w.mark, w.look) : std::string();
	if (!from) { _snprintf(t, sizeof(t) - 1, "it cannot be opened (error %lu)", GetLastError()); t[sizeof(t) - 1] = 0; *why = t; return false; }
	if (!day || !backdrop(day, dayName, sizeof(dayName), &d)) { *why = "the backdrop of the playscene itself was not found where it should be"; return false; }
	if (picked.empty() ? !backdrop(from, nightName, sizeof(nightName), &n) : !bmp(res(from, picked.c_str(), "BMP"), &n)) { *why = "it has no backdrop that can be used (a bitmap of 256 colors)"; return false; }
	if (d.w != n.w || d.h != n.h) { _snprintf(t, sizeof(t) - 1, "its backdrop is %dx%d, and the playscene's is %dx%d", n.w, n.h, d.w, d.h); t[sizeof(t) - 1] = 0; *why = t; return false; }
	s->bitmap = !picked.empty() ? picked : w.own ? "" : nightName;
	if (w.own && same(s->bitmap, dayName)) s->bitmap.clear();
	s->recolor = !w.own && g_env.palettes && g_env.palettes() && match_colors(colors(from), colors(day), s->to) && match_backdrop(n, colors(from), colors(day), s->whole);
	EnumResourceNamesA(day, "FLH", each_name, (LONG_PTR)&all);
	for (size_t i = 0; i < all.v.size(); i++) {
		const char *name = all.v[i].c_str(); std::string its; bool none = false; Strip x;
		if (!w.mark || !scenemark_strip(*w.mark, all.v[i], w.look, &its, &none)) its = all.v[i];
		if (w.own && !none && same(its, all.v[i])) continue;
		const Res dh = res(day, name, "FLH"), dp = res(day, name, "FLM"), nh = none ? dh : res(from, its.c_str(), "FLH"), np = none ? dp : res(from, its.c_str(), "FLM");
		if (!dh.p || !dp.p) continue;
		if (none) x.night.assign(dp.n, (unsigned char)CLEAR_INDEX);
		else if (!nh.p || !np.p || !fit(dh, dp, nh, np, &x.night)) { s->kept += (s->kept.empty() ? "" : ", ") + all.v[i]; continue; }
		if (s->recolor) for (size_t k = 0; k < x.night.size(); k++) x.night[k] = s->to[x.night[k]];
		for (x.tell = 0; x.tell < dp.n && x.night[x.tell] == dp.p[x.tell]; x.tell++) { }
		if (x.tell == dp.n) continue;
		x.name = all.v[i]; x.head = dh; s->strips.push_back(x);
	}
	return true;
}
static bool prepare_guarded(void *area, const Want &w, Shown *s, std::string *why)
{
	__try { return prepare(area, w, s, why); }
	__except (EXCEPTION_EXECUTE_HANDLER) { }
	*why = "it is damaged: reading it failed";
	return false;
}

static void films(char ***p, int *n) { *p = *(char ***)g_env.at(VA_Ns_Films); *n = *p ? *(int *)g_env.at(VA_Ns_Films + 4) : 0; }
static const Strip *strip_of(const char *film)
{
	const char *p = *(const char *const *)(film + OFF_Ns_FilmName), *b = p, *e;
	if (!p) return NULL;
	for (; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
	if ((e = strrchr(b, '.')) == NULL) e = p;
	for (size_t i = 0; i < g_s.strips.size(); i++) if (g_s.strips[i].name.size() == (size_t)(e - b) && !_strnicmp(b, g_s.strips[i].name.c_str(), e - b)) return &g_s.strips[i];
	return NULL;
}
static void everything_again(void)
{
	void *stage = *(void **)g_env.at(VA_Ns_Stage);
	if (stage) ((FnSetDirty)g_env.at(VA_Ns_SetDirty))(stage, NULL, 1);
}

static bool put(bool load)
{
	char **f; int n; bool changed = false;
	films(&f, &n);
	for (int k = 0; k < n; k++) {
		char *film = f[k], *block; Put *q = NULL; unsigned char *px, *head; bool same; const Strip *p = film ? strip_of(film) : NULL;
		if (!p) continue;
		const Strip &s = *p;
		if ((block = *(char **)(film + OFF_Ns_FilmPixels)) == NULL) {
			char strip[0x200] = { 0 };
			if (!load) continue;
			*(void **)(strip + OFF_Ns_FilmInStrip) = film;
			if (((FnGetBits)g_env.at(VA_Ns_GetBits))(strip, NULL, 0) == NULL || (block = *(char **)(film + OFF_Ns_FilmPixels)) == NULL) continue;
			unlock(block);
		}
		for (size_t j = 0; j < g_puts.size(); j++) if (g_puts[j].film == film) q = &g_puts[j];
		if (block_size(block) < s.night.size() || block_size(film) < s.head.n) continue;
		if ((px = (unsigned char *)lock(block)) == NULL) continue;
		if (!q || q->block != block || px[s.tell] != s.night[s.tell]) {
			head = (unsigned char *)lock(film); same = head && memcmp(head, s.head.p, s.head.n) == 0; if (head) unlock(film);
			if (same) {
				if (!q) { g_puts.push_back(Put()); q = &g_puts.back(); q->film = film; }
				q->block = block; q->strip = &s; q->was.assign(px, px + s.night.size());
				memcpy(px, &s.night[0], s.night.size()); changed = true;
			}
		}
		unlock(block);
	}
	return changed;
}
static bool put_back(void)
{
	char **f; int n; bool changed = false;
	films(&f, &n);
	for (size_t j = 0; j < g_puts.size(); j++) for (int k = 0; k < n; k++) {
		Put &q = g_puts[j]; unsigned char *px;
		if (f[k] != q.film || *(char **)(q.film + OFF_Ns_FilmPixels) != q.block || block_size(q.block) < q.was.size() || (px = (unsigned char *)lock(q.block)) == NULL) continue;
		if (memcmp(px, &q.strip->night[0], q.was.size()) == 0) { memcpy(px, &q.was[0], q.was.size()); changed = true; }
		unlock(q.block);
	}
	g_puts.clear();
	return changed;
}

static void stock(void *area) { ((FnArea)g_env.at(VA_Ns_LoadBackground))(area, NULL); }

static void stock_from(void *area, void *list, const char *name)
{
	void **files = (void **)((char *)area + OFF_Ns_AreaFiles), *wasFiles = *files; char *cell = (char *)area + OFF_Ns_AreaBitmap, wasName[NAME_BYTES];
	memcpy(wasName, cell, NAME_BYTES);
	__try { *files = list; strcpy(cell, name); stock(area); }
	__finally { *files = wasFiles; memcpy(cell, wasName, NAME_BYTES); }
}

static void recolor(HMODULE h)
{
	Bmp b; DWORD old;
	if (!bmp(res(h, g_s.bitmap.c_str(), "BMP"), &b) || !VirtualProtect((void *)b.table, (unsigned)(b.px - b.table) + b.n, PAGE_WRITECOPY, &old)) { g_env.log("night pictures: the backdrop's colors could not be matched (error %lu)", GetLastError()); return; }
	memcpy((void *)b.table, g_env.at(VA_Ns_Colors), b.colors * 4);
	for (unsigned i = 0; i < b.n; i++) ((unsigned char *)b.px)[i] = g_s.whole[b.px[i]];
}

static bool night_backdrop(void *area)
{
	static void *list; char name[NAME_BYTES];
	if (g_s.own) {
		_snprintf(name, sizeof(name) - 1, NS_BITMAP_FORMAT, g_s.bitmap.c_str(), g_s.bitmap.c_str()); name[sizeof(name) - 1] = 0;
		if (g_s.bitmap.empty()) stock(area); else stock_from(area, *(void **)((char *)area + OFF_Ns_AreaFiles), name);
		return true;
	}
	const HMODULE h = LoadLibraryExA(g_s.path.c_str(), NULL, LOAD_LIBRARY_AS_DATAFILE);
	if (!h) { g_env.log("night pictures: %s went away (error %lu)", g_s.path.c_str(), GetLastError()); return false; }
	if (g_s.recolor) recolor(h);
	if (!list) list = calloc(1, NS_LIST_BYTES + 4);
	_snprintf(name, sizeof(name) - 1, NS_BITMAP_FORMAT, g_s.bitmap.c_str(), g_s.bitmap.c_str()); name[sizeof(name) - 1] = 0;
	((FnFileList)g_env.at(VA_Ns_FileList))(list, NULL, h, NULL);
	stock_from(area, list, name);
	if (*(char **)((char *)list + OFF_Ns_ListNext) == (char *)list + 4) FreeLibrary(h);
	else { list = NULL; g_env.log("night pictures: the game still holds %s, so it stays open", g_s.path.c_str()); }
	return true;
}

static void arrive(void *area)
{
	g_arriving = true;
	__try { if (g_env.arriving) g_env.arriving(area); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_env.log("night pictures: exception 0x%08X on the way into a room", GetExceptionCode()); }
	g_arriving = false;
}
static void __fastcall load_backdrop(void *area, void *)
{
	if (g_on && !g_inside) arrive(area);
	if (!g_on || g_s.area != area) { stock(area); return; }
	if (night_backdrop(area)) return;
	put_back(); g_s = Shown();
	stock(area);
}

bool nightscene_room(void *area)
{
	bool ours = false;
	if (!g_on || !area) return false;
	__try {
		const HMODULE m = module_of(*(void **)area); const unsigned char *b = (const unsigned char *)m;
		if (!m || m == module_of(g_env.at(VA_Ns_LoadBackground))) return false;
		const IMAGE_DATA_DIRECTORY &dir = ((const IMAGE_NT_HEADERS32 *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew))->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		for (const IMAGE_IMPORT_DESCRIPTOR *d = (const IMAGE_IMPORT_DESCRIPTOR *)(b + dir.VirtualAddress); dir.VirtualAddress && d->Name; d++)
			for (void **cell = (void **)(b + d->FirstThunk); *cell; cell++) {
				DWORD old, tmp;
				if (*cell == (void *)&load_backdrop) ours = true;
				if (*cell != (void *)g_env.at(VA_Ns_LoadBackground) || !VirtualProtect(cell, sizeof(*cell), PAGE_READWRITE, &old)) continue;
				*cell = (void *)&load_backdrop; ours = true;
				VirtualProtect(cell, sizeof(*cell), old, &tmp);
			}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { ours = false; }
	return ours;
}

static void load_again(void *area)
{
	g_inside = true;
	__try { (*(FnArea **)area)[NS_SLOT_BACKDROP](area, NULL); }
	__finally { g_inside = false; }
}

static bool made_from(void *area, const std::string &rel)
{
	char held[0x110] = "";
	if (!g_env.offAreaPath) return false;
	__try { const char *p = (const char *)area + g_env.offAreaPath; if (strnlen(p, sizeof(held)) >= sizeof(held)) return false; strcpy(held, p); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	return waitlist_same(held, rel);
}

static std::vector<Want> wants(void *area, const char *file, bool dark, bool other)
{
	std::vector<Want> v; FILETIME t; char stamp[40], plainName[50] = ""; std::string rel; const std::string game = std::string(g_env.gameDir ? g_env.gameDir : "");
	if (g_env.others && file && *file) {
		Want w; bool there = false;
		if (dark && other) { w.path = game + "\\Resource\\Planner\\Night\\" + file; w.night = true; there = written(w.path, &t); }
		if (!there && waitlist_copy(g_env.gameDir, file, &rel) && !made_from(area, rel) && written(game + "\\" + rel, &t)) { w.path = game + "\\" + rel; w.soon = there = true; w.night = false; }
		if (!there) t.dwLowDateTime = t.dwHighDateTime = 0;
		if (!w.path.empty()) {
			_snprintf(stamp, sizeof(stamp) - 1, "|%08lX%08lX", t.dwHighDateTime, t.dwLowDateTime); stamp[sizeof(stamp) - 1] = 0;
			w.key = w.path + stamp; w.mark = there ? mark_of(&g_marks[1], NULL, w.path, w.key) : NULL;
			pick(&w, file, dark, NULL); v.push_back(w);
		}
	}
	Want own; own.own = own.plain = true;
	if ((own.mark = own_mark(area, &own.key)) != NULL) { LoadStringA(module_of(*(void **)area), NS_STRING_BACKDROP, plainName, sizeof(plainName)); pick(&own, file, dark, plainName); }
	v.push_back(own);
	return v;
}

int nightscene_show(void *area, const char *file, bool dark, bool other)
{
	std::string names, why; void *const was = g_s.area; bool back, found = false, told = false; Shown s; size_t i = 0;
	if (!g_on || !area) return 0;
	const std::vector<Want> v = wants(area, file, dark, other);
	for (; i < v.size(); i++) {
		const Want &w = v[i];
		if (w.plain) break;
		if (was == area && g_s.key == w.key) return NIGHTSCENE_SHOWN | (w.night ? NIGHTSCENE_NIGHT : 0);
		if (is_bad(area, w.key)) continue;
		s = Shown();
		if (!nightscene_room(area)) why = "the room does not load its backdrop the way playscenes do";
		else if (prepare_guarded(area, w, &s, &why)) { found = true; break; }
		now_bad(area, w.key); told = true;
		g_env.log("night pictures: %s cannot be used, so %s: %s", w.own ? (w.what + " of " + file).c_str() : w.path.c_str(), w.soon ? "the room keeps its own pictures until the next start" : "the day's stay", why.c_str());
	}
	if (!found && !was) return i < v.size() && v[i].night ? NIGHTSCENE_NIGHT : 0;

	const bool wasNight = !g_s.soon && !g_s.own;
	back = put_back(); g_s = Shown();
	if (found) {
		const Want &w = v[i];
		s.area = area; s.path = w.path; s.key = w.key; s.soon = w.soon; s.own = w.own; g_s = s; put(true);
		for (size_t k = 0; k < g_s.strips.size(); k++) names += (k ? ", " : "") + g_s.strips[k].name;
		g_env.log("night pictures: %s: %s are there now%s%s: the backdrop %s%s, the strips %s; as by day: %s", file, w.own ? "its own pictures" : w.soon ? "the pictures of the playscene that takes its place at the next start" : "the night's",
		          w.what.empty() ? "" : " for ", w.what.c_str(), g_s.bitmap.empty() ? "as it is" : g_s.bitmap.c_str(), g_s.recolor ? " (its colors matched to the day's palette)" : "", names.empty() ? "none" : names.c_str(), g_s.kept.empty() ? "nothing" : g_s.kept.c_str());
	}
	else if (!told) g_env.log("night pictures: the %s are back%s", wasNight ? "day's" : "room's own", was == area ? "" : " (another room)");
	if (!g_arriving && (found || was == area)) load_again(area);
	else if (back) everything_again();
	return (found ? NIGHTSCENE_SHOWN : 0) | (i < v.size() && v[i].night ? NIGHTSCENE_NIGHT : 0);
}

bool nightscene_own_night(void *area)
{
	std::string key; const SceneMark *m = g_on && area ? own_mark(area, &key) : NULL;
	return m && scenemark_has_night(*m);
}

void nightscene_tend(void)
{
	if (!g_on || !g_s.area || g_s.strips.empty()) return;
	__try { if (put(false)) everything_again(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_env.log("night pictures: exception 0x%08X; none are shown until the next start", GetExceptionCode()); g_on = false; }
}

static void put_back_guarded(void)
{
	__try { put_back(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_env.log("night pictures: exception 0x%08X while a room's own pictures were put back; none are shown until the next start", GetExceptionCode()); g_on = false; }
}
void nightscene_forget(void *area)
{
	if (!g_on || !area) return;
	if (g_bad.area == area) { g_bad.area = NULL; g_bad.keys.clear(); }
	g_marks[0].key.clear();
	if (g_s.area != area) return;
	put_back_guarded();
	g_s = Shown();
	g_env.log("night pictures: the room's own pictures are back before it is put away");
}

bool nightscene_install(const NightSceneEnv &env, char *why, unsigned cap)
{
	char t[300];
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.at || !env.log) return refuse(why, cap, "something it needs was not given");
	for (unsigned i = 0; i < sizeof(NS_PINS) / sizeof(NS_PINS[0]); i++)
		if (memcmp(env.at(NS_PINS[i].va), NS_PINS[i].bytes, NS_PINS[i].len)) { _snprintf(t, sizeof(t) - 1, "%08X is not what it was built against: %s", NS_PINS[i].va, NS_PINS[i].what); t[sizeof(t) - 1] = 0; return refuse(why, cap, t); }
	g_env = env; g_s = Shown(); g_puts.clear(); g_bad.area = NULL; g_bad.keys.clear(); g_marks[0].key.clear(); g_marks[1].key.clear(); g_arriving = g_inside = false;
	return g_on = true;
}

void nightscene_remove(void)
{
	if (g_on) { put_back(); g_s = Shown(); }
	g_on = false;
}
