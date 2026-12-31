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

#include <adwaita.h>
#include "coreui.h"

/* The window that the user works in, for a new dialog */
GtkWindow *current_window(void);

/* Attaches a new dialog to the window that the user works in, and centers it 
 * there. Call this before the dialog is shown. */
void set_dialog_parent(GtkWindow *dialog);

/* The functions below return at once and the dialog blocks its parent. The 
 * callback runs exactly once, unless the program ends first. Closing the dialog 
 * or cancelling the GCancellable counts as Cancel (OK if there is only OK). */

/* Gets one of the MR_ values */
typedef void (*UserAnswer)(int answer, gpointer user_data);
/* Gets NULL if the user cancelled */
typedef void (*NumberAnswer)(const gdouble *value, gpointer user_data);

/* Shows a message with the buttons for one of the UM_ types. heading, extra (a
 * widget below the message) and cancellable can be NULL. Return chooses Yes, or
 * Cancel for UM_OKCANCEL unless there is an extra widget. */
AdwAlertDialog *ask_user(GtkWindow *parent, int type, const gchar *heading,
			 const gchar *msg, GtkWidget *extra, 
			 GCancellable *cancellable, UserAnswer cb,
			 gpointer user_data);

/* Shows a message that needs no answer above the window of the widget. If the
 * widget is NULL or its window gets closed now, a suitable window is chosen. Does
 * nothing if the user hasn't closed the same message yet. */
void tell_user(gpointer widget, const gchar *msg);

/* Ends the program after the user has closed the messages from tell_user(). For use
 * when the last window is gone. */
void quit_after_messages(void);

/* ok_label is the label of the button that accepts the number */
void ask_number(GtkWindow *parent, const gchar *label, const gchar *title,
		const gchar *ok_label, gfloat defvalue, 
		GCancellable *cancellable, NumberAnswer cb, gpointer user_data);

#endif
