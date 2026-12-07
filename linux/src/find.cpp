// Find / Replace / Find in Files / Mark dialog, search results panel, Go to line
#include "app.h"
#include <algorithm>
#include <cstring>
#include <sys/stat.h>

enum { M_FIND, M_REPLACE, M_FIF, M_MARK };

struct SearchOpts {
	std::string pattern, replacement;
	int mode = 0;   // 0 normal, 1 extended, 2 regex
	bool matchCase = false, wholeWord = false, dotNl = false;
};

static struct {
	GtkWidget* win = nullptr;
	GtkWidget* tabs;
	GtkWidget *findCombo, *replCombo, *replLabel, *filtLabel, *filtEntry, *dirLabel, *dirBox, *dirCombo;
	GtkWidget *chkBack, *chkWhole, *chkCase, *chkWrap, *chkInSel, *chkBookmark, *chkPurge, *chkSub, *chkHidden, *chkDotNl;
	GtkWidget *rbNormal, *rbExt, *rbRegex;
	GtkWidget *bFindNext, *bCount, *bFindAllCur, *bFindAllOpen, *bReplace, *bReplaceAll, *bReplaceAllOpen, *bFindAll, *bMarkAll, *bClearMarks;
	GtkWidget* status;
	int mode = M_FIND;
	bool busy = false, cancel = false;
	SearchOpts last;
	bool haveLast = false;
} F;

// ---------------------------------------------------------------- helpers
static std::string combo_text(GtkWidget* c) { return gtk_entry_get_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(c)))); }
static bool chk(GtkWidget* w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)); }

static void set_status(const std::string& msg, const char* color)
{
	if (!F.win) return;
	if (theme_is_dark()) {
		static const std::map<std::string, const char*> dark = {{"blue", "#6cb6ff"}, {"darkgreen", "#6fdc6f"}, {"red", "#ff6b6b"}, {"black", "#e0e0e0"}, {"gray", "#a0a0a0"}};
		auto it = dark.find(color);
		if (it != dark.end()) color = it->second;
	}
	gchar* esc = g_markup_escape_text(msg.c_str(), -1);
	std::string m = std::string("<span foreground='") + color + "'>" + esc + "</span>";
	gtk_label_set_markup(GTK_LABEL(F.status), m.c_str());
	g_free(esc);
}

static void fill_combo(GtkWidget* c, const std::vector<std::string>& h)
{
	std::string cur = combo_text(c);
	gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(c));
	for (const auto& s : h) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c), s.c_str());
	gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(c))), cur.c_str());
}

static std::string unescape_ext(const std::string& s)
{
	std::string o;
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] != '\\' || i + 1 >= s.size()) { o += s[i]; continue; }
		char c = s[++i];
		auto hex = [&](int n) {
			std::string h = s.substr(i + 1, n);
			if ((int)h.size() < n || h.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
			gunichar u = (gunichar)strtoul(h.c_str(), nullptr, 16);
			char buf[8];
			if (n == 2) o += (char)u;
			else o.append(buf, g_unichar_to_utf8(u, buf));
			i += n;
			return true;
		};
		switch (c) {
		case 'n': o += '\n'; break;
		case 'r': o += '\r'; break;
		case 't': o += '\t'; break;
		case '0': o += '\0'; break;
		case '\\': o += '\\'; break;
		case 'x': if (!hex(2)) o += "\\x"; break;
		case 'u': if (!hex(4)) o += "\\u"; break;
		default: o += '\\'; o += c;
		}
	}
	return o;
}

static SearchOpts read_opts()
{
	SearchOpts o;
	o.pattern = combo_text(F.findCombo);
	o.replacement = combo_text(F.replCombo);
	o.mode = chk(F.rbRegex) ? 2 : chk(F.rbExt) ? 1 : 0;
	o.matchCase = chk(F.chkCase);
	o.wholeWord = chk(F.chkWhole) && o.mode != 2;
	o.dotNl = chk(F.chkDotNl);
	return o;
}

static GRegex* compile(const SearchOpts& o, bool raw, std::string* err)
{
	std::string pat;
	if (o.mode == 2) {
		pat = o.pattern;
	} else {
		std::string lit = o.mode == 1 ? unescape_ext(o.pattern) : o.pattern;
		gchar* e = g_regex_escape_string(lit.c_str(), (gint)lit.size());
		pat = e;
		g_free(e);
	}
	if (o.wholeWord) pat = "(?<!\\w)(?:" + pat + ")(?!\\w)";
	int fl = G_REGEX_MULTILINE | G_REGEX_NEWLINE_ANYCRLF;
	if (!o.matchCase) fl |= G_REGEX_CASELESS;
	if (o.dotNl && o.mode == 2) fl |= G_REGEX_DOTALL;
	if (raw) fl |= G_REGEX_RAW;
	GError* ge = nullptr;
	GRegex* re = g_regex_new(pat.c_str(), (GRegexCompileFlags)fl, (GRegexMatchFlags)0, &ge);
	if (!re && err) *err = ge ? ge->message : "invalid expression";
	g_clear_error(&ge);
	return re;
}

// Build replacement text for a match
static std::string expand(const SearchOpts& o, GMatchInfo* mi)
{
	if (o.mode == 0) return o.replacement;
	if (o.mode == 1) return unescape_ext(o.replacement);
	// Notepad++ (boost) style $1 / ${name} / $& -> GLib \1 / \g<name> / \0
	std::string r;
	const std::string& s = o.replacement;
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] == '$' && i + 1 < s.size()) {
			char c = s[i + 1];
			if (c == '$') { r += '$'; ++i; continue; }
			if (c == '&') { r += "\\0"; ++i; continue; }
			if (g_ascii_isdigit(c)) { r += "\\g<"; ++i; while (i < s.size() && g_ascii_isdigit(s[i])) r += s[i++]; r += '>'; --i; continue; }
			if (c == '{') { size_t e = s.find('}', i); if (e != std::string::npos) { r += "\\g<" + s.substr(i + 2, e - i - 2) + ">"; i = e; continue; } }
		}
		r += s[i];
	}
	gchar* out = g_match_info_expand_references(mi, r.c_str(), nullptr);
	std::string res = out ? out : "";
	g_free(out);
	return res;
}

struct DocText { const char* text; gssize len; bool raw; };
static DocText doc_text(Doc* d)
{
	const char* t = (const char*)SS(d->sci, SCI_GETCHARACTERPOINTER);
	gssize len = SS(d->sci, SCI_GETLENGTH);
	return {t, len, !g_utf8_validate(t, len, nullptr)};
}

// Iterate over matches in text[from, to). cb returns false to stop.
static void each_match(GRegex* re, const char* text, gssize to, gssize from, const std::function<bool(GMatchInfo*, int, int)>& cb)
{
	GMatchInfo* mi = nullptr;
	if (from > to) return;
	g_regex_match_full(re, text, to, from, (GRegexMatchFlags)0, &mi, nullptr);
	while (mi && g_match_info_matches(mi)) {
		int s, e;
		g_match_info_fetch_pos(mi, 0, &s, &e);
		if (!cb(mi, s, e)) break;
		if (!g_match_info_next(mi, nullptr)) break;
	}
	g_match_info_free(mi);
}

struct Prepared {
	Doc* d;
	SearchOpts o;
	GRegex* re = nullptr;
	DocText t{};
	~Prepared() { if (re) g_regex_unref(re); }
};

static bool prepare(Prepared& p, Doc* d, const SearchOpts& o)
{
	p.d = d;
	p.o = o;
	if (o.pattern.empty()) { set_status("Find: empty search string", "red"); return false; }
	p.t = doc_text(d);
	std::string err;
	p.re = compile(o, p.t.raw, &err);
	if (!p.re) { set_status("Find: Invalid regular expression: " + err, "red"); return false; }
	return true;
}

static void select_match(Doc* d, gssize s, gssize e)
{
	sptr_t line = SS(d->sci, SCI_LINEFROMPOSITION, s);
	SS(d->sci, SCI_ENSUREVISIBLEENFORCEPOLICY, line);
	SS(d->sci, SCI_SETSEL, s, e);
	SS(d->sci, SCI_SCROLLRANGE, s, e);
}

static void remember(const SearchOpts& o, bool repl)
{
	F.last = o;
	F.haveLast = true;
	push_history(app.set.findHist, o.pattern);
	if (repl) push_history(app.set.replHist, o.replacement);
	if (F.win) {
		fill_combo(F.findCombo, app.set.findHist);
		fill_combo(F.replCombo, app.set.replHist);
	}
}

// ---------------------------------------------------------------- find next / prev
static bool do_find(Doc* d, const SearchOpts& o, bool backward, bool wrap)
{
	Prepared p;
	if (!prepare(p, d, o)) return false;
	gssize selS = SS(d->sci, SCI_GETSELECTIONSTART), selE = SS(d->sci, SCI_GETSELECTIONEND);
	gssize fs = -1, fe = -1;
	bool wrapped = false;
	if (!backward) {
		each_match(p.re, p.t.text, p.t.len, selE, [&](GMatchInfo*, int s, int e) {
			if (s == e && s == selE && selS == selE) return true;   // don't get stuck on an empty match at the caret
			fs = s; fe = e;
			return false;
		});
		if (fs < 0 && wrap) {
			each_match(p.re, p.t.text, p.t.len, 0, [&](GMatchInfo*, int s, int e) { fs = s; fe = e; return false; });
			wrapped = fs >= 0;
		}
	} else {
		each_match(p.re, p.t.text, p.t.len, 0, [&](GMatchInfo*, int s, int e) {
			if (e > selS || (s == selS && e == selS)) return false;
			fs = s; fe = e;
			return true;
		});
		if (fs < 0 && wrap) {
			each_match(p.re, p.t.text, p.t.len, 0, [&](GMatchInfo*, int s, int e) { fs = s; fe = e; return true; });
			wrapped = fs >= 0;
		}
	}
	if (fs < 0) {
		set_status("Find: Can't find the text \"" + o.pattern + "\"", "red");
		gtk_widget_error_bell(app.win);
		return false;
	}
	select_match(d, fs, fe);
	if (wrapped)
		set_status(std::string("Find: Found the 1st occurrence from the ") + (backward ? "bottom" : "top") + ". The " +
		           (backward ? "start" : "end") + " of the document has been reached.", "darkgreen");
	else
		set_status("", "black");
	return true;
}

void find_again(bool backward)
{
	Doc* d = current_doc();
	if (!d) return;
	if (!F.haveLast) { find_show(M_FIND); return; }
	bool wrap = F.win ? chk(F.chkWrap) : true;
	do_find(d, F.last, backward, wrap);
}

void find_selected(bool backward)
{
	Doc* d = current_doc();
	if (!d) return;
	std::string w = get_sel_or_word(d, true);
	if (w.empty()) return;
	SearchOpts o;
	o.pattern = w;
	o.matchCase = F.win ? chk(F.chkCase) : false;
	o.wholeWord = F.win ? chk(F.chkWhole) : false;
	remember(o, false);
	if (F.win) gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(F.findCombo))), w.c_str());
	do_find(d, o, backward, true);
}

// ---------------------------------------------------------------- replace / count / mark
static int replace_all_in(Doc* d, const SearchOpts& o, bool inSel)
{
	Prepared p;
	if (!prepare(p, d, o)) return -1;
	if (SS(d->sci, SCI_GETREADONLY)) return 0;
	gssize from = 0, to = p.t.len;
	if (inSel) { from = SS(d->sci, SCI_GETSELECTIONSTART); to = SS(d->sci, SCI_GETSELECTIONEND); }
	struct R { int s, e; std::string r; };
	std::vector<R> reps;
	each_match(p.re, p.t.text, to, from, [&](GMatchInfo* mi, int s, int e) { reps.push_back({s, e, expand(o, mi)}); return true; });
	if (reps.empty()) return 0;
	gssize delta = 0;
	SS(d->sci, SCI_BEGINUNDOACTION);
	for (auto it = reps.rbegin(); it != reps.rend(); ++it) {
		SS(d->sci, SCI_SETTARGETRANGE, it->s, it->e);
		SS(d->sci, SCI_REPLACETARGET, it->r.size(), (sptr_t)it->r.c_str());
		delta += (gssize)it->r.size() - (it->e - it->s);
	}
	SS(d->sci, SCI_ENDUNDOACTION);
	if (inSel) SS(d->sci, SCI_SETSEL, from, to + delta);
	return (int)reps.size();
}

static void on_replace()
{
	Doc* d = current_doc();
	if (!d) return;
	SearchOpts o = read_opts();
	remember(o, true);
	Prepared p;
	if (!prepare(p, d, o)) return;
	gssize selS = SS(d->sci, SCI_GETSELECTIONSTART), selE = SS(d->sci, SCI_GETSELECTIONEND);
	bool replaced = false;
	if (!SS(d->sci, SCI_GETREADONLY)) {
		GMatchInfo* mi = nullptr;
		if (g_regex_match_full(p.re, p.t.text, p.t.len, selS, G_REGEX_MATCH_ANCHORED, &mi, nullptr)) {
			int s, e;
			g_match_info_fetch_pos(mi, 0, &s, &e);
			if (s == selS && e == selE) {
				std::string r = expand(o, mi);
				SS(d->sci, SCI_SETTARGETRANGE, s, e);
				SS(d->sci, SCI_REPLACETARGET, r.size(), (sptr_t)r.c_str());
				SS(d->sci, SCI_SETSEL, s + (gssize)r.size(), s + (gssize)r.size());
				replaced = true;
			}
		}
		g_match_info_free(mi);
	}
	bool found = do_find(d, o, chk(F.chkBack), chk(F.chkWrap));
	if (replaced) set_status(found ? "Replace: 1 occurrence was replaced. The next occurrence found." : "Replace: 1 occurrence was replaced. No more occurrences.",
	                         found ? "blue" : "darkgreen");
}

static void on_replace_all(bool allDocs)
{
	SearchOpts o = read_opts();
	remember(o, true);
	int total = 0, ndocs = 0;
	std::vector<Doc*> docs = allDocs ? all_docs() : std::vector<Doc*>{current_doc()};
	for (Doc* d : docs) {
		if (!d) continue;
		int n = replace_all_in(d, o, !allDocs && chk(F.chkInSel));
		if (n < 0) return;
		total += n;
		if (n) ++ndocs;
	}
	if (allDocs) set_status("Replace in Opened Files: " + std::to_string(total) + " occurrences were replaced in " + std::to_string(ndocs) + " documents.", "blue");
	else set_status("Replace All: " + std::to_string(total) + " occurrence" + (total == 1 ? " was" : "s were") + " replaced.", total ? "blue" : "red");
}

static void on_count()
{
	Doc* d = current_doc();
	SearchOpts o = read_opts();
	remember(o, false);
	Prepared p;
	if (!d || !prepare(p, d, o)) return;
	int n = 0;
	gssize from = 0, to = p.t.len;
	if (chk(F.chkInSel) && !SS(d->sci, SCI_GETSELECTIONEMPTY)) { from = SS(d->sci, SCI_GETSELECTIONSTART); to = SS(d->sci, SCI_GETSELECTIONEND); }
	each_match(p.re, p.t.text, to, from, [&](GMatchInfo*, int, int) { ++n; return true; });
	set_status("Count: " + std::to_string(n) + " match" + (n == 1 ? "." : "es."), n ? "blue" : "red");
}

static void clear_marks(Doc* d)
{
	SS(d->sci, SCI_SETINDICATORCURRENT, INDIC_FOUND);
	SS(d->sci, SCI_INDICATORCLEARRANGE, 0, SS(d->sci, SCI_GETLENGTH));
}

static void on_mark_all()
{
	Doc* d = current_doc();
	SearchOpts o = read_opts();
	remember(o, false);
	Prepared p;
	if (!d || !prepare(p, d, o)) return;
	if (chk(F.chkPurge)) {
		clear_marks(d);
		if (chk(F.chkBookmark)) SS(d->sci, SCI_MARKERDELETEALL, MARK_BOOKMARK);
	}
	gssize from = 0, to = p.t.len;
	if (chk(F.chkInSel) && !SS(d->sci, SCI_GETSELECTIONEMPTY)) { from = SS(d->sci, SCI_GETSELECTIONSTART); to = SS(d->sci, SCI_GETSELECTIONEND); }
	std::vector<std::pair<int, int>> ms;
	each_match(p.re, p.t.text, to, from, [&](GMatchInfo*, int s, int e) { ms.push_back({s, e}); return true; });
	SS(d->sci, SCI_SETINDICATORCURRENT, INDIC_FOUND);
	bool bm = chk(F.chkBookmark);
	for (auto& m : ms) {
		if (m.second > m.first) SS(d->sci, SCI_INDICATORFILLRANGE, m.first, m.second - m.first);
		if (bm) SS(d->sci, SCI_MARKERADD, SS(d->sci, SCI_LINEFROMPOSITION, m.first), MARK_BOOKMARK);
	}
	int n = (int)ms.size();
	set_status("Mark: " + std::to_string(n) + " match" + (n == 1 ? "." : "es."), n ? "blue" : "red");
}

// ---------------------------------------------------------------- results panel
// RC_PLAIN: a found line's whole text (what Copy Selected Line(s) copies)
enum { RC_TEXT, RC_KEY, RC_LINE, RC_COL, RC_LEN, RC_PLAIN, RC_N };

static std::string esc(const std::string& s)
{
	gchar* v = g_utf8_make_valid(s.c_str(), (gssize)s.size());
	gchar* e = g_markup_escape_text(v, -1);
	std::string r = e;
	g_free(e);
	g_free(v);
	return r;
}

struct LineHit { int line; gssize lineStart; std::vector<std::pair<gssize, gssize>> ms; };

// Search one buffer, collecting matches grouped by line
static std::vector<LineHit> search_buffer(GRegex* re, const char* text, gssize len, int& hits, gssize from = 0)
{
	std::vector<LineHit> out;
	int line = 0;
	gssize scan = 0, lineStart = 0;
	each_match(re, text, len, from, [&](GMatchInfo*, int s, int e) {
		while (scan < s) {
			char c = text[scan++];
			if (c == '\n' || (c == '\r' && (scan >= len || text[scan] != '\n'))) { ++line; lineStart = scan; }
		}
		if (out.empty() || out.back().line != line) out.push_back({line, lineStart, {}});
		out.back().ms.push_back({s, e});
		++hits;
		return hits < 100000 && !F.cancel;
	});
	return out;
}

static void add_file_results(GtkTreeIter* parent, const std::string& key, const std::string& shown, const char* text, gssize len,
                             const std::vector<LineHit>& lines, int fileHits)
{
	GtkTreeIter fit;
	gtk_tree_store_append(app.resultsStore, &fit, parent);
	std::string fm = std::string("<span foreground='") + (theme_is_dark() ? "#6fdc6f" : "#008000") + "'>" + esc(shown) + "</span> (" + std::to_string(fileHits) + " hit" + (fileHits == 1 ? "" : "s") + ")";
	gtk_tree_store_set(app.resultsStore, &fit, RC_TEXT, fm.c_str(), RC_KEY, key.c_str(), RC_LINE, -1, RC_COL, (gint64)0, RC_LEN, 0, -1);
	for (const auto& lh : lines) {
		gssize le = lh.lineStart;
		while (le < len && text[le] != '\n' && text[le] != '\r') ++le;
		gssize shownEnd = std::min(le, lh.lineStart + 400);
		// Preferences > Searching: one entry per found line (all its matches shown), or one per match
		size_t entries = app.set.oneEntryPerLine ? 1 : lh.ms.size();
		for (size_t k = 0; k < entries; ++k) {
			std::string m = "<span foreground='#808080'>Line " + std::to_string(lh.line + 1) + ":</span> ";
			gssize p = lh.lineStart;
			// skip leading whitespace for display
			while (p < shownEnd && (text[p] == ' ' || text[p] == '\t')) ++p;
			for (size_t j = 0; j < lh.ms.size(); ++j) {
				if (!app.set.oneEntryPerLine && j != k) continue;
				const auto& ms = lh.ms[j];
				gssize a = std::max(ms.first, p), b = std::min(ms.second, shownEnd);
				if (a > shownEnd) break;
				if (a > p) m += esc(std::string(text + p, a - p));
				if (b > a) m += "<span background='#FFFF80' foreground='#C00000'><b>" + esc(std::string(text + a, b - a)) + "</b></span>";
				p = std::max(p, b);
			}
			if (shownEnd > p) m += esc(std::string(text + p, shownEnd - p));
			const auto& first = lh.ms[app.set.oneEntryPerLine ? 0 : k];
			GtkTreeIter lit;
			gtk_tree_store_append(app.resultsStore, &lit, &fit);
			gtk_tree_store_set(app.resultsStore, &lit, RC_TEXT, m.c_str(), RC_KEY, key.c_str(), RC_LINE, lh.line,
			                   RC_COL, (gint64)(first.first - lh.lineStart), RC_LEN, (int)(first.second - first.first),
			                   RC_PLAIN, std::string(text + lh.lineStart, le - lh.lineStart).c_str(), -1);
		}
	}
}

static void results_show()
{
	gtk_widget_show(app.resultsBox);
	int h = gtk_widget_get_allocated_height(app.paned);
	int pos = gtk_paned_get_position(GTK_PANED(app.paned));
	if (h > 0 && (pos <= 0 || pos > h - 80)) gtk_paned_set_position(GTK_PANED(app.paned), h * 2 / 3);
	auto it = app.checks.find("results");
	if (it != app.checks.end()) {
		app.syncing = true;
		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), TRUE);
		app.syncing = false;
	}
}

void results_toggle()
{
	if (gtk_widget_get_visible(app.resultsBox)) gtk_widget_hide(app.resultsBox);
	else results_show();
}

static GtkTreeIter begin_results(const std::string& title)
{
	gtk_tree_view_collapse_all(GTK_TREE_VIEW(app.resultsView));
	GtkTreeIter it;
	gtk_tree_store_prepend(app.resultsStore, &it, nullptr);
	gtk_tree_store_set(app.resultsStore, &it, RC_TEXT, ("<b>" + esc(title) + "</b>").c_str(), RC_KEY, "", RC_LINE, -1, RC_COL, (gint64)0, RC_LEN, 0, -1);
	return it;
}

static void end_results(GtkTreeIter* it, const std::string& title)
{
	gtk_tree_store_set(app.resultsStore, it, RC_TEXT, ("<b>" + esc(title) + "</b>").c_str(), -1);
	GtkTreePath* path = gtk_tree_model_get_path(GTK_TREE_MODEL(app.resultsStore), it);
	gtk_tree_view_expand_row(GTK_TREE_VIEW(app.resultsView), path, TRUE);
	gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(app.resultsView), path, nullptr, FALSE, 0, 0);
	gtk_tree_path_free(path);
	results_show();
}

static std::string doc_key(Doc* d) { return d->path.empty() ? "untitled:" + std::to_string(d->newNum) : d->path; }

static void on_find_all_docs(bool allDocs)
{
	SearchOpts o = read_opts();
	remember(o, false);
	if (o.pattern.empty()) return;
	std::vector<Doc*> docs = allDocs ? all_docs() : std::vector<Doc*>{current_doc()};
	GtkTreeIter top = begin_results("Search \"" + o.pattern + "\"");
	int total = 0, files = 0;
	for (Doc* d : docs) {
		Prepared p;
		if (!prepare(p, d, o)) { gtk_tree_store_remove(app.resultsStore, &top); return; }
		int hits = 0;
		gssize from = 0, to = p.t.len;
		if (!allDocs && chk(F.chkInSel) && !SS(d->sci, SCI_GETSELECTIONEMPTY)) { from = SS(d->sci, SCI_GETSELECTIONSTART); to = SS(d->sci, SCI_GETSELECTIONEND); }
		auto lines = search_buffer(p.re, p.t.text, to, hits, from);
		if (!hits) continue;
		total += hits;
		++files;
		add_file_results(&top, doc_key(d), d->path.empty() ? doc_title(d) : d->path, p.t.text, p.t.len, lines, hits);
	}
	end_results(&top, "Search \"" + o.pattern + "\" (" + std::to_string(total) + " hits in " + std::to_string(files) + " file" + (files == 1 ? "" : "s") + ")");
	set_status(std::to_string(total) + " hits.", total ? "blue" : "red");
	if (!app.set.findStayOpen) gtk_widget_hide(F.win);
}

static bool fif_match(const std::string& name, const std::vector<GPatternSpec*>& inc, const std::vector<GPatternSpec*>& exc)
{
	for (auto* p : exc)
		if (g_pattern_spec_match_string(p, name.c_str())) return false;
	if (inc.empty()) return true;
	for (auto* p : inc)
		if (g_pattern_spec_match_string(p, name.c_str())) return true;
	return false;
}

static void on_find_in_files()
{
	if (F.busy) { F.cancel = true; return; }
	SearchOpts o = read_opts();
	remember(o, false);
	std::string dir = combo_text(F.dirCombo);
	std::string filters = gtk_entry_get_text(GTK_ENTRY(F.filtEntry));
	if (o.pattern.empty()) return;
	if (dir.empty() || !g_file_test(dir.c_str(), G_FILE_TEST_IS_DIR)) { set_status("Find in Files: the directory is invalid", "red"); return; }
	push_history(app.set.dirHist, dir);
	fill_combo(F.dirCombo, app.set.dirHist);
	app.set.fifFilters = filters;

	std::string err;
	GRegex* reU = compile(o, false, &err);
	GRegex* reR = compile(o, true, nullptr);
	if (!reU) { set_status("Find: Invalid regular expression: " + err, "red"); if (reR) g_regex_unref(reR); return; }

	std::vector<GPatternSpec*> inc, exc;
	gchar** toks = g_strsplit_set(filters.c_str(), " ;,", -1);
	for (gchar** t = toks; *t; ++t) {
		if (!**t || !strcmp(*t, "*.*") || !strcmp(*t, "*")) continue;
		if (**t == '!') exc.push_back(g_pattern_spec_new(*t + 1));
		else inc.push_back(g_pattern_spec_new(*t));
	}
	g_strfreev(toks);
	bool sub = chk(F.chkSub), hidden = chk(F.chkHidden);

	F.busy = true;
	F.cancel = false;
	gtk_button_set_label(GTK_BUTTON(F.bFindAll), "Stop");
	GtkTreeIter top = begin_results("Search \"" + o.pattern + "\" in " + dir);
	int total = 0, files = 0, searched = 0;
	std::vector<std::string> stack{dir};
	while (!stack.empty() && !F.cancel) {
		std::string cur = stack.back();
		stack.pop_back();
		GDir* gd = g_dir_open(cur.c_str(), 0, nullptr);
		if (!gd) continue;
		std::vector<std::string> names;
		while (const char* n = g_dir_read_name(gd)) names.push_back(n);
		g_dir_close(gd);
		std::sort(names.begin(), names.end());
		std::vector<std::string> subdirs;
		for (const auto& n : names) {
			if (F.cancel) break;
			std::string full = cur + "/" + n;
			if (n[0] == '.' && !hidden) continue;
			struct stat st;
			if (lstat(full.c_str(), &st) != 0) continue;
			if (S_ISDIR(st.st_mode)) { if (sub) subdirs.push_back(full); continue; }
			if (!S_ISREG(st.st_mode) || st.st_size > 200 * 1024 * 1024) continue;
			if (!fif_match(n, inc, exc)) continue;
			// Preferences > Searching: an open document is searched as it is in the editor, unless
			// "prefer on-disk file content" is on
			if (!app.set.fifOnDisk) {
				Doc* open = nullptr;
				for (Doc* x : all_docs())
					if (x->path == full) { open = x; break; }
				if (open) {
					++searched;
					DocText t = doc_text(open);
					int hits = 0;
					auto lines = search_buffer(t.raw ? reR : reU, t.text, t.len, hits);
					if (hits) {
						total += hits;
						++files;
						add_file_results(&top, full, full, t.text, t.len, lines, hits);
					}
					continue;
				}
			}
			gchar* buf = nullptr;
			gsize len = 0;
			if (!g_file_get_contents(full.c_str(), &buf, &len, nullptr)) continue;
			++searched;
			bool binary = memchr(buf, 0, std::min<gsize>(len, 8000)) != nullptr &&
			              !(len >= 2 && ((unsigned char)buf[0] == 0xFF || (unsigned char)buf[0] == 0xFE));
			if (!binary) {
				Enc enc;
				std::string text = decode_bytes(buf, len, enc);
				bool valid = g_utf8_validate(text.data(), (gssize)text.size(), nullptr);
				int hits = 0;
				auto lines = search_buffer(valid ? reU : reR, text.data(), (gssize)text.size(), hits);
				if (hits) {
					total += hits;
					++files;
					add_file_results(&top, full, full, text.data(), (gssize)text.size(), lines, hits);
				}
			}
			g_free(buf);
			if (searched % 25 == 0) {
				set_status("Searching: " + full, "gray");
				while (gtk_events_pending()) gtk_main_iteration();
			}
		}
		for (auto it = subdirs.rbegin(); it != subdirs.rend(); ++it) stack.push_back(*it);
	}
	for (auto* p : inc) g_pattern_spec_free(p);
	for (auto* p : exc) g_pattern_spec_free(p);
	g_regex_unref(reU);
	if (reR) g_regex_unref(reR);
	std::string title = "Search \"" + o.pattern + "\" (" + std::to_string(total) + " hits in " + std::to_string(files) + " files of " +
	                    std::to_string(searched) + " searched)" + (F.cancel ? " [stopped]" : "");
	end_results(&top, title);
	set_status(std::to_string(total) + " hits in " + std::to_string(files) + " files.", total ? "blue" : "red");
	bool stopped = F.cancel;
	F.busy = false;
	F.cancel = false;
	if (F.win) gtk_button_set_label(GTK_BUTTON(F.bFindAll), "Find All");
	if (F.win && !stopped && !app.set.findStayOpen) gtk_widget_hide(F.win);
}

static void on_result_activated(GtkTreeView*, GtkTreePath* path, GtkTreeViewColumn*, gpointer)
{
	GtkTreeIter it;
	if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(app.resultsStore), &it, path)) return;
	gchar* key = nullptr;
	int line, len;
	gint64 col;
	gtk_tree_model_get(GTK_TREE_MODEL(app.resultsStore), &it, RC_KEY, &key, RC_LINE, &line, RC_COL, &col, RC_LEN, &len, -1);
	std::string k = key ? key : "";
	g_free(key);
	if (k.empty() || line < 0) return;
	Doc* d = nullptr;
	if (k.compare(0, 9, "untitled:") == 0) {
		int num = atoi(k.c_str() + 9);
		for (Doc* x : all_docs())
			if (x->path.empty() && x->newNum == num) d = x;
	} else {
		d = open_file(k);
	}
	if (!d) return;
	switch_to(d);
	goto_line_col(d, line, col, len);
}

// ---------------------------------------------------------------- results context menu (as Notepad++)
// The rows to act on, in order: the selected ones and everything under a selected search or file
static void collect_rows(GtkTreeModel* m, GtkTreeIter* parent, bool inherited, std::vector<GtkTreeIter>& out)
{
	GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(app.resultsView));
	GtkTreeIter it;
	if (!gtk_tree_model_iter_children(m, &it, parent)) return;
	do {
		bool on = inherited || gtk_tree_selection_iter_is_selected(sel, &it);
		if (on) out.push_back(it);
		collect_rows(m, &it, on, out);
	} while (gtk_tree_model_iter_next(m, &it));
}

static std::vector<GtkTreeIter> selected_rows()
{
	std::vector<GtkTreeIter> v;
	collect_rows(GTK_TREE_MODEL(app.resultsStore), nullptr, false, v);
	return v;
}

static void set_clipboard(const std::string& s)
{
	gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), s.c_str(), (gint)s.size());
}

void results_copy_lines()
{
	GtkTreeModel* m = GTK_TREE_MODEL(app.resultsStore);
	std::string out, lastKey;
	int lastLine = -1;
	for (GtkTreeIter& it : selected_rows()) {
		gchar *key = nullptr, *plain = nullptr;
		int line = -1;
		gtk_tree_model_get(m, &it, RC_KEY, &key, RC_LINE, &line, RC_PLAIN, &plain, -1);
		std::string k = key ? key : "";
		// "one entry per match" lists a line once per match: copy it once
		if (line >= 0 && plain && !(k == lastKey && line == lastLine)) {
			out += plain;
			out += '\n';
			lastKey = k;
			lastLine = line;
		}
		g_free(key);
		g_free(plain);
	}
	if (!out.empty()) set_clipboard(out);
}

// the files of the selected rows; a new document is "untitled:N"
static std::vector<std::string> selected_keys()
{
	std::vector<std::string> keys;
	for (GtkTreeIter& it : selected_rows()) {
		gchar* key = nullptr;
		gtk_tree_model_get(GTK_TREE_MODEL(app.resultsStore), &it, RC_KEY, &key, -1);
		if (key && *key && std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
		g_free(key);
	}
	return keys;
}

static void results_copy_paths()
{
	std::string out;
	for (const auto& k : selected_keys()) {
		std::string name = k;
		if (k.compare(0, 9, "untitled:") == 0) {
			int num = atoi(k.c_str() + 9);
			for (Doc* x : all_docs())
				if (x->path.empty() && x->newNum == num) name = doc_title(x);
		}
		out += name + "\n";
	}
	if (!out.empty()) set_clipboard(out);
}

static void results_open_paths()
{
	for (const auto& k : selected_keys())
		if (k.compare(0, 9, "untitled:") != 0) open_file(k);
}

static void results_menu(GdkEvent* ev)
{
	GtkWidget* m = gtk_menu_new();
	auto add = [m](const char* label, void (*cb)()) {
		GtkWidget* it = gtk_menu_item_new_with_label(label);
		g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer f) { ((void (*)())f)(); }), (gpointer)cb);
		gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
	};
	auto sep = [m] { gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new()); };
	add("Fold All", [] { gtk_tree_view_collapse_all(GTK_TREE_VIEW(app.resultsView)); });
	add("Unfold All", [] { gtk_tree_view_expand_all(GTK_TREE_VIEW(app.resultsView)); });
	sep();
	add("Copy Selected Line(s)", results_copy_lines);
	add("Copy Selected Pathname(s)", results_copy_paths);
	sep();
	add("Select All", [] { gtk_tree_view_expand_all(GTK_TREE_VIEW(app.resultsView)); gtk_tree_selection_select_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(app.resultsView))); });
	add("Clear All", [] { gtk_tree_store_clear(app.resultsStore); });
	sep();
	add("Open Selected Pathname(s)", results_open_paths);
	gtk_widget_show_all(m);
	g_signal_connect(m, "deactivate", G_CALLBACK(+[](GtkMenuShell* w, gpointer) {
		g_idle_add([](gpointer p) -> gboolean { gtk_widget_destroy(GTK_WIDGET(p)); return G_SOURCE_REMOVE; }, w);
	}), nullptr);
	gtk_menu_popup_at_pointer(GTK_MENU(m), ev);
}

static gboolean on_results_button(GtkWidget* tv, GdkEventButton* e, gpointer)
{
	if (e->type != GDK_BUTTON_PRESS || e->button != 3) return FALSE;
	// right-click on a row that isn't selected: it becomes the selection (as in a file manager)
	GtkTreePath* path = nullptr;
	if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(tv), (gint)e->x, (gint)e->y, &path, nullptr, nullptr, nullptr)) {
		GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(tv));
		if (!gtk_tree_selection_path_is_selected(sel, path)) {
			gtk_tree_selection_unselect_all(sel);
			gtk_tree_selection_select_path(sel, path);
		}
		gtk_tree_path_free(path);
	}
	results_menu((GdkEvent*)e);
	return TRUE;
}

static gboolean on_results_key(GtkWidget*, GdkEventKey* e, gpointer)
{
	if ((e->state & GDK_CONTROL_MASK) && (e->keyval == GDK_KEY_c || e->keyval == GDK_KEY_C || e->keyval == GDK_KEY_Insert)) {
		results_copy_lines();
		return TRUE;
	}
	if (e->keyval == GDK_KEY_Menu) {
		results_menu((GdkEvent*)e);
		return TRUE;
	}
	return FALSE;
}

GtkWidget* results_create()
{
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	GtkWidget* hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	GtkWidget* title = gtk_label_new("Search results");
	gtk_widget_set_margin_start(title, 6);
	gtk_box_pack_start(GTK_BOX(hdr), title, FALSE, FALSE, 0);
	GtkWidget* close = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_MENU);
	gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
	gtk_widget_set_tooltip_text(close, "Close");
	g_signal_connect(close, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
		gtk_widget_hide(app.resultsBox);
		auto it = app.checks.find("results");
		if (it != app.checks.end()) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), FALSE);
	}), nullptr);
	gtk_box_pack_end(GTK_BOX(hdr), close, FALSE, FALSE, 0);
	GtkWidget* clear = gtk_button_new_from_icon_name("edit-clear-all-symbolic", GTK_ICON_SIZE_MENU);
	gtk_button_set_relief(GTK_BUTTON(clear), GTK_RELIEF_NONE);
	gtk_widget_set_tooltip_text(clear, "Clear all results");
	g_signal_connect(clear, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { gtk_tree_store_clear(app.resultsStore); }), nullptr);
	gtk_box_pack_end(GTK_BOX(hdr), clear, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), hdr, FALSE, FALSE, 0);

	app.resultsStore = gtk_tree_store_new(RC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT, G_TYPE_INT64, G_TYPE_INT, G_TYPE_STRING);
	app.resultsView = gtk_tree_view_new_with_model(GTK_TREE_MODEL(app.resultsStore));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(app.resultsView), FALSE);
	gtk_tree_view_set_enable_search(GTK_TREE_VIEW(app.resultsView), FALSE);
	GtkCellRenderer* r = gtk_cell_renderer_text_new();
	g_object_set(r, "family", "Monospace", "ypad", 0, NULL);
	gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(app.resultsView), -1, "Result", r, "markup", RC_TEXT, NULL);
	g_signal_connect(app.resultsView, "row-activated", G_CALLBACK(on_result_activated), nullptr);
	// several results can be selected (Ctrl/Shift+click) and copied together
	gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(app.resultsView)), GTK_SELECTION_MULTIPLE);
	g_signal_connect(app.resultsView, "button-press-event", G_CALLBACK(on_results_button), nullptr);
	g_signal_connect(app.resultsView, "key-press-event", G_CALLBACK(on_results_key), nullptr);
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_container_add(GTK_CONTAINER(sw), app.resultsView);
	gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 0);
	return box;
}

// ---------------------------------------------------------------- dialog
static void set_mode(int mode)
{
	F.mode = mode;
	bool repl = mode == M_REPLACE, fif = mode == M_FIF, mark = mode == M_MARK, find = mode == M_FIND;
	auto vis = [](GtkWidget* w, bool v) { gtk_widget_set_visible(w, v); };
	vis(F.replLabel, repl); vis(F.replCombo, repl);
	vis(F.filtLabel, fif); vis(F.filtEntry, fif); vis(F.dirLabel, fif); vis(F.dirBox, fif);
	vis(F.chkBack, find || repl); vis(F.chkWrap, !fif); vis(F.chkInSel, find || repl || mark);
	vis(F.chkBookmark, mark); vis(F.chkPurge, mark); vis(F.chkSub, fif); vis(F.chkHidden, fif);
	vis(F.bFindNext, find || repl); vis(F.bCount, find); vis(F.bFindAllCur, find); vis(F.bFindAllOpen, find);
	vis(F.bReplace, repl); vis(F.bReplaceAll, repl); vis(F.bReplaceAllOpen, repl);
	vis(F.bFindAll, fif); vis(F.bMarkAll, mark); vis(F.bClearMarks, mark);
	static const char* titles[] = {"Find", "Replace", "Find in Files", "Mark"};
	gtk_window_set_title(GTK_WINDOW(F.win), titles[mode]);
	set_status("", "black");
}

static void default_action()
{
	switch (F.mode) {
	case M_FIND: case M_REPLACE: {
		SearchOpts o = read_opts();
		remember(o, F.mode == M_REPLACE);
		if (Doc* d = current_doc()) do_find(d, o, chk(F.chkBack), chk(F.chkWrap));
		break;
	}
	case M_FIF: on_find_in_files(); break;
	case M_MARK: on_mark_all(); break;
	}
}

static GtkWidget* button(GtkWidget* box, const char* label, void (*cb)())
{
	GtkWidget* b = gtk_button_new_with_mnemonic(label);
	g_signal_connect_swapped(b, "clicked", G_CALLBACK(cb), nullptr);
	gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
	return b;
}

static GtkWidget* check(GtkWidget* box, const char* label, bool on = false)
{
	GtkWidget* c = gtk_check_button_new_with_mnemonic(label);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), on);
	gtk_box_pack_start(GTK_BOX(box), c, FALSE, FALSE, 0);
	return c;
}

static GtkWidget* history_combo(const std::vector<std::string>& h)
{
	GtkWidget* c = gtk_combo_box_text_new_with_entry();
	for (const auto& s : h) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c), s.c_str());
	gtk_widget_set_hexpand(c, TRUE);
	g_signal_connect(gtk_bin_get_child(GTK_BIN(c)), "activate", G_CALLBACK(+[](GtkEntry*, gpointer) { default_action(); }), nullptr);
	return c;
}

static void build_dialog()
{
	F.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_transient_for(GTK_WINDOW(F.win), GTK_WINDOW(app.win));
	gtk_window_set_type_hint(GTK_WINDOW(F.win), GDK_WINDOW_TYPE_HINT_DIALOG);
	gtk_window_set_default_size(GTK_WINDOW(F.win), 640, -1);
	g_signal_connect(F.win, "delete-event", G_CALLBACK(+[](GtkWidget* w, GdkEvent*, gpointer) -> gboolean { F.cancel = true; gtk_widget_hide(w); return TRUE; }), nullptr);
	g_signal_connect(F.win, "key-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventKey* e, gpointer) -> gboolean {
		if (e->keyval == GDK_KEY_Escape) { F.cancel = true; gtk_widget_hide(w); return TRUE; }
		if (e->keyval == GDK_KEY_F3) { find_again((e->state & GDK_SHIFT_MASK) != 0); return TRUE; }
		return FALSE;
	}), nullptr);

	GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(outer), 8);
	gtk_container_add(GTK_CONTAINER(F.win), outer);

	F.tabs = gtk_notebook_new();
	for (const char* t : {"Find", "Replace", "Find in Files", "Mark"})
		gtk_notebook_append_page(GTK_NOTEBOOK(F.tabs), gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), gtk_label_new(t));
	gtk_notebook_set_show_border(GTK_NOTEBOOK(F.tabs), FALSE);
	g_signal_connect(F.tabs, "switch-page", G_CALLBACK(+[](GtkNotebook*, GtkWidget*, guint n, gpointer) { set_mode((int)n); }), nullptr);
	gtk_box_pack_start(GTK_BOX(outer), F.tabs, FALSE, FALSE, 0);

	GtkWidget* body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
	gtk_box_pack_start(GTK_BOX(outer), body, TRUE, TRUE, 0);

	GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_box_pack_start(GTK_BOX(body), left, TRUE, TRUE, 0);
	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	gtk_box_pack_start(GTK_BOX(left), grid, FALSE, FALSE, 0);
	auto lbl = [](const char* t) { GtkWidget* l = gtk_label_new_with_mnemonic(t); gtk_label_set_xalign(GTK_LABEL(l), 1.0); return l; };
	F.findCombo = history_combo(app.set.findHist);
	F.replCombo = history_combo(app.set.replHist);
	F.replLabel = lbl("Rep_lace with :");
	F.filtLabel = lbl("Filte_rs :");
	F.filtEntry = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(F.filtEntry), app.set.fifFilters.c_str());
	gtk_widget_set_tooltip_text(F.filtEntry, "e.g. *.cpp *.h   (prefix with ! to exclude, e.g. !*.o)");
	g_signal_connect(F.filtEntry, "activate", G_CALLBACK(+[](GtkEntry*, gpointer) { default_action(); }), nullptr);
	F.dirLabel = lbl("Dire_ctory :");
	F.dirBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	F.dirCombo = history_combo(app.set.dirHist);
	gtk_box_pack_start(GTK_BOX(F.dirBox), F.dirCombo, TRUE, TRUE, 0);
	GtkWidget* browse = gtk_button_new_with_label("...");
	g_signal_connect(browse, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
		GtkWidget* dlg = gtk_file_chooser_dialog_new("Select a folder", GTK_WINDOW(F.win), GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
		                                             "_Cancel", GTK_RESPONSE_CANCEL, "_Select", GTK_RESPONSE_ACCEPT, NULL);
		std::string cur = combo_text(F.dirCombo);
		if (!cur.empty()) gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), cur.c_str());
		if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
			gchar* f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
			gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(F.dirCombo))), f);
			g_free(f);
		}
		gtk_widget_destroy(dlg);
	}), nullptr);
	gtk_box_pack_start(GTK_BOX(F.dirBox), browse, FALSE, FALSE, 0);

	GtkWidget* findLbl = lbl("_Find what :");
	gtk_label_set_mnemonic_widget(GTK_LABEL(findLbl), gtk_bin_get_child(GTK_BIN(F.findCombo)));
	gtk_label_set_mnemonic_widget(GTK_LABEL(F.replLabel), gtk_bin_get_child(GTK_BIN(F.replCombo)));
	gtk_label_set_mnemonic_widget(GTK_LABEL(F.filtLabel), F.filtEntry);
	gtk_label_set_mnemonic_widget(GTK_LABEL(F.dirLabel), gtk_bin_get_child(GTK_BIN(F.dirCombo)));
	gtk_grid_attach(GTK_GRID(grid), findLbl, 0, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), F.findCombo, 1, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), F.replLabel, 0, 1, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), F.replCombo, 1, 1, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), F.filtLabel, 0, 2, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), F.filtEntry, 1, 2, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), F.dirLabel, 0, 3, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), F.dirBox, 1, 3, 1, 1);

	GtkWidget* opts = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
	gtk_box_pack_start(GTK_BOX(left), opts, FALSE, FALSE, 4);
	GtkWidget* checks = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_box_pack_start(GTK_BOX(opts), checks, FALSE, FALSE, 0);
	F.chkBookmark = check(checks, "Bookmark _line");
	F.chkPurge = check(checks, "_Purge for each search");
	F.chkBack = check(checks, "Backward direction");
	F.chkWhole = check(checks, "Match _whole word only");
	F.chkCase = check(checks, "Match _case");
	F.chkWrap = check(checks, "Wra_p around", true);
	F.chkInSel = check(checks, "In select_ion");
	F.chkSub = check(checks, "In all su_b-folders", true);
	F.chkHidden = check(checks, "In _hidden folders");

	GtkWidget* frame = gtk_frame_new("Search Mode");
	GtkWidget* fb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_set_border_width(GTK_CONTAINER(fb), 6);
	gtk_container_add(GTK_CONTAINER(frame), fb);
	F.rbNormal = gtk_radio_button_new_with_mnemonic(nullptr, "_Normal");
	F.rbExt = gtk_radio_button_new_with_mnemonic_from_widget(GTK_RADIO_BUTTON(F.rbNormal), "E_xtended (\\n, \\r, \\t, \\0, \\x...)");
	F.rbRegex = gtk_radio_button_new_with_mnemonic_from_widget(GTK_RADIO_BUTTON(F.rbNormal), "Re_gular expression");
	F.chkDotNl = gtk_check_button_new_with_label(". matches newline");
	gtk_widget_set_margin_start(F.chkDotNl, 24);
	gtk_widget_set_sensitive(F.chkDotNl, FALSE);
	g_signal_connect(F.rbRegex, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
		gtk_widget_set_sensitive(F.chkDotNl, gtk_toggle_button_get_active(b));
		gtk_widget_set_sensitive(F.chkWhole, !gtk_toggle_button_get_active(b));
	}), nullptr);
	for (GtkWidget* w : {F.rbNormal, F.rbExt, F.rbRegex, F.chkDotNl}) gtk_box_pack_start(GTK_BOX(fb), w, FALSE, FALSE, 0);
	gtk_widget_set_valign(frame, GTK_ALIGN_START);
	gtk_box_pack_start(GTK_BOX(opts), frame, FALSE, FALSE, 0);

	GtkWidget* btns = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
	gtk_box_pack_start(GTK_BOX(body), btns, FALSE, FALSE, 0);
	F.bFindNext = button(btns, "Find _Next", default_action);
	F.bCount = button(btns, "C_ount", on_count);
	F.bFindAllCur = button(btns, "Find All in Current\nDocument", [] { on_find_all_docs(false); });
	F.bFindAllOpen = button(btns, "Find All in All Opened\nDocuments", [] { on_find_all_docs(true); });
	F.bReplace = button(btns, "_Replace", on_replace);
	F.bReplaceAll = button(btns, "Replace _All", [] { on_replace_all(false); });
	F.bReplaceAllOpen = button(btns, "Replace All in All\nOpened Documents", [] { on_replace_all(true); });
	F.bFindAll = button(btns, "Find All", on_find_in_files);
	F.bMarkAll = button(btns, "Mark All", on_mark_all);
	F.bClearMarks = button(btns, "Clear all marks", [] {
		if (Doc* d = current_doc()) clear_marks(d);
		set_status("", "black");
	});
	button(btns, "Close", [] { F.cancel = true; gtk_widget_hide(F.win); });

	F.status = gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(F.status), 0);
	gtk_label_set_ellipsize(GTK_LABEL(F.status), PANGO_ELLIPSIZE_MIDDLE);
	gtk_box_pack_start(GTK_BOX(outer), F.status, FALSE, FALSE, 0);
	gtk_widget_show_all(outer);
}

void find_show(int mode)
{
	if (!F.win) build_dialog();
	Doc* d = current_doc();
	find_apply_prefs();
	if (d) {
		// a selection of at least "Minimum size for auto-checking In selection" ticks In selection
		// (and isn't put in the Find field); a smaller one, or none, unticks it
		gssize selLen = SS(d->sci, SCI_GETSELECTIONEND) - SS(d->sci, SCI_GETSELECTIONSTART);
		bool inSel = app.set.inSelThreshold > 0 && selLen >= app.set.inSelThreshold;
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(F.chkInSel), inSel);
		if (app.set.fillFind && !inSel) {
			std::string s = get_sel_or_word(d, app.set.fillFindWord);
			if (!s.empty() && s.find_first_of("\r\n") == std::string::npos && g_utf8_strlen(s.c_str(), -1) <= app.set.fillFindMax)
				gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(F.findCombo))), s.c_str());
		}
		if (mode == M_FIF && (app.set.fifDirFromDoc || combo_text(F.dirCombo).empty()) && !d->path.empty()) {
			gchar* dir = g_path_get_dirname(d->path.c_str());
			gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(F.dirCombo))), dir);
			g_free(dir);
		}
	}
	gtk_notebook_set_current_page(GTK_NOTEBOOK(F.tabs), mode);
	set_mode(mode);
	gtk_window_present(GTK_WINDOW(F.win));
	GtkWidget* e = gtk_bin_get_child(GTK_BIN(F.findCombo));
	gtk_widget_grab_focus(e);
	gtk_editable_select_region(GTK_EDITABLE(e), 0, -1);
}

void find_in_files_in(const std::string& dir)
{
	find_show(M_FIF);
	gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(F.dirCombo))), dir.c_str());
}

// the Find dialog's options, for Preferences > Highlighting > Smart Highlighting > "Use Find dialog settings"
bool find_dialog_options(bool& matchCase, bool& wholeWord)
{
	if (F.win) {
		matchCase = chk(F.chkCase);
		wholeWord = chk(F.chkWhole) && !chk(F.rbRegex);
	} else if (F.haveLast) {
		matchCase = F.last.matchCase;
		wholeWord = F.last.wholeWord;
	} else {
		matchCase = wholeWord = false;
	}
	return true;
}

// Preferences > Searching > "Use Monospaced font in Find dialog"
void find_apply_prefs()
{
	if (!F.win) return;
	static GtkCssProvider* css = nullptr;
	if (!css) {
		css = gtk_css_provider_new();
		gtk_css_provider_load_from_data(css, "entry.npp-mono { font-family: monospace; }", -1, nullptr);
	}
	for (GtkWidget* c : {F.findCombo, F.replCombo}) {
		GtkStyleContext* sc = gtk_widget_get_style_context(gtk_bin_get_child(GTK_BIN(c)));
		gtk_style_context_add_provider(sc, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		if (app.set.findMonospace) gtk_style_context_add_class(sc, "npp-mono");
		else gtk_style_context_remove_class(sc, "npp-mono");
	}
}

// ---------------------------------------------------------------- go to line
void goto_dialog()
{
	Doc* d = current_doc();
	if (!d) return;
	sptr_t lines = SS(d->sci, SCI_GETLINECOUNT);
	sptr_t cur = SS(d->sci, SCI_LINEFROMPOSITION, SS(d->sci, SCI_GETCURRENTPOS)) + 1;
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Go To...", GTK_WINDOW(app.win), (GtkDialogFlags)(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
	                                             "_Cancel", GTK_RESPONSE_CANCEL, "_Go", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* grid = gtk_grid_new();
	gtk_container_set_border_width(GTK_CONTAINER(grid), 10);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	GtkWidget* rbLine = gtk_radio_button_new_with_mnemonic(nullptr, "_Line");
	GtkWidget* rbOff = gtk_radio_button_new_with_mnemonic_from_widget(GTK_RADIO_BUTTON(rbLine), "_Offset");
	gtk_grid_attach(GTK_GRID(grid), rbLine, 0, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), rbOff, 1, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), gtk_label_new(("You are here : " + std::to_string(cur)).c_str()), 0, 1, 2, 1);
	GtkWidget* spin = gtk_spin_button_new_with_range(1, (double)std::max<sptr_t>(lines, SS(d->sci, SCI_GETLENGTH) + 1), 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), (double)cur);
	gtk_entry_set_activates_default(GTK_ENTRY(spin), TRUE);
	gtk_grid_attach(GTK_GRID(grid), gtk_label_new("You want to go to :"), 0, 2, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), spin, 1, 2, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), gtk_label_new(("You can't go further than : " + std::to_string(lines)).c_str()), 0, 3, 2, 1);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), grid);
	gtk_widget_show_all(dlg);
	gtk_widget_grab_focus(spin);
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		gtk_spin_button_update(GTK_SPIN_BUTTON(spin));
		sptr_t v = (sptr_t)gtk_spin_button_get_value(GTK_SPIN_BUTTON(spin));
		if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(rbOff))) {
			sptr_t pos = std::min(v - 1, SS(d->sci, SCI_GETLENGTH));
			SS(d->sci, SCI_ENSUREVISIBLEENFORCEPOLICY, SS(d->sci, SCI_LINEFROMPOSITION, pos));
			SS(d->sci, SCI_GOTOPOS, pos);
		} else {
			sptr_t l = std::min(v, lines) - 1;
			SS(d->sci, SCI_ENSUREVISIBLEENFORCEPOLICY, l);
			SS(d->sci, SCI_GOTOLINE, l);
		}
	}
	gtk_widget_destroy(dlg);
	gtk_widget_grab_focus(d->sci);
}
