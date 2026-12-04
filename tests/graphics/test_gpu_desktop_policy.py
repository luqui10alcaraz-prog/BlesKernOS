#!/usr/bin/env python3
"""Verify 2D desktop preference does not disable explicit GPU viewports."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[2]
source=(ROOT/'gui/gpu_compositor.c').read_text()
def function(name):
    match=re.search(r'^(?:static )?bool '+name+r'\(',source,re.M)
    start=match.start();pos=source.index('(',start)
    opening=source.index('{',pos);end=opening+1;depth=1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[start:end]+'\n'
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <assert.h>
#include <stdio.h>
#define GFX_CAP_PREFER_2D_DESKTOP (1U<<17)
typedef struct window {bool visible,gpu_view_visible;uint32_t gpu_view_surface;struct window *next;} gui_window_t;
typedef struct {gui_window_t *first_window;} gui_desktop_t;
typedef struct {uint16_t width,height;uint8_t bpp;} gfx_info_t;
static struct {bool ready,ordinary;} g_gpu;
static bool g_gpu_force_viewport;
static gui_desktop_t *desktop;
static gfx_info_t info={1400,1050,32};
static uint32_t caps;static unsigned prepared,released,probed;
static uint8_t depth;
static gui_desktop_t *gui_get_desktop(void){return desktop;}
static const gfx_info_t *gfx_get_info(void){return &info;}
static uint32_t gfx_driver_capabilities(void){return caps;}
static uint8_t gui_gfx_output_depth(void){return depth;}
static bool gfx3d_available(void){probed++;return true;}
static bool gpu_prepare(uint16_t w,uint16_t h){assert(w==1400 && h==1050);prepared++;return true;}
static void gpu_release_resources(void){released++;g_gpu.ready=false;}
''' + function('gpu_has_viewport') + function('gui_gpu_compositor_enabled') + function('gui_gpu_compositor_needed') + r'''
int main(void){
 gui_window_t w={true,false,0,NULL};gui_desktop_t d={&w};desktop=&d;
 caps=GFX_CAP_PREFER_2D_DESKTOP;
 assert(!gui_gpu_compositor_needed(&d) && !gui_gpu_compositor_enabled());
 assert(!probed && !prepared);
 g_gpu.ready=true;g_gpu.ordinary=false;
 assert(!gui_gpu_compositor_needed(&d) && released==1 && !g_gpu.ready);
 w.gpu_view_visible=true;w.gpu_view_surface=7;
 assert(gui_gpu_compositor_needed(&d) && gui_gpu_compositor_enabled());
 assert(prepared==1 && probed==1);
 w.gpu_view_visible=false;g_gpu_force_viewport=true;
 assert(gui_gpu_compositor_enabled());assert(prepared==2);g_gpu_force_viewport=false;
 caps=0;assert(gui_gpu_compositor_needed(&d));assert(prepared==3);
 depth=8;assert(!gui_gpu_compositor_enabled());assert(prepared==3);
 puts("PASS production policy: native 2D preference avoids allocation/probing, releases old desktop resources, preserves explicit GPU viewports and host GPU composition");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-desktop-policy-') as tmp:
    p=Path(tmp);(p/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-no-pie',str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
