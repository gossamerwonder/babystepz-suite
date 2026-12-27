#pragma once

#define VA_XBallz_HandleOutlineDraw   0x0048C1DBu
#define NAME_XBallz_HandleOutlineDraw "?HandleOutlineDraw@XBallz@@QAEPAVXDrawPort@@PBVBallState@@PAVXSprite@@W4EStackDraw@@ABU?$XTRect@HJ@@PAV2@@Z"
#define VA_XBallz_DisplayBallzFrame   0x0048C419u
#define NAME_XBallz_DisplayBallzFrame "?DisplayBallzFrame@XBallz@@QAEXPAVXDrawPort@@PBU?$XTRect@HJ@@PAVBallState@@@Z"

#define VA_XDrawPort_XFillRectColor   0x0047AC6Fu
#define NAME_XDrawPort_XFillRectColor "?XFillRect@XDrawPort@@QAEXPBU?$XTRect@HJ@@K@Z"
#define VA_XDrawPort_GetBits   0x00417330u
#define NAME_XDrawPort_GetBits "?GetBits@XDrawPort@@UAEPAEXZ"
#define VA_XDrawPort_GetRowBytes   0x00411C40u
#define NAME_XDrawPort_GetRowBytes "?GetRowBytes@XDrawPort@@UBEHXZ"
#define VA_XDrawPort_GetDepth   0x004120A0u
#define NAME_XDrawPort_GetDepth "?GetDepth@XDrawPort@@QBEHXZ"
#define VA_XDrawPort_GetOrigin   0x00415750u
#define NAME_XDrawPort_GetOrigin "?GetOrigin@XDrawPort@@UBE?AU?$XTPoint@H@@XZ"
#define VA_XDrawPort_GetBounds   0x00416820u
#define NAME_XDrawPort_GetBounds "?GetBounds@XDrawPort@@UBE?AU?$XTRect@HJ@@XZ"
#define VA_XDrawPort_IsTopDown   0x004168E0u
#define NAME_XDrawPort_IsTopDown "?IsTopDown@XDrawPort@@SA_NXZ"
#define VA_XDrawPort_theirScreenDrawPort   0x007BF208u
#define NAME_XDrawPort_theirScreenDrawPort "?theirScreenDrawPort@XDrawPort@@2PAV1@A"

#define DP_VSLOT_DrawStacked 32

struct DrawProbeSiteDef { unsigned va; int kind; unsigned char stock[5]; };
#define DP_NSITES 7
static const DrawProbeSiteDef DP_SITES[DP_NSITES] = {
	{ 0x0048D2AFu, 1, { 0xE8, 0x27, 0xEF, 0xFF, 0xFF } },
	{ 0x0048D32Cu, 1, { 0xE8, 0xAA, 0xEE, 0xFF, 0xFF } },
	{ 0x0048D4F9u, 1, { 0xE8, 0xDD, 0xEC, 0xFF, 0xFF } },
	{ 0x0048DBECu, 1, { 0xE8, 0xEA, 0xE5, 0xFF, 0xFF } },
	{ 0x0048DC32u, 1, { 0xE8, 0xA4, 0xE5, 0xFF, 0xFF } },
	{ 0x0048DF87u, 3, { 0xE8, 0x4F, 0xE2, 0xFF, 0xFF } },
	{ 0x004DC035u, 2, { 0xE8, 0xDF, 0x03, 0xFB, 0xFF } },
};
