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

#include <string.h>
#include "commands.h"
#include "coreui.h"
#include "gettext.h"

/* The bar, its menus and their submenus */
#define MAX_DEPTH 3

/* The actions are only disabled when an operation has taken some time, so that the
 * buttons don't flicker */
static void block_action(GSimpleAction *action, GVariant *parameter,
			 gpointer signal)
{
     if (status_bar_progress_count() > 0)
	  g_signal_stop_emission_by_name(action,signal);
}

static void connect_action(GAction *a, const gchar *signal, gboolean block,
			   void (*handler)(GSimpleAction *, GVariant *, gpointer),
			   gpointer user_data)
{
     /* An action without a handler does the default of GSimpleAction */
     if (handler == NULL) return;
     /* block_action must run first */
     if (block)
	  g_signal_connect(a,signal,G_CALLBACK(block_action),(gpointer)signal);
     g_signal_connect(a,signal,G_CALLBACK(handler),user_data);
}

void commands_add_actions(GActionMap *map, const Command *commands, guint n,
			  gpointer user_data)
{
     guint i;
     GActionEntry e;
     GAction *a;
     gboolean block;
     for (i=0; i<n; i++) {
	  e = commands[i].entry;
	  if (e.name == NULL) continue;
	  e.activate = e.change_state = NULL;
	  g_action_map_add_action_entries(map,&e,1,user_data);
	  a = g_action_map_lookup_action(map,e.name);
	  block = !(commands[i].needs & WHILE_BUSY);
	  connect_action(a,"activate",block,commands[i].entry.activate,
			 user_data);
	  connect_action(a,"change-state",block,commands[i].entry.change_state,
			 user_data);
     }
}

void commands_set_enabled(GActionMap *map, const Command *commands, guint n,
			  guint available, gboolean busy)
{
     guint i,needs;
     GAction *a;
     for (i=0; i<n; i++) {
	  if (commands[i].entry.name == NULL) continue;
	  needs = commands[i].needs;
	  a = g_action_map_lookup_action(map,commands[i].entry.name);
	  g_simple_action_set_enabled(G_SIMPLE_ACTION(a),
				      !(needs & ~available & ~WHILE_BUSY) &&
				      (!busy || (needs & WHILE_BUSY)));
     }
}

/* The strings are translated as whole paths */
static const gchar *get_label(const gchar *path)
{
     const gchar *c = strrchr(path,'/');
     return (c != NULL) ? c+1 : path;
}

GMenu *commands_menu_new(const Command *commands, guint n)
{
     GMenu *menus[MAX_DEPTH],*sections[MAX_DEPTH],*m;
     GMenuItem *item;
     const Command *c;
     const gchar *p,*label;
     gchar *s;
     guint i,depth;

     menus[0] = sections[0] = g_menu_new();
     for (i=0; i<n; i++) {
	  c = commands+i;
	  if (c->path == NULL) continue;
	  for (depth=0,p=c->path+1; (p=strchr(p,'/'))!=NULL; p++) depth++;
	  g_assert(depth < MAX_DEPTH);
	  label = get_label(_(c->path));
	  if (c->entry.name != NULL) {
	       s = g_strconcat("win.",c->entry.name,NULL);
	       item = g_menu_item_new(label,s);
	       g_free(s);
	       g_menu_append_item(sections[depth],item);
	       g_object_unref(item);
	       continue;
	  }
	  /* The menus and sections stay alive in the menu that holds them */
	  m = g_menu_new();
	  if (g_str_has_prefix(get_label(c->path),"sep")) {
	       g_menu_append_section(menus[depth],NULL,G_MENU_MODEL(m));
	       sections[depth] = m;
	  } else {
	       g_assert(depth+1 < MAX_DEPTH);
	       menus[depth+1] = g_menu_new();
	       g_menu_append_section(menus[depth+1],NULL,G_MENU_MODEL(m));
	       sections[depth+1] = m;
	       g_menu_append_submenu(sections[depth],label,
				     G_MENU_MODEL(menus[depth+1]));
	       g_object_unref(menus[depth+1]);
	  }
	  g_object_unref(m);
     }
     return menus[0];
}
