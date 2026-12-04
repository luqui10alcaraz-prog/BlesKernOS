#include "../../kernel/include/api.h"

void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_sys_sleep_ms(3000U);
    kprintf("[POWEROFFTEST] requesting shutdown through Ring 3 API\n");
    bk_sys_shutdown();
    kprintf("[POWEROFFTEST] FAIL shutdown API returned\n");
}
