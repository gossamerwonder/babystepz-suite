#include "crystub.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static bool fail(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static unsigned get32(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24); }

bool crystub_facts(const unsigned char *b, unsigned len, CryFacts *out, char *why, unsigned whyCap)
{
	int lo, hi, t1, t2;
	if (!b || !out) return fail(why, whyCap, "no bytes or no place for the facts");
	if (len < CRYSTUB_SHAPE_LEN) return fail(why, whyCap, "the branch is %u bytes, not at least %u", len, (unsigned)CRYSTUB_SHAPE_LEN);
	if (b[0] != 0x8B || b[1] != 0x45) return fail(why, whyCap, "the branch does not open with mov eax,[ebp+disp8] (%02X %02X)", b[0], b[1]);
	if (b[3] != 0x83 || b[4] != 0xB8) return fail(why, whyCap, "the first compare is not cmp [eax+disp32],imm8 (%02X %02X)", b[3], b[4]);
	if (b[10] != 0x7E) return fail(why, whyCap, "the first jump is not jle rel8 (%02X)", b[10]);
	if (b[12] != 0x8B || b[13] != 0x4D || b[14] != b[2]) return fail(why, whyCap, "the second load is not mov ecx,[ebp+disp8] of the same slot (%02X %02X %02X)", b[12], b[13], b[14]);
	if (b[15] != 0x83 || b[16] != 0xB9) return fail(why, whyCap, "the second compare is not cmp [ecx+disp32],imm8 (%02X %02X)", b[15], b[16]);
	if (memcmp(b + 5, b + 17, 4) != 0) return fail(why, whyCap, "the two compares do not read the same field (%08X, %08X)", get32(b + 5), get32(b + 17));
	if (b[22] != 0x7F) return fail(why, whyCap, "the second jump is not jg rel8 (%02X)", b[22]);
	t1 = 12 + (int)(signed char)b[11];
	t2 = 24 + (int)(signed char)b[23];
	if (t1 != t2) return fail(why, whyCap, "the two jumps go to different places (+%d and +%d)", t1, t2);
	if (t1 < (int)CRYSTUB_SHAPE_LEN || (unsigned)t1 > len) return fail(why, whyCap, "the jumps go to +%d, outside the branch (%u..%u)", t1, (unsigned)CRYSTUB_SHAPE_LEN, len);
	lo = (int)(signed char)b[9];
	hi = (int)(signed char)b[21];
	if (lo < 0 || hi <= lo) return fail(why, whyCap, "the bounds are %d and %d, not 0 <= LO < HI", lo, hi);
	out->lo = lo; out->hi = hi; out->wantDisp = get32(b + 5); out->skip = t1;
	return true;
}

bool crystub_last_food(const int *foods, unsigned n, const CryFacts &f, int *last, char *why, unsigned whyCap)
{
	unsigned i, kinds;
	if (!foods || !last) return fail(why, whyCap, "no food list or no place for the answer");
	if (f.hi <= f.lo) return fail(why, whyCap, "the stock bounds are %d and %d", f.lo, f.hi);
	kinds = (unsigned)(f.hi - f.lo);
	if (n <= kinds) return fail(why, whyCap, "the list holds %u foods, no more than the %u kinds: there is no flavor to cry for", n, kinds);
	for (i = 0; i < n; i++)
		if (foods[i] != f.lo + 1 + (int)i) return fail(why, whyCap, "food %u is concept %d, not %d: the foods are not one run starting right after %d, so one bound cannot say \"a food\"", i, foods[i], f.lo + 1 + (int)i, f.lo);
	*last = foods[n - 1];
	return true;
}

bool crystub_code(const unsigned char *b, unsigned len, int lastFood, unsigned char *out, unsigned outCap, char *why, unsigned whyCap)
{
	CryFacts f; unsigned i;
	if (!out || outCap < CRYSTUB_PATCH_LEN) return fail(why, whyCap, "no room for the %u bytes", (unsigned)CRYSTUB_PATCH_LEN);
	if (!crystub_facts(b, len, &f, why, whyCap)) return false;
	if (lastFood <= f.hi) return fail(why, whyCap, "the last food %d is not above the stock top %d: nothing to extend", lastFood, f.hi);
	if (lastFood > 0xFFFF) return fail(why, whyCap, "the last food %d is not a concept number", lastFood);
	out[0] = 0x81;
	out[1] = b[4];
	for (i = 0; i < 4; i++) out[2 + i] = b[5 + i];
	for (i = 0; i < 4; i++) out[6 + i] = (unsigned char)((unsigned)lastFood >> (8 * i));
	return true;
}

bool crystub_ask_foods(const int *foods, unsigned n, const CryFacts &f, char *why, unsigned whyCap)
{
	unsigned i, j, kinds;
	if (!foods) return fail(why, whyCap, "no food list");
	if (f.hi <= f.lo) return fail(why, whyCap, "the stock bounds are %d and %d", f.lo, f.hi);
	kinds = (unsigned)(f.hi - f.lo);
	if (n <= kinds) return fail(why, whyCap, "the list holds %u foods, no more than the %u kinds: there is nothing more to cry for", n, kinds);
	for (i = 0; i < n; i++) {
		if (i < kinds ? foods[i] != f.lo + 1 + (int)i : foods[i] <= f.hi) return fail(why, whyCap, "food %u is concept %d: the list is not the kinds %d..%d and then foods above them", i, foods[i], f.lo + 1, f.hi);
		for (j = 0; j < i; j++) if (foods[j] == foods[i]) return fail(why, whyCap, "concept %d is in the food list twice", foods[i]);
	}
	return true;
}

bool crystub_ask_code(const unsigned char *b, unsigned len, unsigned at, unsigned ask, unsigned char *out, unsigned outCap, char *why, unsigned whyCap)
{
	enum { PUSH = 6, CALL = 5, TEST = 2, JE = 2 };
	CryFacts f; unsigned i, rel; int jump;
	if (!out || outCap < CRYSTUB_ASK_LEN) return fail(why, whyCap, "no room for the %u bytes", (unsigned)CRYSTUB_ASK_LEN);
	if (!ask) return fail(why, whyCap, "nothing to ask");
	if (!crystub_facts(b, len, &f, why, whyCap)) return false;
	jump = f.skip - (int)(CRYSTUB_ASK_OFF + PUSH + CALL + TEST + JE);
	if (jump > 0x7F) return fail(why, whyCap, "the jump past the cry is %d bytes, more than a short jump reaches", jump);
	memset(out, 0x90, CRYSTUB_ASK_LEN);
	out[0] = 0xFF; out[1] = 0xB0;
	for (i = 0; i < 4; i++) out[2 + i] = b[5 + i];
	rel = ask - (at + CRYSTUB_ASK_OFF + PUSH + CALL);
	out[6] = 0xE8;
	for (i = 0; i < 4; i++) out[7 + i] = (unsigned char)(rel >> (8 * i));
	out[11] = 0x85; out[12] = 0xC0;
	out[13] = 0x74; out[14] = (unsigned char)jump;
	return true;
}
