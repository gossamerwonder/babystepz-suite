#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "bytepatch.h"

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

enum Shape {
	SHAPE_UNREADABLE,
	SHAPE_STOCK,
	SHAPE_WANTED,
	SHAPE_OTHER
};

static Shape classify(const BytePatch &p, unsigned *at)
{
	unsigned i; bool stock = true, wanted = true;
	__try {
		for (i = 0; i < p.len; i++) {
			if (p.at[i] != p.stock[i]) stock = false;
			if (p.at[i] != p.wanted[i]) wanted = false;
			if (!stock && !wanted) { *at = i; return SHAPE_OTHER; }
		}
		return stock ? SHAPE_STOCK : SHAPE_WANTED;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return SHAPE_UNREADABLE; }
}

static bool write_bytes(unsigned char *at, const unsigned char *src, unsigned len)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, len, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, src, len);
	VirtualProtect(at, len, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, len);
	return true;
}

bool bytepatch_install(BytePatch &p, char *why, unsigned cap)
{
	unsigned at = 0, i; Shape s;
	if (p.installed) return refuse(why, cap, "already installed");
	if (!p.at || !p.stock || p.len == 0 || p.len > BYTEPATCH_MAX) return refuse(why, cap, "the region, its stock bytes or their length (%u) is missing or out of range", p.len);
	if (memcmp(p.stock, p.wanted, p.len) == 0) return refuse(why, cap, "the wanted bytes are the stock bytes: nothing to write");
	s = classify(p, &at);
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the region cannot be read");
	if (s == SHAPE_WANTED) return refuse(why, cap, "the region already holds the wanted bytes: this very change was made by something else, so Memoryz writes nothing and does not own it");
	if (s == SHAPE_OTHER) return refuse(why, cap, "the region differs from the stock bytes at offset %u (found %02X, expected %02X): something else has changed it, or this is not the game Memoryz was derived from, so Memoryz leaves it alone", at, p.at[at], p.stock[at]);

	if (!write_bytes(p.at, p.wanted, p.len)) return refuse(why, cap, "could not write the region (%lu)", GetLastError());
	s = classify(p, &at);
	if (s != SHAPE_WANTED) {
		unsigned char now = 0;
		__try { now = p.at[at]; } __except (EXCEPTION_EXECUTE_HANDLER) { }
		write_bytes(p.at, p.stock, p.len);
		for (i = 0; i < p.len; i++) if (p.wanted[i] != p.stock[i]) break;
		return refuse(why, cap, "the region does not read back as written (offset %u holds %02X); the stock bytes were put back", s == SHAPE_OTHER ? at : i, now);
	}
	p.installed = true;
	return true;
}

bool bytepatch_holds(const BytePatch &p, char *why, unsigned cap)
{
	unsigned at = 0; Shape s;
	if (!p.installed) return refuse(why, cap, "the patch is not installed");
	s = classify(p, &at);
	if (s == SHAPE_WANTED) return true;
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the region cannot be read");
	if (s == SHAPE_STOCK) return refuse(why, cap, "the region holds the stock bytes again: something else has put them back");
	return refuse(why, cap, "the region has changed at offset %u (found %02X; wanted %02X, stock %02X)", at, p.at[at], p.wanted[at], p.stock[at]);
}

bool bytepatch_remove(BytePatch &p)
{
	if (!p.installed) return false;
	if (!bytepatch_holds(p, NULL, 0)) return false;
	if (!write_bytes(p.at, p.stock, p.len)) return false;
	p.installed = false;
	return true;
}
