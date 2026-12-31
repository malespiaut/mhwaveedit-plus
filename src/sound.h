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


#ifndef OUTPUT_H_INCLUDED
#define OUTPUT_H_INCLUDED

#include <glib-object.h>
#include "util.h"
#include "dataformat.h"
#include "ringbuf.h"



/* Possible states for sound driver:
   1. Uninitialized (starting state)
   2. Idle
   3. Playing (or waiting for output)
   4. Recording
   5. Quitted (ending state)
*/

/* Global variable for selecting whether the sound driver should "lock" itself
 * onto the device. 
 */

extern gboolean sound_lock_driver;

/* Flag that decides whether output data should be byte-swapped. */

extern gboolean output_byteswap_flag;

/* Flag that will refuse to play mono files and suggest stereo instead */

extern gboolean output_stereo_flag;

/* Sound driver selected on the command line, or NULL */

extern gchar *driver_option;

/* ---------------------------------
   Functions available in all states 
   --------------------------------- */


/* Returns the name of the current output driver. The string should not be 
 * freed or modified.
 */

gchar *sound_driver_name(void);


/* Returns the ID of the current output driver. The string should not be
 * freed or modified.
 */

gchar *sound_driver_id(void);


/* Returns the index of the current output driver. */

int sound_driver_index(void);


/* Returns the index of a driver ID from the settings, or -1 if it is "auto" or
 * not a valid driver ID.
 */

int sound_driver_index_from_id(gchar *id);


gchar *sound_driver_id_from_index(int index);


/* Returns the names of all drivers for the user, ending with NULL. The strings
 * should not be freed.
 */

gchar **sound_driver_names(void);


/* A setting of a sound driver, for the Preferences window */

typedef struct {
     enum { SOUND_SETTING_SWITCH, SOUND_SETTING_NUMBER, SOUND_SETTING_TEXT } type;
     /* If there are several, %d in the key is the number, starting with 1 */
     gchar *key;
     guint count;
     gchar *title,*subtitle;
     guint32 value,max;		/* Default, largest number or length of a text */
     gchar *text;		/* Default, %c is the result of channel_char() */
} SoundSetting;


/* Returns the settings of a sound driver, ending with one without a key, or NULL
 * if it has none.
 */

const SoundSetting *sound_driver_settings(int index);


/* Call this after a setting of the driver has been changed in the settings
 * file. It may be playing.
 */

void sound_driver_settings_changed(int index);



/* ----------------------------------------------
 * Functions available in state 1 (Uninitialized) 
 * ---------------------------------------------- */


/* Sound module initialization.
 * Called before gtk_init.
 * Changes state to state 2 (Idle).
 */

void sound_init(void);




/* -------------------------------------
 * Functions available in state 2 (Idle)
 * ------------------------------------- */


/* For sound drivers that need periodic polling, this function checks for 
 * readiness and calls the appropriate callbacks 
 * Returns -1 if polling again periodically is not needed,
 * 0 if no work was done
 * +1 if work was done.  */

gint sound_poll(void);

/* Switches to another driver. The id can be "auto". If it doesn't work, it shows
 * a message, continues with the old driver and returns TRUE.
 */

gboolean sound_driver_change(gchar *id);


/* Closes the device if sound_lock_driver keeps it open */

void sound_unlock_device(void);


/* Sound module cleanup.
 * Changes state to state 5 (Quitted)
 */

void sound_quit(void);


/* Select which format to play and setup playing.
 * If the format isn't supported by the driver, the function does nothing and 
 * returns <0 if no message displayed or >0 if message was displayed. 
 * Changes state to state 3 (Playing) and returns FALSE if successful
 *
 * ready_func will be called whenever new data can be written.
 * ready_func is "edge-triggered", that is it is only called once and will not
 * be called again until you have called output_play with bufsize>0
 */

gint output_select_format(Dataformat *format, gboolean silent, 
			  GCallback ready_func);


/* Suggest a format to use for playing back data of the input format.
 * Returns FALSE if no suggestion is available */
gboolean output_suggest_format(Dataformat *format, Dataformat *result);


/* output_stop() - does nothing in this state */


/* Returns TRUE if input is supported by the driver. 
 * The other input_*-routines will not be called if this function returns FALSE
 * Can also be called in states 3 and 4, and must not disturb them.
 */

gboolean input_supported(void);


/* Returns a list of supported input formats. *complete is set to true if
 * these are the only formats supported. 
 * Can also be called in states 3 and 4, and must not disturb them. */

GList *input_supported_formats(gboolean *complete);

/* Select which format to record and setup recording.
 * If the format isn't supported by the driver, the function does nothing and 
 * returns <0 if no message displayed or >0 if message was displayed. 
 * Changes state to state 4 (Recording) and returns FALSE if successful. 
 * ready_func will be called when there is new data available. 
 *
 * On some drivers, ready_func may not be called until one call to input_store
 * has been made. Therefore, you should make sure to call input_store
 * once after this call succeeded.
 */

gint input_select_format(Dataformat *format, gboolean silent, 
			 GCallback ready_func);



/* input_stop() - does nothing in this state */





/* ----------------------------------------
 * Functions available in state 3 (Playing)
 * ---------------------------------------- */


/* Stops playback.
 * Changes state to state 2 (Idle).
 * Can also be called in state 2, but should do nothing in that case.
 *
 * If must_flush is true the call will output all currently buffered
 * data before stopping. If must_flush is false it can still do so if
 * the driver's buffers are small.
 *
 * Returns true if all buffered output was sent. 
 */

gboolean output_stop(gboolean must_flush);


/* Returns TRUE iff it's possible to output more data (with output_play) */

gboolean output_want_data(void); 

/* Wait for output_want_data to return TRUE or a timeout expires. This call is
 * not supported on all drivers. It returns FALSE immediately if the call is not
 * supported
 */

gboolean output_wait(guint timeout);

/* Send as much data as possible to the output device.
 * Return the amount of data sent. 
 *
 * If bufsize=0 and buffer=NULL, the driver will go into "drain
 * mode". Each time it is called again with bufsize=0 and buffer=NULL,
 * some drivers will return the amount of data left in the buffers, 
 * some return non-zero if drain is incomplete, and zero for complete
 * some return always zero
 * Calling output_play with data cancels the drain process.
 */

guint output_play(gchar *buffer, guint bufsize);

/* Skips currently buffered data so we can start playing new data as quickly as
 * possible.
 */

void output_clear_buffers(void);

/* Returns the number of frames that have been sent with output_play but haven't
 * been heard yet, or -1 if it isn't known. This doesn't wait for the sound
 * server, so it can be called often.
 */

off_t output_delay(void);



/* ------------------------------------------
 * Functions available in state 4 (Recording)
 * ------------------------------------------ */


/* Stops recording.
 * Changes state to state 2 (Idle).
 * Can also be called in state 2, but should do nothing in that case.
 */

void input_stop(void);


/* Hints to the sound driver that we're about to stop and we really don't want 
 * to gather any new data. */

void input_stop_hint(void);


/* Stores recorded data into the buffer parameter. */

void input_store(Ringbuf *buffer);

/* Returns number of input overruns since recording started or -1 if unknown. 
 */

int input_overrun_count(void);



#endif
