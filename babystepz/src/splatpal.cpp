#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "splatpal.h"

static long apart(int b1, int g1, int r1, int b2, int g2, int r2)
{
	long rm = (r1 + r2) / 2, dr = r1 - r2, dg = g1 - g2, db = b1 - b2;
	return (((512 + rm) * dr * dr) >> 8) + 4 * dg * dg + (((767 - rm) * db * db) >> 8);
}

int spal_nearest(const unsigned char *pal, int b, int g, int r)
{
	int i, best = SPAL_FIRST; long d, bestD = -1;
	for (i = SPAL_FIRST; i <= SPAL_LAST; i++) {
		if (i == 253) continue;
		d = apart(pal[i * 4], pal[i * 4 + 1], pal[i * 4 + 2], b, g, r);
		if (bestD < 0 || d < bestD) { bestD = d; best = i; }
	}
	return best;
}

int spal_match(const unsigned char *on, const unsigned char *from, int index)
{
	const unsigned char *c;
	if (index < 0 || index > 255) return SPAL_FIRST;
	c = from + index * 4;
	if (index >= SPAL_FIRST && index <= SPAL_LAST && !memcmp(on + index * 4, c, 3)) return index;
	return spal_nearest(on, c[0], c[1], c[2]);
}

void spal_tone_of(int step, int *b, int *g, int *r)
{
	int *c[3] = { b, g, r }, i, part;
	if (step < 0) { part = -step * SPAL_LIGHT; if (part > 100) part = 100; for (i = 0; i < 3; i++) *c[i] += (255 - *c[i]) * part / 100; }
	else          { part = step * SPAL_DARK; if (part > 1000) part = 1000; for (i = 0; i < 3; i++) *c[i] -= *c[i] * part / 1000; }
}

int spal_tone(const unsigned char *on, const unsigned char *from, int index, int step)
{
	int b, g, r;
	if (!step || index < 0 || index > 255) return spal_match(on, from, index);
	b = from[index * 4]; g = from[index * 4 + 1]; r = from[index * 4 + 2];
	spal_tone_of(step, &b, &g, &r);
	return spal_nearest(on, b, g, r);
}

bool spal_same(const unsigned char *a, const unsigned char *b)
{
	int i;
	for (i = 0; i < 256; i++) if (memcmp(a + i * 4, b + i * 4, 3)) return false;
	return true;
}

static const char *lnz_line(const char *p, char *line, unsigned n)
{
	const char *e = p; unsigned len = 0; char *s;
	while (*e && *e != '\n' && *e != '\r') e++;
	for (; p < e && *p != ';'; p++) if (len + 1 < n) line[len++] = *p;
	line[len] = 0;
	while (len && (line[len - 1] == ' ' || line[len - 1] == '\t')) line[--len] = 0;
	for (s = line; *s == ' ' || *s == '\t'; s++) {}
	if (s != line) memmove(line, s, strlen(s) + 1);
	while (*e == '\n' || *e == '\r') e++;
	return *e ? e : NULL;
}

static int lnz_value(const char *value, char *name, unsigned n)
{
	size_t len = strlen(value); bool tooLong; const char *c;
	name[0] = 0;
	if (!n) return SPAL_DIR_BAD;
	if (_stricmp(value, "using_babypic") == 0) return SPAL_DIR_USING_BABYPIC;
	if (len > 4 && _stricmp(value + len - 4, ".bmp") == 0) len -= 4;
	tooLong = len >= 96 || len >= n;
	if (len >= n) len = n - 1;
	memcpy(name, value, len); name[len] = 0;
	if (!len || tooLong || name[0] == '.') return SPAL_DIR_BAD;
	for (c = name; *c; c++) if ((unsigned char)*c < 0x20 || strchr("\\/:*?\"<>|", *c)) return SPAL_DIR_BAD;
	return SPAL_DIR_NAMED;
}

int spal_lnz_directive(const char *text, char *name, unsigned cap)
{
	char line[256]; const char *p = text;
	if (cap) name[0] = 0;
	while (p) {
		p = lnz_line(p, line, sizeof(line));
		if (_stricmp(line, "[palette]") != 0) continue;
		while (p) {
			p = lnz_line(p, line, sizeof(line));
			if (!line[0]) continue;
			if (line[0] == '[') return SPAL_DIR_NONE;
			return lnz_value(line, name, cap);
		}
		return SPAL_DIR_NONE;
	}
	return SPAL_DIR_NONE;
}

static bool name_char(unsigned char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_'; }

int spal_assignment(const unsigned char *b, unsigned len, char *name, unsigned cap)
{
	unsigned i; int count = 0;
	if (cap) name[0] = 0;
	for (i = 0; i + 9 < len; i++) {
		char one[80]; unsigned p = i + 9, k = 0;
		if (b[i] != '[' || _strnicmp((const char *)b + i, "[Palette]", 9) != 0) continue;
		while (p < len && (b[p] == ' ' || b[p] == '\t')) p++;
		if (p >= len || (b[p] != '\r' && b[p] != '\n')) continue;
		if (b[p] == '\r' && p + 1 < len && b[p + 1] == '\n') p++;
		p++;
		while (p < len && (b[p] == ' ' || b[p] == '\t')) p++;
		while (p < len && k < sizeof(one) - 1 && name_char(b[p])) one[k++] = (char)b[p++];
		while (k && one[k - 1] == ' ') k--;
		one[k] = 0;
		if (!k || k >= cap) return -1;
		if (!count) strcpy(name, one);
		else if (_stricmp(name, one) != 0) return -1;
		count++;
	}
	return count;
}

int spal_toy_trailer(const unsigned char *b, unsigned len, char *name, unsigned cap)
{
	static const char head[] = "\r\nBabyzPalettes-Toy-v1\r\n", foot[] = "\r\nEnd-BabyzPalettes-Toy\r\n";
	const unsigned nh = sizeof(head) - 1, nf = sizeof(foot) - 1; unsigned end, i;
	if (cap) name[0] = 0;
	if (len < nh + nf || memcmp(b + len - nf, foot, nf) != 0) return 0;
	end = len - nf;
	for (i = end > 0xA0 ? end - 0xA0 : 0; i + nh <= end; i++)
		if (memcmp(b + i, head, nh) == 0) {
			unsigned body = end - (i + nh);
			if (body < 11 || body > 90) return -1;
			return spal_assignment(b + i + nh, body, name, cap) == 1 ? 1 : -1;
		}
	return 0;
}

static unsigned u16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned u32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }

bool spal_resource_table(const unsigned char *bmp, unsigned size, unsigned char *table)
{
	if (!bmp || size < 0x36 + SPAL_BYTES || bmp[0] != 'B' || bmp[1] != 'M' || u16(bmp + 0x1C) != 8) return false;
	memcpy(table, bmp + 0x36, SPAL_BYTES);
	return true;
}

bool spal_file_table(const unsigned char *head, unsigned got, unsigned size, const unsigned char *stock, unsigned char *table)
{
	unsigned bfOff, biSize, comp, used;
	(void)size;
	if (!head || got < 0x36 || head[0] != 'B' || head[1] != 'M') return false;
	bfOff = u32(head + 0x0A); biSize = u32(head + 0x0E); comp = u32(head + 0x1E); used = u32(head + 0x2E);
	if (!used) used = 256;
	if (biSize < 40 || biSize > 256 || u16(head + 0x1C) != 8 || comp || used > 256 || bfOff < 14 + biSize + used * 4 || got < 14 + biSize + used * 4) return false;
	memcpy(table, stock, SPAL_BYTES);
	memcpy(table, head + 14 + biSize, used * 4);
	memcpy(table, stock, 10 * 4);
	memcpy(table + 246 * 4, stock + 246 * 4, 10 * 4);
	return true;
}

static void say(char *said, unsigned cap, const char *fmt, ...)
{
	va_list a;
	if (!said || !cap) return;
	va_start(a, fmt); _vsnprintf(said, cap - 1, fmt, a); said[cap - 1] = 0; va_end(a);
}

static unsigned char *file_bytes(const char *path, unsigned tail, unsigned cap, unsigned *len, unsigned *whole)
{
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned char *buf = NULL; DWORD size, want, got = 0;
	*len = 0; if (whole) *whole = 0;
	if (h == INVALID_HANDLE_VALUE) return NULL;
	size = GetFileSize(h, NULL);
	if (size != INVALID_FILE_SIZE && size) {
		if (whole) *whole = size;
		want = size;
		if (tail && size > tail) { SetFilePointer(h, (LONG)(size - tail), NULL, FILE_BEGIN); want = tail; }
		if (cap && want > cap) want = cap;
		buf = (unsigned char *)malloc(want);
		if (buf && (!ReadFile(h, buf, want, &got, NULL) || got != want)) { free(buf); buf = NULL; }
		if (buf) *len = want;
	}
	CloseHandle(h);
	return buf;
}

static bool module_table(HMODULE mod, unsigned char *table)
{
	HRSRC res = FindResourceA(mod, "PALETTE", "BMP"); HGLOBAL g;
	if (!res || !(g = LoadResource(mod, res))) return false;
	return spal_resource_table((const unsigned char *)LockResource(g), SizeofResource(mod, res), table);
}

static bool named_table(const char *gameDir, const char *name, const unsigned char *stock, unsigned char *table)
{
	char file[MAX_PATH]; unsigned char *b; unsigned len, whole; bool ok;
	_snprintf(file, sizeof(file) - 1, "%s\\Resource\\Palettes\\%s.bmp", gameDir, name); file[sizeof(file) - 1] = 0;
	b = file_bytes(file, 0, 14 + 256 + SPAL_BYTES, &len, &whole);
	ok = b && spal_file_table(b, len, whole, stock, table);
	free(b);
	return ok;
}

int spal_baby(const char *gameDir, const char *name, const char *const *lnz, int nLnz, const unsigned char *stock, unsigned char *table, char *said, unsigned cap)
{
	char pic[MAX_PATH], dirName[100], cut[100]; int dir = SPAL_DIR_NONE, i; HMODULE mod; size_t k = 0;
	memcpy(table, stock, SPAL_BYTES);
	say(said, cap, "the game's palette");
	if (!gameDir || !name || !name[0] || strpbrk(name, "\\/:*?\"<>|")) return SPAL_GAME;
	_snprintf(pic, sizeof(pic) - 1, "%s\\Resource\\Brightz\\%s.babypic", gameDir, name); pic[sizeof(pic) - 1] = 0;
	if (GetFileAttributesA(pic) != INVALID_FILE_ATTRIBUTES && (mod = LoadLibraryExA(pic, NULL, LOAD_LIBRARY_AS_DATAFILE)) != NULL) {
		bool ok = module_table(mod, table);
		FreeLibrary(mod);
		if (ok) { say(said, cap, "the palette in %s.babypic", name); return SPAL_BABYPIC; }
		memcpy(table, stock, SPAL_BYTES);
	}
	dirName[0] = 0;
	for (i = 0; i < nLnz && dir == SPAL_DIR_NONE; i++) if (lnz[i]) dir = spal_lnz_directive(lnz[i], dirName, sizeof(dirName));
	if (dir != SPAL_DIR_NAMED && dir != SPAL_DIR_BAD) return SPAL_GAME;
	if (dir == SPAL_DIR_NAMED && named_table(gameDir, dirName, stock, table)) { say(said, cap, "the palette her LNZ names, Resource\\Palettes\\%s.bmp", dirName); return SPAL_NAMED; }
	while (k < sizeof(cut) - 1 && name_char((unsigned char)dirName[k])) { cut[k] = dirName[k]; k++; }
	while (k && cut[k - 1] == ' ') k--;
	cut[k] = 0;
	if (k && strcmp(cut, dirName) != 0 && named_table(gameDir, cut, stock, table)) { say(said, cap, "the palette her LNZ names, Resource\\Palettes\\%s.bmp", cut); return SPAL_NAMED; }
	memcpy(table, stock, SPAL_BYTES);
	say(said, cap, "the game's palette (her LNZ names \"%s\", which is no palette in Resource\\Palettes)", dirName);
	return SPAL_GAME;
}

int spal_toy(const char *gameDir, const char *toyFile, const unsigned char *stock, unsigned char *table, char *said, unsigned cap)
{
	char path[MAX_PATH], txt[MAX_PATH], name[80]; HMODULE mod; unsigned char *b; unsigned len; int count = 0; const char *where = "";
	memcpy(table, stock, SPAL_BYTES);
	say(said, cap, "the game's palette");
	if (!gameDir || !toyFile || !toyFile[0]) return SPAL_GAME;
	_snprintf(path, sizeof(path) - 1, "%s\\Resource\\Toyz\\%s", gameDir, toyFile); path[sizeof(path) - 1] = 0;
	_snprintf(txt, sizeof(txt) - 1, "%s\\Resource\\Palettes\\%s.palette.txt", gameDir, toyFile); txt[sizeof(txt) - 1] = 0;
	name[0] = 0;
	mod = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
	if (mod && module_table(mod, table)) { FreeLibrary(mod); say(said, cap, "the palette in %s", toyFile); return SPAL_OWN; }
	memcpy(table, stock, SPAL_BYTES);
	if (GetFileAttributesA(txt) != INVALID_FILE_ATTRIBUTES) {
		b = file_bytes(txt, 0, 0, &len, NULL);
		count = b && len <= 512 && spal_assignment(b, len, name, sizeof(name)) == 1 ? 1 : -1;
		free(b); where = "its .palette.txt";
	}
	else {
		HRSRC res = mod ? FindResourceA(mod, "PALETTE", "TXT") : NULL;
		if (res) {
			const unsigned char *t = (const unsigned char *)LockResource(LoadResource(mod, res));
			len = SizeofResource(mod, res);
			count = t && len && len < 1024 ? spal_assignment(t, len, name, sizeof(name)) : -1;
			if (count > 1) count = -1;
			where = "its TXT named PALETTE";
		}
		else if ((b = file_bytes(path, 1024, 0, &len, NULL)) != NULL) { count = spal_toy_trailer(b, len, name, sizeof(name)); free(b); where = "the end of the file"; }
	}
	if (mod) FreeLibrary(mod);
	if (count == 1 && named_table(gameDir, name, stock, table)) { say(said, cap, "the palette %s names (%s), Resource\\Palettes\\%s.bmp", toyFile, where, name); return SPAL_NAMED; }
	memcpy(table, stock, SPAL_BYTES);
	return SPAL_GAME;
}
