#pragma once

#define VA_SP_PlanExecute        0x005762D3u
#define SP_OFF_PLAN_STEP         0x38u
#define SP_OFF_PLAN_SPRITE       0x14u
#define SP_OFF_PLAN_RUNS         0x40u
#define SP_RUNS_ASK              5
#define SP_MOUTH_PX              20
#define SP_OFF_POSE              0x36C4u
#define SP_POSE_NEED             0x18
#define SP_SLOT_WALK             507u
#define SP_SLOT_HELD             270u
#define SP_SLOT_REACHED          429u
#define SP_SLOT_MOUTH            258u
static const unsigned char SP_STEPS_WITH_CODE[] = { 0, 4, 5, 6, 8, 12, 36, 38 };

#define VA_SP_Switch 0x00576404u
static const unsigned char EXPECT_SP_Switch[6] = { 0x8B, 0x45, 0x0C, 0x8B, 0x48, 0x38 };
#define VA_SP_Sprite 0x00576491u
static const unsigned char EXPECT_SP_Sprite[6] = { 0x8B, 0x45, 0x0C, 0x8B, 0x48, 0x14 };
#define VA_SP_Runs 0x00576557u
static const unsigned char EXPECT_SP_Runs[7] = { 0x8B, 0x45, 0x0C, 0x83, 0x78, 0x40, 0x05 };
#define VA_SP_Wait 0x005765FEu
static const unsigned char EXPECT_SP_Wait[31] = { 0x83, 0xF8, 0x14, 0x0F, 0x8D, 0xBF, 0x00, 0x00, 0x00, 0x8B, 0x45, 0xE8, 0x8B, 0x88, 0xC4, 0x36, 0x00, 0x00, 0x89, 0x4D, 0xB8, 0x83, 0x7D, 0xB8, 0x18, 0x0F, 0x85, 0xA9, 0x00, 0x00, 0x00 };
