#include <bleskernos_api.h>
#include <bleskernos_admin.h>
#include <bleskernos_vfs_provider.h>
void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;bool found=false,disabled=false;
    for(unsigned attempt=0;attempt<150 && !found;attempt++) {
        for(uint32_t i=0;i<bk_startup_count();i++) {
            bk_startup_info_t e;
            if(bk_startup_get(i,&e) && !bk_string_compare(e.path,BK_VFS_PROVIDER_PATH)) {
                found=true;disabled=e.service && !e.enabled && !e.pid && e.state==BK_SERVICE_STOPPED;break;
            }
        }
        if(!found)bk_sys_sleep_ms(100);
    }
    bk_console_printf("[VFSGATE] default=%s\n",found && disabled ? "PASS" : "FAIL");
}
