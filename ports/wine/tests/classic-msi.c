/* Exercise installation and removal of a real MSI inside a disposable prefix. */
#include <windows.h>
#include <msi.h>
#include <stdio.h>
#include <string.h>

static const char product[] = "{4325042B-AD77-4E6F-A6D3-614477F14C6F}";
static const char marker_key[] = "Software\\BlesKernOS\\ClassicMsiProbe";

static LONG read_marker(char *value, DWORD *type, DWORD *size)
{
    HKEY key;
    LONG result = RegOpenKeyExA(HKEY_CURRENT_USER, marker_key, 0, KEY_QUERY_VALUE, &key);
    if (result == ERROR_SUCCESS)
    {
        result = RegQueryValueExA(key, "Marker", NULL, type, (BYTE *)value, size);
        RegCloseKey(key);
    }
    return result;
}

int main(void)
{
    char value[32];
    DWORD size = sizeof(value), type = 0;
    LONG marker = read_marker(value, &type, &size);
    if (marker != ERROR_FILE_NOT_FOUND || MsiQueryProductStateA(product) != INSTALLSTATE_UNKNOWN)
    {
        printf("[CLASSIC:MSI] FAIL dirty prefix marker=%ld\n", marker);
        return 1;
    }

    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    UINT install = MsiInstallProductA("Z:\\SYSTEM\\TEST\\CLASSIC.MSI", "");
    size = sizeof(value);
    marker = read_marker(value, &type, &size);
    INSTALLSTATE installed = MsiQueryProductStateA(product);
    printf("[CLASSIC:MSI] install=%u marker=%ld state=%d\n", install, marker, installed);
    BOOL marker_written = marker == ERROR_SUCCESS && type == REG_SZ &&
        size == sizeof("installed") && !memcmp(value, "installed", size);
    if (install != ERROR_SUCCESS) return 2;

    UINT remove = MsiConfigureProductA(product, INSTALLLEVEL_DEFAULT, INSTALLSTATE_ABSENT);
    size = sizeof(value);
    marker = read_marker(value, &type, &size);
    INSTALLSTATE removed = MsiQueryProductStateA(product);
    printf("[CLASSIC:MSI] remove=%u marker=%ld state=%d\n", remove, marker, removed);
    if (!marker_written || installed != INSTALLSTATE_DEFAULT) return 3;
    if (remove != ERROR_SUCCESS || marker != ERROR_FILE_NOT_FOUND ||
        removed != INSTALLSTATE_UNKNOWN) return 4;
    puts("[CLASSIC:MSI] PASS install, registry and uninstall");
    return 0;
}
