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

#ifdef __SANITIZE_THREAD__
#include <dlfcn.h>
#include <gio/gio.h>
#include <sanitizer/tsan_interface.h>
#include "datasource.h"
#endif

#include "coreui.h"
#include "sound.h"
#include "stubs.h"
#include "worker.h"

int stub_message_count = 0;
char stub_message[1024];
char stub_announcement[64];
GCallback stub_error_func = NULL;
int stub_answer = MR_OK;
gboolean stub_cancel = FALSE;
gint64 stub_cancel_time = 0;
char *stub_mp3_settings = NULL;
char stub_program_errors[1024];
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

#ifdef __SANITIZE_THREAD__
/* ThreadSanitizer doesn't see what these do inside GLib, unless GLib is built
 * with it as well, and would report everything they protect. GRecMutex needs
 * nothing, since it uses pthread_mutex_lock (glib/gthread-posix.c). */

#define REAL(func) \
     static typeof(func) *real; \
     if (g_atomic_pointer_get(&real) == NULL) \
	  g_atomic_pointer_set(&real,(typeof(func) *)dlsym(RTLD_NEXT,#func));

void g_mutex_lock(GMutex *mutex)
{
     REAL(g_mutex_lock)
     real(mutex);
     __tsan_acquire(mutex);
}

void g_mutex_unlock(GMutex *mutex)
{
     REAL(g_mutex_unlock)
     __tsan_release(mutex);
     real(mutex);
}

void g_cond_wait(GCond *cond, GMutex *mutex)
{
     REAL(g_cond_wait)
     __tsan_release(mutex);
     real(cond,mutex);
     __tsan_acquire(mutex);
}

/* The thread pool of GTask frees memory that it got from another thread. This is 
 * the only part of it that TSan sees. */
const char *__tsan_default_suppressions(void)
{
     return "race:g_queue_pop_tail";
}

/* A task goes from the main thread to a worker thread and back */
void g_task_run_in_thread(GTask *task, GTaskThreadFunc func)
{
     REAL(g_task_run_in_thread)
     __tsan_release(task);
     real(task,func);
}

gpointer g_task_get_task_data(GTask *task)
{
     REAL(g_task_get_task_data)
     __tsan_acquire(task);
     return real(task);
}

void g_task_return_pointer(GTask *task, gpointer result, 
			   GDestroyNotify destroy)
{
     REAL(g_task_return_pointer)
     __tsan_release(task);
     real(task,result,destroy);
}

gpointer g_task_propagate_pointer(GTask *task, GError **error)
{
     REAL(g_task_propagate_pointer)
     __tsan_acquire(task);
     return real(task,error);
}

struct idle {
     GSourceFunc func;
     gpointer data;
};

static GMutex idle_mutex;

static gboolean run_idle(gpointer data)
{
     struct idle *i = data;
     /* Wait for g_idle_add_full to return */
     g_mutex_lock(&idle_mutex);
     g_mutex_unlock(&idle_mutex);
     return i->func(i->data);
}

guint g_idle_add_full(gint priority, GSourceFunc func, gpointer data, 
		      GDestroyNotify notify)
{
     struct idle *i = g_new(struct idle,1);
     guint id;
     REAL(g_idle_add_full)
     g_assert(notify == NULL);
     i->func = func;
     i->data = data;
     g_mutex_lock(&idle_mutex);
     id = real(priority,run_idle,i,g_free);
     g_mutex_unlock(&idle_mutex);
     return id;
}

gboolean (g_once_init_enter)(volatile void *location)
{
     gboolean b;
     REAL(g_once_init_enter)
     b = real(location);
     __tsan_acquire((void *)location);
     return b;
}

void (g_once_init_leave)(volatile void *location, gsize result)
{
     REAL(g_once_init_leave)
     __tsan_release((void *)location);
     real(location,result);
}

gpointer (g_object_ref_sink)(gpointer object)
{
     REAL(g_object_ref_sink)
     __tsan_release(object);
     return real(object);
}

gboolean g_object_is_floating(gpointer object)
{
     gboolean b;
     REAL(g_object_is_floating)
     b = real(object);
     __tsan_acquire(object);
     return b;
}

/* The atomic operations here are visible, unlike those in GLib */
void g_object_unref(gpointer object)
{
     gint *count = (gint *)&((GObject *)object)->ref_count;
     gint i = g_atomic_int_get(count);
     REAL(g_object_unref)
     while (i > 1)
	  if (g_atomic_int_compare_and_exchange_full(count,i,i-1,&i)) return;
     real(object);
}

/* Only a source that is about to be freed calls this. Another thread may have
 * had a reference to it for a moment (see datasource_backup_unlink). */
void g_rec_mutex_clear(GRecMutex *mutex)
{
     Datasource *ds = (Datasource *)((gchar *)mutex - 
				     G_STRUCT_OFFSET(Datasource,lock));
     REAL(g_rec_mutex_clear)
     g_atomic_int_get((gint *)&((GObject *)ds)->ref_count);
     real(mutex);
}
#endif

/* ---- coreui.h ---- */

_Thread_local gboolean um_use_gtk = FALSE;

static void message(const char *msg)
{
     /* GTK shows nothing else */
     g_assert_true(g_utf8_validate(msg,-1,NULL));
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
void popup_error(char *msg) { message(msg); }
void user_perror(const char *msg) { message(msg); }
void user_warning(char *msg) { message(msg); }

int user_message(char *msg, int type)
{
     message(msg);
     return stub_answer;
}

void status_bar_begin_progress(StatusBar *sb, off_t progress_length,
			       gchar *description)
{
     /* worker_run() calls this before the worker starts */
     if (stub_cancel && !worker_is_current()) worker_cancel(sb);
}

void status_bar_end_progress(StatusBar *sb) { }
gboolean status_bar_progress(StatusBar *sb, off_t progress)
{
     return stub_cancel || (stub_cancel_time != 0 && 
			    g_get_monotonic_time() >= stub_cancel_time);
}

off_t status_bar_get_progress(StatusBar *sb) { return 0; }
void status_bar_announce(StatusBar *sb, const gchar *text)
{
     g_strlcpy(stub_announcement,text,sizeof(stub_announcement));
}

gpointer mp3_get_settings(void)
{
     g_assert_nonnull(stub_mp3_settings);
     return g_strdup(stub_mp3_settings);
}

gpointer create_error_window(gchar *command) { return stub_program_errors; }
void add_error_text(gpointer window, gchar *text)
{
     g_strlcat(window,text,sizeof(stub_program_errors));
}

/* The tests must not get to the functions below. */

gint user_choice(gchar **choices, guint def, gchar *windowtitle,
		 gchar *windowtext)
{
     g_assert_not_reached();
}

Dataformat *rawdialog_execute(gchar *filename, off_t filesize, guint *offset)
{
     g_assert_not_reached();
}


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

/* ---- Operations ---- */

static Document *loaded;
static gboolean operation_failed;

static void load_document_done(Document *d, gpointer user_data)
{
     loaded = d;
}

static void operation_done(gboolean failed, gpointer user_data)
{
     operation_failed = failed;
}

static void wait_for_worker(void)
{
     while (worker_busy()) g_main_context_iteration(NULL,TRUE);
}

Document *load_document(gchar *filename)
{
     document_load(filename,NULL,load_document_done,NULL);
     wait_for_worker();
     return loaded;
}

gboolean save_document(Document *d, gchar *filename)
{
     document_save(d,FALSE,filename,-1,TRUE,operation_done,NULL);
     wait_for_worker();
     return operation_failed;
}

gboolean run_document(Document *d, document_apply_proc proc, gpointer user_data)
{
     document_run(d,proc,TRUE,operation_done,user_data);
     wait_for_worker();
     return operation_failed;
}
