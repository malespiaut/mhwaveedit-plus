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

#include <adwaita.h>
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
     AdwApplicationWindow window;

     /* These are in mainwindow.ui */
     AdwWindowTitle *title;
     AdwSplitButton *open_button,*paste_button;
     GtkMenuButton *selection_button,*cursor_button,*view_button,*effects_button;
     GMenu *main_menu,*more_menu,*most_menu;
     GtkStack *stack;
     AdwToastOverlay *toasts;
     GtkWidget *edit_tools,*empty_page,*transport;
     ChunkView *view;
     GtkAdjustment *view_adj,*zoom_adj,*vertical_zoom_adj,*speed_adj;
     GtkWidget *hzoom_box,*vzoom_box,*speed_box;
     GtkWidget *hzoom_slider,*vzoom_slider,*speed_slider;
     GtkLabel *hzoom_label,*vzoom_label,*speed_label;
     GtkLabel *cursor_label,*sel_label,*view_label;
     StatusBar *statusbar; 

     gdouble zoom_pos; /* Position of zoom_adj for the current view */
     off_t shown_max; /* The labels are wide enough for this time */
     off_t shown_cursor;
     gboolean shown_rolling;

     gboolean sensitive; /* FALSE during an operation */
     gboolean can_record;

     Document *doc;
     GCancellable *cancellable; /* Closes the open question */
     Chunk *discarded; /* The changes that need not be saved. Only compared. */

     gboolean loopmode,bouncemode;     
     gboolean followmode;
} Mainwindow;

typedef struct _MainwindowClass {
     AdwApplicationWindowClass parent;
} MainwindowClass;

extern ListObject *mainwindow_objects;

extern gboolean autoplay_mark_flag, varispeed_reset_flag;

/* Global variable that decides whether the cursor position text
 * should update while playing. */
extern gboolean status_bar_roll_cursor;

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

/* Call this after a change of settings that the open windows show */
void mainwindow_settings_changed(void);
/* The same for how the waveform is read */
void mainwindow_reload_views(void);
/* The same for how the sound driver can record */
void mainwindow_input_changed(void);
void mainwindow_repaint_views(void);

/* Checks that every command is in a menu or on a button. Returns TRUE if not. */
gboolean mainwindow_selftest(void);

#endif
