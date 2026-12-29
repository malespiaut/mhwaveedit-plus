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
 * See coreui.h, mainloop.h and sound.h. There is no main loop and no sound
 * here, so code that needs them can't be tested with these stubs. */

#include <config.h>

#include "coreui.h"
#include "mainloop.h"
#include "sound.h"
#include "stubs.h"

int stub_message_count = 0;

/* ---- coreui.h ---- */

gboolean um_use_gtk = FALSE;

static void message(const char *msg)
{
     g_test_message("%s",msg);
     stub_message_count++;
}

void console_message(const char *msg) { message(msg); }
void console_perror(const char *msg) { message(msg); }
void user_error(char *msg) { message(msg); }
void user_perror(const char *msg) { message(msg); }
void user_warning(char *msg) { message(msg); }

int user_message(char *msg, int type)
{
     message(msg);
     return MR_OK;
}

void status_bar_begin_progress(StatusBar *sb, off_t progress_length,
			       gchar *description) { }
void status_bar_end_progress(StatusBar *sb) { }
gboolean status_bar_progress(StatusBar *sb, off_t progress) { return FALSE; }
off_t status_bar_get_progress(StatusBar *sb) { return 0; }

/* The tests must not get to the functions below. */

gint user_choice(gchar **choices, guint def, gchar *windowtitle,
		 gchar *windowtext, gboolean allow_cancel)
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

/* ---- mainloop.h ---- */

void mainloop(void) { g_assert_not_reached(); }

gpointer mainloop_time_source_add(GTimeVal *tv, timesource_cb cb,
				  gpointer user_data)
{
     g_assert_not_reached();
}

void mainloop_time_source_restart(gpointer timesource, GTimeVal *new_tv)
{
     g_assert_not_reached();
}

gpointer mainloop_constant_source_add(constsource_cb cb, gpointer user_data,
				      gboolean lowprio)
{
     g_assert_not_reached();
}

void mainloop_constant_source_free(gpointer constsource)
{
     g_assert_not_reached();
}

void mainloop_defer_once(defer_once_cb cb, gint reltime, gpointer user_data)
{
     g_assert_not_reached();
}

/* ---- sound.h ---- */

gint output_select_format(Dataformat *format, gboolean silent,
			  GVoidFunc ready_func)
{
     g_assert_not_reached();
}

gboolean output_suggest_format(Dataformat *format, Dataformat *result)
{
     g_assert_not_reached();
}

gboolean output_stop(gboolean must_flush) { g_assert_not_reached(); }
gboolean output_want_data(void) { g_assert_not_reached(); }
guint output_play(gchar *buffer, guint bufsize) { g_assert_not_reached(); }
void output_clear_buffers(void) { g_assert_not_reached(); }

