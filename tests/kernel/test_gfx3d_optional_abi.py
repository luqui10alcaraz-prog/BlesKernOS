#!/usr/bin/env python3
"""Actual core dispatch with physically truncated legacy descriptors."""
from pathlib import Path
import subprocess, tempfile

root=Path(__file__).resolve().parents[2]
s=(root/'kernel/drivers/core/gfx3d.c').read_text()
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#define TYPES_H
#define PACKED __attribute__((packed))
#include "kernel/include/gfx3d_driver.h"
typedef unsigned kmutex_t;
#define KMUTEX_INITIALIZER 0
#define kmemset memset
static void kmutex_lock(kmutex_t *m){assert(!*m);*m=1;}
static void kmutex_unlock(kmutex_t *m){assert(*m);*m=0;}
static uint32_t current_pid;
static uint32_t task_current_process_id(void){return current_pid;}
static uint32_t gui_vision_owner_pid(void){return 42;}
static bool task_current_is_user(void){return current_pid!=0;}
static bool native_read_span_pin(uint32_t pid,const void *p,uint32_t n,void **token);
static void native_read_span_unpin(uint32_t pid,const void *p,uint32_t n,void *token);
enum {PERF_SCOPE_3D_UPLOAD,PERF_SCOPE_3D_READBACK,PERF_SCOPE_3D_DRAW,PERF_SCOPE_3D_END};
static uint64_t perfmon_scope_begin(void){return 1;}
static void perfmon_scope_end(unsigned s,uint64_t t){(void)s;assert(t==1);}
'''+s[s.index('#define GFX3D_MAX_DRIVERS'):]+r'''
static unsigned mip_calls,virgl_calls,dual_calls,create_calls,draw_calls,video_calls;
static uint32_t caps;
static unsigned pin_calls,unpin_calls;
static bool pin_fail,retire_on_pin,video_upload_fail,pinned;
static bool native_read_span_pin(uint32_t pid,const void *p,uint32_t n,void **token){
 assert(!g_gfx3d_call_lock&&pid==31&&p&&n==16&&!pinned);
 pin_calls++;if(pin_fail)return false;
 if(retire_on_pin)g_owned_surfaces[0].handle=0;
 *token=(void*)p;pinned=true;return true;
}
static void native_read_span_unpin(uint32_t pid,const void *p,uint32_t n,void *token){
 assert(!g_gfx3d_call_lock&&pid==31&&p&&n==16&&pinned&&token==p);
 pinned=false;unpin_calls++;
}
static bool probe(gfx3d_info_t *i){assert(g_gfx3d_call_lock);*i=(gfx3d_info_t){.available=true,.capabilities=caps};return true;}
static bool create(const gfx3d_surface_desc_t *d,uint32_t *h){assert(g_gfx3d_call_lock && d);*h=7;create_calls++;return true;}
static bool destroy(uint32_t h){return h!=0;}
static bool upload(uint32_t h,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r){(void)r;return h&&p&&pitch;}
static bool present(uint32_t h,const gfx_rect_t *r,uint32_t *f){(void)r;(void)f;return h!=0;}
static bool draw(uint32_t h,uint32_t t,const gfx3d_vertex_t *v,uint32_t n,uint32_t flags,uint32_t *f){(void)t;(void)flags;(void)f;assert(g_gfx3d_call_lock&&h&&v&&n==3);draw_calls++;return true;}
static bool selftest(uint32_t *f){(void)f;return true;}
static bool mip(uint32_t h,uint32_t l,const uint32_t *p,uint32_t pitch){assert(g_gfx3d_call_lock&&h==7&&l==1&&p&&pitch==2);mip_calls++;return true;}
static bool raw(bles_virgl_t *r,void *p){assert(g_gfx3d_call_lock&&r&&p);virgl_calls++;return true;}
static bool dual(uint32_t h,uint32_t a,uint32_t b,const gfx3d_vertex2_t *v,uint32_t n,uint32_t f,uint32_t f2,uint32_t *out){
 assert(g_gfx3d_call_lock&&h==7&&a==8&&b==9&&v&&n==3&&f==4&&f2==16);
 assert(v[0].u1==.75f);dual_calls++;if(out)*out=42;return true;
}
static bool video_upload(uint32_t h,const void *p,uint32_t pitch,uint32_t cap){
 assert(g_gfx3d_call_lock&&h==7&&p&&pitch==8&&cap==16);
 if(current_pid)assert(current_pid==31&&pinned);
 video_calls++;return !video_upload_fail;
}
static bool video_draw(uint32_t h,uint32_t t,const gfx_rect_t *d,const gfx_rect_t *c,uint32_t *f){
 assert(g_gfx3d_call_lock&&h==7&&t==8&&d->w==4&&c->h==4);video_calls++;if(f)*f=43;return true;
}
static void scenario(size_t size,bool has_mip,bool has_raw,bool has_dual,bool null_dual,bool has_video){
 gfx3d_driver_ops_t full={.abi_version=BK_GFX3D_DRIVER_ABI_VERSION,.descriptor_size=(uint32_t)size,.name="mock",.priority=1,
  .probe=probe,.surface_create=create,.surface_destroy=destroy,.surface_upload=upload,.surface_present=present,.draw_triangles=draw,.selftest=selftest,
  .surface_upload_mip=mip,.virgl=raw,.draw_triangles_dual=null_dual?NULL:dual,
  .video_upload=video_upload,.video_draw=has_video?video_draw:NULL};
 /* malloc exact old length: ASan catches speculative reads beyond the tail. */
 void *old=malloc(size);assert(old);memcpy(old,&full,size);
 caps=GFX3D_CAP_TEXTURE_MIPMAPS|GFX3D_CAP_DUAL_TEXTURE_MODULATE|GFX3D_CAP_DUAL_TEXTURE_MIPMAPS|GFX3D_CAP_PACKED_VIDEO;
 assert(gfx3d_register_driver(old));
 assert(!!(gfx3d_capabilities()&GFX3D_CAP_DUAL_TEXTURE_MODULATE)==has_dual);
 assert(!!(gfx3d_capabilities()&GFX3D_CAP_DUAL_TEXTURE_MIPMAPS)==has_dual);
 gfx3d_surface_desc_t desc={4,4,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_MIP_LEVELS(2)};
 uint32_t h=99,pixels[4]={0},f=99;
 bles_virgl_t req={0};req.abi=BLES_VIRGL_ABI;
 gfx3d_vertex2_t v[3]={0};v[0].u1=.75f;
 unsigned m=mip_calls,r=virgl_calls,d=dual_calls,c=create_calls,dr=draw_calls;
 assert(gfx3d_surface_create(&desc,&h)==has_mip);
 assert(h==(has_mip?7U:0U));
 assert(gfx3d_surface_upload_mip(7,1,pixels,2)==has_mip);
 assert(gfx3d_virgl(&req,pixels)==has_raw);
 assert(gfx3d_draw_triangles_dual(7,8,9,v,3,4,16,&f)==has_dual);
 assert(f==(has_dual?42U:0U));
 assert(mip_calls-m==(unsigned)has_mip&&virgl_calls-r==(unsigned)has_raw&&dual_calls-d==(unsigned)has_dual&&create_calls-c==(unsigned)has_mip);
 assert(gfx3d_draw_triangles(7,8,&v[0].first,3,0,NULL)&&draw_calls==dr+1);
 d=dual_calls;
 assert(!gfx3d_draw_triangles_dual(7,7,9,v,3,4,16,&f)&&!f);
 assert(!gfx3d_draw_triangles_dual(7,8,0,v,3,4,16,&f));
 assert(!gfx3d_draw_triangles_dual(7,8,9,v,4,4,16,&f));
 assert(!gfx3d_draw_triangles_dual(7,8,9,v,65536,4,16,&f));
 assert(!!(gfx3d_capabilities()&GFX3D_CAP_PACKED_VIDEO)==has_video);
 gfx3d_surface_desc_t vd={4,2,GFX3D_FORMAT_YUY2,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC};
 unsigned vc=video_calls;
 current_pid=31;assert(gfx3d_surface_create(&vd,&h)==has_video);current_pid=0;
 assert(h==(has_video?7U:0U));
 assert(gfx3d_video_upload(7,pixels,8,16)==has_video); /* kernel path */
 unsigned pc=pin_calls,uc=unpin_calls;
 current_pid=32;assert(!gfx3d_video_upload(7,pixels,8,16)&&pin_calls==pc);
 current_pid=31;
 assert(!gfx3d_video_upload(7,pixels,7,16)&&pin_calls==pc);
 assert(!gfx3d_video_upload(7,pixels,8,15)&&pin_calls==pc);
 assert(!gfx3d_video_upload(7,pixels,0xffffffffU,0xffffffffU)&&pin_calls==pc);
 if(has_video){
   pin_fail=true;assert(!gfx3d_video_upload(7,pixels,8,16)&&pin_calls==pc+1&&unpin_calls==uc);pin_fail=false;
   assert(gfx3d_video_upload(7,pixels,8,0xffffffffU)&&pin_calls==pc+2&&unpin_calls==uc+1&&!pinned);
   video_upload_fail=true;assert(!gfx3d_video_upload(7,pixels,8,16)&&pin_calls==pc+3&&unpin_calls==uc+2&&!pinned);video_upload_fail=false;
   retire_on_pin=true;assert(!gfx3d_video_upload(7,pixels,8,16)&&pin_calls==pc+4&&unpin_calls==uc+3&&!pinned);retire_on_pin=false;
   assert(gfx3d_surface_create(&vd,&h));
 }
 current_pid=0;
 gfx_rect_t rect={0,0,4,4};
 assert(gfx3d_video_draw(7,8,&rect,&rect,&f)==has_video&&f==(has_video?43U:0U));
 assert(!gfx3d_video_draw(7,7,&rect,&rect,&f)&&!f);
 assert(!gfx3d_video_upload(7,pixels,0,16));
 vd.flags|=GFX3D_SURFACE_RENDER_TARGET;assert(!gfx3d_surface_create(&vd,&h)&&!h);
 assert(!gfx3d_video_draw_owned(7,31,4,2,8,&rect,&rect));
 current_pid=42;
 assert(!gfx3d_video_draw_owned(7,32,4,2,8,&rect,&rect));
 assert(!gfx3d_video_draw_owned(7,31,4,3,8,&rect,&rect));
 assert(gfx3d_video_draw_owned(7,31,4,2,8,&rect,&rect)==has_video);
 assert(video_calls-vc==(has_video?5U:0U));
 if(has_video){assert(gfx3d_surface_destroy(7));assert(!gfx3d_video_draw_owned(7,31,4,2,8,&rect,&rect));}
 current_pid=0;
 caps=0;assert(!gfx3d_draw_triangles_dual(7,8,9,v,3,4,16,&f)&&dual_calls==d);
 gfx3d_reset();g_driver_count=0;free(old);
}
int main(void){
 assert(sizeof(gfx3d_vertex_t)==28&&sizeof(gfx3d_vertex2_t)==36);
 scenario(__builtin_offsetof(gfx3d_driver_ops_t,surface_upload_mip),false,false,false,false,false);
 scenario(__builtin_offsetof(gfx3d_driver_ops_t,virgl),true,false,false,false,false);
 scenario(__builtin_offsetof(gfx3d_driver_ops_t,draw_triangles_dual),true,true,false,false,false);
 scenario(sizeof(gfx3d_driver_ops_t),true,true,false,true,false);
 scenario(__builtin_offsetof(gfx3d_driver_ops_t,video_upload),true,true,true,false,false);
 scenario(__builtin_offsetof(gfx3d_driver_ops_t,video_draw),true,true,true,false,false);
 scenario(sizeof(gfx3d_driver_ops_t),true,true,true,false,true);
 puts("PASS core optional ABI and packed upload: owner, exact pinned span, invalid stride/capacity, pin/draw failure cleanup, retired handle revalidation");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-gfx3d-abi-') as tmp:
    src=Path(tmp)/'test.c';src.write_text(code)
    for bits in ([],['-m32']):
        out=Path(tmp)/'test'
        subprocess.run(['gcc',*bits,'-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-I'+str(root),str(src),'-o',str(out)],check=True)
        subprocess.run([str(out)],check=True)
