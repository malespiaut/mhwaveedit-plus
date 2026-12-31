/*
 * Copyright (C) 2006 2009, Magnus Hjorth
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


#include <config.h>

#include <sys/types.h>
#include <dirent.h>
#include <sys/stat.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <utime.h>
#include <glib/gstdio.h>

#include "session.h"
#include "efile.h"
#include "coreui.h"
#include "tempfile.h"
#include "gettext.h"
#include "util.h"

static int current_id = 0;
static gchar *current_file = NULL;
GList *session_list = NULL;

static gboolean recovering = FALSE;

/* ---- The session file ----
 *
 * It describes the unsaved documents as text, with one item on each line:
 *   mhwaveedit-session 1 CHECKSUM	SHA-256 of all other lines
 *   s TYPE FORMAT LENGTH SOURCE OFFSET SIZE MTIME STRING
 *	A Datasource. TYPE is one of the DATASOURCE_ values. SOURCE is the one it 
 *	refers to, or -1. The next three are for the file. STRING is the file
 *	name, or the map for DATASOURCE_CHANMAP. 
 *   d FORMAT NAME		A document, followed by its parts and marks
 *   p SOURCE POSITION LENGTH
 *   m POSITION NAME
 *   u FILENAME			A temporary file that these documents don't use
 * FORMAT is type, samplerate, samplesize, packing, channels, sign and bigendian
 * of a Dataformat. Sources are numbered from 0 and only refer to earlier ones.
 * Names are escaped with g_strescape. 
 *
 * Older versions left the file empty. */

#define SESSION_HEADER "mhwaveedit-session 1 "

/* The functions that read audio from a source call themselves for the one it 
 * refers to, and so do those that open, close and free it. That takes up to 250 
 * bytes of the stack for each level. */
#define MAX_DEPTH 1000

static void describe_format(GString *s, Dataformat *f)
{
     g_string_append_printf(s," %d %u %u %d %d %d %d",f->type,f->samplerate,
			    f->samplesize,f->packing,f->channels,
			    f->sign?1:0,f->bigendian?1:0);
}

/* Writes the data of a DATASOURCE_REAL to a temporary file */
static gboolean make_backup(Datasource *ds, GError **err)
{
     gchar *name;
     guint i;
     gboolean b = FALSE;
     g_autofree gchar *buf = g_malloc(58+ds->bytes);
     guint len = get_wav_header(&(ds->format),ds->bytes,buf);
     memcpy(buf+len,ds->data.real,ds->bytes);
     for (i=0; !b && (name=get_temp_filename(i))!=NULL; i++) {
	  g_clear_error(err);
	  b = g_file_set_contents_full(name,buf,len+ds->bytes,
				       G_FILE_SET_CONTENTS_NONE,0600,err);
	  if (b) ds->backup = name;
	  else {
	       g_unlink(name);
	       g_free(name);
	  }
     }
     return !b;
}

/* Adds ds, and those it refers to, unless they are in ids already. Sets the tag to
 * the number of levels below it. Returns its number or -1 on error. */
static gint describe_source(Datasource *ds, GHashTable *ids, GString *s,
			    GError **err)
{
     guint8 head[58];
     gpointer p;
     gint i,r=-1,ref=-1,type;
     off_t offset = 0;
     g_autofree gchar *name = NULL;
     GString *map;

     if (g_hash_table_lookup_extended(ids,ds,NULL,&p)) 
	  return GPOINTER_TO_INT(p);
     datasource_lock(ds);
     type = ds->type;
     ds->tag = 0;
     switch (type) {
     case DATASOURCE_REAL:
	  if (ds->backup == NULL) {
	       if (make_backup(ds,err)) goto done;
	       datasource_stat_file(ds);
	  }
	  type = DATASOURCE_TEMPFILE;
	  offset = get_wav_header(&(ds->format),ds->bytes,head);
	  name = g_strescape(ds->backup,NULL);
	  break;
     case DATASOURCE_VIRTUAL:
     case DATASOURCE_TEMPFILE:
	  offset = ds->data.virtual.offset;
	  name = g_strescape(ds->data.virtual.filename,NULL);
	  break;
     case DATASOURCE_SNDFILE:
     case DATASOURCE_SNDFILE_TEMPORARY:
	  name = g_strescape(ds->data.sndfile.filename,NULL);
	  break;
     case DATASOURCE_REF:
	  /* The same as the other one */
	  r = describe_source(ds->data.clone,ids,s,err);
	  ds->tag = ds->data.clone->tag;
	  goto done;
     case DATASOURCE_CLONE:
     case DATASOURCE_BYTESWAP:
     case DATASOURCE_CONVERT:
	  ref = describe_source(ds->data.clone,ids,s,err);
	  if (ref < 0) goto done;
	  ds->tag = ds->data.clone->tag+1;
	  break;
     case DATASOURCE_CHANMAP:
	  ref = describe_source(ds->data.chanmap.clone,ids,s,err);
	  if (ref < 0) goto done;
	  ds->tag = ds->data.chanmap.clone->tag+1;
	  map = g_string_new(NULL);
	  for (i=0; i<ds->format.channels; i++)
	       g_string_append_printf(map,"%d ",ds->data.chanmap.map[i]);
	  name = g_string_free(map,FALSE);
	  break;
     }
     g_string_append_printf(s,"s %d",type);
     describe_format(s,&(ds->format));
     g_string_append_printf(s," %" G_GINT64_FORMAT " %d %" G_GINT64_FORMAT 
			    " %" G_GINT64_FORMAT " %" G_GINT64_FORMAT " %s\n",
			    (gint64)ds->length,ref,(gint64)offset,
			    ds->file_size,ds->file_mtime,name?name:"");
     r = g_hash_table_size(ids);
     g_hash_table_insert(ids,ds,GINT_TO_POINTER(r));

done:
     datasource_unlock(ds);
     return r;
}

static gboolean describe_document(Document *d, GHashTable *ids, GString *s,
				  GError **err)
{
     g_autoptr(GString) t = g_string_new("d");
     GList *l;
     DataPart *dp;
     gchar *c;
     gint i;
     describe_format(t,&(d->chunk->format));
     c = g_strescape(d->titlename,NULL);
     g_string_append_printf(t," %s\n",c);
     g_free(c);
     for (l=d->chunk->parts; l!=NULL; l=l->next) {
	  dp = (DataPart *)l->data;
	  i = describe_source(dp->ds,ids,s,err);
	  if (i < 0) return TRUE;
	  if (dp->ds->tag > MAX_DEPTH) {
	       g_set_error(err,G_FILE_ERROR,G_FILE_ERROR_FAILED,
			   _("%s has been converted too many times. Save it, "
			     "close it and open it again."),d->titlename);
	       return TRUE;
	  }
	  g_string_append_printf(t,"p %d %" G_GINT64_FORMAT " %" 
				 G_GINT64_FORMAT "\n",i,(gint64)dp->position,
				 (gint64)dp->length);
     }
     for (i=0; i<d->marks.length; i++) {
	  c = g_strescape(d->marks.names[i],NULL);
	  g_string_append_printf(t,"m %" G_GINT64_FORMAT " %s\n",
				 (gint64)d->marks.places[i],c);
	  g_free(c);
     }
     g_string_append_len(s,t->str,t->len);
     return FALSE;
}

/* Lists the temporary files of the undo history, the clipboard and the saved 
 * documents. Any other file that we find after a crash belongs to something 
 * that wasn't finished, like a recording. */
static void describe_unused(GHashTable *ids, GString *s)
{
     GList *l,*all = datasource_get_all();
     Datasource *ds;
     gchar *c;
     for (l=all; l!=NULL; l=l->next) {
	  ds = (Datasource *)l->data;
	  if (g_object_is_floating(ds) || g_hash_table_contains(ids,ds)) 
	       continue;
	  datasource_lock(ds);
	  switch (ds->type) {
	  case DATASOURCE_REAL: c = ds->backup; break;
	  case DATASOURCE_TEMPFILE: c = ds->data.virtual.filename; break;
	  case DATASOURCE_SNDFILE_TEMPORARY: c = ds->data.sndfile.filename; break;
	  default: c = NULL; break;
	  }
	  if (c != NULL) {
	       c = g_strescape(c,NULL);
	       g_string_append_printf(s,"u %s\n",c);
	       g_free(c);
	  }
	  datasource_unlock(ds);
     }
     g_list_free_full(all,g_object_unref);
}

/* Replaces a session file. If that fails, the old one is kept. */
static gboolean replace_session_file(gchar *file, gchar *text, GError **err)
{
     g_autofree gchar *newfile = g_strdup(file);
     g_autofree gchar *sum = 
	  g_compute_checksum_for_string(G_CHECKSUM_SHA256,text,-1);
     g_autofree gchar *c = g_strconcat(SESSION_HEADER,sum,"\n",text,NULL);
     gboolean b;

     newfile[strlen(newfile)-1] = 'n';
     b = !g_file_set_contents_full(newfile,c,-1,G_FILE_SET_CONTENTS_NONE,0600,
				   err);
     if (!b && g_rename(newfile,file) != 0) {
	  g_set_error_literal(err,G_FILE_ERROR,G_FILE_ERROR_FAILED,
			      g_strerror(errno));
	  b = TRUE;
     }
     if (b) g_unlink(newfile);
     return b;
}

/* Writes the unsaved documents to our own session file */
static gboolean write_session_file(void)
{
     static gboolean warned = FALSE;
     g_autoptr(GHashTable) ids = g_hash_table_new(NULL,NULL);
     g_autoptr(GString) s = g_string_new(NULL);
     g_autoptr(GError) err = NULL;
     GList *l;
     Document *d;
     gchar *c;
     gboolean b = FALSE;

     for (l=document_objects?document_objects->list:NULL; l!=NULL && !b; 
	  l=l->next) {
	  d = DOCUMENT(l->data);
	  /* No file format keeps the marks */
	  if (document_is_unsaved(d) || d->marks.length > 0)
	       b = describe_document(d,ids,s,&err);
     }
     if (!b) {
	  describe_unused(ids,s);
	  b = replace_session_file(current_file,s->str,&err);
     }
     if (b && !warned) {
	  warned = TRUE;
	  c = g_strdup_printf(_("The information for recovery after a crash "
				"could not be saved: %s\n\nYou can go on working, "
				"but if the program crashes, the latest changes "
				"may be lost. (This message is only shown "
				"once)"),err?err->message:"");
	  popup_error(c);
	  g_free(c);
     }
     return b;
}

static GMutex update_mutex;
static GCond update_cond;

static gboolean session_update_cb(gpointer done)
{
     if (current_file != NULL && !recovering) write_session_file();
     g_mutex_lock(&update_mutex);
     *((gboolean *)done) = TRUE;
     g_cond_signal(&update_cond);
     g_mutex_unlock(&update_mutex);
     return G_SOURCE_REMOVE;
}

void session_update(void)
{
     gboolean done = FALSE;
     if (current_file == NULL) return;
     /* Runs it now if we are in the main thread. The worker thread must wait, since
      * it may replace a file that the old session file refers to. */
     g_main_context_invoke(NULL,session_update_cb,&done);
     g_mutex_lock(&update_mutex);
     while (!done) g_cond_wait(&update_cond,&update_mutex);
     g_mutex_unlock(&update_mutex);
}

/* ---- Earlier sessions ---- */

/* Moves the files in s->datafiles that are in the set to s->otherfiles */
static void set_files_aside(struct session *s, GHashTable *set)
{
     GList *l,*next;
     for (l=s->datafiles; l!=NULL; l=next) {
	  next = l->next;
	  if (!g_hash_table_contains(set,l->data)) continue;
	  s->datafiles = g_list_remove_link(s->datafiles,l);
	  s->otherfiles = g_list_concat(l,s->otherfiles);
     }
}

static void read_session_file(struct session *s)
{
     g_autofree gchar *c = NULL, *sum = NULL;
     g_autoptr(GHashTable) unused = NULL;
     g_auto(GStrv) lines = NULL;
     gsize len;
     gchar *d;
     guint i;

     s->damaged = TRUE;
     if (!g_file_get_contents(s->logfile,&c,&len,NULL)) return;
     if (len == 0) {
	  s->damaged = FALSE;
	  return;
     }
     if (!g_str_has_prefix(c,SESSION_HEADER)) return;
     d = strchr(c,'\n');
     if (d == NULL) return;
     *(d++) = 0;
     sum = g_compute_checksum_for_string(G_CHECKSUM_SHA256,d,c+len-d);
     if (strcmp(c+strlen(SESSION_HEADER),sum)) return;
     s->damaged = FALSE;
     s->description = g_strdup(d);

     unused = g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
     lines = g_strsplit(d,"\n",-1);
     for (i=0; lines[i]!=NULL; i++) {
	  if (lines[i][0] == 'd') s->documents++;
	  else if (g_str_has_prefix(lines[i],"u "))
	       g_hash_table_add(unused,g_strcompress(lines[i]+2));
     }
     set_files_aside(s,unused);
}

static gint session_compare_func(gconstpointer a, gconstpointer b)
{
     struct session *as = (struct session *)a, *bs = (struct session *)b;
     return (as->date > bs->date)?1:0;
}

static struct session *session_new(int pid, int id)
{
     struct session *s = g_new0(struct session,1);
     s->pid = pid;
     s->id = id;
     s->lock = -1;
     session_list = g_list_append(session_list, s);
     return s;
}

void session_init(void)
{
     int highest_id = 0;
     gchar *c,*p,*q;
     g_autofree gchar *session_dir = NULL;
     DIR *d;     
     struct dirent *de;
     int i,j,k,l,m,n;
     char r;
     struct session *s;
     struct stat st;
     GList *list,*list2,*dirs=NULL;
     /* Check for session files on the system */
     session_dir = g_strjoin(NULL,get_home_directory(),"/.mhwaveedit",NULL);
     d = opendir(session_dir);
     if (d == NULL) {
	  user_perror(_("Error opening session directory"));
	  return;
     }
     while (1) {
	  de = readdir(d);
	  if (de == NULL) break;
	  i = sscanf(de->d_name,"mhwaveedit-session-%d-%d-%c",&j,&k,&r);
	  if (i < 3) continue;
	  /* Stat the session file once to check mod. date and size */
	  p = g_strdup_printf("%s/%s",session_dir,de->d_name);

	  /* A new session file that was not finished */
	  if (r == 'n') {
	       if (kill(j,0) != 0 && errno == ESRCH) xunlink(p);
	       g_free(p);
	       continue;
	  }

	  i = stat(p,&st);
	  if (i < 0) {
	       g_autofree gchar *name = display_filename(p);
	       console_perror(name);
	       g_free(p);
	       continue;
	  } else if (!S_ISREG(st.st_mode)) {
	       g_autofree gchar *name = display_filename(p);
	       q = g_strdup_printf(_("%s: Wrong file type"),name);
	       console_message(q);
	       g_free(q);
	       g_free(p);
	       continue;
	  }

	  s = session_new(j,k);
	  if (k > highest_id) highest_id = k;
	  s->size = st.st_size;
	  s->date = st.st_mtime;
	  s->logfile = p;


	  /* Choose state */
	  if (r == 's') {
	       s->state = SESSION_SUSPENDED;
	  } else {
	       /* Is there a process with the PID running? */
	       i = kill(s->pid, 0);
	       if (i != 0 && errno == ESRCH) {
		    /* Must be a crash */
		    s->state = SESSION_CRASHED;
	       } else {
		    /* Could be running */
		    /* Could check date here to see if reasonable */
		    s->state = SESSION_UNKNOWN;
	       }
	  }
     }
     closedir(d);

     /* Search for leftover tempfiles */
     for (i=0; (c=get_temp_directory(i))!=NULL; i++)
	  dirs = g_list_append(dirs,g_strdup(c));
     /* Private directories are added to the end of the list when found. Older
      * versions put the files directly into the temporary directory. */
     for (list2=dirs; list2!=NULL; list2=list2->next) {
	  c = (gchar *)list2->data;
	  d = opendir(c);
	  if (d == NULL) {
	       g_autofree gchar *name = display_filename(c);
	       console_perror(name);
	       continue;
	  }
	  while (1) {
	       de = readdir(d);
	       if (de == NULL) break;
	       if (sscanf(de->d_name,PRIVATE_DIR_PREFIX "%d-%c",&k,&r) == 2) {
		    p = g_strdup_printf("%s/%s",c,de->d_name);
		    /* Skip other users and remove what a crash left empty */
		    if (lstat(p,&st) == 0 && S_ISDIR(st.st_mode) && 
			st.st_uid == geteuid() &&
			!(kill(k,0) != 0 && errno == ESRCH && rmdir(p) == 0))
			 dirs = g_list_append(dirs,p);
		    else
			 g_free(p);
		    continue;
	       }
	       j = sscanf(de->d_name,"mhwaveedit-temp-%d-%d-%d",&k,&l,&m);
	       if (j < 2)
		    continue;
	       /* Try to stat the file */
	       p = g_strdup_printf("%s/%s",c,de->d_name);
	       n = stat(p,&st);
	       if (n < 0) {
		    g_autofree gchar *name = display_filename(p);
		    console_perror(name);
		    g_free(p);
		    continue;
	       } else if (!S_ISREG(st.st_mode)) {
		    g_autofree gchar *name = display_filename(p);
		    q = g_strdup_printf(_("%s: Wrong file type"),name);
		    console_message(q);
		    g_free(p);
		    g_free(q);
		    continue;
	       }
	       /* Try to add to known session */
	       for (list=session_list; list!=NULL; list=list->next) {
		    s = (struct session *)list->data;
		    if ((j>2 && m==s->id && k==s->pid) || 
			(j<3 && s->pid == k && s->state==SESSION_OLD))
			 break;
	       }
	       /* Create new session */
	       if (list == NULL) {
		    s = session_new(k,(j>2)?m:++highest_id);
		    s->state = (j>2)?SESSION_LEFTOVER:SESSION_OLD;
	       }
	       /* Add file to data file list */
	       s->datafiles = g_list_append(s->datafiles, p);
	       /* Update session info */
	       s->size += st.st_size;
	       if (s->date < st.st_mtime) s->date = st.st_mtime;
	  }
	  closedir(d);
     }
     g_list_free_full(dirs,g_free);

     current_id = highest_id+1;

     /* Remove sessions with nothing to recover */
     for (list=session_list; list!=NULL; list=list2) {
	  s = (struct session *) list->data;
	  list2 = list->next;
	  if (s->state != SESSION_CRASHED && s->state != SESSION_SUSPENDED)
	       continue;
	  read_session_file(s);
	  if (s->datafiles == NULL && s->documents == 0 && !s->damaged) {
	       xunlink(s->logfile);
	       g_list_foreach(s->otherfiles,(GFunc)xunlink,NULL);
	       session_free(s);
	  }
     }

     /* Sort list by date */
     session_list = g_list_sort(session_list, session_compare_func);

     /* Debug */
     /*
     puts("Sessions:");
     for (list=session_list; list!=NULL; list=list->next) {
	  s = (struct session *)list->data;
	  printf("#%d: state=%d, size=%d\n",s->id,s->state,(int)s->size);
	  for (list2=s->datafiles; list2!=NULL; list2=list2->next) {
	       printf("    %s\n",(char *)list2->data);
	  }
	  } */

     current_file = g_strdup_printf("%s/mhwaveedit-session-%d-%d-r",session_dir,
				    (int)getpid(),current_id);
     write_session_file();
}

gint session_get_id(void)
{
     return current_id;
}

static void session_unlock(struct session *s)
{
     if (s->lock != -1) close(s->lock);
     s->lock = -1;
}

/* Keeps other instances away from an earlier session until we exit or call 
 * session_free. Returns TRUE if another one was first. */
static gboolean session_claim(struct session *s)
{
     struct stat st;
     /* The older sessions without a file can't be locked */
     if (s->logfile == NULL || s->lock != -1) return FALSE;
     s->lock = open(s->logfile,O_RDONLY|O_CLOEXEC);
     if (s->lock != -1 && flock(s->lock,LOCK_EX|LOCK_NB) == 0 &&
	 fstat(s->lock,&st) == 0 && st.st_nlink > 0) return FALSE;
     session_unlock(s);
     popup_error(_("Another instance of the program is using this session or has "
		  "removed it."));
     return TRUE;
}

static gboolean unlink_files(GList *l)
{
     gchar *dir;
     for (; l!=NULL; l=l->next) {
	  if (xunlink((gchar *)l->data)) return TRUE;
	  /* Remove the private directory with the last file */
	  dir = g_path_get_dirname(l->data);
	  if (g_str_has_prefix(namepart(dir),PRIVATE_DIR_PREFIX)) rmdir(dir);
	  g_free(dir);
     }
     return FALSE;
}

void session_free(struct session *s)
{
     session_unlock(s);
     g_list_free_full(s->datafiles,g_free);
     g_list_free_full(s->otherfiles,g_free);
     g_free(s->logfile);
     g_free(s->description);
     session_list = g_list_remove(session_list, s);
     g_free(s);
}

gboolean session_delete(struct session *s)
{
     if (session_claim(s)) return TRUE;
     if (unlink_files(s->datafiles) || unlink_files(s->otherfiles) ||
	 (s->logfile != NULL && xunlink(s->logfile))) {
	  session_unlock(s);
	  return TRUE;
     }
     session_free(s);
     return FALSE;
}

/* ---- Recovery ---- */

/* With larger frames, the buffer sizes in datasource.c could overflow */
#define MAX_MAPPED_BYTES 16384

struct recovery {
     GHashTable *files;	/* Names in s->datafiles */
     GHashTable *used;	/* Those that a source uses */
     GPtrArray *sources;	/* Each is NULL if it can't be used */
     GPtrArray *errors;	/* For each source, the reason or NULL */
};

static gchar *damaged_text(void)
{
     return g_strdup(_("the session file is damaged"));
}

/* Reads a number and the space after it. Returns TRUE if it's out of range. */
static gboolean get_number(gchar **pos, gint64 min, gint64 max, gint64 *result)
{
     gchar *end;
     errno = 0;
     *result = g_ascii_strtoll(*pos,&end,10);
     if (end == *pos || errno != 0 || (*end != ' ' && *end != 0) || 
	 *result < min || *result > max) return TRUE;
     *pos = (*end == ' ') ? end+1 : end;
     return FALSE;
}

static gboolean get_format(gchar **pos, Dataformat *f)
{
     gint64 type,rate,size,packing,channels,sign,bigendian;
     if (get_number(pos,DATAFORMAT_PCM,DATAFORMAT_FLOAT,&type) ||
	 get_number(pos,1,G_MAXUINT32,&rate) || get_number(pos,1,8,&size) ||
	 get_number(pos,0,2,&packing) || get_number(pos,1,65535,&channels) ||
	 get_number(pos,0,1,&sign) || get_number(pos,0,1,&bigendian) ||
	 (type == DATAFORMAT_PCM ? 
	  (size > 4 || (packing != 0 && size != 4)) :
	  (size != sizeof(float) && size != sizeof(double)))) return TRUE;
     f->type = type;
     f->samplerate = rate;
     f->samplesize = size;
     f->packing = packing;
     f->channels = channels;
     f->samplebytes = size*channels;
     f->sign = sign;
     f->bigendian = bigendian;
     return FALSE;
}

/* Gives a temporary file a second name that belongs to this session. The old one
 * must stay until our own session file is written. */
static gchar *adopt_file(gchar *filename)
{
     gchar *c;
     guint i;
     for (i=0; (c=get_temp_filename(i))!=NULL; i++) {
	  if (link(filename,c) == 0) return c;
	  g_free(c);
     }
     c = get_temp_filename(0);
     if (!errdlg_copyfile(filename,c)) return c;
     g_free(c);
     return NULL;
}

static gboolean file_matches(gchar *filename, gint64 size, gint64 mtime)
{
     struct stat st;
     return (stat(filename,&st) == 0 && S_ISREG(st.st_mode) && 
	     st.st_size == size && STAT_MTIME(st) == mtime);
}

/* Sets the file of ds. Returns the reason if that fails, otherwise NULL. */
static gchar *restore_file(struct recovery *r, Datasource *ds, gint64 offset, 
			   gint64 size, gint64 mtime, gchar *name)
{
     gboolean snd = (ds->type == DATASOURCE_SNDFILE || 
		     ds->type == DATASOURCE_SNDFILE_TEMPORARY);
     g_autofree gchar *shown = display_filename(name);
     gchar *file = file_matches(name,size,mtime) ? name : NULL;
     gpointer p;
     GHashTableIter iter;

     /* If the crash came while saving, the file may have been moved already (see 
      * datasource_backup_unlink) */
     g_hash_table_iter_init(&iter,r->files);
     while (file == NULL && g_hash_table_iter_next(&iter,&p,NULL))
	  if (file_matches(p,size,mtime)) file = p;
     if (file == NULL)
	  return g_strdup_printf(_("the file %s has been changed, moved or "
				   "deleted"),shown);

     if (snd ? 
	 (ds->format.type == DATAFORMAT_FLOAT ? 
	  ds->format.samplesize != sizeof(sample_t) :
	  (ds->format.samplesize == 3 || ds->format.packing == 2 ||
	   (ds->format.samplesize > 1 && !ds->format.sign))) :
	 (offset > size || ds->bytes > size-offset)) return damaged_text();

     /* Never take over a file that isn't in the session */
     if (g_hash_table_contains(r->files,file)) {
	  g_hash_table_add(r->used,g_strdup(file));
	  file = adopt_file(file);
	  if (file == NULL)
	       return g_strdup_printf(_("the file %s could not be read"),shown);
	  ds->type = snd ? DATASOURCE_SNDFILE_TEMPORARY : DATASOURCE_TEMPFILE;
     } else {
	  file = g_strdup(file);
	  ds->type = snd ? DATASOURCE_SNDFILE : DATASOURCE_VIRTUAL;
     }
     if (snd) ds->data.sndfile.filename = file;
     else {
	  ds->data.virtual.filename = file;
	  ds->data.virtual.offset = offset;
     }
     datasource_stat_file(ds);
     /* This compares the number of channels */
     if (datasource_open(ds))
	  return g_strdup_printf(_("the file %s could not be read"),shown);
     datasource_close(ds);
     return NULL;
}

/* Sets what ds refers to. Returns the reason if that fails, otherwise NULL. */
static gchar *restore_reference(struct recovery *r, Datasource *ds, gint64 ref,
				gchar *pos)
{
     Datasource *other;
     gint64 n;
     gint i,type = ds->type;

     if (ref < 0) return damaged_text();
     other = g_ptr_array_index(r->sources,ref);
     if (other == NULL) return g_strdup(g_ptr_array_index(r->errors,ref));
     if (other->tag >= MAX_DEPTH || 
	 (type == DATASOURCE_CLONE ? 
	  ds->bytes > other->length*other->format.samplebytes :
	  ds->length > other->length) ||
	 (type == DATASOURCE_CONVERT && 
	  ds->format.samplerate != other->format.samplerate) ||
	 ((type == DATASOURCE_CONVERT || type == DATASOURCE_BYTESWAP) &&
	  ds->format.channels != other->format.channels) ||
	 ((type == DATASOURCE_CHANMAP || type == DATASOURCE_BYTESWAP) &&
	  ds->format.samplesize != other->format.samplesize) ||
	 (type == DATASOURCE_CHANMAP && 
	  other->format.samplebytes > MAX_MAPPED_BYTES)) return damaged_text();
     ds->tag = other->tag+1;
     if (type == DATASOURCE_CHANMAP) {
	  ds->data.chanmap.map = g_new0(int,ds->format.channels);
	  for (i=0; i<ds->format.channels; i++) {
	       if (get_number(&pos,G_MININT,G_MAXINT,&n)) return damaged_text();
	       ds->data.chanmap.map[i] = n;
	  }
	  ds->data.chanmap.clone = g_object_ref(other);
     } else
	  ds->data.clone = g_object_ref(other);
     return NULL;
}

/* Adds the source on the line to r->sources */
static void restore_source(struct recovery *r, gchar *pos)
{
     Datasource *ds = g_object_ref_sink(g_object_new(datasource_get_type(),NULL));
     gint64 type,length,ref,offset,size,mtime;
     g_autofree gchar *name = NULL;
     gchar *error = NULL;
     
     if (get_number(&pos,DATASOURCE_VIRTUAL,DATASOURCE_CHANMAP,&type) || 
	 type == DATASOURCE_REF || get_format(&pos,&(ds->format)) ||
	 get_number(&pos,0,G_MAXINT64/ds->format.samplebytes,&length) ||
	 get_number(&pos,-1,(gint64)r->sources->len-1,&ref) ||
	 get_number(&pos,0,G_MAXINT64,&offset) ||
	 get_number(&pos,G_MININT64,G_MAXINT64,&size) ||
	 get_number(&pos,G_MININT64,G_MAXINT64,&mtime))
	  error = damaged_text();
#ifndef HAVE_LIBSNDFILE
     else if (type == DATASOURCE_SNDFILE || type == DATASOURCE_SNDFILE_TEMPORARY)
	  error = damaged_text();
#endif
     else {
	  ds->type = type;
	  ds->length = length;
	  ds->bytes = length*ds->format.samplebytes;
	  if (type >= DATASOURCE_REF)
	       error = restore_reference(r,ds,ref,pos);
	  else if (type != DATASOURCE_SILENCE) {
	       name = g_strcompress(pos);
	       error = restore_file(r,ds,offset,size,mtime,name);
	  }
     }
     if (error != NULL) g_clear_object(&ds);
     g_ptr_array_add(r->sources,ds);
     g_ptr_array_add(r->errors,error);
}

static void free_part(gpointer p)
{
     g_object_unref(((DataPart *)p)->ds);
     g_free(p);
}

/* Reads the format and the name of a document. The name is NULL if it's damaged. */
static gchar *get_document(gchar *line, Dataformat *f)
{
     g_autofree gchar *c = NULL;
     line++;
     if (get_format(&line,f)) return NULL;
     c = g_strcompress(line);
     return g_utf8_make_valid(c,-1);
}

gchar **session_get_names(struct session *s)
{
     g_auto(GStrv) lines = g_strsplit(s->description ? s->description : "","\n",
				      -1);
     GPtrArray *names = g_ptr_array_new();
     Dataformat f;
     gchar *c;
     guint i;
     for (i=0; lines[i]!=NULL; i++) {
	  if (lines[i][0] != 'd') continue;
	  c = get_document(lines[i],&f);
	  g_ptr_array_add(names,c != NULL ? c : g_strdup("?"));
     }
     g_ptr_array_add(names,NULL);
     return (gchar **)g_ptr_array_free(names,FALSE);
}

/* Returns the document that starts on the first line, or NULL. Then error is set 
 * to the reason. The name is always set. */
static Document *restore_document(struct recovery *r, gchar **lines, gchar **name,
				  gchar **error)
{
     Document *d;
     Datasource *ds;
     DataPart *dp;
     Dataformat fmt;
     GList *parts = NULL;
     gint64 i,start,length,total=0;
     gchar *pos,*c;

     *name = get_document(lines[0],&fmt);
     if (*name == NULL) goto damaged;

     for (lines++; *lines!=NULL && (*lines)[0]=='p'; lines++) {
	  pos = *lines+1;
	  if (get_number(&pos,0,(gint64)r->sources->len-1,&i)) goto damaged;
	  ds = g_ptr_array_index(r->sources,i);
	  if (ds == NULL) {
	       *error = g_strdup(g_ptr_array_index(r->errors,i));
	       goto failed;
	  }
	  if (!dataformat_equal(&fmt,&(ds->format)) ||
	      get_number(&pos,0,ds->length,&start) ||
	      get_number(&pos,0,ds->length-start,&length) ||
	      length > G_MAXINT64/fmt.samplebytes-total) goto damaged;
	  total += length;
	  dp = g_new(DataPart,1);
	  dp->ds = g_object_ref(ds);
	  dp->position = start;
	  dp->length = length;
	  parts = g_list_prepend(parts,dp);
     }

     /* Without a file name it counts as changed, and can't be saved over the 
      * original by accident */
     d = document_new_with_chunk(chunk_new_from_parts(&fmt,g_list_reverse(parts)),
				 NULL,NULL);
     g_free(d->titlename);
     c = g_strdup_printf(_("%s (recovered)"),"");
     d->titlename = g_str_has_suffix(*name,c) ? g_strdup(*name) :
	  g_strdup_printf(_("%s (recovered)"),*name);
     g_free(c);

     for (; *lines!=NULL && (*lines)[0]=='m'; lines++) {
	  pos = *lines+1;
	  if (get_number(&pos,0,total,&start)) continue;
	  c = g_strcompress(pos);
	  if (g_utf8_validate(c,-1,NULL)) document_set_mark(d,c,start);
	  g_free(c);
     }
     return d;

damaged:
     *error = damaged_text();
failed:
     if (*name == NULL) *name = g_strdup("?");
     g_list_free_full(parts,free_part);
     return NULL;
}

static void source_free(gpointer p)
{
     if (p != NULL) g_object_unref(p);
}

/* Returns the reasons if some documents can't be opened, otherwise NULL. Removes 
 * the others from s->description. */
static gchar *restore_documents(struct session *s, GList **docs)
{
     struct recovery r;
     g_auto(GStrv) lines = g_strsplit(s->description,"\n",-1);
     GString *failed = g_string_new(NULL), *left = g_string_new(NULL);
     GList *l;
     Document *d = NULL;
     gchar *name,*error;
     guint i;

     r.files = g_hash_table_new(g_str_hash,g_str_equal);
     r.used = g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
     r.sources = g_ptr_array_new_with_free_func(source_free);
     r.errors = g_ptr_array_new_with_free_func(g_free);
     for (l=s->datafiles; l!=NULL; l=l->next) g_hash_table_add(r.files,l->data);

     for (i=0; lines[i]!=NULL; i++) {
	  /* The parts and marks go with the document before them */
	  if (lines[i][0] != 'p' && lines[i][0] != 'm') d = NULL;
	  if (lines[i][0] == 's') restore_source(&r,lines[i]+1);
	  else if (lines[i][0] == 'd') {
	       d = restore_document(&r,lines+i,&name,&error);
	       if (d != NULL) *docs = g_list_append(*docs,d);
	       else {
		    g_string_append_printf(failed,"\n%s: %s",name,error);
		    g_free(error);
	       }
	       g_free(name);
	  }
	  if (d == NULL && lines[i][0] != 0)
	       g_string_append_printf(left,"%s\n",lines[i]);
     }

     g_free(s->description);
     s->description = g_string_free(left,FALSE);
     set_files_aside(s,r.used);
     g_hash_table_destroy(r.files);
     g_hash_table_destroy(r.used);
     g_ptr_array_unref(r.sources);
     g_ptr_array_unref(r.errors);
     return g_string_free(failed,failed->len == 0);
}

gboolean session_recover(struct session *s, GList **docs)
{
     g_autofree gchar *failed = NULL, *c = NULL;
     struct utimbuf date = { s->date, s->date };
     
     *docs = NULL;
     if (session_claim(s)) return TRUE;
     if (s->description != NULL) {
	  recovering = TRUE;
	  failed = restore_documents(s,docs);
	  recovering = FALSE;
     }
     /* From here on, a crash leaves the documents in our own session. The earlier
      * one keeps those that failed, with its files and the date of the crash. */
     if (s->logfile != NULL && (failed == NULL || *docs != NULL) && 
	 !write_session_file()) {
	  if (failed == NULL) {
	       xunlink(s->logfile);
	       unlink_files(s->otherfiles);
	  } else if (!replace_session_file(s->logfile,s->description,NULL))
	       g_utime(s->logfile,&date);
     }
     if (s->damaged)
	  popup_error(_("The session file is damaged. Only the temporary files of "
		       "the session can be opened, so documents may be missing "
		       "or incomplete."));
     if (failed != NULL) {
	  c = g_strdup_printf(_("Some documents could not be recovered:\n%s\n\n"
				"They are kept, so that you can try again the "
				"next time that the program starts, for example "
				"after putting back a file."),failed);
	  popup_error(c);
     }
     return FALSE;
}

gboolean session_unsaved(void)
{
     GList *l;
     for (l=document_objects->list; l!=NULL; l=l->next)
	  if (document_is_unsaved(DOCUMENT(l->data))) return TRUE;
     return FALSE;
}

void session_suspend(void)
{
     g_autofree gchar *name = g_strdup(current_file);
     if (!session_unsaved()) return;
     datasource_keep_files = TRUE;
     if (current_file == NULL) return;
     /* It should be up to date, unless the disk was full */
     write_session_file();
     /* The next start may come after a reboot, when another process can have our 
      * number. With this name, the session is shown anyway. */
     name[strlen(name)-1] = 's';
     g_rename(current_file,name);
     g_clear_pointer(&current_file,g_free);
}

void session_quit(void)
{
     if (current_file != NULL) xunlink(current_file);
     g_clear_pointer(&current_file,g_free);
     remove_private_directories();
}
