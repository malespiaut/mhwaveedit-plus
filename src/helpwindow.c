/*
 * Copyright (C) 2002 2003 2004 2005 2006 2008 2010 2012, Magnus Hjorth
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
#include "helpwindow.h"
#include "help.h"
#include "main.h"
#include "sound.h"
#include "um.h"
#include "util.h"
#include "gettext.h"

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

typedef struct {
     AdwWindow parent;
     AdwNavigationSplitView *split_view;
     AdwNavigationPage *page;
     AdwSidebar *list;
     AdwSidebarSection *section;
     GtkWidget *search,*scrolled;
     GtkLabel *text;
} HelpWindow;

typedef AdwWindowClass HelpWindowClass;

G_DEFINE_TYPE(HelpWindow,help_window,ADW_TYPE_WINDOW)

/* Changes the parts of the text that match. In to, \\1 is a part of the match. */
static void replace(gchar **text, const gchar *from, const gchar *to)
{
     GRegex *r = g_regex_new(from,G_REGEX_MULTILINE|G_REGEX_OPTIMIZE,0,NULL);
     gchar *c = g_regex_replace(r,*text,-1,0,to,0,NULL);
     g_regex_unref(r);
     g_free(*text);
     *text = c;
}

static gchar *get_page_text(int page)
{
     GString *s = g_string_new(NULL);
     const char **c;
     for (c=help_page_contents[page]; *c!=NULL; c++)
	  g_string_append(s,_(*c));
     return g_strchomp(g_string_free(s,FALSE));
}

/* Returns the text of a page with headings and links */
static gchar *get_page_markup(int page)
{
     g_autofree gchar *text = get_page_text(page);
     gchar *c = g_markup_escape_text(g_strchug(text),-1);
     if (page == HELP_PAGE_SHORTCUTS)
	  replace(&c,"^(\\S+(?: \\S+)* {2,}|\\S+\\) )","<tt>\\1</tt>");
     /* The effects are a list with headings */
     replace(&c,"\\n+ \\* (.+)\\n+","\n\n<b>\\1</b>\n");
     replace(&c,"^ +","");
     /* GTK 4.24 gives a link no name for screen readers, only this description */
     replace(&c,"\\bhttps?://[^\\s<>()]*[^\\s<>().,]",
	     "<a href=\"\\0\" title=\"\\0\">\\0</a>");
     replace(&c,"[\\w.+-]+@[\\w-]+(?:\\.[\\w-]+)+",
	     "<a href=\"mailto:\\0\" title=\"\\0\">\\0</a>");
     return c;
}

/* For all labels in w that have links. Without this, GTK 4.24.2 registers such a 
 * label twice when a screen reader finds it, because it creates the links in the 
 * middle of that. One of the two stays after the label is gone, and the program ends
 * when the next screen reader asks for all objects (issue #267). GTK commit 5c7a8705
 * removes the dead ones, so this can go when we need a version that has it. */
static void create_links(GtkWidget *w)
{
     GtkAccessible *link = NULL;
     if (GTK_IS_LABEL(w))
	  link = gtk_accessible_get_first_accessible_child(GTK_ACCESSIBLE(w));
     g_clear_object(&link);
     for (w=gtk_widget_get_first_child(w); w!=NULL;
	  w=gtk_widget_get_next_sibling(w))
	  create_links(w);
}

static void page_selected(HelpWindow *hw)
{
     AdwSidebarItem *item = adw_sidebar_get_selected_item(hw->list);
     gchar *c;
     if (item == NULL) return;
     c = get_page_markup(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item),
							   "page")));
     gtk_label_set_markup(hw->text,c);
     create_links(GTK_WIDGET(hw->text));
     g_free(c);
     adw_navigation_page_set_title(hw->page,adw_sidebar_item_get_title(item));
     gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment
			      (GTK_SCROLLED_WINDOW(hw->scrolled)),0.0);
}

static void page_activated(HelpWindow *hw)
{
     adw_navigation_split_view_set_show_content(hw->split_view,TRUE);
}

/* The text gets the keyboard focus, and then GTK selects all of it */
static void page_shown(HelpWindow *hw)
{
     gtk_label_select_region(hw->text,0,0);
}

/* Is the searched text in the title or the text of the page? */
static gboolean page_matches(gpointer item, gpointer user_data)
{
     HelpWindow *hw = user_data;
     g_autofree gchar *text = get_page_text
	  (GPOINTER_TO_INT(g_object_get_data(item,"page")));
     g_autofree gchar *all = g_strconcat(adw_sidebar_item_get_title(item),"\n",
					 text,NULL);
     g_autofree gchar *a = g_utf8_casefold(all,-1);
     g_autofree gchar *b = g_utf8_casefold
	  (gtk_editable_get_text(GTK_EDITABLE(hw->search)),-1);
     return strstr(a,b) != NULL;
}

static void search_changed(HelpWindow *hw)
{
     gtk_filter_changed(adw_sidebar_get_filter(hw->list),
			GTK_FILTER_CHANGE_DIFFERENT);
}

static void stop_search(HelpWindow *hw)
{
     GtkEditable *e = GTK_EDITABLE(hw->search);
     if (gtk_editable_get_text(e)[0] != 0) gtk_editable_set_text(e,"");
     else gtk_window_close(GTK_WINDOW(hw));
}

static gboolean start_search(GtkWidget *widget, GVariant *args,
			     gpointer user_data)
{
     HelpWindow *hw = (HelpWindow *)widget;
     adw_navigation_split_view_set_show_content(hw->split_view,FALSE);
     return gtk_widget_grab_focus(hw->search);
}

static void help_window_dispose(GObject *object)
{
     gtk_widget_dispose_template(GTK_WIDGET(object),help_window_get_type());
     G_OBJECT_CLASS(help_window_parent_class)->dispose(object);
}

static void help_window_class_init(HelpWindowClass *klass)
{
     GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
     G_OBJECT_CLASS(klass)->dispose = help_window_dispose;
     gtk_widget_class_set_template_from_resource
	  (wc,"/io/github/malespiaut/mhwaveedit/helpwindow.ui");
     gtk_widget_class_bind_template_child(wc,HelpWindow,split_view);
     gtk_widget_class_bind_template_child(wc,HelpWindow,page);
     gtk_widget_class_bind_template_child(wc,HelpWindow,list);
     gtk_widget_class_bind_template_child(wc,HelpWindow,section);
     gtk_widget_class_bind_template_child(wc,HelpWindow,search);
     gtk_widget_class_bind_template_child(wc,HelpWindow,scrolled);
     gtk_widget_class_bind_template_child(wc,HelpWindow,text);
     gtk_widget_class_bind_template_callback(wc,page_selected);
     gtk_widget_class_bind_template_callback(wc,page_activated);
     gtk_widget_class_bind_template_callback(wc,page_shown);
     gtk_widget_class_bind_template_callback(wc,search_changed);
     gtk_widget_class_bind_template_callback(wc,stop_search);
     gtk_widget_class_add_binding(wc,GDK_KEY_f,GDK_CONTROL_MASK,start_search,
				  NULL);
     gtk_widget_class_add_binding_action(wc,GDK_KEY_Escape,0,"window.close",
					 NULL);
}

static void help_window_init(HelpWindow *hw)
{
     AdwSidebarItem *item;
     GtkFilter *filter;
     int i;
     gtk_widget_init_template(GTK_WIDGET(hw));
     for (i=0; i<help_page_count; i++) {
	  item = adw_sidebar_item_new(_(help_page_titles[i]));
	  g_object_set_data(G_OBJECT(item),"page",GINT_TO_POINTER(i));
	  adw_sidebar_section_append(hw->section,item);
     }
     filter = GTK_FILTER(gtk_custom_filter_new(page_matches,hw,NULL));
     adw_sidebar_set_filter(hw->list,filter);
     g_object_unref(filter);
     gtk_search_entry_set_key_capture_widget(GTK_SEARCH_ENTRY(hw->search),
					     GTK_WIDGET(hw->list));
     page_selected(hw);
}

void help_window_show(void)
{
     static GtkWindow *window = NULL;
     if (window == NULL)
	  g_set_weak_pointer(&window,
			     g_object_new(help_window_get_type(),NULL));
     gtk_window_present(window);
}

/* Returns the people in one section of the AUTHORS file. The contribution of each 
 * comes before the address, because AdwAboutDialog drops the text after it. */
static gchar **get_authors(const gchar *section)
{
     GBytes *b = g_resources_lookup_data
	  ("/io/github/malespiaut/mhwaveedit/AUTHORS",0,NULL);
     g_auto(GStrv) lines = g_strsplit(g_bytes_get_data(b,NULL),"\n",-1);
     GStrvBuilder *people = g_strv_builder_new();
     gboolean found = FALSE;
     guint i;
     gchar *c;
     g_bytes_unref(b);
     for (i=0; lines[i]!=NULL; i++) {
	  if (lines[i][0] != ' ') {
	       if (lines[i][0] != 0) 
		    found = g_str_has_prefix(lines[i],section);
	       continue;
	  }
	  if (!found) continue;
	  c = g_strdup(g_strstrip(lines[i]));
	  replace(&c," +"," ");
	  replace(&c,"^(.*) (<.*>) (.*)$","\\1 \\3 \\2");
	  g_strv_builder_take(people,c);
     }
     return g_strv_builder_unref_to_strv(people);
}

void about_dialog_show(GtkWidget *parent)
{
     AdwDialog *d = adw_about_dialog_new();
     AdwAboutDialog *ad = ADW_ABOUT_DIALOG(d);
     g_auto(GStrv) authors = get_authors("Main author");
     g_auto(GStrv) contributors = get_authors("Contributors");
     g_auto(GStrv) translators = get_authors("Translators");
     g_auto(GStrv) donors = get_authors("Donors");
     g_autofree gchar *t = g_strjoinv("\n",translators);
     g_autofree gchar *driver = g_strdup_printf(_("Current sound driver: %s"),
						sound_driver_name());
     g_autofree gchar *compiled = g_strdup_printf(_("Compiled %s %s"),BUILD_DATE,
						  BUILD_TIME);
     g_autofree gchar *info = g_strdup_printf
	  ("%s\n%s\n%s\n%sGTK %u.%u.%u\nlibadwaita %u.%u.%u\n",
	   PROGRAM_VERSION_STRING,compiled,driver,
#ifdef USE_DOUBLE_SAMPLES
	   _("Uses double-precision math\n"),
#else
	   "",
#endif
	   gtk_get_major_version(),gtk_get_minor_version(),
	   gtk_get_micro_version(),adw_get_major_version(),
	   adw_get_minor_version(),adw_get_micro_version());

     adw_about_dialog_set_application_name(ad,PACKAGE);
     adw_about_dialog_set_application_icon(ad,APP_ID);
     adw_about_dialog_set_version(ad,VERSION);
     adw_about_dialog_set_developer_name(ad,"Magnus Hjorth");
     adw_about_dialog_set_comments(ad,_("Record, play, edit and convert sound "
					"files"));
     adw_about_dialog_set_website
	  (ad,"https://github.com/malespiaut/mhwaveedit-plus");
     adw_about_dialog_add_link(ad,_("Original Project"),
			       "https://github.com/magnush/mhwaveedit");
     adw_about_dialog_set_issue_url
	  (ad,"https://github.com/malespiaut/mhwaveedit-plus/issues");
     adw_about_dialog_set_debug_info(ad,info);
     adw_about_dialog_add_credit_section(ad,_("Created by"),
					 (const char **)authors);
     adw_about_dialog_add_credit_section(ad,_("Contributors"),
					 (const char **)contributors);
     adw_about_dialog_set_translator_credits(ad,t);
     adw_about_dialog_add_acknowledgement_section(ad,_("Donors"),
						  (const char **)donors);
     adw_about_dialog_set_copyright(ad,"© 2002–2018 Magnus Hjorth");
     adw_about_dialog_set_license_type(ad,GTK_LICENSE_GPL_2_0);
     adw_dialog_present(d,parent);
     create_links(GTK_WIDGET(d)); /* The license has one */
}
