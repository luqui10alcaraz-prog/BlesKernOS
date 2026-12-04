#include "kernel/include/api.h"
#include "sdk/include/bleskernos_lan.h"

void bleskernos_program_main(gui_desktop_t *desktop UNUSED) {
    net_info_t info={0}; uint32_t start=bk_sys_uptime_ms();
    while ((uint32_t)(bk_sys_uptime_ms()-start)<90000U) {
        if (bk_net_get_info(&info) && info.configured && info.address[0]==10 && info.address[1]==9) break;
        bk_sys_sleep_ms(250);
    }
    if (!info.configured || info.address[0]!=10 || info.address[1]!=9) {
        kprintf("[LANHIDDEN] FAIL no network\n"); return;
    }
    bk_sys_sleep_ms(40000);
    void *raw=NULL;uint32_t size=0;bool ok=false;uint32_t count=999;
    if (bk_file_read_all(BK_LAN_SNAPSHOT_PATH,&raw,&size) && raw) {
        if (size==sizeof(bk_lan_snapshot_t)) {
            bk_lan_snapshot_t *snapshot=raw;
            if (snapshot->version==BK_LAN_SNAPSHOT_VERSION && snapshot->count<=BK_LAN_PEERS_MAX) {
                count=snapshot->count;
                if (info.address[3]==10)
                    ok=count==1 && snapshot->peers[0].ip[3]==11 &&
                        !bk_runtime_strcmp(snapshot->peers[0].name,"NODE-1");
                else ok=count==0;
            }
        }
        bk_sys_free(raw);
    }
    kprintf("[LANHIDDEN] node=%u count=%u %s\n",info.address[3],count,ok ? "PASS" : "FAIL");
}
