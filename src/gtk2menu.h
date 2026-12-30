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


/* shortcut: Connects menus and buttons to actions, because GTK 2 can't.
 * Replace it with the functions in GTK 3 when switching to that (#19). */

#ifndef GTK2MENU_H_INCLUDED
#define GTK2MENU_H_INCLUDED

#include <gtk/gtk.h>

/* Makes a button or menu item activate an action and follow its state. The
 * widget doesn't keep a reference to the actions. */
void gtk2_widget_set_action(GtkWidget *widget, GActionGroup *actions,
			    const gchar *name, GVariant *target);

/* Fills an empty menu or menu bar. "ag" is only needed if there are items with
 * an "accel" attribute. */
void gtk2_menu_shell_bind_model(GtkMenuShell *shell, GMenuModel *model,
				GActionGroup *actions, GtkAccelGroup *ag);

#endif
