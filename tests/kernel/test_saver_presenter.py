#!/usr/bin/env python3
"""Exercise saver RGB overlay negotiation, frame contract and CPU fallback."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
code=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define GFX_CAP_OVERLAY_RGB32 (1U<<16)
#define GFX_OVERLAY_XRGB8888 2U
typedef struct {uint16_t width,height;} gui_surface_t;
typedef struct {gui_surface_t surface;} gui_desktop_t;
static uint32_t caps,puts_count,stops_count,logs;
static bool supported,put_success;
static const uint32_t *expected_pixels;
static uint32_t bk_sys_uptime_ms(void){return 1000;}
static bool gfx_overlay_supported(void){return supported;}
static bool gfx_overlay_stop(void){stops_count++;return true;}
static bool gfx_overlay_put(const void *pixels,uint32_t pitch,uint16_t w,uint16_t h,
                            unsigned format,int x,int y,uint16_t dw,uint16_t dh){
 assert(pixels==expected_pixels && pitch==320*4U && w==320 && h==240);
 assert(format==GFX_OVERLAY_XRGB8888 && x==0 && y==0 && dw==1400 && dh==1050);
 puts_count++;return put_success;
}
#define kprintf(...) (++logs)
#include "system/screensavers/ss_present.h"
uint32_t gfx_driver_capabilities(void){return caps;}
int main(void){
 gui_desktop_t d={{1400,1050}};
 uint32_t pixels[1]={0};expected_pixels=pixels;
 ss_presenter_t p={0};
 assert(!ss_presenter_available(&p));
 assert(!ss_presenter_put(&p,&d,pixels,320,240)&&!puts_count);
 caps=GFX_CAP_OVERLAY_RGB32;supported=true;
 /* A backend capability, not generic YUV support, selects the RGB route. */
 assert(!ss_presenter_available(&p));p=(ss_presenter_t){0};
 assert(ss_presenter_available(&p));put_success=true;
 for(unsigned frame=0;frame<20;frame++)assert(ss_presenter_put(&p,&d,pixels,320,240));
 assert(p.active&&p.frames==20&&puts_count==20&&logs==1&&!stops_count);
 /* Failure stops the plane and permanently selects the existing CPU blit. */
 put_success=false;assert(!ss_presenter_put(&p,&d,pixels,320,240));
 assert(!p.active&&p.failed&&stops_count==1);
 put_success=true;assert(!ss_presenter_put(&p,&d,pixels,320,240)&&puts_count==21);
 ss_presenter_stop(&p);assert(stops_count==1);
 p=(ss_presenter_t){0};assert(ss_presenter_put(&p,&d,pixels,320,240));
 ss_presenter_stop(&p);assert(!p.active&&stops_count==2);
 p=(ss_presenter_t){0};put_success=false;
 assert(!ss_presenter_put(&p,&d,pixels,320,240)&&!p.active&&p.failed);
 assert(stops_count==2); /* Driver promises a failed initial put leaves no plane. */
 puts("PASS: RGB capability negotiation; small XRGB/pitch/destination contract; frame ownership, failure stops and CPU fallback; teardown idempotent");
}
'''
with tempfile.TemporaryDirectory(prefix='saver-presenter-') as temporary:
 directory=Path(temporary);source=directory/'test.c';binary=directory/'test'
 source.write_text(code)
 subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                 '-fno-pie','-no-pie','-I'+str(ROOT),str(source),'-o',str(binary)],check=True)
 subprocess.run([str(binary)],check=True)
