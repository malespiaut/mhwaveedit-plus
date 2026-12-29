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

#include <string.h>

G_DEFINE_TYPE(Bitmap,bitmap,GTK_TYPE_WIDGET)

static gboolean bitmap_expose(GtkWidget *widget, GdkEventExpose *event)
{
     Bitmap *b = BITMAP(widget);
     GtkStyle *style = gtk_widget_get_style(widget);
     GtkAllocation al;
     GdkColor cb,cf,c;
     cairo_t *cr;
     gint af,ab;
     gint ox,oy,x,y;
     if (b->color_mode == 0) {
	  c = b->clr;
     } else {
	  cb = style->bg[0];
	  cf = style->fg[0];
	  af = b->alpha;
	  ab = 256-af;
	  c.red = (cf.red*af + cb.red*ab) >> 8;
	  c.green = (cf.green*af + cb.green*ab) >> 8;
	  c.blue = (cf.blue*af + cb.blue*ab) >> 8;
     }
     gtk_widget_get_allocation(widget,&al);
     ox = al.x + (al.width-b->bmpw) / 2;
     oy = al.y + (al.height-b->bmph) / 2;

     cr = gdk_cairo_create(gtk_widget_get_window(widget));
     gdk_cairo_set_source_color(cr,&c);
     /* Each row starts at a new byte, with the leftmost pixel in bit 0 */
     for (y=0; y<b->bmph; y++)
	  for (x=0; x<b->bmpw; x++)
	       if (b->data[y*((b->bmpw+7)/8) + x/8] & (1 << (x%8)))
		    cairo_rectangle(cr,ox+x,oy+y,1,1);
     cairo_fill(cr);
     cairo_destroy(cr);

     if (GTK_WIDGET_CLASS(bitmap_parent_class)->expose_event != NULL)
	  return GTK_WIDGET_CLASS(bitmap_parent_class)->expose_event(widget,event);
     return FALSE;
}

static void bitmap_class_init(BitmapClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     wc->expose_event = bitmap_expose;
}

static void bitmap_init(Bitmap *b)
{
     gtk_widget_set_has_window(GTK_WIDGET(b),FALSE);

     b->data = NULL;
     b->color_mode = 0;
     memset(&(b->clr), 0, sizeof(b->clr));
     b->alpha = 1.0;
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

void bitmap_set_color(Bitmap *bmp, GdkColor *clr)
{
     memcpy(&bmp->clr, clr, sizeof(bmp->clr));
     bmp->color_mode = 0;
     gtk_widget_queue_draw(GTK_WIDGET(bmp));
}

void bitmap_set_fg(Bitmap *bmp, gfloat alpha)
{
     bmp->alpha = (gint)(alpha * 256.0);
     bmp->color_mode = 1;
     gtk_widget_queue_draw(GTK_WIDGET(bmp));
}
