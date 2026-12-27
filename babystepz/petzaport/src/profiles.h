#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include "images.h"

struct Profile {
	std::wstring name, description, folder;
	PiImage icon;
	bool active = false;
};

struct ProfileStore {
	std::wstring root, adopted = L"Adopted Babyz";
	std::vector<Profile> list;
	void (*log)(const char *fmt, ...) = NULL;
};

void ps_load(ProfileStore &s, bool make);
int  ps_active(const ProfileStore &s);
std::vector<std::wstring> ps_babies(const ProfileStore &s, int i);

bool ps_create(ProfileStore &s, const std::wstring &name, const std::wstring &description, const PiImage &icon, std::string &why);
bool ps_change(ProfileStore &s, int i, const std::wstring &name, const std::wstring &description, const PiImage &icon, std::string &why);

bool ps_switch(ProfileStore &s, int i, std::string &why);

std::string ps_xml(const Profile &p);
bool ps_read_xml(const std::string &bytes, Profile &p);
