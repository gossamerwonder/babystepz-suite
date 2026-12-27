#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "bzpng.h"

static unsigned g_crcTable[256];
static int g_crcReady = 0;

static void crc_init(void)
{
    unsigned n, c, k;

    for (n = 0; n < 256; n++) {
        c = n;
        for (k = 0; k < 8; k++)
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        g_crcTable[n] = c;
    }
    g_crcReady = 1;
}

static unsigned crc32_of(const unsigned char *p, size_t n)
{
    unsigned c = 0xFFFFFFFFu;
    size_t i;

    if (!g_crcReady) crc_init();
    for (i = 0; i < n; i++)
        c = g_crcTable[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static unsigned adler32_of(const unsigned char *p, size_t n)
{
    unsigned a = 1, b = 0;
    size_t i;

    for (i = 0; i < n; i++) {
        a += p[i];
        if (a >= 65521u) a -= 65521u;
        b += a;
        if (b >= 65521u) b -= 65521u;
    }
    return (b << 16) | a;
}

typedef struct {
    unsigned char *buf;
    size_t cap;
    size_t len;
    unsigned bitbuf;
    int bitcnt;
    int ok;
} Bits;

static void bits_byte(Bits *b, unsigned char v)
{
    if (!b->ok) return;
    if (b->len >= b->cap) { b->ok = 0; return; }
    b->buf[b->len++] = v;
}

static void bits_put(Bits *b, unsigned val, int n)
{
    b->bitbuf |= (val & ((1u << n) - 1u)) << b->bitcnt;
    b->bitcnt += n;
    while (b->bitcnt >= 8) {
        bits_byte(b, (unsigned char)(b->bitbuf & 0xFF));
        b->bitbuf >>= 8;
        b->bitcnt -= 8;
    }
}

static void bits_huff(Bits *b, unsigned code, int n)
{
    int i;
    for (i = n - 1; i >= 0; i--)
        bits_put(b, (code >> i) & 1u, 1);
}

static void bits_flush(Bits *b)
{
    if (b->bitcnt > 0) {
        bits_byte(b, (unsigned char)(b->bitbuf & 0xFF));
        b->bitbuf = 0;
        b->bitcnt = 0;
    }
}

static const unsigned short s_lenBase[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
    67, 83, 99, 115, 131, 163, 195, 227, 258
};
static const unsigned char s_lenExtra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
    4, 4, 4, 4, 5, 5, 5, 5, 0
};
static const unsigned short s_distBase[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
    769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
};
static const unsigned char s_distExtra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
    9, 9, 10, 10, 11, 11, 12, 12, 13, 13
};

static void emit_symbol(Bits *b, int sym)
{
    if (sym <= 143)      bits_huff(b, (unsigned)(0x30 + sym), 8);
    else if (sym <= 255) bits_huff(b, (unsigned)(0x190 + sym - 144), 9);
    else if (sym <= 279) bits_huff(b, (unsigned)(sym - 256), 7);
    else                 bits_huff(b, (unsigned)(0xC0 + sym - 280), 8);
}

static void emit_match(Bits *b, int len, int dist)
{
    int i;

    for (i = 28; i > 0; i--)
        if (len >= (int)s_lenBase[i]) break;
    emit_symbol(b, 257 + i);
    if (s_lenExtra[i])
        bits_put(b, (unsigned)(len - s_lenBase[i]), s_lenExtra[i]);

    for (i = 29; i > 0; i--)
        if (dist >= (int)s_distBase[i]) break;
    bits_huff(b, (unsigned)i, 5);
    if (s_distExtra[i])
        bits_put(b, (unsigned)(dist - s_distBase[i]), s_distExtra[i]);
}

#define BZP_MIN_MATCH  3
#define BZP_MAX_MATCH  258
#define BZP_WINDOW     32768
#define BZP_HASH_BITS  15
#define BZP_HASH_SIZE  (1 << BZP_HASH_BITS)
#define BZP_MAX_CHAIN  64

static unsigned bzp_hash(const unsigned char *p)
{
    return (((unsigned)p[0] << 10) ^ ((unsigned)p[1] << 5) ^ (unsigned)p[2]) &
           (BZP_HASH_SIZE - 1);
}

static size_t deflate_fixed(const unsigned char *src, size_t n,
                            unsigned char *out, size_t outCap)
{
    Bits b;
    int *head = NULL, *prev = NULL;
    size_t pos = 0;
    size_t i;

    memset(&b, 0, sizeof(b));
    b.buf = out;
    b.cap = outCap;
    b.ok = 1;

    bits_put(&b, 1, 1);
    bits_put(&b, 1, 2);

    if (n >= BZP_MIN_MATCH) {
        head = (int *)malloc(sizeof(int) * BZP_HASH_SIZE);
        prev = (int *)malloc(sizeof(int) * n);
        if (!head || !prev) {
            free(head);
            free(prev);
            head = NULL;
            prev = NULL;
        } else {
            for (i = 0; i < (size_t)BZP_HASH_SIZE; i++) head[i] = -1;
        }
    }

    while (pos < n && b.ok) {
        int bestLen = 0, bestDist = 0;

        if (head && pos + BZP_MIN_MATCH <= n) {
            unsigned h = bzp_hash(src + pos);
            int j = head[h];
            int chain = 0;
            size_t maxLen = n - pos;

            if (maxLen > BZP_MAX_MATCH) maxLen = BZP_MAX_MATCH;

            while (j >= 0 && chain++ < BZP_MAX_CHAIN) {
                size_t dist = pos - (size_t)j;
                size_t k = 0;

                if (dist > (size_t)BZP_WINDOW) break;
                if (bestLen > 0 && src[(size_t)j + (size_t)bestLen] !=
                                   src[pos + (size_t)bestLen]) {
                    j = prev[j];
                    continue;
                }
                while (k < maxLen && src[(size_t)j + k] == src[pos + k]) k++;
                if ((int)k > bestLen) {
                    bestLen = (int)k;
                    bestDist = (int)dist;
                    if (k == maxLen) break;
                }
                j = prev[j];
            }
        }

        if (bestLen >= BZP_MIN_MATCH) {
            emit_match(&b, bestLen, bestDist);
        } else {
            bestLen = 1;
            emit_symbol(&b, src[pos]);
        }

        if (head) {
            int step;
            for (step = 0; step < bestLen; step++) {
                size_t p = pos + (size_t)step;
                unsigned h;
                if (p + BZP_MIN_MATCH > n) break;
                h = bzp_hash(src + p);
                prev[p] = head[h];
                head[h] = (int)p;
            }
        }
        pos += (size_t)bestLen;
    }

    emit_symbol(&b, 256);
    bits_flush(&b);

    free(head);
    free(prev);
    return b.ok ? b.len : 0;
}

static int abs_sum(const unsigned char *row, size_t n)
{
    size_t i;
    int s = 0;
    for (i = 0; i < n; i++) {
        int v = (int)(signed char)row[i];
        s += v < 0 ? -v : v;
    }
    return s;
}

static unsigned char paeth(int a, int b, int c)
{
    int p = a + b - c;
    int pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p;
    int pc = p > c ? p - c : c - p;

    if (pa <= pb && pa <= pc) return (unsigned char)a;
    if (pb <= pc) return (unsigned char)b;
    return (unsigned char)c;
}

static void filter_row(const unsigned char *cur, const unsigned char *up,
                       int stride, int bpp, unsigned char *out,
                       unsigned char *scratch)
{
    int type, best = 0, bestCost = -1, i;

    for (type = 0; type < 5; type++) {
        int cost;
        for (i = 0; i < stride; i++) {
            int a = (i >= bpp) ? cur[i - bpp] : 0;
            int b = up ? up[i] : 0;
            int c = (up && i >= bpp) ? up[i - bpp] : 0;
            int v;
            switch (type) {
            case 0:  v = cur[i]; break;
            case 1:  v = cur[i] - a; break;
            case 2:  v = cur[i] - b; break;
            case 3:  v = cur[i] - ((a + b) >> 1); break;
            default: v = cur[i] - paeth(a, b, c); break;
            }
            scratch[i] = (unsigned char)v;
        }
        cost = abs_sum(scratch, (size_t)stride);
        if (bestCost < 0 || cost < bestCost) {
            bestCost = cost;
            best = type;
            memcpy(out + 1, scratch, (size_t)stride);
        }
    }
    out[0] = (unsigned char)best;
}

static void be32(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static size_t put_chunk(unsigned char *p, const char *type,
                        const unsigned char *data, size_t n)
{
    unsigned crc;

    be32(p, (unsigned)n);
    memcpy(p + 4, type, 4);
    if (n) memcpy(p + 8, data, n);
    crc = crc32_of(p + 4, n + 4);
    be32(p + 8 + n, crc);
    return n + 12;
}

int bzpng_write(const char *path, const unsigned *pix,
                const unsigned char *alpha, int w, int h)
{
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    unsigned char ihdr[13];
    unsigned char *raw = NULL, *scratch = NULL, *comp = NULL, *file = NULL;
    size_t stride, rawSize, compCap, compLen, fileLen, zlibLen;
    int bpp = alpha ? 4 : 3;
    int x, y, ok = 0;
    HANDLE fh;
    DWORD wrote = 0;

    if (!path || !pix || w <= 0 || h <= 0) return 0;
    if (w > 16384 || h > 16384) return 0;

    stride = (size_t)w * (size_t)bpp;
    rawSize = (stride + 1) * (size_t)h;

    raw = (unsigned char *)malloc(rawSize);
    scratch = (unsigned char *)malloc(stride * 2 + 8);
    if (!raw || !scratch) goto done;

    {
        unsigned char *lineCur = scratch;
        unsigned char *lineUp = scratch + stride;
        unsigned char *tmp = (unsigned char *)malloc(stride + 8);
        if (!tmp) goto done;

        for (y = 0; y < h; y++) {
            const unsigned *srow = pix + (size_t)y * (size_t)w;
            const unsigned char *arow =
                alpha ? alpha + (size_t)y * (size_t)w : NULL;
            unsigned char *p = lineCur;

            for (x = 0; x < w; x++) {
                unsigned c = srow[x];
                *p++ = (unsigned char)((c >> 16) & 0xFF);
                *p++ = (unsigned char)((c >> 8) & 0xFF);
                *p++ = (unsigned char)(c & 0xFF);
                if (alpha) *p++ = arow[x];
            }

            filter_row(lineCur, y ? lineUp : NULL, (int)stride, bpp,
                       raw + (stride + 1) * (size_t)y, tmp);

            {
                unsigned char *swap = lineUp;
                lineUp = lineCur;
                lineCur = swap;
            }
        }
        free(tmp);
    }

    compCap = rawSize + rawSize / 2 + 4096;
    comp = (unsigned char *)malloc(compCap);
    if (!comp) goto done;
    compLen = deflate_fixed(raw, rawSize, comp, compCap);
    if (!compLen) goto done;

    zlibLen = compLen + 6;
    fileLen = 8 + (13 + 12) + (zlibLen + 12) + (0 + 12);
    file = (unsigned char *)malloc(fileLen);
    if (!file) goto done;

    {
        unsigned char *p = file;
        unsigned char *idat;

        memcpy(p, sig, 8);
        p += 8;

        be32(ihdr + 0, (unsigned)w);
        be32(ihdr + 4, (unsigned)h);
        ihdr[8] = 8;
        ihdr[9] = (unsigned char)(alpha ? 6 : 2);
        ihdr[10] = 0;
        ihdr[11] = 0;
        ihdr[12] = 0;
        p += put_chunk(p, "IHDR", ihdr, 13);

        idat = (unsigned char *)malloc(zlibLen);
        if (!idat) goto done;
        idat[0] = 0x78;
        idat[1] = 0x01;
        memcpy(idat + 2, comp, compLen);
        be32(idat + 2 + compLen, adler32_of(raw, rawSize));
        p += put_chunk(p, "IDAT", idat, zlibLen);
        free(idat);

        p += put_chunk(p, "IEND", NULL, 0);
        fileLen = (size_t)(p - file);
    }

    fh = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                     FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) goto done;
    ok = WriteFile(fh, file, (DWORD)fileLen, &wrote, NULL) &&
         wrote == (DWORD)fileLen;
    CloseHandle(fh);
    if (!ok) DeleteFileA(path);

done:
    free(file);
    free(comp);
    free(scratch);
    free(raw);
    return ok;
}
