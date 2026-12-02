// View > Function List: Notepad++'s function list panel, using its functionList/*.xml parsers
// (~/.notepadpp-linux/functionList first, then the installed ones, with overrideMap.xml).
//
// The parsing follows Notepad++'s FunctionParser classes (functionParser.cpp: unit, zone/class
// and mixed parsers, comment zones, nested name expressions). Notepad++ runs the parsers' regular
// expressions with Boost (case-insensitive, "." matching line ends, ^ and $ at line starts and
// ends); here PCRE (GRegex) is given the same options and reads the same syntax ((?x) comments,
// named groups, lookbehind...).
#include "app.h"
#include <algorithm>
#include <cstring>
#include <memory>

namespace {

// ---------------------------------------------------------------- regular expressions
struct Text {
	const char* p = nullptr;
	size_t len = 0;
	bool raw = false;   // not valid UTF-8: match bytes
};

std::map<std::string, GRegex*> g_regexCache[2];
std::map<std::string, bool> g_reportedBad;

GRegex* regex_for(const std::string& expr, bool raw)
{
	auto& cache = g_regexCache[raw ? 1 : 0];
	auto it = cache.find(expr);
	if (it != cache.end()) return it->second;
	GError* e = nullptr;
	int flags = G_REGEX_CASELESS | G_REGEX_MULTILINE | G_REGEX_DOTALL | G_REGEX_NEWLINE_ANYCRLF | G_REGEX_OPTIMIZE;
	if (raw) flags |= G_REGEX_RAW;
	GRegex* re = g_regex_new(expr.c_str(), (GRegexCompileFlags)flags, (GRegexMatchFlags)0, &e);
	if (!re && !g_reportedBad[expr]) {
		g_reportedBad[expr] = true;
		g_printerr("Function List: cannot use the expression %s: %s\n", expr.c_str(), e ? e->message : "?");
	}
	if (e) g_error_free(e);
	cache[expr] = re;
	return re;
}

// the first match in [begin, end) (text before begin is seen by lookbehind, as Scintilla's
// search in target does); false if none. Empty matches are skipped, as Notepad++'s Boost
// search does (match_not_null).
bool search(const Text& t, const std::string& expr, size_t begin, size_t end, size_t& ms, size_t& me)
{
	if (begin > end || end > t.len) return false;
	GRegex* re = regex_for(expr, t.raw);
	if (!re) return false;
	GMatchInfo* mi = nullptr;
	GError* err = nullptr;
	bool found = g_regex_match_full(re, t.p, (gssize)end, (gint)begin, G_REGEX_MATCH_NOTEMPTY, &mi, &err);
	if (err) {
		if (!g_reportedBad[expr + "\n" + err->message]) {
			g_reportedBad[expr + "\n" + err->message] = true;
			g_printerr("Function List: matching %.60s...: %s\n", expr.c_str(), err->message);
		}
		g_error_free(err);
	}
	if (found) {
		gint s = -1, e = -1;
		g_match_info_fetch_pos(mi, 0, &s, &e);
		found = s >= 0;
		ms = (size_t)s;
		me = (size_t)e;
	}
	g_match_info_free(mi);
	return found;
}

std::string text_of(const Text& t, size_t s, size_t e)
{
	if (e > t.len) e = t.len;
	if (e > s + 1023) e = s + 1023;   // as Notepad++'s 1024-character buffer
	return s < e ? std::string(t.p + s, e - s) : std::string();
}

// ---------------------------------------------------------------- parsers
struct FoundInfo {
	std::string data, data2;   // function name, class name
	long long pos = -1, pos2 = -1;
};

using Zones = std::vector<std::pair<size_t, size_t>>;

bool in_zones(long long pos, const Zones& z)
{
	if (pos < 0) return false;
	for (const auto& x : z)
		if ((size_t)pos >= x.first && (size_t)pos < x.second) return true;
	return false;
}

void invert_zones(Zones& dest, const Zones& src, size_t begin, size_t end)
{
	if (src.empty()) {
		dest.push_back({begin, end});
		return;
	}
	if (begin < src[0].first) dest.push_back({begin, src[0].first - 1});
	size_t i = 0;
	for (size_t len = src.size() - 1; i < len; ++i) {
		size_t nb = src[i].second + 1, ne = src[i + 1].first - 1;
		if (nb < ne) dest.push_back({nb, ne});
	}
	size_t lastBegin = src[i].second + 1;
	if (lastBegin < end) dest.push_back({lastBegin, end});
}

std::string parse_sub_level(const Text& t, size_t begin, size_t end, std::vector<std::string> exprs, long long& foundPos)
{
	if (begin >= end) { foundPos = -1; return ""; }
	if (exprs.empty()) return "";
	size_t s, e;
	if (!search(t, exprs[0], begin, end, s, e)) { foundPos = -1; return ""; }
	if (exprs.size() >= 2) {
		exprs.erase(exprs.begin());
		return parse_sub_level(t, s, e, exprs, foundPos);
	}
	foundPos = (long long)s;
	return text_of(t, s, e);
}

struct Parser {
	std::string id, displayName, commentExpr;
	// unit part (<function>) and zone part (<classRange>)
	std::string funcExpr;
	std::vector<std::string> funcNameExprs, classNameExprs;
	bool hasZone = false, hasUnit = false;
	std::string rangeExpr, openSymbol, closeSymbol, zoneFuncExpr;
	std::vector<std::string> zoneClassNameExprs, zoneFuncNameExprs;

	void comment_zones(const Text& t, Zones& z, size_t begin, size_t end) const
	{
		if (begin >= end || commentExpr.empty()) return;
		size_t s, e;
		while (search(t, commentExpr, begin, end, s, e)) {
			if (e > end) break;
			z.push_back({s, e});
			if (e == end) break;
			begin = e > s ? e : s + 1;
		}
	}

	// Notepad++'s FunctionParser::funcParse
	void func_parse(const Text& t, std::vector<FoundInfo>& out, size_t begin, size_t end, const std::string& expr,
	                const std::vector<std::string>& nameExprs, const std::vector<std::string>& clsExprs,
	                const std::string& classStructName, const Zones* commentZones) const
	{
		if (begin >= end || expr.empty()) return;
		size_t s, e;
		while (search(t, expr, begin, end, s, e)) {
			if (e > end || e == end) break;
			FoundInfo fi;
			if (nameExprs.empty() && clsExprs.empty()) {
				fi.data = text_of(t, s, e);
				fi.pos = (long long)s;
			} else {
				long long fp = -1;
				if (!nameExprs.empty()) {
					fi.data = parse_sub_level(t, s, e, nameExprs, fp);
					fi.pos = fp;
				}
				if (!classStructName.empty()) {
					fi.data2 = classStructName;
					fi.pos2 = -1;
				} else if (!clsExprs.empty()) {
					fi.data2 = parse_sub_level(t, s, e, clsExprs, fp);
					fi.pos2 = fp;
				}
			}
			if (fi.pos != -1 || fi.pos2 != -1) {
				if (!commentZones || (!in_zones(fi.pos, *commentZones) && !in_zones(fi.pos2, *commentZones))) out.push_back(fi);
			}
			begin = e > s ? e : s + 1;   // (an empty match moves on one character)
		}
	}

	size_t body_close(const Text& t, size_t begin, const Zones& commentZones) const
	{
		size_t cntOpen = 1;
		if (begin >= t.len) return t.len;
		std::string both = "(" + openSymbol + "|" + closeSymbol + ")";
		size_t s, e, targetEnd = 0;
		bool found = search(t, both, begin, t.len, s, e);
		do {
			if (found) {
				targetEnd = e;
				if (!in_zones((long long)s, commentZones)) {
					size_t s2, e2;
					if (search(t, openSymbol, s, e, s2, e2)) ++cntOpen;
					else --cntOpen;
				}
			} else {
				cntOpen = 0;
				targetEnd = begin;
			}
			found = search(t, both, targetEnd, t.len, s, e);
		} while (cntOpen);
		return targetEnd;
	}

	void class_parse(const Text& t, std::vector<FoundInfo>& out, Zones& scanned, const Zones& commentZones, size_t begin, size_t end) const
	{
		if (begin >= end) return;
		size_t s, e;
		while (search(t, rangeExpr, begin, end, s, e)) {
			long long fp = 0;
			std::string className = parse_sub_level(t, s, e, zoneClassNameExprs, fp);
			if (!openSymbol.empty() && !closeSymbol.empty()) e = body_close(t, e, commentZones);
			if (e > end) break;
			scanned.push_back({s, e});
			if (e == end) break;
			if (!in_zones((long long)s, commentZones))
				func_parse(t, out, s, e, zoneFuncExpr, zoneFuncNameExprs, {}, className, &commentZones);
			begin = e > s ? e : s + 1;
		}
	}

	void parse(const Text& t, std::vector<FoundInfo>& out) const
	{
		size_t begin = 0, end = t.len;
		Zones commentZones;
		comment_zones(t, commentZones, begin, end);
		if (hasZone && hasUnit) {
			// FunctionMixParser
			Zones scanned, nonScanned;
			class_parse(t, out, scanned, commentZones, begin, end);
			for (const auto& z : Zones(scanned)) {
				Zones tmp;
				class_parse(t, out, tmp, commentZones, z.first, z.second);
			}
			invert_zones(nonScanned, scanned, begin, end);
			for (const auto& z : nonScanned) func_parse(t, out, z.first, z.second, funcExpr, funcNameExprs, classNameExprs, "", &commentZones);
		} else if (hasZone) {
			// FunctionZoneParser
			Zones nonComment, classZones;
			invert_zones(nonComment, commentZones, begin, end);
			for (const auto& z : nonComment) class_parse(t, out, classZones, commentZones, z.first, z.second);
		} else if (hasUnit) {
			// FunctionUnitParser
			Zones nonComment;
			invert_zones(nonComment, commentZones, begin, end);
			for (const auto& z : nonComment) func_parse(t, out, z.first, z.second, funcExpr, funcNameExprs, classNameExprs, "", nullptr);
		}
	}
};

// ---------------------------------------------------------------- parser files
struct XmlState {
	Parser* p = nullptr;
	std::vector<std::string> path;   // open elements
	bool ok = false;
};

const char* attr(const gchar** n, const gchar** v, const char* k)
{
	for (; *n; ++n, ++v)
		if (!strcmp(*n, k)) return *v;
	return nullptr;
}

void xml_start(GMarkupParseContext*, const gchar* el, const gchar** n, const gchar** v, gpointer ud, GError**)
{
	auto* st = static_cast<XmlState*>(ud);
	Parser* p = st->p;
	auto under = [&](const char* a) { return std::find(st->path.begin(), st->path.end(), a) != st->path.end(); };
	auto parent = [&]() { return st->path.empty() ? std::string() : st->path.back(); };
	if (!strcmp(el, "parser") && !st->ok) {
		const char* id = attr(n, v, "id");
		if (id && *id) {
			st->ok = true;
			p->id = id;
			const char* dn = attr(n, v, "displayName");
			p->displayName = dn && *dn ? dn : id;
			if (const char* c = attr(n, v, "commentExpr")) p->commentExpr = c;
		}
	} else if (st->ok && !strcmp(el, "classRange") && parent() == "parser") {
		const char* m = attr(n, v, "mainExpr");
		if (m && *m) {
			p->hasZone = true;
			p->rangeExpr = m;
			if (const char* o = attr(n, v, "openSymbole")) p->openSymbol = o;
			if (const char* c = attr(n, v, "closeSymbole")) p->closeSymbol = c;
		}
	} else if (st->ok && !strcmp(el, "function")) {
		const char* m = attr(n, v, "mainExpr");
		if (parent() == "classRange" && m && *m) p->zoneFuncExpr = m;
		else if (parent() == "parser" && m && *m) {
			p->hasUnit = true;
			p->funcExpr = m;
		}
	} else if (st->ok && (!strcmp(el, "nameExpr") || !strcmp(el, "funcNameExpr"))) {
		const char* x = attr(n, v, "expr");
		if (x && *x) {
			bool inZone = under("classRange");
			std::string pp = parent();
			if (inZone && pp == "className" && !strcmp(el, "nameExpr")) p->zoneClassNameExprs.push_back(x);
			else if (inZone && pp == "functionName" && !strcmp(el, "funcNameExpr")) p->zoneFuncNameExprs.push_back(x);
			else if (!inZone && pp == "functionName" && !strcmp(el, "nameExpr")) p->funcNameExprs.push_back(x);
			else if (!inZone && pp == "className" && !strcmp(el, "nameExpr")) p->classNameExprs.push_back(x);
		}
	}
	st->path.push_back(el);
}

void xml_end(GMarkupParseContext*, const gchar*, gpointer ud, GError**)
{
	auto* st = static_cast<XmlState*>(ud);
	if (!st->path.empty()) st->path.pop_back();
}

bool read_file(const std::string& path, std::string& out)
{
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(path.c_str(), &buf, &len, nullptr)) return false;
	out.assign(buf, len);
	g_free(buf);
	if (out.compare(0, 3, "\xEF\xBB\xBF") == 0) out.erase(0, 3);
	return true;
}

// XML attribute values have their tabs and line ends turned into spaces when read (the XML
// rule GMarkup follows), but the parsers' (?x) expressions need their line ends: a "#" comment
// runs to the end of its line. Notepad++'s XML reader keeps them, so here they are written as
// character references (which are kept) before parsing.
std::string keep_attribute_whitespace(const std::string& xml)
{
	std::string out;
	out.reserve(xml.size() + xml.size() / 8);
	size_t i = 0, n = xml.size();
	while (i < n) {
		char c = xml[i];
		if (c != '<') { out += c; ++i; continue; }
		auto skipTo = [&](const char* endMark) {
			size_t e = xml.find(endMark, i);
			e = e == std::string::npos ? n : e + strlen(endMark);
			out.append(xml, i, e - i);
			i = e;
		};
		if (xml.compare(i, 4, "<!--") == 0) { skipTo("-->"); continue; }
		if (xml.compare(i, 9, "<![CDATA[") == 0) { skipTo("]]>"); continue; }
		if (xml.compare(i, 2, "<?") == 0 || xml.compare(i, 2, "<!") == 0) { skipTo(">"); continue; }
		// a tag: copy it, escaping whitespace inside quoted values
		char quote = 0;
		for (; i < n; ++i) {
			c = xml[i];
			if (quote) {
				if (c == quote) quote = 0;
				else if (c == '\n') { out += "&#10;"; continue; }
				else if (c == '\r') { out += "&#13;"; continue; }
				else if (c == '\t') { out += "&#9;"; continue; }
			} else if (c == '"' || c == '\'') quote = c;
			else if (c == '>') { out += c; ++i; break; }
			out += c;
		}
	}
	return out;
}

std::unique_ptr<Parser> load_parser(const std::string& file)
{
	std::string xml;
	if (!read_file(file, xml)) return nullptr;
	xml = keep_attribute_whitespace(xml);
	auto p = std::make_unique<Parser>();
	XmlState st;
	st.p = p.get();
	GMarkupParser mp = {xml_start, xml_end, nullptr, nullptr, nullptr};
	GMarkupParseContext* ctx = g_markup_parse_context_new(&mp, (GMarkupParseFlags)0, &st, nullptr);
	GError* e = nullptr;
	bool ok = g_markup_parse_context_parse(ctx, xml.data(), (gssize)xml.size(), &e) && g_markup_parse_context_end_parse(ctx, &e);
	if (!ok) g_printerr("Function List: %s: %s\n", file.c_str(), e ? e->message : "not valid XML");
	if (e) g_error_free(e);
	g_markup_parse_context_free(ctx);
	if (!ok || !st.ok || (!p->hasUnit && !p->hasZone)) return nullptr;
	// a classRange without its <function> is not used (as Notepad++)
	if (p->hasZone && p->zoneFuncExpr.empty()) p->hasZone = false;
	if (!p->hasUnit && !p->hasZone) return nullptr;
	return p;
}

#ifndef FUNCLIST_TEST
std::vector<std::string> parser_dirs()
{
	std::vector<std::string> d = {app.cfgDir + "/functionList"};
	if (!app.dataDir.empty()) d.push_back(app.dataDir + "/functionList");
	return d;
}

// overrideMap.xml: langID -> file, UDL name -> file
struct OverrideMap {
	bool loaded = false;
	std::map<int, std::string> byLang;
	std::map<std::string, std::string> byUdl;
} g_override;

void om_start(GMarkupParseContext*, const gchar* el, const gchar** n, const gchar** v, gpointer, GError**)
{
	if (strcmp(el, "association")) return;
	const char* id = attr(n, v, "id");
	if (!id || !*id) return;
	const char* lid = attr(n, v, "langID");
	const char* udl = attr(n, v, "userDefinedLangName");
	if (lid && *lid) g_override.byLang[atoi(lid)] = id;
	else if (udl && *udl) g_override.byUdl[udl] = id;
}

void load_override_map()
{
	if (g_override.loaded) return;
	g_override.loaded = true;
	for (const auto& dir : parser_dirs()) {
		std::string xml;
		if (!read_file(dir + "/overrideMap.xml", xml)) continue;
		GMarkupParser mp = {om_start, nullptr, nullptr, nullptr, nullptr};
		GMarkupParseContext* ctx = g_markup_parse_context_new(&mp, (GMarkupParseFlags)0, nullptr, nullptr);
		bool ok = g_markup_parse_context_parse(ctx, xml.data(), (gssize)xml.size(), nullptr);
		g_markup_parse_context_free(ctx);
		if (ok) return;   // the first readable map (the user's) is used
	}
}

// Notepad++'s LangType number of a language (our table skips L_USER 15 and L_SEARCHRESULT 47)
int lang_type(const std::string& name)
{
	if (is_udl(name)) return 15;
	const auto& t = lang_table();
	for (size_t i = 0; i < t.size(); ++i)
		if (name == t[i].name) {
			int lt = (int)i;
			if (lt >= 15) ++lt;
			if (lt >= 47) ++lt;
			return lt;
		}
	return -1;
}

std::map<std::string, std::unique_ptr<Parser>> g_parsers;   // by file name, loaded on first use
std::map<std::string, bool> g_parserMissing;

const Parser* parser_for(const std::string& lang)
{
	load_override_map();
	std::string file;
	if (is_udl(lang)) {
		auto it = g_override.byUdl.find(lang.substr(4));
		if (it == g_override.byUdl.end()) return nullptr;
		file = it->second;
	} else {
		auto it = g_override.byLang.find(lang_type(lang));
		file = it != g_override.byLang.end() ? it->second : lang + ".xml";
	}
	auto it = g_parsers.find(file);
	if (it != g_parsers.end()) return it->second.get();
	if (g_parserMissing[file]) return nullptr;
	for (const auto& dir : parser_dirs()) {
		if (auto p = load_parser(dir + "/" + file)) {
			const Parser* r = p.get();
			g_parsers[file] = std::move(p);
			return r;
		}
	}
	g_parserMissing[file] = true;
	return nullptr;
}

#endif  // FUNCLIST_TEST

#ifndef FUNCLIST_TEST
// ---------------------------------------------------------------- the panel
enum { COL_NAME, COL_POS, COL_WEIGHT, COL_COUNT };

struct Panel {
	GtkWidget* box = nullptr;
	GtkWidget* search = nullptr;
	GtkWidget* sortBtn = nullptr;
	GtkWidget* tree = nullptr;
	GtkTreeStore* store = nullptr;
	bool visible = false;
	bool syncing = false;
	guint timer = 0;
	Doc* doc = nullptr;
	std::vector<FoundInfo> found;
	std::string fileName;
} g;

void reload();

// fills the tree: the file, its classes (with their functions) and its functions in document
// order (as Notepad++), or A to Z; with search text, the matching functions only
void fill()
{
	if (!g.store) return;
	std::string q;
	if (g.search) {
		gchar* f = g_utf8_casefold(gtk_entry_get_text(GTK_ENTRY(g.search)), -1);
		q = f;
		g_free(f);
	}
	gtk_tree_store_clear(g.store);
	if (g.fileName.empty()) return;
	GtkTreeIter root;
	gtk_tree_store_append(g.store, &root, nullptr);
	gtk_tree_store_set(g.store, &root, COL_NAME, g.fileName.c_str(), COL_POS, (gint64)-1, COL_WEIGHT, PANGO_WEIGHT_BOLD, -1);
	std::map<std::string, GtkTreeIter> classes;
	std::vector<const FoundInfo*> items;
	for (const FoundInfo& fi : g.found) items.push_back(&fi);
	if (app.set.funcListSort) {
		// A to Z: classes by name, and the functions within each by name
		auto key = [](const FoundInfo* f) { return f->data.empty() ? f->data2 : f->data; };
		std::stable_sort(items.begin(), items.end(), [&](const FoundInfo* a, const FoundInfo* b) {
			if (a->data2 != b->data2) return g_utf8_collate(a->data2.c_str(), b->data2.c_str()) < 0;
			return g_utf8_collate(key(a).c_str(), key(b).c_str()) < 0;
		});
	}
	for (const FoundInfo* fp : items) {
		const FoundInfo& fi = *fp;
		std::string name = fi.data.empty() ? fi.data2 : fi.data;
		if (!q.empty()) {
			gchar* f = g_utf8_casefold(name.c_str(), -1);
			bool hit = strstr(f, q.c_str()) != nullptr;
			g_free(f);
			if (!hit) continue;
		}
		GtkTreeIter parent = root;
		if (!fi.data2.empty() && !fi.data.empty() && q.empty()) {
			auto it = classes.find(fi.data2);
			if (it == classes.end()) {
				GtkTreeIter c;
				gtk_tree_store_append(g.store, &c, &root);
				gtk_tree_store_set(g.store, &c, COL_NAME, fi.data2.c_str(), COL_POS, (gint64)(fi.pos2 >= 0 ? fi.pos2 : fi.pos),
				                   COL_WEIGHT, PANGO_WEIGHT_SEMIBOLD, -1);
				it = classes.emplace(fi.data2, c).first;
			}
			parent = it->second;
		}
		GtkTreeIter leaf;
		gtk_tree_store_append(g.store, &leaf, &parent);
		gtk_tree_store_set(g.store, &leaf, COL_NAME, name.c_str(), COL_POS, (gint64)fi.pos, COL_WEIGHT, PANGO_WEIGHT_NORMAL, -1);
	}
	gtk_tree_view_expand_all(GTK_TREE_VIEW(g.tree));
}

void reload()
{
	if (!g.visible) return;
	Doc* d = current_doc();
	g.doc = d;
	g.found.clear();
	g.fileName.clear();
	if (d) {
		const Parser* p = parser_for(d->lang);
		if (p) {
			Text t;
			t.p = reinterpret_cast<const char*>(SS(d->sci, SCI_GETCHARACTERPOINTER));
			t.len = (size_t)SS(d->sci, SCI_GETLENGTH);
			t.raw = !g_utf8_validate(t.p, (gssize)t.len, nullptr);
			if (t.p) p->parse(t, g.found);
			g.fileName = doc_title(d);
		}
	}
	fill();
	funclist_caret_moved(d);
}

gboolean reload_later(gpointer)
{
	g.timer = 0;
	reload();
	return G_SOURCE_REMOVE;
}

// goes to the entry's position, with its line in the middle of the view (as Notepad++)
void open_entry(GtkTreePath* path)
{
	GtkTreeIter it;
	if (!gtk_tree_model_get_iter(gtk_tree_view_get_model(GTK_TREE_VIEW(g.tree)), &it, path)) return;
	gint64 pos = -1;
	gtk_tree_model_get(gtk_tree_view_get_model(GTK_TREE_VIEW(g.tree)), &it, COL_POS, &pos, -1);
	Doc* d = current_doc();
	if (pos < 0 || !d) {
		if (gtk_tree_view_row_expanded(GTK_TREE_VIEW(g.tree), path)) gtk_tree_view_collapse_row(GTK_TREE_VIEW(g.tree), path);
		else gtk_tree_view_expand_row(GTK_TREE_VIEW(g.tree), path, FALSE);
		return;
	}
	sptr_t line = SS(d->sci, SCI_LINEFROMPOSITION, (uptr_t)pos);
	SS(d->sci, SCI_ENSUREVISIBLE, line);
	SS(d->sci, SCI_GOTOPOS, (uptr_t)pos);
	sptr_t visible = SS(d->sci, SCI_VISIBLEFROMDOCLINE, line);
	SS(d->sci, SCI_SETFIRSTVISIBLELINE, std::max<sptr_t>(0, visible - SS(d->sci, SCI_LINESONSCREEN) / 2));
	gtk_widget_grab_focus(d->sci);
}

void create()
{
	if (g.box) return;
	g.box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
	g.search = gtk_search_entry_new();
	gtk_widget_set_tooltip_text(g.search, "Search functions (Esc clears)");
	gtk_box_pack_start(GTK_BOX(bar), g.search, TRUE, TRUE, 0);
	g.sortBtn = gtk_toggle_button_new();
	gtk_button_set_image(GTK_BUTTON(g.sortBtn), gtk_image_new_from_icon_name("view-sort-ascending-symbolic", GTK_ICON_SIZE_BUTTON));
	gtk_widget_set_tooltip_text(g.sortBtn, "Sort A to Z (off: in document order)");
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(g.sortBtn), app.set.funcListSort);
	gtk_box_pack_start(GTK_BOX(bar), g.sortBtn, FALSE, FALSE, 0);
	GtkWidget* rel = gtk_button_new_from_icon_name("view-refresh-symbolic", GTK_ICON_SIZE_BUTTON);
	gtk_widget_set_tooltip_text(rel, "Reload");
	gtk_box_pack_start(GTK_BOX(bar), rel, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(g.box), bar, FALSE, FALSE, 2);

	g.store = gtk_tree_store_new(COL_COUNT, G_TYPE_STRING, G_TYPE_INT64, G_TYPE_INT);
	g.tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(g.store));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(g.tree), FALSE);
	gtk_tree_view_set_enable_search(GTK_TREE_VIEW(g.tree), FALSE);
	GtkCellRenderer* r = gtk_cell_renderer_text_new();
	GtkTreeViewColumn* c = gtk_tree_view_column_new_with_attributes("Function", r, "text", COL_NAME, "weight", COL_WEIGHT, nullptr);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g.tree), c);
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_container_add(GTK_CONTAINER(sw), g.tree);
	gtk_box_pack_start(GTK_BOX(g.box), sw, TRUE, TRUE, 0);

	g_signal_connect(g.search, "search-changed", G_CALLBACK(+[](GtkSearchEntry*, gpointer) { fill(); }), nullptr);
	g_signal_connect(g.search, "stop-search", G_CALLBACK(+[](GtkSearchEntry* e, gpointer) {
		gtk_entry_set_text(GTK_ENTRY(e), "");
		if (Doc* d = current_doc()) gtk_widget_grab_focus(d->sci);
	}), nullptr);
	g_signal_connect(g.search, "activate", G_CALLBACK(+[](GtkEntry*, gpointer) {
		// Enter in the search box opens the first match
		GtkTreePath* p = gtk_tree_path_new_from_string("0:0");
		open_entry(p);
		gtk_tree_path_free(p);
	}), nullptr);
	g_signal_connect(g.sortBtn, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
		app.set.funcListSort = gtk_toggle_button_get_active(b);
		fill();
		if (Doc* d = current_doc()) funclist_caret_moved(d);
	}), nullptr);
	g_signal_connect(rel, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { reload(); }), nullptr);
	g_signal_connect(g.tree, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath* p, GtkTreeViewColumn*, gpointer) {
		if (!g.syncing) open_entry(p);
	}), nullptr);

	g_signal_connect(g.box, "show", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g.visible = true;
		app.set.funcList = true;
		auto it = app.checks.find("funclist");
		if (it != app.checks.end() && !gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(it->second)))
			gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), TRUE);
		reload();
	}), nullptr);
	g_signal_connect(g.box, "hide", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g.visible = false;
		if (app.quitting) return;   // closing the editor keeps the panel open for next time
		app.set.funcList = false;
		auto it = app.checks.find("funclist");
		if (it != app.checks.end() && gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(it->second)))
			gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), FALSE);
	}), nullptr);
	g_object_ref_sink(g.box);
	host_dock_add(g.box, L"Function List");
}

}  // namespace

void funclist_toggle(bool show)
{
	if (show) create();
	if (!g.box) return;
	if (show != g.visible) host_dock_show(g.box, show);
}

void funclist_update(Doc* d)
{
	if (!g.visible || (d && d != current_doc())) return;
	if (g.timer) { g_source_remove(g.timer); g.timer = 0; }
	if (g.search) {
		g.syncing = true;
		gtk_entry_set_text(GTK_ENTRY(g.search), "");
		g.syncing = false;
	}
	reload();
}

void funclist_text_changed(Doc* d)
{
	if (!g.visible || d != current_doc()) return;
	if (g.timer) g_source_remove(g.timer);
	g.timer = g_timeout_add(1500, reload_later, nullptr);
}

// selects the last function that starts at or before the caret's line (as Notepad++'s markEntry)
void funclist_caret_moved(Doc* d)
{
	if (!g.visible || !d || d != current_doc() || !g.tree) return;
	sptr_t line = SS(d->sci, SCI_LINEFROMPOSITION, SS(d->sci, SCI_GETCURRENTPOS));
	GtkTreeModel* m = gtk_tree_view_get_model(GTK_TREE_VIEW(g.tree));
	GtkTreePath* best = nullptr;
	sptr_t bestLine = -1;
	std::function<void(GtkTreeIter*)> walk = [&](GtkTreeIter* parent) {
		GtkTreeIter it;
		if (!gtk_tree_model_iter_children(m, &it, parent)) return;
		do {
			if (gtk_tree_model_iter_has_child(m, &it)) walk(&it);
			else {
				gint64 pos = -1;
				gtk_tree_model_get(m, &it, COL_POS, &pos, -1);
				if (pos < 0) continue;
				sptr_t l = SS(d->sci, SCI_LINEFROMPOSITION, (uptr_t)pos);
				if (l <= line && l > bestLine) {
					bestLine = l;
					if (best) gtk_tree_path_free(best);
					best = gtk_tree_model_get_path(m, &it);
				}
			}
		} while (gtk_tree_model_iter_next(m, &it));
	};
	walk(nullptr);
	GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(g.tree));
	g.syncing = true;
	if (best) {
		gtk_tree_selection_select_path(sel, best);
		gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(g.tree), best, nullptr, FALSE, 0, 0);
		gtk_tree_path_free(best);
	} else {
		gtk_tree_selection_unselect_all(sel);
	}
	g.syncing = false;
}
#endif  // FUNCLIST_TEST

#ifdef FUNCLIST_TEST
}  // namespace
// tests/funclist_test: runs a parser file on a text file and prints the result as Notepad++'s
// "-export=functionList" does (PowerEditor/Test/FunctionList/*/unitTest.expected.result)
static std::string json_str(const std::string& s)
{
	std::string r = "\"";
	for (unsigned char c : s) {
		if (c == '"') r += "\\\"";
		else if (c == '\\') r += "\\\\";
		else if (c == '\n') r += "\\n";
		else if (c == '\r') r += "\\r";
		else if (c == '\t') r += "\\t";
		else if (c == '\b') r += "\\b";
		else if (c == '\f') r += "\\f";
		else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); r += b; }
		else r += (char)c;
	}
	return r + "\"";
}

int main(int argc, char** argv)
{
	if (argc < 3) { fprintf(stderr, "usage: funclist_test <parser.xml> <file> [root name]\n"); return 2; }
	auto p = load_parser(argv[1]);
	if (!p) { fprintf(stderr, "cannot load %s\n", argv[1]); return 2; }
	std::string text;
	if (!read_file(argv[2], text)) { fprintf(stderr, "cannot read %s\n", argv[2]); return 2; }
	Text t{text.c_str(), text.size(), !g_utf8_validate(text.c_str(), (gssize)text.size(), nullptr)};
	std::vector<FoundInfo> found;
	p->parse(t, found);
	std::vector<std::string> leaves;
	std::vector<std::pair<std::string, std::vector<std::string>>> nodes;
	for (const auto& fi : found) {
		if (!fi.data2.empty()) {
			auto it = std::find_if(nodes.begin(), nodes.end(), [&](const auto& n) { return n.first == fi.data2; });
			if (it == nodes.end()) { nodes.push_back({fi.data2, {}}); it = nodes.end() - 1; }
			it->second.push_back(fi.data);
		} else leaves.push_back(fi.data);
	}
	auto arr = [](const std::vector<std::string>& v) {
		std::string r = "[";
		for (size_t i = 0; i < v.size(); ++i) r += (i ? "," : "") + json_str(v[i]);
		return r + "]";
	};
	std::string out = "{";
	bool first = true;
	if (!leaves.empty()) { out += "\"leaves\":" + arr(leaves); first = false; }
	if (!nodes.empty()) {
		out += std::string(first ? "" : ",") + "\"nodes\":[";
		for (size_t i = 0; i < nodes.size(); ++i)
			out += (i ? "," : "") + std::string("{\"leaves\":") + arr(nodes[i].second) + ",\"name\":" + json_str(nodes[i].first) + "}";
		out += "]";
		first = false;
	}
	out += std::string(first ? "" : ",") + "\"root\":" + json_str(argc > 3 ? argv[3] : "unitTest") + "}";
	printf("%s", out.c_str());
	return 0;
}
#endif
