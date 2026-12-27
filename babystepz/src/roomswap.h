#pragma once

struct RoomSwapEnv {
	unsigned char *(*at)(unsigned va);
	const char *gameDir;
	void (*log)(const char *fmt, ...);
	void (*letGo)(void *room);
	unsigned (*now)(void);
};

bool roomswap_install(const RoomSwapEnv &env, char *why, unsigned cap);
void roomswap_remove(void);
bool roomswap_tick(void);

struct RoomSwapCounts { unsigned made, back, waits, failed; };
void roomswap_counts(RoomSwapCounts *c);
