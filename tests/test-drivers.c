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


/* Tests for the sample formats of the ALSA and PulseAudio drivers. They need no
 * sound card and no server. */

#include <config.h>

#include "inifile.h"
#include "sound.h"
#include "coreui.h"
#include "gettext.h"
#include "mainloop.h"

#ifdef HAVE_ALSALIB
#include "../src/sound-alsalib.c"

static void test_alsa(void)
{
     Dataformat f = { .type = DATAFORMAT_PCM, .samplerate = 44100, .channels = 2 };
     snd_pcm_format_t a;
     int i;
     for (i=0; i<24; i++) {
	  f.samplesize = MIN(i/4+1,4);
	  f.packing = MAX(i/4-3,0);
	  f.samplebytes = f.samplesize * f.channels;
	  f.sign = i & 1;
	  f.bigendian = (i & 2) != 0;
	  a = alsa_get_format(&f);
	  g_assert_cmpint(snd_pcm_format_physical_width(a),==,8*f.samplesize);
	  g_assert_cmpint(snd_pcm_format_width(a),==,
			  f.packing == 2 ? 24 : 8*f.samplesize);
	  g_assert_cmpint(snd_pcm_format_signed(a),==,f.sign);
	  if (f.samplesize > 1)
	       g_assert_cmpint(snd_pcm_format_big_endian(a),==,f.bigendian);
     }
}
#endif

#ifdef HAVE_PULSEAUDIO
#include "../src/sound-pulse.c"

/* Each format must stay the same when it is translated there and back */
static void test_pulse(void)
{
     static const pa_sample_format_t formats[] = {
	  PA_SAMPLE_U8, PA_SAMPLE_S16LE, PA_SAMPLE_S16BE, PA_SAMPLE_S24LE,
	  PA_SAMPLE_S24BE, PA_SAMPLE_S24_32LE, PA_SAMPLE_S24_32BE,
	  PA_SAMPLE_S32LE, PA_SAMPLE_S32BE, PA_SAMPLE_FLOAT32LE,
	  PA_SAMPLE_FLOAT32BE
     };
     pa_sample_spec in = { .rate = 44100, .channels = 2 }, out;
     Dataformat f = { 0 };
     guint i;
     floating_point_check();
     for (i=0; i<ARRAY_LENGTH(formats); i++) {
	  in.format = formats[i];
	  g_assert_false(pa_format_from_pulse(&in,&f));
	  g_assert_cmpint(f.samplesize*f.channels,==,pa_frame_size(&in));
	  g_assert_false(format_to_pulse(&f,&out));
	  g_assert_cmpstr(pa_sample_format_to_string(out.format),==,
			  pa_sample_format_to_string(in.format));
     }
}
#endif

int main(int argc, char **argv)
{
     g_test_init(&argc,&argv,NULL);
#ifdef HAVE_ALSALIB
     g_test_add_func("/drivers/alsa",test_alsa);
#endif
#ifdef HAVE_PULSEAUDIO
     g_test_add_func("/drivers/pulse",test_pulse);
#endif
     return g_test_run();
}
