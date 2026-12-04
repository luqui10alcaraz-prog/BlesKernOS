#!/usr/bin/env python3
"""Exercise the production icon painter with full and compact surface storage."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def function(source, name):
    start = re.search(r'^[\w ]+\b' + name + r'\(', source, re.MULTILINE).start()
    end = source.index('\n}', start) + 2
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default='gcc')
    args = parser.parse_args()
    desktop = (ROOT / 'system/desktop/deskmanager.c').read_text(encoding='utf-8')
    raster = (ROOT / 'gui/raster.inc').read_text(encoding='utf-8')
    code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { int x, y, w, h; } gui_rect_t;
typedef struct {
    uint32_t *pixels;
    int width, height, pitch, origin_x, origin_y, storage_width, storage_height;
    gui_rect_t clip;
} gui_surface_t;

static bool gui_rect_intersect(gui_rect_t a, gui_rect_t b, gui_rect_t *out) {
    int x = a.x > b.x ? a.x : b.x;
    int y = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    if (right <= x || bottom <= y) return false;
    *out = (gui_rect_t){x, y, right - x, bottom - y};
    return true;
}
''' + '\n'.join(function(raster, name) for name in (
        'gui_channel', 'gui_gfx_get_clip', 'gui_color_blend')) + '\n' + function(
        desktop, 'program_draw_icon_pixels') + r'''

static void check(int x, int y, bool compact, gui_rect_t clip) {
    uint32_t target[128];
    const uint32_t icon[] = {
        0xffff0000, 0x0000ff00, 0x800000ff,
        0xff00ff00, 0xffffffff, 0xff000000
    };
    for (unsigned i = 0; i < 128; ++i) target[i] = 0x00224466;
    gui_surface_t surface = {
        target, compact ? 800 : 4, compact ? 600 : 3, 6, x, y,
        compact ? 4 : 0, compact ? 3 : 0, clip
    };
    program_draw_icon_pixels(&surface, x - 1, y, icon, 3, 2);
    for (unsigned i = 0; i < 128; ++i) {
        int dx = (int)(i % 6);
        int dy = (int)(i / 6);
        uint32_t expected = 0x00224466;
        if (dx < 2 && dy < 2 && x + dx >= clip.x && x + dx < clip.x + clip.w &&
                y + dy >= clip.y && y + dy < clip.y + clip.h) {
            uint32_t src = icon[dy * 3 + dx + 1];
            expected = gui_color_blend(expected, src, (uint8_t)(src >> 24));
        }
        assert(target[i] == expected);
    }
}

int main(void) {
    check(0, 0, false, (gui_rect_t){0, 0, 4, 3});
    check(7, 8, true, (gui_rect_t){0, 0, 20, 20});
    check(7, 8, true, (gui_rect_t){8, 9, 1, 1});
    check(-3, -2, true, (gui_rect_t){-4, -3, 10, 10});
    puts("PASS icon storage origin, clipping, alpha and row padding");
}
'''
    with tempfile.TemporaryDirectory(prefix='bk-icon-raster-') as directory:
        source = Path(directory) / 'test.c'
        binary = Path(directory) / 'test.exe'
        source.write_text(code, encoding='utf-8')
        subprocess.run([args.cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                        str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
