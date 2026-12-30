/*
 * Copyright (C) 2004 2005 2008 2009, Magnus Hjorth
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
#include <gdk/gdkkeysyms.h>

#include "recorddialog.h"
#include "main.h"
#include "inifile.h"
#include "sound.h"
#include "um.h"
#include "int_box.h"
#include "formatselector.h"
#include "textlist.h"
#include "gettext.h"
#include "mainloop.h"

static struct {
     GtkWindow *wnd;
     FormatSelector *fs;
     GtkEntry *name_entry;
     int old_choice;
     TextList *preset_list;
     GtkLabel *set_button_label;
     GtkButton *set_button_button;
} other_dialog;

static gboolean record_dialog_set_format(RecordDialog *rd);

G_DEFINE_TYPE(RecordDialog,record_dialog,GTK_TYPE_WINDOW)

static gboolean record_dialog_stopflag = FALSE;
static RecordDialog *current_dialog;

static ListObject *preset_list = NULL;

static void build_preset_list(void)
{
     gchar *s1,*s2,*s3,*s4,*s5,*s6;
     GList *l2 = NULL;
     int i;
     RecordFormat *rf;

     if (preset_list != NULL) return;

     /* Build format list */
     /* Support reading both old and new style formats */
     if (inifile_get("recordFormat1",NULL) == NULL &&
	 inifile_get("recordFormat1_Name",NULL) == NULL) {
	  inifile_set("recordFormat1","16/2/44100/S/CD Quality");
	  inifile_set("recordFormat2","8/1/8000//Low quality");
     }
     for (i=1; ; i++) {
	  s1 = g_strdup_printf("recordFormat%d",i);
	  s2 = inifile_get(s1,NULL);
	  g_free(s1);
	  if (s2 == NULL) {
	       s1 = g_strdup_printf("recordFormat%d_Name",i);
	       s2 = inifile_get(s1,NULL);
	       g_free(s1);
	       if (s2 == NULL) break;
	       rf = g_malloc(sizeof(*rf));
	       s3 = g_strdup_printf("recordFormat%d",i);
	       if (!dataformat_get_from_inifile(s3,TRUE,&(rf->fmt))) {
		    g_free(s3);
		    g_free(rf);
		    continue;
	       }
	       g_free(s3);
	       rf->num = i;
	       rf->name = g_strdup(s2);
	       l2 = g_list_append(l2,rf);
	  } else {
	       s3 = strchr(s2,'/');
	       if (s3 == NULL) continue;
	       s3 += 1;
	       s4 = strchr(s3,'/');
	       if (s4 == NULL) continue;
	       s4 += 1;
	       s5 = strchr(s4,'/');
	       if (s5 == NULL) continue;
	       s5 += 1;
	       s6 = strchr(s5,'/');
	       if (s6 == NULL) continue;
	       s6 += 1;
	       rf = g_malloc(sizeof(*rf));
	       rf->num = i;
	       rf->fmt.type = DATAFORMAT_PCM;
	       rf->fmt.samplesize = ((guint)strtod(s2,NULL)) / 8;
	       rf->fmt.channels = ((guint)strtod(s3,NULL));
	       rf->fmt.samplebytes = rf->fmt.samplesize * rf->fmt.channels;
	       rf->fmt.samplerate = ((guint)strtod(s4,NULL));
	       rf->fmt.sign = FALSE;
	       rf->fmt.bigendian = IS_BIGENDIAN;
	       rf->fmt.packing = 0;
	       for (; *s5 != 0; s5++) {
		    if (*s5 == 'B') rf->fmt.bigendian = !IS_BIGENDIAN; 
		    else if (*s5 == 'S') rf->fmt.sign = TRUE;
	       }
	       if (rf->fmt.samplesize < 1 || rf->fmt.samplesize > 4 ||
		   rf->fmt.channels < 1 || rf->fmt.channels > 8 ||
		   rf->fmt.samplerate < 1) {
		    g_free(rf);
		    continue;
	       }    
	       rf->name = g_strdup(s6);
	       l2 = g_list_append(l2,rf);
	  }
     }
     
     preset_list = list_object_new_from_list(l2,FALSE);
     g_object_ref(preset_list);
}

static void set_preset(gchar *name, Dataformat *fmt)
{
     RecordFormat *rf;
     int i;
     gchar *c,*d;
     GList *l;

     g_assert(name != NULL);

     /* If there is an old format with the same name, update it.
      * Otherwise, set the number to one higher than the
      * currently highest used number. */
     i = 0;
     l = preset_list->list;
     while (l != NULL) {
	  rf = (RecordFormat *)(l->data);
	  if (!strcmp(rf->name,name)) {
	       if (dataformat_equal(&(rf->fmt),fmt)) return;
	       memcpy(&(rf->fmt),fmt,sizeof(Dataformat));
	       break;;
	  }
	  if (rf->num > i) i = rf->num;
	  l = l->next;
     } 	  

     if (l == NULL) {
	  rf = g_malloc(sizeof(*rf));
	  rf->name = g_strdup(name);
	  rf->fmt = *fmt;
	  rf->num = i+1;
	  list_object_add(preset_list, rf);
     }
	  
     c = g_strdup_printf("recordFormat%d",rf->num);
     inifile_set(c,NULL); /* An old style format would be read instead */
     d = g_strdup_printf("%s_Name",c);
     inifile_set(d,rf->name);
     dataformat_save_to_inifile(c,fmt,TRUE);
     g_free(d);
     g_free(c);

     if (l != NULL)
	  list_object_notify(preset_list,rf);
}

static gboolean compare_preset(gchar *name, Dataformat *fmt)
{
     GList *l;
     RecordFormat *rf;
     l = preset_list->list;
     while (l != NULL) {
	  rf = (RecordFormat *)(l->data);
	  if (!strcmp(rf->name,name))
	       return dataformat_equal(&(rf->fmt),fmt);
	  l = l->next;
     } 	 
     return FALSE;
}

static void reset_peaks(GtkButton *button, gpointer user_data)
{
	int i;
	RecordDialog *rd = RECORD_DIALOG(user_data);
	for (i=0; i<rd->current_format->channels; i++) 
	     rd->maxpeak_values[i] = 0.0;
}

static void set_limit_label(RecordDialog *rd)
{
     gchar buf[64];
     if (rd->limit_record) {
	  get_time_s(rd->current_format->samplerate,
		     (rd->limit_bytes-rd->written_bytes) /
		     rd->current_format->samplebytes, 0, buf);
	  gtk_label_set_text(rd->limit_label,buf);	 
     } else
	  gtk_label_set_text(rd->limit_label,_("(no limit)"));
}

static gboolean process_input(RecordDialog *rd)
{
     guint32 x,y;
     gchar buf[4096]; 
     guint c,d,e,n;
     sample_t peak,*sp,*sq,s,pmax;
     gdouble rms,avg; /* A float sum is too inexact for the RMS of a constant */
     guint32 clip_amount,clip_size;
     int i;
     gboolean finish_mode = record_dialog_stopflag;

     if (rd->current_format == NULL) return FALSE;
     /* Read input */
     input_store(rd->databuf);

     x = ringbuf_available(rd->databuf);
     /* Round to even samples */
     x -= x % rd->current_format->samplebytes;
     /* If we have <0.1 s of data, wait for more. */
     if ((x < rd->analysis_bytes && !finish_mode) || x==0) return FALSE;
     /* Send data older than 0.1s straight into the tempfile if we have one */
     if (!finish_mode)
	  x -= rd->analysis_bytes;
     while (x > 0) {
	  y = ringbuf_dequeue(rd->databuf,buf,MIN(x,sizeof(buf)));
	  if (rd->tf != NULL && !rd->paused) {
	       if (tempfile_write(rd->tf,buf,y)) {
		    record_dialog_stopflag = TRUE;
		    return FALSE;
	       }
	       rd->written_bytes += y;
	       if ( (rd->limit_record) && 
		    (rd->written_bytes >= rd->limit_bytes) ) {
		    record_dialog_stopflag = TRUE;
		    return TRUE;
	       }
	  }
	  x -= y;
     }
     if (finish_mode) return TRUE;
     /* Analyse data */
     y = ringbuf_dequeue(rd->databuf,rd->analysis_buf,rd->analysis_bytes);
     g_assert(y == rd->analysis_bytes);
     /* First write out the raw data to disk */
     if (rd->tf != NULL && !rd->paused) {
	  if (tempfile_write(rd->tf,rd->analysis_buf,y)) {
	       record_dialog_stopflag = TRUE;
	       return FALSE;
	  }
	  rd->written_bytes += y;
	  if ( (rd->limit_record) && (rd->written_bytes >= rd->limit_bytes) )
	       record_dialog_stopflag = TRUE;
     }
     convert_array(rd->analysis_buf,rd->current_format,
		   rd->analysis_sbuf,&dataformat_sample_t,
		   rd->analysis_samples, DITHER_NONE, NULL);
     /* Calculate statistics */
     sq = &(rd->analysis_sbuf[rd->analysis_samples]);
     d = rd->current_format->channels;
     n = rd->analysis_samples / d;
     for (c=0; c<d; c++) {
	  peak = rms = avg = 0.0;
	  clip_size = clip_amount = 0;
	  sp = &(rd->analysis_sbuf[c]);
	  for (; sp<sq; sp+=d) {
	       s = *sp;
	       avg += s;
	       s = fabs(s);
	       if (s > peak) peak = s;
	       rms += (gdouble)s*s;
	       *sp = s; /* Save the abs value for clipping calculation */
	  }
	  avg /= n;
	  /* Rounding can make the difference slightly negative */
	  rms = sqrt(MAX(rms/n - avg*avg, 0.0));
	  pmax = maximum_float_value(&(rd->current_format->fmt));
	  /* Since the conversion routines were changed for 1.2.9, this
	   * algo can give false alarms, but only when you're _very_ near 
	   * clipping. */
	  if (peak >= pmax) {
	       /* Calculate clipping amount and size */
	       sp = &(rd->analysis_sbuf[c]);
	       while (1) {
		    for (; sp<sq; sp+=d)
			 if (*sp >= pmax) break;
		    if (sp >= sq) break;
		    for (e=0; sp<sq && *sp>=pmax; e++,sp+=d) { }
		    clip_amount ++;
		    clip_size += e*e;
	       }	       
	  }
	  /* Set the labels and VU meters */
	  vu_meter_set_value(rd->meters[c],(float)peak);
	  g_snprintf(buf,sizeof(buf),"%.5f",(float)peak);
	  gtk_label_set_text(rd->peak_labels[c],buf);
	  if (((float)peak) > rd->maxpeak_values[c] )
	  {
	  	rd->maxpeak_values[c] = (float)peak;
		gtk_label_set_text(rd->maxpeak_labels[c],buf);
	  }
	  g_snprintf(buf,sizeof(buf),"%.5f",(float)rms);
	  gtk_label_set_text(rd->rms_labels[c],buf);
	  /* This probably needs some tweaking but has to do for now. */
	  if (clip_amount == 0) 
	       gtk_label_set_text(rd->clip_labels[c],_("None"));
	  else if (((float)clip_size)/((float)clip_amount) < 2.0
		   || (clip_size < rd->analysis_samples / (d * 100)))
	       gtk_label_set_text(rd->clip_labels[c],_("Mild"));
	  else 
	       gtk_label_set_text(rd->clip_labels[c],_("Heavy"));
     }
     if (rd->tf) {
	  get_time(rd->current_format->samplerate,
		   rd->written_bytes/rd->current_format->samplebytes,
		   0,buf,default_time_mode);
	  gtk_label_set_text(rd->time_label,buf);
	  g_snprintf(buf,200,"%" OFF_T_FORMAT "", 
		     (OFF_T_FTYPE)rd->written_bytes);
	  gtk_label_set_text(rd->bytes_label,buf);
	  get_time_s(rd->current_format->samplerate,
		     rd->written_bytes/rd->current_format->samplebytes,
		     0, buf);
	  if ( strcmp(buf, gtk_window_get_title(GTK_WINDOW(rd))) ) {
	       gtk_window_set_title(GTK_WINDOW(rd),buf);
	       /* Also update the remaining time here */
	       set_limit_label(rd);
	  }
	  i = input_overrun_count();
	  if (i>=0) {
	       i -= rd->overruns_before_start;
	       while (i > rd->overruns) {
		    if (rd->overruns < 10)
			 rd->overrun_locs[rd->overruns] = rd->written_bytes;
		    rd->overruns++;
	       }
	       g_snprintf(buf,sizeof(buf),"%d",i);
	       gtk_label_set_text(rd->overruns_label,buf);
	  }

     }
     return TRUE;
}

void input_ready_func(void)
{
     process_input(current_dialog);
}

static void record_dialog_format_changed(Combo *combo, gpointer user_data)
{
     RECORD_DIALOG(user_data)->format_changed = TRUE;
}

static gchar *other_dialog_get_name(void)
{
     gchar *c,*d;
     c = (gchar *)gtk_entry_get_text(other_dialog.name_entry);
     while (*c == ' ') c++; /* Skip beginning spaces */
     if (*c == 0) return NULL;
     c = g_strdup(c);
     /* Trim ending spaces */
     d = strchr(c,0);
     d--;
     while (*d == ' ') { *d = 0; d--; }
     return c;
}

static void other_dialog_ok(GtkButton *button, gpointer user_data)
{    
     RecordDialog *rd = RECORD_DIALOG(user_data);
     Dataformat df;
     gchar *c;

     if (format_selector_check(other_dialog.fs)) return;

     format_selector_get(other_dialog.fs,&df);

     c = other_dialog_get_name();
     if (c != NULL && compare_preset(c,&df))
	  record_format_combo_set_named_preset(rd->format_combo,c);
     else
	  record_format_combo_set_format(rd->format_combo,&df);
     g_free(c);
}

static void other_dialog_addpreset(GtkButton *button, gpointer user_data)
{
     gchar *name;
     Dataformat df;

     if (format_selector_check(other_dialog.fs)) return;
     format_selector_get(other_dialog.fs,&df);

     name = other_dialog_get_name();
     g_assert(name != NULL);
     
     set_preset(name,&df);
     /* b = record_format_combo_set_named_preset(rd->format_combo,name);
	g_assert(b); */
     g_free(name);
}

static void other_dialog_name_changed(GtkEditable *editable, 
				      gpointer user_data)
{
     gchar *c;
     GList *l;
     RecordFormat *rf;
     
     c = other_dialog_get_name();
     for (l=preset_list->list; l!=NULL; l=l->next) {
	  rf = (RecordFormat *)(l->data);
	  if (rf->name != NULL && c != NULL && !strcmp(rf->name,c))
	       break;
     }
     if (l != NULL) {
	  gtk_label_set_text(other_dialog.set_button_label,
			     _("Update preset"));
	  gtk_widget_set_sensitive(GTK_WIDGET(other_dialog.set_button_button),
				   TRUE);
     } else if (c != NULL) {
	  gtk_label_set_text(other_dialog.set_button_label,
			     _("Add preset"));
	  gtk_widget_set_sensitive(GTK_WIDGET(other_dialog.set_button_button),
				   TRUE);
     } else {
	  gtk_widget_set_sensitive(GTK_WIDGET(other_dialog.set_button_button),
				   FALSE);
     }
     g_free(c);
}

static int other_dialog_build_preset_list(RecordDialog *rd)
{
     int i=0,x=-1;
     GList *l;
     RecordFormat *rf;
     gchar *n;
     n = record_format_combo_get_preset_name(rd->format_combo);
     for (l=preset_list->list; l!=NULL; l=l->next) {
	  rf = (RecordFormat *)(l->data);
	  if (rf->name == NULL) continue;
	  text_list_append(other_dialog.preset_list,rf->name,rf);
	  if (n != NULL && rf->name != NULL && !strcmp(n,rf->name))
	       x = i;
	  i++;
     }
     return x;
}

static void other_dialog_select(TextList *list, gpointer user_data)
{
     RecordFormat *rf;
     rf = text_list_get_data(list,text_list_selected_index(list));
     if (rf == NULL) return;
     format_selector_set(other_dialog.fs, &(rf->fmt));
     gtk_entry_set_text(other_dialog.name_entry, rf->name);
}

static void other_dialog_preset_item_added(ListObject *lo, RecordFormat *rf,
					   gpointer user_data)
{
     text_list_append(other_dialog.preset_list,rf->name,rf);
}

static void other_dialog_preset_item_removed(ListObject *lo, gpointer item,
					     gpointer user_data)
{
     gpointer p;
     int i;
     for (i=0; (p=text_list_get_data(other_dialog.preset_list,i)) != NULL; i++)
	  if (p == item) {
	       text_list_remove(other_dialog.preset_list,i);
	       break;
	  }
}

static void other_format_dialog(RecordFormatCombo *rfc, RecordDialog *rd)
{
     GtkWidget *a,*b,*c,*d,*e,*f;
     int item;
     GtkAccelGroup* ag;
     GtkRequisition req;
     static GtkWindowGroup *wg = NULL;
     
    
     ag = gtk_accel_group_new();

     other_dialog.wnd = GTK_WINDOW(gtk_window_new(GTK_WINDOW_TOPLEVEL));
     gtk_window_set_title(other_dialog.wnd,_("Custom format"));
     if (wg == NULL) wg = gtk_window_group_new();
     gtk_window_group_add_window(wg,other_dialog.wnd);
     gtk_window_set_transient_for(other_dialog.wnd,GTK_WINDOW(rd));

     other_dialog.fs = FORMAT_SELECTOR(format_selector_new(TRUE));

     other_dialog.name_entry = GTK_ENTRY(gtk_entry_new());
     gtk_widget_show(GTK_WIDGET(other_dialog.name_entry));

     other_dialog.preset_list = TEXT_LIST(text_list_new());
     item = other_dialog_build_preset_list(rd);
     g_signal_connect_object(preset_list,"item_added",
			     G_CALLBACK(other_dialog_preset_item_added),
			     other_dialog.wnd,0);
     g_signal_connect_object(preset_list,"item_removed",
			     G_CALLBACK(other_dialog_preset_item_removed),
			     other_dialog.wnd,0);

     a = GTK_WIDGET(other_dialog.wnd);
     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
     gtk_widget_show(b);
     set_margins(b,10,10);
     gtk_container_add(GTK_CONTAINER(a),b);
     c = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
     gtk_widget_show(c);
     gtk_container_add(GTK_CONTAINER(b),c);
     d = gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
     gtk_widget_show(d);
     gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
     e = GTK_WIDGET(other_dialog.fs);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,FALSE,0);
     e = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_show(e);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,FALSE,0);
     e = gtk_label_new(_("The sign and endian-ness can usually be left at their "
		       "defaults, but should be changed if you're unable to "
		       "record or get bad sound."));
     gtk_widget_show(e);
     gtk_label_set_line_wrap(GTK_LABEL(e),TRUE);
     gtk_label_set_max_width_chars(GTK_LABEL(e),60);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,FALSE,0);

     /*
     c = gtk_label_new(_("To add this format to the presets, enter a name "
		       "below. Otherwise, leave it blank."));
     gtk_widget_show(c);
     gtk_label_set_line_wrap(GTK_LABEL(c),TRUE);     
     gtk_container_add(GTK_CONTAINER(b),c);
     */
     e = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
     gtk_widget_show(e);
     /* Otherwise the children below make the whole column expand */
     gtk_widget_set_hexpand(e,FALSE);
     gtk_box_pack_end(GTK_BOX(d),e,FALSE,FALSE,0);
     f = gtk_label_new(_("Name :"));
     gtk_widget_show(f);
     gtk_widget_set_hexpand(f,TRUE);
     gtk_container_add(GTK_CONTAINER(e),f);
     f = GTK_WIDGET(other_dialog.name_entry);
     gtk_widget_set_hexpand(f,TRUE);
     gtk_container_add(GTK_CONTAINER(e),f);
     e = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_show(e);
     gtk_box_pack_end(GTK_BOX(d),e,FALSE,FALSE,0);
     d = gtk_separator_new(GTK_ORIENTATION_VERTICAL);
     gtk_widget_show(d);
     gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);

     d = gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
     gtk_widget_show(d);
     gtk_widget_set_hexpand(d,TRUE);
     gtk_container_add(GTK_CONTAINER(c),d);

     e = gtk_label_new(_("Presets:"));
     gtk_widget_show(e);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,FALSE,0);

     e = gtk_scrolled_window_new(NULL,NULL);
     gtk_widget_show(e);
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(e),GTK_POLICY_NEVER,
				    GTK_POLICY_AUTOMATIC);
     gtk_widget_set_vexpand(e,TRUE);
     gtk_container_add(GTK_CONTAINER(d),e);

     gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(e),GTK_SHADOW_IN);
     f = GTK_WIDGET(other_dialog.preset_list);
     gtk_container_add(GTK_CONTAINER(e),f);

     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_show(c);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     c = button_row_new();
     /* Some translations have one very long label here */
     gtk_box_set_homogeneous(GTK_BOX(c),FALSE);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     d = gtk_button_new_with_label(_("Set format"));
     gtk_widget_show(d);
     gtk_widget_add_accelerator (d, "clicked", ag, GDK_KEY_KP_Enter, 0, 
				 (GtkAccelFlags) 0);
     gtk_widget_add_accelerator (d, "clicked", ag, GDK_KEY_Return, 0, 
				 (GtkAccelFlags) 0);
     gtk_container_add(GTK_CONTAINER(c),d);
     g_signal_connect(d,"clicked",G_CALLBACK(other_dialog_ok),rd);
     d = gtk_button_new_with_label(_("Add/Update preset"));
     gtk_widget_show(d);
     gtk_widget_set_sensitive(d,FALSE);
     gtk_widget_get_preferred_size(d,&req,NULL);
     gtk_widget_set_size_request(d,req.width,req.height);
     gtk_container_add(GTK_CONTAINER(c),d);
     g_signal_connect(d,"clicked",G_CALLBACK(other_dialog_addpreset),rd);
     other_dialog.set_button_button = GTK_BUTTON(d);
     other_dialog.set_button_label = GTK_LABEL(gtk_bin_get_child(GTK_BIN(d)));
     d = gtk_button_new_with_label(_("Close"));
     gtk_widget_show(d);
     gtk_widget_add_accelerator (d, "clicked", ag, GDK_KEY_Escape, 0, 
				 (GtkAccelFlags) 0);
     gtk_container_add(GTK_CONTAINER(c),d );
     g_signal_connect_swapped(d,"clicked",G_CALLBACK(gtk_widget_destroy),a);
     gtk_widget_show(a);
     gtk_window_add_accel_group(GTK_WINDOW (a), ag);

     g_signal_connect(other_dialog.preset_list,"selection_changed",
		      G_CALLBACK(other_dialog_select),rd);
     g_signal_connect(other_dialog.name_entry,"changed",
		      G_CALLBACK(other_dialog_name_changed),rd);

     text_list_set_selection(other_dialog.preset_list,item);

     g_signal_connect_object(rd,"destroy",G_CALLBACK(gtk_widget_destroy),
			     other_dialog.wnd,G_CONNECT_SWAPPED);
}

static void update_limit(RecordDialog *rd)
{
     gdouble d;
     if (rd->tf == NULL) return;
     d = rd->limit_seconds;
     d *= (gdouble)(rd->current_format->samplerate);
     d *= (gdouble)(rd->current_format->samplebytes);
     rd->limit_bytes = (off_t)d;
     set_limit_label(rd);
}

static void set_time_limit(GtkButton *button, gpointer user_data)
{
     gdouble f;
     gchar buf[64];
     RecordDialog *rd = RECORD_DIALOG(user_data);
     
     f = parse_time((gchar *)gtk_entry_get_text(rd->limit_entry));

     if (f < 0.0) {
	  popup_error(_("Invalid time value. Time must be specified in the form"
		      " (HH')MM:SS(.mmmm)"));
	  return;
     }
     
     rd->limit_record = TRUE;
     rd->limit_seconds = f;
     get_time_l(1000,(off_t)(f*1000.0+0.5),0,buf);
     gtk_label_set_text(rd->limit_set_label, buf);
     gtk_widget_set_sensitive(GTK_WIDGET(rd->disable_limit_button),TRUE);
     update_limit(rd);
}

static void disable_time_limit(GtkButton *button, gpointer user_data)
{
     RecordDialog *rd = RECORD_DIALOG(user_data);
     rd->limit_record = FALSE;
     gtk_label_set_text(rd->limit_set_label,_("(no limit)"));
     gtk_widget_set_sensitive(GTK_WIDGET(rd->disable_limit_button),FALSE);     
}

static gboolean record_dialog_set_format(RecordDialog *rd)
{
     Dataformat *df;
     GtkWidget *a,*b;
     gint i;
     GtkWidget *child = gtk_bin_get_child(rd->vu_frame);

     /* printf("record_dialog_set_format: %s fresh=%d\n",rf->name,
	rd->format_combo_fresh); */
     input_stop();
     rd->current_format = NULL;
     if (child != NULL)
	  gtk_container_remove(GTK_CONTAINER(rd->vu_frame),child);
     g_free(rd->peak_labels);
     g_free(rd->maxpeak_labels);
     g_free(rd->maxpeak_values);
     g_free(rd->rms_labels);
     g_free(rd->clip_labels);
     g_free(rd->meters);
     rd->peak_labels = NULL;
     rd->maxpeak_labels = NULL;
     rd->maxpeak_values = NULL;
     rd->rms_labels = NULL;
     rd->clip_labels = NULL;
     rd->meters = NULL;
     gtk_label_set_text(rd->status_label,_("Format not selected"));
     gtk_widget_set_sensitive(rd->record_button,FALSE);
     gtk_widget_set_sensitive(rd->reset_button,FALSE);

     df = record_format_combo_get_format(rd->format_combo);
     i = input_select_format(df,FALSE,input_ready_func);
     if (i < 0) {
	  user_error(_("This format is not supported by the input driver!"));
	  return TRUE;
     } else if (i > 0)
	  return TRUE;

     gtk_label_set_text(rd->status_label,_("Ready for recording"));
     record_format_combo_store(rd->format_combo);
     rd->current_format = &(rd->format_combo->stored_selection_format);
     rd->peak_labels = g_malloc(df->channels*sizeof(GtkLabel *));
     rd->maxpeak_labels = g_malloc(df->channels*sizeof(GtkLabel *));
     rd->clip_labels = g_malloc(df->channels*sizeof(GtkLabel *));
     rd->rms_labels = g_malloc(df->channels*sizeof(GtkLabel *));
     rd->meters = g_malloc(df->channels*sizeof(VuMeter *));
     rd->maxpeak_values = g_new0(float,df->channels);
     a = gtk_grid_new();
     gtk_widget_show(a);
     set_margins(a,4,4);
     
     for (i=0; i*2<df->channels; i++) {
	  attach_label(_("Peak: "),a,i*6+2,0);
	  attach_label(_("Peak max: "),a,i*6+3,0);
	  attach_label(_("RMS: "),a,i*6+4,0);
	  attach_label(_("Clipping: "),a,i*6+5,0);	  
     }
     for (i=0; i<df->channels; i++) {
	  b = gtk_label_new(channel_name(i,df->channels));
	  gtk_widget_show(b);
	  gtk_widget_set_halign(b,GTK_ALIGN_CENTER);
	  gtk_grid_attach(GTK_GRID(a),b,(i&1)+1,(i/2)*6+0,1,1);
	  b = vu_meter_new(0.0);
	  rd->meters[i] = VU_METER(b);
	  gtk_widget_set_halign(b,GTK_ALIGN_CENTER);
	  gtk_grid_attach(GTK_GRID(a),b,(i&1)+1,(i/2)*6+1,1,1);
	  rd->peak_labels[i] = attach_label("",a,(i/2)*6+2,(i&1)+1);
	  rd->maxpeak_labels[i] = attach_label("",a,(i/2)*6+3,(i&1)+1);
	  rd->rms_labels[i] = attach_label("",a,(i/2)*6+4,(i&1)+1);
	  rd->clip_labels[i] = attach_label(_("None"),a,(i/2)*6+5,(i&1)+1);
     }

     gtk_grid_set_column_spacing(GTK_GRID(a),5);
     gtk_grid_set_row_spacing(GTK_GRID(a),3);
     gtk_container_add(GTK_CONTAINER(rd->vu_frame),a);

     gtk_widget_set_sensitive(rd->record_button,TRUE);
     gtk_widget_set_sensitive(rd->reset_button,TRUE);

     /* Create a 2 second ring buffer */
     if (rd->databuf != NULL) {
	  ringbuf_free(rd->databuf);
	  g_free(rd->analysis_buf);
	  g_free(rd->analysis_sbuf);
     }
     rd->databuf = ringbuf_new(2*df->samplebytes*df->samplerate);
     /* Do analysis on 0.1 s parts, rounded down to whole frames. */
     rd->analysis_bytes = df->samplebytes * (df->samplerate / 10);
     rd->analysis_samples = df->channels * (df->samplerate / 10);
     rd->analysis_buf = g_malloc(rd->analysis_bytes);
     rd->analysis_sbuf = g_malloc(sizeof(sample_t) * rd->analysis_samples); 

     /* Call process_input manually one time here
      * (required for some sound drivers to start recording) */
     process_input(rd);

     return FALSE;
}

static void check_format_change(RecordDialog *rd)
{
     if (!rd->format_changed)
	  return;

     rd->format_changed = FALSE;
     record_dialog_set_format(rd);
}

static void record_dialog_start(GtkButton *button, gpointer user_data)
{
     RecordDialog *rd = RECORD_DIALOG(user_data);
     GtkRequisition req;
     int i;
     gchar *c;

     if (rd->tf != NULL) {
	  /* This is a hack to prevent the window from resizing when we 
	   * change the button's caption */
	  gtk_widget_get_preferred_size(rd->record_button,&req,NULL);
	  gtk_widget_set_size_request(rd->record_button,req.width,req.height);

	  /* Toggle pause mode */
	  rd->paused = !rd->paused;	  
	  gtk_label_set_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(rd->record_button))),
			     rd->paused?_("Resume recording"):_("Pause recording"));
	  gtk_label_set_text(rd->status_label,rd->paused?
			     translate_strip(N_("RecordStatus|Paused")):
			     translate_strip(N_("RecordStatus|Recording")));
	  return;
     }

     inifile_set_gboolean("limitRecord",rd->limit_record);
     inifile_set_gfloat( "limitSecs",rd->limit_seconds);

     c = record_format_combo_get_preset_name(rd->format_combo);
     inifile_set("lastRecordFormat",c);
     if (c == NULL) {
	  dataformat_save_to_inifile("lastRecordFormat",
				     record_format_combo_get_format
				     (rd->format_combo), TRUE);
     }

     gtk_widget_set_sensitive(GTK_WIDGET(rd->format_combo),FALSE);
     gtk_label_set_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(rd->record_button))),
			_("Pause recording"));
     rd->paused = FALSE;
     gtk_label_set_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(rd->close_button))),
			_("Finish"));
     rd->tf = tempfile_init(rd->current_format,TRUE);
     rd->written_bytes = 0;
     i = input_overrun_count();
     gtk_label_set_text(rd->status_label,
			translate_strip(N_("RecordStatus|Recording")));
     if (i>-1) {
	  rd->overruns_before_start = i;
	  gtk_label_set_text(rd->overruns_title,_("Overruns: "));
     }
     rd->overruns = 0;
     gtk_label_set_text(rd->bytes_text_label,_("Bytes written: "));
     gtk_label_set_text(rd->limit_text_label,_("Auto stop in: "));
     update_limit(rd);
}

static void record_dialog_close(GtkButton *button, gpointer user_data)
{
     record_dialog_stopflag = TRUE;
}

static gboolean record_dialog_delete_event(GtkWidget *widget, GdkEvent *event,
					   gpointer user_data)
{
     record_dialog_stopflag = TRUE;
     return TRUE;
}

static void record_dialog_init(RecordDialog *obj)
{
     GtkWidget *a,*b,*c,*d,*e;
     GtkAccelGroup* ag;
     GtkRequisition req;  
     gchar limitbuf[64];
     gchar *s1;
     GList *dp;
     gboolean complete;
     Dataformat df,*dfp;

     ag = gtk_accel_group_new();

     obj->format_changed = FALSE;
     obj->current_format = NULL;
     obj->databuf = NULL;
     obj->meters = NULL;
     obj->peak_labels = obj->maxpeak_labels = obj->clip_labels = NULL;
     obj->rms_labels = NULL;
     obj->maxpeak_values = NULL;
     obj->tf = NULL;
     obj->written_bytes = 0;
     obj->analysis_buf = NULL;
     obj->analysis_sbuf = NULL;
     obj->limit_record = inifile_get_gboolean("limitRecord",FALSE);
     obj->limit_seconds = inifile_get_gfloat("limitSecs",3600.0);
     if (obj->limit_seconds < 0.0) obj->limit_seconds = 3600.0;
     get_time_l(1000,(off_t)(obj->limit_seconds*1000.0+0.5),0,limitbuf);

     gtk_window_set_title(GTK_WINDOW(obj),_("Record"));
     gtk_window_set_modal(GTK_WINDOW(obj),TRUE);
     gtk_window_set_default_size(GTK_WINDOW(obj),320,400);

     g_signal_connect(obj,"delete_event",
		      G_CALLBACK(record_dialog_delete_event),NULL);



     build_preset_list();
     dp = input_supported_formats(&complete);
     obj->driver_presets = list_object_new_from_list(dp,FALSE);
     g_object_ref_sink(obj->driver_presets);

     /* Add components */
     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
     gtk_widget_show(a);
     set_margins(a,10,10);
     gtk_container_add(GTK_CONTAINER(obj),a);
     b = gtk_frame_new(_("Recording settings"));
     gtk_widget_show(b);
     gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);
     c = gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
     gtk_widget_show(c);
     set_margins(c,5,5);
     gtk_container_add(GTK_CONTAINER(b),c);
     d = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     gtk_widget_show(d);
     gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);
     e = gtk_label_new(_("Sample format: "));
     gtk_widget_show(e);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,FALSE,0);

     e = record_format_combo_new(complete ? list_object_new(FALSE):preset_list,
				 obj->driver_presets, !complete);
     gtk_widget_set_hexpand(e,TRUE);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,TRUE,0);
     obj->format_combo = RECORD_FORMAT_COMBO(e);
     g_signal_connect(e,"format_changed",
		      G_CALLBACK(record_dialog_format_changed),obj);
     g_signal_connect(e,"format_dialog_request",
		      G_CALLBACK(other_format_dialog),obj);

     d = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
     gtk_widget_show(d);
     set_margins(d,0,6);
     gtk_box_pack_start(GTK_BOX(c),d,FALSE,FALSE,0);

     e = gtk_label_new(_("Time limit: "));
     gtk_widget_show(e);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,FALSE,0);
     e = gtk_label_new(_("(no limit)"));
     gtk_widget_show(e);
     obj->limit_set_label = GTK_LABEL(e);
     if (obj->limit_record)
	  gtk_label_set_text(obj->limit_set_label, limitbuf);
     gtk_box_pack_start(GTK_BOX(d),e,FALSE,FALSE,0);

     e = gtk_button_new_with_label(_("Disable"));
     gtk_widget_show(e);
     obj->disable_limit_button = GTK_BUTTON(e);
     gtk_widget_set_sensitive(GTK_WIDGET(e),obj->limit_record);
     g_signal_connect(e,"clicked",G_CALLBACK(disable_time_limit),obj);
     gtk_box_pack_end(GTK_BOX(d),e,FALSE,FALSE,0);
     e = gtk_button_new_with_label(_("Set"));
     gtk_widget_show(e);
     g_signal_connect(e,"clicked",G_CALLBACK(set_time_limit),obj);
     gtk_box_pack_end(GTK_BOX(d),e,FALSE,FALSE,0);
     e = gtk_entry_new();
     gtk_widget_show(e);
     obj->limit_entry = GTK_ENTRY(e);
     gtk_entry_set_text(obj->limit_entry, limitbuf );
     /* Max length = "hhh'mm:ss.mmm" */
     gtk_entry_set_max_length( obj->limit_entry, 14); 
     gtk_box_pack_end(GTK_BOX(d),e,FALSE,FALSE,0);     


     b = gtk_frame_new(_("Input levels"));
     gtk_widget_show(b);
     obj->vu_frame = GTK_BIN(b);
     gtk_widget_set_vexpand(b,TRUE);
     gtk_box_pack_start(GTK_BOX(a),b,FALSE,TRUE,0);
     b = gtk_grid_new();
     gtk_widget_show(b);
     gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);
     attach_label(_("Recording status: "),b,0,0);
     obj->status_label = GTK_LABEL(gtk_label_new(_("Format not selected")));
     gtk_widget_show(GTK_WIDGET(obj->status_label));
     gtk_grid_attach(GTK_GRID(b),GTK_WIDGET(obj->status_label),1,0,3,1);
     gtk_label_set_xalign(obj->status_label,0);
     attach_label(_("Time recorded: "),b,1,0);
     obj->time_label = attach_label(_("N/A"),b,1,1);
     gtk_widget_get_preferred_size(GTK_WIDGET(obj->time_label),&req,NULL);
     /* Stops wobble during recording */
     gtk_widget_set_size_request(GTK_WIDGET(obj->time_label),150,req.height);	

     obj->limit_text_label = attach_label("",b,2,0);
     obj->limit_label = attach_label("",b,2,1);
     obj->bytes_text_label = attach_label("",b,1,2);
     obj->bytes_label = attach_label("",b,1,3);     
     obj->overruns_title = attach_label("",b,2,2);
     obj->overruns_label = attach_label("",b,2,3);
     b = button_row_new();
     /* Some translations have one very long label here */
     gtk_box_set_homogeneous(GTK_BOX(b),FALSE);
     gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);
     c = gtk_button_new_with_label(_("Start recording"));
     gtk_widget_show(c);
     gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_KP_Enter, 0, 
				 (GtkAccelFlags) 0);
     gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_Return, 0, 
				 (GtkAccelFlags) 0);
     gtk_widget_set_sensitive(c,FALSE);
     g_signal_connect(c,"clicked",G_CALLBACK(record_dialog_start),obj);
     obj->record_button = GTK_WIDGET(c);
     gtk_container_add(GTK_CONTAINER(b),c);

     c = gtk_button_new_with_label(_("Reset max peaks"));
     gtk_widget_show(c);
     gtk_widget_set_sensitive(c,FALSE);
     g_signal_connect(c,"clicked", G_CALLBACK(reset_peaks),obj);
     obj->reset_button = GTK_WIDGET(c);
     gtk_container_add(GTK_CONTAINER(b),c);     

     c = gtk_button_new_with_label(_("Launch mixer"));
     gtk_widget_show(c);
     g_signal_connect(c,"clicked",G_CALLBACK(launch_mixer),NULL);
     gtk_container_add(GTK_CONTAINER(b),c);
     c = gtk_button_new_with_label(_("Close"));
     gtk_widget_show(c);
     gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_Escape, 0, 
				 (GtkAccelFlags) 0);
     g_signal_connect(c,"clicked",G_CALLBACK(record_dialog_close),obj);
     gtk_container_add(GTK_CONTAINER(b),c);
     obj->close_button = c;

     gtk_window_add_accel_group(GTK_WINDOW (obj), ag);

     /* Special case: Only one format supported. Choose that format and 
      * make the format combo insensitive */
     if (complete && list_object_get_size(obj->driver_presets)==1) {
	  dfp = (Dataformat *)list_object_get(obj->driver_presets,0);
	  record_format_combo_set_format(obj->format_combo,dfp);
	  gtk_widget_set_sensitive(GTK_WIDGET(obj->format_combo),FALSE);
	  return;
     } 

     /* Set the last used format */
     s1 = inifile_get("lastRecordFormat",NULL);
     if (s1 != NULL) {	  
	  record_format_combo_set_named_preset(obj->format_combo,s1);
     } else {
	  if (dataformat_get_from_inifile("lastRecordFormat",TRUE,&df))
	       record_format_combo_set_format(obj->format_combo,&df);
     }
}

static void record_dialog_dispose(GObject *obj)
{
     RecordDialog *rd = RECORD_DIALOG(obj);
     if (rd->databuf) ringbuf_free(rd->databuf);
     rd->databuf = NULL;
     g_free(rd->analysis_buf);
     rd->analysis_buf = NULL;
     g_free(rd->analysis_sbuf);
     rd->analysis_sbuf = NULL;
     g_free(rd->maxpeak_values);
     rd->maxpeak_values = NULL;
     G_OBJECT_CLASS(record_dialog_parent_class)->dispose(obj);
     if (rd->driver_presets != NULL) {
	  list_object_foreach(rd->driver_presets, (GFunc)g_free, NULL);
	  list_object_clear(rd->driver_presets, FALSE);
	  g_object_unref(rd->driver_presets);
	  rd->driver_presets = NULL;
     }
}

static void record_dialog_class_init(RecordDialogClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = record_dialog_dispose;
}

Chunk *record_dialog_execute(int *noverruns, off_t overrun_locs[10])
{
     RecordDialog *rd;
     Chunk *ds;
     int i;

     rd = RECORD_DIALOG(g_object_new(record_dialog_get_type(),NULL));
     /* Not in init: g_object_new() resets the parent after it */
     set_dialog_parent(GTK_WINDOW(rd));
     record_dialog_stopflag = FALSE;
     current_dialog = rd;
     gtk_widget_show(GTK_WIDGET(rd));
     while (!record_dialog_stopflag) {
	  mainloop();
	  check_format_change(rd); 
     }
     if (rd->tf != NULL) {
	  input_stop_hint();
	  i = 0; /* Just to avoid infinite loops */
	  while (process_input(rd) && i<128) { i++; }
	  input_stop();
	  ds = tempfile_finished(rd->tf);
	  *noverruns = rd->overruns;
	  memcpy(overrun_locs,rd->overrun_locs,10*sizeof(off_t));
	  gtk_widget_destroy(GTK_WIDGET(rd));
	  return ds;
     } else {
	  input_stop();
	  gtk_widget_destroy(GTK_WIDGET(rd));
	  return NULL;
     }
}
