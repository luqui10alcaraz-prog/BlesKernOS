#!/usr/bin/env python3
"""Check production outline regions cover the painted border, not its body."""
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[2]
source=(ROOT/'gui/damage.h').read_text()
start=source.index('static inline uint8_t gui_outline_regions(')
opening=source.index('{',start);depth=1;end=opening+1
while depth:
    depth+=(source[end]=='{')-(source[end]=='}');end+=1
code=r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct {int x,y,w,h;} gui_rect_t;
''' + source[start:end] + r'''
int main(void){
 for(int h=-1;h<55;h++)for(int w=-1;w<70;w++) {
  gui_rect_t rect={-3,7,w,h},out[4];unsigned n=gui_outline_regions(rect,out);
  assert(n<=4);
  for(int y=5;y<64;y++)for(int x=-5;x<70;x++) {
   unsigned hits=0;
   for(unsigned i=0;i<n;i++)hits+=x>=out[i].x&&x<out[i].x+out[i].w&&y>=out[i].y&&y<out[i].y+out[i].h;
   int lx=x-rect.x,ly=y-rect.y;
   unsigned border=w>0&&h>0&&lx>=0&&lx<w&&ly>=0&&ly<h&&(lx<2||ly<2||lx>=w-2||ly>=h-2);
   assert(hits==border);
  }
 }
 gui_rect_t out[4];unsigned n=gui_outline_regions((gui_rect_t){0,0,800,600},out),area=0;
 for(unsigned i=0;i<n;i++)area+=out[i].w*out[i].h;
 assert(area==5584);
 printf("PASS production outlines: exact two-pixel border, negative positions/degenerate sizes; 800x600 damage 480000 -> %u pixels\n",area);
}
'''
with tempfile.TemporaryDirectory(prefix='bk-outline-damage-') as tmp:
    p=Path(tmp);(p/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-no-pie',str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
