#pragma once

struct ReaderGuardEnv {
	unsigned char       *body;
	const unsigned char *stock;
	unsigned             bodyLen;
	unsigned             siteOff;
	unsigned char        patched;
	void               (*log)(const char *fmt, ...);
};

bool readerguard_install(const ReaderGuardEnv &env, char *why, unsigned whyCap);

bool readerguard_holds(char *why, unsigned whyCap);

bool readerguard_remove(void);
