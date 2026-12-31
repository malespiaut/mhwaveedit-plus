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
     Document *d = EFFECT_BROWSER(ed->eb)->dl->selected;
     Dataformat df = d->chunk->format;
     format_selector_get(SAMPLESIZE_DIALOG(ed)->fs,&df);
     /* The selector has no channels or sample rate here and sets its defaults */
     df.channels = d->chunk->format.channels;
     df.samplerate = d->chunk->format.samplerate;
     df.samplebytes = df.samplesize * df.channels;
     if (dataformat_samples_equal(&df,&(d->chunk->format))) {
	  tell_user(ed,_("File already has the selected sample format"));
	  return TRUE;
     }
     p = g_new(struct params,1);
     p->format = df;
     p->gurumode = SAMPLESIZE_DIALOG(ed)->gurumode;
     effect_dialog_run(ed,samplesize_apply_proc,FALSE,p);
     return FALSE;
}

static void samplesize_setup(EffectDialog *ed)
{
     Dataformat *f = &(EFFECT_BROWSER(ed->eb)->dl->format);
     format_selector_set(SAMPLESIZE_DIALOG(ed)->fs, f);
}

static void samplesize_dialog_class_init(SamplesizeDialogClass *klass)
{
     EFFECT_DIALOG_CLASS(klass)->apply = samplesize_apply;
     EFFECT_DIALOG_CLASS(klass)->setup = samplesize_setup;
}

static void gurumode_toggle(GtkCheckButton *togglebutton, gpointer user_data)
{
     SamplesizeDialog *ssd = SAMPLESIZE_DIALOG(user_data);
     ssd->gurumode = gtk_check_button_get_active(togglebutton);
}

static void samplesize_dialog_init(SamplesizeDialog *ssd)
{
     GtkWidget *b,*c;
     GtkBox *ia = GTK_BOX(EFFECT_DIALOG(ssd)->input_area);

     ssd->gurumode = FALSE;

     ssd->fs = FORMAT_SELECTOR(format_selector_new(FALSE));

     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
     gtk_box_append(ia,b);
     c = gtk_label_new ( _("(This changes the sample type of "
			 "the entire file, not just the selection)") );
     gtk_label_set_justify(GTK_LABEL(c),GTK_JUSTIFY_LEFT);
     gtk_label_set_xalign(GTK_LABEL(c),0);
     gtk_label_set_wrap(GTK_LABEL(c),TRUE);
     gtk_box_append(GTK_BOX(b),c);

     c = GTK_WIDGET(ssd->fs);
     gtk_box_append(GTK_BOX(b),c);

     c=gtk_check_button_new_with_label(_("Don't actually change the data "
				       "(for repairing bad files etc)"));
     g_signal_connect(c,"toggled",G_CALLBACK(gurumode_toggle),ssd);
     gtk_box_append(GTK_BOX(b),c);
}
