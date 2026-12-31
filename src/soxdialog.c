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

/* The arguments of the reverb effect after -w, with SoX's limits and defaults */
static const struct {
     gchar *title,*unit,*key;
     gfloat value,min,max;
} reverb_args[] = {
     { N_("Reverberance"), "%", "sox_reverb_reverberance", 50.0, 0.0, 100.0 },
     { N_("High-frequency damping"), "%", "sox_reverb_damping", 
       50.0, 0.0, 100.0 },
     { N_("Room size"), "%", "sox_reverb_room", 100.0, 0.0, 100.0 },
     { N_("Stereo depth"), "%", "sox_reverb_stereo", 100.0, 0.0, 100.0 },
     { N_("Pre-delay"), "ms", "sox_reverb_predelay", 0.0, 0.0, 500.0 },
     { N_("Gain of the reverberation"), "dB", "sox_reverb_wetgain", 
       0.0, -10.0, 10.0 }
};

static void add_float(GString *cmd, GtkSpinButton *spin)
{
     g_string_append_printf(cmd," %f",spin_get_float(spin));
}

static void save_float(const gchar *effect, const gchar *name, 
		       GtkSpinButton *spin)
{
     g_autofree gchar *key = g_strdup_printf("sox_%s_%s",effect,name);
     inifile_set_gfloat(key,spin_get_float(spin));
}

/* Returns the effect with its arguments and saves the settings */
static gchar *sox_dialog_get_effect(EffectDialog *ed)
{
     static const gchar *interpolations[] = { "cubic","linear" };
     static const gchar *fades[] = { "cos","hamming","linear","trapezoid" };
     SoxDialog *sd = SOX_DIALOG(ed);
     const gchar *name = ed->effect_name;
     GString *cmd = g_string_new(name);
     gfloat f;
     guint i,j;
     gint low,high,length;
     gboolean b;

     if (!strcmp(name,"flanger") && sox_version >= 1300) {
	  /* SoX 13 replaced the gain-in, gain-out, delay and decay arguments.
	   * The new effect divides its output by gain-in+decay, the vol effect
	   * restores the level. */
	  save_float(name,"gain",sd->fb1);
	  f = spin_get_float(sd->fba[1][0]);
	  g_string_append_printf
	       (cmd," 0 %f 0 %f %f %s 0 vol %f",
		spin_get_float(sd->fba[0][0]),
		100.0*f/spin_get_float(sd->fb1),spin_get_float(sd->fba[2][0]),
		adw_combo_row_get_selected(sd->ca[0])==0?"sine":"triangle",
		spin_get_float(sd->fb1)+f);
     } else if (!strcmp(name,"echo") || !strcmp(name,"echos") ||
		!strcmp(name,"chorus") || !strcmp(name,"flanger") || 
		!strcmp(name,"phaser")) {
	  save_float(name,"gain",sd->fb1);
	  add_float(cmd,sd->fb1);
	  g_string_append(cmd," 1.000000");
	  for (i=0; i<sd->i1; i++) {
	       if (spin_get_float(sd->fba[0][i]) > 0.0) {
		    for (j=0; j<4; j++) 
			 if (sd->fba[j] != NULL) add_float(cmd,sd->fba[j][i]);
		    if (sd->ca != NULL)
			 g_string_append(cmd,adw_combo_row_get_selected
					 (sd->ca[i]) == 0 ? " -s" : " -t");
	       }
	  }
     } else if (!strcmp(name,"reverb")) {
	  b = adw_switch_row_get_active(sd->tb1);
	  inifile_set_gboolean("sox_reverb_wetonly",b);
	  if (b) g_string_append(cmd," -w");
	  for (i=0; i<ARRAY_LENGTH(reverb_args); i++) {
	       inifile_set_gfloat(reverb_args[i].key,
				  spin_get_float(sd->fba[0][i]));
	       add_float(cmd,sd->fba[0][i]);
	  }
     } else if (!strcmp(name,"lowp") || !strcmp(name,"highp") ||
		!strcmp(name,"band") || !strcmp(name,"lowpass") || 
		!strcmp(name,"highpass") || !strcmp(name,"bandpass") ||
		!strcmp(name,"bandreject")) {
	  save_float(name,"freq",sd->fb1);
	  if (sd->fb2 != NULL) save_float(name,"width",sd->fb2);
	  if (sd->tb1 != NULL) {
	       b = adw_switch_row_get_active(sd->tb1);
	       inifile_set_gboolean("sox_band_noisemode",b);
	       if (b) g_string_append(cmd," -n");
	  }
	  add_float(cmd,sd->fb1);
	  if (sd->fb2 != NULL) add_float(cmd,sd->fb2);
     } else if (!strcmp(name,"filter")) {
	  inifile_set_guint32("sox_filter_type",sd->i1);
	  low = gtk_spin_button_get_value(sd->ib1);
	  high = gtk_spin_button_get_value(sd->ib2);
	  length = gtk_spin_button_get_value(sd->ib3);
	  inifile_set_guint32("sox_filter_low",low);
	  inifile_set_guint32("sox_filter_high",high);
	  inifile_set_guint32("sox_filter_length",length);
	  save_float(name,"beta",sd->fb1);
	  if (sd->i1 == 0) g_string_append_printf(cmd," -%d",high);
	  else if (sd->i1 == 1) g_string_append_printf(cmd," %d-",low);
	  else g_string_append_printf(cmd," %d-%d",low,high);
	  g_string_append_printf(cmd," %d",length);
	  add_float(cmd,sd->fb1);
     } else if (!strcmp(name,"compand")) {
	  save_float(name,"attack",sd->fb1);
	  save_float(name,"decay",sd->fb2);
	  save_float(name,"gain",sd->fb3);
	  save_float(name,"startvol",sd->fb4);
	  save_float(name,"delay",sd->fb5);
	  g_string_append_printf(cmd," %f,%f",spin_get_float(sd->fb1),
				 spin_get_float(sd->fb2));
	  for (i=0; i<COMPAND_LINES; i++) {
	       g_string_append_printf(cmd,"%c%f,%f",(i>0)?',':' ',
				      spin_get_float(sd->fba[0][i]),
				      spin_get_float(sd->fba[1][i]));
	       if (spin_get_float(sd->fba[0][i]) >= 0.0) break;
	  }
	  add_float(cmd,sd->fb3);
	  add_float(cmd,sd->fb4);
	  add_float(cmd,sd->fb5);
     } else if (!strcmp(name,"dcshift")) {
	  b = adw_switch_row_get_active(sd->tb1);
	  save_float(name,"amount",sd->fb1);
	  inifile_set_gboolean("sox_dcshift_limiter",b);
	  add_float(cmd,sd->fb1);
	  if (b) {
	       save_float(name,"gain",sd->fb2);
	       add_float(cmd,sd->fb2);
	  }
     } else if (!strcmp(name,"pitch")) {
	  save_float(name,"amount",sd->fb1);
	  save_float(name,"width",sd->fb2);
	  add_float(cmd,sd->fb1);
	  add_float(cmd,sd->fb2);
	  if (sd->c1 != NULL)
	       g_string_append_printf
		    (cmd," %s %s",
		     interpolations[adw_combo_row_get_selected(sd->c1)],
		     fades[adw_combo_row_get_selected(sd->c2)]);
     } else if (!strcmp(name,"stretch")) {
	  save_float(name,"factor",sd->fb1);
	  save_float(name,"window",sd->fb2);
	  add_float(cmd,sd->fb1);
	  add_float(cmd,sd->fb2);
     } else if (!strcmp(name,"vibro")) {
	  save_float(name,"speed",sd->fb1);
	  save_float(name,"depth",sd->fb2);
	  add_float(cmd,sd->fb1);
	  add_float(cmd,sd->fb2);
     }
     /* The other effects have no arguments */
     return g_string_free_and_steal(cmd);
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
     GtkSpinButton *spins[] = { 
	  sd->fb1,sd->fb2,sd->fb3,sd->fb4,sd->fb5,sd->ib1,sd->ib2,sd->ib3
     };
     gchar *names[] = {
	  NULL,NULL,NULL,NULL,NULL,_("frequency"),_("frequency"),
	  _("window length")
     };
     gboolean reverb = !strcmp(ed->effect_name,"reverb");
     /*
     if (chunk->format.samplesize != 1 &&
	 chunk->format.samplesize != 2 &&
	 chunk->format.samplesize != 4) {
	  user_info(_("SoX only supports 8, 16 and 32-bit sample sizes"));
	  return TRUE;
     }
     */
     for (i=0; i<ARRAY_LENGTH(spins); i++)
	  if (spins[i] != NULL && effect_dialog_check_spin(spins[i],names[i]))
	       return TRUE;
     for (i=0; i<ARRAY_LENGTH(sd->fba); i++)
	  if (sd->fba[i] != NULL)	       
	       for (j=0; j<sd->i1; j++)
		    if (effect_dialog_check_spin
			(sd->fba[i][j],reverb ? _(reverb_args[j].title) : NULL))
			 return TRUE;
     if (!strcmp(ed->effect_name,"flanger")) {
	  /* The width argument stops at 100 % in these versions */
	  if (sox_version >= 1300 && sox_version < 1407 &&
	      spin_get_float(sd->fba[1][0]) > spin_get_float(sd->fb1)) {
	       tell_user(ed,_("This version of SoX can't use a decay above the "
			      "input gain."));
	       return TRUE;
	  }
     } else if (sd->ca != NULL || g_str_has_prefix(ed->effect_name,"echo")) {
	  /* SoX would fail, or use a delay that isn't in the panel */
	  for (j=0; j<sd->i1; j++)
	       if (spin_get_float(sd->fba[0][j]) > 0.0) break;
	  if (j == sd->i1) {
	       tell_user(ed,_("At least one delay must be above 0 ms."));
	       return TRUE;
	  }
     }
     effect_dialog_run(ed,sox_dialog_apply_proc,TRUE,sox_dialog_get_effect(ed));
     return FALSE;
}

/* Adds a number that is saved, unless key is NULL */
static GtkSpinButton *add_saved(GtkWidget *group, const gchar *title, 
				const gchar *key, gfloat value, gdouble step,
				const gchar *unit)
{
     if (key != NULL) value = inifile_get_gfloat((gchar *)key,value);
     return effect_dialog_add_spin(group,title,float_spin_new(value,step),NULL,
				   unit);
}

static GtkSpinButton *add_whole(GtkWidget *group, const gchar *title, 
				guint32 value, const gchar *unit)
{
     return effect_dialog_add_spin(group,title,int_spin_new(value,0,G_MAXINT),
				   NULL,unit);
}

static AdwSwitchRow *add_switch(GtkWidget *group, const gchar *title, 
				gchar *key)
{
     GtkWidget *w = adw_switch_row_new();
     adw_switch_row_set_active(ADW_SWITCH_ROW(w),
			       inifile_get_gboolean(key,FALSE));
     effect_dialog_add_row(group,w,title);
     return ADW_SWITCH_ROW(w);
}

static AdwComboRow *add_choice(GtkWidget *group, const gchar *title, 
			       const gchar * const *choices)
{
     GtkWidget *w = adw_combo_row_new();
     GtkStringList *l = gtk_string_list_new(choices);
     adw_combo_row_set_model(ADW_COMBO_ROW(w),G_LIST_MODEL(l));
     g_object_unref(l);
     effect_dialog_add_row(group,w,title);
     return ADW_COMBO_ROW(w);
}

static void setup_filter(EffectDialog *ed, gchar *bw_name, gboolean nm)
{
     SoxDialog *sd = SOX_DIALOG(ed);
     GtkWidget *group = effect_dialog_add_group(ed,NULL,NULL);
     gchar c[64];
     g_snprintf(c,sizeof(c),"sox_%s_freq",ed->effect_name);
     sd->fb1 = add_saved(group,_("Frequency"),c,440.0,1.0,_("Hz"));
     if (bw_name != NULL) {
	  g_snprintf(c,sizeof(c),"sox_%s_width",ed->effect_name);
	  sd->fb2 = add_saved(group,bw_name,c,50.0,1.0,_("Hz"));
     }
     if (nm)
	  sd->tb1 = add_switch(group,_("Noise mode"),"sox_band_noisemode");
}

static void sox_filter_type_changed(AdwComboRow *row, GParamSpec *pspec,
				    gpointer user_data)
{
     SoxDialog *sd = SOX_DIALOG(user_data);
     guint i;
     i = adw_combo_row_get_selected(row);
     sd->i1 = i;
     gtk_widget_set_sensitive(GTK_WIDGET(sd->ib1),(i==1 || i==2));
     gtk_widget_set_sensitive(GTK_WIDGET(sd->ib2),(i==0 || i==2));
}

/* A row that opens to show more rows. Only the first one is open. */
static GtkWidget *add_expander(GtkWidget *group, const gchar *format, guint i)
{
     GtkWidget *w = adw_expander_row_new();
     g_autofree gchar *title = g_strdup_printf(format,i+1);
     effect_dialog_add_row(group,w,title);
     adw_expander_row_set_expanded(ADW_EXPANDER_ROW(w),i==0);
     return w;
}

#define ECHOS_MAX 7

/* The values are the defaults, for the first line only. The gain and the decay add
 * up to 1 at most, so the effect can't clip. A negative value means that the effect
 * doesn't have it. */
static void setup_echos(EffectDialog *ed, gint lines, gfloat gain, gfloat delay,
			gfloat decay, gfloat speed, gfloat depth, 
			gboolean show_mtype)
{
     const gchar *mtypes[] = {
	  translate_strip(N_("Modulation|Sinusoidal")),
	  translate_strip(N_("Modulation|Triangular")),NULL 
     };
     const struct { gchar *title,*unit; gfloat value; gdouble step; } cols[] = {
	  { _("Delay"), _("ms"), delay, 1.0 },
	  { _("Decay"), NULL, decay, 0.1 },
	  { _("Speed"), _("Hz"), speed, 0.1 },
	  { _("Depth"), _("ms"), depth, 0.1 }
     };
     SoxDialog *sd = SOX_DIALOG(ed);
     GtkWidget *group,*parent;
     gchar buf[64];
     guint i,j;

     sd->i1 = lines;
     for (j=0; j<ARRAY_LENGTH(cols); j++)
	  if (cols[j].value >= 0.0)
	       sd->fba[j] = g_new(GtkSpinButton *,lines);
     if (show_mtype) sd->ca = g_new(AdwComboRow *,lines);

     g_snprintf(buf,sizeof(buf),"sox_%s_gain",ed->effect_name);
     group = parent = effect_dialog_add_group(ed,NULL,NULL);
     sd->fb1 = add_saved(group,_("Input gain"),buf,gain,0.1,NULL);
     if (lines > 1)
	  group = effect_dialog_add_group
	       (ed,_("Delays"),_("A delay of 0 ms is not used."));
     for (i=0; i<lines; i++) {
	  if (lines > 1) parent = add_expander(group,_("Delay %d"),i);
	  for (j=0; j<ARRAY_LENGTH(cols); j++)
	       if (sd->fba[j] != NULL)
		    sd->fba[j][i] = add_saved(parent,cols[j].title,NULL,
					      i==0 ? cols[j].value : 0.0,
					      cols[j].step,cols[j].unit);
	  if (show_mtype) sd->ca[i] = add_choice(parent,_("Modulation"),mtypes);
     }
}

static void sox_dialog_browser_setup(EffectDialog *ed)
{
     SoxDialog *sd = SOX_DIALOG(ed);
     GtkWidget *group,*point;
     GtkSpinButton *spin;
     guint i;
     
     if (!strcmp(ed->effect_name,"echo") || !strcmp(ed->effect_name,"echos")) {
	  setup_echos(ed,ECHOS_MAX,0.6,60.0,0.4,-1.0,-1.0,FALSE);
     } else if (!strcmp(ed->effect_name,"reverb")) {
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->i1 = ARRAY_LENGTH(reverb_args);
	  sd->fba[0] = g_new(GtkSpinButton *,sd->i1);
	  for (i=0; i<sd->i1; i++) {
	       spin = add_saved(group,_(reverb_args[i].title),reverb_args[i].key,
				reverb_args[i].value,1.0,_(reverb_args[i].unit));
	       gtk_spin_button_set_range(spin,reverb_args[i].min,
					 reverb_args[i].max);
	       sd->fba[0][i] = spin;
	  }
	  sd->tb1 = add_switch(group,_("Only the reverberation"),
			       "sox_reverb_wetonly");
     } else if (!strcmp(ed->effect_name,"chorus")) {
	  setup_echos(ed,ECHOS_MAX,0.5,50.0,0.5,0.25,2.0,TRUE);
     } else if (!strcmp(ed->effect_name,"flanger")) {
	  setup_echos(ed,1,0.6,2.0,0.4,0.5,-1.0,TRUE);
     } else if (!strcmp(ed->effect_name,"phaser")) {
	  setup_echos(ed,1,0.4,3.0,0.4,0.5,-1.0,TRUE);
     } else if (!strcmp(ed->effect_name,"lowp") ||
		!strcmp(ed->effect_name,"highp") ||
		!strcmp(ed->effect_name,"lowpass") ||
		!strcmp(ed->effect_name,"highpass")) {
	  setup_filter(ed,NULL,FALSE);
     } else if (!strcmp(ed->effect_name,"band")) {
	  setup_filter(ed,_("Width"),TRUE);
     } else if (!strcmp(ed->effect_name,"bandpass") ||
		!strcmp(ed->effect_name,"bandreject")) {
	  setup_filter(ed,_("Bandwidth"),FALSE);
     } else if (!strcmp(ed->effect_name,"filter")) {
	  const gchar *types[] = { _("Lowpass"),_("Highpass"),_("Bandpass"),NULL };
	  AdwComboRow *type;

	  sd->i1 = inifile_get_guint32("sox_filter_type",0);
	  if  (sd->i1 < 0 || sd->i1 > 2) sd->i1=0;	  
	  
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  type = add_choice(group,_("Filter type"),types);
	  sd->ib1 = add_whole(group,_("Low 6dB corner"),
			      inifile_get_guint32("sox_filter_low",100),_("Hz"));
	  sd->ib2 = add_whole(group,_("High 6dB corner"),
			      inifile_get_gfloat("sox_filter_high",400),
			      _("Hz"));
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->ib3 = add_whole(group,_("Window length"),
			      inifile_get_guint32("sox_filter_length",128),
			      _("samples"));
	  sd->fb1 = add_saved(group,_("Beta"),"sox_filter_beta",16.0,1.0,NULL);
	  adw_combo_row_set_selected(type,sd->i1);
	  g_signal_connect(type,"notify::selected",
			   G_CALLBACK(sox_filter_type_changed),sd);
	  sox_filter_type_changed(type,NULL,sd);
     } else if (!strcmp(ed->effect_name,"compand")) {
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->fb1 = add_saved(group,_("Attack integration time"),
			      "sox_compand_attack",0.3,0.1,_("seconds"));
	  sd->fb2 = add_saved(group,_("Decay integration time"),
			      "sox_compand_decay",1.0,0.1,_("seconds"));
	  group = effect_dialog_add_group
	       (ed,_("Levels"),_("The points after an input level of 0 dB are "
				 "not used."));
	  sd->i1 = COMPAND_LINES;
	  sd->fba[0] = g_new(GtkSpinButton *,COMPAND_LINES);
	  sd->fba[1] = g_new(GtkSpinButton *,COMPAND_LINES);
	  for (i=0; i<COMPAND_LINES; i++) {
	       point = add_expander(group,_("Point %d"),i);
	       sd->fba[0][i] = add_saved(point,_("Input level"),NULL,0.0,1.0,
					 _("dB"));
	       sd->fba[1][i] = add_saved(point,_("Output level"),NULL,0.0,1.0,
					 _("dB"));
	  }
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->fb3 = add_saved(group,_("Post-processing gain"),
			      "sox_compand_gain",0.0,1.0,_("dB"));
	  sd->fb4 = add_saved(group,_("Initial volume"),"sox_compand_startvol",
			      0.0,1.0,_("dB"));
	  sd->fb5 = add_saved(group,_("Delay time"),"sox_compand_delay",0.0,0.1,
			      _("seconds"));
     } else if (!strcmp(ed->effect_name,"dcshift")) {
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->fb1 = add_saved(group,_("Shift amount"),"sox_dcshift_amount",0.0,
			      0.01,NULL);
	  sd->tb1 = add_switch(group,_("Peak limiter"),"sox_dcshift_limiter");
	  sd->fb2 = add_saved(group,_("Limiter gain"),"sox_dcshift_gain",0.05,
			      0.01,NULL);
	  g_object_bind_property(sd->tb1,"active",sd->fb2,"sensitive",
				 G_BINDING_SYNC_CREATE);
     } else if (!strcmp(ed->effect_name,"pitch")) {
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->fb1 = add_saved(group,_("Amount"),"sox_pitch_amount",0.0,1.0,
			      _("cents"));
	  sd->fb2 = add_saved(group,_("Window width"),"sox_pitch_width",20.0,
			      1.0,_("ms"));
	  if (sox_version < 1402) {
	       /* This effect was rewritten in SoX 14.2 and has no interpolation
		* and fade arguments. */
	       const gchar *interpolations[] = {
		    translate_strip(N_("Interpolation|Cubic")),
		    translate_strip(N_("Interpolation|Linear")),NULL 
	       };
	       const gchar *fades[] = {
		    translate_strip(N_("Fade|Cos")),
		    translate_strip(N_("Fade|Hamming")),
		    translate_strip(N_("Fade|Linear")),
		    translate_strip(N_("Fade|Trapezoid")),NULL 
	       };
	       sd->c1 = add_choice(group,_("Interpolation"),interpolations);
	       sd->c2 = add_choice(group,_("Fade"),fades);
	  }
     } else if (!strcmp(ed->effect_name,"stretch")) {
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->fb1 = add_saved(group,_("Factor"),"sox_stretch_factor",1.0,0.1,
			      NULL);
	  sd->fb2 = add_saved(group,_("Window size"),"sox_stretch_window",20.0,
			      1.0,_("ms"));
     } else if (!strcmp(ed->effect_name,"vibro")) {
	  group = effect_dialog_add_group(ed,NULL,NULL);
	  sd->fb1 = add_saved(group,_("Speed"),"sox_vibro_speed",5.0,0.1,
			      _("Hz"));
	  sd->fb2 = add_saved(group,_("Depth"),"sox_vibro_depth",0.5,0.1,NULL);
     } else
	  effect_dialog_add_group(ed,NULL,_("This effect has no options."));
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
     /* We wait with proper initialization until we know
      * which effect we represent (in sox_dialog_mainwindow_set). */
}

/* In the list when there are no SoX effects, to tell why */
#define NO_SOX "missing"

static void sox_dialog_rebuild_func(gchar source_tag, gpointer user_data)
{
     gchar **s,**sn;
     gboolean *map;

     if (!program_exists("sox")) {
	  effect_register_add_effect(source_tag,NO_SOX,
				     _("SoX is not installed"),"","");
	  return;
     }
     if (sox_detect()) {
	  console_message(_("Sox support couldn't be initialized"));
	  effect_register_add_effect(source_tag,NO_SOX,
				     _("SoX does not work"),"","");
	  return;
     }
     /* Register the effects we found */
     for (s=supported_effects,sn=supported_effect_names,map=sox_support_map; 
	  *s!=NULL; s++,sn++,map++)
	  if (*map) 
	       effect_register_add_effect(source_tag,*s,_(*sn),
					  "Chris Bagwell","");
}

static EffectDialog *sox_dialog_get_func(gchar *name, gchar source_tag, 
					 gpointer user_data)
{
     char **c;
     gboolean *b;
     EffectDialog *ed;
     if (!strcmp(name,NO_SOX)) {
	  ed = g_object_new(effect_dialog_get_type(),NULL);
	  effect_dialog_add_group
	       (ed,NULL,_("The SoX effects need the program \"sox\". When it is "
			  "installed and works, choose Rebuild Effect List in "
			  "the menu above the list."));
	  return ed;
     }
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
