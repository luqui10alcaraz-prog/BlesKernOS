/* Optional i85x physical cursor. Register/format/pipe/position definitions:
 * Linux v6.12 intel_cursor{,_regs}.h/.c (see phase-2 report). Never select this
 * path for i830/desktop 8xx or later GMA just from a generation number.
 * Disabled in normal builds: register readback is not a physical pixel test.
 */
#define GMA_CUR_CTL  0x70080U
#define GMA_CUR_BASE 0x70084U
#define GMA_CUR_POS  0x70088U
#define GMA_CUR_ARGB64 0x27U
static struct {
    void *raw;
    uint32_t *pixels,physical,control,position;
    uint32_t saved_ctl,saved_base,saved_pos;
    uint16_t hot_x,hot_y;
    bool defined,visible,saved,failed;
} gma_cursor;
static bool gma_cursor_eligible(void) {
    return INTEL_GMA_HW_CURSOR && g_gma.active && !g_gma.dma_fault &&
        g_gma.chip && g_gma.chip->id==0x3582U && g_gma.chip->generation==2U &&
        !gma_cursor.failed;
}
static bool gma_cursor_frame(void) {
    uint32_t dsl=g_gma.pipe_b?0x71000U:0x70000U;
    if(!(gma_read(dsl+8U)&(1U<<31)))return false;
    uint32_t before=gma_read(dsl)&0xFFFFFU,frames=0;
    for(uint32_t i=0;i<GMA_TIMEOUT;i++) {
        uint32_t now=gma_read(dsl)&0xFFFFFU;
        if(now<before && ++frames==2U)return true;
        before=now;
    }
    return false;
}
static bool gma_cursor_apply(void) {
    uint32_t ctl=gma_cursor.visible?gma_cursor.control:0U;
    /* CNTR -> POS -> BASE arms position on both early cursor variants. */
    gma_write(GMA_CUR_CTL,ctl);
    gma_write(GMA_CUR_POS,gma_cursor.position);
    gma_write(GMA_CUR_BASE,gma_cursor.physical);
    return (gma_read(GMA_CUR_CTL)&0x30000027U)==ctl &&
        gma_read(GMA_CUR_BASE)==gma_cursor.physical;
}
static void gma_cursor_restore(void) {
    if(!gma_cursor.saved)return;
    gma_write(GMA_CUR_CTL,gma_cursor.saved_ctl);
    gma_write(GMA_CUR_POS,gma_cursor.saved_pos);
    gma_write(GMA_CUR_BASE,gma_cursor.saved_base);
    (void)gma_read(GMA_CUR_BASE);
    gma_cursor.saved=false;gma_cursor.defined=false;gma_cursor.visible=false;
    /* Keep the single physical allocation pinned for the module lifetime:
     * display updates latch at vblank independently of render-ring idleness. */
}
static bool gma_cursor_define(const uint32_t *argb,uint16_t w,uint16_t h,
                               uint16_t hot_x,uint16_t hot_y) {
    if(!gma_cursor_eligible() || !argb || !w || !h || w>64 || h>64 || hot_x>=w || hot_y>=h)return false;
    if(!gma_cursor.raw) {
        gma_cursor.raw=kmalloc(64U*64U*4U+4095U);
        if(!gma_cursor.raw)return false;
        (void)mm_set_allocation_owner(gma_cursor.raw,0U);
        gma_cursor.pixels=(uint32_t *)(((uintptr_t)gma_cursor.raw+4095U)&~(uintptr_t)4095U);
        gma_cursor.physical=gma_cursor_physical(gma_cursor.pixels);
    }
    if(!gma_cursor.saved) {
        gma_cursor.saved_ctl=gma_read(GMA_CUR_CTL);gma_cursor.saved_pos=gma_read(GMA_CUR_POS);
        gma_cursor.saved_base=gma_read(GMA_CUR_BASE);gma_cursor.saved=true;
        if((gma_cursor.saved_ctl&0x27U) &&
           ((gma_cursor.saved_ctl>>28)&3U)!=(g_gma.pipe_b?1U:0U))goto fail;
    }
    gma_write(GMA_CUR_CTL,0);gma_write(GMA_CUR_BASE,gma_cursor.physical);
    if(!gma_cursor_frame())goto fail;
    kmemset(gma_cursor.pixels,0,64U*64U*4U);
    for(uint32_t y=0;y<h;y++)for(uint32_t x=0;x<w;x++) {
        uint32_t p=argb[y*w+x],a=p>>24,out=a<<24;
        for(unsigned shift=0;shift<24;shift+=8)
            out|=((((p>>shift)&255U)*a+127U)/255U)<<shift;
        gma_cursor.pixels[y*64U+x]=out;
    }
    gma_cursor_flush();
    gma_cursor.hot_x=hot_x;gma_cursor.hot_y=hot_y;
    gma_cursor.control=GMA_CUR_ARGB64|(g_gma.pipe_b?(1U<<28):0U);
    gma_cursor.defined=true;
    if(!gma_cursor_apply())goto fail;
    kprintf("[INTELGMA:CURSOR] experimental 64x64 ARGB physical=%x pipe=%c\n",
            gma_cursor.physical,g_gma.pipe_b?'B':'A');
    return true;
fail:
    gma_cursor_restore();gma_cursor.failed=true;
    kprintf("[INTELGMA:CURSOR] frame/readback failed; software cursor\n");return false;
}
static bool gma_cursor_move(int x,int y) {
    if(!gma_cursor.defined || !gma_cursor_eligible())return false;
    int64_t dx=(int64_t)x-gma_cursor.hot_x,dy=(int64_t)y-gma_cursor.hot_y;
    if(dx<-32767 || dx>32767 || dy<-32767 || dy>32767) {
        gma_cursor_restore();return false;
    }
    gma_cursor.position=(dx<0?(1U<<15)|(uint32_t)-dx:(uint32_t)dx)|
        (dy<0?(1U<<31)|((uint32_t)-dy<<16):((uint32_t)dy<<16));
    if(gma_cursor_apply())return true;
    gma_cursor_restore();gma_cursor.failed=true;return false;
}
static bool gma_cursor_show(bool visible) {
    if(!gma_cursor.defined || !gma_cursor_eligible())return false;
    gma_cursor.visible=visible;
    if(gma_cursor_apply())return true;
    gma_cursor_restore();gma_cursor.failed=true;return false;
}
GMA_LOCKED(gma_cursor_locked_define,(const uint32_t *p,uint16_t w,uint16_t h,uint16_t x,uint16_t y),gma_cursor_define(p,w,h,x,y))
GMA_LOCKED(gma_cursor_locked_move,(int x,int y),gma_cursor_move(x,y))
GMA_LOCKED(gma_cursor_locked_show,(bool visible),gma_cursor_show(visible))
