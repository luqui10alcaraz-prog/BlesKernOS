#!/usr/bin/env python3
"""Exercise actual LVDS/scaler/rollback writes and timed settling with ASan/UBSan."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / "kernel/drivers/graphics/ati_rage128_dvr.c").read_text()


def extract(signature):
    at = source.index(signature)
    return source[at:source.index("\n}", at) + 2] + "\n"


code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define kprintf(...) ((void)0)
#define GFX_MODE_ATI_RAGE128 7U
typedef void pci_device_t;
typedef struct {uint32_t mode,framebuffer;uint16_t width,height,pitch;uint8_t bpp;} gfx_info_t;
'''
code += "\n".join(re.findall(r"^#define R128_[^\n]+", source, re.M)) + "\n"
start = source.index("typedef struct {\n    uint16_t width, height;")
code += source[start:source.index("static r128_state_t g_r128;", start)] + "static r128_state_t g_r128;\n"
code += r'''
static uint8_t rom[65536];
static uint8_t *rom_ptr=rom;
#undef R128_VBIOS_BASE
#define R128_VBIOS_BASE ((uintptr_t)rom_ptr)
static uint32_t regs[2048],pll[64],ticks,hz=100;
static bool running=true,commit_ok=true;
typedef struct {uint32_t reg,value,tick;} event_t;
static event_t events[256];static unsigned writes;
static void event(uint32_t r,uint32_t v){assert(writes<256);events[writes++]=(event_t){r,v,ticks};}
static void r128_write(uint32_t r,uint32_t v){assert(r/4<2048);regs[r/4]=v;event(r,v);}
static uint32_t r128_read(uint32_t r){assert(r/4<2048);return regs[r/4];}
static void r128_pll_write(uint8_t r,uint32_t v){pll[r]=v;event(0x10000U+r,v);}
static bool r128_pll_commit(void){return commit_ok;}
static uint32_t pit_get_ticks(void){uint32_t now=ticks;if(running)ticks++;return now;}
static uint32_t pit_get_frequency_hz(void){return hz;}
'''
for name in [
    "static uint32_t r128_bytes_per_pixel(", "static uint32_t r128_pitch_units(",
    "static bool r128_mode_wait_ms(", "static uint32_t r128_panel_delay_ms(",
    "static bool r128_panel_prepare(", "static bool r128_panel_enable(",
    "static bool r128_program_panel_scaler(", "static bool r128_restore_display(",
]:
    code += extract(name)
code += r'''
static unsigned first(uint32_t reg){for(unsigned i=0;i<writes;i++)if(events[i].reg==reg)return i;return ~0U;}
int main(void){
 // Tick-phase rounding and unsigned wrap; a stopped/absent timer is bounded.
 ticks=~0U-2U;uint32_t start=ticks;assert(r128_mode_wait_ms(35));assert(ticks-start>=5);
 running=false;assert(!r128_mode_wait_ms(5));running=true;hz=0;assert(!r128_mode_wait_ms(5));hz=100;
 assert(!r128_mode_wait_ms(501));
 rom[0]=0x55;rom[1]=0xaa;g_r128.panel_vbios_offset=0x400;rom[0x438]=150;
 assert(r128_panel_delay_ms()==150);g_r128.panel_vbios_offset=65530;assert(r128_panel_delay_ms()==200);
 g_r128.panel_vbios_offset=0x400;
 uint32_t power=R128_LVDS_ON|R128_LVDS_EN|R128_LVDS_DIGON|R128_LVDS_BLON|0x40000000U;
 g_r128.saved_lvds_gen_cntl=power;regs[R128_LVDS_GEN_CNTL/4]=power;
 writes=0;running=false;assert(!r128_panel_prepare()&&!writes);running=true;
 start=ticks;assert(r128_panel_prepare());assert(ticks-start>=16);
 assert(!(regs[R128_LVDS_GEN_CNTL/4]&(R128_LVDS_ON|R128_LVDS_BLON)));
 assert((regs[R128_LVDS_GEN_CNTL/4]&~(R128_LVDS_ON|R128_LVDS_BLON))==(power&~(R128_LVDS_ON|R128_LVDS_BLON)));
 // LVDS uses RMX but must not use the TMDS/DFP FP_GEN_CNTL transformation.
 g_r128.panel_native_valid=true;g_r128.native_width=1400;g_r128.native_height=1050;
 g_r128.saved_fp_gen_cntl=0xfeedbeef;regs[R128_FP_GEN_CNTL/4]=0xa5a5a5a5;
 writes=0;assert(r128_program_panel_scaler(&g_r128_modes[2]));
 assert(first(R128_FP_GEN_CNTL)==~0U && first(R128_LVDS_GEN_CNTL)==~0U);
 assert(regs[R128_FP_GEN_CNTL/4]==0xa5a5a5a5);
 assert(regs[R128_FP_HORZ_STRETCH/4]&R128_HORZ_STRETCH_ENABLE);
 assert(regs[R128_FP_VERT_STRETCH/4]&R128_VERT_STRETCH_ENABLE);
 // CRTC2 rejection precedes *all* scaler writes.
 g_r128.saved_lvds_gen_cntl=power|R128_LVDS_SEL_CRTC2;writes=0;
 assert(!r128_panel_prepare() && !writes);
 assert(!r128_program_panel_scaler(&g_r128_modes[2]) && !writes);
 // A DFP route retains its existing FP_GEN setup behavior.
 g_r128.saved_lvds_gen_cntl=0;writes=0;assert(r128_program_panel_scaler(&g_r128_modes[2]));
 assert(first(R128_FP_GEN_CNTL)!=~0U && first(R128_LVDS_GEN_CNTL)==~0U);
 // Signal is restored before backlight, separated by the ROM's delay.
 g_r128.saved_lvds_gen_cntl=power;writes=0;assert(r128_panel_enable(power));
 assert(writes==2 && !(events[0].value&R128_LVDS_BLON));
 assert(events[1].value==power && events[1].tick-events[0].tick>=16);
 // Rollback selects the saved divider before switching the clock source,
 // restores CRTC timings, then enables the panel and finally the backlight.
 g_r128.display_saved=g_r128.firmware_info_valid=true;
 g_r128.firmware_info=(gfx_info_t){7,0xf8000000,800,600,3200,32};
 g_r128.fb_bar=0xf8000000;g_r128.saved_clock_cntl_index=0x100;
 g_r128.saved_crtc_ext_cntl=0x48;g_r128.saved_vclk_ecp_cntl=3;
 g_r128.native_pixel_khz=40000;writes=0;gfx_info_t info={0};
 assert(r128_restore_display(&info));
 unsigned select=first(R128_CLOCK_CNTL_INDEX),lastClock=0,crtc=first(R128_CRTC_H_TOTAL_DISP),enable=0;
 for(unsigned i=0;i<writes;i++){
  if(events[i].reg==0x10000U+R128_VCLK_ECP_CNTL)lastClock=i;
  if(events[i].reg==R128_LVDS_GEN_CNTL&&(events[i].value&R128_LVDS_ON))enable=i;
 }
 assert(select<lastClock && lastClock<crtc && crtc<enable);
 assert(events[writes-1].reg==R128_LVDS_GEN_CNTL && events[writes-1].value==power);
 assert(info.width==800&&info.pitch==3200&&info.bpp==32);
 // Failed PLL commit must not re-enable a panel/backlight with unknown clock.
 commit_ok=false;writes=0;assert(!r128_restore_display(&info));
 for(unsigned i=0;i<writes;i++)if(events[i].reg==R128_LVDS_GEN_CNTL)
  assert(!(events[i].value&(R128_LVDS_ON|R128_LVDS_BLON)));
 puts("PASS: measured/wrapping/stopped timer, LVDS/DFP separation, CRTC2 no-write rejection, signal/backlight order and gated rollback");
}
'''
with tempfile.TemporaryDirectory() as scratch:
    c = Path(scratch) / "test.c"
    exe = Path(scratch) / "test"
    c.write_text(code)
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-pie", "-no-pie", str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
