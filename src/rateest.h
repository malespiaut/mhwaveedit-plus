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


/* Code for calculating how much of the written data has been heard, from what
 * the sound driver says is still waiting and the clock. */

#ifndef RATEEST_H_INCLUDED
#define RATEEST_H_INCLUDED

#include "util.h"

/* Setup for a new sample rate and reset */
void rateest_init(guint output_samplerate);
/* Start counting from zero again */
void rateest_reset(void);
/* Call this whenever data has been sent to sound driver, or to account for
 * data sent earlier */
void rateest_log_data(guint frames);
/* Number of logged written frames. */
off_t rateest_frames_written(void);
/* Number of frames that have been heard. Never goes down until the next
 * reset. */
off_t rateest_frames_played(void);


#endif
