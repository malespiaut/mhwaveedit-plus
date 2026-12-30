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

G_DEFINE_TYPE(ChunkView,chunk_view,GTK_TYPE_DRAWING_AREA)

static guint font_height=0,font_width=0;

enum { VIEW_CHANGED_SIGNAL, SELECTION_CHANGED_SIGNAL, CURSOR_CHANGED_SIGNAL, 
       CHUNK_CHANGED_SIGNAL, DOUBLE_CLICK_SIGNAL, LAST_SIGNAL };
static guint chunk_view_signals[LAST_SIGNAL] = { 0 };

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
					 gint w, gint h)
{
     int i,j,y;
     Document *d = cv->doc;
     /* Svart bakgrund */
     fill_rect(cr,BACKGROUND,0,0,w,h);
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
	  fill_rect(cr,SELECTION,i,0,1+j-i,h);
	  
	  // printf("i = %d, j = %d\n",i,j);
     }
     /* Rita gråa streck */
     j = h/d->chunk->format.channels;
     for (i=0; i<d->chunk->format.channels; i++) {
	  y = j/2 + i*j;	  
	  fill_rect(cr,BARS,0,y,w,1);
     }
     view_cache_draw_part(cv->cache, cr, 0, w-1, h, cv->scale_factor);
}

struct draw_mark_data {
     ChunkView *view;
     cairo_t *cr;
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

     if ( position >= d->viewstart && position <= d->viewend ) {
	  i = calc_x( cv, position, dd->width );
	  fill_rect(dd->cr,MARK,i,0,1,dd->height);
	  /* Render the text */
	  pl = gtk_widget_create_pango_layout( widget, label );
	  cairo_move_to(dd->cr,i+2,font_height+2);
	  pango_cairo_show_layout_line(
	       dd->cr,pango_layout_get_line_readonly(pl,0));
	  g_object_unref(pl);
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
	  fill_rect(cr,WHITE,j,height-font_height-i,1,i+1);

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
	       gdk_cairo_set_source_rgba(cr,&color);
	       cairo_move_to(cr,j-i/2,height-font_height);
	       pango_cairo_show_layout(cr,pl);
	       g_object_unref(G_OBJECT(pl));
	  }
     } 
}

static void draw_timescale(ChunkView *view, cairo_t *cr, gint width, 
			   gint height)
{
     Document *d = view->doc;

     off_t *points,*midpoints,*minorpoints;
     int npoints,nmidpoints,nminorpoints;

     guint midtext,minortext;

     /* Draw the horizontal line */
     fill_rect(cr,WHITE,0,height-font_height,width,1);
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

     draw_time_bars(view,cr,points,npoints,NULL,0,FALSE,0);

     if (midtext >= 0) {
	  draw_time_bars(view,cr,midpoints,nmidpoints,points,npoints,FALSE,
			 midtext);
     }

     draw_time_bars(view,cr,minorpoints,nminorpoints,points,npoints,TRUE,
		    minortext);

     g_free(points);
     g_free(midpoints);
     g_free(minorpoints);
}

static void chunk_view_draw(GtkDrawingArea *area, cairo_t *cr, gint width,
			    gint height, gpointer user_data)
{
     ChunkView *cv = CHUNKVIEW(area);
     Document *d = cv->doc;
     guint i;
     gint h;
     struct draw_mark_data dd;

     /* The lines end above the time scale */
     h = height;
     if (cv->timescale) h -= font_height;

     chunk_view_update_image_main( cv, cr, width, h );

     if (d == NULL) return;

     /* Draw playback indicator */
     if ( (cv->show_bufpos) &&
	  d->playbufpos >= d->viewstart && d->playbufpos <= d->viewend ) {
	  i = calc_x( cv, d->playbufpos, width );
	  fill_rect(cr,BUFPOS,i,0,1,h);
     }
     /* Draw the marks */
     dd.view = cv;
     dd.cr = cr;
     dd.width = width;
     dd.height = h;
     document_foreach_mark( d, draw_mark, &dd );
     /* Draw the cursor */
     if ( d->cursorpos >= d->viewstart && 
	  d->cursorpos <= d->viewend ) {
	  i = calc_x( cv, d->cursorpos, width );
	  fill_rect(cr,CURSOR,i,0,1,h);
     }
     /* Draw the time scale */
     if (d->chunk && cv->timescale) draw_timescale( cv, cr, width, height );
}

static void chunk_view_resize(GtkDrawingArea *area, gint width, gint height)
{
     ChunkView *cv = CHUNKVIEW(area);
     Document *d = cv->doc;
     cv->image_width = width;
     if (d == NULL) return;
     /* Call view_cache_update to make sure the view cache knows the new 
      * size. */
     view_cache_update(cv->cache,d->chunk,d->viewstart,d->viewend,width,NULL,
		       NULL);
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
     if (gesture == cv->drag) stop_drag(cv);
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
     GTK_DRAWING_AREA_CLASS(klass)->resize = chunk_view_resize;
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
     gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(cv),300);
     gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(cv),50);
     gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(cv),chunk_view_draw,NULL,
				    NULL);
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
			   G_CALLBACK(chunk_view_changed),cv);
	  g_signal_connect(doc,"cursor_changed",
			   G_CALLBACK(chunk_view_cursor_changed),cv);
     }
     chunk_view_changed(cv->doc,cv);
}

void chunk_view_set_timescale(ChunkView *cv, gboolean scale_visible)
{
     if (cv->timescale == scale_visible) return;
     cv->timescale = scale_visible;
     chunk_view_changed(cv->doc,cv);
}

gboolean chunk_view_update_cache(ChunkView *view)
{
     gboolean b;
     gint i,j;     
     b = view_cache_update(view->cache, view->doc->chunk, view->doc->viewstart,
			   view->doc->viewend, view->image_width, &i, &j);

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

void chunk_view_force_repaint(ChunkView *cv)
{
     chunk_view_changed(cv->doc,cv);
}

void chunk_view_set_scale(ChunkView *cv, gfloat scale)
{
     cv->scale_factor = scale;
     chunk_view_changed(cv->doc,cv);
}
