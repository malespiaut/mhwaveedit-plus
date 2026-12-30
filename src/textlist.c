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
#include <gdk/gdkkeysyms.h>

#include "textlist.h"

enum { TEXT_COLUMN, DATA_COLUMN, COLOR_COLUMN, N_COLUMNS };

enum { CHANGED_SIGNAL, LAST_SIGNAL };
static guint text_list_signals[LAST_SIGNAL] = { 0 };

G_DEFINE_TYPE(TextList,text_list,GTK_TYPE_TREE_VIEW)

static void text_list_class_init(TextListClass *klass)
{
     GtkBindingSet *bs = gtk_binding_set_by_class(klass);

     klass->selection_changed = NULL;
     text_list_signals[CHANGED_SIGNAL] =
	  g_signal_new("selection_changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(TextListClass,selection_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);

     /* Leave these to the default button of the window */
     gtk_binding_entry_skip(bs,GDK_KEY_Return,0);
     gtk_binding_entry_skip(bs,GDK_KEY_ISO_Enter,0);
     gtk_binding_entry_skip(bs,GDK_KEY_KP_Enter,0);
}

static void tree_selection_changed(GtkTreeSelection *sel, gpointer user_data)
{
     g_signal_emit(user_data,text_list_signals[CHANGED_SIGNAL],0);
}

static void text_list_init(TextList *list)
{
     GtkTreeView *tv = GTK_TREE_VIEW(list);
     GtkListStore *store;
     GtkTreeViewColumn *col;
     GtkCellRenderer *cell;
     GtkTreeSelection *sel;

     store = gtk_list_store_new(N_COLUMNS,G_TYPE_STRING,G_TYPE_POINTER,
				GDK_TYPE_PIXBUF);
     gtk_tree_view_set_model(tv,GTK_TREE_MODEL(store));
     g_object_unref(store);

     col = gtk_tree_view_column_new();
     cell = gtk_cell_renderer_pixbuf_new();
     gtk_tree_view_column_pack_start(col,cell,FALSE);
     gtk_tree_view_column_add_attribute(col,cell,"pixbuf",COLOR_COLUMN);
     cell = gtk_cell_renderer_text_new();
     g_object_set(cell,"ypad",0,NULL);
     gtk_tree_view_column_pack_start(col,cell,TRUE);
     gtk_tree_view_column_add_attribute(col,cell,"text",TEXT_COLUMN);
     gtk_tree_view_append_column(tv,col);

     gtk_tree_view_set_headers_visible(tv,FALSE);
     gtk_tree_view_set_enable_search(tv,FALSE);

     sel = gtk_tree_view_get_selection(tv);
     gtk_tree_selection_set_mode(sel,GTK_SELECTION_BROWSE);
     g_signal_connect(sel,"changed",G_CALLBACK(tree_selection_changed),list);
}

GtkWidget *text_list_new(void)
{
     return GTK_WIDGET(g_object_new(text_list_get_type(),NULL));
}

static GtkListStore *get_store(TextList *list)
{
     return GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(list)));
}

static gboolean get_iter(TextList *list, GtkTreeIter *iter, int index)
{
     return index >= 0 &&
	  gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(get_store(list)),iter,
					NULL,index);
}

/* GtkTreeView selects the first row when it gets the focus and no row has the
 * keyboard cursor. Put the cursor on a row without selecting it, so that 
 * tabbing through the window doesn't change the selection. */
static void set_cursor_only(TextList *list, int index)
{
     GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(list));
     GtkTreePath *path = gtk_tree_path_new_from_indices(index,-1);
     gtk_tree_selection_set_mode(sel,GTK_SELECTION_NONE);
     gtk_tree_view_set_cursor(GTK_TREE_VIEW(list),path,NULL,FALSE);
     gtk_tree_selection_set_mode(sel,GTK_SELECTION_BROWSE);
     gtk_tree_path_free(path);
}

void text_list_append(TextList *list, const gchar *text, gpointer data)
{
     GtkTreeIter iter;
     gtk_list_store_insert_with_values(get_store(list),&iter,-1,
				       TEXT_COLUMN,text,DATA_COLUMN,data,-1);
     if (!get_iter(list,&iter,1)) set_cursor_only(list,0);
}

void text_list_remove(TextList *list, int index)
{
     GtkTreeIter iter;
     if (!get_iter(list,&iter,index)) return;
     gtk_list_store_remove(get_store(list),&iter);
     if (text_list_selected_index(list) >= 0) return;
     if (!get_iter(list,&iter,index)) index--;
     if (index >= 0) set_cursor_only(list,index);
}

void text_list_clear(TextList *list)
{
     gtk_list_store_clear(get_store(list));
}

static void scroll_to_row(TextList *list, int index)
{
     GtkTreePath *path = gtk_tree_path_new_from_indices(index,-1);
     gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(list),path,NULL,FALSE,0.0,0.0);
     gtk_tree_path_free(path);
}

void text_list_move(TextList *list, int from, int to)
{
     GtkTreeIter a,b;
     if (from == to || !get_iter(list,&a,from) || !get_iter(list,&b,to))
	  return;
     if (to < from)
	  gtk_list_store_move_before(get_store(list),&a,&b);
     else
	  gtk_list_store_move_after(get_store(list),&a,&b);
     if (text_list_selected_index(list) == to) scroll_to_row(list,to);
}

void text_list_set_color(TextList *list, int index, const GdkColor *color)
{
     GtkTreeIter iter;
     GdkPixbuf *pb;
     if (!get_iter(list,&iter,index)) return;
     pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB,FALSE,8,20,20);
     gdk_pixbuf_fill(pb,((guint32)(color->red>>8)<<24) | 
		     ((color->green>>8)<<16) | (color->blue & 0xFF00) | 0xFF);
     gtk_list_store_set(get_store(list),&iter,COLOR_COLUMN,pb,-1);
     g_object_unref(pb);
}

gpointer text_list_get_data(TextList *list, int index)
{
     GtkTreeIter iter;
     gpointer p;
     if (!get_iter(list,&iter,index)) return NULL;
     gtk_tree_model_get(GTK_TREE_MODEL(get_store(list)),&iter,
			DATA_COLUMN,&p,-1);
     return p;
}

int text_list_selected_index(TextList *list)
{
     GtkTreeModel *model;
     GtkTreeIter iter;
     GtkTreePath *path;
     int i;
     if (!gtk_tree_selection_get_selected
	 (gtk_tree_view_get_selection(GTK_TREE_VIEW(list)),&model,&iter))
	  return -1;
     path = gtk_tree_model_get_path(model,&iter);
     i = gtk_tree_path_get_indices(path)[0];
     gtk_tree_path_free(path);
     return i;
}

void text_list_set_selection(TextList *list, int index)
{
     GtkTreeIter iter;
     GtkTreePath *path;
     if (!get_iter(list,&iter,index)) return;
     path = gtk_tree_path_new_from_indices(index,-1);
     gtk_tree_view_set_cursor(GTK_TREE_VIEW(list),path,NULL,FALSE);
     gtk_tree_path_free(path);
     scroll_to_row(list,index);
}

int text_list_event_index(TextList *list, GdkEventButton *event)
{
     GtkTreePath *path;
     int i;
     if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(list),(gint)event->x,
					(gint)event->y,&path,NULL,NULL,NULL))
	  return -1;
     i = gtk_tree_path_get_indices(path)[0];
     gtk_tree_path_free(path);
     return i;
}
