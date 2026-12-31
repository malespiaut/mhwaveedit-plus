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
     guint method = adw_combo_row_get_selected(s->method);
     if (spin_check(s->rate,_("sample rate"))) return TRUE;

     inifile_set_guint32("srate_method",method);
     p = g_new(struct params,1);
     p->rate = gtk_spin_button_get_value(s->rate);
     p->method = rateconv_driver_id(FALSE,method);
     effect_dialog_run(ed,apply_proc,FALSE,p);
     return FALSE;
}

static void samplerate_dialog_setup(EffectDialog *ed)
{
     gtk_spin_button_set_value(SAMPLERATE_DIALOG(ed)->rate,
		EFFECT_BROWSER(ed->eb)->dl->format.samplerate);
}

static void samplerate_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),samplerate_dialog_get_type());
     G_OBJECT_CLASS(samplerate_dialog_parent_class)->dispose(object);
}

static void samplerate_dialog_class_init(SamplerateDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     EFFECT_DIALOG_CLASS(klass)->apply = apply;
     EFFECT_DIALOG_CLASS(klass)->setup = samplerate_dialog_setup;
     G_OBJECT_CLASS(klass)->dispose = samplerate_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/sampleratedialog.ui");
     gtk_widget_class_bind_template_child(wc,SamplerateDialog,rate);
     gtk_widget_class_bind_template_child(wc,SamplerateDialog,method);
}

static void samplerate_dialog_init(SamplerateDialog *v)
{
     GtkStringList *l = gtk_string_list_new(NULL);
     guint32 method = inifile_get_guint32("srate_method",0);
     int i,n = rateconv_driver_count(FALSE);

     gtk_widget_init_template(GTK_WIDGET(v));
     int_spin_setup(v->rate,1,1,G_MAXINT);
     for (i=0; i<n; i++)
	  gtk_string_list_append(l,rateconv_driver_name(FALSE,i));
     adw_combo_row_set_model(v->method,G_LIST_MODEL(l));
     g_object_unref(l);
     adw_combo_row_set_selected(v->method,method < n ? method : 0);
}
