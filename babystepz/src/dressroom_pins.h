#pragma once
#define VA_Dress_GetArea     0x005F4918u
#define VA_Dress_Oberon      0x007C7410u
#define DRESS_OFF_HERE       0x10u
#define DRESS_OFF_NAME       0x34Eu
#define DRESS_ROOM_NAME      "Clothes Closet"
#define DRESS_CLASS          ".?AVArea_ClothesCloset@@"
#define DRESS_RTTI_COL_TD    12u
#define DRESS_RTTI_TD_NAME   8u
enum { DRESS_PUT_ON = 0, DRESS_TAKE_OFF = 1 };
struct DressCall { unsigned va; int kind; const char *what; };
static const DressCall DRESS_CALLS[3] = {
	{ 0x00698F61u, DRESS_PUT_ON,  "DropOnChrz of Clot" },
	{ 0x00586B00u, DRESS_TAKE_OFF, "RunClicks of BabySprite" },
	{ 0x005F7F13u, DRESS_TAKE_OFF, "RunClicks of PetSprite" },
};
