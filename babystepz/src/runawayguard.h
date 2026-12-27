#pragma once

#define RUNAWAY_MAX 256u
#define RUNAWAY_JL  0x7Cu
#define RUNAWAY_JMP 0xEBu

struct RunawayEnv {
	unsigned char       *fn;
	const unsigned char *stock;
	unsigned             len;
	unsigned             jlAt;
	bool                 heldByOther;
};

bool runaway_install(const RunawayEnv &env, char *why, unsigned whyCap);

bool runaway_holds(char *why, unsigned whyCap);

bool runaway_ours(void);

bool runaway_remove(void);
