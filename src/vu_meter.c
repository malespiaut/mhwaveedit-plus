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

#include "main.h"
#include "vu_meter.h"

G_DEFINE_TYPE(VuMeter,vu_meter,GTK_TYPE_DRAWING_AREA)

static void vu_meter_draw(GtkDrawingArea *area, cairo_t *cr, int w, int h,
			  gpointer user_data)
{
     VuMeter *v = VU_METER(area);
     gint i;
     gfloat len,ang;

     len = ((gfloat)h)*0.8;
     ang = (0.75-0.5*v->value)*G_PI;

     cairo_set_line_width(cr,1.0);
     /* The scale */
     set_source_color(cr,WHITE);
     cairo_move_to(cr,w/2,h);
     cairo_arc(cr,w/2,h,len,-0.75*G_PI,-0.25*G_PI);
     cairo_fill(cr);
     /* The frame */
     set_source_color(cr,BLACK);
     for (i=0; i<3; i++)
	  cairo_rectangle(cr,i+0.5,i+0.5,w-2*i,h-2*i);
     cairo_stroke(cr);
     /* The needle */
     cairo_arc(cr,w/2,h,15,-G_PI,0);
     cairo_fill(cr);
     cairo_move_to(cr,w/2+0.5,h);
     cairo_line_to(cr,w/2+0.5+len*cos(ang),h-len*sin(ang));
     cairo_stroke(cr);
}

static void vu_meter_class_init(VuMeterClass *klass)
{
}

static void vu_meter_init(VuMeter *v)
{
     GtkDrawingArea *da = GTK_DRAWING_AREA(v);
     gtk_drawing_area_set_content_width(da,80);
     gtk_drawing_area_set_content_height(da,60);
     gtk_drawing_area_set_draw_func(da,vu_meter_draw,NULL,NULL);
     v->value = 0.0;
     v->goal = 0.0;
}

GtkWidget *vu_meter_new(gfloat value)
{
     VuMeter *v;
     v = g_object_new(vu_meter_get_type(),NULL);
     v->value = value;
     v->goal = value;
     v->valuetime = g_get_monotonic_time();
     return GTK_WIDGET(v);
}

static void vu_meter_update_value_real(VuMeter *v)
{
     gint64 t = g_get_monotonic_time();
     float f = (t - v->valuetime) / 1000000.0;
     v->value = v->value + (v->goal - v->value)*(1-exp(-f*10.0));
     v->valuetime = t;
}

void vu_meter_update(VuMeter *v)
{
     vu_meter_update_value_real(v);
     gtk_widget_queue_draw(GTK_WIDGET(v));
}

void vu_meter_set_value(VuMeter *v, gfloat value)
{
     vu_meter_update_value_real(v);
     v->goal = value;
     if (value > v->value) v->value = value;
     gtk_widget_queue_draw(GTK_WIDGET(v));
}

