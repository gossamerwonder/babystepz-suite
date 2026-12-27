#pragma once
#include "barlayout.h"

#define BARPACK_OWN   "(Babystepz)"
#define BARPACK_FILE  "bar_skin.txt"

typedef bool (*BarBuiltin)(const char *file, std::string *bytes);
typedef std::vector<std::pair<std::string, ULONGLONG> > BarSeen;

std::string barpack_skinz(const char *gameDir);
std::vector<std::string> barpack_list(const char *gameDir);
std::string barpack_named(const char *gameDir, const char *file, BarSeen *seen);
bool barpack_choose(const char *gameDir, const std::string &name, char *why, unsigned cap);

bool barpack_load(const char *gameDir, const std::string &name, BarBuiltin own, BarLayout *out, std::string *from, BarSeen *seen, std::string *log, std::string *why);
bool barpack_own(BarBuiltin own, BarLayout *out, std::string *log, std::string *why);

ULONGLONG barpack_written(const std::string &path);
