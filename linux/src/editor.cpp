// Scintilla view configuration, styling, notifications and editing commands
#include "app.h"
#include "ILexer.h"
#include "Lexilla.h"
#include <algorithm>
#include <cstring>
#include <random>
#include <set>

sptr_t SS(GtkWidget* sci, unsigned int msg, uptr_t wp, sptr_t lp)
{
	return scintilla_send_message(SCINTILLA(sci), msg, wp, lp);
}

static bool parse_color(const std::string& s, int& out)
{
	if (s.size() != 6) return false;
	char* end = nullptr;
	unsigned long v = strtoul(s.c_str(), &end, 16);
	if (!end || *end) return false;
	out = (int)(((v >> 16) & 0xff) | (v & 0xff00) | ((v & 0xff) << 16));
	return true;
}

static std::string map_font(const std::string& f)
{
	static const char* winMono[] = {"Courier New", "Consolas", "Lucida Console", "Courier", "Fixedsys", "Terminal", "Cascadia Code", "Cascadia Mono"};
	for (const char* m : winMono)
		if (g_ascii_strcasecmp(f.c_str(), m) == 0) return "Monospace";
	return f;
}

// Split a pango font description ("Monospace Bold 11") into family / size
static void font_override(std::string& family, int& size)
{
	family.clear();
	size = 0;
	if (app.set.font.empty()) return;
	PangoFontDescription* fd = pango_font_description_from_string(app.set.font.c_str());
	if (pango_font_description_get_family(fd)) family = pango_font_description_get_family(fd);
	size = pango_font_description_get_size(fd) / PANGO_SCALE;
	pango_font_description_free(fd);
}

static void apply_style(GtkWidget* s, int id, const StyleDef& sd, bool fonts)
{
	int c;
	if (parse_color(sd.fg, c)) SS(s, SCI_STYLESETFORE, id, c);
	if (parse_color(sd.bg, c)) SS(s, SCI_STYLESETBACK, id, c);
	if (fonts && !sd.font.empty()) SS(s, SCI_STYLESETFONT, id, (sptr_t)map_font(sd.font).c_str());
	if (fonts && sd.fontSize > 0) SS(s, SCI_STYLESETSIZE, id, sd.fontSize);
	if (sd.fontStyle >= 0) {
		SS(s, SCI_STYLESETBOLD, id, (sd.fontStyle & 1) != 0);
		SS(s, SCI_STYLESETITALIC, id, (sd.fontStyle & 2) != 0);
		SS(s, SCI_STYLESETUNDERLINE, id, (sd.fontStyle & 4) != 0);
	}
}

static const StyleDef* gstyle(const char* name) { return app.theme.global_style(name); }

static bool gcolor(const char* name, bool fg, int& out)
{
	const StyleDef* s = gstyle(name);
	return s && parse_color(fg ? s->fg : s->bg, out);
}

const LangDef* lang_def(const std::string& name)
{
	for (const auto& l : app.langs)
		if (l.name == name) return &l;
	return nullptr;
}

static bool is_html_family(const std::string& l) { return l == "html" || l == "php" || l == "asp" || l == "jsp"; }

static std::string lexer_for(const std::string& lang)
{
	if (is_html_family(lang)) return "hypertext";
	const LangInfo* li = lang_info(lang);
	return li ? li->lexer : "null";
}

// Theme user keywords (text inside a WordsStyle) are appended to the matching keyword class
static std::string user_kw(const std::string& lang, const std::string& cls)
{
	auto it = app.theme.lexers.find(lang);
	if (it == app.theme.lexers.end()) return "";
	std::string out;
	for (const auto& s : it->second.styles)
		if (s.kwClass == cls && !s.userKw.empty()) out += " " + s.userKw;
	return out;
}

static void set_kw(GtkWidget* s, int idx, const std::string& lang, const char* cls)
{
	const LangDef* ld = lang_def(lang);
	std::string words;
	if (ld) {
		auto it = ld->keywords.find(cls);
		if (it != ld->keywords.end()) words = it->second;
	}
	words += user_kw(lang, cls);
	SS(s, SCI_SETKEYWORDS, idx, (sptr_t)words.c_str());
}

static void set_prop(GtkWidget* s, const char* k, const char* v) { SS(s, SCI_SETPROPERTY, (uptr_t)k, (sptr_t)v); }

static void apply_lexer_styles(GtkWidget* s, const std::string& lexName, bool fonts)
{
	auto it = app.theme.lexers.find(lexName);
	if (it == app.theme.lexers.end()) return;
	for (const auto& sd : it->second.styles)
		if (sd.id >= 0 && sd.id < 256) apply_style(s, sd.id, sd, fonts);
}

// Preferences > Margins/Border/Edge > Fold Margin Style (Notepad++'s marker sets)
static void define_fold_markers(GtkWidget* s, int fore, int back, int active)
{
	static const int nums[7] = {SC_MARKNUM_FOLDEROPEN, SC_MARKNUM_FOLDER, SC_MARKNUM_FOLDERSUB, SC_MARKNUM_FOLDERTAIL,
	                            SC_MARKNUM_FOLDEREND, SC_MARKNUM_FOLDEROPENMID, SC_MARKNUM_FOLDERMIDTAIL};
	static const int marks[4][7] = {
		{SC_MARK_MINUS, SC_MARK_PLUS, SC_MARK_EMPTY, SC_MARK_EMPTY, SC_MARK_EMPTY, SC_MARK_EMPTY, SC_MARK_EMPTY},          // simple
		{SC_MARK_ARROWDOWN, SC_MARK_ARROW, SC_MARK_EMPTY, SC_MARK_EMPTY, SC_MARK_EMPTY, SC_MARK_EMPTY, SC_MARK_EMPTY},     // arrow
		{SC_MARK_CIRCLEMINUS, SC_MARK_CIRCLEPLUS, SC_MARK_VLINE, SC_MARK_LCORNERCURVE, SC_MARK_CIRCLEPLUSCONNECTED,
		 SC_MARK_CIRCLEMINUSCONNECTED, SC_MARK_TCORNERCURVE},                                                              // circle tree
		{SC_MARK_BOXMINUS, SC_MARK_BOXPLUS, SC_MARK_VLINE, SC_MARK_LCORNER, SC_MARK_BOXPLUSCONNECTED,
		 SC_MARK_BOXMINUSCONNECTED, SC_MARK_TCORNER},                                                                      // box tree
	};
	int st = std::clamp(app.set.foldStyle, 0, 3);
	for (int i = 0; i < 7; ++i) {
		SS(s, SCI_MARKERDEFINE, nums[i], marks[st][i]);
		SS(s, SCI_MARKERSETFORE, nums[i], fore);
		SS(s, SCI_MARKERSETBACK, nums[i], back);
		SS(s, SCI_MARKERSETBACKSELECTED, nums[i], active);
	}
}

static void apply_theme(Doc* d)
{
	GtkWidget* s = d->sci;
	std::string ofam;
	int osize;
	font_override(ofam, osize);
	bool fonts = ofam.empty();

	SS(s, SCI_STYLERESETDEFAULT);
	SS(s, SCI_STYLESETFONT, STYLE_DEFAULT, (sptr_t)"Monospace");
	SS(s, SCI_STYLESETSIZE, STYLE_DEFAULT, 10);
	if (const StyleDef* def = gstyle("Default Style")) apply_style(s, STYLE_DEFAULT, *def, true);
	if (!ofam.empty()) SS(s, SCI_STYLESETFONT, STYLE_DEFAULT, (sptr_t)ofam.c_str());
	if (osize > 0) SS(s, SCI_STYLESETSIZE, STYLE_DEFAULT, osize);
	SS(s, SCI_STYLECLEARALL);

	const std::string& lang = d->lang;
	if (is_html_family(lang)) {
		apply_lexer_styles(s, "html", fonts);
		apply_lexer_styles(s, "javascript", fonts);
		apply_lexer_styles(s, "asp", fonts);
		apply_lexer_styles(s, "php", fonts);
		for (int st : {SCE_HJ_DEFAULT, SCE_HJ_COMMENT, SCE_HJ_COMMENTDOC, SCE_HJ_TEMPLATELITERAL, SCE_HJA_TEMPLATELITERAL})
			SS(s, SCI_STYLESETEOLFILLED, st, 1);
	} else {
		apply_lexer_styles(s, lang, fonts);
	}

	// widget styles that are real Scintilla styles
	for (const auto& g : app.theme.global)
		if (g.id >= STYLE_LINENUMBER && g.id <= STYLE_CALLTIP && g.id != STYLE_DEFAULT) apply_style(s, g.id, g, fonts);

	int c, c2, c3;
	if (gcolor("Current line background colour", false, c)) {
		SS(s, SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, c | 0xff000000);
		SS(s, SCI_SETCARETLINEVISIBLEALWAYS, 1);
	}
	if (gcolor("Selected text colour", false, c)) {
		SS(s, SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_BACK, c | 0xff000000);
		SS(s, SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_INACTIVE_BACK, c | 0xb0000000);
	}
	if (gcolor("Multi-selected text color", false, c)) SS(s, SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_ADDITIONAL_BACK, c | 0xff000000);
	if (gcolor("Caret colour", true, c)) SS(s, SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, c | 0xff000000);
	if (gcolor("Multi-edit carets color", true, c)) SS(s, SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_ADDITIONAL, c | 0xff000000);
	if (gcolor("Edge colour", true, c)) SS(s, SCI_SETEDGECOLOUR, c);
	if (gcolor("White space symbol", true, c)) SS(s, SCI_SETELEMENTCOLOUR, SC_ELEMENT_WHITE_SPACE, c | 0xff000000);
	if (gcolor("Fold margin", false, c) && gcolor("Fold margin", true, c2)) {
		SS(s, SCI_SETFOLDMARGINCOLOUR, 1, c);
		SS(s, SCI_SETFOLDMARGINHICOLOUR, 1, c2);
	}
	if (!gcolor("Fold", true, c)) c = 0x808080;
	if (!gcolor("Fold", false, c2)) c2 = 0xF3F3F3;
	if (!gcolor("Fold active", true, c3)) c3 = 0x0000FF;
	define_fold_markers(s, c2, c, c3);
	if (gcolor("Bookmark margin", false, c)) SS(s, SCI_SETMARGINBACKN, 1, c);
	if (gcolor("Change History margin", false, c)) SS(s, SCI_SETMARGINBACKN, 2, c);
	struct { const char* n; int mark; } hist[] = {
		{"Change History revert origin", SC_MARKNUM_HISTORY_REVERTED_TO_ORIGIN},
		{"Change History saved", SC_MARKNUM_HISTORY_SAVED},
		{"Change History modified", SC_MARKNUM_HISTORY_MODIFIED},
		{"Change History revert modified", SC_MARKNUM_HISTORY_REVERTED_TO_MODIFIED},
	};
	for (auto& h : hist) {
		if (gcolor(h.n, true, c)) SS(s, SCI_MARKERSETFORE, h.mark, c);
		if (gcolor(h.n, false, c)) SS(s, SCI_MARKERSETBACK, h.mark, c);
	}
	if (gcolor("Smart Highlighting", false, c)) SS(s, SCI_INDICSETFORE, INDIC_SMART, c);
	if (gcolor("Find Mark Style", false, c)) SS(s, SCI_INDICSETFORE, INDIC_FOUND, c);
	// Style All Occurrences of Token, matching tags, URLs (with Notepad++'s default colours)
	static const char* markDefaults[5] = {"00FFFF", "FF8000", "FFFF00", "8000FF", "008000"};
	for (int i = 0; i < 5; ++i) {
		std::string n = "Mark Style " + std::to_string(i + 1);
		if (!gcolor(n.c_str(), false, c)) parse_color(markDefaults[i], c);
		SS(s, SCI_INDICSETFORE, INDIC_STYLE1 - i, c);
	}
	if (!gcolor("Tags match highlighting", false, c)) parse_color("8000FF", c);
	SS(s, SCI_INDICSETFORE, INDIC_TAGMATCH, c);
	if (!gcolor("Tags attribute", false, c)) parse_color("FFFF00", c);
	SS(s, SCI_INDICSETFORE, INDIC_TAGATTR, c);
	if (!gcolor("URL hovered", true, c)) parse_color("0000FF", c);
	g_object_set_data(G_OBJECT(s), "npp-url-colour", GINT_TO_POINTER(c + 1));
	SS(s, SCI_INDICSETHOVERFORE, INDIC_URL, c);
	apply_margins(d);   // the edge colour, line number width
}

// a User Defined Language: Lexilla's "user" lexer, set up as Notepad++'s ScintillaEditView::setUserLexer
static void apply_udl(Doc* d, const UdlDef& u)
{
	GtkWidget* s = d->sci;
	SS(s, SCI_SETILEXER, 0, (sptr_t)CreateLexer("user"));
	apply_theme(d);
	std::string ofam;
	int osize;
	font_override(ofam, osize);
	set_prop(s, "fold", "1");
	set_prop(s, "userDefine.isCaseIgnored", u.caseIgnored ? "1" : "0");
	set_prop(s, "userDefine.allowFoldOfComments", u.allowFoldOfComments ? "1" : "0");
	set_prop(s, "userDefine.foldCompact", u.foldCompact ? "1" : "0");
	for (int i = 0; i < 8; ++i) set_prop(s, ("userDefine.prefixKeywords" + std::to_string(i + 1)).c_str(), u.prefix[i] ? "1" : "0");
	static const std::map<int, const char*> propLists = {
		{SCE_USER_KWLIST_COMMENTS, "userDefine.comments"}, {SCE_USER_KWLIST_DELIMITERS, "userDefine.delimiters"},
		{SCE_USER_KWLIST_OPERATORS1, "userDefine.operators1"}, {SCE_USER_KWLIST_NUMBER_PREFIX1, "userDefine.numberPrefix1"},
		{SCE_USER_KWLIST_NUMBER_PREFIX2, "userDefine.numberPrefix2"}, {SCE_USER_KWLIST_NUMBER_EXTRAS1, "userDefine.numberExtras1"},
		{SCE_USER_KWLIST_NUMBER_EXTRAS2, "userDefine.numberExtras2"}, {SCE_USER_KWLIST_NUMBER_SUFFIX1, "userDefine.numberSuffix1"},
		{SCE_USER_KWLIST_NUMBER_SUFFIX2, "userDefine.numberSuffix2"}, {SCE_USER_KWLIST_NUMBER_RANGE, "userDefine.numberRange"},
		{SCE_USER_KWLIST_FOLDERS_IN_CODE1_OPEN, "userDefine.foldersInCode1Open"},
		{SCE_USER_KWLIST_FOLDERS_IN_CODE1_MIDDLE, "userDefine.foldersInCode1Middle"},
		{SCE_USER_KWLIST_FOLDERS_IN_CODE1_CLOSE, "userDefine.foldersInCode1Close"},
	};
	int setKeywords = 0;
	for (int i = 0; i < SCE_USER_KWLIST_TOTAL; ++i) {
		const std::string& k = u.kw[i];
		auto pl = propLists.find(i);
		if (pl != propLists.end()) { set_prop(s, pl->second, k.c_str()); continue; }
		// the other lists: quoted words keep their inner spaces as \v ("...") or \b ('...')
		std::string t;
		bool dq = false, sq = false, nonWS = false;
		size_t len = k.size();
		for (size_t j = 0; j < len; ++j) {
			char c = k[j];
			char next = j + 1 < len ? k[j + 1] : 0;
			if (!sq && c == '"') { dq = !dq; continue; }
			if (!dq && c == '\'') { sq = !sq; continue; }
			if (c == '\\' && (next == '"' || next == '\'' || next == '\\')) { t += k[++j]; continue; }
			if (dq || sq) {
				if ((unsigned char)c > ' ') { t += c; nonWS = true; }
				else if (nonWS && j > 0 && k[j - 1] != '"' && next != '"' && (unsigned char)next > ' ') t += dq ? '\v' : '\b';
			} else t += c;
		}
		SS(s, SCI_SETKEYWORDS, setKeywords++, (sptr_t)t.c_str());
	}
	set_prop(s, "userDefine.forcePureLC", std::to_string(u.forcePureLC).c_str());
	set_prop(s, "userDefine.decimalSeparator", std::to_string(u.decimalSeparator).c_str());
	set_prop(s, "userDefine.udlName", std::to_string(u.uid).c_str());
	set_prop(s, "userDefine.currentBufferID", std::to_string(d->bufId).c_str());
	for (const auto& st : u.styles) {
		char nb[32];
		snprintf(nb, sizeof nb, "userDefine.nesting.%02d", st.def.id);
		set_prop(s, nb, std::to_string(st.nesting).c_str());
		apply_style(s, st.def.id, st.def, ofam.empty());
	}
}

void apply_language(Doc* d, const std::string& lang)
{
	GtkWidget* s = d->sci;
	std::string oldLang = d->lang;
	if (const UdlDef* u = udl_find(lang)) {
		d->lang = lang;
		apply_udl(d, *u);
		set_prop(s, "fold.compact", u->foldCompact ? "1" : "0");
		SS(s, SCI_COLOURISE, 0, -1);
		if (oldLang != d->lang || !g_object_get_data(G_OBJECT(s), "npp-indent")) {
			apply_indent(d);
			g_object_set_data(G_OBJECT(s), "npp-indent", GINT_TO_POINTER(1));
		}
		update_status();
		return;
	}
	d->lang = lang_info(lang) ? lang : "normal";
	std::string lexer = lexer_for(d->lang);
	// Always give Scintilla a real lexer. With none it falls back to container styling (SCN_STYLENEEDED),
	// and with SC_IDLESTYLING_AFTERVISIBLE that kept the idle handler running forever at 100% CPU.
	Scintilla::ILexer5* lx = CreateLexer(lexer.c_str());
	if (!lx) lx = CreateLexer("null");
	SS(s, SCI_SETILEXER, 0, (sptr_t)lx);

	apply_theme(d);

	const std::string& l = d->lang;
	if (is_html_family(l)) {
		set_kw(s, 0, "html", "instre1");
		set_kw(s, 5, "html", "instre2");
		set_kw(s, 1, "javascript", "instre1");
		set_kw(s, 2, "vb", "instre1");
		set_kw(s, 3, "python", "instre1");
		set_kw(s, 4, "php", "instre1");
		set_prop(s, "fold.html", "1");
		set_prop(s, "fold.hypertext.comment", "1");
	} else if (l == "xml") {
		set_kw(s, 5, "xml", "instre1");
		set_prop(s, "lexer.xml.allow.scripts", "0");
		set_prop(s, "fold.html", "1");
	} else if (lexer == "cpp" || lexer == "objc") {
		set_kw(s, 0, l, "instre1");
		set_kw(s, 1, l, "type1");
		if (l != "rc") set_kw(s, 2, "cpp", "type2");
		set_kw(s, 3, l, "instre2");
		set_prop(s, "fold.preprocessor", "1");
		set_prop(s, "fold.cpp.comment.explicit", "0");
		set_prop(s, "lexer.cpp.track.preprocessor", "0");
		set_prop(s, "lexer.cpp.backquoted.strings", (l == "go" || l == "javascript.js" || l == "typescript") ? "1" : "0");
	} else if (lexer != "null") {
		static const char* cls[] = {"instre1", "instre2", "type1", "type2", "type3", "type4", "type5", "type6", "type7"};
		for (int i = 0; i < 9; ++i) set_kw(s, i, l, cls[i]);
		if (l == "python") {
			set_prop(s, "fold.quotes.python", "1");
			set_prop(s, "lexer.python.decorator.attributes", "1");
		}
		if (l == "json" || l == "json5") {
			set_prop(s, "lexer.json.escape.sequence", "1");
			set_prop(s, "lexer.json.allow.comments", "1");
		}
	}
	set_prop(s, "fold", "1");
	set_prop(s, "fold.compact", "0");
	set_prop(s, "fold.comment", "1");
	SS(s, SCI_COLOURISE, 0, -1);
	// Preferences > Indentation (only when the language changes: a theme change re-applies the
	// language and must not undo indentation set by EditorConfig)
	if (oldLang != d->lang || !g_object_get_data(G_OBJECT(s), "npp-indent")) {
		apply_indent(d);
		g_object_set_data(G_OBJECT(s), "npp-indent", GINT_TO_POINTER(1));
	}
	update_status();
}

// Dark editor themes get the dark variant of the GTK theme for menus, toolbar and dialogs
// (the same mechanism as GTK_THEME=<name>:dark); light ones leave the desktop theme alone.
static bool g_dark = false;
static GtkCssProvider* g_darkCss = nullptr;

bool theme_is_dark() { return g_dark; }

static void apply_dark_chrome()
{
	GdkScreen* scr = gdk_screen_get_default();
	if (!scr) return;
	if (g_darkCss) {
		gtk_style_context_remove_provider_for_screen(scr, GTK_STYLE_PROVIDER(g_darkCss));
		g_darkCss = nullptr;   // owned by GTK's named-theme cache
	}
	if (!g_dark) return;
	gchar* tn = nullptr;
	g_object_get(gtk_settings_get_default(), "gtk-theme-name", &tn, NULL);
	std::string name = tn && *tn ? tn : "Adwaita";
	g_free(tn);
	// find where the theme lives: its own dark variant, a "<name>-dark" theme, or Adwaita's dark variant
	auto theme_file = [](const std::string& theme, const char* file) {
		std::vector<std::string> dirs = {std::string(g_get_user_data_dir()) + "/themes", std::string(g_get_home_dir()) + "/.themes"};
		for (const gchar* const* d = g_get_system_data_dirs(); *d; ++d) dirs.push_back(std::string(*d) + "/themes");
		for (const auto& d : dirs)
			if (g_file_test((d + "/" + theme + "/gtk-3.0/" + file).c_str(), G_FILE_TEST_EXISTS)) return true;
		return false;
	};
	if (name == "Adwaita" || theme_file(name, "gtk-dark.css")) g_darkCss = gtk_css_provider_get_named(name.c_str(), "dark");
	else if (theme_file(name + "-dark", "gtk.css")) g_darkCss = gtk_css_provider_get_named((name + "-dark").c_str(), nullptr);
	else g_darkCss = gtk_css_provider_get_named("Adwaita", "dark");
	if (g_getenv("NPP_DEBUG")) g_printerr("dark chrome: theme=%s provider=%p\n", name.c_str(), (void*)g_darkCss);
	if (g_darkCss) gtk_style_context_add_provider_for_screen(scr, GTK_STYLE_PROVIDER(g_darkCss), GTK_STYLE_PROVIDER_PRIORITY_SETTINGS + 1);
}

void apply_theme_all()
{
	int c = 0xFFFFFF;
	if (const StyleDef* def = gstyle("Default Style")) parse_color(def->bg, c);
	double lum = 0.299 * (c & 0xff) + 0.587 * ((c >> 8) & 0xff) + 0.114 * ((c >> 16) & 0xff);
	g_dark = lum < 110;
	apply_dark_chrome();
	refresh_toolbar_icons();
	for (Doc* d : all_docs()) apply_language(d, d->lang);
	plugins_notify(PEv::StylesUpdated, nullptr);
}

int tab_width_for(const std::string& lang)
{
	auto it = app.set.langIndent.find(lang);
	return it != app.set.langIndent.end() ? it->second.tabWidth : app.set.tabWidth;
}

bool use_spaces_for(const std::string& lang)
{
	auto it = app.set.langIndent.find(lang);
	return it != app.set.langIndent.end() ? it->second.useSpaces : app.set.useSpaces;
}

void apply_indent(Doc* d)
{
	SS(d->sci, SCI_SETTABWIDTH, tab_width_for(d->lang));
	SS(d->sci, SCI_SETINDENT, 0);
	SS(d->sci, SCI_SETUSETABS, !use_spaces_for(d->lang));
}

void apply_view(Doc* d)
{
	GtkWidget* s = d->sci;
	const Settings& st = app.set;
	SS(s, SCI_SETWRAPMODE, st.wordWrap ? SC_WRAP_WORD : SC_WRAP_NONE);
	SS(s, SCI_SETVIEWWS, st.showWs ? SCWS_VISIBLEALWAYS : SCWS_INVISIBLE);
	SS(s, SCI_SETVIEWEOL, st.showEol);
	SS(s, SCI_SETINDENTATIONGUIDES, st.indentGuides ? SC_IV_LOOKBOTH : SC_IV_NONE);
	apply_indent(d);
	apply_margins(d);
}

// Distraction Free mode: the text in the middle, padding of 1/n of the width on each side
static void distraction_padding(Doc* d)
{
	int w = gtk_widget_get_allocated_width(d->sci);
	int pad = app.distractionFree && w > 1 ? w / std::clamp(app.set.dfDivPart, 3, 9) : -1;
	if (pad < 0) {
		SS(d->sci, SCI_SETMARGINLEFT, 0, app.set.padLeft);
		SS(d->sci, SCI_SETMARGINRIGHT, 0, app.set.padRight);
	} else if (SS(d->sci, SCI_GETMARGINLEFT) != pad || SS(d->sci, SCI_GETMARGINRIGHT) != pad) {
		SS(d->sci, SCI_SETMARGINLEFT, 0, pad);
		SS(d->sci, SCI_SETMARGINRIGHT, 0, pad);
	}
}

// Preferences > Margins/Border/Edge
void apply_margins(Doc* d)
{
	GtkWidget* s = d->sci;
	const Settings& st = app.set;
	bool df = app.distractionFree;
	update_number_margin(d, true);
	SS(s, SCI_SETMARGINWIDTHN, 1, st.bookmarkMargin && !df ? 16 : 0);
	SS(s, SCI_SETMARGINWIDTHN, 2, st.chMargin && !df ? 9 : 0);
	if (SS(s, SCI_GETCHANGEHISTORY) & SC_CHANGE_HISTORY_ENABLED) apply_change_history(d);
	SS(s, SCI_SETMARGINWIDTHN, 3, st.foldStyle == 4 || df ? 0 : 14);
	distraction_padding(d);
	// vertical edges: one column (a line, or the background past it) or several lines
	std::vector<int> cols;
	gchar** v = g_strsplit_set(st.edgeColumns.c_str(), " \t,;\r\n", -1);
	for (gchar** p = v; *p; ++p)
		if (**p) { int c = atoi(*p); if (c > 0 && c <= 99999) cols.push_back(c); }
	g_strfreev(v);
	std::sort(cols.begin(), cols.end());
	cols.erase(std::unique(cols.begin(), cols.end()), cols.end());
	SS(s, SCI_MULTIEDGECLEARALL);
	if (cols.empty()) {
		SS(s, SCI_SETEDGEMODE, EDGE_NONE);
	} else if (cols.size() == 1) {
		SS(s, SCI_SETEDGEMODE, st.edgeBackground ? EDGE_BACKGROUND : EDGE_LINE);
		SS(s, SCI_SETEDGECOLUMN, cols[0]);
	} else {
		SS(s, SCI_SETEDGEMODE, EDGE_MULTILINE);
		sptr_t colour = SS(s, SCI_GETEDGECOLOUR);
		for (int c : cols) SS(s, SCI_MULTIEDGEADDLINE, c, colour);
	}
	// the border around the editor (its frame is the tab control's, see apply_border_edge)
	int bw = df ? 0 : std::clamp(st.borderWidth, 0, 30);
	gtk_widget_set_margin_start(s, bw);
	gtk_widget_set_margin_end(s, bw);
	gtk_widget_set_margin_top(s, bw);
	gtk_widget_set_margin_bottom(s, bw);
}

// change history in the margin (markers) and/or the text (indicators); turning it on again only
// applies from the next file load (Scintilla keeps no history while it is off)
void apply_change_history(Doc* d, bool)
{
	const Settings& st = app.set;
	int f = SC_CHANGE_HISTORY_DISABLED;
	if (st.chMargin || st.chText)
		f = SC_CHANGE_HISTORY_ENABLED | (st.chMargin ? SC_CHANGE_HISTORY_MARKERS : 0) | (st.chText ? SC_CHANGE_HISTORY_INDICATORS : 0);
	// Distraction Free hides the margin: markers outside a shown margin would colour whole lines
	if (app.distractionFree) f &= ~SC_CHANGE_HISTORY_MARKERS;
	SS(d->sci, SCI_SETCHANGEHISTORY, f);
}

// as Notepad++: a dynamic width follows the last line on screen (at least 3 digits); a constant
// width follows the document's line count (at least 4 digits)
void update_number_margin(Doc* d, bool force)
{
	GtkWidget* s = d->sci;
	if (!app.set.lineNumbers) {
		if (force || d->numWidth) SS(s, SCI_SETMARGINWIDTHN, 0, 0);
		d->numWidth = 0;
		return;
	}
	sptr_t lines;
	int minDigits;
	if (app.set.lineNumDynamic) {
		sptr_t onScreen = SS(s, SCI_LINESONSCREEN);
		lines = SS(s, SCI_DOCLINEFROMVISIBLE, SS(s, SCI_GETFIRSTVISIBLELINE) + onScreen + 1);
		minDigits = 3;
	} else {
		lines = SS(s, SCI_GETLINECOUNT);
		minDigits = 4;
	}
	int digits = 1;
	while (lines >= 10) { lines /= 10; ++digits; }
	digits = std::max(digits, minDigits);
	if (!force && digits == d->numWidth) return;
	d->numWidth = digits;
	SS(s, SCI_SETMARGINWIDTHN, 0, 8 + digits * SS(s, SCI_TEXTWIDTH, STYLE_LINENUMBER, (sptr_t)"8"));
}

// ---------------------------------------------------------------- language detection
std::string detect_language(const std::string& path, const char* text, gsize len)
{
	gchar* base = g_path_get_basename(path.c_str());
	std::string name = base;
	g_free(base);
	std::string lname = name;
	for (auto& ch : lname) ch = (char)g_ascii_tolower(ch);

	if (lname == "makefile" || lname == "gnumakefile") return "makefile";
	if (lname == "cmakelists.txt") return "cmake";
	static const char* shells[] = {".bashrc", ".bash_profile", ".bash_aliases", ".profile", ".zshrc", ".bash_logout", "pkgbuild"};
	for (const char* sh : shells)
		if (lname == sh) return "bash";
	// a User Defined Language's extensions come before the built-in languages' (as Notepad++)
	std::string udl = udl_for_file(name);
	if (!udl.empty()) return udl;

	size_t dot = lname.rfind('.');
	if (dot != std::string::npos && dot + 1 < lname.size()) {
		std::string ext = lname.substr(dot + 1);
		for (const auto& l : app.langs) {
			if (!lang_info(l.name)) continue;
			gchar** exts = g_strsplit(l.ext.c_str(), " ", -1);
			bool hit = false;
			for (gchar** e = exts; *e && !hit; ++e)
				if (**e && g_ascii_strcasecmp(*e, ext.c_str()) == 0) hit = true;
			g_strfreev(exts);
			if (hit) return l.name;
		}
	}
	// content sniffing
	std::string first(text, std::min<gsize>(len, 200));
	if (first.compare(0, 2, "#!") == 0) {
		std::string line = first.substr(0, first.find('\n'));
		struct { const char* k; const char* l; } sb[] = {{"python", "python"}, {"perl", "perl"}, {"ruby", "ruby"}, {"node", "javascript.js"},
		                                               {"lua", "lua"}, {"php", "php"}, {"tclsh", "tcl"}, {"pwsh", "powershell"},
		                                               {"make", "makefile"}, {"sh", "bash"}};
		for (auto& x : sb)
			if (line.find(x.k) != std::string::npos) return x.l;
	}
	if (first.compare(0, 5, "<?xml") == 0) return "xml";
	std::string low = first;
	for (auto& ch : low) ch = (char)g_ascii_tolower(ch);
	if (low.find("<!doctype html") != std::string::npos || low.compare(0, 5, "<html") == 0) return "html";
	if (first.compare(0, 5, "<?php") == 0) return "php";
	return "normal";
}

// ---------------------------------------------------------------- notifications
static bool is_word_char(int c) { return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80; }

void clear_smart_highlight(Doc* d)
{
	SS(d->sci, SCI_SETINDICATORCURRENT, INDIC_SMART);
	SS(d->sci, SCI_INDICATORCLEARRANGE, 0, SS(d->sci, SCI_GETLENGTH));
}

// Preferences > Performance: what a large file still does
bool doc_allows(Doc* d, int what)
{
	if (!d || !d->large) return true;
	const Settings& st = app.set;
	switch (what) {
	case 0: return st.largeAutoc;
	case 1: return st.largeSmart;
	case 2: return st.largeBrace;
	case 3: return st.largeLink;
	}
	return true;
}

static std::string text_range(GtkWidget* s, sptr_t a, sptr_t b)
{
	std::string r;
	if (b <= a) return r;
	r.resize(b - a + 1);
	Sci_TextRangeFull tr{{a, b}, r.data()};
	SS(s, SCI_GETTEXTRANGEFULL, 0, (sptr_t)&tr);
	r.resize(b - a);
	return r;
}

// mark every occurrence of text in a document with an indicator (the visible part only of a big one)
static int mark_occurrences(GtkWidget* s, int indic, const std::string& text, bool matchCase, bool wholeWord, sptr_t skip)
{
	sptr_t len = SS(s, SCI_GETLENGTH);
	sptr_t from = 0, to = len;
	if (len > 2000000) {
		sptr_t firstVis = SS(s, SCI_GETFIRSTVISIBLELINE);
		from = SS(s, SCI_POSITIONFROMLINE, SS(s, SCI_DOCLINEFROMVISIBLE, firstVis));
		to = SS(s, SCI_GETLINEENDPOSITION, SS(s, SCI_DOCLINEFROMVISIBLE, firstVis + SS(s, SCI_LINESONSCREEN) + 1));
	}
	sptr_t ts = SS(s, SCI_GETTARGETSTART), te = SS(s, SCI_GETTARGETEND);
	sptr_t flags = SS(s, SCI_GETSEARCHFLAGS);
	SS(s, SCI_SETINDICATORCURRENT, indic);
	SS(s, SCI_SETSEARCHFLAGS, (matchCase ? SCFIND_MATCHCASE : 0) | (wholeWord ? SCFIND_WHOLEWORD : 0));
	int n = 0;
	while (from < to) {
		SS(s, SCI_SETTARGETRANGE, from, to);
		sptr_t f = SS(s, SCI_SEARCHINTARGET, text.size(), (sptr_t)text.c_str());
		if (f < 0) break;
		sptr_t e = SS(s, SCI_GETTARGETEND);
		if (f != skip && e > f) { SS(s, SCI_INDICATORFILLRANGE, f, e - f); ++n; }
		from = e > f ? e : f + 1;
	}
	SS(s, SCI_SETTARGETRANGE, ts, te);
	SS(s, SCI_SETSEARCHFLAGS, flags);
	return n;
}

// the selection as Notepad++'s SmartHighlighter takes it: one line; with "whole word only" it
// must be exactly a word. Empty when there is nothing to highlight.
static std::string smart_word(GtkWidget* s, bool wordOnly)
{
	if (SS(s, SCI_GETSELECTIONS) != 1 || SS(s, SCI_GETSELECTIONEMPTY)) return {};
	sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
	if (SS(s, SCI_LINEFROMPOSITION, a) != SS(s, SCI_LINEFROMPOSITION, b)) return {};
	if (wordOnly && (SS(s, SCI_WORDSTARTPOSITION, a, 1) != a || SS(s, SCI_WORDENDPOSITION, a, 1) != b)) return {};
	std::string w = text_range(s, a, b);
	if (w.find_first_not_of(" \t") == std::string::npos) return {};
	return w;
}

static void smart_highlight(Doc* d)
{
	GtkWidget* s = d->sci;
	clear_smart_highlight(d);
	int ov = 1 - doc_view(d);
	Doc* other = view_current(ov);
	bool otherShown = other && other != d && gtk_widget_get_visible(view_notebook(ov));
	if (otherShown) clear_smart_highlight(other);
	if (!app.set.smartHighlight || !doc_allows(d, 1)) return;
	bool matchCase = app.set.smartCase, wordOnly = app.set.smartWord;
	if (app.set.smartUseFind) find_dialog_options(matchCase, wordOnly);
	std::string w = smart_word(s, wordOnly);
	if (w.empty()) return;
	mark_occurrences(s, INDIC_SMART, w, matchCase, wordOnly, SS(s, SCI_GETSELECTIONSTART));
	if (otherShown && app.set.smartOtherView && doc_allows(other, 1)) mark_occurrences(other->sci, INDIC_SMART, w, matchCase, wordOnly, -1);
}

// Search > Style All Occurrences of Token: the selection, or the word at the caret
void style_token(Doc* d, int style)
{
	if (!d || style < 1 || style > 5) return;
	GtkWidget* s = d->sci;
	std::string w;
	bool wordOnly = app.set.markAllWord;
	if (SS(s, SCI_GETSELECTIONEMPTY)) {
		sptr_t p = SS(s, SCI_GETCURRENTPOS);
		w = text_range(s, SS(s, SCI_WORDSTARTPOSITION, p, 1), SS(s, SCI_WORDENDPOSITION, p, 1));
		wordOnly = true;
	} else {
		sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
		w = text_range(s, a, b);
		// "whole word only" applies when the selection is a word
		if (SS(s, SCI_WORDSTARTPOSITION, a, 1) != a || SS(s, SCI_WORDENDPOSITION, a, 1) != b) wordOnly = false;
	}
	if (w.empty()) return;
	int indic = INDIC_STYLE1 - (style - 1);
	sptr_t len = SS(s, SCI_GETLENGTH);
	SS(s, SCI_SETINDICATORCURRENT, indic);
	SS(s, SCI_INDICATORCLEARRANGE, 0, len);
	// the whole document, also when big (it is a one-off command)
	sptr_t ts = SS(s, SCI_GETTARGETSTART), te = SS(s, SCI_GETTARGETEND), flags = SS(s, SCI_GETSEARCHFLAGS);
	SS(s, SCI_SETSEARCHFLAGS, (app.set.markAllCase ? SCFIND_MATCHCASE : 0) | (wordOnly ? SCFIND_WHOLEWORD : 0));
	for (sptr_t from = 0; from < len;) {
		SS(s, SCI_SETTARGETRANGE, from, len);
		sptr_t f = SS(s, SCI_SEARCHINTARGET, w.size(), (sptr_t)w.c_str());
		if (f < 0) break;
		sptr_t e = SS(s, SCI_GETTARGETEND);
		if (e > f) SS(s, SCI_INDICATORFILLRANGE, f, e - f);
		from = e > f ? e : f + 1;
	}
	SS(s, SCI_SETTARGETRANGE, ts, te);
	SS(s, SCI_SETSEARCHFLAGS, flags);
}

void clear_token_style(Doc* d, int style)
{
	if (!d) return;
	for (int i = 1; i <= 5; ++i)
		if (style == 0 || style == i) {
			SS(d->sci, SCI_SETINDICATORCURRENT, INDIC_STYLE1 - (i - 1));
			SS(d->sci, SCI_INDICATORCLEARRANGE, 0, SS(d->sci, SCI_GETLENGTH));
		}
}

static void brace_match(Doc* d)
{
	GtkWidget* s = d->sci;
	sptr_t pos = SS(s, SCI_GETCURRENTPOS);
	auto isb = [](int c) { return c && strchr("()[]{}", c) != nullptr; };
	sptr_t at = -1;
	if (doc_allows(d, 2)) {
		if (pos > 0 && isb((int)SS(s, SCI_GETCHARAT, pos - 1))) at = pos - 1;
		else if (isb((int)SS(s, SCI_GETCHARAT, pos))) at = pos;
	}
	if (at < 0) {
		SS(s, SCI_BRACEHIGHLIGHT, INVALID_POSITION, INVALID_POSITION);
		SS(s, SCI_SETHIGHLIGHTGUIDE, 0);
		return;
	}
	sptr_t m = SS(s, SCI_BRACEMATCH, at, 0);
	if (m < 0) {
		SS(s, SCI_BRACEBADLIGHT, at);
		SS(s, SCI_SETHIGHLIGHTGUIDE, 0);
	} else {
		SS(s, SCI_BRACEHIGHLIGHT, at, m);
		SS(s, SCI_SETHIGHLIGHTGUIDE, std::min(SS(s, SCI_GETCOLUMN, at), SS(s, SCI_GETCOLUMN, m)));
	}
}

// ---------------------------------------------------------------- matching tags
// Notepad++'s XmlMatchedTagsHighlighter (by Dave Brotherstone, GPL), on a Scintilla widget
namespace tagmatch {
struct Found { bool success = false; sptr_t start = 0, end = 0; };
struct Pos { sptr_t openStart = -1, nameEnd = -1, openEnd = -1, closeStart = -1, closeEnd = -1; };

static GtkWidget* S;
static bool matchCase;

static bool is_ws(sptr_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static sptr_t ch(sptr_t p) { return SS(S, SCI_GETCHARAT, p); }
static int style(sptr_t p) { return (int)SS(S, SCI_GETSTYLEAT, p); }
static bool in_string(int st) { return st == SCE_H_DOUBLESTRING || st == SCE_H_SINGLESTRING || st == SCE_H_COMMENT; }

// forwards when start < end, else backwards
static Found find(const char* text, sptr_t start, sptr_t end)
{
	Found r;
	Sci_TextToFindFull ft{};
	ft.lpstrText = text;
	ft.chrg.cpMin = start;
	ft.chrg.cpMax = end;
	if (SS(S, SCI_FINDTEXTFULL, matchCase ? SCFIND_MATCHCASE : 0, (sptr_t)&ft) == -1) return r;
	r.success = true;
	r.start = ft.chrgText.cpMin;
	r.end = ft.chrgText.cpMax;
	return r;
}

static sptr_t find_close_angle(sptr_t a, sptr_t b)
{
	if (a > b) std::swap(a, b);
	for (;;) {
		Found f = find(">", a, b);
		if (!f.success) return -1;
		if (!in_string(style(f.start))) return f.start;
		a = f.end;
	}
}

static Found find_open_tag(const std::string& name, sptr_t start, sptr_t end)
{
	std::string search = "<" + name;
	Found tag, r;
	bool forward = start < end;
	sptr_t from = start;
	do {
		r = find(search.c_str(), from, end);
		if (r.success) {
			sptr_t next = ch(r.end);
			int st = style(r.start);
			if (st != SCE_H_CDATA && !in_string(st)) {
				if (next == '>') { tag.end = r.end; tag.success = true; }
				else if (is_ws(next)) {
					sptr_t ca = find_close_angle(r.end, forward ? end : start);
					if (ca != -1 && ch(ca - 1) != '/') { tag.end = ca; tag.success = true; }
				}
			}
		}
		from = forward ? r.end + 1 : r.start - 1;
	} while (r.success && !tag.success);
	tag.start = r.start;
	return tag;
}

static Found find_close_tag(const std::string& name, sptr_t start, sptr_t end)
{
	std::string search = "</" + name;
	Found tag, r;
	bool forward = start < end, valid;
	sptr_t from = start;
	do {
		valid = false;
		r = find(search.c_str(), from, end);
		if (r.success) {
			sptr_t next = ch(r.end);
			int st = style(r.start);
			from = forward ? r.end + 1 : r.start - 1;
			if (st != SCE_H_CDATA && !in_string(st)) {
				if (next == '>') { valid = true; tag = {true, r.start, r.end}; }
				else if (is_ws(next)) {
					sptr_t w = r.end;
					do { ++w; next = ch(w); } while (is_ws(next));
					if (next == '>') { valid = true; tag = {true, r.start, w}; }
				}
			}
		}
	} while (r.success && !valid);
	return tag;
}

static std::string tag_name(sptr_t& pos, sptr_t docLen)
{
	std::string n;
	sptr_t c = ch(pos);
	while (pos < docLen && !is_ws(c) && c != '/' && c != '>' && c != '"' && c != '\'') {
		n.push_back((char)c);
		c = ch(++pos);
	}
	return n;
}

static bool matched_tags(Pos& t)
{
	sptr_t caret = SS(S, SCI_GETCURRENTPOS), from = caret, docLen = SS(S, SCI_GETLENGTH);
	int st;
	Found open;
	do {   // the "<" before the caret, not inside an attribute value or a comment
		open = find("<", from, 0);
		st = style(open.start);
		from = open.start - 1;
	} while (open.success && in_string(st) && from > 0);
	if (!open.success || st == SCE_H_CDATA) return false;
	Found close;
	from = open.start;
	do {   // no ">" between it and the caret
		close = find(">", from, caret);
		st = style(close.start);
		from = close.end;
	} while (close.success && in_string(st) && from <= caret);
	if (close.success) return false;

	if (ch(open.start + 1) == '/') {   // the caret is in a close tag
		t.closeStart = open.start;
		Found e = find(">", caret, docLen);
		if (e.success) t.closeEnd = e.end;
		sptr_t pos = open.start + 2;
		std::string name = tag_name(pos, docLen);
		if (name.empty()) return false;
		sptr_t endPoint = t.closeStart, openLeft = 1;
		do {
			Found next = find_open_tag(name, endPoint, 0);
			if (!next.success) break;
			--openLeft;
			sptr_t p = next.end, closes = 0;
			bool forward = p < endPoint;
			for (Found between; (between = find_close_tag(name, p, endPoint)).success;) {
				++closes;
				p = forward ? between.end : between.start - 1;
			}
			if (closes == 0 && openLeft == 0) {
				t.openStart = next.start;
				t.openEnd = next.end + 1;
				t.nameEnd = next.start + (sptr_t)name.size() + 1;
				return true;
			}
			openLeft += closes;
			endPoint = next.start;
		} while (openLeft > 0);
		return false;
	}
	// the caret is in an open tag
	sptr_t pos = open.start + 1;
	t.openStart = open.start;
	std::string name = tag_name(pos, docLen);
	if (name.empty()) return false;
	t.nameEnd = open.start + (sptr_t)name.size() + 1;
	sptr_t ca = find_close_angle(pos, docLen);
	if (ca == -1) return false;
	t.openEnd = ca + 1;
	if (ch(ca - 1) == '/') { t.closeStart = t.closeEnd = -1; return true; }   // self-closing
	sptr_t start = t.openEnd, closeLeft = 1;
	do {
		Found next = find_close_tag(name, start, docLen);
		if (!next.success) break;
		--closeLeft;
		sptr_t p = start, opens = 0;
		for (Found between; (between = find_open_tag(name, p, next.start)).success;) {
			++opens;
			p = between.end;
		}
		if (opens == 0 && closeLeft == 0) {
			t.closeStart = next.start;
			t.closeEnd = next.end + 1;
			return true;
		}
		closeLeft += opens;
		start = next.end;
	} while (closeLeft > 0);
	return false;
}

static std::vector<std::pair<sptr_t, sptr_t>> attributes(sptr_t start, sptr_t end)
{
	std::vector<std::pair<sptr_t, sptr_t>> out;
	std::string buf = text_range(S, start, end + 1);
	enum { invalid, key, preAssign, assign, dstring, sstring, value, valid } state = invalid;
	int startPos = -1, more = 1, i = 0, n = (int)buf.size();
	for (; i < n; ++i) {
		switch (buf[i]) {
		case ' ': case '\t': case '\n': case '\r':
			if (state == key) state = preAssign;
			else if (state == value) { state = valid; more = 0; }
			break;
		case '=':
			if (state == key || state == preAssign) state = assign;
			else if (state == assign || state == value) state = invalid;
			break;
		case '"':
			if (state == dstring) { state = valid; more = 1; }
			else if (state == key || state == preAssign || state == value) state = invalid;
			else if (state == assign) state = dstring;
			break;
		case '\'':
			if (state == sstring) { state = valid; more = 1; }
			else if (state == key || state == preAssign || state == value) state = invalid;
			else if (state == assign) state = sstring;
			break;
		default:
			if (state == invalid) { state = key; startPos = i; }
			else if (state == preAssign) state = invalid;
			else if (state == assign) state = value;
		}
		if (state == valid) {
			out.push_back({start + startPos, start + i + more});
			state = invalid;
		}
	}
	if (state == value) out.push_back({start + startPos, start + i - 1});
	return out;
}

// "Highlight comment/php/asp zone": the delimiters of the <!-- -->, <? ?> or <% %> the caret is in
static bool non_html_zone()
{
	static const char* zones[][2] = {{"<!--", "-->"}, {"<?", "?>"}, {"<%", "%>"}};
	sptr_t caret = SS(S, SCI_GETCURRENTPOS), len = SS(S, SCI_GETLENGTH);
	for (auto& z : zones) {
		sptr_t ol = (sptr_t)strlen(z[0]), cl = (sptr_t)strlen(z[1]);
		Found a = find(z[0], std::min(caret + ol - 1, len), 0);   // the opening at or before the caret
		if (!a.success) continue;
		Found before = find(z[1], a.end, std::max(a.end, caret - cl + 1));   // closed before the caret?
		if (before.success && before.end <= caret) continue;
		Found b = find(z[1], std::max(a.end, caret - cl + 1), len);
		SS(S, SCI_SETINDICATORCURRENT, INDIC_TAGMATCH);
		SS(S, SCI_INDICATORFILLRANGE, a.start, a.end - a.start);
		if (b.success) SS(S, SCI_INDICATORFILLRANGE, b.start, b.end - b.start);
		return true;
	}
	return false;
}
}  // namespace tagmatch

static void tag_match(Doc* d)
{
	GtkWidget* s = d->sci;
	sptr_t len = SS(s, SCI_GETLENGTH);
	SS(s, SCI_SETINDICATORCURRENT, INDIC_TAGMATCH);
	SS(s, SCI_INDICATORCLEARRANGE, 0, len);
	SS(s, SCI_SETINDICATORCURRENT, INDIC_TAGATTR);
	SS(s, SCI_INDICATORCLEARRANGE, 0, len);
	const std::string& lang = d->lang;
	if (!app.set.tagMatch || !(lang == "xml" || is_html_family(lang))) return;
	tagmatch::S = s;
	tagmatch::matchCase = lang == "xml" || g_str_has_suffix(d->path.c_str(), ".xhtml");
	sptr_t ts = SS(s, SCI_GETTARGETSTART), te = SS(s, SCI_GETTARGETEND), flags = SS(s, SCI_GETSEARCHFLAGS);
	// not inside a code block of a PHP / ASP / JSP page
	bool code = false;
	if (lang == "php" || lang == "asp" || lang == "jsp") {
		const char* b = lang == "php" ? "<?" : "<%";
		const char* e = lang == "php" ? "?>" : "%>";
		sptr_t caret = std::min(1 + SS(s, SCI_GETCURRENTPOS), len);
		tagmatch::Found sf = tagmatch::find(b, caret, 0), ef = tagmatch::find(e, caret, 0);
		code = sf.success && (!ef.success || ef.start <= sf.end);
	}
	if (app.set.tagNonHtml && is_html_family(lang) && tagmatch::non_html_zone()) code = true;
	tagmatch::Pos t;
	if (!code && tagmatch::matched_tags(t)) {
		SS(s, SCI_SETINDICATORCURRENT, INDIC_TAGMATCH);
		int tail = 2;
		if (t.closeStart != -1 && t.closeEnd != -1) {
			SS(s, SCI_INDICATORFILLRANGE, t.closeStart, t.closeEnd - t.closeStart);
			tail = 1;
		}
		SS(s, SCI_INDICATORFILLRANGE, t.openStart, t.nameEnd - t.openStart);
		SS(s, SCI_INDICATORFILLRANGE, t.openEnd - tail, tail);
		if (app.set.tagAttr) {
			SS(s, SCI_SETINDICATORCURRENT, INDIC_TAGATTR);
			for (auto& a : tagmatch::attributes(t.nameEnd, t.openEnd - tail)) SS(s, SCI_INDICATORFILLRANGE, a.first, a.second - a.first);
		}
		if (app.set.indentGuides && t.closeStart != -1 &&
		    SS(s, SCI_LINEFROMPOSITION, t.openStart) != SS(s, SCI_LINEFROMPOSITION, t.closeStart)) {
			SS(s, SCI_BRACEHIGHLIGHT, t.openStart, t.closeEnd - 1);
			SS(s, SCI_SETHIGHLIGHTGUIDE, std::min(SS(s, SCI_GETCOLUMN, t.openStart), SS(s, SCI_GETCOLUMN, t.closeStart)));
		}
	}
	SS(s, SCI_SETTARGETRANGE, ts, te);
	SS(s, SCI_SETSEARCHFLAGS, flags);
}

// ---------------------------------------------------------------- clickable links
// Notepad++'s URL detection (scanToUrlStart / scanToUrlEnd / isUrl) on the lines in view
namespace urls {
static bool scheme_start(gunichar c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static bool scheme_delim(gunichar c) { return !((c >= '0' && c <= '9') || scheme_start(c) || c == '_'); }
static bool text_char(gunichar c)
{
	if (c <= ' ') return false;
	switch (c) {
	case 0xA0: case 0x2002: case 0x2003: case 0x3000: case 0x2004: case 0x2005: case 0x2006: case 0x2007:
	case 0x2008: case 0x2009: case 0x200A: case 0x200B: case 0x202F: case 0x205F: case 0xFEFF:
	case '"': case '#': case '<': case '>': case '{': case '}': case '?': case 0x7F:
		return false;
	}
	return true;
}
static bool query_delim(gunichar c) { return c == '&' || c == '+' || c == '=' || c == ';'; }

static const char* const kSchemes = "ftp:// http:// https:// mailto: file:// svn:// cvs:// git:// imap:// irc:// irc6:// ircs:// "
	"ldap:// ldaps:// news: telnet:// gopher:// ssh:// sftp:// smb:// skype: snmp:// spotify: steam:// sms: slack:// chrome:// bitcoin:";

static bool scheme_supported(const std::vector<gunichar>& t, int p0)
{
	const char* p = kSchemes;
	int remaining = (int)t.size() - p0;
	while (*p) {
		int i = 0;
		while (p[i] && p[i] != ' ') ++i;
		if (i <= remaining) {
			bool eq = true;
			for (int k = 0; k < i && eq; ++k) eq = g_unichar_tolower(t[p0 + k]) == (gunichar)p[k];
			if (eq) return true;
		}
		p += i;
		while (*p == ' ') ++p;
	}
	return false;
}

static bool to_url_start(const std::vector<gunichar>& t, int start, int& dist, int& schemeLen)
{
	int p = start, p0 = 0, n = (int)t.size();
	bool inScheme = false;
	for (; p < n; ++p) {
		if (!inScheme) {
			if (scheme_start(t[p]) && (p == 0 || scheme_delim(t[p - 1]))) { p0 = p; inScheme = true; }
		} else {
			if (t[p] == ':' && scheme_supported(t, p0)) { dist = p0 - start; schemeLen = p - p0 + 1; return true; }
			if (!scheme_start(t[p])) inScheme = false;
		}
	}
	schemeLen = 0;
	dist = p - start;
	return false;
}

static int to_url_end(const std::vector<gunichar>& t, int start)
{
	int p = start, n = (int)t.size();
	gunichar q = 0;
	enum { hostPath, query, afterDelim, quotes, afterQuotes, fragment } s = hostPath;
	for (; p < n; ++p) {
		gunichar c = t[p];
		switch (s) {
		case hostPath:
			if (c == '?') s = query;
			else if (c == '#') s = fragment;
			else if (!text_char(c)) return p - start;
			break;
		case query:
			if (c == '#') s = fragment;
			else if (query_delim(c)) s = afterDelim;
			else if (!text_char(c)) return p - start;
			break;
		case afterDelim:
			if (c == '\'' || c == '"' || c == '`') { q = c; s = quotes; }
			else if (c == '(') { q = ')'; s = quotes; }
			else if (c == '[') { q = ']'; s = quotes; }
			else if (c == '{') { q = '}'; s = quotes; }
			else if (text_char(c)) s = query;
			else return p - start;
			break;
		case quotes:
			if (c < ' ') return p - start;
			if (c == q) s = afterQuotes;
			break;
		case afterQuotes:
			if (query_delim(c)) s = afterDelim;
			else return p - start;
			break;
		case fragment:
			if (c != '?' && !text_char(c)) return p - start;
			break;
		}
	}
	return p - start;
}

static bool trim_trailing(const std::vector<gunichar>& t, int start, int& len)
{
	int l = len - 1;
	if (l <= 0) return false;
	gunichar c = t[start + l];
	if (c && c < 0x80 && strchr(".,:;?!#", (int)c)) { len = l; return true; }
	const char* closing = ")]";
	const char* opening = "([";
	for (int i = 0; closing[i]; ++i)
		if (c == (gunichar)closing[i]) {
			int count = 0;
			for (int j = l - 1; j >= 0; --j) {
				if (t[start + j] == (gunichar)closing[i]) ++count;
				if (t[start + j] == (gunichar)opening[i]) {
					if (count > 0) --count;
					else return false;
				}
			}
			if (count) return false;
			len = l;
			return true;
		}
	return false;
}

// stand-in for InternetCrackUrl: something after the scheme, and a host after "scheme://"
// (file:/// excepted)
static bool valid_url(const std::vector<gunichar>& t, int start, int len, int schemeLen)
{
	if (len <= schemeLen) return false;
	int p = start + schemeLen;
	if (len >= schemeLen + 2 && t[p] == '/' && t[p + 1] == '/') {
		if (len == schemeLen + 2) return false;
		return t[p + 2] != '/' || g_unichar_tolower(t[start]) == 'f';
	}
	return true;
}

static bool is_url(const std::vector<gunichar>& t, int start, int& seg)
{
	int dist = 0, schemeLen = 0;
	if (to_url_start(t, start, dist, schemeLen)) {
		if (dist) { seg = dist; return false; }
		int len = to_url_end(t, start + schemeLen);
		if (len) {
			len += schemeLen;
			if (valid_url(t, start, len, schemeLen)) {
				if (start > 0 && t[start - 1] == '\'' && t[start + len - 1] == '\'') --len;
				if (start > 0 && t[start - 1] == '`' && t[start + len - 1] == '`') --len;
				while (trim_trailing(t, start, len)) {}
				seg = len;
				return true;
			}
			seg = len;
			return false;
		}
		len = 1;
		int lMax = (int)t.size() - start;
		while (len < lMax && scheme_start(t[start + len])) ++len;
		seg = len;
		return false;
	}
	seg = dist;
	return false;
}
}  // namespace urls

void url_hotspots(Doc* d)
{
	GtkWidget* s = d->sci;
	bool on = app.set.clickableLinks && doc_allows(d, 3);
	SS(s, SCI_SETINDICATORCURRENT, INDIC_URL);
	if (!on) { SS(s, SCI_INDICATORCLEARRANGE, 0, SS(s, SCI_GETLENGTH)); return; }
	sptr_t firstVis = SS(s, SCI_GETFIRSTVISIBLELINE);
	sptr_t first = SS(s, SCI_DOCLINEFROMVISIBLE, firstVis);
	sptr_t last = SS(s, SCI_DOCLINEFROMVISIBLE, firstVis + SS(s, SCI_LINESONSCREEN) + 1);
	sptr_t a = SS(s, SCI_POSITIONFROMLINE, first), b = SS(s, SCI_GETLINEENDPOSITION, last);
	if (b <= a) return;
	SS(s, SCI_INDICATORCLEARRANGE, a, b - a);
	std::string text = text_range(s, a, b);
	std::vector<gunichar> t;
	std::vector<sptr_t> off;   // byte offset of each character
	const char* base = text.c_str();
	for (size_t i = 0; i < text.size();) {
		gunichar c = g_utf8_get_char_validated(base + i, (gssize)(text.size() - i));
		size_t n = 1;
		if (c == (gunichar)-1 || c == (gunichar)-2) c = 0xFFFD;
		else n = g_utf8_next_char(base + i) - (base + i);
		t.push_back(c);
		off.push_back((sptr_t)i);
		i += n;
	}
	off.push_back((sptr_t)text.size());
	int colour = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(s), "npp-url-colour")) - 1;
	if (colour < 0) colour = 0xFF0000;
	SS(s, SCI_SETINDICATORVALUE, colour);
	for (int i = 0, n = (int)t.size(); i < n;) {
		int seg = 0;
		if (urls::is_url(t, i, seg) && seg > 0) SS(s, SCI_INDICATORFILLRANGE, a + off[i], off[i + seg] - off[i]);
		i += std::max(seg, 1);
	}
}

// the link at a position ("" if none)
std::string url_at(Doc* d, sptr_t pos)
{
	GtkWidget* s = d->sci;
	if (pos < 0 || !app.set.clickableLinks || !(SS(s, SCI_INDICATORALLONFOR, pos) & (1u << INDIC_URL))) return "";
	return text_range(s, SS(s, SCI_INDICATORSTART, INDIC_URL, pos), SS(s, SCI_INDICATOREND, INDIC_URL, pos));
}

// a double-click on a link opens it (as Notepad++)
static bool open_url_at(Doc* d, sptr_t pos)
{
	GtkWidget* s = d->sci;
	if (!app.set.clickableLinks || !(SS(s, SCI_INDICATORALLONFOR, pos) & (1u << INDIC_URL))) return false;
	sptr_t a = SS(s, SCI_INDICATORSTART, INDIC_URL, pos), b = SS(s, SCI_INDICATOREND, INDIC_URL, pos);
	std::string url = text_range(s, a, b);
	if (url.empty()) return false;
	SS(s, SCI_SETEMPTYSELECTION, pos);
	GError* err = nullptr;
	if (!gtk_show_uri_on_window(GTK_WINDOW(app.win), url.c_str(), GDK_CURRENT_TIME, &err)) {
		error_box("Cannot open " + url + (err ? std::string(":\n") + err->message : std::string()));
		g_clear_error(&err);
	}
	return true;
}

static std::string line_text(GtkWidget* s, sptr_t line)
{
	sptr_t len = SS(s, SCI_LINELENGTH, line);
	std::string t(len, '\0');
	if (len) SS(s, SCI_GETLINE, line, (sptr_t)&t[0]);
	while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
	return t;
}

static void auto_indent(Doc* d, int ch)
{
	GtkWidget* s = d->sci;
	int eol = (int)SS(s, SCI_GETEOLMODE);
	if (!((eol == SC_EOL_CR && ch == '\r') || (eol != SC_EOL_CR && ch == '\n'))) {
		if (ch == '}') {
			sptr_t pos = SS(s, SCI_GETCURRENTPOS);
			sptr_t line = SS(s, SCI_LINEFROMPOSITION, pos);
			std::string before = line_text(s, line).substr(0, pos - 1 - SS(s, SCI_POSITIONFROMLINE, line));
			if (before.find_first_not_of(" \t") != std::string::npos) return;
			sptr_t m = SS(s, SCI_BRACEMATCH, pos - 1, 0);
			if (m < 0) return;
			SS(s, SCI_SETLINEINDENTATION, line, SS(s, SCI_GETLINEINDENTATION, SS(s, SCI_LINEFROMPOSITION, m)));
		}
		return;
	}
	sptr_t line = SS(s, SCI_LINEFROMPOSITION, SS(s, SCI_GETCURRENTPOS));
	if (line == 0) return;
	sptr_t prev = line - 1;
	int indent = (int)SS(s, SCI_GETLINEINDENTATION, prev);
	std::string pt = line_text(s, prev);
	while (!pt.empty() && (pt.back() == ' ' || pt.back() == '\t')) pt.pop_back();
	const LangDef* ld = lang_def(d->lang);
	bool braces = ld && ld->commentLine == "//";
	if (!pt.empty() && ((braces && pt.back() == '{') || (d->lang == "python" && pt.back() == ':')))
		indent += (int)SS(s, SCI_GETTABWIDTH);
	if (indent <= 0) return;
	SS(s, SCI_SETLINEINDENTATION, line, indent);
	SS(s, SCI_GOTOPOS, SS(s, SCI_GETLINEINDENTPOSITION, line));
}

// ---------------------------------------------------------------- Auto-Insert
// Notepad++'s AutoCompletion::insertMatchedChars / getCloseTag / InsertedMatchedChars: the
// closing character of ( [ { " ' (and the user's matched pairs) is inserted after the caret,
// and typing that closing character just after skips over it; ">" ending an opening tag in HTML
// or XML inserts the closing tag.
namespace {
struct InsertedChar { char c; sptr_t pos; };
std::vector<InsertedChar> g_inserted;
Doc* g_insertedDoc = nullptr;

void inserted_remove_invalid(GtkWidget* s, char c, sptr_t pos)
{
	if (c == '\n' || c == '\r') { g_inserted.clear(); return; }
	for (int i = (int)g_inserted.size() - 1; i >= 0; --i) {
		bool keep = g_inserted[i].pos < pos && SS(s, SCI_LINEFROMPOSITION, pos) == SS(s, SCI_LINEFROMPOSITION, g_inserted[i].pos);
		if (!keep) g_inserted.erase(g_inserted.begin() + i);
	}
}

void inserted_add(GtkWidget* s, char c, sptr_t pos)
{
	inserted_remove_invalid(s, c, pos);
	g_inserted.push_back({c, pos});
}

// the position of the closing character inserted for `start`, if the caret is just before it
// (only spaces between); -1 otherwise
sptr_t inserted_search(GtkWidget* s, char start, char end, sptr_t pos)
{
	sptr_t line = SS(s, SCI_LINEFROMPOSITION, pos);
	for (int i = (int)g_inserted.size() - 1; i >= 0; --i) {
		if (g_inserted[i].c != start) continue;
		if (g_inserted[i].pos < pos && SS(s, SCI_LINEFROMPOSITION, g_inserted[i].pos) == line) {
			sptr_t lineEnd = SS(s, SCI_GETLINEENDPOSITION, line);
			for (sptr_t j = pos; j <= lineEnd; ++j) {
				char ch = (char)SS(s, SCI_GETCHARAT, j);
				if (ch == ' ') continue;
				g_inserted.erase(g_inserted.begin() + i);
				return ch == end ? j : -1;
			}
		} else {
			g_inserted.erase(g_inserted.begin() + i);
		}
	}
	return -1;
}

// the closing tag for the opening tag just ended by ">" at caretPos-1, or ""
std::string close_tag(GtkWidget* s, sptr_t caretPos, bool isHTML)
{
	// inside a script (the text before the ">" has been styled; what follows the caret may be a
	// closing tag already, so its style is not the script's)
	if (isHTML && (SS(s, SCI_GETSTYLEAT, caretPos) >= SCE_HJ_START || (caretPos >= 2 && SS(s, SCI_GETSTYLEAT, caretPos - 2) >= SCE_HJ_START)))
		return "";
	char prev = caretPos >= 2 ? (char)SS(s, SCI_GETCHARAT, caretPos - 2) : 0;
	char prevprev = caretPos >= 3 ? (char)SS(s, SCI_GETCHARAT, caretPos - 3) : 0;
	if (prevprev == '-' && prev == '-') return "";   // end of a comment
	if (prev == '/') return "";                      // <toto/>
	// the nearest "<name" before the caret; the ">" typed must be the one that ends it (so a ">"
	// in text, as in "a > b", adds nothing)
	sptr_t lt = -1;
	for (sptr_t p = caretPos - 2; p >= 0 && caretPos - p <= 65536; --p) {
		char c = (char)SS(s, SCI_GETCHARAT, p);
		if (c == '>') return "";
		if (c == '<') { lt = p; break; }
	}
	if (lt < 0) return "";
	std::string head = "<";
	for (sptr_t p = lt + 1; p < caretPos && head.size() < 255; ++p) {
		char c = (char)SS(s, SCI_GETCHARAT, p);
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v' || c == '>') break;
		head += c;
	}
	if (head.size() < 2) return "";                  // "<>"
	if (head[1] == '/' || head[1] == '?') return "";  // "</toto>", "<?php"
	if (head.compare(0, 4, "<!--") == 0) return "";
	if (isHTML) {
		static const char* voids[] = {"area", "base", "br", "col", "embed", "hr", "img", "input", "keygen", "link", "meta",
		                              "param", "source", "track", "wbr", "!doctype"};
		for (const char* v : voids)
			if (g_ascii_strncasecmp(head.c_str() + 1, v, strlen(v)) == 0) return "";
	}
	return "</" + head.substr(1) + ">";
}

void auto_insert(Doc* d, int character)
{
	const Settings& st = app.set;
	GtkWidget* s = d->sci;
	if (g_insertedDoc != d) { g_inserted.clear(); g_insertedDoc = d; }
	sptr_t caretPos = SS(s, SCI_GETCURRENTPOS);
	if (character > 127) {
		if (!g_inserted.empty()) inserted_remove_invalid(s, '\0', caretPos - 1);
		return;
	}
	char ch = (char)character;
	char charPrev = caretPos >= 2 ? (char)SS(s, SCI_GETCHARAT, caretPos - 2) : '\0';
	char charNext = (char)SS(s, SCI_GETCHARAT, caretPos);
	sptr_t docLen = SS(s, SCI_GETLENGTH);
	auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\0'; };
	bool prevBlank = blank(charPrev);
	bool nextBlank = (charNext == ' ' || charNext == '\t' || charNext == '\n' || charNext == '\r' || caretPos == docLen);
	bool nextClose = charNext == ')' || charNext == ']' || charNext == '}';
	bool sandwich = (charPrev == '(' && charNext == ')') || (charPrev == '[' && charNext == ']') || (charPrev == '{' && charNext == '}');

	// the user's matched pairs come first
	for (int i = 0; i < 3; ++i)
		if (st.pairOpen[i].size() == 1 && st.pairClose[i].size() == 1 && st.pairOpen[i][0] == ch && nextBlank) {
			SS(s, SCI_INSERTTEXT, caretPos, (sptr_t)st.pairClose[i].c_str());
			return;
		}

	std::string matched;
	auto quoteOk = [&] {
		return (prevBlank && nextBlank) || sandwich || (charPrev == '(' && nextBlank) || (prevBlank && charNext == ')') ||
		       (charPrev == '[' && nextBlank) || (prevBlank && charNext == ']') || (charPrev == '{' && nextBlank) ||
		       (prevBlank && charNext == '}');
	};
	switch (ch) {
	case '(': case '[': case '{': {
		bool on = ch == '(' ? st.autoParen : ch == '[' ? st.autoBracket : st.autoCurly;
		if (on && (nextBlank || nextClose)) {
			matched = ch == '(' ? ")" : ch == '[' ? "]" : "}";
			inserted_add(s, ch, caretPos - 1);
		}
		break;
	}
	case '"': case '\'': {
		if (!(ch == '"' ? st.autoDQuote : st.autoQuote)) break;
		if (!g_inserted.empty()) {
			sptr_t pos = inserted_search(s, ch, ch, caretPos);
			if (pos != -1) {   // typed over the inserted closing quote
				SS(s, SCI_DELETERANGE, pos, 1);
				SS(s, SCI_GOTOPOS, pos);
				return;
			}
		}
		if (quoteOk()) {
			matched = std::string(1, ch);
			inserted_add(s, ch, caretPos - 1);
		}
		break;
	}
	case '>':
		if (st.autoTag && (d->lang == "html" || d->lang == "xml")) matched = close_tag(s, caretPos, d->lang == "html");
		break;
	case ')': case ']': case '}': {
		if (g_inserted.empty()) break;
		bool on = ch == ')' ? st.autoParen : ch == ']' ? st.autoBracket : st.autoCurly;
		if (!on) return;
		char start = ch == ')' ? '(' : ch == ']' ? '[' : '{';
		sptr_t pos = inserted_search(s, start, ch, caretPos);
		if (pos != -1) {   // typed over the inserted closing bracket
			SS(s, SCI_DELETERANGE, pos, 1);
			SS(s, SCI_GOTOPOS, pos);
		}
		return;
	}
	default:
		if (!g_inserted.empty()) inserted_remove_invalid(s, ch, caretPos - 1);
	}
	if (!matched.empty()) SS(s, SCI_INSERTTEXT, caretPos, (sptr_t)matched.c_str());
}

bool all_digits(const std::string& s)
{
	return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}
}  // namespace

static ApiData* api_for(const std::string& lang)
{
	auto it = app.apis.find(lang);
	if (it != app.apis.end()) return it->second.loaded ? &it->second : nullptr;
	ApiData& a = app.apis[lang];
	std::string file = lang;
	if (lang == "javascript.js") file = "javascript";
	else if (lang == "coffeescript") file = "coffee";
	else if (lang == "baanc") file = "BaanC";
	std::string p = app.dataDir + "/APIs/" + file + ".xml";
	if (!g_file_test(p.c_str(), G_FILE_TEST_EXISTS)) { a.loaded = false; return nullptr; }
	load_api(p, a);
	return &a;
}

void cmd_autocomplete(Doc* d, bool apiOnly, bool docOnly)
{
	GtkWidget* s = d->sci;
	sptr_t pos = SS(s, SCI_GETCURRENTPOS);
	sptr_t start = SS(s, SCI_WORDSTARTPOSITION, pos, 1);
	sptr_t plen = pos - start;
	if (plen <= 0) return;
	std::vector<char> pb(plen + 1);
	Sci_TextRangeFull tr{{start, pos}, pb.data()};
	SS(s, SCI_GETTEXTRANGEFULL, 0, (sptr_t)&tr);
	std::string prefix = pb.data();
	auto starts = [&](const std::string& w) { return w.size() > prefix.size() && g_ascii_strncasecmp(w.c_str(), prefix.c_str(), prefix.size()) == 0; };

	std::set<std::string> words;
	if (!docOnly)
		if (ApiData* a = api_for(d->lang))
			for (const auto& w : a->words)
				if (starts(w)) words.insert(w);
	// Preferences > Auto-Completion > Ignore numbers: no document words for a number
	if (!apiOnly && !(app.set.autocIgnoreNumbers && all_digits(prefix))) {
		const char* text = (const char*)SS(s, SCI_GETCHARACTERPOINTER);
		sptr_t len = std::min<sptr_t>(SS(s, SCI_GETLENGTH), 4000000);
		sptr_t i = 0;
		while (i < len) {
			while (i < len && !is_word_char((unsigned char)text[i])) ++i;
			sptr_t b = i;
			while (i < len && is_word_char((unsigned char)text[i])) ++i;
			if (i - b > plen && b != start && words.size() < 2000) {
				std::string w(text + b, i - b);
				if (starts(w)) words.insert(w);
			}
		}
	}
	if (words.empty()) return;
	std::string list;
	for (const auto& w : words) {
		if (!list.empty()) list += ' ';
		list += w;
	}
	SS(s, SCI_AUTOCSETIGNORECASE, 1);
	SS(s, SCI_AUTOCSETORDER, SC_ORDER_PERFORMSORT);
	SS(s, SCI_AUTOCSHOW, plen, (sptr_t)list.c_str());
}

void cmd_calltip(Doc* d)
{
	GtkWidget* s = d->sci;
	ApiData* a = api_for(d->lang);
	if (!a) return;
	// find the function name before the innermost unclosed '('
	sptr_t pos = SS(s, SCI_GETCURRENTPOS);
	sptr_t lineStart = SS(s, SCI_POSITIONFROMLINE, SS(s, SCI_LINEFROMPOSITION, pos));
	int depth = 0;
	sptr_t p = pos - 1;
	for (; p >= lineStart; --p) {
		char c = (char)SS(s, SCI_GETCHARAT, p);
		if (c == ')') ++depth;
		else if (c == '(') { if (depth == 0) break; --depth; }
	}
	if (p < lineStart) return;
	sptr_t we = p;
	while (we > lineStart && SS(s, SCI_GETCHARAT, we - 1) == ' ') --we;
	sptr_t ws = SS(s, SCI_WORDSTARTPOSITION, we, 1);
	if (ws >= we) return;
	std::vector<char> nb(we - ws + 1);
	Sci_TextRangeFull tr{{ws, we}, nb.data()};
	SS(s, SCI_GETTEXTRANGEFULL, 0, (sptr_t)&tr);
	std::string name = nb.data();
	auto it = a->funcs.find(name);
	if (it == a->funcs.end() && a->ignoreCase)
		for (auto i2 = a->funcs.begin(); i2 != a->funcs.end(); ++i2)
			if (g_ascii_strcasecmp(i2->first.c_str(), name.c_str()) == 0) { it = i2; break; }
	if (it == a->funcs.end() || it->second.empty()) return;
	const ApiFunc& f = it->second[0];
	std::string tip = (f.retVal.empty() ? "" : f.retVal + " ") + it->first + "(" + f.params + ")";
	if (!f.descr.empty()) tip += "\n" + f.descr;
	if (it->second.size() > 1) tip += "\n(+" + std::to_string(it->second.size() - 1) + " overloads)";
	SS(s, SCI_CALLTIPSHOW, ws, (sptr_t)tip.c_str());
}

static void on_notify(GtkWidget*, gint, gpointer lp, gpointer ud)
{
	auto* n = static_cast<SCNotification*>(lp);
	Doc* d = static_cast<Doc*>(ud);
	switch (n->nmhdr.code) {
	case SCN_SAVEPOINTREACHED:
	case SCN_SAVEPOINTLEFT:
		update_tab(d);
		update_title();
		break;
	case SCN_UPDATEUI:
		if (n->updated & (SC_UPDATE_V_SCROLL | SC_UPDATE_H_SCROLL)) sync_scroll(d);
		if (d == current_doc()) update_status();
		if ((n->updated & SC_UPDATE_V_SCROLL) && app.set.lineNumDynamic) update_number_margin(d);
		if (n->updated & (SC_UPDATE_V_SCROLL | SC_UPDATE_CONTENT)) url_hotspots(d);
		brace_match(d);
		if (n->updated & (SC_UPDATE_SELECTION | SC_UPDATE_CONTENT)) tag_match(d);
		if (n->updated & SC_UPDATE_SELECTION) smart_highlight(d);
		if ((n->updated & SC_UPDATE_SELECTION) && d == current_doc()) funclist_caret_moved(d);
		break;
	case SCN_STYLENEEDED: {
		// safety net if a document ever has no lexer: mark the text as styled (default style)
		sptr_t from = SS(d->sci, SCI_GETENDSTYLED);
		if (n->position > from) {
			SS(d->sci, SCI_STARTSTYLING, from);
			SS(d->sci, SCI_SETSTYLING, n->position - from, STYLE_DEFAULT);
		}
		break;
	}
	case SCN_MODIFIED:
		if (n->linesAdded && !app.set.lineNumDynamic) update_number_margin(d);
		if (n->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) {
			d->backupDirty = true;   // for the session snapshot
			funclist_text_changed(d);
		}
		break;
	case SCN_ZOOM:
		update_number_margin(d, true);
		if (d == current_doc()) update_status();   // the zoom level in the status bar
		break;
	case SCN_MARGINCLICK:
		if (n->margin == 1 || n->margin == 2) {
			sptr_t line = SS(d->sci, SCI_LINEFROMPOSITION, n->position);
			if (SS(d->sci, SCI_MARKERGET, line) & (1 << MARK_BOOKMARK)) SS(d->sci, SCI_MARKERDELETE, line, MARK_BOOKMARK);
			else SS(d->sci, SCI_MARKERADD, line, MARK_BOOKMARK);
		}
		break;
	case SCN_MARGINRIGHTCLICK:
		// the bookmark and change history margins: the bookmark menu (as Notepad++);
		// Scintilla has already put the caret on the clicked line
		if (n->margin == 1 || n->margin == 2) bookmark_margin_menu(d);
		break;
	case SCN_CHARADDED:
		// as Notepad++: indentation, then Auto-Insert, then auto-completion
		if (app.set.autoIndent) auto_indent(d, n->ch);
		auto_insert(d, n->ch);
		if (app.set.funcParams) {
			if (n->ch == '(' && doc_allows(d, 0)) cmd_calltip(d);
			else if (n->ch == ')') SS(d->sci, SCI_CALLTIPCANCEL);
		}
		if (app.set.autoComplete && doc_allows(d, 0) && is_word_char(n->ch) && (app.set.autocBrief || !SS(d->sci, SCI_AUTOCACTIVE))) {
			sptr_t pos = SS(d->sci, SCI_GETCURRENTPOS);
			if (pos - SS(d->sci, SCI_WORDSTARTPOSITION, pos, 1) >= app.set.autocFromLen) {
				switch (app.set.autocStatus) {
				case 1: cmd_autocomplete(d, false, true); break;     // word completion
				case 0:                                              // function completion
					if (app.set.autocBrief) cmd_autocomplete(d, true, false);
					else if (ApiData* a = api_for(d->lang)) {
						// the whole list, positioned on the first match (Notepad++'s non-brief list)
						std::string list;
						for (const auto& w : a->words) list += (list.empty() ? "" : " ") + w;
						if (!list.empty()) {
							SS(d->sci, SCI_AUTOCSETIGNORECASE, a->ignoreCase);
							SS(d->sci, SCI_AUTOCSETORDER, SC_ORDER_PERFORMSORT);
							SS(d->sci, SCI_AUTOCSHOW, pos - SS(d->sci, SCI_WORDSTARTPOSITION, pos, 1), (sptr_t)list.c_str());
						}
					}
					break;
				default: cmd_autocomplete(d, false, false); break;   // function and word completion
				}
			}
		}
		break;
	case SCN_AUTOCSELECTION:
		// Preferences > Auto-Completion > Insert Selection: a key not chosen does its usual job
		if (!app.set.autoComplete) break;
		if (n->listCompletionMethod == SC_AC_NEWLINE && !app.set.autocUseEnter) {
			SS(d->sci, SCI_AUTOCCANCEL);
			SS(d->sci, SCI_NEWLINE);
		}
		if (n->listCompletionMethod == SC_AC_TAB && !app.set.autocUseTab) {
			SS(d->sci, SCI_AUTOCCANCEL);
			SS(d->sci, SCI_TAB);
		}
		break;
	case SCN_MACRORECORD: {
		MacroStep st{(unsigned)n->message, n->wParam, n->lParam, "", false};
		const char* str = reinterpret_cast<const char*>(n->lParam);
		switch (n->message) {
		case SCI_REPLACESEL: case SCI_SEARCHNEXT: case SCI_SEARCHPREV: case SCI_INSERTTEXT:
			if (str) { st.str = str; st.hasStr = true; }
			break;
		case SCI_ADDTEXT: case SCI_APPENDTEXT:
			if (str) { st.str.assign(str, n->wParam); st.hasStr = true; }
			break;
		}
		app.macro.push_back(st);
		break;
	}
	case SCN_DOUBLECLICK:
		if (!n->modifiers) open_url_at(d, n->position);
		break;
	case SCN_URIDROPPED: {
		gchar** uris = g_uri_list_extract_uris(n->text);
		for (gchar** u = uris; u && *u; ++u) {
			gchar* p = g_filename_from_uri(*u, nullptr, nullptr);
			if (p) { open_file(p); g_free(p); }
		}
		g_strfreev(uris);
		break;
	}
	}
	// after the editor's own handling, as in Notepad++ (e.g. its auto-indent runs before plugins see SCN_CHARADDED)
	plugins_sci_notify(d, n);
}

void setup_editor(Doc* d)
{
	GtkWidget* s = d->sci;
	SS(s, SCI_SETCODEPAGE, SC_CP_UTF8);
	// plugins expect Scintilla's default (all modification events), e.g. IndentByFold watches fold changes
	SS(s, SCI_SETMODEVENTMASK, plugins_active() ? SC_MODEVENTMASKALL : SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
	SS(s, SCI_SETMARGINS, 4);
	SS(s, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
	SS(s, SCI_SETMARGINTYPEN, 1, SC_MARGIN_SYMBOL);
	SS(s, SCI_SETMARGINMASKN, 1, 1 << MARK_BOOKMARK);
	SS(s, SCI_SETMARGINWIDTHN, 1, 16);
	SS(s, SCI_SETMARGINSENSITIVEN, 1, 1);
	// Scintilla's own Cut/Copy/Paste popup only over the text: a right-click in the bookmark or
	// change history margin sends SCN_MARGINRIGHTCLICK instead (the bookmark menu). The line
	// number margin stays insensitive so that clicking it still selects lines.
	// The editor's own menu replaces Scintilla's (it has Open/Copy URL); Scintilla still moves the
	// caret on a right-click outside the selection and sends the margins' SCN_MARGINRIGHTCLICK.
	SS(s, SCI_USEPOPUP, SC_POPUP_NEVER);
	// ...and a right-click in a margin must not go on to the tab bar's page list
	if (!g_object_get_data(G_OBJECT(s), "npp-rclick"))
		g_signal_connect_after(s, "button-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, gpointer) -> gboolean {
			if (e->button != 3) return FALSE;
			if (e->type != GDK_BUTTON_PRESS) return TRUE;
			Doc* d = doc_of(w);
			int margins = 0;
			int n = (int)SS(w, SCI_GETMARGINS);
			for (int i = 0; i < n; ++i) margins += (int)SS(w, SCI_GETMARGINWIDTHN, i);
			if (d && e->x >= margins) editor_context_menu(d, SS(w, SCI_POSITIONFROMPOINTCLOSE, (uptr_t)e->x, (sptr_t)e->y));
			return TRUE;
		}), nullptr);
	g_object_set_data(G_OBJECT(s), "npp-rclick", GINT_TO_POINTER(1));
	SS(s, SCI_SETMARGINTYPEN, 2, SC_MARGIN_SYMBOL);
	SS(s, SCI_SETMARGINMASKN, 2, SC_MASK_HISTORY);
	SS(s, SCI_SETMARGINWIDTHN, 2, 9);
	SS(s, SCI_SETMARGINSENSITIVEN, 2, 1);
	SS(s, SCI_SETMARGINTYPEN, 3, SC_MARGIN_SYMBOL);
	SS(s, SCI_SETMARGINMASKN, 3, SC_MASK_FOLDERS);
	SS(s, SCI_SETMARGINWIDTHN, 3, 14);
	SS(s, SCI_SETMARGINSENSITIVEN, 3, 1);
	// Margins default to a mirrored arrow (X11 "right_ptr"). Wayland cursor themes such as Yaru
	// don't have it, and GDK logs "Unable to load right_ptr" every time the pointer enters a margin.
	if (GdkDisplay* dpy = gdk_display_get_default(); dpy && g_str_has_prefix(G_OBJECT_TYPE_NAME(dpy), "GdkWayland"))
		for (int m = 0; m < 4; ++m) SS(s, SCI_SETMARGINCURSORN, m, SC_CURSORARROW);
	SS(s, SCI_SETAUTOMATICFOLD, SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CLICK | SC_AUTOMATICFOLD_CHANGE);
	SS(s, SCI_SETFOLDFLAGS, SC_FOLDFLAG_LINEAFTER_CONTRACTED);
	SS(s, SCI_MARKERENABLEHIGHLIGHT, 1);
	SS(s, SCI_MARKERDEFINE, MARK_BOOKMARK, SC_MARK_BOOKMARK);
	SS(s, SCI_MARKERSETFORE, MARK_BOOKMARK, 0x803000);
	SS(s, SCI_MARKERSETBACK, MARK_BOOKMARK, 0xE08040);
	SS(s, SCI_SETMULTIPLESELECTION, 1);
	SS(s, SCI_SETADDITIONALSELECTIONTYPING, 1);
	SS(s, SCI_SETMULTIPASTE, SC_MULTIPASTE_EACH);
	SS(s, SCI_SETVIRTUALSPACEOPTIONS, SCVS_RECTANGULARSELECTION);
	SS(s, SCI_SETRECTANGULARSELECTIONMODIFIER, SCMOD_ALT);
	SS(s, SCI_SETMOUSESELECTIONRECTANGULARSWITCH, 1);
	SS(s, SCI_SETSCROLLWIDTH, 1);
	SS(s, SCI_SETSCROLLWIDTHTRACKING, 1);
	SS(s, SCI_SETLAYOUTCACHE, SC_CACHE_PAGE);
	SS(s, SCI_SETIDLESTYLING, SC_IDLESTYLING_AFTERVISIBLE);
	SS(s, SCI_SETTABINDENTS, 1);
	SS(s, SCI_SETEOLMODE, app.set.newEol);   // Preferences > New Document (a loaded file's own line ends replace it)
	d->enc = (Enc)app.set.newEnc;
	SS(s, SCI_AUTOCSETMAXHEIGHT, 10);
	SS(s, SCI_SETCARETWIDTH, 2);
	SS(s, SCI_INDICSETSTYLE, INDIC_SMART, INDIC_ROUNDBOX);
	SS(s, SCI_INDICSETALPHA, INDIC_SMART, 100);
	SS(s, SCI_INDICSETUNDER, INDIC_SMART, 1);
	SS(s, SCI_INDICSETSTYLE, INDIC_FOUND, INDIC_ROUNDBOX);
	SS(s, SCI_INDICSETALPHA, INDIC_FOUND, 100);
	SS(s, SCI_INDICSETUNDER, INDIC_FOUND, 1);
	for (int i = INDIC_STYLE5; i <= INDIC_TAGMATCH; ++i) {   // token styles and matching tags, as Notepad++
		SS(s, SCI_INDICSETSTYLE, i, INDIC_ROUNDBOX);
		SS(s, SCI_INDICSETALPHA, i, 100);
		SS(s, SCI_INDICSETUNDER, i, 1);
	}
	SS(s, SCI_INDICSETSTYLE, INDIC_URL, INDIC_PLAIN);              // links: underlined in their colour,
	SS(s, SCI_INDICSETHOVERSTYLE, INDIC_URL, INDIC_EXPLORERLINK);  // dotted when hovered
	SS(s, SCI_INDICSETFLAGS, INDIC_URL, SC_INDICFLAG_VALUEFORE);
	SS(s, SCI_INDICSETALPHA, INDIC_URL, 70);
	g_signal_connect(s, SCINTILLA_NOTIFY, G_CALLBACK(on_notify), d);
	// Distraction Free padding follows the width; more lines in view may show more links
	g_signal_connect(s, "size-allocate", G_CALLBACK(+[](GtkWidget*, GdkRectangle*, gpointer p) {
		Doc* x = static_cast<Doc*>(p);
		if (app.distractionFree) distraction_padding(x);
		if (!g_object_get_data(G_OBJECT(x->sci), "npp-url-idle")) {
			g_object_set_data(G_OBJECT(x->sci), "npp-url-idle", GINT_TO_POINTER(1));
			g_object_ref(x->sci);
			g_idle_add([](gpointer w) -> gboolean {
				GtkWidget* sci = GTK_WIDGET(w);
				g_object_set_data(G_OBJECT(sci), "npp-url-idle", nullptr);
				if (Doc* dd = doc_of(sci)) { url_hotspots(dd); if (app.set.lineNumDynamic) update_number_margin(dd); }
				g_object_unref(sci);
				return G_SOURCE_REMOVE;
			}, x->sci);
		}
	}), d);
	apply_view(d);
}

// ---------------------------------------------------------------- editing commands
struct LineRange { sptr_t first, last; };
static LineRange sel_lines(GtkWidget* s)
{
	sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
	sptr_t l1 = SS(s, SCI_LINEFROMPOSITION, a), l2 = SS(s, SCI_LINEFROMPOSITION, b);
	if (l2 > l1 && b == SS(s, SCI_POSITIONFROMLINE, l2)) --l2;
	return {l1, l2};
}

void cmd_toggle_comment(Doc* d, int mode)
{
	GtkWidget* s = d->sci;
	const LangDef* ld = lang_def(d->lang);
	if (!ld) return;
	if (mode == 3 || ld->commentLine.empty()) {
		if (ld->commentStart.empty() || ld->commentEnd.empty()) return;
		sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
		if (a == b) {
			LineRange r = sel_lines(s);
			a = SS(s, SCI_GETLINEINDENTPOSITION, r.first);
			b = SS(s, SCI_GETLINEENDPOSITION, r.last);
		}
		SS(s, SCI_BEGINUNDOACTION);
		SS(s, SCI_INSERTTEXT, b, (sptr_t)(" " + ld->commentEnd).c_str());
		SS(s, SCI_INSERTTEXT, a, (sptr_t)(ld->commentStart + " ").c_str());
		SS(s, SCI_ENDUNDOACTION);
		return;
	}
	const std::string& c = ld->commentLine;
	LineRange r = sel_lines(s);
	auto commented = [&](sptr_t line) {
		std::string t = line_text(s, line);
		size_t i = t.find_first_not_of(" \t");
		return i != std::string::npos && t.compare(i, c.size(), c) == 0;
	};
	auto blank = [&](sptr_t line) { return line_text(s, line).find_first_not_of(" \t") == std::string::npos; };
	bool all = true;
	for (sptr_t l = r.first; l <= r.last; ++l)
		if (!blank(l) && !commented(l)) { all = false; break; }
	bool remove = mode == 2 || (mode == 0 && all);
	SS(s, SCI_BEGINUNDOACTION);
	for (sptr_t l = r.last; l >= r.first; --l) {
		if (blank(l)) continue;
		sptr_t ip = SS(s, SCI_GETLINEINDENTPOSITION, l);
		if (remove) {
			if (!commented(l)) continue;
			sptr_t n = (sptr_t)c.size();
			if (SS(s, SCI_GETCHARAT, ip + n) == ' ') ++n;
			SS(s, SCI_DELETERANGE, ip, n);
		} else {
			SS(s, SCI_INSERTTEXT, ip, (sptr_t)(c + " ").c_str());
		}
	}
	SS(s, SCI_ENDUNDOACTION);
}

static std::string eol_str(GtkWidget* s)
{
	switch (SS(s, SCI_GETEOLMODE)) {
	case SC_EOL_CRLF: return "\r\n";
	case SC_EOL_CR: return "\r";
	default: return "\n";
	}
}

// a line's leading number (after blanks) for the integer / decimal sorts; false if it has none
static bool line_number(const std::string& l, bool decimal, double& v)
{
	const char* p = l.c_str();
	while (*p == ' ' || *p == '\t') ++p;
	char* end = nullptr;
	v = decimal ? g_ascii_strtod(p, &end) : (double)g_ascii_strtoll(p, &end, 10);
	return end && end != p;
}

// op: 0 sort asc, 1 sort desc, 2 remove dup, 3 remove empty, 4 trim trailing, 5 trim leading, 6 trim both,
//     7 tab->space, 8 reverse, 9 join, 10 duplicate, 11 delete, 12 move up, 13 move down, 14 sort asc (ci),
//     15 sort desc (ci), 16/17 integer asc/desc, 18/19 decimal (dot) asc/desc, 20/21 length asc/desc,
//     22 random order, 23 remove consecutive duplicates
void cmd_lines(Doc* d, int op)
{
	GtkWidget* s = d->sci;
	switch (op) {
	case 10: SS(s, SCI_SELECTIONDUPLICATE); return;
	case 11: SS(s, SCI_LINEDELETE); return;
	case 12: SS(s, SCI_MOVESELECTEDLINESUP); return;
	case 13: SS(s, SCI_MOVESELECTEDLINESDOWN); return;
	case 9: {
		LineRange r = sel_lines(s);
		if (r.first == r.last) r.last = std::min(r.first + 1, SS(s, SCI_GETLINECOUNT) - 1);
		SS(s, SCI_SETTARGETRANGE, SS(s, SCI_POSITIONFROMLINE, r.first), SS(s, SCI_GETLINEENDPOSITION, r.last));
		SS(s, SCI_LINESJOIN);
		return;
	}
	}
	LineRange r = sel_lines(s);
	bool whole = SS(s, SCI_GETSELECTIONEMPTY) || r.first == r.last;
	if (whole) {
		r.first = 0;
		r.last = SS(s, SCI_GETLINECOUNT) - 1;
		// a sort or reorder of the whole text leaves the empty line after the final line break at the end
		bool reorder = op <= 1 || op == 8 || (op >= 14 && op <= 22);
		if (reorder && r.last > 0 && SS(s, SCI_POSITIONFROMLINE, r.last) == SS(s, SCI_GETLENGTH)) --r.last;
	}
	std::vector<std::string> lines;
	for (sptr_t l = r.first; l <= r.last; ++l) lines.push_back(line_text(s, l));
	int tw = (int)SS(s, SCI_GETTABWIDTH);
	switch (op) {
	case 0: std::stable_sort(lines.begin(), lines.end()); break;
	case 1: std::stable_sort(lines.begin(), lines.end(), std::greater<std::string>()); break;
	case 14:
		std::stable_sort(lines.begin(), lines.end(), [](const std::string& a, const std::string& b) {
			gchar* x = g_utf8_casefold(a.c_str(), -1); gchar* y = g_utf8_casefold(b.c_str(), -1);
			bool lt = strcmp(x, y) < 0; g_free(x); g_free(y); return lt; });
		break;
	case 15:
		std::stable_sort(lines.begin(), lines.end(), [](const std::string& a, const std::string& b) {
			gchar* x = g_utf8_casefold(a.c_str(), -1); gchar* y = g_utf8_casefold(b.c_str(), -1);
			bool gt = strcmp(x, y) > 0; g_free(x); g_free(y); return gt; });
		break;
	case 16: case 17: case 18: case 19: {
		// lines without a number keep their order, before the numbers (as Notepad++)
		bool dec = op >= 18, desc = op == 17 || op == 19;
		std::vector<std::pair<double, std::string>> num;
		std::vector<std::string> other;
		for (auto& l : lines) {
			double v;
			if (line_number(l, dec, v)) num.emplace_back(v, l); else other.push_back(l);
		}
		std::stable_sort(num.begin(), num.end(), [desc](const auto& a, const auto& b) { return desc ? a.first > b.first : a.first < b.first; });
		lines.swap(other);
		for (auto& n : num) lines.push_back(n.second);
		break;
	}
	case 20: case 21:
		std::stable_sort(lines.begin(), lines.end(), [op](const std::string& a, const std::string& b) {
			glong x = g_utf8_strlen(a.c_str(), -1), y = g_utf8_strlen(b.c_str(), -1);
			return op == 20 ? x < y : x > y; });
		break;
	case 22: {
		std::random_device rd;
		std::mt19937 gen(rd());
		std::shuffle(lines.begin(), lines.end(), gen);
		break;
	}
	case 23: lines.erase(std::unique(lines.begin(), lines.end()), lines.end()); break;
	case 2: {
		std::set<std::string> seen;
		std::vector<std::string> out;
		for (auto& l : lines)
			if (seen.insert(l).second) out.push_back(l);
		lines.swap(out);
		break;
	}
	case 3: lines.erase(std::remove_if(lines.begin(), lines.end(), [](const std::string& l) { return l.find_first_not_of(" \t") == std::string::npos; }), lines.end()); break;
	case 4: case 5: case 6:
		for (auto& l : lines) {
			if (op != 5) { size_t e = l.find_last_not_of(" \t"); l.erase(e == std::string::npos ? 0 : e + 1); }
			if (op != 4) { size_t b = l.find_first_not_of(" \t"); l.erase(0, b == std::string::npos ? l.size() : b); }
		}
		break;
	case 7:
		for (auto& l : lines) {
			std::string o;
			int col = 0;
			for (const char* p = l.c_str(); *p; p = g_utf8_next_char(p)) {
				if (*p == '\t') { int n = tw - col % tw; o.append(n, ' '); col += n; }
				else { o.append(p, g_utf8_next_char(p) - p); ++col; }
			}
			l = o;
		}
		break;
	case 8: std::reverse(lines.begin(), lines.end()); break;
	}
	std::string eol = eol_str(s), out;
	for (size_t i = 0; i < lines.size(); ++i) {
		if (i) out += eol;
		out += lines[i];
	}
	sptr_t a = SS(s, SCI_POSITIONFROMLINE, r.first), b = SS(s, SCI_GETLINEENDPOSITION, r.last);
	SS(s, SCI_SETTARGETRANGE, a, b);
	SS(s, SCI_REPLACETARGET, out.size(), (sptr_t)out.c_str());
	if (!whole) SS(s, SCI_SETSEL, a, a + (sptr_t)out.size());
}

// Edit > Encode / Decode: op 0 URL encode, 1 URL decode, 2 Base64 encode, 3 Base64 decode, on each selection
void cmd_encode(Doc* d, int op)
{
	GtkWidget* s = d->sci;
	int n = (int)SS(s, SCI_GETSELECTIONS);
	struct R { sptr_t a, b; };
	std::vector<R> rs;
	for (int i = 0; i < n; ++i) {
		sptr_t a = SS(s, SCI_GETSELECTIONNSTART, i), b = SS(s, SCI_GETSELECTIONNEND, i);
		if (a < b) rs.push_back({a, b});
	}
	if (rs.empty()) { message_box("Select the text to convert first."); return; }
	std::sort(rs.begin(), rs.end(), [](const R& x, const R& y) { return x.a > y.a; });   // from the end: positions stay valid
	std::vector<std::string> outs;
	for (const R& r : rs) {
		std::string t = text_range(s, r.a, r.b), o;
		if (op == 0) {
			gchar* e = g_uri_escape_string(t.c_str(), nullptr, FALSE);
			o = e;
			g_free(e);
		} else if (op == 1) {
			gchar* e = g_uri_unescape_string(t.c_str(), nullptr);
			if (!e || !g_utf8_validate(e, -1, nullptr)) { g_free(e); message_box("The selection is not valid URL-encoded UTF-8 text."); return; }
			o = e;
			g_free(e);
		} else if (op == 2) {
			gchar* e = g_base64_encode(reinterpret_cast<const guchar*>(t.data()), t.size());
			o = e;
			g_free(e);
		} else {
			std::string clean;
			for (char c : t) if (!g_ascii_isspace(c)) clean += c;
			bool ok = !clean.empty() && clean.size() % 4 == 0 && clean.find_first_not_of(
				"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=") == std::string::npos;
			gsize len = 0;
			guchar* e = ok ? g_base64_decode(clean.c_str(), &len) : nullptr;
			if (!e || !g_utf8_validate(reinterpret_cast<const char*>(e), (gssize)len, nullptr) || memchr(e, 0, len)) {
				g_free(e);
				message_box("The selection is not Base64-encoded text.");
				return;
			}
			o.assign(reinterpret_cast<const char*>(e), len);
			g_free(e);
		}
		outs.push_back(o);
	}
	SS(s, SCI_BEGINUNDOACTION);
	for (size_t i = 0; i < rs.size(); ++i) {
		SS(s, SCI_SETTARGETRANGE, rs[i].a, rs[i].b);
		SS(s, SCI_REPLACETARGET, outs[i].size(), (sptr_t)outs[i].c_str());
	}
	SS(s, SCI_ENDUNDOACTION);
	// the main selection covers the converted text
	sptr_t shift = 0;
	for (size_t i = rs.size(); i-- > 0;) {
		sptr_t a = rs[i].a + shift;
		if (i == 0) SS(s, SCI_SETSEL, a, a + (sptr_t)outs[i].size());
		shift += (sptr_t)outs[i].size() - (rs[i].b - rs[i].a);
	}
}

// Typing ( [ { " ' or ` with text selected puts the selection(s) between the pair
bool surround_selection(Doc* d, gunichar c)
{
	static const char* pairs[][2] = {{"(", ")"}, {"[", "]"}, {"{", "}"}, {"\"", "\""}, {"'", "'"}, {"`", "`"}};
	const char* open = nullptr;
	const char* close = nullptr;
	for (auto& p : pairs)
		if ((gunichar)p[0][0] == c) { open = p[0]; close = p[1]; }
	GtkWidget* s = d->sci;
	if (!open || !app.set.surroundSel || SS(s, SCI_GETREADONLY) || SS(s, SCI_GETSELECTIONMODE) != SC_SEL_STREAM) return false;
	struct R { sptr_t caret, anchor; };
	std::vector<R> rs;
	int n = (int)SS(s, SCI_GETSELECTIONS), main = (int)SS(s, SCI_GETMAINSELECTION);
	for (int i = 0; i < n; ++i) {
		R r{SS(s, SCI_GETSELECTIONNCARET, i), SS(s, SCI_GETSELECTIONNANCHOR, i)};
		if (r.caret == r.anchor) return false;
		rs.push_back(r);
	}
	R mainSel = rs[(size_t)main];
	std::vector<R> sorted = rs;
	std::sort(sorted.begin(), sorted.end(), [](const R& x, const R& y) { return std::min(x.caret, x.anchor) < std::min(y.caret, y.anchor); });
	SS(s, SCI_BEGINUNDOACTION);
	for (size_t i = sorted.size(); i-- > 0;) {
		sptr_t a = std::min(sorted[i].caret, sorted[i].anchor), b = std::max(sorted[i].caret, sorted[i].anchor);
		SS(s, SCI_INSERTTEXT, b, (sptr_t)close);
		SS(s, SCI_INSERTTEXT, a, (sptr_t)open);
	}
	SS(s, SCI_ENDUNDOACTION);
	// the same text stays selected, inside the pair
	SS(s, SCI_CLEARSELECTIONS);
	bool first = true;
	int newMain = 0;
	for (size_t k = 0; k < sorted.size(); ++k) {
		sptr_t off = 1 + 2 * (sptr_t)k;
		sptr_t caret = sorted[k].caret + off, anchor = sorted[k].anchor + off;
		if (first) SS(s, SCI_SETSELECTION, caret, anchor); else SS(s, SCI_ADDSELECTION, caret, anchor);
		if (sorted[k].caret == mainSel.caret && sorted[k].anchor == mainSel.anchor) newMain = (int)k;
		first = false;
	}
	SS(s, SCI_SETMAINSELECTION, newMain);
	return true;
}

// op: 0 upper, 1 lower, 2 proper, 3 invert
void cmd_case(Doc* d, int op)
{
	GtkWidget* s = d->sci;
	if (op == 0) { SS(s, SCI_UPPERCASE); return; }
	if (op == 1) { SS(s, SCI_LOWERCASE); return; }
	sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
	if (a == b) return;
	std::vector<char> buf(b - a + 1);
	Sci_TextRangeFull tr{{a, b}, buf.data()};
	SS(s, SCI_GETTEXTRANGEFULL, 0, (sptr_t)&tr);
	std::string out;
	bool startWord = true;
	for (const char* p = buf.data(); *p; p = g_utf8_next_char(p)) {
		gunichar c = g_utf8_get_char(p);
		gunichar r = c;
		if (op == 2) r = g_unichar_isalnum(c) ? (startWord ? g_unichar_totitle(c) : g_unichar_tolower(c)) : c;
		else r = g_unichar_isupper(c) ? g_unichar_tolower(c) : g_unichar_toupper(c);
		startWord = !g_unichar_isalnum(c) && c != '\'';
		char tmp[8];
		int n = g_unichar_to_utf8(r, tmp);
		out.append(tmp, n);
	}
	SS(s, SCI_SETTARGETRANGE, a, b);
	SS(s, SCI_REPLACETARGET, out.size(), (sptr_t)out.c_str());
	SS(s, SCI_SETSEL, a, a + (sptr_t)out.size());
}

// op: 0 toggle, 1 next, 2 prev, 3 clear, 4 copy lines, 5 remove lines, 6 cut lines,
//     7 paste to (replace) bookmarked lines, 8 remove unmarked lines, 9 inverse bookmarks
void cmd_bookmark(Doc* d, int op)
{
	GtkWidget* s = d->sci;
	sptr_t line = SS(s, SCI_LINEFROMPOSITION, SS(s, SCI_GETCURRENTPOS));
	sptr_t count = SS(s, SCI_GETLINECOUNT);
	const int mask = 1 << MARK_BOOKMARK;
	switch (op) {
	case 7: {
		// the clipboard's lines replace the bookmarked lines, in order (as Notepad++)
		gchar* clip = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
		if (!clip) break;
		std::vector<std::string> lines;
		std::string cur;
		for (const char* p = clip; *p; ++p) {
			if (*p == '\r') { if (p[1] == '\n') ++p; lines.push_back(cur); cur.clear(); }
			else if (*p == '\n') { lines.push_back(cur); cur.clear(); }
			else cur += *p;
		}
		if (!cur.empty()) lines.push_back(cur);
		g_free(clip);
		SS(s, SCI_BEGINUNDOACTION);
		size_t i = 0;
		for (sptr_t l = SS(s, SCI_MARKERNEXT, 0, mask); l >= 0 && i < lines.size(); l = SS(s, SCI_MARKERNEXT, l + 1, mask), ++i) {
			SS(s, SCI_SETTARGETRANGE, SS(s, SCI_POSITIONFROMLINE, l), SS(s, SCI_GETLINEENDPOSITION, l));
			SS(s, SCI_REPLACETARGET, lines[i].size(), (sptr_t)lines[i].c_str());
		}
		SS(s, SCI_ENDUNDOACTION);
		break;
	}
	case 8: {
		SS(s, SCI_BEGINUNDOACTION);
		for (sptr_t l = count - 1; l >= 0; --l) {
			if (SS(s, SCI_MARKERGET, l) & mask) continue;
			sptr_t a = SS(s, SCI_POSITIONFROMLINE, l);
			sptr_t b = SS(s, SCI_POSITIONFROMLINE, l + 1);
			if (l == SS(s, SCI_GETLINECOUNT) - 1 && l > 0) { a = SS(s, SCI_GETLINEENDPOSITION, l - 1); b = SS(s, SCI_GETLENGTH); }
			SS(s, SCI_DELETERANGE, a, b - a);
		}
		SS(s, SCI_ENDUNDOACTION);
		break;
	}
	case 9:
		for (sptr_t l = 0; l < count; ++l) {
			if (SS(s, SCI_MARKERGET, l) & mask) SS(s, SCI_MARKERDELETE, l, MARK_BOOKMARK);
			else SS(s, SCI_MARKERADD, l, MARK_BOOKMARK);
		}
		break;
	case 0:
		if (SS(s, SCI_MARKERGET, line) & mask) SS(s, SCI_MARKERDELETE, line, MARK_BOOKMARK);
		else SS(s, SCI_MARKERADD, line, MARK_BOOKMARK);
		break;
	case 1: case 2: {
		sptr_t l = op == 1 ? SS(s, SCI_MARKERNEXT, line + 1, mask) : SS(s, SCI_MARKERPREVIOUS, line - 1, mask);
		if (l < 0) l = op == 1 ? SS(s, SCI_MARKERNEXT, 0, mask) : SS(s, SCI_MARKERPREVIOUS, count - 1, mask);
		if (l >= 0) {
			SS(s, SCI_ENSUREVISIBLEENFORCEPOLICY, l);
			SS(s, SCI_GOTOLINE, l);
		}
		break;
	}
	case 3: SS(s, SCI_MARKERDELETEALL, MARK_BOOKMARK); break;
	case 4: case 5: case 6: {
		std::string text, eol = eol_str(s);
		std::vector<sptr_t> marked;
		for (sptr_t l = SS(s, SCI_MARKERNEXT, 0, mask); l >= 0; l = SS(s, SCI_MARKERNEXT, l + 1, mask)) {
			marked.push_back(l);
			text += line_text(s, l) + eol;
		}
		if (op != 5 && !text.empty()) SS(s, SCI_COPYTEXT, text.size(), (sptr_t)text.c_str());
		if (op != 4) {
			SS(s, SCI_BEGINUNDOACTION);
			for (auto it = marked.rbegin(); it != marked.rend(); ++it) {
				sptr_t a = SS(s, SCI_POSITIONFROMLINE, *it);
				sptr_t b = SS(s, SCI_POSITIONFROMLINE, *it + 1);
				if (*it == count - 1 && *it > 0) a = SS(s, SCI_GETLINEENDPOSITION, *it - 1);
				SS(s, SCI_DELETERANGE, a, b - a);
			}
			SS(s, SCI_ENDUNDOACTION);
		}
		break;
	}
	}
}

// op: 0 fold all, 1 unfold all, 2 fold current, 3 unfold current
void cmd_fold(Doc* d, int op)
{
	GtkWidget* s = d->sci;
	SS(s, SCI_COLOURISE, 0, -1);
	if (op == 0) { SS(s, SCI_FOLDALL, SC_FOLDACTION_CONTRACT); return; }
	if (op == 1) { SS(s, SCI_FOLDALL, SC_FOLDACTION_EXPAND); return; }
	sptr_t line = SS(s, SCI_LINEFROMPOSITION, SS(s, SCI_GETCURRENTPOS));
	if (!(SS(s, SCI_GETFOLDLEVEL, line) & SC_FOLDLEVELHEADERFLAG)) line = SS(s, SCI_GETFOLDPARENT, line);
	if (line >= 0) SS(s, SCI_FOLDLINE, line, op == 2 ? SC_FOLDACTION_CONTRACT : SC_FOLDACTION_EXPAND);
}

void cmd_brace(Doc* d, bool select)
{
	GtkWidget* s = d->sci;
	sptr_t pos = SS(s, SCI_GETCURRENTPOS);
	sptr_t at = pos;
	auto isb = [](int c) { return c && strchr("()[]{}", c) != nullptr; };
	if (!isb((int)SS(s, SCI_GETCHARAT, at)) && pos > 0 && isb((int)SS(s, SCI_GETCHARAT, pos - 1))) at = pos - 1;
	sptr_t m = SS(s, SCI_BRACEMATCH, at, 0);
	if (m < 0) return;
	if (select) SS(s, SCI_SETSEL, std::min(at, m), std::max(at, m) + 1);
	else SS(s, SCI_GOTOPOS, m);
}

// ---------------------------------------------------------------- printing
struct PrintJob { GtkWidget* sci; std::vector<sptr_t> pages; std::string title; };
static const double kPrintScale = 72.0 / 96.0;
static const int kHeader = 28, kFooter = 28;

static Sci_RangeToFormatFull make_range(GtkPrintContext* ctx, cairo_t* cr)
{
	int w = (int)(gtk_print_context_get_width(ctx) / kPrintScale);
	int h = (int)(gtk_print_context_get_height(ctx) / kPrintScale);
	Sci_RangeToFormatFull fr{};
	fr.hdc = fr.hdcTarget = cr;
	fr.rcPage = {0, 0, w, h};
	fr.rc = {0, kHeader, w, h - kFooter};
	return fr;
}

static void print_begin(GtkPrintOperation* op, GtkPrintContext* ctx, gpointer ud)
{
	auto* j = static_cast<PrintJob*>(ud);
	cairo_t* cr = gtk_print_context_get_cairo_context(ctx);
	cairo_save(cr);
	cairo_scale(cr, kPrintScale, kPrintScale);
	Sci_RangeToFormatFull fr = make_range(ctx, cr);
	sptr_t len = SS(j->sci, SCI_GETLENGTH), pos = 0;
	do {
		j->pages.push_back(pos);
		fr.chrg.cpMin = pos;
		fr.chrg.cpMax = len;
		sptr_t next = SS(j->sci, SCI_FORMATRANGEFULL, 0, (sptr_t)&fr);
		if (next <= pos) break;
		pos = next;
	} while (pos < len);
	cairo_restore(cr);
	gtk_print_operation_set_n_pages(op, (gint)j->pages.size());
}

static void print_draw(GtkPrintOperation*, GtkPrintContext* ctx, gint page, gpointer ud)
{
	auto* j = static_cast<PrintJob*>(ud);
	cairo_t* cr = gtk_print_context_get_cairo_context(ctx);
	cairo_save(cr);
	cairo_scale(cr, kPrintScale, kPrintScale);
	Sci_RangeToFormatFull fr = make_range(ctx, cr);
	fr.chrg.cpMin = j->pages[page];
	fr.chrg.cpMax = SS(j->sci, SCI_GETLENGTH);
	SS(j->sci, SCI_FORMATRANGEFULL, 1, (sptr_t)&fr);
	cairo_restore(cr);

	// header / footer
	double w = gtk_print_context_get_width(ctx), h = gtk_print_context_get_height(ctx);
	PangoLayout* lay = gtk_print_context_create_pango_layout(ctx);
	PangoFontDescription* fd = pango_font_description_from_string("Sans 8");
	pango_layout_set_font_description(lay, fd);
	cairo_set_source_rgb(cr, 0.3, 0.3, 0.3);
	pango_layout_set_text(lay, j->title.c_str(), -1);
	cairo_move_to(cr, 0, 0);
	pango_cairo_show_layout(cr, lay);
	std::string pg = "Page " + std::to_string(page + 1) + " / " + std::to_string(j->pages.size());
	pango_layout_set_text(lay, pg.c_str(), -1);
	int lw, lh;
	pango_layout_get_pixel_size(lay, &lw, &lh);
	cairo_move_to(cr, w - lw, h - lh);
	pango_cairo_show_layout(cr, lay);
	cairo_set_line_width(cr, 0.5);
	cairo_move_to(cr, 0, lh + 3);
	cairo_line_to(cr, w, lh + 3);
	cairo_stroke(cr);
	pango_font_description_free(fd);
	g_object_unref(lay);
}

void print_doc(Doc* d, const char* exportFile)
{
	PrintJob job{d->sci, {}, d->path.empty() ? doc_title(d) : d->path};
	SS(d->sci, SCI_SETPRINTCOLOURMODE, theme_is_dark() ? SC_PRINT_BLACKONWHITE : SC_PRINT_COLOURONWHITE);
	SS(d->sci, SCI_SETPRINTWRAPMODE, SC_WRAP_WORD);
	GtkPrintOperation* op = gtk_print_operation_new();
	gtk_print_operation_set_unit(op, GTK_UNIT_POINTS);
	gtk_print_operation_set_job_name(op, job.title.c_str());
	g_signal_connect(op, "begin-print", G_CALLBACK(print_begin), &job);
	g_signal_connect(op, "draw-page", G_CALLBACK(print_draw), &job);
	GError* err = nullptr;
	GtkPrintOperationAction act = GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG;
	if (exportFile) {
		gtk_print_operation_set_export_filename(op, exportFile);
		act = GTK_PRINT_OPERATION_ACTION_EXPORT;
	}
	if (gtk_print_operation_run(op, act, GTK_WINDOW(app.win), &err) == GTK_PRINT_OPERATION_RESULT_ERROR) {
		error_box(std::string("Printing failed: ") + (err ? err->message : "unknown error"));
		g_clear_error(&err);
	}
	g_object_unref(op);
}
