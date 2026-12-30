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


#include <config.h>

#include "textlist.h"

enum { CHANGED_SIGNAL, LAST_SIGNAL };
static guint text_list_signals[LAST_SIGNAL] = { 0 };

G_DEFINE_TYPE(TextList,text_list,GTK_TYPE_WIDGET)

static GtkListBoxRow *get_row(TextList *list, int index)
{
     /* A negative index would mean the last row */
     return index < 0 ? NULL :
	  gtk_list_box_get_row_at_index(list->box,index);
}

static gboolean has_focus(TextList *list)
{
     return gtk_widget_get_focus_child(GTK_WIDGET(list->box)) != NULL;
}

static void text_list_dispose(GObject *object)
{
     TextList *list = TEXT_LIST(object);
     if (list->box != NULL) {
	  /* The owner still wants to know the last selection */
	  g_signal_handlers_disconnect_by_data(list->box,list);
	  gtk_widget_unparent(GTK_WIDGET(list->box));
     }
     list->box = NULL;
     G_OBJECT_CLASS(text_list_parent_class)->dispose(object);
}

static void text_list_measure(GtkWidget *widget, GtkOrientation orientation,
			      int for_size, int *minimum, int *natural, 
			      int *minimum_baseline, int *natural_baseline)
{
     gtk_widget_measure(GTK_WIDGET(TEXT_LIST(widget)->box),orientation,
			for_size,minimum,natural,NULL,NULL);
}

static GtkAdjustment *get_adjustment(TextList *list)
{
     GtkWidget *w = gtk_widget_get_ancestor(GTK_WIDGET(list),
					    GTK_TYPE_SCROLLED_WINDOW);
     return w == NULL ? NULL :
	  gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(w));
}

static gboolean scroll_idle(gpointer user_data)
{
     TextList *list = TEXT_LIST(user_data);
     GtkAdjustment *adj = get_adjustment(list);
     GtkListBoxRow *row = NULL;
     graphene_rect_t r;
     if (list->box != NULL) row = gtk_list_box_get_selected_row(list->box);
     if (adj != NULL && row != NULL &&
	 gtk_widget_compute_bounds(GTK_WIDGET(row),GTK_WIDGET(list),&r))
	  gtk_adjustment_clamp_page(adj,r.origin.y,
				    r.origin.y+r.size.height);
     g_object_unref(list);
     return FALSE;
}

static void text_list_size_allocate(GtkWidget *widget, int width, int height,
				    int baseline)
{
     TextList *list = TEXT_LIST(widget);
     GtkWidget *w;
     gtk_widget_allocate(GTK_WIDGET(list->box),width,height,baseline,NULL);
     /* The list needs it for the Page Up and Page Down keys */
     gtk_list_box_set_adjustment(list->box,get_adjustment(list));
     /* The scrolled window ignores a new position while it places the list */
     if (list->scroll_to_selected) g_idle_add(scroll_idle,g_object_ref(list));
     list->scroll_to_selected = FALSE;
     /* The popup menu of the owner */
     for (w=gtk_widget_get_first_child(widget); w!=NULL;
	  w=gtk_widget_get_next_sibling(w))
	  if (GTK_IS_POPOVER(w)) gtk_popover_present(GTK_POPOVER(w));
}

/* The rows may not have their positions yet */
static void scroll_to_selected(TextList *list)
{
     list->scroll_to_selected = TRUE;
     gtk_widget_queue_allocate(GTK_WIDGET(list));
}

static void rows_changed(TextList *list)
{
     g_signal_emit(list,text_list_signals[CHANGED_SIGNAL],0);
}

static void text_list_class_init(TextListClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = text_list_dispose;
     GTK_WIDGET_CLASS(klass)->measure = text_list_measure;
     GTK_WIDGET_CLASS(klass)->size_allocate = text_list_size_allocate;
     klass->selection_changed = NULL;
     text_list_signals[CHANGED_SIGNAL] =
	  g_signal_new("selection_changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(TextListClass,selection_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void text_list_init(TextList *list)
{
     list->box = GTK_LIST_BOX(gtk_list_box_new());
     gtk_widget_set_parent(GTK_WIDGET(list->box),GTK_WIDGET(list));
     gtk_list_box_set_selection_mode(list->box,GTK_SELECTION_BROWSE);
     /* Every row that Tab moves the focus to would be selected */
     gtk_list_box_set_tab_behavior(list->box,GTK_LIST_TAB_ITEM);
     g_signal_connect_swapped(list->box,"selected-rows-changed",
			      G_CALLBACK(rows_changed),list);
     g_signal_connect_swapped(list->box,"row-activated",
			      G_CALLBACK(rows_changed),list);
}

GtkWidget *text_list_new(void)
{
     return GTK_WIDGET(g_object_new(text_list_get_type(),NULL));
}

void text_list_append(TextList *list, const gchar *text, gpointer data)
{
     GtkWidget *row = gtk_list_box_row_new();
     GtkWidget *label = gtk_label_new(text);
     gtk_label_set_xalign(GTK_LABEL(label),0);
     gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row),label);
     g_object_set_data(G_OBJECT(row),"data",data);
     gtk_list_box_insert(list->box,row,-1);
     if (list->had_focus) gtk_widget_grab_focus(row);
     list->had_focus = FALSE;
}

void text_list_remove(TextList *list, int index)
{
     GtkListBoxRow *row = get_row(list,index);
     gboolean focus;
     if (row == NULL) return;
     focus = gtk_widget_has_focus(GTK_WIDGET(row));
     gtk_list_box_remove(list->box,GTK_WIDGET(row));
     /* Stay in the list */
     row = get_row(list,index);
     if (row == NULL) row = get_row(list,index-1);
     if (focus && row != NULL) gtk_widget_grab_focus(GTK_WIDGET(row));
}

void text_list_clear(TextList *list)
{
     GtkListBoxRow *row;
     GtkAdjustment *adj = get_adjustment(list);
     gboolean focus = has_focus(list);
     while ((row = get_row(list,0)) != NULL)
	  gtk_list_box_remove(list->box,GTK_WIDGET(row));
     if (adj != NULL) gtk_adjustment_set_value(adj,0);
     /* Return to the list when it gets rows again */
     list->had_focus = focus;
}

static gint compare_rows(GtkListBoxRow *row1, GtkListBoxRow *row2,
			 gpointer user_data)
{
     GObject *a = G_OBJECT(row1),*b = G_OBJECT(row2);
     return GPOINTER_TO_INT(g_object_get_data(a,"position")) -
	  GPOINTER_TO_INT(g_object_get_data(b,"position"));
}

void text_list_move(TextList *list, int from, int to)
{
     GtkListBoxRow *row;
     int i,pos;
     if (from == to || get_row(list,from) == NULL || get_row(list,to) == NULL)
	  return;
     /* Sorting keeps the selection and the focus, removing a row doesn't */
     for (i=0; (row=get_row(list,i)) != NULL; i++) {
	  pos = 2*i;
	  if (i == from) pos = 2*to + (to < from ? -1 : 1);
	  g_object_set_data(G_OBJECT(row),"position",GINT_TO_POINTER(pos));
     }
     gtk_list_box_set_sort_func(list->box,compare_rows,NULL,NULL);
     gtk_list_box_set_sort_func(list->box,NULL,NULL,NULL);
     if (text_list_selected_index(list) == to) scroll_to_selected(list);
}

gpointer text_list_get_data(TextList *list, int index)
{
     GtkListBoxRow *row = get_row(list,index);
     return row != NULL ? g_object_get_data(G_OBJECT(row),"data") : NULL;
}

int text_list_selected_index(TextList *list)
{
     GtkListBoxRow *row = gtk_list_box_get_selected_row(list->box);
     return row != NULL ? gtk_list_box_row_get_index(row) : -1;
}

void text_list_set_selection(TextList *list, int index)
{
     GtkListBoxRow *row = get_row(list,index);
     if (row == NULL) return;
     gtk_list_box_select_row(list->box,row);
     /* The arrow keys start from the row that has the focus */
     if (has_focus(list))
	  gtk_widget_grab_focus(GTK_WIDGET(row));
     scroll_to_selected(list);
}

int text_list_index_at_y(TextList *list, gint y)
{
     GtkListBoxRow *row = gtk_list_box_get_row_at_y(list->box,y);
     return row != NULL ? gtk_list_box_row_get_index(row) : -1;
}
