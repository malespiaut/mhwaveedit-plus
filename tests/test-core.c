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

/* Tests for the core library. They need no display, no sound and no files
 * outside a temporary directory.
 *
 * A test for a known bug calls g_test_incomplete() with the issue number while
 * the bug is there. Meson counts that as an expected failure. */

#include <config.h>

#include <locale.h>
#include <math.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#ifdef __linux__
#include <errno.h>
#include <sys/xattr.h>
#endif
#include <unistd.h>
#include <glib/gstdio.h>
#ifdef HAVE_LIBSNDFILE
#include <sndfile.h>
#endif
#include "chunk.h"
#include "document.h"
#include "efile.h"
#include "filetypes.h"
#include "inifile.h"
#include "pipe.h"
#include "player.h"
#include "rateconv.h"
#include "rateest.h"
#include "session.h"
#include "sox.h"
#include "tempfile.h"
#include "util.h"
#include "viewcachedraw.h"
#include "stubs.h"
/* The drivers are included in sound.c, which needs GTK */
#include "../src/sound-dummy.c"

/* ---- Helpers ---- */

/* The host's 16-bit format, so samples can be handled as gint16 */
static Dataformat s16_mono = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .channels = 1, .samplebytes = 2, .sign = TRUE, .bigendian = IS_BIGENDIAN
};
static Dataformat s16_stereo = {
     .type = DATAFORMAT_PCM, .samplerate = 44100, .samplesize = 2,
     .channels = 2, .samplebytes = 4, .sign = TRUE, .bigendian = IS_BIGENDIAN
};

static Chunk *new_chunk(Dataformat *format, gconstpointer data, guint size)
{
     return g_object_ref_sink(
	  chunk_new_from_datasource(
	       datasource_new_from_data(g_memdup2(data,size),format,size)));
}

/* Takes over the floating reference of c */
static void assert_chunk(Chunk *c, Dataformat *format, gconstpointer data,
			 guint size)
{
     gchar *buf;
     guint i=0;
     off_t clipcount = 0;

     g_assert_nonnull(c);
     g_object_ref_sink(c);
     g_assert_true(dataformat_equal(&(c->format),format));
     g_assert_cmpint(c->format.samplebytes,==,
		     c->format.samplesize * c->format.channels);
     g_assert_cmpint(c->size,==,size);
     g_assert_cmpint(c->length,==,size/format->samplebytes);

     /* Ask for more than there is, to detect extra data */
     buf = g_malloc(size+100);
     g_assert_nonnull(chunk_open(c));
     if (c->length > 0)
	  i = chunk_read_array(c,0,size+100,buf,DITHER_NONE,&clipcount);
     chunk_close(c);
     g_assert_cmpmem(buf,i,data,size);
     g_assert_cmpint(clipcount,==,0);
     g_free(buf);
     g_object_unref(c);
}

#define assert_s16(c,...) do { \
     static const gint16 expected[] = { __VA_ARGS__ }; \
     assert_chunk(c,&s16_mono,expected,sizeof(expected)); } while (0)

/* Everything must be freed and no unexpected message shown. */
static void assert_clean(void)
{
     g_assert_cmpint(chunk_alive_count(),==,0);
     g_assert_cmpint(datasource_count(),==,0);
     g_assert_cmpint(stub_message_count,==,0);
}

/* ---- Chunk ---- */

/* A chunk with samples 0..9 in three parts, where the middle one starts
 * inside its datasource. */
static Chunk *split_chunk(void)
{
     static const gint16 a[] = { 0,1,2 }, b[] = { 99,3,4,5,6,99 },
	  c[] = { 7,8,9 };
     Chunk *ca = new_chunk(&s16_mono,a,sizeof(a));
     Chunk *cb = new_chunk(&s16_mono,b,sizeof(b));
     Chunk *cc = new_chunk(&s16_mono,c,sizeof(c));
     Chunk *part = g_object_ref_sink(chunk_get_part(cb,1,4));
     Chunk *ab = g_object_ref_sink(chunk_append(ca,part));
     Chunk *r = g_object_ref_sink(chunk_append(ab,cc));
     g_object_unref(ca);
     g_object_unref(cb);
     g_object_unref(cc);
     g_object_unref(part);
     g_object_unref(ab);
     return r;
}

/* Try every position and length, to cover all ways to cut the parts. */
static void test_chunk_edit(void)
{
     static const gint16 orig[] = { 0,1,2,3,4,5,6,7,8,9 },
	  ins[] = { 100,101,102 };
     const guint n = G_N_ELEMENTS(orig), sz = sizeof(gint16);
     gint16 expected[G_N_ELEMENTS(orig)+G_N_ELEMENTS(ins)];
     Chunk *c = split_chunk(), *part = new_chunk(&s16_mono,ins,sizeof(ins));
     guint start,len;

     g_assert_cmpint(g_list_length(c->parts),==,3);

     for (start=0; start<=n; start++) {
	  memcpy(expected,orig,start*sz);
	  memcpy(expected+start,ins,sizeof(ins));
	  memcpy(expected+start+G_N_ELEMENTS(ins),orig+start,(n-start)*sz);
	  assert_chunk(chunk_insert(c,part,start),&s16_mono,expected,
		       sizeof(orig)+sizeof(ins));

	  for (len=0; len<=n-start; len++) {
	       assert_chunk(chunk_get_part(c,start,len),&s16_mono,orig+start,
			    len*sz);

	       memcpy(expected,orig,start*sz);
	       memcpy(expected+start,orig+start+len,(n-start-len)*sz);
	       assert_chunk(chunk_remove_part(c,start,len),&s16_mono,expected,
			    (n-len)*sz);

	       memcpy(expected+start,ins,sizeof(ins));
	       memcpy(expected+start+G_N_ELEMENTS(ins),orig+start+len,
		      (n-start-len)*sz);
	       assert_chunk(chunk_replace_part(c,start,len,part),&s16_mono,
			    expected,(n-len)*sz+sizeof(ins));
	  }
     }

     /* The original must not change, and the length is limited to the end */
     assert_chunk(chunk_get_part(c,0,n+5),&s16_mono,orig,sizeof(orig));
     assert_chunk(chunk_get_part(c,n,5),&s16_mono,NULL,0);
     g_object_unref(c);
     g_object_unref(part);
     assert_clean();
}

static void test_chunk_mix(void)
{
     static const gint16 a[] = { 1000,-1000,32767,0,5 }, b[] = { 500,-500,-1 },
	  loud[] = { 30000,-30000 };
     Chunk *ca = new_chunk(&s16_mono,a,sizeof(a));
     Chunk *cb = new_chunk(&s16_mono,b,sizeof(b));
     Chunk *cl = new_chunk(&s16_mono,loud,sizeof(loud));

     /* The rest of the longest one is appended unchanged */
     assert_s16(chunk_mix(ca,cb,DITHER_NONE,NULL),1500,-1500,32766,0,5);
     assert_s16(chunk_mix(cb,ca,DITHER_NONE,NULL),1500,-1500,32766,0,5);
     g_assert_cmpint(stub_message_count,==,0);

     /* Clipping gives a warning */
     object_sink(chunk_mix(cl,cl,DITHER_NONE,NULL));
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;

     g_object_unref(ca);
     g_object_unref(cb);
     g_object_unref(cl);
     assert_clean();
}

/* The same steps as a mix paste with the cursor at the end of the file */
static void test_chunk_mix_at_end(void)
{
     static const gint16 clip[] = { 7,8,9 };
     Chunk *c = split_chunk(), *cclip = new_chunk(&s16_mono,clip,sizeof(clip));
     Chunk *part = g_object_ref_sink(chunk_get_part(c,c->length,3));
     Chunk *mix;

     g_assert_cmpint(part->length,==,0);
     mix = g_object_ref_sink(chunk_mix(part,cclip,DITHER_NONE,NULL));
     assert_s16(chunk_replace_part(c,c->length,part->length,mix),
		0,1,2,3,4,5,6,7,8,9,7,8,9);
     g_object_unref(mix);
     g_object_unref(part);
     g_object_unref(cclip);
     g_object_unref(c);
     assert_clean();
}

/* Processed data that is too long for the memory buffer goes to a file */
static void test_chunk_mix_tempfile(void)
{
     const guint n = INI_SETTING_REALMAX_DEFAULT, size = n*sizeof(gint16);
     gint16 *a = g_malloc(size), *b = g_malloc(size), *sum = g_malloc(size);
     Chunk *ca,*cb;
     guint i;

     for (i=0; i<n; i++) {
	  a[i] = i%20001 - 10000;
	  b[i] = i%30011 - 15000;
	  sum[i] = a[i] + b[i];
     }
     ca = new_chunk(&s16_mono,a,size);
     cb = new_chunk(&s16_mono,b,size);
     assert_chunk(chunk_mix(ca,cb,DITHER_NONE,NULL),&s16_mono,sum,size);
     g_object_unref(ca);
     g_object_unref(cb);
     g_free(a);
     g_free(b);
     g_free(sum);
     assert_clean();
}

static void test_chunk_channels(void)
{
     static const gint16 stereo[] = { 1,-10, 2,-20, 3,-30 };
     static const gint16 swapped[] = { -10,1, -20,2, -30,3 };
     static const gint16 copied[] = { 1,1,-10, 2,2,-20, 3,3,-30 };
     static const gint16 silent_first[] = { 0,1, 0,2, 0,3 };
     static const gint16 mono_to_stereo[] = { 0,0, 1,1, 2,2, 3,3, 4,4,
					      5,5, 6,6, 7,7, 8,8, 9,9 };
     /* Rows are the inputs, columns the outputs */
     gboolean swap_map[] = { FALSE,TRUE, TRUE,FALSE };
     gboolean silence_map[] = { FALSE,TRUE, FALSE,FALSE };
     Dataformat three = s16_stereo;
     Chunk *c = new_chunk(&s16_stereo,stereo,sizeof(stereo));
     Chunk *mono = split_chunk();

     three.channels = 3;
     three.samplebytes = 6;

     assert_chunk(chunk_copy_channel(c,0,DITHER_NONE,NULL),&three,copied,
		  sizeof(copied));
     assert_s16(chunk_convert_channels(c,1),1,2,3);
     assert_chunk(chunk_convert_channels(mono,2),&s16_stereo,mono_to_stereo,
		  sizeof(mono_to_stereo));

     assert_chunk(chunk_remap_channels(c,2,swap_map,DITHER_NONE,NULL),
		  &s16_stereo,swapped,sizeof(swapped));
     assert_chunk(chunk_remap_channels(c,2,silence_map,DITHER_NONE,NULL),
		  &s16_stereo,silent_first,sizeof(silent_first));
     /* Two inputs in one output are added */
     assert_s16(chunk_onechannel(c,DITHER_NONE,NULL),-9,-18,-27);

     g_object_unref(c);
     g_object_unref(mono);
     assert_clean();
}

/* The buffers must have room for a frame of any size */
static void test_chunk_many_channels(void)
{
     static const struct { guint channels,frames; } sizes[] = {
	  { 9,10 }, { 9,8000 }, { 40,8000 }, { 2100,10 }, { 2100,40 }
     };
     Dataformat fmt = s16_stereo,half;
     gint16 *data,*expected;
     guint i,j,n,size;
     Chunk *c;

     for (i=0; i<G_N_ELEMENTS(sizes); i++) {
	  fmt.channels = sizes[i].channels;
	  fmt.samplebytes = fmt.samplesize * fmt.channels;
	  n = sizes[i].frames * fmt.channels;
	  size = n * sizeof(gint16);
	  data = g_new(gint16,n);
	  expected = g_new(gint16,n);
	  for (j=0; j<n; j++) data[j] = 100 + j%fmt.channels;
	  c = new_chunk(&fmt,data,size);

	  /* Drops every other frame, and all frames are the same */
	  half = fmt;
	  half.samplerate = 22050;
	  assert_chunk(chunk_convert_samplerate(c,22050,"repeat",DITHER_NONE,
						NULL),&half,data,size/2);

	  /* The first and last frame are the same, so the ramp is constant */
	  assert_chunk(chunk_interpolate_endpoints(c,TRUE,DITHER_NONE,NULL),
		       &fmt,data,size);

	  for (j=0; j<n; j++) expected[j] = 2*data[j];
	  assert_chunk(chunk_amplify(c,2.0,DITHER_NONE,NULL),&fmt,expected,
		       size);
	  assert_chunk(chunk_mix(c,c,DITHER_NONE,NULL),&fmt,expected,size);
	  chunk_filter_use_floating_tempfiles = FALSE;
	  assert_chunk(chunk_amplify(c,2.0,DITHER_NONE,NULL),&fmt,expected,
		       size);
	  chunk_filter_use_floating_tempfiles = TRUE;

	  g_assert_cmpfloat_with_epsilon(chunk_peak_level(c,NULL),
					 (99+fmt.channels)/32768.0,0.0001);

#ifdef HAVE_LIBSAMPLERATE
	  /* Zero order hold, the best converters have a channel limit */
	  Chunk *r = chunk_convert_samplerate(c,22050,"src4",DITHER_NONE,NULL);
	  g_assert_nonnull(r);
	  g_assert_cmpint(r->format.channels,==,fmt.channels);
	  g_assert_cmpint(r->length,>,0);
	  object_sink(r);
#endif

	  g_object_unref(c);
	  g_free(data);
	  g_free(expected);
     }
     assert_clean();
}

static void test_chunk_sandwich(void)
{
     static const gint16 a[] = { 1,2,3 }, b[] = { 10,20,30,40 };
     static const gint16 expected[] = { 0,10, 1,20, 2,30, 3,40 };
     static const gint16 expected2[] = { 1,0, 2,0, 3,10, 0,20, 0,30, 0,40 };
     Chunk *ca = new_chunk(&s16_mono,a,sizeof(a));
     Chunk *cb = new_chunk(&s16_mono,b,sizeof(b));
     off_t align;

     assert_chunk(chunk_sandwich(ca,cb,0,1,&align,DITHER_NONE,NULL),
		  &s16_stereo,expected,sizeof(expected));
     g_assert_cmpint(align,==,1);
     assert_chunk(chunk_sandwich(ca,cb,2,0,&align,DITHER_NONE,NULL),
		  &s16_stereo,expected2,sizeof(expected2));
     g_assert_cmpint(align,==,2);

     g_object_unref(ca);
     g_object_unref(cb);
     assert_clean();
}

/* Lengths and positions that don't fit in 32 bits. The audio is silence, so this
 * needs no memory or disk. */
static void test_chunk_large(void)
{
     const off_t len = 3000000000;
     Chunk *a = g_object_ref_sink(chunk_new_empty(&s16_mono,len));
     Chunk *b = g_object_ref_sink(chunk_new_empty(&s16_mono,len));
     Chunk *c;
     off_t align;

     /* Only 10 samples have to be combined */
     c = g_object_ref_sink(chunk_sandwich(a,b,0,len-10,&align,DITHER_NONE,
					  NULL));
     g_assert_cmpint(align,==,len-10);
     g_assert_cmpint(c->length,==,2*len-10);
     g_assert_cmpint(c->size,==,c->length*4);
     g_object_unref(c);

     c = g_object_ref_sink(chunk_sandwich(a,b,len-10,0,&align,DITHER_NONE,
					  NULL));
     g_assert_cmpint(align,==,len-10);
     g_assert_cmpint(c->length,==,2*len-10);
     g_object_unref(c);

     g_object_unref(a);
     g_object_unref(b);

     /* 2205000000 is not a multiple of 256, as large floats are */
     a = g_object_ref_sink(chunk_new_silent(&s16_mono,50000.0));
     g_assert_cmpint(a->length,==,(off_t)50000*s16_mono.samplerate);
     g_object_unref(a);
     a = g_object_ref_sink(chunk_new_silent(&s16_mono,0.7));
     g_assert_cmpint(a->length,==,s16_mono.samplerate*7/10);
     g_object_unref(a);
     /* More digits than a float has */
     a = g_object_ref_sink(chunk_new_silent(&s16_mono,50000.0001));
     g_assert_cmpint(a->length,==,(off_t)50000*s16_mono.samplerate+
		     s16_mono.samplerate/10000);
     g_object_unref(a);
     assert_clean();
}

/* The peak level search stops at the first sample at full level. That must not
 * look like an error, or "Normalize to..." does nothing. */
static void test_chunk_peak_level(void)
{
     static const gint16 full[][3] = {
	  { 100,-32768,5 }, { 100,32767,5 }, { -32768,32767,0 },
	  { 32767,-32768,0 }
     };
     static const sample_t loud[] = { 0.5,1.0,-2.0 };
     Dataformat f = dataformat_sample_t;
     Chunk *c,*d;
     ChunkHandle *ch;
     sample_t buf[3];
     off_t clipcount = 0;
     guint i,j;

     for (sample_convert_mode=0; sample_convert_mode<=CONVERT_MODE_MAX;
	  sample_convert_mode++)
	  for (i=0; i<G_N_ELEMENTS(full); i++) {
	       c = new_chunk(&s16_mono,full[i],sizeof(full[i]));
	       g_assert_cmpfloat_with_epsilon(chunk_peak_level(c,NULL),1.0,
					      0.0001);
	       d = g_object_ref_sink(chunk_amplify(
					  c,0.5/chunk_peak_level(c,NULL),
					  DITHER_NONE,NULL));
	       ch = chunk_open(d);
	       g_assert_cmpint(chunk_read_array_fp(ch,0,3,buf,DITHER_NONE,
						   &clipcount),==,3);
	       chunk_close(ch);
	       for (j=0; j<3; j++)
		    g_assert_cmpfloat_with_epsilon(
			 buf[j],full[i][j]/65536.0,0.0001);
	       g_object_unref(d);
	       g_object_unref(c);
	  }
     sample_convert_mode = CONVERT_MODE_NOOFFS;

     /* The result of an effect on PCM data can be louder than full level */
     f.samplerate = 44100;
     f.channels = 1;
     f.samplebytes = f.samplesize;
     c = new_chunk(&f,loud,sizeof(loud));
     d = g_object_ref_sink(chunk_convert_sampletype(c,&s16_mono));
     g_assert_cmpfloat_with_epsilon(chunk_peak_level(d,NULL),2.0,0.0001);
     stub_cancel = TRUE;
     g_assert_cmpfloat(chunk_peak_level(d,NULL),<,0.0);
     stub_cancel = FALSE;
     g_object_unref(d);
     g_object_unref(c);
     assert_clean();
}

/* ---- Format conversion ---- */

/* The same five samples in every PCM format, as bytes */
static const struct {
     guint samplesize;
     int packing;
     gboolean sign,bigendian;
     guint8 data[20];
} pcm_formats[] = {
     { 1,0,TRUE, FALSE,{ 0x80,0xC0,0x00,0x40,0x7F } },
     { 1,0,FALSE,FALSE,{ 0x00,0x40,0x80,0xC0,0xFF } },
     { 2,0,TRUE, FALSE,{ 0,0x80, 0,0xC0, 0,0, 0,0x40, 0,0x7F } },
     { 2,0,TRUE, TRUE, { 0x80,0, 0xC0,0, 0,0, 0x40,0, 0x7F,0 } },
     { 2,0,FALSE,FALSE,{ 0,0, 0,0x40, 0,0x80, 0,0xC0, 0,0xFF } },
     { 2,0,FALSE,TRUE, { 0,0, 0x40,0, 0x80,0, 0xC0,0, 0xFF,0 } },
     { 3,0,TRUE, FALSE,{ 0,0,0x80, 0,0,0xC0, 0,0,0, 0,0,0x40, 0,0,0x7F } },
     { 3,0,TRUE, TRUE, { 0x80,0,0, 0xC0,0,0, 0,0,0, 0x40,0,0, 0x7F,0,0 } },
     { 3,0,FALSE,FALSE,{ 0,0,0, 0,0,0x40, 0,0,0x80, 0,0,0xC0, 0,0,0xFF } },
     { 3,0,FALSE,TRUE, { 0,0,0, 0x40,0,0, 0x80,0,0, 0xC0,0,0, 0xFF,0,0 } },
     { 4,0,TRUE, FALSE,{ 0,0,0,0x80, 0,0,0,0xC0, 0,0,0,0, 0,0,0,0x40,
			 0,0,0,0x7F } },
     { 4,0,TRUE, TRUE, { 0x80,0,0,0, 0xC0,0,0,0, 0,0,0,0, 0x40,0,0,0,
			 0x7F,0,0,0 } },
     { 4,0,FALSE,FALSE,{ 0,0,0,0, 0,0,0,0x40, 0,0,0,0x80, 0,0,0,0xC0,
			 0,0,0,0xFF } },
     { 4,1,TRUE, FALSE,{ 0,0,0,0x80, 0,0,0,0xC0, 0,0,0,0, 0,0,0,0x40,
			 0,0,0,0x7F } },
     { 4,1,FALSE,FALSE,{ 0,0,0,0, 0,0,0,0x40, 0,0,0,0x80, 0,0,0,0xC0,
			 0,0,0,0xFF } },
     { 4,2,FALSE,FALSE,{ 0,0,0,0, 0,0,0x40,0, 0,0,0x80,0, 0,0,0xC0,0,
			 0,0,0xFF,0 } },
};

static void test_convert_pcm(void)
{
     Dataformat f[G_N_ELEMENTS(pcm_formats)];
     Chunk *c;
     guint i,j;

     for (i=0; i<G_N_ELEMENTS(f); i++) {
	  f[i] = s16_mono;
	  f[i].samplesize = f[i].samplebytes = pcm_formats[i].samplesize;
	  f[i].packing = pcm_formats[i].packing;
	  f[i].sign = pcm_formats[i].sign;
	  f[i].bigendian = pcm_formats[i].bigendian;
     }

     for (i=0; i<G_N_ELEMENTS(f); i++) {
	  c = new_chunk(f+i,pcm_formats[i].data,5*f[i].samplesize);
	  for (j=0; j<G_N_ELEMENTS(f); j++) {
	       if (i == j) continue;
	       g_test_message("format %d to %d",i,j);
	       assert_chunk(chunk_convert_sampletype(c,f+j),f+j,
			    pcm_formats[j].data,5*f[j].samplesize);
	  }
	  g_object_unref(c);
     }
     assert_clean();
}

/* All 16-bit values must survive a conversion to a larger format and back */
static void test_convert_roundtrip(void)
{
     static const struct { int type; guint samplesize; } larger[] = {
	  { DATAFORMAT_PCM,3 }, { DATAFORMAT_PCM,4 },
	  { DATAFORMAT_FLOAT,sizeof(float) },
	  { DATAFORMAT_FLOAT,sizeof(double) }
     };
     gint16 *all = g_new(gint16,65536);
     Chunk *c,*d;
     Dataformat f;
     guint i;

     for (i=0; i<65536; i++) all[i] = (gint)i - 32768;
     c = new_chunk(&s16_mono,all,65536*sizeof(gint16));
     for (i=0; i<G_N_ELEMENTS(larger); i++) {
	  f = s16_mono;
	  f.type = larger[i].type;
	  f.samplesize = f.samplebytes = larger[i].samplesize;
	  d = g_object_ref_sink(chunk_convert_sampletype(c,&f));
	  assert_chunk(chunk_convert_sampletype(d,&s16_mono),&s16_mono,all,
		       65536*sizeof(gint16));
	  g_object_unref(d);
     }
     g_object_unref(c);
     g_free(all);
     assert_clean();
}

/* Samples below -1.0 must become the lowest value, which is the first sample in
 * pcm_formats */
static void test_convert_clip_low(void)
{
     static const int modes[] = { CONVERT_MODE_NOOFFS,CONVERT_MODE_BIASED };
     float in_s[] = { -1.01,-1.5,-3.0 };
     double in_d[] = { -1.01,-1.5,-3.0 };
     guint8 out[3*4];
     Dataformat fs = dataformat_single, fd = dataformat_single, f = s16_mono;
     guint i,j,k,size;

     fd.samplesize = fd.samplebytes = sizeof(double);
     for (i=0; i<G_N_ELEMENTS(pcm_formats); i++) {
	  size = pcm_formats[i].samplesize;
	  f.samplesize = f.samplebytes = size;
	  f.packing = pcm_formats[i].packing;
	  f.sign = pcm_formats[i].sign;
	  f.bigendian = pcm_formats[i].bigendian;
	  for (j=0; j<2*G_N_ELEMENTS(modes); j++) {
	       g_test_message("format %d, case %d",i,j);
	       sample_convert_mode = modes[j/2];
	       if (j & 1)
		    convert_array(in_d,&fd,out,&f,3,DITHER_NONE,NULL);
	       else
		    convert_array(in_s,&fs,out,&f,3,DITHER_NONE,NULL);
	       for (k=0; k<3; k++)
		    g_assert_cmpmem(out+k*size,size,pcm_formats[i].data,size);
	  }
     }
     sample_convert_mode = CONVERT_MODE_NOOFFS;
}

/* The third sample in pcm_formats is silence. One step above it must be louder
 * than silent_float_value(). */
static void test_convert_silence(void)
{
     sample_t s;
     Dataformat f = s16_mono;
     guint i,size,bits;

     for (i=0; i<G_N_ELEMENTS(pcm_formats); i++) {
	  g_test_message("format %d",i);
	  size = pcm_formats[i].samplesize;
	  bits = pcm_formats[i].packing ? 24 : 8*size;
	  f.samplesize = f.samplebytes = size;
	  f.packing = pcm_formats[i].packing;
	  f.sign = pcm_formats[i].sign;
	  f.bigendian = pcm_formats[i].bigendian;
	  for (sample_convert_mode=0; sample_convert_mode<=CONVERT_MODE_MAX;
	       sample_convert_mode++) {
	       convert_array((void *)(pcm_formats[i].data+2*size),&f,&s,
			     &dataformat_sample_t,1,DITHER_NONE,NULL);
	       g_assert_cmpfloat(fabs(s),<=,silent_float_value(&f));
	       g_assert_cmpfloat(silent_float_value(&f),<,ldexp(1.5,-(int)bits));
	  }
     }
     sample_convert_mode = CONVERT_MODE_BIASED;
     g_assert_cmpfloat(silent_float_value(&dataformat_sample_t),==,0.0);
     sample_convert_mode = CONVERT_MODE_NOOFFS;
     g_assert_cmpfloat(silent_float_value(&s16_mono),==,0.0);
}

static void test_convert_float(void)
{
     static const struct { int mode; gint16 out[5]; } expected[] = {
	  { CONVERT_MODE_NOOFFS, { 32767,-32767,0,32767,-32768 } },
	  { CONVERT_MODE_BIASED, { 32767,-32768,0,32767,-32768 } }
     };
     sample_t in[] = { 1.0,-1.0,0.0,1.5,-1.5 };
     gint16 out[5];
     off_t clipcount;
     guint i;

     for (i=0; i<G_N_ELEMENTS(expected); i++) {
	  sample_convert_mode = expected[i].mode;
	  clipcount = 0;
	  convert_array(in,&dataformat_sample_t,out,&s16_mono,5,DITHER_NONE,
			&clipcount);
	  g_assert_cmpmem(out,sizeof(out),expected[i].out,sizeof(out));
	  g_assert_cmpint(clipcount,==,2);
     }
     sample_convert_mode = CONVERT_MODE_NOOFFS;
}

/* ---- Document ---- */

static void count_signal(Document *d, gpointer counter)
{
     (*(int *)counter)++;
}

static Document *new_document(void)
{
     Chunk *c = split_chunk();
     Document *d = g_object_ref_sink(document_new_with_chunk(c,NULL,NULL));
     g_object_unref(c);
     return d;
}

static void free_document(Document *d)
{
     g_object_unref(d);
     g_assert_cmpint(list_object_get_size(document_objects),==,0);
     assert_clean();
}

#define assert_selection(d,s,e) do { \
     g_assert_cmpint((d)->selstart,==,s); \
     g_assert_cmpint((d)->selend,==,e); } while (0)

/* The same steps as the Delete command, and zooming, in a very long file */
static void test_document_large(void)
{
     const off_t len = 3000000001;
     Document *d = g_object_ref_sink(document_new_with_chunk(
	  chunk_new_empty(&s16_mono,len),NULL,NULL));

     document_set_mark(d,"m",len-1);
     document_set_cursor(d,len-2);
     document_set_selection(d,10,len-10);
     document_update(d,chunk_remove_part(d->chunk,10,len-20),10,-(len-20));
     g_assert_cmpint(d->chunk->length,==,20);
     g_assert_cmpint(d->cursorpos,==,18);
     g_assert_cmpint(document_get_mark(d,"m"),==,19);
     document_undo(d);
     g_assert_cmpint(d->chunk->length,==,len);
     assert_selection(d,10,len-10);
     g_assert_cmpint(document_get_mark(d,"m"),==,len-1);

     /* What the zoom slider does when it goes back to the start */
     document_set_view(d,1000,2000);
     document_zoom(d,1000.0/len,FALSE);
     g_assert_cmpint(d->viewstart,==,0);
     g_assert_cmpint(d->viewend,==,len);
     free_document(d);
}

static void test_document_update(void)
{
     static const gint16 ins[] = { 100,101,102 };
     Document *d = new_document();
     Chunk *part = new_chunk(&s16_mono,ins,sizeof(ins));
     int changes = 0;

     g_signal_connect(d,"state-changed",G_CALLBACK(count_signal),&changes);
     g_assert_cmpint(d->viewend,==,10);
     g_assert_false(document_can_undo(d));
     document_set_selection(d,5,7);
     document_set_mark(d,"before",2);
     document_set_mark(d,"after",8);
     document_set_cursor(d,6);

     /* An insert moves what is after it */
     changes = 0;
     document_update(d,chunk_insert(d->chunk,part,4),4,3);
     g_assert_cmpint(changes,==,1);
     assert_s16(d->chunk,0,1,2,3,100,101,102,4,5,6,7,8,9);
     assert_selection(d,8,10);
     g_assert_cmpint(d->cursorpos,==,9);
     g_assert_cmpint(document_get_mark(d,"before"),==,2);
     g_assert_cmpint(document_get_mark(d,"after"),==,11);

     /* Removing 7-11 moves the selection and cursor there and drops the mark */
     document_set_mark(d,"end",13);
     document_update(d,chunk_remove_part(d->chunk,7,5),7,-5);
     assert_s16(d->chunk,0,1,2,3,100,101,102,9);
     assert_selection(d,7,7);
     g_assert_cmpint(d->cursorpos,==,7);
     g_assert_cmpint(document_get_mark(d,"before"),==,2);
     g_assert_cmpint(document_get_mark(d,"after"),==,DOCUMENT_BAD_MARK);
     g_assert_cmpint(document_get_mark(d,"end"),==,8);
     g_assert_cmpint(d->viewend,==,8);

     /* A failed operation passes NULL, which must do nothing */
     changes = 0;
     document_update(d,NULL,0,0);
     g_assert_cmpint(changes,==,0);
     g_assert_cmpint(d->chunk->length,==,8);

     g_object_unref(part);
     free_document(d);
}

/* Audio added to an empty document must be in view */
static void test_document_update_empty(void)
{
     Document *d = new_document();
     Chunk *orig = g_object_ref(d->chunk);

     document_update(d,chunk_remove_part(d->chunk,0,10),0,-10);
     g_assert_cmpint(d->chunk->length,==,0);
     g_assert_cmpint(d->viewend,==,0);
     document_update(d,chunk_insert(d->chunk,orig,0),0,10);
     g_assert_cmpint(d->viewstart,==,0);
     g_assert_cmpint(d->viewend,==,10);
     document_undo(d);
     g_assert_cmpint(d->viewend,==,0);

     g_object_unref(orig);
     free_document(d);
}

static void test_document_undo(void)
{
     Document *d = new_document();

     document_set_selection(d,1,4);
     document_set_mark(d,"mark",8);
     document_update(d,chunk_remove_part(d->chunk,1,3),1,-3);
     assert_s16(d->chunk,0,4,5,6,7,8,9);
     document_update(d,chunk_remove_part(d->chunk,0,2),0,-2);
     assert_s16(d->chunk,5,6,7,8,9);
     g_assert_cmpint(document_get_mark(d,"mark"),==,3);
     g_assert_false(document_can_redo(d));

     document_undo(d);
     assert_s16(d->chunk,0,4,5,6,7,8,9);
     g_assert_cmpint(document_get_mark(d,"mark"),==,5);
     document_undo(d);
     assert_s16(d->chunk,0,1,2,3,4,5,6,7,8,9);
     assert_selection(d,1,4);
     g_assert_cmpint(document_get_mark(d,"mark"),==,8);
     g_assert_false(document_can_undo(d));

     document_redo(d);
     assert_s16(d->chunk,0,4,5,6,7,8,9);
     g_assert_cmpint(document_get_mark(d,"mark"),==,5);
     document_redo(d);
     assert_s16(d->chunk,5,6,7,8,9);
     g_assert_cmpint(document_get_mark(d,"mark"),==,3);
     g_assert_false(document_can_redo(d));

     /* A new edit after undo drops the redo steps */
     document_undo(d);
     g_assert_true(document_can_redo(d));
     document_update(d,chunk_remove_part(d->chunk,6,1),6,-1);
     g_assert_false(document_can_redo(d));
     assert_s16(d->chunk,0,4,5,6,7,8);
     document_undo(d);
     assert_s16(d->chunk,0,4,5,6,7,8,9);

     free_document(d);
}

/* An edit that also changes the selection is undone in one step */
static void test_document_update_select(void)
{
     static const gint16 ins[] = { 100,101 };
     Document *d = new_document();
     Chunk *part = new_chunk(&s16_mono,ins,sizeof(ins));

     document_update_select(d,chunk_insert(d->chunk,part,3),3,2,3,5);
     assert_s16(d->chunk,0,1,2,100,101,3,4,5,6,7,8,9);
     assert_selection(d,3,5);

     document_undo(d);
     assert_s16(d->chunk,0,1,2,3,4,5,6,7,8,9);
     assert_selection(d,0,0);
     g_assert_false(document_can_undo(d));

     document_redo(d);
     assert_s16(d->chunk,0,1,2,100,101,3,4,5,6,7,8,9);
     assert_selection(d,3,5);
     g_assert_false(document_can_redo(d));

     g_object_unref(part);
     free_document(d);
}

static void sum_marks(gchar *label, off_t position, gpointer sum)
{
     (*(int *)sum) += position;
}

static void test_document_marks(void)
{
     Document *d = new_document();
     gchar label[2] = "a";
     int i,sum=0;

     /* More than the 16 that are allocated at first */
     for (i=0; i<20; i++) {
	  label[0] = 'a'+i;
	  document_set_mark(d,label,i%10);
     }
     document_set_mark(d,"c",7);
     g_assert_cmpint(document_get_mark(d,"c"),==,7);
     document_set_mark(d,"b",DOCUMENT_BAD_MARK);
     g_assert_cmpint(document_get_mark(d,"b"),==,DOCUMENT_BAD_MARK);
     g_assert_cmpint(document_get_mark(d,"a"),==,0);
     g_assert_cmpint(document_get_mark(d,"t"),==,9);
     document_foreach_mark(d,sum_marks,&sum);
     g_assert_cmpint(sum,==,2*45 - 1 + (7-2));
     free_document(d);
}

static void test_document_selection(void)
{
     Document *d = new_document();
     int changes = 0;

     g_signal_connect(d,"selection-changed",G_CALLBACK(count_signal),&changes);
     document_set_selection(d,8,3);
     assert_selection(d,3,8);
     document_set_selection(d,3,8);
     g_assert_cmpint(changes,==,1);
     document_set_selection(d,5,5);
     assert_selection(d,0,0);
     g_assert_cmpint(changes,==,2);
     free_document(d);
}

/* The cursor can be after the last sample, but a selection can't start there */
static void test_document_selection_cursor(void)
{
     static const struct { off_t cursor,start,end,start1,end1,start2,end2; } t[] = {
	  /* Cursor, selection, after setting the start, after setting the end */
	  { 0, 0,0, 0,10, 0,1 },
	  { 4, 0,0, 4,10, 0,5 },
	  { 9, 0,0, 9,10, 0,10 },
	  { 10, 0,0, 0,0, 0,10 },
	  { 0, 3,8, 0,8, 0,3 },
	  { 10, 3,8, 8,10, 3,10 },
	  { 10, 3,10, 0,0, 3,10 },
	  { 0, 0,10, 0,10, 0,0 }
     };
     Document *d = new_document();
     guint i;

     for (i=0; i<ARRAY_LENGTH(t); i++) {
	  document_set_cursor(d,t[i].cursor);
	  document_set_selection(d,t[i].start,t[i].end);
	  document_set_selection_start_at_cursor(d);
	  assert_selection(d,t[i].start1,t[i].end1);
	  document_set_selection(d,t[i].start,t[i].end);
	  document_set_selection_end_at_cursor(d);
	  assert_selection(d,t[i].start2,t[i].end2);
     }

     document_update(d,chunk_remove_part(d->chunk,0,10),0,-10);
     g_assert_cmpint(d->chunk->length,==,0);
     document_set_selection_start_at_cursor(d);
     assert_selection(d,0,0);
     document_set_selection_end_at_cursor(d);
     assert_selection(d,0,0);
     free_document(d);
}

/* ---- View cache ---- */

static void assert_view(ViewCache *vc, Chunk *c, gint xres)
{
     gint i,lo,hi;
     while (view_cache_update(vc,c,0,c->length,xres,&lo,&hi)) { }
     g_assert_true(view_cache_uptodate(vc));
     g_assert_true(vc->chunk == c);
     g_assert_cmpint(vc->xres,==,xres);
     g_assert_nonnull(memchr(vc->calced,3,xres));
     g_assert_null(memchr(vc->calced,0,xres));
     for (i=0; i<xres; i++)
	  g_assert_cmpfloat_with_epsilon(vc->values[2*i+1]*32767,
					 MAX(vc->offsets[i+1]-1,vc->offsets[i]),
					 0.01);
}

/* A document that is emptied, resized and filled again must be redrawn */
static void test_view_cache_empty(void)
{
     Chunk *c = split_chunk();
     Chunk *empty = g_object_ref_sink(chunk_remove_part(c,0,10));
     ViewCache *vc = view_cache_new();
     gint lo,hi;

     g_assert_false(view_cache_update(vc,empty,0,0,20,&lo,&hi));
     assert_view(vc,c,5);
     g_assert_false(view_cache_update(vc,empty,0,0,20,&lo,&hi));
     /* Drawing does nothing then */
     g_assert_null(vc->calced);
     assert_view(vc,c,20);
     /* A closed document must not stay in memory */
     g_assert_false(view_cache_update(vc,NULL,0,0,0,NULL,NULL));
     g_assert_null(vc->chunk);

     view_cache_free(vc);
     g_object_unref(empty);
     g_object_unref(c);
     assert_clean();
}

/* There is nothing to do before the view has a width */
static void test_view_cache_no_width(void)
{
     Chunk *c = split_chunk();
     ViewCache *vc = view_cache_new();
     gint lo = -1,hi = -1;

     g_assert_false(view_cache_update(vc,c,0,10,0,&lo,&hi));
     g_assert_cmpint(lo,==,-1);
     g_assert_cmpint(hi,==,-1);
     assert_view(vc,c,5);

     view_cache_free(vc);
     g_object_unref(c);
     assert_clean();
}

/* Audio that can't be read must not be drawn as the audio before it */
static void test_view_cache_read_error(void)
{
     gchar *filename = g_build_filename(g_getenv("HOME"),"view.wav",NULL);
     gint16 data[1000];
     Chunk *good,*bad;
     ViewCache *vc = view_cache_new();
     guint i,j;

     for (i=0; i<G_N_ELEMENTS(data); i++) data[i] = 1000+i;
     good = new_chunk(&s16_mono,data,sizeof(data));
     g_assert_false(chunk_save(good,filename,-1,TRUE,DITHER_NONE,NULL));
     inifile_set_guint32(INI_SETTING_REALMAX,1);
     bad = g_object_ref_sink(chunk_load(filename,DITHER_NONE,NULL));
     inifile_set_guint32(INI_SETTING_REALMAX,INI_SETTING_REALMAX_DEFAULT);
     g_assert_no_errno(truncate(filename,0));

     /* Zoomed in and zoomed out */
     for (i=10; i<=1000; i+=990) {
	  while (view_cache_update(vc,good,0,i,100,NULL,NULL)) { }
	  while (view_cache_update(vc,bad,0,i,100,NULL,NULL)) { }
	  g_assert_true(view_cache_uptodate(vc));
	  g_assert_cmpint(stub_message_count,==,1);
	  stub_message_count = 0;
	  for (j=0; j<200; j++) g_assert_cmpfloat(vc->values[j],==,0.0);
     }

     view_cache_free(vc);
     g_object_unref(good);
     g_object_unref(bad);
     g_unlink(filename);
     g_free(filename);
     assert_clean();
}

/* The columns that view_cache_update doesn't report must look the same as 
 * before, or they would stay wrong on the screen. */
static void test_view_cache_updated_columns(void)
{
     enum { XRES = 20 };
     /* Scroll right and left, less than a column, zoom, scroll out of the 
      * old view, zoomed in very far */
     static const int views[][2] = {
	  { 0, 2000 }, { 300, 2300 }, { 310, 2310 }, { 100, 2100 }, 
	  { 100, 1100 }, { 0, 3000 }, { 2900, 3000 }, { 0, 100 }, { 0, 10 }, 
	  { 3, 13 }, { 0, 10 }, { 0, 3000 }
     };
     gint16 data[3000];
     Chunk *c;
     ViewCache *vc = view_cache_new();
     sample_t drawn[XRES][2],old[XRES][2];
     gint64 col = vc->column;
     guint i;
     gint j,k,lo,hi;

     for (i=0; i<G_N_ELEMENTS(data); i++) data[i] = (i*7919)%30011;
     c = new_chunk(&s16_mono,data,sizeof(data));
     /* The second time, the next view comes before this one is ready */
     for (i=0; i<2*G_N_ELEMENTS(views); i++) {
	  k = 0;
	  while (view_cache_update(vc,c,views[i/2][0],views[i/2][1],XRES,
				   &lo,&hi)) {
	       memcpy(old,drawn,sizeof(old));
	       for (j=0; j<XRES; j++) {
		    if (lo != hi && j >= lo && j <= hi)
			 memcpy(drawn[j],vc->values+2*j,sizeof(drawn[j]));
		    else if (j+vc->column-col >= 0 && j+vc->column-col < XRES)
			 memcpy(drawn[j],old[j+vc->column-col],
				sizeof(drawn[j]));
	       }
	       col = vc->column;
	       g_assert_cmpmem(drawn,sizeof(drawn),vc->values,sizeof(drawn));
	       if (i%2 == 0 && ++k == 2) break;
	  }
     }
     view_cache_free(vc);
     g_object_unref(c);
     assert_clean();
}

static void assert_lines(ViewCache *vc, gint xs, gdouble surface_scale, 
			 gint y0, gint h0, gint y1, gint h1, gint y2, gint h2)
{
     ViewCacheLine l[3];
     view_cache_get_lines(vc,0,xs,3,110,1.0,surface_scale,l);
     g_assert_cmpint(l[0].y,==,y0);
     g_assert_cmpint(l[0].height,==,h0);
     g_assert_cmpint(l[1].y,==,y1);
     g_assert_cmpint(l[1].height,==,h1);
     g_assert_cmpint(l[2].y,==,y2);
     g_assert_cmpint(l[2].height,==,h2);
}

/* 1.0 is 50 pixels high and 0.0 is at 55. Each line is joined to the last. */
static void test_view_cache_lines(void)
{
     gint16 data[] = { 0, 16383, -16383, -16383 };
     Chunk *c = new_chunk(&s16_mono,data,sizeof(data));
     ViewCache *vc = view_cache_new();

     assert_lines(vc,0,1.0, 0,0, 0,0, 0,0);
     while (view_cache_update(vc,c,0,4,4,NULL,NULL)) { }
     assert_lines(vc,0,1.0, 55,1, 30,25, 55,25);
     assert_lines(vc,2,1.0, 55,25, 79,1, 0,0);
     assert_lines(vc,-1,1.0, 0,0, 55,1, 30,25);
     assert_lines(vc,0,2.0, 110,2, 60,51, 110,51);
     view_cache_free(vc);
     g_object_unref(c);
     assert_clean();
}

/* All quality settings must work, also those that make no sense. There are
 * 1000 samples per pixel. */
static void test_view_cache_quality(void)
{
     /* The last column is the number of samples read for each pixel */
     static const struct { gchar *low,*high; guint used; } tests[] = {
	  { "0", "0", 1000 }, { "10", "500", 500 }, { "500", "500", 500 },
	  { "500", "10", 500 }, { "500", "0", 1000 }, { "0", "10", 10 },
	  { "2000", "10", 10 }, { "10", "2000", 1000 }, { "-1", "10", 10 },
	  { "10", "-1", 1000 }, { "-1", "-1", 1000 },
	  { "2147483648", "2147483648", 1000 }
     };
     gint16 data[20*1000];
     Chunk *c;
     ViewCache *vc;
     guint i,j;

     /* The samples in each pixel rise from 0 to 999 */
     for (i=0; i<G_N_ELEMENTS(data); i++) data[i] = i%1000;
     c = new_chunk(&s16_mono,data,sizeof(data));
     for (i=0; i<2*G_N_ELEMENTS(tests); i++) {
	  inifile_set(INI_SETTING_VIEW_QUALITY,tests[i/2].low);
	  inifile_set(INI_SETTING_VIEW_QUALITY_HIGH,tests[i/2].high);
	  /* Without drawImprove, only the low value is used */
	  inifile_set_gboolean("drawImprove",i%2==0);
	  vc = view_cache_new();
	  while (view_cache_update(vc,c,0,c->length,20,NULL,NULL)) { }
	  g_assert_true(view_cache_uptodate(vc));
	  if (i%2 == 0)
	       for (j=0; j<20; j++)
		    g_assert_cmpfloat_with_epsilon(
			 (vc->values[2*j+1]-vc->values[2*j])*32768.0,
			 tests[i/2].used-1,0.1);
	  view_cache_free(vc);
     }
     g_object_unref(c);
     inifile_set(INI_SETTING_VIEW_QUALITY,NULL);
     inifile_set(INI_SETTING_VIEW_QUALITY_HIGH,NULL);
     inifile_set("drawImprove",NULL);
     assert_clean();
}


/* Columns with more samples than are read at once. One sample is not silent. */
static void test_view_cache_long_columns(void)
{
     enum { XRES = 4, LEN = 200000 };
     static const guint places[] = { 0, 65535, 65536, 131071, 131072, 
				     LEN-1 };
     gint16 *data = g_new0(gint16,XRES*LEN);
     Chunk *c;
     ViewCache *vc;
     guint i,j;

     for (i=0; i<XRES; i++) data[i*LEN+5] = -8192;
     inifile_set(INI_SETTING_VIEW_QUALITY_HIGH,"0");
     /* The second time, the columns are first drawn with fewer samples */
     for (i=0; i<2*G_N_ELEMENTS(places); i++) {
	  inifile_set(INI_SETTING_VIEW_QUALITY,(i%2) ? "10" : "0");
	  for (j=0; j<XRES; j++) data[j*LEN+places[i/2]] = 8192*(j%3);
	  c = new_chunk(&s16_mono,data,XRES*LEN*sizeof(*data));
	  vc = view_cache_new();
	  while (view_cache_update(vc,c,0,c->length,XRES,NULL,NULL)) { }
	  for (j=0; j<XRES; j++) {
	       g_assert_cmpfloat_with_epsilon(vc->values[2*j],-0.25,0.001);
	       g_assert_cmpfloat_with_epsilon(vc->values[2*j+1],0.25*(j%3),
					      0.001);
	  }
	  view_cache_free(vc);
	  g_object_unref(c);
	  for (j=0; j<XRES; j++) data[j*LEN+places[i/2]] = 0;
     }
     g_free(data);
     inifile_set(INI_SETTING_VIEW_QUALITY,NULL);
     inifile_set(INI_SETTING_VIEW_QUALITY_HIGH,NULL);
     assert_clean();
}

static const guint8 wav_header[44] =
     "RIFF____WAVEfmt \20\0\0\0\1\0__\x44\xAC\0\0________data____";

static void put_le(guint8 *p, guint32 value, int bytes)
{
     for (; bytes>0; bytes--, value>>=8) *(p++) = value;
}

/* Saves the chunk, checks the bytes in the file, loads the file and checks
 * the audio. data is what should be in the file. */
static void check_wav(Chunk *c, Dataformat *format, gconstpointer data,
		      guint size)
{
     gchar *filename = g_build_filename(g_getenv("HOME"),"test.wav",NULL);
     guint pad = size & 1;
     gboolean is_float = (format->type == DATAFORMAT_FLOAT);
     guint headsize = is_float ? 58 : 44;
     guint8 head[58];
     gchar *contents;
     gsize length;
     gboolean lossy = TRUE;

     memcpy(head,wav_header,sizeof(wav_header));
     put_le(head+4,headsize-8+size+pad,4);
     put_le(head+22,format->channels,2);
     put_le(head+28,44100*format->samplebytes,4);
     put_le(head+32,format->samplebytes,2);
     put_le(head+34,format->samplesize*8,2);
     if (is_float) {
	  head[16] = 18;
	  head[20] = 3;
	  memcpy(head+36,"\0\0fact\4\0\0",10);
	  put_le(head+46,size/format->samplebytes,4);
	  memcpy(head+50,"data",4);
     }
     put_le(head+headsize-4,size,4);

     g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_MINIMAL,NULL));
     g_assert_true(g_file_get_contents(filename,&contents,&length,NULL));
     g_assert_cmpint(length,==,headsize+size+pad);
     g_assert_cmpmem(contents,headsize,head,headsize);
     g_assert_cmpmem(contents+headsize,size,data,size);
     if (pad) g_assert_cmpint(contents[length-1],==,0);
     g_free(contents);

     assert_chunk(chunk_load_x(filename,DITHER_MINIMAL,NULL,&lossy),format,
		  data,size);
     g_assert_false(lossy);
     g_unlink(filename);
     g_free(filename);
}

static void test_wav(void)
{
     static const struct { int type; guint samplesize; } formats[] = {
	  { DATAFORMAT_PCM,1 }, { DATAFORMAT_PCM,2 }, { DATAFORMAT_PCM,3 },
	  { DATAFORMAT_PCM,4 }, { DATAFORMAT_FLOAT,4 }
     };
     /* An even number of samples in every format, and larger than the 65536
      * bytes that are written at a time */
     const guint size = 24*3001;
     guint8 *data = g_malloc(size);
     Dataformat f,be;
     Chunk *c,*d;
     guint i,j,channels;

     for (i=0; i<G_N_ELEMENTS(formats); i++) {
	  for (j=0; j<size; j++) data[j] = (j*2654435761u) >> 24;
	  if (formats[i].type == DATAFORMAT_FLOAT)
	       for (j=0; j<size/4; j++)
		    ((gfloat *)data)[j] = GUINT32_TO_LE(j) / 20000.0f - 0.5f;

	  for (channels=1; channels<=2; channels++) {
	       f = s16_mono;
	       f.type = formats[i].type;
	       f.samplesize = formats[i].samplesize;
	       f.channels = channels;
	       f.samplebytes = f.samplesize * channels;
	       f.sign = (f.samplesize > 1);
	       f.bigendian = FALSE;
	       g_test_message("samplesize %d, %d channels",f.samplesize,
			      channels);
	       c = new_chunk(&f,data,size);
	       check_wav(c,&f,data,size);
	      
	       /* A format that wav files can't have must be converted */
	       be = f;
	       be.bigendian = TRUE;
	       if (f.samplesize > 1)
		    d = g_object_ref_sink(chunk_convert_sampletype(c,&be));
	       else
		    d = new_chunk(&be,data,size);
	       check_wav(d,&f,data,size);
	       g_object_unref(d);
	       g_object_unref(c);
	  }
     }
     g_free(data);
     assert_clean();
}

/* Audio data with an odd size needs a padding byte in the file */
static void test_wav_save_odd(void)
{
     const guint size = 3*21845;
     guint8 *data = g_malloc(2*size);
     Dataformat f = s16_mono;
     Chunk *c;
     TempFile t;
     guint i,n;

     memset(data,0xAA,2*size);
     for (i=1; i<=3; i+=2) {
	  f.samplesize = f.samplebytes = i;
	  f.sign = (i > 1);
	  f.bigendian = FALSE;
	  c = new_chunk(&f,data,i);
	  check_wav(c,&f,data,i);
	  g_object_unref(c);
	  c = new_chunk(&f,data,size);
	  check_wav(c,&f,data,size);
	  g_object_unref(c);

	  /* A temporary file, which has no padding byte */
	  n = 2*size - i;
	  t = tempfile_init(&f,TRUE);
	  g_assert_false(tempfile_write(t,data,n));
	  c = g_object_ref_sink(tempfile_finished(t));
	  g_assert_cmpint(((DataPart *)c->parts->data)->ds->type,==,
			  DATASOURCE_TEMPFILE);
	  check_wav(c,&f,data,n);
	  g_object_unref(c);
     }
     g_free(data);
     assert_clean();
}

/* Save an edited file over itself, while its audio is still used */
static void test_wav_overwrite(void)
{
     gchar *filename = g_build_filename(g_getenv("HOME"),"over.wav",NULL);
     Chunk *c;
     Document *d;
     guint i;

     /* With the audio in the file and in memory */
     for (i=0; i<2; i++) {
	  inifile_set_guint32(INI_SETTING_REALMAX,
			      i==0 ? 1 : INI_SETTING_REALMAX_DEFAULT);
	  c = split_chunk();
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_object_unref(c);
	  d = g_object_ref_sink(load_document(filename));
	  g_assert_cmpstr(d->titlename,==,"over.wav");
	  document_update(d,chunk_remove_part(d->chunk,2,3),2,-3);
	  document_update(d,chunk_append(d->chunk,d->chunk),d->chunk->length,0);
	  g_assert_false(save_document(d,filename));
	  g_assert_false(document_can_undo(d));
	  assert_s16(d->chunk,0,1,5,6,7,8,9,0,1,5,6,7,8,9);
	  assert_s16(chunk_load(filename,DITHER_NONE,NULL),
		     0,1,5,6,7,8,9,0,1,5,6,7,8,9);
	  free_document(d);
	  g_unlink(filename);
     }
     g_free(filename);
}

/* A chunk without parts, like the document after cutting everything */
static Chunk *empty_chunk(Dataformat *format)
{
     static const guint8 frame[16];
     Chunk *c = new_chunk(format,frame,format->samplebytes);
     Chunk *empty = g_object_ref_sink(chunk_remove_part(c,0,1));
     g_assert_null(empty->parts);
     g_object_unref(c);
     return empty;
}

static void test_wav_empty(void)
{
     Dataformat f = s16_mono, to;
     Chunk *c;

     f.bigendian = FALSE;
     c = empty_chunk(&f);
     check_wav(c,&f,NULL,0);
     g_object_unref(c);

     /* A format that wav files can't have must be converted */
     to = f;
     to.bigendian = TRUE;
     c = empty_chunk(&to);
     check_wav(c,&f,NULL,0);
     g_object_unref(c);
     assert_clean();
}

#ifdef HAVE_LIBSNDFILE
static void test_sndfile_empty(void)
{
     gchar *aiff = g_build_filename(g_getenv("HOME"),"empty.aiff",NULL);
     gchar *flac = g_build_filename(g_getenv("HOME"),"empty.flac",NULL);
     gchar *sd2 = g_build_filename(g_getenv("HOME"),"empty.sd2",NULL);
     Dataformat big = s16_mono;
     Chunk *c = empty_chunk(&s16_mono), *old = split_chunk(), *e;

     g_assert_false(chunk_save(c,aiff,-1,TRUE,DITHER_NONE,NULL));
     assert_chunk(chunk_load(aiff,DITHER_NONE,NULL),&s16_mono,NULL,0);
     /* This format is converted before saving */
     big.bigendian = !IS_BIGENDIAN;
     e = empty_chunk(&big);
     g_assert_false(chunk_save(e,aiff,-1,TRUE,DITHER_NONE,NULL));
     assert_chunk(chunk_load(aiff,DITHER_NONE,NULL),&s16_mono,NULL,0);

     /* Libsndfile would write a file that can't be opened */
     g_assert_false(chunk_save(old,flac,-1,TRUE,DITHER_NONE,NULL));
     g_assert_cmpint(stub_message_count,==,0);
     g_assert_true(chunk_save(c,flac,-1,TRUE,DITHER_NONE,NULL));
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     assert_s16(chunk_load(flac,DITHER_NONE,NULL),0,1,2,3,4,5,6,7,8,9);

     /* The resource fork must be removed too. main() checks that. */
     g_assert_true(chunk_save(c,sd2,-1,TRUE,DITHER_NONE,NULL));
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;

     g_object_unref(c);
     g_object_unref(e);
     g_object_unref(old);
     g_unlink(aiff);
     g_unlink(flac);
     g_free(aiff);
     g_free(flac);
     g_free(sd2);
     assert_clean();
}

/* Libsndfile must convert 8-bit samples to the format of the file */
static void test_sndfile_8bit(void)
{
     static const struct { const gchar *name; guint size; gboolean sign; }
     files[] = {
	  { "8bit.aiff",1,FALSE }, { "8bit.au",1,TRUE }, { "8bit.flac",1,TRUE },
	  { "8bit.sf",2,TRUE }
     };
     /* More than one block of 1024 stereo samples */
     guint8 data[6002], expect8[6002];
     gint16 expect16[6002];
     Dataformat f = s16_stereo, to;
     Chunk *c;
     gchar *filename;
     guint i,j,sign,flip;

     f.samplesize = 1;
     f.samplebytes = 2;
     for (i=0; i<sizeof(data); i++) data[i] = i;
     for (sign=0; sign<2; sign++) {
	  f.sign = sign;
	  c = new_chunk(&f,data,sizeof(data));
	  for (i=0; i<G_N_ELEMENTS(files); i++) {
	       g_test_message("%s, sign %u",files[i].name,sign);
	       filename = g_build_filename(g_getenv("HOME"),files[i].name,NULL);
	       to = s16_stereo;
	       to.samplesize = files[i].size;
	       to.samplebytes = 2*files[i].size;
	       to.sign = files[i].sign;
	       flip = (to.sign != f.sign) ? 0x80 : 0;
	       for (j=0; j<sizeof(data); j++) {
		    expect8[j] = data[j] ^ flip;
		    expect16[j] = (gint8)expect8[j] * 256;
	       }
	       g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_MINIMAL,
					 NULL));
	       if (to.samplesize == 1)
		    assert_chunk(chunk_load(filename,DITHER_NONE,NULL),&to,
				 expect8,sizeof(expect8));
	       else
		    assert_chunk(chunk_load(filename,DITHER_NONE,NULL),&to,
				 expect16,sizeof(expect16));
	       g_unlink(filename);
	       g_free(filename);
	  }
	  g_object_unref(c);
     }
     assert_clean();
}

/* The last samples must not be lost when they don't fill a block */
static void test_sndfile_sds(void)
{
     static const gint16 expected[120] = { 0,1,2,3,4,5,6,7,8,9 };
     /* Reading this in steps of 1024 samples stops inside the last block */
     guint8 data[7200*2];
     guint i,size;
     gchar *filename = g_build_filename(g_getenv("HOME"),"test.sds",NULL);
     Dataformat f = s16_mono;
     Chunk *c = split_chunk();

     f.samplerate = 1000000000/(1000000000/44100); /* The file has the period */
     g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
     assert_chunk(chunk_load(filename,DITHER_NONE,NULL),&f,expected,
		  sizeof(expected));
     g_object_unref(c);

     for (i=0; i<sizeof(data); i++) data[i] = i*7;
     for (size=1; size<=2; size++) {
	  f.samplesize = f.samplebytes = size;
	  c = new_chunk(&f,data,7200*size);
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_object_unref(c);
	  c = chunk_load(filename,DITHER_NONE,NULL);
	  g_assert_nonnull(c);
	  g_object_ref_sink(c);
	  assert_chunk(chunk_get_part(c,0,7200),&f,data,7200*size);
	  assert_chunk(chunk_get_part(c,7195,5),&f,data+7195*size,5*size);
	  g_object_unref(c);
     }
     g_unlink(filename);
     g_free(filename);
     assert_clean();
}

/* A lossy format must only be chosen when the file type has no other */
static void test_sndfile_choice(void)
{
     static const struct {
	  const gchar *name; int type; guint size,channels,rate; int format;
     } files[] = {
	  { "c.ogg",DATAFORMAT_PCM,1,2,44100,SF_FORMAT_VORBIS },
	  { "c.ogg",DATAFORMAT_PCM,2,2,48000,SF_FORMAT_VORBIS },
	  { "c.oga",DATAFORMAT_PCM,4,1,8000,SF_FORMAT_VORBIS },
	  { "c.ogg",DATAFORMAT_FLOAT,4,2,200000,SF_FORMAT_VORBIS },
	  { "c.ogg",DATAFORMAT_FLOAT,8,2,44100,SF_FORMAT_VORBIS },
	  { "c.ogg",DATAFORMAT_PCM,2,2,200001,0 },
	  { "c.ogg",DATAFORMAT_PCM,2,255,44100,SF_FORMAT_VORBIS },
	  { "c.ogg",DATAFORMAT_PCM,2,256,44100,0 },
	  { "c.m1a",DATAFORMAT_PCM,2,2,44100,0 },
	  { "c.xi",DATAFORMAT_PCM,2,1,44100,SF_FORMAT_DPCM_16 },
	  { "c.xi",DATAFORMAT_PCM,2,1,48000,0 },
	  { "c.wve",DATAFORMAT_PCM,2,1,8000,SF_FORMAT_ALAW },
	  { "c.wve",DATAFORMAT_PCM,2,1,44100,0 },
	  { "c.iff",DATAFORMAT_PCM,2,1,65535,SF_FORMAT_PCM_16 },
	  { "c.iff",DATAFORMAT_PCM,2,1,65536,0 },
	  { "c.mpc",DATAFORMAT_PCM,2,2,65535,SF_FORMAT_PCM_16 },
	  { "c.mpc",DATAFORMAT_PCM,2,2,96000,0 },
	  { "c.voc",DATAFORMAT_PCM,2,2,44100,SF_FORMAT_PCM_16 },
	  { "c.voc",DATAFORMAT_PCM,3,2,44100,SF_FORMAT_PCM_16 },
	  { "c.voc",DATAFORMAT_PCM,4,2,44100,SF_FORMAT_PCM_16 },
	  { "c.voc",DATAFORMAT_FLOAT,4,2,44100,SF_FORMAT_PCM_16 },
	  { "c.voc",DATAFORMAT_FLOAT,8,2,44100,SF_FORMAT_PCM_16 },
	  { "c.flac",DATAFORMAT_PCM,4,2,44100,SF_FORMAT_PCM_24 },
	  { "c.flac",DATAFORMAT_FLOAT,4,2,44100,SF_FORMAT_PCM_24 },
	  { "c.flac",DATAFORMAT_FLOAT,8,2,44100,SF_FORMAT_PCM_24 },
	  { "c.htk",DATAFORMAT_PCM,2,2,44100,0 }
     };
     const guint length = 3000;
     Dataformat f;
     Chunk *c;
     SNDFILE *s;
     SF_INFO info;
     gchar *filename,*data;
     guint i;

     for (i=0; i<G_N_ELEMENTS(files); i++) {
	  g_test_message("%s, type %d, size %u, %u channels, %u Hz",
			 files[i].name,files[i].type,files[i].size,
			 files[i].channels,files[i].rate);
	  filename = g_build_filename(g_getenv("HOME"),files[i].name,NULL);
	  f = s16_mono;
	  f.type = files[i].type;
	  f.samplesize = files[i].size;
	  f.channels = files[i].channels;
	  f.samplebytes = f.samplesize * f.channels;
	  f.samplerate = files[i].rate;
	  data = g_malloc0(length*f.samplebytes);
	  c = new_chunk(&f,data,length*f.samplebytes);
	  g_free(data);
	  memset(&info,0,sizeof(info));
	  if (files[i].format == 0) {
	       g_assert_true(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       g_assert_cmpint(stub_message_count,==,1);
	       stub_message_count = 0;
	       g_assert_false(g_file_test(filename,G_FILE_TEST_EXISTS));
	  } else {
	       g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       s = sf_open(filename,SFM_READ,&info);
	       g_assert_nonnull(s);
	       g_assert_cmphex(info.format & SF_FORMAT_SUBMASK,==,
			       files[i].format);
	       g_assert_cmpint(info.frames,==,length);
	       g_assert_cmpint(info.samplerate,==,files[i].rate);
	       sf_close(s);
	       g_unlink(filename);
	  }
	  g_object_unref(c);
	  g_free(filename);
     }
     assert_clean();
}

/* A file that gets another sample rate must only be saved after a question. A
 * difference up to 0.1 percent is ignored. */
static void test_sndfile_rate(void)
{
     static const struct {
	  const gchar *name; guint size,channels,rate,stored; gboolean ask;
     } files[] = {
	  { "r.voc",1,1,8000,8000,FALSE },
	  { "r.voc",1,1,44100,45454,TRUE },
	  { "r.voc",1,2,44100,44107,FALSE },
	  { "r.voc",2,1,44100,44100,FALSE },
	  { "r.htk",2,1,16000,16000,FALSE },
	  { "r.htk",2,1,22050,22075,TRUE },
	  { "r.sds",2,1,192000,192012,FALSE },
	  { "r.flac",2,1,44100,44100,FALSE },
	  { "r.sd2",2,1,96000,96000,FALSE },
	  { "r.aiff",2,1,192001,192001,FALSE }
     };
     static const gint16 data[3000];
     Dataformat f;
     Chunk *c;
     gchar *filename,*fork;
     guint i;

     for (i=0; i<G_N_ELEMENTS(files); i++) {
	  g_test_message("%s, size %u, %u channels, %u Hz",files[i].name,
			 files[i].size,files[i].channels,files[i].rate);
	  filename = g_build_filename(g_getenv("HOME"),files[i].name,NULL);
	  f = s16_mono;
	  f.samplesize = files[i].size;
	  f.sign = (f.samplesize > 1);
	  f.channels = files[i].channels;
	  f.samplebytes = f.samplesize * f.channels;
	  f.samplerate = files[i].rate;
	  c = new_chunk(&f,data,sizeof(data));
	  if (files[i].ask) {
	       stub_answer = MR_CANCEL;
	       g_assert_true(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       stub_answer = MR_OK;
	       g_assert_cmpint(stub_message_count,==,1);
	       stub_message_count = 0;
	       g_assert_false(g_file_test(filename,G_FILE_TEST_EXISTS));
	  }
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_cmpint(stub_message_count,==,files[i].ask);
	  stub_message_count = 0;
	  g_object_unref(c);

	  /* The rate from the file can be stored */
	  c = g_object_ref_sink(chunk_load(filename,DITHER_NONE,NULL));
	  g_assert_cmpint(c->format.samplerate,==,files[i].stored);
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_cmpint(stub_message_count,==,0);
	  g_object_unref(c);

	  g_unlink(filename);
	  fork = g_strdup_printf("%s/._%s",g_getenv("HOME"),files[i].name);
	  g_unlink(fork);
	  g_free(fork);
	  g_free(filename);
     }
     assert_clean();
}

/* Libsndfile 1.2.2 writes 24-bit PAF files with 10 samples or less that it
 * can't read */
static void test_sndfile_short_paf(void)
{
     static const gint32 data[2*11] = { 1<<8,2<<8,3<<8,4<<8 };
     gchar *filename = g_build_filename(g_getenv("HOME"),"short.paf",NULL);
     Dataformat f = s16_stereo;
     Chunk *c,*loaded,*old = split_chunk();
     guint n;

     /* 16 bits can be read */
     g_assert_false(chunk_save(old,filename,-1,TRUE,DITHER_NONE,NULL));
     f.samplesize = 4;
     f.packing = 1;
     f.samplebytes = 8;
     for (n=1; n<=11; n++) {
	  c = new_chunk(&f,data,n*f.samplebytes);
	  if (n < 11) {
	       g_assert_true(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       g_assert_cmpint(stub_message_count,==,1);
	       stub_message_count = 0;
	       assert_s16(chunk_load(filename,DITHER_NONE,NULL),0,1,2,3,4,5,6,
			  7,8,9);
	  } else {
	       g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       /* The file is filled up to a multiple of 10 samples */
	       loaded = g_object_ref_sink(chunk_load(filename,DITHER_NONE,
						     NULL));
	       assert_chunk(chunk_get_part(loaded,0,n),&f,data,
			    n*f.samplebytes);
	       g_object_unref(loaded);
	  }
	  g_object_unref(c);
     }
     g_object_unref(old);
     g_unlink(filename);
     g_free(filename);
     assert_clean();
}

/* The last block of a 24-bit PAF file must be filled with silence. The length
 * is above 1024 to have more than one write. */
static void test_sndfile_paf_end(void)
{
     gchar *filename = g_build_filename(g_getenv("HOME"),"end.paf",NULL);
     Dataformat f = s16_stereo;
     Chunk *c;
     gint32 *data;
     guint channels,n,i;

     f.samplesize = 4;
     f.packing = 1;
     for (channels=1; channels<=9; channels+=4)
	  for (n=1031; n<=1040; n++) {
	       f.channels = channels;
	       f.samplebytes = 4*channels;
	       data = g_new0(gint32,1040*channels);
	       for (i=0; i<n*channels; i++) data[i] = (i+1)<<8;
	       c = new_chunk(&f,data,n*f.samplebytes);
	       g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       g_object_unref(c);
	       assert_chunk(chunk_load(filename,DITHER_NONE,NULL),&f,data,
			    1040*f.samplebytes);
	       g_free(data);
	  }
     g_unlink(filename);
     g_free(filename);
     assert_clean();
}

/* Samples that don't fit in the file must be clipped, with a warning */
static void test_sndfile_clip(void)
{
     static const struct { const gchar *name; guint rate; gboolean clip; }
     files[] = {
	  { "c.htk",8000,TRUE }, { "c.pvf",44100,TRUE },
	  { "c.iff",44100,TRUE }, { "c.voc",44100,TRUE },
	  { "c.sds",44100,TRUE }, { "c.paf",44100,TRUE },
	  { "c.flac",44100,TRUE },
	  { "c.xi",44100,TRUE }, { "c.wve",8000,TRUE },
	  { "c.wav",44100,FALSE }, { "c.aiff",44100,FALSE }
     };
     /* The first 11 samples fit in all files. Libsndfile 1.2.2 can't read a PAF
      * file with less. */
     static const guint fit = 11;
     static const double in[] = {
	  0.5, 1.0, -1.0, 0.0, 0.25, -0.25, 0.75, -0.75, 0.1, -0.1, 1.0,
	  1.2, -1.2, 3.0, -3.0, 1e10, -1e10, INFINITY, -INFINITY, NAN
     };
     /* How a 16-bit file with -32768 and 32767 is opened, see NORM16S */
     static const sample_t full[] = { -32768.0/32767.0, 1.0 };
     static const gint16 full16[] = { -32768, 32767 };
     double expected,out[G_N_ELEMENTS(in)];
     float single[G_N_ELEMENTS(in)];
     Dataformat f = dataformat_sample_t;
     Chunk *c;
     SNDFILE *s;
     SF_INFO info;
     gchar *filename;
     guint i,j,size,n;

     for (i=0; i<G_N_ELEMENTS(in); i++) single[i] = in[i];
     f.channels = 1;
     for (i=0; i<G_N_ELEMENTS(files); i++)
	  for (size=4; size<=8; size+=4)
	       for (n=fit; n<=G_N_ELEMENTS(in); n+=G_N_ELEMENTS(in)-fit) {
	  g_test_message("%s, size %u, %u samples",files[i].name,size,n);
	  filename = g_build_filename(g_getenv("HOME"),files[i].name,NULL);
	  f.samplesize = f.samplebytes = size;
	  f.samplerate = files[i].rate;
	  c = new_chunk(&f,(size == 4) ? (gconstpointer)single : in,n*size);
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_cmpint(stub_message_count,==,(files[i].clip && n>fit));
	  stub_message_count = 0;
	  g_object_unref(c);
	  memset(&info,0,sizeof(info));
	  s = sf_open(filename,SFM_READ,&info);
	  g_assert_nonnull(s);
	  g_assert_cmpint(sf_readf_double(s,out,n),==,n);
	  sf_close(s);
	  for (j=0; j<n; j++) {
	       expected = (size == 4) ? single[j] : in[j];
	       if (files[i].clip)
		    expected = isnan(expected) ? 0.0 : CLAMP(expected,-1.0,1.0);
	       if (isfinite(expected))
		    /* A-law is the least exact */
		    g_assert_cmpfloat_with_epsilon(out[j],expected,0.02);
	       else
		    g_assert_true(isnan(expected) ? isnan(out[j]) :
				  out[j] == expected);
	  }
	  g_unlink(filename);
	  g_free(filename);
     }

     f = dataformat_sample_t;
     f.samplerate = 44100;
     f.channels = 1;
     f.samplebytes = f.samplesize;
     filename = g_build_filename(g_getenv("HOME"),"c.iff",NULL);
     c = new_chunk(&f,full,sizeof(full));
     g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
     g_object_unref(c);
     assert_chunk(chunk_load(filename,DITHER_NONE,NULL),&s16_mono,full16,
		  sizeof(full16));
     g_unlink(filename);
     g_free(filename);
     assert_clean();
}

/* Save an edited file as Ogg Vorbis and open it again, also over itself */
static void test_sndfile_ogg(void)
{
     const guint n = 20000;
     gchar *filename = g_build_filename(g_getenv("HOME"),"test.ogg",NULL);
     gint16 *data = g_new(gint16,2*n);
     sample_t *buf = g_new(sample_t,2*n);
     Dataformat f = dataformat_sample_t;
     Document *d;
     ChunkHandle *ch;
     guint i,mode,pass,start;

     for (i=0; i<n; i++) {
	  data[2*i] = 16384*sin(i*0.05);
	  data[2*i+1] = 8192*sin(i*0.02);
     }
     f.samplerate = 44100;
     f.channels = 2;
     f.samplebytes = 2*f.samplesize;
     for (mode=0; mode<2; mode++) {
	  inifile_set_guint32("sndfileOggMode",mode);
	  d = g_object_ref_sink(document_new_with_chunk(
	       chunk_new_from_datasource(datasource_new_from_data(
		    g_memdup2(data,4*n),&s16_stereo,4*n)),NULL,NULL));
	  for (pass=1; pass<=3; pass++) {
	       g_test_message("mode %u, pass %u",mode,pass);
	       /* Each pass removes 1000 samples from the start */
	       start = 1000*pass;
	       document_update(d,chunk_remove_part(d->chunk,0,1000),0,-1000);
	       g_assert_false(save_document(d,filename));
	       /* The warning for lossy formats */
	       g_assert_cmpint(stub_message_count,==,(pass>1));
	       stub_message_count = 0;
	       free_document(d);
	       d = g_object_ref_sink(load_document(filename));
	       g_assert_true(d->lossy);
	       g_assert_true(dataformat_equal(&(d->chunk->format),&f));
	       g_assert_cmpint(d->chunk->length,==,n-start);
	       ch = chunk_open(d->chunk);
	       g_assert_cmpint(chunk_read_array_fp(ch,0,n-start,buf,DITHER_NONE,
						   NULL),==,n-start);
	       chunk_close(ch);
	       for (i=0; i<2*(n-start); i++)
		    g_assert_cmpfloat_with_epsilon(
			 buf[i],data[2*start+i]/32768.0,0.03);
	  }
	  free_document(d);
	  g_unlink(filename);
     }
     inifile_set_guint32("sndfileOggMode",1);
     g_free(buf);
     g_free(data);
     g_free(filename);
     assert_clean();
}

/* Files that end before the length that Libsndfile reports */
static void test_sndfile_short(void)
{
     static const int formats[] = { SF_FORMAT_FLAC|SF_FORMAT_PCM_16,
				    SF_FORMAT_MPEG|SF_FORMAT_MPEG_LAYER_III };
     const guint n = 65536;
     gchar *filename = g_build_filename(g_getenv("HOME"),"short",NULL);
     gint16 *data = g_new(gint16,n);
     float *expected = g_new(float,n);
     sample_t *buf = g_new(sample_t,n);
     SF_INFO info;
     SNDFILE *s;
     Chunk *c;
     ChunkHandle *ch;
     gsize size,step;
     guint i,j;
     off_t frames;
     gboolean full_buffer = FALSE;

     for (i=0; i<n; i++) data[i] = (i*2654435761u) >> 18;
     for (i=0; i<G_N_ELEMENTS(formats); i++) {
	  memset(&info,0,sizeof(info));
	  info.samplerate = 44100;
	  info.channels = 1;
	  info.format = formats[i];
	  s = sf_open(filename,SFM_WRITE,&info);
	  if (s == NULL) {
	       g_test_message("format %x is not supported",formats[i]);
	       continue;
	  }
	  g_assert_cmpint(sf_write_short(s,data,n),==,n);
	  sf_close(s);
	  s = sf_open(filename,SFM_READ,&info);
	  g_assert_cmpint(info.frames,==,n);
	  sf_close(s);

	  size = errdlg_filesize(filename);
	  step = size/20;
	  for (size-=step/2; size>step; size-=step) {
	       g_assert_no_errno(truncate(filename,size));
	       s = sf_open(filename,SFM_READ,&info);
	       g_assert_cmpint(info.frames,==,n);
	       frames = sf_readf_float(s,expected,n);
	       g_assert_cmpint(frames,>,0);
	       g_assert_cmpint(frames,<,n);
	       sf_close(s);
	       /* sndfile_load() reads 960 frames at a time */
	       if (frames % 960 == 0) full_buffer = TRUE;

	       c = chunk_load(filename,DITHER_NONE,NULL);
	       g_assert_nonnull(c);
	       g_object_ref_sink(c);
	       /* The length of MPEG files is an estimate, so a wrong length is
		* no reason for a message */
	       g_assert_cmpint(stub_message_count,==,i==0);
	       stub_message_count = 0;
	       g_assert_cmpint(c->length,==,frames);
	       ch = chunk_open(c);
	       g_assert_cmpint(chunk_read_array_fp(ch,0,n,buf,DITHER_NONE,
						   NULL),==,frames);
	       chunk_close(ch);
	       for (j=0; j<frames; j++)
		    g_assert_cmpfloat_with_epsilon(buf[j],expected[j],0.0001);
	       g_assert_cmpfloat(chunk_peak_level(c,NULL),>,0.0);
	       g_object_unref(c);
	  }
     }
     g_assert_true(full_buffer);
     g_unlink(filename);
     g_free(filename);
     g_free(data);
     g_free(expected);
     g_free(buf);
     assert_clean();
}

/* Loads a file made of two parts with junk between them. Returns the length
 * after checking the number of messages and whether the last of them says that
 * there is more audio. */
static off_t joined_length(gchar *filename, guint8 *part1, gsize size1,
			   gchar junk, gsize junk_size, guint8 *part2,
			   gsize size2, int messages, gboolean more)
{
     GString *s = g_string_new_len((gchar *)part1,size1);
     Chunk *c;
     off_t length;
     while (junk_size-- > 0) g_string_append_c(s,junk);
     g_string_append_len(s,(gchar *)part2,size2);
     g_assert_true(g_file_set_contents(filename,s->str,s->len,NULL));
     g_string_free(s,TRUE);
     c = chunk_load(filename,DITHER_NONE,NULL);
     g_assert_nonnull(c);
     g_object_ref_sink(c);
     length = c->length;
     g_object_unref(c);
     g_unlink(filename);
     g_assert_cmpint(stub_message_count,==,messages);
     if (messages > 0)
	  g_assert_true(more == (strstr(stub_message,"more audio") != NULL));
     stub_message_count = 0;
     return length;
}

/* MPEG files that are longer than Libsndfile reports */
static void test_sndfile_vbr(void)
{
     const guint n = 5*44100;
     gchar *filename = g_build_filename(g_getenv("HOME"),"vbr",NULL);
     gchar *mp3name = g_strconcat(filename,".mp3",NULL);
     gint16 *data = g_new(gint16,n);
     float *expected = g_new(float,n);
     sample_t buf[1024];
     int mode = SF_BITRATE_MODE_VARIABLE;
     guint i,j,k,shift;
     guint8 *file,*file2,*tag;
     gsize size,size2;
     off_t length;
     SF_INFO info = { .samplerate = 44100, .channels = 1,
		      .format = SF_FORMAT_MPEG|SF_FORMAT_MPEG_LAYER_III };
     SNDFILE *s;
     Chunk *c;
     ChunkHandle *ch;

     s = sf_open(filename,SFM_WRITE,&info);
     if (s == NULL) {
	  g_test_skip("MP3 is not supported");
	  goto end;
     }
     /* Only the start needs a high bitrate */
     for (i=0; i<n; i++)
	  data[i] = i<44100 ? (i*2654435761u) >> 18 : (i%100)*50;
     sf_command(s,SFC_SET_BITRATE_MODE,&mode,sizeof(mode));
     g_assert_cmpint(sf_write_short(s,data,n),==,n);
     sf_close(s);
     s = sf_open(filename,SFM_READ,&info);
     g_assert_cmpint(sf_readf_float(s,expected,n),==,n);
     sf_close(s);
     g_assert_true(g_file_get_contents(filename,(gchar **)&file,&size,NULL));

     /* The length is stored in the first frame */
     c = chunk_load(filename,DITHER_NONE,NULL);
     g_assert_nonnull(c);
     g_object_ref_sink(c);
     g_assert_cmpint(c->length,==,n);
     g_object_unref(c);
     assert_clean();

     /* Two joined files. Only the length of the first one is stored. */
     file = g_realloc(file,2*size);
     memcpy(file+size,file,size);
     g_assert_true(g_file_set_contents(filename,(gchar *)file,2*size,NULL));
     c = chunk_load(filename,DITHER_NONE,NULL);
     g_assert_nonnull(c);
     g_object_ref_sink(c);
     g_assert_cmpint(c->length,==,n);
     g_object_unref(c);
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;

     /* The same with other data between them */
     g_assert_cmpint(joined_length(filename,file,size,0,10,file,size,1,TRUE),
		     ==,n);
     g_assert_cmpint(joined_length(filename,file,size,'x',5000,file,size,1,
				   TRUE),==,n);
     g_assert_cmpint(joined_length(filename,file,size,'x',5000,file,0,0,FALSE),
		     ==,n);

     /* Without the length. The first frame becomes silence, and the decoder no
      * longer removes the delay of the encoder (576) and its own (529). */
     tag = memmem(file,size,"Xing",4);
     g_assert_nonnull(tag);
     memset(tag,0,4);
     g_assert_true(g_file_set_contents(filename,(gchar *)file,size,NULL));
     s = sf_open(filename,SFM_READ,&info);
     g_assert_cmpint(info.frames,<,n);
     sf_close(s);
     c = chunk_load(filename,DITHER_NONE,NULL);
     g_assert_nonnull(c);
     g_object_ref_sink(c);
     shift = 1152+576+529;
     g_assert_cmpint(c->length,>=,n+shift);
     g_assert_cmpint(c->length,<,n+shift+2*1152);
     ch = chunk_open(c);
     for (i=0; i<n; i+=j) {
	  j = chunk_read_array_fp(ch,shift+i,MIN(n-i,1024),buf,DITHER_NONE,
				  NULL);
	  g_assert_cmpint(j,>,0);
	  for (k=0; k<j; k++)
	       g_assert_cmpfloat_with_epsilon(buf[k],expected[i+k],0.0001);
     }
     chunk_close(ch);
     length = c->length;
     g_object_unref(c);

     /* Data after the audio gives an error, but no audio may be lost */
     g_assert_cmpint(joined_length(filename,file,size,'x',5000,file,0,1,FALSE),
		     ==,length);

     /* The decoder stops if the sample rate or the number of channels changes.
      * If lame is installed, it opens the .mp3 file. */
     for (i=0; i<2; i++) {
	  info = (SF_INFO) { .samplerate = i ? 44100 : 48000, .channels = i+1,
			     .format = SF_FORMAT_MPEG|SF_FORMAT_MPEG_LAYER_III };
	  s = sf_open(filename,SFM_WRITE,&info);
	  g_assert_nonnull(s);
	  g_assert_cmpint(sf_write_short(s,data,44100),==,44100);
	  sf_close(s);
	  g_assert_true(g_file_get_contents(filename,(gchar **)&file2,&size2,
					    NULL));
	  g_assert_cmpint(joined_length(filename,file,size,0,0,file2,size2,1,
					TRUE),==,length);
	  g_assert_cmpint(joined_length(mp3name,file,size,0,0,file2,size2,1,
					TRUE),<=,length);
	  g_free(file2);
     }
     g_free(file);
end:
     g_free(filename);
     g_free(mp3name);
     g_free(data);
     g_free(expected);
     assert_clean();
}

/* FLAC files written to a pipe have no length in the header */
static void test_sndfile_no_length(void)
{
     static const struct { int subtype,channels; } formats[] = {
	  { SF_FORMAT_PCM_S8,1 }, { SF_FORMAT_PCM_16,1 }, { SF_FORMAT_PCM_16,2 }
     };
     const guint n = 3000;
     gchar *filename = g_build_filename(g_getenv("HOME"),"nolength",NULL);
     gint16 *data = g_new(gint16,2*n), *buf = g_new(gint16,2*n);
     gchar *file;
     gsize size;
     SF_INFO info;
     SNDFILE *s;
     Chunk *c;
     ChunkHandle *ch;
     guint i,j;

     for (i=0; i<2*n; i++) data[i] = (i*2654435761u) >> 18;
     for (j=0; j<G_N_ELEMENTS(formats); j++) {
	  memset(&info,0,sizeof(info));
	  info.samplerate = 44100;
	  info.channels = formats[j].channels;
	  info.format = SF_FORMAT_FLAC|formats[j].subtype;
	  s = sf_open(filename,SFM_WRITE,&info);
	  if (s == NULL) {
	       g_test_skip("FLAC is not supported");
	       break;
	  }
	  g_assert_cmpint(sf_writef_short(s,data,n),==,n);
	  sf_close(s);
	  /* Clear the 36-bit sample count, which ends at byte 26 */
	  g_assert_true(g_file_get_contents(filename,&file,&size,NULL));
	  g_assert_cmpint(size,>,26);
	  file[21] &= 0xF0;
	  memset(file+22,0,4);
	  g_assert_true(g_file_set_contents(filename,file,size,NULL));
	  g_free(file);
	  s = sf_open(filename,SFM_READ,&info);
	  g_assert_cmpint(info.frames,==,SF_COUNT_MAX);
	  sf_close(s);

	  c = chunk_load(filename,DITHER_NONE,NULL);
	  g_assert_nonnull(c);
	  g_object_ref_sink(c);
	  g_assert_cmpint(c->length,==,n);
	  size = n*c->format.samplebytes;
	  ch = chunk_open(c);
	  g_assert_cmpint(chunk_read_array(ch,0,size,(gchar *)buf,DITHER_NONE,
					   NULL),==,size);
	  chunk_close(ch);
	  if (c->format.samplesize == 1)
	       for (i=0; i<n; i++)
		    g_assert_cmpint(((gint8 *)buf)[i],==,data[i]>>8);
	  else g_assert_cmpmem(buf,size,data,size);
	  g_object_unref(c);
     }
     g_unlink(filename);
     g_free(filename);
     g_free(data);
     g_free(buf);
     assert_clean();
}
#endif

/* The commands that read through a whole chunk */

static Chunk *peak_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_peak_level(c,bar) < 0.0 ? NULL :
	  chunk_new_empty(&(c->format),1);
}

static Chunk *amplify_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_amplify(c,0.5,DITHER_NONE,bar);
}

static Chunk *ramp_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_volume_ramp(c,0.0,1.0,DITHER_NONE,bar);
}

static Chunk *samplerate_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_convert_samplerate(c,22050,"repeat",DITHER_NONE,bar);
}

static Chunk *speed_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_convert_speed(c,2.0,DITHER_NONE,bar);
}

static Chunk *onechannel_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_onechannel(c,DITHER_NONE,bar);
}

static Chunk *endpoints_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_interpolate_endpoints(c,TRUE,DITHER_NONE,bar);
}

static Chunk *mix_first_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_mix(c,user_data,DITHER_NONE,bar);
}

static Chunk *mix_second_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     return chunk_mix(user_data,c,DITHER_NONE,bar);
}

static Chunk *sandwich_proc(Chunk *c, StatusBar *bar, gpointer user_data)
{
     off_t align;
     return chunk_sandwich(c,user_data,0,0,&align,DITHER_NONE,bar);
}

/* A read error must stop every command with a message and leave the document
 * unchanged */
static void test_read_error(void)
{
     static const gchar *names[] = { "error.wav","error.wav",
#ifdef HAVE_LIBSNDFILE
				     "error.aiff"
#endif
     };
     static const document_apply_proc procs[] = {
	  peak_proc,amplify_proc,ramp_proc,samplerate_proc,speed_proc,
	  onechannel_proc,endpoints_proc,mix_first_proc,mix_second_proc,
	  sandwich_proc
     };
     const guint n = 100000; /* Too large to keep in memory */
     gint16 *data = g_new(gint16,2*n);
     gchar *filename,*out = g_build_filename(g_getenv("HOME"),"out.wav",NULL);
     Chunk *good,*bad;
     Document *d;
     guint i,j;

     /* No zero crossings */
     for (i=0; i<2*n; i++) data[i] = 1000 + i%7;
     good = new_chunk(&s16_stereo,data,2*n*sizeof(gint16));
     for (i=0; i<G_N_ELEMENTS(names); i++) {
	  filename = g_build_filename(g_getenv("HOME"),names[i],NULL);
	  g_assert_false(chunk_save(good,filename,-1,TRUE,DITHER_NONE,NULL));
	  d = g_object_ref_sink(load_document(filename));
	  bad = d->chunk;
	  g_assert_cmpint(bad->length,==,n);
	  g_assert_cmpint(chunk_zero_crossing_any_forward(bad,NULL,0),==,n);
	  g_assert_cmpint(chunk_zero_crossing_any_reverse(bad,NULL,n),==,0);
	  if (i == 1) {
	       /* This can be opened, but read() fails with EISDIR */
	       g_unlink(filename);
	       g_assert_no_errno(g_mkdir(filename,0700));
	  } else
	       g_assert_no_errno(truncate(filename,2*n));

	  for (j=0; j<G_N_ELEMENTS(procs); j++) {
	       g_test_message("%s, command %u",names[i],j);
	       g_assert_cmpint(stub_message_count,==,0);
	       g_assert_true(run_document(d,procs[j],good));
	       g_assert_cmpint(stub_message_count,>,0);
	       stub_message_count = 0;
	       g_assert_true(d->chunk == bad);
	       g_assert_cmpint(bad->length,==,n);
	       g_assert_cmpint(bad->opencount,==,0);
	       g_assert_false(document_can_undo(d));
	  }

	  g_assert_true(chunk_save(bad,out,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_cmpint(stub_message_count,>,0);
	  g_assert_false(g_file_test(out,G_FILE_TEST_EXISTS));

	  g_assert_cmpint(chunk_zero_crossing_any_forward(bad,NULL,0),==,-1);
	  g_assert_cmpint(chunk_zero_crossing_any_reverse(bad,NULL,n),==,-1);
	  g_assert_cmpint(chunk_zero_crossing_all_forward(bad,NULL,0),==,-1);
	  g_assert_cmpint(chunk_zero_crossing_all_reverse(bad,NULL,n),==,-1);
	  stub_message_count = 0;

	  g_object_unref(d);
	  g_remove(filename);
	  g_free(filename);
     }
     g_object_unref(good);
     g_free(out);
     g_free(data);
     assert_clean();
}

/* Reads from a directory, where read() fails with EISDIR */
static void test_efile_read_error(void)
{
     static const gint16 data[] = { 1,2,3,4 };
     gchar *dirname = g_build_filename(g_getenv("HOME"),"read-error",NULL);
     gchar *filename = g_build_filename(dirname,"a",NULL);
     gchar buf[8],*line = NULL;
     size_t linesize = 0;
     guint16 u16;
     guint32 u32;
     EFILE *in,*out;
     Datasource *ds;

     g_assert_no_errno(g_mkdir(dirname,0700));
     in = e_fopen(dirname,EFILE_READ);
     g_assert_nonnull(in);
     g_assert_cmpint(e_fread_upto(buf,sizeof(buf),in),==,-1);
     g_assert_true(e_fread(buf,sizeof(buf),in));
     g_assert_true(e_fread_u16_xe(&u16,in,FALSE));
     g_assert_true(e_fread_u32_xe(&u32,in,TRUE));
     g_assert_cmpint(e_readline(&line,&linesize,in),==,-1);
     out = e_fopen(filename,EFILE_WRITE);
     g_assert_true(e_copydata(in,out,1));
     g_assert_true(e_copydata(in,out,10000));
     g_assert_false(e_fclose_remove(out));
     g_assert_false(e_fclose(in));
     /* One message each */
     g_assert_cmpint(stub_message_count,==,7);
     stub_message_count = 0;

     /* The audio must not be replaced with uninitialised memory */
     ds = g_object_ref_sink(datasource_new_from_data(
				 g_memdup2(data,sizeof(data)),&s16_mono,
				 sizeof(data)));
     g_free(ds->data.real);
     ds->type = DATASOURCE_VIRTUAL;
     ds->data.virtual.filename = g_strdup(dirname);
     ds->data.virtual.offset = 0;
     g_assert_true(datasource_realize(ds,DITHER_NONE));
     g_assert_cmpint(ds->type,==,DATASOURCE_VIRTUAL);
     g_assert_cmpint(ds->opencount,==,0);
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     g_object_unref(ds);

#ifdef __linux__
     /* A regular file, where nothing can be read at the start. No other file
      * type must be tried. */
     g_assert_null(chunk_load("/proc/self/mem",DITHER_NONE,NULL));
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
#endif

     g_free(line);
     g_assert_no_errno(g_rmdir(dirname));
     g_free(filename);
     g_free(dirname);
     assert_clean();
}

#define assert_message(part) do { \
     g_assert_cmpint(stub_message_count,==,1); \
     g_assert_nonnull(strstr(stub_message,part)); \
     stub_message_count = 0; } while (0)

/* A file name can have any bytes, but the messages must be UTF-8. The stubs check
 * that. */
static void test_efile_other_charset(void)
{
     static const gchar *names[] = { "no\xe9.wav","no\xe9.raw",
#ifdef HAVE_LIBSNDFILE
				      "no\xe9.aiff"
#endif
     };
     gchar *filename,*dirname;
     Chunk *c;
     Document *d;
     guint i;
     for (i=0; i<G_N_ELEMENTS(names); i++) {
	  filename = g_build_filename(g_getenv("HOME"),names[i],NULL);
	  g_assert_null(chunk_load(filename,DITHER_NONE,NULL));
	  assert_message("does not exist");
	  g_assert_no_errno(g_mkdir(filename,0700));
	  g_assert_null(chunk_load(filename,DITHER_NONE,NULL));
	  assert_message("not a regular file");
	  dirname = filename;
	  filename = g_build_filename(dirname,"missing",names[i],NULL);
	  c = split_chunk();
	  g_assert_true(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  assert_message("no");
	  g_free(filename);

	  /* The file itself keeps its name */
	  filename = g_build_filename(dirname,names[i],NULL);
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_true(g_file_test(filename,G_FILE_TEST_EXISTS));
	  g_object_unref(c);
	  if (!g_str_has_suffix(filename,".raw")) {
	       d = g_object_ref_sink(load_document(filename));
	       g_assert_cmpstr(d->filename,==,filename);
	       g_assert_true(g_utf8_validate(d->titlename,-1,NULL));
	       g_object_unref(d);
	  }
	  g_assert_no_errno(g_unlink(filename));
	  g_assert_no_errno(g_rmdir(dirname));
	  g_free(filename);
	  g_free(dirname);
     }
     assert_clean();
}

static void test_efile_write_error(void)
{
     EFILE *f = e_fopen("/dev/null",EFILE_READ);
     gchar *msg = g_strdup_printf("Could not write to /dev/null: %s",
				  g_strerror(EBADF));

     g_assert_true(e_fwrite("abc",3,f));
     g_assert_cmpint(stub_message_count,==,1);
     g_assert_cmpstr(stub_message,==,msg);
     stub_message_count = 0;
     g_assert_false(e_fclose(f));
     g_free(msg);
     assert_clean();
}

/* Standard error of a command that can't be read must not give any text */
static void test_pipe_read_error(void)
{
     int fds[3],null;
     gpointer handle = pipe_dialog_open_pipe("true",NULL,fds,TRUE);

     g_assert_nonnull(handle);
     null = g_open("/dev/null",O_WRONLY,0);
     g_assert_no_errno(dup2(null,fds[2]));
     close(null);
     g_assert_false(pipe_dialog_error_check(handle));
     g_assert_cmpstr(stub_program_errors,==,"");
     g_assert_false(pipe_dialog_close(handle));
     assert_clean();
}

/* Reading again after an error must not continue where the error was */
static void test_read_again(void)
{
     const guint n = 100000;
     gint16 *data = g_new(gint16,n),*buf = g_new(gint16,n);
     gchar *filename = g_build_filename(g_getenv("HOME"),"again.wav",NULL);
     gchar *contents;
     gsize size;
     Chunk *c;
     ChunkHandle *ch;
     FILE *f;
     guint i;

     for (i=0; i<n; i++) data[i] = i%1000;
     c = new_chunk(&s16_mono,data,n*sizeof(gint16));
     g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
     g_object_unref(c);
     g_assert_true(g_file_get_contents(filename,&contents,&size,NULL));
     c = g_object_ref_sink(chunk_load(filename,DITHER_NONE,NULL));
     ch = chunk_open(c);
     g_assert_nonnull(ch);

     g_assert_no_errno(truncate(filename,n));
     g_assert_cmpint(chunk_read_array(ch,0,n*sizeof(gint16),buf,DITHER_NONE,
				      NULL),==,0);
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;

     f = g_fopen(filename,"r+");
     g_assert_cmpint(fwrite(contents,1,size,f),==,size);
     fclose(f);
     g_assert_cmpint(chunk_read_array(ch,0,2000,buf,DITHER_NONE,NULL),==,2000);
     for (i=0; i<1000; i++)
	  g_assert_cmpint(GINT16_FROM_LE(buf[i]),==,data[i]);

     chunk_close(ch);
     g_object_unref(c);
     g_unlink(filename);
     g_free(contents);
     g_free(filename);
     g_free(buf);
     g_free(data);
     assert_clean();
}

static void assert_refused(Chunk *c)
{
     g_assert_null(c);
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
}

/* Rates that the converter can't use must be refused */
static void test_convert_bad_rate(void)
{
     static const gfloat bad_speeds[] = {
	  45000.0, INFINITY, NAN, 0.0, -1.0, -INFINITY, 1e-20
     };
     static const gint bad_rates[] = { 0, -1, G_MININT };
     static const gchar *methods[] = { "src1", "src5", "repeat" };
     Chunk *c = split_chunk();
     guint i,j;

     for (i=0; i<G_N_ELEMENTS(methods); i++) {
	  if (rateconv_driver_index(FALSE,methods[i]) == -1) continue;
	  inifile_set_guint32("speedConv",
			      rateconv_driver_index(FALSE,methods[i]));
	  for (j=0; j<G_N_ELEMENTS(bad_speeds); j++)
	       assert_refused(chunk_convert_speed(c,bad_speeds[j],DITHER_NONE,
						  NULL));
	  for (j=0; j<G_N_ELEMENTS(bad_rates); j++)
	       assert_refused(chunk_convert_samplerate(c,bad_rates[j],
						       methods[i],DITHER_NONE,
						       NULL));
	  if (strcmp(methods[i],"repeat")) {
	       assert_refused(chunk_convert_speed(c,300.0,DITHER_NONE,NULL));
	       assert_refused(chunk_convert_speed(c,0.003,DITHER_NONE,NULL));
	  }
	  /* The largest change for libsamplerate */
	  object_sink(chunk_convert_speed(c,1.0/256.0,DITHER_NONE,NULL));
	  object_sink(chunk_convert_speed(c,254.0,DITHER_NONE,NULL));
	  g_assert_cmpint(stub_message_count,==,0);
	  stub_cancel = TRUE;
	  g_assert_null(chunk_convert_speed(c,0.5,DITHER_NONE,NULL));
	  stub_cancel = FALSE;
     }
     inifile_set("speedConv",NULL);
     g_object_unref(c);
     assert_clean();
}

/* The first conversion must use the method from the settings. The methods are
 * registered only once, so this needs a process of its own. */
static void test_convert_default_method(void)
{
     static const gint16 expected[] = { 0,2,4,6,8 };
     Dataformat to = s16_mono;
     Chunk *c;

     if (!g_test_subprocess()) {
	  g_test_trap_subprocess(NULL,0,0);
	  g_test_trap_assert_passed();
	  return;
     }
     c = split_chunk();
     to.samplerate = 22050;
     inifile_set("RateconvDefault","repeat");
     assert_chunk(chunk_convert(c,&to,DITHER_NONE,NULL),&to,expected,
		  sizeof(expected));
     inifile_set("RateconvDefault",NULL);
     g_object_unref(c);
     assert_clean();
}

static void test_convert_empty(void)
{
     Dataformat to = s16_mono;
     Chunk *c = empty_chunk(&s16_mono), *d, *e;
     off_t align;

     to.samplesize = 4;
     to.samplebytes = 8;
     to.channels = 2;
     to.samplerate = 22050;
     assert_chunk(chunk_convert(c,&to,DITHER_NONE,NULL),&to,NULL,0);
     assert_chunk(chunk_convert_channels(c,2),&s16_stereo,NULL,0);
     assert_chunk(chunk_convert_speed(c,2.0,DITHER_NONE,NULL),&s16_mono,
		  NULL,0);
     assert_chunk(chunk_amplify(c,2.0,DITHER_NONE,NULL),&s16_mono,NULL,0);

     d = split_chunk();
     object_sink(chunk_sandwich(d,c,0,0,&align,DITHER_NONE,NULL));
     /* Samples can be added to the converted chunk */
     g_object_unref(c);
     c = empty_chunk(&s16_stereo);
     e = g_object_ref_sink(chunk_convert_channels(c,1));
     assert_s16(chunk_insert(e,d,0),0,1,2,3,4,5,6,7,8,9);
     g_object_unref(c);
     g_object_unref(e);
     g_object_unref(d);
     assert_clean();
}

static void assert_file(gchar *filename, gconstpointer data, gsize size)
{
     gchar *contents;
     gsize length;
     g_assert_true(g_file_get_contents(filename,&contents,&length,NULL));
     g_assert_cmpmem(contents,length,data,size);
     g_free(contents);
}

/* The user can choose each of them in Save As */
static void test_save_formats(void)
{
     guint i;
     for (i=0; i<fileformat_count(); i++) {
	  g_assert_nonnull(fileformat_name(i));
	  g_assert_nonnull(fileformat_extension(i));
     }
}

/* If the saving fails, the old file must still be there. main() checks that no
 * other files are left. */
static void test_save_failed(void)
{
     static const gchar *names[] = { "fail.wav","fail.raw",
#ifdef HAVE_LIBSNDFILE
				     "fail.aiff","fail.flac","fail.iff",
				     "fail.sds"
#endif
     };
     const guint n = 833*120; /* Full blocks in the SDS file */
     gint16 *data = g_new(gint16,n);
     Chunk *c;
     Document *d,*d2;
     gchar *filename,*old;
     gsize oldsize;
     struct rlimit limit,small;
     guint i;

     for (i=0; i<n; i++) data[i] = (i*2654435761u) >> 16;
     c = new_chunk(&s16_mono,data,n*sizeof(gint16));
     g_assert_no_errno(getrlimit(RLIMIT_FSIZE,&limit));
     small = limit;
     signal(SIGXFSZ,SIG_IGN);

     for (i=0; i<G_N_ELEMENTS(names); i++) {
	  g_test_message("%s",names[i]);
	  filename = g_build_filename(g_getenv("HOME"),names[i],NULL);
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_true(g_file_get_contents(filename,&old,&oldsize,NULL));
	  /* Libsndfile doesn't report an error at the very end of a FLAC file */
	  small.rlim_cur = oldsize - 100;
	  g_assert_cmpint(stub_message_count,==,0);

	  /* The file isn't used by the chunk */
	  stub_cancel = TRUE;
	  g_assert_true(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  stub_cancel = FALSE;
	  assert_file(filename,old,oldsize);

	  /* The disk gets full */
	  g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&small));
	  g_assert_true(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&limit));
	  g_assert_cmpint(stub_message_count,>,0);
	  stub_message_count = 0;
	  assert_file(filename,old,oldsize);

	  /* The same audio must give the same file as the first time. IFF files
	   * contain their own name. */
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  assert_file(filename,old,oldsize);

	  if (!g_str_has_suffix(filename,".raw")) {
	       /* The file is used by two documents */
	       d = g_object_ref_sink(load_document(filename));
	       d2 = g_object_ref_sink(load_document(filename));
	       document_update(d,chunk_remove_part(d->chunk,0,120),0,-120);
	       stub_cancel = TRUE;
	       g_assert_true(save_document(d,filename));
	       stub_cancel = FALSE;
	       assert_file(filename,old,oldsize);
	       g_assert_true(document_can_undo(d));

	       /* The copy for the second document doesn't fit. SDS files are
		* copied to a temporary file when they are opened. */
	       if (!g_str_has_suffix(filename,".sds")) {
		    g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&small));
		    g_assert_true(datasource_backup_unlink(filename));
		    g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&limit));
		    assert_file(filename,old,oldsize);
		    stub_message_count = 0;
	       }

	       g_assert_false(save_document(d,filename));
	       g_assert_cmpint(stub_message_count,==,0);
	       g_object_unref(d2);
	       d2 = g_object_ref_sink(load_document(filename));
	       g_assert_cmpint(d2->chunk->length,==,n-120);
	       g_object_unref(d);
	       g_object_unref(d2);
	  }
	  g_free(old);
	  g_unlink(filename);
	  g_free(filename);
     }
     signal(SIGXFSZ,SIG_DFL);
     g_object_unref(c);
     g_free(data);
     assert_clean();
}

/* The document must stay readable, and the links must be kept */
static void test_save_link(void)
{
     static const gchar *exts[] = { "wav","wav",
#ifdef HAVE_LIBSNDFILE
				    "aiff","flac"
#endif
     };
     gchar *home = g_strdup(g_getenv("HOME"));
     gchar *dir = g_build_filename(home,"d",NULL);
     gchar *real,*rel,*absolute,*chain,*names[4],*to[4],*c,*old;
     gsize oldsize;
     Chunk *chunk;
     Document *d,*d2;
     struct rlimit limit,small;
     guint i,j,pass;

     g_assert_no_errno(getrlimit(RLIMIT_FSIZE,&limit));
     small = limit;
     small.rlim_cur = 1;
     signal(SIGXFSZ,SIG_IGN);
     g_assert_no_errno(g_mkdir(dir,0777));
     for (i=0; i<G_N_ELEMENTS(exts); i++) {
	  /* The first WAV file isn't kept in memory */
	  inifile_set_guint32(INI_SETTING_REALMAX,
			      i==0 ? 1 : INI_SETTING_REALMAX_DEFAULT);
	  real = g_strdup_printf("%s/real.%s",dir,exts[i]);
	  rel = g_strdup_printf("%s/rel.%s",home,exts[i]);
	  absolute = g_strdup_printf("%s/abs.%s",home,exts[i]);
	  chain = g_strdup_printf("%s/chain.%s",dir,exts[i]);
	  names[0] = rel;
	  to[0] = g_strdup_printf("d/real.%s",exts[i]);
	  names[1] = absolute;
	  to[1] = g_strdup(real);
	  names[2] = chain;
	  to[2] = g_strdup_printf("../rel.%s",exts[i]);
	  names[3] = real;
	  to[3] = NULL;
	  for (j=0; j<3; j++) g_assert_no_errno(symlink(to[j],names[j]));

	  /* A link to nothing */
	  chunk = split_chunk();
	  for (j=0; j<3; j++) {
	       g_assert_true(chunk_save(chunk,names[j],-1,TRUE,DITHER_NONE,
					NULL));
	       g_assert_cmpint(stub_message_count,==,1);
	       stub_message_count = 0;
	       g_assert_false(g_file_test(real,G_FILE_TEST_EXISTS));
	  }

	  for (j=0; j<3; j++) {
	       g_test_message("%s",names[j]);
	       g_assert_false(chunk_save(chunk,real,-1,TRUE,DITHER_NONE,NULL));
	       d = g_object_ref_sink(load_document(names[j]));
	       /* The same file under another name */
	       d2 = g_object_ref_sink(load_document(names[j+1]));

	       g_assert_true(g_file_get_contents(real,&old,&oldsize,NULL));
	       document_update(d,chunk_remove_part(d->chunk,0,1),0,-1);
	       stub_cancel = TRUE;
	       g_assert_true(save_document(d,names[j]));
	       stub_cancel = FALSE;
	       g_assert_cmpint(stub_message_count,==,0);
	       g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&small));
	       g_assert_true(save_document(d,names[j]));
	       g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&limit));
	       g_assert_cmpint(stub_message_count,>,0);
	       stub_message_count = 0;
	       if (geteuid() != 0) {
		    g_assert_no_errno(g_chmod(dir,0555));
		    g_assert_true(save_document(d,names[j]));
		    g_assert_no_errno(g_chmod(dir,0777));
		    g_assert_cmpint(stub_message_count,==,1);
		    stub_message_count = 0;
	       }
	       assert_file(real,old,oldsize);
	       g_free(old);
	       document_undo(d);

	       for (pass=0; pass<3; pass++) {
		    document_update(d,chunk_remove_part(d->chunk,0,1),0,-1);
		    document_update(d,chunk_remove_part(d->chunk,0,3),0,-3);
		    document_undo(d);
		    g_assert_false(save_document(d,names[j]));
	       }
	       assert_s16(d->chunk,3,4,5,6,7,8,9);
	       assert_s16(d2->chunk,0,1,2,3,4,5,6,7,8,9);
	       assert_s16(chunk_load(real,DITHER_NONE,NULL),3,4,5,6,7,8,9);
	       g_assert_false(g_file_test(real,G_FILE_TEST_IS_SYMLINK));
	       for (pass=0; pass<3; pass++) {
		    c = g_file_read_link(names[pass],NULL);
		    g_assert_cmpstr(c,==,to[pass]);
		    g_free(c);
	       }
	       g_object_unref(d2);
	       g_object_unref(d);
	  }
	  g_object_unref(chunk);
	  for (j=0; j<4; j++) {
	       g_unlink(names[j]);
	       g_free(names[j]);
	       g_free(to[j]);
	  }
     }
     signal(SIGXFSZ,SIG_DFL);
     /* This fails if a temporary folder is left */
     g_assert_no_errno(g_rmdir(dir));
     g_free(dir);
     g_free(home);
     assert_clean();
}

#ifdef HAVE_LIBSNDFILE
/* SD2 files have their format in a second file. A failed save must leave both
 * files alone. */
static void test_save_sd2(void)
{
     gchar *home = g_strdup(g_getenv("HOME"));
     gchar *dir = g_build_filename(home,"d",NULL);
     gchar *real = g_build_filename(dir,"a.sd2",NULL);
     gchar *fork = g_build_filename(dir,"._a.sd2",NULL);
     gchar *link = g_build_filename(home,"link.sd2",NULL);
     gchar *names[2],*old,*oldfork;
     gsize oldsize,oldforksize;
     struct rlimit limit,small;
     Chunk *c = split_chunk();
     Document *d,*d2;
     guint i,j;

     names[0] = real;
     names[1] = link;
     g_assert_no_errno(getrlimit(RLIMIT_FSIZE,&limit));
     small = limit;
     signal(SIGXFSZ,SIG_IGN);
     g_assert_no_errno(g_mkdir(dir,0777));
     g_assert_no_errno(symlink("d/a.sd2",link));
     for (i=0; i<2; i++) {
	  g_test_message("%s",names[i]);
	  g_assert_false(chunk_save(c,real,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_true(g_file_get_contents(real,&old,&oldsize,NULL));
	  g_assert_true(g_file_get_contents(fork,&oldfork,&oldforksize,NULL));
	  g_assert_cmpuint(oldforksize,>,oldsize);
	  d = g_object_ref_sink(load_document(real));
	  d2 = g_object_ref_sink(load_document(real));
	  assert_s16(d->chunk,0,1,2,3,4,5,6,7,8,9);
	  document_update(d,chunk_remove_part(d->chunk,0,1),0,-1);

	  stub_cancel = TRUE;
	  g_assert_true(save_document(d,names[i]));
	  stub_cancel = FALSE;
	  g_assert_cmpint(stub_message_count,==,0);
	  assert_file(real,old,oldsize);
	  assert_file(fork,oldfork,oldforksize);
	  /* No space for the audio, and then only for the audio but not for the
	   * second file */
	  for (j=0; j<2; j++) {
	       small.rlim_cur = j==0 ? 1 : oldsize;
	       g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&small));
	       g_assert_true(save_document(d,names[i]));
	       g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&limit));
	       g_assert_cmpint(stub_message_count,>,0);
	       stub_message_count = 0;
	       assert_file(real,old,oldsize);
	       assert_file(fork,oldfork,oldforksize);
	  }
	  document_undo(d);

	  for (j=0; j<3; j++) {
	       document_update(d,chunk_remove_part(d->chunk,0,1),0,-1);
	       document_update(d,chunk_remove_part(d->chunk,0,3),0,-3);
	       document_undo(d);
	       g_assert_false(save_document(d,names[i]));
	       g_assert_cmpint(stub_message_count,==,0);
	  }
	  assert_s16(chunk_load(real,DITHER_NONE,NULL),3,4,5,6,7,8,9);
	  assert_s16(d->chunk,3,4,5,6,7,8,9);
	  assert_s16(d2->chunk,0,1,2,3,4,5,6,7,8,9);
	  /* Undo the changes since the last save */
	  document_update(d,chunk_remove_part(d->chunk,0,1),0,-1);
	  document_update(d,chunk_remove_part(d->chunk,0,3),0,-3);
	  document_undo(d);
	  document_undo(d);
	  assert_s16(d->chunk,3,4,5,6,7,8,9);
	  g_assert_true(g_file_test(link,G_FILE_TEST_IS_SYMLINK));
	  g_object_unref(d);
	  g_object_unref(d2);
	  g_free(old);
	  g_free(oldfork);
     }
     signal(SIGXFSZ,SIG_DFL);
     g_object_unref(c);
     g_unlink(link);
     g_unlink(real);
     g_unlink(fork);
     /* This fails if a temporary folder is left */
     g_assert_no_errno(g_rmdir(dir));
     g_free(link);
     g_free(fork);
     g_free(real);
     g_free(dir);
     g_free(home);
     assert_clean();
}
#endif

static guint file_mode(const gchar *filename)
{
     GStatBuf s;
     g_assert_no_errno(g_stat(filename,&s));
     return s.st_mode & 07777;
}

/* A replaced file keeps its permissions, a new file follows the umask */
static void test_save_permissions(void)
{
     static const gchar *exts[] = { "wav","raw",
#ifdef HAVE_LIBSNDFILE
				    "aiff","flac","sd2"
#endif
     };
     static const guint modes[] = { 0600, 0640, 0604, 0664, 0755, 0666 };
     gchar *dir = g_build_filename(g_getenv("HOME"),"d",NULL);
     gchar *filename,*fork,*link;
     Chunk *c = split_chunk();
     mode_t mask = umask(027);
     gid_t groups[64];
     GStatBuf s;
     guint i,j;
     int n;

     g_assert_no_errno(g_mkdir(dir,0777));
     for (i=0; i<G_N_ELEMENTS(exts); i++) {
	  filename = g_strdup_printf("%s/a.%s",dir,exts[i]);
	  fork = g_strdup_printf("%s/._a.%s",dir,exts[i]);
	  link = g_strdup_printf("%s/link.%s",g_getenv("HOME"),exts[i]);
	  g_assert_no_errno(symlink(filename,link));
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_cmphex(file_mode(filename),==,0640);
	  for (j=0; j<G_N_ELEMENTS(modes); j++) {
	       g_test_message("%s %o",filename,modes[j]);
	       g_assert_no_errno(g_chmod(filename,modes[j]));
	       g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       g_assert_cmphex(file_mode(filename),==,modes[j]);
	       if (g_file_test(fork,G_FILE_TEST_EXISTS))
		    g_assert_cmphex(file_mode(fork),==,modes[j]);
	       g_assert_false(chunk_save(c,link,-1,TRUE,DITHER_NONE,NULL));
	       g_assert_cmphex(file_mode(filename),==,modes[j]);
	  }

	  /* Root can keep everything, others can keep their own groups */
	  n = getgroups(G_N_ELEMENTS(groups),groups);
	  g_assert_no_errno(g_chmod(filename,0640));
	  if (geteuid() == 0 && chown(filename,1234,1234) == 0) {
	       groups[0] = 1234;
	       n = 1;
	  }
	  for (j=0; (int)j<n; j++) {
	       if (geteuid() != 0 && chown(filename,-1,groups[j]) != 0)
		    continue;
	       g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	       g_assert_cmphex(file_mode(filename),==,0640);
	       g_assert_no_errno(g_stat(filename,&s));
	       g_assert_cmpint(s.st_gid,==,groups[j]);
	       if (groups[j] == 1234 && geteuid() == 0)
		    g_assert_cmpint(s.st_uid,==,1234);
	  }
	  g_unlink(fork);
	  g_unlink(link);
	  g_unlink(filename);
	  g_free(link);
	  g_free(fork);
	  g_free(filename);
     }
     umask(mask);
     g_object_unref(c);
     g_assert_no_errno(g_rmdir(dir));
     g_free(dir);
     assert_clean();
}

/* The first save of a temporary WAV file only links to it. That must not make
 * different saved files share their permissions. */
static void test_save_shared(void)
{
     static const gint16 data[] = { 1,2,3,4 };
     static const struct { guint mask,old; } modes[] = {
	  { 0077,0644 }, { 0022,0600 }, { 0022,0666 } };
     gchar *home = g_strdup(g_getenv("HOME"));
     gchar *a = g_build_filename(home,"a.wav",NULL);
     gchar *b = g_build_filename(home,"b.wav",NULL);
     gchar *names[2];
     Dataformat le = s16_mono;
     TempFile tmp;
     Document *d;
     Chunk *c;
     mode_t mask = umask(022);
     GStatBuf s;
     guint i,j,new;

     le.bigendian = FALSE;
     for (i=0; i<2*G_N_ELEMENTS(modes); i++) {
	  /* Save a new file and over an old one, in both orders */
	  new = i&1;
	  names[new] = a;
	  names[!new] = b;
	  umask(modes[i/2].mask);
	  g_assert_true(g_file_set_contents(b,"x",1,NULL));
	  g_assert_no_errno(g_chmod(b,modes[i/2].old));
	  tmp = tempfile_init(&le,TRUE);
	  g_assert_false(tempfile_write(tmp,(gpointer)data,sizeof(data)));
	  c = g_object_ref_sink(tempfile_finished(tmp));
	  for (j=0; j<2; j++) {
	       g_assert_false(chunk_save(c,names[j],-1,TRUE,DITHER_NONE,NULL));
	       g_assert_no_errno(g_stat(names[j],&s));
	       g_assert_cmpint(s.st_nlink,==,j==0 ? 2 : 1);
	  }
	  g_assert_cmphex(file_mode(a),==,0666 & ~modes[i/2].mask);
	  g_assert_cmphex(file_mode(b),==,modes[i/2].old);
	  assert_chunk(chunk_load(a,DITHER_NONE,NULL),&le,data,sizeof(data));
	  assert_chunk(chunk_load(b,DITHER_NONE,NULL),&le,data,sizeof(data));
	  g_object_unref(c);
	  g_unlink(a);
	  g_unlink(b);
     }

     /* An opened file becomes a temporary file when it's saved over */
     umask(022);
     inifile_set_guint32(INI_SETTING_REALMAX,1);
     c = split_chunk();
     g_assert_false(chunk_save(c,a,-1,TRUE,DITHER_NONE,NULL));
     g_assert_false(chunk_save(c,b,-1,TRUE,DITHER_NONE,NULL));
     g_object_unref(c);
     g_assert_no_errno(g_chmod(a,0600));
     for (i=0; i<2; i++) {
	  d = g_object_ref_sink(load_document(a));
	  g_assert_false(save_document(d,a));
	  if (i == 0)
	       g_assert_false(save_document(d,a));
	  else
	       g_unlink(b);
	  g_assert_false(save_document(d,b));
	  g_assert_cmphex(file_mode(a),==,0600);
	  g_assert_cmphex(file_mode(b),==,0644);
	  g_object_unref(d);
     }
     inifile_set_guint32(INI_SETTING_REALMAX,INI_SETTING_REALMAX_DEFAULT);

     umask(mask);
     g_unlink(a);
     g_unlink(b);
     g_free(a);
     g_free(b);
     g_free(home);
     assert_clean();
}

#ifdef __linux__
/* With an ACL, the group bits of the mode are not the access of the group */
static void test_save_acl(void)
{
     static const gchar access[] = "system.posix_acl_access";
     /* user::rw-, user:<id>:rw-, group::---, mask::rw-, other::---. See
      * linux/posix_acl_xattr.h */
     guint8 acl[] = { 2,0,0,0,
		      1,0, 6,0, 255,255,255,255,
		      2,0, 6,0, 0,0,0,0,
		      4,0, 0,0, 255,255,255,255,
		      16,0, 6,0, 255,255,255,255,
		      32,0, 0,0, 255,255,255,255 };
     guint8 buf[256];
     gchar *dir = g_build_filename(g_getenv("HOME"),"d",NULL);
     gchar *filename = g_build_filename(dir,"a.wav",NULL);
     Chunk *c = split_chunk();

     put_le(acl+16,getuid(),4);
     g_assert_no_errno(g_mkdir(dir,0777));
     g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
     if (setxattr(filename,access,acl,sizeof(acl),0) != 0)
	  g_test_skip("The file system has no ACLs");
     else {
	  g_assert_cmphex(file_mode(filename),==,0660);
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_cmphex(file_mode(filename),==,0660);
	  g_assert_cmpmem(buf,getxattr(filename,access,buf,sizeof(buf)),
			  acl,sizeof(acl));

	  /* A file without an ACL doesn't get one from the folder */
	  g_assert_no_errno(removexattr(filename,access));
	  g_assert_no_errno(g_chmod(filename,0640));
	  acl[6] = 7;	/* New folders need x */
	  g_assert_no_errno(setxattr(dir,"system.posix_acl_default",acl,
				     sizeof(acl),0));
	  g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
	  g_assert_cmphex(file_mode(filename),==,0640);
	  g_assert_cmpint(getxattr(filename,access,buf,sizeof(buf)),==,-1);
	  g_assert_cmpint(errno,==,ENODATA);
     }
     g_object_unref(c);
     g_unlink(filename);
     g_assert_no_errno(g_rmdir(dir));
     g_free(filename);
     g_free(dir);
     assert_clean();
}
#endif

/* Opens a file that the program should either refuse with a message, or open
 * with the given number of frames. */
static void check_wav_header(const guint8 *contents, gsize size, int frames,
			     gboolean message)
{
     gchar *filename = g_build_filename(g_getenv("HOME"),"header.wav",NULL);
     sample_t *buf;
     Chunk *c;
     ChunkHandle *ch;

     g_assert_true(g_file_set_contents(filename,(const gchar *)contents,size,
				       NULL));
     c = chunk_load(filename,DITHER_NONE,NULL);
     g_assert_cmpint(stub_message_count > 0,==,message);
     stub_message_count = 0;
     if (frames < 0)
	  g_assert_null(c);
     else {
	  g_assert_nonnull(c);
	  g_object_ref_sink(c);
	  g_assert_cmpint(c->length,==,frames);
	  if (frames > 0) {
	       buf = g_new(sample_t,frames*c->format.channels);
	       ch = chunk_open(c);
	       g_assert_cmpint(chunk_read_array_fp(ch,0,frames,buf,DITHER_NONE,
						   NULL),==,frames);
	       chunk_close(ch);
	       g_free(buf);
	  }
	  g_object_unref(c);
     }
     g_unlink(filename);
     g_free(filename);
     assert_clean();
}

/* Chunks of an odd size, with and without the padding byte, before the format
 * and between the format and the audio */
static void test_wav_odd_chunks(void)
{
     static const struct {
	  const gchar *fmt,*data;	/* What to insert before each chunk */
	  guint fmtlen,datalen;
	  int pad;			/* Is there padding after data? */
	  int frames;
     } tests[] = {
	  { "JUNK\4\0\0\0abcd","JUNK\4\0\0\0abcd",12,12,-1,60 },
	  { "JUNK\3\0\0\0abc\0","",12,0,-1,60 },
	  { "","JUNK\3\0\0\0abc\0",0,12,1,60 },
	  { "JUNK\3\0\0\0abc\0JUNK\1\0\0\0a\0","JUNK\1\0\0\0a\0",22,10,1,60 },
	  { "JUNK\3\0\0\0abcx","JUNK\3\0\0\0abcx",12,12,1,60 },
	  { "JUNK\3\0\0\0abc","",11,0,-1,60 },
	  { "","JUNK\3\0\0\0abc",0,11,0,60 },
	  { "JUNK\3\0\0\0abcJUNK\1\0\0\0a","JUNK\1\0\0\0a",20,9,0,60 },
	  { "JUNK\3\0\0\0abc\0","JUNK\3\0\0\0abc",12,11,0,60 },
	  { "JUNK\3\0\0\0abc","JUNK\3\0\0\0abc\0",11,12,1,60 },
	  /* A name that isn't ASCII */
	  { "JUNK\3\0\0\0abc\0\0\0\0\0\0\0\0","",19,0,-1,60 },
	  /* No chunk where either rule looks for it */
	  { "JUNK\3\0\0\0abc\0\0","",13,0,-1,-1 }
     };
     guint8 fmt[8+17+1],data[8+240+1],file[400],*p;
     guint i,j,l;

     memcpy(fmt,wav_header+12,24);
     put_le(fmt+10,2,2);
     put_le(fmt+16,44100*4,4);
     put_le(fmt+20,4,2);
     put_le(fmt+22,16,2);
     fmt[24] = fmt[25] = 0;
     memset(data,0,sizeof(data));
     memcpy(data,"data\xF0",5);

     for (i=0; i<G_N_ELEMENTS(tests); i++) {
	  /* The format chunk has an even size, an odd size with a padding byte
	   * or an odd size without it */
	  for (j=0; j<3; j++) {
	       /* Padding after only one of two chunks in a row */
	       if (j > 0 && tests[i].pad >= 0 && tests[i].pad != (j == 1))
		    continue;
	       g_test_message("test %d, format chunk %d",i,j);
	       l = (j == 0) ? 16 : 17;
	       put_le(fmt+4,l,4);
	       memcpy(file,"RIFF____WAVE",12);
	       p = file+12;
	       memcpy(p,tests[i].fmt,tests[i].fmtlen);
	       p += tests[i].fmtlen;
	       memcpy(p,fmt,8+l+(j == 1));
	       p += 8+l+(j == 1);
	       memcpy(p,tests[i].data,tests[i].datalen);
	       p += tests[i].datalen;
	       memcpy(p,data,8+240);
	       p += 8+240;
	       put_le(file+4,p-file-8,4);
	       check_wav_header(file,p-file,tests[i].frames,
				tests[i].frames < 0);
	  }
     }
}

static void test_wav_bad_header(void)
{
     /* 240 bytes of audio, 60 frames in the unchanged file */
     static const struct {
	  int format,offset,bytes; 
	  guint32 value; 
	  int frames; 
	  gboolean message;
     } tests[] = {
	  { 1,22,2,0,-1,TRUE },			/* Channels */
	  { 1,22,2,9,13,FALSE },
	  { 1,22,2,65535,0,FALSE },
	  { 1,24,4,0,-1,TRUE },			/* Sample rate */
	  { 1,24,4,1,60,FALSE },
	  { 1,24,4,0xFFFFFFFF,60,FALSE },
	  { 1,28,4,0,60,FALSE },		/* Bytes per second */
	  { 1,32,2,0,60,TRUE },			/* Bytes per frame */
	  { 1,32,2,65535,60,FALSE },
	  { 1,34,2,0,-1,TRUE },			/* Bits per sample */
	  { 1,34,2,1,120,FALSE },
	  { 1,34,2,12,60,FALSE },
	  { 1,34,2,32,30,FALSE },
	  { 1,34,2,33,-1,TRUE },
	  { 1,34,2,64,-1,TRUE },
	  { 1,34,2,65535,-1,TRUE },
	  { 3,34,2,0,-1,TRUE },
	  { 3,34,2,16,-1,TRUE },
	  { 3,34,2,32,30,FALSE },
	  { 3,34,2,64,15,FALSE },
	  { 3,34,2,80,-1,TRUE },
	  { 1,16,4,0,-1,TRUE },			/* Size of the fmt chunk */
	  { 1,16,4,15,-1,TRUE },
	  { 1,16,4,17,-1,TRUE },
	  { 1,16,4,0x7FFFFFFF,-1,TRUE },
	  { 1,16,4,0xFFFFFFFF,-1,TRUE },
	  { 1,4,4,0,60,FALSE },			/* Size of the file */
	  { 1,4,4,0xFFFFFFFF,60,FALSE },
	  { 1,40,4,0,0,FALSE },			/* Size of the data chunk */
	  { 1,40,4,3,0,FALSE },
	  { 1,40,4,239,59,FALSE },
	  { 1,40,4,241,60,FALSE },
	  { 1,40,4,0x7FFFFFFF,60,FALSE },
	  { 1,40,4,0xFFFFFFFF,60,FALSE },
	  { 0x55,22,2,0,-1,TRUE }		/* Not PCM */
     };
     guint8 file[44+240] = { 0 }, damaged[sizeof(file)];
#ifdef HAVE_LIBSNDFILE
     guint8 ext[68+240];
#endif
     guint i;

     memcpy(file,wav_header,sizeof(wav_header));
     put_le(file+4,sizeof(file)-8,4);
     put_le(file+22,2,2);
     put_le(file+28,44100*4,4);
     put_le(file+32,4,2);
     put_le(file+34,16,2);
     put_le(file+40,240,4);
     check_wav_header(file,sizeof(file),60,FALSE);

     for (i=0; i<G_N_ELEMENTS(tests); i++) {
	  g_test_message("format %d, value %u at byte %d",tests[i].format,
			 tests[i].value,tests[i].offset);
	  memcpy(damaged,file,sizeof(file));
	  put_le(damaged+20,tests[i].format,2);
	  put_le(damaged+tests[i].offset,tests[i].value,tests[i].bytes);
	  check_wav_header(damaged,sizeof(damaged),tests[i].frames,
			   tests[i].message);
     }

     /* Truncated files. Shorter ones aren't seen as wav files. */
     for (i=12; i<sizeof(file); i++)
	  check_wav_header(file,i,i<44 ? -1 : (i-44)/4,i<44);

#ifdef HAVE_LIBSNDFILE
     /* WAVE_FORMAT_EXTENSIBLE, which Libsndfile reads */
     memcpy(ext,file,36);
     memcpy(ext+36,"\26\0\20\0\3\0\0\0"
	    "\1\0\0\0\0\0\20\0\x80\0\0\xAA\0\x38\x9B\x71",24);
     memcpy(ext+60,file+36,8+240);
     put_le(ext+4,sizeof(ext)-8,4);
     put_le(ext+16,40,4);
     put_le(ext+20,0xFFFE,2);
     check_wav_header(ext,sizeof(ext),60,FALSE);
     put_le(ext+32,0,2);
     check_wav_header(ext,sizeof(ext),60,TRUE);
     put_le(ext+22,0,2);
     check_wav_header(ext,sizeof(ext),-1,TRUE);
     for (i=12; i<60; i++)
	  check_wav_header(ext,i,-1,TRUE);
#endif
}

static void assert_private(const gchar *filename)
{
     gchar *dir = g_path_get_dirname(filename);
     g_assert_true(g_file_test(filename,G_FILE_TEST_IS_REGULAR));
     g_assert_cmphex(file_mode(dir),==,0700);
     g_free(dir);
}

/* Other users can't read temporary files, whatever their permissions are, and
 * other names of the same file keep theirs. */
static void test_tempfile_private(void)
{
     static const gint16 data[] = { 1,2,3,4 };
     gchar *a = g_build_filename(g_getenv("HOME"),"a.wav",NULL);
     gchar *b = g_build_filename(g_getenv("HOME"),"b.wav",NULL);
     mode_t mask = umask(022);
     TempFile tmp = tempfile_init(&s16_mono,TRUE);
     Chunk *c,*d;

     g_assert_false(tempfile_write(tmp,(gpointer)data,sizeof(data)));
     c = g_object_ref_sink(tempfile_finished(tmp));
     assert_private(((DataPart *)c->parts->data)->ds->data.virtual.filename);
     g_assert_false(chunk_save(c,a,-1,TRUE,DITHER_NONE,NULL));
     g_assert_cmphex(file_mode(a),==,0644);

     /* An opened file with two names, used by two chunks. The first gets a
      * copy and the second the file itself. */
     g_assert_no_errno(link(a,b));
     inifile_set_guint32(INI_SETTING_REALMAX,1);
     g_object_unref(c);
     c = g_object_ref_sink(chunk_load(a,DITHER_NONE,NULL));
     d = g_object_ref_sink(chunk_load(a,DITHER_NONE,NULL));
     inifile_set_guint32(INI_SETTING_REALMAX,INI_SETTING_REALMAX_DEFAULT);
     g_assert_false(datasource_backup_unlink(a));
     g_assert_false(g_file_test(a,G_FILE_TEST_EXISTS));
     assert_private(((DataPart *)c->parts->data)->ds->data.virtual.filename);
     assert_private(((DataPart *)d->parts->data)->ds->data.virtual.filename);
     g_assert_cmphex(file_mode(b),==,0644);
     g_object_unref(c);
     g_object_unref(d);

     umask(mask);
     g_unlink(b);
     g_free(a);
     g_free(b);
     assert_clean();
}

static gchar *temp_file_dir(void)
{
     gchar *c = get_temp_filename(0);
     gchar *dir = g_path_get_dirname(c);
     g_free(c);
     return dir;
}

/* The private directory is only used again if nobody has replaced it. */
static void test_tempfile_replaced(void)
{
     gchar *dir = temp_file_dir();
     gchar *moved = g_strconcat(dir,"-moved",NULL);
     gchar *c;
     int i;

     c = temp_file_dir();
     g_assert_cmpstr(c,==,dir);
     g_free(c);

     g_assert_no_errno(g_rename(dir,moved));
     for (i=0; i<2; i++) {
	  if (i == 0) {
	       g_assert_no_errno(g_mkdir(dir,0700));
	       g_assert_no_errno(g_chmod(dir,0777));
	  } else
	       g_assert_no_errno(symlink(moved,dir));
	  c = temp_file_dir();
	  g_assert_cmpstr(c,!=,dir);
	  g_assert_cmphex(file_mode(c),==,0700);
	  g_assert_no_errno(g_remove(dir));
	  g_free(dir);
	  dir = c;
	  if (i == 0) g_assert_no_errno(g_rmdir(dir));
     }

     g_assert_no_errno(g_rmdir(moved));
     g_free(moved);
     g_free(dir);
     assert_clean();
}

/* Files of a crashed session are found in its private directory, and directly
 * in the temporary directory where older versions put them. */
static void test_tempfile_recover(void)
{
     gchar *dir = get_temp_directory(0);
     gchar *priv,*empty,*files[2];
     struct session *s;
     pid_t p = fork();

     if (p == 0) _exit(0);
     g_assert_cmpint(waitpid(p,NULL,0),==,p);
     priv = g_strdup_printf("%s/mhwaveedit-dir-%d-123abc",dir,(int)p);
     empty = g_strdup_printf("%s/mhwaveedit-dir-%d-abcdef",dir,(int)p);
     files[0] = g_strdup_printf("%s/mhwaveedit-temp-%d-0001-7",dir,(int)p);
     files[1] = g_strdup_printf("%s/mhwaveedit-temp-%d-0002-7",priv,(int)p);
     g_assert_no_errno(g_mkdir(priv,0700));
     g_assert_no_errno(g_mkdir(empty,0700));
     g_assert_true(g_file_set_contents(files[0],"x",1,NULL));
     g_assert_true(g_file_set_contents(files[1],"xy",2,NULL));

     session_init();
     g_assert_false(g_file_test(empty,G_FILE_TEST_EXISTS));
     g_assert_cmpint(g_list_length(session_list),==,1);
     s = session_list->data;
     g_assert_cmpint(s->id,==,7);
     g_assert_cmpint(s->size,==,3);
     g_assert_cmpint(g_list_length(s->datafiles),==,2);
     g_assert_cmpstr(s->datafiles->data,==,files[0]);
     g_assert_cmpstr(s->datafiles->next->data,==,files[1]);
     g_assert_false(session_delete(s));
     session_quit();

     session_init();
     g_assert_null(session_list);
     g_assert_false(g_file_test(priv,G_FILE_TEST_EXISTS));
     session_quit();

     g_free(files[0]);
     g_free(files[1]);
     g_free(priv);
     g_free(empty);
     assert_clean();
}

/* Large results are written to the file in blocks that split the frames */
static void test_tempfile_many_channels(void)
{
     static const guint channels[] = { 40, 2100 };
     Dataformat fmt = s16_mono;
     gint16 *data;
     guint i,j,k,l,n,size,blocks[4];
     TempFile tmp;

     for (i=0; i<G_N_ELEMENTS(channels); i++) {
	  fmt.channels = channels[i];
	  fmt.samplebytes = fmt.samplesize * fmt.channels;
	  n = (2 * INI_SETTING_REALMAX_DEFAULT) / fmt.samplebytes;
	  size = n * fmt.samplebytes;
	  data = g_malloc(size);
	  for (j=0; j<size/sizeof(gint16); j++) data[j] = j*7;

	  /* Whole frames, everything at once and two sizes of partial frames */
	  blocks[0] = fmt.samplebytes;
	  blocks[1] = size;
	  blocks[2] = 4096;
	  blocks[3] = 33;
	  for (j=0; j<G_N_ELEMENTS(blocks); j++)
	       for (k=0; k<2; k++) {
		    tmp = tempfile_init(&fmt,k);
		    for (l=0; l<size; l+=blocks[j])
			 g_assert_false(tempfile_write(tmp,(gchar *)data+l,
						       MIN(blocks[j],size-l)));
		    assert_chunk(tempfile_finished(tmp),&fmt,data,size);
	       }

	  /* Stop in the middle of a frame */
	  tmp = tempfile_init(&fmt,TRUE);
	  g_assert_false(tempfile_write(tmp,data,fmt.samplebytes+70));
	  tempfile_abort(tmp);
	  g_free(data);
     }
     assert_clean();
}

/* If one of the files of a temporary chunk can't be finished, the rest of the
 * audio is only kept for recordings. */
static void test_tempfile_finish_error(void)
{
     static const gint16 a[] = { 1,2 }, b[] = { 3,4 };
     TempFile tmp;
     GList *dirs;
     gint fd,null;
     guint i;
     Chunk *c;

     dirs = g_list_append(NULL,(gpointer)g_getenv("HOME"));
     dirs = g_list_append(dirs,(gpointer)g_getenv("HOME"));
     set_temp_directories(dirs);
     g_list_free(dirs);
     inifile_set_guint32(INI_SETTING_REALMAX,1);
     for (i=0; i<2; i++) {
	  /* The first temporary file gets the lowest free number */
	  fd = g_open("/dev/null",O_RDONLY,0);
	  g_assert_no_errno(fd);
	  close(fd);
	  tmp = tempfile_init(&s16_mono,i==1);
	  g_assert_false(tempfile_write(tmp,(gpointer)a,sizeof(a)));
	  /* Now the first file can't be written any more, so the second one is
	   * used */
	  null = g_open("/dev/null",O_RDONLY,0);
	  g_assert_no_errno(dup2(null,fd));
	  close(null);
	  g_assert_false(tempfile_write(tmp,(gpointer)b,sizeof(b)));
	  c = tempfile_finished(tmp);
	  g_assert_cmpint(stub_message_count,>,0);
	  stub_message_count = 0;
	  if (i == 0) g_assert_null(c);
	  else assert_chunk(c,&s16_mono,b,sizeof(b));
     }
     inifile_set_guint32(INI_SETTING_REALMAX,INI_SETTING_REALMAX_DEFAULT);
     set_temp_directories(NULL);
     assert_clean();
}

/* A recording that was stopped by a full disk has only what was written */
static void test_tempfile_disk_full(void)
{
     static const gint16 data[1000] = { 1,2,3 };
     struct rlimit limit,small;
     TempFile tmp;
     gboolean b;

     g_assert_no_errno(getrlimit(RLIMIT_FSIZE,&limit));
     small = limit;
     small.rlim_cur = 44 + sizeof(data) + 100;
     signal(SIGXFSZ,SIG_IGN);
     tmp = tempfile_init(&s16_mono,TRUE);
     g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&small));
     g_assert_false(tempfile_write(tmp,(gpointer)data,sizeof(data)));
     b = tempfile_write(tmp,(gpointer)data,sizeof(data));
     g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&limit));
     g_assert_true(b);
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     assert_chunk(tempfile_finished(tmp),&s16_mono,data,sizeof(data));
     assert_clean();
}

static gboolean loud_proc(void *in, guint sample_size,
			  chunk_writeout_func out_func, WriteoutID id,
			  Dataformat *format)
{
     sample_t s = 2.0;
     return out_func(id,&s,sizeof(s));
}

static int broken_fd;

static gboolean break_proc(void *in, guint sample_size,
			   chunk_writeout_func out_func, WriteoutID id,
			   Dataformat *format)
{
     int null = g_open("/dev/null",O_RDONLY,0);
     g_assert_no_errno(dup2(null,broken_fd));
     close(null);
     return FALSE;
}

/* An effect whose result is clipped, and whose file can't be finished. There
 * is nothing left to ask the user about. */
static void test_filter_finish_error(void)
{
     static const gint16 data[] = { 1,2,3 };
     Chunk *c = new_chunk(&s16_mono,data,sizeof(data));

     chunk_filter_use_floating_tempfiles = FALSE;
     inifile_set_guint32(INI_SETTING_REALMAX,1);
     /* The temporary file gets the lowest free number */
     broken_fd = g_open("/dev/null",O_RDONLY,0);
     g_assert_no_errno(broken_fd);
     close(broken_fd);
     g_assert_null(chunk_filter(c,loud_proc,break_proc,CHUNK_FILTER_ONE,TRUE,
				DITHER_NONE,NULL,NULL));
     g_assert_cmpint(stub_message_count,==,1);
     g_assert_true(g_str_has_prefix(stub_message,"Could not write to "));
     stub_message_count = 0;
     inifile_set_guint32(INI_SETTING_REALMAX,INI_SETTING_REALMAX_DEFAULT);
     chunk_filter_use_floating_tempfiles = TRUE;
     g_object_unref(c);
     assert_clean();
}

/* The only temporary directory is removed after the program has started */
static void test_tempfile_no_dir(void)
{
     gchar *dir = g_build_filename(g_getenv("HOME"),"gone",NULL);
     GList *dirs = g_list_append(NULL,dir);
     guint size = 2 * INI_SETTING_REALMAX_DEFAULT;
     gchar *data = g_malloc0(size);
     TempFile tmp;
     guint i;

     g_assert_no_errno(g_mkdir(dir,0700));
     set_temp_directories(dirs);
     g_assert_cmpstr(get_temp_directory(0),==,dir);
     g_assert_no_errno(g_rmdir(dir));
     for (i=0; i<2; i++) {
	  tmp = tempfile_init(&s16_mono,i==1);
	  g_assert_true(tempfile_write(tmp,data,size));
	  g_assert_cmpint(stub_message_count,>,0);
	  stub_message_count = 0;
	  tempfile_abort(tmp);
     }
     set_temp_directories(NULL);
     g_list_free(dirs);
     g_free(data);
     g_free(dir);
     assert_clean();
}

static Datasource *first_datasource(Chunk *c)
{
     return ((DataPart *)c->parts->data)->ds;
}

/* Other programs can change a small file without changing the opened audio */
static void test_wav_small_in_memory(void)
{
     gchar *filename = g_build_filename(g_getenv("HOME"),"small.wav",NULL);
     gchar *temp = g_build_filename(g_getenv("HOME"),"mhwaveedit-temp-1-0001-1",
				    NULL);
     gchar *contents;
     gsize size;
     guint i;
     Chunk *c = split_chunk();
     Datasource *ds;

     g_assert_false(chunk_save(c,filename,-1,TRUE,DITHER_NONE,NULL));
     g_object_unref(c);
     g_assert_true(g_file_get_contents(filename,&contents,&size,NULL));
     /* The second time, the last sample is cut in half */
     for (i=0; i<2; i++) {
	  g_assert_true(g_file_set_contents(filename,contents,size-i,NULL));
	  c = chunk_load(filename,DITHER_NONE,NULL);
	  g_assert_nonnull(c);
	  ds = first_datasource(c);
	  g_assert_cmpint(ds->type,==,DATASOURCE_REAL);
	  g_assert_cmpint(ds->bytes,==,ds->length*2);
	  g_assert_no_errno(truncate(filename,0));
	  if (i == 0) assert_s16(c,0,1,2,3,4,5,6,7,8,9);
	  else assert_s16(c,0,1,2,3,4,5,6,7,8);
     }

     /* The file gets shorter before it's read into memory */
     g_assert_true(g_file_set_contents(filename,contents,size,NULL));
     inifile_set_guint32(INI_SETTING_REALMAX,1);
     c = g_object_ref_sink(chunk_load(filename,DITHER_NONE,NULL));
     inifile_set_guint32(INI_SETTING_REALMAX,INI_SETTING_REALMAX_DEFAULT);
     ds = first_datasource(c);
     g_assert_no_errno(truncate(filename,size-2));
     g_assert_true(datasource_realize(ds,DITHER_NONE));
     g_assert_cmpint(stub_message_count,==,1);
     stub_message_count = 0;
     g_assert_cmpint(ds->type,==,DATASOURCE_VIRTUAL);
     g_assert_true(g_file_set_contents(filename,contents,size,NULL));
     assert_s16(c,0,1,2,3,4,5,6,7,8,9);
     g_object_unref(c);

     /* Temporary files are kept, for recovering them after a crash */
     g_assert_no_errno(g_rename(filename,temp));
     c = g_object_ref_sink(chunk_load(temp,DITHER_NONE,NULL));
     g_assert_false(datasource_backup_unlink(temp));
     ds = first_datasource(c);
     g_assert_cmpint(ds->type,==,DATASOURCE_TEMPFILE);
     g_assert_true(g_file_test(ds->data.virtual.filename,G_FILE_TEST_EXISTS));
     assert_s16(c,0,1,2,3,4,5,6,7,8,9);
     g_object_unref(c);

     g_free(contents);
     g_free(temp);
     g_free(filename);
     assert_clean();
}

/* ---- Time strings ---- */

static void test_get_time(void)
{
     const guint32 rate = 44100;
     gchar buf[64];

     g_assert_cmpstr(get_time(rate,0,0,buf,TIMEMODE_REAL),==,"00:00.0");
     g_assert_cmpstr(get_time(rate,rate*61+rate/2,0,buf,TIMEMODE_REAL),==,
		     "01:01.5");
     g_assert_cmpstr(get_time(rate,rate*61+rate/4,0,buf,TIMEMODE_REALLONG),==,
		     "01:01.250");
     /* The hours are shown when the longest time needs them */
     g_assert_cmpstr(get_time(rate,rate,rate*3600,buf,TIMEMODE_REAL),==,
		     "0'00:01.0");
     g_assert_cmpstr(get_time_l(rate,rate*3723,0,buf),==,"1'02:03.000");
     g_assert_cmpstr(get_time_s(rate,rate*3723,0,buf),==,"1'02:03");
     g_assert_cmpstr(get_time(rate,123,0,buf,TIMEMODE_SAMPLES),==,"00123");
     g_assert_cmpstr(get_time(rate,rate*61+rate/2,0,buf,TIMEMODE_24FPS),==,
		     "00:01:01[12]");
     g_assert_cmpstr(get_time(rate,rate+rate/5+1,0,buf,TIMEMODE_25FPS),==,
		     "00:00:01[05]");
     g_assert_cmpstr(get_time(rate,rate*2+rate/2,0,buf,TIMEMODE_30FPS),==,
		     "00:00:02[15]");
     /* NTSC skips the frame numbers 0 and 1 in most minutes. Frame 1800
      * starts at 60.06 s and frame 17982 at 599.9994 s. */
     g_assert_cmpstr(get_time(rate,60.05*rate,0,buf,TIMEMODE_NTSC),==,
		     "00:00:59[29]");
     g_assert_cmpstr(get_time(rate,60.07*rate,0,buf,TIMEMODE_NTSC),==,
		     "00:01:00[02]");
     g_assert_cmpstr(get_time(rate,600.01*rate,0,buf,TIMEMODE_NTSC),==,
		     "00:10:00[00]");
}

static const guint32 time_rates[] = { 8000, 11025, 22050, 44100, 48000, 88200,
				      96000, 192000 };

/* Check that str is shown from the first sample at or after num/den seconds,
 * and not one sample earlier. */
static void check_time_start(guint32 rate, off_t num, off_t den, gint mode,
			     const gchar *str)
{
     off_t sample = (num*rate + den-1) / den;
     gchar buf[64];

     g_assert_cmpstr(get_time(rate,sample,0,buf,mode),==,str);
     if (sample > 0)
	  g_assert_cmpstr(get_time(rate,sample-1,sample,buf,mode),!=,str);
     if (mode != TIMEMODE_REAL && 
	 get_time_tail(rate,sample,sample,buf,mode) != NULL)
	  g_assert_cmpstr(buf,==,strpbrk(str,".["));
}

static void test_get_time_exact(void)
{
     static const struct { gint mode, fps; } codes[] = {
	  { TIMEMODE_24FPS, 24 }, { TIMEMODE_25FPS, 25 }, 
	  { TIMEMODE_30FPS, 30 } 
     };
     gchar buf[64];
     guint i,j;
     off_t n;
     int h,m,s,f;

     g_assert_cmpstr(get_time_l(44100,30870,0,buf),==,"00:00.700");
     g_assert_cmpstr(get_time(44100,30870,0,buf,TIMEMODE_REAL),==,"00:00.7");
     g_assert_cmpstr(get_time(44100,3661.5*44100,0,buf,TIMEMODE_24FPS),==,
		     "01:01:01[12]");

     /* No division by zero */
     g_assert_nonnull(get_time(0,100,0,buf,TIMEMODE_REAL));
     g_assert_nonnull(get_time(0,100,0,buf,TIMEMODE_24FPS));

     for (i=0; i<ARRAY_LENGTH(time_rates); i++) {
	  /* All of the first 100 seconds, then samples of up to 30 hours */
	  for (n=0; n<30*3600*1000; n += (n < 100000) ? 1 : 9973) {
	       h = n / 3600000;
	       m = n / 60000 % 60;
	       s = n / 1000 % 60;
	       if (h > 0) 
		    g_snprintf(buf,sizeof(buf),"%d'%02d:%02d.%03d",h,m,s,
			       (int)(n%1000));
	       else 
		    g_snprintf(buf,sizeof(buf),"%02d:%02d.%03d",m,s,
			       (int)(n%1000));
	       check_time_start(time_rates[i],n,1000,TIMEMODE_REALLONG,buf);
	       if (n % 100 == 0) {
		    buf[strlen(buf)-2] = 0;
		    check_time_start(time_rates[i],n,1000,TIMEMODE_REAL,buf);
	       }
	       if (n % 1000 == 0) {
		    *strchr(buf,'.') = 0;
		    check_time_start(time_rates[i],n,1000,-1,buf);
	       }
	  }
	  for (j=0; j<ARRAY_LENGTH(codes); j++)
	       for (n=0; n<30*3600*codes[j].fps; n += (n < 3000) ? 1 : 97) {
		    s = n / codes[j].fps;
		    g_snprintf(buf,sizeof(buf),"%02d:%02d:%02d[%02d]",s/3600,
			       s/60%60,s%60,(int)(n%codes[j].fps));
		    check_time_start(time_rates[i],n,codes[j].fps,
				     codes[j].mode,buf);
	       }
	  /* Count the NTSC frames the way a clock would do it */
	  h = m = s = f = 0;
	  for (n=0; h<3; n++) {
	       g_snprintf(buf,sizeof(buf),"%02d:%02d:%02d[%02d]",h,m,s,f);
	       check_time_start(time_rates[i],n*1001,30000,TIMEMODE_NTSC,buf);
	       if (++f == 30) { f = 0; s++; }
	       if (s == 60) { s = 0; m++; if (m % 10 != 0) f = 2; }
	       if (m == 60) { m = 0; h++; }
	  }
     }
}

/* A step of ten hours used to overflow 32 bits at 192 kHz */
static void test_timescale_long(void)
{
     off_t points[12],mid[12],minor[100],end;
     int npoints,nmid,nminor,i;
     guint j;

     for (j=0; j<ARRAY_LENGTH(time_rates); j++) {
	  end = (off_t)time_rates[j] * 3600 * 50;
	  npoints = nmid = ARRAY_LENGTH(points);
	  nminor = ARRAY_LENGTH(minor);
	  find_timescale_points(time_rates[j],0,end,points,&npoints,mid,&nmid,
				minor,&nminor,TIMEMODE_REAL);
	  g_assert_cmpint(npoints,==,6);
	  for (i=0; i<npoints; i++)
	       g_assert_cmpint(points[i],==,(off_t)time_rates[j]*36000*i);

	  /* The marks must also fit in a narrow view of a very long file */
	  for (i=0; i<5; i++) {
	       end *= 10;
	       npoints = nmid = 3;
	       nminor = ARRAY_LENGTH(minor);
	       find_timescale_points(time_rates[j],0,end,points,&npoints,mid,
				     &nmid,minor,&nminor,TIMEMODE_REAL);
	       g_assert_cmpint(npoints,<=,3);
	  }
     }
}

/* Each mark must be at the first sample of a time code second, and its label
 * must be the time code that the status bar shows there. */
static void check_ntsc_marks(guint32 rate, off_t max, const off_t *points,
			     int npoints)
{
     int i,h,m,s,f;
     gchar code[64],label[64],before[64];

     /* The last mark can be after the visible part */
     for (i=0; i<npoints && points[i]<=max; i++) {
	  get_time(rate,points[i],max,code,TIMEMODE_NTSC);
	  g_assert_cmpint(sscanf(code,"%d:%d:%d[%d]",&h,&m,&s,&f),==,4);
	  g_assert_cmpint(f,==,(s==0 && m%10!=0) ? 2 : 0);
	  /* The label has the hours only in a long file */
	  get_time_head(rate,points[i],max,label,TIMEMODE_NTSC);
	  if (strchr(label,'\'') != NULL)
	       g_snprintf(code,sizeof(code),"%d'%02d:%02d",h,m,s);
	  else {
	       g_assert_cmpint(h,==,0);
	       g_snprintf(code,sizeof(code),"%02d:%02d",m,s);
	  }
	  g_assert_cmpstr(label,==,code);
	  if (points[i] > 0) {
	       get_time_head(rate,points[i]-1,max,before,TIMEMODE_NTSC);
	       g_assert_cmpstr(before,!=,label);
	  }
     }
}

static void test_timescale_ntsc(void)
{
     static const int spans[] = { 1, 5, 9, 30, 100, 700, 5000, 40000 };
     off_t points[12],mid[12],minor[100],start,span;
     int npoints,nmid,nminor,t;
     guint i,j,text;
     gchar buf[64];

     /* The example from issue #116 */
     g_assert_cmpstr(get_time_head(44100,2646000,0,buf,TIMEMODE_NTSC),==,
		     "00:59");
     g_assert_cmpstr(get_time_head(44100,2648646,0,buf,TIMEMODE_NTSC),==,
		     "01:00");

     for (i=0; i<ARRAY_LENGTH(time_rates); i++)
	  for (j=0; j<ARRAY_LENGTH(spans); j++)
	       for (t=0; t<4000; t+=7) {
		    start = (off_t)time_rates[i] * t;
		    span = (off_t)time_rates[i] * spans[j];
		    npoints = nmid = ARRAY_LENGTH(points);
		    nminor = ARRAY_LENGTH(minor);
		    text = find_timescale_points(time_rates[i],start,
						 start+span,points,&npoints,
						 mid,&nmid,minor,&nminor,
						 TIMEMODE_NTSC);
		    g_assert_cmpint(points[0],<=,start);
		    check_ntsc_marks(time_rates[i],start+span,points,npoints);
		    /* Otherwise the small marks are frames */
		    if (text == 0) 
			 check_ntsc_marks(time_rates[i],start+span,minor,
					  nminor);
	       }
}

static void test_parse_time(void)
{
     g_assert_cmpfloat(parse_time("0"),==,0.0);
     g_assert_cmpfloat(parse_time("12"),==,12.0);
     g_assert_cmpfloat(parse_time("01:30"),==,90.0);
     g_assert_cmpfloat(parse_time("2'01:30"),==,7290.0);
     g_assert_cmpfloat_with_epsilon(parse_time("1:02.5"),62.5,1e-4);
     g_assert_cmpfloat_with_epsilon(parse_time(".05"),0.05,1e-6);
     g_assert_cmpfloat_with_epsilon(parse_time("00:01.250"),1.25,1e-6);
     g_assert_cmpfloat(parse_time("x"),<,0.0);
     g_assert_cmpfloat(parse_time("1:x"),<,0.0);
     g_assert_cmpfloat(parse_time("1.5x"),<,0.0);
     g_assert_cmpfloat(parse_time("-1"),<,0.0);
     g_assert_cmpfloat(parse_time("1,5"),==,parse_time("1.5"));
     g_assert_cmpfloat(parse_time(",05"),==,parse_time(".05"));
     g_assert_cmpfloat(parse_time("2'01:30,25"),==,parse_time("2'01:30.25"));
     g_assert_cmpfloat(parse_time("1,000"),==,1.0);
     g_assert_cmpfloat(parse_time("1,5,2"),<,0.0);
     g_assert_cmpfloat(parse_time("1.5,2"),<,0.0);
     g_assert_cmpfloat(parse_time("1,000.5"),<,0.0);
     g_assert_cmpfloat(parse_time("1,5:00"),<,0.0);
}

static void test_parse_float(void)
{
     static const struct { gchar *text; gdouble value; } good[] = {
	  { "50.5",50.5 }, { "50,5",50.5 }, { "-0,25",-0.25 }, { ",5",0.5 },
	  { "5,",5.0 }, { "1,000",1.0 }, { "1,5e-3",0.0015 }, { "12",12.0 },
	  { "",0.0 }, { "-inf",-HUGE_VAL }
     };
     static const gchar *bad[] = {
	  "1,5,2","1,000.5","1.000,5","1.5.2","1,,5",",",".","x","1,5x","1, 5",
	  "nan"
     };
     gdouble f;
     guint i;
     for (i=0; i<G_N_ELEMENTS(good); i++) {
	  g_assert_false(parse_float(good[i].text,&f));
	  g_assert_cmpfloat(f,==,good[i].value);
     }
     for (i=0; i<G_N_ELEMENTS(bad); i++) 
	  g_assert_true(parse_float(bad[i],&f));
}

/* The record dialog shows the limit that was entered, also after a restart */
static void test_parse_time_roundtrip(void)
{
     gchar buf[64],buf2[64];
     gdouble t;
     off_t n;

     for (n=0; n<100*3600*1000; n += (n < 100000) ? 1 : 9973) {
	  get_time_l(1000,n,0,buf);
	  t = parse_time(buf);
	  g_assert_cmpstr(get_time_l(1000,(off_t)(t*1000.0+0.5),0,buf2),==,buf);
	  inifile_set_gfloat("testFloat",t);
	  t = inifile_get_gfloat("testFloat",0.0);
	  g_assert_cmpstr(get_time_l(1000,(off_t)(t*1000.0+0.5),0,buf2),==,buf);
     }
     inifile_set("testFloat",NULL);
}

/* ---- Settings ---- */

static void reload_inifile(void)
{
     inifile_quit();
     inifile_init();
}

static void test_inifile(void)
{
     Dataformat f;

     g_assert_null(inifile_get("testString",NULL));
     g_assert_true(inifile_set("testString","two words = 2"));
     g_assert_false(inifile_set("testString","two words = 2"));
     inifile_set("testRemoved","x");
     inifile_set("testRemoved",NULL);
     inifile_set_guint32("testUnsigned",G_MAXUINT32);
     inifile_set_gint32("testSigned",G_MININT32);
     inifile_set_gboolean("testTrue",TRUE);
     inifile_set_gboolean("testFalse",FALSE);
     inifile_set_gfloat("testFloat",-0.5);
     dataformat_save_to_inifile("testFormat",&s16_stereo,TRUE);
     reload_inifile();

     g_assert_cmpstr(inifile_get("testString",NULL),==,"two words = 2");
     g_assert_cmpstr(inifile_get("testRemoved","default"),==,"default");
     g_assert_cmpuint(inifile_get_guint32("testUnsigned",1),==,G_MAXUINT32);
     g_assert_cmpint(inifile_get_gint32("testSigned",1),==,G_MININT32);
     g_assert_true(inifile_get_gboolean("testTrue",FALSE));
     g_assert_false(inifile_get_gboolean("testFalse",TRUE));
     g_assert_cmpfloat(inifile_get_gfloat("testFloat",1.0),==,-0.5);
     g_assert_true(dataformat_get_from_inifile("testFormat",TRUE,&f));
     g_assert_true(dataformat_equal(&f,&s16_stereo));

     /* A value of the wrong type gives the default */
     g_assert_cmpuint(inifile_get_guint32("testString",5),==,5);
}

/* The format given by the caller must stay as it is */
static void test_inifile_bad_format(void)
{
     static const struct { gchar *name,*value,*good; } tests[] = {
	  { "testBadFormat_SampleSize", "x", "1" },
	  { "testBadFormat_Channels", "0", "1" },
	  { "testBadFormat_Channels", "9", "8" },
	  { "testBadFormat_Channels", "-1", "2" },
	  { "testBadFormat_SampleRate", "0", "1" }
     };
     Dataformat f;
     guint i;

     for (i=0; i<G_N_ELEMENTS(tests); i++) {
	  dataformat_save_to_inifile("testBadFormat",&s16_mono,TRUE);
	  inifile_set(tests[i].name,tests[i].value);
	  f = s16_stereo;
	  g_assert_false(dataformat_get_from_inifile("testBadFormat",TRUE,&f));
	  g_assert_true(dataformat_equal(&f,&s16_stereo));
	  g_assert_cmpint(f.samplebytes,==,s16_stereo.samplebytes);
	  inifile_set(tests[i].name,tests[i].good);
	  g_assert_true(dataformat_get_from_inifile("testBadFormat",TRUE,&f));
     }
}

/* If no directory in the settings can be used, use the default */
static void test_inifile_bad_tempdir(void)
{
     gchar *dir = g_build_filename(get_home_directory(),".mhwaveedit",NULL);
     gchar *bad = g_build_filename(dir,"missing",NULL);
     GList *l;

     set_temp_directories(NULL);
     inifile_set("tempDir1",bad);
     inifile_set("tempDir2","");
     g_assert_cmpstr(get_temp_directory(0),==,dir);
     g_assert_null(get_temp_directory(1));

     set_temp_directories(NULL);
     inifile_set("tempDir1",bad);
     inifile_set("tempDir2",(gchar *)g_getenv("HOME"));
     g_assert_cmpstr(get_temp_directory(0),==,g_getenv("HOME"));
     g_assert_null(get_temp_directory(1));
     g_assert_cmpstr(get_configured_temp_directory(0),==,bad);
     g_assert_cmpstr(get_configured_temp_directory(1),==,g_getenv("HOME"));
     g_assert_null(get_configured_temp_directory(2));

     /* A directory that can't be used is saved but not used */
     l = g_list_append(NULL,bad);
     l = g_list_append(l,dir);
     set_temp_directories(l);
     g_list_free(l);
     g_assert_cmpstr(inifile_get("tempDir1",NULL),==,bad);
     g_assert_cmpstr(inifile_get("tempDir2",NULL),==,dir);
     g_assert_cmpstr(get_temp_directory(0),==,dir);
     g_assert_null(get_temp_directory(1));

     set_temp_directories(NULL);
     g_assert_null(inifile_get("tempDir1",NULL));
     g_assert_cmpstr(get_configured_temp_directory(0),==,dir);
     g_assert_null(get_configured_temp_directory(1));
     g_free(bad);
     g_free(dir);
}

static void test_inifile_formats(void)
{
     Dataformat formats[] = {
	  { DATAFORMAT_PCM, 8000, 1, 0, 1, 1 },
	  { DATAFORMAT_PCM, 44100, 2, 0, 2, 4 },
	  { DATAFORMAT_PCM, 48000, 3, 0, 2, 6 },
	  { DATAFORMAT_PCM, 48000, 4, 1, 2, 8 },
	  { DATAFORMAT_PCM, 48000, 4, 2, 2, 8 },
	  { DATAFORMAT_PCM, 96000, 4, 0, 8, 32 },
	  { DATAFORMAT_FLOAT, 44100, sizeof(float), 0, 1, sizeof(float) },
	  { DATAFORMAT_FLOAT, 44100, sizeof(double), 0, 1, sizeof(double) }
     };
     Dataformat f,g;
     gchar *name;
     guint i;
     gint pass;

     /* The first pass saves and the second one checks. The two lowest bits
      * of i give the signedness and the endianness. */
     for (pass=0; pass<2; pass++) {
	  for (i=0; i<4*G_N_ELEMENTS(formats); i++) {
	       f = formats[i/4];
	       f.sign = (i & 1) != 0;
	       f.bigendian = (i & 2) != 0;
	       name = g_strdup_printf("testFormat%d",i);
	       if (pass == 0)
		    dataformat_save_to_inifile(name,&f,TRUE);
	       else {
		    g_assert_true(dataformat_get_from_inifile(name,TRUE,&g));
		    g_assert_true(dataformat_equal(&g,&f));
		    g_assert_cmpint(g.packing,==,f.packing);
		    g_assert_cmpint(g.samplebytes,==,f.samplebytes);
	       }
	       g_free(name);
	  }
	  reload_inifile();
     }
}

static void test_inifile_special_values(void)
{
     gchar *values[] = {
	  "", " ", "\t", " leading", "trailing ", "\ttabs\t", "#",
	  "song #1.wav", "/music/#a # b#", "a\nb = c", "\n", "a = b", "\"",
	  "\"\"", "\"/opt/my mixer\"", "\\", "back\\slash\\", "\\\"", "\\\"\"",
	  "\\\"x #\\043\"", "\\n#\\\\ ", "carriage\r",
	  "/m\303\274sic/\343\203\225 #1.wav", "/latin1/\374 #1.wav",
	  "/latin1/\374.wav"
     };
     gchar *name;
     guint i;

     for (i=0; i<G_N_ELEMENTS(values); i++) {
	  name = g_strdup_printf("testSpecial%d",i);
	  inifile_set(name,values[i]);
	  g_free(name);
     }
     /* The second time also saves what was loaded the first time */
     reload_inifile();
     inifile_set("testOther","x");
     reload_inifile();
     for (i=0; i<G_N_ELEMENTS(values); i++) {
	  name = g_strdup_printf("testSpecial%d",i);
	  g_assert_cmpstr(inifile_get(name,NULL),==,values[i]);
	  inifile_set(name,NULL);
	  g_free(name);
     }
     g_assert_cmpstr(inifile_get("testOther",NULL),==,"x");
     inifile_set("testOther",NULL);
}

static gchar *config_filename(void)
{
     return g_build_filename(get_home_directory(),".mhwaveedit","config",NULL);
}

/* Files from older versions, which did no escaping, or edited by hand */
static void test_inifile_old_file(void)
{
     gchar *filename = config_filename();

     inifile_quit();
     g_assert_true(g_file_set_contents(filename,
	  "# mhWaveEdit configuration file.\n"
	  "\n"
	  "testFirst = 1\n"
	  "mixerUtility = \n"
	  "testQuoted = \"/opt/my mixer\"\n"
	  "testBackslash = \\043 a\\\\b\\\n"
	  "testComment = 5   # five\n"
	  "  testSpaces\t =two words\t \n"
	  "no equals sign\n"
	  "word\n"
	  "= no name\n"
	  "=no name\n"
	  "testNoSpace=100\n"
	  "testSpaceAfter= two words\n"
	  "testTabAfter=\ttab\n"
	  "testEquals=a = b=c\n"
	  "testNoSpaceEmpty=\n"
	  "testNoSpaceEscaped=\\\"a \\0431\"\n"
	  "testNoSpaceComment=5#five\n"
	  "testUnfinished = \\\"x\n"
	  "testNoNumber =\n"
	  "testLast = last",-1,NULL));
     inifile_init();
     g_assert_cmpstr(inifile_get("testFirst",NULL),==,"1");
     g_assert_cmpstr(inifile_get("mixerUtility",NULL),==,"");
     g_assert_cmpstr(inifile_get("testQuoted",NULL),==,"\"/opt/my mixer\"");
     g_assert_cmpstr(inifile_get("testBackslash",NULL),==,"\\043 a\\\\b\\");
     g_assert_cmpuint(inifile_get_guint32("testComment",0),==,5);
     g_assert_cmpstr(inifile_get("testSpaces",NULL),==,"two words");
     g_assert_cmpstr(inifile_get("testUnfinished",NULL),==,"\\\"x");
     g_assert_null(inifile_get("",NULL));
     g_assert_cmpuint(inifile_get_guint32("testNoSpace",0),==,100);
     g_assert_cmpstr(inifile_get("testSpaceAfter",NULL),==,"two words");
     g_assert_cmpstr(inifile_get("testTabAfter",NULL),==,"tab");
     g_assert_cmpstr(inifile_get("testEquals",NULL),==,"a = b=c");
     g_assert_cmpstr(inifile_get("testNoSpaceEmpty",NULL),==,"");
     g_assert_cmpstr(inifile_get("testNoSpaceEscaped",NULL),==,"a #1");
     g_assert_cmpuint(inifile_get_guint32("testNoSpaceComment",0),==,5);
     g_assert_cmpstr(inifile_get("testLast",NULL),==,"last");

     /* An empty value is not a number */
     g_assert_cmpuint(inifile_get_guint32("testNoNumber",7),==,7);
     inifile_set("testNoNumber","");
     g_assert_cmpint(inifile_get_gint32("testNoNumber",-7),==,-7);
     inifile_set("testNoNumber","");
     g_assert_cmpfloat(inifile_get_gfloat("testNoNumber",0.5),==,0.5);
     g_free(filename);
}

/* Plain values must stay readable for older versions */
static void test_inifile_plain_file(void)
{
     gchar *filename = config_filename(),*contents;

     inifile_set("testPlain","\"/opt/m\303\274 mixer\" -a \\b = 2");
     inifile_set("testHash","a #1");
     inifile_save();
     g_assert_true(g_file_get_contents(filename,&contents,NULL,NULL));
     g_assert_nonnull(strstr(contents,"\ntestPlain = "
			     "\"/opt/m\303\274 mixer\" -a \\b = 2\n"));
     g_assert_nonnull(strstr(contents,"\ntestHash = \\\"a \\0431\"\n"));
     g_free(contents);
     g_free(filename);
}

static void assert_config(const gchar *filename, const gchar *line)
{
     gchar *contents;
     g_assert_true(g_file_get_contents(filename,&contents,NULL,NULL));
     g_assert_nonnull(strstr(contents,line));
     g_free(contents);
}

/* Only the user may read the settings, and a link to them must be kept */
static void test_inifile_private(void)
{
     gchar *filename = config_filename();
     gchar *real = g_build_filename(g_getenv("HOME"),"real",NULL);
     gchar *link = g_build_filename(g_getenv("HOME"),"link",NULL);
     mode_t old = umask(0);

     g_unlink(filename);
     inifile_set("testPrivate","1");
     inifile_save();
     g_assert_cmpuint(file_mode(filename),==,0600);

     /* From an older version */
     g_assert_no_errno(g_chmod(filename,0666));
     inifile_set("testPrivate","2");
     inifile_save();
     g_assert_cmpuint(file_mode(filename),==,0600);
     assert_config(filename,"\ntestPrivate = 2\n");

     /* config -> ../link -> real, first without the real file */
     g_unlink(filename);
     g_assert_no_errno(symlink("../link",filename));
     g_assert_no_errno(symlink(real,link));
     inifile_save();
     g_assert_cmpuint(file_mode(real),==,0600);
     g_assert_no_errno(g_chmod(real,0644));
     inifile_set("testPrivate","3");
     inifile_save();
     g_assert_cmpuint(file_mode(real),==,0600);
     g_assert_false(g_file_test(real,G_FILE_TEST_IS_SYMLINK));
     g_assert_true(g_file_test(link,G_FILE_TEST_IS_SYMLINK));
     g_assert_true(g_file_test(filename,G_FILE_TEST_IS_SYMLINK));
     assert_config(real,"\ntestPrivate = 3\n");
     g_unlink(filename);
     g_unlink(link);
     g_unlink(real);

     /* A device must not be replaced */
     g_assert_no_errno(symlink("/dev/null",filename));
     if (geteuid() != 0) {
	  inifile_save();
	  g_assert_true(g_file_test(filename,G_FILE_TEST_IS_SYMLINK));
     }
     g_unlink(filename);

     umask(old);
     inifile_set("testPrivate",NULL);
     g_free(link);
     g_free(real);
     g_free(filename);
     assert_clean();
}

/* When root saves the file of a user, it must still belong to the user */
static void test_inifile_owner(void)
{
     const gchar *home = g_getenv("HOME");
     gchar *filename = config_filename();
     gchar *dir = g_path_get_dirname(filename);
     struct stat st;

     inifile_set("testOwner","1");
     inifile_save();
     if (geteuid() != 0 || chown(filename,1,1) != 0)
	  g_test_skip("Must be root");
     else {
	  g_assert_no_errno(chown(home,1,1));
	  g_assert_no_errno(chown(dir,1,1));
	  inifile_set("testOwner","2");
	  inifile_save();
	  g_assert_cmpuint(geteuid(),==,0);
	  g_assert_no_errno(stat(filename,&st));
	  g_assert_cmpuint(st.st_uid,==,1);
	  g_assert_cmpuint(st.st_gid,==,1);
	  g_assert_cmpuint(st.st_mode&07777,==,0600);
	  assert_config(filename,"\ntestOwner = 2\n");

	  /* The save must not use the rights of root in the user's folder */
	  g_assert_no_errno(chown(dir,0,0));
	  inifile_set("testOwner","3");
	  inifile_save();
	  g_assert_cmpint(stub_message_count,==,1);
	  stub_message_count = 0;
	  g_assert_cmpuint(geteuid(),==,0);
	  assert_config(filename,"\ntestOwner = 2\n");

	  g_assert_no_errno(chown(home,0,0));
	  g_unlink(filename);
     }
     inifile_set("testOwner",NULL);
     g_free(dir);
     g_free(filename);
     assert_clean();
}

/* A failed save must keep the old file, and leave no other file */
static void test_inifile_failed(void)
{
     gchar *filename = config_filename();
     struct rlimit limit,small;
     guint pass;

     g_unlink(filename);
     inifile_set("testFailed","1");
     g_assert_no_errno(getrlimit(RLIMIT_FSIZE,&limit));
     small = limit;
     small.rlim_cur = 10;
     signal(SIGXFSZ,SIG_IGN);
     for (pass=0; pass<2; pass++) {
	  g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&small));
	  inifile_save();
	  g_assert_no_errno(setrlimit(RLIMIT_FSIZE,&limit));
	  g_assert_cmpint(stub_message_count,==,1);
	  stub_message_count = 0;
	  if (pass == 0) {
	       g_assert_false(g_file_test(filename,G_FILE_TEST_EXISTS));
	       inifile_save();
	       inifile_set("testFailed","2");
	  } else
	       assert_config(filename,"\ntestFailed = 1\n");
     }
     signal(SIGXFSZ,SIG_DFL);

     /* The user doesn't want this file to change */
     if (geteuid() != 0) {
	  g_assert_no_errno(g_chmod(filename,0444));
	  inifile_save();
	  g_assert_cmpint(stub_message_count,==,1);
	  stub_message_count = 0;
	  g_assert_cmpuint(file_mode(filename),==,0444);
	  assert_config(filename,"\ntestFailed = 1\n");
	  g_assert_no_errno(g_chmod(filename,0600));
     }

     /* It is saved again when possible */
     inifile_quit();
     assert_config(filename,"\ntestFailed = 2\n");
     inifile_init();
     inifile_set("testFailed",NULL);
     g_free(filename);
     assert_clean();
}

/* Settings that couldn't be read must not be lost by the next save */
static void test_inifile_read_error(void)
{
     gchar *filename = config_filename();

     /* read() fails for a directory, and works again after the replacement */
     inifile_quit();
     g_unlink(filename);
     g_assert_no_errno(g_mkdir(filename,0700));
     inifile_init();
     g_assert_cmpint(stub_message_count,==,1);
     g_assert_no_errno(g_rmdir(filename));
     g_assert_true(g_file_set_contents(filename,"testOld = 1\n",-1,NULL));
     inifile_set("testNew","1");
     inifile_save();
     g_assert_cmpint(stub_message_count,==,2);
     assert_config(filename,"testOld = 1\n");
     inifile_quit();
     g_assert_cmpint(stub_message_count,==,3);
     assert_config(filename,"testOld = 1\n");
     stub_message_count = 0;

     /* The file can be written but not opened for reading */
     if (geteuid() != 0) {
	  g_assert_no_errno(g_chmod(filename,0200));
	  inifile_init();
	  inifile_set("testNew","1");
	  inifile_quit();
	  g_assert_cmpint(stub_message_count,==,2);
	  stub_message_count = 0;
	  g_assert_no_errno(g_chmod(filename,0600));
	  assert_config(filename,"testOld = 1\n");
     }

     /* It is saved again once it could be read */
     inifile_init();
     g_assert_cmpstr(inifile_get("testOld",NULL),==,"1");
     inifile_set("testOld",NULL);
     inifile_set("testNew","2");
     inifile_save();
     assert_config(filename,"\ntestNew = 2\n");
     inifile_set("testNew",NULL);
     g_free(filename);
     assert_clean();
}

/* ---- Realtime rate conversion ---- */

/* Convert a ramp while the speed is changed to the given one and back to 1.0,
 * again and again. At 1.0, all samples must be heard, and only once. */
static void check_speed_one(const gchar *driver_id, gdouble speed, gint first,
			    gint interval)
{
     static gfloat in[50000],out[1024];
     const gint len = G_N_ELEMENTS(in);
     Dataformat format = dataformat_single;
     rateconv *conv;
     gint i,j,n,written=0,since=0,change_pos=0;
     gdouble step,prev=0.0;
     gboolean other=FALSE,near_end=FALSE;

     g_test_message("%s, speed %f, first %d, interval %d",driver_id,speed,
		    first,interval);
     for (i=0; i<len; i++) in[i] = i;
     format.samplerate = 16000;
     format.channels = 1;
     format.samplebytes = sizeof(in[0]);
     conv = rateconv_new(TRUE,driver_id,&format,16000,DITHER_NONE,TRUE);
     g_assert_nonnull(conv);

     for (i=0; ; i++) {
	  if (i >= first && (i-first) % interval == 0) {
	       other = !other;
	       rateconv_set_outrate(conv,other ? 16000/speed : 16000);
	       since = 0;
	       change_pos = written;
	  } else if (!other && i % 4 == 3)
	       /* This is not a change */
	       rateconv_set_outrate(conv,16000);
	  while (written < len) {
	       n = rateconv_write(conv,in+written,
				  MIN(len-written,2048)*sizeof(in[0]));
	       if (n == 0) break;
	       written += n/sizeof(in[0]);
	  }
	  if (written == len) rateconv_write(conv,NULL,0);
	  n = rateconv_read(conv,out,sizeof(out))/sizeof(out[0]);
	  if (n == 0) break;
	  for (j=0; j<n; j++,since++) {
	       step = out[j]-prev;
	       prev = out[j];
	       /* The best methods calculate a sample from many others, so the start
		* and the end of the ramp are not exact */
	       if (prev > len-600) near_end = TRUE;
	       if ((other && since > 0) || near_end || prev < 600) continue;
	       /* The first step after a change can have either speed. The last
		* change to 1.0 can have left less than a sample to skip. */
	       if (since == 0)
		    g_assert_cmpfloat(step,<,ceil(speed)+(other ? 1.0 : 0.2));
	       else
		    g_assert_cmpfloat(step,<,1.1);
	       /* The methods that repeat samples can do it once more here */
	       g_assert_cmpfloat(step,>,(since == 0) ? -0.1 : 0.01);
	  }
     }
     g_assert_true(near_end);
     if (!other && change_pos < len) g_assert_cmpfloat(prev,==,len-1);
     rateconv_destroy(conv);
}

static void test_rateconv_speed_one(void)
{
     static const gdouble speeds[] = { 1.0/3.0, 0.8, 1.3, 2.0, 3.0 };
     /* The number of reads before the first change, and between changes. The
      * converters can hold more than 16 of them. */
     static const gint first[] = { 0, 1, 10, 40 }, interval[] = { 1, 5, 30 };
     guint i,j,k;
     gint d;

     for (d=0; d<rateconv_driver_count(TRUE); d++)
	  for (i=0; i<G_N_ELEMENTS(speeds); i++)
	       for (j=0; j<G_N_ELEMENTS(first); j++)
		    for (k=0; k<G_N_ELEMENTS(interval); k++)
			 check_speed_one(rateconv_driver_id(TRUE,d),speeds[i],
					 first[j],interval[k]);
}

/* These two calculate each sample from its neighbours, so a constant signal must
 * stay the same. Reading a few samples at a time often leaves only the last one
 * to convert. */
static void test_rateconv_last_sample(void)
{
     static const gchar *methods[] = { "src4", "src5" };
     static const gdouble speeds[] = { 0.7, 1.3 };
     static const gfloat in[100] = { [0 ... 99] = 0.5 };
     gfloat out[3];
     Dataformat format = dataformat_single;
     rateconv *conv;
     guint m,s,i,len,total,bytes;
     gint n;
     gboolean realtime;

     format.samplerate = 16000;
     format.channels = 1;
     format.samplebytes = sizeof(in[0]);
     for (m=0; m<G_N_ELEMENTS(methods); m++) {
	  if (rateconv_driver_index(TRUE,methods[m]) == -1) continue;
	  for (s=0; s<G_N_ELEMENTS(speeds); s++)
	       for (len=1; len<=G_N_ELEMENTS(in); len++)
		    for (realtime=FALSE; realtime<=TRUE; realtime++) {
			 conv = rateconv_new(realtime,methods[m],&format,
					     16000/speeds[s],DITHER_NONE,realtime);
			 bytes = len*sizeof(in[0]);
			 g_assert_cmpint(rateconv_write(conv,(void *)in,bytes),==,
					 bytes);
			 rateconv_write(conv,NULL,0);
			 total = 0;
			 while ((n=rateconv_read(conv,out,sizeof(out))) > 0)
			      for (i=0; i<n/sizeof(out[0]); i++,total++)
				   g_assert_cmpfloat(out[i],==,0.5);
			 g_assert_cmpfloat(fabs(total-len/speeds[s]),<,2.0);
			 rateconv_destroy(conv);
		    }
     }
}

/* Change the speed after the last sample has been written. libsamplerate could
 * abort, or leave out the end. */
static void test_rateconv_speed_at_end(void)
{
     static const gdouble speeds[] = { 1.0/3.0, 0.5, 0.8, 1.3, 2.0, 3.0 };
     static const gint channels[] = { 1, 2, 4, 6 };
     static gfloat in[400*6],out[64*6];
     const gint len = 400;
     Dataformat format = dataformat_single;
     GRand *r = g_rand_new_with_seed(209);
     rateconv *conv;
     gdouble speed,pos;
     gint d,n,round;
     guint c,i;

     for (i=0; i<G_N_ELEMENTS(in); i++) in[i] = sin(i);
     format.samplerate = 16000;
     for (d=0; d<rateconv_driver_count(TRUE); d++)
	  for (c=0; c<G_N_ELEMENTS(channels); c++) {
	       format.channels = channels[c];
	       format.samplebytes = channels[c]*sizeof(in[0]);
	       for (round=0; round<1000; round++) {
		    g_test_message("%s, %d channels, round %d",
				   rateconv_driver_id(TRUE,d),channels[c],round);
		    speed = speeds[g_rand_int_range(r,0,G_N_ELEMENTS(speeds))];
		    conv = rateconv_new(TRUE,rateconv_driver_id(TRUE,d),&format,
					16000/speed,DITHER_NONE,TRUE);
		    g_assert_cmpint(rateconv_write(conv,in,len*format.samplebytes),
				    ==,len*format.samplebytes);
		    rateconv_write(conv,NULL,0);
		    pos = 0.0;
		    while (1) {
			 n = rateconv_read(conv,out,g_rand_int_range(r,1,65)*
					   format.samplebytes);
			 if (n == 0) break;
			 pos += n/format.samplebytes*speed;
			 speed = speeds[g_rand_int_range(r,0,G_N_ELEMENTS(speeds))];
			 rateconv_set_outrate(conv,16000/speed);
		    }
		    g_assert_cmpfloat(fabs(pos-len),<,8.0);
		    rateconv_destroy(conv);
	       }
	  }
     g_rand_free(r);
}

/* At a constant speed, playback must give the same samples as a conversion. With
 * these lengths, libsamplerate could leave out the last sample. */
static void test_rateconv_constant_speed(void)
{
     static const struct { const gchar *id; gint len; } methods[] = {
	  { "src1", 78548 }, { "src2", 31736 }, { "src3", 13196 } };
     static gfloat in[78548],out[2][100000];
     Dataformat format = dataformat_single;
     rateconv *conv;
     gint i,n,written,total[2];
     guint m;
     gboolean realtime;

     for (i=0; i<G_N_ELEMENTS(in); i++) in[i] = sin(i);
     format.samplerate = 48000;
     format.channels = 1;
     format.samplebytes = sizeof(in[0]);
     for (m=0; m<G_N_ELEMENTS(methods); m++) {
	  if (rateconv_driver_index(TRUE,methods[m].id) == -1) continue;
	  g_test_message("%s",methods[m].id);
	  for (realtime=FALSE; realtime<=TRUE; realtime++) {
	       conv = rateconv_new(realtime,methods[m].id,&format,60000,
				   DITHER_NONE,realtime);
	       written = 0;
	       total[realtime] = 0;
	       while (1) {
		    written += rateconv_write(conv,in+written,
					      (methods[m].len-written)*
					      sizeof(in[0])) / sizeof(in[0]);
		    if (written == methods[m].len) rateconv_write(conv,NULL,0);
		    g_assert_cmpint(total[realtime],<=,
				    G_N_ELEMENTS(out[0])-1024);
		    n = rateconv_read(conv,out[realtime]+total[realtime],
				      1024*sizeof(out[0][0]));
		    if (n == 0) break;
		    total[realtime] += n/sizeof(out[0][0]);
	       }
	       rateconv_destroy(conv);
	  }
	  g_assert_cmpint(total[TRUE],==,total[FALSE]);
	  g_assert_cmpmem(out[TRUE],total[TRUE]*sizeof(out[0][0]),
			  out[FALSE],total[FALSE]*sizeof(out[0][0]));
     }
}

/* With frames this large, few of them fit in 16 kB. All samples must still be
 * heard in order after the speed is changed to 1.0. */
static void test_rateconv_many_channels(void)
{
     static const struct { const gchar *id; gint channels; } methods[] = {
	  { "src1", 16 }, { "src2", 48 }, { "src3", 108 } };
     const gint len = 6000;
     Dataformat format = dataformat_single;
     rateconv *conv;
     gdouble *in,*out,prev;
     gint i,n,written;
     guint m;

     format.samplerate = 16000;
     format.samplesize = sizeof(gdouble);
     for (m=0; m<G_N_ELEMENTS(methods); m++) {
	  if (rateconv_driver_index(TRUE,methods[m].id) == -1) continue;
	  g_test_message("%s",methods[m].id);
	  format.channels = methods[m].channels;
	  format.samplebytes = format.channels*sizeof(in[0]);
	  in = g_malloc(len*format.samplebytes);
	  out = g_malloc(len*format.samplebytes);
	  for (i=0; i<len*format.channels; i++) in[i] = i/format.channels;
	  conv = rateconv_new(TRUE,methods[m].id,&format,16000/1.3,DITHER_NONE,
			      TRUE);
	  written = rateconv_write(conv,in,2000*format.samplebytes) / 
	       format.samplebytes;
	  g_assert_cmpint(written,==,2000);
	  n = rateconv_read(conv,out,1000*format.samplebytes) / 
	       format.samplebytes;
	  g_assert_cmpint(n,==,1000);
	  prev = out[(n-1)*format.channels];
	  rateconv_set_outrate(conv,16000);
	  while (1) {
	       written += rateconv_write(conv,in+written*format.channels,
					 (len-written)*format.samplebytes) /
		    format.samplebytes;
	       if (written == len) rateconv_write(conv,NULL,0);
	       n = rateconv_read(conv,out,100*format.samplebytes) / 
		    format.samplebytes;
	       if (n == 0) break;
	       for (i=0; i<n; i++) {
		    g_assert_cmpfloat(fabs(out[i*format.channels]-prev-1.0),<,0.5);
		    prev = out[i*format.channels];
	       }
	  }
	  g_assert_cmpfloat(prev,==,len-1);
	  rateconv_destroy(conv);
	  g_free(in);
	  g_free(out);
     }
}

/* ---- Player ---- */

static void test_player_position(void)
{
     static const gint16 data[10000];
     const off_t len = G_N_ELEMENTS(data);
     Chunk *c = new_chunk(&s16_mono,data,sizeof(data));
     Chunk *shorter = new_chunk(&s16_mono,data,sizeof(data)-200);
     int loop;

     for (loop=0; loop<2; loop++) {
	  g_test_message("loop: %d",loop);
	  g_assert_false(player_play(c,0,len,loop,NULL));
	  player_nudge(1000.0);
	  g_assert_cmpint(player_get_real_pos(),==,len);
	  player_nudge(-1000.0);
	  g_assert_cmpint(player_get_real_pos(),==,0);
	  /* Playback ends when the driver wants more */
	  stub_output_space = 100;
	  player_nudge(1000.0);
	  g_assert_false(player_playing());

	  /* Play from the end while the last samples are played */
	  stub_output_space = 0;
	  g_assert_false(player_play(c,0,len,loop,NULL));
	  player_set_buffer_pos(len);
	  player_change_range(len,len);
	  stub_output_space = 100;
	  player_set_buffer_pos(len-1);
	  player_stop();

	  /* Remove samples between the listener and the buffer position */
	  stub_output_space = 1000;
	  g_assert_false(player_play(c,0,len,loop,NULL));
	  g_assert_cmpint(player_get_buffer_pos(),>,101);
	  player_switch(shorter,1,-100);
	  g_assert_cmpint(player_get_real_pos(),>=,0);
	  player_stop();
	  stub_output_space = 0;
     }
     g_object_unref(shorter);
     g_object_unref(c);
     assert_clean();
}

/* A speed that the converter can't use must pause playback, like speed 0 */
static void test_player_speed(void)
{
     static const gint16 data[10000];
     static const gfloat speeds[] = { 0.001, 1.0, 0.0, 1.0, 1e-20, 0.5 };
     Chunk *c = new_chunk(&s16_mono,data,sizeof(data));
     off_t pos;
     guint i,j;

     inifile_set_guint32("varispeedConv",0);
     for (i=0; i<2; i++) {
	  varispeed_smooth_flag = i;
	  g_assert_false(player_play(c,0,G_N_ELEMENTS(data),TRUE,NULL));
	  for (j=0; j<G_N_ELEMENTS(speeds); j++) {
	       player_set_speed(speeds[j]);
	       g_assert_cmpfloat(player_get_speed(),==,speeds[j]);
	       stub_output_space = 1000;
	       pos = player_get_buffer_pos();
	       player_set_buffer_pos(pos ? 0 : 1);
	       g_assert_true(player_playing());
	       /* Everything that was asked for is delivered */
	       g_assert_cmpint(stub_output_space,==,0);
	       stub_output_space = 0;
	  }
	  player_stop();
	  player_set_speed(1.0);
     }
     varispeed_smooth_flag = FALSE;
     inifile_set("varispeedConv",NULL);
     g_object_unref(c);
     assert_clean();
}

/* A jump or a new speed must continue from the right position, also when the
 * whole file has been read, and must not play audio from the old position. */
static void test_player_jump(void)
{
     static gint16 data[20000];
     const guint len = G_N_ELEMENTS(data);
     const gint16 *out = (gint16 *)stub_output_data;
     guint read_all,action,i,n,step;
     gint start;
     Chunk *c;

     for (i=0; i<len; i++) data[i] = i;
     c = new_chunk(&s16_mono,data,sizeof(data));
     stub_output_space = G_MAXINT;
     for (read_all=0; read_all<2; read_all++)
	  for (action=0; action<3; action++) {
	       g_test_message("read_all: %u, action: %u",read_all,action);
	       g_assert_false(player_play(c,len/2,len,FALSE,NULL));
	       /* Every call sends up to 2048 samples */
	       if (read_all) for (i=0; i<10; i++) stub_output_ready();
	       g_assert_true(player_playing());
	       step = 1;
	       if (action == 0) {
		    start = 100;
		    player_set_buffer_pos(start);
	       } else if (action == 1) {
		    /* What was sent before this position must not be played */
		    start = player_get_buffer_pos();
		    player_set_buffer_pos(start);
	       } else {
		    step = 2;
		    player_set_speed(2.0);
		    start = out[0];
		    g_assert_cmpint(start,>=,len/2);
	       }
	       for (i=0; i<3; i++) stub_output_ready();
	       n = stub_output_size/sizeof(gint16);
	       if (start == len) g_assert_cmpuint(n,==,0);
	       else g_assert_cmpuint(n,>,0);
	       for (i=0; i<n; i++)
		    g_assert_cmpint(out[i],==,start+i*step);
	       player_stop();
	       player_set_speed(1.0);
	  }
     stub_output_space = 0;
     g_object_unref(c);
     assert_clean();
}

static void on_cursor_changed(Document *d, gboolean rolling, gpointer last)
{
     *(gint *)last = rolling;
}

/* The status bar must be updated also if the cursor didn't move */
static void test_player_stop_signal(void)
{
     Document *d = new_document();
     gint rolling = -1;

     g_signal_connect(d,"cursor-changed",G_CALLBACK(on_cursor_changed),
		      &rolling);
     document_play(d,0,10,FALSE,1.0);
     g_assert_true(playing_document == d);
     document_stop(d,FALSE);
     g_assert_null(playing_document);
     g_assert_cmpint(d->cursorpos,==,0);
     g_assert_cmpint(rolling,==,FALSE);
     free_document(d);
}

/* The buffer position is back at the start of the loop, but the listener isn't.
 * Playback must go on from the listener and stay under the user's control. */
static void test_player_wrapped_range(void)
{
     static gint16 data[12000];
     const guint len = G_N_ELEMENTS(data);
     const gint16 *out = (gint16 *)stub_output_data;
     Dataformat format = s16_mono;
     Document *d = NULL;
     Chunk *c;
     off_t start,end,pos;
     guint i,n,varispeed,owned;
     gint rolling;

     for (i=0; i<len; i++) data[i] = i;
     format.samplerate = 16000;
     for (varispeed=0; varispeed<2; varispeed++)
	  for (owned=0; owned<2; owned++) {
	       g_test_message("varispeed: %u, owned: %u",varispeed,owned);
	       inifile_set_gboolean("varispeed",varispeed);
	       stub_output_space = G_MAXINT;
	       stub_output_size = 0;
	       c = new_chunk(&format,data,sizeof(data));
	       if (owned) {
		    /* The player has the only reference */
		    g_assert_false(player_play(c,0,len,TRUE,NULL));
		    g_object_add_weak_pointer(G_OBJECT(c),(gpointer *)&c);
	       } else {
		    d = g_object_ref_sink(document_new_with_chunk(c,NULL,NULL));
		    g_signal_connect(d,"cursor-changed",
				     G_CALLBACK(on_cursor_changed),&rolling);
		    document_play(d,0,len,TRUE,1.0);
	       }
	       g_object_unref(c);

	       do {
		    pos = player_get_buffer_pos();
		    stub_output_ready();
	       } while (player_get_buffer_pos() >= pos);
	       while (player_get_buffer_pos() == 0) stub_output_ready();
	       pos = player_get_buffer_pos();
	       while (player_get_real_pos() <= pos) g_usleep(1000);

	       if (owned) {
		    start = len-100;
		    end = len;
		    player_change_range(start,end);
		    g_assert_nonnull(c);
	       } else {
		    /* Play is pressed again */
		    start = 0;
		    end = len-1000;
		    rolling = -1;
		    document_play(d,d->cursorpos,end,TRUE,1.0);
		    g_assert_true(playing_document == d);
		    g_assert_cmpint(rolling,==,TRUE);
	       }
	       g_assert_true(player_playing());

	       while (stub_output_size <= sizeof(data)) stub_output_ready();
	       n = stub_output_size/sizeof(gint16);
	       g_assert_cmpint(out[0],>,pos);
	       for (pos=out[0], i=0; i<n; i++) {
		    g_assert_cmpint(out[i],==,pos);
		    if (++pos == end) pos = start;
	       }

	       if (owned) player_stop();
	       else {
		    document_stop(d,FALSE);
		    g_assert_null(playing_document);
		    g_assert_cmpint(rolling,==,FALSE);
		    g_object_unref(d);
	       }
	       g_assert_false(player_playing());
	       assert_clean();
	  }
     stub_output_space = 0;
     inifile_set("varispeed",NULL);
}

/* Fill the output, and check that it goes on from the first sample and then
 * loops between start and end. Returns the first sample. */
static gint assert_looping(off_t start, off_t end)
{
     const gint16 *out = (gint16 *)stub_output_data;
     guint i,size;
     off_t pos;

     do {
	  size = stub_output_size;
	  g_assert_true(player_playing());
	  stub_output_ready();
     } while (stub_output_size > size);
     for (pos=out[0], i=0; i<size/sizeof(gint16); i++) {
	  g_assert_cmpint(out[i],==,pos);
	  if (++pos == end) pos = start;
     }
     return out[0];
}

/* Play is pressed again while a loop is playing */
static void test_player_play_again(void)
{
     static gint16 data[10000];
     const off_t len = G_N_ELEMENTS(data);
     Dataformat format = s16_mono;
     Document *d;
     Chunk *c;
     guint i,varispeed;
     off_t pos,sel;
     gboolean moved;

     for (i=0; i<len; i++) data[i] = i;
     format.samplerate = 16000;
     c = new_chunk(&format,data,sizeof(data));
     d = g_object_ref_sink(document_new_with_chunk(c,NULL,NULL));
     g_object_unref(c);
     stub_output_space = G_MAXINT;
     for (varispeed=0; varispeed<2; varispeed++) {
	  g_test_message("varispeed: %u",varispeed);
	  inifile_set_gboolean("varispeed",varispeed);

	  /* The loop is not changed or interrupted, wherever the cursor and
	   * the buffer position are, also if it fits in the output buffer */
	  for (sel=0; sel<=100; sel+=100) {
	       document_set_selection(d,0,sel);
	       stub_output_size = 0;
	       moved = FALSE;
	       document_play_selection(d,TRUE,1.0);
	       for (i=0; i<12; i++) {
		    g_usleep(5000);
		    stub_output_ready();
		    if (d->cursorpos > 0) moved = TRUE;
		    document_play(d,d->cursorpos,sel ? sel : len,TRUE,1.0);
	       }
	       g_assert_true(moved);
	       g_assert_cmpint(assert_looping(0,sel ? sel : len),==,0);
	  }

	  /* The loop gets a new end, but keeps its start */
	  document_set_selection(d,50,150);
	  document_play_selection(d,TRUE,1.0);
	  document_play_from_cursor(d,TRUE,1.0);
	  g_assert_cmpint(assert_looping(50,len),<,150);
	  document_set_cursor(d,5000);
	  document_play_from_cursor(d,TRUE,1.0);
	  g_assert_cmpint(assert_looping(50,len),==,5000);

	  /* The cursor was moved to before the loop */
	  document_set_cursor(d,20);
	  document_play_from_cursor(d,TRUE,1.0);
	  g_assert_cmpint(assert_looping(20,len),==,20);

	  /* The cursor was moved to after the loop, and the rest of the file is
	   * already in the output buffer */
	  document_set_selection(d,50,150);
	  document_play_selection(d,TRUE,1.0);
	  document_set_cursor(d,len-1000);
	  document_play_from_cursor(d,TRUE,1.0);
	  g_assert_cmpint(assert_looping(50,len),>=,len-1000);
	  document_stop(d,FALSE);

	  /* A selection that starts at the cursor is looped from its start, also
	   * if the buffer position is already after its end */
	  for (sel=100; sel<=8000; sel+=7900) {
	       document_play(d,0,len,TRUE,1.0);
	       document_set_cursor(d,1000);
	       document_set_selection(d,1000,1000+sel);
	       document_play_selection(d,TRUE,1.0);
	       g_assert_cmpint(assert_looping(1000,1000+sel),<,1000+sel);
	       document_stop(d,FALSE);
	  }

	  /* The buffer position is before the selection, and the listener is
	   * already after it */
	  document_play(d,0,len,TRUE,1.0);
	  do {
	       pos = player_get_buffer_pos();
	       stub_output_ready();
	  } while (player_get_buffer_pos() >= pos);
	  do {
	       g_usleep(1000);
	       stub_output_space = sizeof(gint16);
	       stub_output_ready();
	  } while (d->cursorpos <= player_get_buffer_pos());
	  stub_output_space = G_MAXINT;
	  sel = d->cursorpos;
	  document_set_selection(d,sel,sel+10);
	  while (player_get_real_pos() < sel+10) g_usleep(1000);
	  document_play_selection(d,TRUE,1.0);
	  g_assert_cmpint(assert_looping(sel,sel+10),==,sel);
	  document_stop(d,FALSE);
     }
     stub_output_space = 0;
     inifile_set("varispeed",NULL);
     g_object_unref(d);
     assert_clean();
}

/* ---- Playback with a clock that only moves when the test says so ---- */

/* What should be in the file. Every sample has a value of its own. */
static guint16 file[32768];
static gint file_length,next_value;
/* The position of every value, or -1 if it isn't in the file */
static gint value_pos[65536];

static void edit_file(gint pos, gint removed, gint inserted)
{
     gint i;
     memmove(file+pos+inserted,file+pos+removed,
	     (file_length-pos-removed)*sizeof(file[0]));
     for (i=0; i<inserted; i++) file[pos+i] = next_value++;
     file_length += inserted-removed;
     g_assert_cmpint(next_value,<=,G_N_ELEMENTS(value_pos));
     g_assert_cmpint(file_length,<=,G_N_ELEMENTS(file));
     for (i=0; i<G_N_ELEMENTS(value_pos); i++) value_pos[i] = -1;
     for (i=0; i<file_length; i++) value_pos[file[i]] = i;
}

/* Returns TRUE if b can be heard right after a, or up to dist samples later */
static gboolean follows(gint a, gint b, gint dist)
{
     off_t start,end;
     player_get_range(&start,&end);
     if (a >= end) return b >= a && b <= a+dist;
     if (b < end && b >= a && b <= a+dist) return TRUE;
     return player_looping() && b >= start && b < end &&
	  (end-a) + (b-start) % (end-start) <= dist + 
	  (dist >= end-start ? end-start : 0);
}

/* Forget what has been heard, and check the rules for what is left. Returns the
 * number of samples waiting to be heard. */
static gint check_playback(Document *d)
{
     const guint16 *out = (guint16 *)stub_output_data;
     /* The old speed can still be heard after a smooth change */
     const gint step = varispeed_smooth_flag ? 2 : ceil(player_get_speed());
     off_t start,end,rp;
     gint i,n,pos,last;

     g_assert_cmpint(d->chunk->length,==,file_length);
     g_assert_cmpint(d->cursorpos,>=,0);
     g_assert_cmpint(d->cursorpos,<=,file_length);
     g_assert_true(player_playing() == (playing_document == d));
     if (!player_playing()) return 0;

     player_get_range(&start,&end);
     g_assert_cmpint(start,>=,0);
     g_assert_cmpint(end,>=,start);
     g_assert_cmpint(end,<=,file_length);
     g_assert_cmpint(player_get_buffer_pos(),>=,0);
     g_assert_cmpint(player_get_buffer_pos(),<=,file_length);
     rp = player_get_real_pos();
     g_assert_cmpint(rp,>=,0);
     g_assert_cmpint(rp,<=,file_length);

     n = rateest_frames_written() - rateest_frames_played();
     i = stub_output_size/sizeof(out[0]) - n;
     g_assert_cmpint(i,>=,0);
     stub_output_size = n*sizeof(out[0]);
     memmove(stub_output_data,out+i,stub_output_size);
     for (i=0; i<n; i++) {
	  pos = value_pos[out[i]];
	  /* Removed samples are not heard */
	  g_assert_cmpint(pos,>=,0);
	  if (i == 0) {
	       /* The position is what is heard, give or take some rounding */
	       if (!follows(pos,rp,1) && !follows(rp,pos,1))
		    g_error("position %d, but %d is heard",(int)rp,pos);
	  } else if (!follows(last,pos,step))
	       g_error("%d is heard after %d in %d-%d, loop %d",pos,last,
		       (int)start,(int)end,player_looping());
	  last = pos;
     }
     return n;
}

/* Ask for data until the given number of samples are waiting to be heard */
static void fill_output(Document *d, gint samples)
{
     off_t start,end;
     gint n = check_playback(d);
     const gboolean endless = player_playing() && player_looping() &&
	  player_get_buffer_pos() < (player_get_range(&start,&end),end);

     while (n < samples && player_playing()) {
	  stub_output_space = (samples-n)*sizeof(gint16);
	  stub_output_ready();
	  if (stub_output_space == (samples-n)*sizeof(gint16)) break;
	  n = samples - stub_output_space/sizeof(gint16);
     }
     stub_output_space = 0;
     if (endless) {
	  g_assert_true(player_playing());
	  g_assert_cmpint(n,>=,samples);
     }
     if (player_playing() && n < samples) {
	  /* Everything has been read */
	  player_get_range(&start,&end);
	  if (player_get_buffer_pos() != end)
	       g_assert_cmpint(player_get_buffer_pos(),==,file_length);
     }
     check_playback(d);
}

/* A new document with a sample rate of 16000 */
static Document *new_file(gint length)
{
     Dataformat format = s16_mono;
     Document *d;
     Chunk *c;
     format.samplerate = 16000;
     file_length = next_value = 0;
     edit_file(0,0,length);
     c = new_chunk(&format,file,length*sizeof(file[0]));
     d = g_object_ref_sink(document_new_with_chunk(c,NULL,NULL));
     g_object_unref(c);
     return d;
}

static void cut_file(Document *d, gint pos, gint length)
{
     edit_file(pos,length,0);
     document_update(d,chunk_remove_part(d->chunk,pos,length),pos,-length);
}

static void paste_file(Document *d, gint pos, gint length)
{
     Dataformat format = d->chunk->format;
     Chunk *c;
     edit_file(pos,0,length);
     c = new_chunk(&format,file+pos,length*sizeof(file[0]));
     document_update(d,chunk_insert(d->chunk,c,pos),pos,length);
     g_object_unref(c);
}

static void crop_file(Document *d, gint pos, gint length)
{
     edit_file(pos+length,file_length-pos-length,0);
     edit_file(0,pos,0);
     document_update(d,chunk_get_part(d->chunk,pos,length),0,-pos);
}

/* The listener hears this number of samples */
static void hear(Document *d, gint samples)
{
     const gint n = check_playback(d);
     stub_time += (samples*(gint64)G_USEC_PER_SEC + 15999)/16000;
     g_assert_cmpint(check_playback(d),==,n-samples);
}

static void end_playback(Document *d)
{
     document_stop(d,FALSE);
     g_object_unref(d);
     stub_time = 0;
     stub_output_space = 0;
     assert_clean();
}

/* Play what isn't there, and play from the cursor right after an edit */
static void test_player_outside(void)
{
     Document *d = new_file(10000);

     stub_time = G_USEC_PER_SEC;
     document_play(d,20000,30000,FALSE,1.0);
     g_assert_false(player_playing());
     document_play(d,9000,20000,TRUE,1.0);
     fill_output(d,3000);
     player_change_range(-10,20000);
     fill_output(d,3000);
     document_stop(d,FALSE);

     /* The buffer position is not reported before the cursor is used */
     stub_output_space = 100;
     document_play(d,0,10000,FALSE,1.0);
     stub_output_space = 100;
     document_set_cursor(d,7500);
     cut_file(d,2500,4500);
     g_assert_cmpint(d->cursorpos,==,3000);
     document_play_from_cursor(d,FALSE,1.0);
     fill_output(d,5000);
     hear(d,1000);
     g_assert_cmpint(player_get_real_pos(),==,4000);

     paste_file(d,100,50);
     g_assert_cmpint(player_get_real_pos(),==,4050);
     end_playback(d);
}

/* An edit between the listener and the buffer position */
static void test_player_edit_ahead(void)
{
     Document *d;
     gint loop;

     for (loop=0; loop<2; loop++) {
	  g_test_message("loop: %d",loop);
	  d = new_file(6000);
	  stub_time = G_USEC_PER_SEC;
	  document_play(d,0,6000,loop,1.0);
	  fill_output(d,5000);
	  hear(d,1000);
	  cut_file(d,2000,500);
	  g_assert_cmpint(player_get_real_pos(),==,1000);
	  fill_output(d,4000);
	  paste_file(d,3000,700);
	  g_assert_cmpint(player_get_real_pos(),==,1000);
	  fill_output(d,5000);
	  hear(d,4000);
	  g_assert_cmpint(player_get_real_pos(),==,5000);
	  end_playback(d);
     }

     /* The loop now ends at the buffer position */
     d = new_file(6000);
     stub_time = G_USEC_PER_SEC;
     document_play(d,0,6000,TRUE,1.0);
     fill_output(d,1000);
     crop_file(d,0,player_get_buffer_pos());
     fill_output(d,5000);
     g_assert_cmpint(check_playback(d),>=,5000);
     end_playback(d);
}

/* A loop that has been queued several times gets a new range */
static void test_player_short_loop(void)
{
     Document *d = new_file(10000);

     inifile_set_gboolean("varispeed",FALSE);
     stub_time = G_USEC_PER_SEC;
     document_set_selection(d,1000,4000);
     document_play_selection(d,TRUE,1.0);
     fill_output(d,8000);
     hear(d,700);
     g_assert_cmpint(player_get_buffer_pos(),>,1700);
     fill_output(d,7300);
     document_play_from_cursor(d,TRUE,1.0);
     g_assert_cmpint(player_get_real_pos(),==,1700);
     /* The rest of the old loop isn't played, and the position is right */
     fill_output(d,8000);
     hear(d,3000);
     g_assert_cmpint(player_get_real_pos(),==,4700);

     /* Finished passes don't count, so this isn't interrupted */
     player_change_range(1000,5000);
     fill_output(d,1500);
     hear(d,1000);
     g_assert_cmpint(player_get_real_pos(),==,1700);
     player_change_range(1000,9000);
     g_assert_cmpint(check_playback(d),==,500);
     g_assert_cmpint(player_get_real_pos(),==,1700);
     fill_output(d,1000);
     inifile_set("varispeed",NULL);
     end_playback(d);
}

/* The range changes without Loop, when the buffer position is after the new end
 * or has reached the old one */
static void test_player_selection_at_cursor(void)
{
     Document *d = new_file(10000);
     gint varispeed;

     for (varispeed=0; varispeed<2; varispeed++) {
	  g_test_message("varispeed: %d",varispeed);
	  inifile_set_gboolean("varispeed",varispeed);
	  stub_time = G_USEC_PER_SEC;
	  document_play(d,1000,10000,FALSE,1.0);
	  fill_output(d,5000);
	  document_set_selection(d,1000,2000);
	  document_play_selection(d,FALSE,1.0);
	  fill_output(d,5000);
	  g_assert_cmpint(check_playback(d),==,1000);

	  hear(d,300);
	  stub_output_space = 2;
	  stub_output_ready();
	  g_assert_cmpint(d->cursorpos,==,1300);
	  document_play_from_cursor(d,FALSE,1.0);
	  fill_output(d,5000);
	  g_assert_cmpint(check_playback(d),==,5000);
	  document_stop(d,FALSE);
     }
     inifile_set("varispeed",NULL);
     end_playback(d);
}

/* What the driver hasn't taken yet also has the old speed after a smooth
 * change */
static void test_player_smooth_speed(void)
{
     Document *d = new_file(20000);

     varispeed_smooth_flag = TRUE;
     inifile_set_guint32("varispeedConv",rateconv_driver_count(TRUE)-1);
     stub_time = G_USEC_PER_SEC;
     stub_output_space = 200;
     document_play(d,0,20000,FALSE,1.0);
     player_set_speed(2.0);
     fill_output(d,4000);
     hear(d,3000);
     end_playback(d);
     player_set_speed(1.0);
     varispeed_smooth_flag = FALSE;
     inifile_set("varispeedConv",NULL);
}

/* A driver with a large buffer, and a file where every sample is its own
 * position */
#define HISTORY_LENGTH 480000
static struct {
     GArray *data;
     guint heard,buffer;
     gint last;
} history;

/* Fill the driver's buffer */
static void history_fill(void)
{
     guint n;
     do {
	  n = history.data->len;
	  stub_output_space = (history.heard+history.buffer-n)*sizeof(gint32);
	  stub_output_space = MIN(stub_output_space,sizeof(stub_output_data));
	  stub_output_size = 0;
	  stub_output_ready();
	  g_array_append_vals(history.data,stub_output_data,
			      stub_output_size/sizeof(gint32));
     } while (player_playing() && history.data->len > n);
     stub_output_space = 0;
}

/* The position must be what is heard, and never go back except in a loop */
static void history_check(void)
{
     const gint pos = player_get_real_pos();
     guint i = MIN(history.heard,history.data->len-1);
     gint diff;
     /* There is only silence during a pause */
     while (i > 0 && g_array_index(history.data,gint32,i) == 0) i--;
     diff = pos - g_array_index(history.data,gint32,i);
     if (player_looping() && ABS(diff) > HISTORY_LENGTH/2)
	  diff -= diff > 0 ? HISTORY_LENGTH : -HISTORY_LENGTH;
     /* This is one frame at the highest speed */
     if (ABS(diff) > 20)
	  g_error("position %d is off by %d after %u samples",pos,diff,
		  history.heard);
     if (pos < history.last)
	  g_assert_true(player_looping() && 
			history.last-pos > HISTORY_LENGTH/2);
     history.last = pos;
}

/* Hear 10 ms at a time */
static void history_hear(guint msec)
{
     for (; msec > 0 && player_playing(); msec -= 10) {
	  history.heard += 480;
	  stub_time += 10000;
	  if (history.heard > history.data->len) 
	       history.heard = history.data->len;
	  history_check();
	  history_fill();
	  if (player_playing()) history_check();
     }
}

/* Audio with many different speeds can wait in the driver's buffer at the same
 * time */
static void test_player_speed_history(void)
{
     static const gfloat speeds[] = { 1.5, 0.75, 2.0, 0.01, 0.0, 1.0, 20.0,
				      0.25, 1e-20, 3.0, 0.5 };
     static const guint buffers[] = { 1048576, 4800, 100 };
     Dataformat format = s16_mono;
     gint32 *data = g_new(gint32,HISTORY_LENGTH);
     guint i,j,loop;
     Chunk *c;

     format.samplerate = 48000;
     format.samplesize = format.samplebytes = 4;
     for (i=0; i<HISTORY_LENGTH; i++) data[i] = i;
     c = new_chunk(&format,data,HISTORY_LENGTH*sizeof(gint32));
     g_free(data);
     varispeed_smooth_flag = TRUE;
     /* The last converter only repeats or skips samples */
     inifile_set_guint32("varispeedConv",rateconv_driver_count(TRUE)-1);
     history.data = g_array_new(FALSE,FALSE,sizeof(gint32));
     for (i=0; i<G_N_ELEMENTS(buffers); i++)
	  for (loop=0; loop<2; loop++) {
	       g_test_message("buffer: %u, loop: %u",buffers[i],loop);
	       history.buffer = buffers[i];
	       history.heard = history.last = 0;
	       g_array_set_size(history.data,0);
	       stub_time = G_USEC_PER_SEC;
	       player_set_speed(1.0);
	       g_assert_false(player_play(c,0,HISTORY_LENGTH,loop,NULL));
	       if (!loop) {
		    /* The end of the file is heard after more changes */
		    player_set_speed(0.25);
		    history_fill();
		    for (j=0; player_playing(); j++) {
			 history_hear(300);
			 player_set_speed(j < 20 ? 0.25+(j%4)*0.25 : 2.0);
			 if (player_playing()) history_check();
		    }
		    g_assert_cmpint(player_get_buffer_pos(),==,HISTORY_LENGTH);
		    g_assert_cmpint(history.last,>,HISTORY_LENGTH-1000);
		    continue;
	       }

	       history_fill();
	       for (j=0; j<30; j++) {
		    player_set_speed(speeds[j%G_N_ELEMENTS(speeds)]);
		    history_check();
		    history_hear(1000);
	       }
	       /* Drag the slider for longer than the buffer */
	       for (j=0; j<3000; j++) {
		    player_set_speed(1.0+(j%200)*0.005);
		    history_check();
		    history_hear(10);
	       }
	       /* Two changes without new data between them */
	       player_set_speed(2.0);
	       player_set_speed(0.5);
	       history_hear(500);

	       /* The old speeds don't matter after a jump */
	       player_set_buffer_pos(1000);
	       g_array_set_size(history.data,0);
	       history.heard = 0;
	       history.last = 1000;
	       history_fill();
	       g_assert_cmpint(player_get_real_pos(),==,1000);
	       history_hear(1000);
	       player_set_speed(1.5);
	       history_hear(1000);
	       player_stop();
	  }
     g_array_free(history.data,TRUE);
     g_object_unref(c);
     player_set_speed(1.0);
     stub_time = 0;
     stub_output_space = 0;
     varispeed_smooth_flag = FALSE;
     inifile_set("varispeedConv",NULL);
     assert_clean();
}

/* The converter's output rate is a whole number, so most speeds are not exact.
 * The position must not get behind because of that. */
static void test_player_long_time(void)
{
     static const struct {
	  guint32 rate,output_rate;
	  gfloat speed,new_speed;
	  gboolean smooth;
     } cases[] = {
	  { 8000, 8000, 1.9, 1.9, FALSE },
	  { 8000, 11025, 1.9, 1.7, TRUE },
	  { 11025, 8000, 1.7, 1.9, FALSE }
     };
     const gint32 *out = (gint32 *)stub_output_data;
     Dataformat format = s16_mono;
     gint32 *data;
     guint i,j,varispeed,conv,n,len,step,checks;
     gint pos,heard;
     Chunk *c;

     format.samplesize = format.samplebytes = 4;
     for (i=0; i<G_N_ELEMENTS(cases); i++) {
	  format.samplerate = cases[i].rate;
	  stub_output_rate = cases[i].output_rate;
	  len = format.samplerate*10;
	  step = stub_output_rate/25;
	  data = g_new(gint32,len);
	  for (j=0; j<len; j++) data[j] = j*1000;
	  c = new_chunk(&format,data,len*sizeof(gint32));
	  g_free(data);
	  varispeed_smooth_flag = cases[i].smooth;
	  /* The best converters are slow. The second one works like the first and
	   * is tested once. */
	  conv = MIN(i == 0 ? 1 : 2,rateconv_driver_count(TRUE)-1);
	  for (; conv<=rateconv_driver_count(TRUE); conv++) {
	       varispeed = conv < rateconv_driver_count(TRUE);
	       /* Without a converter, the speed is what the driver uses */
	       if (!varispeed && format.samplerate != stub_output_rate)
		    break;
	       g_test_message("%u Hz at %u Hz, speed %f, converter %u",
			      cases[i].rate,stub_output_rate,cases[i].speed,
			      conv);
	       inifile_set_gboolean("varispeed",varispeed);
	       inifile_set_guint32("varispeedConv",conv);
	       stub_time = G_USEC_PER_SEC;
	       player_set_speed(1.0);
	       g_assert_false(player_play(c,0,len,TRUE,NULL));
	       player_set_speed(cases[i].speed);
	       checks = 0;
	       /* 10 minutes */
	       for (j=0; j<15000; j++) {
		    if (j == 7500) player_set_speed(cases[i].new_speed);
		    stub_output_size = 0;
		    stub_output_space = step*sizeof(gint32);
		    while (stub_output_space > 0) stub_output_ready();
		    stub_time += 40000;
		    n = stub_output_size/sizeof(gint32);
		    g_assert_cmpuint(n,==,step);
		    heard = out[n-1]/1000;
		    pos = player_get_real_pos();
		    /* The best converters mix the start and the end of the
		     * loop */
		    if (pos < 600 || pos > len-600) continue;
		    checks++;
		    if (ABS(pos-heard) > 4)
			 g_error("position %d, but %d is heard after %u "
				 "ms",pos,heard,(j+1)*40);
	       }
	       g_assert_cmpuint(checks,>,10000);
	       g_assert_cmpfloat(player_get_speed(),==,cases[i].new_speed);
	       player_stop();
	  }
	  g_object_unref(c);
     }
     player_set_speed(1.0);
     stub_time = 0;
     stub_output_rate = 0;
     /* "playing file as ..." */
     stub_message_count = 0;
     varispeed_smooth_flag = FALSE;
     inifile_set("varispeedConv",NULL);
     inifile_set("varispeed",NULL);
     assert_clean();
}

/* Where the cursor should be after an edit */
static off_t moved(off_t pos, off_t movestart, off_t movedist)
{
     if (pos >= movestart) pos = MAX(movestart,pos+movedist);
     return MIN(pos,file_length);
}

/* Use the player at random. The result is always the same. */
static void test_player_random(void)
{
     static const gfloat speeds[] = { 0.5, 2.0, 1.0 };
     GRand *r = g_rand_new_with_seed(202);
     Document *d;
     gint round,step,action,a,b;
     gboolean loop,varispeed,was_looping,in_loop;
     off_t start,end,cursor,oldstart,movestart,movedist;

     stub_time = G_USEC_PER_SEC;
     /* The last converter only repeats or skips samples */
     inifile_set_guint32("varispeedConv",rateconv_driver_count(TRUE)-1);
     for (round=0; round<2000; round++) {
	  g_test_message("round: %d",round);
	  varispeed = round & 1;
	  varispeed_smooth_flag = (round & 2) != 0;
	  inifile_set_gboolean("varispeed",varispeed);
	  loop = g_rand_boolean(r);
	  d = new_file(g_rand_int_range(r,1,6000));

	  for (step=0; step<30; step++) {
	       action = g_rand_int_range(r,0,10);
	       /* The driver may want data at once */
	       stub_output_space = g_rand_boolean(r) ? 0 :
		    2*g_rand_int_range(r,1,1000);
	       cursor = d->cursorpos;
	       was_looping = player_playing() && player_looping();
	       player_get_range(&oldstart,&end);
	       in_loop = was_looping && player_get_buffer_pos() < end;
	       movestart = movedist = 0;
	       a = g_rand_int_range(r,0,file_length+1);
	       b = a + g_rand_int_range(r,1,g_rand_boolean(r) ? 50 : 4000);
	       b = MIN(b,file_length);
	       if (g_test_verbose())
		    g_test_message("step %d action %d: %d-%d, loop %d, "
				   "cursor %d, buffer %d, length %d",step,
				   action,a,b,loop,(int)cursor,
				   (int)player_get_buffer_pos(),file_length);
	       switch (action) {
	       case 0:
	       case 1:
		    document_play_from_cursor(d,loop,player_get_speed());
		    if (!player_playing()) break;
		    player_get_range(&start,&end);
		    g_assert_cmpint(end,==,file_length);
		    /* Playing again doesn't make the loop shorter */
		    if (loop && was_looping && cursor != d->selstart)
			 g_assert_cmpint(start,==,MIN(oldstart,cursor));
		    break;
	       case 2:
		    if (cursor == file_length) break;
		    b += cursor-a;
		    a = cursor;
		    b = CLAMP(b,a+1,file_length);
		    /* Fall through */
	       case 3:
		    if (a == b) break;
		    document_set_selection(d,a,b);
		    document_play_selection(d,loop,player_get_speed());
		    if (!loop || !player_playing()) break;
		    player_get_range(&start,&end);
		    g_assert_cmpint(start,==,a);
		    g_assert_cmpint(end,==,b);
		    break;
	       case 4:
		    document_set_cursor(d,a);
		    break;
	       case 5:
		    if (!varispeed) break;
		    player_set_speed(speeds[g_rand_int_range(r,0,3)]);
		    break;
	       case 6:
		    loop = !loop;
		    break;
	       case 7:
		    if (a == b) break;
		    if (g_rand_int_range(r,0,4) == 0) {
			 crop_file(d,a,b-a);
			 movedist = -a;
		    } else {
			 cut_file(d,a,b-a);
			 movestart = a;
			 movedist = a-b;
		    }
		    break;
	       case 8:
		    movestart = g_rand_boolean(r) ? cursor : a;
		    movedist = g_rand_int_range(r,1,500);
		    paste_file(d,movestart,movedist);
		    break;
	       case 9:
		    /* Outside the file, or in the wrong order */
		    if (g_rand_int_range(r,0,4) > 0) break;
		    document_play(d,a+g_rand_int_range(r,-3000,3000),
				  a+g_rand_int_range(r,-3000,3000),loop,
				  player_get_speed());
		    break;
	       }
	       if ((action == 7 || action == 8) && player_playing()) {
		    if (d->cursorpos != player_get_real_pos())
			 g_assert_cmpint(d->cursorpos,==,
					 moved(cursor,movestart,movedist));
		    /* An edit doesn't move the player out of the loop */
		    player_get_range(&start,&end);
		    if (in_loop && start != end)
			 g_assert_cmpint(player_get_buffer_pos(),<,end);
	       }
	       check_playback(d);
	       fill_output(d,g_rand_int_range(r,0,6000));
	       /* The listener hears some of it */
	       stub_time += g_rand_int_range(r,0,300000);
	       check_playback(d);
	  }
	  document_stop(d,FALSE);
	  player_set_speed(1.0);
	  g_object_unref(d);
	  assert_clean();
     }
     g_rand_free(r);
     stub_time = 0;
     stub_output_space = 0;
     varispeed_smooth_flag = FALSE;
     inifile_set("varispeedConv",NULL);
     inifile_set("varispeed",NULL);
}

/* ---- The position according to the driver ---- */

#define MSEC (G_USEC_PER_SEC/1000)

/* Play for the given time on a card with a buffer of 2000 frames at a nominal
 * rate of 1000. It is ppm fast, takes data in blocks, and says that all of the
 * last block has been heard if ahead is set, or else nothing of it. The
 * position must not be more than maxdiff from what is heard. */
static void play_on_card(gdouble *heard, gint msecs, gint ppm, gint block,
			 gboolean ahead, gint maxdiff)
{
     off_t pos,last = rateest_frames_played(),b;
     gint i,n;

     for (i=0; i<msecs; i+=10) {
	  stub_time += 10*MSEC;
	  *heard = MIN(*heard + 10*(1.0+ppm*0.000001),rateest_frames_written());
	  b = ((off_t)*heard/block + (ahead ? 1 : 0)) * block;
	  n = 2000 - (rateest_frames_written()-(off_t)*heard);
	  stub_delay = MAX(rateest_frames_written()-b,0) + n;
	  rateest_log_data(n);
	  pos = rateest_frames_played();
	  g_assert_cmpint(pos,>=,last);
	  g_assert_cmpint(pos,<=,rateest_frames_written());
	  if (ABS(pos-*heard) > maxdiff)
	       g_error("%d ms: position %d, but %f is heard",i,(int)pos,*heard);
	  last = pos;
     }
}

static void start_card(gdouble *heard)
{
     stub_time = G_USEC_PER_SEC;
     stub_delay = 2000;
     *heard = 0.0;
     rateest_init(1000);
     rateest_log_data(2000);
     g_assert_cmpint(rateest_frames_played(),==,0);
}

static void stop_card(void)
{
     stub_time = 0;
     stub_delay = -1;
}

/* The card's clock is never exactly the same as ours */
static void test_position_drift(void)
{
     const gint ppm[] = { 0, 100, -100, 10000, -10000 };
     gdouble heard;
     gint i;
     for (i=0; i<G_N_ELEMENTS(ppm); i++) {
	  g_test_message("%d ppm",ppm[i]);
	  start_card(&heard);
	  play_on_card(&heard,600000,ppm[i],1,FALSE,
		       2 + ABS(ppm[i])/400);
     }
     stop_card();
}

/* Many drivers take data in blocks. The position must still move evenly, also
 * after the size of the blocks has changed. */
static void test_position_blocks(void)
{
     gdouble heard;
     gint ahead;
     for (ahead=0; ahead<2; ahead++) {
	  g_test_message("ahead: %d",ahead);
	  start_card(&heard);
	  play_on_card(&heard,5000,0,20,ahead,21);
	  play_on_card(&heard,5000,0,200,ahead,21);
	  play_on_card(&heard,5000,0,20,ahead,21);
	  /* A fast or slow card can't be wrong by more than a block for long */
	  start_card(&heard);
	  play_on_card(&heard,600000,1000,100,ahead,105);
	  start_card(&heard);
	  play_on_card(&heard,600000,-1000,100,ahead,105);
     }
     stop_card();
}

/* The driver takes a large block while we are asking, so that it's seen as two
 * smaller ones */
static void test_position_split_block(void)
{
     gdouble heard;
     off_t pos;
     start_card(&heard);
     play_on_card(&heard,5005,0,1,FALSE,11);
     pos = rateest_frames_played();
     stub_delay -= 100;
     g_assert_cmpint(rateest_frames_played(),==,pos);
     g_assert_cmpint(rateest_frames_played(),==,pos);
     stub_delay -= 80;
     g_assert_cmpint(rateest_frames_played(),==,pos);
     stop_card();
}

/* The sound stops because the program didn't send more in time */
static void test_position_underrun(void)
{
     gdouble heard;
     gint i;

     /* The driver can't say how much is left */
     stub_time = G_USEC_PER_SEC;
     rateest_init(1000);
     rateest_log_data(2000);
     for (i=0; i<5; i++) {
	  stub_time += 3000*MSEC;
	  g_assert_cmpint(rateest_frames_played(),==,(i+1)*2000);
	  rateest_log_data(1000);
	  rateest_log_data(1000);
	  g_assert_cmpint(rateest_frames_played(),==,(i+1)*2000);
	  stub_time += 500*MSEC;
	  g_assert_cmpint(rateest_frames_played(),==,(i+1)*2000+500);
     }

     start_card(&heard);
     play_on_card(&heard,5000,0,1,FALSE,1);
     stub_time += 3000*MSEC;
     heard = rateest_frames_written();
     play_on_card(&heard,5000,0,1,FALSE,10);
     stop_card();
}

/* With some drivers the sound stops when the program does, and goes on from the
 * same place */
static void test_position_interrupted(void)
{
     gdouble heard;
     start_card(&heard);
     play_on_card(&heard,5000,0,1,FALSE,1);
     stub_time += 3000*MSEC;
     play_on_card(&heard,5000,0,1,FALSE,10);

     /* The first answers after that are from before the interruption, but the
      * sound went on */
     stub_time += 1000*MSEC;
     stub_delay = 2000;
     rateest_log_data(0);
     heard += 1000;
     play_on_card(&heard,5000,0,1,FALSE,10);
     stop_card();
}

/* These answers are of no use, so the clock is used */
static void test_position_bad_answer(void)
{
     const off_t delays[] = { -1, G_MININT64, 2001, G_MAXINT64 };
     gint i,j;
     for (i=0; i<G_N_ELEMENTS(delays); i++) {
	  stub_time = G_USEC_PER_SEC;
	  rateest_init(1000);
	  stub_delay = delays[i];
	  rateest_log_data(2000);
	  for (j=0; j<=250; j++) {
	       g_assert_cmpint(rateest_frames_played(),==,MIN(j*10,2000));
	       stub_time += 10*MSEC;
	  }
     }
     stop_card();
}

/* Playback ends when the driver says that all has been heard. The clock says so
 * 9 ms later. */
static void test_position_end(void)
{
     Document *d = new_file(1600);
     gint heard;
     stub_time = G_USEC_PER_SEC;
     stub_delay = 1600;
     stub_output_space = G_MAXINT;
     document_play(d,0,1600,FALSE,1.0);
     for (heard=0; heard<1600; heard+=25) {
	  stub_delay = 1600-heard;
	  stub_output_ready();
	  g_assert_true(player_playing());
	  g_assert_cmpint(ABS(d->cursorpos-heard),<=,50);
	  stub_time += 25*(gint64)G_USEC_PER_SEC/17600;
     }
     stub_delay = 0;
     stub_output_ready();
     stub_time += 3*MSEC;
     stub_output_ready();
     g_assert_false(player_playing());
     stop_card();
     end_playback(d);
}

/* ---- Dummy driver ---- */

/* A new window asks for the input formats, also during playback */
static void test_dummy_input_formats(void)
{
     gboolean complete;

     g_assert_true(dummy_init(TRUE));
     g_assert_null(dummy_input_supported_formats(&complete));
     g_assert_cmpint(dummy_output_select_format(&s16_mono,TRUE,NULL),==,0);
     g_assert_null(dummy_input_supported_formats(&complete));
     g_assert_true(dummy_output_want_data());
     dummy_output_stop(FALSE);
     g_assert_cmpint(dummy_input_select_format(&s16_mono,TRUE,NULL),==,0);
     g_assert_null(dummy_input_supported_formats(&complete));
     dummy_input_stop();
     dummy_quit();
}

static void test_dummy_delay(void)
{
     gchar buf[2000] = { 0 };
     stub_time = g_get_monotonic_time();
     dummy_data.state = 2;
     g_assert_cmpint(dummy_output_select_format(&s16_mono,TRUE,NULL),==,0);
     g_assert_cmpint(dummy_output_delay(),==,0);
     g_assert_cmpint(dummy_output_play(buf,2000),==,2000);
     g_assert_cmpint(dummy_output_delay(),==,1000);
     stub_time += 10*MSEC;
     g_assert_cmpint(dummy_output_delay(),==,1000-s16_mono.samplerate/100);
     /* The buffer holds two seconds */
     while (dummy_output_want_data()) dummy_output_play(buf,2000);
     g_assert_cmpint(dummy_output_delay(),==,2*s16_mono.samplerate);
     dummy_output_clear_buffers();
     g_assert_cmpint(dummy_output_delay(),==,0);
     dummy_output_play(buf,2000);
     stub_time += 5*G_USEC_PER_SEC;
     g_assert_cmpint(dummy_output_delay(),==,0);
     dummy_output_play(buf,2000);
     g_assert_cmpint(dummy_output_delay(),==,1000);
     dummy_output_stop(FALSE);
     dummy_quit();
     stub_time = 0;
}

#ifdef HAVE_LIBSAMPLERATE

/* The first libsamplerate method refuses more than 128 channels. Playback must
 * stop with one message, whenever the converter is restarted. */
static void test_player_no_converter(void)
{
     static gint16 data[4000],wide_data[2000*129];
     Dataformat format = s16_mono;
     const gint16 *out = (gint16 *)stub_output_data;
     Chunk *c;
     Document *d,*wide;
     guint action,i;
     gint rolling;
     off_t pos;

     for (i=0; i<G_N_ELEMENTS(data); i++) data[i] = i;
     c = new_chunk(&s16_mono,data,sizeof(data));
     d = g_object_ref_sink(document_new_with_chunk(c,NULL,NULL));
     g_object_unref(c);
     format.samplerate = 1000;
     format.channels = 129;
     format.samplebytes = 2*129;
     c = new_chunk(&format,wide_data,sizeof(wide_data));
     wide = g_object_ref_sink(document_new_with_chunk(c,NULL,NULL));
     g_object_unref(c);
     g_signal_connect(wide,"cursor-changed",G_CALLBACK(on_cursor_changed),
		      &rolling);

     stub_output_space = G_MAXINT;
     for (action=0; action<4; action++) {
	  g_test_message("action: %u",action);
	  rolling = FALSE;
	  if (action == 0) {
	       /* Start after another file was played */
	       inifile_set_guint32("varispeedConv",0);
	       document_play(d,0,4000,FALSE,1.0);
	       document_stop(d,FALSE);
	       document_play(wide,0,2000,FALSE,1.0);
	  } else {
	       /* The default method works, but the setting is changed */
	       inifile_set("varispeedConv",NULL);
	       /* This loop is longer than what the converter can hold */
	       document_play(wide,action==3 ? 500 : 1000,2000,action==3,1.0);
	       g_assert_true(playing_document == wide);
	       inifile_set_guint32("varispeedConv",0);
	       if (action == 1) {
		    document_set_cursor(wide,500);
		    g_assert_cmpint(wide->cursorpos,==,500);
	       } else if (action == 2) {
		    pos = player_get_real_pos();
		    player_set_speed(2.0);
		    /* Not at twice the distance, or where the buffer ended */
		    g_assert_cmpint(wide->cursorpos,>=,pos);
		    g_assert_cmpint(wide->cursorpos,<,pos+100);
	       } else {
		    /* This needs new buffers when only the buffer position is
		     * back at the start of the loop */
		    player_change_range(0,2000);
		    while (player_get_buffer_pos() >= 500)
			 stub_output_ready();
		    player_change_range(0,1900);
	       }
	  }
	  g_assert_false(player_playing());
	  g_assert_null(playing_document);
	  g_assert_cmpint(rolling,==,FALSE);
	  g_assert_cmpint(stub_message_count,==,1);
	  stub_message_count = 0;

	  /* The next file is played as usual */
	  player_set_speed(1.0);
	  stub_output_size = 0;
	  document_play(d,100,4000,FALSE,1.0);
	  g_assert_true(playing_document == d);
	  g_assert_cmpuint(stub_output_size,>,0);
	  for (i=0; i<stub_output_size/sizeof(gint16); i++)
	       g_assert_cmpint(out[i],==,100+i);
	  document_stop(d,FALSE);
     }
     stub_output_space = 0;
     inifile_set("varispeedConv",NULL);
     g_object_unref(d);
     free_document(wide);
}

#endif

/* ---- Numbers ---- */

static void test_float_format(void)
{
     static const float values[] = {0.3,0.05,0.7,2.3,50.1,-0.7,0.0,1e10,1e-10,
				    7.450581e-10,16777217,1.0f/3.0f,
				    0.300000042,FLT_MAX,INFINITY};
     static const struct { float f; const char *text; } shown[] =
	  {{0.3,"0.3"},{100,"100.0"},{0,"0.0"},{1e10,"1.000000e+10"},
	   {7.45058e-10,"7.450580e-10"},{1e-6,"1.000000e-06"}};
     gchar c[30];
     guint i;
     for (i=0; i<G_N_ELEMENTS(values); i++)
	  g_assert_true((float)float_to_decimal(values[i]) == values[i]);
     g_assert_true(float_to_decimal(0.3f) == 0.3);
     g_assert_true(float_to_decimal(0.05f) == 0.05);
     g_assert_true(float_to_decimal(-2.3f) == -2.3);
     for (i=0; i<G_N_ELEMENTS(shown); i++) {
	  format_float(shown[i].f,c,sizeof(c));
	  g_assert_cmpstr(c,==,shown[i].text);
     }
}

/* ---- SoX ---- */

/* sox_detect() is not called here, so no effect is marked as supported.
 * Reading past the map is only noticed with -Db_sanitize=address. */
static void test_sox_first_effect(void)
{
     guint last = g_strv_length(supported_effects)-1;
     g_assert_null(sox_dialog_first_effect());
     sox_support_map[last] = TRUE;
     g_assert_cmpstr(sox_dialog_first_effect(),==,supported_effects[last]);
     sox_support_map[last] = FALSE;
}

/* The settings contain the index of a method, so the list must stay the same */
static void test_sox_method_names(void)
{
     int resample = rateconv_driver_index(FALSE,"sox_resample");
     int polyphase = rateconv_driver_index(FALSE,"sox_polyphase");
     int old_version = sox_version;

     if (resample == -1) {
	  g_test_skip("No SoX");
	  return;
     }
     g_assert_cmpint(polyphase,==,resample+1);
     sox_version = 1403;
     g_assert_cmpstr(rateconv_driver_name(FALSE,resample),==,
		     "(SoX) Simulated analog filtration");
     sox_version = 1404;
     g_assert_cmpstr(rateconv_driver_name(FALSE,resample),==,
		     "(SoX) High quality");
     g_assert_cmpstr(rateconv_driver_name(FALSE,polyphase),==,
		     "(SoX) High quality, the same as above");
     sox_version = old_version;
}

/* ---- Main program ---- */

int main(int argc, char **argv)
{
     gchar *home,*dir,*config;
     int r;

     g_test_init(&argc,&argv,NULL);

     /* Never touch the real settings. get_home_directory() keeps the first
      * value it finds, so this must come before all calls to the core. */
     home = g_dir_make_tmp("mhwaveedit-test-XXXXXX",NULL);
     g_assert_nonnull(home);
     g_setenv("HOME",home,TRUE);
     /* These would be used for temporary files */
     g_unsetenv("TEMP");
     g_unsetenv("TMP");

     /* The same settings as in the real program */
     setlocale(LC_NUMERIC,"POSIX");
     floating_point_check();
     inifile_init();
     chunk_filter_use_floating_tempfiles = TRUE;
     sample_convert_mode = CONVERT_MODE_NOOFFS;
     document_objects = list_object_new(FALSE);

     g_test_add_func("/chunk/edit",test_chunk_edit);
     g_test_add_func("/chunk/mix",test_chunk_mix);
     g_test_add_func("/chunk/mix-at-end",test_chunk_mix_at_end);
     g_test_add_func("/chunk/mix-tempfile",test_chunk_mix_tempfile);
     g_test_add_func("/chunk/channels",test_chunk_channels);
     g_test_add_func("/chunk/many-channels",test_chunk_many_channels);
     g_test_add_func("/chunk/sandwich",test_chunk_sandwich);
     g_test_add_func("/chunk/large",test_chunk_large);
     g_test_add_func("/chunk/peak-level",test_chunk_peak_level);
     g_test_add_func("/convert/pcm",test_convert_pcm);
     g_test_add_func("/convert/roundtrip",test_convert_roundtrip);
     g_test_add_func("/convert/clip-low",test_convert_clip_low);
     g_test_add_func("/convert/silence",test_convert_silence);
     g_test_add_func("/convert/float",test_convert_float);
     g_test_add_func("/document/large",test_document_large);
     g_test_add_func("/document/update",test_document_update);
     g_test_add_func("/document/update-empty",test_document_update_empty);
     g_test_add_func("/document/undo",test_document_undo);
     g_test_add_func("/document/update-select",test_document_update_select);
     g_test_add_func("/document/marks",test_document_marks);
     g_test_add_func("/document/selection",test_document_selection);
     g_test_add_func("/document/selection-cursor",
		     test_document_selection_cursor);
     g_test_add_func("/view-cache/empty",test_view_cache_empty);
     g_test_add_func("/view-cache/lines",test_view_cache_lines);
     g_test_add_func("/view-cache/long-columns",
		     test_view_cache_long_columns);
     g_test_add_func("/view-cache/no-width",test_view_cache_no_width);
     g_test_add_func("/view-cache/quality",test_view_cache_quality);
     g_test_add_func("/view-cache/read-error",test_view_cache_read_error);
     g_test_add_func("/view-cache/updated-columns",
		     test_view_cache_updated_columns);
     g_test_add_func("/wav/formats",test_wav);
     g_test_add_func("/wav/save-odd",test_wav_save_odd);
     g_test_add_func("/wav/overwrite",test_wav_overwrite);
     g_test_add_func("/wav/empty",test_wav_empty);
#ifdef HAVE_LIBSNDFILE
     g_test_add_func("/sndfile/empty",test_sndfile_empty);
     g_test_add_func("/sndfile/8-bit",test_sndfile_8bit);
     g_test_add_func("/sndfile/sds",test_sndfile_sds);
     g_test_add_func("/sndfile/choice",test_sndfile_choice);
     g_test_add_func("/sndfile/rate",test_sndfile_rate);
     g_test_add_func("/sndfile/short-paf",test_sndfile_short_paf);
     g_test_add_func("/sndfile/paf-end",test_sndfile_paf_end);
     g_test_add_func("/sndfile/clip",test_sndfile_clip);
     g_test_add_func("/sndfile/ogg",test_sndfile_ogg);
     g_test_add_func("/sndfile/short",test_sndfile_short);
     g_test_add_func("/sndfile/vbr",test_sndfile_vbr);
     g_test_add_func("/sndfile/no-length",test_sndfile_no_length);
#endif
     g_test_add_func("/chunk/read-error",test_read_error);
     g_test_add_func("/chunk/read-again",test_read_again);
     g_test_add_func("/efile/read-error",test_efile_read_error);
     g_test_add_func("/efile/other-charset",test_efile_other_charset);
     g_test_add_func("/efile/write-error",test_efile_write_error);
     g_test_add_func("/pipe/read-error",test_pipe_read_error);
     g_test_add_func("/convert/empty",test_convert_empty);
     g_test_add_func("/convert/default-method",test_convert_default_method);
     g_test_add_func("/convert/bad-rate",test_convert_bad_rate);
     g_test_add_func("/save/formats",test_save_formats);
     g_test_add_func("/save/failed",test_save_failed);
     g_test_add_func("/save/link",test_save_link);
#ifdef HAVE_LIBSNDFILE
     g_test_add_func("/save/sd2",test_save_sd2);
#endif
     g_test_add_func("/save/permissions",test_save_permissions);
     g_test_add_func("/save/shared",test_save_shared);
#ifdef __linux__
     g_test_add_func("/save/acl",test_save_acl);
#endif
     g_test_add_func("/wav/odd-chunks",test_wav_odd_chunks);
     g_test_add_func("/wav/bad-header",test_wav_bad_header);
     g_test_add_func("/tempfile/private",test_tempfile_private);
     g_test_add_func("/tempfile/replaced",test_tempfile_replaced);
     g_test_add_func("/tempfile/recover",test_tempfile_recover);
     g_test_add_func("/tempfile/many-channels",test_tempfile_many_channels);
     g_test_add_func("/tempfile/finish-error",test_tempfile_finish_error);
     g_test_add_func("/tempfile/disk-full",test_tempfile_disk_full);
     g_test_add_func("/tempfile/filter-finish-error",test_filter_finish_error);
     g_test_add_func("/tempfile/no-dir",test_tempfile_no_dir);
     g_test_add_func("/wav/small-in-memory",test_wav_small_in_memory);
     g_test_add_func("/time/get",test_get_time);
     g_test_add_func("/time/exact",test_get_time_exact);
     g_test_add_func("/time/scale-long",test_timescale_long);
     g_test_add_func("/time/scale-ntsc",test_timescale_ntsc);
     g_test_add_func("/time/parse",test_parse_time);
     g_test_add_func("/number/parse",test_parse_float);
     g_test_add_func("/time/parse-roundtrip",test_parse_time_roundtrip);
     g_test_add_func("/inifile/roundtrip",test_inifile);
     g_test_add_func("/inifile/formats",test_inifile_formats);
     g_test_add_func("/inifile/bad-format",test_inifile_bad_format);
     g_test_add_func("/inifile/bad-tempdir",test_inifile_bad_tempdir);
     g_test_add_func("/inifile/special-values",test_inifile_special_values);
     g_test_add_func("/inifile/old-file",test_inifile_old_file);
     g_test_add_func("/inifile/plain-file",test_inifile_plain_file);
     g_test_add_func("/inifile/private",test_inifile_private);
     g_test_add_func("/inifile/owner",test_inifile_owner);
     g_test_add_func("/inifile/failed",test_inifile_failed);
     g_test_add_func("/inifile/read-error",test_inifile_read_error);
     g_test_add_func("/rateconv/speed-one",test_rateconv_speed_one);
     g_test_add_func("/rateconv/last-sample",test_rateconv_last_sample);
     g_test_add_func("/rateconv/speed-at-end",test_rateconv_speed_at_end);
     g_test_add_func("/rateconv/constant-speed",test_rateconv_constant_speed);
     g_test_add_func("/rateconv/many-channels",test_rateconv_many_channels);
     g_test_add_func("/player/position",test_player_position);
     g_test_add_func("/player/speed",test_player_speed);
     g_test_add_func("/player/jump",test_player_jump);
     g_test_add_func("/player/stop-signal",test_player_stop_signal);
     g_test_add_func("/player/wrapped-range",test_player_wrapped_range);
     g_test_add_func("/player/play-again",test_player_play_again);
     g_test_add_func("/player/outside",test_player_outside);
     g_test_add_func("/player/edit-ahead",test_player_edit_ahead);
     g_test_add_func("/player/short-loop",test_player_short_loop);
     g_test_add_func("/player/selection-at-cursor",
		     test_player_selection_at_cursor);
     g_test_add_func("/player/smooth-speed",test_player_smooth_speed);
     g_test_add_func("/player/speed-history",test_player_speed_history);
     g_test_add_func("/player/long-time",test_player_long_time);
     g_test_add_func("/player/random",test_player_random);
     g_test_add_func("/position/drift",test_position_drift);
     g_test_add_func("/position/blocks",test_position_blocks);
     g_test_add_func("/position/split-block",test_position_split_block);
     g_test_add_func("/position/underrun",test_position_underrun);
     g_test_add_func("/position/interrupted",test_position_interrupted);
     g_test_add_func("/position/bad-answer",test_position_bad_answer);
     g_test_add_func("/position/end",test_position_end);
     g_test_add_func("/dummy/input-formats",test_dummy_input_formats);
     g_test_add_func("/dummy/delay",test_dummy_delay);
#ifdef HAVE_LIBSAMPLERATE
     g_test_add_func("/player/no-converter",test_player_no_converter);
#endif
     g_test_add_func("/util/float-format",test_float_format);
     g_test_add_func("/sox/first-effect",test_sox_first_effect);
     g_test_add_func("/sox/method-names",test_sox_method_names);
     r = g_test_run();

     inifile_quit();
     remove_private_directories();

     dir = g_build_filename(home,".mhwaveedit",NULL);
     config = g_build_filename(dir,"config",NULL);
     g_unlink(config);
     /* This fails if the tests have left temporary files */
     g_assert_no_errno(g_rmdir(dir));
     g_assert_no_errno(g_rmdir(home));
     g_free(config);
     g_free(dir);
     g_free(home);
     return r;
}
