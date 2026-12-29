/*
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

/* Tests for the event sources in mainloop.c. */

#include <config.h>

#include <string.h>
#include <time.h>
#include <unistd.h>
#include "mainloop.h"

#define MS G_GINT64_CONSTANT(1000)

/* A source that counts its calls, returns "result" and can free sources */
struct counter {
     int calls,result;
     gpointer source;
     void (*free_func)(gpointer source);
     struct counter *victim; /* Freed in the callback, may be itself */
};

static int count(struct counter *c)
{
     struct counter *v = c->victim;
     c->calls++;
     if (v != NULL && v->source != NULL) {
	  v->free_func(v->source);
	  v->source = NULL;
     }
     return c->result;
}

static int const_cb(gpointer source, gpointer user_data)
{
     return count(user_data);
}

static gint time_cb(gpointer source, gint64 current_time, gpointer user_data)
{
     return count(user_data);
}

static void io_cb(gpointer source, int fd, gushort revents, gpointer user_data)
{
     count(user_data);
}

static int group_cb(gpointer source, int fd, gushort revents, 
		    gpointer user_data)
{
     return count(user_data);
}

static gboolean glib_cb(gpointer user_data)
{
     (*(int *)user_data)++;
     return G_SOURCE_CONTINUE;
}

static gboolean once_cb(gpointer user_data)
{
     (*(int *)user_data)++;
     return G_SOURCE_REMOVE;
}

static void add_const(struct counter *c, int result, gboolean lowprio)
{
     c->result = result;
     c->free_func = mainloop_constant_source_free;
     c->source = mainloop_constant_source_add(const_cb,c,lowprio);
}

static void add_time(struct counter *c, int result, int ms)
{
     c->result = result;
     c->free_func = mainloop_time_source_free;
     c->source = mainloop_time_source_add(g_get_monotonic_time()+ms*MS,time_cb,
					  c);
}

static void add_io(struct counter *c, int fd)
{
     c->free_func = mainloop_io_source_free;
     c->source = mainloop_io_source_add(fd,G_IO_IN,io_cb,c);
}

static void add_group(struct counter *c, int result, int fd, int wdtime)
{
     GPollFD pfd = { fd, G_IO_IN, 0 };
     c->result = result;
     c->free_func = mainloop_io_group_free;
     c->source = mainloop_io_group_add(1,&pfd,wdtime,group_cb,c);
}

static void drop(struct counter *c)
{
     if (c->source != NULL) c->free_func(c->source);
}

static gboolean quit_cb(gpointer loop)
{
     g_main_loop_quit(loop);
     return G_SOURCE_REMOVE;
}

/* This doesn't call mainloop(), since the sources must work without it */
static void run(int ms)
{
     GMainLoop *loop = g_main_loop_new(NULL,FALSE);
     /* It must not run later than the sources it is there to stop */
     g_timeout_add_full(G_MININT+1,ms,quit_cb,loop,NULL);
     g_main_loop_run(loop);
     g_main_loop_unref(loop);
}

static void open_pipe(int fds[2], gboolean readable)
{
     g_assert_cmpint(pipe(fds),==,0);
     if (readable) g_assert_cmpint(write(fds[1],"x",1),==,1);
}

static void close_pipe(int fds[2])
{
     close(fds[0]);
     close(fds[1]);
}

/* ---- Constant sources ---- */

/* <0: sleep, but call again after every event */
static void test_const_sleep(void)
{
     struct counter high = {},low = {};
     int events=0,calls;
     guint id;
     clock_t t;

     add_const(&high,-1,FALSE);
     add_const(&low,-1,TRUE);
     t = clock();
     run(200);
     g_assert_cmpint(clock()-t,<,CLOCKS_PER_SEC/20);
     g_assert_cmpint(high.calls,>=,1);
     g_assert_cmpint(high.calls,<=,5);
     g_assert_cmpint(low.calls,>=,1);
     g_assert_cmpint(low.calls,<=,5);

     calls = high.calls;
     low.calls = 0;
     id = g_timeout_add(20,glib_cb,&events);
     run(310);
     g_source_remove(id);
     g_assert_cmpint(events,>=,5);
     g_assert_cmpint(high.calls-calls,>=,events-1);
     g_assert_cmpint(low.calls,>=,events-1);
     drop(&high);
     drop(&low);
}

/* 0: let all others run, don't sleep, but don't use a full CPU core */
static void test_const_poll(void)
{
     struct counter high = {},low = {};
     int idle=0;
     clock_t t;

     add_const(&high,0,FALSE);
     add_const(&low,0,TRUE);
     g_idle_add(once_cb,&idle);
     t = clock();
     run(300);
     g_assert_cmpint(clock()-t,<,CLOCKS_PER_SEC/10);
     g_assert_cmpint(idle,==,1);
     g_assert_cmpint(high.calls,>=,30);
     g_assert_cmpint(low.calls,>=,30);
     drop(&high);
     drop(&low);
}

/* >0: call again at once, before everything else */
static void test_const_repeat(void)
{
     struct counter high = {},low = {};
     int events=0,i;
     guint id;

     id = g_timeout_add(0,glib_cb,&events);
     add_const(&high,1,FALSE);
     add_const(&low,1,TRUE);
     for (i=0; i<50; i++) mainloop();
     g_assert_cmpint(high.calls,==,50);
     g_assert_cmpint(events,==,0);
     g_assert_cmpint(low.calls,==,0);

     /* A low priority source never delays events or sound */
     high.result = 0;
     high.calls = 0;
     run(100);
     g_assert_cmpint(events,>,20);
     g_assert_cmpint(high.calls,>,20);
     g_source_remove(id);
     high.calls = 0;
     run(100);
     g_assert_cmpint(low.calls,>,20);
     g_assert_cmpint(high.calls,>,20);
     drop(&high);
     drop(&low);
}

static void test_const_enable(void)
{
     struct counter c = {};
     add_const(&c,-1,FALSE);
     mainloop_constant_source_enable(c.source,FALSE);
     run(20);
     g_assert_cmpint(c.calls,==,0);
     mainloop_constant_source_enable(c.source,TRUE);
     mainloop();
     g_assert_cmpint(c.calls,==,1);
     drop(&c);
}

/* status_bar_progress() needs this */
static void test_idle_flag(void)
{
     struct counter high = {},low = {},poll = {};
     int events=0,i;

     add_const(&high,-1,FALSE);
     add_const(&low,-1,TRUE);
     add_const(&poll,0,FALSE);
     g_timeout_add(0,once_cb,&events);
     idle_work_flag = FALSE;
     for (i=0; i<20 && !idle_work_flag; i++) mainloop();
     g_assert_true(idle_work_flag);
     g_assert_cmpint(events,==,1);
     drop(&high);
     drop(&low);
     drop(&poll);
}

/* ---- Time sources ---- */

static void test_time(void)
{
     struct counter once = {},repeat = {},nominal = {};
     gint64 t = g_get_monotonic_time();

     add_time(&once,0,30);
     add_time(&repeat,20,20);
     add_time(&nominal,-20,20);
     while (once.calls == 0) mainloop();
     g_assert_cmpint(g_get_monotonic_time()-t,>=,30*MS);
     g_assert_false(mainloop_time_source_enabled(once.source));
     g_assert_true(mainloop_time_source_enabled(repeat.source));
     run(170);
     g_assert_cmpint(once.calls,==,1);
     g_assert_cmpint(repeat.calls,>=,4);
     g_assert_cmpint(repeat.calls,<=,10);
     g_assert_cmpint(nominal.calls,>=,9);
     g_assert_cmpint(nominal.calls,<=,13);

     mainloop_time_source_restart(once.source,g_get_monotonic_time());
     run(10);
     g_assert_cmpint(once.calls,==,2);
     drop(&once);
     drop(&repeat);
     drop(&nominal);
}

static void test_defer(void)
{
     struct counter c = {};
     mainloop_defer_once((defer_once_cb)count,0,&c);
     mainloop_defer_once((defer_once_cb)count,20,&c);
     run(10);
     g_assert_cmpint(c.calls,==,1);
     run(50);
     g_assert_cmpint(c.calls,==,2);
}

/* ---- IO ---- */

static void test_io(void)
{
     struct counter c = {};
     int fds[2];

     open_pipe(fds,FALSE);
     add_io(&c,fds[0]);
     run(20);
     g_assert_cmpint(c.calls,==,0);
     g_assert_cmpint(write(fds[1],"x",1),==,1);
     mainloop_io_source_set_events(c.source,0);
     run(20);
     g_assert_cmpint(c.calls,==,0);
     mainloop_io_source_set_events(c.source,G_IO_IN);
     run(20);
     g_assert_cmpint(c.calls,>,0);
     mainloop_io_source_enable(c.source,FALSE);
     c.calls = 0;
     run(20);
     g_assert_cmpint(c.calls,==,0);
     drop(&c);
     close_pipe(fds);
}

/* See iogroup_cb in mainloop.h for the return values */
static void test_io_group(void)
{
     struct counter c = {};
     int fds[2];

     open_pipe(fds,TRUE);
     add_group(&c,1,fds[0],40);
     run(20);
     g_assert_cmpint(c.calls,>,1);

     /* Wait for additional events. The watchdog still runs. */
     c.calls = 0;
     c.result = 0;
     run(20);
     g_assert_cmpint(c.calls,==,1);
     run(90);
     g_assert_cmpint(c.calls,>=,2);
     g_assert_cmpint(c.calls,<=,4);

     /* Disabled until it is enabled again */
     mainloop_io_group_enable(c.source,TRUE);
     c.calls = 0;
     c.result = -1;
     run(100);
     g_assert_cmpint(c.calls,==,1);
     mainloop_io_group_enable(c.source,TRUE);
     run(20);
     g_assert_cmpint(c.calls,==,2);
     drop(&c);
     close_pipe(fds);
}

/* A descriptor that is always ready must not stop redrawing */
static void test_io_fair(void)
{
     struct counter c = {};
     int fds[2],idle=0;

     open_pipe(fds,TRUE);
     add_group(&c,1,fds[0],0);
     g_idle_add(once_cb,&idle);
     run(50);
     g_assert_cmpint(idle,==,1);
     drop(&c);
     close_pipe(fds);
}

/* ---- Freeing sources in a callback ---- */

static void add_type(struct counter *c, int type, int result, int fd)
{
     if (type == 0) add_const(c,result,FALSE);
     else if (type == 1) add_time(c,result,0);
     else if (type == 2) add_io(c,fd);
     else add_group(c,result,fd,0);
}

static void test_free(gconstpointer recurse)
{
     static const int results[] = { -1, 0, 1 };
     struct counter c[2];
     gpointer sources[2];
     int fds[2],type,other,i,self;

     open_pipe(fds,TRUE);
     /* Two sources are ready at the same time. Each one frees itself or the
      * other one. mainloop_recurse_on() does not support IO groups. */
     for (type=0; type<(recurse?3:4); type++)
     for (other=0; other<(recurse?3:4); other++)
     for (i=0; i<G_N_ELEMENTS(results); i++)
     for (self=0; self<2; self++) {
	  memset(c,0,sizeof(c));
	  c[0].victim = &c[!self];
	  c[1].victim = &c[self];
	  add_type(&c[0],type,results[i],fds[0]);
	  add_type(&c[1],other,results[i],fds[0]);
	  if (recurse) {
	       sources[0] = c[0].source;
	       sources[1] = c[1].source;
	       mainloop_recurse_on(sources,2);
	  } else {
	       mainloop();
	       run(1);
	  }
	  /* Nothing is called after it was freed */
	  if (self) {
	       g_assert_cmpint(c[0].calls,<=,1);
	       g_assert_cmpint(c[1].calls,<=,1);
	  }
	  g_assert_cmpint(c[0].calls+c[1].calls,>=,1);
	  drop(&c[0]);
	  drop(&c[1]);
     }
     close_pipe(fds);
}

/* ---- mainloop_recurse_on() ---- */

static void test_recurse_on(void)
{
     struct counter tm = {},io = {},other = {},cs = {};
     gpointer sources[3];
     int fds[2],events=0,i;
     guint id;

     open_pipe(fds,TRUE);
     id = g_timeout_add(0,glib_cb,&events);
     add_const(&other,0,FALSE);
     add_time(&tm,0,30);
     add_io(&io,fds[0]);
     add_const(&cs,0,FALSE);
     mainloop_constant_source_enable(cs.source,FALSE);
     sources[0] = tm.source;
     sources[1] = io.source;
     sources[2] = cs.source;

     mainloop_recurse_on(sources,3);
     g_assert_cmpint(io.calls,==,1);
     mainloop_constant_source_enable(cs.source,TRUE);
     mainloop_recurse_on(sources,3);
     g_assert_cmpint(cs.calls,==,1);
     mainloop_constant_source_enable(cs.source,FALSE);

     /* It waits for the time source, but not longer */
     mainloop_io_source_enable(io.source,FALSE);
     for (i=0; i<5 && tm.calls==0; i++) mainloop_recurse_on(sources,3);
     g_assert_cmpint(tm.calls,==,1);
     g_assert_cmpint(io.calls,==,1);

     /* Nothing else has run */
     g_assert_cmpint(events,==,0);
     g_assert_cmpint(other.calls,==,0);
     g_source_remove(id);
     drop(&other);
     drop(&tm);
     drop(&io);
     drop(&cs);
     close_pipe(fds);
}

int main(int argc, char **argv)
{
     g_test_init(&argc,&argv,NULL);
     g_test_add_func("/mainloop/const-sleep",test_const_sleep);
     g_test_add_func("/mainloop/const-poll",test_const_poll);
     g_test_add_func("/mainloop/const-repeat",test_const_repeat);
     g_test_add_func("/mainloop/const-enable",test_const_enable);
     g_test_add_func("/mainloop/idle-flag",test_idle_flag);
     g_test_add_func("/mainloop/time",test_time);
     g_test_add_func("/mainloop/defer",test_defer);
     g_test_add_func("/mainloop/io",test_io);
     g_test_add_func("/mainloop/io-group",test_io_group);
     g_test_add_func("/mainloop/io-fair",test_io_fair);
     g_test_add_data_func("/mainloop/free",NULL,test_free);
     g_test_add_data_func("/mainloop/free-recurse-on","",test_free);
     g_test_add_func("/mainloop/recurse-on",test_recurse_on);
     return g_test_run();
}
