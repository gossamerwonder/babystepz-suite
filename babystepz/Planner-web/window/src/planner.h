#pragma once
#include "rules.h"

struct Night { std::wstring how, id; bool tint = false; };
struct Rooms { Strs house, order; Dict<std::wstring> in; };
struct Plan { std::wstring id, kind, name, from, to, of, kept; Strs has, but; bool on = false, leaves = false, old = false; Rooms rooms; Dict<Night> nights; Dict<Dict<std::wstring>> weather;
	Dict<Dict<std::wstring>> sceneSeasons; };
struct Wait { std::wstring place, id; };
struct State {
	std::vector<Plan> plans; bool useSeasons = true, dayNight = true, nightAll = true, weather = true; std::wstring season;
	Dict<Night> nights; Strs handIn, keptOut, always, ours, seasonsOn; Dict<std::wstring> home; Rooms rooms;        Dict<Wait> waiting;

	static void read_nights(const J &j, Dict<Night> &to) { for (const auto &f : j.fields) to[f.first] = { f.second[L"how"].str(), f.second[L"id"].str(), f.second[L"tint"].yes() }; }
	static void read_rooms(const J &j, Rooms &to) { to.house = j[L"house"].strs(); to.order = j[L"menuOrder"].strs(); for (const auto &f : j[L"inRoom"].fields) to.in[f.first] = f.second.str(); }
	void read(const J &j)
	{
		for (const auto &p : j[L"plans"].items) {
			Plan n; n.id = p[L"id"].str(); n.kind = p[L"kind"].str(); n.name = p[L"name"].str(); n.from = p[L"from"].str(); n.to = p[L"to"].str();
			n.of = p[L"of"].str(); n.kept = p[L"kept"].str(); n.old = p[L"nights"].kind != J::Obj;
			read_nights(p[L"nights"], n.nights);
			for (const auto &w : p[L"weather"].fields) for (const auto &k : w.second.fields) n.weather[w.first][k.first] = k.second.str();
			for (const auto &f : p[L"sceneSeasons"].fields) { auto &d = n.sceneSeasons[f.first]; for (const auto &k : f.second.fields) d[k.first] = k.second.str(); }
			read_rooms(p[L"house"].kind == J::List ? p : j, n.rooms); n.rooms.order = (p[L"menuOrder"].kind == J::List ? p : j)[L"menuOrder"].strs();
			n.has = p[L"has"].strs(); n.but = p[L"but"].strs(); n.leaves = p[L"but"].kind == J::List; n.on = p[L"on"].yes();
			if (!n.id.empty()) plans.push_back(n);
		}
		useSeasons = j[L"useSeasons"].yes(true); dayNight = j[L"dayNight"].yes(true); nightAll = j[L"nightAll"].yes(true); weather = j[L"weather"].yes(true); season = j[L"season"].str();
		read_nights(j[L"nights"], nights); read_rooms(j, rooms);
		handIn = j[L"handIn"].strs(); keptOut = j[L"keptOut"].strs(); always = j[L"always"].strs(); ours = j[L"ours"].strs(); seasonsOn = j[L"seasonsOn"].strs();
		for (const auto &f : j[L"home"].fields) home[f.first] = f.second.str();
		for (const auto &f : j[L"waiting"].fields) waiting[f.first] = { f.second[L"place"].str(), f.second[L"id"].str() };
	}
	static std::string pairs(const Dict<std::wstring> &d)
	{
		std::string s = "{";
		for (const auto &x : d) s += (s.size() > 1 ? ", " : "") + quoted(x.first) + ": " + quoted(x.second);
		return s + "}";
	}
	static std::string plan(const Plan &p, const Dict<Night> &nights, const Dict<Dict<std::wstring>> &weather)
	{
		return "{\"id\": " + quoted(p.id) + ", \"kind\": " + quoted(p.kind) + ", \"name\": " + quoted(p.name) + ", \"has\": " + quoted_list(p.has) + (p.leaves ? ", \"but\": " + quoted_list(p.but) : "") +
		       ", \"on\": " + (p.on ? "true" : "false") + (p.kind == L"season" ? ", \"from\": " + quoted(p.from) + ", \"to\": " + quoted(p.to) : "") +
		       (p.kind == L"baseline" ? ", \"kept\": " + quoted(p.kept) + ", \"house\": " + quoted_list(p.rooms.house) + ", \"inRoom\": " + pairs(p.rooms.in) + ", \"menuOrder\": " + quoted_list(p.rooms.order) + ", \"sceneSeasons\": " + nested(p.sceneSeasons) : ", \"of\": " + quoted(p.of)) + scenes(nights, weather);
	}
	static std::string nested(const Dict<Dict<std::wstring>> &d)
	{
		std::string s = "{"; const char *c = "";
		for (const auto &x : d) { s += c + quoted(x.first) + ": " + pairs(x.second); c = ", "; }
		return s + "}";
	}
	static std::string scenes(const Dict<Night> &nights, const Dict<Dict<std::wstring>> &weather)
	{
		std::string s = ", \"nights\": {"; const char *c = "";
		for (const auto &n : nights) { s += c + quoted(n.first) + ": " + night(n.second); c = ", "; }
		s += "}, \"weather\": {"; c = "";
		for (const auto &w : weather) { s += c + quoted(w.first) + ": " + pairs(w.second); c = ", "; }
		return s + "}";
	}
	static std::string night(const Night &n) { return "{\"how\": " + quoted(n.how) + (n.id.empty() ? "" : ", \"id\": " + quoted(n.id)) + (n.tint ? ", \"tint\": true}" : "}"); }
	std::string text() const
	{
		std::string s = "{\n \"plans\": ["; const char *c = "\n  ";
		for (const auto &p : plans) { s += c + plan(p, p.nights, p.weather) + "}"; c = ",\n  "; }
		s += std::string("],\n \"useSeasons\": ") + (useSeasons ? "true" : "false") + ",\n \"season\": " + quoted(season) + ",\n \"dayNight\": " + (dayNight ? "true" : "false") + ",\n \"nightAll\": " + (nightAll ? "true" : "false") + ",\n \"weather\": " + (weather ? "true" : "false") + ",\n \"nights\": {"; c = "\n  ";
		for (const auto &n : nights) { s += c + quoted(n.first) + ": " + night(n.second); c = ",\n  "; }
		s += "},\n \"handIn\": " + quoted_list(handIn) + ",\n \"keptOut\": " + quoted_list(keptOut) + ",\n \"always\": " + quoted_list(always) + ",\n \"house\": " + quoted_list(rooms.house) + ",\n \"inRoom\": {"; c = "\n  ";
		for (const auto &h : rooms.in) { s += c + quoted(h.first) + ": " + quoted(h.second); c = ",\n  "; }
		s += "},\n \"menuOrder\": " + quoted_list(rooms.order) + ",\n \"home\": {"; c = "\n  ";
		for (const auto &h : home) { s += c + quoted(h.first) + ": " + quoted(h.second); c = ",\n  "; }
		s += "},\n \"ours\": " + quoted_list(ours) + ",\n \"seasonsOn\": " + quoted_list(seasonsOn) + ",\n \"waiting\": {"; c = "\n  ";
		for (const auto &w : waiting) { s += c + quoted(w.first) + ": {\"place\": " + quoted(w.second.place) + ", \"id\": " + quoted(w.second.id) + "}"; c = ",\n  "; }
		return s + "}\n}";
	}
	Plan *find(const std::wstring &id) { for (auto &p : plans) if (p.id == id) return &p; return nullptr; }
	const Plan *find(const std::wstring &id) const { return const_cast<State *>(this)->find(id); }
	Plan *used() { for (auto &p : plans) if (p.kind == L"baseline" && p.on) return &p; return nullptr; }
	const Plan *used() const { return const_cast<State *>(this)->used(); }
	Plan *home_of(const Plan *p = nullptr) { return !p ? used() : find(p->kind == L"baseline" ? p->id : p->of); }
	Rooms &rooms_of(const Plan *p = nullptr) { Plan *h = home_of(p); return h ? h->rooms : rooms; }
	const Rooms &rooms_of(const Plan *p = nullptr) const { return const_cast<State *>(this)->rooms_of(p); }
	const Plan *season_of(const Plan *h, const std::wstring &name) const
	{
		for (const auto &p : plans) if (h && p.kind == L"season" && p.of == h->id && lower(p.name) == lower(name)) return &p;
		return nullptr;
	}
	void to_houses()
	{
		std::vector<Plan> loose; Strs houses; bool any = false;
		for (const auto &p : plans) { any |= p.kind == L"baseline"; if (p.kind != L"baseline" && p.of.empty()) loose.push_back(p); }
		if (loose.empty()) return;
		if (!any) { Plan h; h.id = L"house"; h.kind = L"baseline"; h.name = L"My house"; h.on = h.old = true; h.rooms = rooms; plans.insert(plans.begin(), h); }
		for (const auto &p : plans) if (p.kind == L"baseline") houses.push_back(p.id);
		std::wstring first = used() ? used()->id : houses[0];
		for (auto &p : plans) if (p.kind != L"baseline" && p.of.empty()) p.of = first;
		for (const auto &h : houses) if (h != first) for (Plan p : loose) { p.id += L"-" + h; p.of = h; plans.push_back(p); }
	}
};

static void clothes_in(const std::string &t, Set &have)
{
	static const char WHERE[] = "\\Resource\\Clothes\\"; const size_t n = sizeof(WHERE) - 1;
	for (size_t i = 0; i + n < t.size(); i++) if (t[i] == '\\' && _strnicmp(&t[i], WHERE, n) == 0)
		for (size_t a = i + n, b = a; b < t.size() && (unsigned char)t[b] >= 0x20 && !strchr("\\/:*?\"<>|", t[b]); b++)
			if (b > a && b + 4 <= t.size() && _strnicmp(&t[b], ".clo", 4) == 0) { have.insert(lower(from_ansi(t.substr(a, b + 4 - a)))); break; }
}
struct Thing { std::wstring id, path, kind, file, place, slot, key; unsigned long long size; const Info *info; };
struct Done { int in = 0, out = 0, later = 0; Strs stay, began, ended; };

class Planner {
	struct Change { std::wstring place; const Thing *t, *o; };
	struct Changes { std::vector<Change> puts; std::vector<const Thing *> outs, stay; };
	struct Was { std::wstring path; unsigned long long size, time; };
	struct Op { std::wstring what; State state; std::vector<Move> steps; Strs made, gone; std::vector<Was> now; bool seasons = false, season = false, day = false, all = false, weather = false; };
	typedef Dict<std::pair<std::wstring, std::wstring>> Wanted;
	typedef Dict<const Thing *> Slots;

	std::wstring game, loader, lib, seasonal, original, mine, undoGame, undoLib, nightDir, soonDir, ini, fixedDay;
	State state; bool cacheRead = false, anyRooms = false;
	std::unordered_map<std::wstring, Info> cache; std::unordered_map<std::wstring, std::string> hashes;
	std::deque<Thing> all; Slots things, occ, real; std::unordered_map<std::wstring, std::vector<const Thing *>> sameName; std::unordered_map<std::wstring, Strs> byFolder;
	std::vector<std::pair<std::wstring, std::wstring>> addons; Dict<std::wstring> nightFiles; Dict<Strs> worn; std::vector<Op> ops;

	std::wstring slot_dir(const std::wstring &kind) const { return game + L"\\Resource\\" + kind; }
	static bool room(const Thing &t) { return t.kind == L"Area" && room_of(t.info->number); }

	std::wstring today() const
	{
		if (!fixedDay.empty()) return fixedDay;
		SYSTEMTIME t; wchar_t b[32]; GetLocalTime(&t); swprintf_s(b, L"%04d-%02d-%02d", t.wYear, t.wMonth, t.wDay);
		return b;
	}
	int season_days(const Plan &p) const
	{
		int a = day_of(p.from), b = day_of(p.to), t = day_of(today().substr(5));
		if (!a || !b) return 0;
		int len = (b - a + 366) % 366;
		return (t - a + 366) % 366 <= len ? len + 1 : 0;
	}

	bool must_stay(const std::wstring &slot) const { return needed(slot) && !(anyRooms && starts(slot, L"area/")); }
	void read_switches()
	{
		std::string t, season, seasons, night, scene, sky, any = "1"; std::vector<Setting> have;
		anyRooms = false;
		if (!exists(ini) || !read_file(ini, t)) return;
		ini_lines(t, have);
		for (size_t i = have.size(); i--;) {
			const Setting &s = have[i];
			if (s.key == "season") season = s.value; else if (s.key == "no_seasons") seasons = s.value; else if (s.key == "no_day_night") night = s.value; else if (s.key == "night_scene_only") scene = s.value; else if (s.key == "no_weather") sky = s.value; else if (s.key == "any_playscenes") any = s.value;
		}
		if (season.size() > 1 && season[0] == season.back() && (season[0] == '"' || season[0] == '\'')) season = season.substr(1, season.size() - 2);
		auto set = [](const std::string &v) { for (size_t i = !v.empty() && v[0] == '-'; i < v.size() && v[i] >= '0' && v[i] <= '9'; i++) if (v[i] != '0') return true; return false; };
		state.season = from_ansi(season); state.useSeasons = !set(seasons); state.dayNight = !set(night); state.nightAll = !set(scene); state.weather = !set(sky); anyRooms = set(any);
	}
	void share(const State &old, const State &now)
	{
		std::vector<std::pair<std::string, std::string>> v; std::string t, season;
		to_ansi(now.season, season);
		if (old.useSeasons != now.useSeasons) v.push_back({ "no_seasons", now.useSeasons ? "0" : "1" });
		if (old.season != now.season) v.push_back({ "season", season });
		if (old.dayNight != now.dayNight) v.push_back({ "no_day_night", now.dayNight ? "0" : "1" });
		if (old.nightAll != now.nightAll) v.push_back({ "night_scene_only", now.nightAll ? "0" : "1" });
		if (old.weather != now.weather) v.push_back({ "no_weather", now.weather ? "0" : "1" });
		if (v.empty() || !exists(ini)) return;
		try { if (!read_file(ini, t)) throw DiskError(); replace_file(ini, ini_set(t, v, utf8(today()))); }
		catch (DiskError) { throw Refused{ L"Babystepz's settings file, memoryz.ini, couldn't be changed, so nothing was. Is it open in another program?" }; }
	}
	void write_seasons()
	{
		std::string now, was, name; std::wstring p = mine + L"\\seasons.txt";
		const Plan *h = state.used();
		if (h) for (const auto &s : state.plans) if (s.kind == L"season" && s.of == h->id) { to_ansi(s.name, name); now += name + "\t" + utf8(s.from) + "\t" + utf8(s.to) + "\r\n"; }
		if (!exists(p) || !read_file(p, was) || was != now) replace_file(p, now);
	}
	void write_scene_seasons()
	{
		std::vector<std::wstring> lines; std::string now, was, one; std::wstring p = mine + L"\\sceneseasons.txt";
		if (const Plan *h = state.used()) {
			Dict<std::wstring> names;
			for (const auto &s : state.plans) if (s.kind == L"season" && s.of == h->id) names[s.id] = s.name;
			for (const auto &f : h->sceneSeasons) for (const auto &c : f.second) if (auto n = names.find(c.first)) lines.push_back(f.first + L"\t" + *n + L"\t" + c.second + L"\r\n");
		}
		std::sort(lines.begin(), lines.end());
		for (const auto &l : lines) { to_ansi(l, one); now += one; }
		if (!exists(p) || !read_file(p, was) || was != now) replace_file(p, now);
	}
	void save() { replace_file(mine + L"\\planner.json", state.text()); write_seasons(); write_scene_seasons(); }

	struct File { std::wstring id, path; int kind; unsigned long long size, time; };
	static void find_files(const std::wstring &dir, const std::wstring &prefix, int kind, bool deep, std::vector<File> &out, int depth = 0, const std::wstring &but = L"")
	{
		auto here = look_in(dir);
		std::stable_sort(here.begin(), here.end(), [](const Found &a, const Found &b) { return natural_less(a.name, b.name); });
		for (const auto &f : here) {
			if (f.dir) { if (deep && !f.link && depth < 32 && lower(prefix + f.name) != but) find_files(dir + L"\\" + f.name, prefix + f.name + L"/", kind, true, out, depth + 1, but); }
			else if (lower(ext_of(f.name)) == ENDS[kind] && !left_alone(lower(f.name))) out.push_back({ prefix + f.name, dir + L"\\" + f.name, kind, f.size, f.time });
		}
	}
	std::vector<File> find_all() const
	{
		std::vector<File> out;
		for (int k = 0; k < 3; k++) find_files(slot_dir(KINDS[k]), std::wstring(L"game/") + KINDS[k] + L"/", k, false, out);
		for (const auto &f : folders()) {
			for (int k = 0; k < 3; k++) find_files(lib + L"\\" + f + L"\\Resource\\" + KINDS[k], L"lib/" + f + L"/Resource/" + KINDS[k] + L"/", k, true, out);
			for (int k = 0; k < 3; k++) find_files(lib + L"\\" + f, L"lib/" + f + L"/", k, true, out, 0, lower(L"lib/" + f + L"/resource/" + KINDS[k]));
		}
		find_files(seasonal, L"seasonal/", 2, true, out);
		for (int k = 0; k < 3; k++) find_files(original + L"\\" + KINDS[k], std::wstring(L"original/") + KINDS[k] + L"/", k, false, out);
		return out;
	}
	static bool loose(const Thing &t)
	{
		return t.kind == L"Area" && starts(t.id, L"lib/") && !starts(lower(t.id.substr(t.id.find(L'/', 4) + 1)), L"resource/area/");
	}
	Strs folders() const
	{
		Strs out;
		for (const auto &f : look_in(lib)) if (f.dir) out.push_back(f.name);
		std::stable_sort(out.begin(), out.end(), natural_less);
		return out;
	}
	void read_cache()
	{
		cacheRead = true;
		for (const auto &f : read_json(mine + L"\\cache.json").fields) cache[f.first] = info_of(f.second);
	}
	void write_cache() const
	{
		std::string s = "{";
		for (const auto &c : cache) s += (s.size() > 1 ? ",\n" : "\n") + quoted(c.first) + ": " + info_text(c.second);
		replace_file(mine + L"\\cache.json", s + "\n}");
	}
	void find_worn()
	{
		std::wstring dir = game + L"\\Adopted Babyz";
		worn.clear();
		for (const auto &f : look_in(dir)) if (!f.dir && ends_with(f.name, L".baby")) {
			std::string t; Set have;
			if (!read_file(dir + L"\\" + f.name, t, 512 << 20)) continue;
			clothes_in(t, have);
			for (const auto &c : have) worn[c].push_back(f.name.substr(0, f.name.size() - 5));
		}
	}
	bool is_worn(const Thing *o) const { return worn.has(lower(o->file)); }

	bool same(const Thing *a, const Thing *b)
	{
		if (a->key == b->key) return true;
		if (a->size != b->size) return false;
		auto digest = [this](const Thing *t) -> std::string { std::string &h = hashes[t->path + t->key]; if (h.empty()) h = sha256(t->path); return h; };
		try { return digest(a) == digest(b); } catch (DiskError) { return false; }
	}
	std::vector<const Thing *> twins(const Thing *t)
	{
		std::vector<const Thing *> out;
		auto i = sameName.find(room(*t) ? std::wstring(L"area/") + lower(room_of(t->info->number)) + L".env" : t->slot);
		if (i != sameName.end()) for (auto x : i->second) if (same(t, x)) out.push_back(x);
		return out;
	}
	bool tagged_since(const Thing &t) const
	{
		if (!starts(t.id, L"original/Clothes/")) return false;
		auto l = sameName.find(t.slot);
		if (l != sameName.end()) for (auto x : l->second) if (starts(x->id, std::wstring(L"lib/") + ORIGINALS)) return true;
		return false;
	}
	const Thing *copy_of(const Thing *t)
	{
		const Thing *best = nullptr; int rank = 3;
		for (auto x : twins(t)) { int k = !starts(x->id, L"lib/") ? 2 : starts(x->id, std::wstring(L"lib/") + BEFORE); if (k < rank) { best = x; rank = k; } }
		return best;
	}
	bool in_game(const Thing *t) { auto o = occ.find(t->slot); return o && same(*o, t); }
	const Thing *at(const std::wstring &id) const { auto t = things.find(id); return t ? *t : nullptr; }
	const Thing *thing(const std::wstring &id) const
	{
		if (auto t = at(id)) return t;
		throw Refused{ id.substr(id.find_last_of(L'/') + 1) + L" isn't there any more." };
	}
	static Strs files_of(const std::vector<const Thing *> &v) { Strs out; for (auto t : v) out.push_back(t->file); return out; }

	static const Plan *kept(const State &s) { return s.season_of(s.used(), s.season); }
	static bool is_kept(const State &s, const Plan &p) { const Plan *k = kept(s); return k && k->id == p.id; }
	bool is_on(const Plan &p, const State &s) const
	{
		if (p.kind == L"baseline") return p.on;
		const Plan *h = s.used(), *one = kept(s);
		if (!h || p.of != h->id) return false;
		if (p.kind == L"set") return p.on;
		return s.useSeasons && (one ? one->id == p.id : season_days(p) != 0);
	}
	std::vector<const Thing *> holds(const Plan &p) const
	{
		std::vector<const Thing *> out; Set but(p.but.begin(), p.but.end());
		for (const auto &h : p.has) if (is_folder(h)) { auto f = byFolder.find(h); if (f != byFolder.end()) for (const auto &i : f->second) if (!but.count(i)) out.push_back(at(i)); }
		for (const auto &h : p.has) if (auto t = at(h)) out.push_back(t);
		return out;
	}
	static const wchar_t *stock_room(const std::wstring &slot)
	{
		for (auto n : ROOMS) if (slot == std::wstring(L"area/") + lower(n) + L".env") return n;
		return nullptr;
	}
	static std::wstring stock_slot(const std::wstring &n) { return L"area/" + lower(n) + L".env"; }
	static std::wstring room_at(const Rooms &r, const std::wstring &slot)
	{
		if (auto n = r.in.find(slot)) return *n;
		auto n = stock_room(slot);
		return n ? n : L"";
	}
	static std::wstring room_at(const State &s, const std::wstring &slot) { return room_at(s.rooms_of(), slot); }
	static std::wstring spot_of(const Rooms &r, const Thing *t) { std::wstring n = room_at(r, t->slot); return n.empty() ? t->slot : n; }
	Wanted wanted(const State &s) const
	{
		std::vector<std::pair<std::pair<int, int>, const Plan *>> on; Wanted out; Set keptOut(s.keptOut.begin(), s.keptOut.end());
		for (const auto &p : s.plans) if (is_on(p, s)) on.push_back({ p.kind == L"season" ? std::make_pair(1, -season_days(p)) : std::make_pair(p.kind == L"set" ? 2 : 0, 0), &p });
		std::stable_sort(on.begin(), on.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
		Dict<std::wstring> last;
		auto fill = [&](const Thing *t, const std::wstring &by) {
			std::wstring n = room_at(s, t->slot);
			if (!n.empty()) {
				if (auto was = last.find(n)) if (*was != t->slot) out.erase(*was);
				last[n] = t->slot;
			}
			out[t->slot] = { t->id, by };
		};
		for (const auto &p : on) for (auto t : holds(*p.second)) if (!keptOut.count(t->id)) fill(t, p.second->id);
		for (const auto &i : s.always) if (auto t = at(i)) fill(t, L"always");
		for (const auto &i : s.handIn) if (auto t = at(i)) fill(t, L"hand");
		return out;
	}
	static void add_mates(Set &slots, const Rooms &s)
	{
		Set rooms;
		for (const auto &x : slots) rooms.insert(room_at(s, x));
		rooms.erase(L"");
		for (auto n : ROOMS) if (rooms.count(n)) slots.insert(stock_slot(n));
		for (const auto &x : s.in) if (rooms.count(x.second)) slots.insert(x.first);
	}
	void one_each(State &s) const
	{
		for (Strs *v : { &s.always, &s.handIn }) {
			Strs out; Set seen;
			for (size_t i = v->size(); i--;) {
				auto t = at((*v)[i]); std::wstring slot = t ? t->slot : (*v)[i]; std::wstring n = room_at(s, slot);
				if (seen.insert(!n.empty() ? L"\n" + n : slot).second) out.insert(out.begin(), (*v)[i]);
			}
			*v = out;
		}
	}
	Set ours(const State &s)
	{
		Set out;
		for (const auto &slot : s.ours) if (occ.has(slot)) out.insert(slot);
		for (const auto &w : wanted(s)) if (w.second.second != L"hand" && w.second.second != L"always") if (auto o = occ.find(w.first)) if (same(*o, at(w.second.first))) out.insert(w.first);
		return out;
	}
	Set whole(const State &s) const
	{
		Set out;
		for (const auto &p : s.plans) if (p.kind == L"baseline" && is_on(p, s)) for (auto t : holds(p)) out.insert(t->kind);
		return out;
	}
	Set by_hand(const State &s) const { Set out; for (const auto &i : s.handIn) if (auto t = at(i)) out.insert(t->slot); return out; }
	static bool early(const Thing *o, const Set &all_of, const Set &filled, const Set &hand) { return all_of.count(o->kind) && !filled.count(o->slot) && !hand.count(o->slot); }
	Changes changes(const State &s, const State *before = nullptr, const Set *only = nullptr, const Set *force = nullptr, bool rest = true)
	{
		Wanted want = wanted(s); Set filled = ours(before ? *before : s), all_of = whole(s), taken; Changes c; Strs slots;
		for (const auto &w : want) taken.insert(room_at(s, w.first));
		taken.erase(L"");
		for (const auto &w : want) slots.push_back(w.first);
		for (const auto &o : occ) if (!want.has(o.first)) slots.push_back(o.first);
		for (const auto &slot : slots) {
			auto there = occ.find(slot); const Thing *o = there ? *there : nullptr, *t = nullptr;
			if (only && !only->count(slot)) continue;
			if (auto w = want.find(slot)) t = at(w->first);
			else if (taken.count(room_at(s, slot)) && !must_stay(slot)) t = nullptr;
			else if ((force && force->count(slot)) || filled.count(slot) || (rest && all_of.count(o->kind) && !must_stay(slot))) {
				if (!all_of.count(o->kind) || must_stay(slot)) if (auto h = s.home.find(slot)) t = at(*h);
				if (!t && must_stay(slot)) {
					t = o;
					auto i = sameName.find(slot);
					if (i != sameName.end()) for (auto x : i->second) if (starts(x->id, L"original/")) { t = x; break; }
				}
			}
			else continue;
			if (o && t && same(o, t)) continue;
			if (o && is_worn(o)) c.stay.push_back(o);
			else if (t) c.puts.push_back({ t->place, t, o });
			else if (o) c.outs.push_back(o);
		}
		Set gone, here = taken;
		for (auto o : c.outs) gone.insert(o->slot);
		for (const auto &o : occ) if (!gone.count(o.first)) here.insert(room_at(s, o.first));
		for (auto n : ROOMS) {
			std::wstring slot = stock_slot(n); auto h = s.home.find(slot); const Thing *t = h ? at(*h) : nullptr;
			if (t && !all_of.count(L"Area") && !occ.has(slot) && !want.has(slot) && !here.count(n) && (!only || only->count(slot))) c.puts.push_back({ t->place, t, nullptr });
		}
		return c;
	}
	static Night usual_night(const Thing *t) { return Night{ t->info->autoNight ? L"auto" : L"tint", L"" }; }
	const Night *own_night(const Thing *t) const
	{
		const Night *n = state.nights.find(t->id);
		if (!n) for (auto x : const_cast<Planner *>(this)->twins(t)) if ((n = state.nights.find(x->id)) != nullptr) break;
		return n;
	}
	Night night_of(const Thing *t, const std::wstring &by = L"")
	{
		const Plan *p = by.empty() ? nullptr : state.find(by);
		for (const Night *n : { p ? p->nights.find(spot_of(state.rooms_of(p), t)) : nullptr, own_night(t) }) if (n) {
			const Thing *o = at(n->id);
			if (!(n->how == L"other" && (!o || same(o, t))) && !(n->how == L"auto" && !t->info->autoNight)) return *n;
		}
		return usual_night(t);
	}
	std::wstring by_of(const Thing *o, const Wanted &want) { auto w = want.find(o->slot); return w && same(o, at(w->first)) ? w->second : L""; }
	Dict<std::wstring> weather_of(const Plan &p, const Thing *t)
	{
		Dict<std::wstring> out;
		if (auto w = p.weather.find(spot_of(state.rooms_of(&p), t))) for (const auto &k : *w) if (auto o = at(k.second)) if (!same(o, t)) out[k.first] = k.second;
		return out;
	}
	void nights_to_plans()
	{
		Set moved, hand;
		for (auto &p : state.plans) if (p.old) {
			Dict<const Thing *> scenes; p.old = false;
			for (auto t : holds(p)) if (t->kind == L"Area") scenes[spot_of(state.rooms_of(&p), t)] = t;
			for (const auto &x : scenes) if (auto n = own_night(x.second)) {
				p.nights[x.first] = *n;
				for (const auto &m : state.nights) if (&m.second == n) moved.insert(m.first);
			}
		}
		if (moved.empty()) return;
		for (const Strs *l : { &state.always, &state.handIn }) for (const auto &i : *l) if (auto t = at(i)) { hand.insert(i); for (auto x : twins(t)) hand.insert(x->id); }
		for (const auto &i : moved) if (!hand.count(i)) state.nights.erase(i);
	}

	static std::wstring make_bin(const std::wstring &where) { std::wstring d = where + L"\\" + random_id(); make_dirs(d); return d; }
	static void carry(const std::vector<Move> &steps, const std::wstring &bin = L"")
	{
		std::string s; size_t n = 0;
		if (!bin.empty()) {
			for (const auto &m : steps) s += (s.empty() ? "[[" : ", [") + quoted(m.first) + ", " + quoted(m.second) + "]";
			replace_file(bin + L"\\steps.json", s.empty() ? "[]" : s + "]");
		}
		while (n < steps.size() && rename_path(steps[n].first, steps[n].second)) n++;
		bool ok = n == steps.size();
		if (!ok) while (n--) rename_path(steps[n].second, steps[n].first);
		if (!bin.empty()) remove_file(bin + L"\\steps.json");
		if (!ok) throw Refused{ STAND_STILL };
	}
	static void copy_file(const std::wstring &a, const std::wstring &b)
	{
		if (CopyFileW(lp(a).c_str(), lp(b).c_str(), FALSE)) { SetFileAttributesW(lp(b).c_str(), FILE_ATTRIBUTE_NORMAL); return; }
		DWORD e = GetLastError();
		note(L"could not copy " + a + L" (" + std::to_wstring(e) + L")");
		remove_file(b);
		throw Refused{ e == ERROR_DISK_FULL ? L"The disk is full." : STAND_STILL };
	}
	std::wstring keep(const Thing *o, Strs &made, Dict<std::wstring> &saved, const std::wstring &folder = SPARE)
	{
		for (auto x : twins(o)) if (starts(x->id, L"lib/" + folder)) return saved[o->id] = x->id;
		std::wstring p, id = spare(o, p, folder);
		make_dirs(dir_of(p));
		made.push_back(p);
		copy_file(o->path, p);
		return saved[o->id] = id;
	}
	std::wstring spare(const Thing *o, std::wstring &p, const std::wstring &folder = SPARE) const
	{
		for (int n = 1;; n++) {
			std::wstring f = n == 1 ? folder : folder + L" " + std::to_wstring(n), rest = L"/Resource/" + o->kind + L"/" + o->file;
			p = lib + L"\\" + f + slashes(rest);
			if (!exists(p)) return L"lib/" + f + rest;
		}
	}
	bool backed(const Thing *t, bool add = false)
	{
		for (int n = 1;; n++) {
			std::wstring p = mine + L"\\Originals\\" + t->kind + L"\\" + std::to_wstring(t->info->number) + (n > 1 ? L" " + std::to_wstring(n) : L"") + L"\\" + t->file; unsigned long long size = 0, time = 0;
			if (!exists(p)) { if (add) { make_dirs(dir_of(p)); copy_file(t->path, p); } return false; }
			if (stat_of(p, size, time) && t->key.substr(t->key.find(L'|')) == L"|" + std::to_wstring(size) + L"|" + std::to_wstring(time)) return true;
		}
	}
	static void drop(const Strs &made, const std::wstring &bin) { for (const auto &p : made) remove_file(p); remove_tree(bin); }
	bool waits(const std::wstring &slot, const Thing *there, const Thing *t = nullptr, const std::vector<const Thing *> &going = {})
	{
		int k = 0;
		while (k < 3 && !(read[k] && starts(slot, lower(KINDS[k]) + L"/"))) k++;
		if (k == 3) return false;
		if (!live) return there || k == 2;
		if (there) return t || k == 2 || busy.count(slot) || is_worn(there);
		if (!t) return false;
		auto was = wentOut.find(slot);
		if (was && !same(was, t)) return true;
		for (auto g : going) if ((g->kind == L"Area") == (k == 2)) for (int n : numbers(t)) if (has_number(g, n)) return true;
		return false;
	}
	void has_left(const std::wstring &slot, const Thing *t, const std::wstring &now) { if (live) { Thing &w = wentOut[slot]; w = *t; w.path = now; w.info = nullptr; } }

	Done carry_out(const std::wstring &what, const State &to, std::vector<Change> puts = {}, const std::vector<const Thing *> &outs = {}, bool rest = false)
	{
		State before = state, now = to; std::vector<Move> steps; Strs made; Dict<std::wstring> saved; std::wstring bin = make_bin(undoGame); Done done; Set leaving, filled = ours(state), hand = by_hand(state), all_of, touched;
		if (rest) all_of = whole(to);
		done.in = (int)puts.size(); done.out = (int)outs.size();
		for (auto o : outs) { leaving.insert(o->id); puts.push_back({ L"", nullptr, o }); }
		Wanted wants = wanted(to); Set taken;
		for (const auto &w : wants) taken.insert(room_at(to, w.first));
		Set places; std::vector<const Thing *> going, gone; Strs goneTo;
		for (const auto &w : now.waiting) places.insert(w.first);
		for (const auto &c : puts) places.insert(c.o ? c.o->slot : lower(c.place));
		for (const auto &s : places) if (auto r = real.find(s)) going.push_back(*r);
		try {
			for (size_t n = 0; n < puts.size(); n++) {
				const Change &c = puts[n]; std::wstring slot = c.o ? c.o->slot : lower(c.place);
				auto own = stock_room(slot); bool aside = c.o && !c.t && own && !wants.has(slot) && taken.count(own);
				if (c.o) {
					auto best = copy_of(c.o); std::wstring home;
					if (early(c.o, all_of, filled, hand)) home = keep(c.o, made, saved, BEFORE);
					else home = best ? best->id : keep(c.o, made, saved);
					if ((!leaving.count(c.o->id) || aside) && !now.home.has(slot) && !filled.count(slot) && (!hand.count(slot) || aside)) now.home[slot] = home;
				}
				auto h = now.home.find(slot);
				if (h && (c.t ? *h == c.t->id : !aside)) now.home.erase(slot);
				auto r = real.find(slot); const Thing *there = r ? *r : nullptr;
				now.waiting.erase(slot);
				if (there && c.t ? same(there, c.t) : !there && !c.t) continue;
				if (waits(slot, there, c.t, going)) { now.waiting[slot] = { c.place, c.t ? c.t->id : L"" }; done.later++; continue; }
				if (there) {
					if (!saved.has(there->id) && twins(there).empty() && !backed(there)) keep(there, made, saved);
					steps.push_back({ there->path, bin + L"\\old" + std::to_wstring(n) });
					gone.push_back(there); goneTo.push_back(steps.back().second);
				}
				if (c.t) {
					std::wstring staged = bin + L"\\new" + std::to_wstring(n);
					copy_file(c.t->path, staged);
					steps.push_back({ staged, game + L"\\Resource\\" + slashes(c.place) });
				}
			}
			rename_ids(now, saved);
			share(before, now);
			try { carry(steps, bin); } catch (...) { share(now, before); throw; }
		}
		catch (...) { drop(made, bin); throw; }
		for (const auto &c : puts) touched.insert(c.t ? c.t->slot : c.o->slot);
		for (size_t i = 0; i < gone.size(); i++) has_left(gone[i]->slot, gone[i], goneTo[i]);
		state = now;
		scan();
		Wanted want = wanted(state); State probe = state;
		probe.ours.clear();
		for (const auto &slot : filled) if (!want.has(slot) && !touched.count(slot)) probe.ours.push_back(slot);
		Set left = ours(probe);
		state.ours.assign(left.begin(), left.end());
		auto more = put_nights(bin); steps.insert(steps.end(), more.begin(), more.end());
		save();
		for (const auto &m : steps) note(L"    " + m.first + L" -> " + m.second);
		remember(what, before, to, steps, made);
		return done;
	}

	void remember(const std::wstring &what, const State &before, const State &now, const std::vector<Move> &steps = {}, const Strs &made = {}, const Strs &gone = {})
	{
		Op op; Strs last;
		op.what = what; op.state = before; op.steps = steps; op.made = made; op.gone = gone;
		op.seasons = before.useSeasons != now.useSeasons; op.season = before.season != now.season; op.day = before.dayNight != now.dayNight; op.all = before.nightAll != now.nightAll; op.weather = before.weather != now.weather;
		Set from; for (const auto &s : steps) from.insert(s.first);
		for (const auto &s : steps) if (!from.count(s.second)) last.push_back(s.second);
		for (const auto &p : last) { Was w; w.path = p; if (is_file(p) && stat_of(p, w.size, w.time)) op.now.push_back(w); }
		ops.push_back(op);
	}

	std::wstring in_room(const std::wstring &n, const Wanted &want) const
	{
		std::wstring best; int rank = 4;
		for (const auto &o : occ) if (room_at(state, o.first) == n) {
			int k = (want.has(o.first) ? 0 : 2) + (stock_room(o.first) ? 0 : 1);
			if (k < rank) { best = o.first; rank = k; }
		}
		return best;
	}
	void write_rooms() const
	{
		Wanted want = wanted(state); std::string text, one;
		for (auto n : ROOMS) {
			auto o = occ.find(in_room(n, want));
			if (!o || (*o)->slot == stock_slot(n)) continue;
			std::wstring file = shown_name((*o)->file);
			to_ansi(std::wstring(n) + L"\t" + ((*o)->info->name.empty() ? file : (*o)->info->name) + L"\t" + file, one); text += one + "\r\n";
		}
		replace_file(mine + L"\\rooms.txt", text);
	}
	void write_menu_order() const
	{
		const Rooms &r = state.rooms_of(); Dict<size_t> order; std::vector<std::pair<size_t, std::wstring>> l; std::string text, one;
		for (size_t i = 0; i < r.order.size(); i++) if (!order.find(r.order[i])) order[r.order[i]] = i;
		for (const auto &o : occ) if (o.second->kind == L"Area") {
			std::wstring spot = room_at(r, o.first); if (spot.empty()) spot = o.first;
			if (auto n = order.find(spot)) l.push_back({ *n, o.second->place.substr(o.second->place.find(L'/') + 1) });
		}
		std::sort(l.begin(), l.end());
		for (const auto &x : l) { to_ansi(x.second, one); text += one + "\r\n"; }
		replace_file(mine + L"\\menuorder.txt", text);
	}
	std::vector<Move> put_nights(const std::wstring &bin)
	{
		Dict<std::pair<std::wstring, const Thing *>> want; Strs lines; std::vector<Move> steps; std::string text, one; int n = 0; Wanted wants = wanted(state);
		for (const auto &o : occ) if (o.second->kind == L"Area") {
			Night k = night_of(o.second, by_of(o.second, wants));
			if (k.how == L"other") want[lower(o.second->file)] = { o.second->file, at(k.id) };
			if (k.how != L"tint") lines.push_back(o.second->file + L"\t" + k.how + (k.tint ? L"\ttint\r\n" : L"\r\n"));
		}
		for (const auto &f : nightFiles) {
			unsigned long long size = 0, time = 0; auto w = want.find(f.first);
			stat_of(f.second, size, time);
			if (w && w->second->key.substr(w->second->key.find(L'|')) == L"|" + std::to_wstring(size) + L"|" + std::to_wstring(time)) want.erase(f.first);
			else steps.push_back({ f.second, bin + L"\\night-old" + std::to_wstring(n) });
			n++;
		}
		make_dirs(nightDir);
		try {
			n = 0;
			for (const auto &w : want) {
				std::wstring staged = bin + L"\\night-new" + std::to_wstring(n++);
				copy_file(w.second.second->path, staged);
				steps.push_back({ staged, nightDir + L"\\" + w.second.first });
			}
			if (!steps.empty()) { carry(steps, bin); find_nights(); }
		} catch (const Refused &) { steps.clear(); }
		std::sort(lines.begin(), lines.end());
		for (const auto &l : lines) { to_ansi(l, one); text += one; }
		replace_file(mine + L"\\daynight.txt", text);
		write_rooms();
		write_menu_order();
		waiting_rooms();
		return steps;
	}
	void waiting_rooms()
	{
		Dict<std::pair<std::wstring, const Thing *>> want; std::map<std::wstring, std::wstring> keep; std::string text, one;
		for (const auto &w : state.waiting) {
			const Thing *t = at(w.second.id);
			if (!t || t->kind != L"Area" || !starts(w.first, L"area/") || !real.find(w.first)) continue;
			std::wstring file = w.second.place.substr(w.second.place.find_last_of(L'/') + 1);
			want[lower(file)] = { file, t };
		}
		auto number = [](const std::wstring &d) { if (d.empty() || d.size() > 9) return -1; for (wchar_t c : d) if (c < L'0' || c > L'9') return -1; return std::stoi(d); };
		for (const auto &d : look_in(soonDir)) {
			const std::wstring dp = soonDir + L"\\" + d.name;
			if (!d.dir) { remove_file(dp); continue; }
			for (const auto &f : look_in(dp)) {
				const std::wstring low = lower(f.name); unsigned long long size = 0, time = 0; auto w = want.find(low); auto k = keep.find(low);
				if (!f.dir && w && number(d.name) >= 0 && stat_of(dp + L"\\" + f.name, size, time) && w->second->key.substr(w->second->key.find(L'|')) == L"|" + std::to_wstring(size) + L"|" + std::to_wstring(time)
					&& (k == keep.end() || number(d.name) < number(k->second))) keep[low] = d.name;
			}
			RemoveDirectoryW(lp(dp).c_str());
		}
		for (const auto &d : look_in(soonDir)) {
			const std::wstring dp = soonDir + L"\\" + d.name;
			if (d.dir) for (const auto &f : look_in(dp)) { auto k = keep.find(lower(f.name)); if (!f.dir && (k == keep.end() || k->second != d.name)) remove_file(dp + L"\\" + f.name); }
			RemoveDirectoryW(lp(dp).c_str());
		}
		std::vector<std::pair<std::wstring, std::pair<std::wstring, const Thing *>>> sorted(want.begin(), want.end());
		std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
		for (const auto &w : sorted) {
			if (!keep.count(w.first)) {
				int n = 1;
				while (GetFileAttributesW(lp(soonDir + L"\\" + std::to_wstring(n) + L"\\" + w.second.first).c_str()) != INVALID_FILE_ATTRIBUTES) n++;
				try { make_dirs(soonDir + L"\\" + std::to_wstring(n)); copy_file(w.second.second->path, soonDir + L"\\" + std::to_wstring(n) + L"\\" + w.second.first); }
				catch (const Refused &) { continue; } catch (DiskError) { continue; }
				keep[w.first] = std::to_wstring(n);
			}
			to_ansi(w.second.first + L"\tResource\\Planner\\Waiting\\" + keep[w.first] + L"\\" + w.second.first, one); text += one + "\r\n";
		}
		replace_file(mine + L"\\waiting.txt", text);
	}
	void find_nights() { nightFiles.clear(); for (const auto &f : look_in(nightDir)) if (!f.dir && ends_with(f.name, L".env")) nightFiles[lower(f.name)] = nightDir + L"\\" + f.name; }

	static void rename_ids(State &s, const Dict<std::wstring> &names)
	{
		if (!names.size()) return;
		auto now = [&](const std::wstring &i) -> std::wstring {
			if (auto n = names.find(i)) return *n;
			for (const auto &n : names) if (is_folder(n.first) && starts(i, n.first)) return n.second + i.substr(n.first.size());
			return i;
		};
		auto list = [&](Strs &v) { for (auto &i : v) i = now(i); };
		for (auto &p : s.plans) { list(p.has); p.has = unique(p.has); list(p.but); p.leaves = true;
			Dict<Night> n; Dict<Dict<std::wstring>> sky;
			for (const auto &x : p.nights) n[x.first] = { x.second.how, x.second.id.empty() ? L"" : now(x.second.id), x.second.tint };
			for (const auto &x : p.weather) for (const auto &k : x.second) sky[x.first][k.first] = now(k.second);
			p.nights = n; p.weather = sky;
		}
		list(s.handIn); s.handIn = unique(s.handIn); list(s.keptOut); s.keptOut = unique(s.keptOut); list(s.always); s.always = unique(s.always);
		Dict<std::wstring> home; Dict<Wait> waiting; Dict<Night> nights;
		for (const auto &h : s.home) home[h.first] = now(h.second);
		for (const auto &w : s.waiting) waiting[w.first] = { w.second.place, now(w.second.id) };
		for (const auto &n : s.nights) nights[now(n.first)] = { n.second.how, n.second.id.empty() ? L"" : now(n.second.id), n.second.tint };
		s.home = home; s.waiting = waiting; s.nights = nights;
	}
	void only_state(const std::wstring &what, const State &s)
	{
		share(state, s);
		remember(what, state, s);
		state = s;
		save();
	}
	static Plan &plan(State &s, const std::wstring &id)
	{
		if (Plan *p = s.find(id)) return *p;
		throw Refused{ L"That plan isn't there any more." };
	}
	Done settle(const std::wstring &what, State s, bool rest = true)
	{
		s.seasonsOn.clear();
		for (const auto &p : s.plans) if (p.kind == L"season" && is_on(p, s)) s.seasonsOn.push_back(p.id);
		std::sort(s.seasonsOn.begin(), s.seasonsOn.end());
		Changes c = changes(s, &state, nullptr, nullptr, rest); Strs stay = files_of(c.stay);
		Done d = carry_out(what, s, c.puts, c.outs, rest);
		d.stay = stay;
		return d;
	}
	void forget(Strs &list, const Set &slots, bool gone) const
	{
		Strs v;
		for (const auto &i : list) { auto t = at(i); if (t ? !slots.count(t->slot) : !gone) v.push_back(i); }
		list = v;
	}
	void forget_hand(State &s, const Set &slots, bool gone) const { forget(s.handIn, slots, gone); }
	static std::wstring house_of(const Rooms &s, const std::wstring &name)
	{
		for (const auto &n : s.house) if (lower(n) == lower(name)) return n;
		throw Refused{ L"That room isn't there any more." };
	}
	void assign(State &s, const Strs &ids, const std::wstring &to, const Plan *p = nullptr) const
	{
		std::wstring name; Rooms &rooms = s.rooms_of(p);
		for (auto n : ROOMS) if (lower(n) == lower(to)) {
			if (must_stay(stock_slot(n))) throw Refused{ L"Only a playscene with that room's own ID can be used there while any_playscenes=0 is in memoryz.ini." };
			name = n;
		}
		if (name.empty() && !to.empty()) name = house_of(rooms, to);
		for (const auto &i : ids) {
			const Thing *t = thing(i);
			if (t->kind != L"Area") throw Refused{ L"Only playscenes can be rooms." };
			if (auto own = room_of(t->info->number)) {
				if (name == own) continue;
				throw Refused{ shown_name(t->file) + L" has the number of the game's own " + own + L", so it can only take the place of that room." };
			}
			if (name.empty()) rooms.in.erase(t->slot); else rooms.in[t->slot] = name;
		}
		one_each(s);
	}
	std::wstring check_folder(const std::wstring &asked) const
	{
		static const wchar_t *const taken[] = { L"con", L"prn", L"aux", L"nul" }; std::wstring name = trimmed(asked);
		if (name.empty()) throw Refused{ L"Type a name first." };
		for (wchar_t c : name) if (c < 0x20 || wcschr(L"\\/:*?\"<>|,", c)) throw Refused{ L"A folder's name can't have any of these in it: \\ / : * ? \" < > | ," };
		std::wstring first = lower(name.substr(0, name.find(L'.')));
		bool no = name[0] == L'.' || name.back() == L'.' || (first.size() == 4 && (starts(first, L"com") || starts(first, L"lpt")) && first[3] >= L'1' && first[3] <= L'9');
		for (auto t : taken) no |= first == t;
		if (no) throw Refused{ L"Windows doesn't allow that name." };
		for (const auto &f : folders()) if (lower(f) == lower(name)) throw Refused{ L"There is already a folder called " + name + L"." };
		return name;
	}
	void check_lib(const std::wstring &folder) const { if (!starts(folder, L"lib/") || folder.size() < 6 || !has(folders(), folder.substr(4, folder.size() - 5))) throw Refused{ L"That folder isn't there any more." }; }

	void recover()
	{
		for (const auto &where : { undoGame, undoLib }) {
			for (const auto &d : look_in(where)) if (d.dir && exists(where + L"\\" + d.name + L"\\steps.json")) {
				J steps = read_json(where + L"\\" + d.name + L"\\steps.json");
				for (size_t i = steps.items.size(); i--;) if (steps.items[i].items.size() == 2) {
					std::wstring a = steps.items[i].items[0].str(), b = steps.items[i].items[1].str();
					if (exists(b) && !exists(a) && rename_path(b, a)) note(L"it stopped halfway last time: " + a + L" is back");
				}
			}
			remove_tree(where);
		}
	}

	struct Dates { int at[4]; bool there[4]; };
	static const wchar_t *season_name(int i) { static const wchar_t *const n[] = { L"winter", L"spring", L"summer", L"fall" }; return n[i]; }
	void loader_lists(Strs &include, Dates &d) const
	{
		std::string t; Strs have = folders(); std::wstring p = loader + L"\\Filez\\config.ini";
		for (bool &b : d.there) b = false;
		if (!exists(p) || !read_file(p, t)) return;
		if (t.compare(0, 3, "\xEF\xBB\xBF") == 0) t = t.substr(3);
		for (const auto &l : tag_lines(t)) {
			std::string s = trimmed_of(t.substr(l.a, l.b - l.a), " \t\r\n"), k = s.substr(0, s.find('=')), v = s.size() > k.size() ? s.substr(k.size() + 1) : ""; int n = atoi(v.substr(0, 4).c_str());
			if (k == "include") { include.clear(); for (const auto &f : split(wide(v, CP_UTF8), L',')) if (has(have, f)) include.push_back(L"lib/" + f + L"/"); }
			wchar_t md[32]; swprintf_s(md, L"%02d-%02d", n / 100, n % 100);
			for (int i = 0; i < 4; i++) if (k == utf8(season_name(i)) + "Start" && v.size() >= 3 && v.size() <= 4 && v.find_first_not_of("0123456789") == std::string::npos && day_of(md)) { d.at[i] = day_of(md); d.there[i] = true; }
		}
	}

public:
	struct Cut {};
	bool read[3] = {};
	bool live = false; Set busy;
	Dict<Thing> wentOut;
	Strs leaving_rooms() const
	{
		Strs v;
		for (const auto &w : state.waiting) if (w.second.id.empty() && starts(w.first, L"area/")) v.push_back(w.first.substr(5));
		return v;
	}
	std::string palette;
	volatile LONG progress = 0, progressOf = 0, stopReading = 0;

	Planner(const std::wstring &game_, const std::wstring &loader_, const std::wstring &day = L"") : game(game_), loader(loader_), fixedDay(day)
	{
		lib = loader + L"\\Filez\\ContentProfiles"; seasonal = loader + L"\\Filez\\SeasonalArea"; original = loader + L"\\baseGameBackups\\Babyz\\Resource";
		mine = game + L"\\Resource\\Planner"; undoGame = mine + L"\\.undo"; undoLib = loader + L"\\Filez\\.planner-undo"; nightDir = mine + L"\\Night"; soonDir = mine + L"\\Waiting"; ini = game + L"\\Resource\\Memoryz\\memoryz.ini";
		if (!is_dir(loader)) throw Refused{ L"The folder with your things isn't there: " + loader };
		make_dirs(mine); make_dirs(lib);
		for (auto k : KINDS) make_dirs(slot_dir(k));
		state.read(read_json(mine + L"\\planner.json"));
		state.to_houses();
		recover();
		read_switches();
		write_seasons();
		write_scene_seasons();
	}

	void scan()
	{
		read_switches();
		if (!cacheRead) read_cache();
		auto found = find_all(); std::vector<std::pair<std::wstring, const File *>> todo; Strs keys; Set seen;
		for (const auto &f : found) {
			keys.push_back(lower(base_of(f.path)) + L"|" + std::to_wstring(f.size) + L"|" + std::to_wstring(f.time));
			auto known = cache.find(keys.back());
			if ((known == cache.end() || (f.kind == 1 && !known->second.counted && !known->second.addon && known->second.bad.empty()) || (f.kind == 0 && !palette.empty() && known->second.w && !known->second.looked) || (f.kind == 2 && !known->second.seasonsRead && !known->second.addon && known->second.bad.empty())) && seen.insert(keys.back()).second) todo.push_back({ keys.back(), &f });
		}
		progress = 0; progressOf = (LONG)todo.size();
		std::vector<Info> infos(todo.size()); volatile LONG next = -1;
		auto reader = [&]() {
			for (size_t n; !stopReading && (n = (size_t)InterlockedIncrement(&next)) < todo.size(); InterlockedIncrement(&progress)) {
				Info &i = infos[n];
				try { i = look_inside(todo[n].second->path, todo[n].second->kind, palette); }
				catch (const BadFile &e) { i.bad = e.why; } catch (DiskError) { i.bad = L"Windows can't open it"; } catch (const std::exception &) { i.bad = L"it is too big"; }
			}
		};
		std::vector<std::thread> crew;
		for (size_t n = 1; n < 4 && n < todo.size(); n++) crew.emplace_back(reader);
		reader();
		for (auto &c : crew) c.join();
		if (stopReading) throw Cut();
		for (size_t n = 0; n < todo.size(); n++) cache[todo[n].first] = infos[n];
		if (!todo.empty()) write_cache();
		all.clear(); things.clear(); occ.clear(); sameName.clear(); byFolder.clear(); addons.clear();
		for (size_t n = 0; n < found.size(); n++) {
			const File &f = found[n]; const Info *i = &cache[keys[n]]; bool inside = starts(f.id, L"game/"); Thing t; t.file = base_of(f.path);
			if (i->addon || !i->bad.empty()) { if (inside) addons.push_back({ t.file, i->bad }); continue; }
			t.id = f.id; t.path = f.path; t.kind = KINDS[f.kind]; t.key = keys[n]; t.size = f.size; t.info = i;
			t.place = t.kind + L"/" + (!inside && room(t) ? room_of(i->number) + std::wstring(L".env") : t.file); t.slot = lower(t.place);
			all.push_back(t); const Thing *p = &all.back();
			things[t.id] = p;
			if (inside) occ[t.slot] = p; else { sameName[t.slot].push_back(p); if (!loose(t)) byFolder[folder_of(t.id)].push_back(t.id); }
		}
		real = occ;
		for (const auto &w : state.waiting) { if (auto t = at(w.second.id)) occ[w.first] = t; else if (w.second.id.empty()) occ.erase(w.first); }
		Set there;
		for (const auto &f : found) if (starts(f.id, L"game/")) there.insert(f.id);
		follow_copies(there);
		nights_to_plans();
		find_nights();
		find_worn();
		progressOf = 0;
	}

	void follow_copies(const Set &there)
	{
		Dict<std::wstring> names; std::vector<Strs *> lists = { &state.handIn, &state.keptOut, &state.always }; Strs said;
		for (auto &p : state.plans) { lists.push_back(&p.has); lists.push_back(&p.but); }
		for (auto l : lists) {
			Strs v;
			for (const auto &i : *l) if (!starts(i, L"game/") || there.count(i)) v.push_back(i);
			*l = v; said.insert(said.end(), v.begin(), v.end());
		}
		for (const auto &n : state.nights) { said.push_back(n.first); said.push_back(n.second.id); }
		for (const auto &p : state.plans) { for (const auto &n : p.nights) said.push_back(n.second.id); for (const auto &w : p.weather) for (const auto &k : w.second) said.push_back(k.second); }
		for (const auto &i : said) if (starts(i, L"game/") && !names.has(i)) if (auto t = at(i)) if (auto x = copy_of(t)) names[i] = x->id;
		rename_ids(state, names);
	}

	bool anything_to_start() const
	{
		if (state.waiting.size()) return true;
		for (const auto &p : state.plans) if (p.kind == L"season" && is_on(p, state) != has(state.seasonsOn, p.id)) return true;
		return false;
	}
	bool start(Done &d)
	{
		scan();
		if (state.waiting.size()) {
			State s = state; Dict<Wait> left; std::vector<Move> steps; Strs made; Dict<std::wstring> saved; std::wstring bin = make_bin(undoGame); int n = -1;
			try {
				for (const auto &w : state.waiting) {
					auto r = real.find(w.first); const Thing *o = r ? *r : nullptr, *t = at(w.second.id); n++;
					if ((!w.second.id.empty() && !t) || (o && t ? same(o, t) : !o && !t)) continue;
					if ((o && is_worn(o)) || waits(w.first, o)) { left[w.first] = w.second; continue; }
					if (o) {
						if (twins(o).empty() && !backed(o)) keep(o, made, saved);
						steps.push_back({ o->path, bin + L"\\old" + std::to_wstring(n) });
					}
					if (t) {
						copy_file(t->path, bin + L"\\new" + std::to_wstring(n));
						steps.push_back({ bin + L"\\new" + std::to_wstring(n), game + L"\\Resource\\" + slashes(w.second.place) });
					}
				}
				carry(steps, bin);
				for (const auto &m : steps) note(L"    " + m.first + L" -> " + m.second);
				s.waiting = left;
				rename_ids(s, saved);
				state = s;
				save();
				scan();
				waiting_rooms();
			} catch (const Refused &) { drop(made, bin); }
		}
		return calendar(d);
	}

	bool calendar(Done &d)
	{
		Strs began, ended;
		for (const auto &p : state.plans) if (p.kind == L"season") {
			bool on = is_on(p, state), was = has(state.seasonsOn, p.id);
			if (on && !was) began.push_back(p.name);
			if (!on && was) ended.push_back(p.name);
		}
		if (began.empty() && ended.empty()) return false;
		d = settle(L"Change of season", state, false);
		d.began = began; d.ended = ended;
		return true;
	}

	std::string listing()
	{
		Wanted want = wanted(state); Dict<std::wstring> stands; Set inside; std::string out = "{\"things\": ["; const char *c = ""; Strs inGame, shelves;
		for (const auto &o : occ) {
			auto tw = twins(o.second); auto w = want.find(o.first); const Thing *best = nullptr;
			if (w) for (auto x : tw) if (x->id == w->first) { best = x; break; }
			if (!best) best = copy_of(o.second);
			if (!best) best = o.second;
			stands[o.first] = best->id; inGame.push_back(best->id);
			for (auto x : tw) inside.insert(x->id);
			inside.insert(o.second->id);
		}
		Set always;
		for (const auto &i : state.always) if (auto t = at(i)) { always.insert(i); for (auto x : twins(t)) always.insert(x->id); }
		for (const auto &x : things) {
			const Thing &t = *x.second; const Info &i = *t.info; bool in = inside.count(t.id) != 0; std::wstring name = shown_name(t.file), sub, dir = t.id.substr(0, t.id.find_last_of(L'/'));
			auto st = stands.find(t.slot);
			if ((starts(t.id, L"game/") || tagged_since(t)) && (!st || *st != t.id)) continue;
			out += c; c = ",\n";
			out += "{\"id\": " + quoted(t.id) + ", \"kind\": " + quoted(t.kind) + ", \"file\": " + quoted(t.file) + ", \"name\": " + quoted(name) + ", \"number\": " + std::to_string(i.number) +
			       ", \"folder\": " + quoted(folder_of(t.id)) + ", \"stamp\": " + quoted(t.key.substr(t.key.find(L'|') + 1)) + ", \"in\": " + (in ? "true" : "false");
			if (!i.name.empty() && lower(i.name) != lower(name)) out += ", \"inside\": " + quoted(i.name);
			if (starts(t.id, L"lib/")) {
				std::wstring usual = L"Resource/" + t.kind; size_t at = dir.find(L'/', 4);
				sub = at == std::wstring::npos ? L"" : dir.substr(at + 1);
				if (starts(lower(sub + L"/"), lower(usual) + L"/")) sub = sub.size() > usual.size() ? sub.substr(usual.size() + 1) : L"";
			}
			else if (starts(t.id, L"seasonal/") && dir.size() > 9) sub = dir.substr(9);
			if (!sub.empty()) out += ", \"sub\": " + quoted(sub);
			if (!i.shelf.empty()) out += ", \"shelf\": " + quoted_list(i.shelf);
			if (!i.colors.empty()) out += ", \"colors\": " + quoted_list(i.colors);
			if (!i.looks.empty()) out += ", \"looks\": " + quoted_list(i.looks);
			if (!i.cats.empty()) out += ", \"cats\": " + quoted_list(i.cats);
			if (i.w) out += ", \"w\": " + std::to_string(i.w) + ", \"h\": " + std::to_string(i.h);
			if (!i.untaggable.empty()) out += ", \"untaggable\": " + quoted(i.untaggable);
			if (t.kind == L"Area") {
				std::wstring r = i.cls; auto o = occ.find(t.slot); std::wstring by = in && o ? by_of(*o, want) : L"";
				for (size_t a; (a = r.find(L"Area_")) != std::wstring::npos;) r.erase(a, 5);
				out += ", \"room\": " + quoted(r) + ", \"slot\": " + quoted(room(t) ? t.slot : L"") + ", \"auto\": " + (i.autoNight ? "true" : "false") + ", \"night\": " + State::night(night_of(&t, by));
				if (!i.seasons.empty()) out += ", \"seasons\": " + quoted_list(i.seasons) + ", \"normal\": " + quoted(i.normal);
				if (!by.empty() && by != L"hand" && by != L"always") out += ", \"by\": " + quoted(by);
				if (loose(t)) out += ", \"loose\": true";
				if (auto n = state.rooms_of().in.find(t.slot)) out += ", \"house\": " + quoted(*n);
				if (always.count(t.id)) out += ", \"always\": true";
			}
			if (!in && occ.has(t.slot)) out += ", \"other\": true";
			if (in && is_worn(&t)) out += ", \"worn\": " + quoted_list(*worn.find(lower(t.file)));
			if (must_stay(t.slot)) out += ", \"needed\": true";
			out += "}";
		}
		for (const auto &f : folders()) shelves.push_back(L"lib/" + f + L"/");
		out += "],\n\"game\": " + quoted_list(inGame) + ", \"folders\": " + quoted_list(shelves) + ", \"addons\": ["; c = ""; bool guard = false;
		for (auto n : BABYSTEPZ) guard |= exists(slot_dir(L"Toyz") + L"\\" + n);
		for (const auto &a : addons) { out += c + ("{\"file\": " + quoted(a.first)) + ", \"why\": " + (a.second.empty() ? "null" : quoted(a.second)) + "}"; c = ", "; }
		auto rep = [&](const std::wstring &slot, int n) -> std::wstring {
			auto o = occ.find(slot);
			if (o && has_number(*o, n)) return *stands.find(slot);
			for (const auto &x : things) if (x.second->slot == slot && has_number(x.second, n) && !leaving(x.second) && !tagged_since(*x.second)) return x.first;
			return L"";
		};
		auto twice = clashes();
		out += "],\n\"plans\": ["; c = "";
		for (const auto &p : state.plans) {
			Dict<Night> nights; Dict<Dict<std::wstring>> sky;
			for (auto t : holds(p)) if (t->kind == L"Area") { nights[t->id] = night_of(t, p.id); auto w = weather_of(p, t); if (w.size()) sky[t->id] = w; }
			out += c + State::plan(p, nights, sky) + ", \"now\": " + (is_on(p, state) ? "true" : "false") + plan_clashes(p, twice, rep) + "}"; c = ",\n"; }
		const Plan *k = kept(state); Changes todo = changes(state); Strs put, gone, include; Dates d; loader_lists(include, d);
		out += std::string("],\n\"useSeasons\": ") + (state.useSeasons ? "true" : "false") + ", \"season\": " + quoted(k ? k->id : L"") + ", \"dayNight\": " + (state.dayNight ? "true" : "false") + ", \"nightAll\": " + (state.nightAll ? "true" : "false") + ", \"weather\": " + (state.weather ? "true" : "false") +
		       ", \"keptOut\": " + quoted_list(state.keptOut) + ", \"handIn\": " + quoted_list(state.handIn) + ", \"menuOrder\": " + quoted_list(state.rooms.order) + ",\n\"rooms\": {"; c = "";
		auto card = [&](const std::wstring &n) {
			std::wstring best = in_room(n, want); auto s = stands.find(best); auto w = want.find(best);
			return "{\"name\": " + quoted(n) + ", \"id\": " + (s ? quoted(*s) : "null") + ", \"by\": " + (w ? quoted(w->second) : "null") + "}";
		};
		for (auto r : ROOMS) { out += c + quoted(stock_slot(r)) + ": " + card(r); c = ", "; }
		out += "}, \"house\": ["; c = "";
		for (const auto &n : state.rooms_of().house) { out += c + card(n); c = ", "; }
		out += "], \"clashes\": ["; c = "";
		for (const auto &x : twice) {
			auto o = occ.find(x.keeps); int now = o && has_number(*o, x.number); const char *d2 = "";
			out += c + ("{\"kind\": " + quoted(x.kind)) + ", \"number\": " + std::to_string(x.number) + ", \"keeps\": " + quoted(rep(x.keeps, x.number)) + ", \"change\": ["; c = ",\n";
			for (const auto &y : x.change) { auto q = occ.find(y.first); now += q && has_number(*q, x.number); out += d2 + ("{\"id\": " + quoted(rep(y.first, x.number))) + ", \"to\": " + std::to_string(y.second) + "}"; d2 = ", "; }
			out += std::string("], \"now\": ") + (now > 1 ? "true}" : "false}");
		}
		out += "],\n\"waiting\": ["; c = "";
		for (const auto &w : state.waiting) {
			auto o = real.find(w.first); std::wstring id; bool comes = at(w.second.id) != nullptr;
			if (comes) id = *stands.find(w.first); else if (o && w.second.id.empty()) { auto tw = twins(*o); id = tw.empty() ? (*o)->id : tw[0]->id; } else continue;
			out += c + ("{\"id\": " + quoted(id)) + ", \"in\": " + (comes ? "true}" : "false}"); c = ", ";
		}
		out += "], \"loader\": {\"include\": " + quoted_list(include) + ", \"starts\": {"; c = "";
		for (int i = 0; i < 4; i++) if (d.there[i]) { out += c + quoted(season_name(i)) + ": " + quoted(date_of(d.at[i])); c = ", "; }
		Set all_of = whole(state), filled = ours(state), hand = by_hand(state); int before = 0;
		for (const auto &p : todo.puts) { put.push_back(p.t->id); before += p.o && early(p.o, all_of, filled, hand); }
		for (auto o : todo.outs) { gone.push_back(*stands.find(o->slot)); before += early(o, all_of, filled, hand); }
		return out + "}}, \"today\": " + quoted(today()) + ",\n\"pending\": {\"in\": " + quoted_list(put) + ", \"out\": " + quoted_list(gone) + ", \"stay\": " + quoted_list(files_of(todo.stay)) +
		       "}, \"early\": " + std::to_string(before) + ", \"guard\": " + (guard ? "true" : "false") + ", \"undo\": " + (ops.empty() ? "null" : quoted(ops.back().what)) + "}";
	}
	size_t count() const { return things.size(); }
	std::string picture_of(const std::wstring &id, const std::string &colors, const wchar_t *&type) const { return picture(thing(id)->path, colors, type); }

	std::string menu_pic(const std::wstring &id, const std::string &png64, bool drop)
	{
		const Thing *t = thing(id); std::string key, png, now;
		if (t->kind != L"Area") throw Refused{ L"Only playscenes have a menu picture." };
		if ((key = menu_key(t->path)).empty()) throw Refused{ L"This playscene has no background picture." };
		const std::wstring f = mine + L"\\Menu\\" + from_ansi(key) + L".png";
		if (drop) { remove_file(f); return "{\"strip\": \"\"}"; }
		if (!png64.empty()) {
			if (!unbase64(png64, png) || png.size() < 8 || png.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) != 0 || png.size() > (4u << 20)) throw Refused{ L"That isn't a picture." };
			make_dirs(dir_of(f)); replace_file(f, png);
			return "{\"strip\": \"" + png64 + "\"}";
		}
		return "{\"strip\": \"" + (exists(f) && read_file(f, now) ? base64(now) : std::string()) + "\"}";
	}

	std::string crop(const std::wstring &id, const J &rect, bool drop)
	{
		const Thing *t = thing(id); std::string key, now; int w = 0, h = 0; long long v[4];
		if (t->kind != L"Area") throw Refused{ L"Only playscenes can be cropped." };
		if ((key = menu_key(t->path)).empty() || !room_size(t->path, w, h)) throw Refused{ L"This playscene has no background picture." };
		const std::wstring f = mine + L"\\Crop\\" + from_ansi(key) + L".txt";
		const std::string size = ", \"size\": [" + std::to_string(w) + ", " + std::to_string(h) + "]}";
		auto answer = [&](const long long *c) { return c ? "{\"crop\": [" + std::to_string(c[0]) + ", " + std::to_string(c[1]) + ", " + std::to_string(c[2]) + ", " + std::to_string(c[3]) + "]" + size : "{\"crop\": null" + size; };
		if (drop) { remove_file(f); return answer(nullptr); }
		if (rect.kind != J::Null) {
			if (rect.kind != J::List || rect.items.size() != 4) throw Refused{ L"That isn't a crop." };
			for (int i = 0; i < 4; i++) { if (rect.items[i].kind != J::Num) throw Refused{ L"That isn't a crop." }; v[i] = rect.items[i].n; }
			if (v[0] < 0 || v[1] < 0 || v[0] > w || v[1] > h || v[2] > w || v[3] > h || v[0] + v[2] > w || v[1] + v[3] > h)
				throw Refused{ L"The crop must be inside the picture (" + std::to_wstring(w) + L" x " + std::to_wstring(h) + L")." };
			if (v[2] < 320 || v[3] < 240) throw Refused{ L"A crop is at least 320 x 240." };
			if (v[0] == 0 && v[1] == 0 && v[2] == w && v[3] == h) { remove_file(f); return answer(nullptr); }
			char line[80]; sprintf_s(line, "%lld %lld %lld %lld\r\n", v[0], v[1], v[2], v[3]);
			make_dirs(dir_of(f)); replace_file(f, line);
			return answer(v);
		}
		if (exists(f) && read_file(f, now)) {
			std::string s = now.substr(0, 256); std::vector<std::string> p; std::string cur;
			for (char c : s + " ") { if (c == ' ' || c == ',' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') { if (!cur.empty()) p.push_back(cur); cur.clear(); } else cur += c; }
			bool ok = p.size() == 4;
			for (int i = 0; ok && i < 4; i++) { ok = !p[i].empty() && p[i].size() < 12 && p[i].find_first_not_of("0123456789") == std::string::npos; if (ok) v[i] = std::stoll(p[i]); }
			if (ok) return answer(v);
		}
		return answer(nullptr);
	}

	Done put(const Strs &ids, const std::wstring &to = L"")
	{
		State s = state; Dict<std::wstring> slots; Set names; Strs out;
		for (const auto &i : ids) slots[thing(i)->slot] = i;
		if (!to.empty()) assign(s, ids, to);
		for (const auto &x : slots) names.insert(x.first);
		add_mates(names, state.rooms_of()); add_mates(names, s.rooms_of());
		for (const auto &i : s.keptOut) if (!has(ids, i)) out.push_back(i);
		s.keptOut = out;
		forget_hand(s, names, true);
		Wanted plans = wanted(s);
		for (const auto &x : slots) { auto w = plans.find(x.first); if (!w || w->first != x.second) s.handIn.push_back(x.second); }
		Changes c = changes(s, &state, &names); Strs stay = files_of(c.stay);
		Done d = carry_out(L"Put in the game", s, c.puts, c.outs);
		d.stay = stay;
		return d;
	}
	Done out(const Strs &ids, int &locked)
	{
		State s = state; Set slots; std::wstring first;
		for (const auto &i : ids) if (in_game(thing(i))) { slots.insert(at(i)->slot); if (first.empty()) first = at(i)->slot; }
		if (slots.empty()) throw Refused{ L"That isn't in the game." };
		forget_hand(s, slots, false); forget(s.always, slots, false);
		for (;;) {
			Strs more;
			for (const auto &w : wanted(s)) if (slots.count(w.first) && in_game(at(w.second.first))) more.push_back(w.second.first);
			if (more.empty()) break;
			s.keptOut.insert(s.keptOut.end(), more.begin(), more.end());
		}
		Set mates = slots; add_mates(mates, s.rooms_of()); int n = 0;
		Changes c = changes(s, &state, &mates, &slots); Strs stay = files_of(c.stay);
		if (c.puts.empty() && c.outs.empty()) {
			const Thing *o = *occ.find(first);
			if (!stay.empty()) throw Refused{ joined(*worn.find(lower(stay[0])), L" and ") + L" is wearing that, so it stays for now." };
			if (o->kind == L"Area") throw Refused{ L"Every room needs a playscene while any_playscenes=0 is in memoryz.ini. Pick another one for it instead." };
			throw Refused{ L"Babyz itself asks for " + shown_name(o->file) + L", so it has to stay." };
		}
		for (const auto &x : c.puts) n += (int)slots.count(lower(x.place));
		for (auto o : c.outs) n += (int)slots.count(o->slot);
		Done d = carry_out(L"Take out of the game", s, c.puts, c.outs);
		d.out = n; d.in = 0; locked = (int)(slots.size() - n - stay.size()); d.stay = stay;
		return d;
	}

	const Plan &baseline(State &s, const std::wstring &of) const
	{
		const Plan *h = of.empty() ? s.used() : &plan(s, of);
		if (!h || h->kind != L"baseline") throw Refused{ L"Make a baseline first, or use one: seasons and sets belong to a baseline." };
		return *h;
	}
	void new_house(const State &s, Plan &p)
	{
		const Rooms &there = s.rooms_of(); Wanted want = wanted(s); std::vector<const Thing *> l; Set slots, names; bool any = false;
		for (auto t : holds(p)) if (t->kind == L"Area") { l.push_back(t); slots.insert(t->slot); }
		for (const auto &q : s.plans) any |= q.kind == L"baseline";
		if (any) {
			for (const auto &x : there.in) if (slots.count(x.first)) { p.rooms.in[x.first] = x.second; names.insert(x.second); }
			for (const auto &n : there.house) if (names.count(n)) p.rooms.house.push_back(n);
			p.rooms.order = there.order;
		}
		else p.rooms = there;
		for (auto t : l) if (in_game(t)) {
			Night n = night_of(t, by_of(*occ.find(t->slot), want)), u = usual_night(t);
			if (n.how != u.how || n.id != u.id || n.tint != u.tint) p.nights[spot_of(p.rooms, t)] = n;
		}
	}
	std::wstring plan_save(const std::wstring &id, const std::wstring &kind, const std::wstring &asked, const Strs &hasThese, const std::wstring &from, const std::wstring &to, const std::wstring &of = L"")
	{
		State s = state; std::wstring name = trimmed(asked); std::string ansi;
		if (name.empty()) throw Refused{ L"Type a name first." };
		if (id.empty()) {
			if (kind != L"baseline" && kind != L"set" && kind != L"season") throw Refused{ L"That isn't a kind of plan." };
			Plan n; n.id = random_id(); n.kind = kind;
			for (const auto &h : hasThese) if (is_folder(h) || at(h)) n.has.push_back(h);
			if (kind == L"baseline") new_house(s, n); else n.of = baseline(s, of).id;
			s.plans.push_back(n);
		}
		Plan &p = id.empty() ? s.plans.back() : plan(s, id);
		for (const auto &q : s.plans) if (lower(q.name) == lower(name) && q.id != p.id && q.of == p.of) throw Refused{ L"There is already a plan called " + name + L"." };
		if (p.kind == L"season") {
			if (!to_ansi(name, ansi)) throw Refused{ L"Babyz can't read some of those letters." };
			bool bad = ansi.size() > 100 || (name[0] == name.back() && (name[0] == L'"' || name[0] == L'\''));
			for (wchar_t c : name) bad |= c < 0x20;
			if (bad) throw Refused{ L"A season's name can have 100 letters at most, and no quotes around it." };
			if (!id.empty() && is_kept(s, p)) s.season = name;
			if (Plan *h = id.empty() ? nullptr : s.find(p.of)) if (lower(h->kept) == lower(p.name)) h->kept = name;
			if (!from.empty()) p.from = from;
			if (!to.empty()) p.to = to;
			if (!day_of(p.from) || !day_of(p.to)) throw Refused{ L"Give the season a first and a last day." };
		}
		p.name = name;
		std::wstring made = p.id;
		only_state((id.empty() ? L"New plan " : L"Change ") + name, s);
		return made;
	}
	size_t plan_change(const std::wstring &id, const Strs &add, const Strs &drop, const std::wstring &to = L"")
	{
		State s = state; Plan &p = plan(s, id); Strs v;
		if (!to.empty()) assign(s, add, to, &p);
		for (const auto &a : add) {
			if (is_folder(a)) { if (starts(a, L"lib/")) check_lib(a); }
			else if (thing(a)->kind == L"Area") {
				Set mates = { at(a)->slot }; add_mates(mates, s.rooms_of(&p)); v.clear();
				for (const auto &h : p.has) if (!at(h) || !mates.count(at(h)->slot)) v.push_back(h);
				p.has = v;
			}
		}
		v = p.has; v.insert(v.end(), add.begin(), add.end()); p.has.clear();
		for (const auto &h : unique(v)) if (!has(drop, h)) p.has.push_back(h);
		v = p.but; p.but.clear(); p.leaves = true;
		for (const auto &d : drop) if (!is_folder(d)) v.push_back(d);
		for (const auto &i : unique(v)) if (!has(add, i)) for (const auto &h : p.has) if (is_folder(h) && starts(i, h)) { p.but.push_back(i); break; }
		size_t n = p.has.size(); std::wstring name = p.name;
		only_state(L"Change " + name, s);
		return n;
	}
	Done plan_delete(const std::wstring &id)
	{
		State s = state; Plan p = plan(s, id); bool was = is_on(p, state);
		const Plan *one = kept(s);
		if (one && (one->id == id || one->of == id)) s.season.clear();
		if (p.kind == L"baseline" && was) s.rooms = p.rooms;
		for (size_t i = s.plans.size(); i--;) if (s.plans[i].id == id || s.plans[i].of == id) s.plans.erase(s.plans.begin() + i);
		return was ? settle(L"Delete " + p.name, s) : carry_out(L"Delete " + p.name, s);
	}
	Done plan_switch(const std::wstring &id, bool on)
	{
		State s = state; Plan &p = plan(s, id); bool season = p.kind == L"season"; std::wstring name = p.name;
		if (season) {
			const Plan &h = plan(s, p.of);
			if (!h.on) throw Refused{ name + L" is a season of " + h.name + L", and that isn't in use." };
			if (!on && !is_kept(s, p)) throw Refused{ L"The calendar chooses the seasons. To end " + name + L" sooner, use another season or change its dates." };
			s.season = on ? name : L""; s.useSeasons |= on;
		}
		Plan *was = s.used();
		if (p.kind == L"baseline" && (on ? was != &p : was == &p)) {
			if (was) { was->kept = s.season; was->on = false; }
			s.season = on && s.season_of(&p, p.kept) ? p.kept : L"";
			if (!on) s.rooms = p.rooms;
		}
		if (!season) p.on = on;
		if (on && is_on(p, s)) {
			Set slots; Strs out;
			for (const auto &q : s.plans) if (q.id == id || (q.of == id && is_on(q, s))) for (auto t : holds(q)) slots.insert(t->slot);
			add_mates(slots, s.rooms_of());
			forget_hand(s, slots, true);
			for (const auto &i : s.keptOut) if (!at(i) || !slots.count(at(i)->slot)) out.push_back(i);
			s.keptOut = out;
		}
		return settle(on || !season ? name + (on ? L" on" : L" off") : L"Seasons by the calendar", s);
	}
	Done use_seasons(bool on) { State s = state; s.useSeasons = on; return settle(on ? L"Seasons on" : L"Seasons off", s); }
	Done update() { return settle(L"Update the game", state); }

	void seasons(const std::wstring &of)
	{
		static const wchar_t *const usual[] = { L"12-01", L"03-01", L"06-01", L"09-01" }; State s = state; Dates d; Strs none; int order[] = { 0, 1, 2, 3 };
		std::wstring home = baseline(s, of).id;
		loader_lists(none, d);
		for (int i = 0; i < 4; i++) if (!d.there[i]) d.at[i] = day_of(usual[i]);
		std::stable_sort(order, order + 4, [&](int a, int b) { return d.at[a] < d.at[b]; });
		for (int i = 0; i < 4; i++) {
			std::wstring n = season_name(order[i]); bool have = false; Plan p;
			for (const auto &q : state.plans) have |= q.of == home && lower(q.name) == n;
			if (have) continue;
			int last = d.at[order[(i + 1) % 4]] - 1;
			p.id = random_id(); p.kind = L"season"; p.of = home; p.name = n; p.name[0] = towupper(n[0]); p.from = date_of(d.at[order[i]]); p.to = date_of(last ? last : 366);
			std::wstring day = L"seasonal/" + n + L"/day/clear/", night = L"seasonal/" + n + L"/night/clear/";
			for (const auto &t : things) if (starts(lower(t.first), day)) {
				p.has.push_back(t.first);
				for (const auto &x : things) if (lower(x.first) == night + lower(t.first).substr(day.size())) { p.nights[spot_of(s.rooms_of(&p), t.second)] = { L"other", x.first }; break; }
			}
			s.plans.push_back(p);
		}
		only_state(L"The four seasons", s);
	}

	Done set_always(const Strs &ids, bool on)
	{
		State s = state; Dict<std::wstring> slots; Set names, mates; Strs out;
		for (const auto &i : ids) slots[thing(i)->slot] = i;
		for (const auto &i : ids) if (at(i)->kind != L"Area") throw Refused{ L"Only playscenes can be seasonless." };
		for (const auto &x : slots) names.insert(x.first);
		forget(s.always, names, true);
		mates = names; add_mates(mates, s.rooms_of());
		if (on) {
			for (const auto &x : slots) s.always.push_back(x.second);
			for (const auto &i : s.keptOut) if (!has(ids, i)) out.push_back(i);
			s.keptOut = out;
			forget_hand(s, mates, true);
			one_each(s);
		}
		Changes c = changes(s, &state, &mates);
		return carry_out(on ? L"Seasonless on" : L"Seasonless off", s, c.puts, c.outs);
	}
	Done set_extras(const std::wstring &id, const Strs &ids, bool on)
	{
		State s = state; Plan &p = plan(s, id); Dict<std::wstring> slots; Set names; Strs out, v;
		for (const auto &i : ids) slots[thing(i)->slot] = i;
		if (p.kind != L"season") throw Refused{ L"Only a season has extra playscenes." };
		for (const auto &i : ids) {
			auto t = at(i);
			if (t->kind != L"Area") throw Refused{ L"Only playscenes can be extra playscenes." };
			if (auto own = room_of(t->info->number)) throw Refused{ shown_name(t->file) + L" has the number of the game's own " + own + L", so it can only take the place of that room." };
			if (auto r = s.rooms_of(&p).in.find(t->slot)) throw Refused{ shown_name(t->file) + L" belongs to the " + *r + L". Choose it for that room instead." };
		}
		for (const auto &x : slots) names.insert(x.first);
		for (auto t : holds(p)) if (names.count(t->slot)) out.push_back(t->id);
		for (const auto &h : p.has) if (!has(out, h)) v.push_back(h);
		p.has = v;
		if (on) {
			for (const auto &x : slots) p.has.push_back(x.second);
			forget(s.always, names, true); forget(s.handIn, names, true); forget(s.keptOut, names, true);
			for (const auto &n : names) s.home.erase(n);
		}
		v = p.but; v.insert(v.end(), out.begin(), out.end()); p.but.clear(); p.leaves = true;
		for (const auto &i : unique(v)) if (!has(p.has, i)) for (const auto &h : p.has) if (is_folder(h) && starts(i, h)) { p.but.push_back(i); break; }
		std::wstring name = p.name;
		Changes c = changes(s, &state, &names, on ? &names : nullptr);
		return carry_out((on ? L"Extra playscenes for " : L"Not extra any more in ") + name, s, c.puts, c.outs);
	}
	Done set_room(const Strs &ids, const std::wstring &to)
	{
		State s = state; Set mates;
		for (const auto &i : ids) mates.insert(thing(i)->slot);
		assign(s, ids, to);
		add_mates(mates, state.rooms_of()); add_mates(mates, s.rooms_of());
		Changes c = changes(s, &state, &mates);
		return carry_out(L"House room", s, c.puts, c.outs);
	}
	std::wstring house_save(const std::wstring &asked, const std::wstring &old, const std::wstring &of = L"")
	{
		State s = state; const Plan *home = of.empty() ? s.used() : s.home_of(&plan(s, of)); Rooms &rooms = home ? s.rooms_of(home) : s.rooms;
		std::wstring name = trimmed(asked), was = old.empty() ? L"" : house_of(rooms, old); bool bad = name.size() > 60, taken = false;
		if (name.empty()) throw Refused{ L"Type a name first." };
		for (wchar_t c : name) bad |= c < 0x20;
		if (bad) throw Refused{ L"A room's name can have 60 letters at most." };
		for (auto r : ROOMS) taken |= lower(r) == lower(name);
		for (const auto &n : rooms.house) taken |= lower(n) == lower(name) && n != was;
		if (taken) throw Refused{ L"There is already a room called " + name + L"." };
		if (was.empty()) rooms.house.push_back(name);
		else {
			for (auto &n : rooms.house) if (n == was) n = name;
			Dict<std::wstring> in;
			for (const auto &x : rooms.in) in[x.first] = x.second == was ? name : x.second;
			rooms.in = in;
			for (auto &n : rooms.order) if (n == was) n = name;
			if (home) rename_spot(s, home->id, was, name);
		}
		only_state(was.empty() ? L"New room " + name : L"Rename " + was, s);
		return name;
	}
	static void rename_spot(State &s, const std::wstring &home, const std::wstring &was, const std::wstring &name)
	{
		for (auto &p : s.plans) if (p.id == home || p.of == home) {
			Dict<Night> n; Dict<Dict<std::wstring>> w;
			for (const auto &x : p.nights) if (x.first != was || !name.empty()) n[x.first == was ? name : x.first] = x.second;
			for (const auto &x : p.weather) if (x.first != was || !name.empty()) w[x.first == was ? name : x.first] = x.second;
			p.nights = n; p.weather = w;
		}
	}
	Done house_delete(const std::wstring &asked, const std::wstring &of = L"")
	{
		State s = state; const Plan *home = of.empty() ? s.used() : s.home_of(&plan(s, of)); Rooms &rooms = home ? s.rooms_of(home) : s.rooms;
		std::wstring name = house_of(rooms, asked); Set slots; Strs left; Dict<std::wstring> in;
		for (const auto &x : rooms.in) if (x.second == name) slots.insert(x.first); else in[x.first] = x.second;
		for (const auto &n : rooms.house) if (n != name) left.push_back(n);
		rooms.house = left; rooms.in = in; left.clear();
		for (const auto &n : rooms.order) if (n != name) left.push_back(n);
		rooms.order = left;
		if (home) rename_spot(s, home->id, name, L"");
		Changes c = changes(s, &state, &slots);
		return carry_out(L"Delete " + name, s, c.puts, c.outs);
	}

	Done menu_order(const Strs &order, const std::wstring &of = L"")
	{
		State s = state; const Plan *home = of.empty() ? s.used() : s.home_of(&plan(s, of)); Rooms &rooms = home ? s.rooms_of(home) : s.rooms; Strs v;
		for (const auto &x : unique(order)) if (!x.empty()) v.push_back(x);
		rooms.order = v;
		return carry_out(L"Order of the house menu", s);
	}

	Done day_night(bool on) { State s = state; s.dayNight = on; return carry_out(on ? L"Day and night on" : L"Day and night off", s); }
	Done night_all(bool on) { State s = state; s.nightAll = on; return carry_out(on ? L"Night over everything" : L"Night over playscenes only", s); }
	Done weather(bool on) { State s = state; s.weather = on; return carry_out(on ? L"Weather on" : L"Weather off", s); }
	void check_other(const Thing *t, const std::wstring &other, const wchar_t *what)
	{
		const Thing *o = thing(other);
		if (o->kind != L"Area") throw Refused{ std::wstring(L"Only a playscene can be the ") + what + L" of a playscene." };
		if (same(o, t)) throw Refused{ L"That is the same playscene." };
	}
	void set_weather(const std::wstring &in, const std::wstring &id, const std::wstring &kind, const std::wstring &other)
	{
		static const wchar_t *const kinds[] = { L"cloudy", L"rain", L"thunder", L"snow", L"blizzard" }; bool known = false;
		const Thing *t = thing(id); State s = state; Plan &p = plan(s, in); Dict<std::wstring> w;
		for (auto k : kinds) known |= kind == k;
		if (t->kind != L"Area" || !known) throw Refused{ L"Only playscenes have weather." };
		if (!other.empty()) check_other(t, other, L"weather");
		std::wstring spot = spot_of(s.rooms_of(&p), t);
		if (auto was = p.weather.find(spot)) for (const auto &x : *was) if (x.first != kind) w[x.first] = x.second;
		if (!other.empty()) w[kind] = other;
		p.weather.erase(spot);
		if (w.size()) p.weather[spot] = w;
		only_state(L"Weather of " + shown_name(t->file), s);
	}
	Done set_night(const std::wstring &id, const std::wstring &how, const std::wstring &other, bool tint, const std::wstring &in = L"")
	{
		const Thing *t = thing(id); State s = state;
		if (t->kind != L"Area" || (how != L"tint" && how != L"day" && how != L"auto" && how != L"other")) throw Refused{ L"Only playscenes have a night." };
		if (how == L"auto" && !t->info->autoNight) throw Refused{ L"This playscene isn't made for Babystepz's day and night." };
		if (how == L"other") check_other(t, other, L"night");
		Night n = { how, how == L"other" ? other : L"", tint && (how == L"other" || how == L"auto") };
		if (!in.empty()) { Plan &p = plan(s, in); p.nights[spot_of(s.rooms_of(&p), t)] = n; }
		else { for (auto x : twins(t)) s.nights.erase(x->id); s.nights[id] = n; }
		return carry_out(L"Night of " + shown_name(t->file), s);
	}

	Done scene_seasons(const std::wstring &id, const std::vector<std::pair<std::wstring, std::wstring>> &seasons, const std::wstring &of = L"")
	{
		const Thing *t = thing(id); State s = state; static const Strs none;
		const Strs &own = t->kind == L"Area" ? t->info->seasons : none;
		if (own.empty()) throw Refused{ L"This playscene has no seasons of its own." };
		Plan *h = of.empty() ? s.used() : s.home_of(&plan(s, of));
		if (!h) throw Refused{ L"Make a house first, or use one: seasons belong to a house." };
		Set ours; std::wstring f = lower(t->file); Dict<std::wstring> chosen;
		for (const auto &p : s.plans) if (p.kind == L"season" && p.of == h->id) ours.insert(p.id);
		if (auto c = h->sceneSeasons.find(f)) chosen = *c;
		for (const auto &x : seasons) {
			if (!ours.count(x.first)) throw Refused{ L"That season belongs to another house." };
			std::wstring want = trimmed(x.second), k; bool found = want.empty();
			for (const auto &n : own) if (!found && lower(n) == lower(want)) { k = n; found = true; }
			if (!found) throw Refused{ shown_name(t->file) + L" has no season \"" + want + L"\"." };
			if (!k.empty()) chosen[x.first] = k; else chosen.erase(x.first);
		}
		if (chosen.size()) h->sceneSeasons[f] = chosen; else h->sceneSeasons.erase(f);
		return carry_out(L"Seasons of " + shown_name(t->file), s);
	}

	struct Tags { std::wstring id; Strs colors, cats; };
	size_t tag(const std::vector<Tags> &items, int &copied)
	{
		struct Job { const Thing *t; Strs colors, cats; std::vector<std::string> raw; std::vector<const Thing *> copies; };
		Dict<Job> jobs; Strs inside; std::vector<Move> steps;
		for (const auto &i : items) if (in_game(thing(i.id))) inside.push_back(i.id);
		if (!inside.empty()) {
			std::wstring one = shown_name(at(inside[0])->file);
			throw Refused{ inside.size() == 1 ? one + L" is in the game, so its tags can't be changed. Take it out first."
				: std::to_wstring(inside.size()) + L" of these are in the game, " + one + L" for one, so no tags were changed. Take them out first." };
		}
		for (const auto &i : items) if (auto o = real.find(at(i.id)->slot)) if (same(*o, at(i.id))) throw Refused{ shown_name(at(i.id)->file) + L" stays in the game until Babyz starts again, so its tags can't be changed yet." };
		for (const auto &it : items) {
			const Thing *t = thing(it.id); Job j; j.t = t; Set seen;
			for (const auto &c : unique(it.colors)) for (auto k : COLORS) if (c == k) j.colors.push_back(c);
			for (const auto &asked : it.cats) {
				std::wstring c; std::string raw; bool bad = false;
				for (wchar_t x : asked) if (!blank(x)) c += x; else if (c.empty() || c.back() != L' ') c += L' ';
				c = trimmed(trimmed(c).substr(0, CAT_LEN));
				for (wchar_t x : c) bad |= x < 0x20 || wcschr(L"[];,#", x);
				if (bad || c.find(L"//") != std::wstring::npos) throw Refused{ L"A category can't have any of these in it: [ ] ; , # //" };
				if (!to_ansi(c, raw)) throw Refused{ L"Babyz can't read some of those letters." };
				if (!c.empty() && seen.insert(lower(c)).second) { j.cats.push_back(c); j.raw.push_back(raw); }
			}
			if (j.cats.size() > MAX_CATS) throw Refused{ shown_name(t->file) + L" would have more than " + std::to_wstring(MAX_CATS) + L" categories." };
			if (t->kind != L"Clothes" || !t->info->untaggable.empty()) throw Refused{ t->file + L" can't be tagged" + (t->info->untaggable.empty() ? L": only clothes have tags." : L": " + t->info->untaggable + L".") };
			if (j.colors == t->info->colors && j.cats == t->info->cats) continue;
			for (auto x : twins(t)) if (starts(x->id, L"lib/")) j.copies.push_back(x);
			jobs[t->slot + L"|" + t->key] = j;
		}
		if (!jobs.size()) return 0;
		std::wstring bin = make_bin(undoLib), file; int n = 0; Dict<std::wstring> own; State s = state, before = state;
		progress = 0; progressOf = (LONG)jobs.size();
		try {
			for (const auto &x : jobs) {
				const Job &j = x.second; std::wstring first = bin + L"\\new" + std::to_wstring(n) + L"-0"; file = j.t->file;
				for (size_t m = 0; m < std::max<size_t>(j.copies.size(), 1); m++) {
					std::wstring end = std::to_wstring(n) + L"-" + std::to_wstring(m), now = bin + L"\\new" + end;
					copy_file(m ? first : j.copies.empty() ? j.t->path : j.copies[0]->path, now);
					if (!m) {
						Name name = numbered(0); WORD lang; std::string text;
						{ Resources r(now); name = clothing_text(r); lang = r.lang(named(L"CLZ"), name); text = r.get(named(L"CLZ"), name); }
						put_resource(now, named(L"CLZ"), name, lang, write_tags(text, j.colors, j.raw));
					}
					if (j.copies.empty()) {
						std::wstring p;
						own[j.t->id] = spare(j.t, p, ORIGINALS);
						make_dirs(dir_of(p));
						steps.push_back({ now, p });
						continue;
					}
					steps.push_back({ j.copies[m]->path, bin + L"\\old" + end }); steps.push_back({ now, j.copies[m]->path });
				}
				n++; InterlockedIncrement(&progress);
			}
			rename_ids(s, own);
			for (auto &p : s.plans) if (has(p.has, L"original/")) for (const auto &o : own) {
				if (has(p.but, o.second)) p.but.push_back(o.first); else if (!has(p.has, o.second)) p.has.push_back(o.second);
			}
			carry(steps, bin);
		}
		catch (const BadFile &e) { remove_tree(bin); throw Refused{ file + L" couldn't be changed, so nothing was: " + e.why + L"." }; }
		catch (DiskError) { remove_tree(bin); throw Refused{ file + L" couldn't be changed, so nothing was: Windows refused." }; }
		catch (...) { remove_tree(bin); throw; }
		for (const auto &m : steps) note(L"    " + m.first + L" -> " + m.second);
		remember(L"Tags", before, s, steps);
		if (own.size()) { state = s; save(); }
		copied = (int)own.size();
		scan();
		return jobs.size();
	}

	struct Clash { std::wstring kind; int number; std::wstring keeps; std::vector<std::pair<std::wstring, int>> change; };
	static std::vector<int> numbers(const Thing *t)
	{
		std::vector<int> v;
		if (!room(*t)) { v = t->info->more; v.insert(v.begin(), t->info->number); }
		return v;
	}
	static bool has_number(const Thing *t, int n) { for (int x : numbers(t)) if (x == n) return true; return false; }
	bool leaving(const Thing *t) const { if (!starts(t->id, L"game/")) return false; auto o = occ.find(t->slot); return !o || *o != t; }
	std::vector<Clash> clashes() const
	{
		std::map<std::pair<std::wstring, int>, std::map<std::wstring, std::vector<const Thing *>>> have; std::map<std::wstring, std::set<int>> used; std::vector<Clash> out;
		for (const auto &x : things) for (int n : numbers(x.second)) {
			std::wstring k = x.second->kind == L"Area" ? L"Area" : L"Toyz"; used[k].insert(n);
			if (leaving(x.second)) continue;
			auto &v = have[{ k, n }][x.second->slot];
			if (v.empty() || v.back() != x.second) v.push_back(x.second);
		}
		for (int n = 5000; n <= 5006; n++) used[L"Area"].insert(n);
		for (const auto &h : have) {
			int n = h.first.second; bool first = false; Clash c; c.kind = h.first.first; c.number = n;
			for (const auto &s : h.second) for (auto t : s.second) first |= t->info->number == n;
			if (h.second.size() < 2 || !first) continue;
			std::vector<std::tuple<bool, bool, bool, bool, std::wstring>> order;
			for (const auto &s : h.second) {
				auto o = occ.find(s.first); bool inside = o && has_number(*o, n), stock = needed(s.first), main = true;
				for (auto t : s.second) { stock |= starts(t->id, L"original/") || starts(t->id, L"seasonal/"); main &= t->info->number == n; }
				order.push_back({ !stock, main, !(inside && is_worn(*o)), !inside, s.first });
			}
			std::sort(order.begin(), order.end());
			c.keeps = std::get<4>(order[0]);
			for (size_t i = 1; i < order.size(); i++) {
				const std::wstring &slot = std::get<4>(order[i]), &kind = h.second.at(slot)[0]->kind; int to = 0;
				if (std::get<0>(order[i])) {
					unsigned low = kind == L"Clothes" ? 16000 : kind == L"Toyz" ? 11100 : 6000, count = (kind == L"Toyz" ? 14999 : 32767) - low + 1, hash = 2166136261u;
					for (char b : utf8(slot)) hash = (hash ^ (unsigned char)b) * 16777619u;
					for (unsigned long long k = 0; k < count && !to; k++) { int x = low + (int)((hash + k) % count); if (used[c.kind].insert(x).second) to = x; }
				}
				if (to || occ.has(slot)) c.change.push_back({ slot, to });
			}
			if (!c.change.empty()) out.push_back(c);
		}
		return out;
	}
	template <class Rep> std::string plan_clashes(const Plan &p, const std::vector<Clash> &all_of_them, Rep rep) const
	{
		std::unordered_map<std::wstring, std::set<int>> held; Strs fix; Set have; int twice = 0, stuck = 0;
		for (auto t : holds(p)) { auto &v = held[t->slot]; for (int n : numbers(t)) v.insert(n); }
		for (const auto &x : all_of_them) {
			bool any = false; size_t there = 0; Strs can;
			auto in = [&](const std::wstring &slot) {
				auto h = held.find(slot); auto o = occ.find(slot); bool own = h != held.end() && h->second.count(x.number);
				any |= own;
				return own || (h == held.end() && o && has_number(*o, x.number));
			};
			there += in(x.keeps);
			for (const auto &y : x.change) if (in(y.first)) { there++; if (y.second) can.push_back(y.first); }
			if (there < 2 || !any) continue;
			if (can.size() == there) can.erase(can.begin());
			twice++; stuck += there - can.size() > 1;
			for (const auto &s : can) { std::wstring id = rep(s, x.number); if (have.insert(id).second) fix.push_back(id); }
		}
		return ", \"twice\": " + std::to_string(twice) + ", \"fix\": " + quoted_list(fix) + ", \"stuck\": " + std::to_string(stuck);
	}
	size_t new_ids(const Strs &ids, int &later)
	{
		Set only; Dict<std::map<int, int>> jobs; State s = state, before = state; std::vector<Move> steps; std::unordered_map<std::wstring, std::wstring> made; Dict<std::wstring> saved; int n = 0; std::wstring file;
		for (const auto &i : ids) only.insert(thing(i)->slot);
		for (const auto &c : clashes()) for (const auto &x : c.change) if (x.second && (only.empty() || only.count(x.first))) jobs[x.first][c.number] = x.second;
		if (!jobs.size()) throw Refused{ L"There is no ID here that has to change." };
		std::wstring bin = make_bin(undoLib);
		progress = 0; progressOf = (LONG)jobs.size();
		auto changed = [&](const Thing *t, const std::map<int, int> &now) {
			std::wstring staged = bin + L"\\new" + std::to_wstring(n++); auto m = made.find(t->key);
			if (m != made.end()) { copy_file(m->second, staged); return staged; }
			backed(t, true);
			copy_file(t->path, staged);
			put_numbers(staged, now);
			return made[t->key] = staged;
		};
		auto any = [](const Thing *t, const std::map<int, int> &now) { for (int x : numbers(t)) if (now.count(x)) return true; return false; };
		try {
			for (const auto &j : jobs) {
				std::vector<const Thing *> copies; auto all_of = sameName.find(j.first); auto r = real.find(j.first);
				file = j.first.substr(j.first.find(L'/') + 1);
				if (all_of != sameName.end()) for (auto t : all_of->second) if (starts(t->id, L"lib/") && any(t, j.second)) copies.push_back(t);
				if (r && !s.waiting.has(j.first) && any(*r, j.second)) {
					const Thing *o = *r; std::wstring id;
					for (auto t : copies) if (same(o, t)) { id = t->id; break; }
					if (id.empty()) {
						std::wstring p;
						id = saved[o->id] = spare(o, p);
						make_dirs(dir_of(p));
						steps.push_back({ changed(o, j.second), p });
					}
					s.waiting[j.first] = { o->place, id }; later++;
				}
				for (auto t : copies) {
					std::wstring now = changed(t, j.second);
					steps.push_back({ t->path, bin + L"\\old" + std::to_wstring(n - 1) }); steps.push_back({ now, t->path });
				}
				InterlockedIncrement(&progress);
			}
			rename_ids(s, saved);
			carry(steps, bin);
		}
		catch (const BadFile &e) { remove_tree(bin); throw Refused{ file + L" couldn't be changed, so nothing was: " + e.why + L"." }; }
		catch (DiskError) { remove_tree(bin); throw Refused{ file + L" couldn't be changed, so nothing was: Windows refused." }; }
		catch (...) { remove_tree(bin); throw; }
		for (const auto &m : steps) note(L"    " + m.first + L" -> " + m.second);
		state = s;
		save();
		remember(L"New IDs", before, state, steps);
		scan();
		return jobs.size();
	}

	std::wstring new_folder(const std::wstring &asked)
	{
		std::wstring name = check_folder(asked), p = lib + L"\\" + name;
		for (auto k : KINDS) make_dirs(p + L"\\Resource\\" + k);
		remember(L"New folder " + name, state, state, {}, {}, { p });
		return L"lib/" + name + L"/";
	}
	std::wstring rename_folder(const std::wstring &folder, const std::wstring &asked)
	{
		check_lib(folder);
		std::wstring old = folder.substr(4, folder.size() - 5), name = trimmed(asked); State s = state; Dict<std::wstring> names;
		if (lower(old) != lower(name)) name = check_folder(asked);
		std::vector<Move> steps = { { lib + L"\\" + old, lib + L"\\" + name } };
		carry(steps);
		names[folder] = L"lib/" + name + L"/";
		rename_ids(s, names);
		remember(L"Rename folder", state, state, steps);
		state = s;
		save();
		scan();
		return L"lib/" + name + L"/";
	}
	size_t move(const Strs &ids, const std::wstring &folder)
	{
		check_lib(folder);
		std::vector<Move> steps, copies; Dict<std::wstring> names; Set taken; Strs done; std::wstring in = folder.substr(4, folder.size() - 5);
		for (const auto &id : ids) {
			const Thing *t = thing(id); bool ofLib = starts(id, L"lib/"); std::wstring now = folder + L"Resource/" + t->kind + L"/" + t->file, p = lib + L"\\" + slashes(now.substr(4));
			if (ofLib && lower(id.substr(0, id.find_last_of(L'/'))) == lower(now.substr(0, now.find_last_of(L'/')))) continue;
			if (exists(p) || !taken.insert(lower(p)).second) throw Refused{ in + L" already has a " + t->file + L"." };
			make_dirs(dir_of(p));
			(ofLib ? steps : copies).push_back({ t->path, p });
			if (ofLib || starts(id, L"game/")) names[id] = now;
		}
		try {
			for (const auto &c : copies) { done.push_back(c.second); copy_file(c.first, c.second); }
			carry(steps);
		} catch (...) { for (const auto &p : done) remove_file(p); throw; }
		if (!steps.empty() || !copies.empty()) {
			State s = state;
			rename_ids(s, names);
			remember(L"Move to " + in, state, state, steps, done);
			state = s;
			save();
			scan();
		}
		return steps.size() + copies.size();
	}

	std::wstring undo()
	{
		if (ops.empty()) throw Refused{ L"There is nothing to undo." };
		Op op = ops.back(); ops.pop_back();
		for (const auto &w : op.now) {
			unsigned long long size, time;
			if (!stat_of(w.path, size, time) || size != w.size || time != w.time) throw Refused{ L"Some of those files were changed outside the planner since, so that can't be undone." };
		}
		for (const auto &d : op.gone) if (any_files(d)) throw Refused{ L"That folder has things in it now, so it stays." };
		State s = op.state; std::vector<Move> back; std::vector<std::pair<const Thing *, std::wstring>> went;
		if (!op.seasons) s.useSeasons = state.useSeasons;
		if (!op.season) s.season = state.season;
		if (!op.day) s.dayNight = state.dayNight;
		if (!op.all) s.nightAll = state.nightAll;
		if (!op.weather) s.weather = state.weather;
		for (size_t i = op.steps.size(); i--;) {
			const std::wstring &a = op.steps[i].first, &b = op.steps[i].second; bool inside = false;
			for (int k = 0; k < 3; k++) inside |= read[k] && dir_of(b) == slot_dir(KINDS[k]);
			std::wstring slot = inside ? lower(base_of(dir_of(b)) + L"/" + base_of(b)) : L""; auto r = real.find(slot);
			if (inside && waits(slot, r ? *r : nullptr)) { s.waiting[slot] = Wait(); continue; }
			if (r) went.push_back({ *r, a });
			back.push_back({ b, a });
		}
		Strs spares; Dict<std::wstring> none;
		for (const auto &m : back) for (const auto &t : real) if (t.second->path == m.first && twins(t.second).empty()) keep(t.second, spares, none);
		share(state, s);
		try { carry(back); } catch (...) { share(s, state); for (const auto &p : spares) remove_file(p); throw; }
		for (const auto &w : went) has_left(w.first->slot, w.first, w.second);
		for (const auto &p : op.made) remove_file(p);
		for (const auto &d : op.gone) remove_tree(d);
		state = s;
		save();
		scan();
		put_nights(make_bin(undoGame));
		return op.what;
	}
};

static std::string did(const Done &d, const std::string &more = "")
{
	return "{\"in\": " + std::to_string(d.in) + ", \"out\": " + std::to_string(d.out) + ", \"later\": " + std::to_string(d.later) + ", \"stay\": " + quoted_list(d.stay) + more + "}";
}
static std::string news_of(const Done &d) { return did(d, ", \"began\": " + quoted_list(d.began) + ", \"ended\": " + quoted_list(d.ended)); }

static std::string planner_job(Planner &p, const std::string &what, const std::string &body, int &code)
{
	std::wstring why;
	try {
		J a = JsonText(body).value(); std::string r;
		if (what == "put") r = did(p.put(a[L"ids"].strs(), a[L"room"].str()));
		else if (what == "out") { int locked = 0; Done d = p.out(a[L"ids"].strs(), locked); r = "{\"out\": " + std::to_string(d.out) + ", \"later\": " + std::to_string(d.later) + ", \"locked\": " + std::to_string(locked) + ", \"stay\": " + quoted_list(d.stay) + "}"; }
		else if (what == "update") r = did(p.update());
		else if (what == "undo") r = "{\"undone\": " + quoted(p.undo()) + "}";
		else if (what == "tag") { std::vector<Planner::Tags> v; for (const auto &i : a[L"items"].items) v.push_back({ i[L"id"].str(), i[L"colors"].strs(), i[L"cats"].strs() }); int own = 0; size_t n = p.tag(v, own); r = "{\"tagged\": " + std::to_string(n) + (own ? ", \"copied\": " + std::to_string(own) : "") + "}"; }
		else if (what == "newIds") { int later = 0; size_t n = p.new_ids(a[L"ids"].strs(), later); r = "{\"fixed\": " + std::to_string(n) + ", \"later\": " + std::to_string(later) + "}"; }
		else if (what == "planSave") r = "{\"id\": " + quoted(p.plan_save(a[L"id"].str(), a[L"kind"].str(), a[L"name"].str(), a[L"has"].strs(), a[L"from"].str(), a[L"to"].str(), a[L"of"].str())) + "}";
		else if (what == "planChange") r = "{\"has\": " + std::to_string(p.plan_change(a[L"id"].str(), a[L"add"].strs(), a[L"drop"].strs(), a[L"room"].str())) + "}";
		else if (what == "planDelete") r = did(p.plan_delete(a[L"id"].str()));
		else if (what == "planSwitch") r = did(p.plan_switch(a[L"id"].str(), a[L"on"].yes()));
		else if (what == "useSeasons") r = did(p.use_seasons(a[L"on"].yes()));
		else if (what == "seasons") { p.seasons(a[L"of"].str()); r = "{}"; }
		else if (what == "dayNight") r = did(p.day_night(a[L"on"].yes()));
		else if (what == "night") r = did(p.set_night(a[L"id"].str(), a[L"how"].str(), a[L"other"].str(), a[L"tint"].yes(), a[L"plan"].str()));
		else if (what == "sceneWeather") { p.set_weather(a[L"plan"].str(), a[L"id"].str(), a[L"kind"].str(), a[L"other"].str()); r = "{}"; }
		else if (what == "menuPic") r = p.menu_pic(a[L"id"].str(), utf8(a[L"png"].str()), a[L"drop"].yes());
		else if (what == "crop") r = p.crop(a[L"id"].str(), a[L"rect"], a[L"drop"].yes());
		else if (what == "nightAll") r = did(p.night_all(a[L"on"].yes()));
		else if (what == "weather") r = did(p.weather(a[L"on"].yes()));
		else if (what == "always") r = did(p.set_always(a[L"ids"].strs(), a[L"on"].yes()));
		else if (what == "extras") r = did(p.set_extras(a[L"id"].str(), a[L"ids"].strs(), a[L"on"].yes()));
		else if (what == "roomOf") r = did(p.set_room(a[L"ids"].strs(), a[L"room"].str()));
		else if (what == "houseSave") r = "{\"name\": " + quoted(p.house_save(a[L"name"].str(), a[L"old"].str(), a[L"of"].str())) + "}";
		else if (what == "houseDelete") r = did(p.house_delete(a[L"name"].str(), a[L"of"].str()));
		else if (what == "menuOrder") r = did(p.menu_order(a[L"order"].strs(), a[L"of"].str()));
		else if (what == "sceneSeasons") {
			std::vector<std::pair<std::wstring, std::wstring>> v;
			for (const auto &x : a[L"seasons"].items) v.push_back({ x.items.size() > 0 ? x.items[0].str() : L"", x.items.size() > 1 ? x.items[1].str() : L"" });
			r = did(p.scene_seasons(a[L"id"].str(), v, a[L"of"].str()));
		}
		else if (what == "newFolder") r = "{\"folder\": " + quoted(p.new_folder(a[L"name"].str())) + "}";
		else if (what == "renameFolder") r = "{\"folder\": " + quoted(p.rename_folder(a[L"folder"].str(), a[L"name"].str())) + "}";
		else if (what == "move") r = "{\"moved\": " + std::to_string(p.move(a[L"ids"].strs(), a[L"folder"].str())) + "}";
		else { code = 404; return "{\"error\": \"not here\"}"; }
		code = 200;
		return "{\"result\": " + r + ", \"list\": " + p.listing() + "}";
	}
	catch (const Refused &x) { why = x.why; }
	catch (DiskError) { why = STAND_STILL; }
	catch (BadJson) { why = L"The page sent something that can't be read."; }
	catch (const std::exception &) { why = L"That didn't work."; }
	code = 409;
	return "{\"error\": " + quoted(why) + "}";
}
