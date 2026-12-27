#include "roomswap.h"
#include "roomswap_pins.h"
#include "waitlist.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include <utility>
#include <vector>

typedef void *(__fastcall *FnGetArea)(void *oberon, void *, const char *name);
typedef void *(__fastcall *FnRemArea)(void *oberon, void *, void *room);
typedef void  (__fastcall *FnLoadArea)(void *oberon, void *);
typedef void *(__fastcall *FnGetter)(void *sprite, void *);
typedef unsigned char (__fastcall *FnBool)(void *sprite, void *);
typedef void  (__fastcall *FnDelete)(void *self, void *, int flag);

static RoomSwapEnv    g_env;
static bool           g_on, g_busy;
static unsigned       g_settled;
static RoomSwapCounts g_n;
static std::map<std::string, std::string> g_said;
static std::map<std::string, std::string> g_failed;
static std::map<std::string, std::string> g_files;

#define SETTLE_MS 5000u

static bool refuse(char *why, unsigned cap, const char *text)
{
	if (why && cap) { _snprintf(why, cap - 1, "%s", text); why[cap - 1] = 0; }
	return false;
}

static void *oberon(void) { return g_env.at(VA_RS_Oberon); }
static void *link_of(unsigned off) { return *(void **)(g_env.at(VA_RS_Oberon) + off); }
static void *get_area(const char *name) { return ((FnGetArea)g_env.at(VA_RS_GetArea))(oberon(), NULL, name); }
static void load_area(void) { ((FnLoadArea)g_env.at(VA_RS_LoadArea))(oberon(), NULL); }

static bool cstr(const unsigned char *p, unsigned cap, char *out)
{
	const size_t n = strnlen((const char *)p, cap);
	if (n >= cap) return false;
	memcpy(out, p, n + 1);
	return true;
}

static void say(const std::string &room, const std::string &text)
{
	std::string &was = g_said[room];
	if (was == text) return;
	was = text;
	g_env.log("room swap: %s: %s", room.c_str(), text.c_str());
}

static void *room_of(void *s)
{
	for (int up = 0; s && up < 8; up++) {
		void *a = ((FnGetter)g_env.at(VA_RS_GetInHostArea))(s, NULL);
		if (a) return a;
		s = ((FnGetter)g_env.at(VA_RS_GetInHostAlpo))(s, NULL);
	}
	return NULL;
}

static const char *not_now(void *room)
{
	if (room == link_of(RS_OBERON_HERE)) return "it is on the screen";
	if (room == link_of(RS_OBERON_MOVE)) return "the game is going there";
	if (room == link_of(RS_OBERON_LAST)) return "it is the room you came from (the game still looks at it)";
	void **s = *(void ***)(g_env.at(VA_RS_Oberon) + RS_OBERON_SPRITES); const int n = *(int *)(g_env.at(VA_RS_Oberon) + RS_OBERON_SPRITES + 4);
	if (!s || n < 0 || n > 100000) return "the game's list of sprites is not what it should be";
	for (int i = 0; i < n; i++) {
		void *sp = s[i];
		if (!sp || !(((FnBool)(*(void ***)sp)[RS_SLOT_ISBABY])(sp, NULL) & 0xFF)) continue;
		void *in = room_of(sp);
		if (in == room) return "a baby is in it";
		if (!in) return "where a baby is can't be told just now";
	}
	return NULL;
}

static bool path_for(const char *own, const std::string &rel, std::string *out, std::string *why)
{
	const char *file = own + strlen(own);
	while (file > own && file[-1] != '\\' && file[-1] != '/') file--;
	const std::string tail = std::string("Resource\\Area\\") + file;
	const size_t n = strlen(own);
	if (n < tail.size() || _stricmp(own + n - tail.size(), tail.c_str()) || (n > tail.size() && own[n - tail.size() - 1] != '\\')) {
		*why = std::string("its file is not in Resource\\Area as the game has it (\"") + own + "\"), so the copy can't be put the same way";
		return false;
	}
	*out = std::string(own, n - tail.size()) + rel;
	if (out->size() + 1 > RS_ENTRY_VARIANT - RS_ENTRY_PATH) { *why = "the copy's path is longer than the game keeps"; return false; }
	return true;
}

static std::string full_path(const std::string &p)
{
	if (p.size() > 2 && p[1] == ':') return p;
	if (p.size() > 1 && p[0] == '\\' && p[1] != '\\') return std::string(g_env.gameDir ? g_env.gameDir : "") + p;
	return "";
}

static std::string check_file(const std::string &full)
{
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesExA(full.c_str(), GetFileExInfoStandard, &a)) return "it is not there";
	char key[64]; _snprintf(key, sizeof(key) - 1, "|%lu|%lu|%lu", a.nFileSizeLow, a.ftLastWriteTime.dwLowDateTime, a.ftLastWriteTime.dwHighDateTime); key[sizeof(key) - 1] = 0;
	std::map<std::string, std::string>::const_iterator k = g_files.find(full + key);
	if (k != g_files.end()) return k->second;
	std::string why;
	if (a.nFileSizeHigh || a.nFileSizeLow < 0x400 || a.nFileSizeLow > 64u << 20) why = "it is not the size of a playscene";
	std::vector<unsigned char> b;
	if (why.empty()) {
		HANDLE h = CreateFileA(full.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL); DWORD got = 0;
		b.resize(a.nFileSizeLow);
		if (h == INVALID_HANDLE_VALUE || !ReadFile(h, b.data(), (DWORD)b.size(), &got, NULL) || got != b.size()) why = "it could not be read";
		if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
	}
	if (why.empty()) {
		const size_t size = b.size(); const unsigned char *d = b.data();
		const unsigned lfa = size >= 0x40 && d[0] == 'M' && d[1] == 'Z' ? *(const unsigned *)(d + 0x3C) : 0;
		const IMAGE_NT_HEADERS32 *nt = lfa && lfa + sizeof(IMAGE_NT_HEADERS32) <= size ? (const IMAGE_NT_HEADERS32 *)(d + lfa) : NULL;
		if (!nt || nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 || !(nt->FileHeader.Characteristics & IMAGE_FILE_DLL)
		    || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC || nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT) why = "it is not a 32-bit DLL";
		else {
			const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt); const unsigned nsec = nt->FileHeader.NumberOfSections;
			auto off = [&](unsigned rva) -> size_t {
				for (unsigned i = 0; i < nsec && (const unsigned char *)(sec + i + 1) <= d + size; i++)
					if (rva >= sec[i].VirtualAddress && rva < sec[i].VirtualAddress + max(sec[i].SizeOfRawData, sec[i].Misc.VirtualSize)) {
						const size_t o = (size_t)rva - sec[i].VirtualAddress + sec[i].PointerToRawData;
						return o < size ? o : 0;
					}
				return 0;
			};
			const size_t eo = off(nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
			const IMAGE_EXPORT_DIRECTORY *ed = eo && eo + sizeof(IMAGE_EXPORT_DIRECTORY) <= size ? (const IMAGE_EXPORT_DIRECTORY *)(d + eo) : NULL;
			const size_t no = ed ? off(ed->AddressOfNames) : 0;
			bool have[sizeof(RS_EXPORTS) / sizeof(RS_EXPORTS[0])] = { false };
			for (unsigned i = 0; ed && no && i < ed->NumberOfNames && no + 4 * (i + 1) <= size; i++) {
				const size_t s = off(*(const unsigned *)(d + no + 4 * i));
				for (unsigned k2 = 0; s && k2 < sizeof(RS_EXPORTS) / sizeof(RS_EXPORTS[0]); k2++)
					if (s + strlen(RS_EXPORTS[k2]) < size && !memcmp(d + s, RS_EXPORTS[k2], strlen(RS_EXPORTS[k2]) + 1)) have[k2] = true;
			}
			for (unsigned k2 = 0; k2 < sizeof(RS_EXPORTS) / sizeof(RS_EXPORTS[0]) && why.empty(); k2++)
				if (!have[k2]) why = std::string("it has no ") + RS_EXPORTS[k2] + ", which the game asks every playscene for";
		}
	}
	g_files[full + key] = why;
	return why;
}

struct Job {
	void *room; unsigned char *entry;
	char name[0x100], path[RS_ENTRY_VARIANT - RS_ENTRY_PATH], own[RS_ENTRY_VARIANT - RS_ENTRY_PATH];
	DWORD code;
};

static void put_away(void *room)
{
	unsigned char *a = (unsigned char *)room;
	a[RS_HOSTSAVE] = 1;
	((FnRemArea)g_env.at(VA_RS_RemArea))(oberon(), NULL, room);
	unsigned char *x = a + 4 + *(const int *)(*(unsigned char *const *)(a + 4) + 4);
	((FnDelete)(*(void ***)x)[2])(x, NULL, 1);
}

static int make(Job *j)
{
	__try {
		put_away(j->room); j->room = NULL;
		strcpy((char *)j->entry + RS_ENTRY_PATH, j->path);
		load_area();
		memcpy(j->entry + RS_ENTRY_PATH, j->own, sizeof(j->own));
		if (get_area(j->name)) return 1;
		load_area();
		return get_area(j->name) ? 0 : -1;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { j->code = GetExceptionCode(); }
	__try {
		memcpy(j->entry + RS_ENTRY_PATH, j->own, sizeof(j->own));
		if (!get_area(j->name)) load_area();
		return get_area(j->name) ? 0 : -1;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static bool tick(void)
{
	if (!link_of(RS_OBERON_HERE)) { g_settled = 0; return false; }
	if (!g_settled) { g_settled = g_env.now() | 1; return false; }
	if (g_env.now() - g_settled < SETTLE_MS) return false;
	const std::vector<std::pair<std::string, std::string> > lines = waitlist_all(g_env.gameDir);
	unsigned char *data = *(unsigned char **)g_env.at(VA_RS_Entries); const int n = *(const int *)g_env.at(VA_RS_Entries + 4);
	if (!data || n <= 0 || n > 4096) return false;
	for (int i = 0; i < n; i++) {
		Job j; memset(&j, 0, sizeof(j)); char held[sizeof(j.path)];
		j.entry = data + (size_t)i * RS_ENTRY_SIZE;
		if (*(const int *)(j.entry + RS_ENTRY_VARIANT) != 0 || !cstr(j.entry + RS_ENTRY_NAME, sizeof(j.name), j.name) || !cstr(j.entry + RS_ENTRY_PATH, sizeof(j.own), j.own)) continue;
		if (!j.name[0] || (j.room = get_area(j.name)) == NULL || !cstr((const unsigned char *)j.room + RS_AREA_PATH, sizeof(held), held)) continue;
		memcpy(j.own, j.entry + RS_ENTRY_PATH, sizeof(j.own));
		const char *file = j.own + strlen(j.own);
		while (file > j.own && file[-1] != '\\' && file[-1] != '/') file--;
		std::string want = j.own, why;
		for (size_t k = 0; k < lines.size(); k++)
			if (!_stricmp(lines[k].first.c_str(), file) && !path_for(j.own, lines[k].second, &want, &why)) { say(j.name, why); want.clear(); }
		if (want.empty() || !_stricmp(held, want.c_str())) continue;
		if (g_failed[j.name] == want) continue;
		const bool back = !_stricmp(want.c_str(), j.own);
		if (!back) {
			const std::string full = full_path(want);
			why = full.empty() ? "the game would not find the copy where it is" : full.size() + 1 > RS_FULLPATH_MAX ? "the copy's full path is longer than the game can load" : check_file(full);
			if (!why.empty()) { g_failed[j.name] = want; g_n.failed++; say(j.name, "the playscene that waits for the next start can't be made into the room now (" + why + "); it shows its pictures until then"); continue; }
		}
		if (const char *wait = not_now(j.room)) { if (g_said[j.name] != std::string("waits: ") + wait) g_n.waits++; say(j.name, std::string("waits: ") + wait); continue; }

		strcpy(j.path, want.c_str());
		if (g_env.letGo) g_env.letGo(j.room);
		const int r = make(&j);
		g_said.erase(j.name);
		if (r == 1) {
			if (back) g_n.back++; else g_n.made++;
			g_env.log("room swap: %s is made %s now: its furniture, sounds and pictures (%s); its toys came back from the save", j.name, back ? "from its own file again" : "from the playscene that waits for the next start", want.c_str());
		} else {
			g_failed[j.name] = want; g_n.failed++;
			if (j.code) g_env.log("room swap: exception 0x%08X while %s was made from %s", j.code, j.name, want.c_str());
			if (r == 0) g_env.log("room swap: %s could not be made from %s, so it is made from its own file again (%s)", j.name, want.c_str(), j.own);
			else { g_env.log("room swap: %s IS MISSING: it could not be made from %s nor from its own file. It is back at the next start. No room is swapped again until then", j.name, want.c_str()); g_on = false; }
		}
		return true;
	}
	return false;
}

bool roomswap_tick(void)
{
	bool made = false;
	if (!g_on || g_busy) return false;
	g_busy = true;
	__try { made = tick(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_env.log("room swap: exception 0x%08X; no room is swapped again until the next start", GetExceptionCode()); g_on = false; }
	g_busy = false;
	return made;
}

bool roomswap_install(const RoomSwapEnv &env, char *why, unsigned cap)
{
	char t[300];
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.at || !env.log || !env.now || !env.gameDir || !*env.gameDir) return refuse(why, cap, "something it needs was not given");
	for (unsigned i = 0; i < sizeof(RS_PINS) / sizeof(RS_PINS[0]); i++)
		if (memcmp(env.at(RS_PINS[i].va), RS_PINS[i].bytes, RS_PINS[i].len)) { _snprintf(t, sizeof(t) - 1, "%08X is not what it was built against: %s", RS_PINS[i].va, RS_PINS[i].what); t[sizeof(t) - 1] = 0; return refuse(why, cap, t); }
	g_env = env; g_busy = false; g_settled = 0; memset(&g_n, 0, sizeof(g_n));
	g_said.clear(); g_failed.clear(); g_files.clear();
	return g_on = true;
}

void roomswap_remove(void) { g_on = false; }

void roomswap_counts(RoomSwapCounts *c) { if (c) *c = g_n; }
