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

#include <config.h>

#include "worker.h"
#include "gettext.h"

struct operation {
     StatusBar *bar;
     WorkerProc proc;
     WorkerDone done;
     gpointer user_data;
     GCancellable *cancellable;
     /* Closes the questions */
     GCancellable *closed;
     gboolean use_gtk;
     gboolean keep;
};

/* Only the main thread uses these */
static struct operation *current = NULL;
static gboolean quitting = FALSE;

static _Thread_local struct operation *own_operation = NULL;

/* Protects the answers to questions */
static GMutex mutex;
static GCond answered;

static void run_proc(GTask *task, gpointer source, gpointer task_data,
		     GCancellable *cancellable)
{
     struct operation *op = g_task_get_task_data(task);
     Chunk *r;
     own_operation = op;
     um_use_gtk = op->use_gtk;
     r = op->proc(op->bar,op->user_data);
     /* GLib uses the thread again */
     um_use_gtk = FALSE;
     own_operation = NULL;
     g_task_return_pointer(task,r,NULL);
}

static void finished(GObject *source, GAsyncResult *res, gpointer user_data)
{
     struct operation *op = user_data;
     Chunk *r = g_task_propagate_pointer(G_TASK(res),NULL);
     gboolean cancelled = g_cancellable_is_cancelled(op->cancellable);
     /* It can be too late for the worker to notice */
     if (r != NULL && cancelled) {
	  object_sink(r);
	  r = NULL;
     }
     current = NULL;
     status_bar_end_progress(op->bar);
     /* If it failed, there is a message. It can also have changed nothing.
      * document_save announces the result itself. */
     if (op->bar != NULL && !op->keep && (cancelled || r != NULL))
	  status_bar_announce(op->bar,cancelled ? _("Canceled") : _("Finished"));
     op->done(r,op->user_data);
     if (op->bar != NULL) g_object_unref(op->bar);
     g_object_unref(op->cancellable);
     g_object_unref(op->closed);
     g_free(op);
}

void worker_run(StatusBar *bar, WorkerProc proc, WorkerDone done, 
		gpointer user_data)
{
     struct operation *op = g_new(struct operation,1);
     GTask *task;
     g_assert(current == NULL && own_operation == NULL);
     op->bar = bar != NULL ? g_object_ref(bar) : NULL;
     op->proc = proc;
     op->done = done;
     op->user_data = user_data;
     op->cancellable = g_cancellable_new();
     op->closed = g_cancellable_new();
     op->use_gtk = um_use_gtk;
     op->keep = FALSE;
     current = op;
     if (quitting) worker_close(bar);
     /* Blocks the window. The operation sets the length and the description. */
     status_bar_begin_progress(bar,1,NULL);
     task = g_task_new(NULL,NULL,finished,op);
     g_task_set_static_name(task,"worker");
     g_task_set_task_data(task,op,NULL);
     g_task_run_in_thread(task,run_proc);
     g_object_unref(task);
}

gboolean worker_busy(void)
{
     return current != NULL;
}

void worker_cancel(StatusBar *bar)
{
     if (current != NULL && current->bar == bar) 
	  g_cancellable_cancel(current->cancellable);
}

void worker_close(StatusBar *bar)
{
     if (current == NULL || current->bar != bar) return;
     g_cancellable_cancel(current->cancellable);
     g_cancellable_cancel(current->closed);
}

void worker_keep(void)
{
     current->keep = TRUE;
}

void worker_quit(void)
{
     quitting = TRUE;
     /* The main loop has ended, so this is not a nested one */
     while (current != NULL) {
	  if (current->keep) g_cancellable_cancel(current->closed);
	  else worker_close(current->bar);
	  g_main_context_iteration(NULL,TRUE);
     }
}

gboolean worker_quitting(void)
{
     return quitting;
}

gboolean worker_is_current(void)
{
     return own_operation != NULL;
}

gboolean worker_cancelled(void)
{
     return g_cancellable_is_cancelled(own_operation->cancellable);
}

struct question {
     WorkerAsk ask;
     gpointer user_data;
     gboolean has_answer;
     int answer;
};

static gboolean show_question(gpointer user_data)
{
     struct question *q = user_data;
     if (g_cancellable_is_cancelled(current->closed))
	  worker_answer(MR_CANCEL,q);
     else
	  q->ask(q,current->closed,q->user_data);
     return G_SOURCE_REMOVE;
}

void worker_answer(int answer, gpointer question)
{
     struct question *q = question;
     g_mutex_lock(&mutex);
     q->answer = answer;
     q->has_answer = TRUE;
     g_cond_signal(&answered);
     g_mutex_unlock(&mutex);
}

int worker_ask(WorkerAsk ask, gpointer user_data)
{
     struct question q = { ask, user_data };
     g_assert(worker_is_current());
     g_idle_add_full(G_PRIORITY_DEFAULT,show_question,&q,NULL);
     g_mutex_lock(&mutex);
     while (!q.has_answer) g_cond_wait(&answered,&mutex);
     g_mutex_unlock(&mutex);
     return q.answer;
}
