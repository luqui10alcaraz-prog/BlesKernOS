/* SPDX-License-Identifier: GPL-3.0-or-later
 * Fixed-function fallback for the existing glmark2 Jelly aquarium.
 * Uses its original JOBJ/PNG and vertex deformation, with reduced lighting.
 * Original scene Copyright (C) 2012 Linaro Limited; Aleksandar Rodic and
 * Jesse Barker. See /SYSTEM/SHARE/LICENSES/GALLIUM/GLMARK2-COPYING.
 */
#ifndef BLES_SS_JELLY_FIXED_H
#define BLES_SS_JELLY_FIXED_H
#include <math.h>
#include "kernel/include/gfx3d.h"
#include "ss_mesa.h"
#include "ss_scale.h"
#include "ss_timing.h"
#include "ss_jelly_mesh.h"
#include "ss_present.h"

static bool ss_jelly_use_native(gfx_mode_t mode,uint32_t caps) {
    const uint32_t required=GFX3D_CAP_SCALE|GFX3D_CAP_TRANSFORM|GFX3D_CAP_WINDOW_SURFACES;
    /* The installed GL2 runtime has a VirGL winsys, not an ATI GLSL driver. */
    return mode==GFX_MODE_VIRTIO_GPU && (caps&required)==required;
}

typedef struct {
    gui_desktop_t *desktop;
    gui_program_t *program;
    ss_mesa_surface_t mesa;
    ss_presenter_t presenter;
    ss_jelly_mesh_t mesh;
    float *positions;
    uint8_t *colors;
    GLuint texture;
    bk_jelly_settings_t settings;
    uint32_t started_ms,last_frame_ms,input_armed_ms,frames;
    volatile bool dismissed;
    bool ready;
} ss_jelly_fixed_state_t;

static float ss_jelly_wrap(float value,float period) {
    return value-(float)floor(value/period)*period;
}

static bool ss_jelly_fixed_init(ss_jelly_fixed_state_t *st) {
    void *file=NULL;uint32_t length=0;gui_image_t image={0};
    if(!bk_file_read_all("/SYSTEM/SHARE/GLMARK2/models/jellyfish.jobj",&file,&length))return false;
    bool parsed=ss_jelly_mesh_parse(&st->mesh,file,length);bk_sys_free(file);
    if(!parsed)return false;
    st->positions=bk_sys_alloc(st->mesh.vertex_count*3U*sizeof(float));
    st->colors=bk_sys_alloc(st->mesh.vertex_count*4U);
    if(!st->positions || !st->colors)return false;
    unsigned w=320,h=st->desktop->surface.width?
        st->desktop->surface.height*320U/st->desktop->surface.width:240U;
    if(h>240U){w=w*240U/h;h=240U;}
    if(w<16U)w=16U;
    if(h<16U)h=16U;
    if(!ss_mesa_surface_create_depth(&st->mesa,w,h,true,0))return false;
    if(!bk_file_read_all("/SYSTEM/SHARE/GLMARK2/textures/jellyfish256.png",&file,&length))return false;
    bool decoded=bk_gui_image_decode_png(&image,file,length);bk_sys_free(file);
    if(!decoded || !image.pixels)return false;
    glGenTextures(1,&st->texture);glBindTexture(GL_TEXTURE_2D,st->texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,image.width,image.height,0,GL_BGRA,GL_UNSIGNED_BYTE,image.pixels);
    bk_gui_image_free(&image);
    if(!st->texture || glGetError()!=GL_NO_ERROR)return false;
    glViewport(0,0,w,h);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);glDisable(GL_LIGHTING);glShadeModel(GL_SMOOTH);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    glEnableClientState(GL_VERTEX_ARRAY);glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2,GL_FLOAT,sizeof(ss_jelly_vertex_t),st->mesh.vertices[0].uv);
    glVertexPointer(3,GL_FLOAT,0,st->positions);glColorPointer(4,GL_UNSIGNED_BYTE,0,st->colors);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();
    float top=5.35898385f,aspect=(float)w/h;
    glFrustum(-top*aspect,top*aspect,-top,top,20.0,120.0);
    st->ready=true;
    kprintf("[SSJELLY:FIXED] model=%u vertices %u triangles; render=%ux%u renderer=%s\n",
        st->mesh.vertex_count,st->mesh.index_count/3U,w,h,OSMesaBleskRendererName(st->mesa.context));
    return true;
}

static void ss_jelly_fixed_background(void) {
    glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
    glBegin(GL_QUADS);
    glColor3f(0.07451f,0.15686f,0.61961f);glVertex3f(-1,-1,0);glVertex3f(1,-1,0);
    glColor3f(0.36078f,0.58431f,1.0f);glVertex3f(1,1,0);glVertex3f(-1,1,0);
    glEnd();glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();
    glMatrixMode(GL_MODELVIEW);glEnable(GL_TEXTURE_2D);glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
}

static void ss_jelly_fixed_render(ss_jelly_fixed_state_t *st,uint32_t now) {
    if(!st->ready || !ss_mesa_surface_make_current(&st->mesa))return;
    /* Start with a jelly inside the camera. Motion thereafter uses elapsed
     * time, so low FPS cannot slow its ascent or accumulate catch-up work. */
    float time=30.0f+(uint32_t)(now-st->started_ms)*0.001f;
    for(unsigned attempt=0;attempt<2;attempt++) {
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        ss_jelly_fixed_background();glBindTexture(GL_TEXTURE_2D,st->texture);
        for(unsigned i=0;i<st->settings.count;i++) {
            float phase=i*1.731f,speed=2.4f+0.65f*(0.5f+0.5f*sin(phase+2.1f));
            float scale=(3.4f-0.18f*((float)st->settings.count-4.0f))*
                (1.0f+st->settings.variation*0.15f*sin(phase*2.97f));
            float margin=30.0f+10.0f*scale,travel=2.0f*(20.0f+margin);
            float y=-(20.0f+margin)+ss_jelly_wrap(time*speed+(float)i/st->settings.count*travel,travel);
            /* Conservative object bound avoids transforming offscreen mesh. */
            if(y+11.0f*scale < -30.0f || y-11.0f*scale > 30.0f)continue;
            float x=-16.0f+ss_jelly_wrap(i*12.7f+5.0f,32.0f)+2.1f*sin(time*0.30f+phase);
            ss_jelly_deform(&st->mesh,time+i*0.43f,st->positions,st->colors);
            glLoadIdentity();glTranslatef(x,y,-86.0f+1.6f*i);
            glRotatef(12.0f*sin(time*0.28f+phase),0,1,0);
            glRotatef(5.0f*sin(time*0.19f+phase),1,0,0);
            glScalef(scale,scale,scale);glTranslatef(0,0.7f*sin(time+phase),0);
            glDrawElements(GL_TRIANGLES,st->mesh.index_count,GL_UNSIGNED_SHORT,st->mesh.indices);
        }
        if(ss_mesa_surface_present(&st->mesa)){st->frames++;return;}
        if(!st->mesa.retry_frame)return;
    }
}

static void ss_jelly_fixed_paint(gui_program_t *program,gui_desktop_t *desktop,gui_surface_t *surface) {
    ss_jelly_fixed_state_t *st=program->state;(void)desktop;
    if(!st->ready) {
        bk_gui_gfx_clear(surface,0);
        bk_gui_font_draw_string(surface,24,24,"No se pudieron cargar los recursos de Jelly",0xFFFFFF,0,false);
        return;
    }
    if(st->presenter.active) {bk_gui_gfx_clear(surface,0);return;}
    uint32_t now=bk_sys_uptime_ms();
    if(ss_frame_due(now,&st->last_frame_ms))ss_jelly_fixed_render(st,now);
    ss_scale_rgb(surface,st->mesa.pixels,st->mesa.width,st->mesa.height);
}

static bool ss_jelly_fixed_event(gui_program_t *program,gui_desktop_t *desktop,const gui_event_t *event) {
    ss_jelly_fixed_state_t *st=program->state;(void)desktop;
    if(!ss_jelly_input(event))return false;
    if((int32_t)(bk_sys_uptime_ms()-st->input_armed_ms)>=0)st->dismissed=true;
    return true;
}

static void ss_jelly_fixed_run(gui_desktop_t *desktop,const bk_jelly_settings_t *settings) {
    ss_jelly_fixed_state_t *st=bk_sys_alloc_zero(sizeof(*st));if(!st)return;
    st->desktop=desktop;st->settings=*settings;
    st->started_ms=st->last_frame_ms=bk_sys_uptime_ms();
    (void)ss_jelly_fixed_init(st);
    st->input_armed_ms=bk_sys_uptime_ms()+500U;
    if(st->ready)ss_jelly_fixed_render(st,bk_sys_uptime_ms());
    if(st->ready)(void)ss_presenter_put(&st->presenter,desktop,st->mesa.pixels,
                                       st->mesa.width,st->mesa.height);
    st->input_armed_ms=bk_sys_uptime_ms()+500U;
    st->program=bk_gui_register_program(desktop,"ss_jelly_fixed",st,ss_jelly_fixed_paint,ss_jelly_fixed_event,NULL);
    if(st->program) {
        bk_gui_invalidate_all(desktop);bk_gui_request_paint();
        uint32_t last=bk_sys_uptime_ms();
        while(!st->dismissed && !bk_proc_exit_requested()) {
            if(ss_frame_due(bk_sys_uptime_ms(),&last)) {
                if(st->presenter.active) {
                    ss_jelly_fixed_render(st,bk_sys_uptime_ms());
                    if(!st->dismissed && ss_presenter_put(&st->presenter,desktop,st->mesa.pixels,
                                                           st->mesa.width,st->mesa.height)) {
                        bk_sys_sleep_ms(1U);
                        continue;
                    }
                }
                bk_gui_invalidate_all(desktop);bk_gui_request_paint();
            }
            bk_sys_sleep_ms(5U);
        }
        bk_gui_unregister_program(desktop,st->program);
    }
    kprintf("[SSJELLY:FIXED] closed frames=%u elapsed_ms=%u\n",st->frames,bk_sys_uptime_ms()-st->started_ms);
    ss_presenter_stop(&st->presenter);
    if(st->texture && ss_mesa_surface_make_current(&st->mesa))glDeleteTextures(1,&st->texture);
    ss_mesa_surface_destroy(&st->mesa);ss_jelly_mesh_free(&st->mesh);
    if(st->positions)bk_sys_free(st->positions);
    if(st->colors)bk_sys_free(st->colors);
    bk_sys_free(st);bk_gui_gfx_invalidate_front();bk_gui_invalidate_all(desktop);bk_gui_request_paint();
}
#endif
