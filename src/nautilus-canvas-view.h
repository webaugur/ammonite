/*
 * Ammonite: GNOME 2 style freeform (manual) icon layout canvas.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "nautilus-types.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

#define NAUTILUS_TYPE_CANVAS_VIEW (nautilus_canvas_view_get_type ())

G_DECLARE_FINAL_TYPE (NautilusCanvasView, nautilus_canvas_view, NAUTILUS, CANVAS_VIEW, GtkFixed)

/* Folders with more items than this stay in the regular grid. */
#define NAUTILUS_CANVAS_VIEW_MAX_ITEMS 500

NautilusCanvasView *nautilus_canvas_view_new          (NautilusListBase   *list_base,
                                                       GQuark             *caption_attributes);
void                nautilus_canvas_view_set_model    (NautilusCanvasView *self,
                                                       NautilusViewModel  *model);
void                nautilus_canvas_view_set_keep_aligned (NautilusCanvasView *self,
                                                           gboolean            keep_aligned);
void                nautilus_canvas_view_clean_up     (NautilusCanvasView *self);
void                nautilus_canvas_view_clean_up_selection (NautilusCanvasView *self);
void                nautilus_canvas_view_clean_up_by_name (NautilusCanvasView *self);
void                nautilus_canvas_view_clean_up_by_size (NautilusCanvasView *self);
void                nautilus_canvas_view_clean_up_by_type (NautilusCanvasView *self);
void                nautilus_canvas_view_clean_up_by_date (NautilusCanvasView *self);
void                nautilus_canvas_view_reset_icon_positions (NautilusCanvasView *self);
void                nautilus_canvas_view_scroll_to    (NautilusCanvasView *self,
                                                       guint               position,
                                                       GtkListScrollFlags  flags,
                                                       GtkScrollInfo      *scroll);

void                nautilus_canvas_view_beam_in      (NautilusCanvasView *self);
void                nautilus_canvas_view_replay_beam_all (void);

G_END_DECLS
