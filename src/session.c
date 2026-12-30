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
#include <unistd.h>

#include "session.h"
#include "efile.h"
#include "coreui.h"
#include "tempfile.h"
#include "gettext.h"
#include "util.h"

static int current_id = 0;
static EFILE *current_file;
GList *session_list = NULL;
/* static EFILE *current_session = NULL; */

static gint session_compare_func(gconstpointer a, gconstpointer b)
{
     struct session *as = (struct session *)a, *bs = (struct session *)b;
     return (as->date > bs->date)?1:0;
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
     gboolean b;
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

	  s = g_malloc(sizeof(*s));
	  s->id = k;
	  if (k > highest_id) highest_id = k;
	  s->pid = j;
	  s->datafiles = NULL;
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

	  session_list = g_list_append(session_list, s);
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
		    if ((j>2 && m==s->id) || 
			(j<3 && s->pid == k && s->state==SESSION_OLD))
			 break;
	       }
	       /* Create new session */
	       if (list == NULL) {
		    s = g_malloc0(sizeof(*s));
		    s->pid = k;
		    if (j>2) {
			 s->state = SESSION_LEFTOVER;
			 s->id = m;
		    } else {
			 s->state = SESSION_OLD;
			 s->id = ++highest_id;			 
		    }
		    session_list = g_list_append(session_list, s);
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

     /* Remove empty sessions unless the session was suspended by user */
     for (list=session_list; list!=NULL; list=list2) {
	  s = (struct session *) list->data;
	  list2 = list->next;
	  if (s->state != SESSION_SUSPENDED && s->datafiles == NULL) {
	       if (s->logfile != NULL) {
		    xunlink(s->logfile);
		    g_free(s->logfile);
	       }
	       session_list = g_list_remove(session_list, s);
	       g_free(s);
	       if (session_list == NULL) break;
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

     c = g_strdup_printf("%s/mhwaveedit-session-%d-%d-r",session_dir,
			 (int)getpid(),current_id);

     b = report_write_errors;
     report_write_errors = FALSE;

     current_file = e_fopen(c,EFILE_WRITE);
     if (current_file == NULL)
	  console_perror(_("Could not create session file"));

     report_write_errors = b;
     g_free(c);
}

gint session_get_id(void)
{
     return current_id;
}

gboolean session_delete(struct session *s)
{
     GList *l;
     gchar *fn;
     gboolean b;

     for (l=s->datafiles; l!=NULL; l=l->next) {
	  fn = (gchar *)l->data;
	  b = xunlink(fn);
	  if (b) return TRUE;
     }
     /* Remove the session. */
     g_list_foreach(s->datafiles, (GFunc)g_free, NULL);
     g_list_free(s->datafiles);
     g_free(s->logfile);
     session_list = g_list_remove(session_list, s);
     g_free(s);
     
     return FALSE;
}

void session_quit(void)
{
     if (current_file != NULL)
	  e_fclose_remove(current_file);
     remove_private_directories();
}
