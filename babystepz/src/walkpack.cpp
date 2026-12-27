#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "walkpack.h"

typedef void          (__fastcall *FnPush)(void *self, void *edx, int id);
typedef unsigned char (__fastcall *FnLoad)(void *self, void *edx, const char *path, unsigned char loadFrames, const void *libs);
typedef int           (__fastcall *FnStage)(void *self, void *edx, int skill);
typedef void          (__fastcall *FnStop)(void *self, void *edx);
typedef const int *   (__fastcall *FnRect)(void *self, void *edx);
typedef int           (__fastcall *FnAim)(void *self, void *edx, void *a, void *b);
typedef void          (__cdecl    *FnQueue)(void *self, ...);
typedef unsigned char (__fastcall *FnKeep)(void *self, void *edx);

static WalkPackEnv    g_env;
static void          *g_orig = NULL;
static void          *g_origKeep = NULL;
static SlotPatch      g_patch[2];
static unsigned       g_nPatch = 0;
static bool           g_installed = false;
static bool           g_keepOn = false;
static bool           g_mainOn = false;
static WalkMainPack   g_pack;
static WalkPackStats  g_st;
static unsigned       g_nScripts = 0;
static unsigned       g_nWalk = 0;
static unsigned       g_nTurn = 0;
static bool           g_turnOn = false;
static bool           g_steerOn = false;
static bool           g_crawlOn = false;
static void *volatile g_callerEbp = NULL;
static char           g_scpPath[MAX_PATH];

#define WP_BABIES  16u

struct WpBaby {
	const void   *self;
	unsigned char guid[16];
	bool          used, loaded, failed;
	unsigned      loadedTimes, next;
	bool          haveSpin;
	unsigned      lastSpinMs, chain;
	bool          pend, pendPos, pendTgt;
	unsigned      pendMs;
	int           pendHeading, pendAim, pendDiff, pendSub, pendReach, pendX, pendY, pendSpin, pendScript, pendTwin, pendChain;
	int           pendTx, pendTy;
	int           pendKind;
	bool          resting;
	unsigned      restUntil;
	bool          haveLast, standing, kept;
	int           lastId;
	unsigned      keptMs;
	WalkMainHeld  held;
	bool          inMain, notNowSaid;
	unsigned      puts;
};
static WpBaby g_baby[WP_BABIES];

#define WP_CENSUS  40u
struct WpCen { int id; const void *ra; int holding; unsigned n; };
static WpCen    g_cen[WP_CENSUS];
static unsigned g_cenUsed, g_cenLost;

static void fault(void)
{
	if (g_st.faults++ == 0 && g_env.log)
		g_env.log("walk pack: a read faulted (first time; counted from here on); the game's own PushScript still ran");
}

static void say(const char *fmt, ...)
{
	char line[600]; va_list ap; int n;
	if (!g_env.log) return;
	va_start(ap, fmt); n = _vsnprintf(line, sizeof(line) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(line) - 1;
	line[n] = 0;
	g_env.log("%s", line);
}

static void hexbytes(const unsigned char *b, unsigned n, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; unsigned i, o = 0;
	for (i = 0; i < n && o + 3 < cap; i++) { out[o++] = D[b[i] >> 4]; out[o++] = D[b[i] & 15]; }
	out[o] = 0;
}

static int rd_int(const void *base, unsigned off) { return *(const int *)((const char *)base + off); }

static int wrap256(int d) { return ((d + 128) & 255) - 128; }
static int iabs(int v) { return v < 0 ? -v : v; }

static WalkPackGet g_get;
void walkpack_set_source(WalkPackGet get) { g_get = get; }
static const char *base_name(const char *p)
{
	const char *s = p, *q;
	for (q = p; *q; q++) if (*q == '\\' || *q == '/') s = q + 1;
	return s;
}

static bool slurp(const char *path, unsigned char *buf, unsigned cap, unsigned *got)
{
	if (g_get) {
		const unsigned char *d = NULL; unsigned n = 0;
		if (!g_get(base_name(path), &d, &n) || !d) return false;
		if (n > cap) n = cap;
		memcpy(buf, d, n); *got = n;
		return true;
	}
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD n = 0; BOOL ok;
	if (h == INVALID_HANDLE_VALUE) return false;
	ok = ReadFile(h, buf, cap, &n, NULL);
	CloseHandle(h);
	if (!ok) return false;
	*got = n;
	return true;
}

static bool file_size(const char *path, unsigned *size)
{
	WIN32_FILE_ATTRIBUTE_DATA d;
	if (g_get) {
		const unsigned char *p = NULL; unsigned n = 0;
		if (!g_get(base_name(path), &p, &n) || !p) return false;
		*size = n;
		return true;
	}
	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.nFileSizeHigh) return false;
	*size = d.nFileSizeLow;
	return true;
}

bool walkpack_check_files(const char *packBase, const unsigned char *magic, unsigned magicLen, unsigned *nScripts, char *why, unsigned cap)
{
	static unsigned char scp[8192], bhd[0x400]; char path[MAX_PATH]; unsigned got = 0, sz = 0, i, nch, n;
	#define REFUSE(...) do { if (why && cap) _snprintf(why, cap, __VA_ARGS__); if (why && cap) why[cap - 1] = 0; return false; } while (0)
	if (why && cap) why[0] = 0;
	if (!packBase || !magic || !magicLen) REFUSE("no pack path or no SCP magic");
	_snprintf(path, sizeof(path) - 1, "%s.scp", packBase); path[sizeof(path) - 1] = 0;
	if (!file_size(path, &sz)) REFUSE("%s is missing (tools\\gen_walkpack.py makes the pack and build.ps1 embeds it in the toy)", path);
	if (sz > sizeof(scp) || !slurp(path, scp, sizeof(scp), &got) || got != sz) REFUSE("%s cannot be read (%u bytes)", path, sz);
	if (got < magicLen * 2 + 20 || memcmp(scp, magic, magicLen)) REFUSE("%s does not start with the SCP magic", path);
	if (memcmp(scp + got - magicLen, magic, magicLen)) REFUSE("%s does not end with the SCP magic", path);
	n = *(const unsigned *)(scp + magicLen + 16);
	if (n < 1 || n > 16) REFUSE("%s holds %u scripts; expected 1 to 16", path, n);
	_snprintf(path, sizeof(path) - 1, "%s.bhd", packBase); path[sizeof(path) - 1] = 0;
	if (!file_size(path, &sz)) REFUSE("%s is missing", path);
	if (sz < 0x1B8 || !slurp(path, bhd, sizeof(bhd), &got) || got < 0x1B8) REFUSE("%s is too short or cannot be read", path);
	nch = *(const unsigned short *)(bhd + 0x1B6);
	if (nch < 1 || nch >= 500) REFUSE("%s names %u frame groups; expected 1 to 499", path, nch);
	for (i = 0; i < nch; i++) {
		_snprintf(path, sizeof(path) - 1, "%s%u.bdt", packBase, i); path[sizeof(path) - 1] = 0;
		if (!file_size(path, &sz)) REFUSE("%s is missing", path);
		if (sz < 47 || !slurp(path, scp, 8, &got) || got < 4 || *(const unsigned *)scp != sz) REFUSE("%s does not start with its own size", path);
	}
	if (nScripts) *nScripts = n;
	#undef REFUSE
	return true;
}

#define WP_TOK_START   0x40000000u
#define WP_TOK_END     0x40000066u
#define WP_TOK_ENABLE  0x4000000Fu
#define WP_TOK_DISABLE 0x4000000Bu
#define WP_TOK_RATE    0x4000003Cu
#define WP_TOK_AIM     0x4000003Du
#define WP_TURN_HEAD   7u
#define WP_TURN_TAIL   3u

static unsigned w32(const unsigned char *b, unsigned byteOff) { unsigned v; memcpy(&v, b + byteOff, 4); return v; }

bool walkpack_scan_scripts(const char *packBase, const unsigned char *magic, unsigned magicLen, int firstId, unsigned n,
                           WalkPackLayout *out, char *why, unsigned cap)
{
	static unsigned char scp[8192]; char path[MAX_PATH]; unsigned got = 0, recs, dszAt, dsz, dataAt, i, k, nTurnLike = 0, off[16], len[16]; bool isTurn[16];
	#define REFUSE(...) do { if (why && cap) _snprintf(why, cap, __VA_ARGS__); if (why && cap) why[cap - 1] = 0; return false; } while (0)
	#define NOTE(...) do { _snprintf(out->turnNote, sizeof(out->turnNote) - 1, __VA_ARGS__); out->turnNote[sizeof(out->turnNote) - 1] = 0; } while (0)
	if (why && cap) why[0] = 0;
	if (!out || !packBase || !magic || !magicLen || n < 1 || n > 16) REFUSE("walkpack_scan_scripts: no pack, or %u scripts (1 to 16)", n);
	memset(out, 0, sizeof(*out));
	_snprintf(path, sizeof(path) - 1, "%s.scp", packBase); path[sizeof(path) - 1] = 0;
	if (!slurp(path, scp, sizeof(scp), &got)) REFUSE("%s cannot be read", path);
	recs = magicLen + 20;
	dszAt = recs + 32 * n;
	if (got < dszAt + 4 + magicLen) REFUSE("%s is too short to hold its %u script records", path, n);
	dsz = w32(scp, dszAt); dataAt = dszAt + 4;
	if (dsz > (got - dataAt - magicLen) / 4) REFUSE("%s: its script data is %u words but only %u fit before the closing magic", path, dsz, (got - dataAt - magicLen) / 4);
	for (i = 0; i < n; i++) {
		unsigned rec = recs + 32 * i, o = w32(scp, rec + 28), l;
		if ((int)w32(scp, rec) != firstId + (int)i) REFUSE("%s: script record %u has id %d, expected %d (the hook plays script %d + the record's place)", path, i, (int)w32(scp, rec), firstId + (int)i, firstId);
		if (o >= dsz) REFUSE("%s: script %d starts at word %u, past its %u words of data", path, firstId + (int)i, o, dsz);
		l = w32(scp, dataAt + 4 * o);
		if (l < 3 || l > dsz - o) REFUSE("%s: script %d claims %u words with %u left", path, firstId + (int)i, l, dsz - o);
		if (w32(scp, dataAt + 4 * (o + 1)) != WP_TOK_START || w32(scp, dataAt + 4 * (o + l - 1)) != WP_TOK_END) REFUSE("%s: script %d is not [len][START]...[END]", path, firstId + (int)i);
		off[i] = o; len[i] = l;
		isTurn[i] = l >= WP_TURN_HEAD + WP_TURN_TAIL + 1 && w32(scp, dataAt + 4 * (o + 2)) == WP_TOK_ENABLE && w32(scp, dataAt + 4 * (o + 3)) == 0 &&
		            w32(scp, dataAt + 4 * (o + 4)) == WP_TOK_RATE && w32(scp, dataAt + 4 * (o + 5)) == 0;
		if (isTurn[i]) nTurnLike++;
	}
	for (i = 0; i < n && !isTurn[i]; i++) {}
	out->nWalk = i;
	if (out->nWalk < 1) REFUSE("%s: the first script is a turn script; the pack holds no walk cycle", path);
	for (k = i; k < n; k++) if (!isTurn[k]) REFUSE("%s: script %d is a walk cycle after a turn script; the pack must be [walks][turns]", path, firstId + (int)k);
	if (nTurnLike == 0) { NOTE("the pack holds no turn scripts (a pack from the animator importer, or an older pack)"); return true; }
	if (nTurnLike != out->nWalk) { NOTE("the pack holds %u walk cycles and %u turn scripts, and turning needs one twin for each walk cycle", out->nWalk, nTurnLike); return true; }
	for (k = 0; k < out->nWalk; k++) {
		unsigned w = off[k], t = off[out->nWalk + k], j, core = len[k] - 3;
		int id = firstId + (int)(out->nWalk + k);
		if (len[out->nWalk + k] != WP_TURN_HEAD + core + WP_TURN_TAIL) { NOTE("turn script %d is not walk script %d's frames and cues with the heading controller round them (its length differs)", id, firstId + (int)k); return true; }
		for (j = 0; j < core; j++)
			if (w32(scp, dataAt + 4 * (w + 2 + j)) != w32(scp, dataAt + 4 * (t + WP_TURN_HEAD + j))) { NOTE("turn script %d does not play walk script %d's frames and cues in the same order", id, firstId + (int)k); return true; }
		if (w32(scp, dataAt + 4 * (t + WP_TURN_HEAD + core)) != WP_TOK_DISABLE || w32(scp, dataAt + 4 * (t + WP_TURN_HEAD + core + 1)) != 0) { NOTE("turn script %d does not switch the heading controller off at its end", id); return true; }
		if (w32(scp, dataAt + 4 * (t + 6)) == 0 || w32(scp, dataAt + 4 * (t + 6)) > 100000u) { NOTE("turn script %d sets a top turning speed of %u", id, w32(scp, dataAt + 4 * (t + 6))); return true; }
	}
	out->nTurn = out->nWalk;
	#undef NOTE
	#undef REFUSE
	return true;
}

static WpBaby *baby_for(const void *self, const unsigned char *guid)
{
	unsigned i, free_ = WP_BABIES;
	for (i = 0; i < WP_BABIES; i++) {
		if (g_baby[i].used && g_baby[i].self == self) {
			if (!memcmp(g_baby[i].guid, guid, 16)) return &g_baby[i];
			g_baby[i].used = false;
		}
		if (!g_baby[i].used && free_ == WP_BABIES) free_ = i;
	}
	if (free_ == WP_BABIES) return NULL;
	memset(&g_baby[free_], 0, sizeof(g_baby[free_]));
	g_baby[free_].used = true; g_baby[free_].self = self; memcpy(g_baby[free_].guid, guid, 16);
	g_st.babies++;
	return &g_baby[free_];
}

static int pack_id(const WpBaby *b, unsigned k) { return g_mainOn ? b->held.base + (int)k : g_env.firstId + (int)k; }
static bool is_pack_id(const WpBaby *b, int id)
{
	int first;
	if (g_mainOn && !b->inMain) return false;
	first = g_mainOn ? b->held.base : g_env.firstId;
	return id >= first && id < first + (int)g_nScripts;
}

static void held(const void *self, int *count, int *has)
{
	*count = rd_int(self, g_env.offDlCount);
	*has   = rd_int(self, g_env.offHasDl);
}

static bool load_pack(void *self, char *why, unsigned cap)
{
	unsigned long code = 0; bool threw = false; unsigned char ret = 0; int cnt = 0, has = 0;
	__try { ret = ((FnLoad)g_env.loadFn)(self, 0, g_scpPath, 1, g_env.libs); }
	__except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { threw = true; }
	if (threw) { _snprintf(why, cap, "the loader raised 0x%08lX (a C++ exception is 0xE06D7363)", code); why[cap - 1] = 0; return false; }
	__try { held(self, &cnt, &has); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault(); _snprintf(why, cap, "her downloaded-script count could not be read"); why[cap - 1] = 0; return false; }
	if (has <= 0 || cnt != (int)g_nScripts) {
		_snprintf(why, cap, "the loader returned %u but she holds %d script(s) (has=%d); expected %u", (unsigned)ret, cnt, has, g_nScripts);
		why[cap - 1] = 0;
		return false;
	}
	return true;
}

enum Prep { PREP_OK, PREP_OFF, PREP_BELOW, PREP_FAILED };

static Prep main_ensure(void *self, WpBaby *b, const char *guid, int stage, const char *who)
{
	char why[320]; WalkMainState s; WalkMainPut r; bool again;
	s = walkmain_check(g_env.mainEnv, self, g_pack, b->held);
	if (s == WM_WHOLE) { b->inMain = true; b->notNowSaid = false; return PREP_OK; }
	if (s == WM_DISTURBED) {
		b->inMain = false; g_st.mainNotNow++;
		if (!b->notNowSaid) {
			b->notNowSaid = true;
			say("walk pack: baby %s: her records at ids %d..%d are not the walk's just now (a toy's downloaded scripts at those ids?); her walk is passed on as the crawl until they are the walk's again (%s)",
			    guid, b->held.base, b->held.base + (int)g_nScripts - 1, who);
		}
		return PREP_FAILED;
	}
	again = b->puts > 0;
	g_st.mainPuts++; if (again) g_st.mainAgain++;
	r = walkmain_put(g_env.mainEnv, self, g_pack, &b->held, why, sizeof(why));
	if (r == WMP_NOT_NOW) {
		b->inMain = false; g_st.mainNotNow++;
		if (!b->notNowSaid) { b->notNowSaid = true; say("walk pack: baby %s: %s (%s)", guid, why, who); }
		return PREP_FAILED;
	}
	if (r != WMP_OK) {
		b->failed = true; b->inMain = false; g_st.mainRefused++;
		say("walk pack: baby %s: putting the walk in her main set was REFUSED, she is left crawling for the life of her sprite (%s): %s", guid, who, why);
		return PREP_FAILED;
	}
	b->inMain = true; b->notNowSaid = false; b->puts++; g_st.mainOk++;
	if (stage >= 0)
		say("walk pack: baby %s at stage %d: %s the walk's %u scripts are in her own main set as ids %d..%d and its frames in her frame database's breed-frames slot (%s); no downloaded script is held for it",
		    guid, stage, again ? "her scripts had been loaded again (or her frames were gone): put in again;" : "first time:", g_nScripts, b->held.base, b->held.base + (int)g_nScripts - 1, who);
	else
		say("walk pack: baby %s: %s the walk's %u scripts are in her own main set as ids %d..%d and its frames in her frame database's breed-frames slot (%s); no downloaded script is held for it",
		    guid, again ? "her scripts had been loaded again (or her frames were gone): put in again;" : "first time:", g_nScripts, b->held.base, b->held.base + (int)g_nScripts - 1, who);
	return PREP_OK;
}

static Prep prepare(void *self, WpBaby **out, int *stageOut, char *guid  )
{
	int stage, cnt, has; WpBaby *b; char why[300]; bool ours;
	if (g_env.allowed) {
		bool ok = false;
		__try { ok = g_env.allowed(); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
		if (!ok) return PREP_OFF;
	}

	stage = ((FnStage)(*(void ***)self)[g_env.slotStage])(self, 0, g_env.skill);
	if (stage < g_env.stage) return PREP_BELOW;

	b = baby_for(self, (const unsigned char *)self + g_env.offGuid);
	if (!b) return PREP_FAILED;
	if (b->failed) return PREP_FAILED;
	hexbytes((const unsigned char *)self + g_env.offGuid, 16, guid, 40);

	if (g_mainOn) {
		Prep m = main_ensure(self, b, guid, stage, "her walk");
		if (m != PREP_OK) return m;
		*out = b; *stageOut = stage;
		return PREP_OK;
	}

	held(self, &cnt, &has);
	ours = b->loaded && has > 0 && cnt == (int)g_nScripts;
	if (has > 0 && !ours) {
		b->failed = true; g_st.foreign++;
		say("walk pack: baby %s already holds %d downloaded script(s) that are not this pack as it loaded them; left crawling, nothing unloaded", guid, cnt);
		return PREP_FAILED;
	}
	if (!ours) {
		bool again = b->loaded;
		g_st.loads++; if (again) g_st.reloads++;
		if (!load_pack(self, why, 300)) {
			b->failed = true; g_st.loadsFailed++;
			say("walk pack: baby %s: the load FAILED, she is left crawling: %s", guid, why);
			return PREP_FAILED;
		}
		b->loaded = true; b->loadedTimes++; g_st.loadsOk++;
		say("walk pack: baby %s at stage %d: %s %u scripts (ids %d..%d) loaded with the engine's own loader from %s",
		    guid, stage, again ? (g_keepOn ? "her pack was gone with the keep on (her sprite was made anew, or something other than the goal manager unloaded it);"
		                                   : "her pack was gone (the goal manager's unload: walk_pack_keep is off; or her sprite was made anew);")
		                       : "first walk;", g_nScripts, g_env.firstId, g_env.firstId + (int)g_nScripts - 1, g_scpPath);
	}
	*out = b; *stageOut = stage;
	return PREP_OK;
}

static void open_episode(void *self, WpBaby *b, int spinId, int script, int twin);
static bool rect_centre_quiet(void *spr, int *x, int *y);
static unsigned clock_ms(void);
#define WP_DIST_SANE  100000
#define WP_KEEP_SPIN_MS   2000u
#define WP_CRAWL_LOG_FULL 60u

static void steer_fault(void)
{
	unsigned cap = g_env.steerFaultMax ? g_env.steerFaultMax : 3u;
	g_st.steerFaults++;
	if (g_steerOn && g_st.steerFaults >= cap) {
		g_steerOn = false;
		say("walk pack: steering switched itself OFF after %u fault(s) in reading Execute's frame, asking for the bearing or queueing the aim; walking and turning go on as before", g_st.steerFaults);
	}
}

static int steer(void *self, WpBaby *b, const unsigned char *frame, int id, unsigned k, const char *guid, int stage)
{
	int aim = 0, heading = 0, diff = 0, sub = 0, walkScript = pack_id(b, k), twin = pack_id(b, g_nWalk + k);
	const void *tgtSprite = NULL;
	__try {
		const void *me = *(void *const *)(frame - g_env.offFrameSelf), *target;
		if (me != self) { g_st.steerNoFrame++; return walkScript; }
		target = *(void *const *)(frame - g_env.offFrameTarget);
		if (!target) { g_st.steerNoTarget++; return walkScript; }
		tgtSprite = target;
		if (g_env.offSubstate && g_env.steerSkipSub) {
			sub = rd_int(self, g_env.offSubstate);
			if (sub == (int)g_env.steerSkipSub) { g_st.steerSkipSub++; return walkScript; }
		}
		if (g_env.steerNearPct && g_env.offFrameDist && g_env.offReach) {
			int dist = *(const int *)(frame - g_env.offFrameDist), reach = rd_int(self, g_env.offReach);
			if (dist < 0 || dist > WP_DIST_SANE || reach <= 0 || reach > WP_DIST_SANE) { g_st.steerNoDist++; return walkScript; }
			if ((long long)dist * 100 <= (long long)reach * (long long)g_env.steerNearPct) {
				if (g_st.steerNear++ == 0)
					say("walk pack: first steer skipped inside her reach (baby %s, stage %d): her target is %d from her and her reach R is %d (walk_steer_near=%u%% of R): no bearing is asked and the plain walk plays; the engine's own spin does not turn her there either",
					    guid, stage, dist, reach, g_env.steerNearPct);
				return walkScript;
			}
		}
		if (g_env.steerRestMs && b->resting) {
			if ((int)(clock_ms() - b->restUntil) < 0) { g_st.steerRested++; return walkScript; }
			b->resting = false;
		}
		aim = ((FnAim)(*(void ***)self)[g_env.slotAim])(self, 0, (void *)target, self);
		heading = rd_int(self, g_env.offHeading);
		diff = wrap256(aim - heading);
		g_st.steerWeighed++;
		if (iabs(diff) <= (int)g_env.steerBand) { g_st.steerStraight++; return walkScript; }
		((FnQueue)(*(void ***)self)[g_env.slotQueue])(self, WP_TOK_AIM, 0, aim, WP_TOK_END);
	} __except (EXCEPTION_EXECUTE_HANDLER) { steer_fault(); return walkScript; }
	g_st.steerTurned++;
	if (iabs(diff) > g_st.steerDiffMax) g_st.steerDiffMax = iabs(diff);
	if (g_st.steerTurned == 1)
		say("walk pack: first steered walk (baby %s, stage %d): her heading was %d, her bearing to her target is %d (%d units off, the band is %u); `3D 0 %d` queued and walk script %d played as its turn twin, script %d",
		    guid, stage, heading, aim, diff, g_env.steerBand, aim, walkScript, twin);
	__try {
		open_episode(self, b, id, twin, walkScript);
		b->pendKind = 1; b->pendAim = aim; b->pendDiff = diff; b->pendSub = sub; b->pendChain = 0;
		b->pendTgt = rect_centre_quiet((void *)tgtSprite, &b->pendTx, &b->pendTy);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); b->pend = false; }
	return twin;
}

static void crawl_fault(void)
{
	g_st.crawlFaults++;
	if (g_crawlOn && g_st.crawlFaults >= 3u) {
		g_crawlOn = false;
		say("walk pack: crawl the short rest switched itself OFF after %u fault(s) in reading Execute's frame; a baby who sat down is stood up and walked as before", g_st.crawlFaults);
	}
}

static int crawl_read(void *self, const unsigned char *frame, int *dist, int *reach)
{
	__try {
		if (*(void *const *)(frame - g_env.offFrameSelf) != self) { g_st.crawlNoFrame++; return 1; }
		*dist = *(const int *)(frame - g_env.offFrameDist);
		*reach = rd_int(self, g_env.offReach);
	} __except (EXCEPTION_EXECUTE_HANDLER) { crawl_fault(); return 3; }
	if (*dist < 0 || *dist > WP_DIST_SANE || *reach <= 0 || *reach > WP_DIST_SANE) { g_st.crawlNoDist++; return 2; }
	return 0;
}

static int decide(void *self, int id, const unsigned char *frame)
{
	unsigned f, k, flavor = g_env.nFlavors; int stage = 0; WpBaby *b = NULL; char guid[40]; Prep r;
	for (f = 0; f < g_env.nFlavors; f++) if (g_env.flavors[f] == id) { flavor = f; break; }
	if (flavor == g_env.nFlavors) return id;
	g_st.flavorPushes++;

	r = prepare(self, &b, &stage, guid);
	if (r == PREP_OFF)    { g_st.walkingOff++; return id; }
	if (r == PREP_BELOW)  { g_st.belowStage++; return id; }
	if (r == PREP_FAILED) { g_st.failedPasses++; return id; }

	if (g_crawlOn && frame && b->haveLast && !b->standing) {
		int dist = 0, reach = 0;
		if (crawl_read(self, frame, &dist, &reach) == 0 && (long long)dist * 100 <= (long long)reach * (long long)g_env.crawlNearPct) {
			if (!b->kept) {
				g_st.crawlEpisodes++;
				if (g_st.crawlEpisodes <= WP_CRAWL_LOG_FULL || g_st.crawlEpisodes % 10 == 0)
					say("walk pack: crawl the short rest %u: baby %s, stage %d, had sat down or fallen (her last script was %d, not one of the pack's) and her target is %d from her, her reach R is %d (walk_crawl_near=%u%% of R): Execute's crawl flavor 0x%x is passed on as the stock crawl and she crawls the rest instead of standing up to walk it; she walks again when her target is further than that",
					    g_st.crawlEpisodes, guid, stage, b->lastId, dist, reach, g_env.crawlNearPct, (unsigned)id);
			}
			b->kept = true; b->keptMs = clock_ms();
			g_st.crawlKept++;
			return id;
		}
	}
	b->kept = false;

	((FnStop)(*(void ***)self)[g_env.slotStopLayer])(self, 0);
	g_st.swapped++;
	if (flavor < 8 && g_st.swappedBy[flavor]++ == 0)
		say("walk pack: first swap of flavor 0x%x (baby %s, stage %d): played as script %d", (unsigned)id, guid, stage, pack_id(b, b->next % g_nWalk));
	k = b->next % g_nWalk;
	b->next++;
	if (g_steerOn && frame) return steer(self, b, frame, id, k, guid, stage);
	return pack_id(b, k);
}

#define WP_LEASH_MS_DEFAULT  4000u
#define WP_EPISODE_STALE_MS  6000u

static unsigned clock_ms(void) { return g_env.nowMs ? g_env.nowMs() : (unsigned)GetTickCount(); }

static WpBaby *find_baby(const void *self)
{
	unsigned i;
	for (i = 0; i < WP_BABIES; i++) if (g_baby[i].used && g_baby[i].self == self) return &g_baby[i];
	return NULL;
}

static bool rect_centre(void *self, int *x, int *y)
{
	const int *r = NULL;
	if (!g_env.slotRect || g_env.slotRect >= g_env.nslots) return false;
	__try { r = ((FnRect)(*(void ***)self)[g_env.slotRect])(self, 0); if (r) { *x = (r[0] + r[2]) / 2; *y = (r[1] + r[3]) / 2; } }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault(); return false; }
	return r != NULL;
}

static bool rect_centre_quiet(void *spr, int *x, int *y)
{
	const int *r = NULL; int cx = 0, cy = 0;
	if (!spr || !g_env.slotRect || g_env.slotRect >= g_env.nslots) return false;
	__try { r = ((FnRect)(*(void ***)spr)[g_env.slotRect])(spr, 0); if (r) { cx = (r[0] + r[2]) / 2; cy = (r[1] + r[3]) / 2; } }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	if (!r) return false;
	*x = cx; *y = cy;
	return true;
}

static void open_episode(void *self, WpBaby *b, int spinId, int script, int twin)
{
	b->pendKind = 0; b->pendTgt = false;
	b->pend = true; b->pendMs = clock_ms(); b->pendSpin = spinId; b->pendScript = script; b->pendTwin = twin; b->pendChain = (int)b->chain;
	b->pendHeading = g_env.offHeading ? rd_int(self, g_env.offHeading) : 0;
	b->pendAim     = g_env.offAim     ? rd_int(self, g_env.offAim)     : 0;
	b->pendDiff    = g_env.offDiff    ? rd_int(self, g_env.offDiff)    : 0;
	b->pendSub     = g_env.offSubstate ? rd_int(self, g_env.offSubstate) : 0;
	b->pendReach   = g_env.offReach   ? rd_int(self, g_env.offReach)   : 0;
	b->pendPos     = rect_centre(self, &b->pendX, &b->pendY);
}

static void close_steer(void *self, const void *ra, WpBaby *b, unsigned ms, int h1, int rem, bool pos, int dx, int dy)
{
	const char *kind; unsigned full; char guid[40];
	g_st.steerClosed++;
	if (iabs(rem) <= (int)g_env.steerBand)  { g_st.steerOnBearing++; kind = "within the band: on her bearing"; }
	else if (iabs(rem) < iabs(b->pendDiff)) { g_st.steerNearer++;    kind = "nearer her bearing but still outside the band"; }
	else {
		g_st.steerWorse++; kind = "NOT nearer her bearing";
		if (g_env.steerRestMs) {
			b->resting = true; b->restUntil = clock_ms() + g_env.steerRestMs;
			if (g_st.steerRests++ == 0) {
				char g2[40]; hexbytes((const unsigned char *)self + g_env.offGuid, 16, g2, sizeof(g2));
				say("walk pack: first steer rest (baby %s): her last steer left her no nearer her bearing, so her next steer waits %u ms (walk_steer_rest_ms=%u) and she walks on in the meantime",
				    g2, g_env.steerRestMs, g_env.steerRestMs);
			}
		}
	}
	full = g_env.steerLog ? g_env.steerLog : 60u;
	if (g_st.steerClosed > full && g_st.steerClosed % 10 != 0) return;
	hexbytes((const unsigned char *)self + g_env.offGuid, 16, guid, sizeof(guid));
	if (pos) {
		char where[96]; where[0] = 0;
		if (b->pendTgt && b->pendPos) { _snprintf(where, sizeof(where) - 1, "; steered from (%d, %d) with her target's rect centre at (%d, %d)", b->pendX, b->pendY, b->pendTx, b->pendTy); where[sizeof(where) - 1] = 0; }
		say("walk pack steer %u: baby %s, walk script %d played as its turn twin %d: her heading was %d, her bearing %d (%d units off; sub-state %d); %u ms later at %s she faces %d (off the bearing by %d: %s); her rect centre moved (%d, %d) px%s",
		    g_st.steerClosed, guid, b->pendTwin, b->pendScript, b->pendHeading, b->pendAim, b->pendDiff, b->pendSub, ms,
		    ra == g_env.locoRet ? "Execute's next push" : "the spin state's push", h1, rem, kind, dx, dy, where);
	}
	else
		say("walk pack steer %u: baby %s, walk script %d played as its turn twin %d: her heading was %d, her bearing %d (%d units off; sub-state %d); %u ms later at %s she faces %d (off the bearing by %d: %s); no position",
		    g_st.steerClosed, guid, b->pendTwin, b->pendScript, b->pendHeading, b->pendAim, b->pendDiff, b->pendSub, ms,
		    ra == g_env.locoRet ? "Execute's next push" : "the spin state's push", h1, rem, kind);
}

static void close_episode(void *self, const void *ra)
{
	WpBaby *b = find_baby(self); unsigned ms, full; int h1, rem, x1 = 0, y1 = 0, dx = 0, dy = 0, mv = 0; bool pos = false; const char *kind; char guid[40];
	if (!b || !b->pend) return;
	b->pend = false;
	ms = (unsigned)(clock_ms() - b->pendMs);
	if (ms > WP_EPISODE_STALE_MS) { if (b->pendKind == 1) g_st.steerStale++; else g_st.turnStale++; return; }
	h1  = g_env.offHeading ? rd_int(self, g_env.offHeading) : 0;
	rem = wrap256(h1 - b->pendAim);
	if (b->pendPos && rect_centre(self, &x1, &y1)) { pos = true; dx = x1 - b->pendX; dy = y1 - b->pendY; mv = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy); if (mv > g_st.turnMoveMax) g_st.turnMoveMax = mv; }
	if (b->pendKind == 1) { close_steer(self, ra, b, ms, h1, rem, pos, dx, dy); return; }
	g_st.turnClosed++;
	if (iabs(rem) <= 30) { g_st.turnDone++; kind = "within 30 of the aim: done"; }
	else if (iabs(rem) < iabs(b->pendDiff)) { g_st.turnShort++; kind = "nearer the aim but still more than 30 off"; }
	else { g_st.turnWorse++; kind = "NOT nearer the aim"; }
	full = g_env.turnLog ? g_env.turnLog : 60u;
	if (g_st.turnClosed > full && g_st.turnClosed % 10 != 0) return;
	hexbytes((const unsigned char *)self + g_env.offGuid, 16, guid, sizeof(guid));
	if (pos)
		say("walk pack turn %u: baby %s, spin 0x%x played as script %d (twin of %d), pack turn %d of the run: the engine asked for %d units (heading %d, aim %d; sub-state %d, reach R %d); %u ms later at %s she faces %d (off the aim by %d: %s); her rect centre moved (%d, %d) px",
		    g_st.turnClosed, guid, (unsigned)b->pendSpin, b->pendScript, b->pendTwin, b->pendChain, b->pendDiff, b->pendHeading, b->pendAim, b->pendSub, b->pendReach, ms,
		    ra == g_env.spinRet ? "the next spin" : "Execute's next push", h1, rem, kind, dx, dy);
	else
		say("walk pack turn %u: baby %s, spin 0x%x played as script %d (twin of %d), pack turn %d of the run: the engine asked for %d units (heading %d, aim %d; sub-state %d, reach R %d); %u ms later at %s she faces %d (off the aim by %d: %s); no position",
		    g_st.turnClosed, guid, (unsigned)b->pendSpin, b->pendScript, b->pendTwin, b->pendChain, b->pendDiff, b->pendHeading, b->pendAim, b->pendSub, b->pendReach, ms,
		    ra == g_env.spinRet ? "the next spin" : "Execute's next push", h1, rem, kind);
}

static int decide_turn(void *self, int id)
{
	unsigned f, spin = g_env.nSpinFlavors, k, now, gap; int stage = 0; WpBaby *b = NULL; char guid[40]; Prep r;
	for (f = 0; f < g_env.nSpinFlavors; f++) if (g_env.spinFlavors[f] == id) { spin = f; break; }
	if (spin == g_env.nSpinFlavors) return id;
	g_st.spinPushes++;

	r = prepare(self, &b, &stage, guid);
	if (r != PREP_OK) { g_st.turnPassed++; return id; }

	if (g_crawlOn && b->kept && (unsigned)(clock_ms() - b->keptMs) <= WP_KEEP_SPIN_MS) {
		g_st.crawlKeptSpins++;
		b->keptMs = clock_ms();
		return id;
	}
	b->kept = false;

	now = clock_ms(); gap = g_env.turnChainMs ? g_env.turnChainMs : WP_LEASH_MS_DEFAULT;
	if (b->haveSpin && (unsigned)(now - b->lastSpinMs) > gap) b->chain = 0;
	b->haveSpin = true; b->lastSpinMs = now;
	if (g_env.turnChain && b->chain >= g_env.turnChain) {
		if (g_st.turnLeashed++ == 0)
			say("walk pack: first leashed spin (baby %s, stage %d): spin 0x%x is her pack turn number %u in a run of spins less than %u ms apart, so the stock spin plays (walk_turn_chain=%u); the next one comes after %u ms of no spin",
			    guid, stage, (unsigned)id, b->chain + 1, gap, g_env.turnChain, gap);
		return id;
	}
	b->chain++;
	if (b->chain > g_st.turnChainMax) g_st.turnChainMax = b->chain;

	((FnStop)(*(void ***)self)[g_env.slotStopLayer])(self, 0);
	g_st.turnSwapped++;
	k = b->next % g_nWalk;
	if (spin < 4 && g_st.turnBy[spin]++ == 0)
		say("walk pack: first turn of spin script 0x%x (baby %s, stage %d): played as script %d, the turn twin of walk script %d",
		    (unsigned)id, guid, stage, pack_id(b, g_nWalk + k), pack_id(b, k));
	b->next++;
	if (g_env.offHeading && g_env.offAim && g_env.offDiff)
		__try { open_episode(self, b, id, pack_id(b, g_nWalk + k), pack_id(b, k)); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); b->pend = false; }
	return pack_id(b, g_nWalk + k);
}

static void census(void *self, int id, const void *ra)
{
	int holding = 0, stage = -1; unsigned i; bool atLoco = (ra == g_env.locoRet || (g_turnOn && ra == g_env.spinRet)); char guid[40];
	if (!g_env.offShift) return;
	holding = *(void *const *)((const unsigned char *)self + g_env.offShift) != NULL;
	if (!holding && !atLoco) return;
	for (i = 0; i < g_cenUsed; i++)
		if (g_cen[i].id == id && g_cen[i].ra == ra && g_cen[i].holding == holding) { g_cen[i].n++; return; }
	if (g_cenUsed >= WP_CENSUS) { g_cenLost++; return; }
	g_cen[g_cenUsed].id = id; g_cen[g_cenUsed].ra = ra; g_cen[g_cenUsed].holding = holding; g_cen[g_cenUsed].n = 1; g_cenUsed++;
	stage = ((FnStage)(*(void ***)self)[g_env.slotStage])(self, 0, g_env.skill);
	hexbytes((const unsigned char *)self + g_env.offGuid, 16, guid, sizeof(guid));
	say("walk pack census: first push of script 0x%X from return address %p (%s) while she %s (baby %s, stage %d)",
	    (unsigned)id, ra, atLoco ? (ra == g_env.locoRet ? "Execute's push" : "the spin state's push") : "another caller", holding ? "HOLDS something" : "holds nothing", guid, stage);
}

static void __fastcall hk_push(void *self, void *, int id)
{
	const void *ra = _ReturnAddress();
	const unsigned char *frame = (g_steerOn || g_crawlOn) ? (const unsigned char *)g_callerEbp : NULL;
	g_st.pushes++;
	__try { census(self, id, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	if (((g_turnOn || g_steerOn) && ra == g_env.locoRet) || (g_turnOn && ra == g_env.spinRet)) {
		__try { close_episode(self, ra); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	if (ra == g_env.locoRet) {
		g_st.fromExecute++;
		__try { id = decide(self, id, frame); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	} else if (g_turnOn && ra == g_env.spinRet) {
		g_st.fromSpin++;
		__try { id = decide_turn(self, id); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	}
	{
		WpBaby *rb = find_baby(self);
		if (rb) { rb->haveLast = true; rb->lastId = id; rb->standing = is_pack_id(rb, id); }
	}
	((FnPush)g_orig)(self, 0, id);
}

static __declspec(naked) void hk_push_stub(void)
{
	__asm {
		mov g_callerEbp, ebp
		jmp hk_push
	}
}

static bool holds_pack(const void *self)
{
	WpBaby *b = find_baby(self); int cnt = 0, has = 0;
	if (!b || !b->loaded || b->failed) return false;
	if (memcmp(b->guid, (const unsigned char *)self + g_env.offGuid, 16)) return false;
	held(self, &cnt, &has);
	return has > 0 && cnt == (int)g_nScripts;
}

static unsigned char __fastcall hk_keep(void *self, void *edx)
{
	bool keep = false; char guid[40];
	g_st.keepAsked++;
	if (g_keepOn) {
		__try { keep = holds_pack(self); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); keep = false; }
	}
	if (keep) {
		if (g_st.keepKept++ == 0) {
			hexbytes((const unsigned char *)self + g_env.offGuid, 16, guid, sizeof(guid));
			say("walk pack: first keep (baby %s): her head goal is not one the engine loaded downloaded scripts for, so the goal manager asked whether an unload is already asked for (slot %u) before asking for one; "
			    "she holds the pack, so the answer was yes and no unload is asked: the pack stays loaded and is not reloaded at her next walk (walk_pack_keep=0 puts the old unload and reload back)", guid, g_env.slotKeep);
		}
		return 1;
	}
	g_st.keepStock++;
	return ((FnKeep)g_origKeep)(self, edx);
}

bool walkpack_install(const WalkPackEnv &env, char *why, unsigned cap)
{
	PatchResult r; unsigned n = 0, f; WalkPackLayout lay;
	if (g_installed) { if (why && cap) _snprintf(why, cap, "already installed"); return false; }
	if (!env.vtable || !env.stockPush || !env.locoRet || (!env.loadFn && !env.mainSet) || !env.packBase || !env.scpMagic || !env.flavors || !env.nFlavors || env.nFlavors > 8) {
		if (why && cap) _snprintf(why, cap, "the environment is incomplete (vtable, stock PushScript, Execute's return address, the loader, the pack, the SCP magic or the flavor list missing)");
		return false;
	}
	if (env.mainSet) {
		const WalkMainEnv &m = env.mainEnv;
		if (!m.alloc || !m.release || !m.blockSize || !m.framesFn || !m.offCount || !m.offMain || !m.offBackup || !m.offData || !m.offLast || !m.offFrameDb || !m.offBreed) {
			if (why && cap) _snprintf(why, cap, "the pack in her main set is asked for but its environment is incomplete (the engine's allocator, the block-size reader, LoadAdditionalFrames or an offset missing)");
			return false;
		}
		if (env.slotKeep) {
			if (why && cap) _snprintf(why, cap, "the pack in her main set holds no downloaded scripts, so it needs no keep: slot %u must not be given with it", env.slotKeep);
			return false;
		}
	}
	if (env.slotPush >= env.nslots || env.slotStage >= env.nslots || env.slotStopLayer >= env.nslots) {
		if (why && cap) _snprintf(why, cap, "slot %u, %u or %u is past the table (%u)", env.slotPush, env.slotStage, env.slotStopLayer, env.nslots);
		return false;
	}
	if (env.stage < 1 || env.stage > 9 || env.skill < 0) {
		if (why && cap) _snprintf(why, cap, "stage %d must be 1..9 and skill %d at least 0", env.stage, env.skill);
		return false;
	}
	for (f = 0; f < env.nFlavors; f++) if (env.flavors[f] < 0 || env.flavors[f] >= env.firstId) {
		if (why && cap) _snprintf(why, cap, "flavor %d is not a stock script id (below %d)", env.flavors[f], env.firstId);
		return false;
	}
	if (env.spinRet) {
		if (!env.spinFlavors || env.nSpinFlavors < 1 || env.nSpinFlavors > 4) {
			if (why && cap) _snprintf(why, cap, "turning is asked for (spinRet given) but the spin flavor list (1 to 4 ids) is missing");
			return false;
		}
		for (f = 0; f < env.nSpinFlavors; f++) if (env.spinFlavors[f] < 0 || env.spinFlavors[f] >= env.firstId) {
			if (why && cap) _snprintf(why, cap, "spin flavor %d is not a stock script id (below %d)", env.spinFlavors[f], env.firstId);
			return false;
		}
	}
	if (env.steerBand) {
		if (!env.slotAim || env.slotAim >= env.nslots || !env.slotQueue || env.slotQueue >= env.nslots || !env.offFrameSelf || !env.offFrameTarget || !env.offHeading || env.steerBand > 64 || (env.steerNearPct && (!env.offFrameDist || !env.offReach)) || env.steerNearPct > 1000 || env.steerRestMs > 60000) {
			if (why && cap) _snprintf(why, cap, "steering is asked for (steerBand %u) but its environment is incomplete (slots %u and %u, Execute's frame offsets %u and %u, the heading offset %u; the band must be 1 to 64; the close-in guard (%u%% of R, at most 1000) needs Execute's distance offset (%u) and the reach offset (%u); the rest is at most 60000 ms, now %u)",
			                          env.steerBand, env.slotAim, env.slotQueue, env.offFrameSelf, env.offFrameTarget, env.offHeading, env.steerNearPct, env.offFrameDist, env.offReach, env.steerRestMs);
			return false;
		}
	}
	if (env.crawlNearPct && (!env.offFrameSelf || !env.offFrameDist || !env.offReach || env.crawlNearPct > 1000)) {
		if (why && cap) _snprintf(why, cap, "crawl the short rest is asked for (%u%% of R) but its environment is incomplete (Execute's frame offsets for the baby (%u) and the distance (%u) and the reach offset (%u); the percentage is at most 1000)",
		                          env.crawlNearPct, env.offFrameSelf, env.offFrameDist, env.offReach);
		return false;
	}
	if (env.slotKeep && (env.slotKeep >= env.nslots || env.slotKeep == env.slotPush || !env.stockKeep)) {
		if (why && cap) _snprintf(why, cap, "keeping the pack is asked for (slot %u) but the slot is past the table (%u), is the push's own slot (%u), or what it must hold is not given",
		                          env.slotKeep, env.nslots, env.slotPush);
		return false;
	}
	if (!walkpack_check_files(env.packBase, env.scpMagic, env.scpMagicLen, &n, why, cap)) return false;
	if (!walkpack_scan_scripts(env.packBase, env.scpMagic, env.scpMagicLen, env.firstId, n, &lay, why, cap)) return false;
	if (env.mainSet) {
		static unsigned char scp[8192]; char p[MAX_PATH]; unsigned got = 0, sz = 0;
		_snprintf(p, sizeof(p) - 1, "%s.scp", env.packBase); p[sizeof(p) - 1] = 0;
		if (!file_size(p, &sz) || sz > sizeof(scp) || !slurp(p, scp, sizeof(scp), &got) || got != sz) { if (why && cap) _snprintf(why, cap, "%s cannot be read for the main set (%u bytes)", p, sz); return false; }
		if (!walkmain_parse(scp, got, env.scpMagic, env.scpMagicLen, &g_pack, why, cap)) return false;
		if (g_pack.n != n) { if (why && cap) _snprintf(why, cap, "%s: the main set read %u scripts where the pack check read %u", p, g_pack.n, n); return false; }
	}
	g_env = env; g_nScripts = n;
	g_nWalk = lay.nWalk;
	g_nTurn = lay.nTurn;
	g_turnOn = false;
	if (env.spinRet) {
		if (lay.nTurn == lay.nWalk) g_turnOn = true;
		else say("walk pack: turn-and-walk is OFF: %s; walking goes on over its %u walk script(s), and a walker still drops to all fours to turn (tools\\gen_walkpack.py makes a pack with the turn scripts)", lay.turnNote, lay.nWalk);
	}
	g_steerOn = false;
	if (env.steerBand) {
		if (lay.nTurn == lay.nWalk) g_steerOn = true;
		else say("walk pack: steering is OFF: %s; a walker keeps the heading she set off with until the engine's spin turns her (tools\\gen_walkpack.py makes a pack with the turn twins)", lay.turnNote);
	}
	g_crawlOn = env.crawlNearPct != 0;
	_snprintf(g_scpPath, sizeof(g_scpPath) - 1, "%s.scp", env.packBase); g_scpPath[sizeof(g_scpPath) - 1] = 0;
	g_mainOn = env.mainSet;
	g_env.mainEnv.path = g_scpPath; g_env.mainEnv.libs = env.libs;
	memset(&g_st, 0, sizeof(g_st)); memset(g_baby, 0, sizeof(g_baby)); memset(g_cen, 0, sizeof(g_cen)); g_cenUsed = g_cenLost = 0;
	memset(g_patch, 0, sizeof(g_patch));
	g_patch[0].name = "PushScript"; g_patch[0].slot = env.slotPush; g_patch[0].expect = env.stockPush;
	g_patch[0].replacement = (g_steerOn || g_crawlOn) ? (void *)hk_push_stub : (void *)hk_push; g_patch[0].savedOrig = &g_orig;
	g_nPatch = 1;
	if (env.slotKeep) {
		g_patch[1].name = "GetHasRemoveDownloadActionReqest"; g_patch[1].slot = env.slotKeep; g_patch[1].expect = env.stockKeep;
		g_patch[1].replacement = (void *)hk_keep; g_patch[1].savedOrig = &g_origKeep;
		g_nPatch = 2;
	}
	g_keepOn = env.slotKeep != 0;
	r = patch_slots_install(env.vtable, env.nslots, g_patch, g_nPatch, why, cap);
	if (r != PATCH_OK) { g_turnOn = false; g_steerOn = false; g_crawlOn = false; g_keepOn = false; g_mainOn = false; return false; }
	g_installed = true;
	return true;
}

bool walkpack_holds(char *why, unsigned cap)
{
	if (!g_installed) { if (why && cap) _snprintf(why, cap, "not installed"); return false; }
	return patch_slots_hold(g_env.vtable, g_env.nslots, g_patch, g_nPatch, why, cap);
}

void walkpack_stats(WalkPackStats *s) { *s = g_st; }

void walkpack_summary(char *out, unsigned cap)
{
	unsigned f, o = 0; int k;
	if (!cap) return;
	k = _snprintf(out, cap, "%u crawl pushes (%u for a baby below stage %d, %u swapped, %u passed on after a failed or refused load, %u passed on because walking is off in the game); loads %u ok, %u failed, %u reloads; %u foreign; swapped by flavor:",
	              g_st.flavorPushes, g_st.belowStage, g_env.stage, g_st.swapped, g_st.failedPasses, g_st.walkingOff, g_st.loadsOk, g_st.loadsFailed, g_st.reloads, g_st.foreign);
	if (k < 0) { out[cap - 1] = 0; return; }
	o = (unsigned)k;
	for (f = 0; f < g_env.nFlavors && o < cap; f++) {
		k = _snprintf(out + o, cap - o, " 0x%x=%u", (unsigned)g_env.flavors[f], f < 8 ? g_st.swappedBy[f] : 0u);
		if (k < 0 || (unsigned)k >= cap - o) break;
		o += (unsigned)k;
	}
	if (o < cap) {
		if (g_turnOn) {
			k = _snprintf(out + o, cap - o, "; turning on: %u spin pushes of a listed script, %u played as a pack turn script, %u passed on, %u leashed to the stock spin (walk_turn_chain=%u); turned by spin script:",
			              g_st.spinPushes, g_st.turnSwapped, g_st.turnPassed, g_st.turnLeashed, g_env.turnChain);
			if (k >= 0 && (unsigned)k < cap - o) {
				o += (unsigned)k;
				for (f = 0; f < g_env.nSpinFlavors && f < 4 && o < cap; f++) {
					k = _snprintf(out + o, cap - o, " 0x%x=%u", (unsigned)g_env.spinFlavors[f], g_st.turnBy[f]);
					if (k < 0 || (unsigned)k >= cap - o) break;
					o += (unsigned)k;
				}
				if (o < cap) {
					k = _snprintf(out + o, cap - o, "; pack turns followed to the next script boundary: %u (heading within 30 of the aim after %u, nearer but still off %u, not nearer %u, %u not judged); longest run of pack turns %u; largest move of her rect during one turn %d px",
					              g_st.turnClosed, g_st.turnDone, g_st.turnShort, g_st.turnWorse, g_st.turnStale, g_st.turnChainMax, g_st.turnMoveMax);
					if (k >= 0 && (unsigned)k < cap - o) o += (unsigned)k;
				}
			}
		} else {
			_snprintf(out + o, cap - o, "; turning off");
		}
	}
	out[cap - 1] = 0;
	{
		size_t o2 = strlen(out);
		if (o2 + 2 < cap && (g_steerOn || g_st.steerWeighed || g_st.steerFaults || g_st.steerNoFrame)) {
			_snprintf(out + o2, cap - o2 - 1, "; steering %s (band %u): %u weighed, %u straight, %u steered (largest %d units), %u not weighed (%u not Execute's frame, %u no target, %u in sub-state %u), %u faults; steered walks followed to the next boundary: %u (on her bearing %u, nearer but outside the band %u, not nearer %u, %u not judged)",
			          g_steerOn ? "ON" : "OFF", g_env.steerBand, g_st.steerWeighed, g_st.steerStraight, g_st.steerTurned, g_st.steerDiffMax,
			          g_st.steerNoFrame + g_st.steerNoTarget + g_st.steerSkipSub, g_st.steerNoFrame, g_st.steerNoTarget, g_st.steerSkipSub, g_env.steerSkipSub, g_st.steerFaults,
			          g_st.steerClosed, g_st.steerOnBearing, g_st.steerNearer, g_st.steerWorse, g_st.steerStale);
			o2 = strlen(out);
			if ((g_env.steerNearPct || g_env.steerRestMs) && o2 + 2 < cap)
				_snprintf(out + o2, cap - o2 - 1, "; guard and leash: %u steers skipped inside her reach (R x %u%%; %u distances not believed), %u rests begun (%u ms each), %u steers rested",
				          g_st.steerNear, g_env.steerNearPct, g_st.steerNoDist, g_st.steerRests, g_env.steerRestMs, g_st.steerRested);
		}
		out[cap - 1] = 0;
		o2 = strlen(out);
		if (o2 + 2 < cap && (g_crawlOn || g_st.crawlKept || g_st.crawlFaults)) {
			_snprintf(out + o2, cap - o2 - 1, "; crawl the short rest %s (R x %u%%): %u Execute pushes kept as the stock crawl in %u runs, %u spins kept as the stock spin, %u not judged (%u not Execute's frame, %u distances not believed), %u faults",
			          g_crawlOn ? "ON" : "OFF", g_env.crawlNearPct, g_st.crawlKept, g_st.crawlEpisodes, g_st.crawlKeptSpins, g_st.crawlNoFrame + g_st.crawlNoDist, g_st.crawlNoFrame, g_st.crawlNoDist, g_st.crawlFaults);
			out[cap - 1] = 0;
		}
		o2 = strlen(out);
		if (o2 + 2 < cap && (g_keepOn || g_st.keepAsked)) {
			_snprintf(out + o2, cap - o2 - 1, "; keep %s (slot %u): the goal manager asked %u time(s) whether an unload of her downloaded scripts is already asked for, %u answered yes because she holds the pack (no unload asked), %u the engine's own answer",
			          g_keepOn ? "ON" : "OFF", g_env.slotKeep, g_st.keepAsked, g_st.keepKept, g_st.keepStock);
			out[cap - 1] = 0;
		}
		o2 = strlen(out);
		if (o2 + 2 < cap && (g_mainOn || g_st.mainPuts || g_st.apiCalls)) {
			_snprintf(out + o2, cap - o2 - 1, "; main set %s: the walk put in a baby's own main set %u time(s) (%u whole after, %u again for a baby it had been put in before, %u refused), %u walk push(es) passed on because a toy's records stood at her walk ids; other toys asked for a walk script %u time(s), %u answered with an id, %u not a baby",
			          g_mainOn ? "ON" : "OFF", g_st.mainPuts, g_st.mainOk, g_st.mainAgain, g_st.mainRefused, g_st.mainNotNow, g_st.apiCalls, g_st.apiAnswered, g_st.apiNotBaby);
			out[cap - 1] = 0;
		}
	}
}

bool walkpack_turn_active(void) { return g_installed && g_turnOn; }
bool walkpack_steer_active(void) { return g_installed && g_steerOn; }
bool walkpack_crawl_active(void) { return g_installed && g_crawlOn; }
bool walkpack_keep_active(void) { return g_installed && g_keepOn; }
bool walkpack_main_active(void) { return g_installed && g_mainOn; }
bool walkpack_turn_twins(void) { return g_installed && g_mainOn && g_nTurn == g_nWalk && g_nTurn > 0; }

int walkpack_api_count(void) { return (g_installed && g_mainOn) ? (int)g_nWalk : 0; }

static bool is_baby(const void *p) { return p && *(void *const *)p == (const void *)g_env.vtable; }

int walkpack_api_script(void *baby, int k, bool turn)
{
	int id = -1; WpBaby *b; char guid[40];
	g_st.apiCalls++;
	if (!g_installed || !g_mainOn || k < 0 || k >= (int)g_nWalk || (turn && !walkpack_turn_twins())) return -1;
	__try {
		if (!is_baby(baby)) { g_st.apiNotBaby++; return -1; }
		b = baby_for(baby, (const unsigned char *)baby + g_env.offGuid);
		if (b && !b->failed) {
			hexbytes((const unsigned char *)baby + g_env.offGuid, 16, guid, sizeof(guid));
			if (main_ensure(baby, b, guid, -1, "another toy's request") == PREP_OK) id = pack_id(b, turn ? g_nWalk + (unsigned)k : (unsigned)k);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); return -1; }
	if (id >= 0) g_st.apiAnswered++;
	return id;
}

int walkpack_api_walks(void *baby)
{
	int stage = -1; bool ok = true;
	if (!g_installed || !g_mainOn) return -1;
	__try {
		if (!is_baby(baby)) return -1;
		if (g_env.allowed) ok = g_env.allowed();
		if (ok) stage = ((FnStage)(*(void ***)baby)[g_env.slotStage])(baby, 0, g_env.skill);
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); return -1; }
	return ok && stage >= g_env.stage ? 1 : 0;
}

int walkpack_on_feet(const void *baby)
{
	const WpBaby *b;
	if (!g_installed || !baby) return -1;
	b = find_baby(baby);
	if (!b || !b->haveLast) return -1;
	return b->standing ? 1 : 0;
}
unsigned walkpack_walk_scripts(void) { return g_installed ? g_nWalk : 0; }

void walkpack_census(char *out, unsigned cap)
{
	unsigned i, o = 0; int k;
	if (!cap) return;
	if (!g_env.offShift) { _snprintf(out, cap, "off (no shift-sprite offset)"); out[cap - 1] = 0; return; }
	k = _snprintf(out, cap, "%u pushes through slot 570, %u from Execute's call site, %u from the spin state's; rows (script@return address, HOLDING = she held something, xN):", g_st.pushes, g_st.fromExecute, g_st.fromSpin);
	if (k < 0) { out[cap - 1] = 0; return; }
	o = (unsigned)k;
	for (i = 0; i < g_cenUsed && o < cap; i++) {
		k = _snprintf(out + o, cap - o, " 0x%X@%p%s x%u;", (unsigned)g_cen[i].id, g_cen[i].ra, g_cen[i].holding ? " HOLDING" : "", g_cen[i].n);
		if (k < 0 || (unsigned)k >= cap - o) break;
		o += (unsigned)k;
	}
	if (g_cenLost && o < cap) _snprintf(out + o, cap - o, " (+%u more combinations not listed)", g_cenLost);
	out[cap - 1] = 0;
}

void walkpack_remove(void)
{
	if (!g_installed) return;
	patch_slots_remove(g_env.vtable, g_env.nslots, g_patch, g_nPatch);
	g_installed = false; g_turnOn = false; g_steerOn = false; g_crawlOn = false; g_keepOn = false; g_mainOn = false;
	memset(g_baby, 0, sizeof(g_baby)); memset(g_cen, 0, sizeof(g_cen)); g_cenUsed = g_cenLost = 0;
}
