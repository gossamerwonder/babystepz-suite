#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "toyscan.h"

#define CONCEPT_FIELD  0x3E08u
#define SETTER_DISP    0x244u
#define MAX_EXPORTS    32768
#define MAX_SECTIONS   96
#define MAX_UNION      (TS_MAX_TOYS * 2 * TS_MAX_PER_TOY)

static ToyScanCtor  g_ctor[TS_MAX_CTORS];
static unsigned     g_nCtor;
static ToyScanToy   g_toy[TS_MAX_TOYS];
static unsigned     g_nToy;
static unsigned     g_toysDropped, g_exports, g_ambiguous, g_spare;
static char         g_engineDll[64];
static unsigned     g_starts[MAX_EXPORTS];
static int          g_union[MAX_UNION];

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
static unsigned rd32(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }

struct Sec { unsigned va, vsize, raw, rawSize, chars; };
struct Pe  { const unsigned char *d; unsigned size, nSec, secOff, dirOff, nDirs; };

static bool sec_get(const Pe &pe, unsigned i, Sec *s)
{
	const unsigned char *p = pe.d + pe.secOff + 40u * i;
	s->vsize = rd32(p + 8); s->va = rd32(p + 12); s->rawSize = rd32(p + 16); s->raw = rd32(p + 20); s->chars = rd32(p + 36);
	if (s->raw > pe.size) s->rawSize = 0;
	else if (s->rawSize > pe.size - s->raw) s->rawSize = pe.size - s->raw;
	return true;
}

static bool pe_open(const unsigned char *d, unsigned size, Pe *pe, int *status)
{
	unsigned lf, opt, optSize;
	*status = TOY_NOT_PE;
	if (!d || size < 0x40 || d[0] != 'M' || d[1] != 'Z') return false;
	*status = TOY_BAD_PE;
	lf = rd32(d + 0x3C);
	if (lf > size || size - lf < 24 || memcmp(d + lf, "PE\0\0", 4) != 0) return false;
	pe->d = d; pe->size = size;
	pe->nSec = rd16(d + lf + 6);
	optSize = rd16(d + lf + 20);
	opt = lf + 24;
	if (pe->nSec == 0 || pe->nSec > MAX_SECTIONS || optSize < 96 || optSize > size || opt > size - optSize) return false;
	if (rd16(d + opt) != 0x10B) return false;
	pe->nDirs = rd32(d + opt + 92);
	if (pe->nDirs > (optSize - 96) / 8) pe->nDirs = (optSize - 96) / 8;
	if (pe->nDirs > 16) pe->nDirs = 16;
	pe->dirOff = opt + 96;
	pe->secOff = opt + optSize;
	if (pe->secOff > size || size - pe->secOff < 40u * pe->nSec) return false;
	*status = TOY_OK;
	return true;
}

static bool pe_dir(const Pe &pe, unsigned idx, unsigned *rva, unsigned *sz)
{
	if (idx >= pe.nDirs) return false;
	*rva = rd32(pe.d + pe.dirOff + 8 * idx); *sz = rd32(pe.d + pe.dirOff + 8 * idx + 4);
	return true;
}

static unsigned pe_avail(const Pe &pe, unsigned rva, const unsigned char **p)
{
	unsigned i;
	for (i = 0; i < pe.nSec; i++) {
		Sec s; sec_get(pe, i, &s);
		if (rva >= s.va && rva - s.va < s.rawSize) { *p = pe.d + s.raw + (rva - s.va); return s.rawSize - (rva - s.va); }
	}
	return 0;
}

static const unsigned char *pe_rva(const Pe &pe, unsigned rva, unsigned len)
{
	const unsigned char *p = NULL; unsigned n = pe_avail(pe, rva, &p);
	return (n >= len && len > 0) ? p : NULL;
}

static const char *pe_cstr(const Pe &pe, unsigned rva, unsigned max)
{
	const unsigned char *p = NULL; unsigned n = pe_avail(pe, rva, &p), i;
	if (n > max) n = max;
	for (i = 0; i < n; i++) if (!p[i]) return (const char *)p;
	return NULL;
}

struct Found { int vals[TS_MAX_PER_TOY]; unsigned n, opaque; bool overflow; };

static void note_val(Found *f, int v)
{
	unsigned i;
	if (v == -1) return;
	for (i = 0; i < f->n; i++) if (f->vals[i] == v) return;
	if (f->n < TS_MAX_PER_TOY) f->vals[f->n++] = v; else f->overflow = true;
}

static void scan_code(const unsigned char *p, unsigned n, Found *f)
{
	unsigned i, at, disp; unsigned char op, m;
	for (i = 0; i + 6 <= n; i++) {
		op = p[i];
		if (op != 0xC7 && op != 0x89 && op != 0xFF) continue;
		m = p[i + 1];
		if ((m & 0xC0) != 0x80) continue;
		at = ((m & 7) == 4) ? i + 3 : i + 2;
		if (at + 4 > n) continue;
		disp = rd32(p + at);
		if (op == 0xC7) {
			if ((m & 0x38) != 0 || disp != CONCEPT_FIELD || at + 8 > n) continue;
			note_val(f, (int)rd32(p + at + 4));
		} else if (op == 0x89) {
			if (disp == CONCEPT_FIELD) f->opaque++;
		} else {
			if ((m & 0x38) == 0x10 && disp == SETTER_DISP) f->opaque++;
		}
	}
}

static int cmp_unsigned(const void *a, const void *b) { unsigned x = *(const unsigned *)a, y = *(const unsigned *)b; return x < y ? -1 : x > y; }
static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return x < y ? -1 : x > y; }

static bool logn(ToyScanLog log) { return log != NULL; }

bool toyscan_engine(const unsigned char *exe, unsigned size, char *why, unsigned cap, ToyScanLog log)
{
	Pe pe; int st; unsigned erva, esz, nFuncs, nNames, aF, aN, aO, i, nStart = 0;
	const unsigned char *ed, *funcs, *names, *ords; const char *dll;
	g_nCtor = 0; g_exports = g_ambiguous = g_spare = 0; g_engineDll[0] = 0;
	if (!pe_open(exe, size, &pe, &st)) return refuse(why, cap, "the exe is not a readable PE32 file (status %d)", st);
	if (!pe_dir(pe, 0, &erva, &esz) || !erva || esz < 40) return refuse(why, cap, "the exe has no export directory");
	ed = pe_rva(pe, erva, 40);
	if (!ed) return refuse(why, cap, "the exe's export directory is not inside the file");
	nFuncs = rd32(ed + 20); nNames = rd32(ed + 24); aF = rd32(ed + 28); aN = rd32(ed + 32); aO = rd32(ed + 36);
	if (nFuncs == 0 || nFuncs > MAX_EXPORTS || nNames > MAX_EXPORTS) return refuse(why, cap, "the exe's export directory is empty or too large (%u functions, %u names)", nFuncs, nNames);
	funcs = pe_rva(pe, aF, 4 * nFuncs); names = nNames ? pe_rva(pe, aN, 4 * nNames) : NULL; ords = nNames ? pe_rva(pe, aO, 2 * nNames) : NULL;
	if (!funcs || (nNames && (!names || !ords))) return refuse(why, cap, "the exe's export tables are not inside the file");
	dll = pe_cstr(pe, rd32(ed + 12), sizeof(g_engineDll));
	if (!dll) return refuse(why, cap, "the exe's export directory names no module");
	strncpy(g_engineDll, dll, sizeof(g_engineDll) - 1); g_engineDll[sizeof(g_engineDll) - 1] = 0;
	for (i = 0; i < nFuncs; i++) {
		unsigned f = rd32(funcs + 4 * i);
		if (!f || (f >= erva && f - erva < esz)) continue;
		g_starts[nStart++] = f;
	}
	qsort(g_starts, nStart, sizeof(unsigned), cmp_unsigned);
	for (i = 0; i < nNames; i++) {
		const char *nm = pe_cstr(pe, rd32(names + 4 * i), 256); unsigned o, f, lo, hi, next, len, k, avail; const unsigned char *p = NULL; Found fd; unsigned c;
		if (!nm || strncmp(nm, "??0", 3) != 0) continue;
		o = rd16(ords + 2 * i);
		if (o >= nFuncs) continue;
		f = rd32(funcs + 4 * o);
		if (!f || (f >= erva && f - erva < esz)) continue;
		g_exports++;
		lo = 0; hi = nStart;
		while (lo < hi) { unsigned mid = (lo + hi) / 2; if (g_starts[mid] <= f) lo = mid + 1; else hi = mid; }
		next = lo < nStart ? g_starts[lo] : f + TS_CTOR_SPAN;
		len = next - f; if (len > TS_CTOR_SPAN) len = TS_CTOR_SPAN;
		avail = pe_avail(pe, f, &p);
		if (avail < len) len = avail;
		if (!len) continue;
		for (k = 3; k + 3 <= len; k++)
			if (p[k] == 0x55 && p[k + 1] == 0x8B && p[k + 2] == 0xEC && (p[k - 1] == 0xC3 || p[k - 1] == 0xCC || p[k - 1] == 0x90 || p[k - 3] == 0xC2)) { len = k; break; }
		memset(&fd, 0, sizeof(fd));
		scan_code(p, len, &fd);
		if (fd.n == 0) continue;
		if (fd.n > 1 || fd.overflow) {
			g_ambiguous++;
			if (logn(log)) log("toyscan: engine constructor %s stores %u different concepts: credited to no toy", nm, fd.n);
			continue;
		}
		if (strlen(nm) >= TS_NAME_MAX || g_nCtor >= TS_MAX_CTORS) { g_spare++; if (logn(log)) log("toyscan: engine constructor %s dropped: the carrier table or its name length is full", nm); continue; }
		for (c = 0; c < g_nCtor; c++) if (!strcmp(g_ctor[c].name, nm)) break;
		if (c < g_nCtor) continue;
		strcpy(g_ctor[g_nCtor].name, nm); g_ctor[g_nCtor].concept = fd.vals[0]; g_nCtor++;
		if (logn(log)) log("toyscan: engine carrier %s -> concept %d", nm, fd.vals[0]);
	}
	return true;
}

static void add_distinct(int *arr, unsigned *n, int v)
{
	unsigned i;
	for (i = 0; i < *n; i++) if (arr[i] == v) return;
	if (*n < TS_MAX_PER_TOY) arr[(*n)++] = v;
}

static void scan_imports(const Pe &pe, ToyScanToy *t)
{
	unsigned irva, isz, k, j;
	if (!g_nCtor || !g_engineDll[0] || !pe_dir(pe, 1, &irva, &isz) || !irva) return;
	for (k = 0; k < 1024; k++) {
		const unsigned char *id; unsigned oft, nameRva, ft, th; const char *dll;
		if (irva + 20u * k < irva) return;
		id = pe_rva(pe, irva + 20u * k, 20);
		if (!id) return;
		oft = rd32(id); nameRva = rd32(id + 12); ft = rd32(id + 16);
		if (!oft && !nameRva && !ft) return;
		dll = pe_cstr(pe, nameRva, 64);
		if (!dll || _stricmp(dll, g_engineDll) != 0) continue;
		th = oft ? oft : ft;
		for (j = 0; j < 20000; j++) {
			const unsigned char *tp; unsigned v, c; const char *nm;
			tp = pe_rva(pe, th + 4u * j, 4);
			if (!tp) break;
			v = rd32(tp);
			if (!v) break;
			if (v & 0x80000000u) { t->nOrdinal++; continue; }
			nm = pe_cstr(pe, v + 2, TS_NAME_MAX);
			if (!nm) continue;
			for (c = 0; c < g_nCtor; c++) if (!strcmp(nm, g_ctor[c].name)) { add_distinct(t->inherited, &t->nInherited, g_ctor[c].concept); break; }
		}
	}
}

static const char *status_text(int s) { return s == TOY_UNREADABLE ? "unreadable" : s == TOY_NOT_PE ? "not a PE file" : "a damaged PE file"; }

static void list_str(char *buf, unsigned cap, const int *v, unsigned n)
{
	unsigned i, o = 0;
	buf[0] = 0;
	for (i = 0; i < n && o + 12 < cap; i++) o += _snprintf(buf + o, cap - o, "%s%d", i ? " " : "", v[i]);
	buf[cap - 1] = 0;
}

static void log_toy(const ToyScanToy *t, ToyScanLog log)
{
	char a[160], b[160];
	if (!log) return;
	if (t->status != TOY_OK) { log("toyscan: %s: NOT READ (%s)", t->file, status_text(t->status)); return; }
	list_str(a, sizeof(a), t->own, t->nOwn); list_str(b, sizeof(b), t->inherited, t->nInherited);
	if (!t->nOwn && !t->nInherited)
		log("toyscan: %s: no concept (stays -1)%s", t->file, t->nOpaque || t->nOrdinal ? " -- but it has run-time concept stores or ordinal imports the scan cannot read" : "");
	else
		log("toyscan: %s: own [%s] inherited [%s]%s", t->file, a, b, t->nOpaque || t->nOrdinal ? " (and run-time concept stores or ordinal imports the scan cannot read)" : "");
}

static ToyScanToy *new_toy(const char *file, ToyScanLog log)
{
	ToyScanToy *t;
	if (g_nToy >= TS_MAX_TOYS) { if (!g_toysDropped++ && log) log("toyscan: more than %d toy files: the rest are not scanned", TS_MAX_TOYS); return NULL; }
	t = &g_toy[g_nToy++];
	memset(t, 0, sizeof(*t));
	strncpy(t->file, file ? file : "", sizeof(t->file) - 1);
	return t;
}

void toyscan_add_unreadable(const char *file, ToyScanLog log)
{
	ToyScanToy *t = new_toy(file, log);
	if (!t) return;
	t->status = TOY_UNREADABLE;
	log_toy(t, log);
}

void toyscan_add_toy(const char *file, const unsigned char *img, unsigned size, ToyScanLog log)
{
	ToyScanToy *t = new_toy(file, log); Pe pe; int st; Found fd; unsigned i;
	if (!t) return;
	if (!pe_open(img, size, &pe, &st)) { t->status = st; log_toy(t, log); return; }
	memset(&fd, 0, sizeof(fd));
	for (i = 0; i < pe.nSec; i++) {
		Sec s; sec_get(pe, i, &s);
		if (!(s.chars & (0x20000000u | 0x20u)) || !s.rawSize) continue;
		scan_code(pe.d + s.raw, s.vsize && s.vsize < s.rawSize ? s.vsize : s.rawSize, &fd);
	}
	memcpy(t->own, fd.vals, sizeof(t->own)); t->nOwn = fd.n; t->nOpaque = fd.opaque; t->overflow = fd.overflow;
	scan_imports(pe, t);
	t->status = TOY_OK;
	log_toy(t, log);
}

void toyscan_reset(void)
{
	memset(g_ctor, 0, sizeof(g_ctor)); memset(g_toy, 0, sizeof(g_toy));
	g_nCtor = g_nToy = g_toysDropped = g_exports = g_ambiguous = g_spare = 0; g_engineDll[0] = 0;
}

static unsigned union_build(void)
{
	unsigned i, j, n = 0, u = 0;
	for (i = 0; i < g_nToy; i++) {
		const ToyScanToy *t = &g_toy[i];
		if (t->status != TOY_OK) continue;
		for (j = 0; j < t->nOwn; j++) if (t->own[j] >= 0 && u < MAX_UNION) g_union[u++] = t->own[j];
		for (j = 0; j < t->nInherited; j++) if (t->inherited[j] >= 0 && u < MAX_UNION) g_union[u++] = t->inherited[j];
	}
	qsort(g_union, u, sizeof(int), cmp_int);
	for (i = 0; i < u; i++) if (i == 0 || g_union[i] != g_union[i - 1]) g_union[n++] = g_union[i];
	return n;
}

unsigned toyscan_concepts(int *out, unsigned cap)
{
	unsigned n = union_build(), i;
	if (!out) return 0;
	if (n > cap) n = cap;
	for (i = 0; i < n; i++) out[i] = g_union[i];
	return n;
}

unsigned toyscan_toy_count(void) { return g_nToy; }
const ToyScanToy *toyscan_toy(unsigned i) { return i < g_nToy ? &g_toy[i] : NULL; }
unsigned toyscan_ctor_count(void) { return g_nCtor; }
const ToyScanCtor *toyscan_ctor(unsigned i) { return i < g_nCtor ? &g_ctor[i] : NULL; }

void toyscan_stats(ToyScanStats *out)
{
	unsigned i;
	memset(out, 0, sizeof(*out));
	out->engineExports = g_exports; out->engineCtors = g_nCtor; out->engineAmbiguous = g_ambiguous; out->engineSpare = g_spare;
	out->toys = g_nToy; out->toysDropped = g_toysDropped;
	for (i = 0; i < g_nToy; i++) {
		const ToyScanToy *t = &g_toy[i];
		if (t->status == TOY_OK) out->ok++; else if (t->status == TOY_UNREADABLE) out->unreadable++; else if (t->status == TOY_NOT_PE) out->notPe++; else out->badPe++;
		if (t->status == TOY_OK && (t->nOwn || t->nInherited)) out->carriers++;
		if (t->nOpaque) out->opaqueToys++;
		if (t->nOrdinal) out->ordinalToys++;
	}
	out->distinct = union_build();
}

static bool read_all(const char *path, unsigned maxBytes, unsigned char **buf, unsigned *size)
{
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD n, got, total = 0; unsigned char *b;
	*buf = NULL; *size = 0;
	if (h == INVALID_HANDLE_VALUE) return false;
	n = GetFileSize(h, NULL);
	if (n == INVALID_FILE_SIZE || n > maxBytes) { CloseHandle(h); return false; }
	b = (unsigned char *)malloc(n ? n : 1);
	if (!b) { CloseHandle(h); return false; }
	while (total < n && ReadFile(h, b + total, n - total, &got, NULL) && got) total += got;
	CloseHandle(h);
	if (total != n) { free(b); return false; }
	*buf = b; *size = n;
	return true;
}

bool toyscan_files(const char *exePath, const char *toyzDir, char *why, unsigned cap, ToyScanLog log)
{
	unsigned char *exe; unsigned exeSize; char pat[MAX_PATH + 16], full[MAX_PATH + 16], err[160] = ""; WIN32_FIND_DATAA fd; HANDLE h;
	ToyScanStats st; int uni[TS_MAX_TOYS * 2]; unsigned nu;
	toyscan_reset();
	if (!exePath || !toyzDir || strlen(toyzDir) + 8 >= MAX_PATH) return refuse(why, cap, "no exe path or toy folder given");
	if (!read_all(exePath, 64u << 20, &exe, &exeSize)) return refuse(why, cap, "cannot read the game's exe (%s), error %lu", exePath, GetLastError());
	if (!toyscan_engine(exe, exeSize, err, sizeof(err), log)) { free(exe); return refuse(why, cap, "the engine's constructors cannot be read: %s", err); }
	free(exe);
	_snprintf(pat, sizeof(pat) - 1, "%s\\*.toy", toyzDir); pat[sizeof(pat) - 1] = 0;
	h = FindFirstFileA(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) {
		DWORD e = GetLastError();
		if (e != ERROR_FILE_NOT_FOUND) return refuse(why, cap, "cannot read the toy folder %s, error %lu", toyzDir, e);
	} else {
		do {
			unsigned char *img; unsigned sz;
			if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
			if (strlen(toyzDir) + 1 + strlen(fd.cFileName) >= sizeof(full)) { toyscan_add_unreadable(fd.cFileName, log); continue; }
			_snprintf(full, sizeof(full) - 1, "%s\\%s", toyzDir, fd.cFileName); full[sizeof(full) - 1] = 0;
			if (!read_all(full, 32u << 20, &img, &sz)) { toyscan_add_unreadable(fd.cFileName, log); continue; }
			toyscan_add_toy(fd.cFileName, img, sz, log);
			free(img);
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	toyscan_stats(&st);
	nu = toyscan_concepts(uni, sizeof(uni) / sizeof(uni[0]));
	if (log) {
		char list[400];
		list_str(list, sizeof(list), uni, nu < 60 ? nu : 60);
		log("toyscan: %u engine carriers; %u toy files: %u read, %u unreadable, %u not PE, %u damaged; %u carry a concept, %u set one at run time, %u import by ordinal; %u distinct concepts: %s",
		    st.engineCtors, st.toys, st.ok, st.unreadable, st.notPe, st.badPe, st.carriers, st.opaqueToys, st.ordinalToys, st.distinct, list);
	}
	return true;
}
