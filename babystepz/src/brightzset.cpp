#include "brightzset.h"
#include <stdio.h>
#include <string.h>

#define BZ_MOST 200

bool bz_api(HMODULE brightz, BzApi *api)
{
	api->get = brightz ? (BrightzGetSetting_t)GetProcAddress(brightz, BRIGHTZ_GET_SETTING) : NULL;
	api->set = brightz ? (BrightzSetSetting_t)GetProcAddress(brightz, BRIGHTZ_SET_SETTING) : NULL;
	return api->get && api->set;
}

struct Raw { int kind, value, enabled; char key[64], label[200], help[800]; };
static void copy(char *to, unsigned cap, const char *s) { to[0] = 0; if (s) { strncpy(to, s, cap - 1); to[cap - 1] = 0; } }

static int get_one(BrightzGetSetting_t fn, int i, Raw *r, DWORD *code)
{
	BrightzSetting s;
	memset(&s, 0, sizeof(s)); s.size = sizeof(s);
	__try {
		if (!fn(i, &s)) return 0;
		r->kind = s.kind; r->value = s.value; r->enabled = s.enabled;
		copy(r->key, sizeof(r->key), s.key); copy(r->label, sizeof(r->label), s.label); copy(r->help, sizeof(r->help), s.help);
		return 1;
	} __except (EXCEPTION_EXECUTE_HANDLER) { *code = GetExceptionCode(); return -1; }
}

static int set_one(BrightzSetSetting_t fn, const char *key, int value, char *why, int cap, DWORD *code)
{
	__try { return fn(key, value, why, cap) ? 1 : 0; }
	__except (EXCEPTION_EXECUTE_HANDLER) { *code = GetExceptionCode(); return -1; }
}

bool bz_read(const BzApi &api, std::vector<BzSetting> &list, std::string &log, std::string &why)
{
	char b[200]; DWORD code = 0;
	list.clear();
	for (int i = 0; i < BZ_MOST; i++) {
		Raw r; int got = get_one(api.get, i, &r, &code);
		if (got < 0) { _snprintf(b, sizeof(b) - 1, "asking Brightz for its setting %d faulted (exception 0x%08lX)", i, code); b[sizeof(b) - 1] = 0; why = b; list.clear(); return false; }
		if (got == 0) break;
		if (r.kind != BZS_CHECK || !r.key[0]) { _snprintf(b, sizeof(b) - 1, "Brightz's setting %d (\"%s\", kind %d) is of a kind this Babystepz does not know: left out\n", i, r.key, r.kind); b[sizeof(b) - 1] = 0; log += b; continue; }
		BzSetting s; s.key = r.key; s.label = r.label; s.help = r.help; s.on = r.value != 0; s.enabled = r.enabled != 0;
		list.push_back(s);
	}
	if (list.empty()) { why = "Brightz has no settings to show"; return false; }
	return true;
}

int bz_find(const std::vector<BzSetting> &list, const char *key)
{
	for (size_t i = 0; i < list.size(); i++) if (list[i].key == key) return (int)i;
	return -1;
}

bool bz_apply(const BzApi &api, const std::vector<BzSetting> &was, const std::vector<BzSetting> &now, std::string &log, std::string &err)
{
	bool any = false;
	for (size_t i = 0; i < was.size() && i < now.size(); i++) {
		char why[700] = "", b[200]; DWORD code = 0; int r;
		if (now[i] == was[i]) continue;
		r = set_one(api.set, now[i].key.c_str(), now[i].on ? 1 : 0, why, sizeof(why), &code);
		why[sizeof(why) - 1] = 0;
		if (r > 0) { log += "Brightz: \"" + now[i].label + "\" is " + (now[i].on ? "on" : "off") + " now\n"; any = true; continue; }
		if (r < 0) { _snprintf(b, sizeof(b) - 1, "Brightz faulted (exception 0x%08lX)", code); b[sizeof(b) - 1] = 0; } else { b[0] = 0; if (!why[0]) strcpy(b, "Brightz said no, and not why"); }
		err += "Brightz, \"" + now[i].label + "\": " + (b[0] ? b : why) + "\n";
	}
	return any;
}
