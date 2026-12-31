/*
 * Copyright (C) 2002 2003 2004 2005 2010 2012, Magnus Hjorth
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

#include "main.h"
#include "formatselector.h"
#include "inifile.h"
#include "gettext.h"

G_DEFINE_TYPE(FormatSelector,format_selector,
	      ADW_TYPE_PREFERENCES_GROUP)

#define DEFAULT_CHANS 2
#define DEFAULT_RATE 44100

static void format_selector_class_init(FormatSelectorClass *klass)
{
}

static void samplesize_changed(AdwComboRow *row, GParamSpec *pspec,
			       FormatSelector *fs)
{
     guint i = adw_combo_row_get_selected(row);
     gtk_widget_set_sensitive(GTK_WIDGET(fs->sign_combo),(i<4));
     gtk_widget_set_sensitive(GTK_WIDGET(fs->packing_combo),(i==2));
     if (i == 0)
	  adw_combo_row_set_selected(fs->sign_combo,0);
     else if (i < 4)
	  adw_combo_row_set_selected(fs->sign_combo,1);
     else
	  adw_combo_row_set_selected(fs->endian_combo,
				     dataformat_sample_t.bigendian?1:0);
}

static AdwComboRow *add_combo(FormatSelector *fs, const gchar *title, 
			      const gchar **items)
{
     GtkWidget *row = adw_combo_row_new();
     GtkStringList *l = gtk_string_list_new(NULL);
     for (; *items!=NULL; items++) gtk_string_list_append(l,_(*items));
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),title);
     adw_combo_row_set_use_subtitle(ADW_COMBO_ROW(row),TRUE);
     adw_combo_row_set_model(ADW_COMBO_ROW(row),G_LIST_MODEL(l));
     g_object_unref(l);
     adw_preferences_group_add(ADW_PREFERENCES_GROUP(fs),row);
     return ADW_COMBO_ROW(row);
}

static void format_selector_init(FormatSelector *fs)
{
     static const gchar *none[] = { NULL };
     static const gchar *types[] = {
	  N_("8 bit PCM"), N_("16 bit PCM"), N_("24 bit PCM"), 
	  N_("32 bit PCM"), N_("Floating-point, single"), 
	  N_("Floating-point, double"), NULL };
     static const gchar *signs[] = { N_("Unsigned"), N_("Signed"), NULL };
     static const gchar *endians[] = { N_("Little endian"), N_("Big endian"), 
				       NULL };
     static const gchar *packings[] = { N_("Packed"), N_("Top bytes"), 
					N_("Bottom bytes"), NULL };
     GtkWidget *row,*w;
     GtkStringList *l;
     guint i;

     fs->channel_combo = add_combo(fs,_("Channels"),none);
     l = GTK_STRING_LIST(adw_combo_row_get_model(fs->channel_combo));
     for (i=1; i<9; i++) gtk_string_list_append(l,channel_format_name(i));
     adw_combo_row_set_selected(fs->channel_combo,DEFAULT_CHANS-1);
     fs->samplesize_combo = add_combo(fs,_("Sample Type"),types);
     fs->sign_combo = add_combo(fs,_("Signedness"),signs);
     fs->endian_combo = add_combo(fs,_("Endianness"),endians);
     fs->packing_combo = add_combo(fs,_("Alignment"),packings);
     gtk_widget_set_sensitive(GTK_WIDGET(fs->packing_combo),FALSE);
     g_signal_connect(fs->samplesize_combo,"notify::selected",
		      G_CALLBACK(samplesize_changed),fs);

     row = adw_action_row_new();
     adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),_("Sample Rate"));
     w = int_spin_new(DEFAULT_RATE,1000,500000);
     gtk_editable_set_width_chars(GTK_EDITABLE(w),6);
     gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
     spin_activates_default(GTK_SPIN_BUTTON(w));
     fs->rate_box = GTK_SPIN_BUTTON(w);
     adw_action_row_add_suffix(ADW_ACTION_ROW(row),w);
     adw_action_row_add_suffix(ADW_ACTION_ROW(row),gtk_label_new(_("Hz")));
     adw_action_row_set_activatable_widget(ADW_ACTION_ROW(row),w);
     spin_describe_unit(GTK_SPIN_BUTTON(w),_("Hz"));
     gtk_widget_set_focusable(row,FALSE);
     adw_preferences_group_add(ADW_PREFERENCES_GROUP(fs),row);
}

GtkWidget *format_selector_new(void)
{
     return g_object_new(format_selector_get_type(),NULL);
}

int format_type_index(Dataformat *fmt)
{
     if (fmt->type != DATAFORMAT_PCM) 
	  return fmt->samplesize == sizeof(float) ? 4 : 5;
     return (fmt->samplesize == 4 && fmt->packing != 0) ? 2 : fmt->samplesize-1;
}

void format_set_type(Dataformat *result, int type, int packing)
{
     if (type<4) {
	  result->type = DATAFORMAT_PCM;
	  result->packing = (type == 2) ? packing : 0;
	  if (type == 2)
	       result->samplesize = (packing != 0)?4:3;
	  else
	       result->samplesize = type+1;
     } else {
	  result->type = DATAFORMAT_FLOAT;
	  result->samplesize = (type>4)?sizeof(double):sizeof(float);
     }
}

void format_selector_set(FormatSelector *fs, Dataformat *fmt)
{
     adw_combo_row_set_selected(fs->samplesize_combo, format_type_index(fmt));
     if (fmt->type == DATAFORMAT_PCM) {
	  adw_combo_row_set_selected(fs->packing_combo, 
			      (fmt->samplesize == 4) ? fmt->packing : 0);
	  adw_combo_row_set_selected(fs->sign_combo, fmt->sign?1:0);
     }
     adw_combo_row_set_selected(fs->endian_combo, fmt->bigendian?1:0);
     adw_combo_row_set_selected(fs->channel_combo, fmt->channels-1);
     int_spin_set(fs->rate_box, fmt->samplerate);
}

void format_selector_get(FormatSelector *fs, Dataformat *result)
{
     format_set_type(result,adw_combo_row_get_selected(fs->samplesize_combo),
		     adw_combo_row_get_selected(fs->packing_combo));
     result->sign = adw_combo_row_get_selected(fs->sign_combo);
     result->bigendian = adw_combo_row_get_selected(fs->endian_combo);
     result->channels = adw_combo_row_get_selected(fs->channel_combo)+1;
     spin_check(fs->rate_box,_("sample rate"));
     result->samplerate = gtk_spin_button_get_value(fs->rate_box);
     result->samplebytes = result->samplesize * result->channels;
}

void format_selector_set_from_inifile(FormatSelector *fs, gchar *ini_prefix)
{
     Dataformat fmt;
     if (dataformat_get_from_inifile(ini_prefix,TRUE,&fmt))
	  format_selector_set(fs,&fmt);
}

gboolean format_selector_check(FormatSelector *fs)
{
     return spin_check(fs->rate_box,_("sample rate"));
}
