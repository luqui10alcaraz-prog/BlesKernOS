/* Win32 COM regression for the reduced Wine startup profiles. */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <stdio.h>

static HRESULT round_trip(const char *path, const WCHAR *filename)
{
    IShellLinkA *writer = NULL, *reader = NULL;
    IPersistFile *file = NULL;
    char actual[MAX_PATH] = {0}, arguments[64] = {0};
    const char expected_arguments[] = "classic profile fixture";
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IShellLinkA, (void **)&writer);
    if (FAILED(hr)) goto done;
    hr = IShellLinkA_SetPath(writer, path);
    if (FAILED(hr)) goto done;
    hr = IShellLinkA_SetArguments(writer, expected_arguments);
    if (FAILED(hr)) goto done;
    hr = IShellLinkA_QueryInterface(writer, &IID_IPersistFile, (void **)&file);
    if (FAILED(hr)) goto done;
    hr = IPersistFile_Save(file, filename, TRUE);
    if (FAILED(hr)) goto done;
    IPersistFile_Release(file);
    file = NULL;
    IShellLinkA_Release(writer);
    writer = NULL;

    hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IShellLinkA, (void **)&reader);
    if (FAILED(hr)) goto done;
    hr = IShellLinkA_QueryInterface(reader, &IID_IPersistFile, (void **)&file);
    if (FAILED(hr)) goto done;
    hr = IPersistFile_Load(file, filename, STGM_READ);
    if (FAILED(hr)) goto done;
    hr = IShellLinkA_GetPath(reader, actual, sizeof(actual), NULL, SLGP_RAWPATH);
    if (FAILED(hr)) goto done;
    hr = IShellLinkA_GetArguments(reader, arguments, sizeof(arguments));
    if (SUCCEEDED(hr) && (lstrcmpiA(actual, path) || lstrcmpA(arguments, expected_arguments)))
        hr = E_FAIL;

done:
    if (file) IPersistFile_Release(file);
    if (reader) IShellLinkA_Release(reader);
    if (writer) IShellLinkA_Release(writer);
    return hr;
}

int main(void)
{
    WCHAR temporary[MAX_PATH], filename[MAX_PATH];
    char target[MAX_PATH];
    const char suffix[] = "\\notepad.exe";
    UINT length = GetSystemDirectoryA(target, sizeof(target));
    HRESULT hr;

    if (!length || length + sizeof(suffix) > sizeof(target)) return 1;
    lstrcpyA(target + length, suffix);
    if (GetFileAttributesA(target) == INVALID_FILE_ATTRIBUTES) return 2;
    length = GetTempPathW(MAX_PATH, temporary);
    if (!length || length >= MAX_PATH) return 3;
    if (!GetTempFileNameW(temporary, L"bkc", 0, filename)) return 4;
    if (!DeleteFileW(filename)) return 5;
    lstrcpyW(filename + lstrlenW(filename) - 4, L".lnk");
    hr = OleInitialize(NULL);
    if (FAILED(hr)) return 6;
    hr = round_trip(target, filename);
    OleUninitialize();
    if (FAILED(hr))
    {
        printf("[CLASSIC:LINK] FAIL HRESULT=%08lx\n", (unsigned long)hr);
        DeleteFileW(filename);
        return 7;
    }
    if (!DeleteFileW(filename)) return 8;
    puts("[CLASSIC:LINK] PASS COM shortcut saved and reloaded");
    return 0;
}
