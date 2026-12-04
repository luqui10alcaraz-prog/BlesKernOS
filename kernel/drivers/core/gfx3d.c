#include "../../include/perfmon.h"
#include "../../include/gfx3d_driver.h"
#include "../../include/memory.h"
#include "../../include/task.h"
#include "../../include/klock.h"
#include "../../include/native_memory.h"

extern uint32_t gui_vision_owner_pid(void);
#define GFX3D_MAX_DRIVERS 4U

static const gfx3d_driver_ops_t *g_drivers[GFX3D_MAX_DRIVERS];
static uint32_t g_driver_count;
static const gfx3d_driver_ops_t *g_active;
static gfx3d_info_t g_info;
static kmutex_t g_gfx3d_call_lock = KMUTEX_INITIALIZER;
/* Bounded ownership records survive a graphical server crash. Entries are
 * committed while the driver call lock is held and drained by the reaper. */
#define GFX3D_OWNED_SURFACES 256U
static struct {gfx3d_surface_handle_t handle;uint32_t pid;uint16_t width,height;gfx3d_format_t format;}
    g_owned_surfaces[GFX3D_OWNED_SURFACES];


/* Mode switches and 3D command submission share driver-owned surfaces. The
 * lock is local to GFX3D: filesystem, networking and CPU rendering continue
 * on other cores while one task submits or resets the device. */
static void gfx3d_call_lock(void) {
    kmutex_lock(&g_gfx3d_call_lock);
}

static void gfx3d_call_unlock(void) {
    kmutex_unlock(&g_gfx3d_call_lock);
}

static void gfx3d_check_optional_caps(const gfx3d_driver_ops_t *ops,gfx3d_info_t *info) {
    if(!GFX3D_OP_HAS(ops,draw_triangles_dual) || !ops->draw_triangles_dual)
        info->capabilities&=~(GFX3D_CAP_DUAL_TEXTURE_MODULATE|GFX3D_CAP_DUAL_TEXTURE_MIPMAPS);
    if(!(info->capabilities&GFX3D_CAP_DUAL_TEXTURE_MODULATE) || !(info->capabilities&GFX3D_CAP_TEXTURE_MIPMAPS))
        info->capabilities&=~GFX3D_CAP_DUAL_TEXTURE_MIPMAPS;
    if(!GFX3D_OP_HAS(ops,video_draw) || !ops->video_draw || !ops->video_upload)
        info->capabilities&=~GFX3D_CAP_PACKED_VIDEO;
}
static bool gfx3d_try_activate(void) {
    const gfx3d_driver_ops_t *best = NULL;
    gfx3d_info_t best_info;
    if (g_active) {
        gfx3d_info_t current;
        kmemset(&current, 0, sizeof(current));
        if (g_active->probe && g_active->probe(&current)) {
            gfx3d_check_optional_caps(g_active,&current);
            g_info = current;
            return true;
        }
        if (g_active->reset) g_active->reset();
        kmemset(g_owned_surfaces,0,sizeof(g_owned_surfaces));
        g_active = NULL;
        kmemset(&g_info, 0, sizeof(g_info));
    }
    for (uint32_t i = 0; i < g_driver_count; i++) {
        gfx3d_info_t candidate;
        const gfx3d_driver_ops_t *ops = g_drivers[i];
        kmemset(&candidate, 0, sizeof(candidate));
        if (!ops || !ops->probe || !ops->probe(&candidate)) continue;
        if (!best || ops->priority > best->priority) {
            best = ops;
            gfx3d_check_optional_caps(ops,&candidate);
            best_info = candidate;
        }
    }
    if (!best) return false;
    g_active = best;
    g_info = best_info;
    return true;
}

bool gfx3d_register_driver(const gfx3d_driver_ops_t *ops) {
    bool result = false;
    gfx3d_call_lock();
    if (!ops || ops->abi_version != BK_GFX3D_DRIVER_ABI_VERSION ||
        ops->descriptor_size < __builtin_offsetof(gfx3d_driver_ops_t, surface_upload_mip) || !ops->name ||
        !ops->probe || !ops->surface_create || !ops->surface_destroy ||
        !ops->surface_upload || !ops->surface_present ||
        !ops->draw_triangles || !ops->selftest ||
        g_driver_count >= GFX3D_MAX_DRIVERS) goto out;
    for (uint32_t i = 0; i < g_driver_count; i++)
        if (g_drivers[i] == ops) {
            result = true;
            goto out;
        }
    g_drivers[g_driver_count++] = ops;
    (void)gfx3d_try_activate();
    result = true;
out:
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_available(void) {
    bool result;
    gfx3d_call_lock();
    result = gfx3d_try_activate();
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_get_info(gfx3d_info_t *info) {
    bool result = false;
    gfx3d_call_lock();
    if (!gfx3d_try_activate()) {
        if (info) kmemset(info, 0, sizeof(*info));
        goto out;
    }
    if (info) *info = g_info;
    result = true;
out:
    gfx3d_call_unlock();
    return result;
}

const char *gfx3d_driver_name(void) {
    const char *name;
    gfx3d_call_lock();
    if (gfx3d_try_activate() && g_active && g_active->name)
        name = g_active->name;
    else
        name = g_driver_count && g_drivers[0] ? g_drivers[0]->name : "ninguno";
    gfx3d_call_unlock();
    return name;
}

uint32_t gfx3d_capabilities(void) {
    uint32_t capabilities;
    gfx3d_call_lock();
    capabilities = gfx3d_try_activate() ? g_info.capabilities : 0U;
    gfx3d_call_unlock();
    return capabilities;
}

bool gfx3d_surface_create(const gfx3d_surface_desc_t *desc,
                          gfx3d_surface_handle_t *handle_out) {
    bool result;
    if (handle_out) *handle_out = GFX3D_SURFACE_INVALID;
    gfx3d_call_lock();
    result = desc && handle_out && gfx3d_try_activate() &&
             ((desc->format!=GFX3D_FORMAT_YUY2 && desc->format!=GFX3D_FORMAT_UYVY) ||
              ((g_info.capabilities&GFX3D_CAP_PACKED_VIDEO) && desc->width && desc->height &&
               desc->width<=2048U && desc->height<=2048U &&
               desc->flags==(GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC))) &&
             (!(desc->flags & (15U << 8U)) ||
              ((g_info.capabilities & GFX3D_CAP_TEXTURE_MIPMAPS) &&
               GFX3D_OP_HAS(g_active,surface_upload_mip) &&
               g_active->surface_upload_mip)) &&
             g_active->surface_create(desc, handle_out);
    if (result && task_current_process_id()) {
        uint32_t slot;
        for(slot=0;slot<GFX3D_OWNED_SURFACES;slot++)
            if(!g_owned_surfaces[slot].handle)break;
        if(slot==GFX3D_OWNED_SURFACES) {
            (void)g_active->surface_destroy(*handle_out);
            *handle_out=GFX3D_SURFACE_INVALID;result=false;
        } else {
            g_owned_surfaces[slot].handle=*handle_out;
            g_owned_surfaces[slot].pid=task_current_process_id();
            g_owned_surfaces[slot].width=desc->width;g_owned_surfaces[slot].height=desc->height;
            g_owned_surfaces[slot].format=desc->format;
        }
    }
    gfx3d_call_unlock();
    return result;
}

/* Caller holds GFX3D lock. Compute exactly the span touched by a packed
 * upload from the registered visible dimensions, not the caller capacity.
 * Bound even a deliberately excessive row stride to 8 MiB. */
static uint32_t gfx3d_video_owned_span(uint32_t h,uint32_t pid,uint32_t pitch,uint32_t capacity) {
    for(uint32_t i=0;i<GFX3D_OWNED_SURFACES;i++) {
        if(g_owned_surfaces[i].handle!=h || g_owned_surfaces[i].pid!=pid ||
           (g_owned_surfaces[i].format!=GFX3D_FORMAT_YUY2 &&
            g_owned_surfaces[i].format!=GFX3D_FORMAT_UYVY))continue;
        uint32_t w=g_owned_surfaces[i].width,ht=g_owned_surfaces[i].height;
        if(!w || !ht || w>2048U || ht>2048U)return 0;
        uint32_t sw=2U,sh=1U;
        while(sw<w)sw*=2U;
        while(sh<ht)sh*=2U;
        if(pitch<sw*2U)return 0;
        uint64_t span=(uint64_t)(sh-1U)*pitch+sw*2U;
        return span<=capacity && span<=8U*1024U*1024U?(uint32_t)span:0U;
    }
    return 0;
}
bool gfx3d_video_upload(gfx3d_surface_handle_t handle,const void *data,uint32_t pitch,uint32_t capacity) {
    uint64_t started=perfmon_scope_begin();
    bool ok=false;
    uint32_t pid=task_current_process_id(),span=0;
    bool user=task_current_is_user();
    void *token=NULL;
    if(!handle || !data || !pitch || !capacity)goto done;
    gfx3d_call_lock();
    if(!gfx3d_try_activate() || !(g_info.capabilities&GFX3D_CAP_PACKED_VIDEO)){
        gfx3d_call_unlock();goto done;
    }
    if(!user) {
        ok=g_active->video_upload(handle,data,pitch,capacity);
        gfx3d_call_unlock();goto done;
    }
    if(pid)span=gfx3d_video_owned_span(handle,pid,pitch,capacity);
    gfx3d_call_unlock();
    /* Fault in / pin pages without the driver mutex. On return, revalidate
     * capability, handle owner, format and span under the same lock as draw. */
    if(!span || !native_read_span_pin(pid,data,span,&token))goto done;
    gfx3d_call_lock();
    if(gfx3d_try_activate() && (g_info.capabilities&GFX3D_CAP_PACKED_VIDEO) &&
       gfx3d_video_owned_span(handle,pid,pitch,capacity)==span)
        ok=g_active->video_upload(handle,data,pitch,span);
    gfx3d_call_unlock();
    native_read_span_unpin(pid,data,span,token);
done:
    perfmon_scope_end(PERF_SCOPE_3D_UPLOAD,started);return ok;
}
bool gfx3d_video_draw(gfx3d_surface_handle_t source,gfx3d_surface_handle_t target,
                      const gfx_rect_t *destination,const gfx_rect_t *clip,uint32_t *fence) {
    if(fence)*fence=0;
    gfx3d_call_lock();
    bool ok=source && target && source!=target && destination && clip &&
        destination->w>0 && destination->h>0 && clip->w>0 && clip->h>0 &&
        gfx3d_try_activate() && (g_info.capabilities&GFX3D_CAP_PACKED_VIDEO) &&
        g_active->video_draw(source,target,destination,clip,fence);
    gfx3d_call_unlock();return ok;
}
bool gfx3d_video_draw_owned(gfx3d_surface_handle_t source,uint32_t owner,
                            uint32_t width,uint32_t height,gfx3d_surface_handle_t target,
                            const gfx_rect_t *destination,const gfx_rect_t *clip) {
    bool ok=false;
    gfx3d_call_lock();
    if(task_current_process_id() && task_current_process_id()==gui_vision_owner_pid() &&
       source && target && source!=target && owner && width && height && destination && clip &&
       destination->w>0 && destination->h>0 && clip->w>0 && clip->h>0 &&
       gfx3d_try_activate() && (g_info.capabilities&GFX3D_CAP_PACKED_VIDEO)) {
        for(uint32_t i=0;i<GFX3D_OWNED_SURFACES;i++) {
            if(g_owned_surfaces[i].handle!=source || g_owned_surfaces[i].pid!=owner ||
               g_owned_surfaces[i].width!=width || g_owned_surfaces[i].height!=height ||
               (g_owned_surfaces[i].format!=GFX3D_FORMAT_YUY2 &&
                g_owned_surfaces[i].format!=GFX3D_FORMAT_UYVY))continue;
            ok=g_active->video_draw(source,target,destination,clip,NULL);
            break;
        }
    }
    gfx3d_call_unlock();return ok;
}
bool gfx3d_surface_destroy(gfx3d_surface_handle_t handle) {
    bool result;
    gfx3d_call_lock();
    result = handle && gfx3d_try_activate() &&
             g_active->surface_destroy(handle);
    if(result)for(uint32_t i=0;i<GFX3D_OWNED_SURFACES;i++)
        if(g_owned_surfaces[i].handle==handle)g_owned_surfaces[i].handle=0U;
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_surface_upload(gfx3d_surface_handle_t handle,
                          const uint32_t *pixels, uint32_t source_pitch,
                          const gfx_rect_t *rect) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    gfx3d_call_lock();
    result = handle && pixels && gfx3d_try_activate() &&
             g_active->surface_upload(handle, pixels, source_pitch, rect);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_UPLOAD, started);
    return result;
}

bool gfx3d_surface_upload_region(gfx3d_surface_handle_t handle,
                                 const uint32_t *pixels,
                                 uint32_t source_pitch,
                                 uint32_t destination_x,
                                 uint32_t destination_y,
                                 uint32_t width, uint32_t height) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    gfx_rect_t destination;
    gfx3d_call_lock();
    if (!handle || !pixels || !source_pitch || !width || !height ||
        !gfx3d_try_activate()) {
        result = false;
    } else if (g_active->surface_upload_region) {
        result = g_active->surface_upload_region(handle, pixels, source_pitch,
            destination_x, destination_y, width, height);
    } else if (destination_x == 0U && destination_y == 0U &&
               g_active->surface_upload) {
        destination = (gfx_rect_t){0, 0, (int32_t)width, (int32_t)height};
        result = g_active->surface_upload(handle, pixels, source_pitch,
                                           &destination);
    } else {
        result = false;
    }
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_UPLOAD, started);
    return result;
}

bool gfx3d_surface_download(gfx3d_surface_handle_t handle,
                            uint32_t *pixels, uint32_t destination_pitch,
                            const gfx_rect_t *rect) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    gfx3d_call_lock();
    result = handle && pixels && gfx3d_try_activate() &&
             g_active->surface_download &&
             g_active->surface_download(handle, pixels, destination_pitch,
                                        rect);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_READBACK, started);
    return result;
}

bool gfx3d_surface_clear(gfx3d_surface_handle_t handle, uint32_t color,
                         uint32_t *fence_out) {
    bool result;
    if (fence_out) *fence_out = 0U;
    gfx3d_call_lock();
    result = handle && gfx3d_try_activate() && g_active->surface_clear &&
             g_active->surface_clear(handle, color, fence_out);
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_surface_composite(gfx3d_surface_handle_t source,
                             gfx3d_surface_handle_t destination,
                             const gfx3d_composite_t *operation,
                             uint32_t *fence_out) {
    bool result;
    if (fence_out) *fence_out = 0U;
    gfx3d_call_lock();
    result = source && destination && operation && gfx3d_try_activate() &&
             g_active->surface_composite &&
             g_active->surface_composite(source, destination, operation,
                                         fence_out);
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_surface_present(gfx3d_surface_handle_t handle,
                           const gfx_rect_t *rect, uint32_t *fence_out) {
    bool result;
    if (fence_out) *fence_out = 0U;
    gfx3d_call_lock();
    result = handle && gfx3d_try_activate() &&
             g_active->surface_present(handle, rect, fence_out);
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_depth_upload(gfx3d_surface_handle_t target,
                        const uint16_t *depth, uint32_t source_pitch,
                        const gfx_rect_t *rect) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    gfx3d_call_lock();
    result = target && depth && source_pitch && gfx3d_try_activate() &&
             g_active->depth_upload &&
             g_active->depth_upload(target, depth, source_pitch, rect);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_UPLOAD, started);
    return result;
}

bool gfx3d_depth_download(gfx3d_surface_handle_t target,
                          uint16_t *depth, uint32_t destination_pitch,
                          const gfx_rect_t *rect) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    gfx3d_call_lock();
    result = target && depth && destination_pitch && gfx3d_try_activate() &&
             g_active->depth_download &&
             g_active->depth_download(target, depth, destination_pitch, rect);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_READBACK, started);
    return result;
}

bool gfx3d_begin(gfx3d_surface_handle_t target, uint32_t clear_color,
                 float clear_depth, uint32_t flags) {
    bool result;
    gfx3d_call_lock();
    result = target && gfx3d_try_activate() && g_active->begin &&
             g_active->begin(target, clear_color, clear_depth, flags);
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_surface_upload_mip(gfx3d_surface_handle_t handle, uint32_t level,
                              const uint32_t *pixels, uint32_t source_pitch) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    gfx3d_call_lock();
    result = handle && pixels && source_pitch && gfx3d_try_activate() &&
        (g_info.capabilities & GFX3D_CAP_TEXTURE_MIPMAPS) &&
        GFX3D_OP_HAS(g_active,surface_upload_mip) &&
        g_active->surface_upload_mip &&
        g_active->surface_upload_mip(handle, level, pixels, source_pitch);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_UPLOAD, started);
    return result;
}

bool gfx3d_draw_triangles(gfx3d_surface_handle_t target,
                          gfx3d_surface_handle_t texture,
                          const gfx3d_vertex_t *vertices,
                          uint32_t vertex_count, uint32_t flags,
                          uint32_t *fence_out) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    if (fence_out) *fence_out = 0U;
    gfx3d_call_lock();
    result = target && vertices && vertex_count >= 3U &&
             gfx3d_try_activate() &&
             g_active->draw_triangles(target, texture, vertices, vertex_count,
                                      flags, fence_out);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_DRAW, started);
    return result;
}

bool gfx3d_draw_triangles_dual(gfx3d_surface_handle_t target,
                               gfx3d_surface_handle_t texture0,
                               gfx3d_surface_handle_t texture1,
                               const gfx3d_vertex2_t *vertices,
                               uint32_t vertex_count, uint32_t flags,
                               uint32_t flags2, uint32_t *fence_out) {
    uint64_t started=perfmon_scope_begin();
    bool result;
    if(fence_out)*fence_out=0U;
    gfx3d_call_lock();
    result=target && texture0 && texture1 && target!=texture0 && target!=texture1 &&
        vertices && vertex_count>=3U && vertex_count<=65535U && !(vertex_count%3U) &&
        gfx3d_try_activate() && (g_info.capabilities&GFX3D_CAP_DUAL_TEXTURE_MODULATE) &&
        (!((flags|flags2)&GFX3D_DRAW_MIPMAP_NEAREST) || (g_info.capabilities&GFX3D_CAP_DUAL_TEXTURE_MIPMAPS)) &&
        GFX3D_OP_HAS(g_active,draw_triangles_dual) && g_active->draw_triangles_dual &&
        g_active->draw_triangles_dual(target,texture0,texture1,vertices,vertex_count,
                                      flags,flags2,fence_out);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_DRAW,started);
    return result;
}

bool gfx3d_end(gfx3d_surface_handle_t target, uint32_t *fence_out) {
    uint64_t started = perfmon_scope_begin();
    bool result;
    if (fence_out) *fence_out = 0U;
    gfx3d_call_lock();
    result = target && gfx3d_try_activate() && g_active->end &&
             g_active->end(target, fence_out);
    gfx3d_call_unlock();
    perfmon_scope_end(PERF_SCOPE_3D_END, started);
    return result;
}

bool gfx3d_wait_fence(uint32_t fence) {
    bool result;
    gfx3d_call_lock();
    result = !fence || (gfx3d_try_activate() && g_active->wait_fence &&
                        g_active->wait_fence(fence));
    gfx3d_call_unlock();
    return result;
}

bool gfx3d_selftest(uint32_t *fence_out) {
    bool result;
    if (fence_out) *fence_out = 0U;
    gfx3d_call_lock();
    result = gfx3d_try_activate() && g_active->selftest(fence_out);
    gfx3d_call_unlock();
    return result;
}

void gfx3d_reset(void) {
    gfx3d_call_lock();
    if (g_active && g_active->reset) g_active->reset();
    g_active = NULL;
    kmemset(g_owned_surfaces,0,sizeof(g_owned_surfaces));
    kmemset(&g_info, 0, sizeof(g_info));
    gfx3d_call_unlock();
}

bool gfx3d_virgl(bles_virgl_t *request, void *data) {
    bool result;
    gfx3d_call_lock();
    result = request && request->abi == BLES_VIRGL_ABI && gfx3d_try_activate()
        && GFX3D_OP_HAS(g_active,virgl) && g_active->virgl
        && g_active->virgl(request, data);
    gfx3d_call_unlock();
    return result;
}

void gfx3d_process_cleanup(uint32_t pid) {
    if(!pid)return;
    gfx3d_call_lock();
    for(uint32_t i=0;i<GFX3D_OWNED_SURFACES;i++) {
        if(g_owned_surfaces[i].handle && g_owned_surfaces[i].pid==pid) {
            if(g_active && g_active->surface_destroy)
                (void)g_active->surface_destroy(g_owned_surfaces[i].handle);
            g_owned_surfaces[i].handle=0U;
        }
    }
    gfx3d_call_unlock();
}
