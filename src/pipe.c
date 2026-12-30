/*
 * Copyright (C) 2002 2003 2004 2005 2006 2008 2010, Magnus Hjorth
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

#include <limits.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>

#include "pipe.h"
#include "efile.h"
#include "coreui.h"
#include "tempfile.h"
#include "gettext.h"

struct pipe_data {
     int fds[3];
     pid_t pid;
     gchar *command;
     gpointer error_log;
};

void pipe_new_session(gpointer unused)
{
     setsid();
}

gpointer pipe_dialog_open_pipe(gchar *command, gchar **envp, int *fds, 
			       gboolean open_out)
{
     struct pipe_data *pd;
     pid_t p;
     GError *err = NULL;
     /* The first one is the file, and the second is the name in messages */
     gchar *argv[] = { "/bin/sh", "sh", "-c", command, NULL };
     
     /* We want to handle broken pipes ourselves. GLib restores the default
      * action in the new process. */
     signal(SIGPIPE,SIG_IGN);

     fds[1] = 0;
     if (!g_spawn_async_with_pipes(NULL,argv,envp,G_SPAWN_FILE_AND_ARGV_ZERO |
				   G_SPAWN_DO_NOT_REAP_CHILD,
				   pipe_new_session,NULL,&p,
				   &fds[0],open_out ? &fds[1] : NULL,&fds[2],
				   &err)) {
	  user_error(err->message);
	  g_error_free(err);
	  return NULL;
     }

     pd = g_malloc(sizeof(*pd));
     memcpy(pd->fds,fds,sizeof(pd->fds));
     pd->pid = p;
     pd->error_log = NULL;
     pd->command = g_strdup(command);
     return (gpointer)pd;
}

static void close_pipes(struct pipe_data *pd)
{
     int i;
     for (i=0; i<3; i++) {
	  if (pd->fds[i] != 0) close(pd->fds[i]);
	  pd->fds[i] = 0;
     }
}

/* Doesn't collect the process, so pid stays valid */
static gboolean has_ended(struct pipe_data *pd)
{
     siginfo_t info = {};
     return waitid(P_PID,pd->pid,&info,WEXITED|WNOHANG|WNOWAIT) == -1 || 
	  info.si_pid != 0;
}

gboolean pipe_dialog_close(gpointer handle)
{
     int status;
     pid_t p;
     struct pipe_data *pd = (struct pipe_data *)handle;
     close_pipes(pd);
     do p = waitpid(pd->pid,&status,0); while (p == -1 && errno == EINTR);
     g_free(pd->command);
     g_free(pd);
     return (p == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0);
}

gboolean pipe_dialog_error_check(gpointer handle)
{
     struct pipe_data *pd = (struct pipe_data *)handle;
     fd_set set;
     int i;
     struct timeval tv = {};
     gchar c[512];
     FD_ZERO(&set);
     FD_SET(pd->fds[2],&set);
     i = select(pd->fds[2]+1,&set,NULL,NULL,&tv);
     if (i < 1) return FALSE;
     i = read(pd->fds[2],c,sizeof(c)-1);
     if (i <= 0) return FALSE;
     c[i] = 0;
     if (!pd->error_log) pd->error_log = create_error_window(pd->command);
     add_error_text(pd->error_log,c);
     return TRUE;
}

void pipe_dialog_close_input(gpointer handle)
{
     struct pipe_data *pd = (struct pipe_data *)handle;
     close(pd->fds[0]);
     pd->fds[0] = 0;
}

#define BZ 65536

void pipe_dialog_kill(gpointer handle)
{
     struct pipe_data *pd = (struct pipe_data *)handle;
     kill(-pd->pid,SIGKILL);
}

void pipe_dialog_stop(gpointer handle)
{
     struct pipe_data *pd = (struct pipe_data *)handle;
     int i;
     close_pipes(pd);
     for (i=0; i<10 && !has_ended(pd); i++) g_usleep(10000);
     /* Also when the shell has ended, because its programs may still run */
     pipe_dialog_kill(handle);
     pipe_dialog_close(handle);
}

/* Returns TRUE if the user has cancelled. This runs the main loop, so it only
 * looks now and then. */
static gboolean cancelled(StatusBar *bar, gint64 *next_check)
{
     if (g_get_monotonic_time() < *next_check) return FALSE;
     if (status_bar_progress(bar,0)) return TRUE;
     *next_check = g_get_monotonic_time() + PIPE_WAIT_US;
     return FALSE;
}

static Chunk *pipe_dialog_pipe_chunk_main(Chunk *chunk, gchar *command, 
					  gchar **envp, gboolean sendwav, 
					  gboolean do_read, StatusBar *bar, 
					  gboolean *sent_all, int dither_mode, 
					  off_t *clipcount)
{
     int fds[3],bs,bp,i;
     gboolean writing=TRUE,failed=FALSE,read_errors=TRUE;
     gboolean send_header = sendwav;
     off_t ui,read_bytes=0;
     gchar *inbuf=NULL,*outbuf,*c;
     ChunkHandle *ch=NULL;
     TempFile ct=0;
     fd_set rset,wset;
     struct timeval tv;
     gint64 next_check=0;
     gulong us;
     gpointer pipehandle;

     /*
     puts("---");
     puts(command);
     puts("///");
     */
     
     if (sent_all) *sent_all = FALSE;

     pipehandle = pipe_dialog_open_pipe(command, envp, fds, do_read);
     if (pipehandle == NULL) return NULL;

     /* Open chunk and create buffer */
     ch = chunk_open(chunk);
     if (!ch) {
	  pipe_dialog_stop(pipehandle);
	  return NULL;
     }
     if (do_read) {
	  ct = tempfile_init(&(chunk->format),FALSE);
	  if (!ct) {
	       chunk_close(ch);
	       pipe_dialog_stop(pipehandle);
	       return NULL;
	  }
     }
     status_bar_begin_progress(bar,ch->size,NULL);     
     if (do_read) inbuf = g_malloc(BZ);
     outbuf = g_malloc(BZ);
     ui = 0;
     bs = bp = 0;
     /* Read/write data... */
     /* If do_read is TRUE, this loop will keep running until the
      * child process closes it's standard output (=our data
      * input). Otherwise, the loop will keep running until all data has
      * been sent to the program */ 
     while (do_read || writing) {
	  /* Wait for IO */
	  FD_ZERO(&rset);
	  if (do_read) FD_SET(fds[1],&rset);
	  if (read_errors) FD_SET(fds[2],&rset);
	  FD_ZERO(&wset);
	  if (writing) FD_SET(fds[0],&wset);
	  /* printf("Waiting (writing=%d)\n",writing); */
	  tv = (struct timeval){ .tv_usec = PIPE_WAIT_US };
	  i = select(FD_SETSIZE,&rset,&wset,NULL,&tv);
	  /* printf("Wait finished.\n"); */
	  if (i == -1) {
	       if (errno == EINTR) continue;
	       goto errno_error_exit;
	  } 
	  
	  /* The progress is the amount of data sent, since nobody knows how much
	   * will come back. While nothing can be sent, it stands still. */
	  if (!(writing && FD_ISSET(fds[0],&wset)) && 
	      cancelled(bar,&next_check)) goto error_exit;

	  /* Read data from standard output */
	  if (FD_ISSET(fds[1],&rset)) {
	       /* printf("Reading from stdin..\n"); */
	       i = read(fds[1],inbuf,BZ);
	       /* printf("Read finished\n"); */
	       if (i == -1) { if (errno != EINTR) goto errno_error_exit; }
	       else if (i == 0) { break; }
	       else {
		    if (tempfile_write(ct,inbuf,i)) goto error_exit;
		    read_bytes += i;
	       }
	  }

	  /* Read data from standard error, until the program closes it */
	  if (FD_ISSET(fds[2],&rset))
	       read_errors = pipe_dialog_error_check(pipehandle);
	  

	  /* Send data to process's stdin */
	  if (writing && FD_ISSET(fds[0],&wset)) {
	       /* Make sure the buffer contains data */
	       if (bs == bp) {
		    if (send_header) {
			 /* FIXME: Broken for float on bigendian machines */
			 bs = get_wav_header(&(chunk->format),chunk->size,
					     outbuf);
			 bp = 0;
			 send_header = FALSE;
		    } else {
			 if (ui == chunk->length) { 
			      writing = FALSE; 
			      pipe_dialog_close_input(pipehandle);
			      continue; 
			 }
			 i = chunk_read_array(ch,ui,BZ,outbuf, dither_mode,
					      clipcount);
			 if (!i) goto error_exit;
			 bs = i;
			 bp = 0;
			 /* if (IS_BIGENDIAN && sendwav) 
			    byteswap(c,chunk->format.samplesize,bs); */
			 ui += i / chunk->format.samplebytes;
		    }
	       }
	       /* printf("Writing data...\n"); */
	       /* Write data */
#ifdef PIPE_BUF
	       i = write(fds[0],outbuf+bp,MIN(bs-bp,PIPE_BUF));
#else
	       i = write(fds[0],outbuf+bp,MIN(bs-bp,fpathconf(fds[0], _PC_PIPE_BUF)));
#endif
	       /* i = write(fds[0],outbuf+bp,1); */
	       /* printf("Finished writing.\n"); */
	       if (i == -1) {
		    /* Broken pipe - stop writing */
		    if (errno == EPIPE) { 
			 /* printf("Writing: Broken pipe.\n"); */
			 writing = FALSE; 
			 failed = TRUE;
			 continue; 
		    }
		    if (errno == EINTR) continue;
		    goto errno_error_exit;
	       } 
	       bp += i;
	       if (status_bar_progress(bar, i)) 
		    goto error_exit;
	  }
     }
     
     /* Check for any remaining data sent to standard error. If do_read is FALSE,
      * wait until it's closed. Without this, the program could lose its standard
      * error and fail while it is finishing the output file. */
     while (read_errors) {
	  if (cancelled(bar,&next_check)) goto error_exit;
	  FD_ZERO(&rset);
	  FD_SET(fds[2],&rset);
	  tv = (struct timeval){ .tv_usec = do_read ? 0 : PIPE_WAIT_US };
	  i = select(fds[2]+1,&rset,NULL,NULL,&tv);
	  if (i > 0) read_errors = pipe_dialog_error_check(pipehandle);
	  else if (i == 0 && do_read) break;
     }

     /* The program can go on after it has closed its output */
     close_pipes(pipehandle);
     for (us=100; !has_ended(pipehandle); us=MIN(us*2,PIPE_WAIT_US)) {
	  if (cancelled(bar,&next_check)) goto error_exit;
	  g_usleep(us);
     }
     
     /* Finish */
     g_free(inbuf);
     g_free(outbuf);
     chunk_close(ch);
     if (pipe_dialog_close(pipehandle)) failed = TRUE;
     status_bar_end_progress(bar);

     if (do_read && !read_bytes) {
	  user_error(_("Command failed without returning any data"));
	  tempfile_abort(ct);	       
	  return NULL;
     }

     if (sent_all) *sent_all = !failed;
     
     return do_read ? tempfile_finished(ct) : NULL;

errno_error_exit:
     c = g_strdup_printf(_("Error: %s"),strerror(errno));
     user_error(c);
     g_free(c);
error_exit:
     g_free(inbuf);
     g_free(outbuf);
     chunk_close(ch);
     if (do_read) tempfile_abort(ct);
     pipe_dialog_stop(pipehandle);
     status_bar_end_progress(bar);
     return NULL;
}

Chunk *pipe_dialog_pipe_chunk(Chunk *chunk, gchar *command, gboolean sendwav,
			      int dither_mode, StatusBar *bar, 
			      off_t *clipcount)
{
     return pipe_dialog_pipe_chunk_main(chunk,command,NULL,sendwav,TRUE,
					bar,NULL,dither_mode,clipcount);
}

gboolean pipe_dialog_send_chunk(Chunk *chunk, gchar *command, gchar **envp,
				gboolean sendwav, int dither_mode, 
				StatusBar *bar, off_t *clipcount)
{
     gboolean sent_all;
     pipe_dialog_pipe_chunk_main(chunk,command,envp,sendwav,FALSE,
				 bar,&sent_all,dither_mode,clipcount);
     return !sent_all;
}
