/*
 * Copyright (C) 2002 2003 2004 2005 2007 2009, Magnus Hjorth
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

#include <string.h>
#include "viewcachedraw.h"

void view_cache_get_lines(ViewCache *cache, guint channel, gint xs, gint n,
			  gint yres, gfloat scale, gdouble surface_scale,
			  ViewCacheLine *lines)
{
     gint i,xe,min,max,lmin=0,lmax=0,line=MAX((gint)surface_scale,1);
     gboolean haslast = FALSE;
     float mid,size,f,g;
     sample_t q,w;
     guint channels = (cache->chunk)?cache->chunk->format.channels:0;

     memset(lines,0,n*sizeof(*lines));

     if (cache->calced == NULL) return;

     xe = MIN(xs+n,cache->xres);

     /* Flat lines if there is no room for the waveforms */
     size = MAX(yres/(gint)(2*channels) - 5, 0);
     mid = ((yres*channel)/channels) + (yres/(2*channels));

     /* Start at the left edge, because each line is joined to the one before 
      * it. */
     for (i=0; i<xe; i++) {
	  if (cache->calced[i] == 0) {
	       haslast = FALSE;
	       continue;
	  }
	  q = cache->values[(i*channels+channel)*2] * scale;
	  w = cache->values[(i*channels+channel)*2+1] * scale;
	  if (q < -1.0) q = -1.0; else if (q > 1.0) q = 1.0;
	  if (w < -1.0) w = -1.0; else if (w > 1.0) w = 1.0;
	  f = (-q*size+mid)*surface_scale;
	  g = (-w*size+mid)*surface_scale;
	  min = (gint) g;
	  max = (gint) f;
	  if (haslast) {
	       if (min > lmax) min = lmax+1;
	       else if (max < lmin) max = lmin-1;
	  }	       
	  if (i >= xs) {
	       lines[i-xs].y = MIN(min,max);
	       lines[i-xs].height = ABS(max-min)+line;
	  }
	  lmin = min;
	  lmax = max;
	  haslast = TRUE;
     }
}
