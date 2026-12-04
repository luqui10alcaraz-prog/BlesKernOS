#!/usr/bin/env python3
"""Exercise real fixed-scanout dispatch, drawing and VRAM limits with fake MMIO."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
s = (ROOT / 'kernel/drivers/graphics/ati_rage128_dvr.c').read_text()

def extract(sig):
    start = s.index(sig)
    return s[start:s.index('\n}', start) + 2] + '\n'

code = r'''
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
#define kprintf(...) ((void)0)
#define GFX_MODE_ATI_RAGE128 7U
#define GFX_ROP_COPY 0
#define PERF_SCOPE_ATI_COPY_2D 0
#define PERF_SCOPE_ATI_PRESENT_2D 1
typedef void pci_device_t;
typedef struct {uint32_t mode,framebuffer;uint16_t width,height,pitch;uint8_t bpp;} gfx_info_t;
typedef struct {uint16_t width,height;uint8_t bpp;} gfx_display_mode_t;
typedef struct {int x,y,w,h;} gfx_rect_t;
typedef enum {GFX_OVERLAY_YUY2,GFX_OVERLAY_UYVY,GFX_OVERLAY_XRGB8888} gfx_overlay_format_t;
''' + '\n'.join(re.findall(r'^#define (?:R128_|BK_R128_)[^\n]+', s+(ROOT/'kernel/include/rage128_engine.h').read_text(), re.M)) + r'''
#undef R128_FIXED_SCANOUT_VIEWPORT
#define R128_FIXED_SCANOUT_VIEWPORT 1
'''
code += '\n'.join(re.findall(r'^#define GFX_CAP_[^\n]+',
    (ROOT / 'kernel/include/gfx.h').read_text(), re.M)) + '\n'
start = s.index('typedef struct {\n    uint16_t width, height;')
code += s[start:s.index('static r128_state_t g_r128;', start)] + r'''
static r128_state_t g_r128;
static uint32_t regs[2048], writes, locked, drains, barriers;
static bool idle_ok=true, fifo_ok=true, acquire_ok=true, overlay_pll=false;
static const unsigned immutable[]={
 R128_CRTC_EXT_CNTL,R128_CRTC_H_TOTAL_DISP,R128_CRTC_H_SYNC_STRT_WID,
 R128_CRTC_V_TOTAL_DISP,R128_CRTC_V_SYNC_STRT_WID,R128_CRTC_OFFSET,
 R128_CRTC_OFFSET_CNTL,R128_CRTC_PITCH,R128_FP_CRTC_H_TOTAL_DISP,
 R128_FP_CRTC_V_TOTAL_DISP,R128_FP_H_SYNC_STRT_WID,R128_FP_V_SYNC_STRT_WID,
 R128_FP_HORZ_STRETCH,R128_FP_VERT_STRETCH,R128_FP_GEN_CNTL,R128_LVDS_GEN_CNTL,
 R128_CLOCK_CNTL_INDEX,R128_CLOCK_CNTL_DATA,R128_DDA_CONFIG,R128_DDA_ON_OFF};
static void r128_write(uint32_t r,uint32_t v){
 assert(r/4<2048);
 for(unsigned i=0;i<sizeof(immutable)/sizeof(*immutable);i++)assert(r!=immutable[i]);
 if(r==R128_CRTC_GEN_CNTL)assert(!((regs[r/4]^v)&~R128_CRTC_CUR_EN));
 regs[r/4]=v;writes++;
}
static uint32_t r128_read(uint32_t r){assert(r/4<2048);return regs[r/4];}
static uint32_t r128_pll_read(uint8_t r){(void)r;return 0x12345678;}
static void __attribute__((unused)) r128_pll_write(uint8_t r,uint32_t v){
 assert(overlay_pll && r==R128_VCLK_ECP_CNTL);
 assert(!((v^0x12345678)&~(3U<<8)));
}
static bool r128_engine_acquire_2d(void){assert(!locked);if(!acquire_ok)return false;locked=1;return true;}
static void r128_engine_release_2d(void){assert(locked);locked=0;}
static bool r128_wait_idle(void){assert(locked);drains++;return idle_ok;}
static bool r128_wait_idle_raw(void){assert(locked);return idle_ok;}
static bool r128_wait_fifo(uint32_t n){(void)n;assert(locked);return fifo_ok;}
static void r128_vram_write_barrier(void){assert(locked);barriers++;}
static uint32_t r128_align_up(uint32_t n,uint32_t a){return (n+a-1)&~(a-1);}
static uint32_t r128_align_down(uint32_t n,uint32_t a){return n&~(a-1);}
static uint64_t perfmon_scope_begin(void){return 0;}
static void perfmon_scope_end(int s,uint64_t t){(void)s;(void)t;}
static void perfmon_scope_note(int s,uint32_t u,uint32_t p,uint32_t t){(void)s;(void)u;(void)p;(void)t;}
#define PHYSICAL() assert(!"physical modeset reached from viewport image")
static bool r128_panel_mode(uint16_t w,uint16_t h,r128_mode_t *m){(void)w;(void)h;(void)m;PHYSICAL();return false;}
static bool r128_mode_wait_ms(uint32_t n){(void)n;PHYSICAL();return false;}
static bool r128_panel_prepare(void){PHYSICAL();return false;}
static bool r128_panel_enable(uint32_t n){(void)n;PHYSICAL();return false;}
static bool r128_program_dda(uint32_t n){(void)n;PHYSICAL();return false;}
static bool r128_write_pixel_layout(uint16_t n){(void)n;PHYSICAL();return false;}
static bool r128_write_mode_registers(const r128_mode_t *m,uint16_t n){(void)m;(void)n;PHYSICAL();return false;}
static bool r128_program_panel_scaler(const r128_mode_t *m){(void)m;PHYSICAL();return false;}
static bool r128_program_pll(uint32_t n){(void)n;PHYSICAL();return false;}
static bool r128_engine_init(void){PHYSICAL();return false;}
static bool r128_restore_display(gfx_info_t *i){(void)i;PHYSICAL();return false;}
static bool r128_prepare_staging_surface(void){assert(!R128_RAM_PRESENT_DIRECT);return false;}
static bool r128_present_tiles(const gfx_info_t *i,const uint32_t *p,uint32_t sp,const gfx_rect_t *r,uint32_t n){
 (void)i;(void)p;(void)sp;(void)r;(void)n;assert(!R128_RAM_PRESENT_DIRECT);return false;
}
static bool r128_emit_bitblt(const gfx_info_t *i,uint32_t po,int sx,int sy,int dx,int dy,int w,int h,int rop,bool same){
 (void)i;(void)po;(void)sx;(void)sy;(void)dx;(void)dy;(void)w;(void)h;(void)rop;(void)same;assert(0);return false;
}
static bool r128_fill_rect(const gfx_info_t *i,int x,int y,int w,int h,uint32_t c,uint32_t *f){
 (void)c;(void)f;assert(x>=0&&y>=0&&x+w<=i->width&&y+h<=i->height);return false;
}
static void vesa_fill_rect_rgb(const gfx_info_t *i,int x,int y,int w,int h,uint32_t c){
 for(int row=y;row<y+h;row++)for(int col=x;col<x+w;col++)
  *(uint32_t*)(uintptr_t)(i->framebuffer+row*i->pitch+col*4)=c;
}
static bool r128_overlay_wait_lock(void){return true;}
static bool r128_overlay_wait_frame(void){return true;}
'''
for sig in [
    'static uint32_t r128_bytes_per_pixel(', 'static uint32_t r128_pitch_units(',
    'static uint32_t r128_visible_end(', 'static uint32_t r128_overlay_arena_start(', 'static uint32_t r128_offscreen_limit(', 'static bool r128_surface_layout(',
    'static bool r128_staging_tile_layout(', 'static uint32_t r128_bridge_reserved_vram_end(',
    'static uint32_t r128_capabilities(',
    'static uint32_t r128_gmc_dst_datatype(',
    'static bool r128_program_2d_context(', 'static const r128_mode_t *r128_find_mode(',
    'static bool r128_lcd_active(', 'static bool r128_firmware_mode_only(',
    'static bool r128_output_route_supported(', 'static bool r128_resolve_mode(',
    'static bool r128_viewport_init(', 'static bool r128_viewport_layout(',
    'static bool r128_viewport_modes(', 'static bool r128_set_viewport(',
    'static bool r128_mode_allowed(', 'static bool r128_list_modes(',
    'static void r128_mode_checkpoint(', 'static bool r128_set_mode(',
    'static bool r128_pointer_is_vram(', 'static bool r128_clip_rect(',
    'static uint8_t r128_rgb_to_332(', 'static void r128_copy_dwords_to_vram(',
    'static void r128_upload_rgb565(', 'static bool r128_present_buffer(',
    'static bool r128_cursor_move(', 'static bool r128_overlay_stop_locked(', 'static bool r128_overlay_put_locked('
]:
    code += extract(sig)
code += r'''
int main(void){
 unsigned cap=8*1024*1024,base=4096;
 uint8_t *vram=mmap(0,cap,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);
 assert(vram!=MAP_FAILED&&(uintptr_t)vram+cap<=UINT32_MAX);
 unsigned depths[]={8,16,32};
 for(unsigned d=0;d<3;d++){
  memset(&g_r128,0,sizeof(g_r128));memset(vram,0xa5,cap);
  for(unsigned i=0;i<2048;i++)regs[i]=0x10000000+i;
  g_r128.fb_bar=(uintptr_t)vram;g_r128.vram_size=cap;
  g_r128.active=g_r128.detected=g_r128.accel_ok=g_r128.cursor_ready=true;
  g_r128.firmware_info_valid=g_r128.panel_native_valid=true;
  g_r128.native_width=1400;g_r128.native_height=1050;g_r128.cursor_offset=cap-1024;
  unsigned bytes=depths[d]/8,pitch=(1400*bytes+31)&~31U,end=base+pitch*1050;
  gfx_info_t info={7,g_r128.fb_bar+base,1400,1050,pitch,depths[d]};
  g_r128.width=1400;g_r128.height=1050;g_r128.pitch=pitch;g_r128.bpp=depths[d];g_r128.fb_offset=base;
  g_r128.firmware_info=info;
  // Fail closed unless BIOS geometry/depth/stride and full VRAM extent are valid.
  g_r128.firmware_info.width=800;assert(!r128_viewport_init());g_r128.firmware_info=info;
  g_r128.firmware_info.bpp=24;assert(!r128_viewport_init());g_r128.firmware_info=info;
  g_r128.firmware_info.pitch=pitch-1;assert(!r128_viewport_init());g_r128.firmware_info=info;
  g_r128.cursor_offset=end-1;assert(!r128_viewport_init());g_r128.cursor_offset=cap-1024;
  assert(r128_viewport_init()&&g_r128.scanout_end==end);
  unsigned n;gfx_display_mode_t modes[5];
  assert(r128_list_modes(NULL,0,&n)&&n==5);
  assert(r128_list_modes(modes,2,&n)&&n==2);
  assert(r128_list_modes(modes,0,&n)&&n==0);
  assert(r128_list_modes(modes,5,&n)&&n==5);
  const unsigned order[]={0,1,2,3,4,3,2,1,0,4};
  for(unsigned repeat=0;repeat<2;repeat++)for(unsigned step=0;step<sizeof(order)/sizeof(*order);step++){
   unsigned m=order[step];
   unsigned w=modes[m].width,h=modes[m].height;
   unsigned x=((1400-w)/2)&~((32/bytes)-1),y=(1050-h)/2;
   unsigned before=drains;
   g_r128.accel_ok=true;g_r128.surface_used=true;
   assert(r128_set_mode(&info,w,h,depths[d]));
   assert(drains==before+1&&!locked&&!g_r128.surface_used);
   assert(info.pitch==pitch&&info.framebuffer==g_r128.fb_bar+base+y*pitch+x*bytes);
   assert(g_r128.viewport_x==x&&g_r128.viewport_y==y&&g_r128.firmware_info.width==1400);
   assert(regs[R128_DEFAULT_OFFSET/4]==info.framebuffer-g_r128.fb_bar);
   assert(regs[R128_DEFAULT_PITCH/4]==pitch/bytes/8);
   assert(r128_visible_end()==end);
   unsigned off,rows,size;
   if(r128_surface_layout(&off,&size))assert(off>=end&&off+size<=g_r128.cursor_offset);
   if(r128_staging_tile_layout(&off,&rows))assert(off>=end&&off+rows*pitch<=g_r128.cursor_offset);
   assert(r128_bridge_reserved_vram_end()>=end);
   if(w==1400)assert(r128_bridge_reserved_vram_end()==end);
   assert(!(r128_capabilities()&GFX_CAP_PRESENT_VRAM_BLIT));
   assert(r128_capabilities()&GFX_CAP_BITBLT_COPY_HW);
   uint32_t *src=malloc(w*h*4);assert(src);
   for(unsigned i=0;i<w*h;i++)src[i]=0xff123456;
   gfx_rect_t rect={0,0,w,h};uint32_t fence=99;
   g_r128.accel_ok=true;
   assert(r128_present_buffer(&info,src,w,&rect,1,&fence)&&fence==0&&!locked);
   unsigned pixel=bytes==4?0xff123456:bytes==2?bk_rgb565_encode(0xff123456):r128_rgb_to_332(0xff123456);
   for(unsigned row=0;row<1050;row++)for(unsigned col=0;col<pitch;col++){
    bool inside=row>=y&&row<y+h&&col>=x*bytes&&col<(x+w)*bytes;
    assert(vram[base+row*pitch+col]==(inside?(uint8_t)(pixel>>(8*(col%bytes))):0));
   }
   for(unsigned i=0;i<base;i++)assert(vram[i]==0xa5);
   for(unsigned i=end;i<cap;i++)assert(vram[i]==0xa5);
   free(src);
   g_r128.cursor_defined=true;g_r128.cursor_hot_x=3;g_r128.cursor_hot_y=4;
   assert(r128_cursor_move(13,24));
   assert(regs[R128_CUR_HORZ_VERT_POSN/4]==(R128_CUR_LOCK|((x+10)<<16)|(y+20)));
   assert(r128_cursor_move(0,0));
   assert(regs[R128_CUR_HORZ_VERT_POSN/4]==(R128_CUR_LOCK|(x<<16)|y));
  }
  gfx_info_t old=info;unsigned before=writes;uint8_t sample=vram[base];
  assert(!r128_set_mode(&info,1024,800,depths[d]));
  assert(!r128_set_mode(&info,1600,1200,depths[d]));
  assert(!r128_set_mode(&info,800,600,depths[d]==32?16:32));
  assert(writes==before&&!memcmp(&old,&info,sizeof(info))&&vram[base]==sample);
  idle_ok=false;assert(!r128_set_mode(&info,800,600,depths[d]));idle_ok=true;
  acquire_ok=false;assert(!r128_set_mode(&info,800,600,depths[d]));acquire_ok=true;
  assert(writes==before&&!locked&&!memcmp(&old,&info,sizeof(info))&&vram[base]==sample);
  // A 2D setup failure still leaves the physical panel and CPU fallback valid.
  fifo_ok=false;g_r128.accel_ok=true;
  assert(r128_set_mode(&info,800,600,depths[d])&&!g_r128.accel_ok&&!locked);fifo_ok=true;
  if(depths[d]==32){
   g_r128.accel_ok=true;g_r128.overlay_ready=true;g_r128.surface_used=false;
   uint32_t video[16]={0};overlay_pll=true;assert(r128_engine_acquire_2d());
   assert(r128_overlay_put_locked(&info,video,8,4,4,GFX_OVERLAY_YUY2,10,20,40,40));
   r128_engine_release_2d();overlay_pll=false;
   assert(g_r128.overlay_offset>=end);
   assert(regs[R128_OV0_Y_X_START/4]==((10U+g_r128.viewport_x)|((20U+g_r128.viewport_y)<<16)));
   assert(regs[R128_OV0_Y_X_END/4]==((50U+g_r128.viewport_x)|((60U+g_r128.viewport_y)<<16)));
   // Extra VRAM may permit offscreen surfaces, but does not turn a RAM
   // presentation into a hardware blit for the performance counters.
   g_r128.overlay_active=false;g_r128.vram_size=32*1024*1024;
   g_r128.cursor_offset=g_r128.vram_size-1024;
   assert(r128_capabilities()&GFX_CAP_OFFSCREEN_VRAM);
   assert(r128_capabilities()&GFX_CAP_SURFACE_BLIT_HW);
   assert(!(r128_capabilities()&GFX_CAP_PRESENT_VRAM_BLIT));
  }
 }
 assert(barriers>60);munmap(vram,cap);
 puts("PASS: 60 real viewport transitions/presentations ascending and descending at 8/16/32 bpp; immutable LCD/PLL/CRTC, borders, stride, cursor, overlay, VRAM reservations and failure paths");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    (p / 'test.c').write_text(code)
    subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    '-I', str(ROOT), str(p / 'test.c'), '-o', str(p / 'test')], check=True)
    subprocess.run([str(p / 'test')], check=True)
