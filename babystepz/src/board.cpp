#include "board.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

typedef int  (__fastcall *FnWordForString)(void *dict, void *edx, char *s);
typedef int  (__fastcall *FnConceptForWord)(void *dict, void *edx, int word, void *baby);
typedef void (__fastcall *FnSetFocus)(void *focus, void *edx, void *character);
typedef bool (__fastcall *FnBool)(void *self, void *edx);
typedef int  (__fastcall *FnIntArg)(void *self, void *edx, int arg);
typedef void (__fastcall *FnReact)(void *self, void *edx, int concept);

static BoardEnv   g_env;
static bool       g_bound, g_names;
static int        g_faceWord[2], g_faceConcept[2];

enum QKind { Q_WORD = 0, Q_NAME, Q_SOUND };
static const char *const KIND_TEXT[3] = { "word", "name", "sound" };
struct Queued { int kind, word, concept; void *baby; unsigned line; DWORD at; char text[40]; };
enum { QCAP = 32, MAX_TOKENS = 16, MAX_PHRASE = 4,
       MAX_LIST = 4096, MAX_KIDS = 64, MAX_ADOPTED = 1024, KEY_LEN = 64, SHOWN_LEN = 32, RAW_NAME = 0x100 };
static Queued     g_q[QCAP];
static unsigned   g_qHead, g_qCount, g_line;
static BoardStats g_stats;
static DWORD      g_busySince;
static bool       g_stallLogged, g_faultLogged;

static void blog(const char *fmt, ...)
{
	char b[700]; va_list ap; int n;
	if (!g_env.log) return;
	va_start(ap, fmt); n = _vsnprintf(b, sizeof(b) - 1, fmt, ap); va_end(ap);
	if (n < 0) n = sizeof(b) - 1; b[n] = 0;
	g_env.log("%s", b);
}

static void append(char *dst, unsigned cap, const char *sep, const char *s)
{
	size_t n = strlen(dst);
	if (n && n + strlen(sep) < cap) { strcpy_s(dst + n, cap - n, sep); n += strlen(sep); }
	if (n < cap) strncpy_s(dst + n, cap - n, s, _TRUNCATE);
}

static int lookup_word(const char *s)
{
	char buf[160]; int w = -1;
	strncpy_s(buf, s, _TRUNCATE);
	__try { w = ((FnWordForString)g_env.fnWordForString)(g_env.dictionary, 0, buf); }
	__except (EXCEPTION_EXECUTE_HANDLER) { w = -3; }
	return w;
}

static int concept_of(int word, void *baby)
{
	int c = -99;
	__try { c = ((FnConceptForWord)g_env.fnConceptForWord)(g_env.dictionary, 0, word, baby); }
	__except (EXCEPTION_EXECUTE_HANDLER) { c = -99; }
	return c;
}

static bool rd_int(const void *at, int *v)   { __try { *v = *(const int *)at;   return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool rd_ptr(const void *at, void **v) { __try { *v = *(void *const *)at; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

static bool vcall_bool(void *obj, unsigned slot, bool *v)
{
	__try { *v = ((FnBool)(*(void ***)obj)[slot])(obj, 0); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool vcall_int(void *obj, unsigned slot, int arg, int *v)
{
	__try { *v = ((FnIntArg)(*(void ***)obj)[slot])(obj, 0, arg); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

struct Kid { void *sprite; bool door; char key[KEY_LEN], first[KEY_LEN]; char shown[SHOWN_LEN]; };
static Kid      g_kids[MAX_KIDS];
static int      g_nKids, g_nAdopted;
static char     g_adoptedKey[MAX_ADOPTED][KEY_LEN], g_adoptedFirst[MAX_ADOPTED][KEY_LEN], g_adoptedShown[MAX_ADOPTED][SHOWN_LEN];
static void    *g_focusWho;
static char     g_focusName[SHOWN_LEN];

static bool read_name(const void *at, char *raw)
{
	unsigned n = g_env.nameLen < RAW_NAME ? g_env.nameLen : RAW_NAME;
	__try { memcpy(raw, at, n); raw[n] = 0; return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { raw[0] = 0; return false; }
}

static void fold(const char *src, char *dst, unsigned cap)
{
	unsigned i, o = 0; bool gap = false;
	for (i = 0; src[i]; i++) {
		unsigned char ch = (unsigned char)src[i];
		if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch - 'A' + 'a');
		if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))) { gap = true; continue; }
		if (o + (gap && o ? 2u : 1u) >= cap) { dst[0] = 0; return; }
		if (gap && o) dst[o++] = ' ';
		gap = false;
		dst[o++] = (char)ch;
	}
	dst[o] = 0;
}

static void first_name(const char *src, char *dst, unsigned cap)
{
	char part[RAW_NAME + 1]; unsigned i = 0, o = 0;
	while (src[i] == ' ') i++;
	while (src[i] && src[i] != ' ' && o < RAW_NAME) part[o++] = src[i++];
	part[o] = 0;
	while (src[i] == ' ') i++;
	if (!src[i] || !o) { dst[0] = 0; return; }
	fold(part, dst, cap);
}

static void shown_name(const char *src, char *dst, unsigned cap)
{
	unsigned i, o = 0;
	for (i = 0; src[i] && o + 1 < cap; i++) {
		unsigned char ch = (unsigned char)src[i];
		if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
		    ch == ' ' || ch == '-' || ch == '\'' || ch == '.')
			dst[o++] = (char)ch;
	}
	while (o && dst[o - 1] == ' ') o--;
	dst[o] = 0;
}

static void name_of(void *sprite, char *dst, unsigned cap)
{
	char raw[RAW_NAME + 1];
	if (!read_name((const char *)sprite + g_env.offName, raw)) { _snprintf(dst, cap, "sprite %p", sprite); dst[cap - 1] = 0; return; }
	shown_name(raw, dst, cap);
	if (!dst[0]) { _snprintf(dst, cap, "a baby with no name"); dst[cap - 1] = 0; }
}

static bool sprite_list(void ***items, int *count, char *why, unsigned cap)
{
	if (!rd_ptr((const char *)g_env.spriteList + g_env.offListData, (void **)items) ||
	    !rd_int((const char *)g_env.spriteList + g_env.offListCount, count)) {
		_snprintf(why, cap, "the list of sprites that hear words could not be read"); return false;
	}
	if (*count < 0 || *count > MAX_LIST || (*count && !*items)) {
		_snprintf(why, cap, "the list of sprites that hear words looks wrong (count %d)", *count); return false;
	}
	return true;
}

static bool snapshot(char *why, unsigned cap)
{
	void **items, *s, *data; int count, i; bool baby; char raw[RAW_NAME + 1];
	g_nKids = g_nAdopted = 0;
	if (!sprite_list(&items, &count, why, cap)) return false;
	for (i = 0; i < count; i++) {
		if (!rd_ptr(items + i, &s)) { _snprintf(why, cap, "sprite %d of %d could not be read", i, count); return false; }
		if (!s) continue;
		if (!vcall_bool(s, g_env.vslotIsBaby, &baby)) { _snprintf(why, cap, "asking sprite %p whether it is a baby faulted", s); return false; }
		if (!baby) continue;
		if (g_nKids == MAX_KIDS) { _snprintf(why, cap, "more than %d babies hear words", (int)MAX_KIDS); return false; }
		Kid &k = g_kids[g_nKids];
		k.sprite = s;
		if (!vcall_bool(s, g_env.vslotBehindDoor, &k.door)) { _snprintf(why, cap, "asking a baby whether it is behind the pet door faulted"); return false; }
		if (!read_name((const char *)s + g_env.offName, raw)) { _snprintf(why, cap, "a baby's name could not be read"); return false; }
		fold(raw, k.key, sizeof(k.key));
		first_name(raw, k.first, sizeof(k.first));
		shown_name(raw, k.shown, sizeof(k.shown));
		g_nKids++;
	}
	if (!rd_ptr((const char *)g_env.adoptedList + g_env.offListData, &data) ||
	    !rd_int((const char *)g_env.adoptedList + g_env.offListCount, &count)) {
		_snprintf(why, cap, "the adopted babies' list could not be read"); return false;
	}
	if (count < 0 || count > MAX_ADOPTED || (count && !data)) {
		_snprintf(why, cap, "the adopted babies' list has %d entries (more than %d, or unreadable)", count, (int)MAX_ADOPTED); return false;
	}
	for (i = 0; i < count; i++) {
		if (!read_name((const char *)data + (unsigned)i * g_env.adoptedStride + g_env.offAdoptedName, raw)) {
			_snprintf(why, cap, "adopted baby %d's name could not be read", i); return false;
		}
		fold(raw, g_adoptedKey[i], KEY_LEN);
		first_name(raw, g_adoptedFirst[i], KEY_LEN);
		shown_name(raw, g_adoptedShown[i], SHOWN_LEN);
	}
	g_nAdopted = count;
	return true;
}

static int kids_called(const char *key, int *which)
{
	int i, n = 0;
	for (i = 0; i < g_nKids; i++)
		if (g_kids[i].key[0] && strcmp(g_kids[i].key, key) == 0) { if (!n) *which = i; n++; }
	return n;
}

static int kids_first_called(const char *key, int *which)
{
	int i, n = 0;
	for (i = 0; i < g_nKids; i++)
		if (g_kids[i].first[0] && strcmp(g_kids[i].first, key) == 0) { if (!n) *which = i; n++; }
	return n;
}

static int adopted_first_called(const char *key)
{
	int i;
	for (i = 0; i < g_nAdopted; i++) if (g_adoptedFirst[i][0] && strcmp(g_adoptedFirst[i], key) == 0) return i;
	return -1;
}

static int adopted_called(const char *key)
{
	int i;
	for (i = 0; i < g_nAdopted; i++) if (g_adoptedKey[i][0] && strcmp(g_adoptedKey[i], key) == 0) return i;
	return -1;
}

static bool still_here(void *baby, char *why, unsigned cap)
{
	void **items, *s; int count, i; bool b;
	if (!sprite_list(&items, &count, why, cap)) return false;
	for (i = 0; i < count; i++) {
		if (!rd_ptr(items + i, &s)) { _snprintf(why, cap, "the sprite list could not be read"); return false; }
		if (s == baby) break;
	}
	if (i == count)                                      { _snprintf(why, cap, "is no longer here"); return false; }
	if (!vcall_bool(baby, g_env.vslotIsBaby, &b) || !b) { _snprintf(why, cap, "is no longer a baby the board can read"); return false; }
	if (!vcall_bool(baby, g_env.vslotBehindDoor, &b))    { _snprintf(why, cap, "could not be asked about the pet door"); return false; }
	if (b)                                               { _snprintf(why, cap, "went behind the pet door"); return false; }
	return true;
}

static bool set_focus(void *baby)
{
	__try { ((FnSetFocus)g_env.fnSetFocus)(g_env.focus, 0, baby); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool board_watch_focus(void)
{
	void *who = NULL;
	char nm[SHOWN_LEN];
	if (!g_bound || !g_names) return false;
	if (!rd_ptr((const char *)g_env.focus + g_env.offFocusCharacter, &who)) who = NULL;
	if (who == g_focusWho) return false;
	if (who) {
		name_of(who, nm, sizeof(nm));
		blog("board: the voice focus is now on %s: until it lapses, other babies ignore every word but their own name", nm);
		strncpy_s(g_focusName, nm, _TRUNCATE);
	} else {
		blog("board: the voice focus on %s lapsed: every baby hears words again", g_focusName);
		g_focusName[0] = 0;
	}
	g_focusWho = who;
	return true;
}

bool board_focus_name(char *buf, unsigned cap)
{
	if (!g_names || !g_focusWho || !buf || !cap) return false;
	strncpy_s(buf, cap, g_focusName, _TRUNCATE);
	return true;
}

static bool dict_int(unsigned off, int *v) { return rd_int((const char *)g_env.dictionary + off, v); }

BoardBind board_bind(const BoardEnv &env, char *why, unsigned cap)
{
	const char *words[2] = { env.goodWord, env.badWord };
	const int   want[2]  = { env.goodConcept, env.badConcept };
	int concepts = 0, spellings = 0, i, w, c;
	g_env = env; g_bound = false; g_names = false;
	g_focusWho = NULL; g_focusName[0] = 0;
	if (why && cap) why[0] = 0;
	if (!env.voiceRecCell || !env.dictionary || !env.fnWordForString || !env.fnConceptForWord || !env.goodWord || !env.badWord) {
		if (why) _snprintf(why, cap, "the board was given an incomplete environment");
		return BOARD_REFUSED;
	}
	if (env.spriteList && (!env.adoptedList || !env.focus || !env.fnSetFocus || !env.nameLen || env.nameLen > RAW_NAME ||
	                       !env.adoptedStride || !env.vslotIsBaby || !env.vslotBehindDoor || !env.vslotAdoptedIndex)) {
		if (why) _snprintf(why, cap, "the board was given an incomplete environment for names");
		return BOARD_REFUSED;
	}
	if (!dict_int(env.offConceptCount, &concepts) || !dict_int(env.offWordCount, &spellings)) {
		if (why) _snprintf(why, cap, "the dictionary could not be read");
		return BOARD_REFUSED;
	}
	if (concepts <= 0) {
		if (why) _snprintf(why, cap, "the dictionary has no concepts yet");
		return BOARD_NOT_READY;
	}
	for (i = 0; i < 2; i++) {
		w = lookup_word(words[i]);
		if (w == -3) { if (why) _snprintf(why, cap, "looking up \"%s\" faulted", words[i]); return BOARD_REFUSED; }
		if (w < 0)   { if (why) _snprintf(why, cap, "\"%s\" is not in the dictionary (%d concepts, %d spellings so far)", words[i], concepts, spellings); return BOARD_NOT_READY; }
		c = concept_of(w, NULL);
		if (c != want[i]) {
			if (why) _snprintf(why, cap, "\"%s\" is word %d, which the game maps to concept %d, not %d", words[i], w, c, want[i]);
			return BOARD_REFUSED;
		}
		g_faceWord[i] = w; g_faceConcept[i] = c;
	}
	c = concept_of(env.soundWord, NULL);
	if (c != env.soundConcept) {
		if (why) _snprintf(why, cap, "word %d (an unknown sound) maps to concept %d, not %d", env.soundWord, c, env.soundConcept);
		return BOARD_REFUSED;
	}
	g_names = env.spriteList != NULL;
	g_bound = true;
	blog("board: dictionary has %d concepts and %d spellings; \"%s\" is word %d (concept %d), \"%s\" is word %d (concept %d); "
	     "an unknown word is said as %d (concept %d)",
	     concepts, spellings, words[0], g_faceWord[0], g_faceConcept[0], words[1], g_faceWord[1], g_faceConcept[1], env.soundWord, c);
	if (g_names)
		blog("board: names are on: a typed name gives that baby the voice focus, then says word %d + its adoption index", env.nameWordBase);
	else
		blog("board: names are OFF: a typed name is an unknown word, and every baby hears every word");
	return BOARD_BOUND;
}

static bool enqueue(int kind, int word, int concept, void *baby, unsigned line, const char *text)
{
	if (g_qCount >= QCAP) { g_stats.dropped++; return false; }
	Queued &q = g_q[(g_qHead + g_qCount) % QCAP];
	q.kind = kind; q.word = word; q.concept = concept; q.baby = baby; q.line = line; q.at = GetTickCount();
	strncpy_s(q.text, text, _TRUNCATE);
	g_qCount++; g_stats.said++;
	return true;
}

static void pop(void) { g_qHead = (g_qHead + 1) % QCAP; g_qCount--; }

static unsigned drop_line(unsigned line)
{
	unsigned n = 0;
	do { pop(); n++; } while (line && g_qCount && g_q[g_qHead].line == line);
	g_stats.dropped += n;
	return n;
}

bool board_say_face(BoardFace f, const char *why)
{
	const char *word;
	bool ok;
	if (!g_bound || (f != FACE_GOOD && f != FACE_BAD)) return false;
	word = f == FACE_GOOD ? g_env.goodWord : g_env.badWord;
	ok = enqueue(Q_WORD, g_faceWord[f], g_faceConcept[f], NULL, 0, word);
	blog("board: %s -> \"%s\"%s", why, word, ok ? "" : "  DROPPED: 32 words already waiting");
	return ok;
}

static bool react_one(void *baby)
{
	__try { ((FnReact)g_env.fnReact)(baby, 0, g_env.reactConcept); return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool board_wink(BoardWink *out)
{
	BoardWink w; void **items, *s, *kids[MAX_KIDS]; int count, i, n = 0; bool baby; char why[120];
	memset(&w, 0, sizeof(w));
	if (!g_bound)                 { w.refused = true; _snprintf(w.refusedWhy, sizeof(w.refusedWhy), "the board is not bound yet"); }
	else if (!g_env.fnReact)      { w.refused = true; _snprintf(w.refusedWhy, sizeof(w.refusedWhy), "the wink is off"); }
	else if (!g_env.spriteList)   { w.refused = true; _snprintf(w.refusedWhy, sizeof(w.refusedWhy), "no list of babies (names are off)"); }
	else if (!sprite_list(&items, &count, why, sizeof(why))) { w.refused = true; _snprintf(w.refusedWhy, sizeof(w.refusedWhy), "%s", why); }
	else {
		for (i = 0; i < count && !w.refused; i++) {
			if (!rd_ptr(items + i, &s)) { w.refused = true; _snprintf(w.refusedWhy, sizeof(w.refusedWhy), "sprite %d of %d could not be read", i, count); break; }
			if (!s) continue;
			if (!vcall_bool(s, g_env.vslotIsBaby, &baby)) { w.refused = true; _snprintf(w.refusedWhy, sizeof(w.refusedWhy), "asking a sprite whether it is a baby faulted"); break; }
			if (!baby) continue;
			if (n == MAX_KIDS) { w.refused = true; _snprintf(w.refusedWhy, sizeof(w.refusedWhy), "more than %d babies", (int)MAX_KIDS); break; }
			kids[n++] = s;
		}
		if (!w.refused) {
			w.babies = n;
			for (i = 0; i < n; i++) { if (react_one(kids[i])) w.reacted++; else w.faulted++; }
		}
	}
	w.refusedWhy[sizeof(w.refusedWhy) - 1] = 0;
	if (w.refused) {
		blog("board: wink NOT DONE: %s", w.refusedWhy);
	} else {
		g_stats.winks++; g_stats.winkBabies += (unsigned)w.reacted; g_stats.winkFaults += (unsigned)w.faulted;
		blog("board: wink -> ReactToVoiceInterpretation(%d) on %d of %d bab%s%s", g_env.reactConcept, w.reacted, w.babies, w.babies == 1 ? "y" : "ies",
		     w.faulted ? " (some calls faulted and were skipped)" : "");
		if (g_env.note) g_env.note("board,,wink=1,babies=%d,reacted=%d,faulted=%d,concept=%d", w.babies, w.reacted, w.faulted, g_env.reactConcept);
	}
	if (out) *out = w;
	return !w.refused;
}

static void join(char *const *tok, int from, int count, char *out, unsigned cap)
{
	int i;
	out[0] = 0;
	for (i = 0; i < count; i++) append(out, cap, " ", tok[from + i]);
}

struct Item { int kind, word, concept, kid; char text[40]; };

void board_say(const char *text, BoardSaid *out)
{
	char low[256], *tok[MAX_TOKENS], phrase[160], noteHeard[200] = "", noteUnknown[160] = "", why[160];
	Item items[MAX_TOKENS], ordered[MAX_TOKENS];
	int n = 0, nItems = 0, i, len, extra = 0, w, which = 0, a, firstName = -1, o;
	BoardSaid s;
	memset(&s, 0, sizeof(s));
	if (!g_bound || !text) { if (out) *out = s; return; }

	for (i = 0; text[i] && i < (int)sizeof(low) - 1; i++) {
		unsigned char ch = (unsigned char)text[i];
		low[i] = (ch >= 'A' && ch <= 'Z') ? (char)(ch - 'A' + 'a') : ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) ? (char)ch : ' ';
	}
	low[i] = 0;
	for (char *p = low; *p; ) {
		while (*p == ' ') p++;
		if (!*p) break;
		if (n == MAX_TOKENS) { extra++; while (*p && *p != ' ') p++; continue; }
		tok[n++] = p;
		while (*p && *p != ' ') p++;
		if (*p) *p++ = 0;
	}

	if (g_names && n && !snapshot(why, sizeof(why))) {
		why[sizeof(why) - 1] = 0;
		s.refused = true;
		_snprintf(s.refusedWhy, sizeof(s.refusedWhy), "names could not be read (%s)", why);
	}

	for (i = 0; i < n && !s.refused; ) {
		bool matched = false;
		for (len = n - i < MAX_PHRASE ? n - i : MAX_PHRASE; len >= 1; len--) {
			join(tok, i, len, phrase, sizeof(phrase));
			if (g_names) {
				int here = kids_called(phrase, &which);
				if (here > 1) {
					_snprintf(s.refusedWhy, sizeof(s.refusedWhy), "%d babies here are called %s", here, g_kids[which].shown);
					s.refused = true; break;
				}
				if (here == 1) {
					if (g_kids[which].door) {
						_snprintf(s.refusedWhy, sizeof(s.refusedWhy), "%s is behind the pet door", g_kids[which].shown);
						s.refused = true; break;
					}
					Item &it = items[nItems++];
					it.kind = Q_NAME; it.word = g_env.nameWordBase; it.concept = g_env.myNameConcept; it.kid = which;
					strncpy_s(it.text, g_kids[which].shown, _TRUNCATE);
					matched = true; break;
				}
			}
			w = lookup_word(phrase);
			if (w >= 0) {
				Item &it = items[nItems++];
				it.kind = Q_WORD; it.word = w; it.concept = concept_of(w, NULL); it.kid = -1;
				strncpy_s(it.text, phrase, _TRUNCATE);
				matched = true; break;
			}
			if (g_names) {
				int here = kids_first_called(phrase, &which);
				if (here > 1) {
					char firstShown[SHOWN_LEN]; unsigned c = 0;
					while (g_kids[which].shown[c] && g_kids[which].shown[c] != ' ' && c + 1 < sizeof(firstShown)) { firstShown[c] = g_kids[which].shown[c]; c++; }
					firstShown[c] = 0;
					_snprintf(s.refusedWhy, sizeof(s.refusedWhy), "%d babies here have the first name %s", here, firstShown);
					s.refused = true; break;
				}
				if (here == 1) {
					if (g_kids[which].door) {
						_snprintf(s.refusedWhy, sizeof(s.refusedWhy), "%s is behind the pet door", g_kids[which].shown);
						s.refused = true; break;
					}
					Item &it = items[nItems++];
					it.kind = Q_NAME; it.word = g_env.nameWordBase; it.concept = g_env.myNameConcept; it.kid = which;
					strncpy_s(it.text, g_kids[which].shown, _TRUNCATE);
					matched = true; break;
				}
			}
			if (g_names && ((a = adopted_called(phrase)) >= 0 || (a = adopted_first_called(phrase)) >= 0)) {
				_snprintf(s.refusedWhy, sizeof(s.refusedWhy), "%s isn't here", g_adoptedShown[a]);
				s.refused = true; break;
			}
		}
		if (s.refused) break;
		if (matched) { i += len; continue; }
		s.unknown++; g_stats.unknown++;
		append(s.unknownText, sizeof(s.unknownText), ", ", tok[i]);
		append(noteUnknown, sizeof(noteUnknown), ";", tok[i]);
		if (nItems && items[nItems - 1].kind == Q_SOUND)
			append(items[nItems - 1].text, sizeof(items[nItems - 1].text), " ", tok[i]);
		else {
			Item &it = items[nItems++];
			it.kind = Q_SOUND; it.word = g_env.soundWord; it.concept = g_env.soundConcept; it.kid = -1;
			strncpy_s(it.text, tok[i], _TRUNCATE);
		}
		i++;
	}

	if (s.refused) {
		s.refusedWhy[sizeof(s.refusedWhy) - 1] = 0;
		s.unknown = 0; s.unknownText[0] = 0;
		g_stats.refused++;
		blog("board: typed \"%s\" -> NOTHING SAID: %s", text, s.refusedWhy);
		if (g_env.note) g_env.note("board,,typed_words=%d,refused=%s", n, s.refusedWhy);
		if (out) *out = s;
		return;
	}

	for (i = 0; i < nItems; i++) if (items[i].kind == Q_NAME) { firstName = i; break; }
	o = 0;
	if (firstName > 0) ordered[o++] = items[firstName];
	for (i = 0; i < nItems; i++) if (!(firstName > 0 && i == firstName)) ordered[o++] = items[i];

	if (nItems > (int)(QCAP - g_qCount)) {
		s.dropped = nItems; g_stats.dropped += nItems;
	} else if (nItems) {
		unsigned line = ++g_line;
		if (!line) line = ++g_line;
		for (i = 0; i < nItems; i++)
			enqueue(ordered[i].kind, ordered[i].word, ordered[i].concept,
			        ordered[i].kid >= 0 ? g_kids[ordered[i].kid].sprite : NULL, line, ordered[i].text);
		for (i = 0; i < nItems; i++) {
			const Item &it = items[i];
			if (it.kind == Q_SOUND) { s.sounds++; continue; }
			s.heard++;
			if (it.kind == Q_NAME) s.named++;
			append(s.heardText, sizeof(s.heardText), ", ", it.text);
			if (it.kind == Q_NAME) { append(noteHeard, sizeof(noteHeard), ";", "name:"); strncat_s(noteHeard, it.text, _TRUNCATE); }
			else append(noteHeard, sizeof(noteHeard), ";", it.text);
		}
	}
	blog("board: typed \"%s\" -> said: %s%s%s%s%s",
	     text, s.heard ? s.heardText : "(nothing)",
	     s.unknown ? "; not in the dictionary, said as a sound: " : "", s.unknown ? s.unknownText : "",
	     firstName > 0 ? "; the name goes out first" : "",
	     extra ? "; past 16 words, the rest was ignored" : "");
	if (s.dropped) blog("board: that line (%d entries) was DROPPED: only %u of 32 places were free", s.dropped, QCAP - g_qCount);
	if (g_env.note && (s.heard || s.unknown))
		g_env.note("board,,typed_words=%d,queued=%s,unknown=%s,dropped=%d", n, noteHeard, noteUnknown, s.dropped);
	if (out) *out = s;
}

static int slot_state(int **slot, int *held)
{
	__try {
		char *vr = (char *)*g_env.voiceRecCell;
		if (!vr) return -1;
		*slot = (int *)(vr + g_env.offCurrPhrase);
		*held = **slot;
		return *held == -1 ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}

static bool write_slot(int *slot, int word)
{
	__try { *slot = word; return true; }
	__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool board_pump(DWORD now)
{
	int held = 0, *slot = NULL, r, k = -1, word, concept;
	char why[160];
	unsigned dropped;
	if (!g_bound || !g_qCount) { g_busySince = 0; return false; }
	const Queued e = g_q[g_qHead];
	r = slot_state(&slot, &held);
	if (r == -2 && !g_faultLogged) { g_faultLogged = true; blog("board: reading VoiceRec faulted; words wait in the queue"); }
	if (r == 0) {
		if (!g_busySince) g_busySince = now;
		else if (now - g_busySince > 5000 && !g_stallLogged) {
			g_stallLogged = true;
			blog("board: the engine's word slot has held %d for 5 s, so %u word(s) wait (frames may be paused: "
			     "a menu, another area, or the game minimised)", held, g_qCount);
		}
	}
	if (r != 1) return false;
	g_busySince = 0; g_stallLogged = false;
	word = e.word; concept = e.concept;

	if (e.kind == Q_NAME) {
		if (!still_here(e.baby, why, sizeof(why))) {
			why[sizeof(why) - 1] = 0;
			dropped = drop_line(e.line);
			blog("board: %s %s, so the %u entr%s of that line from the name on were not said", e.text, why, dropped, dropped == 1 ? "y" : "ies");
			return false;
		}
		if (!vcall_int(e.baby, g_env.vslotAdoptedIndex, 1, &k)) {
			dropped = drop_line(e.line);
			blog("board: asking %s for its adoption index faulted; %u entr%s not said", e.text, dropped, dropped == 1 ? "y" : "ies");
			return false;
		}
		if (k >= 0) {
			word = g_env.nameWordBase + k;
			concept = concept_of(word, e.baby);
			if (concept != g_env.myNameConcept) {
				dropped = drop_line(e.line);
				blog("board: word %d is concept %d for %s, not %d (its own name), so %u entr%s were not said",
				     word, concept, e.text, g_env.myNameConcept, dropped, dropped == 1 ? "y" : "ies");
				return false;
			}
		}
		if (!set_focus(e.baby)) {
			dropped = drop_line(e.line);
			blog("board: giving %s the voice focus faulted; %u entr%s not said", e.text, dropped, dropped == 1 ? "y" : "ies");
			return false;
		}
		g_stats.focusSet++;
		board_watch_focus();
		if (k < 0) {
			pop();
			blog("board: %s has the voice focus, but no name word was said: it has no adoption index", e.text);
			if (g_env.note) g_env.note("board,,focus=%s,adopted_index=none", e.text);
			return false;
		}
	}

	if (!write_slot(slot, word)) {
		if (!g_faultLogged) { g_faultLogged = true; blog("board: writing VoiceRec's word slot faulted; words wait in the queue"); }
		return false;
	}
	pop(); g_stats.written++;
	if (e.kind == Q_NAME)  g_stats.names++;
	if (e.kind == Q_SOUND) g_stats.sounds++;
	blog("board: said %s \"%s\" (word %d, concept %d) after %lu ms in the queue%s%s",
	     KIND_TEXT[e.kind], e.text, word, concept, now - e.at, g_focusWho ? "; focus on " : "", g_focusWho ? g_focusName : "");
	if (g_env.note)
		g_env.note("board,,said=%s,kind=%s,word=%d,concept=%d,waited_ms=%lu,focus=%s",
		           e.text, KIND_TEXT[e.kind], word, concept, now - e.at, g_focusWho ? g_focusName : "");
	return true;
}

unsigned board_pending(void) { return g_qCount; }
void board_stats(BoardStats *s) { *s = g_stats; }

void board_reset(void)
{
	g_bound = g_names = false; g_qHead = g_qCount = 0; g_line = 0; g_busySince = 0;
	g_stallLogged = g_faultLogged = false;
	g_nKids = g_nAdopted = 0; g_focusWho = NULL; g_focusName[0] = 0;
	memset(&g_stats, 0, sizeof(g_stats));
}

enum { BW_BASE = 330, BW_WINK = 374, BH = 52, TEXT_MAX = 60, FLASH_MS = 160, STATUS_MS = 3500, TIMER_ID = 1 };
#define WM_PLATE_PRESS (WM_APP + 0x51)
enum { PART_SMILE = 0, PART_FROWN = 1, PART_BOX = 2, PART_WINK = 3, N_PARTS = 4, FLASH_WINK = 2 };
static RECT g_part[N_PARTS] = { { 8, 8, 44, 44 }, { 52, 8, 88, 44 }, { 96, 10, 322, 42 }, { 0, 0, 0, 0 } };
static int  g_bw = BW_BASE, g_bh = BH;
static void layout(bool wink)
{
	static const RECT base[N_PARTS] = { { 8, 8, 44, 44 }, { 52, 8, 88, 44 }, { 96, 10, 322, 42 }, { 0, 0, 0, 0 } };
	memcpy(g_part, base, sizeof(g_part));
	g_bw = BW_BASE; g_bh = BH;
	if (wink) {
		const RECT eye = { 96, 8, 132, 44 }, box = { 140, 10, 366, 42 };
		g_part[PART_WINK] = eye; g_part[PART_BOX] = box; g_bw = BW_WINK;
	}
}

static HWND        g_wnd, g_owner;
static WNDPROC     g_ownerPrev;
static bool        g_subclassed;
static BoardUiOpts g_opts;
static char        g_ini[MAX_PATH];
static HFONT       g_font;
static bool        g_typing, g_caretOn, g_drag;
static char        g_text[TEXT_MAX + 1];
static int         g_len;
static char        g_status[160];
static DWORD       g_statusUntil, g_flashUntil;
static int         g_flash = -1;
static POINT       g_grab;
static int         g_offX, g_offY;
static bool        g_haveOff;
static int         g_over = BOARD_BACK, g_down = BOARD_BACK;
static void        repaint_plate(void);

static bool in_rect(const RECT &r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
static int  clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void redraw(void) { if (g_wnd && g_opts.plate) repaint_plate(); else if (g_wnd) InvalidateRect(g_wnd, NULL, FALSE); }

static void set_status(const char *s)
{
	strncpy_s(g_status, s, _TRUNCATE);
	g_statusUntil = GetTickCount() + STATUS_MS;
	if (!g_statusUntil) g_statusUntil = 1;
	redraw();
}

static void place(void)
{
	RECT cr; POINT o = { 0, 0 };
	if (!g_wnd || !g_owner || IsIconic(g_owner)) return;
	GetClientRect(g_owner, &cr); ClientToScreen(g_owner, &o);
	if (g_opts.plate) g_opts.plate->size(&g_bw, &g_bh);
	if (!g_haveOff) { g_offX = g_opts.plate ? g_opts.plate->start.x : (cr.right - g_bw) / 2; g_offY = g_opts.plate ? g_opts.plate->start.y : 4; }
	SetWindowPos(g_wnd, NULL, o.x + clampi(g_offX, 0, cr.right > g_bw ? cr.right - g_bw : 0),
	             o.y + clampi(g_offY, 0, cr.bottom > g_bh ? cr.bottom - g_bh : 0), 0, 0,
	             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static const char *key_x(void) { return g_opts.plate ? g_opts.plate->keyX : "board_x"; }
static const char *key_y(void) { return g_opts.plate ? g_opts.plate->keyY : "board_y"; }
static void save_place(void)
{
	char v[16];
	if (!g_ini[0]) return;
	_snprintf(v, sizeof(v), "%d", g_offX); WritePrivateProfileStringA("memoryz", key_x(), v, g_ini);
	_snprintf(v, sizeof(v), "%d", g_offY); WritePrivateProfileStringA("memoryz", key_y(), v, g_ini);
}

static void face_pressed(BoardFace f, const char *why)
{
	char who[SHOWN_LEN], msg[80];
	g_flash = f; g_flashUntil = GetTickCount() + FLASH_MS;
	if (!board_say_face(f, why)) { set_status("too many words waiting"); return; }
	if (board_focus_name(who, sizeof(who))) _snprintf(msg, sizeof(msg), "said to %s: %s", who, f == FACE_GOOD ? "good" : "no");
	else                                    _snprintf(msg, sizeof(msg), "said: %s", f == FACE_GOOD ? "good" : "no");
	msg[sizeof(msg) - 1] = 0;
	set_status(msg);
}

static void wink_pressed(void)
{
	BoardWink w; char msg[120];
	g_flash = FLASH_WINK; g_flashUntil = GetTickCount() + FLASH_MS;
	board_wink(&w);
	if (w.refused)      _snprintf(msg, sizeof(msg), "wink: %s", w.refusedWhy);
	else if (!w.babies) _snprintf(msg, sizeof(msg), "winked: no baby here");
	else if (w.faulted) _snprintf(msg, sizeof(msg), "winked at %d of %d babies (%d failed)", w.reacted, w.babies, w.faulted);
	else                _snprintf(msg, sizeof(msg), "winked at %d bab%s", w.reacted, w.reacted == 1 ? "y" : "ies");
	msg[sizeof(msg) - 1] = 0;
	set_status(msg);
}

static void begin_typing(void)
{
	g_typing = true; g_caretOn = true;
	if (IsWindowVisible(g_owner)) {
		if (GetForegroundWindow() != g_owner) SetForegroundWindow(g_owner);
		if (GetFocus() != g_owner) SetFocus(g_owner);
	}
	redraw();
}

static void end_typing(void) { if (g_typing) { g_typing = false; redraw(); } }

static void submit(void)
{
	BoardSaid s; char msg[200];
	if (!g_len) return;
	g_text[g_len] = 0;
	board_say(g_text, &s);
	if (s.refused)            _snprintf(msg, sizeof(msg), "not said: %s", s.refusedWhy);
	else if (s.heard && s.unknown) _snprintf(msg, sizeof(msg), "said: %s  (not known: %s)", s.heardText, s.unknownText);
	else if (s.heard)         _snprintf(msg, sizeof(msg), "said: %s", s.heardText);
	else if (s.unknown)       _snprintf(msg, sizeof(msg), "not a word it knows: %s", s.unknownText);
	else                      _snprintf(msg, sizeof(msg), "nothing to say");
	msg[sizeof(msg) - 1] = 0;
	if (s.dropped) strncpy_s(msg, "too many words waiting: that line was dropped", _TRUNCATE);
	set_status(msg);
	g_len = 0; g_text[0] = 0;
}

static void type_char(unsigned ch)
{
	if (ch == '\r') submit();
	else if (ch == 27) { g_len = 0; g_text[0] = 0; end_typing(); }
	else if (ch == '\b') { if (g_len) g_text[--g_len] = 0; }
	else if (ch >= 32 && ch < 127 && g_len < TEXT_MAX) { g_text[g_len++] = (char)ch; g_text[g_len] = 0; }
	g_caretOn = true;
	redraw();
}

enum Look { LOOK_SMILE = 0, LOOK_FROWN, LOOK_WINK };
static void draw_face(HDC dc, const RECT &r, Look look, bool pressed)
{
	int w = r.right - r.left, cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, mid;
	bool happy = look != LOOK_FROWN;
	HBRUSH fill = CreateSolidBrush(pressed ? RGB(255, 240, 170) : RGB(255, 206, 60));
	HBRUSH eye  = CreateSolidBrush(RGB(70, 45, 10));
	HPEN   line = CreatePen(PS_SOLID, 2, RGB(125, 85, 15));
	HPEN   lid  = CreatePen(PS_SOLID, 2, RGB(70, 45, 10));
	HGDIOBJ oldB = SelectObject(dc, fill), oldP = SelectObject(dc, line);
	Ellipse(dc, r.left, r.top, r.right, r.bottom);
	SelectObject(dc, eye); SelectObject(dc, GetStockObject(NULL_PEN));
	Ellipse(dc, cx - w / 5 - 3, cy - w / 6 - 3, cx - w / 5 + 3, cy - w / 6 + 4);
	if (look == LOOK_WINK) {
		SelectObject(dc, lid);
		MoveToEx(dc, cx + w / 5 - 4, cy - w / 6 + 1, NULL); LineTo(dc, cx + w / 5 + 5, cy - w / 6 + 1);
	} else
		Ellipse(dc, cx + w / 5 - 3, cy - w / 6 - 3, cx + w / 5 + 3, cy - w / 6 + 4);
	SelectObject(dc, line); SelectObject(dc, GetStockObject(NULL_BRUSH));
	if (happy) {
		RECT m = { cx - w / 4, cy - w / 8, cx + w / 4, cy + w / 4 + 1 };
		mid = (m.top + m.bottom) / 2;
		Arc(dc, m.left, m.top, m.right, m.bottom, m.left, mid, m.right, mid);
	} else {
		RECT m = { cx - w / 4, cy + w / 9, cx + w / 4, cy + w / 2 - 3 };
		mid = (m.top + m.bottom) / 2;
		Arc(dc, m.left, m.top, m.right, m.bottom, m.right, mid, m.left, mid);
	}
	SelectObject(dc, oldB); SelectObject(dc, oldP);
	DeleteObject(fill); DeleteObject(eye); DeleteObject(line); DeleteObject(lid);
}

void board_ui_render(HDC dc)
{
	const RECT &f = g_part[PART_BOX];
	RECT t = { f.left + 7, f.top, f.right - 7, f.bottom };
	DWORD now = GetTickCount();
	bool status = g_statusUntil && now < g_statusUntil;
	char who[SHOWN_LEN], talking[64];
	HBRUSH panel = CreateSolidBrush(RGB(252, 245, 226)), white = CreateSolidBrush(RGB(255, 255, 255));
	HPEN   edge  = CreatePen(PS_SOLID, 1, RGB(170, 140, 100));
	HPEN   box   = CreatePen(PS_SOLID, g_typing ? 2 : 1, g_typing ? RGB(70, 120, 200) : RGB(160, 160, 160));
	HGDIOBJ oldB = SelectObject(dc, panel), oldP = SelectObject(dc, edge), oldF = SelectObject(dc, g_font ? (HGDIOBJ)g_font : GetStockObject(DEFAULT_GUI_FONT));
	RoundRect(dc, 0, 0, g_bw, BH, 12, 12);
	draw_face(dc, g_part[PART_SMILE], LOOK_SMILE, g_flash == FACE_GOOD && now < g_flashUntil);
	draw_face(dc, g_part[PART_FROWN], LOOK_FROWN, g_flash == FACE_BAD  && now < g_flashUntil);
	if (g_opts.wink) draw_face(dc, g_part[PART_WINK], LOOK_WINK, g_flash == FLASH_WINK && now < g_flashUntil);
	SelectObject(dc, white); SelectObject(dc, box);
	RoundRect(dc, f.left, f.top, f.right, f.bottom, 8, 8);
	SetBkMode(dc, TRANSPARENT);
	if (g_len) {
		SIZE sz; int from = 0;
		while (from < g_len && GetTextExtentPoint32A(dc, g_text + from, g_len - from, &sz) && sz.cx > (t.right - t.left) - 6) from++;
		SetTextColor(dc, RGB(30, 30, 30));
		DrawTextA(dc, g_text + from, g_len - from, &t, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
		if (g_typing && g_caretOn) {
			GetTextExtentPoint32A(dc, g_text + from, g_len - from, &sz);
			RECT c = { t.left + sz.cx + 1, f.top + 8, t.left + sz.cx + 2, f.bottom - 8 };
			FillRect(dc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH));
		}
	} else {
		bool focused = !status && !g_typing && board_focus_name(who, sizeof(who));
		const char *s = status ? g_status : g_typing ? "" : focused ? talking : "type a word, then Enter";
		if (focused) { _snprintf(talking, sizeof(talking), "talking to %s", who); talking[sizeof(talking) - 1] = 0; }
		SetTextColor(dc, status ? RGB(60, 90, 60) : focused ? RGB(60, 90, 160) : RGB(150, 150, 150));
		DrawTextA(dc, s, -1, &t, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
		if (g_typing && g_caretOn && !status) {
			RECT c = { t.left + 1, f.top + 8, t.left + 2, f.bottom - 8 };
			FillRect(dc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH));
		}
	}
	SelectObject(dc, oldB); SelectObject(dc, oldP); SelectObject(dc, oldF);
	DeleteObject(panel); DeleteObject(white); DeleteObject(edge); DeleteObject(box);
}

static BoardView view_now(void)
{
	static char who[SHOWN_LEN]; DWORD now = GetTickCount(); BoardView v;
	v.flash = g_flash >= 0 && now < g_flashUntil ? (g_flash == FLASH_WINK ? BOARD_WINK : g_flash == FACE_GOOD ? BOARD_SMILE : BOARD_FROWN) : BOARD_BACK;
	v.over = g_over; v.down = g_down;
	v.typing = g_typing; v.caret = g_caretOn;
	g_text[g_len] = 0; v.text = g_text; v.status = board_ui_status();
	if (!board_focus_name(who, sizeof(who))) who[0] = 0;
	v.talkingTo = who;
	return v;
}
static void repaint_plate(void) { g_opts.plate->paint(g_wnd, view_now()); }
static void plate_mouse(int over, int down)
{
	if (over == g_over && down == g_down) return;
	g_over = over; g_down = down;
	redraw();
}

static void paint(HWND h)
{
	PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps), mem = CreateCompatibleDC(dc);
	HBITMAP bmp = CreateCompatibleBitmap(dc, g_bw, BH); HGDIOBJ old = SelectObject(mem, bmp);
	board_ui_render(mem);
	BitBlt(dc, 0, 0, g_bw, BH, mem, 0, 0, SRCCOPY);
	SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
	EndPaint(h, &ps);
}

static void tick(void)
{
	DWORD now = GetTickCount();
	bool caret = g_typing && ((now / 530) & 1) == 0, dirty = false;
	board_pump(now);
	if (board_watch_focus()) dirty = true;
	if (g_flash >= 0 && now >= g_flashUntil) { g_flash = -1; dirty = true; }
	if (g_statusUntil && now >= g_statusUntil) { g_statusUntil = 0; dirty = true; }
	if (caret != g_caretOn) { g_caretOn = caret; dirty = true; }
	if (g_opts.plate && g_wnd && g_opts.plate->tick(g_wnd, view_now())) dirty = true;
	if (dirty) redraw();
}

static bool plain_key(void) { return GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0; }

static LRESULT CALLBACK owner_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	WNDPROC prev = g_ownerPrev;
	if (g_wnd) switch (m) {
	case WM_KEYDOWN:
	case WM_KEYUP:
		if (g_typing && !(w >= VK_F1 && w <= VK_F24)) return 0;
		if (m == WM_KEYDOWN && !(l & (1 << 30)) && plain_key()) {
			if (g_opts.noKey && (int)w == g_opts.noKey)          { g_stats.keyNo++;   face_pressed(FACE_BAD,  "N key"); }
			else if (g_opts.goodKey && (int)w == g_opts.goodKey) { g_stats.keyGood++; face_pressed(FACE_GOOD, "praise key"); }
			else for (int i = 0; i < BOARD_MAX_HOTKEYS; i++)
				if (g_opts.hot[i].vk && g_opts.hot[i].fn && (int)w == g_opts.hot[i].vk) { g_stats.keyHot++; g_opts.hot[i].fn(); break; }
		}
		break;
	case WM_CHAR:
		if (g_typing) { type_char((unsigned)w); return 0; }
		break;
	case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_KILLFOCUS:
		end_typing();
		break;
	case WM_MOVE: case WM_SIZE: case WM_WINDOWPOSCHANGED:
		place();
		break;
	case WM_NCDESTROY:
		board_ui_close();
		break;
	}
	return CallWindowProcA(prev, h, m, w, l);
}

static LRESULT CALLBACK board_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	switch (m) {
	case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
	case WM_SETCURSOR:     SetCursor(LoadCursor(NULL, IDC_ARROW)); return TRUE;
	case WM_ERASEBKGND:    return 1;
	case WM_PAINT:         if (g_opts.plate) ValidateRect(h, NULL); else paint(h); return 0;
	case WM_PLATE_PRESS:   if (g_opts.plate) g_opts.plate->press((int)w); return 0;
	case WM_MOUSELEAVE:    if (g_opts.plate) plate_mouse(BOARD_BACK, g_down); return 0;
	case WM_TIMER:         if (w == TIMER_ID) tick(); return 0;
	case WM_LBUTTONDOWN: {
		int x = (short)LOWORD(l), y = (short)HIWORD(l);
		if (g_opts.plate) {
			const int what = g_opts.plate->hit(x, y);
			if (what == BOARD_SMILE)      face_pressed(FACE_GOOD, "smile clicked");
			else if (what == BOARD_FROWN) face_pressed(FACE_BAD,  "frown clicked");
			else if (what == BOARD_WINK)  { if (g_opts.wink) wink_pressed(); }
			else if (what == BOARD_BOX)   begin_typing();
			else if (what >= BOARD_BUTTON) { SetCapture(h); plate_mouse(what, what); }
			else { g_drag = true; g_grab.x = x; g_grab.y = y; SetCapture(h); }
			return 0;
		}
		if (in_rect(g_part[PART_SMILE], x, y))      face_pressed(FACE_GOOD, "smile clicked");
		else if (in_rect(g_part[PART_FROWN], x, y)) face_pressed(FACE_BAD,  "frown clicked");
		else if (g_opts.wink && in_rect(g_part[PART_WINK], x, y)) wink_pressed();
		else if (in_rect(g_part[PART_BOX], x, y))   begin_typing();
		else { g_drag = true; g_grab.x = x; g_grab.y = y; SetCapture(h); }
		return 0;
	}
	case WM_MOUSEMOVE:
		if (g_drag && g_owner) {
			POINT c, o = { 0, 0 };
			GetCursorPos(&c); ClientToScreen(g_owner, &o);
			g_offX = c.x - g_grab.x - o.x; g_offY = c.y - g_grab.y - o.y; g_haveOff = true;
			place();
		} else if (g_opts.plate) {
			TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 };
			const int what = g_opts.plate->hit((short)LOWORD(l), (short)HIWORD(l));
			TrackMouseEvent(&t);
			plate_mouse(g_down == BOARD_BACK || what == g_down ? what : BOARD_BACK, g_down);
		}
		return 0;
	case WM_LBUTTONUP:
		if (g_down != BOARD_BACK) {
			const int what = g_down, over = g_opts.plate ? g_opts.plate->hit((short)LOWORD(l), (short)HIWORD(l)) : BOARD_BACK;
			plate_mouse(over, BOARD_BACK); ReleaseCapture();
			if (over == what) PostMessageA(h, WM_PLATE_PRESS, what - BOARD_BUTTON, 0);
			return 0;
		}
		if (g_drag) { g_drag = false; ReleaseCapture(); save_place(); }
		return 0;
	case WM_CAPTURECHANGED:
		g_drag = false;
		if (g_down != BOARD_BACK && (HWND)l != h) plate_mouse(g_over, BOARD_BACK);
		return 0;
	case WM_NCDESTROY:
		if (h == g_wnd) { KillTimer(h, TIMER_ID); g_wnd = NULL; g_typing = g_drag = false; g_over = g_down = BOARD_BACK; }
		break;
	}
	return DefWindowProcA(h, m, w, l);
}

bool board_ui_open(const BoardUiOpts &o, char *why, unsigned cap)
{
	static bool registered;
	HINSTANCE inst = (HINSTANCE)&__ImageBase;
	int x, y;
	if (g_wnd) { if (why) _snprintf(why, cap, "already open"); return false; }
	if (!o.owner || !IsWindow(o.owner)) { if (why) _snprintf(why, cap, "no game window"); return false; }
	if (GetWindowThreadProcessId(o.owner, NULL) != GetCurrentThreadId()) {
		if (why) _snprintf(why, cap, "the game window belongs to another thread, so its messages would not be ours to see");
		return false;
	}
	if (!registered) {
		WNDCLASSA wc; memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = board_proc; wc.hInstance = inst; wc.lpszClassName = "MemoryzBoard";
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		if (!RegisterClassA(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
			if (why) _snprintf(why, cap, "RegisterClass failed (%lu)", GetLastError());
			return false;
		}
		registered = true;
	}
	g_opts = o; g_owner = o.owner;
	layout(o.wink);
	if (o.plate) o.plate->size(&g_bw, &g_bh);
	g_over = g_down = BOARD_BACK;
	g_ini[0] = 0; if (o.iniPath) strncpy_s(g_ini, o.iniPath, _TRUNCATE);
	g_haveOff = false;
	if (g_ini[0]) {
		x = GetPrivateProfileIntA("memoryz", key_x(), -32768, g_ini);
		y = GetPrivateProfileIntA("memoryz", key_y(), -32768, g_ini);
		if (x != -32768 && y != -32768) { g_offX = x; g_offY = y; g_haveOff = true; }
	}
	if (!g_font) g_font = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
	                                  CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Tahoma");
	g_typing = g_drag = false; g_len = 0; g_text[0] = 0; g_statusUntil = 0; g_flash = -1;
	g_wnd = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (o.plate ? WS_EX_LAYERED : 0), "MemoryzBoard", "Memoryz talk board", WS_POPUP,
	                        0, 0, g_bw, g_bh, o.owner, NULL, inst, NULL);
	if (!g_wnd) { if (why) _snprintf(why, cap, "CreateWindowEx failed (%lu)", GetLastError()); return false; }
	if (!o.plate) SetWindowRgn(g_wnd, CreateRoundRectRgn(0, 0, g_bw + 1, g_bh + 1, 12, 12), FALSE);
	if (!g_subclassed) {
		g_ownerPrev = (WNDPROC)SetWindowLongPtrA(o.owner, GWLP_WNDPROC, (LONG_PTR)owner_proc);
		if (!g_ownerPrev) {
			if (why) _snprintf(why, cap, "could not subclass the game window (%lu)", GetLastError());
			DestroyWindow(g_wnd);
			return false;
		}
		g_subclassed = true;
	}
	place();
	if (o.plate) redraw();
	SetTimer(g_wnd, TIMER_ID, o.pumpMs ? o.pumpMs : 15, NULL);
	if (o.show) ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
	return true;
}

void board_ui_close(void)
{
	if (g_wnd) DestroyWindow(g_wnd);
	if (g_subclassed && g_owner && IsWindow(g_owner) &&
	    GetWindowLongPtrA(g_owner, GWLP_WNDPROC) == (LONG_PTR)owner_proc) {
		SetWindowLongPtrA(g_owner, GWLP_WNDPROC, (LONG_PTR)g_ownerPrev);
		g_subclassed = false;
	}
}

HWND board_ui_hwnd(void)        { return g_wnd; }
bool board_ui_typing(void)      { return g_typing; }
const char *board_ui_text(void) { g_text[g_len] = 0; return g_text; }

bool board_ui_point(int part, POINT *pt)
{
	if (part < 0 || part >= N_PARTS || !pt) return false;
	if (part == PART_WINK && !g_opts.wink) return false;
	pt->x = (g_part[part].left + g_part[part].right) / 2;
	pt->y = (g_part[part].top + g_part[part].bottom) / 2;
	return true;
}

void board_ui_size(int *w, int *h) { if (w) *w = g_bw; if (h) *h = g_bh; }
void board_ui_refresh(void) { place(); redraw(); }
void board_ui_say(const char *s) { if (g_wnd) set_status(s); }

const char *board_ui_status(void) { return g_statusUntil && GetTickCount() < g_statusUntil ? g_status : ""; }
