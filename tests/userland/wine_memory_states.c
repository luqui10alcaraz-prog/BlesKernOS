/* Autostart fixture for the isolated host-side memory audit. */
#define BK_API_IMPLEMENTATION
#include "kernel/include/api.h"

#ifndef AUDIT_TARGET
#error AUDIT_TARGET must be specified
#endif

void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_sys_sleep_ms(45000);
    kprintf("[MEM2] launching target\n");
    bool accepted = bk_app_launch("/WINEGATE/bin/wine-launch.ELF", AUDIT_TARGET);
    kprintf("[MEM2] launch accepted=%u\n", accepted);
}
