/*
 * Copyright (C) 2004 2006 2009, Magnus Hjorth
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


#include <config.h>

#include "combo.h"

enum { CHANGED_SIGNAL, LAST_SIGNAL };
static guint combo_signals[LAST_SIGNAL] = { 0 };

static gboolean updating_flag = FALSE;

G_DEFINE_TYPE(Combo,combo,GTK_TYPE_COMBO_BOX)

static void combo_measure(GtkWidget *widget, GtkOrientation orientation,
			  int for_size, int *minimum, int *natural,
			  int *minimum_baseline, int *natural_baseline)
{
     Combo *obj = COMBO(widget);
     GTK_WIDGET_CLASS(combo_parent_class)->
	  measure(widget,orientation,for_size,minimum,natural,
		  minimum_baseline,natural_baseline);
     if (orientation == GTK_ORIENTATION_HORIZONTAL &&
	 obj->max_request_width >= 0) {
	  *minimum = MIN(*minimum,obj->max_request_width);
	  *natural = MIN(*natural,obj->max_request_width);
     }
}

static void combo_changed(GtkComboBox *combo)
{
     if (!updating_flag)
	  g_signal_emit(combo,combo_signals[CHANGED_SIGNAL],0);
     if (GTK_COMBO_BOX_CLASS(combo_parent_class)->changed)
	  GTK_COMBO_BOX_CLASS(combo_parent_class)->changed(combo);
}

static void combo_class_init(ComboClass *klass)
{
     GTK_COMBO_BOX_CLASS(klass)->changed = combo_changed;
     klass->selection_changed = NULL;
     GTK_WIDGET_CLASS(klass)->measure = combo_measure;
     combo_signals[CHANGED_SIGNAL] = 
	  g_signal_new("selection_changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(ComboClass,selection_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}


static void combo_init(Combo *obj)
{
     GtkListStore *store = gtk_list_store_new(1,G_TYPE_STRING);
     gtk_combo_box_set_model(GTK_COMBO_BOX(obj),GTK_TREE_MODEL(store));
     g_object_unref(store);
     obj->cell = gtk_cell_renderer_text_new();
     gtk_cell_layout_pack_start(GTK_CELL_LAYOUT(obj),obj->cell,TRUE);
     gtk_cell_layout_add_attribute(GTK_CELL_LAYOUT(obj),obj->cell,"text",0);
     obj->max_request_width = -1;
}

static GtkListStore *get_store(Combo *combo)
{
     return GTK_LIST_STORE(gtk_combo_box_get_model(GTK_COMBO_BOX(combo)));
}

void combo_set_items(Combo *combo, GList *item_strings, int default_index)
{
     GList *l;
     int len;
     GtkListStore *store = get_store(combo);
     updating_flag = TRUE;
     gtk_list_store_clear(store);
     for (l=item_strings,len=0; l!=NULL; l=l->next,len++)
	  gtk_list_store_insert_with_values(store,NULL,-1,0,l->data,-1);
     if (default_index >= len || default_index < 0) default_index = 0;
     gtk_combo_box_set_active(GTK_COMBO_BOX(combo),default_index);
     updating_flag = FALSE;
     g_signal_emit(combo,combo_signals[CHANGED_SIGNAL],0);
}

void combo_set_selection(Combo *combo, int item_index)
{
     gtk_combo_box_set_active(GTK_COMBO_BOX(combo),item_index);
}

int combo_selected_index(Combo *combo)
{
     return gtk_combo_box_get_active(GTK_COMBO_BOX(combo));
}

char *combo_selected_string(Combo *combo)
{
     GtkTreeIter iter;
     char *text = NULL;
     if (gtk_combo_box_get_active_iter(GTK_COMBO_BOX(combo),&iter))
	  gtk_tree_model_get(GTK_TREE_MODEL(get_store(combo)),&iter,0,&text,-1);
     return text;
}

void combo_remove_item(Combo *combo, int item_index)
{
     GtkTreeIter iter;
     GtkListStore *store = get_store(combo);
     g_assert(combo_selected_index(combo) != item_index);
     if (gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(store),&iter,NULL,
				       item_index))
	  gtk_list_store_remove(store,&iter);
}

GtkWidget *combo_new(void)
{
     return (GtkWidget *)g_object_new(combo_get_type(),NULL);
}

void combo_set_max_request_width(Combo *c, int width)
{
     c->max_request_width = width;
     /* Without this, the text gets its full width anyway */
     g_object_set(c->cell,"ellipsize",PANGO_ELLIPSIZE_END,NULL);
}
