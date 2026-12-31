/*
 * Copyright (C) 2009, Magnus Hjorth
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

#include "recordformatcombo.h"
#include "util.h"
#include "gettext.h"

G_DEFINE_TYPE(RecordFormatCombo,record_format_combo,ADW_TYPE_COMBO_ROW)

enum { FORMAT_CHANGED_SIGNAL, FORMAT_DIALOG_REQUEST_SIGNAL, LAST_SIGNAL };
static guint record_format_combo_signals[LAST_SIGNAL] = { 0 };

static char *choose_format_string = N_("Choose a sample format");

static void record_format_combo_dispose(GObject *obj)
{
     RecordFormatCombo *rfc = RECORD_FORMAT_COMBO(obj);
     
     if (rfc->named_presets) {
	  g_object_unref(rfc->named_presets);
	  rfc->named_presets = NULL;
     }
     if (rfc->nameless_presets) {
	  g_object_unref(rfc->nameless_presets);
	  rfc->nameless_presets = NULL;
     }
     G_OBJECT_CLASS(record_format_combo_parent_class)->dispose(obj);
}

static gchar *rf_string(Dataformat *fmt, gchar *name)
{
     gchar *c,*d;
     if (fmt->type == DATAFORMAT_PCM)
	  c = g_strdup_printf(_("%d-bit"),fmt->samplesize*8);
     else if (fmt->samplesize == sizeof(float))
	  c = g_strdup(_("float"));
     else
	  c = g_strdup(_("double"));
     if (name)
	  d = g_strdup_printf(_("%s (%s %s %d Hz)"),name,
			      channel_format_name(fmt->channels),
			      c,fmt->samplerate);
     else 
	  d = g_strdup_printf(_("%s %s %d Hz"),
			      channel_format_name(fmt->channels),
			      c,fmt->samplerate);
     g_free(c);
     return d;
}

static void add_string(RecordFormatCombo *rfc, gchar *string)
{
     gtk_string_list_append(rfc->strings,string);
     g_free(string);
}

static void rebuild_strings(RecordFormatCombo *rfc)
{
     GList *l;
     RecordFormat *rf;
     Dataformat *df;
     int idx = -1, count=0;
     rfc->updating = TRUE;
     gtk_string_list_splice(rfc->strings,0,g_list_model_get_n_items(
				 G_LIST_MODEL(rfc->strings)),NULL);
     if (rfc->current_selection_type == 0) {
	  gtk_string_list_append(rfc->strings,_(choose_format_string));
	  idx = count;
	  count++;
     }
     rfc->named_preset_start = count;
     for (l = rfc->named_presets->list; l != NULL; l = l->next) {
	  rf = (RecordFormat *)(l->data);	       
	  add_string(rfc,rf_string(&(rf->fmt),rf->name));
	  if (idx < 0 && rfc->current_selection_type == 1 &&
	      !strcmp(rfc->current_selection_name,rf->name) &&
	      dataformat_equal(&(rfc->current_selection_format),
			       &(rf->fmt)))
	       idx = count;
	  count++;
     }
     rfc->nameless_preset_start = count;
     for (l = rfc->nameless_presets->list; l != NULL; l = l->next) {
	  df = (Dataformat *)(l->data);
	  add_string(rfc,rf_string(df,NULL));
	  if (idx < 0 && rfc->current_selection_type == 2 &&
	      dataformat_equal(&(rfc->current_selection_format),df))
	       idx = count;
	  count ++;
     }
     rfc->custom_start = count;
     if (idx < 0) { 
	  rfc->current_selection_type = 3;
	  add_string(rfc,rf_string(&(rfc->current_selection_format),NULL));
	  idx = count;
	  count++;
     }
     rfc->other_start = count;
     if (rfc->show_other)
	  gtk_string_list_append(rfc->strings,_("Other format..."));
     adw_combo_row_set_selected(ADW_COMBO_ROW(rfc),idx);
     rfc->updating = FALSE;
}

static void record_format_set_main(RecordFormatCombo *rfc, int type, 
				   char *name, Dataformat *fmt)
{
     if (rfc->current_selection_type == type && 
	 (type != 1 || !strcmp(name,rfc->current_selection_name)) &&
	 (type == 0 || dataformat_equal(&rfc->current_selection_format, fmt)))
	  return;
     if (rfc->current_selection_name != NULL) 
	  g_free(rfc->current_selection_name);
     rfc->current_selection_type = type;
     rfc->current_selection_name = name ? g_strdup(name) : NULL;
     memcpy(&rfc->current_selection_format, fmt, sizeof(*fmt));
     rebuild_strings(rfc);
     g_signal_emit(rfc,record_format_combo_signals[FORMAT_CHANGED_SIGNAL],0);
}

static void record_format_combo_selection_changed(RecordFormatCombo *rfc)
{
     int i,j;
     Dataformat *df;
     RecordFormat *rf;
     
     if (rfc->updating) return;

     i = adw_combo_row_get_selected(ADW_COMBO_ROW(rfc));
     if (i >= rfc->other_start) {
	  g_signal_emit(rfc,
			record_format_combo_signals[FORMAT_DIALOG_REQUEST_SIGNAL],
			0);
	  rebuild_strings(rfc);
     } else if (i >= rfc->custom_start) { 
	  g_assert(i == rfc->custom_start && rfc->current_selection_type == 3);
	  /* Do nothing - custom already selected */
     } else if (i >= rfc->nameless_preset_start) {
	  j = i - rfc->nameless_preset_start;
	  df = list_object_get(rfc->nameless_presets, j);
	  record_format_set_main(rfc,2,NULL,df);
     } else if (i >= rfc->named_preset_start) {
	  j = i - rfc->named_preset_start;
	  rf = list_object_get(rfc->named_presets, j);
	  g_assert(rf != NULL);
	  record_format_set_main(rfc,1,rf->name,&(rf->fmt));
     } else {
	  /* Do nothing - none already selected */	  
     }
}

static void record_format_combo_class_init(RecordFormatComboClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = record_format_combo_dispose;
     RECORD_FORMAT_COMBO_CLASS(klass)->format_changed = NULL;
     record_format_combo_signals[FORMAT_CHANGED_SIGNAL] = 
	  g_signal_new("format_changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(RecordFormatComboClass,format_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
     record_format_combo_signals[FORMAT_DIALOG_REQUEST_SIGNAL] = 
	  g_signal_new("format_dialog_request", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(RecordFormatComboClass,format_dialog_request),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}

/* The default factory has made a box with a label for at most 20 characters */
static void widen_label(GtkSignalListItemFactory *factory, GtkListItem *item)
{
     GtkWidget *w = gtk_list_item_get_child(item);
     w = gtk_widget_get_first_child(w);
     gtk_label_set_max_width_chars(GTK_LABEL(w),60);
}

static void record_format_combo_init(RecordFormatCombo *obj)
{
     AdwComboRow *row = ADW_COMBO_ROW(obj);
     g_signal_connect(adw_combo_row_get_factory(row),"setup",
		      G_CALLBACK(widen_label),NULL);
     obj->strings = gtk_string_list_new(NULL);
     adw_combo_row_set_model(row,G_LIST_MODEL(obj->strings));
     g_object_unref(obj->strings); /* The row has it */
     g_signal_connect(obj,"notify::selected",
		      G_CALLBACK(record_format_combo_selection_changed),NULL);
}

static void presets_changed(ListObject *lo, gpointer item, gpointer user_data)
{
     RecordFormatCombo *rfc = RECORD_FORMAT_COMBO(user_data);
     rebuild_strings(rfc);
}

void record_format_combo_setup(RecordFormatCombo *rfc,
			       ListObject *named_presets, 
			       ListObject *nameless_presets, 
			       gboolean show_other)
{
     rfc->named_presets = named_presets;
     g_object_ref_sink(named_presets);
     g_signal_connect_object(named_presets,"item_added",
			     G_CALLBACK(presets_changed),rfc,0);
     g_signal_connect_object(named_presets,"item_removed",
			     G_CALLBACK(presets_changed),rfc,0);
     g_signal_connect_object(named_presets,"item_notify",
			     G_CALLBACK(presets_changed),rfc,0);

     rfc->nameless_presets = nameless_presets;
     g_object_ref_sink(nameless_presets);
     g_signal_connect_object(nameless_presets,"item_added",
			     G_CALLBACK(presets_changed),rfc,0);
     g_signal_connect_object(nameless_presets,"item_removed",
			     G_CALLBACK(presets_changed),rfc,0);
     g_signal_connect_object(nameless_presets,"item_notify",
			     G_CALLBACK(presets_changed),rfc,0);
     rfc->show_other = show_other;
     rfc->current_selection_type = 0;
     rebuild_strings(rfc);
}

gboolean record_format_combo_set_named_preset(RecordFormatCombo *rfc, 
					     gchar *preset_name)
{
     GList *l;
     RecordFormat *rf;
     for (l=rfc->named_presets->list; l!=NULL; l=l->next) {
	  rf = (RecordFormat *)(l->data);
	  if (!strcmp(rf->name, preset_name)) break;
     }     
     if (l == NULL) return FALSE;

     record_format_set_main(rfc,1,rf->name,&rf->fmt);
     return TRUE;
}

void record_format_combo_set_format(RecordFormatCombo *rfc,
				    Dataformat *fmt)
{
     record_format_set_main(rfc,2,NULL,fmt);
}

void record_format_combo_store(RecordFormatCombo *rfc)
{
     if (rfc->stored_selection_name != NULL) 
	  g_free(rfc->stored_selection_name);
     rfc->stored_selection_type = rfc->current_selection_type;
     rfc->stored_selection_name = g_strdup(rfc->current_selection_name);
     memcpy(&rfc->stored_selection_format,&rfc->current_selection_format,
	    sizeof(Dataformat));
}

void record_format_combo_recall(RecordFormatCombo *rfc)
{
     record_format_set_main(rfc,rfc->stored_selection_type,
			    rfc->stored_selection_name,
			    &rfc->stored_selection_format);
}

Dataformat *record_format_combo_get_format(RecordFormatCombo *rfc)
{
     return &rfc->current_selection_format;
}

gchar *record_format_combo_get_preset_name(RecordFormatCombo *rfc)
{
     if (rfc->current_selection_type == 1)
	  return rfc->current_selection_name;
     else
	  return NULL;
}
