#ifndef BRIGHTZ_ADDRS_H
#define BRIGHTZ_ADDRS_H

#include <windows.h>

#define BZ_PREFERRED_BASE 0x00400000u

extern unsigned char *g_bzBase;

#define BZ(va) ((void *)(g_bzBase + ((unsigned)(va) - BZ_PREFERRED_BASE)))

#define VA_theirIdealBitmap   0x007BE918
#define VA_bmiColors          0x007BE940
#define VA_theirPalette       0x007BE8B8

#define VA_hicolorLUTPtr      0x007BE8A8

#define VA_g_ShlGlobals       0x007C4858
#define OFF_ShlGlobals_depth  0x5AC
#define OFF_ShlGlobals_view   0x5D8

#define VA_Copy8BitToHiColor  0x00478A24
#define VA_CreatePetzPalette  0x0047EE80
#define VA_InitPlatformScreenPort 0x004784C0

#define BZ_COPY8BIT_PROLOGUE  "\x55\x8B\xEC\x83\xEC\x30"
#define BZ_COPY8BIT_PROLOGUE_LEN 6

#define BZ_CREATEPAL_PROLOGUE "\x55\x8B\xEC\x6A\xFF"
#define BZ_CREATEPAL_STOLEN   5

#define VA_s_AdoptedPetLoadInfo  0x007C75C8
#define VA_s_AdoptedPetLoadCount 0x007C75CC
#define VA_s_AdoptedPetPetzInfo  0x007C75D8
#define SIZEOF_LoadInfo          0x538
#define OFF_LoadInfo_name        0x02
#define SIZEOF_PetzInfoSlot      0x10
#define OFF_PetzInfoSlot_ptr     0x0C

#define OFF_PetzInfo_lnzInfo     0x16B8
#define OFF_Linez_cachedBytes    0xAD4
#define VA_IAT_strstreambuf_str  0x006C82A0

#define VA_LoadLinezFileStuff    0x0058BD2D
#define VTOFF_GetAdoptedIndex    0x91C
#define OFF_ShlGlobals_adoptOK   0x594
#define BZ_LOADLINEZ_PROLOGUE    "\x55\x8B\xEC\x83\xEC\x24"
#define BZ_LOADLINEZ_STOLEN      6

#define OFF_Port_originX   0x0C
#define OFF_Port_originY   0x10

#define OFF_Port_width     0x14
#define OFF_Port_height    0x18
#define OFF_Port_rowBytes  0x1C
#define OFF_Port_numBytes  0x20
#define OFF_Port_bits8     0x94
#define OFF_Port_bitsHi    0x98

#define OFF_Rect_left      0x00
#define OFF_Rect_top       0x04
#define OFF_Rect_right     0x08
#define OFF_Rect_bottom    0x0C

#define BZ_TRANSPARENT_INDEX 0xFD

#define VA_BabySprite_Draw    0x005887A0
#define BZ_BABYDRAW_PROLOGUE  "\x55\x8B\xEC\x51\x89\x4D\xFC"
#define BZ_BABYDRAW_STOLEN    7

#define VA_DisplayBallzFrame  0x0048C419
#define BZ_BALLZFRAME_PROLOGUE "\x55\x8B\xEC\x6A\xFF"
#define BZ_BALLZFRAME_STOLEN   5

#define VA_XCopyBitsWithOutlineAndMask 0x004794D4
#define BZ_CBWOM_PROLOGUE              "\x55\x8B\xEC\x81\xEC\xA0\x00\x00\x00"
#define BZ_CBWOM_STOLEN                9

#define VA_XCopyBitsWithOutline        0x00478F62
#define BZ_CBWO_PROLOGUE               "\x55\x8B\xEC\x83\xEC\x70"
#define BZ_CBWO_STOLEN                 6

#define VA_XCopyBitsTransparent        0x00478CBD

#define VA_CopyTilePort         0x004F5596
#define BZ_TILEPORT_PROLOGUE    "\x55\x8B\xEC\x83\xEC\x70"
#define BZ_TILEPORT_STOLEN      6

#define VA_CopySavePort         0x004F57E2
#define BZ_SAVEPORT_PROLOGUE    "\x55\x8B\xEC\x83\xEC\x28"
#define BZ_SAVEPORT_STOLEN      6

#define VA_DrawFilmstripImage   0x004ABC89
#define BZ_FILM_PROLOGUE        "\x55\x8B\xEC\x81\xEC\xA4\x01\x00\x00"
#define BZ_FILM_STOLEN          9

#define VA_Filmstrip_GetBounds  0x004AADF7
#define BZ_FILMBOUNDS_PROLOGUE  "\x55\x8B\xEC\x83\xEC\x30"

#define BZ_OUTLINE_INDEX        0xF4
#define BZ_OUTLINE_IMM_SITES  { 0x00479206, 0x0047921F, 0x00479351, \
                                0x00479369, 0x0047948B, 0x004794A4, \
                                0x00479969, 0x00479990, 0x00479B4D, \
                                0x00479B74 }
#define OFF_BallState_outlineH  0x105
#define OFF_BallState_outlineV  0x106
#define BZ_CBT_PROLOGUE                "\x55\x8B\xEC\x83\xEC\x5C"
#define BZ_CBT_STOLEN                  6

#define VA_XCopyBits            0x0047A2D8
#define BZ_XCOPYBITS_PROLOGUE   "\x55\x8B\xEC\x83\xEC\x64"
#define BZ_XCOPYBITS_STOLEN     6
#define OFF_Port_isScreenFlag   0x04
#define OFF_Port_hbitmap        0x9C

#define VA_theirScreenDC        0x007BE8C0
#define VA_theirDstWinGDC       0x007BE8C8
#define VA_theirSrcWinGDC       0x007BE8C4
#define VA_theirScreenDrawPort  0x007BF208

#define OFF_ShlGlobals_loadFiles 0x18
#define VA_XTexture_ctor         0x004FB62F
#define BZ_XTEXTURE_PROLOGUE     "\x55\x8B\xEC\x6A\xFF"
#define BZ_XTEXTURE_STOLEN       5
#define OFF_Linez_libList        0xAD8
#define OFF_XTextureSpec_name    0x14

#define OFF_LnzInfo_adultLinez   0x31450
#define OFF_LnzInfo_kittenLinez  0x628A0

#define OFF_BabySprite_lnzHolder 0x7560
#define OFF_LnzHolder_lnzInfo    0x16B8

#define VA_XLibraryListSmall_ctor 0x00411020
#define SIZEOF_XLibraryListSmall  0x1C

#define VA_Petzfopen          0x004F853F
#define BZ_PETZFOPEN_PROLOGUE "\x55\x8B\xEC\x81\xEC\x40\x01\x00\x00"
#define BZ_PETZFOPEN_STOLEN   9

#define VA_SetBallTextureInfo   0x0048B33A
#define BZ_SETBALLTEX_PROLOGUE  "\x55\x8B\xEC\x81\xEC\xCC\x00\x00\x00"
#define BZ_SETBALLTEX_STOLEN    9

#define VA_XFillCircleEx        0x004A5B8B
#define BZ_XFILLCIRCLE_PROLOGUE "\x55\x8B\xEC\x81\xEC\xA4\x00\x00\x00"
#define BZ_XFILLCIRCLE_STOLEN   9

#define OFF_CRB_fillMode        0x1C
#define BZ_CRB_FILL_NORMAL      (-1)

#define BZ_CRB_SNAP             0x40

#define VA_DrawPaintBallz       0x0048B894
#define BZ_PAINTBALLZ_PROLOGUE  "\x55\x8B\xEC\x81\xEC\x84\x00\x00\x00"
#define BZ_PAINTBALLZ_STOLEN    9

#define VA_DrawEyeball          0x0048E3BA
#define BZ_EYEBALL_PROLOGUE     "\x55\x8B\xEC\x81\xEC\x1C\x03\x00\x00"
#define BZ_EYEBALL_STOLEN       9

#define VA_DrawEyeball_iris     0x0048F3C6
#define OFF_Linez_eye1          0xAC4
#define OFF_Linez_iris0         0xAC8
#define OFF_Linez_iris1         0xACC
#define OFF_BallFrameEx_points  0x67C
#define OFF_CRB_transparent     0x18
#define OFF_CRB_rotation        0x30
#define OFF_ShlGlobals_noTextures 0x02
#define BZ_MAX_BALL             0x284

#define OFF_CRB_rect            0x20
#define OFF_CRB_colour          0x04
#define OFF_CRB_texture         0x10
#define OFF_CRB_texOffset       0x14
#define OFF_XTexture_name       0x18
#define OFF_XTexture_remapable  0x11C
#define OFF_XTexture_rampIndex  0x120
#define OFF_XTexture_srcRamp    0x13C
#define OFF_XTexture_dstRamp    0x140
#define BZ_RAMP_OF(c)           (((c) >= 10 && (c) < 230) ? (((c) - 10) / 10) : -1)

#define VA_IsAClothingBall      0x0043A3F0

#define OFF_XBallz_linez        0x184
#define OFF_XBallz_holder       0x0C

#define OFF_XBallz_numBaseBalls 0x150
#define OFF_XBallz_addBallState 0xBE0

#define OFF_Linez_numBalls      0x08
#define OFF_Linez_numAddBalls   0x0C

#define OFF_Linez_lineRecords   0x453C
#define SIZEOF_LineRecord       0x28
#define OFF_LineRec_ballA       0x00
#define OFF_LineRec_ballB       0x04
#define OFF_LineRec_colour      0x14
#define BZ_LINE_INHERIT         (-1)
#define VA_XBallz_DoDrawLine    0x004906FB
#define BZ_DODRAWLINE_PROLOGUE  "\x55\x8B\xEC\x81\xEC\x9C\x01\x00\x00"
#define BZ_DODRAWLINE_STOLEN    9

#define OFF_BallFrameEx_pos     0x67C
#define SIZEOF_BallFramePos     10
#define OFF_BallFrameEx_size    0x170
#define OFF_LineRec_fuzz        0x08
#define OFF_LineRec_thickA      0x0C
#define OFF_LineRec_thickB      0x10
#define VA_LineMaxWidth         0x006CAED0
#define BZ_LINE_FUZZ_MAX        7

#define VA_XDrawPort_XDrawLine  0x004A5F7E
#define BZ_XDRAWLINE_PROLOGUE   "\x55\x8B\xEC\x83\xEC\x70"
#define BZ_XDRAWLINE_STOLEN     6

#define VA_XBallz_DoDrawPolygon 0x004902CE
#define BZ_DODRAWPOLY_PROLOGUE  "\x55\x8B\xEC\x81\xEC\x18\x01\x00\x00"
#define BZ_DODRAWPOLY_STOLEN    9
#define OFF_Linez_polyRecords   0x10ED0
#define SIZEOF_PolyRecord       0x2C
#define OFF_PolyRec_ball0       0x00
#define OFF_PolyRec_colour      0x18

#define VA_XDrawLine_LRB        0x004A6D68

#define VA_sITable              0x007C1314

#define VA_InternalLoadPicture   0x004ACD8C
#define BZ_ILP_PROLOGUE          "\x55\x8B\xEC\x6A\xFF"
#define BZ_ILP_STOLEN            5
#define BZ_CUBEKEY(r, g, b)     ((((b) & 0xF0) << 4) | ((g) & 0xF0) | (((r) & 0xF0) >> 4))

#define VA_ConvertPicture        0x004AD394
#define BZ_CONVERTPIC_PROLOGUE   "\x55\x8B\xEC\x83\xEC\x58"
#define BZ_CONVERTPIC_STOLEN     6
#define VA_XTiled_InitAndTile    0x004FAAEB
#define BZ_INITTILE_PROLOGUE     "\x55\x8B\xEC\x6A\xFF"
#define BZ_INITTILE_STOLEN       5
#define OFF_XTiled_name          0x24
#define VA_XMemory_XLock         0x0047E897
#define VA_XMemory_XUnlock       0x0047E916
#define OFF_XMemory_size         0x08

#define OFF_Filmstrip_libList    0x04
#define OFF_XLibraryList_insts   0x10
#define VA_vt_XLibraryListSmall  0x006C8B7C
#define VA_vt_XLibraryListLarge  0x006CBDCC

#define VA_ClothingInfo_PutOn   0x0043CF37
#define BZ_PUTON_PROLOGUE       "\x55\x8B\xEC\x83\xEC\x7C"
#define BZ_PUTON_STOLEN         6

#define VA_ClothingInfo_TakeOff 0x0043D19F
#define BZ_TAKEOFF_PROLOGUE     "\x55\x8B\xEC\x83\xEC\x38"
#define BZ_TAKEOFF_STOLEN       6
#define OFF_ClothingInfo_ballz  0xC8

#define OFF_ClothingInfo_dllName 0x08
#define OFF_ClothingInfo_lnzName 0x48

#define OFF_FlatClothing_ballz   0xE0
#define OFF_FlatClothing_count   0xE4
#define OFF_FlatBallRec_ball     0x00
#define SIZEOF_FlatBallRec       0x30
#define VA_vtbl_FlatClothingInfo 0x006C9DA4
#define VA_vtbl_AddClothingInfo  0x006C9DC4
#define VA_vtbl_BannerSprite     0x006DAF54
#define VA_vtbl_Sprite_BBar_X1   0x006DB81C

#define OFF_Linez_clothing       0x3EC8
#define OFF_Clothing_flat        0x00
#define OFF_Clothing_flatCount   0x04
#define OFF_Clothing_add         0x0C
#define OFF_Clothing_addCount    0x10
#define OFF_Clothing_flags       0x18
#define SIZEOF_FlatClothingInfo  0x110
#define SIZEOF_AddClothingInfo   0x128

#define BZ_CLOTHES_DIR          "\\Resource\\Clothes\\"

#define VA_MakePictureFromBuffer 0x0047C946
#define BZ_MAKEPIC_PROLOGUE      "\x55\x8B\xEC\x6A\xFF"
#define BZ_MAKEPIC_STOLEN        5

#define VA_XStage_DrawPicture    0x004F66FB
#define VA_g_Stage               0x007C4C48
#define OFF_XStage_port          0x0C
#define OFF_XStage_allDirty      0x11

#define VA_DrawPicture_SpriteDrawCall  0x004F67C4
#define BZ_PHOTODRAW_PATCH       "\xFF\x92\x84\x00\x00\x00"
#define BZ_PHOTODRAW_PATCH_LEN   6

#define BZ_PHOTO_FILL_INDEX      0xF5

#define VA_BabyPhotos_SavePhoto  0x00503BEC
#define BZ_SAVEPHOTO_PROLOGUE    "\x55\x8B\xEC\x81\xEC\x10\x01\x00\x00"
#define BZ_SAVEPHOTO_STOLEN      9

#define VA_PhotoRet_BookOne      0x00502FB1
#define VA_PhotoRet_BookMany     0x00503265
#define VA_PhotoRet_Frame        0x0050400A
#define VA_PhotoRet_Dialog       0x00504A6D
#define VA_PhotoRet_Album        0x00505E73

#define VA_SavePhoto_WriteCall   0x00503C03
#define VA_WriteDIB              0x004768DC

#define VA_BookPhotoName         0x00502D0C
#define BZ_BOOKPHOTONAME_PROLOGUE "\x55\x8B\xEC\x81\xEC\x0C\x01\x00\x00"
#define BZ_BOOKPHOTONAME_STOLEN  9
#define OFF_BookDialog_picture   0x04

#define BABYZ_DLL_VERSION 0x11000000

#define OFF_LoadInfo_baseName    0x102
#define OFF_LoadInfo_dllName     0x202
#define OFF_LoadInfo_dllIndex    0x308
#define OFF_AlpoSprite_LoadInfo  0x3E10
#define OFF_AlpoSprite_dllName   (OFF_AlpoSprite_LoadInfo + OFF_LoadInfo_dllName)

#define OFF_Area_LoadInfo        0x024C
#define OFF_Area_dllName         (OFF_Area_LoadInfo + OFF_LoadInfo_dllName)
#define OFF_Area_areaName        (OFF_Area_LoadInfo + OFF_LoadInfo_baseName)

#define VA_XStage_Draw           0x004F7687
#define BZ_XSTAGEDRAW_PROLOGUE   "\x55\x8B\xEC\x83\xEC\x78"
#define BZ_XSTAGEDRAW_STOLEN     6

#define VA_AlpoSprite_Draw       0x00649942

#define OFF_XSprite_drawWhole    0x13C
#define OFF_XSprite_drawRect     0x140
#define VTOFF_Draw               0x84

#define OFF_XSprite_lastRect     0x150
#define VA_DrawSprites           0x004F599E
#define BZ_DRAWSPRITES_PROLOGUE  "\x55\x8B\xEC\x81\xEC\x50\x01\x00\x00"
#define BZ_DRAWSPRITES_STOLEN    9
#define VA_g_Stage               0x007C4C48

#define VA_LoadTilePort          0x004F5346
#define BZ_LOADTILEPORT_PROLOGUE "\x55\x8B\xEC\x6A\xFF"
#define BZ_LOADTILEPORT_STOLEN   5

#define VA_FillDrawPort          0x004F5915
#define BZ_FILLDRAWPORT_PROLOGUE "\x55\x8B\xEC\x51\x89\x4D\xFC"
#define BZ_FILLDRAWPORT_STOLEN   7

#define VA_FillSavePort          0x004F58AB
#define BZ_FILLSAVEPORT_PROLOGUE "\x55\x8B\xEC\x51\x89\x4D\xFC"
#define BZ_FILLSAVEPORT_STOLEN   7
#define OFF_XStage_savePort      0x08
#define VA_KillTilePort          0x004F5543
#define BZ_KILLTILEPORT_PROLOGUE "\x55\x8B\xEC\x83\xEC\x14"
#define BZ_KILLTILEPORT_STOLEN   6

#define VA_Area_LoadBackground   0x006865A2
#define BZ_AREABG_PROLOGUE       "\x55\x8B\xEC\x6A\xFF"
#define BZ_AREABG_STOLEN         5

#define VA_DownloadArea_LoadBackground 0x00689422
#define BZ_DLAREABG_PROLOGUE     "\x55\x8B\xEC\x6A\xFF"
#define BZ_DLAREABG_STOLEN       5

#define VA_ClothingInfo_InitFromFileV 0x0043C4CD
#define BZ_INITFROMFILEV_PROLOGUE     "\x55\x8B\xEC\x6A\xFF"
#define BZ_INITFROMFILEV_STOLEN       5

#define VA_LinezDict_SetFilePosition  0x0045F76A
#define BZ_SETFILEPOS_PROLOGUE        "\x55\x8B\xEC\x83\xEC\x0C"
#define BZ_SETFILEPOS_STOLEN          6

#define VA_Clothing_PutOnNearest  0x00441CA8
#define BZ_PUTONNEAREST_PROLOGUE  "\x55\x8B\xEC\x81\xEC\xF0\x01\x00\x00"
#define BZ_PUTONNEAREST_STOLEN    9

#define VA_Clothing_PrepareForClothingEvent 0x00441B70
#define VA_Clothing_FixupAfterClothingEvent 0x00441BC9
#define VA_Clothing_AddTo                   0x0044071E
#define VA_Clothing_IsBeingWorn             0x00440AFB

#define OFF_ScriptSprite_ballz    0x3718

#define OFF_ScriptSprite_ballState 0x387C
#define VA_HandleOutlineDraw       0x0048C1DB
#define BZ_HANDLEOUTLINE_PROLOGUE  "\x55\x8B\xEC\x51\x89\x4D\xFC"
#define BZ_HANDLEOUTLINE_STOLEN    7

#define VA_SSDraw_BallzLoad        0x004DC017
#define BZ_SSDRAW_BALLZ_LOAD       "\x8B\x88\x18\x37\x00\x00"
#define VA_SSDraw_StateAdd         0x004DC023
#define BZ_SSDRAW_STATE_ADD        "\x81\xC2\x7C\x38\x00\x00"

#define VA_Clothing_RemoveSlot        0x004404B3
#define VA_Clothing_PutOnAll          0x0044023E
#define VA_Clothing_TakeOffAll        0x00440342
#define VA_Clothing_SaveSpec          0x00441A26
#define VA_Clothing_GetBallzWornOn    0x00440A7B
#define VA_XBallz_ClothesAddBallzChanged 0x0048480A
#define BZ_SAVESPEC_PROLOGUE          "\x55\x8B\xEC\x83\xEC\x30"
#define BZ_TAKEOFFALL_PROLOGUE        "\x55\x8B\xEC\x83\xEC\x30"
#define BZ_LAYERFN_STOLEN             6

#define VA_Site_IsBeingWorn_A   0x00441D58
#define VA_Site_IsBeingWorn_B   0x00441EBC
#define VA_Site_RemoveSlot      0x0044073D
#define VA_Site_TakeOff_A       0x004422AB
#define VA_Site_TakeOff_B       0x0044253A
#define VA_Site_Fixup_A         0x004423B6
#define VA_Site_Fixup_B         0x00442667
#define VA_Site_PutOnNearest_A  0x00597B57
#define VA_Site_PutOnNearest_B  0x005CB77F
#define VA_Site_PutOnNearest_C  0x0060E604
#define VA_Site_PutOnNearest_D  0x006994F2

#define VA_XTexture_VerifyActualLoad    0x004FBC40
#define VA_XTexture_SetTextureOffsetAndRemap 0x004189F0
#define OFF_Linez_texList        0xAEC
#define OFF_Linez_texCount       0xAF0
#define OFF_Linez_eyeA           0xAC0
#define OFF_Linez_eyeB           0xAC4
#define OFF_Linez_ballTexIdx     0xAFC
#define OFF_Linez_ballRotate     0xB00
#define OFF_Linez_ballPaint      0xB04
#define OFF_Linez_ballTexOffset  0x30A38
#define OFF_XBallz_ballShade     0xC4D8
#define OFF_Flat_worn            0xC8
#define OFF_Flat_layer           0xCC
#define OFF_Flat_recs            0xE0
#define OFF_Flat_recCount        0xE4
#define OFF_Flat_cover           0xEC
#define OFF_Flat_coverCount      0xF0
#define SIZEOF_CoverRec          0x30
#define OFF_CoverRec_ball        0x00
#define OFF_CoverRec_colour      0x04
#define OFF_CoverRec_p8          0x0C
#define OFF_CoverRec_p10         0x10
#define OFF_CoverRec_mode        0x14
#define OFF_CoverRec_tex         0x20
#define OFF_CoverRec_paint       0x24
#define OFF_CoverRec_paintCount  0x28

#define VA_Linez_AddXtraBallz    0x004C0AA3
#define VA_Site_AddXtraBallz     0x00440034
#define VA_Site_FillCircle       0x0048D9EB

#define BZ_GEO_MAXBALLS          0x285
#define BZ_GEO_MAXEXTRA          0x1BD
#define BZ_GEO_MAXCOUNTER        0xA14
#define OFF_Linez_geoCounter     0x4538
#define OFF_Add_extraBalls       0x104
#define OFF_Add_counter          0x118

#define BZ_TAG_FLAT_CLOTHING    "[Flat Clothing]"
#define BZ_TAG_ADD_CLOTHING     "[Add Clothing]"

#define BZ_TOYZ_DIR             "\Resource\Toyz\\"
#define BZ_AREA_DIR             "\Resource\Area\\"

#endif
