/*
 * Copyright (C) 2010, Magnus Hjorth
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

#include "bitmap.h"
#include "main.h"

G_DEFINE_TYPE(Bitmap,bitmap,GTK_TYPE_WIDGET)

static void bitmap_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
     Bitmap *b = BITMAP(widget);
     GdkRGBA c;
     cairo_t *cr;
     gint w,h,ox,oy,x,y;
     w = gtk_widget_get_width(widget);
     h = gtk_widget_get_height(widget);
     cr = gtk_snapshot_append_cairo(snapshot,
				    &GRAPHENE_RECT_INIT(0,0,w,h));
     /* The background shows through the rest */
     gtk_widget_get_color(widget,&c);
     c.alpha *= b->alpha / 256.0;
     gdk_cairo_set_source_rgba(cr,&c);
     ox = (w-b->bmpw) / 2;
     oy = (h-b->bmph) / 2;

     /* Each row starts at a new byte, with the leftmost pixel in bit 0 */
     for (y=0; y<b->bmph; y++)
	  for (x=0; x<b->bmpw; x++)
	       if (b->data[y*((b->bmpw+7)/8) + x/8] & (1 << (x%8)))
		    cairo_rectangle(cr,ox+x,oy+y,1,1);
     cairo_fill(cr);
     cairo_destroy(cr);
}

static void bitmap_class_init(BitmapClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     wc->snapshot = bitmap_snapshot;
}

static void bitmap_init(Bitmap *b)
{
     b->data = NULL;
     b->alpha = 256;
}

GtkWidget *bitmap_new_from_data(unsigned char *data, int width, int height)
{
     Bitmap *b;
     GtkWidget *w;
     gpointer p;
     p = g_object_new(bitmap_get_type(),NULL);
     w = p;
     b = p;
     b->data = data;
     gtk_widget_set_size_request(w,width,height);
     b->bmpw = width;
     b->bmph = height;
     return GTK_WIDGET(b);
}

void bitmap_set_fg(Bitmap *bmp, gfloat alpha)
{
     bmp->alpha = (gint)(alpha * 256.0);
     gtk_widget_queue_draw(GTK_WIDGET(bmp));
}
