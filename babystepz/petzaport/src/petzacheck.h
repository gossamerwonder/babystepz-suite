#pragma once
#define NOMINMAX
#include <windows.h>

enum PcResult {
	PC_OFF = 0,
	PC_NO_PETZA,
	PC_KNOWN,
	PC_STOCK,
	PC_NOTED,
	PC_CODE_EDITED,
	PC_FAILED
};

struct PcEnv {
	int         mode;
	const char *exe;
	const char *toyDir;
	HKEY        root; const char *key;
	const unsigned char *textMd5; unsigned textSize;
	const unsigned char (*known)[16]; int nKnown;
	void      (*log)(const char *fmt, ...);
};

PcResult petzacheck_run(const PcEnv &e, char *why, unsigned cap);

bool   pc_file_id(const char *path, DWORD *size, double *date);
bool   pc_md5(const void *data, unsigned n, unsigned char out[16]);
bool   pc_find_text(const unsigned char *file, unsigned n, unsigned *off, unsigned *len);
