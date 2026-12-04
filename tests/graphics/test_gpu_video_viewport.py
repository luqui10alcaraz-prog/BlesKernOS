#!/usr/bin/env python3
"""Production Vision video publication lifecycle and compositor policy."""
from pathlib import Path
import re,subprocess,tempfile
root=Path(__file__).resolve().parents[2]
s=(root/'gui/gpu_compositor.c').read_text()
def fn(name):
    m=re.search(r'^(?:static )?[^\n;{}]+\b'+name+r'\(',s,re.M)
    assert m,name
    p=s.index('{',m.start());n=1;q=p+1
    while n:
        n+=(s[q]=='{')-(s[q]=='}');q+=1
    return s[m.start():q]+'\n'
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define TYPES_H
#define PACKED __attribute__((packed))
#include "kernel/include/gfx3d.h"
#define GPU_COMP_MAX_WINDOWS 2U
typedef struct {unsigned id;} gui_window_t;
typedef struct {struct {uint16_t width,height;} surface;} gui_desktop_t;
typedef struct {
 gui_window_t *window;
 uint32_t surface,viewport,video;
 uint16_t viewport_width,viewport_height;
 bool video_viewport;
} gpu_window_surface_t;
static struct {gpu_window_surface_t windows[GPU_COMP_MAX_WINDOWS];} g_gpu;
static gui_desktop_t desktop={{1024,768}};
static gui_desktop_t *gui_get_desktop(void){return &desktop;}
static bool g_gpu_force_viewport,prepare_fail,upload_fail,draw_fail;
static uint32_t caps=GFX3D_CAP_PACKED_VIDEO;
static unsigned next=1,allocs,frees,uploads,draws,prepares,fail_alloc_at;
static struct {unsigned live;gfx3d_surface_desc_t d;} handles[32];
#define kmemset memset
uint32_t gfx3d_capabilities(void){return caps;}
static bool gpu_prepare(uint16_t w,uint16_t h){assert(g_gpu_force_viewport&&w==1024&&h==768);prepares++;return !prepare_fail;}
static void gpu_free_window_cache(gpu_window_surface_t *slot){(void)slot;}
bool gfx3d_surface_create(const gfx3d_surface_desc_t *d,uint32_t *h){
 *h=0;allocs++;
 if(allocs==fail_alloc_at)return false;
 assert(next<32);
 handles[next].live=1;handles[next].d=*d;*h=next++;return true;
}
bool gfx3d_surface_destroy(uint32_t h){assert(h&&h<next&&handles[h].live);handles[h].live=0;frees++;return true;}
bool gfx3d_video_upload(uint32_t h,const void *data,uint32_t pitch,uint32_t capacity){
 assert(handles[h].live&&handles[h].d.format==GFX3D_FORMAT_YUY2&&data&&pitch&&capacity);uploads++;return !upload_fail;
}
bool gfx3d_video_draw(uint32_t a,uint32_t b,const gfx_rect_t *dst,const gfx_rect_t *clip,uint32_t *fence){
 assert(handles[a].live&&handles[b].live&&handles[b].d.format==GFX3D_FORMAT_ARGB8888&&!fence);
 assert(dst->w==handles[a].d.width&&dst->h==handles[a].d.height&&!memcmp(dst,clip,sizeof *dst));
 assert(handles[b].d.width>=(unsigned)dst->w&&handles[b].d.height>=(unsigned)dst->h);
 draws++;return !draw_fail;
}
static bool gfx3d_video_draw_owned_mock(uint32_t a,uint32_t owner,uint32_t w,uint32_t h,uint32_t b,const gfx_rect_t *dst,const gfx_rect_t *clip){
 if(owner!=31 || a!=99 || w!=320 || h!=240)return false;
 assert(handles[b].live&&dst->w==320&&dst->h==240&&!memcmp(dst,clip,sizeof *dst));draws++;return !draw_fail;
}
#define gfx3d_video_draw_owned gfx3d_video_draw_owned_mock
'''+''.join(fn(n) for n in ['gpu_destroy_handle','gpu_create_surface','gpu_find_window_slot','gui_gpu_compositor_clear_viewport','gui_gpu_compositor_forget_window','gui_gpu_compositor_publish_video','gui_gpu_compositor_publish_video_source'])+r'''
int main(void){
 gui_window_t w={1},w2={2},w3={3};
 uint8_t *p=calloc(1,524288);assert(p);
 caps=0;assert(!gui_gpu_compositor_publish_video(&w,p,320,240,1024,262144)&&!allocs&&!prepares);caps=GFX3D_CAP_PACKED_VIDEO;
 assert(!gui_gpu_compositor_publish_video(&w,p,320,240,1023,262144)&&!prepares);
 assert(!gui_gpu_compositor_publish_video(&w,p,320,240,1024,262143)&&!prepares);
 prepare_fail=true;assert(!gui_gpu_compositor_publish_video(&w,p,320,240,1024,262144)&&!g_gpu_force_viewport&&!allocs);prepare_fail=false;
 uint32_t rgb=gui_gpu_compositor_publish_video(&w,p,320,240,1024,262144);
 gpu_window_surface_t *slot=gpu_find_window_slot(&w);
 assert(rgb&&rgb==slot->viewport&&slot->window==&w&&allocs==2&&uploads==1&&draws==1);
 uint32_t yuv=slot->video;
 assert(handles[yuv].d.width==320&&handles[yuv].d.height==240);
 assert(handles[rgb].d.width==512&&handles[rgb].d.height==256);
 assert(gui_gpu_compositor_publish_video(&w,p,320,240,1024,262144)==rgb&&allocs==2&&uploads==2&&draws==2);
 fail_alloc_at=allocs+2;
 assert(!gui_gpu_compositor_publish_video(&w,p,352,288,1024,524288)&&slot->viewport==rgb&&slot->video==yuv&&frees==1);
 fail_alloc_at=0;
 draw_fail=true;
 assert(!gui_gpu_compositor_publish_video(&w,p,352,288,1024,524288)&&slot->viewport==rgb&&slot->video==yuv&&frees==3);
 draw_fail=false;
 uint32_t rgb2=gui_gpu_compositor_publish_video(&w,p,352,288,1024,524288);
 assert(rgb2&&rgb2!=rgb&&!handles[rgb].live&&!handles[yuv].live&&frees==5);
 upload_fail=true;
 assert(!gui_gpu_compositor_publish_video(&w,p,352,288,1024,524288)&&!slot->viewport&&!slot->video&&frees==7);
 upload_fail=false;
 assert(gui_gpu_compositor_publish_video(&w,p,320,240,1024,262144));
 assert(gui_gpu_compositor_publish_video(&w2,p,320,240,1024,262144));
 unsigned a=allocs;
 assert(!gui_gpu_compositor_publish_video(&w3,p,320,240,1024,262144)&&allocs==a);
 gui_gpu_compositor_clear_viewport(&w);
 assert(!slot->video&&!slot->viewport);
 gui_gpu_compositor_forget_window(&w);gui_gpu_compositor_forget_window(&w2);
 assert(!g_gpu.windows[0].window&&!g_gpu.windows[1].window);
 for(unsigned i=1;i<next;i++)assert(!handles[i].live);
 unsigned old_allocs=allocs,old_uploads=uploads;
 uint32_t borrowed=gui_gpu_compositor_publish_video_source(&w,99,31,320,240);
 assert(borrowed&&allocs==old_allocs+1&&uploads==old_uploads);
 assert(gui_gpu_compositor_publish_video_source(&w,99,31,320,240)==borrowed&&allocs==old_allocs+1);
 assert(!gui_gpu_compositor_publish_video_source(&w,99,32,320,240));
 assert(!handles[borrowed].live);
 gui_gpu_compositor_forget_window(&w);
 free(p);
 puts("PASS Vision video publication: bounded padded input, resident reuse, transactional resize, failure cleanup and window lifetime");
}
'''
# Both full and cached paths use the same z-order (window -> viewport -> later
# windows -> shell overlay -> cursor -> present), with visible crop retained.
for name in ['gpu_present_scene','gui_gpu_compositor_present_cached']:
    body=fn(name)
    assert body.index('for (gui_window_t *window')<body.index('if (window->gpu_view_visible && slot->viewport)')<body.index('gpu_present_layer(desktop,true,full)')<body.index('gfx3d_surface_present')
    assert 'slot->video_viewport?GFX3D_FILTER_NEAREST:GFX3D_FILTER_LINEAR' in body
assert 'g_gpu.stream_layers=(info.capabilities&GFX3D_CAP_SCANOUT_TARGET)' in fn('gpu_prepare')
assert 'ordinary || (info.capabilities&GFX3D_CAP_PACKED_VIDEO)' in fn('gpu_prepare')
assert 'if(!g_gpu.ordinary || !g_gpu.scene_valid' in fn('gui_gpu_compositor_set_damage')
assert 'gpu_present_cpu_tiles(desktop,overlay,clip)' in fn('gpu_present_layer')
assert 'gpu_destroy_handle(&g_gpu.windows[i].video)' in fn('gpu_release_resources')
with tempfile.TemporaryDirectory(prefix='bk-vision-video-') as tmp:
    c=Path(tmp)/'test.c';out=Path(tmp)/'test';c.write_text(code)
    for bits in ([],['-m32']):
        subprocess.run(['gcc',*bits,'-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-I'+str(root),str(c),'-o',str(out)],check=True)
        subprocess.run([str(out)],check=True)
print('PASS full/cached scene ordering and constrained layer policy (source checks, not rendered pixels)')
