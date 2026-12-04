#!/usr/bin/env python3
"""Production media GPU publication lifecycle, with mocked decoder/graphics APIs."""
from pathlib import Path
import subprocess,tempfile,re
root=Path(__file__).resolve().parents[2]
s=(root/'sdk/lbs/media.c').read_text()
def fn(name):
    m=re.search(r'^(?:bool|void) '+name+r'\(',s,re.M)
    p=s.index('{',m.start());q=p+1;n=1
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
typedef struct {uint16_t width,height;uint32_t format,flags;} media_gpu_desc;
#define MEDIA_GPU_PACKED_VIDEO (1U<<27)
typedef struct {uint32_t width,height,storage_width,storage_height,pitch,bytes;} vv_yuy2_layout_t;
typedef struct {bool mpeg,prepared;} vv_video_t;
typedef struct {int x,y,w,h;} bk_gui_rect_t;
typedef struct {unsigned id;} bk_gui_window_t;
typedef struct bk_media_video bk_media_video_t;
'''+s[s.index('struct bk_media_video {'):s.index('const char *bk_media_formats')]+r'''
static bool supported=true,gui_supported=true,fail_alloc,fail_create,fail_pack,fail_upload,fail_publish;
static unsigned allocs,frees,creates,destroys,packs,uploads,publishes,live;
uint32_t gfx3d_capabilities(void){return supported?MEDIA_GPU_PACKED_VIDEO:0;}
bool bk_gui_gpu_viewport_supported(void){return gui_supported;}
void *bk_sys_alloc(uint32_t n){assert(n==262144);if(fail_alloc)return NULL;allocs++;return malloc(n);}
void bk_sys_free(void *p){assert(p);frees++;free(p);}
bool vv_mpeg_yuy2_layout(const vv_video_t *v,bool pot,vv_yuy2_layout_t *l){
 assert(pot);if(!v->mpeg)return false;*l=(vv_yuy2_layout_t){320,240,512,256,1024,262144};return true;
}
bool vv_mpeg_pack_yuy2(const vv_video_t *v,bool pot,uint8_t *p,uint32_t n){
 assert(pot&&p&&n==262144);packs++;if(!v->prepared||fail_pack)return false;memset(p,128,n);return true;
}
bool gfx3d_surface_create(const media_gpu_desc *d,uint32_t *h){
 assert(d->width==320&&d->height==240&&d->format==4&&d->flags==6);
 *h=0;if(fail_create)return false;assert(!live);creates++;*h=++live;return true;
}
bool gfx3d_surface_destroy(uint32_t h){assert(h==live);live=0;destroys++;return true;}
bool gfx3d_video_upload(uint32_t h,const void *data,uint32_t pitch,uint32_t cap){
 assert(h==live&&data&&pitch==1024&&cap==262144&&((const uint8_t*)data)[cap-1]==128);
 uploads++;return !fail_upload;
}
bool bk_gui_window_set_video_viewport(bk_gui_window_t *w,uint32_t h,uint16_t x,uint16_t y,bk_gui_rect_t r){
 assert(w->id==1&&h==live&&x==320&&y==240&&r.w==640&&r.h==480);
 publishes++;return !fail_publish;
}
'''+''.join(fn(n) for n in ['bk_media_video_gpu_supported','bk_media_video_gpu_release','bk_media_video_publish_gpu'])+r'''
int main(void){
 bk_media_video_t v={0};bk_gui_window_t w={1};bk_gui_rect_t r={20,40,640,480};
 v.video.mpeg=v.video.prepared=true;
 supported=false;assert(!bk_media_video_publish_gpu(&v,&w,r)&&!allocs);supported=true;
 gui_supported=false;assert(!bk_media_video_publish_gpu(&v,&w,r)&&!allocs);gui_supported=true;
 v.video.mpeg=false;assert(!bk_media_video_publish_gpu(&v,&w,r)&&!allocs);v.video.mpeg=true;
 fail_alloc=true;assert(!bk_media_video_publish_gpu(&v,&w,r)&&!allocs);fail_alloc=false;
 fail_pack=true;assert(!bk_media_video_publish_gpu(&v,&w,r)&&allocs==frees&&!live);fail_pack=false;
 fail_create=true;assert(!bk_media_video_publish_gpu(&v,&w,r)&&allocs==frees&&!live);fail_create=false;
 assert(bk_media_video_publish_gpu(&v,&w,r)&&v.packed&&v.gpu_source==1);
 uint8_t *saved=v.packed;unsigned a=allocs;
 assert(bk_media_video_publish_gpu(&v,&w,r)&&v.packed==saved&&allocs==a&&creates==1&&publishes==2);
 fail_upload=true;assert(!bk_media_video_publish_gpu(&v,&w,r)&&!v.packed&&!v.gpu_source&&allocs==frees&&!live);fail_upload=false;
 fail_publish=true;assert(!bk_media_video_publish_gpu(&v,&w,r)&&!v.packed&&!v.gpu_source&&allocs==frees&&!live);fail_publish=false;
 assert(bk_media_video_publish_gpu(&v,&w,r));bk_media_video_gpu_release(&v);bk_media_video_gpu_release(&v);
 assert(creates==destroys&&allocs==frees&&!live&&!v.packed_capacity);
 puts("PASS media GPU source reuse, no-capability/format fallback, allocation/pack/upload/IPC failures, idempotent release");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-media-publish-') as tmp:
    c=Path(tmp)/'test.c';out=Path(tmp)/'test';c.write_text(code)
    for bits in ([],['-m32']):
        subprocess.run(['gcc',*bits,'-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',str(c),'-o',str(out)],check=True)
        subprocess.run([str(out)],check=True)
v=(root/'programs/viewer/viewer.c').read_text()
assert 'state->quality==BK_MEDIA_QUALITY_AUTO' in v
assert '(!accelerated &&' in v and 'bk_media_video_draw(surface' in v
assert 'state->gpu_clear_pending=false;\n            bk_gui_window_clear_gpu_viewport' in v
print('PASS Viewer automatic selection and CPU fallback wiring (source checks)')
