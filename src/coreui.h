/*
 * Copyright (C) 2002 2003 2004 2005 2006 2007 2009 2011 2012, Magnus Hjorth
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

/* The functions the core calls to reach the user interface. This is the only 
 * header shared from the user interface to the core, and it must not need GTK. 
 * 
 * The functions are plain functions resolved by the linker, so a program that 
 * uses the core without the user interface must supply its own versions. See 
 * tests/stubs.c for an example, and HACKING for the other functions that the 
 * core library needs. */

#ifndef COREUI_H_INCLUDED
#define COREUI_H_INCLUDED

#include <sys/types.h>
#include <glib.h>
#include "dataformat.h"

/* The worker thread (see worker.h) can call all of these. The main thread shows the
 * questions while the worker waits for the answer. Functions that return an answer
 * or a window are only for the worker thread. */

/* ---- Progress display (statusbar.c) ---- */

/* The core only passes pointers to this around. */
typedef struct _StatusBar StatusBar;

/* Go into progress mode. If called when already in progress mode,
   description may be NULL. In that case, the old description is kept. */
void status_bar_begin_progress(StatusBar *sb, off_t progress_length,
			       gchar *description);

/* When in progress mode, switches the status bar back into regular mode.
 * Otherwise, does nothing. In the worker thread it does nothing either, because
 * the operation may have more parts. */
void status_bar_end_progress(StatusBar *sb);

/* Update progress indicator. The status bar must be in progress mode
 * when this is called. Only for the worker thread. Returns TRUE if the user has
 * cancelled. */
gboolean status_bar_progress(StatusBar *sb, off_t progress);

/* Returns the sum of the progress values passed to status_bar_progress since 
 * status_bar_begin_progress. */
off_t status_bar_get_progress(StatusBar *sb);

/* Screen readers say the text. Only for the main thread. */
void status_bar_announce(StatusBar *sb, const gchar *text);

/* Returns the number of status bars in progress mode. Only for the main thread. */
int status_bar_progress_count(void);

/* ---- Messages and questions (um.c) ---- */

#define UM_OK 0
#define UM_YESNOCANCEL 1
#define UM_OKCANCEL 2

#define MR_OK 0
#define MR_YES 1
#define MR_NO 2
#define MR_CANCEL 3

/* If FALSE, messages go to standard error instead of a dialog, and user_message 
 * may only be used with UM_OK. Each thread has its own value. It's only TRUE in the
 * main thread and in the worker thread. */
extern _Thread_local gboolean um_use_gtk;

/* These output to standard error */
void console_message(const char *msg);
void console_perror(const char *msg);

/* In the worker thread, these return when the user has answered. In the main thread
 * they return at once and the message is shown later, so user_message may only be
 * used with UM_OK there. user_message returns one of the MR_ values. */
int user_message(char *msg, int type);
void user_info(char *msg);
void user_error(char *msg);
void user_perror(const char *msg);
void user_warning(char *msg);
/* Same as user_error but returns immediately. Only for the main thread. */
void popup_error(char *msg);

/* Lets the user select one of the strings in the NULL-terminated list choices. 
 * Returns the index, or -1 if the user cancelled. */
gint user_choice(gchar **choices, guint def, gchar *windowtitle, 
		 gchar *windowtext);

/* ---- File formats (rawdialog.c, mp3dialog.c) ---- */

/* Asks for the format of a file with raw data. Returns the format (valid until 
 * the next call, must not be freed) and sets offset to the number of bytes to 
 * skip, or returns NULL if the user cancelled. */
Dataformat *rawdialog_execute(gchar *filename, off_t filesize, guint *offset);

/* Asks for the MP3 encoder settings. Returns the command line arguments for 
 * lame (free with g_free) or NULL if the user cancelled. */
gpointer mp3_get_settings(void);

/* ---- Process output (pipedialog.c) ---- */

/* Opens a window showing the error output of a process. Returns a handle to 
 * pass to add_error_text. */
gpointer create_error_window(gchar *command);
void add_error_text(gpointer window, gchar *text);

#endif
