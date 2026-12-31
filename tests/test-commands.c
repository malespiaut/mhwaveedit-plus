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


/* Tests for the command table in commands.c. */

#include <config.h>

#include <gio/gio.h>
#include "commands.h"
#include "coreui.h"

static int calls = 0;
static int operations = 0;

int status_bar_progress_count(void) { return operations; }

static void activate(GSimpleAction *action, GVariant *parameter,
		     gpointer user_data)
{
     g_assert(user_data == &calls);
     calls++;
}

static void change_state(GSimpleAction *action, GVariant *value,
			 gpointer user_data)
{
     g_assert(user_data == &calls);
     g_simple_action_set_state(action,value);
}

static const Command table[] = {
     { "/_File" },
     { "/File/_Open...", "<control>O Insert", 0, { "open", activate } },
     { "/File/sep1" },
     { "/File/_Close", NULL, 1, { "close", activate } },
     { "/_Cursor" },
     { "/Cursor/sep1" },
     { "/Cursor/Move to" },
     { "/Cursor/Move to/End", NULL, 3, { "end", activate } },
     { "/Cursor/Top", NULL, 2 | WHILE_BUSY, { "top", activate } },
     { NULL, NULL, 0, { "loop", NULL, NULL, "false", change_state } },
     { NULL, NULL, WHILE_BUSY,
       { "return", NULL, NULL, "false", change_state } },
     { NULL, NULL, 0, { "follow", NULL, NULL, "false" } }
};

static GMenuModel *get_link(GMenuModel *m, gint i, const gchar *link)
{
     GMenuModel *r = g_menu_model_get_item_link(m,i,link);
     g_assert_nonnull(r);
     g_object_unref(r); /* Still in the menu */
     return r;
}

static void check_item(GMenuModel *m, gint i, const gchar *attribute,
		       const gchar *expected)
{
     gchar *c = NULL;
     g_menu_model_get_item_attribute(m,i,attribute,"s",&c);
     g_assert_cmpstr(c,==,expected);
     g_free(c);
}

static void test_menu(void)
{
     GMenu *menu = commands_menu_new(table,G_N_ELEMENTS(table));
     GMenuModel *bar = G_MENU_MODEL(menu),*file,*cursor,*m;

     g_assert_cmpint(g_menu_model_get_n_items(bar),==,2);
     check_item(bar,0,"label","_File");
     check_item(bar,1,"label","_Cursor");

     file = get_link(bar,0,G_MENU_LINK_SUBMENU);
     g_assert_cmpint(g_menu_model_get_n_items(file),==,2);
     m = get_link(file,0,G_MENU_LINK_SECTION);
     g_assert_cmpint(g_menu_model_get_n_items(m),==,1);
     check_item(m,0,"label","_Open...");
     check_item(m,0,"action","win.open");
     m = get_link(file,1,G_MENU_LINK_SECTION);
     check_item(m,0,"action","win.close");

     /* An item after a submenu belongs to the menu above */
     cursor = get_link(bar,1,G_MENU_LINK_SUBMENU);
     m = get_link(cursor,1,G_MENU_LINK_SECTION);
     g_assert_cmpint(g_menu_model_get_n_items(m),==,2);
     check_item(m,0,"label","Move to");
     check_item(m,1,"action","win.top");
     m = get_link(get_link(m,0,G_MENU_LINK_SUBMENU),0,G_MENU_LINK_SECTION);
     check_item(m,0,"action","win.end");

     g_object_unref(menu);
}

static gboolean get_state(GActionGroup *a, const gchar *name)
{
     GVariant *v = g_action_group_get_action_state(a,name);
     gboolean b = g_variant_get_boolean(v);
     g_variant_unref(v);
     return b;
}

static void set_enabled(GSimpleActionGroup *g, guint available, gboolean busy)
{
     commands_set_enabled(G_ACTION_MAP(g),table,G_N_ELEMENTS(table),available,
			  busy);
}

static void test_actions(void)
{
     GSimpleActionGroup *g = g_simple_action_group_new();
     GActionGroup *a = G_ACTION_GROUP(g);

     commands_add_actions(G_ACTION_MAP(g),table,G_N_ELEMENTS(table),&calls);
     set_enabled(g,2,FALSE);
     g_assert_true(g_action_group_get_action_enabled(a,"open"));
     g_assert_false(g_action_group_get_action_enabled(a,"close"));
     g_assert_true(g_action_group_get_action_enabled(a,"top"));
     g_assert_false(g_action_group_get_action_enabled(a,"end"));
     set_enabled(g,3,TRUE);
     g_assert_false(g_action_group_get_action_enabled(a,"open"));
     g_assert_false(g_action_group_get_action_enabled(a,"end"));
     g_assert_true(g_action_group_get_action_enabled(a,"top"));
     set_enabled(g,1,TRUE);
     g_assert_false(g_action_group_get_action_enabled(a,"top"));
     set_enabled(g,3,FALSE);
     g_assert_true(g_action_group_get_action_enabled(a,"open"));
     g_assert_true(g_action_group_get_action_enabled(a,"end"));

     g_action_group_activate_action(a,"open",NULL);
     g_assert_cmpint(calls,==,1);
     operations = 1;
     g_action_group_activate_action(a,"open",NULL);
     g_assert_cmpint(calls,==,1);
     g_action_group_activate_action(a,"loop",NULL);
     g_assert_false(get_state(a,"loop"));
     g_action_group_change_action_state(a,"loop",g_variant_new_boolean(TRUE));
     g_assert_false(get_state(a,"loop"));
     /* The playback commands still work */
     g_action_group_activate_action(a,"top",NULL);
     g_assert_cmpint(calls,==,2);
     g_action_group_activate_action(a,"return",NULL);
     g_assert_true(get_state(a,"return"));
     operations = 0;
     g_action_group_activate_action(a,"open",NULL);
     g_assert_cmpint(calls,==,3);
     g_action_group_activate_action(a,"loop",NULL);
     g_assert_true(get_state(a,"loop"));
     g_action_group_activate_action(a,"follow",NULL);
     g_assert_true(get_state(a,"follow"));
     g_object_unref(g);
}

int main(int argc, char **argv)
{
     g_test_init(&argc,&argv,NULL);
     g_test_add_func("/commands/menu",test_menu);
     g_test_add_func("/commands/actions",test_actions);
     return g_test_run();
}
