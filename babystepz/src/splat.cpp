#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "splat.h"
#include "splat_pins.h"
#include "splatpal.h"
#include "dirt.h"

#define AT(p, off, T) (*(T *)((unsigned char *)(p) + (off)))
#define MAX_FAULTS    20u
#define PROBE         4096L
#define EDGE          0.85
#define MAX_ORDER     640
#define SHOWS         5.5
#define REREAD_MS     15000u
#define RETRY_MS      1000u
#define MAX_FAILS     3
#define MOVES         32
#define PAL_MS        2000u
#define MAX_SPOTS     8192
#define MAX_LITS      4

typedef int         (__fastcall *FnHit)(void *obj, void *, void *thrower);
typedef void        (__fastcall *FnDrawPaint)(void *ballz, void *, void *port, int ball, const void *block, const void *state, const void *points);
typedef const char *(__fastcall *FnCart)(void *ballz, void *, void *state);
typedef void        (__fastcall *FnRotate)(void *ballz, void *, long *vec, const void *state, int ball, const void *point);
typedef void       *(__fastcall *FnCtor)(void *self, void *);
typedef void       *(__fastcall *FnBlockCtor)(void *self, void *, int mode);
typedef int         (__fastcall *FnIsClothing)(void *linez, void *, int ball);
typedef void        (__fastcall *FnSetRemap)(void *tex, void *, int colour);

struct Splat { int ball, colour; signed char dir[3]; int oct, shape; unsigned at; unsigned char pb[SP_SIZEOF_PAINTBALL]; };
enum { K_ASK = 0,
       K_FREE,
       K_HAVE,
       K_MEMORY };
struct Baby {
	void *baby, *ballz; unsigned char guid[16]; unsigned scrubMs; int n; Splat s[SPLAT_MAX_EACH];
	int kept, fails; bool changed; unsigned next; unsigned char was[SPLAT_BLOCK];
	bool pal; unsigned palGen; unsigned char table[SPAL_BYTES];
};

static SplatEnv   g_env;
static bool       g_on = false, g_show = true;
static Baby       g_babies[SPLAT_MAX_BABIES];
static SplatStats g_st;
static struct { bool have; unsigned gen, next; unsigned char game[SPAL_BYTES], blob[SPAL_BYTES]; } g_pal;
static bool       g_saidOff;
static int        g_n = 1;
static unsigned   g_seed;

static int shape_of(int oct) { return g_n > 1 ? ((oct & 63) + ((oct >> 6) & 63)) % g_n : 0; }

static int chance(void)
{
	if (g_n < 2) return 0;
	if (g_env.chance) { int k = g_env.chance(g_n); return k < 0 ? 0 : k % g_n; }
	{
		unsigned h = g_seed = g_seed * 1664525u + 1013904223u + g_env.now();
		h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
		return (int)(h % (unsigned)g_n);
	}
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list a; va_start(a, fmt); _vsnprintf(why, cap - 1, fmt, a); why[cap - 1] = 0; va_end(a);
	return false;
}

static void fault(const char *where)
{
	if (++g_st.faults == 1) g_env.log("food splats: an exception while %s; that splat is skipped", where);
	if (g_st.faults == MAX_FAULTS) g_env.log("food splats: %u exceptions: no more splats this session (the game's own hit and drawing go on)", MAX_FAULTS);
}

bool splat_live(void) { return g_on && g_st.faults < MAX_FAULTS; }

static bool allowed(void)
{
	bool yes = !g_env.allowed || g_env.allowed();
	if (yes == g_saidOff) {
		g_saidOff = !yes;
		g_env.log(yes ? "food splats: Brightz is here now: splats are made and drawn"
		              : "food splats: OFF, because Brightz.toy is not in the game: no splat is made or drawn, and what a baby's save holds stays as it is");
	}
	return yes;
}

static void forget(Baby *b) { memset(b, 0, sizeof(*b)); }

void splat_show(bool on) { g_show = on; }

static Baby *find(void *baby)
{
	unsigned i;
	for (i = 0; i < SPLAT_MAX_BABIES; i++) if (g_babies[i].baby == baby) return &g_babies[i];
	return NULL;
}

int splat_count(void *baby) { Baby *b = baby ? find(baby) : NULL; return b ? b->n : 0; }

static bool ball_ok(int ball) { return ball >= 0 && (unsigned)ball < g_env.nBalls && g_env.ballOk[ball]; }

static bool ball_gone(void *ballz, int ball)
{
	int base = AT(ballz, SP_OFF_BASE_BALLS, int);
	return ball >= base && AT(ballz, SP_OFF_ADDED_ON + (ball - base) * 4, int) <= 0;
}

static void drop(Baby *b, int i) { memmove(&b->s[i], &b->s[i + 1], (b->n - i - 1) * sizeof(Splat)); b->n--; }

struct Seen { int ball, x, y, r; bool ok; const unsigned char *sheet; int row, w, h, sx, sy; };

typedef void      *(__fastcall *FnTexGet)(void *tex, void *);
typedef const int *(__fastcall *FnTexRect)(void *tex, void *, int *rect);

static void clear_picture(void *ballz, Seen *s)
{
	void **tex = AT(ballz, SP_OFF_BALL_TEXTURE, void **), *t, **vt; const unsigned char *tiled; const int *b, *snap; int rc[4], d = 2 * s->r - 1;
	if (!tex || !(t = tex[s->ball]) || !(tiled = AT(t, SP_OFF_TEX_TILED, const unsigned char *)) || !tiled[SP_OFF_TILED_CLEAR]) return;
	vt = *(void ***)t; b = ((FnTexRect)vt[SP_TEX_SLOT_RECT])(t, NULL, rc);
	s->w = b[2] - b[0]; s->h = b[3] - b[1]; s->row = (int)((FnTexGet)vt[SP_TEX_SLOT_ROW])(t, NULL);
	snap = (const int *)((char *)ballz + SP_OFF_BALL_SNAP + s->ball * SP_BALL_SNAP_STRIDE);
	s->sx = (s->w - d) / 2 + snap[0] * d / 128; s->sy = (s->h - d) / 2 + snap[1] * d / 128;
	s->sheet = s->w > 0 && s->h > 0 ? (const unsigned char *)((FnTexGet)vt[SP_TEX_SLOT_BITS])(t, NULL) : NULL;
}

static int look(void *ballz, void *state, const int *rect, Seen *s)
{
	const char *cart = ((FnCart)g_env.fnCartesian)(ballz, NULL, state), *pts, *linez = AT(ballz, SP_OFF_LINEZ, const char *); int i, n, k = 0, ox, oy;
	if (!cart || !linez) return 0;
	n = AT(linez, SP_OFF_ORDER_OWN, int) + AT(linez, SP_OFF_ORDER_ADDED, int);
	if (n < 1 || n > MAX_ORDER) return 0;
	pts = AT(cart, SP_OFF_CART_POINTS, const char *); ox = rect[0] - *(const short *)cart; oy = rect[1] - *(const short *)(cart + 2);
	for (i = n - 1; i >= 0; i--) {
		int ball = AT(ballz, SP_OFF_ORDER + i * 4, int), r;
		if (ball < 0 || ball >= n || ball_gone(ballz, ball) || linez[SP_OFF_OMITTED + ball]) continue;
		r = *(const short *)(cart + SP_OFF_CART_RADIUS + ball * 2);
		if (r < 1) continue;
		memset(&s[k], 0, sizeof(s[k])); s[k].ball = ball; s[k].r = r; s[k].ok = ball_ok(ball);
		if ((unsigned)ball >= g_env.nBalls) clear_picture(ballz, &s[k]);
		s[k].x = *(const short *)(pts + ball * SP_SIZEOF_POINT) + ox; s[k].y = *(const short *)(pts + ball * SP_SIZEOF_POINT + 2) + oy;
		k++;
	}
	return k;
}

static bool holds(const Seen &s, double x, double y) { return (x - s.x) * (x - s.x) + (y - s.y) * (y - s.y) <= (double)s.r * s.r; }

static bool hides(const Seen &s, double x, double y)
{
	int tx, ty;
	if (!holds(s, x, y)) return false;
	if (!s.sheet) return true;
	tx = s.sx + (int)floor(x) - (s.x - s.r); ty = s.sy + (s.y + s.r - 2) - (int)floor(y);
	tx = (tx % s.w + s.w) % s.w; ty = (ty % s.h + s.h) % s.h;
	return s.sheet[ty * s.row + tx] != SP_CLEAR;
}

static int shows(const Seen *s, int k, double x, double y, int span)
{
	static const double at[13][2] = { { 0, 0 }, { .5, 0 }, { .25, .433 }, { -.25, .433 }, { -.5, 0 }, { -.25, -.433 }, { .25, -.433 },
	                                  { 0, .85 }, { .736, .425 }, { .736, -.425 }, { 0, -.85 }, { -.736, -.425 }, { -.736, .425 } };
	double reach = s[k].r * g_env.size / 100.0; int i, j, n = 0;
	if (reach > span) reach = span;
	for (i = 0; i < 13; i++) {
		double px = x + at[i][0] * reach, py = y + at[i][1] * reach;
		if (!holds(s[k], px, py)) continue;
		for (j = 0; j < k && !hides(s[j], px, py); j++) ;
		n += j == k;
	}
	return (int)(n * 3.14159 * reach * reach / 13);
}

static bool pick(void *ballz, void *state, const int *rect, const int *pt, int span, int *ball, int *q)
{
	static Seen s[MAX_ORDER];
	int n = look(ballz, state, rect, s), k, i, j, best = 0; double bestD = 0; const int good = (int)(SHOWS / 13 * 3.14159 * span * span);
	for (k = 0; k < n; k++) {
		if (!s[k].ok || !holds(s[k], pt[0], pt[1])) continue;
		for (i = 0; i <= MOVES; i += 4) for (j = 0; j < (i ? 8 : 1); j++) {
			double dx = pt[0] + i * cos(j * 0.785398) - s[k].x, dy = pt[1] + i * sin(j * 0.785398) - s[k].y, d = sqrt(dx * dx + dy * dy), x, y; int px;
			if (d > EDGE * s[k].r) { dx *= EDGE * s[k].r / d; dy *= EDGE * s[k].r / d; }
			x = s[k].x + dx; y = s[k].y + dy; d = (x - pt[0]) * (x - pt[0]) + (y - pt[1]) * (y - pt[1]);
			if (best >= good && d >= bestD) continue;
			px = shows(s, k, x, y, span);
			if (px >= good ? best >= good && d >= bestD : px <= best) continue;
			best = px; bestD = d; *ball = s[k].ball; q[0] = (int)floor(x + 0.5); q[1] = (int)floor(y + 0.5);
		}
	}
	return best > 0;
}

static bool direction(void *ballz, void *state, const int *rect, int ball, const int *q, double *out)
{
	const char *cart = ((FnCart)g_env.fnCartesian)(ballz, NULL, state), *point;
	double r, tx, ty, tz, len, l[3], n; long col[3][3]; int i, x, y;
	if (!cart) return false;
	point = AT(cart, SP_OFF_CART_POINTS, const char *) + ball * SP_SIZEOF_POINT;
	x = *(const short *)point + rect[0] - *(const short *)cart;
	y = *(const short *)(point + 2) + rect[1] - *(const short *)(cart + 2);
	r = *(const short *)(cart + SP_OFF_CART_RADIUS + ball * 2);
	if (r < 1.0) return false;
	tx = q[0] - x; ty = q[1] - y; len = sqrt(tx * tx + ty * ty);
	if (len > EDGE * r) { tx *= EDGE * r / len; ty *= EDGE * r / len; }
	tz = -sqrt(r * r - tx * tx - ty * ty);
	for (i = 0; i < 3; i++) {
		memset(col[i], 0, sizeof(col[i])); col[i][i] = PROBE;
		((FnRotate)g_env.fnRotate)(ballz, NULL, col[i], state, ball, point);
	}
	for (i = 0; i < 3; i++) l[i] = (col[i][0] * tx + col[i][1] * ty + col[i][2] * tz) / PROBE;
	n = sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
	if (n < 1e-6) return false;
	for (i = 0; i < 3; i++) out[i] = l[i] / n * SP_DIR_LENGTH;
	return true;
}

static void make(unsigned char *pb, const double *d, int colour)
{
	unsigned char block[0x40];
	memset(pb, 0, SP_SIZEOF_PAINTBALL);
	((FnCtor)g_env.fnPaintCtor)(pb, NULL);
	AT(pb, SP_PB_SNAP, int) = 0; AT(pb, SP_PB_SNAP + 4, int) = 0;
	AT(pb, SP_PB_SIZE_SEEN, int) = -1; AT(pb, SP_PB_DIAMETER, int) = -1;
	AT(pb, SP_PB_LOOSE, unsigned char) = 0;
	AT(pb, SP_PB_GROUP, int) = -1;
	memset(block, 0, sizeof(block));
	((FnBlockCtor)g_env.fnBlockCtor)(block, NULL, 0);
	memcpy(pb + SP_PB_BLOCK, block, 0x1C);
	AT(pb, SP_PB_BLOCK + 0x1C, int) = -1;
	memset(pb + SP_PB_BLOCK + 0x20, 0, 0x20);
	memset(pb + 0x28, 0, 12);
	memcpy(pb + SP_PB_DIR, d, 3 * sizeof(double));
	AT(pb, SP_PB_PERCENT, int) = g_env.size;
	AT(pb, SP_PB_TEXTURE, int) = 0;
	AT(pb, SP_PB_COLOUR, int) = colour;
	AT(pb, SP_PB_BLOCK + 4, int) = colour;
	AT(pb, SP_PB_BLOCK + 8, int) = -1;
	AT(pb, SP_PB_BLOCK + 0xC, int) = 0;
}

static void place(Splat *s, int ball, const signed char *dir, int colour, int oct)
{
	double d[3], n = sqrt((double)dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]); int i;
	for (i = 0; i < 3; i++) { s->dir[i] = dir[i]; d[i] = dir[i] / n * SP_DIR_LENGTH; }
	s->ball = ball; s->colour = colour; s->oct = oct; s->shape = shape_of(oct); s->at = g_env.now();
	make(s->pb, d, colour);
}

static bool palettes(void)
{
	unsigned char game[SPAL_BYTES]; unsigned now = g_env.now();
	if (!g_env.paletteGame || !g_env.paletteBlob || !g_env.paletteBaby) return false;
	if (g_pal.have && (int)(now - g_pal.next) < 0) return true;
	g_pal.next = now + PAL_MS;
	if (!g_env.paletteGame(game)) return g_pal.have;
	if (g_pal.have && !memcmp(game, g_pal.game, sizeof(game))) return true;
	memcpy(g_pal.game, game, sizeof(game));
	if (!g_env.paletteBlob(g_pal.game, g_pal.blob)) memcpy(g_pal.blob, g_pal.game, sizeof(g_pal.blob));
	g_pal.have = true; g_pal.gen++;
	return true;
}

static bool hers(Baby *b)
{
	if (!palettes()) return false;
	if (b->pal && b->palGen == g_pal.gen) return true;
	if (!g_env.paletteBaby(b->baby, g_pal.game, b->table)) memcpy(b->table, g_pal.game, sizeof(b->table));
	b->pal = true; b->palGen = g_pal.gen;
	return true;
}

static bool garment(void *ballz, int ball)
{
	void *linez = AT(ballz, SP_OFF_LINEZ, void *);
	return g_env.fnIsClothing && linez && (((FnIsClothing)g_env.fnIsClothing)(linez, NULL, ball) & 0xFF) != 0;
}

static int shown(Baby *b, int ball, int index) { return spal_match(garment(b->ballz, ball) ? g_pal.game : b->table, g_pal.blob, index); }

enum { KEY_N = 3 + MAX_LITS, KEY_PB = 1 + MAX_LITS, KEY_SHAPE = 2 + MAX_LITS, SHADES = 10 };
struct Sheet {
	void *tex; bool ok, bad; int n, nLit, clear, fill; unsigned char lit[MAX_LITS], cls[MAX_SPOTS]; unsigned at[MAX_SPOTS];
	unsigned char *copy[SHADES]; int cur[SHADES][1 + MAX_LITS];
};
static Sheet g_sheet[SPLAT_SHAPES];

static unsigned char *pixels(void *tex) { return (unsigned char *)((FnTexGet)(*(void ***)tex)[SP_TEX_SLOT_BITS])(tex, NULL); }

static bool sheet(int shape, void *tex)
{
	Sheet &g = g_sheet[shape]; const unsigned char *art = g_env.art[shape];
	void **vt; const int *rc; int box[4], w, h, row, x, y, k; unsigned char *bits; unsigned side = g_env.artSide;
	if (!art || !side || !g_env.fnSetRemap) return false;
	if (g.tex == tex) return g.ok;
	memset(&g, 0, sizeof(g)); g.tex = tex; g.bad = true; g.clear = g.fill = -1;
	vt = *(void ***)tex; bits = pixels(tex);
	rc = ((FnTexRect)vt[SP_TEX_SLOT_RECT])(tex, NULL, box); w = rc[2] - rc[0]; h = rc[3] - rc[1]; row = (int)((FnTexGet)vt[SP_TEX_SLOT_ROW])(tex, NULL);
	if (!bits || w < (int)side || h < (int)side || w % side || h % side || row < w || w > 1024 || h > 1024) {
		g_env.log("food splats: splat picture %d's texture is %d by %d (a row is %d bytes), not the %u by %u picture tiled: that splat is drawn in a shade of the food's ramp, as before", shape, w, h, row, side, side);
		return false;
	}
	for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
		int a = art[(y % side) * side + x % side], c = 0;
		if ((a == SP_CLEAR) != (bits[y * row + x] == SP_CLEAR)) {
			g_env.log("food splats: splat picture %d's texture is not its picture at (%d, %d): that splat is drawn in a shade of the food's ramp, as before", shape, x, y);
			return false;
		}
		if (a == SP_CLEAR) { if (g.clear < 0) g.clear = y * row + x; continue; }
		if (a != SP_ART_SHADE) {
			for (k = 0; k < g.nLit && g.lit[k] != a; k++) ;
			if (k == g.nLit) { if (k == MAX_LITS) { g_env.log("food splats: splat picture %d has more than %d numbers beside the food's: drawn as before", shape, MAX_LITS); return false; } g.lit[g.nLit++] = (unsigned char)a; }
			c = 1 + k;
		}
		else if (g.fill < 0) g.fill = y * row + x;
		if (g.n == MAX_SPOTS) { g_env.log("food splats: splat picture %d's texture has more than %d pixels of it: drawn as before", shape, MAX_SPOTS); return false; }
		g.at[g.n] = (unsigned)(y * row + x); g.cls[g.n++] = (unsigned char)c;
	}
	if (g.fill < 0 || g.clear < 0) { g_env.log("food splats: splat picture %d has no pixel of the food's colour, or no clear one: drawn as before", shape); return false; }
	g.bad = false; g.ok = true;
	g_env.log("food splats: splat picture %d's texture is its picture tiled over %d by %d: %d pixels of it are written in the numbers that show the blob's colour on each baby", shape, w, h, g.n);
	return true;
}

static void key_of(Baby *b, int ball, int colour, int shape, int *key)
{
	const Sheet &g = g_sheet[shape]; const unsigned char *on = garment(b->ballz, ball) ? g_pal.game : b->table; int k;
	key[0] = spal_match(on, g_pal.blob, colour);
	for (k = 0; k < MAX_LITS; k++) {
		int a = k < g.nLit ? g.lit[k] : -1;
		key[1 + k] = a < 0 ? -1 : a >= SP_COLOR_FIRST ? spal_match(on, g_pal.blob, a) : g_env.tones ? spal_tone(on, g_pal.blob, colour, a - SP_ART_SHADE) : key[0];
	}
	key[KEY_PB] = key[0] >= SP_COLOR_FIRST && key[0] <= SP_COLOR_LAST ? key[0] : colour;
	key[KEY_SHAPE] = shape;
}

static bool write_sheet(void *tex, const int *key)
{
	Sheet &g = g_sheet[key[KEY_SHAPE]]; int i, shade = (key[KEY_PB] - SP_COLOR_FIRST) % SHADES; unsigned char *bits;
	((FnSetRemap)g_env.fnSetRemap)(tex, NULL, key[KEY_PB]);
	bits = pixels(tex);
	if (!bits || bits[g.clear] != SP_CLEAR || bits[g.fill] == SP_CLEAR) {
		g.ok = false; g.bad = true;
		g_env.log("food splats: the pixels the game draws a splat of colour %d from are not its picture (%d): nothing is written there, and those splats are drawn as before from now on", key[KEY_PB], key[KEY_SHAPE]);
		return false;
	}
	if (g.copy[shade] == bits && bits[g.fill] == key[0] && !memcmp(key, g.cur[shade], sizeof(g.cur[0]))) return true;
	for (i = 0; i < g.n; i++) bits[g.at[i]] = (unsigned char)key[g.cls[i]];
	g.copy[shade] = bits; memcpy(g.cur[shade], key, sizeof(g.cur[0]));
	return true;
}

static bool textures(void **tex, int *as)
{
	int k, first = -1;
	for (k = 0; k < g_n; k++) { tex[k] = g_env.texture(k); as[k] = k; if (tex[k] && first < 0) first = k; }
	if (first < 0) return false;
	for (k = 0; k < g_n; k++) if (!tex[k]) { tex[k] = tex[first]; as[k] = first; }
	return true;
}

int splat_shown(void *baby, int ball, int colour)
{
	Baby *b = baby ? find(baby) : NULL; void *tex[SPLAT_SHAPES]; int as[SPLAT_SHAPES], k; bool any = false;
	if (!b || !g_on) return -1;
	__try {
		if (!textures(tex, as)) return -1;
		for (k = 0; k < g_n; k++) any = sheet(as[k], tex[k]) || any;
		if (!any || !hers(b)) return -1;
		return shown(b, ball, colour);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

int splat_shape(void *baby, int i) { Baby *b = baby ? find(baby) : NULL; return b && i >= 0 && i < b->n ? b->s[i].shape : -1; }

static const unsigned char MAGIC[4] = { 0x4D, 0x7A, 0x53, 0x70 };

static unsigned fnv32(const unsigned char *p, unsigned n)
{
	unsigned h = 2166136261u, i;
	for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
	return h;
}

enum { TAG = 0xB, BITS_HEAD = 12, BITS_EACH = 28, OCT = 63 };

static unsigned get_bits(const unsigned char *p, int at, int n) { unsigned v = 0; int i; for (i = 0; i < n; i++) v |= (unsigned)((p[(at + i) >> 3] >> ((at + i) & 7)) & 1) << i; return v; }
static void     put_bits(unsigned char *p, int at, int n, unsigned v) { int i; for (i = 0; i < n; i++) { unsigned char m = (unsigned char)(1 << ((at + i) & 7)); if ((v >> i) & 1) p[(at + i) >> 3] |= m; else p[(at + i) >> 3] &= (unsigned char)~m; } }
static unsigned check6(const unsigned char *rec)
{
	unsigned char t[SPLAT_BLOCK]; unsigned h, c = 0;
	memcpy(t, rec, SPLAT_BLOCK); put_bits(t, 6, 6, 0);
	for (h = fnv32(t, SPLAT_BLOCK); h; h >>= 6) c ^= h & 63u;
	return c;
}
static double sgn(double v) { return v < 0 ? -1.0 : 1.0; }

static void oct_decode(int oct, signed char *dir);
static int oct_encode(double x, double y, double z, int want)
{
	double l = fabs(x) + fabs(y) + fabs(z), px, py, t; int u, v;
	if (!(l > 0)) { x = 0; y = 0; z = 1; l = 1; }
	px = x / l; py = y / l;
	if (z < 0) { t = px; px = (1 - fabs(py)) * sgn(t); py = (1 - fabs(t)) * sgn(py); }
	u = (int)floor((px + 1) * 0.5 * OCT + 0.5); v = (int)floor((py + 1) * 0.5 * OCT + 0.5);
	if (u < 0) u = 0; if (u > OCT) u = OCT; if (v < 0) v = 0; if (v > OCT) v = OCT;
	{
		double len = sqrt(x * x + y * y + z * z), best = -2; int du, dv, bu = u, bv = v;
		for (du = -1; du <= 1; du++) for (dv = -1; dv <= 1; dv++) {
			int cu = u + du, cv = dv + v; signed char d[3]; double dot;
			if (cu < 0 || cu > OCT || cv < 0 || cv > OCT || (want >= 0 && shape_of(cu | (cv << 6)) != want)) continue;
			oct_decode(cu | (cv << 6), d);
			dot = (x * d[0] + y * d[1] + z * d[2]) / (len * sqrt((double)d[0] * d[0] + (double)d[1] * d[1] + (double)d[2] * d[2]));
			if (dot > best) { best = dot; bu = cu; bv = cv; }
		}
		u = bu; v = bv;
	}
	return u | (v << 6);
}
static void oct_decode(int oct, signed char *dir)
{
	double px = (oct & 63) / (double)OCT * 2 - 1, py = ((oct >> 6) & 63) / (double)OCT * 2 - 1, pz = 1 - fabs(px) - fabs(py), t, n; int i; double d[3];
	if (pz < 0) { t = px; px = (1 - fabs(py)) * sgn(t); py = (1 - fabs(t)) * sgn(py); }
	n = sqrt(px * px + py * py + pz * pz); d[0] = px / n; d[1] = py / n; d[2] = pz / n;
	for (i = 0; i < 3; i++) dir[i] = (signed char)floor(d[i] * 127 + 0.5);
}

void splat_dir_round(signed char dir[3]) { oct_decode(oct_encode(dir[0], dir[1], dir[2], -1), dir); }

static bool pack_oct(const SplatSaved *s, const int *oct, int n, unsigned char *out)
{
	int i;
	if (n < 1 || n > SPLAT_KEEP) return false;
	for (i = 0; i < n; i++) if (s[i].ball < 0 || s[i].ball > 255 || s[i].colour < SP_COLOR_FIRST || s[i].colour > SP_COLOR_LAST) return false;
	memset(out, 0, SPLAT_BLOCK);
	put_bits(out, 0, 4, TAG); put_bits(out, 4, 2, (unsigned)n);
	for (i = 0; i < n; i++) {
		int at = BITS_HEAD + BITS_EACH * i;
		put_bits(out, at, 8, (unsigned)s[i].ball); put_bits(out, at + 8, 8, (unsigned)s[i].colour); put_bits(out, at + 16, 12, (unsigned)oct[i]);
	}
	put_bits(out, 6, 6, check6(out));
	return true;
}

bool splat_rec_pack(const SplatSaved *s, int n, unsigned char out[SPLAT_BLOCK])
{
	int oct[SPLAT_KEEP], i;
	if (n < 1 || n > SPLAT_KEEP) return false;
	for (i = 0; i < n; i++) oct[i] = oct_encode(s[i].dir[0], s[i].dir[1], s[i].dir[2], -1);
	return pack_oct(s, oct, n, out);
}

static int unpack_oct(const unsigned char *in, SplatSaved *out, int *oct)
{
	int n, i;
	if (get_bits(in, 0, 4) != TAG || get_bits(in, 6, 6) != check6(in)) return -1;
	n = (int)get_bits(in, 4, 2);
	if (n < 1 || n > SPLAT_KEEP) return -1;
	for (i = BITS_HEAD + BITS_EACH * n; i < SPLAT_BLOCK * 8; i++) if (get_bits(in, i, 1)) return -1;
	for (i = 0; i < n; i++) {
		int at = BITS_HEAD + BITS_EACH * i;
		out[i].ball = (int)get_bits(in, at, 8); out[i].colour = (int)get_bits(in, at + 8, 8); oct[i] = (int)get_bits(in, at + 16, 12);
		if (out[i].colour < SP_COLOR_FIRST || out[i].colour > SP_COLOR_LAST) return -1;
		oct_decode(oct[i], out[i].dir);
	}
	return n;
}

int splat_rec_unpack(const unsigned char in[SPLAT_BLOCK], SplatSaved out[SPLAT_KEEP]) { int oct[SPLAT_KEEP]; return unpack_oct(in, out, oct); }

int splat_rec_unpack_old(const unsigned char in[SPLAT_OLD_BLOCK], SplatSaved *out, int cap)
{
	unsigned h; int i, n = in[5], from;
	memcpy(&h, in + SPLAT_OLD_BLOCK - 4, 4);
	if (memcmp(in, MAGIC, 4) || in[4] != 1 || !n || n > SPLAT_MAX_EACH || in[6] || in[7] || h != fnv32(in, SPLAT_OLD_BLOCK - 4)) return -1;
	for (i = 0; i < n; i++) if (in[9 + 5 * i] < SP_COLOR_FIRST || in[9 + 5 * i] > SP_COLOR_LAST || (!in[10 + 5 * i] && !in[11 + 5 * i] && !in[12 + 5 * i])) return -1;
	for (i = 8 + 5 * n; i < (int)SPLAT_OLD_BLOCK - 4; i++) if (in[i]) return -1;
	from = n > cap ? n - cap : 0;
	for (i = from; i < n; i++) { const unsigned char *p = in + 8 + 5 * i; out[i - from].ball = p[0]; out[i - from].colour = p[1]; memcpy(out[i - from].dir, p + 2, 3); }
	return n - from;
}

static void encode(const Baby *b, unsigned char *out)
{
	SplatSaved s[SPLAT_KEEP]; int oct[SPLAT_KEEP], i, from = b->n > SPLAT_KEEP ? b->n - SPLAT_KEEP : 0;
	for (i = from; i < b->n; i++) { s[i - from].ball = b->s[i].ball; s[i - from].colour = b->s[i].colour; memcpy(s[i - from].dir, b->s[i].dir, 3); oct[i - from] = b->s[i].oct; }
	pack_oct(s, oct, b->n - from, out);
}

static void take(Baby *b, const SplatSaved *in, const int *oct, int n)
{
	Splat had[SPLAT_MAX_EACH]; int nHad = b->kept == K_ASK ? b->n : 0, i;
	memcpy(had, b->s, sizeof(had)); b->n = 0;
	i = n + nHad > g_env.max ? n + nHad - g_env.max : 0;
	for (; i < n + nHad; i++) {
		if (i >= n) b->s[b->n++] = had[i - n];
		else if (ball_ok(in[i].ball)) place(&b->s[b->n++], in[i].ball, in[i].dir, in[i].colour, oct[i]);
	}
	b->changed = nHad > 0; g_st.loaded += n;
	if (g_st.loaded - n < 24) g_env.log("food splats: baby %p has %d from her save", b->baby, n);
}

static void memory_only(Baby *b, const char *why)
{
	b->kept = K_MEMORY; b->changed = false;
	if (g_st.memOnly++ < 5) g_env.log("food splats: baby %p's last for this session only, nothing of them is saved: %s", b->baby, why);
}

static void save(Baby *b)
{
	unsigned char rec[SPLAT_BLOCK]; int i;
	if (!b->changed || (b->kept != K_FREE && b->kept != K_HAVE)) return;
	if (!b->n && b->kept == K_FREE) { b->changed = false; return; }
	if (b->n) encode(b, rec);
	else for (i = 0; i < (int)SPLAT_ALLELES; i++) { int *a = (int *)(rec + i * TS_BYTES_PER_ALLELE); a[0] = TS_STOCK_CENTRE; a[1] = TS_STOCK_RANGE; a[2] = TS_STOCK_WEIGHT; }
	if (g_env.spanWrite(b->baby, SPLAT_FIRST, SPLAT_ALLELES, b->kept == K_HAVE ? b->was : NULL, rec)) {
		memcpy(b->was, rec, sizeof(rec)); b->kept = b->n ? K_HAVE : K_FREE;
		b->changed = false; b->fails = 0; b->next = g_env.now() + REREAD_MS; g_st.writes++;
		return;
	}
	g_st.writeBad++; b->next = g_env.now() + RETRY_MS;
	if (++b->fails >= MAX_FAILS) memory_only(b, "three writes in a row did not take");
}

static bool move_old(Baby *b, SplatSaved *s, int *oct, int *n, unsigned char *in)
{
	unsigned char old[SPLAT_OLD_BLOCK], now[SPLAT_OLD_BLOCK]; bool flags = false; int i; TaSpan r = g_env.spanRead(b->baby, SPLAT_FIRST, SPLAT_OLD_ALLELES, old, &flags);
	if (r != SPAN_DATA || !flags || (*n = splat_rec_unpack_old(old, s, SPLAT_KEEP)) < 0) { memory_only(b, "something that is not a record of hers is where it would be"); return false; }
	for (i = 0; i < *n; i++) { oct[i] = oct_encode(s[i].dir[0], s[i].dir[1], s[i].dir[2], -1); oct_decode(oct[i], s[i].dir); }
	for (i = 0; i < (int)SPLAT_OLD_ALLELES; i++) { int *a = (int *)(now + i * TS_BYTES_PER_ALLELE); a[0] = TS_STOCK_CENTRE; a[1] = TS_STOCK_RANGE; a[2] = TS_STOCK_WEIGHT; }
	pack_oct(s, oct, *n, now);
	if (!g_env.spanWrite(b->baby, SPLAT_FIRST, SPLAT_OLD_ALLELES, old, now)) { g_st.writeBad++; memory_only(b, "her old record (alleles 3..10) could not be made the one-allele record"); return false; }
	memcpy(in, now, SPLAT_BLOCK); g_st.moved++; g_st.writes++;
	if (g_st.moved <= 5) g_env.log("food splats: baby %p: her old record (%d kept of alleles 3..10) is now one allele (3); alleles 4..10 are as the game made them", b->baby, *n);
	return true;
}

static void sync(Baby *b, bool now)
{
	unsigned char in[SPLAT_BLOCK]; bool flags = false; TaSpan r;
	if (b->kept == K_MEMORY || (!now && (int)(g_env.now() - b->next) < 0)) return;
	if (!g_env.access()) { memory_only(b, "the genome access is not up"); return; }
	r = g_env.spanRead(b->baby, SPLAT_FIRST, SPLAT_ALLELES, in, &flags);
	if (r == SPAN_UNREADY) { b->next = g_env.now() + RETRY_MS; return; }
	if (r == SPAN_FAIL) { memory_only(b, "her genome is not the shape the pins describe"); return; }
	b->next = g_env.now() + REREAD_MS;
	if (r == SPAN_STOCK) {
		if (b->kept == K_HAVE) { b->n = 0; b->changed = false; }
		b->kept = K_FREE;
	}
	else if (!flags) { memory_only(b, "the allele where it would be has changed flags: somebody else's"); return; }
	else if (b->kept != K_HAVE || memcmp(in, b->was, sizeof(in))) {
		SplatSaved s[SPLAT_KEEP]; int oct[SPLAT_KEEP], n = unpack_oct(in, s, oct);
		if (n < 0 && !move_old(b, s, oct, &n, in)) return;
		take(b, s, oct, n); memcpy(b->was, in, sizeof(in)); b->kept = K_HAVE;
	}
	save(b);
}

static Baby *slot_for(void *baby, void *ballz)
{
	const unsigned char *guid = (const unsigned char *)baby + g_env.offGuid; unsigned i, now = g_env.now(), age, worst = 0; Baby *b = find(baby), *old = NULL; int k;
	if (b && !memcmp(b->guid, guid, sizeof(b->guid))) {
		if (b->ballz != ballz) { b->ballz = ballz; b->next = now; b->pal = false; for (k = 0; k < b->n; k++) { unsigned at = b->s[k].at; place(&b->s[k], b->s[k].ball, b->s[k].dir, b->s[k].colour, b->s[k].oct); b->s[k].at = at; } }
		return b;
	}
	if (b) forget(old = b);
	for (i = 0; i < SPLAT_MAX_BABIES && !old; i++) if (!g_babies[i].baby) old = &g_babies[i];
	for (i = 0; i < SPLAT_MAX_BABIES && !old; i++) if (!g_babies[i].n) old = &g_babies[i];
	if (!old)
		for (i = 0; i < SPLAT_MAX_BABIES; i++) {
			Baby *c = &g_babies[i];
			age = now - c->s[c->n - 1].at;
			if (!old || age > worst) { old = c; worst = age; }
		}
	forget(old); old->baby = baby; old->ballz = ballz; memcpy(old->guid, guid, sizeof(old->guid)); old->next = now;
	if (!g_env.save) old->kept = K_MEMORY;
	return old;
}

static void splat_hit(void *baby, void *blob, const int *pt, const int *rect)
{
	void *ballz, *state, *tex[SPLAT_SHAPES]; int q[2], ball = -1, colour, shape, as[SPLAT_SHAPES]; double d[3]; signed char dir[3]; Baby *b;
	g_st.hits++;
	if (*(void ***)baby != g_env.babyVtable || !(ballz = AT(baby, SP_OFF_BABY_BALLZ, void *))) { g_st.refused++; return; }
	if (!textures(tex, as)) { g_st.refused++; return; }
	state = (char *)baby + SP_OFF_BABY_STATE;
	shape = chance();
	if (!pick(ballz, state, rect, pt, g_env.reach[as[shape]], &ball, q) || !direction(ballz, state, rect, ball, q, d)) {
		if (g_st.missed++ < 3) g_env.log("food splats: baby %p, the blob at (%d, %d) of her %dx%d picture: none of her own ballz shows there, no splat", baby, pt[0] - rect[0], pt[1] - rect[1], rect[2] - rect[0], rect[3] - rect[1]);
		return;
	}
	colour = AT(blob, SP_OFF_BLOB_COLOUR, int);
	if (colour < SP_COLOR_FIRST || colour > SP_COLOR_LAST) colour = SP_ART_GREEN;
	b = slot_for(baby, ballz); sync(b, true);
	if (b->n >= g_env.max) { drop(b, 0); g_st.replaced++; }
	{ int oct = oct_encode(d[0], d[1], d[2], g_n > 1 ? shape : -1); oct_decode(oct, dir);
	  place(&b->s[b->n++], ball, dir, colour, oct); }
	b->changed = true; g_st.splats++; g_st.shape[shape]++; save(b);
	if (g_st.splats <= 8) {
		int in = splat_shown(baby, ball, colour); char how[80];
		if (in < 0) strcpy(how, "drawn as a shade of its ramp");
		else if (in == colour) strcpy(how, "drawn in that number: her palette has the blob's colour there");
		else _snprintf(how, sizeof(how) - 1, "drawn in %d, the nearest of her palette", in), how[sizeof(how) - 1] = 0;
		g_env.log("food splats: baby %p, the blob at (%d, %d) of her %dx%d picture, the splat at (%d, %d) on ball %d, picture %d of %d, colour %d (%s), the way (%.2f, %.2f, %.2f); she has %d", baby,
		          pt[0] - rect[0], pt[1] - rect[1], rect[2] - rect[0], rect[3] - rect[1], q[0] - rect[0], q[1] - rect[1], ball, shape, g_n, colour, how, d[0], d[1], d[2], b->n);
	}
}

static int __cdecl hit_c(void *obj, void *thrower, const char *frame)
{
	int r = ((FnHit)g_env.fnHit)(obj, NULL, thrower);
	if (splat_live() && g_show && !allowed()) g_st.noBrightz++;
	else if (splat_live() && g_show) {
		__try {
			splat_hit((char *)obj - SP_HIT_VICTIM_OFF, *(void *const *)(frame + SP_EBP_BLOB), *(const int *const *)(frame + SP_EBP_POINT),
			          *(const int *const *)(frame + SP_EBP_RECT));
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { fault("putting a splat on a baby"); }
	}
	return r;
}

static __declspec(naked) void on_hit(void)
{
	__asm {
		mov  eax, [esp + 4]
		push ebp
		push eax
		push ecx
		call hit_c
		add  esp, 12
		ret  4
	}
}

static void draw(Baby *b, void *ballz, void *port, int ball, const void *block, const void *state, const void *points)
{
	unsigned char pbs[SPLAT_MAX_EACH][SP_SIZEOF_PAINTBALL]; int idx[SPLAT_MAX_EACH], key[SPLAT_MAX_EACH][KEY_N], as[SPLAT_SHAPES], n = 0, i, from, to, *snap; void *list[SPLAT_SHAPES];
	char *linez, *slot; void *hadData, **hadList; int hadCount, hadTexCount; bool lent = false, known[SPLAT_SHAPES], mine;
	for (i = 0; i < b->n; i++) if (b->s[i].ball == ball) { idx[n] = i; memcpy(pbs[n], b->s[i].pb, SP_SIZEOF_PAINTBALL); n++; }
	if (!n || !textures(list, as)) return;
	for (mine = false, i = 0; i < g_n; i++) mine = (known[i] = as[i] == i && sheet(i, list[i])) || mine;
	if (mine) mine = hers(b);
	for (i = 0; i < n; i++) {
		int c = b->s[idx[i]].colour, shape = as[b->s[idx[i]].shape < g_n ? b->s[idx[i]].shape : 0];
		if (mine && known[shape]) { key_of(b, ball, c, shape, key[i]); c = key[i][KEY_PB]; }
		else memset(key[i], 0xFF, sizeof(key[i]));
		AT(pbs[i], SP_PB_COLOUR, int) = c; AT(pbs[i], SP_PB_BLOCK + 4, int) = c; AT(pbs[i], SP_PB_TEXTURE, int) = shape;
	}
	snap = AT(block, SP_BLOCK_SNAP, void *) ? (int *)((char *)ballz + SP_OFF_BALL_SNAP + ball * SP_BALL_SNAP_STRIDE) : NULL;
	for (i = 0; i < n; i++) { AT(pbs[i], SP_PB_SNAP, int) = snap ? -snap[0] : 0; AT(pbs[i], SP_PB_SNAP + 4, int) = snap ? -snap[1] : 0; }
	linez = AT(ballz, SP_OFF_LINEZ, char *);
	if (!linez) return;
	slot = linez + ball * SP_PAINT_STRIDE;
	hadData = AT(slot, SP_OFF_PAINT_DATA, void *); hadCount = AT(slot, SP_OFF_PAINT_COUNT, int);
	hadList = AT(linez, SP_OFF_TEXLIST, void **); hadTexCount = AT(linez, SP_OFF_TEXCOUNT, int);
	__try {
		AT(linez, SP_OFF_TEXLIST, void **) = list; AT(linez, SP_OFF_TEXCOUNT, int) = g_n;
		lent = true;
		for (from = 0; from < n; from = to) {
			for (to = from + 1; to < n && !memcmp(key[to], key[from], sizeof(key[0])); to++) ;
			if (key[from][0] >= 0 && write_sheet(list[key[from][KEY_SHAPE]], key[from])) g_st.recoloured += to - from; else g_st.plain += to - from;
			AT(slot, SP_OFF_PAINT_DATA, void *) = pbs[from]; AT(slot, SP_OFF_PAINT_COUNT, int) = to - from;
			((FnDrawPaint)g_env.fnDrawPaint)(ballz, NULL, port, ball, block, state, points);
		}
		if (!g_st.draws++) g_env.log("food splats: the game has drawn the first one, on ball %d (%d there)", ball, n);
	}
	__finally {
		if (lent) {
			AT(slot, SP_OFF_PAINT_DATA, void *) = hadData; AT(slot, SP_OFF_PAINT_COUNT, int) = hadCount;
			AT(linez, SP_OFF_TEXLIST, void **) = hadList; AT(linez, SP_OFF_TEXCOUNT, int) = hadTexCount;
		}
	}
	for (i = 0; i < n; i++) memcpy(b->s[idx[i]].pb, pbs[i], SP_SIZEOF_PAINTBALL);
}

static Baby *baby_of(void *ballz)
{
	unsigned i;
	for (i = 0; i < SPLAT_MAX_BABIES; i++) {
		Baby *b = &g_babies[i];
		if (b->ballz != ballz || !b->n) continue;
		__try {
			if (*(void ***)b->baby != g_env.babyVtable) { forget(b); return NULL; }
			if (AT(b->baby, SP_OFF_BABY_BALLZ, void *) != ballz) return NULL;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { forget(b); return NULL; }
		return b;
	}
	return NULL;
}

static void __fastcall on_paint(void *ballz, void *, void *port, int ball, const void *block, const void *state, const void *points)
{
	Baby *b;
	char *linez = AT(ballz, SP_OFF_LINEZ, char *);
	if (linez && AT(linez + ball * SP_PAINT_STRIDE, SP_OFF_PAINT_COUNT, int) > 0)
		((FnDrawPaint)g_env.fnDrawPaint)(ballz, NULL, port, ball, block, state, points);
	if (!splat_live() || !g_show || !(b = baby_of(ballz)) || !allowed()) return;
	__try { draw(b, ballz, port, ball, block, state, points); }
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("drawing a splat"); }
}

void splat_tick(void *baby)
{
	Baby *b; int i; unsigned now;
	if (!splat_live() || !baby || !allowed()) return;
	__try {
		void *ballz = AT(baby, SP_OFF_BABY_BALLZ, void *);
		if (*(void ***)baby != g_env.babyVtable || !ballz) { if ((b = find(baby)) != NULL) forget(b); return; }
		if (!g_env.save && !find(baby)) return;
		b = slot_for(baby, ballz); sync(b, false);
		if (!g_env.lastS) return;
		for (now = g_env.now(), i = b->n - 1; i >= 0; i--) if (now - b->s[i].at >= (unsigned)g_env.lastS * 1000u) { drop(b, i); g_st.expired++; b->changed = true; }
		save(b);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("looking after a baby's splats"); }
}

void splat_washed(void *baby, int how, unsigned ms)
{
	Baby *b; int had;
	if (!splat_live() || !baby || !(b = find(baby)) || !b->n || !allowed()) return;
	__try {
		had = b->n;
		if (how == DS_BATH && g_env.bath) {
			g_st.washed += b->n; b->n = 0; b->scrubMs = 0;
			g_env.log("food splats: baby %p had a bath: %d splat%s off", baby, had, had == 1 ? "" : "s");
		}
		else if (how == DS_SCRUB && g_env.scrub) {
			b->scrubMs += ms;
			while (b->n && b->scrubMs >= (unsigned)g_env.scrubS * 1000u) { b->scrubMs -= (unsigned)g_env.scrubS * 1000u; drop(b, 0); g_st.scrubbed++; }
			if (!b->n) b->scrubMs = 0;
		}
		if (b->n != had) { b->changed = true; save(b); }
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { fault("washing a baby's splats off"); }
}

bool splat_install(const SplatEnv &env, char *why, unsigned cap)
{
	static const int order[3] = { 0, 2, 1 };
	const unsigned char stockLen[3] = { 5, 2, 5 }; const void *to[3] = { env.fnHit, NULL, env.fnDrawPaint }; int i, j, k, rel;
	if (g_on) return refuse(why, cap, "already installed");
	if (!env.fnHit || !env.fnDrawPaint || !env.fnCartesian || !env.fnRotate || !env.fnPaintCtor || !env.fnBlockCtor || !env.babyVtable ||
	    !env.ballOk || !env.nBalls || !env.texture || !env.now || !env.log) return refuse(why, cap, "an engine function or a callback is missing");
	if (!env.offGuid || (env.save && (!env.spanRead || !env.spanWrite || !env.access))) return refuse(why, cap, "her GUID or the genome access is missing");
	if (env.size < 10 || env.size > 200) return refuse(why, cap, "splat_size %d is not 10..200", env.size);
	if (env.max < 1 || env.max > SPLAT_MAX_EACH) return refuse(why, cap, "splat_max %d is not 1..%d", env.max, SPLAT_MAX_EACH);
	if (env.scrubS < 1 || env.scrubS > 60) return refuse(why, cap, "splat_scrub_s %d is not 1..60", env.scrubS);
	if (env.lastS < 0 || env.lastS > 86400) return refuse(why, cap, "splat_last_s %d is not 0..86400", env.lastS);
	for (i = 0; i < 3; i++) {
		const BytePatch &p = env.site[i];
		if (!p.at || !p.stock || p.len != stockLen[i]) return refuse(why, cap, "site %d is not %u bytes", i, stockLen[i]);
		if (i == 1) { if (p.stock[0] != 0x7E) return refuse(why, cap, "site 1 is not a `jle rel8`"); continue; }
		if (p.stock[0] != 0xE8) return refuse(why, cap, "site %d is not a `call rel32`", i);
		memcpy(&rel, p.stock + 1, 4);
		if (p.at + 5 + rel != to[i]) return refuse(why, cap, "site %d (%p) reaches %p, not %p", i, p.at, p.at + 5 + rel, to[i]);
	}
	if (env.site[1].at + 2 + (signed char)env.site[1].stock[1] != env.site[2].at + 5) return refuse(why, cap, "the `jle` does not jump over the paint-ball call");
	if (env.shapes < 0 || env.shapes > SPLAT_SHAPES) return refuse(why, cap, "%d splat pictures, not 1..%d", env.shapes, SPLAT_SHAPES);
	for (i = 0; i < (env.shapes ? env.shapes : 1); i++) if (env.reach[i] < 1 || env.reach[i] > 64) return refuse(why, cap, "splat picture %d reaches %d pixels from its middle, not 1..64", i, env.reach[i]);
	if (env.art[0] && (env.artSide < 8 || env.artSide > 256)) return refuse(why, cap, "the splat picture is %u wide, not 8..256", env.artSide);
	g_env = env; memset(g_babies, 0, sizeof(g_babies)); memset(&g_st, 0, sizeof(g_st)); memset(&g_pal, 0, sizeof(g_pal)); memset(&g_sheet, 0, sizeof(g_sheet)); g_saidOff = false;
	g_n = env.shapes ? env.shapes : 1; g_seed = env.now() * 2246822519u + 0x9E3779B9u;
	for (k = 0; k < 3; k++) {
		BytePatch &p = g_env.site[i = order[k]];
		if (i == 1) { p.wanted[0] = 0x90; p.wanted[1] = 0x90; }
		else { rel = (int)((const unsigned char *)(i ? (const void *)on_paint : (const void *)on_hit) - (p.at + 5)); p.wanted[0] = 0xE8; memcpy(p.wanted + 1, &rel, 4); }
		p.installed = false;
		if (bytepatch_install(p, why, cap)) continue;
		for (j = k - 1; j >= 0; j--) bytepatch_remove(g_env.site[order[j]]);
		return false;
	}
	return g_on = true;
}

bool splat_holds(char *why, unsigned cap)
{
	int i;
	if (!g_on) return refuse(why, cap, "not installed");
	for (i = 0; i < 3; i++) if (!bytepatch_holds(g_env.site[i], why, cap)) return false;
	return true;
}

void splat_stats(SplatStats *out) { *out = g_st; }

void splat_remove(void)
{
	if (!g_on) return;
	bytepatch_remove(g_env.site[1]); bytepatch_remove(g_env.site[2]); bytepatch_remove(g_env.site[0]);
	g_on = false; memset(g_babies, 0, sizeof(g_babies));
}
