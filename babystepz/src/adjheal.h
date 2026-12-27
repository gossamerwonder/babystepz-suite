#pragma once

#define AH_REPLACED_LEN 6
#define AH_MAX_ADJ      64
#define AH_MAX_SKIP     8

struct AdjHealEnv {
	unsigned char       *win;
	const unsigned char *stock;
	unsigned             winLen;
	unsigned             siteOff;
	unsigned             slotExtra;
	unsigned             adjBase;
	unsigned             adjCount;
	const unsigned char *skip;
	unsigned             nskip;
	unsigned             adjSize, adjMass, adjFriction, adjBounce;
	void               (*log)(const char *fmt, ...);
};

bool adjheal_install(const AdjHealEnv &env, char *why, unsigned whyCap);

bool adjheal_holds(char *why, unsigned whyCap);

bool adjheal_remove(void);

struct AdjHealStats {
	unsigned seen;
	unsigned fresh;
	unsigned loaded;
	unsigned pristine;
	unsigned healed;
	unsigned noEffect;
	unsigned known;
	unsigned faults;
};
AdjHealStats adjheal_stats(void);

typedef int (*AdjHealWriter)(unsigned char *at, const unsigned char *bytes, unsigned n);
void adjheal_set_writer(AdjHealWriter w);
int  adjheal_real_write(unsigned char *at, const unsigned char *bytes, unsigned n);
void adjheal_internals(const void **stub);
void adjheal_reset(void);
