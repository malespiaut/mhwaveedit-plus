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
#include "worker.h"

gboolean status_bar_roll_cursor;

G_DEFINE_TYPE(StatusBar,status_bar,GTK_TYPE_WIDGET)

/* Time in ms between updates of the progress. An operation that ends before the 
 * first one doesn't change the look of the status bar. */
#define PROGRESS_INTERVAL 50

static int progress_count = 0;

/* The worker thread writes the progress and the main thread shows it */
G_LOCK_DEFINE_STATIC(progress);

enum { PROGRESS_BEGIN_SIGNAL, PROGRESS_END_SIGNAL, LAST_SIGNAL };
static guint status_bar_signals[LAST_SIGNAL] = { 0 };

/* The labels can be wider than the status bar in a narrow window. They must not
 * widen the window, so the width isn't requested here. */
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
	       *minimum = MAX(*minimum,i);
	  }
     *natural = *minimum;
}

static void status_bar_size_allocate(GtkWidget *widget, int width, int height,
				     int baseline)
{
     StatusBar *sb = STATUSBAR(widget);
     GtkWidget *w;
     GtkAllocation al = { 0, 0, 0, height };
     int i;
     for (w=gtk_widget_get_first_child(widget); w!=NULL;
	  w=gtk_widget_get_next_sibling(w)) {
	  if (!gtk_widget_should_layout(w)) continue;
	  if (w == GTK_WIDGET(sb->progress_bar)) {
	       /* GtkProgressBar doesn't fill its height, so scale it. */
	       gtk_widget_measure(w,GTK_ORIENTATION_VERTICAL,-1,&i,NULL,NULL,
				  NULL);
	       gtk_widget_allocate(w,width,i,-1,
				   gsk_transform_scale(NULL,1,
						       (float)height/i));
	       continue;
	  }
	  gtk_widget_measure(w,GTK_ORIENTATION_HORIZONTAL,-1,&i,NULL,NULL,NULL);
	  al.width = MAX(i,width);
	  /* Clip the end of the text */
	  if (gtk_widget_get_direction(widget) == GTK_TEXT_DIR_RTL)
	       al.x = width - al.width;
	  gtk_widget_size_allocate(w,&al,-1);
     }
}

static void status_bar_dispose(GObject *object)
{
     StatusBar *sb = STATUSBAR(object);
     GtkWidget *w;
     /* An operation can still have a reference to it */
     if (sb->mode == 1) progress_count --;
     sb->mode = -1;
     g_clear_handle_id(&sb->timer,g_source_remove);
     while ((w = gtk_widget_get_first_child(GTK_WIDGET(object))) != NULL)
	  gtk_widget_unparent(w);
     G_OBJECT_CLASS(status_bar_parent_class)->dispose(object);
}

static void status_bar_finalize(GObject *object)
{
     g_free(STATUSBAR(object)->new_description);
     G_OBJECT_CLASS(status_bar_parent_class)->finalize(object);
}

static void add_child(StatusBar *sb, GtkWidget *w)
{
     gtk_widget_set_parent(w,GTK_WIDGET(sb));
     gtk_widget_set_visible(w,FALSE);
}

static void add_text(StatusBar *sb, GtkWidget *w)
{
     gtk_widget_set_margin_start(w,4);
     gtk_widget_set_margin_top(w,2);
     gtk_widget_set_halign(w,GTK_ALIGN_START);
     gtk_widget_set_valign(w,GTK_ALIGN_START);
     add_child(sb,w);
}

static GtkLabel *new_info_label(StatusBar *sb)
{
     PangoAttrList *attrs = pango_attr_list_new();
     GtkLabel *label = GTK_LABEL(gtk_label_new(""));
     /* The width must not depend on the digits. Some fonts have kerning between
      * tabular digits. */
     pango_attr_list_insert(attrs,
			    pango_attr_font_features_new("tnum, kern=0"));
     gtk_label_set_attributes(label,attrs);
     pango_attr_list_unref(attrs);
     gtk_label_set_xalign(label,0);
     gtk_box_append(sb->info_box,GTK_WIDGET(label));
     return label;
}

static void status_bar_init(StatusBar *sb)
{
     sb->mode = 2;
     sb->fresh_label = GTK_LABEL(gtk_label_new(_("(no file loaded)")));
     add_text(sb,GTK_WIDGET(sb->fresh_label));
     gtk_widget_set_visible(GTK_WIDGET(sb->fresh_label),TRUE);

     /* The label is drawn on top of the bar */
     sb->progress_bar = GTK_PROGRESS_BAR(gtk_progress_bar_new());
     gtk_widget_set_name(GTK_WIDGET(sb->progress_bar),"status-progress");
     add_child(sb,GTK_WIDGET(sb->progress_bar));
     sb->progress_label = GTK_LABEL(gtk_label_new(""));
     add_text(sb,GTK_WIDGET(sb->progress_label));

     sb->info_box = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10));
     add_text(sb,GTK_WIDGET(sb->info_box));
     sb->cursor = new_info_label(sb);
     sb->view = new_info_label(sb);
     sb->sel = new_info_label(sb);

     gtk_widget_set_overflow(GTK_WIDGET(sb),GTK_OVERFLOW_HIDDEN);
}

static void status_bar_class_init(StatusBarClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = status_bar_dispose;
     G_OBJECT_CLASS(klass)->finalize = status_bar_finalize;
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

static void show_mode(StatusBar *sb)
{
     gtk_widget_set_visible(GTK_WIDGET(sb->info_box),sb->mode == 0);
     gtk_widget_set_visible(GTK_WIDGET(sb->progress_bar),sb->mode == 1);
     gtk_widget_set_visible(GTK_WIDGET(sb->progress_label),sb->mode == 1);
     gtk_widget_set_visible(GTK_WIDGET(sb->fresh_label),sb->mode == 2);
}

static gboolean show_progress(gpointer user_data)
{
     StatusBar *sb = STATUSBAR(user_data);
     gchar *description,*c;
     gdouble f = 1.0;
     G_LOCK(progress);
     description = g_steal_pointer(&sb->new_description);
     if (sb->progress_cur < sb->progress_max)
	  f = ((gdouble)sb->progress_cur)/((gdouble)sb->progress_max);
     G_UNLOCK(progress);
     if (description != NULL) {
	  c = g_strdup_printf(_("%s... (Press ESC to cancel)"),description);
	  gtk_label_set_text(sb->progress_label,c);
	  g_free(c);
	  g_free(description);
     }
     if (f != gtk_progress_bar_get_fraction(sb->progress_bar))
	  gtk_progress_bar_set_fraction(sb->progress_bar,f);
     show_mode(sb);
     return G_SOURCE_CONTINUE;
}

static void status_bar_set_mode(StatusBar *sb, gint mode)
{
     gint old_mode;
     if (mode == sb->mode || sb->mode < 0) return;
     old_mode = sb->mode;
     sb->mode = mode;
     if (old_mode == 1) {
	  progress_count --;
	  g_clear_handle_id(&sb->timer,g_source_remove);
     }
     if (mode == 1) {
	  progress_count ++;
	  sb->progress_break = FALSE;
	  sb->timer = g_timeout_add(PROGRESS_INTERVAL,show_progress,sb);
     } else
	  show_mode(sb);
     if (old_mode == 1) 
	  g_signal_emit(sb,status_bar_signals[PROGRESS_END_SIGNAL],0);
     if (mode == 1) 
	  g_signal_emit(sb,status_bar_signals[PROGRESS_BEGIN_SIGNAL],0);
}

void status_bar_reset(StatusBar *sb)
{
     status_bar_set_mode(sb,2);
}

void status_bar_update_color(void)
{
     static GtkCssProvider *provider = NULL;
     gchar *color,*css;
     if (provider == NULL) {
	  provider = gtk_css_provider_new();
	  gtk_style_context_add_provider_for_display
	       (gdk_display_get_default(),GTK_STYLE_PROVIDER(provider),
		GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
     }
     color = gdk_rgba_to_string(get_color(PROGRESS));
     css = g_strdup_printf("#status-progress > trough,"
			   "#status-progress > trough > progress "
			   "{ all: unset; min-height: 1px; }"
			   "#status-progress > trough > progress "
			   "{ background-color: %s; }",color);
     gtk_css_provider_load_from_string(provider,css);
     g_free(css);
     g_free(color);
}

/* Makes the label at least as wide as this text */
static void reserve_width(GtkLabel *label, const gchar *text)
{
     int i;
     gtk_label_set_text(label,text);
     gtk_widget_measure(GTK_WIDGET(label),GTK_ORIENTATION_HORIZONTAL,-1,&i,
			NULL,NULL,NULL);
     gtk_widget_set_size_request(GTK_WIDGET(label),i,-1);
}

static void set_cursor_text(gchar *buf, off_t samplerate, off_t pos, off_t max)
{
     strcpy(buf,_("Cursor: "));
     get_time(samplerate,pos,max,buf+strlen(buf),default_time_mode);
}

static void set_view_text(gchar *buf, off_t samplerate, off_t start, off_t end,
			  off_t max)
{
     g_snprintf(buf,150,_("View: [ %s - %s ]"),
		get_time(samplerate,start,max,buf+150,default_time_mode),
		get_time(samplerate,end,max,buf+200,default_time_mode));
}

void status_bar_set_info(StatusBar *sb, off_t cursorpos, gboolean is_rolling,
			 off_t viewstart, off_t viewend, off_t selstart,
			 off_t selend, off_t samplerate, off_t maxvalue)
{
     gchar buf[256];
     gboolean cdif=FALSE,vdif=FALSE,sdif=FALSE,mdif;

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

     /* The labels keep their places until there are longer times to show */
     if (mdif) {
	  gtk_widget_set_size_request(GTK_WIDGET(sb->cursor),-1,-1);
	  reserve_width(sb->cursor,_("Cursor: running"));
	  set_cursor_text(buf,samplerate,maxvalue,maxvalue);
	  reserve_width(sb->cursor,buf);
	  gtk_widget_set_size_request(GTK_WIDGET(sb->view),-1,-1);
	  set_view_text(buf,samplerate,maxvalue,maxvalue,maxvalue);
	  reserve_width(sb->view,buf);
     }
     /* Update cursor info */
     if (cdif || mdif) {
	  if (is_rolling && !status_bar_roll_cursor)
	       strcpy(buf,_("Cursor: running"));
	  else
	       set_cursor_text(buf,samplerate,cursorpos,maxvalue);
	  gtk_label_set_text(sb->cursor,buf);
	  sb->cur = cursorpos;
	  sb->rolling = is_rolling;
     }
     /* Update view info */
     if (vdif || mdif) {
	  set_view_text(buf,samplerate,viewstart,viewend,maxvalue);
	  gtk_label_set_text(sb->view,buf);
	  sb->vs = viewstart;
	  sb->ve = viewend;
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
     /* Update the max value */
     sb->max = maxvalue;
}

void status_bar_begin_progress(StatusBar *sb, off_t progress_length, 
			       gchar *description)
{
     if (!worker_is_current()) {
	  if (description == NULL && sb->mode != 1) 
	       description=_("Processing data");
	  status_bar_set_mode(sb,1);
     }
     G_LOCK(progress);
     if (description != NULL) {
	  g_free(sb->new_description);
	  sb->new_description = g_strdup(description);
     }
     sb->progress_max = progress_length;
     sb->progress_cur = 0;
     G_UNLOCK(progress);
}

void status_bar_end_progress(StatusBar *sb)
{
     /* The operation may have more parts. worker.c calls this at the end. */
     if (worker_is_current()) return;
     /* The progress-end handler shows the current values. */
     if (sb != NULL && sb->mode == 1) status_bar_reset(sb);
}

gboolean status_bar_progress(StatusBar *sb, off_t progress)
{
     G_LOCK(progress);
     sb->progress_cur += progress;
     G_UNLOCK(progress);
     if (worker_is_current()) return worker_cancelled();
     /* Outside progress mode, the main loop could close the window while the 
      * caller is still using it. */
     idle_work_flag = (sb->mode != 1);
     while (!idle_work_flag) mainloop();
     return sb->progress_break;
}

off_t status_bar_get_progress(StatusBar *sb)
{
     off_t r;
     G_LOCK(progress);
     r = sb->progress_cur;
     G_UNLOCK(progress);
     return r;
}

void status_bar_break_progress(StatusBar *sb)
{
     sb->progress_break = TRUE;
     worker_cancel(sb);
}

int status_bar_progress_count(void)
{
     return progress_count;
}
