/* Exercise the first ShellWindows and Progman clients after desktop startup. */
#define COBJMACROS
#include <windows.h>
#include <ddeml.h>
#include <exdisp.h>
#include <objbase.h>
#include <stdio.h>

#ifndef CLASSIC_DDE_FIRST
#define CLASSIC_DDE_FIRST 0
#endif

static HRESULT check_shell_windows(void)
{
    IShellWindows *shell_windows = NULL;
    IDispatch *desktop = NULL;
    VARIANT empty;
    LONG hwnd = 0;
    HRESULT result = CoInitialize(NULL);

    if (FAILED(result)) return result;
    result = CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER,
                              &IID_IShellWindows, (void **)&shell_windows);
    if (SUCCEEDED(result))
    {
        VariantInit(&empty);
        result = IShellWindows_FindWindowSW(shell_windows, &empty, &empty, SWC_DESKTOP,
                                            &hwnd, SWFO_NEEDDISPATCH, &desktop);
        if (SUCCEEDED(result) && (!desktop || (HWND)(LONG_PTR)hwnd != GetDesktopWindow() ||
                                  GetShellWindow() != GetDesktopWindow()))
            result = E_FAIL;
    }
    if (desktop) IDispatch_Release(desktop);
    if (shell_windows) IShellWindows_Release(shell_windows);
    CoUninitialize();
    return result;
}

static HDDEDATA CALLBACK dde_callback(UINT type, UINT format, HCONV conversation,
                                      HSZ first, HSZ second, HDDEDATA data,
                                      ULONG_PTR first_data, ULONG_PTR second_data)
{
    (void)type;
    (void)format;
    (void)conversation;
    (void)first;
    (void)second;
    (void)data;
    (void)first_data;
    (void)second_data;
    return NULL;
}

static UINT check_progman(void)
{
    DWORD instance = 0;
    HSZ progman, groups;
    HCONV conversation = NULL;
    HDDEDATA response = NULL;
    UINT result = DdeInitializeA(&instance, dde_callback, APPCMD_CLIENTONLY, 0);

    if (result != DMLERR_NO_ERROR) return result;
    progman = DdeCreateStringHandleA(instance, "Progman", CP_WINANSI);
    groups = DdeCreateStringHandleA(instance, "Groups", CP_WINANSI);
    if (progman && groups && (conversation = DdeConnect(instance, progman, progman, NULL)))
        response = DdeClientTransaction(NULL, 0, conversation, groups, CF_TEXT, XTYP_REQUEST,
                                        3000, NULL);
    if (!response)
    {
        result = DdeGetLastError(instance);
        if (result == DMLERR_NO_ERROR) result = DMLERR_NOTPROCESSED;
    }
    if (response) DdeFreeDataHandle(response);
    if (conversation) DdeDisconnect(conversation);
    if (groups) DdeFreeStringHandle(instance, groups);
    if (progman) DdeFreeStringHandle(instance, progman);
    DdeUninitialize(instance);
    return result;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    HWND window;
    HRESULT shell_result;
    UINT dde_result;

    (void)previous;
    (void)command;
    (void)show;
    /* Force the first real desktop/driver initialization before testing clients. */
    window = CreateWindowExW(0, L"STATIC", L"Classic shell readiness", WS_OVERLAPPEDWINDOW,
                            0, 0, 320, 160, NULL, NULL, instance, NULL);
    if (!window)
    {
        fprintf(stderr, "[CLASSIC:SHELL-READY] FAIL CreateWindow=%lu\n", (unsigned long)GetLastError());
        return 1;
    }

    /* Use separate cold guests so success from one client cannot mask the other's startup race. */
    if (CLASSIC_DDE_FIRST)
    {
        dde_result = check_progman();
        shell_result = check_shell_windows();
    }
    else
    {
        shell_result = check_shell_windows();
        dde_result = check_progman();
    }
    DestroyWindow(window);
    if (FAILED(shell_result) || dde_result != DMLERR_NO_ERROR)
    {
        fprintf(stderr, "[CLASSIC:SHELL-READY] FAIL ShellWindows=%08lx Progman=%#x\n",
                (unsigned long)shell_result, dde_result);
        return 2;
    }
    fputs("[CLASSIC:SHELL-READY] PASS desktop COM dispatch and Progman DDE request\n", stderr);
    return 0;
}
