#!/usr/bin/env python3
"""Validate Mesa's actual vertex-color and lightmap GPU state translation."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]
mesa=root/'libs/Mesa-3.5'
code=r'''
#include <assert.h>
#include <stdio.h>
#include "bkmesa_gpu.c"
static bk_u32 caps;
bk_u32 gfx3d_capabilities(void) {return caps;}
static void index_texel(const struct gl_texture_image *image, GLint x, GLint y, GLint z, GLvoid *out) {
    (void)image;(void)x;(void)y;(void)z; ((GLchan *)out)[0]=1;
}
static unsigned single_calls,dual_calls,uploads,creates,destroys,waits,mip_uploads;
static bk_surface last0,last1,protected_surface;
static bk_u32 lastf0,lastf1;
static GLboolean fail_create;
void bk_sys_log(const char *s){(void)s;}
bk_bool gfx3d_surface_create(const bk_surface_desc *d,bk_surface *o){
 assert(d->width==4&&d->height==4);
 if(fail_create){fail_create=0;*o=0;return 0;}
 *o=1000U+(++creates);return 1;
}
bk_bool gfx3d_surface_destroy(bk_surface h){assert(h!=protected_surface);destroys++;return 1;}
bk_bool gfx3d_surface_upload(bk_surface h,const bk_u32 *p,bk_u32 pitch,const bk_rect *r){
 assert(h&&p&&pitch==4&&r->w==4&&r->h==4);uploads++;return 1;
}
bk_bool gfx3d_surface_upload_mip(bk_surface h,bk_u32 l,const bk_u32 *p,bk_u32 pitch){
 assert(h&&p&&l<3&&pitch==(4U>>l));mip_uploads++;return 1;
}
bk_bool gfx3d_draw_triangles(bk_surface h,bk_surface t,const bk_vertex *v,bk_u32 n,bk_u32 f,bk_u32 *o){
 (void)t;(void)f;assert(h&&v&&n==3);single_calls++;*o=1;return 1;
}
bk_bool gfx3d_draw_triangles_dual(bk_surface h,bk_surface a,bk_surface b,const bk_vertex2 *v,bk_u32 n,bk_u32 f,bk_u32 f2,bk_u32 *o){
 assert(h&&a&&b&&v&&n%3==0&&n<=2304);
 assert(v[0].u1==.75f&&v[0].v1==.25f);
 last0=a;last1=b;lastf0=f;lastf1=f2;dual_calls++;*o=1;return 1;
}
bk_bool gfx3d_wait_fence(bk_u32 f){assert(f);waits++;return 1;}
bk_bool gfx3d_end(bk_surface h,bk_u32 *f){assert(h);*f=1;return 1;}
static void rgb_texel(const struct gl_texture_image *image, GLint x, GLint y, GLint z, GLvoid *out){
 (void)image;(void)x;(void)y;(void)z;GLchan *p=out;p[0]=100;p[1]=200;p[2]=50;p[3]=255;
}
static void dual_test(void){
 GLcontext ctx={0};bkmesa_gpu_context gpu={0};
 struct gl_texture_object obj[2]={{0}};struct gl_texture_image im[2]={{0}};
 SWvertex v[3]={{0}};bk_vertex2 out[3];bk_vertex single[3]={{0}};
 gpu.ctx=&ctx;gpu.width=gpu.height=32;gpu.draw_open=1;gpu.render_gpu=1;gpu.target=7;
 gpu.capabilities=BK_CAP_DUAL_TEXTURE_MODULATE;ctx.DepthMaxF=65535;
 ctx.Const.MaxTextureUnits=2;ctx.Texture._ReallyEnabled=TEXTURE0_2D|TEXTURE1_2D;
 for(unsigned i=0;i<2;i++){
   ctx.Texture.Unit[i]._ReallyEnabled=TEXTURE0_2D;ctx.Texture.Unit[i].EnvMode=GL_MODULATE;
   ctx.Texture.Unit[i]._Current=&obj[i];obj[i].Complete=1;obj[i].Image[0]=&im[i];
   obj[i].MinFilter=obj[i].MagFilter=i?GL_LINEAR:GL_NEAREST;
   obj[i].WrapS=i?GL_CLAMP_TO_EDGE:GL_REPEAT;obj[i].WrapT=i?GL_REPEAT:GL_CLAMP_TO_EDGE;
   im[i].Width2=im[i].Height2=4;im[i].Depth2=1;im[i].Format=GL_RGB;im[i].Data=&im[i];im[i].FetchTexel=rgb_texel;
 }
 assert(!texture_supported(&ctx)&&!dual_supported(&ctx,0)&&dual_supported(&ctx,gpu.capabilities));
 gpu.supported=1;gpu.requested_renderer=BKMESA_RENDERER_AUTO;ctx.RenderMode=GL_RENDER;ctx.Visual.rgbMode=1;
 for(unsigned i=0;i<4;i++)ctx.Color.ColorMask[i]=255;
 gpu.capabilities=BK_CAP_TEXTURES;
 assert(!state_supported(&gpu,&ctx));
 gpu.capabilities|=BK_CAP_DUAL_TEXTURE_MODULATE;
 assert(state_supported(&gpu,&ctx));
 ctx.Texture.Unit[1].EnvMode=GL_DECAL;assert(!dual_supported(&ctx,gpu.capabilities));ctx.Texture.Unit[1].EnvMode=GL_MODULATE;
 obj[1].MinFilter=GL_LINEAR_MIPMAP_NEAREST;assert(!dual_supported(&ctx,gpu.capabilities));obj[1].MinFilter=GL_LINEAR;
 ctx.Color.BlendEnabled=1;assert(!dual_supported(&ctx,gpu.capabilities));ctx.Color.BlendEnabled=0;
 ctx.Texture.Unit[0].EnvMode=GL_REPLACE;assert(!dual_supported(&ctx,gpu.capabilities));im[0].Format=GL_RGBA;assert(dual_supported(&ctx,gpu.capabilities));ctx.Texture.Unit[0].EnvMode=GL_MODULATE;
 for(unsigned i=0;i<3;i++){
   v[i].win[0]=2+i;v[i].win[1]=8+i;v[i].win[2]=1;v[i].win[3]=1;
   v[i].texcoord[0][0]=.125f;v[i].texcoord[0][1]=.5f;v[i].texcoord[0][3]=1;
   v[i].texcoord[1][0]=.75f;v[i].texcoord[1][1]=.25f;v[i].texcoord[1][3]=1;
   v[i].color[0]=v[i].color[3]=255;
 }
 assert(dual_vertices(&gpu,&ctx,v,v+1,v+2,out)&&out[0].first.u==.125f&&out[0].u1==.75f);
 v[1].texcoord[1][3]=2;assert(!dual_vertices(&gpu,&ctx,v,v+1,v+2,out));v[1].texcoord[1][3]=1;
 v[1].texcoord[1][0]=NAN;assert(!dual_vertices(&gpu,&ctx,v,v+1,v+2,out));v[1].texcoord[1][0]=.75f;
 ctx.Scissor.Enabled=1;ctx.Scissor.Width=2;ctx.Scissor.Height=2;
 assert(!dual_vertices(&gpu,&ctx,v,v+1,v+2,out));ctx.Scissor.Enabled=0;
 assert(submit_dual(&gpu,&ctx,v,v+1,v+2)&&gpu.batch_count==3&&uploads==2&&creates==2);
 protected_surface=gpu.batch_texture;bk_surface t1=gpu.batch_texture2;
 assert(submit_dual(&gpu,&ctx,v,v+1,v+2)&&gpu.batch_count==6&&uploads==2);
 assert(flush_batch(&gpu)&&dual_calls==1&&last0==protected_surface&&last1==t1);
 assert(lastf0==BK_DRAW_REPEAT_U&&lastf1==(BK_DRAW_LINEAR|BK_DRAW_REPEAT_V));
 assert(append_vertices(&gpu,0,0,single,3));
 assert(submit_dual(&gpu,&ctx,v,v+1,v+2)&&single_calls==1);
 assert(append_vertices(&gpu,0,0,single,3)&&dual_calls==2);
 assert(flush_batch(&gpu)&&single_calls==2);
 /* Fill cache with fake occupied entries and force one allocation failure.
  * First texture must survive selection and pressure retry. */
 for(unsigned i=0;i<BKMESA_TEXTURE_CACHE;i++){
   if(!gpu.textures[i].surface){gpu.textures[i].surface=2000+i;gpu.textures[i].owner=&obj[1];gpu.textures[i].last_use=100+i;}
   if(gpu.textures[i].surface==protected_surface)gpu.textures[i].last_use=0;
   if(gpu.textures[i].surface==t1)gpu.textures[i].image=NULL;
 }
 fail_create=1;
 assert(choose_texture_slot(&gpu,protected_surface)->surface!=protected_surface);
 assert(submit_dual(&gpu,&ctx,v,v+1,v+2)&&gpu.batch_texture==protected_surface&&gpu.batch_texture2!=t1);
 assert(destroys==2&&uploads==3);
 assert(end_draw(&gpu)&&dual_calls==3&&gpu.gpu_dirty);
 assert(sizeof(gpu.batch)==3072U*28U);
 protected_surface=0;gpu.draw_open=1;
 struct gl_texture_image lower[2][2];
 for(unsigned unit=0;unit<2;unit++) {
  obj[unit].MinFilter=unit?GL_LINEAR_MIPMAP_NEAREST:GL_NEAREST_MIPMAP_NEAREST;
  obj[unit]._MaxLevel=2;
  for(unsigned l=0;l<2;l++){
   lower[unit][l]=im[unit];lower[unit][l].Width2=lower[unit][l].Height2=2U>>l;
   obj[unit].Image[l+1]=&lower[unit][l];
  }
 }
 assert(!dual_supported(&ctx,gpu.capabilities));
 gpu.capabilities|=BK_CAP_TEXTURE_MIPMAPS|BK_CAP_DUAL_TEXTURE_MIPMAPS;gpu.native_mipmaps=1;
 assert(dual_supported(&ctx,gpu.capabilities));
 lower[1][1].Width2=2;assert(!dual_supported(&ctx,gpu.capabilities));lower[1][1].Width2=1;
 obj[1].MagFilter=GL_NEAREST;assert(!dual_supported(&ctx,gpu.capabilities));obj[1].MagFilter=GL_LINEAR;
 assert(submit_dual(&gpu,&ctx,v,v+1,v+2)&&mip_uploads==6);
 assert(flush_batch(&gpu)&&lastf0==(BK_DRAW_REPEAT_U|BK_DRAW_MIPMAP_NEAREST)&&
        lastf1==(BK_DRAW_LINEAR|BK_DRAW_REPEAT_V|BK_DRAW_MIPMAP_NEAREST));
 assert(submit_dual(&gpu,&ctx,v,v+1,v+2)&&mip_uploads==6);
 assert(flush_batch(&gpu));
 obj[1].MinFilter=GL_LINEAR;
 assert(submit_dual(&gpu,&ctx,v,v+1,v+2)&&mip_uploads==6);
 assert(flush_batch(&gpu)&&lastf0&BK_DRAW_MIPMAP_NEAREST&&!(lastf1&BK_DRAW_MIPMAP_NEAREST));
 puts("PASS Mesa dual mip independent flags, complete chains, cached uploads, malformed chain rejection");
 puts("PASS dual Mesa UV/state admission, cache reuse/pinning, pressure retry, single/dual batch ordering and unchanged batch storage");
}
int main(void) {
    GLcontext ctx={0}; bkmesa_gpu_context gpu={0}; SWvertex in={0}; bk_vertex out;
    gpu.height=32; ctx.DepthMaxF=65535.0f;
    in.color[0]=255; in.color[3]=255;
    ctx.Texture._ReallyEnabled=TEXTURE0_2D;
    ctx.Texture.Unit[0].EnvMode=GL_REPLACE;
    convert_vertex(&gpu,&ctx,&out,&in,0xff00ff00U,GL_TRUE);
    assert(out.color==0xffffffffU);
    ctx.Texture.Unit[0].EnvMode=GL_MODULATE;
    convert_vertex(&gpu,&ctx,&out,&in,0,GL_FALSE);
    assert(out.color==0xffff0000U);
    convert_vertex(&gpu,&ctx,&out,&in,0xff00ff00U,GL_TRUE);
    assert(out.color==0xff00ff00U);
    ctx.Color.BlendEnabled=GL_TRUE; ctx.Color.BlendEquation=GL_FUNC_ADD;
    ctx.Color.BlendSrcRGB=ctx.Color.BlendSrcA=GL_ZERO;
    ctx.Color.BlendDstRGB=ctx.Color.BlendDstA=GL_SRC_COLOR;
    assert(!blend_supported(&ctx,caps));
    caps=BK_CAP_BLEND_MULTIPLY; assert(blend_supported(&ctx,caps));
    ctx.Color.BlendDstA=GL_ONE; assert(!blend_supported(&ctx,caps));
    ctx.Color.BlendSrcRGB=ctx.Color.BlendSrcA=GL_SRC_ALPHA;
    ctx.Color.BlendDstRGB=ctx.Color.BlendDstA=GL_ONE_MINUS_SRC_ALPHA;
    assert(blend_supported(&ctx,caps));
    struct gl_texture_object obj={0}; struct gl_texture_image image={0};
    GLchan rgb[6]={255,0,0, 0,255,32}; GLchan rgba[8]={0,0,0,0, 32,64,255,128};
    image.Format=GL_COLOR_INDEX;image.FetchTexel=index_texel;
    obj.Palette.Format=GL_RGB;obj.Palette.Size=2;obj.Palette.Table=rgb;
    assert(texture_pixel(&ctx,&obj,&image,0,0)==0xff00ff20U);
    obj.Palette.Format=GL_RGBA;obj.Palette.Table=rgba;
    assert(texture_pixel(&ctx,&obj,&image,0,0)==0x802040ffU);
    ctx.Texture.SharedPalette=GL_TRUE;ctx.Texture.Palette.Format=GL_RGB;
    ctx.Texture.Palette.Size=2;ctx.Texture.Palette.Table=rgb;
    assert(texture_pixel(&ctx,&obj,&image,0,0)==0xff00ff20U);
    rgb[3]=200;rgb[4]=16;
    assert(texture_pixel(&ctx,&obj,&image,0,0)==0xffc81020U);
    gpu.ctx=&ctx; image.Data=rgb;obj.Image[0]=&image;
    gpu.textures[0].owner=&obj;gpu.textures[0].image=&image;
    gpu.textures[0].data=image.Data;gpu.textures[0].surface=1;gpu.textures[0].mip_levels=1;
    gpu.textures[0].palette=&ctx.Texture.Palette;
    assert(find_texture(&gpu,&obj,&image)==&gpu.textures[0]);
    ctx.Texture.SharedPalette=GL_FALSE;
    assert(!find_texture(&gpu,&obj,&image));
    gpu.textures[0].palette=&obj.Palette;
    assert(find_texture(&gpu,&obj,&image)==&gpu.textures[0]);
    dual_test();
    puts("PASS indexed texture RGB/RGBA/shared palettes and updates");
    puts("PASS GL_REPLACE ignores primary color; MODULATE/flat colors preserved; lightmap blend gated by capability");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-gpu-state-') as directory:
    c=Path(directory)/'test.c'; c.write_text(code); binary=Path(directory)/'test'
    includes=['include','src','src/math','src/swrast','src/swrast_setup','src/tnl','src/array_cache','src/BlesKernOS']
    subprocess.run(['gcc','-m32','-O2','-DMESA_BLESKERNOS=1','-ffunction-sections','-fdata-sections',
                    *['-I'+str(mesa/p) for p in includes],str(c),'-Wl,--gc-sections','-lm','-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
