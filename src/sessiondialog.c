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

#include <string.h>
#include <time.h>
#include <gtk/gtk.h>

#include "sessiondialog.h"
#include "session.h"
#include "textlist.h"
#include "inifile.h"
#include "um.h"
#include "gettext.h"
#include "mainwindow.h"
#include "main.h"
#include "worker.h"

static void session_file_loaded(Document *d, gpointer user_data);

/* Opens the first of s->datafiles, or ends the recovery if there are none */
static void session_next_file(struct session *s)
{
     if (s->datafiles != NULL && !worker_quitting()) {
	  mainwindow_new_with_file(s->datafiles->data,FALSE,
				   session_file_loaded,s);
	  return;
     }
     session_free(s);

     /* Popup notification */
     if (!worker_quitting() && !inifile_get_gboolean("crashMsgShown",FALSE)) {
	  tell_user(NULL,_("The files that belonged to the crashed session have "
			   "been recovered. Any files that are not saved will be "
			   "removed permanently.\n\n(This notice is only shown "
			   "once)"));
	  inifile_set_gboolean("crashMsgShown",TRUE);
     }
}

static void session_file_loaded(Document *d, gpointer user_data)
{
     struct session *s = user_data;
     gchar *fn = s->datafiles->data;
     if (d != NULL) {
	  /* This will rename the file to a regular tempfile name for this 
	   * session and change the reference from a regular to a tempfile. 
	   * If the file was converted into a new tempfile by the loader so 
	   * that the original file is no longer being used, it will just be 
	   * removed */
	  datasource_backup_unlink(fn);
	  /* Sets the title name to "untitled X" and makes the document appear 
	   * "changed" so the "save?" dialog pops up when closing etc. */
	  document_forget_filename(d);
     }
     s->datafiles = g_list_remove(s->datafiles,fn);
     g_free(fn);
     session_next_file(s);
}

/* Returns TRUE if a window was opened */
static gboolean session_resume(struct session *s)
{
     GList *l,*docs;

     if (session_recover(s,&docs)) return FALSE;
     if (docs == NULL && s->datafiles == NULL) {
	  session_free(s);
	  return FALSE;
     }
     for (l=docs; l!=NULL; l=l->next)
	  gtk_window_present(GTK_WINDOW(mainwindow_new_with_document(l->data)));
     g_list_free(docs);
     session_next_file(s);
     return TRUE;
}

/* Belongs to the window */
struct session_dialog_data {
     TextList *listwid;
     struct session *selected;
     GtkWidget *resume_button,*delete_button;
};

static struct session_dialog_data *get_data(GtkWidget *window)
{
     return g_object_get_data(G_OBJECT(window),"session-dialog");
}

static void session_dialog_select(TextList *list, gpointer user_data)
{
     struct session_dialog_data *ddata = 
	  (struct session_dialog_data *)user_data;
     int i = text_list_selected_index(list);
     ddata->selected = text_list_get_data(list,i);
     gtk_widget_set_sensitive(ddata->resume_button,i>=0);
     gtk_widget_set_sensitive(ddata->delete_button,i>=0);
}

static void session_dialog_finish(GtkWidget *window)
{
     gtk_window_destroy(GTK_WINDOW(window));
     g_application_release(g_application_get_default());
}

static void session_dialog_new_click(GtkWidget *window)
{
     gtk_window_present(GTK_WINDOW(mainwindow_new()));
     session_dialog_finish(window);
}

static gboolean session_dialog_close_request(GtkWidget *window)
{
     session_dialog_new_click(window);
     return TRUE;
}

static void session_dialog_resume_click(GtkWidget *window)
{
     struct session *s = get_data(window)->selected;
     gtk_window_destroy(GTK_WINDOW(window));
     if (!session_resume(s))
	  gtk_window_present(GTK_WINDOW(mainwindow_new()));
     g_application_release(g_application_get_default());
}

static void session_dialog_delete_answered(int answer, gpointer user_data)
{
     struct session_dialog_data *ddata = get_data(user_data);
     if (answer == MR_OK && gtk_widget_get_mapped(user_data) &&
	 !session_delete(ddata->selected))
	  text_list_remove(ddata->listwid,
			   text_list_selected_index(ddata->listwid));
     g_object_unref(user_data);
}

static void session_dialog_delete_click(GtkWidget *window)
{
     ask_user(GTK_WINDOW(window),UM_OKCANCEL,NULL,"Delete session?",NULL,NULL,
	      session_dialog_delete_answered,g_object_ref(window));
}

void session_dialog(void)
{
     struct session_dialog_data *ddata;
     GtkWidget *a,*b,*c,*d;
     GList *m;
     struct session *s;
     gchar *ch,*p;
     /* Running and unknown are never shown. Old is also called crash */
     gchar *state_names[] = { NULL, _("Suspended"), _("Crash"),
			      _("Left files"), _("Crash"), NULL };

     ddata = g_new0(struct session_dialog_data,1);
     ddata->listwid = TEXT_LIST(text_list_new());
     for (m=session_list; m!=NULL; m=m->next) {
	  s = (struct session *) m->data;
	  if (s->state == SESSION_RUNNING || s->state == SESSION_UNKNOWN)
	       continue;
	  if (s->documents > 0)
	       ch = g_strdup_printf(_("%s on %s(documents: %u)"),
				    state_names[s->state],ctime(&(s->date)),
				    s->documents);
	  else
	       ch = g_strdup_printf(_("%s on %s(%d files, %ld bytes)"),
				    state_names[s->state],ctime(&(s->date)),
				    g_list_length(s->datafiles),(long)s->size);
	  /* Replace the newline returned by ctime */
	  p = strchr(ch,'\n');
	  if (p) *p=' ';
	  text_list_append(ddata->listwid,ch,s);
	  g_free(ch);
     }

     if (text_list_get_data(ddata->listwid,0) == NULL) {
	  g_object_ref_sink(ddata->listwid);
	  g_object_unref(ddata->listwid);
	  g_free(ddata);
	  gtk_window_present(GTK_WINDOW(mainwindow_new()));
	  return;
     }

     a = gtk_window_new();
     gtk_window_set_title(GTK_WINDOW(a),_("Sessions"));
     gtk_window_set_modal(GTK_WINDOW(a),TRUE);
     gtk_window_set_default_size(GTK_WINDOW(a),400,200);
     g_object_set_data_full(G_OBJECT(a),"session-dialog",ddata,g_free);
     g_signal_connect(a,"close-request",
		      G_CALLBACK(session_dialog_close_request),NULL);
     
     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
     set_margins(b,5,5);
     gtk_window_set_child(GTK_WINDOW(a),b);
     
     c = gtk_label_new(_("Earlier sessions were found. Choose one to resume or"
			 " start a new session."));
     gtk_label_set_wrap(GTK_LABEL(c),TRUE);
     gtk_box_append(GTK_BOX(b),c);     
   
     c = gtk_scrolled_window_new();
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(c),GTK_POLICY_NEVER,
				    GTK_POLICY_ALWAYS);
     gtk_widget_set_vexpand(c,TRUE);
     gtk_box_append(GTK_BOX(b),c);

     gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(c),TRUE);
     d = GTK_WIDGET(ddata->listwid);
     g_signal_connect(d,"selection_changed",
		      G_CALLBACK(session_dialog_select),ddata);
     gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(c),d);

     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_box_append(GTK_BOX(b),c);
     c = button_row_new();
     gtk_box_append(GTK_BOX(b),c);

     d = gtk_button_new_with_label(_("Resume selected"));
     ddata->resume_button = d;
     gtk_widget_set_sensitive(d,FALSE);
     g_signal_connect_swapped(d,"clicked",
			      G_CALLBACK(session_dialog_resume_click),a);
     gtk_box_append(GTK_BOX(c),d);

     d = gtk_button_new_with_label(_("Delete selected"));
     ddata->delete_button = d;
     gtk_widget_set_sensitive(d,FALSE);
     g_signal_connect_swapped(d,"clicked",
			      G_CALLBACK(session_dialog_delete_click),a);
     gtk_box_append(GTK_BOX(c),d);

     d = gtk_button_new_with_label(_("Start new session"));
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(session_dialog_new_click),
			      a);
     gtk_box_append(GTK_BOX(c),d);

     d = gtk_button_new_with_label(_("Exit"));
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(session_dialog_finish),a);
     gtk_box_append(GTK_BOX(c),d);

     /* The application would end now, because it doesn't know this window */
     g_application_hold(g_application_get_default());
     gtk_window_present(GTK_WINDOW(a));
}
