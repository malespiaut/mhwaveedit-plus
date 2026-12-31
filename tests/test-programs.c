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

/* Tests for running external programs. The programs are shell scripts that are
 * written to a temporary home directory, so nothing needs to be installed. */

#include <config.h>

#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <glib/gstdio.h>
#include "chunk.h"
#include "filetypes.h"
#include "inifile.h"
#include "pipe.h"
#include "tempfile.h"
#include "util.h"
#include "stubs.h"

/* More than fits in a pipe */
#define BIG 500000

static Dataformat s16_mono = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .channels = 1, .samplebytes = 2, .sign = TRUE, .bigendian = IS_BIGENDIAN
};

/* ---- Helpers ---- */

static gchar *home_file(gchar *name)
{
     return g_build_filename(g_getenv("HOME"),name,NULL);
}

static Chunk *new_chunk(gconstpointer data, Dataformat *format, guint size)
{
     return g_object_ref_sink(
	  chunk_new_from_datasource(
	       datasource_new_from_data(g_memdup2(data,size),format,size)));
}

static Chunk *big_chunk(void)
{
     static gint16 data[BIG];
     return new_chunk(data,&s16_mono,sizeof(data));
}

/* What the programs in PATH do */
static void set_script(const gchar *script)
{
     g_setenv("TEST_SCRIPT",script,TRUE);
}

/* Fails if chunks, messages or processes are left */
static void assert_clean(void)
{
     g_assert_cmpint(chunk_alive_count(),==,0);
     g_assert_cmpint(datasource_count(),==,0);
     g_assert_cmpstr(stub_message_count ? stub_message : NULL,==,NULL);
     g_assert_cmpint(waitpid(-1,NULL,WNOHANG),==,-1);
     g_assert_cmpint(errno,==,ECHILD);
     stub_program_errors[0] = 0;
}

static gint64 cpu_time(void)
{
     struct rusage r;
     getrusage(RUSAGE_SELF,&r);
     return (r.ru_utime.tv_sec+r.ru_stime.tv_sec)*(gint64)G_USEC_PER_SEC +
	  r.ru_utime.tv_usec+r.ru_stime.tv_usec;
}

static gint64 start_cpu;

/* The user will press Cancel after 0.3 seconds */
static void cancel_soon(void)
{
     start_cpu = cpu_time();
     stub_cancel_time = g_get_monotonic_time() + 300000;
}

/* The programs in these tests run for much longer. It should take less than 0.2
 * seconds, but the computer can be busy. */
static void assert_cancelled(void)
{
     gint64 t = g_get_monotonic_time() - stub_cancel_time;
     gint64 cpu = cpu_time() - start_cpu;
     g_test_message("Stopped after %d ms, used %d ms",(int)(t/1000),
		    (int)(cpu/1000));
     g_assert_cmpint(t,>=,0);
     g_assert_cmpint(t,<,G_USEC_PER_SEC);
     g_assert_cmpint(cpu,<,150000);
     stub_cancel_time = 0;
}

/* ---- Pipes ---- */

static void test_cancel(gconstpointer command)
{
     Chunk *c = big_chunk();
     /* Without do_read, the command writes to the output of this program */
     gchar *s = g_strconcat("exec >/dev/null; ",command,NULL);
     int i;
     for (i=0; i<2; i++) {
	  cancel_soon();
	  if (i == 0)
	       g_assert_null(pipe_dialog_pipe_chunk(c,(gchar *)command,FALSE,
						    DITHER_NONE,NULL,NULL));
	  else
	       g_assert_true(pipe_dialog_send_chunk(c,s,NULL,FALSE,DITHER_NONE,
						    NULL,NULL));
	  assert_cancelled();
	  if (strstr(command,"problem"))
	       g_assert_cmpstr(stub_program_errors,==,"problem\n");
	  stub_program_errors[0] = 0;
     }
     g_free(s);
     g_object_unref(c);
     assert_clean();
}

/* A program that starts to write after 0.2 seconds and never stops. The size
 * limit only keeps it from filling the disk if Cancel fails. */
static void test_cancel_endless(gconstpointer command)
{
     Chunk *c = big_chunk();
     struct rlimit old,new;
     gchar *s = g_strdup(command);
     signal(SIGXFSZ,SIG_IGN);
     g_assert_no_errno(getrlimit(RLIMIT_FSIZE,&old));
     new = old;
     new.rlim_cur = 100000000;
     g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&new));
     stub_cancel_time = g_get_monotonic_time() + 220000;
     g_assert_null(pipe_dialog_pipe_chunk(c,s,FALSE,DITHER_NONE,NULL,NULL));
     g_assert_cmpint(g_get_monotonic_time()-stub_cancel_time,<,G_USEC_PER_SEC);
     stub_cancel_time = 0;
     g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&old));
     g_assert_true(g_str_has_prefix(stub_program_errors,"problem\n"));
     g_free(s);
     g_object_unref(c);
     assert_clean();
}

/* Programs started by the command must end as well */
static void test_cancel_children(void)
{
     Chunk *c = big_chunk();
     gchar *name = home_file("alive");
     GStatBuf st1,st2;
     cancel_soon();
     g_assert_null(pipe_dialog_pipe_chunk(
			c,"(while :; do echo >>\"$HOME/alive\"; sleep 0.05; "
			"done); true",FALSE,DITHER_NONE,NULL,NULL));
     assert_cancelled();
     g_assert_no_errno(g_stat(name,&st1));
     g_assert_cmpint(st1.st_size,>,0);
     g_usleep(300000);
     g_assert_no_errno(g_stat(name,&st2));
     g_assert_cmpint(st1.st_size,==,st2.st_size);
     g_assert_no_errno(g_unlink(name));
     g_free(name);
     g_object_unref(c);
     assert_clean();
}

/* All data must come through in both directions, and all errors be shown, also
 * if the program closes its output long before it ends. */
static void test_pipe(void)
{
     static const gint16 data[] = { 1,-2,3,-4 };
     gint16 buf[10];
     Chunk *c = new_chunk(data,&s16_mono,sizeof(data)),*d;
     d = pipe_dialog_pipe_chunk(c,"echo problem >&2; cat; exec >&- 2>&-; "
				"sleep 0.3",FALSE,DITHER_NONE,NULL,NULL);
     g_assert_nonnull(d);
     g_object_ref_sink(d);
     g_assert_nonnull(chunk_open(d));
     g_assert_cmpmem(buf,chunk_read_array(d,0,sizeof(buf),buf,DITHER_NONE,NULL),
		     data,sizeof(data));
     chunk_close(d);
     g_object_unref(d);
     g_assert_cmpstr(stub_program_errors,==,"problem\n");

     stub_program_errors[0] = 0;
     g_assert_false(pipe_dialog_send_chunk(c,"cat >/dev/null; sleep 0.2; "
					   "echo problem >&2",NULL,FALSE,
					   DITHER_NONE,NULL,NULL));
     g_assert_cmpstr(stub_program_errors,==,"problem\n");
     g_assert_true(pipe_dialog_send_chunk(c,"cat >/dev/null; exec 2>&-; "
					  "sleep 0.2; false",NULL,FALSE,
					  DITHER_NONE,NULL,NULL));
     g_object_unref(c);
     assert_clean();
}

/* ---- Encoders and decoders ---- */

static int last_format(const gchar *extension)
{
     int i;
     for (i=fileformat_count()-1; i>=0; i--)
	  if (!g_strcmp0(fileformat_extension(i),extension)) return i;
     g_assert_not_reached();
}

static void test_cancel_save(gconstpointer extension)
{
     static const gchar *scripts[] = {
	  "sleep 30","cat >/dev/null; sleep 30",
	  "cat >\"$OUTFILE\"; exec >&- 2>&-; sleep 30"
     };
     gchar *name = g_strconcat("test",extension,NULL);
     gchar *filename = home_file(name),*contents;
     Chunk *c = big_chunk();
     guint i;
     for (i=0; i<G_N_ELEMENTS(scripts)*2; i++) {
	  set_script(scripts[i/2]);
	  /* The second time there is an old file */
	  if (i%2) g_assert_true(g_file_set_contents(filename,"old",-1,NULL));
	  cancel_soon();
	  g_assert_true(chunk_save(c,filename,last_format(extension),TRUE,
				   DITHER_NONE,NULL));
	  assert_cancelled();
	  if (i%2) {
	       g_assert_true(g_file_get_contents(filename,&contents,NULL,NULL));
	       g_assert_cmpstr(contents,==,"old");
	       g_free(contents);
	       g_assert_no_errno(g_unlink(filename));
	  } else
	       g_assert_cmpint(access(filename,F_OK),==,-1);
     }
     g_object_unref(c);
     g_free(filename);
     g_free(name);
     assert_clean();
}

/* All sample formats, with samples that fit in 8 bits */
static Chunk *next_format(Dataformat *f)
{
     static const gint16 data[] = { 0,256,-512,0x4000,-0x7F00,0x7F00 };
     static const Dataformat formats[] = {
	  { DATAFORMAT_PCM, 44100, 1, 0, 1, 1, FALSE },
	  { DATAFORMAT_PCM, 44100, 1, 0, 1, 1, TRUE },
	  { DATAFORMAT_PCM, 44100, 2, 0, 1, 2, FALSE },
	  { DATAFORMAT_PCM, 44100, 2, 0, 1, 2, TRUE },
	  { DATAFORMAT_PCM, 44100, 3, 0, 1, 3, FALSE },
	  { DATAFORMAT_PCM, 44100, 3, 0, 1, 3, TRUE },
	  { DATAFORMAT_PCM, 44100, 4, 0, 1, 4, FALSE },
	  { DATAFORMAT_PCM, 44100, 4, 0, 1, 4, TRUE },
	  { DATAFORMAT_PCM, 44100, 4, 1, 1, 4, FALSE },
	  { DATAFORMAT_PCM, 44100, 4, 1, 1, 4, TRUE },
	  { DATAFORMAT_PCM, 44100, 4, 2, 1, 4, FALSE },
	  { DATAFORMAT_PCM, 44100, 4, 2, 1, 4, TRUE },
	  { DATAFORMAT_FLOAT, 44100, sizeof(float), 0, 1, sizeof(float) },
	  { DATAFORMAT_FLOAT, 44100, sizeof(double), 0, 1, sizeof(double) }
     };
     static guint next = 0;
     Chunk *c,*d;
     if (next == 2*G_N_ELEMENTS(formats)) {
	  next = 0;
	  return NULL;
     }
     *f = formats[next/2];
     f->bigendian = next%2;
     next++;
     c = new_chunk(data,&s16_mono,sizeof(data));
     if (dataformat_samples_equal(f,&s16_mono)) return c;
     d = g_object_ref_sink(chunk_convert_sampletype(c,f));
     g_object_unref(c);
     return d;
}

/* Floating point formats have a slightly different scale */
static void assert_same_samples(Chunk *a, Chunk *b)
{
     Chunk *c[2] = { a,b },*d;
     gint16 buf[2][10];
     int i;
     for (i=0; i<2; i++) {
	  d = dataformat_samples_equal(&(c[i]->format),&s16_mono) ? c[i] :
	       chunk_convert_sampletype(c[i],&s16_mono);
	  g_object_ref_sink(d);
	  g_assert_cmpint(d->length,==,6);
	  g_assert_nonnull(chunk_open(d));
	  g_assert_cmpint(chunk_read_array(d,0,sizeof(buf[i]),buf[i],DITHER_NONE,
					   NULL),==,12);
	  chunk_close(d);
	  g_object_unref(d);
     }
     for (i=0; i<6; i++) g_assert_cmpint(ABS(buf[0][i]-buf[1][i]),<=,1);
}

/* The stand-in for the encoder just stores what it gets */
static gchar *save_and_get_args(Chunk *c, gchar *filename, gchar *extension,
				gboolean use_default)
{
     gchar *args,*name;
     set_script("cat >\"$OUTFILE\"");
     g_assert_false(chunk_save(c,filename,last_format(extension),use_default,
			       DITHER_NONE,NULL));
     name = home_file("args");
     g_assert_true(g_file_get_contents(name,&args,NULL,NULL));
     g_free(name);
     return args;
}

/* Lame can't read big-endian wav files, unsigned samples with more than 8 bits
 * or signed ones with 8 bits. */
static void test_mp3_formats(void)
{
     gchar *filename = home_file("test.wav"),*args,*expected;
     Dataformat f;
     Chunk *c,*d;
     expected = g_strdup_printf("--silent --preset cbr 80 - %s",filename);
     stub_mp3_settings = "--preset cbr 80";
     while ((c = next_format(&f)) != NULL) {
	  args = save_and_get_args(c,filename,".mp3",FALSE);
	  g_assert_cmpstr(args,==,expected);
	  g_free(args);
	  d = chunk_load(filename,DITHER_NONE,NULL);
	  g_assert_nonnull(d);
	  g_object_ref_sink(d);
	  g_assert_false(d->format.bigendian);
	  g_assert_cmpint(d->format.type,==,DATAFORMAT_PCM);
	  assert_same_samples(c,d);
	  g_object_unref(d);
	  g_object_unref(c);
	  g_assert_no_errno(g_unlink(filename));
     }
     stub_mp3_settings = NULL;
     g_free(expected);
     g_free(filename);
     assert_clean();
}

/* Oggenc reads raw data: unsigned with 8 bits, or signed with 16 or 24. It can't
 * read 24 bits in big-endian order. */
static void test_ogg_formats(void)
{
     gchar *filename = home_file("test.ogg"),*args,*expected,*contents;
     Dataformat f;
     Chunk *c,*d;
     gsize size;
     while ((c = next_format(&f)) != NULL) {
	  args = save_and_get_args(c,filename,".ogg",TRUE);
	  f.type = DATAFORMAT_PCM;
	  f.samplesize = MIN(f.samplesize,3);
	  f.packing = 0;
	  f.samplebytes = f.samplesize;
	  f.sign = (f.samplesize > 1);
	  f.bigendian = FALSE;
	  expected = g_strdup_printf("--raw -B %u -C 1 -R 44100 --raw-endianness 0 "
				     "--quiet -o %s -",8*f.samplesize,filename);
	  g_assert_cmpstr(args,==,expected);
	  g_free(expected);
	  g_free(args);
	  g_assert_true(g_file_get_contents(filename,&contents,&size,NULL));
	  d = new_chunk(contents,&f,size);
	  g_free(contents);
	  assert_same_samples(c,d);
	  g_object_unref(d);
	  g_object_unref(c);
	  g_assert_no_errno(g_unlink(filename));
     }
     g_free(filename);
     assert_clean();
}

/* The files get the wrong contents, so libsndfile doesn't try to open them */
static void test_cancel_load(gconstpointer name)
{
     static const gchar *scripts[] = {
	  "sleep 30","echo >\"${OUTFILE-$HOME/out}\"; sleep 30"
     };
     gchar *filename = home_file((gchar *)name);
     guint i;
     g_assert_true(g_file_set_contents(filename,"This is not audio",-1,
				       NULL));
     for (i=0; i<G_N_ELEMENTS(scripts); i++) {
	  set_script(scripts[i]);
	  cancel_soon();
	  g_assert_null(chunk_load(filename,DITHER_NONE,NULL));
	  assert_cancelled();
     }
     g_assert_no_errno(g_unlink(filename));
     g_free(filename);
     filename = home_file("out");
     g_unlink(filename);
     g_free(filename);
     assert_clean();
}

/* A decoder that makes no file. After MPlayer, the raw dialog comes instead. */
static void test_load_failed(gconstpointer name)
{
     gchar *filename = home_file((gchar *)name);
     g_assert_true(g_file_set_contents(filename,"This is not audio",-1,
				       NULL));
     set_script("exit 1");
     g_assert_null(chunk_load(filename,DITHER_NONE,NULL));
     g_assert_nonnull(strstr(stub_message,name));
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     g_assert_no_errno(g_unlink(filename));
     g_free(filename);
     assert_clean();
}

/* ---- SoX ---- */

static void test_cancel_sox(gconstpointer script)
{
     Chunk *c = big_chunk();
     set_script(script);
     cancel_soon();
     g_assert_null(chunk_convert_samplerate(c,22050,"sox_resample",DITHER_NONE,
					    NULL));
     assert_cancelled();
     g_object_unref(c);
     assert_clean();
}

/* All data is there when the output is closed, so there's no need to wait */
static void test_sox_stays(void)
{
     Chunk *c = big_chunk(),*d;
     gint64 t = g_get_monotonic_time();
     set_script("cat; exec >&- 2>&-; sleep 30");
     d = chunk_convert_samplerate(c,22050,"sox_resample",DITHER_NONE,NULL);
     g_assert_nonnull(d);
     g_object_ref_sink(d);
     g_assert_cmpint(d->length,==,BIG);
     g_assert_cmpint(g_get_monotonic_time()-t,<,10*G_USEC_PER_SEC);
     g_object_unref(d);
     g_object_unref(c);
     assert_clean();
}

/* ---- Main program ---- */

int main(int argc, char **argv)
{
     static gchar *programs[] = { "lame","oggenc","oggdec","mplayer","sox" };
     static const gchar script[] = 
	  "#!/bin/sh\nprintf '%s' \"$*\" >\"$HOME/args\"\n"
	  "eval \"$TEST_SCRIPT\"\n";
     gchar *home,*dir,*config,*bin,*path,*c;
     guint i;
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

     bin = home_file("bin");
     g_assert_no_errno(g_mkdir(bin,0700));
     path = g_strconcat(bin,":",g_getenv("PATH"),NULL);
     g_setenv("PATH",path,TRUE);
     g_free(path);
     for (i=0; i<G_N_ELEMENTS(programs); i++) {
	  c = g_build_filename(bin,programs[i],NULL);
	  g_assert_true(g_file_set_contents_full(c,script,-1,
						 G_FILE_SET_CONTENTS_NONE,0700,
						 NULL));
	  g_free(c);
     }

     g_test_add_func("/pipe/data",test_pipe);
     g_test_add_data_func("/pipe/cancel/no-input","sleep 30; cat",test_cancel);
     g_test_add_data_func("/pipe/cancel/no-output","echo problem >&2; "
			  "cat >/dev/null; sleep 30",test_cancel);
     g_test_add_data_func("/pipe/cancel/no-errors","exec 2>&-; cat >/dev/null; "
			  "sleep 30",test_cancel);
     g_test_add_data_func("/pipe/cancel/closed","cat; exec >&- 2>&-; sleep 30",
			  test_cancel);
     g_test_add_data_func("/pipe/cancel/ignored","trap '' PIPE HUP TERM; "
			  "while :; do sleep 0.1; done",test_cancel);
     g_test_add_data_func("/pipe/cancel/slow-output","cat >/dev/null; i=0; "
			  "while [ $i -lt 300 ]; do echo $i; i=$((i+1)); "
			  "sleep 0.1; done",test_cancel);
     g_test_add_data_func("/pipe/cancel/endless-output",
			  "echo problem >&2; sleep 0.2; exec yes",
			  test_cancel_endless);
     g_test_add_data_func("/pipe/cancel/endless-errors",
			  "sleep 0.2; yes problem >&2; true",
			  test_cancel_endless);
     g_test_add_func("/pipe/cancel/children",test_cancel_children);
     g_test_add_data_func("/save/cancel/mp3",".mp3",test_cancel_save);
     g_test_add_data_func("/save/cancel/ogg",".ogg",test_cancel_save);
     g_test_add_func("/save/mp3-formats",test_mp3_formats);
     g_test_add_func("/save/ogg-formats",test_ogg_formats);
     g_test_add_data_func("/load/cancel/lame","test.mp3",test_cancel_load);
     g_test_add_data_func("/load/cancel/oggdec","test.ogg",test_cancel_load);
     g_test_add_data_func("/load/cancel/mplayer","test.xyz",test_cancel_load);
     g_test_add_data_func("/load/failed/lame","test.mp3",test_load_failed);
     g_test_add_data_func("/load/failed/oggdec","test.ogg",test_load_failed);
     g_test_add_data_func("/sox/cancel/no-input","sleep 30",test_cancel_sox);
     g_test_add_data_func("/sox/cancel/no-output","cat >/dev/null; sleep 30",
			  test_cancel_sox);
     g_test_add_func("/sox/stays",test_sox_stays);
     r = g_test_run();

     inifile_quit();
     remove_private_directories();
     for (i=0; i<G_N_ELEMENTS(programs); i++) {
	  c = g_build_filename(bin,programs[i],NULL);
	  g_assert_no_errno(g_unlink(c));
	  g_free(c);
     }
     g_assert_no_errno(g_rmdir(bin));
     c = home_file("args");
     g_unlink(c);
     g_free(c);
     dir = home_file(".mhwaveedit");
     config = g_build_filename(dir,"config",NULL);
     g_unlink(config);
     /* These fail if a test has left temporary files */
     g_assert_no_errno(g_rmdir(dir));
     g_assert_no_errno(g_rmdir(home));
     g_free(config);
     g_free(dir);
     g_free(bin);
     g_free(home);
     return r;
}
