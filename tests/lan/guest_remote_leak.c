#include <bleskernos_api.h>
/* Intentionally exit with a native remote descriptor still open. */
void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;
    int fd=bk_file_open("/NET0/hello.txt",BK_FILE_READ_ONLY);
    if(fd<0) {
        bk_console_printf("[LANLEAK] open=FAIL\n");
        bk_proc_exit_status(1);return;
    }
    bk_console_printf("[LANLEAK] open=PASS\n");
    /* The reaper must release this process's reference. */
}
