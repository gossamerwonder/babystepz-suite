#pragma once

#define VA_HO_vt_Plan            0x006CE2D4u
#define HO_PLAN_SLOTS            4u
#define HO_PLAN_SLOT_EXECUTE     1u
#define VA_HO_PlanExecute        0x00568FF6u
#define VA_HO_vt_State           0x006CDCF4u
#define HO_STATE_SLOTS           3u
#define HO_STATE_SLOT_EXECUTE    1u
#define VA_HO_StateExecute       0x0055DDC7u

#define HO_STEP_WALK             0
#define HO_STEP_PUTDOWN          8
#define HO_STEP_AFTER            10
#define HO_OFF_LOCO_NEAR         0x4608u
#define HO_STOCK_NEAR            200
#define HO_OFF_PLAN_SPRITE1      0x14u
#define HO_OFF_PLAN_SPRITE2      0x24u
#define HO_STEP_NEXT             12

#define HO_SLOT_Reach            518u
#define HO_SLOT_Drop             498u
#define HO_SLOT_Detach           298u
#define HO_SLOT_Attach           295u
#define HO_SLOT_MapFromUBall     85u
#define HO_SLOT_GetBallPoint     91u
#define HO_SLOT_ResetStack       38u
#define HO_SLOT_PushScript       570u
#define HO_SLOT_Torso            83u
#define HO_SLOT_Comforting       628u
#define HO_SLOT_CryAbout         378u
#define HO_SLOT_GotCry           379u
#define HO_SLOT_Wants            387u
#define HO_SLOT_GotWant          388u
#define HO_SLOT_GetDrawRect      14u
#define HO_SLOT_GetGrabbing      163u
#define HO_SLOT_GetAdj           142u
#define HO_SLOT_Concept          144u
#define HO_SLOT_GM_UpdatePlan    20u
#define HO_SLOT_GM_PlanSuccess   21u
#define HO_SLOT_GM_PlanFail      22u
#define HO_SLOT_GM_GoToStep      26u

#define HO_STATE_REACH           0x28u
#define HO_OFF_TARGET            0x540Cu
#define HO_OFF_SCRIPT            0x5420u
#define HO_OFF_TAKEFRAME         0x7624u
#define HO_OFF_PULLSCRIPT        0x7628u
#define HO_OFF_HOLDCOUNT         0x761Cu
#define HO_OFF_AIM               0x7568u
#define HO_OFF_FRAME             0x36C4u
#define HO_OFF_TORSORATE         0x33C8u
#define HO_OFF_TORSOLINK         0x3AA4u
#define HO_OFF_CRYSTAGE          0x5490u
#define HO_OFF_FUDGERS           0x1D0u
#define HO_FUDGER_SIZE           0xB8u
#define HO_FUDGE_A               9
#define HO_FUDGE_B               10
#define VA_HO_SetAimTarget       0x004AE505u
#define HO_SCRIPT_CRAWL          0x16E
#define HO_TORSO_RATE            0x190
#define HO_UB_HAND               7
#define HO_UB_HOLD               0x14
#define HO_RESET_TYPE            2
#define HO_RESET_ARG             5
#define HO_DETACH_WHICH          (-1)
#define HO_DETACH_HOW            0x29A

#define HO_GOAL_PLAY             23
#define HO_GOAL_BOOK             21
#define HO_KIND_BOOK             6
#define HO_ADJ_KIND              2
#define HO_PLAY_PRIORITY         98

#define HO_BODIES(X) \
	X("BabyPlanBringSpriteToSprite::Execute (the code; its step tables follow it)", 0x00568FF6u, 1653u, 0xD062145Au) \
	X("BabyStateReachOutForCursorHeldSprite::Execute", 0x0055DDC7u, 5385u, 0xBC6A95CDu) \
	X("BabySprite::ReachOutForCursorHeldSprite1", 0x0052CF9Cu, 220u, 0x3C04EE08u) \
	X("GoalManager::SetupGoToStep", 0x005AE165u, 124u, 0x7A22ADCFu) \
	X("CharacterSprite::AttachSprite", 0x005D7CEAu, 1066u, 0x9ADC68ECu) \
	X("CharacterSprite::DetachSprites", 0x005D8114u, 1324u, 0xC6A44D93u) \
	X("GoalManager::MoveToPhase", 0x005AE12Au, 59u, 0xF476CFE4u)
