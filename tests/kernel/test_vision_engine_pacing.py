#!/usr/bin/env python3
"""Run the actual Vision step with deterministic IRQ ticks and IPC wakeups."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
source=(root/'system/services/vision_engine.c').read_text()
source='\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
code=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
typedef struct {int unused;} gfx_info_t;
typedef struct {int x,y,w,h;} gui_rect_t;
typedef struct {int unused;} gui_desktop_t;
typedef struct {int type,dy;} gui_event_t;
typedef struct {int unused;} gui_event_queue_t;
typedef struct {uint32_t ticks,frequency,paint_generation;bool layout_refresh;} bk_vision_frame_t;
#define GUI_EVENT_MOUSE_MOVE 1
#define GUI_EVENT_MOUSE_WHEEL 2
#define SYSTEM_SOUND_SCROLL 0
#define PERF_SCOPE_GUI_EVENTS 0
#define PERF_SCOPE_GUI_FRAME 1
#define kprintf(...) ((void)0)
static uint32_t now,hz=100,target=30,wait_ticks,paints,dispatches,render_ticks;
static uint32_t requests=1,full_invalidations;
static bool advance_requests,clear_dirty,request_during_paint;
static bool locked,dirty=true,native_pending,native_ready,input;
static bool bk_gfx_info(gfx_info_t *p){(void)p;return true;}
static bool bk_proc_exit_requested(void){return false;}
static bool bk_vision_frame_begin(bk_vision_frame_t *f){assert(!locked);locked=true;*f=(bk_vision_frame_t){now,hz,requests,false};return true;}
static uint32_t bk_vision_paint_generation(void){assert(locked);return requests;}
static void bk_vision_frame_end(void){assert(locked);locked=false;}
static uint32_t bk_sys_ticks(void){return now;}
static void bk_sys_sleep_ms(unsigned n){now+=n;}
static void vision_windows_dispatch(gui_desktop_t *d){(void)d;}
static void gui_event_init(gui_event_queue_t *q){(void)q;}
static void gui_event_poll(gui_event_queue_t *q){(void)q;}
static bool gui_event_next(gui_event_queue_t *q,gui_event_t *e){(void)q;if(!input)return false;input=false;*e=(gui_event_t){3,0};return true;}
static void bk_vision_note_input(void){}
static void system_sound_event_play(unsigned n){(void)n;}
static void gui_desktop_handle_event(gui_desktop_t *d,gui_event_t *e){(void)d;(void)e;dirty=true;if(advance_requests)requests++;}
static bool gui_compositor_move_hardware_cursor(gui_desktop_t *d){(void)d;return true;}
static bool gui_compositor_tick_cursor(gui_desktop_t *d,unsigned t){(void)d;(void)t;return false;}
static bool gui_desktop_tick_minimize_animation(gui_desktop_t *d,unsigned t){(void)d;(void)t;return false;}
static void deskmanager_refresh_layout(void){}
static void perfmon_gui_loop(void){}
static uint64_t perfmon_scope_begin(void){return 0;}
static void perfmon_scope_end(unsigned n,uint64_t t){(void)n;(void)t;}
static void perfmon_gui_event(bool n){(void)n;}
static bool gui_desktop_has_dirty(gui_desktop_t *d){(void)d;return dirty;}
static void gui_desktop_invalidate_all(gui_desktop_t *d){(void)d;dirty=true;full_invalidations++;}
static void gui_desktop_invalidate_rect(gui_desktop_t *d,gui_rect_t r){(void)d;(void)r;dirty=true;}
static void gui_desktop_prepare_window_content(gui_desktop_t *d){(void)d;}
static gui_rect_t deskbar_clock_rect(const gui_desktop_t *d){(void)d;return (gui_rect_t){0};}
static unsigned compat_mode_gui_target_fps(void){return target;}
static unsigned compat_mode_gui_idle_hz(void){return 60;}
static bool bk_vision_native_pending(void){return native_pending;}
static void vision_native_frames_dispatch(gui_desktop_t *d){(void)d;dispatches++;if(native_ready)dirty=true;}
static void gui_desktop_paint(gui_desktop_t *d){(void)d;assert(locked);paints++;now+=render_ticks;if(clear_dirty)dirty=false;if(request_during_paint)requests++;}
static void bk_vision_ipc_wait(unsigned n){assert(!locked);wait_ticks=native_pending?1:n;assert(wait_ticks);}
'''+(root/'system/services/vision_cadence.h').read_text()+source+r'''
static void reset(void){initialized=false;cadence=(vision_cadence_t){0};paints=dispatches=0;render_ticks=0;native_pending=native_ready=input=false;dirty=true;now=0;requests=1;full_invalidations=0;advance_requests=clear_dirty=request_during_paint=false;}
int main(void){
 gui_desktop_t d={0};reset();
 assert(vision_engine_step(&d));assert(paints==0 && wait_ticks==4);
 now=4;vision_engine_step(&d);assert(paints==1 && wait_ticks==3);
 now=7;vision_engine_step(&d);assert(paints==2 && wait_ticks==3);
 now=10;vision_engine_step(&d);assert(paints==3 && wait_ticks==4);
 /* Early IPC/input returns must not reset the fraction or render too soon. */
 now=11;input=true;vision_engine_step(&d);assert(paints==3 && wait_ticks==3);
 now=12;vision_engine_step(&d);assert(paints==3 && wait_ticks==2);
 now=14;vision_engine_step(&d);assert(paints==4 && wait_ticks==3);
 /* Rendering time is charged before sleep, rather than waiting a second
    full frame interval after work which has already passed the deadline. */
 reset();vision_engine_step(&d);now=4;render_ticks=7;vision_engine_step(&d);
 assert(paints==1 && now==11 && wait_ticks==1);
 render_ticks=0;now=12;vision_engine_step(&d);assert(paints==2 && wait_ticks==2);
 /* Pending GPU capture: poll without counting empty paints, then publish
    immediately on the next poll once the capture actually completes. */
 reset();vision_engine_step(&d);dirty=false;generation=1;native_pending=true;
 now=4;vision_engine_step(&d);assert(dispatches==1 && paints==0 && wait_ticks==1);
 now=5;native_ready=true;vision_engine_step(&d);assert(dispatches==2 && paints==1);
 reset();now=0xfffffffcU;vision_engine_step(&d);now=0;vision_engine_step(&d);assert(paints==1);
 /* A request generated by input belongs to the paint it just caused, not a
    redundant full repaint on the following loop. */
 reset();clear_dirty=true;advance_requests=true;vision_engine_step(&d);
 now=4;input=true;vision_engine_step(&d);assert(paints==1 && generation==requests && !dirty);
 uint32_t invalidations=full_invalidations;
 now=7;vision_engine_step(&d);assert(paints==1 && full_invalidations==invalidations);
 /* Requests which actually arrive during paint must still be observed. */
 now=8;input=true;request_during_paint=true;vision_engine_step(&d);
 assert(paints==2 && generation!=requests);request_during_paint=false;
 now=9;vision_engine_step(&d);assert(dirty && full_invalidations==invalidations+1);
 puts("PASS production engine: fractional deadlines, early input/IPC, render-time accounting, unfinished native captures, PIT wrap and paint-request acknowledgement without losing requests during paint");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-engine-pacing-') as folder:
    p=Path(folder)
    (p/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror',
                    '-fsanitize=address,undefined',str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
