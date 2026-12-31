/*
 * Copyright (C) 2002 2003 2004 2005 2011, Magnus Hjorth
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

/* Number fields. They are GtkSpinButtons that keep every digit of the typed
 * number, and leave text they can't use for spin_check to report. */

#ifndef SPIN_H_INCLUDED
#define SPIN_H_INCLUDED

#include <gtk/gtk.h>

/* For whole numbers */
GtkWidget *int_spin_new(gdouble value, gdouble min, gdouble max);

/* Sets the value. A value out of range is shown, and spin_check reports it. */
void int_spin_set(GtkSpinButton *spin, gdouble value);

/* For any float value. Use gtk_spin_button_set_range to limit it. */
GtkWidget *float_spin_new(gfloat value, gdouble step);

/* The same for a spin button from a template. Call these once. */
void int_spin_setup(GtkSpinButton *spin, gdouble value, gdouble min, 
		    gdouble max);
void float_spin_setup(GtkSpinButton *spin, gfloat value, gdouble step);

/* Return also activates the default button */
void spin_activates_default(GtkSpinButton *spin);

/* Tells screen readers the unit, which is a separate label. Call this after
 * adw_action_row_set_activatable_widget, which would replace it. A spin button from
 * a template doesn't need it if the label comes right after it. */
void spin_describe_unit(GtkSpinButton *spin, const gchar *unit);

/* The value of a float_spin_new. It can be infinite. */
gfloat spin_get_float(GtkSpinButton *spin);

/* Creates a slider for a spin button that has a range. If logarithmic is TRUE, both
 * limits must be above 0. When they change later, emit "notify::value" on the
 * adjustment of the spin button. */
GtkWidget *spin_scale_new(GtkSpinButton *spin, gboolean logarithmic);

/* TRUE = The text is not a number or out of range */
gboolean spin_is_invalid(GtkSpinButton *spin);

/* Takes over the typed text as the value. If it is invalid, an error message
 * is shown and TRUE is returned. 
 * valuename: Used in the error message. Can be NULL if there is no range. */
gboolean spin_check(GtkSpinButton *spin, const gchar *valuename);

#endif
