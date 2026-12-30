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
#include <gdk/gdkkeysyms.h>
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
#include "bitmap.h"
#include "commands.h"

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
#include "icon.xpm"
#include "vzoom.xbm"
#include "hzoom.xbm"
#include "speed.xbm"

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
G_DEFINE_TYPE(Mainwindow,mainwindow,GTK_TYPE_WINDOW)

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
     gtk_grab_add(GTK_WIDGET(w));
}

static void procend(StatusBar *bar, gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     mainwindow_set_sensitive(w,TRUE);
     mainwindow_update_texts();
     gtk_grab_remove(GTK_WIDGET(w));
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

static void typesel_changed(Combo *obj, GtkWidget *user_data)
{
     int i;
     gchar *c;
     i = combo_selected_index(obj);
     if (i == 0) {
	  gtk_widget_set_sensitive(user_data,TRUE);
     } else {
	  c = fileformat_extension(i-1);
	  get_filename_modify_extension(c);
	  if (fileformat_has_options(i-1)) {
	       gtk_widget_set_sensitive(user_data,TRUE);
	  } else {
	       gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(user_data),TRUE);
	       gtk_widget_set_sensitive(user_data,FALSE);
	  }
     }
}

static void mainwindow_open(Mainwindow *w, gchar *filename)
{
     Document *doc;
     doc = document_new_with_file ( filename, w->statusbar );
     if (doc == NULL) return;
     mainwindow_set_document ( w, doc, filename );
     inifile_set("lastOpenFile",filename);
     recent_file(filename);
}

static gchar *get_save_filename(gchar *old_filename, gchar *title_text, 
				gint *type_id, gboolean *use_defaults)
{
     gchar *lsf,*lsd,*filename;
     gchar *c,*d,*e;
     GtkBox *b1,*b2;
     GtkWidget *w,*usedef,*typesel;
     GList *l;
     gint i;

     /* Get the lastSaveFile entry */
     lsf = inifile_get("lastSaveFile",NULL);
     /* If we didn't have a lastSaveFile entry, assume we want to
	save into the same directory as we loaded from. */
     if (lsf == NULL) lsf = inifile_get("lastOpenFile",NULL);
     /* Get the directory part and copy into lsd */
     if (lsf != NULL) {
	  lsd = g_strdup(lsf);
	  c = strrchr(lsd,'/');
	  if (c != NULL) c[1]=0;
	  else {
	       g_free(lsd);
	       lsd = NULL;
	  }
     } else lsd = NULL;

     /* Create the custom widget */
     usedef = gtk_check_button_new_with_label(_("Use default settings"));
     gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(usedef),TRUE);
     typesel = combo_new();
     
     l = g_list_append(NULL,g_strdup(_("Auto-detect from extension")));
     for (i=0; ; i++) {
	  c = fileformat_name(i);
	  if (c == NULL) break;
	  d = fileformat_extension(i);
	  e = g_strdup_printf("%s (%s)",c,d);
	  l = g_list_append(l,e);
     }
     combo_set_items(COMBO(typesel),l,0);
     g_signal_connect(typesel,"selection-changed",G_CALLBACK(typesel_changed),
		      usedef);
     g_list_foreach(l,(GFunc)g_free,NULL);
     g_list_free(l);

     b1 = GTK_BOX(gtk_hbox_new(FALSE,0));
     w = gtk_label_new(_("File type: "));
     gtk_box_pack_start(b1,w,FALSE,FALSE,0);
     gtk_box_pack_start(b1,typesel,TRUE,TRUE,0);
     gtk_box_pack_start(b1,usedef,FALSE,FALSE,6);
     b2 = GTK_BOX(gtk_vbox_new(FALSE,8));
     gtk_box_pack_start(b2,GTK_WIDGET(b1),FALSE,FALSE,0);

     g_object_ref(usedef);
     g_object_ref(typesel);

     gtk_widget_show_all(GTK_WIDGET(b2));

     if (lsd == NULL)
	  filename = get_filename ( old_filename, title_text, 
				    TRUE, GTK_WIDGET(b2));
     else if (old_filename == NULL)
	  filename = get_filename (lsd, title_text, TRUE, 
				   GTK_WIDGET(b2));
     else { 
	  c = strrchr(old_filename, '/');
	  if (!c) c=old_filename;
	  else c = c+1;
	  d = g_strjoin("/",lsd,c,NULL);
	  filename = get_filename(d, title_text, TRUE, 
				  GTK_WIDGET(b2));
	  g_free(d);
     }

     *use_defaults = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(usedef));
     *type_id = combo_selected_index(COMBO(typesel)) - 1;

     g_free(lsd);
     g_object_unref(typesel);
     g_object_unref(usedef);
     return filename;
     
}

static gboolean mainwindow_save ( Mainwindow *w, gchar *filename )
{
     int type_id = -1;
     gboolean use_defs = TRUE;
     gboolean r;
     gboolean fmal = FALSE; /* TRUE if filename should be g_free:d */    

     if (!document_can_undo(w->doc) && w->doc->filename != NULL)
	  if (user_message(_("The file has not changed since last save. Press OK"
			   " if you want to save it anyway?"),UM_OKCANCEL) == 
	      MR_CANCEL) 
	       return FALSE;

     /* If there is no filename provided, get a filename from a dialog
      * box. Also set the fmal flag so we remember to free the
      * filename later. */  
     if (filename == NULL) {
	  filename = get_save_filename(w->doc->filename,_("Save File"),
				       &type_id,&use_defs);
	  if (filename == NULL) return TRUE;
	  fmal = TRUE;
     }

     g_assert(filename != NULL);
     /* Save the file */
     r = document_save(w->doc, filename, type_id, use_defs);
     if (r) { if (fmal) g_free(filename); return TRUE; }

     inifile_set("lastSaveFile",filename);
     recent_file(filename);
     if (fmal) g_free(filename);

     return FALSE;
}

static gboolean change_check ( Mainwindow *w )
{
     gint i;
     gchar *c;
     gboolean b,had_grab;
     if (w->doc == NULL || 
	 (w->doc->filename != NULL && !document_can_undo(w->doc))) 
	  return FALSE;
     c = g_strdup_printf( _("Save changes to %s?"),
			  w->doc->titlename );
     /* Another window may have the focus. With the grab, this one becomes the 
      * parent of the dialogs. A busy window has the grab already and must 
      * keep it. */
     had_grab = gtk_widget_has_grab(GTK_WIDGET(w));
     gtk_grab_add(GTK_WIDGET(w));
     i = user_message ( c, UM_YESNOCANCEL );
     g_free(c);
     if (i == MR_YES) 
	  b = mainwindow_save ( w, w->doc->filename );
     else 
	  b = (i != MR_NO);
     if (!had_grab) gtk_grab_remove(GTK_WIDGET(w));
     return b;
}

static void mainwindow_destroy(GtkWidget *obj)
{
     Mainwindow *w = MAINWINDOW(obj);

     list_object_remove(mainwindow_objects, obj);

     if ( w->doc != NULL ) {
	  g_signal_handlers_disconnect_by_data(w->doc,obj);
	  g_object_unref(w->doc);
	  w->doc = NULL;
     }

     if (list_object_get_size(mainwindow_objects) == 0) {
	  if (clipboard) g_object_unref(clipboard);
	  clipboard = NULL;
	  quitflag = TRUE;
	  geometry_stack_save_to_inifile("windowGeometry",
					 window_geometry_stack);
     }

     GTK_WIDGET_CLASS(mainwindow_parent_class)->destroy(obj);
}

static gint mainwindow_delete_event(GtkWidget *widget, GdkEventAny *event)
{
     Mainwindow *w = MAINWINDOW ( widget );
     GtkWidgetClass *pcw = GTK_WIDGET_CLASS(mainwindow_parent_class);
     /* The running operation uses the document and the status bar, which shows
      * how to cancel it. */
     if (!w->sensitive) {
	  gtk_widget_error_bell(widget);
	  return TRUE;
     }
     if (change_check(w)) return TRUE;
     if (playing_document == w->doc) player_stop();
     geometry_stack_push(GTK_WINDOW(w),NULL,&window_geometry_stack);
     if (pcw->delete_event) return pcw->delete_event(widget,event);
     else return FALSE;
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

static gint mainwindow_keypress(GtkWidget *widget, GdkEventKey *event)
{     
     Mainwindow *w = MAINWINDOW(widget);
     off_t o;
     /* printf("%d\n",event->keyval); */
     if (!w->sensitive) {
	  if (event->keyval == GDK_KEY_Escape) 
	       status_bar_break_progress(w->statusbar);
	  return TRUE;
     }
     if (w->doc == NULL) 
          return GTK_WIDGET_CLASS(mainwindow_parent_class)->key_press_event(widget,event);
     if ((event->state & GDK_CONTROL_MASK))
	  switch (event->keyval) {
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
	  switch (event->keyval) {	       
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
	       view_zoomin(NULL,NULL,widget); return TRUE;
	  case GDK_KEY_Down:
	  case GDK_KEY_KP_Down:
	       document_zoom(w->doc,2.0,FALSE); return TRUE;
	  case GDK_KEY_minus:
	  case GDK_KEY_KP_Subtract: 
	       view_zoomout(NULL,NULL,widget); return TRUE;
	  case GDK_KEY_Up:
	  case GDK_KEY_KP_Up:
	       document_zoom(w->doc,0.5,FALSE); return TRUE;
	  case GDK_KEY_greater: view_zoomtoselection(NULL,NULL,widget); return TRUE;
	  case GDK_KEY_less: view_zoomall(NULL,NULL,widget); return TRUE;
	  case GDK_KEY_comma: edit_play(NULL,NULL,widget); return TRUE;
	  case GDK_KEY_period: edit_stop(NULL,NULL,widget); return TRUE;
	  case GDK_KEY_slash: edit_playselection(NULL,NULL,widget); return TRUE;
	  case GDK_KEY_space:
	       if ((event->state & GDK_SHIFT_MASK) != 0)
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
     return GTK_WIDGET_CLASS(mainwindow_parent_class)->key_press_event(widget,event);
}

static void urldecode(char *str)
{
     char *s,*d;
     int i,j;
     s = d = str;
     while (*s != 0) {
	  if (*s != '%' || s[1] == 0 || s[2] == 0) {
	       *d = *s;
	       d ++;
	       s ++;
	  } else {
	       i = hexval(s[1]);
	       j = hexval(s[2]);
	       if (i < 0 || j < 0) { 
		    *d = *s;
		    d ++;
		    s ++;
		    continue;
	       } 
	       *d = (char)(i*16+j);
	       d ++;
	       s += 3;
	  }
	  
     }
     *d = 0;
}

static void mainwindow_drag_data_received(GtkWidget *widget, 
					  GdkDragContext *dc, gint x, gint y, 
					  GtkSelectionData *selection_data, 
					  guint info, guint t)
{
     gchar *c,*d,*e,*f,*pos;
     gint len = gtk_selection_data_get_length(selection_data);
     /* A busy window can't use its status bar for loading a file */
     if (len > 0 && MAINWINDOW(widget)->sensitive) {
	  
	  /* Copy and add extra null for safety */
	  c = g_malloc(len+1);
	  memcpy(c,gtk_selection_data_get_data(selection_data),len);
	  c[len] = 0;

	  gtk_drag_finish(dc, TRUE, FALSE, t);
	  
	  /* Split into files */
	  for (d=strtok_r(c,"\n\r",&pos); d!=NULL; 
	       d=strtok_r(NULL,"\n\r",&pos)) {
	       e = strchr(d,':');
	       if (e == NULL) continue;
	       *e = 0;
	       if (strcmp(d,"file")) continue;
	       while (e[1] == '/') e++;
	       
	       urldecode(e);
	       
	       if (!file_exists(e)) {
		    f = g_strdup_printf("Silently ignoring non-esisting "
					"file: %s\n",e);
		    console_message(f);
		    g_free(f);
		    continue;
	       }

	       mainwindow_open(MAINWINDOW(widget),e);
	       /* printf("Dropped: %s\n",e); */
	       
	  }

	  g_free(c);

     } else

	  gtk_drag_finish(dc, FALSE, FALSE, t);
}

static void mainwindow_class_init(MainwindowClass *klass)
{
     GTK_WIDGET_CLASS(klass)->destroy = mainwindow_destroy;
     GTK_WIDGET_CLASS(klass)->delete_event = mainwindow_delete_event;
     GTK_WIDGET_CLASS(klass)->key_press_event = mainwindow_keypress;     
     GTK_WIDGET_CLASS(klass)->drag_data_received = 
	  mainwindow_drag_data_received;
}

static Mainwindow *mainwindow_set_document(Mainwindow *w, Document *d,
				    gchar *filename)
{
     if (w->doc != NULL) {
	  w = MAINWINDOW ( mainwindow_new() );
	  gtk_widget_show ( GTK_WIDGET ( w ) );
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

static void file_open(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     gchar *c;
     Mainwindow *w = MAINWINDOW ( user_data );     
     if (w->doc != NULL && w->doc->filename != NULL)
	  c = get_filename(w->doc->filename,_("Load File"),FALSE,NULL);
     else {
	  c = inifile_get("lastOpenFile",NULL);
	  if (c == NULL) c = inifile_get("lastSaveFile",NULL);
	  c = get_filename(c, _("Load File"), FALSE, NULL);
     }
     if (!c) return;
     mainwindow_open(w,c);
     g_free(c);
}

static void file_save(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     mainwindow_save ( w, w->doc->filename );
}

static void file_saveas(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     mainwindow_save ( MAINWINDOW(user_data), NULL );
}

static void file_saveselection(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     gint type_id;
     gboolean use_defs;
     gchar *fn;
     Chunk *c;
     Mainwindow *w = MAINWINDOW(user_data);
     fn = get_save_filename(NULL,_("Save selection as ..."),
			    &type_id,&use_defs);
     if (!fn) return;
     c = chunk_get_part(w->doc->chunk,w->doc->selstart,
			w->doc->selend-w->doc->selstart);
     if (!chunk_save(c,fn,type_id,use_defs,dither_editing,w->statusbar))
	  inifile_set("lastSaveFile",fn);
     object_sink(c);     
     g_free(fn);
}


static void file_close(GSimpleAction *action, GVariant *parameter,
		       gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     if (change_check(w)) return;
     if (playing_document == w->doc) player_stop();
     if (list_object_get_size(mainwindow_objects)==1 &&
	 w->doc != NULL) {
	  chunk_view_set_document(w->view, NULL);
	  g_signal_handlers_disconnect_by_data(w->doc,w);
	  g_object_unref(w->doc);
	  w->doc = NULL;
	  fix_title(w);
	  update_actions(w);
	  list_object_remove(mainwindow_objects,w);
     } else {
	  geometry_stack_push(GTK_WINDOW(w),NULL,&window_geometry_stack);
	  gtk_widget_destroy(GTK_WIDGET(w));
     }
}

static void try_close(Mainwindow *w, gboolean *user_data)
{
     if (*user_data) return;
     *user_data = change_check(w);
}

static void file_exit(GSimpleAction *action, GVariant *parameter,
		      gpointer user_data)
{
     gboolean b = FALSE;
     guint i;
     GtkWidget *wid;
     if (list_object_get_size(mainwindow_objects) == 0)
	  file_close(action,parameter,user_data);
     list_object_foreach(mainwindow_objects,(GFunc)try_close,&b);
     if (b) return;
     player_stop();
     /* Reverse the list so we get the oldest windows on the top of the 
      * geometry stack */
     i = list_object_get_size(mainwindow_objects);
     for (; i>0; i--) {
	  wid = GTK_WIDGET(list_object_get(mainwindow_objects,i-1));
	  geometry_stack_push(GTK_WINDOW(wid),NULL,&window_geometry_stack);
	  gtk_widget_destroy(wid);
     }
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

static void edit_paste(GSimpleAction *action, GVariant *parameter,
		       gpointer user_data)
{
     Chunk *c = clipboard, *nc;
     Mainwindow *w = MAINWINDOW(user_data);
     off_t cp,cl;
     if (w->doc == NULL) {
	  mainwindow_set_chunk(w,clipboard,NULL);
	  return;
     }
     /* Playback moves the cursor while the clipboard is converted */
     cp = w->doc->cursorpos;
     
     if (!dataformat_equal(&(w->doc->chunk->format),&(c->format))) {
	  c = chunk_convert(c,&(w->doc->chunk->format),dither_editing,
			    w->statusbar);
	  if (c == NULL) return;	  
     }
     cl = c->length;
     nc = chunk_insert(w->doc->chunk,c,cp);     
     object_sink(c);

     document_update_select(w->doc, nc, cp, cl, cp, cp + cl);
}

static void edit_pasteover(GSimpleAction *action, GVariant *parameter,
			   gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     Chunk *c,*d=clipboard;
     off_t orig_len,dl,cp;
     if (w->doc == NULL) {
	  mainwindow_set_chunk(w,clipboard,NULL);
	  return;
     }
     /* Playback moves the cursor while the clipboard is converted */
     cp = w->doc->cursorpos;

     if (!dataformat_equal(&(w->doc->chunk->format),&(d->format))) {
	  d = chunk_convert(d,&(w->doc->chunk->format),dither_editing,
			    w->statusbar);
	  if (d == NULL) return;
     }
     dl = d->length;

     orig_len = MIN(w->doc->chunk->length-cp, dl);
     c = chunk_replace_part(w->doc->chunk, cp, orig_len, d);
     object_sink(d);

     document_update_select(w->doc, c, 0, 0, cp, cp + dl);
}

static void edit_mixpaste(GSimpleAction *action, GVariant *parameter,
			  gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     Chunk *c,*p,*y,*d=clipboard;
     off_t partlen,cp;
     if (w->doc == NULL) {
	  mainwindow_set_chunk(w,clipboard,NULL);
	  return;
     }
     /* Playback moves the cursor during the conversion and the mix */
     cp = w->doc->cursorpos;

     if (!dataformat_equal(&(w->doc->chunk->format),&(d->format))) {
	  d = chunk_convert(d,&(w->doc->chunk->format),dither_editing,
			    w->statusbar);
	  if (d == NULL) return;
     }

     p = chunk_get_part(w->doc->chunk,cp,d->length);
     partlen = p->length;
     y = chunk_mix(p,d,dither_editing,w->statusbar);
     object_sink(p);
     if (!y) {
	  object_sink(d);
	  return;
     }
     c = chunk_replace_part(w->doc->chunk,cp,partlen,y);
     object_sink(y);
     document_update_select(w->doc, c, 0, 0, cp, cp + d->length);
     object_sink(d);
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
     document_apply_cb(w->doc,interp,TRUE,NULL);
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
     document_apply(w->doc,dummy_proc,NULL,CHUNK_FILTER_MANY,FALSE,"DUMMY");
}

static void debug_dummy2(GSimpleAction *action, GVariant *parameter,
			 gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     document_apply(w->doc,dummy_proc,NULL,CHUNK_FILTER_MANY,TRUE,"DUMMY");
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
     gtk_widget_show(GTK_WIDGET(eb));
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

static void effects_mixchannels(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     Chunk *c;
     Mainwindow *w = MAINWINDOW(user_data);
     player_stop();
     if (w->doc->chunk->format.channels == 1)
	  user_info(_("There already is only one channel!"));
     else {
	  c = chunk_onechannel(w->doc->chunk,dither_editing,w->statusbar);
	  if (c) document_update(w->doc,c,0,0);
     }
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
     GtkAccelGroup* ag;
     GtkWidget *window,*table,*notebook,*frame,*label,*button,*box1,*box2;
     int i;
     GtkWidget *scrolledwindow1, *viewport1, *label2;
     gchar *c;
     Mainwindow *mw = MAINWINDOW(user_data);
     PangoFontDescription *pfd;
     ag = gtk_accel_group_new();

     window = gtk_window_new (GTK_WINDOW_TOPLEVEL);

     gtk_container_set_border_width (GTK_CONTAINER (window), 10);
     gtk_window_set_position (GTK_WINDOW (window), GTK_WIN_POS_CENTER);	// Centre the window
     gtk_window_set_default_size (GTK_WINDOW (window), 700, 400);	// Make readable
     gtk_window_set_title (GTK_WINDOW (window), _("mhWaveEdit Help"));

     box1 = gtk_vbox_new (FALSE, 0);
     gtk_container_add (GTK_CONTAINER (window), box1);
     gtk_widget_show (box1);

     box2 = gtk_vbox_new (FALSE, 10);
     gtk_container_set_border_width (GTK_CONTAINER (box2), 1);
     gtk_box_pack_start (GTK_BOX (box1), box2, TRUE, TRUE, 0);
     gtk_widget_show (box2);

     table = gtk_table_new (4, 6, FALSE);
     gtk_box_pack_start (GTK_BOX (box2), table, TRUE, TRUE, 0);

     notebook = gtk_notebook_new ();
     gtk_table_attach_defaults (GTK_TABLE (table), notebook, 0, 6, 0, 1);
     gtk_widget_show (notebook);

     for (i=0; i<help_page_count; i++)
     {
	frame = gtk_frame_new (NULL);
	gtk_container_set_border_width (GTK_CONTAINER (frame), 10);
	gtk_widget_show (frame);

	scrolledwindow1 = gtk_scrolled_window_new (NULL, NULL);
	gtk_widget_show (scrolledwindow1);
	gtk_container_add (GTK_CONTAINER (frame), scrolledwindow1);
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolledwindow1), 
					GTK_POLICY_NEVER, GTK_POLICY_ALWAYS);

	viewport1 = gtk_viewport_new (NULL, NULL);
	gtk_widget_show (viewport1);
	gtk_container_add (GTK_CONTAINER (scrolledwindow1), viewport1);

	c = get_help_page_contents(i);
	label2 = gtk_label_new (c);
	g_free(c);
if (i==HELP_PAGE_SHORTCUTS)	// Keyboard tab only
{
     GtkStyle *style = gtk_widget_get_style(GTK_WIDGET(mw));
     pfd = pango_font_description_copy_static(style->font_desc);
     pango_font_description_set_family_static(pfd, "Monospace");
     gtk_widget_modify_font(label2, pfd);
     pango_font_description_free(pfd);
}
	gtk_container_add (GTK_CONTAINER (viewport1), label2);
	gtk_widget_set_can_focus(label2,TRUE);
	gtk_label_set_justify (GTK_LABEL (label2), GTK_JUSTIFY_LEFT);
	gtk_label_set_line_wrap (GTK_LABEL (label2), TRUE);
	gtk_misc_set_alignment (GTK_MISC (label2), 0, 0);
	gtk_misc_set_padding (GTK_MISC (label2), 5, 5);
	gtk_widget_show (label2);


	label = gtk_label_new (_(help_page_titles[i]));
	gtk_notebook_append_page (GTK_NOTEBOOK (notebook), frame, label);
     }

     /* Show default page (defined in help.h) */
     gtk_notebook_set_current_page (GTK_NOTEBOOK(notebook),HELP_PAGE_DEFAULT);
     gtk_notebook_set_tab_pos (GTK_NOTEBOOK (notebook), GTK_POS_LEFT);

     box2 = gtk_vbox_new (FALSE, 10);
     gtk_container_set_border_width (GTK_CONTAINER (box2), 1);
     gtk_box_pack_start (GTK_BOX (box1), box2, FALSE, TRUE, 0);
     gtk_widget_show (box2);

     button = gtk_button_new_with_label (_("Close"));
     gtk_widget_add_accelerator (button, "clicked", ag, GDK_KEY_KP_Enter, 0, 
				 (GtkAccelFlags) 0);
     gtk_widget_add_accelerator (button, "clicked", ag, GDK_KEY_Return, 0, 
				 (GtkAccelFlags) 0);
     gtk_widget_add_accelerator (button, "clicked", ag, GDK_KEY_Escape, 0, 
				 (GtkAccelFlags) 0);
     gtk_widget_set_can_default(button,TRUE);
     g_signal_connect_swapped(button,"clicked",G_CALLBACK(gtk_widget_destroy),
			      window);
     gtk_box_pack_start (GTK_BOX (box2), button, TRUE, TRUE, 0);
     gtk_widget_show (button);

     gtk_widget_show (table);
     gtk_widget_show (window);
     gtk_window_add_accel_group(GTK_WINDOW (window), ag);
}

static void help_about(GSimpleAction *action, GVariant *parameter,
		       gpointer user_data)
{
     GtkAccelGroup* ag;
     gchar *p;
     GtkWidget *a,*b,*c;
     ag = gtk_accel_group_new();
     a = gtk_window_new(GTK_WINDOW_TOPLEVEL);
     gtk_window_set_modal(GTK_WINDOW(a),TRUE);
     gtk_window_set_title(GTK_WINDOW(a),_("About mhWaveEdit"));
     gtk_container_set_border_width(GTK_CONTAINER(a),5);
     set_dialog_parent(GTK_WINDOW(a));
     b = gtk_vbox_new(FALSE,10);
     gtk_container_add(GTK_CONTAINER(a),b);
     gtk_widget_show(b);
     c = gtk_label_new(PROGRAM_VERSION_STRING);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     c = gtk_hseparator_new();
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     c = gtk_label_new(_("Created by Magnus Hjorth (magnus.hjorth@home.se)\n"
	  "Copyright 2002-2018, Magnus Hjorth"));
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     c = gtk_hseparator_new();
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);     
     p = g_strdup_printf(_("Current sound driver: %s"),sound_driver_name());
     c = gtk_label_new(p);
     g_free(p);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     c = gtk_hseparator_new();
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     p = g_strdup_printf(_("Compiled %s %s"), BUILD_DATE, BUILD_TIME);
     c = gtk_label_new(p);
     g_free(p);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
#ifdef USE_DOUBLE_SAMPLES
     c = gtk_label_new(_("Uses double-precision math"));
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
#endif
     c = gtk_hseparator_new();
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     c = gtk_label_new(_("Distributed under GNU General Public License.\n"
		       "For information, see the file COPYING"));
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     c = gtk_button_new_with_label(_("OK"));
     gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_KP_Enter, 0, (GtkAccelFlags) 0);
     gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_Return, 0, (GtkAccelFlags) 0);
     gtk_widget_add_accelerator (c, "clicked", ag, GDK_KEY_Escape, 0, (GtkAccelFlags) 0);
     g_signal_connect_swapped(c,"clicked",G_CALLBACK(gtk_widget_destroy),a);
     gtk_box_pack_start(GTK_BOX(b),c,FALSE,FALSE,0);
     gtk_widget_show(c);
     
     gtk_widget_show(a);
     gtk_window_add_accel_group(GTK_WINDOW (a), ag);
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

static void edit_record(GSimpleAction *action, GVariant *parameter,
			gpointer user_data)
{
     Mainwindow *wnd = MAINWINDOW (user_data);
     Chunk *c;
     int noverruns, i;
     off_t overrun_locs[10];
     gchar s[2], *str;
     player_stop();
     c = record_dialog_execute(&noverruns, overrun_locs);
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
	       user_warning(str);
	       g_free(str);
	  }
     }
}

static void edit_preferences(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
    gtk_widget_show(config_dialog_new());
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
	  gtk_widget_show(w->hzoom_icon);
	  gtk_widget_show(w->hzoom_slider);
     } else {
	  gtk_widget_hide(w->hzoom_icon);
	  gtk_widget_hide(w->hzoom_slider);
     }
}

static void view_vertzoom(GSimpleAction *action, GVariant *value,
			  gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     g_simple_action_set_state(action,value);
     if (w->vzoom_icon == NULL) return;
     if (g_variant_get_boolean(value)) {
	  gtk_widget_show(w->vzoom_icon);
	  gtk_widget_show(w->vzoom_slider);
	  gtk_widget_show(GTK_WIDGET(w->vzoom_label));
     } else {
	  gtk_widget_hide(w->vzoom_icon);
	  gtk_widget_hide(w->vzoom_slider);
	  gtk_widget_hide(GTK_WIDGET(w->vzoom_label));
     }
}

static void view_speed(GSimpleAction *action, GVariant *value,
		       gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     g_simple_action_set_state(action,value);
     if (w->speed_icon == NULL) return;
     if (g_variant_get_boolean(value)) {
	  gtk_widget_show(w->speed_icon);
	  gtk_widget_show(w->speed_slider);
	  if (w->show_labels) gtk_widget_show(GTK_WIDGET(w->speed_label));
     } else {
	  gtk_widget_hide(w->speed_icon);
	  gtk_widget_hide(w->speed_slider);
	  gtk_widget_hide(GTK_WIDGET(w->speed_label));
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
	       gtk_widget_show(GTK_WIDGET(w->vzoom_label));
	  if (gtk_widget_get_visible(w->speed_slider))
	       gtk_widget_show(GTK_WIDGET(w->speed_label));
     } else {
	  gtk_widget_hide(GTK_WIDGET(w->vzoom_label));
	  gtk_widget_hide(GTK_WIDGET(w->speed_label));	  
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

static void edit_insertsilence(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     Mainwindow *w = MAINWINDOW ( user_data );
     gfloat f;
     off_t cp;
     Chunk *c,*nc;
     /* Playback moves the cursor while the dialog is open */
     cp = w->doc->cursorpos;
     if (user_input_float(_("Seconds of silence: "),_("Insert Silence"),0.0,
			  GTK_WINDOW(w),&f)) 
	  return;
     if (f<=0.0) return;
     c = chunk_new_silent(&(w->doc->chunk->format),f);
     nc = chunk_insert(w->doc->chunk, c, cp);
     document_update_select(w->doc, nc, cp, c->length, cp, cp + c->length);
     object_sink(c);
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
     gtk_widget_show(goto_dialog_new(MAINWINDOW(user_data)));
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
     document_apply_cb(MAINWINDOW(user_data)->doc,effects_normalize_proc,
		       TRUE,NULL);
}

static void effects_normalizeto(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     gboolean b;
     gfloat val;
     val = inifile_get_gfloat("lastNormLevel",1.0);
     b = user_input_float(_("Level: "),_("Normalize to..."),val,
			  GTK_WINDOW(user_data),&val);
     if (b) return;
     b = document_apply_cb(MAINWINDOW(user_data)->doc,effects_normalize_proc,
			   TRUE,&val);
     if (b) return;
     inifile_set_gfloat("lastNormLevel",val);    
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

static void cursor_findzerocrossing_leftall(GSimpleAction *action, GVariant *parameter,
					    gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     off_t newpos;

     newpos = chunk_zero_crossing_all_reverse(
      w->doc->chunk,w->statusbar,w->doc->cursorpos);

     if(newpos >= 0) {
         document_set_cursor(w->doc,newpos);
     }
}

static void cursor_findzerocrossing_rightall(GSimpleAction *action, GVariant *parameter,
					     gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     off_t newpos;

     newpos = chunk_zero_crossing_all_forward(
      w->doc->chunk,w->statusbar,w->doc->cursorpos);

     if(newpos >= 0) {
         document_set_cursor(w->doc,newpos);
     }
}

static void cursor_findzerocrossing_leftany(GSimpleAction *action, GVariant *parameter,
					    gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     off_t newpos;

     newpos = chunk_zero_crossing_any_reverse(
      w->doc->chunk,w->statusbar,w->doc->cursorpos);

     if(newpos >= 0) {
          document_set_cursor(w->doc,newpos);
     }
}

static void cursor_findzerocrossing_rightany(GSimpleAction *action, GVariant *parameter,
					     gpointer user_data)
{
     Mainwindow *w = MAINWINDOW(user_data);
     off_t newpos;

     newpos = chunk_zero_crossing_any_forward(
      w->doc->chunk,w->statusbar,w->doc->cursorpos);

     if(newpos >= 0) {
          document_set_cursor(w->doc,newpos);
     }
}

static Chunk *byteswap_proc(Chunk *chunk, StatusBar *bar, 
			    gpointer user_data)
{
     return chunk_byteswap(chunk);
}

static void effects_byteswap(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     document_apply_cb(MAINWINDOW(user_data)->doc,byteswap_proc,TRUE,NULL);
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
     document_apply_cb(MAINWINDOW(user_data)->doc,fadein_proc,TRUE,NULL);
}

static void effects_fadeout(GSimpleAction *action, GVariant *parameter,
			    gpointer user_data)
{
     document_apply_cb(MAINWINDOW(user_data)->doc,fadeout_proc,TRUE,NULL);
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
     mainwindow_open(MAINWINDOW(user_data),fn);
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
     GtkAllocation al;

     if (clipboard != NULL) available |= NEED_CLIPBOARD;
     if (d != NULL) {
	  available |= NEED_FILE;
	  if (d->selstart != d->selend) available |= NEED_SELECTION;
	  if (document_can_undo(d)) available |= NEED_UNDO;
	  if (document_can_redo(d)) available |= NEED_REDO;
	  gtk_widget_get_allocation(GTK_WIDGET(w->view),&al);
	  if (d->viewend-d->viewstart < d->chunk->length ||
	      d->chunk->length > al.width)
	       available |= NEED_ZOOM;
     }
     commands_set_enabled(G_ACTION_MAP(w->actions),commands,
			  ARRAY_LENGTH(commands),available);

     gtk_widget_set_sensitive(w->hzoom_slider,d != NULL);
     gtk_widget_set_sensitive(w->vzoom_slider,d != NULL);
     gtk_widget_set_sensitive(w->speed_slider,d != NULL &&
			      inifile_get_gboolean("varispeed",TRUE));
}

static void set_action_state(Mainwindow *w, const gchar *name, gboolean state)
{
     GAction *a = g_action_map_lookup_action(G_ACTION_MAP(w->actions),name);
     g_simple_action_set_state(G_SIMPLE_ACTION(a),
			       g_variant_new_boolean(state));
}

static void create_actions(Mainwindow *w)
{
     GAction *a;

     w->actions = g_simple_action_group_new();
     gtk_widget_insert_action_group(GTK_WIDGET(w),"win",
				    G_ACTION_GROUP(w->actions));
     g_object_unref(w->actions); /* Still in the window */
     commands_add_actions(G_ACTION_MAP(w->actions),commands,
			  ARRAY_LENGTH(commands),w);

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

     a = g_action_map_lookup_action(G_ACTION_MAP(w->actions),"record");
     g_simple_action_set_enabled(G_SIMPLE_ACTION(a),input_supported());
}

static gboolean shortcut_pressed(GtkAccelGroup *ag, GObject *window,
				 guint key, GdkModifierType mods,
				 const Command *command)
{
     GActionGroup *actions = G_ACTION_GROUP(MAINWINDOW(window)->actions);
     /* Other widgets can use the key if the command is disabled */
     if (!g_action_group_get_action_enabled(actions,command->entry.name))
	  return FALSE;
     g_action_group_activate_action(actions,command->entry.name,NULL);
     return TRUE;
}

static void create_shortcuts(Mainwindow *w)
{
     GtkAccelGroup *ag = gtk_accel_group_new();
     GdkModifierType mods;
     gchar **v;
     guint i,j,key;

     for (i=0; i<ARRAY_LENGTH(commands); i++) {
	  if (commands[i].accels == NULL) continue;
	  v = g_strsplit(commands[i].accels," ",0);
	  for (j=0; v[j]!=NULL; j++) {
	       gtk_accelerator_parse(v[j],&key,&mods);
	       gtk_accel_group_connect(
		    ag,key,mods,0,g_cclosure_new(G_CALLBACK(shortcut_pressed),
						 (gpointer)&commands[i],NULL));
	  }
	  g_strfreev(v);
     }
     gtk_window_add_accel_group(GTK_WINDOW(w),ag);
     g_object_unref(ag);
}

static GtkWidget *create_menu(Mainwindow *w)
{
     GtkWidget *bar;
     GMenu *menu = commands_menu_new(commands,ARRAY_LENGTH(commands));
     GMenuModel *file;

     /* The recent files are the second section of the file menu */
     update_recent_menu();
     file = g_menu_model_get_item_link(G_MENU_MODEL(menu),0,
				       G_MENU_LINK_SUBMENU);
     g_menu_insert_section(G_MENU(file),1,NULL,G_MENU_MODEL(recent_menu));
     g_object_unref(file);

     bar = gtk_menu_bar_new_from_model(G_MENU_MODEL(menu));
     g_object_unref(menu);
     return bar;
}

static GdkPixbuf *load_xpm(char **xpm)
{
     /* The replacement for this deprecated function depends on an image loader
      * that may not be installed. */
     G_GNUC_BEGIN_IGNORE_DEPRECATIONS
     return gdk_pixbuf_new_from_xpm_data((const char **)xpm);
     G_GNUC_END_IGNORE_DEPRECATIONS
}

static void append_button(GtkWidget *toolbar, gboolean toggle,
			  char **xpm, const gchar *tooltip,
			  const gchar *action)
{
     GdkPixbuf *p = load_xpm(xpm);
     gchar *c = g_strconcat("win.",action,NULL);
     GtkToolItem *b = toggle ? gtk_toggle_tool_button_new() :
	  gtk_tool_button_new(NULL,NULL);
     /* Shown behind the arrow if the window is too narrow */
     GtkWidget *item = toggle ? gtk_check_menu_item_new_with_label(tooltip) :
	  gtk_menu_item_new_with_label(tooltip);
     gtk_tool_button_set_icon_widget(GTK_TOOL_BUTTON(b),
				     gtk_image_new_from_pixbuf(p));
     g_object_unref(p);
     gtk_tool_item_set_tooltip_text(b,tooltip);
     gtk_toolbar_insert(GTK_TOOLBAR(toolbar),b,-1);
     gtk_actionable_set_action_name(GTK_ACTIONABLE(b),c);
     gtk_actionable_set_action_name(GTK_ACTIONABLE(item),c);
     gtk_tool_item_set_proxy_menu_item(b,action,item);
     /* Without this, the button replaces the menu item with its own */
     g_signal_connect(b,"create-menu-proxy",G_CALLBACK(gtk_true),NULL);
     g_free(c);
}

static GtkWidget *create_toolbar(void)
{
     GtkWidget *t;
     t = gtk_toolbar_new();
     gtk_toolbar_set_style(GTK_TOOLBAR(t),GTK_TOOLBAR_ICONS);
     append_button(t,FALSE,button_open_xpm,
		   _("Load a file from disk"),
		   "open");
     append_button(t,FALSE,button_save_xpm,
		   _("Save the current file to disk"),
		   "save");
     gtk_toolbar_insert(GTK_TOOLBAR(t),gtk_separator_tool_item_new(),-1);
     append_button(t,FALSE,button_undo_xpm,
		   _("Undo the last change"),
		   "undo");
     append_button(t,FALSE,button_redo_xpm,
		   _("Redo the last undo operation"),
		   "redo");
     gtk_toolbar_insert(GTK_TOOLBAR(t),gtk_separator_tool_item_new(),-1);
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
     gtk_toolbar_insert(GTK_TOOLBAR(t),gtk_separator_tool_item_new(),-1);
     append_button(t,FALSE,button_cursorstart_xpm,
		   _("Set selection start to cursor position"),
		   "set-selection-start");
     append_button(t,FALSE,button_cursorend_xpm,
		   _("Set selection end to cursor position"),
		   "set-selection-end");
     gtk_toolbar_insert(GTK_TOOLBAR(t),gtk_separator_tool_item_new(),-1);
     append_button(t,FALSE,button_play_xpm,
		   _("Play from cursor position"),
		   "play");
     append_button(t,FALSE,button_playselection_xpm,
		   _("Play selected area"),
		   "play-selection-or-all");
     append_button(t,FALSE,button_stop_xpm,
		   _("Stop playing"),
		   "stop");
     gtk_toolbar_insert(GTK_TOOLBAR(t),gtk_separator_tool_item_new(),-1);
     append_button(t,TRUE,button_loop_xpm,
		   _("Loop mode (play over and over)"),
		   "loop");
     append_button(t,TRUE,button_follow_xpm,
		   _("Keep view and playback together"),
		   "follow");
     append_button(t,TRUE,button_bounce_xpm,
		   _("Auto return to playback start"),
		   "auto-return");
     
     gtk_toolbar_insert(GTK_TOOLBAR(t),gtk_separator_tool_item_new(),-1);
     append_button(t,FALSE,button_record_xpm,
		   _("Record"),
		   "record");
     gtk_toolbar_insert(GTK_TOOLBAR(t),gtk_separator_tool_item_new(),-1);
     append_button(t,FALSE,button_mixer_xpm,
		   _("Launch mixer"),
		   "mixer");
     return t;
}

static void mainwindow_view_changed(Document *d, gpointer user_data)
{
     float max_samp,min_samp,current_samp;
     gdouble page_size = d->viewend - d->viewstart, zoom_page = 0.2;
     GtkAllocation al;
     Mainwindow *w = MAINWINDOW(user_data);
     gtk_adjustment_configure ( w->view_adj, d->viewstart, 0, d->chunk->length,
				16, page_size / 2, page_size );
     gtk_widget_get_allocation(GTK_WIDGET(w->view),&al);
     max_samp = w->doc->chunk->length;
     min_samp = al.width;
     current_samp = w->doc->viewend - w->doc->viewstart;
     if (current_samp <= min_samp) {
	  if (current_samp < w->doc->chunk->length) {
	       /* We are zoomed in as far as the slider allows, or longer, so 
		* set it to max */
	       w->zoom_pos = 1.0;
	  } else {
	       /* We're viewing the whole chunk and can't zoom in or out */
	       w->zoom_pos = 0.0;
	       zoom_page = 1.2;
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
     GtkAllocation al;
     Mainwindow *w = MAINWINDOW(user_data);
     gdouble value = gtk_adjustment_get_value(adjustment);

     /* puts("mainwindow_zoom_changed"); */
     /* Set by mainwindow_view_changed. A flag isn't enough: if the user moved
      * the slider, GTK runs this function again after it returns. */
     if (value == w->zoom_pos) return;
     gtk_widget_get_allocation(GTK_WIDGET(w->view),&al);
     current_samp = w->doc->viewend - w->doc->viewstart;
     min_samp = al.width;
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

static gint hzoom_scale_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data)
{
     Mainwindow *mw = MAINWINDOW(user_data);
     if (event->button == 3) {
	  gtk_adjustment_set_value(mw->zoom_adj, 0);
	  return TRUE;
     }
     return FALSE;
}

static gint vzoom_scale_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data)
{
     Mainwindow *mw = MAINWINDOW(user_data);
     if (event->button == 3) {
	  gtk_adjustment_set_value(mw->vertical_zoom_adj, 0);
	  return TRUE;
     }
     return FALSE;
}

static gint speed_scale_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data)
{
     Mainwindow *mw = MAINWINDOW(user_data);
     if (event->button == 3) {
	  gtk_adjustment_set_value(mw->speed_adj, 1.0);
	  return TRUE;
     }
     return FALSE;
}

static void mainwindow_init(Mainwindow *obj)
{
     GtkWidget *a,*b,*c;
     GtkRequisition req;
     GtkTargetEntry gte;
     GdkPixbuf *icon;
     guint32 vzoom_max;

     if (!window_geometry_stack_inited) {
	  if (inifile_get_gboolean("useGeometry",FALSE))
	       window_geometry_stack = 
		    geometry_stack_from_inifile("windowGeometry");
	  window_geometry_stack_inited = TRUE;
	  load_recent();
	  recent_menu = g_menu_new();
     }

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
     g_signal_connect(obj->statusbar,"progress_end",G_CALLBACK(procend),obj);
     obj->sensitive = TRUE;
     obj->vzoom_icon = obj->vzoom_slider = NULL;
     obj->hzoom_icon = obj->hzoom_slider = NULL;
     obj->speed_icon = obj->speed_slider = NULL;
     obj->speed_label = GTK_LABEL(gtk_label_new("S: 500%"));
     gtk_misc_set_alignment(GTK_MISC(obj->speed_label),0.0,0.0);
     /* The size of a hidden widget is 0 */
     gtk_widget_show(GTK_WIDGET(obj->speed_label));
     gtk_widget_size_request(GTK_WIDGET(obj->speed_label),&req);
     gtk_widget_set_size_request(GTK_WIDGET(obj->speed_label),
				  req.width,req.height);
     obj->vzoom_label = GTK_LABEL(gtk_label_new("V: 1.000"));
     gtk_misc_set_alignment(GTK_MISC(obj->vzoom_label),0.0,0.0);
     gtk_widget_show(GTK_WIDGET(obj->vzoom_label));
     gtk_widget_size_request(GTK_WIDGET(obj->vzoom_label),&req);
     gtk_widget_set_size_request(GTK_WIDGET(obj->vzoom_label),
				  req.width,req.height);

     
     fix_title ( obj );
     icon = load_xpm(icon_xpm);
     gtk_window_set_icon(GTK_WINDOW(obj),icon);
     g_object_unref(icon);
     
     /* Bygg upp komponenterna */
     a = gtk_vbox_new( FALSE, 0 );
     gtk_container_add(GTK_CONTAINER(obj),a);
     create_actions( obj );
     create_shortcuts( obj );
     b = create_menu( obj );
     obj->menubar = b;
     gtk_box_pack_start(GTK_BOX(a),b,FALSE,FALSE,0);
     b = gtk_table_new(3,4,FALSE);
     gtk_box_pack_start(GTK_BOX(a),b,TRUE,TRUE,0);

     c = create_toolbar();
     obj->toolbar = c;

     gtk_table_attach(GTK_TABLE(b),c,0,1,0,1,GTK_SHRINK|GTK_FILL,GTK_FILL,0,0);

     c = bitmap_new_from_data(vzoom_bits, vzoom_width, vzoom_height);
     bitmap_set_fg(BITMAP(c),0.8);     
     gtk_table_attach(GTK_TABLE(b),c,1,2,0,1,GTK_FILL,0,0,0);
     obj->vzoom_icon = c;

     c = bitmap_new_from_data(hzoom_bits, hzoom_width, hzoom_height);
     bitmap_set_fg(BITMAP(c),0.8);
     gtk_table_attach(GTK_TABLE(b),c,2,3,0,1,GTK_FILL,0,0,0);
     obj->hzoom_icon = c;

     c = bitmap_new_from_data(speed_bits, speed_width, speed_height);
     bitmap_set_fg(BITMAP(c),0.8);
     gtk_table_attach(GTK_TABLE(b),c,3,4,0,1,GTK_FILL,0,0,0);
     obj->speed_icon = c;

     gtk_table_attach(GTK_TABLE(b),GTK_WIDGET(obj->view),0,1,1,2,
		      GTK_EXPAND|GTK_FILL|GTK_SHRINK,
		      GTK_EXPAND|GTK_FILL|GTK_SHRINK,0,0);

     c = gtk_vscale_new ( obj->zoom_adj );
     g_signal_connect(c,"button_press_event",G_CALLBACK(hzoom_scale_press),obj);
     gtk_scale_set_digits(GTK_SCALE(c),3);
     gtk_scale_set_draw_value (GTK_SCALE(c), FALSE);
     gtk_table_attach(GTK_TABLE(b),c,2,3,1,2,0,GTK_EXPAND|GTK_FILL,0,0);
     obj->hzoom_slider = c;

     c = gtk_vscale_new ( obj->vertical_zoom_adj );
     g_signal_connect(c,"button_press_event",G_CALLBACK(vzoom_scale_press),obj);
     gtk_scale_set_digits(GTK_SCALE(c),3);
     gtk_scale_set_draw_value (GTK_SCALE(c), FALSE);
     gtk_table_attach(GTK_TABLE(b),c,1,2,1,2,0,GTK_EXPAND|GTK_FILL,0,0);
     obj->vzoom_slider = c;

     c = gtk_vscale_new ( obj->speed_adj );
     g_signal_connect(c,"button_press_event",G_CALLBACK(speed_scale_press),obj);
     gtk_scale_set_digits(GTK_SCALE(c),2);
     gtk_scale_set_draw_value (GTK_SCALE(c), FALSE);
     /* gtk_range_set_update_policy(GTK_RANGE(c),GTK_UPDATE_DELAYED); */
     gtk_range_set_inverted(GTK_RANGE(c),TRUE);
     gtk_table_attach(GTK_TABLE(b),c,3,4,1,2,0,GTK_EXPAND|GTK_FILL,0,0);
     obj->speed_slider = c;

     c = gtk_hscrollbar_new ( obj->view_adj );
     gtk_table_attach(GTK_TABLE(b),c,0,1,2,3,GTK_FILL,0,0,0);

     c = GTK_WIDGET(obj->speed_label);
     gtk_table_attach(GTK_TABLE(b),c,1,4,3,4,GTK_FILL,0,2,0);

     c = gtk_event_box_new();
     gtk_container_add(GTK_CONTAINER(c),GTK_WIDGET (obj->statusbar));
     gtk_table_attach(GTK_TABLE(b),c,0,1,3,4,GTK_FILL,0,0,0);

     c = GTK_WIDGET(obj->vzoom_label);
     gtk_table_attach(GTK_TABLE(b),c,1,4,2,3,GTK_FILL,0,2,0);

     gtk_adjustment_value_changed(obj->speed_adj);
     gtk_adjustment_value_changed(obj->vertical_zoom_adj);
     gtk_widget_show_all(a);

     if (!inifile_get_gboolean(INI_SETTING_VZOOM,INI_SETTING_VZOOM_DEFAULT)) {
	  gtk_widget_hide(obj->vzoom_icon);
	  gtk_widget_hide(obj->vzoom_slider);
	  gtk_widget_hide(GTK_WIDGET(obj->vzoom_label));
     }

     if (!inifile_get_gboolean(INI_SETTING_HZOOM,INI_SETTING_HZOOM_DEFAULT)) {
	  gtk_widget_hide(obj->hzoom_icon);
	  gtk_widget_hide(obj->hzoom_slider);
     }
     
     if (!inifile_get_gboolean(INI_SETTING_SPEED,INI_SETTING_SPEED_DEFAULT)) {
	  gtk_widget_hide(obj->speed_icon);
	  gtk_widget_hide(obj->speed_slider);
	  gtk_widget_hide(GTK_WIDGET(obj->speed_label));
     }

     obj->show_labels = inifile_get_gboolean(INI_SETTING_SLABELS,INI_SETTING_SLABELS_DEFAULT);
     if (!obj->show_labels) {
	  gtk_widget_hide(GTK_WIDGET(obj->vzoom_label));
	  gtk_widget_hide(GTK_WIDGET(obj->speed_label));
     }

     update_actions(obj);

     if (!geometry_stack_pop(&window_geometry_stack,NULL,GTK_WINDOW(obj)))
	  /* The whole toolbar fits, if the theme's buttons aren't larger than in
	   * the default theme */
	  gtk_window_set_default_size(GTK_WINDOW(obj),920,230);

     /* Setup drag'n'drop target */
     gte.target = "text/uri-list";
     gte.flags = gte.info = 0;
     gtk_drag_dest_set(GTK_WIDGET(obj), GTK_DEST_DEFAULT_ALL, &gte, 1, 
		       GDK_ACTION_COPY | GDK_ACTION_MOVE);
}

GtkWidget *mainwindow_new(void)
{
     return GTK_WIDGET( g_object_new(mainwindow_get_type(),NULL) );
}

GtkWidget *mainwindow_new_with_file(char *filename, gboolean log)
{
     Mainwindow *w;
     Document *doc;
     gchar *d;
     w = MAINWINDOW ( mainwindow_new() );
     d = make_filename_rooted(filename);
     doc = document_new_with_file(d, w->statusbar);
     if (doc != NULL) {
          mainwindow_set_document(w, doc, d);
          if (log) {
	       inifile_set("lastOpenFile",d);
	       recent_file(d);
	  }
     }
     g_free(d);
     return GTK_WIDGET(w);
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
