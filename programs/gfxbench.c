/* Bles Graphics Test: deliberately small fixed-function workload for old PCs.
 * No direct writes to scanout; render to a window, including GPU readback.
 * FPS counts completed render + window paint submissions, not monitor flips.
 */
#include "../kernel/include/gfx3d.h"
#include <bleskernos_api.h>
#include <bleskernos_ngs3d.h>
#include <GL/gl.h>
#undef NULL
#include <stdio.h>
#include <math.h>

#define W 640
#define H 480
#define TILE 32
#define GL_FUNCS(X) X(glClearColor) X(glClear) X(glEnable) X(glDisable) X(glViewport) X(glMatrixMode) X(glLoadIdentity) X(glFrustum) X(glTranslatef) X(glRotatef) X(glPushMatrix) X(glPopMatrix) X(glLightfv) X(glMaterialfv) X(glShadeModel) X(glBegin) X(glEnd) X(glNormal3f) X(glVertex3f) X(glTexCoord2f) X(glColor4f) X(glGenTextures) X(glBindTexture) X(glTexParameteri) X(glTexImage2D) X(glDeleteTextures) X(glGetError) X(glColorMaterial) X(glGenLists) X(glNewList) X(glEndList) X(glCallList) X(glDeleteLists) X(glBlendFunc) X(glClearDepth) X(glColor4ub) X(glDepthFunc) X(glFogf) X(glFogfv) X(glGetFloatv) X(glHint) X(glPolygonMode) X(glScalef) X(glTexEnvf) X(glTexGeni) X(glTexParameterf) X(glPixelStorei)
#define DECL(fn) static __typeof__(&fn) p_##fn;
GL_FUNCS(DECL)
#undef DECL

typedef struct {
    bk_gui_window_t *win;
    bk_ngs3d_context_t *ctx;
    uint32_t *pixels, *tile;
    uint32_t dst,src,texture,gear_base;
    unsigned loaded_scene,scene,force_cpu,request_scene,request_cpu,reset,paused;
    uint32_t frames,start,fps100,elapsed,failures,step,report;
    bool gpu2d,ready;
    char backend[160],status[128];
} bench_t;

static const uint32_t colors[]={0xFFE75848U,0xFF58BF78U,0xFF599BE8U,0xFFF1CB55U};
static const GLfloat corners[8][3]={{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
static const unsigned faces[6][4]={{4,5,6,7},{1,0,3,2},{0,4,7,3},{5,1,2,6},{3,7,6,2},{0,1,5,4}};
static const GLfloat cube_normals[6][3]={{0,0,1},{0,0,-1},{-1,0,0},{1,0,0},{0,1,0},{0,-1,0}};
static const GLfloat uv[4][2]={{0,0},{1,0},{1,1},{0,1}};
static void cube(void){
    p_glBegin(GL_QUADS);
    for(unsigned f=0;f<6;f++){
        p_glNormal3f(cube_normals[f][0],cube_normals[f][1],cube_normals[f][2]);
        for(unsigned j=0;j<4;j++){
            unsigned v=faces[f][j];
            p_glTexCoord2f(uv[j][0],uv[j][1]);
            p_glVertex3f(corners[v][0],corners[v][1],corners[v][2]);
        }
    }
    p_glEnd();
}
#include "glexcess/adapter.inc"
static void release(bench_t *s){
    if(s->ctx){
        if(!bk_ngs3d_current(s->ctx)){
            if(s->loaded_scene>=2)xs_clean(s->loaded_scene);
        }
        bk_ngs3d_destroy(s->ctx);s->ctx=0;s->texture=0;s->gear_base=0;
    }
    if(s->src)gfx3d_surface_destroy(s->src);
    if(s->dst)gfx3d_surface_destroy(s->dst);
    s->src=s->dst=0;s->gpu2d=false;s->ready=false;
}
static void init(bench_t *s){
    release(s);
    s->frames=s->fps100=s->elapsed=s->failures=s->step=0;
    s->start=bk_sys_uptime_ms();s->report=s->start;
    if(s->scene==1){
        if(s->force_cpu!=1 && (gfx3d_capabilities()&(GFX3D_CAP_RENDER_TARGETS|GFX3D_CAP_TEXTURES|GFX3D_CAP_SCALE|GFX3D_CAP_TRANSFORM)) ==
           (GFX3D_CAP_RENDER_TARGETS|GFX3D_CAP_TEXTURES|GFX3D_CAP_SCALE|GFX3D_CAP_TRANSFORM)){
            gfx3d_surface_desc_t d={W,H,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_RENDER_TARGET|GFX3D_SURFACE_WINDOW};
            gfx3d_surface_desc_t t={TILE,TILE,GFX3D_FORMAT_ARGB8888,GFX3D_SURFACE_TEXTURE|GFX3D_SURFACE_DYNAMIC};
            s->gpu2d=gfx3d_surface_create(&d,&s->dst)&&gfx3d_surface_create(&t,&s->src)&&gfx3d_surface_upload(s->src,s->tile,TILE,0);
            if(!s->gpu2d){release(s);s->failures++;}
        }
        s->ready=s->force_cpu!=2||s->gpu2d;
        return;
    }
    s->ctx=bk_ngs3d_create(W,H,s->force_cpu==1?BK_NGS3D_SOFTWARE:s->force_cpu==2?BK_NGS3D_GPU_STRICT:BK_NGS3D_AUTO);
    if(!s->ctx || bk_ngs3d_current(s->ctx))return;
#define LOAD(fn) p_##fn=(void*)bk_ngs3d_get_proc(s->ctx,#fn); if(!p_##fn)return;
    GL_FUNCS(LOAD)
#undef LOAD
    p_glViewport(0,0,W,H);
    xs_failed=false;xs_rng=1;
    s->loaded_scene=s->scene;s->ready=true;
}
static void position(unsigned i,uint32_t step,int *x,int *y){
    *x=10+(int)((step*(i%3U+1U)+i*47U)%590U);
    *y=20+(int)((step*(i%2U+1U)+i*39U)%420U);
}
static bool render2d(bench_t *s){
    uint32_t fence=0;
    if(s->gpu2d){
        bool ok=gfx3d_surface_clear(s->dst,0xFF15243CU,&fence);
        for(unsigned i=0;i<16 && ok;i++){
            int x,y;position(i,s->step,&x,&y);
            gfx3d_composite_t op={{0,0,TILE,TILE},{1,0,(float)x,0,1,(float)y},{0,0,W,H},255,GFX3D_FILTER_NEAREST,false,0};
            ok=gfx3d_surface_composite(s->src,s->dst,&op,&fence);
        }
        if(ok)ok=gfx3d_surface_download(s->dst,s->pixels,W,0);
        if(ok)return true;
        release(s);s->ready=s->force_cpu!=2;s->failures++;
        if(!s->ready)return false;
    }
    for(unsigned i=0;i<W*H;i++)s->pixels[i]=0xFF15243CU;
    for(unsigned i=0;i<16;i++){
        int x,y;position(i,s->step,&x,&y);
        for(unsigned j=0;j<TILE;j++)for(unsigned k=0;k<TILE;k++)s->pixels[(y+j)*W+x+k]=s->tile[j*TILE+k];
    }
    return true;
}
static bool render3d(bench_t *s){
    if(bk_ngs3d_current(s->ctx))return false;
    if(!xs_draw(s->scene,s->step)){
        if(xs_failed)return false;
        xs_clean(s->scene);s->step=0;xs_rng=1;
        if(!xs_draw(s->scene,s->step))return false;
    }
    return p_glGetError()==GL_NO_ERROR && !bk_ngs3d_present(s->ctx,0);
}
static bool event(bk_gui_window_t *w,const bk_gui_event_t *e,void *arg){
    (void)w;bench_t *s=arg;if(!e||e->type!=BK_GUI_EVENT_KEY)return false;
    if(e->key=='1')s->request_scene=1;
    else if(e->key=='2')s->request_scene=2;
    else if(e->key=='3')s->request_scene=3;
    else if(e->key=='4')s->request_scene=4;
    else if(e->key=='r'||e->key=='R')s->request_cpu=(s->request_cpu+1)%3;
    else if(e->key==' ')s->paused=!s->paused;
    else return false;
    s->reset=1;return true;
}
static bool display(bench_t *s,const uint32_t *px){
    bk_gui_surface_t *surface=0;bk_gui_rect_t c;
    if(!bk_gui_window_content_rect(s->win,&c) || !bk_gui_window_begin_immediate_paint(s->win,&surface))return false;
    bk_gui_surface_fill_rect(surface,c,0x00C0C0C0U);
    int dw=600,dh=450;
    if(c.w<dw||c.h<dh+50){dh=c.h-50;if(dh<1)dh=1;dw=dh*4/3;if(dw>c.w){dw=c.w;dh=dw*3/4;}}
    bk_gui_rect_t dst={c.x+(c.w-dw)/2,c.y+3,dw,dh};
    if(px)bk_gui_surface_draw_xrgb(surface,dst,c,px,W,H);
    else bk_gui_surface_draw_text(surface,c.x+8,c.y+30,"Renderer unavailable / frame failed",0x00AA0000U,0,false);
    int y=c.y+dh+6;
    bk_gui_surface_draw_text(surface,c.x+7,y,s->status,0x00000000U,0,false);
    bk_gui_surface_draw_text(surface,c.x+7,y+15,s->backend,0x00000000U,0,false);
    bk_gui_surface_draw_text(surface,c.x+7,y+30,"1: 2D   2: Bump   3: Ship   4: Water   R: Renderer   Space: Pause",0x00303030U,0,false);
    bk_gui_window_end_immediate_paint(s->win,surface);
    return true;
}
void bleskernos_program_main(void *unused){
    (void)unused;
    bk_gui_desktop_t *desktop=bk_gui_desktop();if(!desktop)return;
    bench_t *s=bk_sys_alloc(sizeof(*s));if(!s)return;*s=(bench_t){0};
    s->pixels=bk_sys_alloc(W*H*4);s->tile=bk_sys_alloc(TILE*TILE*4);
    if(!s->pixels||!s->tile)goto done;
    for(unsigned y=0;y<TILE;y++)for(unsigned x=0;x<TILE;x++)
        s->tile[y*TILE+x]=(x==0||y==0||x==31||y==31)?0xFFFFFFFFU:colors[(x/8+y/8)&3];
    s->win=bk_gui_create_window(desktop,30,12,700,558,"Bles Graphics Test - GLExcess");
    if(!s->win)goto done;
    bk_gui_set_window_min_size(s->win,700,558);
    bk_gui_window_set_owner(s->win,bk_sys_getpid());bk_proc_bind_window(s->win);
    bk_gui_set_window_event_handler(s->win,event,s);
    s->scene=s->request_scene=3;init(s);
    bk_sys_log("[GFXTEST] START 640x480 GLExcess\n");
    uint32_t sample_start=bk_sys_uptime_ms(),sample_frames=0;
    while(bk_gui_window_is_open(s->win)&&!bk_proc_exit_requested()){
        if(s->reset){
            s->reset=0;
            if(s->scene!=s->request_scene||s->force_cpu!=s->request_cpu){
                s->scene=s->request_scene;s->force_cpu=s->request_cpu;init(s);
            }
            sample_start=bk_sys_uptime_ms();sample_frames=0;s->fps100=0;
        }
        if(s->paused){bk_sys_sleep_ms(20);continue;}
        bool ok=s->ready&&(s->scene==1?render2d(s):render3d(s));
        const uint32_t *px=ok?(s->scene==1?s->pixels:bk_ngs3d_pixels(s->ctx)):0;
        bk_ngs3d_caps_t caps={.size=sizeof(caps)};
        bk_ngs3d_stats_t stats={.size=sizeof(stats)};
        if(s->scene!=1&&s->ctx){bk_ngs3d_capabilities(s->ctx,&caps);bk_ngs3d_stats(s->ctx,&stats);}
        snprintf(s->status,sizeof(s->status),"%s | %u.%02u FPS | 640x480 | %s",s->scene==1?"2D":s->scene==2?"GLXS Bump":s->scene==3?"GLXS Ship":"GLXS Water",s->fps100/100,s->fps100%100,s->force_cpu==1?"CPU":s->force_cpu==2?"STRICT":"AUTO");
        if(s->scene==1)snprintf(s->backend,sizeof(s->backend),"%s | errors %u",s->gpu2d?"GPU offscreen copy":"CPU copy",s->failures);
        else snprintf(s->backend,sizeof(s->backend),"%s | draws %u | tris %u | fallback %u | strict %u",caps.renderer?caps.renderer:"No Mesa",stats.draw_calls,stats.triangles,stats.fallbacks,stats.strict_failures);
        bool painted=display(s,px);
        if(ok&&px&&painted){s->frames++;sample_frames++;s->step+=2;}
        else {s->failures++;bk_sys_sleep_ms(80);}
        uint32_t now=bk_sys_uptime_ms(),dt=now-sample_start;
        if(dt>=1000U){s->fps100=sample_frames*100000U/dt;sample_frames=0;sample_start=now;}
        if(now-s->report>=3000U){
            char log[240];snprintf(log,sizeof(log),"[GFXTEST] scene=%u fps100=%u frames=%u errors=%u %s\n",s->scene,s->fps100,s->frames,s->failures,s->backend);
            bk_sys_log(log);s->report=now;
        }
        bk_sys_sleep_ms(1);
    }
    bk_proc_bind_window(0);
    release(s);bk_gui_destroy_window(desktop,s->win);
done:
    if(s->pixels)bk_sys_free(s->pixels);
    if(s->tile)bk_sys_free(s->tile);
    bk_sys_free(s);
}
