/* DirectDraw 7 system-memory Lock/Blt/Lock with per-operation serial markers. */
#define COBJMACROS
#define DIRECTDRAW_VERSION 0x0700
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>

enum { WIDTH = 256, HEIGHT = 256 };

static void begin_step(const char *operation)
{
    printf("[COMPAT:DDRAW] BEGIN %s\n", operation);
    fflush(stdout);
}

static DWORD color(unsigned x, unsigned y)
{
    return 0x00300000UL | ((DWORD)y << 8) | x;
}

int main(void)
{
    const char *operation = "CreateWindow";
    begin_step(operation);
    HWND window = CreateWindowExA(0, "STATIC", "DirectDraw readback probe",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 320, 320,
                                  NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!window) {
        printf("[COMPAT:DDRAW] FAIL CreateWindow error=%lu\n", (unsigned long)GetLastError());
        return 1;
    }

    IDirectDraw7 *device = NULL;
    IDirectDrawSurface7 *source = NULL, *destination = NULL;
    DDSURFACEDESC2 description = {0};
    description.dwSize = sizeof(description);
    description.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    description.dwWidth = WIDTH;
    description.dwHeight = HEIGHT;
    description.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    description.ddpfPixelFormat.dwSize = sizeof(description.ddpfPixelFormat);
    description.ddpfPixelFormat.dwFlags = DDPF_RGB;
    description.ddpfPixelFormat.dwRGBBitCount = 32;
    description.ddpfPixelFormat.dwRBitMask = 0x00ff0000;
    description.ddpfPixelFormat.dwGBitMask = 0x0000ff00;
    description.ddpfPixelFormat.dwBBitMask = 0x000000ff;

    int result = 1;
    operation = "DirectDrawCreateEx";
    begin_step(operation);
    HRESULT hr = DirectDrawCreateEx(NULL, (void **)&device, &IID_IDirectDraw7, NULL);
    if (FAILED(hr)) goto finished;
    operation = "SetCooperativeLevel";
    begin_step(operation);
    hr = IDirectDraw7_SetCooperativeLevel(device, window, DDSCL_NORMAL);
    if (FAILED(hr)) goto finished;
    operation = "CreateSurface(source)";
    begin_step(operation);
    hr = IDirectDraw7_CreateSurface(device, &description, &source, NULL);
    if (FAILED(hr)) goto finished;
    operation = "CreateSurface(destination)";
    begin_step(operation);
    hr = IDirectDraw7_CreateSurface(device, &description, &destination, NULL);
    if (FAILED(hr)) goto finished;

    DDSURFACEDESC2 lock = {0};
    lock.dwSize = sizeof(lock);
    operation = "Lock(source)";
    begin_step(operation);
    hr = IDirectDrawSurface7_Lock(source, NULL, &lock, DDLOCK_WAIT, NULL);
    if (FAILED(hr)) goto finished;
    if (!lock.lpSurface || lock.lPitch < WIDTH * (LONG)sizeof(DWORD)) {
        IDirectDrawSurface7_Unlock(source, NULL);
        operation = "Lock(source) layout";
        hr = E_FAIL;
        goto finished;
    }
    for (unsigned y = 0; y < HEIGHT; ++y) {
        DWORD *row = (DWORD *)((BYTE *)lock.lpSurface + y * lock.lPitch);
        for (unsigned x = 0; x < WIDTH; ++x) row[x] = color(x, y);
    }
    operation = "Unlock(source)";
    begin_step(operation);
    hr = IDirectDrawSurface7_Unlock(source, NULL);
    if (FAILED(hr)) goto finished;
    operation = "Blt";
    begin_step(operation);
    hr = IDirectDrawSurface7_Blt(destination, NULL, source, NULL, DDBLT_WAIT, NULL);
    if (FAILED(hr)) goto finished;

    lock = (DDSURFACEDESC2){ .dwSize = sizeof(lock) };
    operation = "Lock(destination)";
    begin_step(operation);
    hr = IDirectDrawSurface7_Lock(destination, NULL, &lock, DDLOCK_READONLY | DDLOCK_WAIT, NULL);
    if (FAILED(hr)) goto finished;
    unsigned mismatches = 0;
    if (lock.lpSurface && lock.lPitch >= WIDTH * (LONG)sizeof(DWORD)) {
        for (unsigned y = 0; y < HEIGHT; ++y) {
            const DWORD *row = (const DWORD *)((const BYTE *)lock.lpSurface + y * lock.lPitch);
            for (unsigned x = 0; x < WIDTH; ++x) {
                if ((row[x] & 0x00ffffff) != color(x, y)) ++mismatches;
            }
        }
    } else {
        mismatches = WIDTH * HEIGHT;
    }
    operation = "Unlock(destination)";
    begin_step(operation);
    hr = IDirectDrawSurface7_Unlock(destination, NULL);
    if (FAILED(hr)) goto finished;
    if (mismatches) {
        printf("[COMPAT:DDRAW] mismatched pixels=%u\n", mismatches);
        operation = "destination readback";
        hr = E_FAIL;
        goto finished;
    }
    printf("[COMPAT:DDRAW] PASS lock-blit-read pixels=%u\n", WIDTH * HEIGHT);
    result = 0;

finished:
    if (result) printf("[COMPAT:DDRAW] FAIL %s HRESULT=0x%08lx\n", operation, (unsigned long)hr);
    if (destination) IDirectDrawSurface7_Release(destination);
    if (source) IDirectDrawSurface7_Release(source);
    if (device) IDirectDraw7_Release(device);
    DestroyWindow(window);
    return result;
}
