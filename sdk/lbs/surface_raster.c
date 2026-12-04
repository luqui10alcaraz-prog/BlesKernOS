/* Software drawing into a borrowed private window buffer needs no syscall.
 * Keep the kernel's exact surface layout and rasterizer: this is an internal
 * native LBS implementation, not a new public surface ABI. A zero storage
 * extent denotes the old desktop/direct view and keeps the serialized host
 * path (notably the <=16-MiB fallback).
 */
#ifndef GUI_RASTER_DRAW_ONLY
#define GUI_RASTER_DRAW_ONLY
#endif
#define gui_gfx_draw_xrgb lbs_raster_draw_xrgb
#define gui_gfx_clear lbs_raster_clear
#define gui_gfx_set_clip lbs_raster_set_clip
#define gui_gfx_reset_clip lbs_raster_reset_clip
#define gui_gfx_get_clip lbs_raster_get_clip
#define gui_gfx_point_visible lbs_raster_point_visible
#define gui_gfx_fill_rect lbs_raster_fill_rect
#define gui_gfx_putpixel lbs_raster_putpixel
#define gui_gfx_draw_rect lbs_raster_draw_rect
#define gui_gfx_draw_line lbs_raster_draw_line
#define gui_gfx_draw_polyline lbs_raster_draw_polyline
#define gui_gfx_fill_gradient lbs_raster_fill_gradient
#define gui_gfx_fill_rounded_rect lbs_raster_fill_rounded_rect
#define gui_color_blend lbs_raster_color_blend
#define gui_color_lerp lbs_raster_color_lerp
#define gui_rect_intersect lbs_raster_rect_intersect
#define gui_rect_union lbs_raster_rect_union
#define gui_rect_contains lbs_raster_rect_contains
#include "../../gui/gui.h"
/* XRGB copies remain in the calling process as well. */
static void *surface_copy(void *destination, const void *source, size_t bytes) {
    void *result = destination;
    uint8_t *dst = destination;
    const uint8_t *src = source;
    uint32_t count = bytes / 4U;
    __asm__ volatile("cld; rep movsl" : "+D"(dst), "+S"(src), "+c"(count) : : "memory");
    bytes &= 3U;
    while (bytes--) *dst++ = *src++;
    return result;
}
#define kmemcpy surface_copy
#include "../../gui/raster.inc"

static bool private_surface(const gui_surface_t *s) {
    return s && s->pixels && s->storage_width && s->storage_height &&
        s->pitch >= s->storage_width;
}
extern void __lbs_host_bk_gui_surface_clear(gui_surface_t *, uint32_t);
extern void __lbs_host_bk_gui_surface_fill_rect(gui_surface_t *, gui_rect_t, uint32_t);
extern void __lbs_host_bk_gui_surface_draw_rect(gui_surface_t *, gui_rect_t, uint32_t);
extern void __lbs_host_bk_gui_surface_draw_line(gui_surface_t *, int, int, int, int, uint32_t);
extern void __lbs_host_bk_gui_surface_draw_polyline(gui_surface_t *, const gui_point_t *, uint32_t, uint32_t);
extern void __lbs_host_bk_gui_surface_draw_xrgb(gui_surface_t *, gui_rect_t, gui_rect_t, const uint32_t *, uint16_t, uint16_t);

void bk_gui_surface_clear(gui_surface_t *s, uint32_t color) {
    if (private_surface(s)) gui_gfx_clear(s, color);
    else __lbs_host_bk_gui_surface_clear(s, color);
}
void bk_gui_surface_fill_rect(gui_surface_t *s, gui_rect_t r, uint32_t color) {
    if (private_surface(s)) gui_gfx_fill_rect(s, r, color);
    else __lbs_host_bk_gui_surface_fill_rect(s, r, color);
}
void bk_gui_surface_draw_rect(gui_surface_t *s, gui_rect_t r, uint32_t color) {
    if (private_surface(s)) gui_gfx_draw_rect(s, r, color);
    else __lbs_host_bk_gui_surface_draw_rect(s, r, color);
}
void bk_gui_surface_draw_line(gui_surface_t *s, int x, int y, int x1, int y1, uint32_t color) {
    if (private_surface(s)) gui_gfx_draw_line(s, x, y, x1, y1, color);
    else __lbs_host_bk_gui_surface_draw_line(s, x, y, x1, y1, color);
}
void bk_gui_surface_draw_polyline(gui_surface_t *s, const gui_point_t *points, uint32_t count, uint32_t color) {
    /* Preserve the public wrapper's 64-point limit, not the internal 1024. */
    if (!s || !points || count < 2U || count > 64U) return;
    if (private_surface(s)) gui_gfx_draw_polyline(s, points, count, color);
    else __lbs_host_bk_gui_surface_draw_polyline(s, points, count, color);
}
void bk_gui_surface_draw_xrgb(gui_surface_t *s, gui_rect_t r, gui_rect_t clip,
                             const uint32_t *pixels, uint16_t width, uint16_t height) {
    if (private_surface(s)) gui_gfx_draw_xrgb(s, r, clip, pixels, width, height);
    else __lbs_host_bk_gui_surface_draw_xrgb(s, r, clip, pixels, width, height);
}
