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
#include "efile.h"
#include "inifile.h"
#include "formatselector.h"
#include "spin.h"
#include "main.h"
#include "gettext.h"
#include "worker.h"

static gboolean ok_flag;
static Dataformat fmt;
static FormatSelector *fs;
static GtkSpinButton *offset_box;
static guint offset_val;

static void rawdialog_ok(GtkButton *button, gpointer user_data)
{
     if (format_selector_check(fs) || 
	 spin_check(offset_box,_("header size"))) {
          g_signal_stop_emission_by_name(button,"clicked");
          return;
     }
     format_selector_get(fs,&fmt);
     offset_val = gtk_spin_button_get_value(offset_box);
     ok_flag = TRUE;
}

static void rawdialog_destroy(GtkWidget *widget, gpointer user_data)
{
     worker_answer(ok_flag ? MR_OK : MR_CANCEL,user_data);
}

struct file {
     gchar *filename;
     off_t filesize;
};

static void show_rawdialog(gpointer question, GCancellable *cancellable,
			   gpointer user_data)
{
     struct file *file = user_data;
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
     
     w = GTK_WINDOW(gtk_window_new());
     gtk_window_set_title(w,_("Unknown file format"));
     gtk_window_set_modal(w,TRUE);
     set_dialog_parent(w);
     g_signal_connect(w,"destroy",G_CALLBACK(rawdialog_destroy),
		      question);
     if (cancellable != NULL)
	  g_signal_connect_object(cancellable,"cancelled",
				  G_CALLBACK(gtk_window_destroy),w,
				  G_CONNECT_SWAPPED);
     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
     set_margins(a,5,5);
     gtk_window_set_child(GTK_WINDOW(w),a);
     g_autofree gchar *name = display_filename(file->filename);
     ch = g_strdup_printf(_("The format of file '%s' could not be recognized.\n\n"
			  "Please specify the sample format below."),name);
     b = gtk_label_new(ch);
     gtk_label_set_wrap(GTK_LABEL(b),TRUE);
     gtk_label_set_max_width_chars(GTK_LABEL(b),60);
     gtk_widget_set_vexpand(b,TRUE);
     gtk_box_append(GTK_BOX(a),b);
     g_free(ch);
     b = format_selector_new();
     fs = FORMAT_SELECTOR(b);
     format_selector_set(fs,&fmt);
     gtk_box_append(GTK_BOX(a),b);
     b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_label_new(_("Header bytes: "));
     gtk_box_append(GTK_BOX(b),c);
     c = int_spin_new(inifile_get_guint32("rawDialog_offset",0),0,
		      MIN(file->filesize,G_MAXUINT32));
     offset_box = GTK_SPIN_BUTTON(c);
     gtk_box_append(GTK_BOX(b),c);
     b = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_box_append(GTK_BOX(a),b);
     b = button_row_new();
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_button_new_with_label(_("OK"));
     g_signal_connect(c,"clicked",G_CALLBACK(rawdialog_ok),NULL);
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_window_destroy),w);
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_button_new_with_label(_("Cancel"));
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_window_destroy),w);
     gtk_box_append(GTK_BOX(b),c);
     
     ok_flag = FALSE;
     gtk_window_present(GTK_WINDOW(w));
}

Dataformat *rawdialog_execute(gchar *filename, off_t filesize, guint *offset)
{
     struct file file = { filename, filesize };
     if (worker_ask(show_rawdialog,&file) != MR_OK) return NULL;

     *offset = offset_val;
     dataformat_save_to_inifile("rawDialog",&fmt,TRUE);
     inifile_set_guint32("rawDialog_offset",*offset);
     return &fmt;
}
