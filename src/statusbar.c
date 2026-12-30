/*
 * Copyright (C) 2004 2005 2008 2010, Magnus Hjorth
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
#include <stdio.h>

#include "statusbar.h"
#include "mainloop.h"
#include "gettext.h"
#include "main.h"

#define LEFT_MARGIN 4

gboolean status_bar_roll_cursor;

G_DEFINE_TYPE(StatusBar,status_bar,GTK_TYPE_WIDGET)

static int progress_count = 0;

enum { PROGRESS_BEGIN_SIGNAL, PROGRESS_END_SIGNAL, LAST_SIGNAL };
static guint status_bar_signals[LAST_SIGNAL] = { 0 };

static void status_bar_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
     StatusBar *bar = STATUSBAR(widget);
     cairo_t *cr;
     gint h = gtk_widget_get_height(widget);

     if (bar->mode == 1 && bar->bar_width > 0) {
	  cr = gtk_snapshot_append_cairo
	       (snapshot,&GRAPHENE_RECT_INIT(0,0,bar->bar_width,h));
	  set_source_color(cr,PROGRESS);
	  cairo_paint(cr);
	  cairo_destroy(cr);
     }
     GTK_WIDGET_CLASS(status_bar_parent_class)->snapshot(widget,snapshot);
}

static void status_bar_measure(GtkWidget *widget, GtkOrientation orientation,
			       int for_size, int *minimum, int *natural,
			       int *minimum_baseline, int *natural_baseline)
{
     GtkWidget *w;
     int i;
     *minimum = 10;
     if (orientation == GTK_ORIENTATION_VERTICAL)
	  for (w=gtk_widget_get_first_child(widget); w!=NULL;
	       w=gtk_widget_get_next_sibling(w)) {
	       gtk_widget_measure(w,orientation,-1,&i,NULL,NULL,NULL);
	       *minimum = MAX(*minimum,i+2);
	  }
     *natural = *minimum;
}

static void place_label(GtkLabel *label, gint x)
{
     GtkAllocation al = { x, 2 };
     GtkRequisition req;
     if (!gtk_widget_should_layout(GTK_WIDGET(label))) return;
     gtk_widget_get_preferred_size(GTK_WIDGET(label),&req,NULL);
     al.width = req.width;
     al.height = req.height;
     gtk_widget_size_allocate(GTK_WIDGET(label),&al,-1);
}

static void status_bar_size_allocate(GtkWidget *widget, int width, int height,
				     int baseline)
{
     StatusBar *sb = STATUSBAR(widget);
     place_label(sb->fresh_label,LEFT_MARGIN);
     place_label(sb->progress_label,LEFT_MARGIN);
     place_label(sb->cursor,LEFT_MARGIN);
     place_label(sb->view,sb->view_x);
     place_label(sb->sel,sb->sel_x);
}

static void status_bar_dispose(GObject *object)
{
     GtkWidget *w;
     while ((w = gtk_widget_get_first_child(GTK_WIDGET(object))) != NULL)
	  gtk_widget_unparent(w);
     G_OBJECT_CLASS(status_bar_parent_class)->dispose(object);
}

static void status_bar_init(StatusBar *sb)
{
     GtkWidget *w = GTK_WIDGET(sb);

     sb->mode = 2;
     sb->fresh_label = GTK_LABEL(gtk_label_new(_("(no file loaded)")));
     sb->progress_label = GTK_LABEL(gtk_label_new(""));
     sb->cursor = GTK_LABEL(gtk_label_new(""));
     sb->view = GTK_LABEL(gtk_label_new(""));
     sb->sel = GTK_LABEL(gtk_label_new(""));
     gtk_widget_set_parent(GTK_WIDGET(sb->fresh_label),w);
     gtk_widget_set_parent(GTK_WIDGET(sb->progress_label),w);
     gtk_widget_set_parent(GTK_WIDGET(sb->cursor),w);
     gtk_widget_set_parent(GTK_WIDGET(sb->view),w);
     gtk_widget_set_parent(GTK_WIDGET(sb->sel),w);
     /* The labels don't shrink, so in a narrow window they can be wider than
      * the status bar. */
     gtk_widget_set_overflow(w,GTK_OVERFLOW_HIDDEN);
}

static void status_bar_class_init(StatusBarClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = status_bar_dispose;
     GTK_WIDGET_CLASS(klass)->snapshot = status_bar_snapshot;
     GTK_WIDGET_CLASS(klass)->measure = status_bar_measure;
     GTK_WIDGET_CLASS(klass)->size_allocate = status_bar_size_allocate;
     klass->progress_begin = NULL;
     klass->progress_end = NULL;
     status_bar_signals[PROGRESS_BEGIN_SIGNAL] = 
	  g_signal_new("progress-begin", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_FIRST,
		       G_STRUCT_OFFSET(StatusBarClass,progress_begin),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
     status_bar_signals[PROGRESS_END_SIGNAL] = 
	  g_signal_new("progress-end", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_FIRST,
		       G_STRUCT_OFFSET(StatusBarClass,progress_end),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}

GtkWidget *status_bar_new(void)
{
     return GTK_WIDGET(g_object_new(status_bar_get_type(),NULL));
}

static void status_bar_set_mode(StatusBar *sb, gint mode)
{
     gint old_mode;
     if (mode == sb->mode) return;
     old_mode = sb->mode;
     switch (sb->mode) {
     case 0:
	  gtk_widget_set_visible(GTK_WIDGET(sb->cursor),FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(sb->view),FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(sb->sel),FALSE);
	  break;
     case 1:
	  gtk_widget_set_visible(GTK_WIDGET(sb->progress_label),FALSE);
	  progress_count --;
	  break;
     case 2:
	  gtk_widget_set_visible(GTK_WIDGET(sb->fresh_label),FALSE);
	  break;
     }
     switch (mode) {
     case 0:
	  /* The labels aren't shown here since they may need to be
	   * laid out one by one. Instead, that is handled in
	   * status_bar_set_info. */
	  break;
     case 1:
	  gtk_widget_set_visible(GTK_WIDGET(sb->progress_label),TRUE);
	  sb->progress_cur = 0;
	  sb->progress_max = 1;
	  sb->bar_width = 0;
	  progress_count ++;
	  sb->progress_break = FALSE;
	  break;
     case 2:
	  gtk_widget_set_visible(GTK_WIDGET(sb->fresh_label),TRUE);
	  break;
     }
     sb->mode = mode;
     if (old_mode == 1) 
	  g_signal_emit(sb,status_bar_signals[PROGRESS_END_SIGNAL],0);
     if (mode == 1) 
	  g_signal_emit(sb,status_bar_signals[PROGRESS_BEGIN_SIGNAL],0);
     gtk_widget_queue_draw(GTK_WIDGET(sb));
}

void status_bar_reset(StatusBar *sb)
{
     status_bar_set_mode(sb,2);
}

void status_bar_set_info(StatusBar *sb, off_t cursorpos, gboolean is_rolling,
			 off_t viewstart, off_t viewend, off_t selstart,
			 off_t selend, off_t samplerate, off_t maxvalue)
{
     gchar buf[256];
     gboolean cdif=FALSE,vdif=FALSE,sdif=FALSE,mdif;
     guint p;
     GtkRequisition req;

     /* What needs to be updated? */
     if (sb->mode != 0) {	  
	  mdif = TRUE;
     } else {	  
	  if (XOR(is_rolling,sb->rolling))
	       cdif = TRUE;
	  else if (is_rolling && status_bar_roll_cursor)
	       cdif = (cursorpos < sb->cur) || (cursorpos > sb->cur+samplerate/20);
	  else 
	       cdif = (!is_rolling && sb->cur != cursorpos);	  

	  vdif = (sb->vs != viewstart) || (sb->ve != viewend);
	  if (selstart == selend)
	       sdif = (sb->ss != sb->se);
	  else
	       sdif = (sb->ss != selstart) || (sb->se != selend);
	  if (maxvalue > sb->max) {
	       mdif = TRUE;
	  } else 
	       mdif = FALSE;
     }     

     /* Hide other labels */
     status_bar_set_mode(sb,0);

     p = LEFT_MARGIN;
     /* Update cursor info */
     if (cdif || mdif) {
	  if (is_rolling && !status_bar_roll_cursor)
	       strcpy(buf,_("Cursor: running"));
	  else {
	       strcpy(buf,_("Cursor: "));
	       get_time(samplerate,cursorpos,maxvalue,buf+strlen(buf),
			default_time_mode);
	  }
	  gtk_label_set_text(sb->cursor,buf);
	  sb->cur = cursorpos;
	  sb->rolling = is_rolling;
     }
     if (mdif) {
	  gtk_widget_set_visible(GTK_WIDGET(sb->cursor),TRUE);
	  gtk_widget_get_preferred_size(GTK_WIDGET(sb->cursor),&req,NULL);
	  /* add some extra margin to be able to handle
	   * larger values and a LOT of extra margin if using
	   * 'Samples' display mode (slightly hackish I admit)
	   */
	  if (default_time_mode != 2) 
	       p = p + req.width + req.width/4;
	  else
	       p = p + req.width + req.width/2;
     }
     /* Update view info */
     if (vdif || mdif) {
	  g_snprintf(buf,150,_("View: [ %s - %s ]"),
		     get_time(samplerate,viewstart,maxvalue,buf+150,
			      default_time_mode),
		     get_time(samplerate,viewend,maxvalue,buf+200,
			      default_time_mode));
	  gtk_label_set_text(sb->view,buf);
	  sb->vs = viewstart;
	  sb->ve = viewend;
     }
     if (mdif) {
	  sb->view_x = p;
	  gtk_widget_set_visible(GTK_WIDGET(sb->view),TRUE);
	  gtk_widget_get_preferred_size(GTK_WIDGET(sb->view),&req,NULL);
	  if (default_time_mode != 2)
	       p = p + req.width + 10;
	  else
	       p = p + req.width + req.width/4;
     }
     /* Update selection info */
     if (sdif || mdif) {
	  if (selstart != selend) {
	       g_snprintf(buf,150,_("Selection: %s+%s"),
			  get_time(samplerate,selstart,maxvalue,buf+150,
				   default_time_mode),
			  get_time(samplerate,selend-selstart,maxvalue,
				   buf+200,default_time_mode));
	       gtk_label_set_text(sb->sel,buf);
	  } else
	       gtk_label_set_text(sb->sel,"");
	  sb->ss = selstart;
	  sb->se = selend;
     }
     if (mdif) {
	  sb->sel_x = p;
	  gtk_widget_set_visible(GTK_WIDGET(sb->sel),TRUE);
	  gtk_widget_queue_allocate(GTK_WIDGET(sb));
     }
     /* Update the max value */
     sb->max = maxvalue;
}

void status_bar_begin_progress(StatusBar *sb, off_t progress_length, 
			       gchar *description)
{
     gchar *c;
     if (description == NULL && sb->mode != 1) description=_("Processing data");
     if (description != NULL) {
	  c = g_strdup_printf(_("%s... (Press ESC to cancel)"),description);
	  gtk_label_set_text(sb->progress_label,c);
	  g_free(c);
     }
     status_bar_set_mode(sb,1);
     sb->progress_max = progress_length;
     sb->progress_cur = 0;
}

void status_bar_end_progress(StatusBar *sb)
{
     /* The progress-end handler shows the current values. */
     if (sb != NULL && sb->mode == 1) status_bar_reset(sb);
}

gboolean status_bar_progress(StatusBar *sb, off_t progress)
{
     guint bw;
     gfloat f;

     sb->progress_cur += progress;    
     f = ((gfloat)sb->progress_cur)/((gfloat)sb->progress_max);
     if (f > 1.0) f = 1.0;
     f *= (gfloat)gtk_widget_get_width(GTK_WIDGET(sb));
     bw = (guint)f;
     if (bw != sb->bar_width) gtk_widget_queue_draw(GTK_WIDGET(sb));
     sb->bar_width = bw;
     /* Outside progress mode, the main loop could close the window while the 
      * caller is still using it. */
     idle_work_flag = (sb->mode != 1);
     while (!idle_work_flag) mainloop();
     return sb->progress_break;
}

off_t status_bar_get_progress(StatusBar *sb)
{
     return sb->progress_cur;
}

void status_bar_break_progress(StatusBar *sb)
{
     sb->progress_break = TRUE;
}

int status_bar_progress_count(void)
{
     return progress_count;
}
