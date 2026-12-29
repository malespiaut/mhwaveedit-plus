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
     GtkList *listwid;
     struct session **listmap;
     GtkWidget *resume_button,*delete_button;
     gboolean destroy_flag, resume_click_flag;
     gint resume_index;
};

static void session_dialog_destroy(GtkObject *obj, gpointer user_data)
{
     struct session_dialog_data *ddata = 
	  (struct session_dialog_data *)user_data;
     ddata->destroy_flag = TRUE;
}

static void session_dialog_select_child(GtkList *list, GtkWidget *widget, 
					gpointer user_data)
{
     struct session_dialog_data *ddata = 
	  (struct session_dialog_data *)user_data;
     ddata->resume_index = gtk_list_child_position(list,widget);
     gtk_widget_set_sensitive(ddata->resume_button,TRUE);
     gtk_widget_set_sensitive(ddata->delete_button,TRUE);     
}


static void session_dialog_exit(GtkWidget *widget, gpointer user_data)
{
     quitflag = TRUE;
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
     b = session_delete(ddata->listmap[ddata->resume_index]);
     if (b) return;
     gtk_list_clear_items(ddata->listwid,ddata->resume_index,
			  ddata->resume_index+1);
     for (i=ddata->resume_index; ddata->listmap[i]!=NULL; i++)
	  ddata->listmap[i] = ddata->listmap[i+1]; 
     gtk_widget_set_sensitive(ddata->resume_button,FALSE);
     gtk_widget_set_sensitive(ddata->delete_button,FALSE);     
}

gboolean session_dialog(void)
{
     struct session_dialog_data ddata;
     GtkWidget *a,*b,*c,*d;
     GList *l = NULL,*m;
     int i;
     struct session *s;
     gchar *ch,*p;
     /* Running and unknown are never shown. Old is also called crash */
     gchar *state_names[] = { NULL, _("Suspended"), _("Crash"),
			      _("Left files"), _("Crash"), NULL };

     if (session_list == NULL) return FALSE;

     ddata.listmap = g_malloc((g_list_length(session_list)+1) * 
			      sizeof(struct session *));
     for (m=session_list,i=0; m!=NULL; m=m->next) {
	  s = (struct session *) m->data;
	  if (s->state == SESSION_RUNNING || s->state == SESSION_UNKNOWN)
	       continue;
	  ch = g_strdup_printf(_("%s on %s(%d files, %ld bytes)"),
			       state_names[s->state],ctime(&(s->date)),
			       g_list_length(s->datafiles),(long)s->size);
	  /* Replace the newline returned by ctime */
	  p = strchr(ch,'\n');
	  if (p) *p=' ';
	  l = g_list_append(l,gtk_list_item_new_with_label(ch));
	  g_free(ch);
	  ddata.listmap[i++] = s;
     }
     ddata.listmap[i] = NULL;

     if (l == NULL) {
	  g_free(ddata.listmap);
	  return FALSE;
     }

     a = gtk_window_new(GTK_WINDOW_TOPLEVEL);
     gtk_window_set_title(GTK_WINDOW(a),_("Sessions"));
     gtk_window_set_modal(GTK_WINDOW(a),TRUE);
     gtk_window_set_default_size(GTK_WINDOW(a),400,200);
     gtk_container_set_border_width(GTK_CONTAINER(a),5);
     gtk_signal_connect(GTK_OBJECT(a),"destroy",
			GTK_SIGNAL_FUNC(session_dialog_destroy),&ddata);
     
     b = gtk_vbox_new(FALSE,5);
     gtk_container_add(GTK_CONTAINER(a),b);
     
     c = gtk_label_new(_("Earlier sessions were found. Choose one to resume or"
			 " start a new session."));
     gtk_label_set_line_wrap(GTK_LABEL(c),TRUE);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);     
   
     c = gtk_scrolled_window_new(NULL,NULL);
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(c),GTK_POLICY_NEVER,
				    GTK_POLICY_ALWAYS);
     gtk_box_pack_start(GTK_BOX(b),c,TRUE,TRUE,0);

     d = gtk_list_new();
     ddata.listwid = GTK_LIST(d);
     gtk_list_insert_items(GTK_LIST(d),l,0);
     gtk_signal_connect(GTK_OBJECT(d),"select_child",
			GTK_SIGNAL_FUNC(session_dialog_select_child),&ddata);
     gtk_scrolled_window_add_with_viewport(GTK_SCROLLED_WINDOW(c),d);

     c = gtk_hbutton_box_new();
     gtk_box_pack_end(GTK_BOX(b),c,FALSE,TRUE,0);

     d = gtk_button_new_with_label(_("Resume selected"));
     ddata.resume_button = d;
     gtk_widget_set_sensitive(d,FALSE);
     gtk_signal_connect(GTK_OBJECT(d),"clicked",
			GTK_SIGNAL_FUNC(session_dialog_resume_click),&ddata);
     gtk_signal_connect_object(GTK_OBJECT(d),"clicked",
			       GTK_SIGNAL_FUNC(gtk_widget_destroy),
			       (GtkObject *)a);
     gtk_container_add(GTK_CONTAINER(c),d);

     d = gtk_button_new_with_label(_("Delete selected"));
     ddata.delete_button = d;
     gtk_widget_set_sensitive(d,FALSE);
     gtk_signal_connect(GTK_OBJECT(d),"clicked",
			GTK_SIGNAL_FUNC(session_dialog_delete_click),&ddata);
     gtk_container_add(GTK_CONTAINER(c),d);

     d = gtk_button_new_with_label(_("Start new session"));
     gtk_signal_connect_object(GTK_OBJECT(d),"clicked",
			       GTK_SIGNAL_FUNC(gtk_widget_destroy),
			       (GtkObject *)a);
     gtk_container_add(GTK_CONTAINER(c),d);

     d = gtk_button_new_with_label(_("Exit"));
     gtk_signal_connect(GTK_OBJECT(d),"clicked",
			GTK_SIGNAL_FUNC(session_dialog_exit),&ddata);
     gtk_signal_connect_object(GTK_OBJECT(d),"clicked",
			       GTK_SIGNAL_FUNC(gtk_widget_destroy),
			       (GtkObject *)a);
     gtk_container_add(GTK_CONTAINER(c),d);

     c = gtk_hseparator_new();
     gtk_box_pack_end(GTK_BOX(b),c,FALSE,TRUE,0);

     ddata.destroy_flag = ddata.resume_click_flag = FALSE;
     gtk_widget_show_all(a);
     while (!ddata.destroy_flag) mainloop();

     if (ddata.resume_click_flag)
	  session_resume(ddata.listmap[ddata.resume_index]);

     g_free(ddata.listmap);

     return ddata.resume_click_flag;
}
