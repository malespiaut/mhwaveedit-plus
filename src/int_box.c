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
#include "int_box.h"
#include "main.h"
#include "gettext.h"

G_DEFINE_TYPE(Intbox,intbox,GTK_TYPE_ENTRY)

enum {
     NUMCHANGED_SIGNAL,
     LAST_SIGNAL
};

static guint intbox_signals[LAST_SIGNAL] = { 0 };

static void intbox_update_text(Intbox *box)
{
     gchar e[30];
     g_snprintf(e,sizeof(e),"%ld",box->val);
     gtk_editable_set_text(GTK_EDITABLE(box),e);
}

static void intbox_activate(GtkEntry *editable)
{
     long l;
     char *c,*d;
     c=(char *)gtk_editable_get_text(GTK_EDITABLE(editable));
     l=strtol(c,&d,10);
     if (*d==0)
	  intbox_set(INTBOX(editable),l);
     else
	  intbox_update_text(INTBOX(editable));
     if (GTK_ENTRY_CLASS(intbox_parent_class)->activate)
	  GTK_ENTRY_CLASS(intbox_parent_class)->activate(editable);
}

static void intbox_focus_out(GtkEventController *controller)
{
     long l;
     char *c,*d;
     Intbox *b = INTBOX(gtk_event_controller_get_widget(controller));
     c=(char *)gtk_editable_get_text(GTK_EDITABLE(b));
     l=strtol(c,&d,10);
     if (*d==0 && b->adj!=NULL && l>=(long)gtk_adjustment_get_lower(b->adj) &&
	 l<=(long)gtk_adjustment_get_upper(b->adj))
	  intbox_set(b,l);
}

static void intbox_class_init(IntboxClass *klass)
{
     GTK_ENTRY_CLASS(klass)->activate = intbox_activate;
     klass->numchange=NULL;
     intbox_signals[NUMCHANGED_SIGNAL] = 
	  g_signal_new("numchanged", G_OBJECT_CLASS_TYPE(klass),
		       G_SIGNAL_RUN_FIRST,
		       G_STRUCT_OFFSET(IntboxClass,numchange),
		       NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_LONG);
}

static void intbox_init(Intbox *fbox)
{
     GtkEventController *c = gtk_event_controller_focus_new();
     g_signal_connect(c,"leave",G_CALLBACK(intbox_focus_out),NULL);
     gtk_widget_add_controller(GTK_WIDGET(fbox),c);
     gtk_editable_set_width_chars(GTK_EDITABLE(fbox),10);
     fbox->adj = NULL;
}

void intbox_set(Intbox *box, long val)
{
if (box->val == val) {
      /* The user may have typed something else */
      intbox_update_text(box);
      return;
 }
 /* The adjustment does not signal if it has the value already, which happens
  * when box->val was outside its range. */
 if (box->adj != NULL && val != gtk_adjustment_get_value(box->adj) &&
     val >= (long)gtk_adjustment_get_lower(box->adj) && 
     val <= (long)gtk_adjustment_get_upper(box->adj)) {
      gtk_adjustment_set_value(box->adj,val);
      return;
 } 
box->val=val;
 intbox_update_text(box); 
g_signal_emit(box,intbox_signals[NUMCHANGED_SIGNAL],0,box->val);
}

GtkWidget *intbox_new(long val)
{
Intbox *box;
box=g_object_new(intbox_get_type(),NULL);
box->val=val-1;
intbox_set(box,val);
return GTK_WIDGET(box);
}

gboolean intbox_check(Intbox *box)
{
     long l;
     char *c,*d;
     c=(char *)gtk_editable_get_text(GTK_EDITABLE(box));
     l=strtol(c,&d,10);
     if (*d==0) {
	  intbox_set(box,l);
	  return FALSE;
     } else {
	  d = g_strdup_printf(_("'%s' is not a number!"),c);
	  user_error(d);
	  g_free(d);
	  return TRUE;
     }
}

gboolean intbox_check_limit(Intbox *box, long int lowest, long int highest,
			    gchar *valuename)
{
     long l;
     char *c,*d;
     c = (char *)gtk_editable_get_text(GTK_EDITABLE(box));
     l = strtol(c,&d,10);
     if (*d == 0 && l >= lowest && l <= highest) {
	  intbox_set(box,l);
	  return FALSE;
     } else {
	  d = g_strdup_printf(_("Value for %s must be a number between %ld and "
			      "%ld"),valuename,lowest,highest);
	  user_error(d);
	  g_free(d);
	  return TRUE;
     }
}

static void intbox_adj_changed(GtkAdjustment *adjustment, gpointer user_data)
{
     Intbox *box = INTBOX(user_data);
     box->val = gtk_adjustment_get_value(box->adj);
     intbox_update_text(box);
     g_signal_emit(box,intbox_signals[NUMCHANGED_SIGNAL],0,box->val);
}


GtkWidget *intbox_create_scale(Intbox *box, long minval, long maxval)
{
     GtkWidget *w;
     GtkRequisition req;

     if (box->adj == NULL) {	  
	  box->adj = GTK_ADJUSTMENT(gtk_adjustment_new(minval,minval,
						       maxval+1.0,
						       1.0,
						       10.0,
						       1.0));
	  g_signal_connect(box->adj,"value_changed",
			   G_CALLBACK(intbox_adj_changed),box);
	  gtk_adjustment_set_value(box->adj,box->val);
     }
     w = gtk_scale_new(GTK_ORIENTATION_HORIZONTAL,box->adj);
     gtk_scale_set_draw_value(GTK_SCALE(w),TRUE);
     gtk_scale_set_digits(GTK_SCALE(w),0);
     /* The size of a hidden widget is 0 */
     gtk_widget_get_preferred_size(w,&req,NULL);
     gtk_widget_set_size_request(w,req.width*5,req.height);
     return w;
}
