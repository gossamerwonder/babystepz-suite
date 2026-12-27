#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <set>
#include "crop.h"

bool crop_parse(const std::string &text, int out[4])
{
	int v[4], n = 0; const char *p = text.c_str(); char *end;
	while (*p && n < 4) {
		long x;
		if (*p == ' ' || *p == '\t' || *p == ',' || *p == '\r' || *p == '\n') { p++; continue; }
		if (*p < '0' || *p > '9') return false;
		x = strtol(p, &end, 10);
		if (end == p || x > CROP_MAX) return false;
		v[n++] = (int)x; p = end;
	}
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
	if (n != 4 || *p) return false;
	if (v[2] < CROP_MIN_W || v[3] < CROP_MIN_H || v[0] + v[2] > CROP_MAX || v[1] + v[3] > CROP_MAX) return false;
	for (int i = 0; i < 4; i++) out[i] = v[i];
	return true;
}

namespace {
struct Seen { DWORD at; FILETIME time; bool have; int r[4]; };
}

bool crop_of_file(const char *gameDir, const std::string &envPath, int out[4], std::string (*key)(const std::string &), void (*log)(const char *fmt, ...))
{
	static std::map<std::string, Seen> seen; static std::set<std::string> told;
	std::string k, file, text; WIN32_FILE_ATTRIBUTE_DATA a; Seen *s; DWORD now = GetTickCount(); FILE *f; char b[256]; size_t n;
	if (!gameDir || envPath.empty() || !key) return false;
	auto it = seen.find(envPath);
	if (it != seen.end() && now - it->second.at < CROP_RECHECK_MS) { if (it->second.have) memcpy(out, it->second.r, sizeof(it->second.r)); return it->second.have; }
	s = &seen[envPath]; s->at = now;
	if ((k = key(envPath)).empty()) { s->have = false; return false; }
	file = std::string(gameDir) + CROP_DIR + k + ".txt";
	if (!GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &a)) { s->have = false; memset(&s->time, 0, sizeof(s->time)); return false; }
	if (s->have && CompareFileTime(&a.ftLastWriteTime, &s->time) == 0) { memcpy(out, s->r, sizeof(s->r)); return true; }
	s->time = a.ftLastWriteTime; s->have = false;
	if ((f = fopen(file.c_str(), "rb")) == NULL) return false;
	n = fread(b, 1, sizeof(b) - 1, f); fclose(f); b[n] = 0; text = b;
	if (!crop_parse(text, s->r)) {
		if (log && told.insert(file).second) log("crop: %s is not a crop (x y width height, at least %dx%d): the playscene is shown whole", file.c_str(), CROP_MIN_W, CROP_MIN_H);
		return false;
	}
	s->have = true; memcpy(out, s->r, sizeof(s->r));
	if (log && told.insert(file + "|" + text).second) log("crop: %s is cropped to %dx%d at (%d,%d) (%s)", envPath.c_str(), s->r[2], s->r[3], s->r[0], s->r[1], file.c_str());
	return true;
}
