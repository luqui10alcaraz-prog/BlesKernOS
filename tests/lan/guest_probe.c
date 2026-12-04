#include "kernel/include/api.h"
#include "sdk/include/bleskernos_lan.h"
extern bool lan_client_example(bk_lan_snapshot_t *, const uint8_t [4]);

static bool find_service(bk_startup_info_t *entry) {
    for (uint32_t i=0;i<bk_startup_count();i++)
        if (bk_startup_get(i,entry) && !bk_runtime_strcmp(entry->path,"/SYSTEM/SERVICES/LAND.BEX")) return true;
    return false;
}
static bool find_peer(const uint8_t other[4]) {
    void *raw=NULL; uint32_t size=0; bool found=false;
    if (bk_file_read_all(BK_LAN_SNAPSHOT_PATH,&raw,&size) && raw) {
        if (size==sizeof(bk_lan_snapshot_t)) {
            bk_lan_snapshot_t *s=raw;
            if (s->version==BK_LAN_SNAPSHOT_VERSION && s->size==size && s->count<=BK_LAN_PEERS_MAX)
                for (uint32_t i=0;i<s->count;i++)
                    if (s->peers[i].ip[0]==other[0] && s->peers[i].ip[1]==other[1] &&
                        s->peers[i].ip[2]==other[2] && s->peers[i].ip[3]==other[3] &&
                        !bk_runtime_strcmp(s->peers[i].group,"LAN-TEST") &&
                        !bk_runtime_strcmp(s->peers[i].name,other[3]==10 ? "NODE-0" : "NODE-1")) found=true;
        }
        bk_sys_free(raw);
    }
    return found;
}
static bool wait_service(uint32_t state, uint32_t timeout) {
    uint32_t start=bk_sys_uptime_ms(); bk_startup_info_t entry;
    while ((uint32_t)(bk_sys_uptime_ms()-start)<timeout) {
        if (find_service(&entry) && entry.state==state) return true;
        bk_sys_sleep_ms(100);
    }
    return false;
}
static bool service_usage(uint32_t pid,uint32_t *memory,uint32_t *ticks) {
    for (uint32_t i=0;i<bk_proc_count();i++) {
        bk_proc_info_t p;
        if (bk_proc_info(i,&p) && p.process_id==pid) {
            *memory=p.memory_bytes; *ticks=p.cpu_ticks; return true;
        }
    }
    return false;
}
void bleskernos_program_main(gui_desktop_t *desktop UNUSED) {
    net_info_t info; uint32_t start=bk_sys_uptime_ms();
    const char *argument=bk_proc_launch_arg();
    bool configured=false, found=false, ping=false;
    uint8_t other[4]={10,9,0,0};
    while ((uint32_t)(bk_sys_uptime_ms()-start)<90000U) {
        if (bk_net_get_info(&info) && info.configured && info.address[0]==10 && info.address[1]==9) { configured=true; break; }
        bk_sys_sleep_ms(250);
    }
    if (!configured) { kprintf("[LANPROBE] FAIL static configuration\n"); return; }
    uint8_t secondary[4]={0};
    bool secondary_ok=bk_net_get_secondary_dns(secondary) && secondary[0]==10 &&
                      secondary[1]==9 && secondary[2]==0 && secondary[3]==2;
    kprintf("[LANPROBE] dns2=%u %s\n",secondary_ok,secondary_ok ? "PASS" : "FAIL");
    if (!secondary_ok) return;
    if (argument && (!bk_runtime_strcmp(argument,"--dhcp") || !bk_runtime_strcmp(argument,"--malformed"))) {
        uint8_t resolved[4]={0};
        bool fallback=bk_net_resolve("lan-test.invalid",resolved,8000) &&
                      resolved[0]==10 && resolved[1]==9 && resolved[2]==0 && resolved[3]==99;
        kprintf("[LANPROBE] dns-fallback=%u %s\n",fallback,fallback ? "PASS" : "FAIL");
        if (!fallback) return;
    }
    other[3]=info.address[3]==10 ? 11 : 10;
    uint32_t rtt;
    for (uint32_t i=0;i<30 && !ping;i++) { ping=bk_net_ping(other,1000,&rtt); if (!ping) bk_sys_sleep_ms(500); }
    kprintf("[LANPROBE] static=%u.%u.%u.%u ping=%u\n",info.address[0],info.address[1],info.address[2],info.address[3],ping);
    start=bk_sys_uptime_ms();
    while ((uint32_t)(bk_sys_uptime_ms()-start)<90000U && !found) {
        found=find_peer(other);
        if (!found) bk_sys_sleep_ms(500);
    }
    kprintf("[LANPROBE] discovery=%u ping=%u\n",found,ping);
    if (!found || !ping) { kprintf("[LANPROBE] FAIL discovery or ICMP\n"); return; }
    bk_lan_snapshot_t *snapshot=bk_sys_alloc(sizeof(*snapshot));
    bool sdk_ok=snapshot && lan_client_example(snapshot,other) && snapshot->count==1;
    if (snapshot) bk_sys_free(snapshot);
    kprintf("[LANPROBE] sdk=%u %s\n",sdk_ok,sdk_ok ? "PASS" : "FAIL");
    if (!sdk_ok) return;
    uint8_t any[4]={0},source[4],buf[16]; uint16_t port;
    int listener=-1;
    if (info.address[3]==10) {
        listener=bk_net_socket_open(BK_NET_SOCKET_TCP);
        if (listener<0 || !bk_net_socket_bind(listener,any,37302) || !bk_net_socket_listen(listener,1)) {
            kprintf("[LANPROBE] FAIL TCP listen\n");
            if (listener>=0) bk_net_socket_close(listener);
            return;
        }
    }
    int udp=bk_net_socket_open(BK_NET_SOCKET_UDP); bool udp_ok=false;
    if (udp>=0 && bk_net_socket_bind(udp,any,37301)) {
        for (uint32_t i=0;i<20;i++) {
            (void)bk_net_socket_sendto(udp,other,37301,"LAN",3,1000);
            int32_t n=bk_net_socket_receivefrom(udp,source,&port,buf,sizeof(buf),1000);
            if (n==3 && port==37301 && source[3]==other[3] &&
                buf[0]=='L' && buf[1]=='A' && buf[2]=='N') udp_ok=true;
            if (udp_ok && i>=5) break;
        }
    }
    if (udp>=0) bk_net_socket_close(udp);
    bool tcp_ok=false; int tcp=-1; int stage=0;
    if (info.address[3]==10) {
        if (listener>=0) {
            tcp=bk_net_socket_accept(listener,source,&port,60000);
            if (tcp>=0) {
                stage=1;
                if (bk_net_socket_receive(tcp,buf,sizeof(buf),10000)==3 &&
                    buf[0]=='T' && buf[1]=='C' && buf[2]=='P') {
                    stage=2; tcp_ok=bk_net_socket_send(tcp,"ACK",3,10000)==3;
                }
            }
        }
        if (tcp>=0) bk_net_socket_close(tcp);
        if (listener>=0) bk_net_socket_close(listener);
    } else {
        for (uint32_t i=0;i<12 && !tcp_ok;i++) {
            tcp=bk_net_socket_open(BK_NET_SOCKET_TCP);
            if (tcp>=0 && bk_net_socket_connect(tcp,other,37302,2000)) {
                stage=1;
                if (bk_net_socket_send(tcp,"TCP",3,10000)==3) {
                    stage=2;
                    if (bk_net_socket_receive(tcp,buf,sizeof(buf),10000)==3 &&
                        buf[0]=='A' && buf[1]=='C' && buf[2]=='K') tcp_ok=true;
                }
            }
            if (tcp>=0) bk_net_socket_close(tcp);
            if (!tcp_ok) bk_sys_sleep_ms(500);
        }
    }
    kprintf("[LANPROBE] tcp_stage=%u\n",stage);
    kprintf("[LANPROBE] udp=%u tcp=%u %s\n",udp_ok,tcp_ok,udp_ok && tcp_ok ? "PASS" : "FAIL");
    if (!udp_ok || !tcp_ok) return;
    bk_startup_info_t service; bool life=wait_service(BK_SERVICE_RUNNING,30000);
    if (life && find_service(&service)) {
        uint32_t memory=0,before=0,after=0,measurement=bk_sys_uptime_ms();
        if (service_usage(service.pid,&memory,&before)) {
            bk_sys_sleep_ms(5000);
            if (service_usage(service.pid,&memory,&after))
                kprintf("[LANPROBE] service_memory_bytes=%u cpu_ticks_delta=%u elapsed_ms=%u tick_hz=%u\n",
                        memory,after-before,bk_sys_uptime_ms()-measurement,bk_sys_tick_frequency());
        }
        if (info.address[3]==10) {
            life=bk_service_control(service.id,BK_SERVICE_STOP) && wait_service(BK_SERVICE_STOPPED,30000);
            if (life) {
                vfs_dir_entry_t file;
                life=!bk_file_stat(BK_LAN_SNAPSHOT_PATH,&file) &&
                     bk_service_control(service.id,BK_SERVICE_START) && wait_service(BK_SERVICE_RUNNING,30000);
            }
            start=bk_sys_uptime_ms();
            while (life && (uint32_t)(bk_sys_uptime_ms()-start)<45000U && !find_peer(other)) bk_sys_sleep_ms(500);
            life=life && find_peer(other);
        }
    }
    kprintf("[LANPROBE] lifecycle=%u node=%u %s\n",life,info.address[3],life ? "PASS" : "FAIL");
    if (life && argument && !bk_runtime_strcmp(argument,"--malformed")) {
        net_info_t before,after; bk_net_get_info(&before);
        kprintf("[LANPROBE] ready-for-malformed\n");
        bk_sys_sleep_ms(20000);
        void *raw=NULL;uint32_t size=0;bool clean=false;
        bk_net_get_info(&after);
        if (bk_file_read_all(BK_LAN_SNAPSHOT_PATH,&raw,&size) && raw) {
            if (size==sizeof(bk_lan_snapshot_t)) {
                bk_lan_snapshot_t *snapshot=raw;
                clean=snapshot->version==BK_LAN_SNAPSHOT_VERSION && snapshot->count==1 &&
                      find_peer(other) && after.rx_packets>before.rx_packets && wait_service(BK_SERVICE_RUNNING,1000);
            }
            bk_sys_free(raw);
        }
        kprintf("[LANPROBE] malformed=%u %s\n",clean,clean ? "PASS" : "FAIL");
    }
    if (life && info.address[3]==11 && argument && !bk_runtime_strcmp(argument,"--disconnect")) {
        start=bk_sys_uptime_ms();
        while ((uint32_t)(bk_sys_uptime_ms()-start)<150000U && find_peer(other)) bk_sys_sleep_ms(500);
        bool expired=!find_peer(other);
        kprintf("[LANPROBE] expiry=%u %s\n",expired,expired ? "PASS" : "FAIL");
        start=bk_sys_uptime_ms();
        while (expired && (uint32_t)(bk_sys_uptime_ms()-start)<60000U && !find_peer(other)) bk_sys_sleep_ms(500);
        bool recovered=expired && find_peer(other);
        kprintf("[LANPROBE] recovery=%u %s\n",recovered,recovered ? "PASS" : "FAIL");
    }
}
