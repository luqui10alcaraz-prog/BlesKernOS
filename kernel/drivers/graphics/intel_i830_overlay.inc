/* Gen2 overlay preparation only: no overlay MMIO, no flip submission.
 * Register field layout cross-checked against Linux v3.10 i915
 * intel_overlay.c and i915_drv.c (i85x requires physical register page).
 * Video offsets are GGTT, NOT physical addresses. The eventual register
 * page needs separate physical DMA ownership and explicit flip retirement.
 * Only conservative SD progressive packed 4:2:2 is admitted here.
 */
#ifndef INTEL_GMA_OVERLAY_PREP_TEST
#define INTEL_GMA_OVERLAY_PREP_TEST 0
#endif

typedef struct {
    uint32_t width,height,pitch,bytes,pages;
} gma_overlay_layout_t;

/* Memory-backed register words through source height. Not a complete
 * register image: scaling coefficients, key, CSC and command remain unset.
 * Never submit this structure to the hardware. */
typedef struct {
    uint32_t y0,y1,u0,v0,u1,v1,stride;
    uint32_t y_phase,uv_phase,h_phase,initial_phase;
    uint32_t destination_position,destination_size,source_width,source_fetch,source_height;
} gma_overlay_geometry_t;
typedef char gma_overlay_geometry_size[(sizeof(gma_overlay_geometry_t)==64U)?1:-1];
typedef char gma_overlay_stride_offset[(__builtin_offsetof(gma_overlay_geometry_t,stride)==0x18U)?1:-1];
typedef char gma_overlay_window_offset[(__builtin_offsetof(gma_overlay_geometry_t,destination_position)==0x2cU)?1:-1];

typedef struct {
    gma_overlay_layout_t layout;
    uint32_t handles[2];
    uint8_t uploaded;
} gma_overlay_buffers_t;

static bool gma_overlay_layout(uint32_t w,uint32_t h,gma_overlay_layout_t *l) {
    if(!l)return false;
    *l=(gma_overlay_layout_t){0};
    /* Narrow policy, not a claim about the maximum silicon dimensions.
     * No odd-width chroma pairs, interlacing or HDTV yet. */
    if(w<4U || w>720U || (w&1U) || h<2U || h>576U)return false;
    uint32_t pitch=ALIGN_UP(w*2U,64U);
    *l=(gma_overlay_layout_t){w,h,pitch,pitch*h,ALIGN_UP(pitch*h,4096U)/4096U};
    return true;
}
static bool gma_overlay_release(gma_overlay_buffers_t *b) {
    if(!b)return false;
    bool ok=true;
    for(unsigned i=0;i<2;i++)if(b->handles[i]){
        if(gma3_destroy(b->handles[i])){b->handles[i]=0;b->uploaded&=~(1U<<i);}
        else ok=false;
    }
    if(ok)*b=(gma_overlay_buffers_t){0};
    return ok;
}
static bool gma_overlay_reserve(gma_overlay_buffers_t *b,uint32_t w,uint32_t h) {
    gma_overlay_layout_t l;
    if(!b || b->handles[0] || b->handles[1] || !gma_overlay_layout(w,h,&l))return false;
    b->layout=l;b->uploaded=0;
    /* Private non-POT 2D allocations: each word stores two YUV pixels.
     * Shared arena tracks pages; neither is exposed as a public surface. */
    gfx3d_surface_desc_t d={(uint16_t)(w/2U),(uint16_t)h,GFX3D_FORMAT_XRGB8888,GFX3D_SURFACE_DYNAMIC};
    if(gma3_allocate(&d,&b->handles[0],true) &&
       gma3_allocate(&d,&b->handles[1],true))return true;
    (void)gma_overlay_release(b);return false;
}
static bool gma_overlay_upload(gma_overlay_buffers_t *b,unsigned index,
                               const void *data,uint32_t pitch,uint32_t capacity) {
    if(!b || index>1U || !data)return false;
    gma3_surface *s=gma3_get(b->handles[index]);
    const gma_overlay_layout_t *l=&b->layout;
    uint32_t row=l->width*2U;
    if(!s || !s->blit_only || s->w*4U!=row || s->h!=l->height || s->pitch!=l->pitch ||
       !row || pitch<row || (uint64_t)(l->height-1U)*pitch+row>capacity ||
       (uint64_t)(l->height-1U)*pitch+row>0x7fffffffU || !gma3_sync())return false;
    if(pitch==row && s->pitch==row)kmemcpy((void *)(g_gma.aperture+s->offset),data,l->bytes);
    else for(unsigned y=0;y<l->height;y++)
        kmemcpy((void *)(g_gma.aperture+s->offset+y*s->pitch),
                (const uint8_t *)data+y*pitch,row);
    b->uploaded|=1U<<index;return true;
}
static bool gma_overlay_geometry(const gma_overlay_buffers_t *b,const gfx_rect_t *dst,
                                 uint32_t screen_w,uint32_t screen_h,gma_overlay_geometry_t *out) {
    if(!out)return false;
    *out=(gma_overlay_geometry_t){0};
    if(!b || b->uploaded!=3U || !dst || dst->x<0 || dst->y<0 || dst->w<=0 || dst->h<=0 ||
       screen_w>2048U || screen_h>2048U ||
       (uint64_t)(uint32_t)dst->x+(uint32_t)dst->w>screen_w ||
       (uint64_t)(uint32_t)dst->y+(uint32_t)dst->h>screen_h)return false;
    gma3_surface *a=gma3_get(b->handles[0]),*c=gma3_get(b->handles[1]);
    const gma_overlay_layout_t *l=&b->layout;
    if(!a || !c || a==c || a->pitch!=l->pitch || c->pitch!=l->pitch ||
       a->w*2U!=l->width || c->w*2U!=l->width || a->h!=l->height || c->h!=l->height ||
       a->pages<l->pages || c->pages<l->pages || (a->offset&4095U) || (c->offset&4095U))return false;
    /* Gen2 fetch granularity is 32 bytes, encoded as (blocks - 1)*4.
     * Page-aligned frame bases simplify the first/last burst calculation. */
    out->y0=a->offset;out->y1=c->offset;out->stride=l->pitch;
    out->destination_position=((uint32_t)dst->y<<16)|(uint32_t)dst->x;
    out->destination_size=((uint32_t)dst->h<<16)|(uint32_t)dst->w;
    out->source_width=l->width;out->source_height=l->height;
    out->source_fetch=(((l->width*2U+31U)/32U)-1U)*4U;
    return true;
}
/* Register preparation only: command and destination key enable remain
 * clear. Historical horizontal tables; vertical tables left zero as in
 * the reference driver. Never publish this page to hardware yet. */
#include "intel_i830_overlay_coeffs.h"
typedef struct {
    gma_overlay_geometry_t geometry;
    uint32_t yscale,uvscale;
    uint32_t color0,color1,key,keymask,source_key_hi,source_key_lo,source_key_enable,config,command;
    uint32_t reserved[(0xa4U-0x6cU)/4U];
    uint32_t vscale;
    uint8_t reserved_a[0x300U-0xa8U];
    uint16_t y_hcoeff[17U*5U];
    uint8_t reserved_b[0x600U-0x300U-17U*5U*2U];
    uint16_t uv_hcoeff[17U*3U];
    uint8_t tail[4096U-0x600U-17U*3U*2U];
} gma_overlay_reg_page_t;
typedef char gma_overlay_reg_size[(sizeof(gma_overlay_reg_page_t)==4096U)?1:-1];
typedef char gma_overlay_reg_y[(__builtin_offsetof(gma_overlay_reg_page_t,yscale)==0x40U)?1:-1];
typedef char gma_overlay_reg_v[(__builtin_offsetof(gma_overlay_reg_page_t,vscale)==0xa4U)?1:-1];

typedef char gma_overlay_reg_color[(__builtin_offsetof(gma_overlay_reg_page_t,color0)==0x48U)?1:-1];
typedef char gma_overlay_reg_config[(__builtin_offsetof(gma_overlay_reg_page_t,config)==0x64U)?1:-1];
typedef char gma_overlay_reg_command[(__builtin_offsetof(gma_overlay_reg_page_t,command)==0x68U)?1:-1];
typedef char gma_overlay_reg_ycoeff[(__builtin_offsetof(gma_overlay_reg_page_t,y_hcoeff)==0x300U)?1:-1];
typedef char gma_overlay_reg_uvcoeff[(__builtin_offsetof(gma_overlay_reg_page_t,uv_hcoeff)==0x600U)?1:-1];
typedef struct {
    void *raw;
    gma_overlay_reg_page_t *page;
    uint32_t physical;
} gma_overlay_reg_storage_t;

static bool gma_overlay_reg_alloc(gma_overlay_reg_storage_t *r) {
    if(!r || r->raw)return false;
    *r=(gma_overlay_reg_storage_t){0};
    void *raw=kmalloc(8192U);
    if(!raw)return false;
    uintptr_t address=(uintptr_t)raw;
    /* Same supervisor identity-heap contract as the existing Gen2 HWS.
     * Never pass a process virtual pointer or a GGTT offset here. */
    if((uint64_t)address>0xffffe000ULL ||
       !mm_set_allocation_owner(raw,0U) ||
       !mm_set_allocation_subsystem(raw,MM_SUBSYSTEM_DRIVER)){
        kfree(raw);return false;
    }
    uintptr_t aligned=(address+4095U)&~(uintptr_t)4095U;
    r->raw=raw;r->page=(gma_overlay_reg_page_t *)aligned;r->physical=(uint32_t)aligned;
    kmemset(r->page,0,4096U);
    return true;
}
static void gma_overlay_reg_release(gma_overlay_reg_storage_t *r) {
    /* Only valid for this preparation phase: nothing ever submits the page.
     * Future active DMA must require confirmed stop/flip retirement first. */
    if(!r)return;
    if(r->raw)kfree(r->raw);
    *r=(gma_overlay_reg_storage_t){0};
}
static uint32_t gma_overlay_scale_word(uint32_t x,uint32_t y) {
    return ((y&4095U)<<20)|((x>>12)<<16)|((x&4095U)<<3);
}
static bool gma_overlay_build_regs(gma_overlay_reg_storage_t *r,const gma_overlay_buffers_t *b,
                                   const gfx_rect_t *dst,uint32_t sw,uint32_t sh) {
    if(!r || !r->raw || !r->page)return false;
    kmemset(r->page,0,4096U); /* Failed builds leave a disabled blank page. */
    gma_overlay_geometry_t geom;
    if(!gma_overlay_geometry(b,dst,sw,sh,&geom))return false;
    uint32_t w=b->layout.width,h=b->layout.height,dw=(uint32_t)dst->w,dh=(uint32_t)dst->h;
    /* Conservative 1/4..4x policy and minimum dimensions for filter taps.
     * Packed 422 has horizontal chroma subsampling 2, vertical 1. */
    if(w<20U || h<12U || dw<2U || dh<2U ||
       w>dw*4U || h>dh*4U || dw>w*4U || dh>h*4U)return false;
    uint32_t x=((w-1U)<<12)/dw,y=((h-1U)<<12)/dh;
    uint32_t ux=x/2U;
    x=ux*2U; /* exact luma/chroma horizontal ratio */
    r->page->geometry=geom;
    r->page->yscale=gma_overlay_scale_word(x,y);
    r->page->uvscale=gma_overlay_scale_word(ux,y);
    r->page->vscale=((y>>12)<<16)|(y>>12);
    /* SD BT.601 CSC enabled (bit5=0, bypass=0), 8-bit output.
     * Reference defaults for limited-range YUV; physical colors unverified. */
    r->page->color0=(75U<<18)|((uint32_t)-19&255U);
    r->page->color1=146U;
    r->page->config=(1U<<3)|(g_gma.pipe_b?(1U<<18):0U);
    kmemcpy(r->page->y_hcoeff,gma_overlay_y_hcoeff,sizeof(gma_overlay_y_hcoeff));
    kmemcpy(r->page->uv_hcoeff,gma_overlay_uv_hcoeff,sizeof(gma_overlay_uv_hcoeff));
    return true;
}
/* Prospective flip lifecycle. No MMIO backend yet. Only a future confirmed
 * overlay completion event may retire a token; ring idle alone is not
 * evidence that scanout stopped reading a frame. All calls under engine lock.
 * The low-level allocation/upload helpers remain preparation-only. */
enum {GMA_OV_STOPPED,GMA_OV_ACTIVE,GMA_OV_FLIP_PENDING,GMA_OV_STOP_PENDING,GMA_OV_QUARANTINE};
typedef struct {
    uint32_t serial,pending;
    uint8_t state,visible,next,valid;
} gma_overlay_lifetime_t;
static bool gma_overlay_writable(const gma_overlay_lifetime_t *s,unsigned i) {
    return s && i<2U && (s->state==GMA_OV_STOPPED ||
        (s->state==GMA_OV_ACTIVE && i!=s->visible));
}
static bool gma_overlay_releasable(const gma_overlay_lifetime_t *s) {
    return s && s->state==GMA_OV_STOPPED && !s->pending;
}
static bool gma_overlay_begin_flip(gma_overlay_lifetime_t *s,unsigned i,uint32_t *token) {
    if(token)*token=0;
    if(!token || !gma_overlay_writable(s,i) || !(s->valid&(1U<<i)) ||
       s->pending || s->serial>=0xfffffffeU)return false; /* reserve one stop token */
    s->pending=++s->serial;s->next=(uint8_t)i;s->state=GMA_OV_FLIP_PENDING;
    *token=s->pending;return true;
}
static bool gma_overlay_begin_stop(gma_overlay_lifetime_t *s,uint32_t *token) {
    if(token)*token=0;
    if(!s || !token || s->state!=GMA_OV_ACTIVE || s->pending || s->serial==0xffffffffU)return false;
    s->pending=++s->serial;s->state=GMA_OV_STOP_PENDING;*token=s->pending;return true;
}
static bool gma_overlay_complete(gma_overlay_lifetime_t *s,uint32_t token,bool confirmed) {
    if(!s || !token || token!=s->pending ||
       (s->state!=GMA_OV_FLIP_PENDING && s->state!=GMA_OV_STOP_PENDING))return false;
    if(!confirmed){s->state=GMA_OV_QUARANTINE;return false;}
    if(s->state==GMA_OV_FLIP_PENDING){s->visible=s->next;s->state=GMA_OV_ACTIVE;}
    else {s->visible=0;s->valid=0;s->state=GMA_OV_STOPPED;}
    s->pending=0;return true;
}
static bool gma_overlay_lifetime_selftest(void) {
    gma_overlay_lifetime_t s={0};uint32_t a=0,b=0,c=0;
    if(!gma_overlay_releasable(&s) || !gma_overlay_writable(&s,0) ||
       gma_overlay_begin_flip(&s,0,&a))return false;
    s.valid=3;
    if(!gma_overlay_begin_flip(&s,0,&a) || gma_overlay_writable(&s,1) ||
       gma_overlay_releasable(&s) || !gma_overlay_complete(&s,a,true) ||
       gma_overlay_writable(&s,0) || !gma_overlay_writable(&s,1))return false;
    if(!gma_overlay_begin_flip(&s,1,&b) || gma_overlay_complete(&s,a,true) ||
       !gma_overlay_complete(&s,b,true) || !gma_overlay_writable(&s,0) ||
       gma_overlay_writable(&s,1) || !gma_overlay_begin_stop(&s,&c) ||
       !gma_overlay_complete(&s,c,true) || !gma_overlay_releasable(&s))return false;
    s.valid=1;
    if(!gma_overlay_begin_flip(&s,0,&a))return false;
    return !gma_overlay_complete(&s,a,false) && !gma_overlay_releasable(&s) &&
        !gma_overlay_writable(&s,0) && !gma_overlay_complete(&s,a,true);
}
/* Session-owned resources. The transport is deliberately not a hardware
 * backend: requests describe the operation but never arm OCMD or MMIO.
 * A real transport must establish DMA coherence and overlay completion
 * before it may call session_complete. All entry points under engine lock.
 */
typedef struct {
    gma_overlay_buffers_t buffers;
    gma_overlay_reg_storage_t regs;
    gma_overlay_lifetime_t life;
    bool configured;
} gma_overlay_session_t;
typedef struct {
    uint32_t token,physical,offset;
    uint8_t index;
    bool stop;
} gma_overlay_request_t;
typedef bool (*gma_overlay_submit_t)(void *,const gma_overlay_request_t *);

static bool gma_overlay_session_close(gma_overlay_session_t *s) {
    if(!s || !gma_overlay_releasable(&s->life))return false;
    s->configured=false;s->life.valid=0;
    if(!gma_overlay_release(&s->buffers))return false;
    gma_overlay_reg_release(&s->regs);
    /* Preserve serial across close/reopen: stale callbacks cannot alias. */
    return true;
}
static bool gma_overlay_session_open(gma_overlay_session_t *s,uint32_t w,uint32_t h) {
    if(!s || !gma_overlay_releasable(&s->life) || s->life.serial>=0xfffffffeU ||
       s->regs.raw || s->buffers.handles[0] || s->buffers.handles[1] || w<20U || h<12U)return false;
    s->configured=false;s->life.valid=0;
    if(gma_overlay_reg_alloc(&s->regs) && gma_overlay_reserve(&s->buffers,w,h))return true;
    (void)gma_overlay_session_close(s);return false;
}
static bool gma_overlay_session_upload(gma_overlay_session_t *s,unsigned i,
                                        const void *data,uint32_t pitch,uint32_t cap) {
    if(!s || !s->regs.page || !gma_overlay_writable(&s->life,i))return false;
    /* Failed uploads cannot become visible, even if old pixels exist. */
    s->life.valid&=~(1U<<i);s->buffers.uploaded&=~(1U<<i);
    if(!gma_overlay_upload(&s->buffers,i,data,pitch,cap))return false;
    s->life.valid|=1U<<i;return true;
}
static bool gma_overlay_session_configure(gma_overlay_session_t *s,const gfx_rect_t *dst,
                                           uint32_t sw,uint32_t sh) {
    if(!s || !gma_overlay_releasable(&s->life))return false;
    s->configured=false;
    if(s->life.valid!=3U || !gma_overlay_build_regs(&s->regs,&s->buffers,dst,sw,sh))return false;
    s->configured=true;return true;
}
static bool gma_overlay_session_submit(gma_overlay_session_t *s,unsigned i,bool stop,
                                        gma_overlay_submit_t submit,void *context,uint32_t *token) {
    if(token)*token=0;
    if(!s || !token || !submit || !s->configured || !s->regs.page ||
       !s->regs.physical || s->regs.page->command || s->regs.page->keymask)return false;
    unsigned index=stop?s->life.visible:i;
    if(index>1U)return false;
    gma3_surface *frame=gma3_get(s->buffers.handles[index]);
    if(!frame || (index?s->regs.page->geometry.y1:s->regs.page->geometry.y0)!=frame->offset)return false;
    uint32_t t;
    if(!(stop?gma_overlay_begin_stop(&s->life,&t):gma_overlay_begin_flip(&s->life,index,&t)))return false;
    gma_overlay_request_t req={.token=t,.physical=s->regs.physical,.offset=frame->offset,
        .index=(uint8_t)index,.stop=stop};
    /* Pending state is established BEFORE invoking the backend. If it
     * reports failure, conservatively assume delivery may have occurred. */
    if(!submit(context,&req)){(void)gma_overlay_complete(&s->life,t,false);return false;}
    *token=t;return true;
}
static bool gma_overlay_session_complete(gma_overlay_session_t *s,uint32_t token,bool confirmed) {
    if(!s || !gma_overlay_complete(&s->life,token,confirmed))return false;
    if(s->life.state==GMA_OV_STOPPED){
        s->configured=false;s->buffers.uploaded=0;
        kmemset(s->regs.page,0,4096U);
    }
    return true;
}
/* Selftest transport only: validates request metadata, no device access.
 * Completion is injected separately to exercise resource ownership. */
typedef struct {
    gma_overlay_session_t *session;
    gma_overlay_request_t last;
    uint32_t count;
    bool fail;
} gma_overlay_mock_t;
static bool gma_overlay_mock_submit(void *opaque,const gma_overlay_request_t *r) {
    gma_overlay_mock_t *m=opaque;
    if(!m || !m->session || !r || !r->token)return false;
    gma_overlay_session_t *s=m->session;
    if(s->life.pending!=r->token || r->physical!=s->regs.physical ||
       r->index>1U || r->offset!=(r->index?s->regs.page->geometry.y1:s->regs.page->geometry.y0) ||
       s->life.state!=(r->stop?GMA_OV_STOP_PENDING:GMA_OV_FLIP_PENDING) ||
       gma_overlay_writable(&s->life,0) || gma_overlay_writable(&s->life,1) ||
       gma_overlay_releasable(&s->life))return false;
    m->last=*r;m->count++;return !m->fail;
}
static bool gma_overlay_session_selftest(void) {
    gma_overlay_session_t s={0};gma_overlay_mock_t m={.session=&s};
    uint8_t frame[32U*16U*2U];kmemset(frame,128,sizeof(frame));
    gfx_rect_t dst={0,0,64,32};
    uint32_t a=0,b=0,c=0;
    bool ok=gma_overlay_session_open(&s,32,16) &&
        gma_overlay_session_upload(&s,0,frame,64,sizeof(frame)) &&
        gma_overlay_session_upload(&s,1,frame,64,sizeof(frame)) &&
        gma_overlay_session_configure(&s,&dst,g_gma.mode.width,g_gma.mode.height) &&
        gma_overlay_session_submit(&s,0,false,gma_overlay_mock_submit,&m,&a) &&
        !gma_overlay_session_close(&s) &&
        !gma_overlay_session_upload(&s,1,frame,64,sizeof(frame)) &&
        gma_overlay_session_complete(&s,a,true) &&
        !gma_overlay_session_upload(&s,0,frame,64,sizeof(frame)) &&
        gma_overlay_session_upload(&s,1,frame,64,sizeof(frame)) &&
        gma_overlay_session_submit(&s,1,false,gma_overlay_mock_submit,&m,&b) &&
        !gma_overlay_session_complete(&s,a,true) &&
        gma_overlay_session_complete(&s,b,true) &&
        gma_overlay_session_submit(&s,0,true,gma_overlay_mock_submit,&m,&c) &&
        !gma_overlay_session_close(&s) &&
        gma_overlay_session_complete(&s,c,true) && m.count==3U;
    /* No DMA occurred even on a failed assertion: this private local
     * selftest alone can forcibly dispose of the simulated session. */
    s.life.state=GMA_OV_STOPPED;s.life.pending=0;
    return gma_overlay_session_close(&s)&&ok;
}
/* 852/855 ring encoding only, based on Linux v3.10 i915_reg.h and
 * intel_overlay.c. No ring writes, MMIO reads or DMA publication here.
 * First ON must use disabled OCMD, followed by enabled CONTINUE after
 * confirmed ON. OFF requires disabled OCMD and coefficient reload in
 * both CONTINUE and OFF. This is NOT the i830-specific off workaround. */
#define GMA_OV_MI_FLIP (0x11U<<23)
#define GMA_OV_MI_ON (1U<<21)
#define GMA_OV_MI_OFF (2U<<21)
#define GMA_OV_MI_WAIT ((0x03U<<23)|(1U<<16))
#define GMA_OV_FILTER_UPDATE 1U
#define GMA_OV_ISR_PENDING (1U<<9)
#define GMA_OV_STATUS_UNDERRUN (1U<<17)
enum {GMA_OV_RING_ON=1,GMA_OV_RING_FRAME,GMA_OV_RING_OFF};
typedef struct {
    uint32_t words[6];
    uint8_t count,stage;
    bool enabled_page;
} gma_overlay_packet_t;
static bool gma_overlay_encode(uint32_t physical,unsigned stage,bool reload,gma_overlay_packet_t *p) {
    if(!p)return false;
    *p=(gma_overlay_packet_t){0};
    if(!physical || (physical&4095U))return false;
    uint32_t addr=physical|((reload || stage!=GMA_OV_RING_FRAME)?GMA_OV_FILTER_UPDATE:0U);
    switch(stage){
    case GMA_OV_RING_ON:
        p->words[0]=GMA_OV_MI_FLIP|GMA_OV_MI_ON;
        p->words[1]=addr;p->words[2]=GMA_OV_MI_WAIT;p->count=4;break;
    case GMA_OV_RING_FRAME:
        p->words[0]=GMA_OV_MI_FLIP;
        p->words[1]=addr;p->words[2]=GMA_OV_MI_WAIT;p->count=4;
        p->enabled_page=true;break;
    case GMA_OV_RING_OFF:
        p->words[0]=GMA_OV_MI_FLIP;p->words[1]=addr;p->words[2]=GMA_OV_MI_WAIT;
        p->words[3]=GMA_OV_MI_FLIP|GMA_OV_MI_OFF;
        p->words[4]=addr;p->words[5]=GMA_OV_MI_WAIT;p->count=6;break;
    default:return false;
    }
    p->stage=(uint8_t)stage;return true;
}
/* Reserved driver-owned HWS DWORD (byte offset 0x80). Historical
 * i915 MI_STORE_DWORD_INDEX has opcode 0x21, length 1 and byte index.
 * Append after the overlay WAIT(s); NOOP keeps the ring qword aligned.
 * No writes to the real HWS page or ring in this preparation phase. */
#define GMA_OV_HWS_INDEX 0x20U
#define GMA_OV_MI_STORE_INDEX ((0x21U<<23)|1U)
typedef struct {
    uint32_t words[10];
    uint8_t count;
} gma_overlay_hws_packet_t;
static bool gma_overlay_attach_marker(const gma_overlay_packet_t *p,uint32_t marker,
                                      gma_overlay_hws_packet_t *out) {
    if(!out)return false;
    *out=(gma_overlay_hws_packet_t){0};
    if(!p || !marker)return false;
    if((p->stage==GMA_OV_RING_ON || p->stage==GMA_OV_RING_FRAME)){
        if(p->count!=4U || p->words[2]!=GMA_OV_MI_WAIT || p->words[3])return false;
    } else if(p->stage==GMA_OV_RING_OFF){
        if(p->count!=6U || p->words[2]!=GMA_OV_MI_WAIT || p->words[5]!=GMA_OV_MI_WAIT)return false;
    } else return false;
    kmemcpy(out->words,p->words,p->count*4U);
    out->words[p->count]=GMA_OV_MI_STORE_INDEX;
    out->words[p->count+1U]=GMA_OV_HWS_INDEX<<2;
    out->words[p->count+2U]=marker;
    out->count=p->count+4U;
    return true;
}
/* Dry-run backend: the packet is captured in RAM, never submitted.
 * An explicit completion record models retirement of the WAIT command,
 * not mere ring idle. Pending flip status must also be clear. ON is only
 * an intermediate stage and cannot release session resources. */
typedef struct {
    gma_overlay_session_t *session;
    gma_overlay_packet_t packet;
    gma_overlay_hws_packet_t submission;
    uint32_t token,offset,marker,serial;
    uint8_t index;
    bool active,failed,published;
} gma_overlay_dry_ring_t;

/* OCMD: progressive packed YUY2, selected frame buffer. The page is
 * writable only between confirmed stages. Keying remains disabled:
 * these images must never be submitted on a visible display yet. */
#define GMA_OV_OCMD_422 (8U<<10)
#define GMA_OV_OCMD_BUF1 (1U<<2)
#define GMA_OV_OCMD_ENABLE 1U
static uint32_t gma_overlay_dry_command(const gma_overlay_dry_ring_t *d) {
    return d->packet.enabled_page?
        GMA_OV_OCMD_422|GMA_OV_OCMD_ENABLE|(d->index?GMA_OV_OCMD_BUF1:0U):0U;
}
static bool gma_overlay_dry_stage(gma_overlay_dry_ring_t *d,unsigned stage,bool reload) {
    gma_overlay_session_t *s=d->session;
    if(d->published || !s->regs.page || s->regs.page->command ||
       s->regs.page->keymask || d->index>1U ||
       d->offset!=(d->index?s->regs.page->geometry.y1:s->regs.page->geometry.y0) ||
       !gma_overlay_encode(s->regs.physical,stage,reload,&d->packet))return false;
    s->regs.page->command=gma_overlay_dry_command(d);
    return true;
}
/* Model the flush-before-ring-tail ordering. 'coherent' is an injected
 * mock acknowledgement, NOT a CPU cache flush or a physical DMA fence.
 * A fresh marker identifies completion of each individual packet. */
static bool gma_overlay_dry_publish(gma_overlay_dry_ring_t *d,uint32_t token,
                                   unsigned stage,bool coherent,uint32_t *marker) {
    if(marker)*marker=0;
    if(!d || !d->session || !marker || !coherent || d->failed || d->published ||
       !token || token!=d->token || stage!=d->packet.stage || !d->packet.count ||
       d->serial==0xffffffffU || !d->session->regs.page ||
       d->session->regs.page->command!=gma_overlay_dry_command(d) ||
       d->session->regs.page->keymask)return false;
    uint32_t next=d->serial+1U;
    if(!gma_overlay_attach_marker(&d->packet,next,&d->submission))return false;
    d->marker=d->serial=next;d->published=true;*marker=d->marker;return true;
}
static bool gma_overlay_dry_submit(void *opaque,const gma_overlay_request_t *r) {
    gma_overlay_dry_ring_t *d=opaque;
    if(!d || !d->session || !r || d->token || d->failed)return false;
    gma_overlay_session_t *s=d->session;
    if(r->token!=s->life.pending || r->physical!=s->regs.physical ||
       r->index>1U || r->offset!=(r->index?s->regs.page->geometry.y1:s->regs.page->geometry.y0) ||
       s->life.state!=(r->stop?GMA_OV_STOP_PENDING:GMA_OV_FLIP_PENDING) ||
       (r->stop && !d->active))return false;
    unsigned stage=r->stop?GMA_OV_RING_OFF:(d->active?GMA_OV_RING_FRAME:GMA_OV_RING_ON);
    d->index=r->index;d->offset=r->offset;
    if(!gma_overlay_dry_stage(d,stage,false))return false;
    d->token=r->token;return true;
}
static bool gma_overlay_dry_retire(gma_overlay_dry_ring_t *d,uint32_t token,unsigned stage,
                                   uint32_t retired_marker,uint32_t isr,uint32_t status,bool fault) {
    if(!d || !d->session || d->failed || !token || token!=d->token ||
       stage!=d->packet.stage)return false;
    if(fault || (status&GMA_OV_STATUS_UNDERRUN)){
        d->failed=true;(void)gma_overlay_session_complete(d->session,token,false);return false;
    }
    if(!d->published || !retired_marker || retired_marker!=d->marker ||
       (isr&GMA_OV_ISR_PENDING))return false;
    d->published=false;d->marker=0;d->submission=(gma_overlay_hws_packet_t){0};
    /* Canonical page becomes mutable again only after retirement.
     * This reset is memory-only, not a hardware OCMD write. */
    d->session->regs.page->command=0;
    if(stage==GMA_OV_RING_ON){
        d->active=true;
        if(gma_overlay_dry_stage(d,GMA_OV_RING_FRAME,true))return true;
        d->failed=true;(void)gma_overlay_session_complete(d->session,token,false);return false;
    }
    if(!gma_overlay_session_complete(d->session,token,true))return false;
    d->active=stage!=GMA_OV_RING_OFF;d->token=0;
    d->packet=(gma_overlay_packet_t){0};return true;
}
/* Caller supplies a CPU-readable status page; the actual cache visibility
 * contract is NOT established by volatile or a compiler barrier alone. */
static bool gma_overlay_dry_poll(gma_overlay_dry_ring_t *d,uint32_t token,unsigned stage,
                                 const volatile uint32_t *hws,uint32_t dwords,
                                 uint32_t isr,uint32_t status,bool fault) {
    if(!hws || dwords<=GMA_OV_HWS_INDEX)return false;
    uint32_t marker=hws[GMA_OV_HWS_INDEX];
    return gma_overlay_dry_retire(d,token,stage,marker,isr,status,fault);
}
static bool gma_overlay_dry_selftest(void) {
    gma_overlay_session_t s={0};gma_overlay_dry_ring_t d={.session=&s};
    uint8_t frame[32U*16U*2U];kmemset(frame,128,sizeof(frame));
    gfx_rect_t dst={0,0,64,32};uint32_t t=0,marker=0;
    uint32_t mock_hws[GMA_OV_HWS_INDEX+1U]={0};
    bool ok=gma_overlay_session_open(&s,32,16) &&
        gma_overlay_session_upload(&s,0,frame,64,sizeof(frame)) &&
        gma_overlay_session_upload(&s,1,frame,64,sizeof(frame)) &&
        gma_overlay_session_configure(&s,&dst,g_gma.mode.width,g_gma.mode.height) &&
        gma_overlay_session_submit(&s,0,false,gma_overlay_dry_submit,&d,&t) &&
        d.packet.stage==GMA_OV_RING_ON && !d.packet.enabled_page &&
        gma_overlay_dry_publish(&d,t,GMA_OV_RING_ON,true,&marker) &&
        (mock_hws[GMA_OV_HWS_INDEX]=d.submission.words[6])==marker &&
        gma_overlay_dry_poll(&d,t,GMA_OV_RING_ON,mock_hws,GMA_OV_HWS_INDEX+1U,0,0,false) &&
        s.life.state==GMA_OV_FLIP_PENDING && d.packet.enabled_page &&
        s.regs.page->command==(GMA_OV_OCMD_422|1U) &&
        gma_overlay_dry_publish(&d,t,GMA_OV_RING_FRAME,true,&marker) &&
        (mock_hws[GMA_OV_HWS_INDEX]=d.submission.words[6])==marker &&
        gma_overlay_dry_poll(&d,t,GMA_OV_RING_FRAME,mock_hws,GMA_OV_HWS_INDEX+1U,0,0,false) &&
        s.life.state==GMA_OV_ACTIVE &&
        gma_overlay_session_submit(&s,0,true,gma_overlay_dry_submit,&d,&t) &&
        d.packet.count==6 && !d.packet.enabled_page &&
        gma_overlay_dry_publish(&d,t,GMA_OV_RING_OFF,true,&marker) &&
        (mock_hws[GMA_OV_HWS_INDEX]=d.submission.words[8])==marker &&
        gma_overlay_dry_poll(&d,t,GMA_OV_RING_OFF,mock_hws,GMA_OV_HWS_INDEX+1U,0,0,false) &&
        !d.active && !d.token && gma_overlay_releasable(&s.life);
    /* This local dry-run owns no real DMA. */
    s.life.state=GMA_OV_STOPPED;s.life.pending=0;
    return gma_overlay_session_close(&s)&&ok;
}
static bool gma_overlay_register_selftest(void) {
    gma_overlay_buffers_t b={0};gma_overlay_reg_storage_t r={0};
    uint8_t frame[32U*16U*2U];kmemset(frame,128,sizeof(frame));
    gfx_rect_t dst={0,0,64,32};
    bool ok=gma_overlay_reg_alloc(&r) && gma_overlay_reserve(&b,32,16) &&
        gma_overlay_upload(&b,0,frame,64,sizeof(frame)) &&
        gma_overlay_upload(&b,1,frame,64,sizeof(frame)) &&
        gma_overlay_build_regs(&r,&b,&dst,g_gma.mode.width,g_gma.mode.height);
    if(ok)ok=gma_overlay_cache_prepare(r.page,r.physical) && r.physical && !(r.physical&4095U) &&
        r.page->yscale==gma_overlay_scale_word(1984U,1920U) &&
        r.page->uvscale==gma_overlay_scale_word(992U,1920U) &&
        r.page->vscale==0U && !r.page->command && !r.page->keymask &&
        r.page->color0==((75U<<18)|237U) && r.page->color1==146U &&
        r.page->y_hcoeff[84]==0xb000U && r.page->uv_hcoeff[50]==0x3000U;
    gma_overlay_reg_release(&r);
    return gma_overlay_release(&b)&&ok;
}
static bool gma_overlay_prepare_selftest(void) {
    gma_overlay_buffers_t b={0};gma_overlay_geometry_t geom;
    uint8_t frame[16]={16,128,235,128,81,90,81,240,235,128,16,128,81,90,81,240};
    gfx_rect_t dst={0,0,8,4};
    bool ok=gma_overlay_reserve(&b,4,2) &&
        gma_overlay_upload(&b,0,frame,8,sizeof(frame)) &&
        gma_overlay_upload(&b,1,frame,8,sizeof(frame)) &&
        gma_overlay_geometry(&b,&dst,g_gma.mode.width,g_gma.mode.height,&geom);
    if(ok)for(unsigned i=0;i<2;i++){
        uint32_t off=i?geom.y1:geom.y0;
        for(unsigned y=0;y<2;y++)for(unsigned x=0;x<8;x++)
            if(g_gma.aperture[off+y*geom.stride+x]!=frame[y*8U+x])ok=false;
    }
    return gma_overlay_release(&b)&&ok;
}
