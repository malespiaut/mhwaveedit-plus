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

extern char **environ;

gpointer pipe_dialog_open_pipe(gchar *command, int *fds, gboolean open_out)
{
     int cmd_in[2]={},cmd_out[2]={},cmd_err[2]={};
     unsigned char syncbyte;
     struct pipe_data *pd;
     pid_t p;
     gchar *c;
     char *argv[4];
     int i;
     
     /* Create pipes */
     if (pipe(cmd_in)==-1 || (open_out && pipe(cmd_out)==-1) || 
	 pipe(cmd_err)==-1) {
	  c = g_strdup_printf(_("Could not create pipe: %s"),strerror(errno));
	  user_error(c);
	  g_free(c);
	  if (!cmd_in[0]) close(cmd_in[0]);
	  if (!cmd_in[1]) close(cmd_in[1]);
	  if (!cmd_out[0]) close(cmd_out[0]);
	  if (!cmd_out[1]) close(cmd_out[1]);
	  if (!cmd_err[0]) close(cmd_err[0]);
	  return NULL;
     }
     /* Fork */
     p = fork();

     if (p == -1) {
	  /* Error (parent process) */
	  c = g_strdup_printf(_("Error: fork: %s"),strerror(errno));
	  user_error(c);
	  g_free(c);
	  close(cmd_in[0]);
	  close(cmd_in[1]);
	  if (open_out) {
	       close(cmd_out[0]);
	       close(cmd_out[1]);
	  }
	  close(cmd_err[0]);
	  close(cmd_err[1]);
	  return NULL;
     } 

     if (p == 0) {
	  /* Child process */
	  /* Redirect streams */
	  /* puts("Child: redirecting streams"); */
	  /* i = dup(1); */
	  dup2(cmd_in[0],0); 
	  if (open_out)
	       dup2(cmd_out[1],1);
	  dup2(cmd_err[1],2);
	  /* Close the streams we don't use */
	  /* write(i,"Child: closing streams\n",23); */
	  close(cmd_in[0]);
	  close(cmd_in[1]);
	  if (open_out) {
	       close(cmd_out[0]);
	       close(cmd_out[1]);
	  }
	  close(cmd_err[0]);
	  close(cmd_err[1]);
	  /* Synchronize */
	  if (open_out) {
	       i = read(0,&syncbyte,1);
	       g_assert(i == 1 && syncbyte == 0xAB);
	       syncbyte = 0xCD;
	       i = write(1,&syncbyte,1);
	       g_assert(i == 1);
	  }
	  /* Execute subprocess */
	  argv[0] = "sh";
	  argv[1] = "-c";
	  argv[2] = command;
	  argv[3] = NULL;
	  /* write(i,"Child: execve!\n",15); */
	  fflush(stdout);
	  close_all_files();
	  if (execve("/bin/sh",argv,environ) == -1) {
	       console_perror("/bin/sh");
	  } else
	       console_message(_("Should not reach this point!"));
	  _exit(1);
     }	  

     /* Parent process */
     /* Close the streams we don't use. */
     close(cmd_in[0]);
     if (open_out)
	  close(cmd_out[1]);
     close(cmd_err[1]);
     
     /* synchronize to child */
     if (open_out) {
	  syncbyte = 0xAB;
	  i = write(cmd_in[1],&syncbyte,1);
	  g_assert(i == 1);
	  i = read(cmd_out[0],&syncbyte,1);
	  g_assert(i == 1 && syncbyte == 0xCD);
     }

     pd = g_malloc(sizeof(*pd));
     pd->fds[0] = fds[0] = cmd_in[1];
     pd->fds[1] = fds[1] = cmd_out[0];
     pd->fds[2] = fds[2] = cmd_err[0];
     pd->pid = p;
     pd->error_log = NULL;
     pd->command = g_strdup(command);
     return (gpointer)pd;
}

gboolean pipe_dialog_close(gpointer handle)
{
     int status;
     pid_t p;
     struct pipe_data *pd = (struct pipe_data *)handle;
     if (pd->fds[0] != 0) close(pd->fds[0]);
     if (pd->fds[1] != 0) close(pd->fds[1]);
     close(pd->fds[2]);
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
     kill(pd->pid,SIGKILL);
}

static Chunk *pipe_dialog_pipe_chunk_main(Chunk *chunk, gchar *command, 
					  gboolean sendwav, gboolean do_read, 
					  StatusBar *bar, gboolean *sent_all, 
					  int dither_mode, off_t *clipcount)
{
     int fds[3],bs,bp,i;
     gboolean writing=TRUE,failed=FALSE;
     gboolean send_header = sendwav;
     off_t ui,read_bytes=0;
     gchar *inbuf=NULL,*outbuf,*c;
     ChunkHandle *ch=NULL;
     TempFile ct=0;
     fd_set rset,wset;
     gpointer pipehandle;

     /*
     puts("---");
     puts(command);
     puts("///");
     */
     
     if (sent_all) *sent_all = FALSE;

     pipehandle = pipe_dialog_open_pipe(command, fds, do_read);
     if (pipehandle == NULL) return NULL;

     /* Open chunk and create buffer */
     ch = chunk_open(chunk);
     if (!ch) {
	  pipe_dialog_close(pipehandle);
	  return NULL;
     }
     if (do_read) {
	  ct = tempfile_init(&(chunk->format),FALSE);
	  if (!ct) {
	       chunk_close(ch);
	       pipe_dialog_close(pipehandle);
	       return NULL;
	  }
     }
     status_bar_begin_progress(bar,ch->size,NULL);     
     if (do_read) inbuf = g_malloc(BZ);
     outbuf = g_malloc(BZ);
     ui = 0;
     bs = bp = 0;
     /* We want to handle broken pipes ourselves. */
     signal(SIGPIPE,SIG_IGN);
     /* Read/write data... */
     /* If do_read is TRUE, this loop will keep running until the
      * child process closes it's standard output (=our data
      * input). Otherwise, the loop will keep running until all data has
      * been sent to the program */ 
     while (do_read || writing) {
	  /* Wait for IO */
	  FD_ZERO(&rset);
	  if (do_read) FD_SET(fds[1],&rset);
	  FD_SET(fds[2],&rset);
	  FD_ZERO(&wset);
	  if (writing) FD_SET(fds[0],&wset);
	  /* printf("Waiting (writing=%d)\n",writing); */
	  i = select(FD_SETSIZE,&rset,&wset,NULL,NULL);
	  /* printf("Wait finished.\n"); */
	  if (i == -1) {
	       if (errno == EINTR) continue;
	       goto errno_error_exit;
	  } 
	  
	  /* Read data from standard output */
	  if (FD_ISSET(fds[1],&rset)) {
	       /* printf("Reading from stdin..\n"); */
	       i = read(fds[1],inbuf,BZ);
	       /* printf("Read finished\n"); */
	       if (i == -1) { if (errno != EINTR) goto errno_error_exit; }
	       else if (i == 0) { break; }
	       else { if (tempfile_write(ct,inbuf,i)) goto error_exit; }
	       read_bytes += i;
	       continue;
	  }

	  /* Read data from standard error... */
	  if (FD_ISSET(fds[2],&rset))
	       pipe_dialog_error_check(pipehandle);
	  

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
     
     /* Without this, the program could lose its standard error and fail while
      * it is finishing the output file. */
     while (!do_read) {
	  FD_ZERO(&rset);
	  FD_SET(fds[2],&rset);
	  i = select(fds[2]+1,&rset,NULL,NULL,NULL);
	  if (i == -1 && errno == EINTR) continue;
	  if (!pipe_dialog_error_check(pipehandle)) break;
     }

     /* Check for any remaining data sent to standard error */
     while (pipe_dialog_error_check(pipehandle)) { }
     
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
     pipe_dialog_close(pipehandle);
     status_bar_end_progress(bar);
     return NULL;
}

Chunk *pipe_dialog_pipe_chunk(Chunk *chunk, gchar *command, gboolean sendwav,
			      int dither_mode, StatusBar *bar, 
			      off_t *clipcount)
{
     return pipe_dialog_pipe_chunk_main(chunk,command,sendwav,TRUE,
					bar,NULL,dither_mode,clipcount);
}

gboolean pipe_dialog_send_chunk(Chunk *chunk, gchar *command, gboolean sendwav,
				int dither_mode, StatusBar *bar,
				off_t *clipcount)
{
     gboolean sent_all;
     pipe_dialog_pipe_chunk_main(chunk,command,sendwav,FALSE,
				 bar,&sent_all,dither_mode,clipcount);
     return !sent_all;
}
