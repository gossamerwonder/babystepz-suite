#pragma once
#include <windows.h>

struct AnyScenesEnv {
	unsigned char *(*at)(unsigned va);
	HMODULE       (*module_of)(const void *p);
	void          (*log)(const char *fmt, ...);
	const char    *rooms;
	bool          (*room)(void *room);
};

bool anyscenes_install(const AnyScenesEnv &env, char *why, unsigned cap);
bool anyscenes_holds(char *why, unsigned cap);
void anyscenes_remove(void);
void anyscenes_counts(unsigned *toPlaypen, unsigned *stayed, unsigned *itself, unsigned *standIns);
HMODULE anyscenes_module_of(const void *p);
void anyscenes_forget(void *room);
