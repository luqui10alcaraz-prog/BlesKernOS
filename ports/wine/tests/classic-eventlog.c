/* Probe legacy event calls and explicit SCM startup in a disposable prefix.
 * i686-w64-mingw32-gcc -Os -fno-builtin -nostdlib -Wl,-e,_eventlog_main@0
 *   classic-eventlog.c -o eventlog.exe -lkernel32 -ladvapi32 */
#include <windows.h>

static void log_text(const char *message)
{
    DWORD length = 0, written;
    while (message[length]) ++length;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), message, length, &written, NULL);
}

static void require(BOOL condition, const char *failure)
{
    if (condition) return;
    log_text(failure);
    ExitProcess(1);
}

static void log_start_error(DWORD error)
{
    char digits[11];
    char *start = digits + sizeof(digits) - 1;
    *start = '\0';
    do
    {
        *--start = '0' + error % 10;
        error /= 10;
    } while (error);
    log_text("[EVENTLOG] FAIL explicit StartServiceA error=");
    log_text(start);
    log_text("\r\n");
}

static void start_eventlog(SC_HANDLE service)
{
    BOOL reported_lock = FALSE;
    unsigned retries;
    for (retries = 0;; ++retries)
    {
        DWORD error;
        if (StartServiceA(service, 0, NULL)) break;
        error = GetLastError();
        if (error == ERROR_SERVICE_ALREADY_RUNNING) break;
        if (error != ERROR_SERVICE_DATABASE_LOCKED || retries == 120)
        {
            log_start_error(error);
            ExitProcess(1);
        }
        if (!reported_lock)
        {
            log_text("[EVENTLOG] SCM locked (1055); retrying explicit start\r\n");
            reported_lock = TRUE;
        }
        Sleep(500);
    }
    if (reported_lock) log_text("[EVENTLOG] SCM accepted start after lock\r\n");
}

static void wait_for_state(SC_HANDLE service, DWORD state, const char *failure)
{
    SERVICE_STATUS status;
    unsigned retries;
    for (retries = 0; retries < 200; ++retries)
    {
        require(QueryServiceStatus(service, &status), "[EVENTLOG] FAIL query transition\r\n");
        if (status.dwCurrentState == state) return;
        Sleep(100);
    }
    require(FALSE, failure);
}

void __stdcall eventlog_main(void)
{
    SC_HANDLE manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE service;
    SERVICE_STATUS status;
    const char *message = "BlesKernOS legacy event compatibility probe";
    HANDLE log, source;

    require(manager != NULL, "[EVENTLOG] FAIL open SCM\r\n");
    service = OpenServiceA(manager, "EventLog", SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP);
    require(service != NULL, "[EVENTLOG] FAIL open EventLog\r\n");
    require(QueryServiceStatus(service, &status), "[EVENTLOG] FAIL query initial status\r\n");
    if (status.dwCurrentState == SERVICE_STOPPED)
        log_text("[EVENTLOG] initially stopped\r\n");
    else if (status.dwCurrentState == SERVICE_RUNNING)
        log_text("[EVENTLOG] initially running\r\n");

    log = OpenEventLogA(NULL, "Application");
    require(log != NULL, "[EVENTLOG] FAIL OpenEventLogA\r\n");
    source = RegisterEventSourceA(NULL, "BlesKernOS probe");
    require(source != NULL, "[EVENTLOG] FAIL RegisterEventSourceA\r\n");
    require(ReportEventA(source, EVENTLOG_INFORMATION_TYPE, 0, 1, NULL, 1, 0, &message, NULL),
            "[EVENTLOG] FAIL ReportEventA\r\n");
    require(DeregisterEventSource(source) && CloseEventLog(log), "[EVENTLOG] FAIL close event handles\r\n");
    log_text("[EVENTLOG] PASS legacy event calls\r\n");

    if (status.dwCurrentState == SERVICE_STOPPED) start_eventlog(service);
    wait_for_state(service, SERVICE_RUNNING, "[EVENTLOG] FAIL service did not reach running\r\n");
    log_text("[EVENTLOG] PASS service running\r\n");
    require(ControlService(service, SERVICE_CONTROL_STOP, &status), "[EVENTLOG] FAIL stop request\r\n");
    wait_for_state(service, SERVICE_STOPPED, "[EVENTLOG] FAIL service did not stop\r\n");
    log_text("[EVENTLOG] PASS service stopped\r\n");
    start_eventlog(service);
    wait_for_state(service, SERVICE_RUNNING, "[EVENTLOG] FAIL service did not restart\r\n");
    log_text("[EVENTLOG] PASS service restarted\r\n");
    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    ExitProcess(0);
}
