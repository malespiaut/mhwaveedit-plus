/*
 * Copyright (C) 2003 2004 2007 2009 2011, Magnus Hjorth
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
#include <gdk/gdkkeysyms.h>

#include <string.h>
#include "effectbrowser.h"
#include "volumedialog.h"
#include "speeddialog.h"
#include "sampleratedialog.h"
#include "samplesizedialog.h"
#include "combinechannelsdialog.h"
#include "pipedialog.h"
#include "inifile.h"
#include "documentlist.h"
#include "um.h"
#include "gettext.h"
#include "mapchannelsdialog.h"
#include "sandwichdialog.h"
#include "commands.h"

struct source {
     gchar tag;
     gchar *name;
     effect_register_rebuild_func rebuild_func;
     effect_register_get_func get_func;
     gpointer rebuild_func_data,get_func_data;
     int is_new;
};

struct effect {
     gchar *name,*title,*location,*author,source_tag;
     gboolean process_tag;
};

static ListObject *effect_list = NULL;
static GSList *sources = NULL;

static GSList *geometry_stack = NULL;
static gboolean geometry_stack_inited = FALSE;

G_DEFINE_TYPE(EffectBrowser,effect_browser,GTK_TYPE_WINDOW)

static void list_widget_rebuild(EffectBrowser *eb);

void effect_register_add_source(gchar *name, gchar tag,
				effect_register_rebuild_func rebuild_func,
				gpointer rebuild_func_data,
				effect_register_get_func get_func,
				gpointer get_func_data)
{
     struct source *s;
     s = g_malloc(sizeof(*s));
     s->tag = tag;
     s->name = name;
     s->rebuild_func = rebuild_func;
     s->rebuild_func_data = rebuild_func_data;
     s->get_func = get_func;
     s->get_func_data = get_func_data;
     s->is_new = TRUE;
     sources = g_slist_append(sources,s);
}

void effect_register_add_effect(gchar source_tag, const gchar *name, 
				const gchar *title, const gchar *author, 
				const gchar *location)
{
     struct effect *e;
     e = g_malloc(sizeof(*e));
     e->source_tag = source_tag;
     e->name = g_strdup(name);
     e->title = g_strdup(title);
     e->author = g_strdup(author);
     e->location = g_strdup(location);
     list_object_add(effect_list, e);
}

static void builtin_rebuild_func(gchar source_tag, gpointer user_data)
{
     gchar *author = _("Built-in");
     static const gchar loc[] = "";     

     effect_register_add_effect(source_tag,"volume",_("Volume adjust/fade"),
				author,loc);
     effect_register_add_effect(source_tag,"srate",_("Convert samplerate"),
				author,loc);
     effect_register_add_effect(source_tag,"ssize",_("Convert sample format"),
				author,loc);
     effect_register_add_effect(source_tag,"mapchannels",_("Map channels"),
				author,loc);
     effect_register_add_effect(source_tag,"combine",_("Combine channels"),
				author,loc);
     effect_register_add_effect(source_tag,"sandwich",
				_("Add channels from other file"),author,loc);
     effect_register_add_effect(source_tag,"speed",_("Speed"),author,loc);
     effect_register_add_effect(source_tag,"pipe",_("Pipe through program"),
				author,loc);
}

static EffectDialog *builtin_get_func(gchar *name, gchar source_tag,
				      gpointer user_data)
{
     GType type = -1;
     if (!strcmp(name,"volume")) type = volume_dialog_get_type();
     else if (!strcmp(name,"srate")) type = samplerate_dialog_get_type();
     else if (!strcmp(name,"ssize")) type = samplesize_dialog_get_type();
     else if (!strcmp(name,"mapchannels")) 
	  type = map_channels_dialog_get_type();
     else if (!strcmp(name,"combine")) 
	  type = combine_channels_dialog_get_type();
     else if (!strcmp(name,"speed")) type = speed_dialog_get_type();
     else if (!strcmp(name,"pipe")) type = pipe_dialog_get_type();
     else if (!strcmp(name,"sandwich")) type = sandwich_dialog_get_type();
     if (type >= 0) 
	  return EFFECT_DIALOG(g_object_new(type,NULL));
     else
	  return NULL;
}

void effect_register_init(void)
{
     /* Add built-in effects source */
     effect_register_add_source("Built-in",'B',builtin_rebuild_func,NULL,
				builtin_get_func,NULL);
}

static void effect_register_update_list(void)
{
     GSList *s;
     struct source *src;
     gboolean b = FALSE;
     
     if (effect_list == NULL)
	  effect_list = list_object_new(FALSE);

     for (s=sources; s!=NULL; s=s->next) {
	  src = (struct source *)s->data;
	  if (src -> is_new) {
	       /* TODO: Cache instead of requesting from source each time */
	       src->rebuild_func(src->tag, src->rebuild_func_data);
	       src->is_new = FALSE;
	       b = TRUE;
	  }
     }
     
     if (b) list_object_notify(effect_list,NULL);
}

void free_effect(struct effect *e)
{
     g_free(e->name);
     g_free(e->title);
     g_free(e->location);
     g_free(e->author);
     g_free(e);
}

void effect_register_rebuild(void)
{
     GSList *s;
     struct source *src;
     GList *old = effect_list->list;
     effect_list->list = NULL;
     for (s=sources; s!=NULL; s=s->next) {
	  src = (struct source *)s->data;
	  src->is_new = TRUE;
     }
     effect_register_update_list();
     /* The effect browsers read the old effects when they are notified */
     g_list_free_full(old,(GDestroyNotify)free_effect);
}

static void effect_browser_remove_effect(EffectBrowser *eb)
{
     if (eb->current_dialog >= 0) 
	  gtk_container_remove
	       (GTK_CONTAINER(eb->dialog_container),
		GTK_WIDGET(eb->dialogs[eb->current_dialog]));
     eb->current_dialog = -1;
}

static void effect_browser_clear_cache(EffectBrowser *eb)
{
     guint i;
     effect_browser_remove_effect(eb);
     for (i=0; i<EFFECT_BROWSER_CACHE_SIZE; i++) {
	  if (eb->dialogs[i] != NULL) {
	       g_object_unref(eb->dialogs[i]);
	       eb->dialogs[i] = NULL;
	  }
	  eb->dialog_effects[i] = NULL;
     }
}

static void effect_browser_dispose(GObject *obj)
{
     EffectBrowser *eb = EFFECT_BROWSER(obj);
     effect_browser_clear_cache(eb);
     G_OBJECT_CLASS(effect_browser_parent_class)->dispose(obj);
}

static void geom_push(EffectBrowser *eb)
{
     gchar *c;
     guint pos;
     GtkAllocation al;
     /* This seems to be the only way to find out handle position */
     gtk_widget_get_allocation(GTK_WIDGET(eb->effect_list_container),&al);
     pos = al.width;
     c = g_strdup_printf("%d",pos);
     geometry_stack_push(GTK_WINDOW(eb),c,&geometry_stack);
     g_free(c);
}

static gint effect_browser_delete_event(GtkWidget *widget, GdkEventAny *event)
{
     geom_push(EFFECT_BROWSER(widget));
     if (GTK_WIDGET_CLASS(effect_browser_parent_class)->delete_event)
	  return GTK_WIDGET_CLASS(effect_browser_parent_class)->delete_event(widget,event);
     else
	  return FALSE;
}

static void effect_browser_class_init(EffectBrowserClass *klass)
{
     G_OBJECT_CLASS(klass)->dispose = effect_browser_dispose;
     GTK_WIDGET_CLASS(klass)->delete_event = effect_browser_delete_event;
}

static void effect_browser_close(EffectBrowser *eb)
{
     geom_push(eb);
     gtk_widget_destroy(GTK_WIDGET(eb));
}

static void apply_click(GtkWidget *widget, EffectBrowser *eb)
{
     gboolean ca,b,mwf;
     if (eb->dl->selected == NULL) {
	  user_error(_("You have no open file to apply the effect to!"));
	  return;
     }

     ca = gtk_toggle_button_get_active(eb->close_after);
     mwf = inifile_get_gboolean("mainwinFront",TRUE);

     if (ca) gtk_widget_hide(GTK_WIDGET(eb));     
     
     b = effect_dialog_apply(eb->dialogs[eb->current_dialog]);
     
     if (ca) {
	  if (b) 
	       gtk_widget_show(GTK_WIDGET(eb));
	  else
	       effect_browser_close(eb);
     } else if (!mwf)
	  gtk_window_present(GTK_WINDOW(eb));
}

static EffectDialog *get_effect_missing_dialog(gchar *name, gchar source_tag)
{
     EffectDialog *ed;
     GtkWidget *w;
     ed = g_object_new(effect_dialog_get_type(),NULL);
     w = gtk_label_new(_("This effect could not be loaded."));
     gtk_widget_set_hexpand(w,TRUE);
     gtk_container_add(ed->input_area,w);
     gtk_widget_show(w);
     return ed;
}

static void effect_browser_set_effect_main(EffectBrowser *eb, struct effect *e)
{
     int i;
     EffectDialog *ed;
     GSList *s;
     struct source *src;
     gchar *c;

     effect_browser_remove_effect(eb);

     /* Check dialog cache */
     for (i=0; i<EFFECT_BROWSER_CACHE_SIZE; i++) {
	  if (eb->dialog_effects[i] == e) break;
     }

     if (i >= EFFECT_BROWSER_CACHE_SIZE) {
	  /* Dialog not in cache */

	  /* Make room in top of cache */
	  for (i=0; i<EFFECT_BROWSER_CACHE_SIZE; i++) {
	       if (eb->dialog_effects[i] == NULL) break;
	  }
	  if (i >= EFFECT_BROWSER_CACHE_SIZE) {
	       /* No room in cache, throw out last element */
	       i = EFFECT_BROWSER_CACHE_SIZE-1;
	       g_object_unref(eb->dialogs[i]);
	       eb->dialogs[i] = NULL;
	       eb->dialog_effects[i] = NULL;
	  }
	  for (; i>0; i--) {
	       eb->dialogs[i] = eb->dialogs[i-1];
	       eb->dialog_effects[i] = eb->dialog_effects[i-1];
	  }

	  /* Get the new dialog */

	  ed = NULL;
	  for (s=sources; s!=NULL; s=s->next) {
	       src = (struct source *)s->data;
	       if (src->tag == e->source_tag) {
		    ed = src->get_func(e->name, e->source_tag,
				       src->get_func_data);
		    effect_dialog_setup(ed, e->name, eb);
		    break;
	       }
	  }

	  if (ed == NULL)
	       ed = get_effect_missing_dialog(e->name,e->source_tag);	  

	  g_assert(i == 0);
	  eb->dialogs[i] = ed;
	  g_object_ref_sink(ed);
	  eb->dialog_effects[i] = e;
     }

     eb->current_dialog = i;

     gtk_container_add(eb->dialog_container,
		       GTK_WIDGET(eb->dialogs[i]));
     gtk_widget_show(GTK_WIDGET(eb->dialogs[i]));

     c = g_strdup_printf("%c%s",e->source_tag,e->name);
     inifile_set("lastEffect",c);
     g_free(c);
}

void effect_browser_invalidate_effect(EffectBrowser *eb, gchar *effect_name, 
				      gchar source_tag)
{
     gboolean displayed = FALSE;
     struct effect *e;
     gint i=0;

     /* Search the cache for the effect */
     for (i=0; i<EFFECT_BROWSER_CACHE_SIZE; i++) {
	  e = eb->dialog_effects[i];
	  if (e != NULL && e->source_tag == source_tag && 
	      !strcmp(e->name, effect_name))
	       break;
     }

     if (i >= EFFECT_BROWSER_CACHE_SIZE) return; /* Not found */
     
     displayed = (i == eb->current_dialog);
     if (displayed) effect_browser_remove_effect(eb);
     g_object_unref(eb->dialogs[i]);
     eb->dialogs[i] = NULL;
     eb->dialog_effects[i] = NULL;
     if (displayed) effect_browser_set_effect_main(eb,e);
}

static void effect_browser_select(TextList *list, gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);     
     struct effect *effect;
     
     effect = text_list_get_data(list,text_list_selected_index(list));
     if (effect == NULL) return; /* The list is being rebuilt */
     effect_browser_set_effect_main(eb,effect);
}

static void save_effect_order(EffectBrowser *eb)
{
     gint i;
     gchar *c,*d;
     struct effect *effect;
     for (i=0; (effect=text_list_get_data(eb->list_widget,i)) != NULL; i++) {
	  c = g_strdup_printf("effectBrowserOrder%d",i);
	  d = g_strdup_printf("%c%s",effect->source_tag,effect->name);
	  inifile_set(c,d);
	  g_free(c);
	  g_free(d);
     }
     c = g_strdup_printf("effectBrowserOrder%d",i);
     inifile_set(c,NULL);
     g_free(c);
}

static void moveup_main(EffectBrowser *eb, int i)
{
     if (i <= 0) return;
     text_list_move(eb->list_widget,i,i-1);
     save_effect_order(eb);    
}

static void movedown_main(EffectBrowser *eb, int i)
{
     if (i < 0) return;
     text_list_move(eb->list_widget,i,i+1);
     save_effect_order(eb);    
}

static void movetop_main(EffectBrowser *eb, int i)
{
     if (i < 0) return;
     text_list_move(eb->list_widget,i,0);
     save_effect_order(eb);    
}

static void movebot_main(EffectBrowser *eb, int i)
{
     int last = 0;
     if (i < 0) return;
     while (text_list_get_data(eb->list_widget,last+1) != NULL) last++;
     text_list_move(eb->list_widget,i,last);
     save_effect_order(eb);    
}

static void list_item_moveup(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     moveup_main(eb,eb->clicked_index);
}

static void list_item_movedown(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     movedown_main(eb,eb->clicked_index);
}

static void list_item_movetotop(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     movetop_main(eb,eb->clicked_index);
}

static void list_item_movetobottom(GSimpleAction *action, GVariant *parameter,
				   gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     movebot_main(eb,eb->clicked_index);
}

static void list_item_sort_main(EffectBrowser *eb, GCompareFunc compfunc)
{
     /* Not the quickest way, but preserves original order if compfunc 
	returns >0 when objects are equal */
     GList *l,*m=NULL;
     gint i;
     struct effect *e;
     gchar *c,*d;
     for (i=0; (e=text_list_get_data(eb->list_widget,i)) != NULL; i++)
	  m = g_list_insert_sorted(m,e,compfunc);
     for (l=m,i=0; l!=NULL; l=l->next,i++) {
	  e = (struct effect *)l->data;
	  c = g_strdup_printf("effectBrowserOrder%d",i);
	  d = g_strdup_printf("%c%s",e->source_tag,e->name);
	  inifile_set(c,d);
	  g_free(d);
	  g_free(c);
     }
     c = g_strdup_printf("effectBrowserOrder%d",i);
     inifile_set(c,NULL);
     g_free(c);
     g_list_free(m);
     list_widget_rebuild(eb);
}

gint title_sort_func(gconstpointer a, gconstpointer b)
{
     struct effect const *ae = a, *be = b;
     int i;
     i = strcmp(ae->title,be->title);
     if (i==0) return 1; else return i;
}

gint auth_sort_func(gconstpointer a, gconstpointer b)
{
     struct effect const *ae = a, *be = b;
     int i;
     i = strcmp(ae->author,be->author);
     if (i==0) return 1; else return i;
}

gint type_sort_func(gconstpointer a, gconstpointer b)
{
     struct effect const *ae = a, *be = b;
     int i;
     i = ae->source_tag - be->source_tag;
     if (i==0) return 1; else return i;
}

gint loc_sort_func(gconstpointer a, gconstpointer b)
{
     struct effect const *ae = a, *be = b;
     int i;
     i = strcmp(ae->location,be->location);
     if (i==0) return 1; else return i;
}


static void list_item_sortbytitle(GSimpleAction *action, GVariant *parameter,
				  gpointer user_data)
{     
     list_item_sort_main(EFFECT_BROWSER(user_data), title_sort_func);
}

static void list_item_sortbytype(GSimpleAction *action, GVariant *parameter,
				 gpointer user_data)
{
     list_item_sort_main(EFFECT_BROWSER(user_data), type_sort_func);
}

static void list_item_sortbyloc(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     list_item_sort_main(EFFECT_BROWSER(user_data), loc_sort_func);
}

static void list_item_sortbyauth(GSimpleAction *action, GVariant *parameter,
				 gpointer user_data)
{
     list_item_sort_main(EFFECT_BROWSER(user_data), auth_sort_func);
}

static void list_item_unsort(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     inifile_set("effectBrowserOrder0",NULL);
     list_widget_rebuild(EFFECT_BROWSER(user_data));
}

static void list_item_rebuild(GSimpleAction *action, GVariant *parameter,
			      gpointer user_data)
{
     effect_register_rebuild();
}

static const Command popup_commands[] = {
     { N_("/Move Up"), NULL, 0, { "move-up", list_item_moveup } },
     { N_("/Move Down"), NULL, 0, { "move-down", list_item_movedown } },
     { N_("/Move to Top"), NULL, 0, { "move-to-top", list_item_movetotop } },
     { N_("/Move to Bottom"), NULL, 0,
       { "move-to-bottom", list_item_movetobottom } },
     { "/sep1" },
     { N_("/Sort by Name"), NULL, 0, { "sort-by-name", list_item_sortbytitle } },
     { N_("/Sort by Type"), NULL, 0, { "sort-by-type", list_item_sortbytype } },
     { N_("/Sort by Location"), NULL, 0,
       { "sort-by-location", list_item_sortbyloc } },
     { N_("/Sort by Author"), NULL, 0,
       { "sort-by-author", list_item_sortbyauth } },
     { "/sep2" },
     { N_("/Restore Order"), NULL, 0, { "restore-order", list_item_unsort } },
     { N_("/Rebuild Effect List"), NULL, 0, { "rebuild", list_item_rebuild } }
};

static void create_popup(EffectBrowser *eb)
{
     GSimpleActionGroup *actions = g_simple_action_group_new();
     GMenu *menu = commands_menu_new(popup_commands,
				     ARRAY_LENGTH(popup_commands));
     commands_add_actions(G_ACTION_MAP(actions),popup_commands,
			  ARRAY_LENGTH(popup_commands),eb);
     gtk_widget_insert_action_group(GTK_WIDGET(eb),"win",
				    G_ACTION_GROUP(actions));
     g_object_unref(actions);
     eb->popup = GTK_POPOVER(
	  gtk_popover_new_from_model(GTK_WIDGET(eb->list_widget),
				     G_MENU_MODEL(menu)));
     g_object_unref(menu);
}

static void list_right_click(GtkGestureMultiPress *gesture, gint n_press, 
			     gdouble x, gdouble y, gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     GdkRectangle r = { x, y, 1, 1 };
     eb->clicked_index = text_list_index_at_y(eb->list_widget,y);
     if (eb->clicked_index < 0) return;
     gtk_popover_set_pointing_to(eb->popup,&r);
     gtk_popover_popup(eb->popup);
}

static gboolean list_keypress(GtkEventControllerKey *controller, guint keyval,
			      guint keycode, GdkModifierType state, 
			      gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     GtkAllocation al;
     if (keyval != GDK_KEY_Menu && 
	 (keyval != GDK_KEY_F10 || (state & GDK_SHIFT_MASK) == 0))
	  return FALSE;
     eb->clicked_index = text_list_selected_index(eb->list_widget);
     if (eb->clicked_index < 0) return FALSE;
     gtk_widget_get_allocation
	  (GTK_WIDGET(gtk_list_box_get_selected_row
		      (GTK_LIST_BOX(eb->list_widget))),&al);
     gtk_popover_set_pointing_to(eb->popup,&al);
     gtk_popover_popup(eb->popup);
     return TRUE;
}

static void add_list_item_main(struct effect *e, EffectBrowser *eb)
{
     gchar *c,*d;
     c = g_strdup_printf("[%c] %s",e->source_tag,e->title);

     /* Translate here for keeping compatibility with old translations */
     /* New translations should translate the title without the prefix */
     if (e->source_tag == 'B' || e->source_tag == 'S') d = _(c); else d = c;

     text_list_append(eb->list_widget,d,e);
     g_free(c);
}

static void add_list_item(gpointer item, gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     struct effect *e = (struct effect *)item;
     add_list_item_main(e,eb);
}

static void top_click(GtkButton *button, gpointer user_data)
{     
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     movetop_main(eb,text_list_selected_index(eb->list_widget));
}

static void bottom_click(GtkButton *button, gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     movebot_main(eb,text_list_selected_index(eb->list_widget));
}

static void up_click(GtkButton *button, gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     moveup_main(eb, text_list_selected_index(eb->list_widget));
}

static void down_click(GtkButton *button, gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     movedown_main(eb, text_list_selected_index(eb->list_widget));
}

static void add_list_widget_items(EffectBrowser *eb)
{
     gint i;
     gchar *c,*d;
     GList *l;
     struct effect *e;
     if (inifile_get("effectBrowserOrder0",NULL) == NULL) {
	  list_object_foreach(effect_list,add_list_item,eb);
     } else {
	  for (l=effect_list->list; l!=NULL; l=l->next) {
	       e = (struct effect *)l->data;
	       e->process_tag = FALSE;
	  }
	  for (i=0; ; i++) {
	       c = g_strdup_printf("effectBrowserOrder%d",i);
	       d = inifile_get(c,NULL);
	       g_free(c);
	       if (d == NULL) break;
	       for (l=effect_list->list; l!=NULL; l=l->next) {
		    e = (struct effect *)l->data;
		    if (e->process_tag) continue;
		    if (e->source_tag != d[0] || strcmp(e->name,d+1)) continue;
		    add_list_item_main(e,eb);
		    e->process_tag = TRUE;
		    break;
	       }
	  }
	  for (l=effect_list->list; l!=NULL; l=l->next) {
	       e = (struct effect *)l->data;
	       if (!e->process_tag)
		    add_list_item_main(e,eb);
	  }
     }
}

static void list_widget_rebuild(EffectBrowser *eb)
{
     text_list_clear(eb->list_widget);
     add_list_widget_items(eb);
}

static void effect_list_rebuilt(ListObject *list, gpointer item,
				EffectBrowser *eb)
{
     struct effect *e = eb->dialog_effects[eb->current_dialog];
     /* The dialogs point to data of the old effects */
     effect_browser_clear_cache(eb);
     list_widget_rebuild(eb);
     effect_browser_set_effect(eb,e->name,e->source_tag);
     if (eb->current_dialog < 0) effect_browser_set_effect(eb,"volume",'B');
}

static void effect_browser_init(EffectBrowser *eb)
{
     GtkWidget *b,*b1,*b11,*b11w,*b12,*b121,*b122,*b123,*b124,*b2,*b21;
     GtkWidget *b21w,*b22,*b23,*b24,*b25,*b251,*b252;
     GtkAccelGroup* ag;
     GtkGesture *gesture;
     GtkEventController *keys;
     gchar *c,*d;
     gint x,h;

     ag = gtk_accel_group_new();

     memset(eb->dialogs,0,sizeof(eb->dialogs));
     memset(eb->dialog_effects,0,sizeof(eb->dialog_effects));
     eb->current_dialog = -1;
     
     b11w = text_list_new();
     eb->list_widget = TEXT_LIST(b11w);
     create_popup(eb);
     gesture = gtk_gesture_multi_press_new(b11w);
     gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture),3);
     g_signal_connect(gesture,"pressed",G_CALLBACK(list_right_click),eb);
     give_controller(b11w,gesture);
     keys = gtk_event_controller_key_new(b11w);
     g_signal_connect(keys,"key-pressed",G_CALLBACK(list_keypress),eb);
     give_controller(b11w,keys);

     effect_register_update_list();
     add_list_widget_items(eb);

     g_signal_connect_object(effect_list,"item-notify",
			     G_CALLBACK(effect_list_rebuilt),eb,0);

     b11 = gtk_scrolled_window_new(NULL,NULL);
     gtk_widget_show(b11);
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(b11),
				    GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
     gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(b11),
					 GTK_SHADOW_IN);
     gtk_container_add(GTK_CONTAINER(b11),b11w);
     /* Under X11, GTK 3 cuts off a popover at the edge of the window */
     gtk_widget_get_preferred_height(gtk_bin_get_child(GTK_BIN(eb->popup)),NULL,
				     &h);
     gtk_widget_set_size_request(GTK_WIDGET(b11),150,MAX(h,150));
     eb->effect_list_container = GTK_CONTAINER(b11);

     b121 = gtk_button_new_with_mnemonic(C_("Stock label","_Top"));
     gtk_widget_show(b121);
     g_signal_connect(b121,"clicked",G_CALLBACK(top_click),eb);
     b122 = gtk_button_new_with_mnemonic(C_("Stock label","_Up"));
     gtk_widget_show(b122);
     g_signal_connect(b122,"clicked",G_CALLBACK(up_click),eb);
     b123 = gtk_button_new_with_mnemonic(C_("Stock label","_Down"));
     gtk_widget_show(b123);
     g_signal_connect(b123,"clicked",G_CALLBACK(down_click),eb);
     b124 = gtk_button_new_with_mnemonic(C_("Stock label","_Bottom"));
     gtk_widget_show(b124);
     g_signal_connect(b124,"clicked",G_CALLBACK(bottom_click),eb);

     b12 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,5);
     gtk_widget_show(b12);
     gtk_box_pack_start(GTK_BOX(b12),b121,FALSE,FALSE,0);
     gtk_box_pack_start(GTK_BOX(b12),b122,FALSE,FALSE,0);
     gtk_box_pack_start(GTK_BOX(b12),b123,FALSE,FALSE,0);
     gtk_box_pack_start(GTK_BOX(b12),b124,FALSE,FALSE,0);

     b1 = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
     gtk_widget_show(b1);
     gtk_widget_set_vexpand(b11,TRUE);
     gtk_box_pack_start(GTK_BOX(b1),b11,FALSE,TRUE,0);
     gtk_box_pack_start(GTK_BOX(b1),b12,FALSE,FALSE,0);

     b21w = gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
     gtk_widget_show(b21w);
     eb->dialog_container = GTK_CONTAINER(b21w);
     
     b21 = gtk_scrolled_window_new(NULL,NULL);
     gtk_widget_show(b21);
     gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(b21),
				    GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
     gtk_container_add(GTK_CONTAINER(b21),b21w);
  
     b22 = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_show(b22);

     b23 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
     gtk_widget_show(b23);
     eb->mw_list_box = GTK_BOX(b23);

     b24 = gtk_check_button_new_with_label(_("Close dialog after applying "
					     "effect"));
     gtk_widget_show(b24);
     eb->close_after = GTK_TOGGLE_BUTTON(b24);

     b251 = gtk_button_new_with_mnemonic(C_("Stock label","_Apply"));
     gtk_widget_show(b251);
     g_signal_connect(b251,"clicked",G_CALLBACK(apply_click),eb);

     b252 = gtk_button_new_with_mnemonic(C_("Stock label","_Close"));
     gtk_widget_show(b252);
     gtk_widget_add_accelerator (b252, "clicked", ag, GDK_KEY_Escape, 0, (GtkAccelFlags) 0);
     g_signal_connect_swapped(b252,"clicked",G_CALLBACK(effect_browser_close),
			      eb);

     b25 = button_row_new();
     gtk_box_pack_start(GTK_BOX(b25),b251,FALSE,FALSE,0);
     gtk_box_pack_start(GTK_BOX(b25),b252,FALSE,FALSE,0);

     b2 = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
     gtk_widget_show(b2);
     gtk_widget_set_vexpand(b21,TRUE);
     gtk_box_pack_start(GTK_BOX(b2),b21,FALSE,TRUE,0);
     gtk_box_pack_end(GTK_BOX(b2),b25,FALSE,FALSE,0);
     gtk_box_pack_end(GTK_BOX(b2),b24,FALSE,FALSE,0);
     gtk_box_pack_end(GTK_BOX(b2),b23,FALSE,FALSE,0);
     gtk_box_pack_end(GTK_BOX(b2),b22,FALSE,FALSE,0);

     b = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
     gtk_widget_show(b);
     /* A pane that is smaller than its contents is cut off, and geom_push would
      * save the size of the contents */
     gtk_paned_pack1(GTK_PANED(b),b1,FALSE,FALSE);
     gtk_paned_pack2(GTK_PANED(b),b2,TRUE,FALSE);

     gtk_window_set_title(GTK_WINDOW(eb),_("Effects"));
     gtk_window_add_accel_group(GTK_WINDOW (eb), ag);

     if (!geometry_stack_inited) {
	  if (inifile_get_gboolean("useGeometry",FALSE))
	       geometry_stack = geometry_stack_from_inifile("effectGeometry");
	  geometry_stack_inited = TRUE;
     }
     if (!geometry_stack_pop(&geometry_stack,&c,GTK_WINDOW(eb))) {
	 gtk_window_set_position (GTK_WINDOW (eb), GTK_WIN_POS_CENTER);
	 gtk_window_set_default_size(GTK_WINDOW(eb),700,350);	 
     } else {
	  if (c != NULL) {
	       x = strtoul(c,&d,10);
	       if (*d == 0 && *c != 0)
		    gtk_paned_set_position(GTK_PANED(b),x);	       
	       g_free(c);
	  }
     }
     set_margins(b,5,5);
     gtk_container_add(GTK_CONTAINER(eb),b);
     gtk_widget_set_can_default(b251,TRUE);
     gtk_widget_grab_default(GTK_WIDGET(b251));
}

GtkWidget *effect_browser_new(Document *doc)
{
     return effect_browser_new_with_effect(doc,"volume",'B',FALSE);
}

GtkWidget *effect_browser_new_with_effect(Document *doc, gchar *effect, 
					  gchar source_tag, 
					  gboolean close_after)
{
     GtkWidget *w;
     EffectBrowser *eb = 
	  EFFECT_BROWSER(g_object_new(effect_browser_get_type(),NULL));
     g_signal_connect(eb->list_widget,"selection_changed",
		      G_CALLBACK(effect_browser_select),eb);

     w = document_list_new(doc);
     gtk_widget_set_hexpand(w,TRUE);
     gtk_box_pack_end(GTK_BOX(eb->mw_list_box),w,FALSE,TRUE,0);
     gtk_widget_show(w);
     eb->dl = DOCUMENT_LIST(w);
     w = gtk_label_new(_("Apply to: "));
     gtk_box_pack_end(GTK_BOX(eb->mw_list_box),w,FALSE,FALSE,0);
     gtk_widget_show(w);     

     if (effect == NULL) {
	  effect = inifile_get("lastEffect","Bvolume");
	  source_tag = effect[0];
	  effect++;
     }
     effect_browser_set_effect(eb,effect,source_tag);
     if (eb->current_dialog < 0) effect_browser_set_effect(eb,"volume",'B');
     g_assert(eb->current_dialog >= 0);
     gtk_toggle_button_set_active(eb->close_after,close_after);
     return GTK_WIDGET(eb);
}

void effect_browser_set_effect(EffectBrowser *eb, gchar *effect, 
			       gchar source_tag)
{
     struct effect *e;
     GList *l;
     gpointer p;
     int i;
     
     for (l=effect_list->list; l!=NULL; l=l->next) {
	  e = (struct effect *)l->data;
	  if (e->source_tag == source_tag && !strcmp(e->name, effect)) {
	       /* Find the list item which points to this effect */
	       for (i=0; (p=text_list_get_data(eb->list_widget,i)) != NULL; i++)
		    if (p == e) {
			 text_list_set_selection(eb->list_widget,i);
			 return;
		    }
	       /* Effect exists but not in list, shouldn't happen */
	       g_assert_not_reached();
	  }	  
     }
     /* Effect doesn't exist - do nothing */
}

void effect_browser_shutdown(void)
{     
     if (inifile_get_gboolean("useGeometry",FALSE))
	  geometry_stack_save_to_inifile("effectGeometry",geometry_stack);  
}

