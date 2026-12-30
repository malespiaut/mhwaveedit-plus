/*
 * Copyright (C) 2003 2004, Magnus Hjorth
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


#ifndef VIEWCACHEDRAW_H_INCLUDED
#define VIEWCACHEDRAW_H_INCLUDED

#include "viewcache.h"

typedef struct {
     gint y,height;
} ViewCacheLine;

/* Gets the vertical lines that make up the waveform of one channel. 
 *   xs : First column. Can be negative.
 *   n : Number of columns. The height is 0 for columns outside the view and 
 *   columns without data.
 *   yres : Height of the view with all channels
 *   scale : Vertical zoom
 *   surface_scale : Device pixels per pixel. The lines are in device pixels.
 */
void view_cache_get_lines(ViewCache *cache, guint channel, gint xs, gint n,
			  gint yres, gfloat scale, gdouble surface_scale,
			  ViewCacheLine *lines);

#endif
