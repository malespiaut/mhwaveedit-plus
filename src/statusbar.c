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

#include "statusbar.h"
#include "gettext.h"
#include "main.h"
#include "worker.h"

G_DEFINE_TYPE(StatusBar,status_bar,GTK_TYPE_BOX)

/* Time in ms between updates of the progress */
#define PROGRESS_INTERVAL 50

/* An operation that ends before this time (in microseconds) isn't shown, because
 * the row would only make the window jump */
#define SHOW_DELAY 500000

static int progress_count = 0;

/* The worker thread writes the progress and the main thread shows it */
G_LOCK_DEFINE_STATIC(progress);

enum { PROGRESS_BEGIN_SIGNAL, PROGRESS_END_SIGNAL, LAST_SIGNAL };
static guint status_bar_signals[LAST_SIGNAL] = { 0 };

static void status_bar_dispose(GObject *object)
{
     StatusBar *sb = STATUSBAR(object);
     /* An operation can still have a reference to it */
     if (sb->active) progress_count --;
     sb->active = FALSE;
     g_clear_handle_id(&sb->timer,g_source_remove);
     gtk_widget_dispose_template(GTK_WIDGET(object),status_bar_get_type());
     G_OBJECT_CLASS(status_bar_parent_class)->dispose(object);
}

static void status_bar_finalize(GObject *object)
{
     g_free(STATUSBAR(object)->new_description);
     G_OBJECT_CLASS(status_bar_parent_class)->finalize(object);
}

static void status_bar_init(StatusBar *sb)
{
     gtk_widget_init_template(GTK_WIDGET(sb));
}

static void status_bar_class_init(StatusBarClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = status_bar_dispose;
     G_OBJECT_CLASS(klass)->finalize = status_bar_finalize;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/statusbar.ui");
     gtk_widget_class_bind_template_child(wc,StatusBar,description);
     gtk_widget_class_bind_template_child(wc,StatusBar,progress_bar);
     gtk_widget_class_bind_template_child(wc,StatusBar,percent);
     gtk_widget_class_bind_template_callback(wc,status_bar_break_progress);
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

static gboolean show_progress(gpointer user_data)
{
     StatusBar *sb = STATUSBAR(user_data);
     gchar *description,*c;
     gdouble f = 1.0;
     gint64 time = g_get_monotonic_time() - sb->start;
     G_LOCK(progress);
     if (sb->progress_cur < sb->progress_max)
	  f = ((gdouble)sb->progress_cur)/((gdouble)sb->progress_max);
     /* If it's more than half done after the delay, it may end soon */
     if (time < (f > 0.5 ? 2 : 1) * SHOW_DELAY) {
	  G_UNLOCK(progress);
	  return G_SOURCE_CONTINUE;
     }
     description = g_steal_pointer(&sb->new_description);
     G_UNLOCK(progress);
     if (description != NULL) {
	  c = g_strdup_printf(_("%s…"),description);
	  gtk_label_set_text(sb->description,c);
	  g_free(c);
	  g_free(description);
     }
     gtk_progress_bar_set_fraction(sb->progress_bar,f);
     c = g_strdup_printf("%d%%",(int)(f*100.0));
     gtk_label_set_text(sb->percent,c);
     g_free(c);
     if (!gtk_widget_get_visible(GTK_WIDGET(sb))) {
	  gtk_widget_set_visible(GTK_WIDGET(sb),TRUE);
	  c = g_strdup_printf(_("%s Press Escape to cancel."),
			      gtk_label_get_text(sb->description));
	  status_bar_announce(sb,c);
	  g_free(c);
     }
     return G_SOURCE_CONTINUE;
}

void status_bar_announce(StatusBar *sb, const gchar *text)
{
     /* The status bar itself may be hidden */
     GtkRoot *r = gtk_widget_get_root(GTK_WIDGET(sb));
     if (r != NULL)
	  gtk_accessible_announce(GTK_ACCESSIBLE(r),text,
				  GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_MEDIUM);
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
     css = g_strdup_printf("#status-progress > trough > progress "
			   "{ background-color: %s; }",color);
     gtk_css_provider_load_from_string(provider,css);
     g_free(css);
     g_free(color);
}

void status_bar_begin_progress(StatusBar *sb, off_t progress_length, 
			       gchar *description)
{
     if (!worker_is_current() && !sb->active) {
	  if (description == NULL) description=_("Processing data");
	  sb->active = TRUE;
	  sb->start = g_get_monotonic_time();
	  sb->timer = g_timeout_add(PROGRESS_INTERVAL,show_progress,sb);
	  progress_count ++;
	  g_signal_emit(sb,status_bar_signals[PROGRESS_BEGIN_SIGNAL],0);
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
     if (sb == NULL || !sb->active) return;
     sb->active = FALSE;
     progress_count --;
     g_clear_handle_id(&sb->timer,g_source_remove);
     gtk_widget_set_visible(GTK_WIDGET(sb),FALSE);
     g_signal_emit(sb,status_bar_signals[PROGRESS_END_SIGNAL],0);
}

gboolean status_bar_progress(StatusBar *sb, off_t progress)
{
     G_LOCK(progress);
     sb->progress_cur += progress;
     G_UNLOCK(progress);
     return worker_cancelled();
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
     worker_cancel(sb);
}

int status_bar_progress_count(void)
{
     return progress_count;
}
