/* Ammonite: classic GNOME 2 style menu bar model.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <config.h>

#include "nautilus-menubar.h"

#include <glib/gi18n.h>

#include "nautilus-view-info.h"

static void
append_item (GMenu      *menu,
             const char *label,
             const char *action)
{
    g_autoptr (GMenuItem) item = g_menu_item_new (label, action);

    g_menu_append_item (menu, item);
}

static void
append_uri_item (GMenu      *menu,
                 const char *label,
                 const char *uri)
{
    g_autoptr (GMenuItem) item = g_menu_item_new (label, NULL);

    g_menu_item_set_action_and_target (item, "win.slot.open-location", "s", uri);
    g_menu_append_item (menu, item);
}

static void
append_view_mode_item (GMenu      *menu,
                       const char *label,
                       guint32     view_id)
{
    g_autoptr (GMenuItem) item = g_menu_item_new (label, NULL);

    g_menu_item_set_action_and_target (item, "win.slot.files-view-mode", "u", view_id);
    g_menu_append_item (menu, item);
}

static void
append_special_dir (GMenu         *menu,
                    const char    *label,
                    GUserDirectory directory)
{
    const char *path = g_get_user_special_dir (directory);

    if (path != NULL)
    {
        g_autoptr (GFile) file = g_file_new_for_path (path);
        g_autofree char *uri = g_file_get_uri (file);

        append_uri_item (menu, label, uri);
    }
}

static GMenu *
build_file_menu (void)
{
    GMenu *menu = g_menu_new ();
    g_autoptr (GMenu) section = g_menu_new ();

    append_item (section, _("New _Window"), "app.clone-window");
    append_item (section, _("New _Tab"), "win.new-tab");
    append_item (section, _("New _Folder"), "win.view.new-folder");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("_Open"), "win.view.open-with-default-application");
    append_item (section, _("_Properties"), "win.view.properties");
    append_item (section, _("Folder P_roperties"), "win.view.current-directory-properties");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("_Close"), "win.close-current-view");
    append_item (section, _("Close _All Windows"), "app.quit");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));

    return menu;
}

static GMenu *
build_edit_menu (void)
{
    GMenu *menu = g_menu_new ();
    g_autoptr (GMenu) section = g_menu_new ();

    append_item (section, _("_Undo"), "win.undo");
    append_item (section, _("_Redo"), "win.redo");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("Cu_t"), "win.view.cut");
    append_item (section, _("_Copy"), "win.view.copy");
    append_item (section, _("_Paste"), "win.view.paste");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("Folder Back_ground…"), "win.view.folder-background");
    append_item (section, _("_Rename…"), "win.view.rename");
    append_item (section, _("Mo_ve to Trash"), "win.view.move-to-trash");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("Select _All"), "win.view.select-all");
    append_item (section, _("_Invert Selection"), "win.view.invert-selection");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("Pr_eferences"), "app.preferences");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));

    return menu;
}

static GMenu *
build_view_menu (void)
{
    GMenu *menu = g_menu_new ();
    g_autoptr (GMenu) section = g_menu_new ();

    append_item (section, _("_Reload"), "win.slot.reload");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("Zoom _In"), "win.view.zoom-in");
    append_item (section, _("Zoom _Out"), "win.view.zoom-out");
    append_item (section, _("_Normal Size"), "win.view.zoom-standard");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_view_mode_item (section, _("_Icon View"), NAUTILUS_VIEW_GRID_ID);
    append_view_mode_item (section, _("_List View"), NAUTILUS_VIEW_LIST_ID);
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("Arrange Items _Manually"), "win.view.arrange-manually");
    append_item (section, _("_Keep Aligned"), "win.view.keep-aligned");
    append_item (section, _("Clean _Up"), "win.view.clean-up");
    append_item (section, _("Clean Up _Selection"), "win.view.clean-up-selection");
    {
        g_autoptr (GMenu) by = g_menu_new ();

        append_item (by, _("_Name"), "win.view.clean-up-by-name");
        append_item (by, _("_Size"), "win.view.clean-up-by-size");
        append_item (by, _("_Type"), "win.view.clean-up-by-type");
        append_item (by, _("_Date Modified"), "win.view.clean-up-by-date");
        g_menu_append_submenu (section, _("Clean Up _By"), G_MENU_MODEL (by));
    }
    append_item (section, _("_Reset Icon Positions"), "win.view.reset-icon-positions");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("Show _Hidden Files"), "win.view.show-hidden-files");
    append_item (section, _("Show _Menu Bar"), "win.show-menubar");
    append_item (section, _("Show _Status Bar"), "win.show-statusbar");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_item (section, _("S_patial Mode"), "win.spatial-mode");
    append_item (section, _("Open in _Browser Window"), "win.open-browser-window");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));

    return menu;
}

static GMenu *
build_go_menu (void)
{
    GMenu *menu = g_menu_new ();

    append_item (menu, _("_Back"), "win.slot.back");
    append_item (menu, _("_Forward"), "win.slot.forward");
    append_item (menu, _("Open _Parent"), "win.slot.up");

    return menu;
}

static GMenu *
build_places_menu (void)
{
    GMenu *menu = g_menu_new ();
    g_autoptr (GMenu) section = g_menu_new ();

    append_item (section, _("_Home"), "win.go-home");
    append_special_dir (section, _("_Desktop"), G_USER_DIRECTORY_DESKTOP);
    append_special_dir (section, _("D_ocuments"), G_USER_DIRECTORY_DOCUMENTS);
    append_special_dir (section, _("Down_loads"), G_USER_DIRECTORY_DOWNLOAD);
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));
    g_clear_object (&section);

    section = g_menu_new ();
    append_uri_item (section, _("_Trash"), "trash:///");
    g_menu_append_section (menu, NULL, G_MENU_MODEL (section));

    return menu;
}

static GMenu *
build_help_menu (void)
{
    GMenu *menu = g_menu_new ();

    append_item (menu, _("_Contents"), "app.help");
    append_item (menu, _("_Keyboard Shortcuts"), "app.shortcuts");
    append_item (menu, _("_About Ammonite"), "app.about");

    return menu;
}

void
nautilus_menubar_populate (GMenu    *bar,
                           gboolean  absorbed)
{
    g_autoptr (GMenu) file = build_file_menu ();
    g_autoptr (GMenu) edit = build_edit_menu ();
    g_autoptr (GMenu) view = build_view_menu ();
    g_autoptr (GMenu) help = build_help_menu ();

    g_menu_remove_all (bar);
    g_menu_append_submenu (bar, _("_File"), G_MENU_MODEL (file));
    g_menu_append_submenu (bar, _("_Edit"), G_MENU_MODEL (edit));
    g_menu_append_submenu (bar, _("_View"), G_MENU_MODEL (view));
    if (!absorbed)
    {
        g_autoptr (GMenu) go = build_go_menu ();
        g_autoptr (GMenu) places = build_places_menu ();

        g_menu_append_submenu (bar, _("_Go"), G_MENU_MODEL (go));
        g_menu_append_submenu (bar, _("_Places"), G_MENU_MODEL (places));
    }
    g_menu_append_submenu (bar, _("_Help"), G_MENU_MODEL (help));
}

GMenuModel *
nautilus_menubar_model_new_for_top_menubar (gboolean absorbed)
{
    GMenu *bar = g_menu_new ();
    nautilus_menubar_populate (bar, absorbed);
    return G_MENU_MODEL (bar);
}

GMenuModel *
nautilus_menubar_model_new (void)
{
    return nautilus_menubar_model_new_for_top_menubar (FALSE);
}
