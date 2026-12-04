#define BK_API_IMPLEMENTATION
#include "../../kernel/include/api.h"

void bleskernos_program_main(gui_desktop_t *desktop) {
    (void)desktop;
    bk_sys_sleep_ms(10000);
#ifdef WINE_AUDIO_QUALITY
    bool launched = bk_app_launch("/WINEGATE/bin/wine-launch.ELF", "/SYSTEM/TEST/CLASSICWIN.EXE");
#else
    bool launched = bk_app_launch("/SYSTEM/TEST/NATIVEPCM.ELF", "");
#endif
    if (!launched) kprintf("[AUDIO] FAIL quality launcher\n");
}
