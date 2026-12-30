/*
 * Copyright (C) 2002 2003 2004 2005 2006 2011, Magnus Hjorth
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

#include "gtkfiles.h"
#include "efile.h"
#include "gettext.h"

struct answer {
     GFile *(*finish)(GtkFileDialog *dialog, GAsyncResult *res, 
		      GError **error);
     FilenameAnswer cb;
     gpointer user_data;
};

static void answered(GObject *dialog, GAsyncResult *res, gpointer user_data)
{
     struct answer *a = user_data;
     /* An error means that no file was chosen */
     GFile *f = a->finish(GTK_FILE_DIALOG(dialog),res,NULL);
     gchar *c = f != NULL ? g_file_get_path(f) : NULL;
     if (c != NULL) cleanup_filename(c);
     a->cb(c,a->user_data);
     g_free(c);
     g_clear_object(&f);
     g_free(a);
}

static GtkFileDialog *new_dialog(const gchar *current_name, 
				 const gchar *title_text, gboolean folder)
{
     GtkFileDialog *d = gtk_file_dialog_new();
     GFile *f;
     gtk_file_dialog_set_title(d,title_text);
     if (current_name == NULL || current_name[0] == 0) return d;
     f = g_file_new_for_path(current_name);
     if (folder || g_str_has_suffix(current_name,"/") || 
	 file_is_directory((gchar *)current_name))
	  gtk_file_dialog_set_initial_folder(d,f);
     else
	  gtk_file_dialog_set_initial_file(d,f);
     g_object_unref(f);
     return d;
}

void get_filename(GtkWindow *parent, const gchar *current_name, 
		  const gchar *title_text, gboolean savemode, 
		  GCancellable *cancellable, FilenameAnswer cb, 
		  gpointer user_data)
{
     GtkFileDialog *d = new_dialog(current_name,title_text,FALSE);
     struct answer *a = g_malloc(sizeof(*a));
     a->cb = cb;
     a->user_data = user_data;
     if (savemode) {
	  a->finish = gtk_file_dialog_save_finish;
	  gtk_file_dialog_set_accept_label(d,C_("Stock label","Save _As"));
	  gtk_file_dialog_save(d,parent,cancellable,answered,a);
     } else {
	  a->finish = gtk_file_dialog_open_finish;
	  gtk_file_dialog_set_accept_label(d,C_("Stock label","_Open"));
	  gtk_file_dialog_open(d,parent,cancellable,answered,a);
     }
     g_object_unref(d);
}

void get_directory(GtkWindow *parent, const gchar *current_name, 
		   const gchar *title_text, FilenameAnswer cb, 
		   gpointer user_data)
{
     GtkFileDialog *d = new_dialog(current_name,title_text,TRUE);
     struct answer *a = g_malloc(sizeof(*a));
     a->finish = gtk_file_dialog_select_folder_finish;
     a->cb = cb;
     a->user_data = user_data;
     gtk_file_dialog_set_accept_label(d,C_("Stock label","_Open"));
     gtk_file_dialog_select_folder(d,parent,NULL,answered,a);
     g_object_unref(d);
}
