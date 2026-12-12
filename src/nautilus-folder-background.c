/* nautilus-folder-background.c
 *
 * Ammonite: per-folder background colour / tiled texture.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <adwaita.h>
#include <glib/gi18n.h>

#include <config.h>

#include "nautilus-folder-background.h"
#include "nautilus-ui-utilities.h"
#include "nautilus-metadata.h"

#define BG_CLASS "ammonite-custom-bg"

static const struct
{
    const char *name;
    const char *color;
} swatches[] = {
    { N_("Soft Parchment"), "rgb(243,236,216)" },
    { N_("Sky Tint"), "rgb(227,238,250)" },
    { N_("Mint Paper"), "rgb(228,243,232)" },
    { N_("Warm Sand"), "rgb(239,226,204)" },
    { N_("Slate Tint"), "rgb(221,227,234)" },
    { N_("Lavender Mist"), "rgb(235,230,245)" },
};

char *
nautilus_folder_background_build_css (NautilusFile *directory)
{
    const char *color_str = NULL;
    const char *image_str = NULL;
    g_autofree char *color_css = NULL;
    g_autofree char *image_uri = NULL;
    const char *fg = NULL;
    GString *css;
    GdkRGBA rgba;

    if (directory == NULL)
    {
        return NULL;
    }

    color_str = nautilus_file_get_metadata (directory, NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_COLOR, NULL);
    image_str = nautilus_file_get_metadata (directory, NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_IMAGE, NULL);

    /* Round-trip through GdkRGBA so only a valid colour ever reaches the CSS. */
    if (color_str != NULL && gdk_rgba_parse (&rgba, color_str))
    {
        color_css = gdk_rgba_to_string (&rgba);
        /* Keep text legible whatever the theme variant is. */
        fg = (0.2126 * rgba.red + 0.7152 * rgba.green + 0.0722 * rgba.blue) > 0.55 ?
             "rgba(0,0,0,0.87)" : "rgba(255,255,255,0.92)";
    }

    if (image_str != NULL && *image_str != '\0')
    {
        g_autoptr (GFile) file = g_file_new_for_commandline_arg (image_str);

        image_uri = g_file_get_uri (file);
        if (strpbrk (image_uri, "\"\\\n\r") != NULL)
        {
            g_clear_pointer (&image_uri, g_free);
        }
    }

    if (color_css == NULL && image_uri == NULL)
    {
        return NULL;
    }

    css = g_string_new ("." BG_CLASS " {\n");
    if (color_css != NULL)
    {
        /* libadwaita derives its foregrounds from these variables, so
         * overriding them here also fixes labels and selection states. */
        g_string_append_printf (css,
                                "  background-color: %s;\n  color: %s;\n"
                                "  --view-bg-color: %s;\n  --view-fg-color: %s;\n"
                                "  --window-fg-color: %s;\n",
                                color_css, fg, color_css, fg, fg);
    }
    if (image_uri != NULL)
    {
        g_string_append_printf (css, "  background-image: url(\"%s\");\n  background-repeat: repeat;\n", image_uri);
    }
    g_string_append (css, "}\n"
                          "." BG_CLASS " scrolledwindow, ." BG_CLASS " viewport,\n"
                          "." BG_CLASS " gridview, ." BG_CLASS " listview, ." BG_CLASS " columnview,\n"
                          "." BG_CLASS " .ammonite-canvas {\n"
                          "  background: none;\n  background-color: transparent;\n");
    if (fg != NULL)
    {
        /* The views set their own foreground, so repeat it for them. */
        g_string_append_printf (css, "  color: %s;\n", fg);
    }
    g_string_append (css, "}\n");

    return g_string_free (css, FALSE);
}

/* ---- Dialog ---- */

typedef struct
{
    NautilusFile *directory;
    AdwActionRow *image_row;
    GtkColorDialogButton *color_button;
} DialogData;

static void
dialog_data_free (DialogData *data)
{
    nautilus_file_unref (data->directory);
    g_free (data);
}

static void
set_color (DialogData *data,
           const char *color)
{
    nautilus_file_set_metadata (data->directory,
                                NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_COLOR,
                                NULL, color);
}

static void
on_swatch_clicked (GtkButton *button,
                   gpointer   user_data)
{
    DialogData *data = user_data;
    const char *color = g_object_get_data (G_OBJECT (button), "ammonite-color");
    GdkRGBA rgba;

    set_color (data, color);
    if (gdk_rgba_parse (&rgba, color))
    {
        /* Also fires notify::rgba, which stores the same colour again. */
        gtk_color_dialog_button_set_rgba (data->color_button, &rgba);
    }
}

static void
on_custom_color_changed (GtkColorDialogButton *button,
                         GParamSpec           *pspec,
                         gpointer              user_data)
{
    DialogData *data = user_data;
    g_autofree char *color = gdk_rgba_to_string (gtk_color_dialog_button_get_rgba (button));

    set_color (data, color);
}

static void
update_image_subtitle (DialogData *data)
{
    const char *image = nautilus_file_get_metadata (data->directory,
                                                         NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_IMAGE,
                                                         NULL);
    g_autofree char *base = NULL;

    if (image != NULL && *image != '\0')
    {
        g_autoptr (GFile) f = g_file_new_for_commandline_arg (image);

        base = g_file_get_basename (f);
    }
    adw_action_row_set_subtitle (data->image_row, base != NULL ? base : _("None"));
}

/* ---- Pattern pack ----
 *
 * Optional classic GNOME 2 Nautilus tiled patterns, installed to
 * <prefix>/share/ammonite/patterns when -Dpattern-pack=true. Patterns the user
 * drops in ~/.local/share/ammonite/patterns are picked up too. */

typedef struct
{
    char *path;
    char *label;
} Pattern;

static void
pattern_free (Pattern *pattern)
{
    g_free (pattern->path);
    g_free (pattern->label);
    g_free (pattern);
}

/* "blue_ridge.png" -> "Blue Ridge" */
static char *
pattern_label_from_name (const char *name)
{
    g_autofree char *stem = NULL;
    g_auto (GStrv) words = NULL;
    GString *label = g_string_new (NULL);
    const char *dot = strrchr (name, '.');

    stem = dot != NULL ? g_strndup (name, dot - name) : g_strdup (name);
    g_strdelimit (stem, "_-", ' ');
    words = g_strsplit (stem, " ", -1);
    for (guint i = 0; words[i] != NULL; i++)
    {
        g_autofree char *up = NULL;

        if (*words[i] == '\0')
        {
            continue;
        }
        up = g_utf8_strup (words[i], g_utf8_next_char (words[i]) - words[i]);
        if (label->len > 0)
        {
            g_string_append_c (label, ' ');
        }
        g_string_append (label, up);
        g_string_append (label, g_utf8_next_char (words[i]));
    }
    return g_string_free (label, FALSE);
}

static gboolean
is_pattern_name (const char *name)
{
    static const char * const exts[] = { ".png", ".jpg", ".jpeg", ".svg", ".webp" };
    g_autofree char *lower = g_ascii_strdown (name, -1);

    if (*name == '.')
    {
        return FALSE;
    }
    for (guint i = 0; i < G_N_ELEMENTS (exts); i++)
    {
        if (g_str_has_suffix (lower, exts[i]))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static void
collect_patterns (GHashTable *by_name,
                  const char *dir_path)
{
    g_autoptr (GDir) dir = g_dir_open (dir_path, 0, NULL);
    const char *name;

    if (dir == NULL)
    {
        return;
    }
    while ((name = g_dir_read_name (dir)) != NULL)
    {
        g_autofree char *path = NULL;
        Pattern *pattern;

        if (!is_pattern_name (name))
        {
            continue;
        }
        path = g_build_filename (dir_path, name, NULL);
        if (!g_file_test (path, G_FILE_TEST_IS_REGULAR))
        {
            continue;
        }
        pattern = g_new0 (Pattern, 1);
        pattern->path = g_steal_pointer (&path);
        pattern->label = pattern_label_from_name (name);
        /* A user pattern with the same file name replaces the bundled one. */
        g_hash_table_replace (by_name, g_strdup (name), pattern);
    }
}

static int
compare_patterns (gconstpointer a,
                  gconstpointer b)
{
    const Pattern *pa = *(Pattern * const *) a;
    const Pattern *pb = *(Pattern * const *) b;

    return g_utf8_collate (pa->label, pb->label);
}

/* Returns a GPtrArray of Pattern, sorted by label; empty if no pack is present. */
static GPtrArray *
load_patterns (void)
{
    g_autoptr (GHashTable) by_name = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, (GDestroyNotify) pattern_free);
    g_autofree char *system_dir = g_build_filename (NAUTILUS_PREFIX_DATADIR, "ammonite", "patterns", NULL);
    g_autofree char *user_dir = g_build_filename (g_get_user_data_dir (), "ammonite", "patterns", NULL);
    GPtrArray *patterns = g_ptr_array_new_with_free_func ((GDestroyNotify) pattern_free);
    GHashTableIter iter;
    gpointer value;

    collect_patterns (by_name, system_dir);
    collect_patterns (by_name, user_dir);

    g_hash_table_iter_init (&iter, by_name);
    while (g_hash_table_iter_next (&iter, NULL, &value))
    {
        Pattern *pattern = value;

        g_ptr_array_add (patterns, pattern);
        g_hash_table_iter_steal (&iter);
    }
    g_ptr_array_sort (patterns, compare_patterns);
    return patterns;
}

static void
on_pattern_clicked (GtkButton *button,
                    gpointer   user_data)
{
    DialogData *data = user_data;
    const char *path = g_object_get_data (G_OBJECT (button), "ammonite-pattern");
    g_autoptr (GFile) file = g_file_new_for_path (path);
    g_autofree char *uri = g_file_get_uri (file);

    /* Patterns are opaque textures, so drop any solid colour underneath to
     * match what the swatch shows. */
    nautilus_file_set_metadata (data->directory,
                                NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_IMAGE,
                                NULL, uri);
    nautilus_file_set_metadata (data->directory,
                                NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_COLOR,
                                NULL, NULL);
    /* Set the subtitle directly: the cached metadata only catches up once
     * GVfs has finished writing. */
    g_autofree char *base = g_path_get_basename (path);

    adw_action_row_set_subtitle (data->image_row, base);
}

static GtkWidget *
make_pattern_button (Pattern    *pattern,
                     DialogData *data)
{
    GtkWidget *button = gtk_button_new ();
    GtkWidget *picture = gtk_picture_new_for_filename (pattern->path);

    gtk_picture_set_content_fit (GTK_PICTURE (picture), GTK_CONTENT_FIT_COVER);
    gtk_picture_set_can_shrink (GTK_PICTURE (picture), TRUE);
    gtk_widget_set_size_request (picture, 72, 54);
    gtk_widget_set_overflow (picture, GTK_OVERFLOW_HIDDEN);
    gtk_button_set_child (GTK_BUTTON (button), picture);
    gtk_widget_add_css_class (button, "ammonite-pattern-swatch");
    gtk_widget_set_tooltip_text (button, pattern->label);
    gtk_accessible_update_property (GTK_ACCESSIBLE (button),
                                    GTK_ACCESSIBLE_PROPERTY_LABEL, pattern->label, -1);
    g_object_set_data_full (G_OBJECT (button), "ammonite-pattern", g_strdup (pattern->path), g_free);
    g_signal_connect (button, "clicked", G_CALLBACK (on_pattern_clicked), data);
    return button;
}

static void
on_image_chosen (GObject      *source,
                 GAsyncResult *res,
                 gpointer      user_data)
{
    DialogData *data = user_data;
    g_autoptr (GFile) file = gtk_file_dialog_open_finish (GTK_FILE_DIALOG (source), res, NULL);

    if (file != NULL)
    {
        g_autofree char *uri = g_file_get_uri (file);
        g_autofree char *base = g_file_get_basename (file);

        nautilus_file_set_metadata (data->directory,
                                    NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_IMAGE,
                                    NULL, uri);
        adw_action_row_set_subtitle (data->image_row, base);
    }
}

static void
on_choose_image (GtkButton *button,
                 gpointer   user_data)
{
    DialogData *data = user_data;
    GtkFileDialog *dialog = gtk_file_dialog_new ();
    g_autoptr (GtkFileFilter) filter = gtk_file_filter_new ();
    g_autoptr (GListStore) filters = g_list_store_new (GTK_TYPE_FILE_FILTER);

    gtk_file_filter_set_name (filter, _("Images"));
    gtk_file_filter_add_mime_type (filter, "image/*");
    g_list_store_append (filters, filter);
    gtk_file_dialog_set_title (dialog, _("Choose Background Image"));
    gtk_file_dialog_set_filters (dialog, G_LIST_MODEL (filters));
    gtk_file_dialog_open (dialog,
                          nautilus_dialog_parent_window (GTK_WINDOW (gtk_widget_get_root (GTK_WIDGET (button)))),
                          NULL, on_image_chosen, data);
    g_object_unref (dialog);
}

static void
on_reset (AdwButtonRow *row,
          gpointer      user_data)
{
    DialogData *data = user_data;
    AdwDialog *dialog = ADW_DIALOG (gtk_widget_get_ancestor (GTK_WIDGET (row), ADW_TYPE_DIALOG));

    set_color (data, NULL);
    nautilus_file_set_metadata (data->directory,
                                NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_IMAGE,
                                NULL, NULL);
    adw_dialog_close (dialog);
}

static void
ensure_swatch_css (void)
{
    static gboolean done = FALSE;
    GString *css;
    g_autoptr (GtkCssProvider) provider = NULL;

    if (done)
    {
        return;
    }
    done = TRUE;

    css = g_string_new (".ammonite-swatch { min-width: 44px; min-height: 32px; padding: 0; }\n");
    g_string_append (css, ".ammonite-pattern-swatch { padding: 2px; }\n");
    for (guint i = 0; i < G_N_ELEMENTS (swatches); i++)
    {
        g_string_append_printf (css, ".ammonite-swatch-%u { background: %s; }\n", i, swatches[i].color);
    }
    provider = gtk_css_provider_new ();
    gtk_css_provider_load_from_string (provider, css->str);
    gtk_style_context_add_provider_for_display (gdk_display_get_default (),
                                                GTK_STYLE_PROVIDER (provider),
                                                GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_string_free (css, TRUE);
}

void
nautilus_folder_background_dialog_present (NautilusFile *directory,
                                           GtkWidget    *parent)
{
    DialogData *data;
    AdwDialog *dialog;
    GtkWidget *toolbar, *page, *group, *flow, *row, *button;
    const char *color_str = NULL;
    GdkRGBA rgba = { 1, 1, 1, 1 };
    GtkColorDialog *color_dialog;

    g_return_if_fail (directory != NULL);

    ensure_swatch_css ();

    data = g_new0 (DialogData, 1);
    data->directory = nautilus_file_ref (directory);

    dialog = adw_dialog_new ();
    adw_dialog_set_title (dialog, _("Folder Background"));
    adw_dialog_set_content_width (dialog, 420);
    g_object_set_data_full (G_OBJECT (dialog), "ammonite-data", data, (GDestroyNotify) dialog_data_free);

    toolbar = adw_toolbar_view_new ();
    adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (toolbar), adw_header_bar_new ());
    page = adw_preferences_page_new ();
    adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (toolbar), page);
    adw_dialog_set_child (dialog, toolbar);

    /* Colors (classic GNOME 2 wording) */
    group = adw_preferences_group_new ();
    adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), _("Colors"));
    flow = gtk_flow_box_new ();
    gtk_flow_box_set_selection_mode (GTK_FLOW_BOX (flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (flow), 6);
    gtk_flow_box_set_homogeneous (GTK_FLOW_BOX (flow), TRUE);
    gtk_flow_box_set_row_spacing (GTK_FLOW_BOX (flow), 6);
    gtk_flow_box_set_column_spacing (GTK_FLOW_BOX (flow), 6);
    for (guint i = 0; i < G_N_ELEMENTS (swatches); i++)
    {
        g_autofree char *cls = g_strdup_printf ("ammonite-swatch-%u", i);

        button = gtk_button_new ();
        gtk_widget_add_css_class (button, "ammonite-swatch");
        gtk_widget_add_css_class (button, cls);
        gtk_widget_set_tooltip_text (button, _(swatches[i].name));
        gtk_accessible_update_property (GTK_ACCESSIBLE (button),
                                        GTK_ACCESSIBLE_PROPERTY_LABEL, _(swatches[i].name), -1);
        g_object_set_data (G_OBJECT (button), "ammonite-color", (gpointer) swatches[i].color);
        g_signal_connect (button, "clicked", G_CALLBACK (on_swatch_clicked), data);
        gtk_flow_box_append (GTK_FLOW_BOX (flow), button);
    }
    adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), flow);

    row = adw_action_row_new ();
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("Custom Color"));
    color_dialog = gtk_color_dialog_new ();
    data->color_button = GTK_COLOR_DIALOG_BUTTON (gtk_color_dialog_button_new (color_dialog));
    color_str = nautilus_file_get_metadata (directory, NAUTILUS_METADATA_KEY_CUSTOM_BACKGROUND_COLOR, NULL);
    if (color_str != NULL)
    {
        gdk_rgba_parse (&rgba, color_str);
    }
    gtk_color_dialog_button_set_rgba (data->color_button, &rgba);
    gtk_widget_set_valign (GTK_WIDGET (data->color_button), GTK_ALIGN_CENTER);
    g_signal_connect (data->color_button, "notify::rgba", G_CALLBACK (on_custom_color_changed), data);
    adw_action_row_add_suffix (ADW_ACTION_ROW (row), GTK_WIDGET (data->color_button));
    adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
    adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group));

    /* Patterns: classic GNOME 2 "Patterns" -- custom image picker on top,
     * bundled pattern swatches below. */
    group = adw_preferences_group_new ();
    adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), _("Patterns"));
    adw_preferences_group_set_description (ADW_PREFERENCES_GROUP (group),
                                           _("Tiled behind the files."));
    row = adw_action_row_new ();
    data->image_row = ADW_ACTION_ROW (row);
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("Custom Pattern"));
    update_image_subtitle (data);
    button = gtk_button_new_with_mnemonic (_("_Choose…"));
    gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
    g_signal_connect (button, "clicked", G_CALLBACK (on_choose_image), data);
    adw_action_row_add_suffix (ADW_ACTION_ROW (row), button);
    adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), button);
    adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);

    /* Bundled pattern swatches (optional pack); hidden when none are found. */
    {
        g_autoptr (GPtrArray) patterns = load_patterns ();

        if (patterns->len > 0)
        {
            GtkWidget *scrolled;

            flow = gtk_flow_box_new ();
            gtk_flow_box_set_selection_mode (GTK_FLOW_BOX (flow), GTK_SELECTION_NONE);
            gtk_flow_box_set_min_children_per_line (GTK_FLOW_BOX (flow), 3);
            gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (flow), 4);
            gtk_flow_box_set_homogeneous (GTK_FLOW_BOX (flow), TRUE);
            gtk_flow_box_set_row_spacing (GTK_FLOW_BOX (flow), 6);
            gtk_flow_box_set_column_spacing (GTK_FLOW_BOX (flow), 6);
            for (guint i = 0; i < patterns->len; i++)
            {
                gtk_flow_box_append (GTK_FLOW_BOX (flow),
                                     make_pattern_button (g_ptr_array_index (patterns, i), data));
            }
            scrolled = gtk_scrolled_window_new ();
            gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled),
                                            GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
            /* Keep the scrollbar visible so it is obvious there are more swatches. */
            gtk_scrolled_window_set_overlay_scrolling (GTK_SCROLLED_WINDOW (scrolled), FALSE);
            gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (scrolled), TRUE);
            /* About 3.5 rows of swatches, so a partial row hints at scrolling. */
            gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (scrolled), 220);
            gtk_scrolled_window_set_max_content_height (GTK_SCROLLED_WINDOW (scrolled), 220);
            gtk_widget_set_margin_top (scrolled, 6);
            gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), flow);
            adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), scrolled);
        }
    }
    adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group));

    /* Reset */
    group = adw_preferences_group_new ();
    row = adw_button_row_new ();
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("_Reset to Default"));
    adw_preferences_row_set_use_underline (ADW_PREFERENCES_ROW (row), TRUE);
    gtk_widget_add_css_class (row, "destructive-action");
    g_signal_connect (row, "activated", G_CALLBACK (on_reset), data);
    adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
    adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group));

    nautilus_dialog_present (dialog, parent);
}
