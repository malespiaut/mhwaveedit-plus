/*
 * Copyright (C) 2002 2003 2004 2005 2006 2007 2008 2009 2010, Magnus Hjorth
 * Copyright (C) 2011 2012, Magnus Hjorth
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

/* This contains the main procedure and some useful GUI procedures. */

#ifndef MAIN_H_INCLUDED
#define MAIN_H_INCLUDED

#include <gtk/gtk.h>
#include "util.h"

extern gboolean quality_mode;



/* Various functions */

void launch_mixer(void);

GtkLabel *attach_label(gchar *text, GtkWidget *grid, guint y, guint x);

/* Space at the left and right (x) and above and below (y) of a widget */
void set_margins(GtkWidget *w, gint x, gint y);

/* Returns the popover (menu or list of a combo box) that has the keyboard focus
 * in the window of w, or NULL */
GtkWidget *focused_popover(GtkWidget *w);

/* Makes a key of the whole window click the button */
void add_button_key(GtkWidget *button, guint key);

/* Box for the buttons at the bottom of a dialog. They get the same width. */
GtkWidget *button_row_new(void);

enum Color { 
     BLACK=0, WHITE, BACKGROUND, WAVE1, WAVE2, CURSOR, MARK, SELECTION, 
     PROGRESS, BARS, BUFPOS, LAST_COLOR
};

#define FIRST_CUSTOM_COLOR BACKGROUND
#define CUSTOM_COLOR_COUNT (LAST_COLOR-FIRST_CUSTOM_COLOR)

extern gchar *color_names[];
extern gchar *color_inifile_entry[];

GdkRGBA *get_color(enum Color c);
void set_source_color(cairo_t *cr, enum Color c);

/* Is white easier to see on the background of the view than black? */
gboolean background_is_dark(void);

/* The CUSTOM_COLOR_COUNT colors that the user has chosen. An alpha of 0 means the 
 * default color, which follows the light or dark mode. NULL sets the saved ones. */
void set_custom_colors(GdkRGBA *c);
void get_custom_colors(GdkRGBA *c);
void save_colors(void);

/* Geometry stack functions */
GSList *geometry_stack_from_inifile(gchar *ininame);
void geometry_stack_save_to_inifile(gchar *ininame, GSList *stack);

/* Returns TRUE on success */
gboolean geometry_stack_pop(GSList **stackp, gchar **extra, GtkWindow *wnd);
void geometry_stack_push(GtkWindow *w, gchar *extra, GSList **stackp);


#endif
