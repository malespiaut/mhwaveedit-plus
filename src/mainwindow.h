/*
 * Copyright (C) 2002 2003 2004 2005 2006 2011 2012, Magnus Hjorth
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


#ifndef MAINWINDOW_H_INCLUDED
#define MAINWINDOW_H_INCLUDED

#include <gtk/gtk.h>
#include "chunkview.h"
#include "statusbar.h"
#include "listobject.h"

#define MAINWINDOW(obj) G_TYPE_CHECK_INSTANCE_CAST(obj,mainwindow_get_type(),Mainwindow)
#define MAINWINDOW_CLASS(class) G_TYPE_CHECK_CLASS_CAST(class,mainwindow_get_type(),MainwindowClass)
#define IS_MAINWINDOW(obj) G_TYPE_CHECK_INSTANCE_TYPE(obj,mainwindow_get_type())

#define MAINWINDOW_RECENT_MAX 20
#define MAINWINDOW_VZOOM_MAX 9999
#define MAINWINDOW_SCROLL_DELTA_RATIO 4
#define MAINWINDOW_NUDGE_DELTA_RATIO 8

typedef struct _Mainwindow {
     GtkApplicationWindow window;

     ChunkView *view;
     GtkAdjustment *view_adj,*zoom_adj,*vertical_zoom_adj,*speed_adj;
     gdouble zoom_pos; /* Position of zoom_adj for the current view */
     StatusBar *statusbar; 

     gboolean sensitive;
     GtkWidget *menubar,*toolbar;          
     GtkWidget *last_focus; /* Not a menu */

     GtkWidget *vzoom_icon,*vzoom_slider,*hzoom_icon,*hzoom_slider;
     GtkWidget *speed_icon,*speed_slider;
     GtkLabel *vzoom_label, *speed_label;
     gboolean show_labels;
     gboolean esc_pressed_flag;

     Document *doc;
     GCancellable *cancellable; /* Closes the open question */
     Chunk *discarded; /* The changes that need not be saved. Only compared. */

     gboolean loopmode,bouncemode;     
     gboolean followmode;
} Mainwindow;

typedef struct _MainwindowClass {
     GtkApplicationWindowClass parent;
} MainwindowClass;

extern ListObject *mainwindow_objects;

extern gboolean autoplay_mark_flag, varispeed_reset_flag;

GType mainwindow_get_type(void);

/* Must be called before the first window is created */
void mainwindow_register_shortcuts(GtkApplication *app);

/* Handler for the "window-removed" signal of the application */
void mainwindow_removed(GtkApplication *app, GtkWindow *window);

/* Closes the windows without asking to save. For the end of the program. */
void mainwindow_close_all(GtkApplication *app);

GtkWidget *mainwindow_new(void);
/* Shows a new window and loads the file in the worker thread. The window stays if that
 * fails. log adds the file to the recent ones. done is called at the end. */
void mainwindow_new_with_file(char *filename, gboolean log, DocumentLoaded done,
			      gpointer user_data);
GtkWidget *mainwindow_new_with_document(Document *d);

gboolean mainwindow_update_caches(void);

void mainwindow_update_texts(void);
void mainwindow_repaint_views(void);
void mainwindow_set_sensitive(Mainwindow *mw, gboolean sensitive);
void mainwindow_set_all_sensitive(gboolean active);
void mainwindow_set_speed_sensitive(gboolean s);

Mainwindow *mainwindow_playing_window(void);

#endif
