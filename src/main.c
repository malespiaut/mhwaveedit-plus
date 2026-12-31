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
#include <string.h>
#include <locale.h>
#include <math.h>
#include <signal.h>
#include <adwaita.h>
#ifdef HAVE_GTK_X11
#include <gdk/x11/gdkx.h>
#include <X11/Xatom.h>
#endif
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
#include "worker.h"
#include "recorddialog.h"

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

static void init_colors(void);
static gboolean color_selftest(void);

/* Lets the desktop warn the user before logging out */
static void update_inhibit(ListObject *list, gpointer item, gpointer user_data)
{
     static gboolean inhibited = FALSE;
     static guint cookie = 0;
     GtkApplication *app = user_data;
     if (session_unsaved() == inhibited) return;
     inhibited = !inhibited;
     if (inhibited)
	  cookie = gtk_application_inhibit(app,NULL,
					   GTK_APPLICATION_INHIBIT_LOGOUT,
					   _("There are unsaved changes"));
     else if (cookie != 0) /* It is 0 if the desktop doesn't support it */
	  gtk_application_uninhibit(app,cookie);
}

/* Return does the same as Space, and only uses the default button if the focused
 * widget has no action. GTK only does this for the buttons, not for the rows and 
 * switches. Text fields handle Return before this. */
static void return_pressed(GtkWindow *window)
{
     GtkWidget *f = gtk_window_get_focus(window);
     if (f == NULL || !gtk_widget_is_sensitive(f) || !gtk_widget_activate(f))
	  g_signal_chain_from_overridden_handler(window);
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
     status_bar_roll_cursor=inifile_get_gboolean("rollCursor",TRUE);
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
     g_signal_connect(document_objects,"item-added",
		      G_CALLBACK(update_inhibit),app);
     g_signal_connect(document_objects,"item-removed",
		      G_CALLBACK(update_inhibit),app);
     g_signal_connect(document_objects,"item-notify",
		      G_CALLBACK(update_inhibit),app);

     default_time_mode = inifile_get_guint32(INI_SETTING_TIME_DISPLAY,0);
     if (default_time_mode > 6) default_time_mode = 0;
     default_timescale_mode = 
	  inifile_get_guint32(INI_SETTING_TIME_DISPLAY_SCALE,1);
     if (default_timescale_mode > 6) default_timescale_mode = 0;

     /* Some color related stuff */
     init_colors();

     /* Register effects */
     effect_register_init();
     if (ladspa) ladspa_dialog_register();
     sox_dialog_register();

     um_use_gtk = TRUE;

     /* The main window has no default button, so it doesn't need this */
     g_type_class_ref(ADW_TYPE_WINDOW); /* The class has the signal */
     g_signal_override_class_handler("activate-default",ADW_TYPE_WINDOW,
				     G_CALLBACK(return_pressed));
     mainwindow_register_shortcuts(app);
}

static void activate(GtkApplication *app, gpointer user_data)
{
     session_dialog();
}

/* Runs again when the file is loaded. Each one gets a window, also if it fails. */
static void open_next(Document *d, gpointer user_data)
{
     GQueue *files = user_data;
     gchar *c;
     if (g_queue_is_empty(files) || worker_quitting()) {
	  g_queue_free_full(files,g_free);
	  return;
     }
     c = g_queue_pop_head(files);
     mainwindow_new_with_file(c,TRUE,open_next,files);
     g_free(c);
}

static void open_files(GtkApplication *app, GFile **files, gint n_files, 
		       gchar *hint, gpointer user_data)
{
     GQueue *queue = g_queue_new();
     gint i;
     for (i=0; i<n_files; i++)
	  g_queue_push_tail(queue,g_file_get_path(files[i]));
     open_next(NULL,queue);
}

/* Normally all windows are closed already. When the desktop session ends, GTK
 * calls g_application_quit() without asking us. */
static void shutdown_app(GtkApplication *app, gpointer user_data)
{
     /* Ends an operation while its window and questions still exist */
     worker_quit();
     /* Nobody can read a dialog now */
     um_use_gtk = FALSE;
     record_dialog_close(); /* Gives the recording to a window */
     session_suspend();
     mainwindow_close_all(app);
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

#ifdef HAVE_GTK_X11
/* GTK has no newer functions for this */
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static gboolean x11_has_a11y_bus(void)
{
     GdkDisplay *display = gdk_display_get_default();
     Display *xd;
     Atom type;
     int format;
     unsigned long n = 0,left;
     unsigned char *data = NULL;
     if (!GDK_IS_X11_DISPLAY(display)) return FALSE;
     xd = gdk_x11_display_get_xdisplay(display);
     XGetWindowProperty(xd,DefaultRootWindow(xd),
			XInternAtom(xd,"AT_SPI_BUS",False),0,1,False,XA_STRING,
			&type,&format,&n,&left,&data);
     if (data != NULL) XFree(data);
     return n > 0;
}
G_GNUC_END_IGNORE_DEPRECATIONS
#endif

/* Looks in the same places as get_bus_address() in GTK's gtkatspicontext.c */
static gboolean has_a11y_bus(void)
{
     const gchar *c = g_getenv("AT_SPI_BUS_ADDRESS");
     g_autoptr(GDBusConnection) bus = NULL;
     g_autoptr(GVariant) v = NULL;
     if (c != NULL) return c[0] != 0;
     bus = g_bus_get_sync(G_BUS_TYPE_SESSION,NULL,NULL);
     if (bus != NULL)
	  v = g_dbus_connection_call_sync
	       (bus,"org.a11y.Bus","/org/a11y/bus","org.a11y.Bus","GetAddress",
		NULL,G_VARIANT_TYPE("(s)"),G_DBUS_CALL_FLAGS_NONE,-1,NULL,NULL);
     if (v != NULL) {
	  g_variant_get(v,"(&s)",&c);
	  return c[0] != 0;
     }
#ifdef HAVE_GTK_X11
     return x11_has_a11y_bus();
#else
     return FALSE;
#endif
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

     /* This thread keeps these settings when a LADSPA plugin calls setlocale() in
      * the worker thread */
     uselocale(duplocale(LC_GLOBAL_LOCALE));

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
		b = mainwindow_selftest() || b;
		b = color_selftest() || b;
		return b ? 1 : 0;
	  } else if (!strcmp(argv[i],"--perftest")) {
	       conversion_performance_test();
	       return 0;
	  } else if (!strcmp(argv[i],"--")) break;
     }

     /* The desktop finds the icon of a window with this name. Windows that are not
      * in the GtkApplication, like the Effects window, have no other name. */
     g_set_prgname(APP_ID);

     /* Setup GTK */
     gtk_init();

     /* Without an accessibility bus, gtk_accessible_announce() in GTK 4.24.2 calls
      * a NULL function. We use it, and so do the toasts of libadwaita. GTK reads
      * this for the first widget, and then such calls do nothing. */
     if (g_strcmp0(g_getenv("GTK_A11Y"),"none") != 0 && !has_a11y_bus())
	  g_setenv("GTK_A11Y","none",TRUE);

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
     app = GTK_APPLICATION(adw_application_new
			   (APP_ID,
			    G_APPLICATION_HANDLES_OPEN | 
			    G_APPLICATION_NON_UNIQUE));
     g_signal_connect(app,"startup",G_CALLBACK(startup),NULL);
     g_signal_connect(app,"activate",G_CALLBACK(activate),NULL);
     g_signal_connect(app,"open",G_CALLBACK(open_files),NULL);
     g_signal_connect(app,"window-removed",G_CALLBACK(mainwindow_removed),NULL);
     g_signal_connect(app,"shutdown",G_CALLBACK(shutdown_app),NULL);
     i = g_application_run(G_APPLICATION(app),n,argv);
     g_object_unref(app);
     return i;
}

static GdkRGBA color_table[LAST_COLOR] = {
     [BLACK] = { 0.0, 0.0, 0.0, 1.0 },
     [WHITE] = { 1.0, 1.0, 1.0, 1.0 }
};

/* The colors that the user has chosen. The alpha is 0 for the others. */
static GdkRGBA chosen_colors[CUSTOM_COLOR_COUNT];

/* For light and for dark mode. color_selftest() checks the contrast. */
static gchar *default_colors[2][CUSTOM_COLOR_COUNT] = {
     { "ffffff", "0c5220", "4f2f96", "000000", "7d2b00", "6695db", "1a5fb4",
       "6e6e73", "a0522d" },
     { "19191c", "86d57c", "bbb6f5", "ffffff", "ffdf4d", "3867a2", "a9cdf7",
       "8c8c91", "b88a5a" }
};

/* The defaults of older versions, which saved all colors if one was changed */
static gchar *old_default_colors[CUSTOM_COLOR_COUNT] = {
     "000000", "75c46b", "a19ccf", "f5f5f5", "ebd900", "ab2e00", "ffffff",
     "808080", "627c5e"
};

gchar *color_names[] = {
    N_("Black"),
    N_("White"),
    N_("Background"),
    N_("Left Channel"),
    N_("Right Channel"),
    N_("Cursor"),
    N_("Marks"),
    N_("Selection"),
    N_("Progress Bar"),
    N_("Zero Line"),
    N_("Buffer Position")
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

/* Relative luminance, see https://www.w3.org/TR/WCAG22/#dfn-relative-luminance */
static gdouble luminance(const GdkRGBA *c)
{
     gfloat v[] = { c->red, c->green, c->blue };
     gdouble l[3];
     gint i;
     for (i=0; i<3; i++)
	  l[i] = v[i] <= 0.04045 ? v[i]/12.92 : pow((v[i]+0.055)/1.055,2.4);
     return 0.2126*l[0] + 0.7152*l[1] + 0.0722*l[2];
}

gboolean background_is_dark(void)
{
     /* At this luminance, black and white have the same contrast */
     return luminance(get_color(BACKGROUND)) < 0.179;
}

static void update_colors(void)
{
     gboolean dark = adw_style_manager_get_dark(adw_style_manager_get_default());
     enum Color c;
     /* The background is first, because the other colors of the view must be
      * visible on it, also if the user chose it */
     for (c=FIRST_CUSTOM_COLOR; c<LAST_COLOR; c++) {
	  if (chosen_colors[c-FIRST_CUSTOM_COLOR].alpha > 0)
	       color_table[c] = chosen_colors[c-FIRST_CUSTOM_COLOR];
	  else
	       parse_color(default_colors[c == BACKGROUND || c == PROGRESS ?
					  dark : background_is_dark()]
			   [c-FIRST_CUSTOM_COLOR],&color_table[c]);
     }
     status_bar_update_color();
     mainwindow_repaint_views();
}

/* Before the defaults followed the light or dark mode, a saved color could be an
 * old default that nobody chose. If one color of the view was chosen, all of them
 * stay, because it was chosen to go with the others. "" means the default, also in
 * older versions. */
static void forget_old_defaults(gchar **colors)
{
     gint i;
     gboolean chosen = FALSE;
     GdkRGBA c;
     for (i=0; i<CUSTOM_COLOR_COUNT; i++) {
	  c.alpha = 0;
	  parse_color(colors[i],&c);
	  /* The older versions used the default for these */
	  if (c.alpha == 0) colors[i] = old_default_colors[i];
	  if (i+FIRST_CUSTOM_COLOR == PROGRESS) {
	       if (!g_ascii_strcasecmp(colors[i],old_default_colors[i]) ||
		   !g_ascii_strcasecmp(colors[i],"3584e4"))
		    colors[i] = "";
	  } else if (g_ascii_strcasecmp(colors[i],old_default_colors[i]))
	       chosen = TRUE;
     }
     for (i=0; i<CUSTOM_COLOR_COUNT; i++)
	  if (!chosen && i+FIRST_CUSTOM_COLOR != PROGRESS) colors[i] = "";
}

static void init_colors(void)
{
     gchar *colors[CUSTOM_COLOR_COUNT];
     gint i;
     if (!inifile_get_gboolean("colorsFollowMode",FALSE)) {
	  for (i=0; i<CUSTOM_COLOR_COUNT; i++)
	       colors[i] = inifile_get
		    (color_inifile_entry[FIRST_CUSTOM_COLOR+i],"");
	  forget_old_defaults(colors);
	  for (i=0; i<CUSTOM_COLOR_COUNT; i++)
	       inifile_set(color_inifile_entry[FIRST_CUSTOM_COLOR+i],colors[i]);
	  inifile_set_gboolean("colorsFollowMode",TRUE);
     }
     set_custom_colors(NULL);
     g_signal_connect(adw_style_manager_get_default(),"notify::dark",
		      G_CALLBACK(update_colors),NULL);
}

void set_custom_colors(GdkRGBA *c)
{
     gint i;
     if (!c) {
	  memset(chosen_colors,0,sizeof(chosen_colors));
	  for (i=0; i<CUSTOM_COLOR_COUNT; i++)
	       parse_color(inifile_get
			   (color_inifile_entry[FIRST_CUSTOM_COLOR+i],""),
			   &chosen_colors[i]);
     } else 
	  memcpy(chosen_colors,c,sizeof(chosen_colors));
     update_colors();
}

void get_custom_colors(GdkRGBA *c)
{
     memcpy(c,chosen_colors,sizeof(chosen_colors));
}

void save_colors(void)
{
     int i;
     gchar triplet[7];
     GdkRGBA *c;
     for (i=0; i<CUSTOM_COLOR_COUNT; i++) {
	  c = &chosen_colors[i];
	  triplet[0] = 0;
	  if (c->alpha > 0)
	       g_snprintf(triplet,sizeof(triplet),"%.2x%.2x%.2x",
			  (int)(c->red*255.0+0.5),(int)(c->green*255.0+0.5),
			  (int)(c->blue*255.0+0.5));
	  inifile_set(color_inifile_entry[FIRST_CUSTOM_COLOR+i],triplet);
     }
}

/* Are the default colors easy to tell apart? */
static gboolean color_selftest(void)
{
     static const struct { enum Color a,b; gdouble min; } pairs[] = {
	  { WAVE1, BACKGROUND, 7.0 }, { WAVE2, BACKGROUND, 7.0 },
	  { CURSOR, BACKGROUND, 7.0 }, { MARK, BACKGROUND, 7.0 },
	  { SELECTION, BACKGROUND, 3.0 }, { BARS, BACKGROUND, 3.0 },
	  { BUFPOS, BACKGROUND, 3.0 }, { WAVE1, SELECTION, 3.0 }, 
	  { WAVE2, SELECTION, 3.0 }, { CURSOR, SELECTION, 3.0 },
	  { MARK, SELECTION, 3.0 }
     };
     /* The user of an older version chose the waveforms and the progress bar */
     gchar *saved[CUSTOM_COLOR_COUNT] = { "000000", "ffff00", "00ffff", "f5f5f5",
					  "", "ab2e00", "123456", "808080",
					  "627c5e" };
     GdkRGBA c;
     gdouble a,b,ratio;
     gboolean result = FALSE;
     gint i,dark;
     forget_old_defaults(saved);
     if (strcmp(saved[0],"000000") || strcmp(saved[1],"ffff00") ||
	 strcmp(saved[4],"ebd900") || strcmp(saved[6],"123456")) {
	  puts("The chosen colors were changed");
	  result = TRUE;
     }
     saved[1] = "75C46B";
     saved[2] = "a19ccf";
     forget_old_defaults(saved);
     if (saved[0][0] || saved[1][0] || saved[4][0] ||
	 strcmp(saved[6],"123456")) {
	  puts("The old defaults were kept");
	  result = TRUE;
     }
     for (dark=0; dark<2; dark++)
	  for (i=0; i<ARRAY_LENGTH(pairs); i++) {
	       parse_color(default_colors[dark][pairs[i].a-FIRST_CUSTOM_COLOR],&c);
	       a = luminance(&c);
	       parse_color(default_colors[dark][pairs[i].b-FIRST_CUSTOM_COLOR],&c);
	       b = luminance(&c);
	       ratio = (MAX(a,b)+0.05) / (MIN(a,b)+0.05);
	       printf("%s: %s / %s: contrast %.2f\n",dark?"Dark":"Light",
		      color_names[pairs[i].a],color_names[pairs[i].b],ratio);
	       if (ratio < pairs[i].min) {
		    puts("Too low");
		    result = TRUE;
	       }
	  }
     return result;
}

void launch_mixer(void)
{
     gchar *argv[] = { "/bin/sh", "sh", "-c", 
		       inifile_get(INI_SETTING_MIXER,INI_SETTING_MIXER_DEFAULT),
		       NULL };
     GError *err = NULL;
     if (!g_spawn_async(NULL,argv,NULL,G_SPAWN_FILE_AND_ARGV_ZERO | 
			G_SPAWN_CHILD_INHERITS_STDIN,NULL,NULL,NULL,&err)) {
	  tell_user(NULL,err->message);
	  g_error_free(err);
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

struct geometry_stack_item {
     gint width, height;
     gchar *extra;
};

static gboolean parse_geom(gchar *str, struct geometry_stack_item *result)
{
     struct geometry_stack_item a;
     gchar *d,*e;
     /* GTK 4 can't set the position */
     strtoul(str,&d,10);
     if (*d != '_') return TRUE;
     strtoul(d+1,&d,10);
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
	       boo = parse_geom(c,&a);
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
	  d = g_strdup_printf("%s%s0_0_%d_%d_%s",(*c)?(*c):"",(*c)?"|":"",
			      all->width,all->height,all->extra);
     else
	  d = g_strdup_printf("%s%s0_0_%d_%d",(*c)?(*c):"",(*c)?"|":"",
			      all->width,all->height);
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

     if (ap->width > 4000 || ap->height > 4000) {
	  fputs(_("Ignoring extreme old window size/position values\n"),stderr);
	  g_free(ap->extra);
	  g_free(ap);
	  return geometry_stack_pop(stackp,extra,wnd);
     }
     gtk_window_set_default_size(GTK_WINDOW(wnd),ap->width,ap->height);
     if (extra) *extra = ap->extra;
     g_free(ap);

     return TRUE;
}

void geometry_stack_push(GtkWindow *w, gchar *extra, GSList **stackp)
{
     struct geometry_stack_item *all;
     all = g_malloc(sizeof(*all));
     gtk_window_get_default_size(w,&all->width,&all->height);
     if (extra) all->extra = g_strdup(extra);
     else all->extra = NULL;
     *stackp = g_slist_prepend(*stackp,all);
}
