/*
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


/* This is a list of text rows, where at most one row is selected. Each row has
 * a data pointer for the caller. It's a simple subclass of GtkListBox, so that
 * only this file depends on that widget.
 *
 * Signal "selection_changed": the user or the program selected a row, or the
 * selected row was removed. It is also sent, once more, when the user clicks
 * on a row, even if it was already selected. It's not sent when the selected
 * row is moved. */


#ifndef TEXTLIST_H_INCLUDED
#define TEXTLIST_H_INCLUDED

#include <gtk/gtk.h>

#define TEXT_LIST(obj) G_TYPE_CHECK_INSTANCE_CAST(obj,text_list_get_type(),TextList)
#define TEXT_LIST_CLASS(klass) G_TYPE_CHECK_CLASS_CAST(klass,text_list_get_type(),TextListClass)
#define IS_TEXT_LIST(obj) G_TYPE_CHECK_INSTANCE_TYPE(obj,text_list_get_type())

typedef struct {
     GtkListBox parent;
     gboolean scroll_to_selected,had_focus;
} TextList;

typedef struct {
     GtkListBoxClass parent_class;
     void (*selection_changed)(TextList *obj);
} TextListClass;

GType text_list_get_type(void);
GtkWidget *text_list_new(void);

/* The data is not freed by the list */
void text_list_append(TextList *list, const gchar *text, gpointer data);
void text_list_remove(TextList *list, int index);
void text_list_clear(TextList *list);
/* Does nothing if there is no row at one of the positions */
void text_list_move(TextList *list, int from, int to);
/* Shows a square with this color before the text */
void text_list_set_color(TextList *list, int index, const GdkColor *color);

/* Returns NULL if the row doesn't exist */
gpointer text_list_get_data(TextList *list, int index);

/* Returns -1 if no row is selected */
int text_list_selected_index(TextList *list);
/* Also scrolls to the row */
void text_list_set_selection(TextList *list, int index);
/* Returns the row of a button_press_event in the list, or -1 */
int text_list_event_index(TextList *list, GdkEventButton *event);

#endif
