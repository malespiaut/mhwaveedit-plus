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

G_DEFINE_TYPE(VuMeter,vu_meter,GTK_TYPE_WIDGET)

static void vu_meter_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
     VuMeter *v = VU_METER(widget);
     int w = gtk_widget_get_width(widget), h = gtk_widget_get_height(widget);
     int i;
     gfloat len,ang,edge;
     GskPathBuilder *pb;
     GskPath *path;
     GskStroke *stroke;

     len = ((gfloat)h)*0.8;
     ang = (0.75-0.5*v->value)*G_PI;
     edge = len*G_SQRT2/2;

     /* The scale */
     pb = gsk_path_builder_new();
     gsk_path_builder_move_to(pb,w/2,h);
     gsk_path_builder_line_to(pb,w/2-edge,h-edge);
     gsk_path_builder_svg_arc_to(pb,len,len,0,FALSE,TRUE,w/2+edge,h-edge);
     gsk_path_builder_close(pb);
     path = gsk_path_builder_free_to_path(pb);
     gtk_snapshot_append_fill(snapshot,path,GSK_FILL_RULE_WINDING,
			      get_color(WHITE));
     gsk_path_unref(path);
     /* The frame and the needle */
     pb = gsk_path_builder_new();
     for (i=0; i<3; i++)
	  gsk_path_builder_add_rect
	       (pb,&GRAPHENE_RECT_INIT(i+0.5,i+0.5,w-2*i,h-2*i));
     gsk_path_builder_move_to(pb,w/2+0.5,h);
     gsk_path_builder_line_to(pb,w/2+0.5+len*cos(ang),h-len*sin(ang));
     path = gsk_path_builder_free_to_path(pb);
     stroke = gsk_stroke_new(1.0);
     gtk_snapshot_append_stroke(snapshot,path,stroke,get_color(BLACK));
     gsk_stroke_free(stroke);
     gsk_path_unref(path);
     /* The base of the needle */
     pb = gsk_path_builder_new();
     gsk_path_builder_add_circle(pb,&GRAPHENE_POINT_INIT(w/2,h),15);
     path = gsk_path_builder_free_to_path(pb);
     gtk_snapshot_append_fill(snapshot,path,GSK_FILL_RULE_WINDING,
			      get_color(BLACK));
     gsk_path_unref(path);
}

static void vu_meter_class_init(VuMeterClass *klass)
{
     GTK_WIDGET_CLASS(klass)->snapshot = vu_meter_snapshot;
}

static void vu_meter_init(VuMeter *v)
{
     GtkWidget *w = GTK_WIDGET(v);
     gtk_widget_set_size_request(w,80,60);
     /* The frame and the base of the needle reach outside the widget */
     gtk_widget_set_overflow(w,GTK_OVERFLOW_HIDDEN);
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

