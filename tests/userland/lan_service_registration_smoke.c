#include <bleskernos_api.h>
#include <bleskernos_admin.h>

void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;bool found=false,disabled=false;
    for(uint32_t i=0;i<bk_startup_count();i++) {
        bk_startup_info_t entry;
        if(bk_startup_get(i,&entry) && !bk_string_compare(entry.path,"/SYSTEM/SERVICES/LANFILES.BEX")) {
            found=true;disabled=!entry.enabled && !entry.pid && entry.state==BK_SERVICE_STOPPED;break;
        }
    }
    bk_console_printf("[DRIVERTEST] files-service-default=%s\n",found && disabled ? "PASS" : "FAIL");
    bk_console_printf("[DRIVERTEST] DONE result=%s\n",found && disabled ? "PASS" : "FAIL");
}
