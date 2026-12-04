/* Detailed diagnostics, deliberately separate from the frozen v1 score ABI.
 * Sequential execution on one CPU; raw storage access is read-only. */
#include "perfbench_stats.h"

typedef struct {
    uint32_t hz, mhz, kind, bytes, width, height, index, seed;
    uint8_t *a, *b;
    gui_surface_t surface;
    block_device_t *disk;
    vfs_dir_entry_t *entries;
    bool pm;
    bk_perf_benchmark_extended_t *extended;
    uint32_t last_lba, last_sectors;
} perfdetail_context_t;
static volatile uint32_t perfdetail_sink;

static void perfdetail_trace_begin(perfdetail_context_t *x) {
    if (!x->extended) return;
    kmemset(g_bench_trace_scopes, 0, sizeof(g_bench_trace_scopes));
    g_bench_trace_tid = task_current_tid();
    g_bench_trace_active = true;
}

static void perfdetail_trace_end(perfdetail_context_t *x,
                                 const bk_bench_case_t *c, uint32_t sample) {
    if (!x->extended) return;
    g_bench_trace_active = false;
    bk_perf_benchmark_extended_t *e = x->extended;
    if (e->trace_count >= BK_BENCH_TRACE_RECORDS) { e->trace_dropped++; return; }
    bk_bench_trace_record_t *r = &e->trace[e->trace_count++];
    r->case_index = (uint32_t)(c - e->base.cases); r->sample_index = sample;
    r->lba = x->last_lba; r->sectors = x->last_sectors;
    static const perf_scope_id_t scopes[BK_BENCH_TRACE_PHASES] = {
        PERF_SCOPE_BENCH_PREP, PERF_SCOPE_GFX_PRESENT, PERF_SCOPE_GFX_FLUSH,
        PERF_SCOPE_ATI_COPY_2D, PERF_SCOPE_ATI_LOCK, PERF_SCOPE_ATI_FIFO_2D,
        PERF_SCOPE_ATI_IDLE_2D, PERF_SCOPE_ATI_CACHE_2D, PERF_SCOPE_ATI_BITBLT,
        PERF_SCOPE_GFX_RETRACE, PERF_SCOPE_BLOCK_READ, PERF_SCOPE_BLOCK_LOCK
    };
    for (uint32_t i = 0; i < BK_BENCH_TRACE_PHASES; ++i) {
        const perf_scope_stat_t *s = &g_bench_trace_scopes[scopes[i]];
        r->phase[i] = (bk_bench_phase_t){s->calls,
            perfmon_cycles_to_us(s->total_cycles, x->mhz),
            s->units, s->polls, s->timeouts};
    }
}

static bk_bench_case_t *perfdetail_case(bk_perf_benchmark_detail_t *d,
                                       const char *name, const char *note) {
    if (d->case_count >= BK_BENCH_MAX_CASES) return NULL;
    bk_bench_case_t *c = &d->cases[d->case_count++];
    kprintf("[BENCH2] %s\n", name);
    perfmon_copy_text(c->name, sizeof(c->name), name);
    perfmon_copy_text(c->note, sizeof(c->note), note);
    c->operations = 1;
    return c;
}

static uint32_t perfdetail_elapsed(perfdetail_context_t *x, perfbench_stamp_t s,
                                   bk_bench_case_t *c) {
    uint32_t ticks = pit_get_ticks() - s.ticks;
    uint32_t pm;
    if (s.pm_valid && acpi_pm_read(&pm)) {
        uint32_t mask = acpi_pm_mask();
        uint64_t delta = (pm - s.pm) & mask;
        uint64_t period = (uint64_t)mask + 1ULL;
        uint64_t expected = (uint64_t)ticks * ACPI_PM_HZ / x->hz;
        if (expected > delta + period / 2ULL)
            delta += ((expected-delta+period/2ULL)/period)*period;
        return perfmon_u64_to_u32(delta*1000000ULL/ACPI_PM_HZ);
    }
    if (x->mhz) {
        uint32_t us = perfmon_cycles_to_us(perfmon_read_tsc()-s.cycles,x->mhz);
        uint64_t coarse = (uint64_t)ticks*1000000ULL/x->hz;
        if (ticks<3U || ((uint64_t)us>=coarse*7ULL/10ULL &&
                        (uint64_t)us<=coarse*13ULL/10ULL)) return us;
    }
    /* Track every fallback: never publish PIT-quantized frame tails as
     * high-resolution results, or a zero-tick duration as 1 us. */
    c->flags |= BK_BENCH_COARSE;
    return perfmon_u64_to_u32((uint64_t)ticks*1000000ULL/x->hz);
}

/* One operation has a fixed, documented work size. */
static bool perfdetail_operation(perfdetail_context_t *x) {
    switch (x->kind) {
    case 0: {
        uint32_t a = perfdetail_sink ^ 0x13579bdfU;
        for (uint32_t i = 0; i < 65536U; ++i)
            a = (a * 1664525U + 1013904223U) ^ (a >> 13);
        perfdetail_sink = a;
        break;
    }
    case 1: kmemcpy(x->b, x->a, x->bytes); perfdetail_sink ^= x->b[x->index++ % x->bytes]; break;
    case 2: kmemset(x->b, (int)x->index++, x->bytes); perfdetail_sink ^= x->b[x->bytes - 1]; break;
    case 3: {
        /* Data-dependent loads through a deterministically shuffled cycle;
         * the next address is unavailable until the previous load completes. */
        volatile uint32_t *chain = (volatile uint32_t *)x->a;
        uint32_t p = x->index;
        for (uint32_t i = 0; i < 65536U; ++i) p = chain[p];
        x->index = p; perfdetail_sink ^= p;
        break;
    }
    case 4:
        gui_gfx_fill_gradient(&x->surface,
            (gui_rect_t){0, 0, (int)x->width, (int)x->height}, 0x203060, 0x90a0c0);
        for (uint32_t i = 0; i < 32; ++i)
            gui_gfx_draw_line(&x->surface, 0, i * x->height / 32,
                              x->width - 1, x->height - 1 - i * x->height / 32, 0xffffff);
        perfdetail_sink ^= x->surface.pixels[x->index++ % (x->width * x->height)];
        break;
    case 5: task_yield(); break;
    case 6: {
        uint32_t count;
        return vfs_listdir("/SYSTEM/PROGRAMS", x->entries, 64, &count);
    }
    case 7: case 8: {
        uint32_t sectors = x->bytes / x->disk->sector_size;
        uint32_t span = x->disk->sector_count - sectors + 1;
        uint32_t lba;
        if (x->kind == 8) {
            x->seed = x->seed * 1664525U + 1013904223U;
            lba = x->seed % span;
        } else { lba = x->index % span; x->index += sectors; }
        x->last_lba = lba; x->last_sectors = sectors;
        uint64_t started = perfmon_scope_begin();
        bool ok = block_read(x->disk, lba, (uint8_t)sectors, x->a);
        perfmon_scope_end(PERF_SCOPE_BLOCK_READ, started);
        return ok;
    }
    }
    return true;
}

static void perfdetail_measure(bk_bench_case_t *c, perfdetail_context_t *x,
                                bool batch) {
    if (!c) return;
    c->status = BK_BENCH_OK;
    c->work_bytes = x->bytes;
    c->warmups = 2;
    /* Warm the workload, not the whole medium; no claim of cold-cache I/O. */
    for (uint32_t i = 0; i < c->warmups; ++i)
        if (!perfdetail_operation(x)) { c->status = BK_BENCH_FAILED; ++c->errors; return; }
    if (batch) {
        c->flags |= BK_BENCH_BATCHED;
        /* At least ~20 ms per sample, including on the 100-Hz Dell profile.
         * This calibration is excluded from the sample distribution. */
        for (;;) {
            perfbench_stamp_t s = perfbench_stamp();
            for (uint32_t j = 0; j < c->operations; ++j)
                if (!perfdetail_operation(x)) { c->status = BK_BENCH_FAILED; ++c->errors; return; }
            if (perfdetail_elapsed(x, s, c) >= 20000U || c->operations >= 4096U) break;
            c->operations *= 2U;
        }
    }
    for (uint32_t i = 0; i < BK_BENCH_SAMPLES; ++i) {
        if (!batch) perfdetail_trace_begin(x);
        perfbench_stamp_t s = perfbench_stamp();
        bool ok = true;
        for (uint32_t j = 0; j < c->operations; ++j)
            if (!perfdetail_operation(x)) { ok = false; break; }
        uint32_t us = perfdetail_elapsed(x, s, c);
        if (!batch) perfdetail_trace_end(x, c, i);
        if (!ok) { c->status = BK_BENCH_FAILED; ++c->errors; break; }
        c->raw_us[c->samples++] = us;
        task_yield();
    }
    perfbench_statistics(c);
    if (c->flags & BK_BENCH_COARSE) c->status = c->errors ? BK_BENCH_FAILED : BK_BENCH_UNRESOLVED;
}

static void perfdetail_present(bk_perf_benchmark_detail_t *d,
                               perfdetail_context_t *x, uint32_t width,
                               uint32_t height, bool sparse) {
    bk_bench_case_t *c = perfdetail_case(d,
        sparse ? "Presentar 4 esquinas" : width == d->width && height == d->height
            ? "Presentar pantalla completa" : width <= 160 ? "Presentar 160x120" : "Presentar 640x360",
        "Relleno+presentacion+flush/fence; sin cadencia GUI. Pantalla restaurada.");
    gui_desktop_t *desktop = gui_get_desktop();
    if (!c) return;
    if (!desktop || !desktop->surface.pixels || !width || !height) {
        perfmon_copy_text(c->note, sizeof(c->note), "Omitida: escritorio grafico no disponible.");
        return;
    }
    uint32_t backup_bytes = d->width * d->height * sizeof(uint32_t);
    uint32_t *backup = kmalloc(backup_bytes);
    if (!backup) {
        perfmon_copy_text(c->note, sizeof(c->note), "Omitida: memoria insuficiente para respaldar la pantalla.");
        return;
    }
    c->flags = BK_BENCH_FRAME;
    c->work_bytes = width * height * 4U * (sparse ? 4U : 1U);
    c->warmups = 2;
    c->status = BK_BENCH_OK;
    gui_rect_t rects[4] = {{0, 0, (int)width, (int)height},
        {(int)(d->width-width), 0, (int)width, (int)height},
        {0, (int)(d->height-height), (int)width, (int)height},
        {(int)(d->width-width), (int)(d->height-height), (int)width, (int)height}};
    uint8_t n = sparse ? 4 : 1;
    /* Hold the paint lock only across a single sample, allowing desktop work
     * between samples. Backup/restore are outside the timed operation. */
    for (uint32_t i = 0; i < BK_BENCH_SAMPLES + c->warmups; ++i) {
        gui_desktop_paint_lock();
        gui_surface_t *s = &desktop->surface;
        gui_rect_t clip = s->clip;
        s->clip = (gui_rect_t){0, 0, (int)d->width, (int)d->height};
        for (uint32_t row = 0; row < d->height; ++row)
            kmemcpy(backup + row*d->width, s->pixels + row*s->pitch, d->width*4U);
        if (i >= c->warmups) perfdetail_trace_begin(x);
        perfbench_stamp_t start = perfbench_stamp();
        uint64_t prep_started = perfmon_scope_begin();
        for (uint32_t j = 0; j < n; ++j) gui_gfx_fill_rect(s, rects[j], 0x304050U + i*0x020202U);
        perfmon_scope_end(PERF_SCOPE_BENCH_PREP, prep_started);
        uint64_t present_started = perfmon_scope_begin();
        gui_gfx_present_rects(s, rects, n);
        perfmon_scope_end(PERF_SCOPE_GFX_PRESENT, present_started);
        uint64_t flush_started = perfmon_scope_begin();
        bool ok = gfx_flush();
        if (ok) ok = gfx_wait_fence(gfx_last_fence());
        perfmon_scope_end(PERF_SCOPE_GFX_FLUSH, flush_started);
        uint32_t us = perfdetail_elapsed(x, start, c);
        if (i >= c->warmups) perfdetail_trace_end(x, c, i-c->warmups);
        for (uint32_t row = 0; row < d->height; ++row)
            kmemcpy(s->pixels + row*s->pitch, backup + row*d->width, d->width*4U);
        gui_gfx_present_rects(s, rects, n);
        if (!gfx_flush() || !gfx_wait_fence(gfx_last_fence())) ok = false;
        s->clip = clip;
        gui_desktop_paint_unlock();
        if (!ok) { c->status = BK_BENCH_FAILED; ++c->errors; break; }
        if (i >= c->warmups) c->raw_us[c->samples++] = us;
        task_yield();
    }
    kfree(backup);
    perfbench_statistics(c);
    if ((c->flags & BK_BENCH_COARSE) && !c->errors) c->status = BK_BENCH_UNRESOLVED;
}

int perfmon_benchmark_detailed(bk_perf_benchmark_detail_t *d, uint32_t size) {
    /* Reject incompatible buffers before writing anything. Never resize v1. */
    if (!d || (size != sizeof(*d) && size != sizeof(bk_perf_benchmark_extended_t)) ||
        g_reporting || task_cpu_count() > 1U ||
        task_kernel_stack_remaining() < 24576U) return 1;
    kmemset(d, 0, size);
    d->struct_size = sizeof(*d); d->version = BK_BENCH_VERSION;
    perfdetail_context_t x;
    kmemset(&x, 0, sizeof(x));
    if (size == sizeof(bk_perf_benchmark_extended_t)) {
        x.extended = (bk_perf_benchmark_extended_t *)d;
        x.extended->trace_version = BK_BENCH_TRACE_VERSION;
    }
    uint32_t started = pit_get_ticks();
    x.hz = pit_get_frequency_hz(); if (!x.hz) return 1;
    g_reporting = true;
    x.pm = acpi_pm_init(); x.mhz = perfbench_calibrate_tsc(x.hz);
    d->timer_hz = x.hz; d->tsc_mhz = x.mhz;
    d->clock_resolution_us = x.pm || x.mhz ? 1 : (1000000U+x.hz-1U)/x.hz;
    perfmon_copy_text(d->clock, sizeof(d->clock), x.pm ? "ACPI PM" : x.mhz ? "TSC calibrado/PIT" : "PIT (baja resolucion)");
    d->target_fps = compat_mode_gui_target_fps();
    d->gfx_caps = gfx_driver_capabilities();
    perfmon_copy_text(d->driver, sizeof(d->driver), gfx_driver_name());
    perfmon_copy_text(d->root_device, sizeof(d->root_device), vfs_get_mount_name());
    system_memory_info_t memory; mm_get_system_info(&memory);
    d->ram_free_bytes = memory.free_bytes;
    gui_desktop_t *desktop = gui_get_desktop();
    if (desktop) { d->width = desktop->surface.width; d->height = desktop->surface.height; }
    const gfx_info_t *gfx = gfx_get_info();
    d->bpp = gfx ? gfx->bpp : 0U;
    if (x.extended) {
        x.extended->trace_tsc_mhz = x.mhz;
        x.extended->framebuffer = gfx ? gfx->framebuffer : 0U;
        x.extended->scanout_pitch = gfx ? gfx->pitch : 0U;
        x.extended->ram_pitch = desktop ? desktop->surface.pitch * 4U : 0U;
    }
    bk_bench_case_t *c = perfdetail_case(d, "CPU mezcla entera", "65536 iteraciones dependientes por operacion; no mide frecuencia.");
    x.kind = 0; perfdetail_measure(c, &x, true);
    const uint32_t sizes[] = {16U*1024U, 256U*1024U, 2U*1024U*1024U};
    for (uint32_t k = 0; k < 3; ++k) {
        const char *copy[] = {"RAM copia 16 KiB", "RAM copia 256 KiB", "RAM copia 2 MiB"};
        const char *fill[] = {"RAM relleno 16 KiB", "RAM relleno 256 KiB", "RAM relleno 2 MiB"};
        const char *chase[] = {"RAM cadena 16 KiB", "RAM cadena 256 KiB", "RAM cadena 2 MiB"};
        x.bytes = sizes[k]; x.index = 0;
        x.a = kmalloc(x.bytes); x.b = kmalloc(x.bytes);
        for (uint32_t kind = 1; kind <= 3; ++kind) {
            c = perfdetail_case(d, kind == 1 ? copy[k] : kind == 2 ? fill[k] : chase[k],
                kind == 3 ? "65536 accesos dependientes; recorrido permutado. Tiempo por cadena, no por acceso." : "Bytes utiles por operacion; datos calientes. No es STREAM estandar.");
            if (!x.a || !x.b) {
                perfmon_copy_text(c->note, sizeof(c->note), "Omitida: memoria insuficiente para los dos buffers.");
                continue;
            }
            kmemset(x.a, 0x5a, x.bytes);
            if (kind == 3) {
                uint32_t words = x.bytes/4U;
                uint32_t *order = (uint32_t *)x.b;
                uint32_t seed = 0xb1e5U;
                for (uint32_t i = 0; i < words; ++i) order[i] = i;
                for (uint32_t i = words-1U; i; --i) {
                    seed = seed*1664525U+1013904223U;
                    uint32_t j = seed % (i+1U), saved = order[i];
                    order[i] = order[j]; order[j] = saved;
                }
                for (uint32_t i = 0; i < words; ++i)
                    ((uint32_t *)x.a)[order[i]] = order[(i+1U) % words];
            }
            x.kind = kind; x.index = 0;
            uint32_t bytes = x.bytes;
            perfdetail_measure(c, &x, true);
            if (kind == 3) c->work_bytes = c->kib_s = 0; /* not bandwidth */
            x.bytes = bytes;
        }
        if (x.a) kfree(x.a);
        if (x.b) kfree(x.b);
        x.a = x.b = NULL;
    }
    x.width = d->width; x.height = d->height;
    c = perfdetail_case(d, "Dibujo software pantalla", "Gradiente y 32 lineas en RAM; no ejecuta el compositor de ventanas.");
    x.a = kmalloc(x.width*x.height*4U);
    if (x.a && x.width && x.height) {
        x.surface = (gui_surface_t){.pixels=(uint32_t *)x.a, .width=x.width, .height=x.height,
            .pitch=x.width, .clip={0,0,(int)x.width,(int)x.height}};
        x.bytes=x.width*x.height*4U; x.kind=4; perfdetail_measure(c,&x,true);
    }
    if (x.a) kfree(x.a);
    x.a=NULL;
    if (d->width && d->height) {
        perfdetail_present(d,&x,d->width<160?d->width:160,d->height<120?d->height:120,false);
        perfdetail_present(d,&x,d->width<640?d->width:640,d->height<360?d->height:360,false);
        perfdetail_present(d,&x,d->width,d->height,false);
        perfdetail_present(d,&x,d->width<160?d->width:160,d->height<120?d->height:120,true);
    }
    x.bytes=0; x.kind=5;
    c=perfdetail_case(d,"Scheduler yield","Puede no cambiar de tarea si no hay otra lista; no es latencia de input.");
    perfdetail_measure(c,&x,true);
    c=perfdetail_case(d,"Despertar un tick (tarde)","Inicio alineado al PIT; retraso sobre un tick. Incluye cuantizacion y planificador.");
    c->status=BK_BENCH_OK;
    for (uint32_t i=0;i<BK_BENCH_SAMPLES;++i) {
        uint32_t tick = pit_get_ticks();
        while (pit_get_ticks() == tick) __asm__ volatile ("pause");
        perfbench_stamp_t s=perfbench_stamp(); task_sleep(1);
        uint32_t us=perfdetail_elapsed(&x,s,c), requested=1000000U/x.hz;
        c->raw_us[c->samples++]=us>requested?us-requested:0;
    }
    perfbench_statistics(c);
    /* Zero late time is a valid result, not an unresolved duration. */
    if (!(c->flags&BK_BENCH_COARSE)) c->status=BK_BENCH_OK;
    x.kind=6; x.entries=kmalloc(64U*sizeof(vfs_dir_entry_t));
    c=perfdetail_case(d,"Directorio SYSTEM/PROGRAMS","Listado caliente, hasta 64 entradas; no representa carga completa de apps.");
    if (x.entries) { perfdetail_measure(c,&x,true); kfree(x.entries); }
    /* Root device first, then at most two other writable-class media.
     * Partition views and whole disks remain explicitly named in the report. */
    block_device_t *root=block_get(vfs_get_mount_name());
    uint32_t tested=0;
    for (uint32_t i=0;i<=block_count() && tested<3;++i) {
        block_device_t *dev=i==0?root:block_at(i-1U);
        if (!dev || (i && dev==root) || !dev->read || (dev->sector_size & (dev->sector_size-1U)) ||
            !dev->sector_size || dev->sector_count<256 || dev->type==BLOCK_DEVICE_ATAPI) continue;
        ++tested; x.disk=dev; x.a=kmalloc(65536U); x.seed=0xb1e5U; x.index=0;
        for (uint32_t kind=7;kind<=8;++kind) {
            char name[48];
            perfmon_copy_text(name,sizeof(name),dev->name);
            uint32_t n=kstrlen(name);
            perfmon_copy_text(name+n,sizeof(name)-n,kind==7?" lectura secuencial 64KiB":" lectura aleatoria 4KiB");
            c=perfdetail_case(d,name,"Solo lectura; cache del dispositivo/SO no vaciada; semilla 0xb1e5. Sin escrituras.");
            if (!c || !x.a) continue;
            uint32_t wanted=kind==7?65536U:4096U;
            uint32_t sectors=(wanted+dev->sector_size-1U)/dev->sector_size;
            if (sectors>255U) sectors=255U;
            x.bytes=sectors*dev->sector_size; x.kind=kind;
            perfdetail_measure(c,&x,false);
        }
        if (x.a) kfree(x.a);
    x.a=NULL;
    }
    d->elapsed_ms=perfmon_u64_to_u32((uint64_t)(pit_get_ticks()-started)*1000ULL/x.hz);
    g_reporting=false;
    perfmon_reset();
    return 0;
}
