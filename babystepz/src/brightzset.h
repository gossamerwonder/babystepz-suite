#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include "brightz_settings.h"

struct BzApi { BrightzGetSetting_t get; BrightzSetSetting_t set; };

struct BzSetting {
	std::string key, label, help;
	bool on = false, enabled = false;
	bool operator==(const BzSetting &o) const { return key == o.key && on == o.on; }
};

bool bz_api(HMODULE brightz, BzApi *api);

bool bz_read(const BzApi &api, std::vector<BzSetting> &list, std::string &log, std::string &why);

int bz_find(const std::vector<BzSetting> &list, const char *key);

bool bz_apply(const BzApi &api, const std::vector<BzSetting> &was, const std::vector<BzSetting> &now, std::string &log, std::string &err);
