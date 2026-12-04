#include "gui.h"

#include "../kernel/include/gfx.h"
#include "../kernel/include/gfx3d.h"
#include "../kernel/include/memory.h"
#include "../kernel/include/vga.h"
#include "../kernel/include/vision_ipc.h"
#include "../kernel/include/language.h"
extern uint32_t bk_sys_uptime_ms(void);

#define GPU_COMP_MAX_WINDOWS 12U
#define GPU_GLYPH_ATLAS_W 128U
#define GPU_GLYPH_ATLAS_H 128U
#define GPU_GLYPH_CELL 8U
#define GPU_CDE_INACTIVE_TITLE 0x00999999U
#define GPU_UI_TILE 128U
#define GPU_UI_CACHE_LIMIT (8U*1024U*1024U)
#define GPU_UI_WIDGET_LIMIT 64U
#define GPU_UI_RESIDENT_TILES 32U
#define GPU_UI_WINDOW_TILES 128U

/* Optional fixed-function compositor, gated on driver capabilities. Retain
 * ordinary desktop layers in RAM; GPU viewport layers keep full capture. */

typedef struct {
    gfx3d_surface_handle_t surface;
    bool dirty,allocation_failed;
} gpu_window_tile_t;

typedef struct {
    gui_window_t *window;
    gfx3d_surface_handle_t surface;
    gfx3d_surface_handle_t viewport,video;
    uint16_t viewport_width;
    uint16_t viewport_height;
    uint16_t width;
    uint16_t height;
    bool seen,video_viewport;
    bool captured_full,tiled,reused;
    uint32_t *shadow;
    uint32_t shadow_bytes;
    void *client_shadow;
    uint32_t client_bytes;
    gui_window_t *appearance;
    gui_widget_t *widget_state;
    uint32_t widget_count;
    gpu_window_tile_t *tiles;
    uint32_t tile_count;
} gpu_window_surface_t;

typedef struct {
    bool ready;
    bool frame_active;
    bool scene_valid;
    bool ordinary,force_recapture,stream_layers,ordered_intel,solid_rect;
    uint32_t driver_generation,cache_bytes,retry_after;
    uint32_t cache_hits,uploads,upload_bytes;
    uint32_t background_pixels_updated,window_pixels_examined;
    uint32_t resident_tiles,tile_uploads,tile_hits;
    gfx_rect_t present_clip;
    gui_rect_t last_cursor_rect;
    bool last_cursor_valid;
    uint32_t generation;
    uint16_t width;
    uint16_t height;
    gfx3d_surface_handle_t background;
    gfx3d_surface_handle_t target;
    gfx3d_surface_handle_t overlay;
    gfx3d_surface_handle_t glyph_atlas,solid_white;
    gfx3d_surface_handle_t cursor;
    gpu_window_surface_t windows[GPU_COMP_MAX_WINDOWS];
    uint32_t *scratch;
    uint32_t scratch_pixels;
    uint32_t *scene;
    uint32_t scene_pixels;
    uint32_t *overlay_pixels;
    uint32_t overlay_capacity;
    uint32_t cursor_pixels[GUI_CURSOR_WIDTH * GUI_CURSOR_HEIGHT];
    uint32_t cursor_hash;
    bool cursor_uploaded;
    uint32_t *background_pixels;
    uint32_t background_capacity;
} gpu_compositor_state_t;

static gpu_compositor_state_t g_gpu;
static bool g_gpu_force_viewport;

static bool gpu_has_viewport(const gui_desktop_t *d) {
    for(const gui_window_t *w=d?d->first_window:NULL;w;w=w->next)
        if(w->visible && w->gpu_view_visible && w->gpu_view_surface)return true;
    return false;
}

static void gpu_free_window_cache(gpu_window_surface_t *s) {
    if(s->tiles) {
        for(uint32_t i=0;i<s->tile_count;i++)if(s->tiles[i].surface) {
            (void)gfx3d_surface_destroy(s->tiles[i].surface);
            g_gpu.resident_tiles--;
        }
        kfree(s->tiles);s->tiles=NULL;s->tile_count=0;
    }
    if(s->shadow){kfree(s->shadow);g_gpu.cache_bytes-=s->shadow_bytes;}
    if(s->client_shadow){kfree(s->client_shadow);g_gpu.cache_bytes-=s->client_bytes;}
    if(s->appearance)kfree(s->appearance);
    if(s->widget_state)kfree(s->widget_state);
    s->shadow=NULL;s->client_shadow=NULL;s->appearance=NULL;s->widget_state=NULL;
    s->shadow_bytes=0;s->client_bytes=0;s->widget_count=0;s->captured_full=false;
    s->tiled=false;
}

static uint32_t gpu_required_caps(void) {
    return GFX3D_CAP_FIXED_FUNCTION | GFX3D_CAP_RENDER_TARGETS |
           GFX3D_CAP_PRESENT | GFX3D_CAP_ALPHA_BLEND |
           GFX3D_CAP_TEXTURES | GFX3D_CAP_SCALE |
           GFX3D_CAP_TRANSFORM | GFX3D_CAP_GLYPH_ATLAS |
           GFX3D_CAP_WINDOW_SURFACES;
}

static bool gpu_has_required_caps(void) {
    uint32_t caps = gfx3d_capabilities();
    return (caps & gpu_required_caps()) == gpu_required_caps();
}

static void gpu_destroy_handle(gfx3d_surface_handle_t *handle) {
    if (!handle || !*handle) return;
    (void)gfx3d_surface_destroy(*handle);
    *handle = GFX3D_SURFACE_INVALID;
}

static void gpu_release_resources(void) {
    for (uint32_t i = 0; i < GPU_COMP_MAX_WINDOWS; i++) {
        gpu_free_window_cache(&g_gpu.windows[i]);
        gpu_destroy_handle(&g_gpu.windows[i].surface);
        gpu_destroy_handle(&g_gpu.windows[i].viewport);
        gpu_destroy_handle(&g_gpu.windows[i].video);
        g_gpu.windows[i].viewport_width = 0U;
        g_gpu.windows[i].viewport_height = 0U;
        g_gpu.windows[i].window = NULL;
        g_gpu.windows[i].width = 0U;
        g_gpu.windows[i].height = 0U;
        g_gpu.windows[i].seen = false;
    }
    gpu_destroy_handle(&g_gpu.background);
    gpu_destroy_handle(&g_gpu.target);
    gpu_destroy_handle(&g_gpu.overlay);
    gpu_destroy_handle(&g_gpu.glyph_atlas);
    gpu_destroy_handle(&g_gpu.solid_white);
    gpu_destroy_handle(&g_gpu.cursor);
    if (g_gpu.scratch) kfree(g_gpu.scratch);
    if (g_gpu.scene) kfree(g_gpu.scene);
    if (g_gpu.overlay_pixels) kfree(g_gpu.overlay_pixels);
    if(g_gpu.background_pixels)kfree(g_gpu.background_pixels);
    g_gpu.scratch = NULL;
    g_gpu.scene = NULL;
    g_gpu.overlay_pixels = NULL;
    g_gpu.background_pixels=NULL;g_gpu.background_capacity=0;
    g_gpu.scratch_pixels = 0U;
    g_gpu.scene_pixels = 0U;
    g_gpu.overlay_capacity = 0U;
    g_gpu.cursor_hash = 0U;
    g_gpu.cursor_uploaded = false;
    g_gpu.ready = false;
    g_gpu.ordered_intel = false;g_gpu.solid_rect=false;
    g_gpu.frame_active = false;
    g_gpu.scene_valid = false;
    g_gpu.last_cursor_valid=false;
    g_gpu.width = 0U;
    g_gpu.height = 0U;
}

static bool gpu_ensure_buffer(uint32_t **buffer, uint32_t *capacity,
                              uint32_t pixels) {
    uint32_t *new_buffer;
    if (!buffer || !capacity || !pixels) return false;
    if (*buffer && *capacity >= pixels) return true;
    new_buffer = (uint32_t *)krealloc(*buffer, pixels * sizeof(uint32_t));
    if (!new_buffer) return false;
    /* First publication can initialize the compositor from a user process.
     * Shared desktop caches must outlive that process's heap reclamation. */
#ifndef BLES_VISION_SERVICE
    (void)mm_set_allocation_owner(new_buffer, 0U);
#endif
    *buffer = new_buffer;
    *capacity = pixels;
    return true;
}

static bool gpu_create_surface(uint16_t width, uint16_t height,
                               gfx3d_format_t format, uint32_t flags,
                               gfx3d_surface_handle_t *handle) {
    gfx3d_surface_desc_t desc;
    if (!handle) return false;
    /* POT storage keeps the same UI valid on old fixed-function GPUs.
     * Upload/composite rectangles retain their logical, unpadded dimensions. */
    uint32_t w=width,h=height;
    if(flags&GFX3D_SURFACE_TEXTURE) {
        w=h=8U;while(w<width && w<65536U)w<<=1;
        while(h<height && h<65536U)h<<=1;
    }
    if(w>65535U || h>65535U)return false;
    desc.width = (uint16_t)w;
    desc.height = (uint16_t)h;
    desc.format = format;
    desc.flags = flags;
    return gfx3d_surface_create(&desc, handle);
}

static bool gpu_upload_full(gfx3d_surface_handle_t handle,
                            const uint32_t *pixels,
                            uint16_t width, uint16_t height) {
    gfx_rect_t rect = {0, 0, width, height};
    return handle && pixels &&
           gfx3d_surface_upload(handle, pixels, width, &rect);
}

static bool gpu_build_glyph_atlas(void) {
    const uint32_t pixel_count = GPU_GLYPH_ATLAS_W * GPU_GLYPH_ATLAS_H;
    uint32_t *pixels = (uint32_t *)kmalloc(pixel_count * sizeof(uint32_t));
    uint8_t rows[8];
    bool ok = false;
    if (!pixels) return false;
    kmemset(pixels, 0, pixel_count * sizeof(uint32_t));
    for (uint32_t glyph = 0U; glyph < 256U; glyph++) {
        uint32_t cell_x = (glyph & 15U) * GPU_GLYPH_CELL;
        uint32_t cell_y = (glyph >> 4U) * GPU_GLYPH_CELL;
        if (!gui_font_get_glyph8((uint8_t)glyph, rows)) goto done;
        for (uint32_t y = 0U; y < 8U; y++) {
            for (uint32_t x = 0U; x < 8U; x++) {
                if (rows[y] & (0x80U >> x))
                    pixels[(cell_y + y) * GPU_GLYPH_ATLAS_W + cell_x + x] =
                        0xFFFFFFFFU;
            }
        }
    }
    ok = gpu_upload_full(g_gpu.glyph_atlas, pixels,
                         GPU_GLYPH_ATLAS_W, GPU_GLYPH_ATLAS_H);
done:
    kfree(pixels);
    return ok;
}

static bool gpu_prepare(uint16_t width, uint16_t height) {
    gfx3d_info_t info;
    uint32_t generation;
    uint32_t pixels;
    const char *phase;
    if (!gfx3d_get_info(&info)) return false;
    bool ordinary=!g_gpu_force_viewport && !gpu_has_viewport(gui_get_desktop());
    uint32_t driver_generation=gfx_driver_generation();
    generation = info.transport_generation;
    pixels = (uint32_t)width * height;
    if (!gpu_has_required_caps() || !width || !height) {
        if (g_gpu.ready) gpu_release_resources();
        return false;
    }
    if (g_gpu.ready && g_gpu.generation == generation &&
        g_gpu.driver_generation==driver_generation && g_gpu.ordinary==ordinary &&
        g_gpu.width == width && g_gpu.height == height) return true;
    uint32_t now=bk_sys_uptime_ms();
    if(!g_gpu.ready && g_gpu.generation==generation &&
       g_gpu.driver_generation==driver_generation && g_gpu.ordinary==ordinary &&
       g_gpu.width==width && g_gpu.height==height &&
       (int32_t)(now-g_gpu.retry_after)<0)return false;

    gpu_release_resources();
    g_gpu.generation = generation;
    g_gpu.driver_generation=driver_generation;g_gpu.ordinary=ordinary;
    /* Constrained legacy video scenes use small staging layers too: two
     * full POT layers plus the RGB target can exceed an 8 MiB arena.
     * Host GPUs retain their ordinary resident layer path. */
    g_gpu.stream_layers=(info.capabilities&GFX3D_CAP_SCANOUT_TARGET) &&
        (ordinary || (info.capabilities&GFX3D_CAP_PACKED_VIDEO));
    /* Opt in only on the tested Intel ordered path; leave other backends unchanged. */
    g_gpu.ordered_intel=(info.capabilities&GFX3D_CAP_ORDERED_SUBMIT) &&
        info.driver_name && !kstrcmp(info.driver_name,"intel_852_855_3d");
    g_gpu.solid_rect=(info.capabilities&GFX3D_CAP_SOLID_RECT)!=0U;
    g_gpu.width = width;
    g_gpu.height = height;
    phase = "scene-buffer";
    if (!gpu_ensure_buffer(&g_gpu.scene, &g_gpu.scene_pixels, pixels)) goto failed;
    phase = "overlay-buffer";
    if (!gpu_ensure_buffer(&g_gpu.overlay_pixels, &g_gpu.overlay_capacity, pixels)) goto failed;
    phase = "background";
    if(g_gpu.stream_layers && !gpu_ensure_buffer(&g_gpu.background_pixels,&g_gpu.background_capacity,pixels))goto failed;
    if (!gpu_create_surface(g_gpu.stream_layers?GPU_UI_TILE:width, g_gpu.stream_layers?GPU_UI_TILE:height, GFX3D_FORMAT_XRGB8888,
            GFX3D_SURFACE_TEXTURE | GFX3D_SURFACE_DYNAMIC,
            &g_gpu.background)) goto failed;
    phase = "target";
    if (!gpu_create_surface(width, height, GFX3D_FORMAT_ARGB8888,
            GFX3D_SURFACE_RENDER_TARGET | GFX3D_SURFACE_WINDOW |
            ((ordinary && (info.capabilities&GFX3D_CAP_SCANOUT_TARGET))?GFX3D_SURFACE_SCANOUT:0U),
            &g_gpu.target)) goto failed;
    phase = "overlay";
    if (!gpu_create_surface(g_gpu.stream_layers?GPU_UI_TILE:width, g_gpu.stream_layers?GPU_UI_TILE:height, GFX3D_FORMAT_ARGB8888,
            GFX3D_SURFACE_TEXTURE | GFX3D_SURFACE_DYNAMIC,
            &g_gpu.overlay)) goto failed;
    phase = "glyph-atlas";
    if (!gpu_create_surface(GPU_GLYPH_ATLAS_W, GPU_GLYPH_ATLAS_H,
            GFX3D_FORMAT_ARGB8888, GFX3D_SURFACE_TEXTURE,
            &g_gpu.glyph_atlas)) goto failed;
    phase = "cursor";
    if (!gpu_create_surface(GUI_CURSOR_WIDTH, GUI_CURSOR_HEIGHT,
            GFX3D_FORMAT_ARGB8888,
            GFX3D_SURFACE_TEXTURE | GFX3D_SURFACE_DYNAMIC,
            &g_gpu.cursor)) goto failed;
    phase = "glyph-upload";
    if (!gpu_build_glyph_atlas()) goto failed;
    g_gpu.ready = true;
    g_gpu.present_clip=(gfx_rect_t){0,0,width,height};
    g_gpu.retry_after=0;
    static uint32_t ready_reported = 0U;
    if (!__atomic_exchange_n(&ready_reported, 1U, __ATOMIC_RELAXED))
    kprintf("[GUI:GPU] ready ordinary=%u scanout_view=%u size=%ux%u streaming=%u\n",ordinary,
        ordinary && (info.capabilities&GFX3D_CAP_SCANOUT_TARGET),width,height,g_gpu.stream_layers);
    return true;
failed:
    {
        static bool reported;
        if (!reported) {
            reported = true;
            kprintf("[GUI:GPU] resource initialization failed phase=%s\n", phase);
        }
    }
    gpu_release_resources();
    g_gpu.retry_after=now+2000U;
    return false;
}

bool gui_gpu_compositor_needed(const gui_desktop_t *desktop) {
    const gui_window_t *window;
    if (!desktop) return false;
    for (window = desktop->first_window; window; window = window->next) {
        if (window->visible && window->gpu_view_visible &&
            window->gpu_view_surface) return true;
    }
    if(gfx_driver_capabilities()&GFX_CAP_PREFER_2D_DESKTOP) {
        if(g_gpu.ready)gpu_release_resources();
        return false;
    }
    if(!desktop->first_window && g_gpu.ready && g_gpu.ordinary)gpu_release_resources();
    return desktop->first_window && gui_gpu_compositor_enabled();
}

/* Ordinary windows opt in only after capability and allocation checks. */
bool gui_gpu_compositor_enabled(void) {
    const gfx_info_t *info = gfx_get_info();
    if((gfx_driver_capabilities()&GFX_CAP_PREFER_2D_DESKTOP) &&
       !g_gpu_force_viewport && !gpu_has_viewport(gui_get_desktop()))return false;
    if (gui_gfx_output_depth() || !info || info->bpp != 32U || !gfx3d_available()) {
        if (g_gpu.ready) gpu_release_resources();
        return false;
    }
    return gpu_prepare(info->width, info->height);
}

void gui_gpu_compositor_set_damage(gui_rect_t damage) {
    gui_rect_t screen={0,0,g_gpu.width,g_gpu.height},clipped;
    if(!g_gpu.ordinary || !g_gpu.scene_valid || !gui_rect_intersect(screen,damage,&clipped))clipped=screen;
    g_gpu.present_clip=(gfx_rect_t){clipped.x,clipped.y,clipped.w,clipped.h};
}

bool gui_gpu_compositor_incremental(void) {
    return g_gpu.ready && g_gpu.ordinary && g_gpu.scene_valid;
}

void gui_gpu_compositor_begin_frame(gui_desktop_t *desktop,
                                    const gui_surface_t *surface) {
    if (!gui_gpu_compositor_needed(desktop)) {
        g_gpu.frame_active = false;
        return;
    }

    uint32_t pixels;
    if (!desktop || !surface || !surface->pixels ||
        !gui_gpu_compositor_needed(desktop) ||
        !gpu_prepare(surface->width, surface->height)) {
        g_gpu.frame_active = false;
        return;
    }
    pixels = (uint32_t)surface->width * surface->height;
    g_gpu.force_recapture=desktop->dirty_valid && desktop->dirty_rect.x<=0 &&
        desktop->dirty_rect.y<=0 && desktop->dirty_rect.w>=surface->width &&
        desktop->dirty_rect.h>=surface->height;
    if (!gui_gpu_compositor_incremental())
        kmemset(g_gpu.scene, 0, pixels * sizeof(uint32_t));
    for (uint32_t i = 0U; i < GPU_COMP_MAX_WINDOWS; i++)
        {
            gpu_window_surface_t *s=&g_gpu.windows[i];
            /* A cached window outside this frame's clip is still alive. */
            s->seen=g_gpu.ordinary && s->window && s->window->visible;
            s->reused=false;
        }
    g_gpu.frame_active = true;
}

void gui_gpu_compositor_capture_background(const gui_surface_t *surface) {
    uint32_t *dst;
    if (!g_gpu.frame_active || !surface || !surface->pixels) return;
    gui_rect_t area={0,0,surface->width,surface->height};
    if(g_gpu.ordinary && !gui_rect_intersect(area,surface->clip,&area))return;
    for (uint32_t y = area.y; y < (uint32_t)(area.y+area.h); y++) {
        dst = g_gpu.scene + y * surface->width;
        for (uint32_t x = area.x; x < (uint32_t)(area.x+area.w); x++)
            dst[x] = 0xFF000000U |
                surface->pixels[y * surface->pitch + x];
        if(g_gpu.stream_layers)
            kmemcpy(g_gpu.background_pixels+y*surface->width+area.x,
                dst+area.x,area.w*4U);
    }
    g_gpu.background_pixels_updated+=(uint32_t)area.w*area.h;
    if(!g_gpu.stream_layers) {
        gfx_rect_t rect={area.x,area.y,area.w,area.h};
        if(!gfx3d_surface_upload(g_gpu.background,g_gpu.scene,surface->width,&rect))
            g_gpu.frame_active=false;
    }
}

static gpu_window_surface_t *gpu_find_window_slot(gui_window_t *window) {
    gpu_window_surface_t *free_slot = NULL;
    for (uint32_t i = 0U; i < GPU_COMP_MAX_WINDOWS; i++) {
        if (g_gpu.windows[i].window == window) return &g_gpu.windows[i];
        if (!g_gpu.windows[i].window && !free_slot) free_slot = &g_gpu.windows[i];
    }
    return free_slot;
}

void gui_gpu_compositor_clear_viewport(gui_window_t *window) {
    gpu_window_surface_t *slot = gpu_find_window_slot(window);
    if (!window || !slot || slot->window != window) return;
    gpu_destroy_handle(&slot->viewport);
    gpu_destroy_handle(&slot->video);
    slot->viewport_width = slot->viewport_height = 0U;slot->video_viewport=false;
}

void gui_gpu_compositor_forget_window(gui_window_t *window) {
    gpu_window_surface_t *slot = gpu_find_window_slot(window);
    if (!window || !slot || slot->window != window) return;
    gpu_destroy_handle(&slot->viewport);
    gpu_destroy_handle(&slot->video);
    gpu_destroy_handle(&slot->surface);
    gpu_free_window_cache(slot);
    kmemset(slot, 0, sizeof(*slot));
}

bool gui_gpu_compositor_publish_viewport(gui_window_t *window,
                                         uint32_t source,
                                         uint16_t width, uint16_t height) {
    gui_desktop_t *desktop = gui_get_desktop();
    gpu_window_surface_t *slot;
    gfx3d_composite_t copy;
    if (!window || !source || !width || !height || !desktop) return false;
    g_gpu_force_viewport=true;
    bool prepared=gpu_prepare(desktop->surface.width, desktop->surface.height);
    g_gpu_force_viewport=false;
    if (!prepared) {
        static bool reported;
        if (!reported) {
            reported = true;
            kprintf("[GUI:GPU] prepare failed size=%ux%u caps=%x ready=%u scene=%u overlay=%u\n",
                (uint32_t)desktop->surface.width, (uint32_t)desktop->surface.height,
                gfx3d_capabilities(), g_gpu.ready, g_gpu.scene_pixels, g_gpu.overlay_capacity);
        }
        return false;
    }
    slot = gpu_find_window_slot(window);
    if (!slot) return false;
    gpu_destroy_handle(&slot->video);slot->video_viewport=false;
    if (!slot->viewport || slot->viewport_width != width ||
        slot->viewport_height != height) {
        gpu_destroy_handle(&slot->viewport);
        if (!gpu_create_surface(width, height, GFX3D_FORMAT_ARGB8888,
                GFX3D_SURFACE_TEXTURE | GFX3D_SURFACE_RENDER_TARGET |
                GFX3D_SURFACE_WINDOW, &slot->viewport)) return false;
        slot->viewport_width = width;
        slot->viewport_height = height;
    }
    slot->window = window;
    /* Publish an immutable frame for the compositor. The application may
     * clear/draw its original render target as soon as this call returns.
     * FIFO order protects this GPU copy without a CPU readback or wait. */
    kmemset(&copy, 0, sizeof(copy));
    copy.source = (gfx_rect_t){0, 0, width, height};
    copy.clip = copy.source;
    copy.transform = (gfx3d_transform2d_t){1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    copy.opacity = 255U;
    copy.modulation_color = 0xFFFFFFFFU;
    copy.filter = GFX3D_FILTER_NEAREST;
    /* ONE source factor over transparent black copies RGBA unchanged,
     * including straight-alpha pixels. Later composition blends normally. */
    copy.source_premultiplied = true;
    return gfx3d_surface_clear(slot->viewport, 0U, NULL) &&
           gfx3d_surface_composite(source, slot->viewport, &copy, NULL) &&
           gfx3d_end(slot->viewport, NULL);
}

/* Convert into a compositor-owned RGB viewport, not the scanout. This
 * reuses the existing scene/cached scene ordering, including shell overlays.
 * Both allocations persist between frames and are reclaimed with the window.
 * Upload copies a local buffer before returning; no foreign pointer retained. */
uint32_t gui_gpu_compositor_publish_video(gui_window_t *window,const void *data,
                                      uint16_t width,uint16_t height,
                                      uint32_t pitch,uint32_t capacity) {
    gui_desktop_t *desktop=gui_get_desktop();
    if(!window || !desktop || !data || !width || !height || width>2048U || height>2048U ||
       !(gfx3d_capabilities()&GFX3D_CAP_PACKED_VIDEO))return false;
    uint32_t sw=2U,sh=1U;
    while(sw<width)sw*=2U;
    while(sh<height)sh*=2U;
    if(pitch<sw*2U || (uint64_t)(sh-1U)*pitch+sw*2U>capacity)return false;
    bool old_force=g_gpu_force_viewport;
    g_gpu_force_viewport=true;
    bool prepared=gpu_prepare(desktop->surface.width,desktop->surface.height);
    g_gpu_force_viewport=old_force;
    if(!prepared)return false;
    gpu_window_surface_t *slot=gpu_find_window_slot(window);
    if(!slot)return false;
    /* A size change prepares a new pair before replacing an existing frame.
     * On allocation failure the caller may continue using the old frame. */
    bool fresh=!slot->video || !slot->viewport ||
        slot->viewport_width!=width || slot->viewport_height!=height;
    uint32_t video=slot->video,viewport=slot->viewport;
    if(fresh) {
        video=viewport=0;
        gfx3d_surface_desc_t desc={width,height,GFX3D_FORMAT_YUY2,
            GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC};
        if(!gfx3d_surface_create(&desc,&video) ||
           !gpu_create_surface(width,height,GFX3D_FORMAT_ARGB8888,
              GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW,&viewport))goto failed;
    }
    gfx_rect_t visible={0,0,width,height};
    if(!gfx3d_video_upload(video,data,pitch,capacity) ||
       !gfx3d_video_draw(video,viewport,&visible,&visible,NULL))goto failed;
    if(fresh) {
        gpu_destroy_handle(&slot->video);gpu_destroy_handle(&slot->viewport);
        slot->video=video;slot->viewport=viewport;
        slot->viewport_width=width;slot->viewport_height=height;
    }
    slot->window=window;slot->video_viewport=true;
    return slot->viewport;
failed:
    if(fresh){gpu_destroy_handle(&video);gpu_destroy_handle(&viewport);}
    else {
        /* A failed draw may have partially changed the cached frame. */
        gui_gpu_compositor_clear_viewport(window);
    }
    return false;
}
/* Borrow a producer-owned packed source only for the synchronous draw.
 * No source handle or foreign pointer retained by the compositor. */
uint32_t gui_gpu_compositor_publish_video_source(gui_window_t *window,uint32_t source,uint32_t owner,
                                             uint16_t width,uint16_t height) {
    gui_desktop_t *desktop=gui_get_desktop();
    if(!window || !desktop || !source || !owner || !width || !height ||
       width>2048U || height>2048U || !(gfx3d_capabilities()&GFX3D_CAP_PACKED_VIDEO))return 0;
    bool old_force=g_gpu_force_viewport;
    g_gpu_force_viewport=true;
    bool prepared=gpu_prepare(desktop->surface.width,desktop->surface.height);
    g_gpu_force_viewport=old_force;
    if(!prepared)return 0;
    gpu_window_surface_t *slot=gpu_find_window_slot(window);
    if(!slot)return 0;
    bool fresh=!slot->video_viewport || !slot->viewport ||
        slot->viewport_width!=width || slot->viewport_height!=height;
    uint32_t viewport=slot->viewport;
    if(fresh){
        viewport=0;
        if(!gpu_create_surface(width,height,GFX3D_FORMAT_ARGB8888,
            GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW,&viewport))return 0;
    }
    gfx_rect_t visible={0,0,width,height};
    if(!gfx3d_video_draw_owned(source,owner,width,height,viewport,&visible,&visible)){
        if(fresh)gpu_destroy_handle(&viewport);
        else gui_gpu_compositor_clear_viewport(window);
        return 0;
    }
    if(fresh){gpu_destroy_handle(&slot->viewport);slot->viewport=viewport;}
    gpu_destroy_handle(&slot->video);
    slot->window=window;slot->video_viewport=true;
    slot->viewport_width=width;slot->viewport_height=height;
    return viewport;
}
uint32_t gui_gpu_compositor_native_viewport(gui_window_t *window,uint16_t *width,uint16_t *height) {
    uint32_t w=0,h=0;
    if(!window || bk_vision_native_frame(window,0,&w,&h)<=0)return 0;
    gui_desktop_t *desktop=gui_get_desktop();
    if(!desktop || !gpu_prepare(desktop->surface.width,desktop->surface.height))return 0;
    gpu_window_surface_t *slot=gpu_find_window_slot(window);
    if(!slot)return 0;
    gpu_destroy_handle(&slot->video);slot->video_viewport=false;
    if(!slot->viewport || slot->viewport_width!=w || slot->viewport_height!=h) {
        gpu_destroy_handle(&slot->viewport);
        if(!gpu_create_surface(w,h,GFX3D_FORMAT_ARGB8888,
            GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW,&slot->viewport))return 0;
        slot->viewport_width=w;slot->viewport_height=h;
    }
    /* Bind ownership even if the producer closes between query and copy;
     * its queued clear can then reclaim this newly allocated cache. */
    slot->window=window;
    if(bk_vision_native_frame(window,slot->viewport,&w,&h)<=0)return 0;
    *width=(uint16_t)w;*height=(uint16_t)h;
    static uint32_t consumed;
    if(++consumed==1U || consumed%600U==0U)
        kprintf("[VISION:GALLIUM] consumed_frames=%u size=%ux%u\n",consumed,w,h);
    return slot->viewport;
}

void gui_gpu_compositor_capture_window(gui_window_t *window,
                                       const gui_surface_t *surface) {
    gpu_window_surface_t *slot;
    uint32_t pixels;
    if (!g_gpu.frame_active || !window || !window->visible ||
        !surface || !surface->pixels || window->bounds.w <= 0 ||
        window->bounds.h <= 0 || window->bounds.w > 65535 ||
        window->bounds.h > 65535) return;
    slot = gpu_find_window_slot(window);
    if (!slot) return;
    if(slot->window==window && slot->reused){slot->reused=false;slot->seen=true;return;}
    if (slot->window!=window || (!slot->surface && !slot->tiled) || slot->width != (uint16_t)window->bounds.w ||
        slot->height != (uint16_t)window->bounds.h) {
        gpu_destroy_handle(&slot->surface);
        gpu_free_window_cache(slot);
        slot->width = (uint16_t)window->bounds.w;
        slot->height = (uint16_t)window->bounds.h;
        slot->tiled=false;
        if (!gpu_create_surface(slot->width, slot->height,
                GFX3D_FORMAT_ARGB8888,
                GFX3D_SURFACE_TEXTURE | GFX3D_SURFACE_DYNAMIC |
                GFX3D_SURFACE_WINDOW, &slot->surface)) {
            if(!g_gpu.ordinary && !g_gpu.stream_layers){g_gpu.frame_active=false;return;}
            slot->tiled=true;
        }
    }
    slot->window = window;
    slot->seen = true;
    pixels = (uint32_t)slot->width * slot->height;
    uint32_t bytes=pixels*4U;
    bool previous=slot->shadow && slot->shadow_bytes==bytes;
    if((g_gpu.ordinary || slot->tiled) && !slot->shadow && bytes<=GPU_UI_CACHE_LIMIT-g_gpu.cache_bytes) {
        slot->shadow=kmalloc(bytes);
        if(slot->shadow){
            slot->shadow_bytes=bytes;g_gpu.cache_bytes+=bytes;
            kmemset(slot->shadow,0,bytes);
        }
    }
    if(slot->tiled && !slot->shadow){g_gpu.frame_active=false;return;}
    uint32_t *capture=(g_gpu.ordinary || slot->tiled)?slot->shadow:NULL;
    if (!capture && !gpu_ensure_buffer(&g_gpu.scratch, &g_gpu.scratch_pixels, pixels)) {
        g_gpu.frame_active = false;
        return;
    }
    if(!capture) {
        capture=g_gpu.scratch;
        kmemset(capture,0,bytes);
    }
    gui_rect_t area,screen={0,0,surface->width,surface->height};
    if(!gui_rect_intersect(window->bounds,screen,&area))return;
    if(g_gpu.ordinary && !gui_rect_intersect(area,surface->clip,&area))return;
    int x0=slot->width,y0=slot->height,x1=0,y1=0;
    for(int sy=area.y;sy<area.y+area.h;sy++)for(int sx=area.x;sx<area.x+area.w;sx++) {
        uint32_t lx=sx-window->bounds.x,ly=sy-window->bounds.y;
        uint32_t pixel=0xFF000000U | surface->pixels[(uint32_t)sy*surface->pitch+sx];
        uint32_t index=ly*slot->width+lx;
        if(!previous || !slot->captured_full || capture[index]!=pixel) {
            if((int)lx<x0)x0=lx;
            if((int)ly<y0)y0=ly;
            if((int)lx+1>x1)x1=lx+1;
            if((int)ly+1>y1)y1=ly+1;
        }
        capture[index]=pixel;
        g_gpu.scene[(uint32_t)sy*g_gpu.width+sx]=pixel;
    }
    g_gpu.window_pixels_examined+=(uint32_t)area.w*area.h;
    gfx_rect_t changed={x0,y0,x1-x0,y1-y0};
    if(slot->tiles && changed.w>0 && changed.h>0) {
        uint32_t columns=(slot->width+GPU_UI_TILE-1U)/GPU_UI_TILE;
        for(uint32_t y=(uint32_t)y0/GPU_UI_TILE;y<(uint32_t)(y1+GPU_UI_TILE-1)/GPU_UI_TILE;y++)
            for(uint32_t x=(uint32_t)x0/GPU_UI_TILE;x<(uint32_t)(x1+GPU_UI_TILE-1)/GPU_UI_TILE;x++)
                slot->tiles[y*columns+x].dirty=true;
    }
    if(!slot->tiled && changed.w>0 && changed.h>0) {
        if(!gfx3d_surface_upload(slot->surface,capture,slot->width,&changed)) {
            g_gpu.frame_active=false;return;
        }
        g_gpu.uploads++;g_gpu.upload_bytes+=(uint32_t)changed.w*changed.h*4U;
    }
    if(!g_gpu.ordinary)return;
    if(!slot->shadow) {
        if(slot->tiled)g_gpu.frame_active=false;
        return;
    }
    slot->captured_full=slot->captured_full ||
        (area.x==window->bounds.x && area.y==window->bounds.y &&
         area.w==window->bounds.w && area.h==window->bounds.h);
    if(!slot->appearance)slot->appearance=kmalloc(sizeof(*window));
    if(slot->appearance)kmemcpy(slot->appearance,window,sizeof(*window));
    uint32_t n=0;for(gui_widget_t *w=window->widgets;w && n<=GPU_UI_WIDGET_LIMIT;w=w->next)n++;
    if(n>GPU_UI_WIDGET_LIMIT){slot->captured_full=false;return;}
    if(n!=slot->widget_count) {
        if(slot->widget_state)kfree(slot->widget_state);
        slot->widget_state=n?kmalloc(n*sizeof(gui_widget_t)):NULL;
        slot->widget_count=n;
    }
    if(n && !slot->widget_state){slot->captured_full=false;return;}
    n=0;for(gui_widget_t *w=window->widgets;w;w=w->next)
        kmemcpy(&slot->widget_state[n++],w,sizeof(*w));
}

static bool gpu_bytes_equal(const void *a,const void *b,uint32_t bytes) {
    const uint8_t *x=a,*y=b;for(uint32_t i=0;i<bytes;i++)if(x[i]!=y[i])return false;
    return true;
}

/* Keep a correct RAM mirror for legacy clients, but reuse the already painted
 * chrome/widgets/text and their GPU texture instead of rerunning UI painters. */
bool gui_gpu_compositor_reuse_window(gui_window_t *w,gui_surface_t *surface) {
    gpu_window_surface_t *s=gpu_find_window_slot(w);
    if(!g_gpu.frame_active || !g_gpu.ordinary || g_gpu.force_recapture || !w ||
       !s || s->window!=w || !s->shadow || !s->appearance || !s->captured_full ||
       w->content_repaint || w->streaming_content || w->gpu_view_visible ||
       (w->content_paint && (!w->content_pid || w->content_pid==gui_vision_owner_pid())) ||
       w->open_menu>=0 || w->context_menu.open)return false;
    const gui_window_t *a=s->appearance;
    /* A move dirties the desktop, but does not change a window's texture.
     * Other dirty requests retain their conservative repaint behavior. */
    if(w->dirty && w->bounds.x==a->bounds.x && w->bounds.y==a->bounds.y)return false;
    if(w->id!=a->id || w->bounds.w!=a->bounds.w || w->bounds.h!=a->bounds.h ||
       w->bg_color!=a->bg_color || w->title_color!=a->title_color ||
       w->border_color!=a->border_color || w->focused!=a->focused ||
       w->input_enabled!=a->input_enabled || w->focused_widget!=a->focused_widget ||
       w->pressed_menu_item!=a->pressed_menu_item ||
       w->borderless!=a->borderless || w->resizable!=a->resizable ||
       w->icon_pixels!=a->icon_pixels || w->icon_width!=a->icon_width ||
       w->icon_height!=a->icon_height || w->drag_height!=a->drag_height ||
       w->content_generation!=a->content_generation || w->content_ready!=a->content_ready ||
       w->content_cache_width!=a->content_cache_width ||
       w->content_cache_height!=a->content_cache_height || w->content_cache_rgb332!=a->content_cache_rgb332 ||
       w->menu_count!=a->menu_count || !gpu_bytes_equal(w->title,a->title,sizeof(w->title)) ||
       !gpu_bytes_equal(w->menus,a->menus,sizeof(w->menus)))return false;
    uint32_t n=0;
    for(const gui_widget_t *widget=w->widgets;widget;widget=widget->next) {
        if(n>=s->widget_count || widget->payload || widget->icon_pixels ||
           !gpu_bytes_equal(widget,&s->widget_state[n++],sizeof(*widget)))return false;
    }
    if(n!=s->widget_count)return false;
    gui_rect_t clip;
    if(!gui_rect_intersect(w->bounds,surface->clip,&clip))return false;
    for(int y=clip.y;y<clip.y+clip.h;y++) {
        kmemcpy(surface->pixels+(uint32_t)y*surface->pitch+clip.x,
            s->shadow+(uint32_t)(y-w->bounds.y)*s->width+(clip.x-w->bounds.x),clip.w*4U);
        kmemcpy(g_gpu.scene+(uint32_t)y*g_gpu.width+clip.x,
            s->shadow+(uint32_t)(y-w->bounds.y)*s->width+(clip.x-w->bounds.x),clip.w*4U);
    }
    s->seen=true;s->reused=true;
    g_gpu.cache_hits++;
    return true;
}

static bool gpu_composite(gfx3d_surface_handle_t source,
                          gfx3d_surface_handle_t destination,
                          gfx_rect_t source_rect,
                          gfx3d_transform2d_t transform,
                          gfx_rect_t clip, uint8_t opacity,
                          uint32_t modulation, gfx3d_filter_t filter,
                          uint32_t *fence_out) {
    gfx3d_composite_t operation;
    operation.source = source_rect;
    operation.transform = transform;
    operation.clip = clip;
    operation.opacity = opacity;
    operation.filter = filter;
    operation.source_premultiplied = false;
    operation.modulation_color = modulation;
    /* Internal frame composition can defer completion until the final
     * synchronous Intel present. CPU transfers/destruction remain barriers. */
    uint32_t pending=0U;
    if (!fence_out && g_gpu.ordered_intel && destination==g_gpu.target)
        fence_out=&pending;
    return gfx3d_surface_composite(source, destination, &operation, fence_out);
}

/* A white resident texel is a brush; color and bounds are command data.
 * Callers with explicit geometry need not allocate or scan a pixel buffer. */
static bool gpu_fill_resident(gfx_rect_t rect,gfx_rect_t clip,uint32_t color) {
    if(!g_gpu.solid_rect || (color>>24)!=255U || rect.w<=0 || rect.h<=0 ||
       rect.w>2048 || rect.h>2048)return false;
    if(!g_gpu.solid_white) {
        uint32_t white=0xffffffffU;
        if(!gpu_create_surface(1,1,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE,&g_gpu.solid_white))
            return false;
        if(!gfx3d_surface_upload(g_gpu.solid_white,&white,1,NULL)) {
            gpu_destroy_handle(&g_gpu.solid_white);return false;
        }
    }
    gfx3d_transform2d_t transform={(float)rect.w,0,(float)rect.x,0,(float)rect.h,(float)rect.y};
    return gpu_composite(g_gpu.solid_white,g_gpu.target,(gfx_rect_t){0,0,1,1},
                         transform,clip,255U,color,GFX3D_FILTER_NEAREST,NULL);
}

static uint32_t gpu_cursor_hash(const uint32_t *pixels,
                                uint16_t width, uint16_t height,
                                int16_t hot_x, int16_t hot_y) {
    uint32_t hash = 2166136261U;
    if (!pixels) return 0U;
    for (uint32_t i = 0U;
         i < GUI_CURSOR_WIDTH * GUI_CURSOR_HEIGHT; i++) {
        hash ^= pixels[i];
        hash *= 16777619U;
    }
    hash ^= (uint32_t)width | ((uint32_t)height << 16);
    hash *= 16777619U;
    hash ^= (uint16_t)hot_x | ((uint32_t)(uint16_t)hot_y << 16);
    hash *= 16777619U;
    return hash ? hash : 1U;
}

static bool gpu_draw_cursor(gui_desktop_t *desktop, gfx_rect_t clip) {
    gfx3d_transform2d_t transform = {1.0f, 0.0f, 0.0f,
                                    0.0f, 1.0f, 0.0f};
    gfx_rect_t source;
    uint16_t width = 0U, height = 0U;
    int16_t hot_x = 0, hot_y = 0;
    uint32_t hash;

    if (!desktop || !g_gpu.cursor ||
        !gui_compositor_cursor_argb(desktop, g_gpu.cursor_pixels,
                                    &width, &height, &hot_x, &hot_y) ||
        !width || !height || width > GUI_CURSOR_WIDTH ||
        height > GUI_CURSOR_HEIGHT)
        return false;

    hash = gpu_cursor_hash(g_gpu.cursor_pixels, width, height, hot_x, hot_y);
    if (!g_gpu.cursor_uploaded || g_gpu.cursor_hash != hash) {
        if (!gpu_upload_full(g_gpu.cursor, g_gpu.cursor_pixels,
                             GUI_CURSOR_WIDTH, GUI_CURSOR_HEIGHT))
            return false;
        g_gpu.cursor_hash = hash;
        g_gpu.cursor_uploaded = true;
    }

    source = (gfx_rect_t){0, 0, width, height};
    transform.tx = (float)(desktop->mouse_x - hot_x);
    transform.ty = (float)(desktop->mouse_y - hot_y);
    g_gpu.last_cursor_rect=(gui_rect_t){desktop->mouse_x-hot_x,desktop->mouse_y-hot_y,width,height};
    g_gpu.last_cursor_valid=true;
    return gpu_composite(g_gpu.cursor, g_gpu.target, source, transform,
                         clip, 255U, 0xFFFFFFFFU,
                         GFX3D_FILTER_NEAREST, NULL);
}

static void gpu_include_cursor_damage(gui_desktop_t *desktop,bool draw_cursor,bool cursor_only) {
    if(!g_gpu.ordinary)return;
    if(!draw_cursor){g_gpu.last_cursor_valid=false;return;}
    uint16_t w=0,h=0;int16_t hx=0,hy=0;
    if(!gui_compositor_cursor_argb(desktop,g_gpu.cursor_pixels,&w,&h,&hx,&hy) || !w || !h)return;
    gui_rect_t r={desktop->mouse_x-hx,desktop->mouse_y-hy,w,h};
    if(g_gpu.last_cursor_valid)r=gui_rect_union(r,g_gpu.last_cursor_rect);
    if(!cursor_only)r=gui_rect_union(r,(gui_rect_t){g_gpu.present_clip.x,g_gpu.present_clip.y,
        g_gpu.present_clip.w,g_gpu.present_clip.h});
    gui_gpu_compositor_set_damage(r);
}

static bool gpu_draw_text(gfx3d_surface_handle_t destination,
                          int x, int y, const char *text,
                          uint32_t rgb, gfx_rect_t clip) {
    gfx3d_transform2d_t transform = {1.0f, 0.0f, 0.0f,
                                   0.0f, 1.0f, 0.0f};
    char translated[384];
    text=language_expand(text,translated,sizeof(translated));
    while (text && *text) {
        uint8_t c = (uint8_t)*text++;
        gfx_rect_t source = {(c & 15U) * 8, (c >> 4U) * 8, 8, 8};
        transform.tx = (float)x;
        transform.ty = (float)y;
        if (!gpu_composite(g_gpu.glyph_atlas, destination, source,
                           transform, clip, 255U,
                           0xFF000000U | (rgb & 0x00FFFFFFU),
                           GFX3D_FILTER_NEAREST, NULL)) return false;
        x += 7;
    }
    return true;
}

static bool gpu_draw_window_title(gui_window_t *window) {
    gui_rect_t frame;
    gui_rect_t minimize;
    gfx_rect_t clip;
    uint32_t title_bg, title_text;
    int title_left, title_right, title_w, title_x;
    if (!window || window->borderless || !window->visible) return true;
    frame = window->bounds;
    title_bg = window->focused ? window->title_color : GPU_CDE_INACTIVE_TITLE;
    title_text = (((title_bg >> 16) & 0xFFU) +
                  ((title_bg >> 8) & 0xFFU) +
                  (title_bg & 0xFFU)) < 400U ? 0x00FFFFFFU : 0x001A1716U;
    title_left = frame.x + GUI_BORDER_SIZE + 21;
    minimize = gui_window_minimize_button_rect(window);
    title_right = gui_setup_mode()
        ? frame.x + frame.w - GUI_BORDER_SIZE - 4
        : minimize.x - 5;
    if (title_right < title_left) title_right = title_left;
    clip.x = title_left;
    clip.y = frame.y + 5;
    clip.w = title_right - title_left;
    clip.h = GUI_TITLEBAR_HEIGHT - 8;
    if(g_gpu.ordinary) {
        gui_rect_t c;
        if(!gui_rect_intersect((gui_rect_t){clip.x,clip.y,clip.w,clip.h},
            (gui_rect_t){g_gpu.present_clip.x,g_gpu.present_clip.y,g_gpu.present_clip.w,g_gpu.present_clip.h},&c))return true;
        clip=(gfx_rect_t){c.x,c.y,c.w,c.h};
    }
    title_w = (int)gui_font_text_width(window->title);
    title_x = frame.x + (frame.w - title_w) / 2;
    if (title_x < title_left) title_x = title_left;
    if (title_x + title_w > title_right) title_x = title_right - title_w;
    if (title_x < title_left) title_x = title_left;
    return gpu_draw_text(g_gpu.target, title_x, frame.y + 8,
                         window->title, title_text, clip);
}

static bool gpu_build_overlay(const gui_surface_t *surface) {
    uint32_t pixels;
    if (!surface || !surface->pixels) return false;
    pixels = (uint32_t)surface->width * surface->height;
    uint32_t x0=g_gpu.ordinary?(uint32_t)g_gpu.present_clip.x:0U;
    uint32_t y0=g_gpu.ordinary?(uint32_t)g_gpu.present_clip.y:0U;
    uint32_t x1=g_gpu.ordinary?x0+(uint32_t)g_gpu.present_clip.w:surface->width;
    uint32_t y1=g_gpu.ordinary?y0+(uint32_t)g_gpu.present_clip.h:surface->height;
    for (uint32_t y = y0; y < y1; y++) {
        for (uint32_t x = x0; x < x1; x++) {
            uint32_t final_pixel = 0xFF000000U |
                surface->pixels[y * surface->pitch + x];
            uint32_t scene_pixel = g_gpu.scene[y * surface->width + x];
            g_gpu.overlay_pixels[y * surface->width + x] =
                final_pixel == scene_pixel ? 0U : final_pixel;
        }
    }
    if(g_gpu.stream_layers)return pixels!=0U;
    gfx_rect_t rect={(int)x0,(int)y0,(int)(x1-x0),(int)(y1-y0)};
    return gfx3d_surface_upload(g_gpu.overlay,g_gpu.overlay_pixels,surface->width,&rect) && pixels!=0U;
}

static bool gpu_present_cpu_tiles(gui_desktop_t *desktop,bool overlay,gfx_rect_t clip) {
    const uint32_t *pixels=overlay?g_gpu.overlay_pixels:g_gpu.background_pixels;
    uint32_t handle=overlay?g_gpu.overlay:g_gpu.background;
    if(!pixels || !gpu_ensure_buffer(&g_gpu.scratch,&g_gpu.scratch_pixels,GPU_UI_TILE*GPU_UI_TILE))return false;
    uint32_t start_x=(uint32_t)clip.x/GPU_UI_TILE*GPU_UI_TILE;
    uint32_t start_y=(uint32_t)clip.y/GPU_UI_TILE*GPU_UI_TILE;
    uint32_t end_x=clip.x+clip.w;
    uint32_t end_y=clip.y+clip.h;
    for(uint32_t y=start_y;y<end_y;y+=GPU_UI_TILE)for(uint32_t x=start_x;x<end_x;x+=GPU_UI_TILE) {
        uint32_t w=g_gpu.width-x,h=g_gpu.height-y;
        if(w>GPU_UI_TILE)w=GPU_UI_TILE;
        if(h>GPU_UI_TILE)h=GPU_UI_TILE;
        gui_rect_t visible_rect;
        if(!gui_rect_intersect((gui_rect_t){(int)x,(int)y,(int)w,(int)h},
            (gui_rect_t){clip.x,clip.y,clip.w,clip.h},&visible_rect))continue;
        uint32_t tile_x=visible_rect.x,tile_y=visible_rect.y;
        w=visible_rect.w;h=visible_rect.h;
        bool covered=false,visible=!overlay;
        if(!overlay && g_gpu.ordinary)for(gui_window_t *win=desktop->first_window;win;win=win->next)
            if(win->visible && !win->minimized && !win->borderless &&
               win->bounds.x<=(int)tile_x && win->bounds.y<=(int)tile_y &&
               win->bounds.x+win->bounds.w>=(int)(tile_x+w) &&
               win->bounds.y+win->bounds.h>=(int)(tile_y+h)){covered=true;break;}
        if(covered)continue;
        uint32_t first=pixels[tile_y*g_gpu.width+tile_x];bool uniform=true;
        for(uint32_t row=0;row<h;row++)for(uint32_t col=0;col<w;col++) {
            uint32_t pixel=pixels[(tile_y+row)*g_gpu.width+tile_x+col];
            if(pixel!=first)uniform=false;
            g_gpu.scratch[row*GPU_UI_TILE+col]=pixel;
            if(pixel>>24)visible=true;
        }
        if(!visible)continue;
        gfx_rect_t src={0,0,(int)w,(int)h},full={0,0,g_gpu.width,g_gpu.height};
        if(uniform && (first>>24)==255U && gpu_fill_resident(
           (gfx_rect_t){(int)tile_x,(int)tile_y,(int)w,(int)h},full,first))continue;
        gfx3d_transform2d_t transform={1,0,(float)tile_x,0,1,(float)tile_y};
        if(!gfx3d_surface_upload(handle,g_gpu.scratch,GPU_UI_TILE,&src) ||
           !gpu_composite(handle,g_gpu.target,src,transform,full,255U,0xFFFFFFFFU,
                          GFX3D_FILTER_NEAREST,NULL))return false;
    }
    return true;
}

static bool gpu_present_window_tiles(const gui_window_t *window,
                                      gpu_window_surface_t *slot) {
    if(!slot->shadow || !gpu_ensure_buffer(&g_gpu.scratch,&g_gpu.scratch_pixels,GPU_UI_TILE*GPU_UI_TILE))return false;
    uint32_t columns=(slot->width+GPU_UI_TILE-1U)/GPU_UI_TILE;
    uint32_t tile_count=columns*((slot->height+GPU_UI_TILE-1U)/GPU_UI_TILE);
    if(!slot->tiles && tile_count<=GPU_UI_WINDOW_TILES) {
        slot->tiles=kmalloc(tile_count*sizeof(*slot->tiles));
        if(slot->tiles){kmemset(slot->tiles,0,tile_count*sizeof(*slot->tiles));slot->tile_count=tile_count;}
    }
    for(uint32_t y=0;y<slot->height;y+=GPU_UI_TILE)for(uint32_t x=0;x<slot->width;x+=GPU_UI_TILE) {
        uint32_t w=slot->width-x,h=slot->height-y;
        if(w>GPU_UI_TILE)w=GPU_UI_TILE;
        if(h>GPU_UI_TILE)h=GPU_UI_TILE;
        gui_rect_t bounds={window->bounds.x+(int)x,window->bounds.y+(int)y,(int)w,(int)h},visible;
        if(!gui_rect_intersect(bounds,(gui_rect_t){0,0,g_gpu.width,g_gpu.height},&visible))continue;
        if(!gui_rect_intersect(visible,(gui_rect_t){g_gpu.present_clip.x,g_gpu.present_clip.y,
            g_gpu.present_clip.w,g_gpu.present_clip.h},&visible))continue;
        gpu_window_tile_t *tile=slot->tiles?&slot->tiles[(y/GPU_UI_TILE)*columns+x/GPU_UI_TILE]:NULL;
        /* A large POT texture may not fit on the C600 even when its actual
         * pixels do. Retain small textures independently, with a global VRAM
         * bound. Once full, only uncached tiles use the streaming fallback. */
        if(tile && !tile->surface && !tile->allocation_failed &&
           g_gpu.resident_tiles<GPU_UI_RESIDENT_TILES) {
            if(gpu_create_surface(w,h,GFX3D_FORMAT_ARGB8888,
                GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC|GFX3D_SURFACE_WINDOW,&tile->surface)) {
                g_gpu.resident_tiles++;tile->dirty=true;
            } else tile->allocation_failed=true;
        }
        if(tile && tile->surface) {
            if(tile->dirty) {
                if(!gfx3d_surface_upload_region(tile->surface,slot->shadow+y*slot->width+x,
                    slot->width,0,0,w,h))return false;
                tile->dirty=false;g_gpu.tile_uploads++;
            } else g_gpu.tile_hits++;
            gfx_rect_t src={0,0,(int)w,(int)h},clip={visible.x,visible.y,visible.w,visible.h};
            gfx3d_transform2d_t transform={1,0,(float)bounds.x,0,1,(float)bounds.y};
            if(!gpu_composite(tile->surface,g_gpu.target,src,transform,clip,255,0xFFFFFFFFU,
                GFX3D_FILTER_NEAREST,NULL))return false;
            continue;
        }
        for(int row=0;row<visible.h;row++)
            kmemcpy(g_gpu.scratch+(uint32_t)row*GPU_UI_TILE,
                slot->shadow+(uint32_t)(visible.y-window->bounds.y+row)*slot->width+
                (uint32_t)(visible.x-window->bounds.x),visible.w*4U);
        gfx_rect_t src={0,0,visible.w,visible.h},clip={visible.x,visible.y,visible.w,visible.h};
        gfx3d_transform2d_t transform={1,0,(float)visible.x,0,1,(float)visible.y};
        if(!gfx3d_surface_upload(g_gpu.overlay,g_gpu.scratch,GPU_UI_TILE,&src) ||
           !gpu_composite(g_gpu.overlay,g_gpu.target,src,transform,clip,255,0xFFFFFFFFU,
                          GFX3D_FILTER_NEAREST,NULL))return false;
    }
    return true;
}

/* A native Gallium screensaver owns the *final* scanout.  The general
 * desktop compositor intentionally puts its shell overlay (including the
 * Deskbar) above ordinary application windows.  Reusing that route for
 * fullscreen Jelly makes an opaque CPU placeholder or the Deskbar hide the
 * GPU frame, leaving only intermittent flashes.  Render the already captured
 * GPU viewport as the final layer, without a CPU readback or GUI overlay.
 * Other GL applications continue through the normal layered compositor. */
static gui_window_t *gpu_native_saver_window(gui_desktop_t *desktop) {
    if (!desktop) return NULL;
    for (gui_window_t *w=desktop->first_window; w; w=w->next)
        if (w->native_gpu_saver && w->visible && w->gpu_view_visible &&
            w->gpu_view_surface) return w;
    return NULL;
}

static bool gpu_present_native_saver(gui_desktop_t *desktop) {
    gui_window_t *window=gpu_native_saver_window(desktop);
    gpu_window_surface_t *slot=window?gpu_find_window_slot(window):NULL;
    if (!window || !slot || slot->window!=window || !slot->viewport ||
        !window->gpu_view_width || !window->gpu_view_height) return false;
    gfx_rect_t full={0,0,g_gpu.width,g_gpu.height};
    gfx_rect_t source={0,0,window->gpu_view_width,window->gpu_view_height};
    gfx3d_transform2d_t transform={
        (float)g_gpu.width/window->gpu_view_width,0.0f,0.0f,
        0.0f,(float)g_gpu.height/window->gpu_view_height,0.0f};
    uint32_t fence=0U;
    if (!gfx3d_begin(g_gpu.target,0xFF000000U,0.0f,GFX3D_DRAW_CLEAR_COLOR) ||
        !gpu_composite(slot->viewport,g_gpu.target,source,transform,full,
                       255U,0xFFFFFFFFU,GFX3D_FILTER_LINEAR,NULL) ||
        !gfx3d_end(g_gpu.target,&fence) ||
        !gfx3d_surface_present(g_gpu.target,&full,&fence)) return false;
    g_gpu.scene_valid=true;
    g_gpu.frame_active=false;
    static bool reported;
    if (!reported) {
        kprintf("[VISION:SAVER:GPU] exclusive viewport %ux%u -> %ux%u\n",
            window->gpu_view_width,window->gpu_view_height,g_gpu.width,g_gpu.height);
        reported=true;
    }
    return true;
}

/* Unlike an ordinary GPU window, a screensaver is the only visible scene.
 * Called before the CPU compositor can schedule a conflicting 2D present.
 * Keep the old scanout when a GPU copy is not yet available: uploading a grey
 * placeholder would permanently replace the active VirGL scanout resource. */
bool gui_gpu_compositor_saver_active(const gui_desktop_t *desktop) {
    return gpu_native_saver_window((gui_desktop_t *)desktop) != NULL;
}

bool gui_gpu_compositor_present_saver(gui_desktop_t *desktop) {
    static uint32_t failed,delivered;
    if (!desktop || !gui_gpu_compositor_saver_active(desktop)) return false;
    bool ok=g_gpu.ready && gpu_present_native_saver(desktop);
    if(ok) {
        if(++delivered==1U || delivered%600U==0U)
            kprintf("[VISION:SAVER:GPU] v4 presented=%u exclusive=1\n",delivered);
    } else if(++failed==1U || failed%120U==0U)
        kprintf("[VISION:SAVER:GPU] present unavailable ready=%u active=%u scene=%u count=%u\n",
            g_gpu.ready,g_gpu.frame_active,g_gpu.scene_valid,failed);
    return ok;
}

static bool gpu_present_layer(gui_desktop_t *desktop,bool overlay,gfx_rect_t clip) {
    if(g_gpu.stream_layers)return gpu_present_cpu_tiles(desktop,overlay,clip);
    gfx3d_transform2d_t transform={1.0f,0.0f,(float)clip.x,0.0f,1.0f,(float)clip.y};
    return gpu_composite(overlay?g_gpu.overlay:g_gpu.background,g_gpu.target,
        clip,transform,clip,255U,0xFFFFFFFFU,GFX3D_FILTER_NEAREST,NULL);
}

static bool gpu_present_scene(gui_desktop_t *desktop,
                                const gui_surface_t *final_surface,
                                bool draw_cursor) {
    gfx_rect_t full;
    gfx3d_transform2d_t identity = {1.0f, 0.0f, 0.0f,
                                  0.0f, 1.0f, 0.0f};
    uint32_t fence = 0U;
    if (!g_gpu.frame_active || !desktop || !final_surface ||
        !gui_gpu_compositor_needed(desktop)) return false;
    if (gpu_native_saver_window(desktop))
        return gpu_present_native_saver(desktop);
    gpu_include_cursor_damage(desktop,draw_cursor,false);
    if (!gpu_build_overlay(final_surface)) return false;
    full = g_gpu.ordinary?g_gpu.present_clip:(gfx_rect_t){0, 0, g_gpu.width, g_gpu.height};
    if (!gfx3d_begin(g_gpu.target, 0xFF000000U, 0.0f,
                     g_gpu.ordinary?0U:GFX3D_DRAW_CLEAR_COLOR) ||
        !gpu_present_layer(desktop,false,full))
        return false;

    for (gui_window_t *window = desktop->first_window;
         window; window = window->next) {
        gpu_window_surface_t *slot = gpu_find_window_slot(window);
        gfx3d_transform2d_t transform = identity;
        gfx_rect_t source;
        if (!slot || slot->window != window || !slot->seen ||
            (!slot->surface && !slot->tiled) || !window->visible) continue;
        source = (gfx_rect_t){0, 0, slot->width, slot->height};
        transform.tx = (float)window->bounds.x;
        transform.ty = (float)window->bounds.y;
        if (!(slot->tiled?gpu_present_window_tiles(window,slot):
              gpu_composite(slot->surface, g_gpu.target, source, transform,
                           full, 255U, 0xFFFFFFFFU,
                           GFX3D_FILTER_NEAREST, NULL)) ||
            (!g_gpu.ordinary && !gpu_draw_window_title(window))) return false;

        /* The 3D viewport is a separate GPU layer. It is inserted after the
         * window's software client and before later windows, preserving the
         * normal z-order without ever reading its pixels back to the CPU. */
        if (window->gpu_view_visible && slot->viewport) {
            gfx_rect_t viewport_source = {0, 0,
                window->gpu_view_width, window->gpu_view_height};
            gfx_rect_t viewport_clip;
            gfx3d_transform2d_t viewport_transform = identity;
            gui_rect_t clipped;
            gui_rect_t gpu_rect = window->gpu_view_rect;
            if (gui_rect_intersect(window->bounds, gpu_rect, &clipped) &&
                gui_rect_intersect(clipped,
                    (gui_rect_t){0, 0, g_gpu.width, g_gpu.height}, &clipped)) {
                viewport_clip = (gfx_rect_t){clipped.x, clipped.y,
                                             clipped.w, clipped.h};
                viewport_transform.tx = (float)gpu_rect.x;
                viewport_transform.ty = (float)gpu_rect.y;
                viewport_transform.m00 = (float)gpu_rect.w /
                                         window->gpu_view_width;
                viewport_transform.m11 = (float)gpu_rect.h /
                                         window->gpu_view_height;
                if (!gpu_composite(slot->viewport, g_gpu.target,
                                   viewport_source, viewport_transform,
                                   viewport_clip, 255U, 0xFFFFFFFFU,
                                   slot->video_viewport?GFX3D_FILTER_NEAREST:GFX3D_FILTER_LINEAR, NULL)) return false;
            }
        }
    }
    if (!gpu_present_layer(desktop,true,full) ||
        (draw_cursor && !gpu_draw_cursor(desktop, full)) ||
        !gfx3d_end(g_gpu.target, &fence) ||
        !gfx3d_surface_present(g_gpu.target, &full, &fence)) return false;
    /* BLESKERNOS_SVGA3D_PIPELINE_V6: PRESENT is ordered with following
     * SVGA3D commands on the same FIFO. Waiting here stalls the GUI thread
     * and makes the mouse lag behind a busy game. CPU readback/upload paths
     * retain their own synchronization. */
    g_gpu.scene_valid = true;

    for (uint32_t i = 0U; i < GPU_COMP_MAX_WINDOWS; i++) {
        if (g_gpu.windows[i].window && !g_gpu.windows[i].seen) {
            gpu_destroy_handle(&g_gpu.windows[i].surface);
            gpu_destroy_handle(&g_gpu.windows[i].viewport);
            gpu_destroy_handle(&g_gpu.windows[i].video);
            gpu_free_window_cache(&g_gpu.windows[i]);
            g_gpu.windows[i].viewport_width = 0U;
            g_gpu.windows[i].viewport_height = 0U;
            g_gpu.windows[i].window = NULL;
            g_gpu.windows[i].width = 0U;
            g_gpu.windows[i].height = 0U;
        }
    }
    g_gpu.frame_active = false;
    return true;
}

bool gui_gpu_compositor_present(gui_desktop_t *desktop,const gui_surface_t *surface,bool draw_cursor) {
    bool ordinary=g_gpu.ordinary;
    bool ok=gpu_present_scene(desktop,surface,draw_cursor);
    if(!ok && ordinary && g_gpu.ready) {
        if(g_gpu.target)(void)gfx3d_end(g_gpu.target,NULL);
        gpu_release_resources();g_gpu.retry_after=bk_sys_uptime_ms()+2000U;
    }
    if(ok && ordinary) {
        static uint32_t frames;
        if(++frames==1U || frames%600U==0U)
            kprintf("[GUI:GPU:UI] frames=%u cache_hits=%u window_uploads=%u window_upload_bytes=%u cache_ram=%u background_pixels=%u window_pixels=%u resident_tiles=%u tile_uploads=%u tile_hits=%u\n",
                frames,g_gpu.cache_hits,g_gpu.uploads,g_gpu.upload_bytes,g_gpu.cache_bytes,
                g_gpu.background_pixels_updated,g_gpu.window_pixels_examined,
                g_gpu.resident_tiles,g_gpu.tile_uploads,g_gpu.tile_hits);
    }
    return ok;
}

bool gui_gpu_compositor_present_cached(gui_desktop_t *desktop,
                                       bool draw_cursor) {
    gfx_rect_t full;
    gfx3d_transform2d_t identity = {1.0f, 0.0f, 0.0f,
                                   0.0f, 1.0f, 0.0f};
    uint32_t fence = 0U;

    /* Fast path for a new frame inside an already-attached GPU viewport.
     * Background, CPU window surfaces and overlay are unchanged; only the
     * contents of the application's render target changed.  Reusing those
     * cached layers avoids repainting/uploading the whole 1024x768 desktop
     * for every game frame. */
    if (!desktop || !gui_gpu_compositor_needed(desktop) ||
        !g_gpu.ready || !g_gpu.scene_valid || g_gpu.frame_active) return false;
    if (gpu_native_saver_window(desktop))
        return gpu_present_native_saver(desktop);
    gpu_include_cursor_damage(desktop,draw_cursor,true);
    full = g_gpu.ordinary?g_gpu.present_clip:(gfx_rect_t){0, 0, g_gpu.width, g_gpu.height};
    if (!gfx3d_begin(g_gpu.target, 0xFF000000U, 0.0f,
                     g_gpu.ordinary?0U:GFX3D_DRAW_CLEAR_COLOR) ||
        !gpu_present_layer(desktop,false,full))
        return false;

    for (gui_window_t *window = desktop->first_window;
         window; window = window->next) {
        gpu_window_surface_t *slot = gpu_find_window_slot(window);
        gfx3d_transform2d_t transform = identity;
        gfx_rect_t source;
        if (!slot || slot->window != window || (!slot->surface && !slot->tiled) ||
            !window->visible) continue;
        source = (gfx_rect_t){0, 0, slot->width, slot->height};
        transform.tx = (float)window->bounds.x;
        transform.ty = (float)window->bounds.y;
        /* The captured window already contains its title. Focus/title
         * changes recapture that layer; ordinary frames need no glyph draws. */
        if (!(slot->tiled?gpu_present_window_tiles(window,slot):
              gpu_composite(slot->surface, g_gpu.target, source, transform,
                           full, 255U, 0xFFFFFFFFU,
                           GFX3D_FILTER_NEAREST, NULL))) return false;

        if (window->gpu_view_visible && slot->viewport) {
            gfx_rect_t viewport_source = {0, 0,
                window->gpu_view_width, window->gpu_view_height};
            gfx_rect_t viewport_clip;
            gfx3d_transform2d_t viewport_transform = identity;
            gui_rect_t clipped;
            gui_rect_t gpu_rect = window->gpu_view_rect;
            if (gui_rect_intersect(window->bounds, gpu_rect, &clipped) &&
                gui_rect_intersect(clipped,
                    (gui_rect_t){0, 0, g_gpu.width, g_gpu.height}, &clipped)) {
                viewport_clip = (gfx_rect_t){clipped.x, clipped.y,
                                             clipped.w, clipped.h};
                viewport_transform.tx = (float)gpu_rect.x;
                viewport_transform.ty = (float)gpu_rect.y;
                viewport_transform.m00 = (float)gpu_rect.w /
                                         window->gpu_view_width;
                viewport_transform.m11 = (float)gpu_rect.h /
                                         window->gpu_view_height;
                if (!gpu_composite(slot->viewport, g_gpu.target,
                                   viewport_source, viewport_transform,
                                   viewport_clip, 255U, 0xFFFFFFFFU,
                                   slot->video_viewport?GFX3D_FILTER_NEAREST:GFX3D_FILTER_LINEAR, NULL)) return false;
            }
        }
    }

    if (!gpu_present_layer(desktop,true,full) ||
        (draw_cursor && !gpu_draw_cursor(desktop, full)) ||
        !gfx3d_end(g_gpu.target, &fence) ||
        !gfx3d_surface_present(g_gpu.target, &full, &fence)) return false;
    /* BLESKERNOS_SVGA3D_PIPELINE_V6: keep cached presentation async. */
    return true;
}

void gui_gpu_compositor_shutdown(void) {
    gpu_release_resources();
}
