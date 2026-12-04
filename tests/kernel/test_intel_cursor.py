#!/usr/bin/env python3
"""Production i85x optional cursor against fake MMIO; never executes WBINVD."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
CODE = r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#define kmalloc malloc
#define kmemset memset
#define kprintf printf
#define GMA_TIMEOUT 100U
#define GMA_LOCKED(name,args,op) static bool name args{return (op);}
static struct {bool active,dma_fault,pipe_b;struct {unsigned id,generation;} *chip;} g_gma;
static uint32_t regs[0x80000/4],writes,lines,flushes;
static bool stalled,bad_read;
static uint32_t gma_read(uint32_t r){
 if(r==0x70008 || r==0x71008)return 1U<<31;
 if(r==0x70000 || r==0x71000)return stalled?1U:(++lines%3U);
 if(bad_read && r==0x70084)return regs[r/4]^4096U;
 return regs[r/4];
}
static void gma_write(uint32_t r,uint32_t v){assert(r<0x80000);regs[r/4]=v;writes++;}
static bool mm_set_allocation_owner(void *p,uint32_t owner){assert(p && !owner);return true;}
static uint32_t gma_cursor_physical(const void *p){assert(!((uintptr_t)p&4095U));return 0x1234000;}
static void gma_cursor_flush(void){flushes++;}
#include "kernel/drivers/graphics/intel_i830_cursor.inc"
int main(void){
 g_gma.chip=malloc(sizeof(*g_gma.chip));g_gma.chip->id=0x3582;g_gma.chip->generation=2;
 g_gma.active=true;g_gma.pipe_b=true;
 uint32_t image[4]={0x80ff0000,0xff00ff00,0x000000ff,0xffffffff};
#if !INTEL_GMA_HW_CURSOR
 assert(!gma_cursor_eligible() && !gma_cursor_define(image,2,2,1,1) && !writes);
#else
 regs[GMA_CUR_BASE/4]=0xbad000;regs[GMA_CUR_POS/4]=0x00110022;
 assert(!gma_cursor_define(image,65,2,0,0) && !gma_cursor_define(image,2,2,2,0) && !writes);
 assert(gma_cursor_locked_define(image,2,2,1,1) && flushes==1);
 assert(gma_cursor.pixels[0]==0x80800000 && gma_cursor.pixels[1]==0xff00ff00);
 assert(gma_cursor.pixels[64]==0 && gma_cursor.pixels[65]==0xffffffff && !gma_cursor.pixels[63]);
 assert(gma_cursor_locked_move(0,0) && regs[GMA_CUR_POS/4]==0x80018001U);
 assert(gma_cursor_locked_show(true) && regs[GMA_CUR_CTL/4]==0x10000027U);
 void *allocation=gma_cursor.raw;
 assert(gma_cursor_define(image,2,2,0,0) && gma_cursor.raw==allocation);
 assert(gma_cursor_show(false) && !regs[GMA_CUR_CTL/4]);
 gma_cursor_restore();assert(!gma_cursor.defined && gma_cursor.raw==allocation);
 assert(regs[GMA_CUR_BASE/4]==0xbad000 && regs[GMA_CUR_POS/4]==0x00110022);
 assert(gma_cursor_define(image,2,2,0,0));bad_read=true;
 assert(!gma_cursor_show(true) && gma_cursor.failed && regs[GMA_CUR_BASE/4]==0xbad000);
 bad_read=false;gma_cursor.failed=false;
 stalled=true;assert(!gma_cursor_define(image,2,2,0,0) && gma_cursor.failed && !gma_cursor_eligible());
#endif
 free(gma_cursor.raw);free(g_gma.chip);
 puts("PASS optional i85x cursor admission, bounds, ARGB, signed hotspot, pipe, pinning and restore; mock MMIO only");
}
'''

with tempfile.TemporaryDirectory(prefix='bk-intel-cursor-') as folder:
    path = Path(folder)/'test.c'
    path.write_text(CODE)
    for enabled in [0, 1]:
        for bits in [[], ['-m32']]:
            binary = Path(folder)/('test'+str(enabled)+('32' if bits else '64'))
            subprocess.run(['gcc', *bits, '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-function', '-fsanitize=address,undefined',
                            '-fno-sanitize-recover=all', '-no-pie', '-I'+str(ROOT),
                            '-DINTEL_GMA_HW_CURSOR='+str(enabled), str(path), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
