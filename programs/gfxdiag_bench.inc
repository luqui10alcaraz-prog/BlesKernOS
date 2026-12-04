/* Off-screen, synchronous API microbenchmarks. Wall time includes driver waits.
 * CPU buffers are cached RAM; GPU targets are driver-owned storage. Neither
 * case is a desktop FPS measurement or a measurement of isolated CPU time. */
#include "../kernel/include/acpi_pm.h"
#include "../kernel/include/pit.h"
#define GFXBENCH_SIDE 128U
#define GFXBENCH_LOOPS 64U
typedef struct {uint32_t pm,tick;bool valid;} gfxbench_stamp_t;
static gfxbench_stamp_t gfxbench_start(void) {
    gfxbench_stamp_t s={0,pit_get_ticks(),false};s.valid=acpi_pm_read(&s.pm);return s;
}
static void gfxbench_report(const char *name,gfxbench_stamp_t s,uint32_t bytes,bool ok) {
    uint32_t now,dt=pit_get_ticks()-s.tick,hz=pit_get_frequency_hz();
    if(!ok || !s.valid || !hz || dt>=hz*2U || !acpi_pm_read(&now)) {
        kprintf("[GFXBENCH] %s status=%s timing=unresolved\n",name,ok?"PASS":"FAIL");return;
    }
    uint32_t clocks=(now-s.pm)&acpi_pm_mask();
    uint32_t us=(uint32_t)((uint64_t)clocks*1000000U/ACPI_PM_HZ);
    if(!us) {kprintf("[GFXBENCH] %s status=PASS timing=unresolved\n",name);return;}
    uint32_t rate=(uint32_t)((uint64_t)bytes*1000000U/us/(1024U*1024U));
    if(bytes)kprintf("[GFXBENCH] %s status=PASS iterations=%u wall_us=%u bytes=%u MiB_s=%u\n",
            name,GFXBENCH_LOOPS,us,bytes,rate);
    else kprintf("[GFXBENCH] %s status=PASS iterations=%u wall_us=%u operations_s=%u\n",
            name,GFXBENCH_LOOPS,us,(uint32_t)((uint64_t)GFXBENCH_LOOPS*1000000U/us));
}
static int gfxdiag_bench(void) {
    uint32_t pm;
    if(!acpi_pm_read(&pm) && (!acpi_pm_init() || !acpi_pm_read(&pm))) {
        kprintf("[GFXBENCH] unresolved: ACPI PM clock unavailable\n");return 1;
    }
    const uint32_t pixels=GFXBENCH_SIDE*GFXBENCH_SIDE,bytes=pixels*4U;
    uint32_t *src=kmalloc(bytes),*dst=kmalloc(bytes);
    uint16_t *z=kmalloc(pixels*2U);
    if(!src || !dst || !z){if(src)kfree(src);if(dst)kfree(dst);if(z)kfree(z);return 1;}
    for(uint32_t i=0;i<pixels;i++)src[i]=0xFF000000U|i;
    bool have_gpu=gfx3d_available();
    kprintf("[GFXBENCH] backend=%s size=128x128 clock=ACPI-PM; wall time, CPU=cached RAM; no CPU-utilization/FPS claim\n",
            have_gpu?gfx3d_driver_name():"software/no-active-GFX3D");
    gfxbench_stamp_t stamp=gfxbench_start();
    for(uint32_t n=0;n<GFXBENCH_LOOPS;n++)for(uint32_t i=0;i<pixels;i++)
        ((volatile uint32_t *)dst)[i]=0xFF102030U;
    gfxbench_report("CPU-RAM-fill",stamp,bytes*GFXBENCH_LOOPS,true);
    stamp=gfxbench_start();
    for(uint32_t n=0;n<GFXBENCH_LOOPS;n++)kmemcpy(dst,src,bytes);
    gfxbench_report("CPU-RAM-copy",stamp,bytes*GFXBENCH_LOOPS,true);
    stamp=gfxbench_start();
    for(uint32_t n=0;n<GFXBENCH_LOOPS;n++)kmemcpy(dst,src+GFXBENCH_SIDE,bytes-GFXBENCH_SIDE*4U);
    gfxbench_report("CPU-RAM-scroll-between-buffers",stamp,(bytes-GFXBENCH_SIDE*4U)*GFXBENCH_LOOPS,true);
    kmemset(z,255,pixels*2U);
    stamp=gfxbench_start();
    for(uint32_t n=0;n<GFXBENCH_LOOPS;n++)for(uint32_t y=8;y<120;y++)for(uint32_t x=8;x<128U-y;x++)
        if(z[y*128U+x]>=16384U){z[y*128U+x]=16384U;dst[y*128U+x]=0xFFFF0000U;}
    gfxbench_report("CPU-RAM-triangle-Z16",stamp,0,true);
    if(!have_gpu) {
        kprintf("[GFXBENCH] GPU SKIP: no GFX3D backend; CPU measurements only\n");
        kfree(src);kfree(dst);kfree(z);return 0;
    }
    uint32_t source=0,target=0,fence=0;bool ok;
    gfx3d_surface_desc_t d={128,128,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET};
    ok=gfx3d_surface_create(&d,&target);
    if(!ok)goto done;
    stamp=gfxbench_start();
    for(uint32_t n=0;ok && n<GFXBENCH_LOOPS;n++)
        ok=gfx3d_surface_clear(target,0xFF102030U,&fence) && (!fence || gfx3d_wait_fence(fence));
    gfxbench_report("GPU-fill-completed",stamp,bytes*GFXBENCH_LOOPS,ok);
    ok=ok && gfx3d_surface_download(target,dst,128,NULL);
    for(uint32_t i=0;ok && i<pixels;i++)if(dst[i]!=0xFF102030U)ok=false;
    uint32_t copy_caps=GFX3D_CAP_TEXTURES|GFX3D_CAP_SCALE|GFX3D_CAP_TRANSFORM;
    if((gfx3d_capabilities()&copy_caps)==copy_caps) {
        d.flags=GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC;
        ok=ok && gfx3d_surface_create(&d,&source) && gfx3d_surface_upload(source,src,128,NULL);
        gfx3d_composite_t copy={{0,0,128,128},{1,0,0,0,1,0},{0,0,128,128},255,GFX3D_FILTER_NEAREST,false,0};
        stamp=gfxbench_start();
        for(uint32_t n=0;ok && n<GFXBENCH_LOOPS;n++)
            ok=gfx3d_surface_composite(source,target,&copy,&fence) && (!fence || gfx3d_wait_fence(fence));
        gfxbench_report("GPU-resident-copy-completed",stamp,bytes*GFXBENCH_LOOPS,ok);
        ok=ok && gfx3d_surface_download(target,dst,128,NULL);
        for(uint32_t i=0;ok && i<pixels;i++)if(dst[i]!=src[i])ok=false;
        copy.source=(gfx_rect_t){0,1,128,127};
        stamp=gfxbench_start();
        for(uint32_t n=0;ok && n<GFXBENCH_LOOPS;n++)
            ok=gfx3d_surface_composite(source,target,&copy,&fence) && (!fence || gfx3d_wait_fence(fence));
        gfxbench_report("GPU-resident-scroll-completed",stamp,(bytes-512U)*GFXBENCH_LOOPS,ok);
        ok=ok && gfx3d_surface_download(target,dst,128,NULL);
        for(uint32_t i=0;ok && i<pixels-128U;i++)if(dst[i]!=src[i+128U])ok=false;
    } else kprintf("[GFXBENCH] GPU resident copy/scroll SKIP: composite capabilities unavailable\n");
    gfx3d_vertex_t v[3]={{8,8,.25f,1,0xFFFF0000U,0,0},{120,8,.25f,1,0xFFFF0000U,0,0},{8,120,.25f,1,0xFFFF0000U,0,0}};
    ok=ok && gfx3d_begin(target,0xFF000000U,1.0f,GFX3D_DRAW_CLEAR_COLOR|GFX3D_DRAW_CLEAR_DEPTH);
    stamp=gfxbench_start();
    for(uint32_t n=0;ok && n<GFXBENCH_LOOPS;n++)
        ok=gfx3d_draw_triangles(target,0,v,3,GFX3D_DRAW_DEPTH_TEST|GFX3D_DRAW_DEPTH_WRITE,&fence) &&
            (!fence || gfx3d_wait_fence(fence));
    gfxbench_report("GPU-triangle-Z16-completed",stamp,0,ok);
    ok=ok && gfx3d_end(target,&fence) && (!fence || gfx3d_wait_fence(fence)) &&
        gfx3d_surface_download(target,dst,128,NULL) && dst[16U*128U+16U]==0xFFFF0000U &&
        dst[126U*128U+126U]==0xFF000000U;
done:
    if(target && !gfx3d_surface_destroy(target))ok=false;
    if(source && !gfx3d_surface_destroy(source))ok=false;
    kfree(src);kfree(dst);kfree(z);
    kprintf("[GFXBENCH] GPU pixel checks %s; timings exclude readback\n",ok?"PASS":"FAIL");
    return ok?0:1;
}
