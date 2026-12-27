#include "petzacheck.h"
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

static const char V_SIZE[] = "PVBABYZ-filesize", V_DATE[] = "PVBABYZ-filedate";

static PcResult fail(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return PC_FAILED;
}

static double delphi_date(WORD dosDate, WORD dosTime)
{
	int d = dosDate & 31, m = (dosDate >> 5) & 15, y = 1980 + (dosDate >> 9), a, days;
	a = (14 - m) / 12; y = y + 4800 - a; m = m + 12 * a - 3;
	days = d + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
	return (double)(days - 2415019) + (((dosTime >> 11) * 60 + ((dosTime >> 5) & 63)) * 60 + (dosTime & 31) * 2) / 86400.0;
}

bool pc_file_id(const char *path, DWORD *size, double *date)
{
	WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(path, &fd); FILETIME lft; WORD dd, dt;
	if (h == INVALID_HANDLE_VALUE) return false;
	FindClose(h);
	if (!FileTimeToLocalFileTime(&fd.ftLastWriteTime, &lft) || !FileTimeToDosDateTime(&lft, &dd, &dt)) return false;
	*size = fd.nFileSizeLow; *date = delphi_date(dd, dt);
	return true;
}

bool pc_md5(const void *data, unsigned n, unsigned char out[16])
{
	HCRYPTPROV p = 0; HCRYPTHASH h = 0; DWORD len = 16; bool ok = false;
	if (!CryptAcquireContextA(&p, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) return false;
	if (CryptCreateHash(p, CALG_MD5, 0, 0, &h)) {
		ok = CryptHashData(h, (const BYTE *)data, n, 0) && CryptGetHashParam(h, HP_HASHVAL, out, &len, 0) && len == 16;
		CryptDestroyHash(h);
	}
	CryptReleaseContext(p, 0);
	return ok;
}

bool pc_find_text(const unsigned char *f, unsigned n, unsigned *off, unsigned *len)
{
	unsigned pe, cnt, opt, i, s;
	if (n < 0x40 || f[0] != 'M' || f[1] != 'Z') return false;
	memcpy(&pe, f + 0x3C, 4);
	if (pe > n || n - pe < 24 || memcmp(f + pe, "PE\0\0", 4) != 0) return false;
	cnt = f[pe + 6] | (f[pe + 7] << 8); opt = f[pe + 20] | (f[pe + 21] << 8);
	s = pe + 24 + opt;
	for (i = 0; i < cnt; i++, s += 40) {
		if (s > n || n - s < 40) return false;
		if (memcmp(f + s, ".text\0\0\0", 8) == 0) {
			memcpy(len, f + s + 16, 4); memcpy(off, f + s + 20, 4);
			return *off <= n && *len <= n - *off;
		}
	}
	return false;
}

static unsigned char *read_file(const char *path, unsigned *n)
{
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	unsigned char *b = NULL; DWORD size, got = 0;
	if (h == INVALID_HANDLE_VALUE) return NULL;
	size = GetFileSize(h, NULL);
	if (size != INVALID_FILE_SIZE && size > 0 && size < 64u * 1024 * 1024 && (b = (unsigned char *)malloc(size)) != NULL) {
		if (!ReadFile(h, b, size, &got, NULL) || got != size) { free(b); b = NULL; }
	}
	CloseHandle(h);
	*n = size;
	return b;
}

static bool petza_installed(const char *toyDir)
{
	char pat[MAX_PATH + 16]; WIN32_FIND_DATAA fd; HANDLE h;
	_snprintf(pat, sizeof(pat) - 1, "%s\\PetzA*.toy", toyDir); pat[sizeof(pat) - 1] = 0;
	h = FindFirstFileA(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) return false;
	FindClose(h);
	return true;
}

static bool already_noted(const PcEnv &e, DWORD size, double date)
{
	HKEY k; DWORD t, n, sz = 0; double d = 0; bool ok;
	if (RegOpenKeyExA(e.root, e.key, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
	n = sizeof(sz); ok = RegQueryValueExA(k, V_SIZE, NULL, &t, (BYTE *)&sz, &n) == ERROR_SUCCESS && t == REG_DWORD && n == 4 && sz == size;
	n = sizeof(d);  ok = ok && RegQueryValueExA(k, V_DATE, NULL, &t, (BYTE *)&d, &n) == ERROR_SUCCESS && t == REG_BINARY && n == 8 && fabs(d - date) < 10.0 / 86400.0;
	RegCloseKey(k);
	return ok;
}

static LONG note(const PcEnv &e, DWORD size, double date)
{
	HKEY k; LONG r = RegCreateKeyExA(e.root, e.key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL);
	if (r != ERROR_SUCCESS) return r;
	r = RegSetValueExA(k, V_SIZE, 0, REG_DWORD, (const BYTE *)&size, 4);
	if (r == ERROR_SUCCESS) r = RegSetValueExA(k, V_DATE, 0, REG_BINARY, (const BYTE *)&date, 8);
	RegCloseKey(k);
	return r;
}

PcResult petzacheck_run(const PcEnv &e, char *why, unsigned cap)
{
	DWORD size = 0; double date = 0; unsigned char *f, m[16]; unsigned n = 0, off = 0, len = 0; int i; LONG r; bool stockCode, known = false, hashed;
	if (why && cap) why[0] = 0;
	if (e.mode <= 0) return PC_OFF;
	if (!petza_installed(e.toyDir)) return PC_NO_PETZA;
	if (!pc_file_id(e.exe, &size, &date)) return fail(why, cap, "the exe's size and date could not be read (%lu)", GetLastError());
	if (already_noted(e, size, date)) return PC_KNOWN;
	f = read_file(e.exe, &n);
	if (!f) return fail(why, cap, "the exe could not be read (%lu)", GetLastError());
	hashed = pc_md5(f, n, m);
	for (i = 0; hashed && i < e.nKnown; i++) if (memcmp(m, e.known[i], 16) == 0) known = true;
	if (known) { free(f); return PC_STOCK; }
	stockCode = hashed && pc_find_text(f, n, &off, &len) && len == e.textSize && pc_md5(f + off, len, m) && memcmp(m, e.textMd5, 16) == 0;
	free(f);
	if (!hashed) return fail(why, cap, "Windows would not compute an MD5 (%lu)", GetLastError());
	if (!stockCode && e.mode < 2) return PC_CODE_EDITED;
	r = note(e, size, date);
	if (r != ERROR_SUCCESS) return fail(why, cap, "PetzA's registry key could not be written (%ld)", r);
	if (!already_noted(e, size, date)) return fail(why, cap, "the two values do not read back as written");
	if (e.log) e.log("petza check: this Babyz.exe (%lu bytes) is not one PetzA knows, and %s: noted for PetzA as its own Ignore button does, so it starts without its \"invalid version\" window", size,
	                 stockCode ? "its code is the stock game's, byte for byte" : "its CODE is not the stock game's (petza_exe_check_bypass=2 notes it all the same: PetzA's patches may land in the wrong place)");
	return PC_NOTED;
}
