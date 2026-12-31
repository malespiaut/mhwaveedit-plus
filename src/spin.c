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

#include <config.h>

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "spin.h"
#include "um.h"
#include "util.h"
#include "gettext.h"

static void spin_format(GtkSpinButton *spin, gchar *buf, gint bufsize)
{
     gdouble f = gtk_spin_button_get_value(spin);
     if (gtk_spin_button_get_digits(spin) == 0)
	  g_snprintf(buf,bufsize,"%.0f",f);
     else
	  format_float(f,buf,bufsize);
}

/* TRUE = Not a number. An empty text is 0. */
static gboolean spin_parse(GtkSpinButton *spin, gdouble *value)
{
     char *d;
     gchar shown[30];
     const char *c = gtk_editable_get_text(GTK_EDITABLE(spin));
     /* The value can have more digits than the text */
     spin_format(spin,shown,sizeof(shown));
     if (!strcmp(c,shown)) {
	  *value = gtk_spin_button_get_value(spin);
	  return FALSE;
     }
     if (gtk_spin_button_get_digits(spin) == 0) {
	  *value = strtol(c,&d,10);
	  return *d != 0;
     }
     if (parse_float(c,value)) return TRUE;
     /* GtkAdjustment doesn't accept infinity, but SoX does. The largest
      * double is infinite again as a float. */
     *value = CLAMP(*value,-G_MAXDOUBLE,G_MAXDOUBLE);
     return FALSE;
}

static gboolean spin_parse_in_range(GtkSpinButton *spin, gdouble *value)
{
     gdouble min,max;
     gtk_spin_button_get_range(spin,&min,&max);
     if (spin_parse(spin,value)) return FALSE;
     /* LADSPA limits are floats, 0.7 must not be above a limit of 0.7f */
     if (gtk_spin_button_get_digits(spin) != 0)
	  return (float)*value >= (float)min && (float)*value <= (float)max;
     return *value >= min && *value <= max;
}

/* Steps of 0.1 or 0.01 add up to something like 1e-16 instead of 0. A LADSPA
 * default is a computed float, whose rounding error is up to 1e-5 steps. */
static void spin_round_zero(GtkAdjustment *adj, gpointer user_data)
{
     if (fabs(gtk_adjustment_get_value(adj)) < 
	 gtk_adjustment_get_step_increment(adj)*1e-5)
	  gtk_adjustment_set_value(adj,0.0);
}

static gint spin_input(GtkSpinButton *spin, gdouble *value, gpointer user_data)
{
     GtkAdjustment *adj = gtk_spin_button_get_adjustment(spin);
     if (spin_parse_in_range(spin,value)) {
	  /* A typed 1e-11 is not a rounding error */
	  g_signal_handlers_block_by_func(adj,spin_round_zero,NULL);
	  /* gtk_spin_button_update ignores changes below 1e-10 */
	  gtk_adjustment_set_value(adj,*value);
	  g_signal_handlers_unblock_by_func(adj,spin_round_zero,NULL);
     } else {
	  /* The unchanged value makes the caller emit "output" once */
	  *value = gtk_spin_button_get_value(spin);
	  g_object_set_data(G_OBJECT(spin),"keep-text",spin);
     }
     return TRUE;
}

static gboolean spin_output(GtkSpinButton *spin, gpointer user_data)
{
     gchar c[30];
     if (g_object_steal_data(G_OBJECT(spin),"keep-text") != NULL) return TRUE;
     spin_format(spin,c,sizeof(c));
     if (strcmp(c,gtk_editable_get_text(GTK_EDITABLE(spin))))
	  gtk_editable_set_text(GTK_EDITABLE(spin),c);
     return TRUE;
}

/* The mouse wheel should scroll the panel and not change the value */
static void ignore_scroll(GtkWidget *w)
{
     guint i;
     g_autoptr(GListModel) l = gtk_widget_observe_controllers(w);
     for (i=0; i<g_list_model_get_n_items(l); i++) {
	  g_autoptr(GtkEventController) c = g_list_model_get_item(l,i);
	  if (GTK_IS_EVENT_CONTROLLER_SCROLL(c))
	       gtk_event_controller_set_propagation_phase(c,GTK_PHASE_NONE);
     }
}

void spin_describe_unit(GtkSpinButton *spin, const gchar *unit)
{
     GtkWidget *row = gtk_widget_get_ancestor(GTK_WIDGET(spin),
					      ADW_TYPE_ACTION_ROW);
     const gchar *c = row != NULL ? 
	  adw_action_row_get_subtitle(ADW_ACTION_ROW(row)) : NULL;
     g_autofree gchar *text = c != NULL && *c != 0 ? 
	  g_strdup_printf("%s. %s",unit,c) : g_strdup(unit);
     /* The row has set this to its subtitle. It comes before the property. */
     gtk_accessible_reset_relation(GTK_ACCESSIBLE(spin),
				   GTK_ACCESSIBLE_RELATION_DESCRIBED_BY);
     gtk_accessible_update_property(GTK_ACCESSIBLE(spin),
				    GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,text,-1);
}

void spin_activates_default(GtkSpinButton *spin)
{
     /* The property of GtkSpinButton needs a second Return after a change */
     gtk_text_set_activates_default
	  (GTK_TEXT(gtk_editable_get_delegate(GTK_EDITABLE(spin))),TRUE);
}

static void spin_setup(GtkSpinButton *spin, gdouble value, gdouble min, 
		       gdouble max, gdouble step, guint digits)
{
     GtkWidget *w = GTK_WIDGET(spin), *l = gtk_widget_get_next_sibling(w);
     if (GTK_IS_LABEL(l))
	  spin_describe_unit(spin,gtk_label_get_text(GTK_LABEL(l)));
     gtk_spin_button_configure(spin,gtk_adjustment_new(value,min,max,step,
						       step*10.0,0),
			       step,digits);
     g_signal_connect(w,"input",G_CALLBACK(spin_input),NULL);
     g_signal_connect(w,"output",G_CALLBACK(spin_output),NULL);
     g_signal_connect(gtk_spin_button_get_adjustment(spin),
		      "value-changed",G_CALLBACK(spin_round_zero),NULL);
     gtk_spin_button_set_value(spin,value); /* Sets the text */
     ignore_scroll(w);
}

void int_spin_setup(GtkSpinButton *spin, gdouble value, gdouble min, 
		    gdouble max)
{
     spin_setup(spin,value,min,max,1.0,0);
     int_spin_set(spin,value);
}

GtkWidget *int_spin_new(gdouble value, gdouble min, gdouble max)
{
     GtkWidget *w = gtk_spin_button_new(NULL,0.0,0);
     int_spin_setup(GTK_SPIN_BUTTON(w),value,min,max);
     gtk_editable_set_width_chars(GTK_EDITABLE(w),10);
     return w;
}

void int_spin_set(GtkSpinButton *spin, gdouble value)
{
     gchar c[30];
     g_object_set_data(G_OBJECT(spin),"keep-text",NULL);
     gtk_spin_button_set_value(spin,value);
     if (gtk_spin_button_get_value(spin) == value) return;
     g_snprintf(c,sizeof(c),"%.0f",value);
     gtk_editable_set_text(GTK_EDITABLE(spin),c);
     /* GtkSpinButton emits "output" when it is realized */
     if (!gtk_widget_get_realized(GTK_WIDGET(spin)))
	  g_object_set_data(G_OBJECT(spin),"keep-text",spin);
}

void float_spin_setup(GtkSpinButton *spin, gfloat value, gdouble step)
{
     spin_setup(spin,float_to_decimal(value),-G_MAXDOUBLE,G_MAXDOUBLE,step,7);
}

GtkWidget *float_spin_new(gfloat value, gdouble step)
{
     GtkWidget *w = gtk_spin_button_new(NULL,0.0,0);
     float_spin_setup(GTK_SPIN_BUTTON(w),value,step);
     gtk_editable_set_width_chars(GTK_EDITABLE(w),10);
     return w;
}

gfloat spin_get_float(GtkSpinButton *spin)
{
     return gtk_spin_button_get_value(spin);
}

static gboolean value_to_place(GBinding *binding, const GValue *from,
			       GValue *to, gpointer spin)
{
     gdouble min,max;
     gtk_spin_button_get_range(GTK_SPIN_BUTTON(spin),&min,&max);
     if (max <= min) return FALSE;
     g_value_set_double(to,log(g_value_get_double(from)/min)/log(max/min));
     return TRUE;
}

static gboolean place_to_value(GBinding *binding, const GValue *from,
			       GValue *to, gpointer spin)
{
     gdouble min,max,f;
     gtk_spin_button_get_range(GTK_SPIN_BUTTON(spin),&min,&max);
     f = min*pow(max/min,g_value_get_double(from));
     if (gtk_spin_button_get_digits(GTK_SPIN_BUTTON(spin)) == 0) f = round(f);
     g_value_set_double(to,f);
     return TRUE;
}

GtkWidget *spin_scale_new(GtkSpinButton *spin, gboolean logarithmic)
{
     GtkAdjustment *adj = gtk_spin_button_get_adjustment(spin), *place;
     GtkWidget *w;
     if (logarithmic) {
	  place = gtk_adjustment_new(0.0,0.0,1.0,0.01,0.1,0.0);
	  g_object_bind_property_full
	       (adj,"value",place,"value",
		G_BINDING_BIDIRECTIONAL|G_BINDING_SYNC_CREATE,
		value_to_place,place_to_value,spin,NULL);
	  adj = place;
     }
     /* Screen readers and the keyboard use the number field */
     w = g_object_new(GTK_TYPE_SCALE,"adjustment",adj,"accessible-role",
		      GTK_ACCESSIBLE_ROLE_PRESENTATION,NULL);
     if (!logarithmic && gtk_spin_button_get_digits(spin) == 0)
	  gtk_range_set_round_digits(GTK_RANGE(w),0);
     gtk_widget_set_size_request(w,140,-1);
     gtk_widget_set_focusable(w,FALSE);
     gtk_widget_set_can_focus(w,FALSE);
     ignore_scroll(w);
     return w;
}

gboolean spin_is_invalid(GtkSpinButton *spin)
{
     gdouble f;
     return !spin_parse_in_range(spin,&f);
}

gboolean spin_check(GtkSpinButton *spin, const gchar *valuename)
{
     gchar *c;
     gdouble f,min,max;
     if (!spin_is_invalid(spin)) {
	  gtk_spin_button_update(spin);
	  return FALSE;
     }
     gtk_spin_button_get_range(spin,&min,&max);
     if (valuename == NULL || spin_parse(spin,&f))
	  c = g_strdup_printf(_("'%s' is not a number!"),
			      gtk_editable_get_text(GTK_EDITABLE(spin)));
     else if (gtk_spin_button_get_digits(spin) == 0)
	  c = g_strdup_printf(_("Value for %s must be a number between %ld "
				"and %ld"),valuename,(long)min,(long)max);
     else
	  c = g_strdup_printf(_("Value for '%s' must be a number between %f "
				"and %f"),valuename,min,max);
     tell_user(spin,c);
     g_free(c);
     return TRUE;
}
