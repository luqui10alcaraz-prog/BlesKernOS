#include "../../kernel/include/api.h"

/* Headless profiling helper used only in disposable benchmark images. */
void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_perf_set_enabled(true);
    kprintf("[DESKTOP:PROBE] enabled\n");
    for(uint32_t i=0;i<120U && !bk_proc_exit_requested();i++) {
        bk_sys_sleep_ms(2000U);
        bk_perf_snapshot_t s;
        if(bk_perf_snapshot(&s,false))
            kprintf("[DESKTOP:PROBE] frames=%u gpu=%u full=%u frame_us=%u frame_max_us=%u compose_us=%u present_us=%u gpu_us=%u gfx=%s size=%ux%u\n",
                s.gui_frames,s.gui_gpu_frames,s.gui_full_frames,s.frame_average_us,
                s.frame_max_us,s.compose_average_us,s.present_average_us,s.gpu_average_us,
                s.gfx_driver,s.gfx_width,s.gfx_height);
    }
}
