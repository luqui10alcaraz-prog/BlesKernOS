#ifndef BLES_SS_PRESENT_H
#define BLES_SS_PRESENT_H

/* A scaled hardware plane consumes the small renderer image directly. Do
 * not expand it into every native-resolution GUI cache on every frame. */
typedef struct {
    bool checked,active,failed;
    uint32_t frames,started_ms;
} ss_presenter_t;

/* Older native loaders exported the YUV put API but not the capability
 * query. The weak import keeps their uncompressed CPU route loadable. */
extern uint32_t gfx_driver_capabilities(void) __attribute__((weak));

static inline bool ss_presenter_available(ss_presenter_t *presenter) {
    if (!presenter)return false;
    if (!presenter->checked) {
        presenter->checked=true;
        presenter->failed=!gfx_driver_capabilities ||
                          !(gfx_driver_capabilities() & GFX_CAP_OVERLAY_RGB32) ||
                          !gfx_overlay_supported();
    }
    return !presenter->failed;
}

static inline bool ss_presenter_put(ss_presenter_t *presenter,
                                   const gui_desktop_t *desktop,
                                   const uint32_t *pixels,
                                   uint16_t width,uint16_t height) {
    if (!presenter || !desktop || !pixels || !width || !height ||
        !desktop->surface.width || !desktop->surface.height || presenter->failed)
        return false;
    if (!ss_presenter_available(presenter))return false;
    if (!gfx_overlay_put(pixels,(uint32_t)width*4U,width,height,
                         GFX_OVERLAY_XRGB8888,0,0,
                         desktop->surface.width,desktop->surface.height)) {
        if (presenter->active) {
            (void)gfx_overlay_stop();
            kprintf("[SAVER:PRESENT] RGB overlay failed; CPU fallback after frames=%u elapsed_ms=%u\n",
                    presenter->frames,bk_sys_uptime_ms()-presenter->started_ms);
        }
        presenter->active=false;presenter->failed=true;
        return false;
    }
    if (!presenter->active) {
        presenter->started_ms=bk_sys_uptime_ms();
        kprintf("[SAVER:PRESENT] RGB overlay %ux%u -> %ux%u; no native-size CPU expansion\n",
                width,height,desktop->surface.width,desktop->surface.height);
    }
    presenter->active=true;presenter->frames++;
    return true;
}

static inline void ss_presenter_stop(ss_presenter_t *presenter) {
    if (!presenter || !presenter->active)return;
    (void)gfx_overlay_stop();presenter->active=false;
    kprintf("[SAVER:PRESENT] RGB overlay closed frames=%u elapsed_ms=%u\n",
            presenter->frames,bk_sys_uptime_ms()-presenter->started_ms);
}
#endif
