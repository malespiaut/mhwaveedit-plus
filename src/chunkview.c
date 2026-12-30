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
#ifdef GDK_WINDOWING_X11
#include <gdk/gdkx.h>
#endif

G_DEFINE_TYPE(ChunkView,chunk_view,GTK_TYPE_DRAWING_AREA)

static guint font_height=0,font_width=0;

enum { VIEW_CHANGED_SIGNAL, SELECTION_CHANGED_SIGNAL, CURSOR_CHANGED_SIGNAL, 
       CHUNK_CHANGED_SIGNAL, DOUBLE_CLICK_SIGNAL, LAST_SIGNAL };
static guint chunk_view_signals[LAST_SIGNAL] = { 0 };

static void chunk_view_redraw_samples(ChunkView *cv, off_t start, off_t end);
static gint calc_x(ChunkView *cv, off_t sample, off_t width);
static int chunk_view_autoscroll(gpointer timesource, gint64 current_time,
				 gpointer user_data);

static void chunk_view_changed(Document *d, gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     gtk_widget_queue_draw(GTK_WIDGET(cv));
}

static void chunk_view_state_changed(Document *d, gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     /* A drag goes on, but the file may be shorter now */
     cv->dragstart = MIN(cv->dragstart,d->chunk->length);
     chunk_view_changed(d,cv);
}

static void chunk_view_selection_changed(Document *d, gpointer user_data)
{
     off_t os,oe,ns,ne;

     ChunkView *cv = CHUNKVIEW(user_data);

     /* Calculate the user-visible part of the old selection */
     os = MAX(d->viewstart, d->old_selstart);
     oe = MIN(d->viewend,   d->old_selend);
     
     /* Calculate user-visible part of the new selection */
     ns = MAX(d->viewstart, d->selstart);
     ne = MIN(d->viewend,   d->selend);

     /* Different cases:
      *  1. Neither the old nor the new selection is in view.
      *  2. The old selection wasn't in view but the new is..
      *  3. The new selection is in view but the old wasn't..
      *  4. Both are in view and overlap
      *  5. Both are in view and don't overlap
      */

     if (os >= oe && ns >= ne) {
	  /* Case 1 - Do nothing */
     } else if (os >= oe) {
	  /* Case 2 - Draw the entire new sel. */
	  chunk_view_redraw_samples(cv,ns,ne);
     } else if (ns >= ne) {
	  /* Case 3 - Redraw the old sel. */
	  chunk_view_redraw_samples(cv,os,oe);
     } else if ((ns >= os && ns < oe) || (os >= ns && os < ne)) {
	  /* Case 4 - Redraw the changes on both sides */
	  if (os != ns)
	       chunk_view_redraw_samples(cv,MIN(os,ns),MAX(os,ns));
	  if (oe != ne)
	       chunk_view_redraw_samples(cv,MIN(oe,ne),MAX(oe,ne));
     } else {
	  /* Case 5 - Redraw both selections */
	  chunk_view_redraw_samples(cv,os,oe);
	  chunk_view_redraw_samples(cv,ns,ne);
     }
     
}

static void chunk_view_cursor_changed(Document *d, gboolean rolling, 
				      gpointer user_data)
{     
     ChunkView *cv = CHUNKVIEW(user_data);
     GtkAllocation al;
     off_t pos[4];
     int npos,pix[4],npix,i,p,j, w;

     gtk_widget_get_allocation(GTK_WIDGET(cv),&al);
     w = al.width;
     npos = 0;
     pos[npos++] = d->old_cursorpos;
     pos[npos++] = d->cursorpos;
     if (cv->show_bufpos) {
	  pos[npos++] = d->old_playbufpos;
	  pos[npos++] = d->playbufpos;
     }
     npix = npos;
     for (i=0; i<npos; i++)
	  pix[i]=calc_x(cv,pos[i],w);
     while (npix > 0 && pix[0] == pix[1]) {
	  pix[0] = pix[2]; pix[1] = pix[3];
	  npix -= 2;
     }
     for (i=0; i<npix; i++) {
	  if (pix[i] > -1 && pix[i] < w)
	       gtk_widget_queue_draw_area(GTK_WIDGET(cv),pix[i],0,1,
					  cv->image_height);
     }
}

static void stop_drag(ChunkView *cv)
{
     cv->drag = NULL;
     cv->autoscroll = FALSE;
}

static void chunk_view_destroy (GtkWidget *widget)
{
     ChunkView *cv = CHUNKVIEW(widget);
     stop_drag(cv);
     if (cv->autoscroll_source != NULL) 
	  mainloop_time_source_free(cv->autoscroll_source);
     cv->autoscroll_source = NULL;
     if (cv->doc != NULL) {
	  g_signal_handlers_disconnect_by_data(cv->doc,cv);
	  g_object_unref(cv->doc);
     }
     cv->doc = NULL;
     GTK_WIDGET_CLASS(chunk_view_parent_class)->destroy(widget);
     if (cv->cache) view_cache_free(cv->cache);
     cv->cache = NULL;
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


static void fill_rect(cairo_t *cr, enum Color c, gint x, gint y, gint w, 
		      gint h)
{
     set_source_color(cr,c);
     cairo_rectangle(cr,x,y,w,h);
     cairo_fill(cr);
}

static void chunk_view_update_image_main(ChunkView *cv, cairo_t *cr,
					 guint xs, guint xe)
{
     int i,j,y;
     gint w,h;
     GtkWidget *wid = GTK_WIDGET(cv);
     Document *d = cv->doc;
     GtkAllocation al;
     gtk_widget_get_allocation(wid,&al);
     w = al.width;
     h = al.height;
     if (cv->timescale) h-=font_height;
     if (xe < xs) return;
     /* Svart bakgrund */
     fill_rect(cr,BACKGROUND,xs,0,1+xe-xs,h);
     /* Om det inte finns någon sampling laddad, stanna här. */
     if (d == NULL || d->chunk->length == 0) return;
     /* Rita ut markeringen med speciell färg */
     if (d->selstart != d->selend && d->selstart < d->viewend &&
	 d->selend > d->viewstart) {
	  if (d->selstart > d->viewstart)
	       i = calc_x( cv, d->selstart, w );
	  else 
	       i = 0;
	  if (i < xs) i=xs;
	  if (i <= xe) {
	       if (d->selend < d->viewend)
		    j = calc_x( cv, d->selend, w );
	       else
		    j = xe;
	       if (j > xe) j = xe;
	       if (j >= xs) fill_rect(cr,SELECTION,i,0,1+j-i,h);
	  }
	  
	  // printf("i = %d, j = %d\n",i,j);
     }
     /* Rita gråa streck */
     j = h/d->chunk->format.channels;
     for (i=0; i<d->chunk->format.channels; i++) {
	  y = j/2 + i*j;	  
	  fill_rect(cr,BARS,xs,y,1+xe-xs,1);
     }
     /* Drawing one pixel to the left of xs is a workaround. Some part of the
      * code seems to draw one pixel wrong to the left. */
     view_cache_draw_part(cv->cache, cr, (xs==0)?0:xs-1, xe, h, 
			  cv->scale_factor);
}

struct draw_mark_data {
     ChunkView *view;
     const GdkRectangle *area;
     cairo_t *cr;
     gint height;
};

static void draw_mark(gchar *label, off_t position, gpointer user_data)
{
     struct draw_mark_data *dd = (struct draw_mark_data *)user_data;
     ChunkView *cv = dd->view;
     const GdkRectangle *area = dd->area;
     GtkWidget *widget = GTK_WIDGET(cv);
     PangoLayout *pl;
     GtkAllocation al;
     Document *d = cv->doc;
     guint i;

     gtk_widget_get_allocation(widget,&al);
     if ( position >= d->viewstart && position <= d->viewend ) {
	  i = calc_x( cv, position, al.width );
	  /* The label is one digit, font_width is the width of ten */
	  if (area->x <= i+2+font_width/10 && area->x+area->width > i) {
	       fill_rect(dd->cr,MARK,i,0,1,dd->height);
	       /* Render the text */
	       pl = gtk_widget_create_pango_layout( widget, label );
	       cairo_move_to(dd->cr,i+2,font_height+2);
	       pango_cairo_show_layout_line(
		    dd->cr,pango_layout_get_line_readonly(pl,0));
	       g_object_unref(pl);
	  }
     }
}

static void draw_time_bars(ChunkView *view, cairo_t *cr, 
			   off_t *points, int npoints, 
			   off_t *ignpoints, int nignpoints,
			   gboolean small, gint text)
{
     char buf[32];
     gint c,i,j;
     PangoLayout *pl;
     GtkWidget *widget = GTK_WIDGET(view);
     GtkStyle *style = gtk_widget_get_style(widget);
     GtkAllocation al;
     Document *d = view->doc;
     char *s;
     int ignctr = 0;
     
     gtk_widget_get_allocation(widget,&al);
     for (c=0; c<npoints; c++) {
	  
	  while (ignctr < nignpoints && ignpoints[ignctr] < points[c])
	       ignctr++;
	  if (ignctr < nignpoints && ignpoints[ignctr] == points[c]) 
	       continue;

	  j = calc_x_noclamp(view, points[c], al.width);

	  /* printf("draw_time_bars: f=%f, h=%f\n",f,h); */
	  i = small?3:7;
	  fill_rect(cr,WHITE,j,al.height-font_height-i,1,i+1);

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
	       gdk_cairo_set_source_color(cr,&style->fg[GTK_STATE_NORMAL]);
	       cairo_move_to(cr,j-i/2,al.height-font_height);
	       pango_cairo_show_layout(cr,pl);
	       g_object_unref(G_OBJECT(pl));
	  }
     } 
}

static void draw_timescale(ChunkView *view, const GdkRectangle *area,
			   cairo_t *cr, gboolean text)
{
     GtkWidget *widget = GTK_WIDGET(view);
     GtkAllocation al;
     Document *d = view->doc;

     off_t *points,*midpoints,*minorpoints;
     int npoints,nmidpoints,nminorpoints;

     guint midtext,minortext;

     gtk_widget_get_allocation(widget,&al);

     /* Draw the horizontal line */
     fill_rect(cr,WHITE,area->x,al.height-font_height,area->width,1);
     if (d->viewstart == d->viewend) return;
     /* pixels/sec */

     /* We want at least font_width pixels/major point 
      * and 8 pixels/minor point*/
     npoints = al.width / font_width + 1;
     if (npoints < 3) npoints = 3;
     nmidpoints = npoints;
     nminorpoints = al.width / 8 + 1;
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
	    al.width / npoints); 
     printf("nmidpoints: %d, pixels/midpoint: %d\n",nmidpoints,
	    (nmidpoints > 0) ? al.width / nmidpoints : 0); 
     printf("nminorpoints: %d, pixels/minorpoint: %d\n",nminorpoints,
	    (nminorpoints > 0) ? al.width / nminorpoints : 0); 
     printf("font_width: %d\n",font_width);
     */

     midtext = minortext;

     if (nminorpoints > 0 && 
	 (al.width / nminorpoints) < font_width) 
	  minortext = -1;
     else
	  midtext = -1;

     draw_time_bars(view,cr,points,npoints,NULL,0,FALSE,text ? 0 : -1);

     if (midtext >= 0) {
	  draw_time_bars(view,cr,midpoints,nmidpoints,points,npoints,FALSE,
			 text ? midtext : -1);
     }

     draw_time_bars(view,cr,minorpoints,nminorpoints,points,npoints,TRUE,
		    text ? minortext : -1);

     g_free(points);
     g_free(midpoints);
     g_free(minorpoints);
}

static gboolean chunk_view_draw(GtkWidget *widget, cairo_t *cr)
{
     ChunkView *cv = CHUNKVIEW(widget);
     Document *d = cv->doc;
     GtkAllocation al;
     GdkRectangle area;
     guint i;
     gint h;
     struct draw_mark_data dd;
     gboolean redraw_timescale=FALSE, redraw_text=FALSE;

     /* Only a part of the view may need redrawing */
     if (!gdk_cairo_get_clip_rectangle(cr,&area)) return FALSE;

     gtk_widget_get_allocation(widget,&al);
     /* printf("Draw: (%d,%d)+(%d,%d)\n",area.x,area.y,area.width,
	area.height); */
     chunk_view_update_image_main( cv, cr, area.x, area.x + area.width - 1 );

     if (d == NULL) return FALSE;

     /* Determine if the time scale or text/bars at the bottom needs
      * redrawing */
     if (cv->timescale) 
	  if (area.y+area.height > cv->image_height-7) {
	       redraw_timescale=TRUE;
	       if (area.y+area.height > cv->image_height)
		    redraw_text = TRUE;
	  }

     /* The lines end above the time scale */
     h = al.height;
     if (cv->timescale) h -= font_height;

     /* Draw playback indicator */
     if ( (cv->show_bufpos) &&
	  d->playbufpos >= d->viewstart && d->playbufpos <= d->viewend ) {
	  i = calc_x( cv, d->playbufpos, al.width );
	  if (area.x <= i && area.x+area.width > i)
	       fill_rect(cr,BUFPOS,i,0,1,h);
     }
     /* Draw the marks */
     dd.view = cv;
     dd.area = &area;
     dd.cr = cr;
     dd.height = h;
     document_foreach_mark( d, draw_mark, &dd );
     /* Draw the cursor */
     if ( d->cursorpos >= d->viewstart && 
	  d->cursorpos <= d->viewend ) {
	  i = calc_x( cv, d->cursorpos, al.width );
	  if (area.x <= i && area.x+area.width > i)
	       fill_rect(cr,CURSOR,i,0,1,h);
     }
     /* Draw the time scale */
     if (d->chunk && cv->timescale && redraw_timescale) 
	  draw_timescale( cv, &area, cr, redraw_text );
     return FALSE;
}


static void chunk_view_get_preferred_width(GtkWidget *widget, gint *minimum,
					   gint *natural)
{
     *minimum = *natural = 300;
}

static void chunk_view_get_preferred_height(GtkWidget *widget, gint *minimum,
					    gint *natural)
{
     *minimum = *natural = 50;
}

static void chunk_view_size_allocate(GtkWidget *widget, GtkAllocation *all)
{
     ChunkView *cv = CHUNKVIEW(widget);
     Document *d = cv->doc;
     GTK_WIDGET_CLASS(chunk_view_parent_class)->size_allocate(widget,all);
     cv->image_width = all->width;
     cv->image_height = all->height;
     if (cv->timescale) cv->image_height -= font_height;
     if (d == NULL) return;
     /* Call view_cache_update to make sure the view cache knows the new 
      * size. */
     view_cache_update(cv->cache,d->chunk,d->viewstart,d->viewend,
		       all->width,NULL,NULL);
}

static off_t calc_sample(ChunkView *cv, gfloat x, gfloat xmax)
{
     return cv->doc->viewstart + (x/xmax) * 
	  (cv->doc->viewend-cv->doc->viewstart);
}

static void scroll_wheel(ChunkView *cv, gdouble mouse_x, int direction)
{
     Document *d = cv->doc;
     GtkAllocation al;
     gfloat zf;
     off_t ui1,ui2;
     if (d == NULL) return;
     gtk_widget_get_allocation(GTK_WIDGET(cv),&al);
     /* During a drag, the pointer can be outside the view */
     cv->dragstart = cv->dragend = 
	  calc_sample( cv, CLAMP(mouse_x,0.0,al.width), (gfloat)al.width);
	
     if (direction == -1)	// Scroll wheel down
     {
       if (d->viewend - d->viewstart == al.width)
	    return;
       zf = 1.0/1.4;
     }
     else if (d->viewend - d->viewstart < 2)
	  zf = 4.0;             // Special case to avoid locking in maximum zoom
     else zf = 1.4;		// Scroll wheel up
     ui1 = cv->dragstart-(off_t)((gfloat)(cv->dragstart-d->viewstart))*zf;
     ui2 = cv->dragstart+(off_t)((gfloat)(d->viewend-cv->dragstart))*zf;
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

/* Converts the delta of a wheel event to clicks. */
static gdouble wheel_clicks(gdouble delta)
{
     gdouble d = fabs(delta);
     /* Under Wayland, a click is 1.0 (Mutter, Weston) or 1.5 (KWin, wlroots, 
      * Smithay). 3.0 can be both, so it counts as two clicks. */
     if (d >= 1.0)
	  d = (fmod(d,1.0) == 0.0 && fmod(d,1.5) != 0.0) ? d :
	       MAX(1.0,trunc(d/1.5));
     /* KWin sends 0.7 for a whole click of a high resolution wheel */
     else if (fabs(d-0.7) < 0.001)
	  d = 1.0;
     /* Smithay sends each part of a click */
     else
	  d /= 1.5;
     return copysign(d,delta);
}

static void chunk_view_scroll(GtkEventControllerScroll *controller, 
			      gdouble dx, gdouble dy, ChunkView *cv)
{
     GdkEvent *event = gtk_get_current_event();
     GdkDevice *device = gdk_event_get_source_device(event);
     gdouble x,y;
     int step;
     gdk_event_get_coords(event,&x,&y);
     if (gdk_device_get_source(device) == GDK_SOURCE_MOUSE) {
	  dy = wheel_clicks(dy);
	  if (fabs(dy) >= 1.0) cv->scroll = 0.0;
     }
     gdk_event_free(event);
     /* Not 1.0, because the sum of ten times 0.1 is slightly less */
     for (cv->scroll += dy; fabs(cv->scroll) > 0.999; cv->scroll -= step) {
	  step = cv->scroll > 0.0 ? 1 : -1;
	  scroll_wheel(cv,x,-step);
     }
}

static void button_press(ChunkView *cv, GtkGesture *gesture, gdouble x)
{     
     guint button = 
	  gtk_gesture_single_get_button(GTK_GESTURE_SINGLE(gesture));
     GdkModifierType state = 0;
     gdouble sp,ep;
     GtkAllocation al;
     Document *d = cv->doc;
     gtk_get_current_event_state(&state);
     gtk_widget_get_allocation(GTK_WIDGET(cv),&al);
     cv->dragstart = cv->dragend = 
	  calc_sample( cv, x, (gfloat)al.width);

     /* Snap to sel start/end */
     sp = (gdouble)calc_x(cv,d->selstart,al.width);
     ep = (gdouble)calc_x(cv,d->selend,al.width);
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

static void chunk_view_pressed(GtkGestureMultiPress *gesture, gint n_press,
			       gdouble x, gdouble y, ChunkView *cv)
{
     off_t o;
     if (cv->doc == NULL) return;
     button_press(cv,GTK_GESTURE(gesture),x);
     /* Like GDK, start over after a triple click */
     if (gtk_gesture_single_get_button(GTK_GESTURE_SINGLE(gesture)) == 1 && 
	 n_press % 3 == 2) {
	  o = calc_sample(cv,x,(gfloat)gtk_widget_get_allocated_width
			  (GTK_WIDGET(cv)));
	  g_signal_emit(cv,chunk_view_signals[DOUBLE_CLICK_SIGNAL],0,&o);
     }
}

static void chunk_view_drag_update(GtkGesture *gesture, 
				   GdkEventSequence *sequence, ChunkView *cv)
{
     Document *d = cv->doc;
     GtkAllocation al;
     gdouble x,y;
     if (gesture != cv->drag) return;
     gtk_gesture_get_point(gesture,sequence,&x,&y);
     gtk_widget_get_allocation(GTK_WIDGET(cv),&al);
     if (x < al.width)
	  cv->dragend = calc_sample ( cv, (x > 0.0) ? x : 0.0, 
				      (gfloat)al.width );
     else
	  cv->dragend = d->viewend;
     document_set_selection ( d, cv->dragstart, cv->dragend );
     if (x < 0.0 || x > al.width) {
	  if (!cv->autoscroll) {
	       cv->autoscroll = TRUE;
	       cv->autoscroll_start = g_get_monotonic_time();
	  }
	  if (x < 0.0) cv->autoscroll_amount = x;
	  else cv->autoscroll_amount = x - al.width;
	  chunk_view_autoscroll(NULL,cv->autoscroll_start,cv);
     } else {
	  cv->autoscroll = FALSE;
     }
}

static void chunk_view_drag_end(GtkGesture *gesture, 
				GdkEventSequence *sequence, ChunkView *cv)
{
     if (gesture == cv->drag) stop_drag(cv);
}

static void chunk_view_motion(GtkEventControllerMotion *controller, 
			      gdouble x, gdouble y, ChunkView *cv)
{
     gint x1,x2;
     static GdkCursor *arrows=NULL;
     GtkWidget *widget = GTK_WIDGET(cv);
     Document *d = cv->doc;
     GtkAllocation al;
     if (d == NULL || cv->drag != NULL || d->selstart == d->selend) return;
     gtk_widget_get_allocation(widget,&al);
     if (d->selstart >= d->viewstart) 
	  x1 = calc_x(cv,d->selstart,al.width);
     else
	  x1 = -500;
     if (d->selend <= d->viewend)
	  x2 = calc_x(cv,d->selend,al.width);
     else
	  x2 = -500;
     if (fabs(x-(double)x1)<3.0 || fabs(x-(double)x2)<3.0) {
	  if (arrows == NULL)
	       arrows = gdk_cursor_new(GDK_SB_H_DOUBLE_ARROW);
	  gdk_window_set_cursor(gtk_widget_get_window(widget),arrows);
     } else {
	  gdk_window_set_cursor(gtk_widget_get_window(widget),NULL);
     }
}

#define FLOAT(x) ((gfloat)(x))

static int chunk_view_autoscroll(gpointer timesource, gint64 current_time,
				 gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(user_data);
     gint64 diff,new_time;
     gfloat smp;
     off_t ismp;
     GtkAllocation al;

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
	  gtk_widget_get_allocation(GTK_WIDGET(cv),&al);
	  smp = 0.2 * FLOAT(diff/10000) * 
	       cv->autoscroll_amount *
	       FLOAT(cv->doc->viewend-cv->doc->viewstart)/
	       FLOAT(al.width);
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

static void chunk_view_middle_released(GtkGestureMultiPress *gesture, 
				       gint n_press, gdouble x, gdouble y, 
				       ChunkView *cv)
{
     if (cv->doc != NULL) document_play_selection(cv->doc,FALSE,1.0);
}

#ifdef GDK_WINDOWING_X11
/* With smooth scrolling, GDK loses the first wheel step after the pointer
 * enters the window. Without it, the X server sends whole steps, also for
 * touchpads. */
static void chunk_view_realize(GtkWidget *widget, gpointer user_data)
{
     GdkWindow *w = gtk_widget_get_window(widget);
     if (GDK_IS_X11_WINDOW(w))
	  gdk_window_set_events(w,gdk_window_get_events(w) & 
				~GDK_SMOOTH_SCROLL_MASK);
}
#endif

static void chunk_view_class_init(ChunkViewClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     wc->destroy = chunk_view_destroy;
     wc->draw = chunk_view_draw;
     wc->get_preferred_width = chunk_view_get_preferred_width;
     wc->get_preferred_height = chunk_view_get_preferred_height;
     wc->size_allocate = chunk_view_size_allocate;
     klass->double_click = NULL;

     chunk_view_signals[DOUBLE_CLICK_SIGNAL] = 
         g_signal_new("double-click", G_OBJECT_CLASS_TYPE(klass),
		      G_SIGNAL_RUN_FIRST,
		      G_STRUCT_OFFSET(ChunkViewClass,double_click),
		      NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_POINTER);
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
	  gesture = gtk_gesture_multi_press_new(w);
	  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture),i);
	  g_signal_connect(gesture,"pressed",G_CALLBACK(chunk_view_pressed),
			   cv);
	  if (i == 2)
	       g_signal_connect(gesture,"released",
				G_CALLBACK(chunk_view_middle_released),cv);
	  g_signal_connect(gesture,"update",
			   G_CALLBACK(chunk_view_drag_update),cv);
	  g_signal_connect(gesture,"end",G_CALLBACK(chunk_view_drag_end),cv);
	  give_controller(w,gesture);
     }
     c = gtk_event_controller_scroll_new
	  (w,GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
     g_signal_connect(c,"scroll",G_CALLBACK(chunk_view_scroll),cv);
     give_controller(w,c);
#ifdef GDK_WINDOWING_X11
     g_signal_connect(w,"realize",G_CALLBACK(chunk_view_realize),NULL);
#endif
     /* In GTK 3, the motion controller doesn't ask for the events */
     gtk_widget_add_events(w,GDK_POINTER_MOTION_MASK);
     c = gtk_event_controller_motion_new(w);
     g_signal_connect(c,"motion",G_CALLBACK(chunk_view_motion),cv);
     give_controller(w,c);
     if (!font_height) {
	  PangoLayout *pl;
	  pl = gtk_widget_create_pango_layout( GTK_WIDGET(cv), "0123456789" );
	  pango_layout_get_pixel_size(pl, (gint *)&font_width, 
				      (gint *)&font_height);
	  g_object_unref(pl);
     }
}

GtkWidget *chunk_view_new(void)
{
     return GTK_WIDGET(g_object_new(chunk_view_get_type(),NULL));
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
			   G_CALLBACK(chunk_view_changed),cv);
	  g_signal_connect(doc,"state_changed",
			   G_CALLBACK(chunk_view_state_changed),cv);
	  g_signal_connect(doc,"selection_changed",
			   G_CALLBACK(chunk_view_selection_changed),cv);
	  g_signal_connect(doc,"cursor_changed",
			   G_CALLBACK(chunk_view_cursor_changed),cv);
     }
     chunk_view_changed(cv->doc,cv);
}

static void chunk_view_redraw_samples(ChunkView *cv, off_t start, off_t end)
{
     guint startpix,endpix;
     GtkAllocation al;

     gtk_widget_get_allocation(GTK_WIDGET(cv),&al);
     startpix = calc_x(cv,start,al.width);
     endpix = calc_x(cv,end,al.width);

     /* printf("Calling queue_draw on: (%d,%d)+(%d,%d)\n",startpix,0,
	    1+endpix-startpix,al.height-
	    (cv->timescale?font_height:0)); */

     gtk_widget_queue_draw_area(GTK_WIDGET(cv),startpix,0,1+endpix-startpix,
				al.height-
				(cv->timescale?font_height:0));
}

void chunk_view_set_timescale(ChunkView *cv, gboolean scale_visible)
{
     if (cv->timescale == scale_visible) return;
     cv->timescale = scale_visible;
     if (scale_visible) cv->image_height -= font_height;
     else cv->image_height += font_height;
     chunk_view_changed(cv->doc,cv);
}

gboolean chunk_view_update_cache(ChunkView *view)
{
     gboolean b;
     gint i,j;     
     b = view_cache_update(view->cache, view->doc->chunk, view->doc->viewstart,
			   view->doc->viewend, view->image_width, &i, &j);

     if (!b && view->need_redraw_left != -1) {
	  gtk_widget_queue_draw_area(GTK_WIDGET(view),
				     view->need_redraw_left,
				     0,view->need_redraw_right-
				     view->need_redraw_left,
				     view->image_height);	      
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
	       gtk_widget_queue_draw_area(GTK_WIDGET(view),
					  view->need_redraw_left,
					  0,view->need_redraw_right-
					  view->need_redraw_left,
					  view->image_height);
	       view->last_redraw_time = time(0);
	       view->need_redraw_left = -1;
	  }
     }
     return b;
}

void chunk_view_force_repaint(ChunkView *cv)
{
     chunk_view_changed(cv->doc,cv);
}

void chunk_view_set_scale(ChunkView *cv, gfloat scale)
{
     cv->scale_factor = scale;
     chunk_view_changed(cv->doc,cv);
}
