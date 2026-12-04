#ifndef BLESKERNOS_BENCHMARK_H
#define BLESKERNOS_BENCHMARK_H
/* Fixed-width, versioned ABI; the v1 benchmark remains unchanged. */
#define BK_BENCH_VERSION 2U
#define BK_BENCH_MAX_CASES 32U
#define BK_BENCH_SAMPLES 31U
#define BK_BENCH_SKIPPED 0U
#define BK_BENCH_OK 1U
#define BK_BENCH_FAILED 2U
#define BK_BENCH_UNRESOLVED 3U
#define BK_BENCH_FRAME 1U
#define BK_BENCH_BATCHED 2U
#define BK_BENCH_COARSE 4U

typedef struct {
    char name[48];
    char note[96];
    uint32_t status, flags, work_bytes, operations, warmups, samples, errors;
    uint32_t min_us, median_us, p95_us, p99_us, max_us, average_us;
    uint32_t kib_s, over_16ms, over_33ms;
    /* Raw batch durations. Statistics above are per operation. */
    uint32_t raw_us[BK_BENCH_SAMPLES];
} bk_bench_case_t;

typedef struct {
    uint32_t struct_size, version, case_count, elapsed_ms;
    uint32_t timer_hz, clock_resolution_us, tsc_mhz, target_fps;
    uint32_t width, height, bpp, gfx_caps, ram_free_bytes;
    char clock[32], driver[24], root_device[16];
    bk_bench_case_t cases[BK_BENCH_MAX_CASES];
} bk_perf_benchmark_detail_t;

/* Optional append-only diagnostics. The v2 prefix and legacy buffer size stay
 * valid. Times here use calibrated TSC, while raw_us retains the main clock.
 * Inclusive/nested phases MUST NOT be added together. Zero calls means that
 * a path was not observed, not that the hardware operation took zero time. */
#define BK_BENCH_TRACE_VERSION 1U
#define BK_BENCH_TRACE_PHASES 12U
#define BK_BENCH_TRACE_RECORDS 320U
typedef struct {
    uint32_t calls, us, units, polls, timeouts;
} bk_bench_phase_t;
typedef struct {
    uint32_t case_index, sample_index, lba, sectors;
    bk_bench_phase_t phase[BK_BENCH_TRACE_PHASES];
} bk_bench_trace_record_t;
typedef struct {
    bk_perf_benchmark_detail_t base;
    uint32_t trace_version, trace_count, trace_dropped, trace_tsc_mhz;
    uint32_t framebuffer, scanout_pitch, ram_pitch;
    bk_bench_trace_record_t trace[BK_BENCH_TRACE_RECORDS];
} bk_perf_benchmark_extended_t;
#endif
