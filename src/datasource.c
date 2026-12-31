/*
 * Copyright (C) 2002 2003 2004 2005 2006 2009 2010 2012, Magnus Hjorth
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

#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include "efile.h"
#include "ringbuf.h"
#include "coreui.h"
#include "util.h"
#include "inifile.h"

#include "datasource.h"
#include "tempfile.h"
#include "session.h"
#include "worker.h"
#include "gettext.h"

G_DEFINE_TYPE(Datasource,datasource,G_TYPE_INITIALLY_UNOWNED)

G_LOCK_DEFINE_STATIC(datasource_list);
static GList *datasource_list = NULL;


guint datasource_count(void)
{
     guint i;
     G_LOCK(datasource_list);
     i = g_list_length(datasource_list);
     G_UNLOCK(datasource_list);
     return i;
}

GList *datasource_get_all(void)
{
     GList *l;
     G_LOCK(datasource_list);
     l = g_list_copy_deep(datasource_list,(GCopyFunc)g_object_ref,NULL);
     G_UNLOCK(datasource_list);
     return l;
}

/* Lock order: a source, the source it refers to, datasource_list */
void datasource_lock(Datasource *ds)
{
     efile_hold_errors();
     if (!g_rec_mutex_trylock(&ds->lock)) {
	  g_atomic_int_inc(&ds->waiting);
	  g_rec_mutex_lock(&ds->lock);
	  g_atomic_int_add(&ds->waiting,-1);
     }
     ds->depth++;
}

void datasource_unlock(Datasource *ds)
{
     gboolean released = (--ds->depth == 0);
     g_rec_mutex_unlock(&ds->lock);
     /* A mutex isn't fair. If the disk or the decoder is slow, an operation would 
      * take it again before playback wakes up. */
     if (released && worker_is_current())
	  while (g_atomic_int_get(&ds->waiting) > 0) g_usleep(50);
     efile_release_errors();
}

gint datasource_kind(Datasource *ds)
{
     gint i;
     datasource_lock(ds);
     i = ds->type;
     datasource_unlock(ds);
     return i;
}

static void datasource_init(Datasource *obj)
{
     /* printf("datasource_init(%p)\n",obj); */
     g_rec_mutex_init(&obj->lock);
     G_LOCK(datasource_list);
     datasource_list = g_list_append(datasource_list, obj);
     G_UNLOCK(datasource_list);
     obj->type = DATASOURCE_SILENCE;
     obj->format.type = DATAFORMAT_PCM;
     obj->format.samplerate=44100;
     obj->format.samplesize=2;
     obj->format.packing=0;
     obj->format.channels=2;
     obj->format.sign=1;
     obj->format.bigendian = IS_BIGENDIAN;
     obj->format.samplebytes=4;
     obj->length = 0;
     obj->bytes = 0;
     obj->opencount = 0;
     obj->read_temparea.ptr = NULL;
     obj->read_temparea.size = 0;
     obj->readfp_temparea.ptr = NULL;
     obj->readfp_temparea.size = 0;
     obj->tag = 0;
     obj->backup = NULL;
     obj->file_size = -1;
     obj->file_mtime = 0;
}

gboolean datasource_keep_files = FALSE;

static void remove_file(gchar *filename)
{
     if (!datasource_keep_files) xunlink(filename);
}

static void datasource_clear(Datasource *ds)
{
     g_assert(ds->opencount == 0);
     g_assert(ds->read_temparea.ptr == NULL && ds->readfp_temparea.ptr == NULL);

     switch (ds->type) {

     case DATASOURCE_TEMPFILE:
	  if (ds->data.virtual.filename)
	       remove_file(ds->data.virtual.filename);	  
	  /* Fall through */

     case DATASOURCE_VIRTUAL:
	  if (ds->data.virtual.filename) {
	       g_free(ds->data.virtual.filename);
	       ds->data.virtual.filename = NULL;
	  }
	  break;
	  
     case DATASOURCE_REAL:
	  if (ds->data.real) {
	       g_free(ds->data.real);
	       ds->data.real = NULL;
	  }
	  if (ds->backup) {
	       remove_file(ds->backup);
	       g_free(ds->backup);
	       ds->backup = NULL;
	  }
	  break;

     case DATASOURCE_SNDFILE_TEMPORARY:
	  if (ds->data.sndfile.filename)
	       remove_file(ds->data.sndfile.filename);
	  /* Fall through */

     case DATASOURCE_SNDFILE:
	  if (ds->data.sndfile.filename) {
	       g_free(ds->data.sndfile.filename);
	       ds->data.sndfile.filename = NULL;
	  }
	  break;
	  
     case DATASOURCE_REF:
     case DATASOURCE_CLONE:
     case DATASOURCE_BYTESWAP:
     case DATASOURCE_CONVERT:
	  if (ds->data.clone) 
	       g_object_unref(ds->data.clone);
	  ds->data.clone = NULL;
	  break;

     case DATASOURCE_CHANMAP:
	  if (ds->data.chanmap.clone)
	       g_object_unref(ds->data.chanmap.clone);
	  if (ds->data.chanmap.map)
	       g_free(ds->data.chanmap.map);
	  ds->data.chanmap.clone = NULL;
	  ds->data.chanmap.map = NULL;

     }
     
     ds->type = DATASOURCE_SILENCE;
}

static void datasource_dispose(GObject *obj)
{     
     Datasource *ds = DATASOURCE(obj);
     /* printf("datasource_dispose(%p)\n",obj); */
     /* After this, datasource_backup_unlink can't find it */
     G_LOCK(datasource_list);
     datasource_list = g_list_remove(datasource_list, obj);
     G_UNLOCK(datasource_list);
     datasource_lock(ds);
     datasource_clear(ds);
     datasource_unlock(ds);
     G_OBJECT_CLASS(datasource_parent_class)->dispose(obj);
}

static void datasource_finalize(GObject *obj)
{
     g_rec_mutex_clear(&DATASOURCE(obj)->lock);
     G_OBJECT_CLASS(datasource_parent_class)->finalize(obj);
}

static void datasource_class_init(DatasourceClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = datasource_dispose;
     G_OBJECT_CLASS(klass)->finalize = datasource_finalize;
}

static char *datasource_get_temparea(struct temparea *ta, int size)
{
     if (size > ta->size) {
	  g_free(ta->ptr);
	  ta->ptr = g_malloc(size);
	  ta->size = size;
     }
     return ta->ptr;
}

/* Creates a copy of the original datasource
 * If it refers to a file, create a DATASOURCE_REF instead.  
 */

static Datasource *datasource_copy(Datasource *orig)
{
     Datasource *ds;

     ds = g_object_new(datasource_get_type(),NULL);
     datasource_lock(orig);
     ds->type = orig->type;
     memcpy(&(ds->format),&(orig->format),sizeof(Dataformat));
     ds->length = orig->length;
     ds->bytes = orig->bytes;

     switch (orig->type) {
     case DATASOURCE_VIRTUAL:
     case DATASOURCE_TEMPFILE:
     case DATASOURCE_SNDFILE:
     case DATASOURCE_SNDFILE_TEMPORARY:
	  ds->type = DATASOURCE_REF;	  
	  ds->data.clone = orig;
	  g_object_ref_sink(orig);
	  break;
     case DATASOURCE_REAL:
	  ds->data.real = g_malloc(orig->bytes);
	  memcpy(ds->data.real, orig->data.real, orig->bytes);
	  break;
     case DATASOURCE_CLONE:
     case DATASOURCE_BYTESWAP:
     case DATASOURCE_REF:
     case DATASOURCE_CONVERT:
	  ds->data.clone = orig->data.clone;
	  g_object_ref_sink(ds->data.clone);
	  break;
     case DATASOURCE_CHANMAP:
	  ds->data.chanmap.clone = orig->data.chanmap.clone;
	  g_object_ref_sink(ds->data.chanmap.clone);
	  ds->data.chanmap.map = g_malloc(ds->format.channels * sizeof(int));
	  memcpy(ds->data.chanmap.map, orig->data.chanmap.map, 
		 ds->format.channels*sizeof(int));
	  break;
     }
     datasource_unlock(orig);
     return ds;
}

Datasource *datasource_clone_df(Datasource *source, Dataformat *format)
{
     Datasource *df;
     gint type = datasource_kind(source);

     if (type == DATASOURCE_REAL || type == DATASOURCE_SILENCE ||
	 type == DATASOURCE_CLONE) {
	  df = datasource_copy(source);
	  g_assert(df->type == type);
	  memcpy(&(df->format),format,sizeof(Dataformat));
	  df->length = df->bytes / format->samplebytes;
	  return df;
     }
 
     df = g_object_new(datasource_get_type(),NULL);
     df->type = DATASOURCE_CLONE;
     memcpy(&(df->format),format,sizeof(Dataformat));
     df->bytes = source->bytes;
     df->length = source->bytes / format->samplebytes;
     df->data.clone = source;
     g_object_ref(source);
     return df;
}

Datasource *datasource_byteswap(Datasource *source)
{
     Datasource *ds;
     if (source == NULL) return NULL;
     ds = g_object_new(datasource_get_type(),NULL);
     ds->type = DATASOURCE_BYTESWAP;
     memcpy(&(ds->format),&(source->format),sizeof(Dataformat));
     ds->format.bigendian = !source->format.bigendian;
     ds->length = source->length;
     ds->bytes = source->bytes;
     ds->data.clone = source;
     g_object_ref_sink(source);
     return ds;
}

Datasource *datasource_channel_map(Datasource *source, int n_channels,
				   int *map)
{
     Datasource *ds;

     if (source == NULL) return NULL;

     ds = g_object_new(datasource_get_type(),NULL);
     ds->type = DATASOURCE_CHANMAP;
     memcpy(&(ds->format),&(source->format),sizeof(Dataformat));
     ds->format.channels = n_channels;
     ds->format.samplebytes = ds->format.samplesize * n_channels;
     ds->length = source->length;
     ds->bytes = ds->length * ds->format.samplebytes;
     ds->data.chanmap.clone = source;
     g_object_ref_sink(source);
     ds->data.chanmap.map = g_malloc(n_channels * sizeof(int));
     memcpy(ds->data.chanmap.map, map, n_channels*sizeof(int));

     return ds;
}

Datasource *datasource_new_silent(Dataformat *format, off_t samples)
{
     Datasource *ds;
     ds = g_object_new(datasource_get_type(),NULL);
     memcpy(&(ds->format), format, sizeof(Dataformat));
     ds->type = DATASOURCE_SILENCE;
     ds->length = samples;
     ds->bytes = samples * ds->format.samplebytes;
     return ds;
}

Datasource *datasource_new_from_data(void *data, Dataformat *format, 
				     guint32 size)
{
     Datasource *ds;
     ds = (Datasource *)g_object_new(datasource_get_type(),NULL);
     ds->type = DATASOURCE_REAL;
     memcpy(&(ds->format),format,sizeof(Dataformat));
     ds->length = size / format->samplebytes;
     ds->bytes = size;
     ds->data.real = data;
     return ds;
}

#define DUMP_BUFSIZE 65536

gboolean datasource_dump(Datasource *ds, off_t position, 
			 off_t length, EFILE *file, int dither_mode, 
			 StatusBar *bar, off_t *clipcount)
{
     gchar *buf;
     off_t i;
     guint u;
     if (datasource_open(ds)) return TRUE;
     buf = g_malloc(DUMP_BUFSIZE);
     while (length > 0) {
	  i = MIN(length*ds->format.samplebytes,DUMP_BUFSIZE);
	  u = datasource_read_array(ds,position,i,buf,dither_mode,clipcount);
	  if (u==0 || e_fwrite(buf,u,file) || status_bar_progress(bar,u)) { 
	       datasource_close(ds); 
	       g_free(buf);
	       return TRUE; 
	  }
	  length -= u/ds->format.samplebytes;
	  position += u/ds->format.samplebytes;
     }
     datasource_close(ds);
     g_free(buf);
     return FALSE;
}

gboolean datasource_realize(Datasource *ds, int dither_mode)
{
     gchar *c;
     /* bytes may include a part of a sample at the end, which can't be read */
     guint32 sz=ds->length*ds->format.samplebytes;

     if (datasource_open(ds)) return TRUE;

     c = g_malloc(sz);
     if (datasource_read_array(ds,0,sz,c, dither_mode,NULL) != sz) {
	  g_free(c);
	  datasource_close(ds);
	  return TRUE;
     }
     datasource_close(ds);
     
     datasource_lock(ds);
     datasource_clear(ds);
     ds->type = DATASOURCE_REAL;
     ds->data.real = c;     
     ds->bytes = sz;
     datasource_unlock(ds);

     return FALSE;
}

static gboolean datasource_open_sndfile(Datasource *ds)
{
#if defined(HAVE_LIBSNDFILE)
     SF_INFO i;
     SNDFILE *s;
     char *d;
     int fd;
     fd = xopen(ds->data.sndfile.filename,O_RDONLY,0);
     if (fd == -1) return TRUE;
     i.format = 0;
     s = sf_open_fd(fd,SFM_READ,&i,TRUE);
     /* The buffers have the size for our number of channels */
     if (s != NULL && i.channels != ds->format.channels) {
	  sf_close(s);
	  s = NULL;
	  fd = -1;
     }
     if (s == NULL) {	  
	  g_autofree gchar *name = display_filename(ds->data.sndfile.filename);
	  d = g_strdup_printf(_("Couldn't open %s"),name);
	  efile_error(d);
	  g_free(d);
	  if (fd != -1) close(fd);
	  return TRUE;
     }

     ds->data.sndfile.handle = s;
     ds->data.sndfile.pos = 0;

     return FALSE;
#else
     g_assert_not_reached();
     return TRUE;
#endif     
}

static void datasource_close_sndfile(Datasource *ds)
{
#if defined(HAVE_LIBSNDFILE)
     sf_close(ds->data.sndfile.handle);
#else
     g_assert_not_reached();
#endif
}

static gboolean datasource_open_main(Datasource *ds)
{
     if (ds->opencount == 0) 
	  switch (ds->type) {
	  case DATASOURCE_VIRTUAL:
	  case DATASOURCE_TEMPFILE:
	       ds->data.virtual.handle = e_fopen(ds->data.virtual.filename,
						 EFILE_READ);
	       if (ds->data.virtual.handle == NULL) return TRUE;
	       ds->data.virtual.pos = 0;
	       break;
	  case DATASOURCE_SNDFILE:
	  case DATASOURCE_SNDFILE_TEMPORARY:
	       if (datasource_open_sndfile(ds)) return TRUE;
	       break;
	  case DATASOURCE_REF:
	  case DATASOURCE_CLONE:
	  case DATASOURCE_BYTESWAP:	       
	  case DATASOURCE_CONVERT:
	       if (datasource_open(ds->data.clone)) return TRUE;
	       break;
	  case DATASOURCE_CHANMAP:
	       if (datasource_open(ds->data.chanmap.clone)) return TRUE;
	       break;
	  }     
     ds->opencount ++;
     return FALSE;
}

gboolean datasource_open(Datasource *ds)
{
     gboolean b;
     datasource_lock(ds);
     b = datasource_open_main(ds);
     datasource_unlock(ds);
     return b;
}

static void clear_temparea(struct temparea *ta)
{
     if (ta->ptr != NULL) {
	  g_free(ta->ptr);
	  ta->ptr = NULL;
	  ta->size = 0;	  
     }
}

static void datasource_close_main(Datasource *ds)
{
     g_assert(ds->opencount != 0);
     ds->opencount --;
     if (ds->opencount > 0) return;

     clear_temparea(&ds->read_temparea);
     clear_temparea(&ds->readfp_temparea);

     switch (ds->type) {
     case DATASOURCE_VIRTUAL:
     case DATASOURCE_TEMPFILE:
	  e_fclose(ds->data.virtual.handle);
	  break;
     case DATASOURCE_SNDFILE:
     case DATASOURCE_SNDFILE_TEMPORARY:
	  datasource_close_sndfile(ds);
	  break;
     case DATASOURCE_REF:
     case DATASOURCE_CLONE:
     case DATASOURCE_BYTESWAP:
     case DATASOURCE_CONVERT:
	  datasource_close(ds->data.clone);
	  break;
     case DATASOURCE_CHANMAP:
	  datasource_close(ds->data.chanmap.clone);
	  break;
     }     
}

void datasource_close(Datasource *ds)
{
     datasource_lock(ds);
     datasource_close_main(ds);
     datasource_unlock(ds);
}

static guint datasource_clone_read_array(Datasource *source, off_t sampleno,
					 guint size, gpointer buffer, 
					 int dither_mode, off_t *clipcount)
{
     /* This is not optimized but it's only used in rare cases so the important
      * thing is that it works.*/
     off_t orig_offset;
     off_t orig_sampleno;
     off_t orig_size;
     off_t orig_adjust;
     guint x;
     gchar *p;
     /* Offset to be sent to the original chunk */
     orig_offset = sampleno * source->format.samplebytes;
     /* orig_offset converted to sample number */
     orig_sampleno = orig_offset / source->data.clone->format.samplebytes;
     /* How bany bytes too early will we read? */
     orig_adjust = orig_offset % source->data.clone->format.samplebytes;
     /* How much data should we read (should be able to fill buffer) */
     orig_size = size + orig_adjust + source->data.clone->format.samplebytes - 1;
     p = datasource_get_temparea(&(source->read_temparea),orig_size);
     x = datasource_read_array(source->data.clone, orig_sampleno, orig_size, p,
			       dither_mode,clipcount);
     if (x != 0) {
	  g_assert(x-orig_adjust >= size);
	  memcpy(buffer, p+orig_adjust, size);
	  x = size;
     }
     return x;			       
}

#if defined(HAVE_LIBSNDFILE)
static void sndfile_read_error(Datasource *source)
{
     gchar c[256],*d;
     if (sf_error(source->data.sndfile.handle))
	  sf_error_str(source->data.sndfile.handle,c,sizeof(c));
     else strcpy(c,_("Unexpected end of file"));
     g_autofree gchar *name = display_filename(source->data.sndfile.filename);
     d = g_strdup_printf(_("Error reading %s: %s"),name,c);
     efile_error(d);
     g_free(d);
}
#endif

static guint datasource_sndfile_read_array(Datasource *source,
					   off_t sampleno, guint size,
					   gpointer buffer)
{
#if defined(HAVE_LIBSNDFILE)
     gchar c[256],*d;
     sf_count_t samples,x,i;
     short *s;
     if (source->data.sndfile.pos != sampleno) {
	  if (sf_seek(source->data.sndfile.handle,sampleno,SEEK_SET) == -1) {
	       sf_error_str(source->data.sndfile.handle,c,sizeof(c));
	       g_autofree gchar *name = 
		    display_filename(source->data.sndfile.filename);
	       d = g_strdup_printf(_("Error seeking in %s: %s"),name,c);
	       efile_error(d);
	       g_free(d);
	       return 0;
	  }
	  source->data.sndfile.pos = sampleno;
     }
     samples = size / source->format.samplebytes;
     if (source->format.type == DATAFORMAT_FLOAT) {
	  x = sf_readf_sample_t(source->data.sndfile.handle,buffer,samples);
     } else if (source->format.samplesize==1) {
	  /* Read as short. sf_read_raw() returns compressed data for formats
	   * like FLAC. */
	  s = (short *)datasource_get_temparea(&(source->read_temparea),
					       size*sizeof(short));
	  x = sf_readf_short(source->data.sndfile.handle,s,samples);
	  for (i=0; i<x*source->format.channels; i++)
	       ((guint8 *)buffer)[i] = (s[i] >> 8) + 
		    (source->format.sign ? 0 : 128);
     } else if (source->format.samplesize==2 && source->format.sign) {
	  /* Read as short */
	  x = sf_readf_short(source->data.sndfile.handle,buffer,samples);
     } else if (source->format.samplesize==4 && source->format.sign &&
		source->format.packing < 2) {
	  /* Read as int */
	  /* TODO: Handle archs with sizeof(int)>4 */
	  x = sf_readf_int(source->data.sndfile.handle,buffer,samples);
     } else {
	  g_assert_not_reached();
	  return 0;
     } 
     if (x<0) x = 0;
     source->data.sndfile.pos += x;
     if (x<samples) {
	  if (!source->data.sndfile.estimated || source->data.sndfile.pos == 0
	      || sf_error(source->data.sndfile.handle))
	       sndfile_read_error(source);
	  if (!source->data.sndfile.loading) return 0;
	  source->length = source->data.sndfile.pos;
	  source->bytes = source->length * source->format.samplebytes;
     }
     return x * source->format.samplebytes;
#else
     g_assert_not_reached();
     return 0;
#endif
}

static void remap_main(void *source_buf, int item_size, int source_channels,
		       void *dest_buf, int dest_channels, int *map, int items)
{
     int i,j;
     char *sp,*dp;
     int dstep,sstep;
     /* Simplest possible implementation - room for optimization */
     dstep = item_size*dest_channels;
     sstep = item_size*source_channels;
     for (i=0; i<dest_channels; i++) {
	  dp = ((char *)dest_buf) + i*item_size;
	  if (map[i] < 0 || map[i] >= source_channels) {
	       for (j=0; j<items; j++,dp+=dstep)
		    memset(dp,0,item_size); 	       
	  } else {
	       sp = ((char *)source_buf) + map[i]*item_size;
	       for (j=0; j<items; j++,sp+=sstep,dp+=dstep)
		    memcpy(dp,sp,item_size);
	  }
     }
}

static guint datasource_read_array_main(Datasource *source, 
					off_t sampleno, guint size, 
					gpointer buffer, int dither_mode,
					off_t *clipcount)
{
     off_t x;
     guint u,s;
     sample_t *c;
     switch (source->type) {
     case DATASOURCE_REAL:
	  memcpy(buffer,source->data.real+sampleno*source->format.samplebytes,
		 size);
	  return size;
     case DATASOURCE_VIRTUAL: 
     case DATASOURCE_TEMPFILE:
	  /* Calculate offset in file */
	  x = source->data.virtual.offset + 
	       sampleno*source->format.samplebytes;
	  if (x != source->data.virtual.pos && 
	      e_fseek(source->data.virtual.handle, x, SEEK_SET))
	       return 0;
	  /* After an error the position is unknown, so seek the next time */
	  source->data.virtual.pos = -1;
	  if (e_fread(buffer,size,source->data.virtual.handle)) return 0;
	  source->data.virtual.pos = x + size;
	  return size;
     case DATASOURCE_SILENCE:
	  memset(buffer,0,size);
	  return size;
     case DATASOURCE_SNDFILE:
     case DATASOURCE_SNDFILE_TEMPORARY:
	  return datasource_sndfile_read_array(source,sampleno,size,buffer);
     case DATASOURCE_REF:
	  return datasource_read_array(source->data.clone,sampleno,size,
				       buffer,dither_mode,clipcount);
     case DATASOURCE_CLONE:
	  return datasource_clone_read_array(source,sampleno,size,buffer,
					     dither_mode,clipcount);
     case DATASOURCE_BYTESWAP:
	  u = datasource_read_array(source->data.clone,sampleno,size,
				    buffer,dither_mode,clipcount);
	  if (u>0) byteswap(buffer,source->format.samplesize,u);
	  return u;
     case DATASOURCE_CONVERT:
	  u = size / source->format.samplebytes;
	  if (dataformat_samples_equal(&(source->format),&dataformat_sample_t))
	       return datasource_read_array_fp(source->data.clone,sampleno,u,
					       buffer,dither_mode,clipcount) *
		    source->format.samplebytes ;
	  c = (sample_t *)datasource_get_temparea(&(source->read_temparea), 
						  u*sizeof(sample_t)*
						  source->format.channels);
	  u = datasource_read_array_fp(source->data.clone, sampleno, u, 
				       (gpointer)c,dither_mode,clipcount);
	  if (u > 0) {
	       apply_convert_factor(&(source->data.clone->format), &(source->format),
				    (sample_t *)c, u*source->format.channels);
	       convert_array(c,&dataformat_sample_t,buffer,&(source->format),
			     u*source->format.channels,dither_mode,clipcount);
	  }
	  return u * source->format.samplebytes;
     case DATASOURCE_CHANMAP:	  
	  u = (size / source->format.samplebytes) * 
	       source->data.chanmap.clone->format.samplebytes;
	  c = (sample_t *)datasource_get_temparea(&(source->read_temparea),u);
	  g_assert(c != buffer);
	  u = datasource_read_array(source->data.chanmap.clone, sampleno,
				    u, c, dither_mode,clipcount);
	  s = u / source->data.chanmap.clone->format.samplebytes;
	  if (s > 0)
	       remap_main(c, source->data.chanmap.clone->format.samplesize,
			  source->data.chanmap.clone->format.channels,
			  buffer, source->format.channels, 
			  source->data.chanmap.map, s);
	  return s*source->format.samplebytes;
     default:
	  g_assert_not_reached();
	  return 0;
     }
}

guint datasource_read_array(Datasource *source, off_t sampleno, guint size,
			    gpointer buffer, int dither_mode, 
			    off_t *clipcount)
{
     off_t o;
     datasource_lock(source);
     g_assert(source->opencount > 0);
     /* Check sampleno */
     g_assert(sampleno <= source->length);     
     /* Check size */
     /* Round down to even samples */     
     size = size - size % source->format.samplebytes; 
     o = (source->length - sampleno) * (off_t)(source->format.samplebytes);
     if (size > o) size = (guint)o; /* Round down to available data */
     /* Do it */
     if (size > 0)
	  size = datasource_read_array_main(source,sampleno,size,buffer,
					    dither_mode,clipcount);
     datasource_unlock(source);
     return size;
}

gboolean datasource_read(Datasource *source, off_t sampleno, gpointer buffer, 
			 int dither_mode)
{
     return (datasource_read_array(source,sampleno,source->format.samplebytes,
				   buffer,dither_mode,NULL) 
	     != source->format.samplebytes);
}


static guint datasource_read_array_fp_main(Datasource *source, off_t sampleno,
					   guint samples, sample_t *buffer, 
					   int dither_mode, off_t *clipcount)
{
     gchar *p;
     guint x,s;
     
     g_assert(source->opencount > 0);

     g_assert(sampleno <= source->length);
     if (samples > source->length-sampleno) 
	  samples = (guint)(source->length-sampleno);
     if (samples == 0) return 0;


     switch (source->type) {
     case DATASOURCE_SILENCE:
	  memset(buffer,0,samples*source->format.channels*sizeof(sample_t));
	  return samples;
     case DATASOURCE_REF:
     case DATASOURCE_CONVERT:
	  g_assert(source->type == DATASOURCE_CONVERT ||
		   dataformat_equal(&(source->format), &(source->data.clone->format)));
	  x = datasource_read_array_fp(source->data.clone,sampleno,
				       samples,buffer,dither_mode,
				       clipcount);
	  apply_convert_factor(&(source->data.clone->format), &(source->format),
			       buffer, x*source->format.channels);
	  return x;
     default:
	  if (dataformat_samples_equal(&(source->format),&dataformat_sample_t))
	       return datasource_read_array(source,sampleno,
					    samples*source->format.samplebytes,
					    buffer, dither_mode, clipcount) 
		    / source->format.samplebytes;
	       
	  s = samples * source->format.samplebytes;
	  p = datasource_get_temparea(&(source->readfp_temparea),s);
	  x = datasource_read_array(source,sampleno,s,p,dither_mode,clipcount);
	  g_assert(x==s || x==0);
	  if (x==s) {
	       convert_array(p,&(source->format),buffer,&dataformat_sample_t,
			     samples*source->format.channels,dither_mode,clipcount);
	       return samples;
	  }
	  return 0;
     }
}

guint datasource_read_array_fp(Datasource *source, off_t sampleno,
			       guint samples, sample_t *buffer, 
			       int dither_mode, off_t *clipcount)
{
     datasource_lock(source);
     samples = datasource_read_array_fp_main(source,sampleno,samples,buffer,
					     dither_mode,clipcount);
     datasource_unlock(source);
     return samples;
}

gboolean datasource_read_fp(Datasource *ds, off_t sampleno, sample_t *buffer,
			    int dither_mode)
{
     return (datasource_read_array_fp(ds,sampleno,1,buffer,dither_mode,NULL)!=1);
}

void datasource_stat_file(Datasource *ds)
{
     struct stat st;
     gchar *name = NULL;
     datasource_lock(ds);
     switch (ds->type) {
     case DATASOURCE_REAL:
	  name = ds->backup;
	  break;
     case DATASOURCE_VIRTUAL:
     case DATASOURCE_TEMPFILE:
	  name = ds->data.virtual.filename;
	  break;
     case DATASOURCE_SNDFILE:
     case DATASOURCE_SNDFILE_TEMPORARY:
	  name = ds->data.sndfile.filename;
	  break;
     }
     if (name != NULL && stat(name,&st) == 0) {
	  ds->file_size = st.st_size;
	  ds->file_mtime = STAT_MTIME(st);
     }
     datasource_unlock(ds);
}

static gboolean datasource_uses_file(Datasource *ds, gchar *filename)
{
     gboolean b;
     datasource_lock(ds);
     b = ((ds->type==DATASOURCE_VIRTUAL && 
	   is_same_file(ds->data.virtual.filename,filename)) ||
	  ((ds->type==DATASOURCE_SNDFILE &&
	    is_same_file(ds->data.sndfile.filename,filename))));
     datasource_unlock(ds);
     return b;
}

/* Lets the source use tempname, a copy of its file, and takes over the string */
static void datasource_set_tempfile(Datasource *ds, gchar *tempname)
{
     switch (ds->type) {
     case DATASOURCE_VIRTUAL:
	  g_free(ds->data.virtual.filename);
	  ds->data.virtual.filename = tempname;
	  ds->type = DATASOURCE_TEMPFILE;
	  break;
     case DATASOURCE_SNDFILE:
	  g_free(ds->data.sndfile.filename);
	  ds->data.sndfile.filename = tempname;
	  ds->type = DATASOURCE_SNDFILE_TEMPORARY;
	  break;
     default: 
	  /* Released by another thread in the meantime */
	  xunlink(tempname);
	  g_free(tempname);
	  break;
     }	  
     datasource_stat_file(ds);
}

gboolean datasource_backup_unlink(gchar *filename)
{
     GList *l,*all,*q=NULL;
     Datasource *ds;
     gchar *t;
     guint dirnum;
     gint i;
     gboolean b=FALSE;

     /* Find out which Datasources actually use the file. A floating one may not
      * be filled in yet by the thread that creates it. */
     all = datasource_get_all();
     for (l=all; l!=NULL; l=l->next) {
	  ds = (Datasource *)l->data;
	  if (!g_object_is_floating(ds) && datasource_uses_file(ds,filename))
	       q = g_list_append(q,ds);
     }
     
     /* Now iterate through those files. */
     for (l=q; l!=NULL && !b; l=l->next) {
	  ds = (Datasource *)l->data;

	  /* For the last affected datasource, the file is moved to a
	   * temporary directory and the filename in the datasource is updated.
	   * For the other sources, the file is copied. The move comes last so
	   * that the file is still in its place if a copy fails.
	   *
	   * This is not optimal, but the case with more than one reference to
	   * a file can only happen when the user has opened the same file
	   * multiple times.
	   */
	  i = 2;
	  if (l->next == NULL) {
	       /* This loop first tries to move the file to each temporary 
		* directory. If all directories fail, we copy the file. The lock
		* keeps other threads from opening the file under its old name in
		* the meantime. */
	       for (dirnum=0; i==2 && (t=get_temp_filename(dirnum))!=NULL; 
		    dirnum++) {
		    datasource_lock(ds);
		    i = xrename(filename,t,FALSE);
		    if (i == 0) datasource_set_tempfile(ds,t);
		    else g_free(t);
		    datasource_unlock(ds);
	       } 
	       b = (i == 1);
	  }
	  if (i == 2) {
	       t = get_temp_filename(0);
	       b = errdlg_copyfile(filename,t);
	       if (!b) {
		    datasource_lock(ds);
		    datasource_set_tempfile(ds,t);
		    datasource_unlock(ds);
	       } else g_free(t);
	  }
     }

     /* The session file has the old names */
     if (q != NULL) session_update();

     g_list_free(q);
     g_list_free_full(all,g_object_unref);
     return b || xunlink(filename);
}

Datasource *datasource_convert(Datasource *source, Dataformat *new_format)
{    
     Datasource *ds;
     if (source == NULL) return NULL;
     g_assert(!dataformat_equal(new_format,&(source->format)));
     g_assert(new_format->channels == source->format.channels &&
	      new_format->samplerate == source->format.samplerate);

     if (source->format.type == DATAFORMAT_PCM && 
	 new_format->type == DATAFORMAT_PCM && 
	 source->format.samplesize == new_format->samplesize &&
	 source->format.sign == new_format->sign &&
	 source->format.packing == new_format->packing) {
	  g_assert(XOR(source->format.bigendian,new_format->bigendian));
	  return datasource_byteswap(source);
     }
     if (source->format.type == DATAFORMAT_FLOAT &&
	 new_format->type == DATAFORMAT_FLOAT &&
	 source->format.samplesize == new_format->samplesize) {
	  g_assert(XOR(source->format.bigendian,new_format->bigendian));
	  return datasource_byteswap(source);
     }

     ds = g_object_new(datasource_get_type(),NULL);
     ds->type = DATASOURCE_CONVERT;
     memcpy(&(ds->format),new_format,sizeof(Dataformat));
     ds->format.samplebytes = ds->format.samplesize * ds->format.channels;
     ds->length = source->length;
     ds->bytes = ds->length * new_format->samplebytes;
     ds->data.clone = source;
     g_object_ref_sink(source);
     return ds;     
}

#define NS 4096
static gint datasource_clip_check_fp(Datasource *ds, StatusBar *bar)
{
     sample_t *buf;     
     off_t o;
     guint i;
     off_t clipcount = 0;
     g_assert(ds->format.type == DATAFORMAT_FLOAT);
     if (datasource_open(ds)) return -1;
     buf = g_malloc(sizeof(sample_t) * ds->format.samplebytes);
     for (o=0; o<ds->length; ) {
	  i = datasource_read_array_fp(ds,o,NS,buf,DITHER_UNSPEC,&clipcount);
	  o += i;
	  if (i == 0) {
	       g_free(buf);
	       datasource_close(ds);
	       return -1;
	  }	  
	  if (clipcount > 0) {
	       g_free(buf);
	       datasource_close(ds);
	       return 1;
	  }
	  if (status_bar_progress(bar,NS)) {
	       g_free(buf);
	       datasource_close(ds);
	       return -2;
	  }	  
     }
     datasource_close(ds);
     g_free(buf);
     return 0;
}
#undef NS

gint datasource_clip_check(Datasource *ds, StatusBar *bar)
{
     gint i;
     switch (datasource_kind(ds)) {
     case DATASOURCE_SNDFILE:
     case DATASOURCE_SNDFILE_TEMPORARY:
	  /* Libsndfile is always used with normalization turned on */
	  return 0;
     case DATASOURCE_SILENCE:
	  /* Trivial */
	  return 0;
     case DATASOURCE_REAL:
     case DATASOURCE_VIRTUAL:
     case DATASOURCE_TEMPFILE:
	  /* If we contain PCM data, clipping can't occur */
	  if (ds->format.type == DATAFORMAT_PCM) return 0;
	  return datasource_clip_check_fp(ds,bar);
     case DATASOURCE_BYTESWAP:
     case DATASOURCE_CLONE:
	  /* This could cause clipping in special cases. 
	   * That clipping can not be solved by normalizing the data. */
	  i = datasource_clip_check(ds->data.clone,bar);
	  if (i < 0) return i;
	  if (i > 0) return 2;
	  if (ds->format.type == DATAFORMAT_FLOAT) 
	       return datasource_clip_check_fp(ds,bar);
	  else
	       return 0;
     case DATASOURCE_REF:
     case DATASOURCE_CONVERT:
	  return datasource_clip_check(ds->data.clone,bar);
     case DATASOURCE_CHANMAP:
	  return datasource_clip_check(ds->data.chanmap.clone,bar);
     default:
	  break;
     }
     g_assert_not_reached();
     return 0;
}
