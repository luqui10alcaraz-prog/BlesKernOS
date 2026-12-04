/*
 * Intel 852GME + GMA 9xx conservative display driver.
 *
 * The video BIOS remains responsible for clocks, pipes and panel fitting.
 * BlesKernOS adopts the active display plane, including its hardware stride
 * and aperture offset.  Indexed, RGB565 and RGB888 modes are presented by a
 * safe CPU conversion. The 16/32-bpp XY blitter is enabled only after a bounded
 * off-screen test; Gen2 uses explicitly owned GGTT backing and a separately
 * tested fixed-function 3D subset (see intel_i830_3d.inc).
 */

#include "../../include/types.h"
#include "../../include/memory.h"
#include "../../include/driver.h"
#include "../../include/gfx.h"
#include "../../include/gfx_driver.h"
#include "../../include/pci.h"
#include "../../include/paging.h"
#include "../../include/klock.h"
#include "../../include/gfx3d_driver.h"
#include "../../include/vesa.h"
#include "../../include/smp.h"
#include "../../libc/include/stdio.h"

#define INTEL_VENDOR_ID             0x8086U
#define GMA_DSPA_CNTR               0x70180U
#define GMA_DSPA_BASE               0x70184U
#define GMA_DSPA_STRIDE             0x70188U
#define GMA_DSPB_CNTR               0x71180U
#define GMA_DSPB_BASE               0x71184U
#define GMA_DSPB_STRIDE             0x71188U
#define GMA_DISPLAY_PLANE_ENABLED   (1U << 31)
#define GMA_DISPLAY_PIPE_B          (1U << 24)
#define GMA_DISPLAY_FORMAT_MASK     (0xFU << 26)
#define GMA_DISPLAY_FORMAT_SHIFT    26U
#define GMA_FORMAT_INDEXED8         2U
#define GMA_FORMAT_BGRA555          3U
#define GMA_FORMAT_BGRX555          4U
#define GMA_FORMAT_BGRX565          5U
#define GMA_FORMAT_BGRX888          6U
#define GMA_FORMAT_BGRA888          7U
#define GMA_RING_BASE               0x02000U
#define GMA_RING_TAIL               (GMA_RING_BASE + 0x30U)
#define GMA_RING_HEAD               (GMA_RING_BASE + 0x34U)
#define GMA_RING_START              (GMA_RING_BASE + 0x38U)
#define GMA_RING_CTL                (GMA_RING_BASE + 0x3CU)
#define GMA_HWS_PGA                 0x02080U
#define GMA_RING_VALID              0x00000001U
#define GMA_RING_WAIT               (1U << 11)
#define GMA_RING_ADDR_MASK          0x001FFFFCU
#define GMA_RING_SIZE               (64U * 1024U)
#define GMA_RING_GUARD              64U
#define GMA_TIMEOUT                 3000000U
#ifndef INTEL_GMA_TRACE
#define INTEL_GMA_TRACE 0
#endif
#ifndef INTEL_GMA_CPU_PRESENT
#define INTEL_GMA_CPU_PRESENT 0
#endif
#ifndef INTEL_GMA_HW_CURSOR
#define INTEL_GMA_HW_CURSOR 0
#endif

#define GMA_MI_NOOP                 0x00000000U
#define GMA_MI_FLUSH                (0x04U << 23)
#define GMA_XY_COLOR_BLT            ((2U << 29) | (0x50U << 22) | 4U)
#define GMA_XY_SRC_COPY_BLT         ((2U << 29) | (0x53U << 22) | 6U)
#define GMA_BLT_WRITE_ALPHA         (1U << 21)
#define GMA_BLT_WRITE_RGB           (1U << 20)
#define GMA_BLT_DEPTH_32            (3U << 24)
#define GMA_ROP_COPY                (0xCCU << 16)

#define ALIGN_UP(v,a)               (((v)+((a)-1U))&~((a)-1U))

typedef struct {
    uint16_t id;
    uint8_t generation;
    const char *name;
} gma_device_t;

static const gma_device_t gma_devices[] = {
    {0x3582U,2U,"852GM/852GME/855GM Extreme Graphics 2"},
    {0x2582U,3U,"915G/GMA 900"}, {0x2592U,3U,"915GM/GMA 900"},
    {0x2772U,3U,"945G/GMA 950"}, {0x27A2U,3U,"945GM/GMA 950"},
    {0x27AEU,3U,"945GME/GMA 950"}, {0x2972U,4U,"946GZ/GMA 3000"},
    {0x2982U,4U,"G35/GMA X3500"}, {0x2992U,4U,"Q965/GMA 3000"},
    {0x29A2U,4U,"G965/GMA X3000"}, {0x29B2U,4U,"Q35/GMA 3100"},
    {0x29C2U,4U,"G33/GMA 3100"}, {0x29D2U,4U,"Q33/GMA 3100"},
    {0x2A02U,4U,"GM965/GMA X3100"}, {0x2A12U,4U,"GME965/GMA X3100"},
};

typedef struct {
    const pci_device_t *pci;
    const gma_device_t *chip;
    volatile uint8_t *mmio;
    volatile uint8_t *aperture;
    uint32_t aperture_base;
    uint32_t aperture_size;
    uint32_t mmio_size;
    void *owned_raw;
    uint32_t owned_offset,owned_bytes;
    uint32_t *saved_ptes;
    uint32_t fb_offset;
    uint32_t ring_offset;
    volatile uint32_t *ring;
    uint32_t ring_tail;
    void *hws_raw;
    uint32_t *hws;
    bool active;
    bool accel;
    bool surface_accel;
    bool pipe_b;
    bool dma_fault;
    bool pending;
    bool saved;
    uint32_t saved_tail, saved_head, saved_start, saved_ctl, saved_hws;
    gfx_info_t mode;
    uint32_t fence;
    uint8_t scanout_format;
    uint32_t presents,upload_bytes,draws,vertices,resident_copies,state_hits;
} gma_state_t;

static gma_state_t g_gma;
static bool gma2_present(const gfx_info_t *info,const uint32_t *pixels,uint32_t pitch,
                          const gfx_rect_t *rects,uint32_t count);
static void gma2_reset_all(void);
static bool gma2_selftest(uint32_t scratch);
static bool gma2_reclaim_staging(void);
static void gma3_invalidate_state(void);
static bool gma_cursor_eligible(void);
static void gma_cursor_restore(void);

static uint32_t gma_read(uint32_t reg) {
    volatile uint32_t *p=(volatile uint32_t *)(g_gma.mmio+reg);
    uint32_t value=*p; __asm__ volatile("":::"memory"); return value;
}
static void gma_write(uint32_t reg,uint32_t value) {
    volatile uint32_t *p=(volatile uint32_t *)(g_gma.mmio+reg);
    *p=value; __asm__ volatile("":::"memory");
}

static const gma_device_t *gma_chip(uint16_t id) {
    for(uint32_t i=0;i<sizeof(gma_devices)/sizeof(gma_devices[0]);i++)
        if(gma_devices[i].id==id)return &gma_devices[i];
    return NULL;
}

static bool gma_find(void) {
    pci_bar_info_t mmio,aperture;
    if (g_gma.pci && g_gma.mmio && g_gma.aperture) return true;
    for(uint32_t i=0;i<pci_device_count();i++) {
        const pci_device_t *dev=pci_device_at(i);
        const gma_device_t *chip;
        if(!dev||dev->vendor_id!=INTEL_VENDOR_ID||
           !(chip=gma_chip(dev->device_id)))continue;
        /* i830/852 (Gen2) expone GMADR en BAR0 y MMADR en BAR1. Desde
         * i915 se usa MMIO en BAR0 y la apertura en BAR2. Confundir ambos
         * diseños dejaba al 852GME sin driver justo en el equipo real. */
        uint8_t mmio_bar = chip->generation == 2U ? 1U : 0U;
        uint8_t aperture_bar = chip->generation == 2U ? 0U : 2U;
        if(!pci_get_bar_info(dev,mmio_bar,&mmio)||mmio.is_io||
           !pci_get_bar_info(dev,aperture_bar,&aperture)||aperture.is_io||
           !mmio.base||!aperture.base||mmio.size<0x80000U||
           aperture.size<4U*1024U*1024U)continue;
        if(!pci_enable_command(dev,PCI_COMMAND_MEMORY|PCI_COMMAND_BUSMASTER))
            continue;
        if(!paging_kernel_mmio_uncached(mmio.base,mmio.size))continue;
        g_gma.pci=dev;g_gma.chip=chip;
        g_gma.mmio=(volatile uint8_t *)(uintptr_t)mmio.base;
        g_gma.aperture=(volatile uint8_t *)(uintptr_t)aperture.base;
        g_gma.aperture_base=aperture.base;g_gma.aperture_size=aperture.size;
        g_gma.mmio_size=mmio.size;
        kprintf("[INTELGMA:PCI] %x:%x rev=%x BDF=%u:%u.%u MMIO=%x aperture=%x size=%x\n",
                dev->vendor_id,dev->device_id,dev->revision_id,dev->bus,dev->slot,
                dev->function,mmio.base,aperture.base,aperture.size);
        return true;
    }
    return false;
}

static bool gma_wait_idle(void) {
    for(uint32_t i=0;i<GMA_TIMEOUT;i++) {
        uint32_t head=gma_read(GMA_RING_HEAD)&GMA_RING_ADDR_MASK;
        uint32_t tail=gma_read(GMA_RING_TAIL)&GMA_RING_ADDR_MASK;
        if(head==tail && !(gma_read(GMA_RING_CTL)&GMA_RING_WAIT))return true;
    }
    return false;
}

static bool gma_ring_space(uint32_t bytes) {
    for(uint32_t i=0;i<GMA_TIMEOUT;i++) {
        uint32_t head=gma_read(GMA_RING_HEAD)&(GMA_RING_SIZE-1U);
        uint32_t tail=g_gma.ring_tail;
        uint32_t space=(head-tail-GMA_RING_GUARD)&(GMA_RING_SIZE-1U);
        if(space>=bytes)return true;
    }
    return false;
}

static bool gma_emit(const uint32_t *words,uint32_t count) {
    if(!g_gma.accel||!words||!count||(count&1U)||
       count>(GMA_RING_SIZE-GMA_RING_GUARD)/4U||!gma_ring_space(count*4U))return false;
    if((words[0]>>29)==2U)gma3_invalidate_state();
    for(uint32_t i=0;i<count;i++) {
        g_gma.ring[g_gma.ring_tail>>2]=words[i];
        g_gma.ring_tail=(g_gma.ring_tail+4U)&(GMA_RING_SIZE-1U);
    }
    __asm__ volatile("":::"memory");
    gma_write(GMA_RING_TAIL,g_gma.ring_tail);
    g_gma.pending=true;
    return true;
}

static void gma_restore_ring(void) {
    if(g_gma.saved) {
        gma_write(GMA_RING_CTL,0U);(void)gma_read(GMA_RING_CTL);
        gma_write(GMA_RING_TAIL,g_gma.saved_tail);
        gma_write(GMA_RING_HEAD,g_gma.saved_head);
        gma_write(GMA_RING_START,g_gma.saved_start);
        gma_write(GMA_HWS_PGA,g_gma.saved_hws);
        gma_write(GMA_RING_CTL,g_gma.saved_ctl);
        g_gma.saved=false;
    }
}

static void gma_stop_accel(const char *where) {
    gma3_invalidate_state();
    gma_cursor_restore();
    if(g_gma.accel) {
        kprintf("[INTELGMA.DVR] timeout/fallo en %s; aceleracion detenida\n",where);
        kprintf("[INTELGMA.DVR] DMA fault head=%x tail=%x ctl=%x; backing pinned\n",
                gma_read(GMA_RING_HEAD),gma_read(GMA_RING_TAIL),gma_read(GMA_RING_CTL));
    }
    if(g_gma.accel)g_gma.dma_fault=true;
    g_gma.accel=false;
    g_gma.surface_accel=false;
    g_gma.pending=false;
    gma_restore_ring();
}

static bool gma_mapped_pages_distinct(uint32_t offset) {
    volatile uint32_t *a,*b;uint32_t olda,oldb;bool ok;
    if(offset+8192U>g_gma.aperture_size)return false;
    a=(volatile uint32_t *)(g_gma.aperture+offset);
    b=(volatile uint32_t *)(g_gma.aperture+offset+4096U);
    olda=*a;oldb=*b;*a=0x13579BDFU;*b=0x2468ACE0U;
    ok=*a==0x13579BDFU&&*b==0x2468ACE0U;
    *a=olda;*b=oldb;return ok;
}

static bool gma_color_blt(uint32_t offset,uint32_t pitch,int x,int y,int w,int h,
                          uint32_t color) {
    uint32_t cmd[8];
    bool rgb32=g_gma.mode.bpp==32U;
    cmd[0]=GMA_XY_COLOR_BLT|(rgb32?(GMA_BLT_WRITE_ALPHA|GMA_BLT_WRITE_RGB):0U);
    cmd[1]=(rgb32?GMA_BLT_DEPTH_32:(1U<<24))|GMA_ROP_COPY|(pitch&0xFFFFU);
    cmd[2]=((uint32_t)y<<16)|(uint32_t)x;
    cmd[3]=((uint32_t)(y+h)<<16)|(uint32_t)(x+w);
    cmd[4]=offset;cmd[5]=color;cmd[6]=GMA_MI_FLUSH;cmd[7]=GMA_MI_NOOP;
    return gma_emit(cmd,8U);
}

static bool gma_copy_between(uint32_t source,uint32_t source_pitch,
                              uint32_t destination,uint32_t destination_pitch,
                              int sx,int sy,int dx,int dy,int w,int h) {
    uint32_t cmd[10];
    bool rgb32=g_gma.mode.bpp==32U;
    cmd[0]=GMA_XY_SRC_COPY_BLT|(rgb32?(GMA_BLT_WRITE_ALPHA|GMA_BLT_WRITE_RGB):0U);
    cmd[1]=(rgb32?GMA_BLT_DEPTH_32:(1U<<24))|GMA_ROP_COPY|(destination_pitch&0xFFFFU);
    cmd[2]=((uint32_t)dy<<16)|(uint32_t)dx;
    cmd[3]=((uint32_t)(dy+h)<<16)|(uint32_t)(dx+w);
    cmd[4]=destination;cmd[5]=((uint32_t)sy<<16)|(uint32_t)sx;
    cmd[6]=source_pitch;cmd[7]=source;cmd[8]=GMA_MI_FLUSH;cmd[9]=GMA_MI_NOOP;
    return gma_emit(cmd,10U);
}
static bool gma_copy_blt(uint32_t offset,uint32_t pitch,int sx,int sy,int dx,
                         int dy,int w,int h) {
    return gma_copy_between(offset,pitch,offset,pitch,sx,sy,dx,dy,w,h);
}

/* Gen2 has no local VRAM. Install owned system-memory pages in an isolated
 * tail of GGTT rather than scribbling into firmware-owned stolen memory.
 * The display plane and the firmware ring must be idle before this is called. */
#define GMA_OWNED_BYTES (8U*1024U*1024U)
#define GMA_OWNED_MIN_BYTES (4U*1024U*1024U)
#define GMA_OWNED_MAX_BYTES (16U*1024U*1024U)
#ifndef INTEL_GMA_LARGE_ARENA
#define INTEL_GMA_LARGE_ARENA 0
#endif
/* Reserve at most 1/8 of installed RAM and 1/4 of managed free RAM.
 * The heap allocation may still fail due to fragmentation: fall back. */
static uint32_t gma_arena_budget(uint32_t total,uint32_t free,bool large) {
    uint32_t limit=large?GMA_OWNED_MAX_BYTES:GMA_OWNED_BYTES;
    uint32_t budget=total/8U;
    if(free/4U<budget)budget=free/4U;
    while(limit>=GMA_OWNED_MIN_BYTES && limit>budget)limit/=2U;
    return limit>=GMA_OWNED_MIN_BYTES?limit:0U;
}
static bool gma_uncached_range(uint32_t address,uint32_t length) {
    if(!length || address+length<address)return false;
    while(length) {
        uint32_t chunk=0x400000U-(address&0x3FFFFFU);
        if(chunk>length)chunk=length;
        if(!paging_kernel_mmio_uncached(address,chunk))return false;
        address+=chunk;length-=chunk;
    }
    return true;
}
static bool gma_map_owned(void) {
    if(g_gma.owned_raw)return true;
    if(!(gma_read(0x2020U)&1U) ||
       0x10000U+(g_gma.aperture_size/4096U)*4U>g_gma.mmio_size ||
       (g_gma.aperture_size&4095U) || !gma_wait_idle())return false;
    uint64_t protected_end=(uint64_t)g_gma.fb_offset+(uint64_t)g_gma.mode.pitch*g_gma.mode.height;
    const uint32_t controls[2]={GMA_DSPA_CNTR,GMA_DSPB_CNTR};
    for(unsigned plane=0;plane<2;plane++)if(gma_read(controls[plane])&GMA_DISPLAY_PLANE_ENABLED) {
        uint32_t ctl=gma_read(controls[plane]);
        uint32_t base=gma_read(controls[plane]+4U),pitch=gma_read(controls[plane]+8U)&0xFFC0U;
        /* Use the selected pipe's source height as well as the adopted mode. */
        uint32_t height=(gma_read((ctl&GMA_DISPLAY_PIPE_B)?0x6101CU:0x6001CU)&0xFFFU)+1U;
        if(height<g_gma.mode.height)height=g_gma.mode.height;
        uint64_t end=(uint64_t)base+(uint64_t)pitch*height;
        if(end>protected_end)protected_end=end;
    }
    uint32_t ring_ctl=gma_read(GMA_RING_CTL);
    if(ring_ctl&GMA_RING_VALID) {
        uint64_t end=(uint64_t)(gma_read(GMA_RING_START)&~4095U)+(ring_ctl&0x001FF000U)+4096U;
        if(end>protected_end)protected_end=end;
    }
    system_memory_info_t mem;
    mm_get_system_info(&mem);
    uint32_t bytes=gma_arena_budget(mem.total_bytes,mem.free_bytes,INTEL_GMA_LARGE_ARENA!=0);
    for(;bytes>=GMA_OWNED_MIN_BYTES;bytes/=2U) {
        if(g_gma.aperture_size<bytes*2U)continue;
        uint32_t offset=g_gma.aperture_size-bytes;
        if(offset<protected_end || g_gma.aperture_base>0xFFFFFFFFU-offset)continue;
        void *raw=kmalloc(bytes+4095U);
        uint32_t pages=bytes/4096U;
        uint32_t *saved=raw?kmalloc(pages*4U):NULL;
        if(!raw || !saved){if(raw)kfree(raw);if(saved)kfree(saved);continue;}
        if(!mm_set_allocation_owner(raw,0) || !mm_set_allocation_owner(saved,0) ||
           !gma_uncached_range(g_gma.aperture_base+offset,bytes)) {
            kfree(raw);kfree(saved);return false;
        }
        (void)mm_set_allocation_subsystem(raw,MM_SUBSYSTEM_DRIVER);
        (void)mm_set_allocation_subsystem(saved,MM_SUBSYSTEM_DRIVER);
        uint32_t physical=ALIGN_UP((uint32_t)(uintptr_t)raw,4096U);
        volatile uint32_t *gtt=(volatile uint32_t *)(g_gma.mmio+0x10000U)+offset/4096U;
        /* CPU access thereafter uses ONLY the uncached aperture alias. */
        __asm__ volatile("wbinvd":::"memory");
        for(uint32_t i=0;i<pages;i++) {
            saved[i]=gtt[i];gtt[i]=(physical+i*4096U)|1U;
        }
        (void)gtt[pages-1U];
        gma_write(0x2020U,gma_read(0x2020U)); /* GGTT translation invalidation */
        (void)gma_read(0x2020U);
        g_gma.owned_raw=raw;g_gma.saved_ptes=saved;g_gma.owned_offset=offset;g_gma.owned_bytes=bytes;
        kprintf("[INTELGMA:ARENA] reserved=%u KiB offset=%x free_before=%u KiB\n",
                bytes/1024U,offset,(uint32_t)(mem.free_bytes/1024U));
        return true;
    }
    return false;
}
static void gma_unmap_owned(void) {
    if(!g_gma.owned_raw)return;
    volatile uint32_t *gtt=(volatile uint32_t *)(g_gma.mmio+0x10000U)+g_gma.owned_offset/4096U;
    uint32_t pages=g_gma.owned_bytes/4096U;
    for(uint32_t i=0;i<pages;i++)gtt[i]=g_gma.saved_ptes[i];
    (void)gtt[pages-1U];
    gma_write(0x2020U,gma_read(0x2020U));(void)gma_read(0x2020U);
    kfree(g_gma.saved_ptes);kfree(g_gma.owned_raw);
    g_gma.saved_ptes=NULL;g_gma.owned_raw=NULL;g_gma.owned_bytes=0;g_gma.owned_offset=0;
}

static bool gma_init_ring(void) {
    uint32_t visible_end,scratch;
    if(g_gma.dma_fault)return false;
    visible_end=g_gma.fb_offset+(uint32_t)g_gma.mode.pitch*g_gma.mode.height;
    if(g_gma.chip->generation==2U) {
        if(!gma_map_owned())return false;
        g_gma.ring_offset=g_gma.owned_offset;
    } else g_gma.ring_offset=ALIGN_UP(visible_end,4096U);
    scratch=g_gma.ring_offset+GMA_RING_SIZE;
    if(scratch+8192U>g_gma.aperture_size||
       !gma_mapped_pages_distinct(g_gma.ring_offset)||
       !gma_mapped_pages_distinct(scratch))return false;
    g_gma.hws_raw=kmalloc(8192U);
    if(!g_gma.hws_raw)return false;
    (void)mm_set_allocation_owner(g_gma.hws_raw,0U);
    g_gma.hws=(uint32_t *)(uintptr_t)ALIGN_UP((uint32_t)(uintptr_t)g_gma.hws_raw,4096U);
    kmemset(g_gma.hws,0,4096U);
    g_gma.saved_tail=gma_read(GMA_RING_TAIL);g_gma.saved_head=gma_read(GMA_RING_HEAD);
    g_gma.saved_start=gma_read(GMA_RING_START);g_gma.saved_ctl=gma_read(GMA_RING_CTL);
    g_gma.saved_hws=gma_read(GMA_HWS_PGA);g_gma.saved=true;
    if((g_gma.saved_ctl&GMA_RING_VALID)&&!gma_wait_idle()) { gma_stop_accel("ring previo");return false; }
    gma_write(GMA_RING_CTL,0U);
    g_gma.ring=(volatile uint32_t *)(g_gma.aperture+g_gma.ring_offset);
    for(uint32_t i=0;i<GMA_RING_SIZE/4U;i++)g_gma.ring[i]=GMA_MI_NOOP;
    gma_write(GMA_HWS_PGA,(uint32_t)(uintptr_t)g_gma.hws);
    gma_write(GMA_RING_START,g_gma.ring_offset);
    gma_write(GMA_RING_HEAD,0U);gma_write(GMA_RING_TAIL,0U);
    gma_write(GMA_RING_CTL,(GMA_RING_SIZE-4096U)|GMA_RING_VALID);
    g_gma.ring_tail=0U;g_gma.accel=true;
    uint32_t saved_pixels[128];
    kmemcpy(saved_pixels,(const void *)(g_gma.aperture+scratch),256U);
    kmemcpy(saved_pixels+64,(const void *)(g_gma.aperture+scratch+4096U),256U);
    uint32_t expected=g_gma.mode.bpp==16U?0xA7E0A7E0U:0xFF39A7E0U;
    bool tested=gma_color_blt(scratch,32U,0,0,8,8,0xFF39A7E0U) && gma_wait_idle();
    if(tested)tested=gma_copy_blt(scratch,32U,0,0,0,128,8,8) && gma_wait_idle();
    uint32_t columns=g_gma.mode.bpp==16U?4U:8U;
    for(uint32_t row=0;tested && row<8U;row++)for(uint32_t col=0;col<columns;col++) {
        uint32_t at=row*32U+col*4U;
        if(*(volatile uint32_t *)(g_gma.aperture+scratch+at)!=expected ||
           *(volatile uint32_t *)(g_gma.aperture+scratch+4096U+at)!=expected)tested=false;
    }
    if(!tested)gma_stop_accel("autoprueba XY_COLOR/SRC_COPY_BLT");
    if(tested && g_gma.chip->generation==2U && g_gma.mode.bpp==32U) {
        g_gma.surface_accel=gma2_selftest(scratch);
        kprintf("[INTELGMA:2D] independent-pitch surface selftest %s\n",
                g_gma.surface_accel?"PASS":"FAIL; original presentation");
        if(!g_gma.accel)tested=false;
    }
    if(!g_gma.dma_fault) {
        kmemcpy((void *)(g_gma.aperture+scratch),saved_pixels,256U);
        kmemcpy((void *)(g_gma.aperture+scratch+4096U),saved_pixels+64,256U);
    }
    if(!tested)return false;
    kprintf("[INTELGMA.DVR] ring 64KiB + XY blitter OK, GGTT=0x%x\n",
            g_gma.ring_offset);
    return true;
}

static bool gma_clip(const gfx_info_t *info,int *x,int *y,int *w,int *h) {
    if(!info||!x||!y||!w||!h||*w<=0||*h<=0)return false;
    int64_t right=(int64_t)*x+*w,bottom=(int64_t)*y+*h;
    if(*x<0)*x=0;
    if(*y<0)*y=0;
    if(right>info->width)right=info->width;
    if(bottom>info->height)bottom=info->height;
    if(right<=*x || bottom<=*y)return false;
    *w=(int)(right-*x);*h=(int)(bottom-*y);return true;
}

static uint8_t gma_rgb332(uint32_t rgb) {
    return (uint8_t)((rgb & 0x00E00000U) >> 16U |
                     (rgb & 0x0000E000U) >> 11U |
                     (rgb & 0x000000C0U) >> 6U);
}

static uint16_t gma_rgb565(uint32_t rgb) {
    return (uint16_t)(((rgb >> 8U) & 0xF800U) |
                      ((rgb >> 5U) & 0x07E0U) |
                      ((rgb >> 3U) & 0x001FU));
}

static uint16_t gma_rgb555(uint32_t rgb) {
    return (uint16_t)(((rgb >> 9U) & 0x7C00U) |
                      ((rgb >> 6U) & 0x03E0U) |
                      ((rgb >> 3U) & 0x001FU));
}

static uint8_t gma_format_bpp(uint32_t control) {
    uint8_t format = (uint8_t)((control & GMA_DISPLAY_FORMAT_MASK) >>
                               GMA_DISPLAY_FORMAT_SHIFT);
    switch (format) {
        case GMA_FORMAT_INDEXED8: return 8U;
        case GMA_FORMAT_BGRA555:
        case GMA_FORMAT_BGRX555:
        case GMA_FORMAT_BGRX565: return 16U;
        case GMA_FORMAT_BGRX888:
        case GMA_FORMAT_BGRA888: return 32U;
        default: return 0U;
    }
}

static bool gma_adopt_display_plane(gfx_info_t *boot) {
    uint32_t control_a;
    uint32_t control_b;
    uint32_t base_register;
    uint32_t stride_register;
    uint32_t active_control;
    uint32_t stride;
    uint32_t plane_base;
    uint32_t bytes_per_pixel;
    uint32_t minimum_pitch;
    uint32_t vbe_framebuffer;
    uint16_t vbe_pitch;
    char selected_plane;
    uint64_t visible_end;

    if (!boot || !g_gma.mmio || !g_gma.aperture) return false;
    vbe_framebuffer = boot->framebuffer;
    vbe_pitch = boot->pitch;
    bytes_per_pixel = (boot->bpp + 7U) / 8U;
    if (!bytes_per_pixel) return false;
    minimum_pitch = (uint32_t)boot->width * bytes_per_pixel;

    /* El LVDS de 852 sólo puede salir por pipe B. El BIOS puede conectar a
     * ese pipe el plano A o B, por lo que se prefiere un plano habilitado y
     * dirigido a B antes de recurrir a cualquier otro plano habilitado. */
    control_a = gma_read(GMA_DSPA_CNTR);
    control_b = gma_read(GMA_DSPB_CNTR);
    base_register = GMA_DSPA_BASE;
    stride_register = GMA_DSPA_STRIDE;
    active_control = control_a;
    selected_plane = 'A';
    if ((control_b & (GMA_DISPLAY_PLANE_ENABLED | GMA_DISPLAY_PIPE_B)) ==
            (GMA_DISPLAY_PLANE_ENABLED | GMA_DISPLAY_PIPE_B) ||
        (!(control_a & GMA_DISPLAY_PLANE_ENABLED) &&
         (control_b & GMA_DISPLAY_PLANE_ENABLED))) {
        base_register = GMA_DSPB_BASE;
        stride_register = GMA_DSPB_STRIDE;
        active_control = control_b;
        selected_plane = 'B';
    }

    if (!(active_control & GMA_DISPLAY_PLANE_ENABLED)) return false;
    g_gma.pipe_b=(active_control&GMA_DISPLAY_PIPE_B)!=0;
    boot->bpp = gma_format_bpp(active_control);
    if (!boot->bpp) return false;
    g_gma.scanout_format = (uint8_t)((active_control &
        GMA_DISPLAY_FORMAT_MASK) >> GMA_DISPLAY_FORMAT_SHIFT);

    bytes_per_pixel = (boot->bpp + 7U) / 8U;
    minimum_pitch = (uint32_t)boot->width * bytes_per_pixel;

    /* En i830/852 el BIOS puede mantener el plano LCD con un stride alineado
     * distinto de BytesPerScanLine de VBE. Es el valor que realmente consume
     * el scanout y por tanto debe gobernar cada fila escrita por CPU. */
    stride = gma_read(stride_register) & 0x0000FFC0U;
    if (stride >= minimum_pitch && stride <= 32768U)
        boot->pitch = (uint16_t)stride;

    /* En i8xx/i9xx pre-965 DSPADDR es la direccion grafica completa. Linux
     * tampoco la enmascara en Gen2/Gen3: los bits bajos pueden representar
     * un offset lineal valido y borrarlos desplaza toda la imagen. */
    plane_base = gma_read(base_register);
    kprintf("[INTELGMA:SCANOUT] A=%x B=%x plano=%c formato=%u "
            "addr=%x stride=%u VBE_fb=%x VBE_pitch=%u\n",
            control_a,control_b,selected_plane,g_gma.scanout_format,
            plane_base,stride,vbe_framebuffer,vbe_pitch);
    if (plane_base < g_gma.aperture_size) {
        visible_end = (uint64_t)plane_base +
                      (uint64_t)boot->pitch * boot->height;
        if (visible_end <= g_gma.aperture_size) {
            boot->framebuffer = g_gma.aperture_base + plane_base;
            g_gma.fb_offset = plane_base;
            return true;
        }
    }

    if (boot->framebuffer < g_gma.aperture_base ||
        boot->framebuffer >= g_gma.aperture_base + g_gma.aperture_size)
        return false;
    g_gma.fb_offset = boot->framebuffer - g_gma.aperture_base;
    visible_end = (uint64_t)g_gma.fb_offset +
                  (uint64_t)boot->pitch * boot->height;
    return visible_end <= g_gma.aperture_size;
}

static bool gma_activate(gfx_info_t *info,uint16_t pw,uint16_t ph) {
    gfx_info_t boot;
    (void)pw;(void)ph;
    if(!gma_find()||!vesa_init_from_bootinfo(&boot)||
       !gma_adopt_display_plane(&boot)||
       !vesa_attach_lfb(&boot,boot.framebuffer,boot.width,boot.height,
                        boot.pitch,boot.bpp))return false;
    g_gma.mode=boot;g_gma.mode.mode=GFX_MODE_INTEL_GMA9XX;g_gma.active=true;
    if(boot.bpp==32U || boot.bpp==16U)(void)gma_init_ring();
    if(info)*info=g_gma.mode;
    kprintf("[INTELGMA.DVR] %s Gen%u %ux%ux%u pitch=%u fb=%x, aceleracion=%s\n",
            g_gma.chip->name,g_gma.chip->generation,boot.width,boot.height,
            boot.bpp,boot.pitch,boot.framebuffer,
            g_gma.accel?"XY BLT":"CPU segura");
    return true;
}

static uint32_t gma_caps(void) {
    uint32_t c=GFX_CAP_PRESENT_BUFFER|GFX_CAP_DIRTY_RECTS|GFX_CAP_PRESENT_CPU_COPY;
    if(g_gma.accel)c|=GFX_CAP_FILL|GFX_CAP_FILL_HW|GFX_CAP_BITBLT|GFX_CAP_BITBLT_COPY_HW|GFX_CAP_FENCE;
    if(g_gma.accel && g_gma.surface_accel && g_gma.owned_raw)
        c|=GFX_CAP_OFFSCREEN_VRAM|GFX_CAP_SURFACE_BLIT_HW|
            (INTEL_GMA_CPU_PRESENT?0U:GFX_CAP_PRESENT_VRAM_BLIT);
    if(gma_cursor_eligible())c|=GFX_CAP_HW_CURSOR;
    return g_gma.active?c:0U;
}
static void gma_disable(void) {
    gma_cursor_restore();
    bool idle=!g_gma.dma_fault && (!g_gma.accel || gma_wait_idle());
    if(!idle && g_gma.accel)gma_stop_accel("disable");
    g_gma.accel=false;
    gma_restore_ring();
    if(idle) {gma2_reset_all();gma_unmap_owned();} /* Keep DMA backing pinned on a GPU timeout. */
    if(idle && g_gma.hws_raw){kfree(g_gma.hws_raw);g_gma.hws_raw=NULL;g_gma.hws=NULL;}
    g_gma.active=false;
}
static bool gma_present(const gfx_info_t *info,const uint32_t *pixels,uint32_t sp,
                        const gfx_rect_t *rects,uint32_t n,uint32_t *fence) {
    if(fence)*fence=0U;
    if(!g_gma.active||g_gma.dma_fault||!info||!pixels||sp<info->width||
       (uint64_t)(info->height-1U)*sp+info->width>0x3FFFFFFFU)return false;
    if(gma2_present(info,pixels,sp,rects,n))return true;
    if(g_gma.dma_fault)return false;
    if(g_gma.accel && g_gma.pending) {
        if(!gma_wait_idle()){gma_stop_accel("present");return false;}
        g_gma.pending=false;
    }
    gfx_rect_t full={0,0,info->width,info->height};
    if(!rects||!n){rects=&full;n=1U;}
    for(uint32_t i=0;i<n;i++){int x=rects[i].x,y=rects[i].y,w=rects[i].w,h=rects[i].h;
        if(!gma_clip(info,&x,&y,&w,&h))continue;
        /* Full-width, tightly packed RGB rows form one contiguous span.
         * Do not copy padding or collapse pitched/converted rectangles. */
        if(info->bpp==32U && x==0 && w==info->width &&
           sp==(uint32_t)w && info->pitch==(uint32_t)w*4U) {
            kmemcpy((void *)(uintptr_t)(info->framebuffer+(uint32_t)y*info->pitch),
                    pixels+(uint32_t)y*sp,(uint32_t)h*info->pitch);
            continue;
        }
        for(int row=0;row<h;row++) {
            const uint32_t *src=pixels+(uint32_t)(y+row)*sp+(uint32_t)x;
            uint8_t *dst=(uint8_t *)(uintptr_t)(info->framebuffer+
                (uint32_t)(y+row)*info->pitch+
                (uint32_t)x*((info->bpp+7U)/8U));
            if(info->bpp==32U)kmemcpy(dst,src,(uint32_t)w*4U);
            else for(int col=0;col<w;col++) {
                uint32_t rgb=src[col]&0x00FFFFFFU;
                if(info->bpp==8U)dst[col]=gma_rgb332(rgb);
                else if(info->bpp==16U)((uint16_t *)dst)[col]=
                    (g_gma.scanout_format==GMA_FORMAT_BGRA555||
                     g_gma.scanout_format==GMA_FORMAT_BGRX555)
                    ?gma_rgb555(rgb):gma_rgb565(rgb);
                else {
                    uint8_t *p=dst+(uint32_t)col*3U;
                    p[0]=(uint8_t)rgb;p[1]=(uint8_t)(rgb>>8U);
                    p[2]=(uint8_t)(rgb>>16U);
                }
            }
        }
    }return true;
}
static bool gma_update(int x,int y,int w,int h){(void)x;(void)y;(void)w;(void)h;return g_gma.active;}
static bool gma_flush(uint32_t *f) {
    if(f)*f=0U;
    if(g_gma.dma_fault)return false;
    if(!g_gma.accel || !g_gma.pending)return true;
    if(!gma_wait_idle()){gma_stop_accel("flush");return false;}
    g_gma.pending=false;return true;
}
static bool gma_wait(uint32_t f){(void)f;return gma_flush(NULL);}
static bool gma_fill(const gfx_info_t *info,int x,int y,int w,int h,uint32_t rgb,uint32_t *f) {
    if(f)*f=0U;
    if(!g_gma.accel||!gma_clip(info,&x,&y,&w,&h))return false;
    uint32_t color=info->bpp==16U?
        ((g_gma.scanout_format==GMA_FORMAT_BGRA555||g_gma.scanout_format==GMA_FORMAT_BGRX555)
         ?gma_rgb555(rgb):gma_rgb565(rgb)):(0xFF000000U|(rgb&0xFFFFFFU));
    if(!gma_color_blt(g_gma.fb_offset,info->pitch,x,y,w,h,color)){gma_stop_accel("fill");return false;}
    g_gma.fence++;if(!g_gma.fence)g_gma.fence=1U;if(f)*f=g_gma.fence;return true;
}
static bool gma3_sync(void);
static bool gma_blt(const gfx_info_t *info,int sx,int sy,int dx,int dy,int w,int h,gfx_rop_t rop,uint32_t *f) {
    if(f)*f=0U;
    if(!g_gma.accel||!info||rop!=GFX_ROP_COPY||w<=0||h<=0)return false;
    if(sx<0||sy<0||dx<0||dy<0||sx>=info->width||dx>=info->width||
       sy>=info->height||dy>=info->height||w>info->width-sx||w>info->width-dx||
       h>info->height-sy||h>info->height-dy)return false;
    /* Never submit a BLT with overlapping source/destination pixels.
     * Vertical displacement permits disjoint strips, in memmove order.
     * Horizontal displacement uses the existing 8 KiB scratch, grouped
     * into as many complete rows as fit. */
    if(dx<sx+w && sx<dx+w && dy<sy+h && sy<dy+h) {
        if(dy!=sy) {
            int step=dy>sy?dy-sy:sy-dy;
            for(int done=0;done<h;) {
                int n=h-done<step?h-done:step;
                int row=dy>sy?h-done-n:done;
                if(!gma_copy_blt(g_gma.fb_offset,info->pitch,sx,sy+row,dx,dy+row,w,n)) {
                    gma_stop_accel("overlap strip");return false;
                }
                done+=n;
            }
        } else if(dx!=sx) {
            uint32_t scratch=g_gma.ring_offset+GMA_RING_SIZE;
            uint32_t row_pitch=ALIGN_UP((uint32_t)w*((info->bpp+7U)/8U),4U);
            if(!row_pitch || row_pitch>8192U)return false;
            int step=(int)(8192U/row_pitch);
            for(int row=0;row<h;) {
                int n=h-row<step?h-row:step;
                if(!gma_copy_between(g_gma.fb_offset,info->pitch,scratch,row_pitch,sx,sy+row,0,0,w,n) ||
                   !gma_copy_between(scratch,row_pitch,g_gma.fb_offset,info->pitch,0,0,dx,dy+row,w,n)) {
                    gma_stop_accel("overlap scratch");return false;
                }
                row+=n;
            }
        }
        /* Preserve the completed-fence boundary; also order prior 3D work. */
        if(!gma3_sync())return false;
        return true;
    }
    if(!gma_copy_blt(g_gma.fb_offset,info->pitch,sx,sy,dx,dy,w,h)){gma_stop_accel("bitblt");return false;}
    g_gma.fence++;if(!g_gma.fence)g_gma.fence=1U;if(f)*f=g_gma.fence;return true;
}

/* One sleeping mutex for both APIs: GFX3D's own lock does not serialize
 * ordinary compositor blits. Hold this over complete batches and CPU access. */
static kmutex_t gma_engine_mutex=KMUTEX_INITIALIZER;
#define GMA_LOCKED(name,args,operation) \
    static bool name args { \
        kmutex_lock(&gma_engine_mutex); \
        bool result=(operation); \
        kmutex_unlock(&gma_engine_mutex); \
        return result; \
    }
static void gma_cursor_flush(void) {__asm__ volatile("wbinvd":::"memory");}
static uint32_t gma_cursor_physical(const void *p) {return (uint32_t)(uintptr_t)p;}
#include "intel_i830_cursor.inc"
GMA_LOCKED(gma_locked_activate,(gfx_info_t *i,uint16_t w,uint16_t h),gma_activate(i,w,h))
GMA_LOCKED(gma_locked_present,(const gfx_info_t *i,const uint32_t *p,uint32_t pitch,const gfx_rect_t *r,uint32_t n,uint32_t *f),gma_present(i,p,pitch,r,n,f))
GMA_LOCKED(gma_locked_flush,(uint32_t *f),gma_flush(f))
GMA_LOCKED(gma_locked_wait,(uint32_t f),gma_wait(f))
GMA_LOCKED(gma_locked_fill,(const gfx_info_t *i,int x,int y,int w,int h,uint32_t c,uint32_t *f),gma_fill(i,x,y,w,h,c,f))
GMA_LOCKED(gma_locked_blt,(const gfx_info_t *i,int sx,int sy,int dx,int dy,int w,int h,gfx_rop_t r,uint32_t *f),gma_blt(i,sx,sy,dx,dy,w,h,r,f))
static void gma_locked_disable(void) {
    kmutex_lock(&gma_engine_mutex);gma_disable();kmutex_unlock(&gma_engine_mutex);
}
/* Opt-in overlay preparation only. The register page is private,
 * supervisor identity-backed, and never published to the GPU.
 * WBINVD is the conservative local-CPU primitive already used for the
 * GGTT arena. This does not certify cross-CPU or chipset DMA coherency. */
static bool gma_overlay_cache_prepare(const void *page,uint32_t physical) {
    if(!page || !physical || (physical&4095U) ||
       (uintptr_t)page!=(uintptr_t)physical || !g_gma.chip ||
       g_gma.chip->id!=0x3582U || !g_gma.accel || g_gma.dma_fault)return false;
    __asm__ volatile("wbinvd":::"memory");
    return true;
}
#include "intel_i830_3d.inc"
#include "intel_i830_2d.inc"
#include "intel_i830_modes.inc"

static bool gma_driver_init(void) {
    static const gfx_driver_ops_t ops={BK_GFX_DRIVER_ABI_VERSION,sizeof(gfx_driver_ops_t),
        "intel_gma9xx",235U,GFX_CAP_PRESENT_BUFFER|GFX_CAP_DIRTY_RECTS|
        GFX_CAP_FILL|GFX_CAP_BITBLT|GFX_CAP_BITBLT_COPY_HW|GFX_CAP_FENCE,
        gma_locked_activate,gma_caps,gma_locked_disable,gma_locked_list,gma_locked_set_mode,gma_locked_present,
        gma_update,gma_locked_flush,gma_locked_wait,gma_locked_fill,gma_locked_blt,
        gma_cursor_locked_define,gma_cursor_locked_move,gma_cursor_locked_show,
        gma2_locked_create,gma2_locked_destroy,gma2_locked_upload,
        gma2_locked_blit,NULL,NULL};
    kmemset(&g_gma,0,sizeof(g_gma));
    if(!gma_find()){kprintf("[INTELGMA.DVR] Intel 852/855/915/945/965 no detectada\n");return false;}
    if(!gfx_register_driver(&ops))return false;
    if(g_gma.chip->generation==2U)(void)gma3_register();
    return true;
}
static void gma_driver_shutdown(void){gma_locked_disable();}

const bk_driver_module_t *bleskernos_driver_query(void) {
    static const bk_driver_module_t module={BK_DRIVER_ABI_VERSION,sizeof(bk_driver_module_t),1U,0U,
        "intel_gma9xx","Intel GMA 9xx: scanout real + ring XY BLT opcional",
        gma_driver_init,gma_driver_shutdown};return &module;
}
