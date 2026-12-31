/*
 * Copyright (C) 2002 2003 2004 2005 2008, Magnus Hjorth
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

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "util.h"
#include "coreui.h"
#include "efile.h"
#include "inifile.h"
#include "gettext.h"

/* Protects settings and settings_changed. Taken after the lock in tempfile.c. */
G_LOCK_DEFINE_STATIC(settings);
/* The values are interned, so that they stay valid when another thread changes
 * the setting */
static GHashTable *settings;
static gchar *ininame;
static gboolean settings_changed = FALSE;
/* Some settings in the file are not in the hash table */
static gboolean read_failed;

struct inifile_setting {
     gchar *name;
     gchar *value;
};

/* A value that can't be written as it is gets written as \"value", with some
 * characters as octal escapes. The backslash is there because older versions
 * wrote values such as "/opt/my mixer" with their quotes and no escaping. */
#define ESCAPED_PREFIX "\\\""

static gboolean xisspace(gchar c)
{
     return (c==' ' || c=='\t');
}

static gchar *skipspace(gchar *c)
{
     while (xisspace(*c)) c++;
     return c;
}

void inifile_init(void)
{
     EFILE *f;
     gchar *c,*d,*namestart,*nameend,*valuestart;
     size_t s = 0;
     int x;
     settings = g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
     c = g_strjoin(NULL,get_home_directory(),"/.mhwaveedit",NULL);
     mkdir(c,CONFDIR_PERMISSION);
     g_free(c);
     ininame = g_strjoin(NULL,get_home_directory(),"/.mhwaveedit/config",NULL);
     read_failed = FALSE;
     if (!file_exists(ininame)) return;
     f = e_fopen(ininame,EFILE_READ);
     if (!f) {
	  read_failed = TRUE;
	  return;
     }
     c = NULL;
     while (1) {
	  x = e_readline(&c,&s,f);
	  if (x <= 0) break;

	  /* Ta bort kommentar och avslutande space*/
	  d = strchr(c,'#');
	  if (!d) d=strchr(c,0);
	  while (d>c && xisspace(*(d-1))) d--;
	  *d = 0;

	  /* Skippa inledande space */
	  d = skipspace(c);

	  if (*d == 0) continue;

	  namestart = d;
	  while (*d!=0 && *d!=' ' && *d!='\t' && *d!='=') d++;
	  nameend = d;
	  d = skipspace(d);
	  if (nameend == namestart || *d != '=') {
	       g_autofree gchar *name = display_filename(ininame);
	       g_printerr(_("%s: Expected '=': %s\n"),name,c);
	       continue;
	  }
	  *nameend = 0;
	  d++;
	  valuestart = skipspace(d);
	  if (g_str_has_prefix(valuestart,ESCAPED_PREFIX) &&
	      g_str_has_suffix(valuestart+strlen(ESCAPED_PREFIX),"\"")) {
	       valuestart += strlen(ESCAPED_PREFIX);
	       valuestart[strlen(valuestart)-1] = 0;
	       d = g_strcompress(valuestart);
	  } else
	       d = g_strdup(valuestart);
	  g_hash_table_insert(settings,g_strdup(namestart),
			      (gchar *)g_intern_string(d));
	  g_free(d);
     }
     read_failed = (x < 0);
     e_fclose(f);
     g_free(c);
}

gchar *inifile_get(gchar *setting, gchar *defaultValue)
{
     gchar *c;
     G_LOCK(settings);
     c = g_hash_table_lookup(settings, setting);
     G_UNLOCK(settings);
     if (c == NULL) return defaultValue;
     return c;
}

guint32 inifile_get_guint32(gchar *setting, guint32 defaultValue)
{
     gchar *c,*d;
     guint32 ui;
     c = inifile_get(setting, NULL);
     if (c) {
	  ui = strtoul(c,&d,10);
	  if (d!=c && *d==0) return ui;
	  inifile_set_guint32(setting,defaultValue);
     }
     return defaultValue;
}

gint32 inifile_get_gint32(gchar *setting, gint32 defaultValue)
{
     gchar *c,*d;
     gint32 ui;
     c = inifile_get(setting, NULL);
     if (c) {
	  ui = strtol(c,&d,10);
	  if (d!=c && *d==0) return ui;
	  inifile_set_gint32(setting,defaultValue);
     }
     return defaultValue;
}

gdouble inifile_get_gfloat(gchar *setting, gdouble defaultValue)
{
     gchar *c,*d;
     double x;
     c = inifile_get(setting,NULL);
     if (c) {
	  x = strtod(c,&d);
	  if (d!=c && *d==0) return x;
	  inifile_set_gfloat(setting,defaultValue);
     }
     return defaultValue;
}

gboolean inifile_get_gboolean(gchar *setting, gboolean defaultValue)
{
     gchar *c;
     c = inifile_get(setting, NULL);
     // printf("inifile_get_gboolean: c == %s\n",c);
     if (c) {
	  if ( !g_ascii_strcasecmp(c,"y") || !strcmp(c,"1") ||
	       !g_ascii_strcasecmp(c,"yes") || !g_ascii_strcasecmp(c,"on") || 
	       !g_ascii_strcasecmp(c,"true") || !g_ascii_strcasecmp(c,"enabled")) 
	       return TRUE;
	  if (!g_ascii_strcasecmp(c,"n") || !strcmp(c,"0") ||
	      !g_ascii_strcasecmp(c,"no") || !g_ascii_strcasecmp(c,"off") ||
	      !g_ascii_strcasecmp(c,"false") || !g_ascii_strcasecmp(c,"disabled"))
	       return FALSE;
	  inifile_set_gboolean(setting,defaultValue);
     }
     return defaultValue;
}

gboolean inifile_set(gchar *setting, gchar *value)
{
     gboolean b;

     G_LOCK(settings);
     b = (g_strcmp0(g_hash_table_lookup(settings,setting),value) != 0);
     if (b) {
	  if (value != NULL)
	       g_hash_table_replace(settings,g_strdup(setting),
				    (gchar *)g_intern_string(value));
	  else
	       g_hash_table_remove(settings,setting);
	  settings_changed = TRUE;
     }
     G_UNLOCK(settings);
     return b;
}

gboolean inifile_set_guint32(gchar *setting, guint32 value)
{
     gchar c[32];
     g_snprintf(c,sizeof(c),"%lu",(unsigned long int)value);
     return inifile_set(setting,c);
}

gboolean inifile_set_gint32(gchar *setting, gint32 value)
{
     gchar c[32];
     g_snprintf(c,sizeof(c),"%ld",(signed long int)value);
     return inifile_set(setting,c);
}

gboolean inifile_set_gboolean(gchar *setting, gboolean value)
{
     return inifile_set(setting,value?"true":"false");
}

gboolean inifile_set_gfloat(gchar *setting, gdouble value)
{
     gchar c[128];
     g_snprintf(c,sizeof(c),"%f",value);
     return inifile_set(setting,c);
}

static gboolean needs_escape(gchar *value)
{
     return (*value == 0 || strpbrk(value,"#\n") != NULL ||
	     xisspace(*value) || xisspace(value[strlen(value)-1]) ||
	     g_str_has_prefix(value,ESCAPED_PREFIX));
}

static void do_save_setting(gchar *setting, gchar *value, GString *s)
{
     gchar *c;
     g_string_append_printf(s,"%s = ",setting);
     if (needs_escape(value)) {
	  g_string_append(s,ESCAPED_PREFIX);
	  for (c=value; *c!=0; c++) {
	       if (strchr("#\n\\",*c)) g_string_append_printf(s,"\\%03o",*c);
	       else g_string_append_c(s,*c);
	  }
	  g_string_append_c(s,'"');
     } else
	  g_string_append(s,value);
     g_string_append_c(s,'\n');
}

/* Follows symbolic links, also when the last one points to a missing file */
static gchar *follow_links(gchar *filename)
{
     gchar *c,*d,*link;
     int i;
     c = g_strdup(filename);
     /* The system gives up after 40 as well (path_resolution(7)) */
     for (i=0; i<40 && (link=g_file_read_link(c,NULL))!=NULL; i++) {
	  if (!g_path_is_absolute(link)) {
	       d = g_path_get_dirname(c);
	       g_free(c);
	       c = g_build_filename(d,link,NULL);
	       g_free(d);
	       g_free(link);
	  } else {
	       g_free(c);
	       c = link;
	  }
     }
     return c;
}

/* Returns TRUE on failure, and then the old contents are still there. */
static gboolean save_file(gchar *filename, GString *s)
{
     struct stat st;
     gboolean exists,as_owner,b;
     gid_t gid = getegid();
     GError *err = NULL;
     EFILE *f;
     gchar *c;
     g_autofree gchar *name = display_filename(filename);

     /* The file gets replaced, which would work for a read-only file too */
     if (access(filename,W_OK) != 0 && errno != ENOENT) {
	  c = g_strdup_printf(_("Could not open %s: %s"),name,
			      strerror(errno));
	  user_error(c);
	  g_free(c);
	  return TRUE;
     }

     exists = (stat(filename,&st) == 0);
     if (exists && !S_ISREG(st.st_mode)) {
	  /* Such as /dev/null, which must not be replaced */
	  f = e_fopen(filename,EFILE_WRITE);
	  if (f == NULL) return TRUE;
	  b = e_fwrite(s->str,s->len,f);
	  return e_fclose(f) || b;
     }

     /* When root saves the file of a user, the user must be able to read the new
      * file. It is saved as that user, who could otherwise swap in links while
      * root changes files in the user's folder. */
     as_owner = (exists && geteuid() == 0 && st.st_uid != 0);
     if (as_owner &&
	 (setegid(st.st_gid) != 0 || seteuid(st.st_uid) != 0)) {
	  user_perror(name);
	  if (setegid(gid) != 0) console_perror(name);
	  return TRUE;
     }

     /* The file has names of recent files, so only the user may read it. The
      * new file gets the mode of the old one. This may fail, since some file
      * systems don't have modes. */
     if (exists) chmod(filename,0600);
     b = !g_file_set_contents_full(filename,s->str,s->len,
				   G_FILE_SET_CONTENTS_CONSISTENT,0600,&err);
     if (as_owner && (seteuid(0) != 0 || setegid(gid) != 0))
	  console_perror(name);
     if (b) {
	  user_error(err->message);
	  g_error_free(err);
     }
     return b;
}

void inifile_save(void)
{
     gchar *filename,*c;
     GString *s;
     gboolean changed;

     if (read_failed) {
	  g_autofree gchar *name = display_filename(ininame);
	  c = g_strdup_printf(_("The settings were not saved, because "
				"%s could not be read when the program "
				"started."),name);
	  user_error(c);
	  g_free(c);
	  return;
     }

     s = g_string_new(
	  "# mhWaveEdit configuration file.\n"
	  "# Automatically generated by " PROGRAM_VERSION_STRING "\n"
	  "# May be hand edited but extra comments will be removed when the \n"
	  "# settings are saved.\n"
	  "# Remove this file to restore default settings.\n"
	  "\n");
     G_LOCK(settings);
     g_hash_table_foreach(settings,(GHFunc)do_save_setting,s);
     changed = settings_changed;
     settings_changed = FALSE;
     G_UNLOCK(settings);
     filename = follow_links(ininame);
     if (save_file(filename,s) && changed) {
	  G_LOCK(settings);
	  settings_changed = TRUE;
	  G_UNLOCK(settings);
     }
     g_free(filename);
     g_string_free(s,TRUE);
}

void inifile_save_changes(void)
{
     if (settings_changed) inifile_save();
}

void inifile_quit(void)
{
     inifile_save_changes();
     g_hash_table_destroy(settings);
     g_free(ininame);
}
