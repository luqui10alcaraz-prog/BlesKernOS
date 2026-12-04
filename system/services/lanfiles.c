/* Experimental guest-only LAN file service. Disabled and unannounced until
 * its integration, permissions and transfer semantics have been verified. */
#include <bleskernos_lan_shares_store.h>
#include <bleskernos_admin.h>
#include <bleskernos_lan.h>
#include <bearssl_hash.h>

#define FILES_IDLE_MS 5000U
#define FILES_ENTRIES_MAX 32U
#define FILES_CLIENTS_MAX 3U
#define FILES_OK BK_LAN_FILES_STATUS_OK
#define FILES_BAD BK_LAN_FILES_STATUS_BAD_REQUEST
#define FILES_DENIED BK_LAN_FILES_STATUS_DENIED
#define FILES_IO BK_LAN_FILES_STATUS_IO
#define FILES_LIMIT BK_LAN_FILES_STATUS_LIMIT

typedef struct {
    bool used;
    int fd;
    char name[32],root[256];
} files_anchor_t;
typedef struct {
    bk_lan_shares_t registry;
    files_anchor_t anchors[BK_LAN_SHARES_MAX];
    bk_file_entry_t entries[FILES_ENTRIES_MAX];
    uint8_t request[BK_LAN_FILES_BODY_MAX];
    union {
        uint8_t frame[BK_LAN_FILES_HEADER_SIZE+BK_LAN_FILES_BODY_MAX];
        struct { uint8_t header[BK_LAN_FILES_HEADER_SIZE],body[BK_LAN_FILES_BODY_MAX]; } parts;
    } reply;
    bool upload_active;
    int upload_fd,upload_anchor;
    uint32_t upload_size,upload_received;
    uint32_t session_read_bytes,session_write_bytes;
    bool owns_anchor_registry;
    char upload_share[32],upload_root[256],upload_temp[256],upload_destination[256];
    uint8_t upload_expected[32];
    br_sha256_context upload_hash;
} files_workspace_t;
static volatile uint32_t g_upload_sequence;

static bool local_peer(const uint8_t source[4],const bk_net_info_t *info) {
    uint32_t address=0,mask=0,local=0;
    for(uint32_t i=0;i<4;i++) {
        address=(address<<8)|source[i];mask=(mask<<8)|info->netmask[i];
        local=(local<<8)|info->address[i];
    }
    uint32_t hostmask=~mask,host=address&hostmask;
    return mask && !(hostmask&(hostmask+1U)) && (address&mask)==(local&mask) &&
        address!=local && source[0] && source[0]!=127U && source[0]<224U &&
        (hostmask<=1U || (host && host!=hostmask));
}
static bool publish_status(uint32_t active_connections) {
    bk_lan_files_status_t status={BK_LAN_FILES_STATUS_VERSION,sizeof(status),bk_sys_getpid(),active_connections};
    return bk_file_write_all(BK_LAN_FILES_STATUS_PATH ".NEW",&status,sizeof(status)) &&
           bk_file_rename(BK_LAN_FILES_STATUS_PATH ".NEW",BK_LAN_FILES_STATUS_PATH);
}
static bool receive_all(int socket,uint8_t *data,uint32_t length) {
    uint32_t used=0,start=bk_sys_uptime_ms();
    while(used<length && (uint32_t)(bk_sys_uptime_ms()-start)<FILES_IDLE_MS && !bk_proc_exit_requested()) {
        int32_t n=bk_net_socket_receive(socket,data+used,length-used,1000);
        if(n<0 || (uint32_t)n>length-used)return false;
        if(!n) {
            bk_socket_info_t states[16];bool established=false;
            uint32_t count=bk_net_socket_snapshot(states,16);
            for(uint32_t i=0;i<count;i++)if(states[i].handle==(uint32_t)socket &&
                states[i].type==BK_NET_SOCKET_TCP && states[i].state==3U)established=true;
            if(!established)return false;
            continue;
        }
        used+=(uint32_t)n;
    }
    return used==length;
}
static bool send_all(int socket,const uint8_t *data,uint32_t length) {
    uint32_t used=0,start=bk_sys_uptime_ms();
    while(used<length && (uint32_t)(bk_sys_uptime_ms()-start)<FILES_IDLE_MS) {
        int32_t n=bk_net_socket_send(socket,data+used,length-used,1000);
        if(n<=0 || (uint32_t)n>length-used)return false;
        used+=(uint32_t)n;
    }
    return used==length;
}
static const bk_lan_share_t *guest_share(const bk_lan_shares_t *registry,const char *name) {
    for(uint32_t i=0;i<registry->count;i++)
        if((registry->entries[i].flags&BK_LAN_SHARE_GUEST) &&
           bk_lan_share_name_equal(registry->entries[i].name,name))return &registry->entries[i];
    return 0;
}
static bool abort_upload(files_workspace_t *w) {
    if(!w->upload_active)return true;
    bool ok=bk_file_finish_anchored(w->upload_anchor,w->upload_temp,0,w->upload_fd,false);
    w->upload_active=false;w->upload_fd=-1;return ok;
}
static void close_anchors(files_workspace_t *w) {
    for(uint32_t i=0;i<BK_LAN_SHARES_MAX;i++)if(w->anchors[i].used) {
        bk_file_close(w->anchors[i].fd);w->anchors[i].used=false;
    }
}
static void sync_anchors(files_workspace_t *w) {
    for(uint32_t i=0;i<BK_LAN_SHARES_MAX;i++)if(w->anchors[i].used) {
        bool found=false;
        for(uint32_t j=0;j<w->registry.count;j++) {
            const bk_lan_share_t *s=&w->registry.entries[j];
            if((s->flags&BK_LAN_SHARE_GUEST) && bk_lan_share_name_equal(s->name,w->anchors[i].name) &&
               !bk_string_compare(s->root,w->anchors[i].root)){found=true;break;}
        }
        if(!found){bk_file_close(w->anchors[i].fd);w->anchors[i].used=false;}
    }
    if(!w->owns_anchor_registry)return;
    for(uint32_t j=0;j<w->registry.count;j++) {
        const bk_lan_share_t *s=&w->registry.entries[j];if(!(s->flags&BK_LAN_SHARE_GUEST))continue;
        bool found=false;
        for(uint32_t i=0;i<BK_LAN_SHARES_MAX;i++)if(w->anchors[i].used &&
            bk_lan_share_name_equal(s->name,w->anchors[i].name) && !bk_string_compare(s->root,w->anchors[i].root))found=true;
        if(found)continue;
        for(uint32_t i=0;i<BK_LAN_SHARES_MAX;i++)if(!w->anchors[i].used) {
            int fd=bk_file_anchor_open(s->root);if(fd<0)break;
            w->anchors[i].used=true;w->anchors[i].fd=fd;
            bk_string_copy_n(w->anchors[i].name,s->name,sizeof(w->anchors[i].name));
            bk_string_copy_n(w->anchors[i].root,s->root,sizeof(w->anchors[i].root));break;
        }
    }
}
static int anchor_for_share(files_workspace_t *w,const bk_lan_share_t *share) {
    for(uint32_t i=0;i<BK_LAN_SHARES_MAX;i++)if(w->anchors[i].used &&
       bk_lan_share_name_equal(share->name,w->anchors[i].name) &&
       !bk_string_compare(share->root,w->anchors[i].root))return w->anchors[i].fd;
    return -1;
}
static bool upload_authorized(files_workspace_t *w) {
    const bk_lan_share_t *share=guest_share(&w->registry,w->upload_share);
    return share && (share->flags&BK_LAN_SHARE_WRITE) &&
        !bk_string_compare(share->root,w->upload_root);
}
/* Response body starts with status. LIST then carries next index (u32), entry
 * count (u8), and entries: name length, name, type, attributes, size (u32).
 * READ carries total size (u32) and a bounded block. */
static uint32_t execute(files_workspace_t *w,const bk_lan_files_frame_t *frame) {
    uint32_t used=0;bk_lan_files_path_t path;
    w->reply.parts.body[0]=FILES_BAD;
    if((frame->operation&BK_LAN_FILES_RESPONSE) ||
       !bk_lan_shares_load(&w->registry) || !w->registry.enabled) {
        (void)abort_upload(w);
        close_anchors(w);
        w->reply.parts.body[0]=FILES_DENIED;return 1;
    }
    if(w->upload_active && !upload_authorized(w)) {
        (void)abort_upload(w);w->reply.parts.body[0]=FILES_DENIED;return 1;
    }
    sync_anchors(w);
    if(frame->operation==BK_LAN_FILES_WRITE_CHUNK) {
        if(!w->upload_active || frame->body_size<=4U)return 1;
        uint32_t offset=bk_lan_files_u32(w->request),n=frame->body_size-4U;
        if(offset!=w->upload_received || n>w->upload_size-w->upload_received) {
            (void)abort_upload(w);return 1;
        }
        int written=bk_file_write(w->upload_fd,w->request+4,n);
        if(written<0 || (uint32_t)written!=n) {
            (void)abort_upload(w);w->reply.parts.body[0]=FILES_IO;return 1;
        }
        br_sha256_update(&w->upload_hash,w->request+4,n);w->upload_received+=n;
        w->session_write_bytes+=n;
        w->reply.parts.body[0]=FILES_OK;return 1;
    }
    if(frame->operation==BK_LAN_FILES_WRITE_CANCEL) {
        if(frame->body_size || !w->upload_active)return 1;
        w->reply.parts.body[0]=abort_upload(w) ? FILES_OK : FILES_IO;return 1;
    }
    if(frame->operation==BK_LAN_FILES_WRITE_COMMIT) {
        if(frame->body_size || !w->upload_active)return 1;
        uint8_t digest[32];br_sha256_out(&w->upload_hash,digest);
        uint8_t difference=0;
        for(uint32_t i=0;i<32;i++)difference|=digest[i]^w->upload_expected[i];
        if(difference || w->upload_received!=w->upload_size) {
            (void)abort_upload(w);w->reply.parts.body[0]=FILES_IO;return 1;
        }
        bool ok=bk_file_finish_anchored(w->upload_anchor,w->upload_temp,w->upload_destination,w->upload_fd,true);
        w->upload_active=false;w->upload_fd=-1;w->reply.parts.body[0]=ok ? FILES_OK : FILES_IO;return 1;
    }
    if(frame->operation==BK_LAN_FILES_HELLO && !frame->body_size) {
        w->reply.parts.body[0]=FILES_OK;w->reply.parts.body[1]=BK_LAN_FILES_MAJOR;
        w->reply.parts.body[2]=BK_LAN_FILES_MINOR;return 3;
    }
    if(frame->operation==BK_LAN_FILES_SHARES && !frame->body_size) {
        uint32_t pos=2,count=0;
        for(uint32_t i=0;i<w->registry.count;i++) {
            const bk_lan_share_t *s=&w->registry.entries[i];
            if(!(s->flags&BK_LAN_SHARE_GUEST))continue;
            uint32_t n=bk_lan_string_length(s->name,sizeof(s->name));
            w->reply.parts.body[pos++]=(uint8_t)n;
            for(uint32_t j=0;j<n;j++)w->reply.parts.body[pos++]=(uint8_t)s->name[j];
            w->reply.parts.body[pos++]=s->flags;
            count++;
        }
        w->reply.parts.body[0]=FILES_OK;w->reply.parts.body[1]=(uint8_t)count;return pos;
    }
    if(frame->operation!=BK_LAN_FILES_LIST && frame->operation!=BK_LAN_FILES_READ &&
       frame->operation!=BK_LAN_FILES_MKDIR && frame->operation!=BK_LAN_FILES_REMOVE &&
       frame->operation!=BK_LAN_FILES_RENAME && frame->operation!=BK_LAN_FILES_WRITE &&
       frame->operation!=BK_LAN_FILES_HASH)return 1;
    if(!bk_lan_files_parse_path(w->request,frame->body_size,&path,&used))return 1;
    const bk_lan_share_t *share=guest_share(&w->registry,path.share);
    if(!share){w->reply.parts.body[0]=FILES_DENIED;return 1;}
    int anchor=anchor_for_share(w,share);
    if(anchor<0){w->reply.parts.body[0]=FILES_IO;return 1;}
    if(frame->operation==BK_LAN_FILES_HASH) {
        if(used!=frame->body_size || !path.path[0])return 1;
        int fd=bk_file_open_anchored(anchor,path.path,BK_FILE_READ_ONLY);
        if(fd<0){w->reply.parts.body[0]=FILES_IO;return 1;}
        int32_t length=bk_file_size(fd);uint32_t read=0;bool ok=length>=0;
        br_sha256_context context;br_sha256_init(&context);
        while(ok && read<(uint32_t)length && !bk_proc_exit_requested()) {
            uint32_t amount=(uint32_t)length-read;
            if(amount>sizeof(w->reply.parts.body))amount=sizeof(w->reply.parts.body);
            int n=bk_file_read(fd,w->reply.parts.body,amount);
            if(n<=0 || (uint32_t)n>amount){ok=false;break;}
            br_sha256_update(&context,w->reply.parts.body,(uint32_t)n);read+=(uint32_t)n;
        }
        bool closed=bk_file_close(fd);
        ok=ok && read==(uint32_t)length && closed;
        if(!ok){w->reply.parts.body[0]=FILES_IO;return 1;}
        w->reply.parts.body[0]=FILES_OK;bk_lan_files_put_u32(w->reply.parts.body+1,(uint32_t)length);
        br_sha256_out(&context,w->reply.parts.body+5);return 37;
    }
    if(frame->operation==BK_LAN_FILES_WRITE) {
        if(!(share->flags&BK_LAN_SHARE_WRITE)){w->reply.parts.body[0]=FILES_DENIED;return 1;}
        if(w->upload_active || !path.path[0] || frame->body_size-used!=36U)return 1;
        uint32_t total=bk_lan_files_u32(w->request+used);
        if(total>0x7fffffffU)return 1;
        uint32_t parent=0,length=bk_lan_string_length(path.path,sizeof(path.path));
        for(uint32_t i=0;i<length;i++)if(path.path[i]=='/')parent=i+1U;
        for(uint32_t i=0;i<parent;i++)w->upload_temp[i]=path.path[i];
        int n=snprintf(w->upload_temp+parent,sizeof(w->upload_temp)-parent,
                       ".BKPART-%u-%u",bk_sys_getpid(),__sync_add_and_fetch(&g_upload_sequence,1U));
        if(n<=0 || (uint32_t)n>=sizeof(w->upload_temp)-parent){w->reply.parts.body[0]=FILES_LIMIT;return 1;}
        int fd=bk_file_open_anchored(anchor,w->upload_temp,
                   BK_FILE_WRITE_ONLY|BK_FILE_CREATE|BK_FILE_EXCLUSIVE);
        if(fd<0){w->reply.parts.body[0]=FILES_IO;return 1;}
        bk_string_copy_n(w->upload_root,share->root,sizeof(w->upload_root));
        bk_string_copy_n(w->upload_share,share->name,sizeof(w->upload_share));
        bk_string_copy_n(w->upload_destination,path.path,sizeof(w->upload_destination));
        for(uint32_t i=0;i<32;i++)w->upload_expected[i]=w->request[used+4+i];
        w->upload_fd=fd;w->upload_anchor=anchor;w->upload_size=total;w->upload_received=0;w->upload_active=true;
        br_sha256_init(&w->upload_hash);w->reply.parts.body[0]=FILES_OK;return 1;
    }
    if(frame->operation==BK_LAN_FILES_MKDIR || frame->operation==BK_LAN_FILES_REMOVE ||
       frame->operation==BK_LAN_FILES_RENAME) {
        if(!(share->flags&BK_LAN_SHARE_WRITE)){w->reply.parts.body[0]=FILES_DENIED;return 1;}
        if(!path.path[0])return 1;
        bool ok=false;
        if(frame->operation==BK_LAN_FILES_RENAME) {
            bk_lan_files_path_t destination;uint32_t next=0;
            if(!bk_lan_files_parse_path(w->request+used,frame->body_size-used,&destination,&next) ||
               used+next!=frame->body_size || !destination.path[0] ||
               !bk_lan_share_name_equal(path.share,destination.share))return 1;
            ok=bk_file_rename_anchored(anchor,path.path,destination.path);
        } else {
            if(used!=frame->body_size)return 1;
            ok=frame->operation==BK_LAN_FILES_MKDIR ?
               bk_file_mkdir_anchored(anchor,path.path) :
               bk_file_remove_anchored(anchor,path.path);
        }
        w->reply.parts.body[0]=ok ? FILES_OK : FILES_IO;return 1;
    }
    if(frame->operation==BK_LAN_FILES_LIST) {
        if(frame->body_size-used!=4U)return 1;
        uint32_t start=bk_lan_files_u32(w->request+used),count=0;bool more=false;
        if(!bk_file_list_page_anchored(anchor,path.path,start,w->entries,FILES_ENTRIES_MAX,&count,&more)) {
            w->reply.parts.body[0]=FILES_IO;return 1;
        }
        uint32_t pos=6,index=0,emitted=0;
        while(index<count && emitted<255U) {
            bk_file_entry_t *e=&w->entries[index];
            uint32_t n=bk_lan_string_length(e->name,sizeof(e->name));
            if(!n || n>=sizeof(e->name) || n>255U || !bk_lan_string_valid(e->name,n,true)) {
                w->reply.parts.body[0]=FILES_IO;return 1;
            }
            if(pos+1U+n+6U>BK_LAN_FILES_BODY_MAX)break;
            w->reply.parts.body[pos++]=(uint8_t)n;
            for(uint32_t j=0;j<n;j++)w->reply.parts.body[pos++]=(uint8_t)e->name[j];
            w->reply.parts.body[pos++]=(uint8_t)e->type;w->reply.parts.body[pos++]=e->attributes;
            bk_lan_files_put_u32(w->reply.parts.body+pos,e->size);pos+=4;index++;emitted++;
        }
        if(start>0xffffffffU-index){w->reply.parts.body[0]=FILES_LIMIT;return 1;}
        w->reply.parts.body[0]=FILES_OK;bk_lan_files_put_u32(w->reply.parts.body+1,start+index);
        w->reply.parts.body[5]=(uint8_t)emitted;return pos;
    }
    if(frame->body_size-used!=6U || !path.path[0])return 1;
    uint32_t offset=bk_lan_files_u32(w->request+used);
    uint32_t requested=((uint32_t)w->request[used+4]<<8)|w->request[used+5];
    if(offset>0x7fffffffU || !requested || requested>BK_LAN_FILES_BODY_MAX-5U)return 1;
    int fd=bk_file_open_anchored(anchor,path.path,BK_FILE_READ_ONLY);
    if(fd<0){w->reply.parts.body[0]=FILES_IO;return 1;}
    int32_t size=bk_file_size(fd),n=-1;
    if(size>=0) {
        if(offset>=(uint32_t)size)n=0;
        else if(bk_file_seek(fd,(int32_t)offset,0)>=0)
            n=bk_file_read(fd,w->reply.parts.body+5,requested);
    }
    bool closed=bk_file_close(fd);
    if(n<0 || (uint32_t)n>requested || !closed){w->reply.parts.body[0]=FILES_IO;return 1;}
    w->reply.parts.body[0]=FILES_OK;bk_lan_files_put_u32(w->reply.parts.body+1,(uint32_t)size);
    w->session_read_bytes+=(uint32_t)n;
    return 5U+(uint32_t)n;
}
static bool self_usage(uint32_t *memory,uint32_t *ticks) {
    uint32_t pid=bk_sys_getpid();bool found=false;*memory=0;*ticks=0;
    for(uint32_t i=0;i<bk_proc_count();i++) {
        bk_process_info_t p;
        if(bk_proc_info(i,&p) && p.process_id==pid) {
            if(p.memory_bytes>*memory)*memory=p.memory_bytes;
            *ticks+=p.cpu_ticks;found=true;
        }
    }
    return found;
}
static void serve(int socket,files_workspace_t *w) {
    uint8_t header[BK_LAN_FILES_HEADER_SIZE];
    while(!bk_proc_exit_requested()) {
        bk_lan_files_frame_t frame;
        if(!receive_all(socket,header,sizeof(header)) ||
           !bk_lan_files_header_decode(header,sizeof(header),&frame) ||
           (frame.operation&BK_LAN_FILES_RESPONSE) ||
           !receive_all(socket,w->request,frame.body_size))break;
        uint32_t size=execute(w,&frame);
        frame.operation|=BK_LAN_FILES_RESPONSE;frame.body_size=size;
        if(!bk_lan_files_header_encode(w->reply.parts.header,sizeof(w->reply.parts.header),&frame) ||
           !send_all(socket,w->reply.frame,BK_LAN_FILES_HEADER_SIZE+size))break;
    }
    (void)abort_upload(w);
}
typedef struct {
    volatile bool active;
    int socket;
    bool metrics;
    files_workspace_t *workspace;
} files_session_t;
static void session_worker(void *argument) {
    files_session_t *session=argument;files_workspace_t *w=session->workspace;
    uint32_t memory=0,before=0,after=0,start=bk_sys_uptime_ms();
    bool measured=session->metrics && self_usage(&memory,&before);
    serve(session->socket,w);
    if(measured && self_usage(&memory,&after))
        bk_console_printf("[LANFILES] session_ms=%u memory_bytes=%u cpu_ticks_delta=%u rx_file_bytes=%u tx_file_bytes=%u\n",
            (uint32_t)(bk_sys_uptime_ms()-start),memory,after-before,w->session_write_bytes,w->session_read_bytes);
    bk_net_socket_close(session->socket);close_anchors(w);bk_sys_free(w);
    __sync_synchronize();session->active=false;
}
static bool start_session(files_session_t *sessions,int socket,files_workspace_t *master,bool metrics) {
    for(uint32_t i=0;i<FILES_CLIENTS_MAX;i++)if(!sessions[i].active) {
        files_workspace_t *w=bk_sys_alloc(sizeof(*w));if(!w)return false;
        w->upload_active=false;w->upload_fd=-1;
        w->session_read_bytes=0;w->session_write_bytes=0;w->owns_anchor_registry=false;
        for(uint32_t j=0;j<BK_LAN_SHARES_MAX;j++) {
            w->anchors[j].used=false;
            if(master->anchors[j].used && bk_file_anchor_retain(master->anchors[j].fd)) {
                w->anchors[j]=master->anchors[j];
            }
        }
        sessions[i].socket=socket;sessions[i].workspace=w;sessions[i].metrics=metrics;
        __sync_synchronize();sessions[i].active=true;
        if(bk_proc_spawn_thread("lan-files-client",session_worker,&sessions[i])>=0)return true;
        sessions[i].active=false;close_anchors(w);bk_sys_free(w);return false;
    }
    return false;
}
void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;
    files_workspace_t *w=bk_sys_alloc(sizeof(*w));
    if(!w)return;
    w->upload_active=false;w->upload_fd=-1;w->owns_anchor_registry=true;
    for(uint32_t i=0;i<BK_LAN_SHARES_MAX;i++)w->anchors[i].used=false;
    files_session_t sessions[FILES_CLIENTS_MAX];
    for(uint32_t i=0;i<FILES_CLIENTS_MAX;i++)sessions[i].active=false;
    char argument[16];bool metrics=bk_proc_launch_arg_copy(argument,sizeof(argument)) && !bk_string_compare(argument,"--bench");
    int listener=-1;bk_net_info_t bound={0};bool service_ready=false,status_published=false;
    uint32_t last_status=0,last_config=0,last_active=0xffffffffU;bool config_enabled=false;
    uint32_t idle_start=0,idle_ticks=0,idle_memory=0;bool idle_reported=false;
    while(!bk_proc_exit_requested()) {
        if(!service_ready) {
            bk_startup_info_t entry;uint32_t pid=bk_sys_getpid();
            for(uint32_t i=0;i<bk_startup_count();i++)
                if(bk_startup_get(i,&entry) && entry.service && entry.pid==pid) {
                    service_ready=bk_service_ready(entry.id);break;
                }
        }
        bk_net_info_t info;uint32_t now=bk_sys_uptime_ms();
        if(!last_config || (uint32_t)(now-last_config)>=2000U) {
            last_config=now ? now : 1U;
            config_enabled=bk_lan_shares_load(&w->registry) && w->registry.enabled;
        }
        bool ready=config_enabled && bk_net_get_info(&info) && info.configured && info.link_up && info.stack_ready;
        bool changed=false;
        if(ready && listener>=0)for(uint32_t i=0;i<4;i++)
            if(info.address[i]!=bound.address[i] || info.netmask[i]!=bound.netmask[i])changed=true;
        if((!ready || changed) && listener>=0){
            bk_net_socket_close(listener);listener=-1;status_published=false;last_active=0xffffffffU;
            (void)bk_file_remove(BK_LAN_FILES_STATUS_PATH);
        }
        if(!ready){(void)abort_upload(w);close_anchors(w);bk_sys_sleep_ms(1000);continue;}
        sync_anchors(w);
        if(listener<0) {
            listener=bk_net_socket_open(BK_NET_SOCKET_TCP);
            if(listener<0 || !bk_net_socket_bind(listener,info.address,BK_LAN_FILES_PORT) ||
               !bk_net_socket_listen(listener,1)) {
                if(listener>=0)bk_net_socket_close(listener);
                listener=-1;bk_sys_sleep_ms(1000);continue;
            }
            bound=info;
            if(metrics && self_usage(&idle_memory,&idle_ticks))idle_start=bk_sys_uptime_ms();
        }
        now=bk_sys_uptime_ms();
        uint32_t active_connections=0;
        for(uint32_t i=0;i<FILES_CLIENTS_MAX;i++)if(sessions[i].active)active_connections++;
        if((!status_published || active_connections!=last_active) &&
           (status_published || !last_status || (uint32_t)(now-last_status)>=5000U)) {
            last_status=now ? now : 1U;status_published=publish_status(active_connections);
            if(status_published)last_active=active_connections;
        }
        if(metrics && !idle_reported && idle_start && (uint32_t)(now-idle_start)>=5000U) {
            uint32_t memory=0,ticks=0;
            if(self_usage(&memory,&ticks)) {
                bk_console_printf("[LANFILES] idle_ms=%u memory_bytes=%u cpu_ticks_delta=%u\n",
                                  (uint32_t)(now-idle_start),memory,ticks-idle_ticks);
                idle_reported=true;
            }
        }
        uint8_t address[4];uint16_t port;
        int socket=bk_net_socket_accept(listener,address,&port,500);
        if(socket>=0) {
            if(!local_peer(address,&bound) || !start_session(sessions,socket,w,metrics))bk_net_socket_close(socket);
        }
    }
    if(listener>=0)bk_net_socket_close(listener);
    (void)bk_file_remove(BK_LAN_FILES_STATUS_PATH);
    for(;;) {
        bool running=false;
        for(uint32_t i=0;i<FILES_CLIENTS_MAX;i++)if(sessions[i].active)running=true;
        if(!running)break;
        bk_sys_sleep_ms(20);
    }
    (void)abort_upload(w);close_anchors(w);
    bk_sys_free(w);
}
