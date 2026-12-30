/*
 * Copyright (C) 2002 2003 2004, Magnus Hjorth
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
#include <gtk/gtk.h>
#include "mainwindow.h"
#include "effectdialog.h"
#include "effectbrowser.h"
#include "volumedialog.h"
#include "float_box.h"
#include "gettext.h"

G_DEFINE_TYPE(VolumeDialog,volume_dialog,effect_dialog_get_type())


static Chunk *volume_dialog_apply_proc(Chunk *chunk, StatusBar *bar, 
				       gpointer user_data)
{
     VolumeDialog *v = VOLUME_DIALOG(user_data);
     return chunk_volume_ramp(chunk,v->start_percent->val / 100.0,
			      v->end_percent->val / 100.0,dither_editing,bar);
}

static gboolean volume_dialog_apply(EffectDialog *ed)
{
     sample_t sv,ev;
     VolumeDialog *v = VOLUME_DIALOG(ed);
     if (floatbox_check(v->start_percent) || floatbox_check(v->end_percent))
	  return TRUE;
     sv = v->start_percent->val / 100.0;
     ev = v->end_percent->val / 100.0;
     if (sv == ev && sv == 1.0) return FALSE;
     return document_apply_cb(EFFECT_BROWSER(ed->eb)->dl->selected,
			      volume_dialog_apply_proc,TRUE,v);
}

static sample_t peak;

static gboolean findtop_proc(void *sample, gint sample_size, Chunk *chunk)
{
     sample_t d;
     d = fabs(* ((sample_t *)sample));
     if (d>peak) peak = d;
     return (d>=1.0);
}

static void findtop(VolumeDialog *v)
{
     gfloat f;
     gboolean stopped;
     Document *d = EFFECT_BROWSER(EFFECT_DIALOG(v)->eb)->dl->selected;
     peak = 0.0;
     if (d == NULL) return;
     stopped = document_parse(d,findtop_proc,FALSE,TRUE,
			      _("Calculating peak volume..."));
     gtk_window_present(GTK_WINDOW(EFFECT_DIALOG(v)->eb));
     /* Read error or Esc */
     if (stopped && peak < 1.0) return;
     f = 100.0 * maximum_float_value(&(d->chunk->format)) / peak;
     /* Silence, or so quiet floating point data that the value is infinite */
     if (f < 100.0 || peak <= silent_float_value(&(d->chunk->format)) ||
	 isinf(f)) f = 100.0;
     floatbox_set(v->start_percent,f);
     floatbox_set(v->end_percent,f);
}

static void volume_dialog_init(VolumeDialog *v)
{
     GtkWidget *a,*b,*c;

     a = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
     gtk_widget_show(a);
     gtk_box_pack_start(GTK_BOX(EFFECT_DIALOG(v)->input_area),a,FALSE,FALSE,0);
     b = gtk_grid_new();
     gtk_widget_show(b);
     gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);
     c = gtk_label_new (_("Start:"));
     gtk_widget_show(c);     
     gtk_label_set_justify(GTK_LABEL(c),GTK_JUSTIFY_RIGHT);
     gtk_grid_attach(GTK_GRID(b),c,0,0,1,1);
     c = gtk_label_new (_("End:"));
     gtk_widget_show(c);
     gtk_label_set_justify(GTK_LABEL(c),GTK_JUSTIFY_RIGHT);
     gtk_grid_attach(GTK_GRID(b),c,0,1,1,1);
     c = floatbox_new(100.0);
     v->start_percent = FLOATBOX(c);
     set_margins(c,3,0);
     gtk_grid_attach(GTK_GRID(b),c,1,0,1,1);
     gtk_widget_show(c);
     c = floatbox_new(100.0);
     v->end_percent = FLOATBOX(c);
     set_margins(c,3,0);
     gtk_grid_attach(GTK_GRID(b),c,1,1,1,1);
     gtk_widget_show(c);
     c = gtk_label_new("%");
     gtk_widget_show(c);
     gtk_grid_attach(GTK_GRID(b),c,2,0,1,1);
     c = gtk_label_new("%");
     gtk_widget_show(c);
     gtk_grid_attach(GTK_GRID(b),c,2,1,1,1);
     c = gtk_button_new_with_label(_("Find top volume"));
     gtk_widget_show(c);
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(findtop),v);
     gtk_widget_set_valign(c,GTK_ALIGN_END);
     gtk_box_pack_start(GTK_BOX(a),c,FALSE,FALSE,0);
}

static void volume_dialog_class_init(VolumeDialogClass *klass)
{
     EFFECT_DIALOG_CLASS(klass)->apply = volume_dialog_apply;
}
