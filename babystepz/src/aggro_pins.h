#pragma once
#define AG_SLOT_GetDrawRect              14u
#define VA_AG_GetDrawRect                0x0042C660u
#define AG_SLOT_ResetStack               38u
#define VA_AG_ResetStack                 0x0059129Fu
#define AG_SLOT_MapFromUBall             85u
#define VA_AG_MapFromUBall               0x0058B9C8u
#define AG_SLOT_GetBallPoint             91u
#define VA_AG_GetBallPoint               0x004D5D97u
#define AG_SLOT_GetAdjValue              142u
#define VA_AG_GetAdjValue                0x0040F340u
#define AG_SLOT_SongRecord               205u
#define VA_AG_SongRecord                 0x00419810u
#define AG_SLOT_SetUsed                  213u
#define VA_AG_SetUsed                    0x00642F7Bu
#define AG_SLOT_SetVelocity              221u
#define VA_AG_SetVelocity                0x00643285u
#define AG_SLOT_GetPersonality           252u
#define VA_AG_GetPersonality             0x00426280u
#define AG_SLOT_GetRotation              287u
#define VA_AG_GetRotation                0x005D6AA5u
#define AG_SLOT_PopScript                350u
#define VA_AG_PopScript                  0x00588A4Du
#define AG_SLOT_LocoToSprite             507u
#define VA_AG_LocoToSprite               0x0052C36Cu
#define AG_SLOT_LocoToPoint              506u
#define VA_AG_LocoToPoint                0x0052C272u
#define AG_SLOT_SwatSprite1              524u
#define VA_AG_SwatSprite1                0x0052D2A5u
#define AG_SLOT_ResetLoco                534u
#define VA_AG_ResetLoco                  0x0052D84Au
#define AG_SLOT_SetCrying                542u
#define VA_AG_SetCrying                  0x0052EC68u
#define AG_SLOT_HandleDisciplined        568u
#define VA_AG_HandleDisciplined          0x005CF52Du
#define AG_SLOT_PushScript               570u
#define VA_AG_PushScript                 0x0058BAF8u
#define AG_SLOT_GetConcept               144u
#define VA_AG_GetConcept                 0x0040F570u
#define AG_SLOT_GetGrabbing              163u
#define VA_AG_GetGrabbing                0x0040FE20u
#define AG_SLOT_DetachSprites            298u
#define VA_AG_DetachSprites              0x005D8114u
#define AG_SLOT_LookAtSprite             509u
#define VA_AG_LookAtSprite               0x0052C47Du
#define AG_SLOT_Vocalize                 366u
#define VA_AG_Vocalize                   0x00434D05u
#define AG_SLOT_FaceRun                  537u
#define VA_AG_FaceRun                    0x0052DEEFu
#define AG_SLOT_LayerReset               51u
#define VA_AG_LayerReset                 0x004D88A3u
#define AG_SLOT_LayerRun                 425u
#define VA_AG_LayerRun                   0x00404D7Fu
#define VA_AG_vt_State50                 0x006CDD94u
#define AG_STATE50_NSLOTS                3u
#define AG_STATE50_SLOT_EXECUTE          1u
#define VA_AG_State50_Execute            0x0056380Du
#define AG_STATE_CARRIER                 50u
#define AG_SCRIPT_ENTER                  422u
#define AG_SCRIPT_OTHER                  421u
#define AG_CUE                           6u
#define AG_UBALL                         7u
#define AG_BOX_X                         20u
#define AG_BOX_Y                         10u
#define AG_HIT_PCT                       90u
#define AG_JITTER                        50u
#define AG_ADJ_SIZE                      8u
#define AG_SPEED_BASE                    100u
#define VA_AG_IsCued                     0x004D4774u
#define VA_AG_NormalizeAngle             0x004F8C16u
#define VA_AG_ProjectPoint               0x004F8DA1u
#define AG_OFF_LOCO_MODE                 0x4614u
#define AG_LOCO_MODE                     32u
#define AG_OFF_LOCO_NEAR                 0x4608u
#define AG_OFF_REACH                     0x46B0u
#define AG_OFF_GOALMANAGER               0x45FCu
#define AG_RESET_TYPE                    0u
#define AG_RESET_ARG                     5u
#define AG_STATE_SWAT                    47u
#define VA_AG_NewState                   0x005885DAu
#define VA_AG_vt_SwatPlan                0x006CE5A4u
#define VA_AG_SwatPlan_E0                0x0057D470u
#define VA_AG_SwatPlan_E1                0x00576C4Eu
#define VA_AG_SwatPlan_E2                0x00577169u
#define VA_AG_SwatPlan_E3                0x0057D400u
#define VA_AG_vt_SwatState               0x006CDD64u
#define VA_AG_SwatState_E0               0x00538730u
#define VA_AG_SwatState_E1               0x0055F9D6u
#define VA_AG_SwatState_E2               0x005386C0u
#define VA_AG_vt_Baby                    0x006CE744u
#define VA_AG_vt_GoalManager             0x006C9B30u
#define VA_AG_vt_EmotionManager          0x006C9BA0u
#define AG_GM_SLOT_ACTIVE                3u
#define VA_AG_GM_ACTIVE                  0x005AC5BAu
#define AG_GM_SLOT_ADDGOAL               4u
#define VA_AG_GM_ADDGOAL                 0x005AB607u
#define AG_GM_SLOT_DELETEWITH            12u
#define VA_AG_GM_DELETEWITH              0x005ACB98u
#define AG_GM_SLOT_UPDATEPLAN            20u
#define VA_AG_GM_UPDATEPLAN              0x005ADEE4u
#define AG_GM_SLOT_SUCCESS               21u
#define VA_AG_GM_SUCCESS                 0x005AC328u
#define AG_GM_SLOT_FAILURE               22u
#define VA_AG_GM_FAILURE                 0x005AC391u
#define VA_AG_AddGoal                    0x005AB607u
#define VA_AG_GoalToken_Ctor             0x005A9EF4u
#define VA_AG_GoalToken_Dtor             0x0041DDB0u
#define AG_EMO_SAD                       1u
#define AG_EMO_ANGRY                     2u
#define AG_EMO_NAUGHTY                   5u
#define AG_CRY_STAGE                     0u
#define AG_CRY_CONCEPT_NONE              4294967295u
#define VA_AG_EM_ADD                     0x005A2CEDu
#define AG_EMO_PRIORITY                  75u
#define AG_EMO_DECAY                     1u
#define AG_EMO_LIFE_MIN                  3u
#define AG_EMO_LIFE_MAX                  10u
#define AG_EMO_LIFE_UNIT                 14u
#define AG_EM_SLOT_ADD                   4u
#define AG_OFF_EMOTIONMANAGER            0x4600u
#define VA_AG_EmotionToken_Ctor          0x005A2498u
#define VA_AG_InteractionToken_Dtor      0x0041EEE0u
#define VA_AG_Reinforce                  0x005B5C0Du
#define VA_AG_Strength                   0x005B5AE1u
#define VA_AG_Attitude                   0x005B50C7u
#define AG_OFF_VEL_SPEED                 0x4460u
#define AG_OFF_VEL_ANGLE                 0x4468u
#define AG_FALL7_A                       510u
#define AG_FALL7_B                       503u
#define AG_FALL7_C                       511u
#define AG_FALL8_D                       652u
#define AG_FALL_SPLIT_STAGE              8u
#define AG_STATE_TRYTOWALK               52u
#define AG_OFF_LAYERS                    0x74C0u
#define AG_LAYER_SIZE                    16u
#define AG_LAYER_OFF_NO                  0x4u
#define AG_LAYER_OFF_WANT                0x8u
#define AG_LAYER_OFF_NOW                 0xCu
#define AG_LAYER_MOUTH                   1u
#define AG_LAYER_BROWS                   2u
#define AG_TANTRUM_A                     390u
#define AG_TANTRUM_B                     391u
#define AG_VOICE_NO                      20u
#define AG_VOICE_NO_DRAMA                1u
#define VA_AG_CurNeutral                 0x0042D600u
#define AG_BALL_ANKLE_L                  0u
#define AG_BALL_ANKLE_R                  1u
#define AG_BALL_TOE_L                    5u
#define AG_BALL_TOE_R                    6u
#define AG_BALL_KNEE_L                   71u
#define AG_BALL_KNEE_R                   72u
#define AG_BALL_PALM_L                   90u
#define AG_BALL_PALM_R                   91u
#define AG_POSE_STAND                    47u
#define AG_OFF_PLAYAREA                  0x5C0u
#define AG_DETACH_WHICH                  4294967295u
#define AG_DETACH_HOW                    666u
#define AG_STEAL_CRY_STAGE               0u
#define VA_AG_PickUpExecute              0x0056F854u
#define AG_PICKUP_GRAB_STEP              4u
#define AG_PICKUP_REWARD_STEP            8u
#define AG_ADJ_EDIBLE                    12u
#define AG_EDIBLE_FOOD                   100u
#define VA_AG_PIN_State50Execute           0x0056380Du
static const unsigned char EXPECT_AG_PIN_State50Execute[13] =
    {
  0x55, 0x8B, 0xEC, 0x51, 0x89, 0x4D, 0xFC, 0x8B, 0xE5, 0x5D, 0xC2, 0x0C, 0x00 };
#define VA_AG_PIN_Goal23Plan38             0x0054B0B9u
static const unsigned char EXPECT_AG_PIN_Goal23Plan38[7] =
    {
  0xC7, 0x41, 0x44, 0x26, 0x00, 0x00, 0x00 };
#define VA_AG_PIN_CurNeutral               0x0042D600u
static const unsigned char EXPECT_AG_PIN_CurNeutral[20] =
    {
  0x55, 0x8B, 0xEC, 0x51, 0x89, 0x4D, 0xFC, 0x8B, 0x45, 0xFC, 0x8B, 0x80, 0xC4, 0x36, 0x00, 0x00,
  0x8B, 0xE5, 0x5D, 0xC3 };
#define VA_AG_PIN_BallOffset               0x004857C4u
static const unsigned char EXPECT_AG_PIN_BallOffset[115] =
    {
  0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x89, 0x4D, 0xF8, 0x8B, 0x45, 0x0C, 0x50, 0x8B, 0x4D, 0xF8,
  0xE8, 0x9C, 0x1C, 0x00, 0x00, 0x89, 0x45, 0xFC, 0x8B, 0x4D, 0x14, 0x6B, 0xC9, 0x0A, 0x8B, 0x55,
  0xFC, 0x8B, 0x82, 0x7C, 0x06, 0x00, 0x00, 0x0F, 0xBF, 0x0C, 0x08, 0x8B, 0x55, 0xFC, 0x0F, 0xBF,
  0x02, 0x8B, 0x55, 0x10, 0x8B, 0x12, 0x2B, 0xD0, 0x03, 0xCA, 0x8B, 0x45, 0x08, 0x89, 0x08, 0x8B,
  0x4D, 0x14, 0x6B, 0xC9, 0x0A, 0x8B, 0x55, 0xFC, 0x8B, 0x82, 0x7C, 0x06, 0x00, 0x00, 0x0F, 0xBF,
  0x4C, 0x08, 0x02, 0x8B, 0x55, 0xFC, 0x0F, 0xBF, 0x42, 0x02, 0x8B, 0x55, 0x10, 0x8B, 0x52, 0x04,
  0x2B, 0xD0, 0x03, 0xCA, 0x8B, 0x45, 0x08, 0x89, 0x48, 0x04, 0x8B, 0x45, 0xFC, 0x8B, 0xE5, 0x5D,
  0xC2, 0x10, 0x00 };
#define VA_AG_PIN_ArriveNear               0x00563AAFu
static const unsigned char EXPECT_AG_PIN_ArriveNear[12] =
    {
  0x8B, 0x95, 0x6C, 0xFF, 0xFF, 0xFF, 0x8B, 0x82, 0x08, 0x46, 0x00, 0x00 };
#define VA_AG_PIN_PoseAtStart              0x004DD999u
static const unsigned char EXPECT_AG_PIN_PoseAtStart[21] =
    {
  0x8B, 0x95, 0x54, 0xF9, 0xFF, 0xFF, 0x8B, 0x85, 0xA4, 0xFE, 0xFF, 0xFF, 0x8B, 0x48, 0x08, 0x89,
  0x8A, 0xC4, 0x36, 0x00, 0x00 };
#define VA_AG_PIN_PoseAtEnd                0x004DDC50u
static const unsigned char EXPECT_AG_PIN_PoseAtEnd[21] =
    {
  0x8B, 0x95, 0x54, 0xF9, 0xFF, 0xFF, 0x8B, 0x85, 0x74, 0xFE, 0xFF, 0xFF, 0x8B, 0x48, 0x0C, 0x89,
  0x8A, 0xC4, 0x36, 0x00, 0x00 };
#define VA_AG_PIN_LocoPointHold            0x00560FB9u
static const unsigned char EXPECT_AG_PIN_LocoPointHold[44] =
    {
  0x8B, 0x45, 0xEC, 0x8B, 0x0D, 0x58, 0x48, 0x7C, 0x00, 0x8B, 0x90, 0x6C, 0x45, 0x00, 0x00, 0x3B,
  0x91, 0xC0, 0x05, 0x00, 0x00, 0x7D, 0x15, 0x8B, 0x45, 0xEC, 0x8B, 0x0D, 0x58, 0x48, 0x7C, 0x00,
  0x8B, 0x91, 0xC0, 0x05, 0x00, 0x00, 0x89, 0x90, 0x6C, 0x45, 0x00, 0x00 };
#define VA_AG_PIN_PlanPhase                0x005AE061u
static const unsigned char EXPECT_AG_PIN_PlanPhase[40] =
    {
  0x8B, 0x45, 0x08, 0x8B, 0x48, 0x38, 0x81, 0xE1, 0x03, 0x00, 0x00, 0x80, 0x79, 0x05, 0x49, 0x83,
  0xC9, 0xFC, 0x41, 0x85, 0xC9, 0x75, 0x11, 0x6A, 0x01, 0x8B, 0x55, 0x08, 0x52, 0x8B, 0x45, 0xF8,
  0x8B, 0x10, 0x8B, 0x4D, 0xF8, 0xFF, 0x52, 0x64 };
#define VA_AG_HASH_State47                 0x0055F9D6u
#define AG_HASH_STATE47_LEN                777u
#define AG_HASH_STATE47                    0x6B58AA3Du
#define VA_AG_HASH_Plan38                  0x00576C4Eu
#define AG_HASH_PLAN38_LEN                 1271u
#define AG_HASH_PLAN38                     0x0B8E7FB8u
#define VA_AG_HASH_SwatSprite1             0x0052D2A5u
#define AG_HASH_SWATSPRITE1_LEN            220u
#define AG_HASH_SWATSPRITE1                0x34A27CE3u
#define VA_AG_HASH_PickUp                  0x0056F854u
#define AG_HASH_PICKUP_LEN                 920u
#define AG_HASH_PICKUP                     0x5E47024Fu
#define VA_AG_PRO_IsCued                   0x004D4774u
static const unsigned char EXPECT_AG_PRO_IsCued[8] =
    {
  0x55, 0x8B, 0xEC, 0x51, 0x89, 0x4D, 0xFC, 0xB8 };
#define VA_AG_PRO_NormalizeAngle           0x004F8C16u
static const unsigned char EXPECT_AG_PRO_NormalizeAngle[8] =
    {
  0x55, 0x8B, 0xEC, 0x83, 0x7D, 0x08, 0x80, 0x7D };
#define VA_AG_PRO_ProjectPoint             0x004F8DA1u
static const unsigned char EXPECT_AG_PRO_ProjectPoint[8] =
    {
  0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x0C, 0x50, 0xE8 };
#define VA_AG_PRO_NewState                 0x005885DAu
static const unsigned char EXPECT_AG_PRO_NewState[8] =
    {
  0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20, 0x89, 0x4D };
#define VA_AG_PRO_Reinforce                0x005B5C0Du
static const unsigned char EXPECT_AG_PRO_Reinforce[8] =
    {
  0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0x5D, 0x11 };
#define VA_AG_PRO_Strength                 0x005B5AE1u
static const unsigned char EXPECT_AG_PRO_Strength[8] =
    {
  0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0xD8, 0x10 };
#define VA_AG_PRO_Attitude                 0x005B50C7u
static const unsigned char EXPECT_AG_PRO_Attitude[8] =
    {
  0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x89, 0x4D };
#define VA_AG_PRO_EmotionCtor              0x005A2498u
static const unsigned char EXPECT_AG_PRO_EmotionCtor[8] =
    {
  0x55, 0x8B, 0xEC, 0x51, 0x89, 0x4D, 0xFC, 0x8B };
#define VA_AG_PRO_InteractionDtor          0x0041EEE0u
static const unsigned char EXPECT_AG_PRO_InteractionDtor[8] =
    {
  0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0C, 0x89, 0x4D };
