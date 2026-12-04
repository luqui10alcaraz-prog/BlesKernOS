#ifndef PERFBENCH_STATS_H
#define PERFBENCH_STATS_H
/* Nearest-rank percentiles; with 31 observations p99 is the maximum.
 * Keep raw batch durations: rounding an operation below 1 us is unresolved. */
static void perfbench_statistics(bk_bench_case_t *c) {
    uint32_t sorted[BK_BENCH_SAMPLES];
    uint64_t sum = 0;
    uint32_t n = c->samples;
    if (!n || n > BK_BENCH_SAMPLES || !c->operations || c->operations > 4096U) return;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t value = c->raw_us[i];
        sum += value;
        uint32_t j = i;
        while (j && sorted[j - 1] > value) {
            sorted[j] = sorted[j - 1]; --j;
        }
        sorted[j] = value;
        if ((c->flags & BK_BENCH_FRAME) && value > 16667U) ++c->over_16ms;
        if ((c->flags & BK_BENCH_FRAME) && value > 33333U) ++c->over_33ms;
    }
    c->min_us = sorted[0] / c->operations;
    c->median_us = sorted[n / 2] / c->operations;
    c->p95_us = sorted[(95U * n + 99U) / 100U - 1U] / c->operations;
    c->p99_us = sorted[(99U * n + 99U) / 100U - 1U] / c->operations;
    c->max_us = sorted[n - 1] / c->operations;
    c->average_us = (uint32_t)(sum / ((uint64_t)n * c->operations));
    if (sum && c->work_bytes) {
        uint64_t bytes = (uint64_t)c->work_bytes * c->operations * n;
        uint64_t kib_us = (bytes / 1024ULL) * 1000000ULL +
                          (bytes % 1024ULL) * 1000000ULL / 1024ULL;
        uint64_t rate = kib_us / sum;
        c->kib_s = rate > 0xffffffffULL ? 0xffffffffU : (uint32_t)rate;
    }
    if (!c->median_us && c->status == BK_BENCH_OK) c->status = BK_BENCH_UNRESOLVED;
}
#endif
