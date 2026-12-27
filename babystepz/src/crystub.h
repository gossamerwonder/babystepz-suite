#pragma once

#define CRYSTUB_PATCH_OFF   12u
#define CRYSTUB_PATCH_LEN   10u
#define CRYSTUB_SHAPE_LEN   24u
#define CRYSTUB_ASK_OFF     3u
#define CRYSTUB_ASK_LEN     21u

struct CryFacts {
	int      lo;
	int      hi;
	unsigned wantDisp;
	int      skip;
};

bool crystub_facts(const unsigned char *branch, unsigned len, CryFacts *out, char *why, unsigned whyCap);

bool crystub_last_food(const int *foods, unsigned n, const CryFacts &f, int *last, char *why, unsigned whyCap);

bool crystub_code(const unsigned char *branch, unsigned len, int lastFood, unsigned char *out, unsigned outCap, char *why, unsigned whyCap);

bool crystub_ask_foods(const int *foods, unsigned n, const CryFacts &f, char *why, unsigned whyCap);

bool crystub_ask_code(const unsigned char *branch, unsigned len, unsigned at, unsigned ask, unsigned char *out, unsigned outCap, char *why, unsigned whyCap);
