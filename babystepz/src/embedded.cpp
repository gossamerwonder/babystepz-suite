#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "embedded.h"

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (!why || !cap) return;
	va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap);
	why[cap - 1] = 0;
}

bool embedded_split(const char *fileName, char *stem, unsigned stemCap, char *type, unsigned typeCap)
{
	const char *dot, *p; unsigned n, i;
	if (!fileName || !stem || !type || !stemCap || !typeCap) return false;
	dot = NULL;
	for (p = fileName; *p; p++) if (*p == '.') dot = p;
	if (!dot || dot == fileName || !dot[1]) return false;
	n = (unsigned)(dot - fileName);
	if (n >= stemCap || strlen(dot + 1) >= typeCap) return false;
	memcpy(stem, fileName, n); stem[n] = 0;
	for (i = 0; dot[1 + i]; i++) { char c = dot[1 + i]; type[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; }
	type[i] = 0;
	return true;
}

bool embedded_get(void *module, const char *fileName, EmbeddedFile *out)
{
	char stem[128], type[32]; HRSRC r; HGLOBAL g; const void *p; DWORD size;
	if (!module || !fileName || !out) return false;
	if (!embedded_split(fileName, stem, sizeof(stem), type, sizeof(type))) return false;
	r = FindResourceA((HMODULE)module, stem, type);
	if (!r) return false;
	size = SizeofResource((HMODULE)module, r);
	g = LoadResource((HMODULE)module, r);
	if (!g || !size) return false;
	p = LockResource(g);
	if (!p) return false;
	out->name = fileName; out->data = (const unsigned char *)p; out->size = (unsigned)size;
	return true;
}

bool embedded_make_dir(const char *dir, char *why, unsigned cap)
{
	char buf[MAX_PATH]; size_t len, i; DWORD a;
	if (!dir || !dir[0]) { say(why, cap, "no folder was given"); return false; }
	len = strlen(dir);
	if (len >= sizeof(buf)) { say(why, cap, "the folder name %s is too long (%u characters)", dir, (unsigned)len); return false; }
	memcpy(buf, dir, len + 1);
	while (len > 1 && (buf[len - 1] == '\\' || buf[len - 1] == '/')) buf[--len] = 0;
	for (i = 1; i <= len; i++) {
		char keep; size_t have;
		if (buf[i] != '\\' && buf[i] != '/' && buf[i] != 0) continue;
		keep = buf[i]; buf[i] = 0;
		have = strlen(buf);
		if (!(have == 2 && buf[1] == ':')) {
			a = GetFileAttributesA(buf);
			if (a == INVALID_FILE_ATTRIBUTES) {
				if (!CreateDirectoryA(buf, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
					say(why, cap, "cannot create the folder %s (error %lu)", buf, GetLastError());
					return false;
				}
			} else if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
				say(why, cap, "%s is a file, not a folder", buf);
				return false;
			}
		}
		buf[i] = keep;
	}
	a = GetFileAttributesA(buf);
	if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) { say(why, cap, "the folder %s is not there after making it (error %lu)", buf, GetLastError()); return false; }
	return true;
}

static bool holds(const char *path, const EmbeddedFile *f)
{
	HANDLE h; DWORD size, got = 0; unsigned char chunk[4096]; unsigned off = 0; bool same = true;
	h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return false;
	size = GetFileSize(h, NULL);
	if (size != f->size) { CloseHandle(h); return false; }
	while (same && off < f->size) {
		DWORD want = f->size - off; if (want > sizeof(chunk)) want = sizeof(chunk);
		if (!ReadFile(h, chunk, want, &got, NULL) || got != want) { same = false; break; }
		if (memcmp(chunk, f->data + off, want) != 0) same = false;
		off += want;
	}
	CloseHandle(h);
	return same;
}

bool embedded_materialize(const char *path, const EmbeddedFile *f, bool *wrote, char *why, unsigned cap)
{
	HANDLE h; DWORD put = 0;
	if (wrote) *wrote = false;
	if (!path || !path[0] || !f || !f->data) { say(why, cap, "nothing to write"); return false; }
	if (holds(path, f)) return true;
	h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) { say(why, cap, "cannot write %s (error %lu)", path, GetLastError()); return false; }
	if (f->size && (!WriteFile(h, f->data, f->size, &put, NULL) || put != f->size)) {
		DWORD e = GetLastError(); CloseHandle(h);
		say(why, cap, "cannot write all of %s (error %lu)", path, e);
		return false;
	}
	CloseHandle(h);
	if (!holds(path, f)) { say(why, cap, "%s does not read back equal to what was written", path); return false; }
	if (wrote) *wrote = true;
	return true;
}
