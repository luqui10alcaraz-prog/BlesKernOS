#!/usr/bin/env python3
"""Gen2 production allocation, ABI transfers and packet validation (not a GPU emulator)."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
s=(root/'kernel/drivers/graphics/intel_gma9xx_dvr.c').read_text()
start=s.index('static bool gma_uncached_range(');end=s.index('\n}',start)+2
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include <math.h>
#define TYPES_H
#define PACKED __attribute__((packed))
#include "kernel/include/gfx3d_driver.h"
#define kmemset memset
static unsigned copies_cpu;
static void *host_memcpy(void *d,const void *s,size_t n){copies_cpu++;return memcpy(d,s,n);}
#define kmemcpy host_memcpy
#define kprintf printf
#define ALIGN_UP(v,a) (((v)+(a)-1U)&~((a)-1U))
#define GMA_OWNED_BYTES (8U*1024U*1024U)
#define INTEL_GMA_TRACE 0
#define INTEL_GMA_CPU_PRESENT 0
static struct {bool accel,active,pending,surface_accel,dma_fault,pipe_b;uint8_t *aperture;void *owned_raw,*hws_raw,*hws;uint32_t owned_offset,owned_bytes,fb_offset,ring_offset,fence;
 uint32_t presents,upload_bytes,draws,vertices,resident_copies,state_hits;
 volatile uint32_t *ring;uint32_t ring_tail;
 gfx_info_t mode;struct {unsigned generation;} *chip;} g_gma;
/* Low-address static allocation models the supervisor identity heap.
 * Host tests are linked -no-pie; physical DMA is never emulated. */
static uint8_t overlay_heap[8192U+64U] __attribute__((aligned(4096)));
static bool overlay_heap_live,overlay_fail_alloc,overlay_fail_owner,overlay_fail_subsystem;
#define MM_SUBSYSTEM_DRIVER 7U
static void *kmalloc(size_t n){
 assert(n==8192U && !overlay_heap_live);
 if(overlay_fail_alloc)return NULL;
 memset(overlay_heap,0xa5,sizeof overlay_heap);
 overlay_heap_live=true;return overlay_heap+32;
}
static void kfree(void *p){assert(overlay_heap_live&&p==overlay_heap+32);overlay_heap_live=false;}
static bool mm_set_allocation_owner(void *p,uint32_t owner){assert(p==overlay_heap+32&&owner==0);return !overlay_fail_owner;}
static bool mm_set_allocation_subsystem(void *p,uint8_t subsystem){assert(p==overlay_heap+32&&subsystem==MM_SUBSYSTEM_DRIVER);return !overlay_fail_subsystem;}
static unsigned overlay_cache_prepares;
static bool gma_overlay_cache_prepare(const void *page,uint32_t physical){
 assert(overlay_heap_live&&page==overlay_heap+4096&&physical==(uintptr_t)page&&!(physical&4095U));
 overlay_cache_prepares++;return true;
}
static unsigned map_calls,emits,last_count,waits;static uint32_t last[512];
static bool fail_wait;
static bool paging_kernel_mmio_uncached(uint32_t address,uint32_t length){
 assert(length && (address>>22)==((address+length-1)>>22));map_calls++;return true;
}
'''+s[start:end]+'\n'+'\n'.join(line for line in s.splitlines() if line.startswith('#define GMA_') and not line.startswith(('#define GMA_OWNED_BYTES','#define GMA_LOCKED')))+r'''
static void gma3_invalidate_state(void);
static bool defer_scanout,defer_all_blt;
static uint32_t queued_blt[32][10];static unsigned queued_count;
static void host_apply_blt(const uint32_t *words){
 /* Interpret only XY BLTs to check the production 2D path's addresses and
  * untouched pixels. This is a memory model, not Intel hardware emulation. */
 if(g_gma.aperture && (words[0]>>29)==2U){
  unsigned op=(words[0]>>22)&127U,bpp=((words[1]>>24)&3U)==3U?4U:2U;
  unsigned pitch=words[1]&65535U,x=words[2]&65535U,y=words[2]>>16;
  unsigned right=words[3]&65535U,bottom=words[3]>>16;
  assert((op==0x50U || op==0x53U) && right>x && bottom>y);
  for(unsigned row=y;row<bottom;row++)for(unsigned col=x;col<right;col++){
   uint64_t dst=(uint64_t)words[4]+row*pitch+col*bpp;assert(dst+bpp<=GMA_OWNED_MAX_BYTES);
   if(op==0x50U)memcpy(g_gma.aperture+dst,&words[5],bpp);
   else {
    uint64_t src=(uint64_t)words[7]+((words[5]>>16)+row-y)*words[6]+
     ((words[5]&65535U)+col-x)*bpp;assert(src+bpp<=GMA_OWNED_MAX_BYTES);
    memcpy(g_gma.aperture+dst,g_gma.aperture+src,bpp);
   }
  }
 }
}
static bool gma_emit(const uint32_t *words,uint32_t count){
 assert(count && count<=512 && !(count&1U));
 g_gma.pending=true;
 if((words[0]>>29)==2U)gma3_invalidate_state();
 if(count!=2){memcpy(last,words,count*4);last_count=count;emits++;}
 if((words[0]>>29)==2U && (defer_all_blt ||
    (defer_scanout && ((words[0]>>22)&127U)==0x53U && words[4]==g_gma.fb_offset))){
  assert((count==8 || count==10) && queued_count<32);
  memcpy(queued_blt[queued_count++],words,count*4U);
 }else host_apply_blt(words);
 return true;
}
static bool gma_wait_idle(void){
 waits++;
 if(fail_wait)return false;
 for(unsigned i=0;i<queued_count;i++)host_apply_blt(queued_blt[i]);
 queued_count=0;return true;
}
static void gma_stop_accel(const char *why){(void)why;gma3_invalidate_state();g_gma.dma_fault=true;g_gma.accel=false;g_gma.surface_accel=false;g_gma.pending=false;}
static bool gfx3d_register_driver(const gfx3d_driver_ops_t *ops);
'''
# The production prototype is external, so the mock uses external linkage too.
code=code.replace('static bool gfx3d_register_driver(', 'bool gfx3d_register_driver(')
for signature in ['static bool gma_color_blt(', 'static bool gma_copy_between(', 'static bool gma_copy_blt(', 'static bool gma_clip(']:
 start=s.index(signature);end=s.index('\n}',start)+2
 code+=s[start:end]+'\n'
start=s.index('static uint32_t gma_arena_budget(');end=s.index('\n}',start)+2
code+=s[start:end]+'\n'
code+=r'''
static bool space_ok=true;static unsigned tail_writes;
static bool gma_ring_space(uint32_t bytes){assert(bytes<=GMA_RING_SIZE-GMA_RING_GUARD);return space_ok;}
static void gma_write(uint32_t reg,uint32_t value){assert(reg==GMA_RING_TAIL && value<GMA_RING_SIZE);tail_writes++;}
'''
start=s.index('static bool gma_emit(');end=s.index('\n}',start)+2
code+=s[start:end].replace('static bool gma_emit(', 'static bool gma_ring_emit(')+'\n'
a=s.index('#define GMA_LOCKED(');b=s.index('static void gma_cursor_flush(',a)
code+=r'''
static unsigned lock_depth,acquires,gma_engine_mutex;
static void kmutex_lock(unsigned *m){(void)m;assert(!lock_depth);lock_depth++;acquires++;}
static void kmutex_unlock(unsigned *m){(void)m;assert(lock_depth==1);lock_depth--;}
static const gfx3d_driver_ops_t *registered;
''' +s[a:b]+'\n'
code+='static bool gma2_reclaim_staging(void);\n'
code+='#include "kernel/drivers/graphics/intel_i830_3d.inc"\n'
code+='#include "kernel/drivers/graphics/intel_i830_2d.inc"\n'
start=s.index('static bool gma_blt(');end=s.index('\n}',start)+2
code+=s[start:end]+'\n'
code+=r'''
/* Exercise the production benchmark's readback checks through the production
 * Gen2 callbacks. BLT is modeled above; triangles intentionally are NOT. The
 * benchmark must reject the missing rasterization instead of claiming PASS. */
static bool host_clock=true,host_gpu=true;
static void host_log(const char *format,...){(void)format;}
#undef kprintf
#define kprintf host_log
bool acpi_pm_read(uint32_t *p){static uint32_t counter;*p=counter+=100;return host_clock;}
bool acpi_pm_init(void){return host_clock;}
uint32_t acpi_pm_mask(void){return 0xffffff;}
uint32_t pit_get_ticks(void){return 0;}
uint32_t pit_get_frequency_hz(void){return 1000;}
bool gfx3d_available(void){return host_gpu;}
uint32_t gfx3d_capabilities(void){return GMA3_CAPS;}
const char *gfx3d_driver_name(void){return "host mock, NOT hardware";}
bool gfx3d_surface_create(const gfx3d_surface_desc_t *d,uint32_t *h){return gma3_create(d,h);}
bool gfx3d_surface_destroy(uint32_t h){return gma3_destroy(h);}
bool gfx3d_surface_upload(uint32_t h,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r){return gma3_upload(h,p,pitch,r);}
bool gfx3d_surface_download(uint32_t h,uint32_t *p,uint32_t pitch,const gfx_rect_t *r){return gma3_download(h,p,pitch,r);}
bool gfx3d_surface_clear(uint32_t h,uint32_t c,uint32_t *f){return gma3_clear(h,c,f);}
bool gfx3d_surface_composite(uint32_t a,uint32_t b,const gfx3d_composite_t *op,uint32_t *f){return gma3_composite(a,b,op,f);}
bool gfx3d_begin(uint32_t h,uint32_t c,float z,uint32_t f){return gma3_begin(h,c,z,f);}
bool gfx3d_draw_triangles(uint32_t h,uint32_t t,const gfx3d_vertex_t *v,uint32_t n,uint32_t flags,uint32_t *f){return gma3_draw(h,t,v,n,flags,f);}
bool gfx3d_end(uint32_t h,uint32_t *f){return gma3_end(h,f);}
bool gfx3d_wait_fence(uint32_t f){return gma3_wait(f);}
#define kmalloc malloc
#define kfree free
#include "programs/gfxdiag_bench.inc"
static void gma_cursor_restore(void){}
static void gma_restore_ring(void){}
static uint32_t gma_read(uint32_t reg){(void)reg;return 0;}
static void gma_unmap_owned(void){g_gma.owned_raw=NULL;}
'''
start=s.index('static void gma_stop_accel(');end=s.index('\n}',start)+2
code+=s[start:end].replace('gma_stop_accel(', 'gma_test_stop_accel(')+'\n'
start=s.index('static void gma_disable(');end=s.index('\n}',start)+2
code+=s[start:end].replace('gma_disable(', 'gma_test_disable(').replace('gma_stop_accel(', 'gma_test_stop_accel(')+'\n'
code+=r'''
bool gfx3d_register_driver(const gfx3d_driver_ops_t *ops){
 registered=ops;
 assert(ops->depth_upload && ops->depth_download && ops->draw_triangles && ops->selftest);
 assert((ops->capabilities&GFX3D_CAP_TEXTURES) && ops->surface_upload_region);return true;
}
int main(void){
 uint32_t ring[GMA_RING_SIZE/4U]={0},packet[4]={11,22,33,44};
 g_gma.ring=ring;g_gma.ring_tail=GMA_RING_SIZE-8U;g_gma.accel=true;
 assert(gma_ring_emit(packet,4) && g_gma.ring_tail==8U && tail_writes==1);
 assert(ring[GMA_RING_SIZE/4U-2U]==11 && ring[GMA_RING_SIZE/4U-1U]==22 && ring[0]==33 && ring[1]==44);
 assert(!gma_ring_emit(packet,3) && !gma_ring_emit(packet,UINT32_MAX-1U));
 space_ok=false;assert(!gma_ring_emit(packet,4) && tail_writes==1 && g_gma.ring_tail==8U);
 space_ok=true;g_gma.accel=false;assert(!gma_ring_emit(packet,4));g_gma.pending=false;
 assert(gma_uncached_range(0xe7800000U,8U*1024*1024) && map_calls==2);
 assert(gma_uncached_range(0xe03ff000U,8192) && map_calls==4);
 assert(!gma_uncached_range(0xfffff000U,8192));
 g_gma.mode.bpp=32;
 assert(gma_color_blt(4096,128,1,2,3,4,0xff123456));
 assert(last[0]==0x54300004U && last[1]==0x03cc0080U && last[4]==4096 && last[5]==0xff123456U);
 assert(gma_copy_blt(4096,128,1,2,3,4,5,6));assert(last[0]==0x54f00006U && last[6]==128 && last[7]==4096);
 g_gma.mode.bpp=16;assert(gma_color_blt(4096,64,0,0,8,8,0x1234));
 assert(last[0]==0x54000004U && last[1]==0x01cc0040U);
 g_gma.mode.bpp=32;
 g_gma.accel=g_gma.active=true;g_gma.aperture=calloc(1,GMA_OWNED_MAX_BYTES);assert(g_gma.aperture);
 g_gma.owned_raw=g_gma.aperture;g_gma.owned_bytes=GMA_OWNED_BYTES;
 gfx3d_surface_desc_t d={31,17,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 uint32_t h;
 assert(gma_arena_budget(64U<<20,32U<<20,false)==8U<<20);
 assert(gma_arena_budget(64U<<20,20U<<20,true)==4U<<20);
 assert(!gma_arena_budget(24U<<20,20U<<20,true));
 assert(gma_arena_budget(256U<<20,128U<<20,false)==8U<<20);
 assert(gma_arena_budget(256U<<20,128U<<20,true)==16U<<20);
 gfx3d_surface_desc_t wide={2048,1536,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_WINDOW|GFX3D_SURFACE_RENDER_TARGET};
 assert(!gma3_create(&wide,&h) && !h);
 g_gma.owned_bytes=GMA_OWNED_MAX_BYTES;
 assert(gma3_create(&wide,&h) && gma3_get(h)->pages==3072U);
 assert(gma3_destroy(h));
 g_gma.owned_bytes=GMA_OWNED_MIN_BYTES;
 wide.width=1024;wide.height=768;
 assert(gma3_create(&wide,&h));
 uint32_t other;assert(!gma3_create(&wide,&other) && !other);
 assert(gma3_destroy(h));
 g_gma.owned_bytes=GMA_OWNED_BYTES;
 assert(gma3_create(&d,&h));gma3_surface *surface=gma3_get(h);
 printf("HOST adaptive arena: 4/8/16 MiB limits and 12 MiB render target verified\n");
 assert(surface && surface->offset>=18U*4096 && surface->depth+surface->zpitch*d.height<=GMA_OWNED_BYTES);
 uint32_t pixels[37*17],copy[37*17];
 for(unsigned i=0;i<37*17;i++)pixels[i]=0xff000000U+i;
 memset(copy,0,sizeof copy);assert(gma3_upload(h,pixels,37,NULL));assert(gma3_download(h,copy,37,NULL));
 for(unsigned y=0;y<17;y++)for(unsigned x=0;x<31;x++)assert(copy[y*37+x]==pixels[y*37+x]);
 uint16_t z[37*17],zc[37*17];for(unsigned i=0;i<37*17;i++)z[i]=(uint16_t)i;
 memset(zc,0,sizeof zc);assert(gma3_depth_upload(h,z,37,NULL));assert(gma3_depth_download(h,zc,37,NULL));
 for(unsigned y=0;y<17;y++)for(unsigned x=0;x<31;x++)assert(zc[y*37+x]==z[y*37+x]);
 assert(!gma3_depth_download(h,zc,30,NULL));
 gfx_rect_t invalid={1,0,31,17};assert(!gma3_upload(h,pixels,37,&invalid));
 gfx3d_vertex_t v[3]={{2,2,.5f,1,0xff123456,0,0},{20,2,.5f,1,0xff123456,0,0},{2,15,.5f,1,0xff123456,0,0}};
 assert(gma3_draw(h,0,v,3,GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE,NULL));
 unsigned prim=0,buffers=0;
 for(unsigned i=0;i<last_count;i++){
  if(last[i]==0x7f00000bU){prim++;assert(last[i+4]==0xff123456U);}
  if(last[i]==0x7d8e0001U){buffers++;assert(last[i+2]==(buffers==1?surface->offset:surface->depth));}
 }
 assert(prim==1 && buffers==2);
 unsigned full_packet=last_count;
 assert(gma3_draw(h,0,v,3,GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE,NULL));
 assert(last_count==16 && g_gma.state_hits==1);
 printf("HOST structural comparison: first draw=%u DWORDs, cached draw=%u DWORDs; not a GPU timing\n",full_packet,last_count);
 assert(gma3_clear(h,0xff010203U,NULL) && !gma3_state_valid);
 assert(gma3_draw(h,0,v,3,GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE,NULL) && last_count>16);
 gfx3d_vertex_t many[99];for(unsigned i=0;i<99;i++)many[i]=v[i%3];
 unsigned batches=emits;assert(gma3_draw(h,0,many,99,0,NULL) && emits==batches+2);
 /* The host deliberately cannot rasterize triangles, so admission must fail.
  * Force the gate only to test the experimental ordering/control path. */
 assert(!gma3_async_selftest() && !gma3_async_ready);
 uint32_t fence=99;
 unsigned sync_waits=waits;
 assert(gma3_draw(h,0,v,3,0,&fence) && !fence && waits==sync_waits+1U);
 if(INTEL_GMA_ASYNC_DRAW) {
  gma3_async_ready=true;
  sync_waits=waits;
  for(unsigned i=0;i<32;i++)assert(gma3_draw(h,0,v,3,0,&fence) && fence && g_gma.pending);
  assert(waits==sync_waits);
  assert(gma3_end(h,&fence) && fence && waits==sync_waits);
  assert(gma3_wait(fence) && !g_gma.pending && waits==sync_waits+1U);
  printf("HOST ordered draw: 32 submissions, one idle wait (vs 32 synchronous waits)\n");
  sync_waits=waits;
  assert(gma3_draw(h,0,v,3,0,&fence) && fence);
  assert(gma3_download(h,copy,37,NULL) && waits==sync_waits+1U && !g_gma.pending);
  assert(gma3_draw(h,0,v,3,0,&fence) && fence);
  assert(gma3_upload(h,pixels,37,NULL) && waits==sync_waits+2U && !g_gma.pending);
  assert(gma3_draw(h,0,v,3,0,&fence) && fence);
  assert(gma3_depth_download(h,zc,37,NULL) && waits==sync_waits+3U);
  assert(gma3_draw(h,0,v,3,0,&fence) && fence);
  assert(gma3_draw(h,0,v,3,0,NULL) && waits==sync_waits+4U && !g_gma.pending);
  uint32_t temporary;assert(gma3_create(&d,&temporary));
  assert(gma3_draw(temporary,0,v,3,0,&fence) && fence);
  assert(gma3_destroy(temporary) && waits==sync_waits+6U && !g_gma.pending);
  gma3_async_ready=false;
 }
 unsigned before=emits;
 assert(!gma3_draw(h,1,v,3,0,NULL));assert(!gma3_draw(h,0,v,2,0,NULL));
 v[2].x=NAN;assert(!gma3_draw(h,0,v,3,0,NULL));v[2].x=2;v[2].z=INFINITY;
 assert(!gma3_draw(h,0,v,3,0,NULL));assert(emits==before);
 uint32_t old=h;assert(gma3_destroy(h));assert(gma3_create(&d,&h) && h!=old && !gma3_get(old));assert(gma3_destroy(h));
 uint32_t handles[GMA3_SURFACE_MAX];for(unsigned i=0;i<GMA3_SURFACE_MAX;i++)assert(gma3_create(&d,&handles[i]));
 assert(GMA3_SURFACE_MAX==128U);
 for(unsigned i=0;i<GMA3_SURFACE_MAX;i++){
  assert((handles[i]&GMA3_SLOT_MASK)==i);
  assert(gma3_get(handles[i])==&gma3_surfaces[i]);
  assert(!gma3_get(handles[i]^0x80000000U));
  assert(!gma3_get(handles[i]+(1U<<GMA3_SLOT_BITS)));
 }
 assert(!gma3_get(0) && !gma3_get(UINT32_MAX));
 gma3_arena_stats arena=gma3_arena_snapshot();
 assert(arena.slots==128U && arena.free_pages==gma3_page_limit()-GMA3_FIRST_PAGE-256U);
 assert(arena.largest==arena.free_pages && arena.extents==1U);
 uint32_t slot_rejects=gma3_reject_slots;
 h=99;assert(!gma3_create(&d,&h) && !h && gma3_reject_slots==slot_rejects+1U);
 for(unsigned i=0;i<GMA3_SURFACE_MAX;i++)assert(gma3_destroy(handles[i]));
 arena=gma3_arena_snapshot();assert(!arena.slots && arena.free_pages==gma3_page_limit()-GMA3_FIRST_PAGE);
 printf("HOST 128 live surfaces; descriptor exhaustion distinguished from free-page exhaustion\n");
 /* Reuse, stale operation rejection, and reset across both descriptor paths. */
 for(unsigned i=0;i<GMA3_SURFACE_MAX;i++)assert(!gma3_get(handles[i]));
 assert(gma3_create(&d,&h) && (h&GMA3_SLOT_MASK)==(handles[0]&GMA3_SLOT_MASK));
 before=emits;
 assert(!gma3_clear(handles[0],0xffabcdefU,NULL) && !gma3_destroy(handles[0]));
 assert(emits==before && gma3_get(h));
 uint32_t reset_handle=h;
 gma3_reset();assert(!gma3_get(reset_handle));
 assert(gma3_create(&d,&h) && h!=reset_handle && !gma3_get(reset_handle));
 assert(gma3_destroy(h));
 g_gma.mode.width=64;g_gma.mode.height=48;g_gma.mode.pitch=320;gma3_texture_ready=true;
 gfx3d_surface_desc_t scan={64,48,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW|GFX3D_SURFACE_SCANOUT};
 uint32_t scan_old,scan_new;
 assert(gma3_create(&scan,&scan_old) && gma3_get(scan_old)->scanout);
 gma2_reset_all();assert(!gma3_get(scan_old));
 gma3_texture_ready=true;
 assert(gma3_create(&scan,&scan_new) && scan_new!=scan_old && !gma3_get(scan_old));
 assert(gma3_destroy(scan_new));gma3_texture_ready=false;
 printf("HOST direct indexed lookup: all 128 slots, stale/forged handles rejected, reset generations retained\n");
 for(unsigned i=0;i<GMA3_PAGES/32;i++)assert(!gma3_pages[i]);
 d.width=65535;assert(!gma3_create(&d,&h));assert(gma3_register());
 unsigned locked_before=acquires;assert(!registered->surface_create(&d,&h));
 assert(acquires==locked_before+1 && !lock_depth);
 d.width=31;assert(registered->surface_create(&d,&h));assert(registered->surface_destroy(h));
 assert(acquires==locked_before+3 && !lock_depth);
 /* Native mip storage is not advertised until sampling is verified.
  * Exercise the private gate only in this host memory model. */
 uint32_t mr,mw,mh,mrows,mip;
 assert(gma3_mip_layout(256,256,9,8,&mr,&mw,&mh,&mrows) &&
        mr==510 && mw==1 && mh==1 && mrows==512);
 assert(gma3_mip_layout(64,32,7,6,&mr,&mw,&mh,&mrows) &&
        mr==64 && mw==1 && mh==1 && mrows==66);
 assert(!gma3_mip_layout(64,32,8,0,&mr,&mw,&mh,&mrows));
 assert(!gma3_mip_layout(63,32,6,0,&mr,&mw,&mh,&mrows));
 assert(!gma3_mip_layout(2048,2048,13,0,&mr,&mw,&mh,&mrows));
 d=(gfx3d_surface_desc_t){64,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC|GFX3D_SURFACE_MIP_LEVELS(7)};
 assert(!gma3_create(&d,&mip) && !mip);
 gma3_mip_ready=true;
 assert(gma3_create(&d,&mip));
 gma3_surface *ms=gma3_get(mip);
 assert(ms->mip_levels==7 && ms->pitch==256 && ms->pages==5 && !ms->depth && !ms->render_target);
 uint32_t *mdata=malloc(67U*32U*4U);assert(mdata);
 gfx3d_surface_desc_t mt={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 uint32_t mtarget;assert(gma3_create(&mt,&mtarget));
 v[2].z=.5f; /* Previous rejection test intentionally left infinity. */
 gma3_texture_ready=true;
 uint32_t mf=GFX3D_DRAW_TEXTURED|GFX3D_DRAW_MIPMAP_NEAREST;
 before=emits;
 assert(!gma3_draw(mtarget,mip,v,3,mf,NULL) && emits==before);
 assert(!gma3_draw(mtarget,0,v,3,GFX3D_DRAW_MIPMAP_NEAREST,NULL) && emits==before);
 for(unsigned l=0;l<7;l++) {
  assert(gma3_mip_layout(64,32,7,l,&mr,&mw,&mh,&mrows));
  for(unsigned i=0;i<67U*32U;i++)mdata[i]=0xff000000U|(l<<20)|i;
  assert(registered->surface_upload_mip(mip,l,mdata,67U));
  assert(ms->mip_uploaded==((1U<<(l+1U))-1U));
  if(l<6U){before=emits;assert(!gma3_draw(mtarget,mip,v,3,mf,NULL) && emits==before);}
  for(unsigned y=0;y<(mh<2U?2U:mh);y++)
   for(unsigned x=0;x<64;x++)
    assert(((uint32_t *)(g_gma.aperture+ms->offset))[((mr+y)*64U)+x]==
      (y<mh && x<mw?mdata[y*67U+x]:0U));
 }
 unsigned mwait=waits;
 assert(!registered->surface_upload_mip(mip,7,mdata,67));
 assert(!registered->surface_upload_mip(mip,0,mdata,63));
 assert(!registered->surface_upload_mip(mip,1,mdata,0xffffffffU));
 assert(waits==mwait && ms->mip_uploaded==127U);
 /* Updating the base must not overwrite any lower level. */
 uint32_t tail=((uint32_t *)(g_gma.aperture+ms->offset))[64U*64U];
 memset(mdata,0,67U*32U*4U);
 assert(registered->surface_upload_mip(mip,0,mdata,67U));
 assert(((uint32_t *)(g_gma.aperture+ms->offset))[64U*64U]==tail);
 /* Compare complete production sampler packets, including disabling mip
  * filtering when the same texture is drawn without the mip flag. */
 for(unsigned mode=0;mode<3U;mode++) {
  uint32_t flags=mode==2U?GFX3D_DRAW_TEXTURED:mf|(mode?GFX3D_DRAW_LINEAR:0U);
  assert(gma3_draw(mtarget,mip,v,3,flags,NULL));
  uint32_t want=mode==2U?0U:((uint32_t)MIPFILTER_NEAREST<<30)|(6U<<5)|
       (mode?((uint32_t)FILTER_LINEAR<<26)|((uint32_t)FILTER_LINEAR<<28):0U);
  bool found=false;
  for(unsigned j=0;j+4<last_count;j++)
   if(last[j]==(_3DSTATE_LOAD_STATE_IMMEDIATE_2|LOAD_TEXTURE_MAP0|4U)){
    assert(last[j+4]==want);found=true;
   }
  assert(found);
 }
 gma3_mip_ready=false;before=emits;
 assert(!gma3_draw(mtarget,mip,v,3,mf,NULL) && emits==before);
 assert(gma3_draw(mtarget,mip,v,3,GFX3D_DRAW_TEXTURED,NULL));
 free(mdata);assert(gma3_destroy(mip) && gma3_destroy(mtarget));
 /* A host without triangle rasterization must never admit native LOD. */
 assert(!gma3_mip_selftest() && !gma3_mip_ready);
 gma3_texture_ready=false;gma3_mip_ready=true;
 printf("HOST native mip filter packets, incomplete chain rejection, state switch and failed admission PASS\n");
 d.flags|=GFX3D_SURFACE_RENDER_TARGET;
 assert(!gma3_create(&d,&mip));
 d.flags=GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_MIP_LEVELS(8);
 assert(!gma3_create(&d,&mip));
 d.flags=GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_MIP_LEVELS(7);d.width=63;
 assert(!gma3_create(&d,&mip));
 gma3_mip_ready=false;
 printf("HOST mip storage: 7 levels, 66 fixed-pitch rows, 5 pages, exact uploads/padding and bounds PASS\n");
 /* Existing texture path: validate real packet words and admission gating. */
 d=(gfx3d_surface_desc_t){32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 assert(gma3_create(&d,&h));uint32_t tex;
 d=(gfx3d_surface_desc_t){8,8,GFX3D_FORMAT_XRGB8888,GFX3D_SURFACE_TEXTURE};
 assert(gma3_create(&d,&tex));v[2].z=.5f;
 before=emits;assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED,NULL) && emits==before);
 gma3_texture_ready=true;
 assert(gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_LINEAR|GFX3D_DRAW_REPEAT_U,NULL));
 uint32_t state[128];unsigned n=gma3_state(state,gma3_get(h),gma3_get(tex),GFX3D_DRAW_LINEAR);
 bool map=false;for(unsigned i=0;i<n;i++)if(state[i]==(_3DSTATE_LOAD_STATE_IMMEDIATE_2|LOAD_TEXTURE_MAP0|4U)){
  map=true;assert(state[i+1]==gma3_get(tex)->offset);
  assert(state[i+2]==((7U<<TM0S1_HEIGHT_SHIFT)|(7U<<TM0S1_WIDTH_SHIFT)|MAPSURF_32BIT|MT_32BIT_XRGB8888));
  assert(state[i+4]==((FILTER_LINEAR<<TM0S3_MIN_FILTER_SHIFT)|(FILTER_LINEAR<<TM0S3_MAG_FILTER_SHIFT)));
 }assert(map);
 /* DECAL admission must fail in this non-rasterizing host model. */
 assert(!gma3_decal_selftest() && !gma3_decal_ready);
 uint32_t decal_flags=GFX3D_DRAW_TEXTURED|GFX3D_DRAW_TEXTURE_DECAL;
 before=emits;
 assert(!gma3_draw(h,tex,v,3,decal_flags,NULL) && emits==before);
 gma3_decal_ready=true;
 assert(!gma3_draw(h,0,v,3,GFX3D_DRAW_TEXTURE_DECAL,NULL) && emits==before);
 uint32_t rgba;d.format=GFX3D_FORMAT_ARGB8888;
 assert(gma3_create(&d,&rgba));
 for(unsigned i=0;i<2;i++) {
  uint32_t sample=i?rgba:tex;
  assert(gma3_draw(h,sample,v,3,decal_flags,NULL));
  uint32_t words[]={
   _3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_COLOR|ENABLE_TEXOUTPUT_WRT_SEL|DISABLE_TEX_CNTRL_STAGE|TEXOP_MODIFY_PARMS|TEXOP_LAST_STAGE|(i?TEXBLENDOP_BLEND:TEXBLENDOP_ARG1),
   _3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_ALPHA|ENABLE_TEXOUTPUT_WRT_SEL|TEXOP_MODIFY_PARMS|TEXBLENDOP_ARG1,
   _3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_COLOR|TEXBLEND_ARG1|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_TEXEL0,
   _3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_ALPHA|TEXBLEND_ARG1|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_DIFFUSE,
   _3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_COLOR|TEXBLEND_ARG0|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_TEXEL0|TEXBLENDARG_REPLICATE_ALPHA};
  for(unsigned k=0;k<5;k++) {
   bool found=false;for(unsigned j=0;j<last_count;j++)if(last[j]==words[k])found=true;
   assert(found==(k!=4 || i));
  }
 }
 /* Switching back to MODULATE must restore the ordinary color/alpha combiner. */
 assert(gma3_draw(h,rgba,v,3,GFX3D_DRAW_TEXTURED,NULL));
 bool restored=false;for(unsigned j=0;j<last_count;j++)if(last[j]==(
  _3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_ALPHA|ENABLE_TEXOUTPUT_WRT_SEL|TEXOP_MODIFY_PARMS|TEXBLENDOP_MODULATE))restored=true;
 assert(restored && gma3_destroy(rgba));gma3_decal_ready=false;
 printf("HOST DECAL RGB/RGBA packets, primary alpha, state switch and failed admission PASS\n");
 /* Host cannot rasterize: all three real admission tests must fail closed. */
 assert(!gma3_blend_test(GFX3D_CAP_BLEND_ADDITIVE,GFX3D_DRAW_BLEND_ADDITIVE,0xa060c0c0U));
 assert(!gma3_blend_test(GFX3D_CAP_BLEND_ADDITIVE_ONE,GFX3D_DRAW_BLEND_ADDITIVE|GFX3D_DRAW_PREMULTIPLIED,0xe080ffffU));
 assert(!gma3_blend_test(GFX3D_CAP_BLEND_MULTIPLY,GFX3D_DRAW_BLEND_MULTIPLY,0x30104048U));
 assert(!gma3_blend_caps);
 const uint32_t modes[]={0,GFX3D_DRAW_PREMULTIPLIED,GFX3D_DRAW_BLEND_ADDITIVE,
     GFX3D_DRAW_BLEND_ADDITIVE|GFX3D_DRAW_PREMULTIPLIED,GFX3D_DRAW_BLEND_MULTIPLY};
 const uint32_t sf[]={5,2,5,2,1},df[]={6,6,2,2,3};
 before=emits;
 for(unsigned i=2;i<5;i++)assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_BLEND|GFX3D_DRAW_TEXTURED|modes[i],NULL));
 assert(emits==before);
 /* Force the gate only to validate packets; actual rasterization is not modeled. */
 gma3_blend_caps=GFX3D_CAP_BLEND_ADDITIVE|GFX3D_CAP_BLEND_ADDITIVE_ONE|GFX3D_CAP_BLEND_MULTIPLY;
 for(unsigned i=0;i<5;i++) {
  assert(gma3_draw(h,tex,v,3,GFX3D_DRAW_BLEND|GFX3D_DRAW_TEXTURED|modes[i],NULL));
  uint32_t want=_3DSTATE_MODES_1_CMD|ENABLE_COLR_BLND_FUNC|ENABLE_SRC_BLND_FACTOR|
      SRC_BLND_FACT(sf[i])|ENABLE_DST_BLND_FACTOR|DST_BLND_FACT(df[i]);
  bool found=false;for(unsigned j=0;j<last_count;j++)if(last[j]==want)found=true;
  assert(found);
 }
 before=emits;
 assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_BLEND_ADDITIVE,NULL));
 assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_BLEND|GFX3D_DRAW_BLEND_MULTIPLY|GFX3D_DRAW_BLEND_ADDITIVE,NULL));
 assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_BLEND|GFX3D_DRAW_BLEND_MULTIPLY|GFX3D_DRAW_PREMULTIPLIED,NULL));
 assert(emits==before);
 gma3_blend_caps=GFX3D_CAP_BLEND_ADDITIVE;
 assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_BLEND|modes[3],NULL));
 assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_BLEND|modes[4],NULL));
 assert(emits==before);
 gma3_blend_caps=0;
 printf("HOST blend modes: independent admission, 5 exact factor packets, conflict rejection PASS\n");
 before=emits;v[2].u=NAN;assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED,NULL));
 v[2].u=0;v[2].rhw=0;assert(!gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED,NULL));
 v[2].rhw=1;assert(!gma3_draw(h,h,v,3,GFX3D_DRAW_TEXTURED,NULL) && emits==before);
 /* Packed YUV storage is private and physically gated. */
 assert(!gma3_video_selftest() && !gma3_video_ready);
 uint32_t video=0;
 assert(!gma3_video_create(8,4,1,&video)&&!video);
 gma3_video_ready=true;
 assert(!gma3_video_create(3,4,1,&video)&&!video);
 assert(!gma3_video_create(8,3,1,&video)&&!video);
 assert(!gma3_video_create(8,4,3,&video)&&!video);
 uint8_t vy[20*4];
 for(unsigned i=0;i<sizeof vy;i++)vy[i]=(uint8_t)(i+1);
 for(unsigned format=1;format<=2;format++){
  assert(gma3_video_create(8,4,format,&video));
  gma3_surface *vs=gma3_get(video);
  assert(vs->w==4&&vs->h==4&&vs->pitch==64&&vs->pages==1&&vs->yuv422==format);
  before=emits;
  assert(!gma3_draw(h,video,v,3,GFX3D_DRAW_TEXTURED,NULL)&&emits==before);
  assert(!gma3_video_upload(video,vy,15));
  assert(!gma3_video_upload(video,vy,0xffffffffU));
  assert(gma3_video_upload(video,vy,20));
  for(unsigned y=0;y<4;y++){
   uint8_t *row=(uint8_t *)(g_gma.aperture+vs->offset+y*64);
   assert(!memcmp(row,vy+y*20,16));
   for(unsigned x=16;x<64;x++)assert(!row[x]);
  }
  before=emits;
  assert(!gma3_draw(h,video,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_BLEND,NULL)&&emits==before);
  assert(gma3_draw(h,video,v,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_LINEAR,NULL));
  bool map=false,alpha=false;
  for(unsigned j=0;j+4<last_count;j++){
   if(last[j]==(_3DSTATE_LOAD_STATE_IMMEDIATE_2|LOAD_TEXTURE_MAP0|4U)){
    assert(last[j+1]==vs->offset);
    assert(last[j+2]==((3U<<TM0S1_HEIGHT_SHIFT)|(7U<<TM0S1_WIDTH_SHIFT)|MAPSURF_422|
          TM0S1_COLORSPACE_CONVERSION|(format==1?MT_422_YCRCB_NORMAL:MT_422_YCRCB_SWAPY)));
    assert(last[j+3]==((15U<<TM0S2_PITCH_SHIFT)|TM0S2_CUBE_FACE_ENA_MASK));
    map=true;
   }
   if(last[j]==(_3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_ALPHA|ENABLE_TEXOUTPUT_WRT_SEL|
       TEXOP_MODIFY_PARMS|TEXBLENDOP_ARG1))alpha=true;
  }
  assert(map&&alpha&&gma3_destroy(video));
 }
 assert(gma3_video_create(512,256,1,&video));
 assert(gma3_get(video)->pages==64U);
 assert(gma3_destroy(video));
 /* Public descriptor takes visible dimensions; padded upload and clipped
  * draw must never stretch padding or allow ordinary RGB operations. */
 gfx3d_surface_desc_t vd={320,240,GFX3D_FORMAT_YUY2,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC};
 assert(registered->surface_create(&vd,&video));
 gma3_surface *vs=gma3_get(video);
 assert(vs->video_w==320&&vs->video_h==240&&vs->w==256&&vs->h==256);
 uint8_t *video_frame=calloc(1,262144);assert(video_frame);
 gfx_rect_t video_dst={-16,-8,64,48},video_clip={0,0,32,32};
 before=emits;
 assert(!registered->video_draw(video,h,&video_dst,&video_clip,NULL)&&emits==before);
 assert(!registered->video_upload(video,video_frame,1024,262143));
 for(unsigned j=0;j<262144;j++)video_frame[j]=(uint8_t)(j*7U+(j>>10));
 unsigned video_copies=copies_cpu;
 assert(registered->video_upload(video,video_frame,1024,262144));
 assert(copies_cpu==video_copies+1);
 assert(!memcmp((const void *)(g_gma.aperture+vs->offset),video_frame,262144));
 printf("HOST packed video upload: contiguous 320x240 POT frame, 256 rows in one memcpy PASS\n");
 assert(!gma3_upload(video,(uint32_t*)video_frame,256,NULL));
 assert(!gma3_download(video,(uint32_t*)video_frame,256,NULL));
 assert(!gma3_clear(video,0,NULL)&&!gma3_present(video,NULL,NULL));
 assert(registered->video_draw(video,h,&video_dst,&video_clip,NULL));
 bool primitive=false;
 for(unsigned j=0;j+42<last_count;j++)if(last[j]==(_3DPRIMITIVE|PRIM_INLINE|PRIM3D_TRILIST|41U)){
  primitive=true;
  for(unsigned k=0;k<6;k++){
   gfx3d_vertex_t q;memcpy(&q,last+j+1+k*7,sizeof q);
   assert(q.x>=0&&q.x<=32&&q.y>=0&&q.y<=32);
   assert(fabsf(q.u-(q.x+16.0f)*5.0f/512.0f)<.00001f);
   assert(fabsf(q.v-(q.y+8.0f)*5.0f/256.0f)<.00001f);
  }
 }
 assert(primitive);
 before=emits;video_clip.x=100;
 assert(registered->video_draw(video,h,&video_dst,&video_clip,NULL)&&emits==before);
 assert(!registered->video_draw(h,h,&video_dst,&video_clip,NULL));
 free(video_frame);assert(gma3_destroy(video));
 vd.flags|=GFX3D_SURFACE_RENDER_TARGET;
 assert(!registered->surface_create(&vd,&video));
 gma3_video_ready=false;vd.flags=GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC;
 assert(!registered->surface_create(&vd,&video));
 assert(gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED,NULL));
 printf("HOST public packed video: visible crop, bounded bytes, clipped UV, RGB rejection and offscreen draw PASS\n");
 printf("HOST packed video: YUY2/UYVY storage, 512x256 256 KiB, CSC packets, alpha state, gate and bounds PASS\n");
 /* Private dual-texture path: no public capability, independent map state. */
 assert(!gma3_dual_selftest() && !gma3_dual_ready);
 gfx3d_surface_desc_t second_desc={4,4,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE};
 uint32_t second;assert(gma3_create(&second_desc,&second));
 gma3_vertex2 dual[42];
 for(unsigned i=0;i<42;i++)dual[i]=(gma3_vertex2){v[i%3],.75f,.25f};
 before=emits;
 assert(!gma3_draw_dual(h,tex,second,dual,3,0,0,NULL) && emits==before);
 gma3_dual_ready=true;
 assert(!gma3_draw_dual(h,tex,h,dual,3,0,0,NULL));
 assert(!gma3_draw_dual(h,tex,second,dual,3,0,GFX3D_DRAW_BLEND,NULL));
 dual[2].u1=NAN;assert(!gma3_draw_dual(h,tex,second,dual,3,0,0,NULL));
 dual[2].u1=.75f;
 assert(emits==before);
 unsigned dual_lock=acquires;
 assert(registered->draw_triangles_dual(h,tex,second,dual,3,GFX3D_DRAW_REPEAT_U,GFX3D_DRAW_LINEAR|GFX3D_DRAW_REPEAT_V,NULL));
 assert(acquires==dual_lock+1U && !lock_depth);
 uint32_t expect_dual[]={
  _3DSTATE_VFT0_CMD|VFT0_DIFFUSE|VFT0_XYZW|VFT0_TEX_COUNT(2),
  _3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_COLOR|ENABLE_TEXOUTPUT_WRT_SEL|DISABLE_TEX_CNTRL_STAGE|TEXOP_MODIFY_PARMS|TEXBLENDOP_MODULATE,
  _3DSTATE_MAP_BLEND_OP_CMD(1)|TEXPIPE_COLOR|ENABLE_TEXOUTPUT_WRT_SEL|DISABLE_TEX_CNTRL_STAGE|TEXOP_MODIFY_PARMS|TEXOP_LAST_STAGE|TEXBLENDOP_MODULATE,
  _3DSTATE_MAP_BLEND_ARG_CMD(1)|TEXPIPE_COLOR|TEXBLEND_ARG1|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_CURRENT,
  _3DSTATE_MAP_BLEND_ARG_CMD(1)|TEXPIPE_COLOR|TEXBLEND_ARG2|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_TEXEL1,
  _3DSTATE_LOAD_STATE_IMMEDIATE_2|(LOAD_TEXTURE_MAP0<<1)|4U,
  _3DSTATE_MAP_TEX_STREAM_CMD|MAP_UNIT(1)|DISABLE_TEX_STREAM_BUMP|ENABLE_TEX_STREAM_COORD_SET|TEX_STREAM_COORD_SET(1)|ENABLE_TEX_STREAM_MAP_IDX|TEX_STREAM_MAP_IDX(1),
  _3DPRIMITIVE|PRIM_INLINE|PRIM3D_TRILIST|26U};
 for(unsigned k=0;k<sizeof(expect_dual)/sizeof(expect_dual[0]);k++){
  bool found=false;
  for(unsigned j=0;j<last_count;j++)if(last[j]==expect_dual[k]){
   found=true;
   if(k==5){assert(last[j+1]==gma3_get(second)->offset);assert(last[j+4]==((1U<<26)|(1U<<28)));}
   if(k==7){assert(last[j+8]==0x3f400000U && last[j+9]==0x3e800000U);}
  }
  assert(found);
 }
 assert(!gma3_state_valid);
 before=emits;assert(gma3_draw_dual(h,tex,second,dual,42,0,0,NULL) && emits==before+2U);
 assert(gma3_draw(h,tex,v,3,GFX3D_DRAW_TEXTURED,NULL));
 bool single=false;
 for(unsigned j=0;j<last_count;j++)if(last[j]==(
  _3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_COLOR|ENABLE_TEXOUTPUT_WRT_SEL|DISABLE_TEX_CNTRL_STAGE|TEXOP_MODIFY_PARMS|TEXOP_LAST_STAGE|TEXBLENDOP_MODULATE))single=true;
 assert(single);
 /* Test mixed chains with different level counts, all sampler combinations. */
 gma3_mip_ready=true;
 assert(!gma3_dual_mip_selftest() && !gma3_dual_mip_ready);
 uint32_t ma,mb,mp[64]={0};
 gfx3d_surface_desc_t md={8,8,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_MIP_LEVELS(4)};
 assert(gma3_create(&md,&ma));md.width=md.height=4;md.flags=GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_MIP_LEVELS(3);
 assert(gma3_create(&md,&mb));
 const uint32_t mflag=GFX3D_DRAW_MIPMAP_NEAREST;
 before=emits;
 assert(!gma3_draw_dual(h,ma,mb,dual,3,mflag,mflag,NULL)&&emits==before);
 gma3_dual_mip_ready=true;
 for(unsigned l=0;l<4;l++)assert(gma3_upload_mip(ma,l,mp,8U>>l));
 for(unsigned l=0;l<2;l++)assert(gma3_upload_mip(mb,l,mp,4U>>l));
 before=emits;assert(!gma3_draw_dual(h,ma,mb,dual,3,mflag,mflag,NULL)&&emits==before);
 assert(gma3_upload_mip(mb,2,mp,1));
 for(unsigned mode=0;mode<4;mode++){
   uint32_t f0=(mode&1U)?mflag:0U,f1=GFX3D_DRAW_LINEAR|((mode&2U)?mflag:0U);
   assert(gma3_draw_dual(h,ma,mb,dual,3,f0,f1,NULL));
   unsigned seen=0;
   for(unsigned j=0;j+4<last_count;j++){
     if(last[j]==(_3DSTATE_LOAD_STATE_IMMEDIATE_2|LOAD_TEXTURE_MAP0|4U)){
       assert(last[j+4]==(f0?((1U<<30)|(3U<<5)):0U));seen|=1U;
     }
     if(last[j]==(_3DSTATE_LOAD_STATE_IMMEDIATE_2|(LOAD_TEXTURE_MAP0<<1)|4U)){
       assert(last[j+4]==((1U<<26)|(1U<<28)|((f1&mflag)?((1U<<30)|(2U<<5)):0U)));seen|=2U;
     }
   }
   assert(seen==3);
 }
 gma3_dual_mip_ready=false;gma3_mip_ready=false;
 assert(gma3_destroy(ma)&&gma3_destroy(mb));
 printf("HOST dual mip: independent chains and four sampler modes, incomplete chain/gate rejection PASS\n");
 gma3_dual_ready=false;assert(gma3_destroy(second));
 printf("HOST dual maps: 2-stage combiner, 9-DWORD vertices, 42-vertex split, invalid state and single restore PASS\n");
 assert(gma3_destroy(tex) && gma3_destroy(h));
 /* Real Mesa drawable descriptor: 320x240 must render without requiring a
  * power-of-two texture. Sampling the same NPOT storage remains unsupported. */
 d=(gfx3d_surface_desc_t){320,240,GFX3D_FORMAT_ARGB8888,
  GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC};
 uint32_t drawable;assert(gma3_create(&d,&drawable) && gma3_get(drawable)->depth);
 assert(gma3_draw(drawable,0,v,3,GFX3D_DRAW_DEPTH_TEST,NULL));
 d=(gfx3d_surface_desc_t){32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 assert(gma3_create(&d,&h));before=emits;
 assert(!gma3_draw(h,drawable,v,3,GFX3D_DRAW_TEXTURED,NULL) && emits==before);
 assert(gma3_destroy(drawable) && gma3_destroy(h));
 d=(gfx3d_surface_desc_t){320,240,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE};
 assert(!gma3_create(&d,&h));
 /* Vision's color-only window caches must not consume a Z16 allocation.
  * Compare identical dimensions and preserve the legacy 3D target contract. */
 d=(gfx3d_surface_desc_t){1024,768,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW};
 assert(gma3_create(&d,&h));surface=gma3_get(h);
 assert(surface->render_target && !surface->depth && !surface->zpitch && surface->pages==768U);
 uint32_t window_pages=surface->pages;
 assert(gma3_clear(h,0xff123456U,NULL));
 assert(gma3_begin(h,0xff123456U,1.0f,GFX3D_DRAW_CLEAR_COLOR));
 assert(gma3_draw(h,0,v,3,0,NULL));
 before=emits;
 assert(!gma3_begin(h,0,1.0f,GFX3D_DRAW_CLEAR_COLOR|GFX3D_DRAW_CLEAR_DEPTH));
 assert(!gma3_begin(h,0,1.0f,GFX3D_DRAW_DEPTH_TEST));
 assert(!gma3_draw(h,0,v,3,GFX3D_DRAW_DEPTH_TEST,NULL));
 assert(!gma3_draw(h,0,v,3,GFX3D_DRAW_DEPTH_WRITE,NULL));
 assert(!gma3_draw(h,0,v,3,GFX3D_DRAW_CLEAR_DEPTH,NULL));
 assert(!gma3_depth_upload(h,z,37,&(gfx_rect_t){0,0,31,17}));
 assert(!gma3_depth_download(h,zc,37,&(gfx_rect_t){0,0,31,17}));
 assert(emits==before && gma3_destroy(h));
 d.flags|=GFX3D_SURFACE_DEPTH;
 assert(gma3_create(&d,&h) && gma3_get(h)->depth && gma3_get(h)->pages==1152U);
 printf("HOST window allocation: %u -> %u pages, saved %u KiB per 1024x768 target\n",gma3_get(h)->pages,window_pages,(gma3_get(h)->pages-window_pages)*4U);
 assert(gma3_destroy(h));
 d=(gfx3d_surface_desc_t){128,128,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC|GFX3D_SURFACE_WINDOW};
 assert(gma3_create(&d,&h) && !gma3_get(h)->depth && gma3_get(h)->pages==16U);
 assert(gma3_destroy(h));
 d.flags|=GFX3D_SURFACE_DEPTH;
 assert(gma3_create(&d,&h) && gma3_get(h)->depth && gma3_get(h)->pages==24U);
 assert(gma3_destroy(h));
 d.flags=GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DEPTH;
 assert(!gma3_create(&d,&h) && !h);
 /* A real allocation layout: four 500-page color targets, then holes.
  * Both capacity and fragmentation must be detected without touching live data. */
 d=(gfx3d_surface_desc_t){1024,500,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW};
 uint32_t big[4];
 for(unsigned i=0;i<4;i++)assert(gma3_create(&d,&big[i]));
 arena=gma3_arena_snapshot();assert(arena.slots==4U && arena.free_pages==30U && arena.largest==30U && arena.extents==1U);
 uint32_t capacity_rejects=gma3_reject_capacity,fragment_rejects=gma3_reject_fragmented;
 d.height=768;
 assert(!gma3_create(&d,&h) && !h && gma3_reject_capacity==capacity_rejects+1U);
 assert(gma3_destroy(big[0]) && gma3_destroy(big[2]));
 arena=gma3_arena_snapshot();assert(arena.slots==2U && arena.free_pages==1030U && arena.largest==500U && arena.extents==3U);
 assert(!gma3_create(&d,&h) && !h && gma3_reject_fragmented==fragment_rejects+1U);
 assert(gma3_get(big[1]) && gma3_get(big[3]));
 assert(gma3_destroy(big[1]) && gma3_destroy(big[3]));
 arena=gma3_arena_snapshot();assert(!arena.slots && arena.extents==1U && arena.largest==2030U);
 printf("HOST arena fragmentation: 1030 free pages, largest run 500; coalesces to 2030 pages after free\n");
 /* Overlay memory preparation only: no physical register page or flip. */
 gma_overlay_layout_t ol;
 assert(gma_overlay_layout(320,240,&ol)&&ol.pitch==640&&ol.bytes==153600&&ol.pages==38);
 assert(gma_overlay_layout(720,576,&ol)&&ol.pitch==1472&&ol.pages==207);
 assert(!gma_overlay_layout(321,240,&ol)&&!ol.pages);
 assert(!gma_overlay_layout(722,576,&ol)&&!ol.pages);
 assert(!gma_overlay_layout(320,577,&ol)&&!ol.pages);
 assert(gma_overlay_prepare_selftest());
 assert(gma_overlay_register_selftest()&&!overlay_heap_live&&overlay_cache_prepares==1);
 assert(gma_overlay_lifetime_selftest());
 gma_overlay_reg_storage_t regs={0};
 overlay_fail_alloc=true;assert(!gma_overlay_reg_alloc(&regs)&&!regs.raw&&!overlay_heap_live);overlay_fail_alloc=false;
 overlay_fail_owner=true;assert(!gma_overlay_reg_alloc(&regs)&&!regs.raw&&!overlay_heap_live);overlay_fail_owner=false;
 overlay_fail_subsystem=true;assert(!gma_overlay_reg_alloc(&regs)&&!regs.raw&&!overlay_heap_live);overlay_fail_subsystem=false;
 assert(gma_overlay_reg_alloc(&regs)&&regs.physical==(uintptr_t)regs.page&&!(regs.physical&4095U));
 assert(!gma_overlay_reg_alloc(&regs)&&overlay_heap_live);
 for(unsigned j=0;j<4096;j++)assert(!((uint8_t*)regs.page)[j]);
 for(unsigned j=0;j<4096;j++)assert(overlay_heap[j]==0xa5);
 for(unsigned j=8192;j<sizeof overlay_heap;j++)assert(overlay_heap[j]==0xa5);
 gma_overlay_buffers_t ob={0};gma_overlay_geometry_t og;
 gfx_rect_t od={12,20,640,480};
 assert(gma_overlay_reserve(&ob,320,240));
 assert(!gma_overlay_reserve(&ob,320,240));
 assert(gma3_arena_snapshot().free_pages==arena.free_pages-76U);
 assert(!gma_overlay_geometry(&ob,&od,800,600,&og)&&!og.y0);
 uint8_t *of=malloc(644U*240U);assert(of);
 for(unsigned j=0;j<644U*240U;j++)of[j]=(uint8_t)(j*11U+(j/644U));
 assert(!gma_overlay_upload(&ob,2,of,644,644U*240U));
 assert(!gma_overlay_upload(&ob,0,of,639,644U*240U));
 assert(!gma_overlay_upload(&ob,0,of,644,239U*644U+639U));
 assert(gma_overlay_upload(&ob,0,of,644,644U*240U));
 assert(!gma_overlay_geometry(&ob,&od,800,600,&og));
 assert(gma_overlay_upload(&ob,1,of,644,644U*240U));
 assert(gma_overlay_geometry(&ob,&od,800,600,&og));
 assert(og.y0!=og.y1&&og.stride==640&&og.source_width==320&&og.source_height==240&&og.source_fetch==76);
 assert(og.destination_position==((20U<<16)|12U)&&og.destination_size==((480U<<16)|640U));
 assert(gma_overlay_build_regs(&regs,&ob,&od,800,600));
 /* 319*4096/640 = 2041; rounded to an even 2040; 239*4096/480=2039. */
 assert(regs.page->yscale==((2039U<<20)|(2040U<<3)));
 assert(regs.page->uvscale==((2039U<<20)|(1020U<<3)) && !regs.page->vscale);
 assert(regs.page->color0==((75U<<18)|237U)&&regs.page->color1==146U);
 assert(regs.page->config==8U&&!regs.page->command&&!regs.page->keymask);
 assert(!memcmp(regs.page->y_hcoeff,gma_overlay_y_hcoeff,170));
 assert(!memcmp(regs.page->uv_hcoeff,gma_overlay_uv_hcoeff,102));
 for(unsigned j=0x200;j<0x300;j++)assert(!((uint8_t*)regs.page)[j]);
 for(unsigned j=0x500;j<0x600;j++)assert(!((uint8_t*)regs.page)[j]);
 g_gma.pipe_b=true;
 assert(gma_overlay_build_regs(&regs,&ob,&od,800,600)&&regs.page->config==(8U|(1U<<18)));
 g_gma.pipe_b=false;
 gma_overlay_lifetime_t life={0};uint32_t f0,f1,stop;
 assert(gma_overlay_releasable(&life)&&gma_overlay_writable(&life,0)&&gma_overlay_writable(&life,1));
 assert(!gma_overlay_begin_flip(&life,0,&f0)&&!f0);
 life.valid=3;
 assert(gma_overlay_begin_flip(&life,0,&f0)&&f0==1);
 assert(!gma_overlay_writable(&life,0)&&!gma_overlay_writable(&life,1)&&!gma_overlay_releasable(&life));
 assert(!gma_overlay_begin_stop(&life,&stop)&&!stop);
 assert(!gma_overlay_complete(&life,f0+1,true)&&life.pending==f0);
 assert(gma_overlay_complete(&life,f0,true)&&life.visible==0);
 assert(!gma_overlay_begin_flip(&life,0,&f1)&&!f1);
 assert(gma_overlay_begin_flip(&life,1,&f1)&&f1==2);
 assert(!gma_overlay_complete(&life,f0,true)&&gma_overlay_complete(&life,f1,true));
 assert(gma_overlay_writable(&life,0)&&!gma_overlay_writable(&life,1));
 assert(gma_overlay_begin_stop(&life,&stop)&&stop==3&&!gma_overlay_releasable(&life));
 assert(gma_overlay_complete(&life,stop,true)&&gma_overlay_releasable(&life)&&!life.valid);
 life.valid=3;life.serial=0xfffffffdU;
 assert(gma_overlay_begin_flip(&life,0,&f0)&&f0==0xfffffffeU);
 assert(gma_overlay_complete(&life,f0,true)&&!gma_overlay_begin_flip(&life,1,&f1));
 assert(gma_overlay_begin_stop(&life,&stop)&&stop==0xffffffffU);
 assert(!gma_overlay_complete(&life,stop,false)&&life.state==GMA_OV_QUARANTINE);
 assert(!gma_overlay_writable(&life,0)&&!gma_overlay_writable(&life,1)&&!gma_overlay_releasable(&life));
 assert(!gma_overlay_complete(&life,stop,true));
 puts("HOST overlay model: confirmed flip, stale token rejection, stop, timeout quarantine, no serial wrap PASS");
 gfx_rect_t down={0,0,160,120};
 assert(gma_overlay_build_regs(&regs,&ob,&down,800,600));
 assert(regs.page->yscale==((4061U<<20)|(1U<<16)|(4070U<<3)));
 assert(regs.page->uvscale==((4061U<<20)|(4083U<<3)));
 assert(regs.page->vscale==0x00010001U);
 assert(!((uint32_t*)regs.page)[0x68U/4U]); /* OCMD never armed */
 down.w=79;assert(!gma_overlay_build_regs(&regs,&ob,&down,800,600));
 for(unsigned j=0;j<4096;j++)assert(!((uint8_t*)regs.page)[j]);
 gma_overlay_reg_release(&regs);gma_overlay_reg_release(&regs);
 assert(!regs.raw&&!regs.page&&!regs.physical&&!overlay_heap_live);
 puts("HOST overlay register page: alignment, ownership, guard bytes, exact fixed-point scales, disabled command and cleanup PASS");
 assert(!og.u0&&!og.u1&&!og.v0&&!og.v1&&!og.y_phase&&!og.uv_phase);
 assert((og.y0+38U*4096U<=og.y1)||(og.y1+38U*4096U<=og.y0));
 for(unsigned y=0;y<240;y++){
   assert(!memcmp(g_gma.aperture+og.y0+y*640U,of+y*644U,640));
   assert(!memcmp(g_gma.aperture+og.y1+y*640U,of+y*644U,640));
 }
 od.x=200;assert(!gma_overlay_geometry(&ob,&od,800,600,&og)&&!og.y0);
 free(of);assert(gma_overlay_release(&ob)&&!ob.handles[0]&&!ob.handles[1]);
 assert(gma3_arena_snapshot().free_pages==arena.free_pages);
 uint32_t saved_bytes=g_gma.owned_bytes;
 g_gma.owned_bytes=(GMA3_FIRST_PAGE+38U)*4096U;
 assert(!gma_overlay_reserve(&ob,320,240)&&!ob.handles[0]&&!ob.handles[1]);
 assert(gma3_arena_snapshot().free_pages==38U);
 g_gma.owned_bytes=saved_bytes;
 assert(gma3_arena_snapshot().free_pages==arena.free_pages);
 puts("HOST overlay preparation: compact SD double buffers, exact burst geometry, rollback and no overlay submission PASS");
 assert(gma_overlay_session_selftest()&&!overlay_heap_live);
 assert(gma3_arena_snapshot().free_pages==arena.free_pages);
 gma_overlay_session_t sess={0};gma_overlay_mock_t mock={.session=&sess};
 uint8_t session_frame[32U*16U*2U];memset(session_frame,128,sizeof session_frame);
 gfx_rect_t sd={0,0,64,32};uint32_t t0,t1,ts;
 overlay_fail_alloc=true;
 assert(!gma_overlay_session_open(&sess,32,16)&&!sess.regs.raw&&!overlay_heap_live);
 overlay_fail_alloc=false;
 g_gma.owned_bytes=(GMA3_FIRST_PAGE+1U)*4096U;
 assert(!gma_overlay_session_open(&sess,32,16)&&!sess.regs.raw&&!overlay_heap_live);
 g_gma.owned_bytes=saved_bytes;
 assert(gma3_arena_snapshot().free_pages==arena.free_pages);
 assert(gma_overlay_session_open(&sess,32,16));
 assert(!gma_overlay_session_open(&sess,32,16));
 assert(!gma_overlay_session_configure(&sess,&sd,800,600));
 assert(gma_overlay_session_upload(&sess,0,session_frame,64,sizeof session_frame));
 assert(gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(gma_overlay_session_configure(&sess,&sd,800,600));
 assert(gma_overlay_session_submit(&sess,0,false,gma_overlay_mock_submit,&mock,&t0)&&t0==1);
 uint32_t reg_phys=sess.regs.physical,off0=mock.last.offset;
 assert(!gma_overlay_session_configure(&sess,&sd,800,600));
 assert(!gma_overlay_session_close(&sess)&&overlay_heap_live);
 assert(!gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(gma_overlay_session_complete(&sess,t0,true));
 assert(!gma_overlay_session_upload(&sess,0,session_frame,64,sizeof session_frame));
 assert(!gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame-1));
 assert(!gma_overlay_session_submit(&sess,1,false,gma_overlay_mock_submit,&mock,&t1)&&!t1);
 assert(gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(gma_overlay_session_submit(&sess,1,false,gma_overlay_mock_submit,&mock,&t1)&&t1==2);
 assert(mock.last.physical==reg_phys&&mock.last.offset!=off0);
 assert(!gma_overlay_session_complete(&sess,t0,true));
 assert(gma_overlay_session_complete(&sess,t1,true));
 assert(gma_overlay_session_submit(&sess,0,true,gma_overlay_mock_submit,&mock,&ts)&&ts==3&&mock.last.stop&&mock.last.index==1);
 assert(!gma_overlay_session_close(&sess)&&overlay_heap_live);
 assert(gma_overlay_session_complete(&sess,ts,true));
 assert(!sess.configured&&!sess.buffers.uploaded);
 for(unsigned j=0;j<4096;j++)assert(!((uint8_t*)sess.regs.page)[j]);
 assert(gma_overlay_session_close(&sess)&&!overlay_heap_live&&sess.life.serial==3);
 assert(gma_overlay_session_open(&sess,32,16));
 assert(gma_overlay_session_upload(&sess,0,session_frame,64,sizeof session_frame)&&gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(gma_overlay_session_configure(&sess,&sd,800,600));
 assert(gma_overlay_session_submit(&sess,0,false,gma_overlay_mock_submit,&mock,&t0)&&t0==4);
 assert(!gma_overlay_session_complete(&sess,ts,true));
 assert(gma_overlay_session_complete(&sess,t0,true));
 mock.fail=true;
 assert(!gma_overlay_session_submit(&sess,1,false,gma_overlay_mock_submit,&mock,&t1)&&!t1);
 assert(sess.life.state==GMA_OV_QUARANTINE&&!gma_overlay_session_close(&sess)&&overlay_heap_live);
 assert(!gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(!gma_overlay_session_complete(&sess,mock.last.token,true));
 assert(!gma_overlay_session_configure(&sess,&sd,800,600));
 /* Test-only forced cleanup: mock never submitted actual DMA. */
 sess.life.state=GMA_OV_STOPPED;sess.life.pending=0;
 assert(gma_overlay_session_close(&sess)&&!overlay_heap_live);
 assert(gma3_arena_snapshot().free_pages==arena.free_pages);
 puts("HOST overlay session: allocation rollback, actual buffer gating, upload failure, mock request/retire, stale reopen token, quarantine PASS");
 assert(gma_overlay_dry_selftest()&&!overlay_heap_live);
 gma_overlay_packet_t pkt;
 const uint32_t expect_on[]={0x08a00000U,0x00123001U,0x01810000U,0};
 const uint32_t expect_frame[]={0x08800000U,0x00123000U,0x01810000U,0};
 const uint32_t expect_off[]={0x08800000U,0x00123001U,0x01810000U,0x08c00000U,0x00123001U,0x01810000U};
 assert(!gma_overlay_encode(0,GMA_OV_RING_ON,false,&pkt)&&!pkt.count);
 assert(!gma_overlay_encode(0x123004U,GMA_OV_RING_ON,false,&pkt)&&!pkt.count);
 assert(!gma_overlay_encode(0x123000U,99,false,&pkt)&&!pkt.count);
 assert(gma_overlay_encode(0x123000U,GMA_OV_RING_ON,false,&pkt)&&pkt.count==4&&!pkt.enabled_page);
 assert(!memcmp(pkt.words,expect_on,sizeof expect_on));
 assert(gma_overlay_encode(0x123000U,GMA_OV_RING_FRAME,false,&pkt)&&pkt.count==4&&pkt.enabled_page);
 assert(!memcmp(pkt.words,expect_frame,sizeof expect_frame));
 assert(gma_overlay_encode(0x123000U,GMA_OV_RING_FRAME,true,&pkt)&&pkt.words[1]==0x123001U);
 assert(gma_overlay_encode(0x123000U,GMA_OV_RING_OFF,false,&pkt)&&pkt.count==6&&!pkt.enabled_page);
 assert(!memcmp(pkt.words,expect_off,sizeof expect_off));
 gma_overlay_hws_packet_t hp;
 const uint32_t hws_tail[]={0x10800001U,0x80U,0x12345678U,0U};
 assert(!gma_overlay_attach_marker(&pkt,0,&hp)&&!hp.count);
 assert(gma_overlay_attach_marker(&pkt,0x12345678U,&hp)&&hp.count==10);
 assert(!memcmp(hp.words,expect_off,sizeof expect_off)&&!memcmp(hp.words+6,hws_tail,sizeof hws_tail));
 pkt.words[5]=0;assert(!gma_overlay_attach_marker(&pkt,1,&hp)&&!hp.count);
 assert(gma_overlay_encode(0x123000U,GMA_OV_RING_FRAME,false,&pkt));
 assert(gma_overlay_attach_marker(&pkt,0x12345678U,&hp)&&hp.count==8);
 assert(!memcmp(hp.words,expect_frame,sizeof expect_frame)&&!memcmp(hp.words+4,hws_tail,sizeof hws_tail));
 pkt.count=255;assert(!gma_overlay_attach_marker(&pkt,1,&hp)&&!hp.count);
 uint32_t status_page[1024]={0};
 gma_overlay_dry_ring_t dry={.session=&sess};
 assert(gma_overlay_session_open(&sess,32,16));
 assert(gma_overlay_session_upload(&sess,0,session_frame,64,sizeof session_frame)&&gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(gma_overlay_session_configure(&sess,&sd,800,600));
 assert(gma_overlay_session_submit(&sess,0,false,gma_overlay_dry_submit,&dry,&t0));
 assert(dry.packet.stage==GMA_OV_RING_ON&&!dry.active&&!sess.regs.page->command);
 uint32_t marker=0,old_marker=0,invalid_marker=99;
 assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_ON,1,0,0,false));
 assert(!gma_overlay_dry_publish(&dry,t0,GMA_OV_RING_ON,false,&invalid_marker)&&!invalid_marker);
 assert(!gma_overlay_dry_publish(&dry,t0+1,GMA_OV_RING_ON,true,&invalid_marker));
 assert(!gma_overlay_dry_publish(&dry,t0,GMA_OV_RING_FRAME,true,&invalid_marker));
 assert(gma_overlay_dry_publish(&dry,t0,GMA_OV_RING_ON,true,&marker)&&marker==1);
 assert(dry.submission.count==8&&dry.submission.words[4]==0x10800001U&&dry.submission.words[5]==0x80U&&dry.submission.words[6]==marker&&!dry.submission.words[7]);
 assert(!gma_overlay_dry_poll(&dry,t0,GMA_OV_RING_ON,status_page,1024,0,0,false));
 status_page[0x21]=marker;
 assert(!gma_overlay_dry_poll(&dry,t0,GMA_OV_RING_ON,status_page,1024,0,0,false));
 status_page[0x20]=dry.submission.words[6];
 assert(!gma_overlay_dry_poll(&dry,t0,GMA_OV_RING_ON,status_page,0x20,0,0,false));
 assert(!gma_overlay_dry_poll(&dry,t0,GMA_OV_RING_ON,NULL,1024,0,0,false));
 assert(!gma_overlay_dry_publish(&dry,t0,GMA_OV_RING_ON,true,&invalid_marker)&&!invalid_marker);
 assert(!gma_overlay_dry_retire(&dry,t0+1,GMA_OV_RING_ON,marker,0,0,false));
 assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_FRAME,marker,0,0,false));
 assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_ON,0,0,0,false));
 assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_ON,marker,1U<<9,0,false));
 assert(gma_overlay_dry_poll(&dry,t0,GMA_OV_RING_ON,status_page,1024,0,0,false)&&!dry.submission.count);
 old_marker=marker;
 assert(dry.active&&dry.token==t0&&dry.packet.stage==GMA_OV_RING_FRAME&&dry.packet.words[1]==(sess.regs.physical|1U));
 assert(sess.regs.page->command==0x2001U&&!sess.regs.page->keymask);
 assert(!gma_overlay_session_close(&sess)&&!gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_ON,old_marker,0,0,false));
 assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_FRAME,old_marker,0,0,false));
 sess.regs.page->command=0x2005U; /* intentionally corrupted selection */
 assert(!gma_overlay_dry_publish(&dry,t0,GMA_OV_RING_FRAME,true,&invalid_marker));
 sess.regs.page->command=0x2001U;
 assert(gma_overlay_dry_publish(&dry,t0,GMA_OV_RING_FRAME,true,&marker)&&marker==2);
 assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_FRAME,old_marker,0,0,false));
 assert(!gma_overlay_dry_poll(&dry,t0,GMA_OV_RING_FRAME,status_page,1024,0,0,false));
 status_page[0x20]=dry.submission.words[6];
 assert(gma_overlay_dry_poll(&dry,t0,GMA_OV_RING_FRAME,status_page,1024,0,0,false)&&!dry.token&&!sess.regs.page->command);
 assert(gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
 assert(gma_overlay_session_submit(&sess,1,false,gma_overlay_dry_submit,&dry,&t1));
 assert(dry.packet.stage==GMA_OV_RING_FRAME&&dry.packet.words[1]==sess.regs.physical);
 assert(sess.regs.page->command==0x2005U&&!sess.regs.page->keymask);
 assert(gma_overlay_dry_publish(&dry,t1,GMA_OV_RING_FRAME,true,&marker)&&marker==3);
 status_page[0x20]=dry.submission.words[6];
 assert(gma_overlay_dry_poll(&dry,t1,GMA_OV_RING_FRAME,status_page,1024,0,0,false));
 assert(gma_overlay_session_submit(&sess,0,true,gma_overlay_dry_submit,&dry,&ts));
 assert(dry.packet.stage==GMA_OV_RING_OFF&&dry.packet.count==6&&!sess.regs.page->command);
 assert(gma_overlay_dry_publish(&dry,ts,GMA_OV_RING_OFF,true,&marker)&&marker==4);
 assert(!gma_overlay_dry_retire(&dry,ts,GMA_OV_RING_OFF,0,0,0,false));
 assert(!gma_overlay_dry_retire(&dry,ts,GMA_OV_RING_OFF,marker,1U<<9,0,false));
 assert(!gma_overlay_session_close(&sess)&&overlay_heap_live);
 assert(dry.submission.count==10&&dry.submission.words[6]==0x10800001U&&dry.submission.words[7]==0x80U);
 assert(!gma_overlay_dry_poll(&dry,ts,GMA_OV_RING_OFF,status_page,1024,0,0,false));
 status_page[0x20]=dry.submission.words[8];
 assert(gma_overlay_dry_poll(&dry,ts,GMA_OV_RING_OFF,status_page,1024,0,0,false));
 assert(gma_overlay_session_close(&sess)&&!overlay_heap_live);
 for(unsigned fault_kind=0;fault_kind<2;fault_kind++){
   assert(gma_overlay_session_open(&sess,32,16));
   assert(gma_overlay_session_upload(&sess,0,session_frame,64,sizeof session_frame)&&gma_overlay_session_upload(&sess,1,session_frame,64,sizeof session_frame));
   assert(gma_overlay_session_configure(&sess,&sd,800,600));
   dry=(gma_overlay_dry_ring_t){.session=&sess};
   assert(gma_overlay_session_submit(&sess,0,false,gma_overlay_dry_submit,&dry,&t0));
   assert(gma_overlay_dry_publish(&dry,t0,GMA_OV_RING_ON,true,&marker));
   assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_ON,marker,0,fault_kind?0U:(1U<<17),fault_kind!=0));
   assert(dry.failed&&sess.life.state==GMA_OV_QUARANTINE&&!gma_overlay_session_close(&sess));
   assert(!gma_overlay_dry_retire(&dry,t0,GMA_OV_RING_ON,marker,0,0,false));
   /* Dry-run only: no physical DMA to retire. */
   sess.life.state=GMA_OV_STOPPED;sess.life.pending=0;
   assert(gma_overlay_session_close(&sess)&&!overlay_heap_live);
 }
 assert(gma3_arena_snapshot().free_pages==arena.free_pages);
 puts("HOST overlay HWS dry run: exact indexed store after WAIT, wrong slot/stale marker, publication and local cache-prepare hook PASS");
 /* Surface admission, separate pitches, dirty rectangles and shared arena. */
 g_gma.mode.width=64;g_gma.mode.height=48;g_gma.mode.pitch=320;
 assert(gma_color_blt(0,32,0,0,8,8,0xFF39A7E0U) && gma2_selftest(0));
 assert(!gma2_create(31,17,&h));g_gma.surface_accel=true;
 assert(gma2_locked_create(31,17,&h));surface=gma2_get(h);
 assert(surface && !surface->depth && !surface->render_target && surface->pages==1);
 assert(gma2_locked_upload(h,pixels,37,NULL));
 memset(g_gma.aperture,0x55,48U*320U);
 assert(gma2_locked_blit(&g_gma.mode,h,1,2,5,7,9,8,NULL));
 for(unsigned y=0;y<48;y++)for(unsigned x=0;x<80;x++){
  uint32_t expected=y>=7 && y<15 && x>=5 && x<14?pixels[(y-7+2)*37+x-5+1]:0x55555555U;
  assert(((uint32_t *)g_gma.aperture)[y*80+x]==expected);
 }
 before=emits;
 assert(!gma2_blit(&g_gma.mode,h,0,0,INT32_MAX,0,INT32_MAX,1,NULL));
 assert(!gma2_blit(&g_gma.mode,h,30,0,0,0,2,1,NULL) && emits==before);
 uint32_t offset=surface->offset;gma3_reset();
 assert(gma2_get(h) && gma2_get(h)->offset==offset);
 d=(gfx3d_surface_desc_t){31,17,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 uint32_t render;assert(gma3_create(&d,&render) && gma3_get(render)->offset!=offset);
 assert(gma3_destroy(render) && gma2_locked_destroy(h));
 /* Best fit must choose the two-page hole rather than split a four-page
  * extent that could hold a later render target. */
 uint32_t a,b,c,e,reuse;
 assert(gma2_create(64,64,&a) && gma2_create(64,16,&b) &&
        gma2_create(64,32,&c) && gma2_create(64,16,&e));
 offset=gma2_get(c)->offset;
 assert(gma2_destroy(a) && gma2_destroy(c) && gma2_create(64,32,&reuse));
 assert(gma2_get(reuse)->offset==offset);
 assert(gma2_destroy(b) && gma2_destroy(e) && gma2_destroy(reuse));
 /* Opaque resident window composition: different pitches, source offsets,
  * clipping, alpha preservation and no CPU staging/upload in the operation. */
 d=(gfx3d_surface_desc_t){31,17,GFX3D_FORMAT_ARGB8888,
     GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_TEXTURE};
 uint32_t source,target;assert(gma3_create(&d,&source));
 d=(gfx3d_surface_desc_t){64,48,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 assert(gma3_create(&d,&target) && gma3_upload(source,pixels,37,NULL));
 assert(gma3_clear(target,0xff556677U,NULL));
 gfx3d_composite_t cp={{3,4,17,9},{1,0,5,0,1,7},{9,10,8,5},255,GFX3D_FILTER_NEAREST,false,0};
 unsigned copies=g_gma.resident_copies;
 assert(gma3_composite(source,target,&cp,NULL) && g_gma.resident_copies==copies+1);
 uint32_t actual[64*48];assert(gma3_download(target,actual,64,NULL));
 for(unsigned y=0;y<48;y++)for(unsigned x=0;x<64;x++)
  assert(actual[y*64+x]==(x>=9 && x<17 && y>=10 && y<15?pixels[(y-7+4)*37+x-5+3]:0xff556677U));
 if(INTEL_GMA_ASYNC_DRAW) {
  gma3_async_ready=true;defer_all_blt=true;
  unsigned w0=waits;uint32_t f=0;
  assert(gma3_clear(source,0xff123456U,&f) && f && queued_count==1);
  assert(gma3_clear(target,0xff556677U,&f) && f && queued_count==2);
  for(unsigned i=0;i<16;i++)assert(gma3_composite(source,target,&cp,&f) && f);
  assert(queued_count==18 && waits==w0 && g_gma.pending);
  assert(gma3_end(target,&f) && f && waits==w0);
  assert(gma3_wait(f) && waits==w0+1 && !queued_count);
  assert(gma3_download(target,actual,64,NULL));
  for(unsigned y=0;y<48;y++)for(unsigned x=0;x<64;x++)
   assert(actual[y*64+x]==(x>=9 && x<17 && y>=10 && y<15?0xff123456U:0xff556677U));
  assert(gma3_clear(source,0xff123456U,&f) && f);
  assert(gma3_composite(source,target,&cp,NULL) && !queued_count && waits==w0+2U);
  assert(gma3_clear(source,0xff123456U,&f) && f);
  assert(gma3_upload(source,pixels,37,NULL) && !queued_count && waits==w0+3U);
  assert(gma3_composite(source,target,&cp,&f) && f);
  assert(gma3_download(target,actual,64,NULL) && !queued_count && waits==w0+4U);
  assert(actual[10*64+9]==pixels[(10-7+4)*37+9-5+3]);
  gma3_async_ready=false;defer_all_blt=false;
  printf("HOST ordered composition: 18 BLTs, one idle wait, deferred pixel checks PASS\n");
 }
 cp.opacity=254;assert(gma3_copy_composite(gma3_get(source),gma3_get(target),&cp,NULL)==0);cp.opacity=255;
 cp.transform.tx=NAN;before=emits;assert(!gma3_composite(source,target,&cp,NULL) && emits==before);
 cp.transform.tx=5;
 uint32_t transparent=0x00123456U;assert(gma3_upload_region(source,&transparent,1,30,16,1,1));
 assert(gma3_copy_composite(gma3_get(source),gma3_get(target),&cp,NULL)==0);
 /* A resident brush issues explicit rectangles without uploading their pixels.
  * Test exact clipping, modulation, invalidation and deferred completion. */
 gfx3d_surface_desc_t brush_desc={1,1,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE};
 uint32_t brush,white=0xffffffffU;
 assert(gma3_create(&brush_desc,&brush) && gma3_upload(brush,&white,1,NULL));
 assert(gma3_get(brush)->solid_texel && gma3_get(brush)->texel_color==white);
 gfx3d_composite_t fill={{0,0,1,1},{32,0,-4,0,20,8},{2,10,23,12},255,GFX3D_FILTER_NEAREST,false,0xff34ab89U};
 assert(gma3_clear(target,0xff123456U,NULL));
 unsigned fills=emits,upload_calls=copies_cpu;
 assert(gma3_composite(brush,target,&fill,NULL));
 assert(emits==fills+1U && copies_cpu==upload_calls && last[0]==0x54300004U);
 assert(gma3_download(target,actual,64,NULL));
 for(unsigned y=0;y<48;y++)for(unsigned x=0;x<64;x++)
  assert(actual[y*64+x]==(x>=2 && x<25 && y>=10 && y<22?0xff34ab89U:0xff123456U));
 fill.opacity=128;
 assert(!gma3_solid_composite(gma3_get(brush),gma3_get(target),&fill,NULL));
 fill.opacity=255;fill.transform.m00=32.5f;
 assert(!gma3_solid_composite(gma3_get(brush),gma3_get(target),&fill,NULL));
 fill.transform.m00=32;fill.modulation_color=0x8034ab89U;
 assert(!gma3_solid_composite(gma3_get(brush),gma3_get(target),&fill,NULL));
 fill.modulation_color=0xff34ab89U;
 if(INTEL_GMA_ASYNC_DRAW) {
  gma3_async_ready=true;defer_all_blt=true;
  uint32_t f=0;unsigned w0=waits;
  for(unsigned i=0;i<12;i++)assert(gma3_composite(brush,target,&fill,&f) && f);
  assert(waits==w0 && queued_count==12);
  assert(gma3_wait(f) && waits==w0+1 && !queued_count);
  gma3_async_ready=false;defer_all_blt=false;
 }
 assert(gma3_upload(brush,&transparent,1,NULL));
 assert(!gma3_solid_composite(gma3_get(brush),gma3_get(target),&fill,NULL));
 assert(gma3_clear(brush,white,NULL) && gma3_get(brush)->solid_texel);
 assert(gma3_destroy(brush) && gma3_destroy(source) && gma3_destroy(target));
 printf("HOST explicit resident brush: one BLT, zero pixel upload, exact clip/modulation and alpha fallback PASS\n");
 /* Full-size desktop with independent source, staging and scanout pitches.
  * The mock scanout is placed away from the arena's initial allocations. */
 gfx_info_t large=g_gma.mode;large.width=1024;large.height=768;large.pitch=4160;
 const unsigned lp=1031U,fp=large.pitch/4U;
 uint32_t *large_frame=malloc(lp*768U*4U);assert(large_frame);
 for(unsigned i=0;i<lp*768U;i++)large_frame[i]=0xff000000U+i;
 g_gma.fb_offset=4U*1024U*1024U;defer_scanout=true;
 uint32_t *screen=(uint32_t *)(g_gma.aperture+g_gma.fb_offset);
 memset(screen,0x55,large.pitch*768U);
 unsigned bw=waits,bb=gma2_batches,bu=g_gma.upload_bytes,bp=g_gma.presents;
 assert(!gma2_present(&large,large_frame,1023,NULL,0) && !gma2_staging);
 assert(gma2_present(&large,large_frame,lp,NULL,0));
 assert(gma2_get(gma2_staging)->pages==128U && gma2_get(gma2_staging)->h==128U);
 assert(waits==bw+7U && gma2_batches==bb+6U);
 assert(g_gma.upload_bytes-bu==1024U*768U*4U);
 for(unsigned y=0;y<768;y++)for(unsigned x=0;x<fp;x++)
  assert(screen[y*fp+x]==(x<1024?large_frame[y*lp+x]:0x55555555U));
 printf("HOST staging 1024x768: 768 -> 128 pages, full frame uses 6 batches; padding preserved\n");
 memset(screen,0x55,large.pitch*768U);
 gfx_rect_t tall[3]={{-5,120,19,280},{7,230,33,190},{1000,700,80,90}};
 assert(gma2_present(&large,large_frame,lp,tall,3));
 for(unsigned y=0;y<768;y++)for(unsigned x=0;x<fp;x++){
  bool changed=(x<14 && y>=120 && y<400)||(x>=7 && x<40 && y>=230 && y<420)||(x>=1000 && x<1024 && y>=700);
  assert(screen[y*fp+x]==(changed?large_frame[y*lp+x]:0x55555555U));
 }
 /* Eight narrow full-height-of-staging strips occupy one shelf instead of
  * eight batches. Delayed BLTs verify that staging regions do not alias. */
 gfx_rect_t strips[8];
 for(unsigned i=0;i<8;i++)strips[i]=(gfx_rect_t){(int)(i*128U+5U),200,32,128};
 memset(screen,0x55,large.pitch*768U);bb=gma2_batches;bw=waits;
 unsigned bytes_before=g_gma.upload_bytes;
 assert(gma2_present(&large,large_frame,lp,strips,8));
 assert(gma2_batches==bb+1U && waits==bw+1U && !queued_count);
 assert(g_gma.upload_bytes-bytes_before==8U*32U*128U*4U);
 for(unsigned y=0;y<768;y++)for(unsigned x=0;x<fp;x++){
  bool changed=x<1024 && x%128U>=5U && x%128U<37U && y>=200 && y<328;
  assert(screen[y*fp+x]==(changed?large_frame[y*lp+x]:0x55555555U));
 }
 printf("HOST narrow damage: 8 vertical batches -> 1 packed batch, same 512 KiB staging and exact pixels\n");
 /* Mixed-width shelves: force both column wrap and a vertical split. */
 gfx_rect_t shelves[4]={{0,0,700,31},{0,80,320,80},{0,190,720,90},{800,400,200,200}};
 memset(screen,0x55,large.pitch*768U);
 assert(gma2_present(&large,large_frame,lp,shelves,4));
 for(unsigned y=0;y<768;y++)for(unsigned x=0;x<fp;x++){
  bool changed=false;
  for(unsigned i=0;i<4;i++)if(x>=(unsigned)shelves[i].x && x<(unsigned)(shelves[i].x+shelves[i].w) &&
      y>=(unsigned)shelves[i].y && y<(unsigned)(shelves[i].y+shelves[i].h))changed=true;
  assert(screen[y*fp+x]==(changed?large_frame[y*lp+x]:0x55555555U));
 }
 /* Tightly packed transfer can use one CPU copy, padded regions cannot. */
 uint32_t tight;assert(gma2_create(64,16,&tight));
 uint32_t tight_pixels[64*16];for(unsigned i=0;i<64*16;i++)tight_pixels[i]=0x12340000U+i;
 unsigned mc=copies_cpu;
 assert(gma2_upload(tight,tight_pixels,64,NULL) && copies_cpu==mc+1U);
 uint32_t *tight_gpu=(uint32_t *)(g_gma.aperture+gma2_get(tight)->offset);
 assert(!memcmp(tight_gpu,tight_pixels,sizeof tight_pixels));
 assert(gma2_destroy(tight));
 /* Compare overlap moves against a snapshot-based reference in both directions.
  * Use 64x48 pitched scanout, scratch below the arena's allocatable pages. */
 gfx_info_t move=g_gma.mode;move.width=64;move.height=48;move.pitch=320;move.bpp=32;
 uint32_t original[80*48],expected[80*48],fence_move;
 int moves[][6]={{3,4,7,12,40,24},{7,12,3,4,40,24},{3,4,8,4,40,24},{8,4,3,4,40,24},{3,4,3,5,40,24},{3,4,3,4,40,24}};
 g_gma.ring_offset=0;defer_scanout=false;defer_all_blt=true;
 for(unsigned t=0;t<sizeof moves/sizeof moves[0];t++){
  int *m=moves[t];
  for(unsigned i=0;i<80*48;i++)original[i]=0xff000000U+i;
  memcpy(screen,original,sizeof original);memcpy(expected,original,sizeof expected);
  for(int y=0;y<m[5];y++)for(int x=0;x<m[4];x++)
   expected[(m[3]+y)*80+m[2]+x]=original[(m[1]+y)*80+m[0]+x];
  unsigned e0=emits;
  assert(gma_blt(&move,m[0],m[1],m[2],m[3],m[4],m[5],GFX_ROP_COPY,&fence_move));
  assert(!fence_move && !queued_count && !memcmp(screen,expected,sizeof expected));
  if(t<2)assert(emits-e0==3U);
  else if(t<4)assert(emits-e0==2U);
  else if(t==4)assert(emits-e0==24U);
  else assert(emits==e0);
 }
 /* Force multi-row scratch batches, including the partial final block. */
 move.width=1024;move.height=768;move.pitch=large.pitch;
 for(unsigned i=0;i<fp*768U;i++)screen[i]=0xff000000U+i;
 unsigned e0=emits;
 assert(gma_blt(&move,0,4,20,4,900,17,GFX_ROP_COPY,&fence_move));
 assert(!queued_count && !fence_move && emits-e0==18U);
 for(unsigned y=0;y<24;y++)for(unsigned x=0;x<fp;x++) {
  unsigned sx=(y>=4 && y<21 && x>=20 && x<920)?x-20:x;
  assert(screen[y*fp+x]==0xff000000U+y*fp+sx);
 }
 move.width=64;move.height=48;move.pitch=160;move.bpp=16;g_gma.mode.bpp=16;
 uint16_t old16[80*48],ref16[80*48];
 for(unsigned i=0;i<80*48;i++)old16[i]=(uint16_t)(i*7U);
 memcpy(screen,old16,sizeof old16);memcpy(ref16,old16,sizeof ref16);
 for(unsigned y=0;y<24;y++)for(unsigned x=0;x<40;x++)
  ref16[(y+12)*80+x+7]=old16[(y+4)*80+x+3];
 assert(gma_blt(&move,3,4,7,12,40,24,GFX_ROP_COPY,&fence_move));
 assert(!fence_move && !queued_count && !memcmp(screen,ref16,sizeof ref16));
 g_gma.mode.bpp=32;
 printf("HOST overlapping moves: 24-row delta-8 vertical 48 -> 3 BLTs; horizontal 48 -> 2 BLTs; multi-block and 16bpp PASS\n");
 defer_all_blt=false;defer_scanout=true;
 gfx_rect_t many_damage[40];
 for(unsigned i=0;i<40;i++)many_damage[i]=(gfx_rect_t){(int)i*2,3,1,1};
 memset(screen,0x55,large.pitch*768U);bb=gma2_batches;
 assert(gma2_present(&large,large_frame,lp,many_damage,40) && gma2_batches==bb+2U);
 for(unsigned y=0;y<8;y++)for(unsigned x=0;x<fp;x++)
  assert(screen[y*fp+x]==(y==3 && x<80 && !(x&1U)?large_frame[y*lp+x]:0x55555555U));
 gfx_rect_t outside={-20,-20,1,1};g_gma.pending=true;bw=waits;
 assert(gma2_present(&large,large_frame,lp,&outside,1) && waits==bw+1U && !g_gma.pending);
 assert(!queued_count && gma2_reclaim_staging());
 /* Cold solid frame: no staging allocation, no pixel uploads, one fill.
  * Full 32-bit equality is required; an alpha-only mismatch must fall back. */
 defer_scanout=false;defer_all_blt=true;
 for(unsigned y=0;y<768;y++)for(unsigned x=0;x<lp;x++)large_frame[y*lp+x]=0x12785634U;
 memset(screen,0x55,large.pitch*768U);
 unsigned solid=gma2_solid_pixels,upload=g_gma.upload_bytes,e_solid=emits,w_solid=waits;
 assert(gma2_present(&large,large_frame,lp,NULL,0));
 assert(!gma2_staging && !queued_count && emits==e_solid+1U && waits==w_solid+1U);
 assert(gma2_solid_pixels-solid==1024U*768U && g_gma.upload_bytes==upload);
 for(unsigned y=0;y<768;y++)for(unsigned x=0;x<fp;x++)
  assert(screen[y*fp+x]==(x<1024?0x12785634U:0x55555555U));
 /* Mixed fills and copies, including an unsampled alpha-only mismatch. */
 gfx_rect_t mix[3]={{8,8,96,96},{180,30,96,96},{320,60,96,96}};
 for(unsigned y=30;y<126;y++)for(unsigned x=180;x<276;x++)large_frame[y*lp+x]=0xFF445566U;
 large_frame[45U*lp+193U]=0x7F445566U;
 for(unsigned y=60;y<156;y++)for(unsigned x=320;x<416;x++)large_frame[y*lp+x]=0xFFABCDEFU;
 memset(screen,0x55,large.pitch*768U);solid=gma2_solid_pixels;upload=g_gma.upload_bytes;
 assert(gma2_present(&large,large_frame,lp,mix,3));
 assert(gma2_staging && !queued_count && gma2_solid_pixels-solid==2U*96U*96U);
 assert(g_gma.upload_bytes-upload==96U*96U*4U);
 for(unsigned y=0;y<768;y++)for(unsigned x=0;x<fp;x++){
  bool changed=false;
  for(unsigned i=0;i<3;i++)if(x>=(unsigned)mix[i].x && x<(unsigned)(mix[i].x+mix[i].w) &&
      y>=(unsigned)mix[i].y && y<(unsigned)(mix[i].y+mix[i].h))changed=true;
  assert(screen[y*fp+x]==(changed?large_frame[y*lp+x]:0x55555555U));
 }
 assert(gma2_reclaim_staging());defer_all_blt=false;
 printf("HOST solid present: 3 MiB upload -> 0, 1 fill, cold staging avoided; mixed exact-alpha fallback PASS\n");
 defer_scanout=false;free(large_frame);g_gma.fb_offset=0;
 g_gma.upload_bytes=bu;g_gma.presents=bp;
 uint32_t frame[71*48];for(unsigned i=0;i<71*48;i++)frame[i]=0xff000000U+i;
 gfx_rect_t damage[3]={{3,4,17,12},{10,10,17,12},{INT32_MAX,0,INT32_MAX,1}};
 memset(g_gma.aperture,0x55,48U*320U);
 unsigned waited=waits;assert(gma2_present(&g_gma.mode,frame,71,damage,3));
 assert(g_gma.upload_bytes==1392U);
 printf("HOST damage comparison: phase-1 requested=1632 bytes, phase-2 uploaded=%u bytes; identical pixel coverage\n",g_gma.upload_bytes);
 assert(waits==waited+2); /* initial allocation clear, then one present fence */
 for(unsigned y=0;y<48;y++)for(unsigned x=0;x<80;x++){
  bool changed=(x>=3 && x<20 && y>=4 && y<16)||(x>=10 && x<27 && y>=10 && y<22);
  assert(((uint32_t *)g_gma.aperture)[y*80+x]==(changed?frame[y*71+x]:0x55555555U));
 }
 uint32_t staging=gma2_staging;gma3_reset();assert(gma2_get(staging));
 d=(gfx3d_surface_desc_t){2048,2048,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 assert(!gma3_create(&d,&h) && gma2_staging==staging);
 assert(!gma2_destroy(staging));assert(gma2_present(&g_gma.mode,frame,71,NULL,0));
 for(unsigned y=0;y<48;y++)for(unsigned x=0;x<64;x++)
  assert(((uint32_t *)g_gma.aperture)[y*80+x]==frame[y*71+x]);
 assert(g_gma.presents==2 && g_gma.upload_bytes==13680U);
 /* Exact damage union against an independent per-pixel coverage mask. */
 for(unsigned trial=0;trial<100;trial++) {
  gfx_rect_t input[8],output[GMA2_DAMAGE_MAX];unsigned total;
  unsigned char mask[64*48]={0},seen[64*48]={0};
  for(unsigned i=0;i<8;i++) {
   input[i]=(gfx_rect_t){(int)((trial*17+i*13)%80)-8,(int)((trial*7+i*11)%60)-5,19,13};
   for(int y=0;y<48;y++)for(int x=0;x<64;x++)if(x>=input[i].x && x<input[i].x+19 && y>=input[i].y && y<input[i].y+13)mask[y*64+x]=1;
  }
  if(!gma2_damage(&g_gma.mode,input,8,output,&total))continue; /* bounded fallback is allowed */
  for(unsigned i=0;i<total;i++)for(int y=output[i].y;y<output[i].y+output[i].h;y++)
   for(int x=output[i].x;x<output[i].x+output[i].w;x++){assert(!seen[y*64+x]);seen[y*64+x]=1;}
  assert(!memcmp(mask,seen,sizeof mask));
 }
 /* Exhaustion preserves current allocations and rejects a new one cleanly. */
 uint32_t keep[GMA3_SURFACE_MAX];unsigned used=0;
 while(used<GMA3_SURFACE_MAX && gma2_create(31,17,&keep[used]))used++;
 assert(used==GMA3_SURFACE_MAX-1U && gma2_get(staging));
 for(unsigned i=0;i<used;i++)assert(gma2_destroy(keep[i]));
 d=(gfx3d_surface_desc_t){2000,690,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
 assert(gma3_create(&d,&h) && !gma2_staging && !gma2_get(staging));
 assert(gma3_destroy(h) && gma2_present(&g_gma.mode,frame,71,NULL,0));
 staging=gma2_staging;
 /* A timeout cannot release or recycle memory the engine may still use. */
 g_gma.pending=true;fail_wait=true;
 assert(!gma2_present(&g_gma.mode,frame,71,NULL,0) && !g_gma.accel);
 assert(gma2_get(staging));gma3_reset();assert(gma2_get(staging));
 fail_wait=false;
 gma2_reset_all();assert(!gma2_get(staging) && !gma2_staging);
 for(unsigned i=0;i<GMA3_PAGES/32;i++)assert(!gma3_pages[i]);
 g_gma.accel=g_gma.surface_accel=true;g_gma.dma_fault=false;
 /* Force generation exhaustion in the model, without billions of creates.
  * The final handle is valid and positive; its slot must never wrap. */
 gma3_generations[0]=GMA3_GENERATION_MAX-1U;
 assert(gma2_create(31,17,&h) && h==(GMA3_GENERATION_MAX<<GMA3_SLOT_BITS));
 assert(gma2_destroy(h) && !gma3_get(h) && !gma3_slot_available(0));
 uint32_t final_handle=h;
 assert(gma2_create(31,17,&h) && (h&GMA3_SLOT_MASK)==1U);
 assert(gma2_destroy(h) && !gma3_get(final_handle));
 gma2_reset_all();g_gma.surface_accel=true;
 assert(!gma3_slot_available(0) && !gma3_get(final_handle));
 printf("HOST generation saturation retires slot; no wrap after reset\n");
 assert(gfxdiag_bench()==1); /* no fake 3D success when only BLTs executed */
 for(unsigned i=0;i<GMA3_PAGES/32;i++)assert(!gma3_pages[i]);
 host_gpu=false;assert(gfxdiag_bench()==0);
 host_clock=false;assert(gfxdiag_bench()==1);
 assert(gma2_create(31,17,&h));g_gma.active=true;fail_wait=true;
 gma_test_disable();assert(g_gma.dma_fault && !g_gma.active && !g_gma.accel);
 assert(g_gma.owned_raw && gma2_get(h)); /* uncertain DMA backing not unmapped/recycled */
 free(g_gma.aperture);
 puts("PASS Gen2 bounds, packets, opaque resident BLT, exact damage, best fit, state cache, reset/timeout and benchmark rejection of missing rasterization; NOT a hardware test");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-intel-gen2-') as folder:
 path=Path(folder)/'test.c';path.write_text(code)
 for bits in [[],['-m32']]:
  for async_draw in (0,1):
   binary=Path(folder)/('test32' if bits else 'test')
   subprocess.run(['gcc',*bits,f'-DINTEL_GMA_ASYNC_DRAW={async_draw}','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-no-pie','-I'+str(root),'-I'+str(root/'kernel/drivers/graphics'),str(path),'-o',str(binary)],check=True)
   subprocess.run([str(binary)],check=True)
