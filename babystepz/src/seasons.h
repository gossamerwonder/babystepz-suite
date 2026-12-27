#pragma once
#include <string>
#include <vector>

struct Season { std::string name; int from, to; };

bool seasons_read(const char *gameDir, std::vector<Season> *list, std::string *log);

int seasons_find(const std::vector<Season> &list, const std::string &name);

int seasons_by_date(const std::vector<Season> &list, int month, int day);

std::string seasons_dates(const Season &s);

bool seasons_is_day(int minute, int dayStart, int nightStart);
