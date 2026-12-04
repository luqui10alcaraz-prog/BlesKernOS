#!/usr/bin/env python3
"""Production RGB/YUV scaler submission with guarded VRAM and deferred latch."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
s = (ROOT / 'kernel/drivers/graphics/ati_rage128_dvr.c').read_text()

def extract(sig):
    a = s.index(sig)
    return s[a:s.index('\n}', a) + 2] + '\n'

code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {uint16_t width,height;uint8_t bpp;} gfx_info_t;
typedef enum {GFX_OVERLAY_YUY2=0,GFX_OVERLAY_UYVY=1,GFX_OVERLAY_XRGB8888=2} gfx_overlay_format_t;
''' + '\n'.join(re.findall(r'^#define R128_[^\n]+', s, re.M)) + '\n'
code += '\n'.join(re.findall(r'^#define BK_R128_[^\n]+',
    (ROOT / 'kernel/include/rage128_engine.h').read_text(), re.M)) + '\n'
code += r'''
static struct {
 bool active,overlay_ready,overlay_active,overlay_flip_pending,surface_used,engine_busy,cursor_ready;
 uint8_t overlay_bank,bpp;uint16_t pitch,height,viewport_x,viewport_y;
 uint32_t fb_offset,scanout_end,vram_size,cursor_offset,surface_offset,surface_size,overlay_offset,overlay_size;
 uintptr_t fb_bar;
} g_r128;
static uint32_t regs[512],line,ticks,wraps,writes,copies,barriers,fills,pll_reads;
static bool running=true,lock_ok=true;
static uint32_t r128_align_up(uint32_t n,uint32_t a){return (n+a-1)&~(a-1);}
static uint32_t r128_align_down(uint32_t n,uint32_t a){return n&~(a-1);}
static uint32_t pit_get_frequency_hz(void){return 100;}
static uint32_t pit_get_ticks(void){return ticks++;}
static uint32_t r128_pll_read(uint8_t r){assert(r==R128_VCLK_ECP_CNTL);pll_reads++;return 0xa5a5027b;}
static uint32_t r128_read(uint32_t r){
 if(r==R128_CRTC_VLINE_CRNT_VLINE){
  unsigned old=line;if(running)line=(line+31)%1080;if(line<old)wraps++;return line<<16;
 }
 assert(r==R128_OV0_REG_LOAD_CNTL);
 return lock_ok&&(regs[r/4]&1)?8:0;
}
static void r128_write(uint32_t r,uint32_t v){
 /* Firmware display timings, PLL data/index, interrupt status and scanout
  * registers are deliberately absent from this permitted register range. */
 assert(r>=0x400&&r<0x500);writes++;
 if(r>=R128_OV0_VID_BUF0_BASE_ADRS&&r<R128_OV0_VID_BUF0_BASE_ADRS+24)assert(barriers);
 regs[r/4]=v;
}
static void r128_copy_dwords_to_vram(volatile uint32_t *dst,const uint32_t *src,uint32_t n){
 uintptr_t off=(uintptr_t)dst-g_r128.fb_bar;
 assert(off>=g_r128.vram_size-BK_R128_TOP_GUARD_BYTES-BK_R128_OVERLAY_RESERVED_BYTES);
 assert(off+n*4<=g_r128.vram_size-BK_R128_TOP_GUARD_BYTES);
 if(g_r128.overlay_flip_pending){
  unsigned active=g_r128.overlay_offset;
  assert(off+n*4<=active||off>=active+R128_OVERLAY_BANK_BYTES);
 }
 copies++;memcpy((void*)dst,src,n*4);
}
static void r128_vram_write_barrier(void){barriers++;}
static bool r128_fill_rect(const gfx_info_t *i,int x,int y,int w,int h,uint32_t c,uint32_t *f){
 (void)i;(void)x;(void)y;(void)w;(void)h;(void)c;(void)f;fills++;return true;
}
static void vesa_fill_rect_rgb(const gfx_info_t *i,int x,int y,int w,int h,uint32_t c){
 (void)i;(void)x;(void)y;(void)w;(void)h;(void)c;assert(0);
}
static bool r128_wait_idle(void){return true;}
'''
for sig in ['static uint32_t r128_visible_end(', 'static uint32_t r128_overlay_arena_start(',
            'static uint32_t r128_offscreen_limit(', 'static bool r128_overlay_stop_locked(',
            'static bool r128_overlay_wait_lock(', 'static bool r128_overlay_wait_frame(',
            'static bool r128_overlay_put_locked(']:
    code += extract(sig)
code += r'''
static bool put(const gfx_info_t *i,const void *src,unsigned pitch,unsigned w,unsigned h,gfx_overlay_format_t f){
 return r128_overlay_put_locked(i,src,pitch,w,h,f,0,0,i->width,i->height);
}
int main(void){
 const unsigned cap=8U*1024*1024,arena=0x750000,bank1=0x7a0000,size=320*240*4;
 uint8_t *vram=malloc(cap+64),*src=malloc(size+64),*snap=malloc(cap+64);assert(vram&&src&&snap);
 memset(vram,0xa5,cap+64);for(unsigned i=0;i<size+64;i++)src[i]=(uint8_t)(i*37+i/251);
 g_r128.active=g_r128.overlay_ready=g_r128.cursor_ready=true;g_r128.bpp=32;
 g_r128.vram_size=cap;g_r128.fb_bar=(uintptr_t)vram;g_r128.pitch=5600;g_r128.height=1050;
 g_r128.scanout_end=5600*1050;g_r128.cursor_offset=cap-1024;
 gfx_info_t info={1400,1050,32};
 assert(r128_overlay_arena_start()==arena&&r128_offscreen_limit()==arena);
 assert(put(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888));
 assert(copies==1&&barriers==1&&fills==0&&pll_reads==1&&wraps==0);
 assert(g_r128.overlay_bank==0&&g_r128.overlay_offset==arena&&g_r128.overlay_size==size);
 assert(g_r128.overlay_flip_pending&&g_r128.overlay_active);
 assert(!memcmp(vram+arena,src,size));
 assert(regs[R128_OV0_KEY_CNTL/4]==R128_OVERLAY_KEY_ALWAYS);
 assert(((regs[R128_OV0_SCALE_CNTL/4]>>8)&15)==6);
 assert((regs[R128_OV0_H_INC/4]&0xffff)==regs[R128_OV0_H_INC/4]>>16);
 assert(regs[R128_OV0_P1_H_ACCUM_INIT/4]==regs[R128_OV0_P23_H_ACCUM_INIT/4]);
 for(unsigned i=0;i<6;i++)assert(regs[(R128_OV0_VID_BUF0_BASE_ADRS+4*i)/4]==arena);
 for(unsigned i=0;i<arena;i++)assert(vram[i]==0xa5);
 for(unsigned i=arena+size;i<cap+64;i++)assert(vram[i]==0xa5);
 unsigned oldwraps=wraps;memset(src,0x36,size);
 assert(put(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888));
 assert(wraps>oldwraps&&g_r128.overlay_bank==1&&g_r128.overlay_offset==bank1);
 assert(!memcmp(vram+bank1,src,size)&&copies==2&&fills==0);
 /* A frozen/missing scanline counter must not permit reuse of either bank. */
 memcpy(snap,vram,cap+64);running=false;unsigned oldcopies=copies;
 assert(!put(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888));
 assert(!g_r128.overlay_active&&g_r128.overlay_flip_pending&&copies==oldcopies);
 assert(!memcmp(snap,vram,cap+64)&&!regs[R128_OV0_SCALE_CNTL/4]);running=true;
 /* Input rejection preserves the currently active state and has no MMIO or copy. */
 unsigned oldwrites=writes;
 assert(!put(&info,src,1280,321,240,GFX_OVERLAY_XRGB8888));
 assert(!put(&info,src,1280,320,241,GFX_OVERLAY_XRGB8888));
 assert(!put(&info,src,1279,320,240,GFX_OVERLAY_XRGB8888));
 assert(!put(&info,src,UINT_MAX,320,240,GFX_OVERLAY_XRGB8888));
 assert(!put(&info,src,1280,320,240,(gfx_overlay_format_t)99));
 assert(!r128_overlay_put_locked(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888,INT_MAX,0,INT_MAX,1));
 assert(oldwrites==writes&&oldcopies==copies);
 /* A centered logical desktop remains inside the original physical scanout. */
 info.width=640;info.height=480;g_r128.viewport_x=376;g_r128.viewport_y=285;
 oldwraps=wraps;assert(put(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888));
 assert(wraps>oldwraps&&g_r128.overlay_bank==0);
 assert(regs[R128_OV0_Y_X_START/4]==(376U|(285U<<16)));
 assert(regs[R128_OV0_Y_X_END/4]==(1016U|(765U<<16)));
 assert(regs[R128_OV0_STEP_BY/4]==0x202);
 /* Arbitrary source stride, odd RGB width, row padding and outer guards. */
 uint8_t rows[32*3];memset(rows,0x71,sizeof(rows));
 assert(put(&info,rows,32,7,3,GFX_OVERLAY_XRGB8888));
 for(unsigned y=0;y<3;y++)for(unsigned x=0;x<32;x++)
  assert(vram[g_r128.overlay_offset+y*32+x]==(x<28?0x71:0));
 /* The prior YUV API uses the same fixed double-buffer pool, no PLL writes. */
 assert(put(&info,rows,14,6,3,GFX_OVERLAY_YUY2));assert(fills==1);
 assert(((regs[R128_OV0_SCALE_CNTL/4]>>8)&15)==11);
 assert(put(&info,rows,14,6,3,GFX_OVERLAY_UYVY));assert(fills==2);
 assert(((regs[R128_OV0_SCALE_CNTL/4]>>8)&15)==12);
 assert(!put(&info,src,1280,640,480,GFX_OVERLAY_YUY2));
 /* A failed register lock is released and leaves the scaler disabled. */
 lock_ok=false;assert(!put(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888));
 assert(!regs[R128_OV0_REG_LOAD_CNTL/4]&&!regs[R128_OV0_SCALE_CNTL/4]);lock_ok=true;
 /* Scanout/2D allocation overlap is rejected before copying. */
 oldcopies=copies;g_r128.scanout_end=arena;
 assert(!put(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888)&&oldcopies==copies);
 g_r128.scanout_end=5600*1050;g_r128.surface_used=true;
 g_r128.surface_offset=arena-32;g_r128.surface_size=64;
 assert(!put(&info,src,1280,320,240,GFX_OVERLAY_XRGB8888)&&oldcopies==copies);
 for(unsigned i=0;i<arena;i++)assert(vram[i]==0xa5);
 for(unsigned i=cap-BK_R128_TOP_GUARD_BYTES;i<cap+64;i++)assert(vram[i]==0xa5);
 assert(r128_overlay_stop_locked()&&!g_r128.overlay_active);
 free(snap);free(src);free(vram);
 puts("PASS: RGB/YUV, two guarded banks, frame-boundary reuse, padded rows, viewport, opaque key, no display/PLL writes, bounded stalls and failure fallback");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-r128-overlay-') as tmp:
    p = Path(tmp)
    (p / 'test.c').write_text(code)
    subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    str(p / 'test.c'), '-o', str(p / 'test')], check=True)
    subprocess.run([str(p / 'test')], check=True)
