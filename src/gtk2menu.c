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

/* Keeps the warnings of deprecated GTK headers out. #18 sets it everywhere. */
#define GTK_DISABLE_DEPRECATED
#include "gtk2menu.h"

static void widget_activated(GtkWidget *widget, GActionGroup *actions)
{
     const gchar *name = g_object_get_data(G_OBJECT(widget),"action");
     GVariant *state = g_action_group_get_action_state(actions,name);
     gboolean active;
     if (state != NULL) {
	  g_object_get(widget,"active",&active,NULL);
	  if (active == g_variant_get_boolean(state)) name = NULL;
	  g_variant_unref(state);
	  if (name == NULL) return; /* Set by state_changed */
     }
     g_action_group_activate_action(actions,name,
				    g_object_get_data(G_OBJECT(widget),
						      "target"));
}

static void enabled_changed(GActionGroup *actions, const gchar *name,
			    gboolean enabled, GtkWidget *widget)
{
     gtk_widget_set_sensitive(widget,enabled);
}

static void state_changed(GActionGroup *actions, const gchar *name,
			  GVariant *state, GtkWidget *widget)
{
     g_object_set(widget,"active",g_variant_get_boolean(state),NULL);
}

void gtk2_widget_set_action(GtkWidget *widget, GActionGroup *actions,
			    const gchar *name, GVariant *target)
{
     GVariant *state;
     gchar *c;

     g_assert(g_action_group_has_action(actions,name));
     g_object_set_data_full(G_OBJECT(widget),"action",g_strdup(name),g_free);
     if (target != NULL)
	  g_object_set_data_full(G_OBJECT(widget),"target",
				 g_variant_ref_sink(target),
				 (GDestroyNotify)g_variant_unref);

     gtk_widget_set_sensitive(
	  widget,g_action_group_get_action_enabled(actions,name));
     c = g_strconcat("action-enabled-changed::",name,NULL);
     g_signal_connect_object(actions,c,G_CALLBACK(enabled_changed),widget,0);
     g_free(c);

     state = g_action_group_get_action_state(actions,name);
     if (state != NULL) {
	  state_changed(actions,name,state,widget);
	  g_variant_unref(state);
	  c = g_strconcat("action-state-changed::",name,NULL);
	  g_signal_connect_object(actions,c,G_CALLBACK(state_changed),widget,
				  0);
	  g_free(c);
     }

     g_signal_connect_object(widget,(state != NULL) ? "toggled" :
			     GTK_IS_MENU_ITEM(widget) ? "activate" : "clicked",
			     G_CALLBACK(widget_activated),actions,0);
}

static GtkWidget *menu_item_new(GMenuModel *model, gint index,
				GActionGroup *actions, GtkAccelGroup *ag)
{
     GtkWidget *w,*menu;
     GMenuModel *submenu;
     GVariant *target;
     gchar *label = NULL,*name = NULL,*accels = NULL,**v;
     guint i,key;
     GdkModifierType mods;

     g_menu_model_get_item_attribute(model,index,G_MENU_ATTRIBUTE_LABEL,"s",
				     &label);
     if (g_menu_model_get_item_attribute(model,index,G_MENU_ATTRIBUTE_ACTION,
					 "s",&name) &&
	 g_action_group_get_action_state_type(actions,name) != NULL)
	  w = gtk_check_menu_item_new_with_mnemonic(label);
     else
	  w = gtk_menu_item_new_with_mnemonic(label);
     g_free(label);

     if (name != NULL) {
	  target = g_menu_model_get_item_attribute_value(
	       model,index,G_MENU_ATTRIBUTE_TARGET,NULL);
	  gtk2_widget_set_action(w,actions,name,target);
	  if (target != NULL) g_variant_unref(target);
	  g_free(name);
     }

     if (g_menu_model_get_item_attribute(model,index,"accel","s",&accels)) {
	  v = g_strsplit(accels," ",0);
	  for (i=0; v[i]!=NULL; i++) {
	       gtk_accelerator_parse(v[i],&key,&mods);
	       gtk_widget_add_accelerator(w,"activate",ag,key,mods,
					  (i==0) ? GTK_ACCEL_VISIBLE : 0);
	  }
	  g_strfreev(v);
	  g_free(accels);
     }

     submenu = g_menu_model_get_item_link(model,index,G_MENU_LINK_SUBMENU);
     if (submenu != NULL) {
	  menu = gtk_menu_new();
	  gtk2_menu_shell_bind_model(GTK_MENU_SHELL(menu),submenu,actions,ag);
	  gtk_menu_item_set_submenu(GTK_MENU_ITEM(w),menu);
	  g_object_unref(submenu);
     }

     gtk_widget_show(w);
     return w;
}

/* The items of a section are placed after its separator */
static void section_changed(GMenuModel *section, gint pos, gint removed,
			    gint added, GtkWidget *separator)
{
     GtkWidget *shell = gtk_widget_get_parent(separator);
     GActionGroup *actions = g_object_get_data(G_OBJECT(separator),"actions");
     GtkAccelGroup *ag = g_object_get_data(G_OBJECT(separator),"accels");
     GList *l = gtk_container_get_children(GTK_CONTAINER(shell));
     gint i,first = g_list_index(l,separator);

     gtk_widget_set_visible(separator,first > 0 &&
			    g_menu_model_get_n_items(section) > 0);
     first += 1+pos;
     for (i=0; i<removed; i++)
	  gtk_widget_destroy(g_list_nth_data(l,first+i));
     g_list_free(l);
     for (i=0; i<added; i++)
	  gtk_menu_shell_insert(GTK_MENU_SHELL(shell),
				menu_item_new(section,pos+i,actions,ag),
				first+i);
}

void gtk2_menu_shell_bind_model(GtkMenuShell *shell, GMenuModel *model,
				GActionGroup *actions, GtkAccelGroup *ag)
{
     GMenuModel *section;
     GtkWidget *w;
     gint i,n;

     n = g_menu_model_get_n_items(model);
     for (i=0; i<n; i++) {
	  section = g_menu_model_get_item_link(model,i,G_MENU_LINK_SECTION);
	  if (section == NULL) {
	       gtk_menu_shell_append(shell,menu_item_new(model,i,actions,ag));
	       continue;
	  }
	  w = gtk_separator_menu_item_new();
	  gtk_widget_set_no_show_all(w,TRUE);
	  g_object_set_data(G_OBJECT(w),"actions",actions);
	  g_object_set_data(G_OBJECT(w),"accels",ag);
	  gtk_menu_shell_append(shell,w);
	  section_changed(section,0,0,g_menu_model_get_n_items(section),w);
	  g_signal_connect_object(section,"items-changed",
				  G_CALLBACK(section_changed),w,0);
	  g_object_unref(section);
     }
}
