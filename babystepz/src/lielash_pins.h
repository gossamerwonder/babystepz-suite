#pragma once

#define VA_Lash_CalcEyeDir           0x0048E2A7u
#define VA_Lash_DrawEyeball          0x0048E3BAu
#define VA_Lash_DrawEyelashes        0x0048FA56u
#define VA_Lash_XFillCircleEx        0x004A5B8Bu
static const unsigned char EXPECT_Lash_CalcEyeDir[24] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x44, 0x89, 0x4D, 0xBC, 0x8B, 0x45, 0x08, 0x8B, 0x08, 0x89, 0x4D, 0xE8, 0x8B, 0x50, 0x04, 0x89, 0x55, 0xEC, 0x8B };

#define LASH_SITES                   9
#define LASH_CLEAR                   6
#define LASH_SITE_EYE                0
#define VA_Lash_Site_eye             0x0048DA96u
static const unsigned char EXPECT_Lash_Site_eye[5] = { 0xE8, 0x1F, 0x09, 0x00, 0x00 };
static const unsigned char EXPECT_Lash_Clear_eye[6] = { 0x8B, 0x8D, 0x74, 0xF0, 0xFF, 0xFF };
#define LASH_SITE_DOWN               1
#define VA_Lash_Site_down            0x0048E8D4u
static const unsigned char EXPECT_Lash_Site_down[5] = { 0xE8, 0xCE, 0xF9, 0xFF, 0xFF };
static const unsigned char EXPECT_Lash_Clear_down[6] = { 0x8B, 0x8D, 0x58, 0xFD, 0xFF, 0xFF };
#define LASH_SITE_RIGHT              2
#define VA_Lash_Site_right           0x0048E911u
static const unsigned char EXPECT_Lash_Site_right[5] = { 0xE8, 0x91, 0xF9, 0xFF, 0xFF };
static const unsigned char EXPECT_Lash_Clear_right[6] = { 0x8B, 0x8D, 0x58, 0xFD, 0xFF, 0xFF };
#define LASH_SITE_LOWER              3
#define VA_Lash_Site_lower           0x0048F5AEu
static const unsigned char EXPECT_Lash_Site_lower[5] = { 0xE8, 0xD8, 0x65, 0x01, 0x00 };
static const unsigned char EXPECT_Lash_Clear_lower[6] = { 0x55, 0xC0, 0x52, 0x8B, 0x4D, 0x08 };
#define LASH_SITE_SIDE               4
#define VA_Lash_Site_side            0x0048FA49u
static const unsigned char EXPECT_Lash_Site_side[5] = { 0xE8, 0x3D, 0x61, 0x01, 0x00 };
static const unsigned char EXPECT_Lash_Clear_side[6] = { 0x45, 0xC0, 0x50, 0x8B, 0x4D, 0x08 };
#define LASH_SITE_LASH0              5
#define VA_Lash_Site_lash0           0x0048DD4Du
static const unsigned char EXPECT_Lash_Site_lash0[5] = { 0xE8, 0x04, 0x1D, 0x00, 0x00 };
static const unsigned char EXPECT_Lash_Clear_lash0[6] = { 0x8B, 0x8D, 0x74, 0xF0, 0xFF, 0xFF };
#define LASH_SITE_LASH1              6
#define VA_Lash_Site_lash1           0x0048DDFAu
static const unsigned char EXPECT_Lash_Site_lash1[5] = { 0xE8, 0x57, 0x1C, 0x00, 0x00 };
static const unsigned char EXPECT_Lash_Clear_lash1[6] = { 0x8B, 0x8D, 0x74, 0xF0, 0xFF, 0xFF };
#define LASH_SITE_LASH2              7
#define VA_Lash_Site_lash2           0x0048DE6Eu
static const unsigned char EXPECT_Lash_Site_lash2[5] = { 0xE8, 0xE3, 0x1B, 0x00, 0x00 };
static const unsigned char EXPECT_Lash_Clear_lash2[6] = { 0x8B, 0x8D, 0x74, 0xF0, 0xFF, 0xFF };
#define LASH_SITE_LASH3              8
#define VA_Lash_Site_lash3           0x0048DEDCu
static const unsigned char EXPECT_Lash_Site_lash3[5] = { 0xE8, 0x75, 0x1B, 0x00, 0x00 };
static const unsigned char EXPECT_Lash_Clear_lash3[6] = { 0x8B, 0x8D, 0x74, 0xF0, 0xFF, 0xFF };

#define OFF_Lash_Linez               0x184u
#define OFF_Lash_EyeR                0xAC4u
#define OFF_Lash_EyeL                0xAC0u
#define OFF_Lash_Records             0x67Cu
#define LASH_RECORD                  10
#define LASH_REC_ROLL                7
#define LASH_REC_YAW                 8
#define OFF_Lash_Frame               0x0u
#define OFF_Lash_Heading             0x40u
#define OFF_Lash_HeadYaw             0x54u
#define LASH_STATE_COPY              0x100u
#define OFF_Lash_BlockAngle          0x34u
#define OFF_Lash_LidFromBlock        (-0x74)

static const int LASH_RUNS[9][2] = {
	{ 69, 420 },
	{ 2289, 2293 },
	{ 2301, 2317 },
	{ 2333, 2338 },
	{ 2441, 2451 },
	{ 2455, 2473 },
	{ 5280, 5296 },
	{ 6871, 6892 },
	{ 7404, 7443 },
};
