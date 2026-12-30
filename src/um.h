/*
 * Copyright (C) 2002 2003 2004 2005 2006, Magnus Hjorth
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


#ifndef UM_H_INCLUDED
#define UM_H_INCLUDED

#include <gtk/gtk.h>
#include "coreui.h"

/* Attaches a new dialog to the window that the user works in, and centers it 
 * there. Call this before the dialog is shown. */
void set_dialog_parent(GtkWindow *dialog);

/* Asks for a number. Returns TRUE if the user cancelled. */
gboolean user_input_float(gchar *label, gchar *title, gfloat defvalue, 
			  GtkWindow *below, gfloat *result);

/* Frees the event controller together with its widget. GTK 3 doesn't do that, 
 * in GTK 4 gtk_widget_add_controller() replaces this function. */
void give_controller(GtkWidget *widget, gpointer controller);

#endif
