/* nautilus-folder-background.h
 *
 * Ammonite: per-folder background colour / tiled texture.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <gtk/gtk.h>
#include "nautilus-file.h"

G_BEGIN_DECLS

/* Builds the CSS for a view widget carrying the "ammonite-custom-bg" class
 * from the directory's metadata. Returns NULL if no background is set. */
char *nautilus_folder_background_build_css (NautilusFile *directory);

/* Presents the "Folder Background" dialog for @directory over @parent. */
void  nautilus_folder_background_dialog_present (NautilusFile *directory,
                                                 GtkWidget    *parent);

G_END_DECLS
