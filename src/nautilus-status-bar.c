/* Ammonite: classic GNOME 2 style status bar.
 *
 * Layout: [ N items · Free space: X ]  (right aligned)
 *
 * The bar follows the :window-slot it is given (the window's active slot):
 * the text shows the item count of the folder, or the selection summary,
 * followed by the free space of the folder's filesystem (queried async).
 * The classic GNOME 2 parent-folder popup that used to sit at the left was
 * removed at David's request (2026-12-11); the sidebar and path bar navigate.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <config.h>

#include "nautilus-status-bar.h"

#include <glib/gi18n.h>

#include "nautilus-file.h"
#include "nautilus-files-view.h"
#include "nautilus-view-model.h"
#include "nautilus-window-slot.h"

struct _NautilusStatusBar
{
    GtkBox parent_instance;

    GtkWidget *status_label;

    NautilusWindowSlot *window_slot;     /* weak, see on_slot_destroyed() */
    NautilusViewModel *tracked_model;    /* weak */
    GFile *free_space_location;
    GCancellable *free_space_cancellable;
    gboolean free_space_known;
    guint64 free_space;
    guint update_idle_id;
};

enum
{
    PROP_WINDOW_SLOT = 1,
    N_PROPS
};

static GParamSpec *properties[N_PROPS];

G_DEFINE_FINAL_TYPE (NautilusStatusBar, nautilus_status_bar, GTK_TYPE_BOX)

static void update_free_space (NautilusStatusBar *self);

/* ---- status text ------------------------------------------------------- */

static char *
build_count_text (NautilusStatusBar *self)
{
    NautilusFilesView *view = self->window_slot != NULL ?
                              nautilus_window_slot_get_current_view (self->window_slot) : NULL;
    GList *selection = self->window_slot != NULL ?
                       nautilus_window_slot_get_selection (self->window_slot) : NULL;
    guint n_selected = g_list_length (selection);

    if (n_selected > 0)
    {
        guint64 size = 0;
        gboolean size_known = FALSE;
        g_autofree char *size_text = NULL;

        for (GList *l = selection; l != NULL; l = l->next)
        {
            NautilusFile *file = l->data;

            if (!nautilus_file_is_directory (file))
            {
                goffset file_size = nautilus_file_get_size (file);

                if (file_size >= 0)
                {
                    size += file_size;
                    size_known = TRUE;
                }
            }
        }

        if (size_known)
        {
            size_text = g_format_size (size);
        }

        if (n_selected == 1)
        {
            const char *name = nautilus_file_get_display_name (selection->data);

            if (size_text != NULL)
            {
                /* Translators: first is a file name, second a size like "1.4 MB" */
                return g_strdup_printf (_("“%s” selected (%s)"), name, size_text);
            }
            return g_strdup_printf (_("“%s” selected"), name);
        }

        if (size_text != NULL)
        {
            /* Translators: second is a size like "1.4 MB" */
            return g_strdup_printf (ngettext ("%'u item selected (%s)",
                                              "%'u items selected (%s)",
                                              n_selected),
                                    n_selected, size_text);
        }
        return g_strdup_printf (ngettext ("%'u item selected",
                                          "%'u items selected",
                                          n_selected),
                                n_selected);
    }

    if (view == NULL || nautilus_files_view_is_loading (view))
    {
        return g_strdup (_("Loading…"));
    }
    else
    {
        NautilusViewModel *model = nautilus_files_view_get_private_model (view);
        guint n_items = model != NULL ? g_list_model_get_n_items (G_LIST_MODEL (model)) : 0;

        return g_strdup_printf (ngettext ("%'u item", "%'u items", n_items), n_items);
    }
}

static void
update_status_text (NautilusStatusBar *self)
{
    g_autofree char *count_text = build_count_text (self);
    g_autofree char *text = NULL;

    if (self->free_space_known)
    {
        g_autofree char *free_text = g_format_size (self->free_space);

        /* Translators: first is the item/selection summary, second a size like "412.3 GB" */
        text = g_strdup_printf (_("%s  •  Free space: %s"), count_text, free_text);
    }
    else
    {
        text = g_steal_pointer (&count_text);
    }

    gtk_label_set_text (GTK_LABEL (self->status_label), text);
}

static gboolean
update_idle_cb (gpointer user_data)
{
    NautilusStatusBar *self = user_data;

    self->update_idle_id = 0;
    update_status_text (self);

    return G_SOURCE_REMOVE;
}

/* Item-count changes can arrive in large bursts while a folder loads, so
 * coalesce them into one label update per main-loop iteration. */
static void
schedule_status_update (NautilusStatusBar *self)
{
    if (self->update_idle_id == 0)
    {
        self->update_idle_id = g_idle_add_full (G_PRIORITY_LOW, update_idle_cb, self, NULL);
    }
}

/* ---- free space (async) ------------------------------------------------ */

static void
free_space_ready_cb (GObject      *source,
                     GAsyncResult *result,
                     gpointer      user_data)
{
    g_autoptr (GError) error = NULL;
    g_autoptr (GFileInfo) info = g_file_query_filesystem_info_finish (G_FILE (source), result, &error);
    NautilusStatusBar *self;

    /* Cancelled: the bar may already be gone, do not touch it. */
    if (g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
        return;
    }

    self = NAUTILUS_STATUS_BAR (user_data);
    if (info != NULL && g_file_info_has_attribute (info, G_FILE_ATTRIBUTE_FILESYSTEM_FREE))
    {
        self->free_space = g_file_info_get_attribute_uint64 (info, G_FILE_ATTRIBUTE_FILESYSTEM_FREE);
        self->free_space_known = TRUE;
    }
    else
    {
        self->free_space_known = FALSE;
    }

    update_status_text (self);
}

static void
update_free_space (NautilusStatusBar *self)
{
    GFile *location = self->window_slot != NULL ?
                      nautilus_window_slot_get_location (self->window_slot) : NULL;

    if (self->free_space_cancellable != NULL)
    {
        g_cancellable_cancel (self->free_space_cancellable);
        g_clear_object (&self->free_space_cancellable);
    }

    g_clear_object (&self->free_space_location);
    self->free_space_known = FALSE;

    if (location != NULL &&
        !g_file_has_uri_scheme (location, "search") &&
        !g_file_has_uri_scheme (location, "recent") &&
        !g_file_has_uri_scheme (location, "starred") &&
        !g_file_has_uri_scheme (location, "x-nautilus-desktop"))
    {
        self->free_space_location = g_object_ref (location);
        self->free_space_cancellable = g_cancellable_new ();
        g_file_query_filesystem_info_async (location,
                                            G_FILE_ATTRIBUTE_FILESYSTEM_FREE,
                                            G_PRIORITY_LOW,
                                            self->free_space_cancellable,
                                            free_space_ready_cb,
                                            self);
    }

    update_status_text (self);
}

/* ---- slot tracking ------------------------------------------------------ */

static void
on_model_items_changed (NautilusStatusBar *self)
{
    schedule_status_update (self);
}

static void
on_tracked_model_finalized (gpointer  data,
                            GObject  *where_the_object_was)
{
    NautilusStatusBar *self = data;

    self->tracked_model = NULL;
}

static void
track_current_model (NautilusStatusBar *self)
{
    NautilusFilesView *view = self->window_slot != NULL ?
                              nautilus_window_slot_get_current_view (self->window_slot) : NULL;
    NautilusViewModel *model = view != NULL ? nautilus_files_view_get_private_model (view) : NULL;

    if (model == self->tracked_model)
    {
        return;
    }

    if (self->tracked_model != NULL)
    {
        g_signal_handlers_disconnect_by_func (self->tracked_model, on_model_items_changed, self);
        g_object_weak_unref (G_OBJECT (self->tracked_model), on_tracked_model_finalized, self);
        self->tracked_model = NULL;
    }

    if (model != NULL)
    {
        self->tracked_model = model;
        g_object_weak_ref (G_OBJECT (model), on_tracked_model_finalized, self);
        g_signal_connect_swapped (model, "items-changed", G_CALLBACK (on_model_items_changed), self);
    }
}

static void
on_slot_location_changed (NautilusStatusBar *self)
{
    track_current_model (self);
    update_free_space (self);
}

static void
on_slot_loading_changed (NautilusStatusBar *self)
{
    track_current_model (self);
    schedule_status_update (self);

    if (self->window_slot != NULL && !nautilus_window_slot_get_loading (self->window_slot))
    {
        /* Operations may have changed the free space while we were loading. */
        update_free_space (self);
    }
}

static void
on_slot_selection_changed (NautilusStatusBar *self)
{
    schedule_status_update (self);
}

static void
on_slot_destroyed (gpointer  data,
                   GObject  *where_the_object_was)
{
    NautilusStatusBar *self = data;

    self->window_slot = NULL;
    track_current_model (self);
    update_free_space (self);
}

static void
nautilus_status_bar_set_window_slot (NautilusStatusBar  *self,
                                     NautilusWindowSlot *slot)
{
    if (self->window_slot == slot)
    {
        return;
    }

    if (self->window_slot != NULL)
    {
        g_signal_handlers_disconnect_by_data (self->window_slot, self);
        g_object_weak_unref (G_OBJECT (self->window_slot), on_slot_destroyed, self);
    }

    self->window_slot = slot;

    if (slot != NULL)
    {
        g_object_weak_ref (G_OBJECT (slot), on_slot_destroyed, self);
        g_signal_connect_swapped (slot, "notify::location", G_CALLBACK (on_slot_location_changed), self);
        g_signal_connect_swapped (slot, "notify::loading", G_CALLBACK (on_slot_loading_changed), self);
        g_signal_connect_swapped (slot, "notify::selection", G_CALLBACK (on_slot_selection_changed), self);
    }

    track_current_model (self);
    update_free_space (self);
    g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_WINDOW_SLOT]);
}

/* ---- GObject ------------------------------------------------------------ */

static void
nautilus_status_bar_get_property (GObject    *object,
                                  guint       property_id,
                                  GValue     *value,
                                  GParamSpec *pspec)
{
    NautilusStatusBar *self = NAUTILUS_STATUS_BAR (object);

    switch (property_id)
    {
        case PROP_WINDOW_SLOT:
        {
            g_value_set_object (value, self->window_slot);
        }
        break;

        default:
        {
            G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
        }
    }
}

static void
nautilus_status_bar_set_property (GObject      *object,
                                  guint         property_id,
                                  const GValue *value,
                                  GParamSpec   *pspec)
{
    NautilusStatusBar *self = NAUTILUS_STATUS_BAR (object);

    switch (property_id)
    {
        case PROP_WINDOW_SLOT:
        {
            nautilus_status_bar_set_window_slot (self, g_value_get_object (value));
        }
        break;

        default:
        {
            G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
        }
    }
}

static void
nautilus_status_bar_dispose (GObject *object)
{
    NautilusStatusBar *self = NAUTILUS_STATUS_BAR (object);

    if (self->update_idle_id != 0)
    {
        g_source_remove (self->update_idle_id);
        self->update_idle_id = 0;
    }

    if (self->free_space_cancellable != NULL)
    {
        g_cancellable_cancel (self->free_space_cancellable);
        g_clear_object (&self->free_space_cancellable);
    }
    g_clear_object (&self->free_space_location);

    /* Detach from the slot and model without touching widgets again. */
    if (self->window_slot != NULL)
    {
        g_signal_handlers_disconnect_by_data (self->window_slot, self);
        g_object_weak_unref (G_OBJECT (self->window_slot), on_slot_destroyed, self);
        self->window_slot = NULL;
    }
    if (self->tracked_model != NULL)
    {
        g_signal_handlers_disconnect_by_func (self->tracked_model, on_model_items_changed, self);
        g_object_weak_unref (G_OBJECT (self->tracked_model), on_tracked_model_finalized, self);
        self->tracked_model = NULL;
    }

    G_OBJECT_CLASS (nautilus_status_bar_parent_class)->dispose (object);
}

static void
nautilus_status_bar_class_init (NautilusStatusBarClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);

    object_class->dispose = nautilus_status_bar_dispose;
    object_class->get_property = nautilus_status_bar_get_property;
    object_class->set_property = nautilus_status_bar_set_property;

    properties[PROP_WINDOW_SLOT] =
        g_param_spec_object ("window-slot", NULL, NULL,
                             NAUTILUS_TYPE_WINDOW_SLOT,
                             G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (object_class, N_PROPS, properties);
}

static void
nautilus_status_bar_init (NautilusStatusBar *self)
{
    /* Right: item count / selection summary + free space */
    self->status_label = gtk_label_new ("");
    gtk_widget_set_hexpand (self->status_label, TRUE);
    gtk_label_set_xalign (GTK_LABEL (self->status_label), 1.0);
    gtk_label_set_ellipsize (GTK_LABEL (self->status_label), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class (self->status_label, "dim-label");
    gtk_box_append (GTK_BOX (self), self->status_label);
}

GtkWidget *
nautilus_status_bar_new (void)
{
    return g_object_new (NAUTILUS_TYPE_STATUS_BAR, NULL);
}
