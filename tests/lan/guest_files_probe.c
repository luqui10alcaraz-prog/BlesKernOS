#include <bleskernos_api.h>
#include <bleskernos_lan_files_ops.h>
#include <bleskernos_lan_files_client.h>
#include <bleskernos_lan_client.h>
#include "../../system/services/lanmount_backend.h"

static void mount_request(vfs_remote_message_t *m,uint32_t op,const char *share,const char *path) {
    m->operation=op;m->flags=0;m->offset=0;m->length=4;
    m->data[0]=10;m->data[1]=9;m->data[2]=0;m->data[3]=10;
    bk_string_copy_n(m->path2,share,sizeof(m->path2));
    bk_string_copy_n(m->path,path,sizeof(m->path));
}
static bool check_mount_backend(void) {
    vfs_remote_message_t *m=bk_sys_alloc(sizeof(*m));
    bk_lan_files_client_t *c=bk_sys_alloc(sizeof(*c));bool ok=m && c;
    if(m)for(uint32_t i=0;i<sizeof(*m);i++)((uint8_t *)m)[i]=0;
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_PROBE,"Public","");lanmount_execute(m,c);
        ok=m->result==0 && m->length==1 && (m->data[0]&BK_LAN_FILES_SHARE_WRITE);
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_PROBE,"Private","");lanmount_execute(m,c);
        ok=m->result==-2 && !m->length;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_READ,"Public","hello.txt");m->flags=16;lanmount_execute(m,c);
        ok=m->result==9 && m->length==9 && !bk_memory_compare(m->data,"Hello LAN",9);
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_READ,"Public","hello.txt");m->flags=16;m->offset=100;
        lanmount_execute(m,c);ok=m->result==0 && !m->length;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_LIST,"Public","");lanmount_execute(m,c);
        ok=m->result==0 && m->length==sizeof(bk_file_entry_t);
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_STAT,"Public","hello.txt");lanmount_execute(m,c);
        bk_file_entry_t *entry=(bk_file_entry_t *)m->data;
        ok=m->result==0 && m->length==sizeof(*entry) && entry->type==BK_FILE_NODE_FILE && entry->size==9;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_STAT,"Public","");lanmount_execute(m,c);
        bk_file_entry_t *entry=(bk_file_entry_t *)m->data;
        ok=m->result==0 && m->length==sizeof(*entry) && entry->type==BK_FILE_NODE_DIRECTORY;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_STAT,"Public","missing-file");lanmount_execute(m,c);
        ok=m->result==-2 && !m->length;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_MKDIR,"ReadOnly","backend-dir");lanmount_execute(m,c);
        ok=m->result==-13 && !m->length;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_MKDIR,"Public","backend-dir");lanmount_execute(m,c);
        ok=m->result==0 && !m->length;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_RENAME,"Public","backend-dir");
        const char target[]="backend-new";
        for(uint32_t i=0;i<sizeof(target);i++)m->data[4+i]=(uint8_t)target[i];
        m->length=4+sizeof(target);lanmount_execute(m,c);ok=m->result==0 && !m->length;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_REMOVE,"Public","backend-new");lanmount_execute(m,c);
        ok=m->result==0 && !m->length;
    }
    if(ok) {
        mount_request(m,BK_VFS_REMOTE_READ,"Public","../PRIVATE/secret.txt");m->flags=16;
        lanmount_execute(m,c);ok=m->result==-22 && !m->length;
    }
    if(c)bk_sys_free(c);
    if(m)bk_sys_free(m);
    return ok;
}

static uint8_t request[BK_LAN_FILES_BODY_MAX],response[BK_LAN_FILES_BODY_MAX];
static bool io(int socket,uint8_t *data,uint32_t size,bool sending) {
    uint32_t used=0;
    while(used<size) {
        int32_t n=sending ? bk_net_socket_send(socket,data+used,size-used,4000) :
                            bk_net_socket_receive(socket,data+used,size-used,4000);
        if(n<=0 || (uint32_t)n>size-used)return false;
        used+=(uint32_t)n;
    }
    return true;
}
static bool exchange(int socket,uint8_t op,uint32_t size,uint32_t *out_size) {
    static uint32_t id=0;
    uint8_t header[BK_LAN_FILES_HEADER_SIZE];
    bk_lan_files_frame_t frame={op,++id,size};
    if(!bk_lan_files_header_encode(header,sizeof(header),&frame) ||
       !io(socket,header,sizeof(header),true) || !io(socket,request,size,true) ||
       !io(socket,header,sizeof(header),false) ||
       !bk_lan_files_header_decode(header,sizeof(header),&frame) ||
       frame.operation!=(op|BK_LAN_FILES_RESPONSE) || frame.request_id!=id ||
       !io(socket,response,frame.body_size,false))return false;
    *out_size=frame.body_size;return frame.body_size>0;
}
static uint32_t make_path(const char *share,const char *path) {
    uint32_t a=(uint32_t)bk_string_length(share),b=(uint32_t)bk_string_length(path);
    request[0]=(uint8_t)a;request[1]=(uint8_t)(b>>8);request[2]=(uint8_t)b;
    for(uint32_t i=0;i<a;i++)request[3+i]=(uint8_t)share[i];
    for(uint32_t i=0;i<b;i++)request[3+a+i]=(uint8_t)path[i];
    return 3+a+b;
}
static const uint8_t sha_abc[32]={
    0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
    0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
static const uint8_t sha_empty[32]={
    0xe3,0xb0,0xc4,0x42,0x98,0xfc,0x1c,0x14,0x9a,0xfb,0xf4,0xc8,0x99,0x6f,0xb9,0x24,
    0x27,0xae,0x41,0xe4,0x64,0x9b,0x93,0x4c,0xa4,0x95,0x99,0x1b,0x78,0x52,0xb8,0x55};
static const uint8_t sha_megabyte_x[32]={
    0x8f,0x99,0x0b,0xa0,0xb5,0x77,0xb5,0x1c,0xf0,0x09,0xea,0x04,0x93,0x68,0xc1,0x6b,
    0xbd,0xa1,0xb2,0x1e,0x1b,0x93,0xbe,0x07,0xa8,0x24,0x75,0x8b,0xb2,0x53,0xc3,0x9b};
static const uint8_t sha_64k_x[32]={
    0x1f,0x87,0x45,0xf0,0xd2,0xd1,0x38,0x7e,0xc1,0xaf,0x22,0x11,0xa3,0xcf,0x41,0x7b,
    0x2e,0x9e,0x88,0x5e,0x85,0x34,0x72,0x64,0x9c,0x1d,0x97,0x9d,0x0e,0x93,0x70,0xe3};
typedef struct {const char *name;volatile bool ok;} parallel_slot_t;
static volatile uint32_t parallel_ready,parallel_done,parallel_failed;
static parallel_slot_t parallel_slots[2]={{"parallel-a.bin",false},{"parallel-b.bin",false}};
static void parallel_worker(void *arg) {
    parallel_slot_t *slot=arg;uint8_t host[4]={10,9,0,10},status,digest[32];uint32_t total=0;
    bk_lan_files_client_t *client=bk_sys_alloc(sizeof(*client));uint8_t *block=bk_sys_alloc(2048);
    bool ok=client && block,opened=false;
    if(block)for(uint32_t i=0;i<2048;i++)block[i]='x';
    if(ok)for(uint32_t i=0;i<10 && !opened;i++) {
        opened=bk_lan_files_client_open(client,host);
        if(!opened)bk_sys_sleep_ms(300);
    }
    ok=ok && opened && bk_lan_files_client_upload_begin(client,"Public",slot->name,65536U,sha_64k_x,&status);
    if(!ok)__sync_fetch_and_add(&parallel_failed,1);
    __sync_synchronize();__sync_fetch_and_add(&parallel_ready,1);
    uint32_t start=bk_sys_uptime_ms();
    while(parallel_ready<2U && (uint32_t)(bk_sys_uptime_ms()-start)<15000U)bk_sys_sleep_ms(20);
    if(parallel_ready<2U || parallel_failed)ok=false;
    for(uint32_t offset=0;ok && offset<65536U;offset+=2048U)
        ok=bk_lan_files_client_upload_chunk(client,offset,block,2048,&status);
    if(ok)ok=bk_lan_files_client_upload_finish(client,true,&status);
    if(ok)ok=bk_lan_files_client_hash(client,"Public",slot->name,&total,digest,&status) &&
             total==65536U && !bk_memory_compare(digest,sha_64k_x,32);
    if(ok) {
        uint8_t pathbuf[64];uint32_t n=bk_lan_files_client_path(pathbuf,sizeof(pathbuf),"Public",slot->name);
        ok=n && bk_lan_files_client_call(client,BK_LAN_FILES_REMOVE,pathbuf,n) && client->response[0]==0;
    }
    if(opened)bk_lan_files_client_close(client);
    if(block)bk_sys_free(block);
    if(client)bk_sys_free(client);
    slot->ok=ok;__sync_synchronize();__sync_fetch_and_add(&parallel_done,1);
}
static bool begin_upload(int socket,const char *share,const char *path,uint32_t length,const uint8_t hash[32],uint8_t expected) {
    uint32_t pos=make_path(share,path),size;
    bk_lan_files_put_u32(request+pos,length);pos+=4;
    for(uint32_t i=0;i<32;i++)request[pos++]=hash[i];
    return exchange(socket,BK_LAN_FILES_WRITE,pos,&size) && size==1 && response[0]==expected;
}
static bool upload_chunk(int socket,uint32_t offset,const char *data,uint32_t length) {
    uint32_t size;bk_lan_files_put_u32(request,offset);
    for(uint32_t i=0;i<length;i++)request[4+i]=(uint8_t)data[i];
    return exchange(socket,BK_LAN_FILES_WRITE_CHUNK,4+length,&size) && size==1 && response[0]==0;
}
static bool upload_finish(int socket,uint8_t operation,uint8_t expected) {
    uint32_t size;return exchange(socket,operation,0,&size) && size==1 && response[0]==expected;
}
void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;
    char initial_arg[16]={0};bool benchmark=bk_proc_launch_arg_copy(initial_arg,sizeof(initial_arg)) &&
                                      !bk_string_compare(initial_arg,"--bench");
    bk_net_info_t net;uint32_t started=bk_sys_uptime_ms();
    while((uint32_t)(bk_sys_uptime_ms()-started)<60000U) {
        if(bk_net_get_info(&net) && net.configured && net.address[0]==10 && net.address[3]==11)break;
        bk_sys_sleep_ms(250);
    }
    if(benchmark)bk_sys_sleep_ms(7000);
    uint8_t host[4]={10,9,0,10};int socket=-1;
    for(uint32_t i=0;i<30;i++) {
        socket=bk_net_socket_open(BK_NET_SOCKET_TCP);
        if(socket>=0 && bk_net_socket_connect(socket,host,BK_LAN_FILES_PORT,2000))break;
        if(socket>=0)bk_net_socket_close(socket);
        socket=-1;bk_sys_sleep_ms(500);
    }
    bool ok=socket>=0;uint32_t size=0,pos;
    if(ok && !bk_string_compare(initial_arg,"--full")) {
        bk_lan_files_client_t *client=bk_sys_alloc(sizeof(*client));
        uint8_t data[4000],status=0;uint32_t offset=0,total=0;bool failed=false;
        for(uint32_t i=0;i<sizeof(data);i++)data[i]='x';
        if(client){client->socket=socket;client->request_id=0;client->response_size=0;client->cancel=0;}
        else bk_net_socket_close(socket);
        ok=client && bk_lan_files_client_upload_begin(client,"Public","disk-full",1048576U,sha_megabyte_x,&status);
        while(ok && offset<1048576U) {
            uint32_t n=1048576U-offset;if(n>sizeof(data))n=sizeof(data);
            if(!bk_lan_files_client_upload_chunk(client,offset,data,n,&status)) {
                failed=client->response_size==1U && status==BK_LAN_FILES_STATUS_IO;break;
            }
            offset+=n;
        }
        if(ok && !failed && offset==1048576U)
            failed=!bk_lan_files_client_upload_finish(client,true,&status) &&
                   client->response_size==1U && status==BK_LAN_FILES_STATUS_IO;
        ok=ok && failed;
        if(ok)ok=bk_lan_files_client_read(client,"Public","hello.txt",0,data,sizeof(data),&total,&status)==9 &&
                 total==9 && !bk_memory_compare(data,"Hello LAN",9);
        if(ok) {
            bk_lan_files_entry_t entries[8];uint32_t count=0,next=0;
            ok=bk_lan_files_client_list(client,"Public","",0,entries,8,&count,&next,&status);
            for(uint32_t i=0;i<count;i++)if(!bk_string_compare(entries[i].name,"disk-full") ||
                (entries[i].name[0]=='.' && entries[i].name[1]=='B' && entries[i].name[2]=='K'))ok=false;
        }
        if(client){bk_lan_files_client_close(client);bk_sys_free(client);}
        bk_console_printf("[FILESPROBE] disk-full=%s bytes=%u\n",ok?"PASS":"FAIL",offset);
        return;
    }
    if(ok)ok=exchange(socket,BK_LAN_FILES_HELLO,0,&size) && size==3 && response[0]==0;
    bk_console_printf("[FILESPROBE] stage=hello ok=%u size=%u\n",ok ? 1U : 0U,size);
    if(ok)ok=exchange(socket,BK_LAN_FILES_SHARES,0,&size) && size==20 && response[0]==0 &&
             response[1]==2 && response[2]==6 && !bk_memory_compare(response+3,"Public",6);
    bk_console_printf("[FILESPROBE] stage=shares ok=%u size=%u status=%u\n",ok ? 1U : 0U,size,response[0]);
    if(ok) {
        pos=make_path("Public","");bk_lan_files_put_u32(request+pos,0);pos+=4;
        ok=exchange(socket,BK_LAN_FILES_LIST,pos,&size) && size>=6 && response[0]==0 && response[5]>=1;
    }
    if(ok) {
        pos=make_path("Public","hello.txt");bk_lan_files_put_u32(request+pos,0);pos+=4;
        request[pos++]=0;request[pos++]=32;
        ok=exchange(socket,BK_LAN_FILES_READ,pos,&size) && size==14 && response[0]==0 &&
           bk_lan_files_u32(response+1)==9 && !bk_memory_compare(response+5,"Hello LAN",9);
    }
    if(ok) {
        pos=make_path("Private","secret.txt");bk_lan_files_put_u32(request+pos,0);pos+=4;
        request[pos++]=0;request[pos++]=32;
        ok=exchange(socket,BK_LAN_FILES_READ,pos,&size) && size==1 && response[0]==2;
    }
    if(ok) {
        pos=make_path("Public","../PRIVATE/secret.txt");bk_lan_files_put_u32(request+pos,0);pos+=4;
        request[pos++]=0;request[pos++]=32;
        ok=exchange(socket,BK_LAN_FILES_READ,pos,&size) && size==1 && response[0]==1;
    }
    if(ok) {
        pos=make_path("Public","escape");bk_lan_files_put_u32(request+pos,0);pos+=4;
        request[pos++]=0;request[pos++]=32;
        ok=exchange(socket,BK_LAN_FILES_READ,pos,&size) && size==1 && response[0]==3;
    }
    if(ok) {
        pos=make_path("ReadOnly","newdir");
        ok=exchange(socket,BK_LAN_FILES_MKDIR,pos,&size) && size==1 && response[0]==2;
    }
    if(ok) {
        pos=make_path("Public","newdir");
        ok=exchange(socket,BK_LAN_FILES_MKDIR,pos,&size) && size==1 && response[0]==0;
    }
    if(ok) {
        uint8_t second[64];uint32_t length=make_path("Public","hello.txt");
        for(uint32_t i=0;i<length;i++)second[i]=request[i];
        pos=make_path("Public","newdir");
        for(uint32_t i=0;i<length;i++)request[pos+i]=second[i];
        pos+=length;
        ok=exchange(socket,BK_LAN_FILES_RENAME,pos,&size) && size==1 && response[0]==3;
    }
    if(ok) {
        uint8_t second[64];uint32_t length=make_path("Public","renamed");
        for(uint32_t i=0;i<length;i++)second[i]=request[i];
        pos=make_path("Public","newdir");
        for(uint32_t i=0;i<length;i++)request[pos+i]=second[i];
        pos+=length;
        ok=exchange(socket,BK_LAN_FILES_RENAME,pos,&size) && size==1 && response[0]==0;
    }
    if(ok) {
        pos=make_path("Public","renamed");
        ok=exchange(socket,BK_LAN_FILES_REMOVE,pos,&size) && size==1 && response[0]==0;
    }
    if(ok)ok=begin_upload(socket,"ReadOnly","denied",3,sha_abc,2);
    if(ok)ok=begin_upload(socket,"Public","uploaded.txt",3,sha_abc,0) &&
             upload_chunk(socket,0,"a",1) && upload_chunk(socket,1,"bc",2) &&
             upload_finish(socket,BK_LAN_FILES_WRITE_COMMIT,0);
    if(ok) {
        pos=make_path("Public","uploaded.txt");bk_lan_files_put_u32(request+pos,0);pos+=4;
        request[pos++]=0;request[pos++]=16;
        ok=exchange(socket,BK_LAN_FILES_READ,pos,&size) && size==8 && response[0]==0 &&
           bk_lan_files_u32(response+1)==3 && !bk_memory_compare(response+5,"abc",3);
    }
    if(ok){pos=make_path("Public","uploaded.txt");ok=exchange(socket,BK_LAN_FILES_REMOVE,pos,&size) && response[0]==0;}
    if(ok)ok=begin_upload(socket,"Public","cancelled",3,sha_abc,0) && upload_chunk(socket,0,"a",1) &&
             upload_finish(socket,BK_LAN_FILES_WRITE_CANCEL,0);
    if(ok)ok=begin_upload(socket,"Public","bad-hash",3,sha_empty,0) && upload_chunk(socket,0,"abc",3) &&
             upload_finish(socket,BK_LAN_FILES_WRITE_COMMIT,3);
    if(ok)ok=begin_upload(socket,"Public","hello.txt",3,sha_abc,0) && upload_chunk(socket,0,"abc",3) &&
             upload_finish(socket,BK_LAN_FILES_WRITE_COMMIT,3);
    if(ok)ok=begin_upload(socket,"Public","empty",0,sha_empty,0) && upload_finish(socket,BK_LAN_FILES_WRITE_COMMIT,0);
    if(ok){pos=make_path("Public","empty");ok=exchange(socket,BK_LAN_FILES_REMOVE,pos,&size) && response[0]==0;}
    if(ok)ok=exchange(socket,63,0,&size) && size==1 && response[0]==BK_LAN_FILES_STATUS_BAD_REQUEST;
    if(ok) {
        ok=begin_upload(socket,"Public","out-of-order",3,sha_abc,0);
        if(ok) {
            bk_lan_files_put_u32(request,1);request[4]='a';
            ok=exchange(socket,BK_LAN_FILES_WRITE_CHUNK,5,&size) && size==1 &&
               response[0]==BK_LAN_FILES_STATUS_BAD_REQUEST;
        }
        if(ok)ok=exchange(socket,BK_LAN_FILES_HELLO,0,&size) && size==3 && response[0]==0;
    }
    bk_console_printf("[FILESPROBE] invalid-operations=%s\n",ok?"PASS":"FAIL");
    bk_console_printf("[FILESPROBE] upload=%s\n",ok?"PASS":"FAIL");
    if(socket>=0)bk_net_socket_close(socket);
    if(ok) {
        ok=check_mount_backend();
        bk_console_printf("[FILESPROBE] mount-backend=%s\n",ok?"PASS":"FAIL");
    }
    if(ok && !bk_string_compare(initial_arg,"--provider")) {
        uint32_t flags=0;int32_t probe=-5;volatile uint32_t invalid_address=1U;
        ok=bk_network_share_probe((const uint8_t *)invalid_address,"Public",&flags)==-22;
        for(uint32_t attempt=0;attempt<30 && probe==-5;attempt++) {
            probe=bk_network_share_probe(host,"Public",&flags);
            if(probe==-5)bk_sys_sleep_ms(250);
        }
        ok=ok && probe==0 && flags==(BK_LAN_FILES_SHARE_GUEST|BK_LAN_FILES_SHARE_WRITE);
        if(ok)ok=bk_network_share_probe(host,"Private",&flags)==-2;
        if(ok) {
            bk_file_entry_t entry,items[8];uint32_t count=0;
            ok=bk_network_mount(0,host,"Public")==0 && bk_network_mount(0,host,"Public")==-17 &&
               bk_file_stat("/NET0/hello.txt",&entry) && entry.type==BK_FILE_NODE_FILE && entry.size==9 &&
               bk_file_stat("/net0",&entry) && entry.type==BK_FILE_NODE_DIRECTORY &&
               bk_file_list_dir("/NET0",items,8,&count) && count>=2 &&
               bk_file_chdir("/NET0") && bk_file_stat("hello.txt",&entry) && entry.size==9 &&
               bk_file_chdir("/");
            if(ok) {
                int fd=bk_file_open("/NET0/hello.txt",BK_FILE_READ_ONLY);uint8_t bytes[16];
                ok=fd>=0 && bk_network_unmount(0)==-16 && bk_file_read(fd,bytes,sizeof(bytes))==9 &&
                   !bk_memory_compare(bytes,"Hello LAN",9) && bk_file_seek(fd,100,0)==100 &&
                   bk_file_read(fd,bytes,sizeof(bytes))==0;
                if(fd>=0)ok=bk_file_close(fd) && ok;
            }
            if(ok) {
                void *data=0;uint32_t size=0;
                ok=bk_file_read_all("/NET0/hello.txt",&data,&size) && size==9 &&
                   !bk_memory_compare(data,"Hello LAN",9);
                if(data)bk_sys_free(data);
            }
            if(ok)ok=bk_app_run_sync("/SYSTEM/PROGRAMS/LANLEAK.BEX","")==0;
            if(ok) {
                int32_t unmounted=-16;
                for(unsigned attempt=0;attempt<50 && unmounted==-16;attempt++) {
                    unmounted=bk_network_unmount(0);
                    if(unmounted==-16)bk_sys_sleep_ms(100);
                }
                ok=unmounted==0 && !bk_file_stat("/NET0/hello.txt",&entry) &&
                   bk_network_unmount(0)==-2;
            }
        }
        if(ok) {
            ok=bk_file_mkdir("/NET1") && bk_network_mount(1,host,"Public")==-17 && bk_file_remove("/NET1");
        }
        bk_console_printf("[FILESPROBE] provider-ipc=%s\n",ok?"PASS":"FAIL");
    }
    if(ok) {
        bk_lan_files_client_t *client=bk_sys_alloc(sizeof(*client));
        uint8_t data[16],status;uint32_t total=0;
        ok=client && bk_lan_files_client_open(client,host);
        if(ok) {
            bk_lan_files_entry_t list[4];uint32_t count=0,next=0;bool found=false;
            ok=bk_lan_files_client_list(client,"Public","",0,list,4,&count,&next,&status) &&
               status==BK_LAN_FILES_STATUS_OK && count>=2 && next==count;
            for(uint32_t i=0;i<count;i++)if(!bk_string_compare(list[i].name,"hello.txt"))found=true;
            ok=ok && found;
        }
        if(ok)ok=bk_lan_files_client_read(client,"Public","hello.txt",0,data,sizeof(data),&total,&status)==9 &&
                 status==BK_LAN_FILES_STATUS_OK && total==9 && !bk_memory_compare(data,"Hello LAN",9);
        if(ok)ok=bk_lan_files_client_upload_begin(client,"Public","sdk-file",3,sha_abc,&status) &&
                 bk_lan_files_client_upload_chunk(client,0,(const uint8_t *)"abc",3,&status) &&
                 bk_lan_files_client_upload_finish(client,true,&status);
        if(ok) {
            uint8_t digest[32];
            ok=bk_lan_files_client_hash(client,"Public","sdk-file",&total,digest,&status) &&
               total==3 && !bk_memory_compare(digest,sha_abc,32);
        }
        if(ok) {
            uint8_t pathbuf[64];uint32_t n=bk_lan_files_client_path(pathbuf,sizeof(pathbuf),"Public","sdk-file");
            ok=n && bk_lan_files_client_call(client,BK_LAN_FILES_REMOVE,pathbuf,n) &&
               client->response_size==1 && client->response[0]==0;
        }
        if(ok)ok=bk_lan_files_client_upload_begin(client,"Public","disconnect",3,sha_abc,&status) &&
                 bk_lan_files_client_upload_chunk(client,0,(const uint8_t *)"a",1,&status);
        if(ok) {
            bk_lan_files_client_close(client);bk_sys_sleep_ms(1000);
            ok=bk_lan_files_client_open(client,host);
            if(ok) {
                bk_lan_files_entry_t list[8];uint32_t count=0,next=0;
                ok=bk_lan_files_client_list(client,"Public","",0,list,8,&count,&next,&status);
                for(uint32_t i=0;i<count;i++)
                    if(!bk_string_compare(list[i].name,"disconnect") ||
                       (list[i].name[0]=='.' && list[i].name[1]=='B' && list[i].name[2]=='K'))ok=false;
            }
        }
        char test_argument[16];
        if(ok && bk_proc_launch_arg_copy(test_argument,sizeof(test_argument)) && !bk_string_compare(test_argument,"--many")) {
            bk_lan_files_entry_t entries[16];uint32_t cursor=0,count=0,next=0,pages=0;
            do {
                ok=bk_lan_files_client_list(client,"Public","MANY",cursor,entries,16,&count,&next,&status) && next==cursor+count;
                cursor=next;pages++;
            } while(ok && count && pages<30U);
            ok=ok && cursor==270U && pages>1U && !count;
            bk_console_printf("[FILESPROBE] many=%s count=%u pages=%u\n",ok?"PASS":"FAIL",cursor,pages);
        }
        if(ok && bk_proc_launch_arg_copy(test_argument,sizeof(test_argument)) && !bk_string_compare(test_argument,"--anchor")) {
            uint8_t any[4]={0},from[4],message[8];uint16_t port=0;
            int udp=bk_net_socket_open(BK_NET_SOCKET_UDP);
            ok=udp>=0 && bk_net_socket_bind(udp,any,37306) &&
               bk_net_socket_sendto(udp,host,37305,"swap",4,1000)==4 &&
               bk_net_socket_receivefrom(udp,from,&port,message,sizeof(message),10000)==2;
            if(ok)ok=bk_lan_files_client_read(client,"Public","hello.txt",0,data,sizeof(data),&total,&status)<0 &&
                     status==BK_LAN_FILES_STATUS_IO;
            if(ok)ok=bk_net_socket_sendto(udp,host,37305,"restore",7,1000)==7 &&
                     bk_net_socket_receivefrom(udp,from,&port,message,sizeof(message),10000)==2;
            if(ok)ok=bk_lan_files_client_read(client,"Public","hello.txt",0,data,sizeof(data),&total,&status)==9 &&
                     !bk_memory_compare(data,"Hello LAN",9);
            if(udp>=0)bk_net_socket_close(udp);
            bk_console_printf("[FILESPROBE] anchor=%s\n",ok?"PASS":"FAIL");
        }
        if(ok && benchmark) {
            uint8_t *block=bk_sys_alloc(4091);uint32_t sent=0,received=0;
            uint32_t upload_start=bk_sys_uptime_ms(),upload_ms=0,download_start,download_ms=0;
            if(!block)ok=false;
            if(block)for(uint32_t i=0;i<4091;i++)block[i]='x';
            if(ok)ok=bk_lan_files_client_upload_begin(client,"Public","bench.bin",1048576U,sha_megabyte_x,&status);
            while(ok && sent<1048576U) {
                uint32_t n=1048576U-sent;if(n>4091U)n=4091U;
                ok=bk_lan_files_client_upload_chunk(client,sent,block,n,&status);sent+=ok?n:0;
            }
            if(ok)ok=bk_lan_files_client_upload_finish(client,true,&status);
            upload_ms=(uint32_t)(bk_sys_uptime_ms()-upload_start);download_start=bk_sys_uptime_ms();
            while(ok && received<1048576U) {
                uint32_t n=1048576U-received;if(n>4091U)n=4091U;
                int32_t got=bk_lan_files_client_read(client,"Public","bench.bin",received,block,n,&total,&status);
                if(got<=0 || total!=1048576U){ok=false;break;}
                for(int32_t i=0;i<got;i++)if(block[i]!='x'){ok=false;break;}
                received+=(uint32_t)got;
            }
            download_ms=(uint32_t)(bk_sys_uptime_ms()-download_start);
            if(ok) {
                uint8_t pathbuf[64];uint32_t n=bk_lan_files_client_path(pathbuf,sizeof(pathbuf),"Public","bench.bin");
                ok=n && bk_lan_files_client_call(client,BK_LAN_FILES_REMOVE,pathbuf,n) && client->response[0]==0;
            }
            if(block)bk_sys_free(block);
            bk_console_printf("[FILESPROBE] bench=%s bytes=%u upload_ms=%u download_ms=%u\n",
                              ok?"PASS":"FAIL",1048576U,upload_ms,download_ms);
        }
        if(ok && bk_proc_launch_arg_copy(test_argument,sizeof(test_argument)) && !bk_string_compare(test_argument,"--parallel")) {
            bk_lan_files_client_close(client);parallel_ready=0;parallel_done=0;parallel_failed=0;
            parallel_slots[0].ok=false;parallel_slots[1].ok=false;
            int first=bk_proc_spawn_thread("parallel-a",parallel_worker,&parallel_slots[0]);
            int second=bk_proc_spawn_thread("parallel-b",parallel_worker,&parallel_slots[1]);
            if(first<0 || second<0)ok=false;
            uint32_t deadline=bk_sys_uptime_ms();
            while(parallel_done<(uint32_t)((first>=0)+(second>=0)) &&
                  (uint32_t)(bk_sys_uptime_ms()-deadline)<120000U)bk_sys_sleep_ms(25);
            ok=ok && parallel_done==2 && parallel_slots[0].ok && parallel_slots[1].ok;
            bk_console_printf("[FILESPROBE] parallel=%s\n",ok?"PASS":"FAIL");
        }
        if(client) {bk_lan_files_client_close(client);bk_sys_free(client);}
        bk_console_printf("[FILESPROBE] sdk=%s\n",ok?"PASS":"FAIL");
    }
    bk_console_printf("[FILESPROBE] guest-read=%s\n",ok?"PASS":"FAIL");
    char argument[16];
    if(ok && bk_proc_launch_arg_copy(argument,sizeof(argument)) && !bk_string_compare(argument,"--gui")) {
        (void)bk_file_write_all("/TEMP/gui-upload.txt","abc",3);
        bk_lan_snapshot_t *snapshot=bk_sys_alloc(sizeof(*snapshot));bool advertised=false;
        uint32_t discovered_at=bk_sys_uptime_ms();
        while(snapshot && (uint32_t)(bk_sys_uptime_ms()-discovered_at)<45000U && !advertised) {
            if(bk_lan_snapshot_read(snapshot))for(uint32_t i=0;i<snapshot->count;i++)
                if(snapshot->peers[i].ip[0]==10 && snapshot->peers[i].ip[3]==10 &&
                   (snapshot->peers[i].services&BK_LAN_SERVICE_FILES))advertised=true;
            if(!advertised)bk_sys_sleep_ms(250);
        }
        if(snapshot)bk_sys_free(snapshot);
        bk_console_printf("[FILESPROBE] service-advertised=%s\n",advertised?"PASS":"FAIL");
        uint32_t start=bk_sys_uptime_ms();bool downloaded=false;
        while((uint32_t)(bk_sys_uptime_ms()-start)<90000U && !downloaded) {
            int fd=bk_file_open("/TEMP/hello.txt",BK_FILE_READ_ONLY);
            if(fd>=0) {
                uint8_t data[9];downloaded=bk_file_read(fd,data,sizeof(data))==9 &&
                    !bk_memory_compare(data,"Hello LAN",9);
                bk_file_close(fd);
            }
            if(!downloaded)bk_sys_sleep_ms(250);
        }
        bk_console_printf("[FILESPROBE] gui-download=%s\n",downloaded?"PASS":"FAIL");
    }
}
