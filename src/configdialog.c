/*
 * Copyright (C) 2002 2003 2004 2005 2008 2009 2010 2011 2012, Magnus Hjorth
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

#include "sound.h"
#include "inifile.h"
#include "main.h"
#include "configdialog.h"
#include "formatselector.h"
#include "um.h"
#include "mainwindow.h"
#include "tempfile.h"
#include "player.h"
#include "rateconv.h"
#include "gettext.h"
#include "filetypes.h"
#include "gtkfiles.h"

G_DECLARE_FINAL_TYPE(ConfigDialog,config_dialog,CONFIG,DIALOG,
		     AdwPreferencesDialog)

struct _ConfigDialog {
     AdwPreferencesDialog dialog;
     AdwPreferencesPage *sound_page;
     AdwPreferencesGroup *colors,*tempdirs,*driver_group;
     AdwComboRow *driver;
     AdwExpanderRow *fallback;
     AdwComboRow *fallback_channels,*fallback_type,*fallback_sign;
     AdwComboRow *fallback_endian,*fallback_packing;
     AdwSpinRow *fallback_rate;
     GtkWidget *color_buttons[CUSTOM_COLOR_COUNT];
     GtkWidget *color_reset;
     GtkStringList *tempdir_list;
     GSList *text_rows;
     gboolean fallback_loading;
};

G_DEFINE_FINAL_TYPE(ConfigDialog,config_dialog,ADW_TYPE_PREFERENCES_DIALOG)

/* A setting with a row of its own. The type of the row decides how it is saved. */
struct setting {
     gchar *key;
     guint32 value;		/* Default, also used if the saved value is not
				 * possible */
     gchar *text;		/* Default for a text */
     gpointer var;		/* The gboolean or gint that has the value too */
     void (*changed)(void);
     guint unit;		/* What one step of a number means in the file */
     gboolean number;		/* Saved as 0 or 1 instead of false or true */
     int driver;		/* Index+1 if it belongs to a sound driver */
};

static struct setting settings[] = {
     { "useGeometry", FALSE },
     { "mainwinFront", TRUE },
     { "recentFiles", 4, .changed = mainwindow_settings_changed },
     { INI_SETTING_TIMESCALE, INI_SETTING_TIMESCALE_DEFAULT },
     { INI_SETTING_HZOOM, INI_SETTING_HZOOM_DEFAULT },
     { INI_SETTING_VZOOM, INI_SETTING_VZOOM_DEFAULT },
     { INI_SETTING_SPEED },	/* See setting_load */
     { INI_SETTING_SLABELS, INI_SETTING_SLABELS_DEFAULT },
     { INI_SETTING_BUFPOS, INI_SETTING_BUFPOS_DEFAULT },
     { INI_SETTING_TIME_DISPLAY, 0, .var = &default_time_mode,
       .changed = mainwindow_settings_changed },
     { INI_SETTING_TIME_DISPLAY_SCALE, 1, .var = &default_timescale_mode,
       .changed = mainwindow_settings_changed },
     { "drawImprove", TRUE, .changed = mainwindow_reload_views },
     { INI_SETTING_VIEW_QUALITY, INI_SETTING_VIEW_QUALITY_DEFAULT,
       .changed = mainwindow_reload_views },
     { "vzoomMax", 100, .changed = mainwindow_settings_changed },

     { "autoPlayMark", FALSE, .var = &autoplay_mark_flag },
     { "rollCursor", TRUE, .var = &status_bar_roll_cursor },
     { "centerCursor", TRUE, .var = &view_follow_strict_flag },
     { "varispeed", TRUE, .changed = mainwindow_settings_changed },
     { "speedReset", FALSE, .var = &varispeed_reset_flag },
     { "speedSmooth", TRUE, .var = &varispeed_smooth_flag },
     { "varispeedConv", G_MAXUINT32 }, /* The last one */
     { "outputStereo", FALSE, .var = &output_stereo_flag },
     { "ditherPlayback", DITHER_NONE, .var = &dither_playback, .number = TRUE },

     { "soundLock", FALSE, .var = &sound_lock_driver,
       .changed = sound_unlock_device },
     { "outputByteswap", FALSE, .var = &output_byteswap_flag },
     { INI_SETTING_MIXER, .text = INI_SETTING_MIXER_DEFAULT },

     { "tempfilesFP", TRUE, .var = &chunk_filter_use_floating_tempfiles },
     { INI_SETTING_REALMAX, INI_SETTING_REALMAX_DEFAULT, .unit = 1024 },
     { "ditherEditing", DITHER_MINIMAL, .var = &dither_editing, .number = TRUE },
     { "speedConv", 0 },
     { "sampleMode", CONVERT_MODE_NOOFFS, .var = &sample_convert_mode,
       .changed = mainwindow_reload_views },
     { "sndfileOggMode", 1 }
};

/* ---- Simple settings ---- */

static void setting_changed(GObject *row, GParamSpec *pspec, gpointer user_data);

static void setting_load(GtkWidget *row, struct setting *s)
{
     guint32 u,def=s->value;
     g_signal_handlers_block_by_func(row,setting_changed,s);
     if (ADW_IS_SWITCH_ROW(row)) {
	  if (!strcmp(s->key,INI_SETTING_SPEED))
	       def = INI_SETTING_SPEED_DEFAULT;
	  adw_switch_row_set_active(ADW_SWITCH_ROW(row),s->number ?
				    inifile_get_guint32(s->key,def) == 1 :
				    inifile_get_gboolean(s->key,def));
     } else if (ADW_IS_SPIN_ROW(row)) {
	  GtkAdjustment *a = adw_spin_row_get_adjustment(ADW_SPIN_ROW(row));
	  u = inifile_get_guint32(s->key,def) / MAX(s->unit,1);
	  if (u < gtk_adjustment_get_lower(a) || u > gtk_adjustment_get_upper(a))
	       u = def / MAX(s->unit,1);
	  adw_spin_row_set_value(ADW_SPIN_ROW(row),u);
     } else {
	  guint n = g_list_model_get_n_items
	       (adw_combo_row_get_model(ADW_COMBO_ROW(row)));
	  u = inifile_get_guint32(s->key,def);
	  if (u >= n) u = MIN(def,n-1);
	  adw_combo_row_set_selected(ADW_COMBO_ROW(row),u);
     }
     g_signal_handlers_unblock_by_func(row,setting_changed,s);
}

static void setting_apply(GtkWidget *row, struct setting *s)
{
     if (s->changed != NULL) s->changed();
     if (s->driver > 0) sound_driver_settings_changed(s->driver-1);
}

static void setting_changed(GObject *row, GParamSpec *pspec, gpointer user_data)
{
     struct setting *s = user_data;
     guint32 u;
     GtkWidget *w;
     if (ADW_IS_SWITCH_ROW(row)) {
	  u = adw_switch_row_get_active(ADW_SWITCH_ROW(row));
	  if (s->number) inifile_set_guint32(s->key,u);
	  else inifile_set_gboolean(s->key,u);
     } else {
	  if (ADW_IS_SPIN_ROW(row))
	       u = adw_spin_row_get_value(ADW_SPIN_ROW(row));
	  else u = adw_combo_row_get_selected(ADW_COMBO_ROW(row));
	  inifile_set_guint32(s->key,u*MAX(s->unit,1));
     }
     if (s->var != NULL) *(gint *)s->var = u;
     setting_apply(GTK_WIDGET(row),s);
     /* Its default depends on another setting */
     w = gtk_widget_get_ancestor(GTK_WIDGET(row),config_dialog_get_type());
     w = GTK_WIDGET(gtk_widget_get_template_child(w,config_dialog_get_type(),
						  INI_SETTING_SPEED));
     setting_load(w,g_object_get_data(G_OBJECT(w),"setting"));
}

/* ---- Text settings ---- */

static void text_show(GtkWidget *row, const gchar *text)
{
     gtk_editable_set_text(GTK_EDITABLE(row),text);
     /* The row takes this for an edit */
     adw_entry_row_set_show_apply_button(ADW_ENTRY_ROW(row),FALSE);
     adw_entry_row_set_show_apply_button(ADW_ENTRY_ROW(row),TRUE);
     /* Don't save a text that the row could not show as it is */
     g_object_set_data_full(G_OBJECT(row),"saved",
			    g_strdup(gtk_editable_get_text(GTK_EDITABLE(row))),
			    g_free);
}

static void text_apply(GtkWidget *row, struct setting *s)
{
     gchar *c = g_strdup(gtk_editable_get_text(GTK_EDITABLE(row)));
     gboolean b = strcmp(c,g_object_get_data(G_OBJECT(row),"saved")) != 0;
     text_show(row,*c == 0 ? s->text : c);
     if (b) {
	  inifile_set(s->key,*c == 0 ? s->text : c);
	  setting_apply(row,s);
     }
     g_free(c);
}

static void text_left(GtkEventController *focus, gpointer user_data)
{
     GtkWidget *row = gtk_event_controller_get_widget(focus);
     GtkWidget *w = gtk_root_get_focus(gtk_widget_get_root(row));
     /* The user may only have changed to another window */
     if (w == NULL || !gtk_widget_is_ancestor(w,row)) text_apply(row,user_data);
}

/* ---- */

/* Accepts a decimal comma like spin.c. The rows only hold whole numbers. */
static gint number_input(GtkEditable *row, gdouble *value, gpointer user_data)
{
     if (parse_float(gtk_editable_get_text(row),value))
	  *value = adw_spin_row_get_value(ADW_SPIN_ROW(row));
     *value = rint(*value);
     return TRUE;
}

static void setting_connect(ConfigDialog *cd, GtkWidget *row, struct setting *s)
{
     GtkEventController *focus;
     g_object_set_data(G_OBJECT(row),"setting",s);
     if (ADW_IS_ENTRY_ROW(row)) {
	  text_show(row,inifile_get(s->key,s->text));
	  g_signal_connect(row,"apply",G_CALLBACK(text_apply),s);
	  focus = gtk_event_controller_focus_new();
	  g_signal_connect(focus,"leave",G_CALLBACK(text_left),s);
	  gtk_widget_add_controller(row,focus);
	  cd->text_rows = g_slist_prepend(cd->text_rows,row);
	  return;
     }
     if (ADW_IS_SPIN_ROW(row))
	  g_signal_connect(row,"input",G_CALLBACK(number_input),NULL);
     g_signal_connect(row,ADW_IS_SWITCH_ROW(row) ? "notify::active" :
		      ADW_IS_SPIN_ROW(row) ? "notify::value" :
		      "notify::selected",G_CALLBACK(setting_changed),s);
     setting_load(row,s);
}

static void rateconv_names(GtkWidget *row, gboolean realtime)
{
     GtkStringList *l = gtk_string_list_new(NULL);
     int i;
     for (i=0; i<rateconv_driver_count(realtime); i++)
	  gtk_string_list_append(l,rateconv_driver_name(realtime,i));
     adw_combo_row_set_model(ADW_COMBO_ROW(row),G_LIST_MODEL(l));
     g_object_unref(l);
}

/* ---- Sound driver ---- */

/* The place of the saved driver in the list */
static guint driver_saved(void)
{
     return 1+sound_driver_index_from_id(inifile_get(INI_SETTING_SOUNDDRIVER,
						     DEFAULT_DRIVER));
}

static void driver_load(ConfigDialog *cd)
{
     gchar *c;
     adw_combo_row_set_selected(cd->driver,driver_saved());
     /* It can be another one, because of "Automatic" or the --driver option */
     c = g_strdup_printf(_("Now using %s."),sound_driver_name());
     adw_preferences_group_set_description(cd->driver_group,c);
     g_free(c);
}

static void driver_changed(GObject *row, GParamSpec *pspec, ConfigDialog *cd)
{
     guint i = adw_combo_row_get_selected(cd->driver);
     gchar *id = (i == 0) ? "auto" : sound_driver_id_from_index(i-1);
     if (i == driver_saved()) return;
     player_stop();
     if (!sound_driver_change(id)) inifile_set(INI_SETTING_SOUNDDRIVER,id);
     driver_load(cd);
}

static void setting_free(gpointer data)
{
     struct setting *s = data;
     g_free(s->key);
     g_free(s->text);
     g_free(s);
}

/* n is used if there are several of these settings */
static GtkWidget *driver_row_new(ConfigDialog *cd, int driver,
				 const SoundSetting *ss, guint n)
{
     GtkWidget *row;
     gchar *c;
     struct setting *s = g_new0(struct setting,1);
     s->key = g_strdup_printf(ss->key,n+1);
     s->value = ss->value;
     s->driver = driver+1;
     if (ss->type == SOUND_SETTING_SWITCH)
	  row = adw_switch_row_new();
     else if (ss->type == SOUND_SETTING_NUMBER)
	  row = adw_spin_row_new_with_range(0,ss->max,1);
     else {
	  row = adw_entry_row_new();
	  if (ss->max > 0)
	       adw_entry_row_set_max_length(ADW_ENTRY_ROW(row),ss->max);
	  s->text = g_strdup_printf(ss->text,channel_char(n));
     }
     g_object_set_data_full(G_OBJECT(row),"driver-setting",s,setting_free);
     c = ss->count > 1 ? g_strdup_printf(_("Port %d"),n+1) :
	  g_strdup(_(ss->title));
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),c);
     g_free(c);
     if (ss->subtitle != NULL)
	  adw_action_row_set_subtitle(ADW_ACTION_ROW(row),_(ss->subtitle));
     setting_connect(cd,row,s);
     return row;
}

static void driver_init(ConfigDialog *cd)
{
     gchar **names = sound_driver_names();
     GtkStringList *l = gtk_string_list_new(NULL);
     const SoundSetting *ss;
     GtkWidget *group,*row;
     gchar *c;
     guint i,j;
     gtk_string_list_append(l,_("Automatic"));
     gtk_string_list_splice(l,1,0,(const char **)names);
     adw_combo_row_set_model(cd->driver,G_LIST_MODEL(l));
     g_object_unref(l);
     g_signal_connect(cd->driver,"notify::selected",G_CALLBACK(driver_changed),
		      cd);
     driver_load(cd);
     for (i=0; names[i]!=NULL; i++) {
	  ss = sound_driver_settings(i);
	  if (ss == NULL) continue;
	  group = adw_preferences_group_new();
	  adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(group),
					  names[i]);
	  c = g_strdup_printf(_("Only for the %s driver"),names[i]);
	  adw_preferences_group_set_description(ADW_PREFERENCES_GROUP(group),c);
	  g_free(c);
	  for (; ss->key != NULL; ss++) {
	       if (ss->count == 1)
		    row = driver_row_new(cd,i,ss,0);
	       else {
		    row = adw_expander_row_new();
		    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),
						  _(ss->title));
		    for (j=0; j<ss->count; j++)
			 adw_expander_row_add_row(ADW_EXPANDER_ROW(row),
						  driver_row_new(cd,i,ss,j));
	       }
	       adw_preferences_group_add(ADW_PREFERENCES_GROUP(group),row);
	  }
	  adw_preferences_page_add(cd->sound_page,ADW_PREFERENCES_GROUP(group));
     }
     g_free(names);
}

/* ---- Fallback format ---- */

static const gchar *selected_string(AdwComboRow *row)
{
     return gtk_string_object_get_string(adw_combo_row_get_selected_item(row));
}

static void fallback_update(ConfigDialog *cd)
{
     guint type = adw_combo_row_get_selected(cd->fallback_type);
     gchar *c;
     gtk_widget_set_sensitive(GTK_WIDGET(cd->fallback_sign),type < 4);
     gtk_widget_set_sensitive(GTK_WIDGET(cd->fallback_packing),type == 2);
     c = g_strdup_printf(_("Tried if the sound driver does not accept the format "
			   "of a file. Now %s, %s, %d Hz"),
			 selected_string(cd->fallback_type),
			 selected_string(cd->fallback_channels),
			 (int)adw_spin_row_get_value(cd->fallback_rate));
     adw_expander_row_set_subtitle(cd->fallback,c);
     g_free(c);
}

static void fallback_changed(GObject *row, GParamSpec *pspec, ConfigDialog *cd)
{
     Dataformat f = {};
     guint type = adw_combo_row_get_selected(cd->fallback_type);
     if (cd->fallback_loading) return;
     if (row == G_OBJECT(cd->fallback_type)) {
	  /* What this type usually has */
	  cd->fallback_loading = TRUE;
	  if (type < 4) adw_combo_row_set_selected(cd->fallback_sign,type > 0);
	  else adw_combo_row_set_selected(cd->fallback_endian,
					  dataformat_sample_t.bigendian != 0);
	  cd->fallback_loading = FALSE;
     }
     format_set_type(&f,type,adw_combo_row_get_selected(cd->fallback_packing));
     f.sign = adw_combo_row_get_selected(cd->fallback_sign);
     f.bigendian = adw_combo_row_get_selected(cd->fallback_endian);
     f.channels = adw_combo_row_get_selected(cd->fallback_channels)+1;
     f.samplerate = adw_spin_row_get_value(cd->fallback_rate);
     f.samplebytes = f.samplesize * f.channels;
     player_fallback_format = f;
     dataformat_save_to_inifile("playerFallback",&f,TRUE);
     fallback_update(cd);
}

static void fallback_init(ConfigDialog *cd)
{
     Dataformat *f = &player_fallback_format;
     GtkStringList *l = gtk_string_list_new(NULL);
     AdwComboRow *rows[] = { cd->fallback_channels, cd->fallback_type,
			     cd->fallback_sign, cd->fallback_endian,
			     cd->fallback_packing };
     guint i;
     for (i=1; i<9; i++) gtk_string_list_append(l,channel_format_name(i));
     adw_combo_row_set_model(cd->fallback_channels,G_LIST_MODEL(l));
     g_object_unref(l);
     adw_combo_row_set_selected(cd->fallback_channels,f->channels-1);
     adw_combo_row_set_selected(cd->fallback_type,format_type_index(f));
     adw_combo_row_set_selected(cd->fallback_sign,f->sign != 0);
     adw_combo_row_set_selected(cd->fallback_endian,f->bigendian != 0);
     if (f->type == DATAFORMAT_PCM && f->samplesize == 4)
	  adw_combo_row_set_selected(cd->fallback_packing,f->packing);
     adw_spin_row_set_value(cd->fallback_rate,f->samplerate);
     for (i=0; i<ARRAY_LENGTH(rows); i++)
	  g_signal_connect(rows[i],"notify::selected",
			   G_CALLBACK(fallback_changed),cd);
     g_signal_connect(cd->fallback_rate,"input",G_CALLBACK(number_input),NULL);
     g_signal_connect(cd->fallback_rate,"notify::value",
		      G_CALLBACK(fallback_changed),cd);
     fallback_update(cd);
}

/* ---- Colors ---- */

static void color_chosen(GObject *button, GParamSpec *pspec, ConfigDialog *cd);

/* The defaults depend on the mode and on the background */
static void colors_update(ConfigDialog *cd)
{
     guint i;
     for (i=0; i<CUSTOM_COLOR_COUNT; i++) {
	  g_signal_handlers_block_by_func(cd->color_buttons[i],color_chosen,cd);
	  gtk_color_dialog_button_set_rgba
	       (GTK_COLOR_DIALOG_BUTTON(cd->color_buttons[i]),
		get_color(i+FIRST_CUSTOM_COLOR));
	  g_signal_handlers_unblock_by_func(cd->color_buttons[i],color_chosen,
					    cd);
     }
}

static void colors_set(ConfigDialog *cd, GdkRGBA *c)
{
     set_custom_colors(c);
     save_colors();
     colors_update(cd);
}

static void color_chosen(GObject *button, GParamSpec *pspec, ConfigDialog *cd)
{
     GdkRGBA c[CUSTOM_COLOR_COUNT];
     guint i;
     get_custom_colors(c);
     for (i=0; cd->color_buttons[i] != GTK_WIDGET(button); i++) { }
     c[i] = *gtk_color_dialog_button_get_rgba(GTK_COLOR_DIALOG_BUTTON(button));
     colors_set(cd,c);
}

static void colors_undo(AdwToast *toast, ConfigDialog *cd)
{
     colors_set(cd,g_object_get_data(G_OBJECT(toast),"colors"));
     /* The button that had it is gone, and without a focus Escape doesn't work */
     gtk_widget_grab_focus(cd->color_reset);
}

static void colors_reset(GtkWidget *row, ConfigDialog *cd)
{
     GdkRGBA none[CUSTOM_COLOR_COUNT] = {};
     GdkRGBA *old = g_new(GdkRGBA,CUSTOM_COLOR_COUNT);
     AdwToast *toast = adw_toast_new(_("Colors reset"));
     get_custom_colors(old);
     g_object_set_data_full(G_OBJECT(toast),"colors",old,g_free);
     adw_toast_set_button_label(toast,_("_Undo"));
     g_signal_connect_object(toast,"button-clicked",G_CALLBACK(colors_undo),cd,
			     G_CONNECT_DEFAULT);
     colors_set(cd,none);
     adw_preferences_dialog_add_toast(ADW_PREFERENCES_DIALOG(cd),toast);
}

static void colors_init(ConfigDialog *cd)
{
     GtkColorDialog *d;
     GtkWidget *row,*w;
     gchar *name;
     guint i;
     for (i=0; i<CUSTOM_COLOR_COUNT; i++) {
	  name = _(color_names[i+FIRST_CUSTOM_COLOR]);
	  row = adw_action_row_new();
	  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),name);
	  d = gtk_color_dialog_new();
	  gtk_color_dialog_set_title(d,name);
	  gtk_color_dialog_set_with_alpha(d,FALSE);
	  w = cd->color_buttons[i] = gtk_color_dialog_button_new(d);
	  gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
	  gtk_widget_set_tooltip_text(w,_("Choose Color"));
	  g_signal_connect(w,"notify::rgba",G_CALLBACK(color_chosen),cd);
	  adw_action_row_add_suffix(ADW_ACTION_ROW(row),w);
	  adw_action_row_set_activatable_widget(ADW_ACTION_ROW(row),w);
	  adw_preferences_group_add(cd->colors,row);
     }
     row = cd->color_reset = adw_button_row_new();
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),_("Reset Colors"));
     g_signal_connect(row,"activated",G_CALLBACK(colors_reset),cd);
     adw_preferences_group_add(cd->colors,row);
     g_signal_connect_object(adw_style_manager_get_default(),"notify::dark",
			     G_CALLBACK(colors_update),cd,G_CONNECT_SWAPPED);
     colors_update(cd);
}

/* ---- Temporary folders ---- */

static GtkWidget *tempdir_button(GtkWidget *row, const gchar *name)
{
     return g_object_get_data(G_OBJECT(row),name);
}

static void tempdirs_update(ConfigDialog *cd)
{
     GPtrArray *a = g_ptr_array_new();
     gchar *c;
     guint i,n;
     GtkWidget *row;
     for (i=0; (c=get_configured_temp_directory(i)) != NULL; i++)
	  g_ptr_array_add(a,c);
     n = a->len;
     g_ptr_array_add(a,NULL);
     gtk_string_list_splice(cd->tempdir_list,0,
			    g_list_model_get_n_items(
				 G_LIST_MODEL(cd->tempdir_list)),
			    (const char **)a->pdata);
     g_ptr_array_free(a,TRUE);
     for (i=0; i<n; i++) {
	  row = adw_preferences_group_get_row(cd->tempdirs,i);
	  gtk_widget_set_sensitive(tempdir_button(row,"up"),i > 0);
	  gtk_widget_set_sensitive(tempdir_button(row,"down"),i+1 < n);
     }
}

/* Moves a folder, adds one (from is -1) or removes one (to is -1) */
static void tempdirs_edit(ConfigDialog *cd, int from, int to, gchar *dir)
{
     GList *l=NULL;
     int i,n = g_list_model_get_n_items(G_LIST_MODEL(cd->tempdir_list));
     for (i=0; i<n; i++)
	  l = g_list_append(l,g_strdup(
				 gtk_string_list_get_string(cd->tempdir_list,i)));
     dir = g_strdup(dir);
     if (from >= 0) {
	  dir = g_list_nth_data(l,from);
	  l = g_list_remove(l,dir);
     }
     if (to >= 0) l = g_list_insert(l,dir,to);
     else g_free(dir);
     set_temp_directories(l);
     g_list_free_full(l,g_free);
     tempdirs_update(cd);
}

static void tempdir_clicked(GtkWidget *button, ConfigDialog *cd)
{
     GtkWidget *row = gtk_widget_get_ancestor(button,GTK_TYPE_LIST_BOX_ROW);
     int i = gtk_list_box_row_get_index(GTK_LIST_BOX_ROW(row));
     int n = g_list_model_get_n_items(G_LIST_MODEL(cd->tempdir_list));
     const gchar *name = "remove";
     if (button == tempdir_button(row,"up")) {
	  tempdirs_edit(cd,i,i-1,NULL);
	  i--;
	  name = (i > 0) ? "up" : "down";
     } else if (button == tempdir_button(row,"down")) {
	  tempdirs_edit(cd,i,i+1,NULL);
	  i++;
	  name = (i+1 < n) ? "down" : "up";
     } else {
	  tempdirs_edit(cd,i,-1,NULL);
	  n = g_list_model_get_n_items(G_LIST_MODEL(cd->tempdir_list));
	  i = MIN(i,n-1);
     }
     /* The rows are new */
     row = adw_preferences_group_get_row(cd->tempdirs,i);
     gtk_widget_grab_focus(tempdir_button(row,name));
}

static GdkContentProvider *tempdir_drag(GtkDragSource *source, gdouble x,
					gdouble y, GtkWidget *row)
{
     GdkPaintable *p = gtk_widget_paintable_new(row);
     gtk_drag_source_set_icon(source,p,x,y);
     g_object_unref(p);
     return gdk_content_provider_new_typed
	  (G_TYPE_INT,gtk_list_box_row_get_index(GTK_LIST_BOX_ROW(row)));
}

static gboolean tempdir_drop(GtkDropTarget *target, const GValue *value,
			     gdouble x, gdouble y, ConfigDialog *cd)
{
     GtkWidget *row = gtk_event_controller_get_widget(
	  GTK_EVENT_CONTROLLER(target));
     int i = gtk_list_box_row_get_index(GTK_LIST_BOX_ROW(row));
     if (i != g_value_get_int(value))
	  tempdirs_edit(cd,g_value_get_int(value),i,NULL);
     return TRUE;
}

static GtkWidget *tempdir_row_new(gpointer item, gpointer user_data)
{
     static const struct { gchar *name,*icon,*tooltip; } buttons[] = {
	  { "up", "go-up-symbolic", N_("Move Up") },
	  { "down", "go-down-symbolic", N_("Move Down") },
	  { "remove", "edit-delete-symbolic", N_("Remove") }
     };
     gchar *dir = (gchar *)gtk_string_object_get_string(item);
     g_autofree gchar *name = display_filename(dir);
     GtkWidget *row = adw_action_row_new(),*w;
     GtkEventController *c;
     guint i;
     adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row),FALSE);
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),name);
     if (!try_tempdir(dir))
	  adw_action_row_set_subtitle(ADW_ACTION_ROW(row),
				      _("Not used, no files can be created in it"));
     adw_action_row_add_prefix(ADW_ACTION_ROW(row),gtk_image_new_from_icon_name(
				    "list-drag-handle-symbolic"));
     for (i=0; i<ARRAY_LENGTH(buttons); i++) {
	  w = gtk_button_new_from_icon_name(buttons[i].icon);
	  gtk_widget_set_tooltip_text(w,_(buttons[i].tooltip));
	  gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
	  gtk_widget_add_css_class(w,"flat");
	  g_signal_connect(w,"clicked",G_CALLBACK(tempdir_clicked),user_data);
	  adw_action_row_add_suffix(ADW_ACTION_ROW(row),w);
	  g_object_set_data(G_OBJECT(row),buttons[i].name,w);
     }
     c = GTK_EVENT_CONTROLLER(gtk_drag_source_new());
     gtk_drag_source_set_actions(GTK_DRAG_SOURCE(c),GDK_ACTION_MOVE);
     g_signal_connect(c,"prepare",G_CALLBACK(tempdir_drag),row);
     gtk_widget_add_controller(row,c);
     c = GTK_EVENT_CONTROLLER(gtk_drop_target_new(G_TYPE_INT,GDK_ACTION_MOVE));
     g_signal_connect(c,"drop",G_CALLBACK(tempdir_drop),user_data);
     gtk_widget_add_controller(row,c);
     return row;
}

static void tempdir_answered(gchar *dir, gpointer user_data)
{
     ConfigDialog *cd = user_data;
     guint i,n = g_list_model_get_n_items(G_LIST_MODEL(cd->tempdir_list));
     gchar *c;
     g_autofree gchar *name = NULL;
     if (dir != NULL && !try_tempdir(dir)) {
	  name = display_filename(dir);
	  c = g_strdup_printf(_("No files can be created in the folder %s. Choose "
				"another one."),name);
	  tell_user(cd,c);
	  g_free(c);
     } else if (dir != NULL) {
	  for (i=0; i<n && strcmp(gtk_string_list_get_string(cd->tempdir_list,i),
				  dir); i++) { }
	  if (i == n) tempdirs_edit(cd,-1,n,dir);
     }
     g_object_unref(cd);
}

static void tempdir_add(GtkWidget *button, gpointer user_data)
{
     get_directory(GTK_WINDOW(gtk_widget_get_root(button)),NULL,
		   _("Add Temporary Folder"),tempdir_answered,
		   g_object_ref(gtk_widget_get_ancestor(
				     button,config_dialog_get_type())));
}

/* ---- */

static void config_dialog_init(ConfigDialog *cd)
{
     GtkWidget *row;
     guint i;
     gtk_widget_init_template(GTK_WIDGET(cd));
     for (i=0; i<ARRAY_LENGTH(settings); i++) {
	  row = GTK_WIDGET(gtk_widget_get_template_child(
				GTK_WIDGET(cd),config_dialog_get_type(),
				settings[i].key));
	  if (!strcmp(settings[i].key,"varispeedConv")) rateconv_names(row,TRUE);
	  if (!strcmp(settings[i].key,"speedConv")) rateconv_names(row,FALSE);
	  if (!strcmp(settings[i].key,"sndfileOggMode") &&
	      !sndfile_ogg_supported()) {
	       adw_combo_row_set_selected(ADW_COMBO_ROW(row),2);
	       gtk_widget_set_sensitive(row,FALSE);
	       continue;
	  }
	  setting_connect(cd,row,&settings[i]);
     }
     fallback_init(cd);
     driver_init(cd);
     colors_init(cd);
     cd->tempdir_list = gtk_string_list_new(NULL);
     adw_preferences_group_bind_model(cd->tempdirs,
				      G_LIST_MODEL(cd->tempdir_list),
				      tempdir_row_new,cd,NULL);
     tempdirs_update(cd);
}

static void config_dialog_dispose(GObject *obj)
{
     ConfigDialog *cd = CONFIG_DIALOG(obj);
     GSList *l;
     /* Normally the focus has left the row, which applies a text. Don't lose it if
      * the window is gone. */
     for (l=cd->text_rows; l!=NULL; l=l->next)
	  text_apply(l->data,g_object_get_data(l->data,"setting"));
     g_clear_pointer(&cd->text_rows,g_slist_free);
     gtk_widget_dispose_template(GTK_WIDGET(obj),config_dialog_get_type());
     g_clear_object(&cd->tempdir_list);
     G_OBJECT_CLASS(config_dialog_parent_class)->dispose(obj);
}

#define BIND(field) \
     gtk_widget_class_bind_template_child(wc,ConfigDialog,field)

static void config_dialog_class_init(ConfigDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     guint i;
     G_OBJECT_CLASS(klass)->dispose = config_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/configdialog.ui");
     BIND(sound_page);
     BIND(colors);
     BIND(tempdirs);
     BIND(driver_group);
     BIND(driver);
     BIND(fallback);
     BIND(fallback_channels);
     BIND(fallback_type);
     BIND(fallback_sign);
     BIND(fallback_endian);
     BIND(fallback_packing);
     BIND(fallback_rate);
     for (i=0; i<ARRAY_LENGTH(settings); i++)
	  gtk_widget_class_bind_template_child_full(wc,settings[i].key,FALSE,0);
     gtk_widget_class_bind_template_callback(wc,tempdir_add);
}

AdwDialog *config_dialog_new(void)
{
     return g_object_new(config_dialog_get_type(),NULL);
}
