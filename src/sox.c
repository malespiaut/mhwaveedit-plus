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
#include <string.h>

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
     gchar *argv[] = { "sox", "-h", NULL };
     gchar *out,*err,*text,*c,*d,*pos,**s;
     gboolean *map;
     GError *error = NULL;

     /* Run the command 'sox -h' and try to see which effects it
      * supports. */
     if (!g_spawn_sync(NULL,argv,NULL,
		       G_SPAWN_SEARCH_PATH | G_SPAWN_CHILD_INHERITS_STDIN,
		       NULL,NULL,&out,&err,NULL,&error)) {
	  console_message(error->message);
	  g_error_free(error);
	  return TRUE;
     }
     text = g_strconcat(err,out,NULL);
     g_free(err);
     g_free(out);
     if (*text == 0) { g_free(text); return TRUE; }
     /* printf("Sox output: %s\n",text); */
     /* Look at first line to see which SoX version it is */
     c = strchr(text,'\n');
     if (c) *c = 0;
     sox_version = parse_version(text);
     /* printf("SoX version %d detected\n",sox_version); */
     if (c) *c = '\n';
     /* Scan for available effects */
     c = strstr(text,"effect: ");
     if (c == NULL) {
	  c = strstr(text,"effects: ");
	  if (c == NULL) {
	       c = strstr(text,"SUPPORTED EFFECTS: ");
	       if (c == NULL) {
		    c = strstr(text,"\nEFFECTS: ");
		    if (c == NULL) {
			 console_message(_("Unable to detect supported "
					   "SoX effects"));
			 g_free(text);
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
     for (d=strtok_r(c," ",&pos); d!=NULL; d=strtok_r(NULL," ",&pos)) {
	  /* printf("SoX supports effect '%s'\n",d); */
	  for (s=supported_effects,
		    map=sox_support_map; *s!=NULL && strcmp(*s,d); 
	       s++,map++) { /*Empty for loop*/ }
	  if (*s != NULL) *map = TRUE;
     }
     g_free(text);
     /* SoX 14.0.1 has other arguments for reverb than older versions, and its 
      * version is 1400 too */
     if (sox_version <= 1400) sox_support_map[2] = FALSE;
     return FALSE;
}

gchar *sox_dialog_first_effect(void)
{
     gboolean *map;
     gchar **s;
     s = supported_effects;
     map = sox_support_map;
     while (*s != NULL && *map == FALSE) { map++; s++; }
     return *s;
}
