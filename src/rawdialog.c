/*
 * Copyright (C) 2006 2009, Magnus Hjorth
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

#include <adwaita.h>
#include "um.h"
#include "util.h"
#include "inifile.h"
#include "formatselector.h"
#include "spin.h"
#include "gettext.h"
#include "worker.h"

/* The question of raw_load(), which waits for the answer in the worker thread */
struct file {
     gchar *filename;
     off_t filesize;
     Dataformat *fmt;
     guint *offset;
};

typedef struct {
     AdwDialog parent;
     AdwPreferencesPage *page;
     FormatSelector *format;
     GtkSpinButton *offset;
     struct file *file;
     gpointer question; /* NULL after the answer */
} RawDialog;

typedef AdwDialogClass RawDialogClass;

G_DEFINE_TYPE(RawDialog,raw_dialog,ADW_TYPE_DIALOG)

static void raw_dialog_answer(RawDialog *rd, int answer)
{
     if (rd->question != NULL) worker_answer(answer,rd->question);
     rd->question = NULL;
}

static void raw_dialog_closed(AdwDialog *dialog)
{
     raw_dialog_answer((RawDialog *)dialog,MR_CANCEL);
}

static void raw_dialog_cancelled(RawDialog *rd)
{
     raw_dialog_answer(rd,MR_CANCEL);
     adw_dialog_force_close(ADW_DIALOG(rd));
}

static void raw_dialog_open(RawDialog *rd)
{
     GtkSpinButton *bad = NULL;
     if (rd->question == NULL) return;
     if (format_selector_check(rd->format)) bad = rd->format->rate_box;
     else if (spin_check(rd->offset,_("header size"))) bad = rd->offset;
     if (bad != NULL) {
	  gtk_widget_grab_focus(GTK_WIDGET(bad));
	  return;
     }
     format_selector_get(rd->format,rd->file->fmt);
     *rd->file->offset = gtk_spin_button_get_value(rd->offset);
     raw_dialog_answer(rd,MR_OK);
     adw_dialog_close(ADW_DIALOG(rd));
}

static void raw_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),raw_dialog_get_type());
     G_OBJECT_CLASS(raw_dialog_parent_class)->dispose(object);
}

static void raw_dialog_class_init(RawDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = raw_dialog_dispose;
     ADW_DIALOG_CLASS(klass)->closed = raw_dialog_closed;
     g_type_ensure(format_selector_get_type());
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/rawdialog.ui");
     gtk_widget_class_bind_template_child(wc,RawDialog,page);
     gtk_widget_class_bind_template_child(wc,RawDialog,format);
     gtk_widget_class_bind_template_child(wc,RawDialog,offset);
     gtk_widget_class_bind_template_callback(wc,raw_dialog_open);
     gtk_widget_class_bind_template_callback(wc,adw_dialog_close);
}

static void raw_dialog_init(RawDialog *rd)
{
     gtk_widget_init_template(GTK_WIDGET(rd));
     adw_dialog_set_focus(ADW_DIALOG(rd),GTK_WIDGET(rd->format->channel_combo));
}

static void show_rawdialog(gpointer question, GCancellable *cancellable,
			   gpointer user_data)
{
     struct file *file = user_data;
     RawDialog *rd = g_object_new(raw_dialog_get_type(),NULL);
     Dataformat fmt = { .type = DATAFORMAT_PCM, .samplerate = 22050, 
			.channels = 1, .samplesize = 1, .samplebytes = 1, 
			.sign = FALSE, .bigendian = IS_BIGENDIAN };
     g_autofree gchar *name = display_filename(file->filename);
     g_autofree gchar *text = g_strdup_printf
	  (_("The format of file '%s' could not be recognized.\n\n"
	     "Please specify the sample format below."),name);
     g_autofree gchar *markup = g_markup_escape_text(text,-1);

     rd->file = file;
     rd->question = question;
     g_signal_connect_object(cancellable,"cancelled",
			     G_CALLBACK(raw_dialog_cancelled),rd,
			     G_CONNECT_SWAPPED);
     adw_preferences_page_set_description(rd->page,markup);
     dataformat_get_from_inifile("rawDialog",TRUE,&fmt);
     format_selector_set(rd->format,&fmt);
     int_spin_setup(rd->offset,inifile_get_guint32("rawDialog_offset",0),0,
		    MIN(file->filesize,G_MAXUINT32));
     adw_dialog_present(ADW_DIALOG(rd),GTK_WIDGET(current_window()));
}

Dataformat *rawdialog_execute(gchar *filename, off_t filesize, guint *offset)
{
     static Dataformat fmt;
     struct file file = { filename, filesize, &fmt, offset };
     memset(&fmt,0,sizeof(fmt));
     if (worker_ask(show_rawdialog,&file) != MR_OK) return NULL;

     dataformat_save_to_inifile("rawDialog",&fmt,TRUE);
     inifile_set_guint32("rawDialog_offset",*offset);
     return &fmt;
}
