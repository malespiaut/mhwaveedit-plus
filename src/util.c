/*
 * Copyright (C) 2002 2003 2004 2005 2007 2008 2010 2011 2012, Magnus Hjorth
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

/* Helpers that do not need a GUI toolkit. */

#include <config.h>

#include <pwd.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <ctype.h>
#include "util.h"
#include "gettext.h"

#ifdef HAVE_SCHED_H
#include <sched.h>
#endif

int dither_editing;
int dither_playback;

gchar *namepart(gchar *fullname)
{
     gchar *c;
     c = strrchr ( fullname, '/' );
     return c ? c+1 : fullname;
}



/* timeval_subtract - Stolen from glibc info docs... */

     /* Subtract the `struct timeval' values X and Y,
        storing the result in RESULT.
        Return 1 if the difference is negative, otherwise 0.  */
     
int timeval_subtract(GTimeVal *result, GTimeVal *x, GTimeVal *y)
     {
       /* Perform the carry for the later subtraction by updating Y. */
       if (x->tv_usec < y->tv_usec) {
         int nsec = (y->tv_usec - x->tv_usec) / 1000000 + 1;
         y->tv_usec -= 1000000 * nsec;
         y->tv_sec += nsec;
       }
       if (x->tv_usec - y->tv_usec > 1000000) {
         int nsec = (x->tv_usec - y->tv_usec) / 1000000;
         y->tv_usec += 1000000 * nsec;
         y->tv_sec -= nsec;
       }
     
       /* Compute the time remaining to wait.
          `tv_usec' is certainly positive. */
       result->tv_sec = x->tv_sec - y->tv_sec;
       result->tv_usec = x->tv_usec - y->tv_usec;
     
       /* Return 1 if result is negative. */
       return x->tv_sec < y->tv_sec;
     }


gchar *get_home_directory(void)
{
     static gchar *homedir = NULL;
     struct passwd *p;
     if (!homedir)
	  homedir = getenv("HOME");
     if (!homedir) {
	  p = getpwuid(getuid());
	  if (p) homedir = p->pw_dir;
     }
     if (!homedir) {
	  g_warning(_("Could not find home directory. Using current directory as "
		    "home directory."));
	  homedir = ".";
     }
     return homedir;
}

int hexval(gchar chr)
{
     if (chr >= '0' && chr <= '9') return chr-'0';
     else if (chr >= 'a' && chr <= 'f') return chr-'a'+10;
     else if (chr >= 'A' && chr <= 'F') return chr-'A'+10;
     else return -1;
}

void do_yield(gboolean may_sleep)
{
#ifdef HAVE_SCHED_YIELD
     static int lasttime=0, yieldcount=0;
     int i;
     if (!may_sleep) { sched_yield(); return; }
     i = time(0);
     if (i != lasttime) { yieldcount=0; lasttime=i; }
     sched_yield();
     yieldcount++;
     if (yieldcount == 20) { usleep(1000); yieldcount=0; }
#else
     if (may_sleep) usleep(1000);
#endif
}

gboolean free2(gpointer key, gpointer value, gpointer user_data)
{
     g_free(key);
     g_free(value);
     return TRUE;
}

#define BYTESWAP_BSIZE 1*2*3*4*5*6

void byteswap(void *buffer, int element_size, int buffer_size)
{
     int i,j;
     char *c,*d,*bufend=NULL;
     char tempbuf[BYTESWAP_BSIZE];
     g_assert(element_size < 7 || element_size==8);
     if (element_size == 1) return;
     while (buffer_size != 0) {
	  i = BYTESWAP_BSIZE;
	  if (i > buffer_size) i=buffer_size;
	  bufend = ((char *)buffer) + i;
	  for (j=0; j<element_size; j++) {
	       c = ((char *)buffer)+j;
	       d = tempbuf+element_size-1-j;
	       while (c<bufend) {
		    *d = *c;
		    c += element_size;
		    d += element_size;
	       } 
	  }
	  memcpy(buffer,tempbuf,i);
	  buffer = bufend;
	  buffer_size -= i;	  
     }
}

gchar *channel_name(guint chan, guint total)
{
     static gchar buf[15];
     if (total == 1) return _("Mono");
     else if (chan == 0) return _("Left");
     else if (chan == 1) return _("Right");
     else {
	  g_snprintf(buf,sizeof(buf),_("Ch%d"),chan+1);
	  return buf;
     }
}

gchar channel_char(guint chan)
{
     if (chan == 0) return 'L';
     else if (chan == 1) return 'R';
     else return '1'+chan;
}

gchar *channel_format_name(guint chans)
{
     static gchar buf[15];
     if (chans == 1) return _("Mono");
     else if (chans == 2) return _("Stereo");
     else {
	  g_snprintf(buf,sizeof(buf),_("%d channels"),chans);
	  return buf;
     }
}

/* Returns the NTSC time code in frames. The dropped frame numbers (0 and 1 in
 * each minute that is not a multiple of ten) are counted too, so there are 
 * always 30 per second. */
static off_t ntsc_timecode(guint32 samplerate, off_t samples)
{
     off_t frame = samples * 30 * 1000 / ((off_t)samplerate * 1001);
     /* Ten minutes are 17982 real frames. The first minute has all 1800 
      * frames, the others 1798. */
     off_t rest = frame % 17982;
     frame += frame / 17982 * 18;
     if (rest >= 1800) frame += 2 + (rest-1800) / 1798 * 2;
     return frame;
}

/* Returns the first sample of a second on the time scale */
static off_t second_start(guint32 samplerate, off_t second, int timemode)
{
     off_t mins, frame;
     if (timemode != TIMEMODE_NTSC) return second * samplerate;
     mins = second / 60;
     frame = second * 30 - 2 * (mins - mins/10);
     /* This second starts with frame number 2 */
     if (second % 60 == 0 && mins % 10 != 0) frame += 2;
     return (frame * samplerate * 1001 + 29999) / 30000;
}

gchar *get_time(guint32 samplerate, off_t samples, off_t samplemax, 
		gchar *timebuf, gint mode)
{
     static gchar static_buf[64];
     /* Whole numbers only, so that the result is exact */
     off_t total;
     guint mins, msecs, hours, maxhours, frames, ifps, isecs;

     if (samplemax == 0) samplemax = samples;
     /* A file with a broken header can have this */
     if (samplerate == 0) samplerate = 1;

     if (!timebuf) 
	  timebuf = static_buf;
     
     if (mode > 6) mode = 0;

     if (mode == 2) {
	  g_snprintf(timebuf,50,"%05" OFF_T_FORMAT,(OFF_T_FTYPE)samples);
     } else if (mode < 2) {
	  total = samples * 1000 / samplerate;
	  mins = total / 60000;
	  hours = mins / 60;
	  mins = mins % 60;
	  msecs = total % 60000;
	  maxhours = samplemax / ((off_t)samplerate * 3600);
	  if (mode == 0) {
	       if (maxhours > 0)
		    g_snprintf(timebuf,50,"%d'%02d:%02d.%d",hours,mins,
			       msecs/1000,(msecs%1000)/100);
	       else 
		    g_snprintf(timebuf,50,"%02d:%02d.%d",mins,
			       msecs/1000,(msecs%1000)/100);
	  } else if (mode == 1) {
	       if (maxhours > 0)
		    g_snprintf(timebuf,50,"%d'%02d:%02d.%03d",hours,mins,
			       msecs/1000,msecs%1000);
	       else 
		    g_snprintf(timebuf,50,"%02d:%02d.%03d",mins,
			       msecs/1000,msecs%1000);
	  } else {
	       if (maxhours > 0)
		    g_snprintf(timebuf,50,"%d'%02d:%02d",hours,mins,
			       msecs/1000);
	       else
		    g_snprintf(timebuf,50,"%02d:%02d",mins,msecs/1000);
	  }
     } else {
	  if (mode == 3) ifps=24;
	  else if (mode == 4) ifps=25;
	  else ifps=30;

	  if (mode == 5)
	       total = ntsc_timecode(samplerate,samples);
	  else
	       total = samples * ifps / samplerate;

	  frames = total % ifps;
	  isecs = total / ifps % 60;
	  mins = total / ifps / 60;
	  hours = mins / 60;
	  mins = mins % 60;

	  g_snprintf(timebuf,50,"%02d:%02d:%02d[%02d]", hours, mins, isecs, 
		     frames);
     }
     return timebuf;
}

guint default_time_mode = 100, default_timescale_mode = 100;

gchar *get_time_s(guint32 samplerate, off_t samples, off_t samplemax,
		  gchar *timebuf)
{
     return get_time(samplerate,samples,samplemax,timebuf,-1);
}

gchar *get_time_l(guint32 samplerate, off_t samples, off_t samplemax,
		  gchar *timebuf)
{
     return get_time(samplerate,samples,samplemax,timebuf,1);
}

gchar *get_time_head(guint32 samplerate, off_t samples, off_t samplemax,
		     gchar *timebuf, gint timemode)
{
     switch (timemode) {
     case TIMEMODE_REAL:
     case TIMEMODE_REALLONG:
     case TIMEMODE_24FPS:
     case TIMEMODE_25FPS:
     case TIMEMODE_30FPS:	  
     default:
	  return get_time(samplerate,samples,samplemax,timebuf,-1);
     case TIMEMODE_NTSC:
	  return get_time(30,ntsc_timecode(samplerate,samples),
			  ntsc_timecode(samplerate,samplemax),timebuf,-1);
     case TIMEMODE_SAMPLES:
	  return get_time(samplerate,samples,samplemax,timebuf,
			    TIMEMODE_SAMPLES);
     }
}

gchar *get_time_tail(guint32 samplerate, off_t samples, off_t samplemax,
		     gchar *timebuf, gint timemode)
{
     
     guint i;
     switch (timemode) {
     case TIMEMODE_REAL:
	  return NULL;
     case TIMEMODE_REALLONG:
	  i = ((samples % samplerate) * 1000) / samplerate;
	  g_snprintf(timebuf,50,".%03d",i);
	  return timebuf;
     case TIMEMODE_24FPS:
	  i = ((samples % samplerate) * 24) / samplerate;
	  g_snprintf(timebuf,50,"[%02d]",i);
	  return timebuf;
     case TIMEMODE_25FPS:
	  i = ((samples % samplerate) * 25) / samplerate;
	  g_snprintf(timebuf,50,"[%02d]",i);
	  return timebuf;
     case TIMEMODE_NTSC:
	  i = ntsc_timecode(samplerate,samples) % 30;
	  g_snprintf(timebuf,50,"[%02d]",i);
	  return timebuf;
     case TIMEMODE_30FPS:	  
	  i = ((samples % samplerate) * 30) / samplerate;
	  g_snprintf(timebuf,50,"[%02d]",i);
	  return timebuf;
     default:
     case TIMEMODE_SAMPLES:
	  return NULL;
     }     
}

/* This table specify at which intervals big or small lines can be 
 * drawn. off_t because 36000 * 192000 Hz doesn't fit in 32 bits. */
static const off_t bigsizes[] = { 1, 2, 5, 10, 20, 30, 
				 60, 120, 180, 300, 600, 
				 900, 1800, 3600, 36000 };
/* This table is TRUE whenever the entry in the table above is
 * not an even divisor in the  entry that follows it. */ 
static const gboolean bigskip[] = { FALSE, TRUE, FALSE, FALSE, TRUE, 
				    FALSE, FALSE, TRUE, TRUE, FALSE, TRUE, 
				    TRUE, FALSE, FALSE };

static const gint smallsizes_real[] = { 1000, 100, 10 };
static const gint smallsizes_24fps[] = { 24, 12, 4 };
static const gint smallsizes_25fps[] = { 25, 5 };
static const gint smallsizes_30fps[] = { 30, 10, 5 };

/* Returns:
 * 0 - Both major and minor points should have text from the get_time_head 
 *     function.
 * 1 - Major points should have text from the get_time_head function, and 
 *     minor points should have text from teh get_time_tail function.
 */ 

/* Midpoints are generated when there is a minor point scale that has
 * <= nmidpoints elements, is larger than the scale used for the minor points
 * and the major points are at the smallest scale. 
 * Sounds very messy, but it's for making sure that we always have points 
 * we can draw text on. 
 * */
guint find_timescale_points(guint32 samplerate, off_t start_samp, 
			    off_t end_samp,
			    off_t *points, int *npoints, 
			    off_t *midpoints, int *nmidpoints,
			    off_t *minor_points, int *nminorpoints,
			    int timemode)
{
     guint pctr=0,mpctr=0,midpctr=0;
     off_t p,q,r,s;
     off_t start = start_samp, end = end_samp;
     guint32 rate = samplerate;
     int i;
     const int *ss;
     int ssl;
     int max_points = *npoints, max_minorpoints = *nminorpoints;
     int max_midpoints = *nmidpoints;

     g_assert(max_points > 2); 
     g_assert(max_minorpoints >= max_points);

     *nmidpoints = 0;

     /* Handle sample-based time */
     if (timemode == TIMEMODE_SAMPLES) {
	  
	  p = 1;
	  q = start_samp;
	  r = end_samp;
	  while (r-q >= (off_t)(max_points-1)) {
	       q /= 10;
	       r /= 10;
	       p *= 10;
	  }	  
	  for (s=q; s<=r+1; s++) {
	       points[pctr++] = s * p;
	       g_assert(pctr <= max_points);
	  }	  

	  p = 1;
	  q = start_samp;
	  r = end_samp;
	  while (r-q >= (off_t)(max_minorpoints-1)) {
	       q /= 10;
	       r /= 10;
	       p *= 10;
	  }	  
	  for (s=q; s<=r+1; s++) {
	       minor_points[mpctr++] = s * p;
	       g_assert(mpctr <= max_minorpoints);
	  }	  
	  *npoints = pctr;
	  *nminorpoints = mpctr;
	  return 0;
     }

     /* The NTSC time code has its own seconds, so count time code frames */
     if (timemode == TIMEMODE_NTSC) {
	  start = ntsc_timecode(samplerate,start_samp);
	  end = ntsc_timecode(samplerate,end_samp);
	  rate = 30;
     }

     /* Handle major points (common between timecode and real time) */
     i = 0;
     while (i < (ARRAY_LENGTH(bigsizes)-1) &&
	    ( (end-start)/(bigsizes[i]*rate) > 
	      (off_t)(max_points-2) ) )
	  i++;
     q = start / (bigsizes[i] * rate);
     r = end / (bigsizes[i] * rate);
     /* printf("q = %d, r = %d\n",(int)q,(int)r); */
     while (1) {
	  points[pctr++] = second_start(samplerate,(q++)*bigsizes[i],
					timemode);
	  /* printf("q = %d, pctr = %d, max_points = %d\n",(int)q,(int)pctr,(int)max_points); */
	  g_assert(pctr <= max_points);
	  if (q > r) break;
     }
     *npoints = pctr;

     /* Handle minor points of >=1s */
     if (i > 0) {
	  i--;
	  while (bigskip[i]) i--;
	  if ( (end-start) / (bigsizes[i]*rate) >= 
	       (off_t)(max_minorpoints-2)) {
	       *nminorpoints = 0;
	       return 0;
	  }
	  while (i > 0 &&
		 ( (end-start)/(bigsizes[i-1]*rate) < 
		   (off_t)(max_minorpoints-2) ) )
	       i--;
	  
	  q = start / (bigsizes[i] * rate);
	  r = end / (bigsizes[i] * rate);
	  for (s=q; s<=r+1; s++) {
	       minor_points[mpctr++] = 
		    second_start(samplerate,s*bigsizes[i],timemode);
	       g_assert(mpctr <= max_minorpoints);
	  }	  
	  *nminorpoints = mpctr;
	  return 0;
     }

     /* Handle sub-second minor ticks for NTSC timecode */
     /* This is a special case since NTSC frames are not second-aligned */
     if (timemode == TIMEMODE_NTSC) {
	  /* Calculate start and end frame count (rounded down) */
	  q = (start_samp * 30 * 1000) / ((off_t)samplerate * 1001);
	  r = (end_samp * 30 * 1000) / ((off_t)samplerate * 1001);
	  
	  if (r-q >= max_minorpoints) {
	       *nminorpoints = 0;
	       return 0;
	  }
	  
	  for (s=q; s<=r; s++) {
	       /* Convert from frame to sample,  rounding upwards */
	       minor_points[mpctr++] = 
		    (s * samplerate * 1001 + 29999) / (30000);
	  }
	  *nminorpoints = mpctr;
	  return 1;
     }
     
     /* Handle sub-second minor ticks, real time or non-NTSC timecode */
     switch (timemode) {
     case TIMEMODE_REAL:
     case TIMEMODE_REALLONG:
	  ss = smallsizes_real;
	  ssl = ARRAY_LENGTH(smallsizes_real);
	  break;
     case TIMEMODE_24FPS:
	  ss = smallsizes_24fps;
	  ssl = ARRAY_LENGTH(smallsizes_24fps);
	  break;
     case TIMEMODE_25FPS:
	  ss = smallsizes_25fps;
	  ssl = ARRAY_LENGTH(smallsizes_25fps);
	  break;
     case TIMEMODE_30FPS:
	  ss = smallsizes_30fps;
	  ssl = ARRAY_LENGTH(smallsizes_30fps);
	  break;
     default:
	  g_assert_not_reached();
     }

     i = 0;
     while (i < ssl && 
	    ((end_samp-start_samp)*ss[i])/samplerate >= 
	    (off_t)(max_minorpoints-2))
	  i++;

     if (i >= ssl) {
	  *nminorpoints = 0;
	  return 0;
     }

     q = (start_samp*ss[i])/samplerate;
     r = (end_samp*ss[i])/samplerate;
     
     for (s=q; s<=r+1; s++) {
	  minor_points[mpctr++] = (s * samplerate + ss[i]-1) / ss[i];
     }
     *nminorpoints = mpctr;

     /* Generate mid points */
     do {
	  i++;
     } while (i < ssl && 
	      ((end_samp-start_samp)*ss[i])/samplerate >= 
	      (off_t)(max_midpoints-2));

     if (i >= ssl) return 1;
     
     q = (start_samp*ss[i])/samplerate;
     r = (end_samp*ss[i])/samplerate;
     
     for (s=q; s<=r+1; s++) {
	  midpoints[midpctr++] = (s * samplerate + ss[i]-1) / ss[i];
     }
     *nmidpoints = midpctr;     
     
     return 1;
}

gdouble parse_time(gchar *timestr)
{
     gchar *c,*d;
     gdouble t = 0.0, f;
     long int l;
     int i;

     c = timestr;
     /* Hours */
     d = strchr(c,'\'');
     if (d != NULL) {
	  l = strtol(c,&d,10);
	  if (l < 0 || *d != '\'') return -1.0;
	  t += (gdouble)l * 3600.0;
	  c = d+1;
     }
     /* Minutes */
     d = strchr(c,':');
     if (d != NULL) {
	  l = strtol(c,&d,10);
	  if (l < 0 || *d != ':') return -1.0;
	  t += (gdouble)l * 60.0;
	  c = d+1;
     }
     /* Seconds */
     if (*c != '.') {
	  l = strtol(c,&d,10);
	  if (l < 0 || (*d != '.' && *d != 0)) return -1.0;
	  t += (gdouble)l;
	  if (*d == 0) return t;
	  c = d + 1;
     } else
	  c = c + 1;
     /* Millis */
     l = strtol(c,&d,10);
     if (l < 0 || *d != 0) return -1.0;
     f = (gdouble)l;
     for (i=0; i<(d-c); i++) f *= 0.1;
     t += f;
     return t;
}

struct lookup_keys_priv {
     gconstpointer value;
     GSList *keys;
};

static void lookup_keys_func(gpointer key, gpointer value,
			     gpointer user_data)
{
     struct lookup_keys_priv *p = (struct lookup_keys_priv *)user_data;
     if (!strcmp(value,p->value)) p->keys=g_slist_prepend(p->keys,key); 
}

GSList *hash_table_lookup_keys(GHashTable *hash_table, gconstpointer value)
{
     struct lookup_keys_priv p = { value, NULL };
     g_hash_table_foreach(hash_table,lookup_keys_func,&p);
     return p.keys;
}

char *translate_strip(const char *s)
{
     char *c;
     c = _(s);
     if (c == s) {
	  c = strchr(s,'|');
	  g_assert(c != NULL);
	  return c+1;
     } else
	  return c;
}

void format_float(float f, char *r, int maxsz)
{
     gchar *c;
     g_snprintf(r,maxsz,"%#.7g",f);
     c = strchr(r,0);
     c-=2;
     while (c>=r && isdigit(c[0]) && c[1]=='0') {
	  c[1] = 0;
	  c--;
     }     
}
