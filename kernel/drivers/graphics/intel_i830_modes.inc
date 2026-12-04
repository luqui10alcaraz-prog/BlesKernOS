/* The 852/855 VBIOS owns panel timings. Use its actual mode numbers and
 * revalidate scanout against MMIO after each switch. */
#define GMA_VBE_MODE_LIMIT 96U
#define GMA_VBE_LIST_LIMIT 512U
#define GMA_VBE_OK 0x004FU
#define GMA_VBE_LFB 0x4000U
#define GMA_VBE_NUMBER_MASK 0x01FFU

typedef struct {
    gfx_info_t info;
    uint16_t number;
} gma_vbe_mode_t;

static gma_vbe_mode_t gma_vbe_modes[GMA_VBE_MODE_LIMIT];
static uint32_t gma_vbe_count;
static bool gma_vbe_probed;
static uint16_t gma_vbe_current;
static uint8_t *const gma_vbe_buffer=(uint8_t *)(uintptr_t)X86_VBE_BUFFER;

static uint16_t gma_vbe_u16(unsigned offset) {
    return (uint16_t)(gma_vbe_buffer[offset] | (uint16_t)gma_vbe_buffer[offset+1U]<<8U);
}

static bool gma_vbe_allowed(void) {
    return g_gma.active && !g_gma.dma_fault && g_gma.chip->id==0x3582U &&
           smp_online_cpu_count()==1U;
}

static bool gma_vbe_equal(const gfx_info_t *a,const gfx_info_t *b) {
    return a->width==b->width && a->height==b->height && a->bpp==b->bpp;
}

static bool gma_vbe_query(uint16_t number,gfx_info_t *info) {
    kmemset(gma_vbe_buffer,0,256U);
    if((uint16_t)x86_vbe_int10(0x4F01U,0,number,0)!=GMA_VBE_OK ||
       (gma_vbe_u16(0)&0x0099U)!=0x0099U || gma_vbe_buffer[24]!=1U)
        return false;
    uint16_t w=gma_vbe_u16(18),h=gma_vbe_u16(20),pitch=gma_vbe_u16(16);
    uint8_t bpp=gma_vbe_buffer[25];
    if((bpp!=8U && bpp!=16U && bpp!=32U) ||
       gma_vbe_buffer[27]!=(bpp==8U ? 4U : 6U) ||
       !w || !h || w>2048U || h>2048U)return false;
    uint32_t minimum=(uint32_t)w*(bpp/8U);
    if(pitch<minimum || pitch>32768U)return false;
    uint32_t fb=(uint32_t)gma_vbe_u16(40) | (uint32_t)gma_vbe_u16(42)<<16U;
    if(fb<g_gma.aperture_base ||
       (uint64_t)(fb-g_gma.aperture_base)+(uint64_t)pitch*h>g_gma.aperture_size)
        return false;
    *info=(gfx_info_t){GFX_MODE_INTEL_GMA9XX,fb,w,h,pitch,bpp};
    return true;
}

static void gma_vbe_probe(void) {
    if(gma_vbe_probed)return;
    gma_vbe_probed=true;
    uint32_t current=x86_vbe_int10(0x4F03U,0,0,0);
    if((uint16_t)current!=GMA_VBE_OK)return;
    uint16_t active=(uint16_t)((current>>16U)&GMA_VBE_NUMBER_MASK);
    /* Some VBE 2 BIOSes return only the mode number. Accept that form only
     * when it agrees with the LFB that Stage 2 successfully enabled. */
    if(!((current>>16U)&GMA_VBE_LFB) && active!=mm_boot_vesa_read16(15U))return;
    gfx_info_t boot;
    if(!gma_vbe_query(active,&boot) || !gma_vbe_equal(&boot,&g_gma.mode))return;

    kmemset(gma_vbe_buffer,0,512U);
    kmemcpy(gma_vbe_buffer,"VBE2",4U);
    if((uint16_t)x86_vbe_int10(0x4F00U,0,0,0)!=GMA_VBE_OK ||
       kmemcmp(gma_vbe_buffer,"VESA",4U)!=0 || gma_vbe_u16(4)<0x0200U)
        return;
    uint32_t address=((uint32_t)gma_vbe_u16(16)<<4U)+gma_vbe_u16(14);
    if(address<0x1000U || address>0xFFFFEU)return;

    /* Firmware may put the list inside the controller-info output buffer,
     * which is reused for mode queries. Copy the whole list first. */
    uint16_t numbers[GMA_VBE_LIST_LIMIT];
    uint32_t n=0;
    for(;n<GMA_VBE_LIST_LIMIT && address<=0xFFFFEU;n++,address+=2U) {
        const volatile uint8_t *entry=(const volatile uint8_t *)(uintptr_t)address;
        uint16_t number=(uint16_t)(entry[0] | (uint16_t)entry[1]<<8U);
        if(number==0xFFFFU)break;
        numbers[n]=number;
    }
    if(n==GMA_VBE_LIST_LIMIT || address>0xFFFFEU)return;
    gma_vbe_current=active;
    gma_vbe_modes[gma_vbe_count++]=(gma_vbe_mode_t){boot,active};
    for(uint32_t i=0;i<n && gma_vbe_count<GMA_VBE_MODE_LIMIT;i++) {
        uint16_t number=numbers[i];
        gfx_info_t candidate;
        if(number<0x0100U || number>GMA_VBE_NUMBER_MASK || number==active ||
           !gma_vbe_query(number,&candidate))continue;
        uint32_t j=0;
        while(j<gma_vbe_count && !gma_vbe_equal(&candidate,&gma_vbe_modes[j].info))j++;
        if(j==gma_vbe_count)
            gma_vbe_modes[gma_vbe_count++]=(gma_vbe_mode_t){candidate,number};
    }
}

static bool gma_list(gfx_display_mode_t *modes,uint32_t max,uint32_t *count) {
    if(count)*count=0;
    if(!g_gma.active)return false;
    bool allowed=gma_vbe_allowed();
    if(allowed)gma_vbe_probe();
    uint32_t total=allowed && gma_vbe_count ? gma_vbe_count : 1U;
    if(count)*count=modes && max<total ? max : total;
    for(uint32_t i=0;modes && i<max && i<total;i++) {
        const gfx_info_t *mode=allowed && gma_vbe_count ?
            &gma_vbe_modes[i].info : &g_gma.mode;
        modes[i]=(gfx_display_mode_t){mode->width,mode->height,mode->bpp};
    }
    return true;
}

static bool gma_vbe_apply(gma_vbe_mode_t mode,gfx_info_t *next) {
    if((uint16_t)x86_vbe_int10(0x4F02U,mode.number|GMA_VBE_LFB,0,0)!=GMA_VBE_OK)
        return false;
    uint32_t current=x86_vbe_int10(0x4F03U,0,0,0);
    if((uint16_t)current!=GMA_VBE_OK || ((current>>16U)&GMA_VBE_NUMBER_MASK)!=mode.number ||
       !gma_vbe_query(mode.number,next) || !gma_vbe_equal(next,&mode.info) ||
       !gma_adopt_display_plane(next) || !gma_vbe_equal(next,&mode.info) ||
       !vesa_attach_lfb(next,next->framebuffer,next->width,next->height,next->pitch,next->bpp))
        return false;
    if(next->bpp==8U) {
        /* Same six-bit RGB332 palette as the Stage 2 BIOS path. Some laptop
         * BIOSes do not accept writes to the VGA DAC ports in LFB modes. */
        for(uint32_t i=0;i<256U;i++) {
            gma_vbe_buffer[i*4U]=(uint8_t)((i&3U)*21U);
            gma_vbe_buffer[i*4U+1U]=(uint8_t)(((i>>2U)&7U)*9U);
            gma_vbe_buffer[i*4U+2U]=(uint8_t)(((i>>5U)&7U)*9U);
            gma_vbe_buffer[i*4U+3U]=0;
        }
        if((uint16_t)x86_vbe_int10(0x4F09U,0,256U,0)!=GMA_VBE_OK)return false;
    }
    next->mode=GFX_MODE_INTEL_GMA9XX;
    return true;
}

static bool gma_set_mode(gfx_info_t *info,uint16_t w,uint16_t h,uint8_t bpp) {
    if(!g_gma.active)return false;
    gfx_info_t wanted={.width=w,.height=h,.bpp=bpp};
    if(gma_vbe_equal(&wanted,&g_gma.mode)) {
        if(info)*info=g_gma.mode;
        return true;
    }
    if(!gma_vbe_allowed())return false;
    gma_vbe_probe();
    const gma_vbe_mode_t *target=NULL;
    const gma_vbe_mode_t *previous=NULL;
    for(uint32_t i=0;i<gma_vbe_count;i++) {
        if(gma_vbe_equal(&wanted,&gma_vbe_modes[i].info))target=&gma_vbe_modes[i];
        if(gma_vbe_modes[i].number==gma_vbe_current)previous=&gma_vbe_modes[i];
    }
    if(!target || !previous)return false;

    /* Stop DMA and return the aperture to the BIOS before touching timings. */
    gma_disable();
    g_gma.active=true;
    if(g_gma.dma_fault)return false;
    g_gma.pending=false;
    g_gma.surface_accel=false;
    gfx_info_t next;
    bool changed=gma_vbe_apply(*target,&next);
    if(!changed && !gma_vbe_apply(*previous,&next)) {
        g_gma.active=false;
        kprintf("[INTELGMA:MODE] VBE fallo y no pudo restaurar %x\n",previous->number);
        return false;
    }
    g_gma.mode=next;
    if(changed)gma_vbe_current=target->number;
    if(next.bpp==16U || next.bpp==32U)(void)gma_init_ring();
    if(info)*info=next;
    return changed;
}

GMA_LOCKED(gma_locked_list,(gfx_display_mode_t *m,uint32_t max,uint32_t *n),gma_list(m,max,n))
GMA_LOCKED(gma_locked_set_mode,(gfx_info_t *i,uint16_t w,uint16_t h,uint8_t bpp),gma_set_mode(i,w,h,bpp))
