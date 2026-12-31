/*
 * Copyright (C) 2002 2003 2004 2005 2006, Magnus Hjorth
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

#include "gettext.h"

#include "mainwindow.h"
#include "mapchannelsdialog.h"
#include "effectbrowser.h"
#include "um.h"
#include "main.h"

G_DEFINE_TYPE(MapChannelsDialog,map_channels_dialog,effect_dialog_get_type())

struct params {
     guint channels_out;
     gboolean map[8*8];
};

static const gchar *too_many_channels = 
     N_("Map channels only supports files with up to 8 channels.");

static Chunk *map_channels_dialog_apply_proc(Chunk *chunk, StatusBar *bar,
					     gpointer user_data)
{
     struct params *p = user_data;
     return chunk_remap_channels(chunk,p->channels_out,p->map,dither_editing,
				 bar);
}

static gboolean map_channels_dialog_apply(EffectDialog *ed)
{
     guint i,j;
     struct params *p;

     Document *d = EFFECT_BROWSER(ed->eb)->dl->selected;
     MapChannelsDialog *mcd = MAP_CHANNELS_DIALOG(ed);

     g_assert(mcd->channels_in == d->chunk->format.channels);

     if (mcd->channels_in > 8) {
	  tell_user(ed,_(too_many_channels));
	  return TRUE;
     }

     if (spin_check(mcd->outchannels,_("output channels")))
	  return TRUE;

     p = g_new(struct params,1);
     p->channels_out = mcd->channels_out;
     for (i=0; i<mcd->channels_in; i++)
	  for (j=0; j<mcd->channels_out; j++)
	       p->map[i*mcd->channels_out + j] = 
		    gtk_check_button_get_active(mcd->channel_map[i*8+j]);
     
     effect_dialog_run(ed,map_channels_dialog_apply_proc,FALSE,p);
     return FALSE;
}

static void map_channels_dialog_target_changed(EffectDialog *ed) 
{
     MapChannelsDialog *ccd = MAP_CHANNELS_DIALOG(ed);
     if (ccd->channels_in != EFFECT_BROWSER(ed->eb)->dl->format.channels)
	  effect_browser_invalidate_effect(EFFECT_BROWSER(ed->eb),
					   "mapchannels",'B');
}

static void numchannels_changed(GtkSpinButton *box, gpointer user_data)
{
     MapChannelsDialog *mcd = MAP_CHANNELS_DIALOG(user_data);
     int i,j,val = gtk_spin_button_get_value(box);

     mcd->channels_out = val;

     for (i=0; i<8; i++) {
	  gtk_widget_set_visible(mcd->outnames[i],i < val);
	  for (j=0; j<mcd->channels_in; j++)
	       gtk_widget_set_visible(GTK_WIDGET(mcd->channel_map[j*8+i]),
				      i < val);
     }      
}

static void map_channels_setup(EffectDialog *ed)
{
    int i,j;
    GtkWidget *w;
    gchar *c;
    guint channels_in = EFFECT_BROWSER(ed->eb)->dl->format.channels;
    MapChannelsDialog *mcd = MAP_CHANNELS_DIALOG(ed);

    mcd->channels_in = channels_in;
    if (channels_in > 8) {
	 adw_preferences_group_set_description(mcd->main_group,
					       _(too_many_channels));
	 gtk_widget_set_visible(mcd->outchannels_row,FALSE);
	 gtk_widget_set_visible(mcd->map_group,FALSE);
	 return;
    }

    mcd->channels_out = channels_in;
    int_spin_setup(mcd->outchannels,8,1,8);

    for (i=0; i<8; i++)
	 mcd->outnames[i] = GTK_WIDGET(attach_label(channel_name(i,8),
						    mcd->grid,1,1+i));
    for (i=0; i<channels_in; i++) {
	 attach_label(channel_name(i,channels_in),mcd->grid,2+i,0);
	 for (j=0; j<8; j++) {
	      w = gtk_check_button_new();
	      gtk_check_button_set_active(GTK_CHECK_BUTTON(w),i == j);
	      /* TRANSLATORS: Two channels, like 'Left to Right' */
	      c = g_strdup_printf(_("%s to %s"),channel_name(i,channels_in),
				  channel_name(j,8));
	      gtk_accessible_update_property
		   (GTK_ACCESSIBLE(w),GTK_ACCESSIBLE_PROPERTY_LABEL,c,-1);
	      g_free(c);
	      mcd->channel_map[i*8+j] = GTK_CHECK_BUTTON(w);
	      gtk_grid_attach(GTK_GRID(mcd->grid),w,1+j,2+i,1,1);
	 }
    }

    g_signal_connect(mcd->outchannels,"value-changed",
		     G_CALLBACK(numchannels_changed),mcd);
    gtk_spin_button_set_value(mcd->outchannels,mcd->channels_out);
}

static void map_channels_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),map_channels_dialog_get_type());
     G_OBJECT_CLASS(map_channels_dialog_parent_class)->dispose(object);
}

static void map_channels_dialog_class_init(MapChannelsDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     EFFECT_DIALOG_CLASS(klass)->apply = map_channels_dialog_apply;
     EFFECT_DIALOG_CLASS(klass)->setup = map_channels_setup;
     EFFECT_DIALOG_CLASS(klass)->target_changed =
	  map_channels_dialog_target_changed;
     G_OBJECT_CLASS(klass)->dispose = map_channels_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/mapchannelsdialog.ui");
     gtk_widget_class_bind_template_child(wc,MapChannelsDialog,main_group);
     gtk_widget_class_bind_template_child(wc,MapChannelsDialog,outchannels_row);
     gtk_widget_class_bind_template_child(wc,MapChannelsDialog,outchannels);
     gtk_widget_class_bind_template_child(wc,MapChannelsDialog,map_group);
     gtk_widget_class_bind_template_child(wc,MapChannelsDialog,grid);
}

static void map_channels_dialog_init(MapChannelsDialog *obj)
{
     gtk_widget_init_template(GTK_WIDGET(obj));
}
