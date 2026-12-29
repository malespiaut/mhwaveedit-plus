/*
 * Copyright (C) 2008 2009 2010, Magnus Hjorth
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


#include "mainloop.h"

gboolean idle_work_flag;

/* Every source is a GSource in the default main context, so they work in any 
 * loop that runs that context. */

enum source_type { CONSTANT_SOURCE, TIME_SOURCE, IO_SOURCE, IO_GROUP };

/* First member of all the structs below */
struct source {
     GSource gsource;
     enum source_type type;
     gpointer user_data;
};

struct constant_source {
     struct source base;
     constsource_cb cb;
     gboolean enabled;
     int result; /* What cb returned last time */
     guint round; /* The value of const_round when cb returned */
};

/* The ready time of the GSource is the call time, -1 means disabled. */
struct time_source {
     struct source base;
     timesource_cb cb;
};

struct io_source  {
     struct source base;
     GPollFD pfd;
     iosource_cb cb;
     gboolean enabled;
     gboolean rest;
};

/* The ready time of the GSource is the watchdog. */
struct io_group {
     struct source base;
     int nfds;
     GPollFD *pfds;
     gushort *orig_events;
     int wdtime_ms;
     iogroup_cb cb;
     gboolean enabled;
     gboolean rest;
};

static gpointer source_new(GSourceFuncs *funcs, guint size, 
			   enum source_type type, gpointer user_data)
{
     GSource *gs = g_source_new(funcs,size);
     struct source *src = (struct source *)gs;
     src->type = type;
     src->user_data = user_data;
     return src;
}

/* The main context keeps the source alive until it is destroyed and no longer
 * running. */
static gpointer source_attach(gpointer source)
{
     g_source_attach(source,NULL);
     g_source_unref(source);
     return source;
}

/* ---------------------------------------- 
 * Constant sources
 */

/* A source that returned <=0 is not called again until the main context has 
 * run an iteration that did something else than calling such sources. That 
 * is what a round is. While waiting, a source that returned 0 doesn't let the
 * main context sleep, except for 1 ms in every 8th round to save CPU time. */

static guint const_round = 0;
static gboolean const_only = FALSE;

/* This runs first in every iteration, since it has the highest priority */
static gboolean round_prepare(GSource *source, gint *timeout)
{
     if (!const_only) const_round++;
     const_only = FALSE;
     return FALSE;
}

static GSourceFuncs round_funcs = { round_prepare };

static gboolean constsource_ready(struct constant_source *src)
{
     return src->enabled && (src->result > 0 || src->round != const_round);
}

static int constsource_call(struct constant_source *src)
{
     int i;
     i = src->cb(src,src->base.user_data);
     src->result = i;
     src->round = const_round;
     return i;
}

static gboolean constsource_prepare(GSource *source, gint *timeout)
{
     struct constant_source *src = (struct constant_source *)source;
     if (constsource_ready(src)) return TRUE;
     if (src->enabled && src->result == 0) 
	  *timeout = (const_round%8 == 0) ? 1 : 0;
     return FALSE;
}

static gboolean constsource_dispatch(GSource *source, GSourceFunc callback,
				     gpointer user_data)
{
     struct constant_source *src = (struct constant_source *)source;
     /* Another callback may have disabled it */
     if (constsource_ready(src) && constsource_call(src) <= 0)
	  const_only = TRUE;
     return TRUE;
}

static GSourceFuncs constsource_funcs = { 
     constsource_prepare, NULL, constsource_dispatch 
};

gpointer mainloop_constant_source_add(constsource_cb cb, gpointer user_data, 
				      gboolean low_prio)
{
     static GSource *round_source = NULL;
     struct constant_source *src;

     if (round_source == NULL) {
	  round_source = g_source_new(&round_funcs,sizeof(GSource));
	  g_source_set_priority(round_source,G_MININT);
	  g_source_attach(round_source,NULL);
     }

     src = source_new(&constsource_funcs,sizeof(*src),CONSTANT_SOURCE,
		      user_data);
     src->cb = cb;
     mainloop_constant_source_enable(src,TRUE);
     /* No other source may have these priorities, see round_prepare */
     g_source_set_priority((GSource *)src,
			   low_prio ? G_PRIORITY_LOW+1 : G_PRIORITY_HIGH-1);
     /* The callback may open a dialog, and the others must run behind it */
     g_source_set_can_recurse((GSource *)src,TRUE);
     return source_attach(src);
}

void mainloop_constant_source_enable(gpointer constsource, gboolean enable)
{
     struct constant_source *src = (struct constant_source *)constsource;
     src->enabled = enable;
     src->round = const_round-1; /* Call it at once */
}

void mainloop_constant_source_free(gpointer constsource)
{
     g_source_destroy(constsource);
}

/* ---------------------------------------- 
 * Time sources
 */

static void timesource_call(struct time_source *src, gint64 current_time)
{
     GSource *gs = (GSource *)src;
     gint64 call_time = g_source_get_ready_time(gs);
     int i;

     /* Another callback may have disabled or restarted it */
     if (call_time < 0 || call_time > current_time) return;

     g_source_set_ready_time(gs,-1);
     i = src->cb(src,current_time,src->base.user_data);
     if (i == 0 || g_source_is_destroyed(gs)) return;
     if (i > 0) 
	  g_source_set_ready_time(gs,current_time + i*G_GINT64_CONSTANT(1000));
     else
	  g_source_set_ready_time(gs,call_time - i*G_GINT64_CONSTANT(1000));
}

static gboolean timesource_dispatch(GSource *source, GSourceFunc callback,
				    gpointer user_data)
{
     timesource_call((struct time_source *)source,g_source_get_time(source));
     return TRUE;
}

static GSourceFuncs timesource_funcs = { NULL, NULL, timesource_dispatch };

gpointer mainloop_time_source_add(gint64 call_time, timesource_cb cb, 
				  gpointer user_data)
{
     struct time_source *src;
     src = source_new(&timesource_funcs,sizeof(*src),TIME_SOURCE,user_data);
     src->cb = cb;
     g_source_set_ready_time((GSource *)src,call_time);
     return source_attach(src);
}

void mainloop_time_source_restart(gpointer timesource, gint64 call_time)
{
     g_source_set_ready_time(timesource,call_time);
}

void mainloop_time_source_free(gpointer timesource)
{
     g_source_destroy(timesource);
}

gboolean mainloop_time_source_enabled(gpointer timesource)
{
     return g_source_get_ready_time(timesource) >= 0;
}

/* ---------------------------------------- 
 * IO sources
 */

/* A descriptor can be ready all the time. To let sources with lower priority, 
 * like redrawing, run as well, an IO source or group rests for one iteration 
 * after each call. This is why the descriptors are not added with 
 * g_source_add_unix_fd, which would leave out this check. */
static gboolean io_ready(GPollFD *pfds, int nfds, gboolean *rest)
{
     int i;
     for (i=0; i<nfds; i++) 
	  if (pfds[i].revents != 0) {
	       if (!*rest) return TRUE;
	       *rest = FALSE;
	       return FALSE;
	  }
     return FALSE;
}

static gboolean iosource_check(GSource *source)
{
     struct io_source *src = (struct io_source *)source;
     return io_ready(&(src->pfd),1,&(src->rest));
}

static void iosource_call(struct io_source *src, gushort revents)
{
     /* Another callback may have disabled or freed it */
     if (revents == 0 || !src->enabled || 
	 g_source_is_destroyed((GSource *)src)) return;
     src->pfd.revents = 0;
     src->rest = TRUE;
     src->cb(src,src->pfd.fd,revents,src->base.user_data);
}

static gboolean iosource_dispatch(GSource *source, GSourceFunc callback, 
				  gpointer user_data)
{
     struct io_source *src = (struct io_source *)source;
     iosource_call(src,src->pfd.revents);
     return TRUE;
}

static GSourceFuncs iosource_funcs = { 
     NULL, iosource_check, iosource_dispatch 
};

gpointer mainloop_io_source_add(int fd, gushort events, iosource_cb cb, 
				gpointer user_data)
{
     struct io_source *src;
     src = source_new(&iosource_funcs,sizeof(*src),IO_SOURCE,user_data);
     src->pfd.fd = fd;
     src->pfd.events = events;
     src->cb = cb;
     mainloop_io_source_enable(src,TRUE);
     return source_attach(src);
}

void mainloop_io_source_enable(gpointer iosource, gboolean enable)
{
     struct io_source *src = (struct io_source *)iosource;
     if (enable && !src->enabled)
	  g_source_add_poll(iosource,&(src->pfd));
     else if (!enable && src->enabled) {
	  g_source_remove_poll(iosource,&(src->pfd));
	  src->pfd.revents = 0;
     }
     src->enabled = enable;
}

void mainloop_io_source_set_events(gpointer iosource, gushort new_events)
{
     struct io_source *src = (struct io_source *)iosource;
     src->pfd.events = new_events;
     if (new_events != 0) mainloop_io_source_enable(iosource,TRUE);
}

void mainloop_io_source_free(gpointer iosource)
{
     g_source_destroy(iosource);
}

/* ---------------------------------------- 
 * IO groups
 */

static void iogroup_restart_watchdog(struct io_group *grp, gint64 time)
{
     g_source_set_ready_time((GSource *)grp,grp->wdtime_ms > 0 ?
			     time + grp->wdtime_ms*G_GINT64_CONSTANT(1000) :
			     -1);
}

static void iogroup_io(struct io_group *grp, int fd, gushort revents,
		       gint64 current_time)
{
     int i,k;

     grp->rest = TRUE;
     k = grp->cb(grp,fd,revents,grp->base.user_data);
     if (g_source_is_destroyed((GSource *)grp)) return;
     if (k != 0) 
	  mainloop_io_group_enable(grp,k>0);
     else
	  for (i=0; i<grp->nfds; i++)
	       grp->pfds[i].events &= ~(grp->pfds[i].revents);
     for (i=0; i<grp->nfds; i++) grp->pfds[i].revents = 0;
     if (grp->enabled) iogroup_restart_watchdog(grp,current_time);
}

static void iogroup_watchdog(struct io_group *grp, gint64 call_time)
{
     int i,k;

     g_source_set_ready_time((GSource *)grp,-1);
     k = grp->cb(grp,-1,0,grp->base.user_data);
     if (k < 0 || g_source_is_destroyed((GSource *)grp) || !grp->enabled) 
	  return;
     if (k > 0)
	  for (i=0; i<grp->nfds; i++)
	       grp->pfds[i].events = grp->orig_events[i];
     iogroup_restart_watchdog(grp,call_time);
}

static gboolean iogroup_check(GSource *source)
{
     struct io_group *grp = (struct io_group *)source;
     return io_ready(grp->pfds,grp->nfds,&(grp->rest));
}

static gboolean iogroup_dispatch(GSource *source, GSourceFunc callback, 
				 gpointer user_data)
{
     struct io_group *grp = (struct io_group *)source;
     gint64 current_time = g_source_get_time(source);
     gint64 call_time = g_source_get_ready_time(source);
     int i;

     /* Another callback may have disabled it */
     if (!grp->enabled) return TRUE;

     for (i=0; i<grp->nfds; i++)
	  if (grp->pfds[i].revents != 0) {
	       iogroup_io(grp,grp->pfds[i].fd,grp->pfds[i].revents,
			  current_time);
	       return TRUE;
	  }
     if (call_time >= 0 && call_time <= current_time)
	  iogroup_watchdog(grp,call_time);
     return TRUE;
}

static void iogroup_finalize(GSource *source)
{
     struct io_group *grp = (struct io_group *)source;
     g_free(grp->pfds);
     g_free(grp->orig_events);
}

static GSourceFuncs iogroup_funcs = { 
     NULL, iogroup_check, iogroup_dispatch, iogroup_finalize 
};

gpointer mainloop_io_group_add(int nfds, GPollFD *pfds, int wdtime_ms,
			       iogroup_cb cb, gpointer user_data)
{
     struct io_group *grp;
     int i;
     grp = source_new(&iogroup_funcs,sizeof(*grp),IO_GROUP,user_data);
     grp->nfds = nfds;
     grp->pfds = g_new0(GPollFD,nfds);
     grp->orig_events = g_new0(gushort,nfds);
     for (i=0; i<nfds; i++) {
	  grp->pfds[i].fd = pfds[i].fd;
	  grp->orig_events[i] = pfds[i].events;
     }     
     grp->wdtime_ms = wdtime_ms;
     grp->cb = cb;
     mainloop_io_group_enable(grp,TRUE);
     return source_attach(grp);
}

void mainloop_io_group_enable(gpointer iogroup, gboolean enable)
{
     struct io_group *grp = (struct io_group *)iogroup;
     GSource *gs = (GSource *)iogroup;
     int i;

     for (i=0; i<grp->nfds; i++) {     
	  grp->pfds[i].events = grp->orig_events[i];
	  if (enable && !grp->enabled)
	       g_source_add_poll(gs,&(grp->pfds[i]));
	  else if (!enable && grp->enabled) {
	       g_source_remove_poll(gs,&(grp->pfds[i]));
	       grp->pfds[i].revents = 0;
	  }
     }
     grp->enabled = enable;

     if (enable)
	  iogroup_restart_watchdog(grp,g_get_monotonic_time());
     else
	  g_source_set_ready_time(gs,-1);
}

void mainloop_io_group_free(gpointer iogroup)
{
     g_source_destroy(iogroup);
}

/* ---------------------------------------- */

void mainloop(void)
{
     /* status_bar_progress clears the flag and wants to know when there is
      * nothing left to do. */
     if (idle_work_flag)
	  g_main_context_iteration(NULL,TRUE);
     else if (!g_main_context_iteration(NULL,FALSE))
	  idle_work_flag = TRUE;
}

/* Runs the sources that are ready and returns the time until the next one in
 * ms, 0 if any source was run or -1 if there is no time limit. */
static int recurse_on_timed(struct source **sources, int n_sources)
{
     struct constant_source *csrc;
     gint64 current_time,call_time;
     int i,timeout=-1;
     gboolean ran=FALSE;

     for (i=0; i<n_sources; i++) {
	  csrc = (struct constant_source *)sources[i];
	  if (sources[i]->type == CONSTANT_SOURCE && csrc->enabled &&
	      !g_source_is_destroyed((GSource *)csrc)) {
	       constsource_call(csrc);
	       ran = TRUE;
	  }
     }
     if (ran) return 0;

     current_time = g_get_monotonic_time();
     for (i=0; i<n_sources; i++) {
	  if (sources[i]->type != TIME_SOURCE || 
	      g_source_is_destroyed((GSource *)sources[i])) continue;
	  call_time = g_source_get_ready_time((GSource *)sources[i]);
	  if (call_time < 0) continue;
	  if (call_time <= current_time) {
	       timesource_call((struct time_source *)sources[i],current_time);
	       ran = TRUE;
	  } else {
	       call_time = (call_time-current_time+999)/1000;
	       if (timeout < 0 || call_time < timeout) 
		    timeout = MIN(call_time,G_MAXINT);
	  }
     }
     return ran ? 0 : timeout;
}

static void recurse_on_io(struct source **sources, int n_sources, int timeout)
{
     GPollFD *pfds;
     struct io_source *src;
     int i;

     pfds = g_new0(GPollFD,(guint)n_sources);
     for (i=0; i<n_sources; i++) {
	  src = (struct io_source *)sources[i];
	  /* poll ignores negative descriptors */
	  pfds[i].fd = -1;
	  if (sources[i]->type != IO_SOURCE || !src->enabled) continue;
	  pfds[i].fd = src->pfd.fd;
	  pfds[i].events = src->pfd.events;
     }

     if (g_poll(pfds,n_sources,timeout) > 0)
	  for (i=0; i<n_sources; i++)
	       if (pfds[i].fd >= 0)
		    iosource_call((struct io_source *)sources[i],
				  pfds[i].revents);

     g_free(pfds);
}

/* Note: Does not (yet) support IO groups
 * GLib has no way to run only some sources of a main context, so this has its
 * own poll. */
void mainloop_recurse_on(gpointer *sources, int n_sources)
{
     int i,timeout;

     /* The callbacks may free any of the sources */
     for (i=0; i<n_sources; i++) g_source_ref(sources[i]);

     timeout = recurse_on_timed((struct source **)sources,n_sources);
     if (timeout != 0) 
	  recurse_on_io((struct source **)sources,n_sources,timeout);

     for (i=0; i<n_sources; i++) g_source_unref(sources[i]);
}

struct defer {
     gpointer src;
     defer_once_cb cscb;
     gpointer user_data;
};

static int defer_once_cb1(gpointer csource, gpointer user_data)
{
     struct defer *d = (struct defer *)user_data;
     mainloop_constant_source_free(csource);
     d->cscb(d->user_data);
     g_free(d);
     return -1;
}

static int defer_once_cb2(gpointer tsource, gint64 current_time, gpointer user_data)
{
     struct defer *d = (struct defer *)user_data;
     mainloop_time_source_free(tsource);
     d->cscb(d->user_data);
     g_free(d);
     return 0;     
}

void mainloop_defer_once(defer_once_cb cb, gint reltime, gpointer user_data)
{
     struct defer *d;
     d = g_malloc(sizeof(*d));
     if (reltime <= 0) 
	  d->src = mainloop_constant_source_add(defer_once_cb1, d, TRUE);
     else
	  d->src = mainloop_time_source_add(g_get_monotonic_time() + 
					    reltime*G_GINT64_CONSTANT(1000),
					    defer_once_cb2,d);
	  
     d->cscb = cb;
     d->user_data = user_data;
}

