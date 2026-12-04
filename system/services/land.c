/* BlesKernOS LAN discovery service. Resource sharing is not implemented. */
#include "kernel/include/api.h"
#include "sdk/include/bleskernos_lan.h"

#define LAN_CONFIG_RELOAD_MS 5000U
#define LAN_REPLY_LIMIT_MS 1000U
typedef struct {
    bk_lan_identity_t self;
    bk_lan_table_t table;
    bk_lan_snapshot_t snapshot;
    net_info_t net;
    bool visible;
    int socket;
    uint32_t last_announce, last_reply, last_config, last_request_check;
    uint32_t request_pid, request_nonce;
} lan_service_t;

static void copy_text(char *out, uint32_t capacity, const char *in, uint32_t length) {
    uint32_t n=length < capacity-1U ? length : capacity-1U;
    for (uint32_t i=0; i<n; i++) out[i]=in[i];
    out[n]=0;
}
static bool equal_bytes(const void *a, const void *b, uint32_t n) {
    const uint8_t *x=a, *y=b;
    for (uint32_t i=0; i<n; i++) if (x[i]!=y[i]) return false;
    return true;
}
static uint32_t announce_interval(const uint8_t mac[6]) {
    uint32_t mix=0;
    for (uint32_t i=0;i<6;i++) mix=(mix^mac[i])*16777619U;
    return BK_LAN_ANNOUNCE_MS + mix%7000U;
}
static bool file_service_ready(void) {
    bk_startup_info_t entry;uint32_t pid=0;
    for(uint32_t i=0;i<bk_startup_count();i++)
        if(bk_startup_get(i,&entry) && !bk_runtime_strcmp(entry.path,"/SYSTEM/SERVICES/LANFILES.BEX") &&
           entry.state==BK_SERVICE_RUNNING && entry.pid){pid=entry.pid;break;}
    if(!pid)return false;
    int fd=bk_file_open(BK_LAN_FILES_STATUS_PATH,VFS_O_RDONLY);
    if(fd<0)return false;
    bk_lan_files_status_t status={0};
    bool ok=bk_file_size(fd)==(int32_t)sizeof(status) &&
            bk_file_read(fd,&status,sizeof(status))==(int)sizeof(status);
    if(!bk_file_close(fd))ok=false;
    return ok && status.version==BK_LAN_FILES_STATUS_VERSION && status.size==sizeof(status) && status.publisher_pid==pid;
}
static void load_identity(lan_service_t *s) {
    void *raw=NULL; uint32_t size=0;
    bk_lan_identity_t next={0};
    bool visible=true;
    snprintf(next.name,sizeof(next.name),"BLESK-%02X%02X%02X",s->net.mac[3],s->net.mac[4],s->net.mac[5]);
    bk_runtime_strcpy(next.group,"WORKGROUP");
    next.description[0]=0;
    bk_runtime_strcpy(next.os,"BlesKernOS 0.10");
    next.services=file_service_ready() ? BK_LAN_SERVICE_FILES : 0;
    if (bk_file_read_all(BK_LAN_CONFIG_PATH,&raw,&size) && raw) {
        if (size<=1024U) {
            const char *data=raw;
            for (uint32_t pos=0; pos<size;) {
                uint32_t start=pos, eq=pos;
                while (pos<size && data[pos]!='\n' && data[pos]!='\r') pos++;
                while (eq<pos && data[eq]!='=') eq++;
                uint32_t key=eq-start, n=eq<pos ? pos-eq-1U : 0;
                const char *value=data+(eq<pos ? eq+1U : pos);
                if (key==4 && equal_bytes(data+start,"name",4) && n<sizeof(next.name) && bk_lan_string_valid(value,n,true))
                    copy_text(next.name,sizeof(next.name),value,n);
                else if (key==5 && equal_bytes(data+start,"group",5) && n<sizeof(next.group) && bk_lan_string_valid(value,n,true))
                    copy_text(next.group,sizeof(next.group),value,n);
                else if (key==11 && equal_bytes(data+start,"description",11) && n<sizeof(next.description) && bk_lan_string_valid(value,n,false))
                    copy_text(next.description,sizeof(next.description),value,n);
                else if (key==7 && equal_bytes(data+start,"visible",7) && n==1 && (value[0]=='0'||value[0]=='1'))
                    visible=value[0]=='1';
                while (pos<size && (data[pos]=='\n'||data[pos]=='\r')) pos++;
            }
        }
        bk_sys_free(raw);
    }
    for (uint32_t i=0;i<6;i++) next.mac[i]=s->net.mac[i];
    for (uint32_t i=0;i<4;i++) next.ip[i]=s->net.address[i];
    if (!equal_bytes(&next,&s->self,sizeof(next)) || s->visible!=visible)
        s->last_announce=0;
    s->self=next; s->visible=visible;
}
static void publish(lan_service_t *s) {
    bk_lan_snapshot_t *out=&s->snapshot;
    out->version=BK_LAN_SNAPSHOT_VERSION; out->size=sizeof(*out);
    out->publisher_pid=bk_sys_getpid(); out->count=0;
    bk_runtime_memset(out->peers,0,sizeof(out->peers));
    for (uint32_t i=0;i<BK_LAN_PEERS_MAX;i++)
        if (s->table.peers[i].used) out->peers[out->count++]=s->table.peers[i].identity;
    if (bk_file_write_all(BK_LAN_SNAPSHOT_TEMP,out,sizeof(*out)))
        (void)bk_file_rename(BK_LAN_SNAPSHOT_TEMP,BK_LAN_SNAPSHOT_PATH);
}
static void send_message(lan_service_t *s, uint8_t kind, const uint8_t address[4]) {
    uint8_t packet[BK_LAN_PACKET_MAX];
    uint32_t n=bk_lan_encode(packet,sizeof(packet),kind,&s->self);
    if (n) (void)bk_net_socket_sendto(s->socket,address,BK_LAN_PORT,packet,n,100);
}
static void process_request(lan_service_t *s, uint32_t now) {
    void *raw=NULL; uint32_t size=0;
    if ((uint32_t)(now-s->last_request_check)<1000U) return;
    s->last_request_check=now;
    if (!bk_file_read_all(BK_LAN_REQUEST_PATH,&raw,&size) || !raw) return;
    if (size==sizeof(bk_lan_request_t)) {
        const bk_lan_request_t *r=raw;
        if (r->version==BK_LAN_REQUEST_VERSION && r->size==sizeof(*r) && r->client_pid &&
            (r->client_pid!=s->request_pid || r->nonce!=s->request_nonce)) {
            s->request_pid=r->client_pid; s->request_nonce=r->nonce;
            bool zero=true, local=true, own=true;
            for (uint32_t i=0;i<4;i++) {
                zero &= r->address[i]==0;
                local &= (r->address[i]&s->net.netmask[i])==(s->net.address[i]&s->net.netmask[i]);
                own &= r->address[i]==s->net.address[i];
            }
            static const uint8_t broadcast[4]={255,255,255,255};
            if (s->visible && (zero || (local && !own && r->address[0] && r->address[0]<224U && r->address[0]!=127U)))
                send_message(s,BK_LAN_QUERY,zero ? broadcast : r->address);
        }
    }
    bk_sys_free(raw);
}
static bool service_ready(void) {
    uint32_t pid=bk_sys_getpid(); bk_startup_info_t entry;
    for (uint32_t i=0;i<bk_startup_count();i++)
        if (bk_startup_get(i,&entry) && entry.pid==pid && entry.service) {
            return bk_service_ready(entry.id);
        }
    return false;
}
void bleskernos_program_main(gui_desktop_t *desktop UNUSED) {
    static const uint8_t broadcast[4]={255,255,255,255};
    static const uint8_t any[4]={0,0,0,0};
    lan_service_t *s=bk_sys_alloc_zero(sizeof(*s));
    if (!s) return;
    s->socket=-1;
    bk_file_mkdir("/TEMP");
    publish(s);
    bool ready=false;
    while (!bk_proc_exit_requested()) {
        if (!ready) ready=service_ready();
        uint32_t now=bk_sys_uptime_ms(); net_info_t info;
        bool have=bk_net_get_info(&info) && info.stack_ready && info.configured && info.link_up;
        if (!have || !equal_bytes(info.address,s->net.address,4) || !equal_bytes(info.mac,s->net.mac,6) ||
            !equal_bytes(info.netmask,s->net.netmask,4)) {
            bool had=false;
            for (uint32_t i=0;i<BK_LAN_PEERS_MAX;i++) if (s->table.peers[i].used) { s->table.peers[i].used=false; had=true; }
            if (had) publish(s);
            if (s->socket>=0) { bk_net_socket_close(s->socket); s->socket=-1; }
            if (have) { s->net=info; load_identity(s); }
            else { s->net.configured=false; bk_sys_sleep_ms(500); continue; }
        }
        if (s->socket<0) {
            s->socket=bk_net_socket_open(BK_NET_SOCKET_UDP);
            if (s->socket<0 || !bk_net_socket_bind(s->socket,any,BK_LAN_PORT)) {
                if (s->socket>=0) bk_net_socket_close(s->socket);
                s->socket=-1; bk_sys_sleep_ms(1000); continue;
            }
            s->last_announce=0; s->last_config=now;
        }
        if ((uint32_t)(now-s->last_config)>=LAN_CONFIG_RELOAD_MS) { load_identity(s); s->last_config=now; }
        process_request(s,now);
        if (s->visible && (!s->last_announce || (uint32_t)(now-s->last_announce)>=announce_interval(s->self.mac))) {
            send_message(s,BK_LAN_QUERY,broadcast); s->last_announce=now ? now : 1;
        }
        uint8_t packet[BK_LAN_PACKET_MAX], source[4], kind; uint16_t port;
        int32_t n=bk_net_socket_receivefrom(s->socket,source,&port,packet,sizeof(packet),200);
        if (n>0 && port==BK_LAN_PORT) {
            bk_lan_identity_t remote={0};
            if (bk_lan_decode(packet,(uint32_t)n,source,s->net.address,s->net.netmask,&remote,&kind)) {
                bool changed=true;
                for (uint32_t i=0;i<BK_LAN_PEERS_MAX;i++)
                    if (s->table.peers[i].used && equal_bytes(s->table.peers[i].identity.mac,remote.mac,6))
                        changed=!equal_bytes(&s->table.peers[i].identity,&remote,sizeof(remote));
                if (bk_lan_update(&s->table,&remote,now) && changed) publish(s);
                if (kind==BK_LAN_QUERY && s->visible && (uint32_t)(now-s->last_reply)>=LAN_REPLY_LIMIT_MS) {
                    send_message(s,BK_LAN_ANNOUNCE,source); s->last_reply=now;
                }
            }
        }
        bool expired=false; now=bk_sys_uptime_ms();
        for (uint32_t i=0;i<BK_LAN_PEERS_MAX;i++)
            if (s->table.peers[i].used && (uint32_t)(now-s->table.peers[i].seen_ms)>=BK_LAN_EXPIRE_MS) {
                s->table.peers[i].used=false; expired=true;
            }
        if (expired) publish(s);
    }
    if (s->socket>=0) bk_net_socket_close(s->socket);
    (void)bk_file_remove(BK_LAN_SNAPSHOT_PATH);
    bk_sys_free(s);
}
