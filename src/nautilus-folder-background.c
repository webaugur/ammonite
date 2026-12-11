/* nautilus-folder-background.c
 *
 * Ammonite: per-folder background colour / tiled texture.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <adwaita.h>
#include <glib/gi18n.h>

#include "nautilus-folder-background.h"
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
                          "." BG_CLASS " gridview, ." BG_CLASS " listview, ." BG_CLASS " columnview {\n"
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
                          GTK_WINDOW (gtk_widget_get_root (GTK_WIDGET (button))),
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

    /* Colour */
    group = adw_preferences_group_new ();
    adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), _("Color"));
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

    /* Image */
    group = adw_preferences_group_new ();
    adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), _("Texture"));
    adw_preferences_group_set_description (ADW_PREFERENCES_GROUP (group),
                                           _("The image is tiled behind the files."));
    row = adw_action_row_new ();
    data->image_row = ADW_ACTION_ROW (row);
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("Tiled Image"));
    update_image_subtitle (data);
    button = gtk_button_new_with_mnemonic (_("_Choose…"));
    gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
    g_signal_connect (button, "clicked", G_CALLBACK (on_choose_image), data);
    adw_action_row_add_suffix (ADW_ACTION_ROW (row), button);
    adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), button);
    adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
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

    adw_dialog_present (dialog, parent);
}
