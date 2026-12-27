#include <windows.h>
#include <intrin.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "brightz_addrs.h"
#include "bzpng.h"
#include "brightz_settings.h"
#include "brightz_night.h"

unsigned char *g_bzBase = NULL;

static char g_gameDir[MAX_PATH];
static char g_logPath[MAX_PATH];
static LONG g_initDone = 0;

#define BZT_WINDOW_S  5
#define BZT_MAX_DEPTH 64

enum {
    BZT_OUTSIDE = 0,
    BZT_ENGINE,
    BZT_LOG,
    BZT_SCREENBLIT,
    BZT_MEMCHECK,
    BZT_FIRST_OURS,
    BZT_STAGEDRAW = BZT_FIRST_OURS,
    BZT_DRAWSPRITES, BZT_BABYDRAW, BZT_BALLZFRAME, BZT_CAPTURE,
    BZT_SETBALLTEX, BZT_FILLCIRCLE, BZT_DODRAWLINE, BZT_DODRAWPOLY,
    BZT_XDRAWLINE, BZT_PAINTBALLZ, BZT_EYEBALL, BZT_FILM, BZT_FILLPORT,
    BZT_COPYBITS, BZT_COMPOSITE,
    BZT_BF_FIRST,
    BZT_BF_SETUP = BZT_BF_FIRST, BZT_BF_SEED, BZT_BF_CLOTHBEGIN, BZT_BF_AROUND,
    BZT_BF_OUTSIDE, BZT_BF_SIL, BZT_BF_DILATE, BZT_BF_CLIP, BZT_BF_CLAIM,
    BZT_BF_AFTER, BZT_BF_PROOF,
    BZT_BF_LAST = BZT_BF_PROOF,
    BZT_SD_FIRST,
    BZT_SD_PRE = BZT_SD_FIRST, BZT_SD_SNAPSHOT, BZT_SD_CARRY, BZT_SD_OPEN,
    BZT_SD_COMPARE, BZT_SD_AFTER, BZT_SD_PROOF,
    BZT_SD_LAST = BZT_SD_PROOF,
    BZT_COUNT
};

static const char *const g_bztName[BZT_COUNT] = {
    "outside any hook", "the engine", "the log", "the screen blit",
    "Windows answering a memory check", "XStage::Draw", "XStage::DrawSprites", "BabySprite::Draw",
    "XBallz::DisplayBallzFrame", "her layers (capture_layers)",
    "XBallz::SetBallTextureInfo", "XDrawPort::XFillCircleEx",
    "XBallz::DoDrawLine", "XBallz::DoDrawPolygon", "XDrawPort::XDrawLine",
    "XBallz::DrawPaintBallz", "XBallz::DrawEyeball",
    "Filmstrip::DrawFilmstripImage", "XStage::FillDrawPort",
    "XDrawPort::XCopyBits", "the composite (composite_frame)",
    "  DisplayBallzFrame: setup, scratch port",
    "  DisplayBallzFrame: seeding her clone",
    "  DisplayBallzFrame: cloth_begin",
    "  DisplayBallzFrame: around the render",
    "  DisplayBallzFrame: scan outside her rect",
    "  DisplayBallzFrame: emboss, footprint",
    "  DisplayBallzFrame: growing the silhouette",
    "  DisplayBallzFrame: clip to the silhouette",
    "  DisplayBallzFrame: claim her rect",
    "  DisplayBallzFrame: after the claim",
    "  DisplayBallzFrame: the 1-in-64 proof",
    "  XStage::Draw: owner, checks",
    "  XStage::Draw: snapshot",
    "  XStage::Draw: carry",
    "  XStage::Draw: open layer, nested",
    "  XStage::Draw: compare",
    "  XStage::Draw: after the compare",
    "  XStage::Draw: the 1-in-64 proof"
};

static int g_bztOn = 0;
static DWORD g_bztThread = 0;
static __int64 g_bztFreq = 0, g_bztWindow = 0;
static __int64 g_bztLast = 0, g_bztWinStart = 0;
static __int64 g_bztTicks[BZT_COUNT];
static unsigned g_bztCalls[BZT_COUNT];
static unsigned char g_bztStack[BZT_MAX_DEPTH];
static int g_bztDepth = 0;
static unsigned g_bztReads = 0;
static double g_bztReadNs = 0.0;

static __int64 g_bztStart[BZT_MAX_DEPTH];
static __int64 g_bztWorst[BZT_COUNT];
static __int64 g_bztLastFrame = 0, g_bztLastPresent = 0;
static __int64 g_bztGapFrame = 0, g_bztGapPresent = 0, g_bztGapOutside = 0;
static __int64 g_bztCpuThread = 0, g_bztCpuThreadK = 0, g_bztCpuProc = 0;
static __int64 g_bztCpuSysBusy = 0, g_bztCpuSysAll = 0;
static unsigned g_bztCpus = 0;

static __int64 bzt_now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    g_bztReads++;
    return t.QuadPart;
}

static __int64 bzt_ft(const FILETIME *ft)
{
    return ((__int64)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
}

static void bzt_cpu_read(__int64 *thr, __int64 *thrK, __int64 *proc,
                         __int64 *sysBusy, __int64 *sysAll)
{
    FILETIME c, e, k, u, idle;
    *thr = *thrK = *proc = *sysBusy = *sysAll = 0;
    if (GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u)) {
        *thrK = bzt_ft(&k);
        *thr = *thrK + bzt_ft(&u);
    }
    if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u))
        *proc = bzt_ft(&k) + bzt_ft(&u);
    if (GetSystemTimes(&idle, &k, &u)) {
        *sysAll = bzt_ft(&k) + bzt_ft(&u);
        *sysBusy = *sysAll - bzt_ft(&idle);
    }
}

static void bzt_tick(void);

static int bzt_enter(int r, int bind)
{
    __int64 now;
    DWORD me;
    int d;
    if (!g_bztOn) return -1;
    me = GetCurrentThreadId();
    if (me != g_bztThread) {
        if (!bind || g_bztThread) return -1;
        g_bztThread = me;
        bzt_cpu_read(&g_bztCpuThread, &g_bztCpuThreadK, &g_bztCpuProc,
                     &g_bztCpuSysBusy, &g_bztCpuSysAll);
    }
    if (g_bztDepth == 0 && r != BZT_LOG) bzt_tick();
    now = bzt_now();
    d = g_bztDepth;
    if (d == 0 && now - g_bztLast > g_bztGapOutside)
        g_bztGapOutside = now - g_bztLast;
    if (r == BZT_DRAWSPRITES) {
        if (g_bztLastFrame && now - g_bztLastFrame > g_bztGapFrame)
            g_bztGapFrame = now - g_bztLastFrame;
        g_bztLastFrame = now;
    } else if (r == BZT_COMPOSITE) {
        if (g_bztLastPresent && now - g_bztLastPresent > g_bztGapPresent)
            g_bztGapPresent = now - g_bztLastPresent;
        g_bztLastPresent = now;
    }
    g_bztTicks[d ? g_bztStack[d - 1] : BZT_OUTSIDE] += now - g_bztLast;
    g_bztLast = now;
    if (d < BZT_MAX_DEPTH) {
        g_bztStack[d] = (unsigned char)r;
        g_bztStart[d] = now;
        g_bztDepth = d + 1;
    }
    g_bztCalls[r]++;
    return d;
}

static void bzt_leave(int d)
{
    __int64 now;
    int top;
    if (d < 0) return;
    now = bzt_now();
    top = g_bztDepth;
    g_bztTicks[top ? g_bztStack[top - 1] : BZT_OUTSIDE] += now - g_bztLast;
    g_bztLast = now;
    if (d < top && d < BZT_MAX_DEPTH) {
        int r = g_bztStack[d];
        if (now - g_bztStart[d] > g_bztWorst[r])
            g_bztWorst[r] = now - g_bztStart[d];
    }
    g_bztDepth = d;
}

static void bzt_relabel(int r)
{
    __int64 now;
    int top, cur, bf, sd;
    if (!g_bztOn || !g_bztThread || GetCurrentThreadId() != g_bztThread)
        return;
    top = g_bztDepth;
    if (top <= 0 || top > BZT_MAX_DEPTH) return;
    cur = g_bztStack[top - 1];
    bf = (r == BZT_BALLZFRAME || (r >= BZT_BF_FIRST && r <= BZT_BF_LAST));
    sd = (r == BZT_STAGEDRAW || (r >= BZT_SD_FIRST && r <= BZT_SD_LAST));
    if (bf && !(cur == BZT_BALLZFRAME ||
                (cur >= BZT_BF_FIRST && cur <= BZT_BF_LAST)))
        return;
    if (sd && !(cur == BZT_STAGEDRAW ||
                (cur >= BZT_SD_FIRST && cur <= BZT_SD_LAST)))
        return;
    if (!bf && !sd) return;
    if (cur == r) return;
    now = bzt_now();
    g_bztTicks[cur] += now - g_bztLast;
    g_bztLast = now;
    g_bztStack[top - 1] = (unsigned char)r;
    if (r != BZT_BALLZFRAME && r != BZT_STAGEDRAW) g_bztCalls[r]++;
}

#define BZT_SITES 96
typedef struct {
    const char *fn;
    int line;
    unsigned checks, queries;
    __int64 ticks, worst;
} BztSite;
static BztSite g_bztSite[BZT_SITES];
static int g_bztSiteN = 0;
static unsigned g_bztSiteLost = 0;

static unsigned __int64 g_cmpSeen = 0, g_cmpChanged = 0, g_cmpNested = 0;

#define BZT_CHECK_SAMPLE 16
static unsigned g_bztCheckSeq = 0;
static void bzt_site(const char *fn, int line, unsigned weight,
                     unsigned queries, __int64 ticks)
{
    int i;
    for (i = 0; i < g_bztSiteN; i++)
        if (g_bztSite[i].line == line && g_bztSite[i].fn == fn) break;
    if (i == g_bztSiteN) {
        if (g_bztSiteN >= BZT_SITES) { g_bztSiteLost++; return; }
        memset(&g_bztSite[i], 0, sizeof(g_bztSite[i]));
        g_bztSite[i].fn = fn;
        g_bztSite[i].line = line;
        g_bztSiteN++;
    }
    g_bztSite[i].checks += weight;
    g_bztSite[i].queries += queries * weight;
    g_bztSite[i].ticks += ticks * (int)weight;
    if (ticks > g_bztSite[i].worst) g_bztSite[i].worst = ticks;
}

#define BZ_MEMO_SLOTS 16
#define BZ_PAGE       0x1000u
typedef struct {
    unsigned epoch;
    const char *lo, *hi;
    MEMORY_BASIC_INFORMATION mbi;
} MemoSlot;
static MemoSlot g_memo[BZ_MEMO_SLOTS];
static unsigned g_memoEpoch = 1;
static unsigned g_memoNext = 0;
static int g_memoDepth = 0;
static DWORD g_memoThread = 0;
static int g_noCheckMemo = 0;
static unsigned g_memoAsks = 0, g_memoHits = 0;

static void memo_forget(void) { g_memoEpoch++; }

static void render_memo_begin(void)
{
    g_memoThread = GetCurrentThreadId();
    g_memoDepth++;
    g_memoEpoch++;
}

static void render_memo_end(void)
{
    if (g_memoDepth > 0) g_memoDepth--;
    g_memoEpoch++;
}

static void frame_memo_reset(void)
{
    g_memoDepth = 0;
    g_memoEpoch++;
}

static SIZE_T memo_query(const void *p, MEMORY_BASIC_INFORMATION *m)
{
    const char *a = (const char *)p;
    int live = g_memoDepth > 0 && !g_noCheckMemo &&
               GetCurrentThreadId() == g_memoThread;
    SIZE_T r;
    int i;

    if (live) {
        for (i = 0; i < BZ_MEMO_SLOTS; i++) {
            const MemoSlot *s = &g_memo[i];
            if (s->epoch == g_memoEpoch && a >= s->lo && a < s->hi) {
                *m = s->mbi;
                m->BaseAddress = (void *)((size_t)a & ~(size_t)(BZ_PAGE - 1));
                m->RegionSize = (SIZE_T)(s->hi - (const char *)m->BaseAddress);
                g_memoHits++;
                return sizeof(*m);
            }
        }
    }
    r = VirtualQuery(p, m, sizeof(*m));
    g_memoAsks++;
    if (live && r && m->State == MEM_COMMIT &&
        !(m->Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
        MemoSlot *s = &g_memo[g_memoNext++ % BZ_MEMO_SLOTS];
        s->epoch = g_memoEpoch;
        s->lo = (const char *)m->BaseAddress;
        s->hi = (const char *)m->BaseAddress + m->RegionSize;
        s->mbi = *m;
    }
    return r;
}

static BOOL bz_VirtualFree(void *p, SIZE_T n, DWORD type)
{
    memo_forget();
    return (VirtualFree)(p, n, type);
}

static BOOL bz_VirtualProtect(void *p, SIZE_T n, DWORD prot, DWORD *old)
{
    memo_forget();
    return (VirtualProtect)(p, n, prot, old);
}

#define VirtualFree(p, n, type)         bz_VirtualFree((p), (n), (type))
#define VirtualProtect(p, n, prot, old) bz_VirtualProtect((p), (n), (prot), (old))

static int g_noFastScan = 0;

static __forceinline unsigned bits16(unsigned m)
{
    m = m - ((m >> 1) & 0x5555u);
    m = (m & 0x3333u) + ((m >> 2) & 0x3333u);
    m = (m + (m >> 4)) & 0x0F0Fu;
    return (m + (m >> 8)) & 0x1Fu;
}

#define K_LOAD(p) _mm_loadu_si128((const __m128i *)(p))
#define K_STORE(p, v) _mm_storeu_si128((__m128i *)(p), (v))
#define K_BITS(v) ((unsigned)_mm_movemask_epi8(v))

static int k_next_diff(const unsigned char *a, const unsigned char *b, int j,
                       int n)
{
    for (; j + 16 <= n; j += 16) {
        unsigned m = K_BITS(_mm_cmpeq_epi8(K_LOAD(a + j), K_LOAD(b + j))) ^
                     0xFFFFu;
        if (m) {
            unsigned long i;
            _BitScanForward(&i, m);
            return j + (int)i;
        }
    }
    for (; j < n; j++) if (a[j] != b[j]) break;
    return j;
}

static int k_next_compare(const unsigned char *s, const unsigned char *was,
                          const unsigned char *cc, const unsigned char *cp,
                          int j, int n)
{
    const __m128i z = _mm_setzero_si128();
    for (; j + 16 <= n; j += 16) {
        __m128i a = K_LOAD(s + j);
        unsigned m = K_BITS(_mm_cmpeq_epi8(a, K_LOAD(was + j))) ^ 0xFFFFu;
        if (cc) {
            __m128i none = _mm_cmpeq_epi8(K_LOAD(cc + j), z);
            m |= K_BITS(_mm_andnot_si128(none,
                                         _mm_cmpeq_epi8(K_LOAD(cp + j), a)));
        }
        if (m) {
            unsigned long i;
            _BitScanForward(&i, m);
            return j + (int)i;
        }
    }
    for (; j < n; j++)
        if (s[j] != was[j] || (cc && cc[j] && cp[j] == s[j])) break;
    return j;
}

static int k_carry_row(unsigned char *dp, unsigned char *dc,
                       const unsigned char *px, const unsigned char *cov, int n)
{
    const __m128i z = _mm_setzero_si128(), one = _mm_set1_epi8(1);
    unsigned any = 0;
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        __m128i none = _mm_cmpeq_epi8(K_LOAD(cov + j), z);
        unsigned m = K_BITS(none) ^ 0xFFFFu;
        if (!m) continue;
        any |= m;
        K_STORE(dp + j, _mm_or_si128(_mm_and_si128(none, K_LOAD(dp + j)),
                                     _mm_andnot_si128(none, K_LOAD(px + j))));
        K_STORE(dc + j, _mm_or_si128(_mm_and_si128(none, K_LOAD(dc + j)),
                                     _mm_andnot_si128(none, one)));
    }
    for (; j < n; j++)
        if (cov[j]) { dp[j] = px[j]; dc[j] = 1; any = 1; }
    return any != 0;
}

#define K_KEPT 255
static void k_cover_row(unsigned char *map, const unsigned char *cov,
                        const unsigned char *px, const unsigned char *scene,
                        unsigned char who, int n)
{
    const __m128i z = _mm_setzero_si128(), v = _mm_set1_epi8((char)who);
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        __m128i m = K_LOAD(map + j);
        __m128i un = _mm_cmpeq_epi8(K_LOAD(cov + j), z);
        __m128i keep = _mm_cmpeq_epi8(z, z);
        if (px) keep = _mm_cmpeq_epi8(K_LOAD(px + j), K_LOAD(scene + j));
        m = _mm_or_si128(m, _mm_andnot_si128(un,
                _mm_and_si128(_mm_cmpeq_epi8(m, z), v)));
        K_STORE(map + j, _mm_or_si128(m, _mm_andnot_si128(un, keep)));
    }
    for (; j < n; j++) {
        if (!cov[j]) continue;
        if (!px || px[j] == scene[j]) map[j] = K_KEPT;
        else if (!map[j]) map[j] = who;
    }
}

static unsigned k_clear_row(unsigned char *cov, int n)
{
    const __m128i z = _mm_setzero_si128();
    unsigned c = 0;
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        unsigned m = K_BITS(_mm_cmpeq_epi8(K_LOAD(cov + j), z)) ^ 0xFFFFu;
        if (!m) continue;
        c += bits16(m);
        K_STORE(cov + j, z);
    }
    for (; j < n; j++) if (cov[j]) { cov[j] = 0; c++; }
    return c;
}

static unsigned k_lut_row(unsigned *out, const unsigned char *px,
                          const unsigned char *cov, int n, const unsigned *lut,
                          unsigned char *hit)
{
    const __m128i z = _mm_setzero_si128();
    unsigned c = 0;
    int j = 0, i;
    for (; j + 16 <= n; j += 16) {
        unsigned m = K_BITS(_mm_cmpeq_epi8(K_LOAD(cov + j), z)) ^ 0xFFFFu;
        if (!m) continue;
        if (m == 0xFFFFu) {
            for (i = 0; i < 16; i++) out[j + i] = lut[px[j + i]];
            if (hit) K_STORE(hit + j, _mm_set1_epi8(1));
            c += 16;
            continue;
        }
        c += bits16(m);
        while (m) {
            unsigned long b;
            _BitScanForward(&b, m);
            m &= m - 1;
            out[j + (int)b] = lut[px[j + (int)b]];
            if (hit) hit[j + (int)b] = 1;
        }
    }
    for (; j < n; j++)
        if (cov[j]) {
            out[j] = lut[px[j]];
            if (hit) hit[j] = 1;
            c++;
        }
    return c;
}

static void k_opposite_row(unsigned char *out, const unsigned char *src, int n)
{
    const __m128i all = _mm_set1_epi8(-1);
    int j = 0;
    for (; j + 16 <= n; j += 16)
        K_STORE(out + j, _mm_xor_si128(K_LOAD(src + j), all));
    for (; j < n; j++) out[j] = (unsigned char)~src[j];
}

static unsigned k_unkey_row(unsigned char *cur, const unsigned char *was,
                            unsigned char *mark, int n, unsigned *same)
{
    const __m128i key = _mm_set1_epi8((char)(BZ_TRANSPARENT_INDEX - 0x100));
    const __m128i one = _mm_set1_epi8(1);
    unsigned c = 0;
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        __m128i a = K_LOAD(cur + j), b = K_LOAD(was + j);
        __m128i un = _mm_cmpeq_epi8(a, key);
        unsigned m = K_BITS(un) ^ 0xFFFFu;
        if (m) {
            c += bits16(m);
            *same += bits16(m & K_BITS(_mm_cmpeq_epi8(a, b)));
            K_STORE(mark + j, _mm_or_si128(K_LOAD(mark + j),
                                           _mm_andnot_si128(un, one)));
        }
        K_STORE(cur + j, _mm_or_si128(_mm_andnot_si128(un, a),
                                      _mm_and_si128(un, b)));
    }
    for (; j < n; j++) {
        if (cur[j] == BZ_TRANSPARENT_INDEX) { cur[j] = was[j]; continue; }
        if (cur[j] == was[j]) ++*same;
        mark[j] = 1;
        c++;
    }
    return c;
}

static void k_drew_row(unsigned char *was, const unsigned char *now,
                       const unsigned char *mark, unsigned char *claim, int n)
{
    const __m128i z = _mm_setzero_si128(), all = _mm_cmpeq_epi8(z, z);
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        __m128i un = _mm_cmpeq_epi8(K_LOAD(mark + j), z);
        if (K_BITS(un) == 0xFFFFu) continue;
        K_STORE(was + j, _mm_or_si128(
            _mm_and_si128(un, K_LOAD(was + j)),
            _mm_andnot_si128(un, _mm_xor_si128(K_LOAD(now + j), all))));
        if (claim) K_STORE(claim + j, _mm_and_si128(un, K_LOAD(claim + j)));
    }
    for (; j < n; j++) {
        if (!mark[j]) continue;
        was[j] = (unsigned char)~now[j];
        if (claim) claim[j] = 0;
    }
}

static unsigned k_film_row(unsigned char *px, unsigned char *cov,
                           const unsigned char *now, const unsigned char *copy,
                           int n)
{
    const __m128i one = _mm_set1_epi8(1);
    unsigned c = 0;
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        __m128i a = K_LOAD(now + j);
        __m128i e = _mm_cmpeq_epi8(a, K_LOAD(copy + j));
        unsigned m = K_BITS(e);
        if (!m) continue;
        c += bits16(m);
        K_STORE(px + j, _mm_or_si128(_mm_and_si128(e, a),
                                     _mm_andnot_si128(e, K_LOAD(px + j))));
        K_STORE(cov + j, _mm_or_si128(_mm_and_si128(e, one),
                                      _mm_andnot_si128(e, K_LOAD(cov + j))));
    }
    for (; j < n; j++)
        if (now[j] == copy[j]) { px[j] = now[j]; cov[j] = 1; c++; }
    return c;
}

static unsigned k_mark_row(unsigned char *mark, const unsigned char *now,
                           const unsigned char *copy, int n)
{
    const __m128i one = _mm_set1_epi8(1);
    unsigned c = 0;
    int j = 0;
    for (; j + 16 <= n; j += 16) {
        __m128i e = _mm_cmpeq_epi8(K_LOAD(now + j), K_LOAD(copy + j));
        unsigned m = K_BITS(e);
        if (!m) continue;
        c += bits16(m);
        K_STORE(mark + j, _mm_or_si128(_mm_and_si128(e, one),
                                       _mm_andnot_si128(e, K_LOAD(mark + j))));
    }
    for (; j < n; j++) if (now[j] == copy[j]) { mark[j] = 1; c++; }
    return c;
}

static int k_key_run(const unsigned char *d, const unsigned char *m,
                     const unsigned char *was, int x, int w, unsigned *bypass)
{
    const __m128i key = _mm_set1_epi8((char)(BZ_TRANSPARENT_INDEX - 0x100));
    for (; x + 16 <= w; x += 16) {
        __m128i mv = K_LOAD(m + x), wv = K_LOAD(was + x);
        if (K_BITS(_mm_cmpeq_epi8(mv, key)) != 0xFFFFu) break;
        *bypass += bits16((K_BITS(_mm_cmpeq_epi8(K_LOAD(d + x), wv)) ^ 0xFFFFu) &
                          K_BITS(_mm_cmpeq_epi8(mv, wv)));
    }
    return x;
}

static int mode_slot(int mode);
static int g_curFillMode;
static unsigned char g_babyIdxEver[256];

static void k_fill_row(unsigned char *cur, const unsigned char *was,
                       unsigned char *mask, unsigned char *who,
                       unsigned char *bval, int n, unsigned char cover,
                       unsigned char ballMark, int *slot, unsigned *modePx,
                       unsigned (*modeIdx)[256], unsigned *exact,
                       unsigned *overPrim)
{
    const __m128i key = _mm_set1_epi8((char)(BZ_TRANSPARENT_INDEX - 0x100));
    const __m128i ff = _mm_set1_epi8(-1);
    const __m128i cv = _mm_set1_epi8((char)cover);
    const __m128i bv = _mm_set1_epi8((char)ballMark);
    unsigned nx = 0, no = 0, nm = 0;
    int j = 0, i;
    for (; j + 16 <= n; j += 16) {
        __m128i c = K_LOAD(cur + j), w0 = K_LOAD(was + j), wh;
        __m128i none = _mm_cmpeq_epi8(c, key), over, skip;
        unsigned drew = K_BITS(none) ^ 0xFFFFu, put;
        if (drew != 0xFFFFu)
            K_STORE(cur + j, _mm_or_si128(_mm_and_si128(none, w0),
                                          _mm_andnot_si128(none, c)));
        if (!drew) continue;
        nx += bits16(drew);
        K_STORE(mask + j, _mm_or_si128(_mm_andnot_si128(none, cv),
                                       _mm_and_si128(none, K_LOAD(mask + j))));
        wh = K_LOAD(who + j);
        over = _mm_andnot_si128(none, _mm_and_si128(_mm_cmpeq_epi8(wh, ff),
                                                    _mm_cmpeq_epi8(c, w0)));
        no += bits16(K_BITS(over));
        skip = _mm_or_si128(none, over);
        put = K_BITS(skip) ^ 0xFFFFu;
        if (!put) continue;
        K_STORE(who + j, _mm_or_si128(_mm_andnot_si128(skip, bv),
                                      _mm_and_si128(skip, wh)));
        K_STORE(bval + j, _mm_or_si128(_mm_andnot_si128(skip, c),
                                       _mm_and_si128(skip, K_LOAD(bval + j))));
        if (*slot == -2) *slot = mode_slot(g_curFillMode);
        for (; put; put &= put - 1) {
            unsigned long b;
            unsigned char v;
            _BitScanForward(&b, put);
            v = cur[j + (int)b];
            g_babyIdxEver[v] = 1;
            if (*slot >= 0) modeIdx[*slot][v]++;
            nm++;
        }
    }
    for (i = j; i < n; i++) {
        if (cur[i] == BZ_TRANSPARENT_INDEX) { cur[i] = was[i]; continue; }
        nx++;
        mask[i] = cover;
        if (who[i] == 255 && cur[i] == was[i]) { no++; continue; }
        who[i] = ballMark;
        bval[i] = cur[i];
        g_babyIdxEver[cur[i]] = 1;
        if (*slot == -2) *slot = mode_slot(g_curFillMode);
        if (*slot >= 0) modeIdx[*slot][cur[i]]++;
        nm++;
    }
    *exact += nx;
    *overPrim += no;
    if (*slot >= 0) modePx[*slot] += nm;
}

static int g_loggingOff = 0;

static HANDLE volatile g_logFile = INVALID_HANDLE_VALUE;

static void logf(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    int n, td;
    HANDLE h;
    DWORD written;
    SYSTEMTIME st;
    char line[1100];

    if (g_loggingOff) return;
    td = bzt_enter(BZT_LOG, 0);

    va_start(ap, fmt);
    n = _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) n = sizeof(buf) - 1;
    buf[n] = 0;

    GetLocalTime(&st);
    n = _snprintf(line, sizeof(line) - 1, "%02d:%02d:%02d.%03d  %s\r\n",
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
    if (n < 0) n = 0;

    h = g_logFile;
    if (h == INVALID_HANDLE_VALUE) {
        h = CreateFileA(g_logPath, FILE_APPEND_DATA,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE &&
            InterlockedCompareExchangePointer((PVOID volatile *)&g_logFile, h,
                                              INVALID_HANDLE_VALUE)
                != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            h = g_logFile;
        }
    }
    if (h != INVALID_HANDLE_VALUE)
        WriteFile(h, line, (DWORD)n, &written, NULL);
    bzt_leave(td);
}

static void read_logging_switch(void)
{
    char marker[MAX_PATH];
    _snprintf(marker, sizeof(marker) - 1, "%s\\Resource\\Brightz\\_LoggingOff",
              g_gameDir);
    marker[sizeof(marker) - 1] = 0;
    g_loggingOff = GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES;
}

static void init_paths(void)
{
    char *p;
    GetModuleFileNameA(NULL, g_gameDir, sizeof(g_gameDir));
    p = strrchr(g_gameDir, '\\');
    if (p) *p = 0;
    _snprintf(g_logPath, sizeof(g_logPath) - 1, "%s\\BrightzLog.txt", g_gameDir);
    g_logPath[sizeof(g_logPath) - 1] = 0;
    read_logging_switch();
}

static int engine_depth(void)
{
    unsigned char **pp = (unsigned char **)BZ(VA_g_ShlGlobals);
    if (!pp || !*pp) return 0;
    return *(int *)(*pp + OFF_ShlGlobals_depth);
}

static void log_engine_state(const char *when)
{
    void *pal = *(void **)BZ(VA_theirPalette);
    void *lut = *(void **)BZ(VA_hicolorLUTPtr);
    unsigned char *colors = (unsigned char *)BZ(VA_bmiColors);
    unsigned char *hook = (unsigned char *)BZ(VA_Copy8BitToHiColor);

    logf("[state @ %s] Babyz.exe base=0x%08X %s", when, (unsigned)g_bzBase,
         ((unsigned)g_bzBase == BZ_PREFERRED_BASE) ? "(preferred)" : "(RELOCATED)");
    logf("[state @ %s] theirPalette=0x%08X  hicolorLUT=0x%08X  depth=%d bpp",
         when, (unsigned)pal, (unsigned)lut, engine_depth());
    logf("[state @ %s] bmiColors[0..2] = %02X%02X%02X %02X%02X%02X %02X%02X%02X",
         when, colors[2], colors[1], colors[0],
         colors[6], colors[5], colors[4], colors[10], colors[9], colors[8]);
    logf("[state @ %s] Copy8BitToHiColor prologue = %02X %02X %02X %02X %02X %02X  (%s)",
         when, hook[0], hook[1], hook[2], hook[3], hook[4], hook[5],
         memcmp(hook, BZ_COPY8BIT_PROLOGUE, BZ_COPY8BIT_PROLOGUE_LEN) == 0
             ? "stock - safe to detour"
             : "ALREADY HOOKED BY SOMETHING ELSE");
}

static int find_babypic(char *out, size_t outsz, char *nameOut, size_t nameSz)
{
    char pattern[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;

    _snprintf(pattern, sizeof(pattern) - 1, "%s\\Resource\\Brightz\\*.babypic", g_gameDir);
    pattern[sizeof(pattern) - 1] = 0;

    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        logf("no .babypic found matching %s", pattern);
        return 0;
    }
    _snprintf(out, outsz - 1, "%s\\Resource\\Brightz\\%s", g_gameDir, fd.cFileName);
    out[outsz - 1] = 0;
    _snprintf(nameOut, nameSz - 1, "%s", fd.cFileName);
    nameOut[nameSz - 1] = 0;
    FindClose(h);
    return 1;
}

static int read_module_palette(HMODULE mod, const char *what,
                               unsigned char *table, int quiet)
{
    HRSRC res;
    HGLOBAL glob;
    const unsigned char *bmp;
    DWORD size;
    int ok = 0;

    res = FindResourceA(mod, "PALETTE", "BMP");
    if (!res) {
        if (!quiet) logf("no BMP/PALETTE resource in %s (err %lu)", what,
                         GetLastError());
        return 0;
    }
    size = SizeofResource(mod, res);
    glob = LoadResource(mod, res);
    bmp = (const unsigned char *)LockResource(glob);

    if (!bmp || size < 0x36 + 0x400) {
        logf("%s: PALETTE too small, %lu bytes (need at least %d)", what, size,
             0x36 + 0x400);
    } else if (bmp[0] != 'B' || bmp[1] != 'M') {
        logf("%s: PALETTE is not a BMP (magic %02X %02X)", what, bmp[0], bmp[1]);
    } else if (*(const unsigned short *)(bmp + 0x1C) != 8) {
        logf("%s: PALETTE is %u bpp, need 8", what,
             *(const unsigned short *)(bmp + 0x1C));
    } else {
        memcpy(table, bmp + 0x36, 0x400);
        ok = 1;
    }
    return ok;
}

static int read_file_palette(const char *path, unsigned char *table, int quiet)
{
    HMODULE mod;
    int ok;

    mod = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!mod) {
        if (!quiet) logf("LoadLibraryEx failed on %s (err %lu)", path,
                         GetLastError());
        return 0;
    }
    ok = read_module_palette(mod, path, table, quiet);
    FreeLibrary(mod);
    return ok;
}

static int read_babypic_palette(const char *path, unsigned char *table)
{
    return read_file_palette(path, table, 0);
}

#define NAMED_PAL_MAX  256

static struct { unsigned char table[0x400]; char name[80]; } g_namedPal[NAMED_PAL_MAX];
static int g_namedPalN = 0;

static unsigned char *read_file_bytes(const char *path, unsigned tail, unsigned *len)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    unsigned char *buf = NULL;
    DWORD size, got = 0;

    *len = 0;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    size = GetFileSize(h, NULL);
    if (size != INVALID_FILE_SIZE && size && size < (64u << 20)) {
        if (tail && size > tail) {
            SetFilePointer(h, (LONG)(size - tail), NULL, FILE_BEGIN);
            size = tail;
        }
        buf = (unsigned char *)malloc(size);
        if (buf && (!ReadFile(h, buf, size, &got, NULL) || got != size)) {
            free(buf);
            buf = NULL;
        }
    }
    CloseHandle(h);
    if (buf) *len = size;
    return buf;
}

static int named_pal_char(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_';
}

static int palette_assignment(const unsigned char *b, unsigned len, char *name, size_t n)
{
    static const char head[] = "[Palette]";
    unsigned i;
    int count = 0;

    name[0] = 0;
    for (i = 0; i + 9 < len; i++) {
        char one[80];
        unsigned p = i + 9, k = 0;

        if (b[i] != '[' || _strnicmp((const char *)b + i, head, 9) != 0) continue;
        while (p < len && (b[p] == ' ' || b[p] == '\t')) p++;
        if (p >= len || (b[p] != '\r' && b[p] != '\n')) continue;
        if (b[p] == '\r' && p + 1 < len && b[p + 1] == '\n') p++;
        p++;
        while (p < len && (b[p] == ' ' || b[p] == '\t')) p++;
        while (p < len && k < sizeof(one) - 1 && named_pal_char(b[p])) one[k++] = (char)b[p++];
        while (k && one[k - 1] == ' ') k--;
        one[k] = 0;
        if (!k || k >= n) return -1;
        if (!count) strcpy(name, one);
        else if (_stricmp(name, one) != 0) return -1;
        count++;
    }
    return count;
}

static int read_bmp_palette_file(const char *path, unsigned char *table,
                                 char *why, size_t whyn)
{
    unsigned char hdr[14 + 256 + 0x400];
    HANDLE h;
    DWORD size, got = 0, err;
    unsigned bfOff, biSize, comp, used, bpp;

    why[0] = 0;
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
            _snprintf(why, whyn - 1, "there is no such file");
        else
            _snprintf(why, whyn - 1, "it could not be opened (error %lu)", err);
        why[whyn - 1] = 0;
        return 0;
    }
    size = GetFileSize(h, NULL);
    memset(hdr, 0, sizeof(hdr));
    if (!ReadFile(h, hdr, sizeof(hdr), &got, NULL)) got = 0;
    CloseHandle(h);
    if (got < 0x36) {
        _snprintf(why, whyn - 1, "it is %lu bytes, too short to be a BMP",
                  (unsigned long)size);
        why[whyn - 1] = 0;
        return 0;
    }

    bfOff  = *(const unsigned *)(hdr + 0x0A);
    biSize = *(const unsigned *)(hdr + 0x0E);
    bpp    = *(const unsigned short *)(hdr + 0x1C);
    comp   = *(const unsigned *)(hdr + 0x1E);
    used   = *(const unsigned *)(hdr + 0x2E);
    if (used == 0) used = 256;

    if (hdr[0] != 'B' || hdr[1] != 'M')
        _snprintf(why, whyn - 1, "it is not a BMP (starts %02X %02X)", hdr[0], hdr[1]);
    else if (biSize < 40 || biSize > 256)
        _snprintf(why, whyn - 1, "its header is %u bytes, which is not a Windows BMP's",
                  biSize);
    else if (bpp != 8)
        _snprintf(why, whyn - 1, "it is %u bits per pixel, a palette must be 8 (256 colours)", bpp);
    else if (comp != 0)
        _snprintf(why, whyn - 1, "it is compressed (type %u)", comp);
    else if (used > 256)
        _snprintf(why, whyn - 1, "it says it holds %u colours, and 256 is all there can be", used);
    else if (bfOff < 14 + biSize + used * 4)
        _snprintf(why, whyn - 1, "its pixels start at 0x%X, inside the colour table", bfOff);
    else if (got < 14 + biSize + used * 4)
        _snprintf(why, whyn - 1, "it is %lu bytes, and its colour table runs past the end",
                  (unsigned long)size);
    else {
        memcpy(table, BZ(VA_bmiColors), 0x400);
        memcpy(table, hdr + 14 + biSize, used * 4);
        return 1;
    }
    why[whyn - 1] = 0;
    return 0;
}

static int named_palette_load(const char *name, unsigned char *table,
                              char *file, size_t filen, char *why, size_t whyn)
{
    const unsigned char *stock = (const unsigned char *)BZ(VA_bmiColors);
    unsigned char raw[0x400];
    int i, j;

    _snprintf(file, filen - 1, "%s\\Resource\\Palettes\\%s.bmp", g_gameDir, name);
    file[filen - 1] = 0;
    if (!read_bmp_palette_file(file, raw, why, whyn)) return 0;

    for (i = 0; i < g_namedPalN; i++) {
        for (j = 0; j < 256; j++)
            if (memcmp(g_namedPal[i].table + j * 4, raw + j * 4, 3) != 0) break;
        if (j == 256) break;
    }
    if (i == g_namedPalN && i < NAMED_PAL_MAX) {
        memcpy(g_namedPal[i].table, raw, 0x400);
        _snprintf(g_namedPal[i].name, sizeof(g_namedPal[i].name) - 1, "%s", name);
        g_namedPalN++;
    }

    memcpy(table, raw, 0x400);
    memcpy(table, stock, 10 * 4);
    memcpy(table + 246 * 4, stock + 246 * 4, 10 * 4);
    return 1;
}

static int named_palette_use(int count, const char *name, const char *what,
                             const char *where, unsigned char *table)
{
    char file[MAX_PATH], why[240];

    if (count == 0) return 0;
    if (count < 0) {
        logf("[palette] \"%s\": %s has a [Palette] that names no palette, or two that "
             "name different ones -- the game's palette", what, where);
        return 0;
    }
    if (!named_palette_load(name, table, file, sizeof(file), why, sizeof(why))) {
        logf("[palette] \"%s\": %s names the palette \"%s\" -> %s: %s -- the game's "
             "palette", what, where, name, file, why);
        return 0;
    }
    logf("[palette] \"%s\": %s names the palette \"%s\" -> %s", what, where, name, file);
    return 1;
}

static int garment_named_palette(const char *file, unsigned char *table)
{
    char path[MAX_PATH], name[80];
    unsigned char *b;
    unsigned len;
    int count;

    _snprintf(path, sizeof(path) - 1, "%s" BZ_CLOTHES_DIR "%s", g_gameDir, file);
    path[sizeof(path) - 1] = 0;
    b = read_file_bytes(path, 0, &len);
    if (!b) return 0;
    count = palette_assignment(b, len, name, sizeof(name));
    free(b);
    return named_palette_use(count, name, file, "the .clo", table);
}

static int toy_trailer_assignment(const unsigned char *b, unsigned len, char *name, size_t n)
{
    static const char head[] = "\r\nBabyzPalettes-Toy-v1\r\n";
    static const char foot[] = "\r\nEnd-BabyzPalettes-Toy\r\n";
    const unsigned nh = sizeof(head) - 1, nf = sizeof(foot) - 1;
    unsigned end, i;

    name[0] = 0;
    if (len < nh + nf || memcmp(b + len - nf, foot, nf) != 0) return 0;
    end = len - nf;
    for (i = end > 0xA0 ? end - 0xA0 : 0; i + nh <= end; i++)
        if (memcmp(b + i, head, nh) == 0) {
            unsigned body = end - (i + nh);
            if (body < 11 || body > 90) return -1;
            return palette_assignment(b + i + nh, body, name, n) == 1 ? 1 : -1;
        }
    return 0;
}

static int toy_named_palette(const char *base, HMODULE mod, unsigned char *table)
{
    char path[MAX_PATH], name[80];
    unsigned char *b;
    unsigned len;
    HRSRC res;
    int count;

    _snprintf(path, sizeof(path) - 1, "%s\\Resource\\Palettes\\%s.palette.txt",
              g_gameDir, base);
    path[sizeof(path) - 1] = 0;
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
        b = read_file_bytes(path, 0, &len);
        count = (b && len <= 512) ? palette_assignment(b, len, name, sizeof(name)) : -1;
        free(b);
        return named_palette_use(count == 1 ? 1 : -1, name, base,
                                 "its .palette.txt in Resource\\Palettes", table);
    }

    res = FindResourceA(mod, "PALETTE", "TXT");
    if (res) {
        const unsigned char *t = (const unsigned char *)LockResource(LoadResource(mod, res));
        len = SizeofResource(mod, res);
        count = (t && len && len < 1024) ? palette_assignment(t, len, name, sizeof(name)) : -1;
        return named_palette_use(count > 1 ? -1 : count, name, base, "its TXT/PALETTE", table);
    }

    _snprintf(path, sizeof(path) - 1, "%s\\Resource\\Toyz\\%s", g_gameDir, base);
    path[sizeof(path) - 1] = 0;
    b = read_file_bytes(path, 1024, &len);
    if (!b) return 0;
    count = toy_trailer_assignment(b, len, name, sizeof(name));
    free(b);
    return named_palette_use(count, name, base, "the end of the .toy", table);
}

static int lut_store(const unsigned char *colors)
{
    void *lut = *(void **)BZ(VA_hicolorLUTPtr);
    int depth = engine_depth();
    int i;

    if (!lut) return 0;
    if (depth != 0x20 && depth != 0x18 && depth != 0x10) return 0;
    for (i = 0; i < 256; i++) {
        unsigned b = colors[i * 4 + 0];
        unsigned g = colors[i * 4 + 1];
        unsigned r = colors[i * 4 + 2];

        if (depth == 0x20 || depth == 0x18)
            ((unsigned *)lut)[i] = (r << 16) | (g << 8) | b;
        else
            ((unsigned short *)lut)[i] =
                (unsigned short)(((r & 0xF8) << 7) | ((g & 0xF8) << 2) | ((b & 0xF8) >> 3));
    }
    return 1;
}

static int rebuild_lut(void)
{
    unsigned char *colors = (unsigned char *)BZ(VA_bmiColors);
    void *lut = *(void **)BZ(VA_hicolorLUTPtr);
    int depth = engine_depth();

    if (!lut) {
        logf("LUT not yet allocated -- engine will build it from bmiColors later. "
             "Nothing to rebuild.");
        return 1;
    }
    if (!lut_store(colors)) {
        logf("unsupported display depth %d bpp -- LUT left alone", depth);
        return 0;
    }
    logf("rebuilt %d-bpp LUT at 0x%08X from 256 palette entries", depth, (unsigned)lut);
    return 1;
}

static int install_palette(const unsigned char *table)
{
    unsigned char *colors = (unsigned char *)BZ(VA_bmiColors);
    DWORD oldProt;
    int changed = 0, i;

    for (i = 0; i < 256; i++)
        if (memcmp(colors + i * 4, table + i * 4, 3) != 0) changed++;

    if (!VirtualProtect(colors, 0x400, PAGE_READWRITE, &oldProt)) {
        logf("VirtualProtect on bmiColors failed (err %lu)", GetLastError());
        return 0;
    }
    memcpy(colors, table, 0x400);
    VirtualProtect(colors, 0x400, oldProt, &oldProt);

    logf("installed palette into bmiColors @ 0x%08X (%d of 256 entries differ from stock)",
         (unsigned)colors, changed);
    return rebuild_lut();
}

static void *make_trampoline(unsigned char *target, int stolen)
{
    unsigned char *tr = (unsigned char *)VirtualAlloc(
        NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tr) return NULL;
    memcpy(tr, target, stolen);
    tr[stolen] = 0xE9;
    *(int *)(tr + stolen + 1) =
        (int)(target + stolen) - (int)(tr + stolen + 5);
    return tr;
}

static int install_jmp(unsigned char *target, void *hook, int stolen)
{
    DWORD oldProt;
    if (!VirtualProtect(target, stolen, PAGE_EXECUTE_READWRITE, &oldProt)) {
        logf("VirtualProtect failed on 0x%08X (err %lu)", (unsigned)target, GetLastError());
        return 0;
    }
    target[0] = 0xE9;
    *(int *)(target + 1) = (int)hook - (int)(target + 5);
    if (stolen > 5) memset(target + 5, 0x90, stolen - 5);
    VirtualProtect(target, stolen, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), target, stolen);
    return 1;
}

typedef HPALETTE(__cdecl *CreatePetzPalette_t)(void);
static CreatePetzPalette_t g_origCreatePetzPalette = NULL;

static unsigned char g_palette[0x400];
static int g_havePalette = 0;

static HPALETTE __cdecl hook_CreatePetzPalette(void)
{
    HPALETTE result = g_origCreatePetzPalette();
    logf("[hook] CreatePetzPalette ran (returned HPALETTE 0x%08X) -- applying ours",
         (unsigned)result);
    if (g_havePalette) install_palette(g_palette);
    return result;
}

#define MAX_OWNERS   254
#define MAX_PORTS    16
#define MAX_DIFF_PX  (1024 * 1024)

#define OWNER_BABY     0
#define OWNER_GARMENT  1
#define OWNER_TOY      2
#define OWNER_SCENE    3

typedef struct {
    int used;
    int kind;
    char name[64];
    void *sprite;
    char garment[80];
    unsigned lastUsed;
    void *ballz;
    unsigned char palette[0x400];
    unsigned char recolour[256];
    int drawsBallz;
    unsigned day32[256];
    unsigned lut32[256];
    int anyRecolour;
    unsigned short lut16[256];
    unsigned char drawsIdx[256];
} Owner;

static unsigned g_ownerClock = 0;

typedef struct {
    void *port;
    unsigned char *plane;
    unsigned char *frame;
    unsigned char *pal;
    unsigned char *val;
    unsigned size;
} PortPlane;

static unsigned char g_frameId = 1;
static int g_sawPresent = 0;

#define BZ_CLAIM_HOLD  120

static unsigned char g_ownerDrawnIn[MAX_OWNERS];
static unsigned char g_ownerMovedIn[MAX_OWNERS];
static int g_ownerRect[MAX_OWNERS][4];
static unsigned char g_ownerRectSet[MAX_OWNERS];
static int g_noClaimHold = 0;
static unsigned g_heldPx = 0;

static void owner_note_draw(int slot, const int *rect)
{
    int first;

    if (slot <= 0 || slot >= MAX_OWNERS) return;
    first = (g_ownerDrawnIn[slot] != g_frameId);
    g_ownerDrawnIn[slot] = g_frameId;
    if (!rect || !first) return;
    if (!g_ownerRectSet[slot] ||
        rect[0] != g_ownerRect[slot][0] || rect[1] != g_ownerRect[slot][1] ||
        rect[2] != g_ownerRect[slot][2] || rect[3] != g_ownerRect[slot][3]) {
        g_ownerMovedIn[slot] = g_frameId;
        memcpy(g_ownerRect[slot], rect, sizeof(int) * 4);
        g_ownerRectSet[slot] = 1;
    }
}

static int claim_live(unsigned char owner, unsigned char stampedIn,
                      unsigned char nowIdx, unsigned char wroteIdx)
{
    unsigned char age;

    if (!stampedIn) return 0;
    if (nowIdx != wroteIdx) return 0;

    age = (unsigned char)(g_frameId - stampedIn);
    if (age == 0) return 1;
    if (g_noClaimHold) return 0;

    if (g_ownerMovedIn[owner] == g_frameId) return 0;

    if (age > BZ_CLAIM_HOLD) return 0;
    g_heldPx++;
    return 1;
}

static Owner g_owners[MAX_OWNERS];

static unsigned g_stockLut[256];
static unsigned g_stockRoom[256];
static unsigned g_stockDay[256];
static void refresh_live_default(void);

static int g_nightScene = 0;
static int g_nightRest = 0;
#define NIGHT_TINT   BRIGHTZ_NIGHT_TINT
static unsigned g_nightTint = NIGHT_TINT;
static unsigned g_nightChanges = 0;

#define NIGHT_GREY   80
#define NIGHT_LIFT   20

static int night_channel(int v, int grey, int mul, int most, int pct)
{
    int lift = most ? NIGHT_LIFT * mul * mul * mul / (most * most * most) : 0;
    int n = (v * (256 - NIGHT_GREY) + grey * NIGHT_GREY + 128) >> 8;
    n = ((n * mul + 128) >> 8) + lift;
    if (n > 255) n = 255;
    return v + (n - v) * pct / 100;
}

static unsigned night_colour(unsigned c, int pct)
{
    int r = (int)(c >> 16) & 0xFF, g = (int)(c >> 8) & 0xFF, b = (int)c & 0xFF;
    int tr = (int)(g_nightTint >> 16) & 0xFF, tg = (int)(g_nightTint >> 8) & 0xFF;
    int tb = (int)g_nightTint & 0xFF, most = tr > tg ? tr : tg;
    int grey = (77 * r + 150 * g + 29 * b + 128) >> 8;

    if (!pct) return c;
    if (tb > most) most = tb;
    return ((unsigned)night_channel(r, grey, tr, most, pct) << 16) |
           ((unsigned)night_channel(g, grey, tg, most, pct) << 8) |
            (unsigned)night_channel(b, grey, tb, most, pct);
}

static void owner_show(Owner *o)
{
    int i, pct = o->kind == OWNER_SCENE ? g_nightScene : g_nightRest;

    for (i = 0; i < 256; i++) {
        unsigned c = night_colour(o->day32[i], pct);
        o->lut32[i] = c;
        o->lut16[i] = (unsigned short)(((c >> 9) & 0x7C00) | ((c >> 6) & 0x03E0) |
                                       ((c >> 3) & 0x001F));
    }
}

static void stock_show(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        g_stockLut[i] = night_colour(g_stockDay[i], g_nightRest);
        g_stockRoom[i] = night_colour(g_stockDay[i], g_nightScene);
    }
}

static void night_show(void)
{
    int s;
    stock_show();
    for (s = 0; s < MAX_OWNERS; s++)
        if (g_owners[s].used) owner_show(&g_owners[s]);
}

static PortPlane g_planes[MAX_PORTS];
#define MAX_DRAW_DEPTH 6
static unsigned char *g_snapPool[MAX_DRAW_DEPTH];
static int g_drawDepth = 0;

static unsigned char *snapshot_buffer(int depth)
{
    if (depth < 0 || depth >= MAX_DRAW_DEPTH) return NULL;
    if (!g_snapPool[depth])
        g_snapPool[depth] = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    return g_snapPool[depth];
}
static int g_diagFrames = 0;
static int g_fullDiagLeft = 0;
static unsigned char *g_fullSnap = NULL;
static unsigned g_fullSnapSize = 0;

#define PORT_ORIGIN_X(p) (*(int *)((char *)(p) + OFF_Port_originX))
#define PORT_ORIGIN_Y(p) (*(int *)((char *)(p) + OFF_Port_originY))
#define PORT_WIDTH(p)    (*(int *)((char *)(p) + OFF_Port_width))
#define PORT_HEIGHT(p)   (*(int *)((char *)(p) + OFF_Port_height))
#define PORT_ROWBYTES(p) (*(int *)((char *)(p) + OFF_Port_rowBytes))
#define PORT_NUMBYTES(p) (*(int *)((char *)(p) + OFF_Port_numBytes))
#define PORT_BITS8(p)    (*(unsigned char **)((char *)(p) + OFF_Port_bits8))
#define PORT_BITSHI(p)   (*(void **)((char *)(p) + OFF_Port_bitsHi))

static int g_renderDisabled = 0;

static void build_owner_luts(Owner *o, const unsigned char *table)
{
    const unsigned char *stock = (const unsigned char *)BZ(VA_bmiColors);
    int i;

    o->anyRecolour = 0;
    for (i = 0; i < 256; i++) {
        unsigned b = table[i * 4 + 0];
        unsigned g = table[i * 4 + 1];
        unsigned r = table[i * 4 + 2];
        o->day32[i] = (r << 16) | (g << 8) | b;
        o->recolour[i] = (unsigned char)
            (i != BZ_TRANSPARENT_INDEX &&
             memcmp(table + i * 4, stock + i * 4, 3) != 0);
        if (o->recolour[i]) o->anyRecolour = 1;
    }
    refresh_live_default();
    for (i = 0; i < 256; i++)
        if (!o->recolour[i]) o->day32[i] = g_stockDay[i];
    owner_show(o);
}

static void retire_capture(int slot);
static void layers_drop_all_of_owner(int owner);
static void brightz_rollup(void);
static int babyz_owner(void);
static int scene_or_babyz(void *obj);
static int film_foreign_owner(void *film);
static void *g_stageSpriteNow = NULL;
static int g_propsOff;

static int owner_for_sprite(void *sprite)
{
    int i;
    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used && g_owners[i].sprite == sprite) {
            g_owners[i].lastUsed = ++g_ownerClock;
            return i;
        }
    return 0;
}

#define OUTLINE_BALL_MAX 512
typedef struct {
    unsigned char skip[OUTLINE_BALL_MAX / 8];
    int skipN;
    int skipTop;
    int colourPlus1;
    int counted;
} OutlineRules;
static OutlineRules g_outlineRules[MAX_OWNERS];

static int claim_owner(void *sprite, const char *name, const unsigned char *table)
{
    int i, pick = -1;
    unsigned oldest = 0xFFFFFFFFu;

    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used && g_owners[i].sprite == sprite) { pick = i; break; }

    if (pick < 0)
        for (i = 1; i < MAX_OWNERS; i++)
            if (!g_owners[i].used) { pick = i; break; }

    if (pick < 0) {
        for (i = 1; i < MAX_OWNERS; i++)
            if (g_owners[i].lastUsed < oldest) { oldest = g_owners[i].lastUsed; pick = i; }
        logf("all %d owner slots in use -- recycling slot %d (\"%s\") for \"%s\"",
             MAX_OWNERS - 1, pick, g_owners[pick].name, name);
    }

    retire_capture(pick);
    g_owners[pick].used = 1;
    g_owners[pick].kind = OWNER_BABY;
    g_owners[pick].sprite = sprite;
    g_owners[pick].garment[0] = 0;
    g_owners[pick].lastUsed = ++g_ownerClock;
    _snprintf(g_owners[pick].name, sizeof(g_owners[pick].name) - 1, "%s", name);
    g_owners[pick].name[sizeof(g_owners[pick].name) - 1] = 0;
    memcpy(g_owners[pick].palette, table, 0x400);
    build_owner_luts(&g_owners[pick], table);
    memset(&g_outlineRules[pick], 0, sizeof(g_outlineRules[pick]));
    return pick;
}

static int nearest_in_table(const unsigned char *tab, int r, int g, int b);
static int region_rw_at(const void *p, size_t len, const char *fn, int line);
static int region_readable_at(const void *p, size_t n, const char *fn, int line);
#define region_rw(p, len)      region_rw_at((p), (len), __FUNCTION__, __LINE__)
#define region_readable(p, n)  region_readable_at((p), (n), __FUNCTION__, __LINE__)

static int owner_recoloured(const Owner *o);

static void build_garment_luts(Owner *o, const unsigned char *clo, HMODULE mod)
{
    (void)mod;
    memcpy(o->palette, clo, 0x400);
    build_owner_luts(o, clo);
    logf("[garment] palette used as authored, %d of 256 entries recoloured",
         owner_recoloured(o));
}

static int claim_garment_owner(const char *key, const unsigned char *table,
                               HMODULE mod)
{
    int i, pick = -1;

    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used && !g_owners[i].sprite &&
            strcmp(g_owners[i].garment, key) == 0) {
            g_owners[i].lastUsed = ++g_ownerClock;
            return i;
        }

    for (i = 1; i < MAX_OWNERS; i++)
        if (!g_owners[i].used) { pick = i; break; }
    if (pick < 0) {
        unsigned oldest = 0xFFFFFFFFu;
        for (i = 1; i < MAX_OWNERS; i++)
            if (g_owners[i].used && g_owners[i].kind == OWNER_GARMENT &&
                g_owners[i].lastUsed < oldest) {
                oldest = g_owners[i].lastUsed;
                pick = i;
            }
    }
    if (pick < 0) {
        logf("all %d owner slots in use -- \"%s\" gets no palette of its own",
             MAX_OWNERS - 1, key);
        return 0;
    }

    retire_capture(pick);
    g_owners[pick].used = 1;
    g_owners[pick].kind = OWNER_GARMENT;
    g_owners[pick].sprite = NULL;
    g_owners[pick].ballz = NULL;
    g_owners[pick].lastUsed = ++g_ownerClock;
    _snprintf(g_owners[pick].garment, sizeof(g_owners[pick].garment) - 1, "%s", key);
    g_owners[pick].garment[sizeof(g_owners[pick].garment) - 1] = 0;
    _snprintf(g_owners[pick].name, sizeof(g_owners[pick].name) - 1, "%s", key);
    g_owners[pick].name[sizeof(g_owners[pick].name) - 1] = 0;
    if (table) {
        build_garment_luts(&g_owners[pick], table, mod);
    } else {
        const unsigned char *c = (const unsigned char *)BZ(VA_bmiColors);
        if (!region_readable(c, 0x400)) {
            g_owners[pick].used = 0;
            return 0;
        }
        memcpy(g_owners[pick].palette, c, 0x400);
        build_owner_luts(&g_owners[pick], c);
    }
    return pick;
}

#define SCRATCH_MAP 4
static void *g_sClone[SCRATCH_MAP];
static void *g_sOrigin[SCRATCH_MAP];

static void *real_port(void *p)
{
    int i, guard;
    for (guard = 0; guard < SCRATCH_MAP && p; guard++) {
        void *next = NULL;
        for (i = 0; i < SCRATCH_MAP; i++)
            if (g_sClone[i] == p) { next = g_sOrigin[i]; break; }
        if (!next) break;
        p = next;
    }
    return p;
}

static unsigned char *plane_for(void *port, int create)
{
    int i, free_slot = -1;
    port = real_port(port);
    unsigned need;

    for (i = 0; i < MAX_PORTS; i++) {
        if (g_planes[i].port == port) return g_planes[i].plane;
        if (!g_planes[i].port && free_slot < 0) free_slot = i;
    }
    if (!create || free_slot < 0) return NULL;

    need = (unsigned)PORT_NUMBYTES(port);
    if (need == 0 || need > 64u * 1024u * 1024u) return NULL;

    g_planes[free_slot].plane = (unsigned char *)VirtualAlloc(
        NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_planes[free_slot].frame = (unsigned char *)VirtualAlloc(
        NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_planes[free_slot].pal = (unsigned char *)VirtualAlloc(
        NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_planes[free_slot].val = (unsigned char *)VirtualAlloc(
        NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_planes[free_slot].plane || !g_planes[free_slot].frame ||
        !g_planes[free_slot].pal || !g_planes[free_slot].val) return NULL;
    g_planes[free_slot].port = port;
    g_planes[free_slot].size = need;
    logf("allocated a %u-byte owner plane for port 0x%08X "
         "(w=%d h=%d rowBytes=%d numBytes=%d; rowBytes*h=%d)",
         need, (unsigned)port, PORT_WIDTH(port), PORT_HEIGHT(port),
         PORT_ROWBYTES(port), PORT_NUMBYTES(port),
         PORT_ROWBYTES(port) * PORT_HEIGHT(port));
    return g_planes[free_slot].plane;
}

static unsigned char *frameplane_for(void *port)
{
    int i;
    port = real_port(port);
    for (i = 0; i < MAX_PORTS; i++)
        if (g_planes[i].port == port) return g_planes[i].frame;
    return NULL;
}

static unsigned char *valplane_for(void *port)
{
    int i;
    port = real_port(port);
    for (i = 0; i < MAX_PORTS; i++)
        if (g_planes[i].port == port) return g_planes[i].val;
    return NULL;
}

static unsigned char *palplane_for(void *port)
{
    int i;
    port = real_port(port);
    for (i = 0; i < MAX_PORTS; i++)
        if (g_planes[i].port == port) return g_planes[i].pal;
    return NULL;
}

static unsigned port_safe_bytes(void *port)
{
    int n = PORT_NUMBYTES(port);
    if (n <= 0 || n > 64 * 1024 * 1024) return 0;
    return (unsigned)n;
}

static int rect_geometry(void *port, const int *rect,
                         unsigned *base, int *w, int *h, int *rowAdv);

static int port_geometry(void *port, const int *rect,
                         unsigned *base, int *w, int *h, int *rowAdv)
{
    int rowBytes = PORT_ROWBYTES(port);
    int height = PORT_HEIGHT(port);
    unsigned safe = port_safe_bytes(port);
    int ox = PORT_ORIGIN_X(port), oy = PORT_ORIGIN_Y(port);
    int l = rect[0] + ox, t = rect[1] + oy, r = rect[2] + ox, b = rect[3] + oy;
    int row0;
    unsigned last;

    if (rowBytes <= 0 || height <= 0 || safe == 0) return 0;
    if (l < 0 || t < 0 || r <= l || b <= t) return 0;
    if (r > rowBytes || b > height) return 0;

    *w = r - l;
    *h = b - t;

    row0 = height - b;
    if (row0 < 0) return 0;
    *base = (unsigned)(row0 * rowBytes + l);
    *rowAdv = rowBytes - *w;

    last = *base + (unsigned)(*h - 1) * (unsigned)rowBytes + (unsigned)(*w);
    if (last > safe) return 0;
    return 1;
}

static int rect_geometry(void *port, const int *rect,
                         unsigned *base, int *w, int *h, int *rowAdv)
{
    if (!port_geometry(port, rect, base, w, h, rowAdv)) return 0;
    return (unsigned)(*w) * (unsigned)(*h) <= MAX_DIFF_PX;
}

typedef void(__fastcall *BabyDraw_t)(void *self, void *edx, int *r1, int *r2,
                                     void *port, int mode);
static BabyDraw_t g_origBabyDraw = NULL;

static volatile int g_bodyCalledOrig = 0;
#define CALL_ORIG_DRAW()                                                       \
    do { g_bodyCalledOrig = 1;                                                 \
         g_origBabyDraw(self, NULL, r1, r2, port, mode); } while (0)

static int g_currentOwner = 0;
static int g_inBabyDraw = 0;

static void babydraw_body(void *self, int *r1, int *r2, void *port, int mode)
{
    int prev = g_currentOwner;
    g_currentOwner = owner_for_sprite(self);
    g_inBabyDraw++;
    CALL_ORIG_DRAW();
    g_inBabyDraw--;
    g_currentOwner = prev;
}

typedef void(__fastcall *BallzFrame_t)(void *self, void *edx, void *port,
                                       const int *rect, void *state);
static BallzFrame_t g_origBallzFrame = NULL;

#define SCRATCH_DEPTH 4

static unsigned char *g_scratchPortAt[SCRATCH_DEPTH];
static unsigned char *g_scratchBitsAt[SCRATCH_DEPTH];
static unsigned g_scratchSizeAt[SCRATCH_DEPTH];
static int g_scratchDepth = 0;
static int g_scratchDeepest = 0;

static unsigned char *g_scratchPort = NULL;
static unsigned char *g_scratchBits = NULL;
static unsigned g_scratchSize = 0;

#define MAX_LAYERS 512

typedef struct {
    int used;
    int owner;
    unsigned seq;
    int l, t, w, h;
    unsigned base;
    int stride;
    unsigned char *px;
    unsigned char *cov;
    unsigned cap;
    unsigned npx;
    int baby;
    void *src;
    unsigned char madeIn;
    int z;
    void *top;
    int zbase;
    int mirror;
} Layer;

static unsigned char g_outlineHNow = 0, g_outlineVNow = 0;
static unsigned char g_outlineHLast = 0, g_outlineVLast = 0;
static int g_noOutlineScope = 0;
static unsigned char g_ownerOutlineH[MAX_OWNERS], g_ownerOutlineV[MAX_OWNERS];

static Layer g_layerPool[2][MAX_LAYERS];
static Layer *g_layers = g_layerPool[0];
static int g_layerCount = 0;
static unsigned g_layerSeq = 0;
static int g_layerZ = 0;
#define Z_PER_SPRITE 65536
#define Z_POST_STACK 0x40000000
static int g_noPostBand = 0;
#define Z_BANNER 0x30000000
#define Z_BBAR   (Z_BANNER + Z_PER_SPRITE)
static void *g_vtBanner = NULL, *g_vtBBar = NULL;
static int g_noUiBand = 0;
static unsigned g_uiBanded = 0;
static int g_noDropGuard = 0;
static unsigned g_dropGuarded = 0;
static int g_noNightRoute = 0;
static int g_dropGuardDiag = 8;
static void *g_topSprite = NULL;
static int g_offStackDiag = 40;
static void *g_offStackSeen[48];
static int g_offStackSeenN = 0;
static int g_topBase = 0;
static int g_noZFollow = 0;
static unsigned g_zRebased = 0;
static int g_zFollowDiag = 8;
static int g_noBabyDirty = 0;
static unsigned g_babyDirtyCleared = 0;
static int g_babyDirtyDiag = 8;
static int g_noOverwriteClaim = 0;
static int g_overwriteJudge = 0;
static unsigned g_overwrittenPx = 0;
static int g_overwriteDiag = 8;
static void **g_stackArr = NULL;
static int g_stackN = 0;
static int g_layerFullSaid = 0;
static int g_dropDiag = 12;
static unsigned g_layerRefused = 0;
static int g_babyZBand = -1;

static int g_photoMode = 0;
static int g_photoSprites = 0;
static struct {
    int count;
    unsigned seq;
    int z, babyZBand;
} g_screenPool;

static void photo_pool_enter(void)
{
    int i;
    if (g_photoMode) return;
    g_screenPool.count = g_layerCount;
    g_screenPool.seq = g_layerSeq;
    g_screenPool.z = g_layerZ;
    g_screenPool.babyZBand = g_babyZBand;
    g_layers = g_layerPool[1];
    for (i = 0; i < MAX_LAYERS; i++) g_layers[i].used = 0;
    g_layerCount = 0;
    g_layerSeq = 0;
    g_layerZ = 0;
    g_babyZBand = -1;
    g_photoSprites = 0;
    g_photoMode = 1;
}

static void photo_pool_leave(void)
{
    if (!g_photoMode) return;
    g_layers = g_layerPool[0];
    g_layerCount = g_screenPool.count;
    g_layerSeq = g_screenPool.seq;
    g_layerZ = g_screenPool.z;
    g_babyZBand = g_screenPool.babyZBand;
    g_photoMode = 0;
}

static int g_hiDiag = 12;

static unsigned hi_checksum(void *port)
{
    const unsigned char *p;
    unsigned n, i, sum = 2166136261u;
    if (!port || !region_rw(port, 0xA0)) return 0;
    p = (const unsigned char *)PORT_BITSHI(port);
    if (!p) return 0;
    n = (unsigned)PORT_NUMBYTES(port);
    if (!n || n > 32u * 1024u * 1024u) return 0;
    if (!region_readable(p, n)) return 0;
    __try {
        for (i = 0; i < n; i += 17) sum = (sum ^ p[i]) * 16777619u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return sum;
}

static int g_traceLeft = 0;
static unsigned g_tracePresents = 0;
static int g_dumpLayers = 0;
#define TRACE_EVERY  600
#define TRACE_BURST  2
static void buf_dump(const unsigned char *bits, int w, int h, int stride,
                     unsigned base, const char *tag, unsigned frame);
static void safe_name(char *out, unsigned n, const char *src);
static void trace_clean(void);
static void who_dump(unsigned frame, const char *who);

static void stage_dump(const unsigned char *buf, void *port,
                       const char *what, const char *who)
{
    char nm[64], tag[128];
    if (g_traceLeft <= 0 || !buf || !port) return;
    safe_name(nm, sizeof(nm), who);
    _snprintf(tag, sizeof(tag) - 1, "%s_%s", what, nm);
    tag[sizeof(tag) - 1] = 0;
    buf_dump(buf, PORT_ROWBYTES(port), PORT_HEIGHT(port),
             PORT_ROWBYTES(port), 0, tag, (unsigned)g_frameId);
}

static int g_markClampDiag = 4;
static unsigned g_layerMissIdx[256];
static unsigned g_layerMiss = 0, g_layerHit = 0;
#define LAYER_DIAG_EVERY 240
static unsigned g_layerDiagTick = 0;
static int g_compDiag = 30;
static unsigned g_paintLayerAgree = 0, g_paintLayerDiffer = 0;
static unsigned g_paintLayerAbsent = 0;
static int g_noPaintFromLayers = 0;
static int g_compositeDiag = 6;
static int g_geomDiag = 20;
static int g_boxDiag = 20;

static unsigned g_bgCalls = 0, g_bgBailArgs = 0, g_bgBailBits = 0,
                g_bgBailGeom = 0, g_bgBailSize = 0, g_bgOk = 0;

static int g_sceneOwner = 0;

#define MAX_FILMBIND 512
static void *g_filmWho[MAX_FILMBIND];
static int g_filmOwnerOf[MAX_FILMBIND];
static int g_filmBindN = 0;
static void *g_filmPend[MAX_FILMBIND];
static int g_filmPendN = 0;
static int g_filmBracket = 0;
static unsigned g_filmBoundHits = 0;
static int g_filmSrcDiag = 0;

static int film_owner_of(void *film)
{
    int i;
    for (i = 0; i < g_filmBindN; i++)
        if (g_filmWho[i] == film) return g_filmOwnerOf[i];
    return 0;
}

static int film_bind_one(void *film, int owner)
{
    if (!film || owner <= 0) return 0;
    if (film_owner_of(film)) return 0;
    if (g_filmBindN >= MAX_FILMBIND) return 0;
    g_filmWho[g_filmBindN] = film;
    g_filmOwnerOf[g_filmBindN] = owner;
    g_filmBindN++;
    return 1;
}

static void film_bind_pending(int owner, const char *what)
{
    int i, n = 0;
    for (i = 0; i < g_filmPendN; i++) {
        if (film_owner_of(g_filmPend[i])) continue;
        if (g_filmBindN >= MAX_FILMBIND) break;
        g_filmWho[g_filmBindN] = g_filmPend[i];
        g_filmOwnerOf[g_filmBindN] = owner;
        g_filmBindN++;
        n++;
    }
    g_filmPendN = 0;
    logf("[palette] %d picture(s) loaded from %s are bound to owner %d (%s) "
         "-- one file, one palette.bmp, so every one of them resolves the way "
         "that file's background does.", n, what, owner,
         (owner > 0 && owner < MAX_OWNERS && g_owners[owner].used)
             ? g_owners[owner].name : "?");
}

static unsigned g_orphanFilm = 0;
static int g_orphanSeen = 0;
static void *g_orphanWho[32];
static unsigned g_rollPresents = 0;
static unsigned g_oursOnly = 0, g_engineFallback = 0;
static unsigned g_ownerlessPx = 0;

static unsigned char *g_cmpHit = NULL;
static unsigned g_cmpHitCap = 0;
static int g_uncapDiag = 12;
static int g_compDumpLeft = 0;
static int g_bailDiag = 12;
static unsigned g_bigComposites = 0, g_fallbackOffPort = 0;
static int g_bigDiag = 6;
static unsigned g_compositedFrame = 0xFFFFFFFFu;
static int g_edgeDiag = 16;

static unsigned char *g_bgPx = NULL, *g_bgCov = NULL;
static unsigned g_bgCap = 0, g_bgPxSeen = 0;
static int g_bgStride = 0;
static int g_bgDiag = 4;
static void *g_bgPort = NULL;
static unsigned g_bgWrongPort = 0;
#define BGOWN_STOCK 255
static unsigned char *g_spOwn = NULL, *g_bgOwn = NULL;
static unsigned g_spOwnCap = 0, g_bgOwnCap = 0;
static void *g_spOwnPort = NULL;
static unsigned g_bgOwnPx = 0;
static int g_bgOwnRow0 = 0, g_bgOwnRow1 = -1;
static int g_bgOwnCol0 = 0, g_bgOwnCol1 = -1;
static unsigned g_bgOwnPainted = 0;
static int g_bgOwnDiag = 6;
static int g_noBgOwn = 0;
static unsigned char *g_cmpCov = NULL, *g_cmpEdge = NULL;
static unsigned char *g_cmpWho = NULL;
static unsigned g_cmpCap = 0;
static unsigned g_silPx = 0;
static int g_keyHosting = 0;
static int g_hostDoubleDiag = 4;

static int g_filmOpen = 0, g_filmOwner = 0;
static unsigned char *g_filmBits = NULL, *g_filmSave = NULL;
static unsigned g_filmBase = 0;
static int g_filmW = 0, g_filmH = 0, g_filmRowAdv = 0;
static int g_filmL = 0, g_filmT = 0;
static unsigned g_filmParts = 0;
static int g_filmDiag = 8;
static int g_filmDepth = 0;

static unsigned char *g_fsPort = NULL, *g_fsBits = NULL;
static unsigned g_fsCap = 0;
static unsigned g_fsAgree = 0, g_fsDiffer = 0, g_fsExactPx = 0;
static int g_fsVerify = 12;

static unsigned char *g_fmMask = NULL;
static unsigned g_fmCap = 0, g_fmMarked = 0, g_fmRefused = 0;
static int g_filmAllDiag = 60;

static int g_noHeldLayer = 0;
static int g_heldIdOk = -1;
static unsigned char *g_heldMask = NULL;
static unsigned g_heldCap = 0;
static unsigned char *g_heldVal = NULL;
static unsigned char *g_heldSave = NULL;
static int g_heldLive = 0;
static int g_heldDepth = 0;
#define MAX_HELD 8
typedef struct {
    void *sprite;
    Layer *ly;
    unsigned seq;
    unsigned char *bits;
    unsigned base;
    int w, h, stride;
} HeldDraw;
static HeldDraw g_held[MAX_HELD];
static int g_heldN = 0;
static unsigned g_heldDraws = 0, g_heldToyPx = 0, g_heldSame = 0, g_heldLater = 0,
                g_heldRefused = 0, g_heldNoId = 0, g_heldNoRoom = 0,
                g_heldFaults = 0;
static int g_heldDiag = 6, g_heldNoIdDiag = 3;
static int g_noBallzKey = 0;
static unsigned g_looseDraws = 0, g_loosePx = 0, g_looseSame = 0;
static int g_noGuestLayer = 0;
static unsigned g_guestDraws = 0, g_guestPx = 0, g_guestSame = 0,
                g_guestRefused = 0;
static int g_guestDiag = 6;
static int g_noBabyPortClip = 0;
static unsigned g_babyCut = 0, g_babyOffPort = 0;
static int g_babyCutDiag = 6;
static int port_clip(void *port, const int *rect, int *out);
static int g_noHeldPicture = 0;
static unsigned g_heldPictures = 0;
static int g_noSlotFileCheck = 0;
static unsigned g_slotRehomed = 0;
static int g_hostRectL = 0, g_hostRectT = 0, g_hostRectR = -1, g_hostRectB = -1;
static int g_stageOwnerNow = 0;

#define OFF_Alpo_reflectPort  0x44BC
#define MAX_READBACK          8
#define MIRROR_MAX_PX         (1024 * 1024)
typedef struct {
    void *port;
    int w, h;
    HDC dc;
    HBITMAP bmp, old;
    unsigned *bits;
    int ok;
} MirrorShot;
static MirrorShot g_mirrors[MAX_READBACK];
static int g_readbackN = 0, g_readbackNext = 0;
static int g_stageFilmOwner = -1;
static int g_noMirrorPalette = 0, g_noMirrorFlip = 0;
static int g_noShelfClothes = 0;
static unsigned g_shelfClothes = 0;
static int g_shelfClothesDiag = 6;
static unsigned g_mirrorDraws = 0, g_mirrorShots = 0, g_mirrorPx = 0, g_mirrorNoShot = 0;
static int g_mirrorDiag = 4;

static void mirror_free(MirrorShot *m)
{
    if (m->dc && m->old) SelectObject(m->dc, m->old);
    if (m->bmp) DeleteObject(m->bmp);
    if (m->dc) DeleteDC(m->dc);
    memset(m, 0, sizeof(*m));
}

static MirrorShot *mirror_for_port(void *port)
{
    MirrorShot *m;
    int i;
    for (i = 0; i < g_readbackN; i++)
        if (g_mirrors[i].port == port) return &g_mirrors[i];
    if (g_readbackN < MAX_READBACK) {
        m = &g_mirrors[g_readbackN++];
    } else {
        m = &g_mirrors[g_readbackNext];
        g_readbackNext = (g_readbackNext + 1) % MAX_READBACK;
        mirror_free(m);
    }
    memset(m, 0, sizeof(*m));
    m->port = port;
    logf("[mirror] the game copied a piece of the window into port %p -- a "
         "sprite whose reflect port that is shows the screen (%d such port(s) "
         "known).", port, g_readbackN);
    return m;
}

static void mirror_shot(void *port, HDC screen, int l, int t, int w, int h)
{
    MirrorShot *m = mirror_for_port(port);
    int x, y;

    if (g_noMirrorFlip || !screen || w <= 0 || h <= 0 ||
        (unsigned)w * (unsigned)h > MIRROR_MAX_PX) {
        m->ok = 0;
        return;
    }
    if (m->w != w || m->h != h || !m->bits) {
        BITMAPINFO bi;
        void *bits = NULL;
        void *keep = m->port;
        mirror_free(m);
        m->port = keep;
        memset(&bi, 0, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        m->dc = CreateCompatibleDC(NULL);
        m->bmp = m->dc ? CreateDIBSection(m->dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
        if (!m->dc || !m->bmp || !bits) {
            mirror_free(m);
            m->port = keep;
            return;
        }
        m->old = (HBITMAP)SelectObject(m->dc, m->bmp);
        m->bits = (unsigned *)bits;
        m->w = w;
        m->h = h;
    }
    if (!BitBlt(m->dc, 0, 0, w, h, screen, l, t, SRCCOPY)) {
        m->ok = 0;
        return;
    }
    GdiFlush();
    for (y = 0; y < h; y++) {
        unsigned *row = m->bits + (size_t)y * w;
        for (x = 0; x < w / 2; x++) {
            unsigned a = row[x];
            row[x] = row[w - 1 - x];
            row[w - 1 - x] = a;
        }
    }
    m->ok = 1;
    g_mirrorShots++;
}

static int sprite_shows_the_screen(void *sprite)
{
    void *port;
    int i;
    if (g_noMirrorPalette || !g_readbackN) return 0;
    if (!region_rw(sprite, OFF_Alpo_reflectPort + 4)) return 0;
    port = *(void **)((char *)sprite + OFF_Alpo_reflectPort);
    if (!port) return 0;
    for (i = 0; i < g_readbackN; i++)
        if (g_mirrors[i].port == port) return i + 1;
    return 0;
}
static unsigned g_hostKeptPx = 0;

static int g_nested[MAX_LAYERS];
static int g_nestedN = 0;
static int g_noNestedBySeq = 0;

static int g_nestedHasBaby = 0;

static void nested_collect(unsigned seqMark, int indexMark, int stride)
{
    int li;
    g_nestedN = 0;
    g_nestedHasBaby = 0;
    for (li = g_noNestedBySeq ? indexMark : 0; li < g_layerCount; li++) {
        Layer *lz = &g_layers[li];
        if (!lz->used || !lz->cov || lz->stride != stride) continue;
        if (!g_noNestedBySeq && lz->seq < seqMark) continue;
        if (lz->baby) g_nestedHasBaby = 1;
        g_nested[g_nestedN++] = li;
    }
}

static Layer *g_hitL[MAX_LAYERS];
static size_t g_hitK[MAX_LAYERS];

static int nested_hits(unsigned pxOff, int stride, Layer **hl, size_t *hk)
{
    int ni, n = 0;
    for (ni = 0; ni < g_nestedN; ni++) {
        Layer *lz = &g_layers[g_nested[ni]];
        unsigned rel;
        int lx, lyy;
        size_t k;
        if (!lz->used || !lz->cov) continue;
        if (pxOff < lz->base) continue;
        rel = pxOff - lz->base;
        lyy = (int)(rel / (unsigned)stride);
        lx = (int)(rel % (unsigned)stride);
        if (lx >= lz->w || lyy >= lz->h) continue;
        k = (size_t)lyy * lz->w + lx;
        if (!lz->cov[k]) continue;
        hl[n] = lz;
        hk[n] = k;
        n++;
    }
    return n;
}

static int covered_decide(Layer *const *hl, const size_t *hk, int n,
                          int sceneIdx, Layer **under, size_t *underAt,
                          int *nUnderOut)
{
    int i, nUnder = 0, keep = 0;

    *nUnderOut = 0;
    if (n <= 0) return 0;
    for (i = 0; i < n; i++) {
        Layer *lz = hl[i];
        size_t k = hk[i];
        if (g_noOverwriteClaim || sceneIdx < 0 || lz->baby || !lz->px ||
            lz->px[k] == (unsigned char)sceneIdx || nUnder >= 16)
            keep = 1;
        else {
            under[nUnder] = lz;
            underAt[nUnder] = k;
            nUnder++;
        }
    }
    if (keep) return 1;
    *nUnderOut = nUnder;
    return 0;
}

static void covered_release(Layer *const *under, const size_t *underAt,
                            int nUnder, int sceneIdx)
{
    int li;
    if (nUnder <= 0) return;
    for (li = 0; li < nUnder; li++) {
        under[li]->cov[underAt[li]] = 0;
        if (under[li]->npx) under[li]->npx--;
    }
    g_overwrittenPx++;
    if (g_overwriteDiag > 0) {
        g_overwriteDiag--;
        logf("[layers] a pixel %d nested layer(s) covered was written again by "
             "the draw that enclosed them (the port holds %d there, none of "
             "them recorded it) -- it is the enclosing draw's, and the nested "
             "layers gave it up. This is text over tiles.", nUnder, sceneIdx);
    }
}

static int covered_judge(Layer *const *hl, const size_t *hk, int n,
                         int sceneIdx)
{
    Layer *under[16];
    size_t underAt[16];
    int nUnder;
    if (covered_decide(hl, hk, n, sceneIdx, under, underAt, &nUnder))
        return 1;
    covered_release(under, underAt, nUnder, sceneIdx);
    return 0;
}

static int covered_by_later_layer(unsigned pxOff, int stride, int sceneIdx)
{
    int n = nested_hits(pxOff, stride, g_hitL, g_hitK);
    return covered_judge(g_hitL, g_hitK, n, sceneIdx);
}
static unsigned g_renderFills = 0;
static int g_inHerRender = 0;
static unsigned g_herRenderNo = 0;
static unsigned char *g_silMask = NULL;
static unsigned g_silCap = 0;
static unsigned g_silClipped = 0;
static int g_silDiag = 6;
static int g_silDilate = 3;
static int g_xstageMask = 1;
static int g_showEmboss = 0;
static unsigned char *g_embossMask = NULL;
static unsigned g_embossMaskCap = 0;
static unsigned g_embossPx = 0;
static int g_embossDiag = 6;
#define BZ_EMBOSS_MARK  229

static void layers_reset(void)
{
    int i;
    for (i = 0; i < MAX_LAYERS; i++) g_layers[i].used = 0;
    g_layerCount = 0;
    g_layerSeq = 0;
    g_layerZ = 0;
    g_babyZBand = -1;
}

static unsigned char g_layerFrame = 0xFF;
static int g_layerFrameSet = 0;

static void layers_drop_all_of_owner(int owner)
{
    int i, n = 0;
    if (owner < 0) return;
    for (i = 0; i < g_layerCount; i++)
        if (g_layers[i].used &&
            (g_layers[i].owner == owner || g_layers[i].baby == owner)) {
            g_layers[i].used = 0;
            n++;
        }
    if (n && g_dropDiag > 0) {
        g_dropDiag--;
        logf("[layers] owner %d retired -- %d layer(s) released", owner, n);
    }
}

static void layers_drop_owner(int owner, unsigned base, int w, int h,
                              int stride, void *top)
{
    int i, n = 0, row0, col0;
    if (owner < 0 || stride <= 0 || w <= 0 || h <= 0) return;
    row0 = (int)(base / (unsigned)stride);
    col0 = (int)(base % (unsigned)stride);
    for (i = 0; i < g_layerCount; i++) {
        Layer *ly = &g_layers[i];
        int lr, lc;
        if (!ly->used || ly->owner != owner || ly->stride != stride) continue;
        lr = (int)(ly->base / (unsigned)stride);
        lc = (int)(ly->base % (unsigned)stride);
        if (lc + ly->w <= col0 || lc >= col0 + w) continue;
        if (lr + ly->h <= row0 || lr >= row0 + h) continue;
        if (!g_noDropGuard && top && ly->top && ly->top != top) {
            g_dropGuarded++;
            if (g_dropGuardDiag > 0) {
                g_dropGuardDiag--;
                logf("[sprite] a draw inside sprite %p did not release a layer "
                     "of owner %d that sprite %p made -- same palette, "
                     "different top-level sprite.", top, owner, ly->top);
            }
            continue;
        }
        ly->used = 0;
        n++;
    }
    (void)n;
}

static unsigned g_fsDraws = 0, g_fsBailNest = 0, g_fsBailArgs = 0,
                g_fsBailGeom = 0, g_fsBailTooBig = 0, g_fsBailBounds = 0,
                g_fsBailOwner = 0, g_fsLayers = 0, g_fsBailNoBuf = 0;
static unsigned g_fsNothing = 0;
static unsigned g_sdDraws = 0, g_sdNoPalette = 0, g_sdNested = 0,
                g_sdBailGeom = 0, g_sdNotExact = 0, g_sdLayers = 0;

static unsigned g_srcDrops = 0, g_srcMoved = 0;
static int g_srcDiag = 12;

static void layers_drop_src(void *src, unsigned base, int w, int h, int stride)
{
    int i, n = 0, moved = 0, row0 = 0, col0 = 0;
    if (!src) return;
    if (stride > 0) {
        row0 = (int)(base / (unsigned)stride);
        col0 = (int)(base % (unsigned)stride);
    }
    for (i = 0; i < g_layerCount; i++) {
        Layer *ly = &g_layers[i];
        if (!ly->used || ly->src != src || ly->madeIn == g_frameId) continue;
        if (stride > 0 && ly->stride == stride) {
            int lr = (int)(ly->base / (unsigned)stride);
            int lc = (int)(ly->base % (unsigned)stride);
            if (lc + ly->w <= col0 || lc >= col0 + w ||
                lr + ly->h <= row0 || lr >= row0 + h)
                moved++;
        }
        ly->used = 0;
        n++;
    }
    if (!n) return;
    g_srcDrops += (unsigned)n;
    g_srcMoved += (unsigned)moved;
    if (moved && g_srcDiag > 0) {
        g_srcDiag--;
        logf("[sprite] %p drew again and released %d of its own layer(s), %d "
             "of them NOWHERE NEAR the new rect -- that sprite moved, and "
             "every one of those would have stayed on screen as a stamp.",
             src, n, moved);
    }
}

static unsigned g_dirtyRects = 0, g_dirtyPx = 0, g_dirtyDropped = 0;
static int g_dirtyDiag = 10;
static void layers_dirty_rect(unsigned base, int rw, int rh, int stride)
{
    int i, row0, col0, dropped = 0, touched = 0, stale = 0;
    unsigned cleared = 0;

    if (stride <= 0 || rw <= 0 || rh <= 0) return;
    row0 = (int)(base / (unsigned)stride);
    col0 = (int)(base % (unsigned)stride);

    for (i = 0; i < g_layerCount; i++) {
        Layer *ly = &g_layers[i];
        int lr, lc, y0, y1, x0, x1, y, hit = 0;
        if (!ly->used || !ly->cov) continue;
        if (ly->stride != stride) continue;
        if (ly->baby && g_noBabyDirty) continue;
        if (ly->madeIn == g_frameId) continue;
        stale++;
        lr = (int)(ly->base / (unsigned)stride);
        lc = (int)(ly->base % (unsigned)stride);
        y0 = lr > row0 ? lr : row0;
        y1 = (lr + ly->h) < (row0 + rh) ? (lr + ly->h) : (row0 + rh);
        x0 = lc > col0 ? lc : col0;
        x1 = (lc + ly->w) < (col0 + rw) ? (lc + ly->w) : (col0 + rw);
        if (y0 >= y1 || x0 >= x1) continue;
        for (y = y0; y < y1; y++) {
            unsigned c = k_clear_row(ly->cov + (size_t)(y - lr) * ly->w +
                                         (x0 - lc), x1 - x0);
            if (!c) continue;
            ly->npx = ly->npx > c ? ly->npx - c : 0;
            cleared += c;
            hit = 1;
        }
        if (!hit) continue;
        touched++;
        if (ly->baby) {
            g_babyDirtyCleared++;
            if (g_babyDirtyDiag > 0) {
                g_babyDirtyDiag--;
                logf("[dirty] the engine restored %dx%d at %d,%d over a baby's "
                     "layer from an earlier frame (owner %d, %d px left) -- "
                     "she is not drawn there any more, so it is cleared. This "
                     "is a baby who left the screen.",
                     rw, rh, col0, row0, ly->baby, (int)ly->npx);
            }
        }
        if (!ly->npx) { ly->used = 0; dropped++; }
    }

    g_dirtyRects++;
    g_dirtyPx += cleared;
    g_dirtyDropped += (unsigned)dropped;
    if (cleared && g_dirtyDiag > 0) {
        g_dirtyDiag--;
        logf("[dirty] the engine redrew %dx%d at %d,%d -- cleared %u stale px "
             "from %d layer(s), released %d (%d stale layer(s) overlapped). A "
             "sprite that moved or was destroyed stops being painted, from the "
             "engine's own dirty region, no buffer read.",
             rw, rh, col0, row0, cleared, touched, dropped, stale);
    }
}

static void layers_frame(void)
{
    if (!g_layerFrameSet || g_layerFrame != g_frameId) {
        g_layerFrame = g_frameId;
        g_layerFrameSet = 1;
    }
}

static Layer *layer_open(void *src, int owner, int l, int t, int w, int h,
                         unsigned base, int stride)
{
    Layer *ly;
    unsigned need;

    if (w <= 0 || h <= 0) return NULL;
    need = (unsigned)w * (unsigned)h;

    ly = NULL;
    {
        int fi;
        for (fi = 0; fi < g_layerCount; fi++)
            if (!g_layers[fi].used) { ly = &g_layers[fi]; break; }
    }
    if (!ly) {
        if (g_layerCount >= MAX_LAYERS) {
            if (!g_layerFullSaid) {
                g_layerFullSaid = 1;
                logf("!!! the layer table is full at %d -- everything drawn "
                     "after this is MISSING from the composite.", MAX_LAYERS);
            }
            g_layerRefused++;
            return NULL;
        }
        ly = &g_layers[g_layerCount];
    }
    if (ly->cap < need) {
        if (ly->px) VirtualFree(ly->px, 0, MEM_RELEASE);
        if (ly->cov) VirtualFree(ly->cov, 0, MEM_RELEASE);
        ly->px = (unsigned char *)VirtualAlloc(NULL, need,
                                               MEM_COMMIT | MEM_RESERVE,
                                               PAGE_READWRITE);
        ly->cov = (unsigned char *)VirtualAlloc(NULL, need,
                                                MEM_COMMIT | MEM_RESERVE,
                                                PAGE_READWRITE);
        if (!ly->px || !ly->cov) {
            if (ly->px) VirtualFree(ly->px, 0, MEM_RELEASE);
            if (ly->cov) VirtualFree(ly->cov, 0, MEM_RELEASE);
            ly->px = ly->cov = NULL;
            ly->cap = 0;
            return NULL;
        }
        ly->cap = need;
    }
    memset(ly->cov, 0, need);
    ly->src = src;
    ly->madeIn = g_frameId;
    if (ly == &g_layers[g_layerCount]) g_layerCount++;
    ly->used = 1;
    ly->owner = owner;
    ly->baby = 0;
    ly->mirror = 0;
    ly->seq = g_layerSeq++;
    ly->z = g_layerZ++;
    ly->top = g_topSprite;
    ly->zbase = g_topBase;
    if (!ly->top && !g_photoMode && g_sceneOwner > 0 && g_offStackDiag > 0) {
        int si, seen = 0;
        for (si = 0; si < g_offStackSeenN; si++)
            if (g_offStackSeen[si] == src) { seen = 1; break; }
        if (!seen) {
            if (g_offStackSeenN < 48) g_offStackSeen[g_offStackSeenN++] = src;
            g_offStackDiag--;
            logf("[z] a picture at %d,%d (%dx%d, owner %d, source %p) was layered "
                 "outside the engine's sprite stack: z %d, %s.", l, t, w, h,
                 owner, src, ly->z,
                 ly->z >= Z_POST_STACK ? "in front of every sprite"
                 : ly->z >= Z_BANNER ? "the bars' band" : "a slot's band");
        }
    }
    ly->l = l; ly->t = t; ly->w = w; ly->h = h;
    ly->base = base;
    ly->stride = stride;
    ly->npx = 0;
    if (g_traceLeft > 0)
        logf("[trace] LAYER  seq %2u owner %-3d box(%d,%d %dx%d) base %u stride %d",
             ly->seq, owner, l, t, w, h, base, stride);
    return ly;
}

#define SCRATCH_PORT_BYTES 0xC0

static const unsigned g_ballzDwordOffs[] = { 0xD900, 0xD904, 0xD908, 0xD90C };
static const unsigned g_ballzByteOffs[]  = { 0x966C, 0xAE1C };
static unsigned g_ballzDwordSave[4];
static unsigned char g_ballzByteSave[2];
static int g_inMaskPass = 0;
static int g_stageDepth = 0;
static int g_babyNestedThisDraw = 0;
static int g_babyInThisDraw = 0;
static int g_q1BabyNested = 0;
static int g_q1BabyOwn    = 0;
#define SPLIT_DIAG_EACH 6
static signed char g_splitDiag[MAX_OWNERS];
static int g_splitDiagInit = 0;
static unsigned g_nestedBallFills = 0;
static int g_hostSlot = 0;
static unsigned char g_babyIdxEver[256];
static int g_learnDiag = 6;
static int g_ballzDepth = 0;
static int g_ballzStage = 0;
static int g_claimDiagLeft = 20;
static int g_snapshotOwner = 0;

static int region_rw_at(const void *p, size_t len, const char *fn, int line)
{
    MEMORY_BASIC_INFORMATION mbi;
    const char *start = (const char *)p;
    const char *end = start + len;
    unsigned asks0 = g_memoAsks;
    int ok = 1;
    int td = -1;
    __int64 t0 = 0;
    if (!p || end < start) return 0;
    if (g_bztOn && (++g_bztCheckSeq % BZT_CHECK_SAMPLE) == 0) {
        td = bzt_enter(BZT_MEMCHECK, 0);
        t0 = g_bztLast;
    }

    while (start < end) {
        if (!memo_query(start, &mbi)) { ok = 0; break; }
        if (mbi.State != MEM_COMMIT) { ok = 0; break; }
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) { ok = 0; break; }
        if (!(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY |
                             PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
            ok = 0;
            break;
        }
        start = (const char *)mbi.BaseAddress + mbi.RegionSize;
    }
    if (td >= 0) {
        bzt_leave(td);
        bzt_site(fn, line, BZT_CHECK_SAMPLE, g_memoAsks - asks0,
                 g_bztLast - t0);
    }
    return ok;
}

static int region_readable_at(const void *p, size_t len, const char *fn,
                              int line)
{
    MEMORY_BASIC_INFORMATION mbi;
    const char *start = (const char *)p;
    const char *end = start + len;
    unsigned asks0 = g_memoAsks;
    int ok = 1;
    int td = -1;
    __int64 t0 = 0;
    if (!p || end < start) return 0;
    if (g_bztOn && (++g_bztCheckSeq % BZT_CHECK_SAMPLE) == 0) {
        td = bzt_enter(BZT_MEMCHECK, 0);
        t0 = g_bztLast;
    }

    while (start < end) {
        if (!memo_query(start, &mbi)) { ok = 0; break; }
        if (mbi.State != MEM_COMMIT) { ok = 0; break; }
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) { ok = 0; break; }
        start = (const char *)mbi.BaseAddress + mbi.RegionSize;
    }
    if (td >= 0) {
        bzt_leave(td);
        bzt_site(fn, line, BZT_CHECK_SAMPLE, g_memoAsks - asks0,
                 g_bztLast - t0);
    }
    return ok;
}

static void save_ballz_fields(void *o)
{
    int i;
    for (i = 0; i < 4; i++)
        g_ballzDwordSave[i] = *(unsigned *)((char *)o + g_ballzDwordOffs[i]);
    for (i = 0; i < 2; i++)
        g_ballzByteSave[i] = *((unsigned char *)o + g_ballzByteOffs[i]);
}

static void restore_ballz_fields(void *o)
{
    int i;
    for (i = 0; i < 4; i++)
        *(unsigned *)((char *)o + g_ballzDwordOffs[i]) = g_ballzDwordSave[i];
    for (i = 0; i < 2; i++)
        *((unsigned char *)o + g_ballzByteOffs[i]) = g_ballzByteSave[i];
}

static void *make_scratch_port(void *port)
{
    unsigned need = port_safe_bytes(port);
    int d = g_scratchDepth;

    if (!need || d >= SCRATCH_DEPTH) return NULL;

    if (!g_scratchPortAt[d]) {
        g_scratchPortAt[d] = (unsigned char *)VirtualAlloc(
            NULL, SCRATCH_PORT_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_scratchPortAt[d]) return NULL;
    }
    if (g_scratchSizeAt[d] < need) {
        if (g_scratchBitsAt[d]) VirtualFree(g_scratchBitsAt[d], 0, MEM_RELEASE);
        g_scratchBitsAt[d] = (unsigned char *)VirtualAlloc(
            NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_scratchBitsAt[d]) { g_scratchSizeAt[d] = 0; return NULL; }
        g_scratchSizeAt[d] = need;
        logf("scratch silhouette buffer at depth %d is now %u bytes", d, need);
    }

    if (!region_rw(port, SCRATCH_PORT_BYTES)) return NULL;

    memcpy(g_scratchPortAt[d], port, SCRATCH_PORT_BYTES);
    *(unsigned char **)(g_scratchPortAt[d] + OFF_Port_bits8) = g_scratchBitsAt[d];

    if (d < SCRATCH_MAP) {
        g_sClone[d] = g_scratchPortAt[d];
        g_sOrigin[d] = real_port(port);
    }
    g_scratchPort = g_scratchPortAt[d];
    g_scratchBits = g_scratchBitsAt[d];
    g_scratchSize = g_scratchSizeAt[d];
    g_scratchDepth = d + 1;
    if (g_scratchDepth > g_scratchDeepest) {
        g_scratchDeepest = g_scratchDepth;
        if (g_scratchDepth > 1)
            logf("[scratch] nested to depth %d -- a draw ran inside another "
                 "draw and got its own buffer instead of the enclosing one",
                 g_scratchDepth);
    }
    return g_scratchPort;
}

static void scratch_pop(void)
{
    int d;
    if (g_scratchDepth <= 0) return;
    g_scratchDepth--;
    d = g_scratchDepth - 1;
    if (d >= 0) {
        g_scratchPort = g_scratchPortAt[d];
        g_scratchBits = g_scratchBitsAt[d];
        g_scratchSize = g_scratchSizeAt[d];
    } else {
        g_scratchPort = NULL;
        g_scratchBits = NULL;
        g_scratchSize = 0;
    }
}

#define BZ_COVER_NONE   0
#define BZ_COVER_BODY   1
#define BZ_COVER_CLOTH  2
#define BZ_COVER_NOTHERS 255
static unsigned char *g_clothMask = NULL;
static unsigned char *g_clothWho = NULL;
static unsigned char *g_ballVal = NULL;
static unsigned g_overdrawnPx = 0;
static unsigned g_overdrawnIdx[256];
static unsigned char *g_foreignMask = NULL;
static unsigned char *g_foreignSave = NULL;
static unsigned g_foreignCap = 0;
static int g_foreignLive = 0;
static unsigned g_foreignPx = 0;
static unsigned g_clothBase = 0;
static int g_clothStride = 0;
static unsigned g_refPx = 0, g_refIdx[256];
static int g_refDiag = 6;
static int g_fillNoKey = 0;
static int g_clothL, g_clothT, g_clothR, g_clothB;
static int g_clothW, g_clothH;
static int g_clothLive = 0;
static int g_clothBall = -1;
static int g_clothBallColour = -1;
static void *g_clothCrb = NULL;
static int g_paintBallDepth = 0;
static int g_paintBallBall = -1;
static const void *g_clothState = NULL;
static const void *g_clothPoints = NULL;
static int g_layerCover = -1;
static int g_layersOn = 0;
static int g_layerDiag = 8;
static unsigned g_layeredFills = 0;
static int g_geoDiag = 6;
static int geometry_fits(void *ci, void *ballz);
static int g_eyeDepth = 0;
static int g_noIrisTex = 0;
static int g_irisArmed = 0;
static void *g_irisBallz = NULL;
static const void *g_irisState = NULL;
static const void *g_irisPoints = NULL;
static int g_irisBall = -1;
static unsigned g_irisFills = 0, g_irisTextured = 0, g_irisTaken = 0;
static int g_irisDiag = 4;
static unsigned g_eyeFills = 0;
static unsigned g_pbFills = 0, g_pbRectMoved = 0;
static int g_pbRectDiag = 6;
static void *g_clothBallz = NULL;
static void *g_clothLinez = NULL;
static int g_clothNumBalls = 0;
static int g_clothDiagLeft = 20;
static int g_clothLogBudget = 400;
static int g_clothFills = 0;
static int g_clothBalls = 0;
static int g_clothAdded = 0;
static int g_clothPx = 0;
static int g_clothCovered = 0;
static int g_clothGarment = 0;
static int g_clothOwnPx = 0;
static int g_clothMarkSeen = 0;
static int g_noBallBodyPx = 0;
static unsigned g_noBallIdxHist[256];

static int g_gdiBypassPx = 0;

static unsigned g_stripeMark[2][4];
static unsigned g_cloIdxHist[256], g_bodIdxHist[256];

static unsigned g_primKeyedPx = 0, g_primKeyedPut = 0;
static unsigned g_primKeyedIdx[256];
static unsigned g_primKeyCalls = 0, g_primKeyErased = 0;
static unsigned g_primDrew = 0, g_primMarked = 0, g_primOffMask = 0;
static unsigned g_dolCalls = 0, g_dolPassed = 0;
static unsigned g_fillDeclined = 0, g_fillDeclinedLive = 0;
static unsigned g_fillDeclinedNoBall = 0, g_fillDeclinedMode[8];
static int g_fillDeclineDiag = 10;
#define MODE_SLOTS 6
static int g_modeVal[MODE_SLOTS];
static unsigned g_modePx[MODE_SLOTS];
static unsigned g_modeIdx[MODE_SLOTS][256];
static int g_modeCount = 0;
static int g_curFillMode = -999;
static int g_orderLeft = 0;
static unsigned g_orderTick = 0;
#define ORDER_EVERY  900
#define ORDER_EVENTS 45

static void order_note(const char *what, int which, int extra)
{
    if (g_orderLeft <= 0) return;
    g_orderLeft--;
    logf("[order] %-18s %4d  (%d)", what, which, extra);
}

static int mode_slot(int mode)
{
    int i;
    for (i = 0; i < g_modeCount; i++)
        if (g_modeVal[i] == mode) return i;
    if (g_modeCount >= MODE_SLOTS) return -1;
    g_modeVal[g_modeCount] = mode;
    return g_modeCount++;
}
static unsigned g_peDrew = 0, g_peMarked = 0, g_ballOverPrim = 0;
static unsigned g_xdlCalls = 0, g_xdlGated = 0, g_xdlBracketSet = 0;
static unsigned g_xdlNoBracket = 0, g_xdlNoBox = 0, g_xdlSentinel = 0;
static unsigned g_primBeginFail = 0;
static int g_stripeDiag = 6;
static int g_madeDiag = 6;
#define BZ_STRIPE_RED   229
#define BZ_STRIPE_BLUE  117

static unsigned g_bodyMarkPx = 0, g_noneMarkPx = 0;
static unsigned g_bodyIdxHist[256], g_noneIdxHist[256];
static int g_teeDiag = 12;
static int g_texDiagLeft = 12;
static int g_ballDrawDiag = 10;
static int g_garmentPxDiag = 20;

static int g_clothPortDiag = 4;

#define CLOTH_BALL_MAX (512 * 512)

#define MAX_CLOTHMAPS 64
#define MAX_MAP_BALLS 512

static int g_ballColour[MAX_MAP_BALLS];

static unsigned g_whoHist[MAX_MAP_BALLS];
static int g_whoDiag = 6;

static unsigned char g_bpCover[MAX_MAP_BALLS];
static unsigned g_bpPx[MAX_MAP_BALLS];
static int g_bpTopIdx[MAX_MAP_BALLS];
static unsigned g_bpTopN[MAX_MAP_BALLS];
static int g_ballTableDiag = 4;
static unsigned char *g_clothSave = NULL;
static unsigned char *g_clothPassMask = NULL;
static unsigned char g_crbSnap[BZ_CRB_SNAP];
static int g_exactEmbossOff = 0;
static int g_linezOff = 0;
static unsigned g_linePx = 0, g_lineFixPx = 0;
static unsigned g_twoPassMissPx = 0, g_twoPassPx = 0;
static unsigned g_maskOverPx = 0, g_maskOverTeePx = 0;
static unsigned g_unmarkedPx = 0;
static int g_outsideDiag = 8;

static int g_clothesFollowBaby = 0;

static int g_showClothes = 0;
static int g_dbgBare = 0, g_dbgOwn = 0;

static int g_exactBallzOff = 0;
static unsigned g_exactBallPx = 0, g_compareBallPx = 0;
static unsigned g_paintCoverPx = 0;

static unsigned g_ballFillCount = 0;

static void build_flat_owner(int slot, const char *name, int r, int g, int b)
{
    unsigned char table[0x400];
    int i;
    for (i = 0; i < 256; i++) {
        table[i * 4 + 0] = (unsigned char)b;
        table[i * 4 + 1] = (unsigned char)g;
        table[i * 4 + 2] = (unsigned char)r;
        table[i * 4 + 3] = 0;
    }
    g_owners[slot].used = 1;
    g_owners[slot].kind = OWNER_GARMENT;
    g_owners[slot].sprite = NULL;
    g_owners[slot].ballz = NULL;
    g_owners[slot].lastUsed = 0xFFFFFFFFu;
    _snprintf(g_owners[slot].garment, sizeof(g_owners[slot].garment) - 1, "%s", name);
    _snprintf(g_owners[slot].name, sizeof(g_owners[slot].name) - 1, "%s", name);
    memcpy(g_owners[slot].palette, table, 0x400);
    build_owner_luts(&g_owners[slot], table);
}

typedef int(__fastcall *IsClothBall_t)(void *self, void *edx, int ball);

static int ballz_linez(void *ballz, void **linezOut)
{
    void *linez;
    int base, add;

    void *holder;

    *linezOut = NULL;
    if (!ballz || !region_rw(ballz, OFF_XBallz_linez + 4)) return 0;

    holder = *(void **)((char *)ballz + OFF_XBallz_holder);
    linez = (holder && region_rw(holder, OFF_XBallz_linez + 4))
                ? *(void **)((char *)holder + OFF_XBallz_linez) : NULL;
    if (!linez || !region_rw(linez, 0x3ECC)) {
        linez = *(void **)((char *)ballz + OFF_XBallz_linez);
        if (!linez || !region_rw(linez, 0x3ECC)) return 0;
    }

    base = *(int *)((char *)linez + OFF_Linez_numBalls);
    add = *(int *)((char *)linez + OFF_Linez_numAddBalls);
    if (base < 0 || add < 0 || base + add <= 0 || base + add > MAX_MAP_BALLS) {
        static int said = 0;
        if (!said && base + add > MAX_MAP_BALLS) {
            said = 1;
            logf("!!! %d+%d ballz is more than the %d this build maps, so her "
                 "clothes cannot be told from her body", base, add,
                 MAX_MAP_BALLS);
        }
        return 0;
    }

    *linezOut = linez;
    return base + add;
}

static int linez_is_clothing_ball(void *linez, int nballs, int ball)
{
    IsClothBall_t f = (IsClothBall_t)BZ(VA_IsAClothingBall);
    if (!linez || ball < 0 || ball >= nballs) return 0;
    return f(linez, NULL, ball) & 0xFF ? 1 : 0;
}

static int is_clothing_ball(int ball)
{
    return linez_is_clothing_ball(g_clothLinez, g_clothNumBalls, ball);
}

typedef struct {
    void *ballz;
    unsigned lastUsed;
    unsigned char owner[MAX_MAP_BALLS];
} ClothMap;

static ClothMap g_clothMaps[MAX_CLOTHMAPS];
static ClothMap *g_clothMapCur = NULL;
static unsigned g_clothMapClock = 0;

static ClothMap *clothmap_for(void *ballz, int create)
{
    int i, pick = -1;
    unsigned oldest = 0xFFFFFFFFu;

    for (i = 0; i < MAX_CLOTHMAPS; i++)
        if (g_clothMaps[i].ballz == ballz) {
            g_clothMaps[i].lastUsed = ++g_clothMapClock;
            return &g_clothMaps[i];
        }
    if (!create) return NULL;

    for (i = 0; i < MAX_CLOTHMAPS; i++)
        if (!g_clothMaps[i].ballz) { pick = i; break; }
    if (pick < 0) {
        for (i = 0; i < MAX_CLOTHMAPS; i++)
            if (g_clothMaps[i].lastUsed < oldest) {
                oldest = g_clothMaps[i].lastUsed; pick = i;
            }
        logf("[garment] all %d ball-to-garment maps in use -- recycling the "
             "one for ballz 0x%08X", MAX_CLOTHMAPS,
             (unsigned)g_clothMaps[pick].ballz);
    }

    memset(&g_clothMaps[pick], 0, sizeof(g_clothMaps[pick]));
    g_clothMaps[pick].ballz = ballz;
    g_clothMaps[pick].lastUsed = ++g_clothMapClock;
    return &g_clothMaps[pick];
}

#define MAX_NOPALETTE 96
static char g_noPalette[MAX_NOPALETTE][80];
static int g_noPaletteCount = 0;
static int g_garmentDiagLeft = 12;

static int str_bounded(const char *p, size_t max)
{
    size_t i;
    for (i = 0; i < max; i++)
        if (!p[i]) return 1;
    return 0;
}

static int garment_known_bare(const char *key)
{
    int i;
    for (i = 0; i < g_noPaletteCount; i++)
        if (strcmp(g_noPalette[i], key) == 0) return 1;
    return 0;
}

static void garment_note_bare(const char *key)
{
    if (g_noPaletteCount >= MAX_NOPALETTE) return;
    _snprintf(g_noPalette[g_noPaletteCount], 79, "%s", key);
    g_noPalette[g_noPaletteCount][79] = 0;
    g_noPaletteCount++;
}

static void garment_filename(const char *name, char *out, size_t n)
{
    const char *base = name, *p;
    size_t len;

    for (p = name; *p; p++)
        if (*p == '\\' || *p == '/') base = p + 1;

    _snprintf(out, n - 1, "%s", base);
    out[n - 1] = 0;
    len = strlen(out);
    if (len < 4 || _stricmp(out + len - 4, ".clo") != 0)
        _snprintf(out + len, n - 1 - len, ".clo");
    out[n - 1] = 0;
}

static int garment_try_name(const char *name, unsigned char *table, int *loaded,
                            HMODULE *modOut, int *ownedOut)
{
    char file[96], path[MAX_PATH];
    HMODULE mod;

    *loaded = 0;
    *modOut = NULL;
    *ownedOut = 0;
    if (!name || !name[0]) return 0;
    garment_filename(name, file, sizeof(file));

    mod = GetModuleHandleA(file);
    if (mod) {
        *loaded = 1;
        *modOut = mod;
        return read_module_palette(mod, file, table, 1) ||
               garment_named_palette(file, table);
    }
    _snprintf(path, sizeof(path) - 1, "%s" BZ_CLOTHES_DIR "%s", g_gameDir, file);
    path[sizeof(path) - 1] = 0;
    mod = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!mod) return 0;
    if (!read_module_palette(mod, path, table, 1)) {
        FreeLibrary(mod);
        return garment_named_palette(file, table);
    }
    *modOut = mod;
    *ownedOut = 1;
    return 1;
}

static int garment_owner_for(void *clothingInfo)
{
    const char *dll = (const char *)clothingInfo + OFF_ClothingInfo_dllName;
    const char *lnz = (const char *)clothingInfo + OFF_ClothingInfo_lnzName;
    const char *key, *hit = NULL;
    unsigned char table[0x400];
    HMODULE mod = NULL;
    int i, found = 0, loaded = 0, owned = 0, slot;

    if (!region_rw(clothingInfo, OFF_ClothingInfo_lnzName + 0x80)) return 0;
    if (!str_bounded(dll, OFF_ClothingInfo_lnzName - OFF_ClothingInfo_dllName) ||
        !str_bounded(lnz, 0x80))
        return 0;
    key = dll[0] ? dll : lnz;
    if (!key[0]) return 0;

    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used && !g_owners[i].sprite &&
            strcmp(g_owners[i].garment, key) == 0) {
            g_owners[i].lastUsed = ++g_ownerClock;
            return i;
        }
    if (garment_known_bare(key)) return claim_garment_owner(key, NULL, NULL);

    if (garment_try_name(dll, table, &loaded, &mod, &owned)) { found = 1; hit = dll; }
    else if (garment_try_name(lnz, table, &loaded, &mod, &owned)) { found = 1; hit = lnz; }

    if (g_garmentDiagLeft > 0) {
        g_garmentDiagLeft--;
        logf("[garment] dll \"%s\" lnz \"%s\": %s", dll, lnz,
             found ? "has its own palette" : "no palette, renders stock");
        if (found)
            logf("[garment]   found as \"%s\" %s", hit,
                 loaded ? "(already loaded)" : "(read from Resource\\Clothes)");
    }
    if (!found) {
        garment_note_bare(key);
        return claim_garment_owner(key, NULL, NULL);
    }
    slot = claim_garment_owner(key, table, mod);
    if (owned) FreeLibrary(mod);
    return slot;
}

#define MAX_HELD_GARMENTS 64
static int g_retireDiagLeft = 8;

static void retire_refuse(void *ballz, const char *why)
{
    if (g_retireDiagLeft <= 0) return;
    g_retireDiagLeft--;
    logf("[garment] ballz 0x%08X: %s -- cannot tell which garments she still "
         "has, so nothing is retired and her record stands",
         (unsigned)ballz, why);
}

static unsigned char held_owner_byte(const char *ci)
{
    const char *dll = ci + OFF_ClothingInfo_dllName;
    const char *lnz = ci + OFF_ClothingInfo_lnzName;
    const char *key;
    int i;

    if (!str_bounded(dll, OFF_ClothingInfo_lnzName - OFF_ClothingInfo_dllName) ||
        !str_bounded(lnz, 0x80))
        return 0;
    key = dll[0] ? dll : lnz;
    if (!key[0]) return 0;
    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used && !g_owners[i].sprite &&
            strcmp(g_owners[i].garment, key) == 0)
            return (unsigned char)(i + 1);
    return 0;
}

static void retire_gone_body(ClothMap *map, void *ballz)
{
    unsigned char held[256], heir[MAX_MAP_BALLS];
    unsigned retired[256], handed[256];
    unsigned char heirOf[256];
    const char *holder, *linez, *clothing, *flat, *add;
    int nFlat, nAdd, i, b, any = 0;

    for (b = 0; b < MAX_MAP_BALLS; b++)
        if (map->owner[b]) { any = 1; break; }
    if (!any) return;

    if (!region_rw((const char *)ballz + OFF_XBallz_holder, 4)) {
        retire_refuse(ballz, "her XBallz is unreadable");
        return;
    }
    holder = *(const char **)((const char *)ballz + OFF_XBallz_holder);
    if (!holder || !region_rw(holder + OFF_XBallz_linez, 4)) {
        retire_refuse(ballz, "no holder behind her XBallz");
        return;
    }
    linez = *(const char **)(holder + OFF_XBallz_linez);
    if (!linez || !region_rw(linez + OFF_Linez_clothing, 4)) {
        retire_refuse(ballz, "no Linez behind her holder");
        return;
    }
    clothing = *(const char **)(linez + OFF_Linez_clothing);
    if (!clothing || !region_rw(clothing, OFF_Clothing_addCount + 4)) {
        retire_refuse(ballz, "her Linez has no Clothing");
        return;
    }

    flat  = *(const char **)(clothing + OFF_Clothing_flat);
    nFlat = *(const int *)(clothing + OFF_Clothing_flatCount);
    add   = *(const char **)(clothing + OFF_Clothing_add);
    nAdd  = *(const int *)(clothing + OFF_Clothing_addCount);
    if (nFlat < 0 || nFlat > MAX_HELD_GARMENTS ||
        nAdd < 0 || nAdd > MAX_HELD_GARMENTS ||
        (nFlat && (!flat || !region_rw(flat, (size_t)nFlat * SIZEOF_FlatClothingInfo))) ||
        (nAdd && (!add || !region_rw(add, (size_t)nAdd * SIZEOF_AddClothingInfo)))) {
        retire_refuse(ballz, "her Clothing's garment vectors do not read as vectors");
        return;
    }
    for (i = 0; i < nFlat; i++)
        if (*(void *const *)(flat + (size_t)i * SIZEOF_FlatClothingInfo) !=
            BZ(VA_vtbl_FlatClothingInfo)) {
            retire_refuse(ballz, "a flat-vector element is not a FlatClothingInfo");
            return;
        }
    for (i = 0; i < nAdd; i++)
        if (*(void *const *)(add + (size_t)i * SIZEOF_AddClothingInfo) !=
            BZ(VA_vtbl_AddClothingInfo)) {
            retire_refuse(ballz, "an add-vector element is not an AddClothingInfo");
            return;
        }

    memset(held, 0, sizeof(held));
    memset(heir, 0, sizeof(heir));
    for (i = 0; i < nFlat; i++) {
        const char *ci = flat + (size_t)i * SIZEOF_FlatClothingInfo;
        unsigned char o = held_owner_byte(ci);
        const unsigned char *recs;
        int count, k;

        if (!o) continue;
        held[o] = 1;
        recs = *(const unsigned char **)(ci + OFF_FlatClothing_ballz);
        count = *(const int *)(ci + OFF_FlatClothing_count);
        if (!recs || count <= 0 || count >= MAX_MAP_BALLS ||
            !region_rw(recs, (size_t)count * SIZEOF_FlatBallRec))
            continue;
        for (k = 0; k < count; k++) {
            int ball = *(const int *)(recs + (size_t)k * SIZEOF_FlatBallRec +
                                      OFF_FlatBallRec_ball);
            if (ball >= 0 && ball < MAX_MAP_BALLS) heir[ball] = o;
        }
    }
    for (i = 0; i < nAdd; i++) {
        unsigned char o = held_owner_byte(add + (size_t)i * SIZEOF_AddClothingInfo);
        if (o) held[o] = 1;
    }

    memset(retired, 0, sizeof(retired));
    memset(handed, 0, sizeof(handed));
    memset(heirOf, 0, sizeof(heirOf));
    for (b = 0; b < MAX_MAP_BALLS; b++) {
        unsigned char v = map->owner[b];
        int g = v - 1, named;

        if (!v) continue;
        named = (g > 0 && g_owners[g].used && !g_owners[g].sprite &&
                 g_owners[g].kind == OWNER_GARMENT);
        if (named ? held[v] : (nFlat + nAdd) > 0) continue;

        map->owner[b] = heir[b];
        retired[v]++;
        if (heir[b]) {
            handed[v]++;
            if (!heirOf[v]) heirOf[v] = heir[b];
        }
    }

    for (i = 1; i < 256; i++) {
        int g = i - 1;
        if (!retired[i]) continue;
        logf("[garment] ballz 0x%08X: owner %d (%s) is no longer in her "
             "Clothing (%d flat, %d add garment(s) still held) -- %u ball(s) "
             "retired", (unsigned)ballz, g,
             g == 0 ? "the stock palette"
             : (g_owners[g].used && !g_owners[g].sprite &&
                g_owners[g].kind == OWNER_GARMENT) ? g_owners[g].name
             : "a slot that no longer names a garment",
             nFlat, nAdd, retired[i]);
        if (handed[i])
            logf("[garment]   ...%u of them handed down to owner %d (%s), which "
                 "still declares them", handed[i], heirOf[i] - 1,
                 g_owners[heirOf[i] - 1].name);
    }
}

static void clothmap_retire_gone(ClothMap *map, void *ballz)
{
    __try {
        retire_gone_body(map, ballz);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        char why[64];
        _snprintf(why, sizeof(why) - 1, "exception 0x%08X reading her Clothing",
                  (unsigned)GetExceptionCode());
        why[sizeof(why) - 1] = 0;
        retire_refuse(ballz, why);
    }
}

static int g_clothEngineAnswering = 0;

static unsigned char *g_gapPx = NULL;
static unsigned g_gapCap = 0;
static int g_gapLive = 0;
static OutlineRules *g_gapRules = NULL;
static int g_gapPrim = 0;
static unsigned g_gapSkipped = 0, g_outlineColoured = 0, g_outlineMoved = 0;

static int outline_skips(int ball)
{
    return g_gapLive && ball >= 0 && ball < OUTLINE_BALL_MAX &&
           (g_gapRules->skip[ball >> 3] >> (ball & 7) & 1);
}

static void outline_begin(int owner, int w, int h)
{
    unsigned need = (unsigned)w * (unsigned)h;

    g_gapLive = 0;
    g_gapPrim = 0;
    if (owner <= 0 || owner >= MAX_OWNERS || !g_clothLive ||
        !g_outlineRules[owner].skipN)
        return;
    if (g_gapCap < need) {
        if (g_gapPx) VirtualFree(g_gapPx, 0, MEM_RELEASE);
        g_gapPx = (unsigned char *)VirtualAlloc(NULL, need, MEM_COMMIT | MEM_RESERVE,
                                                PAGE_READWRITE);
        g_gapCap = g_gapPx ? need : 0;
        if (!g_gapPx) return;
    }
    memset(g_gapPx, 0, need);
    g_gapRules = &g_outlineRules[owner];
    g_gapLive = 1;
    if (!g_gapRules->counted) {
        g_gapRules->counted = 1;
        if (g_gapRules->skipTop >= g_clothNumBalls)
            logf("[outline] \"%s\": [Exclude Black Outline] names ball %d, and she "
                 "has ballz 0 to %d", g_owners[owner].name, g_gapRules->skipTop,
                 g_clothNumBalls - 1);
    }
}

static unsigned char cloth_mark_for_ball(int ball);

static int cloth_begin(void *ballz, const int *rect, int w, int h)
{
    g_clothMapCur = NULL;
    if (g_clothesFollowBaby) return 0;

    if (!g_clothWho) {
        g_clothWho = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_clothWho) return 0;
    }
    if (!g_clothMask) {
        g_clothMask = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_clothMask) return 0;
    }
    if (!g_clothPassMask) {
        g_clothPassMask = (unsigned char *)VirtualAlloc(
            NULL, CLOTH_BALL_MAX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_clothPassMask) return 0;
    }
    if (!g_clothSave) {
        g_clothSave = (unsigned char *)VirtualAlloc(
            NULL, CLOTH_BALL_MAX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_clothSave) return 0;
    }

    g_clothBallz = ballz;
    g_clothNumBalls = ballz_linez(ballz, &g_clothLinez);
    if (!g_clothNumBalls) return 0;
    g_clothMapCur = clothmap_for(ballz, 0);
    if (g_clothMapCur) clothmap_retire_gone(g_clothMapCur, ballz);

    g_clothL = rect[0];
    g_clothT = rect[1];
    g_clothR = rect[2];
    g_clothB = rect[3];
    g_clothW = w;
    g_clothH = h;
    {
        unsigned need = (unsigned)w * (unsigned)h;
        if (g_embossMaskCap < need) {
            if (g_embossMask) VirtualFree(g_embossMask, 0, MEM_RELEASE);
            g_embossMask = (unsigned char *)VirtualAlloc(
                NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_embossMaskCap = g_embossMask ? need : 0;
        }
        if (g_embossMask) memset(g_embossMask, 0, need);
    }
    {
        unsigned need = (unsigned)w * (unsigned)h;
        if (g_silCap < need) {
            if (g_silMask) VirtualFree(g_silMask, 0, MEM_RELEASE);
            g_silMask = (unsigned char *)VirtualAlloc(
                NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_silCap = g_silMask ? need : 0;
        }
        if (g_silMask) memset(g_silMask, 0, need);
    }
    memset(g_clothMask, 0, (size_t)w * h);
    memset(g_clothWho, 0, (size_t)w * h);
    if (!g_ballVal) {
        g_ballVal = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_ballVal) return 0;
    }
    memset(g_ballVal, BZ_TRANSPARENT_INDEX, (size_t)w * h);
    {
        unsigned fneed = (unsigned)w * (unsigned)h;
        if (g_foreignCap < fneed) {
            if (g_foreignMask) VirtualFree(g_foreignMask, 0, MEM_RELEASE);
            if (g_foreignSave) VirtualFree(g_foreignSave, 0, MEM_RELEASE);
            g_foreignMask = (unsigned char *)VirtualAlloc(
                NULL, fneed, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_foreignSave = (unsigned char *)VirtualAlloc(
                NULL, fneed, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_foreignCap = (g_foreignMask && g_foreignSave) ? fneed : 0;
        }
        if (g_foreignMask) memset(g_foreignMask, 0, fneed);
        g_foreignLive = 0;
    }
    g_clothBall = -1;
    memset(g_ballColour, 0xFF, sizeof(g_ballColour));
    if ((g_orderTick++ % ORDER_EVERY) == 0) {
        g_orderLeft = ORDER_EVENTS;
        logf("[order] ==== a render begins: ball fills, linez and polygonz in "
             "the order the engine issues them ====");
    }
    g_clothFills = 0;
    g_clothPx = 0;
    g_clothCovered = 0;
    g_clothOwnPx = 0;
    g_clothMarkSeen = 0;

    g_noBallBodyPx = 0;
    memset(g_noBallIdxHist, 0, sizeof(g_noBallIdxHist));
    g_gdiBypassPx = 0;
    g_clothBalls = g_clothAdded = g_clothGarment = 0;
    {
        int b, nbase = *(int *)((char *)ballz + OFF_XBallz_numBaseBalls);

        g_clothEngineAnswering = 0;
        for (b = 0; b < g_clothNumBalls; b++)
            if (is_clothing_ball(b)) { g_clothEngineAnswering = 1; break; }

        for (b = 0; b < g_clothNumBalls; b++) {
            int recorded = (g_clothMapCur && b < MAX_MAP_BALLS)
                               ? g_clothMapCur->owner[b] : 0;
            if (!is_clothing_ball(b) && !recorded) continue;
            g_clothBalls++;
            if (b >= nbase) g_clothAdded++;
            if (recorded > 1) g_clothGarment++;
        }
    }
    return 1;
}

static unsigned char cloth_mark_for_ball(int ball)
{
    int inRange = (g_clothMapCur && ball >= 0 && ball < MAX_MAP_BALLS);
    unsigned char v = inRange ? g_clothMapCur->owner[ball] : 0;
    unsigned char g;

    if (!is_clothing_ball(ball) && !(inRange && v)) return BZ_COVER_BODY;

    g = v ? (unsigned char)(v - 1) : 0;
    if (g && !(g_owners[g].used && !g_owners[g].sprite)) g = 0;
    if ((int)BZ_COVER_CLOTH + (int)g >= (int)BZ_COVER_NOTHERS) {
        if (g_markClampDiag > 0) {
            g_markClampDiag--;
            logf("[clothes] garment slot %d would encode as NOT-HERS (%d) -- "
                 "refused, this garment renders stock", g, BZ_COVER_NOTHERS);
        }
        return BZ_COVER_CLOTH;
    }
    return (unsigned char)(BZ_COVER_CLOTH + g);
}

typedef struct {
    unsigned char *bits;
    unsigned base;
    int w, h, rowAdv;
    int left, bottom;
    int l0, t0, r0, b0;
    int ok;
    int sentinel;
    int noCover;
    int twoPass;
} ClothFill;

static void cloth_fill_begin(ClothFill *f, void *port, void *crb,
                             const int *crbRect)
{
    int i, clipped[4];
    unsigned char *p;

    f->ok = 0;
    f->twoPass = 0;
    f->bits = PORT_BITS8(port);
    if (!f->bits) return;

    clipped[0] = crbRect[0] > g_clothL ? crbRect[0] : g_clothL;
    clipped[1] = crbRect[1] > g_clothT ? crbRect[1] : g_clothT;
    clipped[2] = crbRect[2] < g_clothR ? crbRect[2] : g_clothR;
    clipped[3] = crbRect[3] < g_clothB ? crbRect[3] : g_clothB;
    if (clipped[2] <= clipped[0] || clipped[3] <= clipped[1]) return;

    if (!rect_geometry(port, clipped, &f->base, &f->w, &f->h, &f->rowAdv)) return;
    if ((unsigned)f->w * (unsigned)f->h > CLOTH_BALL_MAX) return;

    if (g_clothPortDiag > 0) {
        g_clothPortDiag--;
        logf("[clothes] ball %d fills port 0x%08X (%s the port we cloned), "
             "origin (%d,%d) %dx%d rowBytes %d; circle (%d,%d)-(%d,%d) clipped "
             "to (%d,%d)-(%d,%d) inside her (%d,%d)-(%d,%d)",
             g_clothBall, (unsigned)port,
             port == (void *)g_scratchPort ? "IS" : "is NOT",
             PORT_ORIGIN_X(port), PORT_ORIGIN_Y(port),
             PORT_WIDTH(port), PORT_HEIGHT(port), PORT_ROWBYTES(port),
             crbRect[0], crbRect[1], crbRect[2], crbRect[3],
             clipped[0], clipped[1], clipped[2], clipped[3],
             g_clothL, g_clothT, g_clothR, g_clothB);
    }

    f->left = clipped[0];
    f->bottom = clipped[3];
    f->l0 = crbRect[0];
    f->t0 = crbRect[1];
    f->r0 = crbRect[2];
    f->b0 = crbRect[3];
    p = f->bits + f->base;
    for (i = 0; i < f->h; i++)
        memcpy(g_clothSave + (size_t)i * f->w,
               p + (size_t)i * (f->w + f->rowAdv), (size_t)f->w);

    f->noCover = (g_paintBallDepth > 0);

    f->sentinel = 0;
    if (!g_fillNoKey && !g_exactBallzOff && g_paintBallDepth <= 0 &&
        crb && region_rw(crb, OFF_CRB_fillMode + 4)) {
        int mode = *(const int *)((const char *)crb + OFF_CRB_fillMode);
        g_curFillMode = mode;
        int key = 0;

        if (mode == BZ_CRB_FILL_NORMAL) {
            key = 1;
        } else if (!g_exactEmbossOff && region_rw(crb, BZ_CRB_SNAP)) {
            memcpy(g_crbSnap, crb, BZ_CRB_SNAP);
            key = 1;
            f->twoPass = 1;
        }

        if (key) {
            unsigned char *q = p;
            for (i = 0; i < f->h; i++) {
                memset(q, BZ_TRANSPARENT_INDEX, (size_t)f->w);
                q += f->w + f->rowAdv;
            }
            f->sentinel = 1;
        }
    }
    f->ok = 1;
}

static void cloth_pass_harvest(const ClothFill *f)
{
    int i, j;
    unsigned char *p = f->bits + f->base;

    for (i = 0; i < f->h; i++) {
        const unsigned char *cur = p + (size_t)i * (f->w + f->rowAdv);
        unsigned char *m = g_clothPassMask + (size_t)i * f->w;
        for (j = 0; j < f->w; j++)
            m[j] = (unsigned char)(cur[j] != BZ_TRANSPARENT_INDEX);
    }
    for (i = 0; i < f->h; i++)
        memcpy(p + (size_t)i * (f->w + f->rowAdv),
               g_clothSave + (size_t)i * f->w, (size_t)f->w);
}

static int isqrt64(unsigned __int64 v)
{
    unsigned __int64 rem = v, root = 0, bit = (unsigned __int64)1 << 40;

    while (bit > rem) bit >>= 2;
    while (bit) {
        if (rem >= root + bit) {
            rem -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (int)root;
}

static int ellipse_halfwidth(int row2, int t0, int b0, int l0, int r0)
{
    __int64 ry2 = (__int64)(b0 - t0) - 2;
    __int64 rx2 = (__int64)(r0 - l0) - 2;
    __int64 dy2 = (__int64)row2 - ((__int64)t0 + b0);

    if (rx2 <= 0 || ry2 <= 0) return -1;
    if (dy2 < 0) dy2 = -dy2;
    if (dy2 >= ry2) return -1;
    return isqrt64((unsigned __int64)
                   (rx2 * rx2 * (ry2 * ry2 - dy2 * dy2) / (ry2 * ry2)));
}

static int floor_half(int v)
{
    return v >= 0 ? v / 2 : -((1 - v) / 2);
}

static void cloth_fill_end(const ClothFill *f, unsigned char cover, int ball)
{
    int i, j;
    const unsigned char *p;
    unsigned drew[256];
    int tally = (cover >= BZ_COVER_CLOTH && g_ballDrawDiag > 0);
    int table = (g_ballTableDiag > 0 && ball >= 0 && ball < MAX_MAP_BALLS);
    unsigned tablePx = 0;
    int keyed = !g_noFastScan && f->sentinel && !f->twoPass && !f->noCover &&
                !tally && !table;
    int slot = -2;
    unsigned char ballMark =
        (unsigned char)(ball >= 0 && ball < 254 ? ball + 1 : 255);
    unsigned char gap = (unsigned char)outline_skips(ball);

    if (!f->ok) return;
    g_clothFills++;
    p = f->bits + f->base;

    if (tally || table) memset(drew, 0, sizeof(drew));

    for (i = 0; i < f->h; i++) {
        int ry = f->bottom - 1 - i;
        int my = ry - g_clothT;
        const unsigned char *was = g_clothSave + (size_t)i * f->w;
        unsigned char *cur = (unsigned char *)p + (size_t)i * (f->w + f->rowAdv);
        unsigned char *mask;
        int half, cx2, lo = 1, hi = -1;
        int plo = 1, phi = -1;

        if (my < 0 || my >= g_clothH) continue;
        mask = g_clothMask + (size_t)my * g_clothW;

        half = (!f->sentinel && !f->noCover)
                   ? ellipse_halfwidth(2 * ry + 1, f->t0, f->b0, f->l0, f->r0)
                   : -1;
        if (half >= 0) {
            cx2 = f->l0 + f->r0;
            lo = floor_half(cx2 - half);
            hi = floor_half(cx2 + half - 1);
        }
        if (g_silMask) {
            int sh2 = ellipse_halfwidth(2 * ry + 1, f->t0, f->b0, f->l0, f->r0);
            if (sh2 >= 0) {
                int c2 = f->l0 + f->r0;
                int slo = floor_half(c2 - sh2), shi = floor_half(c2 + sh2 - 1);
                int s0 = slo - g_clothL, s1 = shi - g_clothL;
                if (s0 < 0) s0 = 0;
                if (s1 >= g_clothW) s1 = g_clothW - 1;
                if (s0 <= s1)
                    memset(g_silMask + (size_t)my * g_clothW + s0, 1,
                           (size_t)(s1 - s0 + 1));
            }
        }

        if (f->noCover) {
            int ph = ellipse_halfwidth(2 * ry + 1, f->t0, f->b0, f->l0, f->r0);
            if (ph >= 0) {
                cx2 = f->l0 + f->r0;
                plo = floor_half(cx2 - ph);
                phi = floor_half(cx2 + ph - 1);
            }
        }

        if (keyed && f->left >= g_clothL &&
            f->left - g_clothL + f->w <= g_clothW) {
            size_t at = (size_t)my * g_clothW + (size_t)(f->left - g_clothL);
            if (g_gapLive)
                for (j = 0; j < f->w; j++)
                    if (cur[j] != BZ_TRANSPARENT_INDEX) g_gapPx[at + j] = gap;
            k_fill_row(cur, was, g_clothMask + at, g_clothWho + at,
                       g_ballVal + at, f->w, cover, ballMark, &slot,
                       g_modePx, g_modeIdx, &g_exactBallPx, &g_ballOverPrim);
            continue;
        }
        for (j = 0; j < f->w; j++) {
            int rx = f->left + j;
            int mx = rx - g_clothL;
            int drewHere;
            if (f->twoPass) {
                drewHere = g_clothPassMask[(size_t)i * f->w + j] != 0;
                if (drewHere && g_embossMask &&
                    mx >= 0 && mx < g_clothW && my >= 0 && my < g_clothH)
                    g_embossMask[(size_t)my * g_clothW + mx] = 1;
                if (drewHere) g_exactBallPx++;
                if (drewHere && cur[j] == was[j]) {
                    g_maskOverPx++;
                    if (cur[j] == BZ_STRIPE_RED || cur[j] == BZ_STRIPE_BLUE)
                        g_maskOverTeePx++;
                }
                if (cur[j] != was[j]) {
                    g_twoPassPx++;
                    if (!drewHere) g_twoPassMissPx++;
                }
            } else if (f->sentinel) {
                drewHere = (cur[j] != BZ_TRANSPARENT_INDEX);
                if (!drewHere) {
                    cur[j] = was[j];
                } else {
                    g_exactBallPx++;
                }
            } else {
                drewHere = (cur[j] != was[j]);
                if (!drewHere && rx >= lo && rx <= hi) {
                    drewHere = 1;
                }
                if (drewHere) g_compareBallPx++;
            }
            if (f->noCover && cur[j] == was[j] && rx >= plo && rx <= phi)
                g_paintCoverPx++;

            if (!drewHere) continue;
            if ((tally || table) && cur[j] != was[j]) {
                drew[cur[j]]++;
                tablePx++;
            }
            if (mx < 0 || mx >= g_clothW) continue;
            mask[mx] = cover;
            if (g_gapLive) g_gapPx[(size_t)my * g_clothW + mx] = gap;
            if (g_clothWho[(size_t)my * g_clothW + mx] == 255 &&
                cur[j] == was[j]) {
                g_ballOverPrim++;
                continue;
            }
            g_clothWho[(size_t)my * g_clothW + mx] =
                (unsigned char)(ball >= 0 && ball < 254 ? ball + 1 : 255);
            g_ballVal[(size_t)my * g_clothW + mx] = cur[j];
            g_babyIdxEver[cur[j]] = 1;
            {
                int ms = mode_slot(g_curFillMode);
                if (ms >= 0) { g_modePx[ms]++; g_modeIdx[ms][cur[j]]++; }
            }
        }
    }

    if (table) {
        int k, bi = -1;
        unsigned bn = 0;
        for (k = 0; k < 256; k++)
            if (drew[k] > bn) { bn = drew[k]; bi = k; }
        g_bpCover[ball] = cover;
        g_bpPx[ball] += tablePx;
        if (bn > g_bpTopN[ball]) { g_bpTopN[ball] = bn; g_bpTopIdx[ball] = bi; }
    }

    if (tally) {
        int k, best[3] = { -1, -1, -1 }, n = 0, q;
        for (k = 0; k < 256; k++) {
            for (q = n; q > 0 && drew[best[q - 1]] < drew[k]; q--)
                if (q < 3) best[q] = best[q - 1];
            if (q < 3) { best[q] = k; if (n < 3) n++; }
        }
        if (n && drew[best[0]]) {
            g_ballDrawDiag--;
            logf("[garment] clothing ball %d (cover %d, %s) DREW index %d x%u, "
                 "%d x%u, %d x%u (a FITTED garment draws the indices clopal "
                 "assigned it, from 10 up; an unfitted one draws whatever the "
                 "loader's cube mapped its texels to)", ball, cover,
                 (cover == BZ_COVER_CLOTH) ? "stock palette"
                                           : "its own palette",
                 best[0], drew[best[0]],
                 (n > 1) ? best[1] : -1, (n > 1) ? drew[best[1]] : 0,
                 (n > 2) ? best[2] : -1, (n > 2) ? drew[best[2]] : 0);
        }
    }
}

#define BZ_COMPSET_REPORTS 12
static unsigned g_compSig[MAX_OWNERS];
static int g_compSetLogged[MAX_OWNERS];

static int toy_owner_for(void *sprite);
static int sprite_draws_as_baby(void *sprite);
static const char *path_basename(const char *p);
static void loose_render(void *self, void *port, const int *rect, void *state);

static int held_identity_ok(void)
{
    if (g_heldIdOk < 0) {
        const void *a = (const void *)BZ(VA_SSDraw_BallzLoad);
        const void *b = (const void *)BZ(VA_SSDraw_StateAdd);
        g_heldIdOk = region_readable(a, 6) && region_readable(b, 6) &&
                     memcmp(a, BZ_SSDRAW_BALLZ_LOAD, 6) == 0 &&
                     memcmp(b, BZ_SSDRAW_STATE_ADD, 6) == 0;
        logf("[held] ScriptSprite::Draw's own bytes at 0x%08X and 0x%08X %s",
             (unsigned)VA_SSDraw_BallzLoad, (unsigned)VA_SSDraw_StateAdd,
             g_heldIdOk
                 ? "say a ballz render's BallState is its sprite + 0x387C -- a "
                   "toy a baby holds gets a layer of its own"
                 : "are NOT the ones this was built from -- a toy a baby holds "
                   "stays in her layer, as it did before");
    }
    return g_heldIdOk;
}

static void *held_sprite_of(void *ballz, void *state)
{
    char *sp;
    if (!ballz || !state || !held_identity_ok()) return NULL;
    sp = (char *)state - OFF_ScriptSprite_ballState;
    if (!region_rw(sp + OFF_ScriptSprite_ballz, 4)) return NULL;
    if (*(void **)(sp + OFF_ScriptSprite_ballz) != ballz) return NULL;
    return sp;
}

static void held_reset(void)
{
    int i, y;
    for (i = 0; i < g_heldN; i++) {
        const HeldDraw *hd = &g_held[i];
        if (!g_heldMask) break;
        for (y = 0; y < hd->h; y++) {
            size_t off = (size_t)hd->base + (size_t)y * hd->stride;
            if (off + (size_t)hd->w <= (size_t)g_heldCap)
                memset(g_heldMask + off, 0, (size_t)hd->w);
        }
    }
    g_heldN = 0;
    g_heldLive = 0;
    g_heldDepth = 0;
}

static Layer *held_layer(const HeldDraw *hd)
{
    Layer *ly = hd->ly;
    if (!ly || !ly->used || ly->seq != hd->seq || ly->src != hd->sprite)
        return NULL;
    return ly;
}

static int rect_on_port(void *port, const int *rect, int *clip)
{
    int ox = PORT_ORIGIN_X(port), oy = PORT_ORIGIN_Y(port);
    clip[0] = rect[0] > -ox ? rect[0] : -ox;
    clip[1] = rect[1] > -oy ? rect[1] : -oy;
    clip[2] = rect[2] < PORT_ROWBYTES(port) - ox ? rect[2]
                                                 : PORT_ROWBYTES(port) - ox;
    clip[3] = rect[3] < PORT_HEIGHT(port) - oy ? rect[3]
                                               : PORT_HEIGHT(port) - oy;
    return clip[2] > clip[0] && clip[3] > clip[1];
}

static void key_rect(unsigned char *bits, int stride, int w, int h,
                     unsigned char *save)
{
    int y;
    for (y = 0; y < h; y++, bits += stride, save += w) {
        memcpy(save, bits, (size_t)w);
        memset(bits, BZ_TRANSPARENT_INDEX, (size_t)w);
    }
}

typedef struct {
    void *sprite;
    unsigned char *bits;
    unsigned base;
    int l, t, w, h, stride;
} HeldPrep;

static int held_prepare(void *self, void *port, const int *rect, void *state,
                        HeldPrep *p)
{
    int clip[4], rowAdv;
    unsigned safe;

    if (g_noHeldLayer || g_inHerRender <= 0 || !g_clothLive) return 0;
    if (g_currentOwner <= 0) return 0;
    if (!port || !rect) return 0;
    p->sprite = held_sprite_of(self, state);
    if (!p->sprite) {
        g_heldNoId++;
        if (g_heldNoIdDiag > 0 && g_heldIdOk == 1) {
            g_heldNoIdDiag--;
            logf("[held] a ballz render inside a baby's render whose BallState "
                 "does not name its sprite (state %p, ballz %p) -- left in her "
                 "layer, as before.", state, self);
        }
        return 0;
    }
    if (sprite_draws_as_baby(p->sprite)) return 0;
    p->bits = PORT_BITS8(port);
    if (!p->bits) return 0;
    if (g_heldN > 0 && g_held[0].bits != p->bits) return 0;

    if (!rect_on_port(port, rect, clip)) return 0;
    if (!rect_geometry(port, clip, &p->base, &p->w, &p->h, &rowAdv)) return 0;
    p->stride = p->w + rowAdv;
    p->l = clip[0];
    p->t = clip[1];

    if (!g_heldSave) {
        g_heldSave = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_heldSave) return 0;
    }
    safe = port_safe_bytes(port);
    if (g_heldCap < safe) {
        if (g_heldMask) VirtualFree(g_heldMask, 0, MEM_RELEASE);
        g_heldMask = (unsigned char *)VirtualAlloc(
            NULL, (size_t)safe * 2, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        g_heldVal = g_heldMask ? g_heldMask + safe : NULL;
        g_heldCap = g_heldMask ? safe : 0;
        if (!g_heldMask) return 0;
    }
    key_rect(p->bits + p->base, p->stride, p->w, p->h, g_heldSave);
    return 1;
}

static int held_open(const HeldPrep *p)
{
    Layer *ly;
    int i, owner;

    for (i = 0; i < g_heldN; i++) {
        const HeldDraw *hd = &g_held[i];
        if (hd->sprite == p->sprite && hd->bits == p->bits &&
            hd->base == p->base && hd->w == p->w && hd->h == p->h &&
            hd->stride == p->stride && held_layer(hd))
            return i;
    }
    if (g_heldN >= MAX_HELD) { g_heldNoRoom++; return -1; }
    owner = toy_owner_for(p->sprite);
    if (owner <= 0) owner = babyz_owner();
    if (owner <= 0) return -1;
    layers_frame();
    ly = layer_open(p->sprite, owner, p->l, p->t, p->w, p->h, p->base,
                    p->stride);
    if (!ly) return -1;
    ly->baby = g_currentOwner;
    g_held[g_heldN].sprite = p->sprite;
    g_held[g_heldN].ly = ly;
    g_held[g_heldN].seq = ly->seq;
    g_held[g_heldN].bits = p->bits;
    g_held[g_heldN].base = p->base;
    g_held[g_heldN].w = p->w;
    g_held[g_heldN].h = p->h;
    g_held[g_heldN].stride = p->stride;
    return g_heldN++;
}

static void held_take(const HeldPrep *p, int slot)
{
    Layer *ly = slot < 0 ? NULL : g_held[slot].ly;
    int x, y;

    for (y = 0; y < p->h; y++) {
        const unsigned char *was = g_heldSave + (size_t)y * p->w;
        size_t off = (size_t)p->base + (size_t)y * p->stride;
        unsigned char *now = p->bits + off;
        for (x = 0; x < p->w; x++) {
            size_t k = (size_t)y * p->w + x;
            unsigned char v = now[x];
            if (v == BZ_TRANSPARENT_INDEX) { now[x] = was[x]; continue; }
            if (!ly) continue;
            if (v == was[x]) g_heldSame++;
            g_heldToyPx++;
            ly->px[k] = v;
            if (!ly->cov[k]) { ly->cov[k] = 1; ly->npx++; }
            g_heldVal[off + x] = v;
            g_heldMask[off + x] = (unsigned char)(slot + 1);
            now[x] = BZ_TRANSPARENT_INDEX;
        }
    }
    if (ly) g_heldDraws++;
}

static void held_render(void *self, void *port, const int *rect, void *state)
{
    HeldPrep p;
    int ready = 0, slot = -1;

    if (g_heldDepth > 0) {
        g_origBallzFrame(self, NULL, port, rect, state);
        return;
    }
    __try {
        ready = held_prepare(self, port, rect, state, &p);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ready = 0;
        g_heldFaults++;
    }
    g_heldDepth++;
    g_origBallzFrame(self, NULL, port, rect, state);
    g_heldDepth--;
    if (!ready) return;
    __try {
        slot = held_open(&p);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_heldFaults++;
    }
    held_take(&p, slot);
}

static void held_settle(int baby)
{
    int i, x, y;
    unsigned later = 0, kept = 0;

    g_heldLive = 0;
    for (i = 0; i < g_heldN; i++) {
        const HeldDraw *hd = &g_held[i];
        Layer *ly = held_layer(hd);
        for (y = 0; y < hd->h; y++) {
            size_t off = (size_t)hd->base + (size_t)y * hd->stride;
            for (x = 0; x < hd->w; x++, off++) {
                size_t k = (size_t)y * hd->w + x;
                int its = g_heldMask[off] == i + 1;
                if (its && hd->bits[off] != BZ_TRANSPARENT_INDEX) {
                    g_heldMask[off] = 0;
                    its = 0;
                    later++;
                }
                if (its) hd->bits[off] = g_heldVal[off];
                if (!ly) {
                    if (its) g_heldMask[off] = 0;
                    continue;
                }
                if (its) {
                    g_heldLive = 1;
                    kept++;
                } else if (ly->cov[k]) {
                    ly->cov[k] = 0;
                    if (ly->npx) ly->npx--;
                }
            }
        }
        if (ly && !ly->npx) ly->used = 0;
    }
    g_heldLater += later;
    if (g_heldN && g_heldDiag > 0) {
        void *sp = g_held[0].sprite;
        const char *dll = (sp && region_rw(sp, OFF_AlpoSprite_dllName + 0x100) &&
                           str_bounded((const char *)sp + OFF_AlpoSprite_dllName,
                                       0x100))
                              ? (const char *)sp + OFF_AlpoSprite_dllName : "";
        g_heldDiag--;
        logf("[held] %d sprite(s) drew inside %s's render (the first: \"%s\"): "
             "%u px are theirs, on top of her, in layers of their own; %u px "
             "they drew she drew over again afterwards, and stay hers.",
             g_heldN,
             (baby > 0 && baby < MAX_OWNERS && g_owners[baby].used)
                 ? g_owners[baby].name : "a baby",
             dll[0] ? path_basename(dll) : "?", kept, later);
    }
}

static void held_done(void)
{
    int i;
    for (i = 0; i < g_heldN; i++) {
        Layer *ly = held_layer(&g_held[i]);
        if (ly) ly->z = g_layerZ++;
    }
    held_reset();
}

static void capture_layers(const unsigned char *scratch, unsigned base,
                           int w, int h, int rowAdv, int owner, int clothed)
{
    Layer *byMark[256];
    const unsigned char *m = scratch + base;
    int stride = w + rowAdv;
    int x, y;

    if (!clothed || !g_clothMask || w <= 0 || h <= 0) return;
    if (w != g_clothW || h != g_clothH) return;

    if (owner > 0 && owner < MAX_OWNERS) {
        g_ownerOutlineH[owner] = g_outlineHNow;
        g_ownerOutlineV[owner] = g_outlineVNow;
        g_outlineHLast = g_outlineHNow;
        g_outlineVLast = g_outlineVNow;
    }
    layers_frame();
    memset(byMark, 0, sizeof(byMark));

    for (y = 0; y < h; y++) {
        const unsigned char *cloth = g_clothMask + (size_t)(h - 1 - y) * w;
        const unsigned char *bval =
            g_ballVal ? g_ballVal + (size_t)(h - 1 - y) * w : NULL;
        for (x = 0; x < w; x++) {
            unsigned char mark = cloth[x];
            Layer *ly;
            if (mark == BZ_COVER_NONE) continue;
            if (g_fmCap) {
                size_t off = (size_t)base + (size_t)y * stride + x;
                if (off < (size_t)g_fmCap && g_fmMask[off]) {
                    g_fmRefused++;
                    continue;
                }
            }
            if (g_heldLive) {
                size_t off = (size_t)base + (size_t)y * stride + x;
                if (off < (size_t)g_heldCap && g_heldMask[off]) {
                    g_heldRefused++;
                    continue;
                }
            }
            ly = byMark[mark];
            if (!ly) {
                int slot = (mark < BZ_COVER_CLOTH) ? owner
                         : (mark == BZ_COVER_CLOTH) ? 0
                         : (int)(mark - BZ_COVER_CLOTH);
                ly = layer_open(NULL, slot, g_clothL, g_clothT, w, h, base,
                                stride);
                if (!ly) continue;
                ly->baby = owner;
                if (g_babyZBand >= 0) ly->z = g_babyZBand;
                byMark[mark] = ly;
            }
            {
                unsigned char v = bval ? bval[x] : BZ_TRANSPARENT_INDEX;
                ly->px[(size_t)y * w + x] =
                    (v != BZ_TRANSPARENT_INDEX) ? v
                                                : m[(size_t)y * stride + x];
            }
            ly->cov[(size_t)y * w + x] = 1;
            ly->npx++;
        }
    }

    if (owner > 0 && owner < MAX_OWNERS && g_owners[owner].used &&
        g_owners[owner].kind == OWNER_BABY &&
        (g_ownerOutlineH[owner] || g_ownerOutlineV[owner]) &&
        (size_t)w * h <= MAX_DIFF_PX) {
        int mi, ox, oy;
        if (g_cmpCap < (unsigned)(w * h)) {
            if (g_cmpCov) VirtualFree(g_cmpCov, 0, MEM_RELEASE);
            if (g_cmpEdge) VirtualFree(g_cmpEdge, 0, MEM_RELEASE);
            if (g_cmpWho) VirtualFree(g_cmpWho, 0, MEM_RELEASE);
            g_cmpCov = (unsigned char *)VirtualAlloc(NULL, MAX_DIFF_PX,
                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_cmpEdge = (unsigned char *)VirtualAlloc(NULL, MAX_DIFF_PX,
                            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_cmpWho = (unsigned char *)VirtualAlloc(NULL, MAX_DIFF_PX,
                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_cmpCap = (g_cmpCov && g_cmpEdge && g_cmpWho) ? MAX_DIFF_PX : 0;
        }
        if (g_cmpCap) {
            memset(g_cmpCov, 0, (size_t)w * h);
            memset(g_cmpEdge, 0, (size_t)w * h);
            memset(g_cmpWho, 0, (size_t)w * h);
            for (mi = 0; mi < 256; mi++) {
                Layer *ly = byMark[mi];
                if (!ly || !ly->cov || ly->w != w || ly->h != h) continue;
                for (oy = 0; oy < h; oy++)
                    for (ox = 0; ox < w; ox++)
                        if (ly->cov[(size_t)oy * w + ox]) {
                            g_cmpCov[(size_t)oy * w + ox] = 1;
                            g_cmpWho[(size_t)oy * w + ox] =
                                (unsigned char)(mi + 1);
                        }
            }
            if (g_heldLive)
                for (oy = 0; oy < h; oy++) {
                    const unsigned char *cl =
                        g_clothMask + (size_t)(h - 1 - oy) * w;
                    for (ox = 0; ox < w; ox++) {
                        size_t off = (size_t)base + (size_t)oy * stride + ox;
                        if (cl[ox] != BZ_COVER_NONE &&
                            off < (size_t)g_heldCap && g_heldMask[off])
                            g_cmpCov[(size_t)oy * w + ox] = 1;
                    }
                }
            if (g_ownerOutlineH[owner])
                for (oy = 0; oy < h; oy++) {
                    const unsigned char *cv = g_cmpCov + (size_t)oy * w;
                    unsigned char *eg = g_cmpEdge + (size_t)oy * w;
                    for (ox = 0; ox < w; ox++) {
                        if (!cv[ox]) continue;
                        if (ox == 0 || !cv[ox - 1]) eg[ox] = 1;
                        if (ox == w - 1 || !cv[ox + 1]) eg[ox] = 1;
                    }
                }
            if (g_ownerOutlineV[owner])
                for (ox = 0; ox < w; ox++)
                    for (oy = 0; oy < h; oy++) {
                        size_t at = (size_t)oy * w + ox;
                        if (!g_cmpCov[at]) continue;
                        if (oy == 0 || !g_cmpCov[at - w]) g_cmpEdge[at] = 1;
                        if (oy == h - 1 || !g_cmpCov[at + w]) g_cmpEdge[at] = 1;
                    }
            for (oy = 0; oy < h; oy++)
                for (ox = 0; ox < w; ox++) {
                    size_t at = (size_t)oy * w + ox;
                    int colour = g_outlineRules[owner].colourPlus1 - 1;
                    Layer *ly;
                    if (!g_cmpEdge[at] || !g_cmpWho[at]) continue;
                    ly = byMark[g_cmpWho[at] - 1];
                    if (!ly || !ly->px) continue;
                    if (g_gapLive && g_gapPx[(size_t)(h - 1 - oy) * w + ox]) {
                        g_gapSkipped++;
                        continue;
                    }
                    if (colour >= 0) {
                        Layer *body = byMark[BZ_COVER_BODY];
                        if (!body) {
                            body = layer_open(NULL, owner, g_clothL, g_clothT,
                                              w, h, base, stride);
                            if (body) {
                                body->baby = owner;
                                if (g_babyZBand >= 0) body->z = g_babyZBand;
                                byMark[BZ_COVER_BODY] = body;
                            }
                        }
                        if (!body || !body->px) {
                            colour = -1;
                        } else if (ly != body) {
                            ly->cov[at] = 0;
                            if (ly->npx) ly->npx--;
                            body->cov[at] = 1;
                            body->npx++;
                            ly = body;
                            g_outlineMoved++;
                        }
                    }
                    ly->px[at] = (unsigned char)(colour >= 0 ? colour
                                                             : BZ_OUTLINE_INDEX);
                    if (colour >= 0) g_outlineColoured++;
                    g_silPx++;
                }
        }
    }

    if (owner > 0 && owner < MAX_OWNERS && g_owners[owner].used) {
        unsigned sig = 0;
        int mi, parts = 0;
        for (mi = 0; mi < 256; mi++) {
            Layer *ly = byMark[mi];
            if (!ly) continue;
            parts++;
            sig = sig * 131u + (unsigned)(mi + 1) * 7u + (unsigned)ly->owner;
        }
        if (parts && sig != g_compSig[owner] &&
            g_compSetLogged[owner] < BZ_COMPSET_REPORTS) {
            g_compSig[owner] = sig;
            g_compSetLogged[owner]++;
            logf("[composite] baby \"%s\" (owner %d, %s) -- %d layer(s), each "
                 "in its own palette:", g_owners[owner].name, owner,
                 owner_recoloured(&g_owners[owner]) ? "recoloured"
                                                    : "stock table",
                 parts);
            for (mi = 0; mi < 256; mi++) {
                Layer *ly = byMark[mi];
                int slot;
                const char *what, *pname, *pkind;
                if (!ly) continue;
                slot = ly->owner;
                what = (mi < BZ_COVER_CLOTH) ? "her body"
                     : (mi == BZ_COVER_CLOTH) ? "bare garment" : "garment";
                pname = (slot > 0 && slot < MAX_OWNERS && g_owners[slot].used)
                            ? g_owners[slot].name : "stock";
                pkind = (slot > 0 && slot < MAX_OWNERS && g_owners[slot].used
                         && owner_recoloured(&g_owners[slot]))
                            ? "recoloured" : "stock table";
                logf("[composite]   %-12s -> owner %d \"%s\" (%s), %u px",
                     what, slot, pname, pkind, ly->npx);
            }
        }
    }

}

#define BZ_FAST_GUARD 64
static unsigned g_fastSeq = 0;
static unsigned g_scanChecked = 0, g_scanMismatch = 0;
static unsigned g_growChecked = 0, g_growMismatch = 0;
static int g_fastDiag = 10;
static unsigned char *g_silTmp = NULL, *g_silOld = NULL;
static size_t g_silTmpCap = 0;

static __forceinline int outside_byte(const unsigned char *scratch,
                                      const unsigned char *bits, unsigned k,
                                      unsigned base, int w, int h,
                                      unsigned rowBytes)
{
    unsigned rel;
    if (scratch[k] == bits[k]) return 0;
    if (scratch[k] == BZ_TRANSPARENT_INDEX) return 0;
    rel = k - base;
    if (k >= base && rel < (unsigned)h * rowBytes &&
        rel % rowBytes < (unsigned)w)
        return 0;
    return 1;
}

static unsigned outside_scan_bytes(const unsigned char *scratch,
                                   unsigned char *bits, unsigned safe,
                                   unsigned base, int w, int h,
                                   unsigned rowBytes, int write,
                                   unsigned *hash)
{
    unsigned k, n = 0, hs = 0;
    for (k = 0; k < safe; k++) {
        if (!outside_byte(scratch, bits, k, base, w, h, rowBytes)) continue;
        hs += k * 2654435761u + scratch[k];
        if (write) bits[k] = scratch[k];
        n++;
    }
    *hash = hs;
    return n;
}

static unsigned outside_scan_fast(const unsigned char *scratch,
                                  unsigned char *bits, unsigned safe,
                                  unsigned base, int w, int h,
                                  unsigned rowBytes, unsigned *hash)
{
    const __m128i key = _mm_set1_epi8((char)(BZ_TRANSPARENT_INDEX - 0x100));
    unsigned k = 0, n = 0, hs = 0, e;
    while (k + 32 <= safe) {
        __m128i a = _mm_loadu_si128((const __m128i *)(scratch + k));
        __m128i b = _mm_loadu_si128((const __m128i *)(scratch + k + 16));
        if (_mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi8(a, key),
                                            _mm_cmpeq_epi8(b, key))) == 0xFFFF) {
            k += 32;
            continue;
        }
        for (e = k + 32; k < e; k++) {
            if (!outside_byte(scratch, bits, k, base, w, h, rowBytes)) continue;
            hs += k * 2654435761u + scratch[k];
            bits[k] = scratch[k];
            n++;
        }
    }
    for (; k < safe; k++) {
        if (!outside_byte(scratch, bits, k, base, w, h, rowBytes)) continue;
        hs += k * 2654435761u + scratch[k];
        bits[k] = scratch[k];
        n++;
    }
    *hash = hs;
    return n;
}

static void sil_grow_passes(unsigned char *m, int w, int h, int passes)
{
    int pass, dx, dy, x, y;
    for (pass = 0; pass < passes; pass++) {
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                if (m[(size_t)y * w + x] != 1) continue;
                for (dy = -1; dy <= 1; dy++)
                    for (dx = -1; dx <= 1; dx++) {
                        int ny = y + dy, nx = x + dx;
                        if (ny < 0 || nx < 0 || ny >= h || nx >= w)
                            continue;
                        if (!m[(size_t)ny * w + nx])
                            m[(size_t)ny * w + nx] = 2;
                    }
            }
        for (y = 0; y < h * w; y++)
            if (m[y] == 2) m[y] = 1;
    }
}

static void sil_grow_square(unsigned char *m, unsigned char *tmp, int w, int h,
                            int r)
{
    int x, y, last;
    if (r <= 0) return;
    for (y = 0; y < h; y++) {
        const unsigned char *row = m + (size_t)y * w;
        unsigned char *out = tmp + (size_t)y * w;
        last = -1000000;
        for (x = 0; x < w; x++) {
            if (row[x]) last = x;
            out[x] = (unsigned char)(x - last <= r);
        }
        last = 1000000;
        for (x = w - 1; x >= 0; x--) {
            if (row[x]) last = x;
            if (last - x <= r) out[x] = 1;
        }
    }
    for (x = 0; x < w; x++) {
        last = -1000000;
        for (y = 0; y < h; y++) {
            if (tmp[(size_t)y * w + x]) last = y;
            m[(size_t)y * w + x] = (unsigned char)(y - last <= r);
        }
        last = 1000000;
        for (y = h - 1; y >= 0; y--) {
            if (tmp[(size_t)y * w + x]) last = y;
            if (last - y <= r) m[(size_t)y * w + x] = 1;
        }
    }
}

static int sil_buffers(size_t need)
{
    if (need <= g_silTmpCap) return 1;
    if (g_silTmp) VirtualFree(g_silTmp, 0, MEM_RELEASE);
    if (g_silOld) VirtualFree(g_silOld, 0, MEM_RELEASE);
    g_silTmp = (unsigned char *)VirtualAlloc(NULL, need,
                                             MEM_COMMIT | MEM_RESERVE,
                                             PAGE_READWRITE);
    g_silOld = (unsigned char *)VirtualAlloc(NULL, need,
                                             MEM_COMMIT | MEM_RESERVE,
                                             PAGE_READWRITE);
    if (!g_silTmp || !g_silOld) {
        if (g_silTmp) VirtualFree(g_silTmp, 0, MEM_RELEASE);
        if (g_silOld) VirtualFree(g_silOld, 0, MEM_RELEASE);
        g_silTmp = g_silOld = NULL;
        g_silTmpCap = 0;
        return 0;
    }
    g_silTmpCap = need;
    return 1;
}

static const unsigned g_outlineImm[] = BZ_OUTLINE_IMM_SITES;
#define OUTLINE_IMM_N ((int)(sizeof(g_outlineImm) / sizeof(g_outlineImm[0])))

static int outline_imm_set(unsigned char from, unsigned char to)
{
    int i;
    for (i = 0; i < OUTLINE_IMM_N; i++)
        if (*(const unsigned char *)BZ(g_outlineImm[i]) != from) return 0;
    for (i = 0; i < OUTLINE_IMM_N; i++) {
        unsigned char *p = (unsigned char *)BZ(g_outlineImm[i]);
        DWORD old;
        if (!VirtualProtect(p, 1, PAGE_EXECUTE_READWRITE, &old)) continue;
        *p = to;
        VirtualProtect(p, 1, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 1);
    }
    return 1;
}

static void portrait_render(void *self, void *port, const int *rect, void *state,
                            int owner)
{
    int colour = g_outlineRules[owner].colourPlus1 - 1;
    int on = colour >= 0 && outline_imm_set(BZ_OUTLINE_INDEX, (unsigned char)colour);
    __try {
        loose_render(self, port, rect, state);
    } __finally {
        if (on) outline_imm_set((unsigned char)colour, BZ_OUTLINE_INDEX);
    }
}

static void ballzframe_body(void *self, void *port, const int *rect, void *state)
{
    int owner = g_currentOwner;
    unsigned base;
    int w, h, rowAdv, x, y, clothed = 0;
    int crect[4];
    int fastGuard = 0;
    unsigned char *bits, *plane, *fplane, *pplane, *vplane, *scratch, *before;
    void *sport;

    g_ballzStage = 0;

    if (g_inBabyDraw && owner > 0 && g_owners[owner].used)
        g_owners[owner].ballz = self;

    if (!g_inBabyDraw) {
        int i;
        g_snapshotOwner = 0;
        for (i = 1; i < MAX_OWNERS; i++)
            if (g_owners[i].used && g_owners[i].ballz == self) {
                g_snapshotOwner = i;
                break;
            }
    }

    if (g_stageDepth > 0) g_babyNestedThisDraw = 1;
    if (g_stageDepth > 0 && g_inBabyDraw) g_babyInThisDraw = 1;
    if (g_stageDepth > 0) g_q1BabyNested = 1; else g_q1BabyOwn = 1;
    g_ballzStage = 1;
    if (!g_inBabyDraw || g_ballzDepth != 0 || !port || !rect) goto plain;
    bzt_relabel(BZT_BF_SETUP);

    bits = PORT_BITS8(port);
    plane = plane_for(port, 1);
    fplane = frameplane_for(port);
    pplane = palplane_for(port);
    vplane = valplane_for(port);
    if (!bits || !plane || !fplane || !pplane || !vplane) goto plain;
    memcpy(crect, rect, sizeof(crect));
    if (!g_noBabyPortClip) {
        if (!port_clip(port, rect, crect)) { g_babyOffPort++; goto plain; }
        if (memcmp(crect, rect, sizeof(crect))) {
            g_babyCut++;
            if (g_babyCutDiag > 0) {
                g_babyCutDiag--;
                logf("[edge] a baby's rect %d,%d..%d,%d runs off the port; she "
                     "is taken in %d,%d..%d,%d, the part of it the port has "
                     "(owner %d).", rect[0], rect[1], rect[2], rect[3],
                     crect[0], crect[1], crect[2], crect[3], owner);
            }
        }
    }
    if (!rect_geometry(port, crect, &base, &w, &h, &rowAdv)) goto plain;

    if (g_traceLeft > 0)
        stage_dump(bits, port, "a_SCENE_in",
                   (owner > 0 && g_owners[owner].used)
                       ? g_owners[owner].name : "baby");
    g_ballzStage = 2;
    sport = make_scratch_port(port);
    if (!sport) goto plain;
    scratch = g_scratchBits;
    g_clothBase = base;
    g_clothStride = w + rowAdv;

    before = snapshot_buffer(g_drawDepth);
    if (!before) goto plain;

    g_ballzStage = 3;
    bzt_relabel(BZT_BF_SEED);
    memset(scratch, BZ_TRANSPARENT_INDEX, port_safe_bytes(port));

    for (y = 0; y < h; y++)
        memset(before + (size_t)y * w, BZ_TRANSPARENT_INDEX, (size_t)w);

    g_ballzStage = 4;
    g_inMaskPass++;
    g_ballzDepth++;
    bzt_relabel(BZT_BF_CLOTHBEGIN);
    clothed = g_clothLive = cloth_begin(self, crect, w, h);
    outline_begin(owner, w, h);
    bzt_relabel(BZT_BF_AROUND);
    g_bodyCalledOrig = 1;
    {
        unsigned hiBefore = (g_hiDiag > 0 && g_stageDepth > 0)
                                ? hi_checksum(port) : 0;
        g_inHerRender++;
        g_herRenderNo++;
        layers_frame();
        {
            int di;
            for (di = 0; di < g_layerCount; di++)
                if (g_layers[di].used && g_layers[di].baby == owner)
                    g_layers[di].used = 0;
        }
        g_babyZBand = g_layerZ++;
        if (g_fmCap) { memset(g_fmMask, 0, g_fmCap); g_fmMarked = 0; }
        held_reset();
        render_memo_begin();
        g_origBallzFrame(self, NULL, sport, rect, state);
        render_memo_end();
        g_babyZBand = -1;
        g_inHerRender--;
        held_settle(owner);
        if (hiBefore) {
            unsigned hiAfter = hi_checksum(port);
            g_hiDiag--;
            logf("[leak] HER render through a scratch port (%s, nested %d): "
                 "the REAL port's hi-colour plane %s (%08X -> %08X)",
                 (owner > 0 && owner < MAX_OWNERS && g_owners[owner].used)
                     ? g_owners[owner].name : "?",
                 g_stageDepth,
                 hiAfter == hiBefore ? "did NOT change" : "CHANGED",
                 hiBefore, hiAfter);
        }
    }
    g_clothLive = 0;
    g_ballzDepth--;
    g_inMaskPass--;
    g_ballzStage = 5;

    owner_note_draw(owner, rect);
    bzt_relabel(BZT_BF_OUTSIDE);
    {
        unsigned safe = port_safe_bytes(port);
        unsigned rowBytes = (unsigned)(w + rowAdv), outside;
        unsigned nOld = 0, hOld = 0, hNew = 0;
        fastGuard = !g_noFastScan && (g_fastSeq++ % BZ_FAST_GUARD) == 0;
        if (fastGuard) {
            bzt_relabel(BZT_BF_PROOF);
            nOld = outside_scan_bytes(scratch, bits, safe, base, w, h,
                                      rowBytes, 0, &hOld);
            bzt_relabel(BZT_BF_OUTSIDE);
        }
        if (g_noFastScan)
            outside = outside_scan_bytes(scratch, bits, safe, base, w, h,
                                         rowBytes, 1, &hNew);
        else
            outside = outside_scan_fast(scratch, bits, safe, base, w, h,
                                        rowBytes, &hNew);
        if (fastGuard) {
            g_scanChecked++;
            if (nOld != outside || hOld != hNew) {
                g_scanMismatch++;
                if (g_fastDiag > 0) {
                    g_fastDiag--;
                    logf("!!! [fastscan] the 32-byte scan found %u px outside "
                         "her rect where the byte scan found %u (sums %08X and "
                         "%08X) -- they must agree", outside, nOld, hNew, hOld);
                }
            }
        }
        if (outside && g_outsideDiag > 0) {
            g_outsideDiag--;
            logf("[claim] %u px were drawn into %s's clone OUTSIDE her %dx%d "
                 "rect -- composited into the scene unclaimed, as the render "
                 "would have left them with no clone. A high chair's tray is "
                 "the known source.", outside,
                 owner > 0 ? g_owners[owner].name : "?", w, h);
        }
    }

    bzt_relabel(BZT_BF_SIL);
    if (g_showEmboss && g_embossMask && clothed &&
        w == g_clothW && h == g_clothH) {
        unsigned char *m2 = scratch + base;
        int stride2 = w + rowAdv;
        unsigned n = 0;
        for (y = 0; y < h; y++) {
            const unsigned char *em = g_embossMask + (size_t)(h - 1 - y) * w;
            for (x = 0; x < w; x++)
                if (em[x]) {
                    m2[(size_t)y * stride2 + x] = BZ_EMBOSS_MARK;
                    n++;
                }
        }
        g_embossPx += n;
        if (g_embossDiag > 0 && n) {
            g_embossDiag--;
            logf("[emboss] %u px of this render came from a fill that reads "
                 "the destination (emboss/specular/outline), out of a %dx%d "
                 "box -- painted index %d. These are the pixels that would "
                 "read the key instead of the room at her silhouette.",
                 n, w, h, BZ_EMBOSS_MARK);
        }
    }

    if (g_silMask && clothed &&
        w == g_clothW && h == g_clothH) {
        unsigned char *m3 = scratch + base;
        if (g_xstageMask && g_clothMask) {
            int fy, fx;
            for (fy = 0; fy < h; fy++)
                for (fx = 0; fx < w; fx++) {
                    size_t p = (size_t)fy * w + fx;
                    int keep = (g_clothMask[p] != BZ_COVER_NONE &&
                                !(g_embossMask && g_embossMask[p])) ||
                               g_clothWho[p] == 255;
                    if (keep) g_silMask[p] = 1;
                }
        }
        if (g_silDilate > 0) {
            size_t sn = (size_t)w * h;
            bzt_relabel(BZT_BF_DILATE);
            if (g_noFastScan || !sil_buffers(sn)) {
                sil_grow_passes(g_silMask, w, h, g_silDilate);
            } else {
                if (fastGuard) {
                    bzt_relabel(BZT_BF_PROOF);
                    memcpy(g_silOld, g_silMask, sn);
                    sil_grow_passes(g_silOld, w, h, g_silDilate);
                    bzt_relabel(BZT_BF_DILATE);
                }
                sil_grow_square(g_silMask, g_silTmp, w, h, g_silDilate);
                if (fastGuard) {
                    g_growChecked++;
                    if (memcmp(g_silOld, g_silMask, sn) != 0) {
                        size_t i, diff = 0;
                        for (i = 0; i < sn; i++)
                            if (g_silOld[i] != g_silMask[i]) diff++;
                        g_growMismatch++;
                        if (g_fastDiag > 0) {
                            g_fastDiag--;
                            logf("!!! [fastscan] the square grow differs from "
                                 "the three passes at %u of %u px (%dx%d, "
                                 "radius %d) -- they must agree",
                                 (unsigned)diff, (unsigned)sn, w, h,
                                 g_silDilate);
                        }
                    }
                }
            }
        }
        bzt_relabel(BZT_BF_CLIP);
        int stride3 = w + rowAdv;
        unsigned n = 0;
        for (y = 0; y < h; y++) {
            const unsigned char *sil = g_silMask + (size_t)(h - 1 - y) * w;
            unsigned char *cl = g_clothMask + (size_t)(h - 1 - y) * w;
            for (x = 0; x < w; x++) {
                if (sil[x]) continue;
                if (m3[(size_t)y * stride3 + x] == BZ_TRANSPARENT_INDEX)
                    continue;
                if (cl[x] == BZ_COVER_NONE) continue;
                if (g_clothWho[(size_t)(h - 1 - y) * w + x] == 255) continue;
                m3[(size_t)y * stride3 + x] = BZ_TRANSPARENT_INDEX;
                cl[x] = BZ_COVER_NONE;
                n++;
            }
        }
        g_silClipped += n;
        if (g_silDiag > 0 && n) {
            g_silDiag--;
            logf("[silhouette] clipped %u px that fell OUTSIDE the union of "
                 "her discs -- effects overhanging the baby, discarded so they "
                 "apply to her and her clothes only", n);
        }
    }

    g_ballzStage = 6;
    bzt_relabel(BZT_BF_CLAIM);
    {
        unsigned char *d = bits + base;
        unsigned char *m = scratch + base;
        unsigned char *o = plane + base;
        unsigned char *f = fplane + base;
        unsigned char *pl = pplane + base;
        unsigned char *vl = vplane + base;
        for (y = 0; y < h; y++) {
            const unsigned char *was = before + (size_t)y * w;
            const unsigned char *cloth =
                clothed ? g_clothMask + (size_t)(h - 1 - y) * w : NULL;
            const unsigned char *fgn =
                (clothed && g_foreignMask) ? g_foreignMask + (size_t)(h - 1 - y) * w
                                          : NULL;
            const unsigned char *bval =
                (clothed && g_ballVal) ? g_ballVal + (size_t)(h - 1 - y) * w
                                       : NULL;
            for (x = 0; x < w; x++) {
                unsigned char mark;
                if (!g_noFastScan && m[x] == BZ_TRANSPARENT_INDEX) {
                    unsigned bp = 0;
                    x = k_key_run(d, m, was, x, w, &bp);
                    g_gdiBypassPx += (int)bp;
                    if (x >= w) break;
                }
                if (d[x] != was[x] && m[x] == was[x]) g_gdiBypassPx++;
                if (m[x] == BZ_TRANSPARENT_INDEX) continue;
                mark = cloth ? cloth[x] : BZ_COVER_NONE;
                if (clothed) {
                    if (mark == BZ_COVER_CLOTH) g_cloIdxHist[m[x]]++;
                    else if (mark < BZ_COVER_CLOTH) g_bodIdxHist[m[x]]++;
                }
                if (clothed && mark < BZ_COVER_CLOTH &&
                    (m[x] == BZ_STRIPE_RED || m[x] == BZ_STRIPE_BLUE)) {
                    unsigned char wb = cloth
                        ? g_clothWho[(size_t)(h - 1 - y) * w + x] : 0;
                    if (wb && wb - 1 < MAX_MAP_BALLS) g_whoHist[wb - 1]++;
                }
                if (clothed && (m[x] == BZ_STRIPE_RED ||
                                m[x] == BZ_STRIPE_BLUE)) {
                    int sw = (m[x] == BZ_STRIPE_RED) ? 0 : 1;
                    g_stripeMark[sw][mark >= BZ_COVER_CLOTH
                                        ? (mark == BZ_COVER_CLOTH ? 2 : 3)
                                        : mark]++;
                }
                if (m[x] != was[x] || mark != BZ_COVER_NONE) {
                    int claimIt = (mark != BZ_COVER_NONE);
                    d[x] = m[x];
                    if (!claimIt) {
                        g_unmarkedPx++;
                        g_noBallBodyPx++;
                        g_noBallIdxHist[m[x]]++;
                        continue;
                    }
                    if (fgn && fgn[x] && bval &&
                        bval[x] != BZ_TRANSPARENT_INDEX && m[x] != bval[x]) {
                        g_overdrawnPx++;
                        g_overdrawnIdx[m[x]]++;
                        o[x] = 0;
                        pl[x] = 0;
                        f[x] = g_frameId;
                        vl[x] = d[x];
                        continue;
                    }
                    if (mark >= BZ_COVER_CLOTH) g_clothPx++;
                    if (m[x] == was[x]) g_clothCovered++;
                    if (mark < BZ_COVER_CLOTH) {
                        if (clothed) {
                            if (mark == BZ_COVER_BODY) {
                                g_bodyMarkPx++;
                                g_bodyIdxHist[m[x]]++;
                            } else {
                                g_noneMarkPx++;
                                g_noneIdxHist[m[x]]++;
                            }
                        }
                        o[x] = (unsigned char)owner;
                        pl[x] = 0;
                    } else if (g_showClothes) {
                        o[x] = (unsigned char)owner;
                        pl[x] = (unsigned char)(mark == BZ_COVER_CLOTH
                                                    ? g_dbgBare : g_dbgOwn);
                    } else if (mark == BZ_COVER_CLOTH) {
                        o[x] = 0;
                        pl[x] = 0;
                    } else {
                        o[x] = (unsigned char)(owner);
                        pl[x] = (unsigned char)(mark - BZ_COVER_CLOTH);
                        g_clothOwnPx++;
                    }
                    if (mark > g_clothMarkSeen) g_clothMarkSeen = mark;
                    f[x] = g_frameId;
                    vl[x] = d[x];
                }
            }
            d += w + rowAdv;
            m += w + rowAdv;
            o += w + rowAdv;
            f += w + rowAdv;
            pl += w + rowAdv;
            vl += w + rowAdv;
        }
    }

    bzt_relabel(BZT_BF_AFTER);

    if (g_traceLeft > 0) {
        const char *who = (owner > 0 && g_owners[owner].used)
                              ? g_owners[owner].name : "baby";
        stage_dump(scratch, port, "b_CLONE", who);
        stage_dump(bits, port, "c_SCENE_after_baby", who);
        who_dump((unsigned)g_frameId, who);
    }
    {
        int td = bzt_enter(BZT_CAPTURE, 0);
        capture_layers(scratch, base, w, h, rowAdv, owner, clothed);
        bzt_leave(td);
    }
    held_done();

    if (clothed && g_compDiag > 0) {
        int agree = 0, differ = 0, oldOnly = 0, newOnly = 0;
        const unsigned char *o2 = plane + base;
        const unsigned char *p2 = pplane + base;
        int stride2 = w + rowAdv;
        for (y = 0; y < h; y++) {
            for (x = 0; x < w; x++) {
                int oldOwner, newOwner = -1, li;
                unsigned char ow = o2[(size_t)y * stride2 + x];
                unsigned char pi = p2[(size_t)y * stride2 + x];
                oldOwner = (pi && pi < MAX_OWNERS && g_owners[pi].used &&
                            !g_owners[pi].sprite) ? pi : ow;
                for (li = g_layerCount - 1; li >= 0; li--) {
                    Layer *ly = &g_layers[li];
                    if (!ly->used || ly->w != w || ly->h != h) continue;
                    if (ly->cov[(size_t)y * w + x]) { newOwner = ly->owner; break; }
                }
                if (newOwner < 0 && !ow) { agree++; continue; }
                if (newOwner < 0) { oldOnly++; continue; }
                if (!ow && newOwner == 0) { agree++; continue; }
                if (newOwner == oldOwner) agree++;
                else if (!ow) newOnly++;
                else differ++;
            }
        }
        g_compDiag--;
        logf("[composite] ownership agrees on %d px; %d claimed-but-no-layer, "
             "%d layer-but-unclaimed, %d genuinely disagree -- byte-identical "
             "output needs the last three at zero",
             agree, oldOnly, newOnly, differ);
    }
    if (g_layerCount && (g_layerDiagTick++ % LAYER_DIAG_EVERY) == 0) {
        int li, k, j, n = 0, top[5];
        for (li = 0; li < g_layerCount; li++)
            logf("[layer] %-10s seq %u  owner %d (%s)  %u px in a %dx%d box",
                 li == 0 ? "captured" : "", g_layers[li].seq,
                 g_layers[li].owner,
                 (g_layers[li].owner > 0 && g_owners[g_layers[li].owner].used)
                     ? g_owners[g_layers[li].owner].name : "stock",
                 g_layers[li].npx, g_layers[li].w, g_layers[li].h);
        for (k = 0; k < 256; k++) {
            if (!g_noBallIdxHist[k]) continue;
            for (j = n; j > 0 && g_noBallIdxHist[top[j - 1]] < g_noBallIdxHist[k]; j--)
                if (j < 5) top[j] = top[j - 1];
            if (j < 5) top[j] = k;
            if (n < 5) n++;
        }
        if (n)
            logf("[layer] UNMARKED: %d px in her render that NO layer holds "
                 "-- drawn by something nothing brackets. top indices: "
                 "%d=%u %d=%u %d=%u %d=%u %d=%u", g_noBallBodyPx,
                 n > 0 ? top[0] : -1, n > 0 ? g_noBallIdxHist[top[0]] : 0,
                 n > 1 ? top[1] : -1, n > 1 ? g_noBallIdxHist[top[1]] : 0,
                 n > 2 ? top[2] : -1, n > 2 ? g_noBallIdxHist[top[2]] : 0,
                 n > 3 ? top[3] : -1, n > 3 ? g_noBallIdxHist[top[3]] : 0,
                 n > 4 ? top[4] : -1, n > 4 ? g_noBallIdxHist[top[4]] : 0);
    }

    if (g_claimDiagLeft > 0) {
        int claimed = 0, changed = 0, k;
        int stride = w + rowAdv;
        unsigned char *o = plane + base;
        unsigned char *f = fplane + base;
        unsigned char *m = scratch + base;
        g_claimDiagLeft--;
        for (y = 0; y < h; y++) {
            const unsigned char *was = before + (size_t)y * w;
            for (k = 0; k < w; k++) {
                if (f[k] == g_frameId && o[k] == (unsigned char)owner) claimed++;
                if (m[k] != was[k]) changed++;
            }
            o += stride; f += stride; m += stride;
        }
        logf("[claim] owner %d (%s) rect %dx%d: renderer changed %d px, "
             "claimed %d px", owner,
             (owner > 0 && g_owners[owner].used) ? g_owners[owner].name : "stock",
             w, h, changed, claimed);
    }

    if (clothed && g_clothLogBudget > 0) {
        static int lastBalls[MAX_OWNERS], lastGarment[MAX_OWNERS];
        static void *lastMap[MAX_OWNERS];
        static int seen[MAX_OWNERS];
        int slot = (owner > 0 && owner < MAX_OWNERS) ? owner : 0;
        if (!seen[slot] || lastBalls[slot] != g_clothBalls ||
            lastGarment[slot] != g_clothGarment ||
            lastMap[slot] != (void *)g_clothMapCur) {
            seen[slot] = 1;
            lastBalls[slot] = g_clothBalls;
            lastGarment[slot] = g_clothGarment;
            lastMap[slot] = g_clothMapCur;
            g_clothLogBudget--;
            logf("[clothes] owner %d (%s) ballz 0x%08X: %d of %d ballz are "
                 "clothing (%d added by a garment, %d re-textured); %d of them "
                 "resolve through a garment palette; map %s",
                 owner,
                 (owner > 0 && g_owners[owner].used) ? g_owners[owner].name
                                                     : "stock",
                 (unsigned)g_clothBallz, g_clothBalls, g_clothNumBalls,
                 g_clothAdded, g_clothBalls - g_clothAdded, g_clothGarment,
                 g_clothMapCur ? "found" : "NOT FOUND for this ballz");
            {
                void *direct = *(void **)((char *)g_clothBallz + OFF_XBallz_linez);
                void *hold = *(void **)((char *)g_clothBallz + OFF_XBallz_holder);
                logf("[clothes]   linez via holder 0x%08X, direct 0x%08X -- %s",
                     (unsigned)g_clothLinez, (unsigned)direct,
                     (g_clothLinez == direct) ? "same object"
                                              : "DIFFERENT objects");
                (void)hold;
            }
        }
    }

    if (clothed && g_refDiag > 0 && g_refPx) {
        int top[6], n = 0, k, j;
        g_refDiag--;
        for (k = 0; k < 256; k++) {
            if (!g_refIdx[k]) continue;
            for (j = n; j > 0 && g_refIdx[top[j - 1]] < g_refIdx[k]; j--)
                if (j < 6) top[j] = top[j - 1];
            if (j < 6) top[j] = k;
            if (n < 6) n++;
        }
        logf("[refused] fills the hook attributes to NOBODY wrote %u px; "
             "whatever they cover keeps the mark of the ball underneath",
             g_refPx);
        for (k = 0; k < n; k++)
            logf("[refused]     index %3d  %8u px%s", top[k], g_refIdx[top[k]],
                 (top[k] == BZ_STRIPE_RED || top[k] == BZ_STRIPE_BLUE)
                     ? "   <- THE TEE" : "");
        logf("[refused]     the tee specifically: index %d %u px, index %d %u px",
             BZ_STRIPE_RED, g_refIdx[BZ_STRIPE_RED],
             BZ_STRIPE_BLUE, g_refIdx[BZ_STRIPE_BLUE]);
    }

    if (clothed && g_whoDiag > 0) {
        int b, n = 0;
        for (b = 0; b < MAX_MAP_BALLS; b++) if (g_whoHist[b]) n++;
        if (n) {
            g_whoDiag--;
            logf("[who] ballz that claimed a tee pixel as HERS (index 229/117):");
            for (b = 0; b < MAX_MAP_BALLS; b++)
                if (g_whoHist[b])
                    logf("[who]     ball %3d  %6u px   engine says clothing: %d",
                         b, g_whoHist[b], is_clothing_ball(b));
        }
    }

    if (clothed && g_madeDiag > 0) {
        int pass, said = 0;
        for (pass = 0; pass < 2; pass++) {
            const unsigned *hist = pass ? g_bodIdxHist : g_cloIdxHist;
            int top[10], n = 0, k, j;
            for (k = 0; k < 256; k++) {
                if (!hist[k]) continue;
                for (j = n; j > 0 && hist[top[j - 1]] < hist[k]; j--)
                    if (j < 10) top[j] = top[j - 1];
                if (j < 10) top[j] = k;
                if (n < 10) n++;
            }
            if (!n) continue;
            said = 1;
            logf("[made] %s", pass
                 ? "pixels of hers that take HER palette (cover 0 or 1)"
                 : "pixels marked clothing-in-the-STOCK-palette (cover 2)");
            for (k = 0; k < n; k++)
                logf("[made]     index %3d  %8u px   stock 0x%06X   "
                     "hers 0x%06X", top[k], hist[top[k]], g_stockLut[top[k]],
                     (owner > 0) ? g_owners[owner].lut32[top[k]] : 0);
        }
        if (said) g_madeDiag--;
    }

    if (clothed && g_stripeDiag > 0 &&
        (g_stripeMark[0][0] | g_stripeMark[0][1] | g_stripeMark[0][2] |
         g_stripeMark[0][3])) {
        static const char *const nm[2] = { "229 RED  #FE1814",
                                           "117 BLUE #09A0D0" };
        int sw;
        g_stripeDiag--;
        for (sw = 0; sw < 2; sw++)
            logf("[stripe] index %s  none=%u  BODY=%u  cloth/stock=%u  "
                 "garment=%u", nm[sw], g_stripeMark[sw][0], g_stripeMark[sw][1],
                 g_stripeMark[sw][2], g_stripeMark[sw][3]);
        if (owner > 0)
            logf("[stripe] index 229 is 0x%06X in the stock palette and "
                 "0x%06X through owner %d (%s) -- a pixel that takes her "
                 "palette shows the second",
                 g_stockLut[BZ_STRIPE_RED],
                 g_owners[owner].lut32[BZ_STRIPE_RED], owner,
                 g_owners[owner].name);
    }

    if (clothed && g_ballTableDiag > 0) {
        int b, any = 0;
        for (b = 0; b < g_clothNumBalls && b < MAX_MAP_BALLS; b++)
            if (g_bpPx[b]) { any = 1; break; }
        if (any) {
            g_ballTableDiag--;
            logf("[balls] ball  cover  engine  map  px drawn  top index");
            for (b = 0; b < g_clothNumBalls && b < MAX_MAP_BALLS; b++) {
                if (!g_bpPx[b]) continue;
                logf("[balls] %4d  %5d  %6d  %3d  %8u  %d x%u%s",
                     b, g_bpCover[b], is_clothing_ball(b),
                     g_clothMapCur ? g_clothMapCur->owner[b] : 0,
                     g_bpPx[b], g_bpTopIdx[b], g_bpTopN[b],
                     g_bpCover[b] < BZ_COVER_CLOTH ? "   <- HER PALETTE" : "");
            }
        }
    }

    if (clothed && g_teeDiag > 0 && (g_bodyMarkPx + g_noneMarkPx) > 0) {
        static const char *const which[2] = {
            "BODY  (a ball covered it and was classified as hers)",
            "NONE  (nothing marked it -- whatever drew it carried no ball)"
        };
        int pass;
        g_teeDiag--;
        for (pass = 0; pass < 2; pass++) {
            const unsigned *hist = pass ? g_noneIdxHist : g_bodyIdxHist;
            unsigned tot = pass ? g_noneMarkPx : g_bodyMarkPx;
            int top[6], n = 0, k, j;
            for (k = 0; k < 256; k++) {
                if (!hist[k]) continue;
                for (j = n; j > 0 && hist[top[j - 1]] < hist[k]; j--)
                    if (j < 6) top[j] = top[j - 1];
                if (j < 6) top[j] = k;
                if (n < 6) n++;
            }
            logf("[tee] %-62s %u px", which[pass], tot);
            for (k = 0; k < n; k++)
                logf("[tee]     index %3d  %8u px", top[k], hist[top[k]]);
        }
    }

    if (clothed && g_clothGarment > 0 && g_garmentPxDiag > 0) {
        int gslot = 0, b;
        for (b = 0; b < g_clothNumBalls; b++)
            if (g_clothMapCur && b < MAX_MAP_BALLS &&
                g_clothMapCur->owner[b] && is_clothing_ball(b)) {
                gslot = g_clothMapCur->owner[b] - 1;
                break;
            }
        g_garmentPxDiag--;
        logf("[clothes]   mask byte %d (2 = stock, 2+n = owner n); %d px "
             "clothing, %d of them sent to a garment slot",
             g_clothMarkSeen, g_clothPx, g_clothOwnPx);
        if (gslot > 0)
            logf("[clothes]   garment slot %d \"%s\": used=%d sprite=0x%08X; "
                 "index 70 is 0x%06X through it, 0x%06X through hers",
                 gslot, g_owners[gslot].name, g_owners[gslot].used,
                 (unsigned)g_owners[gslot].sprite, g_owners[gslot].lut32[70],
                 (owner > 0) ? g_owners[owner].lut32[70] : 0);
    }
    if (clothed && g_clothDiagLeft > 0) {
        g_clothDiagLeft--;
        logf("[clothes]   %d attributed fills; %d px clothing, %d px claimed by "
             "ball coverage that the comparison could not see",
             g_clothFills, g_clothPx, g_clothCovered);
        logf("[clothes]   ball pixels so far: %u found EXACTLY (the rect was "
             "keyed, XFillNormalCircle), %u by comparison (emboss, specular or "
             "an outline, which read the destination)",
             g_exactBallPx, g_compareBallPx);
    logf("[clothes]   lines wrote %u px, %u of which carried the WRONG mark "
         "until now -- a limb drawn as a line between a dressed ball and a bare "
         "one", g_linePx, g_lineFixPx);
    logf("[linez] %u bracket(s) could not be opened at all", g_primBeginFail);
    logf("[linez] XDrawLine: %u call(s), %u refused by a gate (%u of those "
         "because a bracket was already open), %u had no usable bracket, %u no "
         "readable endpoints, %u reached the sentinel",
         g_xdlCalls, g_xdlGated, g_xdlBracketSet, g_xdlNoBracket, g_xdlNoBox,
         g_xdlSentinel);
    {
        int mi;
        for (mi = 0; mi < g_modeCount; mi++) {
            int tk[3], tn = 0, k, j2;
            char mb[64];
            for (k = 0; k < 256; k++) {
                if (!g_modeIdx[mi][k]) continue;
                for (j2 = tn; j2 > 0 && g_modeIdx[mi][tk[j2 - 1]] < g_modeIdx[mi][k]; j2--)
                    if (j2 < 3) tk[j2] = tk[j2 - 1];
                if (j2 < 3) tk[j2] = k;
                if (tn < 3) tn++;
            }
            mb[0] = 0;
            for (k = 0; k < tn; k++)
                _snprintf(mb + strlen(mb), sizeof(mb) - 1 - strlen(mb),
                          " %d=%u", tk[k], g_modeIdx[mi][tk[k]]);
            mb[sizeof(mb) - 1] = 0;
            logf("[fillmode] crb[0x1C]=%d drew %u px; top indices:%s",
                 g_modeVal[mi], g_modePx[mi], mb);
        }
    }
    logf("[outline] gates H=%u V=%u -- 0 on both means the engine would not "
         "outline her either", g_outlineHLast, g_outlineVLast);
    if (g_gapSkipped || g_outlineColoured)
        logf("[outline] from her LNZ: %u px left without an outline, %u px in the "
             "colour it names (%u of them on her clothes)", g_gapSkipped,
             g_outlineColoured, g_outlineMoved);
    logf("[bg] %u restore(s) were refused for belonging to a port other than "
         "the one the composite reads -- each would have written not-room "
         "into the background layer", g_bgWrongPort);
    {
        int li2, live = 0;
        for (li2 = 0; li2 < g_layerCount; li2++)
            if (g_layers[li2].used) live++;
        logf("[layers] %d of %d slots live (table high-water %d of %d); %u "
             "layer(s) refused for a full table -- a number that climbs and "
             "never falls is a leak", live, g_layerCount, g_layerCount,
             MAX_LAYERS, g_layerRefused);
        logf("[sprite] %u layer(s) released because the sprite that made "
             "them drew again, %u of those in a completely different place "
             "-- every one of which was a stamp waiting to happen.",
             g_srcDrops, g_srcMoved);
        logf("[bg] the restore hooks were entered %u time(s): %u reached the "
             "capture, %u turned back on their arguments, %u on a port with "
             "no 8-bit plane, %u on geometry, %u on an empty rect. Zero "
             "entries means the restore that erases a sprite is some other "
             "function entirely.", g_bgCalls, g_bgOk, g_bgBailArgs,
             g_bgBailBits, g_bgBailGeom, g_bgBailSize);
    }
    logf("[film] %u px captured exactly -- seeded twice with different "
         "values and kept where the two agree, so no palette index is "
         "reserved and no art can be read as background", g_fsExactPx);
    logf("[film] %u px were drawn by a filmstrip during a baby's render, and "
         "%u px were refused from her layer because of it -- her layer is her "
         "body and her clothes, never a toy", g_fmMarked, g_fmRefused);
    logf("[held] %u render(s) of a sprite a baby holds, drawn inside her "
         "render: %u px went to its own layer, %u of them drawn in the colour "
         "already there, %u she drew over "
         "again afterwards (hers), %u px refused from her layer; %u "
         "render(s) did not name their sprite, %u had no room, %u fault(s)%s",
         g_heldDraws, g_heldToyPx, g_heldSame, g_heldLater, g_heldRefused, g_heldNoId,
         g_heldNoRoom, g_heldFaults,
         g_noHeldLayer ? " -- _NoHeldLayer is set, so none of this ran" : "");
    logf("[toy] %u ballz render(s) of a loose toy: %u px, %u of them drawn in "
         "the colour already there, which a comparison cannot see%s",
         g_looseDraws, g_loosePx, g_looseSame,
         g_noBallzKey ? " -- _NoBallzKey is set, so none of this ran" : "");
    logf("[guest] %u ballz render(s) of a toy another toy's draw drew (one "
         "sitting on a high chair): %u px went to its own layer, %u of them "
         "drawn in the colour already there; %u render(s) got none%s",
         g_guestDraws, g_guestPx, g_guestSame, g_guestRefused,
         g_noGuestLayer ? " -- _NoGuestLayer is set, so none of this ran" : "");
    logf("[palette] %u time(s) a sprite answered to the palette slot of a toy "
         "from another file (built where that toy's sprite had been) and took "
         "its own file's%s", g_slotRehomed,
         g_noSlotFileCheck ? " -- _NoSlotFileCheck is set, so none was looked for" : "");
    logf("[edge] %u render(s) of a baby whose rect ran off the port were taken "
         "in the part of it the port has; %u had nothing on the port%s",
         g_babyCut, g_babyOffPort,
         g_noBabyPortClip ? " -- _NoBabyPortClip is set, so each was left to "
                            "the engine, in the game's colours" : "");
    logf("[palette] %u picture(s) of a toy drawn by the toy chest, or whatever "
         "else held it, took the toy's own palette%s", g_heldPictures,
         g_noHeldPicture ? " -- _NoHeldPicture is set, so none was looked for" : "");
    logf("[mirror] %u stage draw(s) of a sprite that shows the screen through "
         "its reflect port took the Babyz palette (%d read-back port(s) "
         "known)%s; %u full-colour read(s) of the window, turned over; %u px "
         "of glass painted from them, %u layer paint(s) had no picture of "
         "their size and went through the game's table%s", g_mirrorDraws,
         g_readbackN,
         g_noMirrorPalette ? " -- _NoMirrorPalette is set, so none was looked for" : "",
         g_mirrorShots, g_mirrorPx, g_mirrorNoShot,
         g_noMirrorFlip ? " -- _NoMirrorFlip is set (or a read failed): the "
                          "game's own 8-bit copy is shown" : "");
    logf("[palette] %u picture(s) of clothes on a closet's shelf took the "
         "Babyz palette, not the room's%s", g_shelfClothes,
         g_noShelfClothes ? " -- _NoShelfClothes is set, so none was looked for" : "");
    logf("[eye] %u eyeball fill(s) attributed to the ball the loop was on; "
         "%u paint ball fill(s), %u of which had a stale rect going in",
         g_eyeFills, g_pbFills, g_pbRectMoved);
    logf("[iris] %u iris(es) drawn, %u of them in a texture of their own%s%s",
         g_irisFills, g_irisTextured,
         g_irisTaken ? " -- PetzA, or something like it, drew the rest" : "",
         g_noIrisTex ? " -- textured irises are off" : "");
    logf("[decline] %u circle fill(s) declined; %u of them during her render, %u of those with no current ball -- a fill nothing can mark",
         g_fillDeclined, g_fillDeclinedLive, g_fillDeclinedNoBall);
    logf("[linez] DoDrawLine entered %u time(s), %u bracketed; prim_end saw %u px change and marked %u; a BALL later overwrote %u primitive mark(s)",
         g_dolCalls, g_dolPassed, g_peDrew, g_peMarked, g_ballOverPrim);
    logf("[linez] of %u px a primitive DREW, %u reached the mask and %u fell "
         "outside it (my/mx out of the cloth rect) -- if drew is large and "
         "marked is 0, the marks are being computed and thrown away",
         g_primDrew, g_primMarked, g_primOffMask);
    logf("[linez] the sentinel ran %u time(s) and keyed %u px; %u px came back "
         "that NO comparison could have seen -- a primitive drawing the index "
         "already underneath -- and %u px were handed straight back because it "
         "drew nothing there.",
         g_primKeyCalls, g_primKeyErased, g_primKeyedPx, g_primKeyedPut);
    if (g_primKeyedPx || g_primKeyedPut) {
        int ltop5[5], ln = 0, lk, lj;
        char buf[96];
        for (lk = 0; lk < 256; lk++) {
            if (!g_primKeyedIdx[lk]) continue;
            for (lj = ln; lj > 0 && g_primKeyedIdx[ltop5[lj - 1]] < g_primKeyedIdx[lk]; lj--)
                if (lj < 5) ltop5[lj] = ltop5[lj - 1];
            if (lj < 5) ltop5[lj] = lk;
            if (ln < 5) ln++;
        }
        buf[0] = 0;
        for (lk = 0; lk < ln; lk++)
            _snprintf(buf + strlen(buf), sizeof(buf) - 1 - strlen(buf),
                      " %d=%u", ltop5[lk], g_primKeyedIdx[ltop5[lk]]);
        buf[sizeof(buf) - 1] = 0;
        logf("[linez] %u px a line drew that the comparison could never see -- "
             "drawn in the index already underneath, so they marked nothing and "
             "belonged to no layer. Keyed, and now they do. %u px were keyed and "
             "handed straight back. Indices:%s",
             g_primKeyedPx, g_primKeyedPut, buf);
    }
    logf("[claim]     %u px changed in her clone that nothing of hers marked -- composited so they stay on screen, claimed by nobody so they render stock. This is the high chair's tray.", g_unmarkedPx);
    logf("[foreign]   %u px a SPRITE drawing inside her render changed in her rect -- the tray in her clone, bracketed rather than inferred. Zero means no sprite draws inside her render and the tray arrives some other way.",
         g_foreignPx);
    if (g_overdrawnPx) {
        int top[5], n = 0, k, j;
        char buf[96];
        for (k = 0; k < 256; k++) {
            if (!g_overdrawnIdx[k]) continue;
            for (j = n; j > 0 && g_overdrawnIdx[top[j - 1]] < g_overdrawnIdx[k]; j--)
                if (j < 5) top[j] = top[j - 1];
            if (j < 5) top[j] = k;
            if (n < 5) n++;
        }
        buf[0] = 0;
        for (k = 0; k < n; k++)
            _snprintf(buf + strlen(buf), sizeof(buf) - 1 - strlen(buf),
                      " %d=%u", top[k], g_overdrawnIdx[top[k]]);
        buf[sizeof(buf) - 1] = 0;
        logf("[claim]     %u px her fills marked that no longer hold what those "
             "fills wrote -- something not hers drew over her inside her own "
             "port, so they are claimed for stock. This is the tray across her "
             "hips. top indices:%s", g_overdrawnPx, buf);
    }
    logf("[clothes]   two-pass mask claims %u px the colour pass never wrote, "
         "%u of them holding one of the tee's indices -- the second number is "
         "the mask taking pixels off the garment and giving them to her",
         g_maskOverPx, g_maskOverTeePx);
    logf("[clothes]   two-pass emboss/outline: %u px written by the colour "
         "pass, %u of them NOT in the keyed pass's mask -- non-zero means a "
         "keyed destination changes which pixels those fills touch",
         g_twoPassPx, g_twoPassMissPx);
    logf("[clothes]   %u px a paint ball's disc would have claimed WITHOUT "
         "drawing them -- each one claimed for her, stamped for the frame and "
         "painted in her palette", g_paintCoverPx);
    logf("[clothes]   %u px the REAL port gained during a render that was "
         "supposed to go to the clone -- non-zero confirms XDrawLine reaches "
         "its surface through GDI and escapes the bits8 redirect entirely",
         g_gdiBypassPx);
    }
    return;

plain:
    {
        int saved = g_clothBall;
        g_clothBall = -1;
        g_bodyCalledOrig = 1;
        if (g_inHerRender > 0 && g_clothLive && !g_noHeldLayer)
            held_render(self, port, rect, state);
        else if (g_inHerRender > 0)
            g_origBallzFrame(self, NULL, port, rect, state);
        else if (!g_inBabyDraw && g_snapshotOwner > 0)
            portrait_render(self, port, rect, state, g_snapshotOwner);
        else
            loose_render(self, port, rect, state);
        g_clothBall = saved;
    }
}

typedef void(__fastcall *ClothingPutOn_t)(void *self, void *edx, void *ballz);
static ClothingPutOn_t g_origClothingPutOn = NULL;
static volatile int g_putOnCalledOrig = 0;

static void clothing_puton_body(void *ci, void *ballz)
{
    unsigned char was[MAX_MAP_BALLS];
    void *linez;
    ClothMap *map;
    int n, i, claimed = 0, engineAnswering = 0;
    int stolen = 0;
    unsigned char stoleFrom = 0;
    int added = 0;
    unsigned char g;

    n = ballz_linez(ballz, &linez);
    if (!n) {
        g_putOnCalledOrig = 1;
        g_origClothingPutOn(ci, NULL, ballz);
        return;
    }

    for (i = 0; i < n; i++)
        was[i] = (unsigned char)linez_is_clothing_ball(linez, n, i);

    g_putOnCalledOrig = 1;
    g_origClothingPutOn(ci, NULL, ballz);

    g = (unsigned char)garment_owner_for(ci);
    map = clothmap_for(ballz, 1);
    if (!map) return;

    {
        void *lzNow = NULL;
        int nNow = ballz_linez(ballz, &lzNow);
        if (nNow > 0 && lzNow) {
            if (nNow > MAX_MAP_BALLS) nNow = MAX_MAP_BALLS;
            for (i = n; i < nNow; i++) was[i] = 0;
            if (nNow > n) added = nNow - n;
            n = nNow;
            linez = lzNow;
        }
    }

    for (i = 0; i < n; i++)
        if (linez_is_clothing_ball(linez, n, i)) { engineAnswering = 1; break; }

    for (i = 0; i < n; i++) {
        int now = linez_is_clothing_ball(linez, n, i);
        if (!now) {
            if (engineAnswering) map->owner[i] = 0;
            continue;
        }
        if (!was[i]) {
            unsigned char prev = map->owner[i];
            if (prev && prev != (unsigned char)(1 + g)) {
                stolen++;
                if (!stoleFrom) stoleFrom = prev;
            }
            map->owner[i] = (unsigned char)(1 + g);
            claimed++;
        }
    }

    if (*(void **)ci == BZ(VA_vtbl_FlatClothingInfo) &&
        region_rw(ci, OFF_FlatClothing_count + 4)) {
        const unsigned char *recs = *(const unsigned char **)
            ((const char *)ci + OFF_FlatClothing_ballz);
        int count = *(const int *)((const char *)ci + OFF_FlatClothing_count);
        if (recs && count > 0 && count < MAX_MAP_BALLS &&
            region_rw(recs, (size_t)count * SIZEOF_FlatBallRec)) {
            for (i = 0; i < count; i++) {
                int ball = *(const int *)(recs + (size_t)i * SIZEOF_FlatBallRec +
                                          OFF_FlatBallRec_ball);
                if (ball >= 0 && ball < n) {
                    unsigned char prev = map->owner[ball];
                    if (prev && prev != (unsigned char)(1 + g)) {
                        stolen++;
                        if (!stoleFrom) stoleFrom = prev;
                    }
                    map->owner[ball] = (unsigned char)(1 + g);
                    claimed++;
                }
            }
        }
    }

    logf("[garment] put on ballz 0x%08X: %d balls now resolve through owner "
         "%d (%s)", (unsigned)ballz, claimed, g,
         g ? g_owners[g].name : "the stock palette");
    if (added)
        logf("[garment]   ...%d of those ball(s) did not exist before this "
             "put-on: the garment ADDED them, and they are its own -- an "
             "addballz tutu on a pants item is one clothing item, not two",
             added);
    if (stolen)
        logf("[garment]   ...and %d of those ball(s) ALREADY belonged to owner "
             "%d (%s), which has just lost them: the map holds one owner per "
             "ball, so that garment can no longer mark its own pixels",
             stolen, stoleFrom - 1,
             (stoleFrom - 1) ? g_owners[stoleFrom - 1].name
                             : "the stock palette");
}

typedef void(__fastcall *ClothingTakeOff_t)(void *self, void *edx);
static ClothingTakeOff_t g_origClothingTakeOff = NULL;
static volatile int g_takeOffCalledOrig = 0;

static void clothing_takeoff_body(void *ci, unsigned callerVA)
{
    unsigned char was[MAX_MAP_BALLS];
    void *ballz, *linez = NULL;
    ClothMap *map;
    int n, i, cleared = 0;

    ballz = region_rw(ci, OFF_ClothingInfo_ballz + 4)
                ? *(void **)((char *)ci + OFF_ClothingInfo_ballz) : NULL;
    n = ballz ? ballz_linez(ballz, &linez) : 0;
    map = n ? clothmap_for(ballz, 0) : NULL;

    if (!map) {
        g_takeOffCalledOrig = 1;
        g_origClothingTakeOff(ci, NULL);
        return;
    }

    for (i = 0; i < n; i++)
        was[i] = (unsigned char)linez_is_clothing_ball(linez, n, i);

    g_takeOffCalledOrig = 1;
    g_origClothingTakeOff(ci, NULL);

    for (i = 0; i < n; i++)
        if (was[i] && !linez_is_clothing_ball(linez, n, i)) cleared++;

    logf("[garment] taken off ballz 0x%08X by 0x%08X: %d balls unflagged (the "
         "record stands while the garment is still in her Clothing)",
         (unsigned)ballz, callerVA, cleared);
}

static void __fastcall hook_ClothingInfo_TakeOff(void *self, void *edx)
{
    unsigned callerVA = (unsigned)_ReturnAddress() - (unsigned)g_bzBase +
                        BZ_PREFERRED_BASE;
    (void)edx;

    if (g_renderDisabled || g_clothesFollowBaby || !self) {
        g_origClothingTakeOff(self, NULL);
        return;
    }

    g_takeOffCalledOrig = 0;
    __try {
        clothing_takeoff_body(self, callerVA);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("!!! exception 0x%08X un-mapping a garment from its ballz",
             GetExceptionCode());
    }
    if (!g_takeOffCalledOrig) g_origClothingTakeOff(self, NULL);
}

static void __fastcall hook_ClothingInfo_PutOn(void *self, void *edx, void *ballz)
{
    (void)edx;

    if (g_layersOn && self && ballz && !geometry_fits(self, ballz)) {
        if (g_geoDiag > 0) {
            g_geoDiag--;
            logf("[layers] a garment would take her past the engine's fixed ball "
                 "arrays -- not worn");
        }
        return;
    }

    if (g_renderDisabled || g_clothesFollowBaby || !self || !ballz) {
        g_origClothingPutOn(self, NULL, ballz);
        return;
    }

    g_putOnCalledOrig = 0;
    __try {
        clothing_puton_body(self, ballz);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("!!! exception 0x%08X mapping a garment to its ballz -- it will "
             "render through the stock palette", GetExceptionCode());
    }
    if (!g_putOnCalledOrig) g_origClothingPutOn(self, NULL, ballz);
}

#define CLO_PASS_OFF   0
#define CLO_PASS_FLAT  1
#define CLO_PASS_ADD   2

static __declspec(thread) int t_cloPass = CLO_PASS_OFF;

static int g_cloBothKinds = 1;
static int g_cloMixedSeen = 0;

typedef int(__cdecl *InitFromFileV_t)(void *out, const char *file,
                                      const char *name, int want, int species,
                                      const void *libs);
static InitFromFileV_t g_origInitFromFileV = NULL;

typedef int(__fastcall *SetFilePosition_t)(void *self, void *edx,
                                           const char *tag);
static SetFilePosition_t g_origSetFilePosition = NULL;

static int __fastcall hook_LinezDict_SetFilePosition(void *self, void *edx,
                                                     const char *tag)
{
    (void)edx;

    if (t_cloPass != CLO_PASS_OFF && tag) {
        if (t_cloPass == CLO_PASS_FLAT &&
            strcmp(tag, BZ_TAG_ADD_CLOTHING) == 0) return 0;
        if (t_cloPass == CLO_PASS_ADD &&
            strcmp(tag, BZ_TAG_FLAT_CLOTHING) == 0) return 0;
    }
    return g_origSetFilePosition(self, NULL, tag);
}

static int clo_vector_count(void *out)
{
    return (out != NULL) ? *(int *)((char *)out + 4) : 0;
}

static int __cdecl hook_ClothingInfo_InitFromFileV(void *out, const char *file,
                                                   const char *name, int want,
                                                   int species,
                                                   const void *libs)
{
    int flatOK, addOK, afterFlat, afterAdd, before;

    if (!g_cloBothKinds || g_renderDisabled)
        return g_origInitFromFileV(out, file, name, want, species, libs);

    if (t_cloPass != CLO_PASS_OFF)
        return g_origInitFromFileV(out, file, name, want, species, libs);

    before = clo_vector_count(out);

    t_cloPass = CLO_PASS_FLAT;
    flatOK = g_origInitFromFileV(out, file, name, want, species, libs);
    afterFlat = clo_vector_count(out);

    t_cloPass = CLO_PASS_ADD;
    addOK = g_origInitFromFileV(out, file, name, want, species, libs);
    afterAdd = clo_vector_count(out);

    t_cloPass = CLO_PASS_OFF;

    if (afterFlat > before && afterAdd > afterFlat) {
        if (!g_cloMixedSeen++)
            logf("[clothing] mixed .clo supported: a file may carry both "
                 "[Flat Clothing] and [Add Clothing]");
        logf("[clothing] %s carries both kinds -- %d flat part(s), %d add "
             "part(s)", file ? file : "(unnamed)",
             afterFlat - before, afterAdd - afterFlat);
    }

    return (flatOK || addOK);
}

typedef int(__fastcall *PutOnNearest_t)(void *self, void *edx, void *chrz,
                                        void *vec, const void *pt);
static PutOnNearest_t g_origPutOnNearest = NULL;

typedef void *(__fastcall *PrepareClothingEvent_t)(void *self, void *edx,
                                                   void *retbuf, void *chrz);
typedef void(__fastcall *FixupClothingEvent_t)(void *self, void *edx,
                                               void *chrz, const void *pt);
typedef void(__fastcall *ClothingAddTo_t)(void *self, void *edx, void *info,
                                          void *ballz);
typedef int(__fastcall *IsBeingWorn_t)(void *self, void *edx, int kind,
                                       int deep);

#define CLO_INFO_KIND(info) (*(int *)((char *)(info) + 4))

#define CLO_MAX_PARTS 32

static int __fastcall hook_Clothing_PutOnNearestEmptySlot(void *self, void *edx,
                                                          void *chrz, void *vec,
                                                          const void *pt)
{
    void **items;
    int count, i, extra = 0;
    int before[CLO_MAX_PARTS];
    void *wornVt = NULL, *ballz;
    char ptBuf[8];
    PrepareClothingEvent_t prepare;
    FixupClothingEvent_t fixup;
    ClothingAddTo_t addTo;
    IsBeingWorn_t isWorn;
    int r, active;
    void *geoKept[0x80], *geoVec[4];

    (void)edx;

    if (g_layersOn && !g_renderDisabled && self && chrz && vec &&
        region_rw(vec, 16) &&
        region_rw((char *)chrz + OFF_ScriptSprite_ballz, 4)) {
        void **src = *(void ***)vec;
        int cnt = *(int *)((char *)vec + 4), k, m = 0;
        void *ballzArg = *(void **)((char *)chrz + OFF_ScriptSprite_ballz);

        if (cnt > 0x80) {
            logf("[layers] a clothing file with %d parts -- not worn", cnt);
            return 0;
        }
        if (ballzArg && cnt > 0 && src &&
            region_rw(src, (size_t)cnt * sizeof(void *))) {
            for (k = 0; k < cnt; k++)
                if (src[k] && geometry_fits(src[k], ballzArg))
                    geoKept[m++] = src[k];
            if (!m) {
                if (g_geoDiag > 0) {
                    g_geoDiag--;
                    logf("[layers] none of this garment's %d part(s) fit her -- "
                         "not worn", cnt);
                }
                return 0;
            }
            if (m != cnt) {
                memcpy(geoVec, vec, sizeof(geoVec));
                geoVec[0] = geoKept;
                geoVec[1] = (void *)(INT_PTR)m;
                vec = geoVec;
            }
        }
    }

    active = (g_cloBothKinds && !g_renderDisabled && self && chrz && vec);
    items = NULL; count = 0;
    if (active) {
        items = *(void ***)vec;
        count = *(int *)((char *)vec + 4);
        if (!items || count < 2 || count > CLO_MAX_PARTS) active = 0;
    }

    isWorn = (IsBeingWorn_t)BZ(VA_Clothing_IsBeingWorn);

    if (active)
        for (i = 0; i < count; i++)
            before[i] = items[i]
                      ? isWorn(self, NULL, CLO_INFO_KIND(items[i]), 1) : 1;

    r = g_origPutOnNearest(self, NULL, chrz, vec, pt);
    if (!r || !active) return r;

    for (i = 0; i < count; i++)
        if (items[i] && !before[i] &&
            isWorn(self, NULL, CLO_INFO_KIND(items[i]), 1)) {
            wornVt = *(void **)items[i];
            break;
        }
    if (!wornVt) return r;

    for (i = 0; i < count; i++)
        if (items[i] && *(void **)items[i] != wornVt &&
            !isWorn(self, NULL, CLO_INFO_KIND(items[i]), 1)) { extra = 1; break; }
    if (!extra) return r;

    ballz = *(void **)((char *)chrz + OFF_ScriptSprite_ballz);
    if (!ballz) return r;

    prepare = (PrepareClothingEvent_t)BZ(VA_Clothing_PrepareForClothingEvent);
    fixup   = (FixupClothingEvent_t)BZ(VA_Clothing_FixupAfterClothingEvent);
    addTo   = (ClothingAddTo_t)BZ(VA_Clothing_AddTo);

    prepare(self, NULL, ptBuf, chrz);
    extra = 0;
    for (i = 0; i < count; i++) {
        void *info = items[i];
        if (!info) continue;
        if (*(void **)info == wornVt) continue;
        if (isWorn(self, NULL, CLO_INFO_KIND(info), 1)) continue;
        addTo(self, NULL, info, ballz);
        extra++;
    }
    fixup(self, NULL, chrz, ptBuf);

    if (extra)
        logf("[clothing] put on %d further part(s) from the other section of "
             "the same file -- a garment that is flat and add at once", extra);
    return r;
}

typedef void(__fastcall *SetBallTex_t)(void *self, void *edx, void *crb,
                                       const void *ballState,
                                       const void *points, int ball);
static SetBallTex_t g_origSetBallTex = NULL;

static void __fastcall hook_SetBallTextureInfo(void *self, void *edx, void *crb,
                                               const void *ballState,
                                               const void *points, int ball)
{
    (void)edx;
    if (g_clothLive && self == g_clothBallz && g_eyeDepth == 0) {
        g_clothBall = ball;
        g_clothCrb = crb;
        g_clothState = ballState;
        g_clothPoints = points;
        g_clothBallColour = crb ? *(int *)((char *)crb + OFF_CRB_colour) : -1;
        if (ball >= 0 && ball < MAX_MAP_BALLS)
            g_ballColour[ball] = g_clothBallColour;
    }
    g_origSetBallTex(self, NULL, crb, ballState, points, ball);

    if (g_clothLive && self == g_clothBallz && crb && g_texDiagLeft > 0 &&
        is_clothing_ball(ball)) {
        void *tex = *(void **)((char *)crb + OFF_CRB_texture);
        int off = *(int *)((char *)crb + OFF_CRB_texOffset);
        g_texDiagLeft--;
        if (!tex) {
            logf("[garment] ball %d colour %d has NO TEXTURE -- it is drawn "
                 "flat, so the .bmp's indices never reach the screen at all",
                 ball, g_clothBallColour);
        } else if (region_rw(tex, OFF_XTexture_dstRamp + 4)) {
            const char *nm = (const char *)tex + OFF_XTexture_name;
            logf("[garment] ball %d colour %d texture \"%s\": offset %d "
                 "ADDED to every index; remapable=%d rampIndex=%d "
                 "srcRamp=%d dstRamp=%d", ball, g_clothBallColour,
                 str_bounded(nm, 0x104) ? nm : "(unterminated)", off,
                 *(unsigned char *)((char *)tex + OFF_XTexture_remapable),
                 *(int *)((char *)tex + OFF_XTexture_rampIndex),
                 *(int *)((char *)tex + OFF_XTexture_srcRamp),
                 *(int *)((char *)tex + OFF_XTexture_dstRamp));
        }
    }
}

typedef void(__fastcall *XDrawLine_t)(void *self, void *edx, const void *a,
                                      const void *b, int colour);
static XDrawLine_t g_origXDrawLine = NULL;

typedef int(__fastcall *XFillCircleEx_t)(void *self, void *edx, void *crb);
static XFillCircleEx_t g_origXFillCircle = NULL;

typedef void(__fastcall *DrawPaintBallz_t)(void *self, void *edx, void *port,
                                           int ball, const void *crb,
                                           const void *ballState,
                                           const void *points);
static DrawPaintBallz_t g_origDrawPaintBallz = NULL;

typedef void(__fastcall *DrawEyeball_t)(void *self, void *edx, void *port,
                                        const void *frame, const void *state,
                                        int a, const void *crb, int b,
                                        const void *pt);
static DrawEyeball_t g_origDrawEyeball = NULL;

typedef void(__fastcall *DrawFilm_t)(void *self, void *edx, int frame,
                                     void *draw, const void *srcRect,
                                     const void *dstRect, int mode, int flag);
static DrawFilm_t g_origDrawFilm = NULL;

typedef int *(__fastcall *FilmBounds_t)(void *self, void *edx, int *ret,
                                        int frame);
static FilmBounds_t g_filmBounds = NULL;

static int film_rect(void *self, int frame, void *draw, const int *dest,
                     const int *clip, int *out)
{
    int ox = PORT_ORIGIN_X(draw), oy = PORT_ORIGIN_Y(draw);
    int right = PORT_WIDTH(draw) - ox, bottom = PORT_HEIGHT(draw) - oy;

    memcpy(out, dest, 16);
    if (g_filmBounds) {
        int b[4] = { 0, 0, 0, 0 };
        g_filmBounds(self, NULL, b, frame);
        if (out[2] - out[0] > b[2] - b[0]) out[2] = out[0] + (b[2] - b[0]);
        if (out[3] - out[1] > b[3] - b[1]) out[3] = out[1] + (b[3] - b[1]);
    }
    if (clip && clip != dest) {
        if (out[0] < clip[0]) out[0] = clip[0];
        if (out[1] < clip[1]) out[1] = clip[1];
        if (out[2] > clip[2]) out[2] = clip[2];
        if (out[3] > clip[3]) out[3] = clip[3];
    }
    if (out[0] < -ox) out[0] = -ox;
    if (out[1] < -oy) out[1] = -oy;
    if (out[2] > right) out[2] = right;
    if (out[3] > bottom) out[3] = bottom;
    return out[2] > out[0] && out[3] > out[1];
}

static void *g_bgOwnPort = NULL;
static int g_spOwnAny = 0;

static void bgown_reset(void)
{
    if (g_spOwn && g_spOwnCap) memset(g_spOwn, 0, g_spOwnCap);
    if (g_bgOwn && g_bgOwnCap) memset(g_bgOwn, 0, g_bgOwnCap);
    g_spOwnAny = 0;
    g_bgOwnPx = 0;
    g_bgOwnRow0 = g_bgOwnCol0 = 0;
    g_bgOwnRow1 = g_bgOwnCol1 = -1;
}

static int port_clip(void *port, const int *rect, int *out)
{
    int ox = PORT_ORIGIN_X(port), oy = PORT_ORIGIN_Y(port);
    int rb = PORT_ROWBYTES(port), ht = PORT_HEIGHT(port);
    out[0] = rect[0] < -ox ? -ox : rect[0];
    out[1] = rect[1] < -oy ? -oy : rect[1];
    out[2] = rect[2] > rb - ox ? rb - ox : rect[2];
    out[3] = rect[3] > ht - oy ? ht - oy : rect[3];
    return out[2] > out[0] && out[3] > out[1];
}

static void *stage_save_port(void)
{
    void *stage;
    if (!region_readable(BZ(VA_g_Stage), sizeof(void *))) return NULL;
    stage = *(void **)BZ(VA_g_Stage);
    if (!stage || !region_rw(stage, 0xA0)) return NULL;
    return *(void **)((char *)stage + OFF_XStage_savePort);
}

static unsigned char *spown_plane(void *port)
{
    unsigned need;
    if (!port || !region_rw(port, 0xC0)) return NULL;
    need = (unsigned)PORT_NUMBYTES(port);
    if (!need || need > 64u * 1024u * 1024u) return NULL;
    if (port != g_spOwnPort || g_spOwnCap < need) {
        if (g_spOwnCap < need) {
            if (g_spOwn) VirtualFree(g_spOwn, 0, MEM_RELEASE);
            g_spOwn = (unsigned char *)VirtualAlloc(NULL, need,
                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_spOwnCap = g_spOwn ? need : 0;
        } else {
            memset(g_spOwn, 0, g_spOwnCap);
        }
        g_spOwnPort = g_spOwnCap ? port : NULL;
        g_spOwnAny = 0;
    }
    return g_spOwnCap ? g_spOwn : NULL;
}

static void spown_note(void *draw, unsigned dbase, int dw, int dh, int dstride,
                       const unsigned char *cov, int enc)
{
    unsigned char *pl;
    int yy, xx;
    if (g_noBgOwn || !cov) return;
    if (!enc && !g_spOwnAny) return;
    if (draw != stage_save_port()) return;
    pl = spown_plane(draw);
    if (!pl) return;
    for (yy = 0; yy < dh; yy++) {
        size_t off = (size_t)dbase + (size_t)yy * dstride;
        const unsigned char *c = cov + (size_t)yy * dw;
        if (off + (size_t)dw > (size_t)g_spOwnCap) break;
        for (xx = 0; xx < dw; xx++)
            if (c[xx]) pl[off + xx] = (unsigned char)enc;
    }
    if (enc) g_spOwnAny = 1;
}

static void spown_clear(void *port, const int *rect)
{
    unsigned base;
    int r[4], w, h, rowAdv, y;
    if (!g_spOwnAny || !g_spOwn || port != g_spOwnPort) return;
    if (!region_rw(port, 0xC0) || !region_readable((void *)rect, 16)) return;
    if (!port_clip(port, rect, r) ||
        !port_geometry(port, r, &base, &w, &h, &rowAdv))
        return;
    for (y = 0; y < h; y++) {
        size_t off = (size_t)base + (size_t)y * (size_t)(w + rowAdv);
        if (off + (size_t)w > (size_t)g_spOwnCap) break;
        memset(g_spOwn + off, 0, (size_t)w);
    }
}

static void bgown_capture(void *stage, void *port, const int *rect)
{
    unsigned base, need;
    int r[4], w, h, rowAdv, stride, y, x, row0, col0;
    int sox = 0, soy = 0, srb = 0, sht = 0, vx = 0, vy = 0;
    const unsigned char *so = NULL;
    void *sp;

    if (g_noBgOwn) return;
    if (!g_spOwnAny && !g_bgOwnPx) return;
    if (!stage || !port || !rect || !region_rw(port, 0xC0) ||
        !region_readable((void *)rect, 16) || !region_rw(stage, 0xA0))
        return;
    need = (unsigned)PORT_NUMBYTES(port);
    if (!need || need > 64u * 1024u * 1024u) return;
    if (port != g_bgOwnPort || g_bgOwnCap < need) {
        if (g_bgOwnCap < need) {
            if (g_bgOwn) VirtualFree(g_bgOwn, 0, MEM_RELEASE);
            g_bgOwn = (unsigned char *)VirtualAlloc(NULL, need,
                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_bgOwnCap = g_bgOwn ? need : 0;
        } else {
            memset(g_bgOwn, 0, g_bgOwnCap);
        }
        g_bgOwnPort = g_bgOwnCap ? port : NULL;
        g_bgOwnPx = 0;
        g_bgOwnRow0 = g_bgOwnCol0 = 0;
        g_bgOwnRow1 = g_bgOwnCol1 = -1;
        if (!g_bgOwnCap) return;
    }
    if (!port_clip(port, rect, r) ||
        !port_geometry(port, r, &base, &w, &h, &rowAdv))
        return;
    stride = w + rowAdv;
    row0 = (int)(base / (unsigned)stride);
    col0 = (int)(base % (unsigned)stride);

    sp = *(void **)((char *)stage + OFF_XStage_savePort);
    if (sp && sp == g_spOwnPort && g_spOwn &&
        !*((unsigned char *)stage + 0x9C) && region_rw(sp, 0xC0)) {
        sox = PORT_ORIGIN_X(sp);
        soy = PORT_ORIGIN_Y(sp);
        srb = PORT_ROWBYTES(sp);
        sht = PORT_HEIGHT(sp);
        if (srb > 0 && sht > 0 &&
            (unsigned)srb * (unsigned)sht <= g_spOwnCap)
            so = g_spOwn;
    }
    if (so) {
        unsigned char **shl = (unsigned char **)BZ(VA_g_ShlGlobals);
        if (shl && *shl && region_readable(*shl + OFF_ShlGlobals_view, 8)) {
            vx = *(int *)(*shl + OFF_ShlGlobals_view);
            vy = *(int *)(*shl + OFF_ShlGlobals_view + 4);
        }
    }
    for (y = 0; y < h; y++) {
        size_t off = (size_t)base + (size_t)y * stride;
        const unsigned char *srow = NULL;
        unsigned char *dst;
        int sc0 = r[0] + vx + sox, sr = sht - (r[3] + vy + soy) + y;
        if (off + (size_t)w > (size_t)g_bgOwnCap) break;
        dst = g_bgOwn + off;
        if (so && sr >= 0 && sr < sht) srow = so + (size_t)sr * srb;
        for (x = 0; x < w; x++) {
            int sc = sc0 + x;
            unsigned char v = (srow && sc >= 0 && sc < srb) ? srow[sc] : 0;
            unsigned char o = dst[x];
            if (v == o) continue;
            dst[x] = v;
            if (!v) { g_bgOwnPx--; continue; }
            if (!o) g_bgOwnPx++;
            if (g_bgOwnRow1 < g_bgOwnRow0) {
                g_bgOwnRow0 = g_bgOwnRow1 = row0 + y;
                g_bgOwnCol0 = g_bgOwnCol1 = col0 + x;
            } else {
                if (row0 + y < g_bgOwnRow0) g_bgOwnRow0 = row0 + y;
                if (row0 + y > g_bgOwnRow1) g_bgOwnRow1 = row0 + y;
                if (col0 + x < g_bgOwnCol0) g_bgOwnCol0 = col0 + x;
                if (col0 + x > g_bgOwnCol1) g_bgOwnCol1 = col0 + x;
            }
        }
    }
    if (!g_bgOwnPx) {
        g_bgOwnRow0 = g_bgOwnCol0 = 0;
        g_bgOwnRow1 = g_bgOwnCol1 = -1;
    }
}

static void bg_capture(void *port, const int *rect)
{
    unsigned base;
    int w, h, rowAdv, y, x, stride;
    unsigned char *bits;

    g_bgCalls++;
    if (!port || !rect || !region_rw(port, 0xC0) ||
        !region_rw((void *)rect, 16))
        { g_bgBailArgs++; return; }
    bits = PORT_BITS8(port);
    if (!bits) { g_bgBailBits++; return; }
    if (!rect_geometry(port, rect, &base, &w, &h, &rowAdv))
        { g_bgBailGeom++; return; }
    if (w <= 0 || h <= 0) { g_bgBailSize++; return; }
    g_bgOk++;
    stride = w + rowAdv;
    {
        unsigned need = (unsigned)PORT_NUMBYTES(port);
        if (!need || need > 64u * 1024u * 1024u) return;
        if (g_bgCap < need) {
            if (g_bgPx) VirtualFree(g_bgPx, 0, MEM_RELEASE);
            if (g_bgCov) VirtualFree(g_bgCov, 0, MEM_RELEASE);
            g_bgPx = (unsigned char *)VirtualAlloc(NULL, need,
                         MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_bgCov = (unsigned char *)VirtualAlloc(NULL, need,
                          MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_bgCap = (g_bgPx && g_bgCov) ? need : 0;
            g_bgPxSeen = 0;
        }
        if (!g_bgCap) return;
        if (!g_bgPort) g_bgPort = port;
        if (port != g_bgPort) {
            g_bgWrongPort++;
            return;
        }
        g_bgStride = stride;
        for (y = 0; y < h; y++) {
            size_t off = (size_t)base + (size_t)y * stride;
            const unsigned char *src = bits + off;
            if (off + (size_t)w > (size_t)g_bgCap) break;
            for (x = 0; x < w; x++) {
                if (!g_bgCov[off + x]) g_bgPxSeen++;
                g_bgPx[off + x] = src[x];
                g_bgCov[off + x] = 1;
            }
        }
    }
    if (g_bgDiag > 0) {
        g_bgDiag--;
        logf("[bg] the room restored %dx%d at base %u stride %d on port "
             "%08X -- read back, %u px known so far. A stride that differs "
             "between here and the composite means the two are indexing "
             "different buffers.", w, h, base, stride, (unsigned)port,
             g_bgPxSeen);
    }
}

typedef const int *(__fastcall *FillDrawPort_t)(void *self, void *edx,
                                                const void *rect);
static FillDrawPort_t g_origFillDrawPort = NULL;
static unsigned g_fdpCalls = 0;

static const int *__fastcall hook_FillDrawPort(void *self, void *edx,
                                               const void *rect)
{
    const int *r;
    (void)edx;
    r = g_origFillDrawPort(self, NULL, rect);
    if (!g_renderDisabled && self && rect) {
        __try {
            void *port = *(void **)((char *)self + OFF_XStage_port);
            g_fdpCalls++;
            if (port) bg_capture(port, (const int *)rect);
            if (port) bgown_capture(self, port, (const int *)rect);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return r;
}

typedef const int *(__fastcall *FillSavePort_t)(void *self, void *edx,
                                                const void *rect);
static FillSavePort_t g_origFillSavePort = NULL;

static const int *__fastcall hook_FillSavePort(void *self, void *edx,
                                               const void *rect)
{
    const int *r;
    (void)edx;
    r = g_origFillSavePort(self, NULL, rect);
    if (!g_renderDisabled && g_spOwnAny && self && rect) {
        __try {
            if (region_rw(self, 0xA0)) {
                void *sp = *(void **)((char *)self + OFF_XStage_savePort);
                if (sp) spown_clear(sp, (const int *)rect);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return r;
}

static void __fastcall hook_DrawFilmstripImage(void *self, void *edx,
                                               int frame, void *draw,
                                               const void *srcRect,
                                               const void *dstRect,
                                               int mode, int flag)
{
    (void)edx;
    if (g_filmAllDiag > 0 && g_renderFills > 0 && g_hostRectR > g_hostRectL &&
        region_rw((void *)dstRect, 16) &&
        ((const int *)dstRect)[0] <= g_hostRectR &&
        ((const int *)dstRect)[2] >= g_hostRectL &&
        ((const int *)dstRect)[1] <= g_hostRectB &&
        ((const int *)dstRect)[3] >= g_hostRectT) {
        const int *r = (const int *)dstRect;
        g_filmAllDiag--;
        logf("[film] blit dst %d,%d..%d,%d  fills %u of her render #%u "
             "(began at %u)  %s  %s  stage=%s",
             r[0], r[1], r[2], r[3], g_ballFillCount, g_herRenderNo,
             g_renderFills,
             g_inHerRender ? "INSIDE HER RENDER" : "outside her render",
             g_filmOpen ? "(keyed)" : "(not keyed)",
             (g_stageOwnerNow > 0 && g_stageOwnerNow < MAX_OWNERS &&
              g_owners[g_stageOwnerNow].used)
                 ? g_owners[g_stageOwnerNow].name : "-");
    }
    if (!g_filmDepth) g_fsDraws++;
    if (!g_filmSave)
        g_filmSave = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (g_filmDepth > 0 || !srcRect ||
        (dstRect && !region_rw((void *)dstRect, 16)) ||
        !draw || !region_rw(draw, 0xC0) || !g_filmSave) {
        if (g_filmDepth > 0) g_fsBailNest++;
        else if (!g_filmSave) g_fsBailNoBuf++;
        else g_fsBailArgs++;
        g_filmDepth++;
        g_origDrawFilm(self, NULL, frame, draw, srcRect, dstRect, mode, flag);
        g_filmDepth--;
        return;
    }
    {
        int dr[4];
        unsigned nb = (unsigned)PORT_NUMBYTES(draw);
        unsigned char *pb = PORT_BITS8(draw);
        unsigned dbase;
        int dw = 0, dh = 0, drow, dstride, yy, xx, owner, foreign;
        size_t last;
        unsigned drew = 0;
        Layer *ly;

        if (pb && nb && !film_rect(self, frame, draw, (const int *)srcRect,
                                   (const int *)dstRect, dr)) {
            g_fsNothing++;
            g_filmDepth++;
            g_origDrawFilm(self, NULL, frame, draw, srcRect, dstRect, mode,
                           flag);
            g_filmDepth--;
            layers_frame();
            layers_drop_src(self, 0, 0, 0, 0);
            return;
        }
        if (!pb || !nb || nb > 64u * 1024u * 1024u ||
            !rect_geometry(draw, dr, &dbase, &dw, &dh, &drow) ||
            dw <= 0 || dh <= 0 || (size_t)dw * dh > MAX_DIFF_PX) {
            if (dw > 0 && dh > 0 && (size_t)dw * dh > MAX_DIFF_PX)
                g_fsBailTooBig++;
            else
                g_fsBailGeom++;
            g_filmDepth++;
            g_origDrawFilm(self, NULL, frame, draw, srcRect, dstRect, mode,
                           flag);
            g_filmDepth--;
            return;
        }
        dstride = dw + drow;
        last = (size_t)dbase + (size_t)(dh - 1) * dstride + dw;
        if (last > (size_t)nb || !region_rw(pb, nb)) {
            g_fsBailBounds++;
            g_filmDepth++;
            g_origDrawFilm(self, NULL, frame, draw, srcRect, dstRect, mode,
                           flag);
            g_filmDepth--;
            return;
        }

        g_filmDepth++;
        g_origDrawFilm(self, NULL, frame, draw, srcRect, dstRect, mode, flag);
        g_filmDepth--;

        if (g_fsCap < nb) {
            if (g_fsBits) VirtualFree(g_fsBits, 0, MEM_RELEASE);
            if (!g_fsPort)
                g_fsPort = (unsigned char *)VirtualAlloc(NULL, 0xC0,
                               MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_fsBits = (unsigned char *)VirtualAlloc(NULL, nb,
                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_fsCap = (g_fsPort && g_fsBits) ? nb : 0;
        }
        if (g_fsCap) {
            memcpy(g_fsPort, draw, 0xC0);
            *(unsigned char **)(g_fsPort + OFF_Port_bits8) = g_fsBits;

            for (yy = 0; yy < dh; yy++)
                k_opposite_row(g_fsBits + dbase + (size_t)yy * dstride,
                               pb + dbase + (size_t)yy * dstride, dw);
            g_filmDepth++;
            g_origDrawFilm(self, NULL, frame, g_fsPort, srcRect, dstRect,
                           mode, flag);
            g_filmDepth--;
        }

        owner = g_stageOwnerNow;
        if (g_stageFilmOwner >= 0) owner = g_stageFilmOwner;
        foreign = g_propsOff ? -1 : film_foreign_owner(self);
        if (foreign >= 0) owner = foreign;
        if (owner <= 0 && foreign < 0) {
            int bound = film_owner_of(self);
            if (bound > 0) {
                g_filmBoundHits++;
                owner = bound;
            }
        }
        if (owner <= 0 && foreign < 0) {
            int hasScene = (g_sceneOwner > 0 && g_sceneOwner < MAX_OWNERS &&
                            g_owners[g_sceneOwner].used);
            owner = scene_or_babyz(self);
            if (!hasScene) {
                int oi, seen = 0;
                g_orphanFilm++;
                for (oi = 0; oi < g_orphanSeen && oi < 32; oi++)
                    if (g_orphanWho[oi] == self) { seen = 1; break; }
                if (!seen && g_orphanSeen < 32) {
                    g_orphanWho[g_orphanSeen++] = self;
                    logf("[orphan] filmstrip %p drew %d,%d..%d,%d (%dx%d) with "
                         "no sprite around it and no paletted scene -- took the "
                         "Babyz palette.", self, dr[0], dr[1], dr[2], dr[3],
                         dw, dh);
                }
            }
        }
        if (owner < 0 || owner >= MAX_OWNERS) { g_fsBailOwner++; return; }
        if (owner > 0 && !g_owners[owner].used) { g_fsBailOwner++; return; }
        layers_frame();
        layers_drop_src(self, dbase, dw, dh, dstride);
        ly = layer_open(self, owner, dr[0], dr[1], dw, dh, dbase, dstride);
        if (!ly) return;
        g_fsLayers++;
        if (g_babyZBand >= 0 && g_fmCap < nb) {
            if (g_fmMask) VirtualFree(g_fmMask, 0, MEM_RELEASE);
            g_fmMask = (unsigned char *)VirtualAlloc(NULL, nb,
                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            g_fmCap = g_fmMask ? nb : 0;
        }
        for (yy = 0; yy < dh; yy++) {
            const unsigned char *was = g_filmSave + (size_t)yy * dw;
            const unsigned char *now = g_fsCap
                                           ? g_fsBits + dbase + (size_t)yy * dstride
                                           : pb + dbase + (size_t)yy * dstride;
            size_t off = (size_t)dbase + (size_t)yy * dstride;
            if (g_fsCap) {
                const unsigned char *copy = pb + off;
                unsigned c = k_film_row(ly->px + (size_t)yy * dw,
                                        ly->cov + (size_t)yy * dw, now, copy,
                                        dw);
                g_fsExactPx += c;
                ly->npx += c;
                drew += c;
                if (c && g_babyZBand >= 0 && g_fmCap &&
                    off < (size_t)g_fmCap) {
                    size_t room = (size_t)g_fmCap - off;
                    g_fmMarked += k_mark_row(g_fmMask + off, now, copy,
                                             room < (size_t)dw ? (int)room
                                                               : dw);
                }
                continue;
            }
            for (xx = 0; xx < dw; xx++) {
                if (now[xx] == was[xx]) continue;
                ly->px[(size_t)yy * dw + xx] = now[xx];
                ly->cov[(size_t)yy * dw + xx] = 1;
                ly->npx++;
                drew++;
                if (g_babyZBand >= 0 && g_fmCap &&
                    off + (size_t)xx < (size_t)g_fmCap) {
                    g_fmMask[off + xx] = 1;
                    g_fmMarked++;
                }
            }
        }
        spown_note(draw, dbase, dw, dh, dstride, ly->cov,
                   foreign >= 0 ? (owner > 0 ? owner : BGOWN_STOCK) : 0);
        if (drew > 0 && (int)drew >= dw * dh * 95 / 100 && g_boxDiag > 0) {
            g_boxDiag--;
            logf("[box] \"%s\" layer %d covers %u of %d px -- %d%% of its own "
                 "rect %d,%d %dx%d. A layer that fills its rect composites as "
                 "a rectangle.",
                 owner ? g_owners[owner].name : "(stock)",
                 (int)(ly - g_layers), drew, dw * dh,
                 (int)(drew * 100 / (unsigned)(dw * dh)),
                 dr[0], dr[1], dw, dh);
        }
        if (g_filmDiag > 0) {
            g_filmDiag--;
            logf("[film] \"%s\" -> layer %d z %d, %u px%s",
                 owner ? g_owners[owner].name : "(stock, no palette)",
                 (int)(ly - g_layers), ly->z, drew,
                 g_babyZBand >= 0 ? "  -- drawn during her render, so above her"
                                  : "");
        }
        return;
    }
}

typedef void *(__fastcall *HandleOutline_t)(void *self, void *edx, void *state,
                                            void *sprite, int stack,
                                            const void *rect, void *port);
static HandleOutline_t g_origHandleOutline = NULL;
static unsigned g_heldDrawn = 0, g_heldRenamed = 0;
static int g_heldNameDiag = 4;

static void *__fastcall hook_HandleOutlineDraw(void *self, void *edx,
                                               void *state, void *sprite,
                                               int stack, const void *rect,
                                               void *port)
{
    int was = g_stageOwnerNow, wasFilm = g_stageFilmOwner, owner = was;
    void *r;

    (void)edx;
    if (sprite && !g_renderDisabled) {
        __try {
            if (!sprite_draws_as_baby(sprite)) owner = toy_owner_for(sprite);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            owner = was;
        }
        g_heldDrawn++;
        if (owner != was) {
            g_heldRenamed++;
            if (g_heldNameDiag > 0) {
                g_heldNameDiag--;
                logf("[held] a sprite drawn by a baby's ball loop is owner %d "
                     "(%s), its own; the last stage draw's was owner %d (%s)",
                     owner,
                     owner > 0 && owner < MAX_OWNERS && g_owners[owner].used
                         ? g_owners[owner].name : "-",
                     was,
                     was > 0 && was < MAX_OWNERS && g_owners[was].used
                         ? g_owners[was].name : "-");
            }
        }
    }
    g_stageOwnerNow = owner;
    g_stageFilmOwner = -1;
    r = g_origHandleOutline(self, NULL, state, sprite, stack, rect, port);
    g_stageOwnerNow = was;
    g_stageFilmOwner = wasFilm;
    return r;
}

static int iris_find(void *self, const void *frame, const void *state, int eye)
{
    const unsigned char *site = (const unsigned char *)BZ(VA_DrawEyeball_iris);
    const unsigned char *linez;
    int iris;

    if (g_noIrisTex || !g_origSetBallTex || !self || !frame || !state) return 0;
    if (site[0] != 0xE8 ||
        *(const int *)(site + 1) != VA_XFillCircleEx - (VA_DrawEyeball_iris + 5)) {
        if (!g_irisTaken++)
            logf("[iris] the call that draws an iris goes somewhere else now "
                 "(PetzA's \"Textured irises\" does that) -- Brightz leaves "
                 "the iris to it");
        return 0;
    }
    linez = *(const unsigned char *const *)((const char *)self + OFF_XBallz_linez);
    if (!linez) return 0;
    iris = *(const int *)(linez + (eye == *(const int *)(linez + OFF_Linez_eye1)
                                       ? OFF_Linez_iris1 : OFF_Linez_iris0));
    if (iris < 0 || iris > BZ_MAX_BALL) return 0;
    g_irisBallz = self;
    g_irisState = state;
    g_irisPoints = (const char *)frame + OFF_BallFrameEx_points;
    g_irisBall = iris;
    return 1;
}

static void draw_eyeball(void *self, void *port, const void *frame,
                         const void *state, int a, const void *crb, int b,
                         const void *pt)
{
    g_irisArmed = iris_find(self, frame, state, a);
    __try {
        g_origDrawEyeball(self, NULL, port, frame, state, a, crb, b, pt);
    } __finally {
        g_irisArmed = 0;
    }
}

static void __fastcall hook_DrawEyeball(void *self, void *edx, void *port,
                                        const void *frame, const void *state,
                                        int a, const void *crb, int b,
                                        const void *pt)
{
    (void)edx;
    if (g_clothLive && self == g_clothBallz) {
        g_eyeDepth++;
        draw_eyeball(self, port, frame, state, a, crb, b, pt);
        g_eyeDepth--;
        return;
    }
    draw_eyeball(self, port, frame, state, a, crb, b, pt);
}

static void __fastcall hook_DrawPaintBallz(void *self, void *edx, void *port,
                                           int ball, const void *crb,
                                           const void *ballState,
                                           const void *points)
{
    int prev = g_paintBallBall;

    (void)edx;
    if (g_clothLive && self == g_clothBallz && ball >= 0) {
        g_paintBallBall = ball;
        g_paintBallDepth++;
        g_origDrawPaintBallz(self, NULL, port, ball, crb, ballState, points);
        g_paintBallDepth--;
        g_paintBallBall = prev;
        return;
    }
    g_origDrawPaintBallz(self, NULL, port, ball, crb, ballState, points);
}

static int g_primBracket = 0;

#define BZ_LINEBOX_GUARD 64
static int g_lineBoxLive = 0;
static int g_lineBox[4];
static int g_lbLine, g_lbEnds[4], g_lbW[2], g_lbFuzz, g_lbLineMissed;
static unsigned g_lbLines = 0, g_lbNoBox = 0, g_lbMissLines = 0;
static unsigned g_lbInPx = 0, g_lbMissPx = 0, g_lbMissFar = 0;
static unsigned __int64 g_lbBoxArea = 0, g_lbRectArea = 0;
static unsigned g_lbSeq = 0, g_lbBoxed = 0, g_lbOutside = 0;
static unsigned g_lbNextReport = 100000;
static int g_lbMissDiag = 20;
static int g_lineMaxWidth = 0;

static int line_box(const void *frame, const void *pt, const int *rec,
                    int ballA, int ballB, int box[4])
{
    int ok = 0;
    if (!frame || !pt || !rec || ballA < 0 || ballB < 0) return 0;
    if (g_lineMaxWidth == 0) {
        const int *mw = (const int *)BZ(VA_LineMaxWidth);
        g_lineMaxWidth = (region_readable(mw, 4) && *mw > 0) ? *mw : -1;
    }
    if (g_lineMaxWidth < 0) return 0;
    __try {
        const unsigned char *fr = (const unsigned char *)frame;
        const int *o = (const int *)pt;
        const short *pos = *(const short *const *)(fr + OFF_BallFrameEx_pos);
        const short *sz = (const short *)(fr + OFF_BallFrameEx_size);
        const int per = SIZEOF_BallFramePos / 2;
        int sA = sz[ballA], sB = sz[ballB];
        if (sA > 0 && sB > 0 && pos) {
            int xA = pos[ballA * per + 0] + o[0] - 1;
            int yA = pos[ballA * per + 1] + o[1] - 1;
            int xB = pos[ballB * per + 0] + o[0] - 1;
            int yB = pos[ballB * per + 1] + o[1] - 1;
            int wA = 2 * sA - 1, wB = 2 * sB - 1, w, fuzz, r;
            if (wA > g_lineMaxWidth) wA = g_lineMaxWidth;
            if (wB > g_lineMaxWidth) wB = g_lineMaxWidth;
            wA = wA * rec[OFF_LineRec_thickA / 4] / 100;
            wB = wB * rec[OFF_LineRec_thickB / 4] / 100;
            if (wA < 1) wA = 1;
            if (wB < 1) wB = 1;
            fuzz = rec[OFF_LineRec_fuzz / 4];
            if (fuzz < 0) fuzz = 0;
            if (fuzz > BZ_LINE_FUZZ_MAX) fuzz = BZ_LINE_FUZZ_MAX;
            w = wA > wB ? wA : wB;
            r = (w + 1) / 2 + fuzz + 2;
            box[0] = (xA < xB ? xA : xB) - r;
            box[1] = (yA < yB ? yA : yB) - r;
            box[2] = (xA > xB ? xA : xB) + r;
            box[3] = (yA > yB ? yA : yB) + r;
            g_lbEnds[0] = xA; g_lbEnds[1] = yA;
            g_lbEnds[2] = xB; g_lbEnds[3] = yB;
            g_lbW[0] = wA; g_lbW[1] = wB; g_lbFuzz = fuzz;
            ok = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
    }
    return ok;
}

static int line_box_dist(int x, int y)
{
    int dx = x < g_lineBox[0] ? g_lineBox[0] - x
           : x > g_lineBox[2] ? x - g_lineBox[2] : 0;
    int dy = y < g_lineBox[1] ? g_lineBox[1] - y
           : y > g_lineBox[3] ? y - g_lineBox[3] : 0;
    return dx > dy ? dx : dy;
}

static void line_box_arm(const ClothFill *f, const int *box, int line)
{
    int rx0, ry0, rx1, ry1, x0, y0, x1, y1;
    g_lineBoxLive = 0;
    if (!f->ok) return;
    g_lbLines++;
    g_lbLineMissed = 0;
    g_lbLine = line;
    if (!box) {
        g_lbNoBox++;
        return;
    }
    memcpy(g_lineBox, box, sizeof(g_lineBox));
    rx0 = f->left;  rx1 = f->left + f->w - 1;
    ry0 = f->bottom - f->h;  ry1 = f->bottom - 1;
    x0 = g_lineBox[0] > rx0 ? g_lineBox[0] : rx0;
    y0 = g_lineBox[1] > ry0 ? g_lineBox[1] : ry0;
    x1 = g_lineBox[2] < rx1 ? g_lineBox[2] : rx1;
    y1 = g_lineBox[3] < ry1 ? g_lineBox[3] : ry1;
    g_lbRectArea += (unsigned __int64)f->w * (unsigned)f->h;
    if (x1 >= x0 && y1 >= y0)
        g_lbBoxArea += (unsigned __int64)(x1 - x0 + 1) * (unsigned)(y1 - y0 + 1);
    g_lineBoxLive = 1;
}

static void line_box_report(const char *when);

static void line_box_disarm(void)
{
    g_lineBoxLive = 0;
    if (g_lbSeq >= g_lbNextReport) {
        g_lbNextReport += 500000;
        line_box_report("so far");
    }
}

static void line_box_report(const char *when)
{
    logf("[linebox] %s: %u line(s) bracketed by their own box, %u wholly "
         "outside her (nothing to bracket), %u over her whole rect -- %u with "
         "no box, the rest the 1-in-%d guard. The guard's lines changed %u px "
         "inside their box and MISSED %u px in %u line(s), %u of them more "
         "than 2 px out. A guarded line's box is %.1f%% of her rect.",
         when, g_lbBoxed, g_lbOutside, g_lbLines, g_lbNoBox,
         BZ_LINEBOX_GUARD, g_lbInPx, g_lbMissPx, g_lbMissLines, g_lbMissFar,
         g_lbRectArea ? 100.0 * (double)g_lbBoxArea / (double)g_lbRectArea
                      : 0.0);
}

static void prim_begin_rect(ClothFill *f, void *port, const int *rect)
{
    memset(f, 0, sizeof(*f));
    g_fillNoKey = 1;
    __try {
        cloth_fill_begin(f, port, NULL, rect);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        f->ok = 0;
    }
    g_fillNoKey = 0;
    g_primBracket = f->ok;
    if (!f->ok) g_primBeginFail++;
}

static void prim_begin(ClothFill *f, void *port)
{
    int rect[4];
    rect[0] = g_clothL; rect[1] = g_clothT;
    rect[2] = g_clothR; rect[3] = g_clothB;
    prim_begin_rect(f, port, rect);
}

static void line_bracket_begin(ClothFill *f, void *port, const void *frame,
                               const void *pt, const int *rec, int ballA,
                               int ballB, int line)
{
    int box[4], rect[4];
    int have = line_box(frame, pt, rec, ballA, ballB, box);
    int guard = (g_lbSeq++ % BZ_LINEBOX_GUARD) == 0;

    if (!have || guard) {
        prim_begin(f, port);
        line_box_arm(f, have ? box : NULL, line);
        return;
    }
    rect[0] = box[0];     rect[1] = box[1];
    rect[2] = box[2] + 1; rect[3] = box[3] + 1;
    if (rect[2] <= g_clothL || rect[0] >= g_clothR ||
        rect[3] <= g_clothT || rect[1] >= g_clothB) {
        memset(f, 0, sizeof(*f));
        g_primBracket = 0;
        g_lbOutside++;
        return;
    }
    prim_begin_rect(f, port, rect);
    g_lbBoxed++;
}

static void prim_end(const ClothFill *f, unsigned char cover, int ball,
                     const char *what, int which)
{
    g_primBracket = 0;
    if (!f->ok) return;
    __try {
        int i, j;
        unsigned char *p = f->bits + f->base;
        for (i = 0; i < f->h; i++) {
            int ry = f->bottom - 1 - i;
            int my = ry - g_clothT;
            const unsigned char *was = g_clothSave + (size_t)i * f->w;
            const unsigned char *cur = p + (size_t)i * (f->w + f->rowAdv);
            unsigned char *mask;
            if (my < 0 || my >= g_clothH) continue;
            mask = g_clothMask + (size_t)my * g_clothW;
            for (j = 0; j < f->w; j++) {
                int mx = f->left + j - g_clothL;
                unsigned char use = cover;
                if (cur[j] == was[j]) {
                    if (!g_noFastScan)
                        j = k_next_diff(cur, was, j + 1, f->w) - 1;
                    continue;
                }
                g_linePx++;
                g_peDrew++;
                if (g_lineBoxLive) {
                    int rx = f->left + j;
                    int d = line_box_dist(rx, ry);
                    if (!d) {
                        g_lbInPx++;
                    } else {
                        g_lbMissPx++;
                        if (d > 2) g_lbMissFar++;
                        if (!g_lbLineMissed) {
                            g_lbLineMissed = 1;
                            g_lbMissLines++;
                            if (g_lbMissDiag > 0) {
                                g_lbMissDiag--;
                                logf("[linebox] MISS line %d: it changed "
                                     "(%d,%d), %d px outside its box "
                                     "%d,%d..%d,%d; ends (%d,%d)-(%d,%d), "
                                     "widths %d/%d, fuzz %d",
                                     g_lbLine, rx, ry, d, g_lineBox[0],
                                     g_lineBox[1], g_lineBox[2], g_lineBox[3],
                                     g_lbEnds[0], g_lbEnds[1], g_lbEnds[2],
                                     g_lbEnds[3], g_lbW[0], g_lbW[1],
                                     g_lbFuzz);
                            }
                        }
                    }
                }
                if (mx < 0 || mx >= g_clothW) continue;
                g_peMarked++;
                if (mask[mx] != use) g_lineFixPx++;
                mask[mx] = use;
                if (g_gapLive)
                    g_gapPx[(size_t)my * g_clothW + mx] = (unsigned char)g_gapPrim;
                g_clothWho[(size_t)my * g_clothW + mx] =
                    (unsigned char)(ball >= 0 && ball < 254 ? ball + 1 : 255);
                g_ballVal[(size_t)my * g_clothW + mx] = cur[j];
                g_babyIdxEver[cur[j]] = 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_clothLive = 0;
        logf("!!! exception 0x%08X marking %s %d", GetExceptionCode(), what,
             which);
    }
}

static void prim_sentinel(const ClothFill *f, int bx0, int by0, int bx1, int by1)
{
    int i, j;
    if (!f->ok) return;
    g_primKeyCalls++;
    __try {
        unsigned char *p = f->bits + f->base;
        for (i = 0; i < f->h; i++) {
            int ry = f->bottom - 1 - i;
            unsigned char *cur = p + (size_t)i * (f->w + f->rowAdv);
            if (ry < by0 || ry > by1) continue;
            for (j = 0; j < f->w; j++) {
                int rx = f->left + j;
                if (rx < bx0 || rx > bx1) continue;
                cur[j] = BZ_TRANSPARENT_INDEX;
                g_primKeyErased++;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static void prim_sentinel_end(const ClothFill *f, unsigned char cover,
                              int onlyIfUnmarked, int ball,
                              int bx0, int by0, int bx1, int by1,
                              const char *what, int which)
{
    g_primBracket = 0;
    if (!f->ok) return;
    __try {
        int i, j;
        unsigned char *p = f->bits + f->base;
        for (i = 0; i < f->h; i++) {
            int ry = f->bottom - 1 - i;
            int my = ry - g_clothT;
            const unsigned char *was = g_clothSave + (size_t)i * f->w;
            unsigned char *cur = p + (size_t)i * (f->w + f->rowAdv);
            unsigned char *mask = (my >= 0 && my < g_clothH)
                ? g_clothMask + (size_t)my * g_clothW : NULL;
            int inRow = (ry >= by0 && ry <= by1);
            for (j = 0; j < f->w; j++) {
                int rx = f->left + j;
                int mx = rx - g_clothL;
                unsigned char use = cover;
                int keyed = inRow && rx >= bx0 && rx <= bx1;
                if (!keyed) {
                    if (cur[j] == was[j]) continue;
                } else if (cur[j] == BZ_TRANSPARENT_INDEX) {
                    cur[j] = was[j];
                    g_primKeyedPut++;
                    continue;
                } else if (cur[j] == was[j]) {
                    g_primKeyedPx++;
                    g_primKeyedIdx[cur[j]]++;
                }
                g_linePx++;
                g_primDrew++;
                if (!mask || mx < 0 || mx >= g_clothW) g_primOffMask++;
                if (!mask || mx < 0 || mx >= g_clothW) continue;
                if (onlyIfUnmarked && mask[mx] != BZ_COVER_NONE) continue;
                if (mask[mx] != use) g_lineFixPx++;
                mask[mx] = use;
                if (g_gapLive)
                    g_gapPx[(size_t)my * g_clothW + mx] = (unsigned char)g_gapPrim;
                g_primMarked++;
                g_clothWho[(size_t)my * g_clothW + mx] =
                    (unsigned char)(ball >= 0 && ball < 254 ? ball + 1 : 255);
                if (g_ballVal)
                    g_ballVal[(size_t)my * g_clothW + mx] = cur[j];
                g_babyIdxEver[cur[j]] = 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_clothLive = 0;
        logf("!!! exception 0x%08X marking sentinel %s %d", GetExceptionCode(),
             what, which);
    }
}

typedef void(__fastcall *DoDrawLine_t)(void *self, void *edx, void *port,
                                       const void *ballState, const void *frame,
                                       int line, const void *pt);
static DoDrawLine_t g_origDoDrawLine = NULL;
static int g_lineRecDiag = 6;
static int g_lineProbe = 12;

static void __fastcall hook_DoDrawLine(void *self, void *edx, void *port,
                                       const void *ballState, const void *frame,
                                       int line, const void *pt)
{
    const int *rec;
    int ballA, ballB, colour, inherit;
    unsigned char cover;
    ClothFill f;

    (void)edx;
    g_dolCalls++;
    order_note("linez line", line, 0);
    if (g_renderDisabled || g_linezOff || !g_clothLive || self != g_clothBallz ||
        !g_clothLinez || !g_clothMask || line < 0) {
        g_origDoDrawLine(self, NULL, port, ballState, frame, line, pt);
        return;
    }

    rec = NULL;
    __try {
        const char *r = (const char *)g_clothLinez + OFF_Linez_lineRecords +
                        (size_t)line * SIZEOF_LineRecord;
        if (region_rw((void *)r, SIZEOF_LineRecord)) rec = (const int *)r;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        rec = NULL;
    }
    if (!rec) {
        g_origDoDrawLine(self, NULL, port, ballState, frame, line, pt);
        return;
    }

    ballA = rec[OFF_LineRec_ballA / 4];
    ballB = rec[OFF_LineRec_ballB / 4];
    colour = rec[OFF_LineRec_colour / 4];
    g_gapPrim = outline_skips(ballA) && outline_skips(ballB);
    if (colour >= 0) {
        ClothFill ef;
        line_bracket_begin(&ef, port, frame, pt, rec, ballA, ballB, line);
        g_origDoDrawLine(self, NULL, port, ballState, frame, line, pt);
        prim_end(&ef, BZ_COVER_BODY, -1, "explicit-colour line", line);
        line_box_disarm();
        return;
    }
    inherit = (colour == BZ_LINE_INHERIT) ? ballA : ballB;

    if (g_lineRecDiag > 0) {
        g_lineRecDiag--;
        logf("[line] record %d: ballA=%d ballB=%d colour=%d -> inherits ball %d "
             "(cover A=%d B=%d, so this line is %d)", line, ballA, ballB, colour,
             inherit, cloth_mark_for_ball(ballA), cloth_mark_for_ball(ballB),
             cloth_mark_for_ball(inherit));
    }

    cover = cloth_mark_for_ball(inherit);
    g_dolPassed++;
    order_note("  ...bracketed", line, cover);
    (void)cover;
    line_bracket_begin(&f, port, frame, pt, rec, ballA, ballB, line);
    g_origDoDrawLine(self, NULL, port, ballState, frame, line, pt);
    prim_end(&f, cloth_mark_for_ball(inherit), -1, "line", line);
    line_box_disarm();
}

typedef void(__fastcall *DoDrawPolygon_t)(void *self, void *edx, void *port,
                                          const void *ballState,
                                          const void *frame, int poly,
                                          const void *pt);
static DoDrawPolygon_t g_origDoDrawPolygon = NULL;

static void __fastcall hook_DoDrawPolygon(void *self, void *edx, void *port,
                                          const void *ballState,
                                          const void *frame, int poly,
                                          const void *pt)
{
    const int *rec = NULL;
    int ball, colour;
    ClothFill f;

    (void)edx;
    if (g_renderDisabled || !g_clothLive || self != g_clothBallz ||
        !g_clothLinez || !g_clothMask || poly < 0) {
        g_origDoDrawPolygon(self, NULL, port, ballState, frame, poly, pt);
        return;
    }

    __try {
        const char *r = (const char *)g_clothLinez + OFF_Linez_polyRecords +
                        (size_t)poly * SIZEOF_PolyRecord;
        if (region_rw((void *)r, SIZEOF_PolyRecord)) rec = (const int *)r;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        rec = NULL;
    }
    if (!rec) {
        g_origDoDrawPolygon(self, NULL, port, ballState, frame, poly, pt);
        return;
    }

    colour = rec[OFF_PolyRec_colour / 4];
    order_note("linez polygon", poly, colour);
    if (colour < 0 && g_linezOff) {
        g_origDoDrawPolygon(self, NULL, port, ballState, frame, poly, pt);
        return;
    }

    ball = (colour >= 0) ? -1 : rec[OFF_PolyRec_ball0 / 4];
    g_gapPrim = outline_skips(rec[0]) && outline_skips(rec[1]) &&
                outline_skips(rec[2]) && outline_skips(rec[3]);
    prim_begin(&f, port);
    if (f.ok) {
        int px0 = f.left, py0 = f.bottom - f.h;
        int px1 = f.left + f.w - 1, py1 = f.bottom - 1;
        prim_sentinel(&f, px0, py0, px1, py1);
        g_origDoDrawPolygon(self, NULL, port, ballState, frame, poly, pt);
        prim_sentinel_end(&f,
                          (colour >= 0) ? BZ_COVER_BODY
                                        : cloth_mark_for_ball(ball),
                          0, ball, px0, py0, px1, py1, "polygon", poly);
    } else {
        g_primBracket = 0;
        g_origDoDrawPolygon(self, NULL, port, ballState, frame, poly, pt);
    }
}

static void __fastcall hook_XDrawLine(void *self, void *edx, const void *a,
                                      const void *b, int colour)
{
    ClothFill f;
    int ball;

    (void)edx;
    g_xdlCalls++;
    if (g_primBracket) g_xdlBracketSet++;
    if (g_renderDisabled || g_linezOff || !g_clothLive || g_primBracket ||
        !g_clothMask || !self) {
        g_xdlGated++;
        g_origXDrawLine(self, NULL, a, b, colour);
        return;
    }

    if (g_lineProbe > 0 && region_rw((void *)a, 8) && region_rw((void *)b, 8)) {
        const int *pa = (const int *)a, *pb = (const int *)b;
        g_lineProbe--;
        logf("[probe] XDrawLine colour=%d  a=(%d,%d) b=(%d,%d)  her rect is "
             "l=%d t=%d r=%d b=%d  ball=%d",
             colour, pa[0], pa[1], pb[0], pb[1],
             g_clothL, g_clothT, g_clothR, g_clothB, g_clothBall);
    }
    order_note("port line", colour, g_clothBall);
    ball = g_clothBall;
    g_gapPrim = outline_skips(ball);
    prim_begin(&f, self);

    {
        int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0, haveBox = 0;
        if (region_rw((void *)a, 8) && region_rw((void *)b, 8)) {
            const int *pa = (const int *)a, *pb = (const int *)b;
            int rx0 = f.left, ry0 = f.bottom - f.h;
            int rx1 = f.left + f.w - 1, ry1 = f.bottom - 1;
            bx0 = (pa[0] < pb[0] ? pa[0] : pb[0]) - 1;
            bx1 = (pa[0] > pb[0] ? pa[0] : pb[0]) + 1;
            by0 = (pa[1] < pb[1] ? pa[1] : pb[1]) - 1;
            by1 = (pa[1] > pb[1] ? pa[1] : pb[1]) + 1;
            if (bx0 < rx0) bx0 = rx0;
            if (by0 < ry0) by0 = ry0;
            if (bx1 > rx1) bx1 = rx1;
            if (by1 > ry1) by1 = ry1;
            haveBox = (bx1 >= bx0 && by1 >= by0);
        }
        if (!f.ok) g_xdlNoBracket++;
        else if (!haveBox) g_xdlNoBox++;
        else g_xdlSentinel++;
        if (haveBox) {
            prim_sentinel(&f, bx0, by0, bx1, by1);
            g_origXDrawLine(self, NULL, a, b, colour);
            prim_sentinel_end(&f, BZ_COVER_BODY, 0, -1,
                              bx0, by0, bx1, by1, "port line", -1);
        } else {
            g_origXDrawLine(self, NULL, a, b, colour);
            prim_end(&f, ball >= 0 ? cloth_mark_for_ball(ball) : BZ_COVER_BODY,
                     ball, "port line", -1);
        }
    }
}

static int attributed_fill(void *self, void *crb, int ball, int isPaint,
                           const int *preRect)
{
    ClothFill f;
    unsigned char cloth = 0;
    int result;

    f.ok = 0;
    f.twoPass = 0;
    __try {
        cloth = (g_layerCover >= 0) ? (unsigned char)g_layerCover
                                    : cloth_mark_for_ball(ball);
        cloth_fill_begin(&f, self, crb,
                         (const int *)((char *)crb + OFF_CRB_rect));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        f.ok = 0;
        g_clothLive = 0;
        logf("!!! exception 0x%08X attributing ball %d -- clothes will follow "
             "the baby's palette for the rest of this render",
             GetExceptionCode(), ball);
    }

    result = g_origXFillCircle(self, NULL, crb);

    if (isPaint && preRect && region_rw(crb, OFF_CRB_rect + 16)) {
        int post[4];
        memcpy(post, (char *)crb + OFF_CRB_rect, sizeof(post));
        if (memcmp(post, preRect, sizeof(post)) != 0) {
            g_pbRectMoved++;
            if (g_pbRectDiag > 0) {
                g_pbRectDiag--;
                logf("[paint] ball %d: rect BEFORE the fill %d,%d..%d,%d -- "
                     "AFTER %d,%d..%d,%d", ball, preRect[0], preRect[1],
                     preRect[2], preRect[3], post[0], post[1], post[2],
                     post[3]);
            }
        }
    }

    if (f.ok && f.twoPass) {
        __try {
            cloth_pass_harvest(&f);
            memcpy(crb, g_crbSnap, BZ_CRB_SNAP);
            result = g_origXFillCircle(self, NULL, crb);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            f.ok = 0;
            g_clothLive = 0;
            logf("!!! exception 0x%08X in the second pass of ball %d -- "
                 "clothes will follow the baby's palette for the rest of this "
                 "render", GetExceptionCode(), ball);
        }
    }

    if (f.ok) {
        __try {
            cloth_fill_end(&f, cloth, ball);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_clothLive = 0;
            logf("!!! exception 0x%08X marking ball %d -- clothes will follow "
                 "the baby's palette for the rest of this render",
                 GetExceptionCode(), ball);
        }
    }
    return result;
}

typedef struct {
    const unsigned char *g;
    const unsigned char *rec;
    int layer;
} BzLayer;
#define BZ_MAX_LAYERS 64

static int layers_for_ball(const unsigned char *linez, int ball, BzLayer *out)
{
    const unsigned char *clothing, *flat;
    int nFlat, i, n = 0;

    clothing = *(const unsigned char *const *)(linez + OFF_Linez_clothing);
    if (!clothing || !region_rw(clothing, OFF_Clothing_addCount + 4)) return 0;
    nFlat = *(const int *)(clothing + OFF_Clothing_flatCount);
    flat = *(const unsigned char *const *)(clothing + OFF_Clothing_flat);
    if (nFlat < 1 || nFlat > BZ_MAX_LAYERS || !flat ||
        !region_rw(flat, (size_t)nFlat * SIZEOF_FlatClothingInfo))
        return 0;

    for (i = 0; i < nFlat; i++) {
        const unsigned char *g = flat + (size_t)i * SIZEOF_FlatClothingInfo;
        const unsigned char *list;
        int cnt, k, layer, j;

        if (!*(const int *)(g + OFF_Flat_worn)) continue;
        cnt = *(const int *)(g + OFF_Flat_coverCount);
        if ((unsigned)(cnt - 1) > 0x284u) continue;
        if (*(const int *)(g + OFF_Flat_recCount) < cnt) continue;
        list = *(const unsigned char *const *)(g + OFF_Flat_cover);
        if (!list || !region_rw(list, (size_t)cnt * SIZEOF_CoverRec)) continue;
        for (k = 0; k < cnt; k++)
            if (*(const int *)(list + (size_t)k * SIZEOF_CoverRec +
                               OFF_CoverRec_ball) == ball)
                break;
        if (k == cnt) continue;

        layer = *(const int *)(g + OFF_Flat_layer);
        j = n;
        while (j > 0 && out[j - 1].layer > layer) {
            out[j] = out[j - 1];
            j--;
        }
        out[j].g = g;
        out[j].rec = list + (size_t)k * SIZEOF_CoverRec;
        out[j].layer = layer;
        n++;
    }
    return n;
}

static int top_matches_stock(const unsigned char *linez, int ball,
                             const BzLayer *top)
{
    const unsigned char *g = top->g, *list;
    int cnt, k, cur;

    cnt = *(const int *)(g + OFF_Flat_recCount);
    list = *(const unsigned char *const *)(g + OFF_Flat_recs);
    if ((unsigned)(cnt - 1) > 0x284u || !list ||
        !region_rw(list, (size_t)cnt * SIZEOF_CoverRec))
        return 0;
    cur = *(const int *)(linez + OFF_Linez_ballTexIdx + (size_t)ball * 0x14);
    for (k = 0; k < cnt; k++) {
        const unsigned char *r = list + (size_t)k * SIZEOF_CoverRec;
        int t;
        if (*(const int *)(r + OFF_CoverRec_ball) != ball) continue;
        t = *(const int *)(r + OFF_CoverRec_tex);
        if (t >= 0 && t + *(const int *)(g + OFF_Flat_layer) == cur) return 1;
    }
    return 0;
}

static int layer_colour(int colour, int shade, int isEye)
{
    if (!isEye && (unsigned)(colour - 0xA) <= 0xDBu) {
        int base = colour - colour % 10;
        int v = colour + shade;
        if (base > v) return base;
        return (base + 9 > v) ? v : base + 9;
    }
    return colour;
}

static unsigned char layer_cover_for(const unsigned char *g)
{
    unsigned char o = held_owner_byte((const char *)g);
    int slot = o ? o - 1 : 0;

    if ((int)BZ_COVER_CLOTH + slot >= (int)BZ_COVER_NOTHERS)
        return (unsigned char)BZ_COVER_CLOTH;
    return (unsigned char)(BZ_COVER_CLOTH + slot);
}

typedef unsigned char(__fastcall *VerifyLoad_t)(void *tex, void *edx);
typedef unsigned char(__cdecl *SetTexRemap_t)(void *crb, void *tex);

static int layered_fill(void *port, void *crb, int ball, int *result)
{
    BzLayer lay[BZ_MAX_LAYERS];
    unsigned char layerBlock[BZ_CRB_SNAP], fillBlock[BZ_CRB_SNAP];
    const unsigned char *ballz = (const unsigned char *)g_clothBallz;
    const unsigned char *linez;
    void *tex, *probe;
    int n, i, isEye, shade;
    SetTexRemap_t setTex = (SetTexRemap_t)BZ(VA_XTexture_SetTextureOffsetAndRemap);
    VerifyLoad_t verify = (VerifyLoad_t)BZ(VA_XTexture_VerifyActualLoad);

    if (!ballz || !crb || ball < 0 || ball > 0x284) return 0;
    if (cloth_mark_for_ball(ball) == BZ_COVER_BODY) return 0;
    if (!region_rw(crb, BZ_CRB_SNAP)) return 0;
    tex = *(void **)((char *)crb + OFF_CRB_texture);
    if (!tex) return 0;
    {
        void *lz = NULL;
        if (ballz_linez((void *)ballz, &lz) <= ball || !lz) return 0;
        linez = (const unsigned char *)lz;
    }
    if (!region_rw(linez + OFF_Linez_clothing, 4) ||
        !region_rw(linez + OFF_Linez_eyeA, 8) ||
        !region_rw(linez + OFF_Linez_texList, 8) ||
        !region_rw(linez + OFF_Linez_ballTexIdx + (size_t)ball * 0x14, 0x14) ||
        !region_rw(linez + OFF_Linez_ballTexOffset + (size_t)ball * 4, 4) ||
        !region_rw(ballz + OFF_XBallz_ballShade + (size_t)ball * 4, 4))
        return 0;

    if (!region_rw((char *)tex + 0x134, 4)) return 0;
    if (!verify(tex, NULL)) return 0;
    probe = *(void **)((char *)tex + 0x134);
    if (!probe || !region_rw(probe, 0x185) ||
        !*((const unsigned char *)probe + 0x184))
        return 0;

    n = layers_for_ball(linez, ball, lay);
    if (n < 2) return 0;
    if (!top_matches_stock(linez, ball, &lay[n - 1])) return 0;

    isEye = (ball == *(const int *)(linez + OFF_Linez_eyeA) ||
             ball == *(const int *)(linez + OFF_Linez_eyeB));
    shade = *(const int *)(ballz + OFF_XBallz_ballShade + (size_t)ball * 4);

    for (i = 0; i < n; i++) {
        const unsigned char *e = lay[i].rec;
        void *t = NULL;
        int texIdx, fillResult, paintCount;
        unsigned char cover = layer_cover_for(lay[i].g);

        memcpy(layerBlock, crb, BZ_CRB_SNAP);
        *(int *)(layerBlock + OFF_CRB_colour) =
            layer_colour(*(const int *)(e + OFF_CoverRec_colour), shade, isEye);
        *(int *)(layerBlock + 0x08) = *(const int *)(e + OFF_CoverRec_p8);
        *(int *)(layerBlock + 0x0C) =
            *(const int *)(linez + OFF_Linez_ballTexOffset + (size_t)ball * 4) +
            *(const int *)(e + OFF_CoverRec_p10);
        *(int *)(layerBlock + OFF_CRB_fillMode) =
            *(const int *)(e + OFF_CoverRec_mode);
        *(int *)(layerBlock + 0x3C) = 0;

        texIdx = *(const int *)(e + OFF_CoverRec_tex);
        if (texIdx >= 0 && *(const int *)(linez + OFF_Linez_texCount) > texIdx) {
            void *const *list =
                *(void *const *const *)(linez + OFF_Linez_texList);
            if (list && region_rw(list + texIdx, 4)) t = list[texIdx];
        }
        setTex(layerBlock, t);
        memcpy(fillBlock, layerBlock, BZ_CRB_SNAP);

        g_layerCover = cover;
        fillResult = attributed_fill(port, fillBlock, ball, 0, NULL);

        paintCount = *(const int *)(e + OFF_CoverRec_paintCount);
        if ((fillResult & 0xFF) && (unsigned)(paintCount - 1) <= 0xFFFu &&
            *(const void *const *)(e + OFF_CoverRec_paint) &&
            region_rw(e + OFF_CoverRec_paint, 12)) {
            unsigned char *slot = (unsigned char *)linez +
                                  OFF_Linez_ballPaint + (size_t)ball * 0x14;
            unsigned char saved[12];

            memcpy(saved, slot, 12);
            memcpy(slot, e + OFF_CoverRec_paint, 12);
            hook_DrawPaintBallz(g_clothBallz, NULL, port, ball, layerBlock,
                                g_clothState, g_clothPoints);
            memcpy(slot, saved, 12);
        }
        g_layerCover = -1;
    }

    setTex(crb, *(void **)((char *)crb + OFF_CRB_texture));
    *result = attributed_fill(port, crb, ball, 0, NULL);
    g_layeredFills++;
    if (g_layerDiag > 0) {
        g_layerDiag--;
        logf("[layers] ball %d drawn as %d layers (garment owners %d..%d, "
             "isEye=%d, shade=%d)", ball, n,
             (int)held_owner_byte((const char *)lay[0].g) - 1,
             (int)held_owner_byte((const char *)lay[n - 1].g) - 1,
             isEye, shade);
    }
    return 1;
}

static int layered_fill_guarded(void *port, void *crb, int ball, int *result)
{
    int handled = 0;

    __try {
        handled = layered_fill(port, crb, ball, result);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_layerCover = -1;
        g_paintBallDepth = 0;
        g_layersOn = 0;
        handled = 0;
        logf("!!! exception 0x%08X drawing a ball's layers -- layered clothing "
             "is OFF for the rest of this run; garments draw as the engine "
             "draws them", GetExceptionCode());
    }
    return handled;
}

static int fill_circle(void *self, void *crb)
{
    int ball;
    int isPaint = 0, preRect[4];

    g_ballFillCount++;
    order_note("ball fill", g_clothBall, g_curFillMode);

    if (g_renderDisabled || !g_clothLive || g_clothBall < 0 || !self || !crb) {
        g_fillDeclined++;
        if (g_clothLive) g_fillDeclinedLive++;
        if (g_clothLive && g_clothBall < 0) {
            g_fillDeclinedNoBall++;
            if (crb && region_rw(crb, OFF_CRB_fillMode + 4) &&
                g_fillDeclineDiag > 0) {
                int md = *(const int *)((const char *)crb + OFF_CRB_fillMode);
                g_fillDeclineDiag--;
                logf("[decline] a circle fill inside her render with NO current "
                     "ball -- fillMode %d. This is the shape HandleOutlineDraw "
                     "has, and nothing marks it.", md);
            }
        }
        return g_origXFillCircle(self, NULL, crb);
    }

    if (crb != g_clothCrb) {
        if (g_eyeDepth > 0) {
            ball = g_clothBall;
            g_eyeFills++;
        } else if (g_paintBallDepth <= 0 || g_paintBallBall < 0) {
            if (g_refDiag > 0 && g_clothLive && g_clothMask &&
                region_rw(crb, OFF_CRB_rect + 16)) {
                ClothFill rf;
                int i, j, res;
                memset(&rf, 0, sizeof(rf));
                g_fillNoKey = 1;
                __try {
                    cloth_fill_begin(&rf, self, crb,
                                     (const int *)((char *)crb + OFF_CRB_rect));
                } __except (EXCEPTION_EXECUTE_HANDLER) {
                    rf.ok = 0;
                }
                g_fillNoKey = 0;
                res = g_origXFillCircle(self, NULL, crb);
                if (rf.ok) {
                    __try {
                        unsigned char *p = rf.bits + rf.base;
                        for (i = 0; i < rf.h; i++) {
                            const unsigned char *was =
                                g_clothSave + (size_t)i * rf.w;
                            const unsigned char *cur =
                                p + (size_t)i * (rf.w + rf.rowAdv);
                            for (j = 0; j < rf.w; j++)
                                if (cur[j] != was[j]) {
                                    g_refPx++;
                                    g_refIdx[cur[j]]++;
                                }
                        }
                    } __except (EXCEPTION_EXECUTE_HANDLER) {
                        g_refDiag = 0;
                    }
                }
                return res;
            }
            return g_origXFillCircle(self, NULL, crb);
        } else {
            ball = g_paintBallBall;
            isPaint = 1;
            g_pbFills++;
            preRect[0] = preRect[1] = preRect[2] = preRect[3] = 0;
            if (region_rw(crb, OFF_CRB_rect + 16))
                memcpy(preRect, (char *)crb + OFF_CRB_rect, sizeof(preRect));
        }
    } else {
        int layered = 0;
        ball = g_clothBall;
        if (g_layersOn && layered_fill_guarded(self, crb, ball, &layered))
            return layered;
    }

    return attributed_fill(self, crb, ball, isPaint, preRect);
}

static int iris_fill(void *self, void *crb)
{
    unsigned char *c = (unsigned char *)crb;
    void *tex = *(void **)(c + OFF_CRB_texture);
    int off = *(int *)(c + OFF_CRB_texOffset);
    unsigned char transparent = c[OFF_CRB_transparent];
    void *rotation = *(void **)(c + OFF_CRB_rotation);
    unsigned char **shl = (unsigned char **)BZ(VA_g_ShlGlobals);
    int r;

    g_irisFills++;
    __try {
        g_origSetBallTex(g_irisBallz, NULL, crb, g_irisState, g_irisPoints,
                         g_irisBall);
        if (*shl && (*shl)[OFF_ShlGlobals_noTextures])
            *(void **)(c + OFF_CRB_texture) = NULL;
        if (*(void **)(c + OFF_CRB_texture)) {
            g_irisTextured++;
            if (g_irisDiag > 0) {
                const char *nm = *(const char **)(c + OFF_CRB_texture) +
                                 OFF_XTexture_name;
                g_irisDiag--;
                logf("[iris] ball %d is drawn in its texture \"%s\", colour "
                     "%d, offset %d", g_irisBall,
                     region_rw((void *)nm, 0x104) && str_bounded(nm, 0x104)
                         ? nm : "(no name)",
                     *(int *)(c + OFF_CRB_colour),
                     *(int *)(c + OFF_CRB_texOffset));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_noIrisTex = 1;
        *(void **)(c + OFF_CRB_texture) = tex;
        *(int *)(c + OFF_CRB_texOffset) = off;
        c[OFF_CRB_transparent] = transparent;
        *(void **)(c + OFF_CRB_rotation) = rotation;
        logf("!!! exception 0x%08X asking for the texture of iris ball %d -- "
             "irises are drawn flat for the rest of this run, as the game "
             "draws them", GetExceptionCode(), g_irisBall);
    }

    r = fill_circle(self, crb);

    *(void **)(c + OFF_CRB_texture) = tex;
    *(int *)(c + OFF_CRB_texOffset) = off;
    c[OFF_CRB_transparent] = transparent;
    *(void **)(c + OFF_CRB_rotation) = rotation;
    return r;
}

static int __fastcall hook_XFillCircleEx(void *self, void *edx, void *crb)
{
    (void)edx;
    if (g_irisArmed && crb) {
        g_irisArmed = 0;
        return iris_fill(self, crb);
    }
    return fill_circle(self, crb);
}

static void ballz_frame_inner(void *self, void *port, const int *rect,
                              void *state)
{
    volatile int mark;
    unsigned fillsBefore;
    int nested;

    if (g_renderDisabled) {
        g_origBallzFrame(self, NULL, port, rect, state);
        return;
    }

    g_bodyCalledOrig = 0;
    g_renderFills = g_ballFillCount;
    mark = g_scratchDepth;
    nested = (g_stageDepth > 0);
    fillsBefore = g_ballFillCount;
    __try {
        ballzframe_body(self, port, rect, state);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_renderDisabled = 1;
        logf("stage reached: %d (1=guarded 2=scratchport 3=seeded 4=render "
             "5=composite 6=claim)", g_ballzStage);
        logf("!!! exception 0x%08X in the ballz hook -- per-baby rendering "
             "disabled for the rest of this session.", GetExceptionCode());
    }
    bzt_relabel(BZT_BALLZFRAME);
    while (g_scratchDepth > (int)mark) scratch_pop();
    if (!g_bodyCalledOrig)
        g_origBallzFrame(self, NULL, port, rect, state);
    if (nested) g_nestedBallFills += g_ballFillCount - fillsBefore;
}

static void __fastcall hook_DisplayBallzFrame(void *self, void *edx, void *port,
                                              const int *rect, void *state)
{
    unsigned char prevH = g_outlineHNow, prevV = g_outlineVNow;

    (void)edx;

    g_outlineHNow = g_outlineVNow = 0;
    if (state && region_rw(state, OFF_BallState_outlineV + 1)) {
        g_outlineHNow = *((const unsigned char *)state + OFF_BallState_outlineH);
        g_outlineVNow = *((const unsigned char *)state + OFF_BallState_outlineV);
    }

    ballz_frame_inner(self, port, rect, state);

    if (!g_noOutlineScope) { g_outlineHNow = prevH; g_outlineVNow = prevV; }
}

static void __fastcall hook_BabySprite_Draw(void *self, void *edx, int *r1,
                                            int *r2, void *port, int mode)
{
    (void)edx;

    if (g_renderDisabled) {
        g_origBabyDraw(self, NULL, r1, r2, port, mode);
        return;
    }

    g_bodyCalledOrig = 0;
    __try {
        babydraw_body(self, r1, r2, port, mode);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_renderDisabled = 1;
        logf("!!! exception 0x%08X in the BabySprite::Draw hook -- per-baby "
             "rendering disabled for the rest of this session. The game "
             "continues with the stock palette.", GetExceptionCode());
    }
    if (!g_bodyCalledOrig)
        g_origBabyDraw(self, NULL, r1, r2, port, mode);
}

static int g_propsOff = 0;
static int g_showProps = 0;
static int g_showClaim = 0;

static int g_exactToysOff = 0;
static int g_sceneDiagLeft = 8;
static int g_toyDiagLeft = 16;

#define MAX_PROP_BARE 64
static char g_propBare[MAX_PROP_BARE][MAX_PATH];
static int g_propBareCount = 0;

static int prop_known_bare(const char *key)
{
    int i;
    for (i = 0; i < g_propBareCount; i++)
        if (_stricmp(g_propBare[i], key) == 0) return 1;
    return 0;
}

static void prop_note_bare(const char *key)
{
    if (g_propBareCount >= MAX_PROP_BARE) return;
    _snprintf(g_propBare[g_propBareCount], MAX_PATH - 1, "%s", key);
    g_propBare[g_propBareCount][MAX_PATH - 1] = 0;
    g_propBareCount++;
}

static int ends_with_ci(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && _stricmp(s + n - m, suffix) == 0;
}

static const char *path_basename(const char *p)
{
    const char *base = p, *q;
    for (q = p; *q; q++)
        if (*q == '\\' || *q == '/') base = q + 1;
    return base;
}

static int prop_read_palette(const char *dllPath, unsigned char *table)
{
    const char *base = path_basename(dllPath);
    char path[MAX_PATH];
    HMODULE mod;
    int named = ends_with_ci(base, ".toy") && base - dllPath == 15 &&
                _strnicmp(dllPath, "\\Resource\\Toyz\\", 15) == 0;
    int ok;

    mod = GetModuleHandleA(base);
    if (mod) return read_module_palette(mod, base, table, 1) ||
                    (named && toy_named_palette(base, mod, table));

    _snprintf(path, sizeof(path) - 1, "%s%s", g_gameDir, dllPath);
    path[sizeof(path) - 1] = 0;
    mod = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!mod) return 0;
    ok = read_module_palette(mod, path, table, 1) ||
         (named && toy_named_palette(base, mod, table));
    FreeLibrary(mod);
    return ok;
}

static int owner_recoloured(const Owner *o)
{
    int i, n = 0;
    for (i = 0; i < 256; i++) if (o->recolour[i]) n++;
    return n;
}

static void flatten_owner(Owner *o, int r, int g, int b)
{
    int i;
    for (i = 0; i < 256; i++) {
        o->day32[i] = ((unsigned)r << 16) | ((unsigned)g << 8) | (unsigned)b;
        o->recolour[i] = (unsigned char)(i != BZ_TRANSPARENT_INDEX);
    }
    owner_show(o);
}

static int claim_prop_owner(void *sprite, const char *key, int kind,
                            const unsigned char *table)
{
    int i, pick = -1;
    unsigned oldest = 0xFFFFFFFFu;

    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used && g_owners[i].kind == kind &&
            (kind == OWNER_SCENE ? (g_owners[i].sprite == NULL)
                                 : (g_owners[i].sprite == sprite))) {
            pick = i;
            break;
        }
    if (pick < 0)
        for (i = 1; i < MAX_OWNERS; i++)
            if (!g_owners[i].used) { pick = i; break; }
    if (pick < 0) {
        for (i = 1; i < MAX_OWNERS; i++)
            if (g_owners[i].used && g_owners[i].kind == OWNER_TOY &&
                g_owners[i].lastUsed < oldest) {
                oldest = g_owners[i].lastUsed;
                pick = i;
            }
        if (pick < 0) {
            logf("[%s] all %d owner slots are held by babies and garments -- "
                 "\"%s\" gets no palette of its own",
                 kind == OWNER_SCENE ? "playscene" : "toy", MAX_OWNERS - 1,
                 key);
            return 0;
        }
    }

    retire_capture(pick);
    if (pick > 0 && pick < MAX_OWNERS) {
        g_ownerOutlineH[pick] = 0;
        g_ownerOutlineV[pick] = 0;
    }
    g_owners[pick].used = 1;
    g_owners[pick].kind = kind;
    g_owners[pick].sprite = (kind == OWNER_SCENE) ? NULL : sprite;
    g_owners[pick].ballz = NULL;
    g_owners[pick].drawsBallz = -1;
    memset(g_owners[pick].drawsIdx, 0, sizeof(g_owners[pick].drawsIdx));
    g_owners[pick].lastUsed = (kind == OWNER_SCENE) ? 0xFFFFFFFFu
                                                    : ++g_ownerClock;
    _snprintf(g_owners[pick].garment, sizeof(g_owners[pick].garment) - 1,
              "%s", key);
    g_owners[pick].garment[sizeof(g_owners[pick].garment) - 1] = 0;
    _snprintf(g_owners[pick].name, sizeof(g_owners[pick].name) - 1,
              "%s", path_basename(key));
    g_owners[pick].name[sizeof(g_owners[pick].name) - 1] = 0;
    memcpy(g_owners[pick].palette, table, 0x400);
    build_owner_luts(&g_owners[pick], table);
    if (g_showProps) {
        if (kind == OWNER_SCENE) flatten_owner(&g_owners[pick], 0, 255, 255);
        else                     flatten_owner(&g_owners[pick], 255, 0, 255);
    }
    return pick;
}

#define BZ_BABYZ_PALETTE_KEY ((void *)0x00000001)
static int g_babyzOwner = 0;
static int g_babyzOwnerSaid = 0;

static int babyz_owner(void)
{
    unsigned char stock[0x400];
    const unsigned char *c = (const unsigned char *)BZ(VA_bmiColors);

    if (g_babyzOwner > 0 && g_babyzOwner < MAX_OWNERS &&
        g_owners[g_babyzOwner].used &&
        g_owners[g_babyzOwner].sprite == BZ_BABYZ_PALETTE_KEY) {
        g_owners[g_babyzOwner].lastUsed = ++g_ownerClock;
        return g_babyzOwner;
    }
    if (!region_readable((void *)c, 0x400)) return 0;
    memcpy(stock, c, 0x400);
    g_babyzOwner = claim_prop_owner(BZ_BABYZ_PALETTE_KEY, "Babyz palette",
                                    OWNER_TOY, stock);
    if (g_babyzOwner > 0) {
        g_owners[g_babyzOwner].drawsBallz = 0;
        if (!g_babyzOwnerSaid) {
            g_babyzOwnerSaid = 1;
            logf("[palette] the Babyz palette is owner %d now -- every sprite "
                 "with no palette of its own resolves through it, gets a "
                 "layer like anything else, and can be recoloured in one "
                 "place.", g_babyzOwner);
        }
    }
    return g_babyzOwner;
}

static int claim_stock_owner(void *sprite, const char *dll)
{
    unsigned char stock[0x400];
    const unsigned char *c = (const unsigned char *)BZ(VA_bmiColors);

    if (!region_readable((void *)c, 0x400)) return 0;
    memcpy(stock, c, 0x400);
    return claim_prop_owner(sprite, dll, OWNER_TOY, stock);
}

#define MAX_SEENFILE 64
static char g_seenFile[MAX_SEENFILE][64];
static int g_seenFileN = 0;

static int file_first_time(const char *base)
{
    int i;
    if (!base || !base[0]) return 0;
    for (i = 0; i < g_seenFileN; i++)
        if (_stricmp(g_seenFile[i], base) == 0) return 0;
    if (g_seenFileN >= MAX_SEENFILE) return 0;
    _snprintf(g_seenFile[g_seenFileN], sizeof(g_seenFile[0]) - 1, "%s", base);
    g_seenFile[g_seenFileN][sizeof(g_seenFile[0]) - 1] = 0;
    g_seenFileN++;
    return 1;
}

static int owner_for_file(const char *key)
{
    int i;
    const char *base;
    if (!key || !key[0]) return 0;
    base = path_basename(key);
    for (i = 1; i < MAX_OWNERS; i++) {
        if (!g_owners[i].used || g_owners[i].kind == OWNER_BABY) continue;
        if (!g_owners[i].garment[0]) continue;
        if (_stricmp(g_owners[i].garment, key) != 0 &&
            _stricmp(path_basename(g_owners[i].garment), base) != 0)
            continue;
        if (g_owners[i].kind != OWNER_SCENE)
            g_owners[i].lastUsed = ++g_ownerClock;
        return i;
    }
    return 0;
}

static int g_sceneArtDiag = 0;
static int g_traceModules = 0;

static int obj_module_file(void *obj, char *out, unsigned cap)
{
    MEMORY_BASIC_INFORMATION mbi;
    int ok, td;
    __int64 t0;
    if (!obj || !region_readable(obj, sizeof(void *))) return 0;
    td = bzt_enter(BZT_MEMCHECK, 0);
    t0 = g_bztLast;
    ok = VirtualQuery(*(void **)obj, &mbi, sizeof(mbi)) && mbi.AllocationBase &&
         GetModuleFileNameA((HMODULE)mbi.AllocationBase, out, cap) > 0;
    if (td >= 0) {
        bzt_leave(td);
        bzt_site("obj_module_file (VirtualQuery + GetModuleFileName)",
                 __LINE__, 1, 1, g_bztLast - t0);
    }
    return ok;
}

static int scene_or_babyz(void *obj)
{
    if (g_sceneOwner > 0 && g_sceneOwner < MAX_OWNERS &&
        g_owners[g_sceneOwner].used && g_owners[g_sceneOwner].garment[0]) {
        char mod[MAX_PATH];
        int haveMod = obj_module_file(obj, mod, sizeof(mod));
        int fromEnv = haveMod &&
            _stricmp(path_basename(mod),
                     path_basename(g_owners[g_sceneOwner].garment)) == 0;
        if (g_traceModules && g_sceneArtDiag > 0) {
            g_sceneArtDiag--;
            logf("[trace] no-name art from module \"%s\" vs this .env \"%s\" "
                 "-> %s", haveMod ? path_basename(mod) : "(unresolved)",
                 path_basename(g_owners[g_sceneOwner].garment),
                 fromEnv ? "the .env palette" : "Babyz");
        }
        if (fromEnv) return g_sceneOwner;
    }
    return babyz_owner();
}

static int g_slotRehomeDiag = 12;

static int toy_slot_stale(int i, void *sprite)
{
    const char *dll = "";

    if (g_noSlotFileCheck || !g_owners[i].garment[0]) return 0;
    if (region_rw(sprite, OFF_AlpoSprite_dllName + 0x100)) {
        const char *d = (const char *)sprite + OFF_AlpoSprite_dllName;
        if (str_bounded(d, 0x100)) dll = d;
    }
    if (_strnicmp(g_owners[i].garment, dll,
                  sizeof(g_owners[i].garment) - 1) == 0)
        return 0;
    g_owners[i].sprite = NULL;
    g_slotRehomed++;
    if (g_slotRehomeDiag > 0) {
        g_slotRehomeDiag--;
        logf("[palette] sprite %p answered to owner %d (%s), but it is from "
             "\"%s\" -- another toy was built where that one's sprite was. The "
             "slot lets go of the address and this sprite takes its own file's "
             "palette.", sprite, i, g_owners[i].name,
             dll[0] ? path_basename(dll) : "(no file)");
    }
    return 1;
}

static int toy_owner_for(void *sprite)
{
    const char *dll;
    unsigned char table[0x400];
    int i, slot;

    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used && g_owners[i].kind == OWNER_TOY &&
            g_owners[i].sprite == sprite) {
            if (toy_slot_stale(i, sprite)) continue;
            g_owners[i].lastUsed = ++g_ownerClock;
            return i;
        }

    if (!region_rw(sprite, OFF_AlpoSprite_dllName + 0x100))
        return scene_or_babyz(sprite);
    dll = (const char *)sprite + OFF_AlpoSprite_dllName;
    if (!str_bounded(dll, 0x100) || !dll[0]) return scene_or_babyz(sprite);

    {
        int f = owner_for_file(dll);
        if (f) {
            if (file_first_time(path_basename(dll)))
                logf("[palette] sprites from \"%s\" take owner %d (%s) -- the "
                     "palette of the file they were loaded from.",
                     path_basename(dll), f, g_owners[f].name);
            return f;
        }
    }

    if (!ends_with_ci(dll, ".toy") && !ends_with_ci(dll, ".babystep")) {
        if (file_first_time(path_basename(dll)))
            logf("[palette] \"%s\" has no palette anywhere in the system, so "
                 "its sprites take the Babyz palette. If that file ought to "
                 "carry one, this is where it went missing. THE ROOM'S OWN "
                 "SCENERY APPEARING HERE IS THE BUG: it should be taking the "
                 ".env's palette, not the default one.", path_basename(dll));
        return babyz_owner();
    }
    if (file_first_time(path_basename(dll)))
        logf("[palette] \"%s\" is a .toy/.babystep -- it gets its own slot, from "
             "its own palette if it has one.", path_basename(dll));
    if (prop_known_bare(dll)) return claim_stock_owner(sprite, dll);

    if (!prop_read_palette(dll, table)) {
        prop_note_bare(dll);
        if (g_toyDiagLeft > 0) {
            g_toyDiagLeft--;
            logf("[toy] \"%s\" carries no palette -- it renders stock, and "
                 "takes a slot anyway so its silhouette can be exact", dll);
        }
        return claim_stock_owner(sprite, dll);
    }
    slot = claim_prop_owner(sprite, dll, OWNER_TOY, table);
    if (slot)
        logf("[toy] \"%s\" has its own palette -- sprite 0x%08X is owner %d, "
             "%d of 256 entries recoloured", dll, (unsigned)sprite, slot,
             owner_recoloured(&g_owners[slot]));
    return slot;
}

static int toy_owner_for_file(void *key, const char *dll)
{
    unsigned char table[0x400];
    int f, slot;

    if (!dll || !dll[0]) return -1;
    if (ends_with_ci(dll, ".clo")) {
        if (g_noShelfClothes) return -1;
        f = babyz_owner();
        if (f <= 0) return -1;
        g_shelfClothes++;
        return f;
    }
    if (!ends_with_ci(dll, ".toy") && !ends_with_ci(dll, ".babystep"))
        return -1;
    f = owner_for_file(dll);
    if (f) return f;
    if (prop_known_bare(dll)) return claim_stock_owner(key, dll);
    if (!prop_read_palette(dll, table)) {
        prop_note_bare(dll);
        return claim_stock_owner(key, dll);
    }
    slot = claim_prop_owner(key, dll, OWNER_TOY, table);
    if (slot)
        logf("[toy] \"%s\" has its own palette -- on a closet's shelf it is "
             "owner %d, %d of 256 entries recoloured", dll, slot,
             owner_recoloured(&g_owners[slot]));
    return slot;
}

static int sprite_draws_as_baby(void *sprite)
{
    void **vtbl;

    if (!region_rw(sprite, 4)) return 1;
    vtbl = *(void ***)sprite;
    if (!vtbl || !region_readable(vtbl, VTOFF_Draw + 4)) return 1;
    return vtbl[VTOFF_Draw / 4] == BZ(VA_BabySprite_Draw);
}

typedef void(__fastcall *CBWOM_t)(void *self, void *edx, void *dst, void *msk,
                                  const void *a, const void *b, const void *c,
                                  int d, int e, int f);
static CBWOM_t g_origCBWOM = NULL;

typedef void(__fastcall *XStageDraw_t)(void *self, void *edx, void *sprite,
                                       void *port, void *region);
static XStageDraw_t g_origXStageDraw = NULL;

typedef void(__fastcall *SpriteDraw_t)(void *self, void *edx, void *r1,
                                       void *r2, void *port, int mode);
static struct {
    SpriteDraw_t fn;
    void *sprite, *r1, *r2;
    int mode;
} g_photoDraw;

static struct {
    const unsigned char *bits;
    unsigned base;
    int w, h, stride;
    int any;
} g_sdKey;
static unsigned char *g_sdDrew = NULL;
static unsigned char *g_ballzSave = NULL;
static int g_ballzKeyDepth = 0;

typedef struct { unsigned char *cur, *mark; int w, h; } LooseKey;

static int loose_prepare(void *self, void *port, const int *rect, void *state,
                         LooseKey *k)
{
    unsigned base;
    int clip[4], w, h, rowAdv, r0, c0, r1, c1, sr, sc, br, bc;
    int stride = g_sdKey.stride;
    void *sprite;

    if (g_noBallzKey || !g_sdKey.bits || g_ballzKeyDepth > 0) return 0;
    if (!port || !rect || PORT_BITS8(port) != g_sdKey.bits) return 0;
    sprite = held_sprite_of(self, state);
    if (!sprite || sprite_draws_as_baby(sprite)) return 0;
    if (!rect_on_port(port, rect, clip) ||
        !port_geometry(port, clip, &base, &w, &h, &rowAdv) ||
        w + rowAdv != stride) return 0;

    sr = (int)(g_sdKey.base / (unsigned)stride);
    sc = (int)(g_sdKey.base % (unsigned)stride);
    br = (int)(base / (unsigned)stride);
    bc = (int)(base % (unsigned)stride);
    r0 = br > sr ? br : sr;
    c0 = bc > sc ? bc : sc;
    r1 = br + h < sr + g_sdKey.h ? br + h : sr + g_sdKey.h;
    c1 = bc + w < sc + g_sdKey.w ? bc + w : sc + g_sdKey.w;
    if (r0 >= r1 || c0 >= c1) return 0;

    if (!g_sdDrew) {
        g_sdDrew = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_sdDrew) return 0;
    }
    if (!g_ballzSave) {
        g_ballzSave = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_ballzSave) return 0;
    }
    if (!g_sdKey.any) {
        memset(g_sdDrew, 0, (size_t)g_sdKey.w * g_sdKey.h);
        g_sdKey.any = 1;
    }
    k->cur = PORT_BITS8(port) + (size_t)r0 * stride + c0;
    k->mark = g_sdDrew + (size_t)(r0 - sr) * g_sdKey.w + (c0 - sc);
    k->w = c1 - c0;
    k->h = r1 - r0;
    key_rect(k->cur, stride, k->w, k->h, g_ballzSave);
    return 1;
}

static int guest_render(void *self, void *port, const int *rect, void *state)
{
    unsigned char *bits;
    unsigned base, drew = 0, same = 0;
    int clip[4], w, h, rowAdv, stride, owner, y;
    void *sprite;
    Layer *ly;

    if (g_noGuestLayer || g_noBallzKey || !g_sdKey.bits || g_ballzKeyDepth > 0)
        return 0;
    if (!port || !rect) return 0;
    bits = PORT_BITS8(port);
    if (!bits || bits != g_sdKey.bits) return 0;
    sprite = held_sprite_of(self, state);
    if (!sprite || sprite == g_stageSpriteNow || sprite_draws_as_baby(sprite))
        return 0;
    if (!rect_on_port(port, rect, clip) ||
        !rect_geometry(port, clip, &base, &w, &h, &rowAdv) ||
        w + rowAdv != g_sdKey.stride || (size_t)w * h > MAX_DIFF_PX) {
        g_guestRefused++;
        return 0;
    }
    stride = w + rowAdv;
    if (!g_ballzSave) {
        g_ballzSave = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_ballzSave) { g_guestRefused++; return 0; }
    }
    owner = toy_owner_for(sprite);
    if (owner <= 0) owner = babyz_owner();
    if (owner <= 0 || owner >= MAX_OWNERS || !g_owners[owner].used) {
        g_guestRefused++;
        return 0;
    }
    layers_frame();
    layers_drop_src(sprite, base, w, h, stride);
    ly = layer_open(sprite, owner, clip[0], clip[1], w, h, base, stride);
    if (!ly) { g_guestRefused++; return 0; }

    key_rect(bits + base, stride, w, h, g_ballzSave);
    g_ballzKeyDepth++;
    __try {
        g_origBallzFrame(self, NULL, port, rect, state);
    } __finally {
        g_ballzKeyDepth--;
        if (!ly->used || ly->src != sprite || ly->w != w || ly->h != h ||
            !ly->px || !ly->cov)
            ly = NULL;
        for (y = 0; y < h; y++) {
            unsigned char *cur = bits + base + (size_t)y * stride;
            if (ly) {
                unsigned c = k_unkey_row(cur, g_ballzSave + (size_t)y * w,
                                         ly->cov + (size_t)y * w, w, &same);
                if (c) memcpy(ly->px + (size_t)y * w, cur, (size_t)w);
                drew += c;
            } else {
                int x;
                const unsigned char *was = g_ballzSave + (size_t)y * w;
                for (x = 0; x < w; x++)
                    if (cur[x] == BZ_TRANSPARENT_INDEX) cur[x] = was[x];
            }
        }
        if (ly) ly->npx = drew;
        g_guestDraws++;
        g_guestPx += drew;
        g_guestSame += same;
    }
    if (g_guestDiag > 0) {
        const char *dll = (region_rw(sprite, OFF_AlpoSprite_dllName + 0x100) &&
                           str_bounded((const char *)sprite + OFF_AlpoSprite_dllName,
                                       0x100))
                              ? (const char *)sprite + OFF_AlpoSprite_dllName : "";
        g_guestDiag--;
        logf("[guest] \"%s\" was drawn inside the stage draw of \"%s\" -- a toy "
             "sitting on it or in it: %u px at %d,%d (%dx%d) in a layer of its "
             "own, owner %d (%s), z %d.",
             dll[0] ? path_basename(dll) : "?",
             (g_stageOwnerNow > 0 && g_stageOwnerNow < MAX_OWNERS &&
              g_owners[g_stageOwnerNow].used) ? g_owners[g_stageOwnerNow].name
                                              : "a sprite with no file",
             drew, clip[0], clip[1], w, h, owner, g_owners[owner].name,
             ly ? ly->z : -1);
    }
    return 1;
}

static void loose_render(void *self, void *port, const int *rect, void *state)
{
    LooseKey k;
    int y, stride = g_sdKey.stride;

    if (guest_render(self, port, rect, state)) return;
    if (!loose_prepare(self, port, rect, state, &k)) {
        g_origBallzFrame(self, NULL, port, rect, state);
        return;
    }
    g_ballzKeyDepth++;
    __try {
        g_origBallzFrame(self, NULL, port, rect, state);
    } __finally {
        g_ballzKeyDepth--;
        for (y = 0; y < k.h; y++)
            g_loosePx += k_unkey_row(k.cur + (size_t)y * stride,
                                     g_ballzSave + (size_t)y * k.w,
                                     k.mark + (size_t)y * g_sdKey.w, k.w,
                                     &g_looseSame);
        g_looseDraws++;
    }
}

static void loose_apply(unsigned char *save, const unsigned char *scene,
                        unsigned char *claims)
{
    int y, w = g_sdKey.w, stride = g_sdKey.stride;
    for (y = 0; y < g_sdKey.h; y++)
        k_drew_row(save + (size_t)y * w, scene + (size_t)y * stride,
                   g_sdDrew + (size_t)y * w,
                   g_babyInThisDraw ? NULL : claims + (size_t)y * stride, w);
}

static void stage_invoke(void *self, void *sprite, void *port, void *region)
{
    if (g_photoDraw.fn && sprite == g_photoDraw.sprite) {
        SpriteDraw_t fn = g_photoDraw.fn;
        g_photoDraw.fn = NULL;
        fn(sprite, NULL, g_photoDraw.r1, g_photoDraw.r2, port,
           g_photoDraw.mode);
        return;
    }
    g_origXStageDraw(self, NULL, sprite, port, region);
}
static void stage_invoke_keyed(void *self, void *sprite, void *port, void *region)
{
    __try {
        stage_invoke(self, sprite, port, region);
    } __finally {
        g_sdKey.bits = NULL;
    }
}
static volatile int g_stageCalledOrig = 0;
static unsigned char *g_stageSave = NULL;
static unsigned char *g_carryPx = NULL, *g_carryCov = NULL;
static size_t g_carryCap = 0;
static int g_carryOk = 0;
static unsigned g_carriedPx = 0;
static int carry_fit(size_t need)
{
    if (need <= g_carryCap) return 1;
    if (g_carryPx) VirtualFree(g_carryPx, 0, MEM_RELEASE);
    if (g_carryCov) VirtualFree(g_carryCov, 0, MEM_RELEASE);
    g_carryPx = (unsigned char *)VirtualAlloc(NULL, need,
                    MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_carryCov = (unsigned char *)VirtualAlloc(NULL, need,
                    MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_carryPx || !g_carryCov) {
        if (g_carryPx) VirtualFree(g_carryPx, 0, MEM_RELEASE);
        if (g_carryCov) VirtualFree(g_carryCov, 0, MEM_RELEASE);
        g_carryPx = g_carryCov = NULL;
        g_carryCap = 0;
        return 0;
    }
    g_carryCap = need;
    return 1;
}
static unsigned g_toyIdxHist[256];
static unsigned g_toyOverBabyPx = 0;
static int g_toyOverBabyDiag = 8;
static int g_toyInFrontDiag = 6;

static void rebuild_stock_lut(void);

static void log_toy_indices(int slot)
{
    int top[6], n = 0, k, j;

    rebuild_stock_lut();
    for (k = 0; k < 256; k++) {
        for (j = n; j > 0 && g_toyIdxHist[top[j - 1]] < g_toyIdxHist[k]; j--)
            if (j < 6) top[j] = top[j - 1];
        if (j < 6) { top[j] = k; if (n < 6) n++; }
    }
    for (k = 0; k < n; k++)
        if (g_toyIdxHist[top[k]])
            logf("[toy] \"%s\" is DRAWN with palette index %3d (%u px): its "
                 ".toy says 0x%06X, the stock palette says 0x%06X",
                 g_owners[slot].name, top[k], g_toyIdxHist[top[k]],
                 g_owners[slot].lut32[top[k]], g_stockLut[top[k]]);
    memset(g_toyIdxHist, 0, sizeof(g_toyIdxHist));
}

typedef struct {
    Layer *lz;
    int yA0, yA1, xA0, xA1, kA;
    int yB0, yB1, xB0, xB1, kB;
} NestPlan;
typedef struct {
    Layer *lz;
    int x0, x1, kb;
} NestRow;
static NestPlan g_nplan[MAX_LAYERS];
static NestRow g_nrow[2 * MAX_LAYERS];
static int g_nplanN = 0, g_nplanOk = 0;
static unsigned g_nestSeq = 0;
static unsigned g_nestProved = 0, g_nestProvedPx = 0, g_nestMismatch = 0;
static unsigned __int64 g_cmpFast = 0;
static unsigned g_cmpOldWay = 0;
#define NEST_MAP 8192
static unsigned char g_nmap[NEST_MAP];

static int clamp_lo(int v) { return v < 0 ? 0 : v; }
static int clamp_hi(int v, int w) { return v > w ? w : v; }

static void nest_plan(unsigned base, int w, int stride)
{
    int ni, sr, sc;
    g_nplanN = 0;
    g_nplanOk = 0;
    if (g_noFastScan || stride <= 0 || w <= 0) return;
    sr = (int)(base / (unsigned)stride);
    sc = (int)(base % (unsigned)stride);
    if (sc + w > stride) return;
    if (w > NEST_MAP) return;
    for (ni = 0; ni < g_nestedN; ni++) {
        Layer *lz = &g_layers[g_nested[ni]];
        NestPlan *np = &g_nplan[g_nplanN];
        int br, bc, lw = lz->w, lh = lz->h, end;
        if (!lz->used || !lz->cov) continue;
        br = (int)(lz->base / (unsigned)stride);
        bc = (int)(lz->base % (unsigned)stride);
        np->lz = lz;
        np->yA0 = br - sr;
        np->yA1 = br - sr + lh;
        np->xA0 = clamp_lo(bc - sc);
        np->xA1 = clamp_hi(bc - sc + lw, w);
        np->kA = (sr - br) * lw + sc - bc;
        end = bc + lw - stride;
        if (end > bc) end = bc;
        np->yB0 = br - sr + 1;
        np->yB1 = br - sr + 1 + lh;
        np->xB0 = 0;
        np->xB1 = clamp_hi(end - sc, w);
        np->kB = (sr - br - 1) * lw + stride + sc - bc;
        g_nplanN++;
    }
    g_nplanOk = 1;
}

static int nest_row(int y, NestRow *r)
{
    int i, n = 0;
    for (i = 0; i < g_nplanN; i++) {
        const NestPlan *np = &g_nplan[i];
        if (y >= np->yA0 && y < np->yA1 && np->xA0 < np->xA1) {
            r[n].lz = np->lz;
            r[n].x0 = np->xA0;
            r[n].x1 = np->xA1;
            r[n].kb = y * np->lz->w + np->kA;
            n++;
        }
        if (y >= np->yB0 && y < np->yB1 && np->xB0 < np->xB1) {
            r[n].lz = np->lz;
            r[n].x0 = np->xB0;
            r[n].x1 = np->xB1;
            r[n].kb = y * np->lz->w + np->kB;
            n++;
        }
    }
    return n;
}

static int nest_row_map(int y, int w, const unsigned char *scene)
{
    int i, n = nest_row(y, g_nrow);
    if (!n) return 0;
    memset(g_nmap, 0, (size_t)w);
    for (i = 0; i < n; i++) {
        const NestRow *r = &g_nrow[i];
        const Layer *lz = r->lz;
        int at = r->kb + r->x0;
        int judged = scene && !g_noOverwriteClaim && !lz->baby && lz->px;
        k_cover_row(g_nmap + r->x0, lz->cov + at, judged ? lz->px + at : NULL,
                    scene + (judged ? r->x0 : 0),
                    (unsigned char)(i < 253 ? i + 1 : 254), r->x1 - r->x0);
    }
    return n;
}

static int nest_decide(const NestRow *r, int n, int x, int sceneIdx,
                       Layer **under, size_t *underAt, int *nUnderOut)
{
    int i, nUnder = 0;
    *nUnderOut = 0;
    if (g_nmap[x] == K_KEPT) return 1;
    for (i = g_nmap[x] - 1; i < n; i++) {
        Layer *lz;
        size_t k;
        if (x < r[i].x0 || x >= r[i].x1) continue;
        lz = r[i].lz;
        k = (size_t)(r[i].kb + x);
        if (!lz->cov[k]) continue;
        if (g_noOverwriteClaim || sceneIdx < 0 || lz->baby || !lz->px ||
            lz->px[k] == (unsigned char)sceneIdx || nUnder >= 16)
            return 1;
        under[nUnder] = lz;
        underAt[nUnder] = k;
        nUnder++;
    }
    *nUnderOut = nUnder;
    return 0;
}

static __forceinline int nested_covers(unsigned base, int stride, int w, int y,
                                       int x, int *rowN,
                                       const unsigned char *scene)
{
    Layer *under[16];
    size_t underAt[16];
    int nUnder, sceneIdx = scene ? (int)scene[x] : -1;
    if (!g_nplanOk)
        return covered_by_later_layer(
            base + (unsigned)y * (unsigned)stride + (unsigned)x, stride,
            sceneIdx);
    if (*rowN < 0) *rowN = nest_row_map(y, w, scene);
    if (!*rowN || !g_nmap[x]) return 0;
    if (g_nmap[x] == K_KEPT) return 1;
    g_cmpFast += (unsigned)*rowN;
    if (nest_decide(g_nrow, *rowN, x, sceneIdx, under, underAt, &nUnder))
        return 1;
    covered_release(under, underAt, nUnder, sceneIdx);
    return 0;
}

static void nest_prove(unsigned base, int w, int h, int stride,
                       const unsigned char *s0)
{
    Layer *u1[16], *u2[16];
    size_t a1[16], a2[16];
    int x, y, bad = 0;
    for (y = 0; y < h; y++) {
        const unsigned char *s = s0 + (size_t)y * stride;
        int rn = nest_row_map(y, w, g_overwriteJudge ? s : NULL);
        for (x = 0; x < w; x++) {
            int idx = g_overwriteJudge ? (int)s[x] : -1;
            int i, n1, r1, r2 = 0, nu1, nu2 = 0;
            n1 = nested_hits(base + (unsigned)y * (unsigned)stride +
                             (unsigned)x, stride, g_hitL, g_hitK);
            r1 = covered_decide(g_hitL, g_hitK, n1, idx, u1, a1, &nu1);
            if (rn && g_nmap[x])
                r2 = nest_decide(g_nrow, rn, x, idx, u2, a2, &nu2);
            g_nestProvedPx++;
            if (r1 == r2 && (r1 || nu1 == nu2)) {
                for (i = 0; !r1 && i < nu1; i++)
                    if (u1[i] != u2[i] || a1[i] != a2[i]) break;
                if (r1 || i == nu1) continue;
            }
            bad++;
            if (g_fastDiag > 0) {
                g_fastDiag--;
                logf("!!! [fastscan] the compare's layer test differs at "
                     "(%d,%d) of a %dx%d rect: %d (%d to clear) the old way, "
                     "%d (%d) row by row (%d nested layer(s), stride %d) -- "
                     "they must agree", x, y, w, h, r1, nu1, r2, nu2,
                     g_nestedN, stride);
            }
        }
    }
    g_nestProved++;
    if (bad) g_nestMismatch++;
}

static void stagedraw_body(void *self, void *sprite, void *port, void *region)
{
    const int *srect;
    int clip[4], w, h, rowAdv, x, y, ox, oy, owner;
    int filmOwner = -1, mirrorShot = 0;
    int claimed = 0, tally;
    unsigned char learned[256];
    unsigned base;
    Layer *toyLayer = NULL;
    int layerMark = 0;
    unsigned seqMark = 0;
    unsigned char *bits, *plane, *fplane, *pplane, *vplane;

    bzt_relabel(BZT_SD_PRE);
    if (sprite_draws_as_baby(sprite)) goto plain;

    owner = toy_owner_for(sprite);

    mirrorShot = owner > 0 ? sprite_shows_the_screen(sprite) : 0;
    if (mirrorShot) {
        int b = babyz_owner();
        if (b > 0 && b != owner) {
            g_mirrorDraws++;
            if (g_mirrorDiag > 0) {
                g_mirrorDiag--;
                logf("[mirror] sprite %p shows the screen through its reflect "
                     "port: its stage draw is owner %d (%s), the game's table, "
                     "and its own picture stays owner %d (%s).", sprite, b,
                     g_owners[b].name, owner,
                     owner < MAX_OWNERS && g_owners[owner].used
                         ? g_owners[owner].name : "-");
            }
            filmOwner = owner;
            owner = b;
        }
    }

    g_sdDraws++;
    if (!owner && !g_sceneOwner) { g_sdNoPalette++; goto plain; }
    if (g_stageDepth) { g_sdNested++; goto plain; }

    if (!region_rw(sprite, OFF_XSprite_drawRect + 16))
        { g_sdBailGeom++; goto plain; }
    srect = (const int *)((char *)sprite + OFF_XSprite_drawRect);

    ox = PORT_ORIGIN_X(port);
    oy = PORT_ORIGIN_Y(port);
    clip[0] = srect[0] > -ox ? srect[0] : -ox;
    clip[1] = srect[1] > -oy ? srect[1] : -oy;
    clip[2] = srect[2] < PORT_ROWBYTES(port) - ox ? srect[2]
                                                  : PORT_ROWBYTES(port) - ox;
    clip[3] = srect[3] < PORT_HEIGHT(port) - oy ? srect[3]
                                                : PORT_HEIGHT(port) - oy;
    if (clip[2] <= clip[0] || clip[3] <= clip[1])
        { g_sdBailGeom++; goto plain; }

    bits = PORT_BITS8(port);
    plane = plane_for(port, 1);
    fplane = frameplane_for(port);
    pplane = palplane_for(port);
    vplane = valplane_for(port);
    if (!bits || !plane || !fplane || !pplane || !vplane) goto plain;
    if (!rect_geometry(port, clip, &base, &w, &h, &rowAdv)) goto plain;

    if (!g_stageSave) {
        g_stageSave = (unsigned char *)VirtualAlloc(
            NULL, MAX_DIFF_PX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_stageSave) goto plain;
    }

    bzt_relabel(BZT_SD_SNAPSHOT);
    for (y = 0; y < h; y++)
        memcpy(g_stageSave + (size_t)y * w,
               bits + base + (size_t)y * (w + rowAdv), (size_t)w);

    owner_note_draw(owner, srect);

    if (!g_splitDiagInit) {
        int si;
        for (si = 0; si < MAX_OWNERS; si++)
            g_splitDiag[si] = SPLIT_DIAG_EACH;
        g_splitDiagInit = 1;
    }
    g_babyNestedThisDraw = 0;
    g_babyInThisDraw = 0;
    memset(learned, 0, sizeof(learned));
    g_hostSlot = (owner > 0 && g_owners[owner].used) ? owner : 0;
    layers_frame();
    if (owner > 0 && owner < MAX_OWNERS && g_owners[owner].used) {
        g_hostRectL = srect[0]; g_hostRectT = srect[1];
        g_hostRectR = srect[2]; g_hostRectB = srect[3];
    }
    layers_frame();
    layers_drop_owner(owner, base, w, h, w + rowAdv, g_topSprite);
    bzt_relabel(BZT_SD_CARRY);
    g_carryOk = 0;
    if ((size_t)w * h <= g_carryCap ||
        carry_fit((size_t)w * h)) {
        int stride0 = w + rowAdv, li2, any = 0;
        int row0 = (int)(base / (unsigned)stride0);
        int col0 = (int)(base % (unsigned)stride0);
        memset(g_carryCov, 0, (size_t)w * h);
        for (li2 = 0; li2 < g_layerCount; li2++) {
            Layer *ly = &g_layers[li2];
            int lr, lc, yy, y0c, y1c, x0c, x1c;
            if (!ly->used || ly->stride != stride0 || !ly->px || !ly->cov)
                continue;
            if (ly->owner != owner &&
                !(ly->src == sprite && ly->madeIn != g_frameId))
                continue;
            lr = (int)(ly->base / (unsigned)stride0);
            lc = (int)(ly->base % (unsigned)stride0);
            y0c = row0 - lr > 0 ? row0 - lr : 0;
            y1c = row0 + h - lr < ly->h ? row0 + h - lr : ly->h;
            x0c = col0 - lc > 0 ? col0 - lc : 0;
            x1c = col0 + w - lc < ly->w ? col0 + w - lc : ly->w;
            if (x0c >= x1c) continue;
            for (yy = y0c; yy < y1c; yy++) {
                size_t at = (size_t)(lr + yy - row0) * w +
                            (size_t)(lc + x0c - col0);
                size_t si = (size_t)yy * ly->w + x0c;
                if (k_carry_row(g_carryPx + at, g_carryCov + at, ly->px + si,
                                ly->cov + si, x1c - x0c))
                    any = 1;
            }
        }
        g_carryOk = any;
    }
    layers_drop_src(sprite, base, w, h, w + rowAdv);

    g_stageOwnerNow = owner;
    g_stageFilmOwner = filmOwner;
    g_stageSpriteNow = sprite;
    bzt_relabel(BZT_SD_OPEN);
    toyLayer = layer_open(sprite, owner, srect[0], srect[1], w, h, base,
                          w + rowAdv);
    if (toyLayer) g_sdLayers++; else g_sdNotExact++;
    if (toyLayer && mirrorShot && !g_noMirrorFlip) toyLayer->mirror = mirrorShot;
    layerMark = g_layerCount;
    seqMark = g_layerSeq;
    g_stageDepth++;
    g_stageCalledOrig = 1;
    g_sdKey.bits = bits;
    g_sdKey.base = base;
    g_sdKey.w = w;
    g_sdKey.h = h;
    g_sdKey.stride = w + rowAdv;
    g_sdKey.any = 0;
    stage_invoke_keyed(self, sprite, port, region);
    g_stageDepth--;
    nested_collect(seqMark, layerMark, w + rowAdv);
    g_overwriteJudge = !g_babyNestedThisDraw && !g_nestedHasBaby;

    tally = (owner > 0 && g_toyDiagLeft > 0);
    bzt_relabel(BZT_SD_COMPARE);
    nest_plan(base, w, w + rowAdv);
    if (!g_nplanOk && !g_noFastScan) g_cmpOldWay++;
    if (g_nplanOk && g_nestedN > 0 && (g_nestSeq++ % BZ_FAST_GUARD) == 0) {
        bzt_relabel(BZT_SD_PROOF);
        nest_prove(base, w, h, w + rowAdv, bits + base);
        bzt_relabel(BZT_SD_COMPARE);
    }

    {
        unsigned char *s = bits + base;
        unsigned char *o = plane + base;
        unsigned char *f = fplane + base;
        unsigned char *pl = pplane + base;
        unsigned char *vl = vplane + base;
        int stride = w + rowAdv;
        g_cmpSeen += (unsigned)w * (unsigned)h;
        if (g_sdKey.any) loose_apply(g_stageSave, s, o);
        for (y = 0; y < h; y++) {
            const unsigned char *was = g_stageSave + (size_t)y * w;
            int rowN = -1;
            for (x = 0; x < w; x++) {
                if (s[x] == was[x]) {
                    size_t ci = (size_t)y * w + x;
                    if (!g_carryOk || !g_carryCov[ci] ||
                        g_carryPx[ci] != s[x]) {
                        if (!g_noFastScan)
                            x = k_next_compare(
                                    s, was,
                                    g_carryOk ? g_carryCov + (size_t)y * w
                                              : NULL,
                                    g_carryOk ? g_carryPx + (size_t)y * w
                                              : NULL,
                                    x + 1, w) - 1;
                        continue;
                    }
                    g_carriedPx++;
                }
                g_cmpChanged++;
                g_cmpNested += (unsigned)g_nestedN;
                if (nested_covers(base, stride, w, y, x, &rowN,
                                  g_overwriteJudge ? s : NULL)) {
                    g_hostKeptPx++;
                    continue;
                }
                if (o[x] && o[x] < MAX_OWNERS && g_owners[o[x]].used &&
                    g_owners[o[x]].kind == OWNER_BABY &&
                    claim_live(o[x], f[x], s[x], vl[x])) {
                    g_toyOverBabyPx++;
                    continue;
                }
                learned[s[x]] = 1;
                o[x] = (unsigned char)owner;
                pl[x] = 0;
                f[x] = g_frameId;
                vl[x] = s[x];
                claimed++;
                if (tally) g_toyIdxHist[s[x]]++;
                if (toyLayer && toyLayer->px && toyLayer->cov) {
                    toyLayer->px[(size_t)y * w + x] = s[x];
                    toyLayer->cov[(size_t)y * w + x] = 1;
                    toyLayer->npx++;
                }
            }
            s += stride; o += stride; f += stride; pl += stride; vl += stride;
        }
        if (g_toyOverBabyPx && g_toyOverBabyDiag > 0) {
            g_toyOverBabyDiag--;
            logf("[toy] \"%s\" changed %u px a baby claimed, and the scene "
                 "still holds what she wrote there -- left hers. Hundreds is "
                 "a toy hosting her; a handful is a colour they share.",
                 g_owners[owner].name, g_toyOverBabyPx);
        }
        g_toyOverBabyPx = 0;
    }

    g_hostSlot = 0;
    bzt_relabel(BZT_SD_AFTER);
    if (owner > 0 && g_owners[owner].used && !g_babyNestedThisDraw &&
        region_rw(sprite, OFF_XSprite_drawRect + 16)) {
        const int *tr = (const int *)((char *)sprite + OFF_XSprite_drawRect);
        int oi, k, alone = 1;
        for (oi = 1; oi < MAX_OWNERS && alone; oi++) {
            const int *br = g_ownerRect[oi];
            if (!g_owners[oi].used || g_owners[oi].kind != OWNER_BABY ||
                !g_ownerRectSet[oi] || g_ownerDrawnIn[oi] != g_frameId)
                continue;
            if (br[0] < tr[2] && br[2] > tr[0] && br[1] < tr[3] && br[3] > tr[1])
                alone = 0;
        }
        if (alone) {
            int shared = 0, total = 0;
            for (oi = 1; oi < MAX_OWNERS; oi++) {
                if (!g_owners[oi].used || g_owners[oi].kind != OWNER_TOY) continue;
                if (oi != owner &&
                    strcmp(g_owners[oi].garment, g_owners[owner].garment) != 0)
                    continue;
                for (k = 0; k < 256; k++)
                    if (learned[k]) g_owners[oi].drawsIdx[k] = 1;
            }
            for (k = 0; k < 256; k++)
                if (g_owners[owner].drawsIdx[k]) {
                    total++;
                    if (g_babyIdxEver[k]) shared++;
                }
            if (g_learnDiag > 0 && total) {
                g_learnDiag--;
                logf("[learn] \"%s\" alone this frame: knows %d colours, %d "
                     "of them also painted by a baby's fills this session "
                     "(decided per pixel)", g_owners[owner].name, total, shared);
            }
        }
    }
    if (tally && claimed) {
        g_toyDiagLeft--;
        logf("[toy] \"%s\" claimed %d px in a %dx%d rect (comparison)",
             g_owners[owner].name, claimed, w, h);
        log_toy_indices(owner);
    }
    return;

plain:
    g_stageCalledOrig = 1;
    stage_invoke(self, sprite, port, region);
}

static void foreign_begin(void *port)
{
    const unsigned char *bits = PORT_BITS8(port);
    unsigned need = (unsigned)g_clothW * (unsigned)g_clothH;
    int y;

    g_foreignLive = 0;
    if (!bits || !g_foreignMask || !g_foreignSave || !need) return;
    if (need > g_foreignCap || g_clothStride <= 0) return;
    for (y = 0; y < g_clothH; y++)
        memcpy(g_foreignSave + (size_t)y * g_clothW,
               bits + g_clothBase + (size_t)y * g_clothStride,
               (size_t)g_clothW);
    g_foreignLive = 1;
}

static void foreign_end(void *port)
{
    const unsigned char *bits = PORT_BITS8(port);
    int x, y;

    if (!g_foreignLive || !bits || !g_foreignMask || !g_foreignSave) return;
    g_foreignLive = 0;
    for (y = 0; y < g_clothH; y++) {
        const unsigned char *was = g_foreignSave + (size_t)y * g_clothW;
        const unsigned char *now = bits + g_clothBase + (size_t)y * g_clothStride;
        unsigned char *fgn = g_foreignMask + (size_t)y * g_clothW;
        for (x = 0; x < g_clothW; x++)
            if (now[x] != was[x]) { fgn[x] = 1; g_foreignPx++; }
    }
}

static void *sprite_vtable(void *sprite)
{
    void *vt = NULL;
    __try {
        if (sprite) vt = *(void **)sprite;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        vt = NULL;
    }
    return vt;
}

static int z_base_for(void *sprite, int slot)
{
    if (!g_noUiBand && (g_vtBanner || g_vtBBar)) {
        void *vt = sprite_vtable(sprite);
        if (vt && vt == g_vtBanner) return Z_BANNER;
        if (vt && vt == g_vtBBar) return Z_BBAR;
    }
    return (slot + 1) * Z_PER_SPRITE;
}

static void *rtti_vtable_checked(unsigned va, const char *cls)
{
    void **vt = (void **)BZ(va);
    char want[96];
    void *found = NULL;

    _snprintf(want, sizeof(want) - 1, ".?AV%s@@", cls);
    want[sizeof(want) - 1] = 0;
    __try {
        const unsigned *col = (const unsigned *)vt[-1];
        if (col && col[0] == 0 && col[1] == 0) {
            const char *td = (const char *)col[3];
            if (td && strcmp(td + 8, want) == 0) found = vt;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        found = NULL;
    }
    return found;
}

static void ui_classes_init(void)
{
    g_vtBanner = rtti_vtable_checked(VA_vtbl_BannerSprite, "BannerSprite");
    g_vtBBar = rtti_vtable_checked(VA_vtbl_Sprite_BBar_X1, "Sprite_BBar_X1");
    logf("[z] the caption bar (BannerSprite) is %s, the Button Bar "
         "(Sprite_BBar_X1) is %s -- %s.",
         g_vtBanner ? "identified by its vtable" : "NOT identified",
         g_vtBBar ? "identified by its vtable" : "NOT identified",
         (g_vtBanner || g_vtBBar)
             ? "each takes a band above every other sprite"
             : "both stay in their stack slots");
}

static void *stack_enter(void *sprite)
{
    void *top = NULL;

    if (!g_stageDepth && !g_photoMode && g_stackArr && g_stackN > 0) {
        int si;
        __try {
            for (si = 0; si < g_stackN; si++)
                if (g_stackArr[si] == sprite) {
                    g_layerZ = z_base_for(sprite, si);
                    if (g_layerZ >= Z_BANNER) g_uiBanded++;
                    if (!g_noZFollow) {
                        g_topSprite = top = sprite;
                        g_topBase = g_layerZ;
                    }
                    break;
                }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_stackArr = NULL;
            g_stackN = 0;
        }
    }
    return top;
}

static void __fastcall hook_XStage_Draw(void *self, void *edx, void *sprite,
                                        void *port, void *region)
{
    volatile int mark;
    void *volatile setTop;
    int inBaby;

    (void)edx;

    inBaby = (g_ballzDepth > 0 && g_clothLive);
    if (inBaby) foreign_begin(port);

    if (g_renderDisabled || g_propsOff || !sprite || !port) {
        stage_invoke(self, sprite, port, region);
        if (inBaby) foreign_end(port);
        return;
    }

    setTop = stack_enter(sprite);

    g_stageCalledOrig = 0;
    mark = g_scratchDepth;
    __try {
        stagedraw_body(self, sprite, port, region);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_propsOff = 1;
        g_sceneOwner = 0;
        g_stageDepth = 0;
        logf("!!! exception 0x%08X attributing a sprite to its .toy -- toy and "
             "playscene palettes are off for the rest of this session. Babies "
             "are unaffected.", GetExceptionCode());
    }
    bzt_relabel(BZT_STAGEDRAW);
    while (g_scratchDepth > (int)mark) scratch_pop();
    if (inBaby) foreign_end(port);
    if (!g_stageCalledOrig) {
        stage_invoke(self, sprite, port, region);
    }
    if (setTop) g_topSprite = NULL;
}

static void __fastcall photo_sprite_call(void *sprite, void *vtbl, void *r1,
                                         void *r2, void *port, int mode)
{
    SpriteDraw_t draw = *(SpriteDraw_t *)((char *)vtbl + VTOFF_Draw);
    void *stage, *wasTop;

    if (g_renderDisabled) {
        draw(sprite, NULL, r1, r2, port, mode);
        return;
    }

    photo_pool_enter();
    g_photoSprites++;
    g_layerZ = g_photoSprites * Z_PER_SPRITE;

    g_photoDraw.fn = draw;
    g_photoDraw.sprite = sprite;
    g_photoDraw.r1 = r1;
    g_photoDraw.r2 = r2;
    g_photoDraw.mode = mode;

    wasTop = g_topSprite;
    g_topSprite = sprite;
    __try {
        stage = *(void **)BZ(VA_g_Stage);
        if (g_origXStageDraw && !g_propsOff)
            hook_XStage_Draw(stage, NULL, sprite, port, NULL);

        if (g_photoDraw.fn) {
            g_photoDraw.fn = NULL;
            draw(sprite, NULL, r1, r2, port, mode);
        }
    } __finally {
        g_topSprite = wasTop;
    }
}

typedef void(__fastcall *AreaLoadBg_t)(void *self, void *edx);
static AreaLoadBg_t g_origAreaLoadBg = NULL;
static AreaLoadBg_t g_origDlAreaLoadBg = NULL;

static void scene_clear(const char *why)
{
    int i, freed = 0;

    for (i = 1; i < MAX_OWNERS; i++)
        if (g_owners[i].used &&
            (g_owners[i].kind == OWNER_SCENE ||
             g_owners[i].kind == OWNER_TOY)) {
            g_owners[i].used = 0;
            g_owners[i].sprite = NULL;
            retire_capture(i);
            freed++;
        }
    if (g_sceneOwner || freed)
        logf("[playscene] %s -- released %d toy/playscene slot(s)", why, freed);
    g_sceneOwner = 0;
    bgown_reset();
}

static void scene_set(void *area)
{
    const char *dll, *name;
    unsigned char table[0x400];
    int slot;

    scene_clear("entering a playscene");

    if (!area || !region_rw(area, OFF_Area_dllName + 0x100)) return;
    dll = (const char *)area + OFF_Area_dllName;
    name = (const char *)area + OFF_Area_areaName;
    if (!str_bounded(dll, 0x100) || !dll[0]) return;
    if (!str_bounded(name, 0x100)) name = "";
    if (!ends_with_ci(dll, ".env")) return;

    if (!prop_read_palette(dll, table)) {
        const unsigned char *c = (const unsigned char *)BZ(VA_bmiColors);
        if (!region_readable(c, 0x400)) {
            if (g_sceneDiagLeft > 0) {
                g_sceneDiagLeft--;
                logf("[playscene] \"%s\" carries no palette, and the game's "
                     "own table could not be read either -- no slot", dll);
            }
            return;
        }
        memcpy(table, c, 0x400);
        if (g_sceneDiagLeft > 0) {
            g_sceneDiagLeft--;
            logf("[playscene] \"%s\" carries no palette -- it takes a slot "
                 "holding the game's own table, so the room is an owner like "
                 "anything else and can hold a layer. Same colours as before.",
                 dll);
        }
    }

    slot = claim_prop_owner(NULL, dll, OWNER_SCENE, table);
    if (!slot) return;
    g_sceneOwner = slot;
    g_filmSrcDiag = 40;
    g_sceneArtDiag = 60;
    logf("[playscene] \"%s\" (%s) has its own palette -- owner %d, %d of 256 "
         "entries recoloured", dll, name, slot,
         owner_recoloured(&g_owners[slot]));
}

typedef int(__fastcall *ILP_t)(void *self, void *edx, void *mem, int key);
static ILP_t g_origILP = NULL;

static void film_bind_env_by_source(void *film)
{
    void *lib, *vt;
    HINSTANCE inst = NULL;
    char path[MAX_PATH];
    const char *base, *envBase;

    if (!film || g_sceneOwner <= 0 || !g_owners[g_sceneOwner].used) return;
    if (film_owner_of(film)) return;
    if (!region_rw(film, OFF_Filmstrip_libList + 4)) return;
    lib = *(void **)((char *)film + OFF_Filmstrip_libList);
    if (!lib || !region_rw(lib, OFF_XLibraryList_insts + 4)) return;

    vt = *(void **)lib;
    if (vt == BZ(VA_vt_XLibraryListSmall)) {
        inst = *(HINSTANCE *)((char *)lib + OFF_XLibraryList_insts);
    } else if (vt == BZ(VA_vt_XLibraryListLarge)) {
        void *arr = *(void **)((char *)lib + OFF_XLibraryList_insts);
        if (!arr || !region_rw(arr, 4)) return;
        inst = *(HINSTANCE *)arr;
    } else {
        return;
    }
    if (!inst) return;
    if (GetModuleFileNameA(inst, path, sizeof(path)) == 0) return;

    base = path_basename(path);
    envBase = g_owners[g_sceneOwner].garment[0]
                  ? path_basename(g_owners[g_sceneOwner].garment) : NULL;

    if (envBase && _stricmp(base, envBase) == 0) {
        if (film_bind_one(film, g_sceneOwner) && g_filmSrcDiag > 0) {
            g_filmSrcDiag--;
            logf("[palette] a filmstrip loaded lazily from \"%s\" binds to "
                 "owner %d (%s) at load -- the room's scenery takes its .env "
                 "palette, not the default.", base, g_sceneOwner,
                 g_owners[g_sceneOwner].name);
        }
    } else if (g_filmSrcDiag > 0) {
        g_filmSrcDiag--;
        logf("[palette] a filmstrip loaded lazily from \"%s\" -- not this "
             "room's .env (\"%s\"), so it is left unbound.", base,
             envBase ? envBase : "none");
    }
}

static int g_ffDiag = 24, g_ffMissDiag = 6;
#define OFF_Container_cells   0x450C
#define OFF_Container_films   0x4790
#define OFF_Container_toys    0x479C

#define OFF_Closet_films      0x47C8
#define OFF_Closet_filmCount  0x47CC
#define OFF_Closet_items      0x47D4
#define OFF_Closet_itemCount  0x47D8
#define CLOSET_ITEM_BYTES     0x538

static int closet_item_owner(char *s, void *film)
{
    void **films;
    char *items;
    int nf, ni, i;
    if (!region_rw(s, OFF_Closet_itemCount + 4)) return -1;
    films = *(void ***)(s + OFF_Closet_films);
    nf = *(int *)(s + OFF_Closet_filmCount);
    items = *(char **)(s + OFF_Closet_items);
    ni = *(int *)(s + OFF_Closet_itemCount);
    if (!films || !items || nf <= 0 || nf > 4096 || ni <= 0 || ni > 4096 ||
        !region_rw(films, (unsigned)nf * 4))
        return -1;
    for (i = 0; i < nf && i < ni; i++) {
        const char *dll;
        int f;
        if (films[i] != film) continue;
        dll = items + (size_t)i * CLOSET_ITEM_BYTES + OFF_LoadInfo_dllName;
        if (!region_rw((void *)dll, 0x100) || !str_bounded(dll, 0x100))
            return -1;
        f = toy_owner_for_file(film, dll);
        if (f >= 0 && ends_with_ci(dll, ".clo")) {
            if (g_shelfClothesDiag > 0) {
                g_shelfClothesDiag--;
                logf("[palette] the room's closet draws its item %d (\"%s\"), "
                     "clothes -- it takes owner %d (%s), the game's table, not "
                     "the room's.", i,
                     path_basename(dll), f,
                     f > 0 && f < MAX_OWNERS ? g_owners[f].name : "stock");
            }
            return f;
        }
        if (f >= 0 && g_ffDiag > 0) {
            g_ffDiag--;
            logf("[palette] the room's closet draws its item %d (\"%s\") -- it "
                 "takes owner %d (%s), the toy's palette or the game's, not "
                 "the room's.", i, path_basename(dll), f,
                 f > 0 && f < MAX_OWNERS ? g_owners[f].name : "stock");
        }
        return f;
    }
    return -1;
}

#define OFF_Alpo_host         0x3B50
#define OFF_Host_held         0x110
#define OFF_Host_heldCount    0x114
#define OFF_Alpo_film         0x44B4
#define OFF_Toy_awayFilm      0x4524
#define OFF_Case_toys         0x4538
#define OFF_Case_toyCount     0x453C
#define OFF_Microwave_food    0x473C
#define VA_Sprite_Case_Draw   0x00683CB6
static int g_heldPicDiag = 12;

static int held_list_owner(char *s, void **list, int n, void *film, const char *what)
{
    int i;
    if (!list || n <= 0 || n > 1024 || !region_rw(list, (unsigned)n * 4)) return -1;
    for (i = 0; i < n; i++) {
        char *t = (char *)list[i];
        int away, f;
        if (!t || t == s || !region_rw(t, OFF_Toy_awayFilm + 4)) continue;
        away = *(void **)(t + OFF_Toy_awayFilm) == film;
        if (!away && *(void **)(t + OFF_Alpo_film) != film) continue;
        if (sprite_draws_as_baby(t)) continue;
        f = toy_owner_for(t);
        if (f < 0) continue;
        g_heldPictures++;
        if (g_heldPicDiag > 0) {
            const char *dll = region_rw(t + OFF_AlpoSprite_dllName, 0x100) &&
                              str_bounded(t + OFF_AlpoSprite_dllName, 0x100)
                              ? t + OFF_AlpoSprite_dllName : "?";
            g_heldPicDiag--;
            logf("[palette] sprite %p draws the %s picture of a toy it holds "
                 "(\"%s\", %d of %d in %s) -- it takes owner %d (%s), the "
                 "toy's palette or the game's, not the holder's.", (void *)s,
                 away ? "put-away" : "own", path_basename(dll), i, n, what, f,
                 f > 0 && f < MAX_OWNERS ? g_owners[f].name : "stock");
        }
        return f;
    }
    return -1;
}

static int held_film_owner(char *s, void *film)
{
    void **vtbl;
    int f;
    if (g_noHeldPicture || sprite_draws_as_baby(s)) return -1;
    if (!region_rw(s, OFF_Case_toyCount + 4)) return -1;
    vtbl = *(void ***)s;
    if (vtbl[VTOFF_Draw / 4] == BZ(VA_Sprite_Case_Draw)) {
        f = held_list_owner(s, *(void ***)(s + OFF_Case_toys),
                            *(int *)(s + OFF_Case_toyCount), film, "its chest");
        if (f >= 0) return f;
    }
    if (region_rw(s + OFF_Microwave_food, 4)) {
        f = held_list_owner(s, (void **)(s + OFF_Microwave_food), 1, film, "its microwave");
        if (f >= 0) return f;
    }
    return held_list_owner(s, *(void ***)(s + OFF_Alpo_host + OFF_Host_held),
                           *(int *)(s + OFF_Alpo_host + OFF_Host_heldCount),
                           film, "its host list");
}

static int film_foreign_owner(void *film)
{
    char *s = (char *)g_stageSpriteNow;
    void **films, **toys;
    int n, i;
    if (!s || !film) return -1;
    i = held_film_owner(s, film);
    if (i >= 0) return i;
    if (!region_rw(s, OFF_Container_toys + 4)) return -1;
    n = *(int *)(s + OFF_Container_cells);
    films = *(void ***)(s + OFF_Container_films);
    toys = *(void ***)(s + OFF_Container_toys);
    if (n <= 0 || n > 256 || !films || !toys ||
        !region_rw(films, (unsigned)n * 4) || !region_rw(toys, (unsigned)n * 4))
        return closet_item_owner(s, film);
    for (i = 0; i < n; i++) {
        if (films[i] == film && toys[i] && toys[i] != (void *)s) {
            int f = toy_owner_for(toys[i]);
            if (g_ffDiag > 0) {
                const char *dll = region_rw((char *)toys[i] + OFF_AlpoSprite_dllName, 0x100) &&
                                  str_bounded((char *)toys[i] + OFF_AlpoSprite_dllName, 0x100)
                                  ? (char *)toys[i] + OFF_AlpoSprite_dllName : "?";
                g_ffDiag--;
                logf("[palette] the room's container draws the toy in its cell %d "
                     "(\"%s\") -- it takes owner %d (%s), the toy's palette or "
                     "the game's, not the room's.", i, path_basename(dll), f,
                     f > 0 && f < MAX_OWNERS ? g_owners[f].name : "stock");
            }
            return f;
        }
    }
    {
        int c = closet_item_owner(s, film);
        if (c >= 0) return c;
    }
    if (g_ffMissDiag > 0) {
        g_ffMissDiag--;
        logf("[palette] the room drew a picture whose sprite (%p) holds %d cell(s) "
             "and none of them has this picture -- it keeps the room's palette.",
             (void *)s, n);
    }
    return -1;
}

static int __fastcall hook_InternalLoadPicture(void *self, void *edx,
                                               void *mem, int key)
{
    (void)edx;
    if (g_filmBracket && self && g_filmPendN < MAX_FILMBIND) {
        int i, seen = 0;
        for (i = 0; i < g_filmPendN; i++)
            if (g_filmPend[i] == self) { seen = 1; break; }
        if (!seen) g_filmPend[g_filmPendN++] = self;
    } else if (self && !g_filmBracket && g_sceneOwner > 0 &&
               !g_renderDisabled && !g_propsOff) {
        __try {
            film_bind_env_by_source(self);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_filmSrcDiag = 0;
        }
    }
    return g_origILP(self, NULL, mem, key);
}

typedef void(__fastcall *DrawSprites_t)(void *self, void *edx,
                                        const void *vec);
static DrawSprites_t g_origDrawSprites = NULL;
static int g_stageDiag = 4;
static int g_stageLastN = -1;
static unsigned g_stageCalls = 0;
static unsigned g_tilePortLoads = 0;
static unsigned g_tilePortKills = 0;

static void layers_follow_stack(void)
{
    int li;
    if (g_noZFollow || g_photoMode || !g_stackArr || g_stackN <= 0) return;
    __try {
        for (li = 0; li < g_layerCount; li++) {
            Layer *ly = &g_layers[li];
            int si, nb;
            if (!ly->used || !ly->top) continue;
            for (si = 0; si < g_stackN; si++)
                if (g_stackArr[si] == ly->top) break;
            if (si >= g_stackN) continue;
            nb = z_base_for(ly->top, si);
            if (nb == ly->zbase) continue;
            if (g_zFollowDiag > 0) {
                g_zFollowDiag--;
                logf("[z] layer %d (%s) moved from stack slot %d to %d -- its "
                     "z follows the sprite", li,
                     (ly->owner > 0 && g_owners[ly->owner].used)
                         ? g_owners[ly->owner].name : "stock",
                     ly->zbase / Z_PER_SPRITE - 1, si);
            }
            ly->z += nb - ly->zbase;
            ly->zbase = nb;
            g_zRebased++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_noZFollow = 1;
        logf("!!! exception 0x%08X re-basing layer z onto the stack -- z "
             "stays where it was minted for the rest of this session.",
             GetExceptionCode());
    }
}

static void __fastcall hook_DrawSprites(void *self, void *edx,
                                        const void *vec)
{
    (void)edx;
    frame_memo_reset();
    g_stageCalls++;
    __try {
        if (vec && region_rw((void *)vec, 8)) {
            void **arr = *(void ***)vec;
            int n = ((const int *)vec)[1];
            if (n != g_stageLastN && n >= 0 && n < 4096 && g_stageDiag > 0) {
                int i, moved = 0, envCount = 0, noFile = 0;
                const char *envName = (g_sceneOwner > 0 &&
                                       g_owners[g_sceneOwner].used)
                                      ? g_owners[g_sceneOwner].name : NULL;
                const char *envBase = (g_sceneOwner > 0 &&
                                       g_owners[g_sceneOwner].used &&
                                       g_owners[g_sceneOwner].garment[0])
                                      ? path_basename(g_owners[g_sceneOwner]
                                                          .garment) : NULL;
                g_stageDiag--;
                g_stageLastN = n;
                logf("[stage] ==== the engine's own sprite stack: %d sprite(s), "
                     "in the order it draws them (call #%u since this room "
                     "loaded) ====", n, g_stageCalls);
                if (envName)
                    logf("[stage]      this room's .env is \"%s\" -- entries "
                         "tagged .env carry its file", envName);
                else
                    logf("[stage]      stock room -- no .env, so no sprite "
                         "should carry one");
                for (i = 0; i < n && arr && region_rw(arr, (unsigned)n * 4);
                     i++) {
                    void *sp = arr[i];
                    const int *now, *was;
                    const char *dll, *base;
                    int isEnv, didMove;
                    if (!sp || !region_rw(sp, OFF_AlpoSprite_dllName + 0x100))
                        continue;
                    now = (const int *)((char *)sp + OFF_XSprite_drawRect);
                    was = (const int *)((char *)sp + OFF_XSprite_lastRect);
                    dll = (const char *)sp + OFF_AlpoSprite_dllName;
                    if (!str_bounded(dll, 0x100)) dll = "";
                    base = dll[0] ? path_basename(dll) : NULL;
                    isEnv = (base && envBase && _stricmp(base, envBase) == 0);
                    didMove = (now[0] != was[0] || now[1] != was[1]);
                    if (didMove) moved++;
                    if (isEnv) envCount++;
                    if (!base) noFile++;
                    logf("[stage]  %2d. %-28s now %4d,%4d..%4d,%4d   was "
                         "%4d,%4d..%4d,%4d%s%s", i,
                         base ? base : "(no file)",
                         now[0], now[1], now[2], now[3],
                         was[0], was[1], was[2], was[3],
                         isEnv ? "   .env" : "",
                         didMove ? "   MOVED" : "");
                }
                logf("[stage]      of %d: %d from this .env, %d with no file, "
                     "%d moved.  Q3: this is DrawSprites call #%u -- watch "
                     "whether it climbs ~1 per displayed frame (the whole "
                     "frame) or in bursts (one pass of several).",
                     n, envCount, noFile, moved, g_stageCalls);
                logf("[stage]      Q1 baby so far this room: %s%s%s",
                     g_q1BabyNested ? "drew NESTED in a hosting toy"
                                    : "",
                     (g_q1BabyNested && g_q1BabyOwn) ? " and " : "",
                     g_q1BabyOwn ? "drew at stage TOP LEVEL (her own entry)"
                                 : (g_q1BabyNested ? "" : "no baby drawn yet"));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stageDiag = 0;
        logf("[stage] exception 0x%08X reading the sprite vector -- not read "
             "again this session.", GetExceptionCode());
    }
    g_stackArr = NULL;
    g_stackN = 0;
    if (vec && region_rw((void *)vec, 8)) {
        void **arr = *(void ***)vec;
        int n = ((const int *)vec)[1];
        if (arr && n > 0 && n < 4096 && region_rw(arr, (unsigned)n * 4)) {
            g_stackArr = arr;
            g_stackN = n;
        }
    }
    layers_follow_stack();
    g_origDrawSprites(self, NULL, vec);
    if (g_stackN > 0) {
        int top = g_noPostBand ? (g_stackN + 1) * Z_PER_SPRITE : Z_POST_STACK;
        if (g_layerZ < top) g_layerZ = top;
    }
    g_stackArr = NULL;
    g_stackN = 0;
}

typedef void(__fastcall *LoadTilePort_t)(void *self, void *edx, void *film,
                                         int replace);
typedef void(__fastcall *KillTilePort_t)(void *self, void *edx);
static LoadTilePort_t g_origLoadTilePort = NULL;
static KillTilePort_t g_origKillTilePort = NULL;

static void __fastcall hook_LoadTilePort(void *self, void *edx, void *film,
                                         int replace)
{
    (void)edx;
    g_tilePortLoads++;
    if (g_tilePortLoads <= 8)
        logf("[stage/tileport] LoadTilePort #%u this room (film=0x%08X, "
             "replace=%d) -- the room's background is (re)loaded as a Filmstrip",
             g_tilePortLoads, (unsigned)film, replace);
    g_origLoadTilePort(self, NULL, film, replace);
}

static void __fastcall hook_KillTilePort(void *self, void *edx)
{
    (void)edx;
    g_tilePortKills++;
    if (g_tilePortKills <= 8)
        logf("[stage/tileport] KillTilePort #%u this room -- the tile port is "
             "torn down (after %u load(s))", g_tilePortKills, g_tilePortLoads);
    g_origKillTilePort(self, NULL);
}

static void stage1_room_reset(void)
{
    g_stageLastN = -1;
    g_stageDiag = 2;
    g_stageCalls = 0;
    g_tilePortLoads = 0;
    g_tilePortKills = 0;
    g_q1BabyNested = 0;
    g_q1BabyOwn = 0;
    layers_reset();
}

static void __fastcall hook_Area_LoadBackground(void *self, void *edx)
{
    (void)edx;
    g_filmBindN = 0;
    g_filmPendN = 0;
    g_filmBracket = 1;
    stage1_room_reset();
    g_origAreaLoadBg(self, NULL);
    g_filmBracket = 0;
    g_filmPendN = 0;
    if (g_renderDisabled || g_propsOff) return;
    __try {
        scene_clear("a stock room");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_sceneOwner = 0;
        logf("[playscene] exception 0x%08X leaving a room -- the stock palette "
             "stands", GetExceptionCode());
    }
}

static void __fastcall hook_DownloadArea_LoadBackground(void *self, void *edx)
{
    (void)edx;
    g_filmBindN = 0;
    g_filmPendN = 0;
    g_filmBracket = 1;
    stage1_room_reset();
    g_origDlAreaLoadBg(self, NULL);
    g_filmBracket = 0;
    if (g_renderDisabled || g_propsOff) { g_filmPendN = 0; return; }
    __try {
        scene_set(self);
        if (g_sceneOwner > 0 && g_filmPendN > 0)
            film_bind_pending(g_sceneOwner, "this room's .env");
        g_filmPendN = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_sceneOwner = 0;
        logf("[playscene] exception 0x%08X reading a room's palette -- it "
             "renders stock", GetExceptionCode());
    }
}

typedef void(__fastcall *XCopyBits_t)(void *self, void *edx, void *src,
                                      const int *srcRect, const int *dstRect,
                                      int brush);
static XCopyBits_t g_origXCopyBits = NULL;
static int g_blitDiagLeft = 24;
static int g_topologyLogged = 0;

#define MIN_CLAIM_PX 48
#define MIN_TOY_CLAIM_PX 4
#define MIN_DENSE_PX 8
static unsigned g_statPresents = 0, g_statCaptured = 0, g_statPainted = 0, g_statLast = 0;
static int g_oversizeDiag = 8;

static void retire_capture(int slot)
{
    int i;

    layers_drop_all_of_owner(slot);

    for (i = 0; i < MAX_PORTS; i++) {
        unsigned char *o = g_planes[i].plane, *f = g_planes[i].frame;
        unsigned n = g_planes[i].size, k;
        if (!g_planes[i].port || !o || !f) continue;
        if (slot == 0) {
            memset(f, 0, n);
            continue;
        }
        for (k = 0; k < n; k++)
            if (o[k] == (unsigned char)slot) f[k] = 0;
    }

    if (slot > 0 && slot < MAX_OWNERS) {
        g_ownerRectSet[slot] = 0;
        g_ownerDrawnIn[slot] = 0;
        g_ownerMovedIn[slot] = 0;
    } else if (slot == 0) {
        memset(g_ownerRectSet, 0, sizeof(g_ownerRectSet));
        memset(g_ownerDrawnIn, 0, sizeof(g_ownerDrawnIn));
        memset(g_ownerMovedIn, 0, sizeof(g_ownerMovedIn));
    }
}

static HDC g_overlayDC = NULL;
static HBITMAP g_overlayBmp = NULL;
static unsigned *g_overlayBits = NULL;
static int g_overlayW = 0, g_overlayH = 0;
static int g_stockLutReady = 0;

#define BP_IMAGE_SIZE   0x0037B000u
#define BP_TIMESTAMP    0x6ACA1FC0u
#define BP_RVA_STATE    0x0036D000u
#define BP_RVA_APPLY    0x0036B200u
#define BP_LEN_APPLY    274
#define BP_HASH_APPLY   0x093C094895F79974ULL
#define BP_RVA_LUTWRITE 0x0036B800u
#define BP_LEN_LUTWRITE 137
#define BP_HASH_LUTWRITE 0xA3BA519B631DCEB6ULL
#define BP_RVA_SELECT   0x0036B900u
#define BP_LEN_SELECT   115
#define BP_HASH_SELECT  0xAD7119EA1E738EE9ULL
#define BP_STATE_NIGHT  0x00
#define BP_STATE_SETDIB 0x28
#define BP_STATE_SETPAL 0x2C
#define BP_STATE_TABLE  0x100

typedef int  (WINAPI *BpSetDib_t)(HDC, UINT, UINT, const RGBQUAD *);
typedef UINT (WINAPI *BpSetPal_t)(HPALETTE, UINT, UINT, const PALETTEENTRY *);

static struct {
    unsigned char *state;
    BpSetDib_t realDib;
    BpSetPal_t realPal;
    unsigned lutTaken, dibTaken, palTaken;
    unsigned lutPassed, dibPassed, palPassed;
    unsigned refused;
} g_bp;

static unsigned __int64 bp_fnv64(const unsigned char *p, size_t n)
{
    unsigned __int64 h = 0xCBF29CE484222325ULL;
    while (n--) { h ^= *p++; h *= 0x100000001B3ULL; }
    return h;
}

static int bp_owns_display(void)
{
    int d = 0;
    __try { d = engine_depth(); } __except (EXCEPTION_EXECUTE_HANDLER) { d = 0; }
    return !g_renderDisabled && (d == 0x20 || d == 0x18 || d == 0x10);
}

static int bp_night_table(unsigned out[256])
{
    const unsigned char *t;
    int i;

    if (!g_bp.state) return 0;
    if (!region_readable(g_bp.state, BP_STATE_TABLE + 0x400)) return 0;
    if (*(const volatile unsigned *)(g_bp.state + BP_STATE_NIGHT) == 0) return 0;
    t = g_bp.state + BP_STATE_TABLE;
    for (i = 0; i < 256; i++)
        out[i] = ((unsigned)t[i * 4 + 2] << 16) | ((unsigned)t[i * 4 + 1] << 8) |
                 t[i * 4 + 0];
    return 1;
}

static int WINAPI bp_SetDIBColorTable(HDC dc, UINT first, UINT n, const RGBQUAD *c)
{
    if (bp_owns_display()) {
        if (++g_bp.dibTaken == 1)
            logf("[palette] Babyz+'s first write into a bitmap's colour table "
                 "was taken: the engine's bitmaps keep the engine's colours "
                 "while Brightz paints.");
        return (int)n;
    }
    g_bp.dibPassed++;
    return g_bp.realDib ? g_bp.realDib(dc, first, n, c) : 0;
}

static UINT WINAPI bp_SetPaletteEntries(HPALETTE pal, UINT first, UINT n,
                                        const PALETTEENTRY *e)
{
    if (bp_owns_display()) {
        if (++g_bp.palTaken == 1)
            logf("[palette] Babyz+'s first write into the display palette was "
                 "taken.");
        return n;
    }
    g_bp.palPassed++;
    return g_bp.realPal ? g_bp.realPal(pal, first, n, e) : 0;
}

static void __cdecl bp_LutWrite(void)
{
    __try {
        if (bp_owns_display()) {
            if (++g_bp.lutTaken == 1)
                logf("[palette] Babyz+'s first write into the engine's colour "
                     "LUT was taken: Brightz's game palette is Babyz+'s table "
                     "while it is night, and the LUT stays the engine's.");
            return;
        }
        g_bp.lutPassed++;
        if (g_bp.state && region_readable(g_bp.state, BP_STATE_TABLE + 0x400) &&
            *(const volatile unsigned *)(g_bp.state + BP_STATE_NIGHT) != 0)
            lut_store(g_bp.state + BP_STATE_TABLE);
        else
            lut_store((const unsigned char *)BZ(VA_bmiColors));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static int bp_known_build(HMODULE mod, const char **why)
{
    const unsigned char *b = (const unsigned char *)mod;
    const IMAGE_DOS_HEADER *dh = (const IMAGE_DOS_HEADER *)b;
    const IMAGE_NT_HEADERS32 *nh;

    *why = "its headers cannot be read";
    if (!region_readable(b, sizeof(IMAGE_DOS_HEADER)) || dh->e_magic != IMAGE_DOS_SIGNATURE)
        return 0;
    nh = (const IMAGE_NT_HEADERS32 *)(b + dh->e_lfanew);
    if (!region_readable(nh, sizeof(IMAGE_NT_HEADERS32)) ||
        nh->Signature != IMAGE_NT_SIGNATURE)
        return 0;
    *why = "its size or build time is not v0.4.1's";
    if (nh->OptionalHeader.SizeOfImage != BP_IMAGE_SIZE ||
        nh->FileHeader.TimeDateStamp != BP_TIMESTAMP)
        return 0;
    *why = "its palette routines are not v0.4.1's";
    if (!region_readable(b + BP_RVA_APPLY, BP_LEN_APPLY) ||
        !region_readable(b + BP_RVA_LUTWRITE, BP_LEN_LUTWRITE) ||
        !region_readable(b + BP_RVA_SELECT, BP_LEN_SELECT) ||
        !region_readable(b + BP_RVA_STATE, BP_STATE_TABLE + 0x400))
        return 0;
    if (bp_fnv64(b + BP_RVA_APPLY, BP_LEN_APPLY) != BP_HASH_APPLY ||
        bp_fnv64(b + BP_RVA_LUTWRITE, BP_LEN_LUTWRITE) != BP_HASH_LUTWRITE ||
        bp_fnv64(b + BP_RVA_SELECT, BP_LEN_SELECT) != BP_HASH_SELECT)
        return 0;
    *why = "";
    return 1;
}

static void bp_take_over(void)
{
    HMODULE mod;
    unsigned char *b, *state;
    BpSetDib_t realDib;
    BpSetPal_t realPal;
    const char *why = "";

    if (g_bp.state) return;
    mod = GetModuleHandleA("Babyz+.toy");
    if (!mod) return;
    if (g_noNightRoute) {
        g_bp.refused++;
        logf("_NoNightRoute found -- Babyz+'s night palette goes into the "
             "engine's tables as it always did, and Brightz follows the "
             "engine's colour LUT. Delete the file to take it in.");
        return;
    }
    if (!bp_known_build(mod, &why)) {
        g_bp.refused++;
        logf("[palette] Babyz+ is loaded, but %s -- its night is left exactly "
             "as it is, and Brightz follows the engine's colour LUT.", why);
        return;
    }
    b = (unsigned char *)mod;
    state = b + BP_RVA_STATE;
    realDib = *(BpSetDib_t *)(state + BP_STATE_SETDIB);
    realPal = *(BpSetPal_t *)(state + BP_STATE_SETPAL);
    if (!realDib || !realPal || !region_readable((const void *)realDib, 1) ||
        !region_readable((const void *)realPal, 1)) {
        g_bp.refused++;
        logf("[palette] Babyz+ has not found the GDI calls it puts its night in "
             "with -- its night is left exactly as it is, and Brightz follows "
             "the engine's colour LUT.");
        return;
    }
    g_bp.realDib = realDib;
    g_bp.realPal = realPal;
    *(BpSetDib_t *)(state + BP_STATE_SETDIB) = bp_SetDIBColorTable;
    *(BpSetPal_t *)(state + BP_STATE_SETPAL) = bp_SetPaletteEntries;
    if (!install_jmp(b + BP_RVA_LUTWRITE, (void *)bp_LutWrite, 5)) {
        *(BpSetDib_t *)(state + BP_STATE_SETDIB) = realDib;
        *(BpSetPal_t *)(state + BP_STATE_SETPAL) = realPal;
        g_bp.realDib = NULL;
        g_bp.realPal = NULL;
        g_bp.refused++;
        logf("[palette] Babyz+'s colour LUT write could not be taken in -- its "
             "night is left exactly as it is, and Brightz follows the engine's "
             "colour LUT.");
        return;
    }
    g_bp.state = state;
    logf("[palette] Babyz+'s night is taken in: its three palette writes (the "
         "engine's colour LUT, a bitmap's colour table, the display palette) "
         "land in Brightz while Brightz paints the display, and the table it "
         "was putting in is the game's palette for as long as it is night. The "
         "engine's own tables are left to the engine.");
}

static const char *g_defaultSource = "the engine's table";

static void live_default_table(unsigned out[256])
{
    const unsigned char *c = (const unsigned char *)BZ(VA_bmiColors);
    const void *const *lutp = (const void *const *)BZ(VA_hicolorLUTPtr);
    const void *lut = NULL;
    int depth = engine_depth(), i;

    if (!g_nightScene && !g_nightRest && bp_night_table(out)) {
        g_defaultSource = "Babyz+'s night table";
        return;
    }
    g_defaultSource = "the engine's table";
    if (region_readable(lutp, sizeof(void *))) lut = *lutp;
    if (lut && (depth == 0x20 || depth == 0x18) && region_readable(lut, 256 * 4)) {
        for (i = 0; i < 256; i++) out[i] = ((const unsigned *)lut)[i] & 0x00FFFFFFu;
        return;
    }
    if (lut && depth == 0x10 && region_readable(lut, 256 * 2)) {
        for (i = 0; i < 256; i++) {
            unsigned v = ((const unsigned short *)lut)[i];
            unsigned r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
            unsigned bmi = ((unsigned)c[i * 4 + 2] << 16) | ((unsigned)c[i * 4 + 1] << 8) |
                           c[i * 4 + 0];
            unsigned short bmi555 = (unsigned short)(((bmi >> 9) & 0x7C00) |
                                                     ((bmi >> 6) & 0x03E0) |
                                                     ((bmi >> 3) & 0x001F));
            out[i] = (v == bmi555) ? bmi
                   : (((r << 3) | (r >> 2)) << 16) | (((g << 3) | (g >> 2)) << 8) |
                     ((b << 3) | (b >> 2));
        }
        return;
    }
    for (i = 0; i < 256; i++)
        out[i] = ((unsigned)c[i * 4 + 2] << 16) | ((unsigned)c[i * 4 + 1] << 8) |
                 c[i * 4 + 0];
}

static int g_defaultChangeDiag = 8;
static int g_defaultKnown = 0;
static unsigned g_defaultChanges = 0;

static void owners_follow_default(void)
{
    int s, i;

    for (s = 0; s < MAX_OWNERS; s++) {
        Owner *o = &g_owners[s];
        if (!o->used) continue;
        for (i = 0; i < 256; i++)
            if (!o->recolour[i]) o->day32[i] = g_stockDay[i];
        owner_show(o);
    }
}

static void refresh_live_default(void)
{
    unsigned now[256];
    int i, n = 0;

    live_default_table(now);
    for (i = 0; i < 256; i++) n += now[i] != g_stockDay[i];
    if (!n) return;
    memcpy(g_stockDay, now, sizeof(now));
    stock_show();
    owners_follow_default();
    if (!g_defaultKnown) {
        g_defaultKnown = 1;
        return;
    }
    g_defaultChanges++;
    if (g_defaultChangeDiag > 0) {
        g_defaultChangeDiag--;
        logf("[palette] the game's own palette changed (%d of 256 entries), "
             "now %s -- every colour a Brightz palette does not recolour "
             "follows it; the ones it does recolour stay as authored", n,
             g_defaultSource);
    }
}

static void rebuild_stock_lut(void)
{
    refresh_live_default();
}

static const unsigned *scene_lut32(void)
{
    if (!g_sceneOwner || !g_owners[g_sceneOwner].used)
        return g_stockRoom;
    return g_owners[g_sceneOwner].lut32;
}

static int ensure_overlay(int w, int h)
{
    BITMAPINFO bi;

    if (g_overlayBits && w <= g_overlayW && h <= g_overlayH) return 1;
    if (w < g_overlayW) w = g_overlayW;
    if (h < g_overlayH) h = g_overlayH;

    if (g_overlayBmp) { DeleteObject(g_overlayBmp); g_overlayBmp = NULL; }
    if (!g_overlayDC) {
        g_overlayDC = CreateCompatibleDC(NULL);
        if (!g_overlayDC) return 0;
    }

    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    g_overlayBmp = CreateDIBSection(g_overlayDC, &bi, DIB_RGB_COLORS,
                                    (void **)&g_overlayBits, NULL, 0);
    if (!g_overlayBmp || !g_overlayBits) { g_overlayBits = NULL; return 0; }
    SelectObject(g_overlayDC, g_overlayBmp);
    g_overlayW = w;
    g_overlayH = h;
    if (g_blitDiagLeft > 0) logf("overlay surface is now %dx%d (32bpp)", w, h);
    return 1;
}

static unsigned g_statScenePx = 0;
static void brightz_rollup(void)
{
    int li2, live = 0;
    for (li2 = 0; li2 < g_layerCount; li2++)
        if (g_layers[li2].used) live++;
    logf("[layers] %d of %d slots live (high-water %d of %d); %u refused for "
         "a full table", live, g_layerCount, g_layerCount, MAX_LAYERS,
         g_layerRefused);
        logf("[display] %u present(s) reached the screen from OUR composite "
         "alone -- the engine's blit suppressed. %u fell back to the "
         "engine because the composite could not build the frame; a "
         "fallback is a frame in the engine's colours, and the reason is "
         "logged where it happened -- except %u whose rect lay wholly off "
         "the port, with nothing in view. %u composited present(s) were over "
         "%d px.", g_oursOnly, g_engineFallback, g_fallbackOffPort,
         g_bigComposites, (int)MAX_DIFF_PX);
    logf("[palette] %u layer px painted with NO OWNER AT ALL. Every "
         "sprite is supposed to have one -- its own, or the Babyz palette "
         "-- so anything but zero here is a sprite still escaping the "
         "rule.", g_ownerlessPx);
    if (g_bp.state)
        logf("[palette] Babyz+'s night: %u colour LUT write(s), %u bitmap "
             "colour-table write(s) and %u display-palette write(s) taken by "
             "Brightz; %u, %u and %u let through because Brightz was not "
             "painting. The game's palette now reads %s.",
             g_bp.lutTaken, g_bp.dibTaken, g_bp.palTaken, g_bp.lutPassed,
             g_bp.dibPassed, g_bp.palPassed, g_defaultSource);
    if (g_nightChanges)
        logf("[night] now: the playscene %d%%, everything else %d%%, tint "
             "%06X; told %u change(s) so far.", g_nightScene, g_nightRest,
             g_nightTint, g_nightChanges);
    logf("[census] FILMSTRIPS: %u draw(s), %u got a layer, %u had nothing to "
         "draw on the port. Refused: %u our own re-entry, %u not a drawing "
         "port, %u geometry, %u over the %d px cap, %u out of bounds, %u no "
         "owner slot, %u no scratch buffer.",
         g_fsDraws, g_fsLayers, g_fsNothing, g_fsBailNest, g_fsBailArgs,
         g_fsBailGeom, g_fsBailTooBig, (int)MAX_DIFF_PX, g_fsBailBounds, g_fsBailOwner,
         g_fsBailNoBuf);
    logf("[census] STAGE SPRITES: %u draw(s), %u got a layer. Refused: %u "
         "no palette anywhere in the scene, %u nested, %u geometry, %u "
         "NOT SAFE TO KEY -- that last number is sprites the composite "
         "paints through the room's table because nothing recorded them.",
         g_sdDraws, g_sdLayers, g_sdNoPalette, g_sdNested, g_sdBailGeom,
         g_sdNotExact);
    logf("[sprite] %u layer(s) released because the sprite that made them "
         "drew again, %u of those somewhere else entirely.",
         g_srcDrops, g_srcMoved);
    logf("[layers] %u px a draw wrote over its own nested layers (text over "
         "tiles) went back to the draw; %u layer z(s) re-based onto their "
         "sprite's present slot; %u baby layer(s) cleared where the engine "
         "restored the room (a baby who left); %u bar draw(s) banded above "
         "every other sprite; %u layer(s) left alone by a draw of another "
         "sprite in the same palette.",
         g_overwrittenPx, g_zRebased, g_babyDirtyCleared, g_uiBanded,
         g_dropGuarded);
    logf("[palette] %d picture(s) are bound to a file's palette; %u draw(s) "
         "used that binding instead of falling back to the Babyz palette.",
         g_filmBindN, g_filmBoundHits);
    logf("[orphan] %u filmstrip draw(s) had no sprite to inherit a palette "
         "from and took the Babyz palette; %u distinct filmstrip(s) among "
         "them. If a playscene's own art is in that number, its palette is "
         "not reaching it.", g_orphanFilm, g_orphanSeen);
}

static unsigned *g_dumpPix;
static int dump_fit(unsigned need);
static void trace_dir(char *out, unsigned n);

static int composite_frame(void *srcPort, const int *srcRect,
                           const int *dstRect)
{
    HDC dstDC = *(HDC *)BZ(VA_theirScreenDC);
    unsigned char *bits;
    unsigned base;
    int w, h, rowAdv, stride, x, y, li, n;
    int order[MAX_LAYERS], frameRow, frameCol;
    const unsigned *roomLut;
    unsigned char *hits = NULL;
    static unsigned s_measureSeq = 0;
    int measure;

    if (!dstDC || !srcPort || !srcRect || !dstRect) {
        if (g_bailDiag > 0) { g_bailDiag--;
            logf("[composite] BAILED: dstDC=%p port=%p src=%p dst=%p",
                 (void *)dstDC, srcPort, (void *)srcRect, (void *)dstRect); }
        return 0;
    }
    bits = PORT_BITS8(srcPort);
    if (!bits) {
        if (g_bailDiag > 0) { g_bailDiag--;
            logf("[composite] BAILED: the port has no 8-bit plane"); }
        return 0;
    }

    if (!port_geometry(srcPort, srcRect, &base, &w, &h, &rowAdv)) {
        if (g_bailDiag > 0) { g_bailDiag--;
            logf("[composite] BAILED: %d,%d..%d,%d does not lie inside the "
                 "%dx%d port (origin %d,%d, %d bytes)",
                 srcRect[0], srcRect[1], srcRect[2], srcRect[3],
                 PORT_WIDTH(srcPort), PORT_HEIGHT(srcPort),
                 PORT_ORIGIN_X(srcPort), PORT_ORIGIN_Y(srcPort),
                 PORT_NUMBYTES(srcPort)); }
        return 0;
    }
    if (w <= 0 || h <= 0 || !ensure_overlay(w, h)) {
        if (g_bailDiag > 0) { g_bailDiag--;
            logf("[composite] BAILED: %dx%d, overlay surface refused", w, h); }
        return 0;
    }
    stride = w + rowAdv;
    frameRow = (int)(base / (unsigned)stride);
    frameCol = (int)(base % (unsigned)stride);

    rebuild_stock_lut();
    g_stockLutReady = 1;

    layers_dirty_rect(base, w, h, stride);
    roomLut = scene_lut32();

    for (y = 0; y < h; y++) {
        size_t off = (size_t)base + (size_t)y * stride;
        const unsigned char *src = bits + off;
        unsigned *out = g_overlayBits + (size_t)(h - 1 - y) * g_overlayW;
        for (x = 0; x < w; x++) out[x] = roomLut[src[x]];
    }

    g_bgOwnPainted = 0;
    if (g_bgOwnPx && !g_noBgOwn && srcPort == g_bgOwnPort && g_bgOwn &&
        g_bgOwnRow1 >= g_bgOwnRow0) {
        const unsigned *luts[256];
        unsigned char known[256];
        int y0 = g_bgOwnRow0 > frameRow ? g_bgOwnRow0 - frameRow : 0;
        int y1 = g_bgOwnRow1 < frameRow + h - 1 ? g_bgOwnRow1 - frameRow
                                                 : h - 1;
        int x0 = g_bgOwnCol0 > frameCol ? g_bgOwnCol0 - frameCol : 0;
        int x1 = g_bgOwnCol1 < frameCol + w - 1 ? g_bgOwnCol1 - frameCol
                                                 : w - 1;
        const __m128i zero = _mm_setzero_si128();
        memset(known, 0, sizeof(known));
        for (y = y0; y <= y1; y++) {
            size_t off = (size_t)base + (size_t)y * stride;
            const unsigned char *src = bits + off, *own;
            unsigned *out = g_overlayBits + (size_t)(h - 1 - y) * g_overlayW;
            if (off + (size_t)w > (size_t)g_bgOwnCap) break;
            own = g_bgOwn + off;
            for (x = x0; x <= x1; x++) {
                unsigned v;
                if (x + 16 <= x1 + 1 &&
                    K_BITS(_mm_cmpeq_epi8(K_LOAD(own + x), zero)) == 0xFFFFu) {
                    x += 15;
                    continue;
                }
                v = own[x];
                if (!v) continue;
                if (!known[v]) {
                    known[v] = 1;
                    luts[v] = NULL;
                    if (v == BGOWN_STOCK) {
                        luts[v] = g_stockLut;
                    } else if (v < MAX_OWNERS && g_owners[v].used &&
                               g_owners[v].kind == OWNER_TOY) {
                        luts[v] = g_owners[v].lut32;
                        g_owners[v].lastUsed = ++g_ownerClock;
                    }
                }
                if (!luts[v]) continue;
                out[x] = luts[v][src[x]];
                g_bgOwnPainted++;
            }
        }
        if (g_bgOwnPainted && g_bgOwnDiag > 0) {
            g_bgOwnDiag--;
            logf("[shelf] %u px of the background went up in a toy's own "
                 "palette, not the room's (%u px of it are a shelf toy's, in "
                 "rows %d..%d, columns %d..%d of the port's plane).",
                 g_bgOwnPainted, g_bgOwnPx, g_bgOwnRow0, g_bgOwnRow1,
                 g_bgOwnCol0, g_bgOwnCol1);
        }
    }

    measure = g_uncapDiag > 0 && (unsigned)w * (unsigned)h <= MAX_DIFF_PX &&
              (g_noFastScan || (s_measureSeq++ % 16) == 0);
    if (measure && g_cmpHitCap < (unsigned)(w * h)) {
        if (g_cmpHit) VirtualFree(g_cmpHit, 0, MEM_RELEASE);
        g_cmpHit = (unsigned char *)VirtualAlloc(NULL, (size_t)w * h,
                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        g_cmpHitCap = g_cmpHit ? (unsigned)(w * h) : 0;
    }
    if (measure && g_cmpHitCap >= (unsigned)(w * h)) {
        memset(g_cmpHit, 0, (size_t)w * h);
        hits = g_cmpHit;
    }

    if (g_edgeDiag > 0) {
        for (li = 0; li < g_layerCount; li++) {
            Layer *ly = &g_layers[li];
            int per = 0, cov = 0, k;
            if (!ly->used || !ly->cov || ly->w < 4 || ly->h < 4) continue;
            for (k = 0; k < ly->w; k++) {
                per += 2;
                if (ly->cov[k]) cov++;
                if (ly->cov[(size_t)(ly->h - 1) * ly->w + k]) cov++;
            }
            for (k = 1; k < ly->h - 1; k++) {
                per += 2;
                if (ly->cov[(size_t)k * ly->w]) cov++;
                if (ly->cov[(size_t)k * ly->w + ly->w - 1]) cov++;
            }
            if (per > 0 && cov * 100 / per >= 80) {
                g_edgeDiag--;
                logf("[edge] layer %d owner %d (%s) covers %d%% of its own "
                     "PERIMETER (%d of %d) in a %dx%d rect -- that border is "
                     "a box around the sprite", li, ly->owner,
                     (ly->owner > 0 && ly->owner < MAX_OWNERS &&
                      g_owners[ly->owner].used) ? g_owners[ly->owner].name
                                                : "stock",
                     cov * 100 / per, cov, per, ly->w, ly->h);
                break;
            }
        }
    }

    n = 0;
    for (li = 0; li < g_layerCount; li++) {
        Layer *ly = &g_layers[li];
        int j, lrow0, lcol0;
        if (!ly->used || !ly->cov || !ly->px || ly->stride != stride) continue;
        lrow0 = (int)(ly->base / (unsigned)stride);
        lcol0 = (int)(ly->base % (unsigned)stride);
        if (lcol0 + ly->w <= frameCol || lcol0 >= frameCol + w) continue;
        if (lrow0 + ly->h <= frameRow || lrow0 >= frameRow + h) continue;
        for (j = n; j > 0 &&
                    (g_layers[order[j - 1]].z > ly->z ||
                     (g_layers[order[j - 1]].z == ly->z &&
                      g_layers[order[j - 1]].seq > ly->seq)); j--)
            order[j] = order[j - 1];
        order[j] = li;
        n++;
    }

    for (li = 0; li < n; li++) {
        Layer *ly = &g_layers[order[li]];
        const Owner *o = (ly->owner > 0 && ly->owner < MAX_OWNERS &&
                          g_owners[ly->owner].used)
                             ? &g_owners[ly->owner] : NULL;
        int lrow = (int)(ly->base / (unsigned)stride);
        int lcol = (int)(ly->base % (unsigned)stride);
        const unsigned *lut = o ? o->lut32 : g_stockLut;
        int lx0 = frameCol - lcol > 0 ? frameCol - lcol : 0;
        int lx1 = frameCol + w - lcol < ly->w ? frameCol + w - lcol : ly->w;
        int ox0 = lcol + lx0 - frameCol, lyy;
        if (lx0 >= lx1) continue;
        if (ly->mirror > 0 && ly->mirror <= MAX_READBACK && !g_noMirrorFlip) {
            const MirrorShot *ms = &g_mirrors[ly->mirror - 1];
            if (ms->ok && ms->bits && ms->w == ly->w && ms->h == ly->h) {
                for (lyy = 0; lyy < ly->h; lyy++) {
                    int srcRow = lrow + lyy - frameRow;
                    int oy = h - 1 - srcRow, i;
                    const unsigned char *lc = ly->cov + (size_t)lyy * ly->w;
                    const unsigned *rp = ms->bits + (size_t)(ly->h - 1 - lyy) * ms->w;
                    unsigned *out;
                    if (oy < 0 || oy >= h) continue;
                    out = g_overlayBits + (size_t)oy * g_overlayW + ox0 - lx0;
                    for (i = lx0; i < lx1; i++)
                        if (lc[i]) { out[i] = rp[i]; g_mirrorPx++; }
                }
                continue;
            }
            g_mirrorNoShot++;
        }
        for (lyy = 0; lyy < ly->h; lyy++) {
            int srcRow = lrow + lyy - frameRow;
            int oy = h - 1 - srcRow;
            const unsigned char *lp = ly->px + (size_t)lyy * ly->w;
            const unsigned char *lc = ly->cov + (size_t)lyy * ly->w;
            unsigned *out, c;
            if (oy < 0 || oy >= h) continue;
            out = g_overlayBits + (size_t)oy * g_overlayW;
            {
                c = k_lut_row(out + ox0, lp + lx0, lc + lx0, lx1 - lx0, lut,
                              hits ? hits + (size_t)oy * w + ox0 : NULL);
                if (!o) g_ownerlessPx += c;
            }
        }
    }

    if (g_geomDiag > 0) {
        int sw2 = srcRect[2] - srcRect[0], sh2 = srcRect[3] - srcRect[1];
        int dw2 = dstRect[2] - dstRect[0], dh2 = dstRect[3] - dstRect[1];
        if (sw2 != dw2 || sh2 != dh2 || w != sw2 || h != sh2) {
            g_geomDiag--;
            logf("[geom] present src %d,%d..%d,%d (%dx%d)  dst %d,%d..%d,%d "
                 "(%dx%d)  composited %dx%d -- a mismatch here is a box on "
                 "screen", srcRect[0], srcRect[1], srcRect[2], srcRect[3],
                 sw2, sh2, dstRect[0], dstRect[1], dstRect[2], dstRect[3],
                 dw2, dh2, w, h);
        }
    }
    if (hits && g_bgCap &&
        g_bgStride == stride) {
        int bx0 = w, by0 = h, bx1 = -1, by1 = -1;
        unsigned n_unc = 0, n_nobg = 0;
        for (y = 0; y < h; y++) {
            size_t off = (size_t)base + (size_t)y * stride;
            const unsigned char *src = bits + off;
            int oy = h - 1 - y;
            if (off + (size_t)w > (size_t)g_bgCap) continue;
            for (x = 0; x < w; x++) {
                if (g_cmpHit[(size_t)oy * w + x]) continue;
                if (!g_bgCov[off + x]) { n_nobg++; continue; }
                if (src[x] == g_bgPx[off + x]) continue;
                n_unc++;
                if (x < bx0) bx0 = x;
                if (x > bx1) bx1 = x;
                if (oy < by0) by0 = oy;
                if (oy > by1) by1 = oy;
            }
        }
        if (n_unc > 64) {
            g_uncapDiag--;
            logf("[uncaptured] %u px the engine drew that NO layer covers, "
                 "inside %d,%d..%d,%d of a %dx%d present -- repainted through "
                 "the room's table, which is what a box is. %u more px had no "
                 "background to compare against.",
                 n_unc, bx0, by0, bx1, by1, w, h, n_nobg);
        }
    }
    if (g_compDumpLeft > 0) {
        char path[MAX_PATH], dir[MAX_PATH];
        trace_dir(dir, sizeof(dir));
        if (dir[0] && dump_fit((unsigned)(w * h))) {
            int py, px2;
            for (py = 0; py < h; py++)
                for (px2 = 0; px2 < w; px2++)
                    g_dumpPix[(size_t)py * w + px2] =
                        g_overlayBits[(size_t)py * g_overlayW + px2];
            _snprintf(path, sizeof(path) - 1,
                      "%s\\f%03u_z_COMPOSITE_%dx%d_at_%d_%d.png", dir,
                      (unsigned)g_frameId, w, h, dstRect[0], dstRect[1]);
            path[sizeof(path) - 1] = 0;
            bzpng_write(path, g_dumpPix, NULL, w, h);
            g_compDumpLeft--;
            logf("[composite] wrote %s", path);
        }
    }
    {
        int td = bzt_enter(BZT_SCREENBLIT, 0);
        BitBlt(dstDC, dstRect[0], dstRect[1], w, h, g_overlayDC, 0, 0,
               SRCCOPY);
        bzt_leave(td);
    }
    if (g_compositeDiag > 0) {
        g_compositeDiag--;
        logf("[composite] whole frame %dx%d from %d layer(s), one blit -- the "
             "room underneath, then each layer's own pixels through its own "
             "table, back to front", w, h, n);
    }
    if ((unsigned)w * (unsigned)h > MAX_DIFF_PX) {
        g_bigComposites++;
        if (g_bigDiag > 0) {
            g_bigDiag--;
            logf("[composite] %d,%d..%d,%d is %d px and went up in its own "
                 "palettes, %d layer(s) -- over %d px used to be left to the "
                 "engine, in the game's colours", srcRect[0], srcRect[1],
                 srcRect[2], srcRect[3], w * h, n, (int)MAX_DIFF_PX);
        }
    }
    return w * h;
}

static unsigned *g_dumpPix = NULL;
static unsigned char *g_dumpAlpha = NULL;
static unsigned g_dumpCap = 0;

static int dump_fit(unsigned need)
{
    if (g_dumpCap >= need) return 1;
    if (g_dumpPix) VirtualFree(g_dumpPix, 0, MEM_RELEASE);
    if (g_dumpAlpha) VirtualFree(g_dumpAlpha, 0, MEM_RELEASE);
    g_dumpPix = (unsigned *)VirtualAlloc(NULL, (SIZE_T)need * 4,
                                         MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_dumpAlpha = (unsigned char *)VirtualAlloc(NULL, need,
                                                MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_dumpCap = (g_dumpPix && g_dumpAlpha) ? need : 0;
    return g_dumpCap != 0;
}

static void trace_dir(char *out, unsigned n)
{
    _snprintf(out, n - 1, "%s\\Resource\\Brightz\\trace", g_gameDir);
    out[n - 1] = 0;
    CreateDirectoryA(out, NULL);
}

static void safe_name(char *out, unsigned n, const char *src)
{
    unsigned i = 0;
    if (!src) src = "none";
    while (src[i] && i < n - 1) {
        char c = src[i];
        out[i] = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9')) ? c : '_';
        i++;
    }
    out[i] = 0;
}

static void buf_dump(const unsigned char *bits, int w, int h, int stride,
                     unsigned base, const char *tag, unsigned frame)
{
    char dir[MAX_PATH], path[MAX_PATH];
    int x, y;

    if (!bits || w <= 0 || h <= 0 || w > 4096 || h > 4096) return;
    if (!dump_fit((unsigned)w * (unsigned)h)) return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            g_dumpPix[(size_t)y * w + x] =
                g_stockLut[bits[base + (size_t)(h - 1 - y) * stride + x]];
            g_dumpAlpha[(size_t)y * w + x] = 255;
        }
    trace_dir(dir, sizeof(dir));
    _snprintf(path, sizeof(path) - 1, "%s\\f%03u_%s.png", dir, frame, tag);
    path[sizeof(path) - 1] = 0;
    bzpng_write(path, g_dumpPix, g_dumpAlpha, w, h);
    logf("[trace] DUMP  %s", path);
}

static void trace_clean(void)
{
    char dir[MAX_PATH], pat[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int n = 0;

    trace_dir(dir, sizeof(dir));
    _snprintf(pat, sizeof(pat) - 1, "%s\\*.png", dir);
    pat[sizeof(pat) - 1] = 0;
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        _snprintf(path, sizeof(path) - 1, "%s\\%s", dir, fd.cFileName);
        path[sizeof(path) - 1] = 0;
        if (DeleteFileA(path)) n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (n) logf("[trace] cleared %d picture(s) from a previous run", n);
}

static void layer_dump(const Layer *ly, int slot, unsigned frame)
{
    char dir[MAX_PATH], path[MAX_PATH];
    const Owner *o;
    unsigned need;
    int x, y;

    if (!ly->used || ly->w <= 0 || ly->h <= 0 || !ly->px || !ly->cov) return;
    need = (unsigned)ly->w * (unsigned)ly->h;
    if (!dump_fit(need)) return;
    o = (ly->owner > 0 && g_owners[ly->owner].used) ? &g_owners[ly->owner]
                                                    : NULL;
    for (y = 0; y < ly->h; y++)
        for (x = 0; x < ly->w; x++) {
            size_t k = (size_t)y * (size_t)ly->w + (size_t)x;
            size_t d = (size_t)(ly->h - 1 - y) * (size_t)ly->w + (size_t)x;
            if (ly->cov[k]) {
                g_dumpPix[d] = o ? o->lut32[ly->px[k]]
                                 : g_stockLut[ly->px[k]];
                g_dumpAlpha[d] = 255;
            } else {
                g_dumpPix[d] = 0;
                g_dumpAlpha[d] = 0;
            }
        }
    trace_dir(dir, sizeof(dir));
    {
        char nm[64];
        safe_name(nm, sizeof(nm),
                  (ly->owner > 0 && g_owners[ly->owner].used)
                      ? g_owners[ly->owner].name : "stock");
        _snprintf(path, sizeof(path) - 1,
                  "%s\\f%03u_layer%02d_seq%02u_own%03d_%s.png",
                  dir, frame, slot, ly->seq, ly->owner, nm);
    }
    path[sizeof(path) - 1] = 0;
    bzpng_write(path, g_dumpPix, g_dumpAlpha, ly->w, ly->h);
    {
        unsigned hist[256];
        int top[5], n = 0, k, j;
        char buf[96];
        memset(hist, 0, sizeof(hist));
        for (y = 0; y < ly->h; y++)
            for (x = 0; x < ly->w; x++) {
                size_t k2 = (size_t)y * (size_t)ly->w + (size_t)x;
                if (ly->cov[k2]) hist[ly->px[k2]]++;
            }
        for (k = 0; k < 256; k++) {
            if (!hist[k]) continue;
            for (j = n; j > 0 && hist[top[j - 1]] < hist[k]; j--)
                if (j < 5) top[j] = top[j - 1];
            if (j < 5) top[j] = k;
            if (n < 5) n++;
        }
        buf[0] = 0;
        for (k = 0; k < n; k++)
            _snprintf(buf + strlen(buf), sizeof(buf) - 1 - strlen(buf),
                      " %d=%u", top[k], hist[top[k]]);
        buf[sizeof(buf) - 1] = 0;
        logf("[trace] LAYER seq %2u owner %3d  %6u px  box(%d,%d %dx%d)  "
             "base %u stride %d  \"%s\"  indices:%s",
             ly->seq, ly->owner, ly->npx, ly->l, ly->t, ly->w, ly->h,
             ly->base, ly->stride,
             (ly->owner > 0 && g_owners[ly->owner].used)
                 ? g_owners[ly->owner].name : "stock", buf);
    }
}

static void scene_dump(void *port, const char *tag, unsigned frame)
{
    char dir[MAX_PATH], path[MAX_PATH];
    const unsigned char *bits;
    int w, h, x, y;

    if (!port) return;
    bits = PORT_BITS8(port);
    w = PORT_ROWBYTES(port);
    h = PORT_HEIGHT(port);
    if (!bits || w <= 0 || h <= 0 || w > 4096 || h > 4096) return;
    if (!dump_fit((unsigned)w * (unsigned)h)) return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            g_dumpPix[(size_t)y * w + x] =
                g_stockLut[bits[(size_t)(h - 1 - y) * w + x]];
            g_dumpAlpha[(size_t)y * w + x] = 255;
        }
    trace_dir(dir, sizeof(dir));
    _snprintf(path, sizeof(path) - 1, "%s\\f%03u_%s.png", dir, frame, tag);
    path[sizeof(path) - 1] = 0;
    bzpng_write(path, g_dumpPix, g_dumpAlpha, w, h);
}

static void who_dump(unsigned frame, const char *who)
{
    char dir[MAX_PATH], path[MAX_PATH], nm[64];
    int x, y, w = g_clothW, h = g_clothH;

    if (g_traceLeft <= 0 || !g_clothWho || !g_clothMask) return;
    if (w <= 0 || h <= 0 || !dump_fit((unsigned)w * (unsigned)h)) return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            size_t src = (size_t)(h - 1 - y) * w + x;
            size_t dst = (size_t)y * w + x;
            unsigned char mk = g_clothMask[src], wh = g_clothWho[src];
            if (mk == BZ_COVER_NONE) {
                g_dumpPix[dst] = 0;
                g_dumpAlpha[dst] = 0;
            } else if (wh == 255) {
                g_dumpPix[dst] = 0x00FFFFFF;
                g_dumpAlpha[dst] = 255;
            } else if (wh == 0) {
                g_dumpPix[dst] = 0x00FF0000;
                g_dumpAlpha[dst] = 255;
            } else {
                unsigned b = wh - 1;
                g_dumpPix[dst] = ((b * 67) % 200 + 40) << 16
                               | ((b * 131) % 200 + 40) << 8
                               | ((b * 197) % 200 + 40);
                g_dumpAlpha[dst] = 255;
            }
        }
    trace_dir(dir, sizeof(dir));
    safe_name(nm, sizeof(nm), who);
    _snprintf(path, sizeof(path) - 1, "%s\\f%03u_i_WHO_%s.png", dir, frame, nm);
    path[sizeof(path) - 1] = 0;
    bzpng_write(path, g_dumpPix, g_dumpAlpha, w, h);
    logf("[trace] WHO  %dx%d -- white = a primitive marked it, a hue = the ball "
         "that did, red = marked with no ball", w, h);
}
static void trace_frame(void *scenePort, unsigned frame)
{
    int li;
    logf("[trace] ==== frame %u: %d layer(s) ====", frame, g_layerCount);
    for (li = 0; li < g_layerCount; li++)
        layer_dump(&g_layers[li], li, frame);
    scene_dump(scenePort, "f_SCENE_before_paint", frame);
}

static void __fastcall hook_XCopyBits(void *self, void *edx, void *src,
                                      const int *srcRect, const int *dstRect,
                                      int brush)
{
    int isPresent;

    (void)edx;

    if (g_inMaskPass) {
        g_origXCopyBits(self, NULL, src, srcRect, dstRect, brush);
        return;
    }

    isPresent = src && *(unsigned char *)((char *)src + OFF_Port_isScreenFlag);

    if (isPresent && g_photoMode) {
        photo_pool_leave();
        logf("!!! a photograph's layer pool was still open at a present -- "
             "released; the screen's layers are back");
    }

    if (g_traceLeft > 0)
        logf("[trace] BLIT  %s  dst 0x%08X src 0x%08X  srcRect(%d,%d,%d,%d) "
             "dstRect(%d,%d,%d,%d) brush %d",
             isPresent ? "PRESENT" : "scene  ",
             (unsigned)src, (unsigned)self,
             srcRect ? srcRect[0] : -1, srcRect ? srcRect[1] : -1,
             srcRect ? srcRect[2] : -1, srcRect ? srcRect[3] : -1,
             dstRect ? dstRect[0] : -1, dstRect ? dstRect[1] : -1,
             dstRect ? dstRect[2] : -1, dstRect ? dstRect[3] : -1, brush);

    if (g_dumpLayers && isPresent) {
        ++g_tracePresents;
        if (g_tracePresents == 30 || g_tracePresents % TRACE_EVERY == 0) {
            g_traceLeft = TRACE_BURST;
            g_compDumpLeft = 8;
        }
    }
    if (isPresent && g_traceLeft > 0) trace_frame(self, (unsigned)g_frameId);

    if (!isPresent && g_sawPresent) {
        g_sawPresent = 0;
        if (g_traceLeft > 0) g_traceLeft--;
        if (++g_frameId == 0) {
            int wi;
            g_frameId = 1;
            for (wi = 0; wi < MAX_PORTS; wi++)
                if (g_planes[wi].port && g_planes[wi].frame)
                    memset(g_planes[wi].frame, 0, g_planes[wi].size);
            memset(g_ownerDrawnIn, 0, sizeof(g_ownerDrawnIn));
        }
    }
    if (isPresent) g_sawPresent = 1;

    if (!g_renderDisabled && isPresent && srcRect &&
        dstRect) {
        int painted32 = 0;
        int cs[4], cd[4], k, lo, hi;
        for (k = 0; k < 4; k++) { cs[k] = srcRect[k]; cd[k] = dstRect[k]; }
        for (k = 0; k < 2; k++) {
            int o = k ? PORT_ORIGIN_Y(self) : PORT_ORIGIN_X(self);
            int lim = k ? PORT_HEIGHT(self) : PORT_ROWBYTES(self);
            lo = -o;
            hi = lim - o;
            if (cs[k] < lo) { cd[k] += lo - cs[k]; cs[k] = lo; }
            if (cs[k + 2] > hi) { cd[k + 2] -= cs[k + 2] - hi; cs[k + 2] = hi; }
        }
        for (k = 0; k < 4; k++)
            cd[k] += (k & 1) ? PORT_ORIGIN_Y(src) : PORT_ORIGIN_X(src);
        __try {
            int td = bzt_enter(BZT_COMPOSITE, 0);
            painted32 = (cs[2] > cs[0] && cs[3] > cs[1])
                ? composite_frame(self, cs, cd) : 0;
            bzt_leave(td);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            painted32 = 0;
            g_renderDisabled = 1;
            logf("!!! exception 0x%08X compositing the frame -- the engine's "
                 "own blit takes over for the rest of this session.",
                 GetExceptionCode());
        }
        if (painted32 > 0) {
            g_statScenePx += (unsigned)painted32;
            g_oursOnly++;
            if (++g_rollPresents % 400 == 0) brightz_rollup();
        } else {
            g_engineFallback++;
            if (cs[2] <= cs[0] || cs[3] <= cs[1]) g_fallbackOffPort++;
            g_origXCopyBits(self, NULL, src, srcRect, dstRect, brush);
        }
    } else {
        if (!isPresent && src && self && srcRect &&
            *(unsigned char *)((char *)self + OFF_Port_isScreenFlag)) {
            __try {
                mirror_shot(src, *(HDC *)BZ(VA_theirScreenDC),
                            srcRect[0] + PORT_ORIGIN_X(self),
                            srcRect[1] + PORT_ORIGIN_Y(self),
                            srcRect[2] - srcRect[0], srcRect[3] - srcRect[1]);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                g_noMirrorFlip = 1;
                logf("!!! exception 0x%08X reading the window for a mirror -- "
                     "mirrors show the game's own 8-bit copy for the rest of "
                     "this session.", GetExceptionCode());
            }
        }
        g_origXCopyBits(self, NULL, src, srcRect, dstRect, brush);
    }

    if (g_statPresents && (g_statPresents % 150) == 0 &&
        g_statLast != g_statPresents) {
        g_statLast = g_statPresents;
        {
            logf("[stats] %u presents with babies: %u captured, %u painted; "
                 "%u px for the room; %u px from a HELD claim",
                 g_statPresents, g_statCaptured, g_statPainted, g_statScenePx,
                 g_heldPx);
        }
    }
    if (!src || !srcRect || !dstRect) goto diag;

diag:

    if (!g_topologyLogged && src && srcRect) {
        HDC sdc = *(HDC *)BZ(VA_theirScreenDC);
        HDC ddc = *(HDC *)BZ(VA_theirDstWinGDC);
        g_topologyLogged = 1;
        logf("[topo] theirScreenDrawPort=0x%08X theirScreenDC=0x%08X "
             "theirDstWinGDC=0x%08X theirSrcWinGDC=0x%08X",
             (unsigned)*(void **)BZ(VA_theirScreenDrawPort),
             (unsigned)sdc, (unsigned)ddc,
             (unsigned)*(void **)BZ(VA_theirSrcWinGDC));
        logf("[topo] theirScreenDC: objType=%lu (3=DC,10=MEMDC) hwnd=0x%08X "
             "selectedBitmap=0x%08X",
             sdc ? GetObjectType(sdc) : 0,
             (unsigned)(sdc ? WindowFromDC(sdc) : NULL),
             (unsigned)(sdc ? GetCurrentObject(sdc, OBJ_BITMAP) : NULL));
        logf("[topo] theirDstWinGDC: objType=%lu selectedBitmap=0x%08X",
             ddc ? GetObjectType(ddc) : 0,
             (unsigned)(ddc ? GetCurrentObject(ddc, OBJ_BITMAP) : NULL));
    }

    {
        static void *seen[16];
        static int nseen = 0;
        void *cand[2]; int ci;
        cand[0] = src; cand[1] = self;
        for (ci = 0; ci < 2; ci++) {
            int i, known = 0;
            void *pt = cand[ci];
            if (!pt) continue;
            for (i = 0; i < nseen; i++) if (seen[i] == pt) { known = 1; break; }
            if (known || nseen >= 16) continue;
            seen[nseen++] = pt;
            logf("[port] 0x%08X flag=%d %dx%d rowBytes=%d numBytes=%d "
                 "bits=0x%08X hbitmap=0x%08X%s%s",
                 (unsigned)pt,
                 *(unsigned char *)((char *)pt + OFF_Port_isScreenFlag),
                 PORT_WIDTH(pt), PORT_HEIGHT(pt), PORT_ROWBYTES(pt),
                 PORT_NUMBYTES(pt), (unsigned)PORT_BITS8(pt),
                 (unsigned)*(void **)((char *)pt + OFF_Port_hbitmap),
                 (pt == *(void **)BZ(VA_theirScreenDrawPort)) ? " <=theirScreenDrawPort" : "",
                 plane_for(pt, 0) ? " <=babies draw here" : "");
        }
    }

    if (g_blitDiagLeft > 0 && src && srcRect && dstRect) {
        void *screenPort = *(void **)BZ(VA_theirScreenDrawPort);
        unsigned char *srcPlane = plane_for(src, 0);
        int owned = 0;

        if (srcPlane) {
            int w, h, rowAdv, y, x;
            unsigned base;
            if (rect_geometry(src, srcRect, &base, &w, &h, &rowAdv)) {
                unsigned char *o = srcPlane + base;
                for (y = 0; y < h && !owned; y++) {
                    for (x = 0; x < w; x++) if (o[x]) { owned = 1; break; }
                    o += w + rowAdv;
                }
            }
        }

        g_blitDiagLeft--;
        logf("[blit] src=0x%08X%s%s  dst=0x%08X%s  srcRect=(%d,%d,%d,%d) "
             "dstRect=(%d,%d,%d,%d) brush=%d srcFlag=%d dstFlag=%d",
             (unsigned)src,
             srcPlane ? " [OWNERPLANE]" : "",
             owned ? " [HAS OWNED PX]" : "",
             (unsigned)self,
             (self == screenPort) ? " [SCREENPORT]" : "",
             srcRect[0], srcRect[1], srcRect[2], srcRect[3],
             dstRect[0], dstRect[1], dstRect[2], dstRect[3],
             brush,
             *(unsigned char *)((char *)src + OFF_Port_isScreenFlag),
             *(unsigned char *)((char *)self + OFF_Port_isScreenFlag));
    }
}

typedef void *(__fastcall *XTextureCtor_t)(void *self, void *edx,
                                           const void *list, const char *name,
                                           int a, int b, int c, int d);
static XTextureCtor_t g_origXTextureCtor = NULL;

typedef void *(__fastcall *XLibListSmallCtor_t)(void *self, void *edx,
                                                HINSTANCE a, HINSTANCE b);

#define MAX_BABYPICS 64
static struct {
    char path[MAX_PATH];
    HMODULE mod;
    void *list;
} g_babypics[MAX_BABYPICS];
static int g_babypicCount = 0;

static int babypic_slot(const char *path)
{
    int i;
    HMODULE mod;
    void *list;
    XLibListSmallCtor_t smallCtor;

    for (i = 0; i < g_babypicCount; i++)
        if (_stricmp(g_babypics[i].path, path) == 0) return i;
    if (g_babypicCount >= MAX_BABYPICS) {
        logf("more than %d distinct .babypic files -- %s gets no art slot",
             MAX_BABYPICS, path);
        return -1;
    }

    mod = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!mod) {
        logf("could not map %s for its art (err %lu) -- her palette still "
             "applies, her textures stay stock", path, GetLastError());
        return -1;
    }
    list = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                     SIZEOF_XLibraryListSmall + 16);
    if (!list) {
        FreeLibrary(mod);
        logf("out of memory building a library list for %s", path);
        return -1;
    }
    smallCtor = (XLibListSmallCtor_t)BZ(VA_XLibraryListSmall_ctor);
    smallCtor(list, NULL, (HINSTANCE)mod, NULL);

    i = g_babypicCount++;
    _snprintf(g_babypics[i].path, sizeof(g_babypics[i].path) - 1, "%s", path);
    g_babypics[i].path[sizeof(g_babypics[i].path) - 1] = 0;
    g_babypics[i].mod = mod;
    g_babypics[i].list = list;
    logf("[tex] mapped %s as 0x%08X with a permanent one-entry library list "
         "at 0x%08X", path, (unsigned)mod, (unsigned)list);
    return i;
}

static struct {
    int active;
    HMODULE pic;
    const void *picList;
    char name[64];
    char *lnz;
    const void *lists[3];
    int seen, redirected, skipped, missing;
} g_loadingBaby;

static void loading_baby_read_lists(void)
{
    static const unsigned linezOff[3] = { 0, OFF_LnzInfo_adultLinez,
                                          OFF_LnzInfo_kittenLinez };
    int i;
    for (i = 0; i < 3; i++) {
        char *at = g_loadingBaby.lnz + linezOff[i] + OFF_Linez_libList;
        g_loadingBaby.lists[i] = region_rw(at, 4) ? *(void **)at : (void *)-1;
    }
}

static int split_stem_ext(const char *path, char *stem, size_t ns,
                          char *ext, size_t ne)
{
    const char *base = path, *dot, *p;
    size_t n;
    for (p = path; *p; p++)
        if (*p == '\\' || *p == '/') base = p + 1;
    dot = strrchr(base, '.');
    if (!dot || dot == base || !dot[1]) return 0;
    n = (size_t)(dot - base);
    if (n >= ns || strlen(dot + 1) >= ne) return 0;
    memcpy(stem, base, n);
    stem[n] = 0;
    strcpy(ext, dot + 1);
    return 1;
}

static void *__fastcall hook_XTexture_ctor(void *self, void *edx,
                                           const void *list, const char *name,
                                           int a, int b, int c, int d)
{
    (void)edx;
    if (g_loadingBaby.active && g_loadingBaby.pic && name) {
        __try {
            char stem[128], ext[32];
            g_loadingBaby.seen++;
            loading_baby_read_lists();
            if (!list || (list != g_loadingBaby.lists[0]
                          && list != g_loadingBaby.lists[1]
                          && list != g_loadingBaby.lists[2])) {
                g_loadingBaby.skipped++;
                if (g_loadingBaby.skipped <= 3)
                    logf("[tex] \"%s\" built against list 0x%08X, not one of "
                         "hers (0x%08X 0x%08X 0x%08X) -- left alone", name,
                         (unsigned)list, (unsigned)g_loadingBaby.lists[0],
                         (unsigned)g_loadingBaby.lists[1],
                         (unsigned)g_loadingBaby.lists[2]);
            } else if (split_stem_ext(name, stem, sizeof(stem), ext, sizeof(ext))
                       && FindResourceA(g_loadingBaby.pic, stem, ext)) {
                char vname[MAX_PATH];
                _snprintf(vname, sizeof(vname) - 1, "\\brightz\\%08X\\%s.%s",
                          (unsigned)g_loadingBaby.pic, stem, ext);
                vname[sizeof(vname) - 1] = 0;

                g_loadingBaby.redirected++;
                if (g_loadingBaby.redirected <= 16)
                    logf("[tex] \"%s\" -> \"%s\"  (%s.babypic has %s.%s)",
                         name, vname, g_loadingBaby.name, stem, ext);
                return g_origXTextureCtor(self, NULL, g_loadingBaby.picList,
                                          vname, a, b, c, d);
            } else {
                g_loadingBaby.missing++;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            logf("[tex] exception 0x%08X deciding on \"%s\" -- building it stock",
                 GetExceptionCode(), name);
        }
    }
    return g_origXTextureCtor(self, NULL, list, name, a, b, c, d);
}

typedef int(__fastcall *InitAndTile_t)(void *self, void *edx, int a);
typedef void(__cdecl *ConvertPicture_t)(unsigned char *dst, void *mem);
typedef unsigned char *(__fastcall *XLock_t)(void *mem, void *edx, int a, int b);
typedef void(__fastcall *XUnlock_t)(void *mem, void *edx);
static InitAndTile_t g_origInitAndTile = NULL;
static ConvertPicture_t g_origConvertPicture = NULL;
static const char *g_tileName = NULL;
static int g_keptDiag = 40;

static unsigned keep_named_indices(unsigned char *dst, const unsigned char *dib,
                                   unsigned size)
{
    unsigned w, h, stride, x, y, n = 0;
    const unsigned char *px;
    int i, j;

    if (size <= 0x428 || *(const unsigned *)dib != 40 ||
        *(const unsigned short *)(dib + 0x0C) != 1 ||
        *(const unsigned short *)(dib + 0x0E) != 8 || *(const unsigned *)(dib + 0x10) != 0)
        return 0;
    w = *(const unsigned *)(dib + 4);
    h = *(const unsigned *)(dib + 8);
    if (!w || w > 0x2000 || !h || h > 0x2000) return 0;
    i = *(const int *)(dib + 0x20);
    stride = (w + 3) & ~3u;
    if ((i != 0 && i != 256) || (size - 0x428) / stride < h) return 0;

    for (i = 0; i < g_namedPalN; i++) {
        for (j = 0; j < 256; j++)
            if (memcmp(g_namedPal[i].table + j * 4, dib + 0x28 + j * 4, 3) != 0) break;
        if (j == 256) break;
    }
    if (i == g_namedPalN) return 0;

    px = dib + 0x428;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            unsigned char v = px[y * stride + x];
            if (v >= 10 && v <= 245) { dst[y * stride + x] = v; n++; }
        }
    if (g_keptDiag > 0) {
        g_keptDiag--;
        logf("[tex] \"%s\" is painted in the palette \"%s\" -- its %u pixels keep "
             "that palette's numbers", g_tileName ? g_tileName : "?",
             g_namedPal[i].name, n);
    }
    return n;
}

static void __cdecl hook_ConvertPicture(unsigned char *dst, void *mem)
{
    g_origConvertPicture(dst, mem);
    if (!g_tileName || !g_namedPalN) return;
    __try {
        unsigned size = *(unsigned *)((char *)mem + OFF_XMemory_size);
        const unsigned char *dib = ((XLock_t)BZ(VA_XMemory_XLock))(mem, NULL, 0, 0);
        if (dib) {
            __try {
                keep_named_indices(dst, dib, size);
            } __finally {
                ((XUnlock_t)BZ(VA_XMemory_XUnlock))(mem, NULL);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("[tex] exception 0x%08X reading \"%s\"'s own colours -- it stays as the "
             "engine made it", GetExceptionCode(), g_tileName);
    }
}

static int __fastcall hook_InitAndTile(void *self, void *edx, int a)
{
    const char *was = g_tileName;
    const char *name = (const char *)self + OFF_XTiled_name;
    int r = 0;

    (void)edx;
    g_tileName = _strnicmp(name, "\\brightz\\", 9) == 0 ? NULL : name;
    __try {
        r = g_origInitAndTile(self, NULL, a);
    } __finally {
        g_tileName = was;
    }
    return r;
}

static void *baby_lnzinfo_of(void *sprite)
{
    char *holder;
    if (!region_rw((char *)sprite + OFF_BabySprite_lnzHolder, 4)) return NULL;
    holder = *(char **)((char *)sprite + OFF_BabySprite_lnzHolder);
    if (!holder || !region_rw(holder + OFF_LnzHolder_lnzInfo, 4)) return NULL;
    return holder + OFF_LnzHolder_lnzInfo;
}

static int loading_baby_arm(const char *pic, const char *name, void *sprite)
{
    char *lnz;

    int slot;

    memset(&g_loadingBaby, 0, sizeof(g_loadingBaby));
    slot = babypic_slot(pic);
    if (slot < 0) return 0;
    g_loadingBaby.pic = g_babypics[slot].mod;
    g_loadingBaby.picList = g_babypics[slot].list;
    _snprintf(g_loadingBaby.name, sizeof(g_loadingBaby.name) - 1, "%s", name);
    g_loadingBaby.name[sizeof(g_loadingBaby.name) - 1] = 0;

    lnz = (char *)baby_lnzinfo_of(sprite);
    if (!lnz) {
        logf("[tex] \"%s\": her LnzInfo could not be reached from sprite "
             "0x%08X -- her textures stay stock this load", name,
             (unsigned)sprite);
        g_loadingBaby.pic = NULL;
        return 0;
    }
    g_loadingBaby.lnz = lnz;
    logf("[tex] \"%s\": redirect armed -- .babypic 0x%08X, LnzInfo 0x%08X",
         name, (unsigned)g_loadingBaby.pic, (unsigned)lnz);
    g_loadingBaby.active = 1;
    return 1;
}

static void loading_baby_disarm(void)
{
    if (!g_loadingBaby.active) return;
    logf("[tex] \"%s\": %d texture(s) parsed, %d served from her .babypic, "
         "%d she has no override for, %d not hers (garments)",
         g_loadingBaby.name, g_loadingBaby.seen, g_loadingBaby.redirected,
         g_loadingBaby.missing, g_loadingBaby.skipped);
    memset(&g_loadingBaby, 0, sizeof(g_loadingBaby));
}
typedef void *(__fastcall *MakePicture_t)(void *self, void *edx, const int *rect);
static MakePicture_t g_origMakePicture = NULL;

#define PIC_OFF_TABLE   0x28
#define PIC_TABLE_BYTES 0x400

static int g_picDiagLeft = 12;

static int repalette_picture(void *picture, int owner)
{
    unsigned char *p;
    int ok = 0;

    p = (unsigned char *)GlobalLock((HGLOBAL)picture);
    if (!p) return 0;

    if (*(unsigned *)(p + 0) == PIC_OFF_TABLE &&
        *(unsigned short *)(p + 14) == 8) {
        memcpy(p + PIC_OFF_TABLE, g_owners[owner].palette, PIC_TABLE_BYTES);
        ok = 1;
    }

    GlobalUnlock((HGLOBAL)picture);
    return ok;
}

static int nearest_in_table(const unsigned char *tab, int r, int g, int b)
{
    int i, best = 0;
    long bestd = 0x7FFFFFFFL;

    for (i = 0; i < 256; i++) {
        int db, dg, dr;
        long d;
        if (i == BZ_TRANSPARENT_INDEX) continue;
        db = b - tab[i * 4 + 0];
        dg = g - tab[i * 4 + 1];
        dr = r - tab[i * 4 + 2];
        d = (long)dr * dr + (long)dg * dg + (long)db * db;
        if (d < bestd) { bestd = d; best = i; if (d == 0) break; }
    }
    return best;
}

static int picture_row_order(const unsigned char *pic, unsigned picRB,
                             const unsigned char *bits, unsigned base,
                             int w, int h, int rowBytes)
{
    int r, direct = 1, flipped = 1;

    for (r = 0; r < h && (direct || flipped); r++) {
        const unsigned char *prow = pic + (size_t)r * picRB;
        if (direct &&
            memcmp(prow, bits + base + (size_t)r * rowBytes, (size_t)w) != 0)
            direct = 0;
        if (flipped &&
            memcmp(prow, bits + base + (size_t)(h - 1 - r) * rowBytes,
                   (size_t)w) != 0)
            flipped = 0;
    }
    if (direct) return 1;
    if (flipped) return -1;
    return 0;
}

#define PHOTO_MAXDIM 4096

static unsigned *g_photoRGB = NULL;
static unsigned char *g_photoAlpha = NULL;
static unsigned g_photoCap = 0;
static int g_photoW = 0, g_photoH = 0;

static unsigned char *g_photoDib = NULL;
static size_t g_photoDibLen = 0, g_photoDibCap = 0;
static int g_photoComposed = 0;
static int g_photoBlind = 1;

static int g_noPhotoPng = 0;
static int g_noPhotoPalette = 0;
static int g_photoAlphaMode = 1;

static int photo_alloc(int w, int h)
{
    unsigned need;

    if (w <= 0 || h <= 0 || w > PHOTO_MAXDIM || h > PHOTO_MAXDIM) return 0;
    need = (unsigned)w * (unsigned)h;

    if (!g_photoRGB || !g_photoAlpha || need > g_photoCap) {
        if (g_photoRGB) VirtualFree(g_photoRGB, 0, MEM_RELEASE);
        if (g_photoAlpha) VirtualFree(g_photoAlpha, 0, MEM_RELEASE);
        g_photoRGB = NULL;
        g_photoAlpha = NULL;
        g_photoCap = 0;
        g_photoRGB = (unsigned *)VirtualAlloc(NULL, (size_t)need * 4,
                                              MEM_COMMIT | MEM_RESERVE,
                                              PAGE_READWRITE);
        g_photoAlpha = (unsigned char *)VirtualAlloc(NULL, need,
                                                     MEM_COMMIT | MEM_RESERVE,
                                                     PAGE_READWRITE);
        if (!g_photoRGB || !g_photoAlpha) return 0;
        g_photoCap = need;
    }
    g_photoW = w;
    g_photoH = h;
    return 1;
}

static int photo_is_camera(void *port)
{
    void *stage;

    if (!port) return 0;
    stage = *(void **)BZ(VA_g_Stage);
    if (!stage || !region_readable(stage, OFF_XStage_port + 4)) return 0;
    return *(void **)((char *)stage + OFF_XStage_port) == port;
}

static unsigned g_photoUnlayeredPx = 0;

static int photo_compose_layers(void *self, const int *rect)
{
    unsigned char *bits;
    unsigned base;
    int w, h, rowAdv, stride, frameRow, frameCol, x, y, li, n = 0;
    unsigned covered = 0, unlayered = 0;
    static int order[MAX_LAYERS];

    bits = PORT_BITS8(self);
    if (!bits) return 0;
    if (!rect_geometry(self, rect, &base, &w, &h, &rowAdv)) return 0;
    if (!photo_alloc(w, h)) return 0;
    stride = w + rowAdv;
    frameRow = (int)(base / (unsigned)stride);
    frameCol = (int)(base % (unsigned)stride);

    if (!g_stockLutReady) { rebuild_stock_lut(); g_stockLutReady = 1; }

    for (x = 0; x < w * h; x++) {
        g_photoRGB[x] = 0xFFFFFFu;
        g_photoAlpha[x] = 0;
    }

    for (li = 0; li < g_layerCount; li++) {
        Layer *ly = &g_layers[li];
        int j, lrow0, lcol0;
        if (!ly->used || !ly->cov || !ly->px || ly->stride != stride) continue;
        lrow0 = (int)(ly->base / (unsigned)stride);
        lcol0 = (int)(ly->base % (unsigned)stride);
        if (lcol0 + ly->w <= frameCol || lcol0 >= frameCol + w) continue;
        if (lrow0 + ly->h <= frameRow || lrow0 >= frameRow + h) continue;
        for (j = n; j > 0 &&
                    (g_layers[order[j - 1]].z > ly->z ||
                     (g_layers[order[j - 1]].z == ly->z &&
                      g_layers[order[j - 1]].seq > ly->seq)); j--)
            order[j] = order[j - 1];
        order[j] = li;
        n++;
    }

    for (li = 0; li < n; li++) {
        Layer *ly = &g_layers[order[li]];
        const Owner *o = (ly->owner > 0 && ly->owner < MAX_OWNERS &&
                          g_owners[ly->owner].used)
                             ? &g_owners[ly->owner] : NULL;
        int lrow = (int)(ly->base / (unsigned)stride);
        int lcol = (int)(ly->base % (unsigned)stride);
        int lx, lyy;
        for (lyy = 0; lyy < ly->h; lyy++) {
            int srcRow = lrow + lyy - frameRow;
            int oy = h - 1 - srcRow;
            const unsigned char *lp = ly->px + (size_t)lyy * ly->w;
            const unsigned char *lc = ly->cov + (size_t)lyy * ly->w;
            if (oy < 0 || oy >= h) continue;
            for (lx = 0; lx < ly->w; lx++) {
                int ox = lcol + lx - frameCol;
                size_t p;
                if (ox < 0 || ox >= w || !lc[lx]) continue;
                p = (size_t)oy * w + ox;
                g_photoRGB[p] = o ? o->lut32[lp[lx]] : g_stockLut[lp[lx]];
                g_photoAlpha[p] = 255;
            }
        }
    }

    for (y = 0; y < h; y++) {
        const unsigned char *s = bits + base + (size_t)y * stride;
        size_t row = (size_t)(h - 1 - y) * w;
        for (x = 0; x < w; x++) {
            if (g_photoAlpha[row + x]) { covered++; continue; }
            if (s[x] == BZ_PHOTO_FILL_INDEX || s[x] == BZ_TRANSPARENT_INDEX)
                continue;
            g_photoRGB[row + x] = g_stockLut[s[x]];
            g_photoAlpha[row + x] = 255;
            unlayered++;
        }
    }
    g_photoUnlayeredPx += unlayered;

    if (g_picDiagLeft > 0) {
        g_picDiagLeft--;
        logf("[photo] %dx%d from %d layer(s) of %d sprite(s): %u px covered, "
             "%u px drawn by something with no layer (stock)%s", w, h, n,
             g_photoSprites, covered, unlayered,
             unlayered ? " -- every sprite should have one; see [layers]" : "");
    }
    return 1;
}

static int photo_picture_matches(void *self, const int *rect, void *picture)
{
    unsigned char *bits, *pic;
    unsigned base, picRB;
    int w, h, rowAdv, order = 0;

    bits = PORT_BITS8(self);
    if (!bits) return 0;
    if (!rect_geometry(self, rect, &base, &w, &h, &rowAdv)) return 0;

    pic = (unsigned char *)GlobalLock((HGLOBAL)picture);
    if (!pic) return 0;

    if (*(unsigned *)(pic + 0) == PIC_OFF_TABLE &&
        *(unsigned short *)(pic + 14) == 8 &&
        *(int *)(pic + 4) == w && *(int *)(pic + 8) == h) {
        picRB = ((unsigned)w + 3u) & ~3u;
        order = picture_row_order(pic + PIC_OFF_TABLE + PIC_TABLE_BYTES, picRB,
                                  bits, base, w, h, w + rowAdv);
    }
    GlobalUnlock((HGLOBAL)picture);
    return order;
}

#define PHOTO_MAX_COLOURS 512
#define PHOTO_HASH_SIZE   2048

typedef struct {
    unsigned rgb;
    unsigned count;
    int index;
} PhotoColour;

static PhotoColour g_photoColour[PHOTO_MAX_COLOURS];
static short g_photoCHash[PHOTO_HASH_SIZE];
static int g_photoColours = 0;

static int photo_colour_slot(unsigned rgb, int create)
{
    unsigned h = (rgb * 2654435761u) >> 21;
    int i;

    h &= (PHOTO_HASH_SIZE - 1);
    for (i = 0; i < PHOTO_HASH_SIZE; i++) {
        unsigned at = (h + (unsigned)i) & (PHOTO_HASH_SIZE - 1);
        int s = g_photoCHash[at];
        if (s < 0) {
            if (!create || g_photoColours >= PHOTO_MAX_COLOURS) return -1;
            g_photoCHash[at] = (short)g_photoColours;
            g_photoColour[g_photoColours].rgb = rgb;
            g_photoColour[g_photoColours].count = 0;
            g_photoColour[g_photoColours].index = -1;
            return g_photoColours++;
        }
        if (g_photoColour[s].rgb == rgb) return s;
    }
    return -1;
}

static int photo_index_reserved(int i)
{
    return i < 10 || i >= 246 || i == BZ_TRANSPARENT_INDEX;
}

static unsigned photo_table_rgb(const unsigned char *tab, int i)
{
    return ((unsigned)tab[i * 4 + 2] << 16) |
           ((unsigned)tab[i * 4 + 1] << 8) |
           (unsigned)tab[i * 4 + 0];
}

static int photo_reindex(void *self, const int *rect, void *picture, int order)
{
    unsigned char keep[256];
    unsigned char *pic, *tab;
    unsigned base, picRB;
    int w, h, rowAdv, x, y, i, j;
    int needy = 0, overflow = 0, fitted = 0, nearest = 0, changed = 0;
    int free_i = 0;

    if (!g_photoRGB || !order) return 0;
    if (!rect_geometry(self, rect, &base, &w, &h, &rowAdv)) return 0;
    if (w != g_photoW || h != g_photoH) return 0;

    pic = (unsigned char *)GlobalLock((HGLOBAL)picture);
    if (!pic) return 0;

    tab = pic + PIC_OFF_TABLE;
    picRB = ((unsigned)w + 3u) & ~3u;

    memset(keep, 0, sizeof(keep));
    keep[BZ_TRANSPARENT_INDEX] = 1;
    for (i = 0; i < PHOTO_HASH_SIZE; i++) g_photoCHash[i] = -1;
    g_photoColours = 0;

    for (y = 0; y < h; y++) {
        const unsigned char *prow = pic + PIC_OFF_TABLE + PIC_TABLE_BYTES +
                                    (size_t)(order > 0 ? y : h - 1 - y) * picRB;
        const unsigned *want = g_photoRGB + (size_t)(h - 1 - y) * w;
        for (x = 0; x < w; x++) {
            unsigned char idx = prow[x];
            int s;
            if (idx == BZ_TRANSPARENT_INDEX ||
                photo_table_rgb(tab, idx) == want[x]) {
                keep[idx] = 1;
                continue;
            }
            s = photo_colour_slot(want[x], 1);
            if (s < 0) overflow++;
            else { g_photoColour[s].count++; needy++; }
        }
    }

    if (!needy && !overflow) {
        GlobalUnlock((HGLOBAL)picture);
        return 0;
    }

    for (i = 0; i < g_photoColours; i++) {
        int best = -1, found = -1;
        unsigned bestCount = 0, rgb;

        for (j = 0; j < g_photoColours; j++)
            if (g_photoColour[j].index == -1 &&
                g_photoColour[j].count > bestCount) {
                bestCount = g_photoColour[j].count;
                best = j;
            }
        if (best < 0) break;
        rgb = g_photoColour[best].rgb;

        for (j = 0; j < 256; j++)
            if (j != BZ_TRANSPARENT_INDEX && photo_table_rgb(tab, j) == rgb) {
                found = j;
                break;
            }
        if (found >= 0) {
            g_photoColour[best].index = found;
            keep[found] = 1;
            fitted++;
            continue;
        }

        while (free_i < 256 && (keep[free_i] || photo_index_reserved(free_i)))
            free_i++;
        if (free_i >= 256) {
            g_photoColour[best].index = -2;
            nearest++;
            continue;
        }
        tab[free_i * 4 + 0] = (unsigned char)(rgb & 0xFF);
        tab[free_i * 4 + 1] = (unsigned char)((rgb >> 8) & 0xFF);
        tab[free_i * 4 + 2] = (unsigned char)((rgb >> 16) & 0xFF);
        tab[free_i * 4 + 3] = 0;
        g_photoColour[best].index = free_i;
        keep[free_i] = 1;
        fitted++;
    }

    for (i = 0; i < g_photoColours; i++)
        if (g_photoColour[i].index < 0)
            g_photoColour[i].index =
                nearest_in_table(tab,
                                 (int)((g_photoColour[i].rgb >> 16) & 0xFF),
                                 (int)((g_photoColour[i].rgb >> 8) & 0xFF),
                                 (int)(g_photoColour[i].rgb & 0xFF));

    for (y = 0; y < h; y++) {
        unsigned char *prow = pic + PIC_OFF_TABLE + PIC_TABLE_BYTES +
                              (size_t)(order > 0 ? y : h - 1 - y) * picRB;
        const unsigned *want = g_photoRGB + (size_t)(h - 1 - y) * w;
        for (x = 0; x < w; x++) {
            unsigned char idx = prow[x];
            int s;
            if (idx == BZ_TRANSPARENT_INDEX) continue;
            if (photo_table_rgb(tab, idx) == want[x]) continue;
            s = photo_colour_slot(want[x], 0);
            prow[x] = (unsigned char)
                (s >= 0 ? g_photoColour[s].index
                        : nearest_in_table(tab, (int)((want[x] >> 16) & 0xFF),
                                           (int)((want[x] >> 8) & 0xFF),
                                           (int)(want[x] & 0xFF)));
            changed++;
        }
    }

    GlobalUnlock((HGLOBAL)picture);

    if (g_picDiagLeft > 0) {
        g_picDiagLeft--;
        logf("[photo] %dx%d: %d colour(s) the picture's table did not have, "
             "%d given an entry of their own, %d fitted to the nearest; "
             "%d px re-indexed%s", w, h, g_photoColours, fitted, nearest,
             changed,
             overflow ? " -- and more distinct colours than the table can even "
                        "be asked about, which only the PNG can hold" : "");
    }
    return 1;
}

typedef void(__fastcall *SavePhoto_t)(void *self, void *edx, char *filename,
                                      void *dib);
static SavePhoto_t g_origSavePhoto = NULL;
typedef void(__fastcall *BookPhotoName_t)(void *self, void *edx, char *path,
                                          char *page, const char *baby);
static BookPhotoName_t g_origBookPhotoName = NULL;

#define PHOTO_PATH 256

static void photo_note(void *dib, int composed)
{
    unsigned char *p = (unsigned char *)GlobalLock((HGLOBAL)dib);
    size_t n = p ? (size_t)GlobalSize((HGLOBAL)dib) : 0;

    if (!p) return;
    if (n > g_photoDibCap) {
        free(g_photoDib);
        g_photoDib = (unsigned char *)malloc(n);
        g_photoDibCap = g_photoDib ? n : 0;
    }
    if (g_photoDib && n) {
        memcpy(g_photoDib, p, n);
        g_photoDibLen = n;
        g_photoComposed = composed;
        g_photoBlind = 0;
    }
    GlobalUnlock((HGLOBAL)dib);
}

enum {
    PHOTO_ENGINES,
    PHOTO_COMPOSED,
    PHOTO_PLAIN
};

static int photo_is_plain(const unsigned char *p, size_t n)
{
    int w, h;

    if (n <= PIC_OFF_TABLE + PIC_TABLE_BYTES ||
        *(const unsigned *)(p + 0) != PIC_OFF_TABLE ||
        *(const unsigned short *)(p + 14) != 8) return 0;
    w = *(const int *)(p + 4);
    h = *(const int *)(p + 8);
    return w > 0 && h > 0 && w <= PHOTO_MAXDIM && h <= PHOTO_MAXDIM &&
           n >= PIC_OFF_TABLE + PIC_TABLE_BYTES +
                (size_t)(((unsigned)w + 3u) & ~3u) * (size_t)h;
}

static int photo_source(void *dib)
{
    unsigned char *p;
    size_t n;
    int src = PHOTO_ENGINES;

    if (g_renderDisabled || g_noPhotoPng || !g_origMakePicture || g_photoBlind)
        return src;
    p = dib ? (unsigned char *)GlobalLock((HGLOBAL)dib) : NULL;
    if (!p) return src;
    n = (size_t)GlobalSize((HGLOBAL)dib);
    if (g_photoDibLen && n == g_photoDibLen && memcmp(p, g_photoDib, n) == 0) {
        if (g_photoComposed) src = PHOTO_COMPOSED;
    } else if (photo_is_plain(p, n)) {
        src = PHOTO_PLAIN;
    }
    GlobalUnlock((HGLOBAL)dib);
    return src;
}

static int photo_book_source(void *dib)
{
    int src = photo_source(dib);
    unsigned char *p;

    if (src != PHOTO_ENGINES || g_renderDisabled || g_noPhotoPng) return src;
    p = dib ? (unsigned char *)GlobalLock((HGLOBAL)dib) : NULL;
    if (!p) return src;
    if (photo_is_plain(p, (size_t)GlobalSize((HGLOBAL)dib))) src = PHOTO_PLAIN;
    GlobalUnlock((HGLOBAL)dib);
    return src;
}

static int photo_there(const char *path)
{
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

static size_t photo_dot(const char *path)
{
    size_t n = strlen(path), i;
    for (i = n; i > 0; i--) {
        char c = path[i - 1];
        if (c == '\\' || c == '/') break;
        if (c == '.') return i - 1;
    }
    return n;
}

static int photo_is_kind(const char *path, const char *ext)
{
    return _stricmp(path + photo_dot(path), ext) == 0;
}

static int photo_name_taken(char *name, size_t dot)
{
    static const char *const KIND[3] = { ".bmp", ".png", ".gif" };
    int k;
    for (k = 0; k < 3; k++) {
        strcpy(name + dot, KIND[k]);
        if (photo_there(name)) return 1;
    }
    return 0;
}

static int photo_free_name(const char *src, const char *ext, char *out)
{
    char stem[PHOTO_PATH];
    size_t n = photo_dot(src), i;
    int tries;

    if (!n || n + strlen(ext) + 1 > PHOTO_PATH) return 0;
    memcpy(stem, src, n);
    stem[n] = 0;
    for (tries = 0; tries < 100000; tries++) {
        int taken;
        memcpy(out, stem, n);
        taken = photo_name_taken(out, n);
        strcpy(out + n, ext);
        if (!taken) return 1;
        for (i = n; i > 0 && stem[i - 1] == '9'; i--) stem[i - 1] = '0';
        if (i > 0 && stem[i - 1] >= '0' && stem[i - 1] <= '8') {
            stem[i - 1]++;
            continue;
        }
        if (n + 2 + strlen(ext) + 1 > PHOTO_PATH) return 0;
        if (i < n) {
            memmove(stem + i + 1, stem + i, n - i + 1);
            stem[i] = '1';
            n++;
        } else {
            stem[n] = ' ';
            stem[n + 1] = '2';
            n += 2;
            stem[n] = 0;
        }
    }
    return 0;
}

static int photo_want_alpha(void)
{
    return g_photoAlphaMode != 0;
}

static int photo_write_plain(const char *path, void *dib)
{
    unsigned char *p = (unsigned char *)GlobalLock((HGLOBAL)dib);
    const unsigned *tab;
    unsigned *rgb = NULL;
    int x, y, w, h, ok = 0;

    if (!p) return 0;
    w = *(int *)(p + 4);
    h = *(int *)(p + 8);
    tab = (const unsigned *)(p + PIC_OFF_TABLE);
    rgb = (unsigned *)malloc((size_t)w * h * 4);
    if (rgb) {
        size_t line = ((unsigned)w + 3u) & ~3u;
        for (y = 0; y < h; y++) {
            const unsigned char *s = p + PIC_OFF_TABLE + PIC_TABLE_BYTES +
                                     (size_t)(h - 1 - y) * line;
            for (x = 0; x < w; x++)
                rgb[(size_t)y * w + x] = tab[s[x]] & 0xFFFFFFu;
        }
        ok = bzpng_write(path, rgb, NULL, w, h);
        free(rgb);
    }
    GlobalUnlock((HGLOBAL)dib);
    logf("[photo] %s \"%s\" -- %dx%d, the picture as the game took it, in "
         "its own 256 colours",
         ok ? "wrote" : "FAILED to write", path, w, h);
    return ok;
}

static int photo_write_png(const char *path, void *dib, int src)
{
    int ok = 0;

    __try {
        if (src == PHOTO_PLAIN) {
            ok = photo_write_plain(path, dib);
        } else {
            unsigned clear = 0, i, n = (unsigned)g_photoW * (unsigned)g_photoH;
            int wantAlpha = photo_want_alpha();
            ok = bzpng_write(path, g_photoRGB, wantAlpha ? g_photoAlpha : NULL,
                             g_photoW, g_photoH);
            for (i = 0; i < n; i++) if (!g_photoAlpha[i]) clear++;
            logf("[photo] %s \"%s\" -- %dx%d true colour, %u px of background "
                 "%s: every palette in the scene exactly as it is on screen",
                 ok ? "wrote" : "FAILED to write", path, g_photoW, g_photoH,
                 clear, wantAlpha ? "transparent" : "left opaque white");
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
        logf("!!! exception 0x%08X writing a photograph as a PNG",
             GetExceptionCode());
    }
    return ok;
}

static int photo_writer_is_stock(void)
{
    const unsigned char *site = (const unsigned char *)BZ(VA_SavePhoto_WriteCall);
    return site[0] == 0xE8 &&
           site + 5 + *(const int *)(site + 1) ==
               (const unsigned char *)BZ(VA_WriteDIB);
}

static void photo_engine_save(void *self, char *filename, void *dib)
{
    char bmp[PHOTO_PATH];

    if (!photo_is_kind(filename, ".bmp") && photo_writer_is_stock() &&
        photo_free_name(filename, ".bmp", bmp)) {
        logf("[photo] \"%s\" can only be a BMP here, so it is \"%s\"", filename,
             bmp);
        g_origSavePhoto(self, NULL, bmp, dib);
        return;
    }
    g_origSavePhoto(self, NULL, filename, dib);
}

static void photo_frame_save(void *self, char *filename, void *dib)
{
    char same[PHOTO_PATH + 2];
    size_t n = strlen(filename), i = n;

    while (i > 0 && filename[i - 1] != '\\') i--;
    if (i > 0 && n + 3 <= sizeof(same) && !photo_writer_is_stock()) {
        memcpy(same, filename, i);
        memcpy(same + i, ".\\", 2);
        strcpy(same + i + 2, filename + i);
        g_origSavePhoto(self, NULL, same, dib);
        return;
    }
    g_origSavePhoto(self, NULL, filename, dib);
}

static void photo_save(void *self, char *filename, void *dib, const void *ret)
{
    char png[PHOTO_PATH];
    int src, isPng, newBook;

    if (!filename || !*filename) {
        g_origSavePhoto(self, NULL, filename, dib);
        return;
    }
    isPng = photo_is_kind(filename, ".png");
    newBook = isPng && (ret == BZ(VA_PhotoRet_BookOne) ||
                        ret == BZ(VA_PhotoRet_BookMany));

    if (ret == BZ(VA_PhotoRet_Frame) && photo_is_kind(filename, ".bmp")) {
        photo_frame_save(self, filename, dib);
        return;
    }
    src = newBook ? photo_book_source(dib) : photo_source(dib);
    if (src == PHOTO_ENGINES) {
        logf("[photo] \"%s\" is not a picture Brightz has -- it is left to the "
             "engine, and PetzA or Babystepz", filename);
        photo_engine_save(self, filename, dib);
        return;
    }
    if (ret == BZ(VA_PhotoRet_Dialog)) {
        if (!isPng || !photo_write_png(filename, dib, src))
            photo_engine_save(self, filename, dib);
        return;
    }
    if (newBook || ret == BZ(VA_PhotoRet_Album) ||
        ret == BZ(VA_PhotoRet_Frame)) {
        if (!photo_free_name(filename, ".png", png) ||
            !photo_write_png(png, dib, src))
            photo_engine_save(self, filename, dib);
        return;
    }
    {
        size_t n = photo_dot(filename);
        int taken = 1;
        if (n + 5 <= sizeof(png)) {
            memcpy(png, filename, n);
            strcpy(png + n, ".png");
            taken = !isPng && photo_there(png);
        }
        g_origSavePhoto(self, NULL, filename, dib);
        if (!taken) photo_write_png(png, dib, src);
    }
}

static void __fastcall hook_SavePhoto(void *self, void *edx, char *filename,
                                      void *dib)
{
    (void)edx;
    photo_save(self, filename, dib, _ReturnAddress());
}

static int new_baby_book(void)
{
    MODULEENTRY32 me;
    HANDLE snap;
    int found = 0, more, tries;

    for (tries = 0; tries < 8; tries++) {
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
        if (snap != INVALID_HANDLE_VALUE ||
            GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (snap == INVALID_HANDLE_VALUE) return 0;
    me.dwSize = sizeof(me);
    for (more = Module32First(snap, &me); more && !found;
         more = Module32Next(snap, &me))
        found = GetProcAddress(me.hModule, "BabyBookWindow_Open") != NULL;
    CloseHandle(snap);
    return found;
}

static size_t book_number_at(const char *name)
{
    size_t dot = photo_dot(name), i = dot;
    if (_stricmp(name + dot, ".bmp") != 0) return 0;
    while (i > 0 && name[i - 1] >= '0' && name[i - 1] <= '9') i--;
    return i < dot ? i : 0;
}

static void book_photo_name(void *dib, char *path, char *page)
{
    char p[PHOTO_PATH + 16], q[PHOTO_PATH + 16];
    size_t pn = book_number_at(path), qn = book_number_at(page);
    const char *ext;
    int n;

    if (!pn || !qn || pn > PHOTO_PATH || qn > PHOTO_PATH ||
        strcmp(path + pn, page + qn) != 0) {
        logf("[photo] the Baby Book's name \"%s\" is not one Brightz knows -- "
             "left as it is", path);
        return;
    }
    ext = photo_book_source(dib) != PHOTO_ENGINES && new_baby_book()
              ? ".png" : ".bmp";
    memcpy(p, path, pn);
    memcpy(q, page, qn);
    for (n = atoi(path + pn); n > 0 && n < 1000000; n++) {
        sprintf(p + pn, "%d", n);
        if (photo_name_taken(p, strlen(p))) continue;
        sprintf(p + pn, "%d%s", n, ext);
        sprintf(q + qn, "%d%s", n, ext);
        if (strlen(p) < PHOTO_PATH && strlen(q) < PHOTO_PATH) {
            strcpy(path, p);
            strcpy(page, q);
        }
        logf("[photo] a Baby Book photograph: \"%s\"%s", page,
             ext[1] == 'p' ? "" : " -- a BMP, which is what the game's own "
             "book reads; with the new Baby Book installed it is a PNG");
        return;
    }
}

static void __fastcall hook_BookPhotoName(void *self, void *edx, char *path,
                                          char *page, const char *baby)
{
    (void)edx;
    g_origBookPhotoName(self, NULL, path, page, baby);
    __try {
        book_photo_name(*(void **)((char *)self + OFF_BookDialog_picture), path,
                        page);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("!!! exception 0x%08X naming a photograph for a Baby Book -- it "
             "keeps the game's name", GetExceptionCode());
    }
}

static int g_photoCallPatched = 0;
static int g_photoUnpatchedSaid = 0;

static void *__fastcall hook_MakePictureFromBuffer(void *self, void *edx,
                                                   const int *rect)
{
    int owner = g_snapshotOwner;
    int camera = g_photoMode || photo_is_camera(self);
    int composed = 0;
    void *result;

    (void)edx;
    g_snapshotOwner = 0;
    if (camera) g_photoBlind = 1;

    result = g_origMakePicture(self, NULL, rect);

    if (g_renderDisabled || !result || !rect) {
        photo_pool_leave();
        return result;
    }

    __try {
        if (camera) {
            photo_pool_enter();
            if (!g_photoCallPatched && !g_photoUnpatchedSaid) {
                g_photoUnpatchedSaid = 1;
                logf("!!! a photograph was taken, but the camera's sprite draw "
                     "is not routed through the captures (see the patch at "
                     "startup) -- it has no layers, so it comes out in the "
                     "stock palette.");
            }
            if (photo_compose_layers(self, rect)) {
                int order = photo_picture_matches(self, rect, result);
                if (!order) {
                    if (g_picDiagLeft > 0) {
                        g_picDiagLeft--;
                        logf("[photo] the picture from port 0x%08X is not a "
                             "copy of the rect it was made from -- it keeps "
                             "the stock palette and no PNG is written",
                             (unsigned)self);
                    }
                } else {
                    composed = 1;
                    if (!g_noPhotoPalette)
                        photo_reindex(self, rect, result, order);
                }
            }
            photo_note(result, composed);
        } else if (owner > 0 && owner < MAX_OWNERS && g_owners[owner].used) {
            int done = repalette_picture(result, owner);
            if (g_picDiagLeft > 0) {
                g_picDiagLeft--;
                logf("[photo] portrait from port 0x%08X -> owner %d (%s) %s",
                     (unsigned)self, owner, g_owners[owner].name,
                     done ? "palette baked in"
                          : "NOT an 8bpp packed DIB -- left alone");
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("!!! exception 0x%08X while colouring a photograph -- the picture "
             "keeps the stock palette", GetExceptionCode());
    }
    photo_pool_leave();
    return result;
}

typedef void(__fastcall *LoadLinezFileStuff_t)(void *self, void *edx,
                                               const char *name);
static LoadLinezFileStuff_t g_origLoadLinezFileStuff = NULL;

typedef int(__fastcall *GetAdoptedIndex_t)(void *self, void *edx, int which);

static int baby_registry_index(void *sprite)
{
    unsigned char **shl = (unsigned char **)BZ(VA_g_ShlGlobals);
    void **vtbl;
    GetAdoptedIndex_t getIndex;

    if (!shl || !*shl) return -1;
    if (*(int *)(*shl + OFF_ShlGlobals_adoptOK) == 0) return -1;

    vtbl = *(void ***)sprite;
    getIndex = (GetAdoptedIndex_t)vtbl[VTOFF_GetAdoptedIndex / 4];
    return getIndex(sprite, NULL, 1);
}

static const char *baby_name_at(int idx)
{
    char *data = *(char **)BZ(VA_s_AdoptedPetLoadInfo);
    int count = *(int *)BZ(VA_s_AdoptedPetLoadCount);
    if (!data || idx < 0 || idx >= count) return NULL;
    return data + (size_t)idx * SIZEOF_LoadInfo + OFF_LoadInfo_name;
}

#define PAL_DIR_NONE          0
#define PAL_DIR_USING_BABYPIC 1
#define PAL_DIR_NAMED         2
#define PAL_DIR_BAD           3
#define PAL_NAME_MAX          96

#define PALSRC_STOCK   0
#define PALSRC_BABYPIC 1
#define PALSRC_FILE    2

static const char *lnz_next_line(const char *p, char *line, size_t n)
{
    const char *e = p;
    size_t len = 0;
    char *s;

    while (*e && *e != '\n' && *e != '\r') e++;
    for (; p < e && *p != ';'; p++)
        if (len + 1 < n) line[len++] = *p;
    line[len] = 0;
    while (len && (line[len - 1] == ' ' || line[len - 1] == '\t')) line[--len] = 0;
    for (s = line; *s == ' ' || *s == '\t'; s++) { }
    if (s != line) memmove(line, s, strlen(s) + 1);
    while (*e == '\n' || *e == '\r') e++;
    return *e ? e : NULL;
}

static int lnz_palette_value(const char *value, char *name, size_t n)
{
    size_t len = strlen(value);
    int tooLong;
    const char *c;

    name[0] = 0;
    if (_stricmp(value, "using_babypic") == 0) return PAL_DIR_USING_BABYPIC;

    if (len > 4 && _stricmp(value + len - 4, ".bmp") == 0) len -= 4;
    tooLong = len >= PAL_NAME_MAX || len >= n;
    if (len >= n) len = n - 1;
    memcpy(name, value, len);
    name[len] = 0;

    if (len == 0 || tooLong || name[0] == '.') return PAL_DIR_BAD;
    for (c = name; *c; c++)
        if ((unsigned char)*c < 0x20 || strchr("\\/:*?\"<>|", *c)) return PAL_DIR_BAD;
    return PAL_DIR_NAMED;
}

static int lnz_palette_directive(const char *text, char *name, size_t n)
{
    char line[256];
    const char *p = text;

    name[0] = 0;
    while (p) {
        p = lnz_next_line(p, line, sizeof(line));
        if (_stricmp(line, "[palette]") != 0) continue;
        while (p) {
            p = lnz_next_line(p, line, sizeof(line));
            if (!line[0]) continue;
            if (line[0] == '[') return PAL_DIR_NONE;
            return lnz_palette_value(line, name, n);
        }
        return PAL_DIR_NONE;
    }
    return PAL_DIR_NONE;
}

#define OUTLINE_HAS_SKIP   1
#define OUTLINE_HAS_COLOUR 2
static int lnz_outline_sections(const char *text, int have, OutlineRules *r,
                                char *bad, size_t badn)
{
    char line[256];
    const char *p = text;
    int in = 0, found = 0;

    while (p) {
        char *q = line, *end;
        p = lnz_next_line(p, line, sizeof(line));
        if (line[0] == '[') {
            in = _stricmp(line, "[Exclude Black Outline]") == 0 ? OUTLINE_HAS_SKIP
               : _stricmp(line, "[Global Outline Override]") == 0 ? OUTLINE_HAS_COLOUR
               : 0;
            if (in == OUTLINE_HAS_COLOUR && (found & in)) in = 0;
            if (have & in) in = 0;
            found |= in;
            continue;
        }
        while (in) {
            long v;
            while (*q == ' ' || *q == '\t' || *q == ',') q++;
            if (!*q) break;
            v = strtol(q, &end, 10);
            if (end == q || (*end && !strchr(" \t,", *end)) || v < 0 ||
                v >= (in == OUTLINE_HAS_SKIP ? OUTLINE_BALL_MAX : 256) ||
                (in == OUTLINE_HAS_COLOUR && v == BZ_TRANSPARENT_INDEX)) {
                if (!bad[0]) _snprintf(bad, badn - 1, "%s", q);
                break;
            }
            q = end;
            if (in == OUTLINE_HAS_COLOUR) {
                r->colourPlus1 = (int)v + 1;
                in = 0;
            } else if (!(r->skip[v >> 3] >> (v & 7) & 1)) {
                r->skip[v >> 3] |= (unsigned char)(1 << (v & 7));
                r->skipN++;
                if (v > r->skipTop) r->skipTop = (int)v;
            }
        }
    }
    return found;
}

static int table_entries_differ(const unsigned char *a, const unsigned char *b)
{
    int i, n = 0;
    for (i = 0; i < 256; i++)
        if (memcmp(a + i * 4, b + i * 4, 3) != 0) n++;
    return n;
}

typedef struct {
    int source;
    int useBabypic;
    unsigned char table[0x400];
    char file[MAX_PATH];
} PalChoice;

static void choose_baby_palette(const char *name, const char *pic, int dir,
                                const char *dirName, PalChoice *pc)
{
    const unsigned char *stock = (const unsigned char *)BZ(VA_bmiColors);
    char why[240];
    int havePic = GetFileAttributesA(pic) != INVALID_FILE_ATTRIBUTES;

    memset(pc, 0, sizeof(*pc));
    pc->source = PALSRC_STOCK;
    pc->useBabypic = havePic;
    memcpy(pc->table, stock, 0x400);

    if (dir == PAL_DIR_BAD)
        logf("[palette] \"%s\": her LNZ has a [Palette] section but \"%s\" cannot be "
             "a palette name (it must be a plain file name, no folders)",
             name, dirName);

    if (havePic) {
        if (read_babypic_palette(pic, pc->table)) {
            pc->source = PALSRC_BABYPIC;
            if (dir == PAL_DIR_NAMED)
                logf("[palette] \"%s\": her LNZ names the palette \"%s\" and her "
                     ".babypic carries one too -- the .babypic wins", name, dirName);
            return;
        }
    } else if (dir == PAL_DIR_USING_BABYPIC) {
        logf("[palette] \"%s\": her LNZ says [Palette] using_babypic and there is no "
             "%s.babypic in Resource\\Brightz -- the game's palette", name, name);
    }

    if (dir == PAL_DIR_NAMED) {
        if (named_palette_load(dirName, pc->table, pc->file, sizeof(pc->file),
                               why, sizeof(why))) {
            pc->source = PALSRC_FILE;
            logf("[palette] \"%s\": [Palette] %s -> %s (%d of 256 entries differ from "
                 "the game's)", name, dirName, pc->file,
                 table_entries_differ(pc->table, stock));
            return;
        }
        logf("[palette] \"%s\": [Palette] %s -> %s: %s",
             name, dirName, pc->file, why);
    }
    if (dir == PAL_DIR_NAMED || dir == PAL_DIR_BAD) {
        char cut[80];
        size_t k = 0;
        while (k < sizeof(cut) - 1 && named_pal_char((unsigned char)dirName[k])) {
            cut[k] = dirName[k];
            k++;
        }
        while (k && cut[k - 1] == ' ') k--;
        cut[k] = 0;
        if (k && strcmp(cut, dirName) != 0 &&
            named_palette_load(cut, pc->table, pc->file, sizeof(pc->file), why, sizeof(why))) {
            pc->source = PALSRC_FILE;
            logf("[palette] \"%s\": [Palette] %s -> read as \"%s\", %s", name, dirName,
                 cut, pc->file);
            return;
        }
        memcpy(pc->table, stock, 0x400);
        logf("[palette] \"%s\": the game's palette", name);
    }
}

typedef char *(__fastcall *StrstreambufStr_t)(void *sb, void *edx);
static StrstreambufStr_t g_strstreambufStr = NULL;

static StrstreambufStr_t strstreambuf_str_fn(void)
{
    MEMORY_BASIC_INFORMATION mbi;
    StrstreambufStr_t fn;

    if (g_strstreambufStr) return g_strstreambufStr;
    fn = *(StrstreambufStr_t *)BZ(VA_IAT_strstreambuf_str);
    if (!fn || !VirtualQuery((const void *)fn, &mbi, sizeof(mbi)) ||
        mbi.State != MEM_COMMIT ||
        !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                         PAGE_EXECUTE_WRITECOPY))) {
        logf("[palette] the engine's strstreambuf::str import at 0x%08X is 0x%08X, "
             "which is not code -- her LNZ cannot be read for a [Palette]",
             (unsigned)BZ(VA_IAT_strstreambuf_str), (unsigned)fn);
        return NULL;
    }
    g_strstreambufStr = fn;
    return fn;
}

static const char *linez_cached_text(const char *linez)
{
    const char *o;
    const int *vbt;
    int off;
    void *sb;
    StrstreambufStr_t str;

    if (!region_readable(linez + OFF_Linez_cachedBytes, 4)) return NULL;
    o = *(const char *const *)(linez + OFF_Linez_cachedBytes);
    if (!o || !region_readable(o, 4)) return NULL;
    vbt = *(const int *const *)o;
    if (!vbt || !region_readable(vbt, 8)) return NULL;
    off = vbt[1];
    if (off <= 0 || off > 0x400 || !region_readable(o + off, 8)) return NULL;
    sb = *(void *const *)(o + off + 4);
    if (!sb || !region_readable(sb, 4)) return NULL;
    str = strstreambuf_str_fn();
    return str ? str(sb, NULL) : NULL;
}

static int text_terminated(const char *t, size_t max)
{
    size_t i;
    for (i = 0; i < max; i++)
        if (!t[i]) return 1;
    return 0;
}

static const char *baby_lnzinfo(int idx)
{
    char *vec = *(char **)BZ(VA_s_AdoptedPetPetzInfo);
    int cnt = *(int *)BZ(VA_s_AdoptedPetPetzInfo + 4);
    char *pi = NULL;

    if (vec && idx >= 0 && idx < cnt &&
        region_readable(vec + (size_t)idx * SIZEOF_PetzInfoSlot, SIZEOF_PetzInfoSlot))
        pi = *(char **)(vec + (size_t)idx * SIZEOF_PetzInfoSlot + OFF_PetzInfoSlot_ptr);
    if (pi && region_readable(pi + OFF_PetzInfo_lnzInfo, 4))
        return pi + OFF_PetzInfo_lnzInfo;
    return NULL;
}

static const unsigned linezOff[2] = { OFF_LnzInfo_adultLinez,
                                      OFF_LnzInfo_kittenLinez };
static int baby_lnz_palette_directive(int idx, char *name, size_t n, int *texts)
{
    int dir = PAL_DIR_NONE, i;

    name[0] = 0;
    *texts = 0;
    __try {
        const char *lnz = baby_lnzinfo(idx);
        for (i = 0; lnz && i < 2 && dir == PAL_DIR_NONE; i++) {
            const char *text = linez_cached_text(lnz + linezOff[i]);
            if (text && text_terminated(text, 4u << 20)) {
                (*texts)++;
                dir = lnz_palette_directive(text, name, n);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("[palette] exception 0x%08X reading her LNZ for a [Palette] section -- "
             "none", GetExceptionCode());
        dir = PAL_DIR_NONE;
        name[0] = 0;
        *texts = 0;
    }
    return dir;
}

static void baby_outline_rules(int idx, int owner, const char *name)
{
    OutlineRules r;
    char bad[48], list[200];
    int have = 0, i;
    size_t n = 0;

    if (owner <= 0 || owner >= MAX_OWNERS) return;
    memset(&r, 0, sizeof(r));
    memset(bad, 0, sizeof(bad));
    __try {
        const char *lnz = baby_lnzinfo(idx);
        for (i = 0; lnz && i < 2; i++) {
            const char *t = linez_cached_text(lnz + linezOff[i]);
            if (t && text_terminated(t, 4u << 20))
                have |= lnz_outline_sections(t, have, &r, bad, sizeof(bad));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("[outline] exception 0x%08X reading \"%s\"'s LNZ -- her outline is "
             "the game's", GetExceptionCode(), name);
        return;
    }
    g_outlineRules[owner] = r;
    if (r.skipN) {
        list[0] = 0;
        for (i = 0; i <= r.skipTop && n < sizeof(list) - 8; i++)
            if (r.skip[i >> 3] >> (i & 7) & 1)
                n += sprintf(list + n, " %d", i);
        logf("[outline] \"%s\": no outline on %d of her ballz:%s%s", name, r.skipN,
             list, i <= r.skipTop ? " ..." : "");
    }
    if (r.colourPlus1)
        logf("[outline] \"%s\": her outline is colour %d of her palette", name,
             r.colourPlus1 - 1);
    if (bad[0])
        logf("[outline] \"%s\": \"%s\" is passed over. [Exclude Black Outline] takes "
             "ball numbers, 0 to %d; [Global Outline Override] takes one colour "
             "number, 0 to 255 and not %d, which is the game's transparent one",
             name, bad, OUTLINE_BALL_MAX - 1, BZ_TRANSPARENT_INDEX);
}

static void named_palettes_of_the_adopted(int count)
{
    static int done = 0;
    int i, texts, reached = 0, named = 0;

    if (done || count <= 0) return;
    done = 1;
    for (i = 0; i < count; i++) {
        char dirName[PAL_NAME_MAX], file[MAX_PATH], why[240];
        unsigned char table[0x400];
        int dir = baby_lnz_palette_directive(i, dirName, sizeof(dirName), &texts);
        if (texts) reached++;
        if (dir == PAL_DIR_NAMED &&
            named_palette_load(dirName, table, file, sizeof(file), why, sizeof(why)))
            named++;
    }
    logf("[palette] %d adopted: the LNZ of %d could be read, %d of them name a palette "
         "in Resource\\Palettes", count, reached, named);
}

static void babyzpalettes_off(void);

static void __fastcall hook_LoadLinezFileStuff(void *self, void *edx,
                                               const char *lnzName)
{
    (void)edx;
    __try {
        babyzpalettes_off();
        int idx = baby_registry_index(self);
        const char *name = baby_name_at(idx);
        int count = *(int *)BZ(VA_s_AdoptedPetLoadCount);

        named_palettes_of_the_adopted(count);
        if (name) {
            char pic[MAX_PATH];
            char dirName[PAL_NAME_MAX];
            PalChoice pc;
            int dir, owner, texts;

            _snprintf(pic, sizeof(pic) - 1, "%s\\Resource\\Brightz\\%s.babypic",
                      g_gameDir, name);
            pic[sizeof(pic) - 1] = 0;

            dir = baby_lnz_palette_directive(idx, dirName, sizeof(dirName), &texts);
            if (texts == 0)
                logf("[palette] \"%s\": none of her LNZ text could be reached in the "
                     "registry, so a [Palette] section in it cannot be seen", name);
            choose_baby_palette(name, pic, dir, dirName, &pc);

            owner = claim_owner(self, name, pc.table);
            baby_outline_rules(idx, owner, name);

            if (pc.source == PALSRC_BABYPIC) {
                logf("[baby] sprite=0x%08X idx=%d/%d name=\"%s\" lnz=\"%s\" "
                     "-> owner %d, palette loaded",
                     (unsigned)self, idx, count, name,
                     lnzName ? lnzName : "(null)", owner);
            } else if (pc.useBabypic && pc.source == PALSRC_FILE) {
                logf("[baby] sprite=0x%08X idx=%d/%d name=\"%s\" lnz=\"%s\" "
                     "-> owner %d; %s.babypic has no readable PALETTE, so her "
                     "colours are her LNZ's [Palette] %s -- her textures are "
                     "still taken from the .babypic",
                     (unsigned)self, idx, count, name,
                     lnzName ? lnzName : "(null)", owner, name, dirName);
            } else if (pc.useBabypic) {
                logf("[baby] sprite=0x%08X idx=%d/%d name=\"%s\" lnz=\"%s\" "
                     "-> owner %d; %s.babypic has no readable PALETTE, so "
                     "it carries the STOCK palette -- her textures are "
                     "still taken from it",
                     (unsigned)self, idx, count, name,
                     lnzName ? lnzName : "(null)", owner, name);
            } else if (pc.source == PALSRC_FILE) {
                logf("[baby] sprite=0x%08X idx=%d/%d name=\"%s\" lnz=\"%s\" "
                     "-> owner %d, palette %s from Resource\\Palettes; no "
                     "%s.babypic, so her textures are the engine's own",
                     (unsigned)self, idx, count, name,
                     lnzName ? lnzName : "(null)", owner, dirName, name);
            } else {
                logf("[baby] sprite=0x%08X idx=%d/%d name=\"%s\" lnz=\"%s\" -- "
                     "no %s.babypic -> owner %d carrying the STOCK palette, so "
                     "a garment with its own colours still resolves on her",
                     (unsigned)self, idx, count, name,
                     lnzName ? lnzName : "(null)", name, owner);
            }

            if (pc.useBabypic && g_origXTextureCtor)
                loading_baby_arm(pic, name, self);
        } else {
            unsigned char stock[0x400];
            int owner = 0;
            if (region_readable(BZ(VA_bmiColors), 0x400)) {
                memcpy(stock, BZ(VA_bmiColors), 0x400);
                owner = claim_owner(self, "a baby not adopted yet", stock);
            }
            logf("[baby] sprite=0x%08X  idx=%d/%d  (not an adopted baby yet)  "
                 "lnz=\"%s\" -> owner %d carrying the STOCK palette",
                 (unsigned)self, idx, count, lnzName ? lnzName : "(null)", owner);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("[baby] exception 0x%08X identifying a baby -- ignoring",
             GetExceptionCode());
    }
    g_origLoadLinezFileStuff(self, NULL, lnzName);
    loading_baby_disarm();
}

static void *hook_function(unsigned va, const char *expect, int stolen,
                           void *replacement, const char *label)
{
    unsigned char *target = (unsigned char *)BZ(va);
    void *tramp;

    if (memcmp(target, expect, stolen) != 0) {
        logf("%s @ 0x%08X prologue is %02X %02X %02X %02X %02X -- not what we "
             "expect. SOMETHING ELSE HOOKED IT. Refusing to detour.",
             label, (unsigned)target,
             target[0], target[1], target[2], target[3], target[4]);
        return NULL;
    }
    tramp = make_trampoline(target, stolen);
    if (!tramp) {
        logf("%s: could not allocate a trampoline", label);
        return NULL;
    }
    if (!install_jmp(target, replacement, stolen)) {
        logf("%s: could not install the detour", label);
        return NULL;
    }
    logf("detoured %s @ 0x%08X -> 0x%08X (trampoline 0x%08X)",
         label, (unsigned)target, (unsigned)replacement, (unsigned)tramp);
    return tramp;
}

static int patch_call_site(unsigned va, const char *expect, int len,
                           void *replacement, const char *label)
{
    unsigned char *site = (unsigned char *)BZ(va);
    DWORD oldProt;

    if (len < 5 || memcmp(site, expect, len) != 0) {
        logf("%s @ 0x%08X is %02X %02X %02X %02X %02X %02X -- not the untouched "
             "original. SOMETHING ELSE PATCHED IT. Refusing.", label,
             (unsigned)site, site[0], site[1], site[2], site[3], site[4],
             site[5]);
        return 0;
    }
    if (!VirtualProtect(site, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        logf("%s: VirtualProtect on 0x%08X failed (err %lu)", label,
             (unsigned)site, GetLastError());
        return 0;
    }
    site[0] = 0xE8;
    *(int *)(site + 1) = (int)replacement - (int)(site + 5);
    if (len > 5) memset(site + 5, 0x90, len - 5);
    VirtualProtect(site, len, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), site, len);
    logf("patched %s @ 0x%08X -> call 0x%08X", label, (unsigned)site,
         (unsigned)replacement);
    return 1;
}

#define CLO_TYPE_OF(ci)  (*(const int *)((const char *)(ci) + 4))
#define BZ_KIND_FIRST    2
#define BZ_KIND_COUNT    16
#define BZ_MAX_WORN_KINDS 15
#define BZ_MAX_PARTS_TOTAL 16
#define BZ_SPEC_SIZE     0xC4
#define BZ_SPEC_SLOTS    0x15

static int g_layerSlots = 0;

static int clo_total(const unsigned char *c)
{
    return *(const int *)(c + OFF_Clothing_flatCount) +
           *(const int *)(c + OFF_Clothing_addCount);
}

static const unsigned char *clo_elem(const unsigned char *c, int i)
{
    int nFlat = *(const int *)(c + OFF_Clothing_flatCount);

    if (i < nFlat)
        return *(const unsigned char *const *)(c + OFF_Clothing_flat) +
               (size_t)i * SIZEOF_FlatClothingInfo;
    return *(const unsigned char *const *)(c + OFF_Clothing_add) +
           (size_t)(i - nFlat) * SIZEOF_AddClothingInfo;
}

static const unsigned char *clothing_of_worn(const void *ci)
{
    const unsigned char *ballz, *holder, *linez, *clothing;

    if (!ci || !region_rw((const char *)ci + OFF_ClothingInfo_ballz, 4)) return NULL;
    ballz = *(const unsigned char *const *)((const char *)ci + OFF_ClothingInfo_ballz);
    if (!ballz || !region_rw(ballz + OFF_XBallz_holder, 4)) return NULL;
    holder = *(const unsigned char *const *)(ballz + OFF_XBallz_holder);
    if (!holder || !region_rw(holder + OFF_XBallz_linez, 4)) return NULL;
    linez = *(const unsigned char *const *)(holder + OFF_XBallz_linez);
    if (!linez || !region_rw(linez + OFF_Linez_clothing, 4)) return NULL;
    clothing = *(const unsigned char *const *)(linez + OFF_Linez_clothing);
    if (!clothing || !region_rw(clothing, OFF_Clothing_addCount + 4)) return NULL;
    return clothing;
}

static const unsigned char *topmost_worn(const unsigned char *clothing)
{
    const unsigned char *best = NULL;
    unsigned bestLayer = 0;
    int i, total = clo_total(clothing);

    if (total < 0 || total > 4 * BZ_MAX_LAYERS) return NULL;
    for (i = 0; i < total; i++) {
        const unsigned char *g = clo_elem(clothing, i);
        unsigned layer;
        if (!g || !region_rw(g, OFF_Flat_layer + 4)) return NULL;
        if (!*(const int *)(g + OFF_Flat_worn)) continue;
        layer = *(const unsigned *)(g + OFF_Flat_layer);
        if (!best || layer >= bestLayer) {
            best = g;
            bestLayer = layer;
        }
    }
    return best;
}

typedef int(__fastcall *StockIsWorn_t)(void *self, void *edx, int kind, int deep);
typedef void *(__fastcall *StockRemoveSlot_t)(void *self, void *edx, int kind,
                                              void *ballz);
typedef void(__fastcall *StockTakeOff_t)(void *ci, void *edx);
typedef void(__fastcall *StockPutOnAll_t)(void *self, void *edx, void *ballz,
                                          int flag);
typedef void(__fastcall *StockFixup_t)(void *self, void *edx, void *ss,
                                       const void *pt);
typedef void *(__fastcall *StockGetBallz_t)(void *self, void *edx);
typedef void(__fastcall *StockChanged_t)(void *ballz, void *edx);
typedef void(__fastcall *StockSaveSpec_t)(void *self, void *edx, void *out);

static StockSaveSpec_t g_origSaveSpec = NULL;
static StockGetBallz_t g_origTakeOffAll = NULL;

static int __fastcall bz_IsBeingWorn(void *self, void *edx, int kind, int deep)
{
    const unsigned char *c = (const unsigned char *)self;

    (void)edx;
    if ((unsigned)(kind - BZ_KIND_FIRST) < (unsigned)BZ_KIND_COUNT && c &&
        region_rw(c, OFF_Clothing_addCount + 4)) {
        int total = clo_total(c), i, stacking = 0;

        if (total >= 0 && total <= 4 * BZ_MAX_LAYERS) {
            for (i = 0; i < total; i++) {
                const unsigned char *g = clo_elem(c, i);
                if (g && region_rw(g, 8) &&
                    (unsigned)(CLO_TYPE_OF(g) - BZ_KIND_FIRST) <
                        (unsigned)BZ_KIND_COUNT)
                    stacking++;
            }
            if (stacking > BZ_MAX_WORN_KINDS) return 1;
            return total > BZ_MAX_PARTS_TOTAL;
        }
    }
    return ((StockIsWorn_t)BZ(VA_Clothing_IsBeingWorn))(self, NULL, kind, deep);
}

static void *__fastcall bz_RemoveSlot(void *self, void *edx, int kind, void *ballz)
{
    (void)edx;
    if ((unsigned)(kind - BZ_KIND_FIRST) < (unsigned)BZ_KIND_COUNT) return self;
    return ((StockRemoveSlot_t)BZ(VA_Clothing_RemoveSlot))(self, NULL, kind, ballz);
}

static void __fastcall bz_TakeOff(void *ci, void *edx)
{
    const unsigned char *clothing;
    StockTakeOff_t takeOff = (StockTakeOff_t)BZ(VA_ClothingInfo_TakeOff);
    int left;

    (void)edx;
    if (!ci || !region_rw((const char *)ci + OFF_ClothingInfo_ballz, 4)) return;
    if (!*(void *const *)((const char *)ci + OFF_ClothingInfo_ballz))
        return;
    clothing = clothing_of_worn(ci);
    if (!clothing) {
        takeOff(ci, NULL);
        return;
    }
    for (left = clo_total(clothing); left > 0; left--) {
        const unsigned char *top = topmost_worn(clothing);
        if (!top) break;
        takeOff((void *)top, NULL);
    }
    memset((void *)(clothing + OFF_Clothing_flags), 0, BZ_GEO_MAXBALLS);
}

static void __fastcall bz_Fixup(void *clothing, void *edx, void *ss, const void *pt)
{
    void *ballz = NULL;

    (void)edx;
    if (ss && region_rw((const char *)ss + OFF_ScriptSprite_ballz, 4))
        ballz = *(void **)((const char *)ss + OFF_ScriptSprite_ballz);
    if (clothing && ballz)
        ((StockPutOnAll_t)BZ(VA_Clothing_PutOnAll))(clothing, NULL, ballz, 1);
    ((StockFixup_t)BZ(VA_Clothing_FixupAfterClothingEvent))(clothing, NULL, ss, pt);
}

static void *__fastcall bz_TakeOffAll(void *self, void *edx)
{
    const unsigned char *c = (const unsigned char *)self;
    void *ballz;
    StockTakeOff_t takeOff = (StockTakeOff_t)BZ(VA_ClothingInfo_TakeOff);
    int left, any = 0;

    (void)edx;
    if (!c || !region_rw(c, OFF_Clothing_addCount + 4))
        return g_origTakeOffAll ? g_origTakeOffAll(self, NULL) : NULL;
    ballz = ((StockGetBallz_t)BZ(VA_Clothing_GetBallzWornOn))(self, NULL);
    for (left = clo_total(c); left > 0; left--) {
        const unsigned char *top = topmost_worn(c);
        if (!top) break;
        takeOff((void *)top, NULL);
        any = 1;
    }
    if (any && ballz)
        ((StockChanged_t)BZ(VA_XBallz_ClothesAddBallzChanged))(ballz, NULL);
    memset((void *)(c + OFF_Clothing_flags), 0, BZ_GEO_MAXBALLS);
    return ballz;
}

static void __fastcall bz_SaveSpec(void *self, void *edx, void *out)
{
    const unsigned char *c = (const unsigned char *)self;
    unsigned char *o = (unsigned char *)out;
    int total, i, n = 1;

    (void)edx;
    if (!c || !o || !region_rw(c, OFF_Clothing_addCount + 4) ||
        !region_rw(o, (size_t)BZ_SPEC_SLOTS * BZ_SPEC_SIZE)) {
        if (g_origSaveSpec) g_origSaveSpec(self, NULL, out);
        return;
    }
    memset(o, 0, (size_t)BZ_SPEC_SLOTS * BZ_SPEC_SIZE);
    total = clo_total(c);
    for (i = 0; i < total; i++) {
        const unsigned char *g = clo_elem(c, i);
        if (!g || !region_rw(g, 4 + BZ_SPEC_SIZE)) continue;
        if ((unsigned)(CLO_TYPE_OF(g) - 1) > 0x13u) continue;
        if (n >= BZ_SPEC_SLOTS) {
            logf("[layers] more garments than a save has room for -- the "
                 "oldest %d are kept, the rest are not saved", n - 1);
            break;
        }
        memcpy(o + (size_t)n * BZ_SPEC_SIZE, g + 4, BZ_SPEC_SIZE);
        n++;
    }
}

typedef void(__fastcall *AddXtra_t)(void *linez, void *edx, void *a, void *b,
                                    void *c, void *d, void *e);

static void __fastcall hook_AddXtraBallz(void *linez, void *edx, void *a, void *b,
                                         void *c, void *d, void *e)
{
    unsigned char *lz = (unsigned char *)linez;

    (void)edx;
    ((AddXtra_t)BZ(VA_Linez_AddXtraBallz))(linez, NULL, a, b, c, d, e);
    if (!g_layersOn || !lz || !b || !c) return;
    __try {
        int used = *(const int *)(lz + OFF_Linez_numBalls);
        int first = *(const int *)c;
        int added = *(const int *)((const char *)b + 4);
        int extra = *(const int *)(lz + OFF_Linez_numAddBalls);
        int room, k;

        if ((unsigned)used > (unsigned)BZ_GEO_MAXBALLS || first < 0 || added <= 0)
            return;
        room = BZ_GEO_MAXBALLS - used;
        if (first > room || added > room - first) return;
        if (first > extra || added > extra - first) return;
        for (k = 0; k < added; k++) {
            size_t at = (size_t)(used + first + k) * 0x14 + OFF_Linez_ballRotate;
            if (region_rw(lz + at, 1)) lz[at] = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("!!! exception 0x%08X clearing an added garment's rotation flags -- "
             "ignored", GetExceptionCode());
    }
}

static int geometry_fits(void *ci, void *ballz)
{
    const unsigned char *holder, *linez;
    void *vt;
    unsigned used, extra, counter, addBalls, addCounter;

    if (!ci || !ballz) return 0;
    if (!region_rw(ci, 4)) return 0;
    vt = *(void **)ci;
    if (vt == BZ(VA_vtbl_FlatClothingInfo)) return 1;
    if (vt != BZ(VA_vtbl_AddClothingInfo)) return 0;
    if (!region_rw(ci, OFF_Add_counter + 4)) return 0;
    if (!region_rw((const char *)ballz + OFF_XBallz_holder, 4)) return 0;
    holder = *(const unsigned char *const *)((const char *)ballz + OFF_XBallz_holder);
    if (!holder || !region_rw(holder + OFF_XBallz_linez, 4)) return 0;
    linez = *(const unsigned char *const *)(holder + OFF_XBallz_linez);
    if (!linez || !region_rw(linez + OFF_Linez_geoCounter, 4) ||
        !region_rw(linez + OFF_Linez_numBalls, 8))
        return 0;

    used = *(const unsigned *)(linez + OFF_Linez_numBalls);
    extra = *(const unsigned *)(linez + OFF_Linez_numAddBalls);
    counter = *(const unsigned *)(linez + OFF_Linez_geoCounter);
    addBalls = *(const unsigned *)((const char *)ci + OFF_Add_extraBalls);
    addCounter = *(const unsigned *)((const char *)ci + OFF_Add_counter);

    if (used > BZ_GEO_MAXBALLS || extra > BZ_GEO_MAXEXTRA) return 0;
    if (BZ_GEO_MAXBALLS - used < extra) return 0;
    if (counter > BZ_GEO_MAXCOUNTER) return 0;
    if (BZ_GEO_MAXEXTRA - extra < addBalls) return 0;
    if (BZ_GEO_MAXBALLS - (extra + used) < addBalls) return 0;
    return (BZ_GEO_MAXCOUNTER - counter) >= addCounter;
}

static HMODULE self_module(void)
{
    MEMORY_BASIC_INFORMATION mbi;
    return VirtualQuery((const void *)self_module, &mbi, sizeof(mbi))
               ? (HMODULE)mbi.AllocationBase : NULL;
}

static int foreign_module_path(const void *addr, char *out, size_t cap)
{
    MEMORY_BASIC_INFORMATION mbi;

    if (!VirtualQuery(addr, &mbi, sizeof(mbi)) || !mbi.AllocationBase) return 0;
    if ((unsigned char *)mbi.AllocationBase == g_bzBase ||
        (HMODULE)mbi.AllocationBase == self_module())
        return 0;
    return GetModuleFileNameA((HMODULE)mbi.AllocationBase, out, (DWORD)cap) != 0;
}

static int path_names_babyzplus(const char *path)
{
    const char *p = strrchr(path, '\\');
    char low[MAX_PATH];
    size_t i;

    p = p ? p + 1 : path;
    for (i = 0; p[i] && i < sizeof(low) - 1; i++)
        low[i] = (char)((p[i] >= 'A' && p[i] <= 'Z') ? p[i] + 32 : p[i]);
    low[i] = 0;
    return strstr(low, "babyz+") != NULL;
}

static int give_back_site(unsigned va, const unsigned char *stock, int len,
                          const char *what)
{
    unsigned char *site = (unsigned char *)BZ(va);
    char path[MAX_PATH];
    DWORD oldProt;
    const unsigned char *dest;

    if (memcmp(site, stock, len) == 0) return 1;
    if (site[0] != 0xE8 && site[0] != 0xE9) {
        logf("[layers] %s @ 0x%08X holds %02X %02X %02X %02X %02X -- not the "
             "stock bytes and not a jump anywhere, so Brightz leaves it alone",
             what, (unsigned)site, site[0], site[1], site[2], site[3], site[4]);
        return 0;
    }
    dest = site + 5 + *(const int *)(site + 1);
    if (!foreign_module_path(dest, path, sizeof(path))) {
        logf("[layers] %s @ 0x%08X jumps to 0x%08X, which is not in a module "
             "Brightz can name -- left alone", what, (unsigned)site,
             (unsigned)dest);
        return 0;
    }
    if (!path_names_babyzplus(path)) {
        logf("[layers] %s @ 0x%08X belongs to %s, not Babyz+ -- left alone",
             what, (unsigned)site, path);
        return 0;
    }
    if (!VirtualProtect(site, len, PAGE_EXECUTE_READWRITE, &oldProt)) return 0;
    memcpy(site, stock, len);
    VirtualProtect(site, len, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), site, len);
    logf("[layers] %s: Babyz+'s copy stepped aside -- Brightz carries this "
         "itself", what);
    return 1;
}

static int give_back_call(unsigned va, unsigned stockTarget, const char *what)
{
    unsigned char b[5];

    b[0] = 0xE8;
    *(int *)(b + 1) = (int)stockTarget - (int)(va + 5);
    return give_back_site(va, b, 5, what);
}

static const struct { unsigned va, len; } g_bpBlocks[] = { { 0x00505996, 0xB1 } };

typedef struct {
    int branches, blocks;
    int left;
} BpUndo;

static int branch_into(const unsigned char *live, int i, int n,
                       const unsigned char *lo, unsigned size)
{
    int s;
    for (s = i; s >= 0 && s > i - 5; s--)
        if ((live[s] == 0xE8 || live[s] == 0xE9) && s + 5 <= n &&
            (unsigned)(live + s + 5 + *(const int *)(live + s + 1) - lo) < size)
            return s;
    return -1;
}

static const unsigned char *bp_saved_call(const unsigned char *bp, unsigned size,
                                          const unsigned char *site)
{
    const unsigned char *dest = site + 5 + *(const int *)(site + 1);
    unsigned i;
    for (i = 0; i + 0x14 <= size; i += 4)
        if (*(const unsigned char *const *)(bp + i) == site &&
            *(const unsigned char *const *)(bp + i + 8) == dest && bp[i + 0x0C] == 0xE8)
            return bp + i + 0x0C;
    return NULL;
}

static int bytes_put(unsigned char *at, const unsigned char *from, int len)
{
    DWORD prot;
    if (!VirtualProtect(at, len, PAGE_EXECUTE_READWRITE, &prot)) return 0;
    memcpy(at, from, len);
    VirtualProtect(at, len, prot, &prot);
    FlushInstructionCache(GetCurrentProcess(), at, len);
    return 1;
}

/* What is its own is not guessed. Babyz.exe is compared with the file it came
 * from, and a difference is BabyzPalettes' when it is a jump or a call INTO
 * BabyzPalettes, or one of the blocks of code it carries a copy of. Anything else
 * that differs -- Babyz+, Babystepz -- is left exactly as it is.
 *
 * With `put` 0 nothing is written and nothing is logged: `left` is then how many
 * of its jumps, calls and blocks stand in the engine's code. */
static void bp_take_out(HMODULE mod, const char *exePath, BpUndo *u, int put)
{
    const unsigned char *bp = (const unsigned char *)mod;
    const IMAGE_NT_HEADERS32 *nh =
        (const IMAGE_NT_HEADERS32 *)(bp + ((const IMAGE_DOS_HEADER *)bp)->e_lfanew);
    const unsigned size = nh->OptionalHeader.SizeOfImage;
    const unsigned char *code = bp + nh->OptionalHeader.BaseOfCode;
    const unsigned codeLen = nh->OptionalHeader.SizeOfCode;
    unsigned fileLen;
    unsigned char *file = read_file_bytes(exePath, 0, &fileLen);
    const IMAGE_SECTION_HEADER *sh;
    int k;

    memset(u, 0, sizeof(*u));
    if (!file || fileLen < 0x1000) {
        logf("[coexist] %s could not be read, so what BabyzPalettes changed cannot be "
             "%s", exePath, put ? "put back" : "told from the game's own code");
        u->left = 1;
        free(file);
        return;
    }
    nh = (const IMAGE_NT_HEADERS32 *)(file + ((const IMAGE_DOS_HEADER *)file)->e_lfanew);
    sh = IMAGE_FIRST_SECTION(nh);
    for (k = 0; k < nh->FileHeader.NumberOfSections; k++) {
        unsigned char *live = g_bzBase + sh[k].VirtualAddress;
        const unsigned char *orig = file + sh[k].PointerToRawData;
        int n = (int)min(sh[k].SizeOfRawData, sh[k].Misc.VirtualSize), i, pass;

        if (!(sh[k].Characteristics & IMAGE_SCN_MEM_EXECUTE) ||
            (sh[k].Characteristics & IMAGE_SCN_MEM_WRITE) ||
            sh[k].PointerToRawData + (unsigned)n > fileLen)
            continue;

        for (i = 0; i < (int)(sizeof(g_bpBlocks) / sizeof(g_bpBlocks[0])); i++) {
            unsigned at = g_bpBlocks[i].va - BZ_PREFERRED_BASE - sh[k].VirtualAddress;
            unsigned len = g_bpBlocks[i].len, j;
            if (at >= (unsigned)n || at + len > (unsigned)n ||
                memcmp(live + at, orig + at, len) == 0)
                continue;
            for (j = 0; j + len <= size; j++)
                if (bp[j] == live[at] && memcmp(bp + j, live + at, len) == 0) break;
            /* not a copy of its own */
            if (j + len > size) continue;
            if (!put) { u->left++; continue; }
            if (bytes_put(live + at, orig + at, (int)len)) {
                u->blocks++;
                logf("[coexist]   0x%08X  %u bytes of its code, put back", g_bpBlocks[i].va, len);
            }
        }

        /* Twice: the second time round only counts what would not go, and it is
         * the only time round when nothing is to be put back. */
        for (pass = put ? 0 : 1; pass < 2; pass++)
            for (i = 0; i < n; i++) {
                const unsigned char *from;
                int s, e;
                if (live[i] == orig[i]) continue;
                s = branch_into(live, i, n, code, codeLen);
                if (s < 0) continue;
                if (pass) { u->left++; i = s + 4; continue; }
                for (e = s + 5; e < n && e < s + 16 && live[e] == 0x90; e++) { }
                from = live[s] == 0xE8 ? bp_saved_call(bp, size, live + s) : NULL;
                if (from && memcmp(from, orig + s, 5) != 0) {
                    logf("[coexist]   0x%08X  a call, put back to 0x%08X, where another "
                         "toy had already sent it", (unsigned)(live + s),
                         (unsigned)(live + s + 5 + *(const int *)(from + 1)));
                } else {
                    logf("[coexist]   0x%08X  %s, put back", (unsigned)(live + s),
                         live[s] == 0xE8 ? "a call" : "the start of a function");
                    from = orig + s;
                }
                if (from != orig + s) e = s + 5;
                if (bytes_put(live + s, from, e - s)) u->branches++;
                i = s + 4;
            }
    }
    free(file);
}

static int is_babyzpalettes(HMODULE m, const char *path)
{
    const char *base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    return _stricmp(base, "BabyzPalettes.toy") == 0 ||
           _stricmp(base, "BabyzPalette.toy") == 0 ||
           GetProcAddress(m, "PaletteBridgeVersion") != NULL;
}

/* A BABYZPALETTES MADE TO RUN BESIDE BRIGHTZ.
 *
 * Nena, who makes BabyzPalettes, sent her experimental build of 26 Dec 2026 so
 * that the two mods could be made to work together. This check was written from
 * that build with her blessing. Its only purpose is to recognise a BabyzPalettes
 * made to run beside Brightz, so that Brightz leaves it running. Such a build
 * lets Brightz draw babyz, clothes and toyz, and says "Running together with
 * Brightz" in its start-up file; its part for this is a section named .bzguard.
 *
 * Either mark says the build was MADE that way: the section, or that text in any
 * section. Neither says it stood down this time. That is looked for in the
 * engine's code, by bp_take_out with nothing put back, and only a build with
 * the mark AND none of its own drawing in the engine is left alone and not
 * spoken of. */
static int bp_beside_brightz(HMODULE mod)
{
    static const char says[] = "Running together with Brightz";
    const unsigned len = sizeof(says) - 1;
    const unsigned char *bp = (const unsigned char *)mod;
    int found = 0;

    __try {
        const IMAGE_NT_HEADERS32 *nh =
            (const IMAGE_NT_HEADERS32 *)(bp + ((const IMAGE_DOS_HEADER *)bp)->e_lfanew);
        const IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nh);
        int k;

        for (k = 0; k < nh->FileHeader.NumberOfSections && !found; k++) {
            const unsigned char *at = bp + sh[k].VirtualAddress;
            unsigned n = min(sh[k].SizeOfRawData, sh[k].Misc.VirtualSize), i;

            if (memcmp(sh[k].Name, ".bzguard", 8) == 0) found = 1;
            for (i = 0; !found && i + len <= n; i++)
                if (at[i] == (unsigned char)says[0] && memcmp(at + i, says, len) == 0)
                    found = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        found = 0;
    }
    return found;
}

static DWORD WINAPI bp_box_thread(LPVOID text)
{
    MessageBoxA(NULL, (const char *)text, "Brightz",
                MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
    return 0;
}
static void bp_box(const char *text)
{
    HANDLE t = CreateThread(NULL, 0, bp_box_thread, (LPVOID)text, 0, NULL);
    if (t) CloseHandle(t);
}
static void (*g_bpTell)(const char *text) = bp_box;

static const char g_bpIgnored[] =
    "BabyzPalettes and Brightz cannot be installed at the same time.\n\n"
    "Both are in Resource\\Toyz, so BabyzPalettes was ignored: Brightz has switched it "
    "off, and nothing on your disk was changed.\n\n"
    "Brightz loads content made for BabyzPalettes, so your babyz, clothes, toyz and "
    "textures should all work as they are. Keep your Resource\\Palettes folder.\n\n"
    "To stop seeing this, close Babyz and take BabyzPalettes.toy out of Resource\\Toyz.";
static const char g_bpStuck[] =
    "BabyzPalettes and Brightz cannot be installed at the same time.\n\n"
    "Both are in Resource\\Toyz, and Brightz could not switch BabyzPalettes off "
    "completely. Please close Babyz and take BabyzPalettes.toy out of "
    "Resource\\Toyz.\n\n"
    "Brightz loads content made for BabyzPalettes, so your babyz, clothes, toyz and "
    "textures should all work as they are. Keep your Resource\\Palettes folder.";

static int g_bpFound = 0, g_bpLooks = 0;
static int g_bpBeside = 0;
static const char *g_engineFile = NULL;

static void bp_meet(HMODULE mod, const char *path, const char *exe, int *off, int *stuck)
{
    BpUndo u;

    g_bpFound++;
    if (bp_beside_brightz(mod)) {
        bp_take_out(mod, exe, &u, 0);
        if (!u.left) {
            g_bpBeside++;
            logf("[coexist] BabyzPalettes is installed as well (%s), in a build made to "
                 "run beside Brightz. None of its own drawing is in the game's code, so "
                 "it is left as it is and the player is not told. Brightz draws babyz, "
                 "clothes and toyz", path);
            return;
        }
        logf("[coexist] BabyzPalettes (%s) is a build made to run beside Brightz, but %d "
             "of its own jump(s), call(s) and block(s) of drawing code stand in the "
             "game's code all the same, so it is treated as any other", path, u.left);
    }
    logf("[coexist] BabyzPalettes is installed as well (%s). The two cannot run "
         "together, so it is switched off: what it changed in the game is put back, "
         "and it stays in memory with nothing calling it", path);
    bp_take_out(mod, exe, &u, 1);
    logf("[coexist] BabyzPalettes: %d jump(s) and call(s) and %d block(s) of code "
         "put back, %d left", u.branches, u.blocks, u.left);
    (*off)++;
    *stuck += u.left;
}

/* Called before Brightz's own hooks go in, and once more when the first baby
 * loads: a disk that does not list files in name order can load BabyzPalettes
 * second. It then finds Brightz's hooks where it expects the game and puts in
 * none of its own, so there is only the player to tell. */
static void babyzpalettes_off(void)
{
    static const char *const names[] = { "BabyzPalettes.toy", "BabyzPalette.toy" };
    MODULEENTRY32 me;
    HMODULE met[8];
    HANDLE snap;
    char exe[MAX_PATH], path[MAX_PATH];
    int more, k, nMet = 0, off = 0, stuck = 0, tries = 0;

    if (g_bpFound || g_bpLooks >= 2) return;
    g_bpLooks++;
    GetModuleFileNameA(NULL, exe, sizeof(exe));
    exe[sizeof(exe) - 1] = 0;
    if (g_engineFile) _snprintf(exe, sizeof(exe) - 1, "%s", g_engineFile);

    /* By name first. The build made to run beside Brightz takes itself out of
     * the list read below: it puts its own Module32First and Module32Next in
     * Brightz's import table, and they pass over it. It is to be seen, and
     * written down, even so. */
    for (k = 0; k < (int)(sizeof(names) / sizeof(names[0])); k++) {
        HMODULE m = GetModuleHandleA(names[k]);
        if (!m) continue;
        if (!GetModuleFileNameA(m, path, sizeof(path))) strcpy(path, names[k]);
        path[sizeof(path) - 1] = 0;
        met[nMet++] = m;
        bp_meet(m, path, exe, &off, &stuck);
    }

    /* ERROR_BAD_LENGTH is the list changing as it was read: ask again. */
    do {
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    } while (snap == INVALID_HANDLE_VALUE && GetLastError() == ERROR_BAD_LENGTH &&
             ++tries < 20);
    if (snap == INVALID_HANDLE_VALUE) {
        logf("[coexist] the loaded toys could not be listed (error %lu), so it is not "
             "known whether BabyzPalettes is one of them under another name",
             GetLastError());
    } else {
        me.dwSize = sizeof(me);
        for (more = Module32First(snap, &me); more; more = Module32Next(snap, &me)) {
            if (!is_babyzpalettes(me.hModule, me.szExePath)) continue;
            for (k = 0; k < nMet && met[k] != me.hModule; k++) { }
            /* met by name already */
            if (k < nMet) continue;
            if (nMet < (int)(sizeof(met) / sizeof(met[0]))) met[nMet++] = me.hModule;
            bp_meet(me.hModule, me.szExePath, exe, &off, &stuck);
        }
        CloseHandle(snap);
    }
    if (off) g_bpTell(stuck ? g_bpStuck : g_bpIgnored);
}

static void *hook_function_chained(unsigned va, const char *expect, int stolen,
                                   void *replacement, const char *label)
{
    unsigned char *target = (unsigned char *)BZ(va);
    unsigned char *tr;
    const unsigned char *dest;
    char path[MAX_PATH];

    if (memcmp(target, expect, stolen) == 0)
        return hook_function(va, expect, stolen, replacement, label);
    if (target[0] != 0xE9 || stolen < 5)
        return hook_function(va, expect, stolen, replacement, label);
    dest = target + 5 + *(const int *)(target + 1);
    if (!foreign_module_path(dest, path, sizeof(path)) || !path_names_babyzplus(path))
        return hook_function(va, expect, stolen, replacement, label);
    if (stolen > 5 && memcmp(target + 5, expect + 5, stolen - 5) != 0)
        return hook_function(va, expect, stolen, replacement, label);

    tr = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE,
                                       PAGE_EXECUTE_READWRITE);
    if (!tr) {
        logf("%s: could not allocate a trampoline", label);
        return NULL;
    }
    tr[0] = 0xE9;
    *(int *)(tr + 1) = (int)(dest - (tr + 5));
    if (!install_jmp(target, replacement, 5)) {
        logf("%s: could not install the detour", label);
        return NULL;
    }
    logf("[coexist] %s @ 0x%08X: Babyz+ got here first (it applies its night "
         "here) -- Brightz goes in front of it and passes every call through; "
         "detoured -> 0x%08X (trampoline 0x%08X -> Babyz+)", label,
         (unsigned)target, (unsigned)replacement, (unsigned)tr);
    return tr;
}

typedef struct {
    unsigned va;
    unsigned stockTarget;
    void *wrapper;
    const char *what;
} LayerSite;

static const LayerSite g_slotSites[] = {
    { VA_Site_IsBeingWorn_A, VA_Clothing_IsBeingWorn, (void *)bz_IsBeingWorn,
      "PutOnNearestEmptySlot's kind-slot check (1)" },
    { VA_Site_IsBeingWorn_B, VA_Clothing_IsBeingWorn, (void *)bz_IsBeingWorn,
      "PutOnNearestEmptySlot's kind-slot check (2)" },
    { VA_Site_RemoveSlot, VA_Clothing_RemoveSlot, (void *)bz_RemoveSlot,
      "AddTo's clearing of the kind slot" },
    { VA_Site_TakeOff_A, VA_ClothingInfo_TakeOff, (void *)bz_TakeOff,
      "RemoveItemFromChrz's take-off (1)" },
    { VA_Site_TakeOff_B, VA_ClothingInfo_TakeOff, (void *)bz_TakeOff,
      "RemoveItemFromChrz's take-off (2)" },
    { VA_Site_Fixup_A, VA_Clothing_FixupAfterClothingEvent, (void *)bz_Fixup,
      "RemoveItemFromChrz's fix-up (1)" },
    { VA_Site_Fixup_B, VA_Clothing_FixupAfterClothingEvent, (void *)bz_Fixup,
      "RemoveItemFromChrz's fix-up (2)" },
};

static const LayerSite g_plainSites[] = {
    { VA_Site_FillCircle, VA_XFillCircleEx, NULL, "the layered ball fill" },
    { VA_Site_AddXtraBallz, VA_Linez_AddXtraBallz, NULL,
      "the add-garment ball setup" },
    { VA_Site_PutOnNearest_A, VA_Clothing_PutOnNearest, NULL,
      "a PutOnNearestEmptySlot caller (1)" },
    { VA_Site_PutOnNearest_B, VA_Clothing_PutOnNearest, NULL,
      "a PutOnNearestEmptySlot caller (2)" },
    { VA_Site_PutOnNearest_C, VA_Clothing_PutOnNearest, NULL,
      "a PutOnNearestEmptySlot caller (3)" },
    { VA_Site_PutOnNearest_D, VA_Clothing_PutOnNearest, NULL,
      "a PutOnNearestEmptySlot caller (4)" },
};

static void layers_take_over(void)
{
    char marker[MAX_PATH];
    size_t i;
    int ok = 1;

    g_layersOn = 0;
    g_layerSlots = 0;
    _snprintf(marker, sizeof(marker) - 1, "%s\\Resource\\Brightz\\_NoLayers",
              g_gameDir);
    marker[sizeof(marker) - 1] = 0;
    if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
        logf("[layers] _NoLayers found -- stacked clothing is OFF; every clothing "
             "site is left exactly as it was found, including anything Babyz+ "
             "did to it");
        return;
    }

    if (GetModuleHandleA("Babyz+.toy"))
        logf("[layers] Babyz+ is loaded. Its clothing layers, its layered fill "
             "and its add-garment rotation fix are replaced by Brightz's own "
             "(same behaviour, drawn through each garment's own palette); the "
             "rest of Babyz+ -- adoption, scenes, day and night -- is untouched");

    for (i = 0; i < sizeof(g_slotSites) / sizeof(g_slotSites[0]); i++)
        ok &= give_back_call(g_slotSites[i].va, g_slotSites[i].stockTarget,
                             g_slotSites[i].what);
    for (i = 0; i < sizeof(g_plainSites) / sizeof(g_plainSites[0]); i++)
        ok &= give_back_call(g_plainSites[i].va, g_plainSites[i].stockTarget,
                             g_plainSites[i].what);
    ok &= give_back_site(VA_ClothingInfo_PutOn,
                         (const unsigned char *)BZ_PUTON_PROLOGUE, BZ_PUTON_STOLEN,
                         "the garment put-on guard");
    ok &= give_back_site(VA_Clothing_SaveSpec,
                         (const unsigned char *)BZ_SAVESPEC_PROLOGUE,
                         BZ_LAYERFN_STOLEN, "SaveClothingSpec");
    ok &= give_back_site(VA_Clothing_TakeOffAll,
                         (const unsigned char *)BZ_TAKEOFFALL_PROLOGUE,
                         BZ_LAYERFN_STOLEN, "TakeOffAll");

    if (!ok) {
        logf("[layers] a clothing site is not in a state Brightz can take over "
             "-- stacked clothing is OFF, and nothing further was changed");
        return;
    }
    g_layersOn = 1;
    logf("[layers] every clothing site is stock; stacked clothing is armed");
}

static void layers_install(void)
{
    size_t i;
    unsigned char b[5];

    if (!g_layersOn) return;

    g_origSaveSpec = (StockSaveSpec_t)hook_function(
        VA_Clothing_SaveSpec, BZ_SAVESPEC_PROLOGUE, BZ_LAYERFN_STOLEN,
        (void *)bz_SaveSpec, "Clothing::SaveClothingSpec");
    g_origTakeOffAll = (StockGetBallz_t)hook_function(
        VA_Clothing_TakeOffAll, BZ_TAKEOFFALL_PROLOGUE, BZ_LAYERFN_STOLEN,
        (void *)bz_TakeOffAll, "Clothing::TakeOffAll");
    if (!g_origSaveSpec || !g_origTakeOffAll) {
        logf("[layers] SaveClothingSpec/TakeOffAll could not be replaced -- the "
             "clothing slots stay stock (one garment per kind). The layered "
             "fill and the geometry guard still run.");
        return;
    }
    for (i = 0; i < sizeof(g_slotSites) / sizeof(g_slotSites[0]); i++) {
        b[0] = 0xE8;
        *(int *)(b + 1) = (int)g_slotSites[i].stockTarget -
                          (int)(g_slotSites[i].va + 5);
        if (!patch_call_site(g_slotSites[i].va, (const char *)b, 5,
                             g_slotSites[i].wrapper, g_slotSites[i].what)) {
            logf("[layers] %s could not be retargeted -- some clothing slots "
                 "now stack and some do not. Create Resource\\Brightz\\_NoLayers "
                 "to switch the feature off.", g_slotSites[i].what);
            return;
        }
    }
    b[0] = 0xE8;
    *(int *)(b + 1) = (int)VA_Linez_AddXtraBallz - (int)(VA_Site_AddXtraBallz + 5);
    patch_call_site(VA_Site_AddXtraBallz, (const char *)b, 5,
                    (void *)hook_AddXtraBallz, "the add-garment ball setup");
    g_layerSlots = 1;
    logf("[layers] stacked clothing is live: kinds 2..17 stack, take-off unwinds "
         "newest first, saves keep every garment, the fill draws every layer");
}

typedef LONG (WINAPI *BztRtlGetVersion)(OSVERSIONINFOW *);
typedef LONG (WINAPI *BztNtQueryTimerRes)(ULONG *, ULONG *, ULONG *);
typedef const char *(__cdecl *BztWineVersion)(void);

static void bzt_machine(void)
{
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    char cpu[49], compat[256];
    SYSTEM_INFO si;
    MEMORYSTATUSEX ms;
    HDC dc;

    {
        BztRtlGetVersion gv = nt ? (BztRtlGetVersion)(void *)
                              GetProcAddress(nt, "RtlGetVersion") : NULL;
        BztWineVersion wv = nt ? (BztWineVersion)(void *)
                            GetProcAddress(nt, "wine_get_version") : NULL;
        OSVERSIONINFOW v;
        memset(&v, 0, sizeof(v));
        v.dwOSVersionInfoSize = sizeof(v);
        if (gv && gv(&v) == 0)
            logf("[machine] Windows %lu.%lu build %lu%s%s", v.dwMajorVersion,
                 v.dwMinorVersion, v.dwBuildNumber,
                 wv ? ", running under Wine " : "", wv ? wv() : "");
        else
            logf("[machine] Windows: version not readable");
    }

    memset(cpu, 0, sizeof(cpu));
    __try {
        int r[4], i;
        __cpuid(r, 0x80000000);
        if ((unsigned)r[0] >= 0x80000004u) {
            for (i = 0; i < 3; i++) {
                __cpuid(r, 0x80000002 + i);
                memcpy(cpu + i * 16, r, 16);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        cpu[0] = 0;
    }
    GetSystemInfo(&si);
    g_bztCpus = si.dwNumberOfProcessors;
    {
        const char *c = cpu;
        size_t len = strlen(cpu);
        while (len && cpu[len - 1] == ' ') cpu[--len] = 0;
        while (*c == ' ') c++;
        logf("[machine] processor: %s; %lu logical processor(s)",
             *c ? c : "(name not readable)", si.dwNumberOfProcessors);
    }

    memset(&ms, 0, sizeof(ms));
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms))
        logf("[machine] memory: %I64u MB, %I64u MB free at start",
             ms.ullTotalPhys >> 20, ms.ullAvailPhys >> 20);

    dc = GetDC(NULL);
    if (dc) {
        logf("[machine] screen: %d x %d, %d bits a pixel%s, %d dpi",
             GetDeviceCaps(dc, HORZRES), GetDeviceCaps(dc, VERTRES),
             GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES),
             (GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE)
                 ? " (a palette device)" : "",
             GetDeviceCaps(dc, LOGPIXELSX));
        ReleaseDC(NULL, dc);
    }

    compat[0] = 0;
    if (GetEnvironmentVariableA("__COMPAT_LAYER", compat, sizeof(compat)) &&
        compat[0])
        logf("[machine] started in compatibility mode: %s", compat);
    else
        logf("[machine] no compatibility mode");

    {
        BztNtQueryTimerRes tr = nt ? (BztNtQueryTimerRes)(void *)
                                GetProcAddress(nt, "NtQueryTimerResolution")
                                   : NULL;
        ULONG coarse, fine, cur;
        if (tr && tr(&coarse, &fine, &cur) == 0)
            logf("[machine] system timer: %.2f ms now (it can go from %.2f to "
                 "%.2f ms)", cur / 10000.0, fine / 10000.0, coarse / 10000.0);
    }

    logf("[machine] the game runs at priority class 0x%lX",
         GetPriorityClass(GetCurrentProcess()));
}

static void bzt_start(void)
{
    LARGE_INTEGER f;
    __int64 a, b;
    int i;

    if (g_loggingOff) return;
    if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0) {
        logf("[timer] this machine has no performance counter -- the frame "
             "timer is off");
        return;
    }
    g_bztFreq = f.QuadPart;
    a = bzt_now();
    for (i = 0; i < 1000; i++) bzt_now();
    b = bzt_now();
    g_bztReadNs = (double)(b - a) * 1e9 / (double)g_bztFreq / 1001.0;
    g_bztReads = 0;
    g_bztWindow = g_bztFreq * BZT_WINDOW_S;
    g_bztLast = g_bztWinStart = bzt_now();
    g_bztOn = 1;
    logf("[timer] on: a summary every %d s of where each second goes. The "
         "performance counter runs at %.3f MHz and one read costs about %.0f ns "
         "here.", BZT_WINDOW_S, (double)g_bztFreq / 1e6, g_bztReadNs);
    bzt_machine();
}

static unsigned g_bztSeenOurs = 0, g_bztSeenFallback = 0, g_bztWindows = 0;

static void bzt_report(__int64 now)
{
    __int64 ticks[BZT_COUNT], worst[BZT_COUNT], wall;
    __int64 gapFrame, gapPresent, gapOutside;
    __int64 thr, thrK, proc, sysBusy, sysAll;
    __int64 dThr, dThrK, dProc, dBusy, dAll;
    unsigned calls[BZT_COUNT], reads, presents;
    double sec, ms[BZT_COUNT], oursMs = 0.0, toMs;
    int order[BZT_COUNT], n = 0, i, j;
    static BztSite site[BZT_SITES];
    int siteN, siteOrder[BZT_SITES];
    unsigned siteLost, queries = 0, checks = 0;
    double checkMs = 0.0;

    g_bztTicks[BZT_OUTSIDE] += now - g_bztLast;
    if (now - g_bztLast > g_bztGapOutside) g_bztGapOutside = now - g_bztLast;
    g_bztLast = now;
    wall = now - g_bztWinStart;
    memcpy(ticks, g_bztTicks, sizeof(ticks));
    memcpy(calls, g_bztCalls, sizeof(calls));
    memcpy(worst, g_bztWorst, sizeof(worst));
    gapFrame = g_bztGapFrame;
    gapPresent = g_bztGapPresent;
    gapOutside = g_bztGapOutside;
    reads = g_bztReads;
    siteN = g_bztSiteN;
    siteLost = g_bztSiteLost;
    memcpy(site, g_bztSite, sizeof(site));
    g_bztSiteN = 0;
    g_bztSiteLost = 0;
    memset(g_bztTicks, 0, sizeof(g_bztTicks));
    memset(g_bztCalls, 0, sizeof(g_bztCalls));
    memset(g_bztWorst, 0, sizeof(g_bztWorst));
    g_bztGapFrame = g_bztGapPresent = g_bztGapOutside = 0;
    g_bztReads = 0;
    g_bztWinStart = now;
    bzt_cpu_read(&thr, &thrK, &proc, &sysBusy, &sysAll);
    dThr = thr - g_bztCpuThread;     dThrK = thrK - g_bztCpuThreadK;
    dProc = proc - g_bztCpuProc;
    dBusy = sysBusy - g_bztCpuSysBusy; dAll = sysAll - g_bztCpuSysAll;
    g_bztCpuThread = thr;   g_bztCpuThreadK = thrK;  g_bztCpuProc = proc;
    g_bztCpuSysBusy = sysBusy;  g_bztCpuSysAll = sysAll;
    presents = (g_oursOnly - g_bztSeenOurs) +
               (g_engineFallback - g_bztSeenFallback);
    g_bztSeenOurs = g_oursOnly;
    g_bztSeenFallback = g_engineFallback;
    g_bztWindows++;
    if (wall <= 0) return;

    sec = (double)wall / (double)g_bztFreq;
    for (i = 0; i < BZT_COUNT; i++) {
        ms[i] = (double)ticks[i] * 1000.0 / (double)wall;
        if (i >= BZT_FIRST_OURS) oursMs += ms[i];
    }
    oursMs += ms[BZT_MEMCHECK];
    logf("[timer] window %u, %.1f s: %.1f frames/s (DrawSprites), %.1f baby "
         "draws/s, %.1f presents/s", g_bztWindows, sec,
         calls[BZT_DRAWSPRITES] / sec, calls[BZT_BABYDRAW] / sec,
         presents / sec);
    for (i = 0; i < siteN; i++) {
        queries += site[i].queries;
        checks += site[i].checks;
        checkMs += (double)site[i].ticks * 1000.0 / (double)wall;
    }
    logf("[timer]   of every second: %.0f ms Brightz (about %.0f ms of it "
         "its memory checks), %.0f ms the engine "
         "drawing, %.0f ms writing this log, %.0f ms the screen blit, %.0f ms "
         "outside any hook (the game's own loop: its logic, its waiting, and "
         "any drawing no hook sees)", oursMs, checkMs, ms[BZT_ENGINE],
         ms[BZT_LOG], ms[BZT_SCREENBLIT], ms[BZT_OUTSIDE]);
    for (i = BZT_BF_FIRST; i <= BZT_BF_LAST; i++) {
        ticks[BZT_BALLZFRAME] += ticks[i];
        ms[BZT_BALLZFRAME] += ms[i];
    }
    for (i = BZT_SD_FIRST; i <= BZT_SD_LAST; i++) {
        ticks[BZT_STAGEDRAW] += ticks[i];
        ms[BZT_STAGEDRAW] += ms[i];
    }
    for (i = BZT_FIRST_OURS; i < BZT_BF_FIRST; i++) {
        if (!calls[i] && !ticks[i]) continue;
        for (j = n; j > 0 && ms[order[j - 1]] < ms[i]; j--)
            order[j] = order[j - 1];
        order[j] = i;
        n++;
    }
    toMs = 1000.0 / (double)g_bztFreq;
    logf("[timer]   CPU: the game's drawing thread ran %.0f ms of every "
         "second (%.0f ms of it inside Windows itself), the whole game %.0f "
         "ms; the computer was %.0f%% busy across %u processor(s)",
         dThr / 10000.0 / sec, dThrK / 10000.0 / sec, dProc / 10000.0 / sec,
         dAll > 0 ? 100.0 * (double)dBusy / (double)dAll : 0.0, g_bztCpus);
    logf("[timer]   longest: %.0f ms between two frames, %.0f ms between two "
         "presents, %.0f ms in one stretch outside any hook. Slowest single "
         "call: %.1f ms writing one log line, %.1f ms one screen blit, %.1f ms "
         "one call into the engine", gapFrame * toMs, gapPresent * toMs,
         gapOutside * toMs, worst[BZT_LOG] * toMs,
         worst[BZT_SCREENBLIT] * toMs, worst[BZT_ENGINE] * toMs);
    for (j = 0; j < n; j++) {
        int first = 0, last = -1, k;
        i = order[j];
        logf("[timer]     %-42s %7.1f ms/s  %7.0f calls/s  %8.1f us a call  "
             "slowest %6.1f ms",
             g_bztName[i], ms[i], calls[i] / sec,
             calls[i] ? (double)ticks[i] * 1e6 / (double)g_bztFreq / calls[i]
                      : 0.0,
             worst[i] * toMs);
        if (i == BZT_BALLZFRAME) { first = BZT_BF_FIRST; last = BZT_BF_LAST; }
        if (i == BZT_STAGEDRAW)  { first = BZT_SD_FIRST; last = BZT_SD_LAST; }
        for (k = first; k <= last; k++) {
            if (!calls[k] && !ticks[k]) continue;
            logf("[timer]     %-42s %7.1f ms/s  %7.0f calls/s  %8.1f us a call",
                 g_bztName[k], ms[k], calls[k] / sec,
                 calls[k] ? (double)ticks[k] * 1e6 / (double)g_bztFreq /
                                calls[k]
                          : 0.0);
        }
        if (last >= first) {
            double rest = ms[i];
            for (k = first; k <= last; k++) rest -= ms[k];
            logf("[timer]       %-40s %7.1f ms/s", "...the rest (entry, exit, "
                 "plain path)", rest);
        }
    }
    if (g_cmpSeen) {
        logf("[timer]   XStage::Draw's compare: %.0f px/s looked at, %.0f "
             "changed or carried (%.1f%%); nested-layer tests/s: %.0f the old "
             "way (%.1f a pixel), %.0f row by row (%.1f a pixel); %u draw(s) "
             "took the old test",
             (double)g_cmpSeen / sec, (double)g_cmpChanged / sec,
             100.0 * (double)g_cmpChanged / (double)g_cmpSeen,
             (double)g_cmpNested / sec,
             g_cmpChanged ? (double)g_cmpNested / (double)g_cmpChanged : 0.0,
             (double)g_cmpFast / sec,
             g_cmpChanged ? (double)g_cmpFast / (double)g_cmpChanged : 0.0,
             g_cmpOldWay);
    }
    g_cmpSeen = g_cmpChanged = g_cmpNested = g_cmpFast = 0;
    g_cmpOldWay = 0;
    logf("[timer]   memory checks, one in %d timed (the rest are in the "
         "hooks' own lines): about %.1f ms/s, %.0f checks/s asking Windows "
         "%.0f times/s, %.2f us a check, slowest %.2f ms%s",
         BZT_CHECK_SAMPLE, checkMs, checks / sec, queries / sec,
         checks ? checkMs * sec * 1000.0 / checks : 0.0,
         worst[BZT_MEMCHECK] * toMs,
         siteN ? " -- asked from:" : "");
    n = 0;
    for (i = 0; i < siteN; i++) {
        for (j = n; j > 0 && site[siteOrder[j - 1]].ticks < site[i].ticks; j--)
            siteOrder[j] = siteOrder[j - 1];
        siteOrder[j] = i;
        n++;
    }
    for (j = 0; j < n && j < 16; j++) {
        const BztSite *s = &site[siteOrder[j]];
        logf("[timer]     %6.1f ms/s  %7.0f checks/s  %4.1f asks a check  "
             "%7.2f us a check  slowest %6.2f ms  %s, line %d",
             (double)s->ticks * 1000.0 / (double)wall, s->checks / sec,
             s->checks ? (double)s->queries / s->checks : 0.0,
             s->checks ? (double)s->ticks * 1e6 / (double)g_bztFreq / s->checks
                       : 0.0,
             s->worst * toMs, s->fn, s->line);
    }
    if (n > 16 || siteLost)
        logf("[timer]     ...and %d more site(s)%s", n > 16 ? n - 16 : 0,
             siteLost ? ", with some checks from sites past the table" : "");
    logf("[timer]   the timer itself: %u clock reads, about %.1f ms of every "
         "second", reads, reads * g_bztReadNs / 1e6 / sec);
}

static void bzt_tick(void)
{
    __int64 now;
    if (!g_bztOn || g_bztDepth != 0 || !g_bztThread ||
        GetCurrentThreadId() != g_bztThread)
        return;
    now = bzt_now();
    if (now - g_bztWinStart >= g_bztWindow) bzt_report(now);
}

#define BZT_PICK(timed, plain) (g_bztOn ? (void *)(timed) : (void *)(plain))

static void __fastcall tm_BabySprite_Draw(void *self, void *edx, int *r1,
                                          int *r2, void *port, int mode)
{
    int d = bzt_enter(BZT_BABYDRAW, 1);
    hook_BabySprite_Draw(self, edx, r1, r2, port, mode);
    bzt_leave(d);
}
static void __fastcall tm_DisplayBallzFrame(void *self, void *edx, void *port,
                                            const int *rect, void *state)
{
    int d = bzt_enter(BZT_BALLZFRAME, 1);
    hook_DisplayBallzFrame(self, edx, port, rect, state);
    bzt_leave(d);
}
static void __fastcall tm_SetBallTextureInfo(void *self, void *edx, void *crb,
                                             const void *ballState,
                                             const void *points, int ball)
{
    int d = bzt_enter(BZT_SETBALLTEX, 1);
    hook_SetBallTextureInfo(self, edx, crb, ballState, points, ball);
    bzt_leave(d);
}
static int __fastcall tm_XFillCircleEx(void *self, void *edx, void *crb)
{
    int r, d = bzt_enter(BZT_FILLCIRCLE, 1);
    r = hook_XFillCircleEx(self, edx, crb);
    bzt_leave(d);
    return r;
}
static void __fastcall tm_DoDrawLine(void *self, void *edx, void *port,
                                     const void *ballState, const void *frame,
                                     int line, const void *pt)
{
    int d = bzt_enter(BZT_DODRAWLINE, 1);
    hook_DoDrawLine(self, edx, port, ballState, frame, line, pt);
    bzt_leave(d);
}
static void __fastcall tm_DoDrawPolygon(void *self, void *edx, void *port,
                                        const void *ballState,
                                        const void *frame, int poly,
                                        const void *pt)
{
    int d = bzt_enter(BZT_DODRAWPOLY, 1);
    hook_DoDrawPolygon(self, edx, port, ballState, frame, poly, pt);
    bzt_leave(d);
}
static void __fastcall tm_XDrawLine(void *self, void *edx, const void *a,
                                    const void *b, int colour)
{
    int d = bzt_enter(BZT_XDRAWLINE, 1);
    hook_XDrawLine(self, edx, a, b, colour);
    bzt_leave(d);
}
static void __fastcall tm_DrawPaintBallz(void *self, void *edx, void *port,
                                         int ball, const void *crb,
                                         const void *ballState,
                                         const void *points)
{
    int d = bzt_enter(BZT_PAINTBALLZ, 1);
    hook_DrawPaintBallz(self, edx, port, ball, crb, ballState, points);
    bzt_leave(d);
}
static void __fastcall tm_DrawEyeball(void *self, void *edx, void *port,
                                      const void *frame, const void *state,
                                      int a, const void *crb, int b,
                                      const void *pt)
{
    int d = bzt_enter(BZT_EYEBALL, 1);
    hook_DrawEyeball(self, edx, port, frame, state, a, crb, b, pt);
    bzt_leave(d);
}
static void __fastcall tm_DrawFilmstripImage(void *self, void *edx, int frame,
                                             void *draw, const void *srcRect,
                                             const void *dstRect, int mode,
                                             int flag)
{
    int d = bzt_enter(BZT_FILM, 1);
    hook_DrawFilmstripImage(self, edx, frame, draw, srcRect, dstRect, mode,
                            flag);
    bzt_leave(d);
}
static const int *__fastcall tm_FillDrawPort(void *self, void *edx,
                                             const void *rect)
{
    const int *r;
    int d = bzt_enter(BZT_FILLPORT, 1);
    r = hook_FillDrawPort(self, edx, rect);
    bzt_leave(d);
    return r;
}
static void __fastcall tm_XStage_Draw(void *self, void *edx, void *sprite,
                                      void *port, void *region)
{
    int d = bzt_enter(BZT_STAGEDRAW, 1);
    hook_XStage_Draw(self, edx, sprite, port, region);
    bzt_leave(d);
}
static void __fastcall tm_DrawSprites(void *self, void *edx, const void *vec)
{
    int d = bzt_enter(BZT_DRAWSPRITES, 1);
    hook_DrawSprites(self, edx, vec);
    bzt_leave(d);
}
static void __fastcall tm_XCopyBits(void *self, void *edx, void *src,
                                    const int *srcRect, const int *dstRect,
                                    int brush)
{
    int d = bzt_enter(BZT_COPYBITS, 1);
    hook_XCopyBits(self, edx, src, srcRect, dstRect, brush);
    bzt_leave(d);
}

static BabyDraw_t g_rawBabyDraw;
static BallzFrame_t g_rawBallzFrame;
static SetBallTex_t g_rawSetBallTex;
static XFillCircleEx_t g_rawXFillCircle;
static DoDrawLine_t g_rawDoDrawLine;
static DoDrawPolygon_t g_rawDoDrawPolygon;
static XDrawLine_t g_rawXDrawLine;
static DrawPaintBallz_t g_rawDrawPaintBallz;
static DrawEyeball_t g_rawDrawEyeball;
static DrawFilm_t g_rawDrawFilm;
static FillDrawPort_t g_rawFillDrawPort;
static XStageDraw_t g_rawXStageDraw;
static DrawSprites_t g_rawDrawSprites;
static XCopyBits_t g_rawXCopyBits;

static void __fastcall eng_BabyDraw(void *self, void *edx, int *r1, int *r2,
                                    void *port, int mode)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawBabyDraw(self, edx, r1, r2, port, mode);
    bzt_leave(d);
}
static void __fastcall eng_BallzFrame(void *self, void *edx, void *port,
                                      const int *rect, void *state)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawBallzFrame(self, edx, port, rect, state);
    bzt_leave(d);
}
static void __fastcall eng_SetBallTex(void *self, void *edx, void *crb,
                                      const void *ballState,
                                      const void *points, int ball)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawSetBallTex(self, edx, crb, ballState, points, ball);
    bzt_leave(d);
}
static int __fastcall eng_XFillCircle(void *self, void *edx, void *crb)
{
    int r, d = bzt_enter(BZT_ENGINE, 0);
    r = g_rawXFillCircle(self, edx, crb);
    bzt_leave(d);
    return r;
}
static void __fastcall eng_DoDrawLine(void *self, void *edx, void *port,
                                      const void *ballState, const void *frame,
                                      int line, const void *pt)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawDoDrawLine(self, edx, port, ballState, frame, line, pt);
    bzt_leave(d);
}
static void __fastcall eng_DoDrawPolygon(void *self, void *edx, void *port,
                                         const void *ballState,
                                         const void *frame, int poly,
                                         const void *pt)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawDoDrawPolygon(self, edx, port, ballState, frame, poly, pt);
    bzt_leave(d);
}
static void __fastcall eng_XDrawLine(void *self, void *edx, const void *a,
                                     const void *b, int colour)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawXDrawLine(self, edx, a, b, colour);
    bzt_leave(d);
}
static void __fastcall eng_DrawPaintBallz(void *self, void *edx, void *port,
                                          int ball, const void *crb,
                                          const void *ballState,
                                          const void *points)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawDrawPaintBallz(self, edx, port, ball, crb, ballState, points);
    bzt_leave(d);
}
static void __fastcall eng_DrawEyeball(void *self, void *edx, void *port,
                                       const void *frame, const void *state,
                                       int a, const void *crb, int b,
                                       const void *pt)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawDrawEyeball(self, edx, port, frame, state, a, crb, b, pt);
    bzt_leave(d);
}
static void __fastcall eng_DrawFilm(void *self, void *edx, int frame,
                                    void *draw, const void *srcRect,
                                    const void *dstRect, int mode, int flag)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawDrawFilm(self, edx, frame, draw, srcRect, dstRect, mode, flag);
    bzt_leave(d);
}
static const int *__fastcall eng_FillDrawPort(void *self, void *edx,
                                              const void *rect)
{
    const int *r;
    int d = bzt_enter(BZT_ENGINE, 0);
    r = g_rawFillDrawPort(self, edx, rect);
    bzt_leave(d);
    return r;
}
static void __fastcall eng_XStageDraw(void *self, void *edx, void *sprite,
                                      void *port, void *region)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawXStageDraw(self, edx, sprite, port, region);
    bzt_leave(d);
}
static void __fastcall eng_DrawSprites(void *self, void *edx, const void *vec)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawDrawSprites(self, edx, vec);
    bzt_leave(d);
}
static void __fastcall eng_XCopyBits(void *self, void *edx, void *src,
                                     const int *srcRect, const int *dstRect,
                                     int brush)
{
    int d = bzt_enter(BZT_ENGINE, 0);
    g_rawXCopyBits(self, edx, src, srcRect, dstRect, brush);
    bzt_leave(d);
}

#define BZT_WRAP(orig, raw, thunk) \
    do { if (orig) { raw = orig; orig = thunk; } } while (0)
static void bzt_wrap_originals(void)
{
    if (!g_bztOn) return;
    BZT_WRAP(g_origBabyDraw, g_rawBabyDraw, eng_BabyDraw);
    BZT_WRAP(g_origBallzFrame, g_rawBallzFrame, eng_BallzFrame);
    BZT_WRAP(g_origSetBallTex, g_rawSetBallTex, eng_SetBallTex);
    BZT_WRAP(g_origXFillCircle, g_rawXFillCircle, eng_XFillCircle);
    BZT_WRAP(g_origDoDrawLine, g_rawDoDrawLine, eng_DoDrawLine);
    BZT_WRAP(g_origDoDrawPolygon, g_rawDoDrawPolygon, eng_DoDrawPolygon);
    BZT_WRAP(g_origXDrawLine, g_rawXDrawLine, eng_XDrawLine);
    BZT_WRAP(g_origDrawPaintBallz, g_rawDrawPaintBallz, eng_DrawPaintBallz);
    BZT_WRAP(g_origDrawEyeball, g_rawDrawEyeball, eng_DrawEyeball);
    BZT_WRAP(g_origDrawFilm, g_rawDrawFilm, eng_DrawFilm);
    BZT_WRAP(g_origFillDrawPort, g_rawFillDrawPort, eng_FillDrawPort);
    BZT_WRAP(g_origXStageDraw, g_rawXStageDraw, eng_XStageDraw);
    BZT_WRAP(g_origDrawSprites, g_rawDrawSprites, eng_DrawSprites);
    BZT_WRAP(g_origXCopyBits, g_rawXCopyBits, eng_XCopyBits);
}

static void brightz_init(const char *trigger)
{
    char path[MAX_PATH];

    if (InterlockedExchange(&g_initDone, 1) != 0) return;

    logf("");
    logf("=== Brightz (per-baby palettes) -- triggered from %s ===", trigger);
    log_engine_state(trigger);
    babyzpalettes_off();
    bzt_start();

    _snprintf(path, sizeof(path) - 1, "%s\\Resource\\Brightz\\_Global.babypic",
              g_gameDir);
    path[sizeof(path) - 1] = 0;
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES &&
        read_babypic_palette(path, g_palette)) {
        g_havePalette = 1;
        logf("_Global.babypic found -- the whole game palette will be replaced");
        if (*(void **)BZ(VA_theirPalette) != NULL) install_palette(g_palette);
        g_origCreatePetzPalette = (CreatePetzPalette_t)hook_function(
            VA_CreatePetzPalette, BZ_CREATEPAL_PROLOGUE, BZ_CREATEPAL_STOLEN,
            (void *)hook_CreatePetzPalette, "CreatePetzPalette");
    } else {
        logf("no _Global.babypic -- the stock game palette stays put "
             "(backgrounds, toys and UI unchanged)");
    }

    g_origLoadLinezFileStuff = (LoadLinezFileStuff_t)hook_function(
        VA_LoadLinezFileStuff, BZ_LOADLINEZ_PROLOGUE, BZ_LOADLINEZ_STOLEN,
        (void *)hook_LoadLinezFileStuff, "BabySprite::LoadLinezFileStuff");

    g_origBabyDraw = (BabyDraw_t)hook_function(
        VA_BabySprite_Draw, BZ_BABYDRAW_PROLOGUE, BZ_BABYDRAW_STOLEN,
        BZT_PICK(tm_BabySprite_Draw, hook_BabySprite_Draw), "BabySprite::Draw");

    g_origBallzFrame = (BallzFrame_t)hook_function(
        VA_DisplayBallzFrame, BZ_BALLZFRAME_PROLOGUE, BZ_BALLZFRAME_STOLEN,
        BZT_PICK(tm_DisplayBallzFrame, hook_DisplayBallzFrame), "XBallz::DisplayBallzFrame");
    if (g_origBallzFrame) held_identity_ok();

    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_ClothesFollowBaby", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_clothesFollowBaby = 1;
            logf("_ClothesFollowBaby found -- clothes will take each baby's own "
                 "palette, as they did before clothes were separated");
        }
    }
    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_ShowClothes", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_showClothes = 1;
            g_dbgBare = MAX_OWNERS - 1;
            g_dbgOwn = MAX_OWNERS - 2;
            build_flat_owner(g_dbgBare, "[debug] clothes, stock palette", 255, 0, 255);
            build_flat_owner(g_dbgOwn, "[debug] clothes, own palette", 0, 255, 255);
            logf("_ShowClothes found -- MAGENTA is clothing Brightz would hand "
                 "to the stock palette, CYAN is clothing whose .clo carries "
                 "one. Delete the file to render normally again.");
        }
    }
    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoClaimHold", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_noClaimHold = 1;
            logf("_NoClaimHold found -- a claim lasts exactly the frame it "
                 "was made in, as it did before. A baby the engine redraws "
                 "only part of will flash stock for that frame.");
        }
    }
    {
        static const struct { const char *file; int *flag; const char *says; } sw[] = {
            { "_NoBabyDirtyClear", &g_noBabyDirty,
              "a baby's layers are exempt from the engine's dirty region again "
              "-- a baby who leaves the screen can ghost" },
            { "_NoNestedBySeq", &g_noNestedBySeq,
              "layers a draw made inside itself are found by table index, "
              "which misses the ones in reused slots -- the caption bar's text "
              "can be hidden under its tiles" },
            { "_NoOverwriteClaim", &g_noOverwriteClaim,
              "a draw's own writes over its nested layers are not recognised "
              "-- text over tiles is lost" },
            { "_NoShelfPalette", &g_noBgOwn,
              "a toy on a shelf of a room's cabinet, fridge or closet is "
              "painted in the room's palette again" },
            { "_NoZFollow", &g_noZFollow,
              "a layer's z stays where it was minted -- sprites added later "
              "can come out in front of the caption bar" },
            { "_NoPostStackBand", &g_noPostBand,
              "what draws after the stack takes the slot after the stack's "
              "size at the time, not a fixed band" },
            { "_NoUiBand", &g_noUiBand,
              "the caption bar and the Button Bar sit in their stack slots "
              "again -- a toy can come out in front of them" },
            { "_NoDropGuard", &g_noDropGuard,
              "a draw releases every layer of its palette under it, whichever "
              "sprite made it -- the Button Bar can take the caption bar's "
              "text" },
            { "_NoOutlineScope", &g_noOutlineScope,
              "a nested ballz render leaves ITS outline gates behind -- a "
              "baby holding an LNZ toy loses her outline" },
            { "_NoHeldLayer", &g_noHeldLayer,
              "a toy a baby holds gets no layer of its own and stays in her "
              "clone -- wherever it lies over her, her body is painted over "
              "it (a bottle at her mouth vanishes)" },
            { "_NoBallzKey", &g_noBallzKey,
              "a loose toy made of balls is found by comparing the scene "
              "before and after it draws -- over a baby, the pixels it draws "
              "in her own colour numbers show as her" },
            { "_NoSlotFileCheck", &g_noSlotFileCheck,
              "a toy's palette slot is found by its sprite's address alone -- "
              "a toy taken out after another was put away can draw in the "
              "other's colours" },
            { "_NoBabyPortClip", &g_noBabyPortClip,
              "a baby whose rect runs more than 128 px off the window gets no "
              "layer: all of her is drawn in the game's colours" },
            { "_NoHeldPicture", &g_noHeldPicture,
              "the picture of a toy in the open toy chest, or in anything else "
              "that holds toys, is drawn in the chest's colours, not the "
              "toy's" },
            { "_NoMirrorPalette", &g_noMirrorPalette,
              "a mirror's reflection is painted through the room's own "
              "palette: in a room with a palette of its own the glass shows "
              "bands of wrong colours" },
            { "_NoMirrorFlip", &g_noMirrorFlip,
              "a mirror shows the game's own copy of the window, squeezed "
              "into the game's 236 colours and the same way round as the "
              "room, not Brightz's picture turned left to right" },
            { "_NoShelfClothes", &g_noShelfClothes,
              "clothes on a clothes closet's shelf are painted through the "
              "room's palette, not the game's: in a room with a palette of "
              "its own they come out speckled" },
            { "_NoGuestLayer", &g_noGuestLayer,
              "a toy sitting on a high chair gets no layer of its own: it is "
              "painted behind the chair, and what sticks out of the chair's "
              "rect in the room's colours" },
            { "_NoIrisTextures", &g_noIrisTex,
              "an iris is drawn in its flat colour, as the game draws it, "
              "whatever texture her LNZ gives it" },
            { "_NoNightRoute", &g_noNightRoute,
              "Babyz+'s night palette goes into the engine's tables as it "
              "always did and Brightz follows the engine's colour LUT -- the "
              "palette can flicker between day and night" },
            { "_NoFastScan", &g_noFastScan,
              "the scan outside her rect, the grow of her silhouette, the "
              "claim, the keyed ball fills, the line marks and XStage::Draw's "
              "compare run the old loops, a pixel at a time, and the "
              "uncaptured-pixel measurement runs on every composite -- the "
              "same picture, slower" },
            { "_NoCheckMemo", &g_noCheckMemo,
              "every memory check asks Windows again, as it did before, "
              "instead of taking the answer Windows gave earlier in the same "
              "render -- slower, about 300 ms of every second on a fast "
              "machine with four babies" }
        };
        int si;
        for (si = 0; si < (int)(sizeof(sw) / sizeof(sw[0])); si++) {
            char marker[MAX_PATH];
            _snprintf(marker, sizeof(marker) - 1, "%s\\Resource\\Brightz\\%s",
                      g_gameDir, sw[si].file);
            marker[sizeof(marker) - 1] = 0;
            if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
                *sw[si].flag = 1;
                logf("%s found -- %s. Delete the file to render normally "
                     "again.", sw[si].file, sw[si].says);
            }
        }
    }
    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoExactBallz", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_exactBallzOff = 1;
            logf("_NoExactBallz found -- a ball's pixels are found by "
                 "comparison again, with the eroded disc rescuing what it "
                 "cannot see. Silhouettes go back to nearly right.");
        }
    }
    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoLinez", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_linezOff = 1;
            logf("_NoLinez found -- lines are not attributed, so a limb drawn "
                 "as a line between a dressed ball and a bare one keeps the "
                 "bare ball's mark and takes her palette.");
        }
    }
    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_KeyHosting", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_keyHosting = 1;
            logf("_KeyHosting found -- a toy that hosts a baby is KEYED, so a "
                 "high chair gets an exact layer of its own instead of none. "
                 "THIS RUN IS EXPECTED TO GHOST: it is the switch that "
                 "reproduces the full-art ghost on demand. Delete the file to "
                 "go back.");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_DumpLayers", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_dumpLayers = 1;
            logf("_DumpLayers found -- every %d presents a burst of %d "
                 "frame(s) is written to Resource\\Brightz\\trace\\: one PNG "
                 "per layer through its own palette, the scene at each stage, "
                 "the overlay and its mask. Delete the file to turn it off; "
                 "without it the dumper costs nothing.",
                 TRACE_EVERY, TRACE_BURST);
        }
        if (g_dumpLayers) trace_clean();
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoPaintFromLayers", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_noPaintFromLayers = 1;
            logf("_NoPaintFromLayers found -- the paint resolves through the "
                 "owner plane again instead of the layer stack. The two were "
                 "measured to agree on every pixel both answer, so this should "
                 "look identical; the switch is here so that claim can be "
                 "tested rather than trusted.");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_ShowEmboss", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_showEmboss = 1;
            logf("_ShowEmboss found -- every pixel drawn by a fill that READS "
                 "the destination (emboss, specular, outline) is painted flat "
                 "in index %d after the render. That is the exact set of "
                 "pixels that would read the transparency key instead of the "
                 "room at her silhouette.", BZ_EMBOSS_MARK);
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoXStageMask", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_xstageMask = 0;
            logf("_NoXStageMask found -- the silhouette falls back to the eroded "
                 "disc reconstruction alone. Her footprint is normally UNIONED into "
                 "it so hair, eye and tutu survive where an offscreen ball clip left "
                 "the discs incomplete; this turns that off for comparison.");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_TraceModules", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_traceModules = 1;
            logf("_TraceModules found -- [trace] logs, per paletted room, where "
                 "each no-name sprite or filmstrip was loaded from (its source "
                 "module) versus the room .env, and whether it took the .env "
                 "palette or Babyz. Delete the file to silence it.");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoExactEmboss", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_exactEmbossOff = 1;
            logf("_NoExactEmboss found -- emboss, specular and outline ballz "
                 "go back to one pass, found by comparison and the eroded "
                 "disc. Their pixels can fall through to the baby's palette "
                 "again, which on a garment is the striped tee.");
        }
    }
    layers_take_over();
    bp_take_over();
    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoMixedClothing", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_cloBothKinds = 0;
            logf("_NoMixedClothing found -- a .clo carrying both "
                 "[Flat Clothing] and [Add Clothing] goes back to loading "
                 "only its add part");
        }
    }
    if (g_cloBothKinds || g_layersOn) {
        g_origPutOnNearest = (PutOnNearest_t)hook_function(
            VA_Clothing_PutOnNearest, BZ_PUTONNEAREST_PROLOGUE,
            BZ_PUTONNEAREST_STOLEN,
            (void *)hook_Clothing_PutOnNearestEmptySlot,
            "Clothing::PutOnNearestEmptySlot");
        if (!g_origPutOnNearest)
            logf("!!! a mixed .clo will load both halves but wear only the one "
                 "nearest where it was dropped");
    }
    if (g_cloBothKinds) {
        g_origSetFilePosition = (SetFilePosition_t)hook_function(
            VA_LinezDict_SetFilePosition, BZ_SETFILEPOS_PROLOGUE,
            BZ_SETFILEPOS_STOLEN, (void *)hook_LinezDict_SetFilePosition,
            "LinezDict::SetFilePosition");
        if (g_origSetFilePosition) {
            g_origInitFromFileV = (InitFromFileV_t)hook_function(
                VA_ClothingInfo_InitFromFileV, BZ_INITFROMFILEV_PROLOGUE,
                BZ_INITFROMFILEV_STOLEN,
                (void *)hook_ClothingInfo_InitFromFileV,
                "ClothingInfo::InitFromFile");
        }
        if (!g_origInitFromFileV) {
            g_cloBothKinds = 0;
            logf("!!! a .clo carrying both [Flat Clothing] and [Add Clothing] "
                 "will load only its add part -- the stock behaviour");
        }
    }
    g_origClothingPutOn = (ClothingPutOn_t)hook_function(
        VA_ClothingInfo_PutOn, BZ_PUTON_PROLOGUE, BZ_PUTON_STOLEN,
        (void *)hook_ClothingInfo_PutOn, "ClothingInfo::PutOn");
    g_origClothingTakeOff = (ClothingTakeOff_t)hook_function(
        VA_ClothingInfo_TakeOff, BZ_TAKEOFF_PROLOGUE, BZ_TAKEOFF_STOLEN,
        (void *)hook_ClothingInfo_TakeOff, "ClothingInfo::TakeOff");
    g_origSetBallTex = (SetBallTex_t)hook_function(
        VA_SetBallTextureInfo, BZ_SETBALLTEX_PROLOGUE, BZ_SETBALLTEX_STOLEN,
        BZT_PICK(tm_SetBallTextureInfo, hook_SetBallTextureInfo), "XBallz::SetBallTextureInfo");
    g_origXFillCircle = (XFillCircleEx_t)hook_function(
        VA_XFillCircleEx, BZ_XFILLCIRCLE_PROLOGUE, BZ_XFILLCIRCLE_STOLEN,
        BZT_PICK(tm_XFillCircleEx, hook_XFillCircleEx), "XDrawPort::XFillCircleEx");
    if (g_layersOn && (!g_origSetBallTex || !g_origXFillCircle ||
                       !g_origClothingPutOn || !g_origPutOnNearest)) {
        g_layersOn = 0;
        logf("[layers] a hook stacked clothing depends on is not in -- stacked "
             "clothing is OFF; garments draw and slot as the stock engine does");
    }
    layers_install();
    ui_classes_init();
    g_origDoDrawLine = (DoDrawLine_t)hook_function(
        VA_XBallz_DoDrawLine, BZ_DODRAWLINE_PROLOGUE, BZ_DODRAWLINE_STOLEN,
        BZT_PICK(tm_DoDrawLine, hook_DoDrawLine), "XBallz::DoDrawLine");
    g_origDoDrawPolygon = (DoDrawPolygon_t)hook_function(
        VA_XBallz_DoDrawPolygon, BZ_DODRAWPOLY_PROLOGUE, BZ_DODRAWPOLY_STOLEN,
        BZT_PICK(tm_DoDrawPolygon, hook_DoDrawPolygon), "XBallz::DoDrawPolygon");
    g_origXDrawLine = (XDrawLine_t)hook_function(
        VA_XDrawPort_XDrawLine, BZ_XDRAWLINE_PROLOGUE, BZ_XDRAWLINE_STOLEN,
        BZT_PICK(tm_XDrawLine, hook_XDrawLine), "XDrawPort::XDrawLine");
    g_origDrawPaintBallz = (DrawPaintBallz_t)hook_function(
        VA_DrawPaintBallz, BZ_PAINTBALLZ_PROLOGUE, BZ_PAINTBALLZ_STOLEN,
        BZT_PICK(tm_DrawPaintBallz, hook_DrawPaintBallz), "XBallz::DrawPaintBallz");
    g_origDrawEyeball = (DrawEyeball_t)hook_function(
        VA_DrawEyeball, BZ_EYEBALL_PROLOGUE, BZ_EYEBALL_STOLEN,
        BZT_PICK(tm_DrawEyeball, hook_DrawEyeball), "XBallz::DrawEyeball");
    g_origHandleOutline = (HandleOutline_t)hook_function(
        VA_HandleOutlineDraw, BZ_HANDLEOUTLINE_PROLOGUE,
        BZ_HANDLEOUTLINE_STOLEN, (void *)hook_HandleOutlineDraw,
        "XBallz::HandleOutlineDraw");
    g_origDrawFilm = (DrawFilm_t)hook_function(
        VA_DrawFilmstripImage, BZ_FILM_PROLOGUE, BZ_FILM_STOLEN,
        BZT_PICK(tm_DrawFilmstripImage, hook_DrawFilmstripImage), "Filmstrip::DrawFilmstripImage");
    {
        const void *fb = (const void *)BZ(VA_Filmstrip_GetBounds);
        if (region_readable(fb, sizeof(BZ_FILMBOUNDS_PROLOGUE) - 1) &&
            memcmp(fb, BZ_FILMBOUNDS_PROLOGUE,
                   sizeof(BZ_FILMBOUNDS_PROLOGUE) - 1) == 0)
            g_filmBounds = (FilmBounds_t)fb;
        else
            logf("[film] Filmstrip::GetBounds is not where this was read from "
                 "(0x%08X) -- a tile is measured in the rect it is handed, "
                 "which only costs time.", (unsigned)VA_Filmstrip_GetBounds);
    }
    g_origFillDrawPort = (FillDrawPort_t)hook_function(
        VA_FillDrawPort, BZ_FILLDRAWPORT_PROLOGUE, BZ_FILLDRAWPORT_STOLEN,
        BZT_PICK(tm_FillDrawPort, hook_FillDrawPort), "XStage::FillDrawPort");
    g_origFillSavePort = (FillSavePort_t)hook_function(
        VA_FillSavePort, BZ_FILLSAVEPORT_PROLOGUE, BZ_FILLSAVEPORT_STOLEN,
        (void *)hook_FillSavePort, "XStage::FillSavePort");
    if (!g_origFillSavePort) {
        g_noBgOwn = 1;
        logf("!!! XStage::FillSavePort is not hooked -- toys on a room's shelves "
             "keep the room's palette. Everything else still works.");
    }
    if (!g_origSetBallTex || !g_origXFillCircle) {
        g_clothesFollowBaby = 1;
        logf("!!! a clothing hook failed -- clothes will take each baby's own "
             "palette. Everything else still works.");
    }

    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoPhotoPNG", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_noPhotoPng = 1;
            logf("_NoPhotoPNG found -- no true-colour PNG is written. A "
                 "photograph is whatever the engine and PetzA make of the "
                 "picture, which is one colour table for the whole scene.");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoPhotoPalette", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_noPhotoPalette = 1;
            logf("_NoPhotoPalette found -- a photograph's own colour table is "
                 "left exactly as the engine made it. The PNG is unaffected.");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoPhotoAlpha", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_photoAlphaMode = 0;
            logf("_NoPhotoAlpha found -- the PNG is opaque, with the "
                 "background as plain white rather than an alpha channel");
        }
    }
    g_origMakePicture = (MakePicture_t)hook_function(
        VA_MakePictureFromBuffer, BZ_MAKEPIC_PROLOGUE, BZ_MAKEPIC_STOLEN,
        (void *)hook_MakePictureFromBuffer, "XDrawPort::MakePictureFromBuffer");
    g_origBookPhotoName = (BookPhotoName_t)hook_function(
        VA_BookPhotoName, BZ_BOOKPHOTONAME_PROLOGUE, BZ_BOOKPHOTONAME_STOLEN,
        (void *)hook_BookPhotoName,
        "ChooseBabyBookToAddPhotoDialog::get_unique_photo_filename_for_baby");
    if (!g_noPhotoPng) {
        g_origSavePhoto = (SavePhoto_t)hook_function(
            VA_BabyPhotos_SavePhoto, BZ_SAVEPHOTO_PROLOGUE,
            BZ_SAVEPHOTO_STOLEN, (void *)hook_SavePhoto,
            "BabyPhotos::SavePhoto");
        if (!g_origSavePhoto) {
            g_noPhotoPng = 1;
            logf("!!! BabyPhotos::SavePhoto could not be detoured -- no PNG is "
                 "written. Photographs are whatever the engine and PetzA make "
                 "of the picture; everything else is unaffected.");
        }
    }

    {
        char marker[MAX_PATH];
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoToyPalettes", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_propsOff = 1;
            logf("_NoToyPalettes found -- toys and playscenes render stock, "
                 "whatever palettes they carry");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_NoExactToys", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_exactToysOff = 1;
            logf("_NoExactToys found -- a toy's pixels are found by comparison "
                 "again, so its silhouette is nearly right rather than exact");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_ShowProps", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_showProps = 1;
            logf("_ShowProps found -- MAGENTA is what Brightz thinks a toy "
                 "carrying its own palette is, CYAN is what it thinks the room "
                 "is. Delete the file to render normally again.");
        }
        _snprintf(marker, sizeof(marker) - 1,
                  "%s\\Resource\\Brightz\\_ShowClaim", g_gameDir);
        marker[sizeof(marker) - 1] = 0;
        if (GetFileAttributesA(marker) != INVALID_FILE_ATTRIBUTES) {
            g_showClaim = 1;
            logf("_ShowClaim found -- the overlay paints WHICH PIXELS it owns "
                 "instead of their colours: MAGENTA resolves through a baby's "
                 "palette, CYAN through a garment's, YELLOW through a toy's, "
                 "and anything left in the game's own colours is a pixel "
                 "Brightz is not painting at all. Delete the file to render "
                 "normally again.");
        }
    }
    if (!g_propsOff) {
        g_origXStageDraw = (XStageDraw_t)hook_function(
            VA_XStage_Draw, BZ_XSTAGEDRAW_PROLOGUE, BZ_XSTAGEDRAW_STOLEN,
            BZT_PICK(tm_XStage_Draw, hook_XStage_Draw), "XStage::Draw");
        g_origAreaLoadBg = (AreaLoadBg_t)hook_function(
            VA_Area_LoadBackground, BZ_AREABG_PROLOGUE, BZ_AREABG_STOLEN,
            (void *)hook_Area_LoadBackground, "Area::LoadBackground");
        g_origDrawSprites = (DrawSprites_t)hook_function(
            VA_DrawSprites, BZ_DRAWSPRITES_PROLOGUE, BZ_DRAWSPRITES_STOLEN,
            BZT_PICK(tm_DrawSprites, hook_DrawSprites), "XStage::DrawSprites");
        g_origLoadTilePort = (LoadTilePort_t)hook_function(
            VA_LoadTilePort, BZ_LOADTILEPORT_PROLOGUE, BZ_LOADTILEPORT_STOLEN,
            (void *)hook_LoadTilePort, "XStage::LoadTilePort");
        g_origKillTilePort = (KillTilePort_t)hook_function(
            VA_KillTilePort, BZ_KILLTILEPORT_PROLOGUE, BZ_KILLTILEPORT_STOLEN,
            (void *)hook_KillTilePort, "XStage::KillTilePort");
        g_origILP = (ILP_t)hook_function(
            VA_InternalLoadPicture, BZ_ILP_PROLOGUE, BZ_ILP_STOLEN,
            (void *)hook_InternalLoadPicture,
            "Filmstrip::InternalLoadPicture");
        g_origDlAreaLoadBg = (AreaLoadBg_t)hook_function_chained(
            VA_DownloadArea_LoadBackground, BZ_DLAREABG_PROLOGUE,
            BZ_DLAREABG_STOLEN, (void *)hook_DownloadArea_LoadBackground,
            "DownloadArea::LoadBackground");
        if (!g_origXStageDraw || !g_origAreaLoadBg || !g_origDlAreaLoadBg) {
            g_propsOff = 1;
            logf("!!! a toy/playscene hook failed -- toys and playscenes "
                 "render stock. Babies and clothes are unaffected.");
        }
    }

    if (g_origMakePicture)
        g_photoCallPatched = patch_call_site(
            VA_DrawPicture_SpriteDrawCall, BZ_PHOTODRAW_PATCH,
            BZ_PHOTODRAW_PATCH_LEN, (void *)photo_sprite_call,
            "XStage::DrawPicture's sprite draw");

    g_origXCopyBits = (XCopyBits_t)hook_function(
        VA_XCopyBits, BZ_XCOPYBITS_PROLOGUE, BZ_XCOPYBITS_STOLEN,
        BZT_PICK(tm_XCopyBits, hook_XCopyBits), "XDrawPort::XCopyBits");

    if (!g_origBabyDraw || !g_origBallzFrame || !g_origXCopyBits)
        logf("!!! per-baby rendering is NOT active -- a hook failed above !!!");

    g_origXTextureCtor = (XTextureCtor_t)hook_function(
        VA_XTexture_ctor, BZ_XTEXTURE_PROLOGUE, BZ_XTEXTURE_STOLEN,
        (void *)hook_XTexture_ctor, "XTexture::XTexture");
    if (!g_origXTextureCtor)
        logf("!!! per-baby TEXTURES are NOT active -- a .babypic's art will not "
             "be used; its palette still is");

    g_origConvertPicture = (ConvertPicture_t)hook_function(
        VA_ConvertPicture, BZ_CONVERTPIC_PROLOGUE, BZ_CONVERTPIC_STOLEN,
        (void *)hook_ConvertPicture, "the picture loader's colour conversion");
    if (g_origConvertPicture)
        g_origInitAndTile = (InitAndTile_t)hook_function(
            VA_XTiled_InitAndTile, BZ_INITTILE_PROLOGUE, BZ_INITTILE_STOLEN,
            (void *)hook_InitAndTile, "XTiled::InitAndTile");

    {
        unsigned char **shl = (unsigned char **)BZ(VA_g_ShlGlobals);
        if (shl && *shl)
            logf("engine file-loading flag is %d (left alone)",
                 *(*shl + OFF_ShlGlobals_loadFiles));
    }

    bzt_wrap_originals();

    logf("=== armed. ===");
}

static void brightz_init_guarded(const char *trigger)
{
    __try {
        brightz_init(trigger);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("!!! exception 0x%08X during init -- game left untouched !!!",
             GetExceptionCode());
    }
}

__declspec(dllexport) int GetDLLVersion(void)
{
    brightz_init_guarded("GetDLLVersion");
    return BABYZ_DLL_VERSION;
}

__declspec(dllexport) void GetLoadInfo(void)
{
    brightz_init_guarded("GetLoadInfo");
}

static int irises_can(void)
{
    return g_origDrawEyeball && g_origSetBallTex && g_origXFillCircle;
}

static const struct {
    const char *key, *label, *help, *file;
    int *flag;
    int onIsNoFile;
    int (*can)(void);
} g_settings[] = {
    { BZS_TEXTURED_IRISES, "Enable textured irises",
      "An iris is drawn in the texture her LNZ gives it, as any other ball is. "
      "Only a baby whose LNZ has one looks different: the irises of the babies "
      "that came with Babyz have no texture.",
      "_NoIrisTextures", &g_noIrisTex, 1, irises_can },
    { "logging_off", "Turn logging off",
      "Brightz stops writing BrightzLog.txt in the game's folder, which can get "
      "very big. Without the log there is nothing to look at when something goes "
      "wrong. A log that is there already is kept.",
      "_LoggingOff", &g_loggingOff, 0, NULL },
    { "trace_pictures", "Write trace pictures (PNG dumps)",
      "WARNING: this is for debugging only. While it is on, Brightz saves a "
      "picture of every layer to Resource\\Brightz\\trace every few hundred "
      "frames. That makes GIANT files (hundreds of MB before long) and slows "
      "your game down for as long as it is on. Turning it on deletes the "
      "pictures from the last time.",
      "_DumpLayers", &g_dumpLayers, 0, NULL }
};
#define N_SETTINGS ((int)(sizeof(g_settings) / sizeof(g_settings[0])))

static int setting_can(int i)
{
    return !g_settings[i].can || g_settings[i].can();
}

__declspec(dllexport) int __cdecl Brightz_GetSetting(int index, BrightzSetting *out)
{
    if (!out || out->size < (int)sizeof(BrightzSetting) ||
        index < 0 || index >= N_SETTINGS) return 0;
    out->kind = BZS_CHECK;
    out->value = *g_settings[index].flag ? !g_settings[index].onIsNoFile
                                         : g_settings[index].onIsNoFile;
    out->enabled = setting_can(index);
    out->key = g_settings[index].key;
    out->label = g_settings[index].label;
    out->help = g_settings[index].help;
    return 1;
}

static int setting_no(char *why, int cap, const char *fmt, ...)
{
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(b, sizeof(b) - 1, fmt, ap);
    va_end(ap);
    b[sizeof(b) - 1] = 0;
    logf("[settings] not changed: %s", b);
    if (why && cap > 0) {
        strncpy(why, b, cap - 1);
        why[cap - 1] = 0;
    }
    return 0;
}

static void setting_said(int i, int value)
{
    logf("[settings] \"%s\" is %s now (%s%s)", g_settings[i].label,
         value ? "on" : "off", !value == g_settings[i].onIsNoFile ? "" : "no ",
         g_settings[i].file);
}

__declspec(dllexport) int __cdecl Brightz_SetSetting(const char *key, int value,
                                                     char *why, int cap)
{
    char dir[MAX_PATH], file[MAX_PATH];
    int i, flag, was;

    if (why && cap > 0) why[0] = 0;
    for (i = 0; key && i < N_SETTINGS; i++)
        if (strcmp(key, g_settings[i].key) == 0) break;
    if (!key || i == N_SETTINGS)
        return setting_no(why, cap, "this Brightz has no setting \"%s\"",
                          key ? key : "");
    if (!setting_can(i))
        return setting_no(why, cap, "Brightz could not set up \"%s\" in this "
                          "game (BrightzLog.txt says why)", g_settings[i].label);

    _snprintf(dir, sizeof(dir) - 1, "%s\\Resource\\Brightz", g_gameDir);
    dir[sizeof(dir) - 1] = 0;
    _snprintf(file, sizeof(file) - 1, "%s\\%s", dir, g_settings[i].file);
    file[sizeof(file) - 1] = 0;
    flag = value ? !g_settings[i].onIsNoFile : g_settings[i].onIsNoFile;
    if (!flag) {
        if (!DeleteFileA(file) &&
            GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES)
            return setting_no(why, cap, "%s could not be deleted (error %lu)",
                              file, GetLastError());
    } else if (GetFileAttributesA(file) == INVALID_FILE_ATTRIBUTES) {
        HANDLE h;
        CreateDirectoryA(dir, NULL);
        h = CreateFileA(file, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE)
            return setting_no(why, cap, "%s could not be made (error %lu)",
                              file, GetLastError());
        CloseHandle(h);
    }
    was = *g_settings[i].flag;
    if (flag) setting_said(i, value);
    *g_settings[i].flag = flag;
    if (!flag) setting_said(i, value);
    if (g_settings[i].flag == &g_dumpLayers && flag && !was) trace_clean();
    return 1;
}

static void stage_all_dirty(void)
{
    unsigned char *stage;

    if (!region_readable(BZ(VA_g_Stage), sizeof(void *))) return;
    stage = *(unsigned char **)BZ(VA_g_Stage);
    if (stage && region_rw(stage + OFF_XStage_allDirty, 1))
        stage[OFF_XStage_allDirty] = 1;
}

static int night_say(int scene, int rest, unsigned tint)
{
    int can = g_origXCopyBits && bp_owns_display();
    int was = g_nightScene || g_nightRest;

    if (scene < 0) scene = 0;
    if (scene > 100) scene = 100;
    if (rest < 0) rest = 0;
    if (rest > 100) rest = 100;
    tint &= 0x00FFFFFFu;
    if (scene == g_nightScene && rest == g_nightRest && tint == g_nightTint)
        return can;

    g_nightScene = scene;
    g_nightRest = rest;
    g_nightTint = tint;
    if (!scene && !rest && !was) return can;

    g_nightChanges++;
    night_show();
    stage_all_dirty();
    logf("[night] the playscene %d%%, everything else %d%%, tint %06X%s", scene,
         rest, tint,
         can ? "" : " -- but Brightz is not painting this screen, so it does "
                    "not show (yet)");
    return can;
}

__declspec(dllexport) int __cdecl Brightz_SetNight(int percent, int scene)
{
    return night_say(scene ? percent : 0, percent, NIGHT_TINT);
}

__declspec(dllexport) int __cdecl Brightz_SetNightTint(int scene, int rest,
                                                       unsigned tint)
{
    return night_say(scene, rest, tint);
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved)
{
    (void)hInst; (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hInst);
        init_paths();
        g_bzBase = (unsigned char *)GetModuleHandleA(NULL);
        logf("");
        logf("--- Brightz.toy attached --- built " __DATE__ " " __TIME__ " ---");
        __try {
            log_engine_state("DllMain");
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            logf("exception 0x%08X reading engine state in DllMain",
                 GetExceptionCode());
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        __try {
            if (g_lbSeq) line_box_report("at exit");
            if (g_scanChecked || g_growChecked)
                logf("[fastscan] at exit: %u render(s) checked the 32-byte scan "
                     "against the byte scan -- %u disagreed; %u checked the "
                     "square grow against the three passes -- %u disagreed",
                     g_scanChecked, g_scanMismatch, g_growChecked,
                     g_growMismatch);
            if (g_nestProved)
                logf("[fastscan] at exit: %u stage draw(s) checked the "
                     "compare's layer test row by row against the old way, "
                     "%u px in all -- %u draw(s) disagreed",
                     g_nestProved, g_nestProvedPx, g_nestMismatch);
            if (g_memoHits || g_memoAsks)
                logf("[memcheck] at exit: %u memory check(s) took the answer "
                     "Windows gave earlier in the same render, %u asked "
                     "Windows%s", g_memoHits, g_memoAsks,
                     g_noCheckMemo ? " (_NoCheckMemo was set)" : "");
            logf("--- Brightz.toy detached (%s) --- %u present(s) came from the "
                 "composite (%u of them over %d px), %u fell back to the "
                 "engine (%u wholly off the port) ---",
                 reserved ? "the process is exiting" : "the library was freed",
                 g_oursOnly, g_bigComposites, (int)MAX_DIFF_PX,
                 g_engineFallback, g_fallbackOffPort);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        if (g_logFile != INVALID_HANDLE_VALUE) {
            CloseHandle(g_logFile);
            g_logFile = INVALID_HANDLE_VALUE;
        }
    }
    return TRUE;
}
