#pragma once
#define VA_Brain_BabyVtable          0x006CE744u
#define BRAIN_VT_NSLOTS              0x28Du
#define BRAIN_SLOT_GetBiorhythms     0xFDu
#define VA_Brain_GetBiorhythms       0x00426100u
#define BRAIN_SLOT_GetBio            0x213u
#define VA_Brain_GetBio              0x0052DC30u
#define BRAIN_SLOT_SetBio            0x214u
#define VA_Brain_SetBio              0x0052DC85u
#define BRAIN_VEC_COUNT_AT           0x4u
#define BRAIN_DIALOG_ID              0x6Fu
#define BRAIN_FIRST_BAR_ID           0x64u
#define BRAIN_RANGE_MAX              0x64u
#define BRAIN_OFF_LoadInfoId         0x3E10u
#define BRAIN_OFF_Name               0x3E12u
#define BRAIN_PETZA_ITEM             "Brain sliders..."
#define BRAIN_PETZA_GLOBAL           "Global brain sliders..."
#define BRAIN_PETZA_FORM             "TfrmSliderBrain"
#define BRAIN_GETBIORHYTHMS_LEN      33u
static const unsigned char EXPECT_Brain_GetBiorhythms[33] =
    {
  0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x89, 0x4D, 0xF8, 0x8B, 0x45, 0xF8, 0x8B, 0x88, 0x60, 0x75,
  0x00, 0x00, 0x89, 0x4D, 0xFC, 0x8B, 0x45, 0xFC, 0x05, 0xB8, 0x09, 0x00, 0x00, 0x8B, 0xE5, 0x5D,
  0xC3 };
