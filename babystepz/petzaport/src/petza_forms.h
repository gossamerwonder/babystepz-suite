#pragma once
#include "pzform.h"
enum { PZSettings_Bevel1 = 0, PZSettings_lblCameraFormat, PZSettings_lblClosetSpeed, PZSettings_btnCancel, PZSettings_btnOk, PZSettings_chkBrainSliders, PZSettings_Button3, PZSettings_chkNameTags, PZSettings_btnHelp, PZSettings_chkHideNavigation, PZSettings_cmbCameraFormat, PZSettings_chkUsePhotoNameFormat, PZSettings_chkNoDiapers, PZSettings_chkTransparentPhotos, PZSettings_chkStopWalking, PZSettings_chkTexturedIrises, PZSettings_chkClosetSpeed, PZSettings_COUNT };
static const PzfCtl PZC_Settings[] = {
	{ PZK_LINE_TOP, -1, 0, 157, 396, 41, NULL, NULL, -1, 0, 13, 0, 0, 0 },
	{ PZK_LABEL, -1, 224, 8, 106, 13, L"Camera picture format:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 8, 115, 61, 13, L"Closet speed", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 248, 165, 67, 25, L"Cancel", NULL, 6, PZF_CANCEL, 12, 2, 0, 0 },
	{ PZK_BUTTON, -1, 176, 165, 68, 25, L"Ok", NULL, 5, PZF_DEFAULT, 12, 1, 0, 0 },
	{ PZK_CHECK, -1, 8, 8, 217, 17, L"Brainsliders should be \"Always on top\"", NULL, 0, 0, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 0, 165, 169, 25, L"Reset hidden warning messages", NULL, 9, 0, 12, 0, 0, 0 },
	{ PZK_CHECK, -1, 8, 24, 217, 17, L"Draw name tags on pets", NULL, 1, 0, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 320, 165, 68, 25, L"Help", NULL, 7, 0, 12, 0, 0, 0 },
	{ PZK_CHECK, -1, 8, 40, 201, 17, L"Hide Babyz navigation bar", NULL, 2, 0, 3, 0, 0, 0 },
	{ PZK_COMBO, -1, 232, 24, 145, 21, NULL, L"Bitmap (Petz Default)\nGIF\nPNG", 4, 0, 3, 0, 0, 0 },
	{ PZK_CHECK, -1, 232, 51, 201, 17, L"New photo name format", NULL, 8, 0, 3, 0, 0, 0 },
	{ PZK_CHECK, -1, 8, 56, 201, 17, L"Diapers can't be soiled", NULL, 3, PZF_OFF, 3, 0, 0, 0 },
	{ PZK_CHECK, -1, 232, 69, 201, 17, L"Transparent photos (gif/png)", NULL, 10, 0, 3, 0, 0, 0 },
	{ PZK_CHECK, -1, 8, 72, 201, 17, L"Stop Babyz walking", NULL, 11, PZF_OFF, 3, 0, 0, 0 },
	{ PZK_CHECK, -1, 8, 89, 201, 17, L"Enable textured irises", NULL, 12, 0, 3, 0, 0, 0 },
	{ PZK_COMBO, -1, 8, 131, 145, 21, NULL, L"Fastest\nFaster\nNormal", 13, 0, 3, 0, 0, 0 },
};
static const PzfForm PZFORM_Settings = { L"PetzA Settings", 396, 198, false, 0, 0, 0, 0, PZC_Settings, PZSettings_COUNT };
enum { PZSpeed_Label1 = 0, PZSpeed_lbl1, PZSpeed_Bevel1, PZSpeed_btnCancel, PZSpeed_btnOk, PZSpeed_Button3, PZSpeed_btnApply, PZSpeed_spnSpeed, PZSpeed_COUNT };
static const PzfCtl PZC_Speed[] = {
	{ PZK_LABEL, -1, 8, 16, 63, 13, L"Game speed:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 128, 8, 273, 65, L"Use this dialog to change the speed of your Petz game.\r\n\r\nSmaller numbers are faster. The default speed for this version of Petz is %d.", NULL, -1, 0, 3, 0, 0, 0 },
	{ PZK_LINE_TOP, -1, 0, 72, 408, 39, NULL, NULL, -1, 0, 13, 0, 0, 0 },
	{ PZK_BUTTON, -1, 328, 80, 75, 25, L"Cancel", NULL, 4, PZF_CANCEL, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 248, 80, 75, 25, L"Ok", NULL, 3, PZF_DEFAULT, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 88, 80, 75, 25, L"Default", NULL, 1, 0, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 168, 80, 75, 25, L"Apply", NULL, 2, 0, 3, 0, 0, 0 },
	{ PZK_SPIN, -1, 16, 32, 97, 22, NULL, NULL, 0, 0, 3, 0, 1, 10000 },
};
static const PzfForm PZFORM_Speed = { L"Set game speed", 408, 111, false, 0, 0, 0, 0, PZC_Speed, PZSpeed_COUNT };
enum { PZAbout_Label1 = 0, PZAbout_Label2, PZAbout_Label3, PZAbout_Label4, PZAbout_Label5, PZAbout_Label6, PZAbout_Label7, PZAbout_Button1, PZAbout_COUNT };
static const PzfCtl PZC_About[] = {
	{ PZK_LABEL, -1, 8, 8, 297, 13, L"Petz 5a (V1.4.3) was originally developed by Nicholas Sherlock", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 8, 79, 246, 13, L"Copyright (C) Sherlock Software 2006-2018", NULL, -1, PZF_AUTO | PZF_BOLD, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 8, 47, 91, 13, L"Email the author at:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 105, 46, 107, 13, L"www.sherlocksoftware.org", NULL, -1, PZF_AUTO | PZF_LINK, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 8, 63, 79, 13, L"Visit the website:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 105, 63, 125, 13, L"www.sherlocksoftware.org", NULL, -1, PZF_AUTO | PZF_LINK, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 8, 27, 227, 13, L"PetzA originally developed by Nicholas Sherlock", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 276, 74, 75, 25, L"Ok", NULL, 0, PZF_DEFAULT | PZF_CANCEL, 3, 0, 0, 0 },
};
static const PzfForm PZFORM_About = { L"About Petz 5a...", 359, 100, false, 0, 0, 0, 0, PZC_About, PZAbout_COUNT };
enum { PZProfiles_chkEnabled = 0, PZProfiles_grpProfiles, PZProfiles_bvl1, PZProfiles_btnAddProfile, PZProfiles_Panel1, PZProfiles_lstProfiles, PZProfiles_btnEdit, PZProfiles_btnOk, PZProfiles_Button1, PZProfiles_COUNT };
static const PzfCtl PZC_Profiles[] = {
	{ PZK_CHECK, -1, 8, 8, 97, 17, L"Enable profiles", NULL, 0, 0, 3, 0, 0, 0 },
	{ PZK_GROUP, -1, 16, 32, 475, 237, L"Profiles", NULL, 1, 0, 15, 0, 0, 0 },
	{ PZK_LINE_RIGHT, 1, 398, 196, 9, 25, NULL, NULL, -1, 0, 12, 0, 0, 0 },
	{ PZK_BUTTON, 1, 346, 196, 49, 25, L"Add", NULL, 0, 0, 12, 0, 0, 0 },
	{ PZK_PANEL, 1, 8, 16, 459, 174, NULL, NULL, 2, 0, 15, 0, 0, 0 },
	{ PZK_LIST, 4, 1, 1, 457, 172, NULL, NULL, 0, 0, 15, 0, 0, 0 },
	{ PZK_BUTTON, 1, 418, 196, 49, 25, L"Edit", NULL, 1, PZF_OFF, 12, 0, 0, 0 },
	{ PZK_BUTTON, -1, 338, 276, 73, 25, L"Ok", NULL, 2, 0, 12, 1, 0, 0 },
	{ PZK_BUTTON, -1, 416, 276, 73, 25, L"Help", NULL, 3, 0, 12, 0, 0, 0 },
};
static const PzfForm PZFORM_Profiles = { L"Profiles", 494, 307, true, 0, 0, 0, 0, PZC_Profiles, PZProfiles_COUNT };
enum { PZProfileEdit_lblTitle = 0, PZProfileEdit_Label1, PZProfileEdit_Label2, PZProfileEdit_edtTitle, PZProfileEdit_edtDesc, PZProfileEdit_btnCancel, PZProfileEdit_btnOk, PZProfileEdit_imgIcon, PZProfileEdit_COUNT };
static const PzfCtl PZC_ProfileEdit[] = {
	{ PZK_LABEL, -1, 104, 8, 31, 13, L"Name:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 104, 56, 56, 13, L"Description:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_LABEL, -1, 8, 8, 24, 13, L"Icon:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_EDIT, -1, 112, 24, 293, 21, L"Untitled", NULL, 0, 0, 7, 0, 0, 0 },
	{ PZK_EDIT, -1, 112, 72, 293, 21, L"My new profile", NULL, 1, 0, 7, 0, 0, 0 },
	{ PZK_BUTTON, -1, 332, 104, 75, 25, L"Cancel", NULL, 3, PZF_CANCEL, 6, 2, 0, 0 },
	{ PZK_BUTTON, -1, 252, 104, 75, 25, L"Ok", NULL, 2, PZF_DEFAULT, 6, 1, 0, 0 },
	{ PZK_IMAGE, -1, 16, 24, 73, 73, NULL, NULL, 4, 0, 3, 0, 0, 0 },
};
static const PzfForm PZFORM_ProfileEdit = { L"Edit profile...", 414, 138, true, 0, 165, 0, 170, PZC_ProfileEdit, PZProfileEdit_COUNT };
enum { PZPickIcon_icongrid = 0, PZPickIcon_Button1, PZPickIcon_btnOk, PZPickIcon_Button2, PZPickIcon_COUNT };
static const PzfCtl PZC_PickIcon[] = {
	{ PZK_GRID, -1, 8, 8, 471, 241, NULL, NULL, -1, 0, 15, 0, 0, 0 },
	{ PZK_BUTTON, -1, 408, 256, 73, 25, L"Cancel", NULL, 3, PZF_CANCEL, 12, 2, 0, 0 },
	{ PZK_BUTTON, -1, 328, 256, 73, 25, L"Ok", NULL, 2, PZF_DEFAULT | PZF_OFF, 12, 1, 0, 0 },
	{ PZK_BUTTON, -1, 248, 256, 73, 25, L"Clear Icon", NULL, 1, 0, 12, 7, 0, 0 },
};
static const PzfForm PZFORM_PickIcon = { L"Pick profile icon...", 488, 287, true, 0, 0, 0, 0, PZC_PickIcon, PZPickIcon_COUNT };
enum { PZPickProfile_lbl1 = 0, PZPickProfile_btnLoad, PZPickProfile_btnCancel, PZPickProfile_Panel1, PZPickProfile_lstProfiles, PZPickProfile_COUNT };
static const PzfCtl PZC_PickProfile[] = {
	{ PZK_LABEL, -1, 8, 8, 172, 13, L"Pick the profile that you want to use:", NULL, -1, PZF_AUTO, 3, 0, 0, 0 },
	{ PZK_BUTTON, -1, 374, 244, 75, 25, L"Ok", NULL, 0, PZF_DEFAULT | PZF_OFF, 12, 1, 0, 0 },
	{ PZK_BUTTON, -1, 454, 244, 75, 25, L"Quit Petz", NULL, 1, PZF_CANCEL, 12, 2, 0, 0 },
	{ PZK_PANEL, -1, 16, 24, 513, 209, NULL, NULL, 2, 0, 15, 0, 0, 0 },
	{ PZK_LIST, 3, 1, 1, 511, 207, NULL, NULL, 0, 0, 15, 0, 0, 0 },
};
static const PzfForm PZFORM_PickProfile = { L"Choose profile...", 540, 270, true, 250, 200, 0, 0, PZC_PickProfile, PZPickProfile_COUNT };
enum { PZBrain_COUNT };
static const PzfForm PZFORM_Brain = { L"Petz brain", 220, 227, false, 0, 0, 0, 0, NULL, PZBrain_COUNT };
#define PZW_MENU            L"PetzA"
#define PZW_MENU_BABIES     L"Babies"
#define PZW_MENU_BRAIN      L"Brain sliders..."
#define PZW_MENU_SCENES     L"Playscenes"
#define PZW_MENU_GLOBAL     L"Global brain sliders..."
#define PZW_MENU_SPEED      L"Set game speed..."
#define PZW_MENU_SETTINGS   L"Settings..."
#define PZW_MENU_PROFILES   L"Manage profiles..."
#define PZW_MENU_HELP       L"Help"
#define PZW_MENU_ABOUT      L"About PetzA..."
#define PZW_BRAIN_0         L"Energy"
#define PZW_BRAIN_1         L"Fullness"
#define PZW_BRAIN_2         L"Fatness"
#define PZW_BRAIN_3         L"Sickness"
#define PZW_BRAIN_4         L"Medicined"
#define PZW_BRAIN_5         L"Fever"
#define PZW_BRAIN_6         L"C. Pox"
#define PZW_BRAIN_7         L"Neglect"
#define PZW_BRAIN_8         L"Age"
#define PZW_BRAIN_OF        L"'s brain"
#define PZW_BRAIN_GLOBAL    L"Global brainsliders"
#define PZW_SPEED_HELP      L"Use this dialog to change the speed of your Petz game.\r\n\r\nSmaller numbers are faster. The default speed for this version of Petz is %d."
#define PZW_SCENE_1         L"Sorry, the playscene ("
#define PZW_SCENE_2         L") hasn't been loaded by Babyz, there must be a problem with it."
#define PZW_RESET_ASK       L"This will turn back on all the messages which have been hidden \r\nby \"Do not show this message again\". Are you sure that you \r\nwant to do this?"
#define PZW_RESET_DONE      L"All message boxes have been reset"
#define PZW_ABOUT_BY        L") released by Prism Mirror Lens"
#define PZW_MAIL            L"http://www.sherlocksoftware.org"
#define PZW_WEB             L"http://www.sherlocksoftware.org"
#define PZW_PROFILE_ADD     L"Add profile..."
#define PZW_PROFILE_EDIT    L"Edit profile..."
#define PZW_PROFILE_UNNAMED L"Unnamed"
#define PZW_PROFILE_DEFAULT L"Default"
#define PZW_PROFILES_DIR    L"PetzAProfiles"
#define PZW_PROFILE_FILE    L"PetzAProfile.xml"
#define PZW_PROFILE_FAIL_1  L"Couldn't switch profiles. Make sure that no programs have files open in the "
#define PZW_PROFILE_FAIL_2  L" folder and try again. If you continue to have problems, restart your computer."
#define PZW_LIST_CURRENT    L"(current) "
#define PZW_LIST_BABIES     L" babies: "
#define PZW_LIST_BABY       L" baby: "
#define PZW_LIST_NONE       L"No babies in this profile"
#define PZW_ICON_NONE       L"(none)"
#define PZW_ICON_DIR        L"Profile Icons"
#define PZW_VERSION         L"1.2.1"
