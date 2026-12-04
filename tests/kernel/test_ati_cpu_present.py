#!/usr/bin/env python3
"""Test the actual CPU-present route and the opt-in A/B build's bypasses."""
from pathlib import Path
import re,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[2]
s=(ROOT/'kernel/drivers/graphics/ati_rage128_dvr.c').read_text()
def extract(sig):
 a=s.index(sig);return s[a:s.index('\n}',a)+2]+'\n'
code='''
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#define TYPES_H
#include "kernel/include/rgb565.h"
'''+ '\n'.join(re.findall(r'^#define R128_[^\n]+',s,re.M))+'\n'+'''
#undef R128_DIAGNOSTIC_CPU_PRESENT
#define R128_DIAGNOSTIC_CPU_PRESENT DIAG
#undef R128_RAM_PRESENT_DIRECT
#define R128_RAM_PRESENT_DIRECT DIRECT
#define PERF_SCOPE_ATI_COPY_2D 0
#define PERF_SCOPE_ATI_PRESENT_2D 1
#define GFX_ROP_COPY 0
typedef struct {uint32_t framebuffer;uint16_t width,height,pitch;uint8_t bpp;} gfx_info_t;
typedef struct {int x,y,w,h;} gfx_rect_t;
static struct {
 bool active,accel_ok,engine_busy,surface_used;
 uint8_t bpp;uint16_t pitch;
 uint32_t fb_bar,vram_size,surface_offset,surface_pitch_offset;
 uint32_t stat_present_calls,stat_present_rects,stat_present_vram_calls;
 uint32_t stat_present_staging_calls,stat_present_cpu_bytes;
} g_r128;
static unsigned locked,drains,barriers,staging_attempts,tile_attempts,copy_scopes;
static uint64_t perfmon_scope_begin(void){return 0;}
static void perfmon_scope_end(int s,uint64_t t){(void)t;if(s==PERF_SCOPE_ATI_COPY_2D)copy_scopes++;}
static void perfmon_scope_note(int s,uint32_t u,uint32_t p,uint32_t t){(void)s;(void)u;(void)p;(void)t;}
static bool r128_engine_acquire_2d(void){assert(!locked);locked=1;return true;}
static void r128_engine_release_2d(void){assert(locked);locked=0;}
static bool r128_wait_idle(void){assert(locked);drains++;g_r128.engine_busy=false;return true;}
static void r128_vram_write_barrier(void){assert(locked&&!g_r128.engine_busy);barriers++;}
static bool r128_prepare_staging_surface(void){staging_attempts++;return false;}
static bool r128_present_tiles(const gfx_info_t *i,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r,uint32_t n){
 (void)i;(void)p;(void)pitch;(void)r;(void)n;tile_attempts++;return false;
}
static bool r128_emit_bitblt(const gfx_info_t *i,uint32_t po,int sx,int sy,int dx,int dy,int w,int h,int rop,bool same){
 (void)i;(void)po;(void)sx;(void)sy;(void)dx;(void)dy;(void)w;(void)h;(void)rop;(void)same;assert(0);return false;
}
'''
for sig in ['static bool r128_pointer_is_vram(', 'static bool r128_clip_rect(',
 'static uint8_t r128_rgb_to_332(', 'static void r128_copy_dwords_to_vram(',
 'static void r128_upload_rgb565(', 'static bool r128_present_buffer(']:code+=extract(sig)
code+='''
int main(void){
 unsigned capacity=8*1024*1024;
 uint8_t *vram=mmap(0,capacity,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);
 assert(vram!=MAP_FAILED && (uintptr_t)vram+capacity<=UINT32_MAX);
 g_r128.fb_bar=(uint32_t)(uintptr_t)vram;g_r128.vram_size=capacity;g_r128.active=true;
 unsigned widths[]={640,800,1024,1400},depths[]={8,16,32};
 for(unsigned b=0;b<3;b++)for(unsigned k=0;k<4;k++)for(unsigned sparse=0;sparse<2;sparse++){
  unsigned width=widths[k],height=48,sp=width+11,bytes=depths[b]/8;
  unsigned pitch=(width*bytes+31)&~31U;
  gfx_info_t info={g_r128.fb_bar+4096,width,height,pitch,depths[b]};
  uint32_t *src=malloc(sp*height*4);assert(src);
  for(unsigned i=0;i<sp*height;i++)src[i]=0xff000000U|((i*37013U)&0xffffffU);
  memset(vram,0xa5,capacity);g_r128.bpp=depths[b];g_r128.pitch=pitch;
  g_r128.accel_ok=g_r128.engine_busy=true;drains=barriers=staging_attempts=tile_attempts=0;
  gfx_rect_t rect=sparse?(gfx_rect_t){2,4,13,7}:(gfx_rect_t){-3,-2,width+9,height+5};
  uint32_t fence=99;assert(r128_present_buffer(&info,src,sp,&rect,1,&fence));
  assert(!locked&&drains==1&&barriers==1&&fence==0);
  if(DIAG||DIRECT)assert(!staging_attempts&&!tile_attempts);
  else assert(staging_attempts==(depths[b]==32) && tile_attempts==(depths[b]!=8));
  for(unsigned y=0;y<height;y++)for(unsigned x=0;x<pitch;x++){
   bool touched=x<width*bytes && (!sparse || (x>=2*bytes&&x<15*bytes&&y>=4&&y<11));
   uint8_t expected=0xa5;
   if(touched){uint32_t rgb=src[y*sp+x/bytes];
    uint32_t pixel=bytes==4?rgb:bytes==2?bk_rgb565_encode(rgb):r128_rgb_to_332(rgb);
    expected=(uint8_t)(pixel>>(8*(x%bytes)));
   }
   assert(vram[4096+y*pitch+x]==expected);
  }
  for(unsigned i=0;i<4096;i++)assert(vram[i]==0xa5);
  for(unsigned i=4096+pitch*height;i<capacity;i++)assert(vram[i]==0xa5);
  free(src);
 }
 // Real native SXGA frame: one contiguous RAM upload, one WC publication,
 // and no GPU command or idle wait when no previous drawing is pending.
 unsigned width=1400,height=1050;
 gfx_info_t native={g_r128.fb_bar+4096,width,height,5600,32};
 uint32_t *src=malloc(width*height*4);assert(src);
 for(unsigned i=0;i<width*height;i++)src[i]=i*37013U;
 memset(vram,0xa5,capacity);g_r128.bpp=32;g_r128.pitch=5600;
 g_r128.accel_ok=true;g_r128.engine_busy=false;
 drains=barriers=staging_attempts=tile_attempts=copy_scopes=0;
 gfx_rect_t full={0,0,width,height};uint32_t fence=99;
 assert(r128_present_buffer(&native,src,width,&full,1,&fence));
 assert(copy_scopes==1&&barriers==1&&!drains&&!fence&&!locked);
 if(DIRECT||DIAG)assert(!staging_attempts&&!tile_attempts);
 assert(!memcmp(vram+4096,src,width*height*4));
 for(unsigned i=0;i<4096;i++)assert(vram[i]==0xa5);
 for(unsigned i=4096+width*height*4;i<capacity;i++)assert(vram[i]==0xa5);
 // Never fall back to CPU reads of a VRAM source, regardless of RAM policy.
 drains=barriers=0;
 assert(!r128_present_buffer(&native,(const uint32_t *)(vram+4096),width,&full,1,&fence));
 assert(!drains&&!barriers&&!locked);
 free(src);munmap(vram,capacity);
 puts("PASS: 24 full/sparse CPU presentations, padded strides, 8/16/32 bpp, clipping, VRAM guards, drain/lock/barrier and A/B bypass");
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.c').write_text(code)
 for diag,direct in [(0,0),(0,1),(1,1)]:
  subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
   '-fno-pie','-no-pie',f'-DDIAG={diag}',f'-DDIRECT={direct}','-I',str(ROOT),str(p/'test.c'),'-o',str(p/'test')],check=True)
  subprocess.run([str(p/'test')],check=True)
