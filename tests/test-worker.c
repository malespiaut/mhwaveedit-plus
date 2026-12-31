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


/* Tests for worker.c and for the functions in document.c that use it. */

#include <config.h>

#include <locale.h>
#include <glib/gstdio.h>
#include "chunk.h"
#include "document.h"
#include "inifile.h"
#include "tempfile.h"
#include "util.h"
#include "worker.h"
#include "stubs.h"

#define FRAMES 60000

static Dataformat s16_mono = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .channels = 1, .samplebytes = 2, .sign = TRUE, .bigendian = IS_BIGENDIAN
};

static GThread *main_thread;
static int done_count = 0;

static void assert_clean(void)
{
     g_assert_cmpint(chunk_alive_count(),==,0);
     g_assert_cmpint(datasource_count(),==,0);
     g_assert_cmpint(stub_message_count,==,0);
}

static void wait_done(void)
{
     while (worker_busy()) g_main_context_iteration(NULL,TRUE);
}

static Chunk *noise(guint32 seed)
{
     gint16 *data = g_new(gint16,FRAMES);
     GRand *r = g_rand_new_with_seed(seed);
     guint i;
     for (i=0; i<FRAMES; i++) data[i] = g_rand_int_range(r,-32000,32000);
     g_rand_free(r);
     return chunk_new_from_datasource
	  (datasource_new_from_data(data,&s16_mono,FRAMES*2));
}

/* ---- The runner ---- */

static Chunk *noise_proc(StatusBar *bar, gpointer user_data)
{
     g_assert_true(worker_is_current());
     g_assert_true(g_thread_self() != main_thread);
     g_assert_true(um_use_gtk);
     return noise(1);
}

static void result_done(Chunk *result, gpointer user_data)
{
     g_assert_true(g_thread_self() == main_thread);
     g_assert_false(worker_is_current());
     g_assert_false(worker_busy());
     g_assert_nonnull(result);
     g_assert_cmpint(result->length,==,FRAMES);
     object_sink(result);
     /* Start the next one */
     if (++done_count < 20) worker_run(NULL,noise_proc,result_done,NULL);
}

static void test_result(void)
{
     done_count = 0;
     um_use_gtk = TRUE;
     worker_run(NULL,noise_proc,result_done,NULL);
     g_assert_true(worker_busy());
     g_assert_cmpint(done_count,==,0);
     wait_done();
     um_use_gtk = FALSE;
     g_assert_cmpint(done_count,==,20);
     assert_clean();
}

static void null_done(Chunk *result, gpointer user_data)
{
     g_assert_null(result);
     done_count++;
}

static Chunk *endless_proc(StatusBar *bar, gpointer user_data)
{
     Chunk *c = g_object_ref_sink(noise(1));
     g_atomic_int_set((gint *)user_data,1);
     while (!worker_cancelled()) g_usleep(100);
     g_object_unref(c);
     return NULL;
}

static Chunk *flag_proc(StatusBar *bar, gpointer user_data)
{
     Chunk *c = noise(1);
     g_atomic_int_set((gint *)user_data,1);
     return c;
}

static void test_cancel(void)
{
     gint started = 0, ready = 0;
     done_count = 0;
     worker_run(NULL,endless_proc,null_done,&started);
     while (!g_atomic_int_get(&started)) g_usleep(100);
     worker_cancel(NULL);
     wait_done();
     g_assert_cmpint(done_count,==,1);
     /* The user is faster than the main loop */
     worker_run(NULL,flag_proc,null_done,&ready);
     while (!g_atomic_int_get(&ready)) g_usleep(100);
     worker_cancel(NULL);
     wait_done();
     g_assert_cmpint(done_count,==,2);
     /* Nothing to cancel */
     worker_cancel(NULL);
     assert_clean();
}

/* ---- Questions ---- */

struct pending {
     gpointer question;
     int answer;
};

static gboolean give_answer(gpointer user_data)
{
     struct pending *p = user_data;
     worker_answer(p->answer,p->question);
     g_free(p);
     return G_SOURCE_REMOVE;
}

static void ask_later(gpointer question, GCancellable *cancellable, 
		      gpointer user_data)
{
     struct pending *p = g_new(struct pending,1);
     g_assert_true(g_thread_self() == main_thread);
     p->question = question;
     p->answer = *((int *)user_data);
     g_timeout_add(1,give_answer,p);
}

static void ask_now(gpointer question, GCancellable *cancellable, 
		    gpointer user_data)
{
     g_assert_true(g_thread_self() == main_thread);
     worker_answer(*((int *)user_data),question);
}

static Chunk *question_proc(StatusBar *bar, gpointer user_data)
{
     int i;
     for (i=0; i<20; i++) {
	  g_assert_cmpint(worker_ask(ask_later,&i),==,i);
	  g_assert_cmpint(worker_ask(ask_now,&i),==,i);
     }
     return noise(1);
}

static void question_done(Chunk *result, gpointer user_data)
{
     g_assert_nonnull(result);
     object_sink(result);
     done_count++;
}

static void test_question(void)
{
     int i = MR_NO;
     done_count = 0;
     worker_run(NULL,question_proc,question_done,NULL);
     /* The main thread can ask at the same time and doesn't wait for itself */
     g_assert_cmpint(worker_ask(ask_later,&i),==,MR_NO);
     g_assert_cmpint(worker_ask(ask_now,&i),==,MR_NO);
     wait_done();
     g_assert_cmpint(done_count,==,1);
     assert_clean();
}

static void cancel_answer(GCancellable *cancellable, gpointer question)
{
     worker_answer(MR_CANCEL,question);
}

static void ask_forever(gpointer question, GCancellable *cancellable,
			gpointer user_data)
{
     g_signal_connect(cancellable,"cancelled",G_CALLBACK(cancel_answer),
		      question);
     g_atomic_int_set((gint *)user_data,1);
}

static void ask_never(gpointer question, GCancellable *cancellable,
		      gpointer user_data)
{
     g_assert_not_reached();
}

/* Doesn't notice that it was cancelled */
static Chunk *waiting_proc(StatusBar *bar, gpointer user_data)
{
     g_assert_cmpint(worker_ask(ask_forever,user_data),==,MR_CANCEL);
     g_assert_cmpint(worker_ask(ask_never,NULL),==,MR_CANCEL);
     g_assert_true(worker_cancelled());
     return noise(1);
}

static void quit_child(void)
{
     gint asked = 0;
     done_count = 0;
     /* The window is closed */
     worker_run(NULL,waiting_proc,null_done,&asked);
     while (!g_atomic_int_get(&asked)) g_main_context_iteration(NULL,TRUE);
     worker_close(NULL);
     while (worker_busy()) g_main_context_iteration(NULL,TRUE);
     g_assert_cmpint(done_count,==,1);
     asked = 0;
     worker_run(NULL,waiting_proc,null_done,&asked);
     while (!g_atomic_int_get(&asked)) g_main_context_iteration(NULL,TRUE);
     worker_quit();
     g_assert_false(worker_busy());
     g_assert_cmpint(done_count,==,2);
     /* This one is cancelled from the start */
     worker_run(NULL,endless_proc,null_done,&asked);
     worker_quit();
     g_assert_cmpint(done_count,==,3);
     assert_clean();
}

/* Its questions are closed, but it is not cancelled */
static Chunk *kept_proc(StatusBar *bar, gpointer user_data)
{
     g_assert_cmpint(worker_ask(ask_forever,user_data),==,MR_CANCEL);
     g_assert_false(worker_cancelled());
     return noise(1);
}

static void kept_done(Chunk *result, gpointer user_data)
{
     g_assert_true(worker_quitting());
     g_assert_nonnull(result);
     object_sink(result);
     done_count++;
}

static void quit_kept_child(void)
{
     gint asked = 0;
     done_count = 0;
     g_assert_false(worker_quitting());
     worker_run(NULL,kept_proc,kept_done,&asked);
     worker_keep();
     while (!g_atomic_int_get(&asked)) g_main_context_iteration(NULL,TRUE);
     worker_quit();
     g_assert_cmpint(done_count,==,1);
     assert_clean();
}

static void test_quit_kept(void)
{
     if (g_test_subprocess()) {
	  quit_kept_child();
	  return;
     }
     g_test_trap_subprocess(NULL,60*G_USEC_PER_SEC,0);
     g_test_trap_assert_passed();
}

static void test_quit(void)
{
     if (g_test_subprocess()) {
	  quit_child();
	  return;
     }
     g_test_trap_subprocess(NULL,60*G_USEC_PER_SEC,0);
     g_test_trap_assert_passed();
}

/* ---- Documents ---- */

static gboolean halve(void *in, guint size, chunk_writeout_func out, 
		      WriteoutID id, Dataformat *format)
{
     sample_t *s = in;
     guint i;
     for (i=0; i<size/sizeof(*s); i++) s[i] *= 0.5;
     return out(id,in,size);
}

static gboolean fail(void *in, guint size, chunk_writeout_func out, 
		     WriteoutID id, Dataformat *format)
{
     user_error("Failed");
     return TRUE;
}

static Chunk *halve_sync(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     return chunk_filter(chunk,halve,NULL,CHUNK_FILTER_MANY,TRUE,DITHER_NONE,
			 bar,NULL);
}

static Chunk *shorten(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     return chunk_get_part(chunk,0,chunk->length/2);
}

static Chunk *cancel_in_time(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     g_atomic_int_set((gint *)user_data,1);
     while (!worker_cancelled()) g_usleep(100);
     return halve_sync(chunk,bar,NULL);
}

static void store_result(gboolean failed, gpointer user_data)
{
     g_assert_true(g_thread_self() == main_thread);
     *((gint *)user_data) = failed ? 2 : 1;
}

static GBytes *contents(Chunk *c)
{
     gchar *buf = g_malloc(c->size);
     g_assert_nonnull(chunk_open(c));
     g_assert_cmpint(chunk_read_array(c,0,c->size,buf,DITHER_NONE,NULL),==,
		     c->size);
     chunk_close(c);
     return g_bytes_new_take(buf,c->size);
}

static Document *new_document(gboolean selection)
{
     Document *d = g_object_ref_sink(document_new_with_chunk(noise(2),NULL,
							     NULL));
     if (selection) document_set_selection(d,1000,31000);
     return d;
}

static void test_document(void)
{
     Document *d,*e;
     GBytes *b1,*b2;
     gint i,result;

     for (i=0; i<2; i++) {
	  d = new_document(i);
	  e = new_document(i);
	  result = 0;
	  document_apply(d,halve,NULL,CHUNK_FILTER_MANY,TRUE,NULL,
			 store_result,&result);
	  g_assert_false(document_can_undo(d));
	  /* The document may be closed meanwhile */
	  if (i == 1) g_object_ref(d);
	  g_object_unref(d);
	  wait_done();
	  g_assert_cmpint(result,==,1);
	  if (i == 1) {
	       g_assert_false(run_document(e,halve_sync,NULL));
	       b1 = contents(d->chunk);
	       b2 = contents(e->chunk);
	       g_assert_cmpmem(g_bytes_get_data(b1,NULL),g_bytes_get_size(b1),
			       g_bytes_get_data(b2,NULL),g_bytes_get_size(b2));
	       g_bytes_unref(b1);
	       g_bytes_unref(b2);
	       g_assert_true(document_can_undo(d));
	       document_undo(d);
	       g_assert_false(document_can_undo(d));
	       g_assert_cmpint(d->selstart,==,1000);
	       /* A shorter result */
	       document_run(d,shorten,TRUE,store_result,&result);
	       wait_done();
	       g_assert_cmpint(d->chunk->length,==,FRAMES-15000);
	       g_assert_cmpint(d->selstart,==,1000);
	       g_object_unref(d);
	  }
	  g_object_unref(e);
     }
     assert_clean();
}

/* Neither changes the document */
static void test_document_failure(void)
{
     Document *d = new_document(TRUE);
     Chunk *before = d->chunk;
     gint started = 0, result = 0;

     document_apply(d,fail,NULL,CHUNK_FILTER_MANY,TRUE,NULL,store_result,
		    &result);
     wait_done();
     g_assert_cmpint(result,==,2);
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;

     document_run(d,cancel_in_time,TRUE,NULL,&started);
     while (!g_atomic_int_get(&started)) g_usleep(100);
     /* Only one at a time */
     result = 0;
     document_run(d,halve_sync,TRUE,store_result,&result);
     g_assert_cmpint(result,==,2);
     worker_cancel(NULL);
     wait_done();

     g_assert_true(d->chunk == before);
     g_assert_cmpint(d->chunk->opencount,==,0);
     g_assert_false(document_can_undo(d));
     g_assert_cmpint(chunk_alive_count(),==,1);
     g_object_unref(d);
     assert_clean();
}

static gint lock_count,lock_stop;

/* Like reading from a slow disk without a break */
static Chunk *lock_proc(StatusBar *bar, gpointer ds)
{
     while (!g_atomic_int_get(&lock_stop)) {
	  datasource_lock(ds);
	  datasource_lock(ds);
	  g_atomic_int_inc(&lock_count);
	  g_usleep(1000);
	  datasource_unlock(ds);
	  datasource_unlock(ds);
     }
     return NULL;
}

static void lock_done(Chunk *result, gpointer ds)
{
     g_object_unref(ds);
     done_count++;
}

/* The main thread gets the lock of a source soon, so that playback has no gaps */
static void test_fair_lock(void)
{
     Datasource *ds = g_object_ref_sink(g_object_new(datasource_get_type(),NULL));
     gint i;
     done_count = 0;
     worker_run(NULL,lock_proc,lock_done,ds);
     while (g_atomic_int_get(&lock_count) == 0) g_usleep(100);
     for (i=0; i<100; i++) {
	  datasource_lock(ds);
	  datasource_unlock(ds);
     }
     g_assert_cmpint(g_atomic_int_get(&lock_count),<,1000);
     g_atomic_int_set(&lock_stop,1);
     wait_done();
     assert_clean();
}

static void test_document_save(void)
{
     Document *d = new_document(TRUE), *e;
     g_autofree gchar *file = g_build_filename(g_getenv("HOME"),"a.wav",NULL);
     g_autofree gchar *part = g_build_filename(g_getenv("HOME"),"b.wav",NULL);
     gint result = 0;

     g_assert_false(run_document(d,shorten,NULL));

     /* Only the selection. The document stays unsaved. */
     document_save(d,TRUE,part,-1,TRUE,store_result,&result);
     wait_done();
     g_assert_cmpint(result,==,1);
     g_assert_true(document_can_undo(d));
     g_assert_null(d->filename);
     e = g_object_ref_sink(load_document(part));
     g_assert_cmpint(e->chunk->length,==,d->selend-d->selstart);
     g_assert_cmpstr(e->filename,==,part);
     g_object_unref(e);

     /* Cancelled before the start */
     stub_cancel = TRUE;
     document_save(d,FALSE,file,-1,TRUE,store_result,&result);
     worker_cancel(NULL);
     wait_done();
     stub_cancel = FALSE;
     g_assert_cmpint(result,==,2);
     g_assert_true(document_can_undo(d));
     g_assert_null(d->filename);

     /* Cancelled after the file was written */
     document_save(d,FALSE,file,-1,TRUE,store_result,&result);
     while (!g_main_context_pending(NULL)) g_usleep(100);
     worker_cancel(NULL);
     wait_done();
     g_assert_cmpint(result,==,1);
     g_assert_false(document_can_undo(d));
     g_assert_cmpstr(d->filename,==,file);

     g_assert_null(load_document("/no/such/file.wav"));
     g_assert_cmpint(stub_message_count,>,0);
     stub_message_count = 0;
     g_object_unref(d);
     g_unlink(file);
     g_unlink(part);
     assert_clean();
}

int main(int argc, char **argv)
{
     gchar *home,*dir,*config;
     gint i;

     setlocale(LC_NUMERIC,"POSIX");
     g_test_init(&argc,&argv,NULL);
     main_thread = g_thread_self();

     home = g_dir_make_tmp("mhwaveedit-test-XXXXXX",NULL);
     g_assert_nonnull(home);
     g_setenv("HOME",home,TRUE);
     g_unsetenv("TEMP");
     g_unsetenv("TMP");
     floating_point_check();
     inifile_init();
     chunk_filter_use_floating_tempfiles = TRUE;
     sample_convert_mode = CONVERT_MODE_NOOFFS;
     document_objects = list_object_new(FALSE);

     g_test_add_func("/worker/result",test_result);
     g_test_add_func("/worker/quit-kept",test_quit_kept);
     g_test_add_func("/worker/document-save",test_document_save);
     g_test_add_func("/worker/fair-lock",test_fair_lock);
     g_test_add_func("/worker/cancel",test_cancel);
     g_test_add_func("/worker/question",test_question);
     g_test_add_func("/worker/quit",test_quit);
     g_test_add_func("/worker/document",test_document);
     g_test_add_func("/worker/document-failure",test_document_failure);
     i = g_test_run();

     inifile_quit();
     remove_private_directories();
     dir = g_build_filename(home,".mhwaveedit",NULL);
     config = g_build_filename(dir,"config",NULL);
     g_unlink(config);
     g_assert_no_errno(g_rmdir(dir));
     g_assert_no_errno(g_rmdir(home));
     g_free(config);
     g_free(dir);
     g_free(home);
     return i;
}
