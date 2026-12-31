/*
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

#ifndef STUBS_H_INCLUDED
#define STUBS_H_INCLUDED

#include "document.h"

/* Number of messages, warnings and errors the core has tried to show. */
extern int stub_message_count;

/* The last of them */
extern char stub_message[1024];

/* The last text for screen readers */
extern char stub_announcement[64];

/* Called by user_error */
extern GCallback stub_error_func;

/* The answer to all questions */
extern int stub_answer;

/* Set to TRUE to act as if the user cancels everything with a progress bar */
extern gboolean stub_cancel;

/* The user cancels at this time (see g_get_monotonic_time), unless it is 0 */
extern gint64 stub_cancel_time;

/* What the user chooses in the dialog for MP3 settings */
extern char *stub_mp3_settings;

/* What external programs have written to standard error */
extern char stub_program_errors[1024];

/* A sound driver that takes this number of bytes. The rest isn't played. */
extern guint stub_output_space;

/* The player's function for sending more */
extern GCallback stub_output_ready;

/* What was played since the buffers were last cleared, if it fits */
extern gchar stub_output_data[65536];
extern guint stub_output_size;

/* What output_delay returns */
extern off_t stub_delay;

/* The only sample rate that the driver takes, or 0 if it takes all */
extern guint32 stub_output_rate;

/* The time in microseconds that g_get_monotonic_time returns, unless it is 0 */
extern gint64 stub_time;

/* These run an operation in the worker thread and wait for the end */
Document *load_document(gchar *filename);
gboolean save_document(Document *d, gchar *filename); /* TRUE on failure */
gboolean run_document(Document *d, document_apply_proc proc, gpointer user_data);

#endif
