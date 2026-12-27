#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <process.h>
#include <stdio.h>
#include <stdarg.h>
#include <list>
#include <wrl.h>
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
#include "planner.h"
#include "inuse.h"
#include "../../../BabyBook-web/window/src/pause.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

#define TOY_DLL_VERSION 0x11000000
#define SITE            L"https://planner.example/"
#define CLASS_NAME      L"PlannerWindow"
#define WM_PICK         (WM_APP + 1)
#define WM_ANSWER       (WM_APP + 2)

static HMODULE       g_self;
static std::wstring *g_game;
static HHOOK         g_key;
static volatile LONG g_open;
static volatile LONG g_follow;
static HWND volatile g_wnd;
static std::string  *g_news;
static Dict<Thing>  *g_wentOut;
static Strs         *g_hidden;
static SRWLOCK       g_hiddenLock = SRWLOCK_INIT;

static void season_changed();
static void hide_rooms(Strs now) { AcquireSRWLockExclusive(&g_hiddenLock); g_hidden->swap(now); ReleaseSRWLockExclusive(&g_hiddenLock); }
static bool room_leaves(const char *path)
{
	const char *f = strrchr(path, '\\'); std::wstring file = lower(from_ansi(f ? f + 1 : path));
	AcquireSRWLockShared(&g_hiddenLock); bool yes = has(*g_hidden, file); ReleaseSRWLockShared(&g_hiddenLock);
	return yes;
}

static void say(const char *fmt, ...)
{
	char line[2400]; SYSTEMTIME t; va_list ap; DWORD wrote;
	GetLocalTime(&t);
	int n = sprintf_s(line, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
	va_start(ap, fmt); int m = _vsnprintf_s(line + n, sizeof(line) - n - 2, _TRUNCATE, fmt, ap); va_end(ap);
	n = m < 0 ? (int)strlen(line) : n + m;
	line[n++] = '\r'; line[n++] = '\n';
	HANDLE f = CreateFileW((*g_game + L"\\PlannerLog.txt").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return;
	WriteFile(f, line, n, &wrote, NULL);
	CloseHandle(f);
}
static LONGLONG tick() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static double ms_since(LONGLONG t0) { LARGE_INTEGER hz; QueryPerformanceFrequency(&hz); return (tick() - t0) * 1000.0 / hz.QuadPart; }

static std::wstring home_file() { return *g_game + L"\\Resource\\Planner\\library.txt"; }
static std::wstring home_now() { std::string s; return exists(home_file()) && read_file(home_file(), s) ? wide(trimmed(s), CP_UTF8) : L""; }
static std::wstring own_home() { return *g_game + L"\\Resource\\Planner\\Library"; }
static bool is_home(const std::wstring &p) { return is_dir(p + L"\\Filez\\ContentProfiles"); }

static Strs found_homes()
{
	Strs out; std::wstring up = *g_game;
	for (int i = 0; i < 3 && up.size() > 3; i++) {
		up = dir_of(up);
		for (const auto &f : look_in(up)) if (f.dir && is_home(up + L"\\" + f.name)) out.push_back(up + L"\\" + f.name);
	}
	return out;
}
static void set_home(const std::wstring &p) { make_dirs(dir_of(home_file())); replace_file(home_file(), utf8(p) + "\r\n"); say("the things are kept in %s", utf8(p).c_str()); }

static const wchar_t *const OWN_SKIN = L"planner_skin.txt";

struct Window {
	enum { CHOOSE, READING, READY };
	HWND hwnd = NULL; ComPtr<ICoreWebView2Environment> env; ComPtr<ICoreWebView2Controller> ctl; ComPtr<ICoreWebView2> web;
	volatile LONG state = CHOOSE, quit = 0; Planner *volatile store = nullptr; HANDLE reader = NULL;
	std::wstring home, why; std::string palette, skin; LONGLONG t0 = 0;
	bool picking = false, done = false, up = false; unsigned pictures = 0, changed = 0, refused = 0;

	struct Ask {
		ComPtr<ICoreWebView2WebResourceRequestedEventArgs> a; ComPtr<ICoreWebView2Deferral> later; std::string path, asked, body = "{}"; int code = 404;
		const wchar_t *type = L"application/json", *cache = L"no-store";
	};
	std::list<Ask> asks;
	std::deque<Ask *> todo; SRWLOCK lock = SRWLOCK_INIT;
	HANDLE more = CreateEventW(NULL, FALSE, FALSE, NULL), worker = NULL;
	~Window() { CloseHandle(more); }

	static unsigned __stdcall work(void *arg)
	{
		Window &w = *(Window *)arg;
		while (WaitForSingleObject(w.more, INFINITE) == WAIT_OBJECT_0 && !w.quit) for (Ask *q; (q = w.next()) != nullptr;) {
			bool was = w.picking;
			w.run(*q);
			PostMessageW(w.hwnd, WM_ANSWER, 0, (LPARAM)q);
			if (w.picking && !was) PostMessageW(w.hwnd, WM_PICK, 0, 0);
		}
		return 0;
	}
	Ask *next()
	{
		Ask *q = nullptr;
		AcquireSRWLockExclusive(&lock); if (!todo.empty() && !quit) { q = todo.front(); todo.pop_front(); } ReleaseSRWLockExclusive(&lock);
		return q;
	}
	void ask(const std::string &path, const std::string &asked, ICoreWebView2WebResourceRequestedEventArgs *a = nullptr)
	{
		asks.emplace_back(); Ask &q = asks.back(); q.path = path; q.asked = asked;
		if (a) { q.a = a; a->GetDeferral(&q.later); }
		AcquireSRWLockExclusive(&lock); todo.push_back(&q); ReleaseSRWLockExclusive(&lock);
		SetEvent(more);
	}
	void answered(Ask *q)
	{
		for (auto i = asks.begin(); i != asks.end(); ++i) if (&*i == q) {
			if (q->a && env) { answer(q->a.Get(), q->code, q->body, q->type, q->cache); if (q->later) q->later->Complete(); }
			asks.erase(i);
			return;
		}
	}
	void end_work() { quit = 1; SetEvent(more); if (worker) { WaitForSingleObject(worker, INFINITE); CloseHandle(worker); worker = NULL; } }
	std::string progress()
	{
		AcquireSRWLockShared(&lock); Planner *p = store; LONG n = p ? p->progress : 0, of = p ? p->progressOf : 0; ReleaseSRWLockShared(&lock);
		return "[" + std::to_string(n) + ", " + std::to_string(of) + "]";
	}

	static unsigned __stdcall read_all(void *arg)
	{
		Window &w = *(Window *)arg; LONGLONG t = tick(); LONG now = CHOOSE;
		try {
			w.store = new Planner(*g_game, w.home);
			try { w.store->palette = game_palette(*g_game + L"\\Babyz.exe"); } catch (const BadFile &) {} catch (DiskError) {}
			w.store->read[0] = w.store->read[1] = w.store->read[2] = true;
			w.store->wentOut = *g_wentOut;
			if (w.quit) w.store->stopReading = 1;
			w.store->scan();
			hide_rooms(w.store->leaving_rooms());
			say("%u things, read in %.0f ms", (unsigned)w.store->count(), ms_since(t));
			now = READY;
		}
		catch (const Refused &e) { w.why = e.why; } catch (DiskError) { w.why = L"Windows won't let the planner write in that folder."; } catch (Planner::Cut) { say("closed while reading"); }
		catch (const std::exception &e) { w.why = L"That folder can't be read."; say("reading failed: %s", e.what()); }
		InterlockedExchange(&w.state, now);
		return 0;
	}
	void let_go() { if (store) *g_wentOut = store->wentOut; AcquireSRWLockExclusive(&lock); delete store; store = nullptr; ReleaseSRWLockExclusive(&lock); }
	void end_reader() { if (reader) { WaitForSingleObject(reader, INFINITE); CloseHandle(reader); reader = NULL; } }
	void read(const std::wstring &from)
	{
		end_reader();
		let_go(); home = from; why.clear(); state = READING;
		reader = (HANDLE)_beginthreadex(NULL, 0, read_all, this, 0, NULL);
		if (!reader) { state = CHOOSE; why = L"The planner couldn't start reading."; }
	}

	std::string list()
	{
		if (state == READING) { Planner *p = store; return "{\"reading\": [" + std::to_string(p ? p->progress : 0) + ", " + std::to_string(p ? p->progressOf : 0) + "]}"; }
		if (state == CHOOSE) return choices();
		store->scan();
		std::string s = store->listing(), news;
		news.swap(*g_news);
		s.pop_back();
		return s + ", \"home\": " + quoted(home) + ", \"news\": " + (news.empty() ? "null" : news) + "}";
	}
	std::string choices() { return "{\"choose\": {\"found\": " + quoted_list(found_homes()) + ", \"own\": " + quoted(own_home()) + ", \"now\": " + quoted(home) + ", \"why\": " + quoted(why) + ", \"picking\": " + (picking ? "true" : "false") + "}}"; }

	std::string library(const std::string &body, int &code)
	{
		code = 200;
		try {
			J a = JsonText(body).value(); std::wstring how = a[L"how"].str(), p = a[L"path"].str();
			if (how == L"pick") { picking = true; why.clear(); }
			else if (how == L"own") { make_dirs(own_home() + L"\\Filez\\ContentProfiles"); set_home(own_home()); read(own_home()); }
			else if (how == L"found" && has(found_homes(), p)) { set_home(p); read(p); }
			return choices();
		} catch (BadJson) {} catch (DiskError) {}
		code = 409;
		return "{\"error\": \"Windows wouldn't allow that.\"}";
	}
	void pick()
	{
		ComPtr<IFileOpenDialog> d; ComPtr<IShellItem> i; FILEOPENDIALOGOPTIONS o; LPWSTR s = NULL; std::wstring p;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))) && SUCCEEDED(d->GetOptions(&o))) {
			d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM); d->SetTitle(L"Petz EZ Loader's folder");
			if (d->Show(hwnd) == S_OK && SUCCEEDED(d->GetResult(&i)) && SUCCEEDED(i->GetDisplayName(SIGDN_FILESYSPATH, &s))) { p = s; CoTaskMemFree(s); }
		}
		ask("picked", utf8(p));
	}
	void picked(std::wstring p)
	{
		if (!p.empty()) {
			for (int n = 0; n < 2 && !is_home(p) && dir_of(p).size() > 3; n++) if (is_home(dir_of(p)) || is_home(dir_of(dir_of(p)))) p = dir_of(p);
			if (is_home(p)) try { set_home(p); read(p); } catch (DiskError) { why = L"Windows wouldn't allow that."; }
			else why = L"That isn't Petz EZ Loader's folder: there is no Filez\\ContentProfiles in it.";
		}
		picking = false;
	}

	void fail(const char *what, HRESULT hr)
	{
		say("FAILED: %s (0x%08lX)", what, (unsigned long)hr);
		MessageBoxW(hwnd, hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? L"The Planner needs Microsoft Edge WebView2, and it isn't on this PC."
			: L"The Planner couldn't open. PlannerLog.txt next to Babyz.exe says why.", L"Planner", MB_OK | MB_ICONINFORMATION);
		DestroyWindow(hwnd);
	}
	void fit() { if (ctl) { RECT r; GetClientRect(hwnd, &r); ctl->put_Bounds(r); } }
	void look_again()
	{
		std::string now = skin_now(*g_game, OWN_SKIN).json();
		if (!up || !web || now == skin) return;
		skin = now;
		web->PostWebMessageAsJson(wide(skin, CP_UTF8).c_str());
	}

	void answer(ICoreWebView2WebResourceRequestedEventArgs *a, int code, const std::string &body, const wchar_t *type = L"application/json", const wchar_t *cache = L"no-store")
	{
		ComPtr<IStream> s; ComPtr<ICoreWebView2WebResourceResponse> r;
		s.Attach(SHCreateMemStream((const BYTE *)body.data(), (UINT)body.size()));
		env->CreateWebResourceResponse(s.Get(), code, code == 200 ? L"OK" : code == 404 ? L"Not Found" : L"Conflict", (std::wstring(L"Content-Type: ") + type + L"\r\nCache-Control: " + cache).c_str(), &r);
		a->put_Response(r.Get());
	}
	void on_request(ICoreWebView2WebResourceRequestedEventArgs *a)
	{
		ComPtr<ICoreWebView2WebResourceRequest> q; LPWSTR raw = NULL;
		if (FAILED(a->get_Request(&q)) || FAILED(q->get_Uri(&raw))) return;
		std::wstring uri = raw; CoTaskMemFree(raw);
		if (!starts(uri, SITE)) { say("blocked: %s", utf8(uri).c_str()); answer(a, 404, "{}"); return; }
		std::string esc = utf8(uri.substr(wcslen(SITE), uri.find_first_of(L"?#") - wcslen(SITE))), path;
		for (size_t i = 0; i < esc.size(); i++) {
			unsigned v = 0;
			if (esc[i] == '%' && i + 2 < esc.size() && sscanf_s(esc.substr(i + 1, 2).c_str(), "%2x", &v) == 1) { path += (char)v; i += 2; } else path += esc[i];
		}
		if (path.compare(0, 8, "picture/") == 0 || path == "api/list") { ask(path, "", a); return; }
		try { serve(a, q.Get(), path); }
		catch (const std::exception &e) { say("%s: %s", path.c_str(), e.what()); answer(a, 409, "{\"error\": \"That didn't work.\"}"); }
	}
	void run(Ask &q)
	{
		try { job(q); }
		catch (const Refused &) { q.code = 404; q.body = "{}"; } catch (const BadFile &) { q.code = 404; q.body = "{}"; } catch (Planner::Cut) {} catch (DiskError) { q.code = 409; q.body = "{\"error\": \"Windows wouldn't allow that.\"}"; }
		catch (const std::exception &e) { say("%s: %s", q.path.c_str(), e.what()); q.code = 409; q.body = "{\"error\": \"That didn't work.\"}"; }
	}
	void job(Ask &q)
	{
		if (q.path == "picked") { picked(wide(q.asked, CP_UTF8)); return; }
		if (q.path == "api/list") { q.body = list(); q.code = 200; return; }
		if (q.path.compare(0, 8, "picture/") == 0) {
			if (state != READY) return;
			if (palette.empty()) palette = game_palette(*g_game + L"\\Babyz.exe");
			std::string b = store->picture_of(wide(q.path.substr(8), CP_UTF8), palette, q.type);
			pictures++;
			q.code = b.empty() ? 404 : 200; q.body.swap(b); q.cache = L"max-age=86400";
			return;
		}
		std::string what = q.path.substr(4); LONGLONG t = tick();
		q.code = 409;
		if (what == "library") { q.body = library(q.asked, q.code); return; }
		if (state != READY) { q.body = "{\"error\": \"The planner is still reading your things.\"}"; return; }
		say("%s:", what.c_str());
		if (!(store->live = inuse::ask(store->busy))) say("    (Babyz didn't say what is in use, so whatever leaves waits for its next start)");
		q.body = planner_job(*store, what, q.asked, q.code);
		store->progressOf = 0;
		hide_rooms(store->leaving_rooms());
		if (q.code == 200) { changed++; say("    done in %.0f ms", ms_since(t)); } else { refused++; say("    refused: %s", q.body.c_str()); }
	}
	void serve(ICoreWebView2WebResourceRequestedEventArgs *a, ICoreWebView2WebResourceRequest *q, const std::string &path)
	{
		if (path == "api/progress") { answer(a, 200, progress()); return; }
		if (path.compare(0, 4, "api/") == 0) {
			ComPtr<IStream> in; std::string asked, body; std::vector<char> b(65536); ULONG got = 0; int code = 409;
			q->get_Content(&in);
			while (in && asked.size() < 8 << 20 && SUCCEEDED(in->Read(b.data(), (ULONG)b.size(), &got)) && got) asked.append(b.data(), got);
			if (path != "api/skin") { ask(path, asked, a); return; }
			body = choose_skin(*g_game, OWN_SKIN, asked, code); say("skin chosen: %s -> %d %s", asked.substr(0, 60).c_str(), code, body.substr(0, 90).c_str());
			answer(a, code, body);
			return;
		}
		if (path.compare(0, 6, "skins/") == 0) {
			std::string body; const wchar_t *type = NULL;
			if (skin_file(*g_game, wide(path.substr(6), CP_UTF8), body, type)) answer(a, 200, body, type); else answer(a, 404, "{}");
			return;
		}
		std::wstring name = path.empty() ? L"INDEX.HTML" : wide(path, CP_UTF8);
		HRSRC res = FindResourceW(g_self, name.c_str(), L"PLANNERPAGE");
		if (!res) { answer(a, 404, "{}"); return; }
		std::string body((const char *)LockResource(LoadResource(g_self, res)), SizeofResource(g_self, res));
		if (ends_with(name, L".html")) { Skin k = skin_now(*g_game, OWN_SKIN); skin = k.json(); body = k.dress(body); }
		answer(a, 200, body, ends_with(name, L".css") ? L"text/css" : ends_with(name, L".js") ? L"text/javascript" : L"text/html");
	}

	HRESULT on_controller(HRESULT hr, ICoreWebView2Controller *c)
	{
		EventRegistrationToken tok; ComPtr<ICoreWebView2Settings> set; ComPtr<ICoreWebView2Settings3> set3; ComPtr<ICoreWebView2Settings8> set8;
		if (done) { if (c) c->Close(); return S_OK; }
		if (FAILED(hr) || !c) { fail("the page area could not be made", hr); return S_OK; }
		ctl = c;
		if (FAILED(hr = ctl->get_CoreWebView2(&web))) { fail("get_CoreWebView2", hr); return S_OK; }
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
				if (FAILED(a->get_Uri(&u)) || wcsncmp(u, SITE, wcslen(SITE)) != 0) a->put_Cancel(TRUE);
				CoTaskMemFree(u);
				return S_OK;
			}).Get(), &tok);
		web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *a) { return a->put_Handled(TRUE); }).Get(), &tok);
		web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
			[this](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *a) {
				BOOL ok = FALSE; COREWEBVIEW2_WEB_ERROR_STATUS e; a->get_IsSuccess(&ok); a->get_WebErrorStatus(&e);
				if (ok) { up = true; say("PAGE UP, %.0f ms after the key", ms_since(t0)); } else say("the page did not load (web error %d)", (int)e);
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
		wchar_t data[MAX_PATH];
		ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\PlannerWindow", data, MAX_PATH);
		auto opt = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
		HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(NULL, data, opt.Get(),
			Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT hr, ICoreWebView2Environment *e) {
				if (done) return S_OK;
				if (FAILED(hr) || !e) { fail("WebView2 did not start", hr); return S_OK; }
				env = e;
				hr = env->CreateCoreWebView2Controller(hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([this](HRESULT hr, ICoreWebView2Controller *c) { return on_controller(hr, c); }).Get());
				if (FAILED(hr)) fail("CreateCoreWebView2Controller", hr);
				return S_OK;
			}).Get());
		if (FAILED(hr)) fail("CreateCoreWebView2EnvironmentWithOptions", hr);
	}
	void stop()
	{
		done = true; quit = 1;
		AcquireSRWLockShared(&lock); if (Planner *p = store) if (state == READING) p->stopReading = 1; ReleaseSRWLockShared(&lock);
		if (ctl) ctl->Close();
		web.Reset(); ctl.Reset(); env.Reset();
	}
};

static LRESULT CALLBACK window_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	Window *b = (Window *)GetWindowLongPtrW(h, GWLP_USERDATA);
	if (b) switch (m) {
	case WM_SIZE: if (b->ctl) b->ctl->put_IsVisible(w != SIZE_MINIMIZED); b->fit(); return 0;
	case WM_MOVE: if (b->ctl) b->ctl->NotifyParentWindowPositionChanged(); return 0;
	case WM_TIMER: b->look_again(); return 0;
	case WM_PICK: b->pick(); return 0;
	case WM_ANSWER: b->answered((Window::Ask *)l); return 0;
	case WM_SETFOCUS: if (b->ctl) b->ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); return 0;
	case WM_DPICHANGED: { const RECT *r = (const RECT *)l; SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
	case WM_CLOSE: say("closing"); break;
	case WM_DESTROY: g_wnd = NULL; pause::let_go(); b->stop(); PostQuitMessage(0); return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

struct Start { LONGLONG t0; POINT near_; };

static unsigned __stdcall window_thread(void *arg)
{
	Start s = *(Start *)arg; delete (Start *)arg;
	HRESULT com = OleInitialize(NULL);
	DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	{
		Window b; b.t0 = s.t0;
		std::wstring home = home_now();
		if (!home.empty()) b.read(home);
		wchar_t exe[MAX_PATH]; WORD icon = 0; GetModuleFileNameW(NULL, exe, MAX_PATH);
		WNDCLASSEXW c = { sizeof(c) };
		c.lpfnWndProc = window_proc; c.hInstance = g_self; c.lpszClassName = CLASS_NAME; c.hCursor = LoadCursorW(NULL, IDC_ARROW);
		c.hIcon = ExtractAssociatedIconW(g_self, exe, &icon); c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
		RegisterClassExW(&c);
		HMONITOR mon = MonitorFromPoint(s.near_, MONITOR_DEFAULTTONEAREST); MONITORINFO mi = { sizeof(mi) };
		GetMonitorInfoW(mon, &mi);
		int mw = mi.rcWork.right - mi.rcWork.left, mh = mi.rcWork.bottom - mi.rcWork.top, w = mw * 4 / 5, h = mh * 5 / 6;
		b.hwnd = CreateWindowExW(0, CLASS_NAME, L"Planner", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, mi.rcWork.left + (mw - w) / 2, mi.rcWork.top + (mh - h) / 2, w, h, NULL, NULL, g_self, NULL);
		if (!b.hwnd) { say("FAILED: no window (%lu)", GetLastError()); b.quit = 1; }
		else {
			SetWindowLongPtrW(b.hwnd, GWLP_USERDATA, (LONG_PTR)&b);
			pause::by(b.hwnd);
			g_wnd = b.hwnd;
			b.worker = (HANDLE)_beginthreadex(NULL, 0, Window::work, &b, 0, NULL);
			if (!b.worker) { say("FAILED: no thread for the files"); PostMessageW(b.hwnd, WM_CLOSE, 0, 0); }
			ShowWindow(b.hwnd, SW_SHOW); SetForegroundWindow(b.hwnd);
			b.start();
			SetTimer(b.hwnd, 1, 1000, NULL);
			MSG msg;
			while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
			SetWindowLongPtrW(b.hwnd, GWLP_USERDATA, 0);
			b.end_work();
			say("closed. %u pictures, %u changes made, %u refused", b.pictures, b.changed, b.refused);
		}
		g_wnd = NULL;
		pause::let_go();
		b.end_reader();
		b.let_go();
	}
	SetThreadDpiAwarenessContext(was);
	if (SUCCEEDED(com)) OleUninitialize();
	InterlockedExchange(&g_open, 0);
	if (InterlockedExchange(&g_follow, 0)) season_changed();
	return 0;
}

extern "C" __declspec(dllexport) void __cdecl PlannerWindow_Open(void)
{
	HWND h = g_wnd;
	if (h) { if (IsIconic(h)) ShowWindowAsync(h, SW_RESTORE); SetForegroundWindow(h); return; }
	if (InterlockedCompareExchange(&g_open, 1, 0) != 0) return;
	say("");
	pause::hold((*g_game + L"\\Resource\\Memoryz\\memoryz.ini").c_str());
	Start *s = new Start; s->t0 = tick();
	DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	GetCursorPos(&s->near_);
	SetThreadDpiAwarenessContext(was);
	HANDLE t = (HANDLE)_beginthreadex(NULL, 0, window_thread, s, 0, NULL);
	if (!t) { say("FAILED: no thread"); delete s; pause::let_go(); InterlockedExchange(&g_open, 0); return; }
	CloseHandle(t);
}

static LRESULT CALLBACK key_proc(int code, WPARAM w, LPARAM l)
{
	if (code == HC_ACTION && w == 'K' && !(l & (1u << 31)) && !(l & (1u << 30)) && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) < 0 && GetKeyState(VK_MENU) >= 0) {
		PlannerWindow_Open();
		return 1;
	}
	return CallNextHookEx(g_key, code, w, l);
}

static void CALLBACK nudge(HWND, UINT, UINT_PTR id, DWORD)
{
	static int ticks; DWORD wrote;
	if (!*(DWORD volatile *)0x7C63D8 || ++ticks < 3) return;
	KillTimer(NULL, id);
	std::wstring p = *g_game + L"\\Resource\\Toyz\\planner.tmp";
	HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
	if (f != INVALID_HANDLE_VALUE) { WriteFile(f, "-", 1, &wrote, NULL); CloseHandle(f); DeleteFileW(p.c_str()); }
	say("asked Babyz to look at its toyz again");
}

static void follow_plans()
{
	std::wstring home = home_now(); LONGLONG t = tick(); bool known = inuse::code_is(CODE_START), first = known && *(int volatile *)0x7C71CC == 0; Done d;
	if (home.empty()) return;
	try {
		Planner p(*g_game, home);
		p.read[1] = !first;
		if (!first) say("Babyz had read toyz before this one, so toyz that leave wait on");
		if (!p.anything_to_start()) { say("nothing waited for this start (%.0f ms)", ms_since(t)); return; }
		say("at the start:");
		bool season = p.start(d);
		hide_rooms(p.leaving_rooms());
		if (season) *g_news = news_of(d);
		say("    done in %.0f ms%s", ms_since(t), season ? ", with a change of season" : "");
		if (known) SetTimer(NULL, 0, 1000, nudge);
	}
	catch (const Refused &e) { say("    not done: %s", utf8(e.why).c_str()); } catch (DiskError) { say("    not done: Windows wouldn't allow it"); }
	catch (const std::exception &e) { say("    not done: %s", e.what()); } catch (...) { say("    not done"); }
}

static unsigned __stdcall follow_season(void *)
{
	do {
		std::wstring home = home_now(); LONGLONG t = tick(); Done d;
		InterlockedExchange(&g_follow, 0);
		if (home.empty()) break;
		say(""); say("the season was changed in Babystepz:");
		try {
			Planner p(*g_game, home);
			p.read[0] = p.read[1] = p.read[2] = true;
			p.wentOut = *g_wentOut;
			p.scan();
			if (!(p.live = inuse::ask(p.busy))) say("    (Babyz didn't say what is in use, so whatever leaves waits for its next start)");
			if (p.calendar(d)) { *g_news = news_of(d); say("    done in %.0f ms: %s", ms_since(t), g_news->c_str()); }
			else say("    nothing changes (%.0f ms)", ms_since(t));
			hide_rooms(p.leaving_rooms());
			*g_wentOut = p.wentOut;
		}
		catch (const Refused &e) { say("    not done: %s", utf8(e.why).c_str()); } catch (DiskError) { say("    not done: Windows wouldn't allow it"); }
		catch (const std::exception &e) { say("    not done: %s", e.what()); } catch (...) { say("    not done"); }
	} while (g_follow);
	InterlockedExchange(&g_open, 0);
	return 0;
}
static void season_changed()
{
	if (InterlockedCompareExchange(&g_open, 2, 0) != 0) {
		InterlockedExchange(&g_follow, 1);
		if (g_open == 1) say("the season was changed in Babystepz while the planner is open: the game follows when it closes");
		return;
	}
	HANDLE h = (HANDLE)_beginthreadex(NULL, 0, follow_season, NULL, 0, NULL);
	if (h) CloseHandle(h); else { say("FAILED: no thread to follow the season"); InterlockedExchange(&g_open, 0); }
}

static void boot()
{
	static bool done;
	if (done) return;
	done = true;
	say(""); say("--- Planner --- built " __DATE__ " " __TIME__);
	g_note = [](const std::wstring &l) { say("%s", utf8(l).c_str()); };
	follow_plans();
	if (!inuse::listen(g_self)) say("this isn't the Babyz.exe that the planner knows, so whatever leaves the game waits for its next start");
	g_key = SetWindowsHookExW(WH_KEYBOARD, key_proc, NULL, GetCurrentThreadId());
	if (g_key) say("ready: press Ctrl+Shift+K in the game"); else say("FAILED: no keyboard hook (%lu)", GetLastError());
}

static void attach(HMODULE h)
{
	wchar_t exe[MAX_PATH];
	g_self = h;
	GetModuleFileNameW(NULL, exe, MAX_PATH); PathRemoveFileSpecW(exe);
	g_game = new std::wstring(exe); g_news = new std::string; g_wentOut = new Dict<Thing>; g_hidden = new Strs;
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
