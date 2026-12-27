#pragma once

#define BYTEPATCH_MAX 64u

struct BytePatch {
	unsigned char       *at;
	const unsigned char *stock;
	unsigned char        wanted[BYTEPATCH_MAX];
	unsigned             len;
	bool                 installed;
};

bool bytepatch_install(BytePatch &p, char *why, unsigned whyCap);

bool bytepatch_holds(const BytePatch &p, char *why, unsigned whyCap);

bool bytepatch_remove(BytePatch &p);
