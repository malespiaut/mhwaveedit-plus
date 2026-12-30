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

/* Replacements for the functions outside the core library that the core calls.
 * See coreui.h and sound.h. */

#include <config.h>

#include <time.h>

#include "coreui.h"
#include "sound.h"
#include "stubs.h"

int stub_message_count = 0;
char stub_message[1024];
GCallback stub_error_func = NULL;
int stub_answer = MR_OK;
gboolean stub_cancel = FALSE;
guint stub_output_space = 0;
gchar stub_output_data[65536];
guint stub_output_size = 0;
GCallback stub_output_ready = NULL;
off_t stub_delay = -1;
guint32 stub_output_rate = 0;
gint64 stub_time = 0;

/* ---- GLib ---- */

/* The core gets this one instead of GLib's */
gint64 g_get_monotonic_time(void)
{
     struct timespec ts;
     if (stub_time != 0) return stub_time;
     clock_gettime(CLOCK_MONOTONIC,&ts);
     return ts.tv_sec*(gint64)G_USEC_PER_SEC + ts.tv_nsec/1000;
}

/* ---- coreui.h ---- */

gboolean um_use_gtk = FALSE;

static void message(const char *msg)
{
     g_test_message("%s",msg);
     g_strlcpy(stub_message,msg,sizeof(stub_message));
     stub_message_count++;
}

void console_message(const char *msg) { message(msg); }
void console_perror(const char *msg) { message(msg); }
void user_error(char *msg)
{
     message(msg);
     if (stub_error_func != NULL) stub_error_func();
}
void user_perror(const char *msg) { message(msg); }
void user_warning(char *msg) { message(msg); }

int user_message(char *msg, int type)
{
     message(msg);
     return stub_answer;
}

void status_bar_begin_progress(StatusBar *sb, off_t progress_length,
			       gchar *description) { }
void status_bar_end_progress(StatusBar *sb) { }
gboolean status_bar_progress(StatusBar *sb, off_t progress)
{
     return stub_cancel;
}

off_t status_bar_get_progress(StatusBar *sb) { return 0; }

/* The tests must not get to the functions below. */

gint user_choice(gchar **choices, guint def, gchar *windowtitle,
		 gchar *windowtext)
{
     g_assert_not_reached();
}

Dataformat *rawdialog_execute(gchar *filename, gint filesize, guint *offset)
{
     g_assert_not_reached();
}

gpointer mp3_get_settings(void) { g_assert_not_reached(); }
gpointer create_error_window(gchar *command) { g_assert_not_reached(); }
void add_error_text(gpointer window, gchar *text) { g_assert_not_reached(); }

/* ---- sound.h ---- */

gint output_select_format(Dataformat *format, gboolean silent,
			  GCallback ready_func)
{
     if (stub_output_rate != 0 && format->samplerate != stub_output_rate)
	  return -1;
     stub_output_ready = ready_func;
     return 0;
}

gboolean output_suggest_format(Dataformat *format, Dataformat *result)
{
     *result = *format;
     result->samplerate = stub_output_rate;
     return TRUE;
}

gboolean output_stop(gboolean must_flush) { return TRUE; }
gboolean output_want_data(void) { return stub_output_space > 0; }
guint output_play(gchar *buffer, guint bufsize)
{
     bufsize = MIN(bufsize,stub_output_space);
     stub_output_space -= bufsize;
     /* The buffer is NULL when the player has nothing more to send */
     if (bufsize > 0 && 
	 bufsize <= sizeof(stub_output_data)-stub_output_size) {
	  memcpy(stub_output_data+stub_output_size,buffer,bufsize);
	  stub_output_size += bufsize;
     }
     return bufsize;
}
void output_clear_buffers(void) { stub_output_size = 0; }
off_t output_delay(void) { return stub_delay; }
