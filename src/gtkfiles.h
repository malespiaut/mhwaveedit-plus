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

/* Meant to be called from signal handlers when inside get_filename */
void get_filename_modify_extension(gchar *new_extension);
gchar *get_filename(gchar *current_name, gchar *title_text,
		    gboolean savemode, GtkWidget *custom_widget);
gchar *get_directory(gchar *current_name, gchar *title_text);

#endif
