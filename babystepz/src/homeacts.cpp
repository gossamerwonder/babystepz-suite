#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "memoryz_addrs.h"
#include "home_pins.h"
#include "bytepatch.h"
#include "homeacts.h"

#define ARM_TIMEOUT_MS   20000u
#define MAX_SNAP         512u

static HomeEnv        g_env;
static BytePatch      g_p[HOME_PART_COUNT];
static unsigned char *g_contA, *g_contB, *g_iat;
static DLGPROC        g_serialOrig;
static int            g_serial;
static volatile int   g_autoYes;
static volatile int   g_skipConfirm;

struct PartDef { const char *name; const unsigned char *stock; unsigned len, siteOff, siteLen; };
static const PartDef DEFS[HOME_PART_COUNT] = {
	{ "the last-baby refusal (DoSendBabyToGrandmasHouseDialog)", EXPECT_Home_GrandmaCheck, HM_GRANDMACHECK_LEN, HM_GRANDMA_SITE_OFF, 1 },
	{ "the pledge getter (IsValidBabyAdoptionInfo3)",            EXPECT_Home_PledgeGetter, HM_PLEDGEGETTER_LEN, HM_PLEDGE_SITE_OFF, HM_PLEDGE_SITE_LEN },
	{ "the confirm dialog's call (DoSendBabyToGrandmasHouseDialog)", EXPECT_Home_DialogCall, HM_DIALOGCALL_LEN, HM_DLG_SITE_OFF, 6 },
	{ "gate A of CheckForAdoptedBabyz (the early return)",       EXPECT_Home_GateA, HM_GATEA_LEN, HM_GATEA_SITE_OFF, HM_GATEA_SITE_LEN },
	{ "gate B of CheckForAdoptedBabyz (before the chain)",       EXPECT_Home_GateB, HM_GATEB_LEN, 0, HM_GATEB_SITE_LEN },
	{ "the serial dialog's procedure (the push before DialogBoxParamA)", EXPECT_Home_SerialProcCall, HM_SERIALPROCCALL_LEN, HM_SERIALCALL_SITE_OFF, HM_SERIALCALL_SITE_LEN },
	{ "the serial dialog's cancel guard (the jne over WM_CLOSE)",  EXPECT_Home_CancelGuard, HM_CANCELGUARD_LEN, HM_CANCEL_SITE_OFF, HM_CANCEL_SITE_LEN },
};

struct Arm {
	bool     armed;
	bool     decided;
	int      lastStage;
	int      pushedStage;
	unsigned armTick;
	bool     openSaid;
	bool     savedHave;
	unsigned char saved574;
};
static Arm g_arm;

static void lg(const char *fmt, ...)
{
	char buf[600]; va_list ap; int n;
	if (!g_env.log) return;
	va_start(ap, fmt); n = _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(buf) - 1;
	buf[n] = 0;
	g_env.log("%s", buf);
}

static bool refuse(char *why, unsigned cap, const char *fmt, ...)
{
	va_list ap;
	if (why && cap) { va_start(ap, fmt); _vsnprintf(why, cap, fmt, ap); va_end(ap); why[cap - 1] = 0; }
	return false;
}

static unsigned now(void) { return g_env.tick ? g_env.tick() : GetTickCount(); }

static bool dialog_open(void)
{
	unsigned char *s = g_env.shlCell ? *g_env.shlCell : NULL;
	return s && *(const int *)(s + OFF_Home_Shl_InterfaceActive) != 0;
}

static bool valid(unsigned char (__cdecl *f)(void)) { return f && (f() & 0xFF) != 0; }

static unsigned char *shl(void) { return g_env.shlCell ? *g_env.shlCell : NULL; }

static void reset_chain(void)
{
	unsigned char *s = shl();
	if (!s) return;
	memset(s + OFF_Home_BufA, 0, HM_BUF_LEN);
	memset(s + OFF_Home_BufB, 0, HM_BUF_LEN);
	memset(s + OFF_Home_BufC, 0, HM_BUF_LEN);
	s[OFF_Home_Shl_Pledge] = 0;
}

static void disarm(const char *why)
{
	unsigned char *s = shl();
	if (g_arm.savedHave && s) s[OFF_Home_Shl_NoQuit] = g_arm.saved574;
	reset_chain();
	g_arm.armed = false; g_arm.savedHave = false;
	lg("home: adoption by serial code ended: %s", why);
}

static void let_dialog_ask(void)
{
	unsigned char *s = shl();
	if (!s) return;
	if (!g_arm.savedHave) { g_arm.saved574 = s[OFF_Home_Shl_NoQuit]; g_arm.savedHave = true; }
	s[OFF_Home_Shl_NoQuit] = 1;
}

int home_gate_a_decide(void)
{
	int r = 0;
	__try {
		if (g_arm.armed) {
			if (!g_arm.decided && now() - g_arm.armTick > ARM_TIMEOUT_MS) disarm("the game's adoption chain was not reached in 20 seconds (more babies out than the game places?)");
			else r = 1;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
	return r;
}

static int gate_b_impl(void)
{
	int stage;
	bool quiet, v1 = false;
	if (g_arm.armed) {
		g_arm.decided = true;
		if (dialog_open()) {
			if (!g_arm.openSaid) {
				g_arm.openSaid = true;
				if (g_arm.pushedStage >= 0) lg("home: adoption by serial code: the %s dialog is open (the game's frames go on under it); nothing is decided until it is closed", g_arm.pushedStage == 0 ? "serial" : "name");
				else if (g_arm.lastStage < 0) lg("home: adoption by serial code: another dialog of the game's is open; the serial dialog is asked for once it is closed");
				else lg("home: adoption by serial code: a dialog of the game's is open; nothing is decided until it is closed");
			}
			return 1;
		}
		bool v1 = valid(g_env.isValid1), v2 = v1 && valid(g_env.isValid2);
		stage = v1 ? (v2 ? 2 : 1) : 0;
		if (stage < g_arm.lastStage) { disarm("the baby was made"); return 1; }
		if (stage == g_arm.pushedStage) { if (stage == 0) g_serial = 1; disarm("a dialog was cancelled"); return 1; }
		g_arm.lastStage = stage;
		if (stage < 2) { g_arm.pushedStage = stage; g_arm.openSaid = false; let_dialog_ask(); lg("home: adoption by serial code: the %s dialog is asked for", stage == 0 ? "serial" : "name"); }
		else { g_arm.pushedStage = -1; g_arm.openSaid = false; lg("home: adoption by serial code: serial and name given, the game makes the baby"); }
		return 0;
	}
	quiet = home_installed(HOME_CANCEL_QUIT);
	if (quiet) {
		v1 = valid(g_env.isValid1);
		if (v1) g_serial = 0;
		else if (g_serial) {
			if (dialog_open()) return 1;
			if (g_serial == 1) { g_serial = 2; lg("home: the serial dialog was cancelled: it is not asked for again until the menu's adoption (or a valid serial)"); }
			return 1;
		}
	}
	if (g_env.suppressEmpty && g_env.adoptCount && *g_env.adoptCount == 0 && !valid(g_env.isValid1)) return 1;
	if (quiet && !v1) g_serial = 1;
	return 0;
}

int home_gate_b_decide(void)
{
	int r = 0;
	__try { r = gate_b_impl(); }
	__except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
	return r;
}

static __declspec(naked) void gate_a_stub(void)
{
	__asm {
		xor   eax, eax
		mov   al, byte ptr [edx + 0x573]
		test  eax, eax
		jne   done
		push  ecx
		push  edx
		call  home_gate_a_decide
		pop   edx
		pop   ecx
		test  eax, eax
	done:
		jmp   dword ptr [g_contA]
	}
}

static __declspec(naked) void gate_b_stub(void)
{
	__asm {
		mov   eax, dword ptr [ebp - 0x14]
		and   eax, 0xff
		test  eax, eax
		jne   done
		push  ecx
		push  edx
		call  home_gate_b_decide
		pop   edx
		pop   ecx
	done:
		jmp   dword ptr [g_contB]
	}
}

static __declspec(naked) void dialog_stub(void)
{
	__asm {
		cmp   dword ptr [g_skipConfirm], 0
		jne   yes
		cmp   dword ptr [g_autoYes], 0
		je    real
	yes:
		mov   eax, 1
		ret   0x14
	real:
		mov   eax, dword ptr [g_iat]
		jmp   dword ptr [eax]
	}
}

static INT_PTR CALLBACK serial_dlgproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	INT_PTR r = g_serialOrig ? g_serialOrig(h, m, w, l) : 0;
	if (m == WM_INITDIALOG) SetDlgItemTextA(h, (int)HM_SERIAL_QUIT_ID, "Cancel");
	return r;
}

void *home_serial_dlgproc(void) { return (void *)serial_dlgproc; }

void home_internals(const void **stubA, const void **stubB, const void **stubDlg, int **autoYes, unsigned char ***iat)
{
	if (stubA) *stubA = (const void *)gate_a_stub;
	if (stubB) *stubB = (const void *)gate_b_stub;
	if (stubDlg) *stubDlg = (const void *)dialog_stub;
	if (autoYes) *autoYes = (int *)&g_autoYes;
	if (iat) *iat = &g_iat;
}

void home_reset_state(void)
{
	memset(&g_arm, 0, sizeof(g_arm));
	g_serial = 0;
	g_autoYes = 0;
}

static void jump_bytes(unsigned char *out, unsigned char op, const unsigned char *site, const void *target)
{
	int rel = (int)((const unsigned char *)target - (site + 5));
	out[0] = op;
	memcpy(out + 1, &rel, 4);
}

void home_patch_range(HomePart part, unsigned *off, unsigned *len)
{
	if (part >= HOME_PART_COUNT) { if (off) *off = 0; if (len) *len = 0; return; }
	if (off) *off = DEFS[part].siteOff;
	if (len) *len = DEFS[part].siteLen;
}

bool home_installed(HomePart part) { return part < HOME_PART_COUNT && g_p[part].installed; }

void home_set_env(const HomeEnv &env) { g_env = env; }

bool home_install(const HomeEnv &env, HomePart part, char *why, unsigned cap)
{
	BytePatch *pp; unsigned char *site; unsigned i;
	if (part >= HOME_PART_COUNT) return refuse(why, cap, "no such part");
	pp = &g_p[part];
	BytePatch &p = *pp;
	if (p.installed) return refuse(why, cap, "already installed");
	if (!env.win[part]) return refuse(why, cap, "the window of %s is missing", DEFS[part].name);
	g_env = env;
	memset(&p, 0, sizeof(p));
	p.at = env.win[part]; p.stock = DEFS[part].stock; p.len = DEFS[part].len;
	memcpy(p.wanted, DEFS[part].stock, p.len);
	site = p.at + DEFS[part].siteOff;
	switch (part) {
	case HOME_GRANDMA:
		p.wanted[DEFS[part].siteOff] = 0xEB;
		break;
	case HOME_PLEDGE: {
		static const unsigned char yes[6] = { 0x31, 0xC0, 0xB0, 0x01, 0x90, 0x90 };
		memcpy(p.wanted + DEFS[part].siteOff, yes, 6);
		break; }
	case HOME_DIALOG:
		g_iat = *(unsigned char *const *)(DEFS[part].stock + DEFS[part].siteOff + 2);
		g_skipConfirm = env.skipConfirm ? 1 : 0;
		jump_bytes(p.wanted + DEFS[part].siteOff, 0xE8, site, (const void *)dialog_stub);
		p.wanted[DEFS[part].siteOff + 5] = 0x90;
		break;
	case HOME_GATE_A:
		g_contA = site + DEFS[part].siteLen;
		jump_bytes(p.wanted + DEFS[part].siteOff, 0xE9, site, (const void *)gate_a_stub);
		for (i = 5; i < DEFS[part].siteLen; i++) p.wanted[DEFS[part].siteOff + i] = 0x90;
		break;
	case HOME_GATE_B:
		g_contB = site + DEFS[part].siteLen;
		jump_bytes(p.wanted + DEFS[part].siteOff, 0xE9, site, (const void *)gate_b_stub);
		for (i = 5; i < DEFS[part].siteLen; i++) p.wanted[DEFS[part].siteOff + i] = 0x90;
		break;
	case HOME_SERIAL_PROC: {
		unsigned a;
		if (!env.serialProc) return refuse(why, cap, "the serial dialog's own procedure is not given");
		g_serialOrig = (DLGPROC)env.serialProc;
		a = (unsigned)(UINT_PTR)serial_dlgproc;
		memcpy(p.wanted + DEFS[part].siteOff, &a, 4);
		break; }
	case HOME_CANCEL_QUIT:
		p.wanted[DEFS[part].siteOff] = 0xEB;
		break;
	default: break;
	}
	return bytepatch_install(p, why, cap);
}

bool home_holds(HomePart part, char *why, unsigned cap)
{
	if (part >= HOME_PART_COUNT) return refuse(why, cap, "no such part");
	return bytepatch_holds(g_p[part], why, cap);
}

bool home_remove(HomePart part)
{
	if (part >= HOME_PART_COUNT) return false;
	if ((part == HOME_GATE_A || part == HOME_GATE_B) && g_arm.armed) {
		__try { disarm("a gate was taken out"); }
		__except (EXCEPTION_EXECUTE_HANDLER) { g_arm.armed = false; }
	}
	return bytepatch_remove(g_p[part]);
}

bool home_adopt(char *why, unsigned cap)
{
	unsigned char *s = shl();
	if (!home_installed(HOME_GATE_A) || !home_installed(HOME_GATE_B)) return refuse(why, cap, "the adoption gates are not installed (their check, or their switch, is off: see MemoryzLog.txt)");
	if (!s) return refuse(why, cap, "the game's shell object does not exist yet");
	__try {
		if (s[OFF_Home_Shl_Flag573]) return refuse(why, cap, "a baby is being made right now; try again in a moment");
		reset_chain();
		memset(&g_arm, 0, sizeof(g_arm));
		g_serial = 0;
		g_arm.armed = true; g_arm.lastStage = -1; g_arm.pushedStage = -1; g_arm.armTick = now();
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the game's shell object cannot be read"); }
	lg("home: adoption by serial code armed: the game's adoption chain will ask for the serial within a few seconds");
	return true;
}

bool home_adoption_armed(void) { return g_arm.armed; }

int home_send_all(char *why, unsigned cap)
{
	int n, i, asked = 0;
	if (!home_installed(HOME_DIALOG)) { refuse(why, cap, "the confirm dialog's answer is not installed (see MemoryzLog.txt)"); return -1; }
	if (!g_env.sendDialog || !g_env.adoptCount) { refuse(why, cap, "the game's send function is missing"); return -1; }
	n = *g_env.adoptCount;
	if (n <= 0) { if (why && cap) { _snprintf(why, cap - 1, "there are no babyz to send"); why[cap - 1] = 0; } return 0; }
	g_autoYes = 1;
	__try {
		for (i = n - 1; i >= 0; i--) {
			if (i >= *g_env.adoptCount) continue;
			g_env.sendDialog(i, 0);
			asked++;
		}
	}
	__finally { g_autoYes = 0; }
	lg("home: send all babyz to Grandma's House: asked the game to send %d of %d (the ones in the room fly off, the others go at once)", asked, n);
	return asked;
}

typedef void *(__fastcall *Get0)(void *self, void *edx);
typedef unsigned (__fastcall *Slot0)(void *self, void *edx);
typedef void (__fastcall *RemoveAllFn)(void *clothing, void *edx, void *baby, void *vec);

struct SpecVec { void *data; int count; int cap; };

static void *room_of(void *baby)
{
	void *cur = baby; int depth;
	for (depth = 0; depth < 8 && cur; depth++) {
		void *ar = ((Get0)g_env.getInHostArea)(cur, 0);
		if (ar) return ar;
		cur = ((Get0)g_env.getInHostAlpo)(cur, 0);
	}
	return NULL;
}

static bool undress_one(void *baby)
{
	char *chrz, *clothing; SpecVec v; bool ok = false;
	chrz = *(char **)((char *)baby + OFF_Home_BabyChrz);
	if (!chrz) return false;
	clothing = *(char **)(chrz + OFF_Home_ChrzClothing);
	if (!clothing) return false;
	v.count = 0; v.cap = 0; v.data = g_env.opNew(0);
	__try {
		((RemoveAllFn)g_env.removeAll)(clothing, 0, baby, &v);
		lstrcpynA(chrz + OFF_Home_NameA, g_env.nameASrc, HM_NAME_CAP);
		lstrcpynA(chrz + OFF_Home_NameB, g_env.nameBSrc, HM_NAME_CAP);
		ok = true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
	if (v.data) g_env.opDelete(v.data);
	return ok;
}

static bool snapshot(void **snap, unsigned *n, void **here, char *why, unsigned cap)
{
	unsigned i;
	*n = 0; *here = NULL;
	__try {
		const char *ob = (const char *)g_env.oberon;
		void **data = *(void ***)(ob + OFF_Oberon_FastList + OFF_PfVector_Data);
		int cnt = *(const int *)(ob + OFF_Oberon_FastList + OFF_PfVector_Count);
		*here = *(void **)(ob + OFF_Oberon_Here);
		if (data && cnt > 0) for (i = 0; i < (unsigned)cnt && *n < MAX_SNAP; i++) snap[(*n)++] = data[i];
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return refuse(why, cap, "the game's sprite list cannot be read"); }
	if (!*here) return refuse(why, cap, "no room is being viewed");
	return true;
}

int home_undress_all(unsigned *seen, char *why, unsigned cap)
{
	void *snap[MAX_SNAP]; unsigned n = 0, i, inRoom = 0, done = 0; void *here = NULL;
	if (seen) *seen = 0;
	if (!g_env.oberon || !g_env.removeAll || !g_env.opNew || !g_env.opDelete || !g_env.getInHostArea || !g_env.getInHostAlpo) { refuse(why, cap, "the game's clothing functions are missing"); return -1; }
	if (!snapshot(snap, &n, &here, why, cap)) return -1;
	for (i = 0; i < n; i++) {
		void *sp = snap[i];
		__try {
			void **vt;
			if (!sp) continue;
			vt = *(void ***)sp;
			if (!(((Slot0)vt[g_env.vslotIsBaby])(sp, 0) & 0xFF)) continue;
			if (room_of(sp) != here) continue;
			inRoom++;
			if (undress_one(sp)) done++;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { lg("home: undress: exception 0x%08X on one sprite; skipped", GetExceptionCode()); }
	}
	if (seen) *seen = inRoom;
	lg("home: remove all clothing: %u babyz in the room, %u undressed (the clothes are not made as sprites)", inRoom, done);
	return (int)done;
}

static bool is_baby(void *sp)
{
	__try { return sp && (((Slot0)(*(void ***)sp)[g_env.vslotIsBaby])(sp, 0) & 0xFF) != 0; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool baby_row(void *sp, void *here, HomeBaby *b)
{
	__try {
		const char *n = (const char *)sp + g_env.offName; unsigned i;
		if (room_of(sp) != here) return false;
		b->id = *(const short *)((const char *)sp + g_env.offId);
		for (i = 0; i < sizeof(b->name) - 1 && n[i]; i++) b->name[i] = n[i];
		b->name[i] = 0;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static int babies_here(HomeBaby *out, void **sprites, int cap, char *why, unsigned whyCap)
{
	void *snap[MAX_SNAP]; unsigned n = 0, i; void *here = NULL; int k = 0;
	if (!g_env.oberon || !g_env.offId || !g_env.getInHostArea || !g_env.getInHostAlpo) { refuse(why, whyCap, "the game's baby functions are missing"); return -1; }
	if (!snapshot(snap, &n, &here, why, whyCap)) return -1;
	for (i = 0; i < n && k < cap; i++)
		if (is_baby(snap[i]) && baby_row(snap[i], here, &out[k])) { if (sprites) sprites[k] = snap[i]; k++; }
	return k;
}

int home_babies_here(HomeBaby *out, int cap, char *why, unsigned whyCap) { return babies_here(out, NULL, cap, why, whyCap); }

#define HERE_MAX 64
static void *baby_here(int id, HomeBaby *who, char *why, unsigned cap)
{
	HomeBaby b[HERE_MAX]; void *sp[HERE_MAX]; int n = babies_here(b, sp, HERE_MAX, why, cap), i;
	for (i = 0; i < n; i++) if (b[i].id == id) { *who = b[i]; return sp[i]; }
	if (n >= 0) refuse(why, cap, "she isn't in this room any more");
	return NULL;
}

bool home_undress_baby(int id, char *why, unsigned cap)
{
	HomeBaby b; void *sp; bool ok = false;
	if (!g_env.removeAll || !g_env.opNew || !g_env.opDelete) return refuse(why, cap, "the game's clothing functions are missing");
	if ((sp = baby_here(id, &b, why, cap)) == NULL) return false;
	__try { ok = undress_one(sp); }
	__except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
	lg("home: clothes off %s: %s", b.name, ok ? "done (they are not made as sprites)" : "the game's removal failed");
	return ok || refuse(why, cap, "%s's clothes could not be taken off", b.name);
}

static int adopted_index(int id)
{
	int i, r = -1;
	__try {
		const unsigned char *d = g_env.adopted ? *g_env.adopted : NULL;
		for (i = 0; d && r < 0 && i < *g_env.adoptCount; i++) if (*(const short *)(d + (unsigned)i * g_env.adoptedStride) == id) r = i;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
	return r;
}

bool home_send_baby(int id, char *why, unsigned cap)
{
	HomeBaby b; int at;
	if (!home_installed(HOME_DIALOG)) return refuse(why, cap, "the confirm dialog's answer is not installed (see MemoryzLog.txt)");
	if (!g_env.sendDialog || !g_env.adoptCount || !g_env.adoptedStride) return refuse(why, cap, "the game's send function is missing");
	if (!baby_here(id, &b, why, cap)) return false;
	if ((at = adopted_index(id)) < 0) return refuse(why, cap, "the game has no file of %s in Adopted Babyz", b.name);
	g_autoYes = 1;
	__try { g_env.sendDialog(at, 0); }
	__finally { g_autoYes = 0; }
	lg("home: asked the game to send %s to Grandma's House (number %d)", b.name, at);
	return true;
}

typedef void *(__fastcall *SlotP)(void *self, void *edx);
typedef unsigned (__fastcall *SlotB)(void *self, void *edx, unsigned on);

static bool yes(void *sp, unsigned slot) { return (((Slot0)(*(void ***)sp)[slot])(sp, 0) & 0xFF) != 0; }

static bool tidy_away(void *sp)
{
	if (((SlotP)(*(void ***)sp)[HM_SLOT_GRABBING])(sp, 0)) return false;
	if (!yes(sp, HM_SLOT_CLEANABLE) || yes(sp, HM_SLOT_ROOTED) || !yes(sp, HM_SLOT_PHYSICAL)) return false;
	((SlotB)(*(void ***)sp)[HM_SLOT_DELETE])(sp, 0, 1);
	return true;
}

int home_tidy_clothes(unsigned *seen, char *why, unsigned cap)
{
	void *snap[MAX_SNAP]; unsigned n = 0, i, loose = 0, done = 0, closets = 0; void *here = NULL;
	if (seen) *seen = 0;
	if (!g_env.oberon || !g_env.getInHostArea) { refuse(why, cap, "the game's sprite functions are missing"); return -1; }
	if (!snapshot(snap, &n, &here, why, cap)) return -1;
	for (i = 0; i < n; i++) {
		void *sp = snap[i];
		__try {
			if (!sp || !yes(sp, HM_SLOT_CLOT)) continue;
			if (((Get0)g_env.getInHostArea)(sp, 0) != here) continue;
			loose++;
			if (tidy_away(sp)) done++;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { lg("home: clean up clothes: exception 0x%08X on one sprite; skipped", GetExceptionCode()); }
	}
	if (done) for (i = 0; i < n; i++) {
		void *sp = snap[i];
		__try {
			if (!sp || !yes(sp, HM_SLOT_CLOSET) || ((Get0)g_env.getInHostArea)(sp, 0) != here) continue;
			((SlotB)(*(void ***)sp)[HM_SLOT_DIRTY])(sp, 0, 1);
			closets++;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { lg("home: clean up clothes: exception 0x%08X on one closet; skipped", GetExceptionCode()); }
	}
	if (seen) *seen = loose;
	lg("home: clean up clothes: %u loose piece(s) in the room, %u put away (removed, as Clean Up Toyz does), %u left (held, or not for cleaning up); %u closet(s) redrawn", loose, done, loose - done, closets);
	return (int)done;
}
