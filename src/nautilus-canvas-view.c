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

#include "nautilus-dnd.h"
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

    /* GTK4 drag-and-drop (allows both freeform icon arrangement and D&D out of window) */
    GdkDrag *active_drag;
    double drag_start_x;
    double drag_start_y;
    CanvasChild *drop_highlight_child;

    /* TNG transporter beam-in (desktop) */
    guint beam_tick_id;
    gint64 beam_start_time;      /* frame clock time; 0 until the first frame */
    gboolean beam_active;
    gboolean beam_played;        /* the automatic beam ran (once per canvas) */
    gboolean beam_sound_pending;
    double beam_gap;             /* seconds between icons in this beam */
    double beam_total;           /* seconds until the last icon has landed */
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

/* ---- Ammonite: transporter beam-in for the desktop icons ----
 *
 * A port of the beam-in in the ammonite-wizard-dystopian-wait-v2.mp4 boot
 * preview (ammonite-splash scripts/render-boot-preview.py, teleport()).
 * When the desktop (ammonite-shell --desktop) first shows its icons they beam
 * in one after another, left column first, top to bottom, every 0.18 s
 * (the whole stagger is capped at 2.4 s for crowded desktops). Per icon, over
 * 1.10 s with p = t / 1.10 and e = smoothstep (p):
 *   - a scan band sweeps from the top of the icon to the bottom (e); the icon
 *     is revealed from the top down behind it with a 7 px soft edge;
 *   - rows within 14 px of the band are jittered sideways by
 *     3.5 * sin (0.55 y + 40 p) * (1 - p) px (the transporter shimmer);
 *   - the band glows (gaussian, 4 px thick, cyan turning gold, fading as it
 *     goes) and a translucent cyan column (gaussian, sigma 26 px, 16 % fading
 *     out) lies over everything the band has passed;
 *   - 40 deterministic cyan/gold sparkles per icon rise and twinkle;
 *   - a short white flash (18 %) peaks at p = 0.9;
 *   - the caption fades in over p = 0.72 .. 1.
 * Pixel sizes in the preview are for a 64 px icon and scale with the icon size.
 *
 * Everything is drawn in snapshot () from the frame clock: icons are recorded
 * once per frame into a render node and replayed through clips, masks and
 * opacity (their own widget opacity is never touched), and the tick callback
 * removes itself when the effect ends, so there is no cost afterwards. The
 * sound (the same shimmer as the preview, see data/sounds) is played once with
 * the first frame.
 *
 * Settings: com.webaugur.ammonite.preferences desktop-beam-in and
 * desktop-beam-in-sound; the automatic beam is also skipped when animations
 * are off (GNOME "enable-animations", i.e. reduced motion). Replay:
 * ammonite-shell --replay-beam, or SIGUSR1 to the desktop process.
 * AMMONITE_BEAM_PREVIEW=1 enables the beam in normal windows (for previews);
 * AMMONITE_BEAM_SOUND overrides the sound file.
 */

#define BEAM_GAP 0.18         /* seconds between icons */
#define BEAM_MAX_STAGGER 2.4  /* the stagger of the last icon never exceeds this */
#define BEAM_ICON_TIME 1.10
#define BEAM_SPARKLES 40
#define BEAM_SOUND_NAME "ammonite-transporter-beam.oga"

static GList *beam_canvases = NULL; /* every live canvas, not owned */

static GQuark
beam_seed_quark (void)
{
    return g_quark_from_static_string ("ammonite-beam-seed");
}

/* rank + 1 of the icon in this beam, absent (0) for icons added mid-beam */
static GQuark
beam_rank_quark (void)
{
    return g_quark_from_static_string ("ammonite-beam-rank");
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
    if ((now - self->beam_start_time) / (double) G_USEC_PER_SEC >= self->beam_total)
    {
        self->beam_tick_id = 0;
        self->beam_active = FALSE;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

/* Left column first, top to bottom, then the next column: the order the
 * preview beams the icons in. */
static int
beam_compare_children (gconstpointer a,
                       gconstpointer b,
                       gpointer      user_data)
{
    const CanvasChild *ca = *(CanvasChild * const *) a;
    const CanvasChild *cb = *(CanvasChild * const *) b;
    int slot_w = GPOINTER_TO_INT (user_data);
    int col_a = ca->x / slot_w, col_b = cb->x / slot_w;

    if (col_a != col_b)
    {
        return col_a < col_b ? -1 : 1;
    }
    if (ca->y != cb->y)
    {
        return ca->y < cb->y ? -1 : 1;
    }
    return ca->x < cb->x ? -1 : (ca->x > cb->x ? 1 : 0);
}

static void
beam_assign_ranks (NautilusCanvasView *self)
{
    g_autoptr (GPtrArray) sorted = NULL;
    int cell_w = 0, slot_w = 0, slot_h = 0;
    guint n;

    for (guint i = 0; i < self->ordered->len; i++)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, i);

        g_object_set_qdata (G_OBJECT (child->cell), beam_rank_quark (), NULL);
    }
    get_cell_size (self, &cell_w, &slot_w, &slot_h);
    sorted = g_ptr_array_copy (self->ordered, NULL, NULL);
    g_ptr_array_sort_with_data (sorted, beam_compare_children, GINT_TO_POINTER (MAX (slot_w, 1)));
    n = sorted->len;
    for (guint i = 0; i < n; i++)
    {
        CanvasChild *child = g_ptr_array_index (sorted, i);

        g_object_set_qdata (G_OBJECT (child->cell), beam_rank_quark (), GUINT_TO_POINTER (i + 1));
    }
    self->beam_gap = MIN (BEAM_GAP, BEAM_MAX_STAGGER / MAX (n > 0 ? n - 1 : 1, 1));
    self->beam_total = (n > 0 ? n - 1 : 0) * self->beam_gap + BEAM_ICON_TIME + 0.05;
}

void
nautilus_canvas_view_beam_in (NautilusCanvasView *self)
{
    g_return_if_fail (NAUTILUS_IS_CANVAS_VIEW (self));

    beam_stop (self);
    beam_assign_ranks (self);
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

/* GNOME "enable-animations" (reduced motion) reaches GTK as this property. */
static gboolean
beam_animations_enabled (void)
{
    GtkSettings *settings = gtk_settings_get_default ();
    gboolean enabled = TRUE;

    if (settings != NULL)
    {
        g_object_get (settings, "gtk-enable-animations", &enabled, NULL);
    }
    return enabled;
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
    if (beam_setting ("desktop-beam-in") && beam_animations_enabled ())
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

static double
beam_gauss (double x,
            double sigma)
{
    return exp (-(x * x) / (2.0 * sigma * sigma));
}

static void
beam_append_sparkle (GtkSnapshot *snapshot,
                     double       x,
                     double       y,
                     double       k,
                     GdkRGBA      color,
                     double       a)
{
    /* The preview's 9-pixel plus: centre 1.0, arms 0.45, outer arms 0.2. */
    static const struct { double reach, weight; } arms[] = { { 0.5, 1.0 }, { 1.5, 0.45 }, { 2.5, 0.2 } };

    for (guint i = 0; i < G_N_ELEMENTS (arms); i++)
    {
        double r = arms[i].reach * k;
        GdkRGBA c = color;

        c.alpha = MIN (1.0, a * arms[i].weight);
        if (i == 0)
        {
            gtk_snapshot_append_color (snapshot, &c, &GRAPHENE_RECT_INIT (x - r, y - r, 2 * r, 2 * r));
            continue;
        }
        gtk_snapshot_append_color (snapshot, &c, &GRAPHENE_RECT_INIT (x - r, y - 0.5 * k, 2 * r, k));
        gtk_snapshot_append_color (snapshot, &c, &GRAPHENE_RECT_INIT (x - 0.5 * k, y - r, k, 2 * r));
    }
}

/* One icon at progress 0 < p < 1; node is the icon cell recorded in canvas
 * coordinates, b its bounds there. */
static void
beam_snapshot_icon (NautilusCanvasView    *self,
                    GtkSnapshot           *snapshot,
                    GskRenderNode         *node,
                    const graphene_rect_t *b,
                    guint                  rank,
                    double                 p)
{
    double size = MAX (24.0, get_icon_size (self));
    double k = size / 64.0;
    double bx = b->origin.x, by = b->origin.y, bw = b->size.width, bh = b->size.height;
    double cx = bx + bw / 2.0;
    double e = beam_smooth (p);
    double sy = by + e * (bh + 24.0 * k) - 12.0 * k;      /* the scan band */
    double icon_bottom = MIN (by + bh, by + 6.0 + size + 4.0);
    double lab_vis = CLAMP ((p - 0.72) / 0.28, 0.0, 1.0);
    double inten = 0.95 * (1.0 - 0.5 * p);
    double flash = MAX (0.0, 1.0 - fabs (p - 0.9) / 0.1) * 0.18;
    GdkRGBA col_t = { 0.45 * (1.0 - p) + 1.0 * p, 1.0 * (1.0 - p) + 0.85 * p, 0.95 * (1.0 - p) + 0.4 * p, 1.0 };
    graphene_rect_t cell = GRAPHENE_RECT_INIT (bx, by, bw, bh);
    graphene_rect_t icon_area = GRAPHENE_RECT_INIT (bx - 4.0 * k, by, bw + 8.0 * k, icon_bottom - by);

    /* 1. The icon, revealed from the top down: rows above the band are drawn
     * as they are, rows within 14 px of it with the sideways jitter, all
     * through a vertical soft edge (7 px) ending at the band. */
    gtk_snapshot_push_mask (snapshot, GSK_MASK_MODE_ALPHA);
    {
        GskColorStop edge[] = {
            { 0.0, { 0, 0, 0, 1 } },
            { 1.0, { 0, 0, 0, 0 } },
        };

        gtk_snapshot_append_linear_gradient (snapshot, &icon_area,
                                             &GRAPHENE_POINT_INIT (bx, sy - 7.0 * k),
                                             &GRAPHENE_POINT_INIT (bx, sy),
                                             edge, G_N_ELEMENTS (edge));
    }
    gtk_snapshot_pop (snapshot);
    {
        double band_top = sy - 14.0 * k;

        if (band_top > by)
        {
            gtk_snapshot_push_clip (snapshot, &GRAPHENE_RECT_INIT (bx - 4.0 * k, by, bw + 8.0 * k, MIN (band_top, icon_bottom) - by));
            gtk_snapshot_append_node (snapshot, node);
            gtk_snapshot_pop (snapshot);
        }
        for (double y = MAX (by, band_top); y < MIN (sy, icon_bottom); y += 2.0 * k)
        {
            double h = MIN (2.0 * k, MIN (sy, icon_bottom) - y);
            double shift = round (3.5 * k * sin ((y + h / 2.0 - by) / k * 0.55 + p * 40.0) * (1.0 - p));

            gtk_snapshot_push_clip (snapshot, &GRAPHENE_RECT_INIT (bx - 4.0 * k, y, bw + 8.0 * k, h));
            gtk_snapshot_save (snapshot);
            gtk_snapshot_translate (snapshot, &GRAPHENE_POINT_INIT (shift, 0));
            gtk_snapshot_append_node (snapshot, node);
            gtk_snapshot_restore (snapshot);
            gtk_snapshot_pop (snapshot);
        }
    }
    gtk_snapshot_pop (snapshot); /* mask */

    /* 2. The caption fades in late. */
    if (lab_vis > 0.001 && icon_bottom < by + bh)
    {
        gtk_snapshot_push_clip (snapshot, &GRAPHENE_RECT_INIT (bx - 2.0, icon_bottom, bw + 4.0, by + bh - icon_bottom));
        gtk_snapshot_push_opacity (snapshot, lab_vis);
        gtk_snapshot_append_node (snapshot, node);
        gtk_snapshot_pop (snapshot);
        gtk_snapshot_pop (snapshot);
    }

    gtk_snapshot_push_clip (snapshot, &cell);

    /* 3. The translucent column over everything the band has passed. */
    if (sy > by)
    {
        GskColorStop column[11];

        for (guint i = 0; i < G_N_ELEMENTS (column); i++)
        {
            double o = i / (double) (G_N_ELEMENTS (column) - 1);

            column[i] = (GskColorStop) { o, { 0.45, 1.0, 0.95, 0.16 * (1.0 - e) * beam_gauss ((o - 0.5) * bw, 26.0 * k) } };
        }
        gtk_snapshot_append_linear_gradient (snapshot,
                                             &GRAPHENE_RECT_INIT (bx, by, bw, MIN (sy, by + bh) - by),
                                             &GRAPHENE_POINT_INIT (bx, 0), &GRAPHENE_POINT_INIT (bx + bw, 0),
                                             column, G_N_ELEMENTS (column));
    }

    /* 4. The glowing band: a full-width gaussian line (35 %) under a
     * gaussian spot at the middle (65 %), cyan turning gold. */
    {
        GskColorStop line[13], spot[9];
        double half = 12.0 * k;

        for (guint i = 0; i < G_N_ELEMENTS (line); i++)
        {
            double d = -half + i * 2.0 * half / (G_N_ELEMENTS (line) - 1);

            line[i] = (GskColorStop) { i / (double) (G_N_ELEMENTS (line) - 1),
                                       { col_t.red, col_t.green, col_t.blue, MIN (1.0, 0.35 * inten * beam_gauss (d, 4.0 * k)) } };
        }
        gtk_snapshot_append_linear_gradient (snapshot, &GRAPHENE_RECT_INIT (bx, sy - half, bw, 2.0 * half),
                                             &GRAPHENE_POINT_INIT (bx, sy - half), &GRAPHENE_POINT_INIT (bx, sy + half),
                                             line, G_N_ELEMENTS (line));
        /* Elliptical radius r = 1 is 3 sigma (108 x 12 px): exactly the
         * product of the horizontal and vertical gaussians. */
        for (guint i = 0; i < G_N_ELEMENTS (spot); i++)
        {
            double r = i / (double) (G_N_ELEMENTS (spot) - 1);

            spot[i] = (GskColorStop) { r, { col_t.red, col_t.green, col_t.blue, MIN (1.0, 0.65 * inten * beam_gauss (3.0 * r, 1.0)) } };
        }
        gtk_snapshot_append_radial_gradient (snapshot,
                                             &GRAPHENE_RECT_INIT (cx - 108.0 * k, sy - 12.0 * k, 216.0 * k, 24.0 * k),
                                             &GRAPHENE_POINT_INIT (cx, sy), 108.0 * k, 12.0 * k, 0.0, 1.0,
                                             spot, G_N_ELEMENTS (spot));
    }

    /* 5. Rising sparkles, deterministic per icon. */
    for (guint j = 0; j < BEAM_SPARKLES; j++)
    {
        double px = bx + (8.0 + beam_rand (rank + 1, j, 1) * MAX (0.0, bw / k - 16.0)) * k;
        double py0 = by + (10.0 + beam_rand (rank + 1, j, 2) * MAX (0.0, bh / k - 20.0)) * k;
        double ph = beam_rand (rank + 1, j, 3) * 0.6;
        double vy = (10.0 + 24.0 * beam_rand (rank + 1, j, 4)) * k;
        double life = CLAMP ((p - ph) / 0.5, 0.0, 1.0);
        GdkRGBA color;

        if (life <= 0.0 || life >= 1.0)
        {
            continue;
        }
        color = (j % 3) ? (GdkRGBA) { 0.45, 1.0, 0.95, 1.0 } : (GdkRGBA) { 1.0, 0.85, 0.4, 1.0 };
        beam_append_sparkle (snapshot, round (px), round (py0 - vy * life), k, color, pow (sin (G_PI * life), 1.5));
    }

    /* 6. A brief white flash on the icon itself. */
    if (flash > 0.001)
    {
        gtk_snapshot_push_mask (snapshot, GSK_MASK_MODE_ALPHA);
        gtk_snapshot_append_node (snapshot, node);
        gtk_snapshot_pop (snapshot);
        gtk_snapshot_append_color (snapshot, &(GdkRGBA) { 1, 1, 1, flash }, &cell);
        gtk_snapshot_pop (snapshot);
    }

    gtk_snapshot_pop (snapshot); /* cell clip */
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
        guint rank_plus_one = GPOINTER_TO_UINT (g_object_get_qdata (G_OBJECT (child), beam_rank_quark ()));
        graphene_rect_t bounds;
        GskRenderNode *node;
        GtkSnapshot *record;
        double p;

        if (seed == 0 || rank_plus_one == 0)
        {
            gtk_widget_snapshot_child (widget, child, snapshot);
            continue;
        }

        p = (elapsed - self->beam_gap * (rank_plus_one - 1)) / BEAM_ICON_TIME;
        if (p >= 1.0)
        {
            gtk_widget_snapshot_child (widget, child, snapshot);
        }
        else if (p > 0.0 && gtk_widget_compute_bounds (child, widget, &bounds))
        {
            record = gtk_snapshot_new ();
            gtk_widget_snapshot_child (widget, child, record);
            node = gtk_snapshot_free_to_node (record);
            if (node != NULL)
            {
                beam_snapshot_icon (self, snapshot, node, &bounds, rank_plus_one - 1, p);
                gsk_render_node_unref (node);
            }
        }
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
    if (self->drop_highlight_child == child)
    {
        self->drop_highlight_child = NULL;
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
        g_clear_object (&self->active_drag);
    self->drop_highlight_child = NULL;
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

    /* Icon drags (DRAG_MOVE) are handled by GtkDragSource so files can be
     * arranged freely inside this canvas AND dragged out to subfolders, the
     * sidebar, other Files windows, or external applications. */
    if (self->drag_mode != DRAG_RUBBERBAND || self->model == NULL)
    {
        return;
    }

    self->cur_x = self->start_x + offset_x;
    self->cur_y = self->start_y + offset_y;

    if (!self->drag_started)
    {
        double sx, sy;

        /* Only a real pointer movement may start a rubberband. A wheel tick
         * while the button is held scrolls the canvas under a motionless
         * pointer, which shifts widget-relative offsets by the scroll delta. */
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
    }

    update_rubberband_selection (self);
    gtk_widget_queue_draw (GTK_WIDGET (self));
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

    if (self->drag_mode == DRAG_RUBBERBAND)
    {
        gtk_widget_queue_draw (GTK_WIDGET (self));
        self->drag_mode = DRAG_NONE;
        self->drag_started = FALSE;
        g_clear_pointer (&self->rubber_initial, gtk_bitset_unref);
    }
}

static GdkContentProvider *
on_drag_source_prepare (GtkDragSource *source,
                        double         x,
                        double         y,
                        gpointer       user_data)
{
    NautilusCanvasView *self = user_data;
    g_autolist (NautilusFile) selected_files = NULL;
    g_autoslist (GFile) file_list = NULL;
    g_autoptr (GdkPaintable) paintable = NULL;
    GdkDragAction actions;
    int scale_factor;
    double sx, sy;

    if (self->drag_mode != DRAG_MOVE || self->model == NULL)
    {
        return NULL;
    }

    /* Wheel-scroll protection: require real pointer movement in surface
     * coordinates before starting a drag so scrolling while holding the
     * primary button never drags or moves icons. */
    if (self->have_press_surface &&
        get_event_surface_position (GTK_EVENT_CONTROLLER (source), &sx, &sy) &&
        !gtk_drag_check_threshold (GTK_WIDGET (self), 0, 0,
                                   (int) (sx - self->press_surface_x),
                                   (int) (sy - self->press_surface_y)))
    {
        return NULL;
    }

    actions = GDK_ACTION_ALL | GDK_ACTION_ASK;

    for (int i = (int) self->ordered->len - 1; i >= 0; i--)
    {
        CanvasChild *child = g_ptr_array_index (self->ordered, (guint) i);
        NautilusFile *file;

        child->drag_origin_x = child->x;
        child->drag_origin_y = child->y;

        if (!is_selected (self, child))
        {
            continue;
        }
        file = nautilus_view_item_get_file (child->item);
        if (file == NULL)
        {
            continue;
        }
        selected_files = g_list_prepend (selected_files, g_object_ref (file));
        file_list = g_slist_prepend (file_list, nautilus_file_get_activation_location (file));
        if (!nautilus_file_can_delete (file))
        {
            actions &= ~GDK_ACTION_MOVE;
        }
    }

    if (file_list == NULL)
    {
        return NULL;
    }

    self->drag_start_x = x;
    self->drag_start_y = y;
    self->drag_started = TRUE;
    self->moved = TRUE;

    gtk_gesture_set_state (GTK_GESTURE (source), GTK_EVENT_SEQUENCE_CLAIMED);
    gtk_drag_source_set_actions (source, actions);

    scale_factor = gtk_widget_get_scale_factor (GTK_WIDGET (self));
    paintable = get_paintable_for_drag_selection (selected_files, scale_factor);
    gtk_drag_source_set_icon (source, paintable, 0, 0);

    return gdk_content_provider_new_typed (GDK_TYPE_FILE_LIST, file_list);
}

static void
on_drag_source_begin (GtkDragSource *source,
                      GdkDrag       *drag,
                      gpointer       user_data)
{
    NautilusCanvasView *self = user_data;

    g_set_object (&self->active_drag, drag);
}

static void
on_drag_source_end (GtkDragSource *source,
                    GdkDrag       *drag,
                    gboolean       delete_data,
                    gpointer       user_data)
{
    NautilusCanvasView *self = user_data;

    if (self->active_drag == drag)
    {
        g_clear_object (&self->active_drag);
    }
    self->drag_mode = DRAG_NONE;
    self->drag_started = FALSE;
}

static gboolean
on_drag_source_cancel (GtkDragSource       *source,
                       GdkDrag             *drag,
                       GdkDragCancelReason  reason,
                       gpointer             user_data)
{
    NautilusCanvasView *self = user_data;

    if (self->active_drag == drag)
    {
        g_clear_object (&self->active_drag);
    }
    self->drag_mode = DRAG_NONE;
    self->drag_started = FALSE;
    return FALSE;
}

static void
set_drop_highlight (NautilusCanvasView *self,
                    CanvasChild        *child)
{
    if (self->drop_highlight_child == child)
    {
        return;
    }
    if (self->drop_highlight_child != NULL)
    {
        gtk_widget_unset_state_flags (self->drop_highlight_child->cell, GTK_STATE_FLAG_DROP_ACTIVE);
    }
    self->drop_highlight_child = child;
    if (self->drop_highlight_child != NULL)
    {
        gtk_widget_set_state_flags (self->drop_highlight_child->cell, GTK_STATE_FLAG_DROP_ACTIVE, FALSE);
    }
}

static gboolean
is_same_canvas_drag (NautilusCanvasView *self,
                     GtkDropTarget      *target)
{
    GdkDrop *drop = gtk_drop_target_get_current_drop (target);
    GdkDrag *drag = drop != NULL ? gdk_drop_get_drag (drop) : NULL;

    return self->active_drag != NULL && drag == self->active_drag;
}

static void
resolve_drop_target (NautilusCanvasView  *self,
                     GtkDropTarget       *target,
                     double               x,
                     double               y,
                     CanvasChild        **out_folder_child,
                     gboolean            *out_is_rearrange)
{
    gboolean same_canvas = is_same_canvas_drag (self, target);
    CanvasChild *child = child_at (self, x, y);

    if (child != NULL && !(same_canvas && is_selected (self, child)))
    {
        NautilusFile *dest_file = nautilus_view_item_get_file (child->item);

        if (dest_file != NULL &&
            (nautilus_file_is_directory (dest_file) || nautilus_file_is_archive (dest_file)))
        {
            *out_folder_child = child;
            *out_is_rearrange = FALSE;
            return;
        }
    }

    *out_folder_child = NULL;
    *out_is_rearrange = same_canvas;
}

static GdkDragAction
get_canvas_preferred_action (NautilusFile *target_file,
                             const GValue *value)
{
    if (target_file == NULL)
    {
        return 0;
    }
    if (value == NULL)
    {
        return nautilus_dnd_get_preferred_action (target_file, NULL);
    }
    if (G_VALUE_HOLDS (value, GDK_TYPE_FILE_LIST))
    {
        GSList *source_file_list = g_value_get_boxed (value);

        return nautilus_dnd_get_preferred_action (target_file,
                                                  source_file_list != NULL ? source_file_list->data : NULL);
    }
    if (G_VALUE_HOLDS (value, G_TYPE_STRING) || G_VALUE_HOLDS (value, GDK_TYPE_TEXTURE))
    {
        return GDK_ACTION_COPY;
    }
    return 0;
}

static GdkDragAction
on_canvas_drop_motion (GtkDropTarget *target,
                       double         x,
                       double         y,
                       gpointer       user_data)
{
    NautilusCanvasView *self = user_data;
    CanvasChild *folder_child = NULL;
    gboolean is_rearrange = FALSE;
    NautilusFile *target_file;
    const GValue *value;

    resolve_drop_target (self, target, x, y, &folder_child, &is_rearrange);
    set_drop_highlight (self, folder_child);

    if (is_rearrange)
    {
        return GDK_ACTION_MOVE;
    }

    target_file = folder_child != NULL
                  ? nautilus_view_item_get_file (folder_child->item)
                  : nautilus_list_base_get_directory_as_file (self->list_base);
    value = gtk_drop_target_get_value (target);

    return get_canvas_preferred_action (target_file, value);
}

static void
on_canvas_drop_leave (GtkDropTarget *target,
                      gpointer       user_data)
{
    NautilusCanvasView *self = user_data;

    set_drop_highlight (self, NULL);
}

static gboolean
on_canvas_drop (GtkDropTarget *target,
                const GValue  *value,
                double         x,
                double         y,
                gpointer       user_data)
{
    NautilusCanvasView *self = user_data;
    CanvasChild *folder_child = NULL;
    gboolean is_rearrange = FALSE;
    NautilusFile *target_file;
    g_autoptr (GFile) target_location = NULL;
    GdkDrop *drop;
    GdkDragAction actions;
    gboolean accepted = FALSE;

    resolve_drop_target (self, target, x, y, &folder_child, &is_rearrange);
    set_drop_highlight (self, NULL);

    if (is_rearrange)
    {
        if (self->model != NULL)
        {
            double dx = x - self->drag_start_x;
            double dy = y - self->drag_start_y;
            int cell_w, slot_w, slot_h;

            get_cell_size (self, &cell_w, &slot_w, &slot_h);
            for (guint i = 0; i < self->ordered->len; i++)
            {
                CanvasChild *child = g_ptr_array_index (self->ordered, i);

                if (!is_selected (self, child))
                {
                    continue;
                }
                child->x = MAX (0, child->drag_origin_x + (int) dx);
                child->y = MAX (0, child->drag_origin_y + (int) dy);
                if (self->keep_aligned)
                {
                    child->x = snap (child->x, slot_w);
                    child->y = snap (child->y, slot_h);
                }
                gtk_fixed_move (GTK_FIXED (self), child->cell, child->x, child->y);
                child->has_position = TRUE;
                save_position (child);
            }
        }
        return TRUE;
    }

    target_file = folder_child != NULL
                  ? nautilus_view_item_get_file (folder_child->item)
                  : nautilus_list_base_get_directory_as_file (self->list_base);
    if (target_file == NULL)
    {
        return FALSE;
    }

    drop = gtk_drop_target_get_current_drop (target);
    actions = drop != NULL ? gdk_drop_get_actions (drop) : GDK_ACTION_COPY;
    target_location = nautilus_file_get_location (target_file);

    g_signal_emit_by_name (self->list_base, "perform-drop",
                           value, actions, target_location,
                           &accepted);
    return accepted;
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
    GtkDragSource *drag_source;
    GtkDropTarget *drop_target;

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

    drag_source = gtk_drag_source_new ();
    gtk_event_controller_set_propagation_phase (GTK_EVENT_CONTROLLER (drag_source), GTK_PHASE_CAPTURE);
    g_signal_connect (drag_source, "prepare", G_CALLBACK (on_drag_source_prepare), self);
    g_signal_connect (drag_source, "drag-begin", G_CALLBACK (on_drag_source_begin), self);
    g_signal_connect (drag_source, "drag-end", G_CALLBACK (on_drag_source_end), self);
    g_signal_connect (drag_source, "drag-cancel", G_CALLBACK (on_drag_source_cancel), self);
    gtk_widget_add_controller (GTK_WIDGET (self), GTK_EVENT_CONTROLLER (drag_source));
    gtk_gesture_group (click, GTK_GESTURE (drag_source));

    drop_target = gtk_drop_target_new (G_TYPE_INVALID, GDK_ACTION_ALL);
    gtk_drop_target_set_preload (drop_target, TRUE);
    gtk_drop_target_set_gtypes (drop_target,
                                (GType[3]) { GDK_TYPE_TEXTURE, GDK_TYPE_FILE_LIST, G_TYPE_STRING },
                                3);
    g_signal_connect (drop_target, "enter", G_CALLBACK (on_canvas_drop_motion), self);
    g_signal_connect (drop_target, "motion", G_CALLBACK (on_canvas_drop_motion), self);
    g_signal_connect (drop_target, "leave", G_CALLBACK (on_canvas_drop_leave), self);
    g_signal_connect (drop_target, "drop", G_CALLBACK (on_canvas_drop), self);
    gtk_widget_add_controller (GTK_WIDGET (self), GTK_EVENT_CONTROLLER (drop_target));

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
