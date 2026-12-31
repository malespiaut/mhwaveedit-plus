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


/* --------------------------------------------------------------------------
 * This is the base class for most of the dialogs inside the effects
 * browser. The class should be considered "abstract" and the functions in this
 * file should only be used from subclasses. 
 *
 * Each EffectDialog is associated with an effect browser  and when
 * the associated browser is closed, the dialog will automatically
 * close as well. 
 *
 * The EffectDialog is an empty vertical box. A subclass puts its widgets there,
 * normally with a template whose children are AdwPreferencesGroups.
 * -------------------------------------------------------------------------- */


#ifndef EFFECT_DIALOG_H_INCLUDED
#define EFFECT_DIALOG_H_INCLUDED

#include <adwaita.h>
#include "mainwindow.h"
#include "spin.h"

#define EFFECT_DIALOG(obj) G_TYPE_CHECK_INSTANCE_CAST(obj,effect_dialog_get_type(),EffectDialog)
#define EFFECT_DIALOG_CLASS(klass) G_TYPE_CHECK_CLASS_CAST(klass,effect_dialog_get_type(),EffectDialogClass)
#define IS_EFFECT_DIALOG(obj) G_TYPE_CHECK_INSTANCE_TYPE(obj,effect_dialog_get_type())

typedef struct _EffectDialog {

     GtkBox box;

     /* Associated effect browser. Read-only, set this once with the
      * effect_dialog_setup function. */
     gpointer eb;

     /* Effect name. Read-only, do not modify or free. */
     gchar *effect_name;

} EffectDialog;



typedef struct _EffectDialogClass {
     GtkBoxClass box_class;

     /* This signal is emitted when the OK or Apply button is pressed. Default
      * action: do nothing. Return TRUE if something failed. An effect that uses
      * effect_dialog_run() or the worker returns FALSE. */
     gboolean (*apply)(EffectDialog *ed);

     /* This signal is called when the associated EffectBrowser and
      * effect name has been set for the dialog. */
     void (*setup)(EffectDialog *ed);

     /* Called when eb->mwl->selected->chunk has changed */
     void (*target_changed)(EffectDialog *ed);

} EffectDialogClass;

GType effect_dialog_get_type(void);

/* This sets the associated Mainwindow for the dialog. This must be called once
 * and only once for a dialog.
 *
 * ed - An EffectDialog
 * eb - The EffectBrowser to associate with the EffectDialog.
 */
void effect_dialog_setup(EffectDialog *ed, gchar *effect_name, gpointer eb);



/* This "runs" the effect with the current settings. Returns TRUE on failure. If
 * worker_busy() is TRUE afterwards, the effect is still running. */
gboolean effect_dialog_apply(EffectDialog *ed);

/* For the apply function of an effect: runs document_run() on the selected document
 * and then effect_browser_applied(). params is the user_data of proc, a copy of the
 * settings, and gets freed with g_free(). */
void effect_dialog_run(EffectDialog *ed, document_apply_proc proc, 
		       gboolean selection_only, gpointer params);

/* For panels that can't use a template, because they depend on the effect or on the
 * document. All texts are shown as they are, without markup. */

/* Adds an AdwPreferencesGroup. title and description can be NULL. */
GtkWidget *effect_dialog_add_group(EffectDialog *ed, const gchar *title,
				   const gchar *description);

/* Sets the title of an AdwPreferencesRow and adds it to a group or to an
 * AdwExpanderRow */
void effect_dialog_add_row(GtkWidget *parent, GtkWidget *row, 
			   const gchar *title);

/* Adds a row with a number field and a slider from spin.h. scale and unit can be 
 * NULL. */
GtkSpinButton *effect_dialog_add_spin(GtkWidget *parent, const gchar *title,
				      GtkWidget *spin, GtkWidget *scale, 
				      const gchar *unit);

/* spin_check() that also goes to the field if it is invalid */
gboolean effect_dialog_check_spin(GtkSpinButton *spin, const gchar *valuename);

#endif
