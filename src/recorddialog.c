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

#include "recorddialog.h"
#include "main.h"
#include "inifile.h"
#include "sound.h"
#include "um.h"
#include "formatselector.h"
#include "gettext.h"
#include "efile.h"

G_DEFINE_TYPE(RecordDialog,record_dialog,ADW_TYPE_WINDOW)

static RecordDialog *current_dialog = NULL;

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
	  s1 = g_strconcat("16/2/44100/S/",_("CD Quality"),NULL);
	  s2 = g_strconcat("8/1/8000//",_("Low quality"),NULL);
	  inifile_set("recordFormat1",s1);
	  inifile_set("recordFormat2",s2);
	  g_free(s1);
	  g_free(s2);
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

static void set_clipping(struct record_channel *ch, int clipping)
{
     static gchar *names[] = { N_("No clipping"), N_("Mild clipping"), 
			       N_("Heavy clipping") };
     ch->clipping = clipping;
     gtk_label_set_text(ch->clip_label,_(names[clipping]));
     if (clipping > 0) 
	  gtk_widget_add_css_class(GTK_WIDGET(ch->clip_label),"error");
     else
	  gtk_widget_remove_css_class(GTK_WIDGET(ch->clip_label),"error");
}

static void set_level(GtkLabel *label, const gchar *format, float level)
{
     gchar number[32],buf[64];
     if (level > 0.0) 
	  g_snprintf(number,sizeof(number),"%.1f",20.0*log10(level));
     else
	  strcpy(number,"-\u221e");
     g_snprintf(buf,sizeof(buf),format,number);
     gtk_label_set_text(label,buf);
}

/* Tells screen readers what the labels show */
static void describe_levels(struct record_channel *ch)
{
     g_autofree gchar *c = g_strjoin
	  (", ",gtk_label_get_text(ch->peak_label),
	   gtk_label_get_text(ch->maxpeak_label),
	   gtk_label_get_text(ch->rms_label),
	   gtk_label_get_text(ch->clip_label),NULL);
     vu_meter_describe(ch->meter,c);
}

static void reset_peaks(RecordDialog *rd)
{
     int i;
     for (i=0; i<rd->current_format->channels; i++) {
	  rd->channels[i].maxpeak = 0.0;
	  set_clipping(&(rd->channels[i]),0);
     }
}

/* Reads the time limit from the widgets. Returns TRUE if it can't be used. A
 * recording then keeps the limit it has. */
static gboolean update_limit(RecordDialog *rd)
{
     gdouble f,d;
     gchar buf[64];
     g_autofree gchar *c = NULL;
     gboolean bad = FALSE, enabled;
     off_t bytes;
     enabled = adw_expander_row_get_enable_expansion(rd->limit_row);
     f = parse_time((gchar *)gtk_editable_get_text
		    (GTK_EDITABLE(rd->limit_entry)));
     if (f > 1e9) f = -1.0; /* About 31 years. get_time() could overflow */
     if (!enabled)
	  c = g_strdup(_("No limit"));
     else if (f <= 0.0) {
	  c = g_strdup(_("Not used. Enter a time such as 5:00 or 1'30:00."));
	  bad = TRUE;
     } else {
	  if (rd->tf != NULL) {
	       d = f * (gdouble)(rd->current_format->samplerate) *
		    (gdouble)(rd->current_format->samplebytes);
	       bytes = (off_t)MIN(d,(gdouble)(G_MAXINT64/2));
	       bad = bytes <= rd->written_bytes;
	       if (!bad) rd->limit_bytes = bytes;
	  }
	  get_time_l(1000,(off_t)(f*1000.0+0.5),0,buf);
	  c = bad ? g_strdup(_("Not used. The recording is longer already.")) :
	       g_strdup_printf(_("Stops after %s"),buf);
     }
     if (!bad || rd->tf == NULL) rd->limit_record = enabled && !bad;
     if (f > 0.0) rd->limit_seconds = f;
     adw_expander_row_set_subtitle(rd->limit_row,c);
     if (bad) gtk_widget_add_css_class(GTK_WIDGET(rd->limit_entry),"error");
     else gtk_widget_remove_css_class(GTK_WIDGET(rd->limit_entry),"error");
     return bad;
}

static void limit_left(RecordDialog *rd)
{
     GtkWidget *w = gtk_root_get_focus(GTK_ROOT(rd));
     /* The user may only have changed to another window */
     if (w != NULL && gtk_widget_is_ancestor(w,GTK_WIDGET(rd->limit_entry)))
	  return;
     update_limit(rd);
     /* The row takes this for the end of the edit */
     adw_entry_row_set_show_apply_button(rd->limit_entry,FALSE);
     adw_entry_row_set_show_apply_button(rd->limit_entry,TRUE);
}

static void show_progress(RecordDialog *rd)
{
     gchar buf[64];
     off_t samples = rd->written_bytes / rd->current_format->samplebytes;
     g_autoptr(GString) s = g_string_new(NULL);
     g_autofree gchar *size = g_format_size(rd->written_bytes);
     g_autofree gchar *c = NULL;
     get_time(rd->current_format->samplerate,samples,0,buf,default_time_mode);
     gtk_label_set_text(rd->time_label,buf);
     g_string_append(s,size);
     if (rd->limit_record) {
	  get_time_s(rd->current_format->samplerate,
		     (rd->limit_bytes-rd->written_bytes) /
		     rd->current_format->samplebytes,0,buf);
	  g_string_append(s," \u00b7 ");
	  g_string_append_printf(s,_("Stops in %s"),buf);
     }
     if (input_overrun_count() >= 0 && rd->overruns == 0) {
	  g_string_append(s," \u00b7 ");
	  g_string_append(s,_("No overruns"));
     }
     gtk_label_set_text(rd->info_label,s->str);
     if (rd->overruns > 0) {
	  c = g_strdup_printf(_("Overruns: %d (parts of the sound are missing)"),
			      rd->overruns);
	  gtk_label_set_text(rd->overruns_label,c);
	  gtk_widget_set_visible(GTK_WIDGET(rd->overruns_label),TRUE);
     }
     samples /= rd->current_format->samplerate;
     if (samples == rd->shown_seconds) return;
     rd->shown_seconds = samples;
     get_time_s(1,samples,0,buf);
     /* The taskbar shows the time. gtk_window_set_title() would make screen 
      * readers say it every second. */
     gdk_toplevel_set_title(GDK_TOPLEVEL(gtk_native_get_surface(GTK_NATIVE(rd))),
			    buf);
}

static void write_failed(RecordDialog *rd)
{
     rd->stopping = TRUE;
     /* Don't try to write the rest, it would only fail again */
     rd->paused = TRUE;
}

static gboolean process_input(RecordDialog *rd)
{
     gint64 time = g_get_monotonic_time();
     gboolean describe;
     guint32 x,y;
     gchar buf[4096]; 
     guint c,d,e,n;
     sample_t peak,*sp,*sq,s,pmax;
     gdouble rms,avg; /* A float sum is too inexact for the RMS of a constant */
     guint32 clip_amount,clip_size;
     int i,clipping;
     struct record_channel *ch;
     gboolean finish_mode = rd->stopping;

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
		    write_failed(rd);
		    return FALSE;
	       }
	       rd->written_bytes += y;
	       if ( (rd->limit_record) && 
		    (rd->written_bytes >= rd->limit_bytes) ) {
		    rd->stopping = TRUE;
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
	       write_failed(rd);
	       return FALSE;
	  }
	  rd->written_bytes += y;
	  if ( (rd->limit_record) && (rd->written_bytes >= rd->limit_bytes) )
	       rd->stopping = TRUE;
     }
     convert_array(rd->analysis_buf,rd->current_format,
		   rd->analysis_sbuf,&dataformat_sample_t,
		   rd->analysis_samples, DITHER_NONE, NULL);
     /* Screen readers don't need 10 levels per second */
     describe = time >= rd->describe_time;
     if (describe) rd->describe_time = time + G_USEC_PER_SEC;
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
	  ch = &(rd->channels[c]);
	  ch->maxpeak = MAX(ch->maxpeak,(float)peak);
	  vu_meter_set_value(ch->meter,(float)peak,ch->maxpeak);
	  set_level(ch->peak_label,_("Peak %s dB"),(float)peak);
	  set_level(ch->maxpeak_label,_("Highest %s dB"),ch->maxpeak);
	  set_level(ch->rms_label,_("RMS %s dB"),(float)rms);
	  /* This probably needs some tweaking but has to do for now. */
	  if (clip_amount == 0) 
	       clipping = 0;
	  else if (((float)clip_size)/((float)clip_amount) < 2.0
		   || (clip_size < rd->analysis_samples / (d * 100)))
	       clipping = 1;
	  else 
	       clipping = 2;
	  if (clipping > ch->clipping) set_clipping(ch,clipping);
	  if (describe) describe_levels(ch);
     }
     if (rd->tf) {
	  i = input_overrun_count();
	  if (i>=0) {
	       i -= rd->overruns_before_start;
	       while (i > rd->overruns) {
		    if (rd->overruns < 10)
			 rd->overrun_locs[rd->overruns] = rd->written_bytes;
		    rd->overruns++;
	       }
	  }
	  show_progress(rd);
     }
     return TRUE;
}

static gboolean close_stopped(gpointer user_data)
{
     gtk_window_destroy(GTK_WINDOW(user_data));
     g_object_unref(user_data);
     return FALSE;
}

void input_ready_func(void)
{
     RecordDialog *rd = current_dialog;
     if (rd->stopping) return;
     /* A message must come after the window has closed, which would close it too */
     efile_hold_errors();
     process_input(rd);
     /* The driver can't be stopped in its own callback */
     if (rd->stopping) g_idle_add(close_stopped,g_object_ref(rd));
     efile_release_errors();
}

/* ---- Custom format ---- */

G_DECLARE_FINAL_TYPE(CustomFormatDialog,custom_format_dialog,CUSTOM_FORMAT,
		     DIALOG,AdwDialog)

struct _CustomFormatDialog {
     AdwDialog dialog;
     RecordFormatCombo *format_combo;
     AdwToastOverlay *toasts;
     AdwComboRow *presets; /* None and the names in the order of preset_list */
     FormatSelector *format;
     AdwEntryRow *name;
     GtkWidget *save_row;
};

G_DEFINE_FINAL_TYPE(CustomFormatDialog,custom_format_dialog,ADW_TYPE_DIALOG)

/* Returns NULL if there is no name */
static gchar *custom_format_get_name(CustomFormatDialog *cd)
{
     gchar *c = g_strdup(gtk_editable_get_text(GTK_EDITABLE(cd->name)));
     g_strstrip(c);
     if (*c == 0) g_clear_pointer(&c,g_free);
     return c;
}

static int find_preset(const gchar *name)
{
     GList *l;
     int i = 0;
     for (l=preset_list->list; l!=NULL && name!=NULL; l=l->next, i++)
	  if (!strcmp(((RecordFormat *)l->data)->name,name)) return i;
     return -1;
}

static void custom_format_use(CustomFormatDialog *cd)
{
     RecordFormatCombo *rfc = cd->format_combo;
     Dataformat df;
     g_autofree gchar *c = NULL;

     if (format_selector_check(cd->format)) return;
     format_selector_get(cd->format,&df);
     c = custom_format_get_name(cd);

     /* If the driver doesn't accept the format, the message comes after this */
     adw_dialog_close(ADW_DIALOG(cd));
     if (c != NULL && compare_preset(c,&df))
	  record_format_combo_set_named_preset(rfc,c);
     else
	  record_format_combo_set_format(rfc,&df);
}

static void custom_format_name_changed(CustomFormatDialog *cd)
{
     g_autofree gchar *c = custom_format_get_name(cd);
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(cd->save_row),
				   find_preset(c) < 0 ? _("Add Preset") :
				   _("Update Preset"));
     gtk_widget_set_sensitive(cd->save_row,c != NULL);
}

static void custom_format_preset_chosen(AdwComboRow *row, GParamSpec *pspec, 
					CustomFormatDialog *cd)
{
     guint i = adw_combo_row_get_selected(row);
     RecordFormat *rf;
     if (i == 0) return;
     rf = list_object_get(preset_list,i-1);
     format_selector_set(cd->format,&(rf->fmt));
     gtk_editable_set_text(GTK_EDITABLE(cd->name),rf->name);
}

static void custom_format_save(CustomFormatDialog *cd)
{
     g_autofree gchar *name = custom_format_get_name(cd);
     GtkStringList *l = GTK_STRING_LIST(adw_combo_row_get_model(cd->presets));
     Dataformat df;
     gboolean new = find_preset(name) < 0;

     if (format_selector_check(cd->format)) return;
     format_selector_get(cd->format,&df);
     set_preset(name,&df);

     g_signal_handlers_block_by_func(cd->presets,custom_format_preset_chosen,cd);
     if (new) gtk_string_list_append(l,name);
     adw_combo_row_set_selected(cd->presets,find_preset(name)+1);
     g_signal_handlers_unblock_by_func(cd->presets,custom_format_preset_chosen,
				       cd);
     custom_format_name_changed(cd);
     adw_toast_overlay_add_toast(cd->toasts,adw_toast_new
				 (new ? _("Preset added") : _("Preset updated")));
}

static void custom_format_dialog_dispose(GObject *obj)
{
     gtk_widget_dispose_template(GTK_WIDGET(obj),custom_format_dialog_get_type());
     G_OBJECT_CLASS(custom_format_dialog_parent_class)->dispose(obj);
}

static void custom_format_dialog_class_init(CustomFormatDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = custom_format_dialog_dispose;
     g_type_ensure(format_selector_get_type());
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/customformatdialog.ui");
     gtk_widget_class_bind_template_child(wc,CustomFormatDialog,toasts);
     gtk_widget_class_bind_template_child(wc,CustomFormatDialog,presets);
     gtk_widget_class_bind_template_child(wc,CustomFormatDialog,format);
     gtk_widget_class_bind_template_child(wc,CustomFormatDialog,name);
     gtk_widget_class_bind_template_child(wc,CustomFormatDialog,save_row);
     gtk_widget_class_bind_template_callback(wc,adw_dialog_close);
     gtk_widget_class_bind_template_callback(wc,custom_format_use);
     gtk_widget_class_bind_template_callback(wc,custom_format_name_changed);
     gtk_widget_class_bind_template_callback(wc,custom_format_save);
}

static void custom_format_dialog_init(CustomFormatDialog *cd)
{
     gtk_widget_init_template(GTK_WIDGET(cd));
}

static void custom_format_dialog_open(RecordFormatCombo *rfc, RecordDialog *rd)
{
     CustomFormatDialog *cd = g_object_new(custom_format_dialog_get_type(),NULL);
     GtkStringList *names = gtk_string_list_new(NULL);
     GList *l;
     int i = find_preset(record_format_combo_get_preset_name(rfc));

     cd->format_combo = rfc;
     gtk_string_list_append(names,_("None"));
     for (l=preset_list->list; l!=NULL; l=l->next)
	  gtk_string_list_append(names,((RecordFormat *)l->data)->name);
     adw_combo_row_set_model(cd->presets,G_LIST_MODEL(names));
     g_object_unref(names);
     adw_combo_row_set_selected(cd->presets,i+1);
     g_signal_connect(cd->presets,"notify::selected",
		      G_CALLBACK(custom_format_preset_chosen),cd);
     if (rfc->current_selection_type != 0)
	  format_selector_set(cd->format,record_format_combo_get_format(rfc));
     if (i >= 0)
	  gtk_editable_set_text(GTK_EDITABLE(cd->name),
				record_format_combo_get_preset_name(rfc));
     adw_dialog_present(ADW_DIALOG(cd),GTK_WIDGET(rd));
}

/* ---- */

/* Shows what the buttons do now */
static void update_buttons(RecordDialog *rd)
{
     gboolean started = rd->tf != NULL, recording = started && !rd->paused;
     adw_button_content_set_label(rd->record_content,recording ? _("_Pause") :
				  started ? _("_Resume") : _("_Record"));
     adw_button_content_set_icon_name(rd->record_content,recording ? 
				      "media-playback-pause-symbolic" :
				      "media-record-symbolic");
     gtk_widget_set_sensitive(rd->record_button,rd->current_format != NULL);
     gtk_widget_set_sensitive(rd->finish_button,started);
     gtk_widget_add_css_class(started ? rd->finish_button : rd->record_button,
			      "suggested-action");
     gtk_widget_remove_css_class(started ? rd->record_button : 
				 rd->finish_button,"suggested-action");
     if (recording) 
	  gtk_widget_add_css_class(GTK_WIDGET(rd->status_label),"error");
     else
	  gtk_widget_remove_css_class(GTK_WIDGET(rd->status_label),"error");
}

static void set_status(RecordDialog *rd, const gchar *text)
{
     gtk_label_set_text(rd->status_label,text);
     gtk_accessible_announce(GTK_ACCESSIBLE(rd),text,
			     GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_MEDIUM);
}

static GtkLabel *meter_label(GtkWidget *box)
{
     /* Screen readers get the text from the meter, less often */
     GtkWidget *l = g_object_new(GTK_TYPE_LABEL,"accessible-role",
				 GTK_ACCESSIBLE_ROLE_PRESENTATION,NULL);
     gtk_label_set_xalign(GTK_LABEL(l),0);
     gtk_label_set_width_chars(GTK_LABEL(l),14); /* Keeps the next one in place */
     gtk_widget_add_css_class(l,"caption");
     gtk_widget_add_css_class(l,"numbers");
     adw_wrap_box_append(ADW_WRAP_BOX(box),l);
     return GTK_LABEL(l);
}

static GtkWidget *channel_new(struct record_channel *ch, const gchar *name)
{
     GtkWidget *a,*b,*l;
     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
     b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
     gtk_box_append(GTK_BOX(a),b);
     l = gtk_label_new(name);
     gtk_widget_add_css_class(l,"heading");
     gtk_box_append(GTK_BOX(b),l);
     l = gtk_label_new(NULL);
     gtk_widget_add_css_class(l,"caption");
     gtk_widget_set_hexpand(l,TRUE);
     gtk_widget_set_halign(l,GTK_ALIGN_END);
     gtk_box_append(GTK_BOX(b),l);
     ch->clip_label = GTK_LABEL(l);
     ch->meter = VU_METER(vu_meter_new());
     gtk_accessible_update_property(GTK_ACCESSIBLE(ch->meter),
				    GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
     gtk_box_append(GTK_BOX(a),GTK_WIDGET(ch->meter));
     b = adw_wrap_box_new();
     adw_wrap_box_set_child_spacing(ADW_WRAP_BOX(b),6);
     gtk_box_append(GTK_BOX(a),b);
     ch->peak_label = meter_label(b);
     ch->maxpeak_label = meter_label(b);
     ch->rms_label = meter_label(b);
     set_clipping(ch,0);
     return a;
}

static void record_dialog_set_format(RecordDialog *rd)
{
     Dataformat *df;
     GtkWidget *box;
     gint i;

     /* printf("record_dialog_set_format: %s fresh=%d\n",rf->name,
	rd->format_combo_fresh); */
     input_stop();
     rd->current_format = NULL;
     gtk_widget_set_visible(rd->levels,FALSE);
     adw_bin_set_child(rd->meters,NULL);
     g_clear_pointer(&rd->channels,g_free);
     update_buttons(rd);

     df = record_format_combo_get_format(rd->format_combo);
     i = input_select_format(df,FALSE,input_ready_func);
     if (i != 0) {
	  set_status(rd,_("Recording isn't possible now. Choose another format, "
			  "or check the sound driver in Preferences."));
	  if (i < 0)
	       tell_user(rd,_("This format is not supported by the input "
			      "driver!"));
	  return;
     }

     record_format_combo_store(rd->format_combo);
     rd->current_format = &(rd->format_combo->stored_selection_format);
     rd->channels = g_new0(struct record_channel,df->channels);
     box = gtk_box_new(GTK_ORIENTATION_VERTICAL,18);
     set_margins(box,12,12);
     for (i=0; i<df->channels; i++)
	  gtk_box_append(GTK_BOX(box),
			 channel_new(&(rd->channels[i]),
				     channel_name(i,df->channels)));
     adw_bin_set_child(rd->meters,box);
     gtk_widget_set_visible(rd->levels,TRUE);
     set_status(rd,_("Ready for recording"));
     update_buttons(rd);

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
}

static void record_dialog_format_changed(RecordFormatCombo *combo, gpointer user_data)
{
     record_dialog_set_format(RECORD_DIALOG(user_data));
}

static void record_dialog_start(RecordDialog *rd)
{
     int i;
     gchar *c;

     if (rd->tf != NULL) {
	  /* Toggle pause mode */
	  rd->paused = !rd->paused;	  
	  set_status(rd,rd->paused?
		     translate_strip(N_("RecordStatus|Paused")):
		     translate_strip(N_("RecordStatus|Recording")));
	  update_buttons(rd);
	  return;
     }

     if (update_limit(rd)) {
	  tell_user(rd,_("Invalid time value. Time must be specified in the form"
		      " (HH')MM:SS(.mmmm)"));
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

     /* An insensitive row would lose the focus */
     gtk_widget_grab_focus(rd->record_button);
     adw_preferences_page_scroll_to_top(rd->page); /* Show the time */
     gtk_widget_set_sensitive(GTK_WIDGET(rd->format_combo),FALSE);
     rd->paused = FALSE;
     rd->tf = tempfile_init(rd->current_format,TRUE);
     rd->written_bytes = 0;
     rd->shown_seconds = -1;
     i = input_overrun_count();
     if (i>-1) rd->overruns_before_start = i;
     rd->overruns = 0;
     update_limit(rd); /* Now in bytes */
     set_status(rd,translate_strip(N_("RecordStatus|Recording")));
     update_buttons(rd);
     show_progress(rd);
}

static void close_answered(int answer, gpointer user_data)
{
     RecordDialog *rd = RECORD_DIALOG(user_data);
     /* The recording may have reached the time limit */
     if (rd == current_dialog && answer != MR_CANCEL) {
	  rd->discard = (answer == MR_NO);
	  gtk_window_destroy(GTK_WINDOW(rd));
     }
     g_object_unref(rd);
}

static gboolean record_dialog_close_request(GtkWindow *window)
{
     RecordDialog *rd = RECORD_DIALOG(window);
     AdwAlertDialog *d;
     if (rd->tf == NULL || rd->stopping)
	  return GTK_WINDOW_CLASS(record_dialog_parent_class)->
	       close_request(window);
     d = ask_user(window,UM_YESNOCANCEL,_("Keep the Recording?"),rd->paused ?
		  _("If you keep it, you can listen to it and save it. A discarded "
		    "recording is lost.") :
		  _("If you keep it, you can listen to it and save it. A discarded "
		    "recording is lost. Until you choose, the recording goes "
		    "on."),
		  NULL,NULL,close_answered,g_object_ref(rd));
     adw_alert_dialog_set_response_label(d,"yes",_("_Keep"));
     adw_alert_dialog_set_response_appearance(d,"yes",ADW_RESPONSE_SUGGESTED);
     adw_alert_dialog_set_response_label(d,"no",_("_Discard"));
     adw_alert_dialog_set_response_appearance(d,"no",ADW_RESPONSE_DESTRUCTIVE);
     adw_alert_dialog_set_response_label(d,"cancel",_("_Go Back"));
     return TRUE;
}

static void record_dialog_init(RecordDialog *obj)
{
     gchar buf[64];
     gchar *s1;
     GList *dp;
     gboolean complete;
     Dataformat df,*dfp;

     gtk_widget_init_template(GTK_WIDGET(obj));

     obj->limit_seconds = inifile_get_gfloat("limitSecs",3600.0);
     if (obj->limit_seconds <= 0.0) obj->limit_seconds = 3600.0;
     get_time_l(1000,(off_t)(obj->limit_seconds*1000.0+0.5),0,buf);
     gtk_editable_set_text(GTK_EDITABLE(obj->limit_entry),buf);
     adw_expander_row_set_enable_expansion
	  (obj->limit_row,inifile_get_gboolean("limitRecord",FALSE));
     adw_expander_row_set_expanded(obj->limit_row,FALSE);
     update_limit(obj);

     get_time(44100,0,0,buf,default_time_mode);
     gtk_label_set_text(obj->time_label,buf);
     set_status(obj,_("Choose a sample format"));
     update_buttons(obj);

     build_preset_list();
     dp = input_supported_formats(&complete);
     obj->driver_presets = list_object_new_from_list(dp,FALSE);
     g_object_ref_sink(obj->driver_presets);
     record_format_combo_setup(obj->format_combo,
			       complete ? list_object_new(FALSE):preset_list,
			       obj->driver_presets,!complete);
     g_signal_connect(obj->format_combo,"format_dialog_request",
		      G_CALLBACK(custom_format_dialog_open),obj);

     /* Special case: Only one format supported. Choose that format. */
     if (complete && list_object_get_size(obj->driver_presets)==1) {
	  dfp = (Dataformat *)list_object_get(obj->driver_presets,0);
	  record_format_combo_set_format(obj->format_combo,dfp);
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
     g_clear_pointer(&rd->channels,g_free);
     gtk_widget_dispose_template(GTK_WIDGET(obj),record_dialog_get_type());
     G_OBJECT_CLASS(record_dialog_parent_class)->dispose(obj);
     if (rd->driver_presets != NULL) {
	  list_object_foreach(rd->driver_presets, (GFunc)g_free, NULL);
	  list_object_clear(rd->driver_presets, FALSE);
	  g_object_unref(rd->driver_presets);
	  rd->driver_presets = NULL;
     }
}

#define BIND(field) \
     gtk_widget_class_bind_template_child(wc,RecordDialog,field)

static void record_dialog_class_init(RecordDialogClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = record_dialog_dispose;
     GTK_WINDOW_CLASS(klass)->close_request = record_dialog_close_request;
     g_type_ensure(record_format_combo_get_type());
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/recorddialog.ui");
     BIND(format_combo);
     BIND(status_label);
     BIND(time_label);
     BIND(info_label);
     BIND(overruns_label);
     BIND(record_button);
     BIND(finish_button);
     BIND(record_content);
     BIND(page);
     BIND(levels);
     BIND(meters);
     BIND(limit_row);
     BIND(limit_entry);
     gtk_widget_class_bind_template_callback(wc,launch_mixer);
     gtk_widget_class_bind_template_callback(wc,reset_peaks);
     gtk_widget_class_bind_template_callback(wc,update_limit);
     gtk_widget_class_bind_template_callback(wc,limit_left);
     gtk_widget_class_bind_template_callback(wc,record_dialog_start);
     gtk_widget_class_bind_template_callback(wc,gtk_window_destroy);
}

void record_dialog_open(RecordingDone done, gpointer user_data)
{
     RecordDialog *rd;

     if (current_dialog != NULL) {
	  done(NULL,0,NULL,user_data);
	  return;
     }
     /* The program must not end before the recording is done */
     rd = RECORD_DIALOG(g_object_new(record_dialog_get_type(),"application",
				     g_application_get_default(),NULL));
     rd->done = done;
     rd->user_data = user_data;
     /* Not in init: g_object_new() resets the parent after it */
     set_dialog_parent(GTK_WINDOW(rd));
     current_dialog = rd;
     gtk_window_present(GTK_WINDOW(rd));
     g_signal_connect(rd->format_combo,"format_changed",
		      G_CALLBACK(record_dialog_format_changed),rd);
     /* Start with the last used format, if there is one */
     if (rd->format_combo->current_selection_type != 0)
	  record_dialog_format_changed(NULL,rd);
}

void record_dialog_finish(RecordDialog *rd)
{
     Chunk *c = NULL;
     int i = 0; /* Just to avoid infinite loops */

     rd->stopping = TRUE;
     if (rd->tf != NULL && !rd->discard) {
	  input_stop_hint();
	  while (process_input(rd) && i<128) { i++; }
     }
     input_stop();
     current_dialog = NULL;
     if (rd->discard) tempfile_abort(rd->tf);
     else if (rd->tf != NULL) c = tempfile_finished(rd->tf);
     rd->done(c,rd->overruns,rd->overrun_locs,rd->user_data);
}

void record_dialog_close(void)
{
     if (current_dialog != NULL) gtk_window_destroy(GTK_WINDOW(current_dialog));
}
