#pragma once
#include "library.h"
#include <map>
#include <set>

#define TRASH L".deleted"
#define STEP  L".renaming-"
static const size_t MAX_PAGES = 100, MAX_PATH_BYTES = 255;
static const wchar_t BUSY[] = L"Windows wouldn't allow that, so nothing was changed. Is one of those open in another program?";

struct Refused { std::wstring why; };
struct DiskError {};
typedef std::pair<std::wstring, std::wstring> Move;
typedef std::map<std::wstring, std::wstring> FileMap;
typedef std::vector<std::pair<std::string, std::string>> Pages;

static void (*g_note)(const std::wstring &line);
static void note(const std::wstring &line) { if (g_note) g_note(line); }

static std::wstring dir_of(const std::wstring &p) { return p.substr(0, p.find_last_of(L'\\')); }
static std::wstring base_of(const std::wstring &p) { return p.substr(p.find_last_of(L'\\') + 1); }
static std::wstring ext_of(const std::wstring &p)
{
	std::wstring b = base_of(p); size_t dot = b.find_last_of(L'.');
	return dot == std::wstring::npos || b.find_first_not_of(L'.') > dot ? L"" : b.substr(dot);
}
static bool starts(const std::wstring &s, const std::wstring &with) { return s.compare(0, with.size(), with) == 0; }
static DWORD attributes(const std::wstring &p) { return GetFileAttributesW(lp(p).c_str()); }
static bool exists(const std::wstring &p) { return attributes(p) != INVALID_FILE_ATTRIBUTES; }
static bool is_dir(const std::wstring &p) { DWORD a = attributes(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static bool is_file(const std::wstring &p) { DWORD a = attributes(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }

static void names_in(const std::wstring &dir, std::vector<std::wstring> &files, std::vector<std::wstring> &subs)
{
	WIN32_FIND_DATAW d;
	HANDLE f = FindFirstFileExW(lp(dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
	if (f == INVALID_HANDLE_VALUE) return;
	do {
		if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
		if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files.push_back(d.cFileName);
		else if (!(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) subs.push_back(d.cFileName);
	} while (FindNextFileW(f, &d));
	FindClose(f);
}

static void make_dirs(const std::wstring &p, std::vector<std::wstring> *made = NULL)
{
	if (is_dir(p) || p.find(L'\\') == std::wstring::npos) return;
	make_dirs(dir_of(p), made);
	if (CreateDirectoryW(lp(p).c_str(), NULL)) { if (made) made->push_back(p); }
	else if (GetLastError() != ERROR_ALREADY_EXISTS) throw DiskError();
}

static void remove_empty(const std::wstring &dir)
{
	std::vector<std::wstring> files, subs;
	names_in(dir, files, subs);
	for (const auto &s : subs) remove_empty(dir + L"\\" + s);
	RemoveDirectoryW(lp(dir).c_str());
}

static void drop_bin(const std::wstring &bin)
{
	std::vector<std::wstring> files, slots, left;
	names_in(bin, files, slots);
	for (const auto &s : slots) remove_empty(bin + L"\\" + s);
	names_in(bin, files, left);
	if (!left.empty()) return;
	DeleteFileW(lp(bin + L"\\where.txt").c_str());
	RemoveDirectoryW(lp(bin).c_str());
	RemoveDirectoryW(lp(dir_of(bin)).c_str());
}

static bool rename_path(const std::wstring &a, const std::wstring &b)
{
	for (int i = 0;; i++) {
		if (MoveFileExW(lp(a).c_str(), lp(b).c_str(), 0)) return true;
		DWORD e = GetLastError();
		if (i == 5 || (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED)) { note(L"could not rename " + a + L" to " + b + L" (" + std::to_wstring(e) + L")"); SetLastError(e); return false; }
		Sleep(15);
	}
}

static void replace_file(const std::wstring &path, const std::string &data)
{
	std::wstring tmp = path + L".new"; DWORD wrote = 0;
	HANDLE f = CreateFileW(lp(tmp).c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) throw DiskError();
	bool ok = WriteFile(f, data.data(), (DWORD)data.size(), &wrote, NULL) && wrote == data.size() && FlushFileBuffers(f);
	CloseHandle(f);
	if (!ok || !MoveFileExW(lp(tmp).c_str(), lp(path).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(lp(tmp).c_str()); throw DiskError(); }
}

static bool game_bytes(const std::wstring &w, std::string &out)
{
	int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
	out.assign(n, 0);
	if (n) WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), &out[0], n, NULL, NULL);
	return wide(out, CP_ACP) == w;
}

static Pages parse_book(const std::string &text)
{
	std::string flat; Pages out;
	for (size_t i = 0; i < text.size(); i++) if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) flat += text[i];
	for (size_t at = 0; at < flat.size();) {
		size_t end = flat.find("@@@@@@@@\n", at);
		std::string rec = flat.substr(at, end == std::string::npos ? std::string::npos : end - at);
		at = end == std::string::npos ? flat.size() : end + 9;
		if (rec.find_first_not_of("\t\n\v\f\r\x1c\x1d\x1e\x1f \xA0") == std::string::npos) continue;
		size_t line = rec.find('\n');
		std::string rest = line == std::string::npos ? "" : rec.substr(line + 1);
		out.push_back({ rec.substr(0, line), rest.substr(0, rest.find('\xA4')) });
	}
	return out;
}

static std::string book_text(const Pages &pages)
{
	std::string flat, out;
	for (const auto &p : pages) flat += p.first + "\n" + p.second + "\xA4\n@@@@@@@@\n";
	for (char c : flat) { if (c == '\n') out += '\r'; out += c; }
	return out;
}

struct Bytes {
	bool there = false; std::string data;
	bool operator==(const Bytes &o) const { return there == o.there && data == o.data; }
	static Bytes of(const std::wstring &path) { Bytes b; b.there = exists(path); if (b.there && !read_file(path, b.data)) throw DiskError(); return b; }
};

static bool put_back(const std::wstring &book, const Bytes &b)
{
	try {
		if (Bytes::of(book) == b) return true;
		if (b.there) replace_file(book, b.data);
		else if (!DeleteFileW(lp(book).c_str())) return false;
		return true;
	} catch (DiskError) { note(L"could not put back " + book); return false; }
}

struct Stamped {
	std::string data; FILETIME when = {};
	bool operator==(const Stamped &o) const { return data == o.data && CompareFileTime(&when, &o.when) == 0; }
	static Stamped of(const std::wstring &path)
	{
		Stamped s; WIN32_FILE_ATTRIBUTE_DATA d;
		if (!GetFileAttributesExW(lp(path).c_str(), GetFileExInfoStandard, &d) || !read_file(path, s.data)) throw DiskError();
		s.when = d.ftLastWriteTime;
		return s;
	}
	void write(const std::wstring &path) const
	{
		replace_file(path, data);
		HANDLE f = CreateFileW(lp(path).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		bool ok = f != INVALID_HANDLE_VALUE && SetFileTime(f, NULL, NULL, &when);
		if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
		if (!ok) throw DiskError();
	}
};
typedef std::map<std::wstring, Stamped> Profile;

class Store {
	struct Saved { std::wstring book; Bytes before, after; };
	struct Job { std::wstring what; std::vector<Move> pairs, then; std::vector<Saved> saved; std::wstring made, bin, baby; Profile profileWas, profileIs; };
	std::wstring root;
	std::vector<Job> jobs;

	static std::wstring tag()
	{
		static unsigned long n; wchar_t b[16]; LARGE_INTEGER t; QueryPerformanceCounter(&t);
		swprintf_s(b, L"%08lx", (unsigned long)(t.QuadPart * 2654435761u) ^ (++n << 24) ^ GetCurrentProcessId());
		return b;
	}
	std::wstring full(const std::wstring &rel)
	{
		std::wstring f = safe_path(root, rel);
		if (f.empty()) throw Refused{ L"That isn't one of the photo folders." };
		return f;
	}
	std::wstring rel(const std::wstring &f) { std::wstring r = f.substr(root.size() + 1); std::replace(r.begin(), r.end(), L'\\', L'/'); return r; }

	std::wstring check_name(std::wstring name, const std::wstring &folder, const std::wstring &ext = L"")
	{
		static const wchar_t *const ours[] = { L"con", L"prn", L"aux", L"nul" }; std::string b;
		while (!name.empty() && iswspace(name.front())) name.erase(0, 1);
		while (!name.empty() && iswspace(name.back())) name.pop_back();
		if (name.empty()) throw Refused{ L"Type a name first." };
		for (wchar_t c : name) if (c < 0x20 || wcschr(L"\\/:*?\"<>|", c)) throw Refused{ L"A name can't have any of these in it: \\ / : * ? \" < > |" };
		if (name.back() == L'.' || hidden(name) || name[0] == L'\xA7') throw Refused{ L"A name can't start with a dot or \xA7, or end with a dot." };
		std::wstring first = lower(name.substr(0, name.find(L'.')));
		bool taken = first.size() == 4 && (starts(first, L"com") || starts(first, L"lpt")) && first[3] >= L'1' && first[3] <= L'9';
		for (auto o : ours) taken |= first == o;
		if (taken) throw Refused{ L"Windows keeps the name " + name + L" for itself." };
		if (!game_bytes(folder + L"\\" + name + ext, b)) throw Refused{ L"Babyz can't read some of those letters. Use plain letters, accents and numbers." };
		if (b.size() > MAX_PATH_BYTES) throw Refused{ L"That name is too long for Babyz." };
		return name;
	}

	static std::wstring free_name(const std::wstring &f, const std::set<std::wstring> &taken, bool dir)
	{
		std::wstring ext = dir ? L"" : ext_of(f), stem = f.substr(0, f.size() - ext.size()), out = f;
		for (int n = 2; taken.count(lower(out)) || exists(out); n++) out = stem + L" (" + std::to_wstring(n) + L")" + ext;
		return out;
	}

	static void map_folder(const std::wstring &at, const std::wstring &a, const std::wstring &b, FileMap &out)
	{
		std::vector<std::wstring> files, subs;
		names_in(at, files, subs);
		for (const auto &f : files) out[lower(a + L"\\" + f)] = b + L"\\" + f;
		for (const auto &s : subs) map_folder(at + L"\\" + s, a + L"\\" + s, b + L"\\" + s, out);
	}
	static FileMap file_map(const std::vector<Move> &pairs, bool moved = false)
	{
		FileMap out;
		for (const auto &m : pairs) {
			const std::wstring &at = moved ? m.second : m.first;
			if (is_dir(at)) map_folder(at, m.first, m.second, out); else out[lower(m.first)] = m.second;
		}
		return out;
	}

	void books_in(const std::wstring &dir, std::vector<std::wstring> &out, int depth = 0)
	{
		std::vector<std::wstring> files, subs;
		names_in(dir, files, subs);
		for (const auto &f : files) if (!hidden(f) && ends_with(f, L".babybook")) out.push_back(dir + L"\\" + f);
		if (depth < 32) for (const auto &s : subs) if (!hidden(s)) books_in(dir + L"\\" + s, out, depth + 1);
	}

	void change(const std::wstring &book, const Pages &pages, std::vector<Saved> &saved)
	{
		size_t i = 0;
		while (i < saved.size() && saved[i].book != book) i++;
		if (i == saved.size()) saved.push_back({ book, Bytes::of(book), Bytes() });
		replace_file(book, book_text(pages));
		saved[i].after = Bytes::of(book);
	}

	void sync_books(const FileMap &files, const FileMap &was, std::vector<Saved> &saved, const std::set<std::wstring> *only = NULL, bool arrivals = true)
	{
		std::map<std::wstring, std::vector<std::wstring>> arrived;
		const std::wstring home0 = root + L"\\" + SECTIONS[0] + L"\\", bins = root + L"\\" + SECTIONS[1] + L"\\" + TRASH + L"\\";
		if (arrivals) for (const auto &f : files) {
			const std::wstring &now = f.second; std::string b;
			size_t end = starts(now, home0) ? now.find(L'\\', home0.size()) : std::wstring::npos;
			if (end == std::wstring::npos || !(ends_with(now, L".bmp") || ends_with(now, L".png")) || hidden(base_of(now))) continue;
			std::wstring home = now.substr(0, end);
			if (!starts(f.first, lower(home) + L"\\") && game_bytes(now, b) && b.size() <= MAX_PATH_BYTES) arrived[home].push_back(now);
		}
		std::vector<std::wstring> books;
		for (auto s : SECTIONS) books_in(root + L"\\" + s, books);
		for (const auto &book : books) {
			std::wstring key = lower(book), here = dir_of(book), from = here;
			if (only && !only->count(key)) continue;
			auto w = was.find(key); if (w != was.end()) from = w->second;
			Pages pages; bool changed = false; std::string text;
			if (!read_file(book, text)) throw DiskError();
			for (const auto &p : parse_book(text)) {
				bool own = p.first[0] == '\xA7'; std::wstring target = wide(p.first.substr(own ? 1 : 0), CP_ACP); wchar_t norm[1024];
				if (own) target = from + L"\\" + target;
				DWORD n = PathIsRelativeW(target.c_str()) ? 0 : GetFullPathNameW(target.c_str(), 1024, norm, NULL);
				auto f = n && n < 1024 ? files.find(lower(norm)) : files.end();
				if (f == files.end()) { pages.push_back(p); continue; }
				const std::wstring &now = f->second; std::string to;
				if (starts(now, bins) || (own && !starts(lower(now), lower(here) + L"\\"))) { changed = true; continue; }
				game_bytes(own ? now.substr(here.size() + 1) : now, to);
				if (own) to = "\xA7" + to;
				changed |= to != p.first;
				pages.push_back({ to, p.second });
			}
			if (changed) change(book, pages, saved);
		}
		for (auto &a : arrived) {
			std::wstring book = a.first + L"\\" + base_of(a.first) + L".babybook"; std::string text; std::set<std::wstring> have;
			std::string b;
			if ((only && !only->count(lower(book))) || !game_bytes(book, b) || b.size() > MAX_PATH_BYTES) continue;
			if (exists(book) && !read_file(book, text)) throw DiskError();
			Pages pages = parse_book(text); size_t before = pages.size();
			for (const auto &p : pages) have.insert(lower(wide(p.first, CP_ACP)));
			std::sort(a.second.begin(), a.second.end(), natural_less);
			for (const auto &now : a.second) {
				std::string name; game_bytes(L"\xA7" + now.substr(a.first.size() + 1), name);
				if (pages.size() < MAX_PAGES && !have.count(lower(wide(name, CP_ACP)))) pages.push_back({ name, "" });
			}
			if (pages.size() > before) change(book, pages, saved);
		}
	}

	static void carry_back(const std::vector<Move> &done)
	{
		for (size_t i = done.size(); i--;) if (!rename_path(done[i].second, done[i].first)) note(L"COULD NOT PUT BACK " + done[i].second + L" as " + done[i].first);
	}
	static std::vector<Move> carry(const std::vector<Move> &pairs, const std::vector<Move> &then = {})
	{
		std::set<std::wstring> froms; std::vector<Move> steps, done; bool swaps = false;
		for (const auto &m : pairs) froms.insert(lower(m.first));
		for (const auto &m : pairs) swaps |= lower(m.first) != lower(m.second) && froms.count(lower(m.second));
		if (swaps) {
			std::vector<Move> second;
			for (const auto &m : pairs) { std::wstring mid = m.second + STEP + tag(); steps.push_back({ m.first, mid }); second.push_back({ mid, m.second }); }
			steps.insert(steps.end(), second.begin(), second.end());
		} else steps = pairs;
		steps.insert(steps.end(), then.begin(), then.end());
		for (const auto &m : steps) {
			if (!rename_path(m.first, m.second)) { carry_back(done); throw Refused{ BUSY }; }
			done.push_back(m);
		}
		return done;
	}

	void apply(const std::vector<Move> &pairs, const std::wstring &what, const std::wstring &bin = L"")
	{
		FileMap files = file_map(pairs), was; Job job{ what, pairs, {}, {}, L"", bin };
		for (const auto &m : pairs) {
			std::wstring old = base_of(m.first) + L".babybook", now = base_of(m.second) + L".babybook";
			if (old == now || !is_file(m.first + L"\\" + old) || (lower(old) != lower(now) && exists(m.first + L"\\" + now))) continue;
			job.then.push_back({ m.second + L"\\" + old, m.second + L"\\" + now });
			files[lower(m.first + L"\\" + old)] = m.second + L"\\" + now;
		}
		for (const auto &f : files) {
			std::string b;
			if (bin.empty() && game_bytes(f.second, b) && b.size() > MAX_PATH_BYTES) throw Refused{ L"Some of those names would get too long for Babyz." };
			if (ends_with(f.first, L".babybook")) was[lower(f.second)] = dir_of(f.first);
		}
		std::vector<Move> done = carry(pairs, job.then);
		try { sync_books(files, was, job.saved); }
		catch (DiskError) {
			for (const auto &s : job.saved) put_back(s.book, s.before);
			carry_back(done);
			throw Refused{ BUSY };
		}
		for (const auto &m : pairs) note(L"    " + rel(m.first) + L"  ->  " + rel(m.second));
		for (const auto &s : job.saved) note(L"    pages updated in " + rel(s.book));
		jobs.push_back(job);
	}

	std::vector<std::wstring> sources(const std::vector<std::wstring> &paths)
	{
		std::vector<std::wstring> out;
		for (const auto &p : paths) {
			std::wstring f = full(p);
			if (p == SECTIONS[0] || p == SECTIONS[1]) throw Refused{ L"That folder belongs to the game, so it has to stay." };
			if (!exists(f)) throw Refused{ base_of(f) + L" isn't there any more." };
			out.push_back(f);
		}
		if (out.empty()) throw Refused{ L"Nothing is selected." };
		return out;
	}

	Profile profile_now(const std::wstring &baby)
	{
		Profile p;
		for (const wchar_t *k : PROFILE_KINDS) { std::wstring f = profile_path(root, baby, k); if (is_file(f)) p[k] = Stamped::of(f); }
		return p;
	}
	void profile_change(const std::wstring &baby, const Profile &have, const Profile &want)
	{
		make_dirs(dir_of(profile_path(root, baby, L"")));
		for (const auto &w : want) { auto h = have.find(w.first); if (h == have.end() || !(h->second == w.second)) w.second.write(profile_path(root, baby, w.first)); }
		for (const auto &h : have) if (!want.count(h.first) && !DeleteFileW(lp(profile_path(root, baby, h.first)).c_str())) throw DiskError();
	}
	void profile_put(const std::wstring &baby, const Profile &want)
	{
		Profile have = profile_now(baby); bool ok = true;
		try { profile_change(baby, have, want); }
		catch (DiskError) {
			ok = false;
			try { profile_change(baby, profile_now(baby), have); } catch (DiskError) { note(L"could not put back the profile photo of " + baby); }
		}
		remove_empty(dir_of(profile_path(root, baby, L"")));
		if (!ok) throw DiskError();
	}

	void undo_job(const Job &job)
	{
		if (!job.baby.empty()) {
			if (!(profile_now(job.baby) == job.profileIs)) throw Refused{ L"That profile photo has been changed outside the book since, so that can't be undone." };
			profile_put(job.baby, job.profileWas);
			return;
		}
		struct Back { std::wstring a, b, to; };
		std::vector<Back> back; std::vector<Move> then, pairs; std::set<std::wstring> going, taken; std::vector<std::wstring> files, subs;
		for (const auto &m : job.pairs) if (exists(m.second)) { pairs.push_back(m); going.insert(lower(m.second)); }
		if (!job.pairs.empty() && pairs.empty()) throw Refused{ L"Those have been moved or deleted outside the book since, so that can't be undone." };
		if (!job.made.empty()) names_in(job.made, files, subs);
		if (!files.empty() || !subs.empty()) throw Refused{ L"That folder has photos in it now, so it stays." };
		for (const auto &m : pairs) {
			std::wstring to = going.count(lower(m.first)) ? m.first : free_name(m.first, taken, is_dir(m.second));
			taken.insert(lower(to));
			back.push_back({ m.first, m.second, to });
			for (const auto &t : job.then) if (dir_of(t.second) == m.second && exists(t.second)) then.push_back({ t.second, t.first });
		}
		std::vector<const Saved *> restored; std::vector<std::wstring> kept;
		try {
			for (const auto &s : job.saved) {
				if (!(Bytes::of(s.book) == s.after)) { kept.push_back(lower(s.book)); continue; }
				restored.push_back(&s);
				if (!put_back(s.book, s.before)) throw DiskError();
			}
			std::vector<Move> home;
			for (const auto &x : back) { make_dirs(dir_of(x.a)); home.push_back({ x.b, x.to }); }
			std::vector<Move> first = carry(then);
			try { carry(home); } catch (const Refused &) { carry_back(first); throw DiskError(); }
		}
		catch (const Refused &) { for (auto s : restored) put_back(s->book, s->after); throw DiskError(); }
		catch (DiskError) { for (auto s : restored) put_back(s->book, s->after); throw; }
		for (const auto &x : back) note(L"    " + rel(x.b) + L"  ->  " + rel(x.to));
		try {
			std::vector<Move> numbered, all; std::vector<Saved> unused;
			for (const auto &x : back) { all.push_back({ x.b, x.to }); if (x.a != x.to) numbered.push_back({ x.a, x.to }); }
			if (!numbered.empty()) sync_books(file_map(numbered, true), {}, unused, NULL, false);
			if (!kept.empty()) {
				FileMap moved = file_map(all, true), was; std::set<std::wstring> only;
				for (const auto &k : kept) { auto f = moved.find(k); std::wstring now = f == moved.end() ? k : lower(f->second); only.insert(now); was[now] = dir_of(k); }
				sync_books(moved, was, unused, &only);
			}
		} catch (DiskError) { note(L"the photos are back, but a page of an old book may be missing"); }
		if (!job.made.empty()) RemoveDirectoryW(lp(job.made).c_str());
		if (!job.bin.empty()) drop_bin(job.bin);
	}

public:
	explicit Store(const std::wstring &game) : root(game)
	{
		for (auto s : SECTIONS) CreateDirectoryW(lp(root + L"\\" + s).c_str(), NULL);
	}
	std::wstring can_undo() const { return jobs.empty() ? L"" : jobs.back().what; }

	std::wstring new_folder(const std::wstring &parent, const std::wstring &asked)
	{
		std::wstring in = full(parent), name = check_name(asked, in), f = in + L"\\" + name;
		if (exists(f)) throw Refused{ L"There is already a folder called " + name + L" here." };
		if (!CreateDirectoryW(lp(f).c_str(), NULL)) throw Refused{ L"That folder isn't there any more." };
		jobs.push_back({ L"New folder " + name, {}, {}, {}, f, L"" });
		return rel(f);
	}

	void move(const std::vector<std::wstring> &paths, const std::wstring &to, int &moved, int &renamed)
	{
		std::wstring dest = full(to); std::vector<Move> pairs; std::set<std::wstring> taken;
		renamed = 0;
		if (!is_dir(dest)) throw Refused{ L"That folder isn't there any more." };
		for (const auto &src : sources(paths)) {
			if (lower(dir_of(src)) == lower(dest)) continue;
			if (starts(lower(dest) + L"\\", lower(src) + L"\\")) throw Refused{ L"A folder can't go inside itself." };
			std::wstring f = free_name(dest + L"\\" + base_of(src), taken, is_dir(src));
			renamed += base_of(f) != base_of(src);
			check_name(base_of(f), dest);
			taken.insert(lower(f));
			pairs.push_back({ src, f });
		}
		if (!pairs.empty()) apply(pairs, L"Move to " + base_of(dest));
		moved = (int)pairs.size();
	}

	int rename(const std::vector<Move> &items)
	{
		std::vector<std::wstring> paths; std::vector<Move> pairs; std::set<std::wstring> going, names;
		for (const auto &i : items) paths.push_back(i.first);
		std::vector<std::wstring> srcs = sources(paths);
		for (const auto &s : srcs) going.insert(lower(s));
		for (size_t i = 0; i < srcs.size(); i++) {
			std::wstring ext = is_file(srcs[i]) ? ext_of(srcs[i]) : L"", name = check_name(items[i].second, dir_of(srcs[i]), ext), dst = dir_of(srcs[i]) + L"\\" + name + ext;
			if (exists(dst) && !going.count(lower(dst))) throw Refused{ L"There is already something called " + name + L" here." };
			if (!names.insert(lower(dst)).second) throw Refused{ L"Two of those would end up with the same name." };
			if (dst != srcs[i]) pairs.push_back({ srcs[i], dst });
		}
		if (!pairs.empty()) apply(pairs, L"Rename");
		return (int)pairs.size();
	}

	int remove(const std::vector<std::wstring> &paths)
	{
		std::vector<std::wstring> srcs = sources(paths); std::vector<Move> pairs; std::string where; wchar_t id[32]; FILETIME t;
		GetSystemTimeAsFileTime(&t);
		swprintf_s(id, L"%08lx%08lx", t.dwHighDateTime, t.dwLowDateTime);
		std::wstring trash = root + L"\\" + SECTIONS[1] + L"\\" + TRASH, bin = trash + L"\\" + id;
		try {
			make_dirs(bin);
			SetFileAttributesW(lp(trash).c_str(), FILE_ATTRIBUTE_HIDDEN);
			for (size_t n = 0; n < srcs.size(); n++) {
				std::wstring slot = bin + L"\\" + std::to_wstring(n);
				make_dirs(slot);
				pairs.push_back({ srcs[n], slot + L"\\" + base_of(srcs[n]) });
				where += std::to_string(n) + "\t" + utf8(rel(srcs[n])) + "\r\n";
			}
			replace_file(bin + L"\\where.txt", where);
			apply(pairs, L"Delete", bin);
		}
		catch (DiskError) { drop_bin(bin); throw Refused{ BUSY }; }
		catch (const Refused &) { drop_bin(bin); throw; }
		return (int)pairs.size();
	}

	std::wstring profile(const std::wstring &path, const std::wstring &baby, bool &changed)
	{
		std::wstring name; Job job;
		for (const auto &b : babies_of(root)) if (lower(b) == lower(baby)) { name = b; break; }
		if (name.empty()) throw Refused{ L"There is no baby called " + baby + L" in Adopted Babyz or Grandma's House." };
		if (!path.empty()) {
			std::wstring src = sources({ path })[0];
			if (!is_file(src) || !photo_kind(src)) throw Refused{ L"That isn't a photo." };
			try { job.profileIs[lower(ext_of(src))] = Stamped::of(src); } catch (DiskError) { throw Refused{ BUSY }; }
		}
		try {
			job.profileWas = profile_now(name);
			changed = !(job.profileWas == job.profileIs);
			if (changed) profile_put(name, job.profileIs);
		} catch (DiskError) { throw Refused{ BUSY }; }
		job.what = L"Profile photo of " + name; job.baby = name;
		if (changed) { note(L"    " + name + (path.empty() ? L" has no profile photo any more" : L": " + path)); jobs.push_back(job); }
		return name;
	}

	std::wstring undo()
	{
		if (jobs.empty()) throw Refused{ L"There is nothing to undo." };
		Job job = jobs.back(); jobs.pop_back();
		try { undo_job(job); } catch (DiskError) { jobs.push_back(job); throw Refused{ BUSY }; }
		return job.what;
	}

	int recover() { int n = 0; for (auto s : SECTIONS) n += recover_in(root + L"\\" + s); return n; }
	int recover_in(const std::wstring &dir)
	{
		std::vector<std::wstring> files, subs; int n = 0;
		names_in(dir, files, subs);
		for (const auto &s : subs) n += recover_in(dir + L"\\" + s);
		size_t nf = files.size();
		files.insert(files.end(), subs.begin(), subs.end());
		for (size_t i = 0; i < files.size(); i++) {
			const std::wstring &f = files[i]; size_t at = f.rfind(STEP);
			if (at != std::wstring::npos && at > 0 && f.size() == at + wcslen(STEP) + 8) {
				std::wstring to = free_name(dir + L"\\" + f.substr(0, at), {}, i >= nf);
				if (rename_path(dir + L"\\" + f, to)) { n++; note(L"finished a rename that was cut short: " + rel(to)); }
			}
			else if (i < nf && (ends_with(f, L".babybook.new") || (base_of(dir) == PROFILES && ends_with(f, L".new")))) DeleteFileW(lp(dir + L"\\" + f).c_str());
		}
		return n;
	}
	const std::wstring &folder() const { return root; }
};

struct Json {
	std::wstring text; std::vector<Json> items; std::vector<std::pair<std::wstring, Json>> fields; bool is_text = false;
	const Json &operator[](const wchar_t *name) const { for (const auto &f : fields) if (f.first == name) return f.second; throw Refused{ L"The page left something out." }; }
	const std::wstring &str() const { if (!is_text) throw Refused{ L"The page left something out." }; return text; }
	std::vector<std::wstring> strs() const { std::vector<std::wstring> v; for (const auto &i : items) v.push_back(i.str()); return v; }
};

class JsonReader {
	const std::wstring &s; size_t i = 0;
	[[noreturn]] void bad() { throw Refused{ L"The page sent something that can't be read." }; }
	wchar_t next() { while (i < s.size() && wcschr(L" \t\r\n", s[i]) && s[i]) i++; if (i >= s.size()) bad(); return s[i]; }
	void want(wchar_t c) { if (next() != c) bad(); i++; }
	std::wstring string()
	{
		std::wstring out;
		for (want(L'"'); i < s.size() && s[i] != L'"'; i++) {
			if (s[i] != L'\\') { out += s[i]; continue; }
			if (++i >= s.size()) bad();
			const wchar_t *from = L"\"\\/bfnrt", *to = L"\"\\/\b\f\n\r\t", *at = wcschr(from, s[i]);
			if (s[i] == L'u') {
				unsigned v = 0;
				for (int k = 0; k < 4; k++) { if (++i >= s.size() || !iswxdigit(s[i])) bad(); v = v * 16 + (s[i] <= L'9' ? s[i] - L'0' : (s[i] | 32) - L'a' + 10); }
				out += (wchar_t)v;
			}
			else if (at && *at) out += to[at - from]; else bad();
		}
		want(L'"');
		return out;
	}
public:
	explicit JsonReader(const std::wstring &text) : s(text) {}
	Json value(int depth = 0)
	{
		Json v; wchar_t c = next();
		if (depth > 8) bad();
		if (c == L'"') { v.is_text = true; v.text = string(); }
		else if (c == L'[') { for (i++; next() != L']';) { if (!v.items.empty()) want(L','); v.items.push_back(value(depth + 1)); } i++; }
		else if (c == L'{') { for (i++; next() != L'}';) { if (!v.fields.empty()) want(L','); next(); std::wstring k = string(); want(L':'); v.fields.push_back({ k, value(depth + 1) }); } i++; }
		else { size_t from = i; while (i < s.size() && !wcschr(L",]} \t\r\n", s[i])) i++; if (i == from) bad(); }
		return v;
	}
};

static std::string do_job(Store &s, const std::string &what, const std::string &body, int &code)
{
	std::wstring why;
	try {
		std::wstring text = wide(body, CP_UTF8); std::string r;
		Json a = JsonReader(text).value();
		if (what == "newFolder") r = "{\"path\": " + quoted(s.new_folder(a[L"parent"].str(), a[L"name"].str())) + "}";
		else if (what == "move") { int n, m; s.move(a[L"paths"].strs(), a[L"to"].str(), n, m); r = "{\"moved\": " + std::to_string(n) + ", \"renamed\": " + std::to_string(m) + "}"; }
		else if (what == "rename") { std::vector<Move> v; for (const auto &i : a[L"items"].items) v.push_back({ i[L"path"].str(), i[L"name"].str() }); r = "{\"renamed\": " + std::to_string(s.rename(v)) + "}"; }
		else if (what == "delete") r = "{\"deleted\": " + std::to_string(s.remove(a[L"paths"].strs())) + "}";
		else if (what == "profile") { bool did = false; std::wstring n = s.profile(a[L"path"].str(), a[L"baby"].str(), did); r = "{\"baby\": " + quoted(n) + ", \"changed\": " + (did ? "true" : "false") + "}"; }
		else if (what == "undo") r = "{\"undone\": " + quoted(s.undo()) + "}";
		else { code = 404; return "{\"error\": \"not here\"}"; }
		Listing l; code = 200;
		return "{\"result\": " + r + ", \"list\": " + list_library(s.folder(), l, s.can_undo()) + "}";
	}
	catch (const Refused &x) { why = x.why; }
	catch (DiskError) { why = BUSY; }
	catch (const std::exception &) { why = L"That didn't work."; }
	code = 409;
	return "{\"error\": " + quoted(why) + "}";
}
