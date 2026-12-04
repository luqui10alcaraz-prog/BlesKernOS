#!/usr/bin/env python3
"""Test production MPEG packing without a GPU or RGB frame allocation."""
from pathlib import Path
import subprocess,tempfile,shutil
root=Path(__file__).resolve().parents[2]
src=root/'libs/native/media/mpeg.c'
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define TYPES_H
#include "libs/native/media/mpeg.c"
void vv_memcpy(void *d,const void *s,uint32_t n){memcpy(d,s,n);}
static void run(unsigned w,unsigned h,bool pot){
 unsigned yp=w+7,cp=(w+1)/2+3,crp=cp+2,ch=(h+1)/2;
 uint8_t *y=malloc(yp*h),*u=malloc(cp*ch),*v=malloc(crp*ch);
 assert(y&&u&&v);
 memset(y,0xcd,yp*h);memset(u,0xcd,cp*ch);memset(v,0xcd,crp*ch);
 for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++)y[j*yp+i]=(i+j*3)%220+16;
 for(unsigned j=0;j<ch;j++)for(unsigned i=0;i<(w+1)/2;i++){
 u[j*cp+i]=(i+j*5)%224+16;v[j*crp+i]=(i*3+j)%224+16;
 }
 plm_frame_t f={.width=w,.height=h,.y={yp,h,y},.cb={cp,ch,u},.cr={crp,ch,v}};
 vv_video_t *video=calloc(1,sizeof(*video));assert(video);
 video->format=VV_FORMAT_MPEG1;video->width=w;video->height=h;video->frame_prepared=true;
 video->prepared_frame=7;video->mpeg.decoded_index=7;video->mpeg.decoded_valid=true;video->mpeg.decoded_frame=&f;
 vv_yuy2_layout_t l;
 assert(vv_mpeg_yuy2_layout(video,pot,&l));
 assert(l.width==w&&l.height==h&&l.pitch==l.storage_width*2&&l.bytes==l.pitch*l.storage_height);
 assert(l.storage_width>=w&&l.storage_height>=h&&!(l.storage_width&1));
 if(pot){assert(!(l.storage_width&(l.storage_width-1))&&!(l.storage_height&(l.storage_height-1)));}
 else assert(l.storage_width==((w+1)&~1U)&&l.storage_height==h);
 if(w==320&&h==240)assert(l.bytes==(pot?262144U:153600U));
 uint8_t *buf=malloc(l.bytes+32);assert(buf);memset(buf,0xa5,l.bytes+32);
 assert(!vv_mpeg_pack_yuy2(video,pot,buf+16,l.bytes-1));
 video->mpeg.decoded_index=8;assert(!vv_mpeg_pack_yuy2(video,pot,buf+16,l.bytes));video->mpeg.decoded_index=7;
 video->frame_prepared=false;assert(!vv_mpeg_pack_yuy2(video,pot,buf+16,l.bytes));video->frame_prepared=true;
 f.cr.width=0;assert(!vv_mpeg_pack_yuy2(video,pot,buf+16,l.bytes));f.cr.width=crp;
 f.y.height=h-1;assert(!vv_mpeg_pack_yuy2(video,pot,buf+16,l.bytes));f.y.height=h;
 f.width=w+1;assert(!vv_mpeg_pack_yuy2(video,pot,buf+16,l.bytes));f.width=w;
 for(unsigned i=0;i<l.bytes+32;i++)assert(buf[i]==0xa5);
 assert(vv_mpeg_pack_yuy2(video,pot,buf+16,l.bytes));
 for(unsigned j=0;j<l.storage_height;j++)for(unsigned i=0;i<l.storage_width;i+=2){
 unsigned sy=j<h?j:h-1,sx=i<w?i:w-1,sx1=i+1<w?i+1:w-1;
 unsigned c=sx/2;const uint8_t *p=buf+16+j*l.pitch+i*2;
 assert(p[0]==y[sy*yp+sx]&&p[1]==u[sy/2*cp+c]&&p[2]==y[sy*yp+sx1]&&p[3]==v[sy/2*crp+c]);
 }
 for(unsigned i=0;i<16;i++)assert(buf[i]==0xa5&&buf[l.bytes+16+i]==0xa5);
 assert(!video->frame_image.pixels&&!video->frame_image_valid);
 free(buf);free(video);free(y);free(u);free(v);
}
int main(void){
 unsigned dims[][2]={{1,1},{3,5},{16,16},{320,240},{352,288},{720,480},{1920,1080}};
 for(unsigned i=0;i<sizeof dims/sizeof dims[0];i++)for(unsigned pot=0;pot<2;pot++)run(dims[i][0],dims[i][1],pot);
 vv_video_t *v=calloc(1,sizeof(*v));assert(v);vv_yuy2_layout_t l={1,2,3,4,5,6};
 assert(!vv_mpeg_yuy2_layout(v,true,&l)&&!l.bytes);
 v->format=VV_FORMAT_MPEG1;v->width=1921;v->height=1080;
 assert(!vv_mpeg_yuy2_layout(v,true,&l)&&!l.bytes);
 free(v);
 puts("PASS MPEG YUY2: 14 compact/POT layouts, independent plane strides, odd edge replication, exact bytes, stale/invalid input and no RGB allocation");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-yuy2-') as tmp:
    c=Path(tmp)/'test.c';out=Path(tmp)/'test';c.write_text(code)
    for bits in ([],['-m32']):
        subprocess.run(['gcc',*bits,'-O1','-g','-ffunction-sections','-fdata-sections','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-I'+str(root),'-idirafter',str(root/'sdk/include'),str(c),'-Wl,--gc-sections','-o',str(out)],check=True)
        subprocess.run([str(out)],check=True)
    if shutil.which('ffmpeg'):
        movie=Path(tmp)/'test.mpg'
        subprocess.run(['ffmpeg','-v','error','-f','lavfi','-i','testsrc2=size=320x240:rate=25','-frames:v','6','-c:v','mpeg1video','-f','mpeg',str(movie)],check=True)
        c.write_text(r'''
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define TYPES_H
#define PL_MPEG_IMPLEMENTATION
#include "libs/native/media/mpeg.c"
void vv_memcpy(void *d,const void *s,uint32_t n){memcpy(d,s,n);}
int main(int argc,char **argv){
 assert(argc==2);
 plm_t *decoder=plm_create_with_filename(argv[1]);assert(decoder);
 plm_set_audio_enabled(decoder,0);
 vv_video_t *v=calloc(1,sizeof(*v));assert(v);
 v->format=VV_FORMAT_MPEG1;v->width=320;v->height=240;
 vv_yuy2_layout_t l;assert(vv_mpeg_yuy2_layout(v,true,&l));
 uint8_t *out=malloc(l.bytes);assert(out);
 for(unsigned n=0;n<3;n++){
  plm_frame_t *f=plm_decode_video(decoder);assert(f);
  v->frame_prepared=true;v->prepared_frame=n;v->mpeg.decoded_index=n;
  v->mpeg.decoded_valid=true;v->mpeg.decoded_frame=f;
  assert(vv_mpeg_pack_yuy2(v,true,out,l.bytes));
  for(unsigned y=0;y<240;y++)for(unsigned x=0;x<320;x+=2){
   const uint8_t *p=out+y*l.pitch+x*2;
   assert(p[0]==f->y.data[y*f->y.width+x]&&p[2]==f->y.data[y*f->y.width+x+1]);
   assert(p[1]==f->cb.data[(y/2)*f->cb.width+x/2]&&p[3]==f->cr.data[(y/2)*f->cr.width+x/2]);
  }
  assert(!v->frame_image.pixels);
 }
 free(out);free(v);plm_destroy(decoder);
 puts("PASS real MPEG-1 320x240: three decoded frames packed directly from decoder planes");
}
''')
        subprocess.run(['gcc','-m32','-O1','-g','-ffunction-sections','-fdata-sections','-fsanitize=address','-no-pie','-I'+str(root),'-idirafter',str(root/'sdk/include'),str(c),'-Wl,--gc-sections','-o',str(out)],check=True)
        subprocess.run([str(out),str(movie)],check=True)
    else:
        print('SKIP real MPEG fixture: ffmpeg not installed')
