/*
 * Copyright (C) 2002 2003 2004 2005 2011, Magnus Hjorth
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

#include <stdlib.h>
#include <gtk/gtk.h>
#include "um.h"
#include "float_box.h"
#include "main.h"
#include "gettext.h"

G_DEFINE_TYPE(Floatbox,floatbox,GTK_TYPE_ENTRY)

enum {
     NUMCHANGED_SIGNAL,
     LAST_SIGNAL
};

static guint floatbox_signals[LAST_SIGNAL] = { 0 };

static void floatbox_update_text(Floatbox *box)
{
     char e[30];
     format_float(box->val, e, sizeof(e));
     gtk_editable_set_text(GTK_EDITABLE(box),e);
}

static void floatbox_activate(GtkEntry *editable)
{
     float f;
     char *c,*d;
     c=(char *)gtk_editable_get_text(GTK_EDITABLE(editable));
     f=strtod(c,&d);
     if (*d==0)
	  floatbox_set(FLOATBOX(editable),f);
     else
	  floatbox_update_text(FLOATBOX(editable));
     if (GTK_ENTRY_CLASS(floatbox_parent_class)->activate)
	  GTK_ENTRY_CLASS(floatbox_parent_class)->activate(editable);
}

static void floatbox_focus_out(GtkEventController *controller)
{
     char *c,*d;
     float f;
     Floatbox *b = FLOATBOX(gtk_event_controller_get_widget(controller));
     c=(char *)gtk_editable_get_text(GTK_EDITABLE(b));
     f=strtod(c,&d);
     if (*d==0 && b->adj!=NULL && f>=gtk_adjustment_get_lower(b->adj) &&
	 f<=gtk_adjustment_get_upper(b->adj)) {
	  floatbox_set(b,f);
     }
}

static void floatbox_class_init(FloatboxClass *klass)
{
     GTK_ENTRY_CLASS(klass)->activate = floatbox_activate;
     klass->numchange=NULL;

     floatbox_signals[NUMCHANGED_SIGNAL] = 
	  g_signal_new("numchanged", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_FIRST,
		       G_STRUCT_OFFSET(FloatboxClass,numchange),
		       NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_FLOAT);
}

static void floatbox_init(Floatbox *fbox)
{
     GtkEventController *c = gtk_event_controller_focus_new();
     g_signal_connect(c,"leave",G_CALLBACK(floatbox_focus_out),NULL);
     gtk_widget_add_controller(GTK_WIDGET(fbox),c);
     gtk_editable_set_width_chars(GTK_EDITABLE(fbox),10);
     fbox->adj = NULL;
}

void floatbox_set(Floatbox *box, float val)
{
     if (box->val == val) {
	  /* The user may have typed something else */
	  floatbox_update_text(box);
	  return;
     }
     /* The adjustment does not signal if it has the value already, which
      * happens when box->val was outside its range. */
     if (box->adj != NULL && val != gtk_adjustment_get_value(box->adj) &&
	 val >= gtk_adjustment_get_lower(box->adj) && 
	 val <= gtk_adjustment_get_upper(box->adj)) {

	  gtk_adjustment_set_value(box->adj, val);
	  return;
     }
     box->val=val;
     floatbox_update_text(box);
     g_signal_emit(box,floatbox_signals[NUMCHANGED_SIGNAL],0,box->val);
}

GtkWidget *floatbox_new(float val)
{
     Floatbox *box;
     box=g_object_new(floatbox_get_type(),NULL);
     box->val = val-1.0; /* To force update */
     floatbox_set(box,val);
     return GTK_WIDGET(box);
}

gboolean floatbox_check(Floatbox *box)
{
     gfloat f;
     char *c,*d;
     c=(char *)gtk_editable_get_text(GTK_EDITABLE(box));
     f=strtod(c,&d);
     if (*d==0) {
	  floatbox_set(box,f);
	  return FALSE;
     } else {
	  d = g_strdup_printf(_("'%s' is not a number!"),c);
	  user_error(d);
	  g_free(d);
	  return TRUE;
     }
}

gboolean floatbox_check_limit(Floatbox *box, float lowest, float highest,
			      gchar *valuename)
{
     gfloat f;
     char *c,*d;
     c=(char *)gtk_editable_get_text(GTK_EDITABLE(box));
     f=strtod(c,&d);
     if (*d==0 && f >= lowest && f <= highest) {
	  floatbox_set(box,f);
	  return FALSE;
     } else {
	  d = g_strdup_printf(_("Value for '%s' must be a number between %f and "
			      "%f"),valuename,lowest,highest);
	  user_error(d);
	  g_free(d);
	  return TRUE;
     }     
}


static void floatbox_adj_changed(GtkAdjustment *adjustment, gpointer user_data)
{
     Floatbox *box = FLOATBOX(user_data);
     box->val = gtk_adjustment_get_value(box->adj);
     floatbox_update_text(box);
     g_signal_emit(box,floatbox_signals[NUMCHANGED_SIGNAL],0,box->val);     
}

GtkWidget *floatbox_create_scale(Floatbox *box, float minval, float maxval)
{
     GtkWidget *w;
     GtkRequisition req;
     if (box->adj == NULL) {	  
	  box->adj = GTK_ADJUSTMENT(gtk_adjustment_new(minval,minval,
						       maxval+
						       (maxval-minval)/10.0,
						       (maxval-minval)/100.0,
						       (maxval-minval)/4.0,
						       (maxval-minval)/10.0));
	  g_signal_connect(box->adj,"value_changed",
			   G_CALLBACK(floatbox_adj_changed),box);
	  gtk_adjustment_set_value(box->adj,box->val);
     }
     w = gtk_scale_new(GTK_ORIENTATION_HORIZONTAL,box->adj);
     gtk_scale_set_draw_value(GTK_SCALE(w),TRUE);
     /* The size of a hidden widget is 0 */
     gtk_widget_get_preferred_size(w,&req,NULL);
     gtk_widget_set_size_request(w,req.width*5,req.height);
     return w;
}
