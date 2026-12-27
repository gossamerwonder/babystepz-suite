#pragma once
#include <stddef.h>

struct WalkMainEnv {
	void     *(__cdecl *alloc)(unsigned bytes);
	void      (__cdecl *release)(void *p);
	size_t    (__cdecl *blockSize)(void *p);
	void       *framesFn;
	const char *path;
	const void *libs;
	unsigned    offCount;
	unsigned    offMain;
	unsigned    offBackup;
	unsigned    offData;
	unsigned    offLast;
	unsigned    offFrameDb;
	unsigned    offBreed;
};

#define WALKMAIN_MAX_SCRIPTS 16u
#define WALKMAIN_MAX_WORDS   4096u

struct WalkMainPack {
	unsigned n;
	unsigned rec[WALKMAIN_MAX_SCRIPTS][8];
	unsigned nWords;
	unsigned words[WALKMAIN_MAX_WORDS];
};

struct WalkMainHeld {
	int       base;
	void     *data;
	unsigned  dataWords;
	void     *frameDb;
	void     *frames;
};

bool walkmain_parse(const unsigned char *scp, unsigned size, const unsigned char *magic, unsigned magicLen, WalkMainPack *out, char *why, unsigned cap);

void walkmain_record(const WalkMainPack &pack, unsigned k, int base, unsigned dataWords, unsigned out[8]);

enum WalkMainState { WM_WHOLE, WM_GONE, WM_DISTURBED };
WalkMainState walkmain_check(const WalkMainEnv &env, const void *baby, const WalkMainPack &pack, const WalkMainHeld &held);

enum WalkMainPut { WMP_OK, WMP_REFUSED, WMP_NOT_NOW };
WalkMainPut walkmain_put(const WalkMainEnv &env, void *baby, const WalkMainPack &pack, WalkMainHeld *held, char *why, unsigned cap);
