#!/usr/bin/env python3
"""Check original Jelly mesh parsing, shader-equivalent CPU motion and routing."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
model = ROOT/'build/native-gallium/package/SYSTEM/SHARE/GLMARK2/models/jellyfish.jobj'
fixed = (ROOT/'system/screensavers/ss_jelly_fixed.h').read_text()
start = fixed.index('static bool ss_jelly_use_native(')
routing = fixed[start:fixed.index('\n}',start)+2]
code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#define bk_sys_alloc_zero(n) calloc(1,n)
#define bk_sys_free(p) free(p)
#include "system/screensavers/ss_jelly_mesh.h"
typedef int gfx_mode_t;
#define GFX_MODE_VIRTIO_GPU 5
#define GFX3D_CAP_SCALE (1U<<7)
#define GFX3D_CAP_TRANSFORM (1U<<8)
#define GFX3D_CAP_WINDOW_SURFACES (1U<<9)
''' + routing + r'''
static float original_positions[4096][3],original_colors[4096][3];
static float original(unsigned index,unsigned axis,float time) {
    float y=original_positions[index][1],offset=fmaxf(0,-y-0.8f)/10.0f;
    if(offset>1)offset=1;
    offset=offset*offset*(3-2*offset);
    /* Read raw attributes independently with libc and apply the original
       shader equation; do not reuse production's cached weights/phases. */
    return original_positions[index][axis]+original_colors[index][axis]/12.0f*
        sinf(time+y/2.0f)*(1-offset)+original_colors[index][axis]/8.0f*
        sinf(2*time+y/0.5f)*(1-offset);
}
int main(int argc,char **argv) {
    assert(argc==2);FILE *file=fopen(argv[1],"rb");assert(file);
    fseek(file,0,SEEK_END);long length=ftell(file);rewind(file);
    char *data=malloc(length+1);assert(data&&fread(data,1,length,file)==(unsigned long)length);fclose(file);data[length]=0;
    unsigned position_count=0,color_count=0;
    for(char *line=data;*line;){
        if(line[0]=='v'&&line[1]==' ') {
            assert(position_count<4096);
            assert(sscanf(line+2,"%f %f %f",&original_positions[position_count][0],
                &original_positions[position_count][1],&original_positions[position_count][2])==3);
            position_count++;
        } else if(!strncmp(line,"vc ",3)) {
            assert(color_count<4096);
            assert(sscanf(line+3,"%f %f %f",&original_colors[color_count][0],
                &original_colors[color_count][1],&original_colors[color_count][2])==3);
            color_count++;
        }
        while(*line&&*line!='\n')line++;
        if(*line)line++;
    }
    assert(position_count==2808&&color_count==2808);
    ss_jelly_mesh_t mesh={0};assert(ss_jelly_mesh_parse(&mesh,data,length));
    assert(mesh.vertex_count==2808 && mesh.index_count==13200);
    float *positions=malloc(mesh.vertex_count*3*sizeof(float));
    uint8_t *colors=malloc(mesh.vertex_count*4);
    assert(positions&&colors);
    float maximum_error=0;
    const float times[]={0,0.033f,0.3f,1.25f,30,87.5f};
    for(unsigned t=0;t<sizeof(times)/sizeof(times[0]);t++){
        ss_jelly_deform(&mesh,times[t],positions,colors);
        for(unsigned v=0;v<mesh.vertex_count;v++)for(unsigned a=0;a<3;a++){
            float error=fabsf(positions[v*3+a]-original(v,a,times[t]));
            if(error>maximum_error)maximum_error=error;
            assert(error<0.00002f);
            assert(isfinite(positions[v*3+a]));
        }
    }
    float first=positions[150*3+1];ss_jelly_deform(&mesh,3.2f,positions,colors);
    bool changed=false;
    for(unsigned v=0;v<mesh.vertex_count;v++)changed|=fabsf(positions[v*3+1]-original(v,1,87.5f))>0.0001f;
    assert(changed);(void)first;
    free(positions);free(colors);free(data);ss_jelly_mesh_free(&mesh);
    const char *invalid[]={"", "v 1 2 3\n", "v nan 2 3\nvn 0 1 0\nvc 1 0 0\nvt 0 0 0\ni 0\ni 0\ni 0\n",
        "v 1e999 2 3\nvn 0 1 0\nvc 1 0 0\nvt 0 0 0\ni 0\ni 0\ni 0\n",
        "v 1 2 3\nvn 0 1 0\nvc 1 0 0\nvt 0 0 0\ni 0\ni 0\ni 1\n",
        "v 1 2 3\nvn 0 1 0\nvc 1 0 0\nvt 0 0 0\ni -1\ni 0\ni 0\n"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++)
        assert(!ss_jelly_mesh_parse(&mesh,invalid[i],strlen(invalid[i])));
    const char *valid="v 1e-8 2 3\r\nvn 0 1 0\r\nvc 1 0 0\r\nvt 0 0 0\r\ni 0\r\ni 0\r\ni 0";
    assert(ss_jelly_mesh_parse(&mesh,valid,strlen(valid)));ss_jelly_mesh_free(&mesh);
    uint32_t caps=GFX3D_CAP_SCALE|GFX3D_CAP_TRANSFORM|GFX3D_CAP_WINDOW_SURFACES;
    assert(ss_jelly_use_native(5,caps));
    assert(!ss_jelly_use_native(6,caps)); /* ATI cannot run the VirGL winsys. */
    assert(!ss_jelly_use_native(4,caps)); /* VMware fixed-function != VirGL. */
    for(unsigned bit=7;bit<=9;bit++)assert(!ss_jelly_use_native(5,caps&~(1U<<bit)));
    assert(!ss_jelly_use_native(3,0));
    printf("PASS: original 2808-vertex/4400-triangle mesh, bounded malformed input, shader deformation max_error=%.8f, VirGL/ATI/software routing\n",maximum_error);
}
'''
with tempfile.TemporaryDirectory(prefix='jelly-mesh-') as directory:
    directory=Path(directory)
    c,binary=directory/'test.c',directory/'test'
    c.write_text(code)
    subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-I'+str(ROOT),
                    '-fsanitize=address,undefined','-fno-pie','-no-pie',str(c),'-lm','-o',str(binary)],check=True)
    subprocess.run([str(binary),str(model)],check=True)
