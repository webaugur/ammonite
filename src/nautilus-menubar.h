/* Ammonite: classic GNOME 2 style menu bar model.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

/* Builds the File/Edit/View/Go/Places/Help menu model used by the window's
 * GtkPopoverMenuBar. Every item targets an action that exists in the "app.",
 * "win.", "slot." or "view." groups of a NautilusWindow. */
GMenuModel *nautilus_menubar_model_new (void);

G_END_DECLS
