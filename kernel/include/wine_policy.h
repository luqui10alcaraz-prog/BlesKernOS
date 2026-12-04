#ifndef WINE_POLICY_H
#define WINE_POLICY_H

#include "memory.h"

#ifndef BLESK_WINE_LOW_RAM_EXPERIMENT
#define BLESK_WINE_LOW_RAM_EXPERIMENT 0
#endif

/* Use installed E820 RAM, never heap capacity, free RAM or swap capacity. */
static inline bool wine_memory_allowed(void) {
    /* The bypass is for disposable diagnostic builds only. Normal builds
     * retain the admission rule until low-memory workloads are validated. */
    return BLESK_WINE_LOW_RAM_EXPERIMENT ||
           mm_total_bytes() > 128U * 1024U * 1024U;
}

#endif
