// Notepad++ plugin host for Linux.
//
// Plugins are shared objects built from Notepad++ plugin sources against sdk (a small
// windows.h stand-in plus Notepad++'s own PluginInterface.h / Notepad_plus_msgs.h). They export the
// usual setInfo / getName / getFuncsArray / beNotified / messageProc functions. Plugins talk to the
// editor with SendMessage(): NPPM_* messages to nppData._nppHandle, SCI_* messages to a Scintilla
// handle. Notifications (NPPN_* and Scintilla's SCN_*) arrive through beNotified().
//
// Notepad++ has one Scintilla view that shows whichever buffer is active; this port has a Scintilla
// widget per tab. nppData._scintillaMainHandle is therefore a stand-in handle that always means
// "the current tab", and per-view settings a plugin makes on it (indicator and marker styles, the
// modification event mask) are applied to every tab, including tabs opened later.
#include "app.h"
#include "windows.h"
#include "PluginInterface.h"
#include "menuCmdID.h"
#include "Docking.h"
#include "npp_linux.h"
#include <gmodule.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <dlfcn.h>
#include <algorithm>
#include <cstring>
#include <set>

static_assert(sizeof(wchar_t) == 4, "TCHAR is assumed to be UCS-4 wchar_t");

struct Plugin {
	std::string name, file;
	GModule* mod = nullptr;
	PFUNCGETNAME getName = nullptr;
	PFUNCSETINFO setInfo = nullptr;
	PFUNCGETFUNCSARRAY getFuncs = nullptr;
	PBENOTIFIED beNotified = nullptr;
	PMESSAGEPROC messageProc = nullptr;
	FuncItem* items = nullptr;
	GtkWidget* sub = nullptr;                       // the plugin's menu under Plugins
	std::map<std::string, GtkWidget*> submenus;     // NPPM_LINUX_MENUITEM submenus by name
	std::set<int> moved;                            // commands whose flat entry was moved
	int nItems = 0;
};

static std::vector<Plugin*> g_plugins;
static void send_nppn(unsigned code, uptr_t id);
static LRESULT linux_menu_item(int cmdID, const wchar_t* spec);
static char g_mainView, g_secondView;          // stand-in Scintilla handles
static std::map<int, std::pair<Plugin*, int>> g_cmds;   // cmdID -> plugin, item index
static std::map<int, GtkWidget*> g_cmdWidgets;         // cmdID -> menu item
static std::map<int, std::string> g_cmdLabels;         // cmdID -> label given by NPPM_LINUX_MENUITEM
static GtkWidget* g_menu = nullptr;
static int g_nextCmd = 22000, g_nextMarker = 1, g_nextIndic = 9;
static bool g_syncing = false;
struct ViewSetting { unsigned msg; uptr_t wp; sptr_t lp; };
static std::vector<ViewSetting> g_viewSettings;
static std::string g_pluginsRoot;

// ---------------------------------------------------------------- string helpers
static std::string w2u(const wchar_t* w, long len = -1)
{
	if (!w) return {};
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), len, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	return r;
}

static std::wstring u2w(const std::string& s)
{
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(s.c_str(), (glong)s.size(), &n);
	std::wstring r(reinterpret_cast<wchar_t*>(u), (size_t)n);
	g_free(u);
	return r;
}

// Copy a string into a plugin's TCHAR buffer of `size` characters. Returns FALSE if it doesn't fit.
// A size of 0 means MAX_PATH: some plugins pass 0 and Notepad++ tolerates it for path messages.
static LRESULT put_str(WPARAM size, LPARAM buf, const std::string& s)
{
	if (size == 0) size = MAX_PATH;
	std::wstring w = u2w(s);
	if (!buf || w.size() + 1 > size) return FALSE;
	wcscpy(reinterpret_cast<wchar_t*>(buf), w.c_str());
	return TRUE;
}

// ---------------------------------------------------------------- handles and buffers
// The stand-in handles are Notepad++'s two views: each means the current tab of that view.
// NPPM_CREATESCINTILLAHANDLE: Scintilla editors for a plugin's own use (never shown; FingerText
// works on snippet text in one). They live until the editor exits, as in Notepad++.
static std::vector<GtkWidget*> g_pluginScis;

static GtkWidget* resolve_sci(HWND h)
{
	for (GtkWidget* s : g_pluginScis)
		if (s == h) return s;
	if (h == &g_mainView || h == &g_secondView) {
		Doc* d = view_current(h == &g_secondView ? 1 : 0);
		return d ? d->sci : nullptr;
	}
	for (Doc* d : all_docs())
		if (d->sci == h) return d->sci;
	return nullptr;
}

// A clone shows the same buffer in both views; `prefView` picks which tab to return then.
static Doc* doc_from_id(uptr_t id, int prefView = -1)
{
	Doc* found = nullptr;
	for (Doc* d : all_docs())
		if ((uptr_t)d->bufId == id) {
			if (prefView < 0 || doc_view(d) == prefView) return d;
			if (!found) found = d;
		}
	return found;
}

static int doc_index(Doc* d)   // position within its view
{
	auto v = view_docs(doc_view(d));
	auto it = std::find(v.begin(), v.end(), d);
	return it == v.end() ? -1 : (int)(it - v.begin());
}

// Notepad++'s LangType enum vs our language table: ours lacks L_USER (15) and L_SEARCHRESULT (47).
static int langtype_of(const std::string& name)
{
	if (is_udl(name)) return L_USER;
	const auto& t = lang_table();
	for (size_t i = 0; i < t.size(); ++i)
		if (name == t[i].name) {
			int lt = (int)i;
			if (lt >= 15) ++lt;
			if (lt >= 47) ++lt;
			return lt;
		}
	return L_TEXT;
}

static const char* langname_of(int lt)
{
	if (lt < 0 || lt == L_USER || lt == L_SEARCHRESULT || lt >= L_EXTERNAL) return nullptr;
	int i = lt;
	if (lt > L_SEARCHRESULT) --i;
	if (lt > L_USER) --i;
	const auto& t = lang_table();
	return i < (int)t.size() ? t[i].name : nullptr;
}

static int uni_mode(Enc e)   // Notepad++ UniMode
{
	switch (e) {
	case Enc::ANSI: return 0;      // uni8Bit
	case Enc::UTF8_BOM: return 1;  // uniUTF8
	case Enc::UTF16BE: return 2;   // uni16BE
	case Enc::UTF16LE: return 3;   // uni16LE
	default: return 4;             // uniCookie (UTF-8 without BOM)
	}
}

static int eol_format(GtkWidget* sci)   // Notepad++: 0 Windows, 1 Mac, 2 Unix
{
	switch (SS(sci, SCI_GETEOLMODE)) {
	case SC_EOL_CRLF: return 0;
	case SC_EOL_CR: return 1;
	default: return 2;
	}
}

static std::string cfg_dir_plugins()
{
	std::string d = app.cfgDir + "/plugins/config";
	g_mkdir_with_parents(d.c_str(), 0700);
	return d;
}

static bool is_view_setting(unsigned m)
{
	switch (m) {
	case SCI_INDICSETSTYLE: case SCI_INDICSETFORE: case SCI_INDICSETALPHA: case SCI_INDICSETOUTLINEALPHA:
	case SCI_INDICSETUNDER: case SCI_INDICSETHOVERSTYLE: case SCI_INDICSETHOVERFORE: case SCI_INDICSETFLAGS:
	case SCI_INDICSETSTROKEWIDTH:
	case SCI_MARKERDEFINE: case SCI_MARKERSETFORE: case SCI_MARKERSETBACK: case SCI_MARKERSETBACKSELECTED:
	case SCI_MARKERSETALPHA: case SCI_MARKERSETFORETRANSLUCENT: case SCI_MARKERSETBACKTRANSLUCENT:
	case SCI_MARKERSETSTROKEWIDTH: case SCI_MARKERSETLAYER:
	case SCI_SETMODEVENTMASK:
		return true;
	default:
		return false;
	}
}

// ---------------------------------------------------------------- docked panels
// Three dock areas around the editor (left, right, bottom), each a notebook that is shown while it
// has a visible panel. A plugin's panel widget (DockedWidgetData.hClient, a GtkWidget*) is a page;
// NPPM_DMMSHOW/HIDE show/hide that widget, so a plugin can follow its own "show"/"hide" signals the
// way a Windows plugin follows WM_SHOWWINDOW (e.g. to update its menu check mark).
enum { DOCK_LEFT, DOCK_RIGHT, DOCK_BOTTOM, DOCK_COUNT };
struct DockArea {
	GtkWidget* nb = nullptr;
	GtkWidget* paned = nullptr;
	int size = 0;          // width (left/right) or height (bottom) in pixels
	bool placed = false;   // paned position set since the area was last shown
};
struct Panel {
	GtkWidget* w = nullptr;
	GtkWidget* label = nullptr;
	std::wstring name;
	const wchar_t* addInfo = nullptr;   // owned by the plugin
	UINT mask = 0;
	int area = DOCK_RIGHT;
	std::string module;
	int dlgID = 0;
};
static DockArea g_dock[DOCK_COUNT];
static std::vector<Panel*> g_panels;
static bool g_docksHidden = false;   // Distraction Free mode
// -nosession without "Plugin Panels" in Preferences > Multi-Instance & Date: panels not restored or saved
static bool panels_follow_session() { return !app.noSession || app.set.nosessPluginPanels; }

static std::string dock_state_file() { return app.cfgDir + "/docking.ini"; }

static Panel* panel_of(HWND h)
{
	for (Panel* p : g_panels)
		if (p->w == h) return p;
	return nullptr;
}

static void place_dock(int a)
{
	DockArea& d = g_dock[a];
	GtkAllocation al;
	gtk_widget_get_allocation(d.paned, &al);
	int total = a == DOCK_BOTTOM ? al.height : al.width;
	if (total <= 1) {   // not laid out yet
		g_idle_add([](gpointer p) -> gboolean { place_dock(GPOINTER_TO_INT(p)); return G_SOURCE_REMOVE; }, GINT_TO_POINTER(a));
		return;
	}
	int size = std::clamp(d.size > 0 ? d.size : (a == DOCK_BOTTOM ? 220 : 300), 120, std::max(120, total - 200));
	gtk_paned_set_position(GTK_PANED(d.paned), a == DOCK_LEFT ? size : total - size);
	d.placed = true;
}

static void update_dock(int a)
{
	DockArea& d = g_dock[a];
	bool any = false;
	for (Panel* p : g_panels)
		if (p->area == a && gtk_widget_get_visible(p->w) && !g_docksHidden) any = true;
	if (any == (bool)gtk_widget_get_visible(d.nb)) return;
	gtk_widget_set_visible(d.nb, any);
	d.placed = false;
	if (any) place_dock(a);
}

static void update_label(Panel* p)
{
	std::string t = w2u(p->name.c_str());
	if ((p->mask & DWS_ADDINFO) && p->addInfo && *p->addInfo) t += " - " + w2u(p->addInfo);
	gtk_label_set_text(GTK_LABEL(p->label), t.c_str());
}

// Wraps the editor area in the dock areas; returns the widget to pack in its place.
GtkWidget* plugins_dock_wrap(GtkWidget* center)
{
	GKeyFile* kf = g_key_file_new();
	g_key_file_load_from_file(kf, dock_state_file().c_str(), G_KEY_FILE_NONE, nullptr);
	const char* keys[DOCK_COUNT] = {"left", "right", "bottom"};
	for (int a = 0; a < DOCK_COUNT; ++a) {
		g_dock[a].size = g_key_file_get_integer(kf, "Docks", keys[a], nullptr);
		g_dock[a].nb = gtk_notebook_new();
		gtk_notebook_set_scrollable(GTK_NOTEBOOK(g_dock[a].nb), TRUE);
		gtk_widget_set_no_show_all(g_dock[a].nb, TRUE);
	}
	g_key_file_free(kf);

	GtkWidget* vp = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
	gtk_paned_pack1(GTK_PANED(vp), center, TRUE, FALSE);
	gtk_paned_pack2(GTK_PANED(vp), g_dock[DOCK_BOTTOM].nb, FALSE, FALSE);
	GtkWidget* right = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
	gtk_paned_pack1(GTK_PANED(right), vp, TRUE, FALSE);
	gtk_paned_pack2(GTK_PANED(right), g_dock[DOCK_RIGHT].nb, FALSE, FALSE);
	GtkWidget* left = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
	gtk_paned_pack1(GTK_PANED(left), g_dock[DOCK_LEFT].nb, FALSE, FALSE);
	gtk_paned_pack2(GTK_PANED(left), right, TRUE, FALSE);
	g_dock[DOCK_BOTTOM].paned = vp;
	g_dock[DOCK_RIGHT].paned = right;
	g_dock[DOCK_LEFT].paned = left;
	for (int a = 0; a < DOCK_COUNT; ++a)
		g_signal_connect(g_dock[a].paned, "notify::position", G_CALLBACK(+[](GObject* o, GParamSpec*, gpointer p) {
			int a = GPOINTER_TO_INT(p);
			DockArea& d = g_dock[a];
			if (!d.placed || !gtk_widget_get_visible(d.nb)) return;
			GtkAllocation al;
			gtk_widget_get_allocation(d.paned, &al);
			int pos = gtk_paned_get_position(GTK_PANED(o));
			d.size = a == DOCK_LEFT ? pos : (a == DOCK_BOTTOM ? al.height : al.width) - pos;
		}), GINT_TO_POINTER(a));
	return left;
}

static LRESULT dock_register(const tTbData* td)
{
	if (!td || !td->hClient || panel_of(td->hClient)) return FALSE;
	auto* p = new Panel;
	p->w = GTK_WIDGET(td->hClient);
	p->name = td->pszName ? td->pszName : L"";
	p->addInfo = td->pszAddInfo;
	p->mask = td->uMask;
	p->dlgID = td->dlgID;
	if (td->pszModuleName) { gchar* b = g_path_get_basename(w2u(td->pszModuleName).c_str()); p->module = b; g_free(b); }
	unsigned cont = (td->uMask >> 28) & 3;
	p->area = (td->uMask & DWS_DF_FLOATING) ? DOCK_RIGHT : cont == CONT_LEFT ? DOCK_LEFT : cont == CONT_RIGHT ? DOCK_RIGHT : DOCK_BOTTOM;

	GtkWidget* tab = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	p->label = gtk_label_new("");
	GtkWidget* close = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_MENU);
	gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
	gtk_widget_set_focus_on_click(close, FALSE);
	gtk_style_context_add_class(gtk_widget_get_style_context(close), "npp-tab-close");
	gtk_widget_set_tooltip_text(close, "Close");
	g_signal_connect(close, "clicked", G_CALLBACK(+[](GtkButton*, gpointer w) { gtk_widget_hide(GTK_WIDGET(w)); }), p->w);
	gtk_box_pack_start(GTK_BOX(tab), p->label, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(tab), close, FALSE, FALSE, 0);
	gtk_widget_show_all(tab);
	update_label(p);

	gtk_widget_show_all(p->w);
	gtk_widget_hide(p->w);   // registered hidden, shown with NPPM_DMMSHOW
	gtk_notebook_append_page(GTK_NOTEBOOK(g_dock[p->area].nb), p->w, tab);
	g_signal_connect(p->w, "show", G_CALLBACK(+[](GtkWidget* w, gpointer) { if (Panel* x = panel_of(w)) update_dock(x->area); }), nullptr);
	g_signal_connect(p->w, "hide", G_CALLBACK(+[](GtkWidget* w, gpointer) { if (Panel* x = panel_of(w)) update_dock(x->area); }), nullptr);
	g_panels.push_back(p);
	return TRUE;
}

static void dock_show(Panel* p, bool show)
{
	if (!show) { gtk_widget_hide(p->w); return; }
	gtk_widget_show(p->w);
	GtkNotebook* nb = GTK_NOTEBOOK(g_dock[p->area].nb);
	gtk_notebook_set_current_page(nb, gtk_notebook_page_num(nb, p->w));
}

// a panel of the editor itself (View > Function List, Document List, Folder as Workspace) in the plugins' dock areas
void host_dock_add(GtkWidget* w, const wchar_t* name, bool left)
{
	tTbData td{};
	td.hClient = w;
	td.pszName = name;
	td.uMask = left ? DWS_DF_CONT_LEFT : DWS_DF_CONT_RIGHT;
	dock_register(&td);
}

void host_dock_show(GtkWidget* w, bool show)
{
	if (Panel* p = panel_of(w)) dock_show(p, show);
}

static void dock_save_state()
{
	GKeyFile* kf = g_key_file_new();
	const char* keys[DOCK_COUNT] = {"left", "right", "bottom"};
	for (int a = 0; a < DOCK_COUNT; ++a)
		if (g_dock[a].size > 0) g_key_file_set_integer(kf, "Docks", keys[a], g_dock[a].size);
	std::string vis;
	if (panels_follow_session()) {
		for (Panel* p : g_panels)
			if (gtk_widget_get_visible(p->w) && !p->module.empty()) vis += (vis.empty() ? "" : ";") + p->module + ":" + std::to_string(p->dlgID);
	} else {   // keep the normal session's panels
		GKeyFile* old = g_key_file_new();
		if (g_key_file_load_from_file(old, dock_state_file().c_str(), G_KEY_FILE_NONE, nullptr)) {
			gchar* v = g_key_file_get_string(old, "Panels", "visible", nullptr);
			if (v) vis = v;
			g_free(v);
		}
		g_key_file_free(old);
	}
	g_key_file_set_string(kf, "Panels", "visible", vis.c_str());
	g_key_file_save_to_file(kf, dock_state_file().c_str(), nullptr);
	g_key_file_free(kf);
}

// Re-open the panels that were visible when the editor was last closed, by running the plugin
// command whose index is the panel's dlgID (as Notepad++ does).
static void dock_restore_panels()
{
	if (!panels_follow_session()) return;
	GKeyFile* kf = g_key_file_new();
	if (g_key_file_load_from_file(kf, dock_state_file().c_str(), G_KEY_FILE_NONE, nullptr)) {
		gchar* vis = g_key_file_get_string(kf, "Panels", "visible", nullptr);
		gchar** parts = g_strsplit(vis ? vis : "", ";", -1);
		for (gchar** s = parts; *s; ++s) {
			const char* colon = strrchr(*s, ':');
			if (!colon) continue;
			std::string module(*s, colon - *s);
			int id = atoi(colon + 1);
			for (Plugin* pl : g_plugins) {
				gchar* b = g_path_get_basename(pl->file.c_str());
				bool match = module == b;
				g_free(b);
				if (match && id >= 0 && id < pl->nItems && pl->items[id]._pFunc) pl->items[id]._pFunc();
			}
		}
		g_strfreev(parts);
		g_free(vis);
	}
	g_key_file_free(kf);
}

// ---------------------------------------------------------------- .ini files (Get/WritePrivateProfileString)
static std::string ini_path(LPCWSTR file)
{
	std::string p = w2u(file);
	std::replace(p.begin(), p.end(), '\\', '/');
	return p;
}

static std::string trim(const std::string& s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static std::vector<std::string> ini_read(const std::string& path)
{
	std::vector<std::string> lines;
	gchar* buf = nullptr;
	if (!g_file_get_contents(path.c_str(), &buf, nullptr, nullptr)) return lines;
	const char* s = buf;
	if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s += 3;
	gchar** parts = g_strsplit(s, "\n", -1);
	for (gchar** l = parts; *l; ++l) {
		std::string line = *l;
		if (!line.empty() && line.back() == '\r') line.pop_back();
		lines.push_back(line);
	}
	if (!lines.empty() && lines.back().empty()) lines.pop_back();
	g_strfreev(parts);
	g_free(buf);
	return lines;
}

static bool is_section(const std::string& line, std::string* name)
{
	std::string t = trim(line);
	if (t.size() < 2 || t[0] != '[' || t.back() != ']') return false;
	if (name) *name = trim(t.substr(1, t.size() - 2));
	return true;
}

static bool split_kv(const std::string& line, std::string& k, std::string& v)
{
	std::string t = trim(line);
	if (t.empty() || t[0] == ';' || t[0] == '#') return false;
	size_t eq = t.find('=');
	if (eq == std::string::npos) return false;
	k = trim(t.substr(0, eq));
	v = trim(t.substr(eq + 1));
	if (v.size() >= 2 && (v[0] == '"' || v[0] == '\'') && v.back() == v[0]) v = v.substr(1, v.size() - 2);
	return true;
}

extern "C" DWORD GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD size, LPCWSTR file)
{
	if (!out || size == 0) return 0;
	auto lines = ini_read(ini_path(file));
	std::string sec = section ? w2u(section) : "", k = key ? w2u(key) : "", cur, val;
	bool found = false, inSec = false;
	std::vector<std::string> names;   // section or key names for the enumeration forms
	for (const auto& l : lines) {
		std::string n, kk, vv;
		if (is_section(l, &n)) {
			inSec = section && g_ascii_strcasecmp(n.c_str(), sec.c_str()) == 0;
			if (!section) names.push_back(n);
			continue;
		}
		if (!inSec || !split_kv(l, kk, vv)) continue;
		if (!key) names.push_back(kk);
		else if (!found && g_ascii_strcasecmp(kk.c_str(), k.c_str()) == 0) { val = vv; found = true; }
	}
	if (!section || !key) {
		// NUL-separated list, double-NUL terminated
		std::wstring w;
		for (const auto& n : names) { w += u2w(n); w += L'\0'; }
		size_t n = std::min<size_t>(w.size(), size >= 2 ? size - 2 : 0);
		wmemcpy(out, w.c_str(), n);
		out[n] = 0;
		if (size >= 2) out[n + 1] = 0;
		return (DWORD)n;
	}
	std::wstring w = found ? u2w(val) : (def ? std::wstring(def) : std::wstring());
	size_t n = std::min<size_t>(w.size(), size - 1);
	wmemcpy(out, w.c_str(), n);
	out[n] = 0;
	return (DWORD)n;
}

extern "C" UINT GetPrivateProfileIntW(LPCWSTR section, LPCWSTR key, int def, LPCWSTR file)
{
	wchar_t buf[64];
	if (GetPrivateProfileStringW(section, key, L"", buf, 64, file) == 0) return (UINT)def;
	return (UINT)wcstol(buf, nullptr, 10);
}

extern "C" BOOL WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file)
{
	if (!section) return FALSE;
	std::string path = ini_path(file), sec = w2u(section);
	auto lines = ini_read(path);
	int secStart = -1, secEnd = (int)lines.size();   // [secStart, secEnd) = section header + body
	for (int i = 0; i < (int)lines.size(); ++i) {
		std::string n;
		if (!is_section(lines[i], &n)) continue;
		if (secStart >= 0) { secEnd = i; break; }
		if (g_ascii_strcasecmp(n.c_str(), sec.c_str()) == 0) secStart = i;
	}
	if (!key) {   // delete the whole section
		if (secStart >= 0) lines.erase(lines.begin() + secStart, lines.begin() + secEnd);
	} else {
		std::string k = w2u(key);
		int at = -1;
		for (int i = secStart + 1; secStart >= 0 && i < secEnd; ++i) {
			std::string kk, vv;
			if (split_kv(lines[i], kk, vv) && g_ascii_strcasecmp(kk.c_str(), k.c_str()) == 0) { at = i; break; }
		}
		if (!value) {
			if (at >= 0) lines.erase(lines.begin() + at);
		} else {
			std::string line = k + "=" + w2u(value);
			if (at >= 0) lines[at] = line;
			else if (secStart >= 0) {
				int ins = secEnd;   // after the section's last non-blank line
				while (ins > secStart + 1 && trim(lines[ins - 1]).empty()) --ins;
				lines.insert(lines.begin() + ins, line);
			} else {
				if (!lines.empty() && !trim(lines.back()).empty()) lines.push_back("");
				lines.push_back("[" + sec + "]");
				lines.push_back(line);
			}
		}
	}
	gchar* dir = g_path_get_dirname(path.c_str());
	g_mkdir_with_parents(dir, 0700);
	g_free(dir);
	std::string out;
	for (const auto& l : lines) out += l + "\n";
	return g_file_set_contents(path.c_str(), out.c_str(), (gssize)out.size(), nullptr);
}

// ---------------------------------------------------------------- NPPM_* messages
static LRESULT npp_message(UINT m, WPARAM w, LPARAM l)
{
	Doc* d = current_doc();
	switch (m) {
	case NPPM_CREATESCINTILLAHANDLE: {
		GtkWidget* s = scintilla_new();
		g_object_ref_sink(s);
		scintilla_send_message(SCINTILLA(s), SCI_SETCODEPAGE, SC_CP_UTF8, 0);
		g_pluginScis.push_back(s);
		return (LRESULT)s;
	}
	case NPPM_DESTROYSCINTILLAHANDLE_DEPRECATED:
		return TRUE;   // kept until exit, as Notepad++ does now
	case NPPM_GETCURRENTSCINTILLA:
		if (l) *reinterpret_cast<int*>(l) = active_view();
		return TRUE;
	case NPPM_GETCURRENTVIEW:
		return active_view();
	case NPPM_GETCURRENTLANGTYPE:
		if (l) *reinterpret_cast<int*>(l) = d ? langtype_of(d->lang) : L_TEXT;
		return TRUE;
	case NPPM_SETCURRENTLANGTYPE:
		if (d) if (const char* n = langname_of((int)l)) { apply_language(d, n); doc_lang_changed(d); }
		return TRUE;
	case NPPM_GETBUFFERLANGTYPE: {
		Doc* b = doc_from_id(w);
		return b ? langtype_of(b->lang) : -1;
	}
	case NPPM_SETBUFFERLANGTYPE: {
		Doc* b = doc_from_id(w);
		const char* n = langname_of((int)l);
		if (!b || !n) return FALSE;
		apply_language(b, n);
		doc_lang_changed(b);
		return TRUE;
	}
	case NPPM_GETLANGUAGENAME: case NPPM_GETLANGUAGEDESC: {
		const char* n = langname_of((int)w);
		const LangInfo* li = n ? lang_info(n) : nullptr;
		std::string s = li ? (m == NPPM_GETLANGUAGENAME ? li->shortName : li->longName) : "";
		std::wstring ws = u2w(s);
		if (l) wcscpy(reinterpret_cast<wchar_t*>(l), ws.c_str());
		return (LRESULT)ws.size();
	}
	case NPPM_GETNBOPENFILES:   // ALL_OPEN_FILES, PRIMARY_VIEW or SECOND_VIEW
		if (l == PRIMARY_VIEW) return (LRESULT)view_docs(0).size();
		if (l == SECOND_VIEW) return (LRESULT)view_docs(1).size();
		return (LRESULT)all_docs().size();
	case NPPM_GETCURRENTDOCINDEX: {   // (0, MAIN_VIEW or SUB_VIEW)
		Doc* c = view_current(l == SUB_VIEW ? 1 : 0);
		return c ? doc_index(c) : -1;
	}
	case NPPM_GETCURRENTBUFFERID:
		return d ? d->bufId : 0;
	case NPPM_GETBUFFERIDFROMPOS: {   // (index, view)
		auto v = view_docs(l == SUB_VIEW ? 1 : 0);
		return w < v.size() ? v[w]->bufId : 0;
	}
	case NPPM_MAKECURRENTBUFFERDIRTY:
		if (d) { d->encDirty = true; update_tab(d); update_title(); }
		return TRUE;
	case NPPM_GETPOSFROMBUFFERID: {   // (bufferID, priorityView) -> view in bits 30-31, index below
		Doc* b = doc_from_id(w, l == SUB_VIEW ? 1 : 0);
		return b ? ((LRESULT)doc_view(b) << 30) | doc_index(b) : -1;
	}
	case NPPM_ACTIVATEDOC: {   // (view, index)
		auto v = view_docs(w == SUB_VIEW ? 1 : 0);
		if ((size_t)l < v.size()) switch_to(v[l]);
		return TRUE;
	}
	case NPPM_SWITCHTOFILE: {
		std::string p = w2u(reinterpret_cast<const wchar_t*>(l));
		for (Doc* x : all_docs())
			if (x->path == p) { switch_to(x); return TRUE; }
		return FALSE;
	}
	case NPPM_GETFULLPATHFROMBUFFERID: {
		Doc* b = doc_from_id(w);
		if (!b) return -1;
		std::wstring ws = u2w(b->path.empty() ? doc_title(b) : b->path);
		if (l) wcscpy(reinterpret_cast<wchar_t*>(l), ws.c_str());
		return (LRESULT)ws.size();
	}
	case NPPM_GETBUFFERENCODING: {
		Doc* b = doc_from_id(w);
		return b ? uni_mode(b->enc) : -1;
	}
	case NPPM_GETBUFFERFORMAT: {
		Doc* b = doc_from_id(w);
		return b ? eol_format(b->sci) : -1;
	}
	case NPPM_SETBUFFERFORMAT: {
		Doc* b = doc_from_id(w);
		if (!b) return FALSE;
		int mode = l == 0 ? SC_EOL_CRLF : l == 1 ? SC_EOL_CR : SC_EOL_LF;
		SS(b->sci, SCI_CONVERTEOLS, mode);
		SS(b->sci, SCI_SETEOLMODE, mode);
		update_status();
		return TRUE;
	}
	case NPPM_RELOADBUFFERID: {
		Doc* b = doc_from_id(w);
		return b ? reload_document(b) : FALSE;
	}
	case NPPM_DOOPEN: case NPPM_RELOADFILE: {
		std::string p = w2u(reinterpret_cast<const wchar_t*>(l));
		if (m == NPPM_RELOADFILE) {
			for (Doc* x : all_docs())
				if (x->path == p) return reload_document(x);
			return FALSE;
		}
		return open_file(p) != nullptr;
	}
	case NPPM_SAVECURRENTFILE:
		return d ? save_doc(d, false) : FALSE;
	case NPPM_SAVECURRENTFILEAS:
		return d ? save_doc(d, true) : FALSE;
	case NPPM_SAVEALLFILES:
		for (Doc* x : all_docs())
			if (doc_modified(x) && !save_doc(x, false)) return FALSE;
		return TRUE;
	case NPPM_MENUCOMMAND:
		return app_menu_command((int)l);

	// paths and names of the current document
	case NPPM_GETFULLCURRENTPATH: case NPPM_GETCURRENTDIRECTORY: case NPPM_GETFILENAME:
	case NPPM_GETNAMEPART: case NPPM_GETEXTPART: case NPPM_GETCURRENTWORD: case NPPM_GETFILENAMEATCURSOR: {
		if (!d) return FALSE;
		std::string full = d->path.empty() ? doc_title(d) : d->path, s;
		gchar* base = g_path_get_basename(full.c_str());
		std::string name = base;
		g_free(base);
		size_t dot = name.rfind('.');
		switch (m) {
		case NPPM_GETFULLCURRENTPATH: s = full; break;
		case NPPM_GETCURRENTDIRECTORY: { gchar* dn = g_path_get_dirname(full.c_str()); s = d->path.empty() ? "" : dn; g_free(dn); break; }
		case NPPM_GETFILENAME: s = name; break;
		case NPPM_GETNAMEPART: s = dot == std::string::npos ? name : name.substr(0, dot); break;
		case NPPM_GETEXTPART: s = dot == std::string::npos ? "" : name.substr(dot); break;
		default: s = get_sel_or_word(d, true); break;
		}
		return put_str(w, l, s);
	}
	case NPPM_GETCURRENTLINE:
		return d ? SS(d->sci, SCI_LINEFROMPOSITION, SS(d->sci, SCI_GETCURRENTPOS)) : 0;
	case NPPM_GETCURRENTCOLUMN:
		return d ? SS(d->sci, SCI_GETCOLUMN, SS(d->sci, SCI_GETCURRENTPOS)) : 0;
	case NPPM_GETNPPDIRECTORY: case NPPM_GETNPPFULLFILEPATH: {
		char exe[4096];
		ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
		std::string p = n > 0 ? std::string(exe, (size_t)n) : "/usr/bin/lexpad";
		if (m == NPPM_GETNPPDIRECTORY) { gchar* dn = g_path_get_dirname(p.c_str()); p = dn; g_free(dn); }
		return put_str(w, l, p);
	}
	case NPPM_GETPLUGINSCONFIGDIR:
		return put_str(w, l, cfg_dir_plugins());
	case NPPM_GETPLUGINHOMEPATH: {
		std::wstring ws = u2w(g_pluginsRoot);
		if (l && w > ws.size()) wcscpy(reinterpret_cast<wchar_t*>(l), ws.c_str());
		return (LRESULT)ws.size();
	}
	case NPPM_GETNPPSETTINGSDIRPATH: {
		std::wstring ws = u2w(app.cfgDir);
		if (l && w > ws.size()) wcscpy(reinterpret_cast<wchar_t*>(l), ws.c_str());
		return (LRESULT)ws.size();
	}
	case NPPM_GETSETTINGSONCLOUDPATH:
		if (l && w) *reinterpret_cast<wchar_t*>(l) = 0;
		return 0;
	case NPPM_GETAPPDATAPLUGINSALLOWED:
		return FALSE;
	case NPPM_GETNPPVERSION:
		return (8 << 16) | 991;   // built from Notepad++ 8.9.9.1
	case NPPM_GETWINDOWSVERSION:
		return 0;
	case NPPM_ISDARKMODEENABLED:
		return theme_is_dark();
	case NPPM_GETEDITORDEFAULTFOREGROUNDCOLOR: case NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR:
		return d ? SS(d->sci, m == NPPM_GETEDITORDEFAULTBACKGROUNDCOLOR ? SCI_STYLEGETBACK : SCI_STYLEGETFORE, STYLE_DEFAULT) : 0;
	case NPPM_SETSTATUSBAR: {
		int field = (int)w;
		if (field >= 0 && field < 6 && app.status[field]) {
			const std::string t = w2u(reinterpret_cast<const wchar_t*>(l));
			gtk_label_set_text(GTK_LABEL(app.status[field]), t.c_str());
			gtk_widget_set_tooltip_text(app.status[field], t.c_str());   // the field may cut long text short
		}
		return TRUE;
	}
	case NPPM_SETMENUITEMCHECK:
		plugins_set_check((int)w, l != 0);
		return TRUE;
	case NPPM_ALLOCATECMDID: case NPPM_ALLOCATEMARKER: case NPPM_ALLOCATEINDICATOR: {
		int n = (int)w;
		int* first = reinterpret_cast<int*>(l);
		if (!first || n <= 0) return FALSE;
		int& next = m == NPPM_ALLOCATECMDID ? g_nextCmd : m == NPPM_ALLOCATEMARKER ? g_nextMarker : g_nextIndic;
		int limit = m == NPPM_ALLOCATECMDID ? 25000 : m == NPPM_ALLOCATEMARKER ? 17 : 21;
		if (next + n > limit) return FALSE;
		*first = next;
		next += n;
		return TRUE;
	}
	case NPPM_GETMENUHANDLE: {   // NPPPLUGINMENU or NPPMAINMENU; menu stand-ins find items by command id
		static char mainMenu;
		return w == NPPPLUGINMENU ? (LRESULT)g_menu : (LRESULT)&mainMenu;
	}
	case NPPM_GETBOOKMARKID:
		return MARK_BOOKMARK;
	case NPPM_ADDSCNMODIFIEDFLAGS:   // plugins already get every modification event
		return TRUE;
	case NPPM_GETCURRENTCMDLINE:
		if (l && w) *reinterpret_cast<wchar_t*>(l) = 0;
		return 0;
	case NPPM_GETNATIVELANGFILENAME:   // no localisation file: English
		if (l && w) *reinterpret_cast<char*>(l) = 0;
		return 0;
	case NPPM_GETLINENUMBERWIDTHMODE:
		return app.set.lineNumDynamic ? LINENUMWIDTH_DYNAMIC : LINENUMWIDTH_CONSTANT;
	case NPPM_SETLINENUMBERWIDTHMODE:
		if (w != LINENUMWIDTH_DYNAMIC && w != LINENUMWIDTH_CONSTANT) return FALSE;
		app.set.lineNumDynamic = w == LINENUMWIDTH_DYNAMIC;
		for (Doc* x : all_docs()) update_number_margin(x, true);
		return TRUE;
	case NPPM_GETDARKMODECOLORS:
		return 0;
	case NPPM_LINUX_MENUITEM:
		return linux_menu_item((int)w, reinterpret_cast<const wchar_t*>(l));
	case NPPM_LINUX_SCINTILLAWIDGET: {
		int v = (int)(intptr_t)w;
		Doc* sd = v == 0 || v == 1 ? view_current(v) : current_doc();
		return sd ? (LRESULT)sd->sci : 0;
	}
	case NPPM_LINUX_GETOPTION:
		return (int)w == NPPL_OPT_AUTOCLOSETAG ? app.set.autoTag : 0;
	case NPPM_LINUX_ENABLEMENUITEM: {
		auto it = g_cmdWidgets.find((int)w);
		if (it == g_cmdWidgets.end()) return FALSE;
		gtk_widget_set_sensitive(it->second, l != 0);
		return TRUE;
	}

	// docked panels
	case NPPM_DMMREGASDCKDLG:
		return dock_register(reinterpret_cast<const tTbData*>(l));
	case NPPM_DMMSHOW: case NPPM_DMMHIDE:
		if (Panel* p = panel_of((HWND)l)) { dock_show(p, m == NPPM_DMMSHOW); return TRUE; }
		return FALSE;
	case NPPM_DMMUPDATEDISPINFO:
		if (Panel* p = panel_of((HWND)l)) { update_label(p); return TRUE; }
		return FALSE;
	case NPPM_DMMVIEWOTHERTAB: {
		std::wstring name = l ? reinterpret_cast<const wchar_t*>(l) : L"";
		for (Panel* p : g_panels)
			if (p->name == name) { dock_show(p, true); return TRUE; }
		return FALSE;
	}
	case NPPM_DMMGETPLUGINHWNDBYNAME: {
		std::wstring name = w ? reinterpret_cast<const wchar_t*>(w) : L"";
		std::string module = l ? w2u(reinterpret_cast<const wchar_t*>(l)) : "";
		for (Panel* p : g_panels)
			if (p->name == name && (module.empty() || g_ascii_strcasecmp(p->module.c_str(), module.c_str()) == 0)) return (LRESULT)p->w;
		return 0;
	}
	case NPPM_HIDETABBAR: case NPPM_ISTABBARHIDDEN: case NPPM_HIDETOOLBAR: case NPPM_ISTOOLBARHIDDEN:
	case NPPM_HIDEMENU: case NPPM_ISMENUHIDDEN: case NPPM_HIDESTATUSBAR: case NPPM_ISSTATUSBARHIDDEN:
	case NPPM_ADDTOOLBARICON_DEPRECATED: case NPPM_ADDTOOLBARICON_FORDARKMODE:
	case NPPM_DARKMODESUBCLASSANDTHEME: case NPPM_SETSMOOTHFONT: case NPPM_SETEDITORBORDEREDGE:
		return FALSE;
	default:
		return 0;
	}
}

// ---------------------------------------------------------------- Win32 stand-ins used by plugins
extern "C" LRESULT SendMessageW(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (!h) return 0;
	if (h == (HWND)app.win) return npp_message(m, w, l);
	// Scintilla's direct-call interface: each tab here is its own Scintilla widget and a view may be
	// empty, so the "direct pointer" is the handle itself and the "direct function" routes each call
	// like SendMessage (to the view's current tab, with view-wide settings applied to every tab).
	if (m == SCI_GETDIRECTFUNCTION)
		return (LRESULT)(SciFnDirect)[](sptr_t ptr, unsigned int msg, uptr_t wp, sptr_t lp) -> sptr_t {
			return SendMessageW((HWND)ptr, msg, wp, lp);
		};
	if (m == SCI_GETDIRECTSTATUSFUNCTION)
		return (LRESULT)(SciFnDirectStatus)[](sptr_t ptr, unsigned int msg, uptr_t wp, sptr_t lp, int* status) -> sptr_t {
			sptr_t r = SendMessageW((HWND)ptr, msg, wp, lp);
			if (status) {
				GtkWidget* s = resolve_sci((HWND)ptr);
				*status = s ? (int)scintilla_send_message(SCINTILLA(s), SCI_GETSTATUS, 0, 0) : 0;
			}
			return r;
		};
	if (m == SCI_GETDIRECTPOINTER) return (LRESULT)h;
	GtkWidget* s = resolve_sci(h);
	if (!s) return 0;
	if (is_view_setting(m)) {
		// apply to every tab and remember it for tabs opened later
		g_viewSettings.erase(std::remove_if(g_viewSettings.begin(), g_viewSettings.end(),
		                                    [&](const ViewSetting& v) { return v.msg == m && (m == SCI_SETMODEVENTMASK || v.wp == w); }),
		                     g_viewSettings.end());
		g_viewSettings.push_back({m, w, l});
		LRESULT r = 0;
		for (Doc* d : all_docs()) {
			LRESULT x = scintilla_send_message(SCINTILLA(d->sci), m, w, l);
			if (d->sci == s) r = x;
		}
		return r;
	}
	return scintilla_send_message(SCINTILLA(s), m, w, l);
}

struct Posted { HWND h; UINT m; WPARAM w; LPARAM l; };

extern "C" BOOL PostMessageW(HWND h, UINT m, WPARAM w, LPARAM l)
{
	g_idle_add([](gpointer p) -> gboolean {
		auto* x = static_cast<Posted*>(p);
		SendMessageW(x->h, x->m, x->w, x->l);
		delete x;
		return G_SOURCE_REMOVE;
	}, new Posted{h, m, w, l});
	return TRUE;
}

extern "C" int MessageBoxA(HWND, LPCSTR text, LPCSTR caption, UINT type)
{
	GtkMessageType mt = GTK_MESSAGE_INFO;
	switch (type & 0xF0) {
	case MB_ICONHAND: mt = GTK_MESSAGE_ERROR; break;
	case MB_ICONQUESTION: mt = GTK_MESSAGE_QUESTION; break;
	case MB_ICONEXCLAMATION: mt = GTK_MESSAGE_WARNING; break;
	}
	GtkButtonsType bt = GTK_BUTTONS_NONE;
	GtkWidget* dlg = gtk_message_dialog_new(app.win ? GTK_WINDOW(app.win) : nullptr, GTK_DIALOG_MODAL, mt, bt, "%s", text ? text : "");
	gtk_window_set_title(GTK_WINDOW(dlg), caption ? caption : "");
	switch (type & 0x0F) {
	case MB_OKCANCEL: gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancel", IDCANCEL, "_OK", IDOK, NULL); break;
	case MB_YESNOCANCEL: gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancel", IDCANCEL, "_No", IDNO, "_Yes", IDYES, NULL); break;
	case MB_YESNO: gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_No", IDNO, "_Yes", IDYES, NULL); break;
	case MB_RETRYCANCEL: gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancel", IDCANCEL, "_Retry", IDRETRY, NULL); break;
	case MB_ABORTRETRYIGNORE: gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Abort", IDABORT, "_Retry", IDRETRY, "_Ignore", IDIGNORE, NULL); break;
	case MB_CANCELTRYCONTINUE: gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancel", IDCANCEL, "_Try Again", IDTRYAGAIN, "C_ontinue", IDCONTINUE, NULL); break;
	default: gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_OK", IDOK, NULL); break;
	}
	int r = gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);
	if (r == GTK_RESPONSE_DELETE_EVENT || r < 0) {
		int b = type & 0x0F;
		r = (b == MB_OK) ? IDOK : (b == MB_YESNO) ? IDNO : IDCANCEL;
	}
	return r;
}

extern "C" int MessageBoxW(HWND h, LPCWSTR text, LPCWSTR caption, UINT type)
{
	return MessageBoxA(h, w2u(text).c_str(), w2u(caption).c_str(), type);
}

extern "C" int MultiByteToWideChar(UINT, DWORD, LPCSTR src, int srcLen, LPWSTR dst, int dstLen)
{
	if (!src) return 0;
	glong n = 0;
	gunichar* u = g_utf8_to_ucs4_fast(src, srcLen < 0 ? -1 : srcLen, &n);
	int need = (int)n + (srcLen < 0 ? 1 : 0);   // a -1 length includes the terminating NUL
	int r = need;
	if (dstLen > 0) {
		if (need > dstLen) r = 0;
		else {
			memcpy(dst, u, sizeof(wchar_t) * (size_t)n);
			if (srcLen < 0) dst[n] = 0;
		}
	}
	g_free(u);
	return r;
}

extern "C" int WideCharToMultiByte(UINT, DWORD, LPCWSTR src, int srcLen, LPSTR dst, int dstLen, LPCSTR, LPBOOL usedDef)
{
	if (usedDef) *usedDef = FALSE;
	if (!src) return 0;
	glong n = 0;
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(src), srcLen < 0 ? -1 : srcLen, nullptr, &n, nullptr);
	if (!s) return 0;
	int need = (int)n + (srcLen < 0 ? 1 : 0);
	int r = need;
	if (dstLen > 0) {
		if (need > dstLen) r = 0;
		else memcpy(dst, s, (size_t)need);   // includes the NUL for -1 lengths
	}
	g_free(s);
	return r;
}

extern "C" DWORD GetModuleFileNameW(HMODULE h, LPWSTR buf, DWORD size)
{
	std::string path;
	Dl_info info{};
	if (h && dladdr(h, &info) && info.dli_fname) path = info.dli_fname;
	else {
		char exe[4096];
		ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
		if (n > 0) path.assign(exe, (size_t)n);
	}
	std::wstring w = u2w(path);
	if (!buf || size == 0) return 0;
	size_t n = std::min<size_t>(w.size(), size - 1);
	wmemcpy(buf, w.c_str(), n);
	buf[n] = 0;
	return (DWORD)n;
}

extern "C" HINSTANCE ShellExecuteW(HWND, LPCWSTR verb, LPCWSTR file, LPCWSTR, LPCWSTR, int)
{
	if (!file || (verb && wcscmp(verb, L"open") != 0)) return (HINSTANCE)(intptr_t)2;   // SE_ERR_FNF
	std::string f = w2u(file);
	gchar* uri = g_uri_parse_scheme(f.c_str()) ? g_strdup(f.c_str()) : g_filename_to_uri(f.c_str(), nullptr, nullptr);
	bool ok = uri && gtk_show_uri_on_window(app.win ? GTK_WINDOW(app.win) : nullptr, uri, GDK_CURRENT_TIME, nullptr);
	g_free(uri);
	return (HINSTANCE)(intptr_t)(ok ? 42 : 2);   // > 32 means success
}

extern "C" DWORD GetFileAttributesW(LPCWSTR path)
{
	if (!path) return INVALID_FILE_ATTRIBUTES;
	std::string p = w2u(path);
	std::replace(p.begin(), p.end(), '\\', '/');
	GStatBuf st;
	if (g_stat(p.c_str(), &st) != 0) return INVALID_FILE_ATTRIBUTES;
	DWORD a = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
	if (access(p.c_str(), W_OK) != 0) a |= FILE_ATTRIBUTE_READONLY;
	return a;
}

extern "C" DWORD GetTempPathW(DWORD size, LPWSTR buf)
{
	std::wstring w = u2w(std::string(g_get_tmp_dir()) + "/");
	if (buf && size > w.size()) wcscpy(buf, w.c_str());
	return (DWORD)w.size();
}

extern "C" HCURSOR LoadCursorW(HINSTANCE, LPCWSTR id)
{
	return (HCURSOR)id;
}

static HCURSOR g_cursor = (HCURSOR)IDC_ARROW;

extern "C" HCURSOR SetCursor(HCURSOR c)
{
	HCURSOR prev = g_cursor;
	g_cursor = c;
	if (app.win && gtk_widget_get_window(app.win)) {
		GdkDisplay* dpy = gtk_widget_get_display(app.win);
		GdkCursor* cur = (c == (HCURSOR)IDC_WAIT) ? gdk_cursor_new_from_name(dpy, "wait") : nullptr;
		gdk_window_set_cursor(gtk_widget_get_window(app.win), cur);
		if (cur) g_object_unref(cur);
		gdk_display_flush(dpy);
	}
	return prev;
}

// ---------------------------------------------------------------- menu
static guint vk_to_gdk(UCHAR vk)
{
	if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return gdk_unicode_to_keyval(g_ascii_tolower(vk));
	if (vk >= 0x70 && vk <= 0x87) return GDK_KEY_F1 + (vk - 0x70);
	switch (vk) {
	case 0x08: return GDK_KEY_BackSpace;
	case 0x09: return GDK_KEY_Tab;
	case 0x0D: return GDK_KEY_Return;
	case 0x1B: return GDK_KEY_Escape;
	case 0x20: return GDK_KEY_space;
	case 0x21: return GDK_KEY_Page_Up;
	case 0x22: return GDK_KEY_Page_Down;
	case 0x23: return GDK_KEY_End;
	case 0x24: return GDK_KEY_Home;
	case 0x25: return GDK_KEY_Left;
	case 0x26: return GDK_KEY_Up;
	case 0x27: return GDK_KEY_Right;
	case 0x28: return GDK_KEY_Down;
	case 0x2D: return GDK_KEY_Insert;
	case 0x2E: return GDK_KEY_Delete;
	case 0xBA: return GDK_KEY_semicolon;
	case 0xBB: return GDK_KEY_equal;
	case 0xBC: return GDK_KEY_comma;
	case 0xBD: return GDK_KEY_minus;
	case 0xBE: return GDK_KEY_period;
	case 0xBF: return GDK_KEY_slash;
	case 0xC0: return GDK_KEY_grave;
	case 0xDB: return GDK_KEY_bracketleft;
	case 0xDC: return GDK_KEY_backslash;
	case 0xDD: return GDK_KEY_bracketright;
	case 0xDE: return GDK_KEY_apostrophe;
	default: return 0;
	}
}

static void run_cmd(int cmdID)
{
	auto it = g_cmds.find(cmdID);
	if (it == g_cmds.end()) return;
	FuncItem& fi = it->second.first->items[it->second.second];
	if (fi._pFunc) fi._pFunc();
}

// Plugin shortcuts without Ctrl or Alt (FingerText's Tab): on Windows they act only while the
// editor has the focus (dialogs and docked panels handle their own keys first), so they are not
// window accelerators here; the main window runs them when a document has the focus.
struct PlainKey { guint key; int mods; int cmdID; };
static std::vector<PlainKey> g_plainKeys;

bool plugins_plain_shortcut(GdkEventKey* e)
{
	if (g_plainKeys.empty() || !app.win) return false;
	GtkWidget* f = gtk_window_get_focus(GTK_WINDOW(app.win));
	if (!f || !doc_of(f)) return false;
	int mods = e->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SHIFT_MASK);
	guint kv = gdk_keyval_to_lower(e->keyval);
	if (kv == GDK_KEY_ISO_Left_Tab) kv = GDK_KEY_Tab;
	for (const PlainKey& k : g_plainKeys)
		if (k.key == kv && k.mods == mods) {
			run_cmd(k.cmdID);
			return true;
		}
	return false;
}

static void on_item(GtkMenuItem* mi, gpointer p)
{
	if (g_syncing) return;
	if (GTK_IS_CHECK_MENU_ITEM(mi)) {
		// Notepad++ doesn't toggle plugin check marks itself; the plugin sets them with NPPM_SETMENUITEMCHECK
		g_syncing = true;
		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mi), !gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(mi)));
		g_syncing = false;
	}
	run_cmd(GPOINTER_TO_INT(p));
}

// Windows menu label ('&' marks the mnemonic, "&&" is a literal '&') -> GTK mnemonic label ('_')
static std::string gtk_mnemonic(const std::string& label)
{
	std::string gl;
	for (size_t i = 0; i < label.size(); ++i) {
		if (label[i] == '&') { if (i + 1 < label.size() && label[i + 1] == '&') { gl += '&'; ++i; } else gl += '_'; }
		else if (label[i] == '_') gl += "__";
		else gl += label[i];
	}
	return gl;
}

static GtkWidget* make_item(FuncItem& fi, bool check, const std::string& labelOverride = {}, bool withAccel = true)
{
	// "Name\tCtrl+Alt+Y": Windows menus show the text after the tab as the shortcut; GTK shows
	// the real accelerator itself, so drop it
	std::string label = labelOverride.empty() ? w2u(fi._itemName) : labelOverride;
	label = label.substr(0, label.find('\t'));
	std::string gl = gtk_mnemonic(label);
	GtkWidget* it = check ? gtk_check_menu_item_new_with_mnemonic(gl.c_str()) : gtk_menu_item_new_with_mnemonic(gl.c_str());
	if (check) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), TRUE);
	g_signal_connect(it, "activate", G_CALLBACK(on_item), GINT_TO_POINTER(fi._cmdID));
	if (withAccel && fi._pShKey && fi._pShKey->_key) {
		guint key = vk_to_gdk(fi._pShKey->_key);
		int mods = (fi._pShKey->_isCtrl ? GDK_CONTROL_MASK : 0) | (fi._pShKey->_isAlt ? GDK_MOD1_MASK : 0) | (fi._pShKey->_isShift ? GDK_SHIFT_MASK : 0);
		if (key && !(mods & (GDK_CONTROL_MASK | GDK_MOD1_MASK))) {
			// shown in the menu, run by plugins_plain_shortcut()
			g_plainKeys.push_back({key, mods, fi._cmdID});
			if (GtkWidget* l = gtk_bin_get_child(GTK_BIN(it)))
				if (GTK_IS_ACCEL_LABEL(l)) gtk_accel_label_set_accel(GTK_ACCEL_LABEL(l), key, (GdkModifierType)mods);
		} else if (key && gtk_accelerator_valid(key, (GdkModifierType)mods))
			gtk_widget_add_accelerator(it, "activate", app.accel, key, (GdkModifierType)mods, GTK_ACCEL_VISIBLE);
	}
	return it;
}

void plugins_set_check(int cmdID, bool on)
{
	auto it = g_cmdWidgets.find(cmdID);
	if (it == g_cmdWidgets.end()) return;
	GtkWidget* w = it->second;
	if (!GTK_IS_CHECK_MENU_ITEM(w)) {
		if (!on) return;
		// turn the plain item into a check item at the same position
		auto c = g_cmds.find(cmdID);
		if (c == g_cmds.end()) return;
		GtkWidget* parent = gtk_widget_get_parent(w);
		GList* kids = gtk_container_get_children(GTK_CONTAINER(parent));
		int pos = g_list_index(kids, w);
		g_list_free(kids);
		auto lbl = g_cmdLabels.find(cmdID);   // keep a label set by NPPM_LINUX_MENUITEM
		GtkWidget* nw = make_item(c->second.first->items[c->second.second], true, lbl != g_cmdLabels.end() ? lbl->second : std::string());
		gtk_widget_set_sensitive(nw, gtk_widget_get_sensitive(w));
		gtk_widget_destroy(w);
		gtk_menu_shell_insert(GTK_MENU_SHELL(parent), nw, pos);
		gtk_widget_show(nw);
		g_cmdWidgets[cmdID] = nw;
		return;
	}
	g_syncing = true;
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(w), on);
	g_syncing = false;
}

// ---------------------------------------------------------------- Win32 menu stand-ins (by command id)
static GtkWidget* menu_widget(UINT id)
{
	auto it = g_cmdWidgets.find((int)id);
	if (it != g_cmdWidgets.end()) return it->second;
	return editor_menu_item((int)id);   // the editor's own items by Notepad++ IDM_* id
}

// Notepad++ greys out Save while the current document is unmodified; plugins test that
static bool save_disabled(UINT id)
{
	if (id != IDM_FILE_SAVE) return false;
	Doc* d = current_doc();
	return !d || !doc_modified(d);
}

static void set_checked(UINT id, GtkWidget* w, bool on)
{
	if (g_cmds.count((int)id)) plugins_set_check((int)id, on);
	else if (GTK_IS_CHECK_MENU_ITEM(w)) editor_set_check_quietly(w, on);
}

extern "C" BOOL EnableMenuItem(HMENU, UINT id, UINT flags)
{
	if (flags & MF_BYPOSITION) return -1;
	GtkWidget* w = menu_widget(id);
	if (!w) return -1;
	BOOL prev = gtk_widget_get_sensitive(w) ? MF_ENABLED : MF_GRAYED;
	gtk_widget_set_sensitive(w, !(flags & (MF_GRAYED | MF_DISABLED)));
	return prev;
}

extern "C" DWORD CheckMenuItem(HMENU, UINT id, UINT flags)
{
	if (flags & MF_BYPOSITION) return (DWORD)-1;
	GtkWidget* w = menu_widget(id);
	if (!w) return (DWORD)-1;
	DWORD prev = (GTK_IS_CHECK_MENU_ITEM(w) && gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(w))) ? MF_CHECKED : MF_UNCHECKED;
	set_checked(id, w, (flags & MF_CHECKED) != 0);
	return prev;
}

extern "C" UINT GetMenuState(HMENU, UINT id, UINT flags)
{
	if (flags & MF_BYPOSITION) return (UINT)-1;
	GtkWidget* w = menu_widget(id);
	if (!w) return (UINT)-1;
	UINT s = 0;
	if (GTK_IS_CHECK_MENU_ITEM(w) && gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(w))) s |= MF_CHECKED;
	if (!gtk_widget_get_sensitive(w) || save_disabled(id)) s |= MF_GRAYED | MF_DISABLED;
	return s;
}

extern "C" BOOL GetMenuItemInfoW(HMENU, UINT id, BOOL byPos, LPMENUITEMINFOW mi)
{
	GtkWidget* w = byPos ? nullptr : menu_widget(id);
	if (!w || !mi) return FALSE;
	if (mi->fMask & MIIM_STATE) {
		mi->fState = 0;
		if (GTK_IS_CHECK_MENU_ITEM(w) && gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(w))) mi->fState |= MFS_CHECKED;
		if (!gtk_widget_get_sensitive(w) || save_disabled(id)) mi->fState |= MFS_DISABLED;
	}
	if (mi->fMask & MIIM_ID) mi->wID = id;
	if (mi->fMask & MIIM_STRING) {
		// GTK mnemonic '_' back to Windows '&'
		const char* l = gtk_menu_item_get_label(GTK_MENU_ITEM(w));
		std::string s;
		for (const char* p = l ? l : ""; *p; ++p) {
			if (*p == '_') { if (p[1] == '_') { s += '_'; ++p; } else s += '&'; }
			else s += *p;
		}
		std::wstring ws = u2w(s);
		if (!mi->dwTypeData) mi->cch = (UINT)ws.size();
		else if (mi->cch > 0) {
			size_t n = std::min<size_t>(ws.size(), mi->cch - 1);
			wmemcpy(mi->dwTypeData, ws.c_str(), n);
			mi->dwTypeData[n] = 0;
			mi->cch = (UINT)n;
		}
	}
	return TRUE;
}

extern "C" BOOL SetMenuItemInfoW(HMENU, UINT id, BOOL byPos, const MENUITEMINFOW* mi)
{
	GtkWidget* w = byPos ? nullptr : menu_widget(id);
	if (!w || !mi) return FALSE;
	if ((mi->fMask & MIIM_STRING) && mi->dwTypeData) {
		std::string label = w2u(mi->dwTypeData);
		gtk_menu_item_set_label(GTK_MENU_ITEM(w), gtk_mnemonic(label.substr(0, label.find('\t'))).c_str());
		gtk_menu_item_set_use_underline(GTK_MENU_ITEM(w), TRUE);
	}
	if (mi->fMask & MIIM_STATE) {
		gtk_widget_set_sensitive(w, !(mi->fState & MFS_DISABLED));
		if (GTK_IS_CHECK_MENU_ITEM(w) || (mi->fState & MFS_CHECKED)) set_checked(id, w, (mi->fState & MFS_CHECKED) != 0);
	}
	return TRUE;
}

// ---------------------------------------------------------------- Win32 window stand-ins
// Only the Notepad++ window and the Scintilla views/tabs exist.
static GtkWidget* real_widget(HWND h)
{
	if (!h) return nullptr;
	if (h == (HWND)app.win) return app.win;
	return resolve_sci(h);
}

extern "C" BOOL IsWindowVisible(HWND h)
{
	GtkWidget* w = real_widget(h);
	return w && gtk_widget_is_visible(w);
}

extern "C" HWND SetFocus(HWND h)
{
	GtkWidget* w = real_widget(h);
	if (!w) return nullptr;
	if (Doc* d = doc_of(w)) switch_to(d);   // focusing a view makes it the active one
	else gtk_widget_grab_focus(w);
	return h;
}

extern "C" BOOL GetClientRect(HWND h, LPRECT r)
{
	GtkWidget* w = real_widget(h);
	if (!w || !r) return FALSE;
	GtkAllocation a;
	gtk_widget_get_allocation(w, &a);
	*r = {0, 0, a.width, a.height};
	return TRUE;
}

extern "C" BOOL GetWindowRect(HWND h, LPRECT r)
{
	GtkWidget* w = real_widget(h);
	if (!w || !r) return FALSE;
	GtkAllocation a;
	gtk_widget_get_allocation(w, &a);
	int x = 0, y = 0, ox = 0, oy = 0;
	GtkWidget* top = gtk_widget_get_toplevel(w);
	if (w != top) gtk_widget_translate_coordinates(w, top, 0, 0, &x, &y);
	if (GdkWindow* gw = gtk_widget_get_window(top)) gdk_window_get_origin(gw, &ox, &oy);
	*r = {ox + x, oy + y, ox + x + a.width, oy + y + a.height};
	return TRUE;
}

// NPPM_LINUX_MENUITEM: see sdk/include/npp_linux.h
static Plugin* g_lastMenuPlugin = nullptr;

static LRESULT linux_menu_item(int cmdID, const wchar_t* specW)
{
	std::string spec = specW ? w2u(specW) : "";
	Plugin* p = nullptr;
	if (cmdID) {
		auto c = g_cmds.find(cmdID);
		if (c == g_cmds.end()) return FALSE;
		p = c->second.first;
	} else {
		p = g_lastMenuPlugin;
	}
	if (!p || !p->sub) return FALSE;
	g_lastMenuPlugin = p;

	auto w = g_cmdWidgets.find(cmdID);
	bool flat = cmdID && w != g_cmdWidgets.end() && !p->moved.count(cmdID);
	if (spec.empty()) {   // remove the flat entry
		if (!flat) return FALSE;
		gtk_widget_destroy(w->second);
		g_cmdWidgets.erase(w);
		p->moved.insert(cmdID);
		return TRUE;
	}
	size_t bar = spec.find('|');
	if (bar == std::string::npos) return FALSE;
	std::string subName = spec.substr(0, bar), label = spec.substr(bar + 1);

	GtkWidget*& subMenu = p->submenus[subName];
	if (!subMenu) {
		subMenu = gtk_menu_new();
		GtkWidget* item = gtk_menu_item_new_with_mnemonic(gtk_mnemonic(subName).c_str());
		gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), subMenu);
		int pos = -1;
		if (flat) {   // take the place of the entry being moved
			GList* kids = gtk_container_get_children(GTK_CONTAINER(p->sub));
			pos = g_list_index(kids, w->second);
			g_list_free(kids);
		}
		gtk_menu_shell_insert(GTK_MENU_SHELL(p->sub), item, pos);
		gtk_widget_show_all(item);
	}
	if (label == "-") {
		GtkWidget* s = gtk_separator_menu_item_new();
		gtk_menu_shell_append(GTK_MENU_SHELL(subMenu), s);
		gtk_widget_show(s);
		return TRUE;
	}
	if (!cmdID) return FALSE;
	FuncItem& fi = p->items[g_cmds[cmdID].second];
	// a further entry for an already placed command gets no second accelerator
	// a moved check item stays a check item, with its current state
	const bool wasCheck = flat && GTK_IS_CHECK_MENU_ITEM(w->second);
	const bool active = wasCheck && gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(w->second));
	GtkWidget* it = make_item(fi, wasCheck, label, flat);
	if (wasCheck) {
		g_syncing = true;
		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), active);
		g_syncing = false;
	}
	gtk_menu_shell_append(GTK_MENU_SHELL(subMenu), it);
	gtk_widget_show(it);
	if (flat) {
		g_cmdLabels[cmdID] = label;
		gtk_widget_destroy(w->second);
		g_cmdWidgets[cmdID] = it;
		p->moved.insert(cmdID);
	}
	return TRUE;
}

static void show_plugin_list()
{
	std::string s;
	for (Plugin* p : g_plugins) s += p->name + "\n    " + p->file + "\n";
	if (s.empty()) s = "No plugins are installed.\n";
	s += "\nPlugins are loaded from:\n";
	for (const auto& d : plugins_search_path()) s += "    " + d + "\n";
	message_box(s);
}

// ---------------------------------------------------------------- loading
std::vector<std::string> plugins_search_path()
{
	std::vector<std::string> v;
	if (const char* env = g_getenv("NPP_PLUGINS")) v.push_back(env);
	v.push_back(app_home() + "/plugins");   // user plugins beside plugins/config (no config.so there)
	v.push_back(std::string(g_get_user_data_dir()) + "/" APP_PKG "/plugins");
	char exe[4096];
	ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n > 0) {
		exe[n] = 0;
		gchar* dir = g_path_get_dirname(exe);
		v.push_back(std::string(dir) + "/plugins");                    // running from the build tree
		v.push_back(std::string(dir) + "/../lib/" APP_PKG "/plugins");  // installed
		g_free(dir);
	}
	v.push_back("/usr/lib/" APP_PKG "/plugins");
	// dedupe, keep existing dirs
	std::vector<std::string> out;
	for (auto& d : v) {
		gchar* c = g_canonicalize_filename(d.c_str(), nullptr);
		std::string cd = c;
		g_free(c);
		if (g_file_test(cd.c_str(), G_FILE_TEST_IS_DIR) && std::find(out.begin(), out.end(), cd) == out.end()) out.push_back(cd);
	}
	return out;
}

static Plugin* load_one(const std::string& file)
{
	GModule* mod = g_module_open(file.c_str(), (GModuleFlags)(G_MODULE_BIND_LOCAL | G_MODULE_BIND_LAZY));
	if (!mod) { g_printerr("plugin %s: %s\n", file.c_str(), g_module_error()); return nullptr; }
	auto* p = new Plugin;
	p->file = file;
	p->mod = mod;
	bool ok = g_module_symbol(mod, "setInfo", (gpointer*)&p->setInfo) && g_module_symbol(mod, "getName", (gpointer*)&p->getName) &&
	          g_module_symbol(mod, "getFuncsArray", (gpointer*)&p->getFuncs) && g_module_symbol(mod, "beNotified", (gpointer*)&p->beNotified) &&
	          g_module_symbol(mod, "messageProc", (gpointer*)&p->messageProc);
	if (!ok) {
		g_printerr("plugin %s: not a compatible plugin (missing exports)\n", file.c_str());
		g_module_close(mod);
		delete p;
		return nullptr;
	}
	g_module_make_resident(mod);
	return p;
}

void plugins_load(GtkWidget* menu)
{
	g_menu = menu;
	std::set<std::string> seen;
	for (const auto& dir : plugins_search_path()) {
		if (g_pluginsRoot.empty()) g_pluginsRoot = dir;
		GDir* gd = g_dir_open(dir.c_str(), 0, nullptr);
		if (!gd) continue;
		std::vector<std::string> names;
		while (const char* n = g_dir_read_name(gd)) names.push_back(n);
		g_dir_close(gd);
		std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return g_ascii_strcasecmp(a.c_str(), b.c_str()) < 0; });
		for (const auto& n : names) {
			std::string so = dir + "/" + n + "/" + n + ".so";
			if (seen.count(n) || !g_file_test(so.c_str(), G_FILE_TEST_EXISTS)) continue;
			seen.insert(n);   // a user copy overrides the system one
			if (Plugin* p = load_one(so)) g_plugins.push_back(p);
		}
	}

	NppData nd{};
	nd._nppHandle = (HWND)app.win;
	nd._scintillaMainHandle = &g_mainView;
	nd._scintillaSecondHandle = &g_secondView;
	for (Plugin* p : g_plugins) {
		p->setInfo(nd);
		p->name = w2u(p->getName());
		if (p->name.empty()) p->name = p->file;
		p->items = p->getFuncs(&p->nItems);
		GtkWidget* sub = gtk_menu_new();
		p->sub = sub;
		GtkWidget* top = gtk_menu_item_new_with_mnemonic(gtk_mnemonic(p->name).c_str());
		gtk_menu_item_set_submenu(GTK_MENU_ITEM(top), sub);
		gtk_menu_shell_append(GTK_MENU_SHELL(menu), top);
		for (int i = 0; i < p->nItems; ++i) {
			FuncItem& fi = p->items[i];
			fi._cmdID = g_nextCmd++;
			g_cmds[fi._cmdID] = {p, i};
			if (!fi._pFunc || !fi._itemName[0]) {
				GtkWidget* s = gtk_separator_menu_item_new();
				g_cmdWidgets[fi._cmdID] = s;   // so NPPM_LINUX_MENUITEM can remove it
				gtk_menu_shell_append(GTK_MENU_SHELL(sub), s);
				continue;
			}
			GtkWidget* it = make_item(fi, fi._init2Check);
			g_cmdWidgets[fi._cmdID] = it;
			gtk_menu_shell_append(GTK_MENU_SHELL(sub), it);
		}
	}
	if (g_getenv("NPP_DEBUG"))
		for (Plugin* p : g_plugins) {
			g_printerr("plugin: %s (%s)\n", p->name.c_str(), p->file.c_str());
			for (int i = 0; i < p->nItems; ++i)
				if (p->items[i]._pFunc) g_printerr("  [%d] %s\n", p->items[i]._cmdID, w2u(p->items[i]._itemName).c_str());
		}
	if (!g_plugins.empty()) gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
	GtkWidget* list = gtk_menu_item_new_with_mnemonic("_Installed Plugins...");
	g_signal_connect(list, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) { show_plugin_list(); }), nullptr);
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), list);
	GtkWidget* cfg = gtk_menu_item_new_with_mnemonic("Open Plugins _Config Folder");
	g_signal_connect(cfg, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
		gchar* uri = g_filename_to_uri(cfg_dir_plugins().c_str(), nullptr, nullptr);
		if (uri) gtk_show_uri_on_window(GTK_WINDOW(app.win), uri, GDK_CURRENT_TIME, nullptr);
		g_free(uri);
	}), nullptr);
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), cfg);
	gtk_widget_show_all(menu);
	if (!g_plugins.empty()) send_nppn(NPPN_TBMODIFICATION, 0);
}

bool plugins_active() { return !g_plugins.empty(); }

// Run a plugin menu command given as "Plugin name/Item label" (labels without '&'), e.g. for testing:
// NPP_RUN_PLUGIN_CMD="Indent By Fold/Reindent File" lexpad file.cpp
bool plugins_run_by_name(const std::string& spec)
{
	auto strip = [](std::string s) {
		s = s.substr(0, s.find('\t'));
		s.erase(std::remove(s.begin(), s.end(), '&'), s.end());
		return s;
	};
	size_t slash = spec.find('/');
	if (slash == std::string::npos) return false;
	std::string pn = spec.substr(0, slash), item = spec.substr(slash + 1);
	for (Plugin* p : g_plugins) {
		if (strip(p->name) != pn) continue;
		for (int i = 0; i < p->nItems; ++i)
			if (p->items[i]._pFunc && strip(w2u(p->items[i]._itemName)) == item) {
				p->items[i]._pFunc();
				return true;
			}
	}
	g_printerr("NPP_RUN_PLUGIN_CMD: no such command: %s\n", spec.c_str());
	return false;
}

static void send_nppn(unsigned code, uptr_t id)
{
	SCNotification n{};
	n.nmhdr.hwndFrom = (HWND)app.win;
	n.nmhdr.idFrom = id;
	n.nmhdr.code = code;
	for (Plugin* p : g_plugins) p->beNotified(&n);
}

void plugins_docks_hidden(bool hidden)
{
	g_docksHidden = hidden;
	for (int a = 0; a < DOCK_COUNT; ++a)
		if (g_dock[a].nb) update_dock(a);
}

void plugins_prefs_changed()
{
	send_nppn(NPPN_LINUX_PREFSCHANGED, 0);
}

void plugins_notify(PEv ev, Doc* d)
{
	// the editor's Function List follows the same events
	if (ev == PEv::BufferActivated || ev == PEv::FileSaved || ev == PEv::LangChanged) funclist_update(d);
	if (g_plugins.empty()) return;
	uptr_t id = d ? (uptr_t)d->bufId : 0;
	switch (ev) {
	case PEv::Ready:
		dock_restore_panels();   // Notepad++ re-opens docked panels before NPPN_READY
		send_nppn(NPPN_READY, 0);
		break;
	case PEv::BufferActivated: send_nppn(NPPN_BUFFERACTIVATED, id); break;
	case PEv::FileBeforeOpen: send_nppn(NPPN_FILEBEFOREOPEN, id); break;
	case PEv::FileOpened: send_nppn(NPPN_FILEOPENED, id); break;
	case PEv::FileBeforeSave: send_nppn(NPPN_FILEBEFORESAVE, id); break;
	case PEv::FileSaved: send_nppn(NPPN_FILESAVED, id); break;
	case PEv::FileBeforeClose: send_nppn(NPPN_FILEBEFORECLOSE, id); break;
	case PEv::FileClosed: send_nppn(NPPN_FILECLOSED, id); break;
	case PEv::FileBeforeRename: send_nppn(NPPN_FILEBEFORERENAME, id); break;
	case PEv::FileRenamed: send_nppn(NPPN_FILERENAMED, id); break;
	case PEv::FileRenameCancel: send_nppn(NPPN_FILERENAMECANCEL, id); break;
	case PEv::LangChanged: send_nppn(NPPN_LANGCHANGED, id); break;
	case PEv::StylesUpdated: send_nppn(NPPN_WORDSTYLESUPDATED, 0); send_nppn(NPPN_DARKMODECHANGED, 0); break;
	case PEv::BeforeShutdown: send_nppn(NPPN_BEFORESHUTDOWN, 0); break;
	case PEv::CancelShutdown: send_nppn(NPPN_CANCELSHUTDOWN, 0); break;
	case PEv::Shutdown:
		dock_save_state();
		send_nppn(NPPN_SHUTDOWN, 0);
		break;
	}
}

void plugins_sci_notify(Doc* d, SCNotification* sn)
{
	// from the visible tab of either view, labelled with that view's handle (as in Notepad++)
	int v = doc_view(d);
	if (g_plugins.empty() || d != view_current(v)) return;
	SCNotification n = *sn;
	n.nmhdr.hwndFrom = v ? (HWND)&g_secondView : (HWND)&g_mainView;
	n.nmhdr.idFrom = 0;
	for (Plugin* p : g_plugins) p->beNotified(&n);
}

// Re-apply the per-view settings plugins made to a newly created tab
void plugins_setup_doc(Doc* d)
{
	for (const auto& v : g_viewSettings) scintilla_send_message(SCINTILLA(d->sci), v.msg, v.wp, v.lp);
}
