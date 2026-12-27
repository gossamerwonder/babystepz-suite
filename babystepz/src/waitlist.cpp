#include "waitlist.h"
#include <windows.h>
#include <string.h>

static std::string g_dir;
static FILETIME g_when; static DWORD g_size = (DWORD)-1;
static std::vector<std::pair<std::string, std::string> > g_lines;

static void read_again(const char *gameDir)
{
	const std::string p = std::string(gameDir ? gameDir : "") + "\\Resource\\Planner\\waiting.txt";
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &a)) { g_lines.clear(); g_size = (DWORD)-1; g_dir = gameDir ? gameDir : ""; return; }
	if (g_dir == (gameDir ? gameDir : "") && g_size == a.nFileSizeLow && !memcmp(&g_when, &a.ftLastWriteTime, sizeof(g_when))) return;
	g_dir = gameDir ? gameDir : ""; g_when = a.ftLastWriteTime; g_size = a.nFileSizeLow; g_lines.clear();
	if (a.nFileSizeHigh || a.nFileSizeLow > 1 << 20) return;
	HANDLE h = CreateFileA(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) { g_size = (DWORD)-1; return; }
	std::string text(a.nFileSizeLow, '\0'); DWORD got = 0;
	const BOOL ok = ReadFile(h, &text[0], a.nFileSizeLow, &got, NULL); CloseHandle(h);
	if (!ok || got != a.nFileSizeLow) { g_size = (DWORD)-1; return; }
	size_t at = 0;
	while (at < text.size()) {
		size_t end = text.find('\n', at); if (end == std::string::npos) end = text.size();
		std::string line = text.substr(at, end - at); at = end + 1;
		if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
		const size_t tab = line.find('\t');
		if (tab == std::string::npos || !tab || tab + 1 >= line.size() || line.find('\t', tab + 1) != std::string::npos) continue;
		g_lines.push_back(std::make_pair(line.substr(0, tab), line.substr(tab + 1)));
	}
}

bool waitlist_copy(const char *gameDir, const char *file, std::string *rel)
{
	if (!file || !*file) return false;
	read_again(gameDir);
	for (size_t i = 0; i < g_lines.size(); i++)
		if (!_stricmp(g_lines[i].first.c_str(), file)) { if (rel) *rel = g_lines[i].second; return true; }
	return false;
}

std::vector<std::pair<std::string, std::string> > waitlist_all(const char *gameDir)
{
	read_again(gameDir);
	return g_lines;
}

bool waitlist_same(const char *held, const std::string &rel)
{
	if (!held || rel.empty()) return false;
	const size_t n = strlen(held);
	if (n < rel.size() || _stricmp(held + n - rel.size(), rel.c_str())) return false;
	return n == rel.size() || held[n - rel.size() - 1] == '\\' || held[n - rel.size() - 1] == '/';
}
