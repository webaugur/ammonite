/*
 * Ammonite: GNOME 2 style freeform (manual) icon layout canvas.
 *
 * A GtkFixed hosted inside NautilusGridView's scrolled window. Each item of
 * the view model gets a NautilusGridCell placed at the "x,y" stored in the
 * file's metadata::ammonite-icon-position (falling back to the legacy GNOME 2
 * metadata::nautilus-icon-position). Unpositioned items are put into the
 * first free grid slot. Selection lives in the shared NautilusViewModel, so
 * NautilusFilesView actions, context menus and rename keep working.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <config.h>

#include "nautilus-canvas-view.h"

#include "nautilus-enums.h"
#include "nautilus-file.h"
#include "nautilus-global-preferences.h"
#include "nautilus-grid-cell.h"
#include "nautilus-list-base.h"
#include "nautilus-list-base-private.h"
#include "nautilus-metadata.h"
#include "nautilus-view-cell.h"
#include "nautilus-view-item.h"
#include "nautilus-view-model.h"
#include "nautilus-window.h"

#include <adwaita.h>
#include <math.h>
#include <stdio.h>

#define CANVAS_ORIGIN 12
#define CANVAS_SPACING 12
#define CANVAS_SLOT_EXTRA_HEIGHT 64

typedef struct
{
    NautilusViewItem *item; /* owned */
    GtkWidget *cell;        /* child of the canvas */
    guint position;
    int x;
    int y;
    gboolean has_position;
    int drag_origin_x;
    int drag_origin_y;
} CanvasChild;

typedef enum
{
    DRAG_NONE,
    DRAG_MOVE,
    DRAG_RUBBERBAND,
} CanvasDragMode;

struct _NautilusCanvasView
{
    GtkFixed parent_instance;

    NautilusListBase *list_base; /* not owned, it owns us */
    GQuark *caption_attributes;

    NautilusViewModel *model;
    GHashTable *children;        /* NautilusViewItem * -> CanvasChild * */
    GPtrArray *ordered;          /* CanvasChild *, model order (not owned) */
    guint reconcile_idle_id;

    gboolean keep_aligned;

    /* Pointer interaction state */
    CanvasDragMode drag_mode;
    gboolean drag_started;
    gboolean moved;
    gboolean collapse_on_release;
    gboolean activate_on_release;
    CanvasChild *press_child;
    guint anchor_position;
    double start_x;
    double start_y;
    double cur_x;
    double cur_y;
    double press_surface_x;      /* pointer position at press, surface coords */
    double press_surface_y;
    gboolean have_press_surface;
    GtkBitset *rubber_initial;

    /* TNG transporter beam-in (desktop) */
    guint beam_tick_id;
    gint64 beam_start_time;      /* frame clock time; 0 until the first frame */
    gboolean beam_active;
    gboolean beam_played;        /* the automatic beam ran (once per canvas) */
    gboolean beam_sound_pending;
};

G_DEFINE_FINAL_TYPE (NautilusCanvasView, nautilus_canvas_view, GTK_TYPE_FIXED)

static void
canvas_child_free (gpointer data)
{
    CanvasChild *child = data;

    if (child->item != NULL && nautilus_view_item_get_item_ui (child->item) == child->cell)
    {
        nautilus_view_item_set_item_ui (child->item, NULL);
    }
    g_clear_object (&child->item);
    g_free (child);
}

static guint
get_icon_size (NautilusCanvasView *self)
{
    guint icon_size = 64;

    g_object_get (self->list_base, "icon-size", &icon_size, NULL);
    return icon_size;
}

static void
get_cell_size (NautilusCanvasView *self,
               int                *cell_w,
               int                *slot_w,
               int                *slot_h)
{
    guint icon_size = get_icon_size (self);
    int w = 0;

    if (self->ordered != NULL && self->ordered->len > 0)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, 0);

        gtk_widget_measure (child->cell, GTK_ORIENTATION_HORIZONTAL, -1, &w, NULL, NULL, NULL);
    }
    if (w <= 0)
    {
        w = icon_size + 2 * 24 + 12;
    }

    *cell_w = w;
    *slot_w = w + CANVAS_SPACING;
    *slot_h = icon_size + CANVAS_SLOT_EXTRA_HEIGHT + CANVAS_SPACING;
}

static int
get_n_columns (NautilusCanvasView *self,
               int                 slot_w)
{
    GtkWidget *scrolled = gtk_widget_get_ancestor (GTK_WIDGET (self), GTK_TYPE_SCROLLED_WINDOW);
    int avail = scrolled != NULL ? gtk_widget_get_width (scrolled) : 0;

    if (avail <= 0)
    {
        avail = 800;
    }

    return MAX (1, (avail - CANVAS_ORIGIN) / slot_w);
}

static gboolean
parse_position (const char *value,
                int        *x,
                int        *y)
{
    int px, py;

    if (value == NULL || sscanf (value, "%d,%d", &px, &py) != 2)
    {
        return FALSE;
    }

    *x = MAX (0, px);
    *y = MAX (0, py);
    return TRUE;
}

static void
read_position (CanvasChild *child)
{
    NautilusFile *file = nautilus_view_item_get_file (child->item);

    child->has_position =
        parse_position (nautilus_file_get_metadata (file, NAUTILUS_METADATA_KEY_ICON_POSITION, NULL),
                        &child->x, &child->y) ||
        parse_position (nautilus_file_get_metadata (file, NAUTILUS_METADATA_KEY_LEGACY_ICON_POSITION, NULL),
                        &child->x, &child->y);
}

static void
save_position (CanvasChild *child)
{
    NautilusFile *file = nautilus_view_item_get_file (child->item);
    g_autofree char *value = g_strdup_printf ("%d,%d", child->x, child->y);

    nautilus_file_set_metadata (file, NAUTILUS_METADATA_KEY_ICON_POSITION, NULL, value);
}

static void
update_selection_states (NautilusCanvasView *self)
{
    if (self->model == NULL || self->ordered == NULL)
    {
        return;
    }

    for (guint i = 0; i < self->ordered->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, i);

        if (gtk_selection_model_is_selected (GTK_SELECTION_MODEL (self->model), child->position))
        {
            gtk_widget_set_state_flags (child->cell, GTK_STATE_FLAG_SELECTED, FALSE);
        }
        else
        {
            gtk_widget_unset_state_flags (child->cell, GTK_STATE_FLAG_SELECTED);
        }
    }
}

static gboolean
rect_overlaps_any (const GdkRectangle *rect,
                   GArray             *occupied)
{
    for (guint i = 0; i < occupied->len; i++)
    {
        if (gdk_rectangle_intersect (rect, &g_array_index (occupied, GdkRectangle, i), NULL))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Puts every child without a stored position into the first free grid slot,
 * leaving manually positioned icons alone. */
static void
auto_place (NautilusCanvasView *self)
{
    int cell_w, slot_w, slot_h, n_columns;
    g_autoptr (GArray) occupied = g_array_new (FALSE, FALSE, sizeof (GdkRectangle));
    guint slot = 0;

    get_cell_size (self, &cell_w, &slot_w, &slot_h);
    n_columns = get_n_columns (self, slot_w);

    for (guint i = 0; i < self->ordered->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, i);

        if (child->has_position)
        {
            GdkRectangle rect = { child->x, child->y, cell_w, slot_h - CANVAS_SPACING };
            g_array_append_val (occupied, rect);
        }
    }

    for (guint i = 0; i < self->ordered->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, i);

        if (child->has_position)
        {
            continue;
        }

        for (;; slot++)
        {
            GdkRectangle rect = {
                CANVAS_ORIGIN + (int) (slot % n_columns) * slot_w,
                CANVAS_ORIGIN + (int) (slot / n_columns) * slot_h,
                cell_w, slot_h - CANVAS_SPACING
            };

            if (!rect_overlaps_any (&rect, occupied))
            {
                child->x = rect.x;
                child->y = rect.y;
                child->has_position = TRUE;
                g_array_append_val (occupied, rect);
                slot++;
                break;
            }
        }
        gtk_fixed_move (GTK_FIXED (self), child->cell, child->x, child->y);
    }
}

/* ---- Ammonite: Star Trek TNG transporter beam-in ----
 *
 * When the desktop (ammonite-shell --desktop) first shows its icons, each icon
 * materializes inside a glowing transporter column full of shimmering
 * sparkles, with the transporter sound. Everything is drawn in snapshot()
 * from the frame clock: icons are drawn with gtk_snapshot_push_opacity (their
 * own widget opacity is never touched), and the tick callback removes itself
 * when the effect ends, so there is no cost afterwards.
 *
 * Timeline per icon (seconds, after a 0-150 ms random stagger):
 *   0.00-0.25  column ignites       0.12-1.50  sparkles shimmer
 *   0.20-1.20  icon fades 0 -> 100% (with a faint transporter flicker)
 *   1.10-1.55  column and sparkles dissolve; total 1.70 s
 *
 * Settings: com.webaugur.ammonite.preferences desktop-beam-in and
 * desktop-beam-in-sound. Replay: ammonite-shell --replay-beam, or SIGUSR1 to
 * the desktop process. AMMONITE_BEAM_PREVIEW=1 enables the beam in normal
 * windows (for previews); AMMONITE_BEAM_SOUND overrides the sound file.
 */

#define BEAM_STAGGER 0.15
#define BEAM_ICON_TIME 1.55
#define BEAM_TOTAL (BEAM_STAGGER + BEAM_ICON_TIME)
#define BEAM_PARTICLES 46
#define BEAM_SOUND_NAME "ammonite-transporter-beam.oga"

static GList *beam_canvases = NULL; /* every live canvas, not owned */

static GQuark
beam_seed_quark (void)
{
    return g_quark_from_static_string ("ammonite-beam-seed");
}

static double
beam_smooth (double x)
{
    x = CLAMP (x, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

static double
beam_rand (guint seed,
           guint j,
           guint k)
{
    guint32 h = seed * 0x9E3779B1u ^ (j + 1) * 0x85EBCA77u ^ (k + 1) * 0xC2B2AE3Du;

    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return (h & 0xFFFFFF) / (double) 0xFFFFFF;
}

static gboolean
beam_setting (const char *key)
{
    g_autoptr (GSettingsSchema) schema = NULL;

    g_object_get (nautilus_preferences, "settings-schema", &schema, NULL);
    /* An older installed schema without the key: use the shipped default. */
    if (schema == NULL || !g_settings_schema_has_key (schema, key))
    {
        return TRUE;
    }
    return g_settings_get_boolean (nautilus_preferences, key);
}

/* The desktop window, or any window when previewing. */
static gboolean
beam_target (NautilusCanvasView *self)
{
    GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (self));

    if (root == NULL)
    {
        return FALSE;
    }
    if (NAUTILUS_IS_WINDOW (root) && nautilus_window_is_desktop (NAUTILUS_WINDOW (root)))
    {
        return TRUE;
    }
    return g_getenv ("AMMONITE_BEAM_PREVIEW") != NULL;
}

static char *
beam_find_sound (void)
{
    const char *env = g_getenv ("AMMONITE_BEAM_SOUND");
    g_autofree char *user = NULL;
    g_autofree char *prefix = NULL;
    const char *sys_path = "/usr/share/ammonite/sounds/" BEAM_SOUND_NAME;

    if (env != NULL && *env != '\0')
    {
        return g_file_test (env, G_FILE_TEST_IS_REGULAR) ? g_strdup (env) : NULL;
    }

    user = g_build_filename (g_get_user_data_dir (), "ammonite", "sounds", BEAM_SOUND_NAME, NULL);
    if (g_file_test (user, G_FILE_TEST_IS_REGULAR))
    {
        return g_steal_pointer (&user);
    }
    prefix = g_build_filename (NAUTILUS_PREFIX_DATADIR, "ammonite", "sounds", BEAM_SOUND_NAME, NULL);
    if (g_file_test (prefix, G_FILE_TEST_IS_REGULAR))
    {
        return g_steal_pointer (&prefix);
    }
    return g_file_test (sys_path, G_FILE_TEST_IS_REGULAR) ? g_strdup (sys_path) : NULL;
}

/* Fire and forget; silently does nothing without a player, file or server. */
static void
beam_play_sound (void)
{
    static const char *players[] = { "pw-play", "paplay", NULL };
    g_autofree char *path = NULL;

    if (!beam_setting ("desktop-beam-in-sound"))
    {
        return;
    }
    path = beam_find_sound ();
    if (path == NULL)
    {
        return;
    }

    for (guint i = 0; players[i] != NULL; i++)
    {
        g_autofree char *bin = g_find_program_in_path (players[i]);
        char *argv[] = { bin, path, NULL };

        if (bin != NULL &&
            g_spawn_async (NULL, argv, NULL,
                           G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                           NULL, NULL, NULL, NULL))
        {
            return;
        }
    }
}

static void
beam_stop (NautilusCanvasView *self)
{
    if (self->beam_tick_id != 0)
    {
        gtk_widget_remove_tick_callback (GTK_WIDGET (self), self->beam_tick_id);
        self->beam_tick_id = 0;
    }
    self->beam_active = FALSE;
}

static gboolean
beam_tick (GtkWidget     *widget,
           GdkFrameClock *frame_clock,
           gpointer       user_data)
{
    NautilusCanvasView *self = NAUTILUS_CANVAS_VIEW (widget);
    gint64 now = gdk_frame_clock_get_frame_time (frame_clock);

    if (self->beam_start_time == 0)
    {
        /* First frame actually on screen: start the clock and the sound. */
        self->beam_start_time = now;
        if (self->beam_sound_pending)
        {
            self->beam_sound_pending = FALSE;
            beam_play_sound ();
        }
    }

    gtk_widget_queue_draw (widget);
    if ((now - self->beam_start_time) / (double) G_USEC_PER_SEC >= BEAM_TOTAL)
    {
        self->beam_tick_id = 0;
        self->beam_active = FALSE;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

void
nautilus_canvas_view_beam_in (NautilusCanvasView *self)
{
    g_return_if_fail (NAUTILUS_IS_CANVAS_VIEW (self));

    beam_stop (self);
    self->beam_played = TRUE;
    self->beam_active = TRUE;
    self->beam_start_time = 0;
    self->beam_sound_pending = TRUE;
    self->beam_tick_id = gtk_widget_add_tick_callback (GTK_WIDGET (self), beam_tick, NULL, NULL);
    gtk_widget_queue_draw (GTK_WIDGET (self));
}

void
nautilus_canvas_view_replay_beam_all (void)
{
    for (GList *l = beam_canvases; l != NULL; l = l->next)
    {
        NautilusCanvasView *self = l->data;

        if (gtk_widget_get_mapped (GTK_WIDGET (self)) && beam_target (self))
        {
            nautilus_canvas_view_beam_in (self);
        }
    }
}

/* The automatic beam: once per canvas, as soon as it is shown with icons. */
static void
beam_maybe_start (NautilusCanvasView *self)
{
    if (self->beam_played || self->ordered == NULL || self->ordered->len == 0 ||
        !beam_target (self))
    {
        return;
    }
    self->beam_played = TRUE;
    if (beam_setting ("desktop-beam-in"))
    {
        nautilus_canvas_view_beam_in (self);
    }
}

static double
beam_elapsed (NautilusCanvasView *self)
{
    GdkFrameClock *clock = gtk_widget_get_frame_clock (GTK_WIDGET (self));

    if (self->beam_start_time == 0 || clock == NULL)
    {
        return 0.0;
    }
    return (gdk_frame_clock_get_frame_time (clock) - self->beam_start_time) / (double) G_USEC_PER_SEC;
}

static void
beam_snapshot_column (NautilusCanvasView *self,
                      GtkSnapshot        *snapshot,
                      GtkWidget          *cell,
                      guint               seed,
                      double              t)
{
    double column = beam_smooth (t / 0.25) * (1.0 - beam_smooth ((t - 1.10) / 0.45));
    double sparkle = beam_smooth ((t - 0.12) / 0.20) * (1.0 - beam_smooth ((t - 1.00) / 0.50));
    double size = MAX (24.0, get_icon_size (self));
    graphene_rect_t bounds;
    double cx, cy, w, h, top;

    if ((column <= 0.001 && sparkle <= 0.001) ||
        !gtk_widget_compute_bounds (cell, GTK_WIDGET (self), &bounds))
    {
        return;
    }

    cx = bounds.origin.x + bounds.size.width / 2.0;
    cy = bounds.origin.y + 6.0 + size / 2.0; /* the icon, above the caption */
    w = size * 1.05;
    h = size * 2.1;
    top = cy - h / 2.0;

    if (column > 0.001)
    {
        /* Soft elliptical blue-white glow, fading at top and bottom. */
        GskColorStop glow[] = {
            { 0.00, { 0.86, 0.96, 1.00, 0.50 * column } },
            { 0.35, { 0.47, 0.80, 1.00, 0.30 * column } },
            { 0.70, { 0.25, 0.50, 1.00, 0.10 * column } },
            { 1.00, { 0.20, 0.40, 1.00, 0.00 } },
        };
        /* Bright narrow core with a faint amber rim, soft on every edge. */
        GskColorStop core[] = {
            { 0.00, { 0.97, 0.99, 1.00, 0.55 * column } },
            { 0.45, { 0.90, 0.97, 1.00, 0.30 * column } },
            { 0.80, { 1.00, 0.86, 0.52, 0.08 * column } },
            { 1.00, { 1.00, 0.85, 0.50, 0.00 } },
        };

        gtk_snapshot_append_radial_gradient (snapshot,
                                             &GRAPHENE_RECT_INIT (cx - w / 2.0, top, w, h),
                                             &GRAPHENE_POINT_INIT (cx, cy),
                                             w / 2.0, h / 2.0, 0.0, 1.0,
                                             glow, G_N_ELEMENTS (glow));
        gtk_snapshot_append_radial_gradient (snapshot,
                                             &GRAPHENE_RECT_INIT (cx - size * 0.16, top + h * 0.04, size * 0.32, h * 0.92),
                                             &GRAPHENE_POINT_INIT (cx, cy),
                                             size * 0.16, h * 0.46, 0.0, 1.0,
                                             core, G_N_ELEMENTS (core));
    }

    if (sparkle <= 0.001)
    {
        return;
    }

    /* Shimmering particles: tiny cyan/white/gold streaks drifting up and down
     * the column and twinkling, deterministic per icon. */
    for (guint j = 0; j < BEAM_PARTICLES; j++)
    {
        double r1 = beam_rand (seed, j, 1);
        double r2 = beam_rand (seed, j, 2);
        double r3 = beam_rand (seed, j, 3);
        double r4 = beam_rand (seed, j, 4);
        double r5 = beam_rand (seed, j, 5);
        double spread = (r1 - 0.5) * (r1 - 0.5) * 4.0 * (r1 < 0.5 ? -1.0 : 1.0);
        double px = cx + spread * w * 0.42;
        double speed = (0.25 + 0.85 * r2) * size * (r3 < 0.5 ? -1.0 : 1.0);
        double y = fmod (r4 * h + speed * t + 100.0 * h, h);
        double twinkle = pow (0.5 + 0.5 * sin (2.0 * G_PI * (3.0 + 9.0 * r5) * t + 6.283 * r1), 3.0);
        double falloff = pow (MAX (0.0, 1.0 - fabs (y - h / 2.0) / (h / 2.0)), 0.6);
        double a = sparkle * twinkle * falloff;
        double pw = 1.0 + 1.4 * r2;
        double ph = pw * (1.5 + 3.0 * r3);
        GdkRGBA color;

        if (a < 0.02)
        {
            continue;
        }
        if (r5 > 0.86)
        {
            color = (GdkRGBA) { 1.00, 0.84, 0.47, a }; /* TNG gold */
        }
        else if (r5 > 0.45)
        {
            color = (GdkRGBA) { 0.95, 0.98, 1.00, a };
        }
        else
        {
            color = (GdkRGBA) { 0.55, 0.88, 1.00, a };
        }
        gtk_snapshot_append_color (snapshot, &color,
                                   &GRAPHENE_RECT_INIT (px - pw / 2.0, top + y - ph / 2.0, pw, ph));
        if (twinkle > 0.8 && r4 > 0.7)
        {
            /* The brightest ones flash a tiny cross. */
            color.alpha = a * 0.7;
            gtk_snapshot_append_color (snapshot, &color,
                                       &GRAPHENE_RECT_INIT (px - ph / 2.0, top + y - 0.5, ph, 1.0));
        }
    }
}

static void
beam_snapshot (NautilusCanvasView *self,
               GtkSnapshot        *snapshot)
{
    GtkWidget *widget = GTK_WIDGET (self);
    double elapsed = beam_elapsed (self);

    for (GtkWidget *child = gtk_widget_get_first_child (widget);
         child != NULL;
         child = gtk_widget_get_next_sibling (child))
    {
        guint seed = GPOINTER_TO_UINT (g_object_get_qdata (G_OBJECT (child), beam_seed_quark ()));
        double t, alpha;

        if (seed == 0)
        {
            gtk_widget_snapshot_child (widget, child, snapshot);
            continue;
        }

        t = elapsed - BEAM_STAGGER * (seed % 1000) / 999.0;
        alpha = beam_smooth ((t - 0.20) / 1.00);
        if (t < 1.25)
        {
            /* Faint transporter flicker while materializing. */
            alpha *= 1.0 - 0.18 * sin (G_PI * beam_smooth ((t - 0.15) / 1.1)) *
                     (0.5 + 0.5 * sin (2.0 * G_PI * 17.0 * t + seed % 7));
        }

        if (alpha >= 0.999)
        {
            gtk_widget_snapshot_child (widget, child, snapshot);
        }
        else if (alpha > 0.001)
        {
            gtk_snapshot_push_opacity (snapshot, alpha);
            gtk_widget_snapshot_child (widget, child, snapshot);
            gtk_snapshot_pop (snapshot);
        }
        beam_snapshot_column (self, snapshot, child, seed, t);
    }
}

static CanvasChild *
create_child (NautilusCanvasView *self,
              NautilusViewItem   *item)
{
    CanvasChild *child = g_new0 (CanvasChild, 1);
    NautilusGridCell *cell = nautilus_grid_cell_new (self->list_base);

    child->item = g_object_ref (item);
    child->cell = GTK_WIDGET (cell);

    g_object_bind_property (self->list_base, "icon-size",
                            cell, "icon-size",
                            G_BINDING_SYNC_CREATE);
    nautilus_grid_cell_set_caption_attributes (cell, self->caption_attributes);
    nautilus_view_cell_set_item (NAUTILUS_VIEW_CELL (cell), item);
    nautilus_view_item_set_item_ui (item, child->cell);
    gtk_widget_set_halign (child->cell, GTK_ALIGN_START);
    gtk_widget_set_valign (child->cell, GTK_ALIGN_START);

    read_position (child);
    /* Non-zero seed marks the cell as an icon for the beam-in effect. */
    g_object_set_qdata (G_OBJECT (child->cell), beam_seed_quark (),
                        GUINT_TO_POINTER ((guint) g_random_int_range (1, G_MAXINT32)));
    gtk_fixed_put (GTK_FIXED (self), child->cell, child->x, child->y);

    return child;
}

static void
remove_child (NautilusCanvasView *self,
              CanvasChild        *child)
{
    if (self->press_child == child)
    {
        self->press_child = NULL;
    }
    gtk_fixed_remove (GTK_FIXED (self), child->cell);
}

static void
reconcile (NautilusCanvasView *self)
{
    g_autoptr (GHashTable) old = NULL;
    GHashTableIter iter;
    gpointer value;
    guint n_items;

    g_clear_handle_id (&self->reconcile_idle_id, g_source_remove);

    old = self->children;
    self->children = g_hash_table_new_full (g_direct_hash, g_direct_equal, NULL, canvas_child_free);
    g_ptr_array_set_size (self->ordered, 0);

    n_items = self->model != NULL ? g_list_model_get_n_items (G_LIST_MODEL (self->model)) : 0;
    for (guint i = 0; i < n_items && self->model != NULL; i++)
    {
        g_autoptr (GtkTreeListRow) row = g_list_model_get_item (G_LIST_MODEL (self->model), i);
        g_autoptr (NautilusViewItem) item = NULL;
        CanvasChild *child;

        if (!GTK_IS_TREE_LIST_ROW (row))
        {
            continue;
        }
        item = gtk_tree_list_row_get_item (row);
        if (item == NULL)
        {
            continue;
        }

        if (g_hash_table_steal_extended (old, item, NULL, (gpointer *) &child))
        {
            if (nautilus_view_item_get_item_ui (item) != child->cell)
            {
                nautilus_view_item_set_item_ui (item, child->cell);
            }
        }
        else
        {
            child = create_child (self, item);
        }

        if (child->position != i || nautilus_view_cell_get_position (NAUTILUS_VIEW_CELL (child->cell)) != i)
        {
            child->position = i;
            g_object_set (child->cell, "position", i, NULL);
        }
        g_hash_table_insert (self->children, item, child);
        g_ptr_array_add (self->ordered, child);
    }

    g_hash_table_iter_init (&iter, old);
    while (g_hash_table_iter_next (&iter, NULL, &value))
    {
        remove_child (self, value);
    }
    /* "old" frees the removed children. */

    auto_place (self);
    update_selection_states (self);
    beam_maybe_start (self);
}

static gboolean
reconcile_idle (gpointer user_data)
{
    NautilusCanvasView *self = user_data;

    self->reconcile_idle_id = 0;
    reconcile (self);
    return G_SOURCE_REMOVE;
}

static void
on_items_changed (NautilusCanvasView *self)
{
    if (self->reconcile_idle_id == 0)
    {
        self->reconcile_idle_id = g_idle_add (reconcile_idle, self);
    }
}

void
nautilus_canvas_view_set_model (NautilusCanvasView *self,
                                NautilusViewModel  *model)
{
    g_return_if_fail (NAUTILUS_IS_CANVAS_VIEW (self));

    if (self->model == model)
    {
        if (model != NULL)
        {
            reconcile (self);
        }
        return;
    }

    if (self->model != NULL)
    {
        g_signal_handlers_disconnect_by_data (self->model, self);
        g_clear_object (&self->model);
    }

    if (model != NULL)
    {
        self->model = g_object_ref (model);
        g_signal_connect_swapped (model, "items-changed", G_CALLBACK (on_items_changed), self);
        g_signal_connect_swapped (model, "selection-changed", G_CALLBACK (update_selection_states), self);
    }

    reconcile (self);
}

void
nautilus_canvas_view_set_keep_aligned (NautilusCanvasView *self,
                                       gboolean            keep_aligned)
{
    self->keep_aligned = keep_aligned;
}


/* ---- Ammonite: Clean Up commands (GNOME 2 / Classic Mac OS style) ---- */

typedef enum
{
    CLEAN_UP_NEAREST,
    CLEAN_UP_BY_NAME,
    CLEAN_UP_BY_SIZE,
    CLEAN_UP_BY_TYPE,
    CLEAN_UP_BY_DATE,
} CleanUpMode;

typedef struct
{
    CanvasChild *child;
    int col;
    int row;
    double dist;
} SnapCandidate;

static int
compare_snap_candidates (gconstpointer a,
                         gconstpointer b)
{
    const SnapCandidate *ca = a;
    const SnapCandidate *cb = b;

    if (ca->dist < cb->dist)
    {
        return -1;
    }
    if (ca->dist > cb->dist)
    {
        return 1;
    }
    /* Tie-break: top-left first. */
    if (ca->child->y != cb->child->y)
    {
        return ca->child->y < cb->child->y ? -1 : 1;
    }
    if (ca->child->x != cb->child->x)
    {
        return ca->child->x < cb->child->x ? -1 : 1;
    }
    return 0;
}

static gboolean
child_is_selected (NautilusCanvasView *self,
                   CanvasChild        *child)
{
    return self->model != NULL &&
           gtk_selection_model_is_selected (GTK_SELECTION_MODEL (self->model), child->position);
}

static void
grid_cell_rect (int           col,
                int           row,
                int           cell_w,
                int           slot_w,
                int           slot_h,
                GdkRectangle *rect)
{
    rect->x = CANVAS_ORIGIN + col * slot_w;
    rect->y = CANVAS_ORIGIN + row * slot_h;
    rect->width = cell_w;
    rect->height = slot_h - CANVAS_SPACING;
}

/* Snaps icons to the nearest unoccupied grid cell, keeping approximate
 * positions. Icons are placed in order of distance to their nearest cell
 * (top-left first on ties). When selection_only is TRUE only selected icons
 * move; unselected icons keep their place and block the cells they cover. */
static void
clean_up_nearest (NautilusCanvasView *self,
                  gboolean            selection_only)
{
    int cell_w, slot_w, slot_h;
    g_autoptr (GArray) occupied = g_array_new (FALSE, FALSE, sizeof (GdkRectangle));
    g_autoptr (GArray) movers = g_array_new (FALSE, FALSE, sizeof (SnapCandidate));

    get_cell_size (self, &cell_w, &slot_w, &slot_h);

    for (guint i = 0; i < self->ordered->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, i);

        if (selection_only && !child_is_selected (self, child))
        {
            GdkRectangle rect = { child->x, child->y, cell_w, slot_h - CANVAS_SPACING };
            g_array_append_val (occupied, rect);
        }
        else
        {
            SnapCandidate c = { child, 0, 0, 0.0 };
            double dx, dy;

            c.col = MAX (0, (int) lround ((child->x - CANVAS_ORIGIN) / (double) slot_w));
            c.row = MAX (0, (int) lround ((child->y - CANVAS_ORIGIN) / (double) slot_h));
            dx = child->x - (CANVAS_ORIGIN + c.col * slot_w);
            dy = child->y - (CANVAS_ORIGIN + c.row * slot_h);
            c.dist = dx * dx + dy * dy;
            g_array_append_val (movers, c);
        }
    }

    g_array_sort (movers, compare_snap_candidates);

    for (guint i = 0; i < movers->len; i++)
    {
        SnapCandidate *c = &g_array_index (movers, SnapCandidate, i);
        int best_col = -1, best_row = -1;
        double best_dist = 0;

        for (int radius = 0; best_col < 0 || radius <= (int) ceil (sqrt (best_dist) / MIN (slot_w, slot_h)) + 1; radius++)
        {
            for (int dr = -radius; dr <= radius; dr++)
            {
                for (int dc = -radius; dc <= radius; dc++)
                {
                    int col = c->col + dc;
                    int row = c->row + dr;
                    GdkRectangle rect;
                    double ddx, ddy, dist;

                    if (MAX (ABS (dr), ABS (dc)) != radius || col < 0 || row < 0)
                    {
                        continue;
                    }
                    grid_cell_rect (col, row, cell_w, slot_w, slot_h, &rect);
                    if (rect_overlaps_any (&rect, occupied))
                    {
                        continue;
                    }
                    ddx = c->child->x - rect.x;
                    ddy = c->child->y - rect.y;
                    dist = ddx * ddx + ddy * ddy;
                    if (best_col < 0 || dist < best_dist - 0.5 ||
                        (fabs (dist - best_dist) <= 0.5 &&
                         (row < best_row || (row == best_row && col < best_col))))
                    {
                        best_col = col;
                        best_row = row;
                        best_dist = dist;
                    }
                }
            }
            if (radius > 10000)
            {
                break;
            }
        }

        if (best_col < 0)
        {
            best_col = c->col;
            best_row = c->row;
        }

        {
            GdkRectangle rect;

            grid_cell_rect (best_col, best_row, cell_w, slot_w, slot_h, &rect);
            g_array_append_val (occupied, rect);
            c->child->x = rect.x;
            c->child->y = rect.y;
            c->child->has_position = TRUE;
            gtk_fixed_move (GTK_FIXED (self), c->child->cell, c->child->x, c->child->y);
            save_position (c->child);
        }
    }
}

static int
compare_for_clean_up (gconstpointer a,
                      gconstpointer b,
                      gpointer      user_data)
{
    NautilusFileSortType clean_up_sort_type = GPOINTER_TO_INT (user_data);
    const CanvasChild *ca = *(CanvasChild * const *) a;
    const CanvasChild *cb = *(CanvasChild * const *) b;
    gboolean dirs_first = g_settings_get_boolean (gtk_filechooser_preferences,
                                                  NAUTILUS_PREFERENCES_SORT_DIRECTORIES_FIRST);
    int result = nautilus_file_compare_for_sort (nautilus_view_item_get_file (ca->item),
                                                 nautilus_view_item_get_file (cb->item),
                                                 clean_up_sort_type,
                                                 dirs_first, FALSE);

    if (result == 0 && clean_up_sort_type != NAUTILUS_FILE_SORT_BY_DISPLAY_NAME)
    {
        result = nautilus_file_compare_for_sort (nautilus_view_item_get_file (ca->item),
                                                 nautilus_view_item_get_file (cb->item),
                                                 NAUTILUS_FILE_SORT_BY_DISPLAY_NAME,
                                                 dirs_first, FALSE);
    }
    return result;
}

static void
clean_up_sorted (NautilusCanvasView  *self,
                 NautilusFileSortType sort_type)
{
    int cell_w, slot_w, slot_h, n_columns;
    g_autoptr (GPtrArray) sorted = NULL;

    get_cell_size (self, &cell_w, &slot_w, &slot_h);
    n_columns = get_n_columns (self, slot_w);

    sorted = g_ptr_array_copy (self->ordered, NULL, NULL);
    g_ptr_array_sort_with_data (sorted, compare_for_clean_up, GINT_TO_POINTER (sort_type));

    for (guint i = 0; i < sorted->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (sorted, i);

        child->x = CANVAS_ORIGIN + (int) (i % n_columns) * slot_w;
        child->y = CANVAS_ORIGIN + (int) (i / n_columns) * slot_h;
        child->has_position = TRUE;
        gtk_fixed_move (GTK_FIXED (self), child->cell, child->x, child->y);
        save_position (child);
    }
}

static void
clean_up (NautilusCanvasView *self,
          CleanUpMode         mode,
          gboolean            selection_only)
{
    g_return_if_fail (NAUTILUS_IS_CANVAS_VIEW (self));

    if (self->reconcile_idle_id != 0)
    {
        reconcile (self);
    }
    if (self->ordered == NULL)
    {
        return;
    }

    switch (mode)
    {
        case CLEAN_UP_NEAREST:
            clean_up_nearest (self, selection_only);
            break;
        case CLEAN_UP_BY_NAME:
            clean_up_sorted (self, NAUTILUS_FILE_SORT_BY_DISPLAY_NAME);
            break;
        case CLEAN_UP_BY_SIZE:
            clean_up_sorted (self, NAUTILUS_FILE_SORT_BY_SIZE);
            break;
        case CLEAN_UP_BY_TYPE:
            clean_up_sorted (self, NAUTILUS_FILE_SORT_BY_TYPE);
            break;
        case CLEAN_UP_BY_DATE:
            clean_up_sorted (self, NAUTILUS_FILE_SORT_BY_MTIME);
            break;
    }
}

void
nautilus_canvas_view_clean_up (NautilusCanvasView *self)
{
    clean_up (self, CLEAN_UP_NEAREST, FALSE);
}

void
nautilus_canvas_view_clean_up_selection (NautilusCanvasView *self)
{
    clean_up (self, CLEAN_UP_NEAREST, TRUE);
}

void
nautilus_canvas_view_clean_up_by_name (NautilusCanvasView *self)
{
    clean_up (self, CLEAN_UP_BY_NAME, FALSE);
}

void
nautilus_canvas_view_clean_up_by_size (NautilusCanvasView *self)
{
    clean_up (self, CLEAN_UP_BY_SIZE, FALSE);
}

void
nautilus_canvas_view_clean_up_by_type (NautilusCanvasView *self)
{
    clean_up (self, CLEAN_UP_BY_TYPE, FALSE);
}

void
nautilus_canvas_view_clean_up_by_date (NautilusCanvasView *self)
{
    clean_up (self, CLEAN_UP_BY_DATE, FALSE);
}

/* Forgets every stored icon position, so the folder goes back to the default
 * auto-placed grid. The legacy GNOME 2 key is cleared too, otherwise it would
 * be read back as a fallback. */
void
nautilus_canvas_view_reset_icon_positions (NautilusCanvasView *self)
{
    g_return_if_fail (NAUTILUS_IS_CANVAS_VIEW (self));

    if (self->reconcile_idle_id != 0)
    {
        reconcile (self);
    }

    for (guint i = 0; self->ordered != NULL && i < self->ordered->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, i);
        NautilusFile *file = nautilus_view_item_get_file (child->item);

        nautilus_file_set_metadata (file, NAUTILUS_METADATA_KEY_ICON_POSITION, NULL, NULL);
        nautilus_file_set_metadata (file, NAUTILUS_METADATA_KEY_LEGACY_ICON_POSITION, NULL, NULL);
        child->has_position = FALSE;
        child->x = 0;
        child->y = 0;
    }

    if (self->ordered != NULL)
    {
        auto_place (self);
    }
    gtk_widget_queue_resize (GTK_WIDGET (self));
}

void
nautilus_canvas_view_scroll_to (NautilusCanvasView *self,
                                guint               position,
                                GtkListScrollFlags  flags,
                                GtkScrollInfo      *scroll)
{
    gboolean scroll_v = (scroll == NULL || gtk_scroll_info_get_enable_vertical (scroll));
    gboolean scroll_h = (scroll == NULL || gtk_scroll_info_get_enable_horizontal (scroll));

    /* GtkGridView takes ownership of the scroll info; so do we. */
    g_clear_pointer (&scroll, gtk_scroll_info_unref);

    if (self->model == NULL || position >= self->ordered->len)
    {
        return;
    }

    if (flags & GTK_LIST_SCROLL_SELECT)
    {
        gtk_selection_model_select_item (GTK_SELECTION_MODEL (self->model), position, TRUE);
        self->anchor_position = position;
    }

    if (scroll_v || scroll_h)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, position);
        GtkWidget *scrolled = gtk_widget_get_ancestor (GTK_WIDGET (self), GTK_TYPE_SCROLLED_WINDOW);
        int cell_w, slot_w, slot_h;

        if (scrolled == NULL)
        {
            return;
        }
        get_cell_size (self, &cell_w, &slot_w, &slot_h);
        if (scroll_v)
        {
            gtk_adjustment_clamp_page (gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (scrolled)),
                                       child->y, child->y + slot_h);
        }
        if (scroll_h)
        {
            gtk_adjustment_clamp_page (gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (scrolled)),
                                       child->x, child->x + slot_w);
        }
    }
}

/* ---- Pointer handling ---- */

static CanvasChild *
child_at (NautilusCanvasView *self,
          double              x,
          double              y)
{
    GtkWidget *widget = gtk_widget_pick (GTK_WIDGET (self), x, y, GTK_PICK_DEFAULT);

    while (widget != NULL && widget != GTK_WIDGET (self))
    {
        if (gtk_widget_get_parent (widget) == GTK_WIDGET (self) && NAUTILUS_IS_VIEW_CELL (widget))
        {
            g_autoptr (NautilusViewItem) item = nautilus_view_cell_get_item (NAUTILUS_VIEW_CELL (widget));

            return item != NULL ? g_hash_table_lookup (self->children, item) : NULL;
        }
        widget = gtk_widget_get_parent (widget);
    }

    return NULL;
}

static gboolean
is_selected (NautilusCanvasView *self,
             CanvasChild        *child)
{
    return gtk_selection_model_is_selected (GTK_SELECTION_MODEL (self->model), child->position);
}

static void
reset_pointer_state (NautilusCanvasView *self)
{
    self->drag_mode = DRAG_NONE;
    self->drag_started = FALSE;
    self->moved = FALSE;
    self->collapse_on_release = FALSE;
    self->activate_on_release = FALSE;
    self->press_child = NULL;
    g_clear_pointer (&self->rubber_initial, gtk_bitset_unref);
}

static void
on_click_pressed (GtkGestureClick *gesture,
                  int              n_press,
                  double           x,
                  double           y,
                  gpointer         user_data)
{
    NautilusCanvasView *self = user_data;
    guint button = gtk_gesture_single_get_current_button (GTK_GESTURE_SINGLE (gesture));
    GdkModifierType mods = gtk_event_controller_get_current_event_state (GTK_EVENT_CONTROLLER (gesture));
    gboolean ctrl = (mods & GDK_CONTROL_MASK) != 0;
    gboolean shift = (mods & GDK_SHIFT_MASK) != 0;
    GtkSelectionModel *model;
    CanvasChild *child;

    if (self->model == NULL)
    {
        return;
    }
    model = GTK_SELECTION_MODEL (self->model);

    if (n_press == 1)
    {
        reset_pointer_state (self);
    }

    child = child_at (self, x, y);
    if (child == NULL)
    {
        /* Empty canvas: NautilusListBase's own background gesture clears the
         * selection and pops the background menu. We only arm rubberbanding.
         * Right-click pops the background menu ourselves and keeps the
         * selection, so "Clean Up Selection" can act on it (Classic Mac OS). */
        if (button == GDK_BUTTON_SECONDARY && n_press == 1)
        {
            graphene_point_t p;

            if (!gtk_widget_compute_point (GTK_WIDGET (self), GTK_WIDGET (self->list_base),
                                           &GRAPHENE_POINT_INIT ((float) x, (float) y), &p))
            {
                p = GRAPHENE_POINT_INIT ((float) x, (float) y);
            }
            gtk_gesture_set_state (GTK_GESTURE (gesture), GTK_EVENT_SEQUENCE_CLAIMED);
            g_signal_emit_by_name (self->list_base, "popup-background-context-menu",
                                   (double) p.x, (double) p.y);
            return;
        }
        if (button == GDK_BUTTON_PRIMARY && n_press == 1 &&
            !nautilus_view_model_get_single_selection (self->model))
        {
            self->drag_mode = DRAG_RUBBERBAND;
            self->rubber_initial = (ctrl || shift) ? gtk_selection_model_get_selection (model)
                                                   : gtk_bitset_new_empty ();
        }
        return;
    }

    gtk_gesture_set_state (GTK_GESTURE (gesture), GTK_EVENT_SEQUENCE_CLAIMED);
    gtk_widget_grab_focus (GTK_WIDGET (self));

    if (button == GDK_BUTTON_PRIMARY && n_press == 1)
    {
        int policy = g_settings_get_enum (nautilus_preferences, NAUTILUS_PREFERENCES_CLICK_POLICY);

        if (ctrl && !nautilus_view_model_get_single_selection (self->model))
        {
            if (is_selected (self, child))
            {
                gtk_selection_model_unselect_item (model, child->position);
            }
            else
            {
                gtk_selection_model_select_item (model, child->position, FALSE);
            }
            self->anchor_position = child->position;
        }
        else if (shift && !nautilus_view_model_get_single_selection (self->model))
        {
            guint a = MIN (self->anchor_position, child->position);
            guint b = MAX (self->anchor_position, child->position);

            if (a >= self->ordered->len)
            {
                a = child->position;
            }
            gtk_selection_model_select_range (model, a, b - a + 1, FALSE);
        }
        else
        {
            if (is_selected (self, child))
            {
                self->collapse_on_release = TRUE;
            }
            else
            {
                gtk_selection_model_select_item (model, child->position, TRUE);
            }
            self->anchor_position = child->position;
        }

        self->press_child = child;
        self->drag_mode = DRAG_MOVE;
        self->activate_on_release = (policy == NAUTILUS_CLICK_POLICY_SINGLE && !ctrl && !shift);
    }
    else if (button == GDK_BUTTON_PRIMARY && n_press == 2)
    {
        self->drag_mode = DRAG_NONE;
        self->collapse_on_release = FALSE;
        if (!ctrl && !shift)
        {
            if (!is_selected (self, child))
            {
                gtk_selection_model_select_item (model, child->position, TRUE);
            }
            nautilus_list_base_activate_selection (self->list_base,
                                                   nautilus_list_base_folder_open_in_new_tab (self->list_base, FALSE));
        }
        else if (shift && !ctrl)
        {
            /* Shift+double-click: open and, in spatial mode, close this window. */
            gtk_selection_model_select_item (model, child->position, TRUE);
            g_signal_emit_by_name (self->list_base, "activate-selection", NAUTILUS_OPEN_FLAG_CLOSE_PARENT);
        }
    }
    else if (button == GDK_BUTTON_MIDDLE && n_press == 1)
    {
        if (!is_selected (self, child))
        {
            gtk_selection_model_select_item (model, child->position, TRUE);
        }
        nautilus_list_base_activate_selection (self->list_base,
                                               nautilus_list_base_folder_open_in_new_tab (self->list_base, TRUE));
    }
    else if (button == GDK_BUTTON_SECONDARY && n_press == 1)
    {
        graphene_point_t p;

        if (!is_selected (self, child))
        {
            gtk_selection_model_select_item (model, child->position, TRUE);
        }
        if (!gtk_widget_compute_point (GTK_WIDGET (self), child->cell,
                                       &GRAPHENE_POINT_INIT ((float) x, (float) y), &p))
        {
            p = GRAPHENE_POINT_INIT (0, 0);
        }
        g_signal_emit_by_name (self->list_base, "popup-selection-context-menu",
                               (double) p.x, (double) p.y, child->cell);
    }
}

static void
on_click_released (GtkGestureClick *gesture,
                   int              n_press,
                   double           x,
                   double           y,
                   gpointer         user_data)
{
    NautilusCanvasView *self = user_data;

    if (self->model != NULL && self->press_child != NULL && !self->moved)
    {
        if (self->collapse_on_release || self->activate_on_release)
        {
            gtk_selection_model_select_item (GTK_SELECTION_MODEL (self->model),
                                             self->press_child->position, TRUE);
        }
        if (self->activate_on_release)
        {
            nautilus_list_base_activate_selection (self->list_base,
                                                   nautilus_list_base_folder_open_in_new_tab (self->list_base, FALSE));
        }
    }
    self->collapse_on_release = FALSE;
    self->activate_on_release = FALSE;
}

/* Pointer position of the event being handled, in surface coordinates. Unlike
 * widget coordinates these do not change when the scrolled window scrolls, so
 * they measure how far the hand actually moved the mouse. */
static gboolean
get_event_surface_position (GtkEventController *controller,
                            double             *x,
                            double             *y)
{
    GdkEvent *event = gtk_event_controller_get_current_event (controller);

    return event != NULL && gdk_event_get_position (event, x, y);
}

static void
on_drag_begin (GtkGestureDrag *gesture,
               double          start_x,
               double          start_y,
               gpointer        user_data)
{
    NautilusCanvasView *self = user_data;

    self->start_x = self->cur_x = start_x;
    self->start_y = self->cur_y = start_y;
    self->drag_started = FALSE;
    self->moved = FALSE;
    self->have_press_surface = get_event_surface_position (GTK_EVENT_CONTROLLER (gesture),
                                                           &self->press_surface_x,
                                                           &self->press_surface_y);
}

static void
update_rubberband_selection (NautilusCanvasView *self)
{
    graphene_rect_t band;
    g_autoptr (GtkBitset) selected = NULL;
    g_autoptr (GtkBitset) mask = NULL;
    guint n_items = g_list_model_get_n_items (G_LIST_MODEL (self->model));

    graphene_rect_init (&band,
                        MIN (self->start_x, self->cur_x), MIN (self->start_y, self->cur_y),
                        fabs (self->cur_x - self->start_x), fabs (self->cur_y - self->start_y));

    selected = self->rubber_initial != NULL ? gtk_bitset_copy (self->rubber_initial) : gtk_bitset_new_empty ();
    for (guint i = 0; i < self->ordered->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, i);
        graphene_rect_t bounds;

        if (gtk_widget_compute_bounds (child->cell, GTK_WIDGET (self), &bounds) &&
            graphene_rect_intersection (&band, &bounds, NULL))
        {
            gtk_bitset_add (selected, child->position);
        }
    }

    mask = gtk_bitset_new_range (0, n_items);
    gtk_selection_model_set_selection (GTK_SELECTION_MODEL (self->model), selected, mask);
}

static void
on_drag_update (GtkGestureDrag *gesture,
                double          offset_x,
                double          offset_y,
                gpointer        user_data)
{
    NautilusCanvasView *self = user_data;

    if (self->drag_mode == DRAG_NONE || self->model == NULL)
    {
        return;
    }

    self->cur_x = self->start_x + offset_x;
    self->cur_y = self->start_y + offset_y;

    if (!self->drag_started)
    {
        double sx, sy;

        /* Only a real pointer movement may start a move or rubberband. A wheel
         * tick (or a jittery wheel encoder) while the button is held scrolls
         * the canvas under a motionless pointer, which shifts the
         * widget-relative offset by the scroll delta; using it here turned
         * plain clicks into icon moves to a "random" place. */
        if (self->have_press_surface &&
            get_event_surface_position (GTK_EVENT_CONTROLLER (gesture), &sx, &sy))
        {
            if (!gtk_drag_check_threshold (GTK_WIDGET (self), 0, 0,
                                           (int) (sx - self->press_surface_x),
                                           (int) (sy - self->press_surface_y)))
            {
                return;
            }
        }
        else if (!gtk_drag_check_threshold (GTK_WIDGET (self), 0, 0, (int) offset_x, (int) offset_y))
        {
            return;
        }
        self->drag_started = TRUE;
        gtk_gesture_set_state (GTK_GESTURE (gesture), GTK_EVENT_SEQUENCE_CLAIMED);

        if (self->drag_mode == DRAG_MOVE)
        {
            for (guint i = 0; i < self->ordered->len; i++)
            {
                CanvasChild *child = g_ptr_array_index (self->ordered, i);

                child->drag_origin_x = child->x;
                child->drag_origin_y = child->y;
            }
        }
    }

    if (self->drag_mode == DRAG_MOVE)
    {
        self->moved = TRUE;
        for (guint i = 0; i < self->ordered->len; i++)
        {
            CanvasChild *child = g_ptr_array_index (self->ordered, i);

            if (!is_selected (self, child))
            {
                continue;
            }
            child->x = MAX (0, child->drag_origin_x + (int) offset_x);
            child->y = MAX (0, child->drag_origin_y + (int) offset_y);
            gtk_fixed_move (GTK_FIXED (self), child->cell, child->x, child->y);
        }
    }
    else if (self->drag_mode == DRAG_RUBBERBAND)
    {
        update_rubberband_selection (self);
        gtk_widget_queue_draw (GTK_WIDGET (self));
    }
}

static int
snap (int value,
      int step)
{
    int k = (int) floor ((double) (value - CANVAS_ORIGIN) / step + 0.5);

    return MAX (0, CANVAS_ORIGIN + MAX (0, k) * step);
}

static void
on_drag_end (GtkGestureDrag *gesture,
             double          offset_x,
             double          offset_y,
             gpointer        user_data)
{
    NautilusCanvasView *self = user_data;

    if (self->drag_started && self->drag_mode == DRAG_MOVE && self->model != NULL)
    {
        int cell_w, slot_w, slot_h;

        get_cell_size (self, &cell_w, &slot_w, &slot_h);
        for (guint i = 0; i < self->ordered->len; i++)
        {
            CanvasChild *child = g_ptr_array_index (self->ordered, i);

            if (!is_selected (self, child))
            {
                continue;
            }
            if (self->keep_aligned)
            {
                child->x = snap (child->x, slot_w);
                child->y = snap (child->y, slot_h);
                gtk_fixed_move (GTK_FIXED (self), child->cell, child->x, child->y);
            }
            child->has_position = TRUE;
            save_position (child);
        }
    }

    if (self->drag_mode == DRAG_RUBBERBAND)
    {
        gtk_widget_queue_draw (GTK_WIDGET (self));
    }
    self->drag_mode = DRAG_NONE;
    self->drag_started = FALSE;
    g_clear_pointer (&self->rubber_initial, gtk_bitset_unref);
}

static gboolean
on_key_pressed (GtkEventControllerKey *controller,
                guint                  keyval,
                guint                  keycode,
                GdkModifierType        state,
                gpointer               user_data)
{
    NautilusCanvasView *self = user_data;

    if ((keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter || keyval == GDK_KEY_ISO_Enter) &&
        (state & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SHIFT_MASK)) == 0)
    {
        nautilus_list_base_activate_selection (self->list_base, FALSE);
        return GDK_EVENT_STOP;
    }

    return GDK_EVENT_PROPAGATE;
}

static void
snapshot (GtkWidget   *widget,
          GtkSnapshot *snapshot)
{
    NautilusCanvasView *self = NAUTILUS_CANVAS_VIEW (widget);

    if (self->beam_active)
    {
        beam_snapshot (self, snapshot);
    }
    else
    {
        GTK_WIDGET_CLASS (nautilus_canvas_view_parent_class)->snapshot (widget, snapshot);
    }

    if (self->drag_mode == DRAG_RUBBERBAND && self->drag_started)
    {
        GdkRGBA *accent = adw_style_manager_get_accent_color_rgba (adw_style_manager_get_default ());
        GdkRGBA fill, border;
        graphene_rect_t rect;
        GskRoundedRect rounded;

        fill = *accent;
        fill.alpha = 0.2;
        border = *accent;
        border.alpha = 0.8;
        gdk_rgba_free (accent);

        graphene_rect_init (&rect,
                            MIN (self->start_x, self->cur_x), MIN (self->start_y, self->cur_y),
                            fabs (self->cur_x - self->start_x), fabs (self->cur_y - self->start_y));
        gsk_rounded_rect_init_from_rect (&rounded, &rect, 6);
        gtk_snapshot_push_rounded_clip (snapshot, &rounded);
        gtk_snapshot_append_color (snapshot, &fill, &rect);
        gtk_snapshot_pop (snapshot);
        gtk_snapshot_append_border (snapshot, &rounded,
                                    (float[4]) { 1, 1, 1, 1 },
                                    (GdkRGBA[4]) { border, border, border, border });
    }
}

static void
dispose (GObject *object)
{
    NautilusCanvasView *self = NAUTILUS_CANVAS_VIEW (object);

    g_clear_handle_id (&self->reconcile_idle_id, g_source_remove);
    beam_stop (self);
    if (self->model != NULL)
    {
        g_signal_handlers_disconnect_by_data (self->model, self);
        g_clear_object (&self->model);
    }
    reset_pointer_state (self);
    if (self->ordered != NULL)
    {
        g_ptr_array_set_size (self->ordered, 0);
    }
    if (self->children != NULL)
    {
        GHashTableIter iter;
        gpointer value;

        g_hash_table_iter_init (&iter, self->children);
        while (g_hash_table_iter_next (&iter, NULL, &value))
        {
            remove_child (self, value);
        }
        g_clear_pointer (&self->children, g_hash_table_unref);
    }

    G_OBJECT_CLASS (nautilus_canvas_view_parent_class)->dispose (object);
}

static void
finalize (GObject *object)
{
    NautilusCanvasView *self = NAUTILUS_CANVAS_VIEW (object);

    g_clear_pointer (&self->ordered, g_ptr_array_unref);
    beam_canvases = g_list_remove (beam_canvases, self);

    G_OBJECT_CLASS (nautilus_canvas_view_parent_class)->finalize (object);
}

static void
map (GtkWidget *widget)
{
    GTK_WIDGET_CLASS (nautilus_canvas_view_parent_class)->map (widget);
    beam_maybe_start (NAUTILUS_CANVAS_VIEW (widget));
}

static void
nautilus_canvas_view_class_init (NautilusCanvasViewClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

    object_class->dispose = dispose;
    object_class->finalize = finalize;
    widget_class->snapshot = snapshot;
    widget_class->map = map;
}

static void
nautilus_canvas_view_init (NautilusCanvasView *self)
{
    GtkEventController *controller;
    GtkGesture *click;
    GtkGesture *drag;

    self->children = g_hash_table_new_full (g_direct_hash, g_direct_equal, NULL, canvas_child_free);
    self->ordered = g_ptr_array_new ();
    self->anchor_position = G_MAXUINT;
    beam_canvases = g_list_prepend (beam_canvases, self);

    gtk_widget_add_css_class (GTK_WIDGET (self), "ammonite-canvas");
    gtk_widget_set_focusable (GTK_WIDGET (self), TRUE);
    gtk_widget_set_hexpand (GTK_WIDGET (self), TRUE);
    gtk_widget_set_vexpand (GTK_WIDGET (self), TRUE);
    gtk_widget_set_overflow (GTK_WIDGET (self), GTK_OVERFLOW_HIDDEN);

    click = gtk_gesture_click_new ();
    gtk_gesture_single_set_button (GTK_GESTURE_SINGLE (click), 0);
    gtk_event_controller_set_propagation_phase (GTK_EVENT_CONTROLLER (click), GTK_PHASE_CAPTURE);
    g_signal_connect (click, "pressed", G_CALLBACK (on_click_pressed), self);
    g_signal_connect (click, "released", G_CALLBACK (on_click_released), self);
    gtk_widget_add_controller (GTK_WIDGET (self), GTK_EVENT_CONTROLLER (click));

    drag = gtk_gesture_drag_new ();
    gtk_gesture_single_set_button (GTK_GESTURE_SINGLE (drag), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase (GTK_EVENT_CONTROLLER (drag), GTK_PHASE_CAPTURE);
    g_signal_connect (drag, "drag-begin", G_CALLBACK (on_drag_begin), self);
    g_signal_connect (drag, "drag-update", G_CALLBACK (on_drag_update), self);
    g_signal_connect (drag, "drag-end", G_CALLBACK (on_drag_end), self);
    gtk_widget_add_controller (GTK_WIDGET (self), GTK_EVENT_CONTROLLER (drag));
    gtk_gesture_group (click, drag);

    controller = gtk_event_controller_key_new ();
    g_signal_connect (controller, "key-pressed", G_CALLBACK (on_key_pressed), self);
    gtk_widget_add_controller (GTK_WIDGET (self), controller);

    gtk_accessible_update_property (GTK_ACCESSIBLE (self),
                                    GTK_ACCESSIBLE_PROPERTY_LABEL, "Content View",
                                    -1);
}

NautilusCanvasView *
nautilus_canvas_view_new (NautilusListBase *list_base,
                          GQuark           *caption_attributes)
{
    NautilusCanvasView *self = g_object_new (NAUTILUS_TYPE_CANVAS_VIEW, NULL);

    self->list_base = list_base;
    self->caption_attributes = caption_attributes;

    return self;
}
