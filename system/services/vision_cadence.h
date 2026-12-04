#ifndef VISION_CADENCE_H
#define VISION_CADENCE_H

/* Credit is in tick*frames/second units. Preserve fractional periods instead
 * of truncating hz/fps (100/30 used to schedule 33.3 frames/second). Keep at
 * most one overdue frame, plus its phase: slow painters never catch up in a
 * burst. Unsigned tick subtraction also handles the PIT counter wrapping. */
typedef struct {
    uint32_t tick, credit;
} vision_cadence_t;

static inline void vision_cadence_update(vision_cadence_t *c, uint32_t now,
                                          uint32_t hz, uint32_t fps) {
    uint64_t credit = c->credit + (uint64_t)(now - c->tick) * fps;
    c->tick = now;
    c->credit = credit >= hz ? hz + (uint32_t)(credit % hz) : (uint32_t)credit;
}

static inline bool vision_cadence_due(const vision_cadence_t *c, uint32_t hz) {
    return c->credit >= hz;
}

static inline uint32_t vision_cadence_wait(const vision_cadence_t *c,
                                           uint32_t hz, uint32_t fps) {
    if (vision_cadence_due(c, hz)) return 1U;
    return (hz - c->credit + fps - 1U) / fps;
}

#endif
