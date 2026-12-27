#pragma once

#define GO_MENU_COMMAND        20010
#define GO_STOCK_PROC          0x0045B882
#define GO_VA_ShlGlobals       0x007C4858
#define GO_VA_SSvGlobals       0x007C485C
#define GO_VA_DlgGlobals       0x007C4860
#define GO_VA_AreaHere         0x007C7420
#define GO_AREA_VT_ASK         0x4C
#define GO_AREA_VT_REFRESH     0x50
#define GO_VA_ToyChestz        0x007C71A8
#define GO_TOYCHEST_STRIDE     0x538
#define GO_TOYCHEST_NAME       0x2
#define GO_VA_ChestInUse       0x007C9070
#define GO_VA_set_case_instance_type 0x00680DC6
#define GO_VA_SaveGlobals      0x004CCF3D
#define GO_VA_DME_mute         0x004529E0
#define GO_VA_DME_un_mute      0x00452A3B
#define GO_OFF_dme             0xA0C
#define GO_OFF_full            0x30
#define GO_OFF_wallpaper       0x6B0

#define GO_OK_COUNT            8
#define GO_OK_WRITES           { {1019, 0x6AB}, {1021, 0x6AC}, {1016, 0x6A8}, {1025, 0x6A9}, {1033, 0x6AA}, {1018, 0x6A0}, {1034, 0x6AD}, {1017, 0x6AF} }
#define GO_OK_ZERO_AT          7
#define GO_OK_ZERO_OFF         0x6AE
#define GO_RESET_SSV           { 0x11 }
#define GO_RESET_SSV_COUNT     1
#define GO_RESET_DLG           { 0x5A, 0x5B, 0x5F, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C }
#define GO_RESET_DLG_COUNT     16

#define GO_BYTES_SET_CASE       "\x55\x8B\xEC\x8B\x45\x08\x50\x68\x70\x90\x7C\x00\xE8\xE9\x41\x03"
#define GO_BYTES_SAVE_GLOBALS   "\x55\x8B\xEC\x83\xEC\x20\x89\x4D\xE8\xC6\x45\xFC\x01\x8B\x45\xE8"
#define GO_BYTES_MUTE           "\x55\x8B\xEC\x83\xEC\x0C\x89\x4D\xF4\x8B\x45\xF4\xDD\x80\x10\x01"
#define GO_BYTES_UN_MUTE        "\x55\x8B\xEC\x51\x89\x4D\xFC\x8B\x45\xFC\x05\x18\x01\x00\x00\x50"

#define GO_TXT_1021             "Show &On-screen Tips"
#define GO_TXT_1016             "Babyz &Sounds On"
#define GO_TXT_1033             "Play Sound &Effects Only if Front Window"
#define GO_TXT_1018             "&Auto Save Photos"
#define GO_TXT_1017             "Turn off bubbles"
#define GO_TXT_1023             "Start Babyz When &Windows Starts"
#define GO_TXT_RESET           "&Reset"
#define GO_TXT_RESET_TEXT      "Turn All Warnings && Confirmations On"
#define GO_TXT_CHEST_GROUP     "Choose a ToyChest"

#define GO_CHEST_DIR           "\\Resource\\ToyChestz\\"
#define GO_CHEST_EXT           ".chest"
#define GO_CHEST_LOAD_FLAGS    0x2
#define GO_CHEST_PICTURE_NAME  "THUMBNAIL"
#define GO_CHEST_PICTURE_TYPE  2
#define GO_PREVIEW_CONTROL     1035
#define GO_PREVIEW_INSET       2
#define GO_PREVIEW_BRUSH       0
#define GO_PREVIEW_FIT_SCALE   1000
