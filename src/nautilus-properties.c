/* fm-properties-window.c - window that lets user modify file properties
 *
 *  Copyright (C) 2000 Eazel, Inc.
 *
 *  The Gnome Library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public License as
 *  published by the Free Software Foundation; either version 2 of the
 *  License, or (at your option) any later version.
 *
 *  The Gnome Library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 *  You should have received a copy of the GNU Library General Public
 *  License along with the Gnome Library; see the file COPYING.LIB.  If not,
 *  see <http://www.gnu.org/licenses/>.
 *
 *  Authors: Darin Adler <darin@bentspoon.com>
 */

#include "nautilus-properties.h"

#include <adwaita.h>
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <glib/gi18n.h>
#include <gio/gunixmounts.h>
#include <nautilus-extension.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/xattr.h>
#include <fcntl.h>
#include <unistd.h>
#include <sqlite3.h>

#include "nautilus-application.h"
#include "nautilus-dbus-launcher.h"
#include "nautilus-enums.h"
#include "nautilus-error-reporting.h"
#include "nautilus-file-operations.h"
#include "nautilus-file-utilities.h"
#include "nautilus-global-preferences.h"
#include "nautilus-icon-info.h"
#include "nautilus-metadata.h"
#include "nautilus-mime-actions.h"
#include "nautilus-module.h"
#include "nautilus-properties-model.h"
#include "nautilus-properties-item.h"
#include "nautilus-folder-background.h"
#include "nautilus-scheme.h"
#include "nautilus-signaller.h"
#include "nautilus-tag-manager.h"
#include "nautilus-ui-utilities.h"

#define NAUTILUS_TYPE_PROPERTIES_WIDGET (nautilus_properties_widget_get_type ())
G_DECLARE_FINAL_TYPE (NautilusPropertiesWidget, nautilus_properties_widget,
                      NAUTILUS, PROPERTIES_WIDGET,
                      AdwBin)

typedef struct
{
    NautilusFile *file;
    char *owner;
    NautilusPropertiesWidget *widget;
    unsigned int timeout;
    gboolean cancelled;
} OwnerChange;

typedef struct
{
    NautilusFile *file;
    char *group;
    NautilusPropertiesWidget *widget;
    unsigned int timeout;
    gboolean cancelled;
} GroupChange;

struct _NautilusPropertiesWidget
{
    AdwBin parent_instance;

    GList *files;
    NautilusFileListHandle *handle;
    AdwDialog *dialog;
    gboolean presented;

    AdwToastOverlay *toast_overlay;
    AdwNavigationView *nav_view;

    /* Basic page */

    GtkStack *icon_stack;
    GtkWidget *icon_image;
    GtkWidget *icon_overlay;
    GtkWidget *select_icon_button;
    GtkWidget *reset_icon_button;
    char *custom_icon_for_undo;

    GtkWidget *star_button;
    GtkWidget *popout_button;

    GtkLabel *name_value_label;
    GtkWidget *type_value_label;
    GtkLabel *type_file_system_label;
    GtkWidget *size_value_label;
    GtkWidget *contents_box;
    GtkWidget *contents_value_label;
    GtkWidget *free_space_value_label;

    GtkWidget *disk_group;
    GtkWidget *volume_usage_row;
    GtkLevelBar *disk_space_level_bar;
    GtkWidget *disk_space_used_value;
    GtkWidget *disk_space_free_value;
    GtkWidget *disk_space_capacity_value;
    GtkWidget *open_in_disks_button_row;
    gchar *device_identifier;

    GtkWidget *locations_group;
    GtkWidget *link_target_row;
    GtkWidget *contents_spinner;
    guint update_directory_contents_timeout_id;
    guint update_files_timeout_id;
    GtkWidget *parent_folder_row;

    GtkWidget *trashed_group;
    GtkWidget *trashed_on_row;
    GtkWidget *original_folder_row;

    GtkWidget *times_group;
    GtkWidget *modified_row;
    GtkWidget *created_row;
    GtkWidget *accessed_row;

    GtkWidget *permissions_navigation_row;
    GtkWidget *permissions_value_label;

    /* Emblems page (Ammonite) */
    GtkWidget *emblems_navigation_row;
    GtkWidget *background_row;
    GtkWidget *emblems_value_label;
    AdwPreferencesGroup *emblems_group;
    GList *emblem_rows;
    gboolean updating_emblems;
    guint emblems_busy_timeout_id;

    /* ZFS dataset page (Ammonite) */
    GtkWidget *zfs_navigation_row;
    GtkWidget *zfs_dataset_row;
    GtkWidget *zfs_mountpoint_row;
    GtkWidget *zfs_scope_row;
    GtkWidget *zfs_compression_row;
    GtkWidget *zfs_compressratio_row;
    GtkWidget *zfs_recordsize_row;
    GtkWidget *zfs_atime_row;
    GtkWidget *zfs_dedup_row;
    GtkWidget *zfs_encryption_row;
    GtkWidget *zfs_snapdir_row;
    GtkWidget *zfs_used_row;
    GtkWidget *zfs_referenced_row;
    GtkWidget *zfs_available_row;
    GtkWidget *zfs_quota_row;
    GtkWidget *zfs_refquota_row;
    GCancellable *zfs_cancellable;
    GSubprocess *zfs_process;

    /* ZFS snapshots + instant dataset size (Ammonite) */
    AdwPreferencesGroup *zfs_snapshots_group;
    GCancellable *zfs_snap_cancellable;
    GSubprocess *zfs_snap_process;
    char *zfs_mount_path;
    char *zfs_item_path;
    GtkWidget *contents_count_button;
    gboolean zfs_defer_deep_count;
    char *zfs_size_text;
    /* Folder counts shown from user.ammonite.* xattrs: the ZFS dataset size
     * must not overwrite them. */
    gboolean contents_from_metadata;

    /* ammonite-shell-nanny: cached stats, volume annotations, snapshot versions (Ammonite) */
    GtkWidget *nanny_stats_row;
    AdwPreferencesGroup *nanny_stats_group;
    GtkWidget *annotations_row;
    AdwPreferencesGroup *annotation_group;
    GtkTextView *annotation_note_view;
    GtkWidget *annotation_tags_row;
    GtkWidget *annotation_save_row;
    GtkWidget *versions_row;
    AdwPreferencesGroup *versions_group;
    GCancellable *versions_cancellable;
    char *meta_mount_root;
    char *meta_relpath;
    char *meta_item_path;

    GtkWidget *extension_models_group;
    GtkWidget *extension_models_list_box;

    /* Permissions page */

    GtkWidget *permissions_stack;

    GtkWidget *unknown_permissions_page;

    AdwBanner *owner_permission_banner;

    AdwComboRow *owner_row;
    AdwComboRow *owner_access_row;
    AdwComboRow *owner_folder_access_row;
    AdwComboRow *owner_file_access_row;

    AdwComboRow *group_row;
    AdwComboRow *group_access_row;
    AdwComboRow *group_folder_access_row;
    AdwComboRow *group_file_access_row;

    AdwComboRow *others_access_row;
    AdwComboRow *others_folder_access_row;
    AdwComboRow *others_file_access_row;

    AdwSwitchRow *execution_row;

    GtkWidget *security_context_group;
    GtkWidget *security_context_row;

    GtkWidget *change_permissions_enclosed_files_group;

    GroupChange *group_change;
    OwnerChange *owner_change;

    AdwDialog *permissions_dialog;
    GList *permission_rows;
    GList *change_permission_combo_rows;
    GHashTable *initial_permissions;
    gboolean has_recursive_apply;

    /* Extensions */
    GtkListBox *extension_list_box;

    GList *value_labels;
    GList *value_rows;

    char *mime_type;

    gboolean deep_count_finished;
    GList *deep_count_files;
    guint deep_count_spinner_timeout_id;

    guint long_operation_underway;

    GList *changed_files;
    GListStore *extensions_list;
};

enum
{
    HIDE,
    LAST_SIGNAL
};

static guint signals[LAST_SIGNAL];

typedef enum
{
    NO_FILES_OR_FOLDERS = (0),
    FILES_ONLY          = (1 << 0),
    FOLDERS_ONLY        = (1 << 1),
    FILES_AND_FOLDERS   = FILES_ONLY | FOLDERS_ONLY,
} FilterType;

enum
{
    UNIX_PERM_SUID = S_ISUID,
    UNIX_PERM_SGID = S_ISGID,
    UNIX_PERM_STICKY = 01000,           /* S_ISVTX not defined on all systems */
    UNIX_PERM_USER_READ = S_IRUSR,
    UNIX_PERM_USER_WRITE = S_IWUSR,
    UNIX_PERM_USER_EXEC = S_IXUSR,
    UNIX_PERM_USER_ALL = S_IRUSR | S_IWUSR | S_IXUSR,
    UNIX_PERM_GROUP_READ = S_IRGRP,
    UNIX_PERM_GROUP_WRITE = S_IWGRP,
    UNIX_PERM_GROUP_EXEC = S_IXGRP,
    UNIX_PERM_GROUP_ALL = S_IRGRP | S_IWGRP | S_IXGRP,
    UNIX_PERM_OTHER_READ = S_IROTH,
    UNIX_PERM_OTHER_WRITE = S_IWOTH,
    UNIX_PERM_OTHER_EXEC = S_IXOTH,
    UNIX_PERM_OTHER_ALL = S_IROTH | S_IWOTH | S_IXOTH
};

typedef enum
{
    PERMISSION_NONE = (0),
    PERMISSION_READ = (1 << 0),
    PERMISSION_WRITE = (1 << 1),
    PERMISSION_EXEC = (1 << 2),
    PERMISSION_INCONSISTENT = (1 << 3)
} PermissionValue;

typedef enum
{
    PERMISSION_USER,
    PERMISSION_GROUP,
    PERMISSION_OTHER,
    NUM_PERMISSION_TYPE
} PermissionType;

/** Contains permissions for files and folders for each PermissionType */
typedef struct
{
    NautilusPropertiesWidget *widget;

    PermissionValue folder_permissions[NUM_PERMISSION_TYPE];
    PermissionValue file_permissions[NUM_PERMISSION_TYPE];
    PermissionValue file_exec_permissions;
    gboolean has_files;
    gboolean has_folders;
    gboolean can_set_all_folder_permission;
    gboolean can_set_all_file_permission;
    gboolean can_set_any_file_permission;
    gboolean is_multi_file_window;
} PermissionsInfo;

/* NautilusPermissionEntry - helper struct for permission AdwComboRow */

#define NAUTILUS_TYPE_PERMISSION_ENTRY (nautilus_permission_entry_get_type ())
G_DECLARE_FINAL_TYPE (NautilusPermissionEntry, nautilus_permission_entry,
                      NAUTILUS, PERMISSION_ENTRY, GObject)

enum
{
    PROP_NAME = 1,
    NUM_PROPERTIES
};

struct _NautilusPermissionEntry
{
    GObject parent;

    char *name;
    PermissionValue permission_value;
};

G_DEFINE_TYPE (NautilusPermissionEntry,
               nautilus_permission_entry,
               G_TYPE_OBJECT)

static void
nautilus_permission_entry_init (NautilusPermissionEntry *self)
{
    self->name = NULL;
    self->permission_value = PERMISSION_NONE;
}

static void
nautilus_permission_entry_finalize (GObject *object)
{
    NautilusPermissionEntry *self = NAUTILUS_PERMISSION_ENTRY (object);

    g_free (self->name);

    G_OBJECT_CLASS (nautilus_permission_entry_parent_class)->finalize (object);
}

static void
nautilus_permission_entry_get_property (GObject    *object,
                                        guint       prop_id,
                                        GValue     *value,
                                        GParamSpec *pspec)
{
    NautilusPermissionEntry *self = NAUTILUS_PERMISSION_ENTRY (object);

    switch (prop_id)
    {
        case PROP_NAME:
        {
            g_value_set_string (value, self->name);
        }
        break;

        default:
        {
            g_assert_not_reached ();
        }
        break;
    }
}

static void
nautilus_permission_entry_class_init (NautilusPermissionEntryClass *klass)
{
    GObjectClass *gobject_class = G_OBJECT_CLASS (klass);

    gobject_class->finalize = nautilus_permission_entry_finalize;
    gobject_class->get_property = nautilus_permission_entry_get_property;

    g_object_class_install_property (gobject_class,
                                     PROP_NAME,
                                     g_param_spec_string ("name", "", "",
                                                          NULL,
                                                          G_PARAM_READABLE));
}

static gchar *
permission_value_to_string (PermissionValue permission_value,
                            gboolean        describes_folder)
{
    if (permission_value & PERMISSION_INCONSISTENT)
    {
        return "---";
    }
    else if (permission_value & PERMISSION_READ)
    {
        if (permission_value & PERMISSION_WRITE)
        {
            if (!describes_folder)
            {
                return _("Read and Write");
            }
            else if (permission_value & PERMISSION_EXEC)
            {
                return _("Create and Delete Files");
            }
            else
            {
                return _("Read and Write, No Access");
            }
        }
        else
        {
            if (!describes_folder)
            {
                return _("Read-Only");
            }
            else if (permission_value & PERMISSION_EXEC)
            {
                return _("Access Files");
            }
            else
            {
                return _("List Files Only");
            }
        }
    }
    else
    {
        if (permission_value & PERMISSION_WRITE)
        {
            if (!describes_folder || permission_value & PERMISSION_EXEC)
            {
                return _("Write-Only");
            }
            else
            {
                return _("Write-Only, No Access");
            }
        }
        else
        {
            if (describes_folder && permission_value & PERMISSION_EXEC)
            {
                return _("Access-Only");
            }
            else
            {
                /* Translators: this is referred to the permissions the user has in a directory. */
                return _("None");
            }
        }
    }
}

/* end NautilusPermissionEntry */

#define DIRECTORY_CONTENTS_UPDATE_INTERVAL      200 /* milliseconds */
#define FILES_UPDATE_INTERVAL                   200 /* milliseconds */

/*
 * A timeout before changes through the user/group combo box will be applied.
 * When quickly changing owner/groups (i.e. by keyboard or scroll wheel),
 * this ensures that the GUI doesn't end up unresponsive.
 *
 * Both combos react on changes by scheduling a new change and unscheduling
 * or cancelling old pending changes.
 */
#define CHOWN_CHGRP_TIMEOUT                     300 /* milliseconds */

static void schedule_directory_contents_update (NautilusPropertiesWidget *self);
static void directory_contents_value_field_update (NautilusPropertiesWidget *self);
static void stop_spinner (NautilusPropertiesWidget *self);
static void setup_contents_field (NautilusPropertiesWidget *self);
static void zfs_deferred_count_fallback (NautilusPropertiesWidget *self);
static void file_changed_callback (NautilusFile *file,
                                   gpointer      user_data);
static void update_execution_row (GtkWidget       *row,
                                  PermissionsInfo *permissions_info);
static void update_permission_row (AdwComboRow     *row,
                                   PermissionsInfo *permissions_info);
static void value_label_update (GtkLabel                 *field,
                                NautilusPropertiesWidget *self);
static void value_row_update (AdwActionRow             *row,
                              NautilusPropertiesWidget *self);
static void properties_widget_update (NautilusPropertiesWidget *self,
                                      GList                    *files);
static void cancel_group_change_callback (GroupChange *change);
static void cancel_owner_change_callback (OwnerChange *change);
static void update_owner_row (AdwComboRow     *row,
                              PermissionsInfo *permissions_info);
static void update_group_row (AdwComboRow     *row,
                              PermissionsInfo *permissions_info);
static void select_image_button_callback (GtkWidget                *widget,
                                          NautilusPropertiesWidget *self);
static void set_icon (NautilusPropertiesWidget *self,
                      const char               *icon_uri);
static void refresh_extension_model_pages (NautilusPropertiesWidget *self);
static gboolean is_root_directory (NautilusFile *file);
static gboolean is_volume_properties (NautilusPropertiesWidget *self);

G_DEFINE_TYPE (NautilusPropertiesWidget, nautilus_properties_widget, ADW_TYPE_BIN);

static GtkWindow *
get_parent_window (NautilusPropertiesWidget *self)
{
    GtkWindow *parent_window = GTK_WINDOW (gtk_widget_get_ancestor (GTK_WIDGET (self),
                                                                    GTK_TYPE_WINDOW));

    return parent_window;
}

static gboolean
is_multi_file_window (NautilusPropertiesWidget *self)
{
    GList *l;
    int count;

    count = 0;

    for (l = self->files; l != NULL; l = l->next)
    {
        if (!nautilus_file_is_gone (NAUTILUS_FILE (l->data)))
        {
            count++;
            if (count > 1)
            {
                return TRUE;
            }
        }
    }

    return FALSE;
}

static NautilusFile *
get_file (NautilusPropertiesWidget *self)
{
    return NAUTILUS_FILE (self->files->data);
}

/* ---- Emblems (Ammonite) ------------------------------------------------ */

/* Keywords are stored in metadata::emblems without the "emblem-" prefix, as
 * classic Nautilus did; NautilusFile resolves them as "emblem-<keyword>" (and
 * falls back to the stored string itself, so an entry written with the prefix,
 * like "emblem-harddisk", still renders). The list is built from every
 * "emblem-*" icon in the active icon theme, plus any emblem already set on the
 * selected file(s), so an emblem that is set can always be seen and removed. */

#define EMBLEM_METADATA_PREFIX "emblem-"
#define EMBLEM_SYMBOLIC_SUFFIX "-symbolic"

typedef struct
{
    char *keyword;
    char *icon_name;
    char *label;
} EmblemChoice;

static const struct
{
    const char *keyword;
    const char *label;
} emblem_label_overrides[] =
{
    { "readonly", N_("Read-only") },
    { "harddisk", N_("Hard Disk") },
};

static void
emblem_choice_free (EmblemChoice *choice)
{
    g_free (choice->keyword);
    g_free (choice->icon_name);
    g_free (choice->label);
    g_free (choice);
}

static const char *
emblem_strip_prefix (const char *stored)
{
    if (g_str_has_prefix (stored, EMBLEM_METADATA_PREFIX))
    {
        return stored + strlen (EMBLEM_METADATA_PREFIX);
    }

    return stored;
}

static char *
emblem_label_for_keyword (const char *keyword)
{
    g_autofree char *base = NULL;
    g_auto (GStrv) words = NULL;
    g_autoptr (GString) label = g_string_new (NULL);

    for (guint i = 0; i < G_N_ELEMENTS (emblem_label_overrides); i++)
    {
        if (g_strcmp0 (keyword, emblem_label_overrides[i].keyword) == 0)
        {
            return g_strdup (_(emblem_label_overrides[i].label));
        }
    }

    base = g_strdup (keyword);
    if (g_str_has_suffix (base, EMBLEM_SYMBOLIC_SUFFIX) &&
        strlen (base) > strlen (EMBLEM_SYMBOLIC_SUFFIX))
    {
        base[strlen (base) - strlen (EMBLEM_SYMBOLIC_SUFFIX)] = '\0';
    }
    g_strdelimit (base, "-_", ' ');

    words = g_strsplit (base, " ", -1);
    for (guint i = 0; words[i] != NULL; i++)
    {
        g_autofree char *first = NULL;
        const char *rest;

        if (words[i][0] == '\0')
        {
            continue;
        }

        rest = g_utf8_next_char (words[i]);
        first = g_utf8_strup (words[i], rest - words[i]);
        if (label->len > 0)
        {
            g_string_append_c (label, ' ');
        }
        g_string_append (label, first);
        g_string_append (label, rest);
    }

    if (label->len == 0)
    {
        g_string_append (label, keyword);
    }

    return g_string_free (g_steal_pointer (&label), FALSE);
}

static void
emblem_choices_add (GHashTable *choices,
                    const char *keyword,
                    const char *icon_name)
{
    EmblemChoice *choice;

    if (keyword[0] == '\0' || g_hash_table_contains (choices, keyword))
    {
        return;
    }

    choice = g_new0 (EmblemChoice, 1);
    choice->keyword = g_strdup (keyword);
    choice->icon_name = g_strdup (icon_name);
    choice->label = emblem_label_for_keyword (keyword);
    g_hash_table_insert (choices, choice->keyword, choice);
}

static int
emblem_choice_compare (gconstpointer a,
                       gconstpointer b)
{
    const EmblemChoice *ca = *(EmblemChoice * const *) a;
    const EmblemChoice *cb = *(EmblemChoice * const *) b;
    g_autofree char *ka = g_utf8_casefold (ca->label, -1);
    g_autofree char *kb = g_utf8_casefold (cb->label, -1);
    int cmp = g_utf8_collate (ka, kb);

    return cmp != 0 ? cmp : g_strcmp0 (ca->keyword, cb->keyword);
}

/* Returns a GPtrArray of EmblemChoice, sorted by label. */
static GPtrArray *
collect_emblem_choices (NautilusPropertiesWidget *self,
                        GtkIconTheme             *theme)
{
    g_autoptr (GHashTable) choices = g_hash_table_new_full (g_str_hash, g_str_equal,
                                                           NULL, (GDestroyNotify) emblem_choice_free);
    g_autoptr (GHashTable) theme_names = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    g_autoptr (GHashTable) on_files = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    g_auto (GStrv) icon_names = gtk_icon_theme_get_icon_names (theme);
    GPtrArray *result = g_ptr_array_new_with_free_func ((GDestroyNotify) emblem_choice_free);
    GHashTableIter iter;
    gpointer value;

    /* Emblems currently set on the selected file(s), normalized to keywords. */
    for (GList *f = self->files; f != NULL; f = f->next)
    {
        g_auto (GStrv) list = nautilus_file_get_metadata_list (NAUTILUS_FILE (f->data),
                                                              NAUTILUS_METADATA_KEY_EMBLEMS);

        for (guint i = 0; list != NULL && list[i] != NULL; i++)
        {
            g_hash_table_add (on_files, g_strdup (emblem_strip_prefix (list[i])));
        }
    }

    for (guint i = 0; icon_names != NULL && icon_names[i] != NULL; i++)
    {
        if (g_str_has_prefix (icon_names[i], EMBLEM_METADATA_PREFIX) &&
            icon_names[i][strlen (EMBLEM_METADATA_PREFIX)] != '\0')
        {
            g_hash_table_add (theme_names, g_strdup (icon_names[i]));
        }
    }

    g_hash_table_iter_init (&iter, theme_names);
    while (g_hash_table_iter_next (&iter, &value, NULL))
    {
        const char *icon_name = value;
        const char *keyword = icon_name + strlen (EMBLEM_METADATA_PREFIX);
        g_autofree char *base_icon = NULL;

        /* Cloud-sync overlay noise, unless it is set on the file. */
        if ((g_str_has_prefix (keyword, "dropbox-") || g_str_has_prefix (keyword, "insync-")) &&
            !g_hash_table_contains (on_files, keyword))
        {
            continue;
        }

        /* "emblem-foo-symbolic" is a duplicate when "emblem-foo" exists; when it
         * is the only variant, keep it under the keyword "foo" (GTK falls back
         * from "emblem-foo" to "emblem-foo-symbolic" when drawing). */
        if (g_str_has_suffix (keyword, EMBLEM_SYMBOLIC_SUFFIX) &&
            strlen (keyword) > strlen (EMBLEM_SYMBOLIC_SUFFIX))
        {
            base_icon = g_strndup (icon_name, strlen (icon_name) - strlen (EMBLEM_SYMBOLIC_SUFFIX));
            if (g_hash_table_contains (theme_names, base_icon))
            {
                continue;
            }
            keyword = base_icon + strlen (EMBLEM_METADATA_PREFIX);
        }

        emblem_choices_add (choices, keyword, icon_name);
    }

    /* Anything set on the file but missing from the theme (or skipped above). */
    g_hash_table_iter_init (&iter, on_files);
    while (g_hash_table_iter_next (&iter, &value, NULL))
    {
        const char *keyword = value;
        g_autofree char *icon_name = g_strconcat (EMBLEM_METADATA_PREFIX, keyword, NULL);
        g_autofree char *symbolic = NULL;

        if (g_hash_table_contains (choices, keyword))
        {
            continue;
        }

        if (!g_hash_table_contains (theme_names, icon_name))
        {
            symbolic = g_strconcat (icon_name, EMBLEM_SYMBOLIC_SUFFIX, NULL);
            if (g_hash_table_contains (theme_names, symbolic))
            {
                emblem_choices_add (choices, keyword, symbolic);
                continue;
            }
        }

        emblem_choices_add (choices, keyword, icon_name);
    }

    g_hash_table_iter_init (&iter, choices);
    while (g_hash_table_iter_next (&iter, NULL, &value))
    {
        g_ptr_array_add (result, value);
        g_hash_table_iter_steal (&iter);
    }
    g_ptr_array_sort (result, emblem_choice_compare);

    return result;
}

static gboolean
emblem_keyword_matches (const char *stored,
                        const char *keyword)
{
    if (g_str_has_prefix (stored, EMBLEM_METADATA_PREFIX))
    {
        stored += strlen (EMBLEM_METADATA_PREFIX);
    }

    return g_strcmp0 (stored, keyword) == 0;
}

static gboolean
file_has_emblem (NautilusFile *file,
                 const char   *keyword)
{
    g_auto (GStrv) list = nautilus_file_get_metadata_list (file, NAUTILUS_METADATA_KEY_EMBLEMS);

    for (guint i = 0; list != NULL && list[i] != NULL; i++)
    {
        if (emblem_keyword_matches (list[i], keyword))
        {
            return TRUE;
        }
    }

    return FALSE;
}

static gboolean
emblems_busy_timeout_cb (gpointer user_data)
{
    NautilusPropertiesWidget *self = user_data;

    self->emblems_busy_timeout_id = 0;
    gtk_widget_set_sensitive (GTK_WIDGET (self->emblems_group), TRUE);

    return G_SOURCE_REMOVE;
}

/* The write goes through GVfs asynchronously and the cached metadata only
 * catches up when the file's "changed" signal fires. Lock the page until then
 * (or a short timeout, if the location can't store metadata) so a quick second
 * toggle can't be computed from stale data and drop the first one. */
static void
set_emblems_busy (NautilusPropertiesWidget *self)
{
    gtk_widget_set_sensitive (GTK_WIDGET (self->emblems_group), FALSE);
    g_clear_handle_id (&self->emblems_busy_timeout_id, g_source_remove);
    self->emblems_busy_timeout_id = g_timeout_add_seconds (3, emblems_busy_timeout_cb, self);
}

static void
update_emblems_state (NautilusPropertiesWidget *self)
{
    guint n_active = 0;

    if (self->emblem_rows == NULL)
    {
        return;
    }

    g_clear_handle_id (&self->emblems_busy_timeout_id, g_source_remove);
    gtk_widget_set_sensitive (GTK_WIDGET (self->emblems_group), TRUE);

    self->updating_emblems = TRUE;
    for (GList *l = self->emblem_rows; l != NULL; l = l->next)
    {
        const char *keyword = g_object_get_data (G_OBJECT (l->data), "emblem-keyword");
        gboolean all_have = self->files != NULL;

        for (GList *f = self->files; f != NULL && all_have; f = f->next)
        {
            all_have = file_has_emblem (NAUTILUS_FILE (f->data), keyword);
        }

        adw_switch_row_set_active (ADW_SWITCH_ROW (l->data), all_have);
        n_active += all_have ? 1 : 0;
    }
    self->updating_emblems = FALSE;

    if (n_active == 0)
    {
        gtk_label_set_text (GTK_LABEL (self->emblems_value_label), _("None"));
    }
    else
    {
        g_autofree char *text = g_strdup_printf ("%u", n_active);

        gtk_label_set_text (GTK_LABEL (self->emblems_value_label), text);
    }
}

static void
write_emblems (NautilusFile *file,
               const char   *keyword, /* NULL: clear everything */
               gboolean      active)
{
    g_autoptr (GPtrArray) kept = g_ptr_array_new_with_free_func (g_free);
    g_auto (GStrv) old = NULL;

    if (keyword != NULL)
    {
        old = nautilus_file_get_metadata_list (file, NAUTILUS_METADATA_KEY_EMBLEMS);
        for (guint i = 0; old != NULL && old[i] != NULL; i++)
        {
            if (!emblem_keyword_matches (old[i], keyword))
            {
                g_ptr_array_add (kept, g_strdup (old[i]));
            }
        }
        if (active)
        {
            g_ptr_array_add (kept, g_strdup (keyword));
        }
    }

    if (kept->len == 0)
    {
        /* Unsets metadata::emblems */
        nautilus_file_set_metadata_list (file, NAUTILUS_METADATA_KEY_EMBLEMS, NULL);
    }
    else
    {
        g_ptr_array_add (kept, NULL);
        nautilus_file_set_metadata_list (file, NAUTILUS_METADATA_KEY_EMBLEMS,
                                         (char **) kept->pdata);
    }
}

static void
on_emblem_row_active_changed (AdwSwitchRow             *row,
                              GParamSpec               *pspec,
                              NautilusPropertiesWidget *self)
{
    const char *keyword = g_object_get_data (G_OBJECT (row), "emblem-keyword");
    gboolean active = adw_switch_row_get_active (row);

    if (self->updating_emblems)
    {
        return;
    }

    set_emblems_busy (self);
    for (GList *l = self->files; l != NULL; l = l->next)
    {
        write_emblems (NAUTILUS_FILE (l->data), keyword, active);
    }
}

static void
clear_emblems (NautilusPropertiesWidget *self)
{
    set_emblems_busy (self);
    for (GList *l = self->files; l != NULL; l = l->next)
    {
        write_emblems (NAUTILUS_FILE (l->data), NULL, FALSE);
    }
}

static void
setup_emblems_page (NautilusPropertiesWidget *self)
{
    GtkIconTheme *theme = gtk_icon_theme_get_for_display (gdk_display_get_default ());
    g_autoptr (GPtrArray) choices = collect_emblem_choices (self, theme);

    for (guint i = 0; i < choices->len; i++)
    {
        EmblemChoice *choice = g_ptr_array_index (choices, i);
        GtkWidget *row = adw_switch_row_new ();
        GtkWidget *image = gtk_image_new_from_icon_name (choice->icon_name);

        adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), choice->label);
        gtk_image_set_pixel_size (GTK_IMAGE (image), 24);
        adw_action_row_add_prefix (ADW_ACTION_ROW (row), image);
        g_object_set_data_full (G_OBJECT (row), "emblem-keyword", g_strdup (choice->keyword), g_free);
        g_signal_connect (row, "notify::active", G_CALLBACK (on_emblem_row_active_changed), self);
        adw_preferences_group_add (self->emblems_group, row);
        self->emblem_rows = g_list_append (self->emblem_rows, row);
    }

    gtk_widget_set_visible (self->emblems_navigation_row, self->emblem_rows != NULL);
    update_emblems_state (self);
}

static gboolean
should_show_emblems (NautilusPropertiesWidget *self)
{
    for (GList *l = self->files; l != NULL; l = l->next)
    {
        NautilusFile *file = NAUTILUS_FILE (l->data);

        if (nautilus_file_is_in_trash (file) ||
            nautilus_file_is_in_recent (file) ||
            nautilus_file_is_in_search (file) ||
            nautilus_file_is_in_starred (file))
        {
            return FALSE;
        }
    }

    return self->files != NULL;
}

/* ---- ZFS dataset properties, read-only (Ammonite) ---------------------- */

typedef struct
{
    const char *property;
    gsize row_offset;
} ZfsPropertyRow;

#define ZFS_ROW(member) G_STRUCT_OFFSET (NautilusPropertiesWidget, member)

static const ZfsPropertyRow zfs_property_rows[] =
{
    { "compression", ZFS_ROW (zfs_compression_row) },
    { "compressratio", ZFS_ROW (zfs_compressratio_row) },
    { "recordsize", ZFS_ROW (zfs_recordsize_row) },
    { "atime", ZFS_ROW (zfs_atime_row) },
    { "dedup", ZFS_ROW (zfs_dedup_row) },
    { "encryption", ZFS_ROW (zfs_encryption_row) },
    { "snapdir", ZFS_ROW (zfs_snapdir_row) },
    { "used", ZFS_ROW (zfs_used_row) },
    { "referenced", ZFS_ROW (zfs_referenced_row) },
    { "available", ZFS_ROW (zfs_available_row) },
    { "quota", ZFS_ROW (zfs_quota_row) },
    { "refquota", ZFS_ROW (zfs_refquota_row) },
};

static GtkWidget *
zfs_row (NautilusPropertiesWidget *self,
         gsize                     offset)
{
    return *(GtkWidget **) ((char *) self + offset);
}

static void
navigate_zfs_page (NautilusPropertiesWidget *self,
                  GParamSpec               *params,
                  GtkWidget                *widget)
{
    adw_navigation_view_push_by_tag (self->nav_view, "zfs");
}

static void
zfs_get_done_cb (GObject      *source,
                 GAsyncResult *result,
                 gpointer      user_data)
{
    g_autoptr (NautilusPropertiesWidget) self = user_data; /* ref held for the async call */
    g_autofree char *stdout_buf = NULL;
    g_autofree char *stderr_buf = NULL;
    g_autoptr (GError) error = NULL;
    g_autoptr (GHashTable) values = NULL;
    g_auto (GStrv) lines = NULL;

    if (!g_subprocess_communicate_utf8_finish (G_SUBPROCESS (source), result,
                                              &stdout_buf, &stderr_buf, &error) ||
        g_cancellable_is_cancelled (self->zfs_cancellable))
    {
        return;
    }

    g_clear_object (&self->zfs_process);

    if (!g_subprocess_get_successful (G_SUBPROCESS (source)) || stdout_buf == NULL)
    {
        g_autofree char *msg = g_strdup_printf (_("Could not read dataset properties: %s"),
                                               stderr_buf != NULL ? g_strstrip (stderr_buf) : "");

        adw_action_row_set_subtitle (ADW_ACTION_ROW (self->zfs_navigation_row), msg);
        zfs_deferred_count_fallback (self);
        return;
    }

    /* "zfs get -H -o property,value,source" prints one tab-separated line per property. */
    values = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, (GDestroyNotify) g_strfreev);
    lines = g_strsplit (stdout_buf, "\n", -1);
    for (guint i = 0; lines[i] != NULL; i++)
    {
        g_auto (GStrv) cols = g_strsplit (lines[i], "\t", 3);

        if (cols[0] != NULL && cols[1] != NULL)
        {
            g_hash_table_insert (values, g_strdup (cols[0]),
                                 g_strdupv ((char **) cols + 1));
        }
    }

    for (guint i = 0; i < G_N_ELEMENTS (zfs_property_rows); i++)
    {
        char **pv = g_hash_table_lookup (values, zfs_property_rows[i].property);
        GtkWidget *row = zfs_row (self, zfs_property_rows[i].row_offset);
        g_autofree char *text = NULL;

        if (pv == NULL)
        {
            adw_action_row_set_subtitle (ADW_ACTION_ROW (row), "—");
            continue;
        }

        /* pv[0] = value, pv[1] = source ("-", "default", "local", "inherited from X") */
        if (pv[1] != NULL && pv[1][0] != '\0' && g_strcmp0 (pv[1], "-") != 0)
        {
            text = g_strdup_printf (_("%s (%s)"), pv[0], pv[1]);
        }
        else
        {
            text = g_strdup (pv[0]);
        }

        adw_action_row_set_subtitle (ADW_ACTION_ROW (row), text);
    }

    {
        const char *dataset = adw_action_row_get_subtitle (ADW_ACTION_ROW (self->zfs_dataset_row));
        char **compression = g_hash_table_lookup (values, "compression");
        char **ratio = g_hash_table_lookup (values, "compressratio");
        g_autofree char *summary = NULL;

        if (compression != NULL && ratio != NULL)
        {
            summary = g_strdup_printf ("%s · %s (%s)", dataset, compression[0], ratio[0]);
        }
        else if (compression != NULL)
        {
            summary = g_strdup_printf ("%s · %s", dataset, compression[0]);
        }
        else
        {
            summary = g_strdup (dataset);
        }

        adw_action_row_set_subtitle (ADW_ACTION_ROW (self->zfs_navigation_row), summary);
    }

    if (self->zfs_defer_deep_count && !self->contents_from_metadata)
    {
        char **logical = g_hash_table_lookup (values, "logicalreferenced");
        char **referenced = g_hash_table_lookup (values, "referenced");
        gboolean have_logical = logical != NULL && logical[0] != NULL && logical[0][0] != '\0' &&
                                g_strcmp0 (logical[0], "-") != 0;
        gboolean have_referenced = referenced != NULL && referenced[0] != NULL && referenced[0][0] != '\0' &&
                                   g_strcmp0 (referenced[0], "-") != 0;

        g_clear_pointer (&self->zfs_size_text, g_free);
        if (have_logical && have_referenced)
        {
            self->zfs_size_text = g_strdup_printf (_("%s (%s on disk)"), logical[0], referenced[0]);
        }
        else if (have_referenced)
        {
            self->zfs_size_text = g_strdup_printf (_("%s on disk"), referenced[0]);
        }
        else if (have_logical)
        {
            self->zfs_size_text = g_strdup (logical[0]);
        }

        if (self->zfs_size_text != NULL)
        {
            gtk_label_set_text (GTK_LABEL (self->contents_value_label), self->zfs_size_text);
            gtk_widget_set_tooltip_text (self->contents_value_label,
                                         _("ZFS dataset size (logical size, and space used on disk). Use Count Items for an exact item count."));
            stop_spinner (self);
            gtk_widget_set_visible (self->contents_count_button, TRUE);
        }
        else
        {
            zfs_deferred_count_fallback (self);
        }
    }
}


/* ---- ZFS snapshots and instant dataset size (Ammonite) ----------------- */

static void
zfs_deferred_count_fallback (NautilusPropertiesWidget *self)
{
    if (!self->zfs_defer_deep_count)
    {
        return;
    }

    /* Could not get the dataset size and no folder metadata: show nothing. */
    self->zfs_defer_deep_count = FALSE;
    gtk_widget_set_visible (self->contents_count_button, FALSE);
    gtk_widget_set_visible (self->contents_box, FALSE);
    stop_spinner (self);
}

static void
contents_count_button_clicked (NautilusPropertiesWidget *self,
                              GtkButton                *button)
{
    if (!self->zfs_defer_deep_count)
    {
        return;
    }

    /* Count Items used to start the recursive deep count; Properties no longer
     * scans folders, so the button stays hidden and does nothing. */
    gtk_widget_set_visible (self->contents_count_button, FALSE);
}

/* TRUE when self shows a single local folder that is the mountpoint of a ZFS
 * dataset and the zfs binary exists. */
static gboolean
zfs_is_dataset_mountpoint_folder (NautilusPropertiesWidget *self)
{
    NautilusFile *file;
    g_autoptr (GFile) location = NULL;
    g_autofree char *path = NULL;
    g_autofree char *real_path = NULL;
    g_autoptr (GUnixMountEntry) mount_entry = NULL;
    g_autofree char *zfs_binary = NULL;

    if (self->files == NULL || self->files->next != NULL)
    {
        return FALSE;
    }

    file = NAUTILUS_FILE (self->files->data);
    if (!nautilus_file_is_directory (file))
    {
        return FALSE;
    }

    location = nautilus_file_get_location (file);
    path = g_file_get_path (location);
    if (path == NULL)
    {
        return FALSE;
    }

    real_path = realpath (path, NULL);
    mount_entry = g_unix_mount_entry_for (real_path != NULL ? real_path : path, NULL);
    if (mount_entry == NULL ||
        g_strcmp0 (g_unix_mount_entry_get_fs_type (mount_entry), "zfs") != 0 ||
        g_strcmp0 (real_path != NULL ? real_path : path,
                   g_unix_mount_entry_get_mount_path (mount_entry)) != 0)
    {
        return FALSE;
    }

    zfs_binary = g_find_program_in_path ("zfs");
    return zfs_binary != NULL;
}

typedef struct
{
    char *mount_path;
    char *item_path;
    char *snap_name;
} ZfsSnapshotTarget;

static void
zfs_snapshot_target_free (gpointer data)
{
    ZfsSnapshotTarget *t = data;

    g_free (t->mount_path);
    g_free (t->item_path);
    g_free (t->snap_name);
    g_free (t);
}

static void
zfs_snapshot_row_activated (AdwActionRow *row,
                           gpointer      user_data)
{
    ZfsSnapshotTarget *t = g_object_get_data (G_OBJECT (row), "zfs-snapshot-target");
    g_autofree char *snap_root = NULL;
    g_autofree char *target = NULL;
    g_autoptr (GFile) location = NULL;

    if (t == NULL)
    {
        return;
    }

    snap_root = g_build_filename (t->mount_path, ".zfs", "snapshot", t->snap_name, NULL);
    target = g_strdup (snap_root);

    /* Properties opened on a subfolder: open the same subfolder inside the
     * snapshot when it existed then, otherwise the snapshot root. */
    if (g_str_has_prefix (t->item_path, t->mount_path))
    {
        const char *rel = t->item_path + strlen (t->mount_path);

        while (*rel == '/')
        {
            rel++;
        }
        if (*rel != '\0')
        {
            g_autofree char *candidate = g_build_filename (snap_root, rel, NULL);

            if (g_file_test (candidate, G_FILE_TEST_IS_DIR))
            {
                g_free (target);
                target = g_steal_pointer (&candidate);
            }
        }
    }

    location = g_file_new_for_path (target);
    nautilus_application_open_location (NAUTILUS_APPLICATION (g_application_get_default ()),
                                        location, NULL, NULL);
}

static void
zfs_snapshots_done_cb (GObject      *source,
                       GAsyncResult *result,
                       gpointer      user_data)
{
    g_autoptr (NautilusPropertiesWidget) self = user_data;
    g_autofree char *stdout_buf = NULL;
    g_autofree char *stderr_buf = NULL;
    g_autoptr (GError) error = NULL;
    g_auto (GStrv) lines = NULL;
    GPtrArray *snaps;
    guint total;

    if (!g_subprocess_communicate_utf8_finish (G_SUBPROCESS (source), result,
                                              &stdout_buf, &stderr_buf, &error) ||
        g_cancellable_is_cancelled (self->zfs_snap_cancellable))
    {
        return;
    }

    g_clear_object (&self->zfs_snap_process);

    snaps = g_ptr_array_new_with_free_func ((GDestroyNotify) g_strfreev);
    if (g_subprocess_get_successful (G_SUBPROCESS (source)) && stdout_buf != NULL)
    {
        lines = g_strsplit (stdout_buf, "\n", -1);
        for (guint i = 0; lines[i] != NULL; i++)
        {
            GStrv cols;

            if (lines[i][0] == '\0')
            {
                continue;
            }
            cols = g_strsplit (lines[i], "\t", 3);
            if (cols[0] != NULL && strchr (cols[0], '@') != NULL)
            {
                g_ptr_array_add (snaps, cols);
            }
            else
            {
                g_strfreev (cols);
            }
        }
    }

    total = snaps->len;
    if (total == 0)
    {
        GtkWidget *row = adw_action_row_new ();

        adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("No snapshots"));
        gtk_widget_add_css_class (row, "dim-label");
        gtk_widget_set_sensitive (row, FALSE);
        adw_preferences_group_add (self->zfs_snapshots_group, row);
        g_ptr_array_unref (snaps);
        return;
    }

    if (total > 20)
    {
        g_autofree char *desc = g_strdup_printf (_("Showing 20 most recent of %u snapshots"), total);

        adw_preferences_group_set_description (self->zfs_snapshots_group, desc);
    }

    for (guint i = 0; i < MIN (total, 20u); i++)
    {
        GStrv cols = g_ptr_array_index (snaps, i);
        const char *at = strchr (cols[0], '@');
        const char *snap = at + 1;
        GtkWidget *row = adw_action_row_new ();
        GtkWidget *icon;
        g_autofree char *subtitle = NULL;
        ZfsSnapshotTarget *t;

        if (cols[1] != NULL && cols[2] != NULL)
        {
            subtitle = g_strdup_printf (_("%s · %s used"), cols[1], cols[2]);
        }
        else if (cols[1] != NULL)
        {
            subtitle = g_strdup (cols[1]);
        }

        adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), snap);
        adw_action_row_set_subtitle_lines (ADW_ACTION_ROW (row), 1);
        if (subtitle != NULL)
        {
            adw_action_row_set_subtitle (ADW_ACTION_ROW (row), subtitle);
        }
        gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), TRUE);

        icon = gtk_image_new_from_icon_name ("folder-open-symbolic");
        adw_action_row_add_suffix (ADW_ACTION_ROW (row), icon);
        icon = gtk_image_new_from_icon_name ("go-next-symbolic");
        adw_action_row_add_suffix (ADW_ACTION_ROW (row), icon);

        t = g_new0 (ZfsSnapshotTarget, 1);
        t->mount_path = g_strdup (self->zfs_mount_path);
        t->item_path = g_strdup (self->zfs_item_path);
        t->snap_name = g_strdup (snap);
        g_object_set_data_full (G_OBJECT (row), "zfs-snapshot-target", t, zfs_snapshot_target_free);
        g_signal_connect (row, "activated", G_CALLBACK (zfs_snapshot_row_activated), NULL);

        adw_preferences_group_add (self->zfs_snapshots_group, row);
    }

    g_ptr_array_unref (snaps);
}

/* ---- Ammonite shell nanny: cached folder stats, volume annotations, snapshot versions ----
 * Tier 1: user.ammonite.* xattrs on the folder (written by ammonite-shell-nanny),
 *         read with getxattr: zero scan cost.
 * Tier 2: <mount>/.ammonite-meta.db (SQLite, WAL), notes + tags per relpath.
 * Versions: <mount>/.zfs/snapshot/<snap>/<relpath>, lstat only, off the main thread. */

#define NANNY_DB_NAME ".ammonite-meta.db"
#define NANNY_ZFS_MAGIC 0x2fc12fc1

static const char *NANNY_SCHEMA =
    "PRAGMA journal_mode=WAL;"
    "CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT);"
    "INSERT OR IGNORE INTO meta(key,value) VALUES('schema_version','1');"
    "CREATE TABLE IF NOT EXISTS annotations(relpath TEXT PRIMARY KEY, note TEXT, tags TEXT,"
    " updated_at INTEGER, updated_by TEXT);"
    "CREATE TABLE IF NOT EXISTS props(relpath TEXT NOT NULL, key TEXT NOT NULL, value TEXT,"
    " updated_at INTEGER, updated_by TEXT, PRIMARY KEY(relpath, key));";

static gboolean
nanny_get_u64 (const char *path,
               const char *name,
               guint64    *out)
{
    char buf[32];
    ssize_t n = lgetxattr (path, name, buf, sizeof buf - 1);
    char *end = NULL;

    if (n <= 0)
    {
        return FALSE;
    }
    buf[n] = '\0';
    *out = g_ascii_strtoull (buf, &end, 10);
    return end != buf;
}

/* Mount root: statx mount-root attribute, else st_dev walk (matches ammonite-shell-nanny). */
static char *
nanny_mount_root (const char *real_path)
{
    g_autofree char *cur = g_strdup (real_path);
    struct stat st;

    if (stat (cur, &st) != 0)
    {
        return NULL;
    }
    if (!S_ISDIR (st.st_mode))
    {
        char *dir = g_path_get_dirname (cur);

        g_free (cur);
        cur = dir;
        if (stat (cur, &st) != 0)
        {
            return NULL;
        }
    }
    for (;;)
    {
        struct statx sx;
        struct stat pst;
        g_autofree char *parent = NULL;

        if (strcmp (cur, "/") == 0)
        {
            break;
        }
        if (statx (AT_FDCWD, cur, AT_SYMLINK_NOFOLLOW, STATX_BASIC_STATS, &sx) == 0 &&
            (sx.stx_attributes_mask & STATX_ATTR_MOUNT_ROOT) &&
            (sx.stx_attributes & STATX_ATTR_MOUNT_ROOT))
        {
            break;
        }
        parent = g_path_get_dirname (cur);
        if (stat (parent, &pst) != 0 || pst.st_dev != st.st_dev)
        {
            break;
        }
        g_free (cur);
        cur = g_steal_pointer (&parent);
    }
    return g_steal_pointer (&cur);
}

static const char *
nanny_relpath (const char *root,
               const char *path)
{
    size_t n = strlen (root);

    if (strcmp (root, path) == 0)
    {
        return ".";
    }
    if (strcmp (root, "/") == 0)
    {
        return path + 1;
    }
    if (strncmp (root, path, n) == 0 && path[n] == '/')
    {
        return path + n + 1;
    }
    return NULL;
}

static char *
nanny_format_epoch (guint64 epoch)
{
    g_autoptr (GDateTime) dt = g_date_time_new_from_unix_local ((gint64) epoch);

    return dt != NULL ? g_date_time_format (dt, "%x %X") : g_strdup ("?");
}

static GtkWidget *
nanny_add_row (AdwPreferencesGroup *group,
               const char          *title,
               const char          *value)
{
    GtkWidget *row = adw_action_row_new ();

    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
    adw_action_row_set_subtitle (ADW_ACTION_ROW (row), value);
    adw_action_row_set_subtitle_selectable (ADW_ACTION_ROW (row), TRUE);
    gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), FALSE);
    gtk_widget_add_css_class (row, "property");
    adw_preferences_group_add (group, row);
    return row;
}

static void
navigate_nanny_page (NautilusPropertiesWidget *self,
                     GParamSpec               *params,
                     GtkWidget                *widget)
{
    adw_navigation_view_push_by_tag (self->nav_view, "nanny-stats");
}

static void
navigate_annotations_page (NautilusPropertiesWidget *self,
                           GParamSpec               *params,
                           GtkWidget                *widget)
{
    adw_navigation_view_push_by_tag (self->nav_view, "annotations");
}

static void
navigate_versions_page (NautilusPropertiesWidget *self,
                        GParamSpec               *params,
                        GtkWidget                *widget)
{
    adw_navigation_view_push_by_tag (self->nav_view, "versions");
}

static void
setup_nanny_stats (NautilusPropertiesWidget *self,
                   const char               *path)
{
    guint64 items, files, dirs, bytes, snaps, updated, verified, dirty;
    gboolean have = nanny_get_u64 (path, "user.ammonite.items", &items);
    gboolean have_rec = nanny_get_u64 (path, "user.ammonite.files", &files) &&
                        nanny_get_u64 (path, "user.ammonite.dirs", &dirs) &&
                        nanny_get_u64 (path, "user.ammonite.bytes", &bytes);
    gboolean have_snaps = nanny_get_u64 (path, "user.ammonite.snapshots", &snaps);
    gboolean have_updated = nanny_get_u64 (path, "user.ammonite.updated", &updated);
    gboolean have_verified = nanny_get_u64 (path, "user.ammonite.verified", &verified);
    gboolean is_dirty = nanny_get_u64 (path, "user.ammonite.dirty", &dirty);
    g_autofree char *summary = NULL;

    /* No user.ammonite.* metadata: no Folder Statistics row and no counts. */
    if (!have && !have_rec)
    {
        gtk_widget_set_visible (self->nanny_stats_row, FALSE);
        return;
    }
    gtk_widget_set_visible (self->nanny_stats_row, TRUE);

    /* Counts (items, files, folders, total size) are on the Contents line of the
     * main page; this page only adds the details. */
    (void) items;
    if (have_rec)
    {
        g_autofree char *f = g_strdup_printf ("%'" G_GUINT64_FORMAT, files);
        g_autofree char *d = g_strdup_printf ("%'" G_GUINT64_FORMAT, dirs);
        g_autofree char *b = g_format_size (bytes);
        g_autofree char *bl = g_strdup_printf (_("%s (%'" G_GUINT64_FORMAT " bytes)"), b, bytes);

        nanny_add_row (self->nanny_stats_group, _("Files, All Levels"), f);
        nanny_add_row (self->nanny_stats_group, _("Folders, All Levels"), d);
        nanny_add_row (self->nanny_stats_group, _("Total Size, All Levels"), bl);
    }
    if (have_snaps)
    {
        g_autofree char *s = snaps > 0 ? g_strdup_printf (ngettext ("Backed up in %" G_GUINT64_FORMAT " snapshot",
                                                                    "Backed up in %" G_GUINT64_FORMAT " snapshots", (gulong) snaps), snaps)
                                       : g_strdup (_("Not in any snapshot yet"));
        nanny_add_row (self->nanny_stats_group, _("ZFS Snapshots"), s);
    }
    if (have_updated)
    {
        g_autofree char *t = nanny_format_epoch (updated);
        nanny_add_row (self->nanny_stats_group, _("Updated Live"), t);
    }
    if (have_verified)
    {
        g_autofree char *t = nanny_format_epoch (verified);
        nanny_add_row (self->nanny_stats_group, _("Last Verified"), t);
    }
    {
        g_autofree char *t = is_dirty ? nanny_format_epoch (dirty) : NULL;
        g_autofree char *s = is_dirty ? g_strdup_printf (_("Approximate since %s — the weekly verify will recount"), t)
                                      : g_strdup (_("Exact"));
        GtkWidget *row = nanny_add_row (self->nanny_stats_group, _("Accuracy"), s);

        if (is_dirty)
        {
            gtk_widget_add_css_class (row, "warning");
        }
    }

    if (is_dirty)
    {
        summary = g_strdup (_("Approximate — the weekly verify will recount"));
    }
    else if (have_verified)
    {
        g_autofree char *t = nanny_format_epoch (verified);
        summary = g_strdup_printf (_("Exact · verified %s"), t);
    }
    else
    {
        summary = g_strdup (_("From folder metadata"));
    }
    adw_action_row_set_subtitle (ADW_ACTION_ROW (self->nanny_stats_row), summary);
    (void) files;
    (void) bytes;
}

static sqlite3 *
nanny_db_open (const char *root,
               gboolean    create,
               GError    **error)
{
    g_autofree char *p = g_build_filename (root, NANNY_DB_NAME, NULL);
    sqlite3 *db = NULL;
    int flags = create ? (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE) : SQLITE_OPEN_READONLY;

    if (!create && !g_file_test (p, G_FILE_TEST_EXISTS))
    {
        return NULL;
    }
    if (sqlite3_open_v2 (p, &db, flags, NULL) != SQLITE_OK)
    {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s: %s", p,
                     db != NULL ? sqlite3_errmsg (db) : "cannot open");
        sqlite3_close (db);
        return NULL;
    }
    sqlite3_busy_timeout (db, 2000);
    if (create && sqlite3_exec (db, NANNY_SCHEMA, NULL, NULL, NULL) != SQLITE_OK)
    {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s: %s", p, sqlite3_errmsg (db));
        sqlite3_close (db);
        return NULL;
    }
    return db;
}

static void
setup_annotations (NautilusPropertiesWidget *self)
{
    g_autoptr (GError) error = NULL;
    g_autofree char *db_path = g_build_filename (self->meta_mount_root, NANNY_DB_NAME, NULL);
    gboolean db_exists = g_file_test (db_path, G_FILE_TEST_EXISTS);
    gboolean writable = db_exists ? access (db_path, W_OK) == 0 && access (self->meta_mount_root, W_OK) == 0
                                  : access (self->meta_mount_root, W_OK) == 0;
    sqlite3 *db = nanny_db_open (self->meta_mount_root, FALSE, &error);
    g_autofree char *desc = NULL;
    g_autofree char *subtitle = NULL;

    gtk_widget_set_visible (self->annotations_row, TRUE);
    if (db != NULL)
    {
        sqlite3_stmt *stmt = NULL;

        if (sqlite3_prepare_v2 (db, "SELECT note, tags FROM annotations WHERE relpath=?1", -1, &stmt, NULL) == SQLITE_OK)
        {
            sqlite3_bind_text (stmt, 1, self->meta_relpath, -1, SQLITE_STATIC);
            if (sqlite3_step (stmt) == SQLITE_ROW)
            {
                const char *note = (const char *) sqlite3_column_text (stmt, 0);
                const char *tags = (const char *) sqlite3_column_text (stmt, 1);

                gtk_text_buffer_set_text (gtk_text_view_get_buffer (self->annotation_note_view), note ? note : "", -1);
                gtk_editable_set_text (GTK_EDITABLE (self->annotation_tags_row), tags ? tags : "");
                if (tags != NULL && *tags != '\0')
                {
                    subtitle = g_strdup (tags);
                }
                else if (note != NULL && *note != '\0')
                {
                    subtitle = g_strndup (note, 80);
                }
            }
            sqlite3_finalize (stmt);
        }
        sqlite3_close (db);
    }

    if (writable)
    {
        desc = g_strdup_printf (_("Stored on this volume in %s, so notes and tags travel with the disk."), db_path);
    }
    else
    {
        desc = g_strdup_printf (_("Read-only: %s is not writable, so annotations can't be saved on this volume."),
                                db_exists ? db_path : self->meta_mount_root);
        gtk_widget_set_sensitive (GTK_WIDGET (self->annotation_note_view), FALSE);
        gtk_widget_set_sensitive (GTK_WIDGET (self->annotation_tags_row), FALSE);
        gtk_widget_set_sensitive (self->annotation_save_row, FALSE);
    }
    adw_preferences_group_set_description (self->annotation_group, desc);
    adw_action_row_set_subtitle (ADW_ACTION_ROW (self->annotations_row),
                                 subtitle != NULL ? subtitle : (writable ? _("None") : _("None (read-only volume)")));
}

static char *
nanny_normalize_tags (const char *in)
{
    g_auto (GStrv) parts = g_strsplit (in, ",", -1);
    g_autoptr (GPtrArray) out = g_ptr_array_new ();

    for (guint i = 0; parts[i] != NULL; i++)
    {
        g_strstrip (parts[i]);
        if (*parts[i] != '\0')
        {
            g_ptr_array_add (out, parts[i]);
        }
    }
    g_ptr_array_add (out, NULL);
    return g_strjoinv (", ", (char **) out->pdata);
}

static void
save_annotation (NautilusPropertiesWidget *self)
{
    g_autoptr (GError) error = NULL;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer (self->annotation_note_view);
    GtkTextIter start, end;
    g_autofree char *note = NULL;
    g_autofree char *tags = NULL;
    sqlite3 *db;
    sqlite3_stmt *stmt = NULL;
    g_autoptr (AdwToast) toast = NULL;

    if (self->meta_mount_root == NULL)
    {
        return;
    }
    gtk_text_buffer_get_bounds (buffer, &start, &end);
    note = gtk_text_buffer_get_text (buffer, &start, &end, FALSE);
    tags = nanny_normalize_tags (gtk_editable_get_text (GTK_EDITABLE (self->annotation_tags_row)));

    db = nanny_db_open (self->meta_mount_root, TRUE, &error);
    if (db != NULL &&
        sqlite3_prepare_v2 (db,
                            "INSERT INTO annotations(relpath, note, tags, updated_at, updated_by) VALUES(?1, ?2, ?3, ?4, ?5)"
                            " ON CONFLICT(relpath) DO UPDATE SET note=excluded.note, tags=excluded.tags,"
                            " updated_at=excluded.updated_at, updated_by=excluded.updated_by",
                            -1, &stmt, NULL) == SQLITE_OK)
    {
        sqlite3_bind_text (stmt, 1, self->meta_relpath, -1, SQLITE_STATIC);
        sqlite3_bind_text (stmt, 2, note, -1, SQLITE_STATIC);
        sqlite3_bind_text (stmt, 3, tags, -1, SQLITE_STATIC);
        sqlite3_bind_int64 (stmt, 4, (sqlite3_int64) (g_get_real_time () / G_USEC_PER_SEC));
        sqlite3_bind_text (stmt, 5, g_get_user_name (), -1, SQLITE_STATIC);
        if (sqlite3_step (stmt) != SQLITE_DONE)
        {
            g_set_error (&error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", sqlite3_errmsg (db));
        }
        sqlite3_finalize (stmt);
    }
    else if (db != NULL && error == NULL)
    {
        g_set_error (&error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", sqlite3_errmsg (db));
    }
    sqlite3_close (db);

    if (error != NULL)
    {
        g_autofree char *msg = g_strdup_printf (_("Could not save annotation: %s"), error->message);
        toast = adw_toast_new (msg);
    }
    else
    {
        gtk_editable_set_text (GTK_EDITABLE (self->annotation_tags_row), tags);
        adw_action_row_set_subtitle (ADW_ACTION_ROW (self->annotations_row),
                                     *tags != '\0' ? tags : (*note != '\0' ? note : _("None")));
        toast = adw_toast_new (_("Annotation saved on this volume"));
    }
    adw_toast_overlay_add_toast (self->toast_overlay, g_steal_pointer (&toast));
}

/* ---- Versions from ZFS snapshots ---- */

typedef struct
{
    char *snap;         /* newest snapshot of the group */
    char *oldest_snap;
    char *path;         /* item inside the newest snapshot */
    gint64 creation;
    gint64 mtime;
    goffset size;
    gboolean is_dir;
    guint count;
    gboolean same_as_current;
} NannyVersion;

static void
nanny_version_free (gpointer data)
{
    NannyVersion *v = data;

    g_free (v->snap);
    g_free (v->oldest_snap);
    g_free (v->path);
    g_free (v);
}

typedef struct
{
    char *root;
    char *relpath;
    char *item_path;
    char *dataset;
} NannyVersionsJob;

static void
nanny_versions_job_free (gpointer data)
{
    NannyVersionsJob *j = data;

    g_free (j->root);
    g_free (j->relpath);
    g_free (j->item_path);
    g_free (j->dataset);
    g_free (j);
}

typedef struct
{
    char *name;
    gint64 creation;
} NannySnap;

static gint
nanny_snap_cmp (gconstpointer a,
                gconstpointer b)
{
    const NannySnap *x = *(NannySnap * const *) a, *y = *(NannySnap * const *) b;

    if (x->creation != y->creation)
    {
        return x->creation < y->creation ? -1 : 1;
    }
    return g_strcmp0 (x->name, y->name);
}

static void
nanny_snap_free (gpointer data)
{
    NannySnap *s = data;

    g_free (s->name);
    g_free (s);
}

static void
nanny_versions_thread (GTask        *task,
                       gpointer      source,
                       gpointer      task_data,
                       GCancellable *cancellable)
{
    NannyVersionsJob *j = task_data;
    g_autofree char *snapdir = g_build_filename (j->root, ".zfs", "snapshot", NULL);
    g_autoptr (GPtrArray) snaps = g_ptr_array_new_with_free_func (nanny_snap_free);
    g_autoptr (GHashTable) creation = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray *versions = g_ptr_array_new_with_free_func (nanny_version_free);
    g_autoptr (GDir) dir = NULL;
    g_autofree char *zfs = g_find_program_in_path ("zfs");
    struct stat cur;
    gboolean have_cur = lstat (j->item_path, &cur) == 0;
    const char *name;
    NannyVersion *group = NULL;

    /* Creation order from "zfs list -p" when available; else name order. */
    if (zfs != NULL && j->dataset != NULL)
    {
        g_autofree char *out = NULL;
        const char *argv[] = { zfs, "list", "-H", "-p", "-t", "snapshot", "-d", "1", "-o", "name,creation", j->dataset, NULL };

        if (g_spawn_sync (NULL, (char **) argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, NULL, NULL) && out)
        {
            g_auto (GStrv) lines = g_strsplit (out, "\n", -1);

            for (guint i = 0; lines[i] != NULL; i++)
            {
                g_auto (GStrv) cols = g_strsplit (lines[i], "\t", 2);
                const char *at = cols[0] ? strchr (cols[0], '@') : NULL;

                if (at != NULL && cols[1] != NULL)
                {
                    g_hash_table_replace (creation, g_strdup (at + 1), (gpointer) (gintptr) g_ascii_strtoll (cols[1], NULL, 10));
                }
            }
        }
    }

    dir = g_dir_open (snapdir, 0, NULL);
    while (dir != NULL && (name = g_dir_read_name (dir)) != NULL)
    {
        NannySnap *s = g_new0 (NannySnap, 1);

        s->name = g_strdup (name);
        s->creation = (gint64) (gintptr) g_hash_table_lookup (creation, name);
        g_ptr_array_add (snaps, s);
    }
    g_ptr_array_sort (snaps, nanny_snap_cmp);

    /* Oldest to newest; consecutive snapshots with the same mtime+size+type
     * are one version. */
    for (guint i = 0; i < snaps->len; i++)
    {
        NannySnap *s = g_ptr_array_index (snaps, i);
        g_autofree char *p = strcmp (j->relpath, ".") == 0 ? g_build_filename (snapdir, s->name, NULL)
                                                           : g_build_filename (snapdir, s->name, j->relpath, NULL);
        struct stat st;

        if (g_cancellable_is_cancelled (cancellable))
        {
            break;
        }
        if (lstat (p, &st) != 0)
        {
            group = NULL;
            continue;
        }
        if (group != NULL && group->mtime == st.st_mtime && group->size == st.st_size &&
            group->is_dir == S_ISDIR (st.st_mode))
        {
            g_free (group->snap);
            g_free (group->path);
            group->snap = g_strdup (s->name);
            group->path = g_steal_pointer (&p);
            group->creation = s->creation;
            group->count++;
            continue;
        }
        group = g_new0 (NannyVersion, 1);
        group->snap = g_strdup (s->name);
        group->oldest_snap = g_strdup (s->name);
        group->path = g_steal_pointer (&p);
        group->creation = s->creation;
        group->mtime = st.st_mtime;
        group->size = st.st_size;
        group->is_dir = S_ISDIR (st.st_mode);
        group->count = 1;
        group->same_as_current = have_cur && cur.st_mtime == st.st_mtime &&
                                 (S_ISDIR (st.st_mode) || cur.st_size == st.st_size);
        g_ptr_array_add (versions, group);
    }
    g_task_return_pointer (task, versions, (GDestroyNotify) g_ptr_array_unref);
}

typedef struct
{
    NautilusPropertiesWidget *self;
    char *src;
    char *item_path;
    char *snap;
    gboolean is_dir;
} NannyVersionAction;

static void
nanny_version_action_free (gpointer data)
{
    NannyVersionAction *a = data;

    g_free (a->src);
    g_free (a->item_path);
    g_free (a->snap);
    g_free (a);
}

static void
nanny_version_open (GtkButton *button,
                    gpointer   user_data)
{
    NannyVersionAction *a = g_object_get_data (G_OBJECT (button), "nanny-version");
    g_autoptr (GFile) location = NULL;

    if (a == NULL)
    {
        return;
    }
    location = g_file_new_for_path (a->src);
    if (a->is_dir)
    {
        nautilus_application_open_location (NAUTILUS_APPLICATION (g_application_get_default ()),
                                            location, NULL, NULL);
    }
    else
    {
        g_autofree char *uri = g_file_get_uri (location);

        g_app_info_launch_default_for_uri_async (uri, NULL, NULL, NULL, NULL);
    }
}

static void
nanny_restore_done (GObject      *source,
                    GAsyncResult *result,
                    gpointer      user_data)
{
    g_autoptr (NautilusPropertiesWidget) self = user_data;
    g_autoptr (GError) error = NULL;
    g_autoptr (AdwToast) toast = NULL;
    const char *dest = g_object_get_data (source, "nanny-dest");
    g_autofree char *base = g_path_get_basename (dest);

    if (!g_subprocess_wait_check_finish (G_SUBPROCESS (source), result, &error))
    {
        g_autofree char *msg = g_strdup_printf (_("Restore failed: %s"), error->message);
        toast = adw_toast_new (msg);
    }
    else
    {
        g_autofree char *msg = g_strdup_printf (_("Restored a copy as “%s”"), base);
        toast = adw_toast_new (msg);
    }
    adw_toast_overlay_add_toast (self->toast_overlay, g_steal_pointer (&toast));
}

static void
nanny_version_restore (GtkButton *button,
                       gpointer   user_data)
{
    NannyVersionAction *a = g_object_get_data (G_OBJECT (button), "nanny-version");
    NautilusPropertiesWidget *self;
    g_autofree char *parent = NULL;
    g_autofree char *base = NULL;
    g_autofree char *stem = NULL;
    const char *ext = "";
    char *dest = NULL;
    GSubprocess *proc;
    g_autoptr (GError) error = NULL;

    if (a == NULL)
    {
        return;
    }
    self = NAUTILUS_PROPERTIES_WIDGET (gtk_widget_get_ancestor (GTK_WIDGET (button), NAUTILUS_TYPE_PROPERTIES_WIDGET));
    parent = g_path_get_dirname (a->item_path);
    base = g_path_get_basename (a->item_path);
    if (!a->is_dir)
    {
        const char *dot = strrchr (base, '.');

        if (dot != NULL && dot != base)
        {
            ext = dot;
        }
    }
    stem = g_strndup (base, strlen (base) - strlen (ext));
    for (guint n = 1; n < 1000; n++)
    {
        g_autofree char *candidate = n == 1 ? g_strdup_printf ("%s (from %s)%s", stem, a->snap, ext)
                                            : g_strdup_printf ("%s (from %s %u)%s", stem, a->snap, n, ext);

        dest = g_build_filename (parent, candidate, NULL);
        if (!g_file_test (dest, G_FILE_TEST_EXISTS))
        {
            break;
        }
        g_clear_pointer (&dest, g_free);
    }
    if (dest == NULL || self == NULL)
    {
        g_free (dest);
        return;
    }
    /* cp -a keeps times/modes/xattrs; reflink=auto uses ZFS block cloning when available. */
    proc = g_subprocess_new (G_SUBPROCESS_FLAGS_STDERR_SILENCE, &error,
                             "cp", "-a", "--reflink=auto", "--", a->src, dest, NULL);
    if (proc == NULL)
    {
        g_autoptr (AdwToast) toast = adw_toast_new (error->message);

        adw_toast_overlay_add_toast (self->toast_overlay, g_steal_pointer (&toast));
        g_free (dest);
        return;
    }
    g_object_set_data_full (G_OBJECT (proc), "nanny-dest", dest, g_free);
    g_subprocess_wait_check_async (proc, NULL, nanny_restore_done, g_object_ref (self));
    g_object_unref (proc);
}

static void
nanny_versions_done (GObject      *source,
                     GAsyncResult *result,
                     gpointer      user_data)
{
    g_autoptr (NautilusPropertiesWidget) self = user_data;
    g_autoptr (GPtrArray) versions = g_task_propagate_pointer (G_TASK (result), NULL);
    NannyVersionsJob *j = g_task_get_task_data (G_TASK (result));
    guint shown = 0;
    g_autofree char *subtitle = NULL;

    if (versions == NULL || g_cancellable_is_cancelled (self->versions_cancellable))
    {
        return;
    }
    if (versions->len == 0)
    {
        GtkWidget *row = adw_action_row_new ();

        adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("No snapshot versions"));
        adw_action_row_set_subtitle (ADW_ACTION_ROW (row), _("This item is not in any ZFS snapshot of its dataset yet."));
        gtk_widget_add_css_class (row, "dim-label");
        adw_preferences_group_add (self->versions_group, row);
        adw_action_row_set_subtitle (ADW_ACTION_ROW (self->versions_row), _("Not in any snapshot"));
        return;
    }

    for (gint i = (gint) versions->len - 1; i >= 0 && shown < 100; i--, shown++)
    {
        NannyVersion *v = g_ptr_array_index (versions, i);
        GtkWidget *row = adw_action_row_new ();
        GtkWidget *open_button, *restore_button;
        g_autofree char *title = v->count > 1 ? g_strdup_printf ("%s … %s", v->oldest_snap, v->snap) : g_strdup (v->snap);
        g_autofree char *when = nanny_format_epoch ((guint64) v->mtime);
        g_autofree char *size = v->is_dir ? NULL : g_format_size (v->size);
        g_autofree char *in = g_strdup_printf (ngettext ("in %u snapshot", "in %u snapshots", v->count), v->count);
        g_autofree char *size_part = size ? g_strconcat (" · ", size, NULL) : g_strdup ("");
        g_autofree char *sub = g_strdup_printf ("%s%s%s · %s%s", _("Modified "), when,
                                                size_part, in,
                                                v->same_as_current ? _(" · same as current") : "");
        NannyVersionAction *a;

        adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
        adw_action_row_set_subtitle (ADW_ACTION_ROW (row), sub);
        adw_action_row_set_subtitle_lines (ADW_ACTION_ROW (row), 2);
        gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), FALSE);

        open_button = gtk_button_new_from_icon_name ("document-open-symbolic");
        gtk_widget_set_tooltip_text (open_button, _("Open this version"));
        gtk_widget_set_valign (open_button, GTK_ALIGN_CENTER);
        gtk_widget_add_css_class (open_button, "flat");
        restore_button = gtk_button_new_from_icon_name ("edit-undo-symbolic");
        gtk_widget_set_tooltip_text (restore_button, _("Restore a copy next to the original"));
        gtk_widget_set_valign (restore_button, GTK_ALIGN_CENTER);
        gtk_widget_add_css_class (restore_button, "flat");

        a = g_new0 (NannyVersionAction, 1);
        a->src = g_strdup (v->path);
        a->item_path = g_strdup (j->item_path);
        a->snap = g_strdup (v->snap);
        a->is_dir = v->is_dir;
        g_object_set_data_full (G_OBJECT (open_button), "nanny-version", a, nanny_version_action_free);
        a = g_new0 (NannyVersionAction, 1);
        a->src = g_strdup (v->path);
        a->item_path = g_strdup (j->item_path);
        a->snap = g_strdup (v->snap);
        a->is_dir = v->is_dir;
        g_object_set_data_full (G_OBJECT (restore_button), "nanny-version", a, nanny_version_action_free);
        g_signal_connect (open_button, "clicked", G_CALLBACK (nanny_version_open), NULL);
        g_signal_connect (restore_button, "clicked", G_CALLBACK (nanny_version_restore), NULL);
        adw_action_row_add_suffix (ADW_ACTION_ROW (row), open_button);
        adw_action_row_add_suffix (ADW_ACTION_ROW (row), restore_button);
        adw_preferences_group_add (self->versions_group, row);
    }
    subtitle = g_strdup_printf (ngettext ("%u version", "%u versions", versions->len), versions->len);
    adw_action_row_set_subtitle (ADW_ACTION_ROW (self->versions_row), subtitle);
    adw_preferences_group_set_description (self->versions_group,
                                           _("Distinct versions found in ZFS snapshots, newest first. Snapshots where the item "
                                             "did not change are grouped. Restore makes a copy beside the original."));
}

/* Single local item: cached stats (folders), annotations, ZFS snapshot versions. */
static void
setup_nanny_pages (NautilusPropertiesWidget *self)
{
    NautilusFile *file;
    g_autoptr (GFile) location = NULL;
    g_autofree char *path = NULL;
    g_autofree char *real_path = NULL;
    const char *rel;
    struct statfs sf;
    g_autofree char *snapdir = NULL;

    if (self->files == NULL || self->files->next != NULL)
    {
        return;
    }
    file = NAUTILUS_FILE (self->files->data);
    location = nautilus_file_get_location (file);
    if (!g_file_is_native (location) || (path = g_file_get_path (location)) == NULL ||
        nautilus_file_is_in_trash (file))
    {
        return;
    }
    real_path = realpath (path, NULL);
    if (real_path == NULL)
    {
        return;
    }
    if (nautilus_file_is_directory (file))
    {
        setup_nanny_stats (self, real_path);
    }

    self->meta_mount_root = nanny_mount_root (real_path);
    rel = self->meta_mount_root ? nanny_relpath (self->meta_mount_root, real_path) : NULL;
    if (rel == NULL)
    {
        return;
    }
    self->meta_relpath = g_strdup (rel);
    self->meta_item_path = g_strdup (real_path);
    setup_annotations (self);

    snapdir = g_build_filename (self->meta_mount_root, ".zfs", "snapshot", NULL);
    if (statfs (self->meta_mount_root, &sf) == 0 && (unsigned long) sf.f_type == NANNY_ZFS_MAGIC &&
        g_file_test (snapdir, G_FILE_TEST_IS_DIR))
    {
        g_autoptr (GTask) task = NULL;
        g_autoptr (GUnixMountEntry) entry = g_unix_mount_entry_for (real_path, NULL);
        NannyVersionsJob *j = g_new0 (NannyVersionsJob, 1);

        j->root = g_strdup (self->meta_mount_root);
        j->relpath = g_strdup (rel);
        j->item_path = g_strdup (real_path);
        j->dataset = entry ? g_strdup (g_unix_mount_entry_get_device_path (entry)) : NULL;
        gtk_widget_set_visible (self->versions_row, TRUE);
        adw_action_row_set_subtitle (ADW_ACTION_ROW (self->versions_row), _("Looking in snapshots…"));
        self->versions_cancellable = g_cancellable_new ();
        task = g_task_new (NULL, self->versions_cancellable, nanny_versions_done, g_object_ref (self));
        g_task_set_task_data (task, j, nanny_versions_job_free);
        g_task_run_in_thread (task, nanny_versions_thread);
    }
}

/* Shows the ZFS row and starts an async "zfs get" only for a single local item
 * whose backing mount is ZFS and when the zfs binary is available. */
static void
setup_zfs_page (NautilusPropertiesWidget *self)
{
    NautilusFile *file;
    g_autoptr (GFile) location = NULL;
    g_autofree char *path = NULL;
    g_autofree char *real_path = NULL;
    g_autoptr (GUnixMountEntry) mount_entry = NULL;
    g_autofree char *zfs_binary = NULL;
    const char *dataset;
    const char *mount_path;
    g_autofree char *scope = NULL;
    g_autoptr (GError) error = NULL;

    if (self->files == NULL || self->files->next != NULL)
    {
        return;
    }

    file = NAUTILUS_FILE (self->files->data);
    location = nautilus_file_get_location (file);
    path = g_file_get_path (location);
    if (path == NULL)
    {
        return;
    }

    real_path = realpath (path, NULL);
    mount_entry = g_unix_mount_entry_for (real_path != NULL ? real_path : path, NULL);
    if (mount_entry == NULL ||
        g_strcmp0 (g_unix_mount_entry_get_fs_type (mount_entry), "zfs") != 0)
    {
        return;
    }

    zfs_binary = g_find_program_in_path ("zfs");
    if (zfs_binary == NULL)
    {
        return;
    }

    dataset = g_unix_mount_entry_get_device_path (mount_entry);
    mount_path = g_unix_mount_entry_get_mount_path (mount_entry);
    if (dataset == NULL || mount_path == NULL)
    {
        return;
    }

    adw_action_row_set_subtitle (ADW_ACTION_ROW (self->zfs_dataset_row), dataset);
    adw_action_row_set_subtitle (ADW_ACTION_ROW (self->zfs_mountpoint_row), mount_path);

    self->zfs_mount_path = g_strdup (mount_path);
    self->zfs_item_path = g_strdup (real_path != NULL ? real_path : path);
    self->zfs_snap_cancellable = g_cancellable_new ();
    self->zfs_snap_process = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                              G_SUBPROCESS_FLAGS_STDERR_PIPE,
                                              NULL,
                                              zfs_binary, "list", "-H", "-t", "snapshot",
                                              "-o", "name,creation,used", "-S", "creation",
                                              dataset,
                                              NULL);
    if (self->zfs_snap_process != NULL)
    {
        g_subprocess_communicate_utf8_async (self->zfs_snap_process, NULL, self->zfs_snap_cancellable,
                                            zfs_snapshots_done_cb, g_object_ref (self));
    }

    if (g_strcmp0 (real_path != NULL ? real_path : path, mount_path) == 0)
    {
        scope = g_strdup (_("Dataset mountpoint"));
    }
    else
    {
        scope = g_strdup_printf (_("Subfolder of %s — properties apply to the whole dataset"),
                                 mount_path);
    }
    adw_action_row_set_subtitle (ADW_ACTION_ROW (self->zfs_scope_row), scope);
    adw_action_row_set_subtitle (ADW_ACTION_ROW (self->zfs_navigation_row), dataset);
    gtk_widget_set_visible (self->zfs_navigation_row, TRUE);

    self->zfs_cancellable = g_cancellable_new ();
    self->zfs_process = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                         G_SUBPROCESS_FLAGS_STDERR_PIPE,
                                         &error,
                                         zfs_binary, "get", "-H",
                                         "-o", "property,value,source",
                                         "compression,compressratio,recordsize,atime,dedup,encryption,quota,refquota,used,referenced,logicalreferenced,available,mountpoint,snapdir",
                                         dataset,
                                         NULL);
    if (self->zfs_process == NULL)
    {
        adw_action_row_set_subtitle (ADW_ACTION_ROW (self->zfs_navigation_row), error->message);
        zfs_deferred_count_fallback (self);
        return;
    }

    g_subprocess_communicate_utf8_async (self->zfs_process, NULL, self->zfs_cancellable,
                                        zfs_get_done_cb, g_object_ref (self));
}

/* ---- Folder background (Ammonite) -------------------------------------- */

static gboolean
should_show_folder_background (NautilusPropertiesWidget *self)
{
    return self->files != NULL && self->files->next == NULL &&
           nautilus_file_is_directory (NAUTILUS_FILE (self->files->data)) &&
           should_show_emblems (self);
}

static void
open_folder_background (NautilusPropertiesWidget *self,
                        GtkWidget                *row)
{
    if (should_show_folder_background (self))
    {
        nautilus_folder_background_dialog_present (NAUTILUS_FILE (self->files->data),
                                                   GTK_WIDGET (self));
    }
}

static void
navigate_emblems_page (NautilusPropertiesWidget *self,
                       GParamSpec               *params,
                       GtkWidget                *widget)
{
    adw_navigation_view_push_by_tag (self->nav_view, "emblems");
}

static void
navigate_permissions_page (NautilusPropertiesWidget *self,
                           GParamSpec               *params,
                           GtkWidget                *widget)
{
    adw_navigation_view_push_by_tag (self->nav_view, "permissions");
}

static NautilusIconInfo *
get_image_for_properties_widget (NautilusPropertiesWidget *self,
                                 gboolean                 *is_stacked)
{
    /* Show a limited number of icons */
    const uint max_icons = 5;

    gint scale = gtk_widget_get_scale_factor (GTK_WIDGET (self));
    NautilusFileIconFlags flags = NAUTILUS_FILE_ICON_FLAGS_USE_THUMBNAILS |
                                  NAUTILUS_FILE_ICON_FLAGS_USE_MOUNT_ICON;
    guint size = NAUTILUS_GRID_ICON_SIZE_MEDIUM;
    g_autolist (NautilusIconInfo) shown_icons = NULL;

    for (NautilusFileList *l = self->files; l != NULL; l = l->next)
    {
        NautilusFile *file = l->data;
        g_autoptr (NautilusIconInfo) info = nautilus_file_get_icon (file, size, scale, flags);

        if (g_list_find (shown_icons, info) == NULL)
        {
            shown_icons = g_list_append (shown_icons, g_steal_pointer (&info));

            if (g_list_length (shown_icons) >= max_icons)
            {
                break;
            }
        }
    }

    if (g_list_length (shown_icons) == 1)
    {
        return g_steal_pointer (&shown_icons->data);
    }
    else
    {
        g_autoqueue (GdkPaintable) icons = g_queue_new ();

        for (GList *l = shown_icons; l != NULL; l = l->next)
        {
            NautilusIconInfo *info = l->data;

            g_queue_push_tail (icons, nautilus_icon_info_get_paintable (info));
        }

        GdkPaintable *stacked_icons = nautilus_ui_draw_stacked_icons (icons, size);

        *is_stacked = TRUE;
        return nautilus_icon_info_new_for_paintable (stacked_icons);
    }
}


static void
update_properties_widget_icon (NautilusPropertiesWidget *self)
{
    gint pixel_size;
    gboolean is_stacked = FALSE;
    g_autoptr (NautilusIconInfo) icon_info = get_image_for_properties_widget (self, &is_stacked);
    g_autoptr (GdkPaintable) paintable = nautilus_icon_info_get_paintable (icon_info);
    const char *name = nautilus_icon_info_get_used_name (icon_info);

    if (name != NULL || is_stacked)
    {
        gtk_widget_remove_css_class (self->icon_image, "thumbnail");
    }
    else
    {
        gtk_widget_add_css_class (self->icon_image, "thumbnail");
    }

    pixel_size = MAX (gdk_paintable_get_intrinsic_height (paintable),
                      gdk_paintable_get_intrinsic_width (paintable));

    gtk_image_set_from_paintable (GTK_IMAGE (self->icon_image), paintable);
    gtk_image_set_pixel_size (GTK_IMAGE (self->icon_image), pixel_size);
}

/* utility to test if a uri refers to a local image */
static gboolean
uri_is_local_image (const char *uri)
{
    g_autoptr (GdkPixbuf) pixbuf = NULL;
    g_autofree char *image_path = NULL;

    image_path = g_filename_from_uri (uri, NULL, NULL);
    if (image_path == NULL)
    {
        return FALSE;
    }

    pixbuf = gdk_pixbuf_new_from_file (image_path, NULL);

    if (pixbuf == NULL)
    {
        return FALSE;
    }

    return TRUE;
}

static void
on_undo_icon_reset (NautilusPropertiesWidget *self)
{
    NautilusFile *file = get_file (self);

    if (file != NULL && !nautilus_file_is_gone (file))
    {
        nautilus_file_set_metadata (file, NAUTILUS_METADATA_KEY_CUSTOM_ICON,
                                    NULL, self->custom_icon_for_undo);
    }

    g_clear_pointer (&self->custom_icon_for_undo, g_free);
}

static void
reset_icon (NautilusPropertiesWidget *self)
{
    NautilusFile *file = get_file (self);

    if (file != NULL && !nautilus_file_is_gone (file))
    {
        g_set_str (&self->custom_icon_for_undo,
                   nautilus_file_get_metadata (file, NAUTILUS_METADATA_KEY_CUSTOM_ICON, NULL));

        nautilus_file_set_metadata (file,
                                    NAUTILUS_METADATA_KEY_CUSTOM_ICON,
                                    NULL, NULL);
    }

    gtk_widget_set_visible (self->reset_icon_button, FALSE);

    g_autoptr (AdwToast) toast = adw_toast_new (_("Custom icon removed"));
    adw_toast_set_button_label (toast, _("_Undo"));
    g_signal_connect_swapped (toast, "button-clicked", G_CALLBACK (on_undo_icon_reset), self);
    adw_toast_overlay_add_toast (self->toast_overlay, g_steal_pointer (&toast));
}

static void
nautilus_properties_widget_drag_drop_cb (GtkDropTarget *target,
                                         const GValue  *value,
                                         gdouble        x,
                                         gdouble        y,
                                         gpointer       user_data)
{
    NautilusPropertiesWidget *self = user_data;
    GtkImage *image = GTK_IMAGE (self->icon_image);
    GtkWindow *window;

    window = GTK_WINDOW (gtk_widget_get_root (GTK_WIDGET (image)));

    if (!G_VALUE_HOLDS (value, GDK_TYPE_FILE_LIST))
    {
        return;
    }

    GSList *file_list = g_value_get_boxed (value);

    if (file_list == NULL)
    {
        return;
    }

    gboolean exactly_one = file_list != NULL && g_slist_next (file_list) == NULL;

    if (!exactly_one)
    {
        nautilus_show_ok_dialog (_("You cannot assign more than one custom icon at a time!"),
                                 _("Please drop just one image to set a custom icon."),
                                 GTK_WIDGET (window));
    }
    else
    {
        g_autofree gchar *uri = g_file_get_uri (file_list->data);

        if (uri_is_local_image (uri))
        {
            set_icon (self, uri);
        }
        else
        {
            if (!g_file_is_native (file_list->data))
            {
                nautilus_show_ok_dialog (_("The file that you dropped is not local."),
                                         _("You can only use local images as custom icons."),
                                         GTK_WIDGET (window));
            }
            else
            {
                nautilus_show_ok_dialog (_("The file that you dropped is not an image."),
                                         _("You can only use local images as custom icons."),
                                         GTK_WIDGET (window));
            }
        }
    }
}

static void
star_clicked (NautilusPropertiesWidget *self)
{
    NautilusTagManager *tag_manager = nautilus_tag_manager_get ();
    NautilusFile *file = get_file (self);
    g_autofree gchar *uri = nautilus_file_get_uri (file);

    if (nautilus_tag_manager_file_is_starred (tag_manager, uri))
    {
        nautilus_tag_manager_unstar_files (tag_manager, G_OBJECT (self),
                                           &(GList){ .data = file },
                                           (GAsyncReadyCallback) nautilus_tag_manager_announce_unstarred_cb,
                                           self,
                                           NULL);
        gtk_widget_remove_css_class (self->star_button, "starred");
    }
    else
    {
        nautilus_tag_manager_star_files (
            tag_manager, G_OBJECT (self),
            &(GList){ .data = file },
            (GAsyncReadyCallback) nautilus_tag_manager_announce_starred_cb,
            self,
            NULL);
        gtk_widget_add_css_class (self->star_button, "starred");
    }
    gtk_widget_add_css_class (self->star_button, "interacted");
}

static void
update_star (NautilusPropertiesWidget *self,
             NautilusTagManager       *tag_manager)
{
    gboolean is_starred;
    g_autofree gchar *file_uri = NULL;

    file_uri = nautilus_file_get_uri (get_file (self));
    is_starred = nautilus_tag_manager_file_is_starred (tag_manager, file_uri);

    gtk_button_set_icon_name (GTK_BUTTON (self->star_button),
                              is_starred ? "starred-symbolic" : "non-starred-symbolic");
    gtk_widget_set_tooltip_text (self->star_button, is_starred ? _("Unstar") : C_("Verb", "Star"));
}

static void
on_starred_changed (NautilusTagManager *tag_manager,
                    GList              *changed_files,
                    gpointer            user_data)
{
    NautilusPropertiesWidget *self = user_data;
    NautilusFile *file = get_file (self);

    if (g_list_find (changed_files, file))
    {
        update_star (self, tag_manager);
    }
}

static void
setup_star_button (NautilusPropertiesWidget *self)
{
    NautilusTagManager *tag_manager = nautilus_tag_manager_get ();
    NautilusFile *file = get_file (self);
    g_autoptr (GFile) parent_location = nautilus_file_get_parent_location (file);

    if (parent_location == NULL)
    {
        return;
    }

    if (nautilus_tag_manager_can_star_contents (tag_manager, parent_location))
    {
        gtk_widget_set_visible (self->star_button, TRUE);
        update_star (self, tag_manager);
        g_signal_connect_object (tag_manager, "starred-changed",
                                 G_CALLBACK (on_starred_changed), self, 0);
    }
}

static void
update_image_widget (NautilusPropertiesWidget *self)
{
    gboolean show_select = FALSE;
    gboolean show_reset = FALSE;

    update_properties_widget_icon (self);

    if (!is_multi_file_window (self) && !is_volume_properties (self))
    {
        NautilusFile *file = get_file (self);

        if (file != NULL &&
            !nautilus_file_is_gone (file) &&
            !is_root_directory (file) &&
            !nautilus_file_is_in_trash (file))
        {
            const gchar *image_path = nautilus_file_get_metadata (file,
                                                                  NAUTILUS_METADATA_KEY_CUSTOM_ICON,
                                                                  NULL);

            show_select = nautilus_file_is_directory (file);
            show_reset = (image_path != NULL);
        }
    }

    if (!show_select && !show_reset)
    {
        gtk_stack_set_visible_child (self->icon_stack, self->icon_image);
    }
    else
    {
        gtk_stack_set_visible_child (self->icon_stack, self->icon_overlay);

        gtk_widget_set_visible (self->select_icon_button, show_select);
        gtk_widget_set_visible (self->reset_icon_button, show_reset);
    }
}

static void
setup_image_widget (NautilusPropertiesWidget *self)
{
    /* prepare the image to receive dropped objects to assign custom images */
    GtkDropTarget *target = gtk_drop_target_new (GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    gtk_widget_add_controller (self->icon_overlay, GTK_EVENT_CONTROLLER (target));
    g_signal_connect (target, "drop",
                      G_CALLBACK (nautilus_properties_widget_drag_drop_cb), self);
}

static void
update_name_field (NautilusPropertiesWidget *self)
{
    /* Upper limit on how many names to show, above this use a generic fallback */
    const guint max_listed_items = 5;
    guint number_of_files = g_list_length (self->files);

    if (number_of_files > max_listed_items)
    {
        g_autofree char *item_str = g_strdup_printf (ngettext ("%d Selected Item",
                                                               "%d Selected Items",
                                                               number_of_files),
                                                     number_of_files);

        gtk_label_set_text (self->name_value_label, item_str);
    }
    else if (number_of_files > 1)
    {
        g_autoptr (GString) name_str = g_string_new ("");
        guint file_counter = 0;

        for (NautilusFileList *l = self->files; l != NULL; l = l->next)
        {
            NautilusFile *file = NAUTILUS_FILE (l->data);

            if (!nautilus_file_is_gone (file))
            {
                file_counter += 1;
                if (file_counter > 1)
                {
                    g_string_append (name_str, ", ");
                }

                g_string_append (name_str, nautilus_file_get_display_name (file));
            }
        }

        gtk_label_set_text (self->name_value_label, name_str->str);
    }
    else if (is_root_directory (get_file (self)))
    {
        g_autofree gchar *os_name = g_get_os_info (G_OS_INFO_KEY_NAME);

        gtk_label_set_text (self->name_value_label,
                            (os_name != NULL) ? os_name : _("Operating System"));
    }
    else
    {
        gtk_label_set_text (self->name_value_label,
                            nautilus_file_get_display_name (get_file (self)));
    }

    /* We wish the label to be selectable, but not selected by default. */
    gtk_label_select_region (self->name_value_label, -1, -1);
}

/**
 * Returns the attribute value if all files in file_list have identical
 * attributes, "unknown" if no files exist and NULL otherwise.
 */
static char *
file_list_get_string_attribute (GList      *file_list,
                                const char *attribute_name)
{
    g_autofree char *first_attr = NULL;

    for (GList *l = file_list; l != NULL; l = l->next)
    {
        NautilusFile *file = NAUTILUS_FILE (l->data);

        if (nautilus_file_is_gone (file))
        {
            continue;
        }

        if (first_attr == NULL)
        {
            first_attr = nautilus_file_get_string_attribute_with_default (file, attribute_name);
        }
        else
        {
            g_autofree char *attr = NULL;
            attr = nautilus_file_get_string_attribute_with_default (file, attribute_name);
            if (!g_str_equal (attr, first_attr))
            {
                /* Not all files have the same value for attribute_name. */
                return NULL;
            }
        }
    }

    if (first_attr != NULL)
    {
        return g_steal_pointer (&first_attr);
    }
    else
    {
        return g_strdup (_("unknown"));
    }
}

static GtkWidget *
create_extension_group_row (NautilusPropertiesItem   *item,
                            NautilusPropertiesWidget *self)
{
    GtkWidget *row = adw_action_row_new ();

    adw_action_row_set_subtitle_selectable (ADW_ACTION_ROW (row), TRUE);
    gtk_widget_add_css_class (row, "property");
    adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);

    g_object_bind_property (item, "name", row, "title", G_BINDING_SYNC_CREATE);
    g_object_bind_property (item, "value", row, "subtitle", G_BINDING_SYNC_CREATE);

    return row;
}

static void
navigate_extension_model_page (AdwPreferencesRow *row,
                               gpointer           user_data)
{
    NautilusPropertiesWidget *self = NAUTILUS_PROPERTIES_WIDGET (user_data);
    GListModel *list_model = g_object_get_data (G_OBJECT (row), "nautilus-extension-properties-model");
    AdwNavigationPage *page;

    gtk_list_box_bind_model (self->extension_list_box,
                             list_model,
                             (GtkListBoxCreateWidgetFunc) create_extension_group_row,
                             self,
                             NULL);

    page = adw_navigation_view_find_page (ADW_NAVIGATION_VIEW (self->nav_view), "extension");
    adw_navigation_page_set_title (page, adw_preferences_row_get_title (row));
    adw_navigation_view_push (self->nav_view, page);
}

static GtkWidget *
add_extension_model_page (NautilusPropertiesModel  *model,
                          NautilusPropertiesWidget *self)
{
    GListModel *list_model = nautilus_properties_model_get_model (model);
    GtkWidget *row;

    row = adw_action_row_new ();
    g_object_bind_property (model, "title", row, "title", G_BINDING_SYNC_CREATE);
    gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), TRUE);
    gtk_list_box_row_set_selectable (GTK_LIST_BOX_ROW (row), FALSE);
    adw_action_row_add_suffix (ADW_ACTION_ROW (row),
                               gtk_image_new_from_icon_name ("go-next-symbolic"));
    g_signal_connect (row, "activated",
                      G_CALLBACK (navigate_extension_model_page), self);

    g_object_set_data (G_OBJECT (row), "nautilus-extension-properties-model", list_model);

    return row;
}

static void
remove_from_dialog (NautilusPropertiesWidget *self,
                    NautilusFile             *file)
{
    GList *link = g_list_find (self->files, file);

    g_return_if_fail (link != NULL);

    g_hash_table_remove (self->initial_permissions, file);

    g_signal_handlers_disconnect_by_func (file,
                                          G_CALLBACK (file_changed_callback),
                                          self);
    nautilus_file_monitor_remove (file, &self->files);

    /* Delete list link and release the reference it held. */
    self->files = g_list_delete_link (self->files, link);
    g_object_unref (file);
}

static G_GNUC_UNUSED gboolean
start_spinner_callback (NautilusPropertiesWidget *self)
{
    gtk_widget_set_visible (self->contents_spinner, TRUE);
    self->deep_count_spinner_timeout_id = 0;

    return FALSE;
}

static G_GNUC_UNUSED void
schedule_start_spinner (NautilusPropertiesWidget *self)
{
    if (self->deep_count_spinner_timeout_id == 0)
    {
        self->deep_count_spinner_timeout_id
            = g_timeout_add_seconds (1,
                                     (GSourceFunc) start_spinner_callback,
                                     self);
    }
}

static void
stop_spinner (NautilusPropertiesWidget *self)
{
    gtk_widget_set_visible (self->contents_spinner, FALSE);
    g_clear_handle_id (&self->deep_count_spinner_timeout_id, g_source_remove);
}

static void
stop_deep_count_for_file (NautilusPropertiesWidget *self,
                          NautilusFile             *file)
{
    if (g_list_find (self->deep_count_files, file))
    {
        g_signal_handlers_disconnect_by_func (file,
                                              G_CALLBACK (schedule_directory_contents_update),
                                              self);
        nautilus_file_unref (file);
        self->deep_count_files = g_list_remove (self->deep_count_files, file);
    }
}

static G_GNUC_UNUSED void
start_deep_count_for_file (NautilusFile             *file,
                           NautilusPropertiesWidget *self)
{
    if (!nautilus_file_is_directory (file))
    {
        return;
    }

    if (!g_list_find (self->deep_count_files, file))
    {
        nautilus_file_ref (file);
        self->deep_count_files = g_list_prepend (self->deep_count_files, file);

        nautilus_file_recompute_deep_counts (file);
        if (!self->deep_count_finished)
        {
            g_signal_connect_object (file,
                                     "updated-deep-count-in-progress",
                                     G_CALLBACK (schedule_directory_contents_update),
                                     self, G_CONNECT_SWAPPED);
            schedule_start_spinner (self);
        }
    }
}

static guint32 vfs_perms[3][3] =
{
    {UNIX_PERM_USER_READ, UNIX_PERM_USER_WRITE, UNIX_PERM_USER_EXEC},
    {UNIX_PERM_GROUP_READ, UNIX_PERM_GROUP_WRITE, UNIX_PERM_GROUP_EXEC},
    {UNIX_PERM_OTHER_READ, UNIX_PERM_OTHER_WRITE, UNIX_PERM_OTHER_EXEC},
};

static guint32
permission_to_vfs (PermissionType  type,
                   PermissionValue perm)
{
    guint32 vfs_perm;
    g_assert (type >= 0 && type < 3);

    vfs_perm = 0;
    if (perm & PERMISSION_READ)
    {
        vfs_perm |= vfs_perms[type][0];
    }
    if (perm & PERMISSION_WRITE)
    {
        vfs_perm |= vfs_perms[type][1];
    }
    if (perm & PERMISSION_EXEC)
    {
        vfs_perm |= vfs_perms[type][2];
    }

    return vfs_perm;
}

static PermissionValue
permission_from_vfs (PermissionType type,
                     guint32        vfs_perm)
{
    PermissionValue perm = PERMISSION_NONE;

    g_assert (type >= 0 && type < 3);

    if (vfs_perm & vfs_perms[type][0])
    {
        perm |= PERMISSION_READ;
    }
    if (vfs_perm & vfs_perms[type][1])
    {
        perm |= PERMISSION_WRITE;
    }
    if (vfs_perm & vfs_perms[type][2])
    {
        perm |= PERMISSION_EXEC;
    }

    return perm;
}

static PermissionValue
exec_permission_from_vfs (guint32 vfs_perm)
{
    guint32 perm_user = vfs_perm & UNIX_PERM_USER_EXEC;
    guint32 perm_group = vfs_perm & UNIX_PERM_GROUP_EXEC;
    guint32 perm_other = vfs_perm & UNIX_PERM_OTHER_EXEC;

    if (perm_user && perm_group && perm_other)
    {
        return PERMISSION_EXEC;
    }
    else if (perm_user || perm_group || perm_other)
    {
        return PERMISSION_INCONSISTENT;
    }
    else
    {
        return PERMISSION_NONE;
    }
}

static PermissionsInfo *
get_permissions_info (NautilusPropertiesWidget *self)
{
    PermissionsInfo *p = g_new0 (PermissionsInfo, 1);
    p->widget = self;
    p->can_set_all_folder_permission = TRUE;
    p->can_set_all_file_permission = TRUE;

    for (GList *entry = self->files; entry != NULL; entry = entry->next)
    {
        guint32 vfs_permissions;
        gboolean can_set_permissions;
        NautilusFile *file = NAUTILUS_FILE (entry->data);

        if (nautilus_file_is_gone (file) || !nautilus_file_can_get_permissions (file))
        {
            continue;
        }

        vfs_permissions = nautilus_file_get_permissions (file);
        can_set_permissions = nautilus_file_can_set_permissions (file);

        if (nautilus_file_is_directory (file))
        {
            /* Gather permissions for each type (owner, group, other) */
            for (PermissionType type = PERMISSION_USER; type < NUM_PERMISSION_TYPE; type += 1)
            {
                PermissionValue permissions = permission_from_vfs (type, vfs_permissions)
                                              & (PERMISSION_READ | PERMISSION_WRITE | PERMISSION_EXEC);
                if (!p->has_folders)
                {
                    /* first found folder, initialize with its permissions */
                    p->folder_permissions[type] = permissions;
                }
                else if (permissions != p->folder_permissions[type])
                {
                    p->folder_permissions[type] = PERMISSION_INCONSISTENT;
                }
            }

            p->can_set_all_folder_permission &= can_set_permissions;
            p->has_folders = TRUE;
        }
        else
        {
            PermissionValue exec_permissions = exec_permission_from_vfs (vfs_permissions);

            if (!p->has_files)
            {
                p->file_exec_permissions = exec_permissions;
            }
            else if (exec_permissions != p->file_exec_permissions)
            {
                p->file_exec_permissions = PERMISSION_INCONSISTENT;
            }
            for (PermissionType type = PERMISSION_USER ; type < NUM_PERMISSION_TYPE; type += 1)
            {
                PermissionValue permissions = permission_from_vfs (type, vfs_permissions)
                                              & (PERMISSION_READ | PERMISSION_WRITE);

                if (!p->has_files)
                {
                    /* first found file, initialize with its permissions */
                    p->file_permissions[type] = permissions;
                }
                else if (permissions != p->file_permissions[type])
                {
                    p->file_permissions[type] = PERMISSION_INCONSISTENT;
                }
            }

            p->can_set_all_file_permission &= can_set_permissions;
            p->can_set_any_file_permission |= can_set_permissions;
            p->has_files = TRUE;
        }
    }

    p->is_multi_file_window = is_multi_file_window (self);

    return p;
}

static void
update_permissions_navigation_row (NautilusPropertiesWidget *self,
                                   PermissionsInfo          *permissions_info)
{
    if (!permissions_info->is_multi_file_window)
    {
        uid_t user_id = geteuid ();
        gid_t group_id = getegid ();
        PermissionType permission_type = PERMISSION_OTHER;
        const gchar *text;

        if (user_id == nautilus_file_get_uid (get_file (self)))
        {
            permission_type = PERMISSION_USER;
        }
        else if (group_id == nautilus_file_get_gid (get_file (self)))
        {
            permission_type = PERMISSION_GROUP;
        }

        if (nautilus_file_is_directory (get_file (self)))
        {
            text = permission_value_to_string (permissions_info->folder_permissions[permission_type], TRUE);
        }
        else
        {
            text = permission_value_to_string (permissions_info->file_permissions[permission_type], FALSE);
        }

        gtk_label_set_text (GTK_LABEL (self->permissions_value_label), text);
    }
}

static void
update_extension_list (NautilusPropertiesWidget *self)
{
    if (is_multi_file_window (self))
    {
        g_free (self->mime_type);
        return;
    }

    const char *mime_type = nautilus_file_get_mime_type (get_file (self));

    if (g_set_str (&self->mime_type, mime_type))
    {
        refresh_extension_model_pages (self);
    }
}

static void
properties_widget_update (NautilusPropertiesWidget *self,
                          GList                    *files)
{
    NautilusFile *changed_file;
    gboolean dirty = FALSE;

    if (files == NULL)
    {
        dirty = TRUE;
    }

    for (GList *tmp = files; tmp != NULL; tmp = tmp->next)
    {
        changed_file = NAUTILUS_FILE (tmp->data);

        if (changed_file && nautilus_file_is_gone (changed_file))
        {
            /* Remove the file from the property dialog */
            remove_from_dialog (self, changed_file);
            changed_file = NULL;

            if (self->files == NULL)
            {
                return;
            }
        }
        if (changed_file == NULL ||
            g_list_find (self->files, changed_file))
        {
            dirty = TRUE;
        }
    }

    if (dirty)
    {
        g_autofree PermissionsInfo *permissions_info = get_permissions_info (self);

        update_image_widget (self);
        update_name_field (self);
        update_permissions_navigation_row (self, permissions_info);
        adw_banner_set_revealed (self->owner_permission_banner,
                                 !permissions_info->can_set_all_file_permission ||
                                 !permissions_info->can_set_all_folder_permission);
        update_owner_row (self->owner_row, permissions_info);
        update_group_row (self->group_row, permissions_info);
        update_execution_row (GTK_WIDGET (self->execution_row), permissions_info);
        g_list_foreach (self->permission_rows,
                        (GFunc) update_permission_row,
                        permissions_info);
        g_list_foreach (self->value_labels,
                        (GFunc) value_label_update,
                        self);
        g_list_foreach (self->value_rows,
                        (GFunc) value_row_update,
                        self);
        update_emblems_state (self);
    }

    update_extension_list (self);
}

static gboolean
update_files_callback (gpointer data)
{
    NautilusPropertiesWidget *self;

    self = NAUTILUS_PROPERTIES_WIDGET (data);

    self->update_files_timeout_id = 0;

    properties_widget_update (self, self->changed_files);

    if (self->files == NULL)
    {
        /* Hide properties if no files are left */
        g_signal_emit (self, signals[HIDE], 0);
    }
    else
    {
        nautilus_file_list_free (self->changed_files);
        self->changed_files = NULL;
    }

    return FALSE;
}

static void
schedule_files_update (NautilusPropertiesWidget *self)
{
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    if (self->update_files_timeout_id == 0)
    {
        self->update_files_timeout_id
            = g_timeout_add (FILES_UPDATE_INTERVAL,
                             update_files_callback,
                             self);
    }
}

static void
value_label_update (GtkLabel                 *label,
                    NautilusPropertiesWidget *self)
{
    const char *attr_value_name;
    const char *attr_tooltip_name;
    g_autofree char *attribute_value = NULL;

    g_assert (GTK_IS_LABEL (label));

    attr_value_name = g_object_get_data (G_OBJECT (label),
                                         "file_attribute_value");
    attr_tooltip_name = g_object_get_data (G_OBJECT (label),
                                           "file_attribute_tooltip");

    attribute_value = file_list_get_string_attribute (self->files,
                                                      attr_value_name);

    if (attr_tooltip_name != NULL)
    {
        g_autofree char *attribute_tooltip = file_list_get_string_attribute (self->files,
                                                                             attr_tooltip_name);

        gtk_widget_set_tooltip_text (GTK_WIDGET (label), attribute_tooltip);
    }

    gtk_label_set_text (label, attribute_value);
}

static void
value_row_update (AdwActionRow             *row,
                  NautilusPropertiesWidget *self)
{
    const char *attribute_name;
    g_autofree char *attribute_value = NULL;

    g_assert (ADW_IS_ACTION_ROW (row));

    attribute_name = g_object_get_data (G_OBJECT (row), "file_attribute");

    attribute_value = file_list_get_string_attribute (self->files,
                                                      attribute_name);

    adw_action_row_set_subtitle (row, attribute_value);
}

static guint
hash_string_list (GList *list)
{
    guint hash_value = 0;

    for (GList *node = list; node != NULL; node = node->next)
    {
        hash_value ^= g_str_hash ((gconstpointer) node->data);
    }

    return hash_value;
}

static gsize
get_first_word_length (const gchar *str)
{
    const size_t length = strlen (str);
    const char *space_pos = memchr (str, ' ', length);
    if (space_pos != NULL)
    {
        /* Calculate length through pointer arithmetic. */
        return (gsize) (space_pos - str);
    }

    return length;
}

static void
update_combo_row_dropdown (AdwComboRow *row,
                           GList       *entries)
{
    /* check if dropdown already exist and is up to date by comparing with stored hash. */
    guint current_hash = hash_string_list (entries);
    guint stored_hash = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (row), "dropdown-hash"));

    if (stored_hash != current_hash)
    {
        /* Recreate the drop down. */
        g_autoptr (GtkStringList) new_model = gtk_string_list_new (NULL);
        guint n_items = 0;

        for (GList *node = entries; node != NULL; node = node->next, n_items++)
        {
            const char *entry = (const char *) node->data;
            gtk_string_list_append (new_model, entry);
        }

        adw_combo_row_set_model (row, G_LIST_MODEL (new_model));
        adw_combo_row_set_enable_search (row, n_items >= 7);

        g_object_set_data (G_OBJECT (row), "dropdown-hash", GUINT_TO_POINTER (current_hash));
    }
}

typedef gboolean CompareOwnershipRowFunc (GListModel *list,
                                          guint       position,
                                          const char *str);

static void
select_ownership_row_entry (AdwComboRow             *row,
                            const char              *entry,
                            CompareOwnershipRowFunc  compare_func)
{
    GListModel *list = adw_combo_row_get_model (row);
    guint index_to_select = GTK_INVALID_LIST_POSITION;
    guint n_entries;

    /* check if entry is already selected */
    gint selected_pos = adw_combo_row_get_selected (row);

    if (selected_pos >= 0
        && compare_func (list, selected_pos, entry))
    {
        /* entry already selected */
        return;
    }

    /* check if entry exists in model list */
    n_entries = g_list_model_get_n_items (list);

    for (guint position = 0; position < n_entries; position += 1)
    {
        if (compare_func (list, position, entry))
        {
            /* found entry in list, select it */
            index_to_select = position;
            break;
        }
    }

    if (index_to_select == GTK_INVALID_LIST_POSITION)
    {
        /* entry not in list, add */
        gtk_string_list_append (GTK_STRING_LIST (list), entry);
        index_to_select = n_entries;
    }

    adw_combo_row_set_selected (row, index_to_select);
}

static void
ownership_row_set_single_entry (AdwComboRow             *row,
                                const char              *entry,
                                CompareOwnershipRowFunc  compare_func)
{
    GListModel *list = adw_combo_row_get_model (row);
    gint selected_pos = adw_combo_row_get_selected (row);

    /* check entry not already displayed */
    if (selected_pos < 0
        || g_list_model_get_n_items (list) > 1
        || !compare_func (list, selected_pos, entry))
    {
        g_autoptr (GtkStringList) new_model = gtk_string_list_new (NULL);

        /* set current entry as only entry */
        gtk_string_list_append (new_model, entry);

        adw_combo_row_set_model (row, G_LIST_MODEL (new_model));
        adw_combo_row_set_selected (row, 0);
    }
}

static void
group_change_free (GroupChange *change)
{
    nautilus_file_unref (change->file);
    g_free (change->group);
    g_object_unref (change->widget);

    g_free (change);
}

static void
group_change_callback (NautilusFile *file,
                       GFile        *res_loc,
                       GError       *error,
                       GroupChange  *change)
{
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (change->widget));
    g_assert (NAUTILUS_IS_FILE (change->file));
    g_assert (change->group != NULL);

    NautilusPropertiesWidget *self = NAUTILUS_PROPERTIES_WIDGET (change->widget);

    if (!change->cancelled)
    {
        /* Report the error if it's an error. */
        nautilus_ui_timed_wait_stop ((TimedWaitCancelCallback) cancel_group_change_callback, change);
        nautilus_report_error_setting_group (change->file, error, GTK_WIDGET (self));
    }

    if (self->group_change == change)
    {
        self->group_change = NULL;
    }

    group_change_free (change);
}

static void
cancel_group_change_callback (GroupChange *change)
{
    g_assert (NAUTILUS_IS_FILE (change->file));
    g_assert (change->group != NULL);

    change->cancelled = TRUE;
    nautilus_file_cancel (change->file, (NautilusFileOperationCallback) group_change_callback, change);
}

static gboolean
schedule_group_change_timeout (GroupChange *change)
{
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (change->widget));
    g_assert (NAUTILUS_IS_FILE (change->file));
    g_assert (change->group != NULL);

    change->timeout = 0;

    nautilus_ui_timed_wait_start ((TimedWaitCancelCallback) cancel_group_change_callback,
                                  change,
                                  _("Cancel Group Change?"),
                                  get_parent_window (change->widget));

    nautilus_file_set_group
        (change->file, change->group,
        (NautilusFileOperationCallback) group_change_callback, change);

    return FALSE;
}

static void
schedule_group_change (NautilusPropertiesWidget *self,
                       NautilusFile             *file,
                       const char               *group)
{
    GroupChange *change;

    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));
    g_assert (self->group_change == NULL);
    g_assert (NAUTILUS_IS_FILE (file));

    change = g_new0 (GroupChange, 1);

    change->file = nautilus_file_ref (file);
    change->group = g_strdup (group);
    change->widget = g_object_ref (self);
    change->timeout =
        g_timeout_add (CHOWN_CHGRP_TIMEOUT,
                       (GSourceFunc) schedule_group_change_timeout,
                       change);

    self->group_change = change;
}

static void
unschedule_or_cancel_group_change (NautilusPropertiesWidget *self)
{
    GroupChange *change;

    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    change = self->group_change;

    if (change != NULL)
    {
        if (change->timeout == 0)
        {
            /* The operation was started, cancel it and let the operation callback free the change */
            cancel_group_change_callback (change);
            nautilus_ui_timed_wait_stop ((TimedWaitCancelCallback) cancel_group_change_callback, change);
        }
        else
        {
            g_source_remove (change->timeout);
            group_change_free (change);
        }

        self->group_change = NULL;
    }
}

/** Apply group owner change on user selection. */
static void
changed_group_callback (AdwComboRow              *row,
                        GParamSpec               *pspec,
                        NautilusPropertiesWidget *self)
{
    guint selected_pos = adw_combo_row_get_selected (row);
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    if (selected_pos != GTK_INVALID_LIST_POSITION)
    {
        NautilusFile *file = get_file (self);
        GListModel *list = adw_combo_row_get_model (row);
        const gchar *new_group_name = gtk_string_list_get_string (GTK_STRING_LIST (list), selected_pos);
        const char *current_group_name = nautilus_file_get_group_name (file);

        g_assert (new_group_name);
        g_assert (current_group_name);

        if (strcmp (new_group_name, current_group_name) != 0)
        {
            /* Try to change file group. If this fails, complain to user. */
            unschedule_or_cancel_group_change (self);
            schedule_group_change (self, file, new_group_name);
        }
    }
}

static void
owner_change_free (OwnerChange *change)
{
    nautilus_file_unref (change->file);
    g_free (change->owner);
    g_object_unref (change->widget);

    g_free (change);
}

static void
owner_change_callback (NautilusFile *file,
                       GFile        *result_location,
                       GError       *error,
                       OwnerChange  *change)
{
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (change->widget));
    g_assert (NAUTILUS_IS_FILE (change->file));
    g_assert (change->owner != NULL);

    NautilusPropertiesWidget *self = change->widget;

    if (!change->cancelled)
    {
        /* Report the error if it's an error. */
        nautilus_ui_timed_wait_stop ((TimedWaitCancelCallback) cancel_owner_change_callback, change);
        nautilus_report_error_setting_owner (file, error, GTK_WIDGET (self));
    }

    if (self->owner_change == change)
    {
        self->owner_change = NULL;
    }

    owner_change_free (change);
}

static void
cancel_owner_change_callback (OwnerChange *change)
{
    g_assert (NAUTILUS_IS_FILE (change->file));
    g_assert (change->owner != NULL);

    change->cancelled = TRUE;
    nautilus_file_cancel (change->file, (NautilusFileOperationCallback) owner_change_callback, change);
}

static gboolean
schedule_owner_change_timeout (OwnerChange *change)
{
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (change->widget));
    g_assert (NAUTILUS_IS_FILE (change->file));
    g_assert (change->owner != NULL);

    change->timeout = 0;

    nautilus_ui_timed_wait_start ((TimedWaitCancelCallback) cancel_owner_change_callback,
                                  change,
                                  _("Cancel Owner Change?"),
                                  get_parent_window (change->widget));

    nautilus_file_set_owner
        (change->file, change->owner,
        (NautilusFileOperationCallback) owner_change_callback, change);

    return FALSE;
}

static void
schedule_owner_change (NautilusPropertiesWidget *self,
                       NautilusFile             *file,
                       const char               *owner)
{
    OwnerChange *change;

    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));
    g_assert (self->owner_change == NULL);
    g_assert (NAUTILUS_IS_FILE (file));

    change = g_new0 (OwnerChange, 1);

    change->file = nautilus_file_ref (file);
    change->owner = g_strdup (owner);
    change->widget = g_object_ref (self);
    change->timeout =
        g_timeout_add (CHOWN_CHGRP_TIMEOUT,
                       (GSourceFunc) schedule_owner_change_timeout,
                       change);

    self->owner_change = change;
}

static void
unschedule_or_cancel_owner_change (NautilusPropertiesWidget *self)
{
    OwnerChange *change;

    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    change = self->owner_change;

    if (change != NULL)
    {
        g_assert (NAUTILUS_IS_FILE (change->file));

        if (change->timeout == 0)
        {
            /* The operation was started, cancel it and let the operation callback free the change */
            cancel_owner_change_callback (change);
            nautilus_ui_timed_wait_stop ((TimedWaitCancelCallback) cancel_owner_change_callback, change);
        }
        else
        {
            g_source_remove (change->timeout);
            owner_change_free (change);
        }

        self->owner_change = NULL;
    }
}

static void
changed_owner_callback (AdwComboRow              *row,
                        GParamSpec               *pspec,
                        NautilusPropertiesWidget *self)
{
    guint selected_pos = adw_combo_row_get_selected (row);
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    if (selected_pos != GTK_INVALID_LIST_POSITION)
    {
        NautilusFile *file = get_file (self);

        GListModel *list = adw_combo_row_get_model (row);
        const gchar *selected_owner_str = gtk_string_list_get_string (GTK_STRING_LIST (list), selected_pos);
        gsize owner_name_length = get_first_word_length (selected_owner_str);
        g_autofree gchar *new_owner_name = g_strndup (selected_owner_str, owner_name_length);
        g_autofree char *current_owner_name = nautilus_file_get_owner_name (file);

        g_assert (NAUTILUS_IS_FILE (file));

        if (strcmp (new_owner_name, current_owner_name) != 0)
        {
            /* Try to change file owner. If this fails, complain to user. */
            unschedule_or_cancel_owner_change (self);
            schedule_owner_change (self, file, new_owner_name);
        }
    }
}

static gboolean
string_list_item_starts_with_word (GListModel *list,
                                   guint       position,
                                   const char *word)
{
    const gchar *entry_str = gtk_string_list_get_string (GTK_STRING_LIST (list), position);

    return g_str_has_prefix (entry_str, word)
           && strlen (word) == get_first_word_length (entry_str);
}

static gboolean
string_list_item_equals_string (GListModel *list,
                                guint       position,
                                const char *string)
{
    const gchar *entry_str = gtk_string_list_get_string (GTK_STRING_LIST (list), position);

    return strcmp (entry_str, string) == 0;
}

/* Select correct owner if file permissions have changed. */
static void
update_owner_row (AdwComboRow     *row,
                  PermissionsInfo *permissions_info)
{
    NautilusPropertiesWidget *self = permissions_info->widget;
    gboolean provide_dropdown = (!permissions_info->is_multi_file_window
                                 && nautilus_file_can_set_owner (get_file (self)));
    gboolean had_dropdown = gtk_widget_is_sensitive (GTK_WIDGET (row));

    /* check if should provide dropdown */
    if (provide_dropdown)
    {
        NautilusFile *file = get_file (self);
        g_autofree char *owner_name = nautilus_file_get_owner_name (file);
        GList *users = nautilus_get_user_names ();

        update_combo_row_dropdown (row, users);
        g_list_free_full (users, g_free);

        /* display current owner */
        select_ownership_row_entry (row, owner_name, string_list_item_starts_with_word);

        if (!had_dropdown)
        {
            /* Update file when selection changes. */
            g_signal_connect (row, "notify::selected",
                              G_CALLBACK (changed_owner_callback),
                              self);
        }
    }
    else
    {
        g_autofree char *owner_name = file_list_get_string_attribute (self->files,
                                                                      "owner");
        if (owner_name == NULL)
        {
            owner_name = g_strdup (_("Multiple"));
        }

        g_signal_handlers_disconnect_by_func (row, G_CALLBACK (changed_owner_callback), self);

        ownership_row_set_single_entry (row, owner_name, string_list_item_starts_with_word);
    }
}

/* Select correct group if file permissions have changed. */
static void
update_group_row (AdwComboRow     *row,
                  PermissionsInfo *permissions_info)
{
    NautilusPropertiesWidget *self = permissions_info->widget;
    gboolean provide_dropdown = (!permissions_info->is_multi_file_window
                                 && nautilus_file_can_set_group (get_file (self)));
    gboolean had_dropdown = gtk_widget_is_sensitive (GTK_WIDGET (row));

    gtk_widget_set_sensitive (GTK_WIDGET (row), provide_dropdown);

    if (provide_dropdown)
    {
        NautilusFile *file = get_file (self);
        const char *group_name = nautilus_file_get_group_name (file);
        GList *groups = nautilus_file_get_settable_group_names (file);
        update_combo_row_dropdown (row, groups);

        g_list_free_full (groups, g_free);

        /* display current group */
        select_ownership_row_entry (row, group_name, string_list_item_equals_string);

        if (!had_dropdown)
        {
            /* Update file when selection changes. */
            g_signal_connect (row, "notify::selected",
                              G_CALLBACK (changed_group_callback),
                              self);
        }
    }
    else
    {
        g_autofree char *group_name = file_list_get_string_attribute (self->files,
                                                                      "group");
        if (group_name == NULL)
        {
            group_name = g_strdup (_("Multiple"));
        }

        g_signal_handlers_disconnect_by_func (row, G_CALLBACK (changed_group_callback), self);

        ownership_row_set_single_entry (row, group_name, string_list_item_equals_string);
    }
}

static void
setup_ownership_row (NautilusPropertiesWidget *self,
                     AdwComboRow              *row)
{
    adw_combo_row_set_model (row, G_LIST_MODEL (gtk_string_list_new (NULL)));

    /* Initial setup of list model is handled via update function, called via properties_widget_update. */
}

static gboolean
file_has_prefix (NautilusFile *file,
                 GHashTable   *prefix_candidates)
{
    for (g_autoptr (GFile) parent = nautilus_file_get_parent_location (file);
         parent != NULL;)
    {
        g_autofree gchar *parent_uri = g_file_get_uri (parent);

        if (g_hash_table_lookup (prefix_candidates, parent_uri))
        {
            return TRUE;
        }
        else
        {
            g_autoptr (GFile) child = parent;
            parent = g_file_get_parent (parent);
        }
    }

    return FALSE;
}

static G_GNUC_UNUSED void
directory_contents_value_field_update (NautilusPropertiesWidget *self)
{
    NautilusRequestStatus file_status;
    g_autoptr (GHashTable) prefix_hashes = g_hash_table_new_full (g_str_hash, g_str_equal,
                                                                  NULL, g_free);
    g_autofree char *text = NULL;
    g_autofree char *bytes_str = NULL;
    g_autofree char *tooltip = NULL;
    guint directory_count;
    guint file_count;
    guint total_count;
    guint unreadable_directory_count;
    goffset total_size;
    NautilusFile *file;
    GList *l;
    guint file_unreadable;
    goffset file_size;
    gboolean deep_count_active;

    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    if (self->zfs_defer_deep_count)
    {
        return;
    }

    total_count = 0;
    total_size = 0;
    unreadable_directory_count = FALSE;

    for (l = self->files; l; l = l->next)
    {
        g_autoptr (GFile) location = nautilus_file_get_location (NAUTILUS_FILE (l->data));
        GFileType type = nautilus_file_get_file_type (NAUTILUS_FILE (l->data));

        if (type & ~(G_FILE_TYPE_REGULAR | G_FILE_TYPE_SPECIAL | G_FILE_TYPE_SHORTCUT))
        {
            g_hash_table_add (prefix_hashes, g_file_get_uri (location));
        }
    }

    for (l = self->files; l; l = l->next)
    {
        file = NAUTILUS_FILE (l->data);

        if (file_has_prefix (file, prefix_hashes))
        {
            /* don't count nested files twice */
            continue;
        }

        if (nautilus_file_is_directory (file))
        {
            file_status = nautilus_file_get_deep_counts (file,
                                                         &directory_count,
                                                         &file_count,
                                                         &file_unreadable,
                                                         &file_size,
                                                         TRUE);
            total_count += (file_count + directory_count);
            total_size += file_size;

            if (file_unreadable)
            {
                unreadable_directory_count = TRUE;
            }

            if (file_status == NAUTILUS_REQUEST_DONE)
            {
                stop_deep_count_for_file (self, file);
            }
        }
        else
        {
            ++total_count;
            total_size += nautilus_file_get_size (file);
        }
    }

    deep_count_active = (self->deep_count_files != NULL);
    /* If we've already displayed the total once, don't do another visible
     * count-up if the deep_count happens to get invalidated.
     * But still display the new total, since it might have changed.
     */
    if (self->deep_count_finished && deep_count_active)
    {
        return;
    }

    text = NULL;

    if (total_count == 0)
    {
        if (!deep_count_active)
        {
            if (unreadable_directory_count == 0)
            {
                text = g_strdup (_("Empty folder"));
            }
            else
            {
                text = g_strdup (_("Contents unreadable"));
            }
        }
        else
        {
            text = g_strdup ("…");
        }
    }
    else
    {
        g_autofree char *size_str = NULL;
        size_str = g_format_size (total_size);
        text = g_strdup_printf (ngettext ("%'d item, with size %s",
                                          "%'d items, totalling %s",
                                          total_count),
                                total_count, size_str);

        if (unreadable_directory_count != 0)
        {
            g_autofree char *temp = g_steal_pointer (&text);

            text = g_strconcat (temp, "\n",
                                _("(some contents unreadable)"),
                                NULL);
        }
    }

    bytes_str = g_strdup_printf ("%'" G_GOFFSET_FORMAT, total_size);

    tooltip = g_strdup_printf (ngettext ("%s byte", "%s bytes", total_size),
                               bytes_str);

    gtk_label_set_text (GTK_LABEL (self->contents_value_label),
                        text);

    gtk_widget_set_tooltip_text (GTK_WIDGET (self->contents_value_label),
                                 tooltip);

    if (!deep_count_active)
    {
        self->deep_count_finished = TRUE;
        stop_spinner (self);
    }
}

static G_GNUC_UNUSED gboolean
update_directory_contents_callback (gpointer data)
{
    NautilusPropertiesWidget *self;

    self = NAUTILUS_PROPERTIES_WIDGET (data);

    self->update_directory_contents_timeout_id = 0;
    directory_contents_value_field_update (self);

    return FALSE;
}

static G_GNUC_UNUSED void
schedule_directory_contents_update (NautilusPropertiesWidget *self)
{
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    if (self->update_directory_contents_timeout_id == 0)
    {
        self->update_directory_contents_timeout_id
            = g_timeout_add (DIRECTORY_CONTENTS_UPDATE_INTERVAL,
                             update_directory_contents_callback,
                             self);
    }
}

/* Folder counts from the folder's own user.ammonite.* xattrs (written by
 * ammonite-shell-nanny). Returns TRUE if any count was found. Never scans. */
static gboolean
nanny_folder_counts_text (NautilusFile  *file,
                          guint64       *count_out,
                          guint64       *bytes_out,
                          gboolean      *bytes_known)
{
    g_autoptr (GFile) location = nautilus_file_get_location (file);
    g_autofree char *path = g_file_get_path (location);
    guint64 items, files, dirs, bytes;
    gboolean have_items, have_rec;

    if (path == NULL)
    {
        return FALSE;
    }

    have_items = nanny_get_u64 (path, "user.ammonite.items", &items);
    have_rec = nanny_get_u64 (path, "user.ammonite.files", &files) &&
               nanny_get_u64 (path, "user.ammonite.dirs", &dirs);

    if (have_rec)
    {
        *count_out = files + dirs;
        *bytes_known = nanny_get_u64 (path, "user.ammonite.bytes", &bytes);
        *bytes_out = *bytes_known ? bytes : 0;
        return TRUE;
    }
    if (have_items)
    {
        *count_out = items;
        *bytes_out = 0;
        *bytes_known = FALSE;
        return TRUE;
    }
    return FALSE;
}

static char *
contents_format (guint64  count,
                 guint64  bytes,
                 gboolean bytes_known)
{
    if (count == 0 && bytes_known)
    {
        return g_strdup (_("Empty folder"));
    }
    if (bytes_known)
    {
        g_autofree char *size_str = g_format_size (bytes);

        return g_strdup_printf (ngettext ("%'d item, with size %s",
                                          "%'d items, totalling %s",
                                          (gulong) count),
                                (int) MIN (count, G_MAXINT), size_str);
    }
    return g_strdup_printf (ngettext ("%'" G_GUINT64_FORMAT " item",
                                      "%'" G_GUINT64_FORMAT " items",
                                      (gulong) count),
                            count);
}

/* Properties never walks folders. Folder counts come only from
 * user.ammonite.* xattrs; folders without them show no Contents line.
 * Selections of plain files keep the normal summed size. */
static void
setup_contents_field (NautilusPropertiesWidget *self)
{
    g_autoptr (GHashTable) prefix_hashes = g_hash_table_new_full (g_str_hash, g_str_equal,
                                                                  NULL, g_free);
    guint64 total_count = 0;
    guint64 total_bytes = 0;
    gboolean bytes_known = TRUE;
    gboolean any_directory = FALSE;
    g_autofree char *text = NULL;
    g_autofree char *tooltip = NULL;
    GList *l;

    gtk_widget_set_visible (self->contents_count_button, FALSE);
    stop_spinner (self);
    self->contents_from_metadata = FALSE;

    for (l = self->files; l; l = l->next)
    {
        if (nautilus_file_is_directory (NAUTILUS_FILE (l->data)))
        {
            any_directory = TRUE;
        }
        else
        {
            g_autoptr (GFile) location = nautilus_file_get_location (NAUTILUS_FILE (l->data));
            GFileType type = nautilus_file_get_file_type (NAUTILUS_FILE (l->data));

            if (type & ~(G_FILE_TYPE_REGULAR | G_FILE_TYPE_SPECIAL | G_FILE_TYPE_SHORTCUT))
            {
                g_hash_table_add (prefix_hashes, g_file_get_uri (location));
            }
        }
    }

    for (l = self->files; l; l = l->next)
    {
        NautilusFile *file = NAUTILUS_FILE (l->data);

        if (nautilus_file_is_directory (file))
        {
            guint64 count, bytes;
            gboolean known;

            if (!nanny_folder_counts_text (file, &count, &bytes, &known))
            {
                /* A folder without metadata: no counts at all. A ZFS dataset
                 * mountpoint may still show its instant dataset size later. */
                if (!(self->zfs_defer_deep_count && self->zfs_size_text != NULL))
                {
                    gtk_widget_set_visible (self->contents_box, self->zfs_defer_deep_count);
                    gtk_label_set_text (GTK_LABEL (self->contents_value_label), "");
                    if (self->zfs_defer_deep_count)
                    {
                        gtk_widget_set_visible (self->contents_box, FALSE);
                    }
                }
                return;
            }
            total_count += count;
            total_bytes += bytes;
            bytes_known = bytes_known && known;
        }
        else
        {
            if (file_has_prefix (file, prefix_hashes))
            {
                continue;
            }
            total_count += 1;
            total_bytes += nautilus_file_get_size (file);
        }
    }

    if (any_directory)
    {
        self->contents_from_metadata = TRUE;
    }

    text = contents_format (total_count, total_bytes, bytes_known);
    if (bytes_known)
    {
        g_autofree char *bytes_str = g_strdup_printf ("%'" G_GUINT64_FORMAT, total_bytes);
        tooltip = g_strdup_printf (ngettext ("%s byte", "%s bytes", total_bytes), bytes_str);
    }

    gtk_widget_set_visible (self->contents_box, TRUE);
    gtk_label_set_text (GTK_LABEL (self->contents_value_label), text);
    gtk_widget_set_tooltip_text (GTK_WIDGET (self->contents_value_label), tooltip);
    if (any_directory)
    {
        gtk_widget_set_tooltip_text (GTK_WIDGET (self->contents_value_label),
                                     tooltip != NULL ? tooltip : _("From the folder's metadata (user.ammonite.*)"));
    }
}

static gboolean
is_root_directory (NautilusFile *file)
{
    g_autoptr (GFile) location = NULL;
    gboolean result;

    location = nautilus_file_get_location (file);
    result = nautilus_is_root_directory (location);

    return result;
}

static gboolean
is_network_directory (NautilusFile *file)
{
    g_autoptr (GFile) location = nautilus_file_get_location (file);

    return nautilus_is_root_for_scheme (location, SCHEME_NETWORK);
}

static gboolean
is_burn_directory (NautilusFile *file)
{
    g_autoptr (GFile) location = nautilus_file_get_location (file);

    return nautilus_is_root_for_scheme (location, SCHEME_BURN);
}


static gboolean
is_volume_properties (NautilusPropertiesWidget *self)
{
    NautilusFile *file;
    gboolean success = FALSE;

    if (is_multi_file_window (self))
    {
        return FALSE;
    }

    file = get_file (self);

    if (file == NULL)
    {
        return FALSE;
    }

    if (is_root_directory (file) && nautilus_application_is_sandboxed ())
    {
        return FALSE;
    }

    if (nautilus_file_can_unmount (file))
    {
        return TRUE;
    }

    success = is_root_directory (file);

#ifdef TODO_GIO
    /* Look at is_mountpoint for activation uri */
#endif

    return success;
}

static gboolean
is_single_file_type (NautilusPropertiesWidget *self)
{
    if (is_multi_file_window (self))
    {
        GList *l = self->files;
        const char *mime_type = nautilus_file_get_mime_type (NAUTILUS_FILE (l->data));

        for (l = l->next; l != NULL; l = l->next)
        {
            NautilusFile *file = NAUTILUS_FILE (l->data);
            g_autofree gchar *next_mime_type = NULL;

            if (nautilus_file_is_gone (file))
            {
                continue;
            }

            if (g_strcmp0 (nautilus_file_get_mime_type (file), mime_type) != 0)
            {
                return FALSE;
            }
        }
    }

    return TRUE;
}

static gboolean
should_show_file_type (NautilusPropertiesWidget *self)
{
    if (!is_single_file_type (self))
    {
        return FALSE;
    }

    if (!is_multi_file_window (self)
        && (nautilus_file_is_in_trash (get_file (self)) ||
            nautilus_file_is_directory (get_file (self)) ||
            is_network_directory (get_file (self)) ||
            is_burn_directory (get_file (self)) ||
            is_volume_properties (self)))
    {
        return FALSE;
    }

    return TRUE;
}

static GFile *
get_parent_location (NautilusFile *file)
{
    return nautilus_file_get_parent_location (file);
}

static gboolean
should_show_location_info (NautilusPropertiesWidget *self)
{
    g_autoptr (GFile) first_parent = get_parent_location (get_file (self));

    if (first_parent == NULL || nautilus_file_is_in_trash (get_file (self)))
    {
        return FALSE;
    }

    if (is_multi_file_window (self))
    {
        for (GList *l = self->files->next; l != NULL; l = l->next)
        {
            g_autoptr (GFile) parent = get_parent_location (NAUTILUS_FILE (l->data));
            if (!g_file_equal (first_parent, parent))
            {
                return FALSE;
            }
        }
    }

    return TRUE;
}

static gboolean
should_show_trashed_info (NautilusPropertiesWidget *self)
{
    GList *l;

    for (l = self->files; l != NULL; l = l->next)
    {
        if (!nautilus_file_is_in_trash (NAUTILUS_FILE (l->data)))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static gboolean
should_show_accessed_date (NautilusPropertiesWidget *self)
{
    /* Accessed date for directory seems useless. If we some
     * day decide that it is useful, we should separately
     * consider whether it's useful for "trash:".
     */
    if (nautilus_file_list_are_all_folders (self->files)
        || is_multi_file_window (self))
    {
        return FALSE;
    }

    return TRUE;
}

static gboolean
should_show_modified_date (NautilusPropertiesWidget *self)
{
    return !is_multi_file_window (self);
}

static gboolean
should_show_created_date (NautilusPropertiesWidget *self)
{
    return !is_multi_file_window (self);
}

static gboolean
should_show_link_target (NautilusPropertiesWidget *self)
{
    if (!is_multi_file_window (self)
        && nautilus_file_is_symbolic_link (get_file (self)))
    {
        return TRUE;
    }

    return FALSE;
}

static gboolean
should_show_free_space (NautilusPropertiesWidget *self)
{
    if (!is_multi_file_window (self)
        && (nautilus_file_is_in_trash (get_file (self)) ||
            is_network_directory (get_file (self)) ||
            is_burn_directory (get_file (self)) ||
            is_volume_properties (self)))
    {
        return FALSE;
    }

    if (nautilus_file_list_are_all_folders (self->files))
    {
        return TRUE;
    }

    return FALSE;
}

static gboolean
should_show_volume_usage (NautilusPropertiesWidget *self)
{
    return is_volume_properties (self);
}

static void
setup_volume_information (NautilusPropertiesWidget *self)
{
    NautilusFile *file;
    const char *fs_type;
    g_autofree gchar *uri = NULL;
    g_autoptr (GFile) location = NULL;
    g_autoptr (GFileInfo) info = NULL;

    file = get_file (self);

    uri = nautilus_file_get_activation_uri (file);

    location = g_file_new_for_uri (uri);
    info = g_file_query_filesystem_info (location, G_FILE_ATTRIBUTE_FILESYSTEM_TYPE,
                                         NULL, NULL);
    if (info)
    {
        fs_type = g_file_info_get_attribute_string (info, G_FILE_ATTRIBUTE_FILESYSTEM_TYPE);

        /* We shouldn't be using filesystem::type, it's not meant for UI.
         * https://gitlab.gnome.org/GNOME/nautilus/-/issues/98
         *
         * Until we fix that issue, workaround this common outrageous case. */
        if (g_strcmp0 (fs_type, "msdos") == 0)
        {
            fs_type = "FAT";
        }

        if (fs_type != NULL)
        {
            /* Translators: %s will be filled with a filesystem type, such as 'ext4' or 'msdos'. */
            g_autofree gchar *fs_label = g_strdup_printf (_("%s Filesystem"), fs_type);
            gchar *cap_label = nautilus_capitalize_str (fs_label);
            if (cap_label != NULL)
            {
                g_free (fs_label);
                fs_label = cap_label;
            }

            gtk_label_set_text (self->type_file_system_label, fs_label);
            gtk_widget_set_visible (GTK_WIDGET (self->type_file_system_label), TRUE);
        }
    }
}

static void
setup_volume_usage_widget (NautilusPropertiesWidget *self)
{
    NautilusFile *file = get_file (self);
    g_autofree gchar *uri = nautilus_file_get_activation_uri (file);
    g_autoptr (GFile) location = g_file_new_for_uri (uri);
    g_autoptr (GFileInfo) info = NULL;
    guint64 volume_capacity = 0;
    guint64 volume_free = 0;
    guint64 volume_used = 0;

    info = g_file_query_filesystem_info (location, "filesystem::*", NULL, NULL);
    if (info != NULL)
    {
        volume_capacity = g_file_info_get_attribute_uint64 (info, G_FILE_ATTRIBUTE_FILESYSTEM_SIZE);
        volume_free = g_file_info_get_attribute_uint64 (info, G_FILE_ATTRIBUTE_FILESYSTEM_FREE);
        if (g_file_info_has_attribute (info, G_FILE_ATTRIBUTE_FILESYSTEM_USED))
        {
            volume_used = g_file_info_get_attribute_uint64 (info, G_FILE_ATTRIBUTE_FILESYSTEM_USED);
        }
        else
        {
            volume_used = volume_capacity - volume_free;
        }
    }

    gtk_widget_set_visible (self->volume_usage_row, (volume_capacity > 0));
    if (volume_capacity > 0)
    {
        g_autofree gchar *capacity = g_format_size (volume_capacity);
        g_autofree gchar *used = g_format_size (volume_used);
        g_autofree gchar *free = g_format_size (volume_free);

        gtk_label_set_text (GTK_LABEL (self->disk_space_used_value), used);
        gtk_label_set_text (GTK_LABEL (self->disk_space_free_value), free);
        gtk_label_set_text (GTK_LABEL (self->disk_space_capacity_value), capacity);
        gtk_level_bar_set_value (self->disk_space_level_bar, (double) volume_used / (double) volume_capacity);
        /* display color changing based on filled level */
        gtk_level_bar_add_offset_value (self->disk_space_level_bar, GTK_LEVEL_BAR_OFFSET_FULL, 0.0);
    }
}

static void
open_parent_folder (NautilusPropertiesWidget *self)
{
    NautilusFile *file = get_file (self);
    g_autoptr (GFile) parent_location = get_parent_location (file);

    g_return_if_fail (parent_location != NULL);

    nautilus_application_open_location_full (NAUTILUS_APPLICATION (g_application_get_default ()),
                                             parent_location,
                                             NAUTILUS_OPEN_FLAG_NEW_WINDOW,
                                             &(NautilusFileList){ .data = file },
                                             NULL);
}

static void
open_link_target (NautilusPropertiesWidget *self)
{
    g_autofree gchar *link_target_uri = NULL;
    g_autoptr (GFile) link_target_location = NULL;
    g_autoptr (NautilusFile) link_target_file = NULL;
    g_autoptr (GFile) parent_location = NULL;

    link_target_uri = nautilus_file_get_symbolic_link_target_uri (get_file (self));
    g_return_if_fail (link_target_uri != NULL);
    link_target_location = g_file_new_for_uri (link_target_uri);
    link_target_file = nautilus_file_get (link_target_location);
    parent_location = nautilus_file_get_parent_location (link_target_file);
    g_return_if_fail (parent_location != NULL);

    nautilus_application_open_location_full (NAUTILUS_APPLICATION (g_application_get_default ()),
                                             parent_location,
                                             NAUTILUS_OPEN_FLAG_NEW_WINDOW,
                                             &(NautilusFileList){ .data = link_target_file },
                                             NULL);
}

static void
setup_open_in_disks (NautilusPropertiesWidget *self)
{
    g_autoptr (GMount) mount = NULL;
    g_autoptr (GVolume) volume = NULL;

    mount = nautilus_file_get_mount (get_file (self));
    volume = (mount != NULL) ? g_mount_get_volume (mount) : NULL;

    if (volume != NULL)
    {
        self->device_identifier = g_volume_get_identifier (volume,
                                                           G_VOLUME_IDENTIFIER_KIND_UNIX_DEVICE);
    }
    else
    {
        g_autoptr (GFile) location = nautilus_file_get_location (get_file (self));
        const gchar *path = g_file_peek_path (location);
        g_autoptr (GUnixMountEntry) mount_entry = (path != NULL)
                                                  ? g_unix_mount_entry_at (path, NULL)
                                                  : NULL;

        if (mount_entry != NULL)
        {
            const char *device_path = g_unix_mount_entry_get_device_path (mount_entry);

            /* Disks can only open block devices */
            if (g_str_has_prefix (device_path, "/dev/"))
            {
                self->device_identifier = g_strdup (device_path);
            }
        }
    }

    gtk_widget_set_visible (self->open_in_disks_button_row, (self->device_identifier != NULL));
}

static void
open_in_disks (NautilusPropertiesWidget *self)
{
    NautilusDBusLauncher *launcher = nautilus_dbus_launcher_get ();
    GVariant *parameters;

    g_return_if_fail (self->device_identifier != NULL);

    parameters = g_variant_new_parsed ("(objectpath '/org/gnome/DiskUtility', "
                                       "@aay [], {'options': <{'block-device': <%s>}> })",
                                       self->device_identifier);

    nautilus_dbus_launcher_call (launcher,
                                 NAUTILUS_DBUS_LAUNCHER_DISKS,
                                 "CommandLine", parameters,
                                 get_parent_window (self));
}

static void
add_updatable_label (NautilusPropertiesWidget *self,
                     GtkWidget                *label,
                     const char               *file_attribute_value,
                     const char               *file_attribute_tooltip)
{
    g_object_set_data_full (G_OBJECT (label),
                            "file_attribute_value",
                            g_strdup (file_attribute_value),
                            g_free);

    if (file_attribute_tooltip != NULL)
    {
        g_object_set_data_full (G_OBJECT (label),
                                "file_attribute_tooltip",
                                g_strdup (file_attribute_tooltip),
                                g_free);
    }

    self->value_labels = g_list_prepend (self->value_labels, label);
}

static void
add_updatable_row (NautilusPropertiesWidget *self,
                   GtkWidget                *row,
                   const char               *file_attribute)
{
    g_object_set_data_full (G_OBJECT (row), "file_attribute",
                            g_strdup (file_attribute), g_free);

    self->value_rows = g_list_prepend (self->value_rows, row);
}

static void
setup_basic_page (NautilusPropertiesWidget *self)
{
    gboolean should_show_locations_group = FALSE;

    /* Icon pixmap */

    setup_image_widget (self);

    if (!is_multi_file_window (self))
    {
        setup_star_button (self);
    }

    update_name_field (self);

    if (should_show_volume_usage (self))
    {
        setup_open_in_disks (self);
        setup_volume_information (self);
        setup_volume_usage_widget (self);

        gtk_widget_set_visible (self->disk_group,
                                (gtk_widget_get_visible (self->volume_usage_row) ||
                                 gtk_widget_get_visible (self->open_in_disks_button_row)));
    }

    if (should_show_file_type (self))
    {
        gtk_widget_set_visible (self->type_value_label, TRUE);
        add_updatable_label (self, self->type_value_label, "detailed_type", "mime_type");
    }

    if (should_show_link_target (self))
    {
        gtk_widget_set_visible (self->link_target_row, TRUE);
        add_updatable_row (self, self->link_target_row, "link_target");

        should_show_locations_group = TRUE;
    }

    if (is_multi_file_window (self) ||
        nautilus_file_is_directory (get_file (self)))
    {
        /* We have a more efficient way to measure used space in volumes. */
        /* Dataset mountpoints are volume properties (no Contents line); still
         * show the instant ZFS dataset size and the Count Items button. */
        if (!is_volume_properties (self) || self->zfs_defer_deep_count)
        {
            gtk_widget_set_visible (self->contents_box, TRUE);
            setup_contents_field (self);
        }
    }
    else
    {
        gtk_widget_set_visible (self->size_value_label, TRUE);
        add_updatable_label (self, self->size_value_label, "size", "size_detail");
    }

    if (should_show_location_info (self))
    {
        gtk_widget_set_visible (self->parent_folder_row, TRUE);
        add_updatable_row (self, self->parent_folder_row, "where");

        should_show_locations_group = TRUE;
    }

    if (should_show_trashed_info (self))
    {
        gtk_widget_set_visible (self->trashed_group, TRUE);
        add_updatable_row (self, self->original_folder_row, "trash_orig_path");
        add_updatable_row (self, self->trashed_on_row, "trashed_on_full");
    }

    if (should_show_modified_date (self))
    {
        gtk_widget_set_visible (self->times_group, TRUE);
        gtk_widget_set_visible (self->modified_row, TRUE);
        add_updatable_row (self, self->modified_row, "date_modified_full");
    }

    if (should_show_created_date (self))
    {
        gtk_widget_set_visible (self->created_row, TRUE);
        gtk_widget_set_visible (self->times_group, TRUE);
        add_updatable_row (self, self->created_row, "date_created_full");
    }

    if (should_show_accessed_date (self))
    {
        gtk_widget_set_visible (self->times_group, TRUE);
        gtk_widget_set_visible (self->accessed_row, TRUE);
        add_updatable_row (self, self->accessed_row, "date_accessed_full");
    }

    if (should_show_free_space (self))
    {
        /* We have a more efficient way to measure free space in volumes. */
        if (!is_volume_properties (self))
        {
            gtk_widget_set_visible (self->free_space_value_label, TRUE);
            add_updatable_label (self, self->free_space_value_label, "free_space", NULL);
        }
    }

    if (should_show_locations_group)
    {
        gtk_widget_set_visible (self->locations_group, TRUE);
    }
}

static FilterType
files_get_filter_type (NautilusPropertiesWidget *self)
{
    FilterType filter_type = NO_FILES_OR_FOLDERS;

    for (GList *l = self->files; l != NULL && filter_type != FILES_AND_FOLDERS; l = l->next)
    {
        NautilusFile *file = NAUTILUS_FILE (l->data);
        if (nautilus_file_is_directory (file))
        {
            filter_type |= FOLDERS_ONLY;
        }
        else
        {
            filter_type |= FILES_ONLY;
        }
    }

    return filter_type;
}

static gboolean
file_matches_filter_type (NautilusFile *file,
                          FilterType    filter_type)
{
    gboolean is_directory = nautilus_file_is_directory (file);

    switch (filter_type)
    {
        case FILES_AND_FOLDERS:
        {
            return TRUE;
        }

        case FILES_ONLY:
        {
            return !is_directory;
        }

        case FOLDERS_ONLY:
        {
            return is_directory;
        }

        default:
        {
            return FALSE;
        }
    }
}

static gboolean
files_has_changable_permissions_directory (NautilusPropertiesWidget *self)
{
    GList *l;
    gboolean changeable = FALSE;

    for (l = self->files; l != NULL; l = l->next)
    {
        NautilusFile *file;
        file = NAUTILUS_FILE (l->data);
        if (nautilus_file_is_directory (file) &&
            nautilus_file_can_get_permissions (file) &&
            nautilus_file_can_set_permissions (file))
        {
            changeable = TRUE;
        }
        else
        {
            changeable = FALSE;
            break;
        }
    }

    return changeable;
}

static void
start_long_operation (NautilusPropertiesWidget *self)
{
    if (self->long_operation_underway == 0)
    {
        /* start long operation */
        gtk_widget_set_cursor_from_name (GTK_WIDGET (self), "wait");
    }
    self->long_operation_underway++;
}

static void
end_long_operation (NautilusPropertiesWidget *self)
{
    GtkNative *native = gtk_widget_get_native (GTK_WIDGET (self));

    if (gtk_native_get_surface (native) != NULL &&
        self->long_operation_underway == 1)
    {
        /* finished !! */
        gtk_widget_set_cursor (GTK_WIDGET (self), NULL);
    }
    self->long_operation_underway--;
}

static void
permission_change_callback (NautilusFile *file,
                            GFile        *res_loc,
                            GError       *error,
                            gpointer      callback_data)
{
    g_autoptr (NautilusPropertiesWidget) self = NAUTILUS_PROPERTIES_WIDGET (callback_data);
    g_assert (self != NULL);

    end_long_operation (self);

    /* Report the error if it's an error. */
    nautilus_report_error_setting_permissions (file, error, GTK_WIDGET (self));
}

static void
update_permissions (NautilusPropertiesWidget *self,
                    guint32                   vfs_new_perm,
                    guint32                   vfs_mask,
                    FilterType                filter_type,
                    gboolean                  use_original)
{
    for (GList *l = self->files; l != NULL; l = l->next)
    {
        NautilusFile *file = NAUTILUS_FILE (l->data);
        guint32 permissions;

        if (!nautilus_file_can_get_permissions (file))
        {
            continue;
        }

        if (!nautilus_file_can_get_permissions (file) || !file_matches_filter_type (file, filter_type))
        {
            continue;
        }

        permissions = nautilus_file_get_permissions (file);
        if (use_original)
        {
            gpointer ptr;
            if (g_hash_table_lookup_extended (self->initial_permissions,
                                              file, NULL, &ptr))
            {
                permissions = (permissions & ~vfs_mask) | (GPOINTER_TO_INT (ptr) & vfs_mask);
            }
        }
        else
        {
            permissions = (permissions & ~vfs_mask) | vfs_new_perm;
        }

        start_long_operation (self);
        g_object_ref (self);
        nautilus_file_set_permissions
            (file, permissions,
            permission_change_callback,
            self);
    }
}

static void
execution_bit_changed (NautilusPropertiesWidget *self,
                       GParamSpec               *params,
                       GtkWidget                *widget)
{
    const guint32 permission_mask = UNIX_PERM_USER_EXEC | UNIX_PERM_GROUP_EXEC | UNIX_PERM_OTHER_EXEC;
    const FilterType filter_type = FILES_ONLY;

    gboolean set_executable = adw_switch_row_get_active (self->execution_row);

    update_permissions (self,
                        set_executable ? permission_mask : 0,
                        permission_mask,
                        filter_type,
                        FALSE);
}

static gboolean
should_show_exectution_switch (NautilusPropertiesWidget *self)
{
    if (is_multi_file_window (self))
    {
        return FALSE;
    }

    const char *mime_type = nautilus_file_get_mime_type (get_file (self));
    return g_content_type_can_be_executable (mime_type);
}

static void
update_execution_row (GtkWidget       *row,
                      PermissionsInfo *permissions_info)
{
    NautilusPropertiesWidget *self = permissions_info->widget;

    if (!should_show_exectution_switch (self))
    {
        gtk_widget_set_visible (GTK_WIDGET (self->execution_row), FALSE);
    }
    else
    {
        g_signal_handlers_block_by_func (self->execution_row,
                                         G_CALLBACK (execution_bit_changed),
                                         self);

        adw_switch_row_set_active (self->execution_row,
                                   permissions_info->file_exec_permissions == PERMISSION_EXEC);

        g_signal_handlers_unblock_by_func (self->execution_row,
                                           G_CALLBACK (execution_bit_changed),
                                           self);

        gtk_widget_set_sensitive (row,
                                  permissions_info->can_set_any_file_permission);

        gtk_widget_set_visible (GTK_WIDGET (self->execution_row), TRUE);
    }
}

static void
on_permission_row_change (AdwComboRow              *row,
                          GParamSpec               *pspec,
                          NautilusPropertiesWidget *self)
{
    GListModel *list = adw_combo_row_get_model (row);
    guint position = adw_combo_row_get_selected (row);
    g_autoptr (NautilusPermissionEntry) entry = NULL;
    FilterType filter_type;
    gboolean use_original;
    PermissionType type;
    PermissionValue mask;
    guint32 vfs_new_perm, vfs_mask;

    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    if (position == GTK_INVALID_LIST_POSITION)
    {
        return;
    }

    filter_type = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (row), "filter-type"));
    type = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (row), "permission-type"));

    mask = PERMISSION_READ | PERMISSION_WRITE | ((filter_type == FOLDERS_ONLY) * PERMISSION_EXEC);
    vfs_mask = permission_to_vfs (type, mask);

    entry = g_list_model_get_item (list, position);
    vfs_new_perm = permission_to_vfs (type, entry->permission_value);
    use_original = entry->permission_value & PERMISSION_INCONSISTENT;

    update_permissions (self, vfs_new_perm, vfs_mask,
                        filter_type, use_original);
}

static void
list_store_append_nautilus_permission_entry (GListStore      *list,
                                             PermissionValue  permission_value,
                                             gboolean         describes_folder)
{
    g_autoptr (NautilusPermissionEntry) entry = g_object_new (NAUTILUS_TYPE_PERMISSION_ENTRY, NULL);

    entry->name = g_strdup (permission_value_to_string (permission_value, describes_folder));
    entry->permission_value = permission_value;

    g_list_store_append (list, entry);
}

static guint
get_permission_value_list_position (GListModel      *list,
                                    PermissionValue  wanted_permissions)
{
    const guint n_entries = g_list_model_get_n_items (list);

    for (guint position = 0; position < n_entries; position += 1)
    {
        g_autoptr (NautilusPermissionEntry) entry = g_list_model_get_item (list, position);
        if (entry->permission_value == wanted_permissions)
        {
            return position;
        }
    }

    return GTK_INVALID_LIST_POSITION;
}

static void
update_permission_row (AdwComboRow     *row,
                       PermissionsInfo *permissions_info)
{
    NautilusPropertiesWidget *self = permissions_info->widget;
    PermissionType type;
    PermissionValue permissions_to_show;
    FilterType filter_type;
    gboolean is_folder;
    GListModel *model;
    guint position;

    model = adw_combo_row_get_model (row);

    filter_type = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (row), "filter-type"));
    is_folder = (FOLDERS_ONLY == filter_type);
    type = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (row), "permission-type"));

    permissions_to_show = is_folder ? permissions_info->folder_permissions[type] :
                                      permissions_info->file_permissions[type] & ~PERMISSION_EXEC;

    g_signal_handlers_block_by_func (G_OBJECT (row),
                                     G_CALLBACK (on_permission_row_change),
                                     self);

    position = get_permission_value_list_position (model, permissions_to_show);

    if (position == GTK_INVALID_LIST_POSITION)
    {
        /* configured permissions not listed, create new entry */
        position = g_list_model_get_n_items (model);
        list_store_append_nautilus_permission_entry (G_LIST_STORE (model), permissions_to_show, is_folder);
    }

    adw_combo_row_set_selected (row, position);

    /* Also enable if no files found (for recursive
     *  file changes when only selecting folders) */
    gtk_widget_set_sensitive (GTK_WIDGET (row), is_folder ?
                              permissions_info->can_set_all_folder_permission :
                              permissions_info->can_set_all_file_permission);

    g_signal_handlers_unblock_by_func (G_OBJECT (row),
                                       G_CALLBACK (on_permission_row_change),
                                       self);
}

static void
setup_permissions_combo_row (AdwComboRow    *combo_row,
                             PermissionType  type,
                             FilterType      filter_type)
{
    g_autoptr (GListStore) store = NULL;
    g_autoptr (GtkExpression) expression = NULL;

    store = g_list_store_new (NAUTILUS_TYPE_PERMISSION_ENTRY);
    adw_combo_row_set_model (combo_row, G_LIST_MODEL (store));
    expression = gtk_property_expression_new (NAUTILUS_TYPE_PERMISSION_ENTRY, NULL, "name");
    adw_combo_row_set_expression (combo_row, expression);


    g_object_set_data (G_OBJECT (combo_row), "filter-type", GINT_TO_POINTER (filter_type));
    g_object_set_data (G_OBJECT (combo_row), "permission-type", GINT_TO_POINTER (type));

    if (filter_type == FOLDERS_ONLY)
    {
        if (type != PERMISSION_USER)
        {
            list_store_append_nautilus_permission_entry (store, PERMISSION_NONE, TRUE);
        }
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ, TRUE);
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ | PERMISSION_EXEC, TRUE);
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ | PERMISSION_EXEC | PERMISSION_WRITE, TRUE);
    }
    else
    {
        if (type != PERMISSION_USER)
        {
            list_store_append_nautilus_permission_entry (store, PERMISSION_NONE, FALSE);
        }
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ, FALSE);
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ | PERMISSION_WRITE, FALSE);
    }
}

static gboolean
all_can_get_permissions (GList *file_list)
{
    GList *l;
    for (l = file_list; l != NULL; l = l->next)
    {
        NautilusFile *file;

        file = NAUTILUS_FILE (l->data);

        if (!nautilus_file_can_get_permissions (file))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static GHashTable *
get_initial_permissions (GList *file_list)
{
    GHashTable *ret;
    GList *l;

    ret = g_hash_table_new (g_direct_hash,
                            g_direct_equal);

    for (l = file_list; l != NULL; l = l->next)
    {
        guint32 permissions;
        NautilusFile *file;

        file = NAUTILUS_FILE (l->data);

        permissions = nautilus_file_get_permissions (file);
        g_hash_table_insert (ret, file,
                             GINT_TO_POINTER (permissions));
    }

    return ret;
}

static GListModel *
create_permission_list_model (PermissionType type,
                              FilterType     filter_type)
{
    GListStore *store = g_list_store_new (NAUTILUS_TYPE_PERMISSION_ENTRY);

    if (type != PERMISSION_USER)
    {
        list_store_append_nautilus_permission_entry (store, PERMISSION_NONE, /* unused */ FALSE);
    }

    if (filter_type == FOLDERS_ONLY)
    {
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ, TRUE);
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ | PERMISSION_EXEC, TRUE);
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ | PERMISSION_EXEC | PERMISSION_WRITE, TRUE);
    }
    else
    {
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ, FALSE);
        list_store_append_nautilus_permission_entry (store, PERMISSION_READ | PERMISSION_WRITE, FALSE);
    }

    return G_LIST_MODEL (store);
}

static void
create_permissions_row (NautilusPropertiesWidget *self,
                        AdwComboRow              *row,
                        PermissionType            permission_type,
                        FilterType                filter_type)
{
    g_autoptr (GtkExpression) expression = NULL;
    g_autoptr (GListModel) model = NULL;

    expression = gtk_property_expression_new (NAUTILUS_TYPE_PERMISSION_ENTRY, NULL, "name");
    adw_combo_row_set_expression (row, expression);

    gtk_widget_set_visible (GTK_WIDGET (row), TRUE);

    g_object_set_data (G_OBJECT (row), "permission-type", GINT_TO_POINTER (permission_type));
    g_object_set_data (G_OBJECT (row), "filter-type", GINT_TO_POINTER (filter_type));
    model = create_permission_list_model (permission_type, filter_type);
    adw_combo_row_set_model (row, model);

    self->permission_rows = g_list_prepend (self->permission_rows, row);
    g_signal_connect (row, "notify::selected", G_CALLBACK (on_permission_row_change), self);
}

static void
create_simple_permissions (NautilusPropertiesWidget *self)
{
    FilterType filter_type = files_get_filter_type (self);

    g_assert (filter_type != NO_FILES_OR_FOLDERS);

    setup_ownership_row (self, self->owner_row);
    setup_ownership_row (self, self->group_row);

    if (filter_type == FILES_AND_FOLDERS)
    {
        /* owner */
        create_permissions_row (self, self->owner_folder_access_row,
                                PERMISSION_USER, FOLDERS_ONLY);
        create_permissions_row (self, self->owner_file_access_row,
                                PERMISSION_USER, FILES_ONLY);
        /* group */
        create_permissions_row (self, self->group_folder_access_row,
                                PERMISSION_GROUP, FOLDERS_ONLY);
        create_permissions_row (self, self->group_file_access_row,
                                PERMISSION_GROUP, FILES_ONLY);
        /* others */
        create_permissions_row (self, self->others_folder_access_row,
                                PERMISSION_OTHER, FOLDERS_ONLY);
        create_permissions_row (self, self->others_file_access_row,
                                PERMISSION_OTHER, FILES_ONLY);
    }
    else
    {
        create_permissions_row (self, self->owner_access_row,
                                PERMISSION_USER, filter_type);
        create_permissions_row (self, self->group_access_row,
                                PERMISSION_GROUP, filter_type);
        create_permissions_row (self, self->others_access_row,
                                PERMISSION_OTHER, filter_type);
    }

    /* Connect execution bit switch, independent of whether it will be visible or not. */
    g_signal_connect_swapped (self->execution_row, "notify::active",
                              G_CALLBACK (execution_bit_changed),
                              self);
}

static void
set_recursive_permissions_done (gboolean success,
                                gpointer callback_data)
{
    g_autoptr (NautilusPropertiesWidget) self = NAUTILUS_PROPERTIES_WIDGET (callback_data);
    end_long_operation (self);
}

static void
on_change_permissions_response_cancel (NautilusPropertiesWidget *self)
{
    g_clear_pointer (&self->change_permission_combo_rows, g_list_free);

    adw_dialog_close (self->permissions_dialog);
}

static void
on_change_permissions_response_change (NautilusPropertiesWidget *self)
{
    guint32 file_permission = 0, file_permission_mask = 0;
    guint32 dir_permission = 0, dir_permission_mask = 0;
    guint32 vfs_mask, vfs_new_perm;
    FilterType filter_type;
    GList *l;
    PermissionType type;
    int mask;

    /* Simple mode, minus exec checkbox */
    for (l = self->change_permission_combo_rows; l != NULL; l = l->next)
    {
        AdwComboRow *combo_row = l->data;
        NautilusPermissionEntry *selected = adw_combo_row_get_selected_item (combo_row);

        if (selected == NULL)
        {
            continue;
        }

        type = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (combo_row), "permission-type"));
        filter_type = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (combo_row), "filter-type"));

        vfs_new_perm = permission_to_vfs (type, selected->permission_value);

        mask = PERMISSION_READ | PERMISSION_WRITE;
        if (filter_type == FOLDERS_ONLY)
        {
            mask |= PERMISSION_EXEC;
        }
        vfs_mask = permission_to_vfs (type, mask);

        if (filter_type == FOLDERS_ONLY)
        {
            dir_permission_mask |= vfs_mask;
            dir_permission |= vfs_new_perm;
        }
        else
        {
            file_permission_mask |= vfs_mask;
            file_permission |= vfs_new_perm;
        }
    }

    for (l = self->files; l != NULL; l = l->next)
    {
        NautilusFile *file;

        file = NAUTILUS_FILE (l->data);

        if (nautilus_file_is_directory (file) &&
            nautilus_file_can_set_permissions (file))
        {
            g_autofree gchar *uri = NULL;

            uri = nautilus_file_get_uri (file);
            start_long_operation (self);
            g_object_ref (self);
            nautilus_file_set_permissions_recursive (uri,
                                                     file_permission,
                                                     file_permission_mask,
                                                     dir_permission,
                                                     dir_permission_mask,
                                                     set_recursive_permissions_done,
                                                     self);
        }
    }
    g_clear_pointer (&self->change_permission_combo_rows, g_list_free);
    adw_dialog_close (self->permissions_dialog);
}

static void
set_active_from_umask (AdwComboRow    *combo_row,
                       PermissionType  type,
                       FilterType      filter_type)
{
    GListModel *model = adw_combo_row_get_model (combo_row);
    mode_t initial;
    mode_t mask;
    mode_t p;
    PermissionValue perm;

    if (filter_type == FOLDERS_ONLY)
    {
        initial = (S_IRWXU | S_IRWXG | S_IRWXO);
    }
    else
    {
        initial = (S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH);
    }

    umask (mask = umask (0));

    p = ~mask & initial;

    if (type == PERMISSION_USER)
    {
        p &= ~(S_IRWXG | S_IRWXO);
        if ((p & S_IRWXU) == S_IRWXU)
        {
            perm = PERMISSION_READ | PERMISSION_EXEC | PERMISSION_WRITE;
        }
        else if ((p & (S_IRUSR | S_IWUSR)) == (S_IRUSR | S_IWUSR))
        {
            perm = PERMISSION_READ | PERMISSION_WRITE;
        }
        else if ((p & (S_IRUSR | S_IXUSR)) == (S_IRUSR | S_IXUSR))
        {
            perm = PERMISSION_READ | PERMISSION_EXEC;
        }
        else if ((p & S_IRUSR) == S_IRUSR)
        {
            perm = PERMISSION_READ;
        }
        else
        {
            perm = PERMISSION_NONE;
        }
    }
    else if (type == PERMISSION_GROUP)
    {
        p &= ~(S_IRWXU | S_IRWXO);
        if ((p & S_IRWXG) == S_IRWXG)
        {
            perm = PERMISSION_READ | PERMISSION_EXEC | PERMISSION_WRITE;
        }
        else if ((p & (S_IRGRP | S_IWGRP)) == (S_IRGRP | S_IWGRP))
        {
            perm = PERMISSION_READ | PERMISSION_WRITE;
        }
        else if ((p & (S_IRGRP | S_IXGRP)) == (S_IRGRP | S_IXGRP))
        {
            perm = PERMISSION_READ | PERMISSION_EXEC;
        }
        else if ((p & S_IRGRP) == S_IRGRP)
        {
            perm = PERMISSION_READ;
        }
        else
        {
            perm = PERMISSION_NONE;
        }
    }
    else
    {
        p &= ~(S_IRWXU | S_IRWXG);
        if ((p & S_IRWXO) == S_IRWXO)
        {
            perm = PERMISSION_READ | PERMISSION_EXEC | PERMISSION_WRITE;
        }
        else if ((p & (S_IROTH | S_IWOTH)) == (S_IROTH | S_IWOTH))
        {
            perm = PERMISSION_READ | PERMISSION_WRITE;
        }
        else if ((p & (S_IROTH | S_IXOTH)) == (S_IROTH | S_IXOTH))
        {
            perm = PERMISSION_READ | PERMISSION_EXEC;
        }
        else if ((p & S_IROTH) == S_IROTH)
        {
            perm = PERMISSION_READ;
        }
        else
        {
            perm = PERMISSION_NONE;
        }
    }

    for (guint i = 0; i < g_list_model_get_n_items (model); i++)
    {
        g_autoptr (NautilusPermissionEntry) entry = g_list_model_get_item (model, i);

        if (entry->permission_value == perm)
        {
            adw_combo_row_set_selected (combo_row, i);
            break;
        }
    }
}

static gboolean
on_change_permissions_close (GtkWidget *widget,
                             GVariant  *args,
                             gpointer   user_data)
{
    on_change_permissions_response_cancel (NAUTILUS_PROPERTIES_WIDGET (user_data));

    return TRUE;
}

static void
on_change_permissions_clicked (NautilusPropertiesWidget *self)
{
    AdwComboRow *combo_row;
    GtkButton *cancel_button, *change_button;
    GtkShortcut *esc_shortcut;
    GtkShortcutAction *cb_action;
    g_autoptr (GtkBuilder) change_permissions_builder = NULL;

    change_permissions_builder = gtk_builder_new_from_resource ("/org/gnome/nautilus/ui/nautilus-file-properties-change-permissions.ui");

    self->permissions_dialog = ADW_DIALOG (gtk_builder_get_object (change_permissions_builder, "change_permissions_dialog"));

    /* Owner Permissions */
    combo_row = ADW_COMBO_ROW (gtk_builder_get_object (change_permissions_builder, "file_owner_combo_row"));
    setup_permissions_combo_row (combo_row, PERMISSION_USER, FILES_ONLY);
    self->change_permission_combo_rows = g_list_prepend (self->change_permission_combo_rows,
                                                         combo_row);
    set_active_from_umask (combo_row, PERMISSION_USER, FILES_ONLY);

    combo_row = ADW_COMBO_ROW (gtk_builder_get_object (change_permissions_builder, "folder_owner_combo_row"));
    setup_permissions_combo_row (combo_row, PERMISSION_USER, FOLDERS_ONLY);
    self->change_permission_combo_rows = g_list_prepend (self->change_permission_combo_rows,
                                                         combo_row);
    set_active_from_umask (combo_row, PERMISSION_USER, FOLDERS_ONLY);

    /* Group Permissions */
    combo_row = ADW_COMBO_ROW (gtk_builder_get_object (change_permissions_builder, "file_group_combo_row"));
    setup_permissions_combo_row (combo_row, PERMISSION_GROUP, FILES_ONLY);
    self->change_permission_combo_rows = g_list_prepend (self->change_permission_combo_rows,
                                                         combo_row);
    set_active_from_umask (combo_row, PERMISSION_GROUP, FILES_ONLY);

    combo_row = ADW_COMBO_ROW (gtk_builder_get_object (change_permissions_builder, "folder_group_combo_row"));
    setup_permissions_combo_row (combo_row, PERMISSION_GROUP, FOLDERS_ONLY);
    self->change_permission_combo_rows = g_list_prepend (self->change_permission_combo_rows,
                                                         combo_row);
    set_active_from_umask (combo_row, PERMISSION_GROUP, FOLDERS_ONLY);

    /* Others Permissions */
    combo_row = ADW_COMBO_ROW (gtk_builder_get_object (change_permissions_builder, "file_other_combo_row"));
    setup_permissions_combo_row (combo_row, PERMISSION_OTHER, FILES_ONLY);
    self->change_permission_combo_rows = g_list_prepend (self->change_permission_combo_rows,
                                                         combo_row);
    set_active_from_umask (combo_row, PERMISSION_OTHER, FILES_ONLY);

    combo_row = ADW_COMBO_ROW (gtk_builder_get_object (change_permissions_builder, "folder_other_combo_row"));
    setup_permissions_combo_row (combo_row, PERMISSION_OTHER, FOLDERS_ONLY);
    self->change_permission_combo_rows = g_list_prepend (self->change_permission_combo_rows,
                                                         combo_row);
    set_active_from_umask (combo_row, PERMISSION_OTHER, FOLDERS_ONLY);

    cancel_button = GTK_BUTTON (gtk_builder_get_object (change_permissions_builder, "cancel_button"));
    change_button = GTK_BUTTON (gtk_builder_get_object (change_permissions_builder, "change_button"));

    g_signal_connect_swapped (cancel_button, "clicked",
                              G_CALLBACK (on_change_permissions_response_cancel),
                              self);
    g_signal_connect_swapped (change_button, "clicked",
                              G_CALLBACK (on_change_permissions_response_change),
                              self);

    esc_shortcut = GTK_SHORTCUT (gtk_builder_get_object (change_permissions_builder, "esc_shortcut"));
    cb_action = gtk_callback_action_new ((GtkShortcutFunc) on_change_permissions_close,
                                         self, NULL);
    gtk_shortcut_set_action (esc_shortcut, cb_action);

    nautilus_dialog_present (self->permissions_dialog, GTK_WIDGET (self));
}

static void
setup_permissions_page (NautilusPropertiesWidget *self)
{
    self->initial_permissions = NULL;

    if (all_can_get_permissions (self->files))
    {
        self->initial_permissions = get_initial_permissions (self->files);
        self->has_recursive_apply = files_has_changable_permissions_directory (self);

        gtk_stack_set_visible_child_name (GTK_STACK (self->permissions_stack), "permissions-box");
        create_simple_permissions (self);

#ifdef HAVE_SELINUX
        gtk_widget_set_visible (self->security_context_group, TRUE);
        add_updatable_row (self, self->security_context_row, "selinux_context");
#endif

        if (self->has_recursive_apply)
        {
            gtk_widget_set_visible (self->change_permissions_enclosed_files_group, TRUE);
        }
    }
    else
    {
        /*
         *  This if block only gets executed if its a single file window,
         *  in which case the label text needs to be different from the
         *  default label text. The default label text for a multifile
         *  window is set in nautilus-properties-widget.blp so no else block.
         */
        if (!is_multi_file_window (self))
        {
            g_autofree gchar *prompt_text = NULL;

            prompt_text = g_markup_printf_escaped (_("The permissions of “%s” could not be determined."),
                                                   nautilus_file_get_display_name (get_file (self)));
            adw_status_page_set_description (ADW_STATUS_PAGE (self->unknown_permissions_page), prompt_text);
        }

        gtk_stack_set_visible_child_name (GTK_STACK (self->permissions_stack), "permission-indeterminable");
    }
}

static void
refresh_extension_model_pages (NautilusPropertiesWidget *self)
{
    g_autoptr (GListStore) extensions_list = g_list_store_new (NAUTILUS_TYPE_PROPERTIES_MODEL);
    g_autolist (NautilusPropertiesModel) all_models = NULL;
    g_autolist (GObject) providers =
        nautilus_module_get_extensions_for_type (NAUTILUS_TYPE_PROPERTIES_MODEL_PROVIDER);

    for (GList *l = providers; l != NULL; l = l->next)
    {
        GList *models = nautilus_properties_model_provider_get_models (l->data, self->files);

        all_models = g_list_concat (all_models, models);
    }

    for (GList *l = all_models; l != NULL; l = l->next)
    {
        g_list_store_append (extensions_list, NAUTILUS_PROPERTIES_MODEL (l->data));
    }

    gtk_widget_set_visible (self->extension_models_group,
                            g_list_model_get_n_items (G_LIST_MODEL (extensions_list)) > 0);

    gtk_list_box_bind_model (GTK_LIST_BOX (self->extension_models_list_box),
                             G_LIST_MODEL (extensions_list),
                             (GtkListBoxCreateWidgetFunc) add_extension_model_page,
                             self,
                             NULL);
    g_set_object (&self->extensions_list, extensions_list);
}

static gboolean
should_show_permissions (NautilusPropertiesWidget *self)
{
    GList *l;

    /* Don't show permissions for Trash since they're not really file system
     * objects.
     */
    for (l = self->files; l != NULL; l = l->next)
    {
        if (nautilus_file_is_in_trash (NAUTILUS_FILE (l->data)))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static void
file_changed_callback (NautilusFile *file,
                       gpointer      user_data)
{
    NautilusPropertiesWidget *self = NAUTILUS_PROPERTIES_WIDGET (user_data);

    if (!g_list_find (self->changed_files, file))
    {
        nautilus_file_ref (file);
        self->changed_files = g_list_prepend (self->changed_files, file);
        schedule_files_update (self);
    }
}

static void
setup_properties_widget (NautilusPropertiesWidget *self)
{
    /* ZFS dataset mountpoint: skip the recursive deep count (it crosses into
     * child datasets) and show the instant dataset size instead. */
    self->zfs_defer_deep_count = zfs_is_dataset_mountpoint_folder (self);

    for (NautilusFileList *l = self->files; l != NULL; l = l->next)
    {
        NautilusFile *file;
        NautilusFileAttributes attributes;

        file = NAUTILUS_FILE (l->data);

        attributes = NAUTILUS_FILE_ATTRIBUTES_FOR_ICON;
        /* No NAUTILUS_FILE_ATTRIBUTE_DEEP_COUNTS: Properties never walks folders;
         * folder counts come from user.ammonite.* xattrs only. */

        nautilus_file_monitor_add (file, &self->files, attributes);
        g_signal_connect_object (NAUTILUS_FILE (l->data),
                                 "changed",
                                 G_CALLBACK (file_changed_callback),
                                 G_OBJECT (self),
                                 0);
    }

    /* Create the pages. */
    setup_basic_page (self);

    if (should_show_permissions (self))
    {
        setup_permissions_page (self);
        gtk_widget_set_visible (self->permissions_navigation_row, TRUE);
    }

    if (should_show_emblems (self))
    {
        setup_emblems_page (self);
    }

    gtk_widget_set_visible (self->background_row, should_show_folder_background (self));

    setup_zfs_page (self);
    setup_nanny_pages (self);

    if (should_show_exectution_switch (self))
    {
        gtk_widget_set_visible (GTK_WIDGET (self->execution_row), TRUE);
    }

    /* Update from initial state */
    properties_widget_update (self, NULL);
}

#define DEFAULT_PROPERTIES_WIDTH 480

static void
properties_files_are_ready (GList    *file_list,
                            gpointer  data)
{
    const char * const main_tag[] = {"main"};
    NautilusPropertiesWidget *self = data;

    setup_properties_widget (self);

    self->handle = NULL;
    /* Show main page */
    adw_navigation_view_replace_with_tags (self->nav_view, main_tag, 1);

    if (!self->presented)
    {
        return;
    }

    int width = self->dialog != NULL
                ? adw_dialog_get_content_width (self->dialog)
                : DEFAULT_PROPERTIES_WIDTH;
    int natural_height;

    gtk_widget_measure (GTK_WIDGET (self), GTK_ORIENTATION_VERTICAL, width,
                        NULL, &natural_height, NULL, NULL);

    if (self->dialog != NULL)
    {
        adw_dialog_set_content_height (self->dialog, natural_height);
    }
    else
    {
        gtk_window_set_default_size (get_parent_window (self),
                                     DEFAULT_PROPERTIES_WIDTH,
                                     natural_height);
    }
}

static NautilusPropertiesWidget *
properties_widget_new (NautilusFileList *files)
{
    NautilusPropertiesWidget *self =
        NAUTILUS_PROPERTIES_WIDGET (g_object_new (NAUTILUS_TYPE_PROPERTIES_WIDGET, NULL));

    for (GList *l = files; l != NULL; l = l->next)
    {
        NautilusFile *file = l->data;

        if (nautilus_file_is_in_recent (file))
        {
            g_autofree char *uri = nautilus_file_get_activation_uri (file);

            self->files = g_list_prepend (self->files, nautilus_file_get_by_uri (uri));
        }
        else
        {
            self->files = g_list_prepend (self->files, nautilus_file_ref (file));
        }
    }

    self->files = g_list_reverse (self->files);

    nautilus_file_list_call_when_ready (self->files,
                                        NAUTILUS_FILE_ATTRIBUTE_INFO |
                                        NAUTILUS_FILE_ATTRIBUTES_FOR_ICON,
                                        &self->handle,
                                        properties_files_are_ready,
                                        self);

    return self;
}

static GtkWindow *
create_properties_window (GtkWidget *content)
{
    g_autoptr (GtkBuilder) builder = gtk_builder_new_from_resource (
        "/org/gnome/nautilus/ui/nautilus-properties-window.ui");
    AdwWindow *window = ADW_WINDOW (gtk_builder_get_object (builder, "properties_window"));

    adw_window_set_content (window, GTK_WIDGET (content));

    return GTK_WINDOW (window);
}

GtkWindow *
nautilus_properties_present_window (NautilusFileList *files,
                                    const char       *startup_id)
{
    g_return_val_if_fail (files != NULL, NULL);

    NautilusPropertiesWidget *self = properties_widget_new (files);
    GtkWindow *window = create_properties_window (GTK_WIDGET (self));

    g_signal_connect_swapped (self, "hide-properties", G_CALLBACK (gtk_window_close), window);

    if (startup_id != NULL)
    {
        gtk_window_set_startup_id (window, startup_id);
    }

    gtk_window_present (window);
    self->presented = TRUE;

    return window;
}

void
nautilus_properties_present_dialog (NautilusFileList *files,
                                    GtkWidget        *parent_widget)
{
    g_return_if_fail (files != NULL);
    g_return_if_fail (GTK_IS_WIDGET (parent_widget));

    if (nautilus_dialog_parent_widget (parent_widget) == NULL || nautilus_dialogs_detached ())
    {
        /* From the desktop window, or when org.gnome.mutter attach-modal-dialogs
         * is false (Ammonite default): a standalone, draggable window at normal
         * stacking order instead of a sheet inside the parent window. The
         * pop-out button stays hidden: it is already a window. */
        GtkWindow *window = nautilus_properties_present_window (files, NULL);

        /* Keep the app alive while this window is open, even if the main
         * window it was opened from is closed (same as the pop-out path). */
        g_application_hold (g_application_get_default ());
        g_signal_connect_swapped (window, "destroy",
                                  G_CALLBACK (g_application_release),
                                  g_application_get_default ());
        return;
    }

    NautilusPropertiesWidget *self = properties_widget_new (files);
    AdwDialog *dialog = adw_dialog_new ();

    adw_dialog_set_content_width (dialog, DEFAULT_PROPERTIES_WIDTH);
    adw_dialog_set_child (dialog, GTK_WIDGET (self));
    g_signal_connect_object (self, "hide-properties",
                             G_CALLBACK (adw_dialog_force_close), dialog,
                             G_CONNECT_SWAPPED);

    self->dialog = dialog;
    gtk_widget_set_visible (self->popout_button, TRUE);

    nautilus_dialog_present (dialog, parent_widget);
    self->presented = TRUE;
}

static void
close_popout_window (gpointer user_data)
{
    GtkWindow *window = user_data;

    gtk_window_close (window);
    g_application_release (g_application_get_default ());
}

static gboolean
close_request_popout_window (gpointer user_data)
{
    GtkWindow *window = GTK_WINDOW (user_data);

    close_popout_window (window);

    return FALSE;
}

static void
popout_window_clicked (NautilusPropertiesWidget *self)
{
    GtkWidget *previous_container;

    /* Drop from previous container */
    if (self->dialog != NULL)
    {
        adw_dialog_set_child (self->dialog, NULL);
        previous_container = GTK_WIDGET (self->dialog);
    }
    else
    {
        AdwWindow *old_window = ADW_WINDOW (get_parent_window (self));

        adw_window_set_content (old_window, NULL);
        previous_container = GTK_WIDGET (old_window);
    }

    GtkWindow *new_window = create_properties_window (GTK_WIDGET (self));

    gtk_window_set_display (new_window, gtk_widget_get_display (previous_container));
    self->dialog = NULL;
    gtk_widget_set_visible (self->popout_button, FALSE);
    g_application_hold (g_application_get_default ());

    /* Cleanup previous container, then connect new one */
    g_signal_emit (self, signals[HIDE], 0);
    g_signal_connect_swapped (self, "hide-properties",
                              G_CALLBACK (close_popout_window), new_window);
    g_signal_connect (new_window, "close-request",
                      G_CALLBACK (close_request_popout_window), NULL);

    gtk_window_present (new_window);
}

static void
real_dispose (GObject *object)
{
    G_OBJECT_CLASS (nautilus_properties_widget_parent_class)->dispose (object);

    NautilusPropertiesWidget *self;

    self = NAUTILUS_PROPERTIES_WIDGET (object);

    unschedule_or_cancel_group_change (self);
    unschedule_or_cancel_owner_change (self);

    g_clear_pointer (&self->custom_icon_for_undo, g_free);
    g_clear_pointer (&self->handle, nautilus_file_list_cancel_call_when_ready);

    g_list_foreach (self->files,
                    (GFunc) nautilus_file_monitor_remove,
                    &self->files);
    g_clear_list (&self->files, (GDestroyNotify) nautilus_file_unref);

    g_clear_list (&self->changed_files, (GDestroyNotify) nautilus_file_unref);

    g_clear_handle_id (&self->deep_count_spinner_timeout_id, g_source_remove);

    while (self->deep_count_files)
    {
        stop_deep_count_for_file (self, self->deep_count_files->data);
    }

    g_clear_list (&self->permission_rows, NULL);

    g_clear_list (&self->change_permission_combo_rows, NULL);

    g_clear_pointer (&self->initial_permissions, g_hash_table_destroy);

    g_clear_list (&self->value_labels, NULL);
    g_clear_list (&self->value_rows, NULL);

    g_clear_handle_id (&self->update_directory_contents_timeout_id, g_source_remove);
    g_clear_handle_id (&self->update_files_timeout_id, g_source_remove);
    g_clear_handle_id (&self->emblems_busy_timeout_id, g_source_remove);
    g_clear_list (&self->emblem_rows, NULL);

    if (self->zfs_cancellable != NULL)
    {
        g_cancellable_cancel (self->zfs_cancellable);
    }
    if (self->zfs_process != NULL)
    {
        g_subprocess_force_exit (self->zfs_process);
    }
    g_clear_object (&self->zfs_process);
    g_clear_object (&self->zfs_cancellable);

    if (self->zfs_snap_cancellable != NULL)
    {
        g_cancellable_cancel (self->zfs_snap_cancellable);
    }
    if (self->zfs_snap_process != NULL)
    {
        g_subprocess_force_exit (self->zfs_snap_process);
    }
    g_clear_object (&self->zfs_snap_process);
    g_clear_object (&self->zfs_snap_cancellable);

    if (self->versions_cancellable != NULL)
    {
        g_cancellable_cancel (self->versions_cancellable);
    }
    g_clear_object (&self->versions_cancellable);

    gtk_widget_dispose_template (GTK_WIDGET (self), NAUTILUS_TYPE_PROPERTIES_WIDGET);
}

static void
real_finalize (GObject *object)
{
    NautilusPropertiesWidget *self;

    self = NAUTILUS_PROPERTIES_WIDGET (object);

    g_free (self->mime_type);
    g_free (self->device_identifier);
    g_free (self->zfs_mount_path);
    g_free (self->zfs_item_path);
    g_free (self->zfs_size_text);
    g_free (self->meta_mount_root);
    g_free (self->meta_relpath);
    g_free (self->meta_item_path);
    g_clear_object (&self->extensions_list);

    G_OBJECT_CLASS (nautilus_properties_widget_parent_class)->finalize (object);
}

/* icon selection callback to set the image of the file object to the selected file */
static void
set_icon (NautilusPropertiesWidget *self,
          const char               *icon_uri)
{
    g_autofree gchar *icon_path = NULL;

    g_assert (icon_uri != NULL);
    g_assert (NAUTILUS_IS_PROPERTIES_WIDGET (self));

    icon_path = g_filename_from_uri (icon_uri, NULL, NULL);
    /* we don't allow remote URIs */
    if (icon_path != NULL)
    {
        NautilusFile *file = get_file (self);

        if (file != NULL && !nautilus_file_is_gone (file))
        {
            g_autoptr (GFile) file_location = nautilus_file_get_location (file);
            g_autoptr (GFile) icon_location = g_file_new_for_uri (icon_uri);
            /* ’Tis a little bit of a misnomer. Actually a path. */
            g_autofree gchar *real_icon_uri = g_file_get_relative_path (file_location,
                                                                        icon_location);

            if (real_icon_uri == NULL)
            {
                real_icon_uri = g_strdup (icon_uri);
            }

            nautilus_file_set_metadata (file, NAUTILUS_METADATA_KEY_CUSTOM_ICON, NULL, real_icon_uri);
        }
    }
}

static void
custom_icon_file_chooser_response_cb (GtkFileDialog            *dialog,
                                      GAsyncResult             *result,
                                      NautilusPropertiesWidget *self)
{
    g_autoptr (GError) error = NULL;
    g_autoptr (GFile) location = gtk_file_dialog_open_finish (dialog, result, &error);

    if (location != NULL)
    {
        g_autofree gchar *uri = g_file_get_uri (location);
        set_icon (self, uri);
    }
    else if (error != NULL &&
             !g_error_matches (error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
    {
        g_warning ("Error while choosing an icon: %s", error->message);
    }
}

static void
select_image_button_callback (GtkWidget                *widget,
                              NautilusPropertiesWidget *self)
{
    g_autoptr (GtkFileDialog) dialog = gtk_file_dialog_new ();
    g_autoptr (GtkFileFilter) filter = gtk_file_filter_new ();
    NautilusFile *file = get_file (self);

    gtk_file_dialog_set_title (dialog, _("Select Custom Icon"));
    gtk_file_dialog_set_accept_label (dialog, _("_Select"));

    gtk_file_filter_add_pixbuf_formats (filter);
    gtk_file_dialog_set_default_filter (dialog, filter);

    /* it's likely that the user wants to pick an icon that is inside a local directory */
    if (nautilus_file_is_directory (file))
    {
        g_autoptr (GFile) image_location = NULL;

        image_location = nautilus_file_get_location (file);

        if (image_location != NULL)
        {
            gtk_file_dialog_set_initial_folder (dialog, image_location);
        }
    }

    gtk_file_dialog_open (dialog,
                          get_parent_window (self),
                          NULL,
                          (GAsyncReadyCallback) custom_icon_file_chooser_response_cb,
                          self);
}

static void
nautilus_properties_widget_class_init (NautilusPropertiesWidgetClass *klass)
{
    GtkWidgetClass *widget_class;
    GObjectClass *oclass;

    widget_class = GTK_WIDGET_CLASS (klass);
    oclass = G_OBJECT_CLASS (klass);
    oclass->dispose = real_dispose;
    oclass->finalize = real_finalize;

    signals[HIDE] = g_signal_new ("hide-properties",
                                  G_TYPE_FROM_CLASS (klass),
                                  G_SIGNAL_RUN_LAST,
                                  0,
                                  NULL, NULL,
                                  g_cclosure_marshal_VOID__VOID,
                                  G_TYPE_NONE, 0);

    gtk_widget_class_set_template_from_resource (widget_class, "/org/gnome/nautilus/ui/nautilus-properties-widget.ui");

    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, toast_overlay);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, nav_view);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, icon_stack);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, icon_image);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, icon_overlay);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, select_icon_button);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, reset_icon_button);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, star_button);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, popout_button);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, name_value_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, type_value_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, type_file_system_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, size_value_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, contents_box);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, contents_value_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, contents_spinner);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, disk_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, volume_usage_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, disk_space_level_bar);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, disk_space_used_value);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, disk_space_free_value);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, disk_space_capacity_value);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, open_in_disks_button_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, locations_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, link_target_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, parent_folder_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, trashed_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, trashed_on_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, original_folder_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, times_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, modified_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, created_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, accessed_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, permissions_navigation_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, permissions_value_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, emblems_navigation_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, background_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_navigation_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_dataset_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_mountpoint_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_scope_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_compression_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_compressratio_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_recordsize_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_atime_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_dedup_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_encryption_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_snapdir_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_used_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_referenced_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_available_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_quota_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_refquota_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, zfs_snapshots_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, contents_count_button);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, emblems_value_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, emblems_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, extension_models_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, extension_models_list_box);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, free_space_value_label);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, permissions_stack);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, owner_permission_banner);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, unknown_permissions_page);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, owner_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, owner_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, owner_folder_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, owner_file_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, group_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, group_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, group_folder_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, group_file_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, others_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, others_folder_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, others_file_access_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, execution_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, security_context_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, security_context_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, change_permissions_enclosed_files_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, extension_list_box);

    gtk_widget_class_bind_template_callback (widget_class, star_clicked);
    gtk_widget_class_bind_template_callback (widget_class, popout_window_clicked);
    gtk_widget_class_bind_template_callback (widget_class, open_in_disks);
    gtk_widget_class_bind_template_callback (widget_class, open_parent_folder);
    gtk_widget_class_bind_template_callback (widget_class, open_link_target);
    gtk_widget_class_bind_template_callback (widget_class, navigate_permissions_page);
    gtk_widget_class_bind_template_callback (widget_class, navigate_emblems_page);
    gtk_widget_class_bind_template_callback (widget_class, open_folder_background);
    gtk_widget_class_bind_template_callback (widget_class, navigate_zfs_page);
    gtk_widget_class_bind_template_callback (widget_class, navigate_nanny_page);
    gtk_widget_class_bind_template_callback (widget_class, navigate_annotations_page);
    gtk_widget_class_bind_template_callback (widget_class, navigate_versions_page);
    gtk_widget_class_bind_template_callback (widget_class, save_annotation);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, nanny_stats_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, nanny_stats_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, annotations_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, annotation_group);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, annotation_note_view);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, annotation_tags_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, annotation_save_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, versions_row);
    gtk_widget_class_bind_template_child (widget_class, NautilusPropertiesWidget, versions_group);
    gtk_widget_class_bind_template_callback (widget_class, contents_count_button_clicked);
    gtk_widget_class_bind_template_callback (widget_class, clear_emblems);
    gtk_widget_class_bind_template_callback (widget_class, reset_icon);
    gtk_widget_class_bind_template_callback (widget_class, select_image_button_callback);
    gtk_widget_class_bind_template_callback (widget_class, on_change_permissions_clicked);
}

static void
nautilus_properties_widget_init (NautilusPropertiesWidget *self)
{
    gtk_widget_init_template (GTK_WIDGET (self));
}
