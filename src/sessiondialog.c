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

#include "sessiondialog.h"
#include "session.h"
#include "inifile.h"
#include "um.h"
#include "gettext.h"
#include "mainwindow.h"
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

typedef struct {
     AdwWindow parent;
     AdwPreferencesGroup *list;
} SessionDialog;

typedef AdwWindowClass SessionDialogClass;

G_DEFINE_TYPE(SessionDialog,session_dialog,ADW_TYPE_WINDOW)

static struct session *get_session(GtkWidget *row)
{
     return g_object_get_data(G_OBJECT(row),"session");
}

static void session_dialog_finish(SessionDialog *sd)
{
     gtk_window_destroy(GTK_WINDOW(sd));
     g_application_release(g_application_get_default());
}

static void session_dialog_new_click(SessionDialog *sd)
{
     gtk_window_present(GTK_WINDOW(mainwindow_new()));
     session_dialog_finish(sd);
}

static gboolean session_dialog_close_request(GtkWindow *window)
{
     session_dialog_new_click((SessionDialog *)window);
     return TRUE;
}

static void session_dialog_recover_click(GtkWidget *row)
{
     GtkWindow *window = GTK_WINDOW(gtk_widget_get_root(row));
     struct session *s = get_session(row);
     gtk_window_destroy(window);
     if (!session_resume(s))
	  gtk_window_present(GTK_WINDOW(mainwindow_new()));
     g_application_release(g_application_get_default());
}

static void session_dialog_delete(AdwAlertDialog *dialog, const gchar *response,
				  gpointer user_data)
{
     GtkWidget *row = user_data;
     SessionDialog *sd = (SessionDialog *)gtk_widget_get_root(row);
     if (session_delete(get_session(row))) return;
     adw_preferences_group_remove(sd->list,row);
     if (adw_preferences_group_get_row(sd->list,0) == NULL)
	  session_dialog_new_click(sd);
}

/* What is in the session, on one line or as a list */
static gchar *describe_contents(struct session *s, const gchar *separator)
{
     g_auto(GStrv) names = session_get_names(s);
     g_autofree gchar *size = g_format_size(s->size), *c = NULL;
     gchar *d;
     guint n = g_list_length(s->datafiles);
     if (names[0] == NULL) {
	  c = g_strdup_printf(ngettext("%u temporary file, %s",
				       "%u temporary files, %s",n),n,size);
	  return s->damaged ? 
	       g_strdup_printf(_("Damaged session file, %s"),c) :
	       g_steal_pointer(&c);
     }
     for (n=0; names[n]!=NULL; n++)
	  for (d=names[n]; *d!=0; d++) if (g_ascii_iscntrl(*d)) *d = ' ';
     return g_strjoinv(separator,names);
}

static void session_dialog_delete_click(GtkWidget *row)
{
     struct session *s = get_session(row);
     g_autofree gchar *c = describe_contents(s,"\n");
     AdwDialog *d = adw_alert_dialog_new(_("Delete Session?"),NULL);
     AdwAlertDialog *ad = ADW_ALERT_DIALOG(d);
     if (s->documents > 0)
	  adw_alert_dialog_format_body
	       (ad,_("The unsaved changes in these files will be lost "
		     "permanently:\n\n%s"),c);
     else
	  adw_alert_dialog_format_body
	       (ad,_("The audio in these files will be lost permanently:\n\n%s"),
		c);
     adw_alert_dialog_add_responses(ad,"cancel",C_("Stock label","_Cancel"),
				    "delete",_("_Delete"),NULL);
     adw_alert_dialog_set_response_appearance(ad,"delete",
					      ADW_RESPONSE_DESTRUCTIVE);
     adw_alert_dialog_set_default_response(ad,"cancel");
     adw_alert_dialog_set_close_response(ad,"cancel");
     g_signal_connect_object(d,"response::delete",
			     G_CALLBACK(session_dialog_delete),row,
			     G_CONNECT_DEFAULT);
     adw_dialog_present(d,row);
}

static void add_row_button(GtkWidget *row, GtkWidget *w, gchar *title, 
			   gpointer clicked)
{
     gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
     gtk_accessible_update_property(GTK_ACCESSIBLE(w),
				    GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,title,
				    -1);
     g_signal_connect_swapped(w,"clicked",clicked,row);
     adw_action_row_add_suffix(ADW_ACTION_ROW(row),w);
}

static void session_dialog_add(SessionDialog *sd, struct session *s)
{
     /* Running and unknown are never shown. Old is also called crash */
     gchar *state_names[] = { NULL, _("Suspended on %s"), _("Crashed on %s"),
			      _("Files left on %s"), _("Crashed on %s"), NULL };
     GtkWidget *row = adw_action_row_new(), *w;
     AdwActionRow *ar = ADW_ACTION_ROW(row);
     g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(s->date);
     g_autofree gchar *when = date ? g_date_time_format(date,"%c") : NULL;
     g_autofree gchar *title = g_strdup_printf(state_names[s->state],
					       when ? when : "?");
     g_autofree gchar *contents = describe_contents(s,", ");

     /* The names come from the session file */
     adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row),FALSE);
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),title);
     adw_action_row_set_subtitle(ar,contents);
     adw_action_row_set_subtitle_lines(ar,4);
     gtk_widget_set_tooltip_text(row,contents);
     g_object_set_data(G_OBJECT(row),"session",s);

     gtk_widget_set_focusable(row,FALSE);

     add_row_button(row,gtk_button_new_with_mnemonic(_("_Recover")),title,
		    session_dialog_recover_click);
     w = gtk_button_new_from_icon_name("user-trash-symbolic");
     gtk_widget_set_tooltip_text(w,_("Delete…"));
     gtk_accessible_update_property(GTK_ACCESSIBLE(w),
				    GTK_ACCESSIBLE_PROPERTY_LABEL,_("Delete…"),
				    -1);
     gtk_widget_add_css_class(w,"flat");
     add_row_button(row,w,title,session_dialog_delete_click);
     adw_preferences_group_add(sd->list,row);
}

static void session_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),session_dialog_get_type());
     G_OBJECT_CLASS(session_dialog_parent_class)->dispose(object);
}

static void session_dialog_class_init(SessionDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = session_dialog_dispose;
     GTK_WINDOW_CLASS(klass)->close_request = session_dialog_close_request;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/sessiondialog.ui");
     gtk_widget_class_bind_template_child(wc,SessionDialog,list);
     gtk_widget_class_bind_template_callback(wc,session_dialog_new_click);
     gtk_widget_class_bind_template_callback(wc,session_dialog_finish);
}

static void session_dialog_init(SessionDialog *sd)
{
     gtk_widget_init_template(GTK_WIDGET(sd));
}

void session_dialog(void)
{
     SessionDialog *sd = NULL;
     GList *l;
     struct session *s;

     /* The newest is last */
     for (l=g_list_last(session_list); l!=NULL; l=l->prev) {
	  s = l->data;
	  if (s->state == SESSION_RUNNING || s->state == SESSION_UNKNOWN)
	       continue;
	  if (sd == NULL) sd = g_object_new(session_dialog_get_type(),NULL);
	  session_dialog_add(sd,s);
     }
     if (sd == NULL) {
	  gtk_window_present(GTK_WINDOW(mainwindow_new()));
	  return;
     }
     /* The application would end now, because it doesn't know this window */
     g_application_hold(g_application_get_default());
     gtk_window_present(GTK_WINDOW(sd));
}
