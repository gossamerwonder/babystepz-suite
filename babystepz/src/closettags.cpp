#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "closettags.h"

const char *const CT_COLOR_NAME[CT_COLORS] = { "black", "gray", "white", "red", "orange", "yellow", "green", "blue", "purple", "pink", "tan", "brown" };

enum Section { SEC_NONE, SEC_COLORS, SEC_CATEGORY };

static bool is_blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f'; }

static bool word_is(const char *w, unsigned len, const char *want) { return strlen(want) == len && _strnicmp(w, want, len) == 0; }

int closettags_color(const char *word, unsigned len)
{
	int i;
	for (i = 0; i < CT_COLORS; i++) if (word_is(word, len, CT_COLOR_NAME[i])) return i;
	return word_is(word, len, "grey") ? 1 : -1;
}

int closettags_color_at(const ClothesTags &t, int color)
{
	int i;
	for (i = 0; i < t.nColors; i++) if (t.color[i] == color) return i;
	return -1;
}

bool closettags_has_cat(const ClothesTags &t, const char *cat)
{
	int i;
	for (i = 0; i < t.nCats; i++) if (_stricmp(t.cat[i], cat) == 0) return true;
	return false;
}

static void add_color_word(ClothesTags *t, const char *w, unsigned len)
{
	int c = closettags_color(w, len);
	if (c >= 0) { if (closettags_color_at(*t, c) < 0) t->color[t->nColors++] = (unsigned char)c; return; }
	if (t->badColors++ == 0) _snprintf_s(t->firstBad, sizeof(t->firstBad), _TRUNCATE, "%.*s", (int)len, w);
}

static void add_colors(ClothesTags *t, const char *s, unsigned len)
{
	unsigned i = 0, a;
	while (i < len) {
		while (i < len && (is_blank(s[i]) || strchr(",/&+|", s[i]))) i++;
		for (a = i; i < len && !is_blank(s[i]) && !strchr(",/&+|", s[i]); i++) {}
		if (i > a) add_color_word(t, s + a, i - a);
	}
}

static void add_cat(ClothesTags *t, const char *s, unsigned len)
{
	char b[CT_CAT_LEN]; unsigned i, n = 0;
	for (i = 0; i < len && n < sizeof(b) - 1; i++) {
		bool gap = (unsigned char)s[i] <= ' ';
		if (!gap) b[n++] = s[i];
		else if (n && b[n - 1] != ' ') b[n++] = ' ';
	}
	while (n && b[n - 1] == ' ') n--;
	b[n] = 0;
	if (!n || closettags_has_cat(*t, b)) return;
	if (t->nCats >= CT_MAX_CATS) { t->catsLeftOut++; return; }
	memcpy(t->cat[t->nCats++], b, n + 1);
}

static void add_cats(ClothesTags *t, const char *s, unsigned len)
{
	unsigned i, a = 0;
	for (i = 0; i <= len; i++) if (i == len || s[i] == ',') { add_cat(t, s + a, i - a); a = i + 1; }
}

static Section section_of(const char *s, unsigned len)
{
	const char *e = (const char *)memchr(s, ']', len); unsigned n;
	if (!e) return SEC_NONE;
	for (s++; s < e && is_blank(*s); s++) {}
	for (n = (unsigned)(e - s); n && is_blank(s[n - 1]); n--) {}
	return word_is(s, n, "Colors") ? SEC_COLORS : word_is(s, n, "Category") ? SEC_CATEGORY : SEC_NONE;
}

void closettags_parse(const char *text, unsigned len, ClothesTags *out)
{
	const char *p = text, *end = text ? text + len : NULL; Section sec = SEC_NONE; bool began = false, comment;
	memset(out, 0, sizeof(*out));
	while (p < end && *p) {
		const char *s = p, *e, *c;
		while (p < end && *p && *p != '\n' && *p != '\r') p++;
		e = p;
		if (p < end && *p == '\r') p++;
		if (p < end && *p == '\n') p++;
		for (c = s; c < e; c++) if (*c == ';' || (*c == '/' && c + 1 < e && c[1] == '/')) break;
		comment = c < e; e = c;
		while (s < e && is_blank(*s)) s++;
		while (e > s && is_blank(e[-1])) e--;
		if (s == e) { if (began && !comment) sec = SEC_NONE; continue; }
		if (*s == '[') { sec = section_of(s, (unsigned)(e - s)); began = false; continue; }
		if (sec == SEC_NONE || *s == '#') continue;
		began = true;
		if (sec == SEC_COLORS) add_colors(out, s, (unsigned)(e - s)); else add_cats(out, s, (unsigned)(e - s));
	}
}

#define CLZ_TYPE "CLZ"
struct FindClz { char first[128]; int n; };

static BOOL CALLBACK clz_name(HMODULE, LPCSTR, LPSTR name, LONG_PTR lp)
{
	FindClz *f = (FindClz *)lp;
	if (f->n++) return TRUE;
	if (IS_INTRESOURCE(name)) _snprintf_s(f->first, sizeof(f->first), _TRUNCATE, "#%u", (unsigned)(ULONG_PTR)name); else _snprintf_s(f->first, sizeof(f->first), _TRUNCATE, "%s", name);
	return TRUE;
}

static bool no(char *why, unsigned cap, const char *fmt, unsigned long n)
{
	if (why && cap) _snprintf_s(why, cap, _TRUNCATE, fmt, n);
	return false;
}

bool closettags_read(const char *path, ClothesTags *out, char *why, unsigned cap)
{
	HMODULE m; HRSRC r; HGLOBAL g; const char *text; DWORD len; FindClz f; UINT mode; bool ok = false;
	memset(out, 0, sizeof(*out));
	mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	m = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	if (!m) { DWORD e = GetLastError(); SetErrorMode(mode); return no(why, cap, "it cannot be opened (error %lu)", e); }
	memset(&f, 0, sizeof(f));
	EnumResourceNamesA(m, CLZ_TYPE, clz_name, (LONG_PTR)&f);
	if (f.n == 0) no(why, cap, "it has no " CLZ_TYPE " resource", 0);
	else if (f.n > 1) no(why, cap, "it has %lu " CLZ_TYPE " resources, and which one is the item's is not known", (unsigned long)f.n);
	else if (!(r = FindResourceA(m, f.first, CLZ_TYPE)) || !(g = LoadResource(m, r)) || !(text = (const char *)LockResource(g)))
		no(why, cap, "its " CLZ_TYPE " resource cannot be read (error %lu)", GetLastError());
	else {
		len = SizeofResource(m, r);
		__try { closettags_parse(text, len, out); ok = true; }
		__except (EXCEPTION_EXECUTE_HANDLER) { memset(out, 0, sizeof(*out)); no(why, cap, "exception 0x%08lX reading its text", GetExceptionCode()); }
	}
	FreeLibrary(m);
	SetErrorMode(mode);
	return ok;
}
