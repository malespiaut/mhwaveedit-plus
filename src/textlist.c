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

G_DEFINE_TYPE(TextList,text_list,GTK_TYPE_LIST_BOX)

static GtkListBoxRow *get_row(TextList *list, int index)
{
     /* A negative index would mean the last row */
     return index < 0 ? NULL :
	  gtk_list_box_get_row_at_index(GTK_LIST_BOX(list),index);
}

/* GtkListBox selects every row that Tab moves the focus to. Leave the list
 * instead, and enter it without changing the selection. */
static gboolean text_list_focus(GtkWidget *widget, GtkDirectionType direction)
{
     GtkListBoxRow *row =
	  gtk_list_box_get_selected_row(GTK_LIST_BOX(widget));
     if (gtk_container_get_focus_child(GTK_CONTAINER(widget)) != NULL)
	  return FALSE;
     if (row == NULL) row = get_row(TEXT_LIST(widget),0);
     if (row == NULL) return FALSE;
     gtk_widget_grab_focus(GTK_WIDGET(row));
     return TRUE;
}

static void text_list_size_allocate(GtkWidget *widget,
				    GtkAllocation *allocation)
{
     TextList *list = TEXT_LIST(widget);
     GtkListBoxRow *row =
	  gtk_list_box_get_selected_row(GTK_LIST_BOX(widget));
     GtkAdjustment *adj = gtk_list_box_get_adjustment(GTK_LIST_BOX(widget));
     GtkAllocation al;
     GTK_WIDGET_CLASS(text_list_parent_class)->size_allocate(widget,
							     allocation);
     if (list->scroll_to_selected && row != NULL && adj != NULL) {
	  gtk_widget_get_allocation(GTK_WIDGET(row),&al);
	  gtk_adjustment_clamp_page(adj,al.y,al.y+al.height);
     }
     list->scroll_to_selected = FALSE;
}

/* The rows may not have their positions yet */
static void scroll_to_selected(TextList *list)
{
     list->scroll_to_selected = TRUE;
     gtk_widget_queue_allocate(GTK_WIDGET(list));
}

static void text_list_rows_changed(GtkListBox *box)
{
     g_signal_emit(box,text_list_signals[CHANGED_SIGNAL],0);
}

static void text_list_row_activated(GtkListBox *box, GtkListBoxRow *row)
{
     g_signal_emit(box,text_list_signals[CHANGED_SIGNAL],0);
}

static void text_list_class_init(TextListClass *klass)
{
     GTK_WIDGET_CLASS(klass)->focus = text_list_focus;
     GTK_WIDGET_CLASS(klass)->size_allocate = text_list_size_allocate;
     GTK_LIST_BOX_CLASS(klass)->selected_rows_changed = text_list_rows_changed;
     GTK_LIST_BOX_CLASS(klass)->row_activated = text_list_row_activated;
     klass->selection_changed = NULL;
     text_list_signals[CHANGED_SIGNAL] =
	  g_signal_new("selection_changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(TextListClass,selection_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void text_list_init(TextList *list)
{
     gtk_list_box_set_selection_mode(GTK_LIST_BOX(list),GTK_SELECTION_BROWSE);
}

GtkWidget *text_list_new(void)
{
     return GTK_WIDGET(g_object_new(text_list_get_type(),NULL));
}

void text_list_append(TextList *list, const gchar *text, gpointer data)
{
     GtkWidget *row = gtk_list_box_row_new();
     GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
     gtk_box_pack_end(GTK_BOX(box),
		      g_object_new(GTK_TYPE_LABEL,"label",text,
				   "xalign",0.0,NULL),TRUE,TRUE,0);
     gtk_container_add(GTK_CONTAINER(row),box);
     g_object_set_data(G_OBJECT(row),"data",data);
     gtk_widget_show_all(row);
     gtk_list_box_insert(GTK_LIST_BOX(list),row,-1);
     if (list->had_focus) gtk_widget_grab_focus(row);
     list->had_focus = FALSE;
}

void text_list_remove(TextList *list, int index)
{
     GtkListBoxRow *row = get_row(list,index);
     gboolean focus;
     if (row == NULL) return;
     focus = gtk_widget_has_focus(GTK_WIDGET(row));
     gtk_widget_destroy(GTK_WIDGET(row));
     /* Stay in the list */
     row = get_row(list,index);
     if (row == NULL) row = get_row(list,index-1);
     if (focus && row != NULL) gtk_widget_grab_focus(GTK_WIDGET(row));
}

void text_list_clear(TextList *list)
{
     GtkListBoxRow *row;
     gboolean focus =
	  gtk_container_get_focus_child(GTK_CONTAINER(list)) != NULL;
     while ((row = get_row(list,0)) != NULL)
	  gtk_widget_destroy(GTK_WIDGET(row));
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
     gtk_list_box_set_sort_func(GTK_LIST_BOX(list),compare_rows,NULL,NULL);
     gtk_list_box_set_sort_func(GTK_LIST_BOX(list),NULL,NULL,NULL);
     if (text_list_selected_index(list) == to) scroll_to_selected(list);
}

void text_list_set_color(TextList *list, int index, const GdkColor *color)
{
     GtkListBoxRow *row = get_row(list,index);
     GtkWidget *image;
     GdkPixbuf *pb;
     if (row == NULL) return;
     pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB,FALSE,8,20,20);
     gdk_pixbuf_fill(pb,((guint32)(color->red>>8)<<24) |
		     ((color->green>>8)<<16) | (color->blue & 0xFF00) | 0xFF);
     image = g_object_get_data(G_OBJECT(row),"image");
     if (image == NULL) {
	  image = gtk_image_new();
	  gtk_box_pack_start(GTK_BOX(gtk_bin_get_child(GTK_BIN(row))),image,
			     FALSE,FALSE,0);
	  gtk_widget_show(image);
	  g_object_set_data(G_OBJECT(row),"image",image);
     }
     gtk_image_set_from_pixbuf(GTK_IMAGE(image),pb);
     g_object_unref(pb);
}

gpointer text_list_get_data(TextList *list, int index)
{
     GtkListBoxRow *row = get_row(list,index);
     return row != NULL ? g_object_get_data(G_OBJECT(row),"data") : NULL;
}

int text_list_selected_index(TextList *list)
{
     GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(list));
     return row != NULL ? gtk_list_box_row_get_index(row) : -1;
}

void text_list_set_selection(TextList *list, int index)
{
     GtkListBoxRow *row = get_row(list,index);
     if (row == NULL) return;
     gtk_list_box_select_row(GTK_LIST_BOX(list),row);
     /* The arrow keys start from the row that has the focus */
     if (gtk_container_get_focus_child(GTK_CONTAINER(list)) != NULL)
	  gtk_widget_grab_focus(GTK_WIDGET(row));
     scroll_to_selected(list);
}

int text_list_event_index(TextList *list, GdkEventButton *event)
{
     /* The rows have no windows of their own */
     GtkListBoxRow *row =
	  gtk_list_box_get_row_at_y(GTK_LIST_BOX(list),event->y);
     return row != NULL ? gtk_list_box_row_get_index(row) : -1;
}
