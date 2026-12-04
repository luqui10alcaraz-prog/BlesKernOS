#!/usr/bin/env python3
"""Compare production cache/stream composition with uncullled pixel output."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'gui/windows.c').read_text()
start = source.index('static uint8_t window_content_regions(')
end = source.index('void gui_window_set_event_handler(', start)
code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#define W 48
#define H 32
typedef struct {int x,y,w,h;} gui_rect_t;
typedef struct {uint32_t *pixels;int pitch;gui_rect_t clip;} gui_surface_t;
typedef struct {bool gpu;} gui_desktop_t;
typedef struct window {
 struct window *next; gui_desktop_t *desktop;gui_rect_t bounds;
 bool visible,minimized,content_ready,content_cache_rgb332,streaming_content,stream_ready;
 int content_cache_width,content_cache_height,stream_width,stream_height;
 uint32_t *content_cache,*stream_pixels;
} gui_window_t;
static unsigned long copied,converted,streamed;
static bool gui_rect_intersect(gui_rect_t a,gui_rect_t b,gui_rect_t *out){
 int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y;
 int r=a.x+a.w<b.x+b.w?a.x+a.w:b.x+b.w;
 int d=a.y+a.h<b.y+b.h?a.y+a.h:b.y+b.h;
 if(r<=x || d<=y)return false;*out=(gui_rect_t){x,y,r-x,d-y};return true;
}
static gui_rect_t gui_rect_union(gui_rect_t a,gui_rect_t b){
 int x=a.x<b.x?a.x:b.x,y=a.y<b.y?a.y:b.y;
 int r=a.x+a.w>b.x+b.w?a.x+a.w:b.x+b.w;
 int d=a.y+a.h>b.y+b.h?a.y+a.h:b.y+b.h;
 return (gui_rect_t){x,y,r-x,d-y};
}
'''+(root/'gui/damage.h').read_text()+r'''
static bool gui_gpu_compositor_needed(const gui_desktop_t *d){return d->gpu;}
static gui_rect_t gui_window_content_rect(const gui_window_t *w){
 return (gui_rect_t){w->bounds.x+2,w->bounds.y+3,w->bounds.w-4,w->bounds.h-5};
}
static gui_rect_t gui_gfx_get_clip(const gui_surface_t *s){return s->clip;}
static uint32_t color332(uint8_t c){return (c*0x010101U)^0x112233U;}
static uint32_t content_rgb332_to_888(uint8_t c){converted++;return color332(c);}
static void *kmemcpy(void *d,const void *s,size_t n){copied+=n;return memcpy(d,s,n);}
static void gui_gfx_draw_xrgb(gui_surface_t *s,gui_rect_t content,gui_rect_t clip,
 const uint32_t *p,int width,int height){
 gui_rect_t r;if(!gui_rect_intersect(content,clip,&r) || !gui_rect_intersect(r,s->clip,&r))return;
 for(int y=r.y;y<r.y+r.h;y++)for(int x=r.x;x<r.x+r.w;x++){
  s->pixels[y*s->pitch+x]=p[(y-content.y)*height/content.h*width+(x-content.x)*width/content.w];streamed++;
 }
}
'''+source[start:end]+r'''
static uint32_t seed=0x75609;
static unsigned rnd(unsigned n){seed=seed*1664525U+1013904223U;return seed%n;}
static void frame(gui_surface_t *s,gui_window_t *windows,unsigned n,bool reference){
 for(unsigned i=0;i<n;i++){
  gui_window_t *w=windows+i;if(!w->visible || w->minimized)continue;
  gui_rect_t r;if(gui_rect_intersect(w->bounds,s->clip,&r))
   for(int y=r.y;y<r.y+r.h;y++)for(int x=r.x;x<r.x+r.w;x++)s->pixels[y*s->pitch+x]=0x808080U+i;
  if(!reference){
   if(w->streaming_content)gui_window_paint_stream_content(s,w,s->clip);
   else gui_window_paint_cached_content(s,w,s->clip);
  }else{
   gui_rect_t c=gui_window_content_rect(w);
   if(!w->streaming_content){
    if(!w->content_ready)continue;
    if(c.w>w->content_cache_width)c.w=w->content_cache_width;
    if(c.h>w->content_cache_height)c.h=w->content_cache_height;
   }else if(!w->stream_ready)continue;
   if(!gui_rect_intersect(c,s->clip,&r))continue;
   for(int y=r.y;y<r.y+r.h;y++)for(int x=r.x;x<r.x+r.w;x++){
    unsigned at=(y-c.y)*w->content_cache_width+x-c.x;
    uint32_t pixel=w->streaming_content?w->stream_pixels[(y-c.y)*w->stream_height/c.h*w->stream_width+(x-c.x)*w->stream_width/c.w]:
      w->content_cache_rgb332?color332(((uint8_t *)w->content_cache)[at]):w->content_cache[at];
    s->pixels[y*s->pitch+x]=pixel;
   }
  }
 }
}
int main(void){
 uint32_t a[H*(W+5)],b[H*(W+5)],pixels[6][W*H];gui_window_t windows[6];gui_desktop_t desktop={0};
 for(unsigned run=0;run<12000;run++){
  unsigned n=1+rnd(6);memset(windows,0,sizeof(windows));desktop.gpu=(run%7==0);
  for(unsigned i=0;i<n;i++){
   gui_window_t *w=windows+i;w->desktop=run%11?&desktop:NULL;w->next=i+1<n?w+1:NULL;
   w->bounds=(gui_rect_t){(int)rnd(64)-16,(int)rnd(48)-16,8+(int)rnd(40),8+(int)rnd(24)};
   w->visible=rnd(5)!=0;w->minimized=rnd(8)==0;w->content_ready=rnd(7)!=0;
   w->streaming_content=rnd(3)==0;w->stream_ready=rnd(7)!=0;w->content_cache_rgb332=rnd(2);
   w->content_cache_width=1+rnd(44);w->content_cache_height=1+rnd(28);
   w->stream_width=1+rnd(44);w->stream_height=1+rnd(28);
   w->content_cache=w->stream_pixels=pixels[i];for(unsigned j=0;j<W*H;j++)pixels[i][j]=rnd(0xffffff);
  }
  for(unsigned i=0;i<H*(W+5);i++)a[i]=b[i]=0xdeadbeef;
  gui_rect_t clip={rnd(W),rnd(H),1,1};clip.w=1+rnd(W-clip.x);clip.h=1+rnd(H-clip.y);
  gui_surface_t sa={a,W+5,clip},sb={b,W+5,clip};frame(&sa,windows,n,false);frame(&sb,windows,n,true);
  assert(!memcmp(a,b,sizeof(a)));
 }
 /* Exact work checks: fully hidden means no client reads; half coverage
    halves a cached copy, a conversion, and a scaled stream. */
 memset(windows,0,sizeof(windows));desktop.gpu=false;
 gui_window_t *w=windows,*top=windows+1;w->desktop=&desktop;w->next=top;
 w->bounds=(gui_rect_t){0,0,44,30};w->content_ready=true;w->streaming_content=true;w->stream_ready=true;
 w->content_cache=w->stream_pixels=pixels[0];w->content_cache_width=40;w->content_cache_height=25;
 w->stream_width=7;w->stream_height=9;top->visible=true;top->bounds=w->bounds;
 gui_surface_t s={a,W+5,{0,0,W,H}};copied=converted=streamed=0;
 gui_window_paint_cached_content(&s,w,s.clip);gui_window_paint_stream_content(&s,w,s.clip);
 assert(copied==0 && converted==0 && streamed==0);
 top->bounds=(gui_rect_t){2,3,20,25};
 gui_window_paint_cached_content(&s,w,s.clip);assert(copied==2000);
 w->content_cache_rgb332=true;gui_window_paint_cached_content(&s,w,s.clip);assert(converted==500);
 gui_window_paint_stream_content(&s,w,s.clip);assert(streamed==500);
 top->bounds=(gui_rect_t){2,3,1,25};copied=0;
 gui_window_paint_cached_content(&s,w,s.clip);assert(copied==0); /* indexed */
 w->content_cache_rgb332=false;gui_window_paint_cached_content(&s,w,s.clip);assert(copied==4000);
 desktop.gpu=true;copied=0;w->content_cache_rgb332=false;
 gui_window_paint_cached_content(&s,w,s.clip);assert(copied==4000);
 puts("PASS 12000 pixel comparisons; ARGB/RGB332/scaled streams, clipping, padded pitch, incomplete caches, hidden/minimized windows and GPU fallback");
 puts("WORK: full cover 4000 -> 0 cache bytes; half cover 4000 -> 2000 bytes, 1000 -> 500 conversions/stream pixels");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-content-occlusion-') as folder:
    p = Path(folder)
    (p/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Wno-misleading-indentation',
                    '-fsanitize=address,undefined','-fno-omit-frame-pointer',
                    str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
