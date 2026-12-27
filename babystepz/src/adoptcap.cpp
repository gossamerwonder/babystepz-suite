#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "adoptcap.h"

static AdoptCapEnv g_env;
static bool        g_installed;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

enum Shape {
	SHAPE_UNREADABLE,
	SHAPE_STOCK,
	SHAPE_RAISED,
	SHAPE_OTHER
};

static Shape classify(const AdoptCapEnv &e, unsigned *at)
{
	unsigned i; bool raised = false;
	__try {
		for (i = 0; i < e.bodyLen; i++) {
			if (e.body[i] == e.stock[i]) continue;
			if (i >= e.skipOff && i < e.skipOff + e.skipLen) continue;
			if (i == e.siteOff && e.body[i] == e.patched) { raised = true; continue; }
			*at = i;
			return SHAPE_OTHER;
		}
		return raised ? SHAPE_RAISED : SHAPE_STOCK;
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

bool adoptcap_install(const AdoptCapEnv &env, char *why, unsigned cap)
{
	unsigned at = 0; unsigned char now; Shape s;
	if (g_installed) return refuse(why, cap, "already installed");
	if (!env.body || !env.stock || !env.bodyLen) return refuse(why, cap, "the window, its stock bytes or their length is missing");
	if (env.siteOff >= env.bodyLen) return refuse(why, cap, "the changed byte's offset %u is outside the %u-byte window", env.siteOff, env.bodyLen);
	if (env.patched <= env.stock[env.siteOff]) return refuse(why, cap, "the new byte %02X is not above the stock byte %02X: this fix only raises the cap, so there is nothing to write", env.patched, env.stock[env.siteOff]);
	if (env.patched > 0x7F) return refuse(why, cap, "the new byte %02X does not fit a positive imm8 (the compare is signed)", env.patched);
	if (env.skipLen && (env.skipOff > env.bodyLen || env.skipLen > env.bodyLen - env.skipOff || (env.siteOff >= env.skipOff && env.siteOff - env.skipOff < env.skipLen))) return refuse(why, cap, "the skipped range (offset %u, %u bytes) runs past the window or covers the changed byte", env.skipOff, env.skipLen);
	s = classify(env, &at);
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the window cannot be read");
	if (s == SHAPE_RAISED) return refuse(why, cap, "the byte at offset %u already holds %02X and the rest is stock: this very change was made by something else, so Memoryz writes nothing and does not own it", env.siteOff, env.patched);
	if (s == SHAPE_OTHER) return refuse(why, cap, "the window differs from the stock bytes at offset %u (found %02X, expected %02X): something else has changed it, or this is not the game Memoryz was derived from, so Memoryz leaves it alone", at, env.body[at], env.stock[at]);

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

bool adoptcap_holds(char *why, unsigned cap)
{
	unsigned at = 0; Shape s;
	if (!g_installed) return refuse(why, cap, "the fix is not installed");
	s = classify(g_env, &at);
	if (s == SHAPE_RAISED) return true;
	if (s == SHAPE_UNREADABLE) return refuse(why, cap, "the window cannot be read");
	if (s == SHAPE_STOCK) return refuse(why, cap, "the byte holds the stock %02X again: something else has put it back", g_env.stock[g_env.siteOff]);
	return refuse(why, cap, "the window has changed at offset %u (found %02X; stock %02X%s)", at, g_env.body[at], g_env.stock[at],
	              at == g_env.siteOff ? ", and the fix's byte is not there either" : "");
}

bool adoptcap_skip(unsigned off, unsigned len)
{
	if (g_env.bodyLen && (off > g_env.bodyLen || len > g_env.bodyLen - off || (g_env.siteOff >= off && g_env.siteOff - off < len))) return false;
	g_env.skipOff = off; g_env.skipLen = len;
	return true;
}

bool adoptcap_remove(void)
{
	if (!g_installed) return false;
	if (!adoptcap_holds(NULL, 0)) return false;
	if (!write_byte(g_env.body + g_env.siteOff, g_env.stock[g_env.siteOff])) return false;
	g_installed = false;
	return true;
}
