#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "patch.h"
#include "motionprobe.h"

typedef unsigned char (__fastcall *FnPop)(void *self, void *edx, int *out);

static MotionProbeEnv   g_env;
static void            *g_orig = NULL;
static SlotPatch        g_patch;
static bool             g_installed = false;
static MotionProbeStats g_st;
static HANDLE           g_csv = INVALID_HANDLE_VALUE;
static unsigned         g_maxLines = 30000;
static bool             g_capWritten = false;

#define MP_BABIES      16u
#define MP_EPISODE_MS  1500u
#define MP_SCRIPTS     32u

struct Pt { int x, y; };
enum PtState { PT_NONE = 0, PT_OK, PT_FAULT };
struct Spot { PtState st; Pt p; };

struct MpBaby {
	const void *self;
	DWORD       lastLoco;
	DWORD       lastLine;
	bool        haveExit;
	Pt          exit;
	Spot        h53ec;
	unsigned    seq, skipped;
};
static MpBaby g_baby[MP_BABIES];

struct ScriptTotal { int id; unsigned ticks, popMoved, outMoved; unsigned long long popPx, outPx; };
static ScriptTotal g_tot[MP_SCRIPTS];
static unsigned    g_nTot = 0, g_totDropped = 0;

static DWORD clock_ms(void) { return g_env.now ? (DWORD)g_env.now() : GetTickCount(); }

static void fault(void)
{
	if (g_st.faults++ == 0 && g_env.log)
		g_env.log("motion probe: a read faulted (first time; counted from here on); the game's own function still ran");
}

static void hexbytes(const void *p, unsigned n, char *out, unsigned cap)
{
	static const char D[] = "0123456789abcdef"; const unsigned char *b = (const unsigned char *)p; unsigned i, o = 0;
	for (i = 0; i < n && o + 3 < cap; i++) { out[o++] = D[b[i] >> 4]; out[o++] = D[b[i] & 15]; }
	out[o] = 0;
}

static unsigned rebased(const void *p)
{
	const unsigned char *b = (const unsigned char *)p;
	if (g_env.preferredBase && g_env.moduleBase && b >= g_env.moduleBase && b < g_env.moduleBase + g_env.moduleSize)
		return (unsigned)(b - g_env.moduleBase) + g_env.preferredBase;
	return (unsigned)(UINT_PTR)p;
}

static const RECT *rect_of(const void *sprite)
{
	typedef const RECT *(__fastcall *F)(const void *self, void *edx);
	return ((F)(*(void ***)sprite)[g_env.slotGetRect])(sprite, 0);
}

static int mid(int a, int b) { int s = a + b; return (s - (s >> 31)) >> 1; }
static Pt center_of(const RECT &r) { Pt p; p.x = mid(r.left, r.right); p.y = mid(r.top, r.bottom); return p; }

static Spot spot_at(const void *baby, unsigned off)
{
	Spot s; const void *h; s.st = PT_NONE; s.p.x = s.p.y = 0;
	__try {
		h = *(const void *const *)((const char *)baby + off);
		if (h) { RECT r = *rect_of(h); s.p = center_of(r); s.st = PT_OK; }
	} __except (EXCEPTION_EXECUTE_HANDLER) { s.st = PT_FAULT; fault(); }
	return s;
}

static void fmt_spot(const Spot &s, char *out, unsigned cap)
{
	if (s.st == PT_OK) _snprintf(out, cap, "%d:%d", s.p.x, s.p.y);
	else _snprintf(out, cap, "%s", s.st == PT_FAULT ? "fault" : "none");
	out[cap - 1] = 0;
}

static void csv_line(const char *body)
{
	char line[1100]; SYSTEMTIME st; int n; DWORD wr;
	if (g_env.note) { g_env.note("%s", body); return; }
	if (g_csv == INVALID_HANDLE_VALUE) return;
	GetLocalTime(&st);
	n = _snprintf(line, sizeof(line) - 1, "%lu,%02d:%02d:%02d,%s\r\n", (unsigned long)clock_ms(), st.wHour, st.wMinute, st.wSecond, body);
	if (n < 0) n = sizeof(line) - 1;
	WriteFile(g_csv, line, (DWORD)n, &wr, NULL);
}

static void emit(const char *fmt, ...)
{
	char body[1000]; va_list ap; int n;
	va_start(ap, fmt); n = _vsnprintf(body, sizeof(body) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(body) - 1;
	body[n] = 0;
	csv_line(body);
}

static MpBaby *find_baby(const void *self)
{
	unsigned i;
	for (i = 0; i < MP_BABIES; i++) if (g_baby[i].self == self) return &g_baby[i];
	return NULL;
}

static MpBaby *new_baby(const void *self, DWORD now)
{
	unsigned i, pick = 0;
	for (i = 0; i < MP_BABIES; i++) {
		if (!g_baby[i].self) { pick = i; break; }
		if (now - g_baby[i].lastLoco > now - g_baby[pick].lastLoco) pick = i;
	}
	MpBaby &b = g_baby[pick];
	memset(&b, 0, sizeof(b));
	b.self = self;
	return &b;
}

static ScriptTotal *total_for(int id)
{
	unsigned i;
	for (i = 0; i < g_nTot; i++) if (g_tot[i].id == id) return &g_tot[i];
	if (g_nTot >= MP_SCRIPTS) { g_totDropped++; return NULL; }
	memset(&g_tot[g_nTot], 0, sizeof(g_tot[0]));
	g_tot[g_nTot].id = id;
	g_st.scripts = g_nTot + 1;
	return &g_tot[g_nTot++];
}

struct Before {
	bool    track;
	bool    loco, isNew;
	MpBaby *b;
	DWORD   now;
	int     frame, script;
	unsigned char f466d;
	int     hdg;
	int     arR, arLo, arHi, arMargin, arReach, arMin;
	unsigned char arNeed;
	double  speed;
	RECT    r0;
	Pt      c0;
	Spot    tgt, h53ec, h53cc;
	unsigned skipped;
	unsigned retSite;
};

static void before(const void *self, const void *ra, Before &x)
{
	const char *s = (const char *)self; MpBaby *b; int stamp;
	x.now = clock_ms();
	x.loco = (ra == g_env.locoRet);
	x.retSite = rebased(ra);
	b = find_baby(self);
	if (x.loco) {
		g_st.locoCalls++;
		if (!b) b = new_baby(self, x.now);
		x.isNew = (b->lastLoco == 0 || x.now - b->lastLoco > MP_EPISODE_MS);
		b->lastLoco = x.now ? x.now : 1;
	} else if (!b || b->lastLoco == 0 || x.now - b->lastLoco > MP_EPISODE_MS) {
		return;
	}
	x.b = b;
	x.frame = g_env.shlCell && *g_env.shlCell ? *(const int *)((const char *)*g_env.shlCell + OFF_Shl_Frame) : 0;
	stamp   = *(const int *)(s + OFF_Baby_PopFrameStamp);
	if (g_env.shlCell && *g_env.shlCell && stamp == x.frame) { b->skipped++; g_st.gated++; return; }
	x.script = *(const int *)(s + OFF_Baby_LocoScript);
	x.f466d  = *(const unsigned char *)(s + OFF_Baby_LocoHelperFlag);
	x.hdg    = *(const int *)(s + OFF_Baby_Heading);
	x.arR = *(const int *)(s + OFF_Baby_LocoReach); x.arLo = *(const int *)(s + OFF_Baby_LocoWinLo); x.arHi = *(const int *)(s + OFF_Baby_LocoWinHi);
	x.arMargin = *(const int *)(s + OFF_Baby_LocoMargin); x.arReach = *(const int *)(s + OFF_Baby_Reach);
	x.arNeed = *(const unsigned char *)(s + OFF_Baby_LocoNeedFlag); x.arMin = *(const int *)(s + OFF_Baby_LocoNeedMin);
	x.speed  = *(const double *)(s + OFF_Alpo_Speed);
	x.r0     = *rect_of(self);
	x.c0     = center_of(x.r0);
	x.tgt    = spot_at(self, OFF_Baby_LocoTarget);
	x.h53ec  = spot_at(self, OFF_Baby_LocoStepHelper);
	x.h53cc  = spot_at(self, OFF_Baby_LocoMarkerHelper);
	x.skipped = b->skipped;
	x.track  = true;
}

static void after(const void *self, const int *out, const Before &x)
{
	MpBaby &b = *x.b; RECT r1; Pt c1; int pdx, pdy, odx = 0, ody = 0, hdx = 0, hdy = 0; unsigned long long pa, oa;
	char guid[40], tgt[24], h1[24], h2[24], hd[24], site[16]; ScriptTotal *t; int res = 0;
	r1 = *rect_of(self);
	c1 = center_of(r1);
	pdx = c1.x - x.c0.x; pdy = c1.y - x.c0.y;
	if (x.isNew) { b.seq = 0; b.haveExit = false; g_st.episodes++; }
	if (b.haveExit) { odx = x.c0.x - b.exit.x; ody = x.c0.y - b.exit.y; }
	if (b.haveExit && b.h53ec.st == PT_OK && x.h53ec.st == PT_OK) { hdx = x.h53ec.p.x - b.h53ec.p.x; hdy = x.h53ec.p.y - b.h53ec.p.y; }
	__try { if (out) res = *out; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); res = -1; }

	pa = (unsigned long long)(pdx < 0 ? -pdx : pdx) + (unsigned)(pdy < 0 ? -pdy : pdy);
	oa = (unsigned long long)(odx < 0 ? -odx : odx) + (unsigned)(ody < 0 ? -ody : ody);
	g_st.lines++;
	if (pa) g_st.popMoved++;
	if (oa) g_st.outMoved++;
	t = total_for(x.script);
	if (t) { t->ticks++; if (pa) { t->popMoved++; t->popPx += pa; } if (oa) { t->outMoved++; t->outPx += oa; } }

	if (g_st.lines <= g_maxLines) {
		hexbytes((const char *)self + OFF_Sprite_GUID, 16, guid, sizeof(guid));
		fmt_spot(x.tgt, tgt, sizeof(tgt)); fmt_spot(x.h53ec, h1, sizeof(h1)); fmt_spot(x.h53cc, h2, sizeof(h2));
		if (b.haveExit && b.h53ec.st == PT_OK && x.h53ec.st == PT_OK) _snprintf(hd, sizeof(hd), "%d:%d", hdx, hdy); else strcpy(hd, "-");
		if (x.loco) strcpy(site, "loco"); else _snprintf(site, sizeof(site), "0x%08X", x.retSite);
		g_st.written++;
		emit("move,%s,seq=%u,frame=%d,site=%s,script=%s%x,f466d=%u,res=0x%x,speed=%.2f,skipped=%u,gap_ms=%lu,rect=%ld:%ld:%ld:%ld,pos=%d:%d,pop=%d:%d,out=%d:%d,tgt=%s,h53ec=%s,h53ec_d=%s,h53cc=%s%s,hdg=%d,arr=%d:%d:%d:%d:%d:%u:%d",
		     guid, b.seq, x.frame, site, x.script < 0 ? "-" : "0x", x.script < 0 ? 1u : (unsigned)x.script, (unsigned)x.f466d, (unsigned)res, x.speed, x.skipped,
		     (unsigned long)(b.lastLine ? x.now - b.lastLine : 0), r1.left, r1.top, r1.right, r1.bottom, c1.x, c1.y, pdx, pdy, odx, ody,
		     tgt, h1, hd, h2, x.isNew ? ",new=1" : "", x.hdg, x.arR, x.arLo, x.arHi, x.arMargin, x.arReach, (unsigned)x.arNeed, x.arMin);
		if (g_st.lines == g_maxLines && !g_capWritten) {
			g_capWritten = true; g_st.capped = 1;
			emit("move_cap,,note=line cap of %u reached; no more move lines this session (the per-script totals go on)", g_maxLines);
			if (g_env.log) g_env.log("motion probe: line cap of %u reached; move lines stop here, move_summary lines go on", g_maxLines);
		}
	}
	b.exit = c1; b.haveExit = true; b.h53ec = x.h53ec; b.lastLine = x.now; b.seq++; b.skipped = 0;
}

static unsigned char __fastcall hk_pop(void *self, void *, int *out)
{
	Before x; bool ok = false; unsigned char r; const void *ra = _ReturnAddress();
	g_st.calls++;
	memset(&x, 0, sizeof(x));
	__try { before(self, ra, x); ok = x.track; } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	r = ((FnPop)g_orig)(self, 0, out);
	if (!ok) return r;
	__try { after(self, out, x); } __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
	return r;
}

bool motionprobe_install(const MotionProbeEnv &env, char *why, unsigned cap)
{
	PatchResult r;
	if (g_installed) { if (why && cap) _snprintf(why, cap, "already installed"); return false; }
	if (!env.vtable || !env.stockPop || !env.locoRet || !env.shlCell || !(env.note || env.csvPath)) {
		if (why && cap) _snprintf(why, cap, "the environment is incomplete (vtable, stock PopScript, Execute's return address, g_ShlGlobals or an output missing)");
		return false;
	}
	if (env.slotPop >= env.nslots || env.slotGetRect >= env.nslots) {
		if (why && cap) _snprintf(why, cap, "slot %u or %u is past the table (%u)", env.slotPop, env.slotGetRect, env.nslots);
		return false;
	}
	g_env = env;
	g_maxLines = env.maxLines ? env.maxLines : 30000;
	memset(&g_st, 0, sizeof(g_st)); memset(g_baby, 0, sizeof(g_baby)); memset(g_tot, 0, sizeof(g_tot));
	g_nTot = g_totDropped = 0; g_capWritten = false;
	if (!env.note) {
		char prev[MAX_PATH]; char *dot; static const char head[] = "tick_ms,clock,kind,baby_guid,details...\r\n"; DWORD wr;
		_snprintf(prev, sizeof(prev) - 1, "%s", env.csvPath); prev[sizeof(prev) - 1] = 0;
		dot = strrchr(prev, '.');
		if (dot && strlen(prev) + 6 < sizeof(prev)) { memmove(dot + 5, dot, strlen(dot) + 1); memcpy(dot, ".prev", 5); MoveFileExA(env.csvPath, prev, MOVEFILE_REPLACE_EXISTING); }
		g_csv = CreateFileA(env.csvPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (g_csv == INVALID_HANDLE_VALUE) { if (why && cap) _snprintf(why, cap, "cannot open %s (%lu)", env.csvPath, GetLastError()); return false; }
		WriteFile(g_csv, head, sizeof(head) - 1, &wr, NULL);
	}
	g_patch.name = "PopScript"; g_patch.slot = env.slotPop; g_patch.expect = env.stockPop;
	g_patch.replacement = (void *)hk_pop; g_patch.savedOrig = &g_orig;
	r = patch_slots_install(env.vtable, env.nslots, &g_patch, 1, why, cap);
	if (r != PATCH_OK) { if (g_csv != INVALID_HANDLE_VALUE) { CloseHandle(g_csv); g_csv = INVALID_HANDLE_VALUE; } return false; }
	g_installed = true;
	emit("motion_probe,,note=installed on slot %u (BabySprite::PopScript); observe only; the game's own function runs unchanged; one move line per PopScript that did work for a locomoting baby, capped at %u lines",
	     env.slotPop, g_maxLines);
	return true;
}

bool motionprobe_holds(char *why, unsigned cap)
{
	if (!g_installed) { if (why && cap) _snprintf(why, cap, "not installed"); return false; }
	return patch_slots_hold(g_env.vtable, g_env.nslots, &g_patch, 1, why, cap);
}

void motionprobe_stats(MotionProbeStats *s) { *s = g_st; }

void motionprobe_summary(char *out, unsigned cap)
{
	unsigned i, o = 0; int k;
	if (!cap) return;
	out[0] = 0;
	if (!g_nTot) { _snprintf(out, cap, "none yet"); out[cap - 1] = 0; return; }
	for (i = 0; i < g_nTot; i++) {
		const ScriptTotal &t = g_tot[i];
		k = _snprintf(out + o, cap - o, "%sscript %s%x: %u ticks, pop moved %u (%llu px), out moved %u (%llu px)", i ? "; " : "",
		              t.id < 0 ? "-" : "0x", t.id < 0 ? 1u : (unsigned)t.id, t.ticks, t.popMoved, t.popPx, t.outMoved, t.outPx);
		if (k < 0 || (unsigned)k >= cap - o) { out[cap - 1] = 0; return; }
		o += k;
	}
	if (g_totDropped) _snprintf(out + o, cap - o, "; %u ticks of further script ids not totalled", g_totDropped);
	out[cap - 1] = 0;
}

void motionprobe_flush(void)
{
	unsigned i;
	if (!g_installed) return;
	__try {
		for (i = 0; i < g_nTot; i++) {
			const ScriptTotal &t = g_tot[i];
			emit("move_summary,,script=%s%x,ticks=%u,pop_moved=%u,pop_px=%llu,out_moved=%u,out_px=%llu,lines=%u,capped=%u",
			     t.id < 0 ? "-" : "0x", t.id < 0 ? 1u : (unsigned)t.id, t.ticks, t.popMoved, t.popPx, t.outMoved, t.outPx, g_st.lines, g_st.capped);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) { fault(); }
}

void motionprobe_remove(void)
{
	if (!g_installed) return;
	patch_slots_remove(g_env.vtable, g_env.nslots, &g_patch, 1);
	g_installed = false;
	if (g_csv != INVALID_HANDLE_VALUE) { CloseHandle(g_csv); g_csv = INVALID_HANDLE_VALUE; }
}
