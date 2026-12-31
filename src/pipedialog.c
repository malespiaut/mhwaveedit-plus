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
     p->sendwav = adw_switch_row_get_active(pd->sendwav);
     inifile_set_gboolean("PipeDialog_sendWav",p->sendwav);
     history_box_rotate_history(pd->cmd);
     effect_dialog_run(ed,pipe_dialog_apply_proc,TRUE,p);
     return FALSE;
}

static void pipe_dialog_init(PipeDialog *pd)
{
     GtkWidget *w,*group = effect_dialog_add_group(EFFECT_DIALOG(pd),NULL,NULL);
     w = history_box_new("PipeDialog","");
     effect_dialog_add_row(group,w,_("Command line"));
     pd->cmd = HISTORY_BOX(w);
     w = adw_switch_row_new();
     effect_dialog_add_row(group,w,_("Send WAV header"));
     pd->sendwav = ADW_SWITCH_ROW(w);
     adw_switch_row_set_active(pd->sendwav,
			       inifile_get_gboolean("PipeDialog_sendWav",FALSE));
}

static void pipe_dialog_class_init(PipeDialogClass *edc)
{
     EFFECT_DIALOG_CLASS(edc)->apply = pipe_dialog_apply;
}

/* A program can write any amount of output. This many characters are kept. */
#define OUTPUT_MAX 50000

/* The newest window with process output. Only one program runs at a time. */
static struct {
     GtkTextView *view; /* NULL when the user has closed the window */
     AdwBanner *cut;
     int header; /* Length of the first lines, which are always kept */
     GString *text; /* Not in the view yet */
     guint source;
} output;

/* The number of bytes without an incomplete character at the end */
static gsize whole_characters(GString *s)
{
     gchar *end = s->str + s->len;
     gchar *c = g_utf8_find_prev_char(s->str,end);
     if (c != NULL && g_utf8_get_char_validated(c,end-c) == (gunichar)-2)
	  return c - s->str;
     return s->len;
}

static gboolean show_output(gpointer unused)
{
     GtkTextBuffer *tb;
     GtkTextIter start,end;
     g_autofree gchar *valid = NULL;
     gsize len = whole_characters(output.text);
     int extra;
     output.source = 0;
     if (output.view == NULL) return FALSE;
     valid = g_utf8_make_valid(output.text->str,len);
     g_string_erase(output.text,0,len);
     tb = gtk_text_view_get_buffer(output.view);
     gtk_text_buffer_get_end_iter(tb,&end);
     gtk_text_buffer_insert(tb,&end,valid,-1);
     extra = gtk_text_buffer_get_char_count(tb) - output.header - OUTPUT_MAX;
     if (extra > 0) {
	  gtk_text_buffer_get_iter_at_offset(tb,&start,output.header);
	  gtk_text_buffer_get_iter_at_offset(tb,&end,output.header+extra);
	  gtk_text_buffer_delete(tb,&start,&end);
	  adw_banner_set_revealed(output.cut,TRUE);
     }
     return FALSE;
}

struct error_text {
     gpointer window;
     gchar *text;
};

static void show_error_text(gpointer question, GCancellable *cancellable,
			    gpointer user_data)
{
     struct error_text *e = user_data;
     if (output.view != NULL && e->window == output.view) {
	  g_string_append(output.text,e->text);
	  if (output.text->len > OUTPUT_MAX) {
	       g_string_erase(output.text,0,output.text->len-OUTPUT_MAX);
	       adw_banner_set_revealed(output.cut,TRUE);
	  }
	  /* Showing every small piece at once would take too long */
	  if (output.source == 0) 
	       output.source = g_timeout_add(100,show_output,NULL);
     }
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
     g_autoptr(GtkBuilder) b = gtk_builder_new_from_resource
	  ("/io/github/malespiaut/mhwaveedit/processoutput.ui");
     g_autofree gchar *command = display_filename(e->text);
     g_autofree gchar *q = g_strdup_printf(_("Output from command '%s':\n\n"),
					   command);
     GtkTextBuffer *tb;

     if (output.source != 0) {
	  g_source_remove(output.source);
	  show_output(NULL);
     }
     if (output.text == NULL) output.text = g_string_new(NULL);
     g_string_truncate(output.text,0);
     g_set_weak_pointer(&output.view,
			GTK_TEXT_VIEW(gtk_builder_get_object(b,"view")));
     output.cut = ADW_BANNER(gtk_builder_get_object(b,"cut"));
     tb = gtk_text_view_get_buffer(output.view);
     gtk_text_buffer_set_text(tb,q,-1);
     output.header = gtk_text_buffer_get_char_count(tb);
     gtk_window_present(GTK_WINDOW(gtk_builder_get_object(b,"window")));

     e->window = output.view;
     worker_answer(MR_OK,question);
}

/* Returns NULL if the program ends */
gpointer create_error_window(gchar *command)
{
     struct error_text e = { NULL, command };
     worker_ask(show_error_window,&e);
     return e.window;
}
