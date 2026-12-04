#!/usr/bin/env python3
"""Test real saver presentation recovery on explicit GPU errors, never pixels."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <GL/osmesa.h>
static OSMesaContext current;
static int reason,resolve_ok=1,renderer,finishes,switches,fail_switch,logs,last_depth;
static void *bk_sys_alloc_zero(unsigned size){return calloc(1,size);}
static void bk_sys_free(void *p){free(p);}
#define kprintf(...) (++logs)
OSMesaContext OSMesaGetCurrentContext(void){return current;}
OSMesaContext OSMesaCreateContextExt(GLenum f,GLint d,GLint s,GLint a,OSMesaContext share){
    (void)f;(void)s;(void)a;(void)share;last_depth=d;return (OSMesaContext)(uintptr_t)1;
}
void OSMesaDestroyContext(OSMesaContext c){assert(c);current=NULL;}
GLboolean OSMesaMakeCurrent(OSMesaContext c,void *p,GLenum t,GLsizei w,GLsizei h){
    assert(p&&w&&h&&t==GL_UNSIGNED_BYTE);current=c;return GL_TRUE;
}
void OSMesaPixelStore(GLint p,GLint v){(void)p;(void)v;}
GLboolean OSMesaBleskSetRenderer(OSMesaContext c,GLint r){
    assert(c);switches++;if(fail_switch)return GL_FALSE;
    renderer=r;reason=0;return GL_TRUE;
}
GLint OSMesaBleskLastFallback(OSMesaContext c){assert(c);return reason;}
GLboolean OSMesaBleskResolveColor(OSMesaContext c){assert(c);return resolve_ok;}
void glFlush(void){finishes++;}
#include "system/screensavers/ss_mesa.h"
int main(void){
    ss_mesa_surface_t s={0};assert(ss_mesa_surface_create(&s,64,48,true));
    assert(s.allow_gpu&&renderer==OSMESA_BLESK_RENDERER_AUTO&&last_depth==16);
    int before=switches;
    for(unsigned i=0;i<8;i++){
        /* A valid entirely black frame is never interpreted as an error. */
        assert(ss_mesa_surface_present(&s));assert(!s.retry_frame);
    }
    assert(switches==before&&!logs);
    reason=OSMESA_BLESK_FALLBACK_UNSUPPORTED_STATE;
    assert(ss_mesa_surface_present(&s)&&switches==before);
    reason=OSMESA_BLESK_FALLBACK_DRAW_FAILED;
    assert(!ss_mesa_surface_present(&s));
    assert(s.retry_frame&&s.software_fallback&&renderer==OSMESA_BLESK_RENDERER_SOFTWARE);
    assert(ss_mesa_surface_present(&s)&&!s.retry_frame&&logs==1);
    reason=OSMESA_BLESK_FALLBACK_DEPTH_SYNC;
    before=switches;assert(!ss_mesa_surface_present(&s));
    assert(!s.retry_frame&&switches==before); /* At most one software transition. */
    ss_mesa_surface_destroy(&s);
    assert(ss_mesa_surface_create_depth(&s,32,32,true,0)&&last_depth==0);
    ss_mesa_surface_destroy(&s);
    for(int error=OSMESA_BLESK_FALLBACK_COLOR_SYNC;error<=OSMESA_BLESK_FALLBACK_DRAW_FAILED;error++){
        assert(ss_mesa_surface_create(&s,32,32,true));reason=error;
        assert(!ss_mesa_surface_present(&s)&&s.retry_frame);
        ss_mesa_surface_destroy(&s);
    }
    assert(ss_mesa_surface_create(&s,32,32,true));resolve_ok=0;reason=0;
    assert(!ss_mesa_surface_present(&s)&&s.retry_frame);
    ss_mesa_surface_destroy(&s);resolve_ok=1;
    assert(ss_mesa_surface_create(&s,32,32,true));reason=OSMESA_BLESK_FALLBACK_DRAW_FAILED;fail_switch=1;
    assert(!ss_mesa_surface_present(&s)&&!s.retry_frame&&!s.software_fallback);
    fail_switch=0;ss_mesa_surface_destroy(&s);
    assert(ss_mesa_surface_create(&s,32,32,false));reason=OSMESA_BLESK_FALLBACK_INTERNAL;
    assert(!ss_mesa_surface_present(&s)&&!s.retry_frame);
    ss_mesa_surface_destroy(&s);
    assert(finishes>10);
    puts("PASS: explicit GPU submission/depth/color failures recover once; valid black frames retained; software preview and switch failures bounded");
}
'''
with tempfile.TemporaryDirectory(prefix='saver-mesa-recovery-') as directory:
    directory = Path(directory)
    c, binary = directory / 'test.c', directory / 'test'
    c.write_text(code)
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I'+str(ROOT), '-I'+str(ROOT/'libs/Mesa-3.5/include'),
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    str(c), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
