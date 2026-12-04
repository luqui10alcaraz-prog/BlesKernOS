/* Resolve a Windows shortcut and retain the target's process handle.
 * ShellExecute's shortcut context-menu handler does not propagate that
 * handle to Wine start.exe, so the X11 session can otherwise close early. */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>

#define LINK_CAPACITY 4096

static const WCHAR *link_path(const WCHAR *argument, WCHAR *buffer)
{
    if (*argument != '/') return argument;
    WCHAR unix_path[LINK_CAPACITY];
    if (swprintf(unix_path, LINK_CAPACITY, L"\\\\?\\unix%ls", argument) < 0)
        return NULL;
    HANDLE file = CreateFileW(unix_path, FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    DWORD length = GetFinalPathNameByHandleW(file, buffer, LINK_CAPACITY, VOLUME_NAME_DOS);
    CloseHandle(file);
    if (!length || length >= LINK_CAPACITY) return NULL;
    return length > 6 && buffer[5] == ':' ? buffer + 4 : buffer;
}

int wmain(int argc, WCHAR **argv)
{
    WCHAR link_name[LINK_CAPACITY], target[LINK_CAPACITY] = {0}, cwd[LINK_CAPACITY] = {0};
    WCHAR arguments[LINK_CAPACITY] = {0};
    if (argc != 2) return 2;
    const WCHAR *path = link_path(argv[1], link_name);
    if (!path) {
        fprintf(stderr, "[WINE:LINK] unable to open shortcut, error=%lu\n", GetLastError());
        return 2;
    }
    HRESULT hr = CoInitialize(NULL);
    if (FAILED(hr)) return 2;
    IShellLinkW *link = NULL;
    IPersistFile *persist = NULL;
    hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
            &IID_IShellLinkW, (void **)&link);
    if (SUCCEEDED(hr)) hr = IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&persist);
    if (SUCCEEDED(hr)) hr = IPersistFile_Load(persist, path, STGM_READ);
    if (SUCCEEDED(hr)) hr = IShellLinkW_GetPath(link, target, LINK_CAPACITY, NULL, 0);
    if (hr == S_FALSE || (SUCCEEDED(hr) && !target[0])) {
        hr = IShellLinkW_Resolve(link, NULL, SLR_NO_UI | SLR_NOUPDATE);
        if (SUCCEEDED(hr)) hr = IShellLinkW_GetPath(link, target, LINK_CAPACITY, NULL, 0);
    }
    if (SUCCEEDED(hr)) hr = IShellLinkW_GetWorkingDirectory(link, cwd, LINK_CAPACITY);
    if (SUCCEEDED(hr)) hr = IShellLinkW_GetArguments(link, arguments, LINK_CAPACITY);
    int show = SW_SHOWNORMAL;
    if (link) {
        IShellLinkW_GetShowCmd(link, &show);
        IShellLinkW_Release(link);
    }
    if (persist) IPersistFile_Release(persist);
    if (FAILED(hr) || !target[0]) {
        fprintf(stderr, "[WINE:LINK] unable to resolve shortcut, hr=%08lx\n", hr);
        CoUninitialize();
        return 2;
    }
    SHELLEXECUTEINFOW execute = {.cbSize = sizeof(execute),
        .fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC,
        .lpFile = target, .lpParameters = arguments, .lpDirectory = cwd[0] ? cwd : NULL,
        .nShow = show};
    if (!ShellExecuteExW(&execute)) {
        fprintf(stderr, "[WINE:LINK] target launch failed, error=%lu\n", GetLastError());
        CoUninitialize();
        return 2;
    }
    DWORD code = 0;
    if (execute.hProcess) {
        if (WaitForSingleObject(execute.hProcess, INFINITE) != WAIT_OBJECT_0 ||
            !GetExitCodeProcess(execute.hProcess, &code))
            code = 2;
        CloseHandle(execute.hProcess);
    }
    CoUninitialize();
    return code;
}
