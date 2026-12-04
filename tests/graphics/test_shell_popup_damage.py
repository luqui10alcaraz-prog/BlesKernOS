#!/usr/bin/env python3
"""Run the shell painter's popup-geometry damage expansion in isolation."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
source=(root/'system/desktop/deskmanager.c').read_text()
start=source.index('for(uint32_t pass=0;pass<2U;pass++)')
opening=source.index('{',start);end=opening+1;depth=1
while depth:
    depth+=(source[end]=='{')-(source[end]=='}');end+=1
code=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef struct {int x,y,w,h;} gui_rect_t;
typedef struct {uint32_t paint_overlay_count,staging_overlay_count;gui_rect_t paint_overlays[12],staging_overlays[12];} gui_program_t;
static gui_rect_t gui_rect_union(gui_rect_t a,gui_rect_t b) {
    int x=a.x<b.x?a.x:b.x,y=a.y<b.y?a.y:b.y;
    int r=a.x+a.w>b.x+b.w?a.x+a.w:b.x+b.w;
    int d=a.y+a.h>b.y+b.h?a.y+a.h:b.y+b.h;
    return (gui_rect_t){x,y,r-x,d-y};
}
static gui_rect_t damage(const gui_program_t *program,gui_rect_t screen) {
''' + source[start:end] + r'''
return screen;
}
int main(void) {
    gui_program_t p={0};
    gui_rect_t row={400,700,254,38},menu={397,500,260,310},sub={655,550,240,250};
    p.paint_overlay_count=p.staging_overlay_count=3;
    p.paint_overlays[0]=p.staging_overlays[0]=(gui_rect_t){390,998,620,52};
    p.paint_overlays[1]=p.staging_overlays[1]=menu;
    p.paint_overlays[2]=p.staging_overlays[2]=sub;
    gui_rect_t r=damage(&p,row);assert(!memcmp(&r,&row,sizeof(r)));
    p.staging_overlay_count=2;r=damage(&p,row);
    gui_rect_t expected=gui_rect_union(row,sub);assert(!memcmp(&r,&expected,sizeof(r)));
    p.paint_overlay_count=2;p.staging_overlay_count=3;r=damage(&p,row);
    assert(!memcmp(&r,&expected,sizeof(r)));
    p.paint_overlay_count=3;p.staging_overlays[2].x+=30;
    r=damage(&p,row);expected=gui_rect_union(expected,p.staging_overlays[2]);
    assert(!memcmp(&r,&expected,sizeof(r)));
    p.paint_overlay_count=p.staging_overlay_count=0;r=damage(&p,row);
    assert(!memcmp(&r,&row,sizeof(r)));
    p.paint_overlay_count=p.staging_overlay_count=255;
    for(unsigned i=0;i<12;i++)p.paint_overlays[i]=p.staging_overlays[i]=menu;
    r=damage(&p,row);assert(!memcmp(&r,&row,sizeof(r)));
    puts("PASS production popup damage: stable hover remains 254x38; open/close/move restores geometry; bounded metadata");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-popup-damage-') as tmp:
    p=Path(tmp);(p/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all','-no-pie',str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
