/* Disposable diagnostic fixture; never installed in the normal image. */
#define BK_API_IMPLEMENTATION
#include "../../../kernel/include/api.h"

#include "classic-sample.h"

#ifndef CLASSIC_BASELINE_TARGET
#define CLASSIC_BASELINE_TARGET "/SYSTEM/WINE/WINDOWS/SYSTEM32/NOTEPAD.EXE"
#endif

void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_sys_sleep_ms(10000);
    classic_sample("baseline");
    bool launched=bk_app_launch("/WINEGATE/bin/wine-launch.ELF",
        CLASSIC_BASELINE_TARGET);
    kprintf("[CLASSIC] launch=%u\n",launched);
    for(unsigned i=0;i<12;i++) {
        bk_sys_sleep_ms(5000);
        char stage[24];snprintf(stage,sizeof(stage),"after-%us",(i+1)*5);
        classic_sample(stage);
    }
    kprintf("[CLASSIC] DONE observations-only\n");
}
