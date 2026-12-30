/*
 * Copyright (C) 2005, Magnus Hjorth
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

#include "rateest.h"
#include "sound.h"

static guint samplerate;

/* Total number of frames logged */
static off_t total_written_frames;

/* The position is the clock, in frames from start_time, plus offset */
static gint64 start_time;
static off_t offset;

/* The lowest and highest offset according to the driver, in this and the last
 * period of WINDOW_USEC. Many drivers take data in blocks, and their answers
 * then differ by up to one block. */
#define WINDOW_USEC G_USEC_PER_SEC
static gboolean have_answer;
static gint64 window_time;
static off_t lowest[2],highest[2];
/* The largest block since the last reset. PipeWire's answers can stay wrong by
 * this much after its block size has changed. */
static off_t block;
/* The lowest offset in this and the last period of STEP_USEC. We can see a block
 * as several smaller steps if the driver takes it while we are writing. */
#define STEP_USEC (G_USEC_PER_SEC/100)
static gint64 recent_time;
static off_t recent[2];
/* The offset before the last interruption */
static off_t old_offset;

/* Last value returned by rateest_frames_played */
static off_t last_frames_played_value;


void rateest_init(guint output_samplerate)
{
     samplerate = output_samplerate;
     rateest_reset();
}

void rateest_reset(void)
{
     total_written_frames = 0;
     start_time = g_get_monotonic_time();
     offset = 0;
     have_answer = FALSE;
     block = 0;
     old_offset = 0;
     last_frames_played_value = 0;     
}

/* Calculate the position when no more than max frames can have been heard */
static off_t calc_position(off_t max)
{
     gint64 t;
     off_t clock,delay,o,low,high;
     t = g_get_monotonic_time();
     clock = (t-start_time) * samplerate / G_USEC_PER_SEC;
     if (clock+offset > max) {
	  /* The driver has run out of data and is silent now */
	  offset = max-clock;
	  have_answer = FALSE;
     }
     delay = output_delay();
     if (delay < 0 || delay > total_written_frames) return clock+offset;

     o = MIN(total_written_frames-delay,max) - clock;
     low = MIN(lowest[0],lowest[1]);
     high = MAX(highest[0],highest[1]);
     if (have_answer && o > high+samplerate/4) {
	  /* The last answers were too old, so forget them */
	  offset = CLAMP(old_offset,o,o+block);
	  have_answer = FALSE;
     } else if (!have_answer || o < low-(high-low)-samplerate/20) {
	  /* This is the first answer, or the sound has been interrupted, for
	   * example with the whole program */
	  old_offset = offset;
	  offset = o;
	  have_answer = FALSE;
     }
     if (!have_answer) {
	  lowest[0] = lowest[1] = recent[0] = recent[1] = o;
	  highest[0] = highest[1] = offset;
	  window_time = recent_time = t;
	  have_answer = TRUE;
     } else if (t-window_time > WINDOW_USEC) {
	  lowest[1] = lowest[0];
	  highest[1] = highest[0];
	  lowest[0] = highest[0] = o;
	  window_time = t;
     }
     lowest[0] = MIN(lowest[0],o);
     highest[0] = MAX(highest[0],o);
     if (t-recent_time > STEP_USEC) {
	  recent[1] = recent[0];
	  recent[0] = o;
	  recent_time = t;
     }
     recent[0] = MIN(recent[0],o);
     block = MAX(block,o-MIN(recent[0],recent[1]));
     /* Within the last block, the clock is better than the driver */
     high = MAX(highest[0],highest[1]);
     offset = CLAMP(offset,high-block,high);
     return clock+offset;
}

void rateest_log_data(guint frames)
{
     off_t old = total_written_frames;
     total_written_frames += frames;
     /* If all the old data has been heard, the new data starts now */
     calc_position(old);
}

off_t rateest_frames_written(void)
{
     return total_written_frames;
}

off_t rateest_frames_played(void)
{
     off_t o = calc_position(total_written_frames);
     last_frames_played_value = MAX(o,last_frames_played_value);
     return last_frames_played_value;
}
