/*
 * Copyright (C) 2002 2003 2004 2005, Magnus Hjorth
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

#include "mainwindow.h"
#include "combinechannelsdialog.h"
#include "effectbrowser.h"
#include "main.h"

G_DEFINE_TYPE(CombineChannelsDialog,combine_channels_dialog,
	      effect_dialog_get_type())

/* Used by the operation that is running. The worker thread only reads the matrix. */
static sample_t *combination_matrix;
static sample_t *samples = NULL;

static gboolean combine_channels_dialog_apply_proc(void *in, guint sample_size,
						   chunk_writeout_func out_func,
						   WriteoutID id, 
						   Dataformat *format)
{
     sample_t *s = (sample_t *)in, d;
     guint i,j,chn=format->channels;
     if (!samples)
	  samples = g_malloc(sample_size);
     for (i=0; i<chn; i++) {
	  d = 0.0;
	  for (j=0; j<chn; j++)
	       d += s[j] * combination_matrix[i*chn+j];
	  samples[i] = d;
     }
     return out_func(id,samples,sample_size);
}

static void combine_channels_dialog_done(gboolean failed, gpointer eb)
{
     g_free(samples);
     samples = NULL;
     g_free(combination_matrix);
     effect_browser_applied(failed,eb);
}

static gboolean combine_channels_dialog_apply(EffectDialog *ed)
{
     guint i;
     Document *d = EFFECT_BROWSER(ed->eb)->dl->selected;
     CombineChannelsDialog *ccd = COMBINE_CHANNELS_DIALOG(ed);
     g_assert(ccd->channels == d->chunk->format.channels);
     for (i=0; i<ccd->channels*ccd->channels; i++)
	  if (spin_check(ccd->combination_matrix[i],NULL)) return TRUE;
     combination_matrix =g_malloc(ccd->channels*ccd->channels*sizeof(sample_t));
     for (i=0; i<ccd->channels*ccd->channels; i++)
	  combination_matrix[i] = 
	       spin_get_float(ccd->combination_matrix[i]) / 100.0;
     document_apply(d,combine_channels_dialog_apply_proc,NULL,
		    CHUNK_FILTER_FULL,TRUE,NULL,combine_channels_dialog_done,
		    g_object_ref(ed->eb));
     return FALSE;
}

static void combine_channels_dialog_target_changed(EffectDialog *ed) 
{
     CombineChannelsDialog *ccd = COMBINE_CHANNELS_DIALOG(ed);
     if (ccd->channels != EFFECT_BROWSER(ed->eb)->dl->format.channels)
	  effect_browser_invalidate_effect(EFFECT_BROWSER(ed->eb),"combine",
					   'B');
}

static void combine_channels_setup(EffectDialog *ed)
{
    int i,j;
    GtkWidget *a,*b,*c;
    guint channels = EFFECT_BROWSER(ed->eb)->dl->format.channels;
    CombineChannelsDialog *ccd = COMBINE_CHANNELS_DIALOG(ed);
    ccd->channels = channels;
    ccd->combination_matrix = g_new(GtkSpinButton *,channels*channels);
    for (i=0; i<channels*channels; i++)
        ccd->combination_matrix[i] = 
        GTK_SPIN_BUTTON(float_spin_new((i%(channels+1)==0) ? 100.0 : 0.0,1.0));
    for (i=0; i<ccd->channels; i++) {
        a=gtk_frame_new(channel_name(i,channels));
	set_margins(a,3,3);
        gtk_box_append(GTK_BOX(ed->input_area),a);
        b = gtk_grid_new();
        gtk_frame_set_child(GTK_FRAME(a),b);
        for (j=0; j<channels; j++) {
            c=gtk_label_new(channel_name(j,channels));
            set_margins(c,3,3);
            gtk_grid_attach(GTK_GRID(b),c,0,j,1,1);
            c = GTK_WIDGET(ccd->combination_matrix[i*channels+j]);
            set_margins(c,3,3);
            gtk_grid_attach(GTK_GRID(b),c,1,j,1,1);
            c = gtk_label_new("%");
            set_margins(c,0,3);
            gtk_grid_attach(GTK_GRID(b),c,2,j,1,1);
        }
    }
}

static void combine_channels_dispose(GObject *obj)
{
    CombineChannelsDialog *ccd = COMBINE_CHANNELS_DIALOG(obj);
    g_free(ccd->combination_matrix);
    ccd->combination_matrix = NULL;
    G_OBJECT_CLASS(combine_channels_dialog_parent_class)->dispose(obj);
}

static void combine_channels_dialog_class_init(CombineChannelsDialogClass *klass)
{
    EFFECT_DIALOG_CLASS(klass)->apply = combine_channels_dialog_apply;
    EFFECT_DIALOG_CLASS(klass)->setup = combine_channels_setup;
    EFFECT_DIALOG_CLASS(klass)->target_changed =
	combine_channels_dialog_target_changed;
    G_OBJECT_CLASS(klass)->dispose = combine_channels_dispose;
}

static void combine_channels_dialog_init(CombineChannelsDialog *obj)
{
}
