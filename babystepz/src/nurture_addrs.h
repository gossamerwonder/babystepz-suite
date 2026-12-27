#pragma once

#define VT_NPG_GOAL_NSLOTS                       4u
#define VA_vt_BabyGoalPlayWithSprite             0x006CE028u
#define NAME_vt_BabyGoalPlayWithSprite           "??_7BabyGoalPlayWithSprite@@6B@"
#define NPGSLOT_NurPlay_Filter                   3u
#define VA_NurPlay_Filter                        0x00549E65u
#define NAME_NurPlay_Filter                      "?Filter@BabyGoalPlayWithSprite@@UAEHAAVCharacterSprite@@W4GoalSearchContext@@W4EventName@@AAHAAV?$XTSmartPtr@PAVAlpoSprite@@@@4333@Z"
static const unsigned char EXPECT_NurPlay_Filter_Head[5] =
    { 0x55, 0x8B, 0xEC, 0x6A, 0xFF };
#define VA_NurPlay_Filter_Seh                    0x00549E6Fu
static const unsigned char EXPECT_NurPlay_Filter_Seh[14] =
    { 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00, 0x50, 0x64, 0x89, 0x25, 0x00, 0x00, 0x00, 0x00 };
#define VA_NurPlay_Filter_Target                 0x0054A323u
static const unsigned char EXPECT_NurPlay_Filter_Target[12] =
    { 0x8B, 0x55, 0x18, 0x8B, 0x85, 0xB8, 0xFE, 0xFF, 0xFF, 0x89, 0x42, 0x0C };
#define NUR_FILTER_TARGET_ARG                    4u
#define NUR_HANDLE_SPRITE                        0x0Cu
#define VA_NurPlay_Filter_Weight                 0x0054ADFAu
static const unsigned char EXPECT_NurPlay_Filter_Weight[15] =
    { 0x89, 0x85, 0x00, 0xFE, 0xFF, 0xFF, 0xDB, 0x85, 0x00, 0xFE, 0xFF, 0xFF, 0xDC, 0x4D, 0xE0 };
#define VA_NurPlay_Filter_Ret                    0x0054AE0Eu
static const unsigned char EXPECT_NurPlay_Filter_Ret[18] =
    { 0x8B, 0x4D, 0xF4, 0x64, 0x89, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x5F, 0x5E, 0x8B, 0xE5, 0x5D, 0xC2,
      0x24, 0x00 };
#define VA_NurPlay_Execute                       0x0054AE20u
#define NAME_NurPlay_Execute                     "?Execute@BabyGoalPlayWithSprite@@UAEXAAVCharacterSprite@@AAVGoalToken@@@Z"
#define VA_NurPlay_Swat_Size                     0x0054B044u
static const unsigned char EXPECT_NurPlay_Swat_Size[46] =
    { 0x6A, 0x08, 0x8B, 0x8D, 0x3C, 0xFF, 0xFF, 0xFF, 0x8B, 0x11, 0x8B, 0x8D, 0x3C, 0xFF, 0xFF, 0xFF,
      0xFF, 0x92, 0x38, 0x02, 0x00, 0x00, 0x33, 0xC9, 0x83, 0xF8, 0x64, 0x0F, 0x94, 0xC1, 0x88, 0x4D,
      0xEC, 0x8B, 0x55, 0xEC, 0x81, 0xE2, 0xFF, 0x00, 0x00, 0x00, 0x85, 0xD2, 0x75, 0x44 };
#define VA_NurPlay_Swat_Grasp                    0x0054B077u
static const unsigned char EXPECT_NurPlay_Swat_Grasp[29] =
    { 0x83, 0x78, 0x30, 0x00, 0x74, 0x39, 0x8B, 0x4D, 0xF0, 0x8B, 0x11, 0x8B, 0x4D, 0xF0, 0xFF, 0x92,
      0x2C, 0x06, 0x00, 0x00, 0x25, 0xFF, 0x00, 0x00, 0x00, 0x85, 0xC0, 0x74, 0x22 };
#define VA_NurPlay_Swat_Roll                     0x0054B09Au
static const unsigned char EXPECT_NurPlay_Swat_Roll[50] =
    { 0xC1, 0xF8, 0x02, 0x99, 0xB9, 0x64, 0x00, 0x00, 0x00, 0xF7, 0xF9, 0x33, 0xC0, 0x83, 0xFA, 0x14,
      0x0F, 0x9C, 0xC0, 0x25, 0xFF, 0x00, 0x00, 0x00, 0x85, 0xC0, 0x74, 0x0C, 0x8B, 0x4D, 0x0C, 0xC7,
      0x41, 0x44, 0x26, 0x00, 0x00, 0x00, 0xEB, 0x14, 0x8B, 0x55, 0x0C, 0xC7, 0x42, 0x44, 0x17, 0x00,
      0x00, 0x00 };

#define VA_vt_Sprite_Doll                        0x006EA790u
#define NAME_vt_Sprite_Doll                      "??_7Sprite_Doll@@6BXSound@@@"
#define VT_DOLL_NSLOTS                           276u
#define NDSLOT_NurDoll_InitToyExtraCode          250u
#define VA_NurDoll_InitToyExtraCode              0x0069C6C9u
#define NAME_NurDoll_InitToyExtraCode            "?InitToyExtraCode@Sprite_Doll@@UAEX_NPAVHost@@@Z"
#define NDSLOT_NurDoll_InitDollLnzAndScp         272u
#define VA_NurDoll_InitDollLnzAndScp             0x0069C732u
#define NAME_NurDoll_InitDollLnzAndScp           "?InitDollLnzAndScp@Sprite_Doll@@UAEXPBDI@Z"
#define NDSLOT_NurDoll_StateDollResting          273u
#define VA_NurDoll_StateDollResting              0x0069CE03u
#define NAME_NurDoll_StateDollResting            "?StateDollResting@Sprite_Doll@@UAEX_N0@Z"
#define NDSLOT_NurDoll_StateDollHeld             274u
#define VA_NurDoll_StateDollHeld                 0x0069CE81u
#define NAME_NurDoll_StateDollHeld               "?StateDollHeld@Sprite_Doll@@UAEX_N0@Z"
#define NDSLOT_NurDoll_ChooseRestingPose         275u
#define VA_NurDoll_ChooseRestingPose             0x0069D103u
#define NAME_NurDoll_ChooseRestingPose           "?ChooseRestingPose@Sprite_Doll@@UAEHXZ"
#define NUR_DOLL_OWN_SLOTS                       { 250u, 272u, 273u, 274u, 275u }
#define NUR_DOLL_OWN_VAS                         { VA_NurDoll_InitToyExtraCode, VA_NurDoll_InitDollLnzAndScp, VA_NurDoll_StateDollResting, VA_NurDoll_StateDollHeld, VA_NurDoll_ChooseRestingPose }
#define NUR_CONCEPT_DISP                         0x3E08u

#define VA_NurEmo_Ctor                           0x005A2498u
#define NAME_NurEmo_Ctor                         "??0EmotionToken@@QAE@XZ"
static const unsigned char EXPECT_NurEmo_Ctor_Head[10] =
    { 0x55, 0x8B, 0xEC, 0x51, 0x89, 0x4D, 0xFC, 0x8B, 0x4D, 0xFC };
#define VA_NurEmo_Ctor_Fields                    0x005A24B0u
static const unsigned char EXPECT_NurEmo_Ctor_Fields[64] =
    { 0x8B, 0x4D, 0xFC, 0xC7, 0x41, 0x28, 0x32, 0x00, 0x00, 0x00, 0x8B, 0x55, 0xFC, 0xC7, 0x42, 0x2C,
      0x00, 0x00, 0x00, 0x00, 0x8B, 0x45, 0xFC, 0xC7, 0x40, 0x30, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x4D,
      0xFC, 0xC7, 0x41, 0x34, 0x01, 0x00, 0x00, 0x00, 0x8B, 0x55, 0xFC, 0xC6, 0x42, 0x38, 0x00, 0x8B,
      0x45, 0xFC, 0xC7, 0x40, 0x3C, 0xFF, 0xFF, 0xFF, 0xFF, 0x8B, 0x45, 0xFC, 0x8B, 0xE5, 0x5D, 0xC3 };
#define VA_NurEmo_Dtor                           0x0041EEE0u
#define NAME_NurEmo_Dtor                         "??1EmotionToken@@UAE@XZ"
#define VA_NurEmo_Fields                         0x005A25F2u
static const unsigned char EXPECT_NurEmo_Fields[42] =
    { 0x8B, 0x55, 0x2C, 0x89, 0x51, 0x28, 0x8B, 0x45, 0xDC, 0x8B, 0x4D, 0x30, 0x89, 0x48, 0x2C, 0x8B,
      0x55, 0xDC, 0x8B, 0x45, 0x34, 0x89, 0x42, 0x30, 0x8B, 0x4D, 0xDC, 0x8B, 0x55, 0x38, 0x89, 0x51,
      0x34, 0x8B, 0x45, 0xDC, 0x8A, 0x4D, 0x3C, 0x88, 0x48, 0x38 };
#define NUR_EMO_SIZE                             0x40u
#define NUR_EMO_PRIORITY                         0x28u
#define NUR_EMO_STRENGTH                         0x2Cu
#define NUR_EMO_LIFETIME                         0x30u
#define NUR_EMO_DECAY                            0x34u
#define NUR_EMO_FLAG                             0x38u
#define NEMSLOT_NurAddEmotion                    4u
#define VA_NurAddEmotion                         0x005A2CEDu
#define NAME_NurAddEmotion                       "?AddEmotion@EmotionManager@@UAEHABVEmotionToken@@@Z"
#define VA_NurFaceRaise                          0x0056CA6Eu
static const unsigned char EXPECT_NurFaceRaise[12] =
    { 0x6A, 0x01, 0x6A, 0x02, 0x6A, 0x01, 0x8B, 0x4D, 0xD8, 0x51, 0x6A, 0x4B };
#define NUR_HAPPY_FLAG                           1u
#define NUR_HAPPY_DECAY                          2u
#define NUR_HAPPY_LIFETIME                       1u
#define NUR_HAPPY_PRIORITY                       75u
#define NUR_EMO_HAPPY                            0
#define OFF_NurBaby_Emotions                     0x4600u

#define VA_NurBehTok_Ints                        0x005A8E6Bu
static const unsigned char EXPECT_NurBehTok_Ints[24] =
    { 0x8B, 0x45, 0x2C, 0x89, 0x42, 0x28, 0x8B, 0x4D, 0xDC, 0x8B, 0x55, 0x30, 0x89, 0x51, 0x2C, 0x8B,
      0x45, 0xDC, 0x8B, 0x4D, 0x34, 0x89, 0x48, 0x30 };
#define NUR_TOK_A                                0x28u
#define NUR_TOK_B                                0x2Cu
#define NUR_TOK_C                                0x30u
#define VA_NurGreetInts                          0x0053156Bu
static const unsigned char EXPECT_NurGreetInts[22] =
    { 0x6A, 0xFF, 0x68, 0xC8, 0x00, 0x00, 0x00, 0x33, 0xC0, 0x83, 0x7D, 0xE4, 0x00, 0x0F, 0x9E, 0xC0,
      0x05, 0x9B, 0x02, 0x00, 0x00, 0x50 };
#define NUR_VISIT_SCRIPT                         0x29Bu
#define NUR_VISIT_B                              200u
#define VA_NurGreetGoal                          0x005315D3u
static const unsigned char EXPECT_NurGreetGoal[3] =
    { 0x50, 0x6A, 0x0A };
#define NUR_GOAL_FACE                            10u
#define VA_NurBringInts                          0x005316C9u
static const unsigned char EXPECT_NurBringInts[6] =
    { 0x6A, 0xFF, 0x6A, 0xFF, 0x6A, 0xFF };
#define VA_NurBringGoal                          0x0053171Fu
static const unsigned char EXPECT_NurBringGoal[3] =
    { 0x50, 0x6A, 0x02 };
#define NUR_GOAL_BRING                           2u
#define VA_NurGiftInts                           0x00531D29u
static const unsigned char EXPECT_NurGiftInts[6] =
    { 0x6A, 0xFF, 0x6A, 0xFF, 0x6A, 0x01 };
#define VA_NurGiftGoal                           0x00531D7Bu
static const unsigned char EXPECT_NurGiftGoal[4] =
    { 0x6A, 0x62, 0x6A, 0x17 };
#define NUR_GOAL_PLAY                            23u

#define VSLOT_NurEyesNormal                      68u
#define VA_NurEyesNormal                         0x004DBC50u
#define NAME_NurEyesNormal                       "?EyesNormal@ScriptSprite@@UAEXH@Z"
#define VSLOT_NurEyesSad                         71u
#define VA_NurEyesSad                            0x004DBDECu
#define NAME_NurEyesSad                          "?EyesSad@ScriptSprite@@UAEXH@Z"
#define VSLOT_NurIncrementSoothed                543u
#define VA_NurIncrementSoothed                   0x0052F68Fu
#define NAME_NurIncrementSoothed                 "?IncrementSoothed@BabySprite@@UAEXH@Z"
#define VA_NurEyesSad_Body                       0x004DBDF5u
static const unsigned char EXPECT_NurEyesSad_Body[12] =
    { 0xC7, 0x45, 0xFC, 0x2C, 0x00, 0x00, 0x00, 0xB8, 0x3C, 0x00, 0x00, 0x00 };
