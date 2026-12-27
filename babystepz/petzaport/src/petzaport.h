#pragma once
#define NOMINMAX
#include <windows.h>

enum PpSiteId {
	PPS_SOUND = 0,
	PPS_CAP_DIALOG,
	PPS_CAP_TRIM,
	PPS_SCENES,
	PPS_NAV_DRAW,
	PPS_NAV_UPDATE,
	PPS_NAV_CLICKS,
	PPS_WALK,
	PPS_CD,
	PPS_COUNT
};
enum PpState { PP_STOCK = 0, PP_OURS, PP_PETZAS, PP_OTHER, PP_UNREADABLE };

#define PP_WINDOW_MAX 256u
#define PP_CAP_BABIES 0x20

struct PpSiteDef { const char *name; unsigned char *at; unsigned va; const unsigned char *stock; unsigned len; };

enum PpCloset { PP_CLOSET_NORMAL = 0, PP_CLOSET_FASTER = 1, PP_CLOSET_FASTEST = 2, PP_CLOSET_ODD = 3   };

#define PP_ID_SLIDERS       0xA630u
#define PP_ID_SPEED         0xA631u
#define PP_ID_SETTINGS      0xA632u
#define PP_ID_PROFILES      0xA633u
#define PP_ID_HELP          0xA634u
#define PP_ID_ABOUT         0xA635u
#define PP_ID_SCENE         0xA640u
#define PP_ID_SCENE_LAST    0xA6FFu
#define PP_SCENES_MAX       (PP_ID_SCENE_LAST - PP_ID_SCENE + 1)
#define PP_SCENE_NAME       128
#define PP_ID_BABY          0xA700u
#define PP_ID_BABY_LAST     0xA73Fu
#define PP_BABIES_MAX       (PP_ID_BABY_LAST - PP_ID_BABY + 1)

struct PpBaby { int id; void *sprite; char name[64]; };
enum PpWindow { PPW_SPEED = 0, PPW_SETTINGS, PPW_PROFILES, PPW_HELP, PPW_ABOUT };

struct PpEnv {
	PpSiteDef   site[PPS_COUNT];
	unsigned char *closetNext, *closetFirst; const unsigned char *closetStock; unsigned closetLen, closetOff, closetFrames;
	CRITICAL_SECTION *soundCs; void **closeHandleCell; unsigned soundCallOff;
	void **setTimerCell; UINT_PTR frameTimerId;
	HWND (*findMain)(void);
	bool (*sceneNow)(char *name, unsigned cap);
	bool (*sceneGo)(const char *name);
	bool (*setSpeed)(unsigned ms, char *why, unsigned cap);
	void (*redraw)(void);
	bool (*petzaHere)(void);
	int  (*diapers)(int set);
	int  (*babies)(PpBaby *out, int cap);
	bool (*babySliders)(int id, char *why, unsigned cap);
	bool (*sliders)(char *why, unsigned cap);
	void (*window)(PpWindow w);
	void (*save)(const char *key, const char *value);
	void (*warn)(const char *text);
	void (*log)(const char *fmt, ...);
	char  areaDir[MAX_PATH];
	bool  sound, caps, scenes, cd;
	bool  menuScenes, menuSliders, menuSpeed, menuSettings, menuProfiles;
	bool  setCloset, setNav, setWalk;
	int   closet;
	unsigned speedMs;
	bool  hideNav, stopWalk;
	unsigned lateMs;
};

bool petzaport_init(const PpEnv &env, char *why, unsigned cap);

PpState     pp_state(PpSiteId s);
const char *pp_state_name(PpState s);

bool pp_set(PpSiteId s, bool on, char *why, unsigned cap);

int  petzaport_fixes(void);

PpCloset pp_closet(int *next, int *first);
bool     pp_closet_set(PpCloset c, char *why, unsigned cap);

void petzaport_choices_at_load(void);
extern "C" UINT_PTR __stdcall pp_frame_timer(HWND w, UINT_PTR id, UINT ms, TIMERPROC fn);

void petzaport_arm(void);
int  petzaport_late_try(DWORD now);

enum PpChoice { PPC_NAVBAR = 0, PPC_WALK, PPC_CLOSET, PPC_SPEED, PPC_DIAPERS, PPC_COUNT };
int  petzaport_get(PpChoice c);
bool petzaport_choose(PpChoice c, int value, char *why, unsigned cap);
#define PP_SPEED_STOCK 30
#define PP_SPEED_MIN   1
#define PP_SPEED_MAX   10000

void petzaport_menu_join(HMENU popup);
void petzaport_menu_popup(HMENU opening);
bool petzaport_command(UINT id);

bool petzaport_verify(void);
void pp_sound_counts(long *left, long *notOwner);

extern "C" BOOL __stdcall pp_sound_close(HANDLE h);

void petzaport_stop(void);
