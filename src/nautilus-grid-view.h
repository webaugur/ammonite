/*
 * Copyright (C) 2022 The GNOME project contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "nautilus-list-base.h"

G_BEGIN_DECLS

#define NAUTILUS_TYPE_GRID_VIEW (nautilus_grid_view_get_type())

G_DECLARE_FINAL_TYPE (NautilusGridView, nautilus_grid_view, NAUTILUS, GRID_VIEW, NautilusListBase)

NautilusGridView *nautilus_grid_view_new (void);

/* Ammonite: GNOME 2 style manual ("Arrange Items Manually") layout. */
gboolean nautilus_grid_view_get_manual_layout     (NautilusGridView *self);
gboolean nautilus_grid_view_can_manual_layout     (NautilusGridView *self);
void     nautilus_grid_view_set_manual_layout     (NautilusGridView *self,
                                                   gboolean          manual);
gboolean nautilus_grid_view_get_keep_aligned      (NautilusGridView *self);
void     nautilus_grid_view_set_keep_aligned      (NautilusGridView *self,
                                                   gboolean          keep_aligned);
void     nautilus_grid_view_clean_up              (NautilusGridView *self);
void     nautilus_grid_view_clean_up_selection    (NautilusGridView *self);
void     nautilus_grid_view_clean_up_by_name      (NautilusGridView *self);
void     nautilus_grid_view_clean_up_by_size      (NautilusGridView *self);
void     nautilus_grid_view_clean_up_by_type      (NautilusGridView *self);
void     nautilus_grid_view_clean_up_by_date      (NautilusGridView *self);
void     nautilus_grid_view_reset_icon_positions  (NautilusGridView *self);

G_END_DECLS
