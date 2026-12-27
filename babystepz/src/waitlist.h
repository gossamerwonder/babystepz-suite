#pragma once
#include <string>
#include <utility>
#include <vector>

bool waitlist_copy(const char *gameDir, const char *file, std::string *rel);
std::vector<std::pair<std::string, std::string>> waitlist_all(const char *gameDir);
bool waitlist_same(const char *held, const std::string &rel);
