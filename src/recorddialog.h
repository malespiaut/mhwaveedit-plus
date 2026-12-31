/*
 * Copyright (C) 2002 2003 2004 2009, Magnus Hjorth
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


#ifndef RECORDDIALOG_H_INCLUDED
#define RECORDDIALOG_H_INCLUDED

#include <adwaita.h>
#include "chunk.h"
#include "datasource.h"
#include "vu_meter.h"
#include "ringbuf.h"
#include "tempfile.h"
#include "recordformatcombo.h"

#define RECORD_DIALOG(obj) G_TYPE_CHECK_INSTANCE_CAST(obj, record_dialog_get_type(), RecordDialog)
#define RECORD_DIALOG_CLASS(klass) G_TYPE_CHECK_CLASS_CAST(klass,record_dialog_get_type(),RecordDialogClass)
#define IS_RECORD_DIALOG(obj) G_TYPE_CHECK_INSTANCE_TYPE(obj, record_dialog_get_type())


/* Gets the recording, or NULL if there is none or the user discarded it. overrun_locs has the byte 
 * positions of the first 10 overruns. */
typedef void (*RecordingDone)(Chunk *chunk, int noverruns, off_t *overrun_locs,
			      gpointer user_data);

struct record_channel {
     VuMeter *meter;
     GtkLabel *peak_label,*maxpeak_label,*rms_label,*clip_label;
     float maxpeak;
     int clipping; /* The worst until now. 0 none, 1 mild, 2 heavy */
};

typedef struct {

     AdwWindow window;

     RecordFormatCombo *format_combo;
     GtkLabel *status_label,*time_label,*info_label,*overruns_label;
     GtkWidget *record_button,*finish_button;
     AdwButtonContent *record_content;
     AdwPreferencesPage *page;
     GtkWidget *levels;
     AdwBin *meters;
     AdwExpanderRow *limit_row;
     AdwEntryRow *limit_entry;

     Dataformat *current_format;
     ListObject *driver_presets;
     gboolean limit_record;
     gdouble limit_seconds;
     struct record_channel *channels;

     TempFile *tf;
     gboolean paused;
     gboolean discard; /* The user doesn't want the recording */
     off_t written_bytes;
     off_t shown_seconds; /* In the title */
     gint64 describe_time; /* The next time for the levels in screen readers */
     off_t limit_bytes;
     Ringbuf *databuf;
     guint32 analysis_bytes;
     guint32 analysis_samples;
     gchar *analysis_buf;
     sample_t *analysis_sbuf;
     guint overruns_before_start, overruns;
     off_t overrun_locs[10];
     gboolean stopping;
     RecordingDone done;
     gpointer user_data;
} RecordDialog;

typedef struct {
     AdwWindowClass wc;
} RecordDialogClass;

GType record_dialog_get_type(void);

/* Returns at once. Calls done exactly once, after the window was closed. If the 
 * window is already open, there is no second one and done gets NULL. */
void record_dialog_open(RecordingDone done, gpointer user_data);

/* Called when the window has been closed */
void record_dialog_finish(RecordDialog *rd);

/* Closes the window, if it is open */
void record_dialog_close(void);

#endif
