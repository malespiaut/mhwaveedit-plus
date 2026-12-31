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
#include "main.h"
#include "um.h"

G_DEFINE_TYPE(EffectDialog,effect_dialog,GTK_TYPE_BOX)

enum { APPLY_SIGNAL, SETUP_SIGNAL, TARGET_CHANGED_SIGNAL, LAST_SIGNAL };
static guint effect_dialog_signals[LAST_SIGNAL] = { 0 };

static void effect_dialog_class_init(EffectDialogClass *klass)
{
     klass->apply = NULL;
     klass->setup = NULL;
     klass->target_changed = NULL;

     effect_dialog_signals[APPLY_SIGNAL] =
	  g_signal_new("apply", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_LAST,
		       G_STRUCT_OFFSET(EffectDialogClass,apply),
		       NULL, NULL, NULL, G_TYPE_BOOLEAN, 0);
     effect_dialog_signals[SETUP_SIGNAL] =
         g_signal_new("setup", G_OBJECT_CLASS_TYPE(klass),
		      G_SIGNAL_RUN_FIRST,
		      G_STRUCT_OFFSET(EffectDialogClass,setup),
		      NULL, NULL, NULL, G_TYPE_NONE, 0);
     effect_dialog_signals[TARGET_CHANGED_SIGNAL] = 
	  g_signal_new("target-changed", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_FIRST,
		       G_STRUCT_OFFSET(EffectDialogClass,target_changed),
		       NULL, NULL, NULL, G_TYPE_NONE, 0);
}

gboolean effect_dialog_apply(EffectDialog *ed)
{
     gboolean r;
     g_signal_emit(ed,effect_dialog_signals[APPLY_SIGNAL],0,&r);
     return r;
}

struct effect_run {
     EffectBrowser *eb;
     document_apply_proc proc;
     gpointer params;
};

static Chunk *effect_proc(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     struct effect_run *run = user_data;
     return run->proc(chunk,bar,run->params);
}

static void effect_done(gboolean failed, gpointer user_data)
{
     struct effect_run *run = user_data;
     effect_browser_applied(failed,run->eb);
     g_free(run->params);
     g_free(run);
}

void effect_dialog_run(EffectDialog *ed, document_apply_proc proc, 
		       gboolean selection_only, gpointer params)
{
     struct effect_run *run = g_new(struct effect_run,1);
     *run = (struct effect_run){ g_object_ref(ed->eb), proc, params };
     document_run(run->eb->dl->selected,effect_proc,selection_only,effect_done,
		  run);
}

static void effect_dialog_init(EffectDialog *v)
{
     gtk_orientable_set_orientation(GTK_ORIENTABLE(v),
				    GTK_ORIENTATION_VERTICAL);
     gtk_box_set_spacing(GTK_BOX(v),24);
}

static void effect_dialog_eb_target_changed(DocumentList *dl, 
					    gpointer user_data)
{
     /* puts("effect_dialog_eb_target_changed"); */
     g_signal_emit(user_data,effect_dialog_signals[TARGET_CHANGED_SIGNAL],0);
}

void effect_dialog_setup(EffectDialog *ed, gchar *effect_name, gpointer eb)
{
     g_assert(ed->eb == NULL && eb != NULL);
     ed->eb = eb;
     ed->effect_name = effect_name;
     g_signal_connect_object(EFFECT_BROWSER(eb)->dl,"document_changed",
			     G_CALLBACK(effect_dialog_eb_target_changed),ed,
			     0);
     g_signal_emit(ed,effect_dialog_signals[SETUP_SIGNAL],0);     
}

GtkWidget *effect_dialog_add_group(EffectDialog *ed, const gchar *title, 
				   const gchar *description)
{
     GtkWidget *w = adw_preferences_group_new();
     AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(w);
     g_autofree gchar *t = g_markup_escape_text(title != NULL ? title : "",-1);
     g_autofree gchar *d = 
	  g_markup_escape_text(description != NULL ? description : "",-1);
     adw_preferences_group_set_title(group,t);
     adw_preferences_group_set_description(group,d);
     gtk_box_append(GTK_BOX(ed),w);
     return w;
}

void effect_dialog_add_row(GtkWidget *parent, GtkWidget *row, 
			   const gchar *title)
{
     adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row),FALSE);
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),title);
     if (ADW_IS_EXPANDER_ROW(parent))
	  adw_expander_row_add_row(ADW_EXPANDER_ROW(parent),row);
     else
	  adw_preferences_group_add(ADW_PREFERENCES_GROUP(parent),row);
}

GtkSpinButton *effect_dialog_add_spin(GtkWidget *parent, const gchar *title, 
				      GtkWidget *spin, GtkWidget *scale, 
				      const gchar *unit)
{
     GtkWidget *row = adw_action_row_new(), *w = spin;
     gtk_widget_set_focusable(row,FALSE);
     gtk_widget_set_valign(spin,GTK_ALIGN_CENTER);
     gtk_editable_set_width_chars(GTK_EDITABLE(spin),5);
     gtk_editable_set_max_width_chars(GTK_EDITABLE(spin),10);
     if (scale != NULL) {
	  gtk_accessible_update_property(GTK_ACCESSIBLE(scale),
					 GTK_ACCESSIBLE_PROPERTY_LABEL,title,-1);
	  /* Two lines when there is too little room */
	  w = adw_wrap_box_new();
	  adw_wrap_box_set_align(ADW_WRAP_BOX(w),1.0);
	  adw_wrap_box_set_child_spacing(ADW_WRAP_BOX(w),6);
	  adw_wrap_box_append(ADW_WRAP_BOX(w),scale);
	  adw_wrap_box_append(ADW_WRAP_BOX(w),spin);
	  gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
     }
     adw_action_row_add_suffix(ADW_ACTION_ROW(row),w);
     if (unit != NULL)
	  adw_action_row_add_suffix(ADW_ACTION_ROW(row),gtk_label_new(unit));
     adw_action_row_set_activatable_widget(ADW_ACTION_ROW(row),spin);
     if (unit != NULL) spin_describe_unit(GTK_SPIN_BUTTON(spin),unit);
     effect_dialog_add_row(parent,row,title);
     return GTK_SPIN_BUTTON(spin);
}

gboolean effect_dialog_check_spin(GtkSpinButton *spin, const gchar *valuename)
{
     GtkWidget *w;
     if (!spin_check(spin,valuename)) return FALSE;
     w = gtk_widget_get_ancestor(GTK_WIDGET(spin),ADW_TYPE_EXPANDER_ROW);
     if (w != NULL) adw_expander_row_set_expanded(ADW_EXPANDER_ROW(w),TRUE);
     gtk_widget_grab_focus(GTK_WIDGET(spin));
     return TRUE;
}
