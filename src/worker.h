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

/* Runs a long operation in another thread, while the main thread shows its
 * progress and its questions. There is at most one at a time. */

#ifndef WORKER_H_INCLUDED
#define WORKER_H_INCLUDED

#include <gio/gio.h>
#include "chunk.h"
#include "coreui.h"

/* Runs in the worker thread. Returns NULL on failure or if status_bar_progress 
 * returned TRUE. It must not read widgets or change the document. */
typedef Chunk *(*WorkerProc)(StatusBar *bar, gpointer user_data);

/* Gets the result in the main thread, or NULL if the operation failed or was 
 * cancelled. The caller has to sink it. */
typedef void (*WorkerDone)(Chunk *result, gpointer user_data);

/* Starts an operation and returns at once. The status bar (NULL in the tests) is in 
 * progress mode until done is called, which happens exactly once. done may start
 * the next operation. Only for the main thread, and not if worker_busy(). */
void worker_run(StatusBar *bar, WorkerProc proc, WorkerDone done, 
		gpointer user_data);

/* TRUE until done is called. Only for the main thread. */
gboolean worker_busy(void);

/* Cancels the operation that uses the status bar, if there is one. The result is
 * dropped even if it's ready. Only for the main thread. */
void worker_cancel(StatusBar *bar);

/* The same, but also closes the questions of the operation, which get the answer
 * MR_CANCEL. For a window that is gone. */
void worker_close(StatusBar *bar);

/* Call this after worker_run if worker_quit must wait for the operation instead of
 * cancelling it */
void worker_keep(void);

/* Cancels any operation, closes its questions and waits until done has run. For the
 * end of the program. */
void worker_quit(void);

/* TRUE after worker_quit was called. Don't start the next operation then. */
gboolean worker_quitting(void);

/* TRUE in the worker thread */
gboolean worker_is_current(void);

/* TRUE if the operation was cancelled. Only for the worker thread. */
gboolean worker_cancelled(void);

/* Shows a question. This always runs in the main thread, and must return at once.
 * When there is an answer, worker_answer(answer,question) must be called in the
 * main thread, exactly once. It must be called soon if the cancellable (can be 
 * NULL) is cancelled. user_data is only valid until then. */
typedef void (*WorkerAsk)(gpointer question, GCancellable *cancellable,
			  gpointer user_data);
void worker_answer(int answer, gpointer question);

/* Waits for the answer to a question and returns it, or MR_CANCEL after
 * worker_close. The main thread can use this too. It runs the main loop meanwhile. */
int worker_ask(WorkerAsk ask, gpointer user_data);

#endif
