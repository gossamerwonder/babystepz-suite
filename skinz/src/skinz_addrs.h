#pragma once

#define BZ_PREFERRED_BASE 0x00400000u
extern unsigned char *g_bzBase;
#define BZ(va) ((void *)(g_bzBase + ((unsigned)(va) - BZ_PREFERRED_BASE)))

#define BABYZ_DLL_VERSION   0x11000000

#define VA_g_ShlGlobals     0x007C4858
#define OFF_Shl_hwnd        0x7F0
#define VA_theirScreenDC    0x007BE8C0
