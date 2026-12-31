/*
 * Copyright (C) 2003 2004 2006 2011, Magnus Hjorth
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
#include <stdlib.h>

#include "gotodialog.h"
#include "inifile.h"
#include "um.h"
#include "gettext.h"

G_DEFINE_TYPE(GotoDialog,goto_dialog,ADW_TYPE_WINDOW)

static gboolean goto_dialog_apply(GotoDialog *gd)
{
     off_t p=0,q;
     double f;
     const gchar *c;
     gchar *e;
     Document *d = gd->mw->doc;
     guint i, j;
     if (d == NULL) return FALSE;
     c = gtk_editable_get_text(GTK_EDITABLE(gd->offset));
     f = strtod(c,&e);
     if (*e != 0 || !isfinite(f)) {
	  e = g_strdup_printf(_("'%s' is not a number!"),c);
	  tell_user(gd,e);
	  g_free(e);
	  return TRUE;
     }
     i = adw_combo_row_get_selected(gd->from);
     j = adw_combo_row_get_selected(gd->unit);
     switch (i) {
     case GOTO_DIALOG_POS_AFTER_BEG_FILE:
      p = 0;
      break;
     case GOTO_DIALOG_POS_AFTER_END_FILE:
      p = d->chunk->length;
      break;
     case GOTO_DIALOG_POS_AFTER_CURSOR:
      p = d->cursorpos;
      break;
     case GOTO_DIALOG_POS_AFTER_BEG_SEL:
      p = (d->selstart==d->selend)?0:d->selstart;
      break;
     case GOTO_DIALOG_POS_AFTER_END_SEL: 
	  p = (d->selstart==d->selend)?d->chunk->length:d->selend; 
	  break;
     default:
      g_assert_not_reached();
     }

     inifile_set_gfloat("gotoOffset",f);
     if (j == GOTO_DIALOG_UNIT_SECONDS)
          f *= d->chunk->format.samplerate;
     /* Round, because 0.7 s * 44100 Hz is slightly below 30870 */
     q = p+(off_t)rint(f);

     if(q > d->chunk->length) {
          q = d->chunk->length;
     } else if(q < 0) {
          q = 0;
     }
     
     document_set_cursor(d,q);

     inifile_set_guint32("gotoRel",i);
     inifile_set_guint32("gotoUnits",j);
     return FALSE;
}

static void goto_dialog_ok(GotoDialog *gd)
{
     if (!goto_dialog_apply(gd))
	  gtk_window_destroy(GTK_WINDOW(gd));
}

static void select_saved(AdwComboRow *row, gchar *setting)
{
     guint32 i = inifile_get_guint32(setting,0);
     if (i < g_list_model_get_n_items(adw_combo_row_get_model(row)))
	  adw_combo_row_set_selected(row,i);
}

static void goto_dialog_init(GotoDialog *gd)
{
     gchar buf[32];

     gtk_widget_init_template(GTK_WIDGET(gd));

     g_snprintf(buf,sizeof(buf),"%.15g",inifile_get_gfloat("gotoOffset",0.0));
     gtk_editable_set_text(GTK_EDITABLE(gd->offset),buf);

     select_saved(gd->from,"gotoRel");
     select_saved(gd->unit,"gotoUnits");
}

static void goto_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),goto_dialog_get_type());
     G_OBJECT_CLASS(goto_dialog_parent_class)->dispose(object);
}

static void goto_dialog_class_init(GotoDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = goto_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/gotodialog.ui");
     gtk_widget_class_bind_template_child(wc,GotoDialog,offset);
     gtk_widget_class_bind_template_child(wc,GotoDialog,unit);
     gtk_widget_class_bind_template_child(wc,GotoDialog,from);
     gtk_widget_class_bind_template_callback(wc,goto_dialog_ok);
     gtk_widget_class_bind_template_callback(wc,goto_dialog_apply);
     gtk_widget_class_add_binding_action(wc,GDK_KEY_Escape,0,"window.close",
					 NULL);
}

GtkWidget *goto_dialog_new(Mainwindow *mw)
{     
     GtkWidget *w;
     w = g_object_new(goto_dialog_get_type(),NULL);
     GOTO_DIALOG(w)->mw = mw;
     gtk_window_set_transient_for(GTK_WINDOW(w),GTK_WINDOW(mw));
     gtk_window_set_destroy_with_parent(GTK_WINDOW(w),TRUE);
     return w;
}
