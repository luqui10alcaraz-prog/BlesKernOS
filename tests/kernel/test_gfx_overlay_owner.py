#!/usr/bin/env python3
"""Actual core overlay ownership/reaper/modeset calls with a concurrent driver."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
s = (ROOT / 'kernel/drivers/core/gfx.c').read_text()

def extract(sig):
    a = s.index(sig)
    return s[a:s.index('\n}', a) + 2] + '\n'

code = r'''
#define _GNU_SOURCE
#define BLES_ARCH_ARM32_RPI3
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <errno.h>
#define kprintf(...) ((void)0)
#define KDOMAIN_GFX 8U
#define GFX_CAP_VIDEO_OVERLAY (1U<<11)
typedef int gfx_overlay_format_t;
typedef struct {uint16_t width,height,pitch;uint8_t bpp;} gfx_info_t;
typedef struct {
 bool (*overlay_put)(const gfx_info_t*,const void*,uint32_t,uint16_t,uint16_t,gfx_overlay_format_t,int,int,int,int);
 bool (*overlay_stop)(void);
 bool (*set_mode)(gfx_info_t*,uint16_t,uint16_t,uint8_t);
} gfx_driver_ops_t;
static const gfx_driver_ops_t *g_active_driver;
static gfx_info_t g_gfx={1400,1050,5600,32};
static uint32_t g_driver_generation=1,g_overlay_owner_pid,g_overlay_owner_generation,g_last_fence;
static _Thread_local uint32_t pid;
static _Thread_local unsigned depth;
static pthread_mutex_t domain,control=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t condition=PTHREAD_COND_INITIALIZER;
static bool mode_entered,release_mode,waited,mode_running;
static unsigned put_calls,stops,modes,resets;
static bool put_ok=true,stop_ok=true,mode_ok=true,can_mode=true,plane_active;
static uint32_t task_current_process_id(void){return pid;}
static void kernel_domains_enter(unsigned mask){
 assert(mask==KDOMAIN_GFX);
 int r=pthread_mutex_trylock(&domain);
 if(r==EBUSY){
  pthread_mutex_lock(&control);waited=true;pthread_cond_broadcast(&condition);pthread_mutex_unlock(&control);
  r=pthread_mutex_lock(&domain);
 }
 assert(!r);depth++;
}
static void kernel_domains_exit(unsigned mask){assert(mask==KDOMAIN_GFX&&depth);depth--;assert(!pthread_mutex_unlock(&domain));}
static uint32_t gfx_driver_capabilities(void){return GFX_CAP_VIDEO_OVERLAY;}
static bool gfx_can_change_mode(void){return can_mode;}
static void gfx_perf_reset(void){}
static void gfx3d_reset(void){assert(depth);resets++;}
static bool gfx_overlay_stop(void);
'''
code += extract('static void gfx_advance_driver_generation(')
code += extract('bool gfx_overlay_supported(')
code += extract('bool gfx_overlay_put(')
code += extract('bool gfx_overlay_stop(').replace('bool gfx_overlay_stop(', 'static bool gfx_overlay_stop(')
code += extract('void gfx_overlay_process_cleanup(')
code += extract('static bool gfx_set_display_mode_locked(')
code += extract('bool gfx_set_display_mode(')
code += r'''
static bool driver_put(const gfx_info_t *i,const void *p,uint32_t pitch,uint16_t w,uint16_t h,int fmt,int x,int y,int dw,int dh){
 (void)i;(void)p;(void)pitch;(void)w;(void)h;(void)fmt;(void)x;(void)y;(void)dw;(void)dh;
 assert(depth&&!mode_running);put_calls++;if(put_ok)plane_active=true;return put_ok;
}
static bool driver_stop(void){assert(depth);stops++;if(stop_ok)plane_active=false;return stop_ok;}
static bool driver_mode(gfx_info_t *i,uint16_t w,uint16_t h,uint8_t bpp){
 assert(depth&&!plane_active);modes++;
 if(pid==77){
  pthread_mutex_lock(&control);mode_running=mode_entered=true;pthread_cond_broadcast(&condition);
  while(!release_mode)pthread_cond_wait(&condition,&control);
  mode_running=false;pthread_mutex_unlock(&control);
 }
 if(mode_ok){i->width=w;i->height=h;i->bpp=bpp;}return mode_ok;
}
static const gfx_driver_ops_t driver={driver_put,driver_stop,driver_mode};
static bool put(void){return gfx_overlay_put(&driver,1280,320,240,2,0,0,g_gfx.width,g_gfx.height);}
static void *mode_thread(void *arg){(void)arg;pid=77;assert(gfx_set_display_mode(1024,768,32));return NULL;}
static void *put_thread(void *arg){(void)arg;pid=88;assert(put());return NULL;}
int main(void){
 pthread_mutexattr_t attr;assert(!pthread_mutexattr_init(&attr));
 assert(!pthread_mutexattr_settype(&attr,PTHREAD_MUTEX_RECURSIVE));assert(!pthread_mutex_init(&domain,&attr));
 pid=10;assert(!put()&&!g_overlay_owner_pid&&!put_calls);g_active_driver=&driver;
 assert(put()&&g_overlay_owner_pid==10&&g_overlay_owner_generation==1);
 unsigned old=stops;gfx_overlay_process_cleanup(0);gfx_overlay_process_cleanup(20);
 assert(stops==old&&plane_active);gfx_overlay_process_cleanup(10);
 assert(stops==old+1&&!plane_active&&!g_overlay_owner_pid&&!depth);
 /* Fault/normal exit use the same reaper hook. Failed puts never steal ownership. */
 assert(put());put_ok=false;pid=20;assert(!put()&&g_overlay_owner_pid==10);
 gfx_overlay_process_cleanup(20);assert(plane_active&&g_overlay_owner_pid==10);
 gfx_overlay_process_cleanup(10);assert(!plane_active&&!g_overlay_owner_pid);put_ok=true;
 /* A delayed exit from an earlier process cannot stop a replacement. */
 pid=10;assert(put());pid=20;assert(put());old=stops;
 gfx_overlay_process_cleanup(10);assert(stops==old&&plane_active&&g_overlay_owner_pid==20);
 gfx_overlay_process_cleanup(20);assert(stops==old+1&&!plane_active);
 /* Explicit stop clears a successful ownership record; failed stop retains it for retry. */
 assert(put());stop_ok=false;assert(!gfx_overlay_stop()&&g_overlay_owner_pid==20&&plane_active);
 stop_ok=true;gfx_overlay_process_cleanup(20);assert(!plane_active&&!g_overlay_owner_pid);
 assert(put());assert(gfx_overlay_stop()&&!g_overlay_owner_pid&&!g_overlay_owner_generation);
 /* A real generation advance makes stale owner records irrelevant. */
 assert(put());gfx_advance_driver_generation();old=stops;
 gfx_overlay_process_cleanup(20);assert(old==stops&&!g_overlay_owner_pid);
 assert(gfx_overlay_stop());
 /* No-op and rejected modes do not disturb a live plane. */
 assert(put());old=stops;
 assert(gfx_set_display_mode(1400,1050,32)&&stops==old&&plane_active);
 assert(!gfx_set_display_mode(0,1050,32)&&stops==old);
 can_mode=false;assert(!gfx_set_display_mode(800,600,32)&&stops==old);can_mode=true;
 /* Accepted mode attempt stops the overlay before reset, even if backend rejects. */
 mode_ok=false;assert(!gfx_set_display_mode(800,600,32));
 assert(!plane_active&&!g_overlay_owner_pid&&g_gfx.width==1400);mode_ok=true;
 assert(put());assert(gfx_set_display_mode(800,600,32));
 assert(!plane_active&&!g_overlay_owner_pid&&g_gfx.width==800);
 /* Concurrent put must wait for the whole modeset, not merely owner bookkeeping. */
 assert(put());pthread_t a,b;assert(!pthread_create(&a,NULL,mode_thread,NULL));
 pthread_mutex_lock(&control);while(!mode_entered)pthread_cond_wait(&condition,&control);pthread_mutex_unlock(&control);
 assert(!pthread_create(&b,NULL,put_thread,NULL));
 pthread_mutex_lock(&control);while(!waited)pthread_cond_wait(&condition,&control);
 assert(mode_running);release_mode=true;pthread_cond_broadcast(&condition);pthread_mutex_unlock(&control);
 assert(!pthread_join(a,NULL)&&!pthread_join(b,NULL));
 assert(g_gfx.width==1024&&g_overlay_owner_pid==88&&plane_active&&!depth);
 old=stops;gfx_overlay_process_cleanup(77);assert(stops==old&&plane_active);
 gfx_overlay_process_cleanup(88);assert(!plane_active&&!g_overlay_owner_pid);
 printf("PASS: owner-only reaping, crash/exit, failed put/stop, replacement, generation invalidation, recursive domain and concurrent modeset serialization (%u puts, %u modes, %u resets)\n",put_calls,modes,resets);
}
'''
with tempfile.TemporaryDirectory(prefix='bk-overlay-owner-') as tmp:
    p = Path(tmp)
    (p / 'test.c').write_text(code)
    subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-pthread',
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    str(p/'test.c'), '-o', str(p/'test')], check=True)
    subprocess.run([str(p/'test')], check=True, timeout=20)
