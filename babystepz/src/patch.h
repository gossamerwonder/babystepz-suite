#pragma once

struct SlotPatch {
	const char *name;
	unsigned    slot;
	void       *expect;
	void       *replacement;
	void      **savedOrig;
};

enum PatchResult {
	PATCH_OK = 0,
	PATCH_REFUSED_RANGE,
	PATCH_REFUSED_UNREADABLE,
	PATCH_REFUSED_MISMATCH,
	PATCH_FAILED_PROTECT
};

PatchResult patch_slots_install(void **vtable, unsigned nslots, const SlotPatch *p, unsigned n,
                                char *why, unsigned whyCap);

bool patch_slots_hold(void **vtable, unsigned nslots, const SlotPatch *p, unsigned n,
                      char *why, unsigned whyCap);

void *patch_replacement_for(const SlotPatch *p, unsigned n, unsigned slot);

unsigned patch_slots_remove(void **vtable, unsigned nslots, const SlotPatch *p, unsigned n);
