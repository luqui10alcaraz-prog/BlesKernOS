#!/usr/bin/env python3
"""Deliver input inside uptime/render upcalls in the real saver event/loops."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]

def function(source,signature):
    start=source.index(signature)
    return source[start:source.index('\n}',start)+2]+'\n'

with tempfile.TemporaryDirectory(prefix='saver-reentrant-') as temporary:
    directory=Path(temporary)
    for name in ('pipes','balls','logo'):
        source=(ROOT/f'system/screensavers/ss_{name}.c').read_text()
        code=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
typedef struct {int unused;} gui_desktop_t;
typedef struct {int type;} gui_event_t;
typedef struct {void *state;} gui_program_t;
typedef struct {bool active;struct {bool active;} presenter;
 uint32_t input_armed_ms;uint32_t *pixels;uint16_t render_w,render_h;} saver_state_t;
static saver_state_t *g_saver;
static gui_desktop_t desktop;
static unsigned now_calls,cleanup_count,sleeps,scenario,render_depth;
static uint32_t bk_sys_uptime_ms(void);
static void deliver(void);
static void cleanup(gui_desktop_t *d,saver_state_t *st){
 (void)d;assert(!render_depth&&st==g_saver);cleanup_count++;free(st);g_saver=NULL;
}
static bool is_active(void){return g_saver&&g_saver->active;}
static bool input_event(const gui_event_t *event){return event&&event->type==1;}
static gui_desktop_t *bk_gui_desktop(void){return &desktop;}
static bool bk_proc_exit_requested(void){assert(sleeps<20);return false;}
static void bk_sys_sleep_ms(unsigned ms){(void)ms;sleeps++;}
static bool ss_frame_due(uint32_t now,uint32_t *last){*last=now;return true;}
static void open_saver(gui_desktop_t *d){
 (void)d;g_saver=calloc(1,sizeof(*g_saver));assert(g_saver);
 g_saver->active=true;g_saver->presenter.active=scenario==1;
}
static void render(saver_state_t *st){
 assert(st==g_saver);render_depth++;deliver();
 assert(st==g_saver&&!cleanup_count);render_depth--;
}
static void bk_gui_desktop_invalidate_all(gui_desktop_t *d){(void)d;}
static void bk_gui_request_paint(void){if(scenario==2)render(g_saver);}
static bool ss_presenter_put(void *p,gui_desktop_t *d,uint32_t *pixels,unsigned w,unsigned h){
 (void)p;(void)d;(void)pixels;(void)w;(void)h;return true;
}
static void logo_request(saver_state_t *st,uint32_t now){(void)now;render(st);}
'''
        code+=f'''
#define SS_INPUT_GRACE_MS 500U
#define ss_{name}_state_t saver_state_t
#define g_ss_{name} g_saver
#define ss_{name}_is_active is_active
#define ss_{name}_open_from_desktop open_saver
#define ss_{name}_cleanup cleanup
#define ss_{name}_close cleanup
#define ss_{name}_input_event input_event
#define ss_{name}_is_input_event input_event
#define ss_{name}_render_frame render
#define ss_{name}_request_frame logo_request
'''
        code+=function(source,f'static bool ss_{name}_event(')
        code+=f'''
static void deliver(void){{
 gui_program_t program={{g_saver}};gui_event_t event={{1}};
 assert(ss_{name}_event(&program,&desktop,&event));
 assert(g_saver&&!g_saver->active&&!cleanup_count);
}}
static uint32_t bk_sys_uptime_ms(void){{
 now_calls++;
 /* Exactly the syscall between the loop condition and its state read. */
 if(scenario==0&&now_calls==2)deliver();
 return 1000+now_calls*40;
}}
'''
        code+=function(source,f'void ss_{name}_main(')
        code+=f'''
int main(void){{
 for(scenario=0;scenario<3;scenario++){{
  now_calls=cleanup_count=sleeps=render_depth=0;
  ss_{name}_main(&desktop);
  assert(cleanup_count==1&&!g_saver&&!render_depth);
 }}
 puts("PASS: {name} input inside uptime and renderer upcalls defers teardown, no NULL/use-after-free, cleanup exactly once");
}}
'''
        c,binary=directory/f'{name}.c',directory/name;c.write_text(code)
        subprocess.run(['gcc','-std=c11','-O2','-Wall','-Wextra','-Wno-unused-function',
                        '-fsanitize=address,undefined','-fno-pie','-no-pie',str(c),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)
