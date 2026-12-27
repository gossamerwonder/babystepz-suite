#pragma once
#include <string>

#define CROP_MIN_W      320
#define CROP_MIN_H      240
#define CROP_MAX        8192
#define CROP_DIR        "\\Resource\\Planner\\Crop\\"
#define CROP_RECHECK_MS 2000u

bool crop_parse(const std::string &text, int out[4]);
bool crop_of_file(const char *gameDir, const std::string &envPath, int out[4], std::string (*key)(const std::string &envPath), void (*log)(const char *fmt, ...));
