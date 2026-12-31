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



/* Tests for the ring buffers and the settings of the JACK driver. There is no JACK 
 * server: the tests call the process callback themselves, with their own ports. */

#include <config.h>

#include <time.h>
#include <glib/gstdio.h>

#include "inifile.h"
#include "sound.h"
#include "stubs.h"
#include "../src/sound-jack.c"

#define BLOCK 100
#define BUFSIZE 1024		/* Bytes, not a multiple of the block size */

static float in_data[2][BLOCK],out_data[2][BLOCK];
static Ringbuf *recorded;
static int last_sent;

/* ---- Used instead of the functions in libjack ---- */

void *jack_port_get_buffer(jack_port_t *port, jack_nframes_t nframes)
{
     g_assert_cmpint(nframes,==,BLOCK);
     return port;
}

jack_nframes_t jack_last_frame_time(const jack_client_t *client) { return 0; }

/* For test_settings, a port is a GString with its name */
static GSList *ports = NULL;

static gboolean name_used(const char *name)
{
     GSList *l;
     for (l=ports; l!=NULL; l=l->next)
	  if (!strcmp(((GString *)l->data)->str,name)) return TRUE;
     return FALSE;
}

jack_port_t *jack_port_register(jack_client_t *client, const char *name,
				const char *type, unsigned long flags,
				unsigned long buffer_size)
{
     if (name_used(name)) return NULL;
     ports = g_slist_prepend(ports,g_string_new(name));
     return ports->data;
}

int jack_port_unregister(jack_client_t *client, jack_port_t *port)
{
     g_assert_nonnull(g_slist_find(ports,port));
     ports = g_slist_remove(ports,port);
     g_string_free((GString *)port,TRUE);
     return 0;
}

int jack_port_rename(jack_client_t *client, jack_port_t *port, const char *name)
{
     g_assert_false(name_used(name));
     g_string_assign((GString *)port,name);
     return 0;
}

const char *jack_port_short_name(const jack_port_t *port)
{
     return ((const GString *)port)->str;
}

/* The driver only sleeps to wait for the callback */
static gboolean callback_runs = FALSE;
void g_usleep(gulong us)
{
     struct timespec ts = { 0, us*1000 };
     if (callback_runs) mhjack_process_callback(BLOCK,NULL);
     else nanosleep(&ts,NULL);
}

/* ---- */

static void setup(guint32 procctrl)
{
     guint i;
     mhjack.current_format = dataformat_single;
     mhjack.current_format.samplerate = 44100;
     mhjack.current_format.channels = 2;
     mhjack.current_format.samplebytes = 2*sizeof(float);
     mhjack.maxinports = mhjack.maxoutports = 2;
     mhjack.buffer_size = BUFSIZE;
     mhjack.xrun_count = 0;
     mhjack.procctrl = procctrl;
     for (i=0; i<2; i++) {
	  mhjack.inports[i] = (jack_port_t *)in_data[i];
	  mhjack.outports[i] = (jack_port_t *)out_data[i];
	  mhjack.buffers[i] = jack_ringbuffer_create(BUFSIZE);
     }
     recorded = ringbuf_new(BLOCK*mhjack.current_format.samplebytes);
     last_sent = 0;
     stub_message_count = 0;
}

static void teardown(void)
{
     guint i;
     for (i=0; i<2; i++) jack_ringbuffer_free(mhjack.buffers[i]);
     ringbuf_free(recorded);
     memset(&mhjack,0,sizeof(mhjack));
     stub_message_count = 0;
}

/* Every frame that is sent has its own value, with another sign in the second
 * channel. */
static void send_block(void)
{
     guint i;
     for (i=0; i<BLOCK; i++) {
	  last_sent++;
	  in_data[0][i] = last_sent;
	  in_data[1][i] = -last_sent;
     }
     mhjack_process_callback(BLOCK,NULL);
}

/* Reads what is in the buffers. last is the frame before it. Returns the new
 * last frame. */
static int receive(int last, guint *gaps)
{
     float f[2];
     while (1) {
	  mhjack_input_store(recorded);
	  if (ringbuf_isempty(recorded)) return last;
	  while (ringbuf_dequeue(recorded,f,sizeof(f)) > 0) {
	       g_assert_cmpfloat(f[0],==,-f[1]);
	       g_assert_cmpfloat(f[0],==,(int)f[0]);
	       g_assert_cmpfloat(f[0],>,last);
	       g_assert_cmpfloat(f[0],<=,last_sent);
	       if (f[0] != last+1) (*gaps)++;
	       last = f[0];
	  }
     }
}

static void test_record_overrun(void)
{
     guint i, gaps = 0;
     int last, messages;
     setup(MHJACK_REC);
     /* 255 frames fit */
     for (i=0; i<5; i++) send_block();
     g_assert_cmpint(mhjack_get_xrun_count(),==,3);
     messages = stub_message_count;
     last = receive(0,&gaps);
     g_assert_cmpint(last,==,255);
     g_assert_cmpint(gaps,==,0);
     for (i=0; i<20; i++) {
	  send_block();
	  last = receive(last,&gaps);
	  g_assert_cmpint(last,==,last_sent);
     }
     g_assert_cmpint(gaps,==,1);
     g_assert_cmpint(mhjack_get_xrun_count(),==,3);
     /* The callback must not print */
     g_assert_cmpint(messages,==,0);
     g_assert_cmpint(stub_message_count,==,1);
     teardown();
}

/* The callback runs when only one channel has been read */
static void test_record_during_read(void)
{
     guint i, gaps = 0;
     int last;
     setup(MHJACK_REC);
     for (i=0; i<3; i++) send_block();
     jack_ringbuffer_read_advance(mhjack.buffers[0],50*sizeof(float));
     send_block();
     jack_ringbuffer_read_advance(mhjack.buffers[1],50*sizeof(float));
     g_assert_cmpint(mhjack_get_xrun_count(),==,2);
     last = receive(50,&gaps);
     g_assert_cmpint(last,==,255);
     send_block();
     last = receive(last,&gaps);
     g_assert_cmpint(last,==,last_sent);
     g_assert_cmpint(gaps,==,1);
     teardown();
}

/* The callback runs when only one channel has been written */
static void test_play_during_write(void)
{
     float f[BLOCK];
     int i;
     setup(MHJACK_PLAY);
     for (i=0; i<BLOCK; i++) f[i] = i+1;
     jack_ringbuffer_write(mhjack.buffers[0],(char *)f,sizeof(f));
     for (i=0; i<BLOCK; i++) f[i] = -f[i];
     jack_ringbuffer_write(mhjack.buffers[1],(char *)f,sizeof(f)/2);
     mhjack_process_callback(BLOCK,NULL);
     for (i=0; i<BLOCK; i++) {
	  g_assert_cmpfloat(out_data[0][i],==,i < BLOCK/2 ? i+1 : 0);
	  g_assert_cmpfloat(out_data[1][i],==,-out_data[0][i]);
     }
     jack_ringbuffer_write(mhjack.buffers[1],(char *)(f+BLOCK/2),sizeof(f)/2);
     mhjack_process_callback(BLOCK,NULL);
     for (i=0; i<BLOCK/2; i++) {
	  g_assert_cmpfloat(out_data[0][i],==,BLOCK/2+i+1);
	  g_assert_cmpfloat(out_data[1][i],==,-out_data[0][i]);
     }
     g_assert_cmpint(mhjack_get_xrun_count(),==,2);
     g_assert_cmpint(stub_message_count,==,0);
     mhjack_output_play(NULL,0);
     g_assert_cmpint(stub_message_count,==,1);
     teardown();
}

/* A channel without a port is silent, and doesn't change the others. A mono
 * file with a missing port has no port at all. */
static void test_record_missing_port(void)
{
     guint channels, missing, i, j;
     float f[2*BLOCK];
     for (channels=1; channels<=2; channels++)
	  for (missing=0; missing<channels; missing++) {
	       setup(MHJACK_REC);
	       mhjack.current_format.channels = channels;
	       mhjack.current_format.samplebytes = channels*sizeof(float);
	       mhjack.inports[missing] = NULL;
	       for (j=0; j<5; j++) {
		    send_block();
		    mhjack_input_store(recorded);
		    g_assert_cmpint(ringbuf_dequeue(recorded,f,sizeof(f)),==,
				    BLOCK*channels*sizeof(float));
		    for (i=0; i<BLOCK*channels; i++)
			 g_assert_cmpfloat(f[i],==,i%channels == missing ? 0 :
					   in_data[i%channels][i/channels]);
	       }
	       teardown();
	  }
}

/* Moving the position, playing to the end and stopping */
static void test_play_missing_port(void)
{
     guint channels, missing, i, j;
     float f[2*BLOCK];
     for (channels=1; channels<=2; channels++)
	  for (missing=0; missing<channels; missing++) {
	       setup(MHJACK_PLAY);
	       mhjack.current_format.channels = channels;
	       mhjack.current_format.samplebytes = channels*sizeof(float);
	       mhjack.outports[missing] = NULL;
	       for (j=1; j<=2; j++) {
		    for (i=0; i<BLOCK*channels; i++) f[i] = j;
		    mhjack_clear_buffers();
		    g_assert_cmpint(mhjack_output_play(
					 (gchar *)f,BLOCK*channels*sizeof(float)),
				    ==,BLOCK*channels*sizeof(float));
	       }
	       g_assert_cmpint(mhjack_output_play(NULL,0),>,0);
	       /* Only the second block is played */
	       mhjack_process_callback(BLOCK,NULL);
	       if (channels == 2)
		    for (i=0; i<BLOCK; i++)
			 g_assert_cmpfloat(out_data[!missing][i],==,2);
	       g_assert_cmpint(mhjack_output_play(NULL,0),==,0);
	       /* Hangs if it isn't empty */
	       mhjack_output_stop(TRUE);
	       teardown();
	  }
}

static void fill(void)
{
     float f[2*BLOCK] = {};
     mhjack.refill = TRUE;
     while (mhjack_output_play((char *)f,sizeof(f)) > 0) { }
     g_assert_cmpint(mhjack_ringbuffer_space(TRUE),>,2*BLOCK);
}

static void test_stop(gconstpointer server_gone)
{
     int flush;
     gint64 t;
     for (flush=0; flush<2; flush++) {
	  setup(0);
	  fill();
	  callback_runs = (server_gone == NULL);
	  t = g_get_monotonic_time();
	  g_assert_cmpint(mhjack_output_stop(flush),==,flush);
	  g_assert_cmpint(g_get_monotonic_time()-t,<,1000000);
	  if (callback_runs)
	       g_assert_cmpint(mhjack_ringbuffer_space(TRUE),==,0);
	  g_assert_cmpint(mhjack.procctrl & MHJACK_PLAY,==,0);
	  callback_runs = FALSE;
	  teardown();
     }
}

/* Changing the settings while the driver is connected */
static void test_settings(void)
{
     g_autofree gchar *home = g_dir_make_tmp("mhwaveedit-test-XXXXXX",NULL);
     g_autofree gchar *dir = g_build_filename(home,".mhwaveedit",NULL);
     jack_port_t *p;
     guint i;
     g_setenv("HOME",home,TRUE);
     inifile_init();
     memset(&mhjack,0,sizeof(mhjack));
     mhjack.myself = (jack_client_t *)&mhjack;
     stub_message_count = 0;

     mhjack_settings_changed();
     g_assert_cmpint(g_slist_length(ports),==,4);
     g_assert_true(name_used("inL") && name_used("inR") &&
		   name_used("outL") && name_used("outR"));

     /* A connection must survive a new name */
     p = mhjack.outports[1];
     inifile_set("jackOutport2","right");
     inifile_set_guint32("jackMaxportsIn",0);
     inifile_set_guint32("jackMaxportsOut",3);
     mhjack_settings_changed();
     g_assert_true(mhjack.outports[1] == p);
     g_assert_true(name_used("right") && name_used("out3"));
     g_assert_null(mhjack.inports[0]);
     g_assert_null(mhjack.inports[1]);
     g_assert_cmpint(g_slist_length(ports),==,3);
     g_assert_cmpint(stub_message_count,==,0);

     /* Two ports with the same name */
     inifile_set("jackOutport2","outL");
     mhjack_settings_changed();
     g_assert_cmpint(stub_message_count,==,1);
     g_assert_cmpstr(jack_port_short_name(p),==,"right");
     inifile_set("jackOutport2","right");
     inifile_set("jackInport1","right");
     inifile_set_guint32("jackMaxportsIn",1);
     mhjack_settings_changed();
     g_assert_cmpint(stub_message_count,==,2);
     g_assert_null(mhjack.inports[0]);
     /* Without the other port, the name is free */
     inifile_set_guint32("jackMaxportsOut",1);
     mhjack_settings_changed();
     g_assert_cmpint(stub_message_count,==,2);
     g_assert_nonnull(mhjack.inports[0]);
     g_assert_cmpint(g_slist_length(ports),==,2);

     jack_port_unregister(mhjack.myself,mhjack.inports[0]);
     jack_port_unregister(mhjack.myself,mhjack.outports[0]);
     g_assert_null(ports);
     g_free(mhjack.client_name);
     for (i=0; i<ARRAY_LENGTH(mhjack.inportnames); i++) {
	  g_free(mhjack.inportnames[i]);
	  g_free(mhjack.outportnames[i]);
     }
     memset(&mhjack,0,sizeof(mhjack));
     stub_message_count = 0;
     g_rmdir(dir);
     g_rmdir(home);
}

int main(int argc, char **argv)
{
     g_test_init(&argc,&argv,NULL);
     g_test_add_func("/jack/settings",test_settings);
     floating_point_check();
     g_test_add_func("/jack/record-overrun",test_record_overrun);
     g_test_add_func("/jack/record-during-read",test_record_during_read);
     g_test_add_func("/jack/play-during-write",test_play_during_write);
     g_test_add_func("/jack/record-missing-port",test_record_missing_port);
     g_test_add_func("/jack/play-missing-port",test_play_missing_port);
     g_test_add_data_func("/jack/stop",NULL,test_stop);
     g_test_add_data_func("/jack/stop-server-gone","",test_stop);
     return g_test_run();
}
