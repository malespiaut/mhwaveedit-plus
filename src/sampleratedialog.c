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
#include "sampleratedialog.h"
#include "chunk.h"
#include "soxdialog.h"
#include "pipedialog.h"
#include "um.h"
#include "inifile.h"
#include "effectbrowser.h"
#include "rateconv.h"
#include "gettext.h"

G_DEFINE_TYPE(SamplerateDialog,samplerate_dialog,effect_dialog_get_type())

static void set_method(Combo *cbo, gpointer user_data)
{
     SamplerateDialog *s = SAMPLERATE_DIALOG(user_data);
     s->method = combo_selected_index(cbo);
}

struct params {
     gint32 rate;
     const gchar *method;
};

static Chunk *apply_proc(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     struct params *p = user_data;
     return chunk_convert_samplerate(chunk,p->rate,p->method,dither_editing,
				     bar);
}

static gboolean apply(EffectDialog *ed)
{
     struct params *p;
     SamplerateDialog *s = SAMPLERATE_DIALOG(ed);
     if (spin_check(s->rate,_("sample rate"))) return TRUE;

     inifile_set_guint32("srate_method",s->method);
     p = g_new(struct params,1);
     p->rate = gtk_spin_button_get_value(s->rate);
     p->method = rateconv_driver_id(FALSE,s->method);
     effect_dialog_run(ed,apply_proc,FALSE,p);
     return FALSE;
}

static void samplerate_dialog_setup(EffectDialog *ed)
{
     gtk_spin_button_set_value(SAMPLERATE_DIALOG(ed)->rate,
		EFFECT_BROWSER(ed->eb)->dl->format.samplerate);
}

static void samplerate_dialog_class_init(SamplerateDialogClass *klass)
{
     EFFECT_DIALOG_CLASS(klass)->apply = apply;
     EFFECT_DIALOG_CLASS(klass)->setup = samplerate_dialog_setup;
}

static void samplerate_dialog_init(SamplerateDialog *v)
{
     EffectDialog *ed = EFFECT_DIALOG(v);
     GtkWidget *a,*b,*c;
     GList *l = NULL;
     int i,j;

     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
     gtk_box_append(GTK_BOX(ed->input_area),a);
     b = gtk_label_new ( _("(This changes the sample rate of \n"
			 "the entire file, not just the selection)") );
     gtk_box_append(GTK_BOX(a),b);
     b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_label_new ( _("New samplerate: ") );
     gtk_box_append(GTK_BOX(b),c);
     c = int_spin_new(1,1,G_MAXINT);
     v->rate = GTK_SPIN_BUTTON(c);
     gtk_box_append(GTK_BOX(b),c);
     b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_label_new(_("Method: "));
     gtk_box_append(GTK_BOX(b),c);

     c = combo_new();
     gtk_box_append(GTK_BOX(b),c);
     i = rateconv_driver_count(FALSE);
     for (j=0; j<i; j++)
	  l = g_list_append(l,(gpointer)rateconv_driver_name(FALSE,j));
     v->method = inifile_get_guint32("srate_method",0);
     if (v->method >= g_list_length(l)) v->method = 0;
     combo_set_items(COMBO(c),l,v->method);
     g_list_free(l);
     
     g_signal_connect(c,"selection_changed",G_CALLBACK(set_method),v);

}
