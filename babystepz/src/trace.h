#pragma once

enum TraceHook {
	TH_LEARN = 0, TH_EMOTION, TH_INTERACT, TH_SETREL, TH_EVENTBABY,
	TH_VOICE, TH_REWARD, TH_DISCIPLINE,
	TH_BIO,
	TH_COUNT
};

struct TraceEnv {
	void      **vtable;
	unsigned    nslots;
	unsigned    slot[TH_COUNT];
	void       *stock[TH_COUNT];
	void      **emptySpriteCell;
	const void *spriteList;
	unsigned char *moduleBase;
	unsigned    moduleSize;
	unsigned    preferredBase;
	const char *csvPath;
	unsigned    countFlushMs;
	unsigned  (*now)(void);
	void      (*log)(const char *fmt, ...);
};

extern const char *const TRACE_HOOK_NAME[TH_COUNT];

bool trace_install(const TraceEnv &env, char *why, unsigned whyCap);

bool trace_holds(char *why, unsigned whyCap);

void *trace_passes_to(unsigned slot, const void *current);

void *trace_caller(unsigned slot);

void trace_stats(unsigned calls[TH_COUNT], unsigned faults[TH_COUNT]);

void trace_note(const char *fmt, ...);

void trace_describe(const void *s, char *out, unsigned cap);

void trace_flush_counts(void);

void trace_remove(void);
