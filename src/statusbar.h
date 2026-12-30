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


/* This is the status bar that is at the bottom of each
 * Mainwindow. During normal editing, it displays cursor position, view
 * start and endpoint and selection start/end. It can be switch into
 * progress mode, then it displays a progress bar with a string over
 * it. The labels are its children. 
 */

#ifndef STATUSBAR_H_INCLUDED
#define STATUSBAR_H_INCLUDED

#include <gtk/gtk.h>
#include "coreui.h"

#define STATUSBAR(obj) G_TYPE_CHECK_INSTANCE_CAST(obj,status_bar_get_type(),StatusBar)
#define STATUSBAR_CLASS(klass) G_TYPE_CHECK_CLASS_CAST(klass,status_bar_get_type(),StatusBarClass)
#define IS_STATUSBAR(obj) G_TYPE_CHECK_INSTANCE_TYPE(obj,status_bar_get_type())

struct _StatusBar {
     GtkWidget widget;

     /* This flag decides whether we're in regular mode (0),  progress
      * mode (1), or newly started (2). */
     gint mode;

     /* Used in newly started mode: */
     GtkLabel *fresh_label;

     /* These are used in progress mode: */
     GtkProgressBar *progress_bar;
     GtkLabel *progress_label;
     off_t progress_cur,progress_max; 
     guint bar_width; /* Progress bar width in pixels. */
     gboolean progress_break;

     /* These are used in regular mode: */
     GtkBox *info_box; /* Contains the labels */
     GtkLabel *cursor,*view,*sel;
     off_t cur,vs,ve,ss,se,max;
     gboolean rolling;
};

typedef struct {
     GtkWidgetClass widget_class;
     
     void (*progress_begin)(StatusBar *bar);
     void (*progress_end)(StatusBar *bar);

} StatusBarClass;

/* Global variable that decides whether the cursor position text
 * should update while playing. */
extern gboolean status_bar_roll_cursor;

GType status_bar_get_type(void);
GtkWidget *status_bar_new(void);

/* Reset the status bar to the original condition ("no file loaded") */
void status_bar_reset(StatusBar *sb);

/* Set the information shown during regular editing. This will switch
   the status bar into regular mode. */
void status_bar_set_info(StatusBar *sb, off_t cursorpos, gboolean is_rolling,
			 off_t viewstart, off_t viewend, off_t selstart, 
			 off_t selend, off_t samplerate, off_t maxvalue);

/* Call this when the color of the progress bar has changed. */
void status_bar_update_color(void);

/* Causes future calls to status_bar_progress to return TRUE */
void status_bar_break_progress(StatusBar *sb);

/* Returns the number of status bars in progress mode */
int status_bar_progress_count(void);

#endif
