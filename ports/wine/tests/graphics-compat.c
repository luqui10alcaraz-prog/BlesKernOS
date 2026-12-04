/* Win32 end-to-end graphics checks; an API existing is not a render pass. */
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <d3d9.h>
#include <GL/gl.h>
#include <stdio.h>
#include <string.h>
static LRESULT CALLBACK window_proc(HWND w,UINT m,WPARAM a,LPARAM b){return DefWindowProcA(w,m,a,b);}
static HWND window(void){
    WNDCLASSA c={0};c.lpfnWndProc=window_proc;c.hInstance=GetModuleHandleA(NULL);c.lpszClassName="BlesGraphicsTest";
    RegisterClassA(&c);
    return CreateWindowA(c.lpszClassName,"Wine graphics validation",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
                          80,60,352,300,NULL,NULL,c.hInstance,NULL);
}
static int opengl(void){
    HWND w=window();
    if(!w){printf("[COMPAT:GL] FAIL window error=%lu\n",GetLastError());return 1;}
    HDC dc=GetDC(w);int result=1;
    if(!dc){printf("[COMPAT:GL] FAIL get-dc error=%lu\n",GetLastError());DestroyWindow(w);return 1;}
    PIXELFORMATDESCRIPTOR p={sizeof(p),1,PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER,
                            PFD_TYPE_RGBA,32,0,0,0,0,0,0,8,0,0,0,0,0,16,8,0,PFD_MAIN_PLANE,0,0,0,0};
    int format=ChoosePixelFormat(dc,&p);
    if(!format || !SetPixelFormat(dc,format,&p)){printf("[COMPAT:GL] FAIL pixel-format error=%lu\n",GetLastError());goto done;}
    HGLRC ctx=wglCreateContext(dc);
    if(!ctx || !wglMakeCurrent(dc,ctx)){printf("[COMPAT:GL] FAIL context error=%lu\n",GetLastError());if(ctx)wglDeleteContext(ctx);goto done;}
    printf("[COMPAT:GL] version=%s renderer=%s\n",glGetString(GL_VERSION),glGetString(GL_RENDERER));
    glViewport(0,0,256,256);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();glMatrixMode(GL_MODELVIEW);glLoadIdentity();
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);
    glBegin(GL_TRIANGLES);glColor3f(0,1,0);glVertex3f(-.8f,-.8f,0);glVertex3f(.8f,-.8f,0);glVertex3f(0,.8f,0);glEnd();
    /* This second triangle is behind the first and must not overwrite it. */
    glBegin(GL_TRIANGLES);glColor3f(1,0,0);glVertex3f(-.8f,-.8f,.5f);glVertex3f(.8f,-.8f,.5f);glVertex3f(0,.8f,.5f);glEnd();
    unsigned char rgb[4]={0};glFinish();glReadPixels(128,100,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgb);
    GLenum error=glGetError();
    result=!(rgb[1]>200 && rgb[0]<20 && rgb[2]<20 && error==GL_NO_ERROR);
    printf("[COMPAT:GL] %s triangle-depth pixel=%u,%u,%u error=%x\n",result?"FAIL":"PASS",rgb[0],rgb[1],rgb[2],error);
    SwapBuffers(dc);Sleep(1500);wglMakeCurrent(NULL,NULL);wglDeleteContext(ctx);
 done:ReleaseDC(w,dc);DestroyWindow(w);return result;
}
static HRESULT directdraw_extra(IDirectDraw7 *dd, HWND w, IDirectDrawSurface7 *src,
                                IDirectDrawSurface7 *dst, const char **operation) {
    IDirectDraw *legacy = NULL;
    IDirectDrawClipper *clipper = NULL;
    IDirectDrawSurface7 *primary = NULL;
    IDirectDrawSurface7 *indexed = NULL;
    IDirectDrawPalette *palette = NULL;
    HRESULT hr;

    *operation = "DirectDrawCreate";
    hr = DirectDrawCreate(NULL, &legacy, NULL);
    if (FAILED(hr)) goto done;

    *operation = "primary surface";
    DDSURFACEDESC2 desc = {0};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw7_CreateSurface(dd, &desc, &primary, NULL);
    if (FAILED(hr)) goto done;
    *operation = "window clipper";
    hr = IDirectDraw7_CreateClipper(dd, 0, &clipper, NULL);
    if (FAILED(hr)) goto done;
    hr = IDirectDrawClipper_SetHWnd(clipper, 0, w);
    if (FAILED(hr)) goto done;
    hr = IDirectDrawSurface7_SetClipper(primary, clipper);
    if (FAILED(hr)) goto done;
    HWND observed_window = NULL;
    hr = IDirectDrawClipper_GetHWnd(clipper, &observed_window);
    if (FAILED(hr)) goto done;
    if (observed_window != w) { hr = E_FAIL; goto done; }

    *operation = "BltFast source color key";
    DDCOLORKEY key = {0x0030b060, 0x0030b060};
    hr = IDirectDrawSurface7_SetColorKey(src, DDCKEY_SRCBLT, &key);
    if (FAILED(hr)) goto done;
    RECT pair = {0, 0, 2, 1};
    DDSURFACEDESC2 locked = {0};
    locked.dwSize = sizeof(locked);
    hr = IDirectDrawSurface7_Lock(src, &pair, &locked, DDLOCK_WAIT, NULL);
    if (FAILED(hr)) goto done;
    ((DWORD *)locked.lpSurface)[1] = 0x00224466;
    hr = IDirectDrawSurface7_Unlock(src, &pair);
    if (FAILED(hr)) goto done;
    hr = IDirectDrawSurface7_Lock(dst, &pair, &locked, DDLOCK_WAIT, NULL);
    if (FAILED(hr)) goto done;
    ((DWORD *)locked.lpSurface)[0] = 0x00663311;
    hr = IDirectDrawSurface7_Unlock(dst, &pair);
    if (FAILED(hr)) goto done;
    hr = IDirectDrawSurface7_BltFast(dst, 0, 0, src, &pair, DDBLTFAST_SRCCOLORKEY | DDBLTFAST_WAIT);
    if (FAILED(hr)) goto done;
    hr = IDirectDrawSurface7_Lock(dst, &pair, &locked, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    if (FAILED(hr)) goto done;
    const DWORD *pixels = locked.lpSurface;
    BOOL key_ok = pixels[0] == 0x00663311 && pixels[1] == 0x00224466;
    hr = IDirectDrawSurface7_Unlock(dst, &pair);
    if (FAILED(hr)) goto done;
    if (!key_ok) { hr = E_FAIL; goto done; }

    *operation = "indexed surface palette";
    PALETTEENTRY entries[256] = {0};
    const PALETTEENTRY color = {0x11, 0x44, 0x99, 0};
    entries[42] = color;
    hr = IDirectDraw7_CreatePalette(dd, DDPCAPS_8BIT | DDPCAPS_ALLOW256, entries, &palette, NULL);
    if (FAILED(hr)) goto done;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = desc.dwHeight = 64;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    desc.ddpfPixelFormat.dwFlags = DDPF_RGB | DDPF_PALETTEINDEXED8;
    desc.ddpfPixelFormat.dwRGBBitCount = 8;
    hr = IDirectDraw7_CreateSurface(dd, &desc, &indexed, NULL);
    if (FAILED(hr)) goto done;
    hr = IDirectDrawSurface7_SetPalette(indexed, palette);
    if (FAILED(hr)) goto done;
    PALETTEENTRY observed_color;
    hr = IDirectDrawPalette_GetEntries(palette, 0, 42, 1, &observed_color);
    if (SUCCEEDED(hr) && memcmp(&observed_color, &color, sizeof(color))) hr = E_FAIL;

 done:
    if (indexed) IDirectDrawSurface7_Release(indexed);
    if (palette) IDirectDrawPalette_Release(palette);
    if (primary) IDirectDrawSurface7_Release(primary);
    if (clipper) IDirectDrawClipper_Release(clipper);
    if (legacy) IDirectDraw_Release(legacy);
    return hr;
}

static int directdraw_display(void) {
    HWND w = window();
    if (!w) {
        printf("[COMPAT:DDRAW:DISPLAY] FAIL window error=%lu\n", GetLastError());
        return 1;
    }

    IDirectDraw7 *dd = NULL;
    IDirectDrawSurface7 *front = NULL;
    IDirectDrawSurface7 *back = NULL;
    BOOL exclusive = FALSE;
    BOOL mode_changed = FALSE;
    const char *operation = "DirectDrawCreateEx";
    HRESULT hr = DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL);
    if (FAILED(hr)) goto done;

    DDSURFACEDESC2 original = {0};
    original.dwSize = sizeof(original);
    operation = "read original mode";
    hr = IDirectDraw7_GetDisplayMode(dd, &original);
    if (FAILED(hr)) goto done;
    operation = "exclusive full screen";
    hr = IDirectDraw7_SetCooperativeLevel(dd, w, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    if (FAILED(hr)) goto done;
    exclusive = TRUE;
    operation = "640x480x16 mode";
    hr = IDirectDraw7_SetDisplayMode(dd, 640, 480, 16, 0, 0);
    if (FAILED(hr)) goto done;
    mode_changed = TRUE;

    DDSURFACEDESC2 desc = {0};
    desc.dwSize = sizeof(desc);
    operation = "read active mode";
    hr = IDirectDraw7_GetDisplayMode(dd, &desc);
    if (FAILED(hr)) goto done;
    if (desc.dwWidth != 640 || desc.dwHeight != 480 || desc.ddpfPixelFormat.dwRGBBitCount != 16) {
        hr = E_FAIL;
        goto done;
    }

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    desc.dwBackBufferCount = 1;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX;
    operation = "create flip chain";
    hr = IDirectDraw7_CreateSurface(dd, &desc, &front, NULL);
    if (FAILED(hr)) goto done;
    DDSCAPS2 caps = {0};
    caps.dwCaps = DDSCAPS_BACKBUFFER;
    hr = IDirectDrawSurface7_GetAttachedSurface(front, &caps, &back);
    if (FAILED(hr)) goto done;

    DDBLTFX effect = {0};
    effect.dwSize = sizeof(effect);
    effect.dwFillColor = 0x07e0;
    operation = "fill back buffer";
    hr = IDirectDrawSurface7_Blt(back, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &effect);
    if (FAILED(hr)) goto done;
    operation = "flip";
    hr = IDirectDrawSurface7_Flip(front, NULL, DDFLIP_WAIT);
    if (FAILED(hr)) goto done;
    operation = "read displayed buffer";
    RECT pixel_rect = {0, 0, 1, 1};
    hr = IDirectDrawSurface7_Lock(front, &pixel_rect, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    if (FAILED(hr)) goto done;
    WORD pixel = *(const WORD *)desc.lpSurface;
    hr = IDirectDrawSurface7_Unlock(front, &pixel_rect);
    if (FAILED(hr)) goto done;
    if (pixel != (WORD)effect.dwFillColor) { hr = E_FAIL; goto done; }
    operation = "restore surfaces";
    hr = IDirectDraw7_RestoreAllSurfaces(dd);

 done:
    if (back) IDirectDrawSurface7_Release(back);
    if (front) IDirectDrawSurface7_Release(front);
    if (mode_changed) {
        HRESULT restored = IDirectDraw7_RestoreDisplayMode(dd);
        DDSURFACEDESC2 mode = {0};
        mode.dwSize = sizeof(mode);
        if (SUCCEEDED(restored)) restored = IDirectDraw7_GetDisplayMode(dd, &mode);
        if (SUCCEEDED(restored) && (mode.dwWidth != original.dwWidth || mode.dwHeight != original.dwHeight
                                   || mode.ddpfPixelFormat.dwRGBBitCount != original.ddpfPixelFormat.dwRGBBitCount))
            restored = E_FAIL;
        if (FAILED(restored)) {
            if (FAILED(hr)) printf("[COMPAT:DDRAW:DISPLAY] FAIL restore mode hr=%08lx\n", restored);
            else {
                operation = "restore mode";
                hr = restored;
            }
        }
    }
    if (exclusive) IDirectDraw7_SetCooperativeLevel(dd, w, DDSCL_NORMAL);
    if (dd) IDirectDraw7_Release(dd);
    DestroyWindow(w);
    if (FAILED(hr)) {
        printf("[COMPAT:DDRAW:DISPLAY] FAIL %s hr=%08lx\n", operation, hr);
        return 1;
    }
    puts("[COMPAT:DDRAW:DISPLAY] PASS exclusive-mode-flip-readback-restore");
    return 0;
}

static int directdraw(BOOL extra){
    IDirectDraw7 *dd=NULL;IDirectDrawSurface7 *src=NULL,*dst=NULL;HWND w=window();int result=1;
    if(!w){printf("[COMPAT:DDRAW] FAIL window error=%lu\n",GetLastError());return 1;}
    HRESULT hr=DirectDrawCreateEx(NULL,(void **)&dd,&IID_IDirectDraw7,NULL);
    if(FAILED(hr)){printf("[COMPAT:DDRAW] FAIL create hr=%lx\n",hr);goto done;}
    hr=IDirectDraw7_SetCooperativeLevel(dd,w,DDSCL_NORMAL);if(FAILED(hr))goto error;
    DDSURFACEDESC2 d={0};d.dwSize=sizeof(d);d.dwFlags=DDSD_CAPS|DDSD_WIDTH|DDSD_HEIGHT|DDSD_PIXELFORMAT;
    d.dwWidth=d.dwHeight=256;d.ddsCaps.dwCaps=DDSCAPS_OFFSCREENPLAIN|DDSCAPS_SYSTEMMEMORY;
    d.ddpfPixelFormat.dwSize=sizeof(d.ddpfPixelFormat);d.ddpfPixelFormat.dwFlags=DDPF_RGB;
    d.ddpfPixelFormat.dwRGBBitCount=32;d.ddpfPixelFormat.dwRBitMask=0xff0000;
    d.ddpfPixelFormat.dwGBitMask=0xff00;d.ddpfPixelFormat.dwBBitMask=0xff;
    hr=IDirectDraw7_CreateSurface(dd,&d,&src,NULL);if(FAILED(hr))goto error;
    hr=IDirectDraw7_CreateSurface(dd,&d,&dst,NULL);if(FAILED(hr))goto error;
    DDSURFACEDESC2 lock={0};lock.dwSize=sizeof(lock);
    hr=IDirectDrawSurface7_Lock(src,NULL,&lock,DDLOCK_WAIT,NULL);if(FAILED(hr))goto error;
    for(unsigned y=0;y<256;y++)for(unsigned x=0;x<256;x++)
        ((DWORD *)((BYTE *)lock.lpSurface+y*lock.lPitch))[x]=0x0030b060;
    IDirectDrawSurface7_Unlock(src,NULL);
    hr=IDirectDrawSurface7_Blt(dst,NULL,src,NULL,DDBLT_WAIT,NULL);if(FAILED(hr))goto error;
    lock.dwSize=sizeof(lock);hr=IDirectDrawSurface7_Lock(dst,NULL,&lock,DDLOCK_WAIT|DDLOCK_READONLY,NULL);if(FAILED(hr))goto error;
    unsigned good_pixels = 0;
    for (unsigned y = 0; y < 256; ++y) {
        const DWORD *row = (const DWORD *)((const BYTE *)lock.lpSurface + y * lock.lPitch);
        for (unsigned x = 0; x < 256; ++x) good_pixels += row[x] == 0x0030b060;
    }
    hr = IDirectDrawSurface7_Unlock(dst, NULL);
    if (FAILED(hr)) goto error;
    result = good_pixels != 65536;
    printf("[COMPAT:DDRAW] %s lock-blit-read pixels=%u\n", result ? "FAIL" : "PASS", good_pixels);
    if (extra && !result) {
        const char *operation;
        hr = directdraw_extra(dd, w, src, dst, &operation);
        result = FAILED(hr);
        if (result) printf("[COMPAT:DDRAW:EXTRA] FAIL %s hr=%08lx\n", operation, hr);
        else puts("[COMPAT:DDRAW:EXTRA] PASS legacy-primary-clipper-bltfast-colorkey-palette");
    }
    goto done;
 error:printf("[COMPAT:DDRAW] FAIL operation hr=%lx\n",hr);
 done:if(src)IDirectDrawSurface7_Release(src);if(dst)IDirectDrawSurface7_Release(dst);if(dd)IDirectDraw7_Release(dd);DestroyWindow(w);return result;
}
static int direct3d(void){
    HWND w=window();
    if(!w){printf("[COMPAT:D3D9] FAIL window error=%lu\n",GetLastError());return 1;}
    IDirect3D9 *d3d=Direct3DCreate9(D3D_SDK_VERSION);int result=1;
    if(!d3d){printf("[COMPAT:D3D9] FAIL no-adapter\n");DestroyWindow(w);return 1;}
    IDirect3DDevice9 *device=NULL;D3DPRESENT_PARAMETERS p={0};p.Windowed=TRUE;p.SwapEffect=D3DSWAPEFFECT_DISCARD;
    p.BackBufferWidth=p.BackBufferHeight=256;p.BackBufferFormat=D3DFMT_X8R8G8B8;p.hDeviceWindow=w;
    HRESULT hr=IDirect3D9_CreateDevice(d3d,0,D3DDEVTYPE_HAL,w,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&p,&device);
    if(FAILED(hr)){printf("[COMPAT:D3D9] FAIL create-device hr=%lx\n",hr);goto done;}
    hr=IDirect3DDevice9_Clear(device,0,NULL,D3DCLEAR_TARGET,0xff30b060,1,0);if(FAILED(hr))goto done;
    IDirect3DSurface9 *target=NULL,*copy=NULL;
    hr=IDirect3DDevice9_GetRenderTarget(device,0,&target);if(FAILED(hr))goto done;
    hr=IDirect3DDevice9_CreateOffscreenPlainSurface(device,256,256,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&copy,NULL);
    if(SUCCEEDED(hr))hr=IDirect3DDevice9_GetRenderTargetData(device,target,copy);
    if(SUCCEEDED(hr)){
        D3DLOCKED_RECT lock;hr=IDirect3DSurface9_LockRect(copy,&lock,NULL,D3DLOCK_READONLY);
        if(SUCCEEDED(hr)){DWORD pixel=*(DWORD *)lock.pBits;result=(pixel&0xffffff)!=0x30b060;
            printf("[COMPAT:D3D9] %s clear-readback pixel=%08lx\n",result?"FAIL":"PASS",pixel);
            IDirect3DSurface9_UnlockRect(copy);}
    }
    if(FAILED(hr))printf("[COMPAT:D3D9] FAIL readback hr=%lx\n",hr);
    if(copy)IDirect3DSurface9_Release(copy);IDirect3DSurface9_Release(target);
    IDirect3DDevice9_Present(device,NULL,NULL,NULL,NULL);Sleep(1500);
 done:if(device)IDirect3DDevice9_Release(device);IDirect3D9_Release(d3d);DestroyWindow(w);return result;
}
int main(int argc,char **argv){
    setvbuf(stdout,NULL,_IONBF,0);
    const char *test=argc>=2 ? argv[1] : NULL;
#ifdef BK_GRAPHICS_COMPAT_DEFAULT
    if(!test)test=BK_GRAPHICS_COMPAT_DEFAULT;
#endif
    if(!test)return 2;
    if(!strcmp(test,"gl"))return opengl();
    if(!strcmp(test,"ddraw"))return directdraw(FALSE);
    if(!strcmp(test,"ddraw-extra"))return directdraw(TRUE);
    if(!strcmp(test,"ddraw-display"))return directdraw_display();
    if(!strcmp(test,"d3d9"))return direct3d();
    return 2;
}
