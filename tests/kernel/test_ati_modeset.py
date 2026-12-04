#!/usr/bin/env python3
"""Production mode enumeration and rollback across depth/geometry failures."""
from pathlib import Path
import re,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[2];s=(ROOT/'kernel/drivers/graphics/ati_rage128_dvr.c').read_text()
def extract(sig):
 a=s.index(sig);return s[a:s.index('\n}',a)+2]+'\n'
code='''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define kprintf(...) ((void)0)
#define GFX_MODE_ATI_RAGE128 7U
typedef void pci_device_t;
typedef struct {uint32_t mode,framebuffer;uint16_t width,height,pitch;uint8_t bpp;} gfx_info_t;
typedef struct {uint16_t width,height;uint8_t bpp;} gfx_display_mode_t;
'''+ '\n'.join(re.findall(r'^#define (?:R128_|BK_R128_)[^\n]+',s+(ROOT/'kernel/include/rage128_engine.h').read_text(),re.M))+'\n'
code+='#undef R128_LCD_FIRMWARE_ONLY\n#define R128_LCD_FIRMWARE_ONLY TEST_STRICT\n'
a=s.index('typedef struct {\n    uint16_t width, height;');b=s.index('static r128_state_t g_r128;',a);code+=s[a:b]+'static r128_state_t g_r128;\n'
code+='''
static uint32_t regs[2048],pll[64];
static unsigned fail_step,step,writes;
static bool next_step(void){return ++step!=fail_step;}
static void r128_write(uint32_t reg,uint32_t v){assert(reg/4<2048);writes++;regs[reg/4]=v;}
static uint32_t r128_read(uint32_t reg){assert(reg/4<2048);return regs[reg/4];}
static uint32_t r128_pll_read(uint8_t r){return pll[r];}
static void r128_pll_write(uint8_t r,uint32_t v){pll[r]=v;}
static bool r128_pll_commit(void){return true;}
static uint32_t ticks;
static uint32_t pit_get_frequency_hz(void){return 100;}
static uint32_t pit_get_ticks(void){return ticks++;}
static bool idle_ok=true;
static bool r128_wait_idle(void){return idle_ok;}
static uint32_t engine_init_ext;
static bool r128_engine_init(void){engine_init_ext=regs[R128_CRTC_EXT_CNTL/4];return next_step();}
static uint32_t r128_align_up(uint32_t n,uint32_t a){return (n+a-1)&~(a-1);}
static uint32_t r128_align_down(uint32_t n,uint32_t a){return n&~(a-1);}
static unsigned pll_calls,mode_calls,scaler_calls,layout_calls;
static bool bios_ok;
static bool r128_program_pll(uint32_t khz){pll_calls++;pll[7]=khz;return next_step();}
static bool r128_program_dda(uint32_t khz){regs[R128_DDA_CONFIG/4]=khz;return next_step();}
static bool r128_write_mode_registers(const r128_mode_t *m,uint16_t pitch){mode_calls++;regs[R128_CRTC_PITCH/4]=pitch;regs[R128_CRTC_H_TOTAL_DISP/4]=m->h_total;return next_step();}
static bool r128_write_pixel_layout(uint16_t pitch){layout_calls++;regs[R128_CRTC_PITCH/4]=pitch;return next_step();}
static bool r128_program_panel_scaler(const r128_mode_t *m){scaler_calls++;regs[R128_FP_HORZ_STRETCH/4]=m->width;return next_step();}
static bool r128_panel_mode(uint16_t w,uint16_t h,r128_mode_t *m){
 if(!bios_ok || w!=1024 || h!=768)return false;
 *m=g_r128_modes[2];m->pixel_khz=72000;return true;
}
// Viewport dispatch is exercised with production helpers by test_ati_viewport.
static bool r128_viewport_modes(gfx_display_mode_t *m,uint32_t n,uint32_t *c){
 (void)m;(void)n;(void)c;assert(0);return false;
}
static bool r128_set_viewport(gfx_info_t *i,uint16_t w,uint16_t h,uint8_t b){
 (void)i;(void)w;(void)h;(void)b;assert(0);return false;
}
'''
for sig in ['static uint32_t r128_bytes_per_pixel(', 'static uint32_t r128_pitch_units(',
 'static bool r128_mode_wait_ms(', 'static uint32_t r128_panel_delay_ms(',
 'static bool r128_panel_prepare(', 'static bool r128_panel_enable(',
 'static const r128_mode_t *r128_find_mode(', 'static bool r128_lcd_active(',
 'static bool r128_firmware_mode_only(',
 'static bool r128_output_route_supported(',
 'static bool r128_resolve_mode(', 'static bool r128_mode_allowed(',
 'static bool r128_list_modes(', 'static bool r128_restore_display(',
 'static uint32_t r128_visible_end(', 'static uint32_t r128_overlay_arena_start(', 'static uint32_t r128_offscreen_limit(', 'static bool r128_surface_layout(',
 'static bool r128_prepare_staging_surface(',
 'static void r128_mode_checkpoint(', 'static bool r128_set_mode(']:code+=extract(sig)
code+='''
int main(void) {
 g_r128.active=g_r128.accel_ok=g_r128.direct_modeset_ok=g_r128.display_saved=true;
 g_r128.bpp=32;g_r128.width=800;g_r128.height=600;g_r128.pitch=3200;
 g_r128.native_width=1400;g_r128.native_height=1050;g_r128.cursor_offset=8*1024*1024-1024;
 g_r128.fb_bar=0xe0000000;g_r128.fb_offset=4096;
 gfx_info_t info={7,0xe0001000,800,600,3200,32};
 gfx_display_mode_t modes[16];unsigned n;
 assert(r128_list_modes(modes,16,&n)&&n==10&&g_r128.bpp==32);
 unsigned small16=0,native16=0;
 for(unsigned i=0;i<n;i++){if(modes[i].bpp==16)small16++;if(modes[i].width==1400&&modes[i].bpp==16)native16++;}
 assert(small16==5&&native16==1);
 // A failed engine drain must not touch display, info or cached surfaces.
 g_r128.engine_busy=true;g_r128.surface_used=true;idle_ok=false;
 assert(!r128_set_mode(&info,1024,768,16));
 assert(step==0 && regs[R128_CRTC_EXT_CNTL/4]==0);
 assert(info.width==800 && info.bpp==32 && g_r128.surface_used);
 idle_ok=true;g_r128.engine_busy=false;
 assert(r128_set_mode(&info,1024,768,16)&&info.pitch==2048&&info.bpp==16);
 assert(engine_init_ext&R128_CRTC_DISPLAY_DIS);
 assert(!(regs[R128_CRTC_EXT_CNTL/4]&R128_CRTC_DISPLAY_DIS));
 assert(!g_r128.surface_used);
 // Every failure after programming starts must restore the preceding 16-bit
 // mode, not the original 800x600x32 BIOS mode.
 uint32_t saved_pitch=regs[R128_CRTC_PITCH/4],saved_pll=pll[7];
 for(unsigned fail=1;fail<=5;fail++) {
  step=0;fail_step=fail;
  assert(!r128_set_mode(&info,1400,1050,32));
  assert(info.width==1024&&info.height==768&&info.bpp==16&&info.pitch==2048);
  assert(g_r128.width==1024&&g_r128.height==768&&g_r128.bpp==16);
  assert(regs[R128_CRTC_PITCH/4]==saved_pitch&&pll[7]==saved_pll);
 }
 fail_step=0;step=0;assert(r128_set_mode(&info,1400,1050,16)&&info.pitch==2816);
 assert(!r128_set_mode(&info,1400,1050,8));
 // Reconstruct staging across both depth and geometry transitions.
 g_r128.cursor_ready=true;g_r128.vram_size=8*1024*1024;
 assert(r128_set_mode(&info,800,600,32));
 assert(r128_prepare_staging_surface());
 uint32_t old_offset=g_r128.surface_offset;
 assert(r128_set_mode(&info,1024,768,32)&&!g_r128.surface_used);
 assert(r128_prepare_staging_surface()&&g_r128.surface_offset!=old_offset);
 assert(g_r128.surface_offset>=g_r128.fb_offset+g_r128.pitch*g_r128.height);
 assert(g_r128.surface_offset+g_r128.surface_size<=g_r128.cursor_offset);
 assert(r128_set_mode(&info,1024,768,16)&&!g_r128.surface_used);
 assert(!r128_prepare_staging_surface());
 // LCD with no usable BIOS timing must not advertise or program CRT modes.
 assert(r128_set_mode(&info,800,600,32));
 g_r128.saved_lvds_gen_cntl=R128_LVDS_ON;g_r128.current_pixel_khz=55000;
#if TEST_STRICT
 assert(r128_list_modes(modes,16,&n)&&n==1);
 assert(modes[0].width==800&&modes[0].height==600&&modes[0].bpp==32);
 assert(r128_list_modes(NULL,0,&n)&&n==1);
 assert(r128_list_modes(modes,0,&n)&&n==0);
 unsigned before_step=step,before_writes=writes;gfx_info_t before_info=info;
 bios_ok=true;
 assert(!r128_set_mode(&info,1024,768,32));
 assert(!r128_set_mode(&info,800,600,16));
 assert(r128_set_mode(&info,800,600,32));
 assert(step==before_step&&writes==before_writes&&!memcmp(&info,&before_info,sizeof(info)));
 // Panel ROM detection also protects an LVDS route we cannot identify.
 g_r128.saved_lvds_gen_cntl=0;g_r128.panel_native_valid=true;
 assert(!r128_set_mode(&info,1024,768,32)&&writes==before_writes);
 // Detection must protect the actual M3 even if the panel registers/ROM
 // could not identify the output route. Native tests above use a fake CRT.
 g_r128.panel_native_valid=false;g_r128.detected=true;
 assert(!r128_set_mode(&info,1024,768,32)&&writes==before_writes);
 puts("PASS: shipping LCD firmware lock, no-write geometry/depth rejection, current mode and CRT preservation");
#else
 assert(r128_list_modes(modes,16,&n)&&n==2);
 for(unsigned i=0;i<n;i++)assert(modes[i].width==800 && modes[i].height==600);
 unsigned before_step=step,before_writes=writes;gfx_info_t before_info=info;
 assert(!r128_set_mode(&info,1024,768,32));
 assert(step==before_step&&writes==before_writes&&!memcmp(&info,&before_info,sizeof(info)));
 // Depth-only: use the existing clock and never replace timing/scaler state.
 pll_calls=mode_calls=scaler_calls=layout_calls=0;
 assert(r128_set_mode(&info,800,600,16));
 assert(!pll_calls&&!mode_calls&&!scaler_calls&&layout_calls==1);
 assert(regs[R128_DDA_CONFIG/4]==55000 && g_r128.current_pixel_khz==55000);
 // A validated BIOS geometry remains selectable, with its clock, not DMT.
 bios_ok=true;
 assert(r128_list_modes(modes,16,&n)&&n==4);
 assert(r128_set_mode(&info,1024,768,16));
 assert(pll_calls==1&&mode_calls==1&&scaler_calls==1);
 assert(g_r128.current_pixel_khz==72000);
 // CRTC2 and an unidentified output never fall back to CRT timings.
 g_r128.saved_lvds_gen_cntl=R128_LVDS_ON|R128_LVDS_SEL_CRTC2;
 before_writes=writes;
 assert(r128_list_modes(modes,16,&n)&&n==1);
 assert(!r128_set_mode(&info,800,600,32)&&writes==before_writes);
 g_r128.saved_lvds_gen_cntl=0;g_r128.panel_native_valid=true;
 assert(r128_list_modes(modes,16,&n)&&n==1);
 assert(!r128_set_mode(&info,800,600,32)&&writes==before_writes);
 puts("PASS: CRT catalog, LCD BIOS-only geometry, preserved live timing on depth changes, no-write rejection, staging rebuild and rollback");
#endif
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.c').write_text(code)
 for strict in [0,1]:
  subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-pie','-no-pie',f'-DTEST_STRICT={strict}',str(p/'test.c'),'-o',str(p/'test')],check=True)
  subprocess.run([str(p/'test')],check=True)
