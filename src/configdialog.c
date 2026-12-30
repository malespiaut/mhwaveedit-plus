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
#include <gdk/gdkkeysyms.h>

#include <math.h>

#include "sound.h"
#include "inifile.h"
#include "main.h"
#include "configdialog.h"
#include "um.h"
#include "mainwindow.h"
#include "tempfile.h"
#include "player.h"
#include "rateconv.h"
#include "gettext.h"
#include "filetypes.h"
#include "gtkfiles.h"

G_DEFINE_TYPE(ConfigDialog,config_dialog,GTK_TYPE_WINDOW)

static void config_dialog_dispose(GObject *obj)
{
     ConfigDialog *cd = CONFIG_DIALOG(obj);
     gchar *c;
     int i;
     if (cd->tempdirs != NULL) {
	  for (i=0; (c=text_list_get_data(cd->tempdirs,i)) != NULL; i++)
	       g_free(c);
	  cd->tempdirs = NULL;
     }
     G_OBJECT_CLASS(config_dialog_parent_class)->dispose(obj);
}

static void config_dialog_class_init(ConfigDialogClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = config_dialog_dispose;
}

static void config_dialog_ok(GtkButton *button, gpointer user_data)
{
    gchar *c;
    gboolean b = FALSE;
    GList *l;
    guint i;
    gint driver;
    ConfigDialog *cd = CONFIG_DIALOG(user_data);
    if (intbox_check(cd->disk_threshold) ||
	intbox_check(cd->view_quality) ||
	intbox_check_limit(cd->recent_files,0,MAINWINDOW_RECENT_MAX,
			   _("number of recent files")) ||
        intbox_check_limit(cd->vzoom_max,1,MAINWINDOW_VZOOM_MAX,
			   _("maximum vertical zoom")) ||
	format_selector_check(cd->fallback_format))
        return;
    c = sound_driver_id_from_index(combo_selected_index(cd->sound_driver));
    g_assert(c != NULL);

    driver = sound_driver_index_from_id(inifile_get(INI_SETTING_SOUNDDRIVER,
						    DEFAULT_DRIVER));
    if (gtk_toggle_button_get_active(cd->driver_autodetect)) {
	 inifile_set(INI_SETTING_SOUNDDRIVER,"auto");
	 /* An unknown driver was already shown as auto detect */
	 b = driver >= 0;
    } else if (combo_selected_index(cd->sound_driver) != driver)
	 b = inifile_set(INI_SETTING_SOUNDDRIVER,c);

    if (b) user_info(_("Some of the settings you have changed will not be "
		     "activated until you restart the program"));

    /* The dialog shows whole kilobytes, so don't round an unchanged value */
    if (cd->disk_threshold->val !=
	inifile_get_guint32(INI_SETTING_REALMAX,
			    INI_SETTING_REALMAX_DEFAULT)/1024)
	 inifile_set_guint32(INI_SETTING_REALMAX,cd->disk_threshold->val*1024);
    inifile_set_guint32(INI_SETTING_VIEW_QUALITY,
			cd->view_quality->val);
    inifile_set_gboolean(INI_SETTING_TIMESCALE,
			 gtk_toggle_button_get_active(cd->time_scale_default));
    inifile_set_gboolean(INI_SETTING_VZOOM,
			 gtk_toggle_button_get_active(cd->vzoom_default));
    inifile_set_gboolean(INI_SETTING_HZOOM,
			 gtk_toggle_button_get_active(cd->hzoom_default));
    inifile_set_gboolean(INI_SETTING_SPEED,
			 gtk_toggle_button_get_active(cd->speed_default));
    inifile_set_gboolean(INI_SETTING_SLABELS,
			 gtk_toggle_button_get_active(cd->labels_default));
    inifile_set_gboolean(INI_SETTING_BUFPOS,
			 gtk_toggle_button_get_active(cd->bufpos_default));
    inifile_set(INI_SETTING_MIXER,
		(char *)gtk_entry_get_text(cd->mixer_utility));
    inifile_set_gboolean("useGeometry",
			 gtk_toggle_button_get_active(cd->remember_geometry));
    inifile_set_gboolean("drawImprove",
			 gtk_toggle_button_get_active(cd->improve));
    inifile_set_gboolean("mainwinFront",
			 gtk_toggle_button_get_active(cd->mainwin_front));

    default_time_mode = combo_selected_index(cd->time_display);
    inifile_set_guint32(INI_SETTING_TIME_DISPLAY,default_time_mode);

    default_time_mode = combo_selected_index(cd->time_display);
    inifile_set_guint32(INI_SETTING_TIME_DISPLAY,default_time_mode);

    default_timescale_mode = combo_selected_index(cd->time_display_timescale);
    inifile_set_guint32(INI_SETTING_TIME_DISPLAY_SCALE,default_timescale_mode);

    sound_lock_driver = gtk_toggle_button_get_active(cd->sound_lock);
    inifile_set_gboolean("soundLock",sound_lock_driver);

    status_bar_roll_cursor = gtk_toggle_button_get_active(cd->roll_cursor);
    inifile_set_gboolean("rollCursor",status_bar_roll_cursor);

    output_byteswap_flag = gtk_toggle_button_get_active(cd->output_bswap);
    inifile_set_gboolean("outputByteswap",output_byteswap_flag);

    output_stereo_flag = gtk_toggle_button_get_active(cd->output_stereo);
    inifile_set_gboolean("outputStereo",output_stereo_flag);

    view_follow_strict_flag = 
	 gtk_toggle_button_get_active(cd->center_cursor);
    inifile_set_gboolean("centerCursor",view_follow_strict_flag);

    autoplay_mark_flag = gtk_toggle_button_get_active(cd->mark_autoplay);
    inifile_set_gboolean("autoPlayMark",autoplay_mark_flag);

    l = NULL;
    b = FALSE;
    for (i=0; (c=text_list_get_data(cd->tempdirs,i)) != NULL; i++) {
	 l = g_list_append(l,c);
	 b = b || g_strcmp0(c,get_configured_temp_directory(i)) != 0;
    }
    /* Don't save the default directories if the list is unchanged */
    if (b || get_configured_temp_directory(i) != NULL) set_temp_directories(l);
    g_list_free(l);

    inifile_set_guint32("recentFiles",cd->recent_files->val);

    inifile_set_guint32("vzoomMax",cd->vzoom_max->val);

    format_selector_get(cd->fallback_format,&player_fallback_format);
    format_selector_save_to_inifile(cd->fallback_format,"playerFallback");

    chunk_filter_use_floating_tempfiles = 
	 gtk_toggle_button_get_active(cd->floating_tempfiles);
    inifile_set_gboolean("tempfilesFP",chunk_filter_use_floating_tempfiles);   

    varispeed_reset_flag = 
	 gtk_toggle_button_get_active(cd->varispeed_autoreset);
    inifile_set_gboolean("speedReset",varispeed_reset_flag);

    varispeed_smooth_flag = 
	 !gtk_toggle_button_get_active(cd->varispeed_fast);
    inifile_set_gboolean("speedSmooth",varispeed_smooth_flag);

    b = gtk_toggle_button_get_active(cd->varispeed_enable);
    inifile_set_gboolean("varispeed",b);
    mainwindow_set_speed_sensitive(b);
    inifile_set_guint32("varispeedConv",
			combo_selected_index(cd->varispeed_method));
    inifile_set_guint32("speedConv",combo_selected_index(cd->speed_method));

    dither_editing = gtk_toggle_button_get_active(cd->dither_editing);
    inifile_set_guint32("ditherEditing",
			dither_editing?DITHER_MINIMAL:DITHER_NONE);
    dither_playback = gtk_toggle_button_get_active(cd->dither_playback);
    inifile_set_guint32("ditherPlayback",
			dither_playback?DITHER_MINIMAL:DITHER_NONE);

    if (sndfile_ogg_supported())
	 inifile_set_guint32("sndfileOggMode",
			     combo_selected_index(cd->oggmode));

    sample_convert_mode = combo_selected_index(cd->convmode);
    inifile_set_guint32("sampleMode",sample_convert_mode);

    gtk_widget_destroy(GTK_WIDGET(cd));

    mainwindow_update_texts();
}

static void sound_settings_click(GtkButton *button, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     sound_driver_show_preferences(
	  sound_driver_id_from_index(combo_selected_index(cd->sound_driver)));
}

static void sound_driver_changed(Combo *combo, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     gchar *c;
     c = combo_selected_string(combo);
     gtk_widget_set_sensitive(GTK_WIDGET(cd->sound_driver_prefs),
			      sound_driver_has_preferences(
				   sound_driver_id_from_name(c)));
     g_free(c);
}

static void color_set(GtkColorButton *button, gpointer user_data)
{
     gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(button),user_data);
}

static void color_apply(GtkButton *button, gpointer user_data)
{
     GdkRGBA *c = (GdkRGBA *)user_data;
     set_custom_colors(c);
}

static void colors_click(GtkButton *button, gpointer user_data)
{
     GtkWidget *a,*b,*c,*d;
     GtkLabel *l;
     gint i;
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     GdkRGBA *ctable;
     GtkAccelGroup* ag;
     ag = gtk_accel_group_new();
          
     ctable = g_malloc(CUSTOM_COLOR_COUNT*sizeof(GdkRGBA));
     for (i=FIRST_CUSTOM_COLOR; i<LAST_COLOR; i++)
	  memcpy(&ctable[i-FIRST_CUSTOM_COLOR],get_color(i),sizeof(GdkRGBA));

     a = gtk_window_new(GTK_WINDOW_TOPLEVEL);
     gtk_window_set_modal(GTK_WINDOW(a),TRUE);
     gtk_window_set_transient_for(GTK_WINDOW(a),GTK_WINDOW(cd));
     gtk_window_set_title(GTK_WINDOW(a),_("Colors"));
     gtk_window_set_resizable(GTK_WINDOW(a),FALSE);
     g_object_set_data_full(G_OBJECT(a),"colors",ctable,g_free);
     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
     gtk_widget_show(b);
     set_margins(b,5,5);
     gtk_container_add(GTK_CONTAINER(a),b);
     c = gtk_grid_new();
     gtk_widget_show(c);
     gtk_grid_set_column_spacing(GTK_GRID(c),10);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     for (i=0; i<CUSTOM_COLOR_COUNT; i++) {
	  l = attach_label(_(color_names[i+FIRST_CUSTOM_COLOR]),c,i,0);
	  d = gtk_color_button_new_with_rgba(&ctable[i]);
	  gtk_widget_show(d);
	  gtk_color_button_set_title(GTK_COLOR_BUTTON(d),
				     _(color_names[i+FIRST_CUSTOM_COLOR]));
	  gtk_label_set_mnemonic_widget(l,d);
	  gtk_widget_set_hexpand(d,TRUE);
	  g_signal_connect(d,"color-set",G_CALLBACK(color_set),&ctable[i]);
	  gtk_grid_attach(GTK_GRID(c),d,1,i,1,1);
     }
     c = button_row_new();
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     d = gtk_button_new_with_mnemonic(_("_Preview"));
     gtk_widget_show(d);
     g_signal_connect(d,"clicked",G_CALLBACK(color_apply),ctable);     
     gtk_container_add(GTK_CONTAINER(c),d);
     d = gtk_button_new_with_mnemonic(_("_OK"));
     gtk_widget_show(d);
     g_signal_connect(d,"clicked",G_CALLBACK(color_apply),ctable);
     g_signal_connect(d,"clicked",G_CALLBACK(save_colors),NULL);
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_widget_destroy),a);
     gtk_container_add(GTK_CONTAINER(c),d);
     gtk_widget_set_can_default(d,TRUE);
     gtk_widget_grab_default(d);

     d = gtk_button_new_with_mnemonic(_("_Cancel"));
     gtk_widget_show(d);
     gtk_widget_add_accelerator (d, "clicked", ag, GDK_KEY_Escape, 0,
				 (GtkAccelFlags) 0);
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(set_custom_colors),NULL);
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_widget_destroy),a);
     gtk_container_add(GTK_CONTAINER(c),d);

     gtk_widget_show(a);
     gtk_window_add_accel_group(GTK_WINDOW (a), ag);
}

static void tempdir_list_append(ConfigDialog *cd, gchar *dir)
{
     gchar *c;
     if (try_tempdir(dir))
	  text_list_append(cd->tempdirs,dir,g_strdup(dir));
     else {
	  c = g_strdup_printf(_("%s (not available)"),dir);
	  text_list_append(cd->tempdirs,c,g_strdup(dir));
	  g_free(c);
     }
}

static void tempdir_add_click(GtkButton *button, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     gchar *ch;
     ch = (gchar *)gtk_entry_get_text(cd->tempdir_add_entry);
     if (ch[0] == 0) return;
     tempdir_list_append(cd,ch);
     gtk_entry_set_text(cd->tempdir_add_entry,"");
}

static void tempdir_remove_click(GtkButton *button, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     int i = text_list_selected_index(cd->tempdirs);
     g_free(text_list_get_data(cd->tempdirs,i));
     text_list_remove(cd->tempdirs,i);
}

static void tempdir_up_click(GtkButton *button, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     int i = text_list_selected_index(cd->tempdirs);
     text_list_move(cd->tempdirs,i,i-1);
}

static void tempdir_down_click(GtkButton *button, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     int i = text_list_selected_index(cd->tempdirs);
     text_list_move(cd->tempdirs,i,i+1);
}

static void tempdir_browse_click(GtkButton *button, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     gchar *c,*d;
     c = (gchar *)gtk_entry_get_text(cd->tempdir_add_entry);
     d = get_directory(c,_("Browse directory"));
     if (d != NULL) {
	  gtk_entry_set_text(cd->tempdir_add_entry,d);
	  g_free(d);
     }
}


static void tempdir_select(TextList *list, gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     gboolean b = text_list_selected_index(list) >= 0;
     gtk_widget_set_sensitive(GTK_WIDGET(cd->tempdir_remove),b);
     gtk_widget_set_sensitive(GTK_WIDGET(cd->tempdir_up),b);
     gtk_widget_set_sensitive(GTK_WIDGET(cd->tempdir_down),b);
}

static void driver_autodetect_toggled(GtkToggleButton *button, 
				      gpointer user_data)
{
     ConfigDialog *cd = CONFIG_DIALOG(user_data);
     gboolean b;
     b = gtk_toggle_button_get_active(button);
     gtk_widget_set_sensitive(GTK_WIDGET(cd->sound_driver), !b);
}

static void config_dialog_init(ConfigDialog *cd)
{
    GtkWidget *w,*a,*b,*c,*d,*e,*f,*g,*h;
    GList *l;
    GtkAccelGroup *ag;
    guint i,j;
    gint driver;
    gchar *ch;

    ag = gtk_accel_group_new();

    gtk_window_set_title(GTK_WINDOW(cd),_("Preferences"));
    gtk_window_set_modal(GTK_WINDOW(cd),TRUE);
    gtk_window_set_default_size(GTK_WINDOW(cd),10,400);

    /* Create the main widgets */

    w = intbox_new( inifile_get_guint32( INI_SETTING_REALMAX, 
					 INI_SETTING_REALMAX_DEFAULT )/1024);
    cd->disk_threshold = INTBOX(w);

    w = combo_new();
    cd->sound_driver = COMBO(w);
    l = sound_driver_valid_names();
    /* The running driver may be another one, from the --driver option */
    driver = sound_driver_index_from_id(inifile_get(INI_SETTING_SOUNDDRIVER,
						    DEFAULT_DRIVER));
    combo_set_items(cd->sound_driver,l,
		    driver < 0 ? sound_driver_index() : driver);
    g_list_free(l);
    g_signal_connect(cd->sound_driver,"selection_changed",
		     G_CALLBACK(sound_driver_changed),cd);    

    i = rateconv_driver_count(TRUE);
    for (l=NULL,j=0; j<i; j++)
	 l = g_list_append(l,(gpointer)rateconv_driver_name(TRUE,j));

    w = combo_new();
    cd->varispeed_method = COMBO(w);
    j = inifile_get_guint32("varispeedConv",i-1);
    if (j >= i) j = i-1;
    combo_set_items(cd->varispeed_method, l, j);

    g_list_free(l);

    i = rateconv_driver_count(FALSE);
    for (l=NULL,j=0; j<i; j++)
	 l = g_list_append(l,(gpointer)rateconv_driver_name(FALSE,j));

    w = combo_new();
    cd->speed_method = COMBO(w);
    j = inifile_get_guint32("speedConv",0);
    if (j >= i) j = 0;
    combo_set_items(cd->speed_method, l, j);

    g_list_free(l);

    w = gtk_entry_new();
    gtk_widget_show(w);
    cd->mixer_utility = GTK_ENTRY(w);
    gtk_entry_set_text(cd->mixer_utility,inifile_get(INI_SETTING_MIXER,
						     INI_SETTING_MIXER_DEFAULT));


    w = intbox_new(inifile_get_guint32(INI_SETTING_VIEW_QUALITY,
				       INI_SETTING_VIEW_QUALITY_DEFAULT));
    cd->view_quality = INTBOX(w);

    w = gtk_check_button_new_with_mnemonic(_("Show _time scale by default"));
    gtk_widget_show(w);
    cd->time_scale_default = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->time_scale_default,inifile_get_gboolean(
				      INI_SETTING_TIMESCALE, 
				      INI_SETTING_TIMESCALE_DEFAULT));

    w = gtk_check_button_new_with_mnemonic(
	 _("Show _horizontal zoom slider by default"));
    gtk_widget_show(w);
    cd->hzoom_default = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->hzoom_default,inifile_get_gboolean(
				      INI_SETTING_HZOOM, 
				      INI_SETTING_HZOOM_DEFAULT));

    w = gtk_check_button_new_with_mnemonic(
	 _("Show _vertical zoom slider by default"));
    gtk_widget_show(w);
    cd->vzoom_default = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->vzoom_default,inifile_get_gboolean(
				      INI_SETTING_VZOOM, 
				      INI_SETTING_VZOOM_DEFAULT));

    w = gtk_check_button_new_with_mnemonic(_("Show _speed slider by default"));
    gtk_widget_show(w);
    cd->speed_default = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->speed_default,inifile_get_gboolean(
				      INI_SETTING_SPEED, 
				      INI_SETTING_SPEED_DEFAULT));

    w = gtk_check_button_new_with_mnemonic(
	 _("Show slider l_abels by default"));
    gtk_widget_show(w);
    cd->labels_default = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->labels_default,
				 inifile_get_gboolean(INI_SETTING_SLABELS,
						      INI_SETTING_SLABELS_DEFAULT));

    w = gtk_check_button_new_with_mnemonic(
	 _("Show playback buffer positio_n by default"));
    gtk_widget_show(w);
    cd->bufpos_default = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->bufpos_default,
				 inifile_get_gboolean(INI_SETTING_BUFPOS,
						      INI_SETTING_BUFPOS_DEFAULT));

    w = gtk_button_new_with_mnemonic(_("_Settings"));
    gtk_widget_show(w);
    g_signal_connect(w,"clicked",G_CALLBACK(sound_settings_click),cd);
    gtk_widget_set_sensitive(w,sound_driver_has_preferences(
				  sound_driver_id_from_index(
				       combo_selected_index(cd->sound_driver))));
    cd->sound_driver_prefs = GTK_BUTTON(w);

    w = gtk_check_button_new_with_mnemonic(
	 _("_Keep sound driver opened (to avoid start/stop clicks)"));
    gtk_widget_show(w);
    cd->sound_lock = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->sound_lock,sound_lock_driver);

    w = gtk_check_button_new_with_mnemonic(
	 _("_Byte-swap output (try this if playback sounds horrible)"));
    gtk_widget_show(w);
    cd->output_bswap = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->output_bswap,output_byteswap_flag);

    w = gtk_check_button_new_with_mnemonic(_("Play _mono files as stereo"));
    gtk_widget_show(w);
    cd->output_stereo = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->output_stereo,output_stereo_flag);

    w = gtk_check_button_new_with_mnemonic(
	 _("_Update cursor information while playing"));
    gtk_widget_show(w);
    cd->roll_cursor = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->roll_cursor,status_bar_roll_cursor);

    w = gtk_check_button_new_with_mnemonic(
	 _("_Keep cursor in center of view when following playback"));
    gtk_widget_show(w);
    cd->center_cursor = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->center_cursor,
				 view_follow_strict_flag);

    w = gtk_check_button_new_with_mnemonic(
	 _("_Auto-start playback when jumping to mark"));
    gtk_widget_show(w);
    cd->mark_autoplay = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->mark_autoplay,autoplay_mark_flag);

    w = gtk_check_button_new_with_mnemonic(
	 _("Enable _variable speed playback"));
    gtk_widget_show(w);
    cd->varispeed_enable = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->varispeed_enable,
				 inifile_get_gboolean("varispeed",TRUE));

    w = gtk_check_button_new_with_mnemonic(_("Auto-_reset speed"));
    gtk_widget_show(w);
    cd->varispeed_autoreset = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->varispeed_autoreset,varispeed_reset_flag);
    
    w = gtk_check_button_new_with_mnemonic(_("Use fast and noisy method"));
    gtk_widget_show(w);
    cd->varispeed_fast = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->varispeed_fast,!varispeed_smooth_flag);
    
    w = combo_new();
    cd->time_display = COMBO(w);
    l = NULL;
    l = g_list_append(l,_("(H')MM:SS.t"));
    l = g_list_append(l,_("(H')MM:SS.mmmm"));
    l = g_list_append(l,translate_strip(N_("TimeDisplay|Samples")));
    l = g_list_append(l,_("Time Code 24fps"));
    l = g_list_append(l,_("Time Code 25fps (PAL)"));
    l = g_list_append(l,_("Time Code 29.97fps (NTSC)"));
    l = g_list_append(l,_("Time Code 30fps"));
    combo_set_items(cd->time_display,l,default_time_mode);

    w = combo_new();
    cd->time_display_timescale = COMBO(w);
    combo_set_items(cd->time_display_timescale,l,default_timescale_mode);

    g_list_free(l);

    w = gtk_check_button_new_with_mnemonic(
	 _("_Remember window sizes/positions"));
    gtk_widget_show(w);
    cd->remember_geometry = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->remember_geometry,
				 inifile_get_gboolean("useGeometry",FALSE));

    w = gtk_check_button_new_with_mnemonic(
	 _("_Draw waveform a second time with improved quality"));
    gtk_widget_show(w);
    cd->improve = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->improve,
				 inifile_get_gboolean("drawImprove",TRUE));


    w = text_list_new();
    cd->tempdirs = TEXT_LIST(w);
    for (i=0; 1; i++) {
	 ch = get_configured_temp_directory(i);
	 if (ch == NULL) break;
	 tempdir_list_append(cd,ch);
    }
    g_signal_connect(w,"selection_changed",G_CALLBACK(tempdir_select),cd);
    

    w = gtk_entry_new();
    gtk_widget_show(w);
    cd->tempdir_add_entry = GTK_ENTRY(w);


    w = gtk_button_new_with_mnemonic(_("_Remove"));
    gtk_widget_show(w);
    g_signal_connect(w,"clicked",G_CALLBACK(tempdir_remove_click),cd);
    gtk_widget_set_sensitive(w,FALSE);
    cd->tempdir_remove = GTK_BUTTON(w);
    w = gtk_button_new_with_mnemonic(_("_Add"));
    gtk_widget_show(w);
    g_signal_connect(w,"clicked",G_CALLBACK(tempdir_add_click),cd);
    cd->tempdir_add = GTK_BUTTON(w);
    w = gtk_button_new_with_mnemonic(_("_Browse..."));
    gtk_widget_show(w);
    g_signal_connect(w,"clicked",G_CALLBACK(tempdir_browse_click),cd);
    cd->tempdir_browse = GTK_BUTTON(w);
    w = gtk_button_new_with_mnemonic(_("_Up"));
    gtk_widget_show(w);
    g_signal_connect(w,"clicked",G_CALLBACK(tempdir_up_click),cd);
    gtk_widget_set_sensitive(w,FALSE);
    cd->tempdir_up = GTK_BUTTON(w);
    w = gtk_button_new_with_mnemonic(_("_Down"));
    gtk_widget_show(w);
    g_signal_connect(w,"clicked",G_CALLBACK(tempdir_down_click),cd);
    gtk_widget_set_sensitive(w,FALSE);
    cd->tempdir_down = GTK_BUTTON(w);

    w = intbox_new(inifile_get_guint32("recentFiles",4));
    cd->recent_files = INTBOX(w);

    w = intbox_new(inifile_get_guint32("vzoomMax",100));
    cd->vzoom_max = INTBOX(w);
    
    w = gtk_check_button_new_with_mnemonic(
	 _("Keep main _window in front after applying effect"));
    gtk_widget_show(w);
    cd->mainwin_front = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->mainwin_front,
				 inifile_get_gboolean("mainwinFront",TRUE));


    w = format_selector_new(TRUE);
    format_selector_set(FORMAT_SELECTOR(w),&player_fallback_format);
    cd->fallback_format = FORMAT_SELECTOR(w);


    w = gtk_check_button_new_with_mnemonic(
	 _("_Use floating-point temporary files"));
    gtk_widget_show(w);
    cd->floating_tempfiles = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->floating_tempfiles,
				 chunk_filter_use_floating_tempfiles);

    w = gtk_check_button_new_with_mnemonic(_("Enable _dithering for editing"));
    gtk_widget_show(w);
    cd->dither_editing = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->dither_editing,dither_editing);
    
    w = gtk_check_button_new_with_mnemonic(
	 _("Enable dithering for _playback"));
    gtk_widget_show(w);
    cd->dither_playback = GTK_TOGGLE_BUTTON(w);
    gtk_toggle_button_set_active(cd->dither_playback,dither_playback);

    w = gtk_check_button_new_with_mnemonic(
	 _("Auto dete_ct driver on each start-up"));
    gtk_widget_show(w);
    cd->driver_autodetect = GTK_TOGGLE_BUTTON(w);
    if (driver < 0) {
	 gtk_widget_set_sensitive(GTK_WIDGET(cd->sound_driver),FALSE);
	 gtk_toggle_button_set_active(cd->driver_autodetect,TRUE);
    }
    g_signal_connect(w,"toggled",G_CALLBACK(driver_autodetect_toggled),cd);

    w = combo_new();
    l = NULL;
    l = g_list_append(l,_("Direct access"));
    l = g_list_append(l,_("Decompress"));
    l = g_list_append(l,_("Bypass"));
    i = inifile_get_guint32("sndfileOggMode",1);
    combo_set_items(COMBO(w),l,(i>2)?1:i);
    g_list_free(l);
    if (!sndfile_ogg_supported()) {
	 combo_set_selection(COMBO(w),2);
	 gtk_widget_set_sensitive(w,FALSE);
    }
    cd->oggmode = COMBO(w);

    w = combo_new();
    l = NULL;
    l = g_list_append(l,_("Biased"));
    l = g_list_append(l,_("Pure-Scaled"));
    combo_set_items(COMBO(w),l,sample_convert_mode);
    g_list_free(l);
    cd->convmode = COMBO(w);

    /* Layout the window */
    
    a = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
    gtk_widget_show(a);
    set_margins(a,5,5);
    gtk_container_add(GTK_CONTAINER(cd),a);
    b = gtk_notebook_new();
    gtk_widget_show(b);
    gtk_notebook_set_tab_pos(GTK_NOTEBOOK(b),GTK_POS_TOP);
    gtk_widget_set_vexpand(b,TRUE);
    gtk_box_pack_start(GTK_BOX(a),b,FALSE,TRUE,0);



    c = gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_show(c);
    set_margins(c,8,8);
    gtk_notebook_append_page(GTK_NOTEBOOK(b),c,gtk_label_new(_("Interface")));
    d = gtk_frame_new(_(" Main window "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = GTK_WIDGET(cd->remember_geometry);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->mainwin_front);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new(_("Number of recent files in File menu: "));
    gtk_widget_show(g);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->recent_files);
    set_margins(g,8,0);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);

    d = gtk_frame_new(_(" View "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = GTK_WIDGET(cd->improve);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_button_new_with_mnemonic(_("Customize co_lors..."));
    gtk_widget_show(g);
    g_signal_connect(g,"clicked",G_CALLBACK(colors_click),cd);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);

    d = gtk_frame_new(_(" Window contents "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = GTK_WIDGET(cd->time_scale_default);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->hzoom_default);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->vzoom_default);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->speed_default);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->labels_default);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->bufpos_default);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new(_("Vertical zoom limit: "));
    gtk_widget_show(g);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->vzoom_max);
    set_margins(g,8,0);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = gtk_label_new(_("x"));
    gtk_widget_show(g);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);


    c = gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_show(c);
    set_margins(c,8,8);
    gtk_notebook_append_page(GTK_NOTEBOOK(b),c,gtk_label_new(_("Sound")));
    d = gtk_frame_new(_(" Driver options "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new_with_mnemonic(_("_Driver:"));
    gtk_widget_show(g);
    gtk_label_set_mnemonic_widget(GTK_LABEL(g),GTK_WIDGET(cd->sound_driver));
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->sound_driver);
    set_margins(g,8,0);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->sound_driver_prefs);
    set_margins(g,3,0);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->driver_autodetect);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->output_bswap);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->sound_lock);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->output_stereo);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);

    d = gtk_frame_new(_(" Fallback format "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = gtk_label_new(_("Sample format to try when the sound file's format isn't"
		      " supported."));
    gtk_widget_show(f);
    gtk_label_set_line_wrap(GTK_LABEL(f),TRUE);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->fallback_format);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    
    


    c = gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_show(c);
    set_margins(c,8,8);
    gtk_notebook_append_page(GTK_NOTEBOOK(b),c,gtk_label_new(_("Playback")));

    d = gtk_frame_new(_(" Playback settings "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = GTK_WIDGET(cd->mark_autoplay);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->roll_cursor);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->center_cursor);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    
    d = gtk_frame_new(_(" Variable speed "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = GTK_WIDGET(cd->varispeed_enable);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->varispeed_fast);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->varispeed_autoreset);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);    
    

    c = gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_show(c);
    set_margins(c,8,8);
    gtk_notebook_append_page(GTK_NOTEBOOK(b),c,gtk_label_new(_("Files")));

    d = gtk_frame_new(_(" Temporary file directories "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = gtk_grid_new();
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_scrolled_window_new(NULL,NULL);
    gtk_widget_show(g);
    gtk_widget_set_hexpand(g,TRUE);
    gtk_grid_attach(GTK_GRID(f),g,0,0,2,4);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(g),GTK_POLICY_NEVER,
				   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(g),GTK_SHADOW_IN);
    h = GTK_WIDGET(cd->tempdirs);
    gtk_container_add(GTK_CONTAINER(g),h);
    g = GTK_WIDGET(cd->tempdir_up);
    gtk_grid_attach(GTK_GRID(f),g,2,0,1,1);
    g = GTK_WIDGET(cd->tempdir_down);
    gtk_grid_attach(GTK_GRID(f),g,2,1,1,1);
    g = GTK_WIDGET(cd->tempdir_remove);
    gtk_grid_attach(GTK_GRID(f),g,2,2,1,1);
    g = GTK_WIDGET(cd->tempdir_add_entry);
    gtk_widget_set_hexpand(g,TRUE);
    set_margins(g,0,4);
    gtk_grid_attach(GTK_GRID(f),g,0,4,1,1);
    g = GTK_WIDGET(cd->tempdir_browse);
    set_margins(g,0,4);
    gtk_grid_attach(GTK_GRID(f),g,1,4,1,1);
    g = GTK_WIDGET(cd->tempdir_add);
    set_margins(g,0,4);
    gtk_grid_attach(GTK_GRID(f),g,2,4,1,1);

    d = gtk_frame_new(_(" Temporary file settings "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = gtk_label_new(_("To avoid rounding errors when applying more than one "
		      "effect on the same data, floating-point temporary "
		      "files can be used. However, this will increase disk "
		      "and CPU usage."));
    gtk_widget_show(f);
    gtk_label_set_line_wrap(GTK_LABEL(f),TRUE);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->floating_tempfiles);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = gtk_label_new(_("Some versions of libsndfile supports accessing "
			"Ogg files without decompressing to a temporary "
			"file."));
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    gtk_label_set_line_wrap(GTK_LABEL(f),TRUE);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new("Libsndfile ogg handling: ");
    gtk_widget_show(g);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->oggmode);
    gtk_widget_set_hexpand(g,TRUE);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,TRUE,0);

    c = gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_show(c);
    set_margins(c,8,8);
    gtk_notebook_append_page(GTK_NOTEBOOK(b),c,gtk_label_new(_("Quality")));
    
    d = gtk_frame_new(_(" Rate conversions "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    gtk_container_add(GTK_CONTAINER(d),e);
    set_margins(e,5,5);
    f = gtk_grid_new();
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    attach_label(_("Varispeed: "),f,0,0);
    attach_label(_("Speed effect: "),f,1,0);
    g = GTK_WIDGET(cd->varispeed_method);
    gtk_widget_set_hexpand(g,TRUE);
    gtk_grid_attach(GTK_GRID(f),g,1,0,1,1);
    g = GTK_WIDGET(cd->speed_method);
    gtk_widget_set_hexpand(g,TRUE);
    gtk_grid_attach(GTK_GRID(f),g,1,1,1,1);
    gtk_grid_set_row_spacing(GTK_GRID(f),4);

    d = gtk_frame_new(_(" Dithering "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    gtk_container_add(GTK_CONTAINER(d),e);
    set_margins(e,5,5);

    f = GTK_WIDGET(cd->dither_editing);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    f = GTK_WIDGET(cd->dither_playback);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);

    d = gtk_frame_new(_(" Sample conversion "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    gtk_container_add(GTK_CONTAINER(d),e);
    set_margins(e,5,5);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new(_("Normalization mode: "));
    gtk_widget_show(g);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->convmode);
    gtk_widget_set_hexpand(g,TRUE);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,TRUE,0);

    c = gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_show(c);
    set_margins(c,8,8);
    gtk_notebook_append_page(GTK_NOTEBOOK(b),c,gtk_label_new(_("Other")));

    d = gtk_frame_new(_(" Time format "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);    

    e = gtk_grid_new();
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    gtk_grid_set_row_spacing(GTK_GRID(e),4);

    g = gtk_label_new_with_mnemonic(_("Display t_imes as: "));
    gtk_widget_show(g);
    gtk_label_set_mnemonic_widget(GTK_LABEL(g),GTK_WIDGET(cd->time_display));
    gtk_label_set_xalign(GTK_LABEL(g),0);
    gtk_grid_attach(GTK_GRID(e),g,0,0,1,1);

    g = GTK_WIDGET(cd->time_display);
    gtk_widget_set_hexpand(g,TRUE);
    gtk_grid_attach(GTK_GRID(e),g,1,0,1,1);


    g = gtk_label_new_with_mnemonic(_("Times_cale format: "));
    gtk_widget_show(g);
    gtk_label_set_mnemonic_widget(GTK_LABEL(g),
				  GTK_WIDGET(cd->time_display_timescale));
    gtk_label_set_xalign(GTK_LABEL(g),0);
    gtk_grid_attach(GTK_GRID(e),g,0,1,1,1);

    g = GTK_WIDGET(cd->time_display_timescale);
    gtk_widget_set_hexpand(g,TRUE);
    gtk_grid_attach(GTK_GRID(e),g,1,1,1,1);



    d = gtk_frame_new(_(" External applications "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    set_margins(f,0,3);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new_with_mnemonic(_("Mi_xer utility: "));
    gtk_widget_show(g);
    gtk_label_set_mnemonic_widget(GTK_LABEL(g),GTK_WIDGET(cd->mixer_utility));
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->mixer_utility);
    set_margins(g,8,0);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);

    
    c = gtk_box_new(GTK_ORIENTATION_VERTICAL,14);
    gtk_widget_show(c);
    set_margins(c,8,8);
    gtk_notebook_append_page(GTK_NOTEBOOK(b),c,gtk_label_new(_("Advanced")));
    d = gtk_frame_new(_(" Advanced settings "));
    gtk_widget_show(d);
    gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
    e = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
    gtk_widget_show(e);
    set_margins(e,5,5);
    gtk_container_add(GTK_CONTAINER(d),e);
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new_with_mnemonic(_("Disk editing _threshold: "));
    gtk_widget_show(g);
    gtk_label_set_mnemonic_widget(GTK_LABEL(g),
				  GTK_WIDGET(cd->disk_threshold));
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);    
    g = GTK_WIDGET(cd->disk_threshold);
    gtk_widget_set_hexpand(g,TRUE);
    set_margins(g,8,0);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,TRUE,0);
    g = gtk_label_new("K ");
    gtk_widget_show(g);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    
    f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(f);
    gtk_box_pack_start(GTK_BOX(e),f,FALSE,FALSE,0);
    g = gtk_label_new_with_mnemonic(_("View _quality:"));
    gtk_widget_show(g);
    gtk_label_set_mnemonic_widget(GTK_LABEL(g),GTK_WIDGET(cd->view_quality));
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);
    g = GTK_WIDGET(cd->view_quality);
    gtk_widget_set_hexpand(g,TRUE);
    set_margins(g,8,0);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,TRUE,0);
    g = gtk_label_new(_("samples/pixel"));
    gtk_widget_show(g);
    gtk_box_pack_start(GTK_BOX(f),g,FALSE,FALSE,0);    

    b = button_row_new();
    gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);


    c = gtk_button_new_with_mnemonic(_("_OK"));
    gtk_widget_show(c);
    gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_KP_Enter, 0, 
				(GtkAccelFlags) 0);
    gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_Return, 0, 
				(GtkAccelFlags) 0);
    g_signal_connect(c,"clicked",G_CALLBACK(config_dialog_ok),cd);

    gtk_container_add (GTK_CONTAINER (b), c);
    gtk_widget_set_can_default(c,TRUE);

    c = gtk_button_new_with_mnemonic(_("_Close"));
    gtk_widget_show(c);
    gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_Escape, 0, 
				(GtkAccelFlags) 0);
    g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_widget_destroy),cd);
    gtk_container_add (GTK_CONTAINER (b), c);
    gtk_widget_set_can_default(c,TRUE);

    gtk_window_add_accel_group(GTK_WINDOW (cd), ag);


}

GtkWidget *config_dialog_new(void)
{
     GtkWidget *w;
     w = g_object_new(config_dialog_get_type(),NULL);
     /* Not in init: g_object_new() resets the parent after it */
     set_dialog_parent(GTK_WINDOW(w));
     return w;
}
