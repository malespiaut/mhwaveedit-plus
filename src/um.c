/*
 * Copyright (C) 2002 2003 2004 2005 2006 2008 2011 2012, Magnus Hjorth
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

#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include "um.h"
#include "main.h"
#include "worker.h"
#include "gettext.h"

_Thread_local gboolean um_use_gtk = FALSE;

/* Output each line of msg with "mhWaveEdit: " in front of it. */
void console_message(const char *msg)
{
     char *b,*c,*d;
     b = c = g_strdup(msg);
     while (1) {
	  fputs(_("mhWaveEdit: "),stderr);
	  d = strchr(c,'\n');
	  if (d != NULL) *d = 0;
	  fputs(c,stderr);
	  fputs("\n",stderr);
	  if (d != NULL) c = d+1;
	  else break;
     }
     g_free(b);
}

void console_perror(const char *msg)
{
     fprintf(stderr,_("mhWaveEdit: %s: %s\n"),msg,strerror(errno));
}

void user_perror(const char *msg){
     char *d;
     d = g_strdup_printf("%s: %s",msg,strerror(errno));
     user_error(d);
     g_free(d);
}

GtkWindow *current_window(void)
{
     GtkWindow *w,*r = NULL,*modal = NULL;
     GListModel *list = gtk_window_get_toplevels(); /* The newest is last */
     guint i;
     /* If another program has the focus, use the newest window */
     for (i=0; i<g_list_model_get_n_items(list); i++) {
	  w = g_list_model_get_item(list,i);
	  g_object_unref(w); /* The list still has it */
	  if (!gtk_widget_get_visible(GTK_WIDGET(w))) continue;
	  if (gtk_window_get_modal(w)) modal = w;
	  if (r == NULL || !gtk_window_is_active(r)) r = w;
     }
     /* A modal window or a busy main window comes first */
     return modal != NULL ? modal : r;
}

void set_dialog_parent(GtkWindow *dialog)
{
     gtk_window_set_transient_for(dialog,current_window());
}

struct answer {
     UserAnswer cb;
     gpointer user_data;
};

/* The names of the MR_ values */
static const gchar *responses[] = { "ok", "yes", "no", "cancel" };

static void answered(GObject *dialog, GAsyncResult *res, gpointer user_data)
{
     struct answer *a = user_data;
     const gchar *c = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(dialog),
						     res);
     int i = MR_CANCEL;
     /* It's NULL if the program cancelled */
     if (c != NULL)
	  for (i=MR_OK; i<MR_CANCEL && strcmp(c,responses[i]) != 0; i++) { }
     a->cb(i,a->user_data);
     g_free(a);
}

AdwAlertDialog *ask_user(GtkWindow *parent, int type, const gchar *heading,
			 const gchar *msg, GtkWidget *extra, 
			 GCancellable *cancellable, UserAnswer cb,
			 gpointer user_data)
{
     AdwAlertDialog *d = ADW_ALERT_DIALOG(adw_alert_dialog_new(heading,msg));
     struct answer *a = g_malloc(sizeof(*a));
     a->cb = cb;
     a->user_data = user_data;
     if (type != UM_OK)
	  adw_alert_dialog_add_response(d,"cancel",
					C_("Stock label","_Cancel"));
     if (type == UM_YESNOCANCEL)
	  adw_alert_dialog_add_responses(d,"no",C_("Stock label","_No"),
					 "yes",C_("Stock label","_Yes"),NULL);
     else
	  adw_alert_dialog_add_response(d,"ok",_("_OK"));
     adw_alert_dialog_set_close_response(d,type == UM_OK ? "ok" : "cancel");
     if (type == UM_YESNOCANCEL)
	  adw_alert_dialog_set_default_response(d,"yes");
     else /* A warning is only confirmed on purpose */
	  adw_alert_dialog_set_default_response
	       (d,type == UM_OKCANCEL && extra == NULL ? "cancel" : "ok");
     /* With only one line of text, libadwaita 1.10 makes the dialog 2 pixels too 
      * low and writes a warning. Any child gives it enough height. */
     if (extra == NULL) extra = gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
     adw_alert_dialog_set_extra_child(d,extra);
     if (heading == NULL) /* The name of the dialog for screen readers */
	  gtk_accessible_update_property
	       (GTK_ACCESSIBLE(d),GTK_ACCESSIBLE_PROPERTY_LABEL,
		type == UM_OK ? _("Message") : _("Question"),-1);
     /* The question is inside the window, which can be behind others */
     if (parent != NULL && gtk_widget_get_visible(GTK_WIDGET(parent)))
	  gtk_window_present(parent);
     adw_alert_dialog_choose(d,(GtkWidget *)parent,cancellable,answered,a);
     return d;
}

struct message_data {
     char *msg;
     int type;
};

static void show_user_message(gpointer question, GCancellable *cancellable,
			      gpointer user_data)
{
     struct message_data *m = user_data;
     ask_user(current_window(),m->type,NULL,m->msg,NULL,cancellable,
	      worker_answer,question);
}

int user_message(char *msg, int type)
{
     struct message_data m = { msg, type };
     if (um_use_gtk && worker_is_current())
	  return worker_ask(show_user_message,&m);
     /* The main thread can't wait for an answer */
     g_assert(type == UM_OK);
     tell_user(NULL,msg);
     return MR_OK;
}

void user_info(char *msg)
{
     user_message(msg,UM_OK);
}

void user_error(char *msg)
{
     user_message(msg,UM_OK);
}

void user_warning(char *msg)
{
     user_message(msg,UM_OK);
}

struct message {
     GtkWidget *widget;
     gchar *msg;
};

/* The messages that the user hasn't closed yet */
static GSList *messages = NULL;
static gboolean quit_later = FALSE;

static void message_closed(int answer, gpointer user_data)
{
     struct message *m = user_data;
     messages = g_slist_remove(messages,m);
     g_free(m->msg);
     g_free(m);
     if (quit_later && messages == NULL)
	  g_application_quit(g_application_get_default());
}

void quit_after_messages(void)
{
     GApplication *app = g_application_get_default();
     if (messages == NULL)
	  g_application_quit(app);
     else {
	  /* It would end without any windows */
	  quit_later = TRUE;
	  g_application_hold(app);
     }
}

static gboolean show_message(gpointer user_data)
{
     struct message *m = user_data;
     GtkWindow *w = current_window();
     if (m->widget != NULL && gtk_widget_get_mapped(m->widget))
	  w = GTK_WINDOW(gtk_widget_get_root(m->widget));
     g_clear_object(&m->widget);
     ask_user(w,UM_OK,NULL,m->msg,NULL,NULL,message_closed,m);
     return FALSE;
}

void tell_user(gpointer widget, const gchar *msg)
{
     struct message *m;
     GSList *l;
     if (!um_use_gtk) {
	  console_message(msg);
	  return;
     }
     /* Drawing a file that can't be read reports the same error again and again */
     for (l=messages; l!=NULL; l=l->next)
	  if (!strcmp(((struct message *)l->data)->msg,msg)) return;
     m = g_malloc(sizeof(*m));
     m->widget = widget != NULL ? g_object_ref(widget) : NULL;
     m->msg = g_strdup(msg);
     messages = g_slist_append(messages,m);
     /* The caller may be about to show or close its window */
     g_idle_add(show_message,m);
}

void popup_error(char *msg)
{
     tell_user(NULL,msg);
}

/* A list for the rows of a question */
static GtkWidget *question_group(GtkWidget *row, const gchar *title)
{
     GtkWidget *w = adw_preferences_group_new();
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),title);
     adw_preferences_group_add(ADW_PREFERENCES_GROUP(w),row);
     return w;
}

struct number {
     GtkWidget *entry;
     NumberAnswer cb;
     gpointer user_data;
};

static gboolean parse_number(GtkWidget *entry, gdouble *result)
{
     gchar *d;
     errno = 0;
     *result = strtod(gtk_editable_get_text(GTK_EDITABLE(entry)),&d);
     return errno == 0 && *d == 0 && isfinite(*result);
}

static void number_changed(GtkWidget *entry, AdwAlertDialog *dialog)
{
     gdouble f;
     gboolean b = parse_number(entry,&f);
     adw_alert_dialog_set_response_enabled(dialog,"ok",b);
     if (b) gtk_widget_remove_css_class(entry,"error");
     else gtk_widget_add_css_class(entry,"error");
     gtk_accessible_update_state(GTK_ACCESSIBLE(entry),
				 GTK_ACCESSIBLE_STATE_INVALID,
				 b ? GTK_ACCESSIBLE_INVALID_FALSE :
				 GTK_ACCESSIBLE_INVALID_TRUE,-1);
}

static void number_answered(int answer, gpointer user_data)
{
     struct number *n = user_data;
     gdouble f;
     n->cb(answer == MR_OK && parse_number(n->entry,&f) ? &f : NULL,
	   n->user_data);
     g_object_unref(n->entry);
     g_free(n);
}

void ask_number(GtkWindow *parent, const gchar *label, const gchar *title,
		const gchar *ok_label, gfloat defvalue, 
		GCancellable *cancellable, NumberAnswer cb, gpointer user_data)
{
     AdwAlertDialog *d;
     struct number *n = g_malloc(sizeof(*n));
     gchar c[128];
     n->entry = g_object_ref_sink(adw_entry_row_new());
     n->cb = cb;
     n->user_data = user_data;
     format_float(defvalue,c,sizeof(c));
     gtk_editable_set_text(GTK_EDITABLE(n->entry),c);
     adw_entry_row_set_activates_default(ADW_ENTRY_ROW(n->entry),TRUE);
     d = ask_user(parent,UM_OKCANCEL,title,NULL,question_group(n->entry,label),
		  cancellable,number_answered,n);
     adw_alert_dialog_set_response_label(d,"ok",ok_label);
     adw_dialog_set_focus(ADW_DIALOG(d),n->entry);
     g_signal_connect_object(n->entry,"changed",G_CALLBACK(number_changed),d,
			     0);
}

struct choice {
     gchar **choices,*title,*text;
     guint def;
     gpointer question;
     GtkWidget *row;
     int result;
};

static void choice_answered(int answer, gpointer user_data)
{
     struct choice *c = user_data;
     c->result = answer == MR_OK ? 
	  (int)adw_combo_row_get_selected(ADW_COMBO_ROW(c->row)) : -1;
     g_object_unref(c->row);
     worker_answer(answer,c->question);
}

static void show_choice(gpointer question, GCancellable *cancellable,
			gpointer user_data)
{
     struct choice *c = user_data;
     GtkStringList *l = gtk_string_list_new((const char **)c->choices);
     AdwAlertDialog *d;
     c->question = question;
     c->row = g_object_ref_sink(adw_combo_row_new());
     adw_combo_row_set_use_subtitle(ADW_COMBO_ROW(c->row),TRUE);
     adw_combo_row_set_model(ADW_COMBO_ROW(c->row),G_LIST_MODEL(l));
     g_object_unref(l);
     adw_combo_row_set_selected(ADW_COMBO_ROW(c->row),c->def);
     d = ask_user(current_window(),UM_OKCANCEL,c->title,c->text,
		  question_group(c->row,_("File Type")),cancellable,
		  choice_answered,c);
     adw_alert_dialog_set_response_label(d,"ok",_("_Save"));
     adw_dialog_set_focus(ADW_DIALOG(d),c->row);
}

gint user_choice(gchar **choices, guint def, gchar *windowtitle, 
		 gchar *windowtext)
{
     struct choice c = { choices, windowtitle, windowtext, def };
     c.result = -1; /* If the program ends before it was shown */
     worker_ask(show_choice,&c);
     return c.result;
}
