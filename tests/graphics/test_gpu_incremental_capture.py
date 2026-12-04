#!/usr/bin/env python3
"""Exercise production GPU capture with clipped damage and retained textures."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'gui/gpu_compositor.c').read_text()

def function(name):
    pos = source.index(name + '(')
    start = source.rfind('\n', 0, pos) + 1
    opening = source.index('{', pos)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'

types = source[source.index('typedef struct {'):source.index('static bool g_gpu_force_viewport;')]
code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define GPU_COMP_MAX_WINDOWS 12U
#define GPU_UI_CACHE_LIMIT (8U*1024U*1024U)
#define GPU_UI_WIDGET_LIMIT 64U
#define GPU_UI_TILE 128U
#define GPU_UI_RESIDENT_TILES 32U
#define GPU_UI_WINDOW_TILES 128U
#define GUI_CURSOR_WIDTH 32
#define GUI_CURSOR_HEIGHT 32
#define GFX3D_SURFACE_TEXTURE 1U
#define GFX3D_SURFACE_DYNAMIC 2U
#define GFX3D_SURFACE_WINDOW 4U
#define GFX3D_FORMAT_ARGB8888 1U
#define GFX3D_FILTER_NEAREST 0U
typedef uint32_t gfx3d_surface_handle_t;
typedef struct {float m00,m01,tx,m10,m11,ty;} gfx3d_transform2d_t;
typedef struct {int x,y,w,h;} gui_rect_t;
typedef gui_rect_t gfx_rect_t;
typedef struct widget {struct widget *next; uint32_t value;} gui_widget_t;
typedef struct {gui_rect_t bounds;bool visible;gui_widget_t *widgets;} gui_window_t;
typedef struct {uint32_t *pixels;uint16_t width,height;uint32_t pitch;gui_rect_t clip;} gui_surface_t;
typedef struct {bool dirty_valid;gui_rect_t dirty_rect;} gui_desktop_t;
#define kmalloc malloc
#define kfree free
#define kmemset memset
#define kmemcpy memcpy
static bool gui_rect_intersect(gui_rect_t a,gui_rect_t b,gui_rect_t *out) {
    int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y;
    int r=a.x+a.w<b.x+b.w?a.x+a.w:b.x+b.w;
    int d=a.y+a.h<b.y+b.h?a.y+a.h:b.y+b.h;
    if(r<=x || d<=y)return false;
    *out=(gui_rect_t){x,y,r-x,d-y};return true;
}
static bool gui_gpu_compositor_needed(gui_desktop_t *d){return d!=NULL;}
static bool gpu_prepare(uint16_t w,uint16_t h){return w && h;}
static bool gpu_ensure_buffer(uint32_t **p,uint32_t *capacity,uint32_t pixels) {
    if(*p && *capacity>=pixels)return true;
    *p=realloc(*p,pixels*4U);assert(*p);*capacity=pixels;return true;
}
#define W 96U
#define H 72U
#define WW 40U
#define WH 30U
static uint32_t texture[WW*WH],upload_pixels,uploads;
static uint32_t resident_background[W*H],resident_overlay[W*H],resident_upload_pixels;
static bool gpu_create_surface(uint16_t w,uint16_t h,uint32_t format,uint32_t flags,uint32_t *out) {
    (void)format;(void)flags;assert(w==WW && h==WH);*out=1;return true;
}
static void gpu_destroy_handle(uint32_t *h){*h=0;}
static bool gfx3d_surface_destroy(uint32_t h){assert(h);return true;}
static bool gfx3d_surface_upload(uint32_t h,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r) {
    if(h==2 || h==3) {
        uint32_t *out=h==2?resident_background:resident_overlay;
        for(int y=r->y;y<r->y+r->h;y++)memcpy(out+y*W+r->x,p+y*pitch+r->x,r->w*4U);
        resident_upload_pixels+=r->w*r->h;return true;
    }
    assert(h==1 && r->x>=0 && r->y>=0 && r->x+r->w<=(int)WW && r->y+r->h<=(int)WH);
    for(int y=r->y;y<r->y+r->h;y++)
        memcpy(texture+y*WW+r->x,p+y*pitch+r->x,r->w*4U);
    uploads++;upload_pixels+=r->w*r->h;return true;
}
static unsigned region_uploads;
static bool gfx3d_surface_upload_region(uint32_t h,const uint32_t *p,uint32_t pitch,
    uint32_t dx,uint32_t dy,uint32_t w,uint32_t height) {
    assert(h && !dx && !dy && w==WW && height==WH);
    for(uint32_t y=0;y<height;y++)memcpy(texture+y*WW,p+y*pitch,w*4U);
    region_uploads++;return true;
}
static bool gpu_composite(uint32_t src,uint32_t dst,gfx_rect_t rect,
    gfx3d_transform2d_t transform,gfx_rect_t clip,uint8_t opacity,uint32_t color,
    uint32_t filter,uint32_t *fence) {
    (void)dst;(void)transform;(void)filter;(void)fence;
    assert(src && rect.w>0 && rect.h>0 && clip.w>0 && clip.h>0 && opacity==255 && color==0xffffffffU);
    if(src==2 || src==3)assert(transform.tx==rect.x && transform.ty==rect.y);
    return true;
}
static bool gpu_present_cpu_tiles(gui_desktop_t *desktop,bool overlay) {
    (void)desktop;(void)overlay;assert(!"resident layers must not stream blocks");return false;
}
''' + types
for name in ('gpu_free_window_cache', 'gpu_find_window_slot',
             'gui_gpu_compositor_incremental', 'gui_gpu_compositor_set_damage',
             'gui_gpu_compositor_begin_frame', 'gui_gpu_compositor_capture_background',
             'gui_gpu_compositor_capture_window', 'gpu_present_window_tiles',
             'gpu_build_overlay', 'gpu_present_layer'):
    code += function(name)
code += r'''
int main(void) {
    uint32_t pixels[W*H],scene[W*H],background[W*H];
    for(uint32_t i=0;i<W*H;i++)pixels[i]=i,scene[i]=0,background[i]=0;
    gui_surface_t surface={pixels,W,H,W,{0,0,W,H}};
    gui_desktop_t desktop={0};
    gui_window_t window={{20,18,WW,WH},true,NULL};
    g_gpu.ready=true;g_gpu.ordinary=true;g_gpu.stream_layers=true;g_gpu.width=W;g_gpu.height=H;
    g_gpu.scene=scene;g_gpu.background_pixels=background;
    gui_gpu_compositor_set_damage((gui_rect_t){22,21,3,2});
    assert(g_gpu.present_clip.w==W && g_gpu.present_clip.h==H);
    gui_gpu_compositor_begin_frame(&desktop,&surface);
    gui_gpu_compositor_capture_background(&surface);
    gui_gpu_compositor_capture_window(&window,&surface);
    assert(g_gpu.windows[0].captured_full && upload_pixels==WW*WH);
    assert(g_gpu.windows[0].shadow[0]==(0xff000000U|pixels[18*W+20]));
    g_gpu.scene_valid=true;
    uint32_t bg_work=g_gpu.background_pixels_updated,win_work=g_gpu.window_pixels_examined;
    uint32_t old_scene[W*H],old_background[W*H],old_texture[WW*WH];
    memcpy(old_scene,scene,sizeof(scene));memcpy(old_background,background,sizeof(background));
    memcpy(old_texture,texture,sizeof(texture));
    /* Only six pixels change, while unrelated source pixels contain garbage.
     * Capturing outside the damage would corrupt the retained desktop/texture. */
    for(uint32_t i=0;i<W*H;i++)pixels[i]=0x00eeeeeeU;
    surface.clip=(gui_rect_t){22,21,3,2};
    gui_gpu_compositor_set_damage(surface.clip);
    gui_gpu_compositor_begin_frame(&desktop,&surface);
    assert(g_gpu.windows[0].seen); /* live window caches survive partial frames */
    assert(!memcmp(scene,old_scene,sizeof(scene))); /* no full-frame memset */
    gui_gpu_compositor_capture_background(&surface);
    gui_gpu_compositor_capture_window(&window,&surface);
    assert(g_gpu.background_pixels_updated-bg_work==6);
    assert(g_gpu.window_pixels_examined-win_work==6);
    assert(upload_pixels==WW*WH+6 && uploads==2);
    for(uint32_t y=0;y<H;y++)for(uint32_t x=0;x<W;x++) {
        bool changed=x>=22 && x<25 && y>=21 && y<23;
        assert(scene[y*W+x]==(changed?0xffeeeeeeU:old_scene[y*W+x]));
        assert(background[y*W+x]==(changed?0xffeeeeeeU:old_background[y*W+x]));
    }
    for(uint32_t y=0;y<WH;y++)for(uint32_t x=0;x<WW;x++) {
        bool changed=x>=2 && x<5 && y>=3 && y<5;
        assert(texture[y*WW+x]==(changed?0xffeeeeeeU:old_texture[y*WW+x]));
        assert(texture[y*WW+x]==g_gpu.windows[0].shadow[y*WW+x]);
    }
    gui_gpu_compositor_capture_window(&window,&surface);
    assert(uploads==2); /* unchanged clip never uploads */
    window.visible=false;
    gui_gpu_compositor_begin_frame(&desktop,&surface);
    assert(!g_gpu.windows[0].seen);
    window.visible=true;
    gpu_free_window_cache(&g_gpu.windows[0]);
    g_gpu.windows[0].surface=1;g_gpu.windows[0].window=&window;
    gui_gpu_compositor_begin_frame(&desktop,&surface);
    gui_gpu_compositor_capture_window(&window,&surface);
    assert(!g_gpu.windows[0].captured_full); /* partial initial capture cannot be reused */
    surface.clip=(gui_rect_t){0,0,W,H};
    gui_gpu_compositor_set_damage(surface.clip);
    gui_gpu_compositor_capture_window(&window,&surface);
    g_gpu.windows[0].tiled=true;
    assert(gpu_present_window_tiles(&window,&g_gpu.windows[0]));
    assert(region_uploads==1 && g_gpu.resident_tiles==1);
    assert(gpu_present_window_tiles(&window,&g_gpu.windows[0]));
    assert(region_uploads==1 && g_gpu.tile_hits==1);
    surface.clip=(gui_rect_t){22,21,3,2};
    pixels[21*W+22]=0x123456;
    gui_gpu_compositor_capture_window(&window,&surface);
    assert(g_gpu.windows[0].tiles[0].dirty);
    assert(gpu_present_window_tiles(&window,&g_gpu.windows[0]));
    assert(region_uploads==2 && texture[3*WW+2]==0xff123456U);
    gpu_free_window_cache(&g_gpu.windows[0]);
    assert(!g_gpu.resident_tiles);
    /* Host GPUs keep full layers resident, but transfer only dirty rectangles.
     * The source rectangle's origin must map back to the same destination. */
    g_gpu.stream_layers=false;g_gpu.background=2;g_gpu.overlay=3;
    uint32_t overlay[W*H];memset(overlay,0,sizeof(overlay));g_gpu.overlay_pixels=overlay;
    g_gpu.present_clip=(gfx_rect_t){22,21,3,2};
    memset(resident_background,0xa5,sizeof(resident_background));
    g_gpu.frame_active=true;
    gui_gpu_compositor_capture_background(&surface);
    assert(resident_upload_pixels==6 && resident_background[21*W+22]==0xff123456U);
    assert(resident_background[0]==0xa5a5a5a5U);
    assert(gpu_build_overlay(&surface));assert(resident_upload_pixels==12);
    assert(!resident_overlay[21*W+22]); /* background already matches */
    pixels[21*W+22]=0x654321;
    assert(gpu_build_overlay(&surface));assert(resident_upload_pixels==18);
    assert(resident_overlay[21*W+22]==0xff654321U);
    assert(gpu_present_layer(&desktop,false,g_gpu.present_clip));
    assert(gpu_present_layer(&desktop,true,g_gpu.present_clip));
    free(g_gpu.scratch);
    puts("PASS production capture: clipped damage, retained windows, tile reuse/invalidation/release, resident background/overlay uploads and source-origin placement");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-gpu-incremental-') as tmp:
    folder=Path(tmp)
    (folder/'test.c').write_text(code)
    subprocess.run(['gcc','-O1','-g','-Wall','-Wextra','-Werror',
                    '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                    '-fno-omit-frame-pointer','-no-pie',str(folder/'test.c'),
                    '-o',str(folder/'test')],check=True)
    subprocess.run([str(folder/'test')],check=True)
