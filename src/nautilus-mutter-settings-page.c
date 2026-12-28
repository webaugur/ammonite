/* nautilus-mutter-settings-page.c - "Mutter" page in Ammonite Preferences.
 *
 * Every row is created only when the org.gnome.mutter schema exists and has
 * that key (g_settings_schema_source_lookup + g_settings_schema_has_key), so
 * the page never crashes on systems without Mutter's schema; if the schema is
 * missing entirely the page is not added. Changes apply immediately.
 */

#include <config.h>

#include "nautilus-mutter-settings-page.h"

#include <glib/gi18n.h>

#define MUTTER_SCHEMA "org.gnome.mutter"

typedef struct
{
    GSettings *settings;
    char *key;
    char *flag;
} FlagBinding;

static void
flag_binding_free (gpointer data)
{
    FlagBinding *b = data;

    g_clear_object (&b->settings);
    g_free (b->key);
    g_free (b->flag);
    g_free (b);
}

static gboolean
strv_contains (const char * const *strv,
               const char         *needle)
{
    for (guint i = 0; strv != NULL && strv[i] != NULL; i++)
    {
        if (g_str_equal (strv[i], needle))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Read the flags value as a list of nicks (works for "as" flag keys). */
static GStrv
flags_get (GSettings  *settings,
           const char *key)
{
    g_autoptr (GVariant) v = g_settings_get_value (settings, key);

    if (!g_variant_is_of_type (v, G_VARIANT_TYPE_STRING_ARRAY))
    {
        return NULL;
    }
    return g_variant_dup_strv (v, NULL);
}

static void
flags_sync_switch (GSettings   *settings,
                   const char  *key,
                   const char  *flag,
                   AdwSwitchRow *row)
{
    g_auto (GStrv) cur = flags_get (settings, key);
    gboolean on = cur != NULL && strv_contains ((const char * const *) cur, flag);

    if (adw_switch_row_get_active (row) != on)
    {
        adw_switch_row_set_active (row, on);
    }
}

static void
on_flag_changed (GSettings  *settings,
                 const char *changed_key,
                 gpointer    user_data)
{
    AdwSwitchRow *row = user_data;
    FlagBinding *b = g_object_get_data (G_OBJECT (row), "ammonite-flag-binding");

    if (b != NULL)
    {
        flags_sync_switch (settings, b->key, b->flag, row);
    }
}

static void
on_flag_switch_active (GObject    *row,
                       GParamSpec *pspec,
                       gpointer    user_data)
{
    FlagBinding *b = g_object_get_data (row, "ammonite-flag-binding");
    gboolean want = adw_switch_row_get_active (ADW_SWITCH_ROW (row));
    g_auto (GStrv) cur = NULL;
    g_autoptr (GPtrArray) out = NULL;
    gboolean have;

    if (b == NULL)
    {
        return;
    }
    cur = flags_get (b->settings, b->key);
    if (cur == NULL)
    {
        return;
    }
    have = strv_contains ((const char * const *) cur, b->flag);
    if (have == want)
    {
        return;
    }

    out = g_ptr_array_new ();
    for (guint i = 0; cur[i] != NULL; i++)
    {
        if (!g_str_equal (cur[i], b->flag))
        {
            g_ptr_array_add (out, cur[i]);
        }
    }
    if (want)
    {
        g_ptr_array_add (out, b->flag);
    }
    g_ptr_array_add (out, NULL);
    g_settings_set_strv (b->settings, b->key, (const char * const *) out->pdata);
}

static AdwPreferencesGroup *
add_group (AdwPreferencesPage *page,
           const char         *title,
           const char         *description)
{
    AdwPreferencesGroup *g = ADW_PREFERENCES_GROUP (adw_preferences_group_new ());

    adw_preferences_group_set_title (g, title);
    if (description != NULL)
    {
        adw_preferences_group_set_description (g, description);
    }
    adw_preferences_page_add (page, g);
    return g;
}

static void
add_switch (AdwPreferencesGroup *g,
            GSettings           *settings,
            GSettingsSchema     *schema,
            const char          *key,
            const char          *title,
            const char          *subtitle)
{
    AdwSwitchRow *row;

    if (!g_settings_schema_has_key (schema, key))
    {
        return;
    }
    row = ADW_SWITCH_ROW (adw_switch_row_new ());
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
    adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
    adw_action_row_set_subtitle (ADW_ACTION_ROW (row), subtitle);
    g_settings_bind (settings, key, row, "active", G_SETTINGS_BIND_DEFAULT);
    gtk_widget_set_sensitive (GTK_WIDGET (row), g_settings_is_writable (settings, key));
    adw_preferences_group_add (g, GTK_WIDGET (row));
}

static void
add_spin (AdwPreferencesGroup *g,
          GSettings           *settings,
          GSettingsSchema     *schema,
          const char          *key,
          const char          *title,
          const char          *subtitle,
          double               min,
          double               max,
          double               step)
{
    AdwSpinRow *row;

    if (!g_settings_schema_has_key (schema, key))
    {
        return;
    }
    row = ADW_SPIN_ROW (adw_spin_row_new_with_range (min, max, step));
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
    adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
    adw_action_row_set_subtitle (ADW_ACTION_ROW (row), subtitle);
    adw_spin_row_set_digits (row, 0);
    g_settings_bind (settings, key, row, "value", G_SETTINGS_BIND_DEFAULT);
    gtk_widget_set_sensitive (GTK_WIDGET (row), g_settings_is_writable (settings, key));
    adw_preferences_group_add (g, GTK_WIDGET (row));
}

static void
add_entry (AdwPreferencesGroup *g,
           GSettings           *settings,
           GSettingsSchema     *schema,
           const char          *key,
           const char          *title,
           const char          *subtitle)
{
    AdwEntryRow *row;

    if (!g_settings_schema_has_key (schema, key))
    {
        return;
    }
    row = ADW_ENTRY_ROW (adw_entry_row_new ());
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
    adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
    gtk_widget_set_tooltip_text (GTK_WIDGET (row), subtitle);
    g_settings_bind (settings, key, row, "text", G_SETTINGS_BIND_DEFAULT);
    gtk_widget_set_sensitive (GTK_WIDGET (row), g_settings_is_writable (settings, key));
    adw_preferences_group_add (g, GTK_WIDGET (row));
}

/* One switch per experimental-features flag, read from the installed schema's
 * range so new/removed flags in other Mutter versions are handled. */
static void
add_experimental_features (AdwPreferencesGroup *g,
                           GSettings           *settings,
                           GSettingsSchema     *schema)
{
    const char *key = "experimental-features";
    g_autoptr (GSettingsSchemaKey) sk = NULL;
    g_autoptr (GVariant) range = NULL;
    g_autoptr (GVariant) values = NULL;
    g_autoptr (GVariant) type_name = NULL;
    g_autoptr (GVariant) probe = NULL;

    if (!g_settings_schema_has_key (schema, key))
    {
        return;
    }
    sk = g_settings_schema_get_key (schema, key);
    probe = g_settings_get_value (settings, key);
    range = g_settings_schema_key_get_range (sk);
    if (range == NULL || !g_variant_is_of_type (probe, G_VARIANT_TYPE_STRING_ARRAY))
    {
        return;
    }
    type_name = g_variant_get_child_value (range, 0);
    if (g_strcmp0 (g_variant_get_string (type_name, NULL), "flags") != 0)
    {
        return;
    }
    values = g_variant_get_child_value (range, 1);
    if (!g_variant_is_of_type (values, G_VARIANT_TYPE_STRING_ARRAY))
    {
        return;
    }

    for (gsize i = 0; i < g_variant_n_children (values); i++)
    {
        const char *flag = NULL;
        AdwSwitchRow *row = ADW_SWITCH_ROW (adw_switch_row_new ());
        FlagBinding *b = g_new0 (FlagBinding, 1);
        g_autofree char *signal = g_strdup_printf ("changed::%s", key);
        g_autofree char *subtitle = NULL;

        g_variant_get_child (values, i, "&s", &flag);
        b->settings = g_object_ref (settings);
        b->key = g_strdup (key);
        b->flag = g_strdup (flag);
        g_object_set_data_full (G_OBJECT (row), "ammonite-flag-binding", b, flag_binding_free);

        subtitle = g_strdup_printf ("experimental-features: %s%s", flag,
                                    g_str_equal (flag, "kms-modifiers") ||
                                    g_str_equal (flag, "autoclose-xwayland") ?
                                    _(" (takes effect after logging out and back in)") : "");
        adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), flag);
        adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
        adw_action_row_set_subtitle (ADW_ACTION_ROW (row), subtitle);

        flags_sync_switch (settings, key, flag, row);
        g_signal_connect_object (settings, signal, G_CALLBACK (on_flag_changed), row, 0);
        g_signal_connect (row, "notify::active", G_CALLBACK (on_flag_switch_active), NULL);
        gtk_widget_set_sensitive (GTK_WIDGET (row), g_settings_is_writable (settings, key));
        adw_preferences_group_add (g, GTK_WIDGET (row));
    }
}

static void
add_output_luminance (AdwPreferencesGroup *g,
                      GSettings           *settings,
                      GSettingsSchema     *schema)
{
    AdwActionRow *row;
    g_autoptr (GVariant) v = NULL;
    g_autofree char *text = NULL;

    if (!g_settings_schema_has_key (schema, "output-luminance"))
    {
        return;
    }
    v = g_settings_get_value (settings, "output-luminance");
    row = ADW_ACTION_ROW (adw_action_row_new ());
    adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("Output Luminance (read-only)"));
    adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
    text = g_strdup_printf (ngettext ("output-luminance: %zu per-output calibration entry",
                                      "output-luminance: %zu per-output calibration entries",
                                      g_variant_n_children (v)),
                            g_variant_n_children (v));
    adw_action_row_set_subtitle (row, text);
    gtk_widget_set_tooltip_text (GTK_WIDGET (row),
                                 _("Raw a(ssssud) tuples (connector, vendor, product, serial, color mode, luminance %); managed by the display settings"));
    adw_preferences_group_add (g, GTK_WIDGET (row));
}

void
nautilus_mutter_settings_page_add (AdwPreferencesDialog *dialog)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default ();
    g_autoptr (GSettingsSchema) schema = NULL;
    GSettings *settings;
    AdwPreferencesPage *page;
    AdwPreferencesGroup *g;

    if (source == NULL)
    {
        return;
    }
    schema = g_settings_schema_source_lookup (source, MUTTER_SCHEMA, TRUE);
    if (schema == NULL)
    {
        return;
    }
    settings = g_settings_new_full (schema, NULL, NULL);

    page = ADW_PREFERENCES_PAGE (adw_preferences_page_new ());
    adw_preferences_page_set_title (page, _("Mutter"));
    adw_preferences_page_set_icon_name (page, "preferences-system-windows-symbolic");
    /* Tie the GSettings object's lifetime to the page. */
    g_object_set_data_full (G_OBJECT (page), "ammonite-mutter-settings", settings, g_object_unref);

    {
        g_autoptr (GSettingsSchema) desktop_schema = NULL;

        desktop_schema = g_settings_schema_source_lookup (source, "com.webaugur.ammonite.preferences", TRUE);
        if (desktop_schema != NULL && g_settings_schema_has_key (desktop_schema, "hot-corners-in-fullscreen"))
        {
            GSettings *desktop_settings = g_settings_new_full (desktop_schema, NULL, NULL);

            g_object_set_data_full (G_OBJECT (page), "ammonite-hot-corner-settings", desktop_settings, g_object_unref);
            g = add_group (page, _("Hot Corners"), NULL);
            add_switch (g, desktop_settings, desktop_schema, "hot-corners-in-fullscreen",
                        _("Hot corners are never disabled"),
                        _("On: hot corners open Overview even when a window is fullscreen. Off: hot corners are disabled for fullscreen windows."));
        }
    }

    g = add_group (page, _("Window Placement &amp; Behavior"), MUTTER_SCHEMA);
    add_switch (g, settings, schema, "attach-modal-dialogs",
                _("Attach Modal Dialogs"),
                _("On: modal dialogs are attached to the parent window’s titlebar. Off: dialogs are separate windows (Ammonite default)"));
    add_switch (g, settings, schema, "center-new-windows",
                _("Center New Windows"),
                _("center-new-windows"));
    add_switch (g, settings, schema, "auto-maximize",
                _("Auto-Maximize Nearly Screen-Sized Windows"),
                _("auto-maximize"));
    add_switch (g, settings, schema, "edge-tiling",
                _("Edge Tiling"),
                _("edge-tiling: dropping a window on a screen edge tiles or maximizes it"));
    add_spin (g, settings, schema, "draggable-border-width",
              _("Draggable Border Width"),
              _("draggable-border-width: total draggable border in pixels (0–64)"),
              0, 64, 1);
    add_switch (g, settings, schema, "focus-change-on-pointer-rest",
                _("Change Focus Only When the Pointer Stops"),
                _("focus-change-on-pointer-rest: only for sloppy/mouse focus modes"));

    g = add_group (page, _("Workspaces"), MUTTER_SCHEMA);
    add_switch (g, settings, schema, "dynamic-workspaces",
                _("Dynamic Workspaces"),
                _("dynamic-workspaces: off = fixed number (org.gnome.desktop.wm.preferences num-workspaces)"));
    add_switch (g, settings, schema, "workspaces-only-on-primary",
                _("Workspaces Only on Primary Display"),
                _("workspaces-only-on-primary"));

    g = add_group (page, _("Display, Input &amp; Responsiveness"), MUTTER_SCHEMA);
    add_experimental_features (g, settings, schema);
    add_spin (g, settings, schema, "check-alive-timeout",
              _("Not-Responding Timeout (ms)"),
              _("check-alive-timeout: milliseconds before an unresponsive window is reported; 0 disables"),
              0, 120000, 500);
    add_entry (g, settings, schema, "overlay-key",
               _("Overlay Key"),
               _("overlay-key: modifier that opens the Activities overview (default Super)"));
    add_entry (g, settings, schema, "locate-pointer-key",
               _("Locate Pointer Key"),
               _("locate-pointer-key: modifier that highlights the pointer (default Control_L)"));
    add_output_luminance (g, settings, schema);

    adw_preferences_dialog_add (dialog, page);
}
