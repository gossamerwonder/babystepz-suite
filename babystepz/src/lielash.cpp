#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "lielash.h"

#define AT(p, off, T) (*(T *)((char *)(p) + (off)))

typedef void(__fastcall *FnDir)(void *ballz, void *, int *vec, const void *state, const void *records);
typedef void(__fastcall *FnEye)(void *ballz, void *, void *port, const void *frame, const void *state, int ball, void *block, int a, const void *point);
typedef void(__fastcall *FnLash)(void *ballz, void *, bool right, const void *block, void *port, const void *state);
typedef int(__fastcall *FnFill)(void *port, void *, void *block);

static LieLashEnv   g_env;
static LieLashStats g_st;
static bool         g_on;
static struct { bool on; int down[3], right[3], lean; } g_eye;

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a; va_start(a, fmt); if (why && cap) { _vsnprintf(why, cap - 1, fmt, a); why[cap - 1] = 0; } va_end(a);
	return false;
}

bool lielash_back(int frame)
{
	for (unsigned i = 0; i < sizeof(LASH_RUNS) / sizeof(LASH_RUNS[0]); i++) if (frame >= LASH_RUNS[i][0] && frame <= LASH_RUNS[i][1]) return true;
	return false;
}

static double way(double y, double x) { return y == 0 && x == 0 ? 0 : atan2(y, x) * 128 / 3.14159265358979323846; }
static int norm(double a) { int n = (int)floor(a + 0.5); return ((n + 128) & 255) - 128; }

int lielash_lean(const int *d, const int *r)
{
	int f = abs((int)way(d[2], sqrt((double)d[0] * d[0] + (double)d[1] * d[1])) * 4); double a = -way(d[0], d[1]), b = way(r[1], r[0]), t;
	if (f <= 0x40) return norm(a);
	if (f >= 0xC0) return norm(b);
	t = b - a; if (t > 128) t -= 256; if (t < -128) t += 256;
	return norm(a + t * f / 256);
}

int lielash_turn(const int *d, const int *r)
{
	double front = ((double)r[0] * d[1] - (double)r[1] * d[0]) / 256;
	return norm(way(-r[2], front));
}

static bool look(void *ballz, const void *state, const void *records, int *vec)
{
	enum { MOST = 400 };
	unsigned char copy[(MOST + 1) * LASH_RECORD]; const char *linez = AT(ballz, OFF_Lash_Linez, const char *), *from = *(const char *const *)records, *list;
	int e[2] = { AT(linez, OFF_Lash_EyeR, int), AT(linez, OFF_Lash_EyeL, int) }, lo = min(e[0], e[1]), k;
	if (lo < 0 || abs(e[0] - e[1]) >= MOST) return false;
	for (k = 0; k < 2; k++) {
		unsigned char *c = copy + (e[k] - lo) * LASH_RECORD; const unsigned char *s = (const unsigned char *)from + e[k] * LASH_RECORD;
		memcpy(c, s, LASH_RECORD); c[LASH_REC_ROLL] = (unsigned char)(0 - s[LASH_REC_YAW]); c[LASH_REC_YAW] = (unsigned char)(0 - s[LASH_REC_ROLL]);
	}
	list = (const char *)copy - lo * LASH_RECORD;
	((FnDir)g_env.dir)(ballz, NULL, vec, state, &list);
	return true;
}

static bool on_back(const void *state)
{
	if (!g_on || !lielash_back(AT(state, OFF_Lash_Frame, int))) return false;
	return AT(state, -(int)g_env.offState, void **) == g_env.babyVtable;
}

static bool measure(void *ballz, const void *state, const void *records, int *turn)
{
	__try {
		static const int DOWN[3] = { 0, 256, 0 }, RIGHT[3] = { 256, 0, 0 };
		if (!on_back(state)) return false;
		memcpy(g_eye.down, DOWN, sizeof(DOWN)); memcpy(g_eye.right, RIGHT, sizeof(RIGHT));
		if (!look(ballz, state, records, g_eye.down) || !look(ballz, state, records, g_eye.right)) return false;
		g_eye.lean = lielash_lean(g_eye.down, g_eye.right); *turn = lielash_turn(g_eye.down, g_eye.right);
		double a = g_eye.lean * 3.14159265358979323846 / 128;
		g_eye.down[0] = (int)floor(-4096 * sin(a) + 0.5); g_eye.down[1] = (int)floor(4096 * cos(a) + 0.5); g_eye.down[2] = 0;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { if (++g_st.faults == 1 && g_env.log) g_env.log("lashes: exception 0x%08X; this eye is drawn as the game does", GetExceptionCode()); }
	return false;
}

struct Seen { unsigned char b[LASH_STATE_COPY]; };
static bool seen(Seen *s, const void *state, int turn)
{
	__try { memcpy(s->b, state, sizeof(s->b)); }
	__except (EXCEPTION_EXECUTE_HANDLER) { g_st.faults++; return false; }
	AT(s->b, OFF_Lash_Heading, int) = turn; AT(s->b, OFF_Lash_HeadYaw, int) = 0;
	return true;
}

static struct { const void *ballz, *state; int frame, turn; } g_last;

static void __fastcall on_eyeball(void *ballz, void *, void *port, const void *frame, const void *state, int ball, void *block, int a, const void *point)
{
	Seen s; int turn = 0;
	g_last.state = NULL; g_eye.on = false;
	if (g_st.faults >= 8 || !measure(ballz, state, (const char *)frame + OFF_Lash_Records, &turn) || !seen(&s, state, turn)) {
		g_st.others++; ((FnEye)g_env.eyeball)(ballz, NULL, port, frame, state, ball, block, a, point);
		return;
	}
	g_last.ballz = ballz; g_last.state = state; g_last.frame = AT(state, OFF_Lash_Frame, int); g_last.turn = turn;
	g_eye.on = true;
	((FnEye)g_env.eyeball)(ballz, NULL, port, frame, s.b, ball, block, a, point);
	g_eye.on = false; g_st.eyes++;
}

static void __fastcall on_dir(void *ballz, void *, int *vec, const void *state, const void *records)
{
	if (g_eye.on) { memcpy(vec, vec[1] ? g_eye.down : g_eye.right, 3 * sizeof(int)); return; }
	((FnDir)g_env.dir)(ballz, NULL, vec, state, records);
}

static int __fastcall on_lower(void *port, void *, void *block)
{
	if (g_eye.on) {
		int mood = norm(AT(block, OFF_Lash_LidFromBlock, int) - g_eye.lean), a = mood > 0 ? max(110, 128 - mood / 2) : min(-110, -128 - mood / 2);
		AT(block, OFF_Lash_BlockAngle, int) = norm(a + g_eye.lean);
	}
	return ((FnFill)g_env.fill)(port, NULL, block);
}

static int __fastcall on_side(void *port, void *, void *block)
{
	if (g_eye.on) { AT(block, OFF_Lash_BlockAngle, int) = norm(AT(block, OFF_Lash_BlockAngle, int) + g_eye.lean); g_st.covers++; }
	return ((FnFill)g_env.fill)(port, NULL, block);
}

static void __fastcall on_lashes(void *ballz, void *, bool right, const void *block, void *port, const void *state)
{
	Seen s; int turn = g_last.turn;
	if (abs(turn) <= 60) turn = max(-45, min(45, turn));
	if (g_last.state && g_last.state == state && g_last.ballz == ballz && g_last.frame == AT(state, OFF_Lash_Frame, int) && seen(&s, state, turn)) {
		g_st.lashes++; ((FnLash)g_env.lashes)(ballz, NULL, right, block, port, s.b);
		return;
	}
	((FnLash)g_env.lashes)(ballz, NULL, right, block, port, state);
}

bool lielash_install(const LieLashEnv &env, char *why, unsigned cap)
{
	int i, rel;
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.dir || !env.eyeball || !env.lashes || !env.fill || !env.babyVtable || !env.offState) return refuse(why, cap, "an engine function or the baby's table is missing");
	const void *to[LASH_SITES] = { env.eyeball, env.dir, env.dir, env.fill, env.fill, env.lashes, env.lashes, env.lashes, env.lashes };
	void *ours[LASH_SITES] = { (void *)on_eyeball, (void *)on_dir, (void *)on_dir, (void *)on_lower, (void *)on_side, (void *)on_lashes, (void *)on_lashes, (void *)on_lashes, (void *)on_lashes };
	for (i = 0; i < LASH_SITES; i++) {
		const BytePatch &p = env.site[i];
		if (!p.at || !p.stock || p.len != 5 || p.stock[0] != 0xE8) return refuse(why, cap, "site %d is not a `call rel32`", i);
		memcpy(&rel, p.stock + 1, 4);
		if (p.at + 5 + rel != to[i]) return refuse(why, cap, "site %d (%p) reaches %p, not %p", i, p.at, p.at + 5 + rel, to[i]);
	}
	g_env = env; memset(&g_st, 0, sizeof(g_st)); memset(&g_eye, 0, sizeof(g_eye)); memset(&g_last, 0, sizeof(g_last));
	for (i = 0; i < LASH_SITES; i++) {
		BytePatch &p = g_env.site[i];
		rel = (int)((unsigned char *)ours[i] - (p.at + 5)); p.wanted[0] = 0xE8; memcpy(p.wanted + 1, &rel, 4); p.installed = false;
		if (bytepatch_install(p, why, cap)) continue;
		while (--i >= 0) bytepatch_remove(g_env.site[i]);
		return false;
	}
	return g_on = true;
}

bool lielash_holds(char *why, unsigned cap)
{
	if (!g_on) return refuse(why, cap, "not installed");
	for (int i = 0; i < LASH_SITES; i++) if (!bytepatch_holds(g_env.site[i], why, cap)) return false;
	return true;
}

bool lielash_live(void) { return g_on && g_st.faults < 8; }
void lielash_stats(LieLashStats *out) { *out = g_st; }

void lielash_remove(void)
{
	if (!g_on) return;
	for (int i = LASH_SITES - 1; i >= 0; i--) bytepatch_remove(g_env.site[i]);
	g_on = false;
}
