// User Defined Languages: Notepad++'s UDL XML files (userDefineLang.xml and userDefineLangs/*.xml),
// read as Notepad++'s NppParameters::feedUserLang does, and styled by Lexilla's "user" lexer (LexUser).
#include "app.h"
#include <algorithm>
#include <cstring>

std::string udl_dir() { return app.cfgDir + "/userDefineLangs"; }

bool is_udl(const std::string& lang) { return lang.compare(0, 4, "udl:") == 0; }

const UdlDef* udl_find(const std::string& lang)
{
	if (!is_udl(lang)) return nullptr;
	for (const auto& u : app.udls)
		if (u.name == lang.substr(4)) return &u;
	return nullptr;
}

// keyword list names, from Notepad++'s GlobalMappers (pre 2.0, 2.0 and 2.1 names)
static int keyword_id(const std::string& n)
{
	static const std::map<std::string, int> m = {
		{"Operators", SCE_USER_KWLIST_OPERATORS1}, {"Folder+", SCE_USER_KWLIST_FOLDERS_IN_CODE1_OPEN},
		{"Folder-", SCE_USER_KWLIST_FOLDERS_IN_CODE1_CLOSE}, {"Words1", SCE_USER_KWLIST_KEYWORDS1},
		{"Words2", SCE_USER_KWLIST_KEYWORDS2}, {"Words3", SCE_USER_KWLIST_KEYWORDS3}, {"Words4", SCE_USER_KWLIST_KEYWORDS4},
		{"Comments", SCE_USER_KWLIST_COMMENTS}, {"Numbers, additional", SCE_USER_KWLIST_NUMBER_RANGE},
		{"Numbers, prefixes", SCE_USER_KWLIST_NUMBER_PREFIX2}, {"Numbers, extras with prefixes", SCE_USER_KWLIST_NUMBER_EXTRAS2},
		{"Numbers, suffixes", SCE_USER_KWLIST_NUMBER_SUFFIX2}, {"Operators1", SCE_USER_KWLIST_OPERATORS1},
		{"Operators2", SCE_USER_KWLIST_OPERATORS2},
		{"Folders in code1, open", SCE_USER_KWLIST_FOLDERS_IN_CODE1_OPEN}, {"Folders in code1, middle", SCE_USER_KWLIST_FOLDERS_IN_CODE1_MIDDLE},
		{"Folders in code1, close", SCE_USER_KWLIST_FOLDERS_IN_CODE1_CLOSE}, {"Folders in code2, open", SCE_USER_KWLIST_FOLDERS_IN_CODE2_OPEN},
		{"Folders in code2, middle", SCE_USER_KWLIST_FOLDERS_IN_CODE2_MIDDLE}, {"Folders in code2, close", SCE_USER_KWLIST_FOLDERS_IN_CODE2_CLOSE},
		{"Folders in comment, open", SCE_USER_KWLIST_FOLDERS_IN_COMMENT_OPEN}, {"Folders in comment, middle", SCE_USER_KWLIST_FOLDERS_IN_COMMENT_MIDDLE},
		{"Folders in comment, close", SCE_USER_KWLIST_FOLDERS_IN_COMMENT_CLOSE},
		{"Keywords1", SCE_USER_KWLIST_KEYWORDS1}, {"Keywords2", SCE_USER_KWLIST_KEYWORDS2}, {"Keywords3", SCE_USER_KWLIST_KEYWORDS3},
		{"Keywords4", SCE_USER_KWLIST_KEYWORDS4}, {"Keywords5", SCE_USER_KWLIST_KEYWORDS5}, {"Keywords6", SCE_USER_KWLIST_KEYWORDS6},
		{"Keywords7", SCE_USER_KWLIST_KEYWORDS7}, {"Keywords8", SCE_USER_KWLIST_KEYWORDS8}, {"Delimiters", SCE_USER_KWLIST_DELIMITERS},
		{"Numbers, prefix1", SCE_USER_KWLIST_NUMBER_PREFIX1}, {"Numbers, prefix2", SCE_USER_KWLIST_NUMBER_PREFIX2},
		{"Numbers, extras1", SCE_USER_KWLIST_NUMBER_EXTRAS1}, {"Numbers, extras2", SCE_USER_KWLIST_NUMBER_EXTRAS2},
		{"Numbers, suffix1", SCE_USER_KWLIST_NUMBER_SUFFIX1}, {"Numbers, suffix2", SCE_USER_KWLIST_NUMBER_SUFFIX2},
		{"Numbers, range", SCE_USER_KWLIST_NUMBER_RANGE},
	};
	auto it = m.find(n);
	return it == m.end() ? -1 : it->second;
}

static int style_id(const std::string& n)
{
	static const std::map<std::string, int> m = {
		{"FOLDEROPEN", SCE_USER_STYLE_FOLDER_IN_CODE1}, {"FOLDERCLOSE", SCE_USER_STYLE_FOLDER_IN_CODE1},
		{"KEYWORD1", SCE_USER_STYLE_KEYWORD1}, {"KEYWORD2", SCE_USER_STYLE_KEYWORD2}, {"KEYWORD3", SCE_USER_STYLE_KEYWORD3},
		{"KEYWORD4", SCE_USER_STYLE_KEYWORD4}, {"COMMENT", SCE_USER_STYLE_COMMENT}, {"COMMENT LINE", SCE_USER_STYLE_COMMENTLINE},
		{"NUMBER", SCE_USER_STYLE_NUMBER}, {"OPERATOR", SCE_USER_STYLE_OPERATOR}, {"DELIMINER1", SCE_USER_STYLE_DELIMITER1},
		{"DELIMINER2", SCE_USER_STYLE_DELIMITER2}, {"DELIMINER3", SCE_USER_STYLE_DELIMITER3},
		{"DEFAULT", SCE_USER_STYLE_DEFAULT}, {"COMMENTS", SCE_USER_STYLE_COMMENT}, {"LINE COMMENTS", SCE_USER_STYLE_COMMENTLINE},
		{"NUMBERS", SCE_USER_STYLE_NUMBER}, {"KEYWORDS1", SCE_USER_STYLE_KEYWORD1}, {"KEYWORDS2", SCE_USER_STYLE_KEYWORD2},
		{"KEYWORDS3", SCE_USER_STYLE_KEYWORD3}, {"KEYWORDS4", SCE_USER_STYLE_KEYWORD4}, {"KEYWORDS5", SCE_USER_STYLE_KEYWORD5},
		{"KEYWORDS6", SCE_USER_STYLE_KEYWORD6}, {"KEYWORDS7", SCE_USER_STYLE_KEYWORD7}, {"KEYWORDS8", SCE_USER_STYLE_KEYWORD8},
		{"OPERATORS", SCE_USER_STYLE_OPERATOR}, {"FOLDER IN CODE1", SCE_USER_STYLE_FOLDER_IN_CODE1},
		{"FOLDER IN CODE2", SCE_USER_STYLE_FOLDER_IN_CODE2}, {"FOLDER IN COMMENT", SCE_USER_STYLE_FOLDER_IN_COMMENT},
		{"DELIMITERS1", SCE_USER_STYLE_DELIMITER1}, {"DELIMITERS2", SCE_USER_STYLE_DELIMITER2}, {"DELIMITERS3", SCE_USER_STYLE_DELIMITER3},
		{"DELIMITERS4", SCE_USER_STYLE_DELIMITER4}, {"DELIMITERS5", SCE_USER_STYLE_DELIMITER5}, {"DELIMITERS6", SCE_USER_STYLE_DELIMITER6},
		{"DELIMITERS7", SCE_USER_STYLE_DELIMITER7}, {"DELIMITERS8", SCE_USER_STYLE_DELIMITER8},
	};
	auto it = m.find(n);
	return it == m.end() ? -1 : it->second;
}

struct ParseState {
	std::vector<UdlDef> out;
	std::string file;
	UdlDef* cur = nullptr;
	int kwId = -2;              // the Keywords element being read (-2 = none)
	std::string kwName, text;
};

static const char* attr(const gchar** n, const gchar** v, const char* key)
{
	for (; *n; ++n, ++v)
		if (!strcmp(*n, key)) return *v;
	return nullptr;
}
static bool yes(const gchar** n, const gchar** v, const char* key)
{
	const char* s = attr(n, v, key);
	return s && !strcmp(s, "yes");
}
static int iattr(const gchar** n, const gchar** v, const char* key, int def)
{
	const char* s = attr(n, v, key);
	return s && *s ? atoi(s) : def;
}

static void on_start(GMarkupParseContext*, const gchar* el, const gchar** n, const gchar** v, gpointer ud, GError**)
{
	auto* st = static_cast<ParseState*>(ud);
	if (!strcmp(el, "UserLang")) {
		const char* name = attr(n, v, "name");
		if (!name || !*name) { st->cur = nullptr; return; }
		st->out.emplace_back();
		st->cur = &st->out.back();
		st->cur->name = name;
		st->cur->file = st->file;
		if (const char* e = attr(n, v, "ext")) st->cur->ext = e;
		if (const char* u = attr(n, v, "udlVersion")) st->cur->version = u;
		st->cur->darkTheme = yes(n, v, "darkModeTheme");
		return;
	}
	UdlDef* u = st->cur;
	if (!u) return;
	if (!strcmp(el, "Global")) {
		u->caseIgnored = yes(n, v, "caseIgnored");
		u->allowFoldOfComments = yes(n, v, "allowFoldOfComments");
		u->foldCompact = yes(n, v, "foldCompact");
		u->forcePureLC = iattr(n, v, "forcePureLC", 0);
		u->decimalSeparator = iattr(n, v, "decimalSeparator", 0);
	} else if (!strcmp(el, "Prefix")) {
		bool v2 = u->version == "2.1" || u->version == "2.0";
		for (int i = 0; i < (v2 ? 8 : 4); ++i)
			u->prefix[i] = yes(n, v, ((v2 ? "Keywords" : "words") + std::to_string(i + 1)).c_str());
	} else if (!strcmp(el, "Keywords")) {
		const char* kn = attr(n, v, "name");
		st->kwName = kn ? kn : "";
		st->kwId = keyword_id(st->kwName);
		st->text.clear();
	} else if (!strcmp(el, "WordsStyle")) {
		const char* sn = attr(n, v, "name");
		int id = sn ? style_id(sn) : -1;
		if (id < 0) return;
		UdlStyle s;
		s.def.id = id;
		s.def.name = sn;
		int colorStyle = iattr(n, v, "colorStyle", 3);
		const char* fg = attr(n, v, "fgColor");
		const char* bg = attr(n, v, "bgColor");
		if (fg && (colorStyle & 1)) s.def.fg = fg;
		if (bg && (colorStyle & 2)) s.def.bg = bg;
		if (const char* f = attr(n, v, "fontName")) s.def.font = f;
		s.def.fontStyle = iattr(n, v, "fontStyle", -1);
		s.def.fontSize = iattr(n, v, "fontSize", 0);
		s.nesting = iattr(n, v, "nesting", 0);
		u->styles.push_back(s);
	}
}

static void on_text(GMarkupParseContext*, const gchar* t, gsize len, gpointer ud, GError**)
{
	auto* st = static_cast<ParseState*>(ud);
	if (st->cur && st->kwId != -2) st->text.append(t, len);
}

static void on_end(GMarkupParseContext*, const gchar* el, gpointer ud, GError**)
{
	auto* st = static_cast<ParseState*>(ud);
	if (!strcmp(el, "UserLang")) { st->cur = nullptr; return; }
	if (strcmp(el, "Keywords") || !st->cur || st->kwId == -2) return;
	UdlDef* u = st->cur;
	const std::string& kwl = st->text;
	if (u->version.empty() && st->kwName == "Delimiters") {
		// pre 2.0: six characters (open/close of three delimiters)
		std::string k = kwl + "000000";
		std::string t = "00";
		if (k[0] != '0') t += k[0];
		t += " 01 02";
		if (k[3] != '0') t += k[3];
		t += " 03";
		if (k[1] != '0') t += k[1];
		t += " 04 05";
		if (k[4] != '0') t += k[4];
		t += " 06";
		if (k[2] != '0') t += k[2];
		t += " 07 08";
		if (k[5] != '0') t += k[5];
		t += " 09 10 11 12 13 14 15 16 17 18 19 20 21 22 23";
		u->kw[SCE_USER_KWLIST_DELIMITERS] = t;
	} else if (st->kwName == "Comment") {
		// pre 2.0: "0" line comment, "1" block open, "2" block close
		std::string t = " " + kwl;
		auto rep = [&t](const char* from, const char* to, bool advance) {
			size_t p = t.find(from);
			while (p != std::string::npos) {
				t.replace(p, 2, to);
				p = t.find(from, advance ? p + 1 : 0);
			}
		};
		rep(" 0", " 00", true);
		rep(" 1", " 03", false);
		rep(" 2", " 04", false);
		t += " 01 02";
		if (t[0] == ' ') t.erase(0, 1);
		u->kw[SCE_USER_KWLIST_COMMENTS] = t;
	} else if (st->kwId >= 0) {
		u->kw[st->kwId] = kwl.size() < 30720 ? kwl : "imported string too long, needs to be < max_char(30720)";
	}
	st->kwId = -2;
}

// the first "NN" group's word from a Comments list ("00// 01 02 03/* 04*/"), quotes removed
static std::string comment_word(const std::string& list, const char* group)
{
	std::vector<std::string> words;
	std::string w;
	bool dq = false, sq = false;
	for (char c : list + " ") {
		if (c == '"' && !sq) { dq = !dq; continue; }
		if (c == '\'' && !dq) { sq = !sq; continue; }
		if ((c == ' ' || c == '\t' || c == '\n' || c == '\r') && !dq && !sq) {
			if (!w.empty()) words.push_back(w);
			w.clear();
		} else w += c;
	}
	for (const auto& x : words)
		if (x.size() > 2 && x.compare(0, 2, group) == 0) {
			std::string r = x.substr(2);
			if (r.find("((") == 0) continue;   // ((EOL)) and the like are not text to insert
			return r;
		}
	return "";
}

bool udl_parse_file(const std::string& path, std::vector<UdlDef>& out, std::string* err)
{
	gchar* buf = nullptr;
	gsize len = 0;
	GError* e = nullptr;
	if (!g_file_get_contents(path.c_str(), &buf, &len, &e)) {
		if (err) *err = e ? e->message : "cannot read the file";
		if (e) g_error_free(e);
		return false;
	}
	const char* p = buf;
	if (len >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) { p += 3; len -= 3; }
	ParseState st;
	st.file = path;
	GMarkupParser parser = {on_start, on_end, on_text, nullptr, nullptr};
	GMarkupParseContext* ctx = g_markup_parse_context_new(&parser, (GMarkupParseFlags)0, &st, nullptr);
	bool ok = g_markup_parse_context_parse(ctx, p, (gssize)len, &e) && g_markup_parse_context_end_parse(ctx, &e);
	if (!ok && err) *err = e ? e->message : "not a valid XML file";
	if (e) g_error_free(e);
	g_markup_parse_context_free(ctx);
	g_free(buf);
	if (!ok) return false;
	if (st.out.empty()) {
		if (err) *err = "the file has no <UserLang> definition";
		return false;
	}
	for (auto& u : st.out) out.push_back(std::move(u));
	return true;
}

static void load_dir(const std::string& dir, std::vector<UdlDef>& out)
{
	GDir* gd = g_dir_open(dir.c_str(), 0, nullptr);
	if (!gd) return;
	std::vector<std::string> files;
	while (const char* n = g_dir_read_name(gd))
		if (g_str_has_suffix(n, ".xml") || g_str_has_suffix(n, ".XML")) files.push_back(dir + "/" + n);
	g_dir_close(gd);
	std::sort(files.begin(), files.end());
	for (const auto& f : files) {
		std::string err;
		if (!udl_parse_file(f, out, &err)) g_printerr("User Defined Language %s: %s\n", f.c_str(), err.c_str());
	}
}

void udl_load_all()
{
	static int generation = 0;
	++generation;
	std::vector<UdlDef> v;
	std::string single = app.cfgDir + "/userDefineLang.xml";
	if (g_file_test(single.c_str(), G_FILE_TEST_EXISTS)) udl_parse_file(single, v, nullptr);
	load_dir(udl_dir(), v);
	if (!app.dataDir.empty()) load_dir(app.dataDir + "/userDefineLangs", v);
	// the first definition of a name wins (the user's over the system's)
	std::vector<UdlDef> uniq;
	for (auto& u : v)
		if (std::none_of(uniq.begin(), uniq.end(), [&](const UdlDef& x) { return x.name == u.name; })) uniq.push_back(std::move(u));
	for (size_t i = 0; i < uniq.size(); ++i) uniq[i].uid = generation * 1000 + (int)i + 1;
	app.udls = std::move(uniq);

	// each UDL is also a LangDef (name "udl:<Name>"), for its extensions and comment toggling
	app.langs.erase(std::remove_if(app.langs.begin(), app.langs.end(), [](const LangDef& l) { return is_udl(l.name); }), app.langs.end());
	for (const auto& u : app.udls) {
		LangDef ld;
		ld.name = "udl:" + u.name;
		ld.ext = u.ext;
		const std::string& c = u.kw[SCE_USER_KWLIST_COMMENTS];
		ld.commentLine = comment_word(c, "00");
		ld.commentStart = comment_word(c, "03");
		ld.commentEnd = comment_word(c, "04");
		app.langs.push_back(ld);
	}
}

// the UDL for a file name, by its extension (or whole name), preferring one made for the
// current light/dark theme
std::string udl_for_file(const std::string& fileName)
{
	std::string lname = fileName;
	for (auto& ch : lname) ch = (char)g_ascii_tolower(ch);
	size_t dot = lname.rfind('.');
	std::string ext = dot == std::string::npos ? "" : lname.substr(dot + 1);
	const UdlDef* best = nullptr;
	for (const auto& u : app.udls) {
		gchar** exts = g_strsplit_set(u.ext.c_str(), " \t", -1);
		bool hit = false;
		for (gchar** e = exts; *e && !hit; ++e)
			if (**e && (g_ascii_strcasecmp(*e, ext.c_str()) == 0 || g_ascii_strcasecmp(*e, lname.c_str()) == 0)) hit = true;
		g_strfreev(exts);
		if (!hit) continue;
		if (u.darkTheme == theme_is_dark()) return "udl:" + u.name;
		if (!best) best = &u;
	}
	return best ? "udl:" + best->name : "";
}
