#pragma once

enum HomePart {
	HOME_GRANDMA = 0,
	HOME_PLEDGE,
	HOME_DIALOG,
	HOME_GATE_A,
	HOME_GATE_B,
	HOME_SERIAL_PROC,
	HOME_CANCEL_QUIT,
	HOME_PART_COUNT
};

struct HomeEnv {
	unsigned char *win[HOME_PART_COUNT];
	unsigned char   (__cdecl *isValid1)(void);
	unsigned char   (__cdecl *isValid2)(void);
	void            (__cdecl *sendDialog)(int index, int now);
	const int        *adoptCount;
	unsigned char  **shlCell;
	void             *removeAll;
	void             *serialProc;
	void           *(__cdecl *opNew)(unsigned);
	void            (__cdecl *opDelete)(void *);
	void             *getInHostArea;
	void             *getInHostAlpo;
	unsigned char    *oberon;
	unsigned          vslotIsBaby;
	unsigned          offId, offName;
	unsigned char   **adopted;
	unsigned          adoptedStride;
	const char       *nameASrc, *nameBSrc;
	bool              suppressEmpty;
	bool              skipConfirm;
	unsigned        (*tick)(void);
	void            (*log)(const char *fmt, ...);
};

bool home_install(const HomeEnv &env, HomePart part, char *why, unsigned cap);

void home_set_env(const HomeEnv &env);

bool home_holds(HomePart part, char *why, unsigned cap);
bool home_installed(HomePart part);

bool home_remove(HomePart part);

void home_patch_range(HomePart part, unsigned *off, unsigned *len);

bool home_adopt(char *why, unsigned cap);
bool home_adoption_armed(void);

int home_send_all(char *why, unsigned cap);

int home_undress_all(unsigned *seen, char *why, unsigned cap);

struct HomeBaby { int id; char name[64]; };
int home_babies_here(HomeBaby *out, int cap, char *why, unsigned whyCap);
bool home_undress_baby(int id, char *why, unsigned cap);
bool home_send_baby(int id, char *why, unsigned cap);

int home_tidy_clothes(unsigned *seen, char *why, unsigned cap);

int  home_gate_a_decide(void);
int  home_gate_b_decide(void);
void home_internals(const void **stubA, const void **stubB, const void **stubDlg, int **autoYes, unsigned char ***iat);
void *home_serial_dlgproc(void);
void home_reset_state(void);
