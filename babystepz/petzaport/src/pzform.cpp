#include "pzform.h"
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma comment(lib, "comctl32.lib")

#define VIEW_CLASS L"BabystepzPetzaView"
#define ID_FIRST   100

static void (*g_log)(const char *fmt, ...) = NULL;
void pzf_log(void (*log)(const char *fmt, ...)) { g_log = log; }

int pzf_px(const PzfWin &w, int v) { return MulDiv(v, w.dpi, 96); }

static int id_of(const PzfForm &f, int i) { return f.ctl[i].flags & PZF_DEFAULT ? IDOK : f.ctl[i].flags & PZF_CANCEL ? IDCANCEL : ID_FIRST + i; }
static int from_id(const PzfForm &f, int id) { for (int i = 0; i < f.n; i++) if (id_of(f, i) == id) return i; return -1; }
int pzf_which(const PzfWin &w, HWND h) { for (int i = 0; h && i < w.form->n; i++) if (w.ctl[i] == h) return i; return -1; }

struct Box { int x, y, w, h; };
static Box place(const PzfWin &w, int i, int cw, int ch)
{
	const PzfCtl &c = w.form->ctl[i]; Box p = { 0, 0, cw, ch }, r; int dw, dh;
	if (c.parent >= 0) p = place(w, c.parent, cw, ch);
	dw = p.w - pzf_px(w, c.parent >= 0 ? w.form->ctl[c.parent].w : w.form->cw);
	dh = p.h - pzf_px(w, c.parent >= 0 ? w.form->ctl[c.parent].h : w.form->ch);
	r.x = pzf_px(w, c.x); r.y = pzf_px(w, c.y); r.w = pzf_px(w, c.x + c.w) - r.x; r.h = pzf_px(w, c.y + c.h) - r.y;
	if (c.anchors & 4) { if (c.anchors & 1) r.w += dw; else r.x += dw; }
	if (c.anchors & 8) { if (c.anchors & 2) r.h += dh; else r.y += dh; }
	r.x += p.x; r.y += p.y;
	return r;
}
static Box frame(const PzfWin &w, int i, int cw, int ch)
{
	Box b = place(w, i, cw, ch); PzfKind k = w.form->ctl[i].kind;
	if (k == PZK_LINE_TOP) b.h = 2;
	if (k == PZK_LINE_RIGHT) { b.x += b.w - 2; b.w = 2; }
	if (k == PZK_COMBO) b.h += pzf_px(w, 13) * 8 + 2;
	if (b.w < 0) b.w = 0;
	if (b.h < 0) b.h = 0;
	return b;
}
static void layout(PzfWin &w)
{
	RECT c; GetClientRect(w.dlg, &c);
	for (int i = 0; i < w.form->n; i++) {
		const PzfCtl &k = w.form->ctl[i]; Box b;
		if (!w.ctl[i] || k.anchors == 3) continue;
		b = frame(w, i, c.right, c.bottom);
		SetWindowPos(w.ctl[i], NULL, b.x, b.y, b.w, b.h, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	InvalidateRect(w.dlg, NULL, TRUE);
}

static LRESULT CALLBACK view_proc(HWND h, UINT m, WPARAM a, LPARAM b)
{
	PzfWin *w = (PzfWin *)GetWindowLongPtrW(h, GWLP_USERDATA); int i; LRESULT r = 0;
	if (m == WM_NCCREATE) { SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)b)->lpCreateParams); return DefWindowProcW(h, m, a, b); }
	i = w ? pzf_which(*w, h) : -1;
	if (i >= 0 && w->form->ctl[i].kind != PZK_PANEL) {
		__try { if (w->hooks->view && w->hooks->view(*w, i, h, m, a, b, &r)) return r; }
		__except (EXCEPTION_EXECUTE_HANDLER) { if (g_log) g_log("petza port: exception 0x%08X drawing or using control %d of \"%ls\"", GetExceptionCode(), i, w->form->caption); if (m == WM_PAINT) ValidateRect(h, NULL); return 0; }
	} else if (m == WM_PAINT) {
		PAINTSTRUCT ps; RECT c; HDC dc = BeginPaint(h, &ps);
		GetClientRect(h, &c); FillRect(dc, &c, GetSysColorBrush(COLOR_BTNFACE)); DrawEdge(dc, &c, BDR_RAISEDINNER, BF_RECT);
		EndPaint(h, &ps);
		return 0;
	}
	return DefWindowProcW(h, m, a, b);
}
static bool view_class(HINSTANCE inst)
{
	WNDCLASSEXW c; memset(&c, 0, sizeof(c));
	c.cbSize = sizeof(c); c.style = CS_DBLCLKS; c.lpfnWndProc = view_proc; c.hInstance = inst; c.hCursor = LoadCursor(NULL, IDC_ARROW); c.lpszClassName = VIEW_CLASS;
	return RegisterClassExW(&c) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

static HFONT font_like(HFONT base, int weight, bool underline)
{
	LOGFONTW l; memset(&l, 0, sizeof(l));
	GetObjectW(base, sizeof(l), &l); l.lfWeight = weight; l.lfUnderline = underline ? TRUE : FALSE;
	return CreateFontIndirectW(&l);
}
static void fit(PzfWin &w, int i)
{
	wchar_t t[600]; RECT r; HDC dc; HGDIOBJ was;
	if (!(w.form->ctl[i].flags & PZF_AUTO) || !w.ctl[i]) return;
	GetWindowTextW(w.ctl[i], t, 600); GetWindowRect(w.ctl[i], &r);
	dc = GetDC(w.ctl[i]); was = SelectObject(dc, (HFONT)SendMessageW(w.ctl[i], WM_GETFONT, 0, 0));
	{ RECT s = { 0, 0, 0, 0 }; DrawTextW(dc, t, -1, &s, DT_CALCRECT | DT_SINGLELINE); SelectObject(dc, was); ReleaseDC(w.ctl[i], dc); SetWindowPos(w.ctl[i], NULL, 0, 0, s.right, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); }
}
static bool make_one(PzfWin &w, HINSTANCE inst, int i, int cw, int ch)
{
	const PzfCtl &c = w.form->ctl[i]; Box b = frame(w, i, cw, ch); const wchar_t *cls = L"STATIC"; DWORD st = WS_CHILD | WS_VISIBLE, ex = 0; HFONT f = w.font; void *param = NULL;
	switch (c.kind) {
	case PZK_LABEL:      st |= c.flags & PZF_AUTO ? SS_LEFTNOWORDWRAP : SS_LEFT; if (c.flags & PZF_LINK) { st |= SS_NOTIFY; f = w.link; } else if (c.flags & PZF_BOLD) f = w.bold; break;
	case PZK_CHECK:      cls = L"BUTTON"; st |= BS_AUTOCHECKBOX | WS_TABSTOP; break;
	case PZK_BUTTON:     cls = L"BUTTON"; st |= (c.flags & PZF_DEFAULT ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON) | WS_TABSTOP; break;
	case PZK_COMBO:      cls = L"COMBOBOX"; st |= CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP; break;
	case PZK_SPIN:       cls = L"EDIT"; st |= ES_AUTOHSCROLL | ES_NUMBER | WS_TABSTOP; ex = WS_EX_CLIENTEDGE; break;
	case PZK_EDIT:       cls = L"EDIT"; st |= ES_AUTOHSCROLL | WS_TABSTOP; ex = WS_EX_CLIENTEDGE; break;
	case PZK_GROUP:      cls = L"BUTTON"; st |= BS_GROUPBOX; break;
	case PZK_LINE_TOP:   st |= SS_ETCHEDHORZ; break;
	case PZK_LINE_RIGHT: st |= SS_ETCHEDVERT; break;
	case PZK_LIST:       st |= WS_TABSTOP;
	default:             cls = VIEW_CLASS; st |= WS_CLIPSIBLINGS; param = &w; break;
	}
	if (c.flags & PZF_OFF) st |= WS_DISABLED;
	w.ctl[i] = CreateWindowExW(ex, cls, c.text ? c.text : L"", st, b.x, b.y, b.w, b.h, w.dlg, (HMENU)(INT_PTR)id_of(*w.form, i), inst, param);
	if (!w.ctl[i]) return false;
	SendMessageW(w.ctl[i], WM_SETFONT, (WPARAM)f, FALSE);
	if (c.kind == PZK_LINE_TOP || c.kind == PZK_LINE_RIGHT) SetWindowPos(w.ctl[i], NULL, 0, 0, b.w, b.h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	if (c.kind == PZK_COMBO && c.items) {
		const wchar_t *s = c.items;
		while (*s) { wchar_t t[80]; int n = 0; while (*s && *s != L'\n' && n < 79) t[n++] = *s++; t[n] = 0; if (*s == L'\n') s++; SendMessageW(w.ctl[i], CB_ADDSTRING, 0, (LPARAM)t); }
	}
	if (c.kind == PZK_SPIN) {
		HWND u = CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD | WS_VISIBLE | UDS_ALIGNRIGHT | UDS_SETBUDDYINT | UDS_ARROWKEYS | UDS_NOTHOUSANDS, 0, 0, 0, 0, w.dlg, NULL, inst, NULL);
		if (!u) return false;
		SendMessageW(u, UDM_SETBUDDY, (WPARAM)w.ctl[i], 0); SendMessageW(u, UDM_SETRANGE32, (WPARAM)c.lo, (LPARAM)c.hi);
	}
	fit(w, i);
	return true;
}
static bool make_in(PzfWin &w, HINSTANCE inst, int parent, int cw, int ch)
{
	const PzfForm &f = *w.form; int t, i;
	for (t = 0; t < PZF_MAX_CTLS; t++) for (i = 0; i < f.n; i++)
		if (f.ctl[i].parent == parent && f.ctl[i].tab == t) { if (!make_in(w, inst, i, cw, ch) || !make_one(w, inst, i, cw, ch)) return false; }
	for (i = 0; i < f.n; i++)
		if (f.ctl[i].parent == parent && f.ctl[i].tab < 0) { if (!make_in(w, inst, i, cw, ch) || !make_one(w, inst, i, cw, ch)) return false; }
	return true;
}

static SIZE outer(const PzfWin &w, int cw, int ch)
{
	RECT r = { 0, 0, cw, ch }; SIZE s; const PzfForm &f = *w.form;
	AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(w.dlg, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(w.dlg, GWL_EXSTYLE));
	s.cx = r.right - r.left; s.cy = r.bottom - r.top;
	if (f.minW && s.cx < pzf_px(w, f.minW)) s.cx = pzf_px(w, f.minW);
	if (f.minH && s.cy < pzf_px(w, f.minH)) s.cy = pzf_px(w, f.minH);
	if (f.maxW && s.cx > pzf_px(w, f.maxW)) s.cx = pzf_px(w, f.maxW);
	if (f.maxH && s.cy > pzf_px(w, f.maxH)) s.cy = pzf_px(w, f.maxH);
	return s;
}
static bool start(PzfWin &w, HINSTANCE inst)
{
	SIZE s; MONITORINFO mi; HWND o = GetWindow(w.dlg, GW_OWNER); HDC dc = GetDC(NULL); int i; RECT c;
	w.dpi = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(NULL, dc);
	w.font = (HFONT)SendMessageW(w.dlg, WM_GETFONT, 0, 0);
	if (!w.font || !view_class(inst)) return false;
	w.bold = font_like(w.font, FW_BOLD, false); w.link = font_like(w.font, FW_NORMAL, true);
	s = outer(w, pzf_px(w, w.form->cw), pzf_px(w, w.form->ch));
	memset(&mi, 0, sizeof(mi)); mi.cbSize = sizeof(mi);
	GetMonitorInfoW(MonitorFromWindow(o ? o : w.dlg, MONITOR_DEFAULTTOPRIMARY), &mi);
	SetWindowTextW(w.dlg, w.form->caption);
	SetWindowPos(w.dlg, NULL, (mi.rcMonitor.left + mi.rcMonitor.right - s.cx) / 2, (mi.rcMonitor.top + mi.rcMonitor.bottom - s.cy) / 2, s.cx, s.cy, SWP_NOZORDER | SWP_NOACTIVATE);
	GetClientRect(w.dlg, &c);
	if (!make_in(w, inst, -1, c.right, c.bottom)) return false;
	for (i = 0; i < w.form->n; i++) if (w.form->ctl[i].flags & PZF_DEFAULT) SendMessageW(w.dlg, DM_SETDEFID, (WPARAM)id_of(*w.form, i), 0);
	w.loading = true; if (w.hooks->start) w.hooks->start(w); w.loading = false;
	for (HWND k = GetWindow(w.dlg, GW_CHILD); k; k = GetWindow(k, GW_HWNDNEXT))
		if ((GetWindowLongW(k, GWL_STYLE) & (WS_TABSTOP | WS_DISABLED)) == WS_TABSTOP) { SendMessageW(w.dlg, WM_NEXTDLGCTL, (WPARAM)k, TRUE); break; }
	return true;
}

void pzf_close(PzfWin &w, int result) { if (w.modal) EndDialog(w.dlg, result); else DestroyWindow(w.dlg); }

static void pressed(PzfWin &w, int i)
{
	int result = w.form->ctl[i].kind == PZK_BUTTON ? w.form->ctl[i].result : 0; HWND d = w.dlg;
	w.stay = false;
	if (w.hooks->press) w.hooks->press(w, i);
	if (result && IsWindow(d) && !w.stay) pzf_close(w, result);
}

static INT_PTR answer(HWND d, UINT m, WPARAM a, LPARAM b)
{
	PzfWin *w = (PzfWin *)GetWindowLongPtrW(d, DWLP_USER); int i;
	if (m == WM_INITDIALOG) {
		struct Pass { PzfWin *w; HINSTANCE inst; } *p = (Pass *)b;
		SetWindowLongPtrW(d, DWLP_USER, (LONG_PTR)p->w); p->w->dlg = d;
		if (!start(*p->w, p->inst)) { if (g_log) g_log("petza port: \"%ls\" could not be made (%lu)", p->w->form->caption, GetLastError()); pzf_close(*p->w, -1); }
		return FALSE;
	}
	if (!w) return FALSE;
	switch (m) {
	case WM_COMMAND:
		i = from_id(*w->form, LOWORD(a));
		if (i < 0) return TRUE;
		if (w->loading) return TRUE;
		switch (w->form->ctl[i].kind) {
		case PZK_BUTTON: if (HIWORD(a) == BN_CLICKED && (!w->ctl[i] || IsWindowEnabled(w->ctl[i]))) pressed(*w, i); return TRUE;
		case PZK_CHECK:  if (HIWORD(a) == BN_CLICKED) pressed(*w, i); return TRUE;
		case PZK_LABEL:  if (HIWORD(a) == STN_CLICKED && (w->form->ctl[i].flags & PZF_LINK)) pressed(*w, i); return TRUE;
		case PZK_COMBO:  if (HIWORD(a) == CBN_SELCHANGE) pressed(*w, i); return TRUE;
		case PZK_EDIT: case PZK_SPIN: if (HIWORD(a) == EN_CHANGE) pressed(*w, i); return TRUE;
		default: return TRUE;
		}
	case WM_CLOSE: pzf_close(*w, IDCANCEL); return TRUE;
	case WM_SIZE: if (a != SIZE_MINIMIZED && w->form->sizeable) layout(*w); return TRUE;
	case WM_GETMINMAXINFO: {
		MINMAXINFO *mm = (MINMAXINFO *)b; const PzfForm &f = *w->form;
		if (!w->dpi) return FALSE;
		if (f.minW) mm->ptMinTrackSize.x = pzf_px(*w, f.minW);
		if (f.minH) mm->ptMinTrackSize.y = pzf_px(*w, f.minH);
		if (f.maxW) mm->ptMaxTrackSize.x = pzf_px(*w, f.maxW);
		if (f.maxH) mm->ptMaxTrackSize.y = pzf_px(*w, f.maxH);
		return TRUE;
	}
	case WM_CTLCOLORSTATIC:
		i = pzf_which(*w, (HWND)b);
		if (i < 0 || !(w->form->ctl[i].flags & PZF_LINK)) return FALSE;
		SetTextColor((HDC)a, RGB(0, 0, 255)); SetBkMode((HDC)a, TRANSPARENT);
		return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);
	case WM_SETCURSOR:
		i = pzf_which(*w, (HWND)a);
		if (i < 0 || !((w->form->ctl[i].flags & PZF_LINK) || w->form->ctl[i].kind == PZK_IMAGE)) return FALSE;
		SetCursor(LoadCursor(NULL, IDC_HAND)); SetWindowLongPtrW(d, DWLP_MSGRESULT, TRUE);
		return TRUE;
	case WM_NCDESTROY:
		if (w->hooks->gone) w->hooks->gone(*w);
		if (w->bold) DeleteObject(w->bold);
		if (w->link) DeleteObject(w->link);
		SetWindowLongPtrW(d, DWLP_USER, 0);
		if (!w->modal) free(w);
		return FALSE;
	}
	return FALSE;
}
static INT_PTR CALLBACK dlg_proc(HWND d, UINT m, WPARAM a, LPARAM b)
{
	__try { return answer(d, m, a, b); }
	__except (EXCEPTION_EXECUTE_HANDLER) { if (g_log) g_log("petza port: exception 0x%08X in a PetzA window (message %04X)", GetExceptionCode(), m); return FALSE; }
}

static const DLGTEMPLATE *blank(const PzfForm &f, WORD *buf, size_t n)
{
	static const wchar_t FACE[] = L"MS Sans Serif"; DLGTEMPLATE *t = (DLGTEMPLATE *)buf; WORD *p;
	memset(buf, 0, n * sizeof(WORD));
	t->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | (f.sizeable ? WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX : DS_MODALFRAME);
	t->cx = 100; t->cy = 50;
	p = (WORD *)(t + 1); p += 3;
	*p++ = 8; memcpy(p, FACE, sizeof(FACE));
	return t;
}

int pzf_modal(HINSTANCE inst, const PzfForm &f, const PzfHooks &h, HWND owner, void *user)
{
	WORD buf[64]; PzfWin w; struct { PzfWin *w; HINSTANCE inst; } p = { &w, inst }; INT_PTR r;
	if (f.n > PZF_MAX_CTLS) return -1;
	InitCommonControls();
	memset(&w, 0, sizeof(w)); w.form = &f; w.hooks = &h; w.user = user; w.modal = true;
	r = DialogBoxIndirectParamW(inst, blank(f, buf, 64), owner, dlg_proc, (LPARAM)&p);
	if (r == -1 && g_log) g_log("petza port: \"%ls\" did not open (%lu)", f.caption, GetLastError());
	return (int)r;
}
HWND pzf_open(HINSTANCE inst, const PzfForm &f, const PzfHooks &h, HWND owner, void *user)
{
	WORD buf[64]; PzfWin *w; struct { PzfWin *w; HINSTANCE inst; } p; HWND d;
	if (f.n > PZF_MAX_CTLS || (w = (PzfWin *)calloc(1, sizeof(PzfWin))) == NULL) return NULL;
	InitCommonControls();
	w->form = &f; w->hooks = &h; w->user = user; p.w = w; p.inst = inst;
	d = CreateDialogIndirectParamW(inst, blank(f, buf, 64), owner, dlg_proc, (LPARAM)&p);
	if (!d || !IsWindow(d)) { if (g_log) g_log("petza port: \"%ls\" did not open (%lu)", f.caption, GetLastError()); return NULL; }
	ShowWindow(d, SW_SHOW);
	return d;
}

void pzf_set_text(PzfWin &w, int i, const wchar_t *t) { bool l = w.loading; w.loading = true; SetWindowTextW(w.ctl[i], t); w.loading = l; fit(w, i); }
void pzf_enable(PzfWin &w, int i, bool on) { if ((IsWindowEnabled(w.ctl[i]) != 0) != on) EnableWindow(w.ctl[i], on); }
void pzf_check(PzfWin &w, int i, bool on) { SendMessageW(w.ctl[i], BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
bool pzf_checked(PzfWin &w, int i) { return SendMessageW(w.ctl[i], BM_GETCHECK, 0, 0) == BST_CHECKED; }
void pzf_pick(PzfWin &w, int i, int item) { SendMessageW(w.ctl[i], CB_SETCURSEL, (WPARAM)item, 0); }
int  pzf_picked(PzfWin &w, int i) { return (int)SendMessageW(w.ctl[i], CB_GETCURSEL, 0, 0); }
bool pzf_number(PzfWin &w, int i, int *v)
{
	wchar_t t[32], *end; long n;
	GetWindowTextW(w.ctl[i], t, 32); n = wcstol(t, &end, 10);
	if (end == t || *end || n < w.form->ctl[i].lo || n > w.form->ctl[i].hi) return false;
	*v = (int)n;
	return true;
}
