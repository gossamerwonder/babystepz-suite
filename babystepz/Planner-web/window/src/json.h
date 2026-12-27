#pragma once
#include "../../../BabyBook-web/window/src/skin.h"
#include <unordered_map>

typedef std::vector<std::wstring> Strs;
typedef std::set<std::wstring> Set;

template <class V> class Dict {
	std::vector<std::pair<std::wstring, V>> v; std::unordered_map<std::wstring, size_t> at;
public:
	const V *find(const std::wstring &k) const { auto i = at.find(k); return i == at.end() ? nullptr : &v[i->second].second; }
	V *find(const std::wstring &k) { auto i = at.find(k); return i == at.end() ? nullptr : &v[i->second].second; }
	bool has(const std::wstring &k) const { return at.count(k) != 0; }
	V &operator[](const std::wstring &k) { auto r = at.insert({ k, v.size() }); if (r.second) v.push_back({ k, V() }); return v[r.first->second].second; }
	void erase(const std::wstring &k)
	{
		auto i = at.find(k);
		if (i == at.end()) return;
		size_t n = i->second; at.erase(i); v.erase(v.begin() + n);
		for (; n < v.size(); n++) at[v[n].first] = n;
	}
	void clear() { v.clear(); at.clear(); }
	size_t size() const { return v.size(); }
	auto begin() const { return v.begin(); }
	auto end() const { return v.end(); }
};

struct J {
	enum Kind { Null, Bool, Num, Str, List, Obj } kind = Null;
	long long n = 0; std::wstring s; std::vector<J> items; std::vector<std::pair<std::wstring, J>> fields;

	const J &operator[](const wchar_t *name) const { static const J none; for (const auto &f : fields) if (f.first == name) return f.second; return none; }
	bool yes(bool other = false) const { return kind == Bool || kind == Num ? n != 0 : other; }
	std::wstring str() const { return kind == Str ? s : L""; }
	Strs strs() const { Strs v; for (const auto &i : items) if (i.kind == Str) v.push_back(i.s); return v; }
};

struct BadJson {};

class JsonText {
	const std::string &t; size_t i = 0;
	char next() { while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n')) i++; if (i >= t.size()) throw BadJson(); return t[i]; }
	void want(char c) { if (next() != c) throw BadJson(); i++; }
	std::wstring string()
	{
		std::wstring out; std::string run;
		want('"');
		for (; i < t.size() && t[i] != '"'; i++) {
			if (t[i] != '\\') { run += t[i]; continue; }
			out += wide(run, CP_UTF8); run.clear();
			if (++i >= t.size()) throw BadJson();
			const char *from = "\"\\/bfnrt", *to = "\"\\/\b\f\n\r\t", *at = strchr(from, t[i]);
			if (t[i] == 'u') {
				unsigned v = 0;
				for (int k = 0; k < 4; k++) { if (++i >= t.size() || !isxdigit((unsigned char)t[i])) throw BadJson(); v = v * 16 + (t[i] <= '9' ? t[i] - '0' : (t[i] | 32) - 'a' + 10); }
				out += (wchar_t)v;
			}
			else if (at && *at) out += (wchar_t)to[at - from]; else throw BadJson();
		}
		if (i >= t.size()) throw BadJson();
		i++;
		return out + wide(run, CP_UTF8);
	}
public:
	explicit JsonText(const std::string &text) : t(text) {}
	J value(int depth = 0)
	{
		J v; char c = next();
		if (depth > 12) throw BadJson();
		if (c == '"') { v.kind = J::Str; v.s = string(); }
		else if (c == '[') { v.kind = J::List; for (i++; next() != ']';) { if (!v.items.empty()) want(','); v.items.push_back(value(depth + 1)); } i++; }
		else if (c == '{') { v.kind = J::Obj; for (i++; next() != '}';) { if (!v.fields.empty()) want(','); next(); std::wstring k = string(); want(':'); v.fields.push_back({ k, value(depth + 1) }); } i++; }
		else {
			size_t from = i; while (i < t.size() && !strchr(",]} \t\r\n", t[i])) i++;
			std::string w = t.substr(from, i - from);
			if (w == "true" || w == "false") { v.kind = J::Bool; v.n = w == "true"; }
			else if (w != "null") { char *end; v.kind = J::Num; v.n = _strtoi64(w.c_str(), &end, 10); if (end == w.c_str()) throw BadJson(); }
		}
		return v;
	}
};

static J read_json(const std::wstring &path)
{
	std::string t;
	try { if (exists(path) && read_file(path, t, 256 << 20)) return JsonText(t).value(); } catch (BadJson) { note(L"can't be read: " + path); }
	return J();
}

static std::string quoted_list(const Strs &v)
{
	std::string out = "[";
	for (const auto &s : v) out += (out.size() > 1 ? ", " : "") + quoted(s);
	return out + "]";
}
