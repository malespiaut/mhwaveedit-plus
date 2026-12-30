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

/* File selection dialogs */

#ifndef GTKFILES_H_INCLUDED
#define GTKFILES_H_INCLUDED

#include <gtk/gtk.h>

/* Gets NULL if the user cancelled. The name is freed after the call. */
typedef void (*FilenameAnswer)(gchar *filename, gpointer user_data);

/* These return at once and the dialog blocks its parent. The dialog is the one 
 * of the desktop (from the file chooser portal) or else the one built into GTK. 
 * With savemode, both ask before an existing file is chosen. current_name can be 
 * a file, a folder or NULL. */
void get_filename(GtkWindow *parent, const gchar *current_name, 
		  const gchar *title_text, gboolean savemode, 
		  GCancellable *cancellable, FilenameAnswer cb, 
		  gpointer user_data);
void get_directory(GtkWindow *parent, const gchar *current_name, 
		   const gchar *title_text, FilenameAnswer cb, 
		   gpointer user_data);

#endif
