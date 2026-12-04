#include "../../kernel/include/api.h"
static volatile uint32_t heartbeats;
static volatile bool stop;
static void heartbeat(void *arg) {
    (void)arg;
    while (!stop) { heartbeats++; bk_sys_sleep_ticks(1U); }
}
void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_sys_sleep_ms(3000U);
    int thread = bk_proc_spawn_thread("bench-peer", heartbeat, NULL);
    bk_perf_benchmark_t result;
    uint32_t before = heartbeats;
    int status = bk_perf_benchmark(&result);
    bool ok = status == 0 && thread >= 0 && heartbeats > before &&
        (result.available_mask & PERFMON_BENCH_TIMER) &&
        (result.available_mask & PERFMON_BENCH_SCHEDULER);
    bk_perf_benchmark_extended_t *e = bk_sys_alloc(sizeof(*e));
    if (!e) ok = false;
    else {
        /* Reject wrong sizes without writing even the v2 prefix. */
        e->base.version = 0xdeadbeefU;
        int invalid = bk_perf_benchmark_detailed(&e->base, sizeof(*e)-1U);
        ok = ok && invalid != 0 && e->base.version == 0xdeadbeefU;
        int legacy = bk_perf_benchmark_detailed(&e->base, sizeof(e->base));
        ok = ok && legacy == 0 && e->base.version == BK_BENCH_VERSION;
        int extended = bk_perf_benchmark_detailed(&e->base, sizeof(*e));
        ok = ok && extended == 0 && e->trace_version == BK_BENCH_TRACE_VERSION &&
             e->trace_count >= 124 && !e->trace_dropped;
        uint32_t graphics=0,storage=0;
        for (uint32_t i=0;i<e->trace_count && i<BK_BENCH_TRACE_RECORDS;i++) {
            const bk_bench_trace_record_t *r=&e->trace[i];
            if(r->case_index>=e->base.case_count || r->sample_index>=BK_BENCH_SAMPLES) {ok=false;break;}
            if(r->phase[0].calls && r->phase[1].calls && r->phase[2].calls) graphics++;
            if(r->sectors && r->phase[10].calls) storage++;
        }
        ok = ok && graphics == 124 && storage >= 62;
        kprintf("[BENCHTEST:TRACE] legacy=%u extended=%u records=%u graphics=%u storage=%u dropped=%u\n",
                legacy,extended,e->trace_count,graphics,storage,e->trace_dropped);
        bk_sys_free(e);
    }
    stop = true;
    bk_sys_sleep_ms(100U);
    kprintf("[BENCHTEST] yields=%u/s sched=%u timer=%u late_avg=%u late_max=%u disk=%u peers=%u\n",
        result.scheduler_yields_s,result.scheduler_score,result.timer_score,
        result.timer_average_late_us,result.timer_max_late_us,result.disk_score,
        heartbeats-before);
    kprintf("[BENCHTEST] DONE result=%s\n",ok ? "PASS" : "FAIL");
}
