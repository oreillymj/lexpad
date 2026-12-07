// Lexpad (GTK3 port built on Notepad++'s Scintilla/Lexilla)
// This program is free software; you can redistribute it and/or modify it under the
// terms of the GNU General Public License as published by the Free Software Foundation;
// either version 3 of the License, or (at your option) any later version.
//
// View > Document List: the open documents in a docked list (as Notepad++'s Document List).
// Clicking a row switches to it; the Name and Path headers sort the list.
#include "app.h"
#include <algorithm>

namespace {

enum { C_ICON, C_NAME, C_DIR, C_TIP, C_VIEW, C_DOC, C_COUNT };

struct {
	GtkWidget* box = nullptr;
	GtkWidget* tree = nullptr;
	GtkListStore* store = nullptr;
	GtkTreeViewColumn* nameCol = nullptr;
	GtkTreeViewColumn* dirCol = nullptr;
	GtkTreeViewColumn* viewCol = nullptr;
	bool visible = false;
	bool syncing = false;
	guint idle = 0;
} g;

std::string dir_of(const std::string& p)
{
	gchar* b = g_path_get_dirname(p.c_str());
	std::string r = b;
	g_free(b);
	return r;
}

std::string collate_key(const std::string& s)
{
	gchar* k = g_utf8_collate_key_for_filename(s.c_str(), -1);
	std::string r = k;
	g_free(k);
	return r;
}

bool alive(Doc* d)
{
	std::vector<Doc*> docs = all_docs();
	return std::find(docs.begin(), docs.end(), d) != docs.end();
}

// app.set.docListSort: 0 tab order, 1/2 name A-Z/Z-A, 3/4 path A-Z/Z-A
void show_sort_indicator()
{
	int s = app.set.docListSort;
	gtk_tree_view_column_set_sort_indicator(g.nameCol, s == 1 || s == 2);
	gtk_tree_view_column_set_sort_indicator(g.dirCol, s == 3 || s == 4);
	gtk_tree_view_column_set_sort_order(g.nameCol, s == 2 ? GTK_SORT_DESCENDING : GTK_SORT_ASCENDING);
	gtk_tree_view_column_set_sort_order(g.dirCol, s == 4 ? GTK_SORT_DESCENDING : GTK_SORT_ASCENDING);
}

void fill()
{
	if (!g.store || !g.visible) return;
	std::vector<Doc*> docs = all_docs();
	struct Row { Doc* d; std::string name, dir, nameKey, dirKey; int view, order; };
	std::vector<Row> rows;
	bool split = false;
	int order = 0;
	for (Doc* d : docs) {
		Row r{d, doc_title(d), d->path.empty() ? "" : dir_of(d->path), "", "", doc_view(d), order++};
		r.nameKey = collate_key(r.name);
		r.dirKey = collate_key(r.dir);
		if (r.view == 1) split = true;
		rows.push_back(std::move(r));
	}
	int s = app.set.docListSort;
	if (s) {
		std::stable_sort(rows.begin(), rows.end(), [s](const Row& a, const Row& b) {
			const std::string& ka = s <= 2 ? a.nameKey : a.dirKey;
			const std::string& kb = s <= 2 ? b.nameKey : b.dirKey;
			if (ka != kb) return (s == 1 || s == 3) ? ka < kb : ka > kb;
			const std::string& ta = s <= 2 ? a.dirKey : a.nameKey;
			const std::string& tb = s <= 2 ? b.dirKey : b.nameKey;
			if (ta != tb) return ta < tb;
			return a.order < b.order;
		});
	}
	gtk_tree_view_column_set_visible(g.viewCol, split);
	// the same documents in the same order: only their names and states are updated (keeps the
	// scroll position and any open tooltip)
	GtkTreeModel* m = GTK_TREE_MODEL(g.store);
	bool same = gtk_tree_model_iter_n_children(m, nullptr) == (gint)rows.size();
	GtkTreeIter it;
	if (same && gtk_tree_model_get_iter_first(m, &it)) {
		for (const Row& r : rows) {
			gpointer p = nullptr;
			gtk_tree_model_get(m, &it, C_DOC, &p, -1);
			if (p != r.d) { same = false; break; }
			gtk_tree_model_iter_next(m, &it);
		}
	}
	g.syncing = true;
	if (!same) gtk_list_store_clear(g.store);
	bool have = same && gtk_tree_model_get_iter_first(m, &it);
	Doc* cur = current_doc();
	for (const Row& r : rows) {
		if (!same) gtk_list_store_append(g.store, &it);
		gchar* tip = g_markup_escape_text(r.d->path.empty() ? r.name.c_str() : r.d->path.c_str(), -1);
		gtk_list_store_set(g.store, &it, C_ICON, doc_state_icon(r.d), C_NAME, r.name.c_str(), C_DIR, r.dir.c_str(), C_TIP, tip,
		                   C_VIEW, r.view ? "2" : "1", C_DOC, (gpointer)r.d, -1);
		g_free(tip);
		if (r.d == cur) {
			GtkTreePath* tp = gtk_tree_model_get_path(m, &it);
			gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(g.tree)), tp);
			gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(g.tree), tp, nullptr, FALSE, 0, 0);
			gtk_tree_path_free(tp);
		}
		if (same && have) have = gtk_tree_model_iter_next(m, &it);
	}
	g.syncing = false;
}

Doc* row_doc(GtkTreePath* tp)
{
	GtkTreeIter it;
	if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(g.store), &it, tp)) return nullptr;
	gpointer p = nullptr;
	gtk_tree_model_get(GTK_TREE_MODEL(g.store), &it, C_DOC, &p, -1);
	Doc* d = static_cast<Doc*>(p);
	return d && alive(d) ? d : nullptr;
}

void sort_clicked(int col)   // 0 name, 1 path: A-Z, Z-A, then back to tab order
{
	int& s = app.set.docListSort;
	int base = col == 0 ? 1 : 3;
	s = s == base ? base + 1 : s == base + 1 ? 0 : base;
	show_sort_indicator();
	fill();
}

void sync_menu_check(bool on)
{
	auto it = app.checks.find("doclist");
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
	g.store = gtk_list_store_new(C_COUNT, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_POINTER);
	g.tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(g.store));
	gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(g.tree), C_TIP);
	gtk_tree_view_set_search_column(GTK_TREE_VIEW(g.tree), C_NAME);
	gtk_tree_view_set_headers_clickable(GTK_TREE_VIEW(g.tree), TRUE);

	g.nameCol = gtk_tree_view_column_new();
	gtk_tree_view_column_set_title(g.nameCol, "Name");
	GtkCellRenderer* ri = gtk_cell_renderer_pixbuf_new();
	gtk_tree_view_column_pack_start(g.nameCol, ri, FALSE);
	gtk_tree_view_column_add_attribute(g.nameCol, ri, "pixbuf", C_ICON);
	GtkCellRenderer* rn = gtk_cell_renderer_text_new();
	gtk_tree_view_column_pack_start(g.nameCol, rn, TRUE);
	gtk_tree_view_column_add_attribute(g.nameCol, rn, "text", C_NAME);
	gtk_tree_view_column_set_resizable(g.nameCol, TRUE);
	gtk_tree_view_column_set_clickable(g.nameCol, TRUE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g.tree), g.nameCol);

	GtkCellRenderer* rd = gtk_cell_renderer_text_new();
	g_object_set(rd, "ellipsize", PANGO_ELLIPSIZE_START, "foreground", "grey", nullptr);
	g.dirCol = gtk_tree_view_column_new_with_attributes("Path", rd, "text", C_DIR, nullptr);
	gtk_tree_view_column_set_resizable(g.dirCol, TRUE);
	gtk_tree_view_column_set_expand(g.dirCol, TRUE);
	gtk_tree_view_column_set_clickable(g.dirCol, TRUE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g.tree), g.dirCol);

	g.viewCol = gtk_tree_view_column_new_with_attributes("View", gtk_cell_renderer_text_new(), "text", C_VIEW, nullptr);
	gtk_tree_view_append_column(GTK_TREE_VIEW(g.tree), g.viewCol);
	show_sort_indicator();

	GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_container_add(GTK_CONTAINER(sw), g.tree);
	gtk_box_pack_start(GTK_BOX(g.box), sw, TRUE, TRUE, 0);

	g_signal_connect(g.nameCol, "clicked", G_CALLBACK(+[](GtkTreeViewColumn*, gpointer) { sort_clicked(0); }), nullptr);
	g_signal_connect(g.dirCol, "clicked", G_CALLBACK(+[](GtkTreeViewColumn*, gpointer) { sort_clicked(1); }), nullptr);
	// a click on a row switches to that document
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(g.tree)), "changed", G_CALLBACK(+[](GtkTreeSelection* sel, gpointer) {
		if (g.syncing) return;
		GtkTreeModel* m;
		GtkTreeIter it;
		if (!gtk_tree_selection_get_selected(sel, &m, &it)) return;
		GtkTreePath* tp = gtk_tree_model_get_path(m, &it);
		Doc* d = row_doc(tp);
		gtk_tree_path_free(tp);
		if (d && d != current_doc()) switch_to(d);
	}), nullptr);
	g_signal_connect(g.tree, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath* tp, GtkTreeViewColumn*, gpointer) {
		if (Doc* d = row_doc(tp)) {
			switch_to(d);
			gtk_widget_grab_focus(d->sci);
		}
	}), nullptr);
	// middle click closes the document, right click shows the tab's menu
	g_signal_connect(g.tree, "button-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, gpointer) -> gboolean {
		if (e->type != GDK_BUTTON_PRESS || (e->button != 2 && e->button != 3)) return FALSE;
		if (e->window != gtk_tree_view_get_bin_window(GTK_TREE_VIEW(w))) return FALSE;
		GtkTreePath* tp = nullptr;
		if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), (gint)e->x, (gint)e->y, &tp, nullptr, nullptr, nullptr)) return TRUE;
		Doc* d = row_doc(tp);
		gtk_tree_path_free(tp);
		if (!d) return TRUE;
		if (e->button == 2) doc_close(d);
		else {
			switch_to(d);
			doc_tab_menu(d, (GdkEvent*)e);
		}
		return TRUE;
	}), nullptr);
	g_signal_connect(g.tree, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer) -> gboolean {
		if (e->keyval != GDK_KEY_Delete || (e->state & gtk_accelerator_get_default_mod_mask())) return FALSE;
		GtkTreeModel* m;
		GtkTreeIter it;
		if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(g.tree)), &m, &it)) return TRUE;
		GtkTreePath* tp = gtk_tree_model_get_path(m, &it);
		Doc* d = row_doc(tp);
		gtk_tree_path_free(tp);
		if (d) doc_close(d);
		return TRUE;
	}), nullptr);
	// tabs added, closed or dragged to a new place
	for (GtkWidget* nb : app.views) {
		if (!nb) continue;
		auto changed = +[](GtkNotebook*, GtkWidget*, guint, gpointer) { doclist_refresh(); };
		g_signal_connect(nb, "page-added", G_CALLBACK(changed), nullptr);
		g_signal_connect(nb, "page-removed", G_CALLBACK(changed), nullptr);
		g_signal_connect(nb, "page-reordered", G_CALLBACK(changed), nullptr);
		g_signal_connect_after(nb, "switch-page", G_CALLBACK(changed), nullptr);
	}

	g_object_ref_sink(g.box);
	host_dock_add(g.box, L"Document List");
	// connected after the dock registered the panel (it shows and hides it once)
	g_signal_connect(g.box, "show", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g.visible = true;
		app.set.docList = true;
		sync_menu_check(true);
		fill();
	}), nullptr);
	g_signal_connect(g.box, "hide", G_CALLBACK(+[](GtkWidget*, gpointer) {
		g.visible = false;
		if (app.quitting) return;   // closing the editor keeps the panel open for next time
		app.set.docList = false;
		sync_menu_check(false);
	}), nullptr);
}

}  // namespace

void doclist_toggle(bool show)
{
	if (show) create();
	if (!g.box) return;
	if (show != g.visible) host_dock_show(g.box, show);
}

// the tabs or a document's name or state changed: the list follows when the editor is idle
void doclist_refresh()
{
	if (!g.visible || g.idle || app.quitting) return;
	g.idle = g_idle_add([](gpointer) -> gboolean {
		g.idle = 0;
		fill();
		return G_SOURCE_REMOVE;
	}, nullptr);
}
