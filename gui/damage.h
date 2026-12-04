#ifndef GUI_DAMAGE_H
#define GUI_DAMAGE_H

/* Bounded, allocation-free damage. Keep distant updates separate; on
 * overflow merge into the rectangle that adds the fewest extra pixels. */
#define GUI_DAMAGE_MAX 8U

static inline uint32_t gui_damage_area(gui_rect_t r) {
    return (uint32_t)r.w * (uint32_t)r.h;
}

/* The interaction outline paints two pixels inward, not its interior. */
static inline uint8_t gui_outline_regions(gui_rect_t r,gui_rect_t out[4]) {
    if(r.w<=0 || r.h<=0)return 0;
    if(r.w<=4 || r.h<=4){out[0]=r;return 1;}
    out[0]=(gui_rect_t){r.x,r.y,r.w,2};
    out[1]=(gui_rect_t){r.x,r.y+r.h-2,r.w,2};
    out[2]=(gui_rect_t){r.x,r.y+2,2,r.h-4};
    out[3]=(gui_rect_t){r.x+r.w-2,r.y+2,2,r.h-4};
    return 4;
}

/* Disjoint pieces of area outside one opaque rectangle, at most four. */
static inline uint8_t gui_rect_subtract(gui_rect_t area, gui_rect_t hole,
                                        gui_rect_t out[4]) {
    gui_rect_t cut;
    uint8_t count = 0;
    if (area.w <= 0 || area.h <= 0) return 0;
    if (!gui_rect_intersect(area, hole, &cut)) { out[0] = area; return 1; }
    if (cut.y > area.y)
        out[count++] = (gui_rect_t){area.x, area.y, area.w, cut.y-area.y};
    if (cut.y+cut.h < area.y+area.h)
        out[count++] = (gui_rect_t){area.x, cut.y+cut.h, area.w,
                                   area.y+area.h-cut.y-cut.h};
    if (cut.x > area.x)
        out[count++] = (gui_rect_t){area.x, cut.y, cut.x-area.x, cut.h};
    if (cut.x+cut.w < area.x+area.w)
        out[count++] = (gui_rect_t){cut.x+cut.w, cut.y,
                                   area.x+area.w-cut.x-cut.w, cut.h};
    return count;
}

static inline void gui_damage_add(gui_rect_t *rects, uint8_t *count,
                                  gui_rect_t rect) {
    if (rect.w <= 0 || rect.h <= 0) return;
    for (uint8_t i = 0; i < *count;) {
        gui_rect_t joined = gui_rect_union(rects[i], rect);
        gui_rect_t overlap;
        uint32_t area = gui_damage_area(rects[i]) + gui_damage_area(rect);
        if (gui_rect_intersect(rects[i], rect, &overlap))
            area -= gui_damage_area(overlap);
        if (gui_damage_area(joined) <= area) {
            rect = joined;
            rects[i] = rects[--*count];
            i = 0;
        } else i++;
    }
    if (*count < GUI_DAMAGE_MAX) {
        rects[(*count)++] = rect;
        return;
    }
    uint8_t best = 0;
    uint32_t cost = 0xFFFFFFFFU;
    for (uint8_t i = 0; i < *count; i++) {
        uint32_t added = gui_damage_area(gui_rect_union(rects[i], rect)) -
                         gui_damage_area(rects[i]);
        if (added < cost) { best = i; cost = added; }
    }
    rects[best] = gui_rect_union(rects[best], rect);
}
#endif
