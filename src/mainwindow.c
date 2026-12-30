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
#include <gtk/gtk.h>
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

#include "button_open.xpm"
#include "button_save.xpm"
#include "button_undo.xpm"
#include "button_redo.xpm"
#include "button_cut.xpm"
#include "button_copy.xpm"
#include "button_paste.xpm"
#include "button_pasteover.xpm"
#include "button_delete.xpm"
#include "button_cursorstart.xpm"
#include "button_cursorend.xpm"
#include "button_play.xpm"
#include "button_playselection.xpm"
#include "button_stop.xpm"
#include "button_loop.xpm"
#include "button_follow.xpm"
#include "button_record.xpm"
#include "button_mixer.xpm"
#include "button_bounce.xpm"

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

static gboolean window_geometry_stack_inited = FALSE;
static GSList *window_geometry_stack = NULL;
static GList *recent_filenames = NULL;
static GMenu *recent_menu = NULL; /* Shared by all windows */
G_DEFINE_TYPE(Mainwindow,mainwindow,GTK_TYPE_APPLICATION_WINDOW)

static Chunk *clipboard = NULL;
gboolean autoplay_mark_flag = FALSE;
gboolean varispeed_reset_flag = FALSE;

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
     gchar *c,*d,**v;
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
	  c = g_strdup_printf("%d. %s",i+1,d);
	  g_free(d);
	  item = g_menu_item_new(c,NULL);
	  g_free(c);
	  g_menu_item_set_action_and_target(item,"win.open-recent","i",i);
	  g_menu_append_item(recent_menu,item);
	  g_object_unref(item);
     }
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

static void update_desc(Mainwindow *w);

static void update_actions(Mainwindow *w);

/* This function makes the window un-sensitive and brings it to front.*/
static void procstart(StatusBar *bar, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     mainwindow_set_sensitive(w,FALSE);
     w->esc_pressed_flag = FALSE;
     gtk_window_present(GTK_WINDOW(w));
     /* The other windows can't be used during the operation */
     gtk_window_set_modal(GTK_WINDOW(w),TRUE);
}

static void procend(StatusBar *bar, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     mainwindow_set_sensitive(w,TRUE);
     mainwindow_update_texts();
     gtk_window_set_modal(GTK_WINDOW(w),FALSE);
}

static void fix_title(Mainwindow *wnd)
{
     gchar *c;
     if (wnd->doc != NULL) {
	  c = g_strdup_printf ( _("mhWaveEdit: %s (%s): %d Hz, %s"),
				wnd->doc->titlename,
				chunk_get_time(wnd->doc->chunk,
					       wnd->doc->chunk->length,
					       NULL),
				wnd->doc->chunk->format.samplerate,
				sampletype_name(&(wnd->doc->chunk->format)));
     } else 
	  c = g_strdup(PROGRAM_VERSION_STRING);
     gtk_window_set_title ( GTK_WINDOW ( wnd ), c );
     g_free ( c );
}

static void update_desc(Mainwindow *w)
{
     /* This would end the progress mode. procend() updates it afterwards. */
     if (!w->sensitive) return;
     if (w->doc != NULL)
	  status_bar_set_info(w->statusbar,w->doc->cursorpos,
			      (playing_document==w->doc),w->doc->viewstart,
			      w->doc->viewend,w->doc->selstart,
			      w->doc->selend,
			      w->doc->chunk->format.samplerate,
			      w->doc->chunk->length);
     else
	  status_bar_reset(w->statusbar);
			      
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

static void save_file(struct question *q)
{
     Mainwindow *w = q->w;
     void (*done)(Mainwindow *w) = q->done;
     gboolean b;
     Chunk *c;
     if (!question_valid(q)) {
	  question_free(q);
	  return;
     }
     /* Another window may have the focus. A modal one becomes the parent of the
      * messages. */
     gtk_window_set_modal(GTK_WINDOW(w),TRUE);
     if (q->selection) {
	  c = chunk_get_part(w->doc->chunk,w->doc->selstart,
			     w->doc->selend-w->doc->selstart);
	  b = chunk_save(c,q->filename,q->type_id,q->use_defs,dither_editing,
			 w->statusbar);
	  object_sink(c);
     } else
	  b = document_save(w->doc,q->filename,q->type_id,q->use_defs);
     gtk_window_set_modal(GTK_WINDOW(w),FALSE);
     if (!b) {
	  inifile_set("lastSaveFile",q->filename);
	  if (!q->selection) recent_file(q->filename);
     }
     g_object_ref(w);
     question_free(q);
     if (!b && done != NULL) done(w);
     g_object_unref(w);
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
     G_OBJECT_CLASS(mainwindow_parent_class)->dispose(obj);
     g_clear_weak_pointer(&MAINWINDOW(obj)->last_focus);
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
}

/* This can't wait for dispose, which may come too late or never. GTK 4.24
 * doesn't release the target widget of an event if the event starts a main loop
 * in which the same event controller handles another one. */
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
	  g_application_quit(g_application_get_default());
	  geometry_stack_save_to_inifile("windowGeometry",
					 window_geometry_stack);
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

/* Returns the menu or menu bar that has the keyboard focus, or NULL */
static GtkWidget *focused_menu(Mainwindow *w)
{
     GtkWidget *f = gtk_window_get_focus(GTK_WINDOW(w));
     GtkWidget *menu = focused_popover(GTK_WIDGET(w));
     if (menu == NULL && f != NULL)
	  menu = gtk_widget_get_ancestor(f,GTK_TYPE_POPOVER_MENU_BAR);
     return menu;
}

static void mainwindow_focus_changed(Mainwindow *w)
{
     if (focused_menu(w) == NULL)
	  g_set_weak_pointer(&w->last_focus,
			     gtk_window_get_focus(GTK_WINDOW(w)));
}

/* GTK leaves the focus in the menu bar when a menu is closed */
static gboolean leave_menu_bar(gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     if (focused_menu(w) == w->menubar) {
	  gtk_widget_unset_state_flags(gtk_window_get_focus(GTK_WINDOW(w)),
				       GTK_STATE_FLAG_SELECTED);
	  gtk_window_set_focus(GTK_WINDOW(w),w->last_focus);
     }
     g_object_unref(w);
     return FALSE;
}

static void menu_closed(Mainwindow *w)
{
     /* Another menu may open now */
     g_idle_add(leave_menu_bar,g_object_ref(w));
}

static gboolean mainwindow_keypress(GtkEventControllerKey *controller, 
				    guint keyval, guint keycode,
				    GdkModifierType state, gpointer user_data)
{     
     Mainwindow *w = MAINWINDOW(user_data);
     GtkWidget *menu;
     off_t o;
     /* printf("%d\n",keyval); */
     if (!w->sensitive) {
	  if (keyval == GDK_KEY_Escape) 
	       status_bar_break_progress(w->statusbar);
	  return TRUE;
     }
     menu = focused_menu(w);
     if (menu != NULL) {
	  if (menu == w->menubar && keyval == GDK_KEY_Escape) {
	       menu_closed(w);
	       return TRUE;
	  }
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

static gboolean mainwindow_drop(GtkDropTargetAsync *target, GdkDrop *gdkdrop,
				gdouble x, gdouble y, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     struct drop *drop;
     if (worker_busy()) return FALSE;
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

static void mainwindow_class_init(MainwindowClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = mainwindow_dispose;
     GTK_WINDOW_CLASS(klass)->close_request = mainwindow_close_request;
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

void mainwindow_set_speed_sensitive(gboolean sensitive)
{
     GList *l;
     Mainwindow *w;
     for (l=mainwindow_objects->list;l!=NULL;l=l->next) {
	  w = MAINWINDOW(l->data);
	  gtk_widget_set_sensitive(w->speed_slider,sensitive);
     }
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
     gint32 slen;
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


gboolean mainwindow_update_caches(void)
{
     static guint last = 0;
     guint i,s;
     Mainwindow *wnd;

     s = list_object_get_size(mainwindow_objects);
     if (s == 0) return FALSE;
     if (last >= s) last=0;
     i = last+1;
     while (1) {	  
	  if (i >= s) i = 0;
	  wnd = MAINWINDOW(list_object_get(mainwindow_objects, i));
	  if (chunk_view_update_cache(wnd->view)) { last = i; return TRUE; }
	  if (i == last) return FALSE;
	  i++;
     }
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

static void help_readme(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     GtkWidget *window,*notebook,*frame,*label,*button,*box1,*box2;
     int i;
     GtkWidget *scrolledwindow1, *viewport1, *label2;
     gchar *c;
     Mainwindow *mw = MAINWINDOW(user_data);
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

     /* Show default page (defined in help.h) */
     gtk_notebook_set_current_page (GTK_NOTEBOOK(notebook),HELP_PAGE_DEFAULT);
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
     Mainwindow *w = MAINWINDOW(user_data);
     if (w->doc->selstart == w->doc->selend) 
	  document_set_selection(w->doc,w->doc->cursorpos,
				 w->doc->chunk->length);
     else 
	  document_set_selection(w->doc,w->doc->cursorpos,w->doc->selend);
}

static void edit_selendcursor(GSimpleAction *action, GVariant *parameter,
			      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     if (w->doc->selstart == w->doc->selend)
	  document_set_selection(w->doc,0,w->doc->cursorpos+1);
     else
	  document_set_selection(w->doc,w->doc->selstart,w->doc->cursorpos);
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
     player_stop();
     record_dialog_open(recorded,g_object_ref(user_data));
}

static void edit_preferences(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
    gtk_window_present(GTK_WINDOW(config_dialog_new()));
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

static void view_timescale(GSimpleAction *action, GVariant *value,
			   gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     g_simple_action_set_state(action,value);
     chunk_view_set_timescale(w->view,
			      g_variant_get_boolean(value));
}

static void view_horizoom(GSimpleAction *action, GVariant *value,
			  gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     g_simple_action_set_state(action,value);
     if (w->hzoom_icon == NULL) return;
     if (g_variant_get_boolean(value)) {
	  gtk_widget_set_visible(w->hzoom_icon,TRUE);
	  gtk_widget_set_visible(w->hzoom_slider,TRUE);
     } else {
	  gtk_widget_set_visible(w->hzoom_icon,FALSE);
	  gtk_widget_set_visible(w->hzoom_slider,FALSE);
     }
}

static void view_vertzoom(GSimpleAction *action, GVariant *value,
			  gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     g_simple_action_set_state(action,value);
     if (w->vzoom_icon == NULL) return;
     if (g_variant_get_boolean(value)) {
	  gtk_widget_set_visible(w->vzoom_icon,TRUE);
	  gtk_widget_set_visible(w->vzoom_slider,TRUE);
	  gtk_widget_set_visible(GTK_WIDGET(w->vzoom_label),TRUE);
     } else {
	  gtk_widget_set_visible(w->vzoom_icon,FALSE);
	  gtk_widget_set_visible(w->vzoom_slider,FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(w->vzoom_label),FALSE);
     }
}

static void view_speed(GSimpleAction *action, GVariant *value,
		       gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_simple_action_set_state(action,value);
     if (w->speed_icon == NULL) return;
     if (g_variant_get_boolean(value)) {
	  gtk_widget_set_visible(w->speed_icon,TRUE);
	  gtk_widget_set_visible(w->speed_slider,TRUE);
	  if (w->show_labels) gtk_widget_set_visible(GTK_WIDGET(w->speed_label),TRUE);
     } else {
	  gtk_widget_set_visible(w->speed_icon,FALSE);
	  gtk_widget_set_visible(w->speed_slider,FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(w->speed_label),FALSE);
     }
}

static void view_sliderlabels(GSimpleAction *action, GVariant *value,
			      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_simple_action_set_state(action,value);
     w->show_labels = g_variant_get_boolean(value);
     if (w->vzoom_slider == NULL) return;
     if (w->show_labels) {
	  if (gtk_widget_get_visible(w->vzoom_slider))
	       gtk_widget_set_visible(GTK_WIDGET(w->vzoom_label),TRUE);
	  if (gtk_widget_get_visible(w->speed_slider))
	       gtk_widget_set_visible(GTK_WIDGET(w->speed_label),TRUE);
     } else {
	  gtk_widget_set_visible(GTK_WIDGET(w->vzoom_label),FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(w->speed_label),FALSE);	  
     }
}

static void view_bufpos(GSimpleAction *action, GVariant *value,
			gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_simple_action_set_state(action,value);
     w->view->show_bufpos = g_variant_get_boolean(value);
     gtk_widget_queue_draw(GTK_WIDGET(w->view));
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

/* What a command needs to be enabled. All except the clipboard also imply that
 * a file is loaded. */
enum {
     NEED_FILE = 1, NEED_SELECTION = 2, NEED_CLIPBOARD = 4, NEED_UNDO = 8,
     NEED_REDO = 16, NEED_ZOOM = 32
};

static const Command commands[] = {
     { N_("/_File") },
     { N_("/File/_Open..."), "<control>O", 0, { "open", file_open } },
     { N_("/File/_Save"), "<control>S", NEED_FILE, { "save", file_save } },
     { N_("/File/Save _as..."), NULL, NEED_FILE, { "save-as", file_saveas } },
     { N_("/File/Save selection as..."), "<control>U", NEED_SELECTION,
       { "save-selection", file_saveselection } },
     { N_("/File/sep1") },
     { N_("/File/_Close"), NULL, 0, { "close", file_close } },
     { N_("/File/sep2") },
     { N_("/File/_Exit"), NULL, 0, { "exit", file_exit } },
     { N_("/_Edit") },
     { N_("/Edit/_Undo"), "<control>Z", NEED_UNDO, { "undo", edit_undo } },
     { N_("/Edit/_Redo"), "<shift><control>Z", NEED_REDO,
       { "redo", edit_redo } },
     { N_("/Edit/sep1") },
     { N_("/Edit/Cu_t"), "<control>X", NEED_SELECTION, { "cut", edit_cut } },
     { N_("/Edit/_Copy"), "<control>C", NEED_SELECTION,
       { "copy", edit_copy } },
     { N_("/Edit/_Paste"), "<control>V", NEED_CLIPBOARD,
       { "paste", edit_paste } },
     { N_("/Edit/Paste _over"), NULL, NEED_CLIPBOARD,
       { "paste-over", edit_pasteover } },
     { N_("/Edit/_Mix paste"), NULL, NEED_CLIPBOARD,
       { "mix-paste", edit_mixpaste } },
     { N_("/Edit/Insert _silence"), NULL, NEED_FILE,
       { "insert-silence", edit_insertsilence } },
     { N_("/Edit/Paste to _new"), NULL, NEED_CLIPBOARD,
       { "paste-to-new", edit_pastetonew } },
     { N_("/Edit/Cr_op"), NULL, NEED_SELECTION, { "crop", edit_crop } },
     { N_("/Edit/_Delete"), "<control>D Delete", NEED_SELECTION,
       { "delete", edit_delete } },
     { N_("/Edit/Silence selection"), NULL, NEED_SELECTION,
       { "silence-selection", edit_silence } },
     { N_("/Edit/sep2") },
     { N_("/Edit/Select _all"), "<control>A", NEED_FILE,
       { "select-all", edit_selectall } },
     { N_("/Edit/Select none"), NULL, NEED_FILE,
       { "select-none", edit_selectnone } },
     { N_("/Edit/sep3") },
     { N_("/Edit/Clear clipboard"), NULL, NEED_CLIPBOARD,
       { "clear-clipboard", edit_clearclipboard } },
     { N_("/Edit/sep4") },
     { N_("/Edit/Preferences"), "<control>P", 0,
       { "preferences", edit_preferences } },
     { N_("/_View") },
     { N_("/View/Zoom _in"), NULL, NEED_ZOOM, { "zoom-in", view_zoomin } },
     { N_("/View/Zoom _out"), NULL, NEED_ZOOM, { "zoom-out", view_zoomout } },
     { N_("/View/Zoom to _selection"), NULL, NEED_SELECTION,
       { "zoom-to-selection", view_zoomtoselection } },
     { N_("/View/sep1") },
     { N_("/View/Zoom _all"), NULL, NEED_FILE, { "zoom-all", view_zoomall } },
     { N_("/View/sep2") },
     { N_("/View/_Time scale"), NULL, NEED_FILE,
       { "time-scale", NULL, NULL, "false", view_timescale } },
     { N_("/View/_Horizontal zoom"), NULL, NEED_FILE,
       { "horizontal-zoom", NULL, NULL, "false", view_horizoom } },
     { N_("/View/_Vertical zoom"), NULL, NEED_FILE,
       { "vertical-zoom", NULL, NULL, "false", view_vertzoom } },
     { N_("/View/Sp_eed slider"), NULL, NEED_FILE,
       { "speed-slider", NULL, NULL, "false", view_speed } },
     { N_("/View/Slider labels"), NULL, NEED_FILE,
       { "slider-labels", NULL, NULL, "false", view_sliderlabels } },
     { N_("/View/Buffer position"), NULL, NEED_FILE,
       { "buffer-position", NULL, NULL, "false", view_bufpos } },
     { N_("/_Cursor") },
     { N_("/Cursor/Set selection start"), "<control>Q", NEED_FILE,
       { "set-selection-start", edit_selstartcursor } },
     { N_("/Cursor/Set selection end"), "<control>W", NEED_FILE,
       { "set-selection-end", edit_selendcursor } },
     { N_("/Cursor/sep1") },
     { N_("/Cursor/Move to") },
     { N_("/Cursor/Move to/Beginning"), "<control>H", NEED_FILE,
       { "move-to-beginning", cursor_moveto_beginning } },
     { N_("/Cursor/Move to/End"), "<control>J", NEED_FILE,
       { "move-to-end", cursor_moveto_end } },
     { N_("/Cursor/Move to/Selection start"), "<control>K", NEED_FILE,
       { "move-to-selection-start", cursor_moveto_selstart } },
     { N_("/Cursor/Move to/Selection end"), "<control>L", NEED_FILE,
       { "move-to-selection-end", cursor_moveto_selend } },
     { N_("/Cursor/Move") },
     { N_("/Cursor/Move/Left"), "H", NEED_FILE,
       { "move-left", cursor_move_left } },
     { N_("/Cursor/Move/Right"), "J", NEED_FILE,
       { "move-right", cursor_move_right } },
     { N_("/Cursor/Move/Left sample"), "K", NEED_FILE,
       { "move-left-sample", cursor_move_leftsample } },
     { N_("/Cursor/Move/Right sample"), "L", NEED_FILE,
       { "move-right-sample", cursor_move_rightsample } },
     { N_("/Cursor/Find zero-crossing") },
     { N_("/Cursor/Find zero-crossing/Left (all channels)"), "Y", NEED_FILE,
       { "zero-crossing-left-all", cursor_findzerocrossing_leftall } },
     { N_("/Cursor/Find zero-crossing/Right (all channels)"), "U", NEED_FILE,
       { "zero-crossing-right-all", cursor_findzerocrossing_rightall } },
     { N_("/Cursor/Find zero-crossing/Left (any channel)"), "I", NEED_FILE,
       { "zero-crossing-left-any", cursor_findzerocrossing_leftany } },
     { N_("/Cursor/Find zero-crossing/Right (any channel)"), "O", NEED_FILE,
       { "zero-crossing-right-any", cursor_findzerocrossing_rightany } },
     { N_("/Cursor/sep2") },
     { N_("/Cursor/Position cursor..."), "<control>G", NEED_FILE,
       { "position-cursor", edit_positioncursor } },
     { N_("/_Play") },
     { N_("/Play/_Play from cursor"), NULL, NEED_FILE, { "play", edit_play } },
     { N_("/Play/Play _all"), NULL, NEED_FILE, { "play-all", edit_playall } },
     { N_("/Play/Play se_lection"), NULL, NEED_SELECTION,
       { "play-selection", edit_playselection } },
     { N_("/Play/_Stop"), NULL, NEED_FILE, { "stop", edit_stop } },
     { N_("/Play/sep1") },
     { N_("/Play/_Record..."), "F12", 0, { "record", edit_record } },
     { N_("/Effec_ts") },
     { N_("/Effects/Fade _in"), NULL, NEED_FILE,
       { "fade-in", effects_fadein } },
     { N_("/Effects/Fade o_ut"), NULL, NEED_FILE,
       { "fade-out", effects_fadeout } },
     { N_("/Effects/_Normalize"), "<control>N", NEED_FILE,
       { "normalize", effects_normalize } },
     { N_("/Effects/Normali_ze to..."), NULL, NEED_FILE,
       { "normalize-to", effects_normalizeto } },
     { N_("/Effects/_Volume adjust (fade)..."), NULL, NEED_FILE,
       { "volume", effects_volume } },
     { N_("/Effects/sep1") },
     { N_("/Effects/Convert sample_rate..."), NULL, NEED_FILE,
       { "convert-samplerate", effects_samplerate } },
     { N_("/Effects/Convert sample _format..."), NULL, NEED_FILE,
       { "convert-sample-format", effects_samplesize } },
     { N_("/Effects/B_yte swap"), NULL, NEED_FILE,
       { "byte-swap", effects_byteswap } },
     { N_("/Effects/sep2") },
     { N_("/Effects/_Mix to mono"), NULL, NEED_FILE,
       { "mix-to-mono", effects_mixchannels } },
     { N_("/Effects/Add channe_l"), NULL, NEED_FILE,
       { "add-channel", effects_splitchannel } },
     { N_("/Effects/Ma_p channels..."), NULL, NEED_FILE,
       { "map-channels", effects_mapchannels } },
     { N_("/Effects/_Combine channels..."), NULL, NEED_FILE,
       { "combine-channels", effects_combinechannels } },
     { N_("/Effects/Add channels from other file..."), NULL, NEED_FILE,
       { "add-channels-from-file", effects_sandwich } },
     { N_("/Effects/sep3") },
     { N_("/Effects/_Speed adjustment..."), NULL, NEED_FILE,
       { "speed", effects_speed } },
     { N_("/Effects/Pipe through program..."), NULL, NEED_FILE,
       { "pipe", effects_pipe } },
     { N_("/Effects/sep4") },
     { N_("/Effects/Effects dialog..."), "<control>E", NEED_FILE,
       { "effects", effects_dialog } },
#ifdef SHOW_DEBUG_MENU
     { N_("/Debug") },
     { N_("/Debug/Dummy effect"), NULL, 0, { "debug-dummy", debug_dummy } },
     { N_("/Debug/Dummy effect FP"), NULL, 0,
       { "debug-dummy-fp", debug_dummy2 } },
     { N_("/Debug/Check opencount"), NULL, 0,
       { "debug-check-opencount", debug_checkoc } },
     { N_("/Debug/Dump chunk info"), NULL, 0,
       { "debug-chunk-info", debug_chunkinfo } },
#endif
     { N_("/_Help") },
     { N_("/Help/_Documentation"), "F1", 0, { "documentation", help_readme } },
     { N_("/Help/_About"), NULL, 0, { "about", help_about } },
     /* Not in the menu, or added to it by create_menu */
     { NULL, NULL, 0, { "open-recent", file_recent, "i" } },
     /* The toolbar button plays everything if nothing is selected */
     { NULL, NULL, NEED_FILE,
       { "play-selection-or-all", edit_playselection } },
     { NULL, NULL, 0, { "loop", NULL, NULL, "false", loopmode_toggle } },
     { NULL, NULL, 0, { "follow", NULL, NULL, "false", followmode_toggle } },
     { NULL, NULL, 0,
       { "auto-return", NULL, NULL, "false", bouncemode_toggle } },
     { NULL, NULL, 0, { "mixer", mixer_launch } }
};

/* Enables what can be used with the current document and clipboard */
static void update_actions(Mainwindow *w)
{
     Document *d = w->doc;
     guint available = 0;

     if (clipboard != NULL) available |= NEED_CLIPBOARD;
     if (d != NULL) {
	  available |= NEED_FILE;
	  if (d->selstart != d->selend) available |= NEED_SELECTION;
	  if (document_can_undo(d)) available |= NEED_UNDO;
	  if (document_can_redo(d)) available |= NEED_REDO;
	  if (d->viewend-d->viewstart < d->chunk->length ||
	      d->chunk->length > gtk_widget_get_width(GTK_WIDGET(w->view)))
	       available |= NEED_ZOOM;
     }
     commands_set_enabled(G_ACTION_MAP(w),commands,ARRAY_LENGTH(commands),
			  available);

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
     GAction *a;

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

     a = g_action_map_lookup_action(G_ACTION_MAP(w),"record");
     g_simple_action_set_enabled(G_SIMPLE_ACTION(a),input_supported());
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

static GtkWidget *create_menu(Mainwindow *w)
{
     GtkWidget *bar,*item;
     GMenu *menu = commands_menu_new(commands,ARRAY_LENGTH(commands));
     GMenuModel *file;

     /* The recent files are the second section of the file menu */
     update_recent_menu();
     file = g_menu_model_get_item_link(G_MENU_MODEL(menu),0,
				       G_MENU_LINK_SUBMENU);
     g_menu_insert_section(G_MENU(file),1,NULL,G_MENU_MODEL(recent_menu));
     g_object_unref(file);

     bar = gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(menu));
     g_object_unref(menu);
     for (item=gtk_widget_get_first_child(bar); item!=NULL;
	  item=gtk_widget_get_next_sibling(item))
	  g_signal_connect_swapped(gtk_widget_get_last_child(item),"closed",
				   G_CALLBACK(menu_closed),w);
     return bar;
}

static GdkTexture *load_xpm(char **xpm)
{
     GdkPixbuf *p;
     GBytes *b;
     GdkTexture *t;
     /* The replacement for this deprecated function depends on an image loader
      * that may not be installed. */
     G_GNUC_BEGIN_IGNORE_DEPRECATIONS
     p = gdk_pixbuf_new_from_xpm_data((const char **)xpm);
     G_GNUC_END_IGNORE_DEPRECATIONS
     b = gdk_pixbuf_read_pixel_bytes(p);
     t = gdk_memory_texture_new(gdk_pixbuf_get_width(p),
				gdk_pixbuf_get_height(p),
				gdk_pixbuf_get_has_alpha(p) ?
				GDK_MEMORY_R8G8B8A8 : GDK_MEMORY_R8G8B8,
				b,gdk_pixbuf_get_rowstride(p));
     g_bytes_unref(b);
     g_object_unref(p);
     return t;
}

static GtkWidget *create_slider_icon(const char *name)
{
     GtkWidget *w;
     gchar *c;
     c = g_strdup_printf("/io/github/malespiaut/mhwaveedit/%s-symbolic.svg",
			 name);
     w = gtk_image_new_from_resource(c);
     g_free(c);
     gtk_image_set_pixel_size(GTK_IMAGE(w),20);
     gtk_widget_set_halign(w,GTK_ALIGN_CENTER);
     gtk_widget_set_valign(w,GTK_ALIGN_CENTER);
     gtk_widget_set_opacity(w,0.8);
     return w;
}

static void append_button(GtkWidget *toolbar, gboolean toggle,
			  char **xpm, const gchar *tooltip,
			  const gchar *action)
{
     GdkTexture *t = load_xpm(xpm);
     gchar *c = g_strconcat("win.",action,NULL);
     GtkWidget *b = toggle ? gtk_toggle_button_new() : gtk_button_new();
     GtkWidget *image = gtk_image_new_from_paintable(GDK_PAINTABLE(t));
     gtk_image_set_pixel_size(GTK_IMAGE(image),gdk_texture_get_height(t));
     g_object_unref(t);
     gtk_button_set_child(GTK_BUTTON(b),image);
     gtk_widget_set_tooltip_text(b,tooltip);
     gtk_button_set_has_frame(GTK_BUTTON(b),FALSE);
     gtk_widget_set_focus_on_click(b,FALSE);
     gtk_actionable_set_action_name(GTK_ACTIONABLE(b),c);
     gtk_box_append(GTK_BOX(toolbar),b);
     g_free(c);
}

static void append_separator(GtkWidget *toolbar)
{
     gtk_box_append(GTK_BOX(toolbar),
		    gtk_separator_new(GTK_ORIENTATION_VERTICAL));
}

static GtkWidget *create_toolbar(void)
{
     GtkWidget *t,*w;
     t = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
     append_button(t,FALSE,button_open_xpm,
		   _("Load a file from disk"),
		   "open");
     append_button(t,FALSE,button_save_xpm,
		   _("Save the current file to disk"),
		   "save");
     append_separator(t);
     append_button(t,FALSE,button_undo_xpm,
		   _("Undo the last change"),
		   "undo");
     append_button(t,FALSE,button_redo_xpm,
		   _("Redo the last undo operation"),
		   "redo");
     append_separator(t);
     append_button(t,FALSE,button_cut_xpm,
		   _("Cut out the current selection"),
		   "cut");
     append_button(t,FALSE,button_copy_xpm,
		   _("Copy the current selection"),
		   "copy");
     append_button(t,FALSE,button_paste_xpm,
		   _("Paste at cursor position"),
		   "paste");
     append_button(t,FALSE,button_pasteover_xpm,
		   _("Paste, overwriting the data after the cursor position"),
		   "paste-over");
     append_button(t,FALSE,button_delete_xpm,
		   _("Delete the selection"),
		   "delete");
     append_separator(t);
     append_button(t,FALSE,button_cursorstart_xpm,
		   _("Set selection start to cursor position"),
		   "set-selection-start");
     append_button(t,FALSE,button_cursorend_xpm,
		   _("Set selection end to cursor position"),
		   "set-selection-end");
     append_separator(t);
     append_button(t,FALSE,button_play_xpm,
		   _("Play from cursor position"),
		   "play");
     append_button(t,FALSE,button_playselection_xpm,
		   _("Play selected area"),
		   "play-selection-or-all");
     append_button(t,FALSE,button_stop_xpm,
		   _("Stop playing"),
		   "stop");
     append_separator(t);
     append_button(t,TRUE,button_loop_xpm,
		   _("Loop mode (play over and over)"),
		   "loop");
     append_button(t,TRUE,button_follow_xpm,
		   _("Keep view and playback together"),
		   "follow");
     append_button(t,TRUE,button_bounce_xpm,
		   _("Auto return to playback start"),
		   "auto-return");
     
     append_separator(t);
     append_button(t,FALSE,button_record_xpm,
		   _("Record"),
		   "record");
     append_separator(t);
     append_button(t,FALSE,button_mixer_xpm,
		   _("Launch mixer"),
		   "mixer");
     /* In a narrow window the toolbar scrolls */
     w = gtk_scrolled_window_new();
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w),
				    GTK_POLICY_AUTOMATIC,GTK_POLICY_NEVER);
     gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(w),t);
     return w;
}

static void mainwindow_view_changed(Document *d, gpointer user_data)
{
     float max_samp,min_samp,current_samp;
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
     Mainwindow *w;
     w = MAINWINDOW ( user_data );
     if (!rolling || status_bar_roll_cursor) update_desc(w);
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
     float max_samp,min_samp,target_samp,current_samp;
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
     gchar c[32],d[32];
     int ndec;
     gdouble value = gtk_adjustment_get_value(adjustment);
     s = pow(100.0, value);
     chunk_view_set_scale(w->view, s);
     ndec = 3-(int)(value*2.0);
     if (ndec > 0) {
	  g_snprintf(d,sizeof(d),"V: %%.0%df",ndec);
	  g_snprintf(c,sizeof(c),d,(float) s);
     } else {
	  g_snprintf(c,sizeof(c),"V: %d",(int)s);
     }
     gtk_label_set_text(w->vzoom_label,c);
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
    g_snprintf(c,sizeof(c),"S: %d%%",(int)(f*100.0+0.5));
     gtk_label_set_text(w->speed_label,c);
}

static void dc_func(gchar *label, off_t pos, gpointer fud)
{
     off_t *ud = (off_t *)fud;
     if (pos < ud[0] && pos > ud[1]) ud[1] = pos;
     else if (pos > ud[0] && pos < ud[2]) ud[2] = pos;
}

static void mainwindow_view_double_click(ChunkView *view, 
					 off_t *sample, Mainwindow *wnd)
{
     off_t o[3] = { *sample, 0, wnd->doc->chunk->length };               
     document_foreach_mark(wnd->doc,dc_func,o);
     document_set_selection(wnd->doc,o[1],o[2]);
}

static void hzoom_scale_press(GtkGesture *gesture, gint n_press, gdouble x, 
			      gdouble y, gpointer user_data)
{
     gtk_gesture_set_state(gesture,GTK_EVENT_SEQUENCE_CLAIMED);
     gtk_adjustment_set_value(MAINWINDOW(user_data)->zoom_adj, 0);
}

static void vzoom_scale_press(GtkGesture *gesture, gint n_press, gdouble x, 
			      gdouble y, gpointer user_data)
{
     gtk_gesture_set_state(gesture,GTK_EVENT_SEQUENCE_CLAIMED);
     gtk_adjustment_set_value(MAINWINDOW(user_data)->vertical_zoom_adj, 0);
}

static void speed_scale_press(GtkGesture *gesture, gint n_press, gdouble x, 
			      gdouble y, gpointer user_data)
{
     gtk_gesture_set_state(gesture,GTK_EVENT_SEQUENCE_CLAIMED);
     gtk_adjustment_set_value(MAINWINDOW(user_data)->speed_adj, 1.0);
}

static void connect_right_click(GtkWidget *scale, GCallback cb, 
				Mainwindow *w)
{
     GtkGesture *gesture = gtk_gesture_click_new();
     gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture),3);
     /* The slider must not see the click */
     gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(gesture),
						GTK_PHASE_CAPTURE);
     g_signal_connect(gesture,"pressed",cb,w);
     gtk_widget_add_controller(scale,GTK_EVENT_CONTROLLER(gesture));
}

static void mainwindow_init(Mainwindow *obj)
{
     GtkWidget *a,*b,*c;
     GtkRequisition req;
     GtkEventController *keys;
     GtkDropTargetAsync *target;
     guint32 vzoom_max;

     if (!window_geometry_stack_inited) {
	  if (inifile_get_gboolean("useGeometry",FALSE))
	       window_geometry_stack = 
		    geometry_stack_from_inifile("windowGeometry");
	  window_geometry_stack_inited = TRUE;
	  load_recent();
	  recent_menu = g_menu_new();
     }

     keys = gtk_event_controller_key_new();
     /* Before the focused widget */
     gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
     g_signal_connect(keys,"key-pressed",G_CALLBACK(mainwindow_keypress),obj);
     gtk_widget_add_controller(GTK_WIDGET(obj),keys);
     g_signal_connect(obj,"notify::focus-widget",
		      G_CALLBACK(mainwindow_focus_changed),NULL);

     /* Ställ in datastrukturen */
     obj->view = CHUNKVIEW(chunk_view_new());

     chunk_view_set_timescale(
	  obj->view, inifile_get_gboolean(INI_SETTING_TIMESCALE,
					  INI_SETTING_TIMESCALE_DEFAULT));
     obj->view->show_bufpos = inifile_get_gboolean
	  (INI_SETTING_BUFPOS,INI_SETTING_BUFPOS_DEFAULT);
     g_signal_connect( obj->view, "double-click",
		       G_CALLBACK(mainwindow_view_double_click), obj);
     obj->view_adj = GTK_ADJUSTMENT( gtk_adjustment_new ( 0,0,0,0,0,0 ));
     g_signal_connect( obj->view_adj, "value-changed",
		       G_CALLBACK(mainwindow_value_changed), obj);
     obj->zoom_adj = GTK_ADJUSTMENT( gtk_adjustment_new ( 0, 0, 1.2,0.01, 0.1, 
							  0.2 ));
     g_signal_connect( obj->zoom_adj, "value-changed",
		       G_CALLBACK(mainwindow_zoom_changed), obj);
     vzoom_max = inifile_get_guint32("vzoomMax",100);
     if (vzoom_max < 1 || vzoom_max > MAINWINDOW_VZOOM_MAX) vzoom_max = 100;
     obj->vertical_zoom_adj = 
       GTK_ADJUSTMENT(gtk_adjustment_new ( 0, 0, 0.2 + log (vzoom_max) / log (100.0), 0.01, 0.1, 0.2 ));
     g_signal_connect( obj->vertical_zoom_adj, "value-changed",
		       G_CALLBACK(mainwindow_vertical_zoom_changed), obj);
     obj->speed_adj =
	  GTK_ADJUSTMENT(gtk_adjustment_new(1.0,0.0,2.2,0.01,0.1,0.2));
     g_signal_connect(obj->speed_adj,"value-changed",
		      G_CALLBACK(mainwindow_speed_changed),obj);

     obj->statusbar = STATUSBAR(status_bar_new());
     g_signal_connect(obj->statusbar,"progress_begin",G_CALLBACK(procstart),
		      obj);
     /* An operation can end after the window is gone */
     g_signal_connect_object(obj->statusbar,"progress_end",
			     G_CALLBACK(procend),obj,G_CONNECT_DEFAULT);
     obj->sensitive = TRUE;
     obj->vzoom_icon = obj->vzoom_slider = NULL;
     obj->hzoom_icon = obj->hzoom_slider = NULL;
     obj->speed_icon = obj->speed_slider = NULL;
     obj->speed_label = GTK_LABEL(gtk_label_new("S: 500%"));
     gtk_label_set_xalign(obj->speed_label,0);
     gtk_label_set_yalign(obj->speed_label,0);
     gtk_widget_get_preferred_size(GTK_WIDGET(obj->speed_label),&req,NULL);
     gtk_widget_set_size_request(GTK_WIDGET(obj->speed_label),
				  req.width,req.height);
     obj->vzoom_label = GTK_LABEL(gtk_label_new("V: 1.000"));
     gtk_label_set_xalign(obj->vzoom_label,0);
     gtk_label_set_yalign(obj->vzoom_label,0);
     gtk_widget_get_preferred_size(GTK_WIDGET(obj->vzoom_label),&req,NULL);
     gtk_widget_set_size_request(GTK_WIDGET(obj->vzoom_label),
				  req.width,req.height);

     
     fix_title ( obj );
     gtk_window_set_icon_name(GTK_WINDOW(obj),"mhwaveedit");
     
     /* Bygg upp komponenterna */
     a = gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
     gtk_window_set_child(GTK_WINDOW(obj),a);
     create_actions( obj );
     b = create_menu( obj );
     obj->menubar = b;
     gtk_box_append(GTK_BOX(a),b);
     b = gtk_grid_new();
     gtk_widget_set_vexpand(b,TRUE);
     gtk_box_append(GTK_BOX(a),b);

     c = create_toolbar();
     obj->toolbar = c;

     gtk_grid_attach(GTK_GRID(b),c,0,0,1,1);

     c = create_slider_icon("vzoom");
     gtk_grid_attach(GTK_GRID(b),c,1,0,1,1);
     obj->vzoom_icon = c;

     c = create_slider_icon("hzoom");
     gtk_grid_attach(GTK_GRID(b),c,2,0,1,1);
     obj->hzoom_icon = c;

     c = create_slider_icon("speed");
     gtk_grid_attach(GTK_GRID(b),c,3,0,1,1);
     obj->speed_icon = c;

     gtk_widget_set_hexpand(GTK_WIDGET(obj->view),TRUE);
     gtk_widget_set_vexpand(GTK_WIDGET(obj->view),TRUE);
     gtk_grid_attach(GTK_GRID(b),GTK_WIDGET(obj->view),0,1,1,1);

     c = gtk_scale_new(GTK_ORIENTATION_VERTICAL,obj->zoom_adj);
     connect_right_click(c,G_CALLBACK(hzoom_scale_press),obj);
     gtk_scale_set_digits(GTK_SCALE(c),3);
     gtk_scale_set_draw_value (GTK_SCALE(c), FALSE);
     gtk_widget_set_vexpand(c,TRUE);
     gtk_widget_set_halign(c,GTK_ALIGN_CENTER);
     gtk_grid_attach(GTK_GRID(b),c,2,1,1,1);
     obj->hzoom_slider = c;

     c = gtk_scale_new(GTK_ORIENTATION_VERTICAL,obj->vertical_zoom_adj);
     connect_right_click(c,G_CALLBACK(vzoom_scale_press),obj);
     gtk_scale_set_digits(GTK_SCALE(c),3);
     gtk_scale_set_draw_value (GTK_SCALE(c), FALSE);
     gtk_widget_set_vexpand(c,TRUE);
     gtk_widget_set_halign(c,GTK_ALIGN_CENTER);
     gtk_grid_attach(GTK_GRID(b),c,1,1,1,1);
     obj->vzoom_slider = c;

     c = gtk_scale_new(GTK_ORIENTATION_VERTICAL,obj->speed_adj);
     connect_right_click(c,G_CALLBACK(speed_scale_press),obj);
     gtk_scale_set_digits(GTK_SCALE(c),2);
     gtk_scale_set_draw_value (GTK_SCALE(c), FALSE);
     /* gtk_range_set_update_policy(GTK_RANGE(c),GTK_UPDATE_DELAYED); */
     gtk_range_set_inverted(GTK_RANGE(c),TRUE);
     gtk_widget_set_vexpand(c,TRUE);
     gtk_widget_set_halign(c,GTK_ALIGN_CENTER);
     gtk_grid_attach(GTK_GRID(b),c,3,1,1,1);
     obj->speed_slider = c;

     c = gtk_scrollbar_new(GTK_ORIENTATION_HORIZONTAL,obj->view_adj);
     gtk_grid_attach(GTK_GRID(b),c,0,2,1,1);

     c = GTK_WIDGET(obj->speed_label);
     set_margins(c,2,0);
     gtk_grid_attach(GTK_GRID(b),c,1,3,3,1);

     gtk_grid_attach(GTK_GRID(b),GTK_WIDGET(obj->statusbar),0,3,1,1);

     c = GTK_WIDGET(obj->vzoom_label);
     set_margins(c,2,0);
     gtk_grid_attach(GTK_GRID(b),c,1,2,3,1);

     g_signal_emit_by_name(obj->speed_adj,"value-changed");
     g_signal_emit_by_name(obj->vertical_zoom_adj,"value-changed");

     if (!inifile_get_gboolean(INI_SETTING_VZOOM,INI_SETTING_VZOOM_DEFAULT)) {
	  gtk_widget_set_visible(obj->vzoom_icon,FALSE);
	  gtk_widget_set_visible(obj->vzoom_slider,FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(obj->vzoom_label),FALSE);
     }

     if (!inifile_get_gboolean(INI_SETTING_HZOOM,INI_SETTING_HZOOM_DEFAULT)) {
	  gtk_widget_set_visible(obj->hzoom_icon,FALSE);
	  gtk_widget_set_visible(obj->hzoom_slider,FALSE);
     }
     
     if (!inifile_get_gboolean(INI_SETTING_SPEED,INI_SETTING_SPEED_DEFAULT)) {
	  gtk_widget_set_visible(obj->speed_icon,FALSE);
	  gtk_widget_set_visible(obj->speed_slider,FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(obj->speed_label),FALSE);
     }

     obj->show_labels = inifile_get_gboolean(INI_SETTING_SLABELS,INI_SETTING_SLABELS_DEFAULT);
     if (!obj->show_labels) {
	  gtk_widget_set_visible(GTK_WIDGET(obj->vzoom_label),FALSE);
	  gtk_widget_set_visible(GTK_WIDGET(obj->speed_label),FALSE);
     }

     update_actions(obj);

     if (!geometry_stack_pop(&window_geometry_stack,NULL,GTK_WINDOW(obj)))
	  /* The whole toolbar fits, if the theme's buttons aren't larger than in
	   * the default theme */
	  gtk_window_set_default_size(GTK_WINDOW(obj),920,230);

     /* Setup drag'n'drop target */
     target = gtk_drop_target_async_new(gdk_content_formats_new(drop_types,1),
					GDK_ACTION_COPY);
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

static void reset_statusbar(Mainwindow *w)
{
     if (w->sensitive) status_bar_reset(w->statusbar);
}

void mainwindow_update_texts(void)
{     
     list_object_foreach(mainwindow_objects,(GFunc)fix_title,NULL);
     list_object_foreach(mainwindow_objects,(GFunc)reset_statusbar,NULL);
     list_object_foreach(mainwindow_objects,(GFunc)update_desc,NULL);
}

void mainwindow_set_sensitive(Mainwindow *mw, gboolean sensitive)
{
     gtk_widget_set_sensitive(mw->menubar,sensitive);
     gtk_widget_set_sensitive(mw->toolbar,sensitive);
     gtk_widget_set_sensitive(GTK_WIDGET(mw->view),sensitive);
     mw->sensitive = sensitive;     
}

void mainwindow_set_all_sensitive(gboolean sensitive)
{
     list_object_foreach(mainwindow_objects,(GFunc)mainwindow_set_sensitive,
			 GINT_TO_POINTER(sensitive));
}

void mainwindow_repaint_views(void)
{
     GList *l;          
     for (l=mainwindow_objects->list; l!=NULL; l=l->next) {
	  chunk_view_force_repaint(MAINWINDOW(l->data)->view);
     }
}
