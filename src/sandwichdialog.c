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

     switch (adw_combo_row_get_selected(sd->align)) {
     case SANDWICH_ALIGN_BEGIN:
	  c1ap = c2ap = 0;
	  break;
     case SANDWICH_ALIGN_END:
	  c1ap = c1->length-1;
	  c2ap = c2->length-1;
	  break;
     case SANDWICH_ALIGN_MARKER:
	  c = gtk_editable_get_text(GTK_EDITABLE(sd->marker_entry));
	  c1ap = document_get_mark(d1,c);
	  c2ap = document_get_mark(d2,c);
	  if (c1ap == DOCUMENT_BAD_MARK || c2ap == DOCUMENT_BAD_MARK) {
	       tell_user(ed,_("Mark does not exist in both documents."));
	       return TRUE;
	  }
	  break;
     default:
	  g_assert_not_reached();
     }

     s = g_new(struct sandwich,1);
     *s = (struct sandwich){ g_object_ref(ed->eb), g_object_ref(d1),
			     g_object_ref(c1), g_object_ref(c2), c1ap, c2ap };
     worker_run(d1->bar,sandwich_proc,sandwich_done,s);
     return FALSE;
}

static void marker_entry_changed(GtkEditable *editable, gpointer user_data)
{
     adw_combo_row_set_selected(SANDWICH_DIALOG(user_data)->align,
				SANDWICH_ALIGN_MARKER);
}

static void sandwich_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),sandwich_dialog_get_type());
     G_OBJECT_CLASS(sandwich_dialog_parent_class)->dispose(object);
}

static void sandwich_dialog_class_init(SandwichDialogClass *klass)
{     
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     EFFECT_DIALOG_CLASS(klass)->apply = sandwich_dialog_apply;
     g_type_ensure(document_list_get_type());
     G_OBJECT_CLASS(klass)->dispose = sandwich_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/sandwichdialog.ui");
     gtk_widget_class_bind_template_child(wc,SandwichDialog,docsel_row);
     gtk_widget_class_bind_template_child(wc,SandwichDialog,docsel);
     gtk_widget_class_bind_template_child(wc,SandwichDialog,align);
     gtk_widget_class_bind_template_child(wc,SandwichDialog,marker_entry);
     gtk_widget_class_bind_template_callback(wc,marker_entry_changed);
}

static void sandwich_dialog_init(SandwichDialog *obj)
{
     gtk_widget_init_template(GTK_WIDGET(obj));
     document_list_setup(obj->docsel,NULL);
     adw_action_row_set_activatable_widget
	  (obj->docsel_row,GTK_WIDGET(COMBO(obj->docsel)->dropdown));
}
