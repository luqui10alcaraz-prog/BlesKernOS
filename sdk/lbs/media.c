#include <bleskernos_media_lbs.h>
#include "../../libs/native/media/video.h"
#include "../../libs/native/media/render.h"
#include <string.h>
#include "resources.h"
/* Native graphics imports use the same fixed layout as Mesa's bridge. */
typedef struct {uint16_t width,height;uint32_t format,flags;} media_gpu_desc;
#define MEDIA_GPU_PACKED_VIDEO (1U<<27)
extern uint32_t gfx3d_capabilities(void);
extern bool gfx3d_surface_create(const media_gpu_desc *,uint32_t *);
extern bool gfx3d_surface_destroy(uint32_t);
extern bool gfx3d_video_upload(uint32_t,const void *,uint32_t,uint32_t);
struct bk_media_video {
    vv_video_t video;
    uint32_t chunk, offset;
    uint8_t *packed;
    uint32_t packed_capacity,gpu_source;
};
const char *bk_media_formats(void) {
    return "BMP PNG JPEG SVG GIF BKV1 BKV2 AVI(DIB/MJPEG/PCM) MPEG1/MP2";
}
bk_media_video_t *bk_media_video_open(const void *data, uint32_t size) {
    bk_media_video_t *v;
    if (!data || !size)
        return 0;
    v = bk_sys_alloc(sizeof(*v));
    if (!v)
        return 0;
    memset(v, 0, sizeof(*v));
    if (!vv_open(&v->video, data, size)) {
        vv_close(&v->video);
        bk_sys_free(v);
        return 0;
    }
    bk_lbs_resource_acquire();
    return v;
}
void bk_media_video_close(bk_media_video_t *v) {
    if (v) {
        bk_media_video_gpu_release(v);
        vv_close(&v->video);
        bk_sys_free(v);
        bk_lbs_resource_release();
    }
}
int bk_media_video_frame(bk_media_video_t *v, uint32_t frame, bk_gui_image_t *out) {
    const bk_gui_image_t *image;
    if (!v || !out)
        return BK_LBS_INVALID;
    if (!vv_prepare_frame(&v->video, frame))
        return -5;
    image = vv_frame_image(&v->video);
    if (!image)
        return BK_LBS_UNSUPPORTED;
    *out = *image;
    return 0;
}
uint32_t bk_media_video_frames(bk_media_video_t *v) {
    return v ? v->video.frame_count : 0;
}
uint32_t bk_media_audio_read(bk_media_video_t *v, uint8_t *out, uint32_t n) {
    return v && out ? vv_audio_decode_u8_mono(&v->video, &v->chunk, &v->offset, out, n) : 0;
}
uint32_t bk_media_audio_rate(bk_media_video_t *v) {
    return v ? vv_audio_sample_rate(&v->video) : 0;
}

bk_media_video_t *bk_media_video_open_path(const char *path, uint32_t size, uint32_t format) {
    if (!path || !*path || (format != BK_MEDIA_AVI && format != BK_MEDIA_MPEG1)) { bk_sys_log("[MEDIA] invalid stream arguments\n"); return 0; }
    bk_media_video_t *v = bk_sys_alloc(sizeof(*v));
    if (!v) { bk_sys_log("[MEDIA] stream allocation failed\n"); return 0; }
    memset(v, 0, sizeof(*v));
    bool ok = format == BK_MEDIA_AVI ? vv_open_avi_stream(&v->video, path, size)
                                    : vv_open_mpeg_stream(&v->video, path, size);
    if (!ok) { vv_close(&v->video); bk_sys_free(v); return 0; }
    bk_lbs_resource_acquire();
    return v;
}
int bk_media_video_info(bk_media_video_t *v, bk_media_video_info_t *out) {
    if (!v || !out || out->size < sizeof(*out)) return BK_LBS_INVALID;
    bk_media_video_info_t info = {sizeof(info), v->video.width, v->video.height,
        v->video.frame_count, v->video.fps_num, v->video.fps_den, v->video.format,
        v->video.loop_default, vv_total_duration_ms(&v->video),
        vv_audio_available(&v->video), vv_audio_sample_rate(&v->video)};
    *out = info;
    return 0;
}
bool bk_media_video_prepare(bk_media_video_t *v, uint32_t frame) {
    return v && vv_prepare_frame(&v->video, frame);
}
void bk_media_video_invalidate(bk_media_video_t *v) {
    if (v) { v->video.frame_prepared = false; v->video.frame_image_valid = false; }
}
uint32_t bk_media_video_frame_duration(bk_media_video_t *v, uint32_t frame) {
    return v ? vv_frame_duration_ms(&v->video, frame) : 0;
}
uint32_t bk_media_video_frame_time(bk_media_video_t *v, uint32_t frame) {
    return v ? vv_frame_time_ms(&v->video, frame) : 0;
}
const char *bk_media_video_format_name(bk_media_video_t *v) {
    return v ? vv_format_name(&v->video) : "";
}
const char *bk_media_quality_name(bk_media_quality_t q) { return vr_quality_name(q); }
bool bk_media_video_gpu_supported(void) {
    return (gfx3d_capabilities()&MEDIA_GPU_PACKED_VIDEO)!=0U && bk_gui_gpu_viewport_supported();
}
void bk_media_video_gpu_release(bk_media_video_t *v) {
    if(!v)return;
    if(v->gpu_source){(void)gfx3d_surface_destroy(v->gpu_source);v->gpu_source=0;}
    if(v->packed){bk_sys_free(v->packed);v->packed=0;}
    v->packed_capacity=0;
}
bool bk_media_video_publish_gpu(bk_media_video_t *v,bk_gui_window_t *window,bk_gui_rect_t target) {
    vv_yuy2_layout_t l;
    if(!v || !window || target.w<=0 || target.h<=0 || !bk_media_video_gpu_supported() ||
       !vv_mpeg_yuy2_layout(&v->video,true,&l) || l.width>2048U || l.height>2048U)return false;
    if(!v->packed || v->packed_capacity<l.bytes) {
        uint8_t *p=bk_sys_alloc(l.bytes);
        if(!p)goto failed;
        if(v->packed)bk_sys_free(v->packed);
        v->packed=p;v->packed_capacity=l.bytes;
    }
    if(!vv_mpeg_pack_yuy2(&v->video,true,v->packed,v->packed_capacity))goto failed;
    if(!v->gpu_source) {
        media_gpu_desc desc={(uint16_t)l.width,(uint16_t)l.height,4U,6U}; /* YUY2, TEXTURE|DYNAMIC */
        if(!gfx3d_surface_create(&desc,&v->gpu_source))goto failed;
    }
    if(!gfx3d_video_upload(v->gpu_source,v->packed,l.pitch,l.bytes) ||
       !bk_gui_window_set_video_viewport(window,v->gpu_source,(uint16_t)l.width,(uint16_t)l.height,target))goto failed;
    return true;
failed:
    bk_media_video_gpu_release(v);return false;
}
bool bk_media_video_draw(bk_gui_surface_t *surface, bk_media_video_t *v,
                        bk_gui_rect_t target, bk_media_quality_t quality,
                        bk_media_render_stats_t *stats) {
    return v && quality < BK_MEDIA_QUALITY_COUNT &&
           vr_draw_frame(surface, &v->video, target, quality, stats);
}
void bk_media_audio_seek(bk_media_video_t *v, uint32_t ms,
                        uint32_t *chunk, uint32_t *offset) {
    if (v && chunk && offset) vv_audio_seek_ms(&v->video, ms, chunk, offset);
}
uint32_t bk_media_audio_decode(bk_media_video_t *v, uint32_t *chunk,
                              uint32_t *offset, uint8_t *out, uint32_t capacity) {
    return v && chunk && offset && out ?
        vv_audio_decode_u8_mono(&v->video, chunk, offset, out, capacity) : 0;
}
