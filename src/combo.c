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

G_DEFINE_TYPE(Combo,combo,GTK_TYPE_BOX)

static GListModel *get_items(Combo *combo)
{
     return gtk_drop_down_get_model(combo->dropdown);
}

/* GtkDropDown only has keys for the open list. These change the selection when
 * the list is closed. */
static gboolean combo_move_key(GtkWidget *widget, GVariant *args,
			       gpointer user_data)
{
     Combo *combo = COMBO(widget);
     int step, last = (int)g_list_model_get_n_items(get_items(combo)) - 1;
     if (last < 0) return FALSE;
     g_variant_get(args,"(i)",&step);
     combo_set_selection(combo,CLAMP(combo_selected_index(combo)+step,0,last));
     return TRUE;
}

static gboolean combo_popup_key(GtkWidget *widget, GVariant *args,
				gpointer user_data)
{
     return gtk_widget_activate(GTK_WIDGET(COMBO(widget)->dropdown));
}

static void combo_class_init(ComboClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     const struct { guint key, keypad_key; int step; } keys[] = {
	  { GDK_KEY_Up, GDK_KEY_KP_Up, -1 },
	  { GDK_KEY_Down, GDK_KEY_KP_Down, 1 },
	  { GDK_KEY_Home, GDK_KEY_KP_Home, -G_MAXINT/2 },
	  { GDK_KEY_End, GDK_KEY_KP_End, G_MAXINT/2 },
	  { GDK_KEY_Page_Up, GDK_KEY_KP_Page_Up, -G_MAXINT/2 },
	  { GDK_KEY_Page_Down, GDK_KEY_KP_Page_Down, G_MAXINT/2 },
     };
     guint i;
     for (i=0; i<ARRAY_LENGTH(keys); i++) {
	  gtk_widget_class_add_binding(wc,keys[i].key,0,combo_move_key,
				       "(i)",keys[i].step);
	  gtk_widget_class_add_binding(wc,keys[i].keypad_key,0,combo_move_key,
				       "(i)",keys[i].step);
     }
     gtk_widget_class_add_binding(wc,GDK_KEY_Down,GDK_ALT_MASK,
				  combo_popup_key,NULL);
     gtk_widget_class_add_binding(wc,GDK_KEY_KP_Down,GDK_ALT_MASK,
				  combo_popup_key,NULL);

     klass->selection_changed = NULL;
     combo_signals[CHANGED_SIGNAL] = 
	  g_signal_new("selection_changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(ComboClass,selection_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void combo_changed(Combo *combo)
{
     if (!updating_flag)
	  g_signal_emit(combo,combo_signals[CHANGED_SIGNAL],0);
}

static void combo_init(Combo *obj)
{
     GtkWidget *w = gtk_drop_down_new_from_strings(NULL);
     obj->dropdown = GTK_DROP_DOWN(w);
     g_signal_connect_swapped(w,"notify::selected",G_CALLBACK(combo_changed),
			      obj);
     gtk_widget_set_hexpand(w,TRUE);
     gtk_box_append(GTK_BOX(obj),w);
     /* Don't expand just because the child does */
     gtk_widget_set_hexpand(GTK_WIDGET(obj),FALSE);
}

void combo_set_items(Combo *combo, GList *item_strings, int default_index)
{
     GListModel *items = get_items(combo);
     g_autoptr(GPtrArray) a = g_ptr_array_new();
     for (; item_strings!=NULL; item_strings=item_strings->next)
	  g_ptr_array_add(a,item_strings->data);
     if (default_index >= (int)a->len || default_index < 0) default_index = 0;
     g_ptr_array_add(a,NULL);
     updating_flag = TRUE;
     /* The list can be open, and this can be called when it is clicked, so
      * change the model and don't replace it */
     gtk_string_list_splice(GTK_STRING_LIST(items),0,
			    g_list_model_get_n_items(items),
			    (const char * const *)a->pdata);
     gtk_drop_down_set_selected(combo->dropdown,default_index);
     updating_flag = FALSE;
     g_signal_emit(combo,combo_signals[CHANGED_SIGNAL],0);
}

void combo_set_selection(Combo *combo, int item_index)
{
     gtk_drop_down_set_selected(combo->dropdown,item_index);
}

int combo_selected_index(Combo *combo)
{
     /* GTK_INVALID_LIST_POSITION becomes -1 */
     return (int)gtk_drop_down_get_selected(combo->dropdown);
}

char *combo_selected_string(Combo *combo)
{
     GtkStringObject *o = gtk_drop_down_get_selected_item(combo->dropdown);
     return o != NULL ? g_strdup(gtk_string_object_get_string(o)) : NULL;
}

GtkWidget *combo_new(void)
{
     return (GtkWidget *)g_object_new(combo_get_type(),NULL);
}

/* The default factory has made a box with a label and a check mark */
static void limit_label(GtkSignalListItemFactory *factory, GObject *item,
			gpointer user_data)
{
     GtkWidget *w = gtk_list_item_get_child(GTK_LIST_ITEM(item));
     w = gtk_widget_get_first_child(w);
     gtk_label_set_ellipsize(GTK_LABEL(w),PANGO_ELLIPSIZE_END);
     gtk_label_set_max_width_chars(GTK_LABEL(w),GPOINTER_TO_INT(user_data));
}

void combo_set_max_width_chars(Combo *combo, int n)
{
     g_signal_connect(gtk_drop_down_get_factory(combo->dropdown),"setup",
		      G_CALLBACK(limit_label),GINT_TO_POINTER(n));
}
