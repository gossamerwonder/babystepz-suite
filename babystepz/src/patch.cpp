#define NOMINMAX
#include <windows.h>
#include <stdio.h>
#include "patch.h"

static int readable(const void *p, size_t len)
{
	MEMORY_BASIC_INFORMATION mbi; const char *s = (const char *)p, *e = s + len;
	if (!p) return 0;
	while (s < e) {
		if (!VirtualQuery(s, &mbi, sizeof(mbi))) return 0;
		if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
		s = (const char *)mbi.BaseAddress + mbi.RegionSize;
	}
	return 1;
}

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap; int n;
	if (!why || !cap) return;
	va_start(ap, fmt); n = _vsnprintf(why, cap - 1, fmt, ap); va_end(ap);
	why[(n < 0 || (unsigned)n >= cap) ? cap - 1 : (unsigned)n] = 0;
}

static bool write_slot(void **entry, void *value)
{
	DWORD old;
	if (!VirtualProtect(entry, sizeof(void *), PAGE_READWRITE, &old)) return false;
	InterlockedExchangePointer(entry, value);
	VirtualProtect(entry, sizeof(void *), old, &old);
	return true;
}

PatchResult patch_slots_install(void **vt, unsigned nslots, const SlotPatch *p, unsigned n,
                                char *why, unsigned cap)
{
	unsigned i, j;
	say(why, cap, "");
	for (i = 0; i < n; i++) {
		if (p[i].slot >= nslots || !p[i].replacement) {
			say(why, cap, "slot %u (%s): out of range or no replacement", p[i].slot, p[i].name);
			return PATCH_REFUSED_RANGE;
		}
		if (!readable(&vt[p[i].slot], sizeof(void *))) {
			say(why, cap, "slot %u (%s): not readable", p[i].slot, p[i].name);
			return PATCH_REFUSED_UNREADABLE;
		}
		if (vt[p[i].slot] != p[i].expect) {
			say(why, cap, "slot %u (%s) holds %p, expected %p", p[i].slot, p[i].name, vt[p[i].slot], p[i].expect);
			return PATCH_REFUSED_MISMATCH;
		}
	}
	for (i = 0; i < n; i++) if (p[i].savedOrig) *p[i].savedOrig = p[i].expect;
	for (i = 0; i < n; i++) {
		if (write_slot(&vt[p[i].slot], p[i].replacement)) continue;
		for (j = 0; j < i; j++) write_slot(&vt[p[j].slot], p[j].expect);
		say(why, cap, "slot %u (%s): VirtualProtect failed (%lu); %u earlier slot(s) put back",
		    p[i].slot, p[i].name, GetLastError(), i);
		return PATCH_FAILED_PROTECT;
	}
	return PATCH_OK;
}

bool patch_slots_hold(void **vt, unsigned nslots, const SlotPatch *p, unsigned n, char *why, unsigned cap)
{
	unsigned i;
	say(why, cap, "");
	for (i = 0; i < n; i++) {
		if (p[i].slot >= nslots || !readable(&vt[p[i].slot], sizeof(void *))) {
			say(why, cap, "slot %u (%s): not readable", p[i].slot, p[i].name);
			return false;
		}
		if (vt[p[i].slot] != p[i].replacement) {
			say(why, cap, "slot %u (%s) holds %p, ours is %p", p[i].slot, p[i].name, vt[p[i].slot], p[i].replacement);
			return false;
		}
	}
	return true;
}

unsigned patch_slots_remove(void **vt, unsigned nslots, const SlotPatch *p, unsigned n)
{
	unsigned i, done = 0;
	for (i = 0; i < n; i++) {
		if (p[i].slot >= nslots || !readable(&vt[p[i].slot], sizeof(void *))) continue;
		if (vt[p[i].slot] != p[i].replacement) continue;
		if (write_slot(&vt[p[i].slot], p[i].expect)) done++;
	}
	return done;
}

void *patch_replacement_for(const SlotPatch *p, unsigned n, unsigned slot)
{
	unsigned i;
	if (!p) return 0;
	for (i = 0; i < n; i++) if (p[i].slot == slot) return p[i].replacement;
	return 0;
}
