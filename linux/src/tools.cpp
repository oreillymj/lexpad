// Lexpad (GTK3 port built on Notepad++'s Scintilla/Lexilla)
// This program is free software; you can redistribute it and/or modify it under the
// terms of the GNU General Public License as published by the Free Software Foundation;
// either version 3 of the License, or (at your option) any later version.
//
// Edit > Column Editor, Search > Incremental Search (the bar above the status bar), and the
// shortcut field used by the macro and shortcut dialogs.
#include "app.h"
#include <algorithm>
#include <cstring>

// ================================================================ shortcut field
// An entry that shows the key combination pressed in it (Backspace or Delete alone clears it).
GtkWidget* shortcut_entry(const std::string& accel)
{
	GtkWidget* e = gtk_entry_new();
	gtk_editable_set_editable(GTK_EDITABLE(e), FALSE);
	gtk_entry_set_placeholder_text(GTK_ENTRY(e), "Press a key combination");
	g_object_set_data_full(G_OBJECT(e), "accel", g_strdup(accel.c_str()), g_free);
	guint key = 0;
	GdkModifierType mods = (GdkModifierType)0;
	if (!accel.empty()) gtk_accelerator_parse(accel.c_str(), &key, &mods);
	if (key) {
		gchar* l = gtk_accelerator_get_label(key, mods);
		gtk_entry_set_text(GTK_ENTRY(e), l);
		g_free(l);
	}
	g_signal_connect(e, "key-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventKey* ev, gpointer) -> gboolean {
		GdkModifierType mods = (GdkModifierType)(ev->state & gtk_accelerator_get_default_mod_mask());
		guint key = gdk_keyval_to_lower(ev->keyval);
		if (ev->is_modifier) return TRUE;
		if (!mods && (key == GDK_KEY_Tab || key == GDK_KEY_ISO_Left_Tab || key == GDK_KEY_Return || key == GDK_KEY_Escape)) return FALSE;
		if (!mods && (key == GDK_KEY_BackSpace || key == GDK_KEY_Delete)) {
			g_object_set_data_full(G_OBJECT(w), "accel", g_strdup(""), g_free);
			gtk_entry_set_text(GTK_ENTRY(w), "");
			return TRUE;
		}
		if (key == GDK_KEY_ISO_Left_Tab) key = GDK_KEY_Tab;
		if (!gtk_accelerator_valid(key, mods)) return TRUE;
		gchar* name = gtk_accelerator_name(key, mods);
		gchar* label = gtk_accelerator_get_label(key, mods);
		g_object_set_data_full(G_OBJECT(w), "accel", name, g_free);
		gtk_entry_set_text(GTK_ENTRY(w), label);
		g_free(label);
		return TRUE;
	}), nullptr);
	return e;
}

std::string shortcut_entry_get(GtkWidget* e)
{
	const char* a = static_cast<const char*>(g_object_get_data(G_OBJECT(e), "accel"));
	return a ? a : "";
}

// ================================================================ Column Editor
namespace {

std::string format_number(long long v, int base, bool upper)
{
	if (base == 10) return std::to_string(v);
	bool neg = v < 0;
	unsigned long long u = neg ? 0ULL - (unsigned long long)v : (unsigned long long)v;
	std::string s;
	const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	do { s.insert(s.begin(), digits[u % (unsigned)base]); u /= (unsigned)base; } while (u);
	return neg ? "-" + s : s;
}

struct ColState {
	bool numbers = false;
	std::string text;
	long long initial = 1, step = 1, repeat = 1;
	int leading = 0;   // 0 none, 1 zeros, 2 spaces
	int base = 10;
} g_col;

}  // namespace

// inserts the text, or a number sequence, at the caret's column in each line from the caret's line
// to the end (or in each line of a column selection), padding short lines with spaces
static void column_insert(Doc* d)
{
	GtkWidget* s = d->sci;
	sptr_t first, last, col;
	int mode = (int)SS(s, SCI_GETSELECTIONMODE);
	if ((mode == SC_SEL_RECTANGLE || mode == SC_SEL_THIN) || SS(s, SCI_SELECTIONISRECTANGLE)) {
		sptr_t a = SS(s, SCI_GETRECTANGULARSELECTIONANCHOR), c = SS(s, SCI_GETRECTANGULARSELECTIONCARET);
		sptr_t va = SS(s, SCI_GETRECTANGULARSELECTIONANCHORVIRTUALSPACE), vc = SS(s, SCI_GETRECTANGULARSELECTIONCARETVIRTUALSPACE);
		first = std::min(SS(s, SCI_LINEFROMPOSITION, a), SS(s, SCI_LINEFROMPOSITION, c));
		last = std::max(SS(s, SCI_LINEFROMPOSITION, a), SS(s, SCI_LINEFROMPOSITION, c));
		col = std::min(SS(s, SCI_GETCOLUMN, a) + va, SS(s, SCI_GETCOLUMN, c) + vc);
	} else {
		sptr_t pos = SS(s, SCI_GETCURRENTPOS);
		first = SS(s, SCI_LINEFROMPOSITION, pos);
		last = SS(s, SCI_GETLINECOUNT) - 1;
		if (!SS(s, SCI_GETSELECTIONEMPTY)) {
			sptr_t a = SS(s, SCI_GETSELECTIONSTART), b = SS(s, SCI_GETSELECTIONEND);
			first = SS(s, SCI_LINEFROMPOSITION, a);
			last = SS(s, SCI_LINEFROMPOSITION, b);
			pos = a;
		}
		col = SS(s, SCI_GETCOLUMN, pos) + SS(s, SCI_GETSELECTIONNCARETVIRTUALSPACE, SS(s, SCI_GETMAINSELECTION));
	}
	std::vector<std::string> texts;
	size_t width = 0;
	for (sptr_t l = first; l <= last; ++l) {
		std::string t = g_col.text;
		if (g_col.numbers) {
			long long idx = (l - first) / std::max(1LL, g_col.repeat);
			t = format_number(g_col.initial + g_col.step * idx, g_col.base, true);
		}
		width = std::max(width, t.size());
		texts.push_back(t);
	}
	if (g_col.numbers && g_col.leading)
		for (auto& t : texts) {
			bool neg = !t.empty() && t[0] == '-';
			if (t.size() < width) t.insert(neg && g_col.leading == 1 ? 1 : 0, width - t.size(), g_col.leading == 1 ? '0' : ' ');
		}
	SS(s, SCI_BEGINUNDOACTION);
	for (sptr_t l = last; l >= first; --l) {
		sptr_t p = SS(s, SCI_FINDCOLUMN, l, col);
		sptr_t have = SS(s, SCI_GETCOLUMN, p);
		std::string ins = std::string(have < col ? (size_t)(col - have) : 0, ' ') + texts[(size_t)(l - first)];
		SS(s, SCI_INSERTTEXT, p, (sptr_t)ins.c_str());
	}
	SS(s, SCI_ENDUNDOACTION);
	SS(s, SCI_SETEMPTYSELECTION, SS(s, SCI_FINDCOLUMN, first, col));
}

void column_editor()
{
	Doc* d = current_doc();
	if (!d) return;
	GtkWidget* dlg = gtk_dialog_new_with_buttons("Column / Multi-Selection Editor", GTK_WINDOW(app.win), GTK_DIALOG_MODAL,
	                                             "_Cancel", GTK_RESPONSE_CANCEL, "_OK", GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
	GtkWidget* g = gtk_grid_new();
	gtk_container_set_border_width(GTK_CONTAINER(g), 12);
	gtk_grid_set_row_spacing(GTK_GRID(g), 6);
	gtk_grid_set_column_spacing(GTK_GRID(g), 10);
	GtkWidget* rbText = gtk_radio_button_new_with_mnemonic(nullptr, "_Text to Insert");
	GtkWidget* rbNum = gtk_radio_button_new_with_mnemonic_from_widget(GTK_RADIO_BUTTON(rbText), "_Number to Insert");
	GtkWidget* text = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(text), g_col.text.c_str());
	gtk_entry_set_activates_default(GTK_ENTRY(text), TRUE);
	auto spin = [](long long v) {
		GtkWidget* s = gtk_spin_button_new_with_range(-1e12, 1e12, 1);
		gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), 0);
		gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), (double)v);
		gtk_entry_set_activates_default(GTK_ENTRY(s), TRUE);
		return s;
	};
	GtkWidget* init = spin(g_col.initial);
	GtkWidget* step = spin(g_col.step);
	GtkWidget* rep = spin(g_col.repeat);
	gtk_spin_button_set_range(GTK_SPIN_BUTTON(rep), 1, 1e9);
	GtkWidget* lead = gtk_combo_box_text_new();
	for (const char* x : {"None", "Zeros", "Spaces"}) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(lead), x);
	gtk_combo_box_set_active(GTK_COMBO_BOX(lead), g_col.leading);
	GtkWidget* fmt = gtk_combo_box_text_new();
	for (const char* x : {"Dec", "Hex", "Oct", "Bin"}) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(fmt), x);
	gtk_combo_box_set_active(GTK_COMBO_BOX(fmt), g_col.base == 16 ? 1 : g_col.base == 8 ? 2 : g_col.base == 2 ? 3 : 0);
	auto lbl = [](const char* t) { GtkWidget* l = gtk_label_new(t); gtk_label_set_xalign(GTK_LABEL(l), 0); gtk_widget_set_margin_start(l, 24); return l; };
	int r = 0;
	gtk_grid_attach(GTK_GRID(g), rbText, 0, r++, 2, 1);
	gtk_widget_set_margin_start(text, 24);
	gtk_grid_attach(GTK_GRID(g), text, 0, r++, 2, 1);
	gtk_grid_attach(GTK_GRID(g), rbNum, 0, r++, 2, 1);
	GtkWidget* numW[] = {init, step, rep, lead, fmt};
	const char* numL[] = {"Initial number:", "Increase by:", "Repeat:", "Leading:", "Format:"};
	for (int i = 0; i < 5; ++i) {
		gtk_grid_attach(GTK_GRID(g), lbl(numL[i]), 0, r, 1, 1);
		gtk_grid_attach(GTK_GRID(g), numW[i], 1, r++, 1, 1);
	}
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(g_col.numbers ? rbNum : rbText), TRUE);
	struct W { GtkWidget* text; GtkWidget* nums[5]; GtkWidget* rbNum; };
	auto* w = new W{text, {init, step, rep, lead, fmt}, rbNum};
	auto sync = +[](GtkToggleButton*, gpointer p) {
		W* w = static_cast<W*>(p);
		bool num = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w->rbNum));
		gtk_widget_set_sensitive(w->text, !num);
		for (GtkWidget* x : w->nums) gtk_widget_set_sensitive(x, num);
	};
	g_signal_connect(rbNum, "toggled", G_CALLBACK(sync), w);
	sync(nullptr, w);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), g);
	gtk_widget_show_all(dlg);
	if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
		g_col.numbers = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(rbNum));
		g_col.text = gtk_entry_get_text(GTK_ENTRY(text));
		for (GtkWidget* x : {init, step, rep}) gtk_spin_button_update(GTK_SPIN_BUTTON(x));
		g_col.initial = (long long)gtk_spin_button_get_value(GTK_SPIN_BUTTON(init));
		g_col.step = (long long)gtk_spin_button_get_value(GTK_SPIN_BUTTON(step));
		g_col.repeat = std::max(1LL, (long long)gtk_spin_button_get_value(GTK_SPIN_BUTTON(rep)));
		g_col.leading = gtk_combo_box_get_active(GTK_COMBO_BOX(lead));
		static const int bases[] = {10, 16, 8, 2};
		g_col.base = bases[std::clamp(gtk_combo_box_get_active(GTK_COMBO_BOX(fmt)), 0, 3)];
		if (g_col.numbers || !g_col.text.empty()) column_insert(d);
	}
	gtk_widget_destroy(dlg);
	delete w;
	gtk_widget_grab_focus(d->sci);
}

// ================================================================ Incremental Search
namespace {

struct {
	GtkWidget* bar = nullptr;
	GtkWidget* entry = nullptr;
	GtkWidget* matchCase = nullptr;
	GtkWidget* wholeWord = nullptr;
	GtkWidget* regex = nullptr;
	GtkWidget* highlight = nullptr;
	GtkWidget* status = nullptr;
	sptr_t anchor = 0;       // where the search started (typing searches from here)
	Doc* doc = nullptr;
	guint statusTimer = 0;
} q;

int flags()
{
	int f = 0;
	if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(q.matchCase))) f |= SCFIND_MATCHCASE;
	if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(q.wholeWord))) f |= SCFIND_WHOLEWORD;
	if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(q.regex))) f |= SCFIND_REGEXP | SCFIND_CXX11REGEX;
	return f;
}

void clear_marks(Doc* d)
{
	if (!d) return;
	SS(d->sci, SCI_SETINDICATORCURRENT, INDIC_INCSEARCH);
	SS(d->sci, SCI_INDICATORCLEARRANGE, 0, SS(d->sci, SCI_GETLENGTH));
}

void set_status(const std::string& t, bool bad)
{
	gtk_label_set_text(GTK_LABEL(q.status), t.c_str());
	GtkStyleContext* sc = gtk_widget_get_style_context(q.entry);
	if (bad) gtk_style_context_add_class(sc, "error"); else gtk_style_context_remove_class(sc, "error");
}

// finds the pattern from `from` (forward or back); true with the match in [a, b)
bool find_from(GtkWidget* s, const std::string& pat, sptr_t from, bool back, sptr_t& a, sptr_t& b)
{
	SS(s, SCI_SETSEARCHFLAGS, flags());
	sptr_t len = SS(s, SCI_GETLENGTH);
	SS(s, SCI_SETTARGETRANGE, from, back ? 0 : len);
	sptr_t r = SS(s, SCI_SEARCHINTARGET, pat.size(), (sptr_t)pat.c_str());
	if (r < 0) return false;
	a = r;
	b = SS(s, SCI_GETTARGETEND);
	return true;
}

// counts the matches (highlighting them if asked) and which one starts at `cur`
void count_and_mark(GtkWidget* s, const std::string& pat, sptr_t cur, int& total, int& index)
{
	total = 0;
	index = 0;
	bool mark = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(q.highlight));
	SS(s, SCI_SETINDICATORCURRENT, INDIC_INCSEARCH);
	SS(s, SCI_INDICATORCLEARRANGE, 0, SS(s, SCI_GETLENGTH));
	sptr_t pos = 0, a, b, len = SS(s, SCI_GETLENGTH);
	while (pos <= len && find_from(s, pat, pos, false, a, b)) {
		++total;
		if (a == cur) index = total;
		if (mark && b > a) SS(s, SCI_INDICATORFILLRANGE, a, b - a);
		if (total >= 100000) break;
		pos = b > a ? b : a + 1;
	}
}

void style_indicator(GtkWidget* s)
{
	SS(s, SCI_INDICSETSTYLE, INDIC_INCSEARCH, INDIC_ROUNDBOX);
	SS(s, SCI_INDICSETFORE, INDIC_INCSEARCH, theme_is_dark() ? 0x40C0FF : 0x0080FF);
	SS(s, SCI_INDICSETALPHA, INDIC_INCSEARCH, 90);
	SS(s, SCI_INDICSETOUTLINEALPHA, INDIC_INCSEARCH, 160);
	SS(s, SCI_INDICSETUNDER, INDIC_INCSEARCH, 1);
}

// step 0: from the anchor (typing); 1 next; -1 previous
void search(int step)
{
	Doc* d = current_doc();
	if (!d) return;
	if (d != q.doc) {
		clear_marks(q.doc);
		q.doc = d;
		q.anchor = SS(d->sci, SCI_GETSELECTIONSTART);
	}
	GtkWidget* s = d->sci;
	style_indicator(s);
	std::string pat = gtk_entry_get_text(GTK_ENTRY(q.entry));
	if (pat.empty()) {
		clear_marks(d);
		set_status("", false);
		SS(s, SCI_SETEMPTYSELECTION, q.anchor);
		return;
	}
	sptr_t from = step == 0 ? q.anchor : step > 0 ? SS(s, SCI_GETSELECTIONEND) : SS(s, SCI_GETSELECTIONSTART);
	sptr_t a, b;
	bool wrapped = false;
	bool found = find_from(s, pat, from, step < 0, a, b);
	if (found && step > 0 && a == b && a == from) found = find_from(s, pat, from + 1, false, a, b);
	if (!found) {
		found = find_from(s, pat, step < 0 ? SS(s, SCI_GETLENGTH) : 0, step < 0, a, b);
		wrapped = found;
	}
	if (!found) {
		clear_marks(d);
		set_status("Phrase not found", true);
		return;
	}
	SS(s, SCI_ENSUREVISIBLEENFORCEPOLICY, SS(s, SCI_LINEFROMPOSITION, a));
	SS(s, SCI_SETSEL, a, b);
	SS(s, SCI_SCROLLRANGE, b, a);
	if (step != 0) q.anchor = a;
	int total, index;
	count_and_mark(s, pat, a, total, index);
	std::string st = std::to_string(index) + " of " + std::to_string(total) + (total >= 100000 ? "+" : "") + " matches";
	if (wrapped) st += step < 0 ? "  (wrapped to the end)" : "  (wrapped to the start)";
	set_status(st, false);
}

}  // namespace

GtkWidget* incsearch_create()
{
	q.bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
	gtk_container_set_border_width(GTK_CONTAINER(q.bar), 2);
	GtkWidget* close = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_MENU);
	gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
	gtk_widget_set_tooltip_text(close, "Close (Esc)");
	gtk_box_pack_start(GTK_BOX(q.bar), close, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(q.bar), gtk_label_new("Find:"), FALSE, FALSE, 0);
	q.entry = gtk_search_entry_new();
	gtk_widget_set_size_request(q.entry, 260, -1);
	gtk_box_pack_start(GTK_BOX(q.bar), q.entry, FALSE, FALSE, 0);
	GtkWidget* prev = gtk_button_new_from_icon_name("go-up-symbolic", GTK_ICON_SIZE_BUTTON);
	GtkWidget* next = gtk_button_new_from_icon_name("go-down-symbolic", GTK_ICON_SIZE_BUTTON);
	gtk_widget_set_tooltip_text(prev, "Previous (Shift+Enter)");
	gtk_widget_set_tooltip_text(next, "Next (Enter)");
	gtk_box_pack_start(GTK_BOX(q.bar), prev, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(q.bar), next, FALSE, FALSE, 0);
	q.highlight = gtk_check_button_new_with_mnemonic("_Highlight all");
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(q.highlight), TRUE);
	q.matchCase = gtk_check_button_new_with_mnemonic("Match _case");
	q.wholeWord = gtk_check_button_new_with_mnemonic("_Whole word");
	q.regex = gtk_check_button_new_with_mnemonic("Re_gular expression");
	for (GtkWidget* c : {q.highlight, q.matchCase, q.wholeWord, q.regex}) {
		gtk_widget_set_focus_on_click(c, FALSE);
		gtk_box_pack_start(GTK_BOX(q.bar), c, FALSE, FALSE, 0);
		g_signal_connect(c, "toggled", G_CALLBACK(+[](GtkToggleButton*, gpointer) { search(0); }), nullptr);
	}
	q.status = gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(q.status), 0);
	gtk_box_pack_start(GTK_BOX(q.bar), q.status, TRUE, TRUE, 6);

	g_signal_connect(q.entry, "search-changed", G_CALLBACK(+[](GtkSearchEntry*, gpointer) { search(0); }), nullptr);
	g_signal_connect(q.entry, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer) -> gboolean {
		if (e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) { search((e->state & GDK_SHIFT_MASK) ? -1 : 1); return TRUE; }
		if (e->keyval == GDK_KEY_Escape) { incsearch_show(false); return TRUE; }
		return FALSE;
	}), nullptr);
	g_signal_connect(prev, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { search(-1); }), nullptr);
	g_signal_connect(next, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { search(1); }), nullptr);
	g_signal_connect(close, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { incsearch_show(false); }), nullptr);
	gtk_widget_show_all(q.bar);
	gtk_widget_set_no_show_all(q.bar, TRUE);
	gtk_widget_hide(q.bar);
	return q.bar;
}

void incsearch_show(bool show)
{
	if (!q.bar) return;
	Doc* d = current_doc();
	if (!show) {
		clear_marks(q.doc);
		q.doc = nullptr;
		gtk_widget_hide(q.bar);
		if (d) gtk_widget_grab_focus(d->sci);
		return;
	}
	gtk_widget_show(q.bar);
	if (d) {
		q.doc = d;
		q.anchor = SS(d->sci, SCI_GETSELECTIONSTART);
		// the selected text (one line) is the search text
		sptr_t a = SS(d->sci, SCI_GETSELECTIONSTART), b = SS(d->sci, SCI_GETSELECTIONEND);
		if (a < b && b - a < 1024 && SS(d->sci, SCI_LINEFROMPOSITION, a) == SS(d->sci, SCI_LINEFROMPOSITION, b)) {
			std::string buf((size_t)(b - a) + 1, '\0');
			Sci_TextRangeFull tr{{a, b}, buf.data()};
			SS(d->sci, SCI_GETTEXTRANGEFULL, 0, (sptr_t)&tr);
			gtk_entry_set_text(GTK_ENTRY(q.entry), buf.c_str());
		}
	}
	gtk_widget_grab_focus(q.entry);
	gtk_editable_select_region(GTK_EDITABLE(q.entry), 0, -1);
}

bool incsearch_visible() { return q.bar && gtk_widget_get_visible(q.bar); }

// ================================================================ View > Hex View
// A read-only tab with the bytes of the current document as they would be saved (its encoding
// and line endings): offset, 16 bytes in hex, and those bytes as ASCII. Opening it again
// refreshes the tab. The tab isn't kept in the session.
void hex_view()
{
	Doc* d = current_doc();
	if (!d) return;
	sptr_t len = SS(d->sci, SCI_GETLENGTH);
	std::string text((size_t)len + 1, '\0');
	SS(d->sci, SCI_GETTEXT, (uptr_t)len + 1, (sptr_t)text.data());
	text.resize((size_t)len);
	std::string bytes;
	if (!encode_text(text.data(), text.size(), d->enc, bytes)) bytes = text;
	const size_t cap = 16u << 20;   // 16 MB of bytes is about 80 MB of dump
	bool cut = bytes.size() > cap;
	size_t n = cut ? cap : bytes.size();

	std::string out;
	out.reserve(n / 16 * 80 + 256);
	char line[96];
	static const char* hx = "0123456789ABCDEF";
	for (size_t off = 0; off < n; off += 16) {
		int p = snprintf(line, sizeof line, "%08zX  ", off);
		for (size_t i = 0; i < 16; ++i) {
			if (off + i < n) {
				unsigned char b = (unsigned char)bytes[off + i];
				line[p++] = hx[b >> 4];
				line[p++] = hx[b & 15];
			} else {
				line[p++] = ' ';
				line[p++] = ' ';
			}
			line[p++] = ' ';
			if (i == 7) line[p++] = ' ';
		}
		line[p++] = ' ';
		for (size_t i = 0; i < 16 && off + i < n; ++i) {
			unsigned char b = (unsigned char)bytes[off + i];
			line[p++] = (b >= 0x20 && b < 0x7F) ? (char)b : '.';
		}
		line[p++] = '\n';
		out.append(line, (size_t)p);
	}
	out += std::to_string(bytes.size()) + " bytes";
	if (cut) out += " (the first " + std::to_string(cap) + " are shown)";
	out += "\n";

	std::string title = doc_title(d) + " (hex)";
	Doc* h = nullptr;
	for (Doc* o : all_docs())
		if (o->transient && o->title == title) h = o;
	if (!h) {
		h = new_doc();
		if (!h) return;
		h->transient = true;
		h->title = title;
	}
	sptr_t history = SS(h->sci, SCI_GETCHANGEHISTORY);
	SS(h->sci, SCI_SETCHANGEHISTORY, SC_CHANGE_HISTORY_DISABLED);   // no change marks for the dump
	SS(h->sci, SCI_SETREADONLY, 0);
	SS(h->sci, SCI_SETTEXT, 0, (sptr_t)out.c_str());
	SS(h->sci, SCI_SETREADONLY, 1);
	SS(h->sci, SCI_EMPTYUNDOBUFFER);
	SS(h->sci, SCI_SETCHANGEHISTORY, history);
	SS(h->sci, SCI_SETSAVEPOINT);
	SS(h->sci, SCI_GOTOPOS, 0);
	switch_to(h);
	update_tab(h);
	update_title();
}
