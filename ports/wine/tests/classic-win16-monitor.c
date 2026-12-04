/* Verify side effects independently of the exit status returned by WineVDM. */
#include <stdint.h>
#include "../../../sdk/include/bleskernos_api.h"

static bool contains(const void *data, uint32_t size, const char *text, uint32_t length)
{
    const char *bytes = data;
    if (length > size) return false;
    for (uint32_t offset = 0; offset <= size - length; ++offset)
        if (!bk_runtime_memcmp(bytes + offset, text, length)) return true;
    return false;
}

void bleskernos_program_main(bk_gui_desktop_t *desktop)
{
    static const char path[] = "/SYSTEM/WINE/BK16TEST.INI";
    static const char marker[] = "Marker=classic-setup";
    static const char result[] = "Painted=yes";
    bk_file_entry_t entry;
    (void)desktop;
    bk_sys_sleep_ms(10000);
    if (bk_file_stat(path, &entry))
    {
        kprintf("[CLASSIC:NE] FAIL dirty prefix\n");
        return;
    }
    if (!bk_app_launch("/WINEGATE/bin/wine-launch.ELF", "/SYSTEM/TEST/CLASSICWIN.EXE"))
    {
        kprintf("[CLASSIC:NE] FAIL launcher rejected target\n");
        return;
    }
    for (unsigned attempt = 0; attempt < 90; ++attempt)
    {
        bk_sys_sleep_ms(1000);
        void *data = NULL;
        uint32_t size = 0;
        if (!bk_file_read_all(path, &data, &size)) continue;
        bool passed = contains(data, size, marker, sizeof(marker) - 1) &&
            contains(data, size, result, sizeof(result) - 1);
        bk_sys_free(data);
        if (passed)
        {
            kprintf("[CLASSIC:NE] PASS INI, USER and GDI\n");
            return;
        }
    }
    kprintf("[CLASSIC:NE] FAIL expected Win16 output is absent\n");
}
