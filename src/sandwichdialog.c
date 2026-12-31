/*
 * Copyright (C) 2009, Magnus Hjorth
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

#include "sandwichdialog.h"
#include "gettext.h"
#include "effectbrowser.h"
#include "um.h"
#include "worker.h"

G_DEFINE_TYPE(SandwichDialog,sandwich_dialog,effect_dialog_get_type())

struct sandwich {
     EffectBrowser *eb;
     Document *d;
     Chunk *c1,*c2;
     off_t c1ap,c2ap,apo;
};

static Chunk *sandwich_proc(StatusBar *bar, gpointer user_data)
{
     struct sandwich *s = user_data;
     Chunk *c1 = s->c1, *c2 = s->c2, *t = NULL, *r;
     off_t c2ap = s->c2ap;
     Dataformat fmt;

     if (!dataformat_samples_equal(&(c1->format),&(c2->format)) || 
	 c1->format.samplerate != c2->format.samplerate) {
	  memcpy(&fmt,&(c1->format),sizeof(Dataformat));
	  fmt.channels = c2->format.channels;
	  t = chunk_convert(c2, &fmt, dither_editing, bar);
	  if (t == NULL) return NULL;

	  if (t->format.samplerate != c2->format.samplerate) {
	       if (c2ap >= c2->length-1) c2ap = t->length-1;
	       else c2ap = (c2ap*t->format.samplerate)/(c2->format.samplerate);
	  }

	  c2 = t;
     }

     g_assert(dataformat_samples_equal(&(c1->format),&(c2->format)) &&
	      c1->format.samplerate == c2->format.samplerate);
     
     r = chunk_sandwich(c1,c2,s->c1ap,c2ap,&(s->apo),dither_editing,bar);
     if (t != NULL) object_sink(t);
     return r;
}

static void sandwich_done(Chunk *result, gpointer user_data)
{
     struct sandwich *s = user_data;
     document_update(s->d,result,0,s->apo-s->c1ap);
     effect_browser_applied(result == NULL,s->eb);
     g_object_unref(s->d);
     g_object_unref(s->c1);
     g_object_unref(s->c2);
     g_free(s);
}

static gboolean sandwich_dialog_apply(EffectDialog *ed)
{
     SandwichDialog *sd = SANDWICH_DIALOG(ed);
     Document *d1, *d2;
     Chunk *c1, *c2;
     off_t c1ap, c2ap;
     struct sandwich *s;
     const gchar *c;

     d1 = EFFECT_BROWSER(ed->eb)->dl->selected;
     d2 = sd->docsel->selected;

     c1 = d1->chunk;
     c2 = d2->chunk;

     if (gtk_check_button_get_active(sd->align_begin)) {
	  c1ap = c2ap = 0;
     } else if (gtk_check_button_get_active(sd->align_end)) {
	  c1ap = c1->length-1;
	  c2ap = c2->length-1;
     } else if (gtk_check_button_get_active(sd->align_marker)) {
	  c = gtk_editable_get_text(GTK_EDITABLE(sd->marker_entry));
	  c1ap = document_get_mark(d1,c);
	  c2ap = document_get_mark(d2,c);
	  if (c1ap == DOCUMENT_BAD_MARK || c2ap == DOCUMENT_BAD_MARK) {
	       tell_user(ed,"Mark does not exist in both documents.");
	       return TRUE;
	  }
     } else {
	  c1ap = c2ap = 0; /* Silence compiler */
	  g_assert_not_reached();
     }

     s = g_new(struct sandwich,1);
     *s = (struct sandwich){ g_object_ref(ed->eb), g_object_ref(d1),
			     g_object_ref(c1), g_object_ref(c2), c1ap, c2ap };
     worker_run(d1->bar,sandwich_proc,sandwich_done,s);
     return FALSE;
}

static void sandwich_dialog_class_init(SandwichDialogClass *klass)
{     
     EFFECT_DIALOG_CLASS(klass)->apply = sandwich_dialog_apply;
}

static void marker_entry_changed(GtkEditable *editable, gpointer user_data)
{
     SandwichDialog *obj = SANDWICH_DIALOG(user_data);
     gtk_check_button_set_active(obj->align_marker,TRUE);
}

static void sandwich_dialog_init(SandwichDialog *obj)
{
     GtkWidget *a,*b,*c,*d;

     a = document_list_new(NULL);
     obj->docsel = DOCUMENT_LIST(a);
     a = gtk_check_button_new_with_label(_("Align beginning of files"));
     obj->align_begin = GTK_CHECK_BUTTON(a);
     a = gtk_check_button_new_with_label(_("Align end of files"));
     obj->align_end = GTK_CHECK_BUTTON(a);
     a = gtk_check_button_new_with_label(_("Align at marker: "));
     obj->align_marker = GTK_CHECK_BUTTON(a);
     gtk_check_button_set_group(obj->align_end,obj->align_begin);
     gtk_check_button_set_group(obj->align_marker,obj->align_begin);
     gtk_check_button_set_active(obj->align_begin,TRUE);
     a = gtk_entry_new();
     obj->marker_entry = GTK_ENTRY(a);
     gtk_editable_set_width_chars(GTK_EDITABLE(obj->marker_entry), 7);
     gtk_editable_set_text(GTK_EDITABLE(obj->marker_entry), "0");
     g_signal_connect(obj->marker_entry,"changed",
		      G_CALLBACK(marker_entry_changed),obj);
     
     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
     /* Otherwise the list below makes the whole dialog expand */
     gtk_widget_set_hexpand(a,FALSE);
     b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_label_new(_("Add channels from: "));
     gtk_box_append(GTK_BOX(b),c);
     c = GTK_WIDGET(obj->docsel);
     gtk_widget_set_hexpand(c,TRUE);
     gtk_box_append(GTK_BOX(b),c);
     b = gtk_frame_new(_("Alignment"));
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
     gtk_box_set_homogeneous(GTK_BOX(c),TRUE);
     gtk_frame_set_child(GTK_FRAME(b),c);
     set_margins(c,3,3);
     gtk_box_append(GTK_BOX(c),GTK_WIDGET(obj->align_begin));
     gtk_box_append(GTK_BOX(c),GTK_WIDGET(obj->align_end));
     d = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     gtk_box_append(GTK_BOX(c),d);
     gtk_box_append(GTK_BOX(d),GTK_WIDGET(obj->align_marker));
     gtk_box_append(GTK_BOX(d),GTK_WIDGET(obj->marker_entry));

     gtk_box_append(GTK_BOX(EFFECT_DIALOG(obj)->input_area),a);
}
