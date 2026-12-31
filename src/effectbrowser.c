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
#include "worker.h"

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

G_DEFINE_TYPE(EffectBrowser,effect_browser,ADW_TYPE_WINDOW)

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
	  adw_bin_set_child(eb->panel,NULL);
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
     gtk_widget_dispose_template(GTK_WIDGET(obj),effect_browser_get_type());
     G_OBJECT_CLASS(effect_browser_parent_class)->dispose(obj);
}

static gboolean effect_browser_close_request(GtkWindow *window)
{
     geometry_stack_push(window,NULL,&geometry_stack);
     return GTK_WINDOW_CLASS(effect_browser_parent_class)->
	  close_request(window);
}

static void apply_main(EffectBrowser *eb, gboolean close_after)
{
     gboolean b;
     if (worker_busy()) return;
     if (eb->dl->selected == NULL) {
	  tell_user(eb,_("You have no open file to apply the effect to!"));
	  return;
     }

     eb->close_after = close_after;
     if (close_after) gtk_widget_set_visible(GTK_WIDGET(eb),FALSE);
     
     b = effect_dialog_apply(eb->dialogs[eb->current_dialog]);
     
     /* If an operation is running now, the effect calls it at the end */
     if (!worker_busy()) effect_browser_applied(b,g_object_ref(eb));
}

static void apply_click(EffectBrowser *eb)
{
     apply_main(eb,FALSE);
}

static void apply_close_click(EffectBrowser *eb)
{
     apply_main(eb,TRUE);
}

void effect_browser_applied(gboolean failed, gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     if (eb->close_after) {
	  if (failed) 
	       gtk_widget_set_visible(GTK_WIDGET(eb),TRUE);
	  else
	       gtk_window_close(GTK_WINDOW(eb));
     } else if (!inifile_get_gboolean("mainwinFront",TRUE) &&
		/* Not if the user has closed the window */
		gtk_widget_get_visible(GTK_WIDGET(eb)))
	  gtk_window_present(GTK_WINDOW(eb));
     g_object_unref(eb);
}

static EffectDialog *get_effect_missing_dialog(gchar *name, gchar source_tag)
{
     EffectDialog *ed;
     ed = g_object_new(effect_dialog_get_type(),NULL);
     gtk_box_append(ed->input_area,
		    gtk_label_new(_("This effect could not be loaded.")));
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
		    if (ed != NULL) effect_dialog_setup(ed, e->name, eb);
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

     adw_bin_set_child(eb->panel,GTK_WIDGET(eb->dialogs[i]));
     adw_navigation_page_set_title(eb->panel_page,e->title);
     gtk_adjustment_set_value
	  (gtk_scrolled_window_get_vadjustment(eb->scrolled),0.0);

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

static struct effect *item_effect(AdwSidebarItem *item)
{
     return g_object_get_data(G_OBJECT(item),"effect");
}

/* Returns NULL after the last effect in the list */
static struct effect *get_effect(EffectBrowser *eb, int i)
{
     AdwSidebarItem *item = adw_sidebar_get_item(eb->list,i);
     return item != NULL ? item_effect(item) : NULL;
}

static void effect_browser_select(EffectBrowser *eb)
{
     AdwSidebarItem *item = adw_sidebar_get_selected_item(eb->list);
     if (item != NULL) effect_browser_set_effect_main(eb,item_effect(item));
}

/* In a narrow window, only the list or the panel is visible */
static void effect_browser_show_panel(EffectBrowser *eb)
{
     adw_navigation_split_view_set_show_content(eb->split_view,TRUE);
}

/* The list selects its first item by itself */
static void block_select(EffectBrowser *eb)
{
     g_signal_handlers_block_by_func(eb->list,effect_browser_select,eb);
}

static void unblock_select(EffectBrowser *eb)
{
     g_signal_handlers_unblock_by_func(eb->list,effect_browser_select,eb);
}

static void save_effect_order(EffectBrowser *eb)
{
     gint i;
     gchar *c,*d;
     struct effect *effect;
     for (i=0; (effect=get_effect(eb,i)) != NULL; i++) {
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

/* The list has no function that scrolls to an item, but it does so when the item 
 * gets the focus. The new row must have its place first. */
static gboolean scroll_idle(gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     GtkWidget *f = gtk_window_get_focus(GTK_WINDOW(eb));
     if (eb->list != NULL) {
	  /* The focus may be in a menu that goes away with this */
	  if (f != NULL && !gtk_widget_is_ancestor(f,eb->move_buttons)) f = NULL;
	  gtk_widget_grab_focus(GTK_WIDGET(eb->list));
	  if (f != NULL) gtk_widget_grab_focus(f);
     }
     g_object_unref(eb);
     return FALSE;
}

/* Back from the panel in a narrow window */
static void list_shown(EffectBrowser *eb)
{
     if (adw_navigation_split_view_get_collapsed(eb->split_view))
	  gtk_widget_grab_focus(GTK_WIDGET(eb->list));
}

static void move_main(EffectBrowser *eb, int from, int to)
{
     AdwSidebarItem *item,*selected;
     if (from < 0 || to < 0 || from == to || get_effect(eb,from) == NULL ||
	 get_effect(eb,to) == NULL)
	  return;
     item = g_object_ref(adw_sidebar_get_item(eb->list,from));
     selected = adw_sidebar_get_selected_item(eb->list);
     block_select(eb);
     adw_sidebar_section_remove(eb->section,item);
     adw_sidebar_section_insert(eb->section,item,to);
     if (selected != NULL)
	  adw_sidebar_set_selected(eb->list,
				   adw_sidebar_item_get_index(selected));
     unblock_select(eb);
     save_effect_order(eb);
     if (item == selected) g_idle_add(scroll_idle,g_object_ref(eb));
}

static int last_index(EffectBrowser *eb)
{
     g_autoptr(GtkSelectionModel) items = adw_sidebar_get_items(eb->list);
     return g_list_model_get_n_items(G_LIST_MODEL(items))-1;
}

/* The item whose menu is open, or the selected one */
static int clicked_index(EffectBrowser *eb)
{
     return eb->clicked != NULL ? (int)adw_sidebar_item_get_index(eb->clicked) :
	  (int)adw_sidebar_get_selected(eb->list);
}

static void list_item_moveup(GSimpleAction *action, GVariant *parameter,
			     gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     move_main(eb,clicked_index(eb),clicked_index(eb)-1);
}

static void list_item_movedown(GSimpleAction *action, GVariant *parameter,
			       gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     move_main(eb,clicked_index(eb),clicked_index(eb)+1);
}

static void list_item_movetotop(GSimpleAction *action, GVariant *parameter,
				gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     move_main(eb,clicked_index(eb),0);
}

static void list_item_movetobottom(GSimpleAction *action, GVariant *parameter,
				   gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(user_data);
     move_main(eb,clicked_index(eb),last_index(eb));
}

static void list_item_sort_main(EffectBrowser *eb, GCompareFunc compfunc)
{
     /* Not the quickest way, but preserves original order if compfunc 
	returns >0 when objects are equal */
     GList *l,*m=NULL;
     gint i;
     struct effect *e;
     gchar *c,*d;
     for (i=0; (e=get_effect(eb,i)) != NULL; i++)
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

/* The part of the menu that is about the whole list */
#define LIST_COMMANDS 5

static void create_menus(EffectBrowser *eb)
{
     GSimpleActionGroup *actions = g_simple_action_group_new();
     GMenu *menu;
     commands_add_actions(G_ACTION_MAP(actions),popup_commands,
			  ARRAY_LENGTH(popup_commands),eb);
     gtk_widget_insert_action_group(GTK_WIDGET(eb),"win",
				    G_ACTION_GROUP(actions));
     eb->actions = actions;
     g_object_unref(actions);
     menu = commands_menu_new(popup_commands,ARRAY_LENGTH(popup_commands));
     adw_sidebar_set_menu_model(eb->list,G_MENU_MODEL(menu));
     g_object_unref(menu);
     menu = commands_menu_new(popup_commands+LIST_COMMANDS,
			      ARRAY_LENGTH(popup_commands)-LIST_COMMANDS);
     gtk_menu_button_set_menu_model(eb->menu_button,G_MENU_MODEL(menu));
     g_object_unref(menu);
}

static void setup_menu(AdwSidebar *list, AdwSidebarItem *item, 
		       EffectBrowser *eb)
{
     eb->clicked = item;
}

/* The places in a filtered list say nothing about the whole list */
static void search_changed(EffectBrowser *eb)
{
     guint i;
     gboolean all = 
	  gtk_editable_get_text(GTK_EDITABLE(eb->search))[0] == 0;
     gtk_widget_set_sensitive(eb->move_buttons,all);
     for (i=0; i<LIST_COMMANDS-1; i++)
	  g_simple_action_set_enabled
	       (G_SIMPLE_ACTION(g_action_map_lookup_action
				(G_ACTION_MAP(eb->actions),
				 popup_commands[i].entry.name)),all);
}

static void stop_search(EffectBrowser *eb)
{
     GtkEditable *e = GTK_EDITABLE(eb->search);
     if (gtk_editable_get_text(e)[0] != 0) gtk_editable_set_text(e,"");
     else gtk_window_close(GTK_WINDOW(eb));
}

static gboolean start_search(GtkWidget *widget, GVariant *args,
			     gpointer user_data)
{
     EffectBrowser *eb = EFFECT_BROWSER(widget);
     adw_navigation_split_view_set_show_content(eb->split_view,FALSE);
     return gtk_widget_grab_focus(eb->search);
}

static void add_list_item_main(struct effect *e, EffectBrowser *eb)
{
     GSList *s;
     struct source *src;
     AdwSidebarItem *item = adw_sidebar_item_new(e->title);
     gchar *c = g_markup_escape_text(e->title,-1);
     adw_sidebar_item_set_tooltip(item,c); /* Long names are cut off */
     g_free(c);
     for (s=sources; s!=NULL; s=s->next) {
	  src = (struct source *)s->data;
	  if (src->tag == e->source_tag) {
	       adw_sidebar_item_set_subtitle(item,_(src->name));
	       break;
	  }
     }
     g_object_set_data(G_OBJECT(item),"effect",e);
     adw_sidebar_section_append(eb->section,item);
}

static void add_list_item(gpointer item, gpointer user_data)
{
     add_list_item_main((struct effect *)item,EFFECT_BROWSER(user_data));
}

static void top_click(EffectBrowser *eb)
{     
     move_main(eb,adw_sidebar_get_selected(eb->list),0);
}

static void bottom_click(EffectBrowser *eb)
{
     move_main(eb,adw_sidebar_get_selected(eb->list),last_index(eb));
}

static void up_click(EffectBrowser *eb)
{
     move_main(eb,adw_sidebar_get_selected(eb->list),
	       (int)adw_sidebar_get_selected(eb->list)-1);
}

static void down_click(EffectBrowser *eb)
{
     move_main(eb,adw_sidebar_get_selected(eb->list),
	       (int)adw_sidebar_get_selected(eb->list)+1);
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
     int i;
     struct effect *e = NULL;
     if (eb->current_dialog >= 0) e = eb->dialog_effects[eb->current_dialog];
     block_select(eb);
     adw_sidebar_section_remove_all(eb->section);
     add_list_widget_items(eb);
     for (i=last_index(eb); i>=0; i--)
	  if (get_effect(eb,i) == e) break;
     /* -1 is GTK_INVALID_LIST_POSITION */
     adw_sidebar_set_selected(eb->list,i);
     unblock_select(eb);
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
     gchar *c = NULL;

     memset(eb->dialogs,0,sizeof(eb->dialogs));
     memset(eb->dialog_effects,0,sizeof(eb->dialog_effects));
     eb->current_dialog = -1;

     gtk_widget_init_template(GTK_WIDGET(eb));
     create_menus(eb);
     gtk_search_entry_set_key_capture_widget(GTK_SEARCH_ENTRY(eb->search),
					     GTK_WIDGET(eb->list));

     effect_register_update_list();
     list_widget_rebuild(eb);

     g_signal_connect_object(effect_list,"item-notify",
			     G_CALLBACK(effect_list_rebuilt),eb,0);

     if (!geometry_stack_inited) {
	  if (inifile_get_gboolean("useGeometry",FALSE))
	       geometry_stack = geometry_stack_from_inifile("effectGeometry");
	  geometry_stack_inited = TRUE;
     }
     /* Older versions also saved the width of the list */
     if (geometry_stack_pop(&geometry_stack,&c,GTK_WINDOW(eb))) g_free(c);
}

static void effect_browser_map(GtkWidget *widget)
{
     GTK_WIDGET_CLASS(effect_browser_parent_class)->map(widget);
     /* Start in the panel, unless the user has to choose an effect. This only works
      * for visible widgets. */
     if (gtk_window_get_focus(GTK_WINDOW(widget)) == NULL)
	  gtk_widget_child_focus(GTK_WIDGET(EFFECT_BROWSER(widget)->panel),
				 GTK_DIR_TAB_FORWARD);
}

static void effect_browser_class_init(EffectBrowserClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = effect_browser_dispose;
     GTK_WINDOW_CLASS(klass)->close_request = effect_browser_close_request;
     wc->map = effect_browser_map;

     g_type_ensure(document_list_get_type());
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/effectbrowser.ui");
     gtk_widget_class_bind_template_child(wc,EffectBrowser,dl);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,target_label);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,split_view);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,list);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,section);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,search);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,menu_button);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,move_buttons);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,panel_page);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,scrolled);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,panel);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,apply_button);
     gtk_widget_class_bind_template_child(wc,EffectBrowser,apply_close_button);
     gtk_widget_class_bind_template_callback(wc,effect_browser_select);
     gtk_widget_class_bind_template_callback(wc,effect_browser_show_panel);
     gtk_widget_class_bind_template_callback(wc,setup_menu);
     gtk_widget_class_bind_template_callback(wc,search_changed);
     gtk_widget_class_bind_template_callback(wc,list_shown);
     gtk_widget_class_bind_template_callback(wc,stop_search);
     gtk_widget_class_bind_template_callback(wc,top_click);
     gtk_widget_class_bind_template_callback(wc,up_click);
     gtk_widget_class_bind_template_callback(wc,down_click);
     gtk_widget_class_bind_template_callback(wc,bottom_click);
     gtk_widget_class_bind_template_callback(wc,apply_click);
     gtk_widget_class_bind_template_callback(wc,apply_close_click);

     gtk_widget_class_add_binding(wc,GDK_KEY_f,GDK_CONTROL_MASK,start_search,
				  NULL);
     gtk_widget_class_add_binding_action(wc,GDK_KEY_Escape,0,"window.close",
					 NULL);
}

GtkWidget *effect_browser_new(Document *doc)
{
     return effect_browser_new_with_effect(doc,"volume",'B',FALSE);
}

GtkWidget *effect_browser_new_with_effect(Document *doc, gchar *effect, 
					  gchar source_tag, 
					  gboolean close_after)
{
     EffectBrowser *eb = 
	  EFFECT_BROWSER(g_object_new(effect_browser_get_type(),NULL));
     GtkWidget *button;
     gboolean choose = (effect == NULL);

     document_list_setup(eb->dl,doc);
     gtk_accessible_update_relation
	  (GTK_ACCESSIBLE(COMBO(eb->dl)->dropdown),
	   GTK_ACCESSIBLE_RELATION_LABELLED_BY,eb->target_label,NULL,-1);

     if (choose) {
	  effect = inifile_get("lastEffect","Bvolume");
	  source_tag = effect[0];
	  effect++;
     }
     effect_browser_set_effect(eb,effect,source_tag);
     if (eb->current_dialog < 0) effect_browser_set_effect(eb,"volume",'B');
     g_assert(eb->current_dialog >= 0);
     button = close_after ? eb->apply_close_button : eb->apply_button;
     gtk_widget_add_css_class(button,"suggested-action");
     gtk_window_set_default_widget(GTK_WINDOW(eb),button);
     if (choose)
	  gtk_widget_grab_focus(GTK_WIDGET(eb->list));
     else
	  effect_browser_show_panel(eb);
     return GTK_WIDGET(eb);
}

void effect_browser_set_effect(EffectBrowser *eb, gchar *effect, 
			       gchar source_tag)
{
     struct effect *e;
     int i;
     for (i=0; (e=get_effect(eb,i)) != NULL; i++)
	  if (e->source_tag == source_tag && !strcmp(e->name, effect)) {
	       adw_sidebar_set_selected(eb->list,i);
	       return;
	  }
     /* Effect doesn't exist - do nothing */
}

void effect_browser_shutdown(void)
{     
     if (inifile_get_gboolean("useGeometry",FALSE))
	  geometry_stack_save_to_inifile("effectGeometry",geometry_stack);  
}

