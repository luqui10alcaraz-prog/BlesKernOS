#!/usr/bin/env python3
"""Compare real logo painting with clipped damage against complete frames."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'system/screensavers/ss_logo.c').read_text()
def function(signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2] + '\n'

code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { int x,y,w,h; } gui_rect_t;
typedef struct { uint32_t *pixels; unsigned width,height,pitch; gui_rect_t clip;
    int origin_x,origin_y; unsigned storage_width,storage_height; } gui_surface_t;
typedef struct { gui_surface_t surface; } gui_desktop_t;
typedef struct { void *state; } gui_program_t;
#include "system/screensavers/ss_scale.h"
'''
start = source.index('typedef struct {')
code += source[start:source.index('} ss_logo_state_t;', start) + len('} ss_logo_state_t;')]
code += r'''
static gui_rect_t damage;
static unsigned invalidations, paints;
static void bk_gui_desktop_invalidate_rect(gui_desktop_t *d,gui_rect_t r) {
    (void)d;damage=r;invalidations++;
}
static void bk_gui_request_paint(void) {paints++;}
static void bk_gui_gfx_clear(gui_surface_t *s,uint32_t color) {
    for(int y=s->clip.y;y<s->clip.y+s->clip.h;y++)
        for(int x=s->clip.x;x<s->clip.x+s->clip.w;x++)s->pixels[y*s->pitch+x]=color;
}
static void draw_logo(gui_surface_t *s,int x,int y) {(void)s;(void)x;(void)y;assert(0);}
'''
for signature in ['static uint32_t rand_next(', 'static void draw_stars(',
                  'static void ss_logo_move_axis(', 'static void ss_logo_request_frame(',
                  'static void ss_logo_paint(']:
    code += function(signature)
code += r'''
int main(void) {
    const unsigned width=1400,height=1050,pitch=1407;
    uint32_t *reference=calloc(pitch*height,4),*actual=calloc(pitch*height,4),logo[208*58];
    assert(reference&&actual);
    for(unsigned i=0;i<208*58;i++)logo[i]=i*0x13f2dU&0xffffffU;
    gui_desktop_t d={.surface={.width=width,.height=height}};
    ss_logo_state_t state={.desktop=&d,.active=true,.x=100,.y=200,.dx=2,.dy=2,.logo_pixels=logo};
    gui_program_t p={.state=&state};
    gui_surface_t full={.pixels=reference,.width=width,.height=height,.pitch=pitch,.clip={0,0,width,height}};
    gui_surface_t partial=full;partial.pixels=actual;
    ss_logo_paint(&p,&d,&full);ss_logo_paint(&p,&d,&partial);
    unsigned largest=0;
    for(unsigned frame=1;frame<=400;frame++) {
        ss_logo_request_frame(&state,frame*33U);
        assert(invalidations==frame && paints==frame);
        assert(damage.x>=0 && damage.y>=0 && damage.x+damage.w<=(int)width && damage.y+damage.h<=(int)height);
        unsigned area=damage.w*damage.h;if(area>largest)largest=area;
        partial.clip=damage;ss_logo_paint(&p,&d,&partial);ss_logo_paint(&p,&d,&full);
        assert(!memcmp(reference,actual,pitch*height*4));
    }
    /* Rendering itself never changes geometry outside the scheduled clip. */
    int x=state.x,y=state.y;ss_logo_paint(&p,&d,&partial);assert(state.x==x&&state.y==y);
    unsigned before=invalidations;ss_logo_request_frame(&state,state.last_motion_ms);
    assert(invalidations==before);
    state.last_motion_ms=UINT32_MAX-19U;ss_logo_request_frame(&state,13U);
    assert(state.last_motion_ms==10U);
    assert(largest<15000);
    printf("PASS: 400 clipped logo frames match full repaint incl. reflections; max=%u vs %u pixels, %.1fx less damage\n",
        largest,width*height,(double)width*height/largest);
    free(reference);free(actual);
}
'''
with tempfile.TemporaryDirectory(prefix='saver-logo-damage-') as directory:
    directory = Path(directory)
    c, binary = directory / 'test.c', directory / 'test'
    c.write_text(code)
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra',
                    '-Wno-unused-function', '-I'+str(ROOT),
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    str(c), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
