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
#include "speeddialog.h"
#include "gettext.h"

G_DEFINE_TYPE(SpeedDialog,speed_dialog,effect_dialog_get_type())

static Chunk *apply_proc(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     return chunk_convert_speed(chunk, *((gfloat *)user_data) / 100.0,
				dither_editing, bar);
}

static gboolean apply(EffectDialog *ed)
{
     SpeedDialog *s = SPEED_DIALOG(ed);
     gfloat f;
     if (spin_check(s->speed,NULL)) return TRUE; 
     f = spin_get_float(s->speed);
     if (f != 100.0) effect_dialog_run(ed,apply_proc,TRUE,g_memdup2(&f,sizeof(f)));
     return FALSE;
}

static void speed_dialog_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),speed_dialog_get_type());
     G_OBJECT_CLASS(speed_dialog_parent_class)->dispose(object);
}

static void speed_dialog_class_init(SpeedDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     EFFECT_DIALOG_CLASS(klass)->apply = apply;
     G_OBJECT_CLASS(klass)->dispose = speed_dialog_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/speeddialog.ui");
     gtk_widget_class_bind_template_child(wc,SpeedDialog,speed);
}

static void speed_dialog_init(SpeedDialog *v)
{
     gtk_widget_init_template(GTK_WIDGET(v));
     float_spin_setup(v->speed,100.0,1.0);
}
