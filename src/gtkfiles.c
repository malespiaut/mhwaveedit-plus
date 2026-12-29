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

/* Use the GtkFileChooserDialog */

static GtkFileChooser *get_filename_fc;

struct response {
     gboolean savemode;
     gboolean responded;
     gint r;
};

static void response(GtkDialog *dialog, gint arg1, gpointer user_data)
{
     struct response *sr = (struct response *)user_data;
     gchar *c;
     if (sr->savemode && arg1 == GTK_RESPONSE_ACCEPT) {
	  c = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
	  if (c != NULL && file_exists(c)) {
	       if (user_message(_("File already exists. Overwrite?"),
				UM_YESNOCANCEL) != MR_YES)
		    return;
	  }
     }
     sr->responded = TRUE;
     sr->r = arg1;
}

static gchar *get_filename_internal_get_name(void)
{
     gchar *c;
     c = gtk_file_chooser_get_filename(get_filename_fc);
     if (c == NULL) return g_strdup("");
     return c;
}

static void get_filename_internal_set_name(gchar *new_name)
{
     gchar *c,*d;
     c = g_filename_to_utf8(new_name,-1,NULL,NULL,NULL);
     gtk_file_chooser_set_filename(get_filename_fc,c);
     d = strrchr(c,'/');
     if (d != NULL && d[1] != 0)
	  gtk_file_chooser_set_current_name(get_filename_fc,d+1);
     g_free(c);
}

static gchar *get_filename_main(gchar *current_name, gchar *title_text, 
				gboolean savemode, 
				GtkFileChooserAction action, 
				gchar *geom_setting, GtkWidget *custom_widget)
{
     GtkWidget *w;
     GtkFileChooser *fc;
     gchar *c,*d;
     GtkAllocation all;
     struct response sr = { savemode, FALSE, 0 };
     if (current_name != NULL)
         c = g_filename_to_utf8(current_name,-1,NULL,NULL,NULL);
     else
         c = NULL;
     w = gtk_file_chooser_dialog_new(title_text,NULL,
				     action,
				     savemode?GTK_STOCK_SAVE_AS:GTK_STOCK_OPEN,
				     GTK_RESPONSE_ACCEPT,GTK_STOCK_CANCEL,
				     GTK_RESPONSE_CANCEL,NULL);
     fc = GTK_FILE_CHOOSER(w);
     get_filename_fc = fc;
     if (custom_widget != NULL)
	  gtk_file_chooser_set_extra_widget(fc, custom_widget);
     
     d = inifile_get(geom_setting,NULL);
     if (d!=NULL && !savemode && inifile_get_gboolean("useGeometry",FALSE) &&
	 !parse_geom(d,&all)) {
	  gtk_window_set_default_size(GTK_WINDOW(w),all.width,all.height);
	  gtk_widget_set_uposition(GTK_WIDGET(w),all.x,all.y);
     } else
	  gtk_window_set_position(GTK_WINDOW(w),GTK_WIN_POS_CENTER);
     gtk_window_set_modal(GTK_WINDOW(w),TRUE);

     if (c != NULL) {
	  if (c[0] == '/' &&
	      (action == GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER || 
	       file_is_directory(c))) {
	       gtk_file_chooser_set_current_folder(fc,c); 
	  } else {
	       gtk_file_chooser_set_filename(fc,c);
	       if (savemode) {
		    d = strrchr(c,'/');
		    if (d != NULL && d[1] != 0)
			 gtk_file_chooser_set_current_name(fc,d+1);
	       }
	       g_free(c);
	  }
     }
     gtk_signal_connect(GTK_OBJECT(fc),"response",GTK_SIGNAL_FUNC(response),
			&sr);
     gtk_widget_show(w);
     while (!sr.responded) mainloop(); 
     c = NULL;
     if (sr.r == GTK_RESPONSE_ACCEPT) 
	  c = gtk_file_chooser_get_filename(fc);
     if (sr.r != GTK_RESPONSE_DELETE_EVENT) {
	  if (!savemode && inifile_get_gboolean("useGeometry",FALSE)) {
	       d = get_geom(GTK_WINDOW(w));
	       inifile_set(geom_setting,d);
	       g_free(d);
	  }
	  gtk_widget_destroy(w);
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
     c = get_filename_internal_get_name();
     d = strrchr(c,'.');
     e = strrchr(c,'/');
     if (d != NULL && (e == NULL || e < d))
	  *d = 0;
     if (c[0] != 0 && (e == NULL || e[1] != 0)) {
	  /* printf("%s\n",c); */
	  f = g_strdup_printf("%s%s",c,new_extension);
	  get_filename_internal_set_name(f);
	  g_free(f);
     }
     g_free(c);
}
