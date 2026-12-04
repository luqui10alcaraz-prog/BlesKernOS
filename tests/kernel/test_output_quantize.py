#!/usr/bin/env python3
"""Compare optimized output conversion against the previous color rules."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'gui/gfx.c').read_text()
helper_start = source.index('static inline uint32_t gui_gfx_quantize_palette(')
start = source.index('static void gui_gfx_quantize_output(')
body = source[helper_start:source.index('\n}', start) + 2]
code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "gui/color_palette.h"
typedef struct {uint32_t *pixels; unsigned width,height,pitch;} gui_surface_t;
typedef struct {int x,y,w,h;} gui_rect_t;
static uint8_t g_output_depth;
''' + body + r'''
static uint32_t reference(uint32_t c,unsigned depth){
 if(!depth || depth>=24)return c;
 unsigned r=(c>>16)&255,g=(c>>8)&255,b=c&255;
 if(depth==8)return content_rgb332_to_888(content_rgb888_to_332(c));
 if(depth==16){r>>=3;g>>=2;b>>=3;
  return (((r<<3)|(r>>2))<<16)|(((g<<2)|(g>>4))<<8)|((b<<3)|(b>>2));}
 static const uint32_t ega[]={0x000000,0x0000AA,0x00AA00,0x00AAAA,
  0xAA0000,0xAA00AA,0xAA5500,0xAAAAAA,0x555555,0x5555FF,0x55FF55,
  0x55FFFF,0xFF5555,0xFF55FF,0xFFFF55,0xFFFFFF};
 unsigned best=0,distance=~0U;
 for(unsigned i=0;i<16;i++){
  int dr=(int)r-(int)((ega[i]>>16)&255),dg=(int)g-(int)((ega[i]>>8)&255),db=(int)b-(int)(ega[i]&255);
  unsigned d=dr*dr+dg*dg+db*db;if(d<distance){best=i;distance=d;}
 }
 return ega[best];
}
int main(void){
 uint32_t input[257*39],actual[257*39],expected[257*39];
 unsigned depths[]={0,4,8,16,24,32},seed=0x314159;
 for(unsigned depth=0;depth<6;depth++)for(unsigned kind=0;kind<5;kind++)for(unsigned batch=0;batch<8;batch++){
  g_output_depth=depths[depth];
  for(unsigned i=0;i<257*39;i++){
   seed=seed*1664525U+1013904223U;
   input[i]=kind==0?seed:kind==1?0xa5c0c0c0U:kind==2?content_cache_theme[i%16]:
            kind==3?((i+batch*1024)&255)*0x010101U:((i&31)*0x010101U)^0x00f8fcf8U;
  }
  memcpy(actual,input,sizeof(input));memcpy(expected,input,sizeof(input));
  gui_surface_t surface={actual,251,39,257};gui_rect_t clip={3,2,245,35};
  for(int y=2;y<37;y++)for(int x=3;x<248;x++)expected[y*257+x]=reference(input[y*257+x],g_output_depth);
  gui_gfx_quantize_output(&surface,clip);
  assert(!memcmp(actual,expected,sizeof(actual)));
  // A second conversion has exactly the same behavior as the previous code,
  // including collisions, alpha bits, row padding and untouched screen edges.
  for(int y=2;y<37;y++)for(int x=3;x<248;x++)expected[y*257+x]=reference(expected[y*257+x],g_output_depth);
  gui_gfx_quantize_output(&surface,clip);assert(!memcmp(actual,expected,sizeof(actual)));
 }
 puts("PASS: output color equivalence, repeated/gradient/theme/grey/random inputs, cache collisions, alpha, padded rows, clipping and depth changes");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-output-') as directory:
    out = Path(directory)
    (out / 'test.c').write_text(code)
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    '-I', str(root), str(out / 'test.c'), '-o', str(out / 'test')], check=True)
    subprocess.run([str(out / 'test')], check=True)
