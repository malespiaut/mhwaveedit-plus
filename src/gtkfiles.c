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

#include <string.h>
#include "um.h"
#include "gtkfiles.h"
#include "efile.h"
#include "main.h"
#include "mainloop.h"
#include "inifile.h"
#include "gettext.h"

static GtkFileChooser *get_filename_fc;

struct response {
     gboolean savemode;
     gboolean responded;
     gint r;
};

static gchar *get_path(GtkFileChooser *fc)
{
     GFile *f = gtk_file_chooser_get_file(fc);
     gchar *c = f != NULL ? g_file_get_path(f) : NULL;
     g_clear_object(&f);
     return c;
}

static void set_path(GtkFileChooser *fc, gchar *path)
{
     GFile *f = g_file_new_for_path(path);
     gtk_file_chooser_set_file(fc,f,NULL);
     g_object_unref(f);
}

static void response(GtkDialog *dialog, gint arg1, gpointer user_data)
{
     struct response *sr = (struct response *)user_data;
     gchar *c;
     gboolean b;
     if (sr->savemode && arg1 == GTK_RESPONSE_ACCEPT) {
	  c = get_path(GTK_FILE_CHOOSER(dialog));
	  b = c != NULL && file_exists(c) &&
	       user_message(_("File already exists. Overwrite?"),
			    UM_YESNOCANCEL) != MR_YES;
	  g_free(c);
	  if (b) return;
     }
     sr->responded = TRUE;
     sr->r = arg1;
}

/* The name of a file that doesn't exist yet must be set separately. The 
 * functions for whole paths use the encoding of the file system, but the name 
 * is always UTF-8. */
static void set_save_filename(GtkFileChooser *fc, gchar *filename)
{
     gchar *c;
     set_path(fc,filename);
     c = g_filename_display_basename(filename);
     gtk_file_chooser_set_current_name(fc,c);
     g_free(c);
}

static gchar *get_filename_main(gchar *current_name, gchar *title_text, 
				gboolean savemode, 
				GtkFileChooserAction action, 
				gchar *geom_setting, GtkWidget *custom_widget)
{
     GtkWidget *w;
     GtkFileChooser *fc;
     GFile *f;
     gchar *c,*d;
     GtkAllocation all;
     struct response sr = { savemode, FALSE, 0 };
     w = gtk_file_chooser_dialog_new(title_text,NULL,
				     action,
				     savemode?C_("Stock label","Save _As"):
				     C_("Stock label","_Open"),
				     GTK_RESPONSE_ACCEPT,
				     C_("Stock label","_Cancel"),
				     GTK_RESPONSE_CANCEL,NULL);
     fc = GTK_FILE_CHOOSER(w);
     get_filename_fc = fc;
     if (custom_widget != NULL)
	  gtk_box_append(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(w))),
			 custom_widget);
     
     set_dialog_parent(GTK_WINDOW(w));
     d = inifile_get(geom_setting,NULL);
     if (d!=NULL && !savemode && inifile_get_gboolean("useGeometry",FALSE) &&
	 !parse_geom(d,&all)) {
	  gtk_window_set_default_size(GTK_WINDOW(w),all.width,all.height);
     }
     gtk_window_set_modal(GTK_WINDOW(w),TRUE);

     if (current_name != NULL) {
	  if (current_name[0] == '/' &&
	      (action == GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER || 
	       file_is_directory(current_name))) {
	       f = g_file_new_for_path(current_name);
	       gtk_file_chooser_set_current_folder(fc,f,NULL);
	       g_object_unref(f);
	  } else if (savemode && !g_str_has_suffix(current_name,"/"))
	       set_save_filename(fc,current_name);
	  else
	       set_path(fc,current_name);
     }
     g_signal_connect(fc,"response",G_CALLBACK(response),&sr);
     gtk_window_present(GTK_WINDOW(w));
     while (!sr.responded) mainloop(); 
     c = NULL;
     if (sr.r == GTK_RESPONSE_ACCEPT) 
	  c = get_path(fc);
     if (sr.r != GTK_RESPONSE_DELETE_EVENT) {
	  if (!savemode && inifile_get_gboolean("useGeometry",FALSE)) {
	       d = get_geom(GTK_WINDOW(w));
	       inifile_set(geom_setting,d);
	       g_free(d);
	  }
	  gtk_window_destroy(GTK_WINDOW(w));
     }
     if (c != NULL) cleanup_filename(c);
     return c;
}

gchar *get_filename(gchar *current_name, gchar *title_text,
		    gboolean savemode, GtkWidget *custom_widget)
{
     return get_filename_main(current_name,title_text,savemode,
			      savemode?GTK_FILE_CHOOSER_ACTION_SAVE:
			      GTK_FILE_CHOOSER_ACTION_OPEN,"fileGeometry",
			      custom_widget);
}

gchar *get_directory(gchar *current_name, gchar *title_text)
{
     return get_filename_main(current_name,title_text,FALSE,
			      GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
			      "dirGeometry",NULL);
}

void get_filename_modify_extension(gchar *new_extension)
{
     gchar *c,*d,*e,*f;
     c = get_path(get_filename_fc);
     if (c == NULL) return;
     d = strrchr(c,'.');
     e = strrchr(c,'/');
     if (d != NULL && (e == NULL || e < d))
	  *d = 0;
     if (c[0] != 0 && (e == NULL || e[1] != 0)) {
	  f = g_strdup_printf("%s%s",c,new_extension);
	  set_save_filename(get_filename_fc,f);
	  g_free(f);
     }
     g_free(c);
}
