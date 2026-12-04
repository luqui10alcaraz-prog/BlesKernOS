/*
 * Portions of texture state setup adapted from Mesa's i830 driver.
 * Copyright 2003 Tungsten Graphics, Inc., Cedar Park, Texas.
 * All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sub license, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice (including the
 * next paragraph) shall be included in all copies or substantial portions
 * of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT.
 * IN NO EVENT SHALL TUNGSTEN GRAPHICS AND/OR ITS SUPPLIERS BE LIABLE FOR
 * ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
/* Intel Gen2 fixed-function subset. Included in INTELGMA.DVR so 2D and 3D
 * share one ring and one owned GGTT arena. Packet definitions are from Mesa
 * i830 (MIT, notices in intel_i830_{regs,common}.h). One linear texture map
 * supports MODULATE, clamp/repeat and nearest/bilinear filtering. Texture
 * capabilities are gated separately by an off-screen pixel selftest.
 * See INTEL_GEN2_FLUID_2026-10-30.md for sources and remaining limitations. */
#include "intel_i830_regs.h"
#include "../../include/gfx3d_quad.h"
#define GMA3_BASE_CAPS (GFX3D_CAP_FIXED_FUNCTION|GFX3D_CAP_RENDER_TARGETS|\
    GFX3D_CAP_VERTEX_BUFFERS|GFX3D_CAP_PRESENT|GFX3D_CAP_TINYGL|\
    GFX3D_CAP_DEPTH_BUFFER|GFX3D_CAP_DEPTH_SURFACE_IO|GFX3D_CAP_DEPTH_FUNCS|\
    GFX3D_CAP_ALPHA_BLEND)
#define GMA3_TEXTURE_CAPS (GFX3D_CAP_TEXTURES|GFX3D_CAP_TEXTURE_REGION_UPLOAD|\
    GFX3D_CAP_ALPHA_TEST|GFX3D_CAP_SCALE|GFX3D_CAP_TRANSFORM|\
    GFX3D_CAP_WINDOW_SURFACES|GFX3D_CAP_GLYPH_ATLAS|GFX3D_CAP_SCANOUT_TARGET)
#define GMA3_CAPS (GMA3_BASE_CAPS|GMA3_TEXTURE_CAPS)
#define GMA3_FIRST_PAGE 18U /* 64-KiB ring + two scratch pages */
#define GMA3_PAGES (GMA_OWNED_MAX_BYTES/4096U)
static uint32_t gma3_page_limit(void) {
    uint32_t pages=g_gma.owned_bytes/4096U;
    return pages<=GMA3_PAGES && pages>=GMA3_FIRST_PAGE?pages:GMA3_FIRST_PAGE;
}
#define GMA3_BASE_FLAGS (GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE|GFX3D_DRAW_BLEND|\
    GFX3D_DRAW_CLEAR_COLOR|GFX3D_DRAW_CLEAR_DEPTH|GFX3D_DRAW_REVERSED_DEPTH|\
    GFX3D_DRAW_PREMULTIPLIED|GFX3D_DRAW_DEPTH_FUNC_VALID|GFX3D_DRAW_DEPTH_FUNC_MASK)
#define GMA3_FLAGS (GMA3_BASE_FLAGS|GFX3D_DRAW_TEXTURED|GFX3D_DRAW_LINEAR|\
    GFX3D_DRAW_REPEAT_U|GFX3D_DRAW_REPEAT_V|GFX3D_DRAW_ALPHA_TEST|\
    (7U<<GFX3D_DRAW_ALPHA_FUNC_SHIFT)|(255U<<GFX3D_DRAW_ALPHA_REF_SHIFT)|\
    GFX3D_DRAW_BLEND_ADDITIVE|GFX3D_DRAW_BLEND_MULTIPLY|GFX3D_DRAW_TEXTURE_DECAL|GFX3D_DRAW_MIPMAP_NEAREST)
typedef struct {
    uint32_t handle,offset,depth,pitch,zpitch,page,pages;
    uint16_t w,h,video_w,video_h;
    uint8_t mip_levels,yuv422; /* packed-video texture: 1=YUY2, 2=UYVY */
    uint16_t mip_uploaded;
    gfx3d_format_t format;
    bool render_target,scanout,blit_only,solid_texel;
    uint32_t texel_color;
    gfx_rect_t opaque; /* Proven physical alpha=255, excludes POT padding. */
} gma3_surface;
/* 128 records fit below the core's 256 owned-surface limit. The
 * arena stays at 8 MiB: descriptors do not reserve GPU pages. */
#define GMA3_SURFACE_MAX 128U
static gma3_surface gma3_surfaces[GMA3_SURFACE_MAX];
static uint32_t gma3_pages[GMA3_PAGES/32U];
/* Handles encode a 7-bit slot and a nonzero 24-bit generation. Preserve
 * generations across resets, retire exhausted slots instead of wrapping.
 * Keep the sign bit clear for consumers passing handles through int32_t. */
#define GMA3_SLOT_BITS 7U
#define GMA3_SLOT_MASK ((1U<<GMA3_SLOT_BITS)-1U)
#define GMA3_GENERATION_MAX 0xFFFFFFU
typedef char gma3_slot_count_check[GMA3_SURFACE_MAX==(1U<<GMA3_SLOT_BITS)?1:-1];
static uint32_t gma3_generations[GMA3_SURFACE_MAX];
static bool gma3_slot_available(unsigned i) {
    return !gma3_surfaces[i].handle && gma3_generations[i]<GMA3_GENERATION_MAX;
}
static uint32_t gma3_new_handle(unsigned i) {
    return (++gma3_generations[i]<<GMA3_SLOT_BITS)|i;
}
#ifndef INTEL_GMA_ASYNC_DRAW
#define INTEL_GMA_ASYNC_DRAW 0
#endif
static bool gma3_tested,gma3_ready,gma3_async_ready;
static bool gma3_texture_ready,gma3_testing_texture;
static uint32_t gma3_blend_caps;
static bool gma3_decal_ready;
/* Native mip allocation and sampling are admitted together by readback. */
static bool gma3_mip_ready;
#ifndef INTEL_GMA_VIDEO_TEST
#define INTEL_GMA_VIDEO_TEST 0
#endif
static bool gma3_video_ready;
static bool gma3_state_valid;
static uint32_t gma3_state_target,gma3_state_texture,gma3_state_flags;
static void gma3_invalidate_state(void) {gma3_state_valid=false;}
static bool gma3_contains(gfx_rect_t a,gfx_rect_t b) {
    return a.w>0 && a.h>0 && b.x>=a.x && b.y>=a.y &&
        (int64_t)b.x+b.w<=(int64_t)a.x+a.w && (int64_t)b.y+b.h<=(int64_t)a.y+a.h;
}
static void gma3_opaque_add(gma3_surface *s,gfx_rect_t r) {
    gfx_rect_t a=s->opaque;
    if(gma3_contains(a,r))return;
    if(a.w<=0 || gma3_contains(r,a)){s->opaque=r;return;}
    /* Preserve a rectangular proof; never include an uninitialized corner. */
    if(a.x==r.x && a.w==r.w && r.y<=a.y+a.h && a.y<=r.y+r.h) {
        int y=a.y<r.y?a.y:r.y,end=a.y+a.h>r.y+r.h?a.y+a.h:r.y+r.h;
        s->opaque=(gfx_rect_t){a.x,y,a.w,end-y};
    } else if(a.y==r.y && a.h==r.h && r.x<=a.x+a.w && a.x<=r.x+r.w) {
        int x=a.x<r.x?a.x:r.x,end=a.x+a.w>r.x+r.w?a.x+a.w:r.x+r.w;
        s->opaque=(gfx_rect_t){x,a.y,end-x,a.h};
    }
}
static void gma3_upload_pixels(gma3_surface *s,const uint32_t *p,uint32_t pitch,gfx_rect_t r) {
    /* Tight 2D rows can be transferred with one REP MOVSL-capable memcpy.
     * Do not copy padding or bypass exact alpha classification on 3D surfaces. */
    if(s->blit_only && !r.x && (uint32_t)r.w==pitch && s->pitch==pitch*4U) {
        kmemcpy((void *)(g_gma.aperture+s->offset+(uint32_t)r.y*s->pitch),p,
                (uint32_t)r.h*s->pitch);
        return;
    }
    s->solid_texel=false;
    bool opaque=true;
    for(int y=0;y<r.h;y++) {
        volatile uint32_t *dst=(void *)(g_gma.aperture+s->offset+(r.y+y)*s->pitch+r.x*4U);
        if(s->blit_only)kmemcpy((void *)dst,p+(uint32_t)y*pitch,(uint32_t)r.w*4U);
        else for(int x=0;x<r.w;x++) {
            /* Classify the exact word stored, without rereading a caller's
             * mutable upload buffer or reading uncached GGTT back on CPU. */
            uint32_t v=((const volatile uint32_t *)p)[(uint32_t)y*pitch+(uint32_t)x];
            dst[x]=v;if((v>>24)!=255U)opaque=false;
            if(s->w==1U && s->h==1U && !s->scanout) {
                s->solid_texel=true;s->texel_color=v;
            }
        }
    }
    if(!s->blit_only) {
        if(opaque)gma3_opaque_add(s,r);
        else s->opaque=(gfx_rect_t){0};
    }
}
static bool gma3_sync(void) {
    if(!g_gma.accel)return false;
    if(!g_gma.pending)return true;
    const uint32_t flush[2]={GMA_MI_FLUSH|1U,GMA_MI_NOOP};
    if(gma_emit(flush,2U) && gma_wait_idle()){g_gma.pending=false;return true;}
    gma_stop_accel("3D fence");gma3_ready=false;return false;
}
/* A nonzero fence is a conservative engine-wide completion token.
 * Queue an explicit render flush before returning so GFX's shared-ring
 * idle waits also cover GPU writes. NULL fence keeps synchronous semantics. */
static bool gma3_finish_submit(uint32_t *fence) {
    if(INTEL_GMA_ASYNC_DRAW && gma3_async_ready && fence && g_gma.pending) {
        const uint32_t flush[2]={GMA_MI_FLUSH|1U,GMA_MI_NOOP};
        if(!gma_emit(flush,2U)){gma_stop_accel("async render flush");gma3_ready=false;return false;}
        *fence=1U;return true;
    }
    return gma3_sync();
}
static gma3_surface *gma3_get(uint32_t handle) {
    if(!handle)return NULL;
    gma3_surface *s=&gma3_surfaces[handle&GMA3_SLOT_MASK];
    return s->handle==handle?s:NULL;
}
typedef struct {uint32_t slots,free_pages,largest,extents;} gma3_arena_stats;
static uint32_t gma3_reject_slots,gma3_reject_capacity,gma3_reject_fragmented,gma3_reject_oversize;
static gma3_arena_stats gma3_arena_snapshot(void) {
    gma3_arena_stats a={0};uint32_t run=0;
    for(unsigned i=0;i<GMA3_SURFACE_MAX;i++)if(gma3_surfaces[i].handle)a.slots++;
    for(uint32_t i=GMA3_FIRST_PAGE,limit=gma3_page_limit();i<limit;i++) {
        if(gma3_pages[i/32U]&(1U<<(i%32U))){run=0;continue;}
        if(!run)a.extents++;
        a.free_pages++;run++;if(run>a.largest)a.largest=run;
    }
    return a;
}
static void gma3_pressure(uint32_t pages,bool slots) {
    gma3_arena_stats a=gma3_arena_snapshot();
    const char *why;uint32_t *counter;
    if(pages>gma3_page_limit()-GMA3_FIRST_PAGE){why="oversize";counter=&gma3_reject_oversize;}
    else if(slots){why="slots";counter=&gma3_reject_slots;}
    else if(pages>a.free_pages){why="capacity";counter=&gma3_reject_capacity;}
    else {why="fragmentation";counter=&gma3_reject_fragmented;}
    if(*counter!=0xffffffffU)++*counter;
    /* Diagnostics only: log first and powers of two, not every frame. */
    if(INTEL_GMA_TRACE && !(*counter&(*counter-1U)))
        kprintf("[INTELGMA:ARENA] reject=%s count=%u request_pages=%u slots=%u/%u free_pages=%u largest=%u extents=%u\n",
            why,*counter,pages,a.slots,GMA3_SURFACE_MAX,a.free_pages,a.largest,a.extents);
}
/* Gen2 linear 2D mip tree: fixed pitch, stacked levels, even row count.
 * Layout based on Mesa 7.7.1 i915_tex_layout.c (i830M–GM915 path).
 * Keep dimensions logical; padding is storage only. */
static bool gma3_mip_layout(uint32_t w,uint32_t h,uint32_t levels,uint32_t level,
                            uint32_t *row,uint32_t *lw,uint32_t *lh,uint32_t *rows) {
    if(!w || !h || w>2048U || h>2048U || (w&(w-1U)) || (h&(h-1U)) ||
       !levels || levels>12U || level>=levels)return false;
    uint32_t at=0;
    for(uint32_t i=0;i<levels;i++) {
        if(i==level){*row=at;*lw=w;*lh=h;}
        at+=h<2U?2U:h;
        if(i+1U<levels && w==1U && h==1U)return false;
        if(w>1U)w/=2U;
        if(h>1U)h/=2U;
    }
    *rows=at;return true;
}
static bool gma3_allocate(const gfx3d_surface_desc_t *d,uint32_t *out,bool blit_only) {
    if(out)*out=0;
    if(out && d && (d->flags&GFX3D_SURFACE_SCANOUT)) {
        if(!gma3_texture_ready || !g_gma.accel || d->width!=g_gma.mode.width ||
           d->height!=g_gma.mode.height || g_gma.mode.bpp!=32U ||
           (d->format!=GFX3D_FORMAT_ARGB8888 && d->format!=GFX3D_FORMAT_XRGB8888) ||
           d->flags!=(GFX3D_SURFACE_SCANOUT|GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW))return false;
        for(unsigned i=0;i<GMA3_SURFACE_MAX;i++)if(gma3_slot_available(i)) {
            gma3_surfaces[i]=(gma3_surface){.handle=gma3_new_handle(i),.offset=g_gma.fb_offset,
                .pitch=g_gma.mode.pitch,.w=d->width,.h=d->height,.format=d->format,
                .render_target=true,.scanout=true};
            *out=gma3_surfaces[i].handle;return true;
        }
        gma3_pressure(0U,true);return false;
    }
    if(!out || !d || !g_gma.accel || !g_gma.owned_raw || g_gma.mode.bpp!=32U ||
       !d->width || !d->height || d->width>2048 || d->height>2048 ||
       (d->format!=GFX3D_FORMAT_XRGB8888 && d->format!=GFX3D_FORMAT_ARGB8888) ||
       (d->flags&~(GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_TEXTURE|
        GFX3D_SURFACE_DYNAMIC|GFX3D_SURFACE_WINDOW|GFX3D_SURFACE_TINYGL|GFX3D_SURFACE_DEPTH|GFX3D_SURFACE_MIP_LEVELS(16))))return false;
    /* Mesa/TinyGL request TEXTURE on their drawable even when it is only
     * rendered into and read back. Linear render targets do not require POT;
     * sampling still rejects NPOT in gma3_draw, before any submission. */
    if((d->flags&GFX3D_SURFACE_TEXTURE) &&
       !(d->flags&(GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW|GFX3D_SURFACE_TINYGL)) &&
       ((d->width&(d->width-1U)) || (d->height&(d->height-1U))))return false;
    bool render_target=!blit_only && (!(d->flags&GFX3D_SURFACE_TEXTURE) ||
        (d->flags&(GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW|GFX3D_SURFACE_TINYGL)));
    /* Vision window caches and composite targets use color only. Keep the
     * implicit Z16 allocation for legacy Mesa/TinyGL and generic targets.
     * A window that explicitly requests depth retains the usual Z16 path. */
    bool has_depth=render_target && (!(d->flags&GFX3D_SURFACE_WINDOW) ||
        (d->flags&(GFX3D_SURFACE_DEPTH|GFX3D_SURFACE_TINYGL)));
    if((d->flags&GFX3D_SURFACE_DEPTH) && !has_depth)return false;
    uint32_t levels=((d->flags>>8U)&15U)+1U,rows=d->height;
    if(levels>1U) {
        uint32_t row,lw,lh;
        if(!gma3_mip_ready || blit_only || render_target || (d->flags&~(GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC|GFX3D_SURFACE_MIP_LEVELS(16))) ||
           !(d->flags&GFX3D_SURFACE_TEXTURE) || !gma3_mip_layout(d->width,d->height,levels,0,&row,&lw,&lh,&rows))return false;
    }
    unsigned slot=0;
    while(slot<GMA3_SURFACE_MAX && !gma3_slot_available(slot))slot++;
    gma3_surface *s=slot<GMA3_SURFACE_MAX?&gma3_surfaces[slot]:NULL;
    uint32_t pitch=ALIGN_UP((uint32_t)d->width*4U,64U);
    uint32_t zpitch=has_depth?ALIGN_UP((uint32_t)d->width*2U,64U):0U;
    uint32_t color=ALIGN_UP(pitch*rows,4096U);
    uint32_t size=color+(has_depth?ALIGN_UP(zpitch*d->height,4096U):0U),pages=size/4096U;
    if(pages>gma3_page_limit()-GMA3_FIRST_PAGE){gma3_pressure(pages,false);return false;}
    if(!s) {
        if(!blit_only && gma2_reclaim_staging())return gma3_allocate(d,out,blit_only);
        gma3_pressure(pages,true);return false;
    }
    uint32_t limit=gma3_page_limit(),first=0,run=0,best=limit+1U;
    /* Best fitting free run preserves larger extents for render targets. */
    for(uint32_t i=GMA3_FIRST_PAGE;i<=limit;i++) {
        if(i<limit && !(gma3_pages[i/32U]&(1U<<(i%32U)))){run++;continue;}
        if(run>=pages && run<best){best=run;first=i-run;}
        run=0;
    }
    if(best==limit+1U) {
        /* Presentation is a disposable cache. A new Mesa drawable/texture
         * takes priority; subsequent 2D frames can use the CPU fallback. */
        if(!blit_only && gma2_reclaim_staging())return gma3_allocate(d,out,blit_only);
        gma3_pressure(pages,false);return false;
    }
    for(uint32_t i=first;i<first+pages;i++)gma3_pages[i/32U]|=1U<<(i%32U);
    *s=(gma3_surface){.handle=gma3_new_handle(slot),.offset=g_gma.owned_offset+first*4096U,
        .pitch=pitch,.zpitch=zpitch,.page=first,.pages=pages,.w=d->width,.h=d->height,
        .format=d->format,.render_target=render_target,.blit_only=blit_only,.mip_levels=(uint8_t)levels};
    s->depth=has_depth?s->offset+color:0U;
    /* Clear every allocated byte, including padding, without CPU writes to
     * uncached GGTT. Page-sized rows fit the blitter independently of pitch. */
    bool initialized=gma_color_blt(s->offset,4096U,0,0,1024,(int)pages,0U);
    if(!initialized)gma_stop_accel("3D allocation clear");
    if(!initialized || !gma3_sync()) {
        for(uint32_t i=first;i<first+pages;i++)gma3_pages[i/32U]&=~(1U<<(i%32U));
        kmemset(s,0,sizeof(*s));return false;
    }
    *out=s->handle;return true;
}
static bool gma3_video_create(uint32_t width,uint32_t height,uint8_t format,uint32_t *out);
static bool gma3_create(const gfx3d_surface_desc_t *d,uint32_t *out) {
    if(d && (d->format==GFX3D_FORMAT_YUY2 || d->format==GFX3D_FORMAT_UYVY)) {
        if(out)*out=0;
        if(!out || !d->width || !d->height || d->width>2048U || d->height>2048U ||
           d->flags!=(GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC))return false;
        uint32_t w=2,h=1;
        while(w<d->width)w*=2U;
        while(h<d->height)h*=2U;
        if(!gma3_video_create(w,h,d->format==GFX3D_FORMAT_YUY2?1U:2U,out))return false;
        gma3_surface *s=gma3_get(*out);s->video_w=d->width;s->video_h=d->height;return true;
    }
    return gma3_allocate(d,out,false);
}
static bool gma3_destroy(uint32_t h) {
    gma3_surface *s=gma3_get(h);if(!s || !gma3_sync())return false;
    for(uint32_t i=s->page;i<s->page+s->pages;i++)gma3_pages[i/32U]&=~(1U<<(i%32U));
    kmemset(s,0,sizeof(*s));return true;
}
static bool gma3_rect(gma3_surface *s,const gfx_rect_t *r,gfx_rect_t *out) {
    if(!s || s->yuv422 || !out)return false;
    *out=r?*r:(gfx_rect_t){0,0,s->w,s->h};
    return out->x>=0 && out->y>=0 && out->w>0 && out->h>0 &&
        (uint32_t)out->x+(uint32_t)out->w<=s->w &&
        (uint32_t)out->y+(uint32_t)out->h<=s->h;
}
static bool gma3_transfer(uint32_t h,uint32_t *pixels,uint32_t pitch,
                           const gfx_rect_t *rect,bool upload) {
    gma3_surface *s=gma3_get(h);gfx_rect_t r;
    if(!pixels || !gma3_rect(s,rect,&r) || pitch<(uint32_t)r.x+(uint32_t)r.w ||
       (uint64_t)(r.y+r.h-1)*pitch+(uint32_t)r.x+(uint32_t)r.w>0x3FFFFFFFU ||
       !gma3_sync())return false;
    if(upload) {
        gma3_upload_pixels(s,pixels+(uint32_t)r.y*pitch+(uint32_t)r.x,pitch,r);return true;
    }
    for(int y=r.y;y<r.y+r.h;y++) {
        void *gpu=(void *)(g_gma.aperture+s->offset+y*s->pitch+r.x*4U);
        uint32_t *cpu=pixels+(uint32_t)y*pitch+(uint32_t)r.x;
        kmemcpy(cpu,gpu,(uint32_t)r.w*4U);
    }
    return true;
}
static bool gma3_upload(uint32_t h,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r) {
    return gma3_transfer(h,(uint32_t *)p,pitch,r,true);
}
static bool gma3_upload_region(uint32_t h,const uint32_t *p,uint32_t pitch,
                                uint32_t x,uint32_t y,uint32_t w,uint32_t height) {
    gma3_surface *s=gma3_get(h);
    if(!s || s->yuv422 || !p || !w || !height || x>=s->w || y>=s->h ||
       w>s->w-x || height>s->h-y || pitch<w ||
       (uint64_t)(height-1U)*pitch+w>0x3FFFFFFFU || !gma3_sync())return false;
    gma3_upload_pixels(s,p,pitch,(gfx_rect_t){(int)x,(int)y,(int)w,(int)height});
    return true;
}
static bool gma3_upload_mip(uint32_t h,uint32_t level,const uint32_t *p,uint32_t pitch) {
    gma3_surface *s=gma3_get(h);
    uint32_t row,w,height,rows;
    if(!gma3_mip_ready || !s || !p || s->scanout || s->blit_only || s->render_target ||
       s->mip_levels<2U || !gma3_mip_layout(s->w,s->h,s->mip_levels,level,&row,&w,&height,&rows) ||
       pitch<w || (uint64_t)(height-1U)*pitch+w>0x3FFFFFFFU ||
       (uint64_t)rows*s->pitch>(uint64_t)s->pages*4096U || !gma3_sync())return false;
    if(!level)gma3_upload_pixels(s,p,pitch,(gfx_rect_t){0,0,(int)w,(int)height});
    else for(uint32_t y=0;y<height;y++)
        kmemcpy((void *)(g_gma.aperture+s->offset+(row+y)*s->pitch),p+y*pitch,w*4U);
    s->mip_uploaded|=(uint16_t)(1U<<level);
    gma3_invalidate_state();
    return true;
}
static bool gma3_download(uint32_t h,uint32_t *p,uint32_t pitch,const gfx_rect_t *r) {
    return gma3_transfer(h,p,pitch,r,false);
}
/* Packed texture stores one pair of 16-bit texels per 32-bit allocation
 * unit. Logical sampling width is twice the storage width. */
static bool gma3_video_create(uint32_t width,uint32_t height,uint8_t format,uint32_t *out) {
    if(out)*out=0;
    if(!out || !gma3_video_ready || width<2U || width>2048U || !height || height>2048U ||
       (width&(width-1U)) || (height&(height-1U)) || (format!=1U && format!=2U))return false;
    gfx3d_surface_desc_t d={(uint16_t)(width/2U),(uint16_t)height,GFX3D_FORMAT_ARGB8888,
        GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC};
    if(!gma3_create(&d,out))return false;
    gma3_surface *s=gma3_get(*out);s->yuv422=format;s->video_w=width;s->video_h=height;return true;
}
static bool gma3_video_upload(uint32_t h,const void *data,uint32_t pitch) {
    gma3_surface *s=gma3_get(h);
    if(!gma3_video_ready || !s || !s->yuv422 || !data || pitch<(uint32_t)s->w*4U ||
       (uint64_t)(s->h-1U)*pitch+s->w*4U>0x7fffffffU || !gma3_sync())return false;
    uint32_t row_bytes=(uint32_t)s->w*4U;
    /* The media packer produces tightly packed POT rows. For matching
     * aperture pitch the existing aligned memcpy can transfer the whole
     * frame, without per-row overhead or touching unvalidated padding. */
    if(pitch==row_bytes && s->pitch==row_bytes)
        kmemcpy((void *)(g_gma.aperture+s->offset),data,row_bytes*s->h);
    else for(uint32_t y=0;y<s->h;y++)
        kmemcpy((void *)(g_gma.aperture+s->offset+y*s->pitch),
                (const uint8_t *)data+y*pitch,row_bytes);
    s->mip_uploaded=1U;gma3_invalidate_state();return true;
}
static bool gma3_video_upload_bounded(uint32_t h,const void *data,uint32_t pitch,uint32_t capacity) {
    gma3_surface *s=gma3_get(h);
    if(!s || !s->yuv422 || (uint64_t)(s->h-1U)*pitch+s->w*4U>capacity)return false;
    return gma3_video_upload(h,data,pitch);
}
static bool gma3_depth(uint32_t h,uint16_t *pixels,uint32_t pitch,
                       const gfx_rect_t *rect,bool upload) {
    gma3_surface *s=gma3_get(h);gfx_rect_t r;
    /* Public ABI depth pitch is a count of uint16_t pixels. */
    if(!pixels || !s || !s->render_target || !s->depth || !gma3_rect(s,rect,&r) ||
       pitch<(uint32_t)r.x+(uint32_t)r.w ||
       (uint64_t)(r.y+r.h-1)*pitch+(uint32_t)r.x+(uint32_t)r.w>0x7FFFFFFFU ||
       !gma3_sync())return false;
    for(int y=r.y;y<r.y+r.h;y++) {
        void *gpu=(void *)(g_gma.aperture+s->depth+y*s->zpitch+r.x*2U);
        uint16_t *cpu=pixels+(uint32_t)y*pitch+(uint32_t)r.x;
        if(upload)kmemcpy(gpu,cpu,(uint32_t)r.w*2U);
        else kmemcpy(cpu,gpu,(uint32_t)r.w*2U);
    }
    return true;
}
static bool gma3_depth_upload(uint32_t h,const uint16_t *p,uint32_t pitch,const gfx_rect_t *r) {
    return gma3_depth(h,(uint16_t *)p,pitch,r,true);
}
static bool gma3_depth_download(uint32_t h,uint16_t *p,uint32_t pitch,const gfx_rect_t *r) {
    return gma3_depth(h,p,pitch,r,false);
}
static bool gma3_clear(uint32_t h,uint32_t color,uint32_t *f) {
    if(f)*f=0;
    gma3_surface *s=gma3_get(h);
    if(!s || s->yuv422 || !g_gma.accel)return false;
    if(!gma_color_blt(s->offset,s->pitch,0,0,s->w,s->h,color)) {
        gma_stop_accel("surface clear");return false;
    }
    if(!gma3_finish_submit(f))return false;
    s->opaque=(color>>24)==255U?(gfx_rect_t){0,0,s->w,s->h}:(gfx_rect_t){0};
    s->solid_texel=s->w==1U && s->h==1U && !s->scanout;s->texel_color=color;
    return true;
}
static bool gma3_begin(uint32_t h,uint32_t color,float depth,uint32_t flags) {
    gma3_surface *s=gma3_get(h);
    if(!s || !s->render_target || (flags&~GMA3_FLAGS) ||
       !(depth>=0.0f && depth<=1.0f) || !g_gma.accel)return false;
    if(!s->depth && (flags&(GFX3D_DRAW_CLEAR_DEPTH|GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE)))return false;
    if((flags&GFX3D_DRAW_CLEAR_COLOR) &&
       !gma_color_blt(s->offset,s->pitch,0,0,s->w,s->h,color)) {
        gma_stop_accel("3D color clear");return false;
    }
    if(flags&GFX3D_DRAW_CLEAR_DEPTH) {
        uint16_t z=(uint16_t)(depth*65535.0f+0.5f);
        /* Explicit 16-bit destination: scanout and color targets are 32-bit. */
        uint32_t c[8]={GMA_XY_COLOR_BLT,(1U<<24)|GMA_ROP_COPY|s->zpitch,
            0,((uint32_t)s->h<<16)|s->w,s->depth,(uint32_t)z|((uint32_t)z<<16),
            GMA_MI_FLUSH,GMA_MI_NOOP};
        if(!gma_emit(c,8U)) {
            gma_stop_accel("3D depth clear");return false;
        }
    }
    if(flags&GFX3D_DRAW_CLEAR_COLOR) {
        s->opaque=(color>>24)==255U?(gfx_rect_t){0,0,s->w,s->h}:(gfx_rect_t){0};
        s->solid_texel=s->w==1U && s->h==1U && !s->scanout;s->texel_color=color;
    }
    return gma3_sync();
}
/* A BLT or reset invalidates the state cache. The shared engine mutex covers
 * validation, state selection, submission and completion. */
static uint32_t gma3_state_multi(uint32_t *c,gma3_surface *s,gma3_surface *texture,uint32_t flags,
                                 gma3_surface *second,uint32_t flags2) {
    uint32_t n=0;
#define G3(v) c[n++]=(v)
    G3(GMA_MI_FLUSH|1U);
    G3(_3DSTATE_DFLT_DIFFUSE_CMD);G3(0);G3(_3DSTATE_DFLT_SPEC_CMD);G3(0);
    G3(_3DSTATE_DFLT_Z_CMD);G3(0);
    G3(_3DSTATE_VERTEX_TRANS_CMD);G3(DISABLE_VIEWPORT_TRANSFORM|DISABLE_PERSP_DIVIDE);
    G3(_3DSTATE_W_STATE_CMD);G3(MAGIC_W_STATE_DWORD1);G3(0x3F800000U);
    G3(_3DSTATE_VFT0_CMD|VFT0_DIFFUSE|
        (texture?(VFT0_XYZW|VFT0_TEX_COUNT(second?2:1)):VFT0_XYZ));
    G3(_3DSTATE_VFT1_CMD|VFT1_TEX0_FMT(0));
    G3(_3DSTATE_ENABLES_1_CMD|DISABLE_LOGIC_OP|DISABLE_STENCIL_TEST|
        DISABLE_DEPTH_BIAS|DISABLE_SPEC_ADD|DISABLE_FOG|
        ((flags&GFX3D_DRAW_ALPHA_TEST)?ENABLE_ALPHA_TEST:DISABLE_ALPHA_TEST)|
        ((flags&GFX3D_DRAW_BLEND)?ENABLE_COLOR_BLEND:DISABLE_COLOR_BLEND)|
        ((flags&GFX3D_DRAW_DEPTH_TEST)?ENABLE_DEPTH_TEST:DISABLE_DEPTH_TEST));
    G3(_3DSTATE_ENABLES_2_CMD|DISABLE_STENCIL_WRITE|
        (texture?ENABLE_TEX_CACHE:DISABLE_TEX_CACHE)|
        DISABLE_DITHER|ENABLE_COLOR_MASK|ENABLE_COLOR_WRITE|
        ((flags&GFX3D_DRAW_DEPTH_WRITE)?ENABLE_DEPTH_WRITE:DISABLE_DEPTH_WRITE));
    /* Mesa i830/intel_context.h: ZERO=1, ONE=2, SRC_COLR=3,
     * SRC_ALPHA=5, INV_SRC_ALPHA=6. Keep alpha blending coupled to RGB. */
    uint32_t sf=(flags&GFX3D_DRAW_PREMULTIPLIED)?2U:5U,df=6U;
    if(flags&GFX3D_DRAW_BLEND_ADDITIVE)df=2U;
    if(flags&GFX3D_DRAW_BLEND_MULTIPLY){sf=1U;df=3U;}
    G3(_3DSTATE_MODES_1_CMD|ENABLE_COLR_BLND_FUNC|ENABLE_SRC_BLND_FACTOR|
        SRC_BLND_FACT(sf)|ENABLE_DST_BLND_FACTOR|DST_BLND_FACT(df));
    static const uint8_t compare[]={1,2,3,4,5,6,7,0};
    G3(_3DSTATE_MODES_2_CMD|ENABLE_ALPHA_TEST_FUNC|ENABLE_ALPHA_REF_VALUE|
        ALPHA_TEST_FUNC(compare[(flags>>GFX3D_DRAW_ALPHA_FUNC_SHIFT)&7U])|
        ALPHA_REF_VALUE((flags>>GFX3D_DRAW_ALPHA_REF_SHIFT)&255U));
    G3(_3DSTATE_MODES_3_CMD|ENABLE_DEPTH_TEST_FUNC|
        DEPTH_TEST_FUNC(compare[gfx3d_draw_depth_func(flags)])|
        ENABLE_ALPHA_SHADE_MODE|ENABLE_FOG_SHADE_MODE|ENABLE_SPEC_SHADE_MODE|
        ENABLE_COLOR_SHADE_MODE|ENABLE_CULL_MODE|CULLMODE_NONE);
    G3(_3DSTATE_MODES_4_CMD|ENABLE_LOGIC_OP_FUNC|LOGIC_OP_FUNC(LOGICOP_COPY));
    G3(_3DSTATE_MODES_5_CMD|FLUSH_RENDER_CACHE|FLUSH_TEXTURE_CACHE|
        ENABLE_SPRITE_POINT_TEX|SPRITE_POINT_TEX_OFF);
    G3(_3DSTATE_INDPT_ALPHA_BLEND_CMD|DISABLE_INDPT_ALPHA_BLEND|ENABLE_ALPHA_BLENDFUNC);
    G3(_3DSTATE_STIPPLE);G3(0);
    bool decal=texture && (flags&GFX3D_DRAW_TEXTURE_DECAL);
    bool video=texture && texture->yuv422;
    bool decal_rgb=decal && texture->format==GFX3D_FORMAT_XRGB8888;
    G3(_3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_COLOR|ENABLE_TEXOUTPUT_WRT_SEL|
        DISABLE_TEX_CNTRL_STAGE|TEXOP_MODIFY_PARMS|(second?0U:TEXOP_LAST_STAGE)|
        ((decal_rgb || video)?TEXBLENDOP_ARG1:decal?TEXBLENDOP_BLEND:texture?TEXBLENDOP_MODULATE:TEXBLENDOP_ARG1));
    G3(_3DSTATE_MAP_BLEND_OP_CMD(0)|TEXPIPE_ALPHA|ENABLE_TEXOUTPUT_WRT_SEL|
        TEXOP_MODIFY_PARMS|((texture && !decal && !video)?TEXBLENDOP_MODULATE:TEXBLENDOP_ARG1));
    G3(_3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_COLOR|TEXBLEND_ARG1|
        TEXBLENDARG_MODIFY_PARMS|((decal || video)?TEXBLENDARG_TEXEL0:TEXBLENDARG_DIFFUSE));
    G3(_3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_ALPHA|TEXBLEND_ARG1|
        TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_DIFFUSE);
    if(texture) {
        G3(_3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_COLOR|TEXBLEND_ARG2|
            TEXBLENDARG_MODIFY_PARMS|(decal?TEXBLENDARG_DIFFUSE:TEXBLENDARG_TEXEL0));
        if(decal && !decal_rgb)
            G3(_3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_COLOR|TEXBLEND_ARG0|
                TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_TEXEL0|TEXBLENDARG_REPLICATE_ALPHA);
        G3(_3DSTATE_MAP_BLEND_ARG_CMD(0)|TEXPIPE_ALPHA|TEXBLEND_ARG2|
            TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_TEXEL0);
        G3(_3DSTATE_LOAD_STATE_IMMEDIATE_2|LOAD_TEXTURE_MAP0|4U);
        G3(texture->offset);
        uint32_t width=video?(uint32_t)texture->w*2U:texture->w;
        uint32_t fmt=video?(MAPSURF_422|TM0S1_COLORSPACE_CONVERSION|
            (texture->yuv422==1U?MT_422_YCRCB_NORMAL:MT_422_YCRCB_SWAPY)):
            (MAPSURF_32BIT|(texture->format==GFX3D_FORMAT_XRGB8888?MT_32BIT_XRGB8888:MT_32BIT_ARGB8888));
        G3(((uint32_t)(texture->h-1U)<<TM0S1_HEIGHT_SHIFT)|
            ((width-1U)<<TM0S1_WIDTH_SHIFT)|fmt);
        G3(((texture->pitch/4U-1U)<<TM0S2_PITCH_SHIFT)|TM0S2_CUBE_FACE_ENA_MASK);
        uint32_t filter=(flags&GFX3D_DRAW_LINEAR)?
            ((FILTER_LINEAR<<TM0S3_MIN_FILTER_SHIFT)|(FILTER_LINEAR<<TM0S3_MAG_FILTER_SHIFT)):0U;
        /* Historical Mesa i830_texstate.c: last relative level * 4,
         * shifted by MIN_MIP_SHIFT (3), equivalent to shift 5. */
        if(flags&GFX3D_DRAW_MIPMAP_NEAREST)
            filter|=((uint32_t)MIPFILTER_NEAREST<<TM0S3_MIP_FILTER_SHIFT)|
                    (((uint32_t)texture->mip_levels-1U)<<TM0S3_MIN_MIP_SHIFT_830);
        G3(filter);
        G3(0U); /* Border color; linear, untiled storage. */
        G3(_3DSTATE_MAP_COORD_SET_CMD|MAP_UNIT(0)|ENABLE_TEXCOORD_PARAMS|
            TEXCOORDS_ARE_NORMAL|TEXCOORDTYPE_CARTESIAN|ENABLE_ADDR_U_CNTL|ENABLE_ADDR_V_CNTL|
            TEXCOORD_ADDR_U_MODE((flags&GFX3D_DRAW_REPEAT_U)?TEXCOORDMODE_WRAP:TEXCOORDMODE_CLAMP)|
            TEXCOORD_ADDR_V_MODE((flags&GFX3D_DRAW_REPEAT_V)?TEXCOORDMODE_WRAP:TEXCOORDMODE_CLAMP));
        G3(_3DSTATE_MAP_CUBE|MAP_UNIT(0));
        G3(_3DSTATE_MAP_TEX_STREAM_CMD|MAP_UNIT(0)|DISABLE_TEX_STREAM_BUMP|
            ENABLE_TEX_STREAM_COORD_SET|TEX_STREAM_COORD_SET(0)|
            ENABLE_TEX_STREAM_MAP_IDX|TEX_STREAM_MAP_IDX(0));
        G3(_3DSTATE_MAP_COORD_SETBIND_CMD);G3(TEXBIND_SET0(TEXCOORDSRC_VTXSET_0));
        G3(_3DSTATE_MAP_COORD_TRANSFORM);G3(DISABLE_TEX_TRANSFORM|TEXTURE_SET(0));
    }
    if(second) {
        /* Stage 1 multiplies the previous result by texture 1, RGBA.
         * Separate normalized coordinates, sampler state and map address. */
        G3(_3DSTATE_MAP_BLEND_OP_CMD(1)|TEXPIPE_COLOR|ENABLE_TEXOUTPUT_WRT_SEL|
            DISABLE_TEX_CNTRL_STAGE|TEXOP_MODIFY_PARMS|TEXOP_LAST_STAGE|TEXBLENDOP_MODULATE);
        G3(_3DSTATE_MAP_BLEND_OP_CMD(1)|TEXPIPE_ALPHA|ENABLE_TEXOUTPUT_WRT_SEL|
            TEXOP_MODIFY_PARMS|TEXBLENDOP_MODULATE);
        G3(_3DSTATE_MAP_BLEND_ARG_CMD(1)|TEXPIPE_COLOR|TEXBLEND_ARG1|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_CURRENT);
        G3(_3DSTATE_MAP_BLEND_ARG_CMD(1)|TEXPIPE_COLOR|TEXBLEND_ARG2|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_TEXEL1);
        G3(_3DSTATE_MAP_BLEND_ARG_CMD(1)|TEXPIPE_ALPHA|TEXBLEND_ARG1|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_CURRENT);
        G3(_3DSTATE_MAP_BLEND_ARG_CMD(1)|TEXPIPE_ALPHA|TEXBLEND_ARG2|TEXBLENDARG_MODIFY_PARMS|TEXBLENDARG_TEXEL1);
        G3(_3DSTATE_LOAD_STATE_IMMEDIATE_2|(LOAD_TEXTURE_MAP0<<1)|4U);
        G3(second->offset);
        G3(((uint32_t)(second->h-1U)<<TM0S1_HEIGHT_SHIFT)|
            ((uint32_t)(second->w-1U)<<TM0S1_WIDTH_SHIFT)|MAPSURF_32BIT|
            (second->format==GFX3D_FORMAT_XRGB8888?MT_32BIT_XRGB8888:MT_32BIT_ARGB8888));
        G3(((second->pitch/4U-1U)<<TM0S2_PITCH_SHIFT)|TM0S2_CUBE_FACE_ENA_MASK);
        uint32_t filter2=(flags2&GFX3D_DRAW_LINEAR)?
            ((FILTER_LINEAR<<TM0S3_MIN_FILTER_SHIFT)|(FILTER_LINEAR<<TM0S3_MAG_FILTER_SHIFT)):0U;
        if(flags2&GFX3D_DRAW_MIPMAP_NEAREST)
            filter2|=((uint32_t)MIPFILTER_NEAREST<<TM0S3_MIP_FILTER_SHIFT)|
                    (((uint32_t)second->mip_levels-1U)<<TM0S3_MIN_MIP_SHIFT_830);
        G3(filter2);
        G3(0U);
        G3(_3DSTATE_MAP_COORD_SET_CMD|MAP_UNIT(1)|ENABLE_TEXCOORD_PARAMS|
            TEXCOORDS_ARE_NORMAL|TEXCOORDTYPE_CARTESIAN|ENABLE_ADDR_U_CNTL|ENABLE_ADDR_V_CNTL|
            TEXCOORD_ADDR_U_MODE((flags2&GFX3D_DRAW_REPEAT_U)?TEXCOORDMODE_WRAP:TEXCOORDMODE_CLAMP)|
            TEXCOORD_ADDR_V_MODE((flags2&GFX3D_DRAW_REPEAT_V)?TEXCOORDMODE_WRAP:TEXCOORDMODE_CLAMP));
        G3(_3DSTATE_MAP_CUBE|MAP_UNIT(1));
        G3(_3DSTATE_MAP_TEX_STREAM_CMD|MAP_UNIT(1)|DISABLE_TEX_STREAM_BUMP|
            ENABLE_TEX_STREAM_COORD_SET|TEX_STREAM_COORD_SET(1)|
            ENABLE_TEX_STREAM_MAP_IDX|TEX_STREAM_MAP_IDX(1));
        G3(_3DSTATE_MAP_COORD_SETBIND_CMD);
        G3(TEXBIND_SET0(TEXCOORDSRC_VTXSET_0)|TEXBIND_SET1(TEXCOORDSRC_VTXSET_1));
        G3(_3DSTATE_MAP_COORD_TRANSFORM);G3(DISABLE_TEX_TRANSFORM|TEXTURE_SET(1));
    }
    G3(_3DSTATE_BUF_INFO_CMD);G3(BUF_3D_ID_COLOR_BACK|s->pitch);G3(s->offset);
    G3(_3DSTATE_BUF_INFO_CMD);G3(BUF_3D_ID_DEPTH|(s->zpitch?s->zpitch:s->pitch));
    G3(s->depth?s->depth:s->offset);
    G3(_3DSTATE_DST_BUF_VARS_CMD);
    G3(DSTORG_HORT_BIAS(8)|DSTORG_VERT_BIAS(8)|COLR_BUF_ARGB8888|DEPTH_FRMT_16_FIXED);
    G3(_3DSTATE_SCISSOR_ENABLE_CMD|DISABLE_SCISSOR_RECT);
    G3(_3DSTATE_DRAW_RECT_CMD);G3(0);G3(0);
    G3(((uint32_t)(s->h-1U)<<16)|(s->w-1U));G3(0);
    G3(_3DSTATE_RASTER_RULES_CMD|ENABLE_POINT_RASTER_RULE|OGL_POINT_RASTER_RULE);
#undef G3
    return n;
}
static uint32_t gma3_state(uint32_t *c,gma3_surface *s,gma3_surface *texture,uint32_t flags) {
    return gma3_state_multi(c,s,texture,flags,NULL,0);
}
static bool gma3_draw(uint32_t h,uint32_t texture,const gfx3d_vertex_t *v,
                      uint32_t count,uint32_t flags,uint32_t *fence) {
    if(fence)*fence=0;
    gma3_surface *s=gma3_get(h);
    gma3_surface *tex=texture?gma3_get(texture):NULL;
    if(!s || !s->render_target || !v || !count || count%3U || count>65535U ||
       (flags&~GMA3_FLAGS) || !g_gma.accel)return false;
    if(!s->depth && (flags&(GFX3D_DRAW_CLEAR_DEPTH|GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE)))return false;
    if(flags&(GFX3D_DRAW_BLEND_ADDITIVE|GFX3D_DRAW_BLEND_MULTIPLY)) {
        if(!(flags&GFX3D_DRAW_BLEND))return false;
        if(flags&GFX3D_DRAW_BLEND_MULTIPLY) {
            if((flags&(GFX3D_DRAW_BLEND_ADDITIVE|GFX3D_DRAW_PREMULTIPLIED)) ||
               !(gma3_blend_caps&GFX3D_CAP_BLEND_MULTIPLY))return false;
        } else {
            uint32_t cap=(flags&GFX3D_DRAW_PREMULTIPLIED)?GFX3D_CAP_BLEND_ADDITIVE_ONE:GFX3D_CAP_BLEND_ADDITIVE;
            if(!(gma3_blend_caps&cap))return false;
        }
    }
    if((flags&GFX3D_DRAW_TEXTURE_DECAL) && (!texture || !gma3_decal_ready))return false;
    if(texture && (!tex || tex->scanout || tex==s || !(flags&GFX3D_DRAW_TEXTURED) ||
        (!gma3_texture_ready && !gma3_testing_texture) ||
        (tex->w&(tex->w-1U)) || (tex->h&(tex->h-1U))))return false;
    if(tex && tex->yuv422 && (!gma3_video_ready || s->scanout || !tex->mip_uploaded ||
        (flags&~(GFX3D_DRAW_TEXTURED|GFX3D_DRAW_LINEAR))))return false;
    if(flags&GFX3D_DRAW_MIPMAP_NEAREST) {
        if(!gma3_mip_ready || !tex || tex->mip_levels<2U || tex->mip_levels>12U ||
           tex->mip_uploaded!=(uint16_t)((1U<<tex->mip_levels)-1U))return false;
    }
    if(!texture && (flags&(GFX3D_DRAW_TEXTURED|GFX3D_DRAW_LINEAR|
        GFX3D_DRAW_REPEAT_U|GFX3D_DRAW_REPEAT_V)))return false;
    if((flags&GFX3D_DRAW_ALPHA_TEST) && !gma3_texture_ready && !gma3_testing_texture)return false;
    /* Validate the entire call before submitting anything. IEEE comparisons
     * reject NaN/Inf as well as coordinates outside the Gen2 guard band. */
    for(uint32_t i=0;i<count;i++)if(!(v[i].x>=-2048.0f && v[i].x<=2047.0f &&
        v[i].y>=-2048.0f && v[i].y<=2047.0f && v[i].z>=0.0f && v[i].z<=1.0f &&
        (!tex || (v[i].rhw>0.0f && v[i].rhw<=3.4e38f &&
            v[i].u>=-32768.0f && v[i].u<=32768.0f &&
            v[i].v>=-32768.0f && v[i].v<=32768.0f))))return false;
    bool reuse=gma3_state_valid && gma3_state_target==h &&
        gma3_state_texture==texture && gma3_state_flags==flags;
    s->opaque=(gfx_rect_t){0}; /* Arbitrary rasterization can change alpha. */
    s->solid_texel=false;
    for(uint32_t at=0;at<count;) {
        uint32_t c[96U+96U*4U],n=0;
        if(!at) {
            if(reuse) {c[n++]=GMA_MI_FLUSH|1U;c[n++]=GMA_MI_NOOP;}
            else n=gma3_state(c,s,tex,flags);
        }
        uint32_t limit=tex?54U:96U;
        uint32_t take=count-at;if(take>limit)take=limit;
        c[n++]=_3DPRIMITIVE|PRIM_INLINE|PRIM3D_TRILIST|(take*(tex?7U:4U)-1U);
        for(uint32_t i=0;i<take;i++) {
            union {float f;uint32_t u;} bits;
            bits.f=v[at+i].x;c[n++]=bits.u;bits.f=v[at+i].y;c[n++]=bits.u;
            bits.f=v[at+i].z;c[n++]=bits.u;
            if(tex){bits.f=v[at+i].rhw;c[n++]=bits.u;}
            c[n++]=v[at+i].color;
            if(tex) {
                bits.f=v[at+i].u;c[n++]=bits.u;bits.f=v[at+i].v;c[n++]=bits.u;
            }
        }
        if(n&1U)c[n++]=GMA_MI_NOOP;
        /* Queue ordered primitives without idling after each 96 vertices.
         * Ring-space checks still bound every submission. The completion
         * policy below retains synchronous behavior unless explicitly enabled. */
        if(!gma_emit(c,n)) {
            gma_stop_accel("3D submit");gma3_ready=false;return false;
        }
        at+=take;
    }
    if(!gma3_finish_submit(fence))return false;
    gma3_state_valid=true;gma3_state_target=h;gma3_state_texture=texture;gma3_state_flags=flags;
    if(reuse)g_gma.state_hits++;
    g_gma.draws++;g_gma.vertices+=count;
    if(INTEL_GMA_TRACE && (g_gma.draws==1U || !(g_gma.draws&255U)))
        kprintf("[INTELGMA:TRACE] submitted 3D draws=%u vertices=%u textured=%u\n",
                g_gma.draws,g_gma.vertices,texture!=0U);
    return true;
}
/* Optional two-texture operation, admitted only by the experimental
 * physical selftest. Excludes DECAL and framebuffer blending; mipmaps
 * require separate hardware admission.
 * ordinary single-texture draw remains unchanged. */
typedef gfx3d_vertex2_t gma3_vertex2;
#ifndef INTEL_GMA_DUAL_TEST
#define INTEL_GMA_DUAL_TEST 0
#endif
static bool gma3_dual_ready,gma3_dual_mip_ready;
static bool gma3_draw_dual(uint32_t h,uint32_t t0,uint32_t t1,const gma3_vertex2 *v,
                          uint32_t count,uint32_t flags,uint32_t flags2,uint32_t *fence) {
    if(fence)*fence=0;
    gma3_surface *s=gma3_get(h),*a=gma3_get(t0),*b=gma3_get(t1);
    const uint32_t sampler=GFX3D_DRAW_LINEAR|GFX3D_DRAW_REPEAT_U|GFX3D_DRAW_REPEAT_V|GFX3D_DRAW_MIPMAP_NEAREST;
    const uint32_t allowed=sampler|GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE|
        GFX3D_DRAW_DEPTH_FUNC_VALID|GFX3D_DRAW_DEPTH_FUNC_MASK;
    if(!gma3_dual_ready || !gma3_texture_ready || !g_gma.accel || !s || !s->render_target ||
       !a || !b || a==s || b==s || a->scanout || b->scanout || a->blit_only || b->blit_only || a->yuv422 || b->yuv422 ||
       (a->w&(a->w-1U)) || (a->h&(a->h-1U)) || (b->w&(b->w-1U)) || (b->h&(b->h-1U)) ||
       (flags&~allowed) || (flags2&~sampler) || !v || !count || count%3U || count>65535U ||
       (!s->depth && (flags&(GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE))))return false;
    if((flags|flags2)&GFX3D_DRAW_MIPMAP_NEAREST) {
        if(!gma3_mip_ready || !gma3_dual_mip_ready)return false;
        gma3_surface *maps[2]={a,b};uint32_t modes[2]={flags,flags2};
        for(unsigned i=0;i<2;i++)if(modes[i]&GFX3D_DRAW_MIPMAP_NEAREST) {
            gma3_surface *m=maps[i];
            if(m->mip_levels<2U || m->mip_levels>12U ||
               m->mip_uploaded!=(uint16_t)((1U<<m->mip_levels)-1U))return false;
        }
    }
    for(uint32_t i=0;i<count;i++) {
        const gfx3d_vertex_t *p=&v[i].first;
        if(!(p->x>=-2048.0f && p->x<=2047.0f && p->y>=-2048.0f && p->y<=2047.0f &&
             p->z>=0.0f && p->z<=1.0f && p->rhw>0.0f && p->rhw<=3.4e38f &&
             p->u>=-32768.0f && p->u<=32768.0f && p->v>=-32768.0f && p->v<=32768.0f &&
             v[i].u1>=-32768.0f && v[i].u1<=32768.0f &&
             v[i].v1>=-32768.0f && v[i].v1<=32768.0f))return false;
    }
    gma3_invalidate_state();s->opaque=(gfx_rect_t){0};s->solid_texel=false;
    for(uint32_t at=0;at<count;) {
        uint32_t c[128U+39U*9U+2U],n=0,take=count-at;
        if(take>39U)take=39U;
        if(!at)n=gma3_state_multi(c,s,a,flags,b,flags2);
        c[n++]=_3DPRIMITIVE|PRIM_INLINE|PRIM3D_TRILIST|(take*9U-1U);
        for(uint32_t i=0;i<take;i++) {
            /* Packed first vertex ABI: copy bytes without aliasing casts. */
            kmemcpy(c+n,&v[at+i].first,sizeof(gfx3d_vertex_t));n+=7U;
            union {float f;uint32_t u;} bits;
            bits.f=v[at+i].u1;c[n++]=bits.u;bits.f=v[at+i].v1;c[n++]=bits.u;
        }
        if(n&1U)c[n++]=GMA_MI_NOOP;
        if(!gma_emit(c,n)){gma_stop_accel("dual texture submit");gma3_ready=false;return false;}
        at+=take;
    }
    /* Do not reuse the single-texture cache after changing the combiner. */
    if(!gma3_finish_submit(fence))return false;
    g_gma.draws++;g_gma.vertices+=count;return true;
}
static bool gma3_end(uint32_t h,uint32_t *f) {
    if(f)*f=0;
    if(!gma3_get(h) || !g_gma.accel)return false;
    if(INTEL_GMA_ASYNC_DRAW && gma3_async_ready && f && g_gma.pending) {
        *f=1U;return true; /* draw already queued a cache flush */
    }
    return gma3_sync();
}
/* 1: accepted (completed if no fence requested), 0: textured path, -1: engine fault.
 * No alpha assumption from XRGB labels: physical source alpha must be proven
 * opaque too, because a raw copy into ARGB must preserve future composition. */
static int gma3_copy_composite(gma3_surface *src,gma3_surface *dst,const gfx3d_composite_t *op,uint32_t *fence) {
    gfx_rect_t r;
    if(!g_gma.surface_accel || !g_gma.accel || src->scanout ||
       !op || !gma3_rect(src,&op->source,&r) || !gma3_contains(src->opaque,r) ||
       op->opacity!=255U || (op->modulation_color && op->modulation_color!=0xFFFFFFFFU) ||
       op->filter!=GFX3D_FILTER_NEAREST || op->clip.w<=0 || op->clip.h<=0 ||
       op->transform.m00!=1.0f || op->transform.m11!=1.0f ||
       op->transform.m01!=0.0f || op->transform.m10!=0.0f ||
       !(op->transform.tx>=-32768.0f && op->transform.tx<=32768.0f &&
         op->transform.ty>=-32768.0f && op->transform.ty<=32768.0f))return 0;
    int dx=(int)op->transform.tx,dy=(int)op->transform.ty;
    if((float)dx!=op->transform.tx || (float)dy!=op->transform.ty)return 0;
    int64_t x=dx,y=dy,right=(int64_t)dx+r.w,bottom=(int64_t)dy+r.h;
    if(x<0)x=0;
    if(y<0)y=0;
    if(x<op->clip.x)x=op->clip.x;
    if(y<op->clip.y)y=op->clip.y;
    if(right>dst->w)right=dst->w;
    if(bottom>dst->h)bottom=dst->h;
    if(right>(int64_t)op->clip.x+op->clip.w)right=(int64_t)op->clip.x+op->clip.w;
    if(bottom>(int64_t)op->clip.y+op->clip.h)bottom=(int64_t)op->clip.y+op->clip.h;
    if(x>=right || y>=bottom)return gma3_finish_submit(fence)?1:-1;
    if(!gma_copy_between(src->offset,src->pitch,dst->offset,dst->pitch,
                         r.x+(int)x-dx,r.y+(int)y-dy,(int)x,(int)y,
                         (int)(right-x),(int)(bottom-y))) {
        gma_stop_accel("resident composite");return -1;
    }
    if(!gma3_finish_submit(fence))return -1;
    dst->solid_texel=false;
    gma3_opaque_add(dst,(gfx_rect_t){(int)x,(int)y,(int)(right-x),(int)(bottom-y)});
    g_gma.resident_copies++;
    if(INTEL_GMA_TRACE && (g_gma.resident_copies==1U || !(g_gma.resident_copies&255U)))
        kprintf("[INTELGMA:TRACE] resident BLT copies=%u state-cache hits=%u\n",
                g_gma.resident_copies,g_gma.state_hits);
    return 1;
}
/* Explicit rectangle primitive through the existing composite ABI.
 * A known opaque 1x1 texel and an integer axis-aligned transform define
 * a constant-color rectangle; no CPU pixel scan or texture sampling. */
static int gma3_solid_composite(gma3_surface *src,gma3_surface *dst,
                               const gfx3d_composite_t *op,uint32_t *fence) {
    if(!g_gma.surface_accel || !g_gma.accel || !src->solid_texel || src->scanout ||
       src->blit_only || src->w!=1U || src->h!=1U || (src->texel_color>>24)!=255U ||
       !op || op->source.x || op->source.y || op->source.w!=1 || op->source.h!=1 ||
       op->opacity!=255U || (op->modulation_color && op->modulation_color!=0xffffffffU &&
           (src->texel_color!=0xffffffffU || (op->modulation_color>>24)!=255U)) ||
       op->filter!=GFX3D_FILTER_NEAREST || op->clip.w<=0 || op->clip.h<=0 ||
       op->transform.m01!=0.0f || op->transform.m10!=0.0f ||
       !(op->transform.m00>=1.0f && op->transform.m00<=2048.0f &&
         op->transform.m11>=1.0f && op->transform.m11<=2048.0f &&
         op->transform.tx>=-32768.0f && op->transform.tx<=32768.0f &&
         op->transform.ty>=-32768.0f && op->transform.ty<=32768.0f))return 0;
    int x=(int)op->transform.tx,y=(int)op->transform.ty;
    int w=(int)op->transform.m00,h=(int)op->transform.m11;
    if((float)x!=op->transform.tx || (float)y!=op->transform.ty ||
       (float)w!=op->transform.m00 || (float)h!=op->transform.m11)return 0;
    int64_t right=(int64_t)x+w,bottom=(int64_t)y+h;
    if(x<0)x=0;
    if(y<0)y=0;
    if(x<op->clip.x)x=op->clip.x;
    if(y<op->clip.y)y=op->clip.y;
    if(right>dst->w)right=dst->w;
    if(bottom>dst->h)bottom=dst->h;
    if(right>(int64_t)op->clip.x+op->clip.w)right=(int64_t)op->clip.x+op->clip.w;
    if(bottom>(int64_t)op->clip.y+op->clip.h)bottom=(int64_t)op->clip.y+op->clip.h;
    if(x>=right || y>=bottom)return gma3_finish_submit(fence)?1:-1;
    uint32_t color=op->modulation_color && src->texel_color==0xffffffffU?op->modulation_color:src->texel_color;
    if(!gma_color_blt(dst->offset,dst->pitch,x,y,(int)(right-x),(int)(bottom-y),color)) {
        gma_stop_accel("resident solid rectangle");return -1;
    }
    if(!gma3_finish_submit(fence))return -1;
    dst->solid_texel=false;
    gma3_opaque_add(dst,(gfx_rect_t){x,y,(int)(right-x),(int)(bottom-y)});
    return 1;
}
static bool gma3_composite(uint32_t source,uint32_t destination,
                            const gfx3d_composite_t *op,uint32_t *fence) {
    if(fence)*fence=0;
    gma3_surface *src=gma3_get(source),*dst=gma3_get(destination);
    gfx3d_vertex_t v[30];uint32_t count;
    if(!src || !dst || src->yuv422 || src==dst || !dst->render_target)return false;
    int solid=gma3_solid_composite(src,dst,op,fence);
    if(solid)return solid>0;
    int copy=gma3_copy_composite(src,dst,op,fence);
    if(copy)return copy>0;
    if(!gfx3d_ui_quad(op,src->w,src->h,dst->w,dst->h,v,&count))return false;
    if(!count)return true;
    uint32_t flags=GFX3D_DRAW_TEXTURED|GFX3D_DRAW_BLEND;
    if(op->source_premultiplied)flags|=GFX3D_DRAW_PREMULTIPLIED;
    if(op->filter==GFX3D_FILTER_LINEAR)flags|=GFX3D_DRAW_LINEAR;
    return gma3_draw(destination,source,v,count,flags,fence);
}
static bool gma3_wait(uint32_t f) {(void)f;return gma3_sync();}
/* Use the shared clipper with logical storage dimensions, not the
 * packed allocation width. The visible crop excludes POT padding. */
static bool gma3_video_draw(uint32_t source,uint32_t target,const gfx_rect_t *dst,
                            const gfx_rect_t *clip,uint32_t *fence) {
    if(fence)*fence=0;
    gma3_surface *s=gma3_get(source),*t=gma3_get(target);
    if(!gma3_video_ready || !s || !s->yuv422 || !s->mip_uploaded || !t ||
       !t->render_target || t->scanout || !dst || !clip ||
       dst->w<=0 || dst->h<=0 || clip->w<=0 || clip->h<=0)return false;
    gfx3d_composite_t op={.source={0,0,s->video_w,s->video_h},
        .transform={(float)dst->w/s->video_w,0,(float)dst->x,0,(float)dst->h/s->video_h,(float)dst->y},
        .clip=*clip,.opacity=255,.filter=GFX3D_FILTER_NEAREST};
    gfx3d_vertex_t v[30];uint32_t n;
    if(!gfx3d_ui_quad(&op,(uint32_t)s->w*2U,s->h,t->w,t->h,v,&n))return false;
    if(!n)return gma3_finish_submit(fence);
    return gma3_draw(target,source,v,n,GFX3D_DRAW_TEXTURED,fence);
}
static bool gma3_present(uint32_t h,const gfx_rect_t *rect,uint32_t *f) {
    if(f)*f=0;
    gma3_surface *s=gma3_get(h);gfx_rect_t r;
    if(s && s->scanout)return gma3_sync();
    if(!gma3_rect(s,rect,&r) || r.x+r.w>g_gma.mode.width ||
       r.y+r.h>g_gma.mode.height || !gma3_sync())return false;
    /* XY_SRC_COPY_BLT accepts independent source/destination strides. */
    uint32_t c[10]={GMA_XY_SRC_COPY_BLT|GMA_BLT_WRITE_ALPHA|GMA_BLT_WRITE_RGB,
        GMA_BLT_DEPTH_32|GMA_ROP_COPY|g_gma.mode.pitch,
        ((uint32_t)r.y<<16)|r.x,((uint32_t)(r.y+r.h)<<16)|(r.x+r.w),
        g_gma.fb_offset,((uint32_t)r.y<<16)|r.x,s->pitch,s->offset,GMA_MI_FLUSH,0};
    return gma_emit(c,10U)&&gma3_sync();
}
static bool gma3_selftest(uint32_t *fence) {
    if(fence)*fence=0;
    uint32_t h=0;
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    if(!gma3_create(&d,&h))return false;
    gma3_surface *s=gma3_get(h);
    const gfx3d_vertex_t triangle[3]={{2,2,0.25f,1,0xFFFF0000U,0,0},
        {26,2,0.25f,1,0xFFFF0000U,0,0},{2,26,0.25f,1,0xFFFF0000U,0,0}};
    bool ok=gma3_begin(h,0xFF102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR|GFX3D_DRAW_CLEAR_DEPTH) &&
        gma3_draw(h,0,triangle,3,GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE,NULL);
    volatile uint32_t *inside=(void *)(g_gma.aperture+s->offset+6*s->pitch+6*4U);
    volatile uint32_t *outside=(void *)(g_gma.aperture+s->offset+30*s->pitch+30*4U);
    ok=ok && (*inside&0xFFFFFFU)==0xFF0000U && (*outside&0xFFFFFFU)==0x102030U;
    /* A farther triangle must fail the depth test. */
    gfx3d_vertex_t behind[3];kmemcpy(behind,triangle,sizeof(behind));
    for(unsigned i=0;i<3;i++){behind[i].z=0.75f;behind[i].color=0xFF00FF00U;}
    ok=ok && gma3_draw(h,0,behind,3,GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE,NULL) &&
        (*inside&0xFFFFFFU)==0xFF0000U;
    /* Blend is advertised only if the actual GPU mixes source/destination. */
    for(unsigned i=0;i<3;i++)behind[i].color=0x800000FFU;
    ok=ok && gma3_draw(h,0,behind,3,GFX3D_DRAW_BLEND,NULL);
    uint32_t mixed=*inside;
    ok=ok && ((mixed>>16)&255U)>=126U && ((mixed>>16)&255U)<=129U &&
        (mixed&255U)>=126U && (mixed&255U)<=129U;
    (void)gma3_destroy(h);
    return ok;
}
static uint32_t gma3_test_pixel(uint32_t h,uint32_t x,uint32_t y) {
    gma3_surface *s=gma3_get(h);
    return *(volatile uint32_t *)(g_gma.aperture+s->offset+y*s->pitch+x*4U);
}
/* This is an on-device admission test, not a claim of measured performance.
 * Texture failure alone preserves the established untextured backend. */
static bool gma3_texture_selftest(void) {
    uint32_t target=0,texture=0,pixels[64];
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    gfx3d_surface_desc_t t={8,8,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE};
    bool ok=gma3_create(&d,&target) && gma3_create(&t,&texture);
    for(uint32_t y=0;y<8;y++)for(uint32_t x=0;x<8;x++)
        pixels[y*8U+x]=y<4U?(x<4U?0xFFFF0000U:0xFF00FF00U):
                            (x<4U?0xFF0000FFU:0xFFFFFFFFU);
    gfx3d_vertex_t quad[6]={
        {2,2,.5f,1,0xFFFFFFFFU,0,0},{30,2,.5f,1,0xFFFFFFFFU,1,0},
        {2,30,.5f,1,0xFFFFFFFFU,0,1},{30,2,.5f,1,0xFFFFFFFFU,1,0},
        {30,30,.5f,1,0xFFFFFFFFU,1,1},{2,30,.5f,1,0xFFFFFFFFU,0,1}};
    gma3_testing_texture=true;
    ok=ok && gma3_upload(texture,pixels,8,NULL) &&
        gma3_begin(target,0xFF102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR|GFX3D_DRAW_CLEAR_DEPTH) &&
        gma3_draw(target,texture,quad,6,GFX3D_DRAW_TEXTURED,NULL);
    ok=ok && (gma3_test_pixel(target,6,6)&0xFFFFFFU)==0xFF0000U &&
        (gma3_test_pixel(target,23,6)&0xFFFFFFU)==0x00FF00U &&
        (gma3_test_pixel(target,6,23)&0xFFFFFFU)==0x0000FFU &&
        (gma3_test_pixel(target,23,23)&0xFFFFFFU)==0xFFFFFFU;
    /* Perspective distinguishes reciprocal-W interpolation from affine UV. */
    quad[1].rhw=.25f;
    ok=ok && gma3_draw(target,texture,quad,3,GFX3D_DRAW_TEXTURED,NULL) &&
        (gma3_test_pixel(target,18,6)&0xFFFFFFU)==0xFF0000U;
    quad[1].rhw=1.0f;
    for(unsigned i=0;i<6;i++){quad[i].u=.5f;quad[i].v=.5f;}
    ok=ok && gma3_draw(target,texture,quad,6,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_LINEAR,NULL);
    if(ok) {
        uint32_t mixed=gma3_test_pixel(target,6,6);
        for(unsigned shift=0;shift<24;shift+=8) {
            uint32_t component=(mixed>>shift)&255U;
            if(component<126U || component>129U)ok=false;
        }
    }
    for(unsigned i=0;i<6;i++){quad[i].u=1.125f;quad[i].v=1.125f;}
    ok=ok && gma3_draw(target,texture,quad,6,GFX3D_DRAW_TEXTURED|
        GFX3D_DRAW_REPEAT_U|GFX3D_DRAW_REPEAT_V,NULL) &&
        (gma3_test_pixel(target,6,6)&0xFFFFFFU)==0xFF0000U;
    for(unsigned i=0;i<6;i++) {
        quad[i].u=.125f;quad[i].v=.125f;quad[i].color=0x40FFFFFFU;
    }
    uint32_t alpha_flags=GFX3D_DRAW_TEXTURED|GFX3D_DRAW_ALPHA(GFX3D_DEPTH_GREATER,128U);
    ok=ok && gma3_begin(target,0xFF102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
        gma3_draw(target,texture,quad,6,alpha_flags,NULL) &&
        (gma3_test_pixel(target,6,6)&0xFFFFFFU)==0x102030U;
    for(unsigned i=0;i<6;i++)quad[i].color=0xC0FFFFFFU;
    ok=ok && gma3_draw(target,texture,quad,6,alpha_flags,NULL) &&
        (gma3_test_pixel(target,6,6)&0xFFFFFFU)==0xFF0000U;
    /* CPU subimage writes must become visible to the texture cache. */
    const uint32_t patch[4]={0xFF00FFFFU,0xFF00FFFFU,0xFF00FFFFU,0xFF00FFFFU};
    for(unsigned i=0;i<6;i++) {
        quad[i].u=.0625f;quad[i].v=.0625f;quad[i].color=0xFFFFFFFFU;
    }
    ok=ok && gma3_upload_region(texture,patch,2,0,0,2,2) &&
        gma3_draw(target,texture,quad,6,GFX3D_DRAW_TEXTURED,NULL) &&
        (gma3_test_pixel(target,6,6)&0xFFFFFFU)==0x00FFFFU;
    gfx3d_composite_t ui={{0,0,2,2},{4,0,4,0,4,4},{6,6,4,4},255,
        GFX3D_FILTER_NEAREST,false,0xFFFFFFFFU};
    ok=ok && gma3_begin(target,0xFF102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
        gma3_composite(texture,target,&ui,NULL) &&
        (gma3_test_pixel(target,7,7)&0xFFFFFFU)==0x00FFFFU &&
        (gma3_test_pixel(target,5,7)&0xFFFFFFU)==0x102030U;
    /* XRGB sampling must synthesize opaque alpha, not read the stored byte. */
    if(ok) {
        gma3_get(texture)->format=GFX3D_FORMAT_XRGB8888;
        pixels[0]=0x0000FFFFU;
        ok=gma3_upload_region(texture,pixels,1,0,0,1,1) &&
            gma3_begin(target,0xFF102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
            gma3_draw(target,texture,quad,6,alpha_flags,NULL) &&
            (gma3_test_pixel(target,6,6)&0xFFFFFFU)==0x00FFFFU;
    }
    gma3_testing_texture=false;
    if(texture && !gma3_destroy(texture))ok=false;
    if(target && !gma3_destroy(target))ok=false;
    return ok;
}
/* Check actual pixels after two ordered submissions and a completion
 * barrier. Normal builds never take this experimental path. */
static bool gma3_async_selftest(void) {
    uint32_t h=0,src=0,a=0,b=0,done=0,blt=0;
    if(!g_gma.surface_accel)return false;
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    if(!gma3_create(&d,&h))return false;
    gfx3d_vertex_t tri[3]={{2,2,.25f,1,0xFFFF0000U,0,0},
        {26,2,.25f,1,0xFFFF0000U,0,0},{2,26,.25f,1,0xFFFF0000U,0,0}};
    uint32_t flags=GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE;
    gfx3d_surface_desc_t tile={8,8,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_WINDOW|GFX3D_SURFACE_RENDER_TARGET};
    if(!gma3_create(&tile,&src)){(void)gma3_destroy(h);return false;}
    gfx3d_composite_t op={{0,0,4,4},{1,0,24,0,1,24},{24,24,4,4},255,GFX3D_FILTER_NEAREST,false,0};
    gma3_async_ready=true;
    bool ok=gma3_begin(h,0xFF102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR|GFX3D_DRAW_CLEAR_DEPTH) &&
        gma3_draw(h,0,tri,3,flags,&a) && a && g_gma.pending &&
        gma3_clear(src,0xFF0000FFU,&blt) && blt &&
        gma3_composite(src,h,&op,&blt) && blt && g_gma.pending;
    for(unsigned i=0;i<3;i++){tri[i].z=.75f;tri[i].color=0xFF00FF00U;}
    ok=ok && gma3_draw(h,0,tri,3,flags,&b) && b &&
        gma3_end(h,&done) && done && gma3_wait(done) &&
        (gma3_test_pixel(h,6,6)&0xFFFFFFU)==0xFF0000U &&
        (gma3_test_pixel(h,25,25)&0xFFFFFFU)==0x0000FFU &&
        (gma3_test_pixel(h,30,30)&0xFFFFFFU)==0x102030U;
    if(!gma3_destroy(src))ok=false;
    if(!gma3_destroy(h))ok=false;
    gma3_async_ready=ok;
    return ok;
}
/* Test the same blend equations Mesa uses, including framebuffer alpha.
 * Each capability is admitted independently by an actual readback. */
static bool gma3_blend_test(uint32_t cap,uint32_t flags,uint32_t expected) {
    uint32_t h=0;
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    if(!gma3_create(&d,&h))return false;
    const gfx3d_vertex_t tri[3]={{2,2,.5f,1,0x804080c0U,0,0},
        {26,2,.5f,1,0x804080c0U,0,0},{2,26,.5f,1,0x804080c0U,0,0}};
    gma3_blend_caps|=cap;
    bool ok=gma3_begin(h,0x60408060U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
        gma3_draw(h,0,tri,3,GFX3D_DRAW_BLEND|flags,NULL);
    if(ok) {
        uint32_t v=gma3_test_pixel(h,6,6);
        for(unsigned shift=0;shift<32;shift+=8) {
            int actual=(int)((v>>shift)&255U),want=(int)((expected>>shift)&255U);
            if(actual<want-2 || actual>want+2)ok=false;
        }
        if(gma3_test_pixel(h,30,30)!=0x60408060U)ok=false;
    }
    if(!gma3_destroy(h))ok=false;
    if(!ok)gma3_blend_caps&=~cap;
    return ok;
}
/* RGB DECAL replaces color; RGBA interpolates with texture alpha.
 * In both cases output alpha is the primary (vertex) alpha. */
static bool gma3_decal_selftest(void) {
    uint32_t h=0,t=0,rgb=0;
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    gfx3d_surface_desc_t td={1,1,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE};
    bool ok=gma3_create(&d,&h) && gma3_create(&td,&t);
    td.format=GFX3D_FORMAT_XRGB8888;
    ok=ok && gma3_create(&td,&rgb);
    const gfx3d_vertex_t tri[3]={{2,2,.5f,1,0x60804020U,.5f,.5f},
        {26,2,.5f,1,0x60804020U,.5f,.5f},{2,26,.5f,1,0x60804020U,.5f,.5f}};
    const uint32_t samples[]={0x0000c0e0U,0x8000c0e0U,0xff00c0e0U};
    const uint32_t expected[]={0x60804020U,0x60408080U,0x6000c0e0U};
    gma3_decal_ready=true;
    for(unsigned i=0;i<4 && ok;i++) {
        uint32_t tex=i==3?rgb:t,px=samples[i==3?0:i],want=expected[i==3?2:i];
        ok=gma3_upload(tex,&px,1,NULL) &&
            gma3_begin(h,0xff102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
            gma3_draw(h,tex,tri,3,GFX3D_DRAW_TEXTURED|GFX3D_DRAW_TEXTURE_DECAL,NULL);
        if(ok) {
            uint32_t v=gma3_test_pixel(h,6,6);
            for(unsigned shift=0;shift<32;shift+=8) {
                int a=(v>>shift)&255U,b=(want>>shift)&255U;
                if(a<b-2 || a>b+2)ok=false;
            }
            if(gma3_test_pixel(h,30,30)!=0xff102030U)ok=false;
        }
    }
    if(rgb && !gma3_destroy(rgb))ok=false;
    if(t && !gma3_destroy(t))ok=false;
    if(h && !gma3_destroy(h))ok=false;
    gma3_decal_ready=ok;return ok;
}
/* Distinct solid mip levels verify actual memory layout and LOD selection.
 * Ratios 1, 4, 8 and 32 select levels 0, 2, 3 and clamp to 4.
 * The last two cases exercise both nearest and linear texel filtering. */
static bool gma3_mip_selftest(void) {
    uint32_t h=0,t=0,pixels[16U*16U];
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    gfx3d_surface_desc_t td={16,16,GFX3D_FORMAT_ARGB8888,
        GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_MIP_LEVELS(5)};
    const uint32_t colors[]={0xffff0000U,0xff00ff00U,0xff0000ffU,0xffffff00U,0xffff00ffU};
    const float spans[]={16.0f,4.0f,8.0f,4.0f,4.0f};
    const float uv[]={1.0f,1.0f,4.0f,8.0f,8.0f};
    const unsigned chosen[]={0,2,3,4,0};
    gma3_mip_ready=true;
    bool ok=gma3_create(&d,&h) && gma3_create(&td,&t);
    for(unsigned l=0;l<5 && ok;l++) {
        unsigned n=16U>>l;
        for(unsigned i=0;i<n*n;i++)pixels[i]=colors[l];
        ok=gma3_upload_mip(t,l,pixels,n);
    }
    for(unsigned i=0;i<5 && ok;i++) {
        float right=2.0f+spans[i],u=uv[i];
        const gfx3d_vertex_t q[6]={{2,2,.5f,1,0xffffffffU,0,0},
            {right,2,.5f,1,0xffffffffU,u,0},{2,right,.5f,1,0xffffffffU,0,u},
            {right,2,.5f,1,0xffffffffU,u,0},{right,right,.5f,1,0xffffffffU,u,u},
            {2,right,.5f,1,0xffffffffU,0,u}};
        uint32_t flags=GFX3D_DRAW_TEXTURED|GFX3D_DRAW_REPEAT_U|GFX3D_DRAW_REPEAT_V;
        if(i!=4)flags|=GFX3D_DRAW_MIPMAP_NEAREST;
        if(i==2 || i==3)flags|=GFX3D_DRAW_LINEAR;
        ok=gma3_begin(h,0xff102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
            gma3_draw(h,t,q,6,flags,NULL) &&
            gma3_test_pixel(h,3,3)==colors[chosen[i]] &&
            gma3_test_pixel(h,30,30)==0xff102030U;
    }
    if(t && !gma3_destroy(t))ok=false;
    if(h && !gma3_destroy(h))ok=false;
    gma3_mip_ready=ok;return ok;
}
/* Both maps must contribute, including independent UV and alpha. */
static bool gma3_dual_selftest(void) {
    uint32_t h=0,a=0,b=0;
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    gfx3d_surface_desc_t t={2,2,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE};
    const uint32_t p[]={0x8080ff40U,0xffffffffU,0xffffffffU,0xffffffffU};
    const uint32_t q[]={0xffffffffU,0xffffffffU,0xffffffffU,0x40ff8080U};
    const gma3_vertex2 tri[]={{{2,2,.5f,1,0xffffffffU,.25f,.25f},.75f,.75f},
        {{26,2,.5f,1,0xffffffffU,.25f,.25f},.75f,.75f},
        {{2,26,.5f,1,0xffffffffU,.25f,.25f},.75f,.75f}};
    gma3_dual_ready=true;
    bool ok=gma3_create(&d,&h) && gma3_create(&t,&a) && gma3_create(&t,&b) &&
        gma3_upload(a,p,2,NULL) && gma3_upload(b,q,2,NULL) &&
        gma3_begin(h,0xff102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
        gma3_draw_dual(h,a,b,tri,3,0,0,NULL);
    if(ok) {
        uint32_t v=gma3_test_pixel(h,6,6),want=0x20808020U;
        for(unsigned shift=0;shift<32;shift+=8) {
            int x=(v>>shift)&255U,y=(want>>shift)&255U;
            if(x<y-2 || x>y+2)ok=false;
        }
        ok=ok && gma3_test_pixel(h,30,30)==0xff102030U;
    }
    if(b && !gma3_destroy(b))ok=false;
    if(a && !gma3_destroy(a))ok=false;
    if(h && !gma3_destroy(h))ok=false;
    gma3_dual_ready=ok;return ok;
}
/* Verify different LODs in each map and independently disabling either.
 * RGB channels distinguish the selected level even after multiplication. */
static bool gma3_dual_mip_selftest(void) {
    uint32_t h=0,a=0,b=0,px[64];
    gfx3d_surface_desc_t d={32,32,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    gfx3d_surface_desc_t t={8,8,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_MIP_LEVELS(4)};
    const uint32_t ca[]={0xffff0000U,0xff00ff00U,0xff0000ffU,0xffffff00U};
    const uint32_t cb[]={0xffff00ffU,0xffffff00U,0xff00ffffU,0xffffffffU};
    /* 8px screen span, uv0=2 and uv1=4 select mip1 and mip2.
     * Expected: green*cyan=green; red*cyan=black; green*magenta=black.
     * Fourth case both disabled: red*magenta=red. */
    const uint32_t want[]={0xff00ff00U,0xff000000U,0xff000000U,0xffff0000U};
    const gma3_vertex2 q[6]={{{2,2,.5f,1,0xffffffffU,0,0},0,0},
        {{10,2,.5f,1,0xffffffffU,2,0},4,0},{{2,10,.5f,1,0xffffffffU,0,2},0,4},
        {{10,2,.5f,1,0xffffffffU,2,0},4,0},{{10,10,.5f,1,0xffffffffU,2,2},4,4},
        {{2,10,.5f,1,0xffffffffU,0,2},0,4}};
    if(!gma3_dual_ready || !gma3_mip_ready)return false;
    gma3_dual_mip_ready=true;
    bool ok=gma3_create(&d,&h) && gma3_create(&t,&a) && gma3_create(&t,&b);
    for(unsigned l=0;l<4 && ok;l++){
        unsigned n=8U>>l;
        for(unsigned i=0;i<n*n;i++)px[i]=ca[l];
        ok=gma3_upload_mip(a,l,px,n);
        for(unsigned i=0;i<n*n;i++)px[i]=cb[l];
        ok=ok && gma3_upload_mip(b,l,px,n);
    }
    for(unsigned i=0;i<4 && ok;i++) {
        uint32_t f=GFX3D_DRAW_REPEAT_U|GFX3D_DRAW_REPEAT_V;
        uint32_t f0=f|((i&1U)?0U:GFX3D_DRAW_MIPMAP_NEAREST);
        uint32_t f1=f|GFX3D_DRAW_LINEAR|((i&2U)?0U:GFX3D_DRAW_MIPMAP_NEAREST);
        ok=gma3_begin(h,0xff102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
            gma3_draw_dual(h,a,b,q,6,f0,f1,NULL) &&
            gma3_test_pixel(h,4,4)==want[i] && gma3_test_pixel(h,30,30)==0xff102030U;
    }
    if(b && !gma3_destroy(b))ok=false;
    if(a && !gma3_destroy(a))ok=false;
    if(h && !gma3_destroy(h))ok=false;
    gma3_dual_mip_ready=ok;return ok;
}
/* Experimental offscreen video: BT.601 limited-range test pattern,
 * both packed byte orders, 4x enlargement. Does not program display
 * overlay registers; the public video capability requires this test. */
static bool gma3_video_selftest(void) {
    uint32_t h=0,t=0;
    gfx3d_surface_desc_t d={32,16,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW};
    const uint8_t yuy2[16]={16,128,235,128,81,90,81,240,16,128,235,128,81,90,81,240};
    const uint8_t uyvy[16]={128,16,128,235,90,81,240,81,128,16,128,235,90,81,240,81};
    const gfx3d_vertex_t q[6]={{2,2,.5f,1,0xffffffffU,0,0},{18,2,.5f,1,0xffffffffU,1,0},
        {2,10,.5f,1,0xffffffffU,0,1},{18,2,.5f,1,0xffffffffU,1,0},
        {18,10,.5f,1,0xffffffffU,1,1},{2,10,.5f,1,0xffffffffU,0,1}};
    const uint32_t expected[]={0xff000000U,0xffffffffU,0xffff0000U,0xffff0000U};
    gma3_video_ready=true;
    bool ok=gma3_create(&d,&h);
    for(uint8_t f=1;f<=2 && ok;f++){
        ok=gma3_video_create(4,2,f,&t) && gma3_video_upload(t,f==1?yuy2:uyvy,8) &&
            gma3_begin(h,0xff102030U,1.0f,GFX3D_DRAW_CLEAR_COLOR) &&
            gma3_draw(h,t,q,6,GFX3D_DRAW_TEXTURED,NULL);
        if(ok)for(unsigned i=0;i<4;i++){
            uint32_t v=gma3_test_pixel(h,4U+i*4U,5),want=expected[i];
            if((v>>24)!=255U)ok=false;
            for(unsigned shift=0;shift<24;shift+=8){
                int a=(v>>shift)&255U,b=(want>>shift)&255U;
                if(a<b-8 || a>b+8)ok=false;
            }
        }
        if(ok && gma3_test_pixel(h,30,14)!=0xff102030U)ok=false;
        if(t){if(!gma3_destroy(t))ok=false;t=0;}
    }
    if(h && !gma3_destroy(h))ok=false;
    gma3_video_ready=ok;return ok;
}
#include "intel_i830_overlay.inc"
static bool gma3_probe(gfx3d_info_t *info) {
    if(!g_gma.active || !g_gma.accel || g_gma.chip->generation!=2U ||
       g_gma.mode.bpp!=32U || !g_gma.owned_raw)return false;
    if(!gma3_tested) {
        gma3_tested=true;
        if(INTEL_GMA_OVERLAY_PREP_TEST && g_gma.surface_accel) {
            bool overlay_ok=gma_overlay_prepare_selftest() && gma_overlay_register_selftest() && gma_overlay_lifetime_selftest() && gma_overlay_session_selftest() && gma_overlay_dry_selftest();
            kprintf("[INTELGMA:OVERLAY] storage/geometry/register preparation only %s\n",overlay_ok?"PASS":"FAIL");
        }
        gma3_ready=gma3_selftest(NULL);
        kprintf("[INTELGMA:3D] triangle/depth/blend selftest %s\n",gma3_ready?"PASS":"FAIL; Mesa software");
        if(gma3_ready) {
            gma3_texture_ready=gma3_texture_selftest();
            kprintf("[INTELGMA:3D] texture/filter/wrap/perspective/alpha/subimage selftest %s\n",
                    gma3_texture_ready?"PASS":"FAIL; untextured subset only");
            if(gma3_texture_ready && g_gma.accel) {
                gma3_decal_ready=gma3_decal_selftest();
                kprintf("[INTELGMA:3D] DECAL RGB/RGBA selftest %s\n",gma3_decal_ready?"PASS":"FAIL; software fallback");
            }
            if(INTEL_GMA_DUAL_TEST && gma3_texture_ready && g_gma.accel) {
                gma3_dual_ready=gma3_dual_selftest();
                kprintf("[INTELGMA:3D] private dual texture selftest %s\n",gma3_dual_ready?"PASS":"FAIL");
            }
            if(gma3_texture_ready && g_gma.accel) {
                gma3_mip_ready=gma3_mip_selftest();
                kprintf("[INTELGMA:3D] native mip LOD selftest %s\n",gma3_mip_ready?"PASS":"FAIL; Mesa CPU LOD selection");
            }
            if(gma3_dual_ready && gma3_mip_ready && g_gma.accel) {
                gma3_dual_mip_ready=gma3_dual_mip_selftest();
                kprintf("[INTELGMA:3D] dual mip LOD selftest %s\n",gma3_dual_mip_ready?"PASS":"FAIL");
            }
            if(g_gma.accel)(void)gma3_blend_test(GFX3D_CAP_BLEND_ADDITIVE,
                GFX3D_DRAW_BLEND_ADDITIVE,0xa060c0c0U);
            if(g_gma.accel)(void)gma3_blend_test(GFX3D_CAP_BLEND_ADDITIVE_ONE,
                GFX3D_DRAW_BLEND_ADDITIVE|GFX3D_DRAW_PREMULTIPLIED,0xe080ffffU);
            if(g_gma.accel)(void)gma3_blend_test(GFX3D_CAP_BLEND_MULTIPLY,
                GFX3D_DRAW_BLEND_MULTIPLY,0x30104048U);
            kprintf("[INTELGMA:3D] extra blend caps=%x\n",gma3_blend_caps);
            if(INTEL_GMA_VIDEO_TEST && gma3_texture_ready && g_gma.accel) {
                gma3_video_ready=gma3_video_selftest();
                kprintf("[INTELGMA:VIDEO] packed YUV texture/CSC selftest %s\n",gma3_video_ready?"PASS":"FAIL; CPU fallback");
            }
            if(INTEL_GMA_ASYNC_DRAW && g_gma.accel) {
                gma3_async_ready=gma3_async_selftest();
                kprintf("[INTELGMA:3D] ordered draw/BLT selftest %s\n",gma3_async_ready?"PASS":"FAIL; synchronous draws");
            }
            if(!g_gma.accel)gma3_ready=false;
        }
    }
    if(!gma3_ready)return false;
    if(info)*info=(gfx3d_info_t){true,"intel_852_855_3d","Gen2 ring + owned GGTT",
        GMA3_BASE_CAPS|(gma3_texture_ready?GMA3_TEXTURE_CAPS:0U)|
        (gma3_async_ready?GFX3D_CAP_ORDERED_SUBMIT:0U)|
        (g_gma.surface_accel?GFX3D_CAP_SOLID_RECT:0U)|gma3_blend_caps|
        (gma3_decal_ready?GFX3D_CAP_TEXTURE_DECAL:0U)|
        (gma3_mip_ready?GFX3D_CAP_TEXTURE_MIPMAPS:0U)|
        (gma3_dual_ready?GFX3D_CAP_DUAL_TEXTURE_MODULATE:0U)|
        (gma3_dual_mip_ready?GFX3D_CAP_DUAL_TEXTURE_MIPMAPS:0U)|
        (gma3_video_ready?GFX3D_CAP_PACKED_VIDEO:0U),2U,1U,1U};
    return true;
}
static void gma3_reset(void) {
    gma3_invalidate_state();
    if(!gma3_sync())return;
    /* A Mesa reset must not free the 2D presentation cache or public GFX
     * surfaces. Both APIs allocate from the same GGTT bitmap. */
    for(unsigned i=0;i<GMA3_SURFACE_MAX;i++)if(gma3_surfaces[i].handle && !gma3_surfaces[i].blit_only)
        (void)gma3_destroy(gma3_surfaces[i].handle);
    gma3_tested=false;gma3_ready=false;gma3_texture_ready=false;gma3_async_ready=false;gma3_blend_caps=0;gma3_decal_ready=false;gma3_mip_ready=false;gma3_dual_ready=false;gma3_dual_mip_ready=false;gma3_video_ready=false;
}
GMA_LOCKED(gma3_locked_probe,(gfx3d_info_t *i),gma3_probe(i))
GMA_LOCKED(gma3_locked_video_upload,(uint32_t h,const void *p,uint32_t pitch,uint32_t cap),gma3_video_upload_bounded(h,p,pitch,cap))
GMA_LOCKED(gma3_locked_video_draw,(uint32_t s,uint32_t t,const gfx_rect_t *d,const gfx_rect_t *c,uint32_t *f),gma3_video_draw(s,t,d,c,f))
GMA_LOCKED(gma3_locked_create,(const gfx3d_surface_desc_t *d,uint32_t *h),gma3_create(d,h))
GMA_LOCKED(gma3_locked_destroy,(uint32_t h),gma3_destroy(h))
GMA_LOCKED(gma3_locked_upload,(uint32_t h,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r),gma3_upload(h,p,pitch,r))
GMA_LOCKED(gma3_locked_upload_region,(uint32_t h,const uint32_t *p,uint32_t pitch,uint32_t x,uint32_t y,uint32_t w,uint32_t height),gma3_upload_region(h,p,pitch,x,y,w,height))
GMA_LOCKED(gma3_locked_mip,(uint32_t h,uint32_t l,const uint32_t *p,uint32_t pitch),gma3_upload_mip(h,l,p,pitch))
GMA_LOCKED(gma3_locked_download,(uint32_t h,uint32_t *p,uint32_t pitch,const gfx_rect_t *r),gma3_download(h,p,pitch,r))
GMA_LOCKED(gma3_locked_clear,(uint32_t h,uint32_t c,uint32_t *f),gma3_clear(h,c,f))
GMA_LOCKED(gma3_locked_present,(uint32_t h,const gfx_rect_t *r,uint32_t *f),gma3_present(h,r,f))
GMA_LOCKED(gma3_locked_begin,(uint32_t h,uint32_t c,float z,uint32_t f),gma3_begin(h,c,z,f))
GMA_LOCKED(gma3_locked_draw,(uint32_t h,uint32_t t,const gfx3d_vertex_t *v,uint32_t n,uint32_t f,uint32_t *o),gma3_draw(h,t,v,n,f,o))
GMA_LOCKED(gma3_locked_dual,(uint32_t h,uint32_t a,uint32_t b,const gfx3d_vertex2_t *v,uint32_t n,uint32_t f,uint32_t f2,uint32_t *o),gma3_draw_dual(h,a,b,v,n,f,f2,o))
GMA_LOCKED(gma3_locked_end,(uint32_t h,uint32_t *f),gma3_end(h,f))
GMA_LOCKED(gma3_locked_composite,(uint32_t s,uint32_t d,const gfx3d_composite_t *op,uint32_t *f),gma3_composite(s,d,op,f))
GMA_LOCKED(gma3_locked_wait,(uint32_t f),gma3_wait(f))
GMA_LOCKED(gma3_locked_test,(uint32_t *f),gma3_selftest(f))
GMA_LOCKED(gma3_locked_depth_up,(uint32_t h,const uint16_t *p,uint32_t pitch,const gfx_rect_t *r),gma3_depth_upload(h,p,pitch,r))
GMA_LOCKED(gma3_locked_depth_down,(uint32_t h,uint16_t *p,uint32_t pitch,const gfx_rect_t *r),gma3_depth_download(h,p,pitch,r))
static void gma3_locked_reset(void) {
    kmutex_lock(&gma_engine_mutex);gma3_reset();kmutex_unlock(&gma_engine_mutex);
}
static bool gma3_register(void) {
    static const gfx3d_driver_ops_t ops={
        .abi_version=BK_GFX3D_DRIVER_ABI_VERSION,.descriptor_size=sizeof(gfx3d_driver_ops_t),
        .name="intel_852_855_3d",.priority=235,.capabilities=GMA3_CAPS,
        .probe=gma3_locked_probe,.reset=gma3_locked_reset,.surface_create=gma3_locked_create,
        .surface_destroy=gma3_locked_destroy,.surface_upload=gma3_locked_upload,
        .surface_download=gma3_locked_download,.surface_clear=gma3_locked_clear,
        .surface_present=gma3_locked_present,.begin=gma3_locked_begin,.draw_triangles=gma3_locked_draw,
        .surface_composite=gma3_locked_composite,
        .end=gma3_locked_end,.wait_fence=gma3_locked_wait,.selftest=gma3_locked_test,
        .surface_upload_region=gma3_locked_upload_region,
        .depth_upload=gma3_locked_depth_up,.depth_download=gma3_locked_depth_down,
        .surface_upload_mip=gma3_locked_mip,.draw_triangles_dual=gma3_locked_dual,
        .video_upload=gma3_locked_video_upload,.video_draw=gma3_locked_video_draw};
    return gfx3d_register_driver(&ops);
}
