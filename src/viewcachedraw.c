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
#include "main.h"

void view_cache_draw_part(ViewCache *cache, cairo_t *cr, gint xs, gint xe, 
			  gint yres, gfloat scale)
{
     gint i,j,min,max,lmin=0,lmax=0;
     gboolean haslast;
     float mid,size,f,g;
     sample_t q,w;
     gchar *c,*b;
     guint channels = (cache->chunk)?cache->chunk->format.channels:0;

     if (cache->calced == NULL) return;

     /* The view may have been resized since the last update */
     if (xe >= cache->xres) xe = cache->xres-1;
     if (xs > xe) return;

     /* if (xs >= cache->chunk->length) return;
	if (xe >= cache->chunk->length) xe = cache->chunk->length-1; */

     /* Flat lines if there is no room for the waveforms */
     size = MAX(yres/(gint)(2*channels) - 5, 0);

     for (j=0; j<channels; j++) {

	  mid = ((yres*j)/channels) + (yres/(2*channels));
	  set_source_color(cr,(j&1)?WAVE2:WAVE1);

	  haslast = FALSE;
	  
	  for (i=xs; i<=xe; i++) {
	       if (cache->calced[i] == 0) {
		    c = memchr(cache->calced+i, 1, 1+xe-i);
		    b = memchr(cache->calced+i, 2, 1+xe-i);
		    if (c == NULL || (b != NULL && b<c)) c=b;
		    b = memchr(cache->calced+i, 3, 1+xe-i);
		    if (c == NULL || (b != NULL && b<c)) c=b;
		    if (c == NULL) break;
		    i = c-cache->calced;
		    haslast = FALSE;
	       }
	       q = cache->values[(i*channels+j)*2] * scale;
	       w = cache->values[(i*channels+j)*2+1] * scale;
	       if (q < -1.0) q = -1.0; else if (q > 1.0) q = 1.0;
	       if (w < -1.0) w = -1.0; else if (w > 1.0) w = 1.0;
	       f = -q*size+mid;
	       g = -w*size+mid;
	       min = (gint) g;
	       max = (gint) f;
	       if (haslast) {
		    if (min > lmax) min = lmax+1;
		    else if (max < lmin) max = lmin-1;
	       }	       
	       /* One path for all columns is slower, because Cairo then looks
		* for overlap between them. */
	       cairo_rectangle(cr,i,MIN(min,max),1,ABS(max-min)+1);
	       cairo_fill(cr);
	       lmin = min;
	       lmax = max;
	       haslast = TRUE;
	  }
     }
}
