#pragma once

typedef void (__cdecl *LoadProbeFn)(unsigned ebp, unsigned eax);

struct LoadProbeHook {
	const char          *name;
	unsigned char       *site;
	const unsigned char *stock;
	unsigned             len;
	LoadProbeFn          fn;
};

bool loadprobe_patch(const LoadProbeHook *hooks, unsigned n, char *why, unsigned cap);
bool loadprobe_holds(char *why, unsigned cap);
unsigned loadprobe_remove(void);

struct LoadProbeEnv {
	int apInfoArg;
	int apOk;
	int apStored;
	int apHdrSum;
	int apBodySum;
	int anName;
	int anMissing;
	int anStackByte;
	unsigned liId, liName, liGuid;
	unsigned liHdrWord;
	unsigned liStride;
	unsigned listDataAt, listCountAt;
	unsigned petzDataAt;
	unsigned petzStride, petzPtrOff;
	unsigned petzDependentOff;
	unsigned ssvAt, ssvQuietOff;
	unsigned maxLines;
	void   (*log)(const char *fmt, ...);
};

struct LoadProbeStats {
	unsigned lines;
	unsigned infoReads;
	unsigned infoBad;
	unsigned hdrChecks, hdrMismatch;
	unsigned streamBad;
	unsigned bodyChecks, bodyMismatch;
	unsigned loaded, failed;
	unsigned openFailed;
	unsigned faults;
};

struct LoadProbePins {
	const unsigned char *hookA;
	const unsigned char *infoBefore;
	const unsigned char *infoAfter;
	const unsigned char *hdrBefore;
	const unsigned char *bodyBefore;
	const unsigned char *nameArg;
	const unsigned char *loadedBefore;
	const unsigned char *listCount;
	const unsigned char *listData;
	const unsigned char *nameOff;
	const unsigned char *petzVec;
	const unsigned char *ssvRef;
	const unsigned char *openAfter;
	const unsigned char *dependent;
};
bool loadprobe_derive(const LoadProbePins &pins, LoadProbeEnv *env, char *why, unsigned cap);

void loadprobe_env(const LoadProbeEnv &env);
void loadprobe_stats(LoadProbeStats *out);

void __cdecl loadprobe_ev_info(unsigned ebp, unsigned eax);
void __cdecl loadprobe_ev_header(unsigned ebp, unsigned eax);
void __cdecl loadprobe_ev_stream(unsigned ebp, unsigned eax);
void __cdecl loadprobe_ev_body(unsigned ebp, unsigned eax);
void __cdecl loadprobe_ev_loaded(unsigned ebp, unsigned eax);
void __cdecl loadprobe_ev_openfail(unsigned ebp, unsigned eax);

int loadprobe_list(void);
