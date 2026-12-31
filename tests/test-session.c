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

/* Tests of the recovery after a crash. A child process edits documents and kills
 * itself, and then this process recovers them and compares the audio. */

#include <config.h>

#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <signal.h>
#include <string.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <glib/gstdio.h>
#ifdef HAVE_LIBSNDFILE
#include <sndfile.h>
#endif
#include "chunk.h"
#include "document.h"
#include "filetypes.h"
#include "inifile.h"
#include "session.h"
#include "tempfile.h"
#include "util.h"
#include "stubs.h"
#include "worker.h"

static Dataformat s16_mono = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .channels = 1, .samplebytes = 2, .sign = TRUE, .bigendian = IS_BIGENDIAN
};
static Dataformat s16_stereo = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .channels = 2, .samplebytes = 4, .sign = TRUE, .bigendian = IS_BIGENDIAN
};

/* Larger than what is kept in memory */
#define LARGE 200000
#define SMALL 1000

/* ---- Helpers ---- */

/* The result is freed when the test ends */
static gchar *home_file(const gchar *name)
{
     gchar *c = g_build_filename(g_getenv("HOME"),name,NULL);
     g_test_queue_free(c);
     return c;
}

/* Not so loud that mixing clips. The format must be a 16-bit one. */
static Chunk *noise(Dataformat *format, guint frames, guint32 seed)
{
     guint i;
     gint16 *data = g_malloc(frames*format->samplebytes);
     GRand *r = g_rand_new_with_seed(seed);
     for (i=0; i<frames*format->channels; i++) 
	  data[i] = g_rand_int_range(r,-9999,9999);
     g_rand_free(r);
     return chunk_new_from_datasource(
	  datasource_new_from_data(data,format,frames*format->samplebytes));
}

static gchar *make_wav(const gchar *name, guint frames, guint32 seed)
{
     gchar *c = home_file(name);
     Chunk *chunk = noise(&s16_mono,frames,seed);
     g_assert_false(chunk_save(chunk,c,-1,TRUE,DITHER_NONE,NULL));
     object_sink(chunk);
     return c;
}

static GByteArray *chunk_bytes(Chunk *c)
{
     GByteArray *a = g_byte_array_new();
     gchar *buf = g_malloc(65536);
     off_t pos=0,clip=0;
     guint i;
     g_assert_nonnull(chunk_open(c));
     while (pos < c->length) {
	  i = chunk_read_array(c,pos,65536,buf,DITHER_NONE,&clip);
	  if (i == 0) break;
	  g_byte_array_append(a,(guint8 *)buf,i);
	  pos += i/c->format.samplebytes;
     }
     chunk_close(c);
     g_free(buf);
     return a;
}

static void assert_same_audio(Chunk *c, const gchar *expected)
{
     GByteArray *a = chunk_bytes(c);
     gchar *b;
     gsize len;
     g_assert_true(g_file_get_contents(expected,&b,&len,NULL));
     g_assert_cmpmem(a->data,a->len,b,len);
     g_assert_cmpint(a->len,==,c->size);
     g_free(b);
     g_byte_array_unref(a);
}

/* Runs func, which must kill the process, in a child */
static pid_t crash(void (*func)(void))
{
     int status;
     pid_t p = fork();
     g_assert_cmpint(p,!=,-1);
     if (p == 0) {
	  func();
	  _exit(1);
     }
     g_assert_cmpint(waitpid(p,&status,0),==,p);
     g_assert_true(WIFSIGNALED(status));
     g_assert_cmpint(WTERMSIG(status),==,SIGKILL);
     return p;
}

/* Stores the audio of all documents that have changes */
static void store_expected(void)
{
     GList *l;
     Document *d;
     GByteArray *a;
     gchar name[32];
     int i=0;
     for (l=document_objects->list; l!=NULL; l=l->next) {
	  d = DOCUMENT(l->data);
	  if (d->filename != NULL && !document_can_undo(d)) continue;
	  a = chunk_bytes(d->chunk);
	  g_snprintf(name,sizeof(name),"expected%d",i++);
	  g_assert_true(g_file_set_contents(home_file(name),(gchar *)a->data,
					    a->len,NULL));
	  g_byte_array_unref(a);
     }
     g_assert_cmpint(stub_message_count,==,0);
}

static void die(void)
{
     store_expected();
     kill(getpid(),SIGKILL);
}

static Document *open_document(gchar *filename)
{
     /* Not in the worker thread, because a child has no thread for it if its parent
      * had one before fork() */
     Chunk *c = chunk_load(filename,DITHER_NONE,NULL);
     g_assert_nonnull(c);
     return g_object_ref_sink(document_new_with_chunk(c,filename,NULL));
}

/* Starts a session and recovers the only earlier one */
static gchar *first_name; /* What the user saw before the recovery */

static GList *recover(guint n_docs)
{
     gchar **names;
     GList *docs;
     struct session *s;
     session_init();
     g_assert_cmpint(g_list_length(session_list),==,1);
     s = session_list->data;
     g_assert_true(s->state == SESSION_CRASHED || 
		   s->state == SESSION_SUSPENDED);
     names = session_get_names(s);
     g_assert_cmpint(g_strv_length(names),==,s->documents);
     g_free(first_name);
     first_name = g_strdup(names[0]);
     g_strfreev(names);
     g_assert_false(session_recover(s,&docs));
     g_assert_null(s->datafiles);
     g_assert_cmpint(g_list_length(docs),==,n_docs);
     g_list_foreach(docs,(GFunc)g_object_ref_sink,NULL);
     session_free(s);
     return docs;
}

static void assert_recovered(GList *docs)
{
     gchar name[32];
     int i=0;
     for (; docs!=NULL; docs=docs->next) {
	  g_snprintf(name,sizeof(name),"expected%d",i++);
	  assert_same_audio(DOCUMENT(docs->data)->chunk,home_file(name));
	  /* So closing asks to save it, and saving asks for a name */
	  g_assert_null(DOCUMENT(docs->data)->filename);
     }
}

static guint count_files(const gchar *dir)
{
     GDir *d = g_dir_open(dir,0,NULL);
     const gchar *c;
     guint i=0;
     g_assert_nonnull(d);
     while ((c = g_dir_read_name(d)) != NULL)
	  if (g_str_has_prefix(c,"mhwaveedit-")) i++;
     g_dir_close(d);
     return i;
}

/* Ends the session. No files, objects or messages may be left. */
static void finish(GList *docs)
{
     g_list_free_full(docs,g_object_unref);
     g_assert_null(session_list);
     session_quit();
     /* The next start removes the empty directory of a crashed process */
     session_init();
     g_assert_null(session_list);
     session_quit();
     g_assert_cmpint(count_files(home_file(".mhwaveedit")),==,0);
     g_assert_cmpint(chunk_alive_count(),==,0);
     g_assert_cmpint(datasource_count(),==,0);
     g_assert_cmpint(stub_message_count,==,0);
}

/* ---- Edits, the same way as in mainwindow.c ---- */

static void do_cut(Document *d, off_t start, off_t length, Chunk **clipboard)
{
     *clipboard = g_object_ref_sink(chunk_get_part(d->chunk,start,length));
     document_update(d,chunk_remove_part(d->chunk,start,length),start,-length);
}

static void do_insert(Document *d, off_t start, Chunk *c)
{
     document_update_select(d,chunk_insert(d->chunk,c,start),start,c->length,
			    start,start+c->length);
}

static void do_mix(Document *d, off_t start, Chunk *c)
{
     Chunk *p = chunk_get_part(d->chunk,start,c->length);
     Chunk *m = chunk_mix(p,c,DITHER_NONE,NULL);
     document_update(d,chunk_replace_part(d->chunk,start,p->length,m),0,0);
     object_sink(p);
     object_sink(m);
}

static gboolean negate(void *in, guint size, chunk_writeout_func out, 
		       WriteoutID id, Dataformat *format)
{
     sample_t *s = in;
     guint i;
     for (i=0; i<size/sizeof(*s); i++) s[i] = -s[i];
     return out(id,in,size);
}

/* An effect. The selection must not be the whole document. */
static void effect_done(gboolean failed, gpointer user_data)
{
     g_assert_false(failed);
}

static void do_effect(Document *d, off_t start, off_t length)
{
     document_set_selection(d,start,start+length);
     document_apply(d,negate,NULL,CHUNK_FILTER_MANY,TRUE,NULL,effect_done,NULL);
     while (worker_busy()) g_main_context_iteration(NULL,TRUE);
}

static void edit_all(Document *d)
{
     Chunk *clip,*silence;
     document_set_mark(d,"1",10);
     do_cut(d,100,200,&clip);
     do_insert(d,50,clip);
     do_mix(d,300,clip);
     document_update(d,chunk_remove_part(d->chunk,7,3),7,-3);
     silence = chunk_new_empty(&s16_mono,40);
     do_insert(d,500,silence);
     do_effect(d,600,100);
     object_sink(silence);
     g_object_unref(clip);
}

/* ---- Tests ---- */

static void edits_child(void)
{
     Document *d;
     Chunk *clip;
     session_init();
     open_document(home_file("unchanged.wav"));
     edit_all(open_document(home_file("large.wav")));
     edit_all(open_document(home_file("small.wav")));
     /* An effect with a result that doesn't fit in memory, and undo */
     d = open_document(home_file("large.wav"));
     do_effect(d,1000,LARGE/2);
     do_cut(d,5,5,&clip);
     document_undo(d);
     /* New documents, one of them empty */
     g_object_ref_sink(document_new_with_chunk(clip,NULL,NULL));
     d = g_object_ref_sink(document_new_with_chunk(
				noise(&s16_stereo,100,9),NULL,NULL));
     document_update(d,chunk_remove_part(d->chunk,0,100),0,-100);
     die();
}

static void edits_again(void)
{
     GList *docs = recover(5);
     do_effect(docs->data,0,10);
     die();
}

static void test_edits(void)
{
     GList *docs;
     Document *d;
     gchar *md5[2],*c;
     gsize len;
     int i;
     make_wav("unchanged.wav",LARGE,1);
     make_wav("large.wav",LARGE,2);
     make_wav("small.wav",SMALL,3);
     for (i=0; i<2; i++) {
	  if (i == 1) {
	       crash(edits_child);
	       docs = recover(5);
	       assert_recovered(docs);
	       d = docs->data;
	       g_assert_cmpstr(d->titlename,==,"large.wav (recovered)");
	       g_assert_cmpint(document_get_mark(d,"1"),==,
			       document_get_mark(docs->next->data,"1"));
	       g_assert_cmpint(document_get_mark(d,"1"),==,7);
	       g_assert_cmpint(((Document *)g_list_last(docs)->data)
			       ->chunk->length,==,0);
	       finish(docs);
	       /* A second crash, before saving anything */
	       crash(edits_child);
	       crash(edits_again);
	       docs = recover(5);
	       assert_recovered(docs);
	       g_assert_cmpstr(((Document *)docs->data)->titlename,==,
			       "large.wav (recovered)");
	       finish(docs);
	  }
	  g_assert_true(g_file_get_contents(home_file("large.wav"),&c,&len,
					    NULL));
	  md5[i] = g_compute_checksum_for_data(G_CHECKSUM_MD5,(guchar *)c,len);
	  g_free(c);
     }
     g_assert_cmpstr(md5[0],==,md5[1]);
     g_free(md5[0]);
     g_free(md5[1]);
}

/* All kinds of Datasource */
static void kinds_child(void)
{
     Dataformat fp = s16_mono, u8 = s16_mono, be = s16_mono;
     TempFile tmp;
     Chunk *c,*e;
     Document *d;
     int map[] = { 0,-1,0 };
     GByteArray *a;

     session_init();
     u8.samplesize = u8.samplebytes = 1;
     u8.sign = FALSE;
     be.bigendian = !be.bigendian;
     fp.type = DATAFORMAT_FLOAT;
     fp.samplesize = fp.samplebytes = 4;
     fp.sign = fp.bigendian = 0;
     d = open_document(home_file("large.wav"));
     document_update(d,chunk_byteswap(d->chunk),0,0);
     document_update(d,chunk_clone_df(d->chunk,&s16_stereo),0,0);
     document_update(d,chunk_new_from_datasource(
			  datasource_channel_map(
			       ((DataPart *)d->chunk->parts->data)->ds,3,map)),
		     0,0);
     d = open_document(home_file("small.wav"));
     document_update(d,chunk_convert_sampletype(d->chunk,&fp),0,0);
     document_update(d,chunk_convert_sampletype(d->chunk,&u8),0,0);
     document_update(d,chunk_append(d->chunk,chunk_new_empty(&u8,99)),0,0);
     /* A finished recording */
     tmp = tempfile_init(&s16_mono,TRUE);
     c = noise(&s16_mono,LARGE,5);
     a = chunk_bytes(c);
     g_assert_false(tempfile_write(tmp,a->data,a->len));
     e = tempfile_finished(tmp);
     g_object_ref_sink(document_new_with_chunk(e,NULL,NULL));
     object_sink(c);
#ifdef HAVE_LIBSNDFILE
     d = open_document(home_file("a.flac"));
     g_assert_cmpint(((DataPart *)d->chunk->parts->data)->ds->type,==,
		     DATASOURCE_SNDFILE);
     document_update(d,chunk_remove_part(d->chunk,3,5),3,-5);
     /* Saved over while in use */
     d = open_document(home_file("b.flac"));
     document_update(d,chunk_remove_part(d->chunk,3,5),3,-5);
     g_assert_false(datasource_backup_unlink(home_file("b.flac")));
     g_assert_cmpint(((DataPart *)d->chunk->parts->data)->ds->type,==,
		     DATASOURCE_SNDFILE_TEMPORARY);
#endif
     die();
}

static void test_kinds(void)
{
     GList *docs;
     guint n=3;
#ifdef HAVE_LIBSNDFILE
     Chunk *c = noise(&s16_mono,LARGE,7);
     GByteArray *a = chunk_bytes(c);
     SF_INFO info = { .samplerate = 44100, .channels = 1, 
		      .format = SF_FORMAT_FLAC|SF_FORMAT_PCM_16 };
     SNDFILE *s;
     for (n=0; n<2; n++) {
	  s = sf_open(home_file(n?"b.flac":"a.flac"),SFM_WRITE,&info);
	  g_assert_nonnull(s);
	  sf_write_short(s,(short *)a->data,LARGE);
	  sf_close(s);
     }
     g_byte_array_unref(a);
     object_sink(c);
     n = 5;
#endif
     make_wav("large.wav",LARGE,2);
     make_wav("small.wav",SMALL,3);
     crash(kinds_child);
     docs = recover(n);
     assert_recovered(docs);
     finish(docs);
}

static const gchar odd_name[] = "a \n\t\\n \"\xff\xfe\xc3\xa9.wav";

static void names_child(void)
{
     Document *d;
     Chunk *clip;
     session_init();
     d = open_document(home_file(odd_name));
     document_set_mark(d,"a \n b",4);
     do_cut(d,1,1,&clip);
     die();
}

static void test_names(void)
{
     GList *docs;
     make_wav(odd_name,LARGE,2);
     crash(names_child);
     docs = recover(1);
     g_assert_cmpstr(first_name,==,
		     "a \n\t\\n \"\xef\xbf\xbd\xef\xbf\xbd\xc3\xa9.wav");
     assert_recovered(docs);
     g_assert_true(g_utf8_validate(((Document *)docs->data)->titlename,-1,
				   NULL));
     g_assert_cmpint(document_get_mark(docs->data,"a \n b"),==,3);
     finish(docs);
}

static void cut_child(void)
{
     Chunk *clip;
     session_init();
     do_cut(open_document(home_file("large.wav")),1,1,&clip);
     die();
}

/* The file isn't the same as before. The session is kept until it is. */
static void test_changed_file(void)
{
     gchar *file = make_wav("large.wav",LARGE,2), *moved = home_file("moved");
     struct stat st;
     struct timespec ts[2];
     GList *docs;
     int i;
     g_assert_no_errno(stat(file,&st));
     ts[0] = ts[1] = st.st_mtim;
     crash(cut_child);
     for (i=0; i<4; i++) {
	  if (i == 0) g_assert_no_errno(g_rename(file,moved));
	  if (i == 1) make_wav("large.wav",LARGE,3);
	  if (i == 2) make_wav("large.wav",LARGE-1,2);
	  if (i == 2) g_assert_no_errno(utimensat(AT_FDCWD,file,ts,0));
	  if (i == 3) {
	       g_unlink(file);
	       g_assert_no_errno(g_mkdir(file,0700));
	  }
	  docs = recover(0);
	  g_assert_cmpint(stub_message_count,==,1);
	  g_assert_nonnull(strstr(stub_message,file));
	  g_assert_nonnull(strstr(stub_message,"\nlarge.wav: "));
	  stub_message_count = 0;
	  session_quit();
     }
     g_assert_no_errno(g_rmdir(file));
     g_assert_no_errno(g_rename(moved,file));
     docs = recover(1);
     assert_recovered(docs);
     finish(docs);
}

static void two_child(void)
{
     Chunk *clip;
     Document *d;
     int i;
     session_init();
     for (i=0; i<2; i++) {
	  d = open_document(home_file(i?"small.wav":"large.wav"));
	  document_set_mark(d,i?"small":"large",20);
	  do_cut(d,1,1,&clip);
	  do_effect(d,1,100);
     }
     die();
}

#define CRASH_DATE 1234567890

/* Recovers one of the two documents and crashes before any change */
static void partly_child(void)
{
     GList *docs;
     session_init();
     ((struct session *)session_list->data)->date = CRASH_DATE;
     g_assert_false(session_recover(session_list->data,&docs));
     g_assert_cmpint(g_list_length(docs),==,1);
     g_assert_cmpint(stub_message_count,==,1);
     g_assert_nonnull(strstr(stub_message,"\nlarge.wav: "));
     session_free(session_list->data);
     kill(getpid(),SIGKILL);
}

/* After a second crash, each document is in one session only */
static void test_partly_recovered(void)
{
     gchar *file = make_wav("large.wav",LARGE,2), *moved = home_file("moved");
     struct session *s;
     struct stat st;
     GList *docs,*l,*next;
     pid_t old,new;
     int i,seen=0;
     make_wav("small.wav",SMALL,3);
     old = crash(two_child);
     g_assert_no_errno(g_rename(file,moved));
     new = crash(partly_child);
     g_assert_no_errno(g_rename(moved,file));
     session_init();
     g_assert_cmpint(g_list_length(session_list),==,2);
     for (l=session_list; l!=NULL; l=next) {
	  next = l->next;
	  s = l->data;
	  i = (s->pid == new);
	  if (!i) {
	       g_assert_cmpint(s->pid,==,old);
	       g_assert_no_errno(stat(s->logfile,&st));
	       g_assert_cmpint(st.st_mtime,==,CRASH_DATE);
	  }
	  g_assert_cmpint(s->documents,==,1);
	  g_assert_false(session_recover(s,&docs));
	  g_assert_null(s->datafiles);
	  g_assert_cmpint(g_list_length(docs),==,1);
	  g_assert_cmpint(document_get_mark(docs->data,i?"small":"large"),==,
			  19);
	  assert_same_audio(DOCUMENT(docs->data)->chunk,
			    home_file(i?"expected1":"expected0"));
	  g_list_free_full(docs,g_object_unref);
	  session_free(s);
	  seen |= 1<<i;
     }
     g_assert_cmpint(seen,==,3);
     finish(NULL);
}

/* The most levels that session.c allows (MAX_DEPTH) */
#define LEVELS 1000

#ifdef __SANITIZE_THREAD__
/* Each level is a lock, and the deadlock detector of GCC 16 can only follow 128 at
 * once. Data races are still found. */
const char *__tsan_default_options(void)
{
     return "detect_deadlocks=0";
}
#endif

/* Each byte swap from the menu adds two */
static void swap_many(Document *d, guint times)
{
     Chunk *c = g_object_ref_sink(chunk_byteswap(d->chunk)),*e;
     while (--times > 0) {
	  e = g_object_ref_sink(chunk_byteswap(c));
	  g_object_unref(c);
	  c = e;
     }
     document_update(d,c,0,0);
     g_object_unref(c);
}

static void long_chain_child(void)
{
     session_init();
     swap_many(open_document(home_file("small.wav")),LEVELS/2);
     die();
}

static void too_long_chain_child(void)
{
     Document *d,*e;
     Chunk *clip;
     session_init();
     d = open_document(home_file("small.wav"));
     swap_many(d,LEVELS/2);
     store_expected();
     swap_many(d,1);
     g_assert_cmpint(stub_message_count,==,1);
     g_assert_nonnull(strstr(stub_message,
			     "small.wav has been converted too many times"));
     stub_message_count = 0;
     if (!g_file_test(home_file("save"),G_FILE_TEST_EXISTS)) 
	  kill(getpid(),SIGKILL);
     /* Do what the message says */
     g_assert_false(save_document(d,home_file("saved.wav")));
     g_object_unref(d);
     e = open_document(home_file("saved.wav"));
     do_cut(e,1,1,&clip);
     die();
}

/* A document that was written to the session file can always be opened */
static void test_long_chain(void)
{
     GList *docs;
     make_wav("small.wav",SMALL,3);
     crash(long_chain_child);
     docs = recover(1);
     assert_recovered(docs);
     finish(docs);
     /* The last state that could be written stays */
     crash(too_long_chain_child);
     docs = recover(1);
     assert_recovered(docs);
     finish(docs);
     g_assert_true(g_file_set_contents(home_file("save"),"",0,NULL));
     crash(too_long_chain_child);
     docs = recover(1);
     assert_recovered(docs);
     finish(docs);
}

/* The moment when chunk_save has moved the old file away, but the new one doesn't
 * have its name yet */
static void moved_child(void)
{
     Chunk *clip;
     gchar *file = home_file("large.wav");
     session_init();
     do_cut(open_document(file),1,1,&clip);
     store_expected();
     g_assert_no_errno(g_rename(file,get_temp_filename(0)));
     kill(getpid(),SIGKILL);
}

static void saved_child(void)
{
     Chunk *clip;
     Document *d;
     gchar *file = home_file("large.wav");
     session_init();
     d = open_document(file);
     do_cut(open_document(file),5,5,&clip);
     do_cut(d,1,1,&clip);
     /* The other document still needs the old file */
     g_assert_false(save_document(d,file));
     die();
}

/* As when saving a selection over the file. No document gets saved. */
static void replaced_child(void)
{
     Chunk *clip,*c = noise(&s16_mono,SMALL,4);
     gchar *file = home_file("large.wav");
     session_init();
     do_cut(open_document(file),1,1,&clip);
     /* This one gets the file itself, and the first a copy */
     do_cut(open_document(file),2,2,&clip);
     g_assert_false(chunk_save(c,file,-1,TRUE,DITHER_NONE,NULL));
     die();
}

static Chunk *replace_and_die(Chunk *chunk, StatusBar *bar, gpointer file)
{
     g_assert_false(chunk_save(chunk,file,-1,TRUE,DITHER_NONE,bar));
     kill(getpid(),SIGKILL);
     return NULL;
}

/* The worker thread waits until the session file knows that the old file moved */
static void worker_child(void)
{
     Chunk *clip;
     Document *d;
     gchar *file = home_file("large.wav");
     session_init();
     d = open_document(file);
     do_cut(d,1,1,&clip);
     store_expected();
     run_document(d,replace_and_die,file);
}

static void test_saving(void)
{
     void (*children[])(void) = { moved_child, saved_child, replaced_child,
				  worker_child };
     GList *docs;
     guint i;
     for (i=0; i<G_N_ELEMENTS(children); i++) {
	  make_wav("large.wav",LARGE,2);
	  crash(children[i]);
	  docs = recover(i==2?2:1);
	  assert_recovered(docs);
	  finish(docs);
     }
}

/* Leaves temporary files that only the undo history, the clipboard and a saved
 * document use */
static void unused_child(void)
{
     Document *d;
     Chunk *clip;
     session_init();
     d = open_document(home_file("large.wav"));
     do_effect(d,1,LARGE-1);
     do_cut(d,1,LARGE-10,&clip);
     document_undo(d);
     document_undo(d);
     g_assert_false(document_can_undo(d));
     d = open_document(home_file("small.wav"));
     do_effect(d,1,10);
     g_assert_false(save_document(d,home_file("saved.wav")));
     g_assert_cmpint(count_files(get_temp_directory(0)),==,2);
     die();
}

static void test_nothing_to_recover(void)
{
     make_wav("large.wav",LARGE,2);
     make_wav("small.wav",SMALL,3);
     crash(unused_child);
     session_init();
     finish(NULL);
}

static void write_tempfile(gboolean finished)
{
     guint8 data[1000];
     TempFile tmp = tempfile_init(&s16_mono,TRUE);
     memset(data,finished?1:2,sizeof(data));
     g_assert_false(tempfile_write(tmp,data,sizeof(data)));
     if (finished) g_object_ref_sink(tempfile_finished(tmp));
}

static void recording_child(void)
{
     Chunk *clip;
     session_init();
     write_tempfile(TRUE);
     do_cut(open_document(home_file("large.wav")),1,1,&clip);
     write_tempfile(FALSE);
     die();
}

/* A recording that was not finished is still found as a file, and so are all
 * files of an older version, which leaves the session file empty */
static void test_leftover_files(void)
{
     struct session *s;
     GList *docs;
     gchar *c,*d;
     gsize len;
     int i;
     make_wav("large.wav",LARGE,2);
     for (i=0; i<3; i++) {
	  crash(recording_child);
	  session_init();
	  s = session_list->data;
	  g_assert_cmpint(s->documents,==,1);
	  g_assert_cmpint(g_list_length(s->datafiles),==,1);
	  if (i == 0)
	       g_assert_false(session_recover(s,&docs));
	  else {
	       c = g_strdup(s->logfile);
	       session_free(s);
	       session_quit();
	       if (i == 1) g_assert_no_errno(truncate(c,0));
	       else {
		    /* Cut off by a crash of the system */
		    g_assert_true(g_file_get_contents(c,&d,&len,NULL));
		    g_assert_no_errno(truncate(c,len-1));
		    g_free(d);
	       }
	       g_free(c);
	       session_init();
	       s = session_list->data;
	       g_assert_cmpint(s->documents,==,0);
	       g_assert_cmpint(g_list_length(s->datafiles),==,2);
	       g_assert_false(session_recover(s,&docs));
	       g_assert_null(docs);
	       g_assert_cmpint(stub_message_count,==,i-1);
	       stub_message_count = 0;
	  }
	  if (i == 0) assert_recovered(docs);
	  /* See session_resume in sessiondialog.c */
	  g_assert_cmpint(g_list_length(s->datafiles),==,i==0?1:2);
	  while (s->datafiles != NULL) {
	       g_assert_no_errno(g_unlink(s->datafiles->data));
	       g_free(s->datafiles->data);
	       s->datafiles = g_list_delete_link(s->datafiles,s->datafiles);
	  }
	  session_free(s);
	  finish(docs);
     }
}

static void test_delete(void)
{
     struct session *s;
     GList *docs;
     int fd;
     make_wav("large.wav",LARGE,2);
     make_wav("small.wav",SMALL,3);
     make_wav("unchanged.wav",SMALL,3);
     crash(edits_child);
     session_init();
     s = session_list->data;
     g_assert_cmpint(count_files(get_temp_directory(0)),>,2);
     /* Another instance recovers it at the same time */
     fd = open(s->logfile,O_RDONLY);
     g_assert_no_errno(flock(fd,LOCK_EX));
     g_assert_true(session_recover(s,&docs));
     g_assert_true(session_delete(s));
     g_assert_cmpint(stub_message_count,==,2);
     stub_message_count = 0;
     close(fd);
     g_assert_false(session_delete(s));
     g_assert_true(g_file_test(home_file("large.wav"),G_FILE_TEST_EXISTS));

     /* It was faster */
     crash(cut_child);
     session_quit();
     session_init();
     s = session_list->data;
     g_assert_no_errno(g_unlink(s->logfile));
     g_assert_true(session_recover(s,&docs));
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     session_free(s);
     finish(NULL);
}

/* A second instance must leave the files of the first alone */
static void test_running(void)
{
     Chunk *clip;
     Document *d;
     struct session *s;
     int i,status;
     pid_t child;
     session_init();
     for (i=0; i<2; i++) {
	  child = fork();
	  if (child == 0) {
	       session_init();
	       g_assert_cmpint(g_list_length(session_list),==,1);
	       s = session_list->data;
	       g_assert_cmpint(s->state,==,SESSION_UNKNOWN);
	       session_quit();
	       _exit(0);
	  }
	  g_assert_cmpint(waitpid(child,&status,0),==,child);
	  g_assert_cmpint(status,==,0);
	  g_assert_cmpint(count_files(home_file(".mhwaveedit")),==,1+i);
	  if (i == 1) break;
	  make_wav("small.wav",SMALL,3);
	  d = open_document(home_file("small.wav"));
	  do_cut(d,1,1,&clip);
     }
     g_object_unref(clip);
     finish(g_list_append(NULL,d));
}

static void move_files(const gchar *from, const gchar *to)
{
     GDir *d;
     const gchar *c;
     gchar *a,*b;
     g_mkdir(to,0700);
     d = g_dir_open(from,0,NULL);
     while ((c = g_dir_read_name(d)) != NULL) {
	  a = g_build_filename(from,c,NULL);
	  b = g_build_filename(to,c,NULL);
	  g_assert_no_errno(g_rename(a,b));
	  g_free(a);
	  g_free(b);
     }
     g_dir_close(d);
     g_assert_no_errno(g_rmdir(from));
}

/* Two instances that started at the same moment can get the same number */
static void test_same_number(void)
{
     gchar *dir = home_file(".mhwaveedit"), *aside = home_file("aside");
     struct session *s;
     GList *docs;
     int i;
     make_wav("large.wav",LARGE,2);
     move_files(dir,aside);
     g_mkdir(dir,0700);
     crash(recording_child);
     move_files(dir,home_file("first"));
     g_mkdir(dir,0700);
     crash(recording_child);
     move_files(home_file("first"),dir);
     move_files(aside,dir);
     session_init();
     g_assert_cmpint(g_list_length(session_list),==,2);
     for (i=0; i<2; i++) {
	  s = session_list->data;
	  g_assert_cmpint(s->id,==,1);
	  g_assert_cmpint(g_list_length(s->datafiles),==,1);
	  if (i == 0) {
	       g_assert_false(session_recover(s,&docs));
	       assert_recovered(docs);
	       g_list_free_full(docs,g_object_unref);
	  }
	  g_assert_false(i == 0 ? g_unlink(s->datafiles->data) != 0 : 
			 session_delete(s));
	  if (i == 0) session_free(s);
     }
     finish(NULL);
}

static void check_mode(const gchar *dir)
{
     GDir *d = g_dir_open(dir,0,NULL);
     const gchar *c;
     gchar *name;
     struct stat st;
     while ((c = g_dir_read_name(d)) != NULL) {
	  if (!g_str_has_prefix(c,"mhwaveedit-")) continue;
	  name = g_build_filename(dir,c,NULL);
	  g_assert_no_errno(stat(name,&st));
	  g_assert_cmphex(st.st_mode & 077,==,0);
	  if (S_ISDIR(st.st_mode)) check_mode(name);
	  g_free(name);
     }
     g_dir_close(d);
}

/* The disk is full while the session file is written */
static void test_full_disk(void)
{
     struct rlimit old,lim;
     mode_t mask = umask(0);
     Chunk *clip;
     Document *d;
     gchar *c,*before,*after;
     int i;
     signal(SIGXFSZ,SIG_IGN);
     make_wav("large.wav",LARGE,2);
     make_wav("small.wav",SMALL,3);
     session_init();
     d = open_document(home_file("large.wav"));
     do_cut(d,1,1,&clip);
     g_object_unref(clip);
     check_mode(home_file(".mhwaveedit"));
     c = g_strdup_printf("%s/mhwaveedit-session-%d-%d-r",
			 home_file(".mhwaveedit"),(int)getpid(),
			 session_get_id());
     g_assert_true(g_file_get_contents(c,&before,NULL,NULL));

     g_assert_no_errno(getrlimit(RLIMIT_FSIZE,&old));
     lim = old;
     lim.rlim_cur = 100;
     g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&lim));
     for (i=0; i<5; i++) {
	  do_cut(d,1,1,&clip);
	  g_object_unref(clip);
     }
     g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&old));
     g_assert_cmpint(d->chunk->length,==,LARGE-6);
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     g_assert_true(g_file_get_contents(c,&after,NULL,NULL));
     g_assert_cmpstr(before,==,after);
     g_free(after);

     /* It works again when there is space */
     document_undo(d);
     g_assert_true(g_file_get_contents(c,&after,NULL,NULL));
     g_assert_cmpstr(before,!=,after);
     g_free(before);
     g_free(after);
     g_free(c);
     umask(mask);
     finish(g_list_append(NULL,d));
}

/* Writes a session file with a correct checksum for the process p */
static void write_description(pid_t p, const gchar *text)
{
     gchar *sum = g_compute_checksum_for_string(G_CHECKSUM_SHA256,text,-1);
     gchar *c = g_strdup_printf("mhwaveedit-session 1 %s\n%s",sum,text);
     gchar *name = g_strdup_printf("%s/mhwaveedit-session-%d-1-r",
				   home_file(".mhwaveedit"),(int)p);
     g_assert_true(g_file_set_contents(name,c,-1,NULL));
     g_free(name);
     g_free(c);
     g_free(sum);
}

static void kill_child(void)
{
     kill(getpid(),SIGKILL);
}

static void test_hostile(void)
{
     gchar *file = make_wav("large.wav",SMALL,2);
     pid_t p = crash(kill_child);
     struct stat st;
     GString *g = g_string_new(NULL);
     guint i,n_docs=0;
     GByteArray *a,*b;
     struct session *s;
     GList *docs;
     g_autofree gchar *info = NULL;
#define FMT " 0 44100 2 0 1 1 0 "
#define END "\nd" FMT "x\np 0 0 10\n"
     /* Each has a single document, which isn't usable */
     const gchar *bad[] = {
	  "s 1" FMT "%s1001 -1 44 %s", "s 1" FMT "%s1000 -1 45 %s",
	  "s 1" FMT "%s1000 -1 9223372036854775807 %s",
	  "s 1" FMT "%s4611686018427387903 -1 44 %s",
	  "s 1" FMT "%s9223372036854775807 -1 44 %s",
	  "s 1" FMT "%s99999999999999999999 -1 44 %s",
	  "s 1" FMT "%s-1 -1 44 %s", "s 1" FMT "%s1000 -1 -44 %s",
	  "s 1 0 44100 3 1 1 1 0 %s10 -1 44 %s", 
	  "s 1 0 44100 0 0 1 1 0 %s10 -1 44 %s",
	  "s 1 0 0 2 0 1 1 0 %s10 -1 44 %s",
	  "s 1 0 44100 2 0 0 1 0 %s10 -1 44 %s",
	  "s 1 1 44100 2 0 1 1 0 %s10 -1 44 %s",
	  "s 4 0 44100 3 0 1 1 0 %s10 -1 44 %s",
	  "s 4 0 44100 2 0 2 1 0 %s10 -1 0 %s",
	  "s 0" FMT "%s1000 -1 44 %s", "s 6" FMT "%s1000 0 44 %s", 
	  "s 7" FMT "%s1000 0 44 %s", "s 8" FMT "%s1000 5 44 %s", 
	  "s 11" FMT "%s1000 0 44 %s", "s %s%s", "s", "x", "",
	  "s 3" FMT "10 -1 0 0 0 \nd" FMT "x\np%s%s",
	  "s 3" FMT "10 -1 0 0 0 \nd" FMT "x\np -1 0 10%s%s",
	  "s 3" FMT "9 -1 0 0 0 %s%s",
	  "s 3 0 44100 2 0 2 1 0 %s10 -1 0 %s",
	  "s 3" FMT "10 -1 0 0 0 \ns 9 0 44100 2 0 2 1 0 10 0 0 0 0 %s%s",
	  "s 3" FMT "10 -1 0 0 0 \ns 10 0 44100 2 0 2 1 0 10 0 0 0 0 1%s%s",
     };
     g_assert_no_errno(stat(file,&st));
     info = g_strdup_printf("%" G_GINT64_FORMAT " %" G_GINT64_FORMAT " %s",
			    (gint64)st.st_size,STAT_MTIME(st),file);
     for (i=0; i<G_N_ELEMENTS(bad); i++) {
	  g_string_printf(g,bad[i],"",info);
	  /* The two with a wrong reference use the last source */
	  if (strstr(bad[i],"\ns "))
	       g_string_append(g,"\nd 0 44100 2 0 2 1 0 x\np 1 0 10\n");
	  else if (strstr(bad[i],"\nd") == NULL) g_string_append(g,END);
	  write_description(p,g->str);
	  session_init();
	  s = session_list->data;
	  g_assert_false(session_recover(s,&docs));
	  g_test_message("%u: %s",i,g->str);
	  g_assert_nonnull(strstr(stub_message,"x: "));
	  stub_message[0] = 0;
	  n_docs += g_list_length(docs);
	  g_assert_cmpint(stub_message_count,>,0);
	  stub_message_count = 0;
	  g_list_free_full(docs,g_object_unref);
	  g_assert_cmpint(datasource_count(),==,0);
	  /* It is kept */
	  g_assert_false(session_delete(s));
	  finish(NULL);
     }
     g_assert_cmpint(n_docs,==,0);

     /* Files that don't belong to the session are never taken over, whatever it
      * says. The first two are right, and the last is a very long chain. */
     g_string_printf(g,"s 1" FMT "1000 -1 44 %s\ns 2" FMT "1000 -1 44 %s\n"
		     "u %s\nd" FMT "a\np 0 0 1000\nm 1001 x\nm 5 \\377\n"
		     "m 1000 y\nd" FMT "b\np 1 0 1000\n",info,info,file);
     for (i=2; i<3*LEVELS; i++) {
	  if (i == LEVELS+1) 
	       g_string_append_printf(g,"d" FMT "long\np %u 0 1000\n",i-1);
	  g_string_append_printf(g,"s 7" FMT "1000 %u 0 0 0 \n",i-1);
     }
     g_string_append_printf(g,"d" FMT "c\np %u 0 1000\n",i-1);
     write_description(p,g->str);
     docs = NULL;
     session_init();
     s = session_list->data;
     g_assert_false(session_recover(s,&docs));
     g_assert_cmpint(g_list_length(docs),==,3);
     g_assert_cmpint(stub_message_count,==,1);
     g_assert_cmpint(((DataPart *)((Document *)docs->next->data)
		      ->chunk->parts->data)->ds->type,==,DATASOURCE_VIRTUAL);
     a = chunk_bytes(((Document *)docs->data)->chunk);
     b = chunk_bytes(((Document *)docs->next->next->data)->chunk);
     g_assert_cmpmem(a->data,a->len,b->data,b->len);
     g_byte_array_unref(a);
     g_byte_array_unref(b);
     stub_message_count = 0;
     g_assert_cmpint(((Document *)docs->data)->marks.length,==,1);
     g_assert_cmpint(document_get_mark(docs->data,"y"),==,1000);
     g_list_free_full(docs,g_object_unref);
     g_assert_false(session_delete(s));
     finish(NULL);
     g_assert_true(g_file_test(file,G_FILE_TEST_EXISTS));
     g_string_free(g,TRUE);
}

static void damage_child(void)
{
     Document *d;
     int map[] = { 1,-1,0 };
     session_init();
     d = open_document(home_file("large.wav"));
     document_set_mark(d,"1",5);
     document_update(d,chunk_byteswap(d->chunk),0,0);
     document_update(d,chunk_clone_df(d->chunk,&s16_stereo),0,0);
     document_update(d,chunk_new_from_datasource(
			  datasource_channel_map(
			       ((DataPart *)d->chunk->parts->data)->ds,3,map)),
		     0,0);
     d = open_document(home_file("large.wav"));
     document_update(d,chunk_convert_sampletype(d->chunk,&dataformat_sample_t),
		     0,0);
     die();
}

/* Changes numbers in a real description. Whatever can be opened must be readable
 * without a crash. */
static void test_random_damage(void)
{
     GRand *r = g_rand_new_with_seed(58);
     static const gchar *values[] = { "0","1","-1","2","3","4","7","8","9","10",
	  "255","65535","2147483647","-2147483648","4294967295","99999999",
	  "4611686018427387904","9223372036854775807" };
     gchar *text,*c;
     gchar **words;
     GList *docs,*l;
     struct session *s;
     pid_t p;
     guint i,n,ok=0;
     gchar buf[4096];
     off_t clip=0;
     for (i=0; i<400; i++) {
	  if (i == 0) {
	       make_wav("large.wav",LARGE,2);
	       crash(damage_child);
	       session_init();
	       s = session_list->data;
	       text = g_strdup(s->description);
	       g_assert_false(session_delete(s));
	       session_quit();
	  }
	  words = g_strsplit(text," ",-1);
	  n = g_rand_int_range(r,0,g_strv_length(words)-1);
	  g_free(words[n]);
	  words[n] = g_strdup(values[g_rand_int_range(r,0,
						      G_N_ELEMENTS(values))]);
	  c = g_strjoinv(" ",words);
	  p = crash(kill_child);
	  write_description(p,c);
	  g_free(c);
	  g_strfreev(words);
	  session_init();
	  g_assert_cmpint(g_list_length(session_list),==,1);
	  s = session_list->data;
	  g_assert_false(session_recover(s,&docs));
	  for (l=docs; l!=NULL; l=l->next) {
	       Chunk *k = DOCUMENT(l->data)->chunk;
	       ok++;
	       if (k->length == 0 || chunk_open(k) == NULL) continue;
	       chunk_read_array(k,0,sizeof(buf),buf,DITHER_NONE,&clip);
	       chunk_read_array(k,k->length-1,sizeof(buf),buf,DITHER_NONE,&clip);
	       chunk_close(k);
	  }
	  g_list_free_full(docs,g_object_unref);
	  stub_message_count = 0;
	  if (g_file_test(s->logfile,G_FILE_TEST_EXISTS)) session_delete(s);
	  else session_free(s);
	  finish(NULL);
     }
     g_assert_cmpint(ok,>,100);
     g_free(text);
     g_rand_free(r);
}

/* Many small edits on a one hour file */
static void test_speed(void)
{
     Document *d;
     Chunk *c,*e;
     GList *l;
     guint i;
     gint64 t;
     Dataformat *f = &s16_stereo;
     Datasource *ds = datasource_new_silent(f,3600*44100);
     GList *parts = NULL;
     DataPart *dp;
     for (i=0; i<5000; i++) {
	  dp = g_new(DataPart,1);
	  dp->ds = g_object_ref_sink(ds);
	  dp->position = i*20000;
	  dp->length = 19999;
	  parts = g_list_append(parts,dp);
     }
     c = chunk_new_from_parts(f,parts);
     session_init();
     d = g_object_ref_sink(document_new_with_chunk(c,NULL,NULL));
     do_cut(d,1000,1,&e);
     g_object_unref(e);
     t = g_get_monotonic_time();
     for (i=0; i<20; i++) session_update();
     t = (g_get_monotonic_time()-t)/20;
     g_test_message("5000 parts: %" G_GINT64_FORMAT " us",t);
     for (l=d->chunk->parts,i=0; l!=NULL; l=l->next) i++;
     g_assert_cmpint(i,==,5001);
     finish(g_list_append(NULL,d));
}

/* Ends the program while documents are open */
static void suspended_child(void)
{
     Chunk *clip;
     Document *d[3];
     int i;
     session_init();
     d[0] = open_document(home_file("unchanged.wav"));
     document_set_mark(d[0],"1",5);
     g_assert_false(session_unsaved());
     session_suspend();
     g_assert_false(datasource_keep_files);

     d[1] = open_document(home_file("large.wav"));
     edit_all(d[1]);
     document_set_mark(d[0],"1",DOCUMENT_BAD_MARK);
     d[2] = open_document(home_file("small.wav"));
     do_cut(d[2],1,10,&clip);
     g_assert_true(session_unsaved());
     store_expected();
     session_suspend();
     for (i=0; i<3; i++) g_object_unref(d[i]);
     g_object_unref(clip);
     g_assert_cmpint(chunk_alive_count(),==,0);
     g_assert_cmpint(datasource_count(),==,0);
     session_quit();
     g_assert_cmpint(stub_message_count,==,0);
     _exit(0);
}

static void test_suspend(void)
{
     GList *docs;
     siginfo_t info;
     pid_t p;
     make_wav("large.wav",LARGE,2);
     make_wav("small.wav",SMALL,3);
     make_wav("unchanged.wav",SMALL,4);
     p = fork();
     if (p == 0) suspended_child();
     /* Until waitpid, it looks like another process has the number now */
     g_assert_no_errno(waitid(P_PID,p,&info,WEXITED|WNOWAIT));
     g_assert_cmpint(info.si_code,==,CLD_EXITED);
     g_assert_cmpint(info.si_status,==,0);
     g_assert_no_errno(kill(p,0));
     docs = recover(2);
     assert_recovered(docs);
     g_assert_cmpint(waitpid(p,NULL,0),==,p);
     finish(docs);
}

static void test_exit(void)
{
     GList *docs = NULL;
     make_wav("large.wav",LARGE,2);
     make_wav("small.wav",SMALL,3);
     session_init();
     docs = g_list_append(docs,open_document(home_file("large.wav")));
     docs = g_list_append(docs,open_document(home_file("small.wav")));
     g_list_foreach(docs,(GFunc)edit_all,NULL);
     g_assert_cmpint(count_files(home_file(".mhwaveedit")),==,2);
     finish(docs);
}

int main(int argc, char **argv)
{
     gchar *home,*dir,*argv2[] = { "rm", "-rf", NULL, NULL };
     int r;

     g_test_init(&argc,&argv,NULL);

     /* The same as in test-core.c */
     home = g_dir_make_tmp("mhwaveedit-test-XXXXXX",NULL);
     g_assert_nonnull(home);
     g_setenv("HOME",home,TRUE);
     g_unsetenv("TEMP");
     g_unsetenv("TMP");
     setlocale(LC_NUMERIC,"POSIX");
     floating_point_check();
     inifile_init();
     dir = g_build_filename(home,".mhwaveedit",NULL);
     g_mkdir_with_parents(dir,0755);
     chunk_filter_use_floating_tempfiles = TRUE;
     sample_convert_mode = CONVERT_MODE_NOOFFS;
     document_objects = list_object_new(FALSE);

     g_test_add_func("/session/edits",test_edits);
     g_test_add_func("/session/kinds",test_kinds);
     g_test_add_func("/session/names",test_names);
     g_test_add_func("/session/changed-file",test_changed_file);
     g_test_add_func("/session/partly-recovered",test_partly_recovered);
     g_test_add_func("/session/long-chain",test_long_chain);
     g_test_add_func("/session/saving",test_saving);
     g_test_add_func("/session/nothing-to-recover",test_nothing_to_recover);
     g_test_add_func("/session/leftover-files",test_leftover_files);
     g_test_add_func("/session/delete",test_delete);
     g_test_add_func("/session/running",test_running);
     g_test_add_func("/session/same-number",test_same_number);
     g_test_add_func("/session/full-disk",test_full_disk);
     g_test_add_func("/session/hostile",test_hostile);
     g_test_add_func("/session/random-damage",test_random_damage);
     g_test_add_func("/session/speed",test_speed);
     g_test_add_func("/session/suspend",test_suspend);
     g_test_add_func("/session/exit",test_exit);
     r = g_test_run();

     g_object_unref(g_object_ref_sink(document_objects));
     inifile_quit();
     argv2[2] = home;
     g_spawn_sync(NULL,argv2,NULL,G_SPAWN_SEARCH_PATH,NULL,NULL,NULL,NULL,NULL,
		  NULL);
     g_free(dir);
     g_free(home);
     return r;
}
