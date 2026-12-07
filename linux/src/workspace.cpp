// Lexpad (GTK3 port built on Notepad++'s Scintilla/Lexilla)
// This program is free software; you can redistribute it and/or modify it under the
// terms of the GNU General Public License as published by the Free Software Foundation;
// either version 3 of the License, or (at your option) any later version.
//
// View > Folder as Workspace: a docked tree of one or more folders (as Notepad++'s FileBrowser).
// Folders are read when they are first expanded and kept up to date with file monitors.
#include "app.h"
#include <algorithm>
#include <set>
#include <cstring>

void workspace_refresh_dir(const std::string& dir);

namespace {

enum { C_ICON, C_NAME, C_PATH, C_TIP, C_DIR, C_LOADED, C_DUMMY, C_SIZE, C_DATE, C_COUNT };

struct {
	GtkWidget* box = nullptr;
	GtkWidget* tree = nullptr;
	GtkTreeStore* store = nullptr;
	GtkTreeViewColumn* sizeCol = nullptr;
	GtkTreeViewColumn* dateCol = nullptr;
	bool visible = false;
	std::vector<std::string> roots;
	std::map<std::string, GFileMonitor*> monitors;   // the loaded folders
	std::set<std::string> pending;                   // folders that changed on disk
	guint pendingTimer = 0;
} g;

std::string base_name(const std::string& p)
{
	gchar* b = g_path_get_basename(p.c_str());
	std::string r = b;
	g_free(b);
	return r;
}

std::string dir_of(const std::string& p)
{
	gchar* b = g_path_get_dirname(p.c_str());
	std::string r = b;
	g_free(b);
	return r;
}

bool under(const std::string& path, const std::string& dir)
{
	return path == dir || (path.size() > dir.size() && path.compare(0, dir.size(), dir) == 0 &&
	                       (dir.back() == '/' || path[dir.size()] == '/'));
}

std::string tip_markup(const std::string& p)
{
	gchar* e = g_markup_escape_text(p.c_str(), -1);
	std::string r = e;
	g_free(e);
	return r;
}

std::string size_text(goffset n)
{
	gchar* s = g_format_size((guint64)n);
	std::string r = s;
	g_free(s);
	return r;
}

void set_dummy(GtkTreeIter* parent, const char* text)
{
	GtkTreeIter d;
	gtk_tree_store_append(g.store, &d, parent);
	gtk_tree_store_set(g.store, &d, C_NAME, text, C_DUMMY, TRUE, C_DIR, FALSE, -1);
}

void watch(const std::string& dir)
{
	if (g.monitors.count(dir)) return;
	GFile* f = g_file_new_for_path(dir.c_str());
	GFileMonitor* m = g_file_monitor_directory(f, G_FILE_MONITOR_WATCH_MOVES, nullptr, nullptr);
	g_object_unref(f);
	if (!m) return;
	g_signal_connect(m, "changed", G_CALLBACK(+[](GFileMonitor*, GFile*, GFile*, GFileMonitorEvent ev, gpointer p) {
		if (ev == G_FILE_MONITOR_EVENT_CHANGED || ev == G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT ||
		    ev == G_FILE_MONITOR_EVENT_PRE_UNMOUNT || ev == G_FILE_MONITOR_EVENT_ATTRIBUTE_CHANGED) return;
		g.pending.insert(static_cast<const char*>(p));
		if (g.pendingTimer) return;
		g.pendingTimer = g_timeout_add(300, [](gpointer) -> gboolean {
			g.pendingTimer = 0;
			std::set<std::string> dirs;
			dirs.swap(g.pending);
			for (const auto& d : dirs) workspace_refresh_dir(d);
			return G_SOURCE_REMOVE;
		}, nullptr);
	}), g_strdup(dir.c_str()));
	g_object_set_data_full(G_OBJECT(m), "dir", g_strdup(dir.c_str()), g_free);
	g.monitors[dir] = m;
}

void unwatch_under(const std::string& dir)
{
	for (auto it = g.monitors.begin(); it != g.monitors.end();) {
		if (under(it->first, dir)) {
			g_file_monitor_cancel(it->second);
			g_object_unref(it->second);
			it = g.monitors.erase(it);
		} else ++it;
	}
}

// reads a folder into the row (its children replace what was there)
void load_children(GtkTreeIter* parent)
{
	gchar* path = nullptr;
	gtk_tree_model_get(GTK_TREE_MODEL(g.store), parent, C_PATH, &path, -1);
	std::string dir = path ? path : "";
	g_free(path);
	GtkTreeIter c;
	while (gtk_tree_model_iter_children(GTK_TREE_MODEL(g.store), &c, parent)) gtk_tree_store_remove(g.store, &c);

	struct Entry { std::string name, key; bool isDir; GIcon* icon; goffset size; std::string date; };
	std::vector<Entry> entries;
	GFile* f = g_file_new_for_path(dir.c_str());
	GError* err = nullptr;
	GFileEnumerator* en = g_file_enumerate_children(f,
		G_FILE_ATTRIBUTE_STANDARD_NAME "," G_FILE_ATTRIBUTE_STANDARD_DISPLAY_NAME "," G_FILE_ATTRIBUTE_STANDARD_TYPE ","
		G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN "," G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP "," G_FILE_ATTRIBUTE_STANDARD_SYMBOLIC_ICON ","
		G_FILE_ATTRIBUTE_STANDARD_SIZE "," G_FILE_ATTRIBUTE_TIME_MODIFIED,
		G_FILE_QUERY_INFO_NONE, nullptr, &err);
	g_object_unref(f);
	if (!en) {
		std::string msg = std::string("(") + (err ? err->message : "cannot read the folder") + ")";
		g_clear_error(&err);
		set_dummy(parent, msg.c_str());
		gtk_tree_store_set(g.store, parent, C_LOADED, TRUE, -1);
		return;
	}
	while (GFileInfo* fi = g_file_enumerator_next_file(en, nullptr, nullptr)) {
		const char* name = g_file_info_get_name(fi);
		bool hidden = g_file_info_get_is_hidden(fi) || g_file_info_get_is_backup(fi) || (name && name[0] == '.');
		if (name && (!hidden || app.set.wsHidden)) {
			Entry e;
			e.name = name;
			const char* dn = g_file_info_get_display_name(fi);
			gchar* k = g_utf8_collate_key_for_filename(dn ? dn : name, -1);
			e.key = k;
			g_free(k);
			e.isDir = g_file_info_get_file_type(fi) == G_FILE_TYPE_DIRECTORY;
			e.icon = g_file_info_get_symbolic_icon(fi);
			if (e.icon) g_object_ref(e.icon);
			e.size = e.isDir ? -1 : g_file_info_get_size(fi);
			if (GDateTime* dt = g_file_info_get_modification_date_time(fi)) {
				GDateTime* local = g_date_time_to_local(dt);
				gchar* s = g_date_time_format(local, "%Y-%m-%d %H:%M");
				e.date = s;
				g_free(s);
				g_date_time_unref(local);
				g_date_time_unref(dt);
			}
			entries.push_back(std::move(e));
		}
		g_object_unref(fi);
	}
	g_object_unref(en);
	// folders first, then files, each by name as a file manager sorts them
	std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
		if (a.isDir != b.isDir) return a.isDir;
		return a.key < b.key;
	});
	for (Entry& e : entries) {
		std::string p = dir == "/" ? "/" + e.name : dir + "/" + e.name;
		GtkTreeIter it;
		gtk_tree_store_append(g.store, &it, parent);
		gtk_tree_store_set(g.store, &it, C_ICON, e.icon, C_NAME, e.name.c_str(), C_PATH, p.c_str(), C_TIP, tip_markup(p).c_str(),
		                   C_DIR, e.isDir, C_LOADED, FALSE, C_DUMMY, FALSE,
		                   C_SIZE, e.isDir ? "" : size_text(e.size).c_str(), C_DATE, e.date.c_str(), -1);
		if (e.icon) g_object_unref(e.icon);
		if (e.isDir) set_dummy(&it, "");   // an expander until the folder is read
	}
	if (entries.empty()) set_dummy(parent, "(empty)");
	gtk_tree_store_set(g.store, parent, C_LOADED, TRUE, -1);
	watch(dir);
}

std::string row_path(GtkTreeIter* it)
{
	gchar* p = nullptr;
	gtk_tree_model_get(GTK_TREE_MODEL(g.store), it, C_PATH, &p, -1);
	std::string r = p ? p : "";
	g_free(p);
	return r;
}

bool row_bool(GtkTreeIter* it, int col)
{
	gboolean b = FALSE;
	gtk_tree_model_get(GTK_TREE_MODEL(g.store), it, col, &b, -1);
	return b;
}

// every loaded row showing the folder `dir`
void find_loaded(GtkTreeIter* parent, const std::string& dir, std::vector<GtkTreeRowReference*>& out)
{
	GtkTreeIter it;
	if (!gtk_tree_model_iter_children(GTK_TREE_MODEL(g.store), &it, parent)) return;
	do {
		if (!row_bool(&it, C_DIR) || !row_bool(&it, C_LOADED)) continue;
		std::string p = row_path(&it);
		if (!under(dir, p)) continue;
		if (p == dir) {
			GtkTreePath* tp = gtk_tree_model_get_path(GTK_TREE_MODEL(g.store), &it);
			out.push_back(gtk_tree_row_reference_new(GTK_TREE_MODEL(g.store), tp));
			gtk_tree_path_free(tp);
		}
		find_loaded(&it, dir, out);
	} while (gtk_tree_model_iter_next(GTK_TREE_MODEL(g.store), &it));
}

// the expanded folders below a row, outermost first
std::vector<std::string> expanded_under(GtkTreeIter* parent)
{
	std::vector<std::string> out;
	std::function<void(GtkTreeIter*)> walk = [&](GtkTreeIter* p) {
		GtkTreeIter it;
		if (!gtk_tree_model_iter_children(GTK_TREE_MODEL(g.store), &it, p)) return;
		do {
			if (!row_bool(&it, C_DIR)) continue;
			GtkTreePath* tp = gtk_tree_model_get_path(GTK_TREE_MODEL(g.store), &it);
			bool ex = gtk_tree_view_row_expanded(GTK_TREE_VIEW(g.tree), tp);
			gtk_tree_path_free(tp);
			if (!ex) continue;
			out.push_back(row_path(&it));
			walk(&it);
		} while (gtk_tree_model_iter_next(GTK_TREE_MODEL(g.store), &it));
	};
	walk(parent);
	return out;
}

bool child_with_path(GtkTreeIter* parent, const std::string& path, GtkTreeIter* out)
{
	GtkTreeIter it;
	if (!gtk_tree_model_iter_children(GTK_TREE_MODEL(g.store), &it, parent)) return false;
	do {
		if (row_path(&it) == path) { *out = it; return true; }
	} while (gtk_tree_model_iter_next(GTK_TREE_MODEL(g.store), &it));
	return false;
}

void expand_iter(GtkTreeIter* it)
{
	GtkTreePath* tp = gtk_tree_model_get_path(GTK_TREE_MODEL(g.store), it);
	gtk_tree_view_expand_row(GTK_TREE_VIEW(g.tree), tp, FALSE);
	gtk_tree_path_free(tp);
}

// re-reads a loaded row's folder and opens again the folders that were open below it
void reload_row(GtkTreeIter* row)
{
	std::string base = row_path(row);
	std::vector<std::string> open = expanded_under(row);
	GtkTreePath* tp = gtk_tree_model_get_path(GTK_TREE_MODEL(g.store), row);
	bool wasOpen = gtk_tree_view_row_expanded(GTK_TREE_VIEW(g.tree), tp);
	GtkTreePath* sel = nullptr;
	std::string selPath;
	GtkTreeIter si;
	GtkTreeModel* m;
	if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(g.tree)), &m, &si)) selPath = row_path(&si);
	unwatch_under(base);
	load_children(row);
	if (wasOpen) gtk_tree_view_expand_row(GTK_TREE_VIEW(g.tree), tp, FALSE);
	gtk_tree_path_free(tp);
	GtkTreeRowReference* ref = nullptr;
	{
		GtkTreePath* p = gtk_tree_model_get_path(GTK_TREE_MODEL(g.store), row);
		ref = gtk_tree_row_reference_new(GTK_TREE_MODEL(g.store), p);
		gtk_tree_path_free(p);
	}
	for (const std::string& dir : open) {
		// walk down from the reloaded row to the folder
		GtkTreePath* rp = gtk_tree_row_reference_get_path(ref);
		if (!rp) break;
		GtkTreeIter cur;
		gtk_tree_model_get_iter(GTK_TREE_MODEL(g.store), &cur, rp);
		gtk_tree_path_free(rp);
		std::string rel = dir.substr(base.size());
		gchar** parts = g_strsplit(rel.c_str(), "/", -1);
		std::string at = base;
		bool ok = true;
		for (gchar** pp = parts; *pp && ok; ++pp) {
			if (!**pp) continue;
			at = at == "/" ? "/" + std::string(*pp) : at + "/" + *pp;
			GtkTreeIter nx;
			if (!child_with_path(&cur, at, &nx)) { ok = false; break; }
			cur = nx;
			if (at != dir && !row_bool(&cur, C_LOADED)) { ok = false; break; }   // a parent was collapsed: not re-opened
		}
		g_strfreev(parts);
		if (ok) expand_iter(&cur);
	}
	gtk_tree_row_reference_free(ref);
	if (!selPath.empty()) {
		std::function<bool(GtkTreeIter*)> find = [&](GtkTreeIter* p) -> bool {
			GtkTreeIter it;
			if (!gtk_tree_model_iter_children(GTK_TREE_MODEL(g.store), &it, p)) return false;
			do {
				std::string rp = row_path(&it);
				if (rp == selPath) {
					sel = gtk_tree_model_get_path(GTK_TREE_MODEL(g.store), &it);
					return true;
				}
				if (row_bool(&it, C_DIR) && row_bool(&it, C_LOADED) && under(selPath, rp) && find(&it)) return true;
			} while (gtk_tree_model_iter_next(GTK_TREE_MODEL(g.store), &it));
			return false;
		};
		find(nullptr);
		if (sel) {
			gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(g.tree)), sel);
			gtk_tree_path_free(sel);
		}
	}
}

void add_root_row(const std::string& dir)
{
	GtkTreeIter it;
	gtk_tree_store_append(g.store, &it, nullptr);
	GIcon* icon = g_themed_icon_new("folder-symbolic");
	gtk_tree_store_set(g.store, &it, C_ICON, icon, C_NAME, base_name(dir).c_str(), C_PATH, dir.c_str(), C_TIP, tip_markup(dir).c_str(),
	                   C_DIR, TRUE, C_LOADED, FALSE, C_DUMMY, FALSE, C_SIZE, "", C_DATE, "", -1);
	g_object_unref(icon);
	set_dummy(&it, "");
	expand_iter(&it);
}

bool selected(GtkTreeIter* it)
{
	GtkTreeModel* m;
	return g.tree && gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(g.tree)), &m, it) && !row_bool(it, C_DUMMY);
}

void remove_root(const std::string& dir)
{
	g.roots.erase(std::remove(g.roots.begin(), g.roots.end(), dir), g.roots.end());
	GtkTreeIter it;
	if (child_with_path(nullptr, dir, &it)) gtk_tree_store_remove(g.store, &it);
	// a folder that is also inside another root keeps its monitor through that root
	unwatch_under(dir);
	for (const auto& r : g.roots)
		if (under(dir, r) || under(r, dir)) {
			GtkTreeIter ri;
			if (child_with_path(nullptr, r, &ri)) reload_row(&ri);
		}
}

void remove_all()
{
	g.roots.clear();
	unwatch_under("/");
	if (g.store) gtk_tree_store_clear(g.store);
}

void apply_columns()
{
	if (g.sizeCol) gtk_tree_view_column_set_visible(g.sizeCol, app.set.wsColumns);
	if (g.dateCol) gtk_tree_view_column_set_visible(g.dateCol, app.set.wsColumns);
	if (g.tree) gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(g.tree), app.set.wsColumns);
}

void reload_all()
{
	if (!g.store) return;
	GtkTreeIter it;
	if (!gtk_tree_model_iter_children(GTK_TREE_MODEL(g.store), &it, nullptr)) return;
	do {
		if (row_bool(&it, C_LOADED)) reload_row(&it);
	} while (gtk_tree_model_iter_next(GTK_TREE_MODEL(g.store), &it));
}

GtkWidget* mitem(GtkWidget* menu, const char* label, std::function<void()> fn)
{
	GtkWidget* it = gtk_menu_item_new_with_mnemonic(label);
	auto* f = new std::function<void()>(std::move(fn));
	g_signal_connect_data(it, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer p) { (*static_cast<std::function<void()>*>(p))(); }),
	                      f, [](gpointer p, GClosure*) { delete static_cast<std::function<void()>*>(p); }, (GConnectFlags)0);
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
	return it;
}

void msep(GtkWidget* menu) { gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new()); }

void open_in_file_manager(const std::string& dir)
{
	gchar* uri = g_filename_to_uri(dir.c_str(), nullptr, nullptr);
	if (uri) g_app_info_launch_default_for_uri(uri, nullptr, nullptr);
	g_free(uri);
}

void open_path(const std::string& p)
{
	if (Doc* d = open_file(p)) {
		switch_to(d);
		gtk_widget_grab_focus(d->sci);
	}
}

void locate_current();

void popup_menu(GdkEvent* ev)
{
	GtkWidget* m = gtk_menu_new();
	GtkTreeIter it;
	if (selected(&it)) {
		std::string p = row_path(&it);
		bool isDir = row_bool(&it, C_DIR);
		bool isRoot = gtk_tree_store_iter_depth(g.store, &it) == 0;
		if (!isDir) {
			mitem(m, "_Open", [p] { open_path(p); });
			msep(m);
		}
		std::string dir = isDir ? p : dir_of(p);
		if (isDir) mitem(m, "_Find in Files...", [p] { find_in_files_in(p); });
		mitem(m, isDir ? "Open in File _Manager" : "Open Containing Folder", [dir] { open_in_file_manager(dir); });
		mitem(m, "Open _Terminal Here", [dir] { open_terminal_in(dir); });
		msep(m);
		mitem(m, "Copy _Path", [p] { copy_text(p); });
		mitem(m, "Copy File _Name", [p] { copy_text(base_name(p)); });
		if (isDir) {
			msep(m);
			mitem(m, "_Refresh", [p] {
				GtkTreeIter r;
				if (selected(&r) && row_path(&r) == p && row_bool(&r, C_LOADED)) reload_row(&r);
			});
		}
		if (isRoot) {
			msep(m);
			mitem(m, "R_emove from Workspace", [p] { remove_root(p); });
		}
		msep(m);
	}
	mitem(m, "_Add Folder to Workspace...", [] { workspace_open_folder_dialog(); });
	GtkWidget* ra = mitem(m, "Remove _All from Workspace", [] { remove_all(); });
	gtk_widget_set_sensitive(ra, !g.roots.empty());
	gtk_widget_show_all(m);
	gtk_menu_popup_at_pointer(GTK_MENU(m), ev);
}

// selects the current document's file in the tree, opening the folders down to it
void locate_current()
{
	Doc* d = current_doc();
	if (!d || d->path.empty() || !g.store) return;
	const std::string& file = d->path;
	for (const std::string& root : g.roots) {
		if (!under(file, root) || file == root) continue;
		GtkTreeIter cur;
		if (!child_with_path(nullptr, root, &cur)) continue;
		std::string rel = file.substr(root.size());
		gchar** parts = g_strsplit(rel.c_str(), "/", -1);
		std::string at = root;
		bool ok = true;
		for (gchar** pp = parts; *pp && ok; ++pp) {
			if (!**pp) continue;
			if (!row_bool(&cur, C_LOADED)) load_children(&cur);
			expand_iter(&cur);
			at = at == "/" ? "/" + std::string(*pp) : at + "/" + *pp;
			GtkTreeIter nx;
			if (!child_with_path(&cur, at, &nx)) ok = false;
			else cur = nx;
		}
		g_strfreev(parts);
		if (!ok) continue;
		GtkTreePath* tp = gtk_tree_model_get_path(GTK_TREE_MODEL(g.store), &cur);
		gtk_tree_view_expand_to_path(GTK_TREE_VIEW(g.tree), tp);
		gtk_tree_view_set_cursor(GTK_TREE_VIEW(g.tree), tp, nullptr, FALSE);
		gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(g.tree), tp, nullptr, TRUE, 0.5f, 0);
		gtk_tree_path_free(tp);
		return;
	}
}

GtkWidget* tool_button(GtkWidget* bar, const char* icon, const char* tip)
{
	GtkWidget* b = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
	gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
	gtk_widget_set_tooltip_text(b, tip);
	gtk_box_pack_start(GTK_BOX(bar), b, FALSE, FALSE, 0);
	return b;
}

void sync_menu_check(bool on)
{
	auto it = app.checks.find("workspace");
	if (it != app.checks.end() && (bool)gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(it->second)) != on) {
		app.syncing = true;
		gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it->second), on);
		app.syncing = false;
	}
}

void create()
{
	if (g.box) return;
	g.box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	GtkWidget* add = tool_button(bar, "list-add-symbolic", "Add Folder to Workspace...");
	GtkWidget* loc = tool_button(bar, "find-location-symbolic", "Locate Current File");
	GtkWidget* col = tool_button(bar, "view-list-symbolic", "Collapse All");
	GtkWidget* opts = gtk_menu_button_new();
	gtk_button_set_relief(GTK_BUTTON(opts), GTK_RELIEF_NONE);
	gtk_button_set_image(GTK_BUTTON(opts), gtk_image_new_from_icon_name("open-menu-symbolic", GTK_ICON_SIZE_BUTTON));
	gtk_widget_set_tooltip_text(opts, "Options");
	GtkWidget* om = gtk_menu_new();
	GtkWidget* hid = gtk_check_menu_item_new_with_mnemonic("Show _Hidden Files");
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(hid), app.set.wsHidden);
	GtkWidget* cols = gtk_check_menu_item_new_with_mnemonic("Show _Size and Date Columns");
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(cols), app.set.wsColumns);
	gtk_menu_shell_append(GTK_MENU_SHELL(om), hid);
	gtk_menu_shell_append(GTK_MENU_SHELL(om), cols);
	gtk_widget_show_all(om);
	gtk_menu_button_set_popup(GTK_MENU_BUTTON(opts), om);
	gtk_box_pack_end(GTK_BOX(bar), opts, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(g.box), bar, FALSE, FALSE, 0);

	g.store = gtk_tree_store_new(C_COUNT, G_TYPE_ICON, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_BOOLEAN, G_TYPE_BOOLEAN,
	                             G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_STRING);
	g.tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(g.store));
	gtk_tree_view_set_enable_search(GTK_TREE_VIEW(g.tree), TRUE);
	gtk_tree_view_set_search_column(GTK_TREE_VIEW(g.tree), C_NAME);
	gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(g.tree), C_TIP);
	GtkTreeViewColumn* c = gtk_tree_view_column_new();
	gtk_tree_view_column_set_title(c, "Name");
	gtk_tree_view_column_set_expand(c, TRUE);
	gtk_tree_view_column_set_resizable(c, TRUE);
	GtkCellRenderer* ri = gtk_cell_renderer_pixbuf_new();
	gtk_tree_view_column_pack_start(c, ri, FALSE);
	gtk_tree_view_column_add_attribute(c, ri, "gicon", C_ICON);
	GtkCellRenderer* rt = gtk_cell_renderer_text_new();
	g_object_set(rt, "ellipsize", PANGO_ELLIPSIZE_END, nullptr);
	gtk_tree_view_column_pack_start(c, rt, TRUE);
	gtk_tree_view_column_add_attribute(c, rt, "text", C_NAME);
	// "(empty)" and read errors in grey italics
	gtk_tree_view_column_set_cell_data_func(c, rt, [](GtkTreeViewColumn*, GtkCellRenderer* r, GtkTreeModel* m, GtkTreeIter* it, gpointer) {
		gboolean dummy = FALSE;
		gtk_tree_model_get(m, it, C_DUMMY, &dummy, -1);
		g_object_set(r, "style", dummy ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL, "foreground", dummy ? "grey" : nullptr, nullptr);
	}, nullptr, nullptr);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g.tree), c);
	GtkCellRenderer* rs = gtk_cell_renderer_text_new();
	g_object_set(rs, "xalign", 1.0, nullptr);
	g.sizeCol = gtk_tree_view_column_new_with_attributes("Size", rs, "text", C_SIZE, nullptr);
	gtk_tree_view_column_set_resizable(g.sizeCol, TRUE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g.tree), g.sizeCol);
	g.dateCol = gtk_tree_view_column_new_with_attributes("Modified", gtk_cell_renderer_text_new(), "text", C_DATE, nullptr);
	gtk_tree_view_column_set_resizable(g.dateCol, TRUE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g.tree), g.dateCol);
	apply_columns();
	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_container_add(GTK_CONTAINER(sw), g.tree);
	gtk_box_pack_start(GTK_BOX(g.box), sw, TRUE, TRUE, 0);

	g_signal_connect(g.tree, "test-expand-row", G_CALLBACK(+[](GtkTreeView*, GtkTreeIter* it, GtkTreePath*, gpointer) -> gboolean {
		if (!row_bool(it, C_LOADED)) load_children(it);
		return FALSE;
	}), nullptr);
	g_signal_connect(g.tree, "row-activated", G_CALLBACK(+[](GtkTreeView* tv, GtkTreePath* tp, GtkTreeViewColumn*, gpointer) {
		GtkTreeIter it;
		if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(g.store), &it, tp) || row_bool(&it, C_DUMMY)) return;
		if (row_bool(&it, C_DIR)) {
			if (gtk_tree_view_row_expanded(tv, tp)) gtk_tree_view_collapse_row(tv, tp);
			else gtk_tree_view_expand_row(tv, tp, FALSE);
		} else {
			open_path(row_path(&it));
		}
	}), nullptr);
	g_signal_connect(g.tree, "button-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, gpointer) -> gboolean {
		if (e->type != GDK_BUTTON_PRESS || e->button != 3) return FALSE;
		GtkTreePath* tp = nullptr;
		GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(w));
		if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), (gint)e->x, (gint)e->y, &tp, nullptr, nullptr, nullptr)) {
			gtk_tree_selection_select_path(sel, tp);
			gtk_tree_path_free(tp);
		} else {
			gtk_tree_selection_unselect_all(sel);
		}
		popup_menu((GdkEvent*)e);
		return TRUE;
	}), nullptr);
	g_signal_connect(g.tree, "popup-menu", G_CALLBACK(+[](GtkWidget*, gpointer) -> gboolean { popup_menu(nullptr); return TRUE; }), nullptr);
	g_signal_connect(add, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { workspace_open_folder_dialog(); }), nullptr);
	g_signal_connect(loc, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { locate_current(); }), nullptr);
	g_signal_connect(col, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { gtk_tree_view_collapse_all(GTK_TREE_VIEW(g.tree)); }), nullptr);
	g_signal_connect(hid, "toggled", G_CALLBACK(+[](GtkCheckMenuItem* i, gpointer) {
		app.set.wsHidden = gtk_check_menu_item_get_active(i);
		reload_all();
	}), nullptr);
	g_signal_connect(cols, "toggled", G_CALLBACK(+[](GtkCheckMenuItem* i, gpointer) {
		app.set.wsColumns = gtk_check_menu_item_get_active(i);
		apply_columns();
	}), nullptr);

	g_object_ref_sink(g.box);
	host_dock_add(g.box, L"Folder as Workspace", true);
	// connected after the dock registered the panel (it shows and hides it once)
	g_signal_connect(g.box, "show", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g.visible = true;
		app.set.workspace = true;
		sync_menu_check(true);
	}), nullptr);
	g_signal_connect(g.box, "hide", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g.visible = false;
		if (app.quitting) return;   // closing the editor keeps the panel open for next time
		app.set.workspace = false;
		sync_menu_check(false);
	}), nullptr);
	for (const auto& r : g.roots) add_root_row(r);
}

std::string normalise(const std::string& dir)
{
	GFile* f = g_file_new_for_commandline_arg(dir.c_str());
	gchar* p = g_file_get_path(f);
	g_object_unref(f);
	std::string r = p ? p : dir;
	g_free(p);
	while (r.size() > 1 && r.back() == '/') r.pop_back();
	return r;
}

}  // namespace

// a folder's contents changed on disk (from its file monitor)
void workspace_refresh_dir(const std::string& dir)
{
	if (!g.store) return;
	std::vector<GtkTreeRowReference*> rows;
	find_loaded(nullptr, dir, rows);
	for (GtkTreeRowReference* r : rows) {
		GtkTreePath* tp = gtk_tree_row_reference_get_path(r);
		GtkTreeIter it;
		if (tp && gtk_tree_model_get_iter(GTK_TREE_MODEL(g.store), &it, tp)) reload_row(&it);
		if (tp) gtk_tree_path_free(tp);
		gtk_tree_row_reference_free(r);
	}
	if (rows.empty()) unwatch_under(dir);
}

void workspace_toggle(bool show)
{
	if (show) create();
	if (!g.box) return;
	if (show != g.visible) host_dock_show(g.box, show);
}

void workspace_add_folder(const std::string& path, bool show)
{
	std::string dir = normalise(path);
	if (!g_file_test(dir.c_str(), G_FILE_TEST_IS_DIR)) return;
	if (std::find(g.roots.begin(), g.roots.end(), dir) == g.roots.end()) {
		g.roots.push_back(dir);
		if (g.store) add_root_row(dir);
	}
	if (show) workspace_toggle(true);
}

void workspace_open_folder_dialog()
{
	GtkWidget* dlg = gtk_file_chooser_dialog_new("Open Folder as Workspace", GTK_WINDOW(app.win), GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
	                                             "_Cancel", GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, nullptr);
	gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dlg), TRUE);
	if (Doc* d = current_doc())
		if (!d->path.empty()) gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), dir_of(d->path).c_str());
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
		GSList* files = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(dlg));
		for (GSList* l = files; l; l = l->next) workspace_add_folder(static_cast<const char*>(l->data));
		g_slist_free_full(files, g_free);
	}
	gtk_widget_destroy(dlg);
}

std::vector<std::string> workspace_roots() { return g.roots; }

void workspace_set_roots(const std::vector<std::string>& roots)
{
	for (const auto& r : roots) workspace_add_folder(r, false);
}
