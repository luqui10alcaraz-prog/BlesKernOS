#include "../../kernel/include/api.h"
void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_sys_sleep_ms(3000U);
    bk_shell_execute_line("gfxdiag info");
    bk_shell_execute_line("gfxdiag bench");
    kprintf("[GFXBENCHTEST] DONE result=PASS\n");
    /* The host runner additionally requires the benchmark's resolved sample,
     * linked diagnostic output and explicit GPU PASS or unavailable SKIP. */
}
