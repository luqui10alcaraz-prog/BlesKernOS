#ifndef BLESKERNOS_SS_MESA_H
#define BLESKERNOS_SS_MESA_H

/* Shared Mesa 3.5 / OSMesa surface used by BlesKernOS screen savers.
 *
 * TinyGL owns a single process-global context and its glInit/glClose path is
 * not suitable for the screen-saver preview, which can be painted while the
 * desktop is also servicing other GUI programs.  OSMesa gives every saver an
 * explicit context and lets us make it current before every frame.
 */

#include <GL/gl.h>
#include <GL/osmesa.h>

typedef struct {
    OSMesaContext context;
    uint32_t *pixels;
    uint16_t width;
    uint16_t height;
    bool ready;
    bool allow_gpu;
    bool software_fallback;
    bool retry_frame;
} ss_mesa_surface_t;

static bool ss_mesa_surface_make_current(ss_mesa_surface_t *surface) {
    if (!surface || !surface->ready || !surface->context || !surface->pixels)
        return false;
    /* Rebinding also resets driver state; retain the active pipeline. */
    if (OSMesaGetCurrentContext() == surface->context) return true;
    if (!OSMesaMakeCurrent(surface->context, surface->pixels,
                           GL_UNSIGNED_BYTE,
                           (GLsizei)surface->width,
                           (GLsizei)surface->height))
        return false;
    OSMesaPixelStore(OSMESA_ROW_LENGTH, (GLint)surface->width);
    /* GUI surfaces have y=0 at the top, so keep OSMesa in top-down order. */
    OSMesaPixelStore(OSMESA_Y_UP, 0);
    return true;
}

static bool ss_mesa_surface_create_depth(ss_mesa_surface_t *surface,
                                   uint16_t width, uint16_t height,
                                   bool allow_gpu, GLint depth_bits) {
    uint32_t count;
    if (!surface || width < 16U || height < 16U ||
        (depth_bits != 0 && depth_bits != 16)) return false;

    surface->context = NULL;
    surface->pixels = NULL;
    surface->width = width;
    surface->height = height;
    surface->ready = false;
    surface->allow_gpu = allow_gpu;
    surface->software_fallback = false;
    surface->retry_frame = false;

    count = (uint32_t)width * (uint32_t)height;
    if (count > 0xFFFFFFFFU / 4U) return false;
    surface->pixels = (uint32_t *)bk_sys_alloc_zero(count * 4U);
    if (!surface->pixels) return false;

    surface->context = OSMesaCreateContextExt(OSMESA_BGRA,
                                               depth_bits, 0, 0, NULL);
    if (!surface->context) {
        bk_sys_free(surface->pixels);
        surface->pixels = NULL;
        return false;
    }

    if (!OSMesaBleskSetRenderer(surface->context,
            allow_gpu ? OSMESA_BLESK_RENDERER_AUTO
                      : OSMESA_BLESK_RENDERER_SOFTWARE)) {
        OSMesaDestroyContext(surface->context);
        surface->context = NULL;
        bk_sys_free(surface->pixels);
        surface->pixels = NULL;
        return false;
    }

    surface->ready = true;
    if (!ss_mesa_surface_make_current(surface)) {
        OSMesaDestroyContext(surface->context);
        surface->context = NULL;
        bk_sys_free(surface->pixels);
        surface->pixels = NULL;
        surface->ready = false;
        return false;
    }
    return true;
}

static inline bool ss_mesa_surface_create(ss_mesa_surface_t *surface,
                                   uint16_t width, uint16_t height,
                                   bool allow_gpu) {
    return ss_mesa_surface_create_depth(surface,width,height,allow_gpu,16);
}

static bool ss_mesa_surface_present(ss_mesa_surface_t *surface) {
    if (!surface) return false;
    surface->retry_frame = false;
    if (!ss_mesa_surface_make_current(surface)) return false;
    /* ResolveColor flushes primitive batches and the surface download waits
     * for their completion. A preceding Finish added another fence wait. */
    glFlush();
    GLint reason = OSMesaBleskLastFallback(surface->context);
    bool resolved = OSMesaBleskResolveColor(surface->context) ? true : false;
    /* The GL flush has no return value. A submission/fence error can therefore
     * leave only the old clear in the CPU buffer even when a later download
     * succeeds. Treat explicit transport/sync errors as a failed frame. */
    bool failed = !resolved ||
        reason == OSMESA_BLESK_FALLBACK_COLOR_SYNC ||
        reason == OSMESA_BLESK_FALLBACK_DEPTH_SYNC ||
        reason == OSMESA_BLESK_FALLBACK_BEGIN_FAILED ||
        reason == OSMESA_BLESK_FALLBACK_DRAW_FAILED ||
        reason == OSMESA_BLESK_FALLBACK_INTERNAL;
    if (!failed) return true;
    if (surface->allow_gpu && !surface->software_fallback &&
        OSMesaBleskSetRenderer(surface->context, OSMESA_BLESK_RENDERER_SOFTWARE)) {
        surface->software_fallback = true;
        surface->retry_frame = true;
        kprintf("[SAVER:MESA] GPU frame failed reason=%d resolved=%u; retry in software\n",
                reason, resolved ? 1U : 0U);
    }
    return false;
}

static void ss_mesa_surface_destroy(ss_mesa_surface_t *surface) {
    if (!surface) return;
    if (surface->context) OSMesaDestroyContext(surface->context);
    if (surface->pixels) bk_sys_free(surface->pixels);
    surface->context = NULL;
    surface->pixels = NULL;
    surface->width = 0;
    surface->height = 0;
    surface->ready = false;
    surface->retry_frame = false;
}

static inline uint32_t ss_mesa_pixel_to_rgb(uint32_t pixel) {
    /* OSMESA_BGRA on little-endian x86 maps to 0xAARRGGBB. */
    return pixel & 0x00FFFFFFU;
}

#endif
