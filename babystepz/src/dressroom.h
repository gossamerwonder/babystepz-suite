#pragma once
#include <windows.h>

struct DressRoomEnv {
	unsigned char *(*at)(unsigned va);
	HMODULE       (*module_of)(const void *p);
	void          (*log)(const char *fmt, ...);
	bool          (*says_so)(HMODULE file);
	bool          anyRoom;
	bool          rooms;
};

struct DressRoomCounts {
	unsigned onStock, onAnywhere, onRoom, onNo;
	unsigned offStock, offClass, offMark, offNo;
};

bool dressroom_install(const DressRoomEnv &env, char *why, unsigned cap);
bool dressroom_holds(char *why, unsigned cap);
void dressroom_remove(void);
void dressroom_counts(DressRoomCounts *out);
void dressroom_forget(void *room);
