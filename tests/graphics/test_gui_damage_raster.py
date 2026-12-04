#!/usr/bin/env python3
"""Check production clipped stipple/text against simple full-raster references."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
def function(source,name):
    pos=source.index(name+'(');start=source.rfind('\n',0,pos)+1
    opening=source.index('{',pos);depth=1;end=opening+1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[start:end]+'\n'
font=(ROOT/'gui/font.c').read_text()
prefix='\n'.join(line for line in font[:font.index('void gui_font_draw_string(')].splitlines()
                 if not line.startswith('#include'))
code=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#define W 96
#define H 80
#define P 103
typedef struct {int x,y,w,h;} gui_rect_t;
typedef struct {uint32_t *pixels;int width,height,pitch;gui_rect_t clip;int origin_x,origin_y,storage_width,storage_height;} gui_surface_t;
static unsigned dots,translations;
static bool gui_rect_intersect(gui_rect_t a,gui_rect_t b,gui_rect_t *o){
 int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y;
 int r=a.x+a.w<b.x+b.w?a.x+a.w:b.x+b.w,d=a.y+a.h<b.y+b.h?a.y+a.h:b.y+b.h;
 if(r<=x||d<=y)return false;*o=(gui_rect_t){x,y,r-x,d-y};return true;
}
static gui_rect_t gui_gfx_get_clip(const gui_surface_t *s){return s->clip;}
static void gui_gfx_putpixel(gui_surface_t *s,int x,int y,uint32_t c){
 dots++;if(x<s->clip.x||y<s->clip.y||x>=s->clip.x+s->clip.w||y>=s->clip.y+s->clip.h)return;
 if(x<s->origin_x||y<s->origin_y||x>=s->origin_x+s->storage_width||y>=s->origin_y+s->storage_height)return;
 s->pixels[(y-s->origin_y)*s->pitch+x-s->origin_x]=c;
}
static void gui_gfx_fill_rect(gui_surface_t *s,gui_rect_t r,uint32_t c){
 gui_rect_t v;if(!gui_rect_intersect(r,s->clip,&v))return;
 for(int y=v.y;y<v.y+v.h;y++)for(int x=v.x;x<v.x+v.w;x++)gui_gfx_putpixel(s,x,y,c);
}
static const char *language_expand(const char *s,char *out,uint32_t n){
 (void)out;(void)n;translations++;return !strcmp(s,"@TRANSLATE")?"Texto ampliado":s;
}
''' + prefix + function(font,'gui_font_draw_string_scaled_clipped') + function((ROOT/'gui/windows.c').read_text(),'cde_stipple_rect') + r'''
static void stipple_reference(gui_surface_t *s,gui_rect_t b,uint32_t c){
 if(b.w<3||b.h<3)return;
 for(int y=b.y+1;y<b.y+b.h-1;y+=3)
  for(int x=b.x+1+((y/3)&1);x<b.x+b.w-1;x+=4)gui_gfx_putpixel(s,x,y,c);
}
static void font_reference(gui_surface_t *s,int x,int y,const char *text,int scale,gui_rect_t clip){
 if(scale<1)scale=1;gui_surface_t local=*s;
 if(!gui_rect_intersect(s->clip,clip,&local.clip))return;
 char unused[384];text=language_expand(text,unused,sizeof(unused));
 for(;*text;text++,x+=7*scale){const uint8_t *g=glyph_for((unsigned char)*text);
  for(int row=0;row<8;row++)for(int col=0;col<8;col++)if(g[row]&(0x80U>>col))
   for(int dy=0;dy<scale;dy++)for(int dx=0;dx<scale;dx++)
    gui_gfx_putpixel(&local,x+col*scale+dx,y+row*scale+dy,0x123456);
 }
}
static uint32_t seed=0x55ce123;
static unsigned random_n(unsigned n){seed=seed*1664525U+1013904223U;return seed%n;}
int main(void){
 uint32_t a[P*H],b[P*H];
 for(unsigned i=0;i<12000;i++){
  memset(a,0xa7,sizeof(a));memcpy(b,a,sizeof(a));
  int ox=(int)random_n(25)-12,oy=(int)random_n(25)-12;
  gui_rect_t clip={ox+(int)random_n(W),oy+(int)random_n(H),1,1};
  clip.w=1+random_n(ox+W-clip.x);clip.h=1+random_n(oy+H-clip.y);
  gui_surface_t sa={a,W,H,P,clip,ox,oy,W,H},sb={b,W,H,P,clip,ox,oy,W,H};
  gui_rect_t bounds={(int)random_n(160)-40,(int)random_n(140)-40,(int)random_n(140),(int)random_n(100)};
  cde_stipple_rect(&sa,bounds,0x987654);stipple_reference(&sb,bounds,0x987654);assert(!memcmp(a,b,sizeof(a)));
  int x=(int)random_n(160)-40,y=(int)random_n(140)-40,scale=1+random_n(4);
  gui_rect_t textclip={(int)random_n(160)-40,(int)random_n(140)-40,1+random_n(100),1+random_n(100)};
  const char *text=i%2?"A quick 123 - ":"@TRANSLATE";
  gui_font_draw_string_scaled_clipped(&sa,x,y,text,0x123456,scale,textclip);
  font_reference(&sb,x,y,text,scale,textclip);assert(!memcmp(a,b,sizeof(a)));
 }
 gui_surface_t s={a,W,H,P,{20,20,4,4},0,0,W,H};
 dots=0;cde_stipple_rect(&s,(gui_rect_t){0,0,1400,1050},0);unsigned after=dots;
 dots=0;stipple_reference(&s,(gui_rect_t){0,0,1400,1050},0);assert(after<4&&dots>100000);
 translations=0;gui_font_draw_string_scaled_clipped(&s,0,0,"@TRANSLATE",1,1,s.clip);assert(!translations);
 printf("PASS 12000 pixel comparisons: negative origins, translated text, glyph overlaps, scaling, clips/padding; native small-clip stipple %u -> %u candidate dots\n",dots,after);
}
'''
with tempfile.TemporaryDirectory(prefix='bk-gui-damage-raster-') as temporary:
    folder=Path(temporary);(folder/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',
                    '-fsanitize=address,undefined','-fno-omit-frame-pointer',
                    str(folder/'test.c'),'-o',str(folder/'test')],check=True)
    subprocess.run([str(folder/'test')],check=True)
