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


/* Tests for using the core from more than one thread. They find more when built
 * with ThreadSanitizer, see HACKING. */

#include <config.h>

#include <locale.h>
#include <unistd.h>
#include <glib/gstdio.h>
#include "chunk.h"
#include "efile.h"
#include "filetypes.h"
#include "inifile.h"
#include "rateconv.h"
#include "tempfile.h"
#include "util.h"
#include "stubs.h"

#define FRAMES 60000
#define THREADS 4

static Dataformat s16_stereo = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .channels = 2, .samplebytes = 4, .sign = TRUE, .bigendian = IS_BIGENDIAN
};

static gint stop;

static void assert_clean(void)
{
     g_assert_cmpint(chunk_alive_count(),==,0);
     g_assert_cmpint(datasource_count(),==,0);
     g_assert_cmpint(stub_message_count,==,0);
}

/* Saves noise to a file in the home folder and returns the full name */
static gchar *new_file(gchar *name)
{
     gchar *filename = g_build_filename(g_getenv("HOME"),name,NULL);
     gint16 *data = g_new(gint16,FRAMES*2);
     GRand *r = g_rand_new_with_seed(31);
     Chunk *c;
     guint i;
     for (i=0; i<FRAMES*2; i++) data[i] = g_rand_int_range(r,-32000,32000);
     g_rand_free(r);
     c = g_object_ref_sink(
	  chunk_new_from_datasource(
	       datasource_new_from_data(data,&s16_stereo,FRAMES*4)));
     g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
     g_object_unref(c);
     return filename;
}

static void remove_file(gchar *filename)
{
     g_assert_no_errno(g_unlink(filename));
     g_free(filename);
}

static Chunk *load(gchar *filename)
{
     Chunk *c = chunk_load(filename,DITHER_NONE,NULL);
     g_assert_nonnull(c);
     return g_object_ref_sink(c);
}

static GBytes *contents(Chunk *c)
{
     gchar *buf = g_malloc(c->size);
     guint i;
     off_t pos;
     g_assert_nonnull(chunk_open(c));
     for (pos=0; pos<c->length; pos+=i/c->format.samplebytes) {
	  i = chunk_read_array(c,pos,65536,buf+pos*c->format.samplebytes,
			       DITHER_NONE,NULL);
	  g_assert_cmpint(i,>,0);
     }
     chunk_close(c);
     return g_bytes_new_take(buf,c->size);
}

/* ---- Reading and filtering ---- */

struct reader {
     Chunk *chunk;
     GBytes *expected;
};

/* Reads here and there, like the player and the waveform */
static gpointer read_thread(gpointer data)
{
     struct reader *r = data;
     GRand *rnd = g_rand_new_with_seed(1);
     const gchar *expected = g_bytes_get_data(r->expected,NULL);
     guint sb = r->chunk->format.samplebytes;
     gchar buf[4096];
     off_t pos;
     guint i;
     do {
	  g_assert_nonnull(chunk_open(r->chunk));
	  for (i=0; i<8; i++) {
	       pos = g_rand_int_range(rnd,0,r->chunk->length-sizeof(buf)/sb);
	       g_assert_cmpint(chunk_read_array(r->chunk,pos,sizeof(buf),buf,
						DITHER_NONE,NULL),
			       ==,sizeof(buf)/sb*sb);
	       g_assert_cmpmem(buf,sizeof(buf)/sb*sb,expected+pos*sb,
			       sizeof(buf)/sb*sb);
	  }
	  chunk_close(r->chunk);
	  /* Seeking in FLAC files is slow, so let the others work */
	  g_usleep(1000);
     } while (!g_atomic_int_get(&stop));
     g_rand_free(rnd);
     return NULL;
}

static GBytes *amplified(Chunk *c, sample_t factor)
{
     Chunk *r = g_object_ref_sink(chunk_amplify(c,factor,DITHER_NONE,NULL));
     GBytes *b = contents(r);
     g_object_unref(r);
     return b;
}

static GBytes *resampled(Chunk *c, guint rate)
{
     Chunk *r = g_object_ref_sink(
	  /* Not SoX, because its dithering is different each time */
	  chunk_convert_samplerate(c,rate,rateconv_driver_id(TRUE,0),
				   DITHER_NONE,NULL));
     GBytes *b = contents(r);
     g_object_unref(r);
     return b;
}

struct filter {
     Chunk *chunk;
     sample_t factor;
     guint rate;
     GBytes *amplified,*resampled;
};

static gpointer filter_thread(gpointer data)
{
     struct filter *f = data;
     f->amplified = amplified(f->chunk,f->factor);
     f->resampled = resampled(f->chunk,f->rate);
     return NULL;
}

/* Reads a chunk in two threads while two others filter it */
static void check_chunk(Chunk *c)
{
     struct filter f[2] = { { c,0.5,48000 }, { c,0.25,22050 } }, e[2];
     struct reader r = { c,contents(c) };
     GThread *t[4];
     guint i;
     for (i=0; i<2; i++) {
	  e[i] = f[i];
	  filter_thread(&e[i]);
     }
     g_atomic_int_set(&stop,FALSE);
     for (i=0; i<2; i++) t[i] = g_thread_new("read",read_thread,&r);
     for (i=0; i<2; i++) t[i+2] = g_thread_new("filter",filter_thread,&f[i]);
     g_thread_join(t[2]);
     g_thread_join(t[3]);
     g_atomic_int_set(&stop,TRUE);
     g_thread_join(t[0]);
     g_thread_join(t[1]);
     for (i=0; i<2; i++) {
	  g_assert_true(g_bytes_equal(f[i].amplified,e[i].amplified));
	  g_assert_true(g_bytes_equal(f[i].resampled,e[i].resampled));
	  g_bytes_unref(f[i].amplified);
	  g_bytes_unref(f[i].resampled);
	  g_bytes_unref(e[i].amplified);
	  g_bytes_unref(e[i].resampled);
     }
     g_bytes_unref(r.expected);
     g_assert_cmpint(c->opencount,==,0);
}

static void test_read_while_filtering(gconstpointer name)
{
     gchar *filename = new_file((gchar *)name);
     Chunk *c = load(filename);
     g_assert_cmpint(((DataPart *)c->parts->data)->ds->type,!=,DATASOURCE_REAL);
     check_chunk(c);
     g_object_unref(c);
     remove_file(filename);
     assert_clean();
}

/* Sources that refer to the same source in different ways, and a temporary
 * file */
static void test_shared_source(void)
{
     gchar *filename = new_file("shared.wav");
     int map[3] = { 1,-1,0 };
     Dataformat fmt = dataformat_sample_t;
     Dataformat u16 = s16_stereo;
     Chunk *c = load(filename),*d,*e,*part[2];
     Datasource *ds = ((DataPart *)c->parts->data)->ds;

     fmt.channels = 3;
     fmt.samplerate = 44100;
     fmt.samplebytes = fmt.samplesize * 3;
     u16.sign = FALSE;
     part[0] = chunk_new_from_datasource(
	  datasource_convert(datasource_channel_map(ds,3,map),&fmt));
     part[1] = chunk_new_from_datasource(
	  datasource_convert(
	       datasource_channel_map(
		    datasource_byteswap(datasource_clone_df(ds,&u16)),3,map),
	       &fmt));
     d = chunk_append(part[0],part[1]);
     object_sink(part[0]);
     object_sink(part[1]);
     g_object_ref_sink(d);
     e = g_object_ref_sink(chunk_amplify(c,1.5,DITHER_NONE,NULL));
     g_object_unref(c);
     check_chunk(d);
     check_chunk(e);
     g_object_unref(d);
     g_object_unref(e);
     remove_file(filename);
     assert_clean();
}

/* ---- Creating and releasing ---- */

static gpointer create_thread(gpointer data)
{
     Chunk *orig = data,*c,*d,*e;
     Dataformat fmt = s16_stereo;
     guint i;
     fmt.sign = FALSE;
     for (i=0; i<200; i++) {
	  c = g_object_ref_sink(chunk_get_part(orig,i,100));
	  d = g_object_ref_sink(chunk_clone_df(c,&fmt));
	  e = g_object_ref_sink(chunk_append(d,d));
	  g_object_unref(c);
	  g_object_unref(d);
	  g_assert_nonnull(chunk_open(e));
	  chunk_close(e);
	  g_assert_cmpint(chunk_alive_count(),>=,2);
	  g_assert_cmpint(datasource_count(),>=,2);
	  g_object_unref(e);
     }
     return NULL;
}

static void run_threads(GThreadFunc func, gpointer data)
{
     GThread *t[THREADS];
     guint i;
     for (i=0; i<THREADS; i++) t[i] = g_thread_new("test",func,data);
     for (i=0; i<THREADS; i++) g_thread_join(t[i]);
}

static void test_create(void)
{
     gchar *filename = new_file("create.wav");
     Chunk *c = load(filename);
     run_threads(create_thread,c);
     g_assert_cmpint(chunk_alive_count(),==,1);
     g_assert_cmpint(datasource_count(),==,1);
     g_object_unref(c);
     remove_file(filename);
     assert_clean();
}

/* The threads release the last references to these at the same time */
static gpointer release_thread(gpointer data)
{
     Chunk **c = data;
     guint i;
     for (i=0; c[i]!=NULL; i++) g_object_unref(c[i]);
     return NULL;
}

static void test_release(void)
{
     Chunk *c[101] = {};
     guint i,j;
     for (i=0; i<100; i++) {
	  c[i] = g_object_ref_sink(chunk_new_silent(&s16_stereo,1.0));
	  for (j=1; j<THREADS; j++) g_object_ref(c[i]);
     }
     run_threads(release_thread,c);
     assert_clean();
}

/* ---- Saving ---- */

static gpointer load_thread(gpointer data)
{
     do g_object_unref(load(data));
     while (!g_atomic_int_get(&stop));
     return NULL;
}

static gpointer amplify_thread(gpointer data)
{
     do g_bytes_unref(amplified(data,0.5));
     while (!g_atomic_int_get(&stop));
     return NULL;
}

/* The source changes to a temporary file while other threads read it and create
 * other sources */
static void test_save_while_reading(gconstpointer name)
{
     gchar *filename = new_file((gchar *)name),*other = new_file("other.wav");
     Chunk *c = load(filename),*d;
     struct reader r = { c,contents(c) };
     GThread *t[4];
     guint i;
     g_atomic_int_set(&stop,FALSE);
     for (i=0; i<2; i++) t[i] = g_thread_new("read",read_thread,&r);
     t[2] = g_thread_new("amplify",amplify_thread,c);
     t[3] = g_thread_new("load",load_thread,other);
     for (i=0; i<5; i++) {
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  /* Now c doesn't use the file any more, but d does */
	  d = load(filename);
	  g_usleep(1000);
	  g_object_unref(d);
     }
     g_atomic_int_set(&stop,TRUE);
     for (i=0; i<4; i++) g_thread_join(t[i]);
     g_bytes_unref(r.expected);
     g_object_unref(c);
     remove_file(filename);
     remove_file(other);
     assert_clean();
}

/* ---- Messages ---- */

static gpointer open_thread(gpointer data)
{
     g_assert_nonnull(chunk_open(data));
     chunk_close(data);
     return NULL;
}

static Chunk *message_chunk;

static void message_func(void)
{
     g_thread_join(g_thread_new("open",open_thread,message_chunk));
}

/* While a message is shown, other threads can use the source. This hangs if the
 * lock is held. */
static void test_message(void)
{
     gchar *filename = new_file("message.wav");
     gchar buf[4096];
     Chunk *c = load(filename);
     g_assert_no_errno(truncate(filename,1000));
     message_chunk = c;
     stub_error_func = message_func;
     g_assert_nonnull(chunk_open(c));
     g_assert_cmpint(chunk_read_array(c,1000,sizeof(buf),buf,DITHER_NONE,NULL),
		     ==,0);
     chunk_close(c);
     stub_error_func = NULL;
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     g_object_unref(c);
     remove_file(filename);
     assert_clean();
}

/* ---- Settings and temporary files ---- */

static gpointer settings_thread(gpointer data)
{
     gchar name[32],*c,*d;
     guint i;
     GSList *l = NULL;
     for (i=0; i<200; i++) {
	  g_snprintf(name,sizeof(name),"threadTest%u",i%10);
	  c = inifile_get(name,"0");
	  inifile_set_guint32(name,i);
	  /* Another thread may have changed it, but the string stays valid */
	  g_assert_cmpint(strtoul(c,NULL,10),<,200);
	  g_assert_cmpint(rateconv_driver_count(FALSE),>,0);
	  g_assert_cmpint(fileformat_count(),>,0);
	  /* Nobody else gets the same name */
	  d = get_temp_filename(0);
	  g_assert_cmpint(access(d,F_OK),==,-1);
	  g_assert_true(g_file_set_contents(d,"",0,NULL));
	  l = g_slist_prepend(l,d);
     }
     for (; l!=NULL; l=g_slist_delete_link(l,l)) {
	  g_assert_no_errno(g_unlink(l->data));
	  g_free(l->data);
     }
     return NULL;
}

static void test_settings(void)
{
     run_threads(settings_thread,NULL);
     assert_clean();
}

int main(int argc, char **argv)
{
     gchar *home,*dir,*config;
     int r;

     g_test_init(&argc,&argv,NULL);

     /* See main() in test-core.c */
     home = g_dir_make_tmp("mhwaveedit-test-XXXXXX",NULL);
     g_assert_nonnull(home);
     g_setenv("HOME",home,TRUE);
     g_unsetenv("TEMP");
     g_unsetenv("TMP");
     setlocale(LC_NUMERIC,"POSIX");
     floating_point_check();
     inifile_init();
     /* Use files instead of memory */
     inifile_set_guint32(INI_SETTING_REALMAX,1);
     chunk_filter_use_floating_tempfiles = TRUE;
     sample_convert_mode = CONVERT_MODE_NOOFFS;

     /* First, so that the threads do the setup of the lists */
     g_test_add_func("/threads/settings",test_settings);
     g_test_add_data_func("/threads/filter/wav","filter.wav",
			  test_read_while_filtering);
     g_test_add_func("/threads/filter/shared",test_shared_source);
     g_test_add_func("/threads/create",test_create);
     g_test_add_func("/threads/release",test_release);
     g_test_add_data_func("/threads/save/wav","save.wav",
			  test_save_while_reading);
#ifdef HAVE_LIBSNDFILE
     g_test_add_data_func("/threads/filter/flac","filter.flac",
			  test_read_while_filtering);
     g_test_add_data_func("/threads/save/flac","save.flac",
			  test_save_while_reading);
#endif
     g_test_add_func("/threads/message",test_message);
     r = g_test_run();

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
     return r;
}
