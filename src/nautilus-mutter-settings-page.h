/* nautilus-mutter-settings-page.h - "Mutter" page in Ammonite Preferences.
 *
 * Exposes the org.gnome.mutter keys (window manager / compositor), grouped as
 * Window Placement & Behavior, Workspaces, and Display, Input & Responsiveness.
 */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

void nautilus_mutter_settings_page_add (AdwPreferencesDialog *dialog);

G_END_DECLS
