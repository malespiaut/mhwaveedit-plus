/*
 * Copyright (C) 2002 2003 2004 2005 2006 2007 2009 2011 2012, Magnus Hjorth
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

#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/xattr.h>
#endif
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include "coreui.h"
#include "inifile.h"
#include "pipe.h"
#include "filetypes.h"
#include "tempfile.h"
#include "gettext.h"
#include "util.h"

#define MAX_REAL_SIZE inifile_get_guint32(INI_SETTING_REALMAX,INI_SETTING_REALMAX_DEFAULT)

struct file_type;
struct file_type {
     gchar *name;
     gchar *extension;
     gboolean lossy;
     gboolean (*typecheck)(gchar *filename);
     Chunk *(*load)(gchar *filename, int dither_mode, StatusBar *bar);
     gboolean (*save)(Chunk *chunk, gchar *filename, gpointer settings,
		      struct file_type *type, int dither_mode, StatusBar *bar,
		      gboolean *fatal);
     gpointer (*get_settings)(void);
     void (*free_settings)(gpointer settings);
     gint extra_data;
};

static GList *file_types = NULL;
static struct file_type *raw_type,*mplayer_type;

static gboolean wav_check(gchar *filename);
static Chunk *wav_load(gchar *filename, int dither_mode, StatusBar *bar);
static gint wav_save(Chunk *chunk, gchar *filename, gpointer settings,
		     struct file_type *type, int dither_mode, 
		     StatusBar *bar,gboolean *fatal);

#ifdef HAVE_LIBSNDFILE
static gboolean sndfile_check(gchar *filename);
static Chunk *sndfile_load(gchar *filename, int dither_mode, StatusBar *bar);
static gint sndfile_save(Chunk *chunk, gchar *filename, gpointer settings,
			 struct file_type *type, int dither_mode, 
			 StatusBar *bar, gboolean *fatal);
static gboolean sndfile_save_main(Chunk *chunk, gchar *filename, 
				  int format, int dither_mode, StatusBar *bar,
				  gboolean *fatal);
static gboolean sndfile_ogg_flag = FALSE;
#endif

static Chunk *raw_load(gchar *filename, int dither_mode, StatusBar *bar);
static gint raw_save(Chunk *chunk, gchar *filename, gpointer settings,
		     struct file_type *type, int dither_mode,
		     StatusBar *bar, gboolean *fatal);

static Chunk *ogg_load(gchar *filename, int dither_mode, StatusBar *bar);
static gint ogg_save(Chunk *chunk, gchar *filename, gpointer settings,
		     struct file_type *type,
		     int dither_mode, StatusBar *bar, gboolean *fatal);


static Chunk *mp3_load(gchar *filename, int dither_mode, StatusBar *bar);
static gint mp3_save(Chunk *chunk, gchar *filename, gpointer settings,
		     struct file_type *type,
		     int dither_mode, StatusBar *bar, gboolean *fatal);

static Chunk *try_mplayer(gchar *filename, int dither_mode, StatusBar *bar);

static struct file_type *register_file_type
(gchar *name, gchar *ext, gboolean lossy,
 gboolean (*typecheck)(gchar *filename), 
 Chunk *(*load)(gchar *filename, int dither_mode, StatusBar *bar),
 gint (*save)(Chunk *chunk, gchar *filename,gpointer settings,
	      struct file_type *type,int dither_mode,
	      StatusBar *bar,gboolean *fatal),
 int extra_data)
{
     struct file_type *t;
     t = g_malloc(sizeof(*t));
     t->name = g_strdup(name);
     t->extension = g_strdup(ext);
     t->lossy = lossy;
     t->typecheck = typecheck;
     t->load = load;
     t->save = save;
     t->extra_data = extra_data;
     t->get_settings = NULL;
     t->free_settings = NULL;
     file_types = g_list_append(file_types,t);
     return t;
}

static void setup_types(void)
{
     struct file_type *t;
#if defined(HAVE_LIBSNDFILE)
     SF_FORMAT_INFO info;
     int major_count,i;
     gboolean lossy;
     gchar buf[32];
#endif
     static gsize done = 0;
     if (!g_once_init_enter(&done)) return;
     register_file_type(_("Microsoft WAV format"), ".wav", FALSE, wav_check, 
			wav_load, wav_save, 0);
#if defined(HAVE_LIBSNDFILE)
     sf_command(NULL, SFC_GET_FORMAT_MAJOR_COUNT, &major_count, sizeof(int));
     for (i=0; i<major_count; i++) {
	  info.format = i;
	  if (sf_command(NULL, SFC_GET_FORMAT_MAJOR, &info, sizeof(info))) {
	       console_message(sf_strerror(NULL));
	       continue;
	  }
	  if ((info.format&SF_FORMAT_TYPEMASK) == SF_FORMAT_RAW ||
	      (info.format&SF_FORMAT_TYPEMASK) == SF_FORMAT_WAV) continue;
	  /* Libsndfile only has lossy formats for Ogg files */
	  lossy = ((info.format&SF_FORMAT_TYPEMASK) == SF_FORMAT_OGG);
	  if (lossy) sndfile_ogg_flag=TRUE;
	  snprintf(buf,sizeof(buf),".%s",info.extension);
	  register_file_type((gchar *)info.name, buf, lossy, sndfile_check, 
			     sndfile_load, sndfile_save, 
			     info.format&SF_FORMAT_TYPEMASK);
	  if (!strcmp(info.extension,"oga"))
	       register_file_type((gchar *)info.name, ".ogg", lossy,
				  sndfile_check,
				  sndfile_load, sndfile_save,
				  info.format&SF_FORMAT_TYPEMASK);
     }
#endif
     if (program_exists("oggenc") || program_exists("oggdec"))
	  register_file_type(_("Ogg Vorbis"),".ogg", TRUE, NULL, ogg_load, 
			     ogg_save, 0);
     if (program_exists("lame")) {
	    t = register_file_type("MP3",".mp3",TRUE,NULL,mp3_load,mp3_save,0);
	    t->get_settings = mp3_get_settings;
	    t->free_settings = g_free;
     }
     raw_type = register_file_type(_("Raw PCM data"), ".raw", FALSE,NULL, 
				   raw_load, raw_save, 0);
     mplayer_type = register_file_type(_("Open with MPlayer"), NULL,TRUE,NULL,
				       try_mplayer, NULL, 0);
     /* The list is also for saving, and MPlayer can't do that */
     file_types = g_list_remove(file_types,mplayer_type);
     g_once_init_leave(&done,1);
}

guint fileformat_count(void)
{
     setup_types();
     return g_list_length(file_types);
}

gchar *fileformat_name(guint fileformat)
{
     struct file_type *t;
     t = g_list_nth_data(file_types, fileformat);
     if (t) return t->name;
     return NULL;
}

gchar *fileformat_extension(guint fileformat)
{
     struct file_type *t;
     t = g_list_nth_data(file_types, fileformat);
     if (t) return t->extension;
     return NULL;
}

gboolean fileformat_has_options(guint fileformat)
{
     struct file_type *t;
     t = g_list_nth_data(file_types, fileformat);
     if (t) return ((t->get_settings) != NULL);
     else return FALSE;
}

static Chunk *chunk_load_main(gchar *filename, int dither_mode, StatusBar *bar,
			      struct file_type **format)
{
     GList *l;
     struct file_type *ft;
     gchar *c;
     Chunk *chunk;

     setup_types();

     /* Search through the extensions */
     for (l=file_types; l!=NULL; l=l->next) {
	  ft = (struct file_type *)l->data;
	  if (!ft->extension) continue;
	  c = strchr(filename,0) - strlen(ft->extension);
	  if (c<filename || strcmp(c,ft->extension)!=0) continue;
	  if (ft->typecheck==NULL || ft->typecheck(filename)) {
	       *format = ft;
	       return ft->load(filename,dither_mode,bar);
	  }
     }
     /* Use the file checking functions */
     for (l=file_types; l!=NULL; l=l->next) {
	  ft = (struct file_type *)l->data;
	  if (ft->typecheck == NULL) continue;
	  if (ft->typecheck(filename)) {
	       *format = ft;
	       return ft->load(filename,dither_mode,bar);
	  }
     }
     /* Try mplayer if available */
     chunk = try_mplayer(filename,dither_mode,bar);
     if (chunk != NULL) {
	  *format = mplayer_type;
	  return chunk;
     }
     /* Don't ask for a raw format after Cancel */
     if (status_bar_progress(bar,0)) return NULL;
     /* Use the raw loader */
     *format = raw_type;
     return raw_load(filename,dither_mode,bar);
}

Chunk *chunk_load_x(gchar *filename, int dither_mode, StatusBar *bar,
		    gboolean *lossy)
{
     Chunk *chunk;
     gchar *c,byte;
     EFILE *f;
     gssize i;
     struct file_type *ft = NULL;

     /* First, see if the file exists */
     if (!file_exists(filename)) {
	  g_autofree gchar *name = display_filename(filename);
	  c = g_strdup_printf(_("The file %s does not exist!"),name);
	  user_error(c);
	  g_free(c);
	  return NULL;
     }

     if (!file_is_normal(filename)) {
	  g_autofree gchar *name = display_filename(filename);
	  c = g_strdup_printf(_("The file %s is not a regular file!"),name);
	  user_error(c);
	  g_free(c);
	  return NULL;	  
     }

     /* Try to open and read it here so we don't get a lot of 'permission
      * denied' and similar errors later */
     f = e_fopen(filename,EFILE_READ);
     if (f == NULL) return NULL;
     i = e_fread_upto(&byte,1,f);
     e_fclose(f);
     if (i < 0) return NULL;

     status_bar_begin_progress(bar,1,_("Loading"));
     chunk = chunk_load_main(filename,dither_mode,bar,&ft);
     status_bar_end_progress(bar);

     if (chunk != NULL) *lossy = ft->lossy;
     return chunk;
}

Chunk *chunk_load(gchar *filename, int dither_mode, StatusBar *bar)
{
     gboolean b;
     return chunk_load_x(filename,dither_mode,bar,&b);
}


static struct file_type *choose_format(gchar *filename)
{
     struct file_type *ft;
     GList *l;
     gchar *c, **z, **z2;
     guint i;
     gint x;
     setup_types();
     /* Search through the extensions */
     for (l=file_types; l!=NULL; l=l->next) {
	  ft = (struct file_type *)l->data;
	  if (!ft->extension) continue;
	  c = strchr(filename,0) - strlen(ft->extension);
	  if (c<filename || strcmp(c,ft->extension)!=0) continue;
	  if (ft->save != NULL)
	       return ft;
     }
     /* Ask for file type */
     z = g_malloc((g_list_length(file_types)+1) * sizeof(char *));
     for (l=file_types,z2=z; l!=NULL; l=l->next,z2++) {
	  ft = (struct file_type *)l->data;
	  *z2 = ft->name;
     }
     *z2 = NULL;
     g_autofree gchar *name = display_filename(filename);
     c = g_strdup_printf(_("The file name '%s' has an extension unknown to the "
			 "program. Please specify in which format this file "
			 "should be saved."),name);
     i = (guint)inifile_get_guint32("lastSaveFileType",0);
     if (i>=g_list_length(file_types)) i=0;
     x = user_choice(z, (guint)i, _("Unknown file type"), c);
     g_free(z);
     g_free(c);
     if (x==-1) return NULL;
     inifile_set_guint32("lastSaveFileType",(guint32)x);
     ft = g_list_nth_data( file_types, x );
     return ft;
}

/* Libsndfile writes the resource fork of SD2 files to a file of its own */
static gchar *resource_fork_name(gchar *filename)
{
     gchar *dir = g_path_get_dirname(filename);
     gchar *name = g_strdup_printf("%s/._%s",dir,namepart(filename));
     g_free(dir);
     return name;
}

/* Gives a newly saved file the permissions of the file that it replaces. The
 * new file must be in a private folder. If something can't be kept, access is
 * removed, so that the file isn't opened up to more people than before. */
static gboolean copy_permissions(gchar *from, gchar *to)
{
     struct stat old,new;
     mode_t mode;
     gboolean group_kept;
     gchar *c,*name;
     gint i;
#ifdef __linux__
     static const gchar acl_name[] = "system.posix_acl_access";
     gchar acl[65536]; /* XATTR_SIZE_MAX */
     ssize_t acl_size;
#endif

     if (stat(from,&old) || stat(to,&new)) goto fail;
     mode = old.st_mode & 0777;
     /* Only root can keep the owner */
     group_kept = (chown(to,old.st_uid,old.st_gid) == 0 ||
		   chown(to,-1,old.st_gid) == 0 ||
		   new.st_gid == old.st_gid);
     /* The old group now has the access of all others, and the new group had it
      * before, so give both only what both had. */
     if (!group_kept) mode &= 0700 | (((mode>>3) & mode & 7) * 011);

#ifdef __linux__
     /* The new file may have got an ACL from the folder */
     removexattr(to,acl_name);
     acl_size = getxattr(from,acl_name,acl,sizeof(acl));
     /* With an ACL, the group bits of the mode are a limit for all its entries
      * and not the access of the group, so they can't be used without it. */
     if (acl_size < 0 ? (errno != ENODATA && errno != ENOTSUP) :
	 (!group_kept || setxattr(to,acl_name,acl,acl_size,0) != 0))
	  mode &= 0700;
#endif

     if (chmod(to,mode) == 0) return FALSE;
     /* Some file systems don't have modes, but show the same for all files */
     i = errno;
     if (stat(to,&new) == 0 && (new.st_mode & 0777) == mode) return FALSE;
     errno = i;

fail:
     name = display_filename(to);
     c = g_strdup_printf(_("Could not set the permissions of %s: %s"),name,
			 strerror(errno));
     user_error(c);
     g_free(c);
     g_free(name);
     return TRUE;
}

/* Gives a newly saved file its right name. The old file must be gone. If this
 * fails, the new file is kept. */
static gboolean move_saved_file(gchar *newfile, gchar *filename)
{
     gchar *from,*to;
     gboolean b = FALSE;
     if (xrename(newfile,filename,FALSE)) return TRUE;
     from = resource_fork_name(newfile);
     to = resource_fork_name(filename);
     if (file_exists(from)) b = (xrename(from,to,FALSE) != 0);
     g_free(from);
     g_free(to);
     return b;
}

gboolean chunk_save(Chunk *chunk, gchar *filename, int filetype, 
		    gboolean use_default_settings, int dither_mode, 
		    StatusBar *bar)
{
     gchar *d,*savename,*savedir=NULL,*forkname,*target=NULL;
     gboolean b=FALSE,res,replace,old_fork;
     EFILE *f;
     gpointer settings = NULL;
     struct file_type *ft;
     gint i;
     
     if (!file_exists(filename) && 
	 g_file_test(filename,G_FILE_TEST_IS_SYMLINK)) {
	  g_autofree gchar *name = display_filename(filename);
	  d = g_strdup_printf(_("The file was not saved, because %s is a "
				"symbolic link to a file that does not "
				"exist."),name);
	  user_error(d);
	  g_free(d);
	  return TRUE;
     }

     /* Let the user choose a format first, so that if the user presses cancel,
      * we haven't done any of the backup/unlink stuff.. */	
     if (filetype < 0) 
	  ft = choose_format(filename);
     else
	  ft = g_list_nth_data(file_types, filetype);
     if (ft == NULL) return TRUE;

     if (!use_default_settings) {
	  if (ft->get_settings == NULL) {
	       i = user_message(_("There are no settings for this file format. "
				  "Proceeding with standard settings."),
				UM_OKCANCEL);
	       if (i == MR_CANCEL) return TRUE;
	  } else {
	       settings = ft->get_settings();
	       if (settings == NULL) return TRUE;
	  }
     }
     
     replace = file_exists(filename);
     if (replace) {

          /* Check that the file is writeable by us. */
          f = e_fopen(filename,EFILE_APPEND);
          if (f == NULL) return TRUE;
          e_fclose(f);

          /* If this is a symbolic link, keep it and replace the file it points
           * to. */
          target = realpath(filename,NULL);
          if (target == NULL) {
	       g_autofree gchar *name = display_filename(filename);
	       d = g_strdup_printf(_("Could not open %s: %s"),name,
				   strerror(errno));
	       user_error(d);
	       g_free(d);
	       if (settings != NULL) ft->free_settings(settings);
	       return TRUE;
          }

          /* Save to a temporary directory next to the file first, so that the
           * old file is left alone until we know that the saving worked. Some
           * formats store the file name, so it must be the right one. */
          d = g_path_get_dirname(target);
	  savedir = g_strdup_printf("%s/mhwaveedit-save-XXXXXX",d);
	  g_free(d);
	  if (g_mkdtemp(savedir) == NULL) {
	       g_autofree gchar *name = display_filename(savedir);
	       d = g_strdup_printf(_("Could not create %s: %s"),name,
				   strerror(errno));
	       user_error(d);
	       g_free(d);
	       g_free(savedir);
	       free(target);
	       if (settings != NULL) ft->free_settings(settings);
	       return TRUE;
	  }
	  savename = g_strdup_printf("%s/%s",savedir,namepart(target));
     } else
          savename = g_strdup(filename);
     forkname = resource_fork_name(savename);
     old_fork = file_exists(forkname);

     status_bar_begin_progress(bar,chunk->size,_("Saving"));
     res = ft->save(chunk,savename,settings,ft,dither_mode,bar,&b);

     if (res && b && !status_bar_progress(bar,0)) {
	  g_autofree gchar *name = display_filename(filename);
	  d = g_strdup_printf(_("The file %s was not saved since the saving "
				"failed. If the file existed before, it has not "
				"been changed. If the disk is full, free up "
				"some space and save again. Otherwise, try "
				"another file format."),name);
	  user_warning(d);
	  g_free(d);
     }
     status_bar_end_progress(bar);

     if (!res && replace)
	  res = copy_permissions(target,savename) ||
	       (file_exists(forkname) && copy_permissions(target,forkname));

     /* The old file may still be in use, so we may need to move or copy it
      * into a tempfile... */
     if (!res && replace) res = datasource_backup_unlink(target);

     if (res) {
	  xunlink(savename);
	  if (!old_fork) xunlink(forkname);
     } else if (replace)
	  res = move_saved_file(savename,target);
     /* If the file couldn't be moved, this fails and the file is kept */
     if (replace) rmdir(savedir);
     g_free(savename);
     g_free(savedir);
     g_free(forkname);
     free(target);

     if (settings != NULL) ft->free_settings(settings);

     return res;
}

/* WAV */


static gboolean wav_check(gchar *filename)
{
     EFILE *f;
     char buf[12];
     f = e_fopen ( filename, EFILE_READ );
     if (!f) return FALSE;
     if (e_fread(buf,12,f)) { e_fclose(f); return FALSE; }
     e_fclose(f); 
     if ((memcmp(buf,"RIFF",4) && memcmp(buf,"RIFX",4)) || memcmp(buf+8,"WAVE",4)) return FALSE; 
     return TRUE;     
}

/* Skips over the given number of bytes, the rest of the current chunk, and
 * finds the next chunk with the given name. A chunk with an odd size should be
 * followed by a padding byte that the size doesn't count. Some programs don't
 * write it, so if the chunk isn't found we search again without padding. */
static off_t find_wav_chunk(EFILE *f, char *chunkname, gboolean be,
			    guint32 skip)
{
     char buf[8];
     guint32 l = skip;
     gboolean pad = TRUE;
     off_t start = e_ftell(f);
     gint i;
     if (start == -1) return -1;
     while (1) {
	  if (e_fseek(f,(off_t)l + (pad ? l&1 : 0),SEEK_CUR)) return -1;
	  if (pad) {
	       i = e_fread_upto(buf,8,f);
	       if (i < 0) return -1;
	       /* Chunk names are ASCII. Stopping at anything else avoids
		* reading through the audio in search of a chunk. */
	       if (i < 8 || !g_ascii_isprint(buf[0]) ||
		   !g_ascii_isprint(buf[1]) || !g_ascii_isprint(buf[2]) ||
		   !g_ascii_isprint(buf[3])) {
		    if (e_fseek(f,start,SEEK_SET)) return -1;
		    pad = FALSE;
		    l = skip;
		    continue;
	       }
	  } else if (e_fread(buf,8,f)) return -1;
	  memcpy(&l,buf+4,4);
	  l = be ? GUINT32_FROM_BE(l) : GUINT32_FROM_LE(l);
	  if (!memcmp(buf,chunkname,4)) {
#if SIZEOF_OFF_T > 4
	       return (off_t) l;
#else
	       return (l>=0x80000000) ? 0x7FFFFFFFL : l;
#endif
	  }
     }     
}

static void warn_framebytes(char *filename)
{
     g_autofree gchar *name = display_filename(filename);
     char *c = g_strdup_printf(_("The header of the file %s is damaged (0 "
				 "bytes per frame). The file is opened "
				 "anyway."),name);
     user_warning(c);
     g_free(c);
}

static Chunk *wav_load(char *filename, int dither_mode, StatusBar *bar)
{
     EFILE *f;
     char *c;
     char buf[12];
     long int m;
     guint16 s,channels,framebytes,bits;
     guint32 samplerate;
     off_t l,e;
     gboolean rifx = FALSE;
     Datasource *ds;
     Dataformat fmt;
#if defined(HAVE_LIBSNDFILE)
     Chunk *chunk;
#endif
     f = e_fopen ( filename, EFILE_READ );
     if (!f) return NULL;
     if (e_fread(buf,12,f)) { e_fclose(f); return NULL; }
     if ((memcmp(buf,"RIFF",4) && memcmp(buf,"RIFX",4)) || memcmp(buf+8,"WAVE",4)) {
	  g_autofree gchar *name = display_filename(filename);
	  c = g_strdup_printf (_("%s is not a valid wav file"),name);
	  user_error(c);
	  g_free(c);
	  e_fclose(f);
	  return NULL;
     }
     if (!memcmp(buf,"RIFX",4)) rifx=TRUE;
     l = find_wav_chunk(f,"fmt ",rifx,0);
     if ((l == -1) || e_fread_u16_xe(&s,f,rifx)) { e_fclose(f); return NULL; }
     if (l>=16 && (e_fread_u16_xe(&channels,f,rifx) ||
		   e_fread_u32_xe(&samplerate,f,rifx) ||
		   e_fseek(f,4,SEEK_CUR) ||
		   e_fread_u16_xe(&framebytes,f,rifx) ||
		   e_fread_u16_xe(&bits,f,rifx))) {
	  e_fclose(f);
	  return NULL;
     }
     if ( l<16 || (s != 0x0001 && s != 0x0003) ) {
	  e_fclose(f);
#if defined(HAVE_LIBSNDFILE)
	  /* Fall back on Libsndfile for reading non-PCM wav files. */
	  chunk = sndfile_load(filename,dither_mode,bar);
	  if (chunk != NULL && l>=16 && framebytes == 0)
	       warn_framebytes(filename);
	  return chunk;
#else
	  g_autofree gchar *name = display_filename(filename);
	  c = g_strdup_printf (_("The file %s is a compressed wav file. This "
			       "program can only work with uncompressed wav "
			       "files."),name);
	  user_error(c);
	  g_free(c);
	  return NULL;
#endif
     }
     l = find_wav_chunk(f,"data",rifx,l-16);
     m = e_ftell(f);
     if (l == -1 || m == -1) {
	  e_fclose(f);
	  return NULL;
     }

     /* Find length of file and close it*/
     if (e_fseek(f,0,SEEK_END)) { e_fclose(f); return NULL; }
     e = e_ftell(f);
     e_fclose(f);    
     if (e == -1) { return NULL; }

     /* Is the file smaller than expected? */
     if (e-m<l) l=e-m; /* Borde det vara l=e-m+1?? */

#if SIZEOF_OFF_T > 4
     /* Special code to handle very large files. If the specified data
      * chunk length makes the expected file length within 32 bytes of
      * the 4GB limit, assume the data chunk continues until EOF */ 
     if (m+l >= (off_t)0xFFFFFFE0) l=e-m;
#endif

     fmt.samplerate = samplerate;
     fmt.channels = channels;
     if (s == 1)
	  fmt.type = DATAFORMAT_PCM;
     else
	  fmt.type = DATAFORMAT_FLOAT;
     fmt.samplesize = (bits+7) >> 3;
     fmt.samplebytes = fmt.samplesize * fmt.channels;
     fmt.sign = (bits>8);
     fmt.bigendian = rifx;
     fmt.packing = 0;

     if (channels == 0 || samplerate == 0 || bits == 0 ||
	 (fmt.type == DATAFORMAT_PCM ? fmt.samplesize > 4 :
	  (fmt.samplesize != sizeof(float) && 
	   fmt.samplesize != sizeof(double)))) {
	  g_autofree gchar *name = display_filename(filename);
	  c = g_strdup_printf(_("The file %s can't be opened, because its "
				"header is damaged or the format is not "
				"supported (%u channels, %u Hz, %u bits per "
				"sample)."),name,channels,samplerate,bits);
	  user_error(c);
	  g_free(c);
	  return NULL;
     }
     /* This value isn't needed to read the file */
     if (framebytes == 0) warn_framebytes(filename);

     ds = g_object_new(datasource_get_type(),NULL);

     memcpy(&(ds->format),&fmt,sizeof(fmt));
     ds->type = DATASOURCE_VIRTUAL;
     ds->bytes = l;
     ds->length = l / (off_t)fmt.samplebytes;
     ds->data.virtual.filename = g_strdup(filename);
     ds->data.virtual.offset = m;
     /* printf("wav_load: samplebytes: %d, length: %ld\n",(int)fmt.samplebytes,
	    (long int)ds->length);
	    printf("wav_load: bigendian: %d\n",fmt.bigendian); */

     /* Keep small files in memory, so that it doesn't matter if another program
      * changes them. If that fails, the user has seen a message and we go on using
      * the file. Temporary files (from a decoder or a crashed session) stay on
      * disk, so that they can be recovered after a crash. */
     if (ds->bytes <= MAX_REAL_SIZE &&
	 !g_str_has_prefix(namepart(filename),"mhwaveedit-temp-"))
	  datasource_realize(ds,dither_mode);

     return chunk_new_from_datasource(ds);
}

static gboolean wav_save(Chunk *chunk, char *filename, gpointer settings,
			 struct file_type *type, int dither_mode, 
			 StatusBar *bar, gboolean *fatal)
{    
     Chunk *c;
     EFILE *f;
     Datasource *ds;
     DataPart *dp = NULL;
     Dataformat *fmt,cfmt;
     gboolean b,q,pad;
     guint8 head[58];
     guint32 l;
     guint i;

     fmt = &(chunk->format);
     

     /* Check if the format is OK */     

     if (fmt->type == DATAFORMAT_PCM) {
	  /* Check that the sign and endian-ness is correct */
	  if (fmt->samplesize == 1) q = FALSE;
	  else q = TRUE;
	  /* chunk_convert does nothing if only the byte order of 8-bit samples
	   * is different */
	  if (XOR(fmt->sign,q) || (fmt->bigendian && fmt->samplesize > 1) || 
	      fmt->packing!=0) {
	       memcpy(&cfmt,fmt,sizeof(cfmt));
	       cfmt.sign = q;
	       cfmt.bigendian = FALSE;
	       if (cfmt.packing != 0) {
		    g_assert(cfmt.samplesize == 4);
		    cfmt.samplesize = 3;
		    cfmt.packing = 0;
	       }
	       c = chunk_convert(chunk,&cfmt,DITHER_UNSPEC,bar);
	       b = wav_save(c,filename,settings,type,dither_mode,bar,fatal);
	       object_sink(c);
	       return b;
	  }
     } else if (ieee_le_compatible || ieee_be_compatible) {
	  if (fmt->bigendian) {
	       memcpy(&cfmt,fmt,sizeof(cfmt));
	       cfmt.bigendian = FALSE;
	       c = chunk_convert(chunk,&cfmt,DITHER_UNSPEC,bar);
	       b = wav_save(c,filename,settings,type,dither_mode,bar,fatal);
	       object_sink(c);
	       return b;
	  }
     }

     /* If we can't handle it, delegate the FP chunk saving to libsndfile. */
     if (chunk->format.type == DATAFORMAT_FLOAT &&
	 !ieee_le_compatible && !ieee_be_compatible) {
#ifdef HAVE_LIBSNDFILE
	  return sndfile_save_main(chunk,filename,SF_FORMAT_WAV,dither_mode,
				   bar,fatal);
#else
	  user_error(_("On this system, libsndfile is required to save "
		     "floating-point wav files."));
	  return TRUE;
#endif
     }
     
     if (fmt->type == DATAFORMAT_PCM && fmt->samplesize==1 && fmt->sign) {
	  /* user_error(_("8-bit wav-files must be in unsigned format!")); */
	  g_assert_not_reached();
     }
     if (fmt->type == DATAFORMAT_PCM && fmt->samplesize>1 && !fmt->sign) {
	  /*user_error(_("16/24/32-bit wav-files must be in signed format!"));
	  */
	  g_assert_not_reached();
     }    
     if (fmt->type == DATAFORMAT_PCM && fmt->samplesize>1 && fmt->bigendian) {
	  /* user_error(_("wav files must be in little endian format!")); */
	  g_assert_not_reached();
     }

     /* Give a warning once if we're saving a file larger than 2GB */
     if (chunk->size > (off_t)0x7FFFFFD3 && 
	 !inifile_get_gboolean("warnLargeWav",FALSE)) {
	  user_warning(_("You are saving a wav file larger than 2048MB."
		       " Such large files are non-standard and may not be "
		       "readable by all programs.\n\n"
		       " (this warning will not be displayed again)"));
	  inifile_set_gboolean("warnLargeWav",TRUE);		       
     }

     /* Audio data with an odd size must be followed by a padding byte. Near the
      * 4GB limit wav_load reads until the end of the file, so there the byte
      * would be read as audio. */
     pad = (chunk->size & 1) && (gint64)chunk->size < 0xFFFFFF00;

     /* If we're saving an entire TEMPFILE and it's in WAV format, we can just 
      * link to it (this speeds up things like saving directly after
      * recording). If linking fails, we do a regular save. Links share their
      * permissions, so only the first save may link, and never to a file that
      * was moved here by datasource_backup_unlink. Our temporary files have no
      * padding byte. */
     if (chunk->parts != NULL) {
	  dp = (DataPart *)chunk->parts->data;
	  ds = dp->ds;
     }
     if (!pad && dp != NULL && chunk->parts->next == NULL &&
	 dp->position == 0 && dp->length == ds->length && 
	 (datasource_kind(ds) == DATASOURCE_TEMPFILE) && 
	 ds->data.virtual.can_link &&
	 (ds->data.virtual.offset == 44 || 
	  (ieee_le_compatible && ds->data.virtual.offset == 58)) && 
	 wav_check(ds->data.virtual.filename) &&
	 link(ds->data.virtual.filename,filename) == 0) {
	  ds->data.virtual.can_link = FALSE;
	  return FALSE;
     } else {
          /* Regular saving */



	  f = e_fopen(filename,EFILE_WRITE);
	  if (!f) return TRUE;
	  *fatal = TRUE;
	  
	  i = get_wav_header(fmt,chunk->size,head);
	  if (pad) {
	       /* Unlike the size of the data, the size of the file counts the
		* padding byte */
	       l = GUINT32_TO_LE((guint32)(chunk->size+37));
	       memcpy(head+4,&l,4);
	  }
	  if (e_fwrite(head,i,f)) {
	       e_fclose(f);
	       return TRUE;
	  }
	  b = chunk_dump(chunk,f,FALSE,dither_mode,bar) ||
	       (pad && e_fwrite0(1,f));
	  if (b) {
	       e_fclose_remove(f);
	       return TRUE;
	  }
	  return e_fclose ( f );
     }    
     return 0;
}

/* RAW */

static Chunk *raw_load(gchar *filename, int dither_mode, StatusBar *bar)
{
     Datasource *ds;
     Dataformat *fmt;
     off_t i;
     guint offs;
     i = errdlg_filesize(filename);
     if (i==-1) return NULL;
     fmt = rawdialog_execute(filename,i,&offs);
     if (!fmt) return NULL;
     ds = (Datasource *)g_object_new(datasource_get_type(),NULL);
     memcpy(&(ds->format),fmt,sizeof(Dataformat));
     ds->bytes = i-offs;
     ds->length = (i-offs)/fmt->samplebytes;
     ds->type = DATASOURCE_VIRTUAL;
     ds->data.virtual.filename = g_strdup(filename);
     ds->data.virtual.offset = offs;
     return chunk_new_from_datasource(ds);
}

static gint raw_save(Chunk *chunk, gchar *filename, gpointer settings,
			 struct file_type *type, int dither_mode, 
			 StatusBar *bar, gboolean *fatal)
{
     EFILE *f;
     gint i;

     f = e_fopen(filename,EFILE_WRITE);
     if (!f) return TRUE;
    
     i = chunk_dump(chunk,f,IS_BIGENDIAN,dither_mode,bar);
     if (i < 0) *fatal = TRUE;
     if (e_fclose(f)) return TRUE;
     return i;
}

/* MPEG audio. Used for both Libsndfile and lame. */

/* The decoders remove the delay and the padding that the encoder added, if the
 * LAME tag gives their size. Each is a 12-bit value. */
#define MPEG_PADDING 4096
/* The frame with the tag isn't decoded, and the decoder has its own delay */
#define MPEG_REMOVED (2*MPEG_PADDING+1152+529)

/* Returns the size in bytes of the MPEG audio frame with this header and sets
 * samples to its length, or returns 0 if the header isn't valid. The size isn't
 * known for frames in "free format" (bitrate 0), so they are not valid here. */
static guint mpeg_frame_size(const guint8 *h, guint *samples)
{
     /* From tabsel_123 in src/libmpg123/parse.c of mpg123 1.34.1, in kbit/s */
     static const guint16 rates[5][16] = {
	  { 0,32,64,96,128,160,192,224,256,288,320,352,384,416,448 },
	  { 0,32,48,56,64,80,96,112,128,160,192,224,256,320,384 },
	  { 0,32,40,48,56,64,80,96,112,128,160,192,224,256,320 },
	  { 0,32,48,56,64,80,96,112,128,144,160,176,192,224,256 },
	  { 0,8,16,24,32,40,48,56,64,80,96,112,128,144,160 }
     };
     static const guint freqs[3] = { 44100,48000,32000 };
     guint version = (h[1] >> 3) & 3; /* 3 = MPEG 1, 2 = MPEG 2, 0 = 2.5 */
     guint layer = 4 - ((h[1] >> 1) & 3);
     guint pad = (h[2] >> 1) & 1;
     guint freq,rate;
     if (h[0] != 0xFF || h[1] < 0xE0 || version == 1 || layer == 4 ||
	 ((h[2] >> 2) & 3) == 3) return 0;
     freq = freqs[(h[2] >> 2) & 3] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
     rate = rates[version == 3 ? layer-1 : MIN(layer+2,4)][h[2] >> 4] * 1000;
     if (rate == 0) return 0;
     *samples = layer == 1 ? 384 : (layer == 3 && version != 3) ? 576 : 1152;
     if (layer == 1) return (12*rate/freq + pad) * 4;
     return *samples/8*rate/freq + pad;
}

/* Reads the frame header at pos, see above */
static guint mpeg_read_header(FILE *f, off_t pos, guint8 *h, guint *samples)
{
     if (fseeko(f,pos,SEEK_SET) || fread(h,4,1,f) != 1) return 0;
     return mpeg_frame_size(h,samples);
}

/* Shows a warning if there are more than max samples in the MPEG file after the
 * position pos. Anything between the frames is skipped. */
static void mpeg_check_rest(gchar *filename, off_t pos, off_t max)
{
     FILE *f = fopen(filename,"rb");
     guint8 h[4],last[4] = {};
     guint size,n,m;
     gint i;
     gchar *c;
     if (f == NULL) return;
     while (max >= 0) {
	  size = mpeg_read_header(f,pos,h,&n);
	  /* Other data can look like a header, so one with the same version,
	   * layer and sample rate must come directly before or after it. */
#define SAME(a,b) (((a[1]^b[1])&0xFE) == 0 && ((a[2]^b[2])&0x0C) == 0)
	  if (size && (SAME(h,last) ||
		       (mpeg_read_header(f,pos+size,last,&m) &&
			SAME(h,last)))) {
#undef SAME
	       max -= n;
	       pos += size;
	       memcpy(last,h,4);
	       continue;
	  }
	  memset(last,0,4);
	  if (fseeko(f,++pos,SEEK_SET)) break;
	  while ((i = getc(f)) != EOF && i != 0xFF) pos++;
	  if (i == EOF) break;
     }
     fclose(f);
     if (max >= 0) return;
     g_autofree gchar *name = display_filename(filename);
     c = g_strdup_printf(_("The file %s can't be read completely. It contains "
			   "more audio after the part that was opened. If you "
			   "save over the file, the rest will be lost."),
			 name);
     user_warning(c);
     g_free(c);
}

/* SNDFILE */

#if defined(HAVE_LIBSNDFILE)

static gboolean sndfile_check(gchar *filename)
{
     SF_INFO info = {};
     SNDFILE *s;
     s = sf_open(filename, SFM_READ, &info);
     if (s) sf_close(s);
     return (s!=NULL && ((info.format&SF_FORMAT_SUBMASK) != SF_FORMAT_VORBIS ||
		 inifile_get_guint32("sndfileOggMode",1)!=2));
}

/* Libsndfile 1.2.2 estimates the length of MPEG files, and takes the length of
 * FLAC files from the header, so check that the end can be read. Start well
 * before it, since libFLAC 1.5.0 may decode the whole file to find a position
 * inside the last frame. */
static gboolean sndfile_length_wrong(SNDFILE *s, SF_INFO *info)
{
     sf_count_t left = MIN(info->frames,65536), n;
     g_autofree float *buf = g_new(float,1024*info->channels);
     if (sf_seek(s,info->frames-left,SEEK_SET) == -1) return TRUE;
     for (; left>0; left-=n) {
	  n = sf_readf_float(s,buf,MIN(left,1024));
	  if (n <= 0) return TRUE;
     }
     return FALSE;
}

/* Sends an MPEG file to Libsndfile through a socket */
struct mpeg_feed {
     GThread *thread;
     int file;
     int sock[2]; /* Libsndfile reads from sock[0] */
};

/* Returns the errno value if the file couldn't be read. Failing to write only
 * means that nobody reads any more. */
static gpointer mpeg_feed_thread(gpointer data)
{
     struct mpeg_feed *feed = data;
     gchar buf[16384];
     ssize_t n,sent,i;
     int err = 0;
     while (1) {
	  n = read(feed->file,buf,sizeof(buf));
	  if (n == -1 && errno == EINTR) continue;
	  if (n == -1) err = errno;
	  if (n <= 0) break;
	  for (sent=0; sent<n; sent+=i) {
	       i = send(feed->sock[1],buf+sent,n-sent,MSG_NOSIGNAL);
	       if (i == -1 && errno == EINTR) i = 0;
	       if (i == -1) goto done;
	  }
     }
done:
     close(feed->sock[1]);
     return GINT_TO_POINTER(err);
}

/* Call this after closing the SNDFILE. Returns TRUE and shows a message if the
 * file couldn't be read. */
static gboolean mpeg_feed_end(struct mpeg_feed *feed, gchar *filename)
{
     int err;
     gchar *c;
     close(feed->sock[0]);
     err = GPOINTER_TO_INT(g_thread_join(feed->thread));
     close(feed->file);
     feed->thread = NULL;
     if (err == 0) return FALSE;
     g_autofree gchar *name = display_filename(filename);
     c = g_strdup_printf(_("Could not read from %s: %s"),name,
			 strerror(err));
     user_error(c);
     g_free(c);
     return TRUE;
}

/* Libsndfile 1.2.2 never reads past the length it reports. If an MPEG file
 * doesn't store its length, that is an estimate from the first frames, which
 * can be much too short if the bitrate varies. If there is no way to get the
 * length, as for a socket, it reads until the end.
 *
 * If there is audio after the reported length, this opens the file through a
 * socket and adds an estimate of the missing length to frames. Returns NULL
 * otherwise, or after a warning if the rest of the audio can't be read. */
static SNDFILE *mpeg_open_whole(gchar *filename, sf_count_t *frames,
				struct mpeg_feed *feed)
{
     /* Header of an MP3 in WAV file of unknown size. The format is read from
      * the MPEG data instead. */
     static const guint8 wavhead[58] =
	  "RIFF\xFF\xFF\xFF\xFFWAVEfmt \x1E\0\0\0"
	  "\x55\0" "\2\0" "\x44\xAC\0\0" "\x80\x3E\0\0" "\1\0" "\0\0"
	  "\x0C\0" "\1\0" "\2\0\0\0" "\0\0" "\0\0" "\0\0"
	  "data\xFF\xFF\xFF\xFF";
     SF_INFO info = {}, rest = {};
     SNDFILE *s;
     guint8 b[3];
     off_t end;
     ssize_t n;

     feed->file = xopen(filename,O_RDONLY,0);
     if (feed->file == -1) return NULL;

     /* See where in the file the decoder is after the last sample */
     s = sf_open_fd(feed->file,SFM_READ,&info,FALSE);
     if (s) {
	  sndfile_length_wrong(s,&info);
	  sf_close(s);
     }
     end = lseek(feed->file,0,SEEK_CUR);
     /* Joined files can have an ID3v1 tag (128 bytes) in the middle */
     if (pread(feed->file,b,3,end) == 3 && !memcmp(b,"TAG",3)) end += 128;
     /* Is there another frame, or an ID3v2 tag that starts another file? */
     n = pread(feed->file,b,3,end);
     if (n != -1 && (n < 3 || ((b[0] != 0xFF || b[1] < 0xE0) &&
			       memcmp(b,"ID3",3)))) {
	  close(feed->file);
	  mpeg_check_rest(filename,end,MPEG_PADDING);
	  return NULL;
     }
     lseek(feed->file,end,SEEK_SET);
     s = sf_open_fd(feed->file,SFM_READ,&rest,FALSE);
     if (s) sf_close(s);

     lseek(feed->file,0,SEEK_SET);
     if (socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,feed->sock)) {
	  close(feed->file);
	  s = NULL;
     } else {
	  /* For a plain MPEG file without a length, Libsndfile 1.2.2 reads one
	   * byte before its buffer, and it can't skip a large ID3v2 tag. It
	   * doesn't have these problems with WAV files. */
	  if ((info.format&SF_FORMAT_TYPEMASK) == SF_FORMAT_MPEG)
	       send(feed->sock[1],wavhead,sizeof(wavhead),MSG_NOSIGNAL);
	  feed->thread = g_thread_new("mpeg-feed",mpeg_feed_thread,feed);
	  memset(&info,0,sizeof(info));
	  s = sf_open_fd(feed->sock[0],SFM_READ,&info,FALSE);
	  if (s && info.frames == SF_COUNT_MAX) {
	       *frames += rest.frames;
	       return s;
	  }
	  /* The length is stored in the file, so it is used here too */
	  if (s) sf_close(s);
	  if (mpeg_feed_end(feed,filename)) return NULL;
     }
     /* The estimate also covers free format */
     mpeg_check_rest(filename,end,rest.frames<MPEG_PADDING ? MPEG_PADDING : -1);
     return NULL;
}

static Chunk *sndfile_load(gchar *filename, int dither_mode, StatusBar *bar)
{
     SF_INFO info = {};
     SNDFILE *s;
     Datasource *ds;
     Dataformat f;
     gchar *ch;
     int rawbuf_size;
     void *rawbuf;
     guint st;
     gboolean wrong,estimated=FALSE,mpeg=FALSE;
     off_t length;
     struct mpeg_feed feed = {};
     TempFile tmp;
     s = sf_open(filename, SFM_READ, &info);
     if (!s) {
          g_autofree gchar *name = display_filename(filename);
          ch = g_strdup_printf(_("Failed to open '%s'!"),name);
          user_error(ch);
          g_free(ch);
          return NULL;
     }
     /* printf("info.seekable = %d, info.samples = %d\n",info.seekable,info.samples); */
     memset(&f,0,sizeof(f));
     f.type = DATAFORMAT_PCM;
     f.bigendian = IS_BIGENDIAN;
     /* Fix samplesize parameter */
     switch (info.format&SF_FORMAT_SUBMASK) {
     case SF_FORMAT_PCM_U8: f.sign=FALSE;f.samplesize=1;break;
     case SF_FORMAT_PCM_S8: f.sign=TRUE; f.samplesize=1;break;
     case SF_FORMAT_PCM_16: f.sign=TRUE; f.samplesize=2;break;
     case SF_FORMAT_PCM_24: f.sign=TRUE; f.samplesize=4; f.packing=1; break;
     case SF_FORMAT_PCM_32: f.sign=TRUE; f.samplesize=4; break;

     case SF_FORMAT_VORBIS:
	  if (inifile_get_guint32("sndfileOggMode",1)!=0)
	       info.seekable = 0;
	  memcpy(&f,&dataformat_sample_t,sizeof(f));
	  break;

     case SF_FORMAT_MPEG_LAYER_I:
     case SF_FORMAT_MPEG_LAYER_II:
     case SF_FORMAT_MPEG_LAYER_III:
	  estimated = mpeg = TRUE;
	  /* (Fall through on purpose) */

	  /* Default to floating point */	  
     default: memcpy(&f,&dataformat_sample_t,sizeof(f)); break;
     }
     f.samplerate = info.samplerate;
     f.channels = info.channels;
     f.samplebytes = f.channels * f.samplesize;
     /* Libsndfile 1.2.2 reports SF_COUNT_MAX frames for FLAC files without a
      * stored length. Limit it so that sizes in bytes don't overflow. */
     if (info.frames >= SF_COUNT_MAX / f.samplebytes) {
	  info.frames = SF_COUNT_MAX / f.samplebytes;
	  info.seekable = 0;
	  estimated = TRUE;
     }
     ds = g_object_new(datasource_get_type(),NULL);
     ds->type = DATASOURCE_SNDFILE;
     memcpy(&(ds->format),&f,sizeof(f));
     ds->length = (off_t) info.frames;
     ds->bytes = (off_t) (ds->length * f.samplebytes);
     ds->opencount = 1;
     ds->data.sndfile.filename = g_strdup(filename);
     ds->data.sndfile.handle = s;
     ds->data.sndfile.pos = 0;
     /* Libsndfile 1.2.2 can't read from a position inside the last block of an
      * SDS file. SD2 files can't be used after opening either, since their
      * format is in a second file. */
     if ((info.format&SF_FORMAT_TYPEMASK) == SF_FORMAT_SDS ||
	 (info.format&SF_FORMAT_TYPEMASK) == SF_FORMAT_SD2) info.seekable = 0;
     /* Handle seekable chunks */
     if (info.seekable) {
	  wrong = sndfile_length_wrong(s,&info);
	  datasource_close(ds);
	  if (!wrong) {
	       s = mpeg ?
		    mpeg_open_whole(filename,&info.frames,&feed) : NULL;
	       if (s == NULL) return chunk_new_from_datasource(ds);
	       ds->opencount = 1;
	       ds->data.sndfile.handle = s;
	       ds->length = SF_COUNT_MAX / f.samplebytes;
	       ds->bytes = ds->length * f.samplebytes;
	  } else if (datasource_open(ds)) {
	       /* A failed seek can leave the handle unusable, so it was
		* reopened */
	       object_sink(ds);
	       return NULL;
	  }
     }
     /* Chunk is not seekable or the length is unknown, we must dump it into a
      * tempfile. */
     /* puts("Non-native format!!"); */
     ds->data.sndfile.loading = TRUE;
     ds->data.sndfile.estimated = estimated;
     tmp = tempfile_init(&f,FALSE);
     status_bar_begin_progress(bar,info.frames,NULL);
     /* Read whole SDS blocks (30, 40 or 60 samples), see above. Libsndfile
      * 1.2.2 drops everything it has decoded in a call that ends with an error,
      * so read no more than one MPEG frame (384, 576 or 1152 samples). */
     rawbuf_size = f.samplesize * f.channels * (mpeg ? 192 : 960);
     rawbuf = g_malloc(rawbuf_size);

     while (ds->data.sndfile.pos < ds->length) {

	  st = datasource_read_array(ds,ds->data.sndfile.pos,rawbuf_size,
				     rawbuf, dither_mode, NULL);
	  /* The length was too long by a multiple of the buffer size */
	  if (st == 0 && ds->length > 0 &&
	      ds->data.sndfile.pos == ds->length) break;

	  if (st == 0 || tempfile_write(tmp,rawbuf,st) || 
	      status_bar_progress(bar, st/f.samplebytes)) {
	       datasource_close(ds);
	       object_sink(ds);
	       if (feed.thread) mpeg_feed_end(&feed,filename);
	       tempfile_abort(tmp);
	       g_free(rawbuf);
	       status_bar_end_progress(bar);
	       return NULL;
	  }	  
     }
     g_free(rawbuf);
     length = ds->length;
     datasource_close(ds);
     object_sink(ds);
     status_bar_end_progress(bar);
     if (feed.thread && mpeg_feed_end(&feed,filename)) {
	  tempfile_abort(tmp);
	  return NULL;
     }
     if (mpeg) mpeg_check_rest(filename,0,length+MPEG_REMOVED);
     return tempfile_finished(tmp);
}

static gboolean find_nearest_sndfile_format(Dataformat *fmt, int format, 
					    SF_INFO *info, gchar *filename)
{
  int suggestions[] = { SF_FORMAT_PCM_U8, SF_FORMAT_PCM_S8, SF_FORMAT_PCM_16,
			   SF_FORMAT_PCM_24, SF_FORMAT_PCM_32, SF_FORMAT_FLOAT,
                           SF_FORMAT_DOUBLE };
     int i,j,k,first;
     SF_FORMAT_INFO sfi;
     gboolean unsafe;
     gchar *c;
     info->samplerate = fmt->samplerate;
     info->channels = fmt->channels;
     /* Libsndfile 1.2.2 accepts these in sf_format_check(), but it crashes
      * when it writes Vorbis with more than 200000 Hz. XI files always get
      * 44100 Hz and WVE files 8000 Hz. SVX (.iff) and MPC2K files have 16 bits
      * for the sample rate, so a higher rate wraps around. */
     if ((format == SF_FORMAT_OGG && fmt->samplerate > 200000) ||
	 (format == SF_FORMAT_XI && fmt->samplerate != 44100) ||
	 (format == SF_FORMAT_WVE && fmt->samplerate != 8000) ||
	 ((format == SF_FORMAT_SVX || format == SF_FORMAT_MPC2K) &&
	  fmt->samplerate > 65535)) {
	  c = g_strdup_printf(_("This file format can't store the sample rate "
				"%u Hz."),fmt->samplerate);
	  user_error(c);
	  g_free(c);
	  return TRUE;
     }
     /* Try suggestions first... */
     if (fmt->type == DATAFORMAT_PCM) {
	  i = fmt->samplesize;
	  if (fmt->packing != 0) i--;
	  if (i == 1) i--;
     } else if (fmt->samplesize == sizeof(float)) 
	  i = 5;
     else
	  i = 6;
     first = i;
     for (; i<ARRAY_LENGTH(suggestions); i++) {
	  info->format = format | suggestions[i];
	  if (sf_format_check(info)) return FALSE;
     }
     /* Then the left out suggestions, before any lossy format. This skips
      * SF_FORMAT_PCM_32 for a float, since libsndfile 1.2.2 turns the sample
      * 1.0 into the lowest negative value there. */
     for (i=MIN((int)fmt->samplesize,first)-1; i>=0; i--) {
	  info->format = format | suggestions[i];
	  if (sf_format_check(info)) return FALSE;
     }
     /* Libsndfile 1.2.2 accepts these in sf_format_check(), but it crashes
      * when it writes Vorbis with more than 255 channels. It can't write MPEG
      * layer I and II, and a full disk goes unnoticed with layer III. */
     unsafe = (format == SF_FORMAT_MPEG ||
	       (format == SF_FORMAT_OGG && fmt->channels > 255));
     /* Finally try the formats that were not in the suggestion array... */
     sf_command(NULL, SFC_GET_FORMAT_SUBTYPE_COUNT, &i, sizeof(int));
     for (j=0; j<i && !unsafe; j++) {
	  sfi.format = j;
	  if (sf_command(NULL, SFC_GET_FORMAT_SUBTYPE, &sfi, sizeof(sfi)))
	       continue;
	  for (k=0; k<ARRAY_LENGTH(suggestions); k++)
	       if ((sfi.format & SF_FORMAT_SUBMASK) == suggestions[k])
		    break;
	  if (k<ARRAY_LENGTH(suggestions)) continue;
	  info->format = (sfi.format&SF_FORMAT_SUBMASK) | format;
	  if (sf_format_check(info)) return FALSE;
     }
     user_error(_("Invalid sample format or number of channels for this file"
		" format"));
     return TRUE;
     
}

/* Some formats only store a rounded sample rate. Finds out which one by writing
 * a file without samples. The formats that can't be read back without samples
 * (FLAC, SD2) store the exact rate. */
static int stored_samplerate(gchar *filename, SF_INFO *info)
{
     SF_INFO i = *info;
     SNDFILE *s = sf_open(filename, SFM_WRITE, &i);
     if (s) {
	  sf_close(s);
	  memset(&i,0,sizeof(i));
	  s = sf_open(filename, SFM_READ, &i);
	  if (s) sf_close(s);
	  unlink(filename);
     }
     return s ? i.samplerate : info->samplerate;
}

/* Libsndfile 1.2.2 doesn't clip by default, and SFC_SET_CLIPPING changes how the
 * other samples are rounded, so clip before writing. */
static off_t clip_for_sndfile(void *buf, guint count, gboolean single,
			      int format)
{
     int type = format & SF_FORMAT_TYPEMASK, sub = format & SF_FORMAT_SUBMASK;
     float *f = buf;
     double *d = buf;
     double x,y,min,max=1.0,scale=0x7FFF;
     off_t clipcount = 0;
     guint i;

     /* Vorbis is decoded to floating point and keeps values outside the range */
     if (sub == SF_FORMAT_FLOAT || sub == SF_FORMAT_DOUBLE ||
	 sub == SF_FORMAT_VORBIS) return 0;

     /* The lowest PCM value is a bit below -1.0 */
     if (sub == SF_FORMAT_PCM_24) scale = 0x7FFFFF;
     else if (sub == SF_FORMAT_PCM_32) scale = 0x7FFFFFFF;
     min = -(scale+1.0)/scale;
     if (single) min = (float)min;
     /* Libsndfile turns 1.0 into the lowest value in these (in PAF only for
      * single precision) */
     if (type == SF_FORMAT_SDS || type == SF_FORMAT_PAF)
	  max = single ? nextafterf(1.0,0.0) : nextafter(1.0,0.0);

     for (i=0; i<count; i++) {
	  x = single ? f[i] : d[i];
	  y = isnan(x) ? 0.0 : CLAMP(x,min,max);
	  if (y == x) continue;
	  if (single) f[i] = y;
	  else d[i] = y;
	  if (x != 1.0) clipcount++;
     }
     return clipcount;
}

static gboolean sndfile_save_main(Chunk *chunk, gchar *filename, 
				  int format, int dither_mode, StatusBar *bar,
				  gboolean *fatal)
{
     gchar *c;
     off_t i;
     guint n,j;
     SNDFILE *s;
     SF_INFO info = {};
     void *samplebuf;
     short *shortbuf;
     static const int silence[120];
     gboolean failed,unreadable;
     ChunkHandle *ch;
     off_t clipcount = 0;
     Dataformat fmt;
     Chunk *convchunk;
     sf_count_t wc;
     int rate;

     if (find_nearest_sndfile_format(&(chunk->format),format,&info,filename)) 
	  return -1;

     /* Ignore differences up to 0.1 percent */
     rate = stored_samplerate(filename,&info);
     if (ABS((gint64)rate - info.samplerate)*1000 > info.samplerate) {
	  c = g_strdup_printf(_("This file format can't store the sample rate "
				"%d Hz exactly. The file will have the sample "
				"rate %d Hz instead, which changes the speed. "
				"Do you want to save it anyway?"),
			      info.samplerate,rate);
	  i = user_message(c,UM_OKCANCEL);
	  g_free(c);
	  if (i != MR_OK) return -1;
     }
     
     s = sf_open(filename, SFM_WRITE, &info);
     if (!s) {
          g_autofree gchar *name = display_filename(filename);
          c = g_strdup_printf(_("Failed to open '%s'!"),name);
          user_error(c);
          g_free(c);
          return -1;
     }

     /* Decide on a format suitable for passing into one of the
      * sndfile_write functions (byte,short,int or float) */
     memcpy(&fmt,&(chunk->format),sizeof(fmt));
     fmt.bigendian = IS_BIGENDIAN;
     if (fmt.samplesize > 1) {
	  fmt.sign = TRUE;
	  if (fmt.samplesize == 3) {
	       fmt.samplesize = 4;
	       fmt.packing = 1;
	  }
	  if (fmt.packing == 2) fmt.packing=1;
	  fmt.samplebytes = fmt.samplesize * fmt.channels;
     }
     if (dataformat_samples_equal(&fmt,&(chunk->format))) {
	  convchunk = chunk;
	  g_object_ref(convchunk);
     } else {
	  convchunk = chunk_convert_sampletype(chunk, &fmt);
	  g_object_ref_sink(convchunk);
     }

     ch = chunk_open(convchunk);
     if (ch == NULL) {
	  g_object_unref(convchunk);
	  sf_close(s);
	  return -1;
     }

     samplebuf = g_malloc(fmt.samplebytes * 1024);
     shortbuf = g_new(short,fmt.channels * 1024);

     for (i=0; i<convchunk->length; i+=n) {
	  n = chunk_read_array(ch,i,1024*fmt.samplebytes,samplebuf,dither_mode,&clipcount);
	  if (!n) {
	       chunk_close(ch);
	       sf_close(s);
	       g_free(samplebuf);
	       g_free(shortbuf);
	       g_object_unref(convchunk);
	       *fatal = TRUE;
	       return -1;
	  }
	  n /= fmt.samplebytes;
	  if (fmt.type == DATAFORMAT_FLOAT) {
	       clipcount += clip_for_sndfile(samplebuf,n*fmt.channels,
					     fmt.samplesize == sizeof(float),
					     info.format);
	       if (fmt.samplesize == sizeof(float)) {
		    wc = sf_writef_float(s,samplebuf,n);
	       } else {
		    wc = sf_writef_double(s,samplebuf,n);
	       }
	  } else if (fmt.type == DATAFORMAT_PCM) {
	       if (fmt.samplesize == 1) {
		    /* Libsndfile has no function for 8-bit samples that converts
		     * them to the format of the file */
		    for (j=0; j<n*fmt.channels; j++)
			 shortbuf[j] = 256 * (fmt.sign ? 
					      ((gint8 *)samplebuf)[j] :
					      ((guint8 *)samplebuf)[j] - 128);
		    wc = sf_writef_short(s,shortbuf,n);
	       } else if (fmt.samplesize == 2) {
		    wc = sf_writef_short(s,samplebuf,n);
	       } else {
		    wc = sf_writef_int(s,samplebuf,n);
	       }
	  }

	  /* A full disk is only seen in sf_error() for SDS files */
	  if (wc != n || sf_error(s)) {
	       g_autofree gchar *name = display_filename(filename);
	       c = g_strdup_printf(_("Failed to write to '%s'!"),name);
	       user_error(c);
	       g_free(c);
	       chunk_close(ch);
	       sf_close(s);
	       g_free(samplebuf);
	       g_free(shortbuf);
	       g_object_unref(convchunk);
	       *fatal = TRUE;
	       return -1;  
	  }
	  if (status_bar_progress(bar, n*fmt.samplebytes)) {
	       chunk_close(ch);
	       sf_close(s);
	       g_free(samplebuf);
	       g_free(shortbuf);
	       xunlink(filename);
	       g_object_unref(convchunk);
	       return -1;
	  }
     }
     /* Libsndfile 1.2.2 loses samples in the last block of an SDS file if the
      * block isn't full, so fill it with silence. Blocks have 30, 40 or 60
      * samples. */
     if (format == SF_FORMAT_SDS && i%120 != 0)
	  sf_write_int(s,silence,120-i%120);
     /* It repeats old samples to fill the last block of a 24-bit PAF file, which
      * has 10 samples for each channel. */
     if (format == SF_FORMAT_PAF && i%10 != 0 &&
	 (info.format & SF_FORMAT_SUBMASK) == SF_FORMAT_PCM_24) {
	  memset(shortbuf,0,10*fmt.channels*sizeof(short));
	  sf_writef_short(s,shortbuf,10-i%10);
     }
     failed = (sf_error(s) != 0);
     chunk_close(ch);
     sf_close(s);
     g_free(samplebuf);
     g_object_unref(convchunk);

     /* Libsndfile doesn't report all errors when writing (a full disk with FLAC
      * for example), and it can't store 0 samples in all formats. A broken FLAC
      * file has an unknown length, which is reported as SF_COUNT_MAX. */
     memset(&info,0,sizeof(info));
     s = sf_open(filename, SFM_READ, &info);
     /* Libsndfile 1.2.2 can't read 24-bit PAF files with 10 samples or less */
     unreadable = (s && format == SF_FORMAT_PAF && chunk->length > 0 &&
		   sf_readf_short(s,shortbuf,1) != 1);
     g_free(shortbuf);
     if (s) sf_close(s);
     if (!s || failed || info.frames < chunk->length ||
	 info.frames == SF_COUNT_MAX || unreadable) {
	  if (chunk->length == 0) {
	       user_error(_("This file format can't store a file without any "
			    "samples."));
	       return -1;
	  }
	  if (unreadable) {
	       user_error(_("This file format can't store a file with so few "
			    "samples."));
	       return -1;
	  }
	  g_autofree gchar *name = display_filename(filename);
	  c = g_strdup_printf(_("Failed to write to '%s'!"),name);
	  user_error(c);
	  g_free(c);
	  *fatal = TRUE;
	  return -1;
     }
     return clipwarn(clipcount,TRUE);

}

static gint sndfile_save(Chunk *chunk, gchar *filename, gpointer settings,
			 struct file_type *type, int dither_mode, 
			 StatusBar *bar, gboolean *fatal)
{
     return sndfile_save_main(chunk,filename,type->extra_data,dither_mode,
			      bar,fatal);
}

#endif

gboolean sndfile_ogg_supported(void)
{
#if defined(HAVE_LIBSNDFILE)
     setup_types();
     return sndfile_ogg_flag;
#else
     return FALSE;
#endif
}

/* OGG and MP3 */

static Chunk *run_decoder(gchar *filename, gchar *tempname, gchar **argv, 
			  gchar **envp, int dither_mode, StatusBar *bar)
{
     GError *err = NULL;
     Chunk *r=NULL;
     Datasource *ds;
     pid_t p,q;
     gboolean b;
     off_t o;     
     gulong us;
     /* Using oggdec in raw mode to decode to stdout, it seems there is no
      * way to determine the sample rate of the output, so we decode it to a
      * temporary wave file instead */
     if (!g_spawn_async(NULL,argv,envp,G_SPAWN_SEARCH_PATH | 
			G_SPAWN_DO_NOT_REAP_CHILD | 
			G_SPAWN_CHILD_INHERITS_STDIN,pipe_new_session,NULL,
			&p,&err)) {
	  console_message(err->message);
	  g_error_free(err);
	  return NULL;
     }
     b = um_use_gtk;
     um_use_gtk = FALSE;
     /* Estimate the output wav's size as 20 times the original's size or 64MB */
     o = errdlg_filesize(filename);
     if (o<0) o=64*1024*1024;
     else o *= 20;
     status_bar_begin_progress(bar,o,_("Decoding"));

     for (us=100; 1; us=MIN(us*2,PIPE_WAIT_US)) {
	  g_usleep(us);
	  /* See if the child has exited */
	  q = waitpid(p,NULL,WNOHANG);
	  if (q == p) break;
	  if (q == -1) {
	       console_perror("waitpid");
	       break;
	  }
	  /* See how large the file is */
	  o = file_exists(tempname) ? errdlg_filesize(tempname) : 0;
	  if (o > 0) o -= status_bar_get_progress(bar);
	  if (status_bar_progress(bar,MAX(o,0))) {
	       kill(-p,SIGKILL);
	       waitpid(p,NULL,0);
	       xunlink(tempname);
	       break;
	  }
     }
     um_use_gtk = b;
     if (file_exists(tempname)) {
	  r=wav_load(tempname,dither_mode,bar);
	  if (r != NULL) {
	       ds = ((DataPart *)(r->parts->data))->ds;
	       if (ds->type == DATASOURCE_VIRTUAL) {
	            ds->type = DATASOURCE_TEMPFILE;
		    ds->data.virtual.can_link = TRUE;
	       }
	  }
     }
     status_bar_end_progress(bar);
     return r;
}

/* If the decoder made a file, wav_load has already shown the error */
static void check_decoded(gchar *filename, gchar *tempname, StatusBar *bar)
{
     g_autofree gchar *name = NULL,*c = NULL;
     if (file_exists(tempname) || status_bar_progress(bar,0)) return;
     name = display_filename(filename);
     c = g_strdup_printf(_("Failed to open '%s'!"),name);
     user_error(c);
}

static Chunk *ogg_load(gchar *filename, int dither_mode, StatusBar *bar)
{
     gchar *tempname = get_temp_filename(0);
     gchar *argv[] = { "oggdec", "--quiet", "-o", tempname, filename, NULL };
     Chunk *c;
     c = run_decoder(filename,tempname,argv,NULL,dither_mode,bar);
     if (c == NULL) check_decoded(filename,tempname,bar);
     g_free(tempname);
     return c;
}

/* Returns the chunk in a format that lame and oggenc can read: little-endian
 * PCM, which is unsigned with 8 bits and signed with more. Free it with
 * g_object_unref. */
static Chunk *convert_for_encoder(Chunk *chunk, guint max_samplesize)
{
     Dataformat fmt = chunk->format;
     if (fmt.type == DATAFORMAT_FLOAT || fmt.packing != 0 || 
	 fmt.samplesize > max_samplesize)
	  fmt.samplesize = max_samplesize;
     fmt.type = DATAFORMAT_PCM;
     fmt.packing = 0;
     fmt.sign = (fmt.samplesize > 1);
     fmt.bigendian = FALSE;
     fmt.samplebytes = fmt.samplesize * fmt.channels;
     /* A chunk with 8 bits can be marked as big-endian. The clone isn't. */
     return g_object_ref_sink(dataformat_samples_equal(&fmt,&(chunk->format)) ?
			      chunk_clone_df(chunk,&fmt) :
			      chunk_convert_sampletype(chunk,&fmt));
}

static gboolean ogg_save(Chunk *chunk, gchar *filename, gpointer settings,
			 struct file_type *type,
			 int dither_mode, StatusBar *bar, gboolean *fatal)
{
     Chunk *x;
     gchar *c,**envp;
     gboolean b;
     off_t clipcount = 0;
     xunlink(filename);
     /* Oggenc 1.4.3 can't read more than 24 bits. It gives a warning for 24 bits,
      * but reads them correctly. */
     x = convert_for_encoder(chunk,3);
     c = g_strdup_printf("oggenc --raw -B %d -C %d -R %d --raw-endianness 0 "
			 "--quiet -o \"$OUTFILE\" -", 
			 x->format.samplesize*8, 
			 x->format.channels, x->format.samplerate);
     envp = g_environ_setenv(g_get_environ(),"OUTFILE",filename,TRUE);
     b = pipe_dialog_send_chunk(x,c,envp,FALSE,dither_mode,bar,&clipcount);
     g_strfreev(envp);
     g_free(c);     
     g_object_unref(x);
     if (b || !file_exists(filename)) {
	  *fatal = TRUE;
	  return -1;
     }
     return clipwarn(clipcount,TRUE);
}

static Chunk *mp3_load(gchar *filename, int dither_mode, StatusBar *bar)
{
     gchar *tempname = get_temp_filename(0);
     gchar *argv[] = { "lame", "--decode", filename, tempname, NULL };
     Chunk *c;
     c = run_decoder(filename,tempname,argv,NULL,dither_mode,bar);
     if (c != NULL) mpeg_check_rest(filename,0,c->length+MPEG_REMOVED);
     else check_decoded(filename,tempname,bar);
     g_free(tempname);
     return c;
}

static gint mp3_save(Chunk *chunk, gchar *filename, gpointer settings,
		     struct file_type *type,
		     int dither_mode, StatusBar *bar, gboolean *fatal)
{
     Chunk *x;
     gchar **envp;
     gboolean b;
     off_t clipcount = 0;
     xunlink(filename);
     envp = g_environ_setenv(g_get_environ(),"OUTFILE",filename,TRUE);
     envp = g_environ_setenv(envp,"LAMEFLAGS",(settings == NULL) ? 
			     "--preset standard" : (gchar *)settings,TRUE);
     x = convert_for_encoder(chunk,4);
     b = pipe_dialog_send_chunk(x,"lame --silent $LAMEFLAGS - \"$OUTFILE\"",
				envp,TRUE,dither_mode,bar,&clipcount);
     g_object_unref(x);
     g_strfreev(envp);
     if (b || !file_exists(filename)) {
	  *fatal = TRUE;
	  return -1;
     }
     return clipwarn(clipcount,TRUE);
}


/* Mplayer */

static Chunk *try_mplayer(gchar *filename, int dither_mode, StatusBar *bar)
{
     gchar **envp;
     char *tempname;
     Chunk *x;
     char *argv[] = { "sh", "-c", 
		      "mplayer -quiet -noconsolecontrols "
		      "-ao \"pcm:file=$OUTFILE\" -vc dummy -vo null "
		      "\"$INFILE\"", NULL };
     if (!program_exists("mplayer")) return NULL;
     tempname = get_temp_filename(0);
     envp = g_environ_setenv(g_get_environ(),"OUTFILE",tempname,TRUE);
     envp = g_environ_setenv(envp,"INFILE",filename,TRUE);
     x = run_decoder(filename,tempname,argv,envp,dither_mode,bar);
     g_strfreev(envp);
     g_free(tempname);
     
     return x;
     
}
