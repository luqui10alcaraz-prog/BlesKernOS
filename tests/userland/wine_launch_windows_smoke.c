/* Exercise classic EXEs from a single Wine session, including a reply from
 * each window's message loop and a clean close. */
#include <windows.h>
#include <stdio.h>

struct launch {
    DWORD pid;
    HWND window;
};

static BOOL CALLBACK find_visible_window(HWND window, LPARAM opaque)
{
    struct launch *launch = (struct launch *)opaque;
    DWORD pid;
    GetWindowThreadProcessId(window, &pid);
    if (pid != launch->pid || !IsWindowVisible(window) || GetWindow(window, GW_OWNER))
        return TRUE;
    launch->window = window;
    return FALSE;
}

static BOOL smoke(const char *label, const char *path)
{
    STARTUPINFOA startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    if (!CreateProcessA(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) {
        printf("[COMPAT:LAUNCH] %s create error=%lu\n", label, GetLastError());
        return FALSE;
    }
    struct launch launch = {process.dwProcessId, NULL};
    DWORD start = GetTickCount();
    while (!launch.window && GetTickCount() - start < 18000) {
        EnumWindows(find_visible_window, (LPARAM)&launch);
        if (WaitForSingleObject(process.hProcess, 50) == WAIT_OBJECT_0) break;
    }
    DWORD_PTR reply;
    BOOL responsive = launch.window && SendMessageTimeoutA(launch.window, WM_NULL, 0, 0,
                                          SMTO_ABORTIFHUNG, 2000, &reply);
    BOOL closed = responsive && PostMessageA(launch.window, WM_CLOSE, 0, 0) &&
                  WaitForSingleObject(process.hProcess, 8000) == WAIT_OBJECT_0;
    DWORD code = STILL_ACTIVE;
    GetExitCodeProcess(process.hProcess, &code);
    printf("[COMPAT:LAUNCH] %s responsive=%d closed=%d exit=%lu\n", label, responsive, closed, code);
    fflush(stdout);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return closed && code == 0;
}

int main(void)
{
    BOOL notepad = smoke("Notepad", "C:\\windows\\system32\\notepad.exe");
    BOOL wordpad = smoke("WordPad", "C:\\Program Files\\Windows NT\\Accessories\\wordpad.exe");
    BOOL mine = smoke("WineMine", "C:\\windows\\system32\\winemine.exe");
    return notepad && wordpad && mine ? 0 : 1;
}
