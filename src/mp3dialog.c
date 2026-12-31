/*
 * Copyright (C) 2002 2003 2004 2005 2006 2007 2009 2011 2012, Magnus Hjorth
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
#include <adwaita.h>
#include "um.h"
#include "inifile.h"
#include "worker.h"
#include "util.h"
#include "gettext.h"

typedef struct {
     AdwDialog parent;
     AdwComboRow *type, *quality;
     AdwEntryRow *arg;
     AdwSwitchRow *set_default;
     GtkStringList *presets;
     gchar **result;
     gpointer question; /* NULL after the answer */
} Mp3Dialog;

typedef AdwDialogClass Mp3DialogClass;

G_DEFINE_TYPE(Mp3Dialog,mp3_dialog,ADW_TYPE_DIALOG)

/* In the order of the rows in mp3dialog.ui */
enum { TYPE_VBR, TYPE_ABR, TYPE_CBR, TYPE_CUSTOM };
static gchar *type_strings[] = { "vbr_preset", "abr_preset", "cbr_preset", 
				 "custom", NULL };
static gchar *bitrate_strings[] = { "80", "96", "112", "128", "160", "192", 
				    "224", "256", "320", NULL };
static gchar *vbr_preset_strings[] = { "standard", "extreme", "insane", NULL };

static guint find_string(gchar **strings, const gchar *s, guint def)
{
     guint i;
     for (i=0; strings[i]!=NULL; i++)
	  if (!strcmp(strings[i],s)) return i;
     return def;
}

static void type_changed(Mp3Dialog *md)
{
     guint i,type = adw_combo_row_get_selected(md->type);
     GtkStringList *l;
     gchar *c;
     gtk_widget_set_visible(GTK_WIDGET(md->quality),type != TYPE_CUSTOM);
     gtk_widget_set_visible(GTK_WIDGET(md->arg),type == TYPE_CUSTOM);
     if (type == TYPE_VBR)
	  adw_combo_row_set_model(md->quality,G_LIST_MODEL(md->presets));
     else if (type != TYPE_CUSTOM) {
	  l = gtk_string_list_new(NULL);
	  for (i=0; bitrate_strings[i]!=NULL; i++) {
	       c = g_strdup_printf(_("%s kbit/s"),bitrate_strings[i]);
	       gtk_string_list_take(l,c);
	  }
	  adw_combo_row_set_model(md->quality,G_LIST_MODEL(l));
	  adw_combo_row_set_selected(md->quality,5);
	  g_object_unref(l);
     }
}

static void mp3_dialog_answer(Mp3Dialog *md, int answer)
{
     if (md->question != NULL) worker_answer(answer,md->question);
     md->question = NULL;
}

static void mp3_dialog_closed(AdwDialog *dialog)
{
     mp3_dialog_answer((Mp3Dialog *)dialog,MR_CANCEL);
}

static void mp3_dialog_cancelled(Mp3Dialog *md)
{
     mp3_dialog_answer(md,MR_CANCEL);
     adw_dialog_force_close(ADW_DIALOG(md));
}

static void mp3_dialog_save(Mp3Dialog *md)
{
     guint type = adw_combo_row_get_selected(md->type);
     guint i = adw_combo_row_get_selected(md->quality);
     const gchar *arg;
     if (md->question == NULL) return;
     arg = type == TYPE_CUSTOM ? gtk_editable_get_text(GTK_EDITABLE(md->arg)) :
	  type == TYPE_VBR ? vbr_preset_strings[i] : bitrate_strings[i];
     *md->result = type == TYPE_CUSTOM ? g_strdup(arg) :
	  g_strconcat(type == TYPE_CBR ? "--preset cbr " : "--preset ",arg,NULL);
     if (adw_switch_row_get_active(md->set_default)) {
	  inifile_set("mp3_EncodingType",type_strings[type]);
	  inifile_set("mp3_EncodingArg",(gchar *)arg);
     }
     mp3_dialog_answer(md,MR_OK);
     adw_dialog_close(ADW_DIALOG(md));
}

static void mp3_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),mp3_dialog_get_type());
     G_OBJECT_CLASS(mp3_dialog_parent_class)->dispose(object);
}

static void mp3_dialog_class_init(Mp3DialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = mp3_dialog_dispose;
     ADW_DIALOG_CLASS(klass)->closed = mp3_dialog_closed;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/mp3dialog.ui");
     gtk_widget_class_bind_template_child(wc,Mp3Dialog,type);
     gtk_widget_class_bind_template_child(wc,Mp3Dialog,quality);
     gtk_widget_class_bind_template_child(wc,Mp3Dialog,arg);
     gtk_widget_class_bind_template_child(wc,Mp3Dialog,set_default);
     gtk_widget_class_bind_template_child(wc,Mp3Dialog,presets);
     gtk_widget_class_bind_template_callback(wc,type_changed);
     gtk_widget_class_bind_template_callback(wc,mp3_dialog_save);
     gtk_widget_class_bind_template_callback(wc,adw_dialog_close);
}

static void mp3_dialog_init(Mp3Dialog *md)
{
     gchar *arg = inifile_get("mp3_EncodingArg","");
     guint type = find_string(type_strings,
			      inifile_get("mp3_EncodingType",type_strings[0]),
			      TYPE_VBR);
     gtk_widget_init_template(GTK_WIDGET(md));
     adw_combo_row_set_selected(md->type,type);
     type_changed(md);
     if (type == TYPE_CUSTOM)
	  gtk_editable_set_text(GTK_EDITABLE(md->arg),arg);
     else
	  adw_combo_row_set_selected
	       (md->quality,type == TYPE_VBR ? 
		find_string(vbr_preset_strings,arg,0) :
		find_string(bitrate_strings,arg,5));
}

static void show_settings(gpointer question, GCancellable *cancellable,
			  gpointer user_data)
{
     Mp3Dialog *md = g_object_new(mp3_dialog_get_type(),NULL);
     md->question = question;
     md->result = user_data;
     g_signal_connect_object(cancellable,"cancelled",
			     G_CALLBACK(mp3_dialog_cancelled),md,
			     G_CONNECT_SWAPPED);
     adw_dialog_present(ADW_DIALOG(md),GTK_WIDGET(current_window()));
}

gpointer mp3_get_settings(void)
{
     gchar *result = NULL;
     worker_ask(show_settings,&result);
     return result;
}
