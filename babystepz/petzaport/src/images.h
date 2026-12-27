#pragma once
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>

struct PiImage { int w = 0, h = 0; std::vector<DWORD> px; bool empty() const { return w <= 0 || h <= 0; } };

bool pi_load_file(const wchar_t *path, PiImage &out);
bool pi_load_memory(const void *data, size_t n, PiImage &out);
void pi_trim(PiImage &im, int w, int h);
std::string pi_bmp(const PiImage &im);
std::string pi_base64(const std::string &s);
std::string pi_unbase64(const std::string &s);

enum PiFormat { PI_BMP = 0, PI_GIF = 1, PI_PNG = 2 };
bool pi_write_dib(const wchar_t *path, const void *dib, PiFormat f, int clear, char *why, unsigned cap);

void pi_stop(void);
