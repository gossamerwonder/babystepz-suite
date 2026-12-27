#pragma once

#define LG_SITE_LEN 6

struct LoadGuardEnv {
	unsigned char       *win;
	const unsigned char *stock;
	unsigned             winLen;
	unsigned             siteOff;
	unsigned             skipOff;
	void               (__cdecl *onSkip)(const char *rec);
};

bool loadguard_install(const LoadGuardEnv &env, char *why, unsigned whyCap);

bool loadguard_holds(char *why, unsigned whyCap);

bool loadguard_remove(void);

void loadguard_describe(const char *rec, char *out, unsigned cap);

typedef int (*LoadGuardWriter)(unsigned char *at, const unsigned char *bytes, unsigned n);
void loadguard_set_writer(LoadGuardWriter w);
int  loadguard_real_write(unsigned char *at, const unsigned char *bytes, unsigned n);
void loadguard_internals(const void **stub, const void **continueAt, const void **skipTo);
