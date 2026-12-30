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
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <gtk/gtk.h>
#include "um.h"
#include "textlist.h"
#include "main.h"
#include "mainloop.h"
#include "gettext.h"

gboolean um_use_gtk = FALSE;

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

static GtkWindow *current_window(void)
{
     GtkWidget *w;
     GtkWindow *r = NULL;
     GList *l,*list;
     /* If another program has the focus, use the newest window */
     list = gtk_window_list_toplevels();
     for (l=list; l!=NULL; l=l->next) {
	  if (!gtk_widget_get_visible(l->data) ||
	      gtk_window_get_window_type(l->data) != GTK_WINDOW_TOPLEVEL) 
	       continue;
	  r = l->data;
	  if (gtk_window_is_active(r)) break;
     }
     g_list_free(list);
     /* A modal window or a busy main window comes first. It doesn't block 
      * windows that have a group of their own. */
     w = gtk_grab_get_current();
     if (w == NULL || r == NULL || gtk_window_has_group(r)) return r;
     w = gtk_widget_get_toplevel(w);
     if (GTK_IS_WINDOW(w) && gtk_widget_get_visible(w) &&
	 gtk_window_get_window_type(GTK_WINDOW(w)) == GTK_WINDOW_TOPLEVEL)
	  return GTK_WINDOW(w);
     return r;
}

void set_dialog_parent(GtkWindow *dialog)
{
     GtkWindow *parent = current_window();
     gtk_window_set_transient_for(dialog,parent);
     gtk_window_set_position(dialog,parent != NULL ? 
			     GTK_WIN_POS_CENTER_ON_PARENT : GTK_WIN_POS_CENTER);
}

static void response(GtkDialog *dialog, gint arg1, gpointer user_data)
{
     *((gint *)user_data) = arg1;
}

/* Returns the GTK_RESPONSE_ value. After GTK_RESPONSE_DELETE_EVENT the dialog 
 * is gone, otherwise the caller must destroy it. */
static gint run_dialog(GtkWidget *w)
{
     gint r = 0; /* The GTK_RESPONSE_ values are negative */
     gulong id;
     g_object_ref(w);
     id = g_signal_connect(w,"response",G_CALLBACK(response),&r);
     gtk_widget_show(w);
     while (r == 0) mainloop();
     if (r != GTK_RESPONSE_DELETE_EVENT) g_signal_handler_disconnect(w,id);
     g_object_unref(w);
     return r;
}

static int showdlg(GtkMessageType mt, GtkButtonsType bt, char *msg, 
		   gboolean block)
{
     GtkWidget *w;
     gint r;
     g_assert(block || bt == GTK_BUTTONS_OK);
     if (!um_use_gtk) {
	  g_assert(bt == GTK_BUTTONS_OK);
	  console_message(msg);
	  return MR_OK;
     }
     w = gtk_message_dialog_new(NULL,GTK_DIALOG_MODAL,mt,bt,"%s",msg);
     if (bt == GTK_BUTTONS_NONE)
	  gtk_dialog_add_buttons(GTK_DIALOG(w),
				 C_("Stock label","_Yes"),GTK_RESPONSE_YES,
				 C_("Stock label","_No"),GTK_RESPONSE_NO,
				 C_("Stock label","_Cancel"),
				 GTK_RESPONSE_CANCEL,NULL);
     set_dialog_parent(GTK_WINDOW(w));
     if (!block) {
	  g_signal_connect(w,"response",G_CALLBACK(gtk_widget_destroy),NULL);
	  gtk_widget_show(w);
	  return MR_OK;
     }
     r = run_dialog(w);
     if (r != GTK_RESPONSE_DELETE_EVENT) gtk_widget_destroy(w);
     if (r == GTK_RESPONSE_OK) return MR_OK;
     if (r == GTK_RESPONSE_CANCEL) return MR_CANCEL;
     if (r == GTK_RESPONSE_YES) return MR_YES;
     if (r == GTK_RESPONSE_NO) return MR_NO;
     if (bt == GTK_BUTTONS_OK) return MR_OK;
     return MR_CANCEL;
}

int user_message(char *msg, int type)
{
     if (type == UM_YESNOCANCEL)
	  return showdlg(GTK_MESSAGE_QUESTION,GTK_BUTTONS_NONE,msg,TRUE);
     if (type == UM_OKCANCEL)
	  return showdlg(GTK_MESSAGE_WARNING,GTK_BUTTONS_OK_CANCEL,msg,TRUE);
     return showdlg(GTK_MESSAGE_INFO,GTK_BUTTONS_OK,msg,TRUE);     
}

void user_info(char *msg)
{
     showdlg(GTK_MESSAGE_INFO,GTK_BUTTONS_OK,msg,TRUE);
}

void user_error(char *msg)
{
     showdlg(GTK_MESSAGE_ERROR,GTK_BUTTONS_OK,msg,TRUE);
}

void popup_error(char *msg)
{
     showdlg(GTK_MESSAGE_ERROR,GTK_BUTTONS_OK,msg,FALSE);
}

void user_warning(char *msg)
{
     showdlg(GTK_MESSAGE_WARNING,GTK_BUTTONS_OK,msg,TRUE);
}

gboolean user_input_float(gchar *label, gchar *title, gfloat defvalue, 
			  GtkWindow *below, gfloat *result)
{
     GtkWidget *w,*a,*ent;
     GtkBox *b;
     gchar c[128],*d;
     gfloat f = 0.0;
     gint r;
     w = gtk_dialog_new_with_buttons(title,below,GTK_DIALOG_MODAL,
				     _("OK"),GTK_RESPONSE_OK,
				     _("Cancel"),GTK_RESPONSE_CANCEL,NULL);
     gtk_dialog_set_default_response(GTK_DIALOG(w),GTK_RESPONSE_OK);
     b = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(w)));
     set_margins(GTK_WIDGET(b),5,5);
     a = gtk_label_new(label);
     gtk_widget_show(a);
     gtk_label_set_xalign(GTK_LABEL(a),0);
     set_margins(a,0,3);
     gtk_box_pack_start(b,a,FALSE,FALSE,0);
     ent = gtk_entry_new();
     gtk_widget_show(ent);
     format_float(defvalue,c,sizeof(c));
     gtk_entry_set_text(GTK_ENTRY(ent),c);
     gtk_entry_set_activates_default(GTK_ENTRY(ent),TRUE);
     set_margins(ent,0,3);
     gtk_box_pack_start(b,ent,FALSE,FALSE,0);
     do {
	  r = run_dialog(w);
	  if (r == GTK_RESPONSE_DELETE_EVENT) return TRUE;
	  errno = 0;
	  f = (gfloat)strtod(gtk_entry_get_text(GTK_ENTRY(ent)),&d);
     } while (r == GTK_RESPONSE_OK && (errno != 0 || *d != 0));
     gtk_widget_destroy(w);
     if (r != GTK_RESPONSE_OK) return TRUE;
     *result = f;
     return FALSE;     
}

gint user_choice(gchar **choices, guint def, gchar *windowtitle, 
		 gchar *windowtext)
{
     GtkWidget *w,*a,*list;
     GtkBox *b;
     gint i,r;
     w = gtk_dialog_new_with_buttons(windowtitle,NULL,GTK_DIALOG_MODAL,
				     _("OK"),GTK_RESPONSE_OK,
				     _("Cancel"),GTK_RESPONSE_CANCEL,NULL);
     set_dialog_parent(GTK_WINDOW(w));
     gtk_dialog_set_default_response(GTK_DIALOG(w),GTK_RESPONSE_OK);
     b = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(w)));
     set_margins(GTK_WIDGET(b),5,5);
     a = gtk_label_new(windowtext);
     gtk_widget_show(a);
     gtk_label_set_line_wrap(GTK_LABEL(a),TRUE);
     gtk_label_set_max_width_chars(GTK_LABEL(a),60);
     set_margins(a,0,3);
     gtk_box_pack_start(b,a,FALSE,FALSE,0);
     a = gtk_scrolled_window_new(NULL,NULL);
     gtk_widget_show(a);
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(a),
				    GTK_POLICY_NEVER,
				    GTK_POLICY_AUTOMATIC);
     gtk_widget_set_size_request(a,-1,300);
     gtk_widget_set_vexpand(a,TRUE);
     set_margins(a,0,3);
     gtk_box_pack_start(b,a,FALSE,TRUE,0);
     gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(a),GTK_SHADOW_IN);
     list = text_list_new();
     for (i=0; choices[i]!=NULL; i++)
	  text_list_append(TEXT_LIST(list),choices[i],NULL);
     text_list_set_selection(TEXT_LIST(list),def);
     gtk_container_add(GTK_CONTAINER(a),list);

     r = run_dialog(w);
     if (r == GTK_RESPONSE_DELETE_EVENT) return -1;
     i = text_list_selected_index(TEXT_LIST(list));
     gtk_widget_destroy(w);
     return r == GTK_RESPONSE_OK ? i : -1;
}

void give_controller(GtkWidget *widget, gpointer controller)
{
     g_object_weak_ref(G_OBJECT(widget),(GWeakNotify)g_object_unref,controller);
}
