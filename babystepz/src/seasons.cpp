#define NOMINMAX
#include <windows.h>
#include "seasons.h"
#include "settingscore.h"
#include <stdio.h>
#include <string.h>

static const int MONTH_DAYS[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static const char *const MONTHS[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };

static int year_day(int month, int day) { int n = day; for (int m = 1; m < month; m++) n += MONTH_DAYS[m - 1]; return n; }

static int days_if_on(const Season &s, int month, int day)
{
	const int a = year_day(s.from / 100, s.from % 100), b = year_day(s.to / 100, s.to % 100), t = year_day(month, day), last = (b - a + 366) % 366;
	return (t - a + 366) % 366 <= last ? last + 1 : 0;
}

static bool read_day(const std::string &t, int *out)
{
	int m, d;
	if (t.size() != 5 || t[2] != '-') return false;
	for (int i = 0; i < 5; i++) if (i != 2 && (t[(size_t)i] < '0' || t[(size_t)i] > '9')) return false;
	m = (t[0] - '0') * 10 + t[1] - '0'; d = (t[3] - '0') * 10 + t[4] - '0';
	if (m < 1 || m > 12 || d < 1 || d > MONTH_DAYS[m - 1]) return false;
	*out = m * 100 + d;
	return true;
}

static bool read_line(const std::string &line, Season *s)
{
	const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
	if (b == std::string::npos) return false;
	s->name = line.substr(0, a);
	return !s->name.empty() && sc_name_ok(s->name) && read_day(line.substr(a + 1, b - a - 1), &s->from) && read_day(line.substr(b + 1), &s->to);
}

bool seasons_read(const char *gameDir, std::vector<Season> *list, std::string *log)
{
	static const Season FOUR[4] = { { "Spring", 301, 531 }, { "Summer", 601, 831 }, { "Fall", 901, 1130 }, { "Winter", 1201, 229 } };
	const std::string path = std::string(gameDir ? gameDir : "") + "\\Resource\\Planner\\seasons.txt";
	std::string t; char buf[4096]; size_t n;
	FILE *f = gameDir ? fopen(path.c_str(), "rb") : NULL;
	list->clear();
	if (!f) { list->assign(FOUR, FOUR + 4); return false; }
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) t.append(buf, n);
	fclose(f);
	for (size_t i = 0; i < t.size();) {
		size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size();
		std::string line = t.substr(i, e - i); Season s; i = e + 1;
		if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
		if (line.empty()) continue;
		if (!read_line(line, &s)) *log += "seasons.txt: this line is not a season, left out: " + line + "\n";
		else if (seasons_find(*list, s.name) >= 0) *log += "seasons.txt: a second season of the same name, left out: " + line + "\n";
		else list->push_back(s);
	}
	return true;
}

int seasons_find(const std::vector<Season> &list, const std::string &name)
{
	for (size_t i = 0; i < list.size(); i++) if (_stricmp(list[i].name.c_str(), name.c_str()) == 0) return (int)i;
	return -1;
}

int seasons_by_date(const std::vector<Season> &list, int month, int day)
{
	int best = -1, days = 0;
	for (size_t i = 0; i < list.size(); i++) {
		const int d = days_if_on(list[i], month, day);
		if (d && (best < 0 || d <= days)) { best = (int)i; days = d; }
	}
	return best;
}

static std::string date(int md) { char b[32]; _snprintf(b, sizeof(b) - 1, "%s %d", MONTHS[md / 100 - 1], md % 100); b[sizeof(b) - 1] = 0; return b; }
std::string seasons_dates(const Season &s) { return date(s.from) + " to " + date(s.to); }

bool seasons_is_day(int minute, int dayStart, int nightStart)
{
	if (dayStart == nightStart) return true;
	return (minute - dayStart + 1440) % 1440 < (nightStart - dayStart + 1440) % 1440;
}
