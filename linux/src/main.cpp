// Lexpad - main window, documents, menus, settings and session
#include "app.h"
#include "menuCmdID.h"   // Notepad++ IDM_* ids (sdk/include)
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

App app;

using Cmd = void (*)();

// ================================================================ small helpers
void message_box(const std::string& msg)
{
	GtkWidget* d = gtk_message_dialog_new(GTK_WINDOW(app.win), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK, "%s", msg.c_str());
	gtk_window_set_title(GTK_WINDOW(d), APP_NAME);
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

void error_box(const std::string& msg)
{
	if (!app.win) { g_printerr("%s\n", msg.c_str()); return; }
	GtkWidget* d = gtk_message_dialog_new(GTK_WINDOW(app.win), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK, "%s", msg.c_str());
	gtk_window_set_title(GTK_WINDOW(d), APP_NAME);
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

static int ask(const std::string& msg, bool withCancel, GtkMessageType type = GTK_MESSAGE_QUESTION)
{
	GtkWidget* d = gtk_message_dialog_new(GTK_WINDOW(app.win), GTK_DIALOG_MODAL, type, GTK_BUTTONS_NONE, "%s", msg.c_str());
	gtk_window_set_title(GTK_WINDOW(d), APP_NAME);
	gtk_dialog_add_buttons(GTK_DIALOG(d), "_Yes", GTK_RESPONSE_YES, "_No", GTK_RESPONSE_NO, NULL);
	if (withCancel) gtk_dialog_add_button(GTK_DIALOG(d), "_Cancel", GTK_RESPONSE_CANCEL);
	gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_YES);
	int r = gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
	if (r == GTK_RESPONSE_DELETE_EVENT) r = withCancel ? GTK_RESPONSE_CANCEL : GTK_RESPONSE_NO;
	return r;
}

void push_history(std::vector<std::string>& h, const std::string& s, size_t max)
{
	if (s.empty()) return;
	h.erase(std::remove(h.begin(), h.end(), s), h.end());
	h.insert(h.begin(), s);
	if (h.size() > max) h.resize(max);
}

static std::string fmt_num(gint64 v)
{
	std::string s = std::to_string(v), o;
	int n = 0;
	for (auto it = s.rbegin(); it != s.rend(); ++it) {
		if (n && n % 3 == 0 && *it != '-') o += ',';
		o += *it;
		++n;
	}
	std::reverse(o.begin(), o.end());
	return o;
}

static std::string basename_of(const std::string& p)
{
	gchar* b = g_path_get_basename(p.c_str());
	std::string r = b;
	g_free(b);
	return r;
}

static std::string dirname_of(const std::string& p)
{
	gchar* b = g_path_get_dirname(p.c_str());
	std::string r = b;
	g_free(b);
	return r;
}

static gint64 file_mtime(const std::string& p)
{
	struct stat st;
	if (stat(p.c_str(), &st) != 0) return 0;
	return (gint64)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
}

// ================================================================ encodings
const char* enc_name(Enc e)
{
	switch (e) {
	case Enc::ANSI: return "ANSI";
	case Enc::UTF8: return "UTF-8";
	case Enc::UTF8_BOM: return "UTF-8-BOM";
	case Enc::UTF16LE: return "UTF-16 LE BOM";
	case Enc::UTF16BE: return "UTF-16 BE BOM";
	}
	return "";
}

std::string decode_bytes(const char* buf, gsize len, Enc& enc)
{
	const unsigned char* u = (const unsigned char*)buf;
	auto conv = [&](const char* from, gsize skip) -> std::string {
		gsize out = 0;
		gchar* r = g_convert(buf + skip, (gssize)(len - skip), "UTF-8", from, nullptr, &out, nullptr);
		std::string s = r ? std::string(r, out) : std::string();
		g_free(r);
		return s;
	};
	if (len >= 3 && u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) { enc = Enc::UTF8_BOM; return std::string(buf + 3, len - 3); }
	if (len >= 2 && u[0] == 0xFF && u[1] == 0xFE) { enc = Enc::UTF16LE; return conv("UTF-16LE", 2); }
	if (len >= 2 && u[0] == 0xFE && u[1] == 0xFF) { enc = Enc::UTF16BE; return conv("UTF-16BE", 2); }
	// UTF-8 validation that tolerates embedded NULs
	bool valid = true;
	const char* p = buf;
	const char* end = buf + len;
	while (p < end) {
		const char* stop = nullptr;
		if (g_utf8_validate(p, end - p, &stop)) break;
		if (stop < end && *stop == '\0') { p = stop + 1; continue; }
		valid = false;
		break;
	}
	if (valid) { enc = Enc::UTF8; return std::string(buf, len); }
	enc = Enc::ANSI;
	gsize out = 0;
	gchar* r = g_convert(buf, (gssize)len, "UTF-8", "WINDOWS-1252", nullptr, &out, nullptr);
	if (!r) r = g_convert(buf, (gssize)len, "UTF-8", "ISO-8859-1", nullptr, &out, nullptr);
	std::string s = r ? std::string(r, out) : std::string(buf, len);
	g_free(r);
	return s;
}

bool encode_text(const char* t, gsize len, Enc enc, std::string& out)
{
	auto conv = [&](const char* to, const char* bom) {
		gsize n = 0;
		gchar* r = g_convert(t, (gssize)len, to, "UTF-8", nullptr, &n, nullptr);
		if (!r) return false;
		out = bom;
		out.append(r, n);
		g_free(r);
		return true;
	};
	switch (enc) {
	case Enc::UTF8: out.assign(t, len); return true;
	case Enc::UTF8_BOM: out = "\xEF\xBB\xBF"; out.append(t, len); return true;
	case Enc::UTF16LE: return conv("UTF-16LE", "\xFF\xFE");
	case Enc::UTF16BE: return conv("UTF-16BE", "\xFE\xFF");
	case Enc::ANSI: {
		gsize n = 0;
		gchar* r = g_convert_with_fallback(t, (gssize)len, "WINDOWS-1252", "UTF-8", "?", nullptr, &n, nullptr);
		if (!r) return false;
		out.assign(r, n);
		g_free(r);
		return true;
	}
	}
	return false;
}

// ================================================================ settings
static std::string cfg_file(const char* name) { return app.cfgDir + "/" + name; }

static void load_settings()
{
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, cfg_file("config.ini").c_str(), G_KEY_FILE_NONE, nullptr)) {
		Settings& s = app.set;
		auto gi = [&](const char* k, int& v) { GError* e = nullptr; int x = g_key_file_get_integer(kf, "Settings", k, &e); if (!e) v = x; g_clear_error(&e); };
		auto gb = [&](const char* k, bool& v) { GError* e = nullptr; gboolean x = g_key_file_get_boolean(kf, "Settings", k, &e); if (!e) v = x; g_clear_error(&e); };
		auto gs = [&](const char* k, std::string& v) { gchar* x = g_key_file_get_string(kf, "Settings", k, nullptr); if (x) { v = x; g_free(x); } };
		auto gl = [&](const char* k, std::vector<std::string>& v) {
			gsize n = 0;
			gchar** l = g_key_file_get_string_list(kf, "History", k, &n, nullptr);
			if (!l) return;
			v.clear();
			for (gsize i = 0; i < n; ++i) v.push_back(l[i]);
			g_strfreev(l);
		};
		gi("tabWidth", s.tabWidth); gb("useSpaces", s.useSpaces); gb("wordWrap", s.wordWrap); gb("showWs", s.showWs);
		gb("showEol", s.showEol); gb("indentGuides", s.indentGuides); gb("autoComplete", s.autoComplete);
		gb("smartHighlight", s.smartHighlight); gb("rememberSession", s.rememberSession); gb("autoIndent", s.autoIndent);
		gb("alwaysOnTop", s.alwaysOnTop); gb("showToolbar", s.showToolbar); gi("edgeColumn", s.edgeColumn);
		gs("theme", s.theme); gs("font", s.font); gi("winW", s.winW); gi("winH", s.winH); gb("maximized", s.maximized);
		gs("fifFilters", s.fifFilters); gs("runCmd", s.runCmd);
		gl("recent", s.recent); gl("find", s.findHist); gl("replace", s.replHist); gl("dirs", s.dirHist);
		gi("newEol", s.newEol); gi("newEnc", s.newEnc); gs("newLang", s.newLang);
		gi("autocStatus", s.autocStatus); gi("autocFromLen", s.autocFromLen); gb("autocBrief", s.autocBrief);
		gb("funcParams", s.funcParams); gb("autocUseTab", s.autocUseTab); gb("autocUseEnter", s.autocUseEnter);
		gb("autocIgnoreNumbers", s.autocIgnoreNumbers);
		gb("autoInsertParen", s.autoParen); gb("autoInsertBracket", s.autoBracket); gb("autoInsertCurly", s.autoCurly);
		gb("autoInsertDQuote", s.autoDQuote); gb("autoInsertQuote", s.autoQuote); gb("autoInsertTag", s.autoTag);
		for (int i = 0; i < 3; ++i) {
			gs(("matchedPairOpen" + std::to_string(i + 1)).c_str(), s.pairOpen[i]);
			gs(("matchedPairClose" + std::to_string(i + 1)).c_str(), s.pairClose[i]);
		}
		s.autocStatus = std::clamp(s.autocStatus, 0, 2);
		s.autocFromLen = std::clamp(s.autocFromLen, 1, 9);
		gb("funcList", s.funcList); gb("funcListSort", s.funcListSort);
		gb("docList", s.docList); gi("docListSort", s.docListSort);
		gb("exitLastTab", s.exitLastTab); gi("dialogDir", s.dialogDir); gs("dialogFolder", s.dialogFolder);
		gs("lastDialogDir", s.lastDialogDir); gb("surroundSelection", s.surroundSel);
		s.dialogDir = std::clamp(s.dialogDir, 0, 2);
		s.docListSort = std::clamp(s.docListSort, 0, 4);
		gb("workspace", s.workspace); gb("workspaceHidden", s.wsHidden); gb("workspaceColumns", s.wsColumns);
		gb("snapshot", s.snapshot); gi("snapshotSeconds", s.snapshotSeconds);
		// Margins/Border/Edge
		gi("foldStyle", s.foldStyle); gi("borderWidth", s.borderWidth); gb("borderEdge", s.borderEdge);
		if (g_key_file_has_key(kf, "Settings", "edgeColumns", nullptr)) gs("edgeColumns", s.edgeColumns);
		else if (s.edgeColumn > 0) s.edgeColumns = std::to_string(s.edgeColumn);   // the old single edge
		gb("edgeBackground", s.edgeBackground); gb("changeHistoryMargin", s.chMargin); gb("changeHistoryText", s.chText);
		gb("lineNumbers", s.lineNumbers); gb("lineNumberDynamic", s.lineNumDynamic); gb("bookmarkMargin", s.bookmarkMargin);
		gi("paddingLeft", s.padLeft); gi("paddingRight", s.padRight); gi("distractionFree", s.dfDivPart);
		s.foldStyle = std::clamp(s.foldStyle, 0, 4); s.borderWidth = std::clamp(s.borderWidth, 0, 30);
		s.padLeft = std::clamp(s.padLeft, 0, 30); s.padRight = std::clamp(s.padRight, 0, 30); s.dfDivPart = std::clamp(s.dfDivPart, 3, 9);
		// Highlighting
		gb("markAllCase", s.markAllCase); gb("markAllWord", s.markAllWord);
		gb("tagMatch", s.tagMatch); gb("tagAttr", s.tagAttr); gb("tagNonHtml", s.tagNonHtml);
		gb("smartOtherView", s.smartOtherView); gb("smartCase", s.smartCase); gb("smartWord", s.smartWord); gb("smartUseFind", s.smartUseFind);
		// Searching
		gi("inSelThreshold", s.inSelThreshold); gb("fifDirFromDoc", s.fifDirFromDoc); gb("fillFind", s.fillFind);
		gi("fillFindMax", s.fillFindMax); gb("fillFindWord", s.fillFindWord); gb("findMonospace", s.findMonospace);
		gb("findStayOpen", s.findStayOpen); gb("oneEntryPerLine", s.oneEntryPerLine); gb("fifOnDisk", s.fifOnDisk);
		s.inSelThreshold = std::clamp(s.inSelThreshold, 0, 99999); s.fillFindMax = std::clamp(s.fillFindMax, 1, 9999);
		// Multi-Instance & Date
		gi("multiInst", s.multiInst); gb("dateTimeReverse", s.dtReverse); gs("dateTimeFormat", s.dtFormat);
		gb("nosessionFuncList", s.nosessFuncList); gb("nosessionPluginPanels", s.nosessPluginPanels);
		s.multiInst = std::clamp(s.multiInst, 0, 2);
		// Performance
		gb("largeRestrict", s.largeRestrict); gi("largeMB", s.largeMB); gb("largeNoWrap", s.largeNoWrap);
		gb("largeAutoc", s.largeAutoc); gb("largeSmart", s.largeSmart); gb("largeBrace", s.largeBrace); gb("largeLink", s.largeLink);
		gb("suppress2GB", s.suppress2GB); gb("clickableLinks", s.clickableLinks);
		s.largeMB = std::clamp(s.largeMB, 1, 2046);
		if (s.snapshotSeconds < 1 || s.snapshotSeconds > 3600) s.snapshotSeconds = 7;
		if (s.newEol < 0 || s.newEol > 2) s.newEol = SC_EOL_LF;
		if (s.newEnc < 0 || s.newEnc > 4) s.newEnc = (int)Enc::UTF8;
		// [Indentation] language = "tab size,1 if spaces"
		gsize nk = 0;
		gchar** keys = g_key_file_get_keys(kf, "Indentation", &nk, nullptr);
		for (gsize i = 0; keys && i < nk; ++i) {
			gchar* v = g_key_file_get_string(kf, "Indentation", keys[i], nullptr);
			int w = 0, sp = 0;
			if (v && sscanf(v, "%d,%d", &w, &sp) == 2 && w >= 1 && w <= 16) s.langIndent[keys[i]] = { w, sp != 0 };
			g_free(v);
		}
		g_strfreev(keys);
		if (s.tabWidth < 1 || s.tabWidth > 16) s.tabWidth = 4;
	}
	g_key_file_free(kf);
}

static void save_settings()
{
	GKeyFile* kf = g_key_file_new();
	const Settings& s = app.set;
	auto si = [&](const char* k, int v) { g_key_file_set_integer(kf, "Settings", k, v); };
	auto sb = [&](const char* k, bool v) { g_key_file_set_boolean(kf, "Settings", k, v); };
	auto ss = [&](const char* k, const std::string& v) { g_key_file_set_string(kf, "Settings", k, v.c_str()); };
	auto sl = [&](const char* k, const std::vector<std::string>& v) {
		std::vector<const gchar*> p;
		for (auto& x : v) p.push_back(x.c_str());
		g_key_file_set_string_list(kf, "History", k, p.data(), p.size());
	};
	si("tabWidth", s.tabWidth); sb("useSpaces", s.useSpaces); sb("wordWrap", s.wordWrap); sb("showWs", s.showWs);
	sb("showEol", s.showEol); sb("indentGuides", s.indentGuides); sb("autoComplete", s.autoComplete);
	sb("smartHighlight", s.smartHighlight); sb("rememberSession", s.rememberSession); sb("autoIndent", s.autoIndent);
	sb("alwaysOnTop", s.alwaysOnTop); sb("showToolbar", s.showToolbar);
	ss("theme", s.theme); ss("font", s.font); si("winW", s.winW); si("winH", s.winH); sb("maximized", s.maximized);
	ss("fifFilters", s.fifFilters); ss("runCmd", s.runCmd);
	si("newEol", s.newEol); si("newEnc", s.newEnc); ss("newLang", s.newLang);
	si("autocStatus", s.autocStatus); si("autocFromLen", s.autocFromLen); sb("autocBrief", s.autocBrief);
	sb("funcParams", s.funcParams); sb("autocUseTab", s.autocUseTab); sb("autocUseEnter", s.autocUseEnter);
	sb("autocIgnoreNumbers", s.autocIgnoreNumbers);
	sb("autoInsertParen", s.autoParen); sb("autoInsertBracket", s.autoBracket); sb("autoInsertCurly", s.autoCurly);
	sb("autoInsertDQuote", s.autoDQuote); sb("autoInsertQuote", s.autoQuote); sb("autoInsertTag", s.autoTag);
	for (int i = 0; i < 3; ++i) {
		ss(("matchedPairOpen" + std::to_string(i + 1)).c_str(), s.pairOpen[i]);
		ss(("matchedPairClose" + std::to_string(i + 1)).c_str(), s.pairClose[i]);
	}
	sb("funcList", s.funcList); sb("funcListSort", s.funcListSort);
	sb("docList", s.docList); si("docListSort", s.docListSort);
	sb("exitLastTab", s.exitLastTab); si("dialogDir", s.dialogDir); ss("dialogFolder", s.dialogFolder);
	ss("lastDialogDir", s.lastDialogDir); sb("surroundSelection", s.surroundSel);
	sb("workspace", s.workspace); sb("workspaceHidden", s.wsHidden); sb("workspaceColumns", s.wsColumns);
	sb("snapshot", s.snapshot); si("snapshotSeconds", s.snapshotSeconds);
	si("foldStyle", s.foldStyle); si("borderWidth", s.borderWidth); sb("borderEdge", s.borderEdge);
	ss("edgeColumns", s.edgeColumns); sb("edgeBackground", s.edgeBackground);
	sb("changeHistoryMargin", s.chMargin); sb("changeHistoryText", s.chText);
	sb("lineNumbers", s.lineNumbers); sb("lineNumberDynamic", s.lineNumDynamic); sb("bookmarkMargin", s.bookmarkMargin);
	si("paddingLeft", s.padLeft); si("paddingRight", s.padRight); si("distractionFree", s.dfDivPart);
	sb("markAllCase", s.markAllCase); sb("markAllWord", s.markAllWord);
	sb("tagMatch", s.tagMatch); sb("tagAttr", s.tagAttr); sb("tagNonHtml", s.tagNonHtml);
	sb("smartOtherView", s.smartOtherView); sb("smartCase", s.smartCase); sb("smartWord", s.smartWord); sb("smartUseFind", s.smartUseFind);
	si("inSelThreshold", s.inSelThreshold); sb("fifDirFromDoc", s.fifDirFromDoc); sb("fillFind", s.fillFind);
	si("fillFindMax", s.fillFindMax); sb("fillFindWord", s.fillFindWord); sb("findMonospace", s.findMonospace);
	sb("findStayOpen", s.findStayOpen); sb("oneEntryPerLine", s.oneEntryPerLine); sb("fifOnDisk", s.fifOnDisk);
	si("multiInst", s.multiInst); sb("dateTimeReverse", s.dtReverse); ss("dateTimeFormat", s.dtFormat);
	sb("nosessionFuncList", s.nosessFuncList); sb("nosessionPluginPanels", s.nosessPluginPanels);
	sb("largeRestrict", s.largeRestrict); si("largeMB", s.largeMB); sb("largeNoWrap", s.largeNoWrap);
	sb("largeAutoc", s.largeAutoc); sb("largeSmart", s.largeSmart); sb("largeBrace", s.largeBrace); sb("largeLink", s.largeLink);
	sb("suppress2GB", s.suppress2GB); sb("clickableLinks", s.clickableLinks);
	for (auto& li : s.langIndent)
		g_key_file_set_string(kf, "Indentation", li.first.c_str(), (std::to_string(li.second.tabWidth) + "," + (li.second.useSpaces ? "1" : "0")).c_str());
	sl("recent", s.recent); sl("find", s.findHist); sl("replace", s.replHist); sl("dirs", s.dirHist);
	g_key_file_save_to_file(kf, cfg_file("config.ini").c_str(), nullptr);
	g_key_file_free(kf);
}

static std::string default_theme_path()
{
	std::string user = cfg_file("stylers.xml");
	if (g_file_test(user.c_str(), G_FILE_TEST_EXISTS)) return user;
	return app.dataDir + "/stylers.xml";
}

static void load_current_theme()
{
	std::string p = app.set.theme.empty() ? default_theme_path() : app.set.theme;
	if (!g_file_test(p.c_str(), G_FILE_TEST_EXISTS) || !load_theme(p, app.theme)) {
		app.set.theme.clear();
		load_theme(default_theme_path(), app.theme);
	}
}

// ================================================================ documents
Doc* doc_of(GtkWidget* w) { return w ? static_cast<Doc*>(g_object_get_data(G_OBJECT(w), "doc")) : nullptr; }

// ---------------------------------------------------------------- views (split view)
// Two tab groups like Notepad++: view 0 (main) and view 1 (sub, shown only while it has tabs).
// The active view is the one that last had the keyboard focus; current_doc() is its current tab.
GtkWidget* view_notebook(int v) { return app.views[v ? 1 : 0]; }

int doc_view(Doc* d)
{
	return d && app.views[1] && gtk_widget_get_parent(d->sci) == app.views[1] ? 1 : 0;
}

std::vector<Doc*> view_docs(int v)
{
	std::vector<Doc*> out;
	GtkWidget* nb = view_notebook(v);
	if (!nb) return out;
	int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(nb));
	for (int i = 0; i < n; ++i)
		if (Doc* d = doc_of(gtk_notebook_get_nth_page(GTK_NOTEBOOK(nb), i))) out.push_back(d);
	return out;
}

Doc* view_current(int v)
{
	GtkWidget* nb = view_notebook(v);
	if (!nb) return nullptr;
	int n = gtk_notebook_get_current_page(GTK_NOTEBOOK(nb));
	return n < 0 ? nullptr : doc_of(gtk_notebook_get_nth_page(GTK_NOTEBOOK(nb), n));
}

int active_view()
{
	if (app.activeView == 1 && view_docs(1).empty()) return 0;
	return app.activeView;
}

Doc* current_doc()
{
	if (!app.views[0]) return nullptr;
	Doc* d = view_current(active_view());
	return d ? d : view_current(0);
}

std::vector<Doc*> all_docs()
{
	std::vector<Doc*> v = view_docs(0);
	for (Doc* d : view_docs(1)) v.push_back(d);
	return v;
}

std::string doc_title(Doc* d)
{
	if (!d->path.empty()) return basename_of(d->path);
	return d->title.empty() ? "new " + std::to_string(d->newNum) : d->title;
}
bool doc_modified(Doc* d) { return SS(d->sci, SCI_GETMODIFY) || d->encDirty; }

// Another tab showing the same Scintilla document ("Clone to Other View")
Doc* clone_of(Doc* d)
{
	sptr_t doc = SS(d->sci, SCI_GETDOCPOINTER);
	for (Doc* x : all_docs())
		if (x != d && SS(x->sci, SCI_GETDOCPOINTER) == doc) return x;
	return nullptr;
}

// After saving/reloading/re-encoding a cloned document, copy the file state to the other tab
static void sync_clone(Doc* d)
{
	Doc* c = clone_of(d);
	if (!c) return;
	c->path = d->path;
	c->mtime = d->mtime;
	c->enc = d->enc;
	c->encDirty = d->encDirty;
	c->diskMissing = d->diskMissing;
	if (c->lang != d->lang) apply_language(c, d->lang);
	update_tab(c);
}

static void view_activated();

void switch_to(Doc* d)
{
	int v = doc_view(d);
	GtkWidget* nb = view_notebook(v);
	bool changedView = v != active_view();
	app.activeView = v;
	int i = gtk_notebook_page_num(GTK_NOTEBOOK(nb), d->sci);
	if (i >= 0) gtk_notebook_set_current_page(GTK_NOTEBOOK(nb), i);
	gtk_widget_grab_focus(d->sci);
	if (changedView) view_activated();
}

void goto_line_col(Doc* d, int line, gint64 col, int len)
{
	sptr_t pos = SS(d->sci, SCI_POSITIONFROMLINE, line) + col;
	SS(d->sci, SCI_ENSUREVISIBLEENFORCEPOLICY, line);
	SS(d->sci, SCI_SETSEL, pos, pos + len);
	SS(d->sci, SCI_SCROLLRANGE, pos, pos + len);
	gtk_widget_grab_focus(d->sci);
}

std::string get_sel_or_word(Doc* d, bool wordIfEmpty)
{
	GtkWidget* s = d->sci;
	sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
	if (a == b) {
		if (!wordIfEmpty) return "";
		sptr_t p = SS(s, SCI_GETCURRENTPOS);
		a = SS(s, SCI_WORDSTARTPOSITION, p, 1);
		b = SS(s, SCI_WORDENDPOSITION, p, 1);
		if (a == b) return "";
	}
	std::vector<char> buf(b - a + 1);
	Sci_TextRangeFull tr{{a, b}, buf.data()};
	SS(s, SCI_GETTEXTRANGEFULL, 0, (sptr_t)&tr);
	return std::string(buf.data(), b - a);
}

static GdkPixbuf* icon_pix(const std::string& rel, int size = 0)
{
	static std::map<std::string, GdkPixbuf*> cache;
	std::string key = rel + "@" + std::to_string(size);
	auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	std::string p = app.dataDir + "/icons/" + rel;
	GdkPixbuf* pb = size > 0 ? gdk_pixbuf_new_from_file_at_size(p.c_str(), size, size, nullptr) : gdk_pixbuf_new_from_file(p.c_str(), nullptr);
	cache[key] = pb;
	return pb;
}

GdkPixbuf* doc_state_icon(Doc* d)
{
	const char* icon = SS(d->sci, SCI_GETREADONLY) ? "readonly" : doc_modified(d) ? "unsaved" : "saved";
	return icon_pix(std::string("tabbar/") + icon + ".png", 16);
}

void update_tab(Doc* d)
{
	if (!d->tabLabel) return;
	if (GdkPixbuf* pb = doc_state_icon(d)) gtk_image_set_from_pixbuf(GTK_IMAGE(d->tabIcon), pb);
	gtk_label_set_text(GTK_LABEL(d->tabLabel), doc_title(d).c_str());
	gtk_widget_set_tooltip_text(d->tabBox, d->path.empty() ? doc_title(d).c_str() : d->path.c_str());
	doclist_refresh();
}

void update_title()
{
	Doc* d = current_doc();
	if (!d || !app.win) return;
	std::string t = (doc_modified(d) ? "*" : "") + (d->path.empty() ? doc_title(d) : d->path) + " - " APP_NAME;
	gtk_window_set_title(GTK_WINDOW(app.win), t.c_str());
	doclist_refresh();   // the active document (or view) changed
}

void update_status()
{
	Doc* d = current_doc();
	if (!d || !app.status[0]) return;
	GtkWidget* s = d->sci;
	const LangInfo* li = lang_info(d->lang);
	if (is_udl(d->lang)) gtk_label_set_text(GTK_LABEL(app.status[0]), ("User Defined language file - " + d->lang.substr(4)).c_str());
	else gtk_label_set_text(GTK_LABEL(app.status[0]), li ? li->longName : "Normal text file");
	gtk_widget_set_tooltip_text(app.status[0], nullptr);   // a plugin's NPPM_SETSTATUSBAR text sets one
	std::string l1 = "length : " + fmt_num(SS(s, SCI_GETLENGTH)) + "    lines : " + fmt_num(SS(s, SCI_GETLINECOUNT));
	gtk_label_set_text(GTK_LABEL(app.status[1]), l1.c_str());
	sptr_t pos = SS(s, SCI_GETCURRENTPOS);
	sptr_t line = SS(s, SCI_LINEFROMPOSITION, pos);
	std::string l2 = "Ln : " + fmt_num(line + 1) + "    Col : " + fmt_num(SS(s, SCI_GETCOLUMN, pos) + 1);
	sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
	if (SS(s, SCI_GETSELECTIONS) > 1) {
		sptr_t chars = 0;
		int n = (int)SS(s, SCI_GETSELECTIONS);
		for (int i = 0; i < n; ++i) chars += SS(s, SCI_COUNTCHARACTERS, SS(s, SCI_GETSELECTIONNSTART, i), SS(s, SCI_GETSELECTIONNEND, i));
		l2 += "    Sel : " + std::to_string(n) + " | " + fmt_num(chars);
	} else if (a != b) {
		sptr_t lines = SS(s, SCI_LINEFROMPOSITION, b) - SS(s, SCI_LINEFROMPOSITION, a) + 1;
		l2 += "    Sel : " + fmt_num(SS(s, SCI_COUNTCHARACTERS, a, b)) + " | " + fmt_num(lines);
	} else {
		l2 += "    Pos : " + fmt_num(pos + 1);
	}
	gtk_label_set_text(GTK_LABEL(app.status[2]), l2.c_str());
	static const char* eols[] = {"Windows (CR LF)", "Macintosh (CR)", "Unix (LF)"};
	gtk_label_set_text(GTK_LABEL(app.status[3]), eols[SS(s, SCI_GETEOLMODE) % 3]);
	gtk_label_set_text(GTK_LABEL(app.status[4]), enc_name(d->enc));
	gtk_label_set_text(GTK_LABEL(app.status[5]), SS(s, SCI_GETOVERTYPE) ? "OVR" : "INS");
	// zoom: Scintilla adds points to every font size; shown against the default size
	int base = std::max(1, (int)SS(s, SCI_STYLEGETSIZE, STYLE_DEFAULT));
	int pct = std::max(1, (base + (int)SS(s, SCI_GETZOOM)) * 100 / base);
	gtk_label_set_text(GTK_LABEL(app.status[6]), (std::to_string(pct) + "%").c_str());
}

static void sync_doc_menus(Doc* d)
{
	app.syncing = true;
	auto it = app.encItems.find(d->enc);
	if (it != app.encItems.end()) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), TRUE);
	auto ro = app.checks.find("readonly");
	if (ro != app.checks.end()) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(ro->second), SS(d->sci, SCI_GETREADONLY) != 0);
	app.syncing = false;
}

static int next_new_num()
{
	std::vector<Doc*> docs = all_docs();
	for (int n = 1;; ++n) {
		bool used = false;
		for (Doc* d : docs)
			if (d->path.empty() && d->newNum == n) used = true;
		if (!used) return n;
	}
}

static bool close_doc(Doc* d, bool prompt = true);
static void restart_snapshot_timer();
static void tab_menu(Doc* d, GdkEvent* ev);

// a tab closed by the user (close button, middle-click, File > Close...): with Preferences >
// General > "Exit when the last tab is closed", closing the only document exits
static bool close_tab(Doc* d)
{
	bool last = all_docs().size() == 1;
	if (!close_doc(d)) return false;
	// closed once the current event (menu, key, click) is over: it still uses the window
	if (last && app.set.exitLastTab && !app.quitting)
		g_idle_add([](gpointer) -> gboolean { if (app.win) gtk_window_close(GTK_WINDOW(app.win)); return G_SOURCE_REMOVE; }, nullptr);
	return true;
}

static void build_tab(Doc* d)
{
	GtkWidget* ev = gtk_event_box_new();
	gtk_event_box_set_visible_window(GTK_EVENT_BOX(ev), FALSE);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	d->tabIcon = gtk_image_new();
	d->tabLabel = gtk_label_new("");
	GtkWidget* close = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_MENU);
	gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
	gtk_widget_set_focus_on_click(close, FALSE);
	gtk_style_context_add_class(gtk_widget_get_style_context(close), "npp-tab-close");
	gtk_widget_set_tooltip_text(close, "Close");
	g_signal_connect(close, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { close_tab(static_cast<Doc*>(p)); }), d);
	gtk_box_pack_start(GTK_BOX(box), d->tabIcon, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), d->tabLabel, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), close, FALSE, FALSE, 0);
	gtk_container_add(GTK_CONTAINER(ev), box);
	g_signal_connect(ev, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* e, gpointer p) -> gboolean {
		Doc* d = static_cast<Doc*>(p);
		if (e->type == GDK_BUTTON_PRESS && e->button == 2) { close_tab(d); return TRUE; }
		if (e->type == GDK_BUTTON_PRESS && e->button == 3) { switch_to(d); tab_menu(d, (GdkEvent*)e); return TRUE; }
		return FALSE;
	}), d);
	gtk_widget_show_all(ev);
	d->tabBox = ev;
}

static void show_sub_view(bool show)
{
	GtkWidget* nb = app.views[1];
	if (show == (bool)gtk_widget_get_visible(nb)) return;
	gtk_widget_set_visible(nb, show);
	if (show) {   // split the editor area in half
		GtkAllocation al;
		gtk_widget_get_allocation(app.viewPaned, &al);
		if (al.width > 1) gtk_paned_set_position(GTK_PANED(app.viewPaned), al.width / 2);
	}
}

// A tab with a new editor in view v; the editor shows a new empty document unless `shareDocOf`
// is given (clone: same document as that tab).
static Doc* make_doc(int v, Doc* shareDocOf)
{
	static int lastBufId = 0;
	Doc* d = new Doc;
	d->bufId = shareDocOf ? shareDocOf->bufId : ++lastBufId;   // a clone is the same buffer
	d->sci = scintilla_new();
	g_object_set_data(G_OBJECT(d->sci), "doc", d);
	d->newNum = shareDocOf ? shareDocOf->newNum : next_new_num();
	d->title = shareDocOf ? shareDocOf->title : "";
	if (shareDocOf) SS(d->sci, SCI_SETDOCPOINTER, 0, SS(shareDocOf->sci, SCI_GETDOCPOINTER));
	// a clone shares the document: keep its line ending (setup_editor sets the new-document default)
	sptr_t sharedEol = shareDocOf ? SS(shareDocOf->sci, SCI_GETEOLMODE) : -1;
	setup_editor(d);
	if (sharedEol >= 0) SS(d->sci, SCI_SETEOLMODE, sharedEol);
	plugins_setup_doc(d);
	build_tab(d);
	GtkWidget* nb = view_notebook(v);
	if (v == 1) show_sub_view(true);
	int idx = gtk_notebook_append_page(GTK_NOTEBOOK(nb), d->sci, d->tabBox);
	gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(nb), d->sci, TRUE);
	gtk_widget_show(d->sci);
	// the editor that gets the keyboard focus makes its view the active one
	g_signal_connect(d->sci, "focus-in-event", G_CALLBACK(+[](GtkWidget* w, GdkEvent*, gpointer) -> gboolean {
		Doc* x = doc_of(w);
		if (x && doc_view(x) != app.activeView) {
			app.activeView = doc_view(x);
			view_activated();
		}
		return FALSE;
	}), nullptr);
	if (shareDocOf) {
		d->path = shareDocOf->path;
		d->enc = shareDocOf->enc;
		d->encDirty = shareDocOf->encDirty;
		d->mtime = shareDocOf->mtime;
		apply_language(d, shareDocOf->lang);
		update_number_margin(d, true);
	} else {
		// Preferences > New Document > Default language
		std::string nl = lang_info(app.set.newLang) ? app.set.newLang : "normal";
		apply_language(d, nl);
		d->langDefault = nl != "normal";
		apply_change_history(d);
	}
	app.activeView = v;
	gtk_notebook_set_current_page(GTK_NOTEBOOK(nb), idx);
	update_tab(d);
	update_title();
	return d;
}

Doc* new_doc() { return make_doc(active_view(), nullptr); }

static void load_into(Doc* d, const char* buf, gsize len)
{
	Enc enc;
	std::string text = decode_bytes(buf, len, enc);
	d->enc = enc;
	d->encDirty = false;
	GtkWidget* s = d->sci;
	bool ro = SS(s, SCI_GETREADONLY);
	SS(s, SCI_SETREADONLY, 0);
	SS(s, SCI_SETCHANGEHISTORY, SC_CHANGE_HISTORY_DISABLED);
	SS(s, SCI_SETUNDOCOLLECTION, 0);
	SS(s, SCI_CLEARALL);
	SS(s, SCI_MARKERDELETEALL, -1);
	SS(s, SCI_APPENDTEXT, text.size(), (sptr_t)text.data());
	SS(s, SCI_SETUNDOCOLLECTION, 1);
	SS(s, SCI_EMPTYUNDOBUFFER);
	SS(s, SCI_SETSAVEPOINT);
	gsize crlf = 0, lf = 0, cr = 0, n = std::min<gsize>(text.size(), 4 << 20);
	for (gsize i = 0; i < n; ++i) {
		if (text[i] == '\r') { if (i + 1 < n && text[i + 1] == '\n') { ++crlf; ++i; } else ++cr; }
		else if (text[i] == '\n') ++lf;
	}
	int mode = SC_EOL_LF;
	if (crlf > lf && crlf >= cr) mode = SC_EOL_CRLF;
	else if (cr > lf && cr > crlf) mode = SC_EOL_CR;
	SS(s, SCI_SETEOLMODE, mode);
	apply_change_history(d);
	SS(s, SCI_SETREADONLY, ro);
	SS(s, SCI_GOTOPOS, 0);
	update_number_margin(d, true);
}

static void rebuild_recent_menu();
static void set_check(const char* key, bool on);

static void add_recent(const std::string& p)
{
	push_history(app.set.recent, p, 15);
	rebuild_recent_menu();
}

static std::string abs_path(const std::string& p)
{
	char buf[PATH_MAX];
	if (realpath(p.c_str(), buf)) return buf;
	gchar* c = g_canonicalize_filename(p.c_str(), nullptr);
	std::string r = c;
	g_free(c);
	return r;
}

Doc* open_file(const std::string& rawPath, bool reportErrors)
{
	std::string path = abs_path(rawPath);
	for (Doc* d : all_docs())
		if (d->path == path) { switch_to(d); return d; }
	if (g_file_test(path.c_str(), G_FILE_TEST_IS_DIR)) {
		if (reportErrors) error_box(path + " is a directory.");
		return nullptr;
	}
	bool exists = g_file_test(path.c_str(), G_FILE_TEST_EXISTS);
	if (!exists && !reportErrors) return nullptr;
	if (!exists && ask("\"" + path + "\" doesn't exist. Create it?", false) != GTK_RESPONSE_YES) return nullptr;

	// Preferences > Performance: the warning for huge files
	struct stat fst;
	if (exists && stat(path.c_str(), &fst) == 0 && fst.st_size >= ((gint64)2 << 30) && !app.set.suppress2GB && reportErrors &&
	    ask("Opening a huge file of 2GB+ could take several minutes.\nDo you want to open it?", false) != GTK_RESPONSE_YES)
		return nullptr;
	gchar* buf = nullptr;
	gsize len = 0;
	GError* err = nullptr;
	if (exists && !g_file_get_contents(path.c_str(), &buf, &len, &err)) {
		if (reportErrors) error_box("Cannot open file \"" + path + "\":\n" + (err ? err->message : ""));
		g_clear_error(&err);
		return nullptr;
	}
	if (!exists) {
		FILE* f = fopen(path.c_str(), "wb");
		if (f) fclose(f);
		else { error_box("Cannot create \"" + path + "\": " + strerror(errno)); return nullptr; }
	}
	Doc* d = current_doc();
	if (!(d && d->path.empty() && !doc_modified(d) && SS(d->sci, SCI_GETLENGTH) == 0)) d = new_doc();
	plugins_notify(PEv::FileBeforeOpen, d);
	load_into(d, buf ? buf : "", len);
	d->path = path;
	d->mtime = file_mtime(path);
	d->diskMissing = false;
	// Preferences > Performance > Large File Restriction: no syntax highlighting (and the restricted features)
	d->large = app.set.largeRestrict && (gint64)len >= (gint64)app.set.largeMB * 1024 * 1024;
	apply_language(d, d->large ? "normal" : detect_language(path, buf ? buf : "", len));
	d->langDefault = false;
	d->title.clear();
	if (d->large && app.set.largeNoWrap && app.set.wordWrap) set_check("wrap", false);
	g_free(buf);
	if (access(path.c_str(), W_OK) != 0) {
		SS(d->sci, SCI_SETREADONLY, 1);
	}
	update_tab(d);
	switch_to(d);
	update_title();
	sync_doc_menus(d);
	add_recent(path);
	plugins_notify(PEv::FileOpened, d);
	// the tab became current before its file was loaded; tell plugins again now it has a path
	if (d == current_doc()) plugins_notify(PEv::BufferActivated, d);
	return d;
}

static bool reload_doc(Doc* d)
{
	if (d->path.empty()) return false;
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(d->path.c_str(), &buf, &len, nullptr)) return false;
	sptr_t pos = SS(d->sci, SCI_GETCURRENTPOS), first = SS(d->sci, SCI_GETFIRSTVISIBLELINE);
	load_into(d, buf, len);
	g_free(buf);
	d->mtime = file_mtime(d->path);
	SS(d->sci, SCI_COLOURISE, 0, -1);
	SS(d->sci, SCI_GOTOPOS, std::min(pos, SS(d->sci, SCI_GETLENGTH)));
	SS(d->sci, SCI_SETFIRSTVISIBLELINE, first);
	update_tab(d);
	update_title();
	update_status();
	sync_clone(d);
	return true;
}

// where the Open and Save As dialogs start (Preferences > General > Default directory)
static std::string dialog_start_dir(Doc* d)
{
	auto isdir = [](const std::string& p) { return !p.empty() && g_file_test(p.c_str(), G_FILE_TEST_IS_DIR); };
	if (app.set.dialogDir == 2 && isdir(app.set.dialogFolder)) return app.set.dialogFolder;
	if (app.set.dialogDir == 1 && isdir(app.set.lastDialogDir)) return app.set.lastDialogDir;
	if (d && !d->path.empty()) return dirname_of(d->path);
	return "";
}

static void remember_dialog_dir(const std::string& file)
{
	if (!file.empty()) app.set.lastDialogDir = dirname_of(file);
}

static std::string choose_save_path(Doc* d, const char* title)
{
	GtkWidget* dlg = gtk_file_chooser_dialog_new(title, GTK_WINDOW(app.win), GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancel", GTK_RESPONSE_CANCEL,
	                                             "_Save", GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
	if (!d->path.empty()) {
		gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(dlg), d->path.c_str());
	} else {
		// a new document is saved in Documents (the XDG documents folder, else ~/Documents), else the home folder
		std::string dir = g_get_home_dir();
		const char* xdgDocs = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
		std::string docs = std::string(g_get_home_dir()) + "/Documents";
		if (xdgDocs && g_file_test(xdgDocs, G_FILE_TEST_IS_DIR)) dir = xdgDocs;
		else if (g_file_test(docs.c_str(), G_FILE_TEST_IS_DIR)) dir = docs;
		if (app.set.dialogDir != 0 && !dialog_start_dir(nullptr).empty()) dir = dialog_start_dir(nullptr);
		gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), dir.c_str());
		gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), doc_title(d).c_str());
	}
	std::string res;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
		gchar* f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
		if (f) res = f;
		g_free(f);
		remember_dialog_dir(res);
	}
	gtk_widget_destroy(dlg);
	return res;
}

static bool write_bytes(const std::string& path, const std::string& data, int& err)
{
	FILE* f = fopen(path.c_str(), "wb");
	if (!f) { err = errno; return false; }
	bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
	if (!ok) err = errno;
	if (fclose(f) != 0 && ok) { ok = false; err = errno; }
	return ok;
}

static bool write_as_admin(const std::string& path, const std::string& data)
{
	gchar* tmp = nullptr;
	int fd = g_file_open_tmp("npp-XXXXXX", &tmp, nullptr);
	if (fd < 0) return false;
	close(fd);
	int e = 0;
	bool ok = write_bytes(tmp, data, e);
	if (ok) {
		const gchar* argv[] = {"pkexec", "/bin/cp", tmp, path.c_str(), nullptr};
		gint status = 1;
		ok = g_spawn_sync(nullptr, (gchar**)argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr, &status, nullptr) &&
		     g_spawn_check_wait_status(status, nullptr);
	}
	unlink(tmp);
	g_free(tmp);
	return ok;
}

bool save_doc(Doc* d, bool saveAs)
{
	std::string path = d->path;
	if (path.empty() || saveAs) {
		path = choose_save_path(d, "Save As");
		if (path.empty()) return false;
	}
	plugins_notify(PEv::FileBeforeSave, d);   // plugins may still edit the text (e.g. EditorConfig trims whitespace)
	std::string out;
	const char* t = (const char*)SS(d->sci, SCI_GETCHARACTERPOINTER);
	if (!encode_text(t, SS(d->sci, SCI_GETLENGTH), d->enc, out)) {
		error_box(std::string("The text cannot be converted to ") + enc_name(d->enc) + ".");
		return false;
	}
	int err = 0;
	if (!write_bytes(path, out, err)) {
		if (err == EACCES || err == EPERM) {
			if (ask("Permission denied writing \"" + path + "\".\n\nSave it as administrator?", false, GTK_MESSAGE_WARNING) != GTK_RESPONSE_YES)
				return false;
			if (!write_as_admin(path, out)) { error_box("Saving as administrator failed."); return false; }
		} else {
			error_box("Cannot save \"" + path + "\":\n" + strerror(err));
			return false;
		}
	}
	bool renamed = path != d->path;
	d->path = abs_path(path);
	SS(d->sci, SCI_SETSAVEPOINT);
	d->encDirty = false;
	d->mtime = file_mtime(d->path);
	d->diskMissing = false;
	if (renamed) {
		// a new document's language follows the file name, unless it was chosen in the Language menu
		if (d->lang == "normal" || d->langDefault) {
			std::string l = detect_language(d->path, t, std::min<gsize>(SS(d->sci, SCI_GETLENGTH), 200));
			if (l != "normal" && l != d->lang) apply_language(d, l);
		}
		add_recent(d->path);
	}
	d->langDefault = false;
	update_tab(d);
	update_title();
	if (d->path == app.theme.path) {
		load_current_theme();
		apply_theme_all();
	}
	// saved: its session snapshot backup is no longer needed
	remove_backup(d);
	remove_backup(clone_of(d));
	sync_clone(d);
	plugins_notify(PEv::FileSaved, d);
	return true;
}

static bool close_doc(Doc* d, bool prompt)
{
	Doc* clone = clone_of(d);
	// a cloned document stays open in the other view, so there is nothing to save yet
	if (prompt && !clone && doc_modified(d)) {
		switch_to(d);
		int r = ask("Save file \"" + (d->path.empty() ? doc_title(d) : d->path) + "\" ?", true);
		if (r == GTK_RESPONSE_CANCEL) return false;
		if (r == GTK_RESPONSE_YES && !save_doc(d, false)) return false;
	}
	if (!d->path.empty() && !clone) push_history(app.closedStack, d->path, 30);
	// the session snapshot backup goes with the tab (a clone takes it over); kept when quitting
	if (clone && clone->backupPath.empty()) { clone->backupPath = d->backupPath; d->backupPath.clear(); }
	if (!app.quitting) remove_backup(d);
	if (app.recordingSci == d->sci) app.recordingSci = nullptr;
	plugins_notify(PEv::FileBeforeClose, d);
	GtkWidget* nb = view_notebook(doc_view(d));
	int idx = gtk_notebook_page_num(GTK_NOTEBOOK(nb), d->sci);
	if (idx >= 0) gtk_notebook_remove_page(GTK_NOTEBOOK(nb), idx);
	plugins_notify(PEv::FileClosed, d);   // no longer a tab, so plugins can't look the buffer up any more
	delete d;
	if (!app.quitting) {
		if (view_docs(1).empty()) {
			show_sub_view(false);
			app.activeView = 0;
		}
		if (view_docs(0).empty()) {
			// like Notepad++: the remaining view's tabs fill the window
			for (Doc* x : view_docs(1)) move_to_other_view(x);
			if (view_docs(0).empty()) new_doc();
		}
		if (Doc* c = current_doc()) switch_to(c);
	}
	return true;
}

void move_to_other_view(Doc* d)
{
	int from = doc_view(d), to = 1 - from;
	if (Doc* c = clone_of(d); c && doc_view(c) == to) {   // already shown there: just close this tab
		close_doc(d, false);
		switch_to(c);
		return;
	}
	GtkWidget* src = view_notebook(from);
	GtkWidget* dst = view_notebook(to);
	g_object_ref(d->sci);
	g_object_ref(d->tabBox);
	gtk_container_remove(GTK_CONTAINER(src), d->sci);
	if (to == 1) show_sub_view(true);
	int idx = gtk_notebook_append_page(GTK_NOTEBOOK(dst), d->sci, d->tabBox);
	gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(dst), d->sci, TRUE);
	g_object_unref(d->tabBox);
	g_object_unref(d->sci);
	gtk_notebook_set_current_page(GTK_NOTEBOOK(dst), idx);
	if (view_docs(1).empty()) show_sub_view(false);
	if (view_docs(0).empty()) {   // the main view must not be left empty while the sub view has tabs
		app.activeView = 1;
		for (Doc* x : view_docs(1)) move_to_other_view(x);
		return;
	}
	switch_to(d);
}

Doc* clone_to_other_view(Doc* d)
{
	int to = 1 - doc_view(d);
	if (Doc* c = clone_of(d); c && doc_view(c) == to) { switch_to(c); return c; }
	Doc* c = make_doc(to, d);
	SS(c->sci, SCI_GOTOPOS, SS(d->sci, SCI_GETCURRENTPOS));
	SS(c->sci, SCI_SETFIRSTVISIBLELINE, SS(d->sci, SCI_GETFIRSTVISIBLELINE));
	switch_to(c);
	return c;
}

void switch_to_other_view()
{
	if (Doc* d = view_current(1 - active_view())) switch_to(d);
}

// Synchronized scrolling: the other view follows the scroll movement of this one (each view keeps
// its own offset, as in Notepad++).
void sync_scroll(Doc* d)
{
	static bool busy = false;
	static sptr_t lastLine[2] = {-1, -1}, lastX[2] = {-1, -1};
	if (busy || (!app.syncScrollV && !app.syncScrollH)) return;
	int v = doc_view(d);
	if (view_current(v) != d) return;
	Doc* o = view_current(1 - v);
	sptr_t line = SS(d->sci, SCI_GETFIRSTVISIBLELINE), x = SS(d->sci, SCI_GETXOFFSET);
	if (o && lastLine[v] >= 0) {
		busy = true;
		if (app.syncScrollV && line != lastLine[v]) SS(o->sci, SCI_LINESCROLL, 0, line - lastLine[v]);
		if (app.syncScrollH && x != lastX[v]) SS(o->sci, SCI_SETXOFFSET, std::max<sptr_t>(0, SS(o->sci, SCI_GETXOFFSET) + x - lastX[v]));
		busy = false;
	}
	lastLine[v] = line;
	lastX[v] = x;
	if (o) {
		lastLine[1 - v] = SS(o->sci, SCI_GETFIRSTVISIBLELINE);
		lastX[1 - v] = SS(o->sci, SCI_GETXOFFSET);
	}
}

// The other view became the active one (focus moved there)
static void view_activated()
{
	Doc* d = current_doc();
	if (!d) return;
	update_title();
	update_status();
	sync_doc_menus(d);
	plugins_notify(PEv::BufferActivated, d);
}

// ================================================================ commands
static Doc* cur() { return current_doc(); }
static GtkWidget* csci() { Doc* d = cur(); return d ? d->sci : nullptr; }
static void sci_cmd(unsigned m) { if (GtkWidget* s = csci()) SS(s, m); }

static void cmd_open()
{
	GtkWidget* dlg = gtk_file_chooser_dialog_new("Open", GTK_WINDOW(app.win), GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel", GTK_RESPONSE_CANCEL,
	                                             "_Open", GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dlg), TRUE);
	std::string start = dialog_start_dir(cur());
	if (!start.empty()) gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), start.c_str());
	std::vector<std::string> files;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
		GSList* l = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(dlg));
		for (GSList* i = l; i; i = i->next) { files.push_back((char*)i->data); g_free(i->data); }
		g_slist_free(l);
	}
	if (!files.empty()) remember_dialog_dir(files[0]);
	gtk_widget_destroy(dlg);
	for (auto& f : files) open_file(f);
}

static void cmd_save_all()
{
	for (Doc* d : all_docs())
		if (doc_modified(d)) { switch_to(d); if (!save_doc(d, false)) break; }
}

static void cmd_save_copy()
{
	Doc* d = cur();
	std::string p = choose_save_path(d, "Save a Copy As");
	if (p.empty()) return;
	std::string out;
	int err = 0;
	if (!encode_text((const char*)SS(d->sci, SCI_GETCHARACTERPOINTER), SS(d->sci, SCI_GETLENGTH), d->enc, out) || !write_bytes(p, out, err))
		error_box("Cannot save \"" + p + "\": " + strerror(err));
}

static void cmd_close_all(bool exceptCurrent)
{
	Doc* keep = exceptCurrent ? cur() : nullptr;
	for (Doc* d : all_docs())
		if (d != keep && !close_doc(d)) return;
}

static void cmd_reload()
{
	Doc* d = cur();
	if (!d || d->path.empty()) return;
	if (doc_modified(d) && ask("Are you sure you want to reload the current file and lose the changes made in " APP_NAME "?", false) != GTK_RESPONSE_YES)
		return;
	reload_doc(d);
}

static void cmd_trash()
{
	Doc* d = cur();
	if (!d || d->path.empty()) return;
	if (ask("Move \"" + d->path + "\" to the Trash?", false) != GTK_RESPONSE_YES) return;
	GFile* f = g_file_new_for_path(d->path.c_str());
	GError* e = nullptr;
	if (g_file_trash(f, nullptr, &e)) close_doc(d, false);
	else error_box(std::string("Cannot move the file to the Trash: ") + (e ? e->message : ""));
	g_clear_error(&e);
	g_object_unref(f);
}

// File > Rename: a file on disk is moved to the chosen name (the tab follows); a new document's
// tab gets the name (as Notepad++)
static bool rename_tab(Doc* d)
{
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Rename Current Tab", GTK_WINDOW(app.win), GTK_DIALOG_MODAL, "_Cancel", GTK_RESPONSE_CANCEL,
	                                             "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new("New name:"), FALSE, FALSE, 0);
	GtkWidget* entry = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(entry), doc_title(d).c_str());
	gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
	gtk_entry_set_width_chars(GTK_ENTRY(entry), 32);
	gtk_box_pack_start(GTK_BOX(box), entry, TRUE, TRUE, 0);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box);
	gtk_widget_show_all(dlg);
	bool done = false;
	while (!done && gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		std::string name = gtk_entry_get_text(GTK_ENTRY(entry));
		name.erase(0, name.find_first_not_of(" \t"));
		name.erase(name.find_last_not_of(" \t") + 1);
		if (name.empty() || name.find('/') != std::string::npos) { error_box("The name can't be empty or contain \"/\"."); continue; }
		if (name == doc_title(d)) break;
		bool taken = false;
		for (Doc* x : all_docs())
			if (x != d && x != clone_of(d) && doc_title(x) == name) taken = true;
		if (taken) { error_box("Another tab is already named \"" + name + "\"."); continue; }
		plugins_notify(PEv::FileBeforeRename, d);
		d->title = name;
		if (Doc* c = clone_of(d)) { c->title = name; update_tab(c); }
		update_tab(d);
		update_title();
		plugins_notify(PEv::FileRenamed, d);
		done = true;
	}
	gtk_widget_destroy(dlg);
	return done;
}

static void cmd_rename()
{
	Doc* d = cur();
	if (!d) return;
	if (d->path.empty()) { rename_tab(d); return; }
	if (!g_file_test(d->path.c_str(), G_FILE_TEST_EXISTS)) {
		error_box("\"" + d->path + "\" no longer exists. Use Save As to save it under a new name.");
		return;
	}
	GtkWidget* dlg = gtk_file_chooser_dialog_new("Rename", GTK_WINDOW(app.win), GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancel", GTK_RESPONSE_CANCEL,
	                                             "_Rename", GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
	gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(dlg), d->path.c_str());
	std::string np;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
		gchar* f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
		if (f) np = abs_path(f);
		g_free(f);
	}
	gtk_widget_destroy(dlg);
	if (np.empty() || np == d->path) return;
	for (Doc* x : all_docs())
		if (x->path == np) { error_box("\"" + np + "\" is open in another tab. Close it first."); return; }
	plugins_notify(PEv::FileBeforeRename, d);
	GFile* src = g_file_new_for_path(d->path.c_str());
	GFile* dst = g_file_new_for_path(np.c_str());
	GError* e = nullptr;
	// the dialog has already asked before replacing an existing file
	bool ok = g_file_move(src, dst, (GFileCopyFlags)(G_FILE_COPY_OVERWRITE | G_FILE_COPY_ALL_METADATA), nullptr, nullptr, nullptr, &e);
	g_object_unref(src);
	g_object_unref(dst);
	if (!ok) {
		error_box("Cannot rename \"" + d->path + "\":\n" + (e ? e->message : ""));
		g_clear_error(&e);
		plugins_notify(PEv::FileRenameCancel, d);
		return;
	}
	std::string oldExt = d->path.substr(d->path.find_last_of("/.") == std::string::npos ? d->path.size() : d->path.find_last_of("/."));
	d->path = np;
	d->mtime = file_mtime(np);
	d->diskMissing = false;
	// another extension: the language follows it, unless it was chosen in the Language menu
	std::string newExt = np.substr(np.find_last_of("/.") == std::string::npos ? np.size() : np.find_last_of("/."));
	if (newExt != oldExt && !d->large) {
		const char* t = (const char*)SS(d->sci, SCI_GETCHARACTERPOINTER);
		std::string l = detect_language(np, t, std::min<gsize>(SS(d->sci, SCI_GETLENGTH), 200));
		if (l != d->lang) { apply_language(d, l); doc_lang_changed(d); }
	}
	add_recent(np);
	sync_clone(d);
	update_tab(d);
	update_title();
	plugins_notify(PEv::FileRenamed, d);
}

// Edit > Multi-select All / Next (as Notepad++): adds the occurrences of the selection, or of the
// word at the caret, as more selections. `flags`: SCFIND_MATCHCASE and/or SCFIND_WHOLEWORD.
static int g_multiSelectFlags = 0;
static void cmd_multiselect(bool all, int flags)
{
	Doc* d = cur();
	if (!d) return;
	GtkWidget* s = d->sci;
	g_multiSelectFlags = flags;
	if (all && SS(s, SCI_GETSELECTIONSTART) == SS(s, SCI_GETSELECTIONEND)) {
		// an empty main selection would make SCI_MULTIPLESELECTADDEACH loop: select the word first
		sptr_t p = SS(s, SCI_GETCURRENTPOS);
		sptr_t a = SS(s, SCI_WORDSTARTPOSITION, p, 1), b = SS(s, SCI_WORDENDPOSITION, p, 1);
		if (a == b) return;
		SS(s, SCI_SETSEL, a, b);
	}
	SS(s, SCI_TARGETWHOLEDOCUMENT);
	SS(s, SCI_SETSEARCHFLAGS, flags);
	SS(s, all ? SCI_MULTIPLESELECTADDEACH : SCI_MULTIPLESELECTADDNEXT);
	SS(s, SCI_SCROLLRANGE, SS(s, SCI_GETSELECTIONNCARET, SS(s, SCI_GETMAINSELECTION)), SS(s, SCI_GETSELECTIONNANCHOR, SS(s, SCI_GETMAINSELECTION)));
}

static void cmd_multiselect_undo()
{
	Doc* d = cur();
	if (!d) return;
	sptr_t n = SS(d->sci, SCI_GETSELECTIONS);
	if (n > 1) SS(d->sci, SCI_DROPSELECTIONN, n - 1);
}

static void cmd_multiselect_skip()
{
	Doc* d = cur();
	if (!d) return;
	GtkWidget* s = d->sci;
	SS(s, SCI_TARGETWHOLEDOCUMENT);
	SS(s, SCI_SETSEARCHFLAGS, g_multiSelectFlags);   // as the last Multi-select command
	SS(s, SCI_MULTIPLESELECTADDNEXT);
	sptr_t n = SS(s, SCI_GETSELECTIONS);
	if (n > 1) SS(s, SCI_DROPSELECTIONN, n - 2);
	SS(s, SCI_SCROLLRANGE, SS(s, SCI_GETSELECTIONNCARET, SS(s, SCI_GETMAINSELECTION)), SS(s, SCI_GETSELECTIONNANCHOR, SS(s, SCI_GETMAINSELECTION)));
}

static void cmd_open_folder()
{
	Doc* d = cur();
	if (!d || d->path.empty()) return;
	gchar* uri = g_filename_to_uri(dirname_of(d->path).c_str(), nullptr, nullptr);
	if (uri) g_app_info_launch_default_for_uri(uri, nullptr, nullptr);
	g_free(uri);
}

void open_terminal_in(const std::string& dir)
{
	const char* terms[] = {"x-terminal-emulator", "gnome-terminal", "konsole", "xfce4-terminal", "xterm"};
	for (const char* t : terms) {
		gchar* p = g_find_program_in_path(t);
		if (!p) continue;
		const gchar* argv[] = {p, nullptr};
		g_spawn_async(dir.c_str(), (gchar**)argv, nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, nullptr, nullptr);
		g_free(p);
		return;
	}
	error_box("No terminal emulator found.");
}

static void cmd_open_terminal()
{
	Doc* d = cur();
	open_terminal_in(d && !d->path.empty() ? dirname_of(d->path) : g_get_home_dir());
}

static void copy_to_clipboard(const std::string& s)
{
	gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), s.c_str(), -1);
}

void copy_text(const std::string& s) { copy_to_clipboard(s); }
bool doc_close(Doc* d) { return close_tab(d); }
void doc_tab_menu(Doc* d, GdkEvent* ev) { tab_menu(d, ev); }

static void set_readonly(bool on)
{
	Doc* d = cur();
	if (!d) return;
	SS(d->sci, SCI_SETREADONLY, on);
	update_tab(d);
}

static void set_eol(int mode)
{
	GtkWidget* s = csci();
	SS(s, SCI_CONVERTEOLS, mode);
	SS(s, SCI_SETEOLMODE, mode);
	update_status();
}

static void set_encoding(Enc e)
{
	Doc* d = cur();
	if (!d || d->enc == e) return;
	d->enc = e;
	d->encDirty = true;
	update_tab(d);
	update_title();
	update_status();
	sync_clone(d);
}

static void for_all_views() { for (Doc* d : all_docs()) apply_view(d); }

static void macro_start()
{
	GtkWidget* s = csci();
	if (app.recordingSci) { SS(app.recordingSci, SCI_STOPRECORD); app.recordingSci = nullptr; return; }
	app.macro.clear();
	app.recordingSci = s;
	SS(s, SCI_STARTRECORD);
	gtk_window_set_title(GTK_WINDOW(app.win), "Recording macro... - " APP_NAME);
}

static void macro_stop()
{
	if (!app.recordingSci) return;
	SS(app.recordingSci, SCI_STOPRECORD);
	app.recordingSci = nullptr;
	update_title();
}

static void macro_play_once(GtkWidget* s)
{
	for (const auto& st : app.macro) SS(s, st.msg, st.wp, st.hasStr ? (sptr_t)st.str.c_str() : st.lp);
}

// Macro > Save Current Recorded Macro: named macros (with an optional shortcut) in ~/.lexpad/macros.ini
struct SavedMacro { std::string name, accel; std::vector<MacroStep> steps; };
static std::vector<SavedMacro> g_macros;

static void macro_save();

static void play_steps(GtkWidget* s, const std::vector<MacroStep>& steps)
{
	for (const auto& st : steps) SS(s, st.msg, st.wp, st.hasStr ? (sptr_t)st.str.c_str() : st.lp);
}

static void load_macros()
{
	g_macros.clear();
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, cfg_file("macros.ini").c_str(), G_KEY_FILE_NONE, nullptr)) {
		int n = g_key_file_get_integer(kf, "Macros", "count", nullptr);
		for (int i = 0; i < n; ++i) {
			std::string g = "Macro" + std::to_string(i);
			SavedMacro m;
			gchar* name = g_key_file_get_string(kf, g.c_str(), "name", nullptr);
			gchar* acc = g_key_file_get_string(kf, g.c_str(), "shortcut", nullptr);
			gsize ns = 0;
			gchar** steps = g_key_file_get_string_list(kf, g.c_str(), "steps", &ns, nullptr);
			if (name) m.name = name;
			if (acc) m.accel = acc;
			for (gsize k = 0; k < ns; ++k) {
				// "message wParam lParam [base64 text]"
				gchar** f = g_strsplit(steps[k], " ", 4);
				if (g_strv_length(f) >= 3) {
					MacroStep st{(unsigned)g_ascii_strtoull(f[0], nullptr, 10), (uptr_t)g_ascii_strtoull(f[1], nullptr, 10),
					             (sptr_t)g_ascii_strtoll(f[2], nullptr, 10), "", false};
					if (f[3]) {
						gsize len = 0;
						guchar* t = g_base64_decode(f[3], &len);
						st.str.assign(reinterpret_cast<const char*>(t), len);
						st.hasStr = true;
						g_free(t);
					}
					m.steps.push_back(st);
				}
				g_strfreev(f);
			}
			g_strfreev(steps);
			g_free(name);
			g_free(acc);
			if (!m.name.empty() && !m.steps.empty()) g_macros.push_back(std::move(m));
		}
	}
	g_key_file_free(kf);
}

static void save_macros()
{
	GKeyFile* kf = g_key_file_new();
	g_key_file_set_integer(kf, "Macros", "count", (gint)g_macros.size());
	for (size_t i = 0; i < g_macros.size(); ++i) {
		std::string g = "Macro" + std::to_string(i);
		const SavedMacro& m = g_macros[i];
		g_key_file_set_string(kf, g.c_str(), "name", m.name.c_str());
		g_key_file_set_string(kf, g.c_str(), "shortcut", m.accel.c_str());
		std::vector<std::string> lines;
		for (const auto& st : m.steps) {
			std::string l = std::to_string(st.msg) + " " + std::to_string(st.wp) + " " + std::to_string(st.hasStr ? 0 : st.lp);
			if (st.hasStr) {
				gchar* b = g_base64_encode(reinterpret_cast<const guchar*>(st.str.data()), st.str.size());
				l += std::string(" ") + b;
				g_free(b);
			}
			lines.push_back(l);
		}
		std::vector<const gchar*> p;
		for (auto& l : lines) p.push_back(l.c_str());
		g_key_file_set_string_list(kf, g.c_str(), "steps", p.data(), p.size());
	}
	g_key_file_save_to_file(kf, cfg_file("macros.ini").c_str(), nullptr);
	g_key_file_free(kf);
}

static void macro_play()
{
	macro_stop();
	GtkWidget* s = csci();
	if (app.macro.empty()) return;
	SS(s, SCI_BEGINUNDOACTION);
	macro_play_once(s);
	SS(s, SCI_ENDUNDOACTION);
}

static void macro_multi()
{
	macro_stop();
	if (app.macro.empty() && g_macros.empty()) { message_box("No macro has been recorded."); return; }
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Run a Macro Multiple Times", GTK_WINDOW(app.win), GTK_DIALOG_MODAL, "_Cancel", GTK_RESPONSE_CANCEL,
	                                             "_Run", GTK_RESPONSE_OK, NULL);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	// which macro: the current recording or a saved one
	GtkWidget* which = gtk_combo_box_text_new();
	if (!app.macro.empty()) gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(which), "-1", "Current recorded macro");
	for (size_t i = 0; i < g_macros.size(); ++i)
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(which), std::to_string(i).c_str(), g_macros[i].name.c_str());
	gtk_combo_box_set_active(GTK_COMBO_BOX(which), 0);
	gtk_box_pack_start(GTK_BOX(box), which, FALSE, FALSE, 0);
	GtkWidget* rbN = gtk_radio_button_new_with_label(nullptr, "Run");
	GtkWidget* spin = gtk_spin_button_new_with_range(1, 100000, 1);
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_box_pack_start(GTK_BOX(row), rbN, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), spin, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(row), gtk_label_new("times"), FALSE, FALSE, 0);
	GtkWidget* rbEnd = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(rbN), "Run until the end of file");
	gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), rbEnd, FALSE, FALSE, 0);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box);
	gtk_widget_show_all(dlg);
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		GtkWidget* s = csci();
		bool toEnd = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(rbEnd));
		int times = toEnd ? 1000000 : (int)gtk_spin_button_get_value(GTK_SPIN_BUTTON(spin));
		const char* id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(which));
		int mi = id ? atoi(id) : -1;
		const std::vector<MacroStep>& steps = mi >= 0 && mi < (int)g_macros.size() ? g_macros[(size_t)mi].steps : app.macro;
		SS(s, SCI_BEGINUNDOACTION);
		for (int i = 0; i < times; ++i) {
			sptr_t before = SS(s, SCI_GETCURRENTPOS), lenBefore = SS(s, SCI_GETLENGTH);
			play_steps(s, steps);
			if (toEnd) {
				sptr_t after = SS(s, SCI_GETCURRENTPOS);
				if ((after == before && SS(s, SCI_GETLENGTH) == lenBefore) || after >= SS(s, SCI_GETLENGTH)) break;
				if (SS(s, SCI_LINEFROMPOSITION, after) >= SS(s, SCI_GETLINECOUNT) - 1 && after == SS(s, SCI_GETLINEENDPOSITION, SS(s, SCI_GETLINECOUNT) - 1)) break;
			}
		}
		SS(s, SCI_ENDUNDOACTION);
	}
	gtk_widget_destroy(dlg);
}

static std::string subst_vars(std::string cmd, Doc* d)
{
	std::string full = d->path, dir = d->path.empty() ? g_get_home_dir() : dirname_of(d->path), name = doc_title(d);
	std::string namePart = name, ext;
	size_t dot = name.rfind('.');
	if (dot != std::string::npos) { namePart = name.substr(0, dot); ext = name.substr(dot + 1); }
	struct { const char* k; std::string v; } vars[] = {
		{"$(FULL_CURRENT_PATH)", full}, {"$(CURRENT_DIRECTORY)", dir}, {"$(FILE_NAME)", name}, {"$(NAME_PART)", namePart},
		{"$(EXT_PART)", ext}, {"$(CURRENT_WORD)", get_sel_or_word(d, true)},
		{"$(CURRENT_LINE)", std::to_string(SS(d->sci, SCI_LINEFROMPOSITION, SS(d->sci, SCI_GETCURRENTPOS)) + 1)},
	};
	for (auto& v : vars) {
		gchar* q = g_shell_quote(v.v.c_str());
		std::string quoted = q;
		g_free(q);
		size_t p;
		while ((p = cmd.find(v.k)) != std::string::npos) cmd.replace(p, strlen(v.k), quoted);
	}
	return cmd;
}

static void cmd_run()
{
	Doc* d = cur();
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Run...", GTK_WINDOW(app.win), GTK_DIALOG_MODAL, "_Cancel", GTK_RESPONSE_CANCEL, "_Run", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	GtkWidget* l = gtk_label_new("The Program to Run (variables: $(FULL_CURRENT_PATH) $(CURRENT_DIRECTORY) $(FILE_NAME)\n$(NAME_PART) $(EXT_PART) $(CURRENT_WORD) $(CURRENT_LINE))");
	gtk_label_set_xalign(GTK_LABEL(l), 0);
	GtkWidget* e = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(e), app.set.runCmd.c_str());
	gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
	gtk_widget_set_size_request(e, 480, -1);
	gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), e, FALSE, FALSE, 0);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box);
	gtk_widget_show_all(dlg);
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		app.set.runCmd = gtk_entry_get_text(GTK_ENTRY(e));
		std::string c = subst_vars(app.set.runCmd, d);
		const gchar* argv[] = {"/bin/sh", "-c", c.c_str(), nullptr};
		GError* err = nullptr;
		std::string dir = d->path.empty() ? g_get_home_dir() : dirname_of(d->path);
		if (!g_spawn_async(dir.c_str(), (gchar**)argv, nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, nullptr, &err))
			error_box(std::string("Cannot run the command: ") + (err ? err->message : ""));
		g_clear_error(&err);
	}
	gtk_widget_destroy(dlg);
}

static void cmd_summary()
{
	Doc* d = cur();
	GtkWidget* s = d->sci;
	const char* t = (const char*)SS(s, SCI_GETCHARACTERPOINTER);
	sptr_t len = SS(s, SCI_GETLENGTH);
	gint64 words = 0, chars = 0, blank = 0;
	bool inw = false;
	for (const char* p = t; p < t + len; p = g_utf8_next_char(p)) {
		gunichar c = g_utf8_get_char_validated(p, t + len - p);
		if (c == (gunichar)-1 || c == (gunichar)-2) { ++p; continue; }
		if (c != '\r' && c != '\n') ++chars;
		bool w = g_unichar_isalnum(c) || c == '_';
		if (w && !inw) ++words;
		inw = w;
	}
	sptr_t lines = SS(s, SCI_GETLINECOUNT);
	for (sptr_t l = 0; l < lines; ++l)
		if (SS(s, SCI_GETLINEENDPOSITION, l) == SS(s, SCI_POSITIONFROMLINE, l)) ++blank;
	std::string msg;
	if (!d->path.empty()) {
		msg += "Full file path: " + d->path + "\n";
		struct stat st;
		if (stat(d->path.c_str(), &st) == 0) {
			GDateTime* dt = g_date_time_new_from_unix_local(st.st_mtime);
			gchar* f = g_date_time_format(dt, "%c");
			msg += std::string("Modified: ") + f + "\n";
			g_free(f);
			g_date_time_unref(dt);
		}
		msg += "\n";
	}
	msg += "Characters (without line endings): " + fmt_num(chars) + "\nWords: " + fmt_num(words) + "\nLines: " + fmt_num(lines) +
	       "\nDocument length: " + fmt_num(len) + " bytes\nEmpty lines: " + fmt_num(blank);
	if (!SS(s, SCI_GETSELECTIONEMPTY))
		msg += "\n\nSelected: " + fmt_num(SS(s, SCI_COUNTCHARACTERS, SS(s, SCI_GETSELECTIONSTART), SS(s, SCI_GETSELECTIONEND))) + " characters";
	message_box(msg);
}

// ================================================================ date and time
// Windows date/time pictures (as Notepad++'s custom Insert Date Time format): d dd ddd dddd,
// M MM MMM MMMM, y yy yyyy, g; h hh H HH, m mm, s ss, t tt; 'quoted text'
std::string format_date_picture(GDateTime* dt, const std::string& pic)
{
	auto fmt = [&](const char* f) { gchar* s = g_date_time_format(dt, f); std::string r = s ? s : ""; g_free(s); return r; };
	std::string out;
	for (size_t i = 0; i < pic.size();) {
		char c = pic[i];
		if (c == '\'') {
			size_t e = pic.find('\'', i + 1);
			if (e == std::string::npos) e = pic.size();
			if (e == i + 1) out += '\'';   // '' is a quote
			else out += pic.substr(i + 1, e - i - 1);
			i = e + 1;
			continue;
		}
		size_t n = 1;
		while (i + n < pic.size() && pic[i + n] == c) ++n;
		char buf[16];
		auto num = [&](int v, bool two) { snprintf(buf, sizeof buf, two ? "%02d" : "%d", v); out += buf; };
		switch (c) {
		case 'd':
			if (n == 1) num(g_date_time_get_day_of_month(dt), false);
			else if (n == 2) num(g_date_time_get_day_of_month(dt), true);
			else out += fmt(n == 3 ? "%a" : "%A");
			break;
		case 'M':
			if (n == 1) num(g_date_time_get_month(dt), false);
			else if (n == 2) num(g_date_time_get_month(dt), true);
			else out += fmt(n == 3 ? "%b" : "%B");
			break;
		case 'y':
			if (n <= 2) num(g_date_time_get_year(dt) % 100, n == 2);
			else num(g_date_time_get_year(dt), false);
			break;
		case 'g': out += "A.D."; break;
		case 'h': case 'H': {
			int h = g_date_time_get_hour(dt);
			if (c == 'h') { h %= 12; if (h == 0) h = 12; }
			num(h, n >= 2);
			break;
		}
		case 'm': num(g_date_time_get_minute(dt), n >= 2); break;
		case 's': num(g_date_time_get_second(dt), n >= 2); break;
		case 't': {
			std::string ampm = g_date_time_get_hour(dt) < 12 ? "AM" : "PM";
			out += n == 1 ? ampm.substr(0, 1) : ampm;
			break;
		}
		default: out += pic.substr(i, n);
		}
		i += n;
	}
	return out;
}

// Edit > Insert > Date Time: 0 short, 1 long (time then date, or date then time with "reverse
// default date time order"), 2 customized (Preferences > Multi-Instance & Date)
static void insert_date_time(int kind)
{
	Doc* d = cur();
	if (!d) return;
	GDateTime* now = g_date_time_new_now_local();
	auto fmt = [&](const char* f) { gchar* s = g_date_time_format(now, f); std::string r = s ? s : ""; g_free(s); return r; };
	std::string text;
	if (kind == 2) text = format_date_picture(now, app.set.dtFormat);
	else {
		std::string date = fmt(kind == 0 ? "%x" : "%A, %-d %B %Y"), time = fmt("%H:%M");
		text = app.set.dtReverse ? date + " " + time : time + " " + date;
	}
	g_date_time_unref(now);
	SS(d->sci, SCI_REPLACESEL, 0, (sptr_t)text.c_str());
}

// ================================================================ Notepad++ session files
// File > Save Session / Load Session: Notepad++'s session XML (the files of each view)
static std::string xml_attr(const std::string& s)
{
	gchar* e = g_markup_escape_text(s.c_str(), -1);
	std::string r = e;
	g_free(e);
	return r;
}

static void save_session_file(const std::string& path)
{
	std::string x = "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n<NotepadPlus>\n    <Session activeView=\"" + std::to_string(active_view()) + "\">\n";
	for (int v = 0; v < 2; ++v) {
		std::vector<Doc*> docs;
		for (Doc* d : view_docs(v))
			if (!d->path.empty()) docs.push_back(d);
		int idx = 0;
		for (size_t i = 0; i < docs.size(); ++i)
			if (docs[i] == view_current(v)) idx = (int)i;
		x += std::string("        <") + (v ? "subView" : "mainView") + " activeIndex=\"" + std::to_string(idx) + "\">\n";
		for (Doc* d : docs) {
			sptr_t a = SS(d->sci, SCI_GETSELECTIONSTART), b = SS(d->sci, SCI_GETSELECTIONEND);
			const LangInfo* li = lang_info(d->lang);
			x += "            <File firstVisibleLine=\"" + std::to_string(SS(d->sci, SCI_GETFIRSTVISIBLELINE)) + "\" startPos=\"" +
			     std::to_string(a) + "\" endPos=\"" + std::to_string(b) + "\" lang=\"" + xml_attr(li ? li->longName : d->lang) +
			     "\" filename=\"" + xml_attr(d->path) + "\" />\n";
		}
		x += std::string("        </") + (v ? "subView" : "mainView") + ">\n";
	}
	x += "    </Session>\n</NotepadPlus>\n";
	GError* err = nullptr;
	if (!g_file_set_contents(path.c_str(), x.c_str(), (gssize)x.size(), &err)) {
		error_box("Cannot save the session " + path + (err ? std::string(":\n") + err->message : std::string()));
		g_clear_error(&err);
	}
}

struct SessionFile { std::string path; int view = 0; sptr_t first = 0, start = 0, end = 0; };
struct SessionData { std::vector<SessionFile> files; int activeView = 0, activeIndex[2] = {0, 0}; };

static bool read_session_file(const std::string& path, SessionData& out)
{
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(path.c_str(), &buf, &len, nullptr)) return false;
	struct Ctx { SessionData* out; int view = -1; bool inSession = false; } ctx{&out};
	GMarkupParser p{};
	p.start_element = [](GMarkupParseContext*, const gchar* el, const gchar** names, const gchar** values, gpointer ud, GError**) {
		auto* c = static_cast<Ctx*>(ud);
		auto attr = [&](const char* n) -> const char* {
			for (int i = 0; names[i]; ++i)
				if (!strcmp(names[i], n)) return values[i];
			return nullptr;
		};
		if (!strcmp(el, "Session")) {
			c->inSession = true;
			if (const char* a = attr("activeView")) c->out->activeView = atoi(a) == 1 ? 1 : 0;
		} else if (c->inSession && (!strcmp(el, "mainView") || !strcmp(el, "subView"))) {
			c->view = strcmp(el, "subView") ? 0 : 1;
			if (const char* a = attr("activeIndex")) c->out->activeIndex[c->view] = atoi(a);
		} else if (c->view >= 0 && !strcmp(el, "File")) {
			const char* f = attr("filename");
			if (!f || !*f) return;
			SessionFile sf;
			sf.path = f;
			sf.view = c->view;
			if (const char* a = attr("firstVisibleLine")) sf.first = atoll(a);
			if (const char* a = attr("startPos")) sf.start = atoll(a);
			if (const char* a = attr("endPos")) sf.end = atoll(a);
			c->out->files.push_back(sf);
		}
	};
	p.end_element = [](GMarkupParseContext*, const gchar* el, gpointer ud, GError**) {
		auto* c = static_cast<Ctx*>(ud);
		if (!strcmp(el, "mainView") || !strcmp(el, "subView")) c->view = -1;
		else if (!strcmp(el, "Session")) c->inSession = false;
	};
	GMarkupParseContext* pc = g_markup_parse_context_new(&p, (GMarkupParseFlags)0, &ctx, nullptr);
	bool ok = g_markup_parse_context_parse(pc, buf, (gssize)len, nullptr) && g_markup_parse_context_end_parse(pc, nullptr);
	g_markup_parse_context_free(pc);
	g_free(buf);
	return ok;
}

static void load_session_file(const std::string& path)
{
	SessionData sd;
	if (!read_session_file(path, sd)) { error_box("Cannot read the session file " + path); return; }
	Doc* viewCur[2] = {};
	int seen[2] = {0, 0};
	for (const auto& f : sd.files) {
		if (!g_file_test(f.path.c_str(), G_FILE_TEST_EXISTS)) continue;
		app.activeView = f.view;
		Doc* d = open_file(f.path, false);
		if (!d) continue;
		if (doc_view(d) != f.view) move_to_other_view(d);
		sptr_t len = SS(d->sci, SCI_GETLENGTH);
		SS(d->sci, SCI_SETSEL, std::min(f.start, len), std::min(f.end, len));
		SS(d->sci, SCI_SETFIRSTVISIBLELINE, f.first);
		if (seen[f.view]++ == sd.activeIndex[f.view]) viewCur[f.view] = d;
	}
	for (int v : {1 - sd.activeView, sd.activeView})
		if (viewCur[v]) switch_to(viewCur[v]);
}

static std::string choose_session_file(bool save)
{
	GtkWidget* dlg = gtk_file_chooser_dialog_new(save ? "Save Session" : "Load Session", GTK_WINDOW(app.win),
	                                             save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN,
	                                             "_Cancel", GTK_RESPONSE_CANCEL, save ? "_Save" : "_Open", GTK_RESPONSE_ACCEPT, NULL);
	if (save) gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
	GtkFileFilter* f = gtk_file_filter_new();
	gtk_file_filter_set_name(f, "Session file (*.session, *.xml)");
	gtk_file_filter_add_pattern(f, "*.session");
	gtk_file_filter_add_pattern(f, "*.xml");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), f);
	GtkFileFilter* all = gtk_file_filter_new();
	gtk_file_filter_set_name(all, "All files");
	gtk_file_filter_add_pattern(all, "*");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), all);
	if (save) gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), "session.session");
	std::string res;
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
		gchar* p = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
		if (p) res = p;
		g_free(p);
	}
	gtk_widget_destroy(dlg);
	if (save && !res.empty() && res.find('.', res.rfind('/') + 1) == std::string::npos) res += ".session";
	return res;
}

static void cmd_load_session()
{
	std::string p = choose_session_file(false);
	if (p.empty()) return;
	if (app.set.multiInst == 2) {
		// Preferences > Multi-Instance & Date: "Open session in a new instance"
		char exe[PATH_MAX];
		ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
		if (n > 0) {
			exe[n] = 0;
			const gchar* argv[] = {exe, "-multiInst", "-nosession", "-openSession", p.c_str(), nullptr};
			GError* err = nullptr;
			if (g_spawn_async(nullptr, (gchar**)argv, nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, nullptr, &err)) return;
			error_box(std::string("Cannot start a new instance: ") + (err ? err->message : ""));
			g_clear_error(&err);
		}
	}
	load_session_file(p);
}

static void cmd_save_session()
{
	std::string p = choose_session_file(true);
	if (!p.empty()) save_session_file(p);
}

// ================================================================ Distraction Free mode
// As Notepad++: full screen without the menu bar, toolbar, tab bars, status bar, the other view
// and the panels; the text in the middle (Preferences > Margins/Border/Edge > Padding). Esc leaves
// it; keyboard shortcuts keep working.
static GtkWidget* g_menubar = nullptr;
static GtkWidget* g_statusBox = nullptr;
static GtkWidget* g_statusSep = nullptr;
static struct { bool fullscreen, toolbar, menubar, results, other; } g_df;

static void apply_border_edge()
{
	for (GtkWidget* nb : app.views)
		if (nb) gtk_notebook_set_show_border(GTK_NOTEBOOK(nb), app.set.borderEdge && !app.distractionFree);
}

static void set_check(const char* key, bool v);

static void set_distraction_free(bool on)
{
	if (on == app.distractionFree) return;
	int av = active_view();
	GtkWidget* other = app.views[1 - av];
	if (on) {
		auto fs = app.checks.find("fullscreen");
		g_df.fullscreen = fs != app.checks.end() && gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(fs->second));
		g_df.toolbar = gtk_widget_get_visible(app.toolbar);
		g_df.menubar = gtk_widget_get_visible(g_menubar);
		g_df.results = gtk_widget_get_visible(app.resultsBox);
		g_df.other = gtk_widget_get_visible(other);
		app.distractionFree = true;
		for (GtkWidget* w : {g_menubar, app.toolbar, g_statusBox, g_statusSep, app.resultsBox, other}) gtk_widget_hide(w);
		for (GtkWidget* nb : app.views) gtk_notebook_set_show_tabs(GTK_NOTEBOOK(nb), FALSE);
		plugins_docks_hidden(true);
		gtk_window_fullscreen(GTK_WINDOW(app.win));
	} else {
		app.distractionFree = false;
		gtk_widget_set_visible(g_menubar, g_df.menubar);
		gtk_widget_set_visible(app.toolbar, g_df.toolbar);
		gtk_widget_show(g_statusBox);
		gtk_widget_show(g_statusSep);
		gtk_widget_set_visible(app.resultsBox, g_df.results);
		if (g_df.other || !view_docs(1 - av).empty()) gtk_widget_show(other);
		for (GtkWidget* nb : app.views) gtk_notebook_set_show_tabs(GTK_NOTEBOOK(nb), TRUE);
		plugins_docks_hidden(false);
		if (!g_df.fullscreen) gtk_window_unfullscreen(GTK_WINDOW(app.win));
	}
	apply_border_edge();
	for (Doc* d : all_docs()) apply_margins(d);
	app.syncing = true;
	set_check("distraction", on);
	app.syncing = false;
	if (Doc* d = cur()) gtk_widget_grab_focus(d->sci);
}

static void rebuild_theme_menu();

// Settings > Preferences: pages like Notepad++'s (General, Editing, Indentation, New Document, Font)
static void cmd_prefs()
{
	Settings& st = app.set;
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Preferences", GTK_WINDOW(app.win), GTK_DIALOG_MODAL, "_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	GtkWidget* nb = gtk_notebook_new();
	gtk_notebook_set_tab_pos(GTK_NOTEBOOK(nb), GTK_POS_LEFT);
	gtk_container_set_border_width(GTK_CONTAINER(nb), 6);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), nb);
	GtkWidget* g = nullptr;
	int r = 0;
	auto page = [&](const char* name) {
		g = gtk_grid_new();
		gtk_container_set_border_width(GTK_CONTAINER(g), 12);
		gtk_grid_set_row_spacing(GTK_GRID(g), 8);
		gtk_grid_set_column_spacing(GTK_GRID(g), 12);
		GtkWidget* l = gtk_label_new(name);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_notebook_append_page(GTK_NOTEBOOK(nb), g, l);
		r = 0;
	};
	auto label = [&](const char* t) { GtkWidget* l = gtk_label_new(t); gtk_label_set_xalign(GTK_LABEL(l), 0); gtk_grid_attach(GTK_GRID(g), l, 0, r, 1, 1); };
	auto chkw = [&](const char* t, bool v) { GtkWidget* c = gtk_check_button_new_with_label(t); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), v); gtk_grid_attach(GTK_GRID(g), c, 0, r++, 2, 1); return c; };
	auto spin = [&](const char* t, int v, int lo, int hi) {
		label(t);
		GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 1);
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
		gtk_grid_attach(GTK_GRID(g), s, 1, r++, 1, 1);
		return s;
	};
	auto combo = [&](const char* t, std::initializer_list<const char*> items, int active) {
		label(t);
		GtkWidget* c = gtk_combo_box_text_new();
		for (const char* i : items) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c), i);
		gtk_combo_box_set_active(GTK_COMBO_BOX(c), active);
		gtk_grid_attach(GTK_GRID(g), c, 1, r++, 1, 1);
		return c;
	};

	page("General");
	GtkWidget* toolbar = chkw("Show the toolbar", st.showToolbar);
	GtkWidget* ontop = chkw("Always on top", st.alwaysOnTop);
	GtkWidget* sess = chkw("Remember current session for next launch", st.rememberSession);
	GtkWidget* exitLast = chkw("Exit when the last tab is closed", st.exitLastTab);
	GtkWidget* dirMode = combo("Open / Save dialogs start in:", { "The current document's folder", "The last folder used", "This folder:" }, st.dialogDir);
	GtkWidget* dirPick = gtk_file_chooser_button_new("Default Folder", GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER);
	if (!st.dialogFolder.empty()) gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(dirPick), st.dialogFolder.c_str());
	else gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dirPick), g_get_home_dir());
	gtk_grid_attach(GTK_GRID(g), dirPick, 1, r++, 1, 1);
	gtk_widget_set_sensitive(dirPick, st.dialogDir == 2);
	g_signal_connect(dirMode, "changed", G_CALLBACK(+[](GtkComboBox* c, gpointer p) {
		gtk_widget_set_sensitive(GTK_WIDGET(p), gtk_combo_box_get_active(c) == 2);
	}), dirPick);

	page("Editing");
	GtkWidget* indent = chkw("Auto-indent", st.autoIndent);
	GtkWidget* wrap = chkw("Word wrap", st.wordWrap);
	GtkWidget* ws = chkw("Show space and tab", st.showWs);
	GtkWidget* eolv = chkw("Show end of line", st.showEol);
	GtkWidget* guides = chkw("Show indent guides", st.indentGuides);
	GtkWidget* surround = chkw("Typing ( [ { \" ' or ` with text selected puts the text between the pair", st.surroundSel);

	// Auto-Completion, laid out as Notepad++'s page
	page("Auto-Completion");
	struct AcWidgets {
		GtkWidget *enable, *func, *word, *both, *brief, *params, *from, *tab, *enter, *ignoreNum;
		GtkWidget *paren, *bracket, *curly, *dquote, *quote, *tag;
		GtkWidget *open[3], *close[3];
	} acw;
	{
		auto frame = [&](const char* title) {
			GtkWidget* f = gtk_frame_new(title);
			GtkWidget* fg = gtk_grid_new();
			gtk_container_set_border_width(GTK_CONTAINER(fg), 8);
			gtk_grid_set_row_spacing(GTK_GRID(fg), 4);
			gtk_grid_set_column_spacing(GTK_GRID(fg), 12);
			gtk_container_add(GTK_CONTAINER(f), fg);
			gtk_grid_attach(GTK_GRID(g), f, 0, r++, 2, 1);
			return fg;
		};
		auto check = [](GtkWidget* grid, const char* t, bool v, int col, int row, int w = 1) {
			GtkWidget* c = gtk_check_button_new_with_label(t);
			gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), v);
			gtk_grid_attach(GTK_GRID(grid), c, col, row, w, 1);
			return c;
		};
		GtkWidget* a = frame("Auto-Completion");
		acw.enable = check(a, "Enable auto-completion on each input", st.autoComplete, 0, 0);
		acw.func = gtk_radio_button_new_with_label(nullptr, "Function completion");
		acw.word = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(acw.func), "Word completion");
		acw.both = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(acw.func), "Function and word completion");
		GtkWidget* radios[3] = {acw.func, acw.word, acw.both};
		for (int i = 0; i < 3; ++i) {
			gtk_widget_set_margin_start(radios[i], 20);
			gtk_grid_attach(GTK_GRID(a), radios[i], 0, i + 1, 1, 1);
		}
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(radios[std::clamp(st.autocStatus, 0, 2)]), TRUE);
		acw.brief = check(a, "Make auto-completion list brief", st.autocBrief, 0, 4);
		acw.params = check(a, "Function parameters hint on input", st.funcParams, 0, 5);
		GtkWidget* fromRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
		gtk_box_pack_start(GTK_BOX(fromRow), gtk_label_new("From"), FALSE, FALSE, 0);
		acw.from = gtk_spin_button_new_with_range(1, 9, 1);
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(acw.from), st.autocFromLen);
		gtk_box_pack_start(GTK_BOX(fromRow), acw.from, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(fromRow), gtk_label_new("th character"), FALSE, FALSE, 0);
		gtk_grid_attach(GTK_GRID(a), fromRow, 1, 0, 1, 1);
		GtkWidget* ins = gtk_frame_new("Insert Selection");
		GtkWidget* insBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
		gtk_container_set_border_width(GTK_CONTAINER(insBox), 6);
		acw.tab = gtk_check_button_new_with_label("TAB");
		acw.enter = gtk_check_button_new_with_label("ENTER");
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(acw.tab), st.autocUseTab);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(acw.enter), st.autocUseEnter);
		gtk_box_pack_start(GTK_BOX(insBox), acw.tab, FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(insBox), acw.enter, FALSE, FALSE, 0);
		gtk_container_add(GTK_CONTAINER(ins), insBox);
		gtk_grid_attach(GTK_GRID(a), ins, 1, 1, 1, 3);
		acw.ignoreNum = check(a, "Ignore numbers", st.autocIgnoreNumbers, 1, 4);

		GtkWidget* b = frame("Auto-Insert");
		acw.paren = check(b, " (", st.autoParen, 0, 1);
		acw.bracket = check(b, " [", st.autoBracket, 0, 2);
		acw.curly = check(b, " {", st.autoCurly, 0, 3);
		acw.dquote = check(b, " \"", st.autoDQuote, 1, 1);
		acw.quote = check(b, " '", st.autoQuote, 1, 2);
		acw.tag = check(b, " html/xml close tag", st.autoTag, 1, 3);
		GtkWidget* hOpen = gtk_label_new("Open");
		GtkWidget* hClose = gtk_label_new("Close");
		gtk_grid_attach(GTK_GRID(b), hOpen, 3, 0, 1, 1);
		gtk_grid_attach(GTK_GRID(b), hClose, 4, 0, 1, 1);
		for (int i = 0; i < 3; ++i) {
			GtkWidget* l = gtk_label_new(("Matched pair " + std::to_string(i + 1) + ":").c_str());
			gtk_label_set_xalign(GTK_LABEL(l), 1);
			gtk_widget_set_hexpand(l, TRUE);
			gtk_grid_attach(GTK_GRID(b), l, 2, i + 1, 1, 1);
			for (int k = 0; k < 2; ++k) {
				GtkWidget* e = gtk_entry_new();
				gtk_entry_set_max_length(GTK_ENTRY(e), 1);
				gtk_entry_set_width_chars(GTK_ENTRY(e), 2);
				gtk_entry_set_alignment(GTK_ENTRY(e), 0.5f);
				gtk_entry_set_text(GTK_ENTRY(e), (k ? st.pairClose[i] : st.pairOpen[i]).c_str());
				gtk_grid_attach(GTK_GRID(b), e, 3 + k, i + 1, 1, 1);
				(k ? acw.close : acw.open)[i] = e;
			}
		}
		GtkWidget* note = gtk_label_new("Close tags are added in HTML and XML documents (not after void elements such as <br> or <img>). "
		                                 "For XML, the XML Tools plugin's \"Tag auto-close\" does the same: turn one of them off.");
		gtk_label_set_xalign(GTK_LABEL(note), 0);
		gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
		gtk_label_set_max_width_chars(GTK_LABEL(note), 70);
		gtk_style_context_add_class(gtk_widget_get_style_context(note), "dim-label");
		gtk_grid_attach(GTK_GRID(b), note, 0, 4, 5, 1);
		// the options below "enable" only apply with it on (the insert keys apply to Ctrl+Space too)
		auto syncEnable = +[](GtkToggleButton* t, gpointer p) {
			auto* w = static_cast<AcWidgets*>(p);
			bool on = gtk_toggle_button_get_active(t);
			for (GtkWidget* x : {w->func, w->word, w->both, w->brief, w->from, w->ignoreNum}) gtk_widget_set_sensitive(x, on);
		};
		g_signal_connect(acw.enable, "toggled", G_CALLBACK(syncEnable), &acw);
		syncEnable(GTK_TOGGLE_BUTTON(acw.enable), &acw);
	}

	// Indentation: the default, and per language (as Notepad++'s Language > Tab Settings)
	page("Indentation");
	struct Row { std::string key, label; };
	std::vector<Row> langs = { { "", "[Default]" } };
	{
		std::vector<const LangInfo*> v;
		for (const auto& l : lang_table())
			if (lang_def(l.name) || !strcmp(l.lexer, "null")) v.push_back(&l);
		std::sort(v.begin(), v.end(), [](const LangInfo* a, const LangInfo* b) { return g_ascii_strcasecmp(a->shortName, b->shortName) < 0; });
		for (auto* l : v) langs.push_back({ l->name, strcmp(l->name, "normal") ? l->shortName : "Normal text" });
	}
	struct IndentState {
		std::map<std::string, Settings::LangIndent> work;   // the per-language overrides being edited
		int defWidth;
		bool defSpaces;
		std::string current;   // "" = the default
		GtkWidget *useDefault, *width, *tabs, *spaces;
		bool loading = false;
		void load()
		{
			loading = true;
			bool isDef = current.empty();
			auto it = work.find(current);
			bool overridden = !isDef && it != work.end();
			int w = isDef ? defWidth : overridden ? it->second.tabWidth : defWidth;
			bool sp = isDef ? defSpaces : overridden ? it->second.useSpaces : defSpaces;
			gtk_widget_set_sensitive(useDefault, !isDef);
			gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(useDefault), !isDef && !overridden);
			gtk_spin_button_set_value(GTK_SPIN_BUTTON(width), w);
			gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sp ? spaces : tabs), TRUE);
			bool editable = isDef || overridden;
			gtk_widget_set_sensitive(width, editable);
			gtk_widget_set_sensitive(tabs, editable);
			gtk_widget_set_sensitive(spaces, editable);
			loading = false;
		}
		void store()
		{
			if (loading) return;
			gtk_spin_button_update(GTK_SPIN_BUTTON(width));   // a typed value
			int w = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(width));
			bool sp = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(spaces));
			if (current.empty()) { defWidth = w; defSpaces = sp; return; }
			if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(useDefault))) work.erase(current);
			else work[current] = { w, sp };
		}
	};
	auto* ist = new IndentState{ st.langIndent, st.tabWidth, st.useSpaces, "", nullptr, nullptr, nullptr, nullptr };
	GtkListStore* ls = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_STRING);
	for (auto& l : langs) {
		GtkTreeIter it;
		gtk_list_store_append(ls, &it);
		gtk_list_store_set(ls, &it, 0, l.label.c_str(), 1, l.key.c_str(), -1);
	}
	GtkWidget* list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ls));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(list), FALSE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(list), gtk_tree_view_column_new_with_attributes("", gtk_cell_renderer_text_new(), "text", 0, nullptr));
	GtkWidget* lsw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(lsw), 260);
	gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(lsw), 170);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(lsw), GTK_SHADOW_IN);
	gtk_container_add(GTK_CONTAINER(lsw), list);
	gtk_grid_attach(GTK_GRID(g), lsw, 0, 0, 1, 6);
	ist->useDefault = gtk_check_button_new_with_label("Use default value");
	gtk_grid_attach(GTK_GRID(g), ist->useDefault, 1, 0, 2, 1);
	GtkWidget* wl = gtk_label_new("Indent size:");
	gtk_label_set_xalign(GTK_LABEL(wl), 0);
	gtk_grid_attach(GTK_GRID(g), wl, 1, 1, 1, 1);
	ist->width = gtk_spin_button_new_with_range(1, 16, 1);
	gtk_grid_attach(GTK_GRID(g), ist->width, 2, 1, 1, 1);
	GtkWidget* ul = gtk_label_new("Indent using:");
	gtk_label_set_xalign(GTK_LABEL(ul), 0);
	gtk_grid_attach(GTK_GRID(g), ul, 1, 2, 2, 1);
	ist->tabs = gtk_radio_button_new_with_label(nullptr, "Tab character");
	ist->spaces = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(ist->tabs), "Space character");
	gtk_grid_attach(GTK_GRID(g), ist->tabs, 1, 3, 2, 1);
	gtk_grid_attach(GTK_GRID(g), ist->spaces, 1, 4, 2, 1);
	GtkWidget* note = gtk_label_new("A language's own setting applies to its documents;\nan .editorconfig file overrides both.");
	gtk_label_set_xalign(GTK_LABEL(note), 0);
	gtk_style_context_add_class(gtk_widget_get_style_context(note), "dim-label");
	gtk_grid_attach(GTK_GRID(g), note, 1, 5, 2, 1);
	g_signal_connect(ist->useDefault, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer p) {
		auto* s = static_cast<IndentState*>(p);
		if (s->loading || s->current.empty()) return;
		if (gtk_toggle_button_get_active(b)) s->work.erase(s->current);
		else {
			Settings::LangIndent li;
			li.tabWidth = s->defWidth;
			li.useSpaces = s->defSpaces;
			s->work[s->current] = li;
		}
		s->load();
	}), ist);
	auto changed = +[](GtkWidget*, gpointer p) { static_cast<IndentState*>(p)->store(); };
	g_signal_connect(ist->width, "value-changed", G_CALLBACK(changed), ist);
	g_signal_connect(ist->tabs, "toggled", G_CALLBACK(changed), ist);
	g_signal_connect(ist->spaces, "toggled", G_CALLBACK(changed), ist);
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(list)), "changed", G_CALLBACK(+[](GtkTreeSelection* sel, gpointer p) {
		auto* s = static_cast<IndentState*>(p);
		GtkTreeModel* m;
		GtkTreeIter it;
		if (!gtk_tree_selection_get_selected(sel, &m, &it)) return;
		gchar* key = nullptr;
		gtk_tree_model_get(m, &it, 1, &key, -1);
		s->current = key ? key : "";
		g_free(key);
		s->load();
	}), ist);
	{
		// start on the current document's language
		std::string want = cur() ? cur()->lang : "";
		GtkTreeIter it;
		bool valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(ls), &it);
		GtkTreeIter pick = it;
		while (valid) {
			gchar* key = nullptr;
			gtk_tree_model_get(GTK_TREE_MODEL(ls), &it, 1, &key, -1);
			if (key && want == key) pick = it;
			g_free(key);
			valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(ls), &it);
		}
		gtk_tree_selection_select_iter(gtk_tree_view_get_selection(GTK_TREE_VIEW(list)), &pick);
		GtkTreePath* p = gtk_tree_model_get_path(GTK_TREE_MODEL(ls), &pick);
		gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(list), p, nullptr, TRUE, 0.3f, 0);
		gtk_tree_path_free(p);
	}

	page("New Document");
	GtkWidget* neol = combo("Line ending:", { "Windows (CR LF)", "Macintosh (CR)", "Unix (LF)" }, st.newEol);
	GtkWidget* nenc = combo("Encoding:", { "ANSI", "UTF-8", "UTF-8 with BOM", "UTF-16 LE BOM", "UTF-16 BE BOM" }, st.newEnc);
	label("Default language:");
	GtkWidget* nlang = gtk_combo_box_text_new();
	{
		gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(nlang), "normal", "None (Normal Text)");
		std::vector<const LangInfo*> v;
		for (const auto& l : lang_table())
			if (strcmp(l.name, "normal") != 0 && (lang_def(l.name) || !strcmp(l.lexer, "null"))) v.push_back(&l);
		std::sort(v.begin(), v.end(), [](const LangInfo* a, const LangInfo* b) { return g_ascii_strcasecmp(a->shortName, b->shortName) < 0; });
		for (const LangInfo* l : v) gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(nlang), l->name, l->shortName);
		if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(nlang), st.newLang.c_str())) gtk_combo_box_set_active(GTK_COMBO_BOX(nlang), 0);
	}
	gtk_grid_attach(GTK_GRID(g), nlang, 1, r++, 1, 1);

	page("Backup");
	GtkWidget* snap = chkw("Enable session snapshot and periodic backup", st.snapshot);
	GtkWidget* snapSecs = spin("Backup every (seconds):", st.snapshotSeconds, 1, 3600);
	{
		GtkWidget* l = gtk_label_new(("Unsaved new documents and changes are kept in\n" + backup_dir() +
		                              "\nand restored, in their tab order, at the next start (with\n"
		                              "\"Remember current session\" on). Closing the editor doesn't ask to save them.").c_str());
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_style_context_add_class(gtk_widget_get_style_context(l), "dim-label");
		gtk_grid_attach(GTK_GRID(g), l, 0, r++, 2, 1);
	}

	// ---- pages laid out as Notepad++'s; frames in a grid, filled by the helpers below
	auto frameAt = [&](const char* title, int col, int row, int w = 1, int h = 1) {
		GtkWidget* f = gtk_frame_new(title);
		GtkWidget* fg = gtk_grid_new();
		gtk_container_set_border_width(GTK_CONTAINER(fg), 8);
		gtk_grid_set_row_spacing(GTK_GRID(fg), 4);
		gtk_grid_set_column_spacing(GTK_GRID(fg), 10);
		gtk_container_add(GTK_CONTAINER(f), fg);
		gtk_widget_set_valign(f, GTK_ALIGN_START);
		gtk_grid_attach(GTK_GRID(g), f, col, row, w, h);
		return fg;
	};
	auto checkIn = [](GtkWidget* grid, const char* t, bool v, int row, int indent = 0) {
		GtkWidget* c = gtk_check_button_new_with_label(t);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), v);
		gtk_widget_set_margin_start(c, indent);
		gtk_grid_attach(GTK_GRID(grid), c, 0, row, 2, 1);
		return c;
	};
	auto radiosIn = [](GtkWidget* grid, std::initializer_list<const char*> labels, int active, int row, std::vector<GtkWidget*>& out, int indent = 0) {
		GtkWidget* first = nullptr;
		int i = 0;
		for (const char* l : labels) {
			GtkWidget* r = first ? gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(first), l) : gtk_radio_button_new_with_label(nullptr, l);
			if (!first) first = r;
			gtk_widget_set_margin_start(r, indent);
			gtk_grid_attach(GTK_GRID(grid), r, 0, row + i, 2, 1);
			if (i == active) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r), TRUE);
			out.push_back(r);
			++i;
		}
	};
	auto scaleIn = [](GtkWidget* grid, const char* t, int v, int lo, int hi, int row) {
		GtkWidget* l = gtk_label_new(t);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
		GtkWidget* s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, lo, hi, 1);
		gtk_scale_set_digits(GTK_SCALE(s), 0);
		gtk_scale_set_value_pos(GTK_SCALE(s), GTK_POS_RIGHT);
		gtk_range_set_value(GTK_RANGE(s), v);
		gtk_widget_set_size_request(s, 170, -1);
		gtk_widget_set_hexpand(s, TRUE);
		gtk_grid_attach(GTK_GRID(grid), s, 1, row, 1, 1);
		return s;
	};
	auto spinIn = [](GtkWidget* grid, const char* t, int v, int lo, int hi, int row, int indent = 0) {
		GtkWidget* l = gtk_label_new(t);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_widget_set_margin_start(l, indent);
		gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
		GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 1);
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
		gtk_widget_set_halign(s, GTK_ALIGN_START);
		gtk_grid_attach(GTK_GRID(grid), s, 1, row, 1, 1);
		return s;
	};
	auto noteIn = [](GtkWidget* grid, const char* t, int row, int w = 2) {
		GtkWidget* l = gtk_label_new(t);
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
		gtk_label_set_max_width_chars(GTK_LABEL(l), 60);
		gtk_style_context_add_class(gtk_widget_get_style_context(l), "dim-label");
		gtk_grid_attach(GTK_GRID(grid), l, 0, row, w, 1);
		return l;
	};
	// a check box that makes other widgets (in)sensitive
	auto enables = [](GtkWidget* check, std::vector<GtkWidget*> deps, bool invert = false) {
		auto* v = new std::vector<GtkWidget*>(deps);
		g_object_set_data(G_OBJECT(check), "npp-invert", GINT_TO_POINTER(invert));
		auto sync = +[](GtkToggleButton* t, gpointer p) {
			bool on = gtk_toggle_button_get_active(t) != GPOINTER_TO_INT(g_object_get_data(G_OBJECT(t), "npp-invert"));
			for (GtkWidget* w : *static_cast<std::vector<GtkWidget*>*>(p)) gtk_widget_set_sensitive(w, on);
		};
		g_signal_connect_data(check, "toggled", G_CALLBACK(sync), v, [](gpointer p, GClosure*) { delete static_cast<std::vector<GtkWidget*>*>(p); }, (GConnectFlags)0);
		sync(GTK_TOGGLE_BUTTON(check), v);
	};
	auto activeOf = [](const std::vector<GtkWidget*>& radios) {
		for (size_t i = 0; i < radios.size(); ++i)
			if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(radios[i]))) return (int)i;
		return 0;
	};

	// Margins/Border/Edge
	page("Margins/Border/Edge");
	std::vector<GtkWidget*> foldR, lnR;
	GtkWidget *lnShow, *bmShow, *chMargin, *chText, *borderW, *noEdge, *padL, *padR, *dfPart, *edgeText, *edgeBg;
	{
		GtkWidget* f = frameAt("Fold Margin Style", 0, 0);
		radiosIn(f, {"Simple", "Arrow", "Circle tree", "Box tree", "None"}, st.foldStyle, 0, foldR);
		f = frameAt("Line Number", 0, 1);
		lnShow = checkIn(f, "Display", st.lineNumbers, 0);
		radiosIn(f, {"Dynamic width", "Constant width"}, st.lineNumDynamic ? 0 : 1, 1, lnR, 20);
		enables(lnShow, lnR);
		bmShow = checkIn(frameAt("Bookmark", 0, 2), "Display bookmark", st.bookmarkMargin, 0);
		f = frameAt("Change History", 0, 3);
		chMargin = checkIn(f, "Show in the margin", st.chMargin, 0);
		chText = checkIn(f, "Show in the text", st.chText, 1);
		noteIn(f, "Turned off and on again, it starts\nfrom the next file opened.", 2);
		f = frameAt("Border Width", 1, 0);
		borderW = scaleIn(f, "Width:", st.borderWidth, 0, 30, 0);
		noEdge = checkIn(f, "No edge", !st.borderEdge, 1);
		f = frameAt("Padding", 1, 1);
		padL = scaleIn(f, "Left:", st.padLeft, 0, 30, 0);
		padR = scaleIn(f, "Right:", st.padRight, 0, 30, 1);
		dfPart = scaleIn(f, "Distraction Free:", st.dfDivPart, 3, 9, 2);
		noteIn(f, "Distraction Free (View menu): padding of 1/n of the width on each side.", 3);
		f = frameAt("Vertical Edge Settings", 1, 2, 1, 2);
		edgeText = gtk_entry_new();
		gtk_entry_set_text(GTK_ENTRY(edgeText), st.edgeColumns.c_str());
		gtk_entry_set_placeholder_text(GTK_ENTRY(edgeText), "e.g. 80 120");
		gtk_widget_set_hexpand(edgeText, TRUE);
		gtk_grid_attach(GTK_GRID(f), edgeText, 0, 0, 2, 1);
		noteIn(f, "Add your column marker by indicating its position with a decimal number. "
		          "You can define several column markers by using white space to separate the different numbers.", 1);
		edgeBg = checkIn(f, "Background mode", st.edgeBackground, 2);
		noteIn(f, "Background mode applies to a single column marker.", 3);
	}

	// Highlighting
	page("Highlighting");
	GtkWidget *tokCase, *tokWord, *tagOn, *tagAttr, *tagZone, *smartOn, *smartOther, *smartCase, *smartWord, *smartFind, *links;
	{
		GtkWidget* f = frameAt("Style All Occurrences of Token", 0, 0);
		tokCase = checkIn(f, "Match case", st.markAllCase, 0);
		tokWord = checkIn(f, "Match whole word only", st.markAllWord, 1);
		noteIn(f, "Search > Style All Occurrences of Token", 2);
		f = frameAt("Highlight Matching Tags", 0, 1);
		tagOn = checkIn(f, "Enable", st.tagMatch, 0);
		tagAttr = checkIn(f, "Highlight tag attributes", st.tagAttr, 1, 20);
		tagZone = checkIn(f, "Highlight comment/php/asp zone", st.tagNonHtml, 2, 20);
		enables(tagOn, {tagAttr, tagZone});
		f = frameAt("Smart Highlighting", 1, 0, 1, 2);
		smartOn = checkIn(f, "Enable", st.smartHighlight, 0);
		smartOther = checkIn(f, "Highlight another view", st.smartOtherView, 1, 20);
		GtkWidget* mf = gtk_frame_new("Matching");
		GtkWidget* mg = gtk_grid_new();
		gtk_container_set_border_width(GTK_CONTAINER(mg), 6);
		gtk_container_add(GTK_CONTAINER(mf), mg);
		gtk_widget_set_margin_start(mf, 20);
		gtk_grid_attach(GTK_GRID(f), mf, 0, 2, 2, 1);
		smartCase = checkIn(mg, "Match case", st.smartCase, 0);
		smartWord = checkIn(mg, "Match whole word only", st.smartWord, 1);
		smartFind = checkIn(mg, "Use Find dialog settings", st.smartUseFind, 2);
		enables(smartFind, {smartCase, smartWord}, true);
		enables(smartOn, {smartOther, mf});
		f = frameAt("Clickable Link", 0, 2, 2, 1);
		links = checkIn(f, "Enable: URLs are underlined; a double-click opens them", st.clickableLinks, 0);
	}

	// Searching
	page("Searching");
	GtkWidget *inSelMin, *fifDir, *fillFind, *fillMax, *fillWord, *findMono, *findStay, *oneEntry, *onDisk;
	{
		GtkWidget* f = frameAt("Find / Replace / Find in Files / Mark", 0, 0);
		inSelMin = spinIn(f, "Minimum size for auto-checking \"In selection\" (0 = never):", st.inSelThreshold, 0, 99999, 0);
		fifDir = checkIn(f, "Fill Find in Files Directory Field Based On Active Document", st.fifDirFromDoc, 1);
		fillFind = checkIn(f, "Fill Find Field with Selected Text", st.fillFind, 2);
		fillMax = spinIn(f, "Max characters to auto-fill Find field from selection:", st.fillFindMax, 1, 9999, 3, 20);
		fillWord = checkIn(f, "Select Word Under Caret when Nothing Selected", st.fillFindWord, 4, 20);
		enables(fillFind, {fillMax, fillWord});
		findMono = checkIn(f, "Use Monospaced font in Find dialog", st.findMonospace, 5);
		findStay = checkIn(f, "Find dialog remains open after search that outputs to results window", st.findStayOpen, 6);
		oneEntry = checkIn(f, "Search Result window: show only one entry per found line", st.oneEntryPerLine, 7);
		onDisk = checkIn(f, "Find in Files: prefer on-disk file content over open buffers", st.fifOnDisk, 8);
	}

	// Multi-Instance & Date
	page("Multi-Instance & Date");
	std::vector<GtkWidget*> miR;
	GtkWidget *dtRev, *dtFmt, *dtPreview, *nsFunc, *nsPlug;
	{
		GtkWidget* f = frameAt("Multi-Instance Settings", 0, 0);
		radiosIn(f, {"Default (mono-instance)", "Always in multi-instance mode", "Open session in a new instance"},
		         st.multiInst, 0, miR);
		noteIn(f, "* The modification of this setting needs to restart Lexpad", 3);
		f = frameAt("Customize Insert Date Time", 0, 1);
		dtRev = checkIn(f, "Reverse default date time order (short & long formats)", st.dtReverse, 0);
		GtkWidget* l = gtk_label_new("Custom format:");
		gtk_label_set_xalign(GTK_LABEL(l), 0);
		gtk_grid_attach(GTK_GRID(f), l, 0, 1, 1, 1);
		dtFmt = gtk_entry_new();
		gtk_entry_set_text(GTK_ENTRY(dtFmt), st.dtFormat.c_str());
		gtk_widget_set_hexpand(dtFmt, TRUE);
		gtk_grid_attach(GTK_GRID(f), dtFmt, 1, 1, 1, 1);
		dtPreview = gtk_label_new("");
		gtk_label_set_xalign(GTK_LABEL(dtPreview), 0);
		gtk_label_set_selectable(GTK_LABEL(dtPreview), TRUE);
		gtk_grid_attach(GTK_GRID(f), dtPreview, 1, 2, 1, 1);
		auto preview = +[](GtkEditable* e, gpointer lbl) {
			GDateTime* now = g_date_time_new_now_local();
			std::string s = format_date_picture(now, gtk_entry_get_text(GTK_ENTRY(e)));
			g_date_time_unref(now);
			gtk_label_set_text(GTK_LABEL(lbl), s.c_str());
		};
		g_signal_connect(dtFmt, "changed", G_CALLBACK(preview), dtPreview);
		preview(GTK_EDITABLE(dtFmt), dtPreview);
		noteIn(f, "Edit > Insert > Date Time (customized). yyyy MM dd: year, month, day (MMM/MMMM, ddd/dddd: names); "
		          "HH or hh: hour (24 h / 12 h), mm: minutes, ss: seconds, tt: AM/PM; 'text in quotes' as it is.", 3);
		f = frameAt("Panel State and [-nosession]", 0, 2);
		noteIn(f, "When started with -nosession, the checked panels open as they were left:", 0);
		nsFunc = checkIn(f, "Function List", st.nosessFuncList, 1);
		nsPlug = checkIn(f, "Plugin Panels", st.nosessPluginPanels, 2);
	}

	// Performance
	page("Performance");
	GtkWidget *lfOn, *lfMB, *lfWrap, *lfAutoc, *lfSmart, *lfBrace, *lfLink, *sup2GB;
	{
		GtkWidget* f = frameAt("Large File Restriction", 0, 0);
		lfOn = checkIn(f, "Enable Large File Restriction (no syntax highlighting)", st.largeRestrict, 0);
		lfMB = spinIn(f, "Define Large File Size (MB):", st.largeMB, 1, 2046, 1, 20);
		lfWrap = checkIn(f, "Deactivate Word Wrap globally", st.largeNoWrap, 2, 20);
		lfAutoc = checkIn(f, "Allow Auto-Completion", st.largeAutoc, 3, 20);
		lfSmart = checkIn(f, "Allow Smart Highlighting", st.largeSmart, 4, 20);
		lfBrace = checkIn(f, "Allow Brace Match", st.largeBrace, 5, 20);
		lfLink = checkIn(f, "Allow URL Clickable Link", st.largeLink, 6, 20);
		enables(lfOn, {lfMB, lfWrap, lfAutoc, lfSmart, lfBrace, lfLink});
		noteIn(f, "The options above apply to files opened afterwards.", 7);
		sup2GB = checkIn(frameAt("Huge Files", 0, 1), "Suppress warning when opening >=2GB files", st.suppress2GB, 0);
	}

	page("Font");
	// a row each: the check box, then the font button (the check box spans both columns)
	GtkWidget* useFont = chkw("Override the theme's font", !st.font.empty());
	label("Font:");
	// the button shows the font's name; it opens a font chooser big enough for its list and preview
	// (GtkFontButton's own chooser is a small fixed-size window)
	GtkWidget* fontBtn = gtk_button_new_with_label(st.font.empty() ? "Monospace 10" : st.font.c_str());
	g_object_set_data_full(G_OBJECT(fontBtn), "font", g_strdup(st.font.empty() ? "Monospace 10" : st.font.c_str()), g_free);
	gtk_widget_set_hexpand(fontBtn, TRUE);
	gtk_widget_set_size_request(fontBtn, 260, -1);
	gtk_grid_attach(GTK_GRID(g), fontBtn, 1, r++, 1, 1);
	// a sample in the chosen font
	GtkWidget* sample = gtk_label_new("The quick brown fox  0O 1lI  {}[]()  ->  !=");
	gtk_label_set_xalign(GTK_LABEL(sample), 0);
	gtk_grid_attach(GTK_GRID(g), sample, 0, r++, 2, 1);
	g_object_set_data(G_OBJECT(fontBtn), "sample", sample);
	auto updateSample = +[](GtkWidget* btn) {
		const char* f = static_cast<const char*>(g_object_get_data(G_OBJECT(btn), "font"));
		gtk_button_set_label(GTK_BUTTON(btn), f);
		PangoFontDescription* fd = pango_font_description_from_string(f);
		PangoAttrList* al = pango_attr_list_new();
		pango_attr_list_insert(al, pango_attr_font_desc_new(fd));
		gtk_label_set_attributes(GTK_LABEL(g_object_get_data(G_OBJECT(btn), "sample")), al);
		pango_attr_list_unref(al);
		pango_font_description_free(fd);
	};
	updateSample(fontBtn);
	g_object_set_data(G_OBJECT(fontBtn), "update", (gpointer)updateSample);
	g_signal_connect(fontBtn, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer parent) {
		GtkWidget* fc = gtk_font_chooser_dialog_new("Select a Font", GTK_WINDOW(parent));
		gtk_window_set_default_size(GTK_WINDOW(fc), 640, 640);
		gtk_window_set_resizable(GTK_WINDOW(fc), TRUE);
		gtk_font_chooser_set_filter_func(GTK_FONT_CHOOSER(fc), [](const PangoFontFamily* f, const PangoFontFace*, gpointer) -> gboolean {
			return pango_font_family_is_monospace((PangoFontFamily*)f); }, nullptr, nullptr);
		gtk_font_chooser_set_font(GTK_FONT_CHOOSER(fc), static_cast<const char*>(g_object_get_data(G_OBJECT(b), "font")));
		gtk_font_chooser_set_preview_text(GTK_FONT_CHOOSER(fc), "The quick brown fox  0O 1lI  {}[]()  ->  !=");
		if (gtk_dialog_run(GTK_DIALOG(fc)) == GTK_RESPONSE_OK) {
			gchar* f = gtk_font_chooser_get_font(GTK_FONT_CHOOSER(fc));
			if (f) {
				g_object_set_data_full(G_OBJECT(b), "font", f, g_free);
				reinterpret_cast<void (*)(GtkWidget*)>(g_object_get_data(G_OBJECT(b), "update"))(GTK_WIDGET(b));
			}
		}
		gtk_widget_destroy(fc);
	}), dlg);
	gtk_widget_set_sensitive(fontBtn, !st.font.empty());
	gtk_widget_set_sensitive(sample, !st.font.empty());
	g_object_set_data(G_OBJECT(useFont), "sample", sample);
	g_signal_connect(useFont, "toggled", G_CALLBACK(+[](GtkToggleButton* t, gpointer btn) {
		gtk_widget_set_sensitive(GTK_WIDGET(btn), gtk_toggle_button_get_active(t));
		gtk_widget_set_sensitive(GTK_WIDGET(g_object_get_data(G_OBJECT(t), "sample")), gtk_toggle_button_get_active(t));
	}), fontBtn);

	// the pages in Notepad++'s order
	{
		const char* order[] = {"General", "Editing", "Margins/Border/Edge", "New Document", "Indentation", "Highlighting", "Searching",
		                       "Backup", "Auto-Completion", "Multi-Instance & Date", "Performance", "Font"};
		int pos = 0;
		for (const char* name : order)
			for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(nb)); ++i) {
				GtkWidget* pg = gtk_notebook_get_nth_page(GTK_NOTEBOOK(nb), i);
				if (!g_strcmp0(gtk_notebook_get_tab_label_text(GTK_NOTEBOOK(nb), pg), name)) {
					gtk_notebook_reorder_child(GTK_NOTEBOOK(nb), pg, pos++);
					break;
				}
			}
	}
	gtk_widget_show_all(dlg);
	gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK));
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		auto on = [](GtkWidget* w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)) != 0; };
		// the View menu's check items apply their own settings when they change
		auto setCheck = [](const char* key, bool v) {
			auto it = app.checks.find(key);
			if (it != app.checks.end()) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), v);
		};
		setCheck("toolbar", on(toolbar));
		setCheck("ontop", on(ontop));
		setCheck("wrap", on(wrap));
		setCheck("ws", on(ws));
		setCheck("eol", on(eolv));
		setCheck("guides", on(guides));
		st.showToolbar = on(toolbar);
		st.exitLastTab = on(exitLast);
		st.dialogDir = gtk_combo_box_get_active(GTK_COMBO_BOX(dirMode));
		if (gchar* f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dirPick))) { st.dialogFolder = f; g_free(f); }
		st.alwaysOnTop = on(ontop);
		st.wordWrap = on(wrap);
		st.showWs = on(ws);
		st.showEol = on(eolv);
		st.indentGuides = on(guides);
		st.rememberSession = on(sess);
		st.autoIndent = on(indent);
		st.surroundSel = on(surround);
		st.autoComplete = on(acw.enable);
		st.autocStatus = on(acw.func) ? 0 : on(acw.word) ? 1 : 2;
		gtk_spin_button_update(GTK_SPIN_BUTTON(acw.from));
		st.autocFromLen = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(acw.from));
		st.autocBrief = on(acw.brief);
		st.funcParams = on(acw.params);
		st.autocUseTab = on(acw.tab);
		st.autocUseEnter = on(acw.enter);
		st.autocIgnoreNumbers = on(acw.ignoreNum);
		st.autoParen = on(acw.paren);
		st.autoBracket = on(acw.bracket);
		st.autoCurly = on(acw.curly);
		st.autoDQuote = on(acw.dquote);
		st.autoQuote = on(acw.quote);
		st.autoTag = on(acw.tag);
		for (int i = 0; i < 3; ++i) {
			st.pairOpen[i] = gtk_entry_get_text(GTK_ENTRY(acw.open[i]));
			st.pairClose[i] = gtk_entry_get_text(GTK_ENTRY(acw.close[i]));
		}
		// Margins/Border/Edge
		st.foldStyle = activeOf(foldR);
		st.lineNumbers = on(lnShow);
		st.lineNumDynamic = activeOf(lnR) == 0;
		st.bookmarkMargin = on(bmShow);
		st.chMargin = on(chMargin);
		st.chText = on(chText);
		st.borderWidth = (int)gtk_range_get_value(GTK_RANGE(borderW));
		st.borderEdge = !on(noEdge);
		st.padLeft = (int)gtk_range_get_value(GTK_RANGE(padL));
		st.padRight = (int)gtk_range_get_value(GTK_RANGE(padR));
		st.dfDivPart = (int)gtk_range_get_value(GTK_RANGE(dfPart));
		st.edgeColumns = gtk_entry_get_text(GTK_ENTRY(edgeText));
		st.edgeBackground = on(edgeBg);
		// Highlighting
		st.markAllCase = on(tokCase);
		st.markAllWord = on(tokWord);
		st.tagMatch = on(tagOn);
		st.tagAttr = on(tagAttr);
		st.tagNonHtml = on(tagZone);
		st.smartHighlight = on(smartOn);
		st.smartOtherView = on(smartOther);
		st.smartCase = on(smartCase);
		st.smartWord = on(smartWord);
		st.smartUseFind = on(smartFind);
		st.clickableLinks = on(links);
		// Searching
		gtk_spin_button_update(GTK_SPIN_BUTTON(inSelMin));
		gtk_spin_button_update(GTK_SPIN_BUTTON(fillMax));
		st.inSelThreshold = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(inSelMin));
		st.fifDirFromDoc = on(fifDir);
		st.fillFind = on(fillFind);
		st.fillFindMax = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(fillMax));
		st.fillFindWord = on(fillWord);
		st.findMonospace = on(findMono);
		st.findStayOpen = on(findStay);
		st.oneEntryPerLine = on(oneEntry);
		st.fifOnDisk = on(onDisk);
		// Multi-Instance & Date
		st.multiInst = activeOf(miR);
		st.dtReverse = on(dtRev);
		st.dtFormat = gtk_entry_get_text(GTK_ENTRY(dtFmt));
		if (st.dtFormat.empty()) st.dtFormat = "yyyy-MM-dd HH:mm:ss";
		st.nosessFuncList = on(nsFunc);
		st.nosessPluginPanels = on(nsPlug);
		// Performance
		gtk_spin_button_update(GTK_SPIN_BUTTON(lfMB));
		st.largeRestrict = on(lfOn);
		st.largeMB = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(lfMB));
		st.largeNoWrap = on(lfWrap);
		st.largeAutoc = on(lfAutoc);
		st.largeSmart = on(lfSmart);
		st.largeBrace = on(lfBrace);
		st.largeLink = on(lfLink);
		st.suppress2GB = on(sup2GB);
		ist->store();
		st.tabWidth = ist->defWidth;
		st.useSpaces = ist->defSpaces;
		st.langIndent = ist->work;
		st.newEol = std::max(0, gtk_combo_box_get_active(GTK_COMBO_BOX(neol)));
		st.newEnc = std::max(0, gtk_combo_box_get_active(GTK_COMBO_BOX(nenc)));
		if (const gchar* id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(nlang))) st.newLang = id;
		st.snapshot = on(snap);
		st.snapshotSeconds = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(snapSecs));
		restart_snapshot_timer();
		const char* f = static_cast<const char*>(g_object_get_data(G_OBJECT(fontBtn), "font"));
		st.font = on(useFont) && f ? f : "";
		for_all_views();
		apply_theme_all();
		apply_border_edge();
		for (Doc* d : all_docs()) {
			apply_change_history(d);
			url_hotspots(d);
		}
		find_apply_prefs();
		save_settings();
		plugins_prefs_changed();   // e.g. XML Tools greys out its "Tag auto-close"
	}
	gtk_widget_destroy(dlg);   // before freeing ist: destroying the list can emit "changed"
	delete ist;
}

static void cmd_edit_theme()
{
	std::string src = app.theme.path;
	std::string dst = src;
	if (src.compare(0, app.cfgDir.size(), app.cfgDir) != 0) {
		if (app.set.theme.empty()) dst = cfg_file("stylers.xml");
		else {
			g_mkdir_with_parents(cfg_file("themes").c_str(), 0755);
			dst = cfg_file("themes") + "/" + basename_of(src);
		}
		gchar* buf = nullptr;
		gsize len = 0;
		if (!g_file_get_contents(src.c_str(), &buf, &len, nullptr) || !g_file_set_contents(dst.c_str(), buf, len, nullptr)) {
			g_free(buf);
			error_box("Cannot copy the theme file to " + dst);
			return;
		}
		g_free(buf);
		if (!app.set.theme.empty()) app.set.theme = dst;
		load_current_theme();
		rebuild_theme_menu();
	}
	open_file(dst);
	message_box("This is your own copy of the theme. Colours are RRGGBB hex values;\nsave the file to apply the changes immediately.");
}

static void cmd_about()
{
	GtkWidget* d = gtk_about_dialog_new();
	gtk_window_set_transient_for(GTK_WINDOW(d), GTK_WINDOW(app.win));
	gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(d), "Lexpad");
	gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(d), APP_VERSION);
	gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(d),
		"A native GTK 3 source code editor derived from the Notepad++ source code.\n"
		"Uses Scintilla & Lexilla, and Notepad++'s language definitions,\nthemes and auto-completion files.\n\n"
		"Notepad++ is a trademark of Don Ho. This project is not affiliated\nwith or endorsed by the Notepad++ project.");
	gtk_about_dialog_set_copyright(GTK_ABOUT_DIALOG(d), "Notepad++ \xC2\xA9 Don Ho and contributors\nScintilla & Lexilla \xC2\xA9 Neil Hodgson");
	gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(d), GTK_LICENSE_GPL_3_0);
	gtk_about_dialog_set_website(GTK_ABOUT_DIALOG(d), "https://github.com/oreillymj/lexpad");
	if (GdkPixbuf* pb = icon_pix("app.png", 128)) gtk_about_dialog_set_logo(GTK_ABOUT_DIALOG(d), pb);
	gtk_dialog_run(GTK_DIALOG(d));
	gtk_widget_destroy(d);
}

// ================================================================ menus
static void run_cmd(GtkWidget*, gpointer p) { reinterpret_cast<Cmd>(p)(); }

static void add_accel(GtkWidget* it, const char* accel, bool visible)
{
	if (!accel) return;
	guint key;
	GdkModifierType mods;
	gtk_accelerator_parse(accel, &key, &mods);
	if (key) gtk_widget_add_accelerator(it, "activate", app.accel, key, mods, visible ? GTK_ACCEL_VISIBLE : (GtkAccelFlags)0);
}

static GtkWidget* submenu(GtkWidget* parent, const char* label)
{
	GtkWidget* item = gtk_menu_item_new_with_mnemonic(label);
	GtkWidget* m = gtk_menu_new();
	gtk_menu_set_accel_group(GTK_MENU(m), app.accel);
	gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), m);
	gtk_menu_shell_append(GTK_MENU_SHELL(parent), item);
	return m;
}

static GtkWidget* item(GtkWidget* menu, const char* label, Cmd cb, const char* accel = nullptr, const char* accel2 = nullptr)
{
	GtkWidget* it = gtk_menu_item_new_with_mnemonic(label);
	add_accel(it, accel, true);
	add_accel(it, accel2, false);
	g_signal_connect(it, "activate", G_CALLBACK(run_cmd), reinterpret_cast<gpointer>(cb));
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
	return it;
}

static void sep(GtkWidget* menu) { gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new()); }

using CheckCb = void (*)(bool);
static void on_check(GtkCheckMenuItem* it, gpointer p)
{
	if (app.syncing) return;
	bool a = gtk_check_menu_item_get_active(it);
	reinterpret_cast<CheckCb>(p)(a);
	const char* key = (const char*)g_object_get_data(G_OBJECT(it), "key");
	auto tb = key ? app.toggles.find(key) : app.toggles.end();
	if (tb != app.toggles.end()) {
		app.syncing = true;
		gtk_toggle_tool_button_set_active(GTK_TOGGLE_TOOL_BUTTON(tb->second), a);
		app.syncing = false;
	}
}

static GtkWidget* check_item(GtkWidget* menu, const char* key, const char* label, bool on, CheckCb cb, const char* accel = nullptr)
{
	GtkWidget* it = gtk_check_menu_item_new_with_mnemonic(label);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), on);
	g_object_set_data_full(G_OBJECT(it), "key", g_strdup(key), g_free);
	add_accel(it, accel, true);
	g_signal_connect(it, "toggled", G_CALLBACK(on_check), reinterpret_cast<gpointer>(cb));
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
	app.checks[key] = it;
	return it;
}

static void set_check(const char* key, bool on)
{
	auto it = app.checks.find(key);
	if (it != app.checks.end()) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), on);
}

GtkWidget* editor_menu_item(int idm)
{
	auto it = app.idmItems.find(idm);
	return it == app.idmItems.end() ? nullptr : it->second;
}

void editor_set_check_quietly(GtkWidget* item, bool on)
{
	app.syncing = true;
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item), on);
	app.syncing = false;
}

static void rebuild_recent_menu()
{
	if (!app.recentMenu) return;
	GList* ch = gtk_container_get_children(GTK_CONTAINER(app.recentMenu));
	for (GList* l = ch; l; l = l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
	g_list_free(ch);
	int n = 0;
	for (const auto& p : app.set.recent) {
		std::string label = std::to_string(++n) + ": " + p;
		GtkWidget* it = gtk_menu_item_new_with_label(label.c_str());
		g_object_set_data_full(G_OBJECT(it), "path", g_strdup(p.c_str()), g_free);
		g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem* i, gpointer) { open_file((const char*)g_object_get_data(G_OBJECT(i), "path")); }), nullptr);
		gtk_menu_shell_append(GTK_MENU_SHELL(app.recentMenu), it);
	}
	if (!app.set.recent.empty()) {
		sep(app.recentMenu);
		item(app.recentMenu, "Empty Recent Files List", [] { app.set.recent.clear(); rebuild_recent_menu(); });
	} else {
		GtkWidget* it = gtk_menu_item_new_with_label("(empty)");
		gtk_widget_set_sensitive(it, FALSE);
		gtk_menu_shell_append(GTK_MENU_SHELL(app.recentMenu), it);
	}
	gtk_widget_show_all(app.recentMenu);
}

static std::vector<std::string> theme_files()
{
	std::map<std::string, std::string> byName;
	for (const std::string& dir : {app.dataDir + "/themes", cfg_file("themes")}) {
		GDir* d = g_dir_open(dir.c_str(), 0, nullptr);
		if (!d) continue;
		while (const char* n = g_dir_read_name(d))
			if (g_str_has_suffix(n, ".xml")) byName[n] = dir + "/" + n;
		g_dir_close(d);
	}
	std::vector<std::string> v;
	for (auto& kv : byName) v.push_back(kv.second);
	return v;
}

static void rebuild_theme_menu()
{
	if (!app.themeMenu) return;
	GList* ch = gtk_container_get_children(GTK_CONTAINER(app.themeMenu));
	for (GList* l = ch; l; l = l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
	g_list_free(ch);
	GSList* group = nullptr;
	std::vector<std::pair<std::string, std::string>> entries{{"Default (stylers.xml)", ""}};
	for (auto& p : theme_files()) {
		std::string n = basename_of(p);
		entries.push_back({n.substr(0, n.size() - 4), p});
	}
	app.syncing = true;
	for (auto& e : entries) {
		GtkWidget* it = gtk_radio_menu_item_new_with_label(group, e.first.c_str());
		group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(it));
		g_object_set_data_full(G_OBJECT(it), "path", g_strdup(e.second.c_str()), g_free);
		if (e.second == app.set.theme) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), TRUE);
		g_signal_connect(it, "toggled", G_CALLBACK(+[](GtkCheckMenuItem* i, gpointer) {
			if (app.syncing || !gtk_check_menu_item_get_active(i)) return;
			app.set.theme = (const char*)g_object_get_data(G_OBJECT(i), "path");
			load_current_theme();
			apply_theme_all();
			save_settings();
		}), nullptr);
		gtk_menu_shell_append(GTK_MENU_SHELL(app.themeMenu), it);
	}
	app.syncing = false;
	gtk_widget_show_all(app.themeMenu);
}

static void on_lang(GtkMenuItem*, gpointer p)
{
	if (Doc* d = cur()) {
		apply_language(d, static_cast<const LangInfo*>(p)->name);
		d->langDefault = false;
		doc_lang_changed(d);
	}
}

void doc_lang_changed(Doc* d)
{
	if (d == current_doc()) {
		sync_doc_menus(d);
		update_status();
	}
	plugins_notify(PEv::LangChanged, d);
}

bool reload_document(Doc* d) { return reload_doc(d); }

// Notepad++ menu command ids, for plugins that send NPPM_MENUCOMMAND
static void cmd_shortcut_mapper();   // Settings > Shortcut Mapper (below)

bool app_menu_command(int idm)
{
	Doc* d = cur();
	switch (idm) {
	case IDM_FILE_NEW: new_doc(); return true;
	case IDM_FILE_RENAME: cmd_rename(); return true;
	case IDM_FILE_OPENFOLDERASWORKSPACE: workspace_open_folder_dialog(); return true;
	case IDM_EDIT_COLUMNMODE: column_editor(); return true;
	case IDM_SEARCH_FINDINCREMENT: incsearch_show(true); return true;
	case IDM_MACRO_SAVECURRENTMACRO: macro_save(); return true;
	case IDM_SETTING_SHORTCUT_MAPPER: cmd_shortcut_mapper(); return true;
	case IDM_VIEW_DOCLIST: set_check("doclist", !app.set.docList); return true;
	case IDM_VIEW_FILEBROWSER: set_check("workspace", !app.set.workspace); return true;
	case IDM_VIEW_FUNC_LIST: set_check("funclist", !app.set.funcList); return true;
	case IDM_EDIT_MULTISELECTALL: cmd_multiselect(true, 0); return true;
	case IDM_EDIT_MULTISELECTALLMATCHCASE: cmd_multiselect(true, SCFIND_MATCHCASE); return true;
	case IDM_EDIT_MULTISELECTALLWHOLEWORD: cmd_multiselect(true, SCFIND_WHOLEWORD); return true;
	case IDM_EDIT_MULTISELECTALLMATCHCASEWHOLEWORD: cmd_multiselect(true, SCFIND_MATCHCASE | SCFIND_WHOLEWORD); return true;
	case IDM_EDIT_MULTISELECTNEXT: cmd_multiselect(false, 0); return true;
	case IDM_EDIT_MULTISELECTNEXTMATCHCASE: cmd_multiselect(false, SCFIND_MATCHCASE); return true;
	case IDM_EDIT_MULTISELECTNEXTWHOLEWORD: cmd_multiselect(false, SCFIND_WHOLEWORD); return true;
	case IDM_EDIT_MULTISELECTNEXTMATCHCASEWHOLEWORD: cmd_multiselect(false, SCFIND_MATCHCASE | SCFIND_WHOLEWORD); return true;
	case IDM_EDIT_MULTISELECTUNDO: cmd_multiselect_undo(); return true;
	case IDM_EDIT_MULTISELECTSSKIP: cmd_multiselect_skip(); return true;
	case IDM_FILE_OPEN: cmd_open(); return true;
	case IDM_FILE_RELOAD: cmd_reload(); return true;
	case IDM_FILE_SAVE: return d && save_doc(d, false);
	case IDM_FILE_SAVEAS: return d && save_doc(d, true);
	case IDM_FILE_SAVEALL: cmd_save_all(); return true;
	case IDM_FILE_CLOSE: return d && close_doc(d);
	case IDM_FILE_CLOSEALL: cmd_close_all(false); return true;
	case IDM_EDIT_UNDO: sci_cmd(SCI_UNDO); return true;
	case IDM_EDIT_REDO: sci_cmd(SCI_REDO); return true;
	case IDM_EDIT_CUT: sci_cmd(SCI_CUT); return true;
	case IDM_EDIT_COPY: sci_cmd(SCI_COPY); return true;
	case IDM_EDIT_PASTE: sci_cmd(SCI_PASTE); return true;
	case IDM_EDIT_SELECTALL: sci_cmd(SCI_SELECTALL); return true;
	case IDM_EDIT_TRIMTRAILING: if (d) cmd_lines(d, 4); return true;
	case IDM_EDIT_TRIMLINEHEAD: if (d) cmd_lines(d, 5); return true;
	case IDM_EDIT_TAB2SW: if (d) cmd_lines(d, 7); return true;
	case IDM_FORMAT_TODOS: set_eol(SC_EOL_CRLF); return true;
	case IDM_FORMAT_TOUNIX: set_eol(SC_EOL_LF); return true;
	case IDM_FORMAT_TOMAC: set_eol(SC_EOL_CR); return true;
	// Text is always held as UTF-8, so "encode in" and "convert to" both just choose how it is saved
	case IDM_FORMAT_ANSI: case IDM_FORMAT_CONV2_ANSI: set_encoding(Enc::ANSI); return true;
	case IDM_FORMAT_AS_UTF_8: case IDM_FORMAT_CONV2_AS_UTF_8: set_encoding(Enc::UTF8); return true;
	case IDM_FORMAT_UTF_8: case IDM_FORMAT_CONV2_UTF_8: set_encoding(Enc::UTF8_BOM); return true;
	case IDM_FORMAT_UTF_16BE: case IDM_FORMAT_CONV2_UTF_16BE: set_encoding(Enc::UTF16BE); return true;
	case IDM_FORMAT_UTF_16LE: case IDM_FORMAT_CONV2_UTF_16LE: set_encoding(Enc::UTF16LE); return true;
	case IDM_VIEW_ZOOMIN: sci_cmd(SCI_ZOOMIN); return true;
	case IDM_VIEW_ZOOMOUT: sci_cmd(SCI_ZOOMOUT); return true;
	case IDM_VIEW_GOTO_ANOTHER_VIEW: if (d) move_to_other_view(d); return true;
	case IDM_VIEW_CLONE_TO_ANOTHER_VIEW: if (d) clone_to_other_view(d); return true;
	case IDM_VIEW_SWITCHTO_OTHER_VIEW: switch_to_other_view(); return true;
	case IDM_VIEW_SYNSCROLLV: set_check("syncv", !app.syncScrollV); return true;   // toggles, like the menu item
	case IDM_VIEW_SYNSCROLLH: set_check("synch", !app.syncScrollH); return true;
	case IDM_VIEW_TAB_NEXT: case IDM_VIEW_TAB_PREV: {
		GtkWidget* nb = view_notebook(active_view());
		int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(nb)), c = gtk_notebook_get_current_page(GTK_NOTEBOOK(nb));
		if (n > 0) gtk_notebook_set_current_page(GTK_NOTEBOOK(nb), (c + (idm == IDM_VIEW_TAB_NEXT ? 1 : n - 1)) % n);
		return true;
	}
	case IDM_VIEW_TAB_MOVEFORWARD: case IDM_VIEW_TAB_MOVEBACKWARD: {   // move the current tab one place
		GtkNotebook* nb = GTK_NOTEBOOK(view_notebook(active_view()));
		int n = gtk_notebook_get_n_pages(nb), c = gtk_notebook_get_current_page(nb);
		int to = c + (idm == IDM_VIEW_TAB_MOVEFORWARD ? 1 : -1);
		if (c >= 0 && to >= 0 && to < n) gtk_notebook_reorder_child(nb, gtk_notebook_get_nth_page(nb, c), to);
		return true;
	}
	case IDM_EDIT_TOGGLEREADONLY: if (d) set_check("readonly", !SS(d->sci, SCI_GETREADONLY)); return true;
	default: return false;
	}
}

static void cmd_udl_import();
static void cmd_udl_folder();
static void cmd_udl_reload();

static void build_language_menu(GtkWidget* m)
{
	GtkWidget* normal = gtk_menu_item_new_with_label("None (Normal Text)");
	g_signal_connect(normal, "activate", G_CALLBACK(on_lang), (gpointer)lang_info("normal"));
	gtk_menu_shell_append(GTK_MENU_SHELL(m), normal);
	sep(m);
	std::vector<const LangInfo*> v;
	for (const auto& l : lang_table())
		if (strcmp(l.name, "normal") != 0 && (lang_def(l.name) || !strcmp(l.lexer, "null"))) v.push_back(&l);
	std::sort(v.begin(), v.end(), [](const LangInfo* a, const LangInfo* b) { return g_ascii_strcasecmp(a->shortName, b->shortName) < 0; });
	std::map<char, GtkWidget*> letters;
	for (const LangInfo* l : v) {
		char c = (char)g_ascii_toupper(l->shortName[0]);
		if (!letters.count(c)) letters[c] = submenu(m, std::string(1, c).c_str());
		GtkWidget* it = gtk_menu_item_new_with_label(l->shortName);
		g_signal_connect(it, "activate", G_CALLBACK(on_lang), (gpointer)l);
		gtk_menu_shell_append(GTK_MENU_SHELL(letters[c]), it);
	}

	// User Defined Languages (as Notepad++: the tools in a submenu, then each language)
	sep(m);
	GtkWidget* um = submenu(m, "User Defined Language");
	item(um, "Import...", cmd_udl_import);
	item(um, "Open User Defined Language Folder...", cmd_udl_folder);
	item(um, "Reload User Defined Languages", cmd_udl_reload);
	sep(um);
	item(um, "User Defined Languages Collection (GitHub)", [] {
		g_app_info_launch_default_for_uri("https://github.com/notepad-plus-plus/userDefinedLanguages", nullptr, nullptr);
	});
	for (const auto& u : app.udls) {
		GtkWidget* it = gtk_menu_item_new_with_label(u.name.c_str());
		g_object_set_data_full(G_OBJECT(it), "udl", g_strdup(("udl:" + u.name).c_str()), g_free);
		g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem* i, gpointer) {
			if (Doc* d = cur()) {
				apply_language(d, static_cast<const char*>(g_object_get_data(G_OBJECT(i), "udl")));
				doc_lang_changed(d);
			}
		}), nullptr);
		gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
	}
}

// the menu bar's Language menu, rebuilt when the User Defined Languages change
static GtkWidget* g_langMenu = nullptr;

static void reload_udls()
{
	udl_load_all();
	if (g_langMenu) {
		GList* kids = gtk_container_get_children(GTK_CONTAINER(g_langMenu));
		for (GList* k = kids; k; k = k->next) gtk_widget_destroy(GTK_WIDGET(k->data));
		g_list_free(kids);
		build_language_menu(g_langMenu);
		gtk_widget_show_all(g_langMenu);
	}
	// documents in a UDL pick up its new definition (one that's gone becomes normal text)
	// and plain text files with a new UDL's extension switch to it
	for (Doc* d : all_docs()) {
		std::string want;
		if (is_udl(d->lang)) want = udl_find(d->lang) ? d->lang : "normal";
		else if (d->lang == "normal" && !d->path.empty()) want = udl_for_file(basename_of(d->path));
		if (want.empty()) continue;
		apply_language(d, want);
		doc_lang_changed(d);
	}
}

static void cmd_udl_reload() { reload_udls(); }

static void cmd_udl_folder()
{
	g_mkdir_with_parents(udl_dir().c_str(), 0700);
	gchar* uri = g_filename_to_uri(udl_dir().c_str(), nullptr, nullptr);
	if (uri && !g_app_info_launch_default_for_uri(uri, nullptr, nullptr)) message_box("The User Defined Language folder is\n" + udl_dir());
	g_free(uri);
}

// copies Notepad++ UDL files into the folder and loads them
static void cmd_udl_import()
{
	GtkWidget* dlg = gtk_file_chooser_dialog_new("Import User Defined Language", GTK_WINDOW(app.win), GTK_FILE_CHOOSER_ACTION_OPEN,
	                                             "_Cancel", GTK_RESPONSE_CANCEL, "_Import", GTK_RESPONSE_ACCEPT, nullptr);
	gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dlg), TRUE);
	GtkFileFilter* f = gtk_file_filter_new();
	gtk_file_filter_set_name(f, "User Defined Language files (*.xml)");
	gtk_file_filter_add_pattern(f, "*.xml");
	gtk_file_filter_add_pattern(f, "*.XML");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), f);
	GSList* files = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT ? gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(dlg)) : nullptr;
	gtk_widget_destroy(dlg);
	if (!files) return;
	g_mkdir_with_parents(udl_dir().c_str(), 0700);
	std::string done, failed;
	for (GSList* l = files; l; l = l->next) {
		std::string src = static_cast<char*>(l->data);
		std::vector<UdlDef> defs;
		std::string err;
		if (!udl_parse_file(src, defs, &err)) {
			failed += "\n" + basename_of(src) + ": " + err;
			continue;
		}
		std::string dst = udl_dir() + "/" + basename_of(src);
		gchar* buf = nullptr;
		gsize len = 0;
		if (abs_path(src) != abs_path(dst) &&
		    !(g_file_get_contents(src.c_str(), &buf, &len, nullptr) && g_file_set_contents(dst.c_str(), buf, (gssize)len, nullptr))) {
			failed += "\n" + basename_of(src) + ": cannot copy it to " + udl_dir();
		} else {
			for (const auto& u : defs) done += "\n" + u.name;
		}
		g_free(buf);
	}
	g_slist_free_full(files, g_free);
	reload_udls();
	std::string msg;
	if (!done.empty()) msg = "Imported:" + done;
	if (!failed.empty()) msg += std::string(msg.empty() ? "" : "\n\n") + "Not imported:" + failed;
	message_box(msg);
}

// Apply Colour to Tab: 0 removes the colour
void set_tab_color(Doc* d, int c)
{
	if (!d || !d->tabBox) return;
	d->tabColor = c < 0 || c > 5 ? 0 : c;
	GtkWidget* box = gtk_bin_get_child(GTK_BIN(d->tabBox));
	GtkStyleContext* sc = gtk_widget_get_style_context(box ? box : d->tabBox);
	for (int i = 1; i <= 5; ++i) gtk_style_context_remove_class(sc, ("npp-tabcolor-" + std::to_string(i)).c_str());
	if (d->tabColor) gtk_style_context_add_class(sc, ("npp-tabcolor-" + std::to_string(d->tabColor)).c_str());
}

// the notebook and position of a document's tab
static int tab_index(Doc* d, GtkNotebook** nbOut)
{
	GtkNotebook* nb = GTK_NOTEBOOK(view_notebook(doc_view(d)));
	if (nbOut) *nbOut = nb;
	int n = gtk_notebook_get_n_pages(nb);
	for (int i = 0; i < n; ++i)
		if (gtk_notebook_get_tab_label(nb, gtk_notebook_get_nth_page(nb, i)) == d->tabBox) return i;
	return -1;
}

static void move_tab_to(Doc* d, int where)   // where: 0 start, 1 end, 2 forward, 3 backward
{
	GtkNotebook* nb;
	int i = tab_index(d, &nb);
	if (i < 0) return;
	int n = gtk_notebook_get_n_pages(nb);
	int to = where == 0 ? 0 : where == 1 ? n - 1 : where == 2 ? i + 1 : i - 1;
	if (to >= 0 && to < n && to != i) gtk_notebook_reorder_child(nb, gtk_notebook_get_nth_page(nb, i), to);
}

// close the tabs of the current view to the left (-1) or right (1) of the current one, or (0) the unchanged ones
static void close_tabs(int which)
{
	Doc* c = cur();
	if (!c) return;
	std::vector<Doc*> docs = view_docs(doc_view(c));
	int ci = -1;
	for (size_t i = 0; i < docs.size(); ++i) if (docs[i] == c) ci = (int)i;
	for (int i = (int)docs.size() - 1; i >= 0; --i) {
		Doc* d = docs[(size_t)i];
		bool close = which < 0 ? i < ci : which > 0 ? i > ci : !doc_modified(d);
		if (close && !close_doc(d)) return;
	}
}

// the editor's right-click menu (as Notepad++'s, plus Open/Copy Link on a link)
static void popup_and_free(GtkWidget* m);
static std::string g_ctxUrl;
void editor_context_menu(Doc* d, sptr_t pos)
{
	GtkWidget* s = d->sci;
	switch_to(d);
	g_ctxUrl = url_at(d, pos);
	GtkWidget* m = gtk_menu_new();
	bool sel = !SS(s, SCI_GETSELECTIONEMPTY), ro = SS(s, SCI_GETREADONLY) != 0;
	gtk_widget_set_sensitive(item(m, "_Undo", [] { sci_cmd(SCI_UNDO); }), SS(s, SCI_CANUNDO) != 0);
	gtk_widget_set_sensitive(item(m, "_Redo", [] { sci_cmd(SCI_REDO); }), SS(s, SCI_CANREDO) != 0);
	sep(m);
	gtk_widget_set_sensitive(item(m, "Cu_t", [] { sci_cmd(SCI_CUT); }), sel && !ro);
	gtk_widget_set_sensitive(item(m, "_Copy", [] { sci_cmd(SCI_COPY); }), sel);
	gtk_widget_set_sensitive(item(m, "_Paste", [] { sci_cmd(SCI_PASTE); }), SS(s, SCI_CANPASTE) != 0);
	gtk_widget_set_sensitive(item(m, "_Delete", [] { sci_cmd(SCI_CLEAR); }), sel && !ro);
	item(m, "Select _All", [] { sci_cmd(SCI_SELECTALL); });
	if (!g_ctxUrl.empty()) {
		sep(m);
		item(m, "Open _Link", [] {
			GError* err = nullptr;
			if (!gtk_show_uri_on_window(GTK_WINDOW(app.win), g_ctxUrl.c_str(), GDK_CURRENT_TIME, &err)) {
				error_box("Cannot open " + g_ctxUrl + (err ? std::string(":\n") + err->message : std::string()));
				g_clear_error(&err);
			}
		});
		item(m, "Copy Lin_k", [] { copy_to_clipboard(g_ctxUrl); });
	}
	sep(m);
	GtkWidget* up = item(m, "UPPERCASE", [] { cmd_case(cur(), 0); });
	GtkWidget* lo = item(m, "lowercase", [] { cmd_case(cur(), 1); });
	gtk_widget_set_sensitive(up, sel && !ro);
	gtk_widget_set_sensitive(lo, sel && !ro);
	sep(m);
	gtk_widget_set_sensitive(item(m, "Toggle Single Line Comment", [] { cmd_toggle_comment(cur(), 0); }), !ro);
	gtk_widget_set_sensitive(item(m, "Block Comment", [] { cmd_toggle_comment(cur(), 3); }), !ro);
	popup_and_free(m);
}

// the menu of a tab (as Notepad++'s)
static void tab_menu(Doc* d, GdkEvent* ev)
{
	GtkWidget* m = gtk_menu_new();
	item(m, "Close", [] { close_tab(cur()); });
	item(m, "Close All BUT This", [] { cmd_close_all(true); });
	item(m, "Close All to the Left", [] { close_tabs(-1); });
	item(m, "Close All to the Right", [] { close_tabs(1); });
	item(m, "Close All Unchanged", [] { close_tabs(0); });
	sep(m);
	item(m, "Save", [] { save_doc(cur(), false); });
	item(m, "Save As...", [] { save_doc(cur(), true); });
	GtkWidget* rl = item(m, "Reload from Disk", cmd_reload);
	sep(m);
	GtkWidget* of = item(m, "Open Containing Folder", cmd_open_folder);
	GtkWidget* ot = item(m, "Open Terminal Here", cmd_open_terminal);
	sep(m);
	GtkWidget* ro = gtk_check_menu_item_new_with_label("Read-Only");
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(ro), SS(d->sci, SCI_GETREADONLY) != 0);
	g_signal_connect(ro, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
		if (Doc* c = cur()) set_check("readonly", !SS(c->sci, SCI_GETREADONLY));
	}), nullptr);
	gtk_menu_shell_append(GTK_MENU_SHELL(m), ro);
	sep(m);

	GtkWidget* cp = submenu(m, "Copy to Clipboard");
	item(cp, "Copy Full File Path", [] { copy_to_clipboard(cur()->path.empty() ? doc_title(cur()) : cur()->path); });
	item(cp, "Copy Filename", [] { copy_to_clipboard(doc_title(cur())); });
	GtkWidget* cd = item(cp, "Copy Current Dir. Path", [] { copy_to_clipboard(dirname_of(cur()->path)); });

	GtkWidget* mv = submenu(m, "Move Document");
	GtkNotebook* nb;
	int idx = tab_index(d, &nb), n = gtk_notebook_get_n_pages(nb);
	GtkWidget* ms = item(mv, "Move to Start", [] { move_tab_to(cur(), 0); });
	GtkWidget* me = item(mv, "Move to End", [] { move_tab_to(cur(), 1); });
	GtkWidget* mf = item(mv, "Move Tab Forward", [] { move_tab_to(cur(), 2); });
	GtkWidget* mb = item(mv, "Move Tab Backward", [] { move_tab_to(cur(), 3); });
	sep(mv);
	item(mv, "Move to Other View", [] { move_to_other_view(cur()); });
	item(mv, "Clone to Other View", [] { clone_to_other_view(cur()); });
	gtk_widget_set_sensitive(ms, idx > 0);
	gtk_widget_set_sensitive(mb, idx > 0);
	gtk_widget_set_sensitive(me, idx < n - 1);
	gtk_widget_set_sensitive(mf, idx < n - 1);

	GtkWidget* col = submenu(m, "Apply Colour to Tab");
	static const char* names[] = { "Remove Colour", "Apply Colour 1 (yellow)", "Apply Colour 2 (green)", "Apply Colour 3 (blue)",
	                               "Apply Colour 4 (orange)", "Apply Colour 5 (pink)" };
	for (int c = 1; c <= 5; ++c) {
		GtkWidget* it = gtk_check_menu_item_new_with_label(names[c]);
		gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(it), TRUE);
		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), d->tabColor == c);
		// a swatch of the colour on the label
		GtkStyleContext* sc = gtk_widget_get_style_context(gtk_bin_get_child(GTK_BIN(it)));
		gtk_style_context_add_class(sc, ("npp-tabcolor-" + std::to_string(c)).c_str());
		g_object_set_data(G_OBJECT(it), "color", GINT_TO_POINTER(c));
		g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem* i, gpointer) {
			set_tab_color(cur(), GPOINTER_TO_INT(g_object_get_data(G_OBJECT(i), "color")));
		}), nullptr);
		gtk_menu_shell_append(GTK_MENU_SHELL(col), it);
	}
	sep(col);
	GtkWidget* rm = item(col, names[0], [] { set_tab_color(cur(), 0); });
	gtk_widget_set_sensitive(rm, d->tabColor != 0);

	if (d->path.empty()) {
		for (GtkWidget* w : { cd, of, ot, rl }) gtk_widget_set_sensitive(w, FALSE);
	}
	gtk_widget_show_all(m);
	g_signal_connect(m, "deactivate", G_CALLBACK(+[](GtkMenuShell* w, gpointer) {
		g_idle_add([](gpointer p) -> gboolean { gtk_widget_destroy(GTK_WIDGET(p)); return G_SOURCE_REMOVE; }, w);
	}), nullptr);
	gtk_menu_popup_at_pointer(GTK_MENU(m), ev);
}

// right-click in the bookmark margin (as Notepad++)
void bookmark_margin_menu(Doc* d)
{
	(void)d;
	GtkWidget* m = gtk_menu_new();
	auto shortcut = [](GtkWidget* it, const char* accel) {
		// show the main menu's shortcut without registering it a second time
		guint key;
		GdkModifierType mods;
		gtk_accelerator_parse(accel, &key, &mods);
		GtkWidget* l = gtk_bin_get_child(GTK_BIN(it));
		if (GTK_IS_ACCEL_LABEL(l)) gtk_accel_label_set_accel(GTK_ACCEL_LABEL(l), key, mods);
	};
	shortcut(item(m, "Toggle Bookmark", [] { cmd_bookmark(cur(), 0); }), "<Control>F2");
	shortcut(item(m, "Next Bookmark", [] { cmd_bookmark(cur(), 1); }), "F2");
	shortcut(item(m, "Previous Bookmark", [] { cmd_bookmark(cur(), 2); }), "<Shift>F2");
	item(m, "Clear All Bookmarks", [] { cmd_bookmark(cur(), 3); });
	sep(m);
	item(m, "Cut Bookmarked Lines", [] { cmd_bookmark(cur(), 6); });
	item(m, "Copy Bookmarked Lines", [] { cmd_bookmark(cur(), 4); });
	item(m, "Paste to (Replace) Bookmarked Lines", [] { cmd_bookmark(cur(), 7); });
	item(m, "Remove Bookmarked Lines", [] { cmd_bookmark(cur(), 5); });
	item(m, "Remove Unmarked Lines", [] { cmd_bookmark(cur(), 8); });
	item(m, "Inverse Bookmark", [] { cmd_bookmark(cur(), 9); });
	gtk_widget_show_all(m);
	g_signal_connect(m, "deactivate", G_CALLBACK(+[](GtkMenuShell* w, gpointer) {
		g_idle_add([](gpointer p) -> gboolean { gtk_widget_destroy(GTK_WIDGET(p)); return G_SOURCE_REMOVE; }, w);
	}), nullptr);
	gtk_menu_popup_at_pointer(GTK_MENU(m), nullptr);
}

static std::vector<std::pair<GtkWidget*, std::string>> g_tbImages;

void refresh_toolbar_icons()
{
	std::string dir = theme_is_dark() ? "toolbar-dark/" : "toolbar/";
	for (auto& ti : g_tbImages) {
		GdkPixbuf* pb = icon_pix(dir + ti.second + ".png", 20);
		if (!pb) pb = icon_pix("toolbar/" + ti.second + ".png", 20);
		if (pb) gtk_image_set_from_pixbuf(GTK_IMAGE(ti.first), pb);
	}
}

static GtkWidget* tb_image(const char* icon, const char* fallback)
{
	GtkWidget* img = gtk_image_new_from_icon_name(fallback, GTK_ICON_SIZE_SMALL_TOOLBAR);
	g_tbImages.push_back({img, icon});
	return img;
}

static void tb_button(const char* icon, const char* fallback, const char* tip, Cmd cb)
{
	GtkWidget* img = tb_image(icon, fallback);
	GtkToolItem* b = gtk_tool_button_new(img, tip);
	gtk_tool_item_set_tooltip_text(b, tip);
	g_signal_connect(b, "clicked", G_CALLBACK(run_cmd), reinterpret_cast<gpointer>(cb));
	gtk_toolbar_insert(GTK_TOOLBAR(app.toolbar), b, -1);
}

static void tb_toggle(const char* icon, const char* fallback, const char* tip, const char* key)
{
	GtkWidget* img = tb_image(icon, fallback);
	GtkToolItem* b = gtk_toggle_tool_button_new();
	gtk_tool_button_set_icon_widget(GTK_TOOL_BUTTON(b), img);
	gtk_tool_item_set_tooltip_text(b, tip);
	auto it = app.checks.find(key);
	if (it != app.checks.end()) gtk_toggle_tool_button_set_active(GTK_TOGGLE_TOOL_BUTTON(b), gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(it->second)));
	g_object_set_data_full(G_OBJECT(b), "key", g_strdup(key), g_free);
	g_signal_connect(b, "toggled", G_CALLBACK(+[](GtkToggleToolButton* t, gpointer) {
		if (app.syncing) return;
		set_check((const char*)g_object_get_data(G_OBJECT(t), "key"), gtk_toggle_tool_button_get_active(t));
	}), nullptr);
	app.toggles[key] = GTK_WIDGET(b);
	gtk_toolbar_insert(GTK_TOOLBAR(app.toolbar), b, -1);
}

static void tb_sep() { gtk_toolbar_insert(GTK_TOOLBAR(app.toolbar), gtk_separator_tool_item_new(), -1); }

// ---------------------------------------------------------------- shortcuts
static GtkWidget* g_menuBar = nullptr;

static std::string strip_mnemonic(const char* l)
{
	std::string r;
	for (const char* p = l ? l : ""; *p; ++p)
		if (*p != '_') r += *p;
	return r;
}

// the menu item using a shortcut ("Edit > Copy"), or "": its accelerator in the window's accel group,
// or an accelerator only shown on its label (handled elsewhere, e.g. some plugin commands)
static std::string find_accel_in(GtkWidget* menu, const std::string& path, guint key, GdkModifierType mods)
{
	guint n = 0;
	GtkAccelGroupEntry* entries = gtk_accel_group_query(app.accel, key, mods, &n);
	std::string found;
	GList* kids = gtk_container_get_children(GTK_CONTAINER(menu));
	for (GList* l = kids; l && found.empty(); l = l->next) {
		if (!GTK_IS_MENU_ITEM(l->data) || GTK_IS_SEPARATOR_MENU_ITEM(l->data)) continue;
		GtkMenuItem* mi = GTK_MENU_ITEM(l->data);
		std::string label = strip_mnemonic(gtk_menu_item_get_label(mi));
		std::string here = path.empty() ? label : path + " > " + label;
		GtkWidget* child = gtk_bin_get_child(GTK_BIN(mi));
		if (child && GTK_IS_ACCEL_LABEL(child)) {
			guint k = 0;
			GdkModifierType m = (GdkModifierType)0;
			gtk_accel_label_get_accel(GTK_ACCEL_LABEL(child), &k, &m);
			if (k && gdk_keyval_to_lower(k) == gdk_keyval_to_lower(key) && m == mods) found = here;
		}
		if (found.empty() && n) {
			GList* cl = gtk_widget_list_accel_closures(GTK_WIDGET(mi));
			for (GList* c = cl; c && found.empty(); c = c->next)
				for (guint i = 0; i < n; ++i)
					if (entries[i].closure == c->data) found = here;
			g_list_free(cl);
		}
		if (found.empty())
			if (GtkWidget* sub = gtk_menu_item_get_submenu(mi)) found = find_accel_in(sub, here, key, mods);
	}
	g_list_free(kids);
	return found;
}

std::string shortcut_owner(const std::string& accel)
{
	guint key = 0;
	GdkModifierType mods = (GdkModifierType)0;
	gtk_accelerator_parse(accel.c_str(), &key, &mods);
	if (!key || !g_menuBar) return "";
	return find_accel_in(g_menuBar, "", key, mods);
}

// ---------------------------------------------------------------- Settings > Shortcut Mapper
// Every command of the menus (plugins' included) with its shortcut; changes are kept in
// ~/.lexpad/shortcuts.ini as "Menu > Item = <Control>k" (empty: no shortcut).
struct MenuCmd { std::string path; GtkWidget* item; };
static std::map<std::string, std::string> g_defaultAccels;   // the shortcuts before any change

static void collect_cmds(GtkWidget* menu, const std::string& path, std::vector<MenuCmd>& out)
{
	if (menu == app.recentMenu || menu == app.themeMenu) return;   // lists that change by themselves
	GList* kids = gtk_container_get_children(GTK_CONTAINER(menu));
	for (GList* l = kids; l; l = l->next) {
		if (!GTK_IS_MENU_ITEM(l->data) || GTK_IS_SEPARATOR_MENU_ITEM(l->data)) continue;
		GtkMenuItem* mi = GTK_MENU_ITEM(l->data);
		if (g_object_get_data(G_OBJECT(mi), "saved-macro")) continue;   // Macro > Modify Shortcut/Delete Macro
		std::string label = strip_mnemonic(gtk_menu_item_get_label(mi));
		if (label.empty()) continue;
		std::string here = path.empty() ? label : path + " > " + label;
		if (GtkWidget* sub = gtk_menu_item_get_submenu(mi)) collect_cmds(sub, here, out);
		else out.push_back({here, GTK_WIDGET(mi)});
	}
	g_list_free(kids);
}

// a menu item's shortcut: its accelerator in the window's group, else one only shown on its label
static std::string item_accel(GtkWidget* it)
{
	std::string r;
	GList* cl = gtk_widget_list_accel_closures(it);
	for (GList* c = cl; c && r.empty(); c = c->next) {
		GClosure* closure = static_cast<GClosure*>(c->data);
		GtkAccelKey* k = gtk_accel_group_find(app.accel, [](GtkAccelKey*, GClosure* cls, gpointer data) -> gboolean { return cls == data; }, closure);
		if (k && k->accel_key) {
			gchar* n = gtk_accelerator_name(k->accel_key, k->accel_mods);
			r = n;
			g_free(n);
		}
	}
	g_list_free(cl);
	if (r.empty()) {
		GtkWidget* child = gtk_bin_get_child(GTK_BIN(it));
		if (child && GTK_IS_ACCEL_LABEL(child)) {
			guint k = 0;
			GdkModifierType m = (GdkModifierType)0;
			gtk_accel_label_get_accel(GTK_ACCEL_LABEL(child), &k, &m);
			if (k) { gchar* n = gtk_accelerator_name(k, m); r = n; g_free(n); }
		}
	}
	return r;
}

static void set_item_accel(GtkWidget* it, const std::string& accel)
{
	// drop the item's accelerators (and a shortcut shown only on its label)
	GList* cl = gtk_widget_list_accel_closures(it);
	std::vector<GtkAccelKey> keys;
	for (GList* c = cl; c; c = c->next) {
		GtkAccelKey* k = gtk_accel_group_find(app.accel, [](GtkAccelKey*, GClosure* cls, gpointer data) -> gboolean { return cls == data; }, c->data);
		if (k) keys.push_back(*k);
	}
	g_list_free(cl);
	for (const GtkAccelKey& k : keys) gtk_widget_remove_accelerator(it, app.accel, k.accel_key, k.accel_mods);
	GtkWidget* child = gtk_bin_get_child(GTK_BIN(it));
	if (child && GTK_IS_ACCEL_LABEL(child)) gtk_accel_label_set_accel(GTK_ACCEL_LABEL(child), 0, (GdkModifierType)0);
	if (!accel.empty()) add_accel(it, accel.c_str(), true);
}

static std::string shortcuts_file() { return cfg_file("shortcuts.ini"); }

// a command as a key of shortcuts.ini: '=', '[', ']' and '%' are %-escaped
static std::string shortcut_key(const std::string& path)
{
	std::string r;
	for (char ch : path) {
		if (ch == '=' || ch == '[' || ch == ']' || ch == '%') {
			char b[4];
			snprintf(b, sizeof b, "%%%02X", (unsigned char)ch);
			r += b;
		} else r += ch;
	}
	return r;
}

// the shortcuts the commands have before any change (a command not seen yet: its shortcut now)
static void remember_defaults(const std::vector<MenuCmd>& cmds)
{
	for (const auto& c : cmds)
		if (!g_defaultAccels.count(c.path)) g_defaultAccels[c.path] = item_accel(c.item);
}

// after the menus and plugins are built: remember the defaults, then apply the user's changes
static void shortcuts_apply()
{
	std::vector<MenuCmd> cmds;
	collect_cmds(g_menuBar, "", cmds);
	remember_defaults(cmds);
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, shortcuts_file().c_str(), G_KEY_FILE_NONE, nullptr)) {
		// the changes first free their keys, then take them (a swap of two shortcuts works)
		std::vector<std::pair<GtkWidget*, std::string>> todo;
		for (const auto& c : cmds) {
			gchar* v = g_key_file_get_string(kf, "Shortcuts", shortcut_key(c.path).c_str(), nullptr);
			if (!v) continue;
			todo.push_back({c.item, v});
			g_free(v);
		}
		for (auto& t : todo) set_item_accel(t.first, "");
		for (auto& t : todo) if (!t.second.empty()) set_item_accel(t.first, t.second);
	}
	g_key_file_free(kf);
}

static void shortcuts_save(const std::vector<MenuCmd>& cmds)
{
	GKeyFile* kf = g_key_file_new();
	for (const auto& c : cmds) {
		std::string now = item_accel(c.item);
		auto d = g_defaultAccels.find(c.path);
		if (d == g_defaultAccels.end() || d->second == now) continue;
		g_key_file_set_string(kf, "Shortcuts", shortcut_key(c.path).c_str(), now.c_str());
	}
	g_key_file_save_to_file(kf, shortcuts_file().c_str(), nullptr);
	g_key_file_free(kf);
}

static std::string accel_label(const std::string& accel)
{
	guint k = 0;
	GdkModifierType m = (GdkModifierType)0;
	if (!accel.empty()) gtk_accelerator_parse(accel.c_str(), &k, &m);
	if (!k) return "";
	gchar* l = gtk_accelerator_get_label(k, m);
	std::string r = l;
	g_free(l);
	return r;
}

static void cmd_shortcut_mapper()
{
	struct Ctx {
		std::vector<MenuCmd> cmds;
		GtkListStore* store;
		GtkWidget* tv;
		GtkWidget* filter;
		GtkTreeModel* filtered;
	};
	auto* c = new Ctx;
	collect_cmds(g_menuBar, "", c->cmds);
	remember_defaults(c->cmds);
	enum { C_PATH, C_KEY, C_IDX, C_CHANGED };
	c->store = gtk_list_store_new(4, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT, G_TYPE_INT);
	static void (*refill)(Ctx*) = [](Ctx* c) {
		gtk_list_store_clear(c->store);
		for (size_t i = 0; i < c->cmds.size(); ++i) {
			std::string a = item_accel(c->cmds[i].item);
			auto d = g_defaultAccels.find(c->cmds[i].path);
			bool changed = d != g_defaultAccels.end() && d->second != a;
			GtkTreeIter it;
			gtk_list_store_append(c->store, &it);
			gtk_list_store_set(c->store, &it, C_PATH, c->cmds[i].path.c_str(), C_KEY, accel_label(a).c_str(), C_IDX, (int)i,
			                   C_CHANGED, changed ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL, -1);
		}
	};
	refill(c);
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Shortcut Mapper", GTK_WINDOW(app.win), GTK_DIALOG_MODAL, "_Close", GTK_RESPONSE_CLOSE, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dlg), 760, 560);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	c->filter = gtk_search_entry_new();
	gtk_entry_set_placeholder_text(GTK_ENTRY(c->filter), "Filter by command or shortcut");
	gtk_box_pack_start(GTK_BOX(box), c->filter, FALSE, FALSE, 0);
	c->filtered = gtk_tree_model_filter_new(GTK_TREE_MODEL(c->store), nullptr);
	gtk_tree_model_filter_set_visible_func(GTK_TREE_MODEL_FILTER(c->filtered), [](GtkTreeModel* m, GtkTreeIter* it, gpointer p) -> gboolean {
		Ctx* c = static_cast<Ctx*>(p);
		const char* q = gtk_entry_get_text(GTK_ENTRY(c->filter));
		if (!q || !*q) return TRUE;
		gchar* path = nullptr;
		gchar* key = nullptr;
		gtk_tree_model_get(m, it, 0, &path, 1, &key, -1);
		gchar* hay = g_utf8_casefold((std::string(path ? path : "") + "\t" + (key ? key : "")).c_str(), -1);
		gchar* needle = g_utf8_casefold(q, -1);
		gboolean hit = strstr(hay, needle) != nullptr;
		g_free(hay); g_free(needle); g_free(path); g_free(key);
		return hit;
	}, c, nullptr);
	c->tv = gtk_tree_view_new_with_model(c->filtered);
	GtkCellRenderer* r1 = gtk_cell_renderer_text_new();
	g_object_set(r1, "ellipsize", PANGO_ELLIPSIZE_MIDDLE, nullptr);   // long plugin commands leave room for the shortcut
	GtkTreeViewColumn* col1 = gtk_tree_view_column_new_with_attributes("Command", r1, "text", C_PATH, "weight", C_CHANGED, nullptr);
	gtk_tree_view_column_set_expand(col1, TRUE);
	gtk_tree_view_column_set_resizable(col1, TRUE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(c->tv), col1);
	gtk_tree_view_append_column(GTK_TREE_VIEW(c->tv), gtk_tree_view_column_new_with_attributes("Shortcut", gtk_cell_renderer_text_new(), "text", C_KEY, "weight", C_CHANGED, nullptr));
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_container_add(GTK_CONTAINER(sw), c->tv);
	gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 0);
	GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
	GtkWidget* bMod = gtk_button_new_with_mnemonic("_Modify...");
	GtkWidget* bClr = gtk_button_new_with_mnemonic("C_lear");
	GtkWidget* bRst = gtk_button_new_with_mnemonic("_Reset");
	GtkWidget* bAll = gtk_button_new_with_mnemonic("Reset _All");
	for (GtkWidget* b : {bMod, bClr, bRst}) gtk_box_pack_start(GTK_BOX(row), b, FALSE, FALSE, 0);
	gtk_box_pack_end(GTK_BOX(row), bAll, FALSE, FALSE, 0);
	GtkWidget* note = gtk_label_new("Changed shortcuts are in bold. Double-click a command to change its shortcut.");
	gtk_style_context_add_class(gtk_widget_get_style_context(note), "dim-label");
	gtk_label_set_xalign(GTK_LABEL(note), 0);
	gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), note, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box, TRUE, TRUE, 0);

	static int (*selected)(Ctx*) = [](Ctx* c) -> int {
		GtkTreeModel* m;
		GtkTreeIter it;
		if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(c->tv)), &m, &it)) return -1;
		int i = -1;
		gtk_tree_model_get(m, &it, 2, &i, -1);
		return i;
	};
	static void (*after)(Ctx*, int) = [](Ctx* c, int keep) {
		shortcuts_save(c->cmds);
		refill(c);
		// keep the command selected
		GtkTreeIter it;
		if (gtk_tree_model_get_iter_first(c->filtered, &it)) do {
			int i = -1;
			gtk_tree_model_get(c->filtered, &it, 2, &i, -1);
			if (i == keep) {
				GtkTreePath* p = gtk_tree_model_get_path(c->filtered, &it);
				gtk_tree_view_set_cursor(GTK_TREE_VIEW(c->tv), p, nullptr, FALSE);
				gtk_tree_path_free(p);
				break;
			}
		} while (gtk_tree_model_iter_next(c->filtered, &it));
	};
	static void (*modify)(Ctx*) = [](Ctx* c) {
		int i = selected(c);
		if (i < 0) return;
		MenuCmd& mc = c->cmds[(size_t)i];
		GtkWidget* d = gtk_dialog_new_with_buttons("Change Shortcut", GTK_WINDOW(gtk_widget_get_toplevel(c->tv)), GTK_DIALOG_MODAL,
		                                           "_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
		GtkWidget* g = gtk_grid_new();
		gtk_container_set_border_width(GTK_CONTAINER(g), 12);
		gtk_grid_set_row_spacing(GTK_GRID(g), 8);
		gtk_grid_set_column_spacing(GTK_GRID(g), 10);
		GtkWidget* name = gtk_label_new(mc.path.c_str());
		gtk_label_set_xalign(GTK_LABEL(name), 0);
		GtkWidget* se = shortcut_entry(item_accel(mc.item));
		gtk_widget_set_size_request(se, 260, -1);
		gtk_grid_attach(GTK_GRID(g), name, 0, 0, 2, 1);
		gtk_grid_attach(GTK_GRID(g), gtk_label_new("Shortcut:"), 0, 1, 1, 1);
		gtk_grid_attach(GTK_GRID(g), se, 1, 1, 1, 1);
		gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(d))), g);
		gtk_widget_show_all(d);
		gtk_widget_grab_focus(se);
		while (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
			std::string a = shortcut_entry_get(se);
			std::string owner = a.empty() ? "" : shortcut_owner(a);
			if (!owner.empty() && owner != mc.path) {
				// the other command loses the shortcut, if the user agrees
				GtkWidget* q = gtk_message_dialog_new(GTK_WINDOW(d), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_YES_NO,
				                                      "%s is used by %s.\nMove it to this command?", accel_label(a).c_str(), owner.c_str());
				int r = gtk_dialog_run(GTK_DIALOG(q));
				gtk_widget_destroy(q);
				if (r != GTK_RESPONSE_YES) continue;
				for (auto& o : c->cmds)
					if (o.path == owner) set_item_accel(o.item, "");
			}
			set_item_accel(mc.item, a);
			break;
		}
		gtk_widget_destroy(d);
		after(c, i);
	};
	g_signal_connect(c->filter, "search-changed", G_CALLBACK(+[](GtkSearchEntry*, gpointer p) {
		gtk_tree_model_filter_refilter(GTK_TREE_MODEL_FILTER(static_cast<Ctx*>(p)->filtered));
	}), c);
	g_signal_connect(c->tv, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath*, GtkTreeViewColumn*, gpointer p) { modify(static_cast<Ctx*>(p)); }), c);
	g_signal_connect(bMod, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) { modify(static_cast<Ctx*>(p)); }), c);
	g_signal_connect(bClr, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
		Ctx* c = static_cast<Ctx*>(p);
		int i = selected(c);
		if (i < 0) return;
		set_item_accel(c->cmds[(size_t)i].item, "");
		after(c, i);
	}), c);
	g_signal_connect(bRst, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
		Ctx* c = static_cast<Ctx*>(p);
		int i = selected(c);
		if (i < 0) return;
		const std::string& def = g_defaultAccels[c->cmds[(size_t)i].path];
		std::string owner = def.empty() ? "" : shortcut_owner(def);
		for (auto& o : c->cmds)
			if (!owner.empty() && o.path == owner && o.path != c->cmds[(size_t)i].path) set_item_accel(o.item, "");
		set_item_accel(c->cmds[(size_t)i].item, def);
		after(c, i);
	}), c);
	g_signal_connect(bAll, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
		Ctx* c = static_cast<Ctx*>(p);
		for (auto& o : c->cmds) set_item_accel(o.item, "");
		for (auto& o : c->cmds) set_item_accel(o.item, g_defaultAccels[o.path]);
		after(c, -1);
	}), c);
	gtk_widget_show_all(dlg);
	gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);
	g_object_unref(c->filtered);
	g_object_unref(c->store);
	delete c;
}

// ---------------------------------------------------------------- saved macros (Macro menu)
static GtkWidget* g_macroMenu = nullptr;

static void run_saved_macro(GtkMenuItem*, gpointer idx)
{
	size_t i = (size_t)GPOINTER_TO_INT(idx);
	Doc* d = cur();
	if (!d || i >= g_macros.size()) return;
	if (app.recordingSci) macro_stop();
	SS(d->sci, SCI_BEGINUNDOACTION);
	play_steps(d->sci, g_macros[i].steps);
	SS(d->sci, SCI_ENDUNDOACTION);
}

// the saved macros at the end of the Macro menu (after the item marked "macros-start")
static void rebuild_macro_menu()
{
	if (!g_macroMenu) return;
	GList* kids = gtk_container_get_children(GTK_CONTAINER(g_macroMenu));
	bool after = false;
	for (GList* l = kids; l; l = l->next) {
		GtkWidget* w = GTK_WIDGET(l->data);
		if (after) gtk_widget_destroy(w);
		else if (g_object_get_data(G_OBJECT(w), "macros-start")) after = true;
	}
	g_list_free(kids);
	if (!g_macros.empty()) {
		GtkWidget* sp = gtk_separator_menu_item_new();
		gtk_widget_show(sp);
		gtk_menu_shell_append(GTK_MENU_SHELL(g_macroMenu), sp);
	}
	for (size_t i = 0; i < g_macros.size(); ++i) {
		GtkWidget* it = gtk_menu_item_new_with_label(g_macros[i].name.c_str());
		if (!g_macros[i].accel.empty()) add_accel(it, g_macros[i].accel.c_str(), true);
		g_object_set_data(G_OBJECT(it), "saved-macro", GINT_TO_POINTER(1));
		g_signal_connect(it, "activate", G_CALLBACK(run_saved_macro), GINT_TO_POINTER((int)i));
		gtk_widget_show(it);   // the items only: showing the menu itself would pop it up
		gtk_menu_shell_append(GTK_MENU_SHELL(g_macroMenu), it);
	}
}

// name and shortcut of a macro; false if cancelled. `self` is the macro being edited (-1 for a new one)
static bool macro_name_dialog(const char* title, std::string& name, std::string& accel, int self)
{
	GtkWidget* dlg = gtk_dialog_new_with_buttons(title, GTK_WINDOW(app.win), GTK_DIALOG_MODAL, "_Cancel", GTK_RESPONSE_CANCEL,
	                                             "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* g = gtk_grid_new();
	gtk_container_set_border_width(GTK_CONTAINER(g), 12);
	gtk_grid_set_row_spacing(GTK_GRID(g), 8);
	gtk_grid_set_column_spacing(GTK_GRID(g), 10);
	GtkWidget* ne = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(ne), name.c_str());
	gtk_entry_set_activates_default(GTK_ENTRY(ne), TRUE);
	gtk_widget_set_size_request(ne, 260, -1);
	GtkWidget* se = shortcut_entry(accel);
	GtkWidget* l1 = gtk_label_new("Name:");
	GtkWidget* l2 = gtk_label_new("Shortcut:");
	gtk_label_set_xalign(GTK_LABEL(l1), 0);
	gtk_label_set_xalign(GTK_LABEL(l2), 0);
	gtk_grid_attach(GTK_GRID(g), l1, 0, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(g), ne, 1, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(g), l2, 0, 1, 1, 1);
	gtk_grid_attach(GTK_GRID(g), se, 1, 1, 1, 1);
	GtkWidget* hint = gtk_label_new("Click the field and press the keys; Backspace clears it.");
	gtk_style_context_add_class(gtk_widget_get_style_context(hint), "dim-label");
	gtk_grid_attach(GTK_GRID(g), hint, 1, 2, 1, 1);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), g);
	gtk_widget_show_all(dlg);
	bool ok = false;
	while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		std::string n = gtk_entry_get_text(GTK_ENTRY(ne)), a = shortcut_entry_get(se);
		n.erase(0, n.find_first_not_of(" \t"));
		n.erase(n.find_last_not_of(" \t") + 1);
		if (n.empty()) { message_box("Give the macro a name."); continue; }
		bool dup = false;
		for (size_t i = 0; i < g_macros.size(); ++i)
			if ((int)i != self && g_macros[i].name == n) dup = true;
		if (dup) { message_box("There is already a macro named \"" + n + "\"."); continue; }
		std::string clash = a.empty() ? "" : shortcut_owner(a);
		if (!clash.empty() && clash != "Macro > " + name) {
			message_box("The shortcut is already used by " + clash + ".");
			continue;
		}
		name = n;
		accel = a;
		ok = true;
		break;
	}
	gtk_widget_destroy(dlg);
	return ok;
}

static void macro_save()
{
	macro_stop();
	if (app.macro.empty()) { message_box("No macro has been recorded."); return; }
	std::string name, accel;
	if (!macro_name_dialog("Save Macro", name, accel, -1)) return;
	g_macros.push_back({name, accel, app.macro});
	save_macros();
	rebuild_macro_menu();
}

// Macro > Modify Shortcut/Delete Macro
static void macro_manage()
{
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Saved Macros", GTK_WINDOW(app.win), GTK_DIALOG_MODAL, "_Close", GTK_RESPONSE_CLOSE, NULL);
	GtkListStore* store = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_STRING);
	auto fill = [](GtkListStore* st) {
		gtk_list_store_clear(st);
		for (const auto& m : g_macros) {
			GtkTreeIter it;
			guint key = 0;
			GdkModifierType mods = (GdkModifierType)0;
			if (!m.accel.empty()) gtk_accelerator_parse(m.accel.c_str(), &key, &mods);
			gchar* l = key ? gtk_accelerator_get_label(key, mods) : g_strdup("");
			gtk_list_store_append(st, &it);
			gtk_list_store_set(st, &it, 0, m.name.c_str(), 1, l, -1);
			g_free(l);
		}
	};
	fill(store);
	GtkWidget* tv = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
	gtk_tree_view_append_column(GTK_TREE_VIEW(tv), gtk_tree_view_column_new_with_attributes("Name", gtk_cell_renderer_text_new(), "text", 0, nullptr));
	gtk_tree_view_append_column(GTK_TREE_VIEW(tv), gtk_tree_view_column_new_with_attributes("Shortcut", gtk_cell_renderer_text_new(), "text", 1, nullptr));
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_widget_set_size_request(sw, 380, 220);
	gtk_container_add(GTK_CONTAINER(sw), tv);
	GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 0);
	GtkWidget* btns = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	GtkWidget* edit = gtk_button_new_with_mnemonic("_Modify...");
	GtkWidget* del = gtk_button_new_with_mnemonic("_Delete");
	gtk_box_pack_start(GTK_BOX(btns), edit, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(btns), del, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), btns, FALSE, FALSE, 0);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box);
	struct Ctx { GtkWidget* tv; GtkListStore* store; void (*fill)(GtkListStore*); } ctx{tv, store, fill};
	auto selected = +[](Ctx* c) -> int {
		GtkTreeModel* m;
		GtkTreeIter it;
		if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(c->tv)), &m, &it)) return -1;
		GtkTreePath* p = gtk_tree_model_get_path(m, &it);
		int i = gtk_tree_path_get_indices(p)[0];
		gtk_tree_path_free(p);
		return i;
	};
	static int (*sel)(Ctx*) = selected;
	g_signal_connect(edit, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
		Ctx* c = static_cast<Ctx*>(p);
		int i = sel(c);
		if (i < 0) return;
		SavedMacro& m = g_macros[(size_t)i];
		std::string name = m.name;
		std::string accel = m.accel;
		if (!macro_name_dialog("Modify Macro", name, accel, i)) return;
		m.name = name;
		m.accel = accel;
		save_macros();
		rebuild_macro_menu();
		c->fill(c->store);
	}), &ctx);
	g_signal_connect(del, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
		Ctx* c = static_cast<Ctx*>(p);
		int i = sel(c);
		if (i < 0) return;
		g_macros.erase(g_macros.begin() + i);
		save_macros();
		rebuild_macro_menu();
		c->fill(c->store);
	}), &ctx);
	gtk_widget_show_all(dlg);
	gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);
	g_object_unref(store);
}

static GtkWidget* build_menus()
{
	GtkWidget* bar = gtk_menu_bar_new();
	GtkWidget* m;

	m = submenu(bar, "_File");
	item(m, "_New", [] { new_doc(); }, "<Control>N");
	item(m, "_Open...", cmd_open, "<Control>O");
	item(m, "Open Folder as _Workspace...", [] { workspace_open_folder_dialog(); });
	item(m, "Open Containing _Folder", cmd_open_folder);
	item(m, "Open _Terminal Here", cmd_open_terminal);
	item(m, "Re_load from Disk", cmd_reload);
	app.idmItems[IDM_FILE_SAVE] = item(m, "_Save", [] { save_doc(cur(), false); }, "<Control>S");
	item(m, "Save _As...", [] { save_doc(cur(), true); }, "<Control><Alt>S");
	item(m, "Save a Copy As...", cmd_save_copy);
	item(m, "Sa_ve All", cmd_save_all, "<Control><Shift>S");
	item(m, "_Close", [] { close_tab(cur()); }, "<Control>W");
	item(m, "Clos_e All", [] { cmd_close_all(false); }, "<Control><Shift>W");
	item(m, "Close All BUT Current Document", [] { cmd_close_all(true); });
	item(m, "Rename...", cmd_rename);
	item(m, "Move to Trash", cmd_trash);
	sep(m);
	item(m, "_Print...", [] { print_doc(cur(), nullptr); }, "<Control>P");
	sep(m);
	item(m, "Load Session...", cmd_load_session);
	item(m, "Save Session...", cmd_save_session);
	sep(m);
	app.recentMenu = submenu(m, "Recent _Files");
	item(m, "Restore Recent Closed File", [] {
		while (!app.closedStack.empty()) {
			std::string p = app.closedStack.front();
			app.closedStack.erase(app.closedStack.begin());
			if (g_file_test(p.c_str(), G_FILE_TEST_EXISTS)) { open_file(p); return; }
		}
	}, "<Control><Shift>T");
	sep(m);
	item(m, "E_xit", [] { gtk_window_close(GTK_WINDOW(app.win)); }, "<Alt>F4");

	m = submenu(bar, "_Edit");
	item(m, "_Undo", [] { sci_cmd(SCI_UNDO); }, "<Control>Z");
	item(m, "_Redo", [] { sci_cmd(SCI_REDO); }, "<Control>Y", "<Control><Shift>Z");
	sep(m);
	item(m, "Cu_t", [] { sci_cmd(SCI_CUT); }, "<Control>X");
	item(m, "_Copy", [] { sci_cmd(SCI_COPY); }, "<Control>C");
	item(m, "_Paste", [] { sci_cmd(SCI_PASTE); }, "<Control>V");
	item(m, "_Delete", [] { sci_cmd(SCI_CLEAR); });
	item(m, "Select A_ll", [] { sci_cmd(SCI_SELECTALL); }, "<Control>A");
	sep(m);
	GtkWidget* ms = submenu(m, "Multi-select All");
	item(ms, "Ignore Case and Whole Word", [] { cmd_multiselect(true, 0); });
	item(ms, "Match Case Only", [] { cmd_multiselect(true, SCFIND_MATCHCASE); });
	item(ms, "Match Whole Word Only", [] { cmd_multiselect(true, SCFIND_WHOLEWORD); });
	item(ms, "Match Case and Whole Word", [] { cmd_multiselect(true, SCFIND_MATCHCASE | SCFIND_WHOLEWORD); });
	ms = submenu(m, "Multi-select Next");
	item(ms, "Ignore Case and Whole Word", [] { cmd_multiselect(false, 0); });
	item(ms, "Match Case Only", [] { cmd_multiselect(false, SCFIND_MATCHCASE); }, "<Control><Shift>D");
	item(ms, "Match Whole Word Only", [] { cmd_multiselect(false, SCFIND_WHOLEWORD); });
	item(ms, "Match Case and Whole Word", [] { cmd_multiselect(false, SCFIND_MATCHCASE | SCFIND_WHOLEWORD); });
	item(m, "Undo the Latest Added Multi-Select", cmd_multiselect_undo);
	item(m, "Skip Current & Go to Next Multi-select", cmd_multiselect_skip);
	sep(m);
	GtkWidget* sm = submenu(m, "_Insert");
	item(sm, "Date Time (short)", [] { insert_date_time(0); });
	item(sm, "Date Time (long)", [] { insert_date_time(1); });
	item(sm, "Date Time (customized)", [] { insert_date_time(2); });
	sm = submenu(m, "Copy to Clip_board");
	item(sm, "Copy Current Full File Path", [] { copy_to_clipboard(cur()->path.empty() ? doc_title(cur()) : cur()->path); });
	item(sm, "Copy Current Filename", [] { copy_to_clipboard(doc_title(cur())); });
	item(sm, "Copy Current Dir. Path", [] { if (!cur()->path.empty()) copy_to_clipboard(dirname_of(cur()->path)); });
	sm = submenu(m, "Convert Case to");
	item(sm, "_UPPERCASE", [] { cmd_case(cur(), 0); }, "<Control><Shift>U");
	item(sm, "_lowercase", [] { cmd_case(cur(), 1); }, "<Control>U");
	item(sm, "_Proper Case", [] { cmd_case(cur(), 2); }, "<Alt>U");
	item(sm, "_iNVERT cASE", [] { cmd_case(cur(), 3); }, "<Control><Alt>U");
	sm = submenu(m, "Line Operations");
	item(sm, "Duplicate Current Line", [] { cmd_lines(cur(), 10); }, "<Control>D");
	item(sm, "Delete Current Line", [] { cmd_lines(cur(), 11); }, "<Control><Shift>L");
	item(sm, "Move Up Current Line", [] { cmd_lines(cur(), 12); }, "<Control><Shift>Up");
	item(sm, "Move Down Current Line", [] { cmd_lines(cur(), 13); }, "<Control><Shift>Down");
	item(sm, "Join Lines", [] { cmd_lines(cur(), 9); }, "<Control>J");
	sep(sm);
	item(sm, "Remove Duplicate Lines", [] { cmd_lines(cur(), 2); });
	item(sm, "Remove Consecutive Duplicate Lines", [] { cmd_lines(cur(), 23); });
	item(sm, "Remove Empty Lines (Containing Blank characters)", [] { cmd_lines(cur(), 3); });
	item(sm, "Reverse Line Order", [] { cmd_lines(cur(), 8); });
	sep(sm);
	item(sm, "Sort Lines Lexicographically Ascending", [] { cmd_lines(cur(), 0); });
	item(sm, "Sort Lines Lexicographically Descending", [] { cmd_lines(cur(), 1); });
	item(sm, "Sort Lines Case Insensitive Ascending", [] { cmd_lines(cur(), 14); });
	item(sm, "Sort Lines Case Insensitive Descending", [] { cmd_lines(cur(), 15); });
	item(sm, "Sort Lines As Integers Ascending", [] { cmd_lines(cur(), 16); });
	item(sm, "Sort Lines As Integers Descending", [] { cmd_lines(cur(), 17); });
	item(sm, "Sort Lines As Decimals (Dot) Ascending", [] { cmd_lines(cur(), 18); });
	item(sm, "Sort Lines As Decimals (Dot) Descending", [] { cmd_lines(cur(), 19); });
	item(sm, "Sort Lines By Length Ascending", [] { cmd_lines(cur(), 20); });
	item(sm, "Sort Lines By Length Descending", [] { cmd_lines(cur(), 21); });
	item(sm, "Randomize Line Order", [] { cmd_lines(cur(), 22); });
	sm = submenu(m, "Encode/Decode");
	item(sm, "URL Encode", [] { cmd_encode(cur(), 0); });
	item(sm, "URL Decode", [] { cmd_encode(cur(), 1); });
	item(sm, "Base64 Encode", [] { cmd_encode(cur(), 2); });
	item(sm, "Base64 Decode", [] { cmd_encode(cur(), 3); });
	item(m, "Colu_mn Editor...", column_editor, "<Alt>C");
	sm = submenu(m, "Comment/Uncomment");
	item(sm, "Toggle Single Line Comment", [] { cmd_toggle_comment(cur(), 0); }, "<Control>Q");
	item(sm, "Single Line Comment", [] { cmd_toggle_comment(cur(), 1); }, "<Control>K");
	item(sm, "Single Line Uncomment", [] { cmd_toggle_comment(cur(), 2); }, "<Control><Shift>K");
	item(sm, "Block Comment", [] { cmd_toggle_comment(cur(), 3); }, "<Control><Shift>Q");
	sm = submenu(m, "Auto-Completion");
	item(sm, "Function Completion", [] { cmd_autocomplete(cur(), true, false); }, "<Control>space");
	item(sm, "Word Completion", [] { cmd_autocomplete(cur(), false, true); }, "<Control>Return");
	item(sm, "Function Parameters Hint", [] { cmd_calltip(cur()); }, "<Control><Shift>space");
	sm = submenu(m, "EOL Conversion");
	item(sm, "Windows (CR LF)", [] { set_eol(SC_EOL_CRLF); });
	item(sm, "Unix (LF)", [] { set_eol(SC_EOL_LF); });
	item(sm, "Macintosh (CR)", [] { set_eol(SC_EOL_CR); });
	sm = submenu(m, "Blank Operations");
	item(sm, "Trim Trailing Space", [] { cmd_lines(cur(), 4); });
	item(sm, "Trim Leading Space", [] { cmd_lines(cur(), 5); });
	item(sm, "Trim Leading and Trailing Space", [] { cmd_lines(cur(), 6); });
	item(sm, "TAB to Space", [] { cmd_lines(cur(), 7); });
	sep(m);
	app.idmItems[IDM_EDIT_TOGGLEREADONLY] = check_item(m, "readonly", "Read-Only", false, set_readonly);

	m = submenu(bar, "_Search");
	item(m, "_Find...", [] { find_show(0); }, "<Control>F");
	item(m, "Find in Files...", [] { find_show(2); }, "<Control><Shift>F");
	item(m, "Find _Next", [] { find_again(false); }, "F3");
	item(m, "Find _Previous", [] { find_again(true); }, "<Shift>F3");
	item(m, "Select and Find Next", [] { find_selected(false); }, "<Control>F3");
	item(m, "Select and Find Previous", [] { find_selected(true); }, "<Control><Shift>F3");
	item(m, "_Replace...", [] { find_show(1); }, "<Control>H");
	item(m, "_Go to...", goto_dialog, "<Control>G");
	item(m, "Go to Matching Brace", [] { cmd_brace(cur(), false); }, "<Control>B");
	item(m, "Select All In-between {} [] or ()", [] { cmd_brace(cur(), true); }, "<Control><Alt>B");
	item(m, "Mar_k...", [] { find_show(3); }, "<Control>M");
	item(m, "_Incremental Search", [] { incsearch_show(true); }, "<Control><Alt>I");
	sep(m);
	sm = submenu(m, "Style All Occurrences of Token");
	item(sm, "Using 1st Style", [] { style_token(cur(), 1); });
	item(sm, "Using 2nd Style", [] { style_token(cur(), 2); });
	item(sm, "Using 3rd Style", [] { style_token(cur(), 3); });
	item(sm, "Using 4th Style", [] { style_token(cur(), 4); });
	item(sm, "Using 5th Style", [] { style_token(cur(), 5); });
	sm = submenu(m, "Clear Style");
	item(sm, "Clear 1st Style", [] { clear_token_style(cur(), 1); });
	item(sm, "Clear 2nd Style", [] { clear_token_style(cur(), 2); });
	item(sm, "Clear 3rd Style", [] { clear_token_style(cur(), 3); });
	item(sm, "Clear 4th Style", [] { clear_token_style(cur(), 4); });
	item(sm, "Clear 5th Style", [] { clear_token_style(cur(), 5); });
	item(sm, "Clear all Styles", [] { clear_token_style(cur(), 0); });
	sep(m);
	sm = submenu(m, "Bookmark");
	item(sm, "Toggle Bookmark", [] { cmd_bookmark(cur(), 0); }, "<Control>F2");
	item(sm, "Next Bookmark", [] { cmd_bookmark(cur(), 1); }, "F2");
	item(sm, "Previous Bookmark", [] { cmd_bookmark(cur(), 2); }, "<Shift>F2");
	item(sm, "Clear All Bookmarks", [] { cmd_bookmark(cur(), 3); });
	item(sm, "Cut Bookmarked Lines", [] { cmd_bookmark(cur(), 6); });
	item(sm, "Copy Bookmarked Lines", [] { cmd_bookmark(cur(), 4); });
	item(sm, "Paste to (Replace) Bookmarked Lines", [] { cmd_bookmark(cur(), 7); });
	item(sm, "Remove Bookmarked Lines", [] { cmd_bookmark(cur(), 5); });
	item(sm, "Remove Unmarked Lines", [] { cmd_bookmark(cur(), 8); });
	item(sm, "Inverse Bookmark", [] { cmd_bookmark(cur(), 9); });
	sep(m);
	check_item(m, "results", "Search Results Window", false, [](bool on) { if (on != (bool)gtk_widget_get_visible(app.resultsBox)) results_toggle(); }, "F7");

	m = submenu(bar, "_View");
	check_item(m, "ontop", "Always on Top", app.set.alwaysOnTop, [](bool on) { app.set.alwaysOnTop = on; gtk_window_set_keep_above(GTK_WINDOW(app.win), on); });
	check_item(m, "fullscreen", "Toggle Full Screen Mode", false, [](bool on) {
		if (on) gtk_window_fullscreen(GTK_WINDOW(app.win)); else gtk_window_unfullscreen(GTK_WINDOW(app.win)); }, "F11");
	check_item(m, "distraction", "Distraction Free Mode", false, [](bool on) { set_distraction_free(on); });
	check_item(m, "toolbar", "Show Toolbar", app.set.showToolbar, [](bool on) { app.set.showToolbar = on; gtk_widget_set_visible(app.toolbar, on); });
	sep(m);
	{
		GtkWidget* tm = submenu(m, "Tab");
		auto tab_step = [](int step) {
			GtkWidget* nb = view_notebook(active_view());
			int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(nb));
			if (n > 0) gtk_notebook_set_current_page(GTK_NOTEBOOK(nb), (gtk_notebook_get_current_page(GTK_NOTEBOOK(nb)) + step + n) % n);
		};
		static void (*step)(int) = tab_step;
		item(tm, "Next Tab", [] { step(1); }, "<Control>Page_Down");
		item(tm, "Previous Tab", [] { step(-1); }, "<Control>Page_Up");
	}
	sep(m);
	check_item(m, "doclist", "Document List", app.set.docList, [](bool on) { app.set.docList = on; doclist_toggle(on); });
	check_item(m, "funclist", "Function List", app.set.funcList, [](bool on) { app.set.funcList = on; funclist_toggle(on); });
	check_item(m, "workspace", "Folder as Workspace", app.set.workspace, [](bool on) { app.set.workspace = on; workspace_toggle(on); });
	item(m, "_Hex View", hex_view, "<Control><Alt><Shift>H");
	sep(m);
	sm = submenu(m, "Show Symbol");
	check_item(sm, "ws", "Show Space and Tab", app.set.showWs, [](bool on) { app.set.showWs = on; for_all_views(); });
	check_item(sm, "eol", "Show End of Line", app.set.showEol, [](bool on) { app.set.showEol = on; for_all_views(); });
	check_item(sm, "all", "Show All Characters", app.set.showWs && app.set.showEol, [](bool on) {
		app.set.showWs = app.set.showEol = on;
		app.syncing = true;
		set_check("ws", on);
		set_check("eol", on);
		app.syncing = false;
		for_all_views();
	});
	sep(sm);
	check_item(sm, "guides", "Show Indent Guide", app.set.indentGuides, [](bool on) { app.set.indentGuides = on; for_all_views(); });
	sm = submenu(m, "Zoom");
	item(sm, "Zoom In", [] { sci_cmd(SCI_ZOOMIN); }, "<Control>plus", "<Control>KP_Add");
	item(sm, "Zoom Out", [] { sci_cmd(SCI_ZOOMOUT); }, "<Control>minus", "<Control>KP_Subtract");
	item(sm, "Restore Default Zoom", [] { if (GtkWidget* s = csci()) SS(s, SCI_SETZOOM, 0); }, "<Control>0", "<Control>KP_Divide");
	sep(m);
	check_item(m, "wrap", "Word wrap", app.set.wordWrap, [](bool on) { app.set.wordWrap = on; for_all_views(); });
	sep(m);
	sm = submenu(m, "Move/Clone Current Document");
	item(sm, "Move to Other View", [] { move_to_other_view(cur()); });
	item(sm, "Clone to Other View", [] { clone_to_other_view(cur()); });
	item(m, "Switch to Other View", switch_to_other_view, "F8");
	check_item(m, "syncv", "Synchronize Vertical Scrolling", false, [](bool on) {
		app.syncScrollV = on;
		if (Doc* d = cur()) sync_scroll(d);   // start from the current positions
	});
	check_item(m, "synch", "Synchronize Horizontal Scrolling", false, [](bool on) {
		app.syncScrollH = on;
		if (Doc* d = cur()) sync_scroll(d);
	});
	app.idmItems[IDM_VIEW_SYNSCROLLV] = app.checks["syncv"];
	app.idmItems[IDM_VIEW_SYNSCROLLH] = app.checks["synch"];
	sep(m);
	item(m, "Fold All", [] { cmd_fold(cur(), 0); }, "<Alt>0");
	item(m, "Unfold All", [] { cmd_fold(cur(), 1); }, "<Alt><Shift>0");
	item(m, "Collapse Current Level", [] { cmd_fold(cur(), 2); }, "<Control><Alt>F");
	item(m, "Uncollapse Current Level", [] { cmd_fold(cur(), 3); }, "<Control><Alt><Shift>F");
	sep(m);
	item(m, "Summary...", cmd_summary);

	m = submenu(bar, "E_ncoding");
	{
		GSList* group = nullptr;
		struct { Enc e; const char* l; } encs[] = {{Enc::ANSI, "ANSI"}, {Enc::UTF8, "UTF-8"}, {Enc::UTF8_BOM, "UTF-8-BOM"},
		                                          {Enc::UTF16BE, "UCS-2 BE BOM (UTF-16 BE)"}, {Enc::UTF16LE, "UCS-2 LE BOM (UTF-16 LE)"}};
		for (auto& x : encs) {
			GtkWidget* it = gtk_radio_menu_item_new_with_label(group, (std::string("Convert to ") + x.l).c_str());
			group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(it));
			g_object_set_data(G_OBJECT(it), "enc", GINT_TO_POINTER((int)x.e));
			if (x.e == Enc::UTF8) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), TRUE);
			g_signal_connect(it, "toggled", G_CALLBACK(+[](GtkCheckMenuItem* i, gpointer) {
				if (app.syncing || !gtk_check_menu_item_get_active(i)) return;
				set_encoding((Enc)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(i), "enc")));
			}), nullptr);
			gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
			app.encItems[x.e] = it;
		}
	}

	m = submenu(bar, "_Language");
	g_langMenu = m;
	build_language_menu(m);

	m = submenu(bar, "Se_ttings");
	item(m, "_Preferences...", cmd_prefs);
	item(m, "_Shortcut Mapper...", cmd_shortcut_mapper);
	app.themeMenu = submenu(m, "_Themes");
	item(m, "_Edit Current Theme File", cmd_edit_theme);

	m = submenu(bar, "_Macro");
	item(m, "Start/Stop _Recording", macro_start, "<Control><Shift>R");
	item(m, "_Stop Recording", macro_stop);
	item(m, "_Playback", macro_play, "<Control><Shift>P");
	item(m, "Run a Macro _Multiple Times...", macro_multi);
	sep(m);
	item(m, "Sa_ve Current Recorded Macro...", macro_save);
	GtkWidget* mm = item(m, "Modify Shortcut/Delete Macro...", macro_manage);
	g_object_set_data(G_OBJECT(mm), "macros-start", GINT_TO_POINTER(1));
	g_macroMenu = m;
	load_macros();
	rebuild_macro_menu();

	m = submenu(bar, "_Run");
	item(m, "_Run...", cmd_run, "F5");

	app.pluginsMenu = submenu(bar, "_Plugins");   // filled by plugins_load()

	m = submenu(bar, "_?");
	item(m, "_About Lexpad", cmd_about, "F1");

	rebuild_recent_menu();
	rebuild_theme_menu();
	g_menuBar = bar;
	return bar;
}

static GtkWidget* build_toolbar()
{
	app.toolbar = gtk_toolbar_new();
	gtk_toolbar_set_style(GTK_TOOLBAR(app.toolbar), GTK_TOOLBAR_ICONS);
	gtk_toolbar_set_icon_size(GTK_TOOLBAR(app.toolbar), GTK_ICON_SIZE_SMALL_TOOLBAR);
	tb_button("new", "document-new", "New", [] { new_doc(); });
	tb_button("open", "document-open", "Open", cmd_open);
	tb_button("save", "document-save", "Save", [] { save_doc(cur(), false); });
	tb_button("saveall", "document-save-as", "Save All", cmd_save_all);
	tb_button("close", "window-close", "Close", [] { close_doc(cur()); });
	tb_button("closeall", "window-close", "Close All", [] { cmd_close_all(false); });
	tb_sep();
	tb_button("print", "document-print", "Print", [] { print_doc(cur(), nullptr); });
	tb_sep();
	tb_button("cut", "edit-cut", "Cut", [] { sci_cmd(SCI_CUT); });
	tb_button("copy", "edit-copy", "Copy", [] { sci_cmd(SCI_COPY); });
	tb_button("paste", "edit-paste", "Paste", [] { sci_cmd(SCI_PASTE); });
	tb_sep();
	tb_button("undo", "edit-undo", "Undo", [] { sci_cmd(SCI_UNDO); });
	tb_button("redo", "edit-redo", "Redo", [] { sci_cmd(SCI_REDO); });
	tb_sep();
	tb_button("find", "edit-find", "Find", [] { find_show(0); });
	tb_button("findrep", "edit-find-replace", "Replace", [] { find_show(1); });
	tb_sep();
	tb_button("zoomIn", "zoom-in", "Zoom In", [] { sci_cmd(SCI_ZOOMIN); });
	tb_button("zoomOut", "zoom-out", "Zoom Out", [] { sci_cmd(SCI_ZOOMOUT); });
	tb_sep();
	tb_toggle("wrap", "format-justify-fill", "Word wrap", "wrap");
	tb_toggle("allChars", "format-text-direction-ltr", "Show All Characters", "all");
	tb_toggle("indentGuide", "format-indent-more", "Show Indent Guide", "guides");
	tb_sep();
	tb_button("startrecord", "media-record", "Start/Stop Recording", macro_start);
	tb_button("stoprecord", "media-playback-stop", "Stop Recording", macro_stop);
	tb_button("playrecord", "media-playback-start", "Playback", macro_play);
	tb_button("playrecord_m", "media-seek-forward", "Run a Macro Multiple Times", macro_multi);
	return app.toolbar;
}

// ================================================================ session
// session.ini lists every tab in order (main view, then the sub view) and the current tabs.
// With the session snapshot on (Preferences > Backup, as Notepad++), the unsaved text of new
// documents and modified files is kept in ~/.lexpad/tempfiles and restored next time.
std::string backup_dir()
{
	return app_home() + "/tempfiles";
}

void remove_backup(Doc* d)
{
	if (!d || d->backupPath.empty()) return;
	unlink(d->backupPath.c_str());
	d->backupPath.clear();
}

// the session is restored and saved unless the editor was started with -nosession
static bool session_on() { return app.set.rememberSession && !app.noSession; }
static bool snapshot_on() { return session_on() && app.set.snapshot; }

// writes (if it changed) the backup of a tab's text; returns its path
static std::string write_backup(Doc* d)
{
	if (d->backupPath.empty()) {
		g_mkdir_with_parents(backup_dir().c_str(), 0700);
		std::string base = d->path.empty() ? doc_title(d) : basename_of(d->path);
		gint64 t = g_get_real_time() / 1000000;
		for (int k = 0;; ++k) {
			std::string p = backup_dir() + "/" + base + "@" + std::to_string(t) + (k ? "-" + std::to_string(k) : "");
			if (!g_file_test(p.c_str(), G_FILE_TEST_EXISTS)) { d->backupPath = p; break; }
		}
		d->backupDirty = true;
	}
	if (d->backupDirty) {
		const char* text = reinterpret_cast<const char*>(SS(d->sci, SCI_GETCHARACTERPOINTER));
		if (g_file_set_contents(d->backupPath.c_str(), text ? text : "", SS(d->sci, SCI_GETLENGTH), nullptr)) d->backupDirty = false;
		chmod(d->backupPath.c_str(), 0600);
	}
	return d->backupPath;
}

static void save_session()
{
	GKeyFile* kf = g_key_file_new();
	std::vector<Doc*> docs = all_docs();   // main view first, then the sub view
	Doc* c = current_doc();
	Doc* viewCur[2] = {view_current(0), view_current(1)};
	int n = 0, curIdx = 0, viewCurIdx[2] = {-1, -1};
	bool snap = snapshot_on();
	for (Doc* d : docs) {
		bool untitled = d->path.empty();
		bool isClone = clone_of(d) && std::find(docs.begin(), docs.end(), clone_of(d)) < std::find(docs.begin(), docs.end(), d);
		// unsaved text is kept only with the snapshot on; an empty new document isn't kept
		bool keepText = snap && !isClone && (untitled ? SS(d->sci, SCI_GETLENGTH) > 0 || doc_modified(d) : doc_modified(d));
		if (!keepText && !isClone) remove_backup(d);
		if (d->transient) { remove_backup(d); continue; }   // View > Hex View
		if (untitled && !keepText && !(isClone && snap)) continue;
		std::string g = "File" + std::to_string(n);
		int v = doc_view(d);
		if (d == c) curIdx = n;
		if (d == viewCur[v]) viewCurIdx[v] = n;
		if (untitled) g_key_file_set_integer(kf, g.c_str(), "untitled", d->newNum);
		if (untitled && !d->title.empty()) g_key_file_set_string(kf, g.c_str(), "title", d->title.c_str());
		else g_key_file_set_string(kf, g.c_str(), "path", d->path.c_str());
		if (keepText) {
			g_key_file_set_string(kf, g.c_str(), "backup", write_backup(d).c_str());
			g_key_file_set_integer(kf, g.c_str(), "encoding", (int)d->enc);
			g_key_file_set_integer(kf, g.c_str(), "eol", (int)SS(d->sci, SCI_GETEOLMODE));
		}
		g_key_file_set_integer(kf, g.c_str(), "view", v);
		g_key_file_set_int64(kf, g.c_str(), "pos", SS(d->sci, SCI_GETCURRENTPOS));
		g_key_file_set_int64(kf, g.c_str(), "first", SS(d->sci, SCI_GETFIRSTVISIBLELINE));
		g_key_file_set_string(kf, g.c_str(), "lang", d->lang.c_str());
		if (d->tabColor) g_key_file_set_integer(kf, g.c_str(), "color", d->tabColor);
		++n;
	}
	g_key_file_set_integer(kf, "Session", "count", n);
	g_key_file_set_integer(kf, "Session", "current", curIdx);
	g_key_file_set_integer(kf, "Session", "current0", viewCurIdx[0]);
	g_key_file_set_integer(kf, "Session", "current1", viewCurIdx[1]);
	// View > Folder as Workspace's folders
	std::vector<std::string> roots = workspace_roots();
	std::vector<const gchar*> rp;
	for (const auto& r : roots) rp.push_back(r.c_str());
	if (!rp.empty()) g_key_file_set_string_list(kf, "Workspace", "folders", rp.data(), rp.size());
	g_key_file_save_to_file(kf, cfg_file("session.ini").c_str(), nullptr);
	g_key_file_free(kf);
}

// the periodic backup (Preferences > Backup)
static gboolean snapshot_tick(gpointer)
{
	if (app.quitting) return G_SOURCE_REMOVE;
	if (snapshot_on()) save_session();
	return G_SOURCE_CONTINUE;
}

static guint g_snapshotTimer = 0;
static void restart_snapshot_timer()
{
	if (g_snapshotTimer) g_source_remove(g_snapshotTimer);
	g_snapshotTimer = 0;
	if (snapshot_on()) g_snapshotTimer = g_timeout_add_seconds((guint)std::max(1, app.set.snapshotSeconds), snapshot_tick, nullptr);
}

static void restore_session()
{
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, cfg_file("session.ini").c_str(), G_KEY_FILE_NONE, nullptr)) {
		int n = g_key_file_get_integer(kf, "Session", "count", nullptr);
		int curIdx = g_key_file_get_integer(kf, "Session", "current", nullptr);
		int viewCurIdx[2] = {-1, -1};
		if (g_key_file_has_key(kf, "Session", "current0", nullptr)) {
			viewCurIdx[0] = g_key_file_get_integer(kf, "Session", "current0", nullptr);
			viewCurIdx[1] = g_key_file_get_integer(kf, "Session", "current1", nullptr);
		}
		Doc* curDoc = nullptr;
		Doc* viewCur[2] = {};
		for (int i = 0; i < n; ++i) {
			std::string g = "File" + std::to_string(i);
			gchar* p = g_key_file_get_string(kf, g.c_str(), "path", nullptr);
			gchar* bk = g_key_file_get_string(kf, g.c_str(), "backup", nullptr);
			int untitled = g_key_file_get_integer(kf, g.c_str(), "untitled", nullptr);
			int view = g_key_file_get_integer(kf, g.c_str(), "view", nullptr) == 1 ? 1 : 0;
			std::string backup = bk ? bk : "";
			g_free(bk);
			gchar* btext = nullptr;
			gsize blen = 0;
			bool haveBackup = !backup.empty() && g_file_get_contents(backup.c_str(), &btext, &blen, nullptr);
			Doc* d = nullptr;
			if (!p) {
				// a new document: only its backup brings it back
				if (!haveBackup || !untitled) { g_free(btext); continue; }
				d = make_doc(view, nullptr);
				d->newNum = untitled;
				if (gchar* t = g_key_file_get_string(kf, g.c_str(), "title", nullptr)) { d->title = t; g_free(t); }
			}
			else {
				// a file in both views was a clone
				Doc* existing = nullptr;
				for (Doc* x : view_docs(0))
					if (x->path == abs_path(p)) existing = x;
				if (view == 1 && existing) d = clone_to_other_view(existing);
				else {
					if (g_file_test(p, G_FILE_TEST_EXISTS)) d = open_file(p, false);
					else if (haveBackup) {
						// the file is gone, but its unsaved text was kept
						d = make_doc(view, nullptr);
						d->path = abs_path(p);
						d->diskMissing = true;
					}
					if (d && doc_view(d) != view) move_to_other_view(d);
				}
			}
			g_free(p);
			if (!d) { g_free(btext); continue; }
			if (haveBackup && !(view == 1 && clone_of(d))) {
				// the unsaved text replaces what was loaded (one undo step back to the file)
				SS(d->sci, SCI_SETREADONLY, 0);
				SS(d->sci, SCI_SETTEXT, 0, reinterpret_cast<sptr_t>(btext ? btext : ""));
				if (g_key_file_has_key(kf, g.c_str(), "eol", nullptr)) SS(d->sci, SCI_SETEOLMODE, g_key_file_get_integer(kf, g.c_str(), "eol", nullptr));
				if (g_key_file_has_key(kf, g.c_str(), "encoding", nullptr)) {
					int e = g_key_file_get_integer(kf, g.c_str(), "encoding", nullptr);
					if (e >= 0 && e <= 4 && (Enc)e != d->enc) { d->enc = (Enc)e; d->encDirty = true; }
				}
				d->backupPath = backup;
				d->backupDirty = false;
				update_tab(d);
			}
			g_free(btext);
			if (i == viewCurIdx[0]) viewCur[0] = d;
			if (i == viewCurIdx[1]) viewCur[1] = d;
			gchar* lang = g_key_file_get_string(kf, g.c_str(), "lang", nullptr);
			if (lang && d->lang != lang) apply_language(d, lang);
			g_free(lang);
			if (int col = g_key_file_get_integer(kf, g.c_str(), "color", nullptr)) set_tab_color(d, col);
			SS(d->sci, SCI_GOTOPOS, std::min<sptr_t>(g_key_file_get_int64(kf, g.c_str(), "pos", nullptr), SS(d->sci, SCI_GETLENGTH)));
			SS(d->sci, SCI_SETFIRSTVISIBLELINE, g_key_file_get_int64(kf, g.c_str(), "first", nullptr));
			if (i == curIdx) curDoc = d;
		}
		for (Doc* vc : viewCur)
			if (vc) switch_to(vc);   // each view's current tab, then the active one last
		if (curDoc) switch_to(curDoc);
		gsize nf = 0;
		if (gchar** folders = g_key_file_get_string_list(kf, "Workspace", "folders", &nf, nullptr)) {
			std::vector<std::string> roots(folders, folders + nf);
			g_strfreev(folders);
			workspace_set_roots(roots);
		}
	}
	g_key_file_free(kf);
}

// ================================================================ window
static bool check_busy = false;

static gboolean check_disk(gpointer)
{
	if (check_busy || app.quitting) return G_SOURCE_REMOVE;
	check_busy = true;
	std::vector<Doc*> docs = all_docs();
	for (Doc* d : docs) {
		if (d->path.empty()) continue;
		// a clone shares its document: ask once, then keep both tabs' state in step
		if (Doc* c = clone_of(d); c && std::find(docs.begin(), docs.end(), c) < std::find(docs.begin(), docs.end(), d)) {
			d->mtime = c->mtime;
			d->diskMissing = c->diskMissing;
			d->encDirty = c->encDirty;
			update_tab(d);
			continue;
		}
		bool exists = g_file_test(d->path.c_str(), G_FILE_TEST_EXISTS);
		if (!exists) {
			if (d->diskMissing) continue;
			d->diskMissing = true;
			switch_to(d);
			if (ask("The file \"" + d->path + "\" doesn't exist anymore.\nKeep this file in editor?", false) == GTK_RESPONSE_NO) close_doc(d, false);
			else { d->encDirty = true; update_tab(d); update_title(); }
			continue;
		}
		gint64 mt = file_mtime(d->path);
		if (mt == d->mtime) continue;
		d->mtime = mt;
		switch_to(d);
		std::string msg = "\"" + d->path + "\"\n\nThis file has been modified by another program.\nDo you want to reload it";
		msg += doc_modified(d) ? " and lose the changes made in " APP_NAME "?" : "?";
		if (ask(msg, false) == GTK_RESPONSE_YES) reload_doc(d);
	}
	check_busy = false;
	return G_SOURCE_REMOVE;
}

static gboolean on_delete(GtkWidget*, GdkEvent*, gpointer)
{
	macro_stop();
	plugins_notify(PEv::BeforeShutdown, nullptr);
	// Remember the session before closing anything
	if (session_on()) save_session();
	// with the session snapshot on, unsaved tabs are kept (in ~/.lexpad/tempfiles), not asked about
	for (Doc* d : snapshot_on() ? std::vector<Doc*>() : all_docs()) {
		if (!doc_modified(d)) continue;
		switch_to(d);
		int r = ask("Save file \"" + (d->path.empty() ? doc_title(d) : d->path) + "\" ?", true);
		if (r == GTK_RESPONSE_CANCEL || (r == GTK_RESPONSE_YES && !save_doc(d, false))) {
			plugins_notify(PEv::CancelShutdown, nullptr);
			return TRUE;
		}
	}
	if (session_on()) save_session();
	else if (!app.noSession) unlink(cfg_file("session.ini").c_str());
	app.quitting = true;
	save_settings();
	plugins_notify(PEv::Shutdown, nullptr);
	return FALSE;
}

// status bar fields, as in Notepad++: double-click the document type for the Language menu,
// length/lines for Summary, Ln/Col/Pos for Go To, INS to switch overwrite mode; double-click or
// right-click the line ending or the encoding for their menus
static void popup_and_free(GtkWidget* m)
{
	gtk_widget_show_all(m);
	g_signal_connect(m, "deactivate", G_CALLBACK(+[](GtkMenuShell* w, gpointer) {
		g_idle_add([](gpointer p) -> gboolean { gtk_widget_destroy(GTK_WIDGET(p)); return G_SOURCE_REMOVE; }, w);
	}), nullptr);
	gtk_menu_popup_at_pointer(GTK_MENU(m), nullptr);
}

static gboolean status_click(GtkWidget*, GdkEventButton* e, gpointer field)
{
	int f = GPOINTER_TO_INT(field);
	bool dbl = e->type == GDK_2BUTTON_PRESS && e->button == 1;
	bool right = e->type == GDK_BUTTON_PRESS && e->button == 3;
	Doc* d = cur();
	if (!d || !(dbl || right)) return FALSE;
	switch (f) {
	case 0:
		if (!dbl) return FALSE;
		{
			GtkWidget* m = gtk_menu_new();
			build_language_menu(m);
			popup_and_free(m);
		}
		return TRUE;
	case 1: if (dbl) { cmd_summary(); return TRUE; } return FALSE;
	case 6: if (dbl) { SS(d->sci, SCI_SETZOOM, 0); return TRUE; } return FALSE;
	case 2: if (dbl) { goto_dialog(); return TRUE; } return FALSE;
	case 3: {
		GtkWidget* m = gtk_menu_new();
		int cur_eol = (int)SS(d->sci, SCI_GETEOLMODE);
		struct { int mode; const char* label; } eols[] = { { SC_EOL_CRLF, "Windows (CR LF)" }, { SC_EOL_LF, "Unix (LF)" }, { SC_EOL_CR, "Macintosh (CR)" } };
		for (auto& x : eols) {
			GtkWidget* it = gtk_check_menu_item_new_with_label(x.label);
			gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(it), TRUE);
			gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), x.mode == cur_eol);
			g_object_set_data(G_OBJECT(it), "eol", GINT_TO_POINTER(x.mode));
			g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem* i, gpointer) {
				set_eol(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(i), "eol")));
			}), nullptr);
			gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
		}
		popup_and_free(m);
		return TRUE;
	}
	case 4: {
		GtkWidget* m = gtk_menu_new();
		struct { Enc e; const char* l; } encs[] = { { Enc::ANSI, "ANSI" }, { Enc::UTF8, "UTF-8" }, { Enc::UTF8_BOM, "UTF-8-BOM" },
		                                            { Enc::UTF16BE, "UCS-2 BE BOM (UTF-16 BE)" }, { Enc::UTF16LE, "UCS-2 LE BOM (UTF-16 LE)" } };
		for (auto& x : encs) {
			GtkWidget* it = gtk_check_menu_item_new_with_label((std::string("Convert to ") + x.l).c_str());
			gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(it), TRUE);
			gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), x.e == d->enc);
			g_object_set_data(G_OBJECT(it), "enc", GINT_TO_POINTER((int)x.e));
			g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem* i, gpointer) {
				Enc e = (Enc)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(i), "enc"));
				set_encoding(e);
				// keep the Encoding menu's radio items in step
				auto it = app.encItems.find(e);
				if (it != app.encItems.end()) {
					app.syncing = true;
					gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), TRUE);
					app.syncing = false;
				}
			}), nullptr);
			gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
		}
		popup_and_free(m);
		return TRUE;
	}
	case 5:
		if (!dbl) return FALSE;
		SS(d->sci, SCI_SETOVERTYPE, !SS(d->sci, SCI_GETOVERTYPE));
		update_status();
		gtk_widget_grab_focus(d->sci);
		return TRUE;
	}
	return FALSE;
}

static void build_window()
{
	// A plain GtkWindow, not GtkApplicationWindow: Ubuntu loads appmenu-gtk-module into every GTK app,
	// and it converts our GtkMenuBar into the application's menubar model; GtkApplicationWindow then
	// rebuilds its own menubar from that model, which the module hijacks again -> endless recursion
	// and a stack-overflow segfault on startup (seen on Ubuntu 26.04 GNOME).
	app.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	if (app.gapp) gtk_application_add_window(app.gapp, GTK_WINDOW(app.win));
	gtk_window_set_default_size(GTK_WINDOW(app.win), app.set.winW, app.set.winH);
	if (app.set.maximized) gtk_window_maximize(GTK_WINDOW(app.win));
	if (app.set.alwaysOnTop) gtk_window_set_keep_above(GTK_WINDOW(app.win), TRUE);
	std::string iconPath = app.dataDir + "/icons/app.png";
	gtk_window_set_icon_from_file(GTK_WINDOW(app.win), iconPath.c_str(), nullptr);
	gtk_window_set_default_icon_name(APP_PKG);

	GtkCssProvider* css = gtk_css_provider_new();
	gtk_css_provider_load_from_data(css,
		".npp-tab-close { padding: 0; min-width: 16px; min-height: 16px; }\n"
		"notebook.npp-tabs tab { padding: 2px 6px; min-height: 0; }\n"
		".npp-status { padding: 1px 8px; }\n"
		// Apply Colour to Tab (Notepad++'s yellow, green, blue, orange and pink), see-through for dark themes
		".npp-tabcolor-1, .npp-tabcolor-2, .npp-tabcolor-3, .npp-tabcolor-4, .npp-tabcolor-5 { border-radius: 3px; padding: 0 3px; }\n"
		".npp-tabcolor-1 { background-color: rgba(255, 200, 0, 0.45); }\n"
		".npp-tabcolor-2 { background-color: rgba(60, 200, 60, 0.40); }\n"
		".npp-tabcolor-3 { background-color: rgba(60, 140, 255, 0.40); }\n"
		".npp-tabcolor-4 { background-color: rgba(255, 130, 20, 0.45); }\n"
		".npp-tabcolor-5 { background-color: rgba(255, 80, 180, 0.40); }\n", -1, nullptr);
	gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css);

	app.accel = gtk_accel_group_new();
	gtk_window_add_accel_group(GTK_WINDOW(app.win), app.accel);

	GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_add(GTK_CONTAINER(app.win), vbox);
	g_menubar = build_menus();
	gtk_box_pack_start(GTK_BOX(vbox), g_menubar, FALSE, FALSE, 0);
	// the menu shortcuts keep working while Distraction Free mode hides the menu bar
	g_signal_connect(g_menubar, "can-activate-accel", G_CALLBACK(+[](GtkWidget* w, guint, gpointer) -> gboolean {
		return app.distractionFree || (gtk_widget_is_sensitive(w) && gtk_widget_is_drawable(w));
	}), nullptr);
	gtk_box_pack_start(GTK_BOX(vbox), build_toolbar(), FALSE, FALSE, 0);

	// main and sub view (split view); the sub view is shown while it has tabs
	app.viewPaned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
	for (int v = 0; v < 2; ++v) {
		GtkWidget* nb = gtk_notebook_new();
		app.views[v] = nb;
		g_object_set_data(G_OBJECT(nb), "view", GINT_TO_POINTER(v));
		gtk_style_context_add_class(gtk_widget_get_style_context(nb), "npp-tabs");
		gtk_notebook_set_scrollable(GTK_NOTEBOOK(nb), TRUE);
		gtk_notebook_popup_enable(GTK_NOTEBOOK(nb));
		g_signal_connect_after(nb, "switch-page", G_CALLBACK(+[](GtkNotebook* book, GtkWidget* page, guint, gpointer) {
			Doc* d = doc_of(page);
			int v = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(book), "view"));
			if (!d || v != active_view()) return;   // a tab change in the other view isn't an activation
			update_title();
			update_status();
			sync_doc_menus(d);
			plugins_notify(PEv::BufferActivated, d);
			g_idle_add([](gpointer p) -> gboolean {
				GtkWidget* w = GTK_WIDGET(p);
				if (Doc* c = current_doc()) if (c->sci == w) gtk_widget_grab_focus(w);
				return G_SOURCE_REMOVE;
			}, page);
		}), nullptr);
		// double-click on empty tab bar area opens a new document in that view
		g_signal_connect(nb, "button-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, gpointer) -> gboolean {
			if (e->type == GDK_2BUTTON_PRESS && e->button == 1 && e->window == gtk_widget_get_window(w)) {
				app.activeView = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "view"));
				new_doc();
				return TRUE;
			}
			return FALSE;
		}), nullptr);
		if (v == 0) {
			gtk_paned_pack1(GTK_PANED(app.viewPaned), nb, TRUE, FALSE);
		} else {
			gtk_paned_pack2(GTK_PANED(app.viewPaned), nb, TRUE, FALSE);
			gtk_widget_set_no_show_all(nb, TRUE);
		}
	}
	app.notebook = app.views[0];
	apply_border_edge();   // Preferences > Margins/Border/Edge > No edge

	app.paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
	gtk_paned_pack1(GTK_PANED(app.paned), app.viewPaned, TRUE, FALSE);
	app.resultsBox = results_create();
	gtk_paned_pack2(GTK_PANED(app.paned), app.resultsBox, FALSE, TRUE);
	gtk_box_pack_start(GTK_BOX(vbox), plugins_dock_wrap(app.paned), TRUE, TRUE, 0);   // plugin panels dock around it

	GtkWidget* sb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	g_statusBox = sb;
	gtk_box_pack_start(GTK_BOX(vbox), incsearch_create(), FALSE, FALSE, 0);   // Search > Incremental Search
	g_statusSep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
	gtk_box_pack_start(GTK_BOX(vbox), g_statusSep, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(vbox), sb, FALSE, FALSE, 0);
	int widths[] = {0, 28, 34, 15, 13, 4, 5};
	for (int i = 0; i < 7; ++i) {
		app.status[i] = gtk_label_new("");
		gtk_label_set_xalign(GTK_LABEL(app.status[i]), 0);
		gtk_style_context_add_class(gtk_widget_get_style_context(app.status[i]), "npp-status");
		if (widths[i]) gtk_label_set_width_chars(GTK_LABEL(app.status[i]), widths[i]);
		gtk_label_set_ellipsize(GTK_LABEL(app.status[i]), i == 0 ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE);
		if (i) gtk_box_pack_start(GTK_BOX(sb), gtk_separator_new(GTK_ORIENTATION_VERTICAL), FALSE, FALSE, 0);
		// each field reacts to the mouse as in Notepad++ (see status_click)
		GtkWidget* ev = gtk_event_box_new();
		gtk_event_box_set_visible_window(GTK_EVENT_BOX(ev), FALSE);
		gtk_container_add(GTK_CONTAINER(ev), app.status[i]);
		g_signal_connect(ev, "button-press-event", G_CALLBACK(status_click), GINT_TO_POINTER(i));
		gtk_box_pack_start(GTK_BOX(sb), ev, i == 0, TRUE, 0);
	}
	gtk_widget_set_tooltip_text(app.status[1], "Double-click: Summary");
	gtk_widget_set_tooltip_text(app.status[2], "Double-click: Go To");
	gtk_widget_set_tooltip_text(app.status[3], "Double-click or right-click: line ending (EOL conversion)");
	gtk_widget_set_tooltip_text(app.status[4], "Double-click or right-click: encoding");
	gtk_widget_set_tooltip_text(app.status[5], "Double-click: insert / overwrite mode");
	gtk_widget_set_tooltip_text(app.status[6], "Zoom (Ctrl+wheel, Ctrl+Num+/-). Double-click: 100%");

	// drag & drop of files onto the tab bar / window
	static GtkTargetEntry targets[] = {{(gchar*)"text/uri-list", 0, 0}};
	for (GtkWidget* nb : app.views) {
		gtk_drag_dest_set(nb, GTK_DEST_DEFAULT_ALL, targets, 1, GDK_ACTION_COPY);
		g_signal_connect(nb, "drag-data-received", G_CALLBACK(+[](GtkWidget* w, GdkDragContext*, gint, gint, GtkSelectionData* sd, guint, guint, gpointer) {
			app.activeView = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "view"));   // open in the view dropped on
			gchar** uris = gtk_selection_data_get_uris(sd);
			for (gchar** u = uris; u && *u; ++u) {
				gchar* p = g_filename_from_uri(*u, nullptr, nullptr);
				if (p && g_file_test(p, G_FILE_TEST_IS_DIR)) workspace_add_folder(p);   // a folder opens as a workspace
				else if (p) open_file(p);
				g_free(p);
			}
			g_strfreev(uris);
		}), nullptr);
	}

	g_signal_connect(app.win, "delete-event", G_CALLBACK(on_delete), nullptr);
	g_signal_connect(app.win, "focus-in-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer) -> gboolean {
		g_timeout_add(150, check_disk, nullptr);
		return FALSE;
	}), nullptr);
	g_signal_connect(app.win, "configure-event", G_CALLBACK(+[](GtkWidget* w, GdkEventConfigure*, gpointer) -> gboolean {
		if (!app.set.maximized) gtk_window_get_size(GTK_WINDOW(w), &app.set.winW, &app.set.winH);
		return FALSE;
	}), nullptr);
	g_signal_connect(app.win, "window-state-event", G_CALLBACK(+[](GtkWidget*, GdkEventWindowState* e, gpointer) -> gboolean {
		app.set.maximized = (e->new_window_state & GDK_WINDOW_STATE_MAXIMIZED) != 0;
		return FALSE;
	}), nullptr);
	g_signal_connect(app.win, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer) -> gboolean {
		// Esc leaves Distraction Free mode (unless it closes an auto-completion list or a call tip)
		if (app.distractionFree && e->keyval == GDK_KEY_Escape && !(e->state & gtk_accelerator_get_default_mod_mask())) {
			Doc* d = cur();
			if (!d || !(SS(d->sci, SCI_AUTOCACTIVE) || SS(d->sci, SCI_CALLTIPACTIVE))) { set_distraction_free(false); return TRUE; }
		}
		if (plugins_plain_shortcut(e)) return TRUE;
		// Ctrl+C in the search results copies the selected found lines (before Edit > Copy's shortcut)
		if (gtk_window_get_focus(GTK_WINDOW(app.win)) == app.resultsView && (e->state & GDK_CONTROL_MASK) &&
		    (e->keyval == GDK_KEY_c || e->keyval == GDK_KEY_C || e->keyval == GDK_KEY_Insert)) {
			results_copy_lines();
			return TRUE;
		}
		// typing ( [ { " ' ` with text selected wraps the selection (Preferences > Editing)
		if (Doc* d = cur(); d && gtk_window_get_focus(GTK_WINDOW(app.win)) == d->sci &&
		    !(e->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK)) && surround_selection(d, gdk_keyval_to_unicode(e->keyval)))
			return TRUE;
		// Ctrl+Page Up / Page Down: the previous / next tab (also in the View > Tab menu)
		if ((e->state & gtk_accelerator_get_default_mod_mask()) == GDK_CONTROL_MASK &&
		    (e->keyval == GDK_KEY_Page_Up || e->keyval == GDK_KEY_Page_Down || e->keyval == GDK_KEY_KP_Page_Up || e->keyval == GDK_KEY_KP_Page_Down)) {
			GtkWidget* nb = view_notebook(active_view());
			int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(nb));
			int step = (e->keyval == GDK_KEY_Page_Up || e->keyval == GDK_KEY_KP_Page_Up) ? -1 : 1;
			if (n > 0) gtk_notebook_set_current_page(GTK_NOTEBOOK(nb), (gtk_notebook_get_current_page(GTK_NOTEBOOK(nb)) + step + n) % n);
			return TRUE;
		}
		if ((e->state & GDK_CONTROL_MASK) && (e->keyval == GDK_KEY_Tab || e->keyval == GDK_KEY_ISO_Left_Tab || e->keyval == GDK_KEY_KP_Tab)) {
			GtkWidget* nb = view_notebook(active_view());   // tabs of the active view
			int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(nb));
			int c = gtk_notebook_get_current_page(GTK_NOTEBOOK(nb));
			bool back = (e->state & GDK_SHIFT_MASK) || e->keyval == GDK_KEY_ISO_Left_Tab;
			if (n > 0) gtk_notebook_set_current_page(GTK_NOTEBOOK(nb), (c + (back ? n - 1 : 1)) % n);
			return TRUE;
		}
		// shortcuts on shifted keys, matched on the unshifted key (layout independent)
		guint base = 0;
		gdk_keymap_translate_keyboard_state(gdk_keymap_get_for_display(gdk_display_get_default()), e->hardware_keycode,
		                                    (GdkModifierType)0, e->group, &base, nullptr, nullptr, nullptr);
		GdkModifierType mods = (GdkModifierType)(e->state & gtk_accelerator_get_default_mod_mask());
		if (mods == (GDK_MOD1_MASK | GDK_SHIFT_MASK) && base == GDK_KEY_0) { if (cur()) cmd_fold(cur(), 1); return TRUE; }
		if ((mods & ~GDK_SHIFT_MASK) == GDK_CONTROL_MASK && base == GDK_KEY_equal) { sci_cmd(SCI_ZOOMIN); return TRUE; }
		// Alt shortcuts (e.g. HTML Tag's Alt+E) come before the menu bar's mnemonics (Alt+E = Edit),
		// as on Windows, where accelerators are translated before menu keys
		if ((mods & GDK_MOD1_MASK) && !(mods & GDK_CONTROL_MASK) &&
		    gtk_accel_groups_activate(G_OBJECT(app.win), gdk_keyval_to_lower(e->keyval), mods))
			return TRUE;
		return FALSE;
	}), nullptr);

	gtk_widget_show_all(vbox);
	gtk_widget_hide(app.resultsBox);
	gtk_widget_set_visible(app.toolbar, app.set.showToolbar);
	apply_theme_all();
}

// Everything the editor keeps lives in one folder, ~/.lexpad (NPP_HOME overrides it):
//   config.ini, session.ini, docking.ini, stylers.xml, themes/   settings
//   tempfiles/        unsaved tabs (session snapshot)
//   plugins/config/   plugin settings (NPPM_GETPLUGINSCONFIGDIR)
//   userDefineLangs/  User Defined Languages
//   cache/            downloads (YAML Tools' Kubernetes schemas)
std::string app_home()
{
	const char* env = g_getenv("NPP_HOME");
	return env && *env ? std::string(env) : std::string(g_get_home_dir()) + "/." APP_PKG;
}

// replaces "from" with "to" in a settings file (the files name other files by their full path)
static void replace_in_file(const std::string& p, const std::string& from, const std::string& to)
{
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(p.c_str(), &buf, &len, nullptr)) return;
	std::string s(buf, len);
	g_free(buf);
	bool changed = false;
	for (size_t i = s.find(from); i != std::string::npos; i = s.find(from, i + to.size())) {
		s.replace(i, from.size(), to);
		changed = true;
	}
	if (changed) g_file_set_contents(p.c_str(), s.data(), (gssize)s.size(), nullptr);
}

// 0.17 kept everything in ~/.notepadpp-linux (the editor was called NotepadPP_Linux then):
// moves it to ~/.lexpad, once, and fixes the paths in the settings and plugin settings
static bool migrate_notepadpp_linux_home(const std::string& base)
{
	const char* env = g_getenv("NPP_HOME");
	if (env && *env) return false;
	std::string old = std::string(g_get_home_dir()) + "/.notepadpp-linux";
	if (!g_file_test(old.c_str(), G_FILE_TEST_IS_DIR)) return false;
	if (rename(old.c_str(), base.c_str()) != 0) {
		g_printerr("cannot move %s to %s: %s\n", old.c_str(), base.c_str(), g_strerror(errno));
		return false;
	}
	for (const std::string& dir : {base, base + "/plugins/config"}) {
		GDir* d = g_dir_open(dir.c_str(), 0, nullptr);
		if (!d) continue;
		while (const char* name = g_dir_read_name(d)) {
			std::string p = dir + "/" + name;
			struct stat st;
			if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size < (1 << 20))
				replace_in_file(p, old + "/", base + "/");
		}
		g_dir_close(d);
	}
	g_printerr("settings moved from %s to %s\n", old.c_str(), base.c_str());
	return true;
}

// moves an older version's folders (~/.notepadpp-linux, ~/.config/notepadpp-linux,
// ~/.notepad++/tempfiles and ~/.cache/notepad++/yaml-tools) into the one folder, once
static void migrate_old_settings()
{
	std::string base = app.cfgDir;
	if (g_file_test(base.c_str(), G_FILE_TEST_EXISTS)) return;
	if (migrate_notepadpp_linux_home(base)) return;
	std::string oldCfg = std::string(g_get_user_config_dir()) + "/notepadpp-linux";
	std::string oldTempParent = std::string(g_get_home_dir()) + "/.notepad++";
	std::string oldTemp = oldTempParent + "/tempfiles";
	std::string oldCacheParent = std::string(g_get_user_cache_dir()) + "/notepad++";
	std::string oldCache = oldCacheParent + "/yaml-tools";
	bool moved = false;
	if (g_file_test(oldCfg.c_str(), G_FILE_TEST_IS_DIR)) {
		if (rename(oldCfg.c_str(), base.c_str()) == 0) moved = true;
		else g_printerr("cannot move %s to %s: %s\n", oldCfg.c_str(), base.c_str(), g_strerror(errno));
	}
	g_mkdir_with_parents(base.c_str(), 0700);
	if (g_file_test(oldTemp.c_str(), G_FILE_TEST_IS_DIR) && rename(oldTemp.c_str(), (base + "/tempfiles").c_str()) == 0) {
		moved = true;
		rmdir(oldTempParent.c_str());   // only if it's now empty
	}
	if (g_file_test(oldCache.c_str(), G_FILE_TEST_IS_DIR)) {
		g_mkdir_with_parents((base + "/cache").c_str(), 0700);
		if (rename(oldCache.c_str(), (base + "/cache/yaml-tools").c_str()) == 0) rmdir(oldCacheParent.c_str());
	}
	if (!moved) return;
	// the settings and the session name files by their full path
	for (const char* f : {"config.ini", "session.ini"}) {
		std::string p = base + "/" + f;
		gchar* buf = nullptr;
		if (!g_file_get_contents(p.c_str(), &buf, nullptr, nullptr)) continue;
		std::string s = buf;
		g_free(buf);
		auto rep = [&s](const std::string& from, const std::string& to) {
			for (size_t i = s.find(from); i != std::string::npos; i = s.find(from, i + to.size())) s.replace(i, from.size(), to);
		};
		rep("=" + oldCfg + "/", "=" + base + "/");
		rep("=" + oldTemp + "/", "=" + base + "/tempfiles/");
		g_file_set_contents(p.c_str(), s.c_str(), (gssize)s.size(), nullptr);
	}
	g_printerr("settings moved to %s\n", base.c_str());
}

static void init_data()
{
	std::vector<std::string> cands;
	if (const char* env = g_getenv("NPP_DATA")) cands.push_back(env);
	char exe[PATH_MAX];
	ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n > 0) {
		exe[n] = 0;
		std::string dir = dirname_of(exe);
		cands.push_back(dir + "/data");
		cands.push_back(dir + "/../share/" APP_PKG);
	}
	cands.push_back("/usr/share/" APP_PKG);
	for (auto& c : cands)
		if (g_file_test((c + "/langs.xml").c_str(), G_FILE_TEST_EXISTS)) { app.dataDir = abs_path(c); break; }
	if (app.dataDir.empty()) g_printerr("warning: cannot find the data directory (langs.xml)\n");
	app.cfgDir = app_home();
	migrate_old_settings();
	g_mkdir_with_parents(app.cfgDir.c_str(), 0700);
	load_settings();
	std::string langs = cfg_file("langs.xml");
	if (!g_file_test(langs.c_str(), G_FILE_TEST_EXISTS)) langs = app.dataDir + "/langs.xml";
	load_langs(langs, app.langs);
	load_current_theme();
	udl_load_all();
}

static void ensure_window()
{
	if (app.win) return;
	build_window();
	plugins_load(app.pluginsMenu);
	if (session_on()) restore_session();
	// with -nosession, Function List opens as it was left only if Preferences > Multi-Instance & Date says so
	if (app.set.funcList && (!app.noSession || app.set.nosessFuncList)) funclist_toggle(true);
	else if (app.set.funcList) {
		app.syncing = true;
		set_check("funclist", false);
		app.syncing = false;
	}
	// Document List and Folder as Workspace open as they were left (the workspace's folders come
	// from the session)
	if (app.set.docList) doclist_toggle(true);
	if (app.set.workspace && !workspace_roots().empty()) workspace_toggle(true);
	else if (app.set.workspace) {
		app.syncing = true;
		set_check("workspace", false);
		app.syncing = false;
	}
	restart_snapshot_timer();
	if (all_docs().empty()) new_doc();
	gtk_widget_show(app.win);
	plugins_notify(PEv::Ready, nullptr);
	// the user's shortcut changes, once every menu is built (plugins rearrange theirs when ready)
	g_idle_add_full(G_PRIORITY_LOW, [](gpointer) -> gboolean { shortcuts_apply(); return G_SOURCE_REMOVE; }, nullptr, nullptr);
	plugins_notify(PEv::BufferActivated, current_doc());
	if (g_getenv("NPP_RUN_PLUGIN_CMD"))
		g_timeout_add(500, [](gpointer) -> gboolean { plugins_run_by_name(g_getenv("NPP_RUN_PLUGIN_CMD")); return G_SOURCE_REMOVE; }, nullptr);
}

static void on_activate(GApplication*, gpointer)
{
	ensure_window();
	gtk_window_present(GTK_WINDOW(app.win));
}

// -nLINE / -cCOLUMN from the command line, as the "open" hint "goto:LINE:COLUMN" (0 = not given).
// The first instance gets no hint from GApplication for its own command line, so it keeps it here.
static std::string g_startHint;

static void goto_line_column(Doc* d, long line, long col)
{
	if (!d || (line <= 0 && col <= 0)) return;
	sptr_t l = std::min<sptr_t>(std::max(1L, line) - 1, SS(d->sci, SCI_GETLINECOUNT) - 1);
	sptr_t pos = col > 0 ? SS(d->sci, SCI_FINDCOLUMN, l, col - 1) : SS(d->sci, SCI_POSITIONFROMLINE, l);
	SS(d->sci, SCI_ENSUREVISIBLEENFORCEPOLICY, l);
	SS(d->sci, SCI_GOTOPOS, pos);
	// a window that was just shown may not have its size yet: scroll again once it has
	g_idle_add([](gpointer id) -> gboolean {
		for (Doc* x : all_docs())
			if (x->bufId == GPOINTER_TO_INT(id) && x == current_doc()) SS(x->sci, SCI_SCROLLCARET);
		return G_SOURCE_REMOVE;
	}, GINT_TO_POINTER(d->bufId));
}

static void on_open(GApplication*, GFile** files, gint n, const gchar* hint, gpointer)
{
	ensure_window();
	std::string h = hint && *hint ? hint : g_startHint;
	g_startHint.clear();
	long line = 0, col = 0;
	if (h.compare(0, 5, "goto:") == 0) sscanf(h.c_str() + 5, "%ld:%ld", &line, &col);
	for (gint i = 0; i < n; ++i) {
		gchar* p = g_file_get_path(files[i]);
		if (!p) continue;
		if (g_file_test(p, G_FILE_TEST_IS_DIR)) workspace_add_folder(p);   // a folder opens as a workspace
		else goto_line_column(open_file(p), line, col);
		g_free(p);
	}
	gtk_window_present(GTK_WINDOW(app.win));
}

// Trim GTK_MODULES (also for programs the editor starts, which inherit it). Applies to X11 and Wayland:
//  - gail, atk-bridge: built into GTK 3 since 3.10 (accessibility keeps working). Ubuntu still lists
//    them; where the module file exists GTK prints "Not loading module "atk-bridge": The
//    functionality is provided by GTK natively. Please try to not load it." Dropped everywhere.
//  - appmenu-gtk-module, unity-gtk-module: only useful on desktops with a global menu bar (Unity,
//    KDE, MATE...). GNOME has none, and there the module just prints a Gdk-CRITICAL on Wayland (it
//    queries the window before it has a surface). Dropped on GNOME only (X11 or Wayland).
static void drop_useless_gtk_modules()
{
	const char* desk = g_getenv("XDG_CURRENT_DESKTOP");
	const char* mods = g_getenv("GTK_MODULES");
	if (!mods) return;
	bool gnome = desk && strstr(desk, "GNOME");
	gchar** parts = g_strsplit(mods, ":", -1);
	std::string keep;
	for (gchar** p = parts; *p; ++p) {
		if (!**p || !strcmp(*p, "gail") || !strcmp(*p, "atk-bridge")) continue;
		if (gnome && (!strcmp(*p, "appmenu-gtk-module") || !strcmp(*p, "unity-gtk-module"))) continue;
		if (!keep.empty()) keep += ':';
		keep += *p;
	}
	g_strfreev(parts);
	if (keep.empty()) g_unsetenv("GTK_MODULES");
	else g_setenv("GTK_MODULES", keep.c_str(), TRUE);
}

int main(int argc, char** argv)
{
	drop_useless_gtk_modules();
	// hidden helper: lexpad --export-pdf out.pdf in.txt
	if (argc == 4 && !strcmp(argv[1], "--export-pdf")) {
		gtk_init(&argc, &argv);
		init_data();
		app.set.rememberSession = false;
		build_window();
		gtk_widget_realize(app.win);
		new_doc();
		Doc* d = open_file(argv[3], false);
		if (!d) { g_printerr("cannot open %s\n", argv[3]); return 1; }
		print_doc(d, argv[2]);
		return 0;
	}
	if (argc == 2 && (!strcmp(argv[1], "--version") || !strcmp(argv[1], "-v"))) {
		printf("Lexpad %s\n", APP_VERSION);
		return 0;
	}
	if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
		printf("Usage: lexpad [-multiInst] [-nosession] [-openSession SESSIONFILE] [-nLINE] [-cCOLUMN]\n"
		       "              [--workspace FOLDER] [-openFoldersAsWorkspace FOLDER...] [FILE|FOLDER...]\n"
		       "A folder opens in View > Folder as Workspace.\n");
		return 0;
	}
	bool multi = false;
	std::vector<char*> args{argv[0]};
	std::vector<std::string> sessionFiles;
	long gotoLine = 0, gotoCol = 0;
	for (int i = 1; i < argc; ++i) {
		if (!strcmp(argv[i], "-multiInst") || !strcmp(argv[i], "--new-instance")) multi = true;
		else if (!strcmp(argv[i], "-nosession")) app.noSession = true;
		else if (!strcmp(argv[i], "-openSession") && i + 1 < argc) sessionFiles.push_back(argv[++i]);
		else if (!strcmp(argv[i], "--workspace") && i + 1 < argc) args.push_back(argv[++i]);   // folders open as workspaces anyway
		else if (!strcmp(argv[i], "-openFoldersAsWorkspace")) continue;                        // (Notepad++'s option)
		else if ((argv[i][0] == '-' && (argv[i][1] == 'n' || argv[i][1] == 'c')) && argv[i][2] && strspn(argv[i] + 2, "0123456789") == strlen(argv[i] + 2))
			(argv[i][1] == 'n' ? gotoLine : gotoCol) = atol(argv[i] + 2);
		else args.push_back(argv[i]);
	}
	init_data();
	// Preferences > Multi-Instance & Date
	if (app.set.multiInst == 1) multi = true;
	// -openSession: the session's files are opened like files on the command line (by the running
	// instance if there is one)
	for (const auto& sf : sessionFiles) {
		SessionData sd;
		if (!read_session_file(sf, sd)) { g_printerr("cannot read the session file %s\n", sf.c_str()); continue; }
		for (const auto& f : sd.files) args.push_back(g_strdup(f.path.c_str()));
	}
	args.push_back(nullptr);
	GApplicationFlags fl = (GApplicationFlags)(G_APPLICATION_HANDLES_OPEN | (multi ? G_APPLICATION_NON_UNIQUE : 0));
	app.gapp = gtk_application_new(APP_ID, fl);
	g_signal_connect(app.gapp, "activate", G_CALLBACK(on_activate), nullptr);
	g_signal_connect(app.gapp, "open", G_CALLBACK(on_open), nullptr);
	if (gotoLine > 0 || gotoCol > 0) {
		std::string hint = "goto:" + std::to_string(gotoLine) + ":" + std::to_string(gotoCol);
		if (g_application_register(G_APPLICATION(app.gapp), nullptr, nullptr) && g_application_get_is_remote(G_APPLICATION(app.gapp))) {
			// a running instance opens the files: pass it the line and column with them
			std::vector<GFile*> files;
			for (size_t i = 1; i + 1 < args.size(); ++i) files.push_back(g_file_new_for_commandline_arg(args[i]));
			if (files.empty()) g_application_activate(G_APPLICATION(app.gapp));
			else g_application_open(G_APPLICATION(app.gapp), files.data(), (gint)files.size(), hint.c_str());
			for (GFile* f : files) g_object_unref(f);
			// the call goes over D-Bus: send it before exiting
			if (GDBusConnection* c = g_application_get_dbus_connection(G_APPLICATION(app.gapp))) g_dbus_connection_flush_sync(c, nullptr, nullptr);
			return 0;   // not unreferenced: GLib warns when a registered application is freed outside g_application_run()
		}
		g_startHint = hint;
	}
	int st = g_application_run(G_APPLICATION(app.gapp), (int)args.size() - 1, args.data());
	g_object_unref(app.gapp);
	return st;
}
