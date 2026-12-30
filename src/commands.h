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

typedef struct {
     /* Place in the menu, or NULL. Rows without a handler are submenus, or
      * the start of a section if the name begins with "sep". A submenu must
      * come right before its contents. */
     gchar *path;
     gchar *accels; /* Separated by spaces, the menu shows the first one */
     guint needs; /* Flags for commands_set_enabled */
     GActionEntry entry;
} Command;

void commands_add_actions(GActionMap *map, const Command *commands, guint n,
			  gpointer user_data);

/* Enables the actions whose needs are all in "available". Actions that need
 * nothing are not changed. */
void commands_set_enabled(GActionMap *map, const Command *commands, guint n,
			  guint available);

/* The actions must be in the group "win" of a widget around the menu. The
 * shortcuts are only shown. */
GMenu *commands_menu_new(const Command *commands, guint n);

#endif
