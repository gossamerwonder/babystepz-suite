#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <process.h>
#include <psapi.h>
#include <stdio.h>
#include <stdarg.h>
#include <memory>
#include <wrl.h>
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
#include "recycle.h"
#include "skin.h"
#include "pause.h"

static const wchar_t *const OWN_SKIN = L"book_skin.txt";

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

#define TOY_DLL_VERSION 0x11000000
#define SITE            L"https://babybook.example/"
#define CLASS_NAME      L"BabyBookWindow"

static HMODULE       g_self;
static std::wstring *g_game;
static HHOOK         g_key;
static volatile LONG g_open;
static HWND volatile g_wnd;
static volatile LONG g_again;
static std::wstring *g_show;
static SRWLOCK       g_showLock = SRWLOCK_INIT;
static CRITICAL_SECTION g_files;

static void say(const char *fmt, ...)
{
	char line[2400]; SYSTEMTIME t; va_list ap; DWORD wrote;
	GetLocalTime(&t);
	int n = sprintf_s(line, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
	va_start(ap, fmt); int m = _vsnprintf_s(line + n, sizeof(line) - n - 2, _TRUNCATE, fmt, ap); va_end(ap);
	n = m < 0 ? (int)strlen(line) : n + m;
	line[n++] = '\r'; line[n++] = '\n';
	HANDLE f = CreateFileW((*g_game + L"\\BabyBookWindowLog.txt").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return;
	WriteFile(f, line, n, &wrote, NULL);
	CloseHandle(f);
}

static double ms_since(LONGLONG t0)
{
	LARGE_INTEGER now, hz;
	QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
	return (now.QuadPart - t0) * 1000.0 / hz.QuadPart;
}
static LONGLONG tick() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }

static void say_memory(const char *when)
{
	MEMORYSTATUSEX m = { sizeof(m) }; PROCESS_MEMORY_COUNTERS p = { sizeof(p) };
	GlobalMemoryStatusEx(&m); GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof(p));
	say("memory %s: the game uses %u MB, and %u MB of its %u MB of addresses are free", when,
	    (unsigned)(p.PagefileUsage >> 20), (unsigned)(m.ullAvailVirtual >> 20), (unsigned)(m.ullTotalVirtual >> 20));
}

static LONGLONG      g_beatLast;
static volatile LONG g_beatWorst[2], g_beats[2];
static volatile LONG g_pageUp;

extern "C" __declspec(dllexport) void __cdecl BabyBookWindow_Open(void);

static void CALLBACK beat(HWND, UINT, UINT_PTR id, DWORD)
{
	LONG gap = (LONG)ms_since(g_beatLast), k = g_pageUp ? 1 : 0;
	g_beatLast = tick();
	if (gap > g_beatWorst[k]) g_beatWorst[k] = gap;
	g_beats[k]++;
	if (!g_open) { KillTimer(NULL, id); if (InterlockedExchange(&g_again, 0)) BabyBookWindow_Open(); }
}

static std::wstring take_show()
{
	std::wstring f;
	AcquireSRWLockExclusive(&g_showLock); g_show->swap(f); ReleaseSRWLockExclusive(&g_showLock);
	return f;
}

struct Book {
	HWND hwnd = NULL;
	ComPtr<ICoreWebView2Environment> env;
	ComPtr<ICoreWebView2Controller> ctl;
	ComPtr<ICoreWebView2> web;
	std::unique_ptr<Store> store;
	std::string skin;
	LONGLONG t0 = 0;
	bool done = false;
	unsigned photos = 0, missing = 0, changed = 0, refused = 0;
	double photoMs = 0, photoWorst = 0;

	void fail(const char *what, HRESULT hr)
	{
		say("FAILED: %s (0x%08lX)", what, (unsigned long)hr);
		const wchar_t *text = hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
			? L"The Baby Book needs Microsoft Edge WebView2, and it isn't on this PC."
			: L"The Baby Book couldn't open. BabyBookWindowLog.txt next to Babyz.exe says why.";
		MessageBoxW(hwnd, text, L"Baby Book", MB_OK | MB_ICONINFORMATION);
		DestroyWindow(hwnd);
	}

	void fit()
	{
		if (!ctl) return;
		RECT r; GetClientRect(hwnd, &r);
		ctl->put_Bounds(r);
	}

	Skin dress()
	{
		Skin k = skin_now(*g_game, OWN_SKIN); std::string now = k.json();
		if (now != skin) say("skin: %s (%s)", utf8(k.worn).c_str(), !k.own.empty() ? "the book's own" : k.skinz.empty() ? "no skins in Resource\\Skinz" : "the same as Skinz");
		skin = now;
		return k;
	}

	void look_again()
	{
		std::string had = skin;
		if (!g_pageUp || !web || (dress(), skin == had)) return;
		web->PostWebMessageAsJson(wide(skin, CP_UTF8).c_str());
	}

	void show()
	{
		if (!g_pageUp || !web) return;
		std::wstring f = take_show();
		if (!f.empty()) web->PostWebMessageAsJson(wide("{\"show\": " + quoted(f) + "}", CP_UTF8).c_str());
	}

	void answer(ICoreWebView2WebResourceRequestedEventArgs *a, int code, const std::string &body, const wchar_t *type, const wchar_t *cache = L"no-store")
	{
		ComPtr<IStream> s; ComPtr<ICoreWebView2WebResourceResponse> r;
		s.Attach(SHCreateMemStream((const BYTE *)body.data(), (UINT)body.size()));
		std::wstring head = std::wstring(L"Content-Type: ") + type + L"\r\nCache-Control: " + cache;
		env->CreateWebResourceResponse(s.Get(), code, code == 200 ? L"OK" : code == 404 ? L"Not Found" : L"Conflict", head.c_str(), &r);
		a->put_Response(r.Get());
	}

	void on_request(ICoreWebView2WebResourceRequestedEventArgs *a)
	{
		ComPtr<ICoreWebView2WebResourceRequest> q; LPWSTR raw = NULL;
		if (FAILED(a->get_Request(&q)) || FAILED(q->get_Uri(&raw))) return;
		std::wstring uri = raw; CoTaskMemFree(raw);
		if (uri.compare(0, wcslen(SITE), SITE) != 0) { say("blocked: %s", utf8(uri).c_str()); answer(a, 404, "", L"text/plain"); return; }
		uri = uri.substr(wcslen(SITE), uri.find_first_of(L"?#") - wcslen(SITE));

		std::string esc = utf8(uri), path;
		for (size_t i = 0; i < esc.size(); i++) {
			unsigned v = 0;
			if (esc[i] == '%' && i + 2 < esc.size() && sscanf_s(esc.substr(i + 1, 2).c_str(), "%2x", &v) == 1) { path += (char)v; i += 2; }
			else path += esc[i];
		}
		std::wstring p = wide(path, CP_UTF8);

		if (p.compare(0, 6, L"photo/") == 0) {
			LONGLONG t = tick();
			std::string body; std::wstring full = photo_path(*g_game, p.substr(6));
			if (full.empty() || !read_file(full, body)) { missing++; say("no such photo: %s", path.c_str()); answer(a, 404, "", L"text/plain"); return; }
			answer(a, 200, body, photo_kind(full), L"max-age=3600");
			double ms = ms_since(t);
			photos++; photoMs += ms; if (ms > photoWorst) photoWorst = ms;
			return;
		}
		if (p == L"api/list") {
			LONGLONG t = tick(); Listing l;
			std::string body = list_library(*g_game, l, store->can_undo());
			answer(a, 200, body, L"application/json");
			say("list: %d photos in %d folders, read in %.0f ms (%.0f ms after the key)", l.nPhotos, l.nFolders, ms_since(t), ms_since(t0));
			return;
		}
		if (p.compare(0, 4, L"api/") == 0) {
			ComPtr<IStream> in; std::string asked; std::vector<char> b(65536); ULONG got = 0; LONGLONG t = tick(); int code = 0;
			q->get_Content(&in);
			while (in && asked.size() < 8 << 20 && SUCCEEDED(in->Read(b.data(), (ULONG)b.size(), &got)) && got) asked.append(b.data(), got);
			if (p == L"api/skin") {
				std::string body = choose_skin(*g_game, OWN_SKIN, asked, code);
				if (code == 200) dress(); else say("skin: refused: %s", body.c_str());
				answer(a, code, body, L"application/json");
				return;
			}
			say("%s:", path.c_str() + 4);
			std::string body = do_job(*store, path.substr(4), asked, code);
			if (code == 200) { changed++; say("    done in %.0f ms", ms_since(t)); } else { refused++; say("    refused: %s", body.c_str()); }
			answer(a, code, body, L"application/json");
			return;
		}
		if (p.compare(0, 6, L"skins/") == 0) {
			std::string body; const wchar_t *type = NULL;
			if (skin_file(*g_game, p.substr(6), body, type)) answer(a, 200, body, type); else answer(a, 404, "", L"text/plain");
			return;
		}
		const wchar_t *name = p.empty() ? L"INDEX.HTML" : p.c_str();
		HRSRC res = FindResourceW(g_self, name, L"BOOKPAGE");
		if (!res) { answer(a, 404, "", L"text/plain"); return; }
		std::string body((const char *)LockResource(LoadResource(g_self, res)), SizeofResource(g_self, res));
		if (ends_with(name, L".html")) {
			Skin k = dress(); std::wstring f = take_show();
			body = k.dress(body, f.empty() ? "" : " data-show=\"" + in_attribute(utf8(f)) + "\"");
		}
		answer(a, 200, body, ends_with(name, L".css") ? L"text/css" : ends_with(name, L".js") ? L"text/javascript" : L"text/html");
	}

	HRESULT on_controller(HRESULT hr, ICoreWebView2Controller *c)
	{
		EventRegistrationToken tok; ComPtr<ICoreWebView2Settings> set; ComPtr<ICoreWebView2Settings3> set3; ComPtr<ICoreWebView2Settings8> set8;
		if (done) { if (c) c->Close(); return S_OK; }
		if (FAILED(hr) || !c) { fail("the page area could not be made", hr); return S_OK; }
		ctl = c;
		if (FAILED(hr = ctl->get_CoreWebView2(&web))) { fail("get_CoreWebView2", hr); return S_OK; }
		say("page area ready, %.0f ms after the key", ms_since(t0));
		web->get_Settings(&set);
		set->put_AreDevToolsEnabled(FALSE); set->put_AreDefaultContextMenusEnabled(FALSE); set->put_IsStatusBarEnabled(FALSE); set->put_IsZoomControlEnabled(FALSE);
		if (SUCCEEDED(set.As(&set3))) set3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
		if (SUCCEEDED(set.As(&set8))) set8->put_IsReputationCheckingRequired(FALSE);

		web->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
		web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
			[this](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *a) { on_request(a); return S_OK; }).Get(), &tok);
		web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
			[](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *a) {
				LPWSTR u = NULL;
				if (FAILED(a->get_Uri(&u)) || wcsncmp(u, SITE, wcslen(SITE)) != 0) { a->put_Cancel(TRUE); say("stayed on the book instead of going to %s", u ? utf8(u).c_str() : "?"); }
				CoTaskMemFree(u);
				return S_OK;
			}).Get(), &tok);
		web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
			[](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *a) { return a->put_Handled(TRUE); }).Get(), &tok);
		web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
			[this](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *a) {
				BOOL ok = FALSE; COREWEBVIEW2_WEB_ERROR_STATUS why; a->get_IsSuccess(&ok); a->get_WebErrorStatus(&why);
				if (ok) { g_pageUp = 1; say("PAGE UP, %.0f ms after the key; the game's longest pause meanwhile: %ld ms (%ld beats)", ms_since(t0), g_beatWorst[0], g_beats[0]); say_memory("with the page up"); show(); }
				else say("the page did not load (web error %d)", (int)why);
				return S_OK;
			}).Get(), &tok);
		web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
			[this](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *a) {
				COREWEBVIEW2_PROCESS_FAILED_KIND k; a->get_ProcessFailedKind(&k);
				say("a WebView2 process stopped (kind %d); the game is not affected", (int)k);
				if (k == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) PostMessageW(hwnd, WM_CLOSE, 0, 0);
				else if (k == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) web->Reload();
				return S_OK;
			}).Get(), &tok);
		fit();
		if (FAILED(hr = web->Navigate(SITE))) { fail("Navigate", hr); return S_OK; }
		if (GetFocus() == hwnd) ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
		return S_OK;
	}

	void start()
	{
		wchar_t data[MAX_PATH]; LPWSTR ver = NULL;
		GetAvailableCoreWebView2BrowserVersionString(NULL, &ver);
		say("WebView2 on this PC: %s", ver ? utf8(ver).c_str() : "none");
		CoTaskMemFree(ver);
		ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\BabyBookWindow", data, MAX_PATH);
		auto opt = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
		HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(NULL, data, opt.Get(),
			Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT hr, ICoreWebView2Environment *e) {
				if (done) return S_OK;
				if (FAILED(hr) || !e) { fail("WebView2 did not start", hr); return S_OK; }
				env = e;
				say("WebView2 started, %.0f ms after the key", ms_since(t0));
				hr = env->CreateCoreWebView2Controller(hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
					[this](HRESULT hr, ICoreWebView2Controller *c) { return on_controller(hr, c); }).Get());
				if (FAILED(hr)) fail("CreateCoreWebView2Controller", hr);
				return S_OK;
			}).Get());
		if (FAILED(hr)) fail("CreateCoreWebView2EnvironmentWithOptions", hr);
	}

	void stop()
	{
		done = true;
		if (ctl) ctl->Close();
		web.Reset(); ctl.Reset(); env.Reset();
	}
};

static LRESULT CALLBACK book_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	Book *b = (Book *)GetWindowLongPtrW(h, GWLP_USERDATA);
	if (b) switch (m) {
	case WM_SIZE:
		if (b->ctl) b->ctl->put_IsVisible(w != SIZE_MINIMIZED);
		b->fit();
		return 0;
	case WM_MOVE:
		if (b->ctl) b->ctl->NotifyParentWindowPositionChanged();
		return 0;
	case WM_TIMER:
		b->look_again();
		return 0;
	case WM_APP:
		b->show();
		return 0;
	case WM_SETFOCUS:
		if (b->ctl) b->ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
		return 0;
	case WM_DPICHANGED: {
		const RECT *r = (const RECT *)l;
		SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
		return 0; }
	case WM_CLOSE: say("closing"); break;
	case WM_DESTROY:
		g_wnd = NULL;
		pause::let_go();
		b->stop();
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

struct Start { LONGLONG t0; POINT near_; };

static void tidy()
{
	int stayed = 0; LONGLONG t = tick(); int went = empty_deleted(*g_game, stayed);
	if (went || stayed) say("%d deleted photo(s) or folder(s) went to the Recycle Bin in %.0f ms%s", went, ms_since(t), stayed ? "; some could not, and wait in BabyPix\\.deleted" : "");
}

static unsigned __stdcall tidy_thread(void *)
{
	EnterCriticalSection(&g_files);
	if (SUCCEEDED(OleInitialize(NULL))) { tidy(); OleUninitialize(); }
	LeaveCriticalSection(&g_files);
	return 0;
}

static unsigned __stdcall book_thread(void *arg)
{
	Start s = *(Start *)arg; delete (Start *)arg;
	EnterCriticalSection(&g_files);
	HRESULT com = OleInitialize(NULL);
	DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	Book b; b.t0 = s.t0;
	b.store = std::make_unique<Store>(*g_game);
	b.store->recover();
	{
		wchar_t exe[MAX_PATH]; WORD icon = 0; GetModuleFileNameW(NULL, exe, MAX_PATH);
		WNDCLASSEXW c = { sizeof(c) };
		c.lpfnWndProc = book_proc; c.hInstance = g_self; c.lpszClassName = CLASS_NAME; c.hCursor = LoadCursorW(NULL, IDC_ARROW);
		c.hIcon = ExtractAssociatedIconW(g_self, exe, &icon); c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
		RegisterClassExW(&c);

		HMONITOR mon = MonitorFromPoint(s.near_, MONITOR_DEFAULTTONEAREST); MONITORINFO mi = { sizeof(mi) };
		GetMonitorInfoW(mon, &mi);
		int mw = mi.rcWork.right - mi.rcWork.left, mh = mi.rcWork.bottom - mi.rcWork.top, w = mw * 3 / 4, h = mh * 4 / 5;
		b.hwnd = CreateWindowExW(0, CLASS_NAME, L"Baby Book", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
			mi.rcWork.left + (mw - w) / 2, mi.rcWork.top + (mh - h) / 2, w, h, NULL, NULL, g_self, NULL);
		if (!b.hwnd) say("FAILED: no window (%lu)", GetLastError());
		else {
			SetWindowLongPtrW(b.hwnd, GWLP_USERDATA, (LONG_PTR)&b);
			pause::by(b.hwnd);
			g_wnd = b.hwnd; g_again = 0;
			ShowWindow(b.hwnd, SW_SHOW); SetForegroundWindow(b.hwnd);
			say("window shown, %.0f ms after the key (COM 0x%08lX, %dx%d at %u%% scaling)", ms_since(b.t0), (unsigned long)com, w, h, GetDpiForWindow(b.hwnd) * 100 / 96);
			b.start();
			SetTimer(b.hwnd, 1, 1000, NULL);
			MSG msg;
			while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
			SetWindowLongPtrW(b.hwnd, GWLP_USERDATA, 0);
			say("closed. %u photos sent to the page (%.1f ms each, slowest %.0f ms), %u not found, %u changes made, %u refused. The game's longest pause while it was open: %ld ms (%ld beats)",
			    b.photos, b.photos ? b.photoMs / b.photos : 0.0, b.photoWorst, b.missing, b.changed, b.refused, g_beatWorst[1], g_beats[1]);
		}
		g_wnd = NULL;
		pause::let_go();
		if (SUCCEEDED(com)) tidy();
	}
	SetThreadDpiAwarenessContext(was);
	if (SUCCEEDED(com)) OleUninitialize();
	say_memory("after closing");
	LeaveCriticalSection(&g_files);
	InterlockedExchange(&g_open, 0);
	return 0;
}

extern "C" __declspec(dllexport) void __cdecl BabyBookWindow_Open(void)
{
	HWND h = g_wnd;
	if (h) { if (IsIconic(h)) ShowWindowAsync(h, SW_RESTORE); SetForegroundWindow(h); return; }
	if (InterlockedCompareExchange(&g_open, 1, 0) != 0) { g_again = 1; return; }
	g_again = 0;
	say("");
	say_memory("before opening");
	g_pageUp = 0; g_beatWorst[0] = g_beatWorst[1] = g_beats[0] = g_beats[1] = 0;
	g_beatLast = tick();
	SetTimer(NULL, 0, 50, beat);
	pause::hold((*g_game + L"\\Resource\\Memoryz\\memoryz.ini").c_str());
	Start *s = new Start; s->t0 = tick();
	DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	GetCursorPos(&s->near_);
	SetThreadDpiAwarenessContext(was);
	HANDLE t = (HANDLE)_beginthreadex(NULL, 0, book_thread, s, 0, NULL);
	if (!t) { say("FAILED: no thread"); delete s; pause::let_go(); InterlockedExchange(&g_open, 0); return; }
	CloseHandle(t);
}

static LRESULT CALLBACK key_proc(int code, WPARAM w, LPARAM l)
{
	if (code == HC_ACTION && w == 'B' && !(l & (1u << 31)) && !(l & (1u << 30)) &&
	    (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
		BabyBookWindow_Open();
		return 1;
	}
	return CallNextHookEx(g_key, code, w, l);
}

static BYTE *const OLD_BOOK = (BYTE *)0x4FD25D, *const OLD_BOOK_CALLS[] = { (BYTE *)0x503094, (BYTE *)0x503339 };

static void __fastcall show_baby(void *, void *, char *baby)
{
	std::wstring name = wide(baby, CP_ACP); HWND h = g_wnd;
	say("the game put a photo in the book of %s", utf8(name).c_str());
	if (!h) return;
	AcquireSRWLockExclusive(&g_showLock); *g_show = std::wstring(SECTIONS[0]) + L"/" + name; ReleaseSRWLockExclusive(&g_showLock);
	PostMessageW(h, WM_APP, 0, 0);
}

static void call_to(BYTE *code, const BYTE *at, const void *to) { int rel = (int)((const BYTE *)to - at - 5); code[0] = 0xE8; memcpy(code + 1, &rel, 4); }

static bool take_over()
{
	BYTE code[5]; DWORD old, t;
	__try { for (BYTE *at : OLD_BOOK_CALLS) { call_to(code, at, OLD_BOOK); if (memcmp(at, code, 5) != 0) return false; } }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	for (BYTE *at : OLD_BOOK_CALLS) {
		if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
		call_to(at, at, (const void *)&show_baby);
		VirtualProtect(at, 5, old, &t); FlushInstructionCache(GetCurrentProcess(), at, 5);
	}
	return true;
}

static void boot()
{
	static bool done;
	if (done) return;
	done = true;
	say(""); say("--- Baby Book --- built " __DATE__ " " __TIME__);
	g_note = [](const std::wstring &l) { say("%s", utf8(l).c_str()); };
	if (is_dir(*g_game + L"\\" + SECTIONS[1] + L"\\" + TRASH)) { HANDLE t = (HANDLE)_beginthreadex(NULL, 0, tidy_thread, NULL, 0, NULL); if (t) CloseHandle(t); }
	g_key = SetWindowsHookExW(WH_KEYBOARD, key_proc, NULL, GetCurrentThreadId());
	say(take_over() ? "a photo put in a baby's book opens no book" : "a photo put in a baby's book still opens the old book: the code there isn't the game's own");
	if (g_key) say("ready: press Ctrl+Shift+B in the game"); else say("FAILED: no keyboard hook (%lu)", GetLastError());
}

static void attach(HMODULE h)
{
	wchar_t exe[MAX_PATH];
	g_self = h;
	GetModuleFileNameW(NULL, exe, MAX_PATH); PathRemoveFileSpecW(exe);
	g_game = new std::wstring(exe); g_show = new std::wstring;
	InitializeCriticalSection(&g_files);
}

#ifndef BABYSTEPZ_PART
extern "C" __declspec(dllexport) int __cdecl GetDLLVersion(void) { boot(); return TOY_DLL_VERSION; }
extern "C" __declspec(dllexport) void __cdecl GetLoadInfo(void) { boot(); }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID)
{
	if (reason == DLL_PROCESS_ATTACH) {
		HMODULE self;
		attach(h);
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)&DllMain, &self);
	}
	return TRUE;
}
#endif
