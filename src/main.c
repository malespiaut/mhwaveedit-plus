/*
 * Copyright (C) 2002 2003 2004 2005 2007 2008 2010 2011 2012, Magnus Hjorth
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

#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <gtk/gtk.h>
#include "mainloop.h"
#include "mainwindow.h"
#include "datasource.h"
#include "player.h"
#include "chunk.h"
#include "sound.h"
#include "main.h"
#include "inifile.h"
#include "um.h"
#include "effectbrowser.h"
#include "soxdialog.h"
#include "sox.h"
#include "statusbar.h"
#include "ladspadialog.h"
#include "gettext.h"
#include "session.h"
#include "sessiondialog.h"

gboolean quality_mode = TRUE;
static gboolean ladspa = TRUE;

const char *strip_context(const char *s)
{
     const char *c;
     if (s[0] == '|') {
	  c = strchr(s+1,'|');
	  if (c != NULL) return c+1;
     } 
     return s;
}

static int idle_work(gpointer csource, gpointer user_data)
{
     if (!idle_work_flag) {
	  idle_work_flag = TRUE;
	  return 1;
     }     
     if (status_bar_progress_count() > 0) return 1;
     if (mainwindow_update_caches()) return 1;
     return -1;
}

static void startup(GtkApplication *app, gpointer user_data)
{
     GDBusConnection *bus;

     /* By default, GLib kills the process if the session bus goes away */
     bus = g_application_get_dbus_connection(G_APPLICATION(app));
     if (bus != NULL) g_dbus_connection_set_exit_on_close(bus,FALSE);

     /* Call init functions. */
     inifile_init();
     sound_init();
     session_init();

     /* Setup some global flags from inifile */
     status_bar_roll_cursor=inifile_get_gboolean("rollCursor",FALSE);
     view_follow_strict_flag = inifile_get_gboolean("centerCursor",TRUE);
     autoplay_mark_flag = inifile_get_gboolean("autoPlayMark",FALSE);
     varispeed_reset_flag = inifile_get_gboolean("speedReset",FALSE);
     varispeed_smooth_flag = inifile_get_gboolean("speedSmooth",TRUE);
     dataformat_get_from_inifile("playerFallback",TRUE,
				 &player_fallback_format);
     chunk_filter_use_floating_tempfiles = 
	  inifile_get_gboolean("tempfilesFP",TRUE);
     dither_editing = inifile_get_guint32("ditherEditing",DITHER_MINIMAL);
     if (dither_editing < 0 || dither_editing > DITHER_MAX)
	  dither_editing = DITHER_MINIMAL;
     dither_playback = inifile_get_gboolean("ditherPlayback",DITHER_NONE);
     if (dither_playback < 0 || dither_playback > DITHER_MAX)
	  dither_playback = DITHER_NONE;
     sample_convert_mode = inifile_get_guint32("sampleMode",CONVERT_MODE_NOOFFS);
     if (sample_convert_mode < 0 || sample_convert_mode > CONVERT_MODE_MAX)
	  sample_convert_mode = CONVERT_MODE_NOOFFS;

     mainwindow_objects = list_object_new(FALSE);
     document_objects = list_object_new(FALSE);

     default_time_mode = inifile_get_guint32(INI_SETTING_TIME_DISPLAY,0);
     if (default_time_mode > 6) default_time_mode = 0;
     default_timescale_mode = 
	  inifile_get_guint32(INI_SETTING_TIME_DISPLAY_SCALE,1);
     if (default_timescale_mode > 6) default_timescale_mode = 0;

     /* Some color related stuff */
     set_custom_colors(NULL);

     /* Register effects */
     effect_register_init();
     if (ladspa) ladspa_dialog_register();
     sox_dialog_register();

     um_use_gtk = TRUE;

     mainwindow_register_shortcuts(app);

     /* Add low priority idle function */
     mainloop_constant_source_add(idle_work,NULL,TRUE);
}

static void activate(GtkApplication *app, gpointer user_data)
{
     if (!session_dialog()) gtk_window_present(GTK_WINDOW(mainwindow_new()));
}

static void open_files(GtkApplication *app, GFile **files, gint n_files, 
		       gchar *hint, gpointer user_data)
{
     gint i;
     gchar *c;
     for (i=0; i<n_files; i++) {
	  c = g_file_get_path(files[i]);
	  gtk_window_present(GTK_WINDOW(mainwindow_new_with_file(c,TRUE)));
	  g_free(c);
     }
}

static void shutdown_app(GtkApplication *app, gpointer user_data)
{
     player_stop();
     if (playing_document != NULL) {
	  g_object_unref(playing_document);
	  playing_document = NULL;
     }
     sound_quit();
     effect_browser_shutdown();
     inifile_quit();
     session_quit();
     g_assert ( chunk_alive_count() == 0 && datasource_count() == 0);     
}

int main(int argc, char **argv)
{
     int i,n=1;
     GtkApplication *app;
     gboolean b;
     gchar *c;

     /* Set default locale */
     setlocale(LC_ALL,"");

     /* This must be the same for all locales */
     setlocale(LC_NUMERIC, "POSIX");

    /* Disable gtk's ability to set the locale. */
    /* If gtk is allowed to set the locale, then it will override the above */
    /* setlocale for LC_NUMERIC. */
     gtk_disable_setlocale();

#ifdef ENABLE_NLS
     /* Setup message domain */
     bindtextdomain("mhwaveedit", LOCALEDIR);
     textdomain("mhwaveedit");
     bind_textdomain_codeset("mhwaveedit", "UTF-8");
#endif

     floating_point_check();


     /* Check for "terminating" options that don't require starting GTK. */
     for (i=1; i<argc; i++) {
	  if (!strcmp(argv[i],"--version")) { 
	       puts(PROGRAM_VERSION_STRING); 
	       return 0; 
	  } else if (!strcmp(argv[i],"--help")) {	       
               printf(_("Syntax: %s [files]\n"),argv[0]);
               return 0;
	  } else if (!strcmp(argv[i],"--test")) {
		puts(_("Testing conversion functions:"));
		b = conversion_selftest();
		puts(_("Testing conversion functions finished."));
		b = sox_dialog_selftest() || b;
		return b ? 1 : 0;
	  } else if (!strcmp(argv[i],"--perftest")) {
	       conversion_performance_test();
	       return 0;
	  } else if (!strcmp(argv[i],"--")) break;
     }

     /* Setup GTK */
     gtk_init(&argc,&argv);

     /* Check for options. */
     for (i=1; i<argc; i++) {
	  if (!strcmp(argv[i],"--no-ladspa")) {
	       ladspa = FALSE;	       
	  } else if (!strcmp(argv[i],"--driver")) {
	       i++;
	       if (i == argc)
		    console_message(_("Expected driver name after "
				      "--driver option"));
	       else
		    driver_option = argv[i];
	  } else if (!strcmp(argv[i],"--")) break;
	  else if (argv[i][0] == '-') {
	       c = g_strdup_printf(_("Unknown option '%s'"),argv[i]);
	       console_message(c);
	       g_free(c);
	       return 1;
	  }
     }

     /* Only the files are left on the command line. GApplication doesn't take
      * an absolute path for an option or an URI. */
     b = TRUE;
     for (i=1;i<argc;i++) {	  
	  if (b && !strcmp(argv[i],"--")) b = FALSE;
	  else if (b && !strcmp(argv[i],"--driver")) { i++; continue; }
	  else if (b && argv[i][0] == '-') continue;
	  else {
	       /* GFile removes ".." without looking at symbolic links */
	       c = strstr(argv[i],"..") ? realpath(argv[i],NULL) : NULL;
	       argv[n++] = c ? c : make_filename_rooted(argv[i]);
	  }
     }

     /* Crash recovery needs one process for each instance */
     app = gtk_application_new("io.github.malespiaut.mhwaveedit",
			       G_APPLICATION_HANDLES_OPEN | 
			       G_APPLICATION_NON_UNIQUE);
     g_signal_connect(app,"startup",G_CALLBACK(startup),NULL);
     g_signal_connect(app,"activate",G_CALLBACK(activate),NULL);
     g_signal_connect(app,"open",G_CALLBACK(open_files),NULL);
     g_signal_connect(app,"shutdown",G_CALLBACK(shutdown_app),NULL);
     i = g_application_run(G_APPLICATION(app),n,argv);
     g_object_unref(app);
     return i;
}

static GdkRGBA color_table[LAST_COLOR] = {
     [BLACK] = { 0.0, 0.0, 0.0, 1.0 },
     [WHITE] = { 1.0, 1.0, 1.0, 1.0 }
};

/* The progress bar must stand out, and leave the text on it readable, both in
 * light and in dark themes */
static gchar *factory_default_colors[] = {
     "000000", "75c46b", "a19ccf", "f5f5f5", "ebd900", "ab2e00", "3584e4",
     "808080", "627c5e"
};

gchar *color_names[] = {
    N_("Black"),
    N_("White"),
    N_("Background"),
    N_("L Waveform"),
    N_("R Waveform"),
    N_("Cursor"),
    N_("Marks"),
    N_("Selection"),
    N_("Progress bar"),
    N_("Zero-level"),
    N_("Buffer position")
};

gchar *color_inifile_entry[] = { NULL, NULL, "colorBG", 
				 "colorWave1", "colorWave2",
				 "colorCursor","colorMark",
				 "colorSelection","colorProgress",
				 "colorBars","colorBufpos"
};

GdkRGBA *get_color(enum Color c)
{
     return &color_table[c];
}

void set_source_color(cairo_t *cr, enum Color c)
{
     gdk_cairo_set_source_rgba(cr,&color_table[c]);
}

static void parse_color(gchar *str, GdkRGBA *color)
{
     unsigned int i,j,k,rgb[3];
     for (i=0; i<3; i++,str+=2) {
	  j = hexval(str[0]);
	  if (j == -1) return;
	  k = hexval(str[1]);
	  if (k == -1) return;
	  rgb[i] = j*16+k;
     }
     color->red = rgb[0] / 255.0;
     color->green = rgb[1] / 255.0;
     color->blue = rgb[2] / 255.0;
     color->alpha = 1.0;
}

void set_custom_colors(GdkRGBA *c)
{
     gint i;
     gchar *d;
     if (!c) {
	  for (i=FIRST_CUSTOM_COLOR; i<LAST_COLOR; i++) {
	       parse_color(factory_default_colors[i-FIRST_CUSTOM_COLOR],
			   &color_table[i]);
	       d = inifile_get(color_inifile_entry[i],NULL);
	       if (d != NULL) parse_color(d,&color_table[i]);	       
	  }
     } else 
	  memcpy(&color_table[FIRST_CUSTOM_COLOR],c,
		 CUSTOM_COLOR_COUNT*sizeof(GdkRGBA));
     mainwindow_repaint_views();
}

void save_colors(void)
{
     int i;
     gchar triplet[7];
     for (i=FIRST_CUSTOM_COLOR; i<LAST_COLOR; i++) {
	  g_snprintf(triplet,sizeof(triplet),"%.2x%.2x%.2x",
		     (int)(color_table[i].red*255.0+0.5),
		     (int)(color_table[i].green*255.0+0.5),
		     (int)(color_table[i].blue*255.0+0.5));
	  inifile_set(color_inifile_entry[i],triplet);
     }
}

void launch_mixer(void)
{
     gchar *m,*c;
     pid_t p;
     m = inifile_get(INI_SETTING_MIXER,INI_SETTING_MIXER_DEFAULT);
     p = fork();
     if (p == -1) {
	  c = g_strdup_printf(_("Error launching mixer: fork: %s"),strerror(errno));
	  user_error(c);
	  g_free(c);
	  return;
     }
     if (p != 0) return;
     close_all_files();
     if (execl("/bin/sh","sh","-c",m,NULL) == -1) {
	  fprintf(stderr,"mhwaveedit: execl: %s: %s\n",m,strerror(errno));
	  _exit(1);
     }
}

GtkLabel *attach_label(gchar *text, GtkWidget *grid, guint y, guint x)
{
     GtkWidget *l;
     l = gtk_label_new(text);
     gtk_label_set_xalign(GTK_LABEL(l),0);
     gtk_grid_attach(GTK_GRID(grid),l,x,y,1,1);
     return GTK_LABEL(l);
}

void set_margins(GtkWidget *w, gint x, gint y)
{
     gtk_widget_set_margin_start(w,x);
     gtk_widget_set_margin_end(w,x);
     gtk_widget_set_margin_top(w,y);
     gtk_widget_set_margin_bottom(w,y);
}

GtkWidget *focused_popover(GtkWidget *w)
{
     GtkWidget *f = gtk_root_get_focus(gtk_widget_get_root(w));
     return f != NULL ? gtk_widget_get_ancestor(f,GTK_TYPE_POPOVER) : NULL;
}

static gboolean button_key(GtkWidget *button, GVariant *args, 
			   gpointer user_data)
{
     /* An open list of a combo box uses the same keys */
     if (focused_popover(button) != NULL) return FALSE;
     g_signal_emit_by_name(button,"clicked");
     return TRUE;
}

void add_button_key(GtkWidget *button, guint key)
{
     GtkEventController *c = gtk_shortcut_controller_new();
     gtk_shortcut_controller_add_shortcut
	  (GTK_SHORTCUT_CONTROLLER(c),
	   gtk_shortcut_new(gtk_keyval_trigger_new(key,0),
			    gtk_callback_action_new(button_key,NULL,NULL)));
     gtk_shortcut_controller_set_scope(GTK_SHORTCUT_CONTROLLER(c),
				       GTK_SHORTCUT_SCOPE_GLOBAL);
     /* Before the focused widget */
     gtk_event_controller_set_propagation_phase(c,GTK_PHASE_CAPTURE);
     gtk_widget_add_controller(button,c);
}

GtkWidget *button_row_new(void)
{
     GtkWidget *b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     gtk_box_set_homogeneous(GTK_BOX(b),TRUE);
     gtk_widget_set_halign(b,GTK_ALIGN_END);
     return b;
}

struct geometry_stack_item {
     gint x,y;
     gint width, height;
     gchar *extra;
};

static gboolean parse_geom_x(gchar *str, struct geometry_stack_item *result)
{
     struct geometry_stack_item a;
     gchar *d,*e;
     a.x = strtoul(str,&d,10);
     if (*d != '_') return TRUE;
     a.y = strtoul(d+1,&d,10);
     if (*d != '_') return TRUE;
     a.width = strtoul(d+1,&d,10);
     if (*d != '_') return TRUE;
     a.height = strtoul(d+1,&e,10);
     if (e == d+1) return TRUE;
     
     if (*e == '_') a.extra = g_strdup(e+1);
     else a.extra = NULL;

     memcpy(result,&a,sizeof(*result));

     return FALSE;
}

gboolean parse_geom(gchar *str, GtkAllocation *result)
{
     struct geometry_stack_item item;
     if (parse_geom_x(str,&item)) return TRUE;
     if (item.extra) g_free(item.extra);
     result->x = item.x;
     result->y = item.y;
     result->width = item.width;
     result->height = item.height;
     return FALSE;
}


static gchar *get_geom_x(GtkWindow *window, gchar *extra)
{
     gint x,y,width,height;
     gtk_window_get_position(window,&x,&y);
     gtk_window_get_size(window,&width,&height);
     if (extra == NULL)
	  return g_strdup_printf("%d_%d_%d_%d",x,y,width,height);
     else
	  return g_strdup_printf("%d_%d_%d_%d_%s",x,y,width,height,extra);
}

gchar *get_geom(GtkWindow *window)
{
     return get_geom_x(window,NULL);
}

GSList *geometry_stack_from_inifile(gchar *ininame)
{
     gchar *c,*d;
     struct geometry_stack_item a,*ap;
     GSList *l = NULL;
     gboolean boo;

     c = inifile_get(ininame,NULL);
     if (c != NULL) {	  
	  while (g_slist_length(l) < 64) {
	       d = strchr(c,'|');
	       if (d) *d=0;
	       boo = parse_geom_x(c,&a);
	       if (d) *d='|';
	       if (boo) break;
	       if (a.width > 0 && a.height > 0) {
		    ap = g_malloc(sizeof(*ap));
		    memcpy(ap,&a,sizeof(*ap));
		    l = g_slist_append(l,ap);
	       }
	       if (d == NULL) break;
	       c = d+1;
	  }
     }

     return l;
}

static void stack_proc(gpointer data, gpointer user_data)
{
     struct geometry_stack_item *all = (struct geometry_stack_item *)data;
     gchar **c = (gchar **)user_data;
     gchar *d;
     if (all->extra)
	  d = g_strdup_printf("%s%s%d_%d_%d_%d_%s",(*c)?(*c):"",(*c)?"|":"",
			      all->x,all->y,all->width,all->height,all->extra);
     else
	  d = g_strdup_printf("%s%s%d_%d_%d_%d",(*c)?(*c):"",(*c)?"|":"",
			      all->x,all->y,all->width,all->height);
     g_free(*c);
     *c = d;
}

void geometry_stack_save_to_inifile(gchar *ininame, GSList *stack)
{
     gchar *c=NULL;
     g_slist_foreach(stack,stack_proc,&c);
     if (c != NULL) 
	  inifile_set(ininame,c);     
     g_free(c);
}

gboolean geometry_stack_pop(GSList **stackp, gchar **extra, GtkWindow *wnd)
{
     struct geometry_stack_item *ap;

     if (*stackp == NULL) return FALSE;

     ap = (struct geometry_stack_item *)((*stackp)->data);
     *stackp = g_slist_remove(*stackp,ap);

     if (ap->x < -4000 || ap->x > 4000 || ap->y < -4000 || ap->y > 4000 ||
	 ap->width > 4000 || ap->height > 4000) {
	  fputs(_("Ignoring extreme old window size/position values\n"),stderr);
	  g_free(ap->extra);
	  g_free(ap);
	  return geometry_stack_pop(stackp,extra,wnd);
     }
     gtk_window_set_default_size(GTK_WINDOW(wnd),ap->width,ap->height);
     /* Negative positions are left to the window manager */
     if (ap->x >= 0 && ap->y >= 0) gtk_window_move(wnd,ap->x,ap->y);
     if (extra) *extra = ap->extra;
     g_free(ap);

     return TRUE;
}

void geometry_stack_push(GtkWindow *w, gchar *extra, GSList **stackp)
{
     struct geometry_stack_item *all;
     all = g_malloc(sizeof(*all));
     gtk_window_get_position(w,&all->x,&all->y);
     gtk_window_get_size(w,&all->width,&all->height);
     if (extra) all->extra = g_strdup(extra);
     else all->extra = NULL;
     *stackp = g_slist_prepend(*stackp,all);
}
