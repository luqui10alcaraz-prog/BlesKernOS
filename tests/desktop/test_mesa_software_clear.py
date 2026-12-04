#!/usr/bin/env python3
"""Check full software clears discard GPU copies without readback or losing Z."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
mesa = ROOT / 'libs/Mesa-3.5'
code = r'''
#include <assert.h>
#include <stdio.h>
#include "bkmesa_gpu.c"
static unsigned downloads,begins;
bk_bool gfx3d_surface_download(bk_surface s,bk_u32 *p,bk_u32 n,const bk_rect *r){
    (void)s;(void)p;(void)n;(void)r;downloads++;return 0;
}
bk_bool gfx3d_surface_upload(bk_surface s,const bk_u32 *p,bk_u32 n,const bk_rect *r){
    (void)s;(void)p;(void)n;(void)r;assert(0);return 0;
}
bk_bool gfx3d_draw_triangles(bk_surface s,bk_surface t,const bk_vertex *v,bk_u32 n,bk_u32 f,bk_u32 *o){
    (void)s;(void)t;(void)v;(void)n;(void)f;(void)o;assert(0);return 0;
}
bk_bool gfx3d_draw_triangles_dual(bk_surface s,bk_surface a,bk_surface b,const bk_vertex2 *v,bk_u32 n,bk_u32 f,bk_u32 f2,bk_u32 *o){
    (void)s;(void)a;(void)b;(void)v;(void)n;(void)f;(void)f2;(void)o;assert(0);return 0;
}
bk_bool gfx3d_begin(bk_surface s,bk_u32 c,float z,bk_u32 f){
    (void)s;(void)c;(void)z;(void)f;begins++;return 1;
}
bk_bool gfx3d_end(bk_surface s,bk_u32 *f){(void)s;*f=0;return 1;}
bk_bool gfx3d_wait_fence(bk_u32 f){(void)f;return 1;}
int main(void){
    GLcontext ctx={0};bkmesa_gpu_context gpu={0};contexts=&gpu;gpu.ctx=&ctx;
    gpu.width=gpu.height=32;gpu.supported=1;gpu.target=1;
    gpu.requested_renderer=BKMESA_RENDERER_SOFTWARE;
    ctx.Visual.depthBits=16;ctx.Depth.Mask=GL_TRUE;
    for(unsigned i=0;i<4;i++)ctx.Color.ColorMask[i]=255;
    gpu.gpu_dirty=gpu.gpu_depth_dirty=1;
    assert(!bkmesa_gpu_try_clear(&ctx,DD_FRONT_LEFT_BIT|DD_DEPTH_BIT,1,0,0,32,32));
    assert(!gpu.gpu_dirty&&!gpu.gpu_depth_dirty&&gpu.cpu_dirty&&gpu.cpu_depth_dirty);
    assert(!downloads&&!begins);
    gpu.gpu_dirty=gpu.gpu_depth_dirty=1;ctx.Scissor.Enabled=1;
    assert(!bkmesa_gpu_try_clear(&ctx,DD_FRONT_LEFT_BIT|DD_DEPTH_BIT,1,0,0,32,32));
    assert(gpu.gpu_dirty&&gpu.gpu_depth_dirty);ctx.Scissor.Enabled=0;
    ctx.Depth.Mask=GL_FALSE;
    assert(!bkmesa_gpu_try_clear(&ctx,DD_FRONT_LEFT_BIT|DD_DEPTH_BIT,1,0,0,32,32));
    assert(!gpu.gpu_dirty&&gpu.gpu_depth_dirty);
    gpu.gpu_dirty=1;ctx.Depth.Mask=GL_TRUE;ctx.Color.ColorMask[0]=0;
    assert(!bkmesa_gpu_try_clear(&ctx,DD_FRONT_LEFT_BIT|DD_DEPTH_BIT,1,0,0,32,32));
    assert(gpu.gpu_dirty&&gpu.gpu_depth_dirty);ctx.Color.ColorMask[0]=255;
    assert(!bkmesa_gpu_try_clear(&ctx,DD_FRONT_LEFT_BIT|DD_DEPTH_BIT,1,0,0,16,32));
    assert(gpu.gpu_dirty&&gpu.gpu_depth_dirty);
    gpu.requested_renderer=BKMESA_RENDERER_AUTO;
    assert(bkmesa_gpu_try_clear(&ctx,DD_FRONT_LEFT_BIT|DD_DEPTH_BIT,1,0,0,32,32));
    assert(begins==1&&gpu.gpu_dirty&&gpu.gpu_depth_dirty);
    puts("PASS: full software recovery clear avoids stale GPU/Z readback; scissor, masks, partial size and GPU clear semantics preserved");
}
'''
with tempfile.TemporaryDirectory(prefix='mesa-software-clear-') as directory:
    directory = Path(directory)
    c, binary = directory / 'test.c', directory / 'test'
    c.write_text(code)
    includes = ['include','src','src/math','src/swrast','src/swrast_setup','src/tnl','src/array_cache','src/BlesKernOS']
    subprocess.run(['gcc', '-m32', '-O2', '-DMESA_BLESKERNOS=1', '-ffunction-sections',
                    '-fdata-sections', *['-I'+str(mesa/p) for p in includes],
                    str(c), '-Wl,--gc-sections', '-lm', '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
