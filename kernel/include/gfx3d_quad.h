#ifndef BK_GFX3D_QUAD_H
#define BK_GFX3D_QUAD_H
#include "gfx3d.h"

/* Common fixed-function UI geometry. Clip positions and UV together so a
 * partially covered glyph/image does not stretch its surviving texels. */
static inline bool gfx3d_ui_finite(float x) {
    return x>=-1.0e20f && x<=1.0e20f;
}
static inline bool gfx3d_ui_quad(const gfx3d_composite_t *op,
    uint32_t sw,uint32_t sh,uint32_t dw,uint32_t dh,
    gfx3d_vertex_t *vertices,uint32_t *count) {
    *count=0;
    if(!op || !sw || !sh || !dw || !dh || op->source.x<0 || op->source.y<0 ||
       op->source.w<=0 || op->source.h<=0 || op->clip.w<=0 || op->clip.h<=0 ||
       (uint64_t)(uint32_t)op->source.x+(uint32_t)op->source.w>sw ||
       (uint64_t)(uint32_t)op->source.y+(uint32_t)op->source.h>sh ||
       op->filter>GFX3D_FILTER_LINEAR)return false;
    const gfx3d_transform2d_t *m=&op->transform;
    if(!gfx3d_ui_finite(m->m00)||!gfx3d_ui_finite(m->m01)||
       !gfx3d_ui_finite(m->m10)||!gfx3d_ui_finite(m->m11)||
       !gfx3d_ui_finite(m->tx)||!gfx3d_ui_finite(m->ty))return false;
    int64_t right=(int64_t)op->clip.x+op->clip.w;
    int64_t bottom=(int64_t)op->clip.y+op->clip.h;
    float limits[4]={op->clip.x>0?(float)op->clip.x:0.0f,
        right<(int64_t)dw?(float)right:(float)dw,
        op->clip.y>0?(float)op->clip.y:0.0f,
        bottom<(int64_t)dh?(float)bottom:(float)dh};
    if(limits[0]>=limits[1] || limits[2]>=limits[3] || !op->opacity)return true;
    uint32_t tint=op->modulation_color?op->modulation_color:0xFFFFFFFFU;
    uint32_t alpha=(((tint>>24)*op->opacity)+127U)/255U;
    uint32_t color=alpha<<24;
    for(unsigned shift=0;shift<24;shift+=8) {
        uint32_t c=(tint>>shift)&255U;
        if(op->source_premultiplied)c=(c*alpha+127U)/255U;
        color|=c<<shift;
    }
    gfx3d_vertex_t a[12],b[12];
    const float px[4]={0,(float)op->source.w,(float)op->source.w,0};
    const float py[4]={0,0,(float)op->source.h,(float)op->source.h};
    for(unsigned i=0;i<4;i++) {
        float x=m->tx+m->m00*px[i]+m->m01*py[i];
        float y=m->ty+m->m10*px[i]+m->m11*py[i];
        if(!gfx3d_ui_finite(x)||!gfx3d_ui_finite(y))return false;
        a[i]=(gfx3d_vertex_t){x,y,0.5f,1.0f,color,
            ((float)op->source.x+px[i])/(float)sw,
            ((float)op->source.y+py[i])/(float)sh};
    }
    uint32_t n=4;
    for(unsigned edge=0;edge<4 && n;edge++) {
        uint32_t next=0;
        for(uint32_t i=0;i<n;i++) {
            gfx3d_vertex_t p=a[i],q=a[(i+1U)%n];
            float paxis=edge<2?p.x:p.y,qaxis=edge<2?q.x:q.y;
            bool pin=(edge&1U)?paxis<=limits[edge]:paxis>=limits[edge];
            bool qin=(edge&1U)?qaxis<=limits[edge]:qaxis>=limits[edge];
            if(pin)b[next++]=p;
            if(pin!=qin) {
                float t=(limits[edge]-paxis)/(qaxis-paxis);
                gfx3d_vertex_t v=p;
                v.x=p.x+(q.x-p.x)*t;v.y=p.y+(q.y-p.y)*t;
                v.u=p.u+(q.u-p.u)*t;v.v=p.v+(q.v-p.v)*t;
                if(edge<2)v.x=limits[edge];else v.y=limits[edge];
                b[next++]=v;
            }
            if(next>10U)return false;
        }
        n=next;for(uint32_t i=0;i<n;i++)a[i]=b[i];
    }
    if(n<3U)return true;
    for(uint32_t i=1;i+1U<n;i++) {
        vertices[(*count)++]=a[0];vertices[(*count)++]=a[i];vertices[(*count)++]=a[i+1U];
    }
    return true;
}
#endif
