/* GLExcess scene port, original scenes GPL-2.0-or-later, see LICENSE.
 * Original textures packed verbatim. Native file and GLU/GLUT substitutes.
 * The scene renderer is not the original GLExcess benchmarking program. */
typedef struct { GLuint id; } Texture;
typedef struct {const char *name;uint32_t offset,size;} xs_asset_t;
static const xs_asset_t xs_assets[]={
#include "assets.inc"
};
static bool xs_failed;
static unsigned xs_rng=1;
static int xs_rand(void){xs_rng=xs_rng*1664525U+1013904223U;return (int)((xs_rng>>8)&0x7fffU);}
static void xs_kill(Texture *t){if(t->id)p_glDeleteTextures(1,&t->id);t->id=0;}
static void xs_use(Texture *t){p_glBindTexture(GL_TEXTURE_2D,t->id);}
static bool xs_read(int fd,void *buf,uint32_t n){
    uint8_t *p=buf;
    while(n){int got=bk_file_read(fd,p,n);if(got<=0||(uint32_t)got>n)return false;p+=got;n-=(uint32_t)got;}
    return true;
}
static bool xs_equal(const char *a,const char *b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static bool xs_load(Texture *t,const char *name){
    xs_kill(t);
    const xs_asset_t *a=0;
    for(unsigned i=0;i<sizeof(xs_assets)/sizeof(xs_assets[0]);i++)if(xs_equal(name,xs_assets[i].name)){a=&xs_assets[i];break;}
    if(!a){xs_failed=true;return false;}
    int fd=bk_file_open("/SYSTEM/PROGRAMS/GLXS.PAK",BK_FILE_READ_ONLY);
    uint8_t hdr[2];uint8_t *data=0;bool ok=false;
    if(fd<0)goto done;
    if(bk_file_seek(fd,(int32_t)a->offset,0)!=(int32_t)a->offset||!xs_read(fd,hdr,2))goto done;
    if(hdr[0]<48||hdr[0]>59||hdr[1]<48||hdr[1]>59)goto done;
    unsigned w=1U<<(hdr[0]-48),h=1U<<(hdr[1]-48);
    if(a->size!=w*h*3U+2U)goto done;
    data=bk_sys_alloc(a->size-2U);if(!data||!xs_read(fd,data,a->size-2U))goto done;
    p_glGenTextures(1,&t->id);if(!t->id)goto done;xs_use(t);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    /* Preserve upstream trilinear filtering and generate all RGB mip levels.
     * Mesa may fall back for this state; report it rather than hide it. */
    p_glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    for(unsigned level=0;;level++){
        p_glTexImage2D(GL_TEXTURE_2D,level,GL_RGB,w,h,0,GL_RGB,GL_UNSIGNED_BYTE,data);
        if(w==1&&h==1)break;
        unsigned nw=w>1?w/2:1,nh=h>1?h/2:1;
        for(unsigned y=0;y<nh;y++)for(unsigned x=0;x<nw;x++)for(unsigned c=0;c<3;c++){
            unsigned x0=x*2,x1=w>1?x0+1:x0,y0=y*2,y1=h>1?y0+1:y0;
            data[(y*nw+x)*3+c]=(uint8_t)((data[(y0*w+x0)*3+c]+data[(y0*w+x1)*3+c]+data[(y1*w+x0)*3+c]+data[(y1*w+x1)*3+c]+2)/4);
        }
        w=nw;h=nh;
    }
    p_glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    ok=p_glGetError()==GL_NO_ERROR;
done:
    if(fd>=0)bk_file_close(fd);
    if(data)bk_sys_free(data);
    if(!ok){xs_kill(t);xs_failed=true;}
    return ok;
}
static void gluPerspective(double fov,double aspect,double nearz,double farz){
    double y=nearz*tan(fov*3.141592653589793/360.0);
    p_glFrustum(-y*aspect,y*aspect,-y,y,nearz,farz);
}
/* Compatibility tessellators for the GLU cylinder and GLUT torus/cone
 * calls in scenes 05/06. Same slice/stack counts as the upstream calls. */
typedef struct {bool textured;} GLUquadricObj;
#define GLU_SMOOTH 100000
static GLUquadricObj xs_quadric;
static GLUquadricObj *gluNewQuadric(void){xs_quadric.textured=false;return &xs_quadric;}
static void gluQuadricNormals(GLUquadricObj *q,int mode){(void)q;(void)mode;}
static void gluQuadricTexture(GLUquadricObj *q,bool on){q->textured=on;}
static void gluCylinder(GLUquadricObj *q,double base,double top,double height,int slices,int stacks){
    if(height<=0||slices<3||stacks<1)return;
    double slope=(base-top)/height,inv=1/sqrt(1+slope*slope);
    for(int j=0;j<stacks;j++){
        double v0=(double)j/stacks,v1=(double)(j+1)/stacks;
        p_glBegin(GL_QUAD_STRIP);
        for(int i=0;i<=slices;i++){
            double u=(double)i/slices,a=u*2*3.141592653589793,co=cos(a),si=sin(a);
            p_glNormal3f(co*inv,si*inv,slope*inv);
            if(q&&q->textured)p_glTexCoord2f(u,v1);
            p_glVertex3f((base+(top-base)*v1)*co,(base+(top-base)*v1)*si,height*v1);
            if(q&&q->textured)p_glTexCoord2f(u,v0);
            p_glVertex3f((base+(top-base)*v0)*co,(base+(top-base)*v0)*si,height*v0);
        }p_glEnd();
    }
}
static void glutSolidCone(double base,double height,int slices,int stacks){
    gluCylinder(0,base,0,height,slices,stacks);
    p_glBegin(GL_TRIANGLE_FAN);p_glNormal3f(0,0,-1);p_glVertex3f(0,0,0);
    for(int i=slices;i>=0;i--){double a=i*2*3.141592653589793/slices;p_glVertex3f(base*cos(a),base*sin(a),0);}p_glEnd();
}
static void glutSolidCube(double size){
    p_glPushMatrix();p_glScalef(size*.5,size*.5,size*.5);cube();p_glPopMatrix();
}
static void glutSolidTorus(double inner,double outer,int sides,int rings){
    for(int j=0;j<rings;j++){
        p_glBegin(GL_QUAD_STRIP);
        for(int i=0;i<=sides;i++)for(int k=0;k<2;k++){
            double u=2*3.141592653589793*(j+k)/rings,v=2*3.141592653589793*i/sides;
            double cu=cos(u),su=sin(u),cv=cos(v),sv=sin(v);
            p_glNormal3f(cu*cv,su*cv,sv);
            p_glVertex3f(cu*(outer+inner*cv),su*(outer+inner*cv),inner*sv);
        }p_glEnd();
    }
}
#include "scene05.inc"
#include "scene06.inc"
#include "scene09.inc"
static void xs_clean(unsigned scene){
    if(scene==2&&!c_init_pending)c_Clean();
    if(scene==3&&!e_init_pending)e_Clean();
    if(scene==4&&!h_init_pending)h_Clean();
}
static bool xs_draw(unsigned scene,unsigned step){
    /* Upstream time scale, fixed 33-ms animation increments so both
     * renderers draw the same sequence, regardless of speed. */
    /* Start directly in a representative demanding segment instead of
     * timing black/white introductory fades. Keep original scene geometry,
     * materials, particle counts and rendering passes. Seed timeline state
     * that upstream would otherwise establish during the introduction. */
    GLfloat t=step*16.5f;
    if(scene==2){
        if(c_init_pending){
            c_InitGL();c_init_pending=false;c_first=false;c_factor=1;
            c_radius=-75;c_zeta=.095f*55+1.5f;
            for(int i=0;i<c_numpart;i++)
                while(c_ci[i]<2 && c_zeta*8.22f/(30*c_ci[i]+30-3*i) > ((i%2)?1.07f:.98f))c_ci[i]++;
        }
        t+=10000;
    } else if(scene==3){
        if(e_init_pending){
            e_InitGL();e_init_pending=false;e_scene=true;e_timer=7.7f;
            e_speed=.125f;e_zeta=e_speed*(e_timer-1)*174;
        }
        t+=10670;
    } else {
        if(h_init_pending){
            h_InitGL();h_init_pending=false;h_timer=10;h_zeta=9;h_radius=-1;
            for(int i=0;i<h_num;i++)parts[i].init=8500;
            for(int i=0;i<h_num1;i++)parts1[i].init=8500;
        }
        t+=950;
    }
    bool running=scene==2?c_DrawGLScene(t):scene==3?e_DrawGLScene(t):h_DrawGLScene(t);
    return running&&!xs_failed;
}
