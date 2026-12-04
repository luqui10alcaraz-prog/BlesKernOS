/* Run with the Wine desktop visible. The host sends repeated rightward
 * relative packets after each CENTER marker. */
#include <windows.h>
#include <stdio.h>

static int mode(DWORD index, DEVMODEA *out)
{
    *out = (DEVMODEA){0};
    out->dmSize = sizeof(*out);
    return EnumDisplaySettingsA(NULL, index, out);
}

static int change(DWORD width, DWORD height)
{
    DEVMODEA candidate, current;
    for (DWORD i = 0; mode(i, &candidate); ++i) {
        if (candidate.dmPelsWidth != width || candidate.dmPelsHeight != height)
            continue;
        candidate.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        if (ChangeDisplaySettingsA(&candidate, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL)
            return 0;
        return mode(ENUM_CURRENT_SETTINGS, &current) &&
               current.dmPelsWidth == width && current.dmPelsHeight == height;
    }
    return 0;
}

int main(void)
{
    DEVMODEA before, after;
    if (!mode(ENUM_CURRENT_SETTINGS, &before)) return 1;
    int first = change(400, 300);
    int second = change(640, 480);
    int restored = ChangeDisplaySettingsA(NULL, 0) == DISP_CHANGE_SUCCESSFUL &&
                   mode(ENUM_CURRENT_SETTINGS, &after) &&
                   after.dmPelsWidth == before.dmPelsWidth &&
                   after.dmPelsHeight == before.dmPelsHeight;
    printf("[COMPAT:MODES] 400x300=%d 640x480=%d restore=%d\n", first, second, restored);
    fflush(stdout);
    HWND window = CreateWindowExA(0, "STATIC", "Wine pointer probe",
            WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 420, 330,
            NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!window) return 2;
    SetForegroundWindow(window);
    Sleep(1000);
    unsigned passed = 0;
    for (unsigned i = 0; i < 12; ++i) {
        MSG message;
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageA(&message);
        POINT center = {200, 140}, position;
        ClientToScreen(window, &center);
        if (!SetCursorPos(center.x, center.y)) break;
        printf("[COMPAT:POINTER] CENTER cycle=%u x=%ld y=%ld\n", i, center.x, center.y);
        fflush(stdout);
        DWORD wait_start = GetTickCount();
        do {
            Sleep(20);
            if (!GetCursorPos(&position)) return 2;
        } while (position.x == center.x && position.y == center.y &&
                 GetTickCount() - wait_start < 1500);
        LONG dx = position.x - center.x, dy = position.y - center.y;
        printf("[COMPAT:POINTER] cycle=%u dx=%ld dy=%ld\n", i, dx, dy);
        fflush(stdout);
        if (dx == 35 && dy == 0) ++passed;
    }
    printf("[COMPAT:POINTER] checked=%u expected=12\n", passed);
    DestroyWindow(window);
    return passed == 12 && first && second && restored ? 0 : 3;
}
