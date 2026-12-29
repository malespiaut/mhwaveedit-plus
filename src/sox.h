/*
 * Copyright (C) 2003 2004 2006, Magnus Hjorth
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


/* Detection of the SoX program and helpers for building its command lines. */

#ifndef SOX_H_INCLUDED
#define SOX_H_INCLUDED

#include <glib.h>
#include "dataformat.h"

/* The effects we have a user interface for, ending with NULL */
extern gchar *supported_effects[];
/* Tells for each entry in supported_effects if SoX has it */
extern gboolean sox_support_map[];
/* Major version * 100 + minor version */
extern int sox_version;

/* Runs SoX to set sox_version and sox_support_map. Returns TRUE on failure */
gboolean sox_detect(void);
gchar *sox_dialog_first_effect(void);
void sox_dialog_format_string(gchar *buf, guint bufsize, Dataformat *fmt);
/* Returns the effect to use for the sample rate conversion effect 'name' */
const gchar *sox_dialog_rate_effect(const gchar *name);
/* Returns TRUE on failure */
gboolean sox_dialog_selftest(void);

#endif
