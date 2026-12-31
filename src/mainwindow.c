/*
 * Copyright (C) 2002 2003 2004 2005 2006 2007 2008 2009 2010, Magnus Hjorth
 * Copyright (C) 2011 2012 2013 2018, Magnus Hjorth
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

#include <string.h>
#include <math.h>
#include <sys/time.h>
#include <adwaita.h>
#ifdef HAVE_GTK_X11
#include <gdk/x11/gdkx.h>
#include <X11/Xatom.h>
#endif
#include "gtkfiles.h"
#include "filetypes.h"
#include "chunkview.h"
#include "mainwindow.h"
#include "recorddialog.h"
#include "configdialog.h"
#include "gotodialog.h"
#include "chunk.h"
#include "um.h"
#include "main.h"
#include "inifile.h"
#include "player.h"
#include "sound.h"
#include "effectbrowser.h"
#include "soxdialog.h"
#include "help.h"
#include "ladspadialog.h"
#include "gettext.h"
#include "commands.h"
#include "worker.h"

/* #define SHOW_DEBUG_MENU */

#ifdef FIXED_DATE
#define BUILD_DATE FIXED_DATE
#else
#define BUILD_DATE __DATE__
#endif

#ifdef FIXED_TIME
#define BUILD_TIME FIXED_TIME
#else
#define BUILD_TIME __TIME__
#endif

ListObject *mainwindow_objects = NULL;
/* The open Preferences dialog or NULL */
static AdwDialog *preferences = NULL;

static gboolean window_geometry_stack_inited = FALSE;
static GSList *window_geometry_stack = NULL;
static GList *recent_filenames = NULL;
static GMenu *recent_menu = NULL; /* Shared by all windows */
G_DEFINE_TYPE(Mainwindow,mainwindow,ADW_TYPE_APPLICATION_WINDOW)

static Chunk *clipboard = NULL;
gboolean autoplay_mark_flag = FALSE;
gboolean varispeed_reset_flag = FALSE;
gboolean status_bar_roll_cursor = TRUE;

static Mainwindow *mainwindow_set_document(Mainwindow *w, Document *doc,
					   gchar *filename);
static void mainwindow_view_changed(Document *d, gpointer user_data);
static void mainwindow_selection_changed(Document *d, gpointer user_data);
static void mainwindow_cursor_changed(Document *d, gboolean rolling, 
				      gpointer user_data);
static void mainwindow_state_changed(Document *d, gpointer user_data);



static void load_recent(void)
{
     guint i;
     gchar *c,*d;
     g_assert(recent_filenames == NULL);
     for (i=1; ; i++) {
	  c = g_strdup_printf("recentFile%d",i);
	  d = inifile_get(c,NULL);
	  g_free(c);
	  if (d == NULL) break;
	  recent_filenames = g_list_append(recent_filenames, g_strdup(d));
     }
}

static void save_recent(void)
{
     guint i,j;
     GList *l;
     gchar *c;
     j = inifile_get_guint32("recentFiles",4);
     if (j > MAINWINDOW_RECENT_MAX) j=4;
     for (i=1,l=recent_filenames; i<=j && l!=NULL; i++,l=l->next) {
	  c = g_strdup_printf("recentFile%d",i);
	  inifile_set(c,l->data);
	  g_free(c);
     }
}

static void update_recent_menu(void)
{
     guint i,j;
     GList *l;
     gchar *d,**v;
     GMenuItem *item;
     j = inifile_get_guint32("recentFiles",4);
     if (j > MAINWINDOW_RECENT_MAX) j=4;
     g_menu_remove_all(recent_menu);
     for (i=0,l=recent_filenames; i<j && l!=NULL; i++,l=l->next) {
	  d = g_filename_display_name(namepart(l->data));
	  /* An underscore would mark the next letter as mnemonic */
	  v = g_strsplit(d,"_",0);
	  g_free(d);
	  d = g_strjoinv("__",v);
	  g_strfreev(v);
	  item = g_menu_item_new(d,NULL);
	  g_free(d);
	  g_menu_item_set_action_and_target(item,"win.open-recent","i",i);
	  g_menu_append_item(recent_menu,item);
	  g_object_unref(item);
     }
     /* There is no such action, so it is insensitive */
     if (i == 0) g_menu_append(recent_menu,_("No Recent Files"),"win.none");
}

static void recent_file(gchar *filename)
{
     GList *l = recent_filenames;
     /* Remove other reference to this file, if it exists */
     while (l!=NULL) {
	  if (!strcmp((gchar *)l->data,filename)) {
	       recent_filenames = g_list_remove_link(recent_filenames,l);
	       g_free(l->data);
	       g_list_free_1(l);
	       break;
	  } else
	       l = l->next;
     }
     /* Put file at top */
     recent_filenames = g_list_prepend(recent_filenames,g_strdup(filename));
     update_recent_menu();
     save_recent();
}

static void update_actions(Mainwindow *w);

/* Until the window is no longer modal. GtkWindowControls must not see it, because it
 * hides most buttons of a modal window and the rest would jump. */
static void block_other_windows(Mainwindow *w)
{
     guint notify = g_signal_lookup("notify",G_TYPE_OBJECT);
     g_signal_handlers_block_matched(w,G_SIGNAL_MATCH_ID,notify,0,NULL,NULL,NULL);
     gtk_window_set_modal(GTK_WINDOW(w),TRUE);
     g_signal_handlers_unblock_matched(w,G_SIGNAL_MATCH_ID,notify,0,NULL,NULL,
				       NULL);
}

/* The operation may be short. The buttons become insensitive when the progress row 
 * appears (see update_actions), but the commands don't work from now on. */
static void procstart(StatusBar *bar, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     w->sensitive = FALSE;
     gtk_widget_set_sensitive(GTK_WIDGET(w->view),FALSE);
     gtk_window_present(GTK_WINDOW(w));
     block_other_windows(w);
}

static void queue_view_update(Mainwindow *w)
{
     chunk_view_queue_update(w->view);
}

static void procend(StatusBar *bar, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     w->sensitive = TRUE;
     gtk_widget_set_sensitive(GTK_WIDGET(w->view),TRUE);
     list_object_foreach(mainwindow_objects,(GFunc)queue_view_update,NULL);
     gtk_window_set_modal(GTK_WINDOW(w),FALSE);
}

static gchar *format_name(Dataformat *f)
{
     if (f->type == DATAFORMAT_FLOAT) 
	  return g_strdup_printf(_("%d-bit float"),f->samplesize*8);
     return g_strdup_printf(_("%d-bit"),f->packing != 0 ? 24 : f->samplesize*8);
}

static void fix_title(Mainwindow *w)
{
     Document *d = w->doc;
     g_autofree gchar *title = NULL, *subtitle = NULL, *tip = NULL, *c = NULL;
     if (d != NULL) {
	  title = g_strconcat(document_is_unsaved(d) ? "• " : "",d->titlename,
			      NULL);
	  c = format_name(&d->chunk->format);
	  subtitle = g_strdup_printf("%g kHz · %s · %s",
				     d->chunk->format.samplerate/1000.0,
				     channel_format_name(d->chunk->format.channels),
				     c);
	  tip = g_strdup_printf(_("%s\nLength: %s"),d->titlename,
				chunk_get_time(d->chunk,d->chunk->length,NULL));
     } else
	  title = g_strdup("mhWaveEdit");
     gtk_window_set_title(GTK_WINDOW(w),title);
     adw_window_title_set_title(w->title,title);
     adw_window_title_set_subtitle(w->title,subtitle ? subtitle : "");
     gtk_widget_set_tooltip_text(GTK_WIDGET(w->title),tip);
}

/* Makes the label at least as wide as this text, if that fits in a narrow window */
static void reserve_width(GtkLabel *label, const gchar *text)
{
     int i;
     gtk_label_set_text(label,text);
     gtk_widget_measure(GTK_WIDGET(label),GTK_ORIENTATION_HORIZONTAL,-1,NULL,
			&i,NULL,NULL);
     gtk_widget_set_size_request(GTK_WIDGET(label),MIN(i,300),-1);
}

static void set_range_text(GtkLabel *label, const gchar *format, Document *d, 
			   off_t a, off_t b, gboolean reserve)
{
     gchar x[64],y[64],*c;
     guint32 rate = d->chunk->format.samplerate;
     off_t max = d->chunk->length;
     c = g_strdup_printf(format,get_time(rate,a,max,x,default_time_mode),
			 get_time(rate,b,max,y,default_time_mode));
     if (reserve) reserve_width(label,c);
     else gtk_label_set_text(label,c);
     g_free(c);
}

/* Shows the cursor position, the selection and the view below the waveform. Playback
 * also changes what the user can do. */
static void update_desc(Mainwindow *w)
{
     Document *d = w->doc;
     gboolean rolling;
     gchar buf[64];
     guint32 rate;
     off_t max;
     if (d == NULL) return;
     rate = d->chunk->format.samplerate;
     max = d->chunk->length;
     rolling = playing_document == d;

     /* The buttons between the texts must not move, so the texts keep their widths
      * until there are longer times to show */
     if (max > w->shown_max) {
	  gtk_widget_set_size_request(GTK_WIDGET(w->cursor_label),-1,-1);
	  gtk_widget_set_size_request(GTK_WIDGET(w->sel_label),-1,-1);
	  gtk_widget_set_size_request(GTK_WIDGET(w->view_label),-1,-1);
	  reserve_width(w->cursor_label,_("Running"));
	  reserve_width(w->cursor_label,
			get_time(rate,max,max,buf,default_time_mode));
	  set_range_text(w->sel_label,_("Selection %s + %s"),d,max,max,TRUE);
	  set_range_text(w->view_label,_("View %s – %s"),d,max,max,TRUE);
	  w->shown_max = max;
	  w->shown_cursor = -(off_t)rate; /* Show the cursor again below */
     }

     set_range_text(w->view_label,_("View %s – %s"),d,d->viewstart,d->viewend,
		    FALSE);
     if (d->selstart != d->selend)
	  set_range_text(w->sel_label,_("Selection %s + %s"),d,d->selstart,
			 d->selend-d->selstart,FALSE);
     else
	  gtk_label_set_text(w->sel_label,_("No Selection"));

     /* 20 times per second is enough during playback */
     if (rolling && w->shown_rolling && d->cursorpos >= w->shown_cursor &&
	 d->cursorpos <= w->shown_cursor+rate/20) return;
     if (rolling && !status_bar_roll_cursor)
	  gtk_label_set_text(w->cursor_label,_("Running"));
     else
	  gtk_label_set_text(w->cursor_label,get_time(rate,d->cursorpos,max,buf,
						      default_time_mode));
     w->shown_cursor = d->cursorpos;
     if (w->shown_rolling != rolling) {
	  w->shown_rolling = rolling;
	  update_actions(w);
     }
}

struct open {
     Mainwindow *w;
     gboolean log;
     DocumentLoaded done;
     gpointer user_data;
};

static void opened(Document *d, gpointer user_data)
{
     struct open *o = user_data;
     if (d != NULL) {
	  mainwindow_set_document(o->w,d,d->filename);
	  if (o->log) {
	       inifile_set("lastOpenFile",d->filename);
	       recent_file(d->filename);
	  }
     }
     if (o->done != NULL) o->done(d,o->user_data);
     g_object_unref(o->w);
     g_free(o);
}

/* Returns at once. done (can be NULL) is called at the end. */
static void mainwindow_open(Mainwindow *w, gchar *filename, gboolean log,
			    DocumentLoaded done, gpointer user_data)
{
     struct open *o = g_new(struct open,1);
     *o = (struct open){ g_object_ref(w), log, done, user_data };
     document_load(filename,w->statusbar,opened,o);
}

/* The data of a command that waits for the answer to a dialog. The dialogs block 
 * the windows, but it doesn't rely on that. */
struct question {
     Mainwindow *w;
     GCancellable *cancellable;
     Document *doc; /* NULL if it is gone */
     Chunk *chunk; /* The audio when the dialog was opened. Can be NULL. */
     gchar *title,*filename;
     gboolean selection; /* Save only the selection */
     GtkWidget *typesel,*usedef;
     gint type_id;
     gboolean use_defs;
     off_t cursorpos;
     void (*done)(Mainwindow *w); /* Not called on failure. Can be NULL. */
};

/* A new question closes the previous one of the window, if it is still open. 
 * GTK doesn't tell us if the dialog of the desktop can't be shown. */
static struct question *question_new(Mainwindow *w)
{
     struct question *q = g_new0(struct question,1);
     g_cancellable_cancel(w->cancellable);
     g_clear_object(&w->cancellable);
     w->cancellable = g_cancellable_new();
     q->w = g_object_ref(w);
     q->cancellable = g_object_ref(w->cancellable);
     if (w->doc != NULL) {
	  g_set_weak_pointer(&q->doc,w->doc);
	  g_set_weak_pointer(&q->chunk,w->doc->chunk);
	  q->cursorpos = w->doc->cursorpos;
     }
     q->type_id = -1;
     q->use_defs = TRUE;
     return q;
}

static void question_free(struct question *q)
{
     g_clear_weak_pointer(&q->doc);
     g_clear_weak_pointer(&q->chunk);
     g_free(q->title);
     g_free(q->filename);
     g_clear_object(&q->typesel);
     g_clear_object(&q->usedef);
     g_object_unref(q->cancellable);
     g_object_unref(q->w);
     g_free(q);
}

/* Returns FALSE if the file was closed or an operation runs in the window */
static gboolean question_valid(struct question *q)
{
     return q->doc != NULL && q->w->doc == q->doc && q->w->sensitive;
}

static void show_saved(Mainwindow *w, gchar *filename)
{
     gchar *name = display_filename(namepart(filename));
     gchar *c = g_strdup_printf(_("Saved %s"),name);
     AdwToast *toast = adw_toast_new(c);
     adw_toast_set_use_markup(toast,FALSE);
     adw_toast_overlay_add_toast(w->toasts,toast);
     g_free(c);
     g_free(name);
}

static void file_saved(gboolean failed, gpointer user_data)
{
     struct question *q = user_data;
     Mainwindow *w = g_object_ref(q->w);
     void (*done)(Mainwindow *w) = failed ? NULL : q->done;
     if (!failed) {
	  inifile_set("lastSaveFile",q->filename);
	  if (!q->selection) recent_file(q->filename);
	  /* Otherwise the window is about to close */
	  if (done == NULL) show_saved(w,q->filename);
     }
     question_free(q);
     if (done != NULL) done(w);
     g_object_unref(w);
}

static void save_file(struct question *q)
{
     if (question_valid(q)) 
	  document_save(q->doc,q->selection,q->filename,q->type_id,q->use_defs,
			file_saved,q);
     else
	  question_free(q);
}

static void ask_save_filename(struct question *q, gchar *filename);

static void overwrite_answered(int answer, gpointer user_data)
{
     struct question *q = user_data;
     if (answer == MR_YES) 
	  save_file(q);
     else if (g_cancellable_is_cancelled(q->cancellable))
	  question_free(q);
     else
	  ask_save_filename(q,q->filename);
}

static void save_filename_answered(gchar *filename, gpointer user_data)
{
     struct question *q = user_data;
     gchar *ext = q->type_id >= 0 ? fileformat_extension(q->type_id) : NULL;
     if (filename == NULL) {
	  question_free(q);
	  return;
     }
     g_free(q->filename);
     if (ext == NULL || strchr(namepart(filename),'.') != NULL ||
	 file_exists(filename)) {
	  /* The file dialog has asked about overwriting */
	  q->filename = g_strdup(filename);
	  save_file(q);
	  return;
     }
     q->filename = g_strconcat(filename,ext,NULL);
     if (file_exists(q->filename))
	  ask_user(GTK_WINDOW(q->w),UM_YESNOCANCEL,NULL,
		   _("File already exists. Overwrite?"),NULL,q->cancellable,
		   overwrite_answered,q);
     else
	  save_file(q);
}

/* filename is the suggested name or folder and can be NULL */
static void ask_save_filename(struct question *q, gchar *filename)
{
     get_filename(GTK_WINDOW(q->w),filename,q->title,TRUE,q->cancellable,
		  save_filename_answered,q);
}

/* Suggests the current name in the folder that was last used */
static gchar *suggest_filename(struct question *q)
{
     gchar *name = q->selection ? NULL : q->doc->filename;
     gchar *lsf,*ext,*c,*d;

     /* Get the lastSaveFile entry */
     lsf = inifile_get("lastSaveFile",NULL);
     /* If we didn't have a lastSaveFile entry, assume we want to
	save into the same directory as we loaded from. */
     if (lsf == NULL) lsf = inifile_get("lastOpenFile",NULL);
     c = lsf != NULL ? strrchr(lsf,'/') : NULL;
     if (c != NULL)
	  c = g_strdup_printf("%.*s/%s",(int)(c-lsf),lsf,
			      name != NULL ? namepart(name) : "");
     else
	  c = g_strdup(name);
     if (name == NULL || q->type_id < 0) return c;
     
     /* Use the extension of the chosen format */
     ext = fileformat_extension(q->type_id);
     d = strrchr(namepart(c),'.');
     if (d != NULL && d != namepart(c)) *d = 0;
     d = g_strconcat(c,ext,NULL);
     g_free(c);
     return d;
}

static void format_answered(int answer, gpointer user_data)
{
     struct question *q = user_data;
     gchar *c;
     if (answer != MR_OK || !question_valid(q)) {
	  question_free(q);
	  return;
     }
     q->type_id = combo_selected_index(COMBO(q->typesel)) - 1;
     q->use_defs = gtk_check_button_get_active(GTK_CHECK_BUTTON(q->usedef));
     c = suggest_filename(q);
     ask_save_filename(q,c);
     g_free(c);
}

static void typesel_changed(Combo *obj, GtkWidget *user_data)
{
     int i;
     i = combo_selected_index(obj);
     if (i == 0 || fileformat_has_options(i-1))
	  gtk_widget_set_sensitive(user_data,TRUE);
     else {
	  gtk_check_button_set_active(GTK_CHECK_BUTTON(user_data),TRUE);
	  gtk_widget_set_sensitive(user_data,FALSE);
     }
}

/* The file dialog has no place for this. It comes first, so that the file dialog
 * suggests the right extension and asks about overwriting the right file. */
static void ask_format(struct question *q)
{
     GtkWidget *b,*b1,*w;
     GList *l;
     gint i;
     gchar *c;

     q->usedef = gtk_check_button_new_with_label(_("Use default settings"));
     g_object_ref_sink(q->usedef);
     gtk_check_button_set_active(GTK_CHECK_BUTTON(q->usedef),TRUE);
     q->typesel = g_object_ref_sink(combo_new());
     l = g_list_append(NULL,g_strdup(_("Auto-detect from extension")));
     for (i=0; (c = fileformat_name(i)) != NULL; i++)
	  l = g_list_append(l,g_strdup_printf("%s (%s)",c,
					      fileformat_extension(i)));
     combo_set_items(COMBO(q->typesel),l,0);
     g_list_free_full(l,g_free);
     g_signal_connect(q->typesel,"selection-changed",
		      G_CALLBACK(typesel_changed),q->usedef);

     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
     b1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     w = gtk_label_new(_("File type: "));
     gtk_box_append(GTK_BOX(b1),w);
     gtk_widget_set_hexpand(q->typesel,TRUE);
     gtk_box_append(GTK_BOX(b1),q->typesel);
     gtk_box_append(GTK_BOX(b),b1);
     gtk_box_append(GTK_BOX(b),q->usedef);
     ask_user(GTK_WINDOW(q->w),UM_OKCANCEL,q->title,NULL,b,q->cancellable,
	      format_answered,q);
}

static void unchanged_answered(int answer, gpointer user_data)
{
     struct question *q = user_data;
     if (answer != MR_OK)
	  question_free(q);
     else if (q->filename != NULL)
	  save_file(q);
     else
	  ask_format(q);
}

/* Asks for the name if filename is NULL. Calls done after the file was saved. */
static void mainwindow_save(Mainwindow *w, gchar *filename, 
			    void (*done)(Mainwindow *w))
{
     struct question *q = question_new(w);
     q->title = g_strdup(_("Save File"));
     q->filename = g_strdup(filename);
     q->done = done;
     if (!document_can_undo(w->doc) && w->doc->filename != NULL)
	  ask_user(GTK_WINDOW(w),UM_OKCANCEL,NULL,
		   _("The file has not changed since last save. Press OK"
		     " if you want to save it anyway?"),NULL,w->cancellable,
		   unchanged_answered,q);
     else
	  unchanged_answered(MR_OK,q);
}

static gboolean has_changes(Mainwindow *w)
{
     return w->doc != NULL && document_is_unsaved(w->doc);
}

static void change_check(Mainwindow *w, void (*done)(Mainwindow *w));

static void changes_answered(int answer, gpointer user_data)
{
     struct question *q = user_data;
     Mainwindow *w = q->w;
     if (answer == MR_CANCEL || !question_valid(q)) {
	  question_free(q);
	  return;
     }
     g_object_ref(w);
     if (answer == MR_YES)
	  mainwindow_save(w,w->doc->filename,q->done);
     else if (q->chunk != w->doc->chunk)
	  /* This No wasn't about the latest change */
	  change_check(w,q->done);
     else {
	  g_set_weak_pointer(&w->discarded,q->chunk);
	  q->done(w);
     }
     question_free(q);
     g_object_unref(w);
}

/* Calls done if there are no unsaved changes, or after the user has saved or 
 * discarded them. It isn't called if the user cancels or saving fails. */
static void change_check(Mainwindow *w, void (*done)(Mainwindow *w))
{
     struct question *q;
     gchar *c;
     if (!has_changes(w)) {
	  done(w);
	  return;
     }
     q = question_new(w);
     q->done = done;
     c = g_strdup_printf( _("Save changes to %s?"),
			  w->doc->titlename );
     ask_user(GTK_WINDOW(w),UM_YESNOCANCEL,NULL,c,NULL,w->cancellable,
	      changes_answered,q);
     g_free(c);
}

static void mainwindow_dispose(GObject *obj)
{
     gtk_widget_dispose_template(GTK_WIDGET(obj),mainwindow_get_type());
     G_OBJECT_CLASS(mainwindow_parent_class)->dispose(obj);
     g_clear_weak_pointer(&MAINWINDOW(obj)->discarded);
     g_clear_object(&MAINWINDOW(obj)->cancellable);
}

static void release_document(Mainwindow *w)
{
     list_object_remove(mainwindow_objects,w);
     if (w->doc == NULL) return;
     chunk_view_set_document(w->view,NULL);
     g_signal_handlers_disconnect_by_data(w->doc,w);
     g_object_unref(w->doc);
     w->doc = NULL;
     w->shown_max = -1;
}

/* This can't wait for dispose, which comes too late if something else still has a
 * reference to the window */
void mainwindow_removed(GtkApplication *app, GtkWindow *window)
{
     if (IS_RECORD_DIALOG(window))
	  record_dialog_finish(RECORD_DIALOG(window)); /* Can open a window */
     else {
	  g_cancellable_cancel(MAINWINDOW(window)->cancellable);
	  worker_close(MAINWINDOW(window)->statusbar);
	  release_document(MAINWINDOW(window));
     }
     if (gtk_application_get_windows(app) == NULL) {
	  if (clipboard) g_object_unref(clipboard);
	  clipboard = NULL;
	  geometry_stack_save_to_inifile("windowGeometry",
					 window_geometry_stack);
	  effect_browser_shutdown();
	  /* The user can still see an error now */
	  inifile_save_changes();
	  quit_after_messages();
     }
}

static void close_window(Mainwindow *w)
{
     if (playing_document == w->doc) player_stop();
     geometry_stack_push(GTK_WINDOW(w),NULL,&window_geometry_stack);
     gtk_window_destroy(GTK_WINDOW(w));
}

void mainwindow_close_all(GtkApplication *app)
{
     GList *l;
     while ((l = gtk_application_get_windows(app)) != NULL)
	  close_window(MAINWINDOW(l->data));
}

static gboolean mainwindow_close_request(GtkWindow *window)
{
     Mainwindow *w = MAINWINDOW ( window );
     /* The running operation uses the document and the status bar, which shows
      * how to cancel it. */
     if (!w->sensitive)
	  gtk_widget_error_bell(GTK_WIDGET(w));
     else
	  change_check(w,close_window);
     return TRUE;
}

static void mainwindow_toggle_mark(Mainwindow *w, gchar *label)
{
     off_t u;
     u = document_get_mark(w->doc,label);
     if (u == w->doc->cursorpos) 
	  document_set_mark(w->doc,label,DOCUMENT_BAD_MARK);
     else
	  document_set_mark(w->doc,label,w->doc->cursorpos);
}

static void do_play(Mainwindow *w, off_t start, off_t end, gboolean loop)
{
     gboolean speed_reset = FALSE;
     if (varispeed_reset_flag && 
	 !(player_playing() && playing_document == w->doc))
	  speed_reset = TRUE;
     if (speed_reset) document_stop(w->doc,FALSE);
     if (speed_reset) gtk_adjustment_set_value(w->speed_adj,1.0);
     document_play(w->doc, start, end, loop,
		   gtk_adjustment_get_value(w->speed_adj));
     update_desc(w);
}


static void mainwindow_goto_mark(Mainwindow *w, gchar *label)
{
     off_t u;
     u = document_get_mark(w->doc,label);
     if (u != DOCUMENT_BAD_MARK) {
	  if (autoplay_mark_flag)
	       do_play(w,u,w->doc->chunk->length,w->loopmode);
	  else
	       document_set_cursor(w->doc, u);
     }
}

static void view_zoomin(GSimpleAction *action, GVariant *parameter,
			gpointer user_data);
static void view_zoomout(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data);
static void view_zoomtoselection(GSimpleAction *action, GVariant *parameter,
				 gpointer user_data);
static void view_zoomall(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data);
static void edit_play(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data);
static void edit_playselection(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data);
static void edit_stop(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data);

static gboolean mainwindow_keypress(GtkEventControllerKey *controller, 
				    guint keyval, guint keycode,
				    GdkModifierType state, gpointer user_data)
{     
     Mainwindow *w = MAINWINDOW(user_data);
     GtkWidget *menu;
     off_t o;
     /* printf("%d\n",keyval); */
     /* GTK sends the keys of blocked windows to this one, but not to the dialog */
     if (preferences != NULL) return FALSE;
     menu = focused_popover(GTK_WIDGET(w));
     if (menu != NULL) {
	  if ((state & GDK_ALT_MASK) != 0 || keyval == GDK_KEY_F10 ||
	      ((state & GDK_CONTROL_MASK) == 0 && 
	       gdk_keyval_to_unicode(keyval) <= ' ' &&
	       (keyval < GDK_KEY_F1 || keyval > GDK_KEY_F35)))
	       return FALSE;
	  /* The letters are for the menu, and the shortcuts of the window don't
	   * work in it */
	  gtk_event_controller_key_forward(controller,menu);
	  return TRUE;
     }
     if (!w->sensitive) {
	  if (keyval == GDK_KEY_Escape) {
	       status_bar_break_progress(w->statusbar);
	       return TRUE;
	  }
	  /* Only the playback keys work during an operation */
	  if ((state & GDK_CONTROL_MASK) != 0 || 
	      (keyval != GDK_KEY_space && keyval != GDK_KEY_comma &&
	       keyval != GDK_KEY_period && keyval != GDK_KEY_slash &&
	       keyval != GDK_KEY_parenleft && keyval != GDK_KEY_parenright)) 
	       return FALSE;
     }
     if (w->doc == NULL) return FALSE;
     if ((state & GDK_CONTROL_MASK))
	  switch (keyval) {
	  case GDK_KEY_0: mainwindow_toggle_mark(w,"0"); return TRUE;
	  case GDK_KEY_1: mainwindow_toggle_mark(w,"1"); return TRUE;
	  case GDK_KEY_2: mainwindow_toggle_mark(w,"2"); return TRUE;
	  case GDK_KEY_3: mainwindow_toggle_mark(w,"3"); return TRUE;
	  case GDK_KEY_4: mainwindow_toggle_mark(w,"4"); return TRUE;
	  case GDK_KEY_5: mainwindow_toggle_mark(w,"5"); return TRUE;
	  case GDK_KEY_6: mainwindow_toggle_mark(w,"6"); return TRUE;
	  case GDK_KEY_7: mainwindow_toggle_mark(w,"7"); return TRUE;
	  case GDK_KEY_8: mainwindow_toggle_mark(w,"8"); return TRUE;
	  case GDK_KEY_9: mainwindow_toggle_mark(w,"9"); return TRUE;
	  case GDK_KEY_Left:
	  case GDK_KEY_KP_Left: 
	       if (playing_document == w->doc) 
		    player_nudge(-0.5); 
	       else {
		    o = w->doc->cursorpos - w->doc->chunk->format.samplerate/2;
		    if (o < 0) o = 0;
		    document_set_cursor(w->doc,o);
	       }
	       return TRUE;
	  case GDK_KEY_Right:
	  case GDK_KEY_KP_Right:
	       if (playing_document == w->doc) 
		    player_nudge(0.5); 
	       else {
		    o = w->doc->cursorpos + w->doc->chunk->format.samplerate/2;
		    if (o > w->doc->chunk->length) o = w->doc->chunk->length;
		    document_set_cursor(w->doc,o);
	       }
	       return TRUE;
	  case GDK_KEY_Tab:
	       o = (w->doc->viewstart + w->doc->viewend) / 2;
	       document_set_cursor(w->doc,o);
	  }
     else 
	  switch (keyval) {	       
	  case GDK_KEY_0: mainwindow_goto_mark(w,"0"); return TRUE;
	  case GDK_KEY_1: mainwindow_goto_mark(w,"1"); return TRUE;
	  case GDK_KEY_2: mainwindow_goto_mark(w,"2"); return TRUE;
	  case GDK_KEY_3: mainwindow_goto_mark(w,"3"); return TRUE;
	  case GDK_KEY_4: mainwindow_goto_mark(w,"4"); return TRUE;
	  case GDK_KEY_5: mainwindow_goto_mark(w,"5"); return TRUE;
	  case GDK_KEY_6: mainwindow_goto_mark(w,"6"); return TRUE;
	  case GDK_KEY_7: mainwindow_goto_mark(w,"7"); return TRUE;
	  case GDK_KEY_8: mainwindow_goto_mark(w,"8"); return TRUE;
	  case GDK_KEY_9: mainwindow_goto_mark(w,"9"); return TRUE;
	  case GDK_KEY_plus:
	  case GDK_KEY_KP_Add:
	  case GDK_KEY_equal:
	       view_zoomin(NULL,NULL,w); return TRUE;
	  case GDK_KEY_Down:
	  case GDK_KEY_KP_Down:
	       document_zoom(w->doc,2.0,FALSE); return TRUE;
	  case GDK_KEY_minus:
	  case GDK_KEY_KP_Subtract: 
	       view_zoomout(NULL,NULL,w); return TRUE;
	  case GDK_KEY_Up:
	  case GDK_KEY_KP_Up:
	       document_zoom(w->doc,0.5,FALSE); return TRUE;
	  case GDK_KEY_greater: view_zoomtoselection(NULL,NULL,w); return TRUE;
	  case GDK_KEY_less: view_zoomall(NULL,NULL,w); return TRUE;
	  case GDK_KEY_comma: edit_play(NULL,NULL,w); return TRUE;
	  case GDK_KEY_period: edit_stop(NULL,NULL,w); return TRUE;
	  case GDK_KEY_slash: edit_playselection(NULL,NULL,w); return TRUE;
	  case GDK_KEY_space:
	       if ((state & GDK_SHIFT_MASK) != 0)
		    do_play(w,0,w->doc->chunk->length,w->loopmode);
	       else if (playing_document == w->doc) 
		    document_stop(w->doc,w->bouncemode);
	       else if (w->doc != NULL)
		    do_play(w,w->doc->cursorpos,w->doc->chunk->length,
			    w->loopmode);
	       return TRUE;	       
	  case GDK_KEY_Left:
	  case GDK_KEY_KP_Left:
	       if (playing_document==w->doc && w->doc->followmode)
		    player_nudge(-0.5);
	       else
		    document_scroll(w->doc,
				    -(w->doc->viewend - w->doc->viewstart)/MAINWINDOW_SCROLL_DELTA_RATIO);
	       return TRUE;
	  case GDK_KEY_Right:
	  case GDK_KEY_KP_Right:
	       if (playing_document==w->doc && w->doc->followmode)
		    player_nudge(+0.5);
	       else
		    document_scroll(w->doc,
				    (w->doc->viewend - w->doc->viewstart)/MAINWINDOW_SCROLL_DELTA_RATIO);
	       return TRUE;
	  case GDK_KEY_parenleft:
	       o = 3*w->doc->chunk->format.samplerate;
	       if (w->doc->selstart == w->doc->selend) {
		    if (w->doc->chunk->length < o)
			 do_play(w,0,w->doc->chunk->length,FALSE);
		    else
			 do_play(w,0,o,FALSE);
	       } else if (w->doc->selstart+o > w->doc->selend)
		    do_play(w,w->doc->selstart,w->doc->selend,FALSE);
	       else
		    do_play(w,w->doc->selstart,w->doc->selstart+o,FALSE);
	       return TRUE;		    
	  case GDK_KEY_parenright:
	       o = 3*w->doc->chunk->format.samplerate;
	       if (w->doc->selstart == w->doc->selend) {
		    if (w->doc->chunk->length < o)
			 do_play(w,0,w->doc->chunk->length,FALSE);
		    else
			 do_play(w,w->doc->chunk->length-o,
				 w->doc->chunk->length,FALSE);
	       } else if (w->doc->selstart+o > w->doc->selend)
		    do_play(w,w->doc->selstart,w->doc->selend,FALSE);
	       else
		    do_play(w,w->doc->selend-o,w->doc->selend,FALSE);
	       return TRUE;		    
	  case GDK_KEY_Home:
	       document_set_view(w->doc,0,w->doc->viewend-w->doc->viewstart);
	       if (playing_document != w->doc || w->doc->followmode)
		    document_set_cursor(w->doc,0);
	       return TRUE;
	  case GDK_KEY_End:
	       /* Stop playback to prevent cursor jumping back to start point */
	       document_stop(w->doc,FALSE);
	       document_scroll(w->doc,w->doc->chunk->length);
	       if (playing_document != w->doc || w->doc->followmode)
		    document_set_cursor(w->doc,w->doc->chunk->length);
	       return TRUE;
	  case GDK_KEY_Tab:
	       document_scroll(w->doc,
			       w->doc->cursorpos-
			       (w->doc->viewend+w->doc->viewstart)/2);
	       return TRUE;
	  }
     return FALSE;
}

struct drop {
     Mainwindow *w;
     GdkDrop *drop;
     gchar **uris;
     guint next;
};

/* Opens the next one. Runs again when it's loaded. */
static void open_dropped(Document *doc, gpointer user_data)
{
     struct drop *drop = user_data;
     GFile *file;
     gchar *u,*c,*d;
     /* Another operation may have started and the window may have been closed since
      * the drop */
     while ((u = drop->uris[drop->next]) != NULL && !worker_busy() && 
	    gtk_widget_get_realized(GTK_WIDGET(drop->w))) {
	  drop->next++;
	  file = g_file_new_for_uri(u);
	  c = g_file_get_path(file);
	  if (c != NULL) {
	       mainwindow_open(drop->w,c,TRUE,open_dropped,drop);
	       g_free(c);
	       g_object_unref(file);
	       return;
	  } else {
	       c = g_file_get_parse_name(file);
	       d = g_strdup_printf(_("The file %s can't be opened because it "
				     "is not in a local folder. Copy it to a "
				     "local folder first."),c);
	       tell_user(drop->w,d);
	       g_free(d);
	  }
	  g_free(c);
	  g_object_unref(file);
     }
     g_strfreev(drop->uris);
     g_object_unref(drop->w);
     g_free(drop);
}

static gboolean open_dropped_first(gpointer user_data)
{
     open_dropped(NULL,user_data);
     return FALSE;
}

static void drop_done(struct drop *drop, GError *error)
{
     gdk_drop_finish(drop->drop,error ? GDK_ACTION_NONE : GDK_ACTION_COPY);
     g_object_unref(drop->drop);
     if (error != NULL) {
	  g_warning("Failed to read the dropped files: %s",error->message);
	  g_error_free(error);
	  drop->uris = g_new0(gchar *,1);
     }
     /* Loading can take long, and the other program waits for the end of the 
      * drop. */
     g_idle_add(open_dropped_first,drop);
}

static void drop_got_data(GObject *source, GAsyncResult *res, 
			  gpointer user_data)
{
     GMemoryOutputStream *mem = G_MEMORY_OUTPUT_STREAM(source);
     struct drop *drop = user_data;
     GError *error = NULL;
     gchar *c;
     if (g_output_stream_splice_finish(G_OUTPUT_STREAM(mem),res,&error) >= 0) {
	  c = g_strndup(g_memory_output_stream_get_data(mem),
			g_memory_output_stream_get_data_size(mem));
	  drop->uris = g_uri_list_extract_uris(c ? c : "");
	  g_free(c);
     }
     drop_done(drop,error);
}

static void drop_got_stream(GObject *source, GAsyncResult *res, 
			    gpointer user_data)
{
     GInputStream *in;
     GOutputStream *mem;
     GError *error = NULL;
     in = gdk_drop_read_finish(GDK_DROP(source),res,NULL,&error);
     if (in == NULL) {
	  drop_done(user_data,error);
	  return;
     }
     mem = g_memory_output_stream_new_resizable();
     g_output_stream_splice_async(mem,in,G_OUTPUT_STREAM_SPLICE_CLOSE_SOURCE |
				  G_OUTPUT_STREAM_SPLICE_CLOSE_TARGET,
				  G_PRIORITY_DEFAULT,NULL,drop_got_data,
				  user_data);
     g_object_unref(mem);
     g_object_unref(in);
}

/* GtkDropTarget with GDK_TYPE_FILE_LIST asks for the portal format first, even
 * if it isn't offered. Qt programs refuse in a way that GTK doesn't notice, so
 * the drop would never arrive (GTK 4.24, GNOME/gtk#8201). */
static const char *drop_types[] = { "text/uri-list", NULL };

/* The target sees a drag that ends above a dialog begin but not end, and then it
 * doesn't take the next one (GTK 4.24) */
static void visible_dialog_changed(Mainwindow *w, GParamSpec *pspec,
				   GtkEventController *target)
{
     gtk_event_controller_reset(target);
}

static gboolean mainwindow_drop(GtkDropTargetAsync *target, GdkDrop *gdkdrop,
				gdouble x, gdouble y, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     struct drop *drop;
     if (worker_busy() || preferences != NULL) return FALSE;
     drop = g_new0(struct drop,1);
     drop->w = g_object_ref(w);
     drop->drop = g_object_ref(gdkdrop);
     gdk_drop_read_async(gdkdrop,drop_types,G_PRIORITY_DEFAULT,NULL,
			 drop_got_stream,drop);
     return TRUE;
}

#ifdef HAVE_GTK_X11
/* Qt programs give the dropped data only to the window that got the drop or to
 * its XdndProxy, but GTK asks for it from its hidden leader window
 * (GNOME/gtk#8201). So make the leader window the proxy. GTK has no newer
 * functions for this. */
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static void mainwindow_realize(GtkWidget *widget, gpointer user_data)
{
     GdkDisplay *display = gtk_widget_get_display(widget);
     Display *xd;
     Window leader, win;
     Atom proxy, version = 5;
     if (!GDK_IS_X11_DISPLAY(display)) return;
     xd = gdk_x11_display_get_xdisplay(display);
     leader = gdk_x11_surface_get_xid(
	  gdk_x11_display_get_default_group(display));
     win = gdk_x11_surface_get_xid(
	  gtk_native_get_surface(GTK_NATIVE(widget)));
     proxy = XInternAtom(xd,"XdndProxy",False);
     XChangeProperty(xd,leader,XInternAtom(xd,"XdndAware",False),XA_ATOM,32,
		     PropModeReplace,(guchar *)&version,1);
     XChangeProperty(xd,leader,proxy,XA_WINDOW,32,PropModeReplace,
		     (guchar *)&leader,1);
     XChangeProperty(xd,win,proxy,XA_WINDOW,32,PropModeReplace,
		     (guchar *)&leader,1);
}
G_GNUC_END_IGNORE_DEPRECATIONS
#endif

/* Shows the empty page or the waveform and its tools */
static void update_page(Mainwindow *w)
{
     gboolean b = w->doc != NULL;
     gtk_stack_set_visible_child(w->stack,b ? GTK_WIDGET(w->toasts) : 
				 w->empty_page);
     gtk_widget_set_visible(w->edit_tools,b);
     gtk_widget_set_visible(w->transport,b);
}

static Mainwindow *mainwindow_set_document(Mainwindow *w, Document *d,
				    gchar *filename)
{
     /* The window may have been closed during a recording */
     if (w->doc != NULL || gtk_window_get_application(GTK_WINDOW(w)) == NULL) {
	  w = MAINWINDOW ( mainwindow_new() );
	  gtk_window_present ( GTK_WINDOW ( w ) );
     }
     w->doc = d;
     document_set_followmode(d,w->followmode);
     g_object_ref_sink(w->doc);
     g_signal_connect(d,"view_changed",
		      G_CALLBACK(mainwindow_view_changed),w);
     g_signal_connect(d,"selection_changed",
		      G_CALLBACK(mainwindow_selection_changed),w);
     g_signal_connect(d,"cursor_changed",
		      G_CALLBACK(mainwindow_cursor_changed),w);
     g_signal_connect(d,"state_changed",
		      G_CALLBACK(mainwindow_state_changed),w);
     chunk_view_set_document ( w->view, d );
     document_set_status_bar(d, w->statusbar);
     update_page(w);
     fix_title(w);
     update_desc(w);
     list_object_add(mainwindow_objects,w);
     mainwindow_view_changed(w->doc,w);
     return w;
}

static Mainwindow *mainwindow_set_chunk(Mainwindow *w, Chunk *c, gchar *filename)
{
     Document *d;
     d = document_new_with_chunk(c,filename,w->statusbar);
     return mainwindow_set_document(w,d,filename);
}

static void open_answered(gchar *filename, gpointer user_data)
{
     struct question *q = user_data;
     if (filename != NULL) mainwindow_open(q->w,filename,TRUE,NULL,NULL);
     question_free(q);
}

static void file_open(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     gchar *c;
     Mainwindow *w = MAINWINDOW ( user_data );     
     struct question *q = question_new(w);
     if (w->doc != NULL && w->doc->filename != NULL)
	  c = w->doc->filename;
     else {
	  c = inifile_get("lastOpenFile",NULL);
	  if (c == NULL) c = inifile_get("lastSaveFile",NULL);
     }
     get_filename(GTK_WINDOW(w),c,_("Load File"),FALSE,w->cancellable,
		  open_answered,q);
}

static void file_save(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     mainwindow_save ( w, w->doc->filename, NULL );
}

static void file_saveas(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     mainwindow_save ( MAINWINDOW(user_data), NULL, NULL );
}

static void file_saveselection(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     struct question *q = question_new(MAINWINDOW(user_data));
     q->title = g_strdup(_("Save selection as ..."));
     q->selection = TRUE;
     ask_format(q);
}

static void close_file(Mainwindow *w)
{
     if (list_object_get_size(mainwindow_objects)==1 &&
	 w->doc != NULL) {
	  if (playing_document == w->doc) player_stop();
	  release_document(w);
	  fix_title(w);
	  update_page(w);
	  update_actions(w);
     } else
	  close_window(w);
}

static void file_close(GSimpleAction *action, GVariant *parameter,
		       gpointer user_data)
{
     change_check(MAINWINDOW(user_data),close_file);
}

/* Asks about one window at a time and runs again after each answer. Closes all
 * windows when there is nothing left to ask. */
static void exit_next(Mainwindow *answered)
{
     GList *l;
     guint i;
     Mainwindow *w;
     for (l=mainwindow_objects->list; l!=NULL; l=l->next) {
	  w = MAINWINDOW(l->data);
	  if (!w->sensitive) {
	       gtk_widget_error_bell(GTK_WIDGET(w));
	       return;
	  }
	  if (has_changes(w) && w->discarded != w->doc->chunk) {
	       change_check(w,exit_next);
	       return;
	  }
     }
     player_stop();
     /* Reverse the list so we get the oldest windows on the top of the 
      * geometry stack */
     i = list_object_get_size(mainwindow_objects);
     for (; i>0; i--)
	  close_window(MAINWINDOW(list_object_get(mainwindow_objects,i-1)));
}

static void file_exit(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     GList *l;
     if (list_object_get_size(mainwindow_objects) == 0) {
	  file_close(action,parameter,user_data);
	  return;
     }
     for (l=mainwindow_objects->list; l!=NULL; l=l->next)
	  g_clear_weak_pointer(&MAINWINDOW(l->data)->discarded);
     exit_next(NULL);
}

static void edit_undo(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW (user_data);
     document_undo(w->doc);
}

static void edit_redo(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW (user_data);
     document_redo(w->doc);
}

static void edit_cut(GSimpleAction *action, GVariant *parameter,
		     gpointer user_data)
{
     Chunk *chunk, *part;
     Mainwindow *w = MAINWINDOW(user_data);
     g_assert (w->doc->selend != w->doc->selstart);
     if (clipboard) g_object_unref(clipboard);
     part = chunk_get_part( w->doc->chunk, w->doc->selstart,
			    w->doc->selend - w->doc->selstart);
     chunk = chunk_remove_part( w->doc->chunk, w->doc->selstart,
				w->doc->selend - w->doc->selstart);
     clipboard = part;
     g_object_ref_sink(clipboard);

     document_update(w->doc, chunk, w->doc->selstart, -(clipboard->length));
     list_object_foreach(mainwindow_objects, (GFunc)update_actions, NULL);
}

static void edit_crop(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     Chunk *c;
     c = chunk_get_part( w->doc->chunk, w->doc->selstart,
			 w->doc->selend - w->doc->selstart);
     document_update(w->doc, c, 0, -(w->doc->selstart));
}

static void edit_copy(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_assert (w->doc->selend != w->doc->selstart);
     if (clipboard) g_object_unref(clipboard);
     clipboard = chunk_get_part(w->doc->chunk, w->doc->selstart, 
				w->doc->selend - w->doc->selstart);
     g_object_ref_sink(clipboard);

     list_object_foreach(mainwindow_objects, (GFunc)update_actions, NULL);
}

struct paste {
     Document *doc;
     Chunk *chunk,*clip; /* The file and the clipboard at the start */
     off_t cursorpos,length;
     gboolean insert,mix;
};

/* Returns the whole file with the clipboard in it */
static Chunk *paste_proc(StatusBar *bar, gpointer user_data)
{
     struct paste *p = user_data;
     Chunk *c = p->clip, *part, *y, *r = NULL;
     off_t partlen;
     if (!dataformat_equal(&(p->chunk->format),&(c->format))) {
	  c = chunk_convert(c,&(p->chunk->format),dither_editing,bar);
	  if (c == NULL) return NULL;
     }
     p->length = c->length;
     partlen = MIN(p->chunk->length-p->cursorpos,c->length);
     if (p->insert)
	  r = chunk_insert(p->chunk,c,p->cursorpos);
     else if (p->mix) {
	  part = chunk_get_part(p->chunk,p->cursorpos,partlen);
	  y = chunk_mix(part,c,dither_editing,bar);
	  object_sink(part);
	  if (y != NULL) {
	       r = chunk_replace_part(p->chunk,p->cursorpos,partlen,y);
	       object_sink(y);
	  }
     } else
	  r = chunk_replace_part(p->chunk,p->cursorpos,partlen,c);
     object_sink(c);
     return r;
}

static void paste_done(Chunk *result, gpointer user_data)
{
     struct paste *p = user_data;
     document_update_select(p->doc,result,p->insert ? p->cursorpos : 0,
			    p->insert ? p->length : 0,p->cursorpos,
			    p->cursorpos+p->length);
     g_object_unref(p->doc);
     g_object_unref(p->chunk);
     g_object_unref(p->clip);
     g_free(p);
}

static void paste(Mainwindow *w, gboolean insert, gboolean mix)
{
     struct paste *p;
     if (w->doc == NULL) {
	  mainwindow_set_chunk(w,clipboard,NULL);
	  return;
     }
     p = g_new(struct paste,1);
     /* Playback moves the cursor during the operation */
     *p = (struct paste){ g_object_ref(w->doc), g_object_ref(w->doc->chunk),
			  g_object_ref(clipboard), w->doc->cursorpos, 0, 
			  insert, mix };
     if (!mix && dataformat_equal(&(w->doc->chunk->format),&(clipboard->format)))
	  paste_done(paste_proc(NULL,p),p); /* No audio is read */
     else
	  worker_run(w->statusbar,paste_proc,paste_done,p);
}

static void edit_paste(GSimpleAction *action, GVariant *parameter,
		       gpointer user_data)
{
     paste(MAINWINDOW(user_data),TRUE,FALSE);
}

static void edit_pasteover(GSimpleAction *action, GVariant *parameter,
			   gpointer user_data)
{
     paste(MAINWINDOW(user_data),FALSE,FALSE);
}

static void edit_mixpaste(GSimpleAction *action, GVariant *parameter,
			  gpointer user_data)
{
     paste(MAINWINDOW(user_data),FALSE,TRUE);
}

static void edit_pastetonew(GSimpleAction *action, GVariant *parameter,
			    gpointer user_data)
{
     Mainwindow *w = MAINWINDOW (user_data);
     mainwindow_set_chunk(w,clipboard,NULL);
}

static void edit_delete(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     Chunk *chunk;
     off_t slen;
     slen = w->doc->selend - w->doc->selstart;
     chunk = chunk_remove_part(w->doc->chunk, w->doc->selstart, slen);
     document_update( w->doc, chunk, w->doc->selstart, -slen);
}

static Chunk *interp(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
  return chunk_interpolate_endpoints(chunk,TRUE,dither_editing,bar);
}

static void edit_silence(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_run(w->doc,interp,TRUE,NULL,NULL);
}

static void edit_selectall(GSimpleAction *action, GVariant *parameter,
			   gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     if (w->doc->selstart != 0 || w->doc->selend != w->doc->chunk->length)
	  document_set_selection(w->doc,0,w->doc->chunk->length);
     else
	  document_set_selection(w->doc,0,0);
}

static void edit_selectnone(GSimpleAction *action, GVariant *parameter,
			    gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_set_selection(w->doc,0,0);
}

static void view_zoomin(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     document_zoom(w->doc,2.0,TRUE);
}

static void view_zoomout(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     document_zoom(w->doc,0.5,TRUE);
}

static void view_zoomtoselection(GSimpleAction *action, GVariant *parameter,
				 gpointer user_data)
{
     Document *d;
     d = MAINWINDOW(user_data)->doc;
     /* The > key gets here even when nothing is selected */
     if (d->selstart == d->selend) return;
     document_set_view(d,d->selstart,d->selend);
}

static void view_zoomall(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{     
     Document *d;
     d = MAINWINDOW(user_data)->doc;
     document_set_view(d,0,d->chunk->length);
}

#ifdef SHOW_DEBUG_MENU
static void debug_mark(GSimpleAction *action, GVariant *parameter,
		       gpointer user_data)
{
     /* MAINWINDOW(user_data)->changed = TRUE; */
}

static gboolean dummy_proc(void *in, guint sample_size, 
			   chunk_writeout_func out_func, WriteoutID id,
			   Dataformat *format)
{
     return out_func(id,in,sample_size);
}

static void debug_dummy(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_apply(w->doc,dummy_proc,NULL,CHUNK_FILTER_MANY,FALSE,"DUMMY",
		    NULL,NULL);
}

static void debug_dummy2(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_apply(w->doc,dummy_proc,NULL,CHUNK_FILTER_MANY,TRUE,"DUMMY",
		    NULL,NULL);
}

static void checkoc_proc(Chunk *chunk, gpointer user_data)
{
     if (chunk->opencount > 0) 
	  printf(_("Chunk %p has opencount=%d\n"),chunk,chunk->opencount);
}

static void debug_checkoc(GSimpleAction *action, GVariant *parameter,
			  gpointer user_data)
{
     puts("--------");
     chunk_foreach((GFunc)checkoc_proc,NULL);
}

static void dump_format(Dataformat *df)
{
     printf("%d Channels @ %dHz ",df->channels,df->samplerate);
     if (df->type == DATAFORMAT_FLOAT) {
	  if (df->samplesize <= sizeof(float)) {
	       puts("float");
	  } else
	       puts("double");
     } else {
	  printf("%d%c%c\n",df->samplesize,df->sign?'S':'U',
		 df->bigendian?'B':'L');
     }
}

static void dump_dp(DataPart *dp)
{
     printf("        Datasource@%p, L/S=%Ld/%Ld Format: ",dp->ds,
	    dp->ds->length,dp->ds->bytes);
     dump_format(&(dp->ds->format));
     printf("        Usage: %Ld + %Ld\n",dp->position,dp->length);
     switch (dp->ds->type) {
     case DATASOURCE_REAL:
	  printf("        REAL @ %p\n",dp->ds->data.real);
	  break;
     case DATASOURCE_VIRTUAL:
	  printf("        VIRTUAL @ %s:%Ld\n",dp->ds->data.virtual.filename,
		 dp->ds->data.virtual.offset);
	  break;
     case DATASOURCE_TEMPFILE:
	  printf("        TEMPFILE @ %s:%Ld\n",dp->ds->data.virtual.filename,
		 dp->ds->data.virtual.offset);
	  break;
     case DATASOURCE_SILENCE:
	  puts("        SILENCE");
	  break;
     case DATASOURCE_SNDFILE:
	  printf("        SNDFILE @ %s:%Ld\n",
		 dp->ds->data.sndfile.filename, dp->ds->data.sndfile.pos);
	  break;
     case DATASOURCE_SNDFILE_TEMPORARY:
	  printf("        SNDFILE @ %s:%Ld\n",
		 dp->ds->data.sndfile.filename, dp->ds->data.sndfile.pos);
	  break;
     case DATASOURCE_REF:
	  printf("        REF --> %p\n",dp->ds->data.clone);
	  break;	  
     case DATASOURCE_CLONE:
	  printf("        CLONE --> %p\n",dp->ds->data.clone);
	  break;
     case DATASOURCE_BYTESWAP:
	  printf("        BYTESWAP --> %p\n",dp->ds->data.clone);
	  break;
     }
}

static void dump_chunk(Chunk *c)
{
     printf("    Chunk@%p, L/S=%Ld/%Ld, Format: ",c,c->length,c->size);
     dump_format(&(c->format));
     puts("      Used datasources:");
     g_list_foreach(c->parts,(GFunc)dump_dp,NULL);
}

static void indirect_dump_chunk(Chunk **cp) 
{
	dump_chunk(*cp);
}

static void windowinfo_proc(gpointer item, gpointer user_data)
{
     struct HistoryEntry *he;
     Mainwindow *w = MAINWINDOW(item);     
     printf(_("\nWindow '%s'\n"),w->doc->filename);
     puts(_("  Current chunk:"));
     dump_chunk(w->view->doc->chunk);
     puts(_("  History:"));
     he = w->doc->history_pos;
     if (he == NULL) {
	  puts("    (empty)");
     } else {
	  while (he->prev != NULL) he=he->prev;
	  while (he != NULL) {
	       dump_chunk(he->chunk);
	       he=he->next;
	  }
     }
}

static void debug_chunkinfo(GSimpleAction *action, GVariant *parameter,
			    gpointer user_data)
{    
     list_object_foreach(mainwindow_objects,windowinfo_proc,NULL);
}

#endif

static void mainwindow_show_effect_dialog(Mainwindow *mw, gchar *effect_name)
{
     EffectBrowser *eb;
     eb = EFFECT_BROWSER(effect_browser_new_with_effect(mw->doc,effect_name,
							'B',
							(effect_name!=NULL)));
     gtk_window_present(GTK_WINDOW(eb));
}

static void effects_volume(GSimpleAction *action, GVariant *parameter,
			   gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"volume");
}

static void effects_speed(GSimpleAction *action, GVariant *parameter,
			  gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"speed");
}

static void effects_samplerate(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{    
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"srate");
}

static void effects_samplesize(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"ssize");
}

static Chunk *onechannel_proc(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     return chunk_onechannel(chunk,dither_editing,bar);
}

static void effects_mixchannels(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     player_stop();
     if (w->doc->chunk->format.channels == 1)
	  tell_user(w,_("There already is only one channel!"));
     else
	  document_run(w->doc,onechannel_proc,FALSE,NULL,NULL);
}

static void effects_splitchannel(GSimpleAction *action, GVariant *parameter,
				 gpointer user_data)
{
     Mainwindow *w = MAINWINDOW (user_data);
     Chunk *c;
     c = chunk_copy_channel(w->doc->chunk,0,dither_editing,w->statusbar);
     if (c == NULL) return;
     player_stop();
     document_update(w->doc, c, 0, 0);
}

static void effects_mapchannels(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"mapchannels");
}

static void edit_stop(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     if (playing_document == NULL) {
	  if (w->doc->cursorpos != 0 || w->doc->chunk->length == 0)
	       document_set_cursor(w->doc,0);
	  else
	       document_set_cursor(w->doc,w->doc->chunk->length);
     } else
	  document_stop(w->doc, w->bouncemode);
}


static void edit_playselection(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     Mainwindow *w = MAINWINDOW (user_data);
     document_play_selection(w->doc,w->loopmode,
			     varispeed_reset_flag ? 1.0 : player_get_speed());
}

static void edit_playall(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{
     Mainwindow *w = MAINWINDOW (user_data);
     do_play(w,0,w->doc->chunk->length,w->loopmode);
}

static gchar *get_help_page_contents(int page)
{
     const char **c;
     char *ts[128];
     int i,j,k,l,x;
     gchar *r;
     c = help_page_contents[page];
     l = 0;
     for (i=0; c[i]!=NULL && i<128; i++) {
	  ts[i] = gettext(c[i]);
	  l += strlen(ts[i]);
     }
     r = g_malloc(l+1);
     k = 0;
     for (j=0; j<i; j++) {
	  x = strlen(ts[j]);
	  memcpy(r+k, ts[j], x);
	  k += x;
     }
     r[k] = 0;
     g_assert(k==l);
     return r;
}

static void show_help(int page)
{
     GtkWidget *window,*notebook,*frame,*label,*button,*box1,*box2;
     int i;
     GtkWidget *scrolledwindow1, *viewport1, *label2;
     gchar *c;
     PangoAttrList *attrs;
     window = gtk_window_new ();

     gtk_window_set_default_size (GTK_WINDOW (window), 700, 400);	// Make readable
     gtk_window_set_title (GTK_WINDOW (window), _("mhWaveEdit Help"));

     box1 = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
     set_margins (box1, 10, 10);
     gtk_window_set_child(GTK_WINDOW(window),box1);

     box2 = gtk_box_new (GTK_ORIENTATION_VERTICAL, 10);
     set_margins (box2, 1, 1);
     gtk_box_append(GTK_BOX (box1),box2);

     notebook = gtk_notebook_new ();
     gtk_widget_set_vexpand (notebook, TRUE);
     gtk_box_append(GTK_BOX (box2),notebook);

     for (i=0; i<help_page_count; i++)
     {
	frame = gtk_frame_new (NULL);
	set_margins (frame, 10, 10);

	scrolledwindow1 = gtk_scrolled_window_new ();
	gtk_frame_set_child(GTK_FRAME(frame),scrolledwindow1);
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolledwindow1), 
					GTK_POLICY_NEVER, GTK_POLICY_ALWAYS);

	viewport1 = gtk_viewport_new (NULL, NULL);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolledwindow1),viewport1);

	c = get_help_page_contents(i);
	label2 = gtk_label_new (c);
	g_free(c);
if (i==HELP_PAGE_SHORTCUTS)	// Keyboard tab only
{
     attrs = pango_attr_list_new();
     pango_attr_list_insert(attrs, pango_attr_family_new("Monospace"));
     gtk_label_set_attributes(GTK_LABEL(label2), attrs);
     pango_attr_list_unref(attrs);
}
	gtk_viewport_set_child (GTK_VIEWPORT (viewport1), label2);
	gtk_widget_set_focusable(label2,TRUE);
	gtk_label_set_justify (GTK_LABEL (label2), GTK_JUSTIFY_LEFT);
	gtk_label_set_wrap (GTK_LABEL (label2), TRUE);
	gtk_label_set_xalign (GTK_LABEL (label2), 0);
	gtk_label_set_yalign (GTK_LABEL (label2), 0);
	set_margins (label2, 5, 5);


	label = gtk_label_new (_(help_page_titles[i]));
	gtk_notebook_append_page (GTK_NOTEBOOK (notebook), frame, label);
     }

     gtk_notebook_set_current_page (GTK_NOTEBOOK(notebook),page);
     gtk_notebook_set_tab_pos (GTK_NOTEBOOK (notebook), GTK_POS_LEFT);

     box2 = gtk_box_new (GTK_ORIENTATION_VERTICAL, 10);
     set_margins (box2, 1, 1);
     gtk_box_append (GTK_BOX (box1), box2);

     button = gtk_button_new_with_label (_("Close"));
     add_button_key(button,GDK_KEY_KP_Enter);
     add_button_key(button,GDK_KEY_Return);
     add_button_key(button,GDK_KEY_Escape);
     g_signal_connect_swapped(button,"clicked",G_CALLBACK(gtk_window_destroy),
			      window);
     gtk_box_append (GTK_BOX (box2), button);

     gtk_window_present (GTK_WINDOW (window));
}

static void help_readme(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     show_help(HELP_PAGE_DEFAULT);
}

static void help_shortcuts(GSimpleAction *action, GVariant *parameter,
			   gpointer user_data)
{
     show_help(HELP_PAGE_SHORTCUTS);
}

static void help_about(GSimpleAction *action, GVariant *parameter,
		       gpointer user_data)
{
     gchar *p;
     GtkWidget *a,*b,*c;
     a = gtk_window_new();
     gtk_window_set_modal(GTK_WINDOW(a),TRUE);
     gtk_window_set_title(GTK_WINDOW(a),_("About mhWaveEdit"));
     set_dialog_parent(GTK_WINDOW(a));
     b = gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
     set_margins(b,5,5);
     gtk_window_set_child(GTK_WINDOW(a),b);
     c = gtk_label_new(PROGRAM_VERSION_STRING);
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_label_new(_("Created by Magnus Hjorth (magnus.hjorth@home.se)\n"
	  "Copyright 2002-2018, Magnus Hjorth"));
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_box_append(GTK_BOX(b),c);
     p = g_strdup_printf(_("Current sound driver: %s"),sound_driver_name());
     c = gtk_label_new(p);
     g_free(p);
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_box_append(GTK_BOX(b),c);
     p = g_strdup_printf(_("Compiled %s %s"), BUILD_DATE, BUILD_TIME);
     c = gtk_label_new(p);
     g_free(p);
     gtk_box_append(GTK_BOX(b),c);
#ifdef USE_DOUBLE_SAMPLES
     c = gtk_label_new(_("Uses double-precision math"));
     gtk_box_append(GTK_BOX(b),c);
#endif
     c = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_label_new(_("Distributed under GNU General Public License.\n"
		       "For information, see the file COPYING"));
     gtk_box_append(GTK_BOX(b),c);
     c = gtk_button_new_with_label(_("OK"));
     add_button_key(c,GDK_KEY_KP_Enter);
     add_button_key(c,GDK_KEY_Return);
     add_button_key(c,GDK_KEY_Escape);
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_window_destroy),a);
     gtk_box_append(GTK_BOX(b),c);
     
     gtk_window_present(GTK_WINDOW(a));
}

static void edit_play(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW (user_data);
     do_play(w,w->doc->cursorpos,w->doc->chunk->length,w->loopmode);
}

static void edit_selstartcursor(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     document_set_selection_start_at_cursor(MAINWINDOW(user_data)->doc);
}

static void edit_selendcursor(GSimpleAction *action, GVariant *parameter,
			      gpointer user_data)
{
     document_set_selection_end_at_cursor(MAINWINDOW(user_data)->doc);
}

static void recorded(Chunk *c, int noverruns, off_t *overrun_locs, 
		     gpointer user_data)
{
     Mainwindow *wnd = MAINWINDOW (user_data);
     int i;
     gchar s[2], *str;
     if (c) {
	  wnd = mainwindow_set_chunk(wnd,c,NULL);
	  if (noverruns > 0) {
	       for (i=0; i<noverruns && i<10; i++) {
		    s[0] = '0'+i;
		    s[1] = 0;
		    document_set_mark(wnd->doc, s,
				      overrun_locs[i]/c->format.samplebytes);
	       }
	       str = g_strdup_printf
		    ("%d overruns where detected while recording. "
		     "This means the recording may be damaged. The "
		     "locations where the overruns happened have been "
		     "indicated with markers.",noverruns);
	       tell_user(wnd,str);
	       g_free(str);
	  }
     }
     g_object_unref(user_data);
}

static void edit_record(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     gchar *c;
     if (!input_supported()) {
	  c = g_strdup_printf(_("There is no sound input to record from.\n\nThe "
				"sound driver is %s. Check that the sound server "
				"is running and that a microphone or another "
				"input is connected, or choose another driver in "
				"Preferences."),sound_driver_name());
	  tell_user(user_data,c);
	  g_free(c);
	  return;
     }
     player_stop();
     record_dialog_open(recorded,g_object_ref(user_data));
}

static void preferences_closed(Mainwindow *w)
{
     g_clear_weak_pointer(&preferences);
     gtk_window_set_modal(GTK_WINDOW(w),FALSE);
     list_object_foreach(mainwindow_objects,(GFunc)update_actions,NULL);
     inifile_save_changes();
}

static void edit_preferences(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     if (preferences != NULL) return;
     g_set_weak_pointer(&preferences,config_dialog_new());
     g_signal_connect_object(preferences,"closed",
			     G_CALLBACK(preferences_closed),user_data,
			     G_CONNECT_SWAPPED);
     /* An operation in another window must not start now */
     block_other_windows(MAINWINDOW(user_data));
     list_object_foreach(mainwindow_objects,(GFunc)update_actions,NULL);
     adw_dialog_present(preferences,user_data);
}

static void effects_combinechannels(GSimpleAction *action, GVariant *parameter,
				    gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"combine");
}

static void effects_sandwich(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"sandwich");
}

static gboolean get_action_state(Mainwindow *w, const gchar *name)
{
     GVariant *v = g_action_group_get_action_state(G_ACTION_GROUP(w),name);
     gboolean b = g_variant_get_boolean(v);
     g_variant_unref(v);
     return b;
}

/* Shows what is chosen in the View menu */
static void update_view_options(Mainwindow *w)
{
     gboolean labels = get_action_state(w,"slider-labels");
     gtk_widget_set_visible(w->hzoom_box,get_action_state(w,"horizontal-zoom"));
     gtk_widget_set_visible(w->vzoom_box,get_action_state(w,"vertical-zoom"));
     gtk_widget_set_visible(w->speed_box,get_action_state(w,"speed-slider"));
     gtk_widget_set_visible(GTK_WIDGET(w->hzoom_label),labels);
     gtk_widget_set_visible(GTK_WIDGET(w->vzoom_label),labels);
     gtk_widget_set_visible(GTK_WIDGET(w->speed_label),labels);
     chunk_view_set_timescale(w->view,get_action_state(w,"time-scale"));
     w->view->show_bufpos = get_action_state(w,"buffer-position");
     gtk_widget_queue_draw(GTK_WIDGET(w->view));
}

static void view_option(GSimpleAction *action, GVariant *value,
			gpointer user_data)
{
     g_simple_action_set_state(action,value);
     update_view_options(MAINWINDOW(user_data));
}

static void insertsilence_answered(const gfloat *f, gpointer user_data)
{
     struct question *q = user_data;
     Document *d = q->doc;
     off_t cp;
     Chunk *c,*nc;
     if (f != NULL && *f > 0.0 && question_valid(q)) {
	  /* Playback moves the cursor while the dialog is open */
	  cp = MIN(q->cursorpos,d->chunk->length);
	  c = chunk_new_silent(&(d->chunk->format),*f);
	  nc = chunk_insert(d->chunk, c, cp);
	  document_update_select(d, nc, cp, c->length, cp, cp + c->length);
	  object_sink(c);
     }
     question_free(q);
}

static void edit_insertsilence(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     struct question *q = question_new(w);
     ask_number(GTK_WINDOW(w),_("Seconds of silence: "),_("Insert Silence"),
		0.0,w->cancellable,insertsilence_answered,q);
}

static void edit_clearclipboard(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     g_object_unref(clipboard);
     clipboard = NULL;
     list_object_foreach(mainwindow_objects, (GFunc)update_actions, NULL);
     /* A window without a file is not in the list */
     update_actions(MAINWINDOW(user_data));
}

static void edit_positioncursor(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     gtk_window_present(GTK_WINDOW(goto_dialog_new(MAINWINDOW(user_data))));
}

static Chunk *effects_normalize_proc(Chunk *chunk, StatusBar *bar, 
				     gpointer user_data)
{
     sample_t s;
     Chunk *c;
     gfloat *lp = (gfloat *)user_data;
     sample_t level = (lp == NULL) ? 1.0 : *lp;
     s = chunk_peak_level(chunk,bar);
     /* Failed, already at the right level, or silence. The factor can be
      * infinite for very quiet floating point data. */
     if (s < 0.0 || s == level || s <= silent_float_value(&(chunk->format)) ||
	 !isfinite(level/s)) return NULL;
     c = chunk_amplify(chunk,level/s,dither_editing,bar);
     return c;
}

static void effects_normalize(GSimpleAction *action, GVariant *parameter,
			      gpointer user_data)
{     
     document_run(MAINWINDOW(user_data)->doc,effects_normalize_proc,TRUE,NULL,
		  NULL);
}

static void normalizeto_done(gboolean failed, gpointer user_data)
{
     gfloat *level = user_data;
     if (!failed) inifile_set_gfloat("lastNormLevel",*level);
     g_free(level);
}

static void normalizeto_answered(const gfloat *f, gpointer user_data)
{
     struct question *q = user_data;
     if (f != NULL && question_valid(q))
	  document_run(q->doc,effects_normalize_proc,TRUE,normalizeto_done,
		       g_memdup2(f,sizeof(*f)));
     question_free(q);
}

static void effects_normalizeto(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     struct question *q = question_new(w);
     ask_number(GTK_WINDOW(w),_("Level: "),_("Normalize to..."),
		inifile_get_gfloat("lastNormLevel",1.0),w->cancellable,
		normalizeto_answered,q);
}

static void effects_pipe(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),"pipe");
}

static void cursor_moveto_beginning(GSimpleAction *action, GVariant *parameter,
				    gpointer user_data)
{
     document_set_cursor(MAINWINDOW(user_data)->doc,0);
}

static void cursor_moveto_end(GSimpleAction *action, GVariant *parameter,
			      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_set_cursor(w->doc,w->doc->chunk->length);
}

static void cursor_moveto_selstart(GSimpleAction *action, GVariant *parameter,
				   gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_set_cursor(w->doc,w->doc->selstart);
}

static void cursor_moveto_selend(GSimpleAction *action, GVariant *parameter,
				 gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_set_cursor(w->doc,w->doc->selend);
}

static void cursor_move_left(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     off_t delta;
     Mainwindow *w = MAINWINDOW(user_data);

     delta =
      - ((w->doc->viewend - w->doc->viewstart)/MAINWINDOW_NUDGE_DELTA_RATIO);

     if(delta > -1) {
          delta = -1;
     }

     document_nudge_cursor(w->doc,delta);
}

static void cursor_move_right(GSimpleAction *action, GVariant *parameter,
			      gpointer user_data)
{
     off_t delta;
     Mainwindow *w = MAINWINDOW(user_data);

     delta =
      ((w->doc->viewend - w->doc->viewstart)/MAINWINDOW_NUDGE_DELTA_RATIO);

     if(delta < 1) {
          delta = 1;
     }

     document_nudge_cursor(w->doc,delta);
}

static void cursor_move_leftsample(GSimpleAction *action, GVariant *parameter,
				   gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_nudge_cursor(w->doc,-1);
}

static void cursor_move_rightsample(GSimpleAction *action, GVariant *parameter,
				    gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_nudge_cursor(w->doc,1);
}

typedef off_t (*ZeroCrossing)(Chunk *c, StatusBar *bar, off_t cursorpos);

struct search {
     Document *doc;
     Chunk *chunk;
     ZeroCrossing func;
     off_t pos;
};

static Chunk *zerocrossing_proc(StatusBar *bar, gpointer user_data)
{
     struct search *s = user_data;
     s->pos = s->func(s->chunk,bar,s->pos);
     return NULL;
}

static void zerocrossing_done(Chunk *result, gpointer user_data)
{
     struct search *s = user_data;
     if (s->pos >= 0) document_set_cursor(s->doc,s->pos);
     g_object_unref(s->doc);
     g_object_unref(s->chunk);
     g_free(s);
}

static void find_zerocrossing(Mainwindow *w, ZeroCrossing func)
{
     struct search *s = g_new(struct search,1);
     *s = (struct search){ g_object_ref(w->doc), g_object_ref(w->doc->chunk),
			   func, w->doc->cursorpos };
     worker_run(w->statusbar,zerocrossing_proc,zerocrossing_done,s);
}

static void cursor_findzerocrossing_leftall(GSimpleAction *action,
					    GVariant *parameter,
					    gpointer user_data)
{
     find_zerocrossing(MAINWINDOW(user_data),chunk_zero_crossing_all_reverse);
}

static void cursor_findzerocrossing_rightall(GSimpleAction *action,
					    GVariant *parameter,
					    gpointer user_data)
{
     find_zerocrossing(MAINWINDOW(user_data),chunk_zero_crossing_all_forward);
}

static void cursor_findzerocrossing_leftany(GSimpleAction *action,
					    GVariant *parameter,
					    gpointer user_data)
{
     find_zerocrossing(MAINWINDOW(user_data),chunk_zero_crossing_any_reverse);
}

static void cursor_findzerocrossing_rightany(GSimpleAction *action,
					    GVariant *parameter,
					    gpointer user_data)
{
     find_zerocrossing(MAINWINDOW(user_data),chunk_zero_crossing_any_forward);
}

static Chunk *byteswap_proc(Chunk *chunk, StatusBar *bar, 
			    gpointer user_data)
{
     return chunk_byteswap(chunk);
}

static void effects_byteswap(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     document_run(MAINWINDOW(user_data)->doc,byteswap_proc,TRUE,NULL,NULL);
}

static Chunk *fadein_proc(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     return chunk_volume_ramp(chunk,0.0,1.0,dither_editing,bar);
}

static Chunk *fadeout_proc(Chunk *chunk, StatusBar *bar, gpointer user_data)
{
     return chunk_volume_ramp(chunk,1.0,0.0,dither_editing,bar);
}

static void effects_fadein(GSimpleAction *action, GVariant *parameter,
			   gpointer user_data)
{
     document_run(MAINWINDOW(user_data)->doc,fadein_proc,TRUE,NULL,NULL);
}

static void effects_fadeout(GSimpleAction *action, GVariant *parameter,
			    gpointer user_data)
{
     document_run(MAINWINDOW(user_data)->doc,fadeout_proc,TRUE,NULL,NULL);
}

static void effects_dialog(GSimpleAction *action, GVariant *parameter,
			   gpointer user_data)
{
     mainwindow_show_effect_dialog(MAINWINDOW(user_data),NULL);     
}

static void file_recent(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     gchar *fn;
     fn = g_strdup(g_list_nth_data(recent_filenames,
				   g_variant_get_int32(parameter)));
     mainwindow_open(MAINWINDOW(user_data),fn,TRUE,NULL,NULL);
     g_free(fn);
}

static void mixer_launch(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{
     launch_mixer();
}

static void loopmode_toggle(GSimpleAction *action, GVariant *value,
			    gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_simple_action_set_state(action,value);
     w->loopmode = g_variant_get_boolean(value);
     inifile_set_gboolean("loopMode", w->loopmode);
}

static void followmode_toggle(GSimpleAction *action, GVariant *value,
			      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_simple_action_set_state(action,value);
     w->followmode = g_variant_get_boolean(value);
     if (w->doc != NULL)
	  document_set_followmode(w->doc, w->followmode);
     inifile_set_gboolean("followMode", w->followmode);
}

static void bouncemode_toggle(GSimpleAction *action, GVariant *value,
			      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_simple_action_set_state(action,value);
     w->bouncemode = g_variant_get_boolean(value);
     inifile_set_gboolean("bounceMode", w->bouncemode);
}

/* What a command needs to be enabled. All except the clipboard and the input also
 * imply that a file is loaded. */
enum {
     NEED_FILE = 1, NEED_SELECTION = 2, NEED_CLIPBOARD = 4, NEED_UNDO = 8,
     NEED_REDO = 16, NEED_ZOOM = 32, NEED_PLAYBACK = 64
};

/* The menus are in mainwindow.ui */
static const Command commands[] = {
     { NULL, "<control>O", 0, { "open", file_open } },
     { NULL, "<control>S", NEED_FILE, { "save", file_save } },
     { NULL, NULL, NEED_FILE, { "save-as", file_saveas } },
     { NULL, "<control>U", NEED_SELECTION,
       { "save-selection", file_saveselection } },
     { NULL, NULL, 0, { "close", file_close } },
     { NULL, NULL, 0, { "exit", file_exit } },
     { NULL, "<control>Z", NEED_UNDO, { "undo", edit_undo } },
     { NULL, "<shift><control>Z", NEED_REDO, { "redo", edit_redo } },
     { NULL, "<control>X", NEED_SELECTION, { "cut", edit_cut } },
     { NULL, "<control>C", NEED_SELECTION, { "copy", edit_copy } },
     { NULL, "<control>V", NEED_CLIPBOARD, { "paste", edit_paste } },
     { NULL, NULL, NEED_CLIPBOARD, { "paste-over", edit_pasteover } },
     { NULL, NULL, NEED_CLIPBOARD, { "mix-paste", edit_mixpaste } },
     { NULL, NULL, NEED_FILE, { "insert-silence", edit_insertsilence } },
     { NULL, NULL, NEED_CLIPBOARD, { "paste-to-new", edit_pastetonew } },
     { NULL, NULL, NEED_SELECTION, { "crop", edit_crop } },
     { NULL, "<control>D Delete", NEED_SELECTION, { "delete", edit_delete } },
     { NULL, NULL, NEED_SELECTION, { "silence-selection", edit_silence } },
     { NULL, "<control>A", NEED_FILE, { "select-all", edit_selectall } },
     { NULL, NULL, NEED_FILE, { "select-none", edit_selectnone } },
     { NULL, NULL, NEED_CLIPBOARD, { "clear-clipboard", edit_clearclipboard } },
     { NULL, "<control>P", 0, { "preferences", edit_preferences } },
     { NULL, NULL, NEED_ZOOM, { "zoom-in", view_zoomin } },
     { NULL, NULL, NEED_ZOOM, { "zoom-out", view_zoomout } },
     { NULL, NULL, NEED_SELECTION,
       { "zoom-to-selection", view_zoomtoselection } },
     { NULL, NULL, NEED_FILE, { "zoom-all", view_zoomall } },
     { NULL, NULL, NEED_FILE,
       { "time-scale", NULL, NULL, "false", view_option } },
     { NULL, NULL, NEED_FILE,
       { "horizontal-zoom", NULL, NULL, "false", view_option } },
     { NULL, NULL, NEED_FILE,
       { "vertical-zoom", NULL, NULL, "false", view_option } },
     { NULL, NULL, NEED_FILE,
       { "speed-slider", NULL, NULL, "false", view_option } },
     { NULL, NULL, NEED_FILE,
       { "slider-labels", NULL, NULL, "false", view_option } },
     { NULL, NULL, NEED_FILE,
       { "buffer-position", NULL, NULL, "false", view_option } },
     { NULL, "<control>Q", NEED_FILE,
       { "set-selection-start", edit_selstartcursor } },
     { NULL, "<control>W", NEED_FILE,
       { "set-selection-end", edit_selendcursor } },
     { NULL, "<control>H", NEED_FILE,
       { "move-to-beginning", cursor_moveto_beginning } },
     { NULL, "<control>J", NEED_FILE, { "move-to-end", cursor_moveto_end } },
     { NULL, "<control>K", NEED_FILE,
       { "move-to-selection-start", cursor_moveto_selstart } },
     { NULL, "<control>L", NEED_FILE,
       { "move-to-selection-end", cursor_moveto_selend } },
     { NULL, "H", NEED_FILE, { "move-left", cursor_move_left } },
     { NULL, "J", NEED_FILE, { "move-right", cursor_move_right } },
     { NULL, "K", NEED_FILE, { "move-left-sample", cursor_move_leftsample } },
     { NULL, "L", NEED_FILE, { "move-right-sample", cursor_move_rightsample } },
     { NULL, "Y", NEED_FILE,
       { "zero-crossing-left-all", cursor_findzerocrossing_leftall } },
     { NULL, "U", NEED_FILE,
       { "zero-crossing-right-all", cursor_findzerocrossing_rightall } },
     { NULL, "I", NEED_FILE,
       { "zero-crossing-left-any", cursor_findzerocrossing_leftany } },
     { NULL, "O", NEED_FILE,
       { "zero-crossing-right-any", cursor_findzerocrossing_rightany } },
     { NULL, "<control>G", NEED_FILE,
       { "position-cursor", edit_positioncursor } },
     { NULL, NULL, NEED_FILE | WHILE_BUSY, { "play", edit_play } },
     { NULL, NULL, NEED_FILE | WHILE_BUSY, { "play-all", edit_playall } },
     { NULL, NULL, NEED_SELECTION | WHILE_BUSY,
       { "play-selection", edit_playselection } },
     { NULL, NULL, NEED_FILE | WHILE_BUSY, { "stop", edit_stop } },
     { NULL, "F12", 0, { "record", edit_record } },
     { NULL, NULL, NEED_FILE, { "fade-in", effects_fadein } },
     { NULL, NULL, NEED_FILE, { "fade-out", effects_fadeout } },
     { NULL, "<control>N", NEED_FILE, { "normalize", effects_normalize } },
     { NULL, NULL, NEED_FILE, { "normalize-to", effects_normalizeto } },
     { NULL, NULL, NEED_FILE, { "volume", effects_volume } },
     { NULL, NULL, NEED_FILE, { "convert-samplerate", effects_samplerate } },
     { NULL, NULL, NEED_FILE, { "convert-sample-format", effects_samplesize } },
     { NULL, NULL, NEED_FILE, { "byte-swap", effects_byteswap } },
     { NULL, NULL, NEED_FILE, { "mix-to-mono", effects_mixchannels } },
     { NULL, NULL, NEED_FILE, { "add-channel", effects_splitchannel } },
     { NULL, NULL, NEED_FILE, { "map-channels", effects_mapchannels } },
     { NULL, NULL, NEED_FILE, { "combine-channels", effects_combinechannels } },
     { NULL, NULL, NEED_FILE, { "add-channels-from-file", effects_sandwich } },
     { NULL, NULL, NEED_FILE, { "speed", effects_speed } },
     { NULL, NULL, NEED_FILE, { "pipe", effects_pipe } },
     { NULL, "<control>E", NEED_FILE, { "effects", effects_dialog } },
#ifdef SHOW_DEBUG_MENU
     { NULL, NULL, 0, { "debug-dummy", debug_dummy } },
     { NULL, NULL, 0, { "debug-dummy-fp", debug_dummy2 } },
     { NULL, NULL, 0, { "debug-check-opencount", debug_checkoc } },
     { NULL, NULL, 0, { "debug-chunk-info", debug_chunkinfo } },
#endif
     { NULL, "F1", 0, { "documentation", help_readme } },
     { NULL, NULL, 0, { "shortcuts", help_shortcuts } },
     { NULL, NULL, 0, { "about", help_about } },
     /* The menus with recent files are created by update_recent_menu */
     { NULL, NULL, 0, { "open-recent", file_recent, "i" } },
     /* The buttons. The first one plays everything if nothing is selected. The other
      * one needs playback, while the menu and the key also move the cursor. */
     { NULL, NULL, NEED_FILE | WHILE_BUSY,
       { "play-selection-or-all", edit_playselection } },
     { NULL, NULL, NEED_PLAYBACK | WHILE_BUSY, { "stop-playing", edit_stop } },
     { NULL, NULL, WHILE_BUSY,
       { "loop", NULL, NULL, "false", loopmode_toggle } },
     { NULL, NULL, WHILE_BUSY,
       { "follow", NULL, NULL, "false", followmode_toggle } },
     { NULL, NULL, WHILE_BUSY,
       { "auto-return", NULL, NULL, "false", bouncemode_toggle } },
     { NULL, NULL, WHILE_BUSY, { "mixer", mixer_launch } }
};

/* Enables what can be used with the current document and clipboard */
static void update_actions(Mainwindow *w)
{
     Document *d = w->doc;
     guint available = 0;

     if (clipboard != NULL) available |= NEED_CLIPBOARD;
     if (d != NULL) {
	  if (playing_document == d) available |= NEED_PLAYBACK;
	  available |= NEED_FILE;
	  if (d->selstart != d->selend) available |= NEED_SELECTION;
	  if (document_can_undo(d)) available |= NEED_UNDO;
	  if (document_can_redo(d)) available |= NEED_REDO;
	  if (d->viewend-d->viewstart < d->chunk->length ||
	      d->chunk->length > gtk_widget_get_width(GTK_WIDGET(w->view)))
	       available |= NEED_ZOOM;
     }
     /* A short operation doesn't show its progress and must not make the buttons
      * flicker */
     commands_set_enabled(G_ACTION_MAP(w),commands,ARRAY_LENGTH(commands),
			  available,preferences != NULL ||
			  gtk_widget_get_visible(GTK_WIDGET(w->statusbar)));

     gtk_widget_set_sensitive(w->hzoom_slider,d != NULL);
     gtk_widget_set_sensitive(w->vzoom_slider,d != NULL);
     gtk_widget_set_sensitive(w->speed_slider,d != NULL &&
			      inifile_get_gboolean("varispeed",TRUE));
}

static void set_action_state(Mainwindow *w, const gchar *name, gboolean state)
{
     GAction *a = g_action_map_lookup_action(G_ACTION_MAP(w),name);
     g_simple_action_set_state(G_SIMPLE_ACTION(a),
			       g_variant_new_boolean(state));
}

static void create_actions(Mainwindow *w)
{
     commands_add_actions(G_ACTION_MAP(w),commands,ARRAY_LENGTH(commands),w);

     set_action_state(w,"time-scale",
		      inifile_get_gboolean(INI_SETTING_TIMESCALE,
					   INI_SETTING_TIMESCALE_DEFAULT));
     set_action_state(w,"horizontal-zoom",
		      inifile_get_gboolean(INI_SETTING_HZOOM,
					   INI_SETTING_HZOOM_DEFAULT));
     set_action_state(w,"vertical-zoom",
		      inifile_get_gboolean(INI_SETTING_VZOOM,
					   INI_SETTING_VZOOM_DEFAULT));
     set_action_state(w,"speed-slider",
		      inifile_get_gboolean(INI_SETTING_SPEED,
					   INI_SETTING_SPEED_DEFAULT));
     set_action_state(w,"slider-labels",
		      inifile_get_gboolean(INI_SETTING_SLABELS,
					   INI_SETTING_SLABELS_DEFAULT));
     set_action_state(w,"buffer-position",
		      inifile_get_gboolean(INI_SETTING_BUFPOS,
					   INI_SETTING_BUFPOS_DEFAULT));
     w->loopmode = inifile_get_gboolean("loopMode",FALSE);
     set_action_state(w,"loop",w->loopmode);
     w->followmode = inifile_get_gboolean("followMode",FALSE);
     set_action_state(w,"follow",w->followmode);
     w->bouncemode = inifile_get_gboolean("bounceMode",FALSE);
     set_action_state(w,"auto-return",w->bouncemode);
}

void mainwindow_register_shortcuts(GtkApplication *app)
{
     gchar *c,**v;
     guint i;

     for (i=0; i<ARRAY_LENGTH(commands); i++) {
	  if (commands[i].accels == NULL) continue;
	  c = g_strconcat("win.",commands[i].entry.name,NULL);
	  v = g_strsplit(commands[i].accels," ",0);
	  gtk_application_set_accels_for_action(app,c,(const gchar **)v);
	  g_strfreev(v);
	  g_free(c);
     }
}

gboolean mainwindow_selftest(void)
{
     GBytes *b = g_resources_lookup_data
	  ("/io/github/malespiaut/mhwaveedit/mainwindow.ui",0,NULL);
     const gchar *ui = g_bytes_get_data(b,NULL),*c,*d;
     gchar *s;
     gboolean result = FALSE;
     guint i;
     /* Can the user reach every command? */
     for (i=0; i<ARRAY_LENGTH(commands); i++) {
	  s = g_strdup_printf(">win.%s<",commands[i].entry.name);
	  if (strstr(ui,s) == NULL && !g_str_has_prefix(s,">win.debug-") &&
	      strcmp(s,">win.open-recent<") != 0) {
	       printf("No menu item or button for %s\n",s);
	       result = TRUE;
	  }
	  g_free(s);
     }
     /* Do the menu items and buttons have commands? */
     for (c=ui; (c=strstr(c,">win.")) != NULL; c=d) {
	  c += strlen(">win.");
	  d = strchr(c,'<');
	  for (i=0; i<ARRAY_LENGTH(commands); i++)
	       if (strlen(commands[i].entry.name) == d-c && 
		   !strncmp(c,commands[i].entry.name,d-c)) break;
	  if (i == ARRAY_LENGTH(commands)) {
	       printf("No command %.*s\n",(int)(d-c),c);
	       result = TRUE;
	  }
     }
     g_bytes_unref(b);
     return result;
}

static void create_menus(Mainwindow *w)
{
     GtkMenuButton *buttons[] = { w->effects_button, w->selection_button, 
				  w->cursor_button, w->view_button };
     const gchar *label;
     GMenuModel *menu;
     GMenu *open = g_menu_new();
     guint i;
#ifdef SHOW_DEBUG_MENU
     GMenu *debug = g_menu_new();
     g_menu_append(debug,_("Dummy effect"),"win.debug-dummy");
     g_menu_append(debug,_("Dummy effect FP"),"win.debug-dummy-fp");
     g_menu_append(debug,_("Check opencount"),"win.debug-check-opencount");
     g_menu_append(debug,_("Dump chunk info"),"win.debug-chunk-info");
     g_menu_append_submenu(w->main_menu,_("Debug"),G_MENU_MODEL(debug));
     g_object_unref(debug);
#endif
     /* The menus that have no button of their own in a narrow window. In a very
      * narrow window, this includes the effects. */
     for (i=0; i<ARRAY_LENGTH(buttons); i++) {
	  label = gtk_menu_button_get_label(buttons[i]);
	  menu = gtk_menu_button_get_menu_model(buttons[i]);
	  g_menu_append_submenu(w->most_menu,label,menu);
	  if (i > 0) g_menu_append_submenu(w->more_menu,label,menu);
     }
     update_recent_menu();
     g_menu_append_section(open,_("Recent Files"),G_MENU_MODEL(recent_menu));
     adw_split_button_set_menu_model(w->open_button,G_MENU_MODEL(open));
     g_object_unref(open);
}

/* AdwSplitButton doesn't pass this property on to the buttons in it */
static void no_focus_on_click(AdwSplitButton *button)
{
     GtkWidget *c;
     for (c=gtk_widget_get_first_child(GTK_WIDGET(button)); c!=NULL; 
	  c=gtk_widget_get_next_sibling(c))
	  gtk_widget_set_focus_on_click(c,FALSE);
}

/* Shows a zoom factor in at most 6 characters */
static void set_zoom_label(GtkLabel *label, gdouble f)
{
     gchar c[32];
     if (f < 10000.0) 
	  g_snprintf(c,sizeof(c),"%.*f×",f < 9.95 ? 1 : 0,f);
     else
	  g_snprintf(c,sizeof(c),"%.0fk×",f/1000.0);
     gtk_label_set_text(label,c);
}

static void mainwindow_view_changed(Document *d, gpointer user_data)
{
     gdouble max_samp,min_samp,current_samp;
     gdouble page_size = d->viewend - d->viewstart, zoom_page = 0.2;
     Mainwindow *w = MAINWINDOW(user_data);
     gtk_adjustment_configure ( w->view_adj, d->viewstart, 0, d->chunk->length,
				16, page_size / 2, page_size );
     max_samp = w->doc->chunk->length;
     min_samp = gtk_widget_get_width(GTK_WIDGET(w->view));
     current_samp = w->doc->viewend - w->doc->viewstart;
     if (current_samp <= min_samp) {
	  if (current_samp < w->doc->chunk->length) {
	       /* We are zoomed in as far as the slider allows, or longer, so 
		* set it to max */
	       w->zoom_pos = 1.0;
	  } else {
	       /* We're viewing the whole chunk and can't zoom in or out */
	       w->zoom_pos = 0.0;
	       /* GtkScale divides by the rest of the range */
	       zoom_page = 1.2 - 1e-9;
	  }
     } else
	  w->zoom_pos = log(current_samp/max_samp)/log(min_samp/max_samp);
     set_zoom_label(w->hzoom_label,
		    current_samp > 0.0 ? max_samp/current_samp : 1.0);
     gtk_adjustment_set_page_size(w->zoom_adj,zoom_page);
     gtk_adjustment_set_value(w->zoom_adj,w->zoom_pos);
     update_desc(w);
     update_actions(w);
}

static void mainwindow_selection_changed(Document *d, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     update_desc ( w );
     update_actions(w);
}

static void mainwindow_cursor_changed(Document *d, gboolean rolling, 
				      gpointer user_data)
{
     update_desc(MAINWINDOW(user_data));
}

/* The slider and the commands for zoom depend on the width */
static void view_resized(ChunkView *view, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     if (w->doc != NULL) mainwindow_view_changed(w->doc,w);
}

static void mainwindow_state_changed(Document *d, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     fix_title(w);
     update_desc(w);     
     mainwindow_view_changed(d,user_data);
}

static void mainwindow_value_changed(GtkAdjustment *adjustment, 
				     gpointer user_data)
{
     Document *d = MAINWINDOW(user_data)->doc;
     off_t s,e;
     gdouble value = gtk_adjustment_get_value(adjustment);
     s = (off_t)value;
     e = (off_t)(value + gtk_adjustment_get_page_size(adjustment));
     /* Set by mainwindow_view_changed */
     if (s == d->viewstart && e == d->viewend) return;
     /* Due to rounding, these can become out of range.  */
     if (s < 0) s = 0;
     if (e <= s) e = s+1; else if (e > d->chunk->length) e = d->chunk->length;
     document_set_view(d, s, e);
}

static void mainwindow_zoom_changed(GtkAdjustment *adjustment, 
				    gpointer user_data)
{
     gboolean follow_cursor;
     gdouble max_samp,min_samp,target_samp,current_samp;
     Mainwindow *w = MAINWINDOW(user_data);
     gdouble value = gtk_adjustment_get_value(adjustment);

     /* puts("mainwindow_zoom_changed"); */
     /* Set by mainwindow_view_changed. A flag isn't enough: if the user moved
      * the slider, GTK runs this function again after it returns. */
     if (fabs(value - w->zoom_pos) < 1e-6) return;
     current_samp = w->doc->viewend - w->doc->viewstart;
     min_samp = gtk_widget_get_width(GTK_WIDGET(w->view));
     max_samp = w->doc->chunk->length;
     target_samp = max_samp * pow(min_samp/max_samp,value);
     follow_cursor = target_samp <= current_samp;
     document_zoom(w->doc,current_samp/target_samp,follow_cursor);
}

static void mainwindow_vertical_zoom_changed(GtkAdjustment *adjustment,
					     gpointer user_data)
{
     gfloat s;
     Mainwindow *w = MAINWINDOW(user_data);
     gdouble value = gtk_adjustment_get_value(adjustment);
     s = pow(100.0, value);
     chunk_view_set_scale(w->view, s);
     set_zoom_label(w->vzoom_label,s);
}

static void mainwindow_speed_changed(GtkAdjustment *adjustment,
				     gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     gchar c[32];
     gfloat f;
     f = gtk_adjustment_get_value(adjustment);
     if (w->doc == playing_document)
	  player_set_speed(f);
     g_snprintf(c,sizeof(c),"%d%%",(int)(f*100.0+0.5));
     gtk_label_set_text(w->speed_label,c);
}

static void dc_func(gchar *label, off_t pos, gpointer fud)
{
     off_t *ud = (off_t *)fud;
     if (pos < ud[0] && pos > ud[1]) ud[1] = pos;
     else if (pos > ud[0] && pos < ud[2]) ud[2] = pos;
}

static void mainwindow_view_double_click(ChunkView *view, off_t *sample, 
					 gpointer user_data)
{
     Mainwindow *wnd = MAINWINDOW(user_data);
     off_t o[3] = { *sample, 0, wnd->doc->chunk->length };               
     document_foreach_mark(wnd->doc,dc_func,o);
     document_set_selection(wnd->doc,o[1],o[2]);
}

/* A right click resets the slider */
static void reset_slider(GtkGesture *gesture, gint n_press, gdouble x, gdouble y, 
			 gpointer user_data)
{
     GtkWidget *w = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
     gtk_gesture_set_state(gesture,GTK_EVENT_SEQUENCE_CLAIMED);
     gtk_range_set_value(GTK_RANGE(w),
			 w == MAINWINDOW(user_data)->speed_slider ? 1.0 : 0.0);
}

/* Connects an id in mainwindow.ui to the field with the same name */
#define BIND(field) gtk_widget_class_bind_template_child(wc,Mainwindow,field)

static void mainwindow_class_init(MainwindowClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = mainwindow_dispose;
     GTK_WINDOW_CLASS(klass)->close_request = mainwindow_close_request;
     g_type_ensure(chunk_view_get_type());
     g_type_ensure(status_bar_get_type());
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/mainwindow.ui");
     BIND(title);
     BIND(open_button);
     BIND(edit_tools);
     BIND(paste_button);
     BIND(selection_button);
     BIND(cursor_button);
     BIND(view_button);
     BIND(effects_button);
     BIND(main_menu);
     BIND(more_menu);
     BIND(most_menu);
     BIND(stack);
     BIND(empty_page);
     BIND(toasts);
     BIND(view);
     BIND(view_adj);
     BIND(zoom_adj);
     BIND(vertical_zoom_adj);
     BIND(speed_adj);
     BIND(hzoom_box);
     BIND(vzoom_box);
     BIND(speed_box);
     BIND(hzoom_slider);
     BIND(vzoom_slider);
     BIND(speed_slider);
     BIND(hzoom_label);
     BIND(vzoom_label);
     BIND(speed_label);
     BIND(statusbar);
     BIND(transport);
     BIND(cursor_label);
     BIND(sel_label);
     BIND(view_label);
     gtk_widget_class_bind_template_callback(wc,mainwindow_value_changed);
     gtk_widget_class_bind_template_callback(wc,mainwindow_zoom_changed);
     gtk_widget_class_bind_template_callback(wc,mainwindow_vertical_zoom_changed);
     gtk_widget_class_bind_template_callback(wc,mainwindow_speed_changed);
     gtk_widget_class_bind_template_callback(wc,mainwindow_view_double_click);
     gtk_widget_class_bind_template_callback(wc,view_resized);
     gtk_widget_class_bind_template_callback(wc,reset_slider);
}

static void set_vzoom_limit(Mainwindow *w)
{
     gdouble value = gtk_adjustment_get_value(w->vertical_zoom_adj);
     guint32 vzoom_max = inifile_get_guint32("vzoomMax",100);
     if (vzoom_max < 1 || vzoom_max > MAINWINDOW_VZOOM_MAX) vzoom_max = 100;
     gtk_adjustment_set_upper(w->vertical_zoom_adj,
			      0.2 + log(vzoom_max) / log(100.0));
     gtk_adjustment_set_value(w->vertical_zoom_adj,value); /* May be too high */
}

static void mainwindow_init(Mainwindow *obj)
{
     GtkEventController *keys;
     GtkDropTargetAsync *target;

     if (!window_geometry_stack_inited) {
	  if (inifile_get_gboolean("useGeometry",FALSE))
	       window_geometry_stack = 
		    geometry_stack_from_inifile("windowGeometry");
	  window_geometry_stack_inited = TRUE;
	  load_recent();
	  recent_menu = g_menu_new();
     }

     gtk_widget_init_template(GTK_WIDGET(obj));

     keys = gtk_event_controller_key_new();
     /* Before the focused widget */
     gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
     g_signal_connect(keys,"key-pressed",G_CALLBACK(mainwindow_keypress),obj);
     gtk_widget_add_controller(GTK_WIDGET(obj),keys);

     set_vzoom_limit(obj);

     g_signal_connect(obj->statusbar,"progress_begin",G_CALLBACK(procstart),
		      obj);
     /* An operation can end after the window is gone */
     g_signal_connect_object(obj->statusbar,"progress_end",
			     G_CALLBACK(procend),obj,G_CONNECT_DEFAULT);
     g_signal_connect_object(obj->statusbar,"notify::visible",
			     G_CALLBACK(update_actions),obj,G_CONNECT_SWAPPED);
     obj->sensitive = TRUE;
     obj->shown_max = -1;

     create_actions(obj);
     create_menus(obj);
     no_focus_on_click(obj->open_button);
     no_focus_on_click(obj->paste_button);
     fix_title(obj);
     update_page(obj);
     update_view_options(obj);
     g_signal_emit_by_name(obj->speed_adj,"value-changed");
     g_signal_emit_by_name(obj->vertical_zoom_adj,"value-changed");
     update_actions(obj);

     geometry_stack_pop(&window_geometry_stack,NULL,GTK_WINDOW(obj));

     /* Setup drag'n'drop target */
     target = gtk_drop_target_async_new(gdk_content_formats_new(drop_types,1),
					GDK_ACTION_COPY);
     g_signal_connect(obj,"notify::visible-dialog",
		      G_CALLBACK(visible_dialog_changed),target);
     g_signal_connect(target,"drop",G_CALLBACK(mainwindow_drop),obj);
     gtk_widget_add_controller(GTK_WIDGET(obj),GTK_EVENT_CONTROLLER(target));
#ifdef HAVE_GTK_X11
     g_signal_connect(obj,"realize",G_CALLBACK(mainwindow_realize),NULL);
#endif
}

GtkWidget *mainwindow_new(void)
{
     return GTK_WIDGET( g_object_new(mainwindow_get_type(),"application",
				     g_application_get_default(),NULL) );
}

void mainwindow_new_with_file(char *filename, gboolean log, DocumentLoaded done,
			      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(mainwindow_new());
     gchar *d = make_filename_rooted(filename);
     mainwindow_open(w,d,log,done,user_data);
     g_free(d);
     gtk_window_present(GTK_WINDOW(w));
}

GtkWidget *mainwindow_new_with_document(Document *d)
{
     return GTK_WIDGET(mainwindow_set_document(MAINWINDOW(mainwindow_new()),d,
					       NULL));
}

static void settings_changed(Mainwindow *w)
{
     w->shown_max = -1; /* The format of the times may have changed */
     update_desc(w);
     fix_title(w); /* The tooltip has the length */
     set_vzoom_limit(w);
     update_actions(w); /* Sets the sensitivity of the speed slider */
     chunk_view_force_repaint(w->view);
}

void mainwindow_settings_changed(void)
{     
     update_recent_menu();
     list_object_foreach(mainwindow_objects,(GFunc)settings_changed,NULL);
}

static void reload_view(Mainwindow *w)
{
     chunk_view_reload(w->view);
}

void mainwindow_reload_views(void)
{
     list_object_foreach(mainwindow_objects,(GFunc)reload_view,NULL);
}

void mainwindow_repaint_views(void)
{
     GList *l;          
     for (l=mainwindow_objects->list; l!=NULL; l=l->next) {
	  chunk_view_force_repaint(MAINWINDOW(l->data)->view);
     }
}
