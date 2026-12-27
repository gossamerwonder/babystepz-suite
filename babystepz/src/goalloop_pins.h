#pragma once
#define VA_Goalloop_GetGrabable            0x0040FE40u
static const unsigned char EXPECT_Goalloop_GetGrabable[20] = { 0x55, 0x8B, 0xEC, 0x51, 0x89, 0x4D, 0xFC, 0x8B, 0x45, 0xFC, 0x8A, 0x80, 0xDD, 0x3D, 0x00, 0x00, 0x8B, 0xE5, 0x5D, 0xC3 };
#define OFF_Goalloop_Grabable             0x3DDDu
#define GOALLOOP_SLOT_GETGRABABLE         165u
#define VA_Goalloop_VtGetGrabable          0x006DAD20u
#define REF_Goalloop_VtGetGrabable         VA_Goalloop_GetGrabable
