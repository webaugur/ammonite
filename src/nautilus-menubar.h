/* Ammonite: classic GNOME 2 style menu bar model.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

/* Builds the File/Edit/View/Go/Places/Help menu model used by the window's
 * GtkPopoverMenuBar and exported with gtk_application_set_menubar(). Items only
 * target "app." and "win." actions, the two groups GTK exports over
 * org.gtk.Actions; slot/view actions are reached through the window's
 * "win.slot.*" / "win.view.*" proxies (nautilus_window_set_proxied_action_group). */
GMenuModel *nautilus_menubar_model_new (void);
GMenuModel *nautilus_menubar_model_new_for_top_menubar (gboolean absorbed);
void        nautilus_menubar_populate (GMenu *bar, gboolean absorbed);

G_END_DECLS
