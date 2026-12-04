/* Exercise the DirectInput 5 input path used by late-1990s Win32 games. */
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0500
#include <windows.h>
#include <dinput.h>
#include <stdio.h>

static HRESULT read_device(IDirectInputA *input, HWND window, const GUID *id,
                           const DIDATAFORMAT *format, void *state, DWORD size)
{
    IDirectInputDeviceA *device;
    HRESULT hr = IDirectInput_CreateDevice(input, id, &device, NULL);
    if (FAILED(hr)) return hr;

    hr = IDirectInputDevice_SetDataFormat(device, format);
    if (SUCCEEDED(hr))
        hr = IDirectInputDevice_SetCooperativeLevel(device, window,
                                                   DISCL_NONEXCLUSIVE | DISCL_FOREGROUND);
    if (SUCCEEDED(hr)) hr = IDirectInputDevice_Acquire(device);
    if (SUCCEEDED(hr))
    {
        hr = IDirectInputDevice_GetDeviceState(device, size, state);
        IDirectInputDevice_Unacquire(device);
    }
    IDirectInputDevice_Release(device);
    return hr;
}

int main(void)
{
    HINSTANCE instance = GetModuleHandleA(NULL);
    WNDCLASSA klass = {0};
    klass.lpfnWndProc = DefWindowProcA;
    klass.hInstance = instance;
    klass.lpszClassName = "BlesClassicDirectInput";
    if (!RegisterClassA(&klass))
    {
        printf("[CLASSIC:DI5] FAIL RegisterClass error=%lu\n", GetLastError());
        return 1;
    }
    HWND window = CreateWindowExA(0, klass.lpszClassName, "DirectInput 5 probe",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT,
                                  CW_USEDEFAULT, 320, 200, NULL, NULL, instance, NULL);
    if (!window)
    {
        printf("[CLASSIC:DI5] FAIL CreateWindow error=%lu\n", GetLastError());
        return 2;
    }
    SetForegroundWindow(window);
    UpdateWindow(window);

    IDirectInputA *input;
    BYTE keyboard[256];
    DIMOUSESTATE mouse;
    HRESULT init = DirectInputCreateA(instance, DIRECTINPUT_VERSION, &input, NULL);
    HRESULT keyboard_hr = init, mouse_hr = init;
    if (SUCCEEDED(init))
    {
        keyboard_hr = read_device(input, window, &GUID_SysKeyboard, &c_dfDIKeyboard,
                                  keyboard, sizeof(keyboard));
        mouse_hr = read_device(input, window, &GUID_SysMouse, &c_dfDIMouse,
                               &mouse, sizeof(mouse));
        IDirectInput_Release(input);
    }
    DestroyWindow(window);
    printf("[CLASSIC:DI5] create=%#lx keyboard=%#lx mouse=%#lx\n",
           (unsigned long)init, (unsigned long)keyboard_hr, (unsigned long)mouse_hr);
    if (FAILED(init) || FAILED(keyboard_hr) || FAILED(mouse_hr)) return 3;
    puts("[CLASSIC:DI5] PASS keyboard and mouse state");
    return 0;
}
