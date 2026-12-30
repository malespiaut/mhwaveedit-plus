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
#include "main.h"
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
     int i, j;
     if (d == NULL) return FALSE;
     c = gtk_editable_get_text(GTK_EDITABLE(gd->offset));
     f = strtod(c,&e);
     if (*e != 0) {
	  e = g_strdup_printf(_("'%s' is not a number!"),c);
	  tell_user(gd,e);
	  g_free(e);
	  return TRUE;
     }
     for (i=0; i<5; i++)
	  if (gtk_check_button_get_active(gd->relbuttons[i]))
	       break;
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

     for (j=0; j<2; j++)
          if (gtk_check_button_get_active(gd->unitbuttons[j]))
               break;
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

static void goto_dialog_ok(GtkButton *button, GotoDialog *gd)
{
     if (!goto_dialog_apply(gd))
	  gtk_window_destroy(GTK_WINDOW(gd));
}

static void goto_dialog_init(GotoDialog *gd)
{
     guint32 i;
     gchar buf[32];

     gtk_widget_init_template(GTK_WIDGET(gd));

     g_snprintf(buf,sizeof(buf),"%.15g",inifile_get_gfloat("gotoOffset",0.0));
     gtk_editable_set_text(GTK_EDITABLE(gd->offset),buf);

     i = inifile_get_guint32("gotoRel",0);
     if (i >= ARRAY_LENGTH(gd->relbuttons)) i=0;
     gtk_check_button_set_active(gd->relbuttons[i],TRUE);

     i = inifile_get_guint32("gotoUnits",0);
     if (i >= ARRAY_LENGTH(gd->unitbuttons)) i=0;
     gtk_check_button_set_active(gd->unitbuttons[i],TRUE);

     add_button_key(gd->ok_button,GDK_KEY_KP_Enter);
     add_button_key(gd->ok_button,GDK_KEY_Return);
     add_button_key(gd->close_button,GDK_KEY_Escape);
}

static void goto_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),goto_dialog_get_type());
     G_OBJECT_CLASS(goto_dialog_parent_class)->dispose(object);
}

/* Connects an id in gotodialog.ui to an element of an array */
#define BIND(id,field) \
     gtk_widget_class_bind_template_child_full \
	  (wc,id,FALSE,G_STRUCT_OFFSET(GotoDialog,field))

static void goto_dialog_class_init(GotoDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = goto_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/gotodialog.ui");
     gtk_widget_class_bind_template_child(wc,GotoDialog,offset);
     gtk_widget_class_bind_template_child(wc,GotoDialog,ok_button);
     gtk_widget_class_bind_template_child(wc,GotoDialog,close_button);
     BIND("seconds",unitbuttons[GOTO_DIALOG_UNIT_SECONDS]);
     BIND("samples",unitbuttons[GOTO_DIALOG_UNIT_SAMPLES]);
     BIND("beg_file",relbuttons[GOTO_DIALOG_POS_AFTER_BEG_FILE]);
     BIND("end_file",relbuttons[GOTO_DIALOG_POS_AFTER_END_FILE]);
     BIND("cursor",relbuttons[GOTO_DIALOG_POS_AFTER_CURSOR]);
     BIND("beg_sel",relbuttons[GOTO_DIALOG_POS_AFTER_BEG_SEL]);
     BIND("end_sel",relbuttons[GOTO_DIALOG_POS_AFTER_END_SEL]);
     gtk_widget_class_bind_template_callback(wc,goto_dialog_ok);
     gtk_widget_class_bind_template_callback(wc,goto_dialog_apply);
     gtk_widget_class_bind_template_callback(wc,gtk_window_destroy);
}

GtkWidget *goto_dialog_new(Mainwindow *mw)
{     
     GtkWidget *w;
     w = g_object_new(goto_dialog_get_type(),NULL);
     GOTO_DIALOG(w)->mw = mw;
     /* Not in init: g_object_new() resets the parent after it */
     set_dialog_parent(GTK_WINDOW(w));
     return w;
}
