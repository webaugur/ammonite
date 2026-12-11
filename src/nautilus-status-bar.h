/* Ammonite: classic GNOME 2 style status bar with a parent-folder popup.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <gtk/gtk.h>

#include "nautilus-types.h"

G_BEGIN_DECLS

#define NAUTILUS_TYPE_STATUS_BAR nautilus_status_bar_get_type ()

G_DECLARE_FINAL_TYPE (NautilusStatusBar, nautilus_status_bar, NAUTILUS, STATUS_BAR, GtkBox)

GtkWidget *nautilus_status_bar_new (void);

G_END_DECLS
