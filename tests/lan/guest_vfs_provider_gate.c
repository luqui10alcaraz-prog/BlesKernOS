#include <bleskernos_api.h>
#include <bleskernos_admin.h>
#include <bleskernos_vfs_provider.h>

void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;
#ifdef PROVIDER_SERVICE
    bool registered=false;
    for(unsigned i=0;i<150 && !bk_proc_exit_requested();i++) {
        if(bk_vfs_provider_register()){registered=true;break;}
        bk_sys_sleep_ms(100);
    }
    if(registered)for(uint32_t i=0;i<bk_startup_count();i++) {
        bk_startup_info_t e;
        if(bk_startup_get(i,&e) && e.pid==bk_sys_getpid() &&
           !bk_string_compare(e.path,BK_VFS_PROVIDER_PATH)) {bk_service_ready(e.id);break;}
    }
    bool bad_pointer=registered && !bk_vfs_provider_reply((const vfs_remote_message_t *)1U);
    bk_console_printf("[VFSGATE] provider=%s\n",registered && bad_pointer ? "PASS" : "FAIL");
    while(registered && !bk_proc_exit_requested())bk_sys_sleep_ms(100);
    if(registered)bk_vfs_provider_unregister();
#else
    bool rejected=!bk_vfs_provider_register();
    bool ready=false;
    for(unsigned attempt=0;attempt<150 && !ready;attempt++) {
        for(uint32_t i=0;i<bk_startup_count();i++) {
            bk_startup_info_t e;
            if(bk_startup_get(i,&e) && e.state==BK_SERVICE_RUNNING &&
               !bk_string_compare(e.path,BK_VFS_PROVIDER_PATH))ready=true;
        }
        if(!ready)bk_sys_sleep_ms(100);
    }
    bool rejected_active=!bk_vfs_provider_register();
    bk_console_printf("[VFSGATE] application=%s\n",rejected && ready && rejected_active ? "PASS" : "FAIL");
    if(!rejected || !rejected_active)bk_vfs_provider_unregister();
#endif
}
