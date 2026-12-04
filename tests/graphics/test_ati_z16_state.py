#!/usr/bin/env python3
"""Check production R128 Z16 register addresses against linear VRAM accesses.

The memory model checks register units and isolation, not ATI rasterization.
The driver also runs LESS/GREATER and Z16 readback tests on the real device.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'kernel/drivers/graphics/ati_rage128_3d_dvr.c').read_text()
gfx = (ROOT / 'kernel/include/gfx3d.h').read_text()

def function(signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2] + '\n'

code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef int gfx3d_format_t;
#define GFX3D_FORMAT_ARGB8888 2
#define GFX3D_SURFACE_TEXTURE 2
'''
code += source[source.index('#define ATI_VENDOR_ID'):source.index('typedef union')]
start = source.index('typedef struct {\n    bool used;')
code += source[start:source.index('} r1283d_surface_t;', start) + len('} r1283d_surface_t;')]
code += '\n' + gfx[gfx.index('#define GFX3D_DRAW_DEPTH_TEST'):gfx.index('\ntypedef struct {\n    bool available;')]
code += r'''
static uint32_t registers[0x2000/4], writes;
static bool r1283d_emit_reg(uint32_t reg, uint32_t value) {
    assert(reg < sizeof(registers)); registers[reg/4] = value; writes++; return true;
}
'''
for signature in ['static uint32_t r1283d_pitch_offset(',
                  'static bool r1283d_power_of_two_log(',
                  'static bool r1283d_valid_texture(',
                  'static uint32_t r1283d_depth_compare(',
                  'static bool r1283d_program_state(']:
    code += function(signature)
code += r'''
static unsigned char vram[8U*1024U*1024U];
static bool compare(unsigned function, uint16_t incoming, uint16_t old) {
    switch (function) {
    case 0: return false; case 1: return incoming<old;
    case 2: return incoming<=old; case 3: return incoming==old;
    case 4: return incoming>=old; case 5: return incoming>old;
    case 6: return incoming!=old; default: return true;
    }
}
int main(void) {
    const unsigned widths[]={32,317,400};
    const unsigned bases[]={0x340000,0x650000};
    const unsigned expected_functions[]={0,1,3,2,5,6,4,7};
    for(unsigned b=0;b<2;b++) for(unsigned w=0;w<3;w++) for(unsigned f=0;f<8;f++) {
        r1283d_surface_t target={.width=widths[w],.height=32,.bytes_per_pixel=4,
            .pitch=ALIGN_UP(widths[w]*4,32),.offset=bases[b],.depth_page_count=1,
            .depth_offset=bases[b]+0x40000,.depth_pitch=ALIGN_UP(widths[w]*2,32)};
        memset(vram,0xA5,sizeof(vram)); memset(registers,0,sizeof(registers)); writes=0;
        assert(r1283d_program_state(&target,NULL,GFX3D_DRAW_DEPTH_TEST|
            GFX3D_DRAW_DEPTH_WRITE|GFX3D_DRAW_DEPTH_FUNC(f)));
        assert(writes>=19);
        assert(registers[R128_Z_OFFSET_C/4]==target.depth_offset);
        assert(registers[R128_Z_PITCH_C/4]*8U*2U==target.depth_pitch);
        assert(registers[R128_DST_PITCH_OFFSET_C/4]==
            (((target.pitch/4U/8U)<<21U)|(target.offset>>5U)));
        assert((registers[R128_Z_STEN_CNTL_C/4]>>4U&7U)==expected_functions[f]);
        assert((registers[R128_TEX_CNTL_C/4]&(R128_Z_ENABLE|R128_Z_WRITE_ENABLE))==3);
        unsigned x=16,y=12;
        uint16_t *z=(uint16_t *)(vram+registers[R128_Z_OFFSET_C/4]+
            y*registers[R128_Z_PITCH_C/4]*16U+x*2U);
        *z=32768;
        bool pass=compare(expected_functions[f],16384,*z);
        if(pass)*z=16384;
        uint16_t *allocated=(uint16_t *)(vram+target.depth_offset+y*target.depth_pitch+x*2U);
        assert(*allocated==(pass?16384:32768));
        /* Scanout and other surfaces must never become the depth allocation. */
        for(unsigned i=0;i<target.depth_offset;i++)assert(vram[i]==0xA5);
    }
    r1283d_surface_t no_depth={.width=32,.height=32,.bytes_per_pixel=4,.pitch=128,.offset=0x650000};
    assert(r1283d_program_state(&no_depth,NULL,0));
    assert(!registers[R128_Z_OFFSET_C/4] && !registers[R128_Z_PITCH_C/4]);
    assert(!(registers[R128_TEX_CNTL_C/4]&(R128_Z_ENABLE|R128_Z_WRITE_ENABLE)));
    puts("PASS: 48 Z16 state cases, byte-addressed depth, independent color/depth pitch, all compares, scanout isolation");
}
'''
with tempfile.TemporaryDirectory(prefix='ati-z16-state-') as directory:
    directory = Path(directory)
    c, binary = directory / 'test.c', directory / 'test'
    c.write_text(code)
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    str(c), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
