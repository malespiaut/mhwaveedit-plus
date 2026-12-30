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
#include "main.h"

G_DEFINE_TYPE(MapChannelsDialog,map_channels_dialog,effect_dialog_get_type())

static gboolean *map_matrix = NULL;

static const gchar *too_many_channels = 
     N_("Map channels only supports files with up to 8 channels.");

static Chunk *map_channels_dialog_apply_proc(Chunk *chunk, StatusBar *bar,
					     gpointer user_data)
{
     MapChannelsDialog *mcd = MAP_CHANNELS_DIALOG(user_data);
     g_assert(mcd->channels_in == chunk->format.channels);
     return chunk_remap_channels(chunk,mcd->channels_out,map_matrix,
				 dither_editing,bar);
}

static gboolean map_channels_dialog_apply(EffectDialog *ed)
{
     guint i,j;
     gboolean b;

     Document *d = EFFECT_BROWSER(ed->eb)->dl->selected;
     MapChannelsDialog *mcd = MAP_CHANNELS_DIALOG(ed);

     g_assert(mcd->channels_in == d->chunk->format.channels);

     if (mcd->channels_in > 8) {
	  user_error(_(too_many_channels));
	  return TRUE;
     }

     if (intbox_check_limit(mcd->outchannels,1,8,_("output channels")))
	  return TRUE;

     map_matrix = g_malloc(mcd->channels_in*mcd->channels_out*
				   sizeof(gboolean));
     for (i=0; i<mcd->channels_in; i++)
	  for (j=0; j<mcd->channels_out; j++)
	       map_matrix[i*mcd->channels_out + j] = 
		    gtk_toggle_button_get_active(mcd->channel_map[i*8+j]);
     
     b = document_apply_cb(d,map_channels_dialog_apply_proc,FALSE,mcd);

     g_free(map_matrix);
     map_matrix = NULL;

     return b;
}

static void map_channels_dialog_target_changed(EffectDialog *ed) 
{
     MapChannelsDialog *ccd = MAP_CHANNELS_DIALOG(ed);
     if (ccd->channels_in != EFFECT_BROWSER(ed->eb)->dl->format.channels)
	  effect_browser_invalidate_effect(EFFECT_BROWSER(ed->eb),
					   "mapchannels",'B');
}

static void numchannels_changed(Intbox *box, long int val, gpointer user_data)
{
     MapChannelsDialog *mcd = MAP_CHANNELS_DIALOG(user_data);
     int i,j;

     mcd->channels_out = val;

     for (i=0; i<8; i++) {

	  if (i < val)
	       gtk_widget_show(mcd->outnames[i]);
	  else
	       gtk_widget_hide(mcd->outnames[i]);

	  for (j=0; j<mcd->channels_in; j++) {
	       if (i < val)
		    gtk_widget_show(GTK_WIDGET(mcd->channel_map[j*8+i]));
	       else
		    gtk_widget_hide(GTK_WIDGET(mcd->channel_map[j*8+i]));
	  }
     }      
}

static void map_channels_setup(EffectDialog *ed)
{
    int i,j;
    GtkWidget *z,*a,*b,*c,*d;
    GtkLabel *l;
    guint channels_in = EFFECT_BROWSER(ed->eb)->dl->format.channels;
    MapChannelsDialog *mcd = MAP_CHANNELS_DIALOG(ed);

    mcd->channels_in = channels_in;
    if (channels_in > 8) {
	 a = gtk_label_new(_(too_many_channels));
	 gtk_widget_show(a);
	 gtk_box_pack_start(GTK_BOX(ed->input_area),a,FALSE,FALSE,0);
	 gtk_widget_show(a);
	 return;
    }

    mcd->channels_out = channels_in;
    mcd->outchannels = INTBOX(intbox_new(8));

    z = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
    gtk_widget_show(z);
    gtk_box_pack_start(GTK_BOX(ed->input_area),z,FALSE,FALSE,0);
    
    a = gtk_label_new(_("This effect applies to the whole file, "
			"not just the selection"));
    gtk_widget_show(a);
    gtk_container_add(GTK_CONTAINER(z),a);

    a = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
    gtk_widget_show(a);
    gtk_container_add(GTK_CONTAINER(z),a);

    b = gtk_label_new(_("Output channels: "));
    gtk_widget_show(b);
    gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);
    b = intbox_create_scale(mcd->outchannels,1,8);
    gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);
    b = GTK_WIDGET(mcd->outchannels);
    gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);

    a = gtk_frame_new(_("Map"));
    gtk_widget_show(a);
    gtk_container_add(GTK_CONTAINER(z),a);


    b = gtk_grid_new();
    gtk_widget_show(b);
    gtk_container_add(GTK_CONTAINER(a),b);
    attach_label("x",b,1,1);
    c = gtk_label_new(_("Source"));
    gtk_widget_show(c);
    set_margins(c,4,0);
    gtk_grid_attach(GTK_GRID(b),c,0,2,1,channels_in);
    attach_label(_("Destination"),b,0,2);
    /*
    c = gtk_label_new(_("Destination"));
    gtk_widget_show(c);
    gtk_label_set_xalign(GTK_LABEL(c),0);
    set_margins(c,10,0);
    gtk_grid_attach(GTK_GRID(b),c,2,0,1,1);
    */
    
    c = gtk_grid_new();
    gtk_widget_show(c);
    /* To stay beside the names of the source channels */
    gtk_grid_set_row_homogeneous(GTK_GRID(c),TRUE);
    gtk_grid_attach(GTK_GRID(b),c,2,1,1,1+channels_in);
    
    for (i=0; i<8; i++) {
	 l = attach_label(channel_name(i,8),c,0,i);
	 mcd->outnames[i] = GTK_WIDGET(l);
    }
    for (i=0; i<channels_in; i++) {
	 attach_label(channel_name(i,channels_in),b,2+i,1);
	 for (j=0; j<8; j++) {
	      d = gtk_check_button_new();
	      gtk_widget_show(d);
	      if (i == j)
		   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d),TRUE);
	      mcd->channel_map[i*8+j] = GTK_TOGGLE_BUTTON(d);
	      gtk_grid_attach(GTK_GRID(c),d,j,1+i,1,1);
	 }
    }

    gtk_grid_set_column_spacing(GTK_GRID(c),4);


    g_signal_connect(mcd->outchannels,"numchanged",
		     G_CALLBACK(numchannels_changed),mcd);
    intbox_set(mcd->outchannels,mcd->channels_out);
    
}

static void map_channels_dialog_class_init(MapChannelsDialogClass *klass)
{
    EFFECT_DIALOG_CLASS(klass)->apply = map_channels_dialog_apply;
    EFFECT_DIALOG_CLASS(klass)->setup = map_channels_setup;
    EFFECT_DIALOG_CLASS(klass)->target_changed =
	map_channels_dialog_target_changed;
}

static void map_channels_dialog_init(MapChannelsDialog *obj)
{
}
