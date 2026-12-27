#define NOMINMAX
#include <windows.h>
#include <string.h>
#include "oldtoys.h"

#define MIN_SIZE (100u * 1024u)

static const char *const NAMES[] = { "Babystepz.toy", "Memoryz.toy", "!Planner.toy", "babybookwindow.toy" };
static const char *const EXPORTS[] = { "BabystepzWalkApiVersion", "BabyBookWindow_Open", "PlannerWindow_Open" };
static char g_self[MAX_PATH];

void oldtoys_init(const char *self) { strncpy(g_self, self ? self : "", sizeof(g_self) - 1); g_self[sizeof(g_self) - 1] = 0; }

static bool has_our_export(const unsigned char *b)
{
	__try {
		const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew);
		if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return false;
		const IMAGE_DATA_DIRECTORY &d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
		if (!d.VirtualAddress) return false;
		const IMAGE_EXPORT_DIRECTORY *e = (const IMAGE_EXPORT_DIRECTORY *)(b + d.VirtualAddress);
		const DWORD *names = (const DWORD *)(b + e->AddressOfNames);
		for (DWORD i = 0; i < e->NumberOfNames && i < 5000; i++)
			for (unsigned k = 0; k < sizeof(EXPORTS) / sizeof(EXPORTS[0]); k++) if (!strcmp((const char *)(b + names[i]), EXPORTS[k])) return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) {}
	return false;
}

bool oldtoys_is_old(const char *path)
{
	WIN32_FILE_ATTRIBUTE_DATA a; HMODULE m; bool r; const char *leaf;
	if (!path || !GetFileAttributesExA(path, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
	if (g_self[0] && !_stricmp(path, g_self)) return false;
	leaf = strrchr(path, '\\'); leaf = leaf ? leaf + 1 : path;
	for (unsigned k = 0; k < sizeof(NAMES) / sizeof(NAMES[0]); k++) if (!_stricmp(leaf, NAMES[k])) return true;
	if (!a.nFileSizeHigh && a.nFileSizeLow < MIN_SIZE) return false;
	m = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	if (!m) return false;
	r = has_our_export((const unsigned char *)((UINT_PTR)m & ~(UINT_PTR)3));
	FreeLibrary(m);
	return r;
}
