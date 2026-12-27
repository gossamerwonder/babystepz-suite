#pragma once

#define IPL_SLOT_PLAYSCRIPT      517u
#define IPL_SLOT_HEADTRACK       79u
#define IPL_OFF_HEADRATE         0x33C8u
#define IPL_SLOT_SOUND           225u
#define IPL_SOUND_USED           1
#define IPL_STATE_SCRIPT         0x1Fu

#define VA_IPL_StateCopy         0x00480B56u
#define VA_IPL_StateDtor         0x004808F6u
#define VA_IPL_Coords            0x00487475u
#define IPL_STATE_SIZE           0x160u
#define IPL_OFF_STATE            0x387Cu
#define IPL_OFF_BS_FRAME         0u
#define IPL_OFF_BS_HEADING       0x40u
#define IPL_OFF_BS_BOUNDS        0x128u
#define IPL_OFF_FR_BALLS         0x67Cu
#define IPL_BALL_STRIDE          10u
#define IPL_PALM_LEFT            90
#define IPL_PALM_RIGHT           91

#define IPL_OFF_FUDGER0          0x1D0u
#define VA_IPL_SetAimTarget      0x004AE505u
#define VA_IPL_SetAimRate        0x004AE5F2u

#define IPL_SCRIPT_SIT           0x2
#define IPL_SCRIPT_PICK          0x29F
#define IPL_SCRIPT_HOLD          0x28A
#define IPL_SCRIPT_BACK          0x2A6

#define IPL_DOWN_FIRST           0x1595
#define IPL_DOWN_LAST            0x159D
#define IPL_UP_FIRST             0x159E
#define IPL_UP_LAST              0x15A5
#define IPL_SHAKE_A_FIRST        0xBFF
#define IPL_SHAKE_A_LAST         0xC0C
#define IPL_SHAKE_A_USED         0xC07
#define IPL_SHAKE_B_FIRST        0xC0D
#define IPL_SHAKE_B_LAST         0xC1A
#define IPL_SHAKE_B_USED         0xC13
#define IPL_PASS_FIRST           0xC13
#define IPL_PASS_LAST            0xC15
#define IPL_LOWER_FIRST          0xC1B
#define IPL_LOWER_LAST           0xC22
#define IPL_LOOK_FIRST           0xC23
#define IPL_LOOK_LAST            0xC32
#define IPL_MOUTH_FIRST          0xB97
#define IPL_MOUTH_LAST           0xBA1
#define IPL_RAISE_FIRST          0xBF9
#define IPL_RAISE_LAST           0xBFE

#define IPL_BODIES(X) \
	X("BabySprite::PlayScript3", 0x0052CDF1u, 427u, 0x8D4C57EBu) \
	X("BabyStateMetascript::Execute (to its first ret)", 0x005396D3u, 1238u, 0x31843141u) \
	X("ScriptSprite::SetHeadTracking", 0x004DAE26u, 624u, 0xC59DB32Fu) \
	X("AlpoSprite::SetUsed", 0x00642F7Bu, 608u, 0x9149AD5Cu) \
	X("XBallz::GetBallOffset", 0x004857C4u, 115u, 0xDEE2F21Bu) \
	X("XBallz::GetCartesianCoordinates", 0x00487475u, 5492u, 0x79F748C4u) \
	X("BallState's copy constructor", 0x00480B56u, 259u, 0x40BD6F65u) \
	X("BallState's assignment", 0x00480962u, 500u, 0x3C5F2096u) \
	X("BallState's destructor", 0x004808F6u, 108u, 0x7412BBBDu) \
	X("Fudger::SetAimTarget", 0x004AE505u, 100u, 0xE136B80Eu) \
	X("Fudger::SetAimRate", 0x004AE5F2u, 82u, 0x2437F0B6u)
