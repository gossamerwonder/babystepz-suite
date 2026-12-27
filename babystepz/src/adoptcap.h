#pragma once

struct AdoptCapEnv {
	unsigned char       *body;
	const unsigned char *stock;
	unsigned             bodyLen;
	unsigned             siteOff;
	unsigned char        patched;
	void               (*log)(const char *fmt, ...);
	unsigned             skipOff;
	unsigned             skipLen;
};

bool adoptcap_install(const AdoptCapEnv &env, char *why, unsigned whyCap);

bool adoptcap_holds(char *why, unsigned whyCap);

bool adoptcap_remove(void);

bool adoptcap_skip(unsigned off, unsigned len);
