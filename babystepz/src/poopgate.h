#pragma once

struct PoopGateEnv {
	void *stock;
	void *stockDiaper;
	int  (*petzaBox)(void);
	unsigned (*now)(void);
	bool (*staysPut)(void *baby);
	int *(*area)(void);
	const volatile unsigned char *jle;
	void (*log)(const char *fmt, ...);
};

#define POOPGATE_POLL_MS 2000u
#define POOPGATE_REG_KEY   "Software\\Sherlock Software\\PetzA"
#define POOPGATE_REG_VALUE "NoDiaperChanges"

bool poopgate_install(const PoopGateEnv &env, char *why, unsigned whyCap);

void *poopgate_filter(void);

bool poopgate_diaper_install(const PoopGateEnv &env, char *why, unsigned whyCap);

void *poopgate_diaper_status(void);

int poopgate_read_registry(const char *subkey, const char *value);

struct PoopGateStats {
	unsigned tests;
	unsigned closed;
	unsigned wide;
	unsigned passed;
	unsigned polls;
	unsigned faults;
	unsigned dReads;
	unsigned dDirty;
	unsigned dHidden;
	int      box;
};
PoopGateStats poopgate_stats(void);

void poopgate_reset(void);
void poopgate_set_registry(const char *subkey, const char *value);
