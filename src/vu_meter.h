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


#ifndef VU_METER_H_INCLUDED
#define VU_METER_H_INCLUDED

#include <adwaita.h>

#define VU_METER(obj) G_TYPE_CHECK_INSTANCE_CAST(obj,vu_meter_get_type(),VuMeter)
#define VU_METER_CLASS(klass) G_TYPE_CHECK_CLASS_CAST(klass,vu_meter_get_type(),VuMeterClass)
#define IS_VU_METER(obj) G_TYPE_CHECK_INSTANCE_TYPE(obj,vu_meter_get_type())

typedef struct {
     GtkWidget widget;
     gfloat value; /* Between 0 and 1 */
     gfloat goal;
     gfloat max;
     gint64 valuetime;
} VuMeter;

typedef struct {
     GtkWidgetClass widget_class;
} VuMeterClass;

GType vu_meter_get_type(void);
GtkWidget *vu_meter_new(void);
/* max is marked with a line, unless it is 0 */
void vu_meter_set_value(VuMeter *v, gfloat value, gfloat max);
/* Gives screen readers the last value and this text */
void vu_meter_describe(VuMeter *v, const gchar *text);

#endif
