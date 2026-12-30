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
#include <gtk/gtk.h>
#include "um.h"
#include "combo.h"
#include "inifile.h"
#include "worker.h"
#include "util.h"
#include "gettext.h"

static struct {
     Combo *type_combo, *subtype_combo;
     GtkEntry *arg_entry;
     GtkCheckButton *set_default;
     gboolean ok_flag;
     GList *preset_list, *bitrate_list;
     gpointer question;
} mp3_get_settings_data;

static gchar *type_strings[] = { "vbr_preset", "abr_preset", "cbr_preset", 
				 "custom" };
static gchar *bitrate_strings[] = { "80", "96", "112", "128", "160", "192", 
				    "224", "256", "320" };
static gchar *vbr_preset_strings[] = { "standard", "extreme", "insane" };

static void set_flag(gboolean *flag) {
     *flag = TRUE;
}

static void mp3_get_settings_type_changed(Combo *obj, gpointer user_data)
{
     int i;
     i = combo_selected_index(obj);
     gtk_widget_set_sensitive(GTK_WIDGET(mp3_get_settings_data.subtype_combo),
			      (i<3));
     gtk_widget_set_sensitive(GTK_WIDGET(mp3_get_settings_data.arg_entry),
			      (i==3));
     if (i == 0)
	  combo_set_items(mp3_get_settings_data.subtype_combo, 
			  mp3_get_settings_data.preset_list, 0);
     else if (i < 3)
	  combo_set_items(mp3_get_settings_data.subtype_combo,
			  mp3_get_settings_data.bitrate_list, 5);
     
}

/* Runs when the window is closed */
static gchar *get_result(void)
{
     int i,j;
     gchar *p;
     if (mp3_get_settings_data.ok_flag) {
	  i = combo_selected_index(mp3_get_settings_data.type_combo);
	  j = combo_selected_index(mp3_get_settings_data.subtype_combo);
	  switch (i) {
	  case 0: 
	       p = g_strdup_printf("--preset %s",vbr_preset_strings[j]); 
	       break;
	  case 1: 
	       p = g_strdup_printf("--preset %s",bitrate_strings[j]);
	       break;
	  case 2:
	       p = g_strdup_printf("--preset cbr %s",bitrate_strings[j]);
	       break;
	  case 3:
	       p=g_strdup(gtk_editable_get_text(GTK_EDITABLE(mp3_get_settings_data.arg_entry)));
	       break;
	  default:
	       g_assert_not_reached();
	  }
	  if (gtk_check_button_get_active(mp3_get_settings_data.set_default)){
	       inifile_set("mp3_EncodingType",type_strings[i]);
	       if (i == 0)
		    inifile_set("mp3_EncodingArg",vbr_preset_strings[j]);
	       else if (i < 3)
		    inifile_set("mp3_EncodingArg",bitrate_strings[j]);
	       else
		    inifile_set("mp3_EncodingArg",p);
	  }	  
     } else p = NULL;

     g_object_unref(mp3_get_settings_data.type_combo);
     g_object_unref(mp3_get_settings_data.subtype_combo);
     g_object_unref(mp3_get_settings_data.arg_entry);
     g_object_unref(mp3_get_settings_data.set_default);
     
     g_list_free(mp3_get_settings_data.preset_list);
     g_list_foreach(mp3_get_settings_data.bitrate_list,(GFunc)g_free,NULL);
     g_list_free(mp3_get_settings_data.bitrate_list);

     return p;
}

static void window_closed(GtkWidget *widget, gchar **result)
{
     *result = get_result();
     worker_answer(MR_OK,mp3_get_settings_data.question);
}

static void show_settings(gpointer question, GCancellable *cancellable,
			  gpointer user_data)
{
     gchar *type_names[] = { _("Variable bitrate (default)"),
			     _("Average bitrate"),
			     _("Constant bitrate"),
			     _("Custom argument") };
     gchar *vbr_preset_names[] = { _("Standard (high quality)"), 
				   _("Extreme (higher quality)"),
				   _("Insane (highest possible quality)") };
     
     
     int type; /* 0 = VBR preset, 1 = ABR preset, 2 = CBR preset, 3 = custom */
     int subtype = 0;
     gchar *custom_arg = NULL;

     GList *l; 
     GtkWidget *a,*b,*c,*d;

     gchar *p;
     int i;

     /* Setup lists */
     for (l=NULL, i=0; i<ARRAY_LENGTH(vbr_preset_names); i++)
	  l = g_list_append(l, vbr_preset_names[i]);          
     mp3_get_settings_data.preset_list = l;
     for (l=NULL, i=0; i<ARRAY_LENGTH(bitrate_strings); i++) {
	  p = g_strdup_printf(_("%s kbit/s"),bitrate_strings[i]);
	  l = g_list_append(l,p);
     }
     mp3_get_settings_data.bitrate_list = l;

     /* Get default settings */     
     p = inifile_get("mp3_EncodingType",type_strings[0]);
     for (i=0; i<ARRAY_LENGTH(type_strings); i++)
	  if (!strcmp(p,type_strings[i])) break;    
     if (i < ARRAY_LENGTH(type_strings)) type = i;
     else type = 0;
     p = inifile_get("mp3_EncodingArg","");
     if (type == 0) {
	  for (i=0; i<ARRAY_LENGTH(vbr_preset_strings); i++) 
	       if (!strcmp(p,vbr_preset_strings[i])) break;
	  if (i < ARRAY_LENGTH(vbr_preset_strings)) subtype = i;
	  else subtype = 0;
     } else if (type < 3) {
	  for (i=0; i<ARRAY_LENGTH(bitrate_strings); i++)
	       if (!strcmp(p,bitrate_strings[i])) break;
	  if (i<ARRAY_LENGTH(bitrate_strings)) subtype = i;
	  else subtype = 5;
     } else {
	  custom_arg = p;
     }

     /* Create the window */

     a = gtk_window_new();
     gtk_window_set_title(GTK_WINDOW(a),_("MP3 Preferences"));
     gtk_window_set_modal(GTK_WINDOW(a),TRUE);
     set_dialog_parent(GTK_WINDOW(a));
     g_signal_connect(a,"destroy",G_CALLBACK(window_closed),user_data);
     if (cancellable != NULL)
	  g_signal_connect_object(cancellable,"cancelled",
				  G_CALLBACK(gtk_window_destroy),a,
				  G_CONNECT_SWAPPED);
     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
     gtk_window_set_child(GTK_WINDOW(a),b);
     set_margins(b,6,6);
     c = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
     gtk_box_append(GTK_BOX(b),c);
     d = gtk_label_new(_("Encoding type: "));
     gtk_box_append(GTK_BOX(c),d);
     for (l=NULL, i=0; i<ARRAY_LENGTH(type_names); i++)
	  l = g_list_append(l,type_names[i]);     
     d = combo_new();
     mp3_get_settings_data.type_combo = COMBO(d);
     combo_set_items(mp3_get_settings_data.type_combo, l, 0);
     g_signal_connect(d,"selection_changed",
		      G_CALLBACK(mp3_get_settings_type_changed),NULL);
     gtk_widget_set_hexpand(d,TRUE);
     gtk_box_append(GTK_BOX(c),d);
     g_list_free(l);
     c = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
     gtk_box_append(GTK_BOX(b),c);
     d = gtk_label_new(_("Quality: "));
     gtk_box_append(GTK_BOX(c),d);
     d = combo_new();
     mp3_get_settings_data.subtype_combo = COMBO(d);
     combo_set_items(mp3_get_settings_data.subtype_combo, 
		     mp3_get_settings_data.preset_list, 0);
     gtk_widget_set_hexpand(d,TRUE);
     gtk_box_append(GTK_BOX(c),d);
     c = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
     gtk_box_append(GTK_BOX(b),c);
     d = gtk_label_new(_("Custom argument: "));
     gtk_box_append(GTK_BOX(c),d);
     d = gtk_entry_new();
     mp3_get_settings_data.arg_entry = GTK_ENTRY(d);
     gtk_widget_set_sensitive(d,FALSE);
     gtk_widget_set_hexpand(d,TRUE);
     gtk_box_append(GTK_BOX(c),d);
     c = gtk_check_button_new_with_label(_("Use this setting by default"));
     mp3_get_settings_data.set_default = GTK_CHECK_BUTTON(c);
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_set_vexpand(c,TRUE);
     gtk_widget_set_valign(c,GTK_ALIGN_END);
     gtk_box_append(GTK_BOX(b),c);
     c = button_row_new();
     gtk_box_append(GTK_BOX(b),c);
     d = gtk_button_new_with_label(_("OK"));
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(set_flag),
			      &(mp3_get_settings_data.ok_flag));
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_window_destroy),a);
     gtk_box_append(GTK_BOX(c),d);
     d = gtk_button_new_with_label(_("Cancel"));
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_window_destroy),a);
     gtk_box_append(GTK_BOX(c),d);
     gtk_window_present(GTK_WINDOW(a));
     
     g_object_ref(mp3_get_settings_data.type_combo);
     g_object_ref(mp3_get_settings_data.subtype_combo);
     g_object_ref(mp3_get_settings_data.arg_entry);
     g_object_ref(mp3_get_settings_data.set_default);

     mp3_get_settings_data.ok_flag = FALSE;
     mp3_get_settings_data.question = question;

     combo_set_selection(mp3_get_settings_data.type_combo, type);
     if (type < 3)
	  combo_set_selection(mp3_get_settings_data.subtype_combo, subtype);
     else
	  gtk_editable_set_text(GTK_EDITABLE(mp3_get_settings_data.arg_entry), custom_arg);
}

gpointer mp3_get_settings(void)
{
     gchar *result = NULL;
     worker_ask(show_settings,&result);
     return result;
}
