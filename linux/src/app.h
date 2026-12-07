// Lexpad (GTK3 port built on Notepad++'s Scintilla/Lexilla)
// This program is free software; you can redistribute it and/or modify it under the
// terms of the GNU General Public License as published by the Free Software Foundation;
// either version 3 of the License, or (at your option) any later version.
#pragma once

#include <gtk/gtk.h>

// GLib 2.70 renamed these; Rocky/RHEL 9 ships GLib 2.68
#if !GLIB_CHECK_VERSION(2, 70, 0)
#define g_pattern_spec_match_string g_pattern_match_string
#define g_spawn_check_wait_status g_spawn_check_exit_status
#endif
#include <string>
#include <vector>
#include <map>
#include <functional>

#ifndef GTK
#define GTK
#endif
#include "Scintilla.h"
#include "ScintillaWidget.h"
#include "SciLexer.h"

#define APP_NAME      "Lexpad"
#define APP_PKG       "lexpad"
#define APP_ID        "io.github.oreillymj.Lexpad"
#ifndef APP_VERSION
#define APP_VERSION   "0.1.0"
#endif

#define MARK_BOOKMARK 20
#define INDIC_URL      8     // Notepad++'s URL_INDIC
#define INDIC_STYLE5  21     // Style All Occurrences of Token: 5th style ... 1st style (25)
#define INDIC_STYLE1  25
#define INDIC_TAGATTR 26
#define INDIC_TAGMATCH 27
#define INDIC_INCSEARCH 28   // Notepad++'s SCE_UNIVERSAL_FOUND_STYLE_INC
#define INDIC_SMART   29
#define INDIC_FOUND   31

sptr_t SS(GtkWidget* sci, unsigned int msg, uptr_t wp = 0, sptr_t lp = 0);

// ---------------------------------------------------------------- language & style data
struct StyleDef {
	int id = -1;
	std::string name, fg, bg, font, kwClass, userKw;
	int fontStyle = -1;   // bit 1 bold, 2 italic, 4 underline; -1 = unspecified
	int fontSize = 0;
};

struct LexerStyle {
	std::string name, desc, ext;
	std::vector<StyleDef> styles;
};

struct Theme {
	std::string path;
	std::map<std::string, LexerStyle> lexers;
	std::vector<StyleDef> global;
	const StyleDef* global_style(const char* name) const;
};

struct LangInfo {
	const char* name;      // name used in langs.xml / stylers.xml
	const char* shortName; // menu name
	const char* longName;  // status bar name
	const char* lexer;     // Lexilla lexer name
};

struct LangDef {
	std::string name, ext, commentLine, commentStart, commentEnd;
	std::map<std::string, std::string> keywords;
};

struct ApiFunc { std::string retVal, params, descr; };
struct ApiData {
	bool loaded = false, ignoreCase = true;
	std::string startFunc = "(", stopFunc = ")", paramSep = ",";
	std::vector<std::string> words;
	std::map<std::string, std::vector<ApiFunc>> funcs;
};

// a User Defined Language (Notepad++ UDL XML); documents using one have the language "udl:<name>"
struct UdlStyle { StyleDef def; int nesting = 0; };
struct UdlDef {
	std::string name, ext, version, file;
	bool darkTheme = false, caseIgnored = false, allowFoldOfComments = false, foldCompact = false;
	int forcePureLC = 0, decimalSeparator = 0;
	bool prefix[8] = {};
	std::string kw[SCE_USER_KWLIST_TOTAL];
	std::vector<UdlStyle> styles;
	int uid = 0;              // userDefine.udlName: tells LexUser's per-language caches apart
};
// udl.cpp
std::string udl_dir();                             // ~/.lexpad/userDefineLangs
bool is_udl(const std::string& lang);
const UdlDef* udl_find(const std::string& lang);   // by "udl:<name>"
bool udl_parse_file(const std::string& path, std::vector<UdlDef>& out, std::string* err);
void udl_load_all();                               // (re)reads every UDL into app.udls
std::string udl_for_file(const std::string& fileName);   // "udl:<name>" or ""

const std::vector<LangInfo>& lang_table();
const LangInfo* lang_info(const std::string& name);
bool load_langs(const std::string& path, std::vector<LangDef>& out);
bool load_theme(const std::string& path, Theme& out);
bool load_api(const std::string& path, ApiData& out);

// ---------------------------------------------------------------- documents
enum class Enc { ANSI, UTF8, UTF8_BOM, UTF16LE, UTF16BE };
const char* enc_name(Enc e);
std::string decode_bytes(const char* buf, gsize len, Enc& enc);
bool encode_text(const char* utf8, gsize len, Enc enc, std::string& out);

struct Doc {
	GtkWidget* sci = nullptr;
	GtkWidget* tabBox = nullptr;
	GtkWidget* tabIcon = nullptr;
	GtkWidget* tabLabel = nullptr;
	std::string path;      // empty for "new N"
	int newNum = 0;
	std::string title;     // a new document's tab name after File > Rename (empty: "new N")
	std::string lang = "normal";
	bool langDefault = false;   // lang is Preferences > New Document's default, not chosen or detected
	Enc enc = Enc::UTF8;
	bool encDirty = false;
	gint64 mtime = 0;
	bool diskMissing = false;
	int numWidth = 0;
	int bufId = 0;         // Notepad++ BufferID given to plugins (small int: some plugins truncate it)
	int tabColor = 0;      // Apply Colour to Tab: 0 none, 1-5 (saved in the session)
	bool large = false;    // over Preferences > Performance's large file size (restricted features)
	// session snapshot: the backup of this tab's unsaved text (~/.lexpad/tempfiles), and
	// whether the text changed since it was written
	std::string backupPath;
	bool backupDirty = true;
	bool transient = false;   // View > Hex View's tab: not kept in the session
};

struct Settings {
	int tabWidth = 4;
	bool useSpaces = false, wordWrap = false, showWs = false, showEol = false, indentGuides = true;
	bool autoComplete = true, smartHighlight = true, rememberSession = true, autoIndent = true;
	bool alwaysOnTop = false, showToolbar = true;
	int edgeColumn = 0;
	std::string theme;               // full path, empty = default
	std::string font;                // pango font name override, empty = theme font
	int winW = 1100, winH = 760;
	bool maximized = false;
	std::vector<std::string> recent, findHist, replHist, dirHist;
	std::string fifFilters = "*.*";
	std::string runCmd;
	// Preferences > Indentation: per-language tab size and tabs/spaces (unset = the defaults above)
	struct LangIndent { int tabWidth; bool useSpaces; };
	std::map<std::string, LangIndent> langIndent;
	// Preferences > New Document
	int newEol = 2;                  // SC_EOL_LF
	int newEnc = 1;                  // (int)Enc::UTF8
	std::string newLang = "normal";  // Preferences > New Document > Default language
	// Preferences > Backup: session snapshot (unsaved tabs are kept across restarts)
	bool snapshot = true;
	int snapshotSeconds = 7;
	// Preferences > Auto-Completion (Notepad++'s options and defaults)
	int autocStatus = 2;             // 0 function completion, 1 word completion, 2 both
	int autocFromLen = 1;            // from the Nth character (1-9)
	bool autocBrief = false, funcParams = true, autocUseTab = true, autocUseEnter = true, autocIgnoreNumbers = true;
	// Auto-Insert: matched ( [ { " ' and the html/xml close tag; three user-defined pairs
	bool autoParen = false, autoBracket = false, autoCurly = false, autoDQuote = false, autoQuote = false, autoTag = false;
	std::string pairOpen[3], pairClose[3];
	// View > Function List: shown, and sorted A to Z
	bool funcList = false, funcListSort = false;
	// View > Document List: shown, and its order (0 tab order, 1/2 name A-Z/Z-A, 3/4 path A-Z/Z-A)
	bool docList = false;
	int docListSort = 0;
	// View > Folder as Workspace: shown, hidden files listed, size and date columns
	bool workspace = false, wsHidden = false, wsColumns = false;
	// Preferences > Margins/Border/Edge (Notepad++'s defaults)
	int foldStyle = 3;               // 0 simple, 1 arrow, 2 circle tree, 3 box tree, 4 none
	int borderWidth = 2;             // pixels around the editor (0-30)
	bool borderEdge = true;          // the frame around the editor ("No edge" off)
	std::string edgeColumns;         // vertical edges: "80" or "80 100 120"; empty = none
	bool edgeBackground = false;     // a single edge as a background colour past the column
	bool chMargin = true, chText = false;   // change history in the margin / as text indicators
	bool lineNumbers = true, lineNumDynamic = true;
	bool bookmarkMargin = true;
	int padLeft = 0, padRight = 0;   // pixels between the margins and the text
	int dfDivPart = 4;               // Distraction Free: the text takes (n-2)/n of the width (3-9)
	// Preferences > Highlighting
	bool markAllCase = false, markAllWord = true;       // Style All Occurrences of Token
	bool tagMatch = true, tagAttr = true, tagNonHtml = false;
	bool smartOtherView = false, smartCase = false, smartWord = true, smartUseFind = false;
	// Preferences > Searching
	int inSelThreshold = 1024;       // selections this long tick "In selection" (0 = never)
	bool fifDirFromDoc = false;      // Find in Files directory follows the active document
	bool fillFind = true;            // Find field from the selected text...
	int fillFindMax = 1024;          // ...up to this many characters
	bool fillFindWord = true;        // ...or the word at the caret
	bool findMonospace = false, findStayOpen = false, oneEntryPerLine = true, fifOnDisk = false;
	// Preferences > Multi-Instance & Date
	int multiInst = 0;               // 0 mono-instance, 1 always multi-instance, 2 sessions in a new instance
	bool dtReverse = false;          // Insert Date Time: date before time
	std::string dtFormat = "yyyy-MM-dd HH:mm:ss";
	bool nosessFuncList = false, nosessPluginPanels = false;   // panels kept with -nosession
	// Preferences > Performance (large files)
	bool largeRestrict = true;
	int largeMB = 200;
	bool largeNoWrap = true, largeAutoc = false, largeSmart = false, largeBrace = false, largeLink = false;
	bool suppress2GB = false;
	bool clickableLinks = true;      // URLs underlined; double-click opens them
	// Preferences > General: exit when the last tab is closed; where the Open / Save dialogs start
	bool exitLastTab = false;
	int dialogDir = 0;               // 0 the current document's folder, 1 the last folder used, 2 dialogFolder
	std::string dialogFolder, lastDialogDir;
	bool surroundSel = true;         // Preferences > Editing: typing ( [ { " ' ` wraps the selection
};

std::string app_home();              // ~/.lexpad (NPP_HOME overrides): all settings, tempfiles, plugin config, UDLs
std::string backup_dir();            // ~/.lexpad/tempfiles
void remove_backup(Doc* d);          // the tab was saved or closed: its backup is no longer needed

// the indentation for a language (Preferences > Indentation)
int tab_width_for(const std::string& lang);
bool use_spaces_for(const std::string& lang);
void apply_indent(Doc* d);           // the document's language's indentation

struct MacroStep { unsigned msg; uptr_t wp; sptr_t lp; std::string str; bool hasStr; };

struct App {
	GtkApplication* gapp = nullptr;
	GtkWidget* win = nullptr;
	GtkWidget* notebook = nullptr;      // = views[0], the main view
	GtkWidget* views[2] = {};           // main and sub view tab groups (split view)
	GtkWidget* viewPaned = nullptr;
	int activeView = 0;
	bool syncScrollV = false, syncScrollH = false;
	GtkWidget* paned = nullptr;
	GtkWidget* toolbar = nullptr;
	GtkWidget* resultsBox = nullptr;
	GtkWidget* resultsView = nullptr;
	GtkTreeStore* resultsStore = nullptr;
	GtkWidget* status[7] = {};   // Notepad++'s six fields, then the zoom level
	GtkWidget* recentMenu = nullptr;
	GtkWidget* themeMenu = nullptr;
	GtkWidget* pluginsMenu = nullptr;
	GtkAccelGroup* accel = nullptr;
	std::map<Enc, GtkWidget*> encItems;
	std::map<std::string, GtkWidget*> checks;   // menu check items by key
	std::map<int, GtkWidget*> idmItems;         // menu items by Notepad++ IDM_* id (for plugins)
	std::map<std::string, GtkWidget*> toggles;  // toolbar toggles by key
	std::string dataDir, cfgDir;
	Settings set;
	Theme theme;
	std::vector<LangDef> langs;
	std::vector<UdlDef> udls;
	std::map<std::string, ApiData> apis;
	std::vector<std::string> closedStack;
	std::vector<MacroStep> macro;
	GtkWidget* recordingSci = nullptr;
	bool syncing = false;
	bool quitting = false;
	std::string exportPdf;   // --export-pdf mode
	bool noSession = false;  // -nosession: no session restored or saved
	bool distractionFree = false;
};
extern App app;

// main.cpp
Doc* current_doc();
Doc* doc_of(GtkWidget* sci);
std::vector<Doc*> all_docs();       // main view's tabs, then the sub view's
Doc* new_doc();                     // in the active view
// split view
GtkWidget* view_notebook(int v);
int doc_view(Doc* d);               // 0 main, 1 sub
std::vector<Doc*> view_docs(int v);
Doc* view_current(int v);
int active_view();
Doc* clone_of(Doc* d);              // the other tab showing the same document, if any
void move_to_other_view(Doc* d);
Doc* clone_to_other_view(Doc* d);
void switch_to_other_view();
void sync_scroll(Doc* d);           // keep the other view in step (View > Synchronize Scrolling)
Doc* open_file(const std::string& path, bool reportErrors = true);
bool save_doc(Doc* d, bool saveAs);
std::string doc_title(Doc* d);
void results_copy_lines();          // Search results: copy the selected found lines
bool doc_modified(Doc* d);
void update_tab(Doc* d);
void update_title();
void update_status();
void switch_to(Doc* d);
void goto_line_col(Doc* d, int line, gint64 col, int len);
void error_box(const std::string& msg);
std::string get_sel_or_word(Doc* d, bool wordIfEmpty);
void push_history(std::vector<std::string>& h, const std::string& s, size_t max = 15);
void message_box(const std::string& msg);
void refresh_toolbar_icons();
bool reload_document(Doc* d);
void doc_lang_changed(Doc* d);       // after the user/plugin changed a document's language
bool app_menu_command(int idm);      // Notepad++ IDM_* command ids (for NPPM_MENUCOMMAND)
GtkWidget* editor_menu_item(int idm);                  // the editor's menu item for an IDM_* id, if mapped
void editor_set_check_quietly(GtkWidget* item, bool on);  // change a check mark without running its action

// plugins.cpp (Notepad++ plugin host); events are sent to plugins as NPPN_* notifications
enum class PEv { Ready, BufferActivated, FileBeforeOpen, FileOpened, FileBeforeSave, FileSaved, FileBeforeClose, FileClosed,
                 FileBeforeRename, FileRenamed, FileRenameCancel,
                 LangChanged, StylesUpdated, BeforeShutdown, CancelShutdown, Shutdown };
void plugins_load(GtkWidget* pluginsMenu);
bool plugins_active();
void plugins_notify(PEv ev, Doc* d);
void plugins_sci_notify(Doc* d, SCNotification* n);
void plugins_setup_doc(Doc* d);
void plugins_set_check(int cmdID, bool on);
void plugins_prefs_changed();
void plugins_docks_hidden(bool hidden);                 // Distraction Free mode hides the dock areas                        // NPPN_LINUX_PREFSCHANGED after Preferences OK
bool plugins_run_by_name(const std::string& spec);   // "Plugin/Item"
bool plugins_plain_shortcut(GdkEventKey* e);          // a plugin shortcut without Ctrl/Alt, in a document
GtkWidget* plugins_dock_wrap(GtkWidget* center);     // left/right/bottom dock areas for plugin panels
void host_dock_add(GtkWidget* w, const wchar_t* name, bool left = false);   // the editor's own panels in those areas
void host_dock_show(GtkWidget* w, bool show);
std::vector<std::string> plugins_search_path();

// editor.cpp
void setup_editor(Doc* d);
void apply_language(Doc* d, const std::string& lang);
void apply_view(Doc* d);
void apply_theme_all();
bool theme_is_dark();
std::string detect_language(const std::string& path, const char* text, gsize len);
const LangDef* lang_def(const std::string& name);
void update_number_margin(Doc* d, bool force = false);
void cmd_toggle_comment(Doc* d, int mode);   // 0 toggle, 1 comment, 2 uncomment, 3 block
void cmd_autocomplete(Doc* d, bool apiOnly, bool docOnly);
void cmd_calltip(Doc* d);
void cmd_lines(Doc* d, int op);
void cmd_case(Doc* d, int op);
void cmd_encode(Doc* d, int op);     // 0 URL encode, 1 URL decode, 2 Base64 encode, 3 Base64 decode
bool surround_selection(Doc* d, gunichar c);   // typed ( [ { " ' ` with text selected
std::string url_at(Doc* d, sptr_t pos);        // the link at a position, "" if none
void editor_context_menu(Doc* d, sptr_t pos);  // main.cpp: the editor's right-click menu
void cmd_bookmark(Doc* d, int op);
void bookmark_margin_menu(Doc* d);   // right-click in the bookmark margin
void set_tab_color(Doc* d, int c);   // Apply Colour to Tab (0 = none, 1-5)
void cmd_fold(Doc* d, int op);
void cmd_brace(Doc* d, bool select);
void print_doc(Doc* d, const char* exportFile);
void clear_smart_highlight(Doc* d);
void apply_margins(Doc* d);          // Preferences > Margins/Border/Edge
void apply_change_history(Doc* d, bool keep = true);   // SCI_SETCHANGEHISTORY from the settings
void style_token(Doc* d, int style); // Search > Style All Occurrences of Token (1-5)
void clear_token_style(Doc* d, int style);   // 1-5, 0 = all
void url_hotspots(Doc* d);           // underline the URLs in view
bool doc_allows(Doc* d, int what);   // large file restriction: 0 autoc, 1 smart, 2 brace, 3 link
std::string format_date_picture(GDateTime* dt, const std::string& pic);   // Windows date/time pictures

// for the editor's panels (Document List, Folder as Workspace)
GdkPixbuf* doc_state_icon(Doc* d);   // the tab's saved / unsaved / read-only icon
bool doc_close(Doc* d);              // as the tab's close button
void doc_tab_menu(Doc* d, GdkEvent* ev);   // the tab's right-click menu
void open_terminal_in(const std::string& dir);
void copy_text(const std::string& s);   // to the clipboard

// doclist.cpp: View > Document List
void doclist_toggle(bool show);
void doclist_refresh();              // the tabs, or a document's name or state, changed

// workspace.cpp: View > Folder as Workspace
void workspace_toggle(bool show);
void workspace_add_folder(const std::string& dir, bool show = true);
void workspace_open_folder_dialog(); // File > Open Folder as Workspace...
std::vector<std::string> workspace_roots();
void workspace_set_roots(const std::vector<std::string>& roots);   // from the session (panel not shown)

// tools.cpp
GtkWidget* shortcut_entry(const std::string& accel);   // shows the key combination pressed in it
std::string shortcut_entry_get(GtkWidget* e);         // "<Control><Alt>x" or ""
void column_editor();                                 // Edit > Column Editor
std::string shortcut_owner(const std::string& accel); // main.cpp: the menu item with that shortcut ("Edit > Copy"), or ""
GtkWidget* incsearch_create();                        // Search > Incremental Search bar
void incsearch_show(bool show);
bool incsearch_visible();
void hex_view();                                      // View > Hex View

// funclist.cpp: View > Function List (Notepad++'s functionList/*.xml parsers)
void funclist_toggle(bool show);
void funclist_update(Doc* d);            // the document changed (switched to, saved, language)
void funclist_text_changed(Doc* d);      // edited: re-parsed after a pause
void funclist_caret_moved(Doc* d);       // selects the function the caret is in

// find.cpp
void find_show(int mode);
void find_in_files_in(const std::string& dir);   // the Find in Files tab with that directory
void find_again(bool backward);
void find_selected(bool backward);
void goto_dialog();
bool find_dialog_options(bool& matchCase, bool& wholeWord);   // the Find dialog's match case / whole word
void find_apply_prefs();             // Preferences > Searching (the dialog's font)
GtkWidget* results_create();
void results_toggle();
