/*
 * Copyright (C) 2004, Magnus Hjorth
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


/* This is the row at the bottom of each Mainwindow that shows the progress of an
 * operation, with a button to cancel it. It's hidden when there is no operation and
 * at the start of one. The layout is in statusbar.ui. */

#ifndef STATUSBAR_H_INCLUDED
#define STATUSBAR_H_INCLUDED

#include <gtk/gtk.h>
#include "coreui.h"

#define STATUSBAR(obj) G_TYPE_CHECK_INSTANCE_CAST(obj,status_bar_get_type(),StatusBar)
#define STATUSBAR_CLASS(klass) G_TYPE_CHECK_CLASS_CAST(klass,status_bar_get_type(),StatusBarClass)
#define IS_STATUSBAR(obj) G_TYPE_CHECK_INSTANCE_TYPE(obj,status_bar_get_type())

struct _StatusBar {
     GtkBox box;

     /* These are in statusbar.ui */
     GtkLabel *description,*percent;
     GtkProgressBar *progress_bar;

     gboolean active; /* TRUE during an operation, even if it isn't shown yet */
     gint64 start;
     guint timer; /* Shows the progress */
     off_t progress_cur,progress_max; /* Protected by the lock */
     gchar *new_description; /* Protected by the lock, usually NULL */
};

typedef struct {
     GtkBoxClass parent;

     void (*progress_begin)(StatusBar *bar);
     void (*progress_end)(StatusBar *bar);

} StatusBarClass;

GType status_bar_get_type(void);

/* Call this when the color of the progress bar has changed. */
void status_bar_update_color(void);

/* Causes future calls to status_bar_progress to return TRUE */
void status_bar_break_progress(StatusBar *sb);

#endif
