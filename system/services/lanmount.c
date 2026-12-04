/* BKFS provider for the VFS broker. Disabled until explicitly started. */
#include "lanmount_backend.h"
#include <bleskernos_admin.h>

typedef struct { vfs_remote_message_t request;bk_lan_files_client_t client; } worker_t;
static void run_worker(void *unused) {
    (void)unused;worker_t *w=bk_sys_alloc(sizeof(*w));if(!w)return;
    while(!bk_proc_exit_requested()) {
        if(!bk_vfs_provider_take(&w->request)) {
            bk_vfs_provider_wait(25);
            /* An authorization loss makes wait return immediately. */
            bk_sys_sleep_ms(10);continue;
        }
        lanmount_execute(&w->request,&w->client);
        (void)bk_vfs_provider_reply(&w->request);
    }
    bk_sys_free(w);
}
void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;bool registered=false;
    while(!bk_proc_exit_requested() && !registered) {
        registered=bk_vfs_provider_register();
        if(!registered)bk_sys_sleep_ms(100);
    }
    if(!registered)return;
    for(uint32_t i=0;i<bk_startup_count();i++) {
        bk_startup_info_t e;
        if(bk_startup_get(i,&e) && e.pid==bk_sys_getpid() && e.service) {
            (void)bk_service_ready(e.id);break;
        }
    }
    (void)bk_proc_spawn_thread("lanmount-worker",run_worker,0);
    run_worker(0);
    bk_vfs_provider_unregister();
}
