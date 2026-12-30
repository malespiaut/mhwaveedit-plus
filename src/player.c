/*
 * Copyright (C) 2003 2004 2005 2006 2008 2009 2010, Magnus Hjorth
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

#include <glib.h>
#include "inifile.h"
#include "sound.h"
#include "player.h"
#include "util.h"
#include "coreui.h"
#include "rateest.h"
#include "rateconv.h"
#include "gettext.h"
#include "mainloop.h"

Dataformat player_fallback_format = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .packing = 0, .channels = 2, .samplebytes = 4,
     .sign = TRUE, .bigendian = IS_BIGENDIAN
};

gboolean varispeed_smooth_flag = FALSE;

/* Info about currently playing sound. */
static ChunkHandle *ch=NULL; /* NULL == stopped */
static rateconv *varispeed_conv = NULL;
static const gchar *varispeed_driver;
/* Note speed is inverse relative to output sample rate */
/* file_speed is the speed which the user "hears" */
static gfloat file_speed = 1.0; /* Speed relative to file's sample rate (1.0=Normal speed)*/
static gfloat true_speed = 1.0; /* Speed relative to playback sample rate (file_speed* file_rate/output_rate) */
/* The speed that is really heard. It can be a little higher than true_speed,
 * since the converter's output rate is a whole number. */
static gdouble real_speed = 1.0;
static gfloat file_output_ratio = 1.0; /* file_rate/output_rate */
static off_t loopstart, loopend, curpos;
static off_t realpos_offset;
/* The total length of the passes of the loop between realpos_offset and
 * curpos. After rebase_realpos, above 0 only if the listener is in an earlier
 * pass. */
static off_t wrapped;
static gboolean loop, small_loop;

/* After changing speed with the "smooth" method, the data that has already 
 * been sent to the driver will be played with the old speed. So we need to 
 * keep track of how much data that is, for every old speed that the driver
 * still has. Each entry is at least one frame long and is removed at the next
 * change after it has been heard, so the driver's buffer limits the number of
 * entries. */
typedef struct {
     off_t end; /* In frames played, like rateest_frames_played */
     gdouble speed;
} OldSpeed;
static GQueue oldspeeds = G_QUEUE_INIT; /* The oldest is first */
/* The frames before the first entry, and how far they moved the listener */
static off_t oldspeed_frames = 0;
static gdouble oldspeed_dist = 0.0;


/* Info after stopping */
static off_t realpos_atstop = 0;

/* Output buffer */
static gchar varispeed_buf[8192];
static gint varispeed_bufsize,varispeed_bufpos;
static gchar player_buf[4096],small_loop_buf[4096];
static gint player_bufsize,player_bufpos,small_loop_bufsize;

static player_notify_func notify_func;

static gpointer notify_watchdog = NULL;

static off_t get_realpos_main(off_t frames_played);
static void player_stop_main(gboolean read_stoppos);

static gint notify_wd_cb(gpointer timesource, gint64 current_time,
			 gpointer user_data)
{
     if (ch == NULL) return 0;
     notify_func(get_realpos_main(rateest_frames_played()),curpos,TRUE);
     return 50;
}

/* TRUE while reading or creating a converter. An error message from there runs
 * the main loop, which calls player_work again. */
static gboolean busy = FALSE;
/* Set after a read error, so that playback ends after one message */
static gboolean read_failed = FALSE;

static guint read_audio(off_t pos, guint size, gpointer buffer)
{
     guint i;
     busy = TRUE;
     i = chunk_read_array(ch,pos,size,buffer,dither_playback,NULL);
     busy = FALSE;
     if (i == 0) read_failed = TRUE;
     return i;
}

/* The next frame that is played is the one at pos */
static void reset_realpos(off_t pos)
{
     realpos_offset = pos;
     wrapped = 0;
     g_queue_clear_full(&oldspeeds,g_free);
     oldspeed_frames = 0;
     oldspeed_dist = 0.0;
}

static int get_frames(void *buffer, int maxsize)
{
     off_t frames,sz;
     int read;
     if (read_failed) return 0;
     if (curpos < loopstart) 
	  frames=loopstart-curpos;
     else if (curpos == loopstart && small_loop) {
	  memcpy(buffer, small_loop_buf, small_loop_bufsize);
	  return small_loop_bufsize;
     } else if (curpos < loopend)
	  frames = loopend-curpos;
     else if (!loop && curpos == loopend)
	  frames = 0;
     else
	  frames = ch->length - curpos;

     if (frames == 0) return 0;

     sz = frames * ch->format.samplebytes;
     if (sz > maxsize) sz = maxsize;
     read = read_audio(curpos,sz,buffer);
     g_assert(read <= sz);
     curpos += read / ch->format.samplebytes;
     if (loop && curpos == loopend) {
	  curpos = loopstart;
	  wrapped += loopend-loopstart;
     }
     return read;
}

static void get_new_data(void)
{

     if (varispeed_conv != NULL) {
	  if (varispeed_bufsize != 0) 
	       do {	       
		    if (varispeed_bufpos == varispeed_bufsize) {
			 varispeed_bufsize = get_frames(varispeed_buf,
							sizeof(varispeed_buf));
			 varispeed_bufpos = 0;
			 if (varispeed_bufsize == 0) {
			      rateconv_write(varispeed_conv,NULL,0);
			      /* Read what is left in the converter */
			      break;
			 }
		    }
		    if (varispeed_bufpos < varispeed_bufsize)
			 varispeed_bufpos += 
			      rateconv_write(varispeed_conv,
					     varispeed_buf+varispeed_bufpos,
					     varispeed_bufsize-
					     varispeed_bufpos);
	       } while (varispeed_bufpos == varispeed_bufsize && 
			varispeed_bufsize > 0);
	  player_bufsize = rateconv_read(varispeed_conv,player_buf,
					 sizeof(player_buf));	  
	  /* Stop on errors, such as a file rate that is out of range */
	  if (player_bufsize < 0) player_bufsize = 0;
     } else {
	  player_bufsize = get_frames(player_buf,sizeof(player_buf));
     }
     player_bufpos = 0;
}

/* Check if the sound driver wants more data and send it.
 * Returns FALSE if it had nothing to do. */

static gboolean player_work(void)
{
     guint32 i;
     off_t o;
     gint64 t;
     if (!ch || busy || !output_want_data()) return FALSE;
     if (player_bufpos == player_bufsize) {
	  /* puts("Hey 1"); */
	  get_new_data();
	  /* Still no new data ? Then we should stop.. */
	  if (player_bufpos == player_bufsize) {
	       /* puts("Calling output_play(NULL,0)"); */
	       i = output_play(NULL,0);
	       /* puts("output_play done"); */
	       o = rateest_frames_played();
	       if (i > 0 || o<rateest_frames_written()) {
		    if (notify_func != NULL)
			 notify_func(get_realpos_main(o),curpos,TRUE);
		    /* The sound layer will not call us again so we must
		     * do it ourselves */
		    mainloop_defer_once((defer_once_cb)player_work, 50, NULL);
		    return FALSE;
	       }
	       /* puts("Calling output_stop"); */
	       output_stop(TRUE);
	       chunk_close(ch);
	       g_object_unref(ch);
	       ch=NULL;
	       if (notify_func != NULL) notify_func(loopstart,curpos,FALSE);
	       return FALSE;
	  }
     }
     /* printf("Calling output_play with %d bytes\n",
	player_bufsize-player_bufpos); */
     i = output_play(player_buf+player_bufpos,player_bufsize-player_bufpos);
     player_bufpos += i;
     rateest_log_data(i/ch->format.samplebytes);
     if (i>0 && notify_func!=NULL) {
	  notify_func(player_get_real_pos(),curpos,TRUE);
	  t = g_get_monotonic_time() + 50000;
	  if (notify_watchdog == NULL) {
	       notify_watchdog = mainloop_time_source_add(t,notify_wd_cb,
							  NULL);
	  } else {
	       mainloop_time_source_restart(notify_watchdog, t);
	  }
     }
     return (i>0);
}


static void check_small_loop(void)
{
     off_t o;
     guint32 u,v;
     small_loop = FALSE;
     if (loop) {
	  o = (loopend-loopstart)*ch->format.samplebytes;
	  if (o <= sizeof(small_loop_buf)) {
	       u = (guint32) o;
	       if (read_audio(loopstart,u,small_loop_buf) != u) return;
	       small_loop = TRUE;
	       for (v=1; v < sizeof(player_buf)/u; v++) 
		    memcpy(small_loop_buf+u*v,small_loop_buf,u); 
	       /* printf("check_small_loop: u=%d, v=%d\n",u,v); */
	       small_loop_bufsize = v*u;
	  }
     }
}

/* Rate 0 makes the converter return silence */
static guint32 converter_outrate(Dataformat *format)
{
     return (true_speed > 0.0) ? format->samplerate / true_speed : 0;
}

/* Call this when the converter has got a new output rate */
static void update_real_speed(Dataformat *format)
{
     const guint32 outrate = converter_outrate(format);
     real_speed = (outrate > 0) ? (gdouble)format->samplerate / outrate : 0.0;
}

/* Returns TRUE if the converter couldn't be created. The user has been told,
 * and the caller must stop playback. */
static gboolean restart_converter(Dataformat *format)
{
     guint c,i;
     if (varispeed_conv != NULL)
	  rateconv_destroy(varispeed_conv);
     varispeed_conv = NULL;
     /* Drop audio from the old position, and read again if the end had been
      * reached */
     varispeed_bufsize = varispeed_bufpos = 1; /* Anything >0 */

     if (inifile_get_gboolean("varispeed",TRUE)) {
	  c = rateconv_driver_count(TRUE);
	  i = inifile_get_guint32("varispeedConv",c-1);
	  if (i >= c) i = c-1;
	  varispeed_driver = rateconv_driver_id(TRUE,i);
	  busy = TRUE;
	  varispeed_conv = rateconv_new(TRUE,varispeed_driver,format,
					converter_outrate(format),
					dither_playback,TRUE);
	  busy = FALSE;
	  update_real_speed(format);
	  return (varispeed_conv == NULL);
     }
     real_speed = 1.0;
     return FALSE;
}

static gboolean player_play_main(Chunk *chk, off_t spos, off_t epos, 
				 gboolean lp, gint recursed)
{
     gint i;
     gboolean b;
     Dataformat fmt;
     gchar *c;
     player_stop();
     if (spos == epos) return TRUE;
     true_speed = file_speed;
     file_output_ratio = 1.0;
     memcpy(&fmt,&(chk->format),sizeof(Dataformat));
     i = output_select_format(&(chk->format),(recursed<2),(GCallback)player_work);
     if (i != 0) {	  
	  if (recursed<2) {
	       if (!output_suggest_format(&(chk->format),&fmt)) {
		    memcpy(&fmt,&player_fallback_format,sizeof(Dataformat));
	       }
	       
	       b = !dataformat_samples_equal(&(chk->format),&fmt); 
	       if (b) {
		    chk = chunk_convert_sampletype(chk,&fmt);
		    b = player_play_main(chk,spos,epos,lp,1);
		    object_sink(chk);
		    return b;

	       } else if (chk->format.channels != fmt.channels) {
		    chk = chunk_convert_channels(chk,fmt.channels);
		    b = player_play_main(chk,spos,epos,lp,1);
		    object_sink(chk);
		    return b;

	       } else if (chk->format.samplerate != fmt.samplerate) {

		    file_output_ratio = ((float)chk->format.samplerate) / ((float)fmt.samplerate);
		    if (!inifile_get_gboolean("varispeed",TRUE)) {
			 /* If we don't have varispeed, still play the sound
			  * with the wrong speed */

			 true_speed = 1.0;/* the only possible w/o varispeed */
			 file_speed = 1.0 / file_output_ratio;
		    } else {
			 /* Resample to get correct playback speed */
			 file_speed = 1.0;
			 true_speed = 1.0 * file_output_ratio;
		    }
		    /* Select the format with different sample rate */
		    i = output_select_format(&fmt,FALSE,(GCallback)player_work);
		    if (i < 0) 
			 return player_play_main(chk,spos,epos,lp,2);
		    else if (i > 0)
			 return TRUE;
		    /* Fall out to other init stuff below */
		    recursed++;
	       } else {
		    return player_play_main(chk,spos,epos,lp,2);
	       }
	  } else {
	       if (i < 0)
		    user_error(_("The sound format of this file is not "
			       "supported for playing."));
	       return TRUE;
	  }
     }
     
     /* printf("true_speed: %f\n",(float)true_speed); */
     if (recursed > 0) {
	  c = g_strdup_printf("playing file as %d Hz, %s, %s",fmt.samplerate,
			      sampletype_name(&(chk->format)),
			      channel_format_name(chk->format.channels));
	  console_message(c);
	  g_free(c);
     }

     /* Do this while ch is NULL, so that nothing is played or reported as
      * playing if it shows a message */
     if (restart_converter(&(chk->format))) {
	  output_stop(FALSE);
	  return TRUE;
     }

     ch = chunk_open(chk);
     if (ch == NULL) {
	  output_stop(FALSE);
	  return TRUE;
     }
     g_object_ref(chk);
     rateest_init(fmt.samplerate);

     loopstart = spos;
     loopend = epos;
     loop = lp;
     player_bufsize = 1024; /* Anything >0 */
     player_bufpos = player_bufsize;
     read_failed = FALSE;
     curpos = spos;
     /* An error message from check_small_loop may let the user stop playback,
      * and that needs the position */
     reset_realpos(spos);
     check_small_loop();
     player_work();
     return FALSE;
}

gboolean player_play(Chunk *chk, off_t spos, off_t epos, gboolean lp, 
		     player_notify_func nf)
{
     player_stop();
     notify_func = nf;
     spos = CLAMP(spos,0,chk->length);
     epos = CLAMP(epos,spos,chk->length);
     return player_play_main(chk,spos,epos,lp,0);
}

off_t player_get_buffer_pos(void)
{
     return curpos;
}

/* The listener's position, if the loop had been written out in full */
static off_t get_unwrapped_pos(off_t frames_played)
{
     gdouble fp = oldspeed_dist;
     off_t start = oldspeed_frames;
     GList *l;
     for (l=oldspeeds.head; l!=NULL && start<frames_played; l=l->next) {
	  const OldSpeed *os = l->data;
	  const off_t end = MIN(os->end,frames_played);
	  fp += (gdouble)(end-start) * os->speed;
	  start = end;
     }
     fp += (gdouble)(frames_played-start) * real_speed;
     return (off_t)(fp) + realpos_offset;
}

static off_t get_realpos_main(off_t frames_played)
{
     off_t o,x;
     o = get_unwrapped_pos(frames_played);
     /* printf("fp = %f, realpos_offset = %d -> o = %d\n",fp,
	(int)realpos_offset,
	(int)o);  */
     if (loop && curpos < loopend && o >= loopend) {
	  /* printf("o före: %Ld",o); */
	  x = o-loopstart;
	  o = loopstart + x%(loopend-loopstart);
	  /* printf(", efter: %Ld\n",o); */
     }
     if (o >= ch->length) o = ch->length;
     return o;     
}

/* Forget the passes that the listener has finished. They can't be counted once
 * the range has changed. Returns the listener's position. */
static off_t rebase_realpos(off_t frames_played)
{
     off_t rp,dist;
     rp = get_realpos_main(frames_played);
     dist = rp - get_unwrapped_pos(frames_played);
     realpos_offset += dist;
     wrapped += dist;
     return rp;
}

/* This function calculates at what sample the listener is. */
off_t player_get_real_pos(void)
{
     off_t o;
     if (ch == NULL) return realpos_atstop;
     o = get_realpos_main(rateest_frames_played());
     /* printf("get_realpos_main returned: %Ld\n",o); */
     return o;
}

void player_get_range(off_t *startpos, off_t *endpos)
{
     *startpos = loopstart;
     *endpos = loopend;
}

void player_change_range(off_t start, off_t end)
{
     off_t rp;
     gboolean flush;

     start = CLAMP(start,0,ch->length);
     end = CLAMP(end,start,ch->length);
     if (start == loopstart && end == loopend) return;

     /* What is waiting to be heard must also be right for the new range. If it
      * isn't, we're forced to flush buffers etc and go on from the listener. */
     rp = rebase_realpos(rateest_frames_played());
     if (loop)
	  /* The buffer position doesn't move in a small loop. If it is
	   * already at the new end, the new loop would never be entered. */
	  flush = (wrapped > 0 || small_loop || curpos >= end);
     else
	  /* Nothing more is read once the old end has been reached */
	  flush = (curpos > end || 
		   (curpos < end && 
		    (player_bufsize == 0 || varispeed_bufsize == 0)));
     
     loopstart = start;
     loopend = end;
     if (start == end) loop = FALSE;
     check_small_loop();
     /* An error message may have let the user stop playback */
     if (flush && ch != NULL)
	  player_set_buffer_pos(rp < end ? rp : start);
}

void player_set_buffer_pos(off_t pos)
{
     pos = CLAMP(pos,0,ch->length);
     if (restart_converter(&(ch->format))) {
	  realpos_atstop = pos;
	  player_stop_main(FALSE);
	  return;
     }
     curpos = pos;
     output_clear_buffers();
     rateest_reset();
     reset_realpos(pos);
     player_bufsize = player_bufpos = 1;
     player_work();
}

/* Where a position ends up. The arguments are the same as in player_switch */
static off_t move_pos(off_t pos, Chunk *chunk, off_t movestart, off_t movedist)
{
     if (pos >= movestart) pos = MAX(pos+movedist,movestart);
     return MIN(pos,chunk->length);
}

void player_switch(Chunk *chunk, off_t movestart, off_t movedist)
{
     ChunkHandle *c;
     off_t rp, newrp, newpos, newstart, newend, dist;
     gboolean flush;
     Chunk *x;

     if (ch == NULL) return;

     g_assert(chunk->format.samplerate == ch->format.samplerate); 
     if (!dataformat_samples_equal(&(chunk->format),&(ch->format))) {
	  x = chunk_convert_sampletype(chunk, &(ch->format));
	  player_switch(x,movestart,movedist);
	  object_sink(x);
	  return;
     } 
     if (chunk->format.channels != ch->format.channels) {
	  x = chunk_convert_channels(chunk, ch->format.channels);
	  player_switch(x,movestart,movedist);
	  object_sink(x);
	  return;
     }

     newpos = curpos;
     if (newpos >= movestart) {
	  newpos += movedist;
	  if (newpos < movestart) {
	       realpos_atstop = movestart;
	       player_stop_main(FALSE);
	       return;
	  }
	  if (newpos > chunk->length) {
	       realpos_atstop = chunk->length;
	       player_stop_main(FALSE);
	       return;
	  }
     }
     
     rp = rebase_realpos(rateest_frames_played());
     newrp = move_pos(rp,chunk,movestart,movedist);
     newstart = move_pos(loopstart,chunk,movestart,movedist);
     newend = move_pos(loopend,chunk,movestart,movedist);

     /* If the edit is in the audio waiting to be heard, we must flush it and go
      * on from the listener, or the position would be wrong. */
     dist = newpos - curpos;
     flush = (newrp - rp != dist ||
	      ((wrapped > 0 || small_loop) && 
	       (newstart - loopstart != dist || newend - loopend != dist)) ||
	      (loop && curpos < loopend && newpos >= newend));
     if (loop && rp < loopend && newrp >= newend) newrp = newstart;

     c = chunk_open(chunk);
     if (c == NULL) return;
     chunk_close(ch);
     g_object_unref(ch);
     ch = c;
     g_object_ref(ch);

     loopstart = newstart;
     loopend = newend;
     curpos = newpos;
     if (newstart == newend) loop = FALSE;
     
     realpos_offset += dist;
     check_small_loop();

     /* An error message may have let the user stop playback */
     if (flush && ch != NULL) player_set_buffer_pos(newrp);
}

gboolean player_playing(void)
{
     return (ch != NULL);
}

static void player_stop_main(gboolean read_stoppos)
{
     gboolean b;
     if (ch == NULL) return;
     chunk_close(ch);
     /* The driver can't be asked once it has stopped */
     rateest_frames_played();
     b = output_stop(FALSE);
     if (read_stoppos)
	  realpos_atstop = get_realpos_main(b ? rateest_frames_written() : 
					    rateest_frames_played());
     if (notify_func) notify_func(realpos_atstop,curpos,FALSE);
     g_object_unref(ch);
     ch = NULL;
}

void player_stop(void)
{
     player_stop_main(TRUE);
}

gboolean player_looping(void)
{
     return loop;
}

void player_nudge(gfloat seconds)
{
     off_t samps;
     samps = seconds * ch->format.samplerate;
     player_set_buffer_pos(player_get_real_pos() + samps);
}

void player_set_speed(gfloat s)
{
     off_t end,pl,rp;
     gdouble os;
     OldSpeed *o;
     
     if (file_speed == s) return;
     
     if (ch == NULL || varispeed_conv==NULL) {
	  file_speed = true_speed = s;
	  return;
     }

     /* We must calculate these before changing the speed variable */
     pl = rateest_frames_played();
     rp = get_realpos_main(pl);

     os = real_speed;
     true_speed = s * file_output_ratio;
     /* Pause if the speed is too low for the converter */
     if (!rateconv_rate_supported(varispeed_driver,ch->format.samplerate,
				  ch->format.samplerate / true_speed))
	  true_speed = 0.0;
     file_speed = s;

     if (varispeed_smooth_flag) {
	  /* Low latency version - just change the converter */
	  
	  rateconv_set_outrate(varispeed_conv,converter_outrate(&(ch->format)));
	  update_real_speed(&(ch->format));

	  /* Forget the old speeds that have been heard */
	  while ((o = g_queue_peek_head(&oldspeeds)) != NULL && o->end <= pl) {
	       oldspeed_dist += (gdouble)(o->end-oldspeed_frames) * o->speed;
	       oldspeed_frames = o->end;
	       g_free(g_queue_pop_head(&oldspeeds));
	  }

	  /* The driver hasn't taken what is in player_buf yet, but it has the
	   * old speed too */
	  end = rateest_frames_written() +
	       (player_bufsize-player_bufpos)/ch->format.samplebytes;
	  o = g_queue_peek_tail(&oldspeeds);
	  /* Nothing has the old speed if nothing was converted with it */
	  if (end > (o != NULL ? o->end : oldspeed_frames)) {
	       o = g_new(OldSpeed,1);
	       o->end = end;
	       o->speed = os;
	       g_queue_push_tail(&oldspeeds,o);
	  }
     } else {
	  /* High latency version - clears buffers, restarts converter */
	  output_clear_buffers();
	  curpos = rp;
	  rateest_reset();
	  reset_realpos(rp);
	  if (restart_converter(&(ch->format))) {
	       player_stop();
	       return;
	  }
	  player_bufsize = player_bufpos = 1;
	  player_work();
     }
     
}

gfloat player_get_speed(void)
{
     return file_speed;
}
