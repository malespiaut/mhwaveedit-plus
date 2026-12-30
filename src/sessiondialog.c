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
#include "mainloop.h"
#include "main.h"

static void session_resume(struct session *s)
{
     GList *l;
     gchar *fn;
     Mainwindow *w;

     g_assert(s->state == SESSION_CRASHED || s->state == SESSION_LEFTOVER ||
	      s->state == SESSION_OLD);
     for (l=s->datafiles; l!=NULL; l=l->next) {
	  fn = (gchar *) l->data;
	  w = MAINWINDOW(mainwindow_new_with_file(fn,FALSE));
	  gtk_widget_show(GTK_WIDGET(w));
	  if (w->doc == NULL) continue;
	  /* This will rename the file to a regular tempfile name for this 
	   * session and change the reference from a regular to a tempfile. 
	   * If the file was converted into a new tempfile by the loader so 
	   * that the original file is no longer being used, it will just be 
	   * removed */
	  datasource_backup_unlink(fn);
	  /* Sets the title name to "untitled X" and makes the document appear 
	   * "changed" so the "save?" dialog pops up when closing etc. */
	  document_forget_filename(w->doc);	  
     }
     /* Remove the session. */
     g_list_foreach(s->datafiles, (GFunc)g_free, NULL);
     g_list_free(s->datafiles);
     g_free(s->logfile);
     session_list = g_list_remove(session_list, s);

     /* Popup notification */
     if (!inifile_get_gboolean("crashMsgShown",FALSE)) {
	  user_message(_("The files that belonged to the crashed session have been "
			 "recovered. Any files that are not saved will be "
			 "removed permanently.\n\n(This notice is only shown once)"), 
		       UM_OK);
	  inifile_set_gboolean("crashMsgShown",TRUE);
     }
}

struct session_dialog_data {
     TextList *listwid;
     struct session *selected;
     GtkWidget *resume_button,*delete_button;
     gboolean destroy_flag, resume_click_flag;
};

static void session_dialog_destroy(GtkWidget *widget, gpointer user_data)
{
     struct session_dialog_data *ddata = 
	  (struct session_dialog_data *)user_data;
     ddata->destroy_flag = TRUE;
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


static void session_dialog_exit(GtkWidget *widget, gpointer user_data)
{
     g_application_quit(g_application_get_default());
}

static void session_dialog_resume_click(GtkWidget *widget, gpointer user_data)
{
     struct session_dialog_data *ddata = 
	  (struct session_dialog_data *)user_data;
     ddata->resume_click_flag = TRUE;
}

static void session_dialog_delete_click(GtkWidget *widget, gpointer user_data)
{
     struct session_dialog_data *ddata = 
	  (struct session_dialog_data *)user_data;
     int i;
     gboolean b;
     i = user_message("Delete session?",UM_OKCANCEL);
     if (i != MR_OK) return;
     b = session_delete(ddata->selected);
     if (b) return;
     text_list_remove(ddata->listwid,
		      text_list_selected_index(ddata->listwid));
}

gboolean session_dialog(void)
{
     struct session_dialog_data ddata;
     GtkWidget *a,*b,*c,*d;
     GList *m;
     struct session *s;
     gchar *ch,*p;
     /* Running and unknown are never shown. Old is also called crash */
     gchar *state_names[] = { NULL, _("Suspended"), _("Crash"),
			      _("Left files"), _("Crash"), NULL };

     if (session_list == NULL) return FALSE;

     ddata.listwid = TEXT_LIST(text_list_new());
     for (m=session_list; m!=NULL; m=m->next) {
	  s = (struct session *) m->data;
	  if (s->state == SESSION_RUNNING || s->state == SESSION_UNKNOWN)
	       continue;
	  ch = g_strdup_printf(_("%s on %s(%d files, %ld bytes)"),
			       state_names[s->state],ctime(&(s->date)),
			       g_list_length(s->datafiles),(long)s->size);
	  /* Replace the newline returned by ctime */
	  p = strchr(ch,'\n');
	  if (p) *p=' ';
	  text_list_append(ddata.listwid,ch,s);
	  g_free(ch);
     }

     if (text_list_get_data(ddata.listwid,0) == NULL) {
	  g_object_ref_sink(ddata.listwid);
	  g_object_unref(ddata.listwid);
	  return FALSE;
     }

     a = gtk_window_new(GTK_WINDOW_TOPLEVEL);
     gtk_window_set_title(GTK_WINDOW(a),_("Sessions"));
     gtk_window_set_modal(GTK_WINDOW(a),TRUE);
     gtk_window_set_default_size(GTK_WINDOW(a),400,200);
     g_signal_connect(a,"destroy",G_CALLBACK(session_dialog_destroy),&ddata);
     
     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
     gtk_widget_show(b);
     set_margins(b,5,5);
     gtk_container_add(GTK_CONTAINER(a),b);
     
     c = gtk_label_new(_("Earlier sessions were found. Choose one to resume or"
			 " start a new session."));
     gtk_widget_show(c);
     gtk_label_set_line_wrap(GTK_LABEL(c),TRUE);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);     
   
     c = gtk_scrolled_window_new(NULL,NULL);
     gtk_widget_show(c);
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(c),GTK_POLICY_NEVER,
				    GTK_POLICY_ALWAYS);
     gtk_widget_set_vexpand(c,TRUE);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,TRUE,0);

     gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(c),GTK_SHADOW_IN);
     d = GTK_WIDGET(ddata.listwid);
     g_signal_connect(d,"selection_changed",
		      G_CALLBACK(session_dialog_select),&ddata);
     gtk_container_add(GTK_CONTAINER(c),d);

     c = button_row_new();
     gtk_box_pack_end(GTK_BOX(b),c,FALSE,FALSE,0);

     d = gtk_button_new_with_label(_("Resume selected"));
     gtk_widget_show(d);
     ddata.resume_button = d;
     gtk_widget_set_sensitive(d,FALSE);
     g_signal_connect(d,"clicked",G_CALLBACK(session_dialog_resume_click),
		      &ddata);
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_widget_destroy),a);
     gtk_container_add(GTK_CONTAINER(c),d);

     d = gtk_button_new_with_label(_("Delete selected"));
     gtk_widget_show(d);
     ddata.delete_button = d;
     gtk_widget_set_sensitive(d,FALSE);
     g_signal_connect(d,"clicked",G_CALLBACK(session_dialog_delete_click),
		      &ddata);
     gtk_container_add(GTK_CONTAINER(c),d);

     d = gtk_button_new_with_label(_("Start new session"));
     gtk_widget_show(d);
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_widget_destroy),a);
     gtk_container_add(GTK_CONTAINER(c),d);

     d = gtk_button_new_with_label(_("Exit"));
     gtk_widget_show(d);
     g_signal_connect(d,"clicked",G_CALLBACK(session_dialog_exit),&ddata);
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_widget_destroy),a);
     gtk_container_add(GTK_CONTAINER(c),d);

     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_show(c);
     gtk_box_pack_end(GTK_BOX(b),c,FALSE,FALSE,0);

     ddata.destroy_flag = ddata.resume_click_flag = FALSE;
     gtk_widget_show(a);
     while (!ddata.destroy_flag) mainloop();

     if (ddata.resume_click_flag)
	  session_resume(ddata.selected);

     return ddata.resume_click_flag;
}
