/*
 * Copyright (C) 2003 2004 2005 2006 2007 2009 2012, Magnus Hjorth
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
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>

#include "sox.h"
#include "efile.h"
#include "coreui.h"
#include "util.h"
#include "gettext.h"

gchar *supported_effects[] = { 
     "echo","echos","reverb","chorus","flanger","phaser",
     "compand","pitch","stretch",
     "dcshift","mask","reverse","earwax","vibro",
     "lowp","highp","band",
     "lowpass","highpass","bandpass","bandreject","filter",NULL 
};

gboolean sox_support_map[22] = { FALSE };
/* Major version * 100 + minor version */
int sox_version = 1404;

static gchar *samplesize_switch[] = { NULL,"-b","-w",NULL,"-l" };
static gchar *samplesize_switch_v13[] = { NULL,"-1","-2","-3","-4" };

void sox_dialog_format_string(gchar *buf, guint bufsize, Dataformat *fmt)
{
     g_assert(fmt->type == DATAFORMAT_PCM && fmt->samplesize != 3 && fmt->packing == 0);

     if (sox_version >= 1402)
	  g_snprintf(buf,bufsize,"-t raw -r %d -e %s -b %d -c %d",fmt->samplerate,
		     fmt->sign?"signed":"unsigned",(8 * fmt->samplesize),
		     fmt->channels);
     else if (sox_version >= 1300)
	  g_snprintf(buf,bufsize,"-t raw -r %d %s %s -c %d",fmt->samplerate,
		     fmt->sign?"-s":"-u",samplesize_switch_v13[fmt->samplesize],
		     fmt->channels);
     else
	  g_snprintf(buf,bufsize,"-t raw -r %d %s %s -c %d",fmt->samplerate,
		     fmt->sign?"-s":"-u",samplesize_switch[fmt->samplesize],
		     fmt->channels);
}

const gchar *sox_dialog_rate_effect(const gchar *name)
{
     /* SoX 14.4 removed "resample" and "polyphase" in favour of "rate" */
     return (sox_version < 1404) ? name : "rate";
}

/* Get the version number from the first line of the output from 'sox -h'.
 * Unknown versions are treated as version 14.4. */
static int parse_version(gchar *line)
{
     gchar *c;
     int major=0,minor=0;
     c = strstr(line,"Version ");
     if (c != NULL) sscanf(c+8,"%d.%d",&major,&minor);
     else {
	  c = strstr(line," v");
	  if (c != NULL) sscanf(c+2,"%d.%d",&major,&minor);
     }
     return (major > 0) ? major*100+minor : 1404;
}

gboolean sox_dialog_selftest(void)
{
     static struct { gchar *line; int version; } tests[] = {
	  { "sox: Version 12.18.2", 1218 },
	  { "sox: SoX Version 13.0.0", 1300 },
	  { "sox: SoX v14.0.1", 1400 },
	  { "sox:      SoX v14.4.2", 1404 },
	  { "sox:      SoX_ng v14.8.0.1", 1408 },
	  { "sox: something else", 1404 },
	  { "", 1404 }
     };
     guint i;
     int j;
     gboolean b = FALSE;
     for (i=0; i<ARRAY_LENGTH(tests); i++) {
	  j = parse_version(tests[i].line);
	  if (j != tests[i].version) {
	       printf("SoX version of '%s': expected %d, got %d\n",
		      tests[i].line,tests[i].version,j);
	       b = TRUE;
	  }
     }
     return b;
}

gboolean sox_detect(void)
{
     int fd[2],fd2[2],i,j,lb_pos=0;
     pid_t p;
     gchar *c,*d,**s;
     gchar linebuf[8192];
     gboolean *map;

     /* Run the command 'sox -h' and try to see which effects it
      * supports. */
     i = pipe(fd);
     j = pipe(fd2);
     if (i == -1 || j == -1) {
	  console_perror(_("Error creating pipe"));
	  if (i == 0) { close(fd[0]); close(fd[1]); }
	  if (j == 0) { close(fd2[0]); close(fd2[1]); }
	  return TRUE;
     }
     p = fork();
     if (p == -1) {
	  console_perror(_("Couldn't fork"));
	  close(fd[0]);
	  close(fd[1]);
	  close(fd2[0]);
	  close(fd2[1]);
	  return TRUE;
     }
     if (p == 0) {
	  /* Child process - run 'sox -h' and catch stdout/stderr output */
	  /* Put stdout descriptor in fd[0] */
	  fd[0] = fd2[1];
	  close_all_files_except(fd,2);
	  if (dup2(fd[0],1)==-1 || dup2(fd[1],2)==-1 || 
	      execlp("sox","sox","-h",NULL)==-1)
	       
	       printf(_("Error running 'sox -h': %s\n"),strerror(errno));
	  else 
	       puts(_("Should not reach this point"));
	  _exit(1);
     } else {
	  /* Parent process - read data */
	  close(fd[1]);
	  close(fd2[1]);
	  /* Put stdout descriptor in fd array */
	  fd[1] = fd2[0];
	  /* Read input */
	  j = 0;
	  while (lb_pos < sizeof(linebuf)-1 && j<2) {
	       i = read(fd[j],linebuf+lb_pos,sizeof(linebuf)-lb_pos-1);
	       if (i == 0) j++; /* Read from other descriptor */
	       if (i < 0) {
		    if (errno == EINTR) continue;
		    console_perror(_("Error reading sox output"));
		    return TRUE;
	       }
	       lb_pos += i;
	  }
	  linebuf[lb_pos] = 0;
	  if (lb_pos == 0) return TRUE;
	  /* printf("Sox output: %s\n",linebuf); */
	  /* Look at first line to see which SoX version it is */
	  c = strchr(linebuf,'\n');
	  *c = 0;
	  sox_version = parse_version(linebuf);
	  /* printf("SoX version %d detected\n",sox_version); */
	  *c = '\n';
	  /* Scan for available effects */
	  c = strstr(linebuf,"effect: ");
	  if (c == NULL) {
	       c = strstr(linebuf,"effects: ");
	       if (c == NULL) {
		    c = strstr(linebuf,"SUPPORTED EFFECTS: ");
	            if (c == NULL) {
			 c = strstr(linebuf,"\nEFFECTS: ");
			 if (c == NULL) {
			      console_message(_("Unable to detect supported "
						"SoX effects"));
			      return TRUE;
			 }
			 c += 10;
	       	    } else
		    c += 19;
		} else
		c += 9; 
	  } else
	    c += 8;

	  d = strchr(c,'\n');
	  if (d) *d=0;
	  for (d=strtok(c," "); d!=NULL; d=strtok(NULL," ")) {
	       /* printf("SoX supports effect '%s'\n",d); */
	       for (s=supported_effects,
			 map=sox_support_map; *s!=NULL && strcmp(*s,d); 
		    s++,map++) { /*Empty for loop*/ }
	       if (*s != NULL) *map = TRUE;
	  }
	  /* Finished.. */
	  close(fd[0]);
	  wait(NULL);
	  return FALSE;
     }
     return FALSE;
}

gchar *sox_dialog_first_effect(void)
{
     gboolean *map;
     gchar **s;
     s = supported_effects;
     map = sox_support_map;
     while (*map == FALSE && *s != NULL) { map++; s++; }
     return *s;
}
