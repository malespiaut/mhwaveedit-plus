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

G_DEFINE_TYPE(HistoryBox,history_box,GTK_TYPE_COMBO_BOX_TEXT)

#define HISTORY_BOX_MAXENTRIES 20

typedef struct {
     gchar *name;
     GList *entries;
} HistoryBoxHistory;

static GHashTable *history_hash = NULL; /* key=gchar* (malloc'd), value=GList* */

static void history_box_init(HistoryBox *box)
{
     /* A list marks the current command and can scroll to the end of a long
      * one, a menu can't. */
     GtkCssProvider *p = gtk_css_provider_new();
     gtk_css_provider_load_from_data(
	  p,"* { -GtkComboBox-appears-as-list: 1; }",-1,NULL);
     gtk_style_context_add_provider(
	  gtk_widget_get_style_context(GTK_WIDGET(box)),GTK_STYLE_PROVIDER(p),
	  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
     g_object_unref(p);
     gtk_widget_show(GTK_WIDGET(box));
}

static void history_box_class_init(HistoryBoxClass *klass)
{
}

static GtkEntry *get_entry(HistoryBox *box)
{
     return GTK_ENTRY(gtk_bin_get_child(GTK_BIN(box)));
}

/* Shows the history in the list and the newest entry in the text field. */
static void update_list(HistoryBox *box, HistoryBoxHistory *hist)
{
     GList *l;
     gtk_list_store_clear(GTK_LIST_STORE(gtk_combo_box_get_model(GTK_COMBO_BOX(box))));
     for (l=hist->entries; l!=NULL; l=l->next)
	  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(box),l->data);
     gtk_combo_box_set_active(GTK_COMBO_BOX(box),0);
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

static void history_box_popup(HistoryBox *box)
{
     GtkWidget *entry = GTK_WIDGET(get_entry(box));
     /* An empty list is too small to see, but takes all keys and clicks. */
     if (((HistoryBoxHistory *)box->history)->entries == NULL)
	  g_signal_stop_emission_by_name(box,"popup");
     /* Let the user edit the chosen command at once. */
     if (!gtk_widget_has_focus(entry)) gtk_widget_grab_focus(entry);
}

GtkWidget *history_box_new(gchar *historyname, gchar *value)
{
     HistoryBox *hb = g_object_new(history_box_get_type(),"has-entry",TRUE,
				   "entry-text-column",0,NULL);
     gtk_widget_set_focus_on_click(GTK_WIDGET(hb),FALSE);
     g_signal_connect(hb,"popup",G_CALLBACK(history_box_popup),NULL);
     g_signal_connect_swapped(get_entry(hb),"activate",
			      G_CALLBACK(gtk_combo_box_popup),hb);
     history_box_set_history(hb, historyname);
     history_box_set_value(hb, value);
     return GTK_WIDGET(hb);
}

gchar *history_box_get_value(HistoryBox *box)
{
     return (gchar *)gtk_entry_get_text(get_entry(box));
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
     gtk_entry_set_text(get_entry(box),value);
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
