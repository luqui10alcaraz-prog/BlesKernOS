/* Gen2 GFX surfaces and dirty presentation. Included after the 3D backend:
 * allocation, ownership, bounded submission and the sleeping mutex are shared.
 * Gen2 has system memory behind GGTT, not dedicated VRAM. CPU uploads remain
 * explicit; only the final surface -> scanout copy executes in the blitter.
 */
static uint32_t gma2_staging;
#define GMA2_DAMAGE_MAX 32U
/* Exact disjoint coverage: deduplicate uploads without widening damage. If
 * fragmentation exceeds the bounded scratch list, retain the original list. */
static bool gma2_damage(const gfx_info_t *info,const gfx_rect_t *in,uint32_t n,
                         gfx_rect_t *out,uint32_t *out_count) {
    uint32_t used=0;
    if(n>GMA2_DAMAGE_MAX)return false;
    for(uint32_t i=0;i<n;i++) {
        gfx_rect_t a=in[i],pieces[GMA2_DAMAGE_MAX],next[GMA2_DAMAGE_MAX];
        if(!gma_clip(info,&a.x,&a.y,&a.w,&a.h))continue;
        pieces[0]=a;uint32_t count=1;
        for(uint32_t j=0;j<used && count;j++) {
            uint32_t take=0;gfx_rect_t b=out[j];
            for(uint32_t k=0;k<count;k++) {
                a=pieces[k];
                int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y;
                int right=a.x+a.w<b.x+b.w?a.x+a.w:b.x+b.w;
                int bottom=a.y+a.h<b.y+b.h?a.y+a.h:b.y+b.h;
                gfx_rect_t split[4];uint32_t total=0;
                if(x>=right || y>=bottom)split[total++]=a;
                else {
                    if(a.y<y)split[total++]=(gfx_rect_t){a.x,a.y,a.w,y-a.y};
                    if(bottom<a.y+a.h)split[total++]=(gfx_rect_t){a.x,bottom,a.w,a.y+a.h-bottom};
                    if(a.x<x)split[total++]=(gfx_rect_t){a.x,y,x-a.x,bottom-y};
                    if(right<a.x+a.w)split[total++]=(gfx_rect_t){right,y,a.x+a.w-right,bottom-y};
                }
                if(take+total>GMA2_DAMAGE_MAX)return false;
                for(uint32_t l=0;l<total;l++)next[take++]=split[l];
            }
            count=take;kmemcpy(pieces,next,count*sizeof(*pieces));
        }
        if(used+count>GMA2_DAMAGE_MAX)return false;
        for(uint32_t k=0;k<count;k++)out[used++]=pieces[k];
    }
    *out_count=used;return true;
}
static bool gma2_reclaim_staging(void) {
    if(!gma2_staging || !gma3_destroy(gma2_staging))return false;
    gma2_staging=0;return true;
}

static bool gma2_selftest(uint32_t scratch) {
    /* Both scratch pages were saved by the caller. Different strides and
     * nonzero coordinates catch address/pitch errors hidden by same-page BLT. */
    if(!gma_color_blt(scratch+4096U,64U,0,0,8,4,0U) ||
       !gma_copy_between(scratch,32U,scratch+4096U,64U,1,1,2,1,3,3) ||
       !gma_wait_idle()) {
        gma_stop_accel("surface selftest submit/wait");return false;
    }
    for(uint32_t y=0;y<4;y++)for(uint32_t x=0;x<8;x++) {
        uint32_t expected=(y>=1U && x>=2U && x<5U)?0xFF39A7E0U:0U;
        if(*(volatile uint32_t *)(g_gma.aperture+scratch+4096U+y*64U+x*4U)!=expected)
            return false;
    }
    return true;
}
static bool gma2_create(uint16_t width,uint16_t height,uint32_t *out) {
    if(out)*out=0;
    if(!g_gma.surface_accel)return false;
    gfx3d_surface_desc_t d={width,height,GFX3D_FORMAT_XRGB8888,GFX3D_SURFACE_DYNAMIC};
    /* Arbitrary 2D sizes need neither power-of-two texture storage nor Z16. */
    return gma3_allocate(&d,out,true);
}
static gma3_surface *gma2_get(uint32_t handle) {
    gma3_surface *s=gma3_get(handle);
    return s && s->blit_only?s:NULL;
}
static bool gma2_destroy(uint32_t handle) {
    if(!gma2_get(handle) || handle==gma2_staging)return false;
    return gma3_destroy(handle);
}
static bool gma2_upload(uint32_t handle,const uint32_t *pixels,uint32_t pitch,
                         const gfx_rect_t *rect) {
    return gma2_get(handle) && gma3_upload(handle,pixels,pitch,rect);
}
static bool gma2_blit(const gfx_info_t *info,uint32_t handle,int sx,int sy,
                       int dx,int dy,int w,int h,uint32_t *fence) {
    if(fence)*fence=0;
    gma3_surface *s=gma2_get(handle);
    if(!info || !s || !g_gma.surface_accel || !g_gma.accel || info->bpp!=32U ||
       sx<0 || sy<0 || dx<0 || dy<0 || w<=0 || h<=0 ||
       sx>=s->w || sy>=s->h || dx>=info->width || dy>=info->height ||
       w>s->w-sx || h>s->h-sy || w>info->width-dx || h>info->height-dy)return false;
    if(!gma_copy_between(s->offset,s->pitch,g_gma.fb_offset,info->pitch,
                         sx,sy,dx,dy,w,h)) {
        gma_stop_accel("surface blit");return false;
    }
    return gma3_sync(); /* Completed fence, safe destruction/upload on return. */
}
/* Bound pinned staging to 128 scanlines. Pack damage in horizontal shelves
 * to reuse space beside narrow rectangles. Submit only after CPU writes and
 * wait before reusing any part of the staging buffer. */
#define GMA2_STAGING_ROWS 128U
typedef struct {gfx_rect_t dst;uint32_t x,row,color;bool solid;} gma2_chunk;
static uint32_t gma2_batches,gma2_solid_pixels;
/* The caller owns a stable CPU frame for the duration of present. Check
 * exact 32-bit words, including alpha. A few probes reject textured areas
 * cheaply; the exhaustive check is what permits a hardware fill. */
static bool gma2_solid_rect(const uint32_t *p,uint32_t pitch,uint32_t w,uint32_t h,uint32_t *color) {
    if(w*h<4096U)return false;
    uint32_t c=p[0];
    if(p[w-1U]!=c || p[(h-1U)*pitch]!=c ||
       p[(h-1U)*pitch+w-1U]!=c || p[(h/2U)*pitch+w/2U]!=c)return false;
    for(uint32_t y=0;y<h;y++) {
        const uint32_t *row=p+y*pitch;
        for(uint32_t x=0;x<w;x++)if(row[x]!=c)return false;
    }
    *color=c;return true;
}
static bool gma2_submit_batch(const gfx_info_t *info,gma3_surface *s,
                             const gma2_chunk *chunks,uint32_t n) {
    if(!n)return gma3_sync(); /* Preserve completed-fence semantics on empty damage. */
    for(uint32_t i=0;i<n;i++) {
        const gfx_rect_t *r=&chunks[i].dst;
        bool ok=chunks[i].solid?
            gma_color_blt(g_gma.fb_offset,info->pitch,r->x,r->y,r->w,r->h,chunks[i].color):
            (s && gma_copy_between(s->offset,s->pitch,g_gma.fb_offset,info->pitch,
                             (int)chunks[i].x,(int)chunks[i].row,r->x,r->y,r->w,r->h));
        if(!ok) {
            gma_stop_accel("dirty present");return false;
        }
    }
    if(!gma3_sync())return false;
    gma2_batches++;
    return true;
}
static bool gma2_present(const gfx_info_t *info,const uint32_t *pixels,uint32_t pitch,
                          const gfx_rect_t *rects,uint32_t count) {
    if(INTEL_GMA_CPU_PRESENT || !g_gma.surface_accel || !g_gma.accel ||
       !info || !pixels || info->bpp!=32U || !info->width || !info->height ||
       pitch<info->width || (uint64_t)(info->height-1U)*pitch+info->width>0x3FFFFFFFU)
        return false;
    uint16_t rows=info->height<GMA2_STAGING_ROWS?info->height:GMA2_STAGING_ROWS;
    gma3_surface *s=gma2_get(gma2_staging);
    if(gma2_staging && (!s || s->w!=info->width || s->h!=rows)) {
        if(!gma2_reclaim_staging())return false;
        s=NULL;
    }
    gfx_rect_t full={0,0,info->width,info->height};
    if(!rects || !count){rects=&full;count=1U;}
    gfx_rect_t disjoint[GMA2_DAMAGE_MAX];uint32_t covered;
    if(gma2_damage(info,rects,count,disjoint,&covered)){rects=disjoint;count=covered;}
    gma2_chunk chunks[GMA2_DAMAGE_MAX];uint32_t used=0,row=0,col=0,shelf=0;
    for(uint32_t i=0;i<count;i++) {
        int x=rects[i].x,y=rects[i].y,w=rects[i].w,h=rects[i].h;
        if(!gma_clip(info,&x,&y,&w,&h))continue;
        uint32_t color;
        if(gma2_solid_rect(pixels+(uint32_t)y*pitch+(uint32_t)x,pitch,(uint32_t)w,(uint32_t)h,&color)) {
            if(used==GMA2_DAMAGE_MAX) {
                if(!gma2_submit_batch(info,s,chunks,used))return false;
                row=col=shelf=used=0;
            }
            chunks[used++]=(gma2_chunk){.dst={x,y,w,h},.color=color,.solid=true};
            gma2_solid_pixels+=(uint32_t)w*(uint32_t)h;
            continue;
        }
        if(!s) {
            if(!gma2_create(info->width,rows,&gma2_staging))return false;
            s=gma2_get(gma2_staging);
            if(!s)return false;
            kprintf("[INTELGMA:2D] bounded GGTT staging %ux%u (%u KiB)\n",
                    (uint32_t)s->w,(uint32_t)s->h,s->pages*4U);
        }
        while(h>0) {
            if((uint32_t)w>s->w-col) {
                row+=shelf;col=shelf=0;
            }
            if(row==rows || used==GMA2_DAMAGE_MAX) {
                if(!gma2_submit_batch(info,s,chunks,used))return false;
                row=col=shelf=used=0;
            }
            uint32_t take=(uint32_t)h<rows-row?(uint32_t)h:rows-row;
            if(!gma3_upload_region(gma2_staging,pixels+(uint32_t)y*pitch+(uint32_t)x,
                                   pitch,col,row,(uint32_t)w,take))return false;
            chunks[used++]=(gma2_chunk){.dst={x,y,w,(int)take},.x=col,.row=row};
            g_gma.upload_bytes+=(uint32_t)w*take*4U;
            if(take>shelf)shelf=take;
            col+=(uint32_t)w;y+=(int)take;h-=(int)take;
        }
    }
    if(!gma2_submit_batch(info,s,chunks,used))return false;
    g_gma.presents++;
    if(INTEL_GMA_TRACE && (g_gma.presents==1U || !(g_gma.presents&255U)))
        kprintf("[INTELGMA:TRACE] completed 2D presents=%u CPU upload bytes=%u batches=%u solid pixels=%u\n",
                g_gma.presents,g_gma.upload_bytes,gma2_batches,gma2_solid_pixels);
    return true;
}
static void gma2_reset_all(void) {
    /* Called only with an idle, disabled engine before unmapping GGTT. Do not
     * recycle handles: stale callers must not access a later allocation. */
    kmemset(gma3_surfaces,0,sizeof(gma3_surfaces));
    kmemset(gma3_pages,0,sizeof(gma3_pages));gma2_staging=0;
    gma3_tested=false;gma3_ready=false;gma3_texture_ready=false;gma3_async_ready=false;gma3_blend_caps=0;gma3_decal_ready=false;gma3_mip_ready=false;gma3_dual_ready=false;gma3_dual_mip_ready=false;gma3_video_ready=false;
    gma3_invalidate_state();
    g_gma.surface_accel=false;
}
GMA_LOCKED(gma2_locked_create,(uint16_t w,uint16_t h,uint32_t *out),gma2_create(w,h,out))
GMA_LOCKED(gma2_locked_destroy,(uint32_t h),gma2_destroy(h))
GMA_LOCKED(gma2_locked_upload,(uint32_t h,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r),gma2_upload(h,p,pitch,r))
GMA_LOCKED(gma2_locked_blit,(const gfx_info_t *i,uint32_t h,int sx,int sy,int dx,int dy,int w,int height,uint32_t *f),gma2_blit(i,h,sx,sy,dx,dy,w,height,f))
