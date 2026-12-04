#!/usr/bin/env python3
"""Run the production BitBlt window move against an independent pixel reference."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
source=(ROOT/'gui/compositor.c').read_text()
def function(name):
    pos=source.index(name+'(');start=source.rfind('\n',0,pos)+1
    opening=source.index('{',pos);depth=1;end=opening+1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[start:end]+'\n'
code=r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#undef NULL
#include "gui/gui.h"
#include "kernel/include/gfx.h"
#define GUI_CURSOR_WIDTH 32
#define GUI_CURSOR_HEIGHT 32
#define kmemcpy memcpy
#define kprintf(...) ((void)0)
#define W 192
#define H 128
#define P 200
static uint32_t ram[P*H],vram[P*H],reference[P*H],temporary[P*H];
static gui_rect_t damaged[4];
static unsigned damage_count,blits,presents,requests;
static uint32_t caps=GFX_CAP_PRESENT_BUFFER|GFX_CAP_BITBLT_COPY_HW;
static bool fail_blit;
gui_rect_t gui_rect_union(gui_rect_t a,gui_rect_t b){
 int x=a.x<b.x?a.x:b.x,y=a.y<b.y?a.y:b.y;
 int r=a.x+a.w>b.x+b.w?a.x+a.w:b.x+b.w,d=a.y+a.h>b.y+b.h?a.y+a.h:b.y+b.h;
 return (gui_rect_t){x,y,r-x,d-y};
}
bool gui_rect_intersect(gui_rect_t a,gui_rect_t b,gui_rect_t *o){
 int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y;
 int r=a.x+a.w<b.x+b.w?a.x+a.w:b.x+b.w,d=a.y+a.h<b.y+b.h?a.y+a.h:b.y+b.h;
 if(r<=x || d<=y)return false;*o=(gui_rect_t){x,y,r-x,d-y};return true;
}
#include "gui/damage.h"
bool gui_gpu_compositor_needed(const gui_desktop_t *d){(void)d;return false;}
uint8_t gui_gfx_output_depth(void){return 0;}
uint32_t gfx_driver_capabilities(void){return caps;}
void gui_gfx_present_rect(const gui_surface_t *s,gui_rect_t r){
 for(int y=r.y;y<r.y+r.h;y++)memcpy(vram+y*P+r.x,s->pixels+y*s->pitch+r.x,r.w*4U);presents++;
}
bool gfx_bitblt(int sx,int sy,int dx,int dy,int w,int h,gfx_rop_t rop,uint32_t *f){
 assert(rop==GFX_ROP_COPY);if(fail_blit)return false;
 memcpy(temporary,vram,sizeof(vram));
 for(int y=0;y<h;y++)memcpy(vram+(dy+y)*P+dx,temporary+(sy+y)*P+sx,w*4U);
 *f=1;blits++;return true;
}
bool gfx_flush(void){return true;}
bool gfx_wait_fence(uint32_t f){assert(f==1);return true;}
void gui_desktop_invalidate_overlay_rect(gui_desktop_t *d,gui_rect_t r){
 (void)d;assert(damage_count<4);damaged[damage_count++]=r;
}
void gui_request_paint(void){requests++;}
''' + function('cursor_restore_background') + function('gui_compositor_move_window_2d') + r'''
static void setup(gui_desktop_t *d,gui_window_t *w) {
 memset(d,0,sizeof(*d));memset(w,0,sizeof(*w));
 for(unsigned i=0;i<P*H;i++)ram[i]=vram[i]=reference[i]=0x00100000U+i;
 d->surface=(gui_surface_t){.pixels=ram,.width=W,.height=H,.pitch=P,.clip={0,0,W,H}};
 d->paint_valid=true;d->first_window=d->last_window=d->drag_window=w;
 w->bounds=w->paint_bounds=(gui_rect_t){40,30,64,48};w->paint_bounds_valid=true;
 w->visible=true;w->open_menu=-1;
 damage_count=blits=presents=requests=0;caps=GFX_CAP_PRESENT_BUFFER|GFX_CAP_BITBLT_COPY_HW;fail_blit=false;
}
int main(void) {
 gui_desktop_t d;gui_window_t w;
 for(int dy=-28;dy<=64;dy+=4)for(int dx=-36;dx<=80;dx+=4){
  setup(&d,&w);gui_rect_t old=w.bounds,next={40+dx,30+dy,64,48};
  if(next.x+next.w>W || next.y+next.h>H)continue;
  if(!dx && !dy){assert(gui_compositor_move_window_2d(&d,&w,next));assert(!blits);continue;}
  memcpy(temporary,reference,sizeof(reference));
  for(int y=0;y<48;y++)memcpy(reference+(next.y+y)*P+next.x,temporary+(old.y+y)*P+old.x,64*4U);
  assert(gui_compositor_move_window_2d(&d,&w,next));assert(blits==1 && requests==1);
  assert(!memcmp(ram,reference,sizeof(ram)) && !memcmp(vram,reference,sizeof(vram)));
  for(int y=0;y<H;y++)for(int x=0;x<W;x++) {
   bool in_old=x>=old.x&&x<old.x+old.w&&y>=old.y&&y<old.y+old.h;
   bool in_new=x>=next.x&&x<next.x+next.w&&y>=next.y&&y<next.y+next.h;
   unsigned hits=0;for(unsigned i=0;i<damage_count;i++)
    hits+=x>=damaged[i].x&&x<damaged[i].x+damaged[i].w&&y>=damaged[i].y&&y<damaged[i].y+damaged[i].h;
   assert(hits==(unsigned)(in_old&&!in_new));
  }
 }
 setup(&d,&w);d.cursor_valid=true;d.cursor_rect=(gui_rect_t){48,36,4,3};
 for(int y=0;y<3;y++)for(int x=0;x<4;x++){
  d.cursor_backing[y*GUI_CURSOR_WIDTH+x]=ram[(36+y)*P+48+x];ram[(36+y)*P+48+x]=vram[(36+y)*P+48+x]=0x00ffffff;
 }
 assert(gui_compositor_move_window_2d(&d,&w,(gui_rect_t){44,32,64,48}));
 assert(presents==1 && !d.cursor_valid && !memcmp(ram,vram,sizeof(ram)));
 setup(&d,&w);gui_program_t shell={0};shell.paint=(gui_program_paint_t)1;
 shell.scene_owner=true;shell.paint_overlay_count=1;shell.paint_overlays[0]=(gui_rect_t){60,30,30,30};d.first_program=&shell;
 assert(!gui_compositor_move_window_2d(&d,&w,(gui_rect_t){44,32,64,48}));assert(!blits);
 setup(&d,&w);w.content_pending=true;
 assert(!gui_compositor_move_window_2d(&d,&w,(gui_rect_t){44,32,64,48}));assert(!blits);
 setup(&d,&w);caps=GFX_CAP_PRESENT_BUFFER;
 assert(!gui_compositor_move_window_2d(&d,&w,(gui_rect_t){44,32,64,48}));assert(!blits);
 setup(&d,&w);assert(!gui_compositor_move_window_2d(&d,&w,(gui_rect_t){-1,32,64,48}));assert(!blits);
 setup(&d,&w);fail_blit=true;
 assert(!gui_compositor_move_window_2d(&d,&w,(gui_rect_t){44,32,64,48}));assert(w.bounds.x==40 && !damage_count);
 puts("PASS production 2D move: all overlap directions/disjoint moves, exact exposed strips, padded RAM mirror, software cursor removal, popup/pending/offscreen/capability/failure guards");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-2d-move-') as tmp:
    p=Path(tmp);(p/'test.c').write_text(code)
    subprocess.run(['gcc','-m32','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-I'+str(ROOT),
        str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
