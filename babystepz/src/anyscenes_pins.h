#pragma once
#define VA_Any_GetArea     0x005F4918u
#define VA_Any_Oberon      0x007C7410u
#define VA_Any_GoingTo     0x007C7430u
#define VA_Any_Missing     0x005F48B9u
#define VA_Any_RoomInit    0x00689414u
#define ANY_INIT_SLOT      50u
#define ANY_GETAREA_NAME   "?GetArea@Oberon@@QBEPAVArea@@PBD@Z"
static const unsigned char EXPECT_Any_Missing[2] = { 0x75, 0x54 };
static const unsigned char EXPECT_Any_RoomInit[6] = { 0xFF, 0x92, 0xC8, 0x00, 0x00, 0x00 };
struct AnyCall { unsigned va; bool stay; const char *what; };
static const AnyCall ANY_CALLS[9] = {
	{ 0x0050ECEDu, false, "SetInitArea of PetzApp" },
	{ 0x005F2152u, false, "InitOberon of Oberon, the room the player was in" },
	{ 0x00650200u, false, "RunAdoptCertificate of Sprite_Adpt" },
	{ 0x006917E1u, false, "EndScreenSaver of Area_ScreenSaver" },
	{ 0x0050C4CAu, true,  "DoWM_COMMAND of PetzApp, Clothes Closet" },
	{ 0x0050C588u, true,  "DoWM_COMMAND of PetzApp, Back Yard" },
	{ 0x0050C646u, true,  "DoWM_COMMAND of PetzApp, Kitchen" },
	{ 0x0050C704u, true,  "DoWM_COMMAND of PetzApp, Family Room" },
	{ 0x0066F938u, true,  "RunClicks of Sprite_House_Nav, the room of the button" },
};
