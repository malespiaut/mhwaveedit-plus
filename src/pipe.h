/*
 * Copyright (C) 2002 2003 2004 2006, Magnus Hjorth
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


/* Functions for running a command and exchanging data with it through pipes. */

#ifndef PIPE_H_INCLUDED
#define PIPE_H_INCLUDED

#include "chunk.h"
#include "coreui.h"

/* Longest wait between two checks for Cancel while a command runs */
#define PIPE_WAIT_US 10000

/* Child setup function for g_spawn_*. Makes kill(-pid,...) reach the programs
 * that the command has started as well. */
void pipe_new_session(gpointer unused);

/* Runs the command with /bin/sh. If envp is NULL, it gets our environment. */
gpointer pipe_dialog_open_pipe(gchar *command, gchar **envp, int *fds, 
			       gboolean open_out);
gboolean pipe_dialog_error_check(gpointer handle);
/* Returns TRUE if the command failed */
gboolean pipe_dialog_close(gpointer handle);
void pipe_dialog_close_input(gpointer handle);
/* Stops the command. The handle must still be closed. */
void pipe_dialog_kill(gpointer handle);
/* Closes the handle, and kills what is still running of the command after at most
 * 0.1 s */
void pipe_dialog_stop(gpointer handle);

Chunk *pipe_dialog_pipe_chunk(Chunk *chunk, gchar *command, gboolean sendwav, 
			      int dither_mode, StatusBar *bar, 
			      off_t *clipcount);
gboolean pipe_dialog_send_chunk(Chunk *chunk, gchar *command, gchar **envp,
				gboolean sendwav, int dither_mode, 
				StatusBar *bar, off_t *clipcount);

#endif
