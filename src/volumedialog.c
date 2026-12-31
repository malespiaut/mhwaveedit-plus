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
#include "worker.h"
#include "gettext.h"

G_DEFINE_TYPE(VolumeDialog,volume_dialog,effect_dialog_get_type())

struct params {
     sample_t start,end;
};

static Chunk *volume_dialog_apply_proc(Chunk *chunk, StatusBar *bar, 
				       gpointer user_data)
{
     struct params *p = user_data;
     return chunk_volume_ramp(chunk,p->start,p->end,dither_editing,bar);
}

static gboolean volume_dialog_apply(EffectDialog *ed)
{
     sample_t sv,ev;
     struct params *p;
     VolumeDialog *v = VOLUME_DIALOG(ed);
     if (spin_check(v->start_percent,NULL) || spin_check(v->end_percent,NULL))
	  return TRUE;
     sv = spin_get_float(v->start_percent) / 100.0;
     ev = spin_get_float(v->end_percent) / 100.0;
     if (sv == ev && sv == 1.0) return FALSE;
     p = g_new(struct params,1);
     p->start = sv;
     p->end = ev;
     effect_dialog_run(ed,volume_dialog_apply_proc,TRUE,p);
     return FALSE;
}

/* Used by the search that is running */
static sample_t peak;
static gboolean stopped;

static gboolean findtop_proc(void *sample, gint sample_size, Chunk *chunk)
{
     sample_t d;
     d = fabs(* ((sample_t *)sample));
     if (d>peak) peak = d;
     return (d>=1.0);
}

/* Leaves the document as it is */
static Chunk *findtop_run(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     stopped = chunk_parse(chunk,findtop_proc,FALSE,TRUE,dither_editing,bar,
			   _("Calculating peak volume..."),0,FALSE);
     return NULL;
}

static void findtop_done(gboolean failed, gpointer user_data)
{
     VolumeDialog *v = VOLUME_DIALOG(user_data);
     GtkRoot *eb = gtk_widget_get_root(GTK_WIDGET(v));
     Dataformat *format;
     gfloat f;
     /* The window may have been closed */
     if (eb != NULL) gtk_window_present(GTK_WINDOW(eb));
     /* Read error or Esc */
     if (eb != NULL && (!stopped || peak >= 1.0)) {
	  format = &(EFFECT_BROWSER(eb)->dl->format);
	  f = 100.0 * maximum_float_value(format) / peak;
	  /* Silence, or so quiet floating point data that the value is 
	   * infinite */
	  if (f < 100.0 || peak <= silent_float_value(format) || isinf(f)) 
	       f = 100.0;
	  gtk_spin_button_set_value(v->start_percent,float_to_decimal(f));
	  gtk_spin_button_set_value(v->end_percent,float_to_decimal(f));
     }
     g_object_unref(v);
}

static void findtop(VolumeDialog *v)
{
     Document *d = EFFECT_BROWSER(EFFECT_DIALOG(v)->eb)->dl->selected;
     if (d == NULL || worker_busy()) return;
     peak = 0.0;
     document_run(d,findtop_run,TRUE,findtop_done,g_object_ref(v));
}

static void volume_dialog_init(VolumeDialog *v)
{
     GtkWidget *a,*b,*c;

     a = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
     gtk_box_append(GTK_BOX(EFFECT_DIALOG(v)->input_area),a);
     b = gtk_grid_new();
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_label_new (_("Start:"));
     gtk_label_set_justify(GTK_LABEL(c),GTK_JUSTIFY_RIGHT);
     gtk_grid_attach(GTK_GRID(b),c,0,0,1,1);
     c = gtk_label_new (_("End:"));
     gtk_label_set_justify(GTK_LABEL(c),GTK_JUSTIFY_RIGHT);
     gtk_grid_attach(GTK_GRID(b),c,0,1,1,1);
     c = float_spin_new(100.0,1.0);
     v->start_percent = GTK_SPIN_BUTTON(c);
     set_margins(c,3,0);
     gtk_grid_attach(GTK_GRID(b),c,1,0,1,1);
     c = float_spin_new(100.0,1.0);
     v->end_percent = GTK_SPIN_BUTTON(c);
     set_margins(c,3,0);
     gtk_grid_attach(GTK_GRID(b),c,1,1,1,1);
     c = gtk_label_new("%");
     gtk_grid_attach(GTK_GRID(b),c,2,0,1,1);
     c = gtk_label_new("%");
     gtk_grid_attach(GTK_GRID(b),c,2,1,1,1);
     c = gtk_button_new_with_label(_("Find top volume"));
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(findtop),v);
     gtk_widget_set_valign(c,GTK_ALIGN_END);
     gtk_box_append(GTK_BOX(a),c);
}

static void volume_dialog_class_init(VolumeDialogClass *klass)
{
     EFFECT_DIALOG_CLASS(klass)->apply = volume_dialog_apply;
}
