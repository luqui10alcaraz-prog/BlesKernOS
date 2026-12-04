#!/usr/bin/env python3
"""Exercise actual dual ioctl handler and Wine transport with mocked boundaries."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
s=(root/'kernel/linux/i386_gfx3d.inc').read_text()
def function(name):
    start=s.index(name)
    return s[start:s.index('\n}',start)+2]
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include <math.h>
#define TYPES_H
#define PACKED __attribute__((packed))
#include "kernel/include/gfx3d.h"
#include "ports/tinyx/upstream/tinycorelinux-tinyx/kdrive/fbdev/blesgfx.h"
#define BK_EINVAL 22
#define BK_EIO 5
#define BK_EFAULT 14
#define BK_ENOMEM 12
typedef struct {struct {uint32_t handle,width,height,flags;} gpu_surfaces[128];uint32_t gpu_fence;} bles_gfx_context;
static unsigned allocs,frees,copies,draws,bytes_seen;
static bool alloc_fail,copy_fail,draw_fail;
static uint32_t caps=GFX3D_CAP_DUAL_TEXTURE_MODULATE;
static gfx3d_vertex2_t vertices[BLES_3D_DUAL_MAX_VERTICES];
static void *kmalloc(size_t n){if(alloc_fail)return NULL;allocs++;bytes_seen=n;return malloc(n);}
static void kfree(void *p){frees++;free(p);}
static bool copy_from_user(void *out,const void *in,size_t n){
 copies++;assert((uintptr_t)in==0x12340000U&&n<=sizeof vertices);
 if(copy_fail)return false;
 memcpy(out,vertices,n);return true;
}
uint32_t gfx3d_capabilities(void){return caps;}
bool gfx3d_draw_triangles_dual(uint32_t h,uint32_t a,uint32_t b,const gfx3d_vertex2_t *v,uint32_t n,uint32_t f,uint32_t f2,uint32_t *out){
 assert(h==7&&a==8&&(b==9||b==8)&&n>=3&&v!=vertices&&v[0].u1==.75f&&v[n-1].v1==.25f);
 assert(f==GFX3D_DRAW_DEPTH_TEST&&(f2==GFX3D_DRAW_LINEAR||f2==(GFX3D_DRAW_LINEAR|GFX3D_DRAW_MIPMAP_NEAREST)));
 draws++;*out=42;return !draw_fail;
}
'''+function('static int bles_3d_slot(')+'\n'+function('static int32_t bles_gfx_dual_locked(')+r'''
int main(void){
 assert(BLES_3D_PRESENT==14&&BLES_3D_DRAW_DUAL==15&&sizeof(bles_gfx_3d_t)==52&&sizeof(gfx3d_vertex2_t)==36);
 bles_gfx_context g={0};g.gpu_surfaces[0].handle=7;g.gpu_surfaces[0].flags=GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_TEXTURE;
 for(unsigned i=1;i<3;i++){g.gpu_surfaces[i].handle=7+i;g.gpu_surfaces[i].flags=GFX3D_SURFACE_TEXTURE;}
 for(unsigned i=0;i<BLES_3D_DUAL_MAX_VERTICES;i++){
 vertices[i].first=(gfx3d_vertex_t){1,2,.5f,1,0xffffffff,.125f,.5f};
 vertices[i].u1=.75f;vertices[i].v1=.25f;
 }
 const uint32_t base[]={7,8,9,0x12340000U,3,GFX3D_DRAW_DEPTH_TEST,GFX3D_DRAW_LINEAR,99};
 uint32_t p[8];memcpy(p,base,sizeof p);
 assert(!bles_gfx_dual_locked(&g,p)&&p[7]==42&&g.gpu_fence==42&&bytes_seen==108);
 assert(allocs==1&&frees==1&&copies==1&&draws==1);
 memcpy(p,base,sizeof p);p[4]=BLES_3D_DUAL_MAX_VERTICES;
 assert(!bles_gfx_dual_locked(&g,p)&&bytes_seen==82944&&draws==2);
 memcpy(p,base,sizeof p);p[2]=8;
 assert(!bles_gfx_dual_locked(&g,p)&&draws==3);
 struct {unsigned field;uint32_t value;} bad[]={{0,99},{1,99},{2,99},{1,7},{2,7},{0,8},{4,0},{4,4},{4,2307},{4,0xffffffffU},{5,GFX3D_DRAW_BLEND},{6,GFX3D_DRAW_DEPTH_TEST}};
 unsigned old=allocs;
 for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++){
 memcpy(p,base,sizeof p);p[bad[i].field]=bad[i].value;
 assert(bles_gfx_dual_locked(&g,p)==-BK_EINVAL&&!p[7]&&allocs==old);
 }
 g.gpu_surfaces[2].flags=0;memcpy(p,base,sizeof p);
 assert(bles_gfx_dual_locked(&g,p)==-BK_EINVAL&&allocs==old);g.gpu_surfaces[2].flags=GFX3D_SURFACE_TEXTURE;
 caps=0;assert(bles_gfx_dual_locked(&g,p)==-BK_EIO&&allocs==old);caps=GFX3D_CAP_DUAL_TEXTURE_MODULATE;
 p[3]=0;assert(bles_gfx_dual_locked(&g,p)==-BK_EFAULT&&allocs==old);p[3]=base[3];
 alloc_fail=true;assert(bles_gfx_dual_locked(&g,p)==-BK_ENOMEM&&allocs==old);alloc_fail=false;
 copy_fail=true;assert(bles_gfx_dual_locked(&g,p)==-BK_EFAULT&&allocs==frees);copy_fail=false;
 vertices[2].u1=NAN;assert(bles_gfx_dual_locked(&g,p)==-BK_EINVAL&&allocs==frees);vertices[2].u1=.75f;
 vertices[2].first.rhw=INFINITY;assert(bles_gfx_dual_locked(&g,p)==-BK_EINVAL&&allocs==frees);vertices[2].first.rhw=1;
 vertices[2].v1=32769;assert(bles_gfx_dual_locked(&g,p)==-BK_EINVAL&&allocs==frees);vertices[2].v1=.25f;
 assert(draws==3);
 draw_fail=true;assert(bles_gfx_dual_locked(&g,p)==-BK_EIO&&!p[7]&&g.gpu_fence==42&&allocs==frees&&draws==4);
 draw_fail=false;memcpy(p,base,sizeof p);p[6]|=GFX3D_DRAW_MIPMAP_NEAREST;
 old=allocs;assert(bles_gfx_dual_locked(&g,p)==-BK_EIO&&allocs==old);
 caps|=GFX3D_CAP_DUAL_TEXTURE_MIPMAPS|GFX3D_CAP_TEXTURE_MIPMAPS;
 assert(!bles_gfx_dual_locked(&g,p)&&p[7]==42&&allocs==frees&&draws==5);
 puts("PASS dual ioctl: ownership, surface flags, max batch, allocation/copy failures, both UV sets, fence, cleanup and dual mip capability");
}
'''
transport=r'''
#include <assert.h>
#include <stdarg.h>
#include "ports/wine/graphics/gfx3d-linux.c"
static unsigned calls;
static unsigned features;
static bool dummy; /* avoid host bool conflicts? */
int __wrap_open(const char *p,int flags,...){(void)flags;assert(!strcmp(p,"/dev/blesgfx"));return 17;}
int __wrap_ioctl(int fd,unsigned long req,...){
 va_list args;va_start(args,req);bles_gfx_3d_t *a=va_arg(args,bles_gfx_3d_t *);va_end(args);
 assert(fd==17&&req==BLES_GFX_3D);calls++;
 if(a->op==BLES_3D_CAPS){a->p[0]=(1U<<25)|(1U<<26)|64;a->p[1]=features;return 0;}
 assert(a->op==15&&a->p[0]==7&&a->p[1]==8&&a->p[2]==9&&a->p[3]==0x12340000&&a->p[4]==3&&a->p[5]==1&&a->p[6]==16);
 if(!features)return -1;
 a->p[7]=42;return 0;
}
int main(void){
 assert(gfx3d_capabilities()==64);
 uint32_t f=99;const void *v=(void *)(uintptr_t)0x12340000;
 assert(!gfx3d_draw_triangles_dual(7,8,9,v,3,1,16,&f)&&!f);
 features=BLES_3D_TRANSPORT_DUAL;assert(gfx3d_capabilities()==((1U<<25)|(1U<<26)|64));
 assert(gfx3d_draw_triangles_dual(7,8,9,v,3,1,16,&f)&&f==42);
 unsigned n=calls;assert(!gfx3d_draw_triangles_dual(7,8,9,v,2307,1,16,&f)&&!f&&calls==n);
 assert(!gfx3d_draw_triangles_dual(7,8,7,v,3,1,16,&f)&&!f&&calls==n);
 puts("PASS Wine transport negotiation, unchanged ABI, payload and fence");
}
'''.replace('static bool dummy; /* avoid host bool conflicts? */','')
with tempfile.TemporaryDirectory(prefix='bk-dual-ioctl-') as tmp:
    src=Path(tmp)/'test.c';out=Path(tmp)/'test'
    src.write_text(code)
    for bits in ([],['-m32']):
        subprocess.run(['gcc',*bits,'-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-I'+str(root),str(src),'-o',str(out)],check=True)
        subprocess.run([str(out)],check=True)
    src.write_text(transport)
    subprocess.run(['gcc','-m32','-O2','-I'+str(root),str(src),'-Wl,--wrap=open,--wrap=ioctl','-lpthread','-o',str(out)],check=True)
    subprocess.run([str(out)],check=True)
