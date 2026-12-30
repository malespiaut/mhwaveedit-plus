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

G_DEFINE_TYPE(Combo,combo,GTK_TYPE_COMBO_BOX_TEXT)

static void combo_get_preferred_width(GtkWidget *widget, gint *minimum,
				      gint *natural)
{
     Combo *obj = COMBO(widget);
     GTK_WIDGET_CLASS(combo_parent_class)->
	  get_preferred_width(widget,minimum,natural);
     if (obj->max_request_width >= 0) {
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

static void combo_constructed(GObject *object)
{
     GList *l;
     G_OBJECT_CLASS(combo_parent_class)->constructed(object);
     if (COMBO(object)->max_request_width < 0) return;
     /* Without this, the text gets its full width anyway */
     l = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(object));
     g_object_set(l->data,"ellipsize",PANGO_ELLIPSIZE_END,NULL);
     g_list_free(l);
}

static void combo_class_init(ComboClass *klass)
{
     G_OBJECT_CLASS(klass)->constructed = combo_constructed;
     GTK_COMBO_BOX_CLASS(klass)->changed = combo_changed;
     klass->selection_changed = NULL;
     GTK_WIDGET_CLASS(klass)->get_preferred_width =
	  combo_get_preferred_width;
     combo_signals[CHANGED_SIGNAL] = 
	  g_signal_new("selection_changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(ComboClass,selection_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}


static void combo_init(Combo *obj)
{
     /* gtk_combo_box_text_get_active_text needs this, even without an entry */
     gtk_combo_box_set_entry_text_column(GTK_COMBO_BOX(obj),0);
     obj->max_request_width = -1;
     gtk_widget_show(GTK_WIDGET(obj));
}

void combo_set_items(Combo *combo, GList *item_strings, int default_index)
{
     GList *l;
     int len;
     updating_flag = TRUE;
     gtk_list_store_clear(GTK_LIST_STORE(gtk_combo_box_get_model(GTK_COMBO_BOX(combo))));
     for (l=item_strings,len=0; l!=NULL; l=l->next,len++)
	  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo),l->data);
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
     return gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(combo));
}

void combo_remove_item(Combo *combo, int item_index)
{
     g_assert(combo_selected_index(combo) != item_index);
     gtk_combo_box_text_remove(GTK_COMBO_BOX_TEXT(combo),item_index);
}

GtkWidget *combo_new(void)
{
     return (GtkWidget *)g_object_new(combo_get_type(),NULL);
}

void combo_set_max_request_width(Combo *c, int width)
{
     c->max_request_width = width;
}
