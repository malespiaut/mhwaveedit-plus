/*
 * Copyright (C) 2002 2003 2004 2005 2006 2008 2010, Magnus Hjorth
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

#include "main.h"
#include "pipedialog.h"
#include "coreui.h"
#include "pipe.h"
#include "inifile.h"
#include "effectbrowser.h"
#include "gettext.h"
#include "worker.h"

G_DEFINE_TYPE(PipeDialog,pipe_dialog,effect_dialog_get_type())

struct params {
     gboolean sendwav;
     gchar cmd[];
};

static Chunk *pipe_dialog_apply_proc(Chunk *chunk, StatusBar *bar,
				     gpointer user_data)
{
     struct params *p = user_data;
     Chunk *r;
     off_t clipcount = 0;
     r = pipe_dialog_pipe_chunk(chunk,p->cmd,p->sendwav,dither_editing,bar,
				&clipcount);
     if (r != NULL && clipwarn(clipcount,TRUE)) {
	  object_sink(r);
	  r = NULL;
     }

     return r;
}

static gboolean pipe_dialog_apply(EffectDialog *ed)
{
     PipeDialog *pd = PIPE_DIALOG(ed);
     gchar *cmd = history_box_get_value(pd->cmd);
     struct params *p = g_malloc(sizeof(*p)+strlen(cmd)+1);
     strcpy(p->cmd,cmd);
     p->sendwav = gtk_check_button_get_active(pd->sendwav);
     inifile_set_gboolean("PipeDialog_sendWav",p->sendwav);
     history_box_rotate_history(pd->cmd);
     effect_dialog_run(ed,pipe_dialog_apply_proc,TRUE,p);
     return FALSE;
}

static void pipe_dialog_init(PipeDialog *pd)
{
     GtkWidget *a,*b,*c;
     c = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
     gtk_box_append(EFFECT_DIALOG(pd)->input_area,c);
     a = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     gtk_box_append(GTK_BOX(c),a);
     b = gtk_label_new(_("Command line: "));
     gtk_box_append(GTK_BOX(a),b);
     b = history_box_new("PipeDialog","");
     gtk_widget_set_hexpand(b,TRUE);
     gtk_box_append(GTK_BOX(a),b);
     pd->cmd = HISTORY_BOX(b);     
     a = gtk_check_button_new_with_label(_("Send wav header"));
     gtk_check_button_set_active(GTK_CHECK_BUTTON(a),
				  inifile_get_gboolean("PipeDialog_sendWav",
						       FALSE));
     gtk_box_append(GTK_BOX(c),a);
     pd->sendwav = GTK_CHECK_BUTTON(a);

}

static void pipe_dialog_class_init(PipeDialogClass *edc)
{
     EFFECT_DIALOG_CLASS(edc)->apply = pipe_dialog_apply;
}

static void add_text(gpointer window, const gchar *text)
{
     GtkTextBuffer *tb;
     GtkTextIter iter;
     g_autofree gchar *valid = g_utf8_make_valid(text,-1);
     tb = gtk_text_view_get_buffer(GTK_TEXT_VIEW(window));
     gtk_text_buffer_get_end_iter(tb,&iter);
     gtk_text_buffer_insert(tb, &iter, valid, -1);
}

struct error_text {
     gpointer window;
     gchar *text;
};

static void show_error_text(gpointer question, GCancellable *cancellable,
			    gpointer user_data)
{
     struct error_text *e = user_data;
     add_text(e->window,e->text);
     worker_answer(MR_OK,question);
}

void add_error_text(gpointer window, gchar *text)
{
     struct error_text e = { window, text };
     if (window != NULL) worker_ask(show_error_text,&e);
}

static void show_error_window(gpointer question, GCancellable *cancellable,
			      gpointer user_data)
{
     struct error_text *e = user_data;
     GtkWidget *a,*b,*c;
     GtkWidget *t;
     gchar *q;

     a = gtk_window_new();
     gtk_window_set_title(GTK_WINDOW(a),_("Process output"));
     gtk_window_set_default_size(GTK_WINDOW(a),470,200);
     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
     gtk_window_set_child(GTK_WINDOW(a),b);
     c = gtk_text_view_new();
     gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(c),GTK_WRAP_WORD_CHAR);
     t = c;
     gtk_widget_set_vexpand(c,TRUE);
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_button_new_with_label(_("Close"));
     add_button_key(c,GDK_KEY_KP_Enter);
     add_button_key(c,GDK_KEY_Return);
     add_button_key(c,GDK_KEY_Escape);

     g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_window_destroy),a);
     gtk_box_append(GTK_BOX(b),c);

     q = g_strdup_printf(_("Output from command '%s':\n\n"),e->text);
     add_text(t,q);
     g_free(q);
     
     gtk_window_present(GTK_WINDOW(a));
     
     e->window = t;
     worker_answer(MR_OK,question);
}

/* Returns NULL if the program ends */
gpointer create_error_window(gchar *command)
{
     struct error_text e = { NULL, command };
     worker_ask(show_error_window,&e);
     return e.window;
}
