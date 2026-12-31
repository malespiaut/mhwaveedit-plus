/*
 * Copyright (C) 2002 2003 2004 2005 2010, Magnus Hjorth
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

#include "samplesizedialog.h"
#include "main.h"
#include "effectbrowser.h"
#include "gettext.h"
#include "um.h"
#include "formatselector.h"

G_DEFINE_TYPE(SamplesizeDialog,samplesize_dialog,effect_dialog_get_type())

struct params {
     Dataformat format;
     gboolean gurumode;
};

static Chunk *samplesize_apply_proc(Chunk *chunk, StatusBar *bar,
				    gpointer user_data)
{
     struct params *p = user_data;
     if (p->gurumode) 
	  return chunk_clone_df(chunk,&(p->format));
     else
	  return chunk_convert_sampletype(chunk,&(p->format));
}


static gboolean samplesize_apply(EffectDialog *ed)
{
     struct params *p;
     SamplesizeDialog *ssd = SAMPLESIZE_DIALOG(ed);
     Document *d = EFFECT_BROWSER(ed->eb)->dl->selected;
     Dataformat df = d->chunk->format;
     format_set_type(&df,adw_combo_row_get_selected(ssd->type),
		     adw_combo_row_get_selected(ssd->packing));
     df.sign = adw_combo_row_get_selected(ssd->sign);
     df.bigendian = adw_combo_row_get_selected(ssd->endian);
     df.samplebytes = df.samplesize * df.channels;
     if (dataformat_samples_equal(&df,&(d->chunk->format))) {
	  tell_user(ed,_("File already has the selected sample format"));
	  return TRUE;
     }
     p = g_new(struct params,1);
     p->format = df;
     p->gurumode = adw_switch_row_get_active(ssd->gurumode);
     effect_dialog_run(ed,samplesize_apply_proc,FALSE,p);
     return FALSE;
}

static void samplesize_setup(EffectDialog *ed)
{
     SamplesizeDialog *ssd = SAMPLESIZE_DIALOG(ed);
     Dataformat *f = &(EFFECT_BROWSER(ed->eb)->dl->format);
     adw_combo_row_set_selected(ssd->type,format_type_index(f));
     if (f->type == DATAFORMAT_PCM) {
	  adw_combo_row_set_selected(ssd->packing,
				     (f->samplesize == 4) ? f->packing : 0);
	  adw_combo_row_set_selected(ssd->sign,f->sign?1:0);
     }
     adw_combo_row_set_selected(ssd->endian,f->bigendian?1:0);
}

static void type_changed(SamplesizeDialog *ssd)
{
     guint i = adw_combo_row_get_selected(ssd->type);
     gtk_widget_set_sensitive(GTK_WIDGET(ssd->sign),(i<4));
     gtk_widget_set_sensitive(GTK_WIDGET(ssd->packing),(i==2));
     if (i < 4)
	  adw_combo_row_set_selected(ssd->sign,(i==0)?0:1);
     else
	  adw_combo_row_set_selected(ssd->endian,
				     dataformat_sample_t.bigendian?1:0);
}

static void samplesize_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),samplesize_dialog_get_type());
     G_OBJECT_CLASS(samplesize_dialog_parent_class)->dispose(object);
}

static void samplesize_dialog_class_init(SamplesizeDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     EFFECT_DIALOG_CLASS(klass)->apply = samplesize_apply;
     EFFECT_DIALOG_CLASS(klass)->setup = samplesize_setup;
     G_OBJECT_CLASS(klass)->dispose = samplesize_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/samplesizedialog.ui");
     gtk_widget_class_bind_template_child(wc,SamplesizeDialog,type);
     gtk_widget_class_bind_template_child(wc,SamplesizeDialog,sign);
     gtk_widget_class_bind_template_child(wc,SamplesizeDialog,endian);
     gtk_widget_class_bind_template_child(wc,SamplesizeDialog,packing);
     gtk_widget_class_bind_template_child(wc,SamplesizeDialog,gurumode);
     gtk_widget_class_bind_template_callback(wc,type_changed);
}

static void samplesize_dialog_init(SamplesizeDialog *ssd)
{
     gtk_widget_init_template(GTK_WIDGET(ssd));
     type_changed(ssd);
}
