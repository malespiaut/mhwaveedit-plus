/*
 * Copyright (C) 2002 2003 2004 2005 2006 2011, Magnus Hjorth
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "efile.h"
#include "coreui.h"
#include "gettext.h"

_Thread_local gboolean report_write_errors = TRUE;

static _Thread_local guint hold_count = 0;
static _Thread_local GSList *held_errors = NULL;

void efile_hold_errors(void)
{
     hold_count++;
}

void efile_release_errors(void)
{
     GSList *l,*m;
     if (--hold_count > 0) return;
     /* user_error may run the main loop, which can come back here */
     l = held_errors;
     held_errors = NULL;
     for (m=l; m!=NULL; m=m->next) user_error(m->data);
     g_slist_free_full(l,g_free);
}

void efile_error(gchar *message)
{
     if (hold_count > 0)
	  held_errors = g_slist_append(held_errors,g_strdup(message));
     else
	  user_error(message);
}

gchar *display_filename(gchar *filename)
{
     int i = errno;
     gchar *c = g_filename_display_name(filename);
     errno = i;
     return c;
}

int xopen(char *filename, int flags, int mode)
{
     int fd;
     gchar *c;
     fd = open(filename,flags,mode);
     if (fd == -1) {
	  if (report_write_errors || mode==EFILE_READ) {
	       g_autofree gchar *name = display_filename(filename);
	       c = g_strdup_printf(_("Could not open %s: %s"),name,
				   strerror(errno));
	       efile_error(c);
	       g_free(c);
	  } else if (errno != ENOSPC) {
	       g_autofree gchar *name = display_filename(filename);
	       c = g_strdup_printf(_("Warning: Unexpected error: %s"),name);
	       user_perror(c);
	       g_free(c);
	  }
     }     
     return fd;
}


EFILE *e_fopen(char *filename, int mode)
{
     int fd,flag;
     switch (mode) {
     case EFILE_READ:   flag = O_RDONLY; break;
     case EFILE_WRITE:  flag = O_WRONLY | O_CREAT | O_TRUNC; break;
     case EFILE_APPEND: flag = O_WRONLY | O_CREAT | O_APPEND; break;	
     default: g_assert_not_reached(); return NULL;
     }
     fd = xopen(filename,flag,0666);
     if (fd == -1) return NULL;
     return e_fopen_fd(fd,filename);
}

EFILE *e_fopen_fd(int fd, gchar *virtual_filename)
{
     EFILE *e;
     e = g_malloc(sizeof(*e));
     e->fd = fd;
     e->filename = g_strdup(virtual_filename);
     return e;
}

gboolean e_fclose(EFILE *f)
{
     gchar *c;
     gboolean b=FALSE;
     if (close(f->fd) != 0) {
	  g_autofree gchar *name = display_filename(f->filename);
	  c = g_strdup_printf(_("Error closing %s: %s"), name, strerror(errno));
	  efile_error(c);
	  g_free(c);
	  b = TRUE;
     }
     g_free(f->filename);
     g_free(f);
     return b;
}

gboolean e_fclose_remove(EFILE *f)
{
     gchar *c;
     gboolean b=FALSE;
     if (close(f->fd) != 0) {
	  g_autofree gchar *name = display_filename(f->filename);
	  c = g_strdup_printf(_("Error closing %s: %s"), name, strerror(errno));
	  efile_error(c);	  
	  g_free(c);
	  b=TRUE;
     }
     if (xunlink(f->filename)) b=TRUE;
     g_free(f->filename);
     g_free(f);
     return b;
}

gboolean e_fseek(EFILE *stream, off_t offset, int whence)
{
     char *c;
     if (lseek(stream->fd,offset,whence) == (off_t)-1) {
	  g_autofree gchar *name = display_filename(stream->filename);
	  c = g_strdup_printf(_("Could not seek in %s: %s"),name,
			      strerror(errno));
	  efile_error(c);
	  g_free(c);
	  return TRUE;
     }
     return FALSE;
}

gssize e_fread_upto(void *data, size_t size, EFILE *stream)
{
     char *c;
     gssize r = 0;
     ssize_t i;
     while (size > 0) {
	  i = read(stream->fd, (void *)(((char *)data)+r), size);
	  if (i == 0) return r;
	  if (i < 0) {
	       if (errno == EINTR) continue;
	       g_autofree gchar *name = display_filename(stream->filename);
	       c = g_strdup_printf(_("Could not read from %s: %s"),
				   name,strerror(errno));
	       efile_error(c);
	       g_free(c);
	       return -1;
	  }
	  r += i;
	  size -= i;	  
     }
     return r;     
}

gboolean e_fread(void *data, size_t size, EFILE *stream)
{
     gssize i;
     gchar *c;
     i = e_fread_upto(data,size,stream);
     if (i < 0 || (size_t)i < size) {
	  if (i >= 0) {
	       g_autofree gchar *name = display_filename(stream->filename);
	       c = g_strdup_printf(_("Unexpected end of file reading from %s"),
				   name);
	       efile_error(c);
	       g_free(c);
	  }
	  return TRUE;
     }
     return FALSE;
}

gboolean e_fwrite(void *data, size_t size, EFILE *stream)
{
     char *c;
     size_t w = 0;
     ssize_t i;
     while (size > 0) {
	  i = write(stream->fd, (void *)(((char *)data)+w), size);
	  if (i == 0) {
	       g_autofree gchar *name = display_filename(stream->filename);
	       c = g_strdup_printf(_("Unable to write data to %s"),name);
	       efile_error(c);
	       g_free(c);
	       return TRUE;
	  }
	  if (i < 0) {
	       if (errno == EINTR) continue;
	       g_autofree gchar *name = display_filename(stream->filename);
	       c = g_strdup_printf(_("Could not write to %s: %s"),
				   name,strerror(errno));
	       efile_error(c);
	       g_free(c);
	       return TRUE;
	  }
	  w += i;
	  size -= i;	  
     }
     return FALSE;
}

gboolean e_fwrite0(size_t size, EFILE *stream)
{
     char buf[4096];
     size_t s;
     memset(buf,0,sizeof(buf));
     while (size>0) {
	  s = MIN(size,sizeof(buf));
	  if (e_fwrite(buf,s,stream)) return TRUE;
	  size -= s;
     }
     return FALSE;
}

gboolean e_fread_bswap(void *data, size_t size, EFILE *stream)
{
     size_t i;
     gchar c;
     if (e_fread(data,size,stream)) return TRUE;
     i=0;
     size--;
     while (i<size) {
	  c = ((gchar *)data)[i];
	  ((gchar *)data)[i] = ((gchar *)data)[size];
	  ((gchar *)data)[size] = c;
	  i++;
	  size--;	  
     }
     return FALSE;
}

gboolean e_fwrite_bswap(void *data, size_t size, EFILE *stream)
{
     g_autofree gchar *buf = g_malloc(size);
     size_t i;
     for (i=0; i<size; i++) buf[i]=((gchar *)data)[size-(1+i)];
     return e_fwrite(buf,size,stream);
}

off_t e_ftell(EFILE *stream)
{
     off_t l;
     char *c;
     l = lseek(stream->fd, 0, SEEK_CUR);
     if (l == -1) {
	  g_autofree gchar *name = display_filename(stream->filename);
	  c = g_strdup_printf(_("Could not get file position in %s: %s"),
			      name, strerror(errno));
	  efile_error(c);
	  g_free(c);
     }
     return l;
}

gboolean is_same_file(char *filename1, char *filename2)
{
     struct stat s1, s2;

     if (!strcmp(filename1,filename2)) return TRUE;
     if (stat(filename1,&s1)) {
	  if (errno == ENOENT) return FALSE;
	  else return TRUE;
     }
     if (stat(filename2,&s2)) {
	  if (errno == ENOENT) return FALSE;
	  else return TRUE;
     }
     return (s1.st_dev==s2.st_dev && s1.st_ino==s2.st_ino);
}

void cleanup_filename(gchar *fn)
{
     gchar *c;
     while (1) {
	  c = strstr(fn,"//");
	  if (c == NULL) return;
	  while (*c != 0) { c[0]=c[1]; c++; }
     }     
}

gboolean e_copydata(EFILE *from, EFILE *to, off_t bytes)
{
     off_t count;
     size_t rest;
     guint8 buf[4096];
     count = bytes / sizeof(buf);
     rest = bytes % sizeof(buf);
     for (; count>0; count--)
	  if (e_fread(buf,sizeof(buf),from) ||
	      e_fwrite(buf,sizeof(buf),to)) return TRUE;
     if (rest>0) 
	  return (e_fread(buf,rest,from) || 
		  e_fwrite(buf,rest,to));
     else
	  return FALSE;
}

off_t errdlg_filesize(gchar *filename)
{
     EFILE *f;
     off_t r;
     
     f = e_fopen(filename,EFILE_READ);
     if (f == NULL) return -1;
     if (e_fseek(f,0,SEEK_END)) { e_fclose(f); return -1; }
     r = e_ftell(f);
     e_fclose(f);
     return r;
}

gboolean errdlg_copyfile(gchar *from, gchar *to)
{
     off_t l;
     EFILE *in, *out;
     gboolean b;
     l = errdlg_filesize ( from );
     if ( l == -1 ) return TRUE;
     in = e_fopen(from,EFILE_READ);
     if (!in) return TRUE;
     out = e_fopen(to,EFILE_WRITE);
     if (!out) { e_fclose(in); return TRUE; }
     b = e_copydata(in,out,l);
     e_fclose(in);
     if (b) e_fclose_remove(out);
     else if (e_fclose(out)) {
	  xunlink(to);
	  b = TRUE;
     }
     return b;
}

gboolean file_exists(char *filename)
{
     int i;
     struct stat ss;
     i = stat(filename,&ss);
     if (i && errno==ENOENT) return FALSE;
     return TRUE;
}

gboolean program_exists(char *progname)
{
     gchar *c,*d,*e,*pos;
     c = getenv("PATH");
     if (c == NULL) c="/bin:/usr/bin";
     c = g_strdup(c);
     for (d=strtok_r(c,":",&pos); d!=NULL; d=strtok_r(NULL,":",&pos)) {
	  e = g_strdup_printf("%s/%s",d,progname);
	  if (file_exists(e)) {
	       g_free(e);
	       g_free(c);
	       return TRUE;
	  }
	  g_free(e);
     }
     g_free(c);
     return FALSE;
}

gboolean file_is_normal(char *filename)
{
     struct stat s;
     int i;
     i = stat(filename,&s);
     return (i==0 && S_ISREG(s.st_mode));
}

gboolean file_is_directory(char *filename)
{
     struct stat s;
     int i;
     i = stat(filename,&s);
     return (i==0 && S_ISDIR(s.st_mode));
}

/* Returns -1 at the end of the file, or -2 on error. */
static int e_fgetc(EFILE *stream)
{
     unsigned char c;
     ssize_t i;
     gchar *m;
     while (1) {
	  i = read(stream->fd,&c,1);
	  if (i == 0) return -1;
	  if (i == -1) {
	       if (errno == EINTR) continue;
	       g_autofree gchar *name = display_filename(stream->filename);
	       m = g_strdup_printf(_("Error reading from %s: %s"),
				   name,strerror(errno));
	       efile_error(m);
	       g_free(m);
	       return -2;
	  }
	  return (int)c;
     }
}

long int e_readline(gchar **line, size_t *size, EFILE *stream)
{
     size_t s = 0;
     int c;
     while (1) {
	  if (s == *size) {
	       *size = *size ? *size * 2 : 32;
	       *line = g_realloc(*line, *size);
	  }
	  c = e_fgetc(stream);
	  if (c == -2) return -1;
	  if (c==EOF || (c=='\n' && s>0)) { (*line)[s]=0; return s; }
	  if (c=='\n') return e_readline(line,size,stream);
	  (*line)[s] = (gchar)c;
	  s++;
     }
}

gboolean xunlink(gchar *filename)
{
     gchar *c;

     if (unlink(filename) == -1 && errno != ENOENT) {
	  g_autofree gchar *name = display_filename(filename);
	  c = g_strdup_printf(_("Could not remove '%s': %s"),name,
			      strerror(errno));
	  efile_error(c);
	  g_free(c);
	  return TRUE;
     }
     return FALSE;
}

gint xrename(gchar *oldname, gchar *newname, gboolean allow_copy)
{
     gchar *c;

     g_assert(strcmp(oldname,newname) != 0);

     if (rename(oldname,newname) == 0) return 0;
     if (errno == EXDEV) {
	  if (allow_copy) return errdlg_copyfile(oldname,newname)?1:0;
	  else return 2;
     } else {
	  g_autofree gchar *name = display_filename(oldname);
	  c = g_strdup_printf(_("Error creating link to '%s': %s"),name,
			      strerror(errno));
	  efile_error(c);
	  g_free(c);
	  return 1;
     }
}

gchar *make_filename_rooted(gchar *name)
{
     gchar *c,*d;
     if (name[0] == '/' || name[0] == 0) return g_strdup(name);
     c = g_get_current_dir();
     d = g_strdup_printf("%s/%s",c,name);
     g_free(c);
     cleanup_filename(d);
     return d;
}

gboolean fd_canwrite(int fd)
{
     fd_set set;
     struct timeval tv = {};
     int i;
     FD_ZERO(&set);
     FD_SET(fd,&set);
     i = select(fd+1,NULL,&set,NULL,&tv);
     if (i == 0) return FALSE;
     else return TRUE;
}

gboolean fd_canread(int fd)
{
     fd_set set;
     struct timeval tv = {};
     int i;
     FD_ZERO(&set);
     FD_SET(fd,&set);
     i = select(fd+1,&set,NULL,NULL,&tv);
     if (i == 0) return FALSE;
     else return TRUE;
}

gboolean e_fread_u16_xe(guint16 *data, EFILE *stream, gboolean be)
{
     unsigned char buf[2];
     guint16 i;
     if (e_fread(buf,2,stream)) return TRUE;
     if (be) { 
	  i=buf[0];
	  i<<=8; i|=buf[1];
     } else {
	  i=buf[1];
	  i<<=8; i|=buf[0];
     }
     *data = i;
     return FALSE;
}

gboolean e_fread_u32_xe(guint32 *data, EFILE *stream, gboolean be)
{
     unsigned char buf[4];
     guint32 i;
     if (e_fread(buf,4,stream)) return TRUE;
     if (be) {
	  i=buf[0];
	  i<<=8; i|=buf[1];
	  i<<=8; i|=buf[2];
	  i<<=8; i|=buf[3];
     } else {
	  i=buf[3];
	  i<<=8; i|=buf[2];
	  i<<=8; i|=buf[1];
	  i<<=8; i|=buf[0];
     }
     *data = i;
     return FALSE;
}
