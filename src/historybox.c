/*
 * Copyright (C) 2003 2004 2010, Magnus Hjorth
 *
 * This file is part of mhWaveEdit.
 *
 * mhWaveEdit is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by        
 * the Free Software Foundation; either version 2 of the License, or  
 * (at your option) any later version.
 *
 * mhWaveEdit is distributed in the hope that it will be useful,   
 * but WITHOUT ANY WARRANTY; without even the implied warranty of  
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with mhWaveEdit; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */


#include <config.h>

#include <string.h>
#include "historybox.h"
#include "inifile.h"
#include "gettext.h"

G_DEFINE_TYPE(HistoryBox,history_box,ADW_TYPE_ENTRY_ROW)

#define HISTORY_BOX_MAXENTRIES 20

typedef struct {
     gchar *name;
     GList *entries;
} HistoryBoxHistory;

static GHashTable *history_hash = NULL; /* key=gchar* (malloc'd), value=GList* */

/* Up, Down, Page Up and Page Down replace the text with another entry */
static gboolean history_box_move_key(GtkWidget *widget, GVariant *args,
				     gpointer user_data)
{
     HistoryBox *box = HISTORY_BOX(widget);
     GList *entries = ((HistoryBoxHistory *)box->history)->entries;
     GList *l = g_list_find_custom(entries,history_box_get_value(box),
				   (GCompareFunc)strcmp);
     int step;
     g_variant_get(args,"(i)",&step);
     if (step == -1 && l != NULL) l = l->prev;
     else if (step == 1 && l != NULL) l = l->next;
     else if (step == 1 || step == -2) l = entries;
     else l = g_list_last(entries);
     if (l != NULL) history_box_set_value(box,l->data);
     return TRUE;
}

/* Called before the list opens */
static void fill_list(GtkMenuButton *button, gpointer user_data)
{
     HistoryBox *box = HISTORY_BOX(user_data);
     GList *l = ((HistoryBoxHistory *)box->history)->entries;
     GtkWidget *w;
     gtk_list_box_remove_all(box->list);
     for (; l!=NULL; l=l->next) {
	  w = gtk_label_new(l->data);
	  gtk_label_set_xalign(GTK_LABEL(w),0);
	  gtk_label_set_ellipsize(GTK_LABEL(w),PANGO_ELLIPSIZE_END);
	  gtk_label_set_max_width_chars(GTK_LABEL(w),50);
	  gtk_list_box_append(box->list,w);
     }
}

static void history_box_popup(HistoryBox *box)
{
     if (gtk_widget_get_sensitive(GTK_WIDGET(box->button)))
	  gtk_menu_button_popup(box->button);
}

static gboolean history_box_popup_key(GtkWidget *widget, GVariant *args,
				      gpointer user_data)
{
     history_box_popup(HISTORY_BOX(widget));
     return TRUE;
}

static void entry_chosen(GtkListBox *list, GtkListBoxRow *row,
			 gpointer user_data)
{
     HistoryBox *box = HISTORY_BOX(user_data);
     history_box_set_value(box,(gchar *)gtk_label_get_text
			   (GTK_LABEL(gtk_list_box_row_get_child(row))));
     gtk_menu_button_popdown(box->button);
     gtk_widget_grab_focus(GTK_WIDGET(box));
}

static void history_box_init(HistoryBox *box)
{
     GtkWidget *w;
     GtkScrolledWindow *sw;
     g_signal_connect(box,"entry-activated",G_CALLBACK(history_box_popup),NULL);

     w = gtk_list_box_new();
     box->list = GTK_LIST_BOX(w);
     gtk_list_box_set_selection_mode(box->list,GTK_SELECTION_NONE);
     g_signal_connect(w,"row-activated",G_CALLBACK(entry_chosen),box);
     w = gtk_scrolled_window_new();
     sw = GTK_SCROLLED_WINDOW(w);
     gtk_scrolled_window_set_policy(sw,GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
     gtk_scrolled_window_set_propagate_natural_width(sw,TRUE);
     gtk_scrolled_window_set_propagate_natural_height(sw,TRUE);
     gtk_scrolled_window_set_max_content_height(sw,400);
     gtk_scrolled_window_set_child(sw,GTK_WIDGET(box->list));
     w = gtk_popover_new();
     gtk_widget_add_css_class(w,"menu");
     gtk_popover_set_child(GTK_POPOVER(w),GTK_WIDGET(sw));

     box->button = GTK_MENU_BUTTON(gtk_menu_button_new());
     gtk_menu_button_set_icon_name(box->button,"pan-down-symbolic");
     gtk_menu_button_set_popover(box->button,w);
     gtk_menu_button_set_create_popup_func(box->button,fill_list,box,NULL);
     w = GTK_WIDGET(box->button);
     gtk_widget_set_tooltip_text(w,_("Earlier entries"));
     gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
     gtk_widget_add_css_class(w,"flat");
     adw_entry_row_add_suffix(ADW_ENTRY_ROW(box),w);
}

static void history_box_class_init(HistoryBoxClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     gtk_widget_class_add_binding(wc,GDK_KEY_Up,0,history_box_move_key,
				  "(i)",-1);
     gtk_widget_class_add_binding(wc,GDK_KEY_Down,0,history_box_move_key,
				  "(i)",1);
     gtk_widget_class_add_binding(wc,GDK_KEY_Page_Up,0,history_box_move_key,
				  "(i)",-2);
     gtk_widget_class_add_binding(wc,GDK_KEY_Page_Down,0,history_box_move_key,
				  "(i)",2);
     gtk_widget_class_add_binding(wc,GDK_KEY_Down,GDK_ALT_MASK,
				  history_box_popup_key,NULL);
}

/* Shows the newest entry in the text field */
static void update_list(HistoryBox *box, HistoryBoxHistory *hist)
{
     gtk_widget_set_sensitive(GTK_WIDGET(box->button),hist->entries != NULL);
     if (hist->entries != NULL) history_box_set_value(box,hist->entries->data);
}

static void load_history(HistoryBoxHistory *hist)
{
     gint i;
     gchar c[128],*d;
     for (i=1; i<=HISTORY_BOX_MAXENTRIES; i++) {
	  g_snprintf(c,sizeof(c),"history_%s_%d",hist->name,i);
	  d = inifile_get(c,NULL);
	  if (!d) break;
	  hist->entries = g_list_append(hist->entries,g_strdup(d));
     }
}

static void save_history(HistoryBoxHistory *hist)
{
     gint i;
     gchar c[128];
     GList *l;
     for (i=1,l=hist->entries; l!=NULL; i++,l=l->next) {
	  g_snprintf(c,sizeof(c),"history_%s_%d",hist->name,i);
	  inifile_set(c,l->data);
     }
     g_snprintf(c,sizeof(c),"history_%s_%d",hist->name,i);
     inifile_set(c,NULL);
     g_assert(i<=HISTORY_BOX_MAXENTRIES+1);
}

GtkWidget *history_box_new(gchar *historyname, gchar *value)
{
     HistoryBox *hb = g_object_new(history_box_get_type(),NULL);
     history_box_set_history(hb, historyname);
     history_box_set_value(hb, value);
     return GTK_WIDGET(hb);
}

gchar *history_box_get_value(HistoryBox *box)
{
     return (gchar *)gtk_editable_get_text(GTK_EDITABLE(box));
}

void history_box_set_history(HistoryBox *box, gchar *historyname)
{
     HistoryBoxHistory *hist;
     if (!history_hash) history_hash=g_hash_table_new(g_str_hash,g_str_equal);
     hist = g_hash_table_lookup(history_hash, historyname);
     if (!hist) {
	  hist = g_malloc(sizeof(*hist));
	  hist->name = g_strdup(historyname);
	  hist->entries = NULL;
	  load_history(hist);
	  g_hash_table_insert(history_hash,hist->name,hist);
     }
     update_list(box,hist);
     box->history = hist;
}

void history_box_set_value(HistoryBox *box, gchar *value)
{
     gtk_editable_set_text(GTK_EDITABLE(box),value);
}

void history_box_rotate_history(HistoryBox *box)
{
     gchar *v;
     HistoryBoxHistory *hist=box->history;
     GList *l,*n;
     v = g_strdup(history_box_get_value(box));
     for (l=hist->entries; l!=NULL; l=n) {
	  n = l->next;
	  if (!strcmp(l->data,v)) {
	       g_free(l->data);
	       hist->entries = g_list_remove_link(hist->entries,l);
	       g_list_free(l);
	  }
     }
     hist->entries = g_list_prepend(hist->entries, v);
     l = g_list_nth(hist->entries, HISTORY_BOX_MAXENTRIES-1);
     if (l && l->next) {
	  g_assert(l->next->next == NULL);
	  g_free(l->next->data);
	  g_list_free_1(l->next);
	  l->next = NULL;
     }
     update_list(box,hist);
     save_history(hist);
}
