#pragma once
#define VA_CS_Load           0x00661A59u
#define VA_CS_Kill           0x006624E3u
#define CS_PAGE              0x4794u
#define CS_RECS              0x47D4u
#define CS_STRIDE            0x538u
#define CS_PICS              0x47C8u
#define CS_FRESH             0x47ECu
#define CS_WAITS             0x47E0u
#define CS_CLOTHING_FROM     15000
#define CS_REC_PATH          0x202u
#define CS_REC_PATH_LEN      0x104u
#define VA_CS_Downloads      0x007C71C8u
#define VA_CS_FullPath       0x004CC1ABu
#define CS_RECT              0x4564u
#define CS_SLOT_DIRTY_RECT   21
#define CS_SLOT_DIRTY        22
static const unsigned char EXPECT_CS_Load[5] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF };
static const unsigned char EXPECT_CS_Kill[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x3C };
