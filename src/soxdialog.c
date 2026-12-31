/*
 * Copyright (C) 2003 2004 2005 2006 2007 2009 2012, Magnus Hjorth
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

#include <string.h>
#include <gtk/gtk.h>

#include "main.h"
#include "soxdialog.h"
#include "sox.h"
#include "efile.h"
#include "pipe.h"
#include "effectbrowser.h"
#include "inifile.h"
#include "um.h"
#include "gettext.h"

G_DEFINE_TYPE(SoxDialog,sox_dialog,effect_dialog_get_type())

static gchar *supported_effect_names[] = { 
     N_("Echo"),
     N_("Echo sequence"),
     N_("Reverb"),
     N_("Chorus"),
     N_("Flanger"),
     N_("Phaser"),
     N_("Compress/Expand"),
     N_("Pitch adjust"),
     N_("Time stretch"),
     N_("DC Shift"),
     N_("Masking noise"),
     N_("Reverse"),
     N_("Earwax"),
     N_("Vibro"),
     N_("Lowpass filter (single-pole)"),
     N_("Highpass filter (single-pole)"),
     N_("Bandpass filter"),
     N_("Butterworth lowpass filter"),
     N_("Butterworth highpass filter"),
     N_("Butterworth bandpass filter"),
     N_("Butterworth bandreject filter"),
     N_("Sinc-windowed filter"),
     NULL 
};

#define COMPAND_LINES 6

/* Returns the effect with its arguments and saves the settings */
static gchar *sox_dialog_get_effect(EffectDialog *ed)
{
     SoxDialog *sd = SOX_DIALOG(ed);
     gchar fmt_buf[45];
     gchar cmd_buf[512],*c=cmd_buf;
     gchar *t1,*t2;
     gfloat f;
     guint i,j;
     gint idx,low,high,length;
     gboolean b;

     if (!strcmp(ed->effect_name,"flanger") && sox_version >= 1300) {
	  /* SoX 13 replaced the gain-in, gain-out, delay and decay arguments.
	   * The new effect divides its output by gain-in+decay, the vol effect
	   * restores the level. */
	  inifile_set_gfloat("sox_flanger_gain",spin_get_float(sd->fb1));
	  f = spin_get_float(sd->fba[1][0]);
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),
		     "flanger 0 %f 0 %f %f %s 0 vol %f",
		     spin_get_float(sd->fba[0][0]),
		     100.0*f/spin_get_float(sd->fb1),spin_get_float(sd->fba[2][0]),
		     combo_selected_index(sd->ca[0])==0?"sine":"triangle",
		     spin_get_float(sd->fb1)+f);
     } else if (!strcmp(ed->effect_name,"echo") || 
	 !strcmp(ed->effect_name,"echos") ||
	 !strcmp(ed->effect_name,"reverb") || 
	 !strcmp(ed->effect_name,"chorus") || 
	 !strcmp(ed->effect_name,"flanger") || 
	 !strcmp(ed->effect_name,"phaser")) {
	  g_snprintf(fmt_buf,sizeof(fmt_buf),"sox_%s_gain",ed->effect_name);
	  inifile_set_gfloat(fmt_buf,spin_get_float(sd->fb1));
	  if (!strcmp(ed->effect_name,"reverb")) {
	       f = spin_get_float(sd->fb2);
	       inifile_set_gfloat("sox_reverb_rtime",f);
	  } else
	       f = 1.0;
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"%s %f %f",ed->effect_name,
		     spin_get_float(sd->fb1),f);
	  for (i=0; i<sd->i1; i++) {
	       if (spin_get_float(sd->fba[0][i]) > 0.0) {
		    for (j=0; j<4; j++) 
			 if (sd->fba[j] != NULL) {
			      c = strchr(c,0);
			      g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf)," %f",
					 spin_get_float(sd->fba[j][i]));
			 }
		    if (sd->ca != NULL) {
			 c = strchr(c,0);
			 idx = combo_selected_index(sd->ca[i]);
			 if (idx == 0) strcpy(c," -s");
			 else strcpy(c," -t");
		    }
	       }
	  }
     } else if (!strcmp(ed->effect_name,"lowp") || 
	      !strcmp(ed->effect_name,"highp") ||
	      !strcmp(ed->effect_name,"highp") || 
	      !strcmp(ed->effect_name,"band") ||
	      !strcmp(ed->effect_name,"lowpass") || 
	      !strcmp(ed->effect_name,"highpass") || 
	      !strcmp(ed->effect_name,"bandpass") ||
	      !strcmp(ed->effect_name,"bandreject")) {
	  g_snprintf(fmt_buf,sizeof(fmt_buf),"sox_%s_freq",ed->effect_name);
	  inifile_set_gfloat(fmt_buf,spin_get_float(sd->fb1));
	  if (sd->fb2 != NULL) {
	       g_snprintf(fmt_buf,sizeof(fmt_buf),"sox_%s_width",
			  ed->effect_name);
	       inifile_set_gfloat(fmt_buf,spin_get_float(sd->fb2));
	  }
	  if (sd->tb1 != NULL)
	       inifile_set_gboolean("sox_band_noisemode",
				    gtk_check_button_get_active(sd->tb1));
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"%s %s %f",
		     ed->effect_name,
		     (sd->tb1!=NULL && gtk_check_button_get_active(sd->tb1))?
		     "-n":"",spin_get_float(sd->fb1));
	  if (sd->fb2 != NULL) {
	       c = strchr(c,0);
	       g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf)," %f",
			  spin_get_float(sd->fb2));
	  }
     } else if (!strcmp(ed->effect_name,"filter")) {
	  inifile_set_guint32("sox_filter_type",sd->i1);
	  low = gtk_spin_button_get_value(sd->ib1);
	  high = gtk_spin_button_get_value(sd->ib2);
	  length = gtk_spin_button_get_value(sd->ib3);
	  inifile_set_guint32("sox_filter_low",low);
	  inifile_set_guint32("sox_filter_high",high);
	  inifile_set_guint32("sox_filter_length",length);
	  inifile_set_gfloat("sox_filter_beta",spin_get_float(sd->fb1));
	  if (sd->i1 == 0) 
	       g_snprintf(fmt_buf,sizeof(fmt_buf),"-%d",high);
	  else if (sd->i1 == 1)
	       g_snprintf(fmt_buf,sizeof(fmt_buf),"%d-",low);
	  else
	       g_snprintf(fmt_buf,sizeof(fmt_buf),"%d-%d",low,high);
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"filter %s %d %f",fmt_buf,
		     length,spin_get_float(sd->fb1));
     } else if (!strcmp(ed->effect_name,"compand")) {
	  inifile_set_gfloat("sox_compand_attack",spin_get_float(sd->fb1));
	  inifile_set_gfloat("sox_compand_decay",spin_get_float(sd->fb2));
	  inifile_set_gfloat("sox_compand_gain",spin_get_float(sd->fb3));
	  inifile_set_gfloat("sox_compand_startvol",spin_get_float(sd->fb4));
	  inifile_set_gfloat("sox_compand_delay",spin_get_float(sd->fb5));
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"compand %f,%f ",
		     spin_get_float(sd->fb1),spin_get_float(sd->fb2));
	  for (i=0; i<COMPAND_LINES; i++) {
	       c = strchr(c,0);
	       g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),(i>0)?",%f,%f":"%f,%f",
			  spin_get_float(sd->fba[0][i]),
			  spin_get_float(sd->fba[1][i]));
	       if (spin_get_float(sd->fba[0][i]) >= 0.0) break;
	  }
	  c = strchr(c,0);
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf)," %f %f %f",
		     spin_get_float(sd->fb3),spin_get_float(sd->fb4),
		     spin_get_float(sd->fb5));
     } else if (!strcmp(ed->effect_name,"dcshift")) {
	  b = gtk_check_button_get_active(sd->tb1);
	  inifile_set_gfloat("sox_dcshift_amount",spin_get_float(sd->fb1));
	  inifile_set_gboolean("sox_dcshift_limiter",b);
	  if (b) inifile_set_gfloat("sox_dcshift_gain",spin_get_float(sd->fb2));
	  if (b) 
	       g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"dcshift %f %f",
			  spin_get_float(sd->fb1),spin_get_float(sd->fb2));
	  else 
	       g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"dcshift %f",
			  spin_get_float(sd->fb1));
     } else if (!strcmp(ed->effect_name,"pitch")) {
	  inifile_set_gfloat("sox_pitch_amount",spin_get_float(sd->fb1));
	  inifile_set_gfloat("sox_pitch_width",spin_get_float(sd->fb2));
	  if (sox_version >= 1402) {
	       /* This effect was rewritten in SoX 14.2 and has no interpolation
		* and fade arguments. */
	       g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"pitch %f %f",
			  spin_get_float(sd->fb1),spin_get_float(sd->fb2));
	  } else {
	       t1 = combo_selected_string(sd->c1);
	       t2 = combo_selected_string(sd->c2);
	       g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"pitch %f %f %s %s",
			  spin_get_float(sd->fb1),spin_get_float(sd->fb2),t1,t2);
	       g_free(t1);
	       g_free(t2);
	       while (*c) { *c = g_ascii_tolower(*c); c++; }
	  }
     } else if (!strcmp(ed->effect_name,"stretch")) {
	  inifile_set_gfloat("sox_stretch_factor",spin_get_float(sd->fb1));
	  inifile_set_gfloat("sox_stretch_window",spin_get_float(sd->fb2));
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"stretch %f %f",
		     spin_get_float(sd->fb1),spin_get_float(sd->fb2));	  
     } else if (!strcmp(ed->effect_name,"vibro")) {
	  inifile_set_gfloat("sox_vibro_speed",spin_get_float(sd->fb1));
	  inifile_set_gfloat("sox_vibro_depth",spin_get_float(sd->fb2));
	  g_snprintf(c,sizeof(cmd_buf)-(c-cmd_buf),"vibro %f %f",
		     spin_get_float(sd->fb1),spin_get_float(sd->fb2));
     } else if (!strcmp(ed->effect_name,"mask") ||
		!strcmp(ed->effect_name,"earwax") ||
		!strcmp(ed->effect_name,"reverse")) {
	  strcpy(c,ed->effect_name);
     } else {
	  g_assert_not_reached();
     }
     return g_strdup(cmd_buf);
}

static Chunk *sox_dialog_apply_proc_main(Chunk *chunk, StatusBar *bar, 
					 gpointer user_data)
{
     gchar fmt_buf[45];
     g_autofree gchar *cmd = NULL;
     off_t clipcount = 0;
     Chunk *r;

     sox_dialog_format_string(fmt_buf,sizeof(fmt_buf),&(chunk->format));
     cmd = g_strdup_printf("sox %s - %s - %s",fmt_buf,fmt_buf,
			   (gchar *)user_data);
     r = pipe_dialog_pipe_chunk(chunk,cmd,FALSE,dither_editing,bar,&clipcount);
     if (r != NULL && clipwarn(clipcount,TRUE)) {
	  object_sink(r);
	  return NULL;
     }
     return r;
}

static Chunk *sox_dialog_apply_proc(Chunk *chunk, StatusBar *bar, 
				    gpointer user_data)
{
     Chunk *c,*d,*r;
     /* chunk_convert_sampletype ignores the sample rate and channels */
     Dataformat stype = {
	  .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 4,
	  .packing = 0, .channels = 1, .samplebytes = 4,
	  .sign = TRUE, .bigendian = IS_BIGENDIAN
     };
     if ((chunk->format.type == DATAFORMAT_FLOAT) || 
	 (chunk->format.type == DATAFORMAT_PCM && 
	  (chunk->format.samplesize == 3 || chunk->format.packing!=0))) {
	  c = chunk_convert_sampletype(chunk,&stype);
	  d = sox_dialog_apply_proc_main(c,bar,user_data);
	  object_sink(c);
	  if (d == NULL) return NULL; /* SoX failed or the user cancelled */
	  r = chunk_convert_sampletype(d,&(chunk->format));
	  object_sink(d);
	  return r;
     } else
	  return sox_dialog_apply_proc_main(chunk,bar,user_data);
}

static gboolean sox_dialog_apply(EffectDialog *ed)
{
     SoxDialog *sd = SOX_DIALOG(ed);
     guint i,j;
     /*
     if (chunk->format.samplesize != 1 &&
	 chunk->format.samplesize != 2 &&
	 chunk->format.samplesize != 4) {
	  user_info(_("SoX only supports 8, 16 and 32-bit sample sizes"));
	  return TRUE;
     }
     */
     if ((sd->fb1!=NULL && spin_check(sd->fb1,NULL)) ||
	 (sd->fb2!=NULL && spin_check(sd->fb2,NULL)) || 
	 (sd->fb3!=NULL && spin_check(sd->fb3,NULL)) || 
	 (sd->fb4!=NULL && spin_check(sd->fb4,NULL)) || 
	 (sd->fb5!=NULL && spin_check(sd->fb5,NULL)) || 
	 (sd->ib1!=NULL && spin_check(sd->ib1,_("frequency"))) ||
	 (sd->ib2!=NULL && spin_check(sd->ib2,_("frequency"))) ||
	 (sd->ib3!=NULL && spin_check(sd->ib3,_("window length"))))
	  return TRUE;
     for (i=0; i<ARRAY_LENGTH(sd->fba); i++)
	  if (sd->fba[i] != NULL)	       
	       for (j=0; j<sd->i1; j++)
		    if (spin_check(sd->fba[i][j],NULL)) return TRUE;
     effect_dialog_run(ed,sox_dialog_apply_proc,TRUE,sox_dialog_get_effect(ed));
     return FALSE;
}

static void setup_filter(EffectDialog *ed, gchar *bw_name, gboolean nm)
{
     SoxDialog *sd = SOX_DIALOG(ed);
     GtkWidget *a,*b;
     gchar c[64];
     a = gtk_grid_new();
     gtk_box_append(GTK_BOX(ed->input_area),a);
     attach_label(_("Frequency: "),a,0,0);
     g_snprintf(c,sizeof(c),"sox_%s_freq",ed->effect_name);
     b = float_spin_new(inifile_get_gfloat(c,440.0),1.0);
     gtk_grid_attach(GTK_GRID(a),b,1,0,1,1);
     sd->fb1 = GTK_SPIN_BUTTON(b);
     attach_label(_("Hz"),a,0,2);
     if (bw_name != NULL) {
	  attach_label(bw_name,a,1,0);
	  g_snprintf(c,sizeof(c),"sox_%s_width",ed->effect_name);
	  b = float_spin_new(inifile_get_gfloat(c,50.0),1.0);
	  gtk_grid_attach(GTK_GRID(a),b,1,1,1,1);
	  sd->fb2 = GTK_SPIN_BUTTON(b);
	  attach_label(_("Hz"),a,1,2);
     }
     if (nm) {
	  b = gtk_check_button_new_with_label(_("Noise mode"));
	  gtk_check_button_set_active
	       (GTK_CHECK_BUTTON(b),
		inifile_get_gboolean("sox_band_noisemode",FALSE));
	  gtk_widget_set_halign(b,GTK_ALIGN_CENTER);
	  gtk_grid_attach(GTK_GRID(a),b,0,2,3,1);
	  sd->tb1 = GTK_CHECK_BUTTON(b);
     }
}

static void sox_filter_type_changed(Combo *combo, gpointer user_data)
{
     SoxDialog *sd = SOX_DIALOG(user_data);
     guint i;
     i = combo_selected_index(combo);
     sd->i1 = i;
     gtk_widget_set_sensitive(GTK_WIDGET(sd->ib1),(i==1 || i==2));
     gtk_widget_set_sensitive(GTK_WIDGET(sd->ib2),(i==0 || i==2));
}

#define ECHOS_MAX 7

static void setup_echo_column(SoxDialog *sd, GtkGrid *g, guint col, 
			      gint lines, gdouble step)
{
     guint i;
     GtkWidget *w;
     sd->fba[col] = g_malloc(lines*sizeof(EffectDialog *));
     for (i=0; i<lines; i++) {
	  w = float_spin_new(0.0,step);
	  sd->fba[col][i] = GTK_SPIN_BUTTON(w);
	  gtk_grid_attach(g,w,col,i+1,1,1);
     }
}

static void setup_echos(EffectDialog *ed, gchar *gain_name, gint lines,
			gboolean show_decay, gboolean show_speed, 
			gboolean show_depth, gboolean show_mtype)
{
     SoxDialog *sd = SOX_DIALOG(ed);
     GtkWidget *a,*b,*c;
     gchar buf[64];
     guint i;
     GList *l;

     sd->i1 = lines;
     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
     gtk_widget_set_hexpand(a,TRUE);
     gtk_box_append(GTK_BOX(ed->input_area),a);
     b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,2);
     gtk_box_append(GTK_BOX(a),b);
     c = gtk_label_new(gain_name);
     gtk_box_append(GTK_BOX(b),c);
     g_snprintf(buf,sizeof(buf),"sox_%s_gain",ed->effect_name);
     c = float_spin_new(inifile_get_gfloat(buf,1.0),0.1);
     gtk_box_append(GTK_BOX(b),c);
     sd->fb1 = GTK_SPIN_BUTTON(c);
     if (!strcmp(ed->effect_name,"reverb")) {
	  b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,2);
	  gtk_box_append(GTK_BOX(a),b);
	  c = gtk_label_new(_("Reverb time: "));
	  gtk_box_append(GTK_BOX(b),c);	  
	  c = float_spin_new(inifile_get_gfloat("sox_reverb_rtime",500.0),
			     1.0);
	  gtk_box_append(GTK_BOX(b),c);
	  sd->fb2 = GTK_SPIN_BUTTON(c);
	  c = gtk_label_new(_("ms"));
	  gtk_box_append(GTK_BOX(b),c);	  
     }
     b = gtk_grid_new();
     gtk_box_append(GTK_BOX(a),b);
     attach_label(_("Delay (ms)  "),b,0,0);
     setup_echo_column(sd,GTK_GRID(b),0,lines,1.0);
     if (show_decay) {
	  attach_label(_("Decay  "),b,0,1);
	  setup_echo_column(sd,GTK_GRID(b),1,lines,0.1);
     }
     if (show_speed) {
	  attach_label(_("Speed (Hz)  "),b,0,2);
	  setup_echo_column(sd,GTK_GRID(b),2,lines,0.1);
     }
     if (show_depth) {
	  attach_label(_("Depth (ms)  "),b,0,3);
	  setup_echo_column(sd,GTK_GRID(b),3,lines,0.1);
     }
     if (show_mtype) {
	  attach_label(_("Modulation  "),b,0,4);
	  sd->ca = g_malloc(lines*sizeof(Combo *));
	  l = NULL;
	  l = g_list_append(l,translate_strip(N_("Modulation|Sinusoidal")));
	  l = g_list_append(l,translate_strip(N_("Modulation|Triangular")));
	  for (i=0; i<lines; i++) {
	       c = combo_new();
	       sd->ca[i] = COMBO(c);
	       combo_set_items(COMBO(c),l,0);
	       gtk_grid_attach(GTK_GRID(b),c,4,i+1,1,1);
	  }
	  g_list_free(l);
     }
     b = gtk_label_new(_("(Lines with delay=0 will be ignored.)"));
     gtk_box_append(GTK_BOX(a),b);
}

static void toggle_sensitive(GtkCheckButton *togglebutton, gpointer user_data)
{
     gtk_widget_set_sensitive(GTK_WIDGET(user_data),
			      gtk_check_button_get_active(togglebutton));
}

static void sox_dialog_browser_setup(EffectDialog *ed)
{
     SoxDialog *sd = SOX_DIALOG(ed);
     GtkWidget *a,*b,*c,*w1;
     GList *l=NULL;
     guint i;
     
     if (!strcmp(ed->effect_name,"echo")) {
	  setup_echos(ed,_("Input gain: "),ECHOS_MAX,TRUE,FALSE,FALSE,FALSE);
     } else if (!strcmp(ed->effect_name,"echos")) {
	  setup_echos(ed,_("Input gain: "),ECHOS_MAX,TRUE,FALSE,FALSE,FALSE);
     } else if (!strcmp(ed->effect_name,"reverb")) {
	  setup_echos(ed,_("Output gain: "),ECHOS_MAX,FALSE,FALSE,FALSE,FALSE);
     } else if (!strcmp(ed->effect_name,"chorus")) {
	  setup_echos(ed,_("Input gain: "),ECHOS_MAX,TRUE,TRUE,TRUE,TRUE);
     } else if (!strcmp(ed->effect_name,"flanger")) {
	  setup_echos(ed,_("Input gain: "),1,TRUE,TRUE,FALSE,TRUE);
     } else if (!strcmp(ed->effect_name,"phaser")) {
	  setup_echos(ed,_("Input gain: "),1,TRUE,TRUE,FALSE,TRUE);
     } else if (!strcmp(ed->effect_name,"lowp")) {
	  setup_filter(ed,NULL,FALSE);
     } else if (!strcmp(ed->effect_name,"highp")) {
	  setup_filter(ed,NULL,FALSE);
     } else if (!strcmp(ed->effect_name,"band")) {
	  setup_filter(ed,_("Width: "),TRUE);
     } else if (!strcmp(ed->effect_name,"lowpass")) {
	  setup_filter(ed,NULL,FALSE);
     } else if (!strcmp(ed->effect_name,"highpass")) {
	  setup_filter(ed,NULL,FALSE);
     } else if (!strcmp(ed->effect_name,"bandpass")) {
	  setup_filter(ed,_("Bandwidth: "),FALSE);
     } else if (!strcmp(ed->effect_name,"bandreject")) {
	  setup_filter(ed,_("Bandwidth: "),FALSE);
     } else if (!strcmp(ed->effect_name,"filter")) {

	  sd->i1 = inifile_get_guint32("sox_filter_type",0);
	  if  (sd->i1 < 0 || sd->i1 > 2) sd->i1=0;	  
	  
	  a = gtk_grid_new();
	  gtk_box_append(GTK_BOX(ed->input_area),a);

	  attach_label(_("Filter type: "),a,0,0);
	  attach_label(_("Low 6dB corner: "),a,1,0);
	  attach_label(_("Hz"),a,1,2);
	  attach_label(_("High 6db corner: "),a,2,0);
	  attach_label(_("Hz"),a,2,2);
	  attach_label(_("Window length: "),a,4,0);
	  attach_label(_("samples"),a,4,2);
	  attach_label(_("Beta"),a,5,0);

	  w1 = b = combo_new();
	  l = g_list_append(l,_("Lowpass"));
	  l = g_list_append(l,_("Highpass"));
	  l = g_list_append(l,_("Bandpass"));
	  combo_set_items(COMBO(b),l,2);
	  g_list_free(l);	  
	  gtk_widget_set_halign(b,GTK_ALIGN_CENTER);
	  set_margins(b,0,7);
	  gtk_grid_attach(GTK_GRID(a),b,1,0,2,1);
	  	  
	  b = int_spin_new(inifile_get_guint32("sox_filter_low",100),
			   0,G_MAXINT);
	  sd->ib1 = GTK_SPIN_BUTTON(b);
	  gtk_grid_attach(GTK_GRID(a),b,1,1,1,1);
	  
	  b = int_spin_new(inifile_get_gfloat("sox_filter_high",400),
			   0,G_MAXINT);
	  sd->ib2 = GTK_SPIN_BUTTON(b);
	  gtk_grid_attach(GTK_GRID(a),b,1,2,1,1);
	  
	  b = gtk_fixed_new();
	  set_margins(b,0,4);
	  gtk_grid_attach(GTK_GRID(a),b,0,3,3,1);

	  b = int_spin_new(inifile_get_guint32("sox_filter_length",128),
			   0,G_MAXINT);
	  sd->ib3 = GTK_SPIN_BUTTON(b);
	  gtk_grid_attach(GTK_GRID(a),b,1,4,1,1);

	  b = float_spin_new(inifile_get_gfloat("sox_filter_beta",16.0),1.0);
	  sd->fb1 = GTK_SPIN_BUTTON(b);
	  gtk_grid_attach(GTK_GRID(a),b,1,5,1,1);

	  g_signal_connect(w1,"selection_changed",
			   G_CALLBACK(sox_filter_type_changed),sd);
	  combo_set_selection(COMBO(w1),sd->i1);
     } else if (!strcmp(ed->effect_name,"compand")) {
	  a = gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
	  gtk_box_append(GTK_BOX(ed->input_area),a);
	  b = gtk_grid_new();
	  gtk_box_append(GTK_BOX(a),b);
	  attach_label(_("Attack integration time: "),b,0,0);
	  c = float_spin_new(inifile_get_gfloat("sox_compand_attack",0.3),
			     0.1);
	  gtk_grid_attach(GTK_GRID(b),c,1,0,1,1);
	  sd->fb1 = GTK_SPIN_BUTTON(c);
	  attach_label(_(" seconds"),b,0,2);
	  attach_label(_("Decay integration time: "),b,1,0);
	  c = float_spin_new(inifile_get_gfloat("sox_compand_decay",1.0),0.1);
	  gtk_grid_attach(GTK_GRID(b),c,1,1,1,1);
	  sd->fb2 = GTK_SPIN_BUTTON(c);
	  attach_label(_(" seconds"),b,1,2);
	  b = gtk_grid_new();
	  gtk_box_append(GTK_BOX(a),b);
	  attach_label(_("Input level (dB)"),b,0,0);
	  attach_label(_("Output level (dB)"),b,1,0);
	  sd->i1 = COMPAND_LINES;
	  sd->fba[0] = g_malloc(COMPAND_LINES*sizeof(GtkSpinButton *));
	  sd->fba[1] = g_malloc(COMPAND_LINES*sizeof(GtkSpinButton *));
	  for (i=0; i<COMPAND_LINES; i++) {
	       c = float_spin_new(0.0,1.0);
	       sd->fba[0][i] = GTK_SPIN_BUTTON(c);
	       gtk_grid_attach(GTK_GRID(b),c,i+1,0,1,1);
	       c = float_spin_new(0.0,1.0);
	       sd->fba[1][i] = GTK_SPIN_BUTTON(c);
	       gtk_grid_attach(GTK_GRID(b),c,i+1,1,1,1);
	  }
	  b = gtk_grid_new();
	  gtk_box_append(GTK_BOX(a),b);
	  attach_label(_("Post-processing gain: "),b,0,0);
	  c = float_spin_new(inifile_get_gfloat("sox_compand_gain",0.0),1.0);
	  gtk_grid_attach(GTK_GRID(b),c,1,0,1,1);
	  sd->fb3 = GTK_SPIN_BUTTON(c);
	  attach_label(_(" dB"),b,0,2);
	  attach_label(_("Initial volume: "),b,1,0);
	  c = float_spin_new(inifile_get_gfloat("sox_compand_startvol",0.0),
			     1.0);
	  gtk_grid_attach(GTK_GRID(b),c,1,1,1,1);
	  sd->fb4 = GTK_SPIN_BUTTON(c);
	  attach_label(_("Delay time: "),b,2,0);
	  c = float_spin_new(inifile_get_gfloat("sox_compand_delay",0.0),0.1);
	  gtk_grid_attach(GTK_GRID(b),c,1,2,1,1);
	  sd->fb5 = GTK_SPIN_BUTTON(c);
	  attach_label(_(" seconds"),b,2,2);
     } else if (!strcmp(ed->effect_name,"dcshift")) {
	  a = gtk_grid_new();
	  gtk_box_append(GTK_BOX(ed->input_area),a);
	  attach_label(_("Shift amount: "),a,0,0);
	  b = float_spin_new(inifile_get_gfloat("sox_dcshift_amount",0.0),
			     0.01);
	  gtk_grid_attach(GTK_GRID(a),b,1,0,1,1);
	  sd->fb1 = GTK_SPIN_BUTTON(b);
	  b = w1 = gtk_check_button_new_with_label(_("Peak limiter"));
	  gtk_grid_attach(GTK_GRID(a),b,0,1,2,1);
	  gtk_check_button_set_active(GTK_CHECK_BUTTON(b),TRUE);
	  sd->tb1 = GTK_CHECK_BUTTON(b);
	  attach_label(_("Limiter gain: "),a,2,0);
	  b = float_spin_new(inifile_get_gfloat("sox_dcshift_gain",0.05),0.01);
	  gtk_grid_attach(GTK_GRID(a),b,1,2,1,1);
	  sd->fb2 = GTK_SPIN_BUTTON(b);
	  g_signal_connect(w1,"toggled",G_CALLBACK(toggle_sensitive),sd->fb2);
	  gtk_check_button_set_active
	       (GTK_CHECK_BUTTON(w1),
		inifile_get_gboolean("sox_dcshift_limiter",FALSE));
     } else if (!strcmp(ed->effect_name,"pitch")) {
	  a = gtk_grid_new();
	  gtk_box_append(GTK_BOX(ed->input_area),a);
	  attach_label(_("Amount: "),a,0,0);
	  attach_label(_(" cents"),a,0,2);
	  attach_label(_("Window width: "),a,1,0);
	  attach_label(_(" ms"),a,1,2);
	  attach_label(_("Interpolation: "),a,2,0);
	  attach_label(_("Fade: "),a,3,0);
	  b = float_spin_new(inifile_get_gfloat("sox_pitch_amount",0.0),1.0);
	  gtk_grid_attach(GTK_GRID(a),b,1,0,1,1);
	  sd->fb1 = GTK_SPIN_BUTTON(b);
	  b = float_spin_new(inifile_get_gfloat("sox_pitch_width",20.0),1.0);
	  gtk_grid_attach(GTK_GRID(a),b,1,1,1,1);
	  sd->fb2 = GTK_SPIN_BUTTON(b);
	  b = combo_new();
	  gtk_widget_set_halign(b,GTK_ALIGN_CENTER);
	  gtk_grid_attach(GTK_GRID(a),b,1,2,2,1);
	  l = g_list_append(NULL,translate_strip(N_("Interpolation|Cubic")));
	  l = g_list_append(l,translate_strip(N_("Interpolation|Linear")));
	  combo_set_items(COMBO(b),l,0);
	  g_list_free(l);
	  sd->c1 = COMBO(b);
	  b = combo_new();
	  gtk_widget_set_halign(b,GTK_ALIGN_CENTER);
	  gtk_grid_attach(GTK_GRID(a),b,1,3,2,1);
	  l = g_list_append(NULL,translate_strip(N_("Fade|Cos")));
	  l = g_list_append(l,translate_strip(N_("Fade|Hamming")));
	  l = g_list_append(l,translate_strip(N_("Fade|Linear")));
	  l = g_list_append(l,translate_strip(N_("Fade|Trapezoid")));
	  combo_set_items(COMBO(b),l,0);
	  g_list_free(l);
	  sd->c2 = COMBO(b);
     } else if (!strcmp(ed->effect_name,"stretch")) {
	  a = gtk_grid_new();
	  gtk_box_append(GTK_BOX(ed->input_area),a);
	  attach_label(_("Factor: "),a,0,0);
	  attach_label(_("Window size: "),a,1,0);
	  attach_label(_(" ms"),a,1,2);
	  b = float_spin_new(inifile_get_gfloat("sox_stretch_factor",1.0),
			     0.1);
	  gtk_grid_attach(GTK_GRID(a),b,1,0,1,1);
	  sd->fb1 = GTK_SPIN_BUTTON(b);
	  b = float_spin_new(inifile_get_gfloat("sox_stretch_window",20.0),
			     1.0);
	  gtk_grid_attach(GTK_GRID(a),b,1,1,1,1);
	  sd->fb2 = GTK_SPIN_BUTTON(b);
     } else if (!strcmp(ed->effect_name,"vibro")) {
	  a = gtk_grid_new();
	  gtk_box_append(GTK_BOX(ed->input_area),a);
	  attach_label(_("Speed: "),a,0,0);
	  attach_label(_(" Hz"),a,0,2);
	  attach_label(_("Depth: "),a,1,0);
	  b = float_spin_new(inifile_get_gfloat("sox_vibro_speed",5.0),0.1);
	  gtk_grid_attach(GTK_GRID(a),b,1,0,1,1);
	  sd->fb1 = GTK_SPIN_BUTTON(b);
	  b = float_spin_new(inifile_get_gfloat("sox_vibro_depth",0.5),0.1);
	  gtk_grid_attach(GTK_GRID(a),b,1,1,1,1);
	  sd->fb2 = GTK_SPIN_BUTTON(b);
     } else if (!strcmp(ed->effect_name,"mask") ||
		!strcmp(ed->effect_name,"earwax") ||
		!strcmp(ed->effect_name,"reverse")) {
	  a = gtk_label_new(_("This effect has no options."));
	  gtk_widget_set_hexpand(a,TRUE);
	  gtk_box_append(GTK_BOX(ed->input_area),a);
     } else {
	  /* The effect name doesn't match any of the known ones. This
	     shouldn't happen. */
	  g_assert_not_reached();
     }
}

static void sox_dialog_dispose(GObject *obj)
{
     SoxDialog *sd = SOX_DIALOG(obj);
     g_free(sd->fba[0]);
     g_free(sd->fba[1]);
     g_free(sd->fba[2]);
     g_free(sd->fba[3]);
     memset(sd->fba,0,sizeof(sd->fba));
     g_free(sd->ca);
     sd->ca = NULL;
     G_OBJECT_CLASS(sox_dialog_parent_class)->dispose(obj);
}

static void sox_dialog_class_init(SoxDialogClass *klass)
{
     EFFECT_DIALOG_CLASS(klass)->apply = sox_dialog_apply;
     EFFECT_DIALOG_CLASS(klass)->setup = sox_dialog_browser_setup;
     G_OBJECT_CLASS(klass)->dispose = sox_dialog_dispose;
}

static void sox_dialog_init(SoxDialog *sd)
{
     sd->fb1 = sd->fb2 = sd->fb3 = sd->fb4 = sd->fb5 = NULL;
     sd->tb1 = NULL;
     sd->ib1 = sd->ib2 = sd->ib3 = NULL;    
     memset(sd->fba,0,sizeof(sd->fba));
     sd->ca = NULL;
     /* We wait with proper initialization until we know
      * which effect we represent (in sox_dialog_mainwindow_set). */
}

gboolean sox_dialog_register_main(gchar source_tag)
{
     gchar **s,**sn;
     gboolean *map;

     if (!program_exists("sox")) return FALSE;

     if (sox_detect()) return TRUE;
     /* Register the effects we found */
     for (s=supported_effects,sn=supported_effect_names,map=sox_support_map; 
	  *s!=NULL; s++,sn++,map++)
	  if (*map) 
	       effect_register_add_effect(source_tag,*s,_(*sn),
					  "Chris Bagwell","");
     return FALSE;
}

void sox_dialog_rebuild_func(gchar source_tag, gpointer user_data)
{
     if (sox_dialog_register_main(source_tag)) 
	  console_message(_("Sox support couldn't be initialized"));
}

EffectDialog *sox_dialog_get_func(gchar *name, gchar source_tag, 
				  gpointer user_data)
{
     char **c;
     gboolean *b;
     for (c=supported_effects,b=sox_support_map; *c!=NULL; c++,b++) {
	  if (*b && !strcmp(*c,name)) 
	       return g_object_new(sox_dialog_get_type(),NULL);
     }
     return NULL;
}

void sox_dialog_register(void)
{
     effect_register_add_source("SoX",'S',sox_dialog_rebuild_func,NULL,
				sox_dialog_get_func,NULL);
}
