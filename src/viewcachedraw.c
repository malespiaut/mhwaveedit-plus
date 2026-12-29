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

void view_cache_draw(ViewCache *cache, GdkDrawable *d, gint yres, 
		     GtkWidget *wid, gfloat scale)
{
     view_cache_draw_part(cache,d,0,cache->xres-1,yres,wid,scale);
}

/* One request with all segments of a file with very many channels can be larger
 * than the X server allows, which would end the program. */
static void draw_segments(GdkDrawable *d, GdkGC *gc, GdkSegment *seg, 
			  gint count)
{
     gint n;
     for (; count>0; count-=n, seg+=n) {
	  n = MIN(count,10000);
	  gdk_draw_segments(d,gc,seg,n);
     }
}

void view_cache_draw_part(ViewCache *cache, GdkDrawable *d, gint xs, gint xe, 
			  gint yres, GtkWidget *wid, gfloat scale)
{
     gint i,j,min,max,lmin=0,lmax=0,segc1=0,segc2=0,segc;
     gint *segcp;
     gboolean haslast;
     float mid,size,f,g;
     sample_t q,w;
     /* GdkGC *gc; */
     gchar *c,*b;
     guint channels = (cache->chunk)?cache->chunk->format.channels:0;
     GdkSegment *seg1,*seg2,*seg;

     if (cache->calced == NULL) return;

     /* The view may have been resized since the last update */
     if (xe >= cache->xres) xe = cache->xres-1;
     if (xs > xe) return;

     /* if (xs >= cache->chunk->length) return;
	if (xe >= cache->chunk->length) xe = cache->chunk->length-1; */

     size = yres/(2*channels) - 5;

     seg1 = g_malloc(((channels+1)/2) * (1+xe-xs) * sizeof(GdkSegment));
     if (channels > 1)
	  seg2 = g_malloc((channels/2) * (1+xe-xs) * sizeof(GdkSegment));
     else
	  seg2 = NULL;

     for (j=0; j<channels; j++) {

	  if ((j&1) == 0) { seg = seg1; segcp = &segc1;
	  } else { seg = seg2; segcp = &segc2; }
	  
	  segc = *segcp;

	  mid = ((yres*j)/channels) + (yres/(2*channels));
	  /* gc = (j&1)?get_gc(WAVE2,wid):get_gc(WAVE1,wid); */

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
	       /* gdk_draw_line(d,gc,i,max,i,min); */
	       seg[segc].x1 = seg[segc].x2 = i;
	       seg[segc].y1 = max;
	       seg[segc].y2 = min;
	       segc++;
	       lmin = min;
	       lmax = max;
	       haslast = TRUE;
	  }
	  *segcp = segc;
     }
     
     draw_segments(d,get_gc(WAVE1,wid),seg1,segc1);
     if (seg2 != NULL) draw_segments(d,get_gc(WAVE2,wid),seg2,segc2);
     
     g_free(seg1);
     g_free(seg2);
}
