/* SPDX-License-Identifier: GPL-3.0-or-later
 * Fixed-function adaptation of the glmark2 jellyfish vertex animation.
 * Original scene: Copyright (C) 2012 Linaro Limited.
 * Aleksandar Rodic: original model, shaders and WebGL implementation;
 * Jesse Barker: glmark2 port. See the packaged GLMARK2-COPYING notice.
 * The existing model/texture are loaded unchanged; no assets are embedded.
 */
#ifndef BLES_SS_JELLY_MESH_H
#define BLES_SS_JELLY_MESH_H

#define SS_JELLY_MAX_VERTICES 4096U
#define SS_JELLY_MAX_INDICES 18000U
typedef struct {
    float position[3], normal[3], weight[3], uv[2], phase[4];
} ss_jelly_vertex_t;
typedef struct {
    ss_jelly_vertex_t *vertices;
    uint16_t *indices;
    uint32_t vertex_count, index_count;
} ss_jelly_mesh_t;

static void ss_jelly_mesh_free(ss_jelly_mesh_t *mesh) {
    if (mesh->vertices) bk_sys_free(mesh->vertices);
    if (mesh->indices) bk_sys_free(mesh->indices);
    mesh->vertices=NULL;mesh->indices=NULL;
    mesh->vertex_count=mesh->index_count=0U;
}

static int ss_jelly_record(const char *line,const char *end,const char **value) {
    if (line==end) return -1;
    if (*line=='i' && line+1<end && line[1]==' ') {*value=line+2;return 4;}
    if (*line!='v' || line+1>=end) return -1;
    if (line[1]==' ') {*value=line+2;return 0;}
    if (line+2>=end || line[2]!=' ') return -1;
    *value=line+3;
    return line[1]=='n'?1:line[1]=='c'?2:line[1]=='t'?3:-1;
}

/* Bounded decimal/exponent reader: the JOBJ contains tiny scientific values.
 * Never call atof on the unterminated buffer returned by read_all. */
static bool ss_jelly_float(const char **cursor,const char *end,float *result) {
    const char *p=*cursor;
    while(p<end && (*p==' ' || *p=='\t'))p++;
    bool negative=p<end && *p=='-';
    if(p<end && (*p=='-' || *p=='+'))p++;
    bool digit=false;double value=0.0,place=0.1;
    while(p<end && *p>='0' && *p<='9') {
        digit=true;value=value*10.0+(*p++-'0');
        if(value>1000000.0)return false;
    }
    if(p<end && *p=='.') {
        p++;
        while(p<end && *p>='0' && *p<='9') {
            digit=true;value+=(*p++-'0')*place;place*=0.1;
        }
    }
    if(!digit)return false;
    if(p<end && (*p=='e' || *p=='E')) {
        p++;bool neg=p<end && *p=='-';unsigned exponent=0;
        if(p<end && (*p=='+' || *p=='-'))p++;
        if(p==end || *p<'0' || *p>'9')return false;
        while(p<end && *p>='0' && *p<='9') {
            exponent=exponent*10U+(*p++-'0');if(exponent>30U)return false;
        }
        while(exponent--)value*=neg?0.1:10.0;
    }
    if(p<end && *p!=' ' && *p!='\t' && *p!='\r')return false;
    if(negative)value=-value;
    if(!(value>=-1024.0 && value<=1024.0))return false;
    *result=(float)value;*cursor=p;return true;
}

static bool ss_jelly_mesh_parse(ss_jelly_mesh_t *mesh,const char *data,uint32_t length) {
    uint32_t count[5]={0},used[5]={0};
    if(!mesh || !data || !length || length>1024U*1024U)return false;
    mesh->vertices=NULL;mesh->indices=NULL;mesh->vertex_count=mesh->index_count=0;
    const char *limit=data+length;
    for(const char *p=data;p<limit;) {
        const char *end=p;while(end<limit && *end!='\n')end++;
        const char *value;int kind=ss_jelly_record(p,end,&value);
        if(kind>=0 && ++count[kind]>(kind==4?SS_JELLY_MAX_INDICES:SS_JELLY_MAX_VERTICES))return false;
        p=end<limit?end+1:limit;
    }
    if(!count[0] || count[0]!=count[1] || count[0]!=count[2] || count[0]!=count[3] ||
       !count[4] || count[4]%3U)return false;
    mesh->vertices=bk_sys_alloc_zero(count[0]*sizeof(*mesh->vertices));
    mesh->indices=bk_sys_alloc_zero(count[4]*sizeof(*mesh->indices));
    if(!mesh->vertices || !mesh->indices)goto fail;
    for(const char *p=data;p<limit;) {
        const char *end=p;while(end<limit && *end!='\n')end++;
        const char *value;int kind=ss_jelly_record(p,end,&value);
        if(kind==4) {
            uint32_t index=0;bool any=false;
            while(value<end && *value>='0' && *value<='9') {
                any=true;index=index*10U+(*value++-'0');if(index>=count[0])goto fail;
            }
            if(!any)goto fail;
            while(value<end && (*value==' ' || *value=='\t' || *value=='\r'))value++;
            if(value!=end)goto fail;
            mesh->indices[used[4]++]=(uint16_t)index;
        } else if(kind>=0) {
            float vector[3];
            for(unsigned i=0;i<3;i++)if(!ss_jelly_float(&value,end,&vector[i]))goto fail;
            while(value<end && (*value==' ' || *value=='\t' || *value=='\r'))value++;
            if(value!=end)goto fail;
            ss_jelly_vertex_t *v=&mesh->vertices[used[kind]++];
            for(unsigned i=0;i<3;i++) {
                if(kind==0)v->position[i]=vector[i];
                if(kind==1)v->normal[i]=vector[i];
                if(kind==2)v->weight[i]=vector[i];
                if(kind==3 && i<2)v->uv[i]=vector[i];
            }
        }
        p=end<limit?end+1:limit;
    }
    mesh->vertex_count=count[0];mesh->index_count=count[4];
    for(unsigned i=0;i<mesh->vertex_count;i++) {
        ss_jelly_vertex_t *v=&mesh->vertices[i];float y=v->position[1];
        float offset=(-y-0.8f)/10.0f;
        if(offset<0)offset=0;
        if(offset>1)offset=1;
        offset=offset*offset*(3.0f-2.0f*offset);
        for(unsigned axis=0;axis<3;axis++)v->weight[axis]*=(1.0f-offset)/12.0f;
        v->phase[0]=sin(y*0.5f);v->phase[1]=cos(y*0.5f);
        v->phase[2]=sin(y*2.0f);v->phase[3]=cos(y*2.0f);
    }
    return true;
fail:
    ss_jelly_mesh_free(mesh);return false;
}

static void ss_jelly_deform(const ss_jelly_mesh_t *mesh,float time,float *positions,uint8_t *colors) {
    float s1=sin(time),c1=cos(time),s2=sin(time*2.0f),c2=cos(time*2.0f);
    for(unsigned i=0;i<mesh->vertex_count;i++) {
        const ss_jelly_vertex_t *v=&mesh->vertices[i];
        float wave=s1*v->phase[1]+c1*v->phase[0]+1.5f*(s2*v->phase[3]+c2*v->phase[2]);
        for(unsigned axis=0;axis<3;axis++)positions[i*3U+axis]=v->position[axis]+v->weight[axis]*wave;
        /* Fixed-function lighting approximates the shader's ambient/fresnel.
         * Original alpha texture and geometry remain unchanged. */
        float facing=v->normal[2];if(facing<0)facing=-facing;
        if(facing>1)facing=1;
        unsigned light=(unsigned)(150.0f+(1.0f-facing)*90.0f);
        colors[i*4U]=light;colors[i*4U+1]=light;
        colors[i*4U+2]=255;colors[i*4U+3]=(uint8_t)(150.0f+(1.0f-facing)*80.0f);
    }
}
#endif
