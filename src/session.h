/*
 * Copyright (C) 2006, Magnus Hjorth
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


#ifndef SESSION_H_INCLUDED
#define SESSION_H_INCLUDED

#include <time.h>
#include <sys/types.h>
#include <glib.h>
#include "datasource.h"
#include "chunk.h"
#include "document.h"

/* Session states */
#define SESSION_RUNNING 0   /* Currently running in another process */
#define SESSION_SUSPENDED 1 /* The desktop session ended (session_suspend) */
#define SESSION_CRASHED 2   /* Crash - session file there but process no 
			     * longer existing */
#define SESSION_LEFTOVER 3  /* Temporary files found, but no session file */
#define SESSION_OLD 4       /* Temporary files from version <1.4.8 found */ 
#define SESSION_UNKNOWN 5   /* Session either still running or crashed */

struct session {
     int id;
     int pid;
     int state;
     off_t size;     
     time_t date;
     gchar *logfile;
     GList *datafiles;	   /* Temporary files to open one by one */
     GList *otherfiles;	   /* Temporary files that only the description uses, or 
			    * nothing any more */
     gchar *description;   /* Contents of the session file, or NULL */
     gboolean damaged;	   /* The session file can't be used */
     guint documents;	   /* Number of documents in the description */
     int lock;		   /* File descriptor (see session_claim) */
};

/* Set up session handling system. */
void session_init(void);

gint session_get_id(void);

/* Earlier sessions (struct session *) found by session_init */
extern GList *session_list;

/* The names of the unsaved documents in the session file. Free with g_strfreev. */
gchar **session_get_names(struct session *s);

/* Removes an earlier session and its files. Returns TRUE on failure */
gboolean session_delete(struct session *s);

/* Opens the documents of an earlier session. The caller must show those in docs,
 * open the files in s->datafiles one by one and call session_free. Returns TRUE
 * on failure. */
gboolean session_recover(struct session *s, GList **docs);

/* Forgets an earlier session, but doesn't remove any files */
void session_free(struct session *s);

/* Called periodically from main loop */
void session_work(void);

/* TRUE if there are documents that closing asks to save */
gboolean session_unsaved(void);

/* If session_unsaved(), keeps the session and all temporary files for the next 
 * start. The documents must be freed and the program must exit afterwards. */
void session_suspend(void);

/* Remove all data for this session */
void session_quit(void);

/* Writes the unsaved documents to the session file. Must be called when a document
 * or the name of a file it uses has changed. Can be called from any thread. */
void session_update(void);

#endif
