#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "loadprobe.h"

#define MAX_HOOKS   8
#define MAX_LEN     16
#define STUB_SLOT   64

struct HookState {
	unsigned char *site;
	unsigned       len;
	unsigned char  stock[MAX_LEN];
	unsigned char  jump[MAX_LEN];
	unsigned char *stub;
	unsigned       stubLen;
	unsigned char  stubCopy[STUB_SLOT];
};

static HookState        g_hook[MAX_HOOKS];
static unsigned         g_nhooks = 0;
static unsigned char   *g_page = NULL;
static LoadProbeEnv     g_env;
static bool             g_haveEnv = false;
static LoadProbeStats   g_st;
static bool             g_capSaid = false;

static void refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (!why || !cap) return;
	va_start(ap, fmt); _vsnprintf(why, cap - 1, fmt, ap); va_end(ap);
	why[cap - 1] = 0;
}

static void put32(unsigned char *p, unsigned v) { memcpy(p, &v, 4); }

static bool write_code(unsigned char *at, const unsigned char *bytes, unsigned n)
{
	DWORD old, tmp;
	if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(at, bytes, n);
	VirtualProtect(at, n, old, &tmp);
	FlushInstructionCache(GetCurrentProcess(), at, n);
	return true;
}

static unsigned build_stub(unsigned char *out, const LoadProbeHook &h)
{
	unsigned n = 0;
	out[n++] = 0x9C;
	out[n++] = 0x60;
	out[n++] = 0x50;
	out[n++] = 0x55;
	out[n++] = 0xE8; put32(out + n, (unsigned)((unsigned char *)h.fn - (out + n + 4))); n += 4;
	out[n++] = 0x83; out[n++] = 0xC4; out[n++] = 0x08;
	out[n++] = 0x61;
	out[n++] = 0x9D;
	memcpy(out + n, h.stock, h.len); n += h.len;
	out[n++] = 0xE9; put32(out + n, (unsigned)((h.site + h.len) - (out + n + 4))); n += 4;
	return n;
}

bool loadprobe_patch(const LoadProbeHook *h, unsigned n, char *why, unsigned cap)
{
	unsigned i, j, done; DWORD old; bool ok;
	if (why && cap) why[0] = 0;
	if (g_nhooks) { refuse(why, cap, "already installed"); return false; }
	if (!h || n == 0 || n > MAX_HOOKS) { refuse(why, cap, "%u hooks: need 1..%d", n, MAX_HOOKS); return false; }
	for (i = 0; i < n; i++) {
		if (!h[i].site || !h[i].stock || !h[i].fn) { refuse(why, cap, "hook %u (%s): the site, its stock bytes or its function is missing", i, h[i].name ? h[i].name : "?"); return false; }
		if (h[i].len < 5 || h[i].len > MAX_LEN) { refuse(why, cap, "hook %s: %u bytes; a jump needs 5 and at most %d are kept", h[i].name, h[i].len, MAX_LEN); return false; }
		for (j = 0; j < i; j++)
			if (h[i].site < h[j].site + h[j].len && h[j].site < h[i].site + h[i].len) { refuse(why, cap, "hooks %s and %s overlap", h[j].name, h[i].name); return false; }
		ok = true;
		__try { if (memcmp(h[i].site, h[i].stock, h[i].len)) ok = false; }
		__except (EXCEPTION_EXECUTE_HANDLER) { refuse(why, cap, "hook %s: the site cannot be read", h[i].name); return false; }
		if (!ok) { refuse(why, cap, "hook %s: the bytes at the site are not the stock ones: something else has changed them, so Memoryz leaves them alone", h[i].name); return false; }
	}
	g_page = (unsigned char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!g_page) { refuse(why, cap, "no memory for the stubs (%lu)", GetLastError()); return false; }
	memset(g_hook, 0, sizeof(g_hook));
	for (i = 0; i < n; i++) {
		HookState &s = g_hook[i];
		s.site = h[i].site; s.len = h[i].len; memcpy(s.stock, h[i].stock, s.len);
		s.stub = g_page + i * STUB_SLOT;
		s.stubLen = build_stub(s.stub, h[i]);
		memcpy(s.stubCopy, s.stub, s.stubLen);
		s.jump[0] = 0xE9; put32(s.jump + 1, (unsigned)(s.stub - (s.site + 5)));
		for (j = 5; j < s.len; j++) s.jump[j] = 0x90;
	}
	if (!VirtualProtect(g_page, 4096, PAGE_EXECUTE_READ, &old)) {
		VirtualFree(g_page, 0, MEM_RELEASE); g_page = NULL;
		refuse(why, cap, "could not make the stubs executable (%lu)", GetLastError());
		return false;
	}
	FlushInstructionCache(GetCurrentProcess(), g_page, 4096);
	for (done = 0; done < n; done++) {
		if (!write_code(g_hook[done].site, g_hook[done].jump, g_hook[done].len)) {
			refuse(why, cap, "hook %s: could not write the jump (%lu); %u earlier hook(s) put back", h[done].name, GetLastError(), done);
			while (done--) write_code(g_hook[done].site, g_hook[done].stock, g_hook[done].len);
			VirtualFree(g_page, 0, MEM_RELEASE); g_page = NULL;
			return false;
		}
	}
	g_nhooks = n;
	return true;
}

bool loadprobe_holds(char *why, unsigned cap)
{
	unsigned i;
	if (why && cap) why[0] = 0;
	if (!g_nhooks) { refuse(why, cap, "the probe is not installed"); return false; }
	__try {
		for (i = 0; i < g_nhooks; i++) {
			if (memcmp(g_hook[i].site, g_hook[i].jump, g_hook[i].len)) { refuse(why, cap, "hook %u no longer holds Memoryz's jump: something else has written it", i); return false; }
			if (memcmp(g_hook[i].stub, g_hook[i].stubCopy, g_hook[i].stubLen)) { refuse(why, cap, "the stub of hook %u has changed", i); return false; }
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { refuse(why, cap, "a site or a stub cannot be read"); return false; }
	return true;
}

unsigned loadprobe_remove(void)
{
	unsigned i, restored = 0;
	for (i = 0; i < g_nhooks; i++) {
		bool ours = false;
		__try { ours = memcmp(g_hook[i].site, g_hook[i].jump, g_hook[i].len) == 0; }
		__except (EXCEPTION_EXECUTE_HANDLER) { ours = false; }
		if (ours && write_code(g_hook[i].site, g_hook[i].stock, g_hook[i].len)) restored++;
	}
	if (restored == g_nhooks && g_page) { VirtualFree(g_page, 0, MEM_RELEASE); g_page = NULL; }
	g_nhooks = 0;
	return restored;
}

static int  d8(const unsigned char *p, unsigned i)  { return (signed char)p[i]; }
static int  d32(const unsigned char *p, unsigned i) { int v; memcpy(&v, p + i, 4); return v; }
static unsigned u32(const unsigned char *p, unsigned i) { unsigned v; memcpy(&v, p + i, 4); return v; }
static bool shape(const unsigned char *p, unsigned at, const unsigned char *want, unsigned n) { return memcmp(p + at, want, n) == 0; }

#define NEED(ok, what) do { if (!(ok)) { refuse(why, cap, "the pinned code is not what the probe reads its offsets from: %s", what); return false; } } while (0)

bool loadprobe_derive(const LoadProbePins &p, LoadProbeEnv *e, char *why, unsigned cap)
{
	static const unsigned char hookA[] = { 0x8B, 0x4D };
	static const unsigned char hookA2[] = { 0x66, 0x8B, 0x91 };
	static const unsigned char okSt[] = { 0x88, 0x45 };
	static const unsigned char wordSt[] = { 0x66, 0x89, 0x55 };
	static const unsigned char sumSt[] = { 0x66, 0x89, 0x8D };
	static const unsigned char nameLd[] = { 0x8B, 0x55 };
	static const unsigned char leaEdx[] = { 0x8D, 0x55 };
	static const unsigned char leaEax[] = { 0x8D, 0x45 };
	static const unsigned char movEcxAbs[] = { 0x8B, 0x0D };
	static const unsigned char imulEax[] = { 0x69, 0xC0 };
	static const unsigned char leaGuid[] = { 0x8D, 0x94, 0x01 };
	static const unsigned char imulEdx[] = { 0x69, 0xD2 };
	static const unsigned char movEaxAbs[] = { 0xA1 };
	static const unsigned char leaName[] = { 0x8D, 0x4C, 0x10 };
	static const unsigned char shl4[] = { 0xC1, 0xE0 };
	static const unsigned char petzPtr[] = { 0x8B, 0x54, 0x01 };
	static const unsigned char ssvAl[] = { 0x33, 0xC0, 0x8A, 0x42 };
	static const unsigned char depAl[] = { 0x8A, 0x80 };
	unsigned stride2;
	memset(e, 0, sizeof(*e));
	NEED(shape(p.hookA, 0, hookA, 2) && shape(p.hookA, 3, hookA2, 3), "LoadAPet's read of the LoadInfo and its header word");
	e->apInfoArg = d8(p.hookA, 2); e->liHdrWord = u32(p.hookA, 6);
	NEED(shape(p.infoBefore, 39, okSt, 2), "the store of the LoadInfo stream's good flag");
	e->apOk = d8(p.infoBefore, 41);
	NEED(shape(p.infoAfter, 0, wordSt, 3), "the store of the header word read from the file");
	e->apStored = d8(p.infoAfter, 3);
	NEED(shape(p.hdrBefore, 19, sumSt, 3), "the store of the re-streamed header sum");
	e->apHdrSum = d32(p.hdrBefore, 22);
	NEED(shape(p.bodyBefore, 19, sumSt, 3), "the store of the re-streamed body sum");
	e->apBodySum = d32(p.bodyBefore, 22);
	NEED(shape(p.nameArg, 0, nameLd, 2), "the file name argument");
	e->anName = d8(p.nameArg, 2);
	NEED(shape(p.loadedBefore, 0, leaEdx, 2) && shape(p.loadedBefore, 4, leaEax, 2), "the two bool& LoadAPet is given");
	e->anMissing = d8(p.loadedBefore, 2); e->anStackByte = d8(p.loadedBefore, 6);
	NEED(shape(p.listCount, 0, movEcxAbs, 2), "the load of the adopted list's count");
	e->listCountAt = u32(p.listCount, 2);
	NEED(shape(p.listData, 0, imulEax, 2) && shape(p.listData, 6, movEcxAbs, 2) && shape(p.listData, 12, leaGuid, 3), "the adopted list's entry size, data pointer and GUID");
	e->liStride = u32(p.listData, 2); e->listDataAt = u32(p.listData, 8); e->liGuid = u32(p.listData, 15);
	NEED(shape(p.nameOff, 3, imulEdx, 2) && shape(p.nameOff, 9, movEaxAbs, 1) && shape(p.nameOff, 14, leaName, 3), "the adopted list's name offset");
	NEED(u32(p.nameOff, 5) == e->liStride && u32(p.nameOff, 10) == e->listDataAt, "the name code and the GUID code disagree about the list");
	e->liName = (unsigned)d8(p.nameOff, 17);
	e->liId = 0;
	NEED(shape(p.petzVec, 0, shl4, 2) && shape(p.petzVec, 3, movEcxAbs, 2) && shape(p.petzVec, 9, petzPtr, 3), "the adopted PetzInfo vector's entry");
	stride2 = p.petzVec[2];
	NEED(stride2 < 8, "the PetzInfo vector's shift");
	e->petzStride = 1u << stride2; e->petzDataAt = u32(p.petzVec, 5); e->petzPtrOff = (unsigned)d8(p.petzVec, 12);
	NEED(shape(p.ssvRef, 0, movEcxAbs, 2), "the load of g_SSvGlobals");
	e->ssvAt = u32(p.ssvRef, 2);
	NEED(shape(p.openAfter, 0, ssvAl, 4), "the read of g_SSvGlobals' quiet byte");
	e->ssvQuietOff = (unsigned)d8(p.openAfter, 4);
	NEED(shape(p.dependent, 10, depAl, 2), "PetzInfo::GetIsDependent");
	e->petzDependentOff = u32(p.dependent, 12);
	NEED(e->apInfoArg > 0 && e->apOk < 0 && e->apStored < 0 && e->apHdrSum < -0x100 && e->apBodySum < -0x100 && e->anName > 0 && e->anMissing < 0 && e->anStackByte < 0, "a frame offset on the wrong side of ebp");
	NEED(e->liStride >= 0x400 && e->liStride < 0x2000 && e->liGuid + 16 <= e->liStride && e->liHdrWord + 2 <= e->liStride && e->liName < e->liStride, "a LoadInfo field outside its entry");
	return true;
}

void loadprobe_env(const LoadProbeEnv &env) { g_env = env; g_haveEnv = true; memset(&g_st, 0, sizeof(g_st)); g_capSaid = false; }
void loadprobe_stats(LoadProbeStats *out) { *out = g_st; }

static bool rd(unsigned addr, void *out, unsigned n)
{
	__try { memcpy(out, (const void *)(UINT_PTR)addr, n); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void rdstr(unsigned addr, char *out, unsigned cap)
{
	unsigned i = 0; unsigned char c;
	if (cap == 0) return;
	while (i + 1 < cap) {
		if (!rd(addr + i, &c, 1)) { out[i++] = '?'; break; }
		if (c == 0) break;
		out[i++] = (c >= 32 && c < 127) ? (char)c : '?';
	}
	out[i] = 0;
}

static void hexguid(unsigned addr, char *out  )
{
	unsigned char b[16]; unsigned i;
	if (!rd(addr, b, 16)) { strcpy(out, "(unreadable)"); return; }
	for (i = 0; i < 16; i++) _snprintf(out + 2 * i, 3, "%02x", b[i]);
	out[32] = 0;
}

static bool room(void)
{
	if (!g_haveEnv || !g_env.log) return false;
	if (g_st.lines >= g_env.maxLines) {
		if (!g_capSaid) { g_capSaid = true; g_env.log("load probe: %u lines written; the rest of this session's loader events are counted, not logged", g_st.lines); }
		return false;
	}
	g_st.lines++;
	return true;
}

static bool loadinfo(unsigned ebp, unsigned *li, int *id, char *name, unsigned cap, char *guid)
{
	short sid;
	if (!rd(ebp + g_env.apInfoArg, li, 4) || !*li) return false;
	if (!rd(*li + g_env.liId, &sid, 2)) return false;
	*id = sid;
	rdstr(*li + g_env.liName, name, cap);
	hexguid(*li + g_env.liGuid, guid);
	return true;
}

void __cdecl loadprobe_ev_info(unsigned ebp, unsigned eax)
{
	unsigned li; int id; char name[80], guid[33]; unsigned char ok; unsigned short word;
	(void)eax;
	g_st.infoReads++;
	if (!loadinfo(ebp, &li, &id, name, sizeof(name), guid) || !rd(ebp + g_env.apOk, &ok, 1) || !rd(li + g_env.liHdrWord, &word, 2)) { g_st.faults++; return; }
	if (!ok) g_st.infoBad++;
	if (room()) g_env.log("load probe: LoadAPet reads \"%s\" (id %d, guid %s): the LoadInfo stream was %s; the header word in the file is %04X", name, id, guid, ok ? "good" : "BAD", word);
}

static void sumline(unsigned ebp, const char *what, int off, unsigned *checks, unsigned *bad)
{
	unsigned li; int id; char name[80], guid[33]; unsigned char ok; unsigned short stored, got; unsigned diff;
	if (!loadinfo(ebp, &li, &id, name, sizeof(name), guid) || !rd(ebp + g_env.apOk, &ok, 1)
	    || !rd(ebp + g_env.apStored, &stored, 2) || !rd(ebp + off, &got, 2)) { g_st.faults++; return; }
	(*checks)++;
	if (stored != got) (*bad)++;
	diff = (unsigned)((got - stored) & 0xFFFF);
	if (room()) {
		if (stored == got) g_env.log("load probe: \"%s\" %s sum: file %04X, re-streamed %04X -> equal (result byte %02X)", name, what, stored, got, ok);
		else g_env.log("load probe: \"%s\" %s sum: file %04X, re-streamed %04X -> MISMATCH, the re-stream is %u (%+d) off (result byte %02X)",
		               name, what, stored, got, diff, diff > 32768 ? (int)diff - 65536 : (int)diff, ok);
	}
}

void __cdecl loadprobe_ev_header(unsigned ebp, unsigned eax) { (void)eax; sumline(ebp, "header", g_env.apHdrSum, &g_st.hdrChecks, &g_st.hdrMismatch); }
void __cdecl loadprobe_ev_body(unsigned ebp, unsigned eax)   { (void)eax; sumline(ebp, "body",   g_env.apBodySum, &g_st.bodyChecks, &g_st.bodyMismatch); }

void __cdecl loadprobe_ev_stream(unsigned ebp, unsigned eax)
{
	unsigned li; int id; char name[80], guid[33]; unsigned char ok;
	(void)eax;
	if (!loadinfo(ebp, &li, &id, name, sizeof(name), guid) || !rd(ebp + g_env.apOk, &ok, 1)) { g_st.faults++; return; }
	if (!ok) g_st.streamBad++;
	if (room()) g_env.log("load probe: \"%s\" the pet's StreamIn left a %s stream%s", name, ok ? "good" : "BAD", ok ? "" : " (the sums are not checked and the load fails)");
}

static unsigned char ssv_byte(void)
{
	unsigned p = 0; unsigned char b = 0xEE;
	if (!rd(g_env.ssvAt, &p, 4) || !p || !rd(p + g_env.ssvQuietOff, &b, 1)) return 0xEE;
	return b;
}

void __cdecl loadprobe_ev_loaded(unsigned ebp, unsigned eax)
{
	unsigned np = 0; char name[160]; unsigned char missing, stackb, ssv; bool good = (eax & 0xFF) != 0;
	if (!rd(ebp + g_env.anName, &np, 4) || !np || !rd(ebp + g_env.anMissing, &missing, 1) || !rd(ebp + g_env.anStackByte, &stackb, 1)) { g_st.faults++; return; }
	rdstr(np, name, sizeof(name));
	ssv = ssv_byte();
	if (good) g_st.loaded++; else g_st.failed++;
	if (room()) {
		if (good) g_env.log("load probe: LoadAnAdoptedPet(\"%s\") succeeded", name);
		else g_env.log("load probe: LoadAnAdoptedPet(\"%s\") FAILED (missing-breed flag %u; the box's uninitialised byte %02X; g_SSvGlobals+10h = %02X): %s", name, missing, stackb, ssv,
		               missing ? "the file goes to Petz Missing Breedz" : (ssv == 0 && stackb == 0) ? "the Error Loading box shows" : "no box shows, the file is skipped silently");
	}
}

void __cdecl loadprobe_ev_openfail(unsigned ebp, unsigned eax)
{
	unsigned np = 0; char name[160];
	(void)eax;
	if (!rd(ebp + g_env.anName, &np, 4) || !np) { g_st.faults++; return; }
	rdstr(np, name, sizeof(name));
	g_st.openFailed++;
	if (room()) g_env.log("load probe: LoadAnAdoptedPet(\"%s\"): the file DID NOT OPEN (g_SSvGlobals+10h = %02X)", name, ssv_byte());
}

int loadprobe_list(void)
{
	unsigned data = 0, count = 0, petz = 0, i;
	if (!g_haveEnv || !g_env.log) return -1;
	if (!rd(g_env.listDataAt, &data, 4) || !rd(g_env.listCountAt, &count, 4) || !data) { g_env.log("load probe: the adopted-pet list could not be read"); return -1; }
	if (count > 64) { g_env.log("load probe: the adopted-pet list says %u entries; not read", count); return -1; }
	rd(g_env.petzDataAt, &petz, 4);
	g_env.log("load probe: the adopted-pet list holds %u entries", count);
	for (i = 0; i < count; i++) {
		unsigned li = data + i * g_env.liStride, pz = 0; short id = 0; char name[80], guid[33]; unsigned char dep = 0xEE;
		if (!rd(li + g_env.liId, &id, 2)) { g_env.log("  #%u: unreadable", i); continue; }
		rdstr(li + g_env.liName, name, sizeof(name));
		hexguid(li + g_env.liGuid, guid);
		if (petz && rd(petz + i * g_env.petzStride + g_env.petzPtrOff, &pz, 4) && pz) rd(pz + g_env.petzDependentOff, &dep, 1);
		g_env.log("  #%u id %d \"%s\" guid %s PetzInfo %08X dependent-byte %02X", i, id, name, guid, pz, dep);
	}
	return (int)count;
}
