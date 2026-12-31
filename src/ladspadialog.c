/*
 * Copyright (C) 2004 2005 2007 2008 2011, Magnus Hjorth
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
#include "inifile.h"
#include "ladspadialog.h"
#include "effectbrowser.h"
#include "spin.h"
#include "um.h"
#include "gettext.h"

static gchar *first_effect = NULL;

gchar *ladspa_dialog_first_effect(void)
{
     return first_effect;
}

#if defined(HAVE_LADSPA)

G_DEFINE_TYPE(LadspaDialog,ladspa_dialog,effect_dialog_get_type())

/* The largest whole number that a double can count up to */
#define INTEGER_MAX ((gdouble)(G_GINT64_CONSTANT(1)<<53))

/* Returns TRUE if there is both a lower and an upper limit */
static gboolean get_limits(LADSPA_PortRangeHint *prh, guint32 samplerate,
			   float *lower, float *upper)
{
     LADSPA_PortRangeHintDescriptor prhd = prh->HintDescriptor;
     *lower = prh->LowerBound;
     *upper = prh->UpperBound;
     if (LADSPA_IS_HINT_SAMPLE_RATE(prhd)) {
	  *lower *= samplerate;
	  *upper *= samplerate;
     }
     return LADSPA_IS_HINT_BOUNDED_BELOW(prhd) &&
	  LADSPA_IS_HINT_BOUNDED_ABOVE(prhd);
}

static void set_spin_limits(GtkSpinButton *spin, float lower, float upper)
{
     gdouble l = float_to_decimal(lower), u = float_to_decimal(upper);
     gdouble r = u - l;
     if (gtk_spin_button_get_digits(spin) == 0)
	  gtk_spin_button_set_range(spin,ceil(lower),floor(upper));
     else {
	  gtk_spin_button_set_increments(spin,r/100.0,r/4.0);
	  gtk_spin_button_set_climb_rate(spin,r/100.0);
	  gtk_spin_button_set_range(spin,l,u);
     }
     /* For the slider */
     g_object_notify(G_OBJECT(gtk_spin_button_get_adjustment(spin)),"value");
}

static gchar *control_key(LadspaEffect *eff, guint i)
{
     return g_strdup_printf("ladspa_%s_defaultControl%d",eff->id,i);
}

static Chunk *ladspa_dialog_proc(Chunk *chunk, StatusBar *bar, 
				 gpointer user_data)
{
     /* The list of effects can't be rebuilt while this runs */
     return ladspa_run_effect(chunk,bar,LADSPA_DIALOG(user_data)->effect,
			      dither_editing);
}

static void ladspa_dialog_done(gboolean failed, gpointer user_data)
{
     LadspaDialog *ld = LADSPA_DIALOG(user_data);
     guint i;
     gchar *c;
     /* The window may have been closed */
     if (!failed && gtk_widget_get_root(GTK_WIDGET(ld)) != NULL)
	  for (i=0; i<ld->effect->numports[1]; i++) {
	       c = g_strdup_printf("%f",ld->effect->ports[1][i].value);
	       gtk_label_set_text(GTK_LABEL(ld->settings[1][i]), c);
	       g_free(c);
	  }
     effect_browser_applied(failed,EFFECT_DIALOG(ld)->eb);
     g_object_unref(ld);
}

static gboolean ladspa_dialog_apply(EffectDialog *ed)
{
     LadspaDialog *ld = LADSPA_DIALOG(ed);
     guint i,j,k;
     GtkSpinButton *sb;
     gchar *c,*d;
     g_autofree gboolean *output_mapped = g_new0(gboolean,ld->channels);
     gboolean is_tb;
     float f,l,u;
     Document *doc = EFFECT_BROWSER(ed->eb)->dl->selected;
     Chunk *chunk = doc->chunk;
     LADSPA_PortRangeHintDescriptor prhd;

     for (i=0; i<ld->effect->numports[0]; i++) {
	  is_tb = FALSE;
	  if (GTK_IS_SPIN_BUTTON(ld->settings[0][i])) {
	       sb = GTK_SPIN_BUTTON(ld->settings[0][i]);
	       if (effect_dialog_check_spin(sb,ld->effect->ports[0][i].name))
		    return TRUE;
	       f = gtk_spin_button_get_value(sb);
	  } else {
	       f = adw_switch_row_get_active
		    (ADW_SWITCH_ROW(ld->settings[0][i])) ? 1.0 : 0.0;
	       is_tb = TRUE;
	  }
	  prhd = ld->effect->ports[0][i].prh.HintDescriptor;
	  get_limits(&(ld->effect->ports[0][i].prh),chunk->format.samplerate,
		     &l,&u);
	  if (LADSPA_IS_HINT_BOUNDED_BELOW(prhd) && f < l) {
	       c = g_strdup_printf(_("Value for '%s' must not be below %f"),
				   ld->effect->ports[0][i].name,l);
	       tell_user(ed,c);
	       g_free(c);
	       return TRUE;
	  }
	  if (LADSPA_IS_HINT_BOUNDED_ABOVE(prhd) && f > u) {
	       c = g_strdup_printf(_("Value for '%s' must not be above %f"),
				   ld->effect->ports[0][i].name,
				   u);
	       tell_user(ed,c);
	       g_free(c);
	       return TRUE;
	  }
	  c = control_key(ld->effect,i);
	  if (is_tb) inifile_set_gboolean(c, f != 0.0);
	  else inifile_set_gfloat(c, f);
	  ld->effect->ports[0][i].value = f;
     }

     for (j=2; j<4; j++)
	  for (i=0; i<ld->effect->numports[j]; i++) {

	       k = adw_combo_row_get_selected
		    (ADW_COMBO_ROW(ld->settings[j][i]));

	       d = g_strdup_printf("ladspa_%s_default%s%d",ld->effect->id,
				   (j==2)?"Input":"Output",i);
	       if (k >= ld->channels) {
		    ld->effect->ports[j][i].map = -1;
		    ld->effect->ports[j][i].value = 0.0;
		    inifile_set_gint32(d,-1);
		    g_free(d);
		    continue;
	       }
	       g_assert(ld->channels == chunk->format.channels);
	       g_assert(k < ld->channels);
	       if (j==3){
		    if (output_mapped[k]) {
			 g_free(d);
			 d = g_strdup_printf
			      (_("You have mapped more than one "
			       "output port to channel '%s'. You "
			       "can only map one output port to "
			       "each channel."),channel_name(k,ld->channels));
			 tell_user(ed,d);
			 g_free(d);
			 return TRUE;
		    } else output_mapped[k] = TRUE;
	       }
	       ld->effect->ports[j][i].map = k;
	       inifile_set_guint32(d,k);
	       g_free(d);
	  }

     ld->effect->keep = adw_switch_row_get_active(ld->keep);
     c = g_strdup_printf("ladspa_%s_defaultKeep",ld->effect->id);
     inifile_set_gboolean(c,ld->effect->keep);
     g_free(c);
     
     g_object_ref(ed->eb);
     document_run(doc,ladspa_dialog_proc,TRUE,ladspa_dialog_done,
		  g_object_ref(ld));
     return FALSE;
}

static void ladspa_dialog_target_changed(EffectDialog *ed) 
{
     LadspaDialog *ld = LADSPA_DIALOG(ed);
     EffectBrowser *eb = EFFECT_BROWSER(ed->eb);
     guint i;
     float l,u;
     /* puts("ladspa_dialog_target_changed");      */
     if (ld->channels != eb->dl->format.channels) {
	  effect_browser_invalidate_effect(eb,ld->effect->id,'L');     
	  return;
     }
     /* Some limits depend on the sample rate */
     for (i=0; i<ld->effect->numports[0]; i++)
	  if (GTK_IS_SPIN_BUTTON(ld->settings[0][i]) &&
	      get_limits(&(ld->effect->ports[0][i].prh),
			 eb->dl->format.samplerate,&l,&u))
	       set_spin_limits(GTK_SPIN_BUTTON(ld->settings[0][i]),l,u);
}

static float default_value(LADSPA_PortRangeHint *prh, float l, float u)
{
     LADSPA_PortRangeHintDescriptor prhd = prh->HintDescriptor;
     double w = 0.0;
     if (LADSPA_IS_HINT_DEFAULT_MINIMUM(prhd)) return l;
     if (LADSPA_IS_HINT_DEFAULT_LOW(prhd)) w = 0.25;
     if (LADSPA_IS_HINT_DEFAULT_MIDDLE(prhd)) w = 0.5;
     if (LADSPA_IS_HINT_DEFAULT_HIGH(prhd)) w = 0.75;
     if (w > 0.0) {
	  if (LADSPA_IS_HINT_LOGARITHMIC(prhd))
	       return exp(log(l)*(1.0-w) + log(u)*w);
	  else
	       return l*(1.0-w) + u*w;
     }
     if (LADSPA_IS_HINT_DEFAULT_MAXIMUM(prhd)) return u;
     if (LADSPA_IS_HINT_DEFAULT_0(prhd)) return 0.0;
     if (LADSPA_IS_HINT_DEFAULT_1(prhd)) return 1.0;
     if (LADSPA_IS_HINT_DEFAULT_100(prhd)) return 100.0;
     if (LADSPA_IS_HINT_DEFAULT_440(prhd)) return 440.0;
     if (LADSPA_IS_HINT_BOUNDED_BELOW(prhd)) return l;
     if (LADSPA_IS_HINT_BOUNDED_ABOVE(prhd)) return u;
     return 0.0;
}

/* The hints of the port decide what the control looks like */
static GtkWidget *add_control(GtkWidget *group, LadspaEffect *eff, guint i,
			      guint32 samplerate)
{
     LadspaPort *port = &(eff->ports[0][i]);
     LADSPA_PortRangeHintDescriptor prhd = port->prh.HintDescriptor;
     g_autofree gchar *key = control_key(eff,i);
     GtkWidget *w,*scale = NULL;
     gboolean has_limits;
     float f,l,u;

     if (LADSPA_IS_HINT_TOGGLED(prhd)) {
	  w = adw_switch_row_new();
	  adw_switch_row_set_active
	       (ADW_SWITCH_ROW(w),
		inifile_get_gboolean(key,LADSPA_IS_HINT_DEFAULT_1(prhd)));
	  effect_dialog_add_row(group,w,port->name);
	  return w;
     }

     has_limits = get_limits(&(port->prh),samplerate,&l,&u);
     f = inifile_get_gfloat(key,default_value(&(port->prh),l,u));
     if (LADSPA_IS_HINT_INTEGER(prhd))
	  w = int_spin_new(trunc(f),-INTEGER_MAX,INTEGER_MAX);
     else
	  w = float_spin_new(f,1.0);
     if (has_limits) {
	  set_spin_limits(GTK_SPIN_BUTTON(w),l,u);
	  scale = spin_scale_new(GTK_SPIN_BUTTON(w),
				 LADSPA_IS_HINT_LOGARITHMIC(prhd) && l > 0.0);
     }
     effect_dialog_add_spin(group,port->name,w,scale,NULL);
     return w;
}

static void ladspa_dialog_setup(EffectDialog *ed)
{
     LadspaDialog *ld = LADSPA_DIALOG(ed);
     LadspaEffect *eff;
     GtkWidget *group,*w;
     GtkStringList *channels;
     guint i,k,n,q;
     gint j;
     gchar *ch;
     Dataformat *format = &(EFFECT_BROWSER(ed->eb)->dl->format);

     ld->effect = eff = ladspa_find_effect(ed->effect_name);
     g_assert(eff != NULL);
     for (n=0; n<4; n++)
	  if (eff->numports[n] > 0)
	       ld->settings[n] = g_new(GtkWidget *,eff->numports[n]);

     /* The title of the page can be too short for the name */
     ch = g_strdup_printf(_("%s\nAuthor: %s\nCopyright: %s"),eff->name,
			  eff->maker,eff->copyright);
     effect_dialog_add_group(ed,NULL,ch);
     g_free(ch);

     if (eff->numports[0] > 0) {
	  group = effect_dialog_add_group(ed,_("Input controls"),NULL);
	  for (i=0; i<eff->numports[0]; i++)
	       ld->settings[0][i] = add_control(group,eff,i,
						format->samplerate);
     }

     if (eff->numports[1] > 0) {
	  group = effect_dialog_add_group(ed,_("Output controls"),NULL);
	  for (i=0; i<eff->numports[1]; i++) {
	       w = adw_action_row_new();
	       ld->settings[1][i] = gtk_label_new("--");
	       adw_action_row_add_suffix(ADW_ACTION_ROW(w),
					 ld->settings[1][i]);
	       effect_dialog_add_row(group,w,eff->ports[1][i].name);
	  }
     }

     ld->channels = k = format->channels;
     channels = gtk_string_list_new(NULL);
     for (i=0; i<k; i++)
	  gtk_string_list_append(channels,channel_name(i,k));
     gtk_string_list_append(channels,_("None"));

     for (n=0; n<2; n++) {
	  if (eff->numports[n+2] == 0) continue;
	  group = effect_dialog_add_group(ed,n==0 ? _("Input audio") : 
					  _("Output audio"),NULL);
	  for (i=0; i<eff->numports[n+2]; i++) {
	       ld->settings[n+2][i] = w = adw_combo_row_new();
	       adw_combo_row_set_model(ADW_COMBO_ROW(w),
				       G_LIST_MODEL(channels));
	       effect_dialog_add_row(group,w,eff->ports[n+2][i].name);

	       ch = g_strdup_printf("ladspa_%s_default%s%d",eff->id,
				    (n==0)?"Input":"Output",i);	       

	       q = (i < k) ? i : k;	       
	       j = inifile_get_gint32(ch,q); 
	       g_free(ch);
	       if (j <= -1) 
		    j = k;
	       else if (j >= k) {
		    j = q;
	       }
	       adw_combo_row_set_selected(ADW_COMBO_ROW(w),j);
	  }
     }
     g_object_unref(channels);

     group = effect_dialog_add_group(ed,NULL,NULL);
     w = adw_switch_row_new();
     effect_dialog_add_row(group,w,_("Keep data in unmapped output channels"));
     ch = g_strdup_printf("ladspa_%s_defaultKeep",eff->id);
     ld->keep = ADW_SWITCH_ROW(w);
     adw_switch_row_set_active(ld->keep,inifile_get_gboolean(ch,TRUE));
     g_free(ch);
}

static void ladspa_dialog_dispose(GObject *obj)
{
     LadspaDialog *ld = LADSPA_DIALOG(obj);
     /* puts("ladspa_dialog_dispose"); */
     guint i;
     for (i=0; i<4; i++) {
	  g_free(ld->settings[i]);
	  ld->settings[i] = NULL;
     }
     G_OBJECT_CLASS(ladspa_dialog_parent_class)->dispose(obj);
}

static void ladspa_dialog_class_init(LadspaDialogClass *klass)
{
     EFFECT_DIALOG_CLASS(klass)->apply = ladspa_dialog_apply;
     EFFECT_DIALOG_CLASS(klass)->setup = ladspa_dialog_setup;
     EFFECT_DIALOG_CLASS(klass)->target_changed = ladspa_dialog_target_changed;
     G_OBJECT_CLASS(klass)->dispose = ladspa_dialog_dispose;
}

static void ladspa_dialog_init(LadspaDialog *obj)
{
     /* Wait with initialisation until the setup signal */
}

static void register_func(LadspaEffect *eff)
{
     effect_register_add_effect('L', eff->id, eff->name, eff->maker,
				eff->filename);
     if (first_effect == NULL) first_effect = eff->id;
}

static void ladspa_dialog_rebuild(gchar source_tag, gpointer user_data)
{
     ladspa_rescan();
     ladspa_foreach_effect(register_func);
}

static EffectDialog *ladspa_dialog_get(gchar *name, gchar source_tag,
				       gpointer user_data)
{
     if (ladspa_find_effect(name) == NULL) return NULL;
     return EFFECT_DIALOG(g_object_new(ladspa_dialog_get_type(),NULL));
}

void ladspa_dialog_register(void)
{
     effect_register_add_source(N_("LADSPA Plugin"),'L',ladspa_dialog_rebuild,
				NULL,ladspa_dialog_get,NULL);
}

#else /* matches #if defined(HAVE_LADSPA) */

void ladspa_dialog_register(void)
{
}

#endif /* defined(HAVE_LADSPA) */
