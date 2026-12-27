#pragma once

enum SkCat { SK_MSG, SK_EVENT, SK_GLASS, SK_TIMER, SK_PREVIEW, SK_NCAT };
static const char *const g_skCatName[SK_NCAT] = {"window messages", "window events", "glass overlay", "timers", "preview"};
struct SkCount { LONGLONG ticks; unsigned long calls; };
static SkCount g_skNow[SK_NCAT], g_skAll[SK_NCAT];
static LONGLONG g_skLongest = 0, g_skLongestAll = 0;
static bool g_timingOn = false;
static DWORD g_timingThread = 0;
static HANDLE g_timingThreadH = NULL;
static int g_skDepth = 0;
static UINT_PTR g_timingTimer = 0;
static LARGE_INTEGER g_skFreq, g_skT0, g_skStart;
static ULONGLONG g_skThr0, g_skProc0, g_skThrStart, g_skProcStart;
enum { TIMING_EVERY_MS = 10000 };
static void (*g_timingMore)(const char *what, double secs, bool whole) = NULL;

struct SkScope {
	int cat; bool top; LARGE_INTEGER t0;
	explicit SkScope(int c) : cat(-1), top(false)
	{
		if (!g_timingOn || GetCurrentThreadId() != g_timingThread) return;
		cat = c;
		if (g_skDepth++ == 0) { top = true; QueryPerformanceCounter(&t0); }
	}
	~SkScope()
	{
		if (cat < 0) return;
		g_skDepth--;
		if (!top) return;
		LARGE_INTEGER t; QueryPerformanceCounter(&t);
		const LONGLONG d = t.QuadPart - t0.QuadPart;
		g_skNow[cat].ticks += d; g_skNow[cat].calls++;
		if (d > g_skLongest) g_skLongest = d;
	}
	SkScope(const SkScope &) = delete;
	SkScope &operator=(const SkScope &) = delete;
};

static ULONGLONG timing_ft(const FILETIME &f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }

static void timing_cpu(ULONGLONG &thr, ULONGLONG &proc)
{
	FILETIME c, e, k, u;
	thr = g_timingThreadH && GetThreadTimes(g_timingThreadH, &c, &e, &k, &u) ? timing_ft(k) + timing_ft(u) : 0;
	proc = GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u) ? timing_ft(k) + timing_ft(u) : 0;
}

static void timing_line(const char *what, double secs, const SkCount *c, LONGLONG longest, ULONGLONG thr, ULONGLONG proc)
{
	const double f = (double)g_skFreq.QuadPart;
	LONGLONG tot = 0;
	char parts[600]; int n = 0;
	for (int i = 0; i < SK_NCAT; i++) {
		tot += c[i].ticks;
		if (c[i].calls && n < (int)sizeof(parts) - 80)
			n += snprintf(parts + n, sizeof(parts) - n, "%s%s %lu (%.2f ms)", n ? ", " : "", g_skCatName[i], c[i].calls, c[i].ticks * 1000.0 / f);
	}
	if (secs < 0.001) secs = 0.001;
	const double ms = tot * 1000.0 / f;
	logf("[timing] %s %.1f s: Skinz %.2f ms on the game's thread (%.3f%%), longest %.2f ms -- %s | the game's thread used %.2f s of CPU (%.0f%%), the whole game %.2f s (%.0f%% of one core)",
	     what, secs, ms, ms / (secs * 10.0), longest * 1000.0 / f, n ? parts : "Skinz not called",
	     thr / 1e7, thr / 1e5 / secs, proc / 1e7, proc / 1e5 / secs);
}

static void timing_period(void)
{
	LARGE_INTEGER t; QueryPerformanceCounter(&t);
	ULONGLONG thr, proc; timing_cpu(thr, proc);
	const double secs = (t.QuadPart - g_skT0.QuadPart) / (double)g_skFreq.QuadPart;
	timing_line("last", secs, g_skNow, g_skLongest, thr - g_skThr0, proc - g_skProc0);
	if (g_timingMore) g_timingMore("last", secs, false);
	for (int i = 0; i < SK_NCAT; i++) { g_skAll[i].ticks += g_skNow[i].ticks; g_skAll[i].calls += g_skNow[i].calls; g_skNow[i] = SkCount{}; }
	if (g_skLongest > g_skLongestAll) g_skLongestAll = g_skLongest;
	g_skLongest = 0;
	g_skT0 = t; g_skThr0 = thr; g_skProc0 = proc;
}

static void CALLBACK timing_tick(HWND, UINT, UINT_PTR, DWORD) { if (g_timingOn) timing_period(); }

static void timing_start(HWND game)
{
	if (g_timingOn || !flag_file("_Timing")) return;
	g_timingThread = GetWindowThreadProcessId(game, NULL);
	if (g_timingThread != GetCurrentThreadId()) {
		logf("[timing] not started: Skinz attached on thread %lu, the game window's is %lu", GetCurrentThreadId(), g_timingThread);
		return;
	}
	g_timingThreadH = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, g_timingThread);
	QueryPerformanceFrequency(&g_skFreq);
	QueryPerformanceCounter(&g_skT0); g_skStart = g_skT0;
	timing_cpu(g_skThr0, g_skProc0); g_skThrStart = g_skThr0; g_skProcStart = g_skProc0;
	g_timingTimer = SetTimer(NULL, 0, TIMING_EVERY_MS, timing_tick);
	g_timingOn = true;
	logf("[timing] on (flag _Timing): every %d s, Skinz's own time on the game's thread (%lu) and that thread's CPU",
	     TIMING_EVERY_MS / 1000, g_timingThread);
}

static void timing_stop(void)
{
	if (!g_timingOn) return;
	timing_period();
	LARGE_INTEGER t; QueryPerformanceCounter(&t);
	ULONGLONG thr, proc; timing_cpu(thr, proc);
	const double secs = (t.QuadPart - g_skStart.QuadPart) / (double)g_skFreq.QuadPart;
	timing_line("whole run,", secs, g_skAll, g_skLongestAll, thr - g_skThrStart, proc - g_skProcStart);
	if (g_timingMore) g_timingMore("whole run,", secs, true);
	if (g_timingTimer) { KillTimer(NULL, g_timingTimer); g_timingTimer = 0; }
	g_timingOn = false;
	if (g_timingThreadH) { CloseHandle(g_timingThreadH); g_timingThreadH = NULL; }
}
