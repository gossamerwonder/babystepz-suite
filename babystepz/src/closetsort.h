#pragma once
#include <windows.h>
#include "closettags.h"

#define CSORT_ID_GAME         0xA740u
#define CSORT_ID_COLOR        0xA741u
#define CSORT_ID_CATEGORY     0xA742u
#define CSORT_ID_FIRST_COLOR  0xA750u
#define CSORT_ID_FIRST_CAT    0xA760u
#define CSORT_ID_LAST         0xA7DFu
#define CSORT_MAX_MENU_CATS   (CSORT_ID_LAST - CSORT_ID_FIRST_CAT + 1)

#define CSORT_CAPTION         "Sort the clothes closets"
#define CSORT_ITEM_GAME       "In the game's order"
#define CSORT_ITEM_COLOR      "By color"
#define CSORT_ITEM_CATEGORY   "By category"
#define CSORT_SUB_COLOR       "One color first"
#define CSORT_SUB_CAT         "One category first"
#define CSORT_NO_CATS         "(no clothing has a [Category] yet)"

struct ClosetSortEnv {
	unsigned char *load, *kill;
	const void    *downloads;
	const char *(__cdecl *fullPath)(const char *path, char *buf);
	void (*save)(const char *value);
	void (*log)(const char *fmt, ...);
	bool (*readTags)(const char *path, ClothesTags *out, char *why, unsigned cap);
};

bool closetsort_install(const ClosetSortEnv &e, const char *value, char *why, unsigned cap);
bool closetsort_installed(void);
bool closetsort_holds(char *why, unsigned cap);
void closetsort_remove(void);

const char *closetsort_value(void);
bool closetsort_set(const char *value);

void closetsort_menu_fill(HMENU m);
bool closetsort_command(UINT id);

struct ClosetSortStats { unsigned loads, sorts, refused, filesRead, filesUnread; int live; };
void closetsort_stats(ClosetSortStats *s);
