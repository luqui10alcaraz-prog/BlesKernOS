#include "../../kernel/include/api.h"
#include "../../kernel/include/memory.h"

void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_sys_sleep_ms(8000U);
    bk_perf_set_enabled(true);
    kprintf("[READALLTEST] requesting file\n");
    void *data = NULL;
    uint32_t size = 0U;
    bool ok = bk_file_read_all("/TEMP/READSTALL.DAT", &data, &size);
    if (!data || size != 82317U) ok = false;
    if (ok) {
        for (uint32_t i = 0U; i < size; ++i)
            if (((uint8_t *)data)[i] != (uint8_t)(i * 17U + 3U)) ok = false;
    }
    kfree(data);
    kprintf("[READALLTEST] DONE result=%s bytes=%u\n", ok ? "PASS" : "FAIL", size);
    while (!bk_proc_exit_requested()) bk_sys_sleep_ms(100U);
}
