# 0.4.1 menu + click-drag verification (2026-12-11)

- menu.c -> sliding.png (old default GtkPopoverMenu sliding mode: hovering 'Clean Up By' replaces the parent page and re-anchors the popover, as in the 19:27 desktop screencast) vs nested.png (GTK_POPOVER_MENU_NESTED, now used for files-view, pathbar and sidebar menus: the submenu cascades beside the parent). Run under Xvfb with GDK_BACKEND=x11.
- drag.c: XTest press button 1, 3 wheel-down ticks with no motion, 1 px jiggle, release, on a GtkGestureDrag inside a GtkScrolledWindow. Widget-relative offset reaches (1,162), so the old threshold starts a drag; the physical (surface) offset stays (1,0), so the new threshold does not.
- focus.c: rules out GtkViewport scroll-to-focus as a cause (grab_focus on the canvas does not move the vadjustment).
