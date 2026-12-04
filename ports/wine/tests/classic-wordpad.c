/* Exercise the bundled WordPad with an RTF document in the disposable prefix. */
#include <windows.h>
#include <richedit.h>
#include <stdio.h>
#include <string.h>

enum { WORDPAD_SAVE = 1002 }; /* Wine 11 programs/wordpad/wordpad.h */

typedef struct {
    PROCESS_INFORMATION process;
    HWND window;
    HWND editor;
} WordPad;

static BOOL CALLBACK find_wordpad(HWND window, LPARAM data) {
    WordPad *app = (WordPad *)data;
    DWORD pid;
    char class_name[32];
    GetWindowThreadProcessId(window, &pid);
    if (pid != app->process.dwProcessId) return TRUE;
    if (!GetClassNameA(window, class_name, sizeof(class_name)) ||
            lstrcmpiA(class_name, "WORDPADTOP")) return TRUE;
    HWND editor = FindWindowExA(window, NULL, "RichEdit20W", NULL);
    if (!editor) return TRUE;
    app->window = window;
    app->editor = editor;
    return FALSE;
}

static BOOL message(HWND window, UINT id, WPARAM wparam, LPARAM lparam) {
    DWORD_PTR result;
    return SendMessageTimeoutA(window, id, wparam, lparam,
                               SMTO_ABORTIFHUNG, 5000, &result) != 0;
}

static BOOL open_document(WordPad *app, const char *path, const char *needle) {
    const char *executable = "C:\\Program Files\\Windows NT\\Accessories\\wordpad.exe";
    STARTUPINFOA startup = {0};
    char command[2 * MAX_PATH];
    char text[256];
    startup.cb = sizeof(startup);
    int length = snprintf(command, sizeof(command), "\"%s\" \"%s\"", executable, path);
    if (length < 0 || (size_t)length >= sizeof(command)) return FALSE;
    if (!CreateProcessA(executable, command, NULL, NULL, FALSE, 0, NULL, NULL,
                        &startup, &app->process)) return FALSE;
    DWORD started = GetTickCount();
    while (GetTickCount() - started < 30000) {
        if (WaitForSingleObject(app->process.hProcess, 100) == WAIT_OBJECT_0) return FALSE;
        if (!app->editor) EnumWindows(find_wordpad, (LPARAM)app);
        if (app->editor) {
            text[0] = 0;
            if (message(app->editor, WM_GETTEXT, sizeof(text), (LPARAM)text) && strstr(text, needle))
                return TRUE;
        }
    }
    return FALSE;
}

static BOOL close_document(WordPad *app) {
    if (!app->process.hProcess) return FALSE;
    BOOL clean = FALSE;
    if (app->window && PostMessageA(app->window, WM_CLOSE, 0, 0) &&
            WaitForSingleObject(app->process.hProcess, 5000) == WAIT_OBJECT_0) {
        DWORD code;
        clean = GetExitCodeProcess(app->process.hProcess, &code) && code == 0;
    }
    if (!clean && WaitForSingleObject(app->process.hProcess, 0) == WAIT_TIMEOUT) {
        TerminateProcess(app->process.hProcess, 1);
        WaitForSingleObject(app->process.hProcess, 5000);
    }
    CloseHandle(app->process.hThread);
    CloseHandle(app->process.hProcess);
    memset(app, 0, sizeof(*app));
    return clean;
}

static BOOL saved_rtf(const char *path) {
    char data[4096];
    DWORD got;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    BOOL read = ReadFile(file, data, sizeof(data) - 1, &got, NULL);
    CloseHandle(file);
    if (!read) return FALSE;
    data[got] = 0;
    const char *bold = data;
    while ((bold = strstr(bold, "\\b"))) {
        if (bold[2] && strchr(" \\{}\r\n", bold[2])) break;
        bold += 2;
    }
    BOOL is_rtf = !strncmp(data, "{\\rtf", 5);
    BOOL has_original = strstr(data, "Original") != NULL;
    BOOL has_edit = strstr(data, "Edited") != NULL;
    printf("[COMPAT:WORDPAD] saved bytes=%lu rtf=%d bold=%d original=%d edited=%d\n",
           got, is_rtf, bold != NULL, has_original, has_edit);
    return is_rtf && bold && has_original && has_edit;
}

int main(void) {
    const char rtf[] = "{\\rtf1\\ansi{\\fonttbl{\\f0 Times New Roman;}}\\f0\\b Original\\b0\\par Second}";
    WordPad app = {0};
    char directory[MAX_PATH], document[MAX_PATH], text[256] = {0};
    const char *stage = "temporary RTF";
    BOOL created = FALSE;
    int result = 1;
    setvbuf(stdout, NULL, _IONBF, 0);

    DWORD length = GetTempPathA(sizeof(directory), directory);
    if (!length || length >= sizeof(directory) || !GetTempFileNameA(directory, "BKP", 0, document))
        goto done;
    DeleteFileA(document);
    strcpy(document + strlen(document) - 4, ".rtf");
    HANDLE file = CreateFileA(document, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) goto done;
    created = TRUE;
    DWORD written;
    BOOL wrote = WriteFile(file, rtf, sizeof(rtf) - 1, &written, NULL);
    CloseHandle(file);
    if (!wrote || written != sizeof(rtf) - 1) goto done;
    stage = "open formatted RTF";
    if (!open_document(&app, document, "Second")) goto done;
    if (!message(app.editor, WM_GETTEXT, sizeof(text), (LPARAM)text) || !strstr(text, "Original")) goto done;
    stage = "append through RichEdit";
    length = strlen(text);
    if (!message(app.editor, EM_SETSEL, length, length)) goto done;
    for (const char *p = " Edited"; *p; ++p)
        if (!message(app.editor, WM_CHAR, *p, 1)) goto done;
    if (!message(app.editor, WM_GETTEXT, sizeof(text), (LPARAM)text) || !strstr(text, "Edited")) goto done;
    stage = "save formatted RTF";
    if (!message(app.window, WM_COMMAND, WORDPAD_SAVE, 0) || !saved_rtf(document)) goto done;
    stage = "close saved document";
    if (!close_document(&app)) goto done;
    stage = "reopen saved document";
    if (!open_document(&app, document, "Edited")) goto done;
    stage = "close reopened document";
    if (!close_document(&app)) goto done;
    puts("[COMPAT:WORDPAD] PASS open-edit-save-reopen-rtf-bold");
    result = 0;

 done:
    if (result) printf("[COMPAT:WORDPAD] FAIL %s error=%lu\n", stage, GetLastError());
    if (app.process.hProcess) close_document(&app);
    if (created) DeleteFileA(document);
    return result;
}
