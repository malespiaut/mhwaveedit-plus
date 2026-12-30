/*
 * Copyright (C) 2002 2003 2005 2007, Magnus Hjorth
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

#include <gtk/gtk.h>
#include "um.h"
#include "inifile.h"
#include "formatselector.h"
#include "int_box.h"
#include "main.h"
#include "gettext.h"
#include "mainloop.h"

static gboolean ok_flag, destroy_flag;
static Dataformat fmt;
static FormatSelector *fs;
static Intbox *offset_box;
static gint maxhdrsize;

static void rawdialog_ok(GtkButton *button, gpointer user_data)
{
     if (format_selector_check(fs) || 
	 intbox_check_limit(offset_box,0,maxhdrsize,_("header size"))) {
          g_signal_stop_emission_by_name(button,"clicked");
          return;
     }
     format_selector_get(fs,&fmt);
     ok_flag = TRUE;
}

static void rawdialog_destroy(GtkWidget *widget, gpointer user_data)
{
     destroy_flag = TRUE;
}

Dataformat *rawdialog_execute(gchar *filename, gint filesize, guint *offset)
{
     GtkWindow *w;
     GtkWidget *a,*b,*c;
     gchar *ch;
     
     memset(&fmt,0,sizeof(fmt));
     fmt.type = DATAFORMAT_PCM;
     fmt.samplerate = 22050;
     fmt.channels = 1;
     fmt.samplesize = 1;
     fmt.samplebytes= fmt.samplesize * fmt.channels;
     fmt.sign = FALSE;
     fmt.bigendian = IS_BIGENDIAN;
     dataformat_get_from_inifile("rawDialog",TRUE,&fmt);    
     maxhdrsize = filesize;
     
     w = GTK_WINDOW(gtk_window_new(GTK_WINDOW_TOPLEVEL));
     gtk_window_set_title(w,_("Unknown file format"));
     gtk_window_set_modal(w,TRUE);
     set_dialog_parent(w);
     g_signal_connect(w,"destroy",G_CALLBACK(rawdialog_destroy),NULL);
     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
     gtk_widget_show(a);
     set_margins(a,5,5);
     gtk_container_add(GTK_CONTAINER(w),a);
     ch = g_strdup_printf(_("The format of file '%s' could not be recognized.\n\n"
			  "Please specify the sample format below."),filename);
     b = gtk_label_new(ch);
     gtk_widget_show(b);
     gtk_label_set_line_wrap(GTK_LABEL(b),TRUE);
     gtk_label_set_max_width_chars(GTK_LABEL(b),60);
     gtk_widget_set_vexpand(b,TRUE);
     gtk_box_pack_start(GTK_BOX(a),b,FALSE,TRUE,0);
     g_free(ch);
     b = format_selector_new(TRUE);
     fs = FORMAT_SELECTOR(b);
     format_selector_set(fs,&fmt);
     gtk_container_add(GTK_CONTAINER(a),b);
     b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     gtk_widget_show(b);
     gtk_container_add(GTK_CONTAINER(a),b);
     c = gtk_label_new(_("Header bytes: "));
     gtk_widget_show(c);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     c = intbox_new(inifile_get_guint32("rawDialog_offset",0));
     offset_box = INTBOX(c);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     b = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_show(b);
     gtk_container_add(GTK_CONTAINER(a),b);
     b = button_row_new();
     gtk_container_add(GTK_CONTAINER(a),b);
     c = gtk_button_new_with_label(_("OK"));
     gtk_widget_show(c);
     g_signal_connect(c,"clicked",G_CALLBACK(rawdialog_ok),NULL);
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_widget_destroy),w);
     gtk_container_add(GTK_CONTAINER(b),c);
     c = gtk_button_new_with_label(_("Cancel"));
     gtk_widget_show(c);
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_widget_destroy),w);
     gtk_container_add(GTK_CONTAINER(b),c);
     
     gtk_widget_show(GTK_WIDGET(w));

     ok_flag = destroy_flag = FALSE;
     
     while (!destroy_flag) mainloop();
     
     if (!ok_flag) return NULL;

     *offset = (guint) offset_box->val;
     dataformat_save_to_inifile("rawDialog",&fmt,TRUE);
     inifile_set_guint32("rawDialog_offset",*offset);
     return &fmt;
}
