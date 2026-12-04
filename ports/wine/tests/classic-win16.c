/* Build with Open Watcom for Windows 3.x (16-bit NE). */
#include <windows.h>
#include <string.h>

int PASCAL WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR arguments, int show)
{
    static const char path[] = "C:\\BK16TEST.INI";
    static const char value[] = "classic-setup";
    WNDCLASS klass;
    HWND window;
    HDC dc;
    int painted;
    char readback[32];
    (void)previous;
    (void)arguments;
    (void)show;

    if (!WritePrivateProfileString("Probe", "Marker", value, path)) return 11;
    if (GetPrivateProfileString("Probe", "Marker", "", readback, sizeof(readback), path)
            != sizeof(value) - 1 || strcmp(readback, value)) return 12;

    memset(&klass, 0, sizeof(klass));
    klass.lpfnWndProc = DefWindowProc;
    klass.hInstance = instance;
    klass.lpszClassName = "BlesWin16Probe";
    if (!RegisterClass(&klass)) return 13;
    window = CreateWindow(klass.lpszClassName, "Classic Win16 probe",
                          WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT,
                          CW_USEDEFAULT, 320, 180, 0, 0, instance, 0);
    if (!window) return 14;
    dc = GetDC(window);
    if (!dc) return 15;
    painted = TextOut(dc, 4, 4, value, sizeof(value) - 1);
    ReleaseDC(window, dc);
    DestroyWindow(window);
    if (!painted) return 16;
    if (!WritePrivateProfileString("Probe", "Painted", "yes", path)) return 17;
    WritePrivateProfileString(NULL, NULL, NULL, path);
    return 0;
}
