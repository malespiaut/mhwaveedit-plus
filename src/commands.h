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


/* Commands of a window. One table defines their menu, shortcuts, state and
 * handlers. */

#ifndef COMMANDS_H_INCLUDED
#define COMMANDS_H_INCLUDED

#include <gio/gio.h>

/* In "needs": the command also works during an operation */
#define WHILE_BUSY 0x80000000

typedef struct {
     /* Place in the menu of commands_menu_new, or NULL. Rows without a handler are submenus, or
      * the start of a section if the name begins with "sep". A submenu must
      * come right before its contents. */
     gchar *path;
     gchar *accels; /* Separated by spaces, the menu shows the first one */
     guint needs; /* Flags for commands_set_enabled and WHILE_BUSY */
     GActionEntry entry;
} Command;

void commands_add_actions(GActionMap *map, const Command *commands, guint n,
			  gpointer user_data);

/* Enables the actions whose needs are all in "available", but if busy is TRUE, only
 * those with WHILE_BUSY */
void commands_set_enabled(GActionMap *map, const Command *commands, guint n,
			  guint available, gboolean busy);

/* The actions must be in the group "win" of a widget around the menu. The
 * shortcuts are only shown. */
GMenu *commands_menu_new(const Command *commands, guint n);

#endif
