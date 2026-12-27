#include "foreignset.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "foreignset_pins.h"

const char *const PZ_BOX_CAPTIONS[PZ_BOXES] = FS_PZ_BOX_CAPTIONS;
const char *const PZ_COMBO_FIRST[PZ_COMBOS] = FS_PZ_COMBO_FIRST;

static const char *const PZ_POPUP[] = {FS_PZ_MENU_SPEED, FS_PZ_MENU_PROFILES, NULL};
static const char PZ_SETTINGS[] = FS_PZ_MENU_SETTINGS, PZ_SPEED[] = FS_PZ_MENU_SPEED, PZ_PROFILES[] = FS_PZ_MENU_PROFILES;

static void say(char *why, unsigned cap, const char *fmt, ...)
{
	if (!why || !cap) return;
	va_list a; va_start(a, fmt); _vsnprintf_s(why, cap, _TRUNCATE, fmt, a); va_end(a);
}
static void addf(std::string &s, const char *fmt, ...)
{
	char b[600]; va_list a; va_start(a, fmt); _vsnprintf_s(b, sizeof b, _TRUNCATE, fmt, a); va_end(a);
	s += b; s += "\n";
}

static std::string menu_text(HMENU m, int pos)
{
	char b[256]; int n = GetMenuStringA(m, (UINT)pos, b, sizeof b, MF_BYPOSITION);
	return std::string(b, n > 0 ? (size_t)n : 0);
}

UINT foreign_menu_id(HMENU bar, const char *item, const char *const *alsoHas, HMENU *popupOut)
{
	if (!bar || !IsMenu(bar)) return 0;
	int n = GetMenuItemCount(bar);
	for (int i = 0; i < n; i++) {
		HMENU pop = GetSubMenu(bar, i);
		if (!pop) continue;
		int k = GetMenuItemCount(pop);
		std::vector<std::string> texts;
		for (int j = 0; j < k; j++) texts.push_back(menu_text(pop, j));
		UINT id = 0;
		for (int j = 0; j < k; j++)
			if (texts[j] == item) { UINT x = GetMenuItemID(pop, j); if (x != (UINT)-1 && x) id = x; }
		bool all = true;
		for (const char *const *a = alsoHas; a && *a && all; a++) {
			bool seen = false;
			for (auto &t : texts) if (t == *a) { seen = true; break; }
			all = seen;
		}
		if (id && all) { if (popupOut) *popupOut = pop; return id; }
	}
	return 0;
}

namespace {
struct Run {
	const Puppet *p = nullptr;
	HHOOK cbt = NULL, ret = NULL;
	HWND target = NULL;
	bool subclassed = false, activated = false, acted = false, inAct = false, revealed = false;
	UINT_PTR timer = 0;
	DWORD actedAt = 0;
	LARGE_INTEGER t0{}, freq{};
	HHOOK msgHook = NULL;
	double tMade = -1, tActivated = -1, tActStart = -1, tActEnd = -1;
	int ticks = 0, msgs = 0, slow = 0;
	double lastAt = -1, longest = 0;
	char lastWhat[96] = "", longestWhat[96] = "";
};
Run *g_run = nullptr;
const wchar_t PROP_PREV[] = L"BabystepzPuppetPrev", PROP_HIDE[] = L"BabystepzPuppetHide";
const UINT CM_ACTIVATE_ = 0xB000;

double run_ms(const Run *r)
{
	LARGE_INTEGER n;
	QueryPerformanceCounter(&n);
	return r->freq.QuadPart ? (double)(n.QuadPart - r->t0.QuadPart) * 1000.0 / (double)r->freq.QuadPart : 0;
}
std::string at_ms(double t)
{
	if (t < 0) return "never";
	char b[32]; sprintf_s(b, "+%.0f", t); return b;
}
}

static LRESULT CALLBACK hider(HWND h, UINT m, WPARAM w, LPARAM l)
{
	bool wide = IsWindowUnicode(h) != FALSE;
	WNDPROC prev = (WNDPROC)GetPropW(h, PROP_PREV);
	if (m == WM_WINDOWPOSCHANGING && GetPropW(h, PROP_HIDE)) ((WINDOWPOS *)l)->flags &= ~SWP_SHOWWINDOW;
	if (m == CM_ACTIVATE_ && g_run && g_run->target == h) g_run->activated = true;
	if (m == CM_ACTIVATE_ && g_run && g_run->target == h && g_run->tActivated < 0) g_run->tActivated = run_ms(g_run);
	if (m == WM_NCDESTROY) {
		if (prev) { if (wide) SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)prev); else SetWindowLongPtrA(h, GWLP_WNDPROC, (LONG_PTR)prev); }
		RemovePropW(h, PROP_PREV); RemovePropW(h, PROP_HIDE);
	}
	if (!prev) return wide ? DefWindowProcW(h, m, w, l) : DefWindowProcA(h, m, w, l);
	return wide ? CallWindowProcW(prev, h, m, w, l) : CallWindowProcA(prev, h, m, w, l);
}

static void run_act(Run *r)
{
	r->acted = true; r->inAct = true;
	r->tActStart = run_ms(r);
	r->p->act(r->target, r->p->ctx);
	r->tActEnd = run_ms(r);
	r->inAct = false; r->actedAt = GetTickCount();
	if (IsWindow(r->target)) PostMessageW(r->target, WM_NULL, 0, 0);
}

static void CALLBACK tick(HWND, UINT, UINT_PTR id, DWORD)
{
	Run *r = g_run;
	if (r && id == r->timer) r->ticks++;
	if (!r || id != r->timer || r->inAct) return;
	if (!r->acted) {
		if (r->activated && r->target && IsWindow(r->target)) run_act(r);
		return;
	}
	if (!r->revealed && IsWindow(r->target) && GetTickCount() - r->actedAt > 4000) {
		r->revealed = true;
		RemovePropW(r->target, PROP_HIDE);
		ShowWindow(r->target, SW_SHOW);
	}
}

static LRESULT CALLBACK cbt_proc(int code, WPARAM w, LPARAM l)
{
	Run *r = g_run;
	if (r && code == HCBT_CREATEWND && !r->target) {
		HWND h = (HWND)w;
		char cls[80] = {0};
		GetClassNameA(h, cls, sizeof cls);
		CBT_CREATEWNDW *c = (CBT_CREATEWNDW *)l;
		if (_stricmp(cls, r->p->cls) == 0 && !(c->lpcs->style & WS_CHILD)) {
			r->target = h;
			r->tMade = run_ms(r);
			c->lpcs->style &= ~WS_VISIBLE;
		}
	}
	return CallNextHookEx(NULL, code, w, l);
}

static LRESULT CALLBACK ret_proc(int code, WPARAM w, LPARAM l)
{
	Run *r = g_run;
	if (r && code == HC_ACTION) {
		CWPRETSTRUCT *c = (CWPRETSTRUCT *)l;
		if (c->hwnd == r->target && !r->subclassed && IsWindow(c->hwnd)) {
			r->subclassed = true;
			SetPropW(c->hwnd, PROP_HIDE, (HANDLE)1);
			LONG_PTR prev = IsWindowUnicode(c->hwnd) ? SetWindowLongPtrW(c->hwnd, GWLP_WNDPROC, (LONG_PTR)hider)
			                                         : SetWindowLongPtrA(c->hwnd, GWLP_WNDPROC, (LONG_PTR)hider);
			SetPropW(c->hwnd, PROP_PREV, (HANDLE)prev);
			r->timer = SetTimer(NULL, 0, 10, tick);
		}
	}
	return CallNextHookEx(NULL, code, w, l);
}

static LRESULT CALLBACK msg_proc(int code, WPARAM w, LPARAM l)
{
	Run *r = g_run;
	if (r && code == HC_ACTION && (w & PM_REMOVE)) {
		const MSG *m = (const MSG *)l;
		double now = run_ms(r);
		if (r->lastAt >= 0) {
			double gap = now - r->lastAt;
			if (gap > 100) r->slow++;
			if (gap > r->longest) { r->longest = gap; strcpy_s(r->longestWhat, r->lastWhat); }
		}
		r->lastAt = now; r->msgs++;
		char cls[48] = "";
		if (m->hwnd) GetClassNameA(m->hwnd, cls, sizeof cls);
		const char *name = m->message == WM_TIMER ? "WM_TIMER" : m->message == WM_PAINT ? "WM_PAINT" : m->message == WM_NULL ? "WM_NULL" : nullptr;
		char num[16]; sprintf_s(num, "0x%04X", m->message);
		bool ours = m->message == WM_TIMER && !m->hwnd && m->wParam == r->timer;
		sprintf_s(r->lastWhat, "%s%s%s", name ? name : num, ours ? " (ours: our clicks run inside it)" : m->hwnd ? " to " : " (thread)",
		          ours ? "" : m->hwnd ? (cls[0] ? cls : "?") : "");
	}
	return CallNextHookEx(NULL, code, w, l);
}

int puppet_run(HWND game, const Puppet &p, char *why, unsigned cap)
{
	if (g_run) { say(why, cap, "busy with another of their windows"); return -1; }
	if (!game || !IsWindow(game)) { say(why, cap, "no game window"); return -1; }
	DWORD tid = GetCurrentThreadId();
	if (GetWindowThreadProcessId(game, NULL) != tid) { say(why, cap, "not on the game window's thread"); return -1; }
	UINT id = foreign_menu_id(GetMenu(game), p.item, p.alsoHas, NULL);
	if (!id) { say(why, cap, "the menu item \"%s\" is not in the game's menu", p.item); return 0; }
	Run r;
	r.p = &p;
	QueryPerformanceFrequency(&r.freq);
	QueryPerformanceCounter(&r.t0);
	g_run = &r;
	r.cbt = SetWindowsHookExW(WH_CBT, cbt_proc, NULL, tid);
	r.ret = SetWindowsHookExW(WH_CALLWNDPROCRET, ret_proc, NULL, tid);
	if (p.timing) r.msgHook = SetWindowsHookExW(WH_GETMESSAGE, msg_proc, NULL, tid);
	if (r.cbt && r.ret) SendMessageW(game, WM_COMMAND, MAKEWPARAM(id, 0), 0);
	double tDone = run_ms(&r);
	if (r.cbt) UnhookWindowsHookEx(r.cbt);
	if (r.ret) UnhookWindowsHookEx(r.ret);
	if (r.msgHook) UnhookWindowsHookEx(r.msgHook);
	if (r.timer) KillTimer(NULL, r.timer);
	g_run = nullptr;
	if (p.timing && r.cbt && r.ret)
		addf(*p.timing, "timing \"%s\" (%s): %.0f ms; their window made %s ms, activated %s, our clicks %s..%s (%d ticks of ours), their handler "
		     "done +%.0f (%.0f ms after our clicks); %d messages, %d gaps over 100 ms, the longest %.0f ms after %s%s",
		     p.item, p.cls, tDone, at_ms(r.tMade).c_str(), at_ms(r.tActivated).c_str(), at_ms(r.tActStart).c_str(),
		     at_ms(r.tActEnd).c_str(), r.ticks, tDone, r.tActEnd >= 0 ? tDone - r.tActEnd : -1.0, r.msgs, r.slow, r.longest,
		     r.longestWhat[0] ? r.longestWhat : "(none)", r.msgHook ? "" : " (no message hook: messages not counted)");
	if (!r.cbt || !r.ret) { say(why, cap, "could not hook this thread (error %lu)", GetLastError()); return -1; }
	if (!r.acted) {
		if (r.target && IsWindow(r.target)) { RemovePropW(r.target, PROP_HIDE); ShowWindow(r.target, SW_SHOW); }
		say(why, cap, "\"%s\" did not open the %s window this expects", p.item, p.cls);
		return -1;
	}
	if (r.revealed) { say(why, cap, "the %s window did not close after its button was pressed; it is shown so it can be closed", p.cls); return -1; }
	return 1;
}

static BOOL CALLBACK collect(HWND h, LPARAM l)
{
	auto *v = (std::vector<PuppetCtl> *)l;
	PuppetCtl c;
	char b[512];
	c.h = h;
	b[0] = 0; GetClassNameA(h, b, sizeof b); c.cls = b;
	b[0] = 0; GetWindowTextA(h, b, sizeof b); c.text = b;
	c.enabled = IsWindowEnabled(h) != FALSE;
	v->push_back(c);
	return TRUE;
}
std::vector<PuppetCtl> puppet_controls(HWND w)
{
	std::vector<PuppetCtl> v;
	EnumChildWindows(w, collect, (LPARAM)&v);
	return v;
}
void puppet_click(HWND ctl)
{
	SendMessageW(GetParent(ctl), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(ctl), BN_CLICKED), (LPARAM)ctl);
}
void puppet_select(HWND combo, int index)
{
	SendMessageW(combo, CB_SETCURSEL, (WPARAM)index, 0);
	SendMessageW(GetParent(combo), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(combo), CBN_SELCHANGE), (LPARAM)combo);
}

static const PuppetCtl *find_ctl(const std::vector<PuppetCtl> &v, const char *cls, const char *text)
{
	const PuppetCtl *hit = nullptr;
	for (auto &c : v)
		if (_stricmp(c.cls.c_str(), cls) == 0 && (!text || c.text == text)) {
			if (hit) return nullptr;
			hit = &c;
		}
	return hit;
}
static std::vector<std::string> combo_items(HWND h)
{
	std::vector<std::string> v;
	int n = (int)SendMessageA(h, CB_GETCOUNT, 0, 0);
	for (int i = 0; i < n && i < 64; i++) {
		int len = (int)SendMessageA(h, CB_GETLBTEXTLEN, i, 0);
		if (len < 0 || len > 400) { v.push_back(""); continue; }
		std::string s(len + 1, '\0');
		SendMessageA(h, CB_GETLBTEXT, i, (LPARAM)&s[0]);
		s.resize(strlen(s.c_str()));
		v.push_back(s);
	}
	return v;
}
static bool checked(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }

static void vcl_end(HWND w, const std::vector<PuppetCtl> &v, const char *caption)
{
	if (const PuppetCtl *b = find_ctl(v, "TButton", caption)) puppet_click(b->h);
	else SendMessageW(w, WM_CLOSE, 0, 0);
}

namespace {
struct PzCtx {
	PzState *s;
	const PzState *want;
	const PzState *was;
	bool reset = false;
	std::string *log, *err;
	bool okPressed = false;
};
}

static void pz_settings_act(HWND w, void *vctx)
{
	PzCtx &x = *(PzCtx *)vctx;
	auto v = puppet_controls(w);
	PzState &s = *x.s;
	s.settings = true;
	for (int b = 0; b < PZ_BOXES; b++) {
		const PuppetCtl *c = find_ctl(v, "TCheckBox", PZ_BOX_CAPTIONS[b]);
		s.box[b] = PzBox();
		if (!c) { addf(s.why, "PetzA's Settings window has no check box \"%s\"", PZ_BOX_CAPTIONS[b]); continue; }
		s.box[b].found = true; s.box[b].enabled = c->enabled; s.box[b].on = checked(c->h);
	}
	std::vector<const PuppetCtl *> combos;
	for (auto &c : v) if (_stricmp(c.cls.c_str(), "TComboBox") == 0) combos.push_back(&c);
	for (int k = 0; k < PZ_COMBOS; k++) {
		s.combo[k] = PzCombo();
		const PuppetCtl *hit = nullptr; int n = 0;
		for (auto *c : combos) { auto it = combo_items(c->h); if (!it.empty() && it[0] == PZ_COMBO_FIRST[k]) { hit = c; n++; s.combo[k].items = it; } }
		if (n != 1) { addf(s.why, "PetzA's Settings window has %d drop-downs starting \"%s\" (want 1)", n, PZ_COMBO_FIRST[k]); s.combo[k].items.clear(); continue; }
		s.combo[k].found = true; s.combo[k].enabled = hit->enabled; s.combo[k].sel = (int)SendMessageW(hit->h, CB_GETCURSEL, 0, 0);
	}
	const PuppetCtl *reset = find_ctl(v, "TButton", FS_PZ_RESET);
	s.resetFound = reset != nullptr;

	if (x.reset && reset) {
		puppet_click(reset->h);
		addf(*x.log, "PetzA: pressed \"%s\"", FS_PZ_RESET);
		vcl_end(w, v, FS_PZ_CANCEL);
		return;
	}
	if (!x.want) { vcl_end(w, v, FS_PZ_CANCEL); return; }

	for (int b = 0; b < PZ_BOXES; b++) {
		if (x.want->box[b].on == x.was->box[b].on) continue;
		const PuppetCtl *c = find_ctl(v, "TCheckBox", PZ_BOX_CAPTIONS[b]);
		if (!c || !c->enabled) { addf(*x.err, "PetzA: \"%s\" is %s; not changed", PZ_BOX_CAPTIONS[b], c ? "greyed out in its window" : "not in its window"); continue; }
		if (checked(c->h) != x.want->box[b].on) puppet_click(c->h);
		if (checked(c->h) != x.want->box[b].on) addf(*x.err, "PetzA: clicking \"%s\" did not change it", PZ_BOX_CAPTIONS[b]);
		else addf(*x.log, "PetzA: \"%s\" %s", PZ_BOX_CAPTIONS[b], x.want->box[b].on ? "on" : "off");
	}
	for (int k = 0; k < PZ_COMBOS; k++) {
		if (x.want->combo[k].sel == x.was->combo[k].sel) continue;
		const PuppetCtl *hit = nullptr;
		for (auto &c : v) if (_stricmp(c.cls.c_str(), "TComboBox") == 0) { auto it = combo_items(c.h); if (!it.empty() && it[0] == PZ_COMBO_FIRST[k]) hit = &c; }
		int n = hit ? (int)SendMessageW(hit->h, CB_GETCOUNT, 0, 0) : 0;
		if (!hit || !hit->enabled || x.want->combo[k].sel < 0 || x.want->combo[k].sel >= n) {
			addf(*x.err, "PetzA: the drop-down starting \"%s\" can't be set", PZ_COMBO_FIRST[k]); continue;
		}
		puppet_select(hit->h, x.want->combo[k].sel);
		addf(*x.log, "PetzA: drop-down \"%s\"... -> item %d", PZ_COMBO_FIRST[k], x.want->combo[k].sel);
	}
	if (const PuppetCtl *ok = find_ctl(v, "TButton", FS_PZ_OK)) { puppet_click(ok->h); x.okPressed = true; }
	else { addf(*x.err, "PetzA's Settings window has no Ok button; closed unchanged"); SendMessageW(w, WM_CLOSE, 0, 0); }
}

namespace {
struct SpeedCtx { PzState *s; int want = -1; bool pressDefault = false; std::string *log, *err; bool done = false; };
}
static void pz_speed_act(HWND w, void *vctx)
{
	SpeedCtx &x = *(SpeedCtx *)vctx;
	auto v = puppet_controls(w);
	const PuppetCtl *spin = find_ctl(v, FS_PZ_SPEED_SPIN, nullptr);
	if (!spin) { addf(x.s->why, "PetzA's game speed window has no speed box"); vcl_end(w, v, FS_PZ_SPEED_CANCEL); return; }
	x.s->speedFound = true;
	x.s->speed = atoi(spin->text.c_str());
	if (x.pressDefault) {
		if (const PuppetCtl *d = find_ctl(v, "TButton", FS_PZ_SPEED_DEFAULT)) { puppet_click(d->h); x.done = true; return; }
		addf(*x.err, "PetzA's game speed window has no %s button", FS_PZ_SPEED_DEFAULT); vcl_end(w, v, FS_PZ_SPEED_CANCEL); return;
	}
	if (x.want < 0) { vcl_end(w, v, FS_PZ_SPEED_CANCEL); return; }
	char b[24]; sprintf_s(b, "%d", x.want);
	SetWindowTextA(spin->h, b);
	if (const PuppetCtl *ok = find_ctl(v, "TButton", FS_PZ_SPEED_OK)) { puppet_click(ok->h); x.done = true; addf(*x.log, "PetzA: game speed %d", x.want); }
	else { addf(*x.err, "PetzA's game speed window has no Ok button; closed unchanged"); vcl_end(w, v, FS_PZ_SPEED_CANCEL); }
}

namespace {
struct ProfCtx { PzState *s; int want = -1; std::string *log, *err; bool done = false; };
}
static void pz_profiles_act(HWND w, void *vctx)
{
	ProfCtx &x = *(ProfCtx *)vctx;
	auto v = puppet_controls(w);
	const PuppetCtl *c = find_ctl(v, "TCheckBox", FS_PZ_PROFILES);
	if (!c) { addf(x.s->why, "PetzA's Profiles window has no \"Enable profiles\""); SendMessageW(w, WM_CLOSE, 0, 0); return; }
	x.s->profilesFound = true;
	x.s->profiles = checked(c->h);
	if (x.want >= 0 && (x.want != 0) != x.s->profiles) {
		puppet_click(c->h);
		if (checked(c->h) != (x.want != 0)) addf(*x.err, "PetzA: clicking \"Enable profiles\" did not change it");
		else { x.done = true; addf(*x.log, "PetzA: profiles %s", x.want ? "on" : "off"); }
		vcl_end(w, v, FS_PZ_PROFILES_OK);
		return;
	}
	SendMessageW(w, WM_CLOSE, 0, 0);
}

static bool pz_run(HWND game, const char *item, const char *cls, void (*act)(HWND, void *), void *ctx, std::string &why, std::string *log)
{
	Puppet p{item, PZ_POPUP, cls, act, ctx};
	p.timing = log;
	char b[300] = {0};
	int r = puppet_run(game, p, b, sizeof b);
	if (r != 1) addf(why, "PetzA: %s", b);
	return r == 1;
}

bool pz_read(HWND game, PzState &s, std::string &log)
{
	s = PzState();
	if (!foreign_menu_id(GetMenu(game), PZ_SETTINGS, PZ_POPUP, NULL)) { s.why = "PetzA's menu is not in the game's menu bar (is PetzA installed?)"; return false; }
	s.menu = true;
	PzCtx a; a.s = &s; a.want = nullptr; a.was = nullptr; a.log = &log; a.err = &s.why;
	pz_run(game, PZ_SETTINGS, FS_PZ_FORM_SETTINGS, pz_settings_act, &a, s.why, a.log);
	SpeedCtx g; g.s = &s; g.log = &log; g.err = &s.why;
	pz_run(game, PZ_SPEED, FS_PZ_FORM_SPEED, pz_speed_act, &g, s.why, g.log);
	ProfCtx f; f.s = &s; f.log = &log; f.err = &s.why;
	pz_run(game, PZ_PROFILES, FS_PZ_FORM_PROFILES, pz_profiles_act, &f, s.why, f.log);
	addf(log, "PetzA: read (settings %d, speed %d=%d, profiles %d=%d)%s", s.settings, s.speedFound, s.speed, s.profilesFound, s.profiles,
	     s.why.empty() ? "" : "; some parts not found");
	return true;
}

bool pz_apply(HWND game, const PzState &was, const PzState &now, std::string &log, std::string &err)
{
	size_t errs = err.size();
	bool settings = false;
	for (int b = 0; b < PZ_BOXES; b++) settings |= was.box[b].found && now.box[b].on != was.box[b].on;
	for (int k = 0; k < PZ_COMBOS; k++) settings |= was.combo[k].found && now.combo[k].sel != was.combo[k].sel;
	if (settings) {
		PzState scratch;
		PzCtx a; a.s = &scratch; a.want = &now; a.was = &was; a.log = &log; a.err = &err;
		if (pz_run(game, PZ_SETTINGS, FS_PZ_FORM_SETTINGS, pz_settings_act, &a, err, a.log) && !a.okPressed) addf(err, "PetzA: Settings not saved");
	}
	if (was.speedFound && now.speed != was.speed) {
		PzState scratch;
		SpeedCtx g; g.s = &scratch; g.want = now.speed; g.log = &log; g.err = &err;
		pz_run(game, PZ_SPEED, FS_PZ_FORM_SPEED, pz_speed_act, &g, err, g.log);
	}
	if (was.profilesFound && now.profiles != was.profiles) {
		PzState scratch;
		ProfCtx f; f.s = &scratch; f.want = now.profiles ? 1 : 0; f.log = &log; f.err = &err;
		pz_run(game, PZ_PROFILES, FS_PZ_FORM_PROFILES, pz_profiles_act, &f, err, f.log);
	}
	return err.size() == errs;
}

bool pz_reset_warnings(HWND game, std::string &log, std::string &err)
{
	PzState scratch;
	PzCtx a; a.s = &scratch; a.want = nullptr; a.was = nullptr; a.reset = true; a.log = &log; a.err = &err;
	size_t errs = err.size();
	if (!pz_run(game, PZ_SETTINGS, FS_PZ_FORM_SETTINGS, pz_settings_act, &a, err, a.log)) return false;
	if (!scratch.resetFound) addf(err, "PetzA's Settings window has no \"%s\" button", FS_PZ_RESET);
	return err.size() == errs;
}

bool pz_default_speed(HWND game, int *speed, std::string &log, std::string &err)
{
	PzState scratch;
	SpeedCtx g; g.s = &scratch; g.pressDefault = true; g.log = &log; g.err = &err;
	if (!pz_run(game, PZ_SPEED, FS_PZ_FORM_SPEED, pz_speed_act, &g, err, g.log) || !g.done) return false;
	PzState after;
	SpeedCtx r; r.s = &after; r.log = &log; r.err = &err;
	if (!pz_run(game, PZ_SPEED, FS_PZ_FORM_SPEED, pz_speed_act, &r, err, r.log) || !after.speedFound) return false;
	*speed = after.speed;
	addf(log, "PetzA: game speed back to its default, %d", after.speed);
	return true;
}
