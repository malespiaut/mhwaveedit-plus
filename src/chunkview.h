/*
 * Copyright (C) 2002 2003 2004, Magnus Hjorth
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


/* ChunkView is a graphical component that gives a view of the data inside a 
 * chunk object. 
 */

#ifndef CHUNKVIEW_H_INCLUDED
#define CHUNKVIEW_H_INCLUDED

#include <gtk/gtk.h>
#include "chunk.h"
#include "document.h"
#include "viewcache.h"

#define CHUNKVIEW(obj) G_TYPE_CHECK_INSTANCE_CAST (obj, chunk_view_get_type(), ChunkView)
#define CHUNKVIEW_CLASS(klass) G_TYPE_CHECK_CLASS_CAST(klass,chunk_view_get_type(),ChunkViewClass)
#define IS_CHUNKVIEW(obj) G_TYPE_CHECK_INSTANCE_TYPE (obj,chunk_view_get_type())


typedef struct _ChunkView {

     /* PRIVATE MEMBERS - Keep out! */

     GtkWidget parent;

     ViewCache *cache;
     /* The waveform is drawn on tiles, which move when the view scrolls. */
     struct _Tile *tiles;
     guint ntiles;
     int last_redraw_time,need_redraw_left,need_redraw_right;
     guint update_source;       /* Exists while the cache needs updates */
     guint resize_source;       /* Will emit the resized signal */
     int last_width;

     gfloat scale_factor; /* Vertical scaling factor (default: 1.0) */

     GtkGesture *drag;          /* Dragging a selection, or NULL */
     gboolean described_playing; /* What screen readers know */
     off_t dragstart,dragend;
     gdouble drag_x;            /* Last position of the pointer */
     gboolean autoscroll;
     gpointer autoscroll_source;
     gfloat autoscroll_amount;
     gint64 autoscroll_start;
     gdouble mouse_x;           /* A scroll event has no position */

     /* READ-ONLY PUBLIC MEMBERS */
     /* To change these, use the public functions below. */

     Document *doc;
     gboolean timescale;        /* Time scale visible flag */
     gboolean show_bufpos;

} ChunkView;

typedef struct _ChunkViewClass {
     GtkWidgetClass parent_class;

     /* SIGNALS */

     /* Emitted when the user double-clicked somewhere in the view */
     /* The off_t pointer is because off_t values aren't directly supported by
      * the GTK type system */
     void (*double_click)(ChunkView *view, off_t *sample);

     /* There is also a "resized" signal, emitted after the width has changed */

} ChunkViewClass;

GType chunk_view_get_type(void);


void chunk_view_set_document(ChunkView *cv, Document *d);


/* Selects whether a time scale should be drawn at the bottom of the view. */
void chunk_view_set_timescale(ChunkView *cv, gboolean scale_visible);


/* Starts updating the cache when the program is idle, until it is complete. The view
 * does this by itself, but during an operation the updates stop, so call this
 * afterwards. */

void chunk_view_queue_update(ChunkView *cv);

void chunk_view_force_repaint(ChunkView *cv);

/* Reads the file again, after a change of the quality settings */
void chunk_view_reload(ChunkView *cv);

void chunk_view_set_scale(ChunkView *cv, gfloat scale);

#endif
