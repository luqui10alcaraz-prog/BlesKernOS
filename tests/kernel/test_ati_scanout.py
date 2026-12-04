#!/usr/bin/env python3
"""Production scanout pitch/offset, VRAM layout and clipping under sanitizers."""
from pathlib import Path
import re, subprocess, tempfile
ROOT=Path(__file__).resolve().parents[2]
s=(ROOT/'kernel/drivers/graphics/ati_rage128_dvr.c').read_text()
def extract(sig):
 a=s.index(sig);return s[a:s.index('\n}',a)+2]+'\n'
code='''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>
#include <stdio.h>
#define kprintf(...) ((void)0)
typedef struct {uint16_t width,height;} gfx_info_t;
'''+ '\n'.join(re.findall(r'^#define (?:R128_|BK_R128_)[^\n]+',s+(ROOT/'kernel/include/rage128_engine.h').read_text(),re.M))+'\n'
a=s.index('typedef struct {\n    uint16_t width, height;')
code+=s[a:s.index('\ntypedef struct {',a+1)]+'\n'
code+='''
static struct {
 bool active,accel_ok,overlay_active,surface_used,cursor_ready,panel_native_valid;
 uint8_t bpp;uint16_t width,height,pitch;
 uint32_t fb_offset,vram_size,cursor_offset,saved_crtc_gen_cntl,scanout_end;
} g_r128;
static uint32_t regs[2048];
static void r128_write(uint32_t r,uint32_t v){assert(r/4<2048);regs[r/4]=v;}
static uint32_t r128_read(uint32_t r){assert(r/4<2048);return regs[r/4];}
static uint32_t r128_align_up(uint32_t n,uint32_t a){return (n+a-1)&~(a-1);}
static uint32_t r128_align_down(uint32_t n,uint32_t a){return n&~(a-1);}
'''
for sig in ['static uint32_t r128_bytes_per_pixel(', 'static uint32_t r128_pitch_units(',
 'static uint32_t r128_visible_end(', 'static uint32_t r128_overlay_arena_start(', 'static uint32_t r128_offscreen_limit(', 'static bool r128_surface_layout(',
 'static bool r128_staging_tile_layout(', 'static uint32_t r128_gmc_dst_datatype(',
 'static bool r128_write_mode_registers(', 'static bool r128_clip_rect(',
 'static bool r128_write_pixel_layout(',
 'static bool r128_clip_blit(']:code+=extract(sig)
code+='''
int main(void){
 g_r128.active=g_r128.accel_ok=g_r128.cursor_ready=true;
 g_r128.fb_offset=4096;g_r128.vram_size=8*1024*1024;
 g_r128.cursor_offset=g_r128.vram_size-1024;
 unsigned depths[]={8,16,32};
 for(unsigned d=0;d<3;d++)for(unsigned i=0;i<sizeof(g_r128_modes)/sizeof(g_r128_modes[0]);i++){
  const r128_mode_t *m=&g_r128_modes[i];
  g_r128.bpp=depths[d];g_r128.width=m->width;g_r128.height=m->height;
  g_r128.pitch=r128_align_up(m->width*r128_bytes_per_pixel(),32);
  assert(r128_write_mode_registers(m,g_r128.pitch));
  assert(regs[R128_CRTC_PITCH/4]==g_r128.pitch/(depths[d]/8)/8);
  assert(regs[R128_CRTC_OFFSET/4]==4096 && !regs[R128_CRTC_OFFSET_CNTL/4]);
  assert((regs[R128_CRTC_GEN_CNTL/4]&R128_CRTC_PIX_WIDTH_MASK)==r128_gmc_dst_datatype());
  uint32_t old_ht=regs[R128_CRTC_H_TOTAL_DISP/4],old_vt=regs[R128_CRTC_V_TOTAL_DISP/4];
  regs[R128_FP_HORZ_STRETCH/4]=0x12345678;
  assert(r128_write_pixel_layout(g_r128.pitch));
  assert(regs[R128_CRTC_H_TOTAL_DISP/4]==old_ht && regs[R128_CRTC_V_TOTAL_DISP/4]==old_vt);
  assert(regs[R128_FP_HORZ_STRETCH/4]==0x12345678);
  unsigned off=0,size=0,rows=0;
  if(r128_surface_layout(&off,&size)){
   assert(off>=r128_visible_end() && off+size<=g_r128.cursor_offset);
  }
  if(r128_staging_tile_layout(&off,&rows)){
   assert(off>=r128_visible_end() && rows>0 && rows<=128);
   assert(off+rows*g_r128.pitch<=g_r128.cursor_offset);
  }
  assert(!r128_write_mode_registers(m,g_r128.pitch-1));
 }
 // Exactly exhausted VRAM must never yield an overlapping staging surface.
 g_r128.bpp=32;g_r128.width=1024;g_r128.height=768;g_r128.pitch=4096;
 g_r128.cursor_offset=r128_visible_end();
 assert(!r128_surface_layout(0,0)&&!r128_staging_tile_layout(0,0));
 g_r128.cursor_offset+=4096;
 unsigned off,rows;assert(r128_staging_tile_layout(&off,&rows)&&rows==1);
 gfx_info_t info={1024,768};
 int x=INT_MAX,y=0,w=INT_MAX,h=4;
 assert(!r128_clip_rect(&info,&x,&y,&w,&h));
 x=0;w=INT_MAX;assert(r128_clip_rect(&info,&x,&y,&w,&h)&&w==1024);
 x=INT_MIN;w=INT_MAX;assert(!r128_clip_rect(&info,&x,&y,&w,&h));
 int sx=INT_MIN,sy=0,dx=INT_MAX,dy=0;w=INT_MAX;h=1;
 assert(!r128_clip_blit(&info,&sx,&sy,&dx,&dy,&w,&h));
 sx=-10;sy=-2;dx=20;dy=4;w=40;h=20;
 assert(r128_clip_blit(&info,&sx,&sy,&dx,&dy,&w,&h));
 assert(sx==0&&sy==0&&dx==30&&dy==6&&w==30&&h==18);
 puts("PASS: all 15 mode/depth pitches, padded 1400 pitch, offsets, VRAM boundaries and overflow-safe clipping");
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.c').write_text(code)
 subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                 '-fno-pie','-no-pie',str(p/'test.c'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
