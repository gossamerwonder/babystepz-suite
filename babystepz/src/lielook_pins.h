#pragma once

#define LOOK_SLOT_UPDATEFUDGERS      102u
#define VA_Look_UpdateFudgers        0x004E5B6Bu
static const unsigned char EXPECT_Look_UpdateFudgers[27] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xEC, 0x01, 0x00, 0x00, 0x89, 0x8D, 0x84, 0xFE, 0xFF, 0xFF, 0x8B, 0x85, 0x84, 0xFE, 0xFF, 0xFF, 0x8B, 0x88, 0xBC, 0x38, 0x00, 0x00 };
#define VA_Look_PopScriptCall        0x004E4DFCu
static const unsigned char EXPECT_Look_PopScriptCall[6] = { 0xFF, 0x92, 0x98, 0x01, 0x00, 0x00 };
#define VA_Look_DropAim              0x0053CA1Cu
static const unsigned char EXPECT_Look_DropAim[10] = { 0x8B, 0x55, 0xE4, 0x8B, 0x82, 0x14, 0x76, 0x00, 0x00, 0x50 };
#define VA_Look_CarryAim             0x00567D36u
static const unsigned char EXPECT_Look_CarryAim[10] = { 0x8B, 0x45, 0xEC, 0x8B, 0x88, 0x20, 0x76, 0x00, 0x00, 0x51 };
#define LOOK_LAND_SIT                0x14
#define LOOK_LAND_LIE                0x1AF
#define VA_Look_Land                 0x0053C39Bu
static const unsigned char EXPECT_Look_Land[16] = { 0x6A, 0x14, 0x8B, 0x45, 0xE4, 0x8B, 0x10, 0x8B, 0x4D, 0xE4, 0xFF, 0x92, 0xE8, 0x08, 0x00, 0x00 };
#define VA_Look_LandFall             0x0053C9F7u
static const unsigned char EXPECT_Look_LandFall[16] = { 0x6A, 0x14, 0x8B, 0x4D, 0xE4, 0x8B, 0x11, 0x8B, 0x4D, 0xE4, 0xFF, 0x92, 0xE8, 0x08, 0x00, 0x00 };

#define OFF_Look_Frame               0x387Cu
#define OFF_Look_Heading             0x38BCu
#define OFF_Look_Yaw                 0x38D0u
#define OFF_Look_Tilt                0x38D4u
#define OFF_Look_HeadOff             0x33F4u
#define OFF_Look_DropHeading         0x7614u
#define OFF_Look_CarryHeading        0x7620u
#define OFF_Look_NoAim               0x204u
#define LOOK_AIMING                  2
#define OFF_Look_YawAim              0x408u
#define OFF_Look_YawMode             0x400u
#define OFF_Look_YawLow              0x40Cu
#define OFF_Look_YawHigh             0x410u
#define OFF_Look_TiltAim             0x4C0u
#define OFF_Look_TiltMode            0x4B8u
#define OFF_Look_TiltLow             0x4C4u
#define OFF_Look_TiltHigh            0x4C8u

#define LOOK_TUMMY_UP                0
#define LOOK_TUMMY_DOWN              1
#define LOOK_BACK_UP                 2
#define LOOK_BACK_DOWN               3
#define LOOK_ROLL_BACK               4
#define LOOK_ROLL_TUMMY              5
#define LOOK_LAY                     6
#define LOOK_KINDS                   7
#define LOOK_FACES                   4
static const int LOOK_RUNS[18][3] = {
	{ 69, 85, LOOK_BACK_UP },
	{ 86, 102, LOOK_BACK_UP },
	{ 103, 139, LOOK_BACK_UP },
	{ 140, 174, LOOK_BACK_UP },
	{ 186, 209, LOOK_BACK_DOWN },
	{ 237, 263, LOOK_ROLL_TUMMY },
	{ 264, 282, LOOK_BACK_UP },
	{ 316, 331, LOOK_BACK_DOWN },
	{ 356, 376, LOOK_BACK_DOWN },
	{ 2301, 2317, LOOK_LAY },
	{ 6822, 6844, LOOK_TUMMY_UP },
	{ 6845, 6870, LOOK_TUMMY_UP },
	{ 6871, 6892, LOOK_ROLL_BACK },
	{ 7012, 7039, LOOK_TUMMY_DOWN },
	{ 7046, 7063, LOOK_TUMMY_UP },
	{ 7098, 7112, LOOK_TUMMY_DOWN },
	{ 7113, 7138, LOOK_TUMMY_UP },
	{ 7139, 7160, LOOK_TUMMY_DOWN },
};
static const int LOOK_FACE[LOOK_FACES] = { 0, -62, 15, -46 };
static const int LOOK_PITCH[LOOK_FACES] = { -14, -30, 53, 41 };
static const int LOOK_PLAY_RUNS[3][3] = {
	{ 6822, 6870, 0 },
	{ 7040, 7063, 49 },
	{ 7162, 7191, 73 },
};
static const signed char LOOK_PLAY_FACE[103][2] = {
	{ 0, -10 }, { 1, -11 }, { 2, -12 }, { 2, -12 }, { 6, -13 }, { 9, -15 }, { 11, -15 }, { 12, -13 }, { 11, -6 }, { 7, 2 }, { 5, 7 }, { 1, 5 },
	{ -2, -2 }, { -7, -10 }, { -12, -14 }, { -14, -16 }, { -9, -11 }, { -3, -4 }, { 1, -2 }, { 3, -6 }, { 3, -11 }, { 2, -16 }, { 0, -10 }, { 0, -10 },
	{ 2, -14 }, { 7, -18 }, { 9, -19 }, { 7, -13 }, { 5, -4 }, { -1, -1 }, { -9, -12 }, { -13, -19 }, { -8, -16 }, { -2, -11 }, { 1, -4 }, { 5, -3 },
	{ 12, -7 }, { 17, -13 }, { 18, -15 }, { 17, -10 }, { 13, -4 }, { 10, 1 }, { 6, 1 }, { 3, -1 }, { 2, -11 }, { 3, -22 }, { 3, -22 }, { 2, -17 },
	{ 0, -10 },
	{ 0, -10 }, { 8, -5 }, { 15, 0 }, { 16, 6 }, { 14, 11 }, { 10, 14 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -9 },
	{ 0, -9 }, { 0, -9 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 }, { 0, -10 },
	{ 18, 8 }, { 24, 0 }, { 27, -7 }, { 24, -8 }, { 18, -5 }, { 10, -2 }, { 1, -7 }, { -4, -12 }, { -4, -12 }, { 0, -5 }, { 4, 4 }, { 10, 14 },
	{ 10, 14 }, { 8, 5 }, { 3, -2 }, { 0, -8 }, { 3, -11 }, { 10, -11 }, { 15, -6 }, { 13, 3 }, { 10, 14 }, { 10, 14 }, { 9, 5 }, { 7, -5 },
	{ 5, -11 }, { 3, -14 }, { 2, -14 }, { 1, -13 }, { 0, -10 }, { 0, -10 },
};
