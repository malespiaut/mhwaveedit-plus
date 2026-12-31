/*
 * Copyright (C) 2002 2003 2004 2005 2008 2009 2010, Magnus Hjorth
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

#include "sound.h"
#include "inifile.h"
#include "coreui.h"
#include "gettext.h"
#include "mainloop.h"

gboolean output_byteswap_flag;
static gchar *output_byteswap_buffer=NULL;
static guint output_byteswap_bufsize=0;
gboolean sound_lock_driver;
static gboolean sound_delayed_quit=FALSE;
static Dataformat playing_format;
gboolean output_stereo_flag;
gchar *driver_option = NULL;
static GCallback output_ready_func=NULL,input_ready_func=NULL;
static char zerobuf[1024];
static int output_play_count;
static gboolean output_want_data_cached;

#ifdef HAVE_ALSALIB
  #include "sound-alsalib.c"
#endif

#ifdef HAVE_JACK
  #include "sound-jack.c"
#endif

#ifdef HAVE_PULSEAUDIO
#include "sound-pulse.c"
#endif

#include "sound-dummy.c"

static GList *input_supported_true(gboolean *complete)
{
     *complete = FALSE;
     return NULL;
}

struct sound_driver {
     gchar *name, *id;
     
     const SoundSetting *settings; /* NULL if there are none */
     void (*settings_changed)(void); /* NULL if they are read when needed */

     gboolean (*init)(gboolean silent);
     void (*quit)(void);

     gint (*output_select_format)(Dataformat *format, gboolean silent, 
				  GCallback ready_func);
     gboolean (*output_want_data)(void);
     guint (*output_play)(gchar *buffer, guint bufsize);
     gboolean (*output_stop)(gboolean);
     void (*output_clear_buffers)(void);
     off_t (*output_delay)(void); /* NULL if not known */
     gboolean (*output_suggest_format)(Dataformat *format, Dataformat *result);
     gboolean (*driver_needs_polling)(void);

     GList *(*input_supported_formats)(gboolean *complete);
     gint (*input_select_format)(Dataformat *format, gboolean silent, 
				 GCallback ready_func);
     void (*input_store)(Ringbuf *buffer);
     void (*input_stop)(void);   
     void (*input_stop_hint)(void);
     int (*input_overrun_count)(void);
};

static struct sound_driver drivers[] = {

#ifdef HAVE_ALSALIB
     { "ALSA", "alsa", alsa_settings, NULL, alsa_init, alsa_quit, 
       alsa_output_select_format,
       alsa_output_want_data, alsa_output_play, alsa_output_stop, 
       alsa_output_clear_buffers,alsa_output_delay,NULL,alsa_needs_polling,
       input_supported_true,  
       alsa_input_select_format, alsa_input_store, alsa_input_stop,
       /* No stop hint: snd_pcm_drain() never returns with the pulse plugin,
	* and the kernel refuses to give the last captured data after it. */
       NULL,alsa_input_overrun_count },     
#endif

#ifdef HAVE_JACK
     { "JACK", "jack", mhjack_settings, mhjack_settings_changed, mhjack_init, mhjack_quit, 
       mhjack_output_select_format,
       mhjack_output_want_data, mhjack_output_play, mhjack_output_stop, 
       mhjack_clear_buffers, mhjack_output_delay,
       mhjack_output_suggest_format,NULL,
       mhjack_input_supported_formats,  
       mhjack_input_select_format, mhjack_input_store, mhjack_input_stop,
       mhjack_input_stop, mhjack_get_xrun_count },
#endif

#ifdef HAVE_PULSEAUDIO

     { "PulseAudio", "pulse", pulse_settings, NULL,
       pulse_init, pulse_quit,
       pulse_output_select_format, pulse_output_want_data, pulse_output_play,
       pulse_output_stop, pulse_output_clear_buffers,
       pulse_output_delay, NULL,
       pulse_needs_polling, 
       pulse_input_supported_formats,
       pulse_input_select_format,pulse_input_store,pulse_input_stop,NULL,
       pulse_input_overrun_count
     },
       
#endif

     { N_("Dummy (no sound)"), "dummy", NULL, NULL, dummy_init, dummy_quit,
       dummy_output_select_format, 
       dummy_output_want_data, dummy_output_play, dummy_output_stop,
       dummy_output_clear_buffers, dummy_output_delay, NULL, NULL,
       dummy_input_supported_formats,
       dummy_input_select_format, dummy_input_store, dummy_input_stop }

};

static guint current_driver = 0;

/* Auto-detection order. */

static gchar *autodetect_order[] = { 
     /* Sound servers. These must auto-detect properly */
     "jack", "pulse", 
     /* "Direct" API:s that don't auto-detect properly. 
      * If compiled in they probably work. */
     "alsa", 
     /* Drivers that shouldn't be used unless everything else fails */
     "dummy", 
};

gchar *sound_driver_name(void)
{
     return _(drivers[current_driver].name);
}

gchar *sound_driver_id(void)
{
     return drivers[current_driver].id;
}

int sound_driver_index(void)
{
     return current_driver;
}

int sound_driver_index_from_id(gchar *id)
{
    int i;
    if (!strcmp(id,"default")) return 0;
    for (i=0; i<ARRAY_LENGTH(drivers); i++)
        if (!strcmp(drivers[i].id,id))
            return i;
    return -1;
}

gchar **sound_driver_names(void)
{
     gchar **c = g_new0(gchar *,ARRAY_LENGTH(drivers)+1);
     int i;
     for (i=0; i<ARRAY_LENGTH(drivers); i++)
	  c[i] = _(drivers[i].name);
     return c;
}

gchar *sound_driver_id_from_index(int index)
{
     return drivers[index].id;
}

const SoundSetting *sound_driver_settings(int index)
{
     return drivers[index].settings;
}

void sound_driver_settings_changed(int index)
{
     if (index != current_driver) return;
     sound_unlock_device();
     if (drivers[index].settings_changed != NULL)
	  drivers[index].settings_changed();
}

static void show_driver_error(gpointer msg)
{
     popup_error(msg);
     g_free(msg);
}

/* Returns the index of the first driver that works, after initializing it */
static int autodetect_driver(void)
{
     gchar **p;
     int i;
     for (p=autodetect_order; ; p++) {
	  for (i=0; i<ARRAY_LENGTH(drivers) && 
		    strcmp(drivers[i].id,*p); i++) { }
	  if (i == ARRAY_LENGTH(drivers)) continue;
	  if (drivers[i].init(TRUE)) return i;
     }
     g_assert_not_reached();
     return 0;
}

static void sound_init_driver(char *name)
{
     gchar *d;
     int i;

     /* Handle auto-detection */
     if (!strcmp(name,"auto")) {
	  current_driver = autodetect_driver();
	  return;
     }

     /* Set current_driver */
     for (i=0; i<ARRAY_LENGTH(drivers); i++) {
	  if (!strcmp(drivers[i].id,name)) {
	       current_driver = i;
	       break;
	  }
     }
     if (i == ARRAY_LENGTH(drivers)) {
	  sound_init_driver("auto");
	  d = g_strdup_printf(_("Invalid driver name: %s\nUsing '%s' driver "
				"instead"),name,sound_driver_name());
	  if (driver_option != NULL) {
	       user_error(d);
	       g_free(d);
	  } else {
	       /* Forget the invalid setting so this is only reported once */
	       inifile_set(INI_SETTING_SOUNDDRIVER,"auto");
	       /* The GUI isn't up yet, so show the message later */
	       mainloop_defer_once(show_driver_error,0,d);
	  }
	  return;
     }

     drivers[current_driver].init(FALSE);
}

void sound_init(void)
{
     gchar *c;
     sound_lock_driver = inifile_get_gboolean("soundLock",FALSE);
     output_byteswap_flag = inifile_get_gboolean("outputByteswap",FALSE);
     output_stereo_flag = inifile_get_gboolean("outputStereo",FALSE);
     if (driver_option != NULL)
	  c = driver_option;
     else {
	  c = inifile_get(INI_SETTING_SOUNDDRIVER, DEFAULT_DRIVER);
	  if (!strcmp(c,"default")) c = drivers[0].id;
     }

     sound_init_driver(c);

     /* Add sound_poll to main loop */
     mainloop_constant_source_add((constsource_cb)sound_poll,NULL,FALSE);

}

static void delayed_output_stop(void)
{
     drivers[current_driver].output_stop(FALSE);
     sound_delayed_quit=FALSE;
}

void sound_unlock_device(void)
{
     if (sound_delayed_quit) delayed_output_stop();
}

gboolean sound_driver_change(gchar *id)
{
     int i = sound_driver_index_from_id(id);
     if (i < 0)
	  i = autodetect_driver();
     else if (i != current_driver && !drivers[i].init(FALSE))
	  return TRUE;
     if (i == current_driver) return FALSE;
     sound_quit();
     current_driver = i;
     return FALSE;
}

void sound_quit(void)
{
     sound_unlock_device();
     drivers[current_driver].quit();
}

static void sound_output_ready_func(void);

gboolean sound_poll(void)
{
     int i=0;
     static int last_playcount;

     if (drivers[current_driver].driver_needs_polling!=NULL &&
	 !drivers[current_driver].driver_needs_polling() )
	  return -1;

     if (output_ready_func==NULL && input_ready_func==NULL)
	  return -1;

     if ((output_ready_func!=NULL || sound_delayed_quit) && 
	 output_want_data() && last_playcount != output_play_count) {
	  last_playcount = output_play_count;
	  sound_output_ready_func();
	  i=1;
     }
     if (input_ready_func != NULL) {
	  input_ready_func();
	  i=0;
     }

     return i;
}

/* We need to filter the output ready event if delayed stop mode is enabled */
static void sound_output_ready_func(void)
{
     output_want_data_cached = TRUE;
     if (sound_delayed_quit) {
	  while (output_want_data()) {
	       output_play(zerobuf,
			   sizeof(zerobuf)-
			   (sizeof(zerobuf)%playing_format.samplebytes));
	  }
     } else if (output_ready_func != NULL && output_want_data()) {
	  output_ready_func();
     } else if (output_ready_func != NULL) {
	  puts("output_ready_func called but !output_want_data");
     }
}

gint output_select_format(Dataformat *format, gboolean silent, 
			  GCallback ready_func)
{
     gint i;

     if (output_stereo_flag && format->channels==1) return -1;

     if (sound_delayed_quit) {
	  if (dataformat_equal(format,&playing_format)) {
	       sound_delayed_quit = FALSE;
	       output_ready_func = ready_func;
	       return FALSE;
	  }
	  else delayed_output_stop();
     }     

     /* Set up the variables before calling output_select_format, in
      * case the ready callback is called immediately */
     memcpy(&playing_format,format,sizeof(Dataformat));
     output_ready_func = ready_func;
     i = drivers[current_driver].output_select_format(format,silent,
						      sound_output_ready_func);
     if (i != 0) output_ready_func = NULL;

     output_play_count++;
     return i;
}

GList *input_supported_formats(gboolean *complete)
{
     if (drivers[current_driver].input_supported_formats != NULL)
	  return drivers[current_driver].input_supported_formats(complete);
     else {
	  *complete = TRUE;
	  return NULL;
     }
}

gboolean input_supported(void)
{
     gboolean b;
     GList *l;
     l = input_supported_formats(&b);
     if (l != NULL) {
	  g_list_foreach(l,(GFunc)g_free,NULL);
	  g_list_free(l);
	  return TRUE;
     } else
	  return !b;     
}

gint input_select_format(Dataformat *format, gboolean silent, 
			 GCallback ready_func)
{
     gint i;
     if (sound_delayed_quit) delayed_output_stop();
     i = drivers[current_driver].input_select_format(format,silent,ready_func);
     if (i == 0)
	  input_ready_func = ready_func;     
     return i;
}

gboolean output_stop(gboolean must_flush)
{
     output_ready_func = NULL;
     if (sound_lock_driver) {
	  if (must_flush)
	       while (output_play(NULL,0) > 0) { }
	  else
	       output_clear_buffers();    
	  sound_delayed_quit=TRUE;
	  return must_flush;
     } else {
	  return drivers[current_driver].output_stop(must_flush);
     }
}

gboolean output_want_data(void)
{
     if (!output_want_data_cached) 
	  output_want_data_cached = drivers[current_driver].output_want_data();
     return output_want_data_cached;
}

guint output_play(gchar *buffer, guint bufsize)
{     
     if (bufsize > 0)
	  output_want_data_cached = FALSE;
     if (output_byteswap_flag) {
	  if (output_byteswap_bufsize < bufsize) {
	       g_free(output_byteswap_buffer);
	       output_byteswap_buffer = g_malloc(bufsize);
	       output_byteswap_bufsize = bufsize;
	  }
	  memcpy(output_byteswap_buffer,buffer,bufsize);
	  byteswap(output_byteswap_buffer,playing_format.samplesize,bufsize);
	  buffer = output_byteswap_buffer;
     }
     if (bufsize > 0) output_play_count++;
     return drivers[current_driver].output_play(buffer,bufsize);
}

gboolean output_suggest_format(Dataformat *format, Dataformat *result)
{
     if (output_stereo_flag && format->channels==1) {
	  memcpy(result,format,sizeof(Dataformat));
	  result->channels = 2;
	  return TRUE;
     }

     if (drivers[current_driver].output_suggest_format)
	  return drivers[current_driver].output_suggest_format(format,result);
     else
	  return FALSE;
}

void input_stop(void)
{
     if (!sound_delayed_quit) 
     	  drivers[current_driver].input_stop();
     input_ready_func = NULL;
}

void input_store(Ringbuf *buffer)
{
     drivers[current_driver].input_store(buffer);
}

void output_clear_buffers(void)
{
     drivers[current_driver].output_clear_buffers();
}

off_t output_delay(void)
{
     /* The driver can't answer once output_stop has been called */
     if (output_ready_func == NULL ||
	 drivers[current_driver].output_delay == NULL)
	  return -1;
     return drivers[current_driver].output_delay();
}

void input_stop_hint(void)
{
     if (drivers[current_driver].input_stop_hint)
	  drivers[current_driver].input_stop_hint();
}

int input_overrun_count(void)
{
     if (drivers[current_driver].input_overrun_count)
	  return drivers[current_driver].input_overrun_count();
     else
	  return -1;
}
