#include "images.h"
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
using namespace Gdiplus;
using namespace Gdiplus::DllExports;

static ULONG_PTR g_token = 0;
static bool gdip(void)
{
	GdiplusStartupInput in;
	return g_token || GdiplusStartup(&g_token, &in, NULL) == Ok;
}
void pi_stop(void) { if (g_token) { GdiplusShutdown(g_token); g_token = 0; } }

static bool no(char *why, unsigned cap, const char *fmt, int n) { if (why && cap) { _snprintf(why, cap, fmt, n); why[cap - 1] = 0; } return false; }

static bool pixels(GpBitmap *b, PiImage &out)
{
	UINT w = 0, h = 0; BitmapData d; Rect r; bool ok;
	if (GdipGetImageWidth(b, &w) != Ok || GdipGetImageHeight(b, &h) != Ok || !w || !h || w > 4096 || h > 4096) return false;
	r = Rect(0, 0, (INT)w, (INT)h); memset(&d, 0, sizeof(d));
	if (GdipBitmapLockBits(b, &r, ImageLockModeRead, PixelFormat32bppARGB, &d) != Ok) return false;
	out.w = (int)w; out.h = (int)h; out.px.assign((size_t)w * h, 0);
	for (UINT y = 0; y < h; y++) {
		const DWORD *s = (const DWORD *)((const BYTE *)d.Scan0 + (ptrdiff_t)y * d.Stride);
		for (UINT x = 0; x < w; x++) {
			unsigned a = s[x] >> 24, i, v = 0;
			for (i = 0; i < 24; i += 8) v |= (((s[x] >> i & 255) * a + 255 * (255 - a) + 127) / 255) << i;
			out.px[(size_t)y * w + x] = v;
		}
	}
	ok = GdipBitmapUnlockBits(b, &d) == Ok;
	return ok;
}
bool pi_load_file(const wchar_t *path, PiImage &out)
{
	GpBitmap *b = NULL; bool ok;
	out = PiImage();
	if (!gdip() || GdipCreateBitmapFromFile(path, &b) != Ok || !b) return false;
	ok = pixels(b, out); GdipDisposeImage(b);
	if (!ok) out = PiImage();
	return ok;
}
bool pi_load_memory(const void *data, size_t n, PiImage &out)
{
	HGLOBAL g; IStream *st = NULL; GpBitmap *b = NULL; bool ok = false;
	out = PiImage();
	if (!n || !gdip() || (g = GlobalAlloc(GMEM_MOVEABLE, n)) == NULL) return false;
	memcpy(GlobalLock(g), data, n); GlobalUnlock(g);
	if (CreateStreamOnHGlobal(g, TRUE, &st) != S_OK) { GlobalFree(g); return false; }
	if (GdipCreateBitmapFromStream(st, &b) == Ok && b) { ok = pixels(b, out); GdipDisposeImage(b); }
	st->Release();
	if (!ok) out = PiImage();
	return ok;
}
void pi_trim(PiImage &im, int w, int h)
{
	PiImage t; t.w = std::min(w, im.w); t.h = std::min(h, im.h);
	if (im.empty() || (t.w == im.w && t.h == im.h)) return;
	t.px.resize((size_t)t.w * t.h);
	for (int y = 0; y < t.h; y++) std::copy(im.px.begin() + (size_t)y * im.w, im.px.begin() + (size_t)y * im.w + t.w, t.px.begin() + (size_t)y * t.w);
	im = t;
}

std::string pi_bmp(const PiImage &im)
{
	BITMAPFILEHEADER f; BITMAPINFOHEADER i; std::string s; const size_t line = (size_t)im.w * 4;
	if (im.empty()) return s;
	memset(&f, 0, sizeof(f)); memset(&i, 0, sizeof(i));
	i.biSize = sizeof(i); i.biWidth = im.w; i.biHeight = im.h; i.biPlanes = 1; i.biBitCount = 32; i.biSizeImage = (DWORD)(line * im.h);
	f.bfType = 0x4D42; f.bfOffBits = sizeof(f) + sizeof(i); f.bfSize = f.bfOffBits + i.biSizeImage;
	s.append((const char *)&f, sizeof(f)); s.append((const char *)&i, sizeof(i));
	for (int y = im.h - 1; y >= 0; y--) for (int x = 0; x < im.w; x++) { DWORD v = im.px[(size_t)y * im.w + x] | 0xFF000000u; s.append((const char *)&v, 4); }
	return s;
}
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
std::string pi_base64(const std::string &s)
{
	std::string o; size_t i;
	for (i = 0; i < s.size(); i += 3) {
		unsigned n = (unsigned)std::min<size_t>(3, s.size() - i), v = (unsigned char)s[i] << 16;
		if (n > 1) v |= (unsigned char)s[i + 1] << 8;
		if (n > 2) v |= (unsigned char)s[i + 2];
		o += B64[v >> 18]; o += B64[v >> 12 & 63]; o += n > 1 ? B64[v >> 6 & 63] : '='; o += n > 2 ? B64[v & 63] : '=';
	}
	return o;
}
std::string pi_unbase64(const std::string &s)
{
	std::string o; unsigned v = 0, n = 0;
	for (char c : s) {
		const char *p = c ? strchr(B64, c) : NULL;
		if (c == '=') break;
		if (!p) continue;
		v = v << 6 | (unsigned)(p - B64); n += 6;
		if (n >= 8) { n -= 8; o += (char)(v >> n & 255); }
	}
	return o;
}

static bool encoder(const wchar_t *mime, CLSID *id)
{
	UINT n = 0, bytes = 0, i; bool ok = false;
	if (GdipGetImageEncodersSize(&n, &bytes) != Ok || !bytes) return false;
	std::vector<BYTE> b(bytes); ImageCodecInfo *c = (ImageCodecInfo *)&b[0];
	if (GdipGetImageEncoders(n, bytes, c) != Ok) return false;
	for (i = 0; i < n; i++) if (!wcscmp(c[i].MimeType, mime)) { *id = c[i].Clsid; ok = true; }
	return ok;
}
static bool write_bmp(const wchar_t *path, const BITMAPINFOHEADER *h, unsigned colours, size_t bits, int clear, char *why, unsigned cap)
{
	std::vector<BYTE> d((const BYTE *)h, (const BYTE *)h + h->biSize + colours * sizeof(RGBQUAD) + bits); BITMAPFILEHEADER f; HANDLE o; DWORD n = 0; bool ok;
	if (clear >= 0 && (unsigned)clear < colours) memset(&d[h->biSize + clear * sizeof(RGBQUAD)], 0xFF, 3);
	memset(&f, 0, sizeof(f)); f.bfType = 0x4D42; f.bfOffBits = (DWORD)(sizeof(f) + h->biSize + colours * sizeof(RGBQUAD)); f.bfSize = (DWORD)(sizeof(f) + d.size());
	o = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (o == INVALID_HANDLE_VALUE) return no(why, cap, "the file could not be made (%d)", (int)GetLastError());
	ok = WriteFile(o, &f, sizeof(f), &n, NULL) && n == sizeof(f) && WriteFile(o, &d[0], (DWORD)d.size(), &n, NULL) && n == d.size();
	CloseHandle(o);
	return ok || no(why, cap, "the file could not be written (%d)", (int)GetLastError());
}
bool pi_write_dib(const wchar_t *path, const void *dib, PiFormat f, int clear, char *why, unsigned cap)
{
	const BITMAPINFOHEADER *h = (const BITMAPINFOHEADER *)dib; unsigned colours, i, stride, rows; const BYTE *bits; CLSID id; GpBitmap *b = NULL; GpStatus s;
	if (!h || h->biSize < sizeof(*h) || h->biSize > 124 || h->biPlanes != 1 || h->biWidth <= 0 || !h->biHeight || h->biWidth > 16384 || abs(h->biHeight) > 16384) return no(why, cap, "the picture's header is not one (%d)", h ? (int)h->biSize : 0);
	if (h->biCompression != BI_RGB || (h->biBitCount != 8 && h->biBitCount != 24 && h->biBitCount != 32)) return no(why, cap, "the picture has %d bits a pixel, or is packed", h->biBitCount);
	colours = h->biBitCount == 8 ? (h->biClrUsed ? h->biClrUsed : 256) : h->biClrUsed;
	if (colours > 256) return no(why, cap, "the picture has %d colours", (int)colours);
	stride = ((unsigned)h->biWidth * h->biBitCount + 31) / 32 * 4; rows = (unsigned)abs(h->biHeight);
	bits = (const BYTE *)h + h->biSize + colours * sizeof(RGBQUAD);
	if (f == PI_BMP) return write_bmp(path, h, colours, (size_t)stride * rows, clear, why, cap);
	if (!gdip()) return no(why, cap, "GDI+ did not start (%d)", 0);
	if (!encoder(f == PI_GIF ? L"image/gif" : L"image/png", &id)) return no(why, cap, "GDI+ cannot write this kind of file (%d)", (int)f);
	s = GdipCreateBitmapFromScan0(h->biWidth, (INT)rows, h->biHeight > 0 ? -(INT)stride : (INT)stride, h->biBitCount == 8 ? PixelFormat8bppIndexed : h->biBitCount == 24 ? PixelFormat24bppRGB : PixelFormat32bppRGB,
	                              (BYTE *)(h->biHeight > 0 ? bits + (size_t)stride * (rows - 1) : bits), &b);
	if (s != Ok || !b) return no(why, cap, "GDI+ did not take the picture (%d)", (int)s);
	if (h->biBitCount == 8) {
		std::vector<BYTE> pb(sizeof(ColorPalette) + 256 * sizeof(ARGB)); ColorPalette *p = (ColorPalette *)&pb[0]; const RGBQUAD *q = (const RGBQUAD *)((const BYTE *)h + h->biSize);
		p->Count = 256; p->Flags = clear >= 0 ? PaletteFlagsHasAlpha : 0;
		for (i = 0; i < 256; i++) p->Entries[i] = (i == (unsigned)clear ? 0u : 0xFF000000u) | (i < colours ? (ARGB)q[i].rgbRed << 16 | (ARGB)q[i].rgbGreen << 8 | q[i].rgbBlue : 0u);
		s = GdipSetImagePalette(b, p);
	}
	if (s == Ok) s = GdipSaveImageToFile(b, path, &id, NULL);
	GdipDisposeImage(b);
	return s == Ok || no(why, cap, "GDI+ could not write the file (%d)", (int)s);
}
