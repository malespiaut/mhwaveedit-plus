/*
 * Copyright (C) 2002 2003 2004 2005 2007 2008 2009 2010, Magnus Hjorth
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
#include "chunkview.h"
#include "viewcachedraw.h"
#include "um.h"
#include "main.h"
#include "inifile.h"
#include "player.h"
#include "mainloop.h"
#include "gettext.h"

static gboolean set_accessible_value(GtkAccessibleRange *range, double value)
{
     ChunkView *cv = CHUNKVIEW(range);
     gdouble rate;
     if (cv->doc == NULL || !gtk_widget_is_sensitive(GTK_WIDGET(cv))) return FALSE;
     rate = cv->doc->chunk->format.samplerate;
     document_set_cursor(cv->doc,CLAMP(value*rate,0,cv->doc->chunk->length));
     return TRUE;
}

static void accessible_range_init(GtkAccessibleRangeInterface *iface)
{
     iface->set_current_value = set_accessible_value;
}

G_DEFINE_TYPE_WITH_CODE(ChunkView,chunk_view,GTK_TYPE_WIDGET,
			G_IMPLEMENT_INTERFACE(GTK_TYPE_ACCESSIBLE_RANGE,
					      accessible_range_init))

/* Width of a tile in columns */
#define TILE_WIDTH 128

/* A part of the waveform of one channel */
typedef struct _Tile {
     GdkTexture *texture;       /* NULL if it must be drawn again */
     ViewCacheLine lines[TILE_WIDTH]; /* What the texture shows */
     gint y;                    /* First row in device pixels */
} Tile;

static guint font_height=0,font_width=0;

enum { VIEW_CHANGED_SIGNAL, SELECTION_CHANGED_SIGNAL, CURSOR_CHANGED_SIGNAL, 
       CHUNK_CHANGED_SIGNAL, DOUBLE_CLICK_SIGNAL, RESIZED_SIGNAL, LAST_SIGNAL };
static guint chunk_view_signals[LAST_SIGNAL] = { 0 };

static gint calc_x(ChunkView *cv, off_t sample, off_t width);
static int chunk_view_autoscroll(gpointer timesource, gint64 current_time,
				 gpointer user_data);

/* For screen readers. The value is the cursor position in seconds, like in a slider
 * for the position in a media player. */
static void describe(ChunkView *cv)
{
     Document *d = cv->doc;
     GtkAccessible *a = GTK_ACCESSIBLE(cv);
     g_autofree gchar *sel = NULL, *len = NULL, *text = NULL;
     gchar x[64],y[64];
     guint32 rate;
     off_t max;
     if (d == NULL) return;
     rate = d->chunk->format.samplerate;
     max = d->chunk->length;
     cv->described_playing = (playing_document == d);
     if (d->selstart != d->selend)
	  sel = g_strdup_printf(_("Selection from %s to %s"),
				get_time(rate,d->selstart,max,x,
					 default_time_mode),
				get_time(rate,d->selend,max,y,
					 default_time_mode));
     len = g_strdup_printf(_("Length %s"),
			   get_time(rate,max,max,x,default_time_mode));
     text = g_strconcat(cv->described_playing ? _("Playing") : "",
			cv->described_playing ? ". " : "",
			sel != NULL ? sel : _("No Selection"),". ",len,NULL);
     /* GTK only tells screen readers what is new */
     gtk_accessible_update_property
	  (a,GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,text,
	   GTK_ACCESSIBLE_PROPERTY_VALUE_TEXT,
	   get_time(rate,d->cursorpos,max,y,default_time_mode),
	   GTK_ACCESSIBLE_PROPERTY_VALUE_MIN,0.0,
	   GTK_ACCESSIBLE_PROPERTY_VALUE_MAX,(gdouble)max/rate,
	   GTK_ACCESSIBLE_PROPERTY_VALUE_NOW,(gdouble)d->cursorpos/rate,-1);
}

static void clear_tiles(ChunkView *cv)
{
     guint i;
     for (i=0; i<cv->ntiles; i++) g_clear_object(&cv->tiles[i].texture);
}

/* Draws everything again, also the waveform */
static void chunk_view_changed(Document *d, gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     clear_tiles(cv);
     gtk_widget_queue_draw(GTK_WIDGET(cv));
     chunk_view_queue_update(cv);
     describe(cv);
}

/* The tiles stay. Those with changed lines are drawn again. */
static void chunk_view_view_changed(Document *d, gpointer user_data)
{
     gtk_widget_queue_draw(GTK_WIDGET(user_data));
     chunk_view_queue_update(CHUNKVIEW(user_data));
}

static void chunk_view_selection_changed(Document *d, gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     gtk_widget_queue_draw(GTK_WIDGET(cv));
     if (cv->drag == NULL) describe(cv);
}

static void chunk_view_state_changed(Document *d, gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     /* A drag goes on, but the file may be shorter now */
     cv->dragstart = MIN(cv->dragstart,d->chunk->length);
     chunk_view_changed(d,cv);
}

static void chunk_view_cursor_changed(Document *d, gboolean rolling, 
				      gpointer user_data)
{     
     ChunkView *cv = CHUNKVIEW(user_data);
     off_t pos[4];
     int npos,pix[4],i,w;

     w = gtk_widget_get_width(GTK_WIDGET(cv));
     npos = 0;
     pos[npos++] = d->old_cursorpos;
     pos[npos++] = d->cursorpos;
     if (cv->show_bufpos) {
	  pos[npos++] = d->old_playbufpos;
	  pos[npos++] = d->playbufpos;
     }
     for (i=0; i<npos; i++)
	  pix[i]=calc_x(cv,pos[i],w);
     for (i=0; i<npos; i+=2)
	  if (pix[i] != pix[i+1]) gtk_widget_queue_draw(GTK_WIDGET(cv));

     /* Not for every step of the playback */
     if (!rolling || cv->described_playing != (playing_document == d))
	  describe(cv);
}

static void stop_drag(ChunkView *cv)
{
     cv->drag = NULL;
     cv->autoscroll = FALSE;
}

static void chunk_view_dispose(GObject *widget)
{
     ChunkView *cv = CHUNKVIEW(widget);
     stop_drag(cv);
     g_clear_handle_id(&cv->update_source,g_source_remove);
     g_clear_handle_id(&cv->resize_source,g_source_remove);
     if (cv->autoscroll_source != NULL) 
	  mainloop_time_source_free(cv->autoscroll_source);
     cv->autoscroll_source = NULL;
     if (cv->doc != NULL) {
	  g_signal_handlers_disconnect_by_data(cv->doc,cv);
	  g_object_unref(cv->doc);
     }
     cv->doc = NULL;
     G_OBJECT_CLASS(chunk_view_parent_class)->dispose(widget);
     if (cv->cache) view_cache_free(cv->cache);
     cv->cache = NULL;
     clear_tiles(cv);
     g_clear_pointer(&cv->tiles,g_free);
     cv->ntiles = 0;
}

static gint calc_x(ChunkView *cv, off_t sample, off_t width)
{
     Document *d = cv->doc;
     gfloat f,g;
     /* Nothing has a position in an empty view */
     if (sample < d->viewstart || d->viewstart == d->viewend)
	  return -1;
     if (sample > d->viewend )
	  return width;
     else {
	  f = sample - d->viewstart;
	  g = d->viewend - d->viewstart;
	  return width * (f/g);
     }
}

static gint calc_x_noclamp(ChunkView *cv, off_t sample, off_t width)
{
     Document *d = cv->doc;
     gfloat f,g;

     f = sample - d->viewstart;
     g = d->viewend - d->viewstart;
     return width * (f/g);
}


static void fill_rect(GtkSnapshot *snapshot, enum Color c, gint x, gint y, 
		      gint w, gint h)
{
     gtk_snapshot_append_color(snapshot,get_color(c),
			       &GRAPHENE_RECT_INIT(x,y,w,h));
}

/* The edges keep the line visible in front of the waveform */
static void draw_line(GtkSnapshot *snapshot, enum Color c, gint x, gint h)
{
     fill_rect(snapshot,BACKGROUND,x-1,0,3,h);
     fill_rect(snapshot,c,x,0,1,h);
}

static void draw_text(GtkSnapshot *snapshot, PangoLayout *pl, 
		      const GdkRGBA *color, gfloat x, gfloat y)
{
     gtk_snapshot_save(snapshot);
     gtk_snapshot_translate(snapshot,&GRAPHENE_POINT_INIT(x,y));
     gtk_snapshot_append_layout(snapshot,pl,color);
     gtk_snapshot_restore(snapshot);
}

/* Device pixels per pixel */
static gdouble get_surface_scale(ChunkView *cv)
{
     GtkNative *native = gtk_widget_get_native(GTK_WIDGET(cv));
     GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
     return surface ? gdk_surface_get_scale(surface) : 1.0;
}

/* The view cache has one column per device pixel. */
static gint get_columns(ChunkView *cv)
{
     return ceil(gtk_widget_get_width(GTK_WIDGET(cv)) * get_surface_scale(cv));
}

/* Draws the lines without the empty rows above and below */
static void draw_tile(Tile *tile, guint channel, const ViewCacheLine *lines)
{
     cairo_surface_t *surface;
     cairo_t *cr;
     GBytes *bytes;
     gint i,stride,rows,y1=G_MAXINT,y2=0;

     memcpy(tile->lines,lines,sizeof(tile->lines));
     for (i=0; i<TILE_WIDTH; i++) {
	  if (lines[i].height == 0) continue;
	  y1 = MIN(y1,lines[i].y);
	  y2 = MAX(y2,lines[i].y+lines[i].height);
     }
     tile->y = MIN(y1,y2);
     rows = MAX(y2-tile->y,1);

     surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,TILE_WIDTH,rows);
     cr = cairo_create(surface);
     set_source_color(cr,(channel&1)?WAVE2:WAVE1);
     for (i=0; i<TILE_WIDTH; i++) {
	  /* One path for all columns is slower, because Cairo then looks
	   * for overlap between them. */
	  cairo_rectangle(cr,i,lines[i].y-tile->y,1,lines[i].height);
	  cairo_fill(cr);
     }
     cairo_destroy(cr);
     cairo_surface_flush(surface);
     stride = cairo_image_surface_get_stride(surface);
     bytes = g_bytes_new_with_free_func
	  (cairo_image_surface_get_data(surface),(gsize)stride*rows,
	   (GDestroyNotify)cairo_surface_destroy,surface);
     tile->texture = gdk_memory_texture_new(TILE_WIDTH,rows,GDK_MEMORY_DEFAULT,
					    bytes,stride);
     g_bytes_unref(bytes);
}

static void draw_waveform(ChunkView *cv, GtkSnapshot *snapshot, gint h)
{
     ViewCache *cache = cv->cache;
     GtkNative *native = gtk_widget_get_native(GTK_WIDGET(cv));
     gdouble scale = get_surface_scale(cv),x0,y0;
     graphene_point_t p;
     gint64 first,col;
     gint xs,xe;
     guint i,j,channels;
     Tile *tile;
     ViewCacheLine *lines,*l;

     /* The scale can change without a new size */
     if (cache->calced != NULL && cache->xres != get_columns(cv)) {
	  view_cache_update(cache,cv->doc->chunk,cv->doc->viewstart,
			    cv->doc->viewend,get_columns(cv),NULL,NULL);
	  chunk_view_queue_update(cv);
     }
     if (cache->calced == NULL || h <= 0) return;

     channels = cache->chunk->format.channels;
     i = (cache->xres/TILE_WIDTH + 2) * channels;
     if (cv->ntiles != i) {
	  clear_tiles(cv);
	  g_free(cv->tiles);
	  cv->tiles = g_malloc0(i * sizeof(*cv->tiles));
	  cv->ntiles = i;
     }

     /* With a fractional scale, the corner of the view can be inside a device 
      * pixel. Start at the edge of one, or the waveform would be blurred. */
     gtk_native_get_surface_transform(native,&x0,&y0);
     if (gtk_widget_compute_point(GTK_WIDGET(cv),GTK_WIDGET(native),
				  &GRAPHENE_POINT_INIT(0,0),&p)) {
	  x0 += p.x;
	  y0 += p.y;
     }
     x0 = round(x0*scale)/scale - x0;
     y0 = round(y0*scale)/scale - y0;

     /* A changed column can also change the lines after it, because they are 
      * joined. Compare the visible lines to find the tiles that changed. */
     first = cache->column - cache->column%TILE_WIDTH;
     i = cv->ntiles/channels;
     lines = g_new(ViewCacheLine,i*TILE_WIDTH);
     for (j=0; j<channels; j++) {
	  view_cache_get_lines(cache,j,first-cache->column,i*TILE_WIDTH,h,
			       cv->scale_factor,scale,lines);
	  for (col=first; col<cache->column+cache->xres; col+=TILE_WIDTH) {
	       tile = &cv->tiles[(col/TILE_WIDTH)%i*channels+j];
	       l = lines + (col-first);
	       xs = MAX(cache->column-col,0);
	       xe = MIN(cache->column+cache->xres-col,TILE_WIDTH);
	       if (tile->texture == NULL || 
		   memcmp(tile->lines+xs,l+xs,(xe-xs)*sizeof(*l)) != 0) {
		    g_clear_object(&tile->texture);
		    draw_tile(tile,j,l);
	       }
	       gtk_snapshot_append_texture
		    (snapshot,tile->texture,&GRAPHENE_RECT_INIT
		     (x0+(col-cache->column)/scale,y0+tile->y/scale,
		      TILE_WIDTH/scale,
		      gdk_texture_get_height(tile->texture)/scale));
	  }
     }
     g_free(lines);
}

static void chunk_view_update_image_main(ChunkView *cv, GtkSnapshot *snapshot,
					 gint w, gint h)
{
     int i,j,y;
     Document *d = cv->doc;
     /* Svart bakgrund */
     fill_rect(snapshot,BACKGROUND,0,0,w,h);
     /* Om det inte finns någon sampling laddad, stanna här. */
     if (d == NULL || d->chunk->length == 0) return;
     /* Rita ut markeringen med speciell färg */
     if (d->selstart != d->selend && d->selstart < d->viewend &&
	 d->selend > d->viewstart) {
	  if (d->selstart > d->viewstart)
	       i = calc_x( cv, d->selstart, w );
	  else 
	       i = 0;
	  if (d->selend < d->viewend)
	       j = calc_x( cv, d->selend, w );
	  else
	       j = w-1;
	  fill_rect(snapshot,SELECTION,i,0,1+j-i,h);
	  
	  // printf("i = %d, j = %d\n",i,j);
     }
     /* Rita gråa streck */
     j = h/d->chunk->format.channels;
     for (i=0; i<d->chunk->format.channels; i++) {
	  y = j/2 + i*j;	  
	  fill_rect(snapshot,BARS,0,y,w,1);
     }
     draw_waveform(cv,snapshot,h);
}

struct draw_mark_data {
     ChunkView *view;
     GtkSnapshot *snapshot;
     gint width,height;
};

static void draw_mark(gchar *label, off_t position, gpointer user_data)
{
     struct draw_mark_data *dd = (struct draw_mark_data *)user_data;
     ChunkView *cv = dd->view;
     GtkWidget *widget = GTK_WIDGET(cv);
     PangoLayout *pl;
     Document *d = cv->doc;
     guint i;
     gint w,h,y;

     if ( position >= d->viewstart && position <= d->viewend ) {
	  i = calc_x( cv, position, dd->width );
	  draw_line(dd->snapshot,MARK,i,dd->height);
	  /* Render the text */
	  pl = gtk_widget_create_pango_layout( widget, label );
	  pango_layout_get_pixel_size(pl,&w,&h);
	  y = font_height+2-pango_layout_get_baseline(pl)/PANGO_SCALE;
	  fill_rect(dd->snapshot,BACKGROUND,i+1,y,w+2,h);
	  draw_text(dd->snapshot,pl,get_color(MARK),i+2,y);
	  g_object_unref(pl);
     }
}

static void draw_time_bars(ChunkView *view, GtkSnapshot *snapshot, 
			   off_t *points, int npoints, 
			   off_t *ignpoints, int nignpoints,
			   gboolean small, gint text)
{
     char buf[32];
     gint c,i,j;
     PangoLayout *pl;
     GtkWidget *widget = GTK_WIDGET(view);
     GdkRGBA color;
     gint width = gtk_widget_get_width(widget);
     gint height = gtk_widget_get_height(widget);
     Document *d = view->doc;
     char *s;
     int ignctr = 0;
     
     gtk_widget_get_color(widget,&color);
     for (c=0; c<npoints; c++) {
	  
	  while (ignctr < nignpoints && ignpoints[ignctr] < points[c])
	       ignctr++;
	  if (ignctr < nignpoints && ignpoints[ignctr] == points[c]) 
	       continue;

	  j = calc_x_noclamp(view, points[c], width);

	  /* printf("draw_time_bars: f=%f, h=%f\n",f,h); */
	  i = small?3:7;
	  /* Above the line is the background of the view, not of the window */
	  fill_rect(snapshot,background_is_dark()?WHITE:BLACK,
		    j,height-font_height-i,1,i);

	  if (text >= 0) {

	       if (text > 0)
		    s = get_time_tail(view->doc->chunk->format.samplerate, 
				      points[c], d->chunk->length,
				      buf, default_timescale_mode);
	       else 
		    s = get_time_head(d->chunk->format.samplerate, 
				      points[c], d->chunk->length,
				      buf, default_timescale_mode);

	       if (s == NULL) continue;
	       
	       
	       /* puts(buf); */
	       pl = gtk_widget_create_pango_layout( widget, buf );
	       pango_layout_get_pixel_size(pl, &i, NULL);
	       draw_text(snapshot,pl,&color,j-i/2,height-font_height);
	       g_object_unref(G_OBJECT(pl));
	  }
     } 
}

static void draw_timescale(ChunkView *view, GtkSnapshot *snapshot, gint width,
			   gint height)
{
     Document *d = view->doc;

     off_t *points,*midpoints,*minorpoints;
     int npoints,nmidpoints,nminorpoints;

     guint midtext,minortext;
     GdkRGBA color;

     /* Draw the horizontal line */
     gtk_widget_get_color(GTK_WIDGET(view),&color);
     gtk_snapshot_append_color(snapshot,&color,&GRAPHENE_RECT_INIT
			       (0,height-font_height,width,1));
     if (d->viewstart == d->viewend) return;
     /* pixels/sec */

     /* We want at least font_width pixels/major point 
      * and 8 pixels/minor point*/
     npoints = width / font_width + 1;
     if (npoints < 3) npoints = 3;
     nmidpoints = npoints;
     nminorpoints = width / 8 + 1;
     if (nminorpoints < npoints) nminorpoints = npoints;
     points = g_malloc(npoints * sizeof(off_t));
     midpoints = g_malloc(nmidpoints * sizeof(off_t));
     minorpoints = g_malloc(nminorpoints * sizeof(off_t));

     minortext = find_timescale_points(d->chunk->format.samplerate, 
				       d->viewstart, d->viewend, 
				       points, &npoints,
				       midpoints, &nmidpoints,
				       minorpoints, &nminorpoints,
				       default_timescale_mode);
			   
     /*
     printf("npoints: %d, pixels/point: %d\n",npoints,
	    width / npoints); 
     printf("nmidpoints: %d, pixels/midpoint: %d\n",nmidpoints,
	    (nmidpoints > 0) ? width / nmidpoints : 0); 
     printf("nminorpoints: %d, pixels/minorpoint: %d\n",nminorpoints,
	    (nminorpoints > 0) ? width / nminorpoints : 0); 
     printf("font_width: %d\n",font_width);
     */

     midtext = minortext;

     if (nminorpoints > 0 && 
	 (width / nminorpoints) < font_width) 
	  minortext = -1;
     else
	  midtext = -1;

     draw_time_bars(view,snapshot,points,npoints,NULL,0,FALSE,0);

     if (midtext >= 0) {
	  draw_time_bars(view,snapshot,midpoints,nmidpoints,points,npoints,FALSE,
			 midtext);
     }

     draw_time_bars(view,snapshot,minorpoints,nminorpoints,points,npoints,TRUE,
		    minortext);

     g_free(points);
     g_free(midpoints);
     g_free(minorpoints);
}

static void draw_all(ChunkView *cv, GtkSnapshot *snapshot, gint width, 
		     gint height)
{
     Document *d = cv->doc;
     guint i;
     gint h;
     struct draw_mark_data dd;
     PangoLayout *pl;

     /* The text size can change while the program runs */
     pl = gtk_widget_create_pango_layout( GTK_WIDGET(cv), "0123456789" );
     pango_layout_get_pixel_size(pl, (gint *)&font_width, 
				 (gint *)&font_height);
     g_object_unref(pl);

     /* The lines end above the time scale */
     h = height;
     if (cv->timescale) h -= font_height;

     chunk_view_update_image_main( cv, snapshot, width, h );

     if (d == NULL) return;

     /* Draw playback indicator */
     if ( (cv->show_bufpos) &&
	  d->playbufpos >= d->viewstart && d->playbufpos <= d->viewend ) {
	  i = calc_x( cv, d->playbufpos, width );
	  draw_line(snapshot,BUFPOS,i,h);
     }
     /* Draw the marks */
     dd.view = cv;
     dd.snapshot = snapshot;
     dd.width = width;
     dd.height = h;
     document_foreach_mark( d, draw_mark, &dd );
     /* Draw the cursor */
     if ( d->cursorpos >= d->viewstart && 
	  d->cursorpos <= d->viewend ) {
	  i = calc_x( cv, d->cursorpos, width );
	  draw_line(snapshot,CURSOR,i,h);
     }
     /* Draw the time scale */
     if (d->chunk && cv->timescale) 
	  draw_timescale( cv, snapshot, width, height );
}

static void chunk_view_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
     gint width = gtk_widget_get_width(widget);
     gint height = gtk_widget_get_height(widget);
     gtk_snapshot_save(snapshot);
     /* Sharp edges also when a pixel is not a whole number of device pixels */
     gtk_snapshot_set_snap(snapshot,GSK_RECT_SNAP_ROUND);
     /* Times and labels at the edges are wider than the view */
     gtk_snapshot_push_clip(snapshot,&GRAPHENE_RECT_INIT(0,0,width,height));
     draw_all(CHUNKVIEW(widget),snapshot,width,height);
     gtk_snapshot_pop(snapshot);
     gtk_snapshot_restore(snapshot);
}

static void chunk_view_measure(GtkWidget *widget, GtkOrientation orientation,
			       int for_size, int *minimum, int *natural,
			       int *minimum_baseline, int *natural_baseline)
{
     *minimum = *natural = 
	  (orientation == GTK_ORIENTATION_HORIZONTAL) ? 300 : 50;
}

static gboolean resized(gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     cv->resize_source = 0;
     g_signal_emit(cv,chunk_view_signals[RESIZED_SIGNAL],0);
     return G_SOURCE_REMOVE;
}

static void chunk_view_size_allocate(GtkWidget *widget, int width, int height,
				     int baseline)
{
     ChunkView *cv = CHUNKVIEW(widget);
     Document *d = cv->doc;
     /* The handler can change other widgets, which isn't allowed here */
     if (width != cv->last_width && cv->resize_source == 0)
	  cv->resize_source = g_idle_add(resized,cv);
     cv->last_width = width;
     /* The height can be different too */
     chunk_view_changed(d,cv);
     if (d == NULL) return;
     /* Call view_cache_update to make sure the view cache knows the new 
      * size. */
     view_cache_update(cv->cache,d->chunk,d->viewstart,d->viewend,
		       get_columns(cv),NULL,NULL);
}

static off_t calc_sample(ChunkView *cv, gdouble x, gdouble xmax)
{
     /* During a drag, the pointer can be outside the view */
     return cv->doc->viewstart + (CLAMP(x,0.0,xmax)/xmax) * 
	  (cv->doc->viewend-cv->doc->viewstart);
}

static void scroll_wheel(ChunkView *cv, int direction)
{
     Document *d = cv->doc;
     gint width = gtk_widget_get_width(GTK_WIDGET(cv));
     gdouble zf;
     off_t ui1,ui2;
     if (d == NULL) return;
     cv->dragstart = cv->dragend = calc_sample(cv,cv->mouse_x,width);
	
     if (direction == -1)	// Scroll wheel down
     {
       if (d->viewend - d->viewstart == width)
	    return;
       zf = 1.0/1.4;
     }
     else if (d->viewend - d->viewstart < 2)
	  zf = 4.0;             // Special case to avoid locking in maximum zoom
     else zf = 1.4;		// Scroll wheel up
     ui1 = cv->dragstart-(cv->dragstart-d->viewstart)*zf;
     ui2 = cv->dragstart+(d->viewend-cv->dragstart)*zf;
     if (ui1 < 0) ui1 = 0;
     if (ui2 < cv->dragstart || ui2 > d->chunk->length) ui2 = d->chunk->length;
     if (ui2 == ui1) {
	  if (ui2 < d->chunk->length)
	       ui2++;
	  else if (ui1 > 0)
	       ui1--;
     }
     document_set_view(d,ui1,ui2);
}

static void chunk_view_scroll(GtkEventControllerScroll *controller, 
			      gdouble dx, gdouble dy, ChunkView *cv)
{
     int i;
     for (i=0; i<abs((int)dy); i++) scroll_wheel(cv,dy > 0.0 ? -1 : 1);
}

static void button_press(ChunkView *cv, GtkGesture *gesture, gdouble x)
{     
     guint button = 
	  gtk_gesture_single_get_button(GTK_GESTURE_SINGLE(gesture));
     GdkModifierType state = gtk_event_controller_get_current_event_state
	  (GTK_EVENT_CONTROLLER(gesture));
     gdouble sp,ep;
     gint width = gtk_widget_get_width(GTK_WIDGET(cv));
     Document *d = cv->doc;
     cv->dragstart = cv->dragend = calc_sample(cv,x,width);
     cv->drag_x = x;

     /* Snap to sel start/end */
     sp = (gdouble)calc_x(cv,d->selstart,width);
     ep = (gdouble)calc_x(cv,d->selend,width);
     if (fabs(x - sp) < 3.0)
	  cv->dragstart = cv->dragend = d->selstart;
     else if (fabs(x - ep) < 3.0)
	  cv->dragstart = cv->dragend = d->selend;

     if ((state & GDK_SHIFT_MASK) != 0 && d->selend != d->selstart) {

	  cv->drag = gesture;
	  
	  /* The right selection endpoint is nearest to dragstart
	   * <=> dragstart > (selstart+selend)/2
	   * <=> 2*dragstart > selstart+selend
	   * <=> dragstart+dragstart > selstart+selend
	   * <=> dragstart-selend > selstart-dragstart
	   * This should be overflow-safe for large values 
	   */
	  if ((button == 1 && 
	       cv->dragstart-d->selend > d->selstart-cv->dragstart) ||
	      (button != 1 &&
	       cv->dragstart-d->selend < d->selstart-cv->dragstart) ) {
	       /* Drag right endpoint */
	       cv->dragstart = d->selstart;
	  } else {
	       /* Drag left endpoint */
	       cv->dragstart = d->selend;
	  }
	  document_set_selection( d, cv->dragstart, cv->dragend );

     } else if (button == 1 || button == 2) {
	  cv->drag = gesture;
	  if (d->selend != d->selstart) {
	       if (d->selstart >= d->viewstart && 
		   cv->dragstart == d->selstart){
		    cv->dragstart = d->selend;
		    cv->dragend = d->selstart;
		    return;
	       } else if (d->selend <= d->viewend &&
			  cv->dragstart == d->selend) {
		    cv->dragstart = d->selstart;
		    cv->dragend = d->selend;
		    return;
	       }
	  }
	  document_set_selection( d, cv->dragstart, cv->dragend );
     } else {
	  /* A right click during a drag takes the drag over */
	  if (cv->drag != NULL) cv->drag = gesture;
	  document_set_cursor(d,cv->dragstart);
     }
}

static void chunk_view_pressed(GtkGestureClick *gesture, gint n_press,
			       gdouble x, gdouble y, ChunkView *cv)
{
     off_t o;
     if (cv->doc == NULL) return;
     button_press(cv,GTK_GESTURE(gesture),x);
     /* Like GDK, start over after a triple click */
     if (gtk_gesture_single_get_button(GTK_GESTURE_SINGLE(gesture)) == 1 && 
	 n_press % 3 == 2) {
	  o = calc_sample(cv,x,gtk_widget_get_width(GTK_WIDGET(cv)));
	  g_signal_emit(cv,chunk_view_signals[DOUBLE_CLICK_SIGNAL],0,&o);
     }
}

static void chunk_view_drag_update(GtkGesture *gesture, 
				   GdkEventSequence *sequence, ChunkView *cv)
{
     Document *d = cv->doc;
     gint width = gtk_widget_get_width(GTK_WIDGET(cv));
     gdouble x,y;
     if (gesture != cv->drag) return;
     gtk_gesture_get_point(gesture,sequence,&x,&y);
     /* GTK repeats the last motion after a redraw. That must not undo what a 
      * key or another button did to the selection. */
     if (x == cv->drag_x) return;
     cv->drag_x = x;
     cv->dragend = calc_sample(cv,x,width);
     document_set_selection ( d, cv->dragstart, cv->dragend );
     if (x < 0.0 || x > width) {
	  if (!cv->autoscroll) {
	       cv->autoscroll = TRUE;
	       cv->autoscroll_start = g_get_monotonic_time();
	  }
	  if (x < 0.0) cv->autoscroll_amount = x;
	  else cv->autoscroll_amount = x - width;
	  chunk_view_autoscroll(NULL,cv->autoscroll_start,cv);
     } else {
	  cv->autoscroll = FALSE;
     }
}

static void chunk_view_drag_end(GtkGesture *gesture, 
				GdkEventSequence *sequence, ChunkView *cv)
{
     if (gesture != cv->drag) return;
     stop_drag(cv);
     describe(cv);
}

static void chunk_view_motion(GtkEventControllerMotion *controller, 
			      gdouble x, gdouble y, ChunkView *cv)
{
     gint x1,x2;
     Document *d = cv->doc;
     gint width = gtk_widget_get_width(GTK_WIDGET(cv));
     cv->mouse_x = x;
     if (d == NULL || cv->drag != NULL || d->selstart == d->selend) return;
     if (d->selstart >= d->viewstart) 
	  x1 = calc_x(cv,d->selstart,width);
     else
	  x1 = -500;
     if (d->selend <= d->viewend)
	  x2 = calc_x(cv,d->selend,width);
     else
	  x2 = -500;
     gtk_widget_set_cursor_from_name
	  (GTK_WIDGET(cv),(fabs(x-(double)x1)<3.0 || fabs(x-(double)x2)<3.0) ?
	   "ew-resize" : NULL);
}

#define FLOAT(x) ((gfloat)(x))

static int chunk_view_autoscroll(gpointer timesource, gint64 current_time,
				 gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     gint64 diff,new_time;
     gfloat smp;
     off_t ismp;
     gint width = gtk_widget_get_width(GTK_WIDGET(cv));

     /* puts("chunk_view_autoscroll"); */

     g_assert(timesource == NULL || timesource == cv->autoscroll_source);

     if (!cv->autoscroll) return 0;
     diff = current_time - cv->autoscroll_start;

     /* printf("diff: %d\n",(int)diff); */
     if (diff > 10000) {

	  cv->autoscroll_start = current_time;
	  /* The view may have moved since the last time */
	  cv->dragend = (cv->autoscroll_amount < 0.0) ? 
	       cv->doc->viewstart : cv->doc->viewend;
	  
	  /* Convert diff -> smp */
	  smp = 0.2 * FLOAT(diff/10000) * 
	       cv->autoscroll_amount *
	       FLOAT(cv->doc->viewend-cv->doc->viewstart)/
	       FLOAT(width);
	  /* Convert smp->ismp, update view and selection */
	  if (smp < 0.0) {
	       ismp = (off_t)(-smp);
	       if (ismp > cv->dragend) {
		    ismp = cv->dragend;
		    cv->autoscroll = FALSE;
	       }
	       cv->dragend -= ismp;
	       document_set_selection(cv->doc,cv->dragend,cv->dragstart);
	       document_set_view(cv->doc, cv->dragend,
				 cv->doc->viewend-ismp);
	  } else {
	       ismp = (off_t)smp;
	       if (cv->dragend+ismp > cv->doc->chunk->length) {
		    ismp = cv->doc->chunk->length - cv->dragend;
		    cv->autoscroll = FALSE;
	       }
	       cv->dragend += ismp;
	       document_set_selection(cv->doc,cv->dragstart,cv->dragend);
	       document_set_view(cv->doc,
				 cv->doc->viewstart+ismp,
				 cv->dragend);
	  }
     } 
     
     if (cv->autoscroll) {
	  new_time = ((current_time / 25000) + 1) * 25000;
	  if (cv->autoscroll_source == NULL)
	       cv->autoscroll_source = 
		    mainloop_time_source_add(new_time,chunk_view_autoscroll,
					     cv);
	  else
	       mainloop_time_source_restart(cv->autoscroll_source,new_time);
     }

     return 0;
}

static void chunk_view_middle_released(GtkGestureClick *gesture, 
				       gint n_press, gdouble x, gdouble y, 
				       ChunkView *cv)
{
     if (cv->doc != NULL) document_play_selection(cv->doc,FALSE,1.0);
}

static void chunk_view_class_init(ChunkViewClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = chunk_view_dispose;
     GTK_WIDGET_CLASS(klass)->measure = chunk_view_measure;
     GTK_WIDGET_CLASS(klass)->size_allocate = chunk_view_size_allocate;
     GTK_WIDGET_CLASS(klass)->snapshot = chunk_view_snapshot;
     gtk_widget_class_set_css_name(GTK_WIDGET_CLASS(klass),"waveform");
     gtk_widget_class_set_accessible_role(GTK_WIDGET_CLASS(klass),
					  GTK_ACCESSIBLE_ROLE_SLIDER);
     klass->double_click = NULL;

     chunk_view_signals[DOUBLE_CLICK_SIGNAL] = 
         g_signal_new("double-click", G_OBJECT_CLASS_TYPE(klass),
		      G_SIGNAL_RUN_FIRST,
		      G_STRUCT_OFFSET(ChunkViewClass,double_click),
		      NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_POINTER);
     chunk_view_signals[RESIZED_SIGNAL] = 
	 g_signal_new("resized", G_OBJECT_CLASS_TYPE(klass),
		      G_SIGNAL_RUN_FIRST,0,NULL,NULL,NULL,G_TYPE_NONE,0);
}

static void chunk_view_init(ChunkView *cv)
{
     GtkWidget *w = GTK_WIDGET(cv);
     GtkGesture *gesture;
     GtkEventController *c;
     int i;
     cv->doc = NULL;
     cv->timescale = TRUE;
     cv->scale_factor = 1.0;
     cv->cache = view_cache_new();
     /* The last one gets the events first. When a second button is pressed, 
      * the right button must come before the others give up. */
     for (i=1; i<=3; i++) {
	  gesture = gtk_gesture_click_new();
	  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture),i);
	  g_signal_connect(gesture,"pressed",G_CALLBACK(chunk_view_pressed),
			   cv);
	  if (i == 2)
	       g_signal_connect(gesture,"released",
				G_CALLBACK(chunk_view_middle_released),cv);
	  g_signal_connect(gesture,"update",
			   G_CALLBACK(chunk_view_drag_update),cv);
	  g_signal_connect(gesture,"end",G_CALLBACK(chunk_view_drag_end),cv);
	  gtk_widget_add_controller(w,GTK_EVENT_CONTROLLER(gesture));
     }
     c = gtk_event_controller_scroll_new
	  (GTK_EVENT_CONTROLLER_SCROLL_VERTICAL | 
	   GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
     g_signal_connect(c,"scroll",G_CALLBACK(chunk_view_scroll),cv);
     gtk_widget_add_controller(w,c);
     c = gtk_event_controller_motion_new();
     g_signal_connect(c,"enter",G_CALLBACK(chunk_view_motion),cv);
     g_signal_connect(c,"motion",G_CALLBACK(chunk_view_motion),cv);
     gtk_widget_add_controller(w,c);
}

void chunk_view_set_document(ChunkView *cv, Document *doc)
{
     if (cv->doc == doc) return;
     stop_drag(cv);
     if (cv->doc != NULL) {
	  g_signal_handlers_disconnect_by_data(cv->doc,cv);
	  g_object_unref(cv->doc);
     }
     cv->doc = doc;
     if (doc != NULL) { 
	  g_object_ref_sink(doc); 
	  g_signal_connect(doc,"view_changed",
			   G_CALLBACK(chunk_view_view_changed),cv);
	  g_signal_connect(doc,"state_changed",
			   G_CALLBACK(chunk_view_state_changed),cv);
	  g_signal_connect(doc,"selection_changed",
			   G_CALLBACK(chunk_view_selection_changed),cv);
	  g_signal_connect(doc,"cursor_changed",
			   G_CALLBACK(chunk_view_cursor_changed),cv);
     } else {
	  /* An empty view releases the chunk */
	  view_cache_update(cv->cache,NULL,0,0,0,NULL,NULL);
	  g_clear_handle_id(&cv->update_source,g_source_remove);
     }
     chunk_view_changed(cv->doc,cv);
}

void chunk_view_set_timescale(ChunkView *cv, gboolean scale_visible)
{
     if (cv->timescale == scale_visible) return;
     cv->timescale = scale_visible;
     chunk_view_changed(cv->doc,cv);
}

static gboolean update_cache(ChunkView *view)
{
     gboolean b;
     gint i,j;     
     gint64 col = view->cache->column;
     b = view_cache_update(view->cache, view->doc->chunk, view->doc->viewstart,
			   view->doc->viewend, get_columns(view), &i, &j);

     /* Move the tiles */
     if (view->cache->column != col) gtk_widget_queue_draw(GTK_WIDGET(view));

     if (!b && view->need_redraw_left != -1) {
	  gtk_widget_queue_draw(GTK_WIDGET(view));
	  view->need_redraw_left = -1;
     }

     if (b && i!=j) {
	  if (view->need_redraw_left == -1) {
	       view->need_redraw_left = i;
	       view->need_redraw_right = j;
	  } else {
	       if (i < view->need_redraw_left) view->need_redraw_left=i;
	       if (j > view->need_redraw_right) view->need_redraw_right=j;
	  }
	  /* Repaint after 20 pixels have been updated or once per second 
	   * or we're just finished. */
	  if (view->need_redraw_right-view->need_redraw_left > 20 || 
	      (view->last_redraw_time != time(0)) ||
	      view_cache_uptodate(view->cache)) {
	       gtk_widget_queue_draw(GTK_WIDGET(view));
	       view->last_redraw_time = time(0);
	       view->need_redraw_left = -1;
	  }
     }
     return b;
}

static gboolean update_cb(gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     if (status_bar_progress_count() == 0 && update_cache(cv))
	  return G_SOURCE_CONTINUE;
     cv->update_source = 0;
     return G_SOURCE_REMOVE;
}

void chunk_view_queue_update(ChunkView *cv)
{
     if (cv->doc != NULL && cv->update_source == 0)
	  cv->update_source = g_idle_add_full(G_PRIORITY_LOW,update_cb,cv,NULL);
}

void chunk_view_force_repaint(ChunkView *cv)
{
     chunk_view_changed(cv->doc,cv);
}

void chunk_view_reload(ChunkView *cv)
{
     view_cache_update(cv->cache,NULL,0,0,0,NULL,NULL);
     chunk_view_changed(cv->doc,cv);
}

void chunk_view_set_scale(ChunkView *cv, gfloat scale)
{
     cv->scale_factor = scale;
     chunk_view_changed(cv->doc,cv);
}
