/*
 * Copyright (C) 2002 2003 2004, Magnus Hjorth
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

#include <math.h>

#include "util.h"
#include "vu_meter.h"

/* Screen readers can read the value only with this interface */
static void accessible_range_init(GtkAccessibleRangeInterface *iface) { }

G_DEFINE_TYPE_WITH_CODE(VuMeter,vu_meter,GTK_TYPE_WIDGET,
			G_IMPLEMENT_INTERFACE(GTK_TYPE_ACCESSIBLE_RANGE,
					      accessible_range_init))

#define RANGE 60.0 /* dB */

static gfloat level_x(gfloat level, gfloat width)
{
     return level <= 0.0 ? 0.0 : 
	  width * CLAMP(1.0+20.0*log10(level)/RANGE,0.0,1.0);
}

static void vu_meter_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
     /* For light and dark mode. The background is in style.css. */
     static const struct { gfloat start; GdkRGBA color[2]; } zones[] = {
	  { 0.0,         { { .10, .45, .27, 1 }, { .20, .82, .48, 1 } } },
	  { 1-12/RANGE,  { { .60, .34, .00, 1 }, { .97, .83, .36, 1 } } },
	  { 1-3/RANGE,   { { .75, .11, .16, 1 }, { 1.0, .55, .52, 1 } } }
     };
     VuMeter *v = VU_METER(widget);
     gfloat w = gtk_widget_get_width(widget), h = gtk_widget_get_height(widget);
     gfloat x = level_x(v->value,w), start, end;
     GdkRGBA c;
     gint i,dark = adw_style_manager_get_dark(adw_style_manager_get_default());
     for (i=0; i<ARRAY_LENGTH(zones); i++) {
	  start = zones[i].start * w;
	  end = (i+1 < ARRAY_LENGTH(zones)) ? zones[i+1].start * w : w;
	  if (x > start)
	       gtk_snapshot_append_color(snapshot,&zones[i].color[dark],
					 &GRAPHENE_RECT_INIT(start,0,
							     MIN(x,end)-start,h));
     }
     if (v->max > 0.0) {
	  gtk_widget_get_color(widget,&c);
	  gtk_snapshot_append_color(snapshot,&c,
				    &GRAPHENE_RECT_INIT(level_x(v->max,w-3),0,3,h));
     }
}

static void vu_meter_class_init(VuMeterClass *klass)
{
     GTK_WIDGET_CLASS(klass)->snapshot = vu_meter_snapshot;
     gtk_widget_class_set_css_name(GTK_WIDGET_CLASS(klass),"vumeter");
     gtk_widget_class_set_accessible_role(GTK_WIDGET_CLASS(klass),
					  GTK_ACCESSIBLE_ROLE_METER);
}

static void vu_meter_init(VuMeter *v)
{
     /* Rounds the corners */
     gtk_widget_set_overflow(GTK_WIDGET(v),GTK_OVERFLOW_HIDDEN);
     v->valuetime = g_get_monotonic_time();
     gtk_accessible_update_property(GTK_ACCESSIBLE(v),
				    GTK_ACCESSIBLE_PROPERTY_VALUE_MIN,-RANGE,
				    GTK_ACCESSIBLE_PROPERTY_VALUE_MAX,0.0,-1);
}

GtkWidget *vu_meter_new(void)
{
     return g_object_new(vu_meter_get_type(),NULL);
}

void vu_meter_set_value(VuMeter *v, gfloat value, gfloat max)
{
     gint64 t = g_get_monotonic_time();
     float f = (t - v->valuetime) / 1000000.0;
     v->value = v->value + (v->goal - v->value)*(1-exp(-f*10.0));
     v->valuetime = t;
     v->goal = value;
     if (value > v->value) v->value = value;
     v->max = max;
     gtk_widget_queue_draw(GTK_WIDGET(v));
}

void vu_meter_describe(VuMeter *v, const gchar *text)
{
     gtk_accessible_update_property
	  (GTK_ACCESSIBLE(v),GTK_ACCESSIBLE_PROPERTY_VALUE_TEXT,text,
	   GTK_ACCESSIBLE_PROPERTY_VALUE_NOW,
	   (gdouble)level_x(v->goal,RANGE)-RANGE,-1);
}
