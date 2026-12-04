#include "../../kernel/include/api.h"

static volatile uint32_t paints;
static volatile bool paint_failed;

static void paint(gui_window_t *window, gui_surface_t *surface, void *context) {
    (void)context;
    gui_rect_t area;
    if (!surface || !surface->pixels ||
        !bk_gui_window_content_rect(window, &area) ||
        area.w < 8 || area.h < 8) {
        paint_failed = true;
        return;
    }
    bk_gui_surface_fill_rect(surface, area, paints & 1U ? 0x203040 : 0x305020);
    bk_gui_surface_draw_rect(surface, area, 0xffffff);
    bk_gui_surface_draw_line(surface, area.x + 2, area.y + 2,
                            area.x + area.w - 3, area.y + area.h - 3,
                            0xff3020);
    bk_gui_surface_draw_text(surface, area.x + 3, area.y + 3,
                             "RAM", 0xffffff, 0, false);
    ++paints;
}

void bleskernos_program_main(gui_desktop_t *desktop) {
    bk_sys_sleep_ms(3000U);
    gui_window_t *window = bk_gui_create_window(desktop, 20, 20, 90, 80, "Raster");
    if (!window) {
        kprintf("[RASTERTEST] DONE result=FAIL create\n");
        return;
    }
    bk_gui_set_window_content(window, paint, NULL);
    for (uint32_t i = 0U; i < 10U; ++i) {
        bk_gui_window_invalidate(window);
        bk_sys_sleep_ms(100U);
    }
    /* Slow fallback displays can coalesce invalidations while painting. */
    for (uint32_t i = 0U; i < 20U && paints < 3U && !paint_failed; ++i) {
        bk_gui_window_invalidate(window);
        bk_sys_sleep_ms(100U);
    }
    bk_gui_close_window(window);
    bk_sys_sleep_ms(200U);
    kprintf("[RASTERTEST] DONE result=%s paints=%u callback_error=%u\n",
            paints >= 3U && !paint_failed ? "PASS" : "FAIL", paints,
            (uint32_t)paint_failed);
}
