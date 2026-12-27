#pragma once

typedef int (*FlavorDrawAddFn)(void *personality, void *sprite);

struct FlavorDrawEnv {
	unsigned char *site;
	void          *calc;
	const void    *matchReturn;
	int            offFrameLink;
	int            offFramePers;
	unsigned       offLinkTarget;
	FlavorDrawAddFn add;
	void         (*log)(const char *fmt, ...);
};

struct FlavorDrawStats {
	unsigned calls;
	unsigned other;
	unsigned match;
	unsigned added;
	unsigned moved;
	int      lastAdd;
	long long sumMoved;
	unsigned faults;
};

bool flavordraw_install(const FlavorDrawEnv &env, char *why, unsigned whyCap);
bool flavordraw_holds(char *why, unsigned whyCap);
bool flavordraw_live(void);
void flavordraw_stats(FlavorDrawStats *out);
bool flavordraw_remove(void);

int   flavordraw_eval(int inborn, int association, char *workerFrame);
void *flavordraw_stub_address(void);
