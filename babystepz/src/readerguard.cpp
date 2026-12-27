#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "readerguard.h"

static ReaderGuardEnv g_env;
static bool           g_installed;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

enum Shape {
	SHAPE_UNREADABLE,
	SHAPE_STOCK,
	SHAPE_GUARDED,
	SHAPE_OTHER
};

static Shape classify(const ReaderGuardEnv &e, unsigned *at)
{
	unsigned i; bool guarded = false;
	__try {
		for (i = 0; i < e.bodyLen; i++) {
			if (e.body[i] == e.stock[i]) continue;
			if (i == e.siteOff && e.body[i] == e.patched) { guarded = true; continue; }
			*at = i;
			return SHAPE_OTHER;
		}
		return guarded ? SHAPE_GUARDED : SHAPE_STOCK;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return SHAPE_UNREADABLE; }
}

static bool write_byte(unsigned char *at, unsigned char v)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, 1, PAGE_EXECUTE_READWRITE, &old)) return false;
	*at = v;
	VirtualProtect(at, 1, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, 1);
	return true;
}

bool readerguard_install(const ReaderGuardEnv &env, char *why, unsigned cap)
{
	unsigned at = 0; unsigned char now; Shape s;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.body || !env.stock || !env.bodyLen) return refuse(why, cap, "the reader, its stock bytes or their length is missing");
	if (env.siteOff >= env.bodyLen) return refuse(why, cap, "the changed byte's offset %u is outside the %u-byte reader", env.siteOff, env.bodyLen);
	if (env.patched == env.stock[env.siteOff]) return refuse(why, cap, "the patched byte %02X is the stock byte: nothing to write", env.patched);
	s = classify(env, &at);
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the reader cannot be read");
	if (s == SHAPE_GUARDED) return refuse(why, cap, "the byte at offset %u already holds %02X and the rest is stock: this very change was made by something else, so Memoryz writes nothing and does not own it", env.siteOff, env.patched);
	if (s == SHAPE_OTHER) return refuse(why, cap, "the reader differs from the stock bytes at offset %u (found %02X, expected %02X): something else has changed it, or this is not the game Memoryz was derived from, so Memoryz leaves it alone", at, env.body[at], env.stock[at]);

	g_env = env;
	if (!write_byte(env.body + env.siteOff, env.patched)) return refuse(why, cap, "could not write the byte (%lu)", GetLastError());
	__try { now = env.body[env.siteOff]; }
	__except (EXCEPTION_EXECUTE_HANDLER) { now = (unsigned char)~env.patched; }
	if (now != env.patched) {
		write_byte(env.body + env.siteOff, env.stock[env.siteOff]);
		return refuse(why, cap, "the byte reads back as %02X after writing %02X; the stock byte was put back", now, env.patched);
	}
	g_installed = true;
	return true;
}

bool readerguard_holds(char *why, unsigned cap)
{
	unsigned at = 0; Shape s;
	if (!g_installed) return refuse(why, cap, "the guard is not installed");
	s = classify(g_env, &at);
	if (s == SHAPE_GUARDED) return true;
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the reader cannot be read");
	if (s == SHAPE_STOCK) return refuse(why, cap, "the guarded byte holds the stock %02X again: something else has put it back", g_env.stock[g_env.siteOff]);
	return refuse(why, cap, "the reader has changed at offset %u (found %02X; stock %02X%s)", at, g_env.body[at], g_env.stock[at],
	              at == g_env.siteOff ? ", and the guard's byte is not there either" : "");
}

bool readerguard_remove(void)
{
	if (!g_installed) return false;
	if (!readerguard_holds(NULL, 0)) return false;
	if (!write_byte(g_env.body + g_env.siteOff, g_env.stock[g_env.siteOff])) return false;
	g_installed = false;
	return true;
}
