#pragma once

struct TraitsLnzEnv {
	unsigned char *site;
	void          *streamOut;
	const char   *(*sectionFor)(void *linez, unsigned *len);
	bool          (*write)(void *os, const char *text, unsigned len);
	void          (*log)(const char *fmt, ...);
};

struct TraitsLnzStats {
	unsigned calls;
	unsigned asked;
	unsigned appended;
	unsigned writeFails;
	unsigned faults;
};

bool traitslnz_install(const TraitsLnzEnv &env, char *why, unsigned whyCap);
bool traitslnz_holds(char *why, unsigned whyCap);
bool traitslnz_live(void);
void traitslnz_stats(TraitsLnzStats *out);
bool traitslnz_remove(void);

void *traitslnz_stub_address(void);
